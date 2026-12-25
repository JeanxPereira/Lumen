#include "Catalogue/Folders.h"

#include "Catalogue/Artwork.h"
#include "Catalogue/FileName.h"
#include "Catalogue/Service.h"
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
        std::vector<Title> titles = Gather(found, LatestYear());
        Dress(titles, stop);
        for (Title& title : titles) FillFrom(title, ServiceFolder(title));
        if (stop.stop_requested()) return;
        Give(titles, false);
        AskService(std::move(titles), stop);
    }
}

void Folders::Give(std::vector<Title> titles, bool reading) {
    auto given = std::make_shared<const std::vector<Title>>(std::move(titles));
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        titles_ = std::move(given), reading_ = reading || wanted_;
    }
    if (changed_) changed_();
}

// The titles first, the seasons' episodes after them all. Folders asked for meanwhile, or a service that does not answer, end it: the next
// reading goes on from what is kept.
void Folders::AskService(std::vector<Title> titles, const std::stop_token& stop) {
    constexpr auto kPause = std::chrono::milliseconds(500);   // between two that are shown
    const ServiceChoice choice = ChosenService();
    if (!choice.on || !KeyShaped(choice.key)) return;
    Service service(choice.key);
    bool changed = false;
    auto shown = std::chrono::steady_clock::now();
    for (const bool episodes : {false, true})
        for (Title& title : titles) {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (stop.stop_requested() || wanted_) return;
            }
            const bool told = !title.poster.empty() && !title.plot.empty() && (title.kind == Title::Kind::Film || std::ranges::none_of(title.videos, [](const Video& video) { return video.plot.empty(); }));
            if (told) continue;
            bool found = false;
            const ServiceAnswer answer = service.Ask(title, episodes, found);
            if (found) FillFrom(title, ServiceFolder(title)), changed = true;
            if (answer != ServiceAnswer::Good) {
                std::fprintf(stderr, "Lumen: TMDB %s\n", answer == ServiceAnswer::BadKey ? "did not take the key" : "did not answer");
                if (changed) Give(titles, false);
                return;
            }
            if (const auto now = std::chrono::steady_clock::now(); changed && now - shown >= kPause) Give(titles, false), changed = false, shown = now;
        }
    if (changed) Give(std::move(titles), false);
}

} // namespace Lumen
