#include "Media/ChapterPictures.h"

#include "Media/FrameLight.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace Lumen {

ChapterPictures::ChapterPictures(std::filesystem::path file, int width, int height, std::function<void()> ready) : ready_(std::move(ready)) {
    thread_ = std::thread([this, file = std::move(file), width, height] { Decode(file, width, height); });
}

ChapterPictures::~ChapterPictures() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

std::shared_ptr<const Glassier::Image> ChapterPictures::At(std::size_t chapter) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return chapter < pictures_.size() ? pictures_[chapter] : nullptr;
}

// The file opened a second time, its picture stream decoded in memory: for each chapter the stream is sought to the key picture at
// or before the chapter's start and the first picture that comes out is taken, so no chapter costs more than one group of pictures.
void ChapterPictures::Decode(const std::filesystem::path& file, int width, int height) {
    AVFormatContext* format = nullptr;
    AVCodecContext* decoder = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    SwsContext* scaler = nullptr;
    const std::u8string name = file.u8string();
    const auto done = [&] {
        if (scaler != nullptr) sws_freeContext(scaler);
        av_packet_free(&packet);
        av_frame_free(&frame);
        if (decoder != nullptr) avcodec_free_context(&decoder);
        if (format != nullptr) avformat_close_input(&format);
    };
    if (avformat_open_input(&format, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0 || avformat_find_stream_info(format, nullptr) < 0) return done();
    const AVCodec* codec = nullptr;
    const int index = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (index < 0 || codec == nullptr || format->nb_chapters == 0) return done();
    const AVStream* stream = format->streams[index];
    decoder = avcodec_alloc_context3(codec);
    if (decoder == nullptr || avcodec_parameters_to_context(decoder, stream->codecpar) < 0) return done();
    decoder->thread_count = 1;
    // Only the key pictures are decoded: the one the seek lands on is the one taken.
    decoder->skip_frame = AVDISCARD_NONKEY;
    if (avcodec_open2(decoder, codec, nullptr) < 0) return done();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pictures_.assign(format->nb_chapters, nullptr);
    }
    for (unsigned chapter = 0; chapter < format->nb_chapters && !stop_; ++chapter) {
        const AVChapter* entry = format->chapters[chapter];
        const std::int64_t at = av_rescale_q(entry->start, entry->time_base, stream->time_base);
        if (av_seek_frame(format, index, at, AVSEEK_FLAG_BACKWARD) < 0) continue;
        avcodec_flush_buffers(decoder);
        bool got = false;
        // No more than a few hundred packets a chapter: a stream that gives no picture by then is left without one.
        for (int read = 0; read < 600 && !got && !stop_ && av_read_frame(format, packet) >= 0; ++read) {
            if (packet->stream_index == index && (packet->flags & AV_PKT_FLAG_KEY) != 0 && avcodec_send_packet(decoder, packet) >= 0) {
                // The decoder holds a picture back for the ones that would come before it: the end of the stream is told, and it gives it.
                got = avcodec_receive_frame(decoder, frame) >= 0;
                if (!got) avcodec_send_packet(decoder, nullptr), got = avcodec_receive_frame(decoder, frame) >= 0;
                if (!got) avcodec_flush_buffers(decoder);
            }
            av_packet_unref(packet);
        }
        if (!got || frame->width <= 0 || frame->height <= 0) continue;
        // Scaled to cover the frame (the sample's shape counted), the middle kept.
        const PictureLight light = LightOf(frame);
        const ToneMap tone(light);
        const double aspect = frame->sample_aspect_ratio.num > 0 && frame->sample_aspect_ratio.den > 0 ? av_q2d(frame->sample_aspect_ratio) : 1.0;
        const double shownWidth = frame->width * aspect;
        const double k = std::max(width / shownWidth, static_cast<double>(height) / frame->height);
        const int scaledWidth = std::max(static_cast<int>(std::ceil(shownWidth * k)), width), scaledHeight = std::max(static_cast<int>(std::ceil(frame->height * k)), height);
        scaler = sws_getCachedContext(scaler, frame->width, frame->height, static_cast<AVPixelFormat>(frame->format), scaledWidth, scaledHeight, AV_PIX_FMT_RGBA64,
                                      SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (scaler == nullptr) {
            av_frame_unref(frame);
            continue;
        }
        // The film's matrix (a high definition picture's is BT.709's) and its range, to full range RGB.
        const int matrix = frame->colorspace != AVCOL_SPC_UNSPECIFIED ? frame->colorspace : frame->height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
        sws_setColorspaceDetails(scaler, sws_getCoefficients(matrix), frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0, sws_getCoefficients(AVCOL_SPC_BT709), 1, 0, 1 << 16,
                                 1 << 16);
        std::vector<std::uint16_t> words(static_cast<std::size_t>(scaledWidth) * scaledHeight * 4);
        std::uint8_t* planes[4] = {reinterpret_cast<std::uint8_t*>(words.data()), nullptr, nullptr, nullptr};
        int strides[4] = {scaledWidth * 8, 0, 0, 0};
        sws_scale(scaler, frame->data, frame->linesize, 0, frame->height, planes, strides);
        av_frame_unref(frame);
        auto picture = std::make_shared<Glassier::Image>(Glassier::Image::Make(width, height));
        const int left = (scaledWidth - width) / 2, top = (scaledHeight - height) / 2;
        for (int y = 0; y < height; ++y) {
            const std::uint16_t* from = words.data() + (static_cast<std::size_t>(y + top) * scaledWidth + left) * 4;
            float* to = picture->rgba.data() + static_cast<std::size_t>(y) * width * 4;
            for (int x = 0; x < width; ++x, from += 4, to += 4) {
                std::array<float, 3> rgb = {from[0] / 65535.0f, from[1] / 65535.0f, from[2] / 65535.0f};
                if (light.High()) rgb = tone.Apply(rgb);
                to[0] = rgb[0], to[1] = rgb[1], to[2] = rgb[2], to[3] = 1.0f;
            }
        }
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            pictures_[chapter] = std::move(picture);
        }
        ++count_;
        if (ready_) ready_();
    }
    done();
}

} // namespace Lumen
