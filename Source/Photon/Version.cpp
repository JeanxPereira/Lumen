#include "Photon/Version.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

namespace Lumen::Photon {

namespace {

// Words with the pictograph they stand after, which often says what they are.
struct Part {
    char32_t mark = 0;
    std::string words;
};
using Lines = std::vector<std::vector<Part>>;

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

std::string Trimmed(std::string_view text) {
    const std::size_t from = text.find_first_not_of(" \t\r");
    return from == std::string_view::npos ? std::string() : std::string(text.substr(from, text.find_last_not_of(" \t\r") - from + 1));
}

// The character at `at`, which goes past it; a byte that begins none is skipped as U+FFFD.
char32_t Next(std::string_view text, std::size_t& at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char first = byte(at++);
    if (first < 0x80) return first;
    const int more = first >= 0xF0 && first < 0xF8 ? 3 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xC0 && first < 0xE0 ? 1 : 0;
    char32_t point = more == 3 ? first & 0x07u : more == 2 ? first & 0x0Fu : first & 0x1Fu;
    if (more == 0) return 0xFFFD;
    for (int i = 0; i < more; ++i) {
        if (at >= text.size() || (byte(at) & 0xC0) != 0x80) return 0xFFFD;
        point = (point << 6) | (byte(at++) & 0x3Fu);
    }
    return point;
}

constexpr bool Between(char32_t point, char32_t first, char32_t last) { return point >= first && point <= last; }

// The text in lines and parts, with what the system's font has no glyph for taken out or spelled.
Lines Read(std::string_view text) {
    Lines lines(1);
    Part part;
    bool flag = false;   // half of one was read
    const auto end = [&] {
        part.words = Trimmed(part.words);
        if (!part.words.empty()) lines.back().push_back(std::move(part));
        part = {}, flag = false;
    };
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t from = at;
        const char32_t point = Next(text, at);
        if (point == '\n') {
            end();
            if (!lines.back().empty()) lines.emplace_back();
        } else if (Between(point, 0x1F1E6, 0x1F1FF)) {
            // A flag is the two letters of its country.
            if (!flag && !part.words.empty() && part.words.back() != ' ') part.words += ' ';
            part.words += static_cast<char>('A' + (point - 0x1F1E6)), flag = !flag;
        } else if (Between(point, 0x1D400, 0x1D6A3)) {
            const char32_t letter = (point - 0x1D400) % 52;   // bold, italic and the like
            part.words += static_cast<char>(letter < 26 ? 'A' + letter : 'a' + (letter - 26));
        } else if (Between(point, 0x1D7CE, 0x1D7FF)) {
            part.words += static_cast<char>('0' + (point - 0x1D7CE) % 10);
        } else if (point == 0xFFFD || (point < 0x20 && point != '\t') || Between(point, 0x200B, 0x200F) || Between(point, 0x2060, 0x206F) || Between(point, 0xFE00, 0xFE0F) || point == 0xFEFF || point == 0x20E3 ||
                   Between(point, 0x1F3FB, 0x1F3FF) || point >= 0xE0000) {
            // Joins and variants of what stands before.
        } else if (Between(point, 0x2300, 0x23FF) || Between(point, 0x2500, 0x27BF) || Between(point, 0x2B00, 0x2BFF) || point >= 0x1F000) {
            end(), part.mark = point;
        } else {
            part.words += text.substr(from, at - from);
        }
    }
    end();
    if (lines.back().empty()) lines.pop_back();
    return lines;
}

struct Size {
    std::string text;
    bool alone = false;   // the words say nothing else
};
// The first size in the words: "70.1 GB", "700MiB"; a speed ("5 MB/s") is none.
Size SizeIn(std::string_view words) {
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (!Digit(words[i]) || (i > 0 && (Digit(words[i - 1]) || Letter(words[i - 1]) || words[i - 1] == '.' || words[i - 1] == ','))) continue;
        std::size_t to = i;
        while (to < words.size() && (Digit(words[to]) || ((words[to] == '.' || words[to] == ',') && to + 1 < words.size() && Digit(words[to + 1])))) ++to;
        std::size_t unit = to;
        if (unit < words.size() && words[unit] == ' ') ++unit;
        if (unit >= words.size()) return {};
        const char scale = Lower(words[unit]);
        if (scale != 'm' && scale != 'g' && scale != 't') continue;
        std::size_t end = unit + 1;
        if (end < words.size() && Lower(words[end]) == 'i') ++end;
        if (end >= words.size() || Lower(words[end]) != 'b') continue;
        ++end;
        if (end < words.size() && (Letter(words[end]) || Digit(words[end]) || words[end] == '/')) continue;
        return {std::string(words.substr(i, to - i)) + " " + static_cast<char>(scale - 'a' + 'A') + "B", i == 0 && end == words.size()};
    }
    return {};
}

// The words of a release's name, in small letters: "hdr10+" is one.
std::vector<std::string> Tokens(std::string_view text) {
    std::vector<std::string> tokens(1);
    for (const char c : text) {
        if (Digit(c) || Letter(c) || c == '+') tokens.back() += Lower(c);
        else if (!tokens.back().empty()) tokens.emplace_back();
    }
    if (tokens.back().empty()) tokens.pop_back();
    return tokens;
}

