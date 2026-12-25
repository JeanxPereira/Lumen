#include "Following.h"

#include "Catalogue/Catalogue.h"
#include "Catalogue/FileName.h"
#include "Library.h"

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <utility>

namespace Lumen {

namespace {

namespace Preferences = Glassier::Platform::Preferences;
using Glassier::Asset::Value;

// Whether a chapter's name is one that credits have.
bool NamesCredits(std::string title) {
    std::ranges::transform(title, title.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (title == "ed" || title.starts_with("ed ")) return true;
    return std::ranges::any_of(std::initializer_list<const char*>{"credits", "ending", "outro", "cr\xC3\xA9" "ditos", "creditos", "encerramento"}, [&](const char* word) { return title.contains(word); });
}

// The episode after a file among those of a folder.
std::optional<Following> After(const std::filesystem::path& file, const std::filesystem::path& folder, const std::filesystem::path& root, std::stop_token stop) {
    std::vector<Found> files = FindFilms(folder, stop);
    if (stop.stop_requested()) return std::nullopt;
    for (Found& each : files) each.root = root;
    const std::string path = PathText(file);
    for (const Title& title : Gather(files, LatestYear())) {
        const auto playing = std::ranges::find(title.videos, path, &Video::path);
        if (playing == title.videos.end() || !playing->season) continue;
        // The same episode may be there twice.
        const int last = std::max(playing->episode, playing->lastEpisode);
        const auto next = std::find_if(playing + 1, title.videos.end(), [&](const Video& video) { return video.season != playing->season || video.episode > last; });
        if (next == title.videos.end() || !next->season || (*next->season == 0 && *playing->season != 0)) return std::nullopt;
        return Following{PathOf(next->path), {}, Photon::EpisodeWords(*next->season, next->episode), next->title, next->still};
    }
    return std::nullopt;
}

std::atomic<bool>& Active() {
    static std::atomic<bool> active = [] {
        const std::optional<Value> kept = Preferences::CopyValue("Lumen", "PlaysNextEpisode");
        return !kept || kept->kind != Value::Kind::Integer || kept->integer != 0;
    }();
    return active;
}

} // namespace

std::optional<Following> FollowingFile(const std::filesystem::path& file, std::stop_token stop) {
    const std::filesystem::path folder = file.parent_path(), over = folder.parent_path();
    // The names are read with the two folders over the file: a season's, and the show's.
    const std::filesystem::path root = over.parent_path();
    if (!ReadName(Utf8(file.lexically_relative(root)), LatestYear()).season) return std::nullopt;
    if (std::optional<Following> next = After(file, folder, root, stop)) return next;
    // After a season's folder comes the one beside it.
    const bool season = ReadName(Utf8(folder.filename()) + "/01.mkv", LatestYear()).season.has_value();
    return season && over != folder ? After(file, over, root, stop) : std::nullopt;
}

std::optional<Following> FindFollowing(const Place& place, const std::vector<Photon::Addon>& addOns, std::stop_token stop) {
    if (!place.Remote()) return FollowingFile(place.file, std::move(stop));
    if (!place.film || place.film->type != "series") return std::nullopt;
    Photon::Meta meta;
    if (Photon::AskMeta(addOns, place.film->type, place.film->title, std::move(stop), &meta)) return std::nullopt;
    std::optional<Photon::Film> film = Photon::FilmAfter(*place.film, meta, Photon::NowText());
    if (!film) return std::nullopt;
    const auto video = std::ranges::find(meta.videos, film->video, &Photon::Video::id);
    Following next{{}, {}, film->season ? Photon::EpisodeWords(*film->season, film->episode) : std::string(), video->title, film->still.empty() ? film->backdrop : film->still};
    next.wanted = Photon::Wanted{std::move(*film), video->streams};
    return next;
}

std::optional<double> OfferedFrom(const std::vector<Chapter>& chapters, double duration) {
    if (duration <= 0.0) return std::nullopt;
    const auto credits = std::ranges::find_if(chapters, [&](const Chapter& chapter) { return chapter.start >= duration * 0.5 && chapter.start < duration && NamesCredits(chapter.title); });
    if (credits != chapters.end()) return credits->start;
    return duration - (duration >= 600.0 ? 30.0 : std::min(10.0, duration / 3.0));
}

bool StandsIn(const Place& place, double duration) { return place.Remote() && duration < 90.0; }

bool PlaysOn() { return Active(); }

void SetPlaysOn(bool on) {
    Active() = on;
    Value value;
    value.kind = Value::Kind::Integer, value.integer = on ? 1 : 0;
    std::string error;
    if (!Preferences::SetValue("Lumen", "PlaysNextEpisode", value, &error)) std::fprintf(stderr, "Lumen: whether the next episode begins by itself was not kept: %s\n", error.c_str());
}

} // namespace Lumen
