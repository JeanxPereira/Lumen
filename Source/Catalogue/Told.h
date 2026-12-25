#pragma once

// What an add-on tells of a film or a series (Photon::Meta) as a title of the catalogue: one of its own, or what the person's files lack.
#include "Catalogue/Catalogue.h"
#include "Photon/Client.h"

#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen {

// The title an add-on lists. Its videos have no path.
Title TitleOf(const Photon::Meta& meta);

// The title a catalogue listed with all that is told of it: the words and pictures it was listed with stay, for what tells the rest may do so in
// another language; a story cut short gives way to the whole one.
Title Whole(const Title& listed, const Photon::Meta& meta);

// Which of a search's results a title of the person's is: the one of its name, from its year or the one beside it; else one of the first two
// that is from the very year, for a film is found by its name in another language too. Without a year only the same name will do. None else.
std::optional<std::size_t> Match(const Title& title, const std::vector<Photon::Meta>& results);

// What the title does not have, from what is told of it; its name and its files stay.
void Fill(Title& title, const Photon::Meta& meta);
bool Lacks(const Title& title);

// The titles that lack something, each looked up by its name (or by its IMDb id) at the add-on, some at a time. `publish` is given the titles
// from time to time, so that they show as they come. It ends early when the add-on does not answer.
void Complete(std::vector<Title>& titles, const Photon::Addon& from, std::stop_token stop, const std::function<void(const std::vector<Title>&)>& publish);

} // namespace Lumen
