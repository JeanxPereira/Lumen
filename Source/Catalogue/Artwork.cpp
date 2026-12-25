#include "Catalogue/Artwork.h"

#include "Catalogue/FileName.h"
#include "Library.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <system_error>
#include <tuple>
#include <utility>

namespace Lumen {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMostText = 1 << 20;   // no .nfo is longer

std::string Lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

std::string_view Trimmed(std::string_view text) {
    constexpr std::string_view kSpace = " \t\r\n";
    const std::size_t from = text.find_first_not_of(kSpace);
    return from == std::string_view::npos ? std::string_view() : text.substr(from, text.find_last_not_of(kSpace) - from + 1);
}

void AppendUtf8(std::string& to, unsigned code) {
    if (code == 0 || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) return;
    if (code < 0x80) to += static_cast<char>(code);
    else if (code < 0x800) to += static_cast<char>(0xC0 | code >> 6), to += static_cast<char>(0x80 | (code & 63));
    else if (code < 0x10000) to += static_cast<char>(0xE0 | code >> 12), to += static_cast<char>(0x80 | (code >> 6 & 63)), to += static_cast<char>(0x80 | (code & 63));
    else to += static_cast<char>(0xF0 | code >> 18), to += static_cast<char>(0x80 | (code >> 12 & 63)), to += static_cast<char>(0x80 | (code >> 6 & 63)), to += static_cast<char>(0x80 | (code & 63));
}

std::string Unescaped(std::string_view text) {
    constexpr std::pair<std::string_view, char> kNamed[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}};
    std::string plain;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::size_t end = text[i] == '&' ? text.find(';', i) : std::string_view::npos;
        if (end == std::string_view::npos || end - i > 10) {
            plain += text[i];
            continue;
        }
        const std::string_view name = text.substr(i + 1, end - i - 1);
        const auto named = std::ranges::find(kNamed, name, &std::pair<std::string_view, char>::first);
        if (named != std::end(kNamed)) {
            plain += named->second;
        } else if (name.size() > 1 && name[0] == '#') {
            const bool hexadecimal = name[1] == 'x' || name[1] == 'X';
            const std::string_view figures = name.substr(hexadecimal ? 2 : 1);
            unsigned code = 0;
            if (std::from_chars(figures.data(), figures.data() + figures.size(), code, hexadecimal ? 16 : 10).ec == std::errc()) AppendUtf8(plain, code);
        } else {
            plain += text[i];
            continue;
        }
        i = end;
    }
    return plain;
}

void Take(Nfo& nfo, const std::vector<std::string>& at, const std::string& text) {
    if (text.empty()) return;
    const std::string& name = at.back();
    const auto year = [&] {
        int number = 0;
        const std::string_view figures = std::string_view(text).substr(0, 4);
        if (figures.size() == 4 && std::from_chars(figures.data(), figures.data() + 4, number).ec == std::errc() && number > 1800) nfo.year = number;
    };
    if (at.size() == 3 && at[1] == "actor" && name == "name") nfo.cast.push_back(text);
    if (at.size() != 2) return;
    if (name == "title" && nfo.title.empty()) nfo.title = text;
    else if (name == "plot") nfo.plot = text;
    else if (name == "outline" && nfo.plot.empty()) nfo.plot = text;
    else if (name == "mpaa") nfo.certificate = text.starts_with("Rated ") ? text.substr(6) : text;
    else if (name == "year") year();
    else if ((name == "premiered" || name == "releasedate") && nfo.year == 0) year();
    else if (name == "director") nfo.directors.push_back(text);
    else if (name == "genre") {
        for (std::size_t from = 0; from <= text.size();) {   // one element each, or all in one: "Drama / Crime"
            const std::size_t to = std::min(text.find(" / ", from), text.size());
            nfo.genres.emplace_back(Trimmed(std::string_view(text).substr(from, to - from)));
            from = to + 3;
        }
    }
}

// The files of a folder by their names in lower case, read once.
class Listings {
public:
    // The first there is of the names, each with each of the extensions.
    std::string Find(const fs::path& folder, const std::vector<std::string>& names, std::initializer_list<const char*> extensions) {
        const std::map<std::string, fs::path>& files = Of(folder);
        for (const std::string& name : names)
            for (const char* const extension : extensions)
                if (const auto file = files.find(Lower(name) + extension); file != files.end()) return PathText(file->second);
        return {};
    }

private:
    const std::map<std::string, fs::path>& Of(const fs::path& folder) {
        const auto [place, added] = folders_.try_emplace(folder);
        if (!added) return place->second;
        std::error_code failed;
        for (fs::directory_iterator at(folder, fs::directory_options::skip_permission_denied, failed); !failed && at != fs::directory_iterator(); at.increment(failed)) {
            std::error_code unread;
            if (at->is_regular_file(unread)) place->second.emplace(Lower(Utf8(at->path().filename())), at->path());
        }
        return place->second;
    }
    std::map<fs::path, std::map<std::string, fs::path>> folders_;
};

