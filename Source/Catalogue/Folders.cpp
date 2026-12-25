#include "Catalogue/Folders.h"

#include "Library.h"

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <optional>
#include <utility>

namespace Lumen {

namespace {

using Glassier::Asset::Value;
namespace Preferences = Glassier::Platform::Preferences;

constexpr const char* kDomain = "Lumen";
constexpr const char* kFolders = "Folders";

// `path` is `folder` or lies in it.
bool Inside(const std::string& path, const std::string& folder) {
    const std::filesystem::path relative = PathOf(path).lexically_relative(PathOf(folder));
    return !relative.empty() && *relative.begin() != "..";
}

int ThisYear() { return static_cast<int>(std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())).year()); }

} // namespace

std::vector<std::string> KeptFolders() {
    std::vector<std::string> folders;
    if (const std::optional<Value> kept = Preferences::CopyValue(kDomain, kFolders); kept && kept->kind == Value::Kind::Array)
        for (const Value& folder : kept->items)
            if (folder.kind == Value::Kind::String && !folder.text.empty()) folders.push_back(folder.text);
    return folders;
}

std::vector<std::string> WithFolder(std::vector<std::string> folders, const std::string& folder) {
    if (std::ranges::any_of(folders, [&](const std::string& other) { return Inside(folder, other); })) return folders;
    std::erase_if(folders, [&](const std::string& other) { return Inside(other, folder); });
    folders.push_back(folder);
    return folders;
}

void KeepFolders(const std::vector<std::string>& folders) {
    Value list;
    list.kind = Value::Kind::Array;
    for (const std::string& folder : folders) {
        Value text;
        text.kind = Value::Kind::String, text.text = folder;
        list.items.push_back(std::move(text));
    }
    std::string error;
    if (!Preferences::SetValue(kDomain, kFolders, list, &error)) std::fprintf(stderr, "Lumen: the folders were not kept: %s\n", error.c_str());
}

Folders::Folders(std::function<void()> changed) : changed_(std::move(changed)), thread_([this](std::stop_token stop) { Run(stop); }) {}

Folders::~Folders() = default;

void Folders::Read() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        wanted_ = reading_ = true;
    }
    asked_.notify_one();
}

std::shared_ptr<const std::vector<Title>> Folders::Titles() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return titles_;
}

bool Folders::Reading() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return reading_;
}

void Folders::Run(std::stop_token stop) {
    while (true) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (!asked_.wait(lock, stop, [this] { return wanted_; })) return;
            wanted_ = false;
        }
        std::vector<Found> found;
        for (const std::string& folder : KeptFolders()) {
            std::vector<Found> more = FindFilms(PathOf(folder), stop);
            found.insert(found.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
        }
        auto titles = std::make_shared<const std::vector<Title>>(Gather(found, ThisYear() + 1));
        if (stop.stop_requested()) return;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            titles_ = std::move(titles), reading_ = wanted_;
        }
        if (changed_) changed_();
    }
}

} // namespace Lumen
