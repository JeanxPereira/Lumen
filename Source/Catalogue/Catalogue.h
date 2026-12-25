#pragma once

// The films and the shows there are. A source gives them as a Stremio add-on does (a catalogue of titles, each with its videos, each
// with where it plays from), so that one can be a source here too.

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen {

struct Video {
    std::string path;            // UTF-8, absolute
    std::optional<int> season;   // none: a film
    int episode = 0, lastEpisode = 0;
    std::string title;           // the episode's, when it is known
    std::string still = {}, plot = {};   // its picture's file and what happens in it, when they lie beside it (Artwork.h)
    bool operator==(const Video&) const = default;
};

struct Title {
    enum class Kind { Film, Show };
    Kind kind = Kind::Film;
    std::string id;     // the same from one reading to the next
    std::string name;
    int year = 0;       // 0: not known
    std::vector<Video> videos;   // a show's in order; a film's files, more than one when it is there twice
    // What lies beside the files (Artwork.h): pictures' files and words, each empty when there is none.
    std::string poster = {}, backdrop = {}, logo = {}, plot = {}, certificate = {};
    std::vector<std::string> genres = {}, directors = {}, cast = {};
    bool operator==(const Title&) const = default;
};

// A show's seasons, in order, the specials (0) last.
std::vector<int> Seasons(const Title& show);

// A film's file and the folder it was looked for in: its name is read from there down.
struct Found {
    std::filesystem::path root, file;
};

// The titles of the files, by name; one title may have files in several folders.
std::vector<Title> Gather(const std::vector<Found>& files, int latestYear);

// The film files under a folder; samples and trailers are not films. What cannot be read is passed over.
std::vector<Found> FindFilms(const std::filesystem::path& root, std::stop_token stop);

} // namespace Lumen
