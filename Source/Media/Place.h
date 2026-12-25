#pragma once

// Where a film is: a file, or an address an add-on gave.
#include "Photon/Network.h"

#include <filesystem>
#include <string>

namespace Lumen {

struct Place {
    std::filesystem::path file = {};
    Photon::FilmAddress address = {};   // it is kept and shown nowhere: it can hold a key, and expires
    std::string name = {};              // what a film from an address is called
    bool Remote() const { return !address.url.empty(); }
};

} // namespace Lumen
