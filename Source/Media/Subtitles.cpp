#include "Media/Subtitles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <utility>

namespace Lumen {

namespace {

bool Same(const Subtitle& a, const Subtitle& b) {
    return std::fabs(a.start - b.start) < 1e-3 && a.text == b.text && a.pictures.size() == b.pictures.size() && (!a.pictures.empty() || std::fabs(a.end - b.end) < 1e-3);
}

std::string Lowered(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return out;
}

// ISO 639-1, 639-2/T, 639-2/B (empty: the same) and the English name.
struct Language {
    const char *two, *three, *other, *name;
};
constexpr Language kLanguages[] = {
    {"ar", "ara", "", "Arabic"},      {"bg", "bul", "", "Bulgarian"},    {"bn", "ben", "", "Bangla"},       {"ca", "cat", "", "Catalan"},
    {"cs", "ces", "cze", "Czech"},    {"da", "dan", "", "Danish"},       {"de", "deu", "ger", "German"},    {"el", "ell", "gre", "Greek"},
    {"en", "eng", "", "English"},     {"es", "spa", "", "Spanish"},      {"et", "est", "", "Estonian"},     {"eu", "eus", "baq", "Basque"},
    {"fa", "fas", "per", "Persian"},  {"fi", "fin", "", "Finnish"},      {"fr", "fra", "fre", "French"},    {"gl", "glg", "", "Galician"},
    {"he", "heb", "", "Hebrew"},      {"hi", "hin", "", "Hindi"},        {"hr", "hrv", "", "Croatian"},     {"hu", "hun", "", "Hungarian"},
    {"id", "ind", "", "Indonesian"},  {"is", "isl", "ice", "Icelandic"}, {"it", "ita", "", "Italian"},      {"ja", "jpn", "", "Japanese"},
    {"ko", "kor", "", "Korean"},      {"lt", "lit", "", "Lithuanian"},   {"lv", "lav", "", "Latvian"},      {"ms", "msa", "may", "Malay"},
    {"nb", "nob", "", "Norwegian Bokm\xC3\xA5l"}, {"nl", "nld", "dut", "Dutch"}, {"no", "nor", "", "Norwegian"}, {"pl", "pol", "", "Polish"},
    {"pt", "por", "", "Portuguese"},  {"ro", "ron", "rum", "Romanian"},  {"ru", "rus", "", "Russian"},      {"sk", "slk", "slo", "Slovak"},
    {"sl", "slv", "", "Slovenian"},   {"sr", "srp", "", "Serbian"},      {"sv", "swe", "", "Swedish"},      {"ta", "tam", "", "Tamil"},
    {"te", "tel", "", "Telugu"},      {"th", "tha", "", "Thai"},         {"tr", "tur", "", "Turkish"},      {"uk", "ukr", "", "Ukrainian"},
    {"vi", "vie", "", "Vietnamese"},  {"zh", "zho", "chi", "Chinese"},   {"az", "aze", "", "Azerbaijani"},  {"be", "bel", "", "Belarusian"},
    {"bs", "bos", "", "Bosnian"},     {"hy", "hye", "arm", "Armenian"},  {"ka", "kat", "geo", "Georgian"},  {"kk", "kaz", "", "Kazakh"},
    {"km", "khm", "", "Khmer"},       {"kn", "kan", "", "Kannada"},      {"mk", "mkd", "mac", "Macedonian"}, {"ml", "mal", "", "Malayalam"},
    {"mn", "mon", "", "Mongolian"},   {"my", "mya", "bur", "Burmese"},   {"si", "sin", "", "Sinhala"},      {"sq", "sqi", "alb", "Albanian"},
    {"sw", "swa", "", "Swahili"},     {"tl", "tgl", "fil", "Filipino"},  {"ur", "urd", "", "Urdu"},
};
struct Region {
    const char *code, *name;
};
constexpr Region kRegions[] = {
    {"br", "Brazil"},     {"pt", "Portugal"},      {"us", "United States"},  {"gb", "United Kingdom"}, {"es", "Spain"},
    {"mx", "Mexico"},     {"419", "Latin America"}, {"fr", "France"},        {"ca", "Canada"},         {"cn", "China mainland"},
    {"tw", "Taiwan"},     {"hk", "Hong Kong"},     {"hans", "Simplified"},   {"hant", "Traditional"},
};

// OpenSubtitles has codes of its own, which its add-ons give as they are.
std::string_view Usual(std::string_view code) {
    static constexpr std::pair<std::string_view, std::string_view> kTheirs[] = {{"pob", "pt-BR"}, {"pb", "pt-BR"}, {"pom", "pt-PT"}, {"spl", "es-419"}, {"ea", "es-419"}, {"spn", "es-ES"},
                                                                                {"zht", "zh-Hant"}, {"zhc", "zh-Hans"}, {"scc", "sr"}, {"frc", "fr-CA"}};
    const std::string lowered = Lowered(code);
    const auto known = std::ranges::find(kTheirs, lowered, [](const auto& each) { return each.first; });
    return known != std::end(kTheirs) ? known->second : code;
}

const Language* LanguageOf(std::string_view code) {
    std::string lowered = Lowered(Usual(code));
    if (const std::size_t cut = lowered.find_first_of("-_"); cut != std::string::npos) lowered.resize(cut);
    for (const Language& language : kLanguages)
        if (lowered == language.two || lowered == language.three || (*language.other != 0 && lowered == language.other)) return &language;
    return nullptr;
}

// The words of a release's name, each once.
std::set<std::string> WordsOf(std::string_view name) {
    std::set<std::string> words;
    std::string word;
    for (const char c : Lowered(name) + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0 || static_cast<unsigned char>(c) >= 0x80) word += c;
        else if (!word.empty()) words.insert(std::exchange(word, {}));
    }
    for (const char* const kind : {"mkv", "mp4", "avi", "srt", "ass", "vtt"}) words.erase(kind);
    return words;
}

// A name in a menu's room: its beginning and its end, where a release says whose it is. No letter is cut.
std::string Shortened(const std::string& name) {
    constexpr std::size_t kMost = 56, kEnd = 24;
    const auto inside = [&](std::size_t at) { return (static_cast<unsigned char>(name[at]) & 0xC0) == 0x80; };
    if (name.size() <= kMost) return name;
    std::size_t from = kMost - kEnd, to = name.size() - kEnd;
    while (inside(from)) --from;
    while (inside(to)) ++to;
    return name.substr(0, from) + "\xE2\x80\xA6" + name.substr(to);
}

} // namespace

