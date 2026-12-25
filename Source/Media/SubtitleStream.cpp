#include "Media/SubtitleStream.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace Lumen {

namespace {

std::string Utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

bool IsUtf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto byte = static_cast<unsigned char>(text[i++]);
        if (byte < 0x80) continue;
        std::size_t more = (byte >> 5) == 6 ? 1 : (byte >> 4) == 14 ? 2 : (byte >> 3) == 30 ? 3 : 0;
        if (more == 0) return false;
        for (; more > 0; --more, ++i)
            if (i >= text.size() || (static_cast<unsigned char>(text[i]) >> 6) != 2) return false;
    }
    return true;
}

// A picture of palette indices as premultiplied colours.
std::shared_ptr<const Glassier::Image> ImageOf(const AVSubtitleRect& rect) {
    auto image = std::make_shared<Glassier::Image>(Glassier::Image::Make(rect.w, rect.h));
    std::array<std::uint32_t, 256> palette{};
    std::copy_n(reinterpret_cast<const std::uint32_t*>(rect.data[1]), std::clamp(rect.nb_colors, 0, 256), palette.begin());
    float* out = image->rgba.data();
    for (int y = 0; y < rect.h; ++y) {
        const std::uint8_t* row = rect.data[0] + static_cast<std::ptrdiff_t>(y) * rect.linesize[0];
        for (int x = 0; x < rect.w; ++x, out += 4) {
            const std::uint32_t argb = palette[row[x]];
            const float alpha = static_cast<float>(argb >> 24) / 255.0f;
            out[0] = static_cast<float>((argb >> 16) & 255) / 255.0f * alpha;
            out[1] = static_cast<float>((argb >> 8) & 255) / 255.0f * alpha;
            out[2] = static_cast<float>(argb & 255) / 255.0f * alpha;
            out[3] = alpha;
        }
    }
    return image;
}

} // namespace

std::unique_ptr<SubtitleDecoder> SubtitleDecoder::Open(const AVStream* stream, int width, int height, const char* encoding) {
    const AVCodec* const codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (codec == nullptr || stream->codecpar->codec_type != AVMEDIA_TYPE_SUBTITLE) return nullptr;
    std::unique_ptr<SubtitleDecoder> made(new SubtitleDecoder);
    made->context_ = avcodec_alloc_context3(codec);
    if (made->context_ == nullptr || avcodec_parameters_to_context(made->context_, stream->codecpar) < 0) return nullptr;
    made->context_->pkt_timebase = stream->time_base;
    if (encoding != nullptr) av_opt_set(made->context_, "sub_charenc", encoding, 0);
    if (avcodec_open2(made->context_, codec, nullptr) < 0) return nullptr;
    const AVCodecDescriptor* const kind = avcodec_descriptor_get(stream->codecpar->codec_id);
    made->pictures_ = kind != nullptr && (kind->props & AV_CODEC_PROP_BITMAP_SUB) != 0;
    made->width_ = width, made->height_ = height;
    return made;
}

SubtitleDecoder::~SubtitleDecoder() {
    if (context_ != nullptr) avcodec_free_context(&context_);
}

void SubtitleDecoder::Flush() { avcodec_flush_buffers(context_); }

std::optional<Subtitle> SubtitleDecoder::Decode(const AVPacket* packet, double origin) {
    AVSubtitle decoded{};
    int got = 0;
    if (avcodec_decode_subtitle2(context_, &decoded, &got, packet) < 0 || got == 0) return std::nullopt;
    const double step = av_q2d(context_->pkt_timebase);
    const double base = decoded.pts != AV_NOPTS_VALUE ? static_cast<double>(decoded.pts) / AV_TIME_BASE
                        : packet->pts != AV_NOPTS_VALUE ? static_cast<double>(packet->pts) * step
                                                        : origin;
    Subtitle cue;
    cue.start = base - origin + decoded.start_display_time / 1000.0;
    if (decoded.end_display_time != 0 && decoded.end_display_time != std::numeric_limits<std::uint32_t>::max()) cue.end = base - origin + decoded.end_display_time / 1000.0;
    else if (packet->duration > 0) cue.end = cue.start + static_cast<double>(packet->duration) * step;
    else cue.end = Subtitle::kOpen;
    // The canvas the pictures are placed on: the stream's own, else the film's.
    const double width = context_->width > 0 ? context_->width : width_, height = context_->height > 0 ? context_->height : height_;
    for (unsigned i = 0; i < decoded.num_rects; ++i) {
        const AVSubtitleRect& rect = *decoded.rects[i];
        if (rect.type == SUBTITLE_BITMAP) {
            if (rect.w <= 0 || rect.h <= 0 || rect.data[0] == nullptr || rect.data[1] == nullptr || width <= 0.0 || height <= 0.0) continue;
            cue.pictures.push_back({{rect.x / width, rect.y / height, rect.w / width, rect.h / height}, ImageOf(rect), "subtitle" + std::to_string(++made_)});
        } else {
            const std::string text = rect.ass != nullptr ? SubtitleTextOf(rect.ass) : rect.text != nullptr ? rect.text : "";
            if (!text.empty()) cue.text += (cue.text.empty() ? "" : "\n") + text;
        }
    }
    avsubtitle_free(&decoded);
    return cue;
}

