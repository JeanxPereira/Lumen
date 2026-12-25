#include "Following.h"

#include "Catalogue/Artwork.h"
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

// The show a file is an episode of, among those of a folder, and its place there; none when it is none. `dressed`: with its pictures.
std::optional<std::pair<Title, std::size_t>> ShowOf(const std::filesystem::path& file, const std::filesystem::path& folder, const std::filesystem::path& root, std::stop_token stop, bool dressed = false) {
    std::vector<Found> files = FindFilms(folder, stop);
    if (stop.stop_requested()) return std::nullopt;
    for (Found& each : files) each.root = root;
    const std::string path = PathText(file);
    std::vector<Title> titles = Gather(files, LatestYear());
    if (dressed) Dress(titles, stop);
    for (Title& title : titles) {
        const auto at = std::ranges::find(title.videos, path, &Video::path);
        if (at == title.videos.end() || !at->season) continue;
        const auto place = static_cast<std::size_t>(at - title.videos.begin());
        return std::pair(std::move(title), place);
    }
    return std::nullopt;
}

// The same episode may be there twice.
bool Same(const Video& one, const Video& other) { return one.season == other.season && one.episode <= std::max(other.episode, other.lastEpisode) && other.episode <= std::max(one.episode, one.lastEpisode); }

// The names are read with the two folders over the file: a season's, and the show's.
std::filesystem::path RootOf(const std::filesystem::path& file) { return file.parent_path().parent_path().parent_path(); }
bool IsEpisode(const std::filesystem::path& file) { return ReadName(Utf8(file.lexically_relative(RootOf(file))), LatestYear()).season.has_value(); }

std::optional<Following> After(const std::filesystem::path& file, const std::filesystem::path& folder, std::stop_token stop) {
    const auto show = ShowOf(file, folder, RootOf(file), std::move(stop), true);
    if (!show) return std::nullopt;
    const std::vector<Video>& videos = show->first.videos;
    const Video& playing = videos[show->second];
    const auto next = std::find_if(videos.begin() + static_cast<std::ptrdiff_t>(show->second) + 1, videos.end(), [&](const Video& video) { return !Same(video, playing); });
    if (next == videos.end() || !next->season || (*next->season == 0 && *playing.season != 0)) return std::nullopt;
    return Following{PathOf(next->path), {}, Photon::EpisodeWords(*next->season, next->episode), next->title, show->first.backdrop, show->first.logo, next->still};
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
    if (!IsEpisode(file)) return std::nullopt;
    if (std::optional<Following> next = After(file, folder, stop)) return next;
    // After a season's folder comes the one beside it.
    const bool season = ReadName(Utf8(folder.filename()) + "/01.mkv", LatestYear()).season.has_value();
    return season && over != folder ? After(file, over, stop) : std::nullopt;
}

std::vector<std::filesystem::path> SeasonBeside(const std::filesystem::path& file, std::stop_token stop) {
    std::vector<std::filesystem::path> beside;
    const auto show = IsEpisode(file) ? ShowOf(file, file.parent_path(), RootOf(file), std::move(stop)) : std::nullopt;
    if (!show) return beside;
    const std::vector<Video>& videos = show->first.videos;
    const Video& own = videos[show->second];
    const auto add = [&](std::size_t at) {
        if (at < videos.size() && videos[at].season == own.season && !Same(videos[at], own)) beside.push_back(PathOf(videos[at].path));
    };
    for (std::size_t away = 1; away < videos.size(); ++away) {
        add(show->second + away);
        if (away <= show->second) add(show->second - away);
    }
    return beside;
}

std::optional<Following> FindFollowing(const Place& place, const std::vector<Photon::Addon>& addOns, std::stop_token stop) {
    if (!place.Remote()) return FollowingFile(place.file, std::move(stop));
    if (!place.film || place.film->type != "series") return std::nullopt;
    Photon::Meta meta;
    if (Photon::AskMeta(addOns, place.film->type, place.film->title, std::move(stop), &meta)) return std::nullopt;
    std::optional<Photon::Film> film = Photon::FilmAfter(*place.film, meta, Photon::NowText());
    if (!film) return std::nullopt;
    const auto video = std::ranges::find(meta.videos, film->video, &Photon::Video::id);
    Following next{{}, {}, film->season ? Photon::EpisodeWords(*film->season, film->episode) : std::string(), video->title, film->backdrop, meta.logo, film->still.empty() ? film->backdrop : film->still};
    next.wanted = Photon::Wanted{std::move(*film), video->streams};
    return next;
}

std::optional<double> CreditsOf(const std::vector<Chapter>& chapters, double duration) {
    const auto credits = std::ranges::find_if(chapters, [&](const Chapter& chapter) { return chapter.start >= duration * 0.5 && chapter.start < duration && NamesCredits(chapter.title); });
    return credits != chapters.end() ? std::optional(credits->start) : std::nullopt;
}

std::optional<double> OfferedFrom(const std::vector<Chapter>& chapters, double duration, double before) {
    if (duration <= 0.0) return std::nullopt;
    if (const std::optional<double> credits = CreditsOf(chapters, duration)) return credits;
    return duration - (duration >= 600.0 ? before : std::min(10.0, duration / 3.0));
}

bool StandsIn(const Place& place, double duration) { return place.Remote() && duration < 90.0; }

bool GoesOn(const Unattended& run, double now) {
    constexpr double kUnbroken = 7200.0;
    constexpr int kEpisodes = 3;
    return now - run.since < kUnbroken || run.episodes <= kEpisodes;
}

bool PlaysOn() { return Active(); }

void SetPlaysOn(bool on) {
    Active() = on;
    Value value;
    value.kind = Value::Kind::Integer, value.integer = on ? 1 : 0;
    std::string error;
    if (!Preferences::SetValue("Lumen", "PlaysNextEpisode", value, &error)) std::fprintf(stderr, "Lumen: whether the next episode begins by itself was not kept: %s\n", error.c_str());
}

} // namespace Lumen
