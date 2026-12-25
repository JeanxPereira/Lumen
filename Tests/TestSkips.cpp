// The parts that may be skipped: by the chapters' names, and by the sound two episodes have in common (made here, no film's).
#include "Media/SoundPrint.h"
#include "Skips.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

using namespace Lumen;

namespace {

constexpr double kTurn = 6.283185307179586;

// Notes that change every quarter of a second, by the seed's own chance.
std::vector<float> Music(unsigned seed, double seconds) {
    std::mt19937 chance(seed);
    std::vector<float> samples(static_cast<std::size_t>(seconds * kPrintRate));
    const std::size_t note = kPrintRate / 4;
    double tones[4] = {};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (i % note == 0)
            for (double& tone : tones) tone = 300.0 + static_cast<double>(chance() % 1700);
        for (const double tone : tones) samples[i] += static_cast<float>(0.1 * std::sin(kTurn * tone * static_cast<double>(i) / kPrintRate));
    }
    return samples;
}

// `opening` laid at a second of a film of its own sound, quieter, with noise as another encoding leaves.
std::vector<std::uint32_t> Episode(unsigned seed, double seconds, const std::vector<float>& opening, double at, float loud) {
    std::vector<float> film = Music(seed, seconds);
    std::mt19937 chance(seed + 100);
    for (std::size_t i = 0; i < opening.size(); ++i) film[static_cast<std::size_t>(at * kPrintRate) + i] = opening[i] * loud;
    for (float& sample : film) sample += static_cast<float>(static_cast<int>(chance() % 2001) - 1000) * 1e-5f;
    return PrintOf(film);
}

} // namespace

TEST_SUITE_BEGIN("skips");

TEST_CASE("skips: the chapters that are an opening or a recap, by their names, and none as long as a scene") {
    const std::vector<Chapter> chapters{{"Recap", 0.0}, {"Prologue", 60.0}, {"Opening 1", 200.0}, {"Part A", 290.0}, {"Intro", 700.0}, {"Part B", 1000.0}, {"OP", 1200.0}, {"End", 1290.0}};
    CHECK(SkipsOf(chapters, 1400.0) == std::vector<Skip>{{0.0, 60.0, "Skip Recap"}, {200.0, 290.0, "Skip Intro"}});
    CHECK(SkipsOf({{"Introduction", 0.0}, {"Opening Scene", 90.0}, {"Chapter 3", 180.0}}, 6000.0).empty());
    CHECK(SkipsOf({}, 100.0).empty());
}

TEST_CASE("skips: the opening two episodes have in common, at another place, loudness and noise in each") {
    const std::vector<float> opening = Music(1, 40.0);
    const auto one = Episode(2, 200.0, opening, 73.3, 0.7f), other = Episode(3, 180.0, opening, 12.1, 0.4f);
    const std::optional<Common> common = CommonSound(one, other, 15.0, 180.0);
    REQUIRE(common.has_value());
    CHECK(std::abs(common->from - 73.3) < 0.6);
    CHECK(std::abs(common->to - 113.3) < 0.6);
    const std::optional<Common> back = CommonSound(other, one, 15.0, 180.0);
    REQUIRE(back.has_value());
    CHECK(std::abs(back->from - 12.1) < 0.6);
    CHECK_FALSE(CommonSound(one, other, 60.0, 180.0).has_value());               // it is shorter
    CHECK_FALSE(CommonSound(one, Episode(4, 200.0, {}, 0.0, 1.0f), 15.0, 180.0).has_value());
    CHECK_FALSE(CommonSound(one, one, 15.0, 180.0).has_value());                 // the same film
    CHECK_FALSE(CommonSound(PrintOf(std::vector<float>(300000)), PrintOf(std::vector<float>(300000)), 15.0, 180.0).has_value());   // silence is not alike
    CHECK(PrintOf(std::vector<float>(100)).empty());
}

TEST_CASE("skips: the credits are the sound in common near the end of both, and not a scene's music") {
    const std::vector<float> music = Music(1, 40.0);
    const SoundPrint own{1000.0, Episode(2, 300.0, music, 250.0, 0.7f)}, late{500.0, Episode(3, 280.0, music, 220.0, 0.4f)}, early{500.0, Episode(4, 280.0, music, 190.0, 0.4f)};
    const std::optional<double> credits = CreditsIn(own, late);
    REQUIRE(credits.has_value());
    CHECK(std::abs(*credits - 1250.0) < 0.6);
    // Wherever they are in the other: what is alike by chance beside them does not move their edges.
    for (const double at : {205.0, 210.0, 215.0, 220.0, 225.5, 230.0})
        for (const unsigned seed : {3u, 8u, 9u, 10u}) {
            const std::optional<Common> common = CommonSound(own.moments, Episode(seed, 280.0, music, at, 0.4f), 20.0, 420.0);
            REQUIRE(common.has_value());
            CHECK(std::abs(common->from - 250.0) < 0.6);
            CHECK(std::abs(common->to - 290.0) < 0.6);
        }
    CHECK_FALSE(CreditsIn(own, early).has_value());
    CHECK_FALSE(CreditsIn(early, own).has_value());
    CHECK_FALSE(CreditsIn(own, {500.0, Episode(5, 280.0, {}, 0.0, 1.0f)}).has_value());
}

TEST_SUITE_END();
