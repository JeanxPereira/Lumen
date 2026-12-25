#include "Library.h"

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace Lumen {

using Glassier::Asset::Value;
namespace Preferences = Glassier::Platform::Preferences;

namespace {

constexpr const char* kDomain = "Lumen";
constexpr const char* kFilms = "Films";
constexpr std::size_t kMost = 2000;   // a catalogue tells by them what was seen
constexpr double kHardlyBegun = 15.0;   // seconds

Value Text(const std::string& text) {
    Value value;
    value.kind = Value::Kind::String, value.text = text;
    return value;
}

Value Real(double real) {
    Value value;
    value.kind = Value::Kind::Real, value.real = real;
    return value;
}

Value Whole(std::size_t whole) {
    Value value;
    value.kind = Value::Kind::Integer, value.integer = static_cast<std::int64_t>(whole);
    return value;
}

std::string TextOf(const Value& entry, const char* key) {
    const Value* value = entry.Find(key);
    return value != nullptr && value->kind == Value::Kind::String ? value->text : std::string();
}

double RealOf(const Value& entry, const char* key) {
    const Value* value = entry.Find(key);
    if (value == nullptr) return 0.0;
    return value->kind == Value::Kind::Real ? value->real : value->kind == Value::Kind::Integer ? static_cast<double>(value->integer) : 0.0;
}

std::optional<std::size_t> WholeOf(const Value& entry, const char* key) {
    const Value* value = entry.Find(key);
    if (value == nullptr || value->kind != Value::Kind::Integer || value->integer < 0) return std::nullopt;
    return static_cast<std::size_t>(value->integer);
}

struct Field {
    const char* key;
    std::string Photon::Film::* text;
};
constexpr Field kFields[] = {{"Type", &Photon::Film::type}, {"Title", &Photon::Film::title}, {"Video", &Photon::Film::video}, {"Name", &Photon::Film::name}, {"Poster", &Photon::Film::poster},
                             {"Backdrop", &Photon::Film::backdrop}, {"Still", &Photon::Film::still}, {"File", &Photon::Film::file}, {"Group", &Photon::Film::group}};

Value ToValue(const Photon::Film& film) {
    Value entry;
    entry.kind = Value::Kind::Dictionary;
    for (const Field& field : kFields)
        if (!(film.*field.text).empty()) entry.entries.emplace(field.key, Text(film.*field.text));
    if (film.season) entry.entries.emplace("Season", Whole(static_cast<std::size_t>(std::max(*film.season, 0)))), entry.entries.emplace("Episode", Whole(static_cast<std::size_t>(std::max(film.episode, 0))));
    if (film.within) entry.entries.emplace("Within", Whole(1));
    return entry;
}

// None without its ids.
std::optional<Photon::Film> FilmFrom(const Value& entry) {
    if (entry.kind != Value::Kind::Dictionary) return std::nullopt;
    Photon::Film film;
    for (const Field& field : kFields) film.*field.text = TextOf(entry, field.key);
    if (film.type.empty() || film.title.empty() || film.video.empty()) return std::nullopt;
    if (const std::optional<std::size_t> season = WholeOf(entry, "Season")) film.season = static_cast<int>(*season), film.episode = static_cast<int>(WholeOf(entry, "Episode").value_or(0));
    film.within = WholeOf(entry, "Within").value_or(0) != 0;
    return film;
}

} // namespace

double OverFrom(double duration) {
    if (duration <= 0.0) return 0.0;
    if (duration < 10.0) return duration;
    // How long before its end, up to each length.
    const double credits = duration < 900.0 ? 10.0 : duration < 1800.0 ? 180.0 : duration < 3900.0 ? 240.0 : duration < 6000.0 ? 480.0 : 660.0;
    return duration - credits;
}

Watched WatchedOf(const Seen& film) {
    if (film.position < kHardlyBegun) return film.played ? Watched::Yes : Watched::No;
    return film.duration <= 0.0 || film.position < OverFrom(film.duration) ? Watched::Partly : Watched::Yes;
}

double ResumeAt(const Seen& film) { return WatchedOf(film) == Watched::Partly ? film.position : 0.0; }

double PartPlayed(const Seen& film) { return film.duration > 0.0 ? std::clamp(ResumeAt(film) / film.duration, 0.0, 1.0) : 0.0; }

std::string TimeText(const Seen& film) {
    if (film.duration <= 0.0) return {};
    const double at = ResumeAt(film);
    const int minutes = static_cast<int>(std::lround((film.duration - at) / 60.0)), hours = minutes / 60;
    std::string text = minutes < 1 ? "Less than a minute" : hours == 0 ? std::to_string(minutes) + " min" : std::to_string(hours) + " h";
    if (hours > 0 && minutes % 60 > 0) text += " " + std::to_string(minutes % 60) + " min";
    return at > 0.0 ? text + " left" : text;
}

void PutFirst(std::vector<Seen>& films, Seen film, std::size_t most) {
    film.played = film.played || WatchedOf(film) == Watched::Yes;
    const std::string key = film.Key();
    std::erase_if(films, [&](const Seen& other) {
        if (other.Key() != key) return false;
        film.played = film.played || other.played;
        return true;
    });
    films.insert(films.begin(), std::move(film));
    if (films.size() > most) films.resize(most);
}

void GoOnWith(Photon::Film& film, const std::vector<Seen>& films) {
    const std::string key = film.Key();
    film.file.clear(), film.group.clear();
    if (const auto same = std::ranges::find(films, key, &Seen::Key); same != films.end() && same->from) film.file = same->from->file, film.group = same->from->group;
    if (!film.group.empty()) return;
    const auto last = std::ranges::find_if(films, [&](const Seen& other) { return other.from && other.from->type == film.type && other.from->title == film.title; });
    if (last != films.end()) film.group = last->from->group;
}

std::optional<ChosenSubtitles> SubtitlesFor(const Photon::Film& film, const std::vector<Seen>& films) {
    if (const auto same = std::ranges::find(films, film.Key(), &Seen::Key); same != films.end()) return same->added;
    const auto last = std::ranges::find_if(films, [&](const Seen& other) { return other.from && other.from->type == film.type && other.from->title == film.title; });
    if (last == films.end() || !last->added) return std::nullopt;
    return ChosenSubtitles{last->added->language, {}};
}

Value ToValue(const std::vector<Seen>& films) {
    Value list;
    list.kind = Value::Kind::Array;
    for (const Seen& film : films) {
        Value entry;
        entry.kind = Value::Kind::Dictionary;
        entry.entries = {{"Title", Text(film.title)}, {"Position", Real(film.position)}, {"Duration", Real(film.duration)}, {"Sound", Whole(film.sound)}};
        // Another entry than a path's: a Lumen that knows only files passes over it.
        if (film.from) entry.entries.emplace("AddOn", ToValue(*film.from));
        else entry.entries.emplace("Path", Text(film.path));
        if (film.subtitles) entry.entries.emplace("Subtitles", Whole(*film.subtitles));
        if (film.added) {
            Value added;
            added.kind = Value::Kind::Dictionary;
            added.entries = {{"Language", Text(film.added->language)}, {"Id", Text(film.added->id)}};
            entry.entries.emplace("AddOnSubtitles", std::move(added));
        }
        if (film.played) entry.entries.emplace("Played", Whole(1));
        list.items.push_back(std::move(entry));
    }
    return list;
}

std::vector<Seen> FromValue(const Value& value) {
    std::vector<Seen> films;
    if (value.kind != Value::Kind::Array) return films;
    for (const Value& entry : value.items) {
        Seen film;
        if (const Value* const from = entry.Find("AddOn"); from != nullptr) film.from = FilmFrom(*from);
        else film.path = TextOf(entry, "Path");
        if (film.path.empty() && !film.from) continue;
        film.title = TextOf(entry, "Title");
        film.position = RealOf(entry, "Position"), film.duration = RealOf(entry, "Duration");
        film.sound = WholeOf(entry, "Sound").value_or(0), film.subtitles = WholeOf(entry, "Subtitles");
        if (const Value* const added = entry.Find("AddOnSubtitles"); added != nullptr && !TextOf(*added, "Language").empty()) film.added = ChosenSubtitles{TextOf(*added, "Language"), TextOf(*added, "Id")};
        film.played = WholeOf(entry, "Played").value_or(0) != 0;
        films.push_back(std::move(film));
    }
    return films;
}

std::string PathText(const std::filesystem::path& file) {
    std::error_code failed;
    const std::filesystem::path whole = std::filesystem::absolute(file, failed);
    const std::u8string text = (failed ? file : whole).lexically_normal().u8string();
    return {text.begin(), text.end()};
}

std::string Utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::filesystem::path PathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

std::vector<Seen> Library::Films() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    const std::optional<Value> kept = Preferences::CopyValue(kDomain, kFilms);
    return kept ? FromValue(*kept) : std::vector<Seen>();
}

std::optional<Seen> Library::Find(const std::string& key) const {
    for (Seen& film : Films())
        if (film.Key() == key) return std::move(film);
    return std::nullopt;
}

void Library::Remember(Seen film) {
    std::vector<Seen> films = Films();
    PutFirst(films, std::move(film), kMost);
    Write(films);
}

void Library::Forget(const std::string& key) {
    std::vector<Seen> films = Films();
    if (std::erase_if(films, [&](const Seen& film) { return film.Key() == key; }) > 0) Write(films);
}

void Library::Clear() { Write({}); }

void Library::Write(const std::vector<Seen>& films) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::string error;
    if (!Preferences::SetValue(kDomain, kFilms, ToValue(films), &error)) std::fprintf(stderr, "Lumen: the films played were not kept: %s\n", error.c_str());
}

} // namespace Lumen
