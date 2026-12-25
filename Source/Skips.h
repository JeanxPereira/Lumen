#pragma once

// The parts of a film that may be skipped, its opening and what it repeats of the last episode: told by its chapters, or by its sound, for what
// two episodes of a season have in common near their beginnings is their opening.
#include "Media/Media.h"
#include "Media/SoundPrint.h"

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen {

struct Skip {
    double from = 0.0, to = 0.0;   // seconds of the film
    std::string words;             // "Skip Intro"
    bool operator==(const Skip&) const = default;
};

// By the chapters' names; one much longer than an opening is none, whatever it is called.
std::vector<Skip> SkipsOf(const std::vector<Chapter>& chapters, double duration);

// The opening of an episode among the others of its season in its folder, by their sound. It blocks, for some seconds the first time: what is read
// of a file is kept in `kept` (empty: nowhere). None for a film that is no episode, or without a sound in common.
std::optional<Skip> FindOpening(const std::filesystem::path& file, const std::filesystem::path& kept, std::stop_token stop);

// The second an episode's credits begin at, by the sound they have in common with another's of its season: as FindOpening. None where the
// credits' sound is another each time.
std::optional<double> FindCredits(const std::filesystem::path& file, const std::filesystem::path& kept, std::stop_token stop);
// The same of two endings read: the sound in common has to be near the end of both, for a scene's music comes again too.
std::optional<double> CreditsIn(const SoundPrint& own, const SoundPrint& other);

} // namespace Lumen
