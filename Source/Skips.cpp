#include "Skips.h"

#include "Following.h"
#include "Library.h"
#include "Media/SoundPrint.h"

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
constexpr std::uint32_t kKept = 0x3150534C;      // "LSP1": what a kept print's file begins with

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
fs::path KeptPrint(const fs::path& file, const fs::path& folder) {
    std::error_code failed;
    const std::string named = PathText(file) + "|" + std::to_string(fs::file_size(file, failed)) + "|" + std::to_string(fs::last_write_time(file, failed).time_since_epoch().count());
    std::uint64_t hash = 0xCBF29CE484222325;   // FNV-1a
    for (const char c : named) hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001B3;
    return folder / (std::format("{:016x}", hash) + ".print");
}

std::vector<std::uint32_t> PrintOfFile(const fs::path& file, const fs::path& folder, std::stop_token stop) {
    const fs::path at = folder.empty() ? fs::path() : KeptPrint(file, folder);
    if (std::ifstream in(at, std::ios::binary); !at.empty() && in) {
        const std::string bytes((std::istreambuf_iterator<char>(in)), {});
        std::vector<std::uint32_t> kept(bytes.size() / sizeof(std::uint32_t));
        std::copy_n(bytes.data(), kept.size() * sizeof(std::uint32_t), reinterpret_cast<char*>(kept.data()));
        if (!kept.empty() && kept.front() == kKept) return kept.erase(kept.begin()), kept;
    }
    std::vector<std::uint32_t> print = ReadPrint(file, kSearched, stop);
    if (at.empty() || stop.stop_requested()) return print;
    // A file without a sound is kept too: it is not read again.
    std::error_code failed;
    fs::create_directories(folder, failed);
    const fs::path part = fs::path(at).replace_extension(".part");
    {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&kKept), sizeof(kKept));
        out.write(reinterpret_cast<const char*>(print.data()), static_cast<std::streamsize>(print.size() * sizeof(std::uint32_t)));
        if (!out) return print;
    }
    fs::rename(part, at, failed);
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
    constexpr std::size_t kAsked = 3;   // an episode may have no opening, or another
    const std::vector<fs::path> others = SeasonBeside(file, stop);
    if (others.empty()) return std::nullopt;
    const std::vector<std::uint32_t> own = PrintOfFile(file, kept, stop);
    for (std::size_t i = 0; i < others.size() && i < kAsked && !own.empty() && !stop.stop_requested(); ++i)
        if (const std::optional<Common> common = CommonSound(own, PrintOfFile(others[i], kept, stop), kLeast, kMost)) return Skip{common->from, common->to, "Skip Intro"};
    return std::nullopt;
}

} // namespace Lumen