void SubtitleCues::Add(Subtitle cue) {
    if (cue.end <= cue.start) return;
    const auto place = std::ranges::upper_bound(cues_, cue.start + 1e-3, {}, [](const auto& held) { return held->start; });
    for (auto it = place; it != cues_.begin() && (*std::prev(it))->start > cue.start - 1e-3; --it)
        if (Same(**std::prev(it), cue)) return;
    cues_.insert(place, std::make_shared<const Subtitle>(std::move(cue)));
}

void SubtitleCues::Close(double seconds) {
    for (std::shared_ptr<const Subtitle>& cue : cues_) {
        if (cue->end < Subtitle::kOpen || cue->start >= seconds - 1e-3) continue;
        auto closed = std::make_shared<Subtitle>(*cue);
        closed->end = seconds;
        cue = std::move(closed);
    }
}

void SubtitleCues::DropOpen() {
    std::erase_if(cues_, [](const auto& cue) { return cue->end >= Subtitle::kOpen; });
}

void SubtitleCues::Keep(std::size_t most, double seconds) {
    while (cues_.size() > most) {
        const bool first = std::fabs(cues_.front()->start - seconds) >= std::fabs(cues_.back()->start - seconds);
        cues_.erase(first ? cues_.begin() : std::prev(cues_.end()));
    }
}

