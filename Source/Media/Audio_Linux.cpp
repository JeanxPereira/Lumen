#include "Media/Audio.h"

namespace Player {

// Not written: a film plays silent on Linux, by the steady clock.
std::unique_ptr<Audio> Audio::Create(Pull, std::string* error) {
    if (error != nullptr) *error = "Audio: the output is not written for Linux";
    return nullptr;
}

} // namespace Player
