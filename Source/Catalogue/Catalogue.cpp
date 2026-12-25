#include "Catalogue/Catalogue.h"

#include "Catalogue/FileName.h"
#include "Library.h"
#include "Media/Kinds.h"
#include "Photon/Film.h"

#include <algorithm>
#include <climits>
#include <system_error>
#include <tuple>
#include <utility>

namespace Lumen {

namespace {

// The specials come after every season.
int Place(int season) { return season == 0 ? INT_MAX : season; }

bool Extra(const std::filesystem::path& file) {
    const std::string key = TitleKey(Utf8(file.stem()));
    return key.ends_with("sample") || key.ends_with("trailer");
}

} // namespace

std::pair<std::string, std::string> ToldOf(const std::string& title) {
    constexpr std::string_view kTold = "add-on ";
    const std::size_t slash = title.find('/');
    if (!title.starts_with(kTold) || slash == std::string::npos) return {};
    return {title.substr(kTold.size(), slash - kTold.size()), title.substr(slash + 1)};
}

std::string VideoOf(const Title& title, const Video& video) { return video.id.empty() ? ToldOf(title.id).second : video.id; }

std::string KeyOf(const Title& title, const Video& video) {
    if (!video.path.empty()) return video.path;
    const auto [type, id] = ToldOf(title.id);
    return Photon::KeyOf(type, id, VideoOf(title, video));
}

std::vector<int> Seasons(const Title& show) {
    std::vector<int> seasons;
    for (const Video& video : show.videos)
        if (video.season && std::ranges::find(seasons, *video.season) == seasons.end()) seasons.push_back(*video.season);
    std::ranges::sort(seasons, {}, Place);
    return seasons;
}

std::vector<Title> Gather(const std::vector<Found>& files, int latestYear) {
    std::vector<Title> titles;
    std::vector<std::string> keys;
    for (const auto& [root, file] : files) {
        Naming naming = ReadName(Utf8(file.lexically_relative(root)), latestYear);
        const Title::Kind kind = naming.season ? Title::Kind::Show : Title::Kind::Film;
        const std::string key = TitleKey(naming.title);
        std::size_t at = 0;
        // One title: the same name, and the same year where both say it.
        while (at < titles.size() && !(keys[at] == key && titles[at].kind == kind && (titles[at].year == naming.year || titles[at].year == 0 || naming.year == 0))) ++at;
        if (at == titles.size()) titles.push_back({kind, {}, std::move(naming.title), 0, {}}), keys.push_back(key);
        Title& title = titles[at];
        if (title.year == 0) title.year = naming.year;
        title.videos.push_back({PathText(file), naming.season, naming.episode, naming.lastEpisode, std::move(naming.episodeTitle)});
    }
    for (std::size_t i = 0; i < titles.size(); ++i) {
        Title& title = titles[i];
        title.id = (title.kind == Title::Kind::Show ? "show:" : "film:") + keys[i] + (title.year != 0 ? ":" + std::to_string(title.year) : std::string());
        std::ranges::sort(title.videos, {}, [](const Video& video) { return std::tuple(Place(video.season.value_or(1)), video.episode, video.path); });
    }
    std::ranges::sort(titles, {}, [](const Title& title) { return std::tuple(TitleKey(title.name), title.year, title.kind); });
    return titles;
}

namespace {

// The words of a name, lower case and without the accents of Latin-1.
std::vector<std::string> PlainWords(std::string_view text) {
    // From U+00C0, by 32: a capital and its small letter have the same.
    constexpr std::string_view kPlain = "aaaaaaaceeeeiiiidnooooo ouuuuypy";
    std::vector<std::string> words(1);
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (static_cast<unsigned char>(c) == 0xC3 && i + 1 < text.size()) c = kPlain[static_cast<unsigned char>(text[++i]) & 0x1F];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) words.back() += c;
        else if (c != '\'' && !words.back().empty()) words.emplace_back();
    }
    if (words.back().empty()) words.pop_back();
    return words;
}

std::string Joined(const std::vector<std::string>& words) {
    std::string all;
    for (const std::string& word : words) all += word;
    return all;
}

} // namespace

std::vector<const Title*> FindTitles(const std::vector<Title>& titles, std::string_view words) {
    const std::vector<std::string> asked = PlainWords(words);
    if (asked.empty()) return {};
    const std::string whole = Joined(asked);
    std::vector<const Title*> first, rest;
    for (const Title& title : titles) {
        const std::vector<std::string> name = PlainWords(title.name);
        if (Joined(name).starts_with(whole)) first.push_back(&title);
        else if (std::ranges::all_of(asked, [&](const std::string& word) { return std::ranges::any_of(name, [&](const std::string& each) { return each.starts_with(word); }); })) rest.push_back(&title);
    }
    first.insert(first.end(), rest.begin(), rest.end());
    return first;
}

std::vector<Found> FindFilms(const std::filesystem::path& root, std::stop_token stop) {
    namespace fs = std::filesystem;
    std::vector<Found> films;
    std::error_code failed;
    fs::recursive_directory_iterator at(root, fs::directory_options::skip_permission_denied, failed);
    while (!failed && at != fs::recursive_directory_iterator() && !stop.stop_requested()) {
        std::error_code unread;
        if (at->is_regular_file(unread) && KindOf(at->path()) == MediaKind::Film && !Extra(at->path())) films.push_back({root, at->path()});
        at.increment(failed);
    }
    std::ranges::sort(films, {}, &Found::file);
    return films;
}

} // namespace Lumen
