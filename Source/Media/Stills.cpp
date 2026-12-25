#include "Media/Stills.h"

#include "Media/StillReader.h"

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>
#include <vector>

namespace Lumen {

using Glassier::Image;

Stills::Stills(std::function<void()> ready, int threads) : ready_(std::move(ready)) {
    for (int i = 0; i < threads; ++i) threads_.emplace_back([this] { Run(); });
}

Stills::~Stills() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    fetching_.request_stop();
    wanted_.notify_all();
    for (std::thread& thread : threads_) thread.join();
}

void Stills::Ask(StillRequest request, bool first) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!found_.emplace(request.key, nullptr).second) {
            const auto waits = std::ranges::find(waiting_, request.key, &StillRequest::key);
            if (first && waits != waiting_.end()) std::rotate(waiting_.begin(), waits, waits + 1);
            return;
        }
        if (first) waiting_.push_front(std::move(request));
        else waiting_.push_back(std::move(request));
    }
    wanted_.notify_all();
}

std::shared_ptr<const Still> Stills::Find(const std::string& key) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto found = found_.find(key);
    return found != found_.end() ? found->second : nullptr;
}

void Stills::Forget(const std::string& key) {
    const std::lock_guard<std::mutex> lock(mutex_);
    found_.erase(key);
    std::erase_if(waiting_, [&](const StillRequest& request) { return request.key == key; });
}

void Stills::Run() {
    while (true) {
        StillRequest request;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wanted_.wait(lock, [&] { return stop_ || !waiting_.empty(); });
            if (stop_) return;
            request = std::move(waiting_.front());
            waiting_.pop_front();
        }
        auto still = std::make_shared<Still>();
        if (request.fetch) request.file = request.fetch(fetching_.get_token());
        std::error_code failed;
        still->missing = !std::filesystem::exists(request.file, failed);
        if (!still->missing)
            if (const std::unique_ptr<StillReader> reader = StillReader::Open(request.file, stop_)) {
                still->duration = reader->Duration(), still->facts = reader->Facts();
                still->picture = reader->Take(request.part > 0.0 ? still->duration * request.part : request.seconds, request.width, request.height, request.fit);
            }
        if (stop_) return;
        if (request.glow && still->picture) still->glow = std::make_shared<const Image>(GlowOf(*still->picture));
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto place = found_.find(request.key);
            if (place != found_.end()) place->second = std::move(still);   // forgotten meanwhile: not kept
        }
        if (ready_) ready_();
    }
}

Image GlowOf(const Image& picture) {
    constexpr int kWidth = 160, kHeight = 90, kReach = 14, kPasses = 3;
    constexpr double kPart = 0.6;                            // the picture's part of the room
    constexpr float kLight = 0.75f, kColour = 2.0f;          // how bright, and how far from grey
    Image glow = Image::Make(kWidth, kHeight);
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) {
            float* to = &glow.rgba[static_cast<std::size_t>(y * kWidth + x) * 4];
            to[3] = 1.0f;
            const double u = ((x + 0.5) / kWidth - 0.5) / kPart + 0.5, v = ((y + 0.5) / kHeight - 0.5) / kPart + 0.5;
            if (u < 0.0 || u >= 1.0 || v < 0.0 || v >= 1.0) continue;
            const float* from = &picture.rgba[(static_cast<std::size_t>(v * picture.height) * picture.width + static_cast<std::size_t>(u * picture.width)) * 4];
            const float grey = 0.2126f * from[0] + 0.7152f * from[1] + 0.0722f * from[2];
            for (int i = 0; i < 3; ++i) to[i] = std::clamp((grey + (from[i] - grey) * kColour) * kLight, 0.0f, 1.0f);
        }
    // Boxes one after another are near a Gaussian; past the edges the room is dark.
    std::vector<float> line;
    const auto spread = [&](int count, int stride, std::size_t at) {
        line.assign(static_cast<std::size_t>(count), 0.0f);
        for (int i = 0; i < count; ++i) line[static_cast<std::size_t>(i)] = glow.rgba[at + static_cast<std::size_t>(i) * stride];
        float sum = 0.0f;
        for (int i = 0; i < kReach && i < count; ++i) sum += line[static_cast<std::size_t>(i)];
        for (int i = 0; i < count; ++i) {
            if (i + kReach < count) sum += line[static_cast<std::size_t>(i + kReach)];
            if (i - kReach - 1 >= 0) sum -= line[static_cast<std::size_t>(i - kReach - 1)];
            glow.rgba[at + static_cast<std::size_t>(i) * stride] = std::max(sum, 0.0f) / (2 * kReach + 1);
        }
    };
    for (int pass = 0; pass < kPasses; ++pass)
        for (int c = 0; c < 3; ++c) {
            for (int y = 0; y < kHeight; ++y) spread(kWidth, 4, static_cast<std::size_t>(y * kWidth) * 4 + c);
            for (int x = 0; x < kWidth; ++x) spread(kHeight, kWidth * 4, static_cast<std::size_t>(x) * 4 + c);
        }
    return glow;
}

} // namespace Lumen
