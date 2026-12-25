#include "Media/StillReader.h"

#include "Media/FrameLight.h"
#include "Media/Subtitles.h"
#include "Photon/Torrents.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace Lumen {

std::unique_ptr<StillReader> StillReader::Open(const std::filesystem::path& file, const std::atomic<bool>& stop) {
    std::unique_ptr<StillReader> reader(new StillReader(stop));
    const std::u8string name = file.u8string();
    if (avformat_open_input(&reader->format_, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0 || avformat_find_stream_info(reader->format_, nullptr) < 0) return nullptr;
    return reader->Begin() ? std::move(reader) : nullptr;
}

std::unique_ptr<StillReader> StillReader::Open(const Photon::FilmAddress& film, std::stop_token cancel, const std::atomic<bool>& stop) {
    // A torrent's pictures would each take pieces from the playing.
    if (Photon::IsMagnet(film.url)) return nullptr;
    std::unique_ptr<StillReader> reader(new StillReader(stop));
    Photon::Failure failure;
    using std::chrono::milliseconds;
    reader->film_ = Photon::RemoteFilm::Open(film, std::move(cancel), &failure, {.open = milliseconds(10000), .silence = milliseconds(5000), .reconnectSeconds = 2, .read = milliseconds(8000)});
    if (!reader->film_) return nullptr;
    reader->format_ = reader->film_->Format();
    const std::string_view kind = reader->format_->iformat->name;
    if (kind.starts_with("hls") || kind.starts_with("dash")) return nullptr;
    return reader->Begin() ? std::move(reader) : nullptr;
}

bool StillReader::Begin() {
    frame_ = av_frame_alloc(), packet_ = av_packet_alloc();
    const AVCodec* codec = nullptr;
    index_ = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (index_ < 0 || codec == nullptr) return false;
    decoder_ = avcodec_alloc_context3(codec);
    if (decoder_ == nullptr || avcodec_parameters_to_context(decoder_, format_->streams[index_]->codecpar) < 0) return false;
    decoder_->thread_count = 1;
    // Only the key pictures are decoded: the one the seek lands on is the one taken.
    decoder_->skip_frame = AVDISCARD_NONKEY;
    // Nor is what goes with them read, where a file keeps it apart.
    for (unsigned i = 0; i < format_->nb_streams; ++i)
        if (static_cast<int>(i) != index_) format_->streams[i]->discard = AVDISCARD_ALL;
    return avcodec_open2(decoder_, codec, nullptr) >= 0;
}

bool StillReader::SeekTo(double seconds) {
    if (film_) return !film_->Seek(seconds);
    return av_seek_frame(format_, index_, static_cast<std::int64_t>(std::llround(seconds / av_q2d(format_->streams[index_]->time_base))), AVSEEK_FLAG_BACKWARD) >= 0;
}

bool StillReader::Read() {
    Photon::Failure failure;
    return film_ ? film_->Read(packet_, &failure) == Photon::RemoteFilm::Got::Packet : av_read_frame(format_, packet_) >= 0;
}

StillReader::~StillReader() {
    if (scaler_ != nullptr) sws_freeContext(scaler_);
    av_packet_free(&packet_);
    av_frame_free(&frame_);
    if (decoder_ != nullptr) avcodec_free_context(&decoder_);
    if (!film_ && format_ != nullptr) avformat_close_input(&format_);
}

double StillReader::Duration() const { return format_->duration > 0 ? static_cast<double>(format_->duration) / AV_TIME_BASE : 0.0; }

FilmFacts StillReader::Facts() const {
    FilmFacts facts;
    const auto tag = [](const AVStream& stream, const char* name) {
        const AVDictionaryEntry* const entry = av_dict_get(stream.metadata, name, nullptr, 0);
        return std::string(entry != nullptr ? entry->value : "");
    };
    const auto codec = [](const AVStream& stream) {
        constexpr std::pair<AVCodecID, const char*> kNames[] = {
            {AV_CODEC_ID_H264, "H.264"}, {AV_CODEC_ID_HEVC, "HEVC"}, {AV_CODEC_ID_AV1, "AV1"}, {AV_CODEC_ID_VP9, "VP9"}, {AV_CODEC_ID_MPEG4, "MPEG-4"}, {AV_CODEC_ID_AAC, "AAC"},
            {AV_CODEC_ID_AC3, "Dolby Digital"}, {AV_CODEC_ID_EAC3, "Dolby Digital Plus"}, {AV_CODEC_ID_TRUEHD, "Dolby TrueHD"}, {AV_CODEC_ID_DTS, "DTS"}, {AV_CODEC_ID_FLAC, "FLAC"},
            {AV_CODEC_ID_OPUS, "Opus"}, {AV_CODEC_ID_MP3, "MP3"}};
        for (const auto& [id, name] : kNames)
            if (id == stream.codecpar->codec_id) return std::string(name);
        return std::string(avcodec_get_name(stream.codecpar->codec_id));
    };
    for (unsigned i = 0; i < format_->nb_streams; ++i) {
        const AVStream& stream = *format_->streams[i];
        if (static_cast<int>(i) == index_) facts.width = stream.codecpar->width, facts.height = stream.codecpar->height, facts.codec = codec(stream);
        if (stream.codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            const int channels = stream.codecpar->ch_layout.nb_channels;
            const std::string places = channels == 1 ? " mono" : channels == 2 ? " stereo" : channels == 6 ? " 5.1" : channels == 8 ? " 7.1" : std::string();
            facts.sounds.push_back(TrackName({}, tag(stream, "language"), facts.sounds.size() + 1) + ", " + codec(stream) + places);
        }
        if (stream.codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE) facts.subtitles.push_back(TrackName(tag(stream, "title"), tag(stream, "language"), facts.subtitles.size() + 1));
    }
    return facts;
}

std::vector<double> StillReader::ChapterStarts() const {
    const double start = format_->start_time != AV_NOPTS_VALUE ? static_cast<double>(format_->start_time) / AV_TIME_BASE : 0.0;
    std::vector<double> starts;
    for (unsigned i = 0; i < format_->nb_chapters; ++i) starts.push_back(static_cast<double>(format_->chapters[i]->start) * av_q2d(format_->chapters[i]->time_base) - start);
    return starts;
}

// The stream is sought to the key picture and the first picture that comes out is taken: no more than one group of pictures is read.
std::shared_ptr<const Glassier::Image> StillReader::Take(double seconds, int width, int height, bool fit) {
    const double start = format_->start_time != AV_NOPTS_VALUE ? static_cast<double>(format_->start_time) / AV_TIME_BASE : 0.0;
    // A picture's own file is not sought in: its one packet is already read, and a seek drops it.
    const std::string_view kind = format_->iformat->name;
    if (!kind.starts_with("image2") && !kind.ends_with("_pipe") && !SeekTo(seconds + start)) return nullptr;
    avcodec_flush_buffers(decoder_);
    bool got = false;
    // No more than a few hundred packets: a stream that gives no picture by then is left without one.
    for (int read = 0; read < 600 && !got && !stop_ && Read(); ++read) {
        if (packet_->stream_index == index_ && (packet_->flags & AV_PKT_FLAG_KEY) != 0 && avcodec_send_packet(decoder_, packet_) >= 0) {
            // The decoder holds a picture back for the ones that would come before it: the end of the stream is told, and it gives it.
            got = avcodec_receive_frame(decoder_, frame_) >= 0;
            if (!got) avcodec_send_packet(decoder_, nullptr), got = avcodec_receive_frame(decoder_, frame_) >= 0;
            if (!got) avcodec_flush_buffers(decoder_);
        }
        av_packet_unref(packet_);
    }
    if (!got || frame_->width <= 0 || frame_->height <= 0) return nullptr;
    // Scaled to cover the frame (the sample's shape counted), the middle kept.
    const PictureLight light = LightOf(frame_);
    const ToneMap tone(light);
    const double aspect = frame_->sample_aspect_ratio.num > 0 && frame_->sample_aspect_ratio.den > 0 ? av_q2d(frame_->sample_aspect_ratio) : 1.0;
    const double shownWidth = frame_->width * aspect;
    const double across = width / shownWidth, down = static_cast<double>(height) / frame_->height, k = fit ? std::min(across, down) : std::max(across, down);
    if (fit) width = std::max(static_cast<int>(std::lround(shownWidth * k)), 1), height = std::max(static_cast<int>(std::lround(frame_->height * k)), 1);
    const int scaledWidth = std::max(static_cast<int>(std::ceil(shownWidth * k)), width), scaledHeight = std::max(static_cast<int>(std::ceil(frame_->height * k)), height);
    scaler_ = sws_getCachedContext(scaler_, frame_->width, frame_->height, static_cast<AVPixelFormat>(frame_->format), scaledWidth, scaledHeight, AV_PIX_FMT_RGBA64,
                                  SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (scaler_ == nullptr) {
        av_frame_unref(frame_);
        return nullptr;
    }
    // The film's matrix (a high definition picture's is BT.709's) and its range, to full range RGB.
    const int matrix = frame_->colorspace != AVCOL_SPC_UNSPECIFIED ? frame_->colorspace : frame_->height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
    sws_setColorspaceDetails(scaler_, sws_getCoefficients(matrix), frame_->color_range == AVCOL_RANGE_JPEG ? 1 : 0, sws_getCoefficients(AVCOL_SPC_BT709), 1, 0, 1 << 16,
                             1 << 16);
    std::vector<std::uint16_t> words(static_cast<std::size_t>(scaledWidth) * scaledHeight * 4);
    std::uint8_t* planes[4] = {reinterpret_cast<std::uint8_t*>(words.data()), nullptr, nullptr, nullptr};
    int strides[4] = {scaledWidth * 8, 0, 0, 0};
    sws_scale(scaler_, frame_->data, frame_->linesize, 0, frame_->height, planes, strides);
    av_frame_unref(frame_);
    auto picture = std::make_shared<Glassier::Image>(Glassier::Image::Make(width, height));
    const int left = (scaledWidth - width) / 2, top = (scaledHeight - height) / 2;
    for (int y = 0; y < height; ++y) {
        const std::uint16_t* from = words.data() + (static_cast<std::size_t>(y + top) * scaledWidth + left) * 4;
        float* to = picture->rgba.data() + static_cast<std::size_t>(y) * width * 4;
        for (int x = 0; x < width; ++x, from += 4, to += 4) {
            std::array<float, 3> rgb = {from[0] / 65535.0f, from[1] / 65535.0f, from[2] / 65535.0f};
            if (light.High()) rgb = tone.Apply(rgb);
            const float clear = fit ? from[3] / 65535.0f : 1.0f;
            to[0] = rgb[0] * clear, to[1] = rgb[1] * clear, to[2] = rgb[2] * clear, to[3] = clear;
        }
    }
    return picture;
}

} // namespace Lumen
