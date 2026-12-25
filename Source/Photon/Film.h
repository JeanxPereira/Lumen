#pragma once

// What an add-on's film is known by from one day to the next, and is shown with before any add-on is asked again. The address it played from is
// not of it: that one expires, and can hold a key.

#include <optional>
#include <string>
#include <string_view>

namespace Lumen::Photon {

struct Film {
    std::string type, title, video;   // "movie" or "series", its title's id and the id its streams are asked by
    std::string name = {};            // the title's
    std::optional<int> season = {};   // none: a film
    int episode = 0;
    std::string poster = {}, backdrop = {}, still = {};   // addresses, each empty when there is none
    // Of the stream it was last played from: which file that was and the group its add-on puts it in, each empty when it does not say.
    std::string file = {}, group = {};
    bool within = false;              // its streams came with what is told of the title, and no add-on is asked for them
    bool operator==(const Film&) const = default;

    std::string Key() const;
    // "Name", or "Name · S1, E2".
    std::string Words() const;
};

// Tells a film from every other, and from a file's path; a title that is no series is one film whatever its video.
std::string KeyOf(std::string_view type, std::string_view title, std::string_view video);
// "S1, E2", or "Special 2".
std::string EpisodeWords(int season, int episode);
// Now as the add-ons write a day: ISO 8601, UTC.
std::string NowText();

} // namespace Lumen::Photon
