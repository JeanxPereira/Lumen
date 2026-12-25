#include "Catalogue/Service.h"

#include "Catalogue/FileName.h"
#include "Library.h"

#include <Glassier/Asset/Json.h>
#include <Glassier/Platform/Locale.h>
#include <Glassier/Platform/Preferences.h>
#include <GlassierApp/App.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

namespace Lumen {

namespace {

namespace fs = std::filesystem;
namespace Preferences = Glassier::Platform::Preferences;
using Glassier::Asset::Value;

constexpr const char* kDomain = "Lumen";
constexpr const char* kOn = "Service";
constexpr const char* kKey = "ServiceKey";
constexpr const char* kTitleAsked = "title.asked";   // holds TMDB's number, 0 when it has none
constexpr auto kAgain = std::chrono::days(7);        // what was not found is asked for again after them

std::string api = "https://api.themoviedb.org/3/", pictures = "https://image.tmdb.org/t/p/";

std::string TextAt(const Value& value, std::string_view key) {
    const Value* const found = value.Find(key);
    return found != nullptr && found->kind == Value::Kind::String ? found->text : std::string();
}

int NumberAt(const Value& value, std::string_view key) {
    const Value* const found = value.Find(key);
    if (found == nullptr) return 0;
    return found->kind == Value::Kind::Real ? static_cast<int>(found->real) : found->kind == Value::Kind::Integer ? static_cast<int>(found->integer) : 0;
}

const std::vector<Value>& ItemsAt(const Value& value, std::string_view key) {
    static const std::vector<Value> kNone;
    const Value* const found = value.Find(key);
    return found != nullptr && found->kind == Value::Kind::Array ? found->items : kNone;
}

// The items of an object in an object: {"credits": {"cast": []}}.
const std::vector<Value>& ItemsAt(const Value& value, std::string_view outer, std::string_view key) {
    static const Value kNone;
    const Value* const found = value.Find(outer);
    return ItemsAt(found != nullptr ? *found : kNone, key);
}

int YearOf(const std::string& date) {
    int year = 0;
    if (date.size() >= 4) std::from_chars(date.data(), date.data() + 4, year);
    return year;
}

// A file whole or not at all.
bool Write(const fs::path& file, const std::string& bytes) {
    std::error_code failed;
    fs::create_directories(file.parent_path(), failed);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream stream(part, std::ios::binary);
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!stream) return false;
    }
    fs::rename(part, file, failed);
    return !failed;
}

// Whether it was asked for, and not so long ago that it should be again.
bool Fresh(const fs::path& asked) {
    std::error_code failed;
    const fs::file_time_type at = fs::last_write_time(asked, failed);
    return !failed && fs::file_time_type::clock::now() - at < kAgain;
}

int Asked(const fs::path& file) {
    std::ifstream stream(file);
    int number = 0;
    stream >> number;
    return number;
}

bool Token(const std::string& key) { return key.starts_with("eyJ"); }

} // namespace

ServiceChoice ChosenService() {
    ServiceChoice choice;
    if (const std::optional<Value> on = Preferences::CopyValue(kDomain, kOn); on && on->kind == Value::Kind::Boolean) choice.on = on->boolean;
    if (const std::optional<Value> key = Preferences::CopyValue(kDomain, kKey); key && key->kind == Value::Kind::String) choice.key = key->text;
    return choice;
}

void ChooseService(const ServiceChoice& choice) {
    Value on, key;
    on.kind = Value::Kind::Boolean, on.boolean = choice.on;
    key.kind = Value::Kind::String, key.text = choice.key;
    std::string error;
    if (!Preferences::SetValue(kDomain, kOn, on, &error) || !Preferences::SetValue(kDomain, kKey, key, &error)) std::fprintf(stderr, "Lumen: the choice of TMDB was not kept: %s\n", error.c_str());
}

bool KeyShaped(const std::string& text) {
    const auto figure = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); };
    const auto letter = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_'; };
    return (text.size() == 32 && std::ranges::all_of(text, figure)) || (Token(text) && text.size() > 60 && text.size() < 2000 && std::ranges::all_of(text, letter));
}

void SetServiceAddress(std::string address) {
    if (!address.ends_with('/')) address += '/';
    api = address + "3/", pictures = address + "t/p/";
}

ServiceAnswer TryKey(const std::string& key) {
    Fetcher fetcher;
    const std::optional<Fetched> fetched = fetcher.Get(api + "configuration" + (Token(key) ? "" : "?api_key=" + key), Token(key) ? key : std::string());
    return !fetched ? ServiceAnswer::Silent : fetched->status == 401 ? ServiceAnswer::BadKey : fetched->status == 200 ? ServiceAnswer::Good : ServiceAnswer::Silent;
}

