#pragma once

// The subtitles the add-ons have for a film that plays, and one of them read.

#include "Media/Subtitles.h"
#include "Photon/Client.h"
#include "Photon/Film.h"

#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace Lumen::Photon {

// Blocks until every add-on answered. `found` is given what came with the stream, then each add-on's as it answers, one call at a time and from any
// thread; an address already given is left out.
void FindSubtitles(const std::vector<Addon>& addOns, const Film& film, const Stream& stream, std::stop_token stop, const std::function<void(std::vector<Subtitles>)>& found);

// Blocks. None when they cannot be had, or hold nothing to show.
std::optional<SubtitleCues> ReadSubtitles(const Subtitles& subtitles, std::stop_token stop);

} // namespace Lumen::Photon
