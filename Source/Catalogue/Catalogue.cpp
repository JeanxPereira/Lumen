#include "Catalogue/Catalogue.h"

#include "Catalogue/FileName.h"
#include "Library.h"
#include "Media/Kinds.h"

#include <algorithm>
#include <climits>
#include <system_error>
#include <tuple>
#include <utility>

namespace Lumen {

namespace {

// The specials come after every season.
int Place(int season) { return season == 0 ? INT_MAX : season; }

std::string Utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

bool Extra(const std::filesystem::path& file) {
    const std::string key = TitleKey(Utf8(file.stem()));
    return key.ends_with("sample") || key.ends_with("trailer");
}

} // namespace

std::vector<int> Seasons(const Title& show) {
    std::vector<int> seasons;
    for (const Video& video : show.videos)
        if (video.season && std::ranges::find(seasons, *video.season) == seasons.end()) seasons.push_back(*video.season);
    std::ranges::sort(seasons, {}, Place);
    return seasons;
}

std::vector<Title> Gather(const std::filesystem::path& root, const std::vector<std::filesystem::path>& files, int latestYear) {
    std::vector<Title> titles;
    std::vector<std::string> keys;
    for (const std::filesystem::path& file : files) {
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

std::vector<std::filesystem::path> FindFilms(const std::filesystem::path& root, std::stop_token stop) {
    namespace fs = std::filesystem;
    std::vector<fs::path> films;
    std::error_code failed;
    fs::recursive_directory_iterator at(root, fs::directory_options::skip_permission_denied, failed);
    while (!failed && at != fs::recursive_directory_iterator() && !stop.stop_requested()) {
        std::error_code unread;
        if (at->is_regular_file(unread) && KindOf(at->path()) == MediaKind::Film && !Extra(at->path())) films.push_back(at->path());
        at.increment(failed);
    }
    std::ranges::sort(films);
    return films;
}

} // namespace Lumen
