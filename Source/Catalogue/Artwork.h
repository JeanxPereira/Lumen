#pragma once

// What lies beside the films, as the media centres keep it: posters, backdrops, logos, and what is told of a title in an .nfo.
//
// Looked for by a film's own name (Film-poster.jpg, Film.nfo) and, in a folder that holds one title alone, by the plain names
// (poster.jpg, fanart.jpg, clearlogo.png, movie.nfo, tvshow.nfo); an episode's picture is Episode-thumb.jpg.
#include "Catalogue/Catalogue.h"

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen {

struct Nfo {
    std::string title, plot, certificate;
    int year = 0;
    std::vector<std::string> genres, directors, cast;
    bool operator==(const Nfo&) const = default;
};

// None for a text that is not such an XML (some hold only a link).
std::optional<Nfo> ReadNfo(std::string_view text);

// One that ReadNfo reads, its root the kind's ("movie").
std::string WriteNfo(const Nfo& nfo, const char* root);

// What a title and its episodes still lack, from a folder that keeps it for this title alone: the plain names, and S01E02.nfo and
// S01E02-thumb.jpg for an episode.
void FillFrom(Title& title, const std::filesystem::path& folder);
std::string EpisodeName(int season, int episode);

// The titles with what lies beside their files.
void Dress(std::vector<Title>& titles, std::stop_token stop);

} // namespace Lumen
