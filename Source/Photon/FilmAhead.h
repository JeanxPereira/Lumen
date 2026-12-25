#pragma once

// A film from the network read ahead of its playing, on a thread of its own: what waits here is what the playing lives on while the
// connection is slow or made again.

#include "Photon/Network.h"

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace Lumen::Photon {

struct AheadLimits {
    double seconds = 60.0;
    std::size_t bytes = 96u << 20;
};

class FilmAhead {
public:
    explicit FilmAhead(std::unique_ptr<RemoteFilm> film, AheadLimits limits = {});
    // A wait for the network is given up, which may take a moment.
    ~FilmAhead();
    FilmAhead(const FilmAhead&) = delete;
    FilmAhead& operator=(const FilmAhead&) = delete;

    // The caller's to change (which streams are read) before Go and from Halt until the next Go, and only to look at meanwhile: a stream
    // found on the way makes FFmpeg move its list of them.
    AVFormatContext* Format() const { return film_->Format(); }
    // Reading begins, at `seconds` of the file's own time when given.
    void Go(std::optional<double> seconds);
    // It rests, and what was read is dropped.
    void Halt();

    // Never waits. Nothing: it is still to come. End and Failed only after every packet before them.
    enum class Got { Packet, Nothing, End, Failed };
    Got Take(AVPacket* packet, Failure* failure);

    struct Waiting {
        std::size_t packets = 0;
        double seconds = 0.0;   // of the picture, or of the sound of a film without one
        bool all = false;       // no more comes before some is taken: there is no room, the film was read to its end or was lost
    };
    Waiting Has() const;

private:
    struct Packet {
        AVPacket* packet = nullptr;
        std::optional<double> time;   // of the stream the seconds are counted by
    };
    void Run();
    void Drop();
    bool Full() const;
    double Seconds() const;

    std::unique_ptr<RemoteFilm> film_;
    const AheadLimits limits_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Packet> packets_;
    std::size_t bytes_ = 0;
    std::optional<double> taken_, last_;   // the times of the packet given last and of the last one read
    std::optional<double> seek_;
    std::optional<Failure> over_;          // reading ended: a failure, or none at the film's end
    int lead_ = -1;                        // the stream the seconds are counted by
    bool going_ = false, resting_ = true, stop_ = false, gone_ = false;
    std::thread thread_;
};

} // namespace Lumen::Photon
