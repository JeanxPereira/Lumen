#pragma once

// A film's subtitles: the cues of a track by their times, and the text of one as the file's decoder gives it.

#include <Glassier/Types.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen {

// One of a film's subtitle tracks: the file's title for it, its language's code, each empty when nothing says; whether only what is
// foreign in the film is in it (forced); whether it is a file beside the film.
struct SubtitleTrack {
    static constexpr std::size_t kForeign = static_cast<std::size_t>(-1);
    std::string title, language;
    bool forced = false;
    bool beside = false;
    // An add-on's: found while the film plays, and read when it is chosen; `failed`, it could not be.
    bool added = false, failed = false;
    std::string id = {};            // the add-on's name for it
    std::string release = {};       // the film's file they were made for, when that is said
    std::size_t rank = kForeign;    // LanguageRank's, for the person
    double likeness = 0.0;          // Likeness of that file and the one that plays: what fits one release may be seconds off in another
    bool operator==(const SubtitleTrack&) const = default;
};

// A subtitle that is a picture (a Blu-ray's, a DVD's, a broadcast's), its frame in parts of the film's picture.
struct SubtitlePicture {
    Glassier::Rect frame;
    std::shared_ptr<const Glassier::Image> image;
    std::string key;   // another image, another key
};

// What shows from `start` until `end`, in seconds from the film's start: lines of text or pictures. A picture's end may be unknown
// when it is read (kOpen): the next one of its track, or an empty one, ends it.
struct Subtitle {
    static constexpr double kOpen = 1e18;
    double start = 0.0, end = 0.0;
    std::string text;
    std::vector<SubtitlePicture> pictures;
};

// A track's cues in the order of their starts. The same cue read again (after a seek) is one cue.
class SubtitleCues {
public:
    void Add(Subtitle cue);
    // What was still open at `seconds` ends there.
    void Close(double seconds);
    // A seek breaks the order the cues are read in: the open ones, whose ends would not come, go (they are read again).
    void DropOpen();
    // No more than `most` cues stay: the ones whose starts are farthest from `seconds` go.
    void Keep(std::size_t most, double seconds);
    // What shows at `seconds`, the earliest first.
    std::vector<std::shared_ptr<const Subtitle>> At(double seconds) const;
    std::size_t Count() const { return cues_.size(); }

private:
    std::vector<std::shared_ptr<const Subtitle>> cues_;
};

// The plain text of an event as FFmpeg writes every text subtitle: ASS, "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text".
// The overrides ({...}) are left out and drawings with them, \N and \n end a line, \h is a space.
std::string SubtitleTextOf(std::string_view event);

// A language's name in English from its code (ISO 639-1, 639-2, with a region: "pt-BR", or one of OpenSubtitles' own: "pob"); the code itself when
// it is not known.
std::string LanguageName(std::string_view code);
// Where a language, by its code or its name, stands among a person's, the lowest first; its own region comes before another's. kForeign: it is none
// of them.
std::size_t LanguageRank(std::string_view language, const std::vector<std::string>& languages);
// How alike two releases' names are, 0 to 1, by the words they share; neither case nor the files' kinds count.
double Likeness(std::string_view one, std::string_view other);
// What a subtitle file in a language is written in when it is not UTF-8, as iconv names it.
const char* LegacyEncoding(std::string_view language);

// The name a menu shows for a track: its language's and its title, or what there is of them, or its number (from 1).
std::string TrackName(const std::string& title, const std::string& language, std::size_t number);

// The names a menu shows for a film's tracks, each another's: the add-ons may have many in one language, told apart by their releases.
std::vector<std::string> TrackNames(const std::vector<SubtitleTrack>& tracks);

// A film's tracks as a menu of languages shows them, by their places: its own one by one, then the add-ons' by language, those of the person's
// before the others, which are in the alphabet's order; in a language the likeliest to fit is first.
struct LanguageGroup {
    std::string name;
    std::vector<std::size_t> tracks;
};
struct TrackGroups {
    std::vector<std::size_t> own;
    std::vector<LanguageGroup> near, others;
};
TrackGroups GroupTracks(const std::vector<SubtitleTrack>& tracks);

// The add-on's track that was chosen before: the very one, or, where any in its language will do, the likeliest to fit in its own region's, else in it.
std::optional<std::size_t> FindChosen(const std::vector<SubtitleTrack>& tracks, const std::string& language, const std::string& id, bool any);

// What a subtitle file's name says about it beside a film: "Film.pt-BR.srt" or "Film.srt" for "Film.mkv", the part between them (empty
// for none). No value when the file is not one of the film's.
std::optional<std::string> BesideTag(std::string_view filmStem, std::string_view fileStem);

// Which track shows as the film opens: a file beside it, else a forced track in the language that is heard. None otherwise.
std::optional<std::size_t> FirstSubtitles(const std::vector<SubtitleTrack>& tracks, const std::string& heardLanguage);

} // namespace Lumen
