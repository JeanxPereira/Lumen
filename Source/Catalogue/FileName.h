#pragma once

// What a film's file says of it by its name and its folders: a film with its year, or an episode of a show.

#include <optional>
#include <string>
#include <string_view>

namespace Lumen {

struct Naming {
    std::string title;           // the film's or the show's
    int year = 0;                // 0: not said
    std::optional<int> season;   // an episode has one; 0 holds the specials
    int episode = 0, lastEpisode = 0;   // the same number unless the file holds several
    std::string episodeTitle;
    bool operator==(const Naming&) const = default;
};

// `path` is relative to the folder the person chose, in UTF-8, with either slash. No year past `latestYear` is one: "Blade Runner 2049".
Naming ReadName(std::string_view path, int latestYear);

// The latest year a film may be from: the next one.
int LatestYear();

// Two spellings of one title have the same key: neither case nor punctuation counts.
std::string TitleKey(std::string_view title);

} // namespace Lumen