std::vector<SubtitleFile> SubtitleFilesOf(const std::filesystem::path& film) {
    std::vector<SubtitleFile> found;
    std::error_code failure;
    const std::filesystem::path folder = film.has_parent_path() ? film.parent_path() : std::filesystem::path(".");
    const std::string stem = Utf8(film.stem());
    for (std::filesystem::directory_iterator it(folder, failure), end; !failure && it != end; it.increment(failure)) {
        std::string extension = Utf8(it->path().extension());
        std::ranges::transform(extension, extension.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (extension != ".srt" && extension != ".vtt" && extension != ".ass" && extension != ".ssa") continue;
        const std::optional<std::string> tag = BesideTag(stem, Utf8(it->path().stem()));
        if (!tag) continue;
        SubtitleTrack track;
        track.beside = true;
        // A tag that is a language's code is the language; any other is the title.
        (LanguageName(*tag) != *tag ? track.language : track.title) = *tag;
        found.push_back({std::move(track), it->path()});
    }
    std::ranges::sort(found, {}, &SubtitleFile::path);
    return found;
}

SubtitleCues ReadSubtitleFile(const std::filesystem::path& file, const std::string& language) {
    std::ifstream in(file, std::ios::binary);
    return ReadSubtitleText(std::string((std::istreambuf_iterator<char>(in)), {}), language, Utf8(file.extension()));
}

SubtitleCues ReadSubtitleText(std::string bytes, const std::string& language, const std::string& extension) {
    SubtitleCues cues;
    if (bytes.empty()) return cues;
    // A file with a byte order mark tells its encoding itself.
    const bool marked = bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF");
    const char* const encoding = !marked && !IsUtf8(bytes) ? LegacyEncoding(language) : nullptr;
    struct Bytes {
        std::string text;
        std::size_t at = 0;
        static int Read(void* self, std::uint8_t* to, int size) {
            auto& from = *static_cast<Bytes*>(self);
            const std::size_t count = std::min(static_cast<std::size_t>(size), from.text.size() - from.at);
            if (count == 0) return AVERROR_EOF;
            std::memcpy(to, from.text.data() + from.at, count);
            from.at += count;
            return static_cast<int>(count);
        }
        static std::int64_t Seek(void* self, std::int64_t offset, int whence) {
            auto& from = *static_cast<Bytes*>(self);
            const auto size = static_cast<std::int64_t>(from.text.size());
            if ((whence & AVSEEK_SIZE) != 0) return size;
            const std::int64_t to = offset + ((whence & ~AVSEEK_FORCE) == SEEK_CUR ? static_cast<std::int64_t>(from.at) : (whence & ~AVSEEK_FORCE) == SEEK_END ? size : 0);
            if (to < 0 || to > size) return AVERROR(EINVAL);
            from.at = static_cast<std::size_t>(to);
            return to;
        }
    } from{std::move(bytes)};
    constexpr int kPiece = 16384;
    AVIOContext* input = avio_alloc_context(static_cast<unsigned char*>(av_malloc(kPiece)), kPiece, 0, &from, &Bytes::Read, nullptr, &Bytes::Seek);
    AVFormatContext* format = avformat_alloc_context();
    format->pb = input;
    // A playlist, which names files and addresses for FFmpeg to open, is not one of these.
    AVDictionary* options = nullptr;
    av_dict_set(&options, "format_whitelist", "srt,webvtt,ass", 0);
    const bool opened = avformat_open_input(&format, ("subtitles" + extension).c_str(), nullptr, &options) >= 0;   // it frees the context when it fails
    av_dict_free(&options);
    if (opened && avformat_find_stream_info(format, nullptr) >= 0 && format->nb_streams > 0) {
        if (const std::unique_ptr<SubtitleDecoder> decoder = SubtitleDecoder::Open(format->streams[0], 0, 0, encoding)) {
            AVPacket* packet = av_packet_alloc();
            while (av_read_frame(format, packet) >= 0) {
                if (packet->stream_index == 0)
                    if (std::optional<Subtitle> cue = decoder->Decode(packet, 0.0); cue && !cue->text.empty()) cues.Add(std::move(*cue));
                av_packet_unref(packet);
            }
            av_packet_free(&packet);
        }
    }
    if (opened) avformat_close_input(&format);
    av_freep(&input->buffer);
    avio_context_free(&input);
    return cues;
}

} // namespace Lumen
