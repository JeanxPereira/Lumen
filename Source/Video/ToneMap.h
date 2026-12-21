#pragma once

// A high dynamic range film's colours brought to a standard display, as macOS's HDRProcessing brings them for one (its display kind
// "SDRTV"): the film's code to light, HDR10 through a tone curve in PQ or HLG through its own display's gamma, then BT.709 at gamma 2.2.
// Kernels/ToneMap.glsl does the same per pixel; this one serves the small pictures made in memory, and the tests.

#include <array>
#include <cstdint>

namespace Lumen {

// What a film says of its light.
struct PictureLight {
    enum class Transfer : std::uint32_t { Standard, Pq, Hlg };
    enum class Primaries : std::uint32_t { Bt2020, P3, Bt709 };
    Transfer transfer = Transfer::Standard;
    Primaries primaries = Primaries::Bt2020;
    // The mastering display's darkest and brightest, in nits; a film that does not say was made between these.
    float darkest = 0.005f, brightest = 1000.0f;

    bool High() const { return transfer != Transfer::Standard; }
    bool operator==(const PictureLight&) const = default;
};

// The conversion's numbers, laid out as the kernels take them.
struct ToneMap {
    std::uint32_t transfer = 0, primaries = 0;
    float low = 0.0f, high = 1.0f;    // the film's darkest and brightest, in PQ
    float black = 0.0f, white = 1.0f; // the display's, in PQ
    float mix = 0.0f;                 // how much the light's luminance weighs beside its largest channel in a dark colour
    float gamma = 1.0f;               // HLG's, for the display's peak
    float peak = 100.0f;              // the display's, in nits

    explicit ToneMap(const PictureLight& light);
    // Of a light in PQ, how many times it is multiplied (HDR10).
    double Scale(double code) const;
    // The film's R'G'B' (0 to 1) as the display's.
    std::array<float, 3> Apply(const std::array<float, 3>& code) const;
};

double PqOf(double nits);
double NitsOf(double pq);

} // namespace Lumen