std::optional<int> ChooseResult(const Value& answer, const Title& title) {
    const std::vector<Value>& results = ItemsAt(answer, "results");
    const std::string key = TitleKey(title.name);
    const auto named = [&](const Value& result) {
        for (const char* const name : {"title", "original_title", "name", "original_name"})
            if (const std::string text = TextAt(result, name); !text.empty() && TitleKey(text) == key) return true;
        return false;
    };
    // The year of a file and TMDB's differ by one where a film came out at a year's end.
    const auto far = [&](const Value& result) {
        const std::string date = TextAt(result, "release_date");
        return std::abs(YearOf(date.empty() ? TextAt(result, "first_air_date") : date) - title.year);
    };
    const Value* best = nullptr;
    int bestScore = 0;
    for (const Value& result : results) {   // the likeliest first: the first of the best score
        const bool same = named(result);
        const int away = title.year != 0 ? far(result) : 1;
        const int score = same ? (away == 0 ? 4 : away == 1 ? 3 : title.kind == Title::Kind::Show ? 1 : 0) : (title.year != 0 && away == 0 ? 2 : title.year != 0 && away == 1 ? 1 : 0);
        if (score > bestScore) best = &result, bestScore = score;
    }
    if (best == nullptr && title.year == 0 && results.size() == 1) best = &results.front();
    const int number = best != nullptr ? NumberAt(*best, "id") : 0;
    return number > 0 ? std::optional(number) : std::nullopt;
}

Nfo NfoOf(const Value& details, Title::Kind kind, const std::string& region) {
    constexpr std::size_t kCast = 20;
    const bool show = kind == Title::Kind::Show;
    Nfo nfo;
    nfo.plot = TextAt(details, "overview");
    // Not told in the person's language: in English.
    if (nfo.plot.empty())
        for (const Value& translation : ItemsAt(details, "translations", "translations"))
            if (const Value* const data = translation.Find("data"); data != nullptr && nfo.plot.empty() && TextAt(translation, "iso_639_1") == "en") nfo.plot = TextAt(*data, "overview");
    nfo.year = YearOf(TextAt(details, show ? "first_air_date" : "release_date"));
    for (const Value& genre : ItemsAt(details, "genres")) nfo.genres.push_back(TextAt(genre, "name"));
    for (const Value& person : ItemsAt(details, show ? "aggregate_credits" : "credits", "cast"))
        if (nfo.cast.size() < kCast) nfo.cast.push_back(TextAt(person, "name"));
    if (show)
        for (const Value& person : ItemsAt(details, "created_by")) nfo.directors.push_back(TextAt(person, "name"));
    for (const Value& person : ItemsAt(details, "credits", "crew"))
        if (!show && TextAt(person, "job") == "Director") nfo.directors.push_back(TextAt(person, "name"));
    const auto certificate = [&](const std::string& of) {
        for (const Value& country : ItemsAt(details, show ? "content_ratings" : "release_dates", "results")) {
            if (TextAt(country, "iso_3166_1") != of) continue;
            if (show) return TextAt(country, "rating");
            for (const Value& release : ItemsAt(country, "release_dates"))
                if (std::string text = TextAt(release, "certification"); !text.empty()) return text;
        }
        return std::string();
    };
    nfo.certificate = certificate(region);
    if (nfo.certificate.empty()) nfo.certificate = certificate("US");
    for (std::vector<std::string>* const names : {&nfo.genres, &nfo.cast, &nfo.directors}) std::erase(*names, std::string());
    return nfo;
}

std::string LogoOf(const Value& details, const std::string& language) {
    for (const std::string& wanted : {language, std::string("en"), std::string()})
        for (const Value& logo : ItemsAt(details, "images", "logos"))
            if (const std::string path = TextAt(logo, "file_path"); TextAt(logo, "iso_639_1") == wanted && path.ends_with(".png")) return path;
    return {};
}

fs::path ServiceFolder(const Title& title) {
    const fs::path data = Glassier::App::DataFolder();
    if (data.empty()) return {};
    std::uint64_t mark = 0xCBF29CE484222325u;   // FNV-1a of the title's id, which a folder's name could not hold
    for (const char c : title.id) mark = (mark ^ static_cast<unsigned char>(c)) * 0x100000001B3u;
    char name[17];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(mark));
    return data / "Lumen" / "Titles" / name;
}

Service::Service(std::string key) : key_(std::move(key)) {
    const std::vector<std::string> languages = Glassier::Platform::UserLanguages();
    language_ = languages.empty() ? "en-US" : languages.front();
    region_ = Glassier::Platform::LocaleRegion(language_);
    if (region_.empty()) region_ = "US";
}

