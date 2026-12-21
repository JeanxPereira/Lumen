#pragma once

// A picture for each chapter of a film: the picture at the chapter's start, decoded apart from the playing on a thread of its own and
// kept small. A file's chapters seldom carry artwork of their own, which is what the TV app's list shows; these stand in its place.

#include <Glassier/Types.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Lumen {

class ChapterPictures {
public:
    // Each picture covers `width` x `height` pixels (cut about its middle); `ready` is called on the decoding thread after each.
    ChapterPictures(std::filesystem::path file, int width, int height, std::function<void()> ready);
    ~ChapterPictures();
    ChapterPictures(const ChapterPictures&) = delete;
    ChapterPictures& operator=(const ChapterPictures&) = delete;

    // The chapter's picture, none until it is decoded (or when it could not be).
    std::shared_ptr<const Glassier::Image> At(std::size_t chapter) const;
    // How many are decoded: another count, another picture to show.
    std::size_t Count() const { return count_.load(); }

private:
    void Decode(const std::filesystem::path& file, int width, int height);

    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<const Glassier::Image>> pictures_;
    std::atomic<std::size_t> count_{0};
    std::atomic<bool> stop_{false};
    std::function<void()> ready_;
    std::thread thread_;
};

} // namespace Lumen
