#pragma once

// The person's folders of films as a source of titles: which they are (preferences, domain "Lumen", key "Folders") and what is in them,
// read on a thread of its own. What no
// file there says is then asked of the service, when the person chose to (Service.h).

#include "Catalogue/Catalogue.h"

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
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
    void AskService(std::vector<Title> titles, const std::stop_token& stop);
    void Give(std::vector<Title> titles, bool reading);

    std::function<void()> changed_;
    mutable std::mutex mutex_;
    std::condition_variable_any asked_;
    bool wanted_ = false, reading_ = false;
    std::shared_ptr<const std::vector<Title>> titles_ = std::make_shared<const std::vector<Title>>();
    std::jthread thread_;   // last: it uses the others
};

} // namespace Lumen
