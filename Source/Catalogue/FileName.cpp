#include "Catalogue/FileName.h"

#include <chrono>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <utility>
#include <vector>

namespace Lumen {

namespace {

using Words = std::vector<std::string>;

bool Digit(char c) { return c >= '0' && c <= '9'; }

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return lower;
}

// A number of at most `digits` figures at the start of `text`, taken off it.
std::optional<int> TakeNumber(std::string_view& text, std::size_t digits) {
    std::size_t length = 0;
    while (length < text.size() && Digit(text[length])) ++length;
    int number = 0;
    if (length == 0 || length > digits || std::from_chars(text.data(), text.data() + length, number).ec != std::errc()) return std::nullopt;
    text.remove_prefix(length);
    return number;
}

std::optional<int> Number(std::string_view text, std::size_t digits) {
    const std::optional<int> number = TakeNumber(text, digits);
    return text.empty() ? number : std::nullopt;
}

bool Take(std::string_view& text, char c) {
    if (!text.starts_with(c)) return false;
    text.remove_prefix(1);
    return true;
}

// Words that only a release's name has; what follows the first of them is not the title.
bool Technical(std::string_view word) {
    static constexpr std::string_view kWords[] = {"480p", "576p", "720p", "1080p", "1080i", "2160p", "4k", "uhd", "bluray", "blu-ray", "bdrip", "brrip", "bdremux", "remux", "web-dl", "webdl", "webrip", "web-rip", "hdtv", "hdrip",
                                                  "dvdrip", "dvdscr", "x264", "x265", "h264", "h265", "hevc", "avc", "xvid", "divx", "hdr", "hdr10", "10bit", "aac", "ac3", "eac3", "dts", "ddp5", "dublado", "legendado"};
    return std::ranges::find(kWords, Lower(word)) != std::end(kWords);
}

// The words of a name. What is in square brackets is a release's; what is in round ones stays only when it is a year, marked by its brackets.
Words Split(std::string_view name) {
    const bool spaced = name.find(' ') != std::string_view::npos;
    Words words;
    std::string word;
    const auto end = [&] {
        if (!word.empty()) words.push_back(std::exchange(word, {}));
    };
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (c == '[' || c == '(') {
            const std::size_t close = name.find(c == '[' ? ']' : ')', i);
            if (close != std::string_view::npos) {
                end();
                const std::string_view inside = name.substr(i + 1, close - i - 1);
                if (c == '(' && inside.size() == 4 && Number(inside, 4)) words.push_back("(" + std::string(inside) + ")");
                i = close;
                continue;
            }
        }
        if (c == ' ' || c == '_' || (c == '.' && !spaced)) end();
        else word += c;
    }
    end();
    return words;
}

// The words between two places as a title: no dash at its ends.
std::string Join(const Words& words, std::size_t from, std::size_t to) {
    const auto dash = [&](std::size_t i) { return words[i] == "-" || words[i] == "\xE2\x80\x93"; };
    while (from < to && dash(from)) ++from;
    while (to > from && dash(to - 1)) --to;
    std::string title;
    for (std::size_t i = from; i < to; ++i) title += (title.empty() ? "" : " ") + words[i];
    return title;
}

struct Titled {
    std::string title;
    int year = 0;
};

// The title and the year in the words before `end`: a year in brackets counts first, else the last one that is not the first word.
Titled ReadTitle(const Words& words, std::size_t end, int latestYear) {
    std::size_t stop = 0;
    while (stop < end && (stop == 0 || !Technical(words[stop]))) ++stop;
    const auto year = [&](std::string_view word) {
        const std::optional<int> number = Number(word, 4);
        return number && *number >= 1888 && *number <= latestYear ? *number : 0;
    };
    for (std::size_t i = 0; i < stop; ++i)
        if (words[i].starts_with('('))
            if (const int found = year(std::string_view(words[i]).substr(1, 4)); found != 0) return {Join(words, 0, i), found};
    for (std::size_t i = stop; i-- > 1;)
        if (const int found = year(words[i]); found != 0) return {Join(words, 0, i), found};
    return {Join(words, 0, stop), 0};
}

struct Mark {
    std::size_t from = 0, to = 0;   // the words that are the mark
    std::optional<int> season;
    int episode = 0, last = 0;      // 0: a season alone
};

bool OneOf(std::string_view word, std::initializer_list<std::string_view> words) { return std::ranges::find(words, word) != words.end(); }

// "E02", "E02E03", "E02-E03" or "E02-03", all of `text`.
bool TakeEpisodes(std::string_view text, Mark& mark) {
    if (!Take(text, 'e')) return false;
    Take(text, 'p');
    const std::optional<int> first = TakeNumber(text, 4);
    if (!first) return false;
    mark.episode = mark.last = *first;
    while (!text.empty()) {
        const bool dash = Take(text, '-'), letter = Take(text, 'e');
        const std::optional<int> next = dash || letter ? TakeNumber(text, 4) : std::nullopt;
        if (!next) return false;
        mark.last = std::max(mark.last, *next);
    }
    return true;
}

