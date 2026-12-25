#include "Photon/AddOns.h"

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen::Photon {

using Glassier::Asset::Value;
namespace Preferences = Glassier::Platform::Preferences;
using Clock = std::chrono::steady_clock;

namespace {

constexpr const char* kDomain = "Lumen";
constexpr const char* kKey = "AddOns";
constexpr std::chrono::minutes kFresh {5};      // how long an answer holds before Check asks again
constexpr std::chrono::seconds kSlow {3};       // a manifest that takes longer is a slow server's
constexpr FetchLimits kManifestLimits {.time = std::chrono::milliseconds(15000), .bytes = 2u << 20};

Value Text(std::string text) {
    Value value;
    value.kind = Value::Kind::String, value.text = std::move(text);
    return value;
}

std::string TextAt(const Value& entry, std::string_view key) {
    const Value* value = entry.Find(key);
    return value != nullptr && value->kind == Value::Kind::String ? value->text : std::string();
}

Kept Cinemeta() {
    Kept kept;
    kept.on = false;
    kept.addon.address = kCinemeta, kept.addon.manifest.name = "Cinemeta";
    kept.addon.manifest.description = "Films and series, and the posters and stories your own files lack; it is sent their names";
    return kept;
}

std::vector<Kept>::iterator At(std::vector<Kept>& list, std::string_view address) {
    return std::ranges::find_if(list, [&](const Kept& kept) { return kept.addon.address == address; });
}

std::vector<Kept> Load() {
    const std::optional<Value> value = Preferences::CopyValue(kDomain, kKey);
    return FromValue(value ? &*value : nullptr);
}

// Why an add-on did not answer, for the person.
std::string Why(const Failure& failure) {
    switch (failure.fault) {
    case Fault::None: return {};
    case Fault::NotFound: return "There is no add-on at this address.";
    case Fault::Refused: return "The server refused the request. The address may have expired.";
    case Fault::Server: return "The add-on's server has a problem of its own.";
    default: break;
    }
    std::string text = failure.text;
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
    return text + (text.ends_with('.') ? "" : ".");
}

struct Told {
    Health health = Health::Unasked;
    std::string trouble;
    std::optional<Clock::time_point> answered;
};

} // namespace

Value ToValue(const std::vector<Kept>& list) {
    Value value;
    value.kind = Value::Kind::Array;
    for (const Kept& kept : list) {
        Value entry, on;
        entry.kind = Value::Kind::Dictionary, on.kind = Value::Kind::Boolean, on.boolean = kept.on;
        entry.entries.emplace("Address", Text(kept.addon.address));
        entry.entries.emplace("Manifest", Text(kept.addon.json));
        entry.entries.emplace("On", std::move(on));
        value.items.push_back(std::move(entry));
    }
    return value;
}

std::vector<Kept> FromValue(const Value* value) {
    std::vector<Kept> list;
    if (value != nullptr && value->kind == Value::Kind::Array) {
        for (const Value& entry : value->items) {
            if (entry.kind != Value::Kind::Dictionary) continue;
            Kept kept;
            kept.addon.address = ManifestAddress(TextAt(entry, "Address"), nullptr);
            if (kept.addon.address.empty() || At(list, kept.addon.address) != list.end()) continue;
            if (kept.BuiltIn()) kept = Cinemeta();
            const Value* on = entry.Find("On");
            kept.on = on == nullptr || on->kind != Value::Kind::Boolean || on->boolean;
            kept.addon.json = TextAt(entry, "Manifest");
            Manifest manifest;
            if (ParseManifest(kept.addon.json, &manifest, nullptr)) kept.addon.manifest = std::move(manifest);
            else kept.addon.json.clear();
            if (kept.addon.manifest.name.empty()) kept.addon.manifest.name = ServerOf(kept.addon.address);
            list.push_back(std::move(kept));
        }
    }
    if (At(list, kCinemeta) == list.end()) list.insert(list.begin(), Cinemeta());
    return list;
}

void Put(std::vector<Kept>& list, Addon addon) {
    if (const auto there = At(list, addon.address); there != list.end()) there->addon = std::move(addon), there->on = true;
    else list.push_back({std::move(addon), true});
}

void Move(std::vector<Kept>& list, std::string_view address, int by) {
    auto at = At(list, address);
    if (at == list.end()) return;
    for (; by < 0 && at != list.begin(); ++by, --at) std::iter_swap(at, at - 1);
    for (; by > 0 && at + 1 != list.end(); --by, ++at) std::iter_swap(at, at + 1);
}

std::string Offers(const Manifest& manifest) {
    std::string all;
    const auto add = [&](const char* what) { all += (all.empty() ? "" : ", ") + std::string(what); };
    const auto has = [&](std::string_view name) { return std::ranges::contains(manifest.resources, name, &Resource::name); };
    if (!manifest.catalogs.empty()) add("Catalogs");
    if (has("meta")) add("Details");
    if (has("stream")) add("Streams");
    if (has("subtitles")) add("Subtitles");
    return all;
}

struct AddOns::Board {
    mutable std::mutex mutex;
    std::function<void()> changed;   // none once the list's owner is gone
    std::stop_source stop;           // everything's
    std::vector<Kept> list;
    std::uint64_t revision = 1;
    std::map<std::string, Told, std::less<>> told;
    Offer offer;
    std::stop_source look;           // the offer's request

    // Under the mutex. Another Lumen's changes are read before each write.
    template <typename Edit>
    void Change(Edit edit) {
        list = Load();
        edit(list);
        ++revision;
        std::string error;
        if (!Preferences::SetValue(kDomain, kKey, ToValue(list), &error)) std::fprintf(stderr, "Lumen: the add-ons were not kept: %s\n", error.c_str());
    }
    // Under the mutex, which keeps the owner there while it hears.
    void Tell() const {
        if (changed) changed();
    }
};

AddOns::AddOns(std::function<void()> changed) : board_(std::make_shared<Board>()) {
    board_->changed = std::move(changed);
    board_->list = Load();
}

void AddOns::Close() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->changed = nullptr;
    board_->stop.request_stop(), board_->look.request_stop();
}