std::optional<Nfo> NfoAt(const std::string& file) {
    if (file.empty()) return std::nullopt;
    std::ifstream stream(PathOf(file), std::ios::binary);
    std::string text(kMostText, '\0');
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(stream.gcount()));
    return ReadNfo(text);
}

// A season's folder says nothing of a show.
bool OfSeason(const fs::path& folder) {
    const Naming naming = ReadName(Utf8(folder.filename()) + "/01.mkv", LatestYear());
    return naming.season && naming.title.empty();
}

// The folder all of a title's files are under.
fs::path Shared(const Title& title) {
    fs::path shared = PathOf(title.videos.front().path).parent_path();
    for (const Video& video : title.videos) {
        const fs::path folder = PathOf(video.path).parent_path();
        fs::path common;
        for (auto a = shared.begin(), b = folder.begin(); a != shared.end() && b != folder.end() && *a == *b; ++a, ++b) common /= *a;
        shared = common;
    }
    return shared;
}

} // namespace

std::optional<Nfo> ReadNfo(std::string_view text) {
    Nfo nfo;
    std::vector<std::string> at;   // the elements open, the root first
    std::string words;
    bool rooted = false;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] != '<') {
            const std::size_t end = std::min(text.find('<', i), text.size());
            words += Unescaped(text.substr(i, end - i));
            i = end;
            continue;
        }
        const std::string_view rest = text.substr(i);
        const auto past = [&](std::string_view mark) {
            const std::size_t end = text.find(mark, i);
            return end == std::string_view::npos ? text.size() : end + mark.size();
        };
        if (rest.starts_with("<![CDATA[")) {
            const std::size_t end = std::min(text.find("]]>", i), text.size());
            words += text.substr(i + 9, end - i - 9);
            i = past("]]>");
        } else if (rest.starts_with("<!--")) {
            i = past("-->");
        } else if (rest.starts_with("<?") || rest.starts_with("<!")) {
            i = past(">");
        } else {
            const std::size_t end = past(">");
            std::string_view tag = text.substr(i + 1, end - i - 1);
            if (tag.ends_with('>')) tag.remove_suffix(1);
            i = end;
            if (tag.starts_with('/')) {
                if (at.empty()) return std::nullopt;
                Take(nfo, at, std::string(Trimmed(words)));
                at.pop_back(), words.clear();
                if (at.empty()) return nfo;   // what follows is another's: a file of several episodes
            } else if (!tag.ends_with('/')) {
                at.push_back(Lower(std::string(tag.substr(0, tag.find_first_of(" \t\r\n"))))), words.clear();
                rooted = true;
            }
        }
    }
    return rooted ? std::optional(nfo) : std::nullopt;
}

std::string WriteNfo(const Nfo& nfo, const char* root) {
    std::string text = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<") + root + ">\n";
    const auto line = [&](const char* name, const std::string& words) {
        if (words.empty()) return;
        text += std::string("  <") + name + ">";
        for (const char c : words) {
            if (c == '&') text += "&amp;";
            else if (c == '<') text += "&lt;";
            else if (c == '>') text += "&gt;";
            else text += c;
        }
        text += std::string("</") + name + ">\n";
    };
    line("title", nfo.title), line("plot", nfo.plot), line("mpaa", nfo.certificate);
    if (nfo.year != 0) line("year", std::to_string(nfo.year));
    for (const std::string& genre : nfo.genres) line("genre", genre);
    for (const std::string& director : nfo.directors) line("director", director);
    for (const std::string& name : nfo.cast) text += "  <actor>\n  ", line("name", name), text += "  </actor>\n";
    return text + "</" + root + ">\n";
}

std::string EpisodeName(int season, int episode) {
    char name[32];
    std::snprintf(name, sizeof name, "S%02dE%02d", season, episode);
    return name;
}

