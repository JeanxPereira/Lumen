#pragma once

// The films and the shows there are. A source gives them as a Stremio add-on does (a catalogue of titles, each with its videos, each
// with where it plays from), so that one can be a source here too.

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Lumen {

struct Video {
    std::string path;            // UTF-8, absolute
    std::optional<int> season;   // none: a film
    int episode = 0, lastEpisode = 0;
    std::string title;           // the episode's, when it is known
    std::string still = {}, plot = {};   // its picture (a file beside it, or an add-on's address) and what happens in it
    std::string id = {}, released = {};  // an add-on's: its id there and its day (ISO 8601); it has no path
    bool operator==(const Video&) const = default;
};

struct Title {
    enum class Kind { Film, Show };
    Kind kind = Kind::Film;
    std::string id;     // the same from one reading to the next
    std::string name;
    int year = 0;       // 0: not known
    std::vector<Video> videos;   // a show's in order; a film's files, more than one when it is there twice
    // What lies beside the files (Artwork.h) or an add-on tells (Told.h): pictures, by file or address, and words, each empty when there is none.
    std::string poster = {}, backdrop = {}, logo = {}, plot = {}, certificate = {};
    std::string rating = {}, runtime = {}, imdb = {};   // of ten, as it is written ("118 min"), and IMDb's id
    std::vector<std::string> genres = {}, directors = {}, cast = {};
    bool operator==(const Title&) const = default;
};

// The type and the id of an add-on's title (TitleOf in Told.h, "add-on type/id"); empty for one of the folders.
std::pair<std::string, std::string> ToldOf(const std::string& title);
// The id an add-on's video is asked by: a film's one video has its title's.
std::string VideoOf(const Title& title, const Video& video);
// What the films played know a title's video by (Seen::Key): its path, or an add-on's ids.
std::string KeyOf(const Title& title, const Video& video);

// A show's seasons, in order, the specials (0) last.
std::vector<int> Seasons(const Title& show);

// A film's file and the folder it was looked for in: its name is read from there down.
struct Found {
    std::filesystem::path root, file;
};

// The titles of the files, by name; one title may have files in several folders.
std::vector<Title> Gather(const std::vector<Found>& files, int latestYear);

// The titles whose names have a word beginning with each of these, or begin with them whatever is between; accents and case aside. Those that
// begin with them come first, else they stay in order.
std::vector<const Title*> FindTitles(const std::vector<Title>& titles, std::string_view words);

// The film files under a folder; samples and trailers are not films. What cannot be read is passed over.
std::vector<Found> FindFilms(const std::filesystem::path& root, std::stop_token stop);

} // namespace Lumen