std::vector<Row> AddOns::Rows() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    std::vector<Row> rows;
    for (const Kept& kept : board_->list) {
        const auto told = board_->told.find(kept.addon.address);
        rows.push_back(told != board_->told.end() ? Row {kept, told->second.health, told->second.trouble} : Row {kept, Health::Unasked, {}});
    }
    return rows;
}

std::vector<Addon> AddOns::Active() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    std::vector<Addon> active;
    for (const Kept& kept : board_->list)
        if (kept.on && !kept.addon.json.empty()) active.push_back(kept.addon);
    return active;
}

std::uint64_t AddOns::Revision() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->revision;
}

Offer AddOns::Offered() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->offer;
}

void AddOns::Look(std::string typed) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->look.request_stop();
    board_->look = {};
    board_->offer = {Offer::State::Asking, {}, {}};
    std::thread([board = board_, typed = std::move(typed), stop = board_->look.get_token()] {
        Offer offer;
        const Failure failure = Install(typed, stop, &offer.addon, kManifestLimits);
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (stop.stop_requested()) return;
        offer.state = failure ? Offer::State::Failed : offer.addon.manifest.configurationRequired ? Offer::State::NeedsSettings : Offer::State::Ready;
        offer.trouble = Why(failure);
        board->offer = std::move(offer);
        board->Tell();
    }).detach();
    board_->Tell();
}

void AddOns::Accept() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    if (board_->offer.state != Offer::State::Ready) return;
    Addon addon = std::exchange(board_->offer, {}).addon;
    board_->told[addon.address] = {Health::Good, {}, Clock::now()};
    board_->Change([&](std::vector<Kept>& list) { Put(list, std::move(addon)); });
    board_->Tell();
}

void AddOns::Dismiss() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->look.request_stop();
    board_->offer = {};
    board_->Tell();
}

void AddOns::Turn(const std::string& address, bool on) {
    {
        const std::lock_guard<std::mutex> lock(board_->mutex);
        board_->Change([&](std::vector<Kept>& list) {
            if (const auto at = At(list, address); at != list.end()) at->on = on;
        });
        board_->Tell();
    }
    if (on) Check();
}

void AddOns::Move(const std::string& address, int by) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->Change([&](std::vector<Kept>& list) { Photon::Move(list, address, by); });
    board_->Tell();
}

void AddOns::Remove(const std::string& address) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->Change([&](std::vector<Kept>& list) { std::erase_if(list, [&](const Kept& kept) { return kept.addon.address == address && !kept.BuiltIn(); }); });
    board_->told.erase(address);
    board_->Tell();
}

void AddOns::Check() {
    std::vector<std::string> asked;
    {
        const std::lock_guard<std::mutex> lock(board_->mutex);
        for (const Kept& kept : board_->list) {
            Told& told = board_->told[kept.addon.address];
            if (!kept.on || told.health == Health::Asking || (told.answered && Clock::now() - *told.answered < kFresh)) continue;
            told.health = Health::Asking;
            asked.push_back(kept.addon.address);
        }
    }
    for (const std::string& address : asked) Ask(board_, address);
}

void AddOns::Ask(const std::shared_ptr<Board>& board, const std::string& address) {
    std::thread([board, address, stop = board->stop.get_token()] {
        Addon now;
        const Clock::time_point began = Clock::now();
        const Failure failure = Install(address, stop, &now, kManifestLimits);
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (stop.stop_requested()) return;
        const auto kept = At(board->list, address);
        if (kept == board->list.end()) return;   // removed meanwhile
        board->told[address] = {failure ? Health::Failing : Clock::now() - began > kSlow ? Health::Slow : Health::Good, Why(failure), Clock::now()};
        // Another version of itself: the list keeps the last one that came.
        if (!failure && now.json != kept->addon.json)
            board->Change([&](std::vector<Kept>& list) {
                if (const auto at = At(list, address); at != list.end()) at->addon = std::move(now);
            });
        board->Tell();
    }).detach();
}

} // namespace Lumen::Photon
