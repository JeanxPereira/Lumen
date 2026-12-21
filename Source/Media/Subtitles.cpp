#include "Media/Subtitles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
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
    {"vi", "vie", "", "Vietnamese"},  {"zh", "zho", "chi", "Chinese"},
};
struct Region {
    const char *code, *name;
};
constexpr Region kRegions[] = {
    {"br", "Brazil"},     {"pt", "Portugal"},      {"us", "United States"},  {"gb", "United Kingdom"}, {"es", "Spain"},
    {"mx", "Mexico"},     {"419", "Latin America"}, {"fr", "France"},        {"ca", "Canada"},         {"cn", "China mainland"},
    {"tw", "Taiwan"},     {"hk", "Hong Kong"},     {"hans", "Simplified"},   {"hant", "Traditional"},
};

const Language* LanguageOf(std::string_view code) {
    std::string lowered = Lowered(code);
    if (const std::size_t cut = lowered.find_first_of("-_"); cut != std::string::npos) lowered.resize(cut);
    for (const Language& language : kLanguages)
        if (lowered == language.two || lowered == language.three || (*language.other != 0 && lowered == language.other)) return &language;
    return nullptr;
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

std::string TrackName(const std::string& title, const std::string& language, std::size_t number) {
    if (language.empty() || Lowered(language) == "und") return title.empty() ? "Track " + std::to_string(number) : title;
    const std::string name = LanguageName(language);
    if (title.empty()) return name;
    // A title that already names the language says it all.
    const Language* const known = LanguageOf(language);
    if (known != nullptr && Lowered(title).find(Lowered(known->name)) != std::string::npos) return title;
    return name + " (" + title + ")";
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
