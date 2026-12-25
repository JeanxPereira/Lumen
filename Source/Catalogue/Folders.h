#pragma once

// The person's folders of films as a source of titles: which they are (preferences, domain "Lumen", key "Folders") and what is in them,
// read on a thread of its own.

#include "Catalogue/Catalogue.h"

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace Lumen {

// The folders, as UTF-8 paths. Any thread.
std::vector<std::string> KeptFolders();
// A folder that is there, or lies in one that is, adds nothing; one that holds others takes their place.
std::vector<std::string> WithFolder(std::vector<std::string> folders, const std::string& folder);
void KeepFolders(const std::vector<std::string>& folders);

class Folders {
public:
    // `changed` is called from the reading thread.
    explicit Folders(std::function<void()> changed);
    // Titles completed with what does not lie beside their files, before the first Read; it shows them as they come by the function it is given.
    using Completes = std::function<void(std::vector<Title>&, std::stop_token, const std::function<void(const std::vector<Title>&)>&)>;
    void Complete(Completes completes) { completes_ = std::move(completes); }
    ~Folders();
    Folders(const Folders&) = delete;
    Folders& operator=(const Folders&) = delete;

    // The kept folders read again.
    void Read();
    // The titles last read; never null.
    std::shared_ptr<const std::vector<Title>> Titles() const;
    bool Reading() const;

private:
    void Run(std::stop_token stop);
    void Publish(std::vector<Title> titles);

    std::function<void()> changed_;
    Completes completes_;
    std::stop_source completing_;   // asked to stop when the folders are read again
    mutable std::mutex mutex_;
    std::condition_variable_any asked_;
    bool wanted_ = false, reading_ = false;
    std::shared_ptr<const std::vector<Title>> titles_ = std::make_shared<const std::vector<Title>>();
    std::jthread thread_;   // last: it uses the others
};

} // namespace Lumen
