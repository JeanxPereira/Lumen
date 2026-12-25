#pragma once

// The film's pictures along its timeline, for the place the pointer is at: taken apart from the playing, on a thread of their own, only
// where they are asked for, and the last ones kept.
#include "Media/Place.h"

#include <Glassier/Types.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen {

// How far apart the pictures are in a film `duration` seconds long; farther from a server, where each costs a request.
double SeekPictureStep(double duration, bool remote);

class SeekPictures {
public:
    // Each covers `width` x `height` pixels; `ready` is called on the thread after each. The film is opened at the first that is asked for.
    SeekPictures(Place place, double duration, int width, int height, std::function<void()> ready);
    ~SeekPictures();
    SeekPictures(const SeekPictures&) = delete;
    SeekPictures& operator=(const SeekPictures&) = delete;

    struct Taken {
        long long number = -1;   // of the step it is at
        std::shared_ptr<const Glassier::Image> picture;
    };
    // The picture at a second, which is asked for when it is not there; until it comes, the last one that was. No picture before the first.
    Taken At(double seconds);
    // No longer wanted: what was not begun is left.
    void Leave();

private:
    void Run();
    const Taken* Find(long long number) const;

    const Place place_;
    const double step_;
    const int width_, height_;
    std::function<void()> ready_;
    std::mutex mutex_;
    std::condition_variable_any asked_;
    std::optional<long long> wanted_;
    std::deque<Taken> kept_;       // the last used in front; a null picture: there is none
    Taken last_;
    bool failed_ = false;          // the film did not open a second time
    std::atomic<bool> stop_{false};
    std::stop_source stopping_;
    std::thread thread_;           // begun at the first asked for
};

} // namespace Lumen
