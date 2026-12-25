#pragma once

// The episode that comes after a film: of a show in the person's folders, or of a series an add-on lists; and when it is offered.
#include "Media/Media.h"
#include "Media/Place.h"
#include "Photon/Client.h"
#include "Photon/FindStreams.h"

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen {

struct Following {
    std::filesystem::path file = {};            // or
    std::optional<Photon::Wanted> wanted = {};  // an add-on's
    std::string episode, title;                 // "S1, E2" and its name, empty when it is not known
    std::string backdrop = {}, logo = {};       // the show's pictures, the same way
    std::string still = {};                     // its picture's file or address; empty: the film's own picture, when it is a file
};

// Blocks. None after a film that is no episode, the last one, or one whose next is not out yet; no special follows a season.
std::optional<Following> FindFollowing(const Place& place, const std::vector<Photon::Addon>& addOns, std::stop_token stop);
std::optional<Following> FollowingFile(const std::filesystem::path& file, std::stop_token stop);

// The other episodes of its season beside a file: the one after it, the one before, and so on away from it. Blocks.
std::vector<std::filesystem::path> SeasonBeside(const std::filesystem::path& file, std::stop_token stop);

// Where a chapter in the film's second half says its credits begin.
std::optional<double> CreditsOf(const std::vector<Chapter>& chapters, double duration);
// The second from which the next one is offered: where a chapter in the film's second half says its credits begin, else shortly before the end.
// `before`: how long, unless the film is short. None for a film whose length is not known.
std::optional<double> OfferedFrom(const std::vector<Chapter>& chapters, double duration, double before = 30.0);
// A server that has not the film sends a short one that says so: the next would be another, and so on through the show.
bool StandsIn(const Place& place, double duration);

// What went on by itself since the person last did something: episodes begun, and the second of a steady clock it was.
struct Unattended {
    int episodes = 0;
    double since = 0.0;
};
// Whether one more may begin by itself: as the TV app has it, two hours on it stops once more than three have.
bool GoesOn(const Unattended& run, double now);

// Whether the next episode begins by itself (preferences, domain "Lumen", key "PlaysNextEpisode"). Any thread.
bool PlaysOn();
void SetPlaysOn(bool on);

} // namespace Lumen
