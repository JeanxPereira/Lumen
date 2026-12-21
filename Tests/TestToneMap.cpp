// The tone map against HDRProcessing's own functions, run on their inputs for a standard display of 100 nits.
#include "Video/ToneMap.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>

using namespace Lumen;

namespace {

constexpr int kCodes[] = {1, 20, 100, 200, 300, 400, 520, 600, 700, 768, 850, 923, 1000};   // of 1023, in PQ

struct Mastered {
    float brightest;
    double scale[std::size(kCodes)];
};

// hdr10_setScalingFactorTableS_C's table, a film's darkest at 0.005 nits.
constexpr Mastered kApple[] = {
    {1000.0f, {1647.59106, 8.99386692, 1.59591162, 1.28746092, 1.11059344, 0.841436207, 0.505895019, 0.329987049, 0.173850074, 0.101004422, 0.0484340861, 0.0250756312, 0.012385156}},
    {4000.0f, {1647.59106, 8.82251644, 1.17064428, 0.785308421, 0.63875258, 0.490208805, 0.312699527, 0.214622766, 0.124233112, 0.0815412551, 0.045866292, 0.0250756312, 0.012385156}},
    {10000.0f, {1647.59106, 8.74090767, 1.00263655, 0.60605365, 0.471707165, 0.359549373, 0.233938441, 0.163981691, 0.0978785977, 0.065991804, 0.0390471481, 0.0231504496, 0.0123258708}},
};

} // namespace

TEST_CASE("ToneMap: an HDR10 light's scale is HDRProcessing's, for three mastering displays") {
    for (const Mastered& film : kApple) {
        PictureLight light;
        light.transfer = PictureLight::Transfer::Pq;
        light.brightest = film.brightest;
        const ToneMap tone(light);
        for (std::size_t i = 0; i < std::size(kCodes); ++i) {
            CAPTURE(film.brightest);
            CAPTURE(kCodes[i]);
            CHECK(tone.Scale(kCodes[i] / 1023.0) == doctest::Approx(film.scale[i]).epsilon(0.001));
        }
    }
}

TEST_CASE("ToneMap: HDR10's mastering peak and everything over it are the display's white, and black stays black") {
    PictureLight light;
    light.transfer = PictureLight::Transfer::Pq;
    const ToneMap tone(light);
    for (const double nits : {1000.0, 4000.0, 10000.0}) {
        const float code = static_cast<float>(PqOf(nits));
        for (const float channel : tone.Apply({code, code, code})) CHECK(channel == doctest::Approx(1.0).epsilon(0.001));
    }
    for (const float channel : tone.Apply({0.0f, 0.0f, 0.0f})) CHECK(channel == 0.0f);
}

TEST_CASE("ToneMap: HLG's light takes the display's own gamma") {
    PictureLight light;
    light.transfer = PictureLight::Transfer::Hlg;
    const ToneMap tone(light);
    // hlg_getScalingFactor's answer for a light of 0.265, whose code is 0.75.
    const float code = static_cast<float>(0.17883277 * std::log(12.0 * 0.265 - 0.28466892) + 0.55991073);
    for (const float channel : tone.Apply({code, code, code})) CHECK(channel == doctest::Approx(std::pow(0.265 * 1.22712243, 1.0 / 2.2)).epsilon(0.001));
    for (const float channel : tone.Apply({1.0f, 1.0f, 1.0f})) CHECK(channel == doctest::Approx(1.0).epsilon(0.001));
}
