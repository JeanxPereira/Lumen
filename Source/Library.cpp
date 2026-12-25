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
    std::erase_if(films, [&](const Seen& other) {
        if (other.path != film.path) return false;
        film.played = film.played || other.played;
        return true;
    });
    films.insert(films.begin(), std::move(film));
    if (films.size() > most) films.resize(most);
}

Value ToValue(const std::vector<Seen>& films) {
    Value list;
    list.kind = Value::Kind::Array;
    for (const Seen& film : films) {
        Value entry;
        entry.kind = Value::Kind::Dictionary;
        entry.entries = {{"Path", Text(film.path)}, {"Title", Text(film.title)}, {"Position", Real(film.position)}, {"Duration", Real(film.duration)}, {"Sound", Whole(film.sound)}};
        if (film.subtitles) entry.entries.emplace("Subtitles", Whole(*film.subtitles));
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
        film.path = TextOf(entry, "Path");
        if (film.path.empty()) continue;
        film.title = TextOf(entry, "Title");
        film.position = RealOf(entry, "Position"), film.duration = RealOf(entry, "Duration");
        film.sound = WholeOf(entry, "Sound").value_or(0), film.subtitles = WholeOf(entry, "Subtitles");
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

std::optional<Seen> Library::Find(const std::string& path) const {
    for (Seen& film : Films())
        if (film.path == path) return std::move(film);
    return std::nullopt;
}

void Library::Remember(Seen film) {
    std::vector<Seen> films = Films();
    PutFirst(films, std::move(film), kMost);
    Write(films);
}

void Library::Forget(const std::string& path) {
    std::vector<Seen> films = Films();
    if (std::erase_if(films, [&](const Seen& film) { return film.path == path; }) > 0) Write(films);
}

void Library::Clear() { Write({}); }

void Library::Write(const std::vector<Seen>& films) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::string error;
    if (!Preferences::SetValue(kDomain, kFilms, ToValue(films), &error)) std::fprintf(stderr, "Lumen: the films played were not kept: %s\n", error.c_str());
}

} // namespace Lumen