std::optional<Value> Service::Read(const std::string& path, const std::string& query, ServiceAnswer& answer) {
    const bool token = Token(key_);
    const std::optional<Fetched> fetched = fetcher_.Get(api + path + "?language=" + QueryText(language_) + query + (token ? "" : "&api_key=" + key_), token ? key_ : std::string());
    answer = !fetched ? ServiceAnswer::Silent : fetched->status == 401 ? ServiceAnswer::BadKey : fetched->status == 200 || fetched->status == 404 ? ServiceAnswer::Good : ServiceAnswer::Silent;
    if (answer != ServiceAnswer::Good || fetched->status == 404) return std::nullopt;
    Value value;
    std::string error;
    if (Glassier::Asset::ParseJson(fetched->body, &value, &error)) return value;
    answer = ServiceAnswer::Silent;
    return std::nullopt;
}

bool Service::Keep(const std::string& picture, const char* size, const fs::path& file) {
    if (!picture.starts_with('/')) return false;
    const std::optional<Fetched> fetched = fetcher_.Get(pictures + size + picture);
    return fetched && fetched->status == 200 && !fetched->body.empty() && Write(file, fetched->body);
}

ServiceAnswer Service::Ask(const Title& title, bool episodes, bool& changed) {
    const fs::path folder = ServiceFolder(title);
    if (folder.empty()) return ServiceAnswer::Good;
    const bool show = title.kind == Title::Kind::Show;
    const std::string kind = show ? "tv" : "movie";
    ServiceAnswer answer = ServiceAnswer::Good;
    int number = Asked(folder / kTitleAsked);
    if (!episodes) {
        if (number > 0 || Fresh(folder / kTitleAsked)) return answer;
        const std::string year = title.year != 0 && !show ? "&year=" + std::to_string(title.year) : std::string();
        std::optional<Value> found = Read("search/" + kind, "&query=" + QueryText(title.name) + year, answer);
        if (answer != ServiceAnswer::Good) return answer;
        std::optional<int> chosen = found ? ChooseResult(*found, title) : std::nullopt;
        if (!chosen && !year.empty()) {   // the file's year may be another country's
            found = Read("search/" + kind, "&query=" + QueryText(title.name), answer);
            if (answer != ServiceAnswer::Good) return answer;
            if (found) chosen = ChooseResult(*found, title);
        }
        number = chosen.value_or(0);
        if (number > 0) {
            const std::string language = Glassier::Platform::LocaleLanguage(language_);
            const std::optional<Value> details = Read(kind + "/" + std::to_string(number),
                                                      "&append_to_response=images,translations," + std::string(show ? "aggregate_credits,content_ratings" : "credits,release_dates") +
                                                          "&include_image_language=" + QueryText(language) + ",en,null", answer);
            if (answer != ServiceAnswer::Good) return answer;
            if (details) {
                Write(folder / (show ? "tvshow.nfo" : "movie.nfo"), WriteNfo(NfoOf(*details, title.kind, region_), show ? "tvshow" : "movie"));
                Keep(TextAt(*details, "poster_path"), "w500", folder / "poster.jpg");
                Keep(TextAt(*details, "backdrop_path"), "w1280", folder / "fanart.jpg");
                Keep(LogoOf(*details, language), "w500", folder / "clearlogo.png");
                changed = true;
            }
        }
        Write(folder / kTitleAsked, std::to_string(number));
        return answer;
    }
    if (!show || number <= 0) return answer;
    std::set<int> seasons;
    for (const Video& video : title.videos)
        if (video.still.empty() || video.plot.empty()) seasons.insert(video.season.value_or(1));
    for (const int season : seasons) {
        const fs::path asked = folder / ("season" + std::to_string(season) + ".asked");
        if (Fresh(asked)) continue;
        const std::optional<Value> told = Read(kind + "/" + std::to_string(number) + "/season/" + std::to_string(season), {}, answer);
        if (answer != ServiceAnswer::Good) return answer;
        for (const Value& episode : told ? ItemsAt(*told, "episodes") : std::vector<Value>()) {
            const int at = NumberAt(episode, "episode_number");
            const auto video = std::ranges::find_if(title.videos, [&](const Video& one) { return one.season.value_or(1) == season && one.episode == at; });
            if (video == title.videos.end()) continue;   // one the person does not have
            const std::string name = EpisodeName(season, at);
            Nfo nfo;
            nfo.title = TextAt(episode, "name"), nfo.plot = TextAt(episode, "overview");
            Write(folder / (name + ".nfo"), WriteNfo(nfo, "episodedetails"));
            std::error_code failed;
            if (video->still.empty() && !fs::exists(folder / (name + "-thumb.jpg"), failed)) Keep(TextAt(episode, "still_path"), "w300", folder / (name + "-thumb.jpg"));
            changed = true;
        }
        Write(asked, {});
    }
    return answer;
}

} // namespace Lumen
