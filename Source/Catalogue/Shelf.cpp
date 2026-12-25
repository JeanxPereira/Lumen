#include "Catalogue/Shelf.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>

namespace Lumen {

namespace {

// Whether a show goes on with the episode after one.
bool GoesOn(const Title& show, std::size_t at, const std::string& now) {
    if (at + 1 >= show.videos.size()) return false;
    const Video& next = show.videos[at + 1];
    return !next.path.empty() || (next.released <= now && (next.season != 0 || show.videos[at].season == 0));
}

} // namespace

std::size_t ColumnsOf(GridStyle style, double width) {
    constexpr std::size_t kWide[] = {3, 4, 5}, kLibrary[] = {3, 3, 4}, kPoster[] = {5, 6, 8};
    const std::size_t size = width < 1000.0 ? 0 : width < 1320.0 ? 1 : 2;
    return style == GridStyle::Wide ? kWide[size] : style == GridStyle::Poster ? kPoster[size] : kLibrary[size];
}

double CardWidth(GridStyle style, double width) {
    const auto columns = static_cast<double>(ColumnsOf(style, width));
    return std::max(1.0, std::floor((width - 2.0 * kPageMargin - (columns - 1.0) * kCardGap) / columns));
}

double ShelfEnd(double card, std::size_t count, double width) {
    if (count == 0) return 0.0;
    const double content = static_cast<double>(count) * (card + kCardGap) - kCardGap;
    return std::max(0.0, content - (width - 2.0 * kPageMargin));
}

double TurnShelf(double offset, bool forward, double card, std::size_t count, double width) {
    const double step = card + kCardGap, page = step * std::max(1.0, std::trunc((width - 2.0 * kPageMargin + kCardGap) / step));
    const double over = std::remainder(offset, page);
    return std::clamp(forward ? offset + page - over : offset - page - over, 0.0, ShelfEnd(card, count, width));
}

std::size_t NextVideo(const Title& title, const std::vector<Seen>& films) {
    return NextVideos({title}, films).front();
}

std::vector<std::size_t> NextVideos(const std::vector<Title>& titles, const std::vector<Seen>& films) {
    std::unordered_map<std::string, std::pair<std::size_t, std::size_t>> places;
    for (std::size_t i = 0; i < titles.size(); ++i)
        for (std::size_t j = 0; j < titles[i].videos.size(); ++j) places.emplace(KeyOf(titles[i], titles[i].videos[j]), std::pair(i, j));
    std::vector<std::size_t> next(titles.size(), 0);
    const std::string now = Photon::NowText();
    std::vector<bool> told(titles.size(), false);
    for (const Seen& film : films) {   // the last played first
        const auto place = places.find(film.Key());
        if (place == places.end()) continue;
        const auto [title, at] = place->second;
        if (told[title]) continue;
        told[title] = true;
        const bool on = WatchedOf(film) == Watched::Yes && titles[title].kind == Title::Kind::Show;
        next[title] = !on ? at : GoesOn(titles[title], at, now) ? at + 1 : 0;
    }
    return next;
}

} // namespace Lumen
