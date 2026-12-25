#pragma once

// Pictures of a film taken apart from its playing, decoded in memory and kept small: a chapter's, or the one where a film was left.
#include <Glassier/Types.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <vector>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace Lumen {

class StillReader {
public:
    // Null when the file cannot be opened or has no pictures. `stop` ends a reading that goes on; it outlives the reader.
    static std::unique_ptr<StillReader> Open(const std::filesystem::path& file, const std::atomic<bool>& stop);
    ~StillReader();
    StillReader(const StillReader&) = delete;
    StillReader& operator=(const StillReader&) = delete;

    double Duration() const;                      // seconds, 0 when the file does not say
    std::vector<double> ChapterStarts() const;    // seconds, as Take has them
    // The key picture at or before `seconds` of the film, covering `width` x `height` pixels (cut about its middle); null without one.
    std::shared_ptr<const Glassier::Image> Take(double seconds, int width, int height);

private:
    explicit StillReader(const std::atomic<bool>& stop) : stop_(stop) {}
    const std::atomic<bool>& stop_;
    AVFormatContext* format_ = nullptr;
    AVCodecContext* decoder_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* packet_ = nullptr;
    SwsContext* scaler_ = nullptr;
    int index_ = -1;
};

} // namespace Lumen
