#include "Photon/FindSubtitles.h"

#include "Media/SubtitleStream.h"
#include "Photon/Network.h"

#include <chrono>
#include <set>
#include <string>
#include <utility>

namespace Lumen::Photon {

void FindSubtitles(const std::vector<Addon>& addOns, const Film& film, const Stream& stream, std::stop_token stop, const std::function<void(std::vector<Subtitles>)>& found) {
    std::set<std::string> known;
    const auto give = [&](std::vector<Subtitles> some) {
        std::erase_if(some, [&](const Subtitles& each) { return !(each.url.starts_with("https://") || each.url.starts_with("http://")) || !known.insert(each.url).second; });
        if (!some.empty() && !stop.stop_requested()) found(std::move(some));
    };
    give(stream.subtitles);
    AskSubtitles(addOns, SubtitlesRequest(film.type, film.video, stream), stop, [&](SubtitlesAnswer answer) { give(std::move(answer.subtitles)); });
}

std::optional<SubtitleCues> ReadSubtitles(const Subtitles& subtitles, std::stop_token stop) {
    constexpr FetchLimits kLimits{std::chrono::milliseconds(20000), 8u << 20};
    std::string bytes;
    if (Fetch(subtitles.url, std::move(stop), &bytes, kLimits)) return std::nullopt;
    SubtitleCues cues = ReadSubtitleText(std::move(bytes), subtitles.language);
    return cues.Count() > 0 ? std::optional(std::move(cues)) : std::nullopt;
}

} // namespace Lumen::Photon