std::string Plain(const Lines& lines) {
    std::string all;
    for (const std::vector<Part>& line : lines)
        for (const Part& part : line) all += part.words + "\n";
    return all;
}

void ReadQuality(const std::array<std::vector<std::string>, 3>& said, Version& version) {
    constexpr std::array<std::pair<std::string_view, const char*>, 14> kQualities{{{"4k", "4K"}, {"2160p", "4K"}, {"3840x2160", "4K"}, {"1440p", "1440p"}, {"1080p", "1080p"}, {"1080i", "1080i"}, {"fhd", "1080p"},
                                                                                {"1920x1080", "1080p"}, {"720p", "720p"}, {"1280x720", "720p"}, {"576p", "576p"}, {"480p", "480p"}, {"360p", "360p"}, {"240p", "240p"}}};
    const auto has = [&](std::string_view word) { return std::ranges::any_of(said, [&](const std::vector<std::string>& words) { return std::ranges::find(words, word) != words.end(); }); };
    for (const std::vector<std::string>& words : said)
        for (const std::string& word : words)
            if (const auto known = std::ranges::find(kQualities, word, [](const auto& each) { return each.first; }); known != kQualities.end() && version.quality.empty()) version.quality = known->second;
    // A disc's name says it of a smaller copy of it too.
    if (version.quality.empty() && has("uhd")) version.quality = "4K";
    const bool vision = has("dv") || has("dovi") || std::ranges::any_of(said, [](const std::vector<std::string>& words) {
        constexpr std::array<std::string_view, 2> kName{"dolby", "vision"};
        return !std::ranges::search(words, kName).empty();
    });
    const std::string other = has("hdr10+") || has("hdr10plus") ? "HDR10+" : has("hdr") || has("hdr10") ? "HDR" : has("hlg") ? "HLG" : "";
    version.range = !vision ? other : other.empty() ? "Dolby Vision" : other + " \xC2\xB7 DV";
}

void Add(std::string& all, const std::string& words) {
    if (!words.empty()) all += (all.empty() ? "" : " \xC2\xB7 ") + words;
}

} // namespace

const char* NameOf(Sharpness sharpness) {
    switch (sharpness) {
        case Sharpness::UltraHd: return "4K";
        case Sharpness::QuadHd: return "1440p";
        case Sharpness::FullHd: return "1080p";
        case Sharpness::Hd: return "720p";
        case Sharpness::Standard: return "SD";
        case Sharpness::Unsaid: break;
    }
    return "Other";
}

Sharpness SharpnessOf(const Version& version) {
    if (version.quality.empty()) return Sharpness::Unsaid;
    if (version.quality == "1080i") return Sharpness::FullHd;
    const auto named = std::ranges::find(kSharpnesses, std::string_view(version.quality), [](Sharpness each) { return std::string_view(NameOf(each)); });
    return named != kSharpnesses.end() ? *named : Sharpness::Standard;
}

std::string SizeText(std::uint64_t bytes) {
    const double size = static_cast<double>(bytes);
    if (size >= 1e12) return std::format("{:.2f} TB", size / 1e12);
    if (size >= 1e9) return std::format("{:.1f} GB", size / 1e9);
    return size >= 1e6 ? std::format("{:.0f} MB", size / 1e6) : std::format("{:.0f} KB", std::max(size / 1e3, 1.0));
}

Version VersionOf(const Stream& stream) {
    const Lines name = Read(stream.name), file = Read(stream.filename);
    Lines description = Read(stream.description);
    Version version;
    ReadQuality({Tokens(Plain(name)), Tokens(Plain(file)), Tokens(Plain(description))}, version);
    if (stream.videoSize && *stream.videoSize > 0) version.size = SizeText(*stream.videoSize);
    for (std::vector<Part>& line : description)
        std::erase_if(line, [&](Part& part) {
            constexpr char32_t kPerson = 0x1F464, kPeople = 0x1F465;
            if ((part.mark == kPerson || part.mark == kPeople) && std::ranges::all_of(part.words, Digit)) part.words += part.words == "1" ? " seeder" : " seeders";
            const Size size = SizeIn(part.words);
            if (version.size.empty()) version.size = size.text;
            return size.alone;   // it is said in its own place
        });
    if (version.size.empty())
        for (const std::vector<Part>& line : name)
            for (const Part& part : line)
                if (version.size.empty()) version.size = SizeIn(part.words).text;
    std::erase_if(description, [](const std::vector<Part>& line) { return line.empty(); });
    const auto joined = [](const std::vector<Part>& line) {
        std::string all;
        for (const Part& part : line) Add(all, part.words);
        return all;
    };
    for (const std::vector<Part>& line : name) Add(version.name, joined(line));
    if (!description.empty()) {
        version.title = joined(description.front());
        for (std::size_t i = 1; i < description.size(); ++i) Add(version.about, joined(description[i]));
    } else if (!file.empty()) {
        version.title = joined(file.front());
    }
    if (version.title.empty()) version.title = version.name;
    if (version.title == version.name || version.name == version.quality) version.name.clear();
    if (version.title.empty()) version.title = "Unnamed";
    return version;
}

} // namespace Lumen::Photon
