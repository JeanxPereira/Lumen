#pragma once

// What an add-on says of a stream, in words made for its own lists (pictographs, flags, letters of other alphabets, a line for each thing), as a
// person chooses by: how sharp it is, how large its file is and what is left to say.

#include "Photon/Protocol.h"

#include <cstdint>
#include <string>

namespace Lumen::Photon {

struct Version {
    std::string quality;   // "4K", "1080p"
    std::string range;     // "HDR", "HDR · DV", "Dolby Vision" when it has no other
    std::string size;      // "70.1 GB"
    std::string title;     // its release's name, as a rule; never empty
    std::string about;     // the rest of its description
    std::string name;      // the stream's, when it says more than the title and the quality
    bool operator==(const Version&) const = default;
};
// Each part empty when it is not said, or left out when another says it.
Version VersionOf(const Stream& stream);

std::string SizeText(std::uint64_t bytes);

} // namespace Lumen::Photon