void FillFrom(Title& title, const fs::path& folder) {
    Listings listings;
    const auto fill = [](auto& what, auto with) {
        if (what.empty()) what = std::move(with);
    };
    fill(title.poster, listings.Find(folder, {"poster"}, {".jpg"}));
    fill(title.backdrop, listings.Find(folder, {"fanart"}, {".jpg"}));
    fill(title.logo, listings.Find(folder, {"clearlogo"}, {".png"}));
    if (std::optional<Nfo> nfo = NfoAt(listings.Find(folder, {title.kind == Title::Kind::Show ? "tvshow" : "movie"}, {".nfo"}))) {
        if (title.year == 0) title.year = nfo->year;
        fill(title.plot, std::move(nfo->plot)), fill(title.certificate, std::move(nfo->certificate));
        fill(title.genres, std::move(nfo->genres)), fill(title.directors, std::move(nfo->directors)), fill(title.cast, std::move(nfo->cast));
    }
    if (title.kind != Title::Kind::Show) return;
    for (Video& video : title.videos) {
        const std::string name = EpisodeName(video.season.value_or(1), video.episode);
        fill(video.still, listings.Find(folder, {name + "-thumb"}, {".jpg"}));
        if (!video.title.empty() && !video.plot.empty()) continue;
        if (std::optional<Nfo> nfo = NfoAt(listings.Find(folder, {name}, {".nfo"}))) fill(video.title, std::move(nfo->title)), fill(video.plot, std::move(nfo->plot));
    }
}

void Dress(std::vector<Title>& titles, std::stop_token stop) {
    constexpr std::size_t kMixed = static_cast<std::size_t>(-1);
    // Whose each folder is: what is over the files of several is no one's.
    std::map<fs::path, std::size_t> owners;
    for (std::size_t i = 0; i < titles.size(); ++i)
        for (const Video& video : titles[i].videos)
            for (fs::path folder = PathOf(video.path).parent_path(); folder.has_relative_path(); folder = folder.parent_path()) {
                const auto [place, added] = owners.try_emplace(folder, i);
                if (!added && place->second != i) place->second = kMixed;
            }
    Listings listings;
    const auto picture = [&](const fs::path& folder, const std::vector<std::string>& names) { return listings.Find(folder, names, {".jpg", ".jpeg", ".png", ".webp"}); };
    for (std::size_t i = 0; i < titles.size() && !stop.stop_requested(); ++i) {
        Title& title = titles[i];
        const bool show = title.kind == Title::Kind::Show;
        fs::path folder = show ? Shared(title) : PathOf(title.videos.front().path).parent_path();
        if (show && OfSeason(folder)) folder = folder.parent_path();
        const auto owner = owners.find(folder);
        const bool own = owner != owners.end() && owner->second == i;
        const std::string stem = show ? std::string() : Utf8(PathOf(title.videos.front().path).stem());
        // The film's own names first, then the plain ones of a folder of its own.
        const auto names = [&](std::initializer_list<const char*> kinds, std::initializer_list<const char*> plain) {
            std::vector<std::string> all;
            if (!show)
                for (const char* const kind : kinds) all.push_back(stem + kind);
            if (own) all.insert(all.end(), plain.begin(), plain.end());
            return all;
        };
        title.poster = picture(folder, names({"-poster"}, {"poster", "folder", "cover", "movie"}));
        title.backdrop = picture(folder, names({"-fanart", "-backdrop", "-landscape"}, {"fanart", "backdrop", "background", "landscape"}));
        title.logo = listings.Find(folder, names({"-clearlogo", "-logo"}, {"clearlogo", "logo"}), {".png", ".webp"});
        const std::string told = show ? (own ? listings.Find(folder, {"tvshow"}, {".nfo"}) : std::string()) : listings.Find(folder, names({""}, {"movie"}), {".nfo"});
        if (std::optional<Nfo> nfo = NfoAt(told)) {
            if (!nfo->title.empty()) title.name = std::move(nfo->title);
            if (nfo->year != 0) title.year = nfo->year;
            title.plot = std::move(nfo->plot), title.certificate = std::move(nfo->certificate);
            title.genres = std::move(nfo->genres), title.directors = std::move(nfo->directors), title.cast = std::move(nfo->cast);
        }
        if (!show) continue;
        for (Video& video : title.videos) {
            const fs::path file = PathOf(video.path);
            const std::string name = Utf8(file.stem());
            video.still = picture(file.parent_path(), {name + "-thumb", name});
            if (std::optional<Nfo> nfo = NfoAt(listings.Find(file.parent_path(), {name}, {".nfo"}))) {
                if (!nfo->title.empty()) video.title = std::move(nfo->title);
                video.plot = std::move(nfo->plot);
            }
        }
    }
    std::ranges::sort(titles, {}, [](const Title& title) { return std::tuple(TitleKey(title.name), title.year, title.kind); });
}

} // namespace Lumen
