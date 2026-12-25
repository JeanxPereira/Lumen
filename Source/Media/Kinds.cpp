#include "Media/Kinds.h"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace Lumen {

namespace {

constexpr std::string_view kFilms[] = {"mkv", "mp4", "m4v", "mov", "avi", "webm", "ts", "m2ts", "mts", "mpg", "mpeg", "wmv", "flv", "ogv", "3gp"};
constexpr std::string_view kSounds[] = {"mp3", "m4a", "aac", "flac", "ogg", "opus", "wav"};

} // namespace

MediaKind KindOf(const std::filesystem::path& file) {
    // By its units: a name need not fit the code page.
    std::string extension;
    for (const auto c : file.extension().native()) {
        if (c == '.') continue;
        if (c <= 0 || c >= 0x80) return MediaKind::None;
        extension += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    if (std::ranges::find(kFilms, extension) != std::end(kFilms)) return MediaKind::Film;
    return std::ranges::find(kSounds, extension) != std::end(kSounds) ? MediaKind::Sound : MediaKind::None;
}

std::vector<std::string> PlayableExtensions() {
    std::vector<std::string> all(std::begin(kFilms), std::end(kFilms));
    all.insert(all.end(), std::begin(kSounds), std::end(kSounds));
    return all;
}

} // namespace Lumen
