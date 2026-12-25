#include "Media/SeekPictures.h"

#include "Media/StillReader.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Lumen {

namespace {
constexpr std::size_t kKept = 64;   // of half a megabyte each
// A server is asked once the pointer rests: on its way along the bar it asks for nothing.
constexpr std::chrono::milliseconds kRest{150};
constexpr std::chrono::seconds kIdle{10};   // and its connection, which is one more beside the film's, is not held for longer than this
constexpr int kRefusals = 2;                // one after another: it is asked no more
} // namespace

double SeekPictureStep(double duration, bool remote) { return std::max(duration / (remote ? 120.0 : 400.0), 1.0); }

SeekPictures::SeekPictures(Place place, double duration, int width, int height, std::function<void()> ready)
    : place_(std::move(place)), step_(SeekPictureStep(duration, place_.Remote())), width_(width), height_(height), ready_(std::move(ready)) {}

SeekPictures::~SeekPictures() {
    stop_ = true;
    stopping_.request_stop();
    if (thread_.joinable()) thread_.join();
}

const SeekPictures::Taken* SeekPictures::Find(long long number) const {
    const auto at = std::ranges::find(kept_, number, &Taken::number);
    return at != kept_.end() ? &*at : nullptr;
}

SeekPictures::Taken SeekPictures::At(double seconds) {
    const auto number = static_cast<long long>(std::max(seconds, 0.0) / step_);
    const std::lock_guard<std::mutex> lock(mutex_);
    if (const Taken* const taken = Find(number)) {
        wanted_.reset();
        if (taken->picture) last_ = *taken;
    } else if (!failed_ && wanted_ != number) {
        wanted_ = number;
        if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
        asked_.notify_one();
    }
    return last_;
}

void SeekPictures::Leave() {
    const std::lock_guard<std::mutex> lock(mutex_);
    wanted_.reset();
    asked_.notify_one();
}

void SeekPictures::Run() {
    const std::stop_token stop = stopping_.get_token();
    std::unique_ptr<StillReader> reader;
    int refusals = 0;
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stop.stop_requested()) {
        const auto asked = [this] { return wanted_.has_value(); };
        if (place_.Remote() && reader && !asked_.wait_for(lock, stop, kIdle, asked)) {
            lock.unlock();
            reader.reset();
            lock.lock();
        }
        if (!asked_.wait(lock, stop, asked)) return;
        const long long number = *wanted_;
        if (place_.Remote() && asked_.wait_for(lock, stop, kRest, [&] { return wanted_ != number; })) continue;
        if (stop.stop_requested()) return;
        lock.unlock();
        if (!reader) reader = place_.Remote() ? StillReader::Open(place_.address, stop, stop_) : StillReader::Open(place_.file, stop_);
        std::shared_ptr<const Glassier::Image> picture = reader ? reader->Take(static_cast<double>(number) * step_, width_, height_) : nullptr;
        lock.lock();
        refusals = picture ? 0 : refusals + 1;
        if (!reader || (place_.Remote() && refusals == kRefusals)) {
            failed_ = true;
            return;
        }
        if (wanted_ == number) wanted_.reset();
        if (picture) last_ = {number, picture};
        kept_.push_front({number, std::move(picture)});
        if (kept_.size() > kKept) kept_.pop_back();
        lock.unlock();
        ready_();
        lock.lock();
    }
}

} // namespace Lumen
