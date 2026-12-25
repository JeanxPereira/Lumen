#pragma once

// How the TV app's catalogue divides a page and turns a shelf (Evidence: VideosUI, TvCatalogue26B131.md), and which episode comes next.

#include "Catalogue/Catalogue.h"
#include "Library.h"

#include <cstddef>
#include <vector>

namespace Lumen {

inline constexpr double kPageMargin = 40.0, kCardGap = 20.0;

// The grid styles the app names by number; which one a shelf has is its server's word there, and Lumen's own here.
enum class GridStyle { Wide, Library, Poster };   // 5 (3, 4, 5 columns), the library's 5 (3, 3, 4) and 4 (5, 6, 8)

// The columns of a page `width` wide, and the width of one.
std::size_t ColumnsOf(GridStyle style, double width);
double CardWidth(GridStyle style, double width);
// Where a shelf of `count` cards scrolled by `offset` goes when an arrow is pressed: the whole cards that fit, to a multiple of them.
double TurnShelf(double offset, bool forward, double card, std::size_t count, double width);
// How far a shelf scrolls.
double ShelfEnd(double card, std::size_t count, double width);

// The video a title goes on with: the one last played if it is not over, else the one after it; the first when none was played or all are over.
// After an add-on's episode comes no special, and none that is not out yet.
std::size_t NextVideo(const Title& title, const std::vector<Seen>& films);
// The same for each of the titles, in one passage over the films.
std::vector<std::size_t> NextVideos(const std::vector<Title>& titles, const std::vector<Seen>& films);

} // namespace Lumen