std::vector<std::shared_ptr<const Subtitle>> SubtitleCues::At(double seconds) const {
    std::vector<std::shared_ptr<const Subtitle>> shown;
    for (const std::shared_ptr<const Subtitle>& cue : cues_) {
        if (cue->start > seconds) break;
        if (seconds < cue->end) shown.push_back(cue);
    }
    return shown;
}

std::string SubtitleTextOf(std::string_view event) {
    for (int field = 0; field < 8; ++field) {
        const std::size_t comma = event.find(',');
        if (comma == std::string_view::npos) return {};
        event.remove_prefix(comma + 1);
    }
    std::string text;
    bool drawing = false;
    for (std::size_t i = 0; i < event.size(); ++i) {
        const char c = event[i];
        if (const std::size_t end = c == '{' ? event.find('}', i) : std::string_view::npos; end != std::string_view::npos) {
            // \p1 and up begin a drawing, \p0 ends it; \pos and \pbo are others.
            const std::string_view tags = event.substr(i, end - i);
            for (std::size_t at = tags.find("\\p"); at != std::string_view::npos; at = tags.find("\\p", at + 2))
                if (at + 2 < tags.size() && std::isdigit(static_cast<unsigned char>(tags[at + 2])) != 0) drawing = tags[at + 2] != '0';
            i = end;
            continue;
        }
        if (drawing || c == '\r') continue;
        const char next = c == '\\' && i + 1 < event.size() ? event[i + 1] : '\0';
        if (next == 'N' || next == 'n' || next == 'h') {
            text += next == 'h' ? ' ' : '\n';
            ++i;
        } else {
            text += c;
        }
    }
    // Each line without the blanks at its ends, and no empty line.
    std::string out;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        std::string_view line = std::string_view(text).substr(at, end - at);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
        if (!line.empty()) out += (out.empty() ? "" : "\n") + std::string(line);
        at = end + 1;
    }
    return out;
}

std::string LanguageName(std::string_view code) {
    code = Usual(code);
    const Language* const language = LanguageOf(code);
    if (language == nullptr) return std::string(code);
    const std::string name = language->name;
    const std::size_t cut = code.find_first_of("-_");
    if (cut == std::string_view::npos) return name;
    const std::string region = Lowered(code.substr(cut + 1));
    for (const Region& known : kRegions)
        if (region == known.code) return name + " (" + known.name + ")";
    return name + " (" + std::string(code.substr(cut + 1)) + ")";
}

std::size_t LanguageRank(std::string_view language, const std::vector<std::string>& languages) {
    const Language* one = LanguageOf(language);
    // An add-on may write the name: "Portuguese (Brazil)".
    if (one == nullptr)
        for (const Language& known : kLanguages)
            if (Lowered(language).contains(Lowered(known.name))) one = &known;
    if (one == nullptr) return SubtitleTrack::kForeign;
    const std::string name = LanguageName(language);
    std::size_t rank = SubtitleTrack::kForeign;
    for (std::size_t i = 0; i < languages.size(); ++i)
        if (LanguageOf(languages[i]) == one) rank = std::min(rank, i * 2 + (LanguageName(languages[i]) == name ? 0 : 1));
    return rank;
}

double Likeness(std::string_view one, std::string_view other) {
    const std::set<std::string> first = WordsOf(one), second = WordsOf(other);
    if (first.empty() || second.empty()) return 0.0;
    const auto shared = std::ranges::count_if(first, [&](const std::string& word) { return second.contains(word); });
    return 2.0 * static_cast<double>(shared) / static_cast<double>(first.size() + second.size());
}

