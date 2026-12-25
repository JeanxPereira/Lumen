#include "Photon/Film.h"

#include <chrono>
#include <format>

namespace Lumen::Photon {

std::string KeyOf(std::string_view type, std::string_view title, std::string_view video) {
    std::string key = "add-on " + std::string(type) + "/" + std::string(title);
    if (type == "series") key += " " + std::string(video);
    return key;
}

std::string EpisodeWords(int season, int episode) { return (season == 0 ? "Special " : "S" + std::to_string(season) + ", E") + std::to_string(episode); }

std::string NowText() { return std::format("{:%FT%T}Z", std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now())); }

std::string Film::Key() const { return KeyOf(type, title, video); }

std::string Film::Words() const { return season ? name + " \xC2\xB7 " + EpisodeWords(*season, episode) : name; }

} // namespace Lumen::Photon
