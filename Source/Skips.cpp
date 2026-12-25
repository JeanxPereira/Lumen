#include "Skips.h"

#include "Following.h"
#include "Library.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <utility>

namespace Lumen {

namespace {

namespace fs = std::filesystem;

constexpr double kLeast = 15.0, kMost = 180.0;   // seconds of an opening: less is a sound of the show's, more is the same episode
constexpr double kSearched = 600.0;              // of each film's beginning
constexpr double kEnding = 480.0;                // and of its end
constexpr std::size_t kAsked = 3;                // other episodes: one may have no opening, or another
constexpr std::uint32_t kKept = 0x3150534C, kKeptEnding = 0x3145534C;   // "LSP1", "LSE1": what a kept print's file begins with; an ending's
                                                                        // says next from which thousandth of a second it is

// A chapter's name without its case, its number and what is around it: "Opening 1" is "opening".
std::string Plain(std::string title) {
    std::ranges::transform(title, title.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto apart = [](char c) { return c == ' ' || c == '.' || c == '-' || c == '_' || c == ':' || c == '#' || (c >= '0' && c <= '9'); };
    while (!title.empty() && apart(title.back())) title.pop_back();
    title.erase(title.begin(), std::ranges::find_if_not(title, apart));
    return title;
}

bool Among(const std::string& name, std::initializer_list<const char*> names) {
    return std::ranges::any_of(names, [&](const char* one) { return name == one; });
}

// What a file is known by: its path, and that it is still the same.
fs::path KeptPrint(const fs::path& file, FilmPart part, const fs::path& folder) {
    std::error_code failed;
    const std::string named = PathText(file) + "|" + std::to_string(fs::file_size(file, failed)) + "|" + std::to_string(fs::last_write_time(file, failed).time_since_epoch().count());
    std::uint64_t hash = 0xCBF29CE484222325;   // FNV-1a
    for (const char c : named) hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001B3;
    return folder / (std::format("{:016x}", hash) + (part == FilmPart::Ending ? ".ending" : ".print"));
}

SoundPrint PrintOfFile(const fs::path& file, FilmPart part, const fs::path& folder, std::stop_token stop) {
    const fs::path at = folder.empty() ? fs::path() : KeptPrint(file, part, folder);
    const bool ending = part == FilmPart::Ending;
    if (std::ifstream in(at, std::ios::binary); !at.empty() && in) {
        const std::string bytes((std::istreambuf_iterator<char>(in)), {});
        std::vector<std::uint32_t> kept(bytes.size() / sizeof(std::uint32_t));
        std::copy_n(bytes.data(), kept.size() * sizeof(std::uint32_t), reinterpret_cast<char*>(kept.data()));
        if (!ending && !kept.empty() && kept.front() == kKept) return {0.0, {kept.begin() + 1, kept.end()}};
        if (ending && kept.size() >= 2 && kept.front() == kKeptEnding) return {kept[1] / 1000.0, {kept.begin() + 2, kept.end()}};
    }
    SoundPrint print = ReadPrint(file, part, ending ? kEnding : kSearched, stop);
    if (at.empty() || stop.stop_requested()) return print;
    // A file without a sound is kept too: it is not read again.
    std::error_code failed;
    fs::create_directories(folder, failed);
    const fs::path unfinished = fs::path(at).replace_extension(ending ? ".ending.part" : ".part");
    {
        std::ofstream out(unfinished, std::ios::binary);
        std::vector<std::uint32_t> words{ending ? kKeptEnding : kKept};
        if (ending) words.push_back(static_cast<std::uint32_t>(print.from * 1000.0));
        words.insert(words.end(), print.moments.begin(), print.moments.end());
        out.write(reinterpret_cast<const char*>(words.data()), static_cast<std::streamsize>(words.size() * sizeof(std::uint32_t)));
        if (!out) return print;
    }
    fs::rename(unfinished, at, failed);
    return print;
}

} // namespace

std::vector<Skip> SkipsOf(const std::vector<Chapter>& chapters, double duration) {
    std::vector<Skip> skips;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        const double from = chapters[i].start, to = i + 1 < chapters.size() ? chapters[i + 1].start : duration;
        if (from >= duration * 0.5 || to - from < 5.0 || to - from > kMost) continue;
        const std::string name = Plain(chapters[i].title);
        if (Among(name, {"intro", "op", "opening", "opening credits", "opening theme", "opening titles", "title sequence", "titles", "main title", "main titles", "theme song", "abertura", "vinheta"})) skips.push_back({from, to, "Skip Intro"});
        else if (Among(name, {"recap", "previously", "previously on", "resumo", "anteriormente"})) skips.push_back({from, to, "Skip Recap"});
    }
    return skips;
}

std::optional<Skip> FindOpening(const fs::path& file, const fs::path& kept, std::stop_token stop) {
    const std::vector<fs::path> others = SeasonBeside(file, stop);
    if (others.empty()) return std::nullopt;
    const std::vector<std::uint32_t> own = PrintOfFile(file, FilmPart::Beginning, kept, stop).moments;
    for (std::size_t i = 0; i < others.size() && i < kAsked && !own.empty() && !stop.stop_requested(); ++i)
        if (const std::optional<Common> common = CommonSound(own, PrintOfFile(others[i], FilmPart::Beginning, kept, stop).moments, kLeast, kMost)) return Skip{common->from, common->to, "Skip Intro"};
    return std::nullopt;
}

std::optional<double> CreditsIn(const SoundPrint& own, const SoundPrint& other) {
    constexpr double kShortest = 20.0, kLongest = 420.0;
    constexpr double kAfter = 35.0;   // what may follow them: a preview of the next, a studio's name; more is a scene, not to be passed over
    const std::optional<Common> common = CommonSound(own.moments, other.moments, kShortest, kLongest);
    if (!common) return std::nullopt;
    const double from = own.from + common->from, length = common->to - common->from;
    if (own.End() - from - length > kAfter || other.End() - other.from - common->other - length > kAfter) return std::nullopt;
    return from;
}

std::optional<double> FindCredits(const fs::path& file, const fs::path& kept, std::stop_token stop) {
    const std::vector<fs::path> others = SeasonBeside(file, stop);
    if (others.empty()) return std::nullopt;
    const SoundPrint own = PrintOfFile(file, FilmPart::Ending, kept, stop);
    for (std::size_t i = 0; i < others.size() && i < kAsked && !own.moments.empty() && !stop.stop_requested(); ++i)
        if (const std::optional<double> credits = CreditsIn(own, PrintOfFile(others[i], FilmPart::Ending, kept, stop))) return credits;
    return std::nullopt;
}

} // namespace Lumen
