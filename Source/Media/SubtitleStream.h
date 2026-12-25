#pragma once

// FFmpeg's subtitle decoders: a stream's packets, or a whole file's, made into cues.

#include "Media/Subtitles.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct AVCodecContext;
struct AVPacket;
struct AVStream;

namespace Lumen {

// One stream's decoder.
class SubtitleDecoder {
public:
    // `width` and `height` are the film's picture's, which a stream of pictures that does not say its own is placed in. Null when the
    // stream's subtitles cannot be decoded.
    static std::unique_ptr<SubtitleDecoder> Open(const AVStream* stream, int width, int height, const char* encoding = nullptr);
    ~SubtitleDecoder();
    SubtitleDecoder(const SubtitleDecoder&) = delete;
    SubtitleDecoder& operator=(const SubtitleDecoder&) = delete;

    // Whether the stream's subtitles are pictures rather than text.
    bool Pictures() const { return pictures_; }
    // What a packet holds: none, or a cue; one without a text or a picture only ends what was open. Times are the file's less `origin`.
    std::optional<Subtitle> Decode(const AVPacket* packet, double origin);
    void Flush();

private:
    SubtitleDecoder() = default;
    AVCodecContext* context_ = nullptr;
    bool pictures_ = false;
    int width_ = 0, height_ = 0;
    std::size_t made_ = 0;
};

// The subtitle files beside a film (Film.srt, Film.pt-BR.srt; .vtt, .ass and .ssa too), by their names.
struct SubtitleFile {
    SubtitleTrack track;
    std::filesystem::path path;
};
std::vector<SubtitleFile> SubtitleFilesOf(const std::filesystem::path& film);
// A subtitle file's cues; none when it cannot be read. A text that is not UTF-8 is taken as its language's Windows code page (LegacyEncoding).
SubtitleCues ReadSubtitleFile(const std::filesystem::path& file, const std::string& language = {});
// The same of a file's bytes, which may come from anywhere: they are read as SubRip, WebVTT or ASS and as nothing else. `extension` is what they are
// when they do not say it themselves.
SubtitleCues ReadSubtitleText(std::string bytes, const std::string& language, const std::string& extension = ".srt");

} // namespace Lumen
