#pragma once

// The sound's way out: the system's default output, fed stereo floats at Audio::kRate by a callback on a thread of its own.

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace Player {

class Audio {
public:
    static constexpr int kRate = 48000;
    static constexpr int kChannels = 2;

    // Fills `frames` frames (two floats each) and answers how many it had; the rest is made silence.
    using Pull = std::function<std::size_t(float* out, std::size_t frames)>;

    // Null and *error when the system has no output, or this platform's is not written.
    static std::unique_ptr<Audio> Create(Pull pull, std::string* error);
    virtual ~Audio() = default;

    // While paused the callback is not asked and the output plays silence.
    virtual void SetPaused(bool paused) = 0;
    // The seconds of the callback's frames that have been heard, by the device's play head.
    virtual double Heard() const = 0;
};

} // namespace Player
