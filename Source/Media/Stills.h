#pragma once

// Pictures of many films, each at a place of it, decoded one after another on a thread: what the start screen shows.
#include "Media/StillReader.h"

#include <Glassier/Types.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace Lumen {

struct Still {
    bool missing = false;                                 // the file is not there
    double duration = 0.0;                                // seconds, 0 when it is not known
    FilmFacts facts;                                      // what the file is made of
    std::shared_ptr<const Glassier::Image> picture;       // null for a sound alone, or a film that cannot be read
    std::shared_ptr<const Glassier::Image> glow;          // the picture's light on a dark room around it, when it was asked for
};

struct StillRequest {
    std::string key;
    std::filesystem::path file;
    double seconds = 0.0;
    int width = 0, height = 0;
    bool glow = false;
    double part = 0.0;   // above 0: this part of the film's length, in place of `seconds`
    // The file, when it has to be fetched first: called on the decoding thread, it may wait; empty when it cannot be had.
    std::function<std::filesystem::path(std::stop_token)> fetch = {};
    bool fit = false;    // the whole picture within the size, as large as it is then, clear where it is: a logo
};

class Stills {
public:
    // `ready` is called on a decoding thread after each; `threads`: how many are read at once.
    explicit Stills(std::function<void()> ready, int threads = 1);
    ~Stills();
    Stills(const Stills&) = delete;
    Stills& operator=(const Stills&) = delete;

    // Asked for once a key; `first`: before those that wait, also when it waits already.
    void Ask(StillRequest request, bool first = false);
    // None until it was looked for.
    std::shared_ptr<const Still> Find(const std::string& key) const;
    void Forget(const std::string& key);

private:
    void Run();

    mutable std::mutex mutex_;
    std::condition_variable wanted_;
    std::deque<StillRequest> waiting_;
    std::map<std::string, std::shared_ptr<const Still>> found_;   // null: asked for
    std::atomic<bool> stop_{false};
    std::stop_source fetching_;
    std::function<void()> ready_;
    std::vector<std::thread> threads_;
};

// A picture's light on a dark room: the picture small in the middle, spread until its shapes are gone.
Glassier::Image GlowOf(const Glassier::Image& picture);

} // namespace Lumen
