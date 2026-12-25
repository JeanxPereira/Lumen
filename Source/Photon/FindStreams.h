#pragma once

// Where a film an add-on lists is to be had: the add-ons asked for its streams, and those this player plays put in the order to try them in.

#include "Photon/Client.h"

#include <chrono>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen::Photon {

struct Wanted {
    std::string type, video;        // "movie" or "series", and the video's id
    std::string name;               // what it is called while it plays
    std::vector<Stream> streams;    // those that came with what is told of it: no add-on is asked then
};

// Whether any of the add-ons may have streams of a title.
bool Offers(const std::vector<Addon>& addOns, const std::string& type, const std::string& id);

struct FoundStreams {
    std::vector<Stream> streams;   // the first add-on's that has any, then the others'
    std::string why;               // for the person, when there are none
};
// Blocks. The add-ons' order is the person's: an earlier one is waited for, but no longer than `grace` once another has the film.
FoundStreams FindStreams(const std::vector<Addon>& addOns, const Wanted& wanted, std::stop_token stop, std::chrono::milliseconds grace = std::chrono::seconds(3));

// Why a film did not open or was lost, for the person.
std::string InWords(const Failure& failure);

} // namespace Lumen::Photon
