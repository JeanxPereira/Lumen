#pragma once

// Pictures of a film taken apart from its playing, decoded in memory and kept small: a chapter's, or the one where a film was left.
#include "Photon/Network.h"

#include <Glassier/Types.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace Lumen {

// What a film's file is made of.
struct FilmFacts {
    int width = 0, height = 0;
    std::string codec;                               // the pictures': "H.264"
    std::vector<std::string> sounds, subtitles;      // the tracks' names
    bool operator==(const FilmFacts&) const = default;
};

class StillReader {
public:
    // Null when the file cannot be opened or has no pictures. `stop` ends a reading that goes on; it outlives the reader.
    static std::unique_ptr<StillReader> Open(const std::filesystem::path& file, const std::atomic<bool>& stop);
    // The same from a server, by a connection of its own, and not of a playlist, whose pieces are read whole; `cancel` ends what waits for the network.
    static std::unique_ptr<StillReader> Open(const Photon::FilmAddress& film, std::stop_token cancel, const std::atomic<bool>& stop);
    ~StillReader();
    StillReader(const StillReader&) = delete;
    StillReader& operator=(const StillReader&) = delete;

    double Duration() const;                      // seconds, 0 when the file does not say
    std::vector<double> ChapterStarts() const;    // seconds, as Take has them
    FilmFacts Facts() const;
    // The key picture at or before `seconds` of the film, covering `width` x `height` pixels (cut about its middle), or with `fit` whole
    // within them and as clear as it is; null without one. A picture's file has its picture at 0.
    std::shared_ptr<const Glassier::Image> Take(double seconds, int width, int height, bool fit = false);

private:
    explicit StillReader(const std::atomic<bool>& stop) : stop_(stop) {}
    bool Begin();
    bool SeekTo(double seconds);
    bool Read();
    const std::atomic<bool>& stop_;
    std::unique_ptr<Photon::RemoteFilm> film_;   // a server's: format_ is its own
    AVFormatContext* format_ = nullptr;
    AVCodecContext* decoder_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* packet_ = nullptr;
    SwsContext* scaler_ = nullptr;
    int index_ = -1;
};

} // namespace Lumen
