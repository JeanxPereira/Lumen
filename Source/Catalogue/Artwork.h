#pragma once

// What lies beside the films, as the media centres keep it: posters, backdrops, logos, and what is told of a title in an .nfo.
//
// Looked for by a film's own name (Film-poster.jpg, Film.nfo) and, in a folder that holds one title alone, by the plain names
// (poster.jpg, fanart.jpg, clearlogo.png, movie.nfo, tvshow.nfo); an episode's picture is Episode-thumb.jpg.
#include "Catalogue/Catalogue.h"

#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen {

struct Nfo {
    std::string title, plot, certificate, imdb;
    int year = 0;
    std::vector<std::string> genres, directors, cast;
    bool operator==(const Nfo&) const = default;
};

// None for a text that is not such an XML (some hold only a link).
std::optional<Nfo> ReadNfo(std::string_view text);

// The titles with what lies beside their files.
void Dress(std::vector<Title>& titles, std::stop_token stop);

} // namespace Lumen