const char* LegacyEncoding(std::string_view language) {
    static constexpr std::pair<const char*, std::string_view> kPages[] = {{"CP1250", "pl cs sk hu sl hr bs ro sq"}, {"CP1251", "ru uk bg sr mk be"}, {"CP1253", "el"}, {"CP1254", "tr az"}, {"CP1255", "he"}, {"CP1256", "ar fa ur"},
                                                                          {"CP1257", "lt lv et"}, {"CP1258", "vi"}, {"CP874", "th"}, {"CP932", "ja"}, {"CP949", "ko"}};
    const Language* const known = LanguageOf(language);
    if (known == nullptr) return "CP1252";
    if (std::string_view(known->two) == "zh") return LanguageName(language).contains("Traditional") || LanguageName(language).contains("Taiwan") ? "BIG5" : "GB18030";
    for (const auto& [page, codes] : kPages)
        if (codes.contains(known->two)) return page;
    return "CP1252";
}

std::string TrackName(const std::string& title, const std::string& language, std::size_t number) {
    if (language.empty() || Lowered(language) == "und") return title.empty() ? "Track " + std::to_string(number) : title;
    const std::string name = LanguageName(language);
    if (title.empty()) return name;
    // A title that already names the language says it all.
    const Language* const known = LanguageOf(language);
    if (known != nullptr && Lowered(title).find(Lowered(known->name)) != std::string::npos) return title;
    return name + " (" + title + ")";
}

std::vector<std::string> TrackNames(const std::vector<SubtitleTrack>& tracks) {
    std::vector<std::string> names;
    std::map<std::string, int> times;
    for (const SubtitleTrack& track : tracks) {
        std::string name = track.title.empty() && !track.release.empty() ? Shortened(track.release) : TrackName(track.title, track.language, names.size() + 1);
        if (track.added) {
            if (const int time = ++times[name]; time > 1) name += " " + std::to_string(time);
            if (track.failed) name += " (did not load)";
        }
        names.push_back(std::move(name));
    }
    return names;
}

TrackGroups GroupTracks(const std::vector<SubtitleTrack>& tracks) {
    TrackGroups groups;
    std::map<std::string, std::vector<std::size_t>> languages;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].added) languages[LanguageName(tracks[i].language)].push_back(i);
        else groups.own.push_back(i);
    }
    for (auto& [name, places] : languages) {
        std::ranges::stable_sort(places, std::greater(), [&](std::size_t track) { return tracks[track].likeness; });
        (tracks[places.front()].rank != SubtitleTrack::kForeign ? groups.near : groups.others).push_back({name, std::move(places)});
    }
    std::ranges::stable_sort(groups.near, {}, [&](const LanguageGroup& group) { return tracks[group.tracks.front()].rank; });
    return groups;
}

std::optional<std::size_t> FindChosen(const std::vector<SubtitleTrack>& tracks, const std::string& language, const std::string& id, bool any) {
    std::optional<std::size_t> found;
    std::size_t rank = SubtitleTrack::kForeign;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (!tracks[i].added) continue;
        if (!id.empty() && tracks[i].id == id && tracks[i].language == language) return i;
        const std::size_t its = tracks[i].language == language ? 0 : LanguageRank(tracks[i].language, {language});
        if (any && its != SubtitleTrack::kForeign && (its < rank || (its == rank && tracks[i].likeness > tracks[*found].likeness))) found = i, rank = its;
    }
    return found;
}

std::optional<std::string> BesideTag(std::string_view filmStem, std::string_view fileStem) {
    if (Lowered(fileStem) == Lowered(filmStem)) return std::string();
    if (fileStem.size() <= filmStem.size() + 1 || fileStem[filmStem.size()] != '.' || Lowered(fileStem.substr(0, filmStem.size())) != Lowered(filmStem)) return std::nullopt;
    return std::string(fileStem.substr(filmStem.size() + 1));
}

std::optional<std::size_t> FirstSubtitles(const std::vector<SubtitleTrack>& tracks, const std::string& heardLanguage) {
    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].beside) return i;
    const auto same = [&](const std::string& language) {
        const Language *const first = LanguageOf(language), *const second = LanguageOf(heardLanguage);
        return first != nullptr ? first == second : language == heardLanguage;
    };
    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].forced && same(tracks[i].language)) return i;
    return std::nullopt;
}

} // namespace Lumen
