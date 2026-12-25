#pragma once

// The films played before: where each was left and with which tracks, the last one first, kept in the user's preferences (domain "Lumen").

#include <Glassier/Asset/PropertyList.h>

#include <cstddef>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

struct Seen {
    std::string path;    // UTF-8, absolute
    std::string title;
    double position = 0.0, duration = 0.0;   // seconds
    std::size_t sound = 0;                   // the track heard
    std::optional<std::size_t> subtitles;    // the track shown, none: off
    bool played = false;                     // it was once seen to its end
    bool operator==(const Seen&) const = default;
};

enum class Watched { No, Partly, Yes };
// Apple's rule (VideosUI, VUIPlaybackUtilities): nothing in its first 15 s, over from a point that depends on its length.
Watched WatchedOf(const Seen& film);
// From where a film so long is over, in seconds; 0 when its length is not known.
double OverFrom(double duration);

// Where a film is taken up again: 0 when it was hardly begun or as good as over.
double ResumeAt(const Seen& film);
// The part played, 0 to 1, of a film that would be taken up again; 0 otherwise.
double PartPlayed(const Seen& film);
// What is left of a film that would be taken up again ("1 h 12 min left"), else how long it is ("1 h 52 min"); empty when that is not known.
std::string TimeText(const Seen& film);

// A film put first, in place of what was known of the same path (once played, it stays so); the oldest past `most` go.
void PutFirst(std::vector<Seen>& films, Seen film, std::size_t most);

Glassier::Asset::Value ToValue(const std::vector<Seen>& films);
// What is not a film is left out.
std::vector<Seen> FromValue(const Glassier::Asset::Value& value);

// How a path is kept.
std::string PathText(const std::filesystem::path& file);
// A path or a part of one as it stands, in UTF-8.
std::string Utf8(const std::filesystem::path& path);
std::filesystem::path PathOf(const std::string& text);

// The kept list. Any thread; another Lumen's films are read before each write.
class Library {
public:
    std::vector<Seen> Films() const;
    std::optional<Seen> Find(const std::string& path) const;
    void Remember(Seen film);
    void Forget(const std::string& path);
    void Clear();

private:
    void Write(const std::vector<Seen>& films) const;
    mutable std::mutex mutex_;
};

} // namespace Lumen
