#pragma once

#include <cstddef>

namespace Lumen {

// Stage: the last film fills the window. Shelf: all of them in a grid. Light: one in a dark room its own colours light.
enum class StartLayout { Stage, Shelf, Light };

// The person's choice, kept in the preferences. Any thread.
StartLayout ChosenStartLayout();
void ChooseStartLayout(StartLayout layout);

// The shelf's cards: the narrowest, and what is between two.
inline constexpr double kShelfCard = 250.0, kShelfGap = 20.0;
// How many columns of a shelf `width` wide.
std::size_t ShelfColumns(double width);

} // namespace Lumen
