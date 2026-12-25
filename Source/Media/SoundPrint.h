#pragma once

// What a sound is like, small enough to find the same one in another file: for each moment the signs of how the energies of neighbouring bands
// change, 32 of them (Haitsma and Kalker, "A Highly Robust Audio Fingerprinting System", 2002). Another encoding or loudness flips few of them.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

namespace Lumen {

inline constexpr int kPrintRate = 5512;                          // samples a second, one channel
inline constexpr std::size_t kPrintWindow = 2048, kPrintStep = 512;
inline constexpr double kPrintSeconds = static_cast<double>(kPrintStep) / kPrintRate;   // from one moment to the next

// One for each step; 0 where it is silent.
std::vector<std::uint32_t> PrintOf(std::span<const float> samples);

// A part of a file's sound, from this second of the film on.
struct SoundPrint {
    double from = 0.0;
    std::vector<std::uint32_t> moments;
    double End() const { return from + static_cast<double>(moments.size()) * kPrintSeconds; }
};
enum class FilmPart { Beginning, Ending };
// The first or the last `seconds` of it, and no more than that half, on the calling thread; empty when it has none or cannot be read.
SoundPrint ReadPrint(const std::filesystem::path& file, FilmPart part, double seconds, std::stop_token stop);

// The longest sound two have in common, of `least` to `most` seconds: where it begins and ends in the first, and begins in the other, in seconds.
struct Common {
    double from = 0.0, to = 0.0, other = 0.0;
};
std::optional<Common> CommonSound(std::span<const std::uint32_t> one, std::span<const std::uint32_t> other, double least, double most);

} // namespace Lumen