// Where the words say the season, the episode or both.
std::optional<Mark> FindMark(const Words& words) {
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string word = Lower(words[i]), next = i + 1 < words.size() ? Lower(words[i + 1]) : std::string();
        Mark mark{i, i + 1, std::nullopt, 0, 0};
        std::string_view rest = word;
        if (Take(rest, 's')) {
            if (const std::optional<int> season = TakeNumber(rest, 2)) {   // S01E02, S01 E02, S01
                mark.season = season;
                if (rest.empty()) {
                    if (TakeEpisodes(next, mark)) ++mark.to;
                    else mark.episode = mark.last = 0;
                    return mark;
                }
                if (TakeEpisodes(rest, mark)) return mark;
            }
        }
        rest = word;
        if (const std::optional<int> season = TakeNumber(rest, 2); season && Take(rest, 'x')) {   // 1x02
            const std::size_t figures = rest.size();
            if (const std::optional<int> episode = Number(rest, 3); episode && figures >= 2) return mark.season = season, mark.episode = mark.last = *episode, mark;
        }
        if (OneOf(word, {"season", "temporada"})) {   // Season 1, 1ª Temporada, and Episode 2 after them
            mark.season = Number(next, 2);
            if (mark.season) ++mark.to;
            else if (i > 0) {
                std::string_view before = words[i - 1];
                mark.season = TakeNumber(before, 2);
                if (mark.season) --mark.from;
            }
            if (!mark.season) continue;
            for (std::size_t j = mark.to; j + 1 < words.size() && j <= mark.to + 1; ++j)
                if (OneOf(Lower(words[j]), {"episode", "episodio", "epis\xC3\xB3" "dio", "ep"}))
                    if (const std::optional<int> episode = Number(words[j + 1], 4)) return mark.episode = mark.last = *episode, mark.to = j + 2, mark;
            return mark;
        }
        if (OneOf(word, {"specials", "especiais"}) && words.size() == 1) return mark.season = 0, mark;
        if (OneOf(word, {"episode", "episodio", "epis\xC3\xB3" "dio", "ep"}))   // Episode 2
            if (const std::optional<int> episode = Number(next, 4)) return mark.episode = mark.last = *episode, ++mark.to, mark;
        if (TakeEpisodes(word, mark)) return mark;   // E02
    }
    return std::nullopt;
}

std::vector<std::string_view> Parts(std::string_view path) {
    std::vector<std::string_view> parts;
    while (!path.empty()) {
        const std::size_t slash = path.find_first_of("/\\");
        if (slash != 0) parts.push_back(path.substr(0, slash));
        if (slash == std::string_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    return parts;
}

} // namespace

Naming ReadName(std::string_view path, int latestYear) {
    const std::vector<std::string_view> parts = Parts(path);
    if (parts.empty()) return {};
    std::string_view stem = parts.back();
    if (const std::size_t dot = stem.rfind('.'); dot != std::string_view::npos && dot > 0) stem = stem.substr(0, dot);
    const bool released = stem.starts_with('[');
    const Words words = Split(stem);

    // The folder of a season says it, and the show by its own name or by the folder over it.
    std::optional<int> folderSeason;
    Titled folder;
    if (parts.size() > 1) {
        const Words own = Split(parts[parts.size() - 2]);
        const std::optional<Mark> mark = FindMark(own);
        if (mark && mark->season && mark->episode == 0) {
            folderSeason = mark->season;
            folder = ReadTitle(own, mark->from, latestYear);
            if (folder.title.empty() && parts.size() > 2) {
                const Words over = Split(parts[parts.size() - 3]);
                folder = ReadTitle(over, over.size(), latestYear);
            }
        } else {
            folder = ReadTitle(own, own.size(), latestYear);
        }
    }

    std::optional<Mark> mark = FindMark(words);
    if (mark && mark->episode == 0 && !mark->season) mark.reset();
    if (!mark || mark->episode == 0) {
        // A bare number is an episode only where something else says so: the season's folder, or a group's name before the show's.
        std::optional<Mark> bare;
        if (folderSeason && !words.empty())
            if (const std::optional<int> number = Number(words[0], 3)) bare = Mark{0, 1, folderSeason, *number, *number};
        if (!bare && (folderSeason || released))
            for (std::size_t i = words.size(); i-- > 2 && !bare;)
                if (words[i - 1] == "-")
                    if (const std::optional<int> number = Number(words[i], 4)) bare = Mark{i - 1, i + 1, folderSeason, *number, *number};
        if (bare) {
            if (mark && mark->season) bare->season = mark->season, bare->from = std::min(bare->from, mark->from);
            mark = bare;
        }
    }

    Naming naming;
    if (mark && mark->episode > 0) {
        const Titled own = ReadTitle(words, mark->from, latestYear);
        const Titled& show = !folder.title.empty() && (folderSeason || own.title.empty()) ? folder : own;
        naming.title = show.title, naming.year = show.year != 0 ? show.year : own.year;
        naming.season = mark->season ? mark->season : folderSeason ? folderSeason : 1;
        naming.episode = mark->episode, naming.lastEpisode = mark->last;
        std::size_t end = mark->to;
        while (end < words.size() && !Technical(words[end])) ++end;
        naming.episodeTitle = Join(words, mark->to, end);
        return naming;
    }
    Titled film = ReadTitle(words, words.size(), latestYear);
    // A film in a folder of its own that says the year its file does not.
    if (film.year == 0 && folder.year != 0) film = folder;
    naming.title = std::move(film.title), naming.year = film.year;
    if (naming.title.empty()) naming.title = stem;
    return naming;
}

int LatestYear() { return static_cast<int>(std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())).year()) + 1; }

std::string TitleKey(std::string_view title) {
    std::string key;
    for (const char c : Lower(title))
        if (Digit(c) || (c >= 'a' && c <= 'z') || static_cast<unsigned char>(c) >= 0x80) key += c;
    return key;
}

} // namespace Lumen
