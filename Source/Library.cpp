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
constexpr std::size_t kMost = 50;
constexpr double kHardlyBegun = 10.0;                      // seconds
constexpr double kCreditsPart = 0.05, kCredits = 180.0;    // the end of a film: a part of it, no longer than this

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

double ResumeAt(const Seen& film) {
    if (film.position < kHardlyBegun) return 0.0;
    if (film.duration > 0.0 && film.duration - film.position <= std::min(film.duration * kCreditsPart, kCredits)) return 0.0;
    return film.position;
}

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
    std::erase_if(films, [&](const Seen& other) { return other.path == film.path; });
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
