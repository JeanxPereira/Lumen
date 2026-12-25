#pragma once

// Where a film an add-on lists is to be had: the add-ons asked for its streams, and those this player plays put in the order to try them in.

#include "Photon/Client.h"
#include "Photon/Film.h"

#include <chrono>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen::Photon {

struct Wanted {
    Film film;                           // its file and group: those it is to go on with, when they are still there
    std::vector<Stream> streams = {};    // those that came with what is told of it, or the one that was chosen: no add-on is asked then
    bool fromStart = false;              // not from where it was left
};

// The episode a series goes on with after `last`, with what is told of it; none when there is none, or it is not out by `now` (NowText).
std::optional<Film> FilmAfter(const Film& last, const Meta& meta, std::string_view now);

// Whether any of the add-ons may have streams of a title.
bool Offers(const std::vector<Addon>& addOns, const std::string& type, const std::string& id);

struct FoundStreams {
    std::vector<Stream> streams;   // the file it goes on with, then those of its group, then the first add-on's that has any and the others'
    std::string why;               // for the person, when there are none
};
// Blocks. The add-ons' order is the person's: an earlier one is waited for, and one that may have what it goes on with, but no longer than
// `grace` once another has the film.
FoundStreams FindStreams(const std::vector<Addon>& addOns, const Wanted& wanted, std::stop_token stop, std::chrono::milliseconds grace = std::chrono::seconds(3));

// The streams that came with what is told of the title, asked again when they are not in `wanted`; none when the add-ons are to be asked for them.
std::vector<Stream> StreamsWithin(const std::vector<Addon>& addOns, const Wanted& wanted, std::stop_token stop);
// Why no stream among the answers is one this player plays, for the person; `nobody`: there was no add-on to ask.
std::string WhyNone(const std::vector<std::optional<StreamsAnswer>>& answers, bool nobody);

// Which file a stream is, by what its add-on says of it, to know it again when its address is another; empty when it does not say.
std::string FileOf(const Stream& stream);

// Why a film did not open or was lost, for the person.
std::string InWords(const Failure& failure);

} // namespace Lumen::Photon
