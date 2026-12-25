#pragma once

// Where a film is: a file, or an address an add-on gave.
#include "Photon/Film.h"
#include "Photon/Network.h"
#include "Photon/Protocol.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Lumen {

struct Place {
    std::filesystem::path file = {};
    Photon::FilmAddress address = {};   // it is kept and shown nowhere: it can hold a key, and expires
    std::string name = {};              // what a film from an address is called
    std::optional<Photon::Film> film = {};   // what the library keeps of one from an address; none: nothing
    Photon::Stream stream = {};              // the add-on's own, whose words its subtitles are found by; kept nowhere either
    bool fromStart = false;             // not from where it was left
    bool Remote() const { return !address.url.empty(); }
};

} // namespace Lumen
