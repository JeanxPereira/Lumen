#include "Media/ChapterPictures.h"

#include "Media/StillReader.h"

#include <utility>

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

// The file opened a second time, on this thread.
void ChapterPictures::Decode(const std::filesystem::path& file, int width, int height) {
    const std::unique_ptr<StillReader> reader = StillReader::Open(file, stop_);
    if (!reader) return;
    const std::vector<double> starts = reader->ChapterStarts();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pictures_.assign(starts.size(), nullptr);
    }
    for (std::size_t chapter = 0; chapter < starts.size() && !stop_; ++chapter) {
        std::shared_ptr<const Glassier::Image> picture = reader->Take(starts[chapter], width, height);
        if (!picture) continue;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            pictures_[chapter] = std::move(picture);
        }
        ++count_;
        if (ready_) ready_();
    }
}

} // namespace Lumen
