#include "Video/ToneMap.h"

#include <algorithm>
#include <cmath>

namespace Lumen {

namespace {

using Matrix = double[9];

// HDRProcessing's matrices and weights as it holds them.
constexpr Matrix k2020ToP3 = {1.34357822, -0.282179683, -0.0613985807, -0.0652974471, 1.0757879, -0.0104904603, 0.00282179005, -0.0195984896, 1.01677668};
constexpr Matrix k709ToP3 = {0.822461963, 0.177538037, 0.0, 0.0331941992, 0.966805816, 0.0, 0.0170826297, 0.0723974407, 0.910519958};
constexpr Matrix kP3To709 = {1.22494018, -0.224940181, 0.0, -0.0420569517, 1.04205692, 0.0, -0.0196375493, -0.0786360502, 1.09827363};
constexpr Matrix kIdentity = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
constexpr double kLuma2020[3] = {0.2627002, 0.677998066, 0.0593017153};
constexpr double kLumaP3[3] = {0.228974566, 0.691738546, 0.0792869106};
constexpr double kLuma709[3] = {0.212639004, 0.715168655, 0.0721923187};

// The curve's inner points, between the display's black (0) and its white (1).
constexpr double kAnchors[4] = {0.185959369, 0.752284944, 0.788660884, 1.0};

// The display HDRProcessing takes a standard one for: 100 nits, and its contrast.
constexpr double kPeakNits = 100.0, kContrast = 0.000666;

std::array<double, 3> Times(const Matrix& m, const std::array<double, 3>& v) {
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}

double Dot(const double (&w)[3], const std::array<double, 3>& v) { return w[0] * v[0] + w[1] * v[1] + w[2] * v[2]; }

double HlgLight(double code) { return code > 0.5 ? (std::exp((code - 0.55991073) / 0.17883277) + 0.28466892) / 12.0 : code * code / 3.0; }

} // namespace

double PqOf(double nits) {
    const double y = std::pow(std::max(nits, 0.0) / 10000.0, 0.1593017578125);
    return std::pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
}

double NitsOf(double pq) {
    const double e = std::pow(std::max(pq, 0.0), 1.0 / 78.84375);
    return 10000.0 * std::pow(std::max(e - 0.8359375, 0.0) / (18.8515625 - 18.6875 * e), 1.0 / 0.1593017578125);
}

ToneMap::ToneMap(const PictureLight& light)
    : transfer(static_cast<std::uint32_t>(light.transfer)), primaries(static_cast<std::uint32_t>(light.primaries)), low(static_cast<float>(PqOf(light.darkest))),
      high(static_cast<float>(PqOf(light.brightest))), black(static_cast<float>(PqOf(kPeakNits * kContrast))), white(static_cast<float>(PqOf(kPeakNits))),
      mix(static_cast<float>(std::clamp((PqOf(kPeakNits) - 0.4192846) * 0.3 / 0.10720101 + 0.1, 0.1, 0.4))),
      // BT.2100's gamma for a display, in its form for peaks outside 400 to 2000 nits.
      gamma(static_cast<float>(1.2 * std::pow(1.111, std::log2(kPeakNits / 1000.0)))), peak(static_cast<float>(kPeakNits)) {}

double ToneMap::Scale(double code) const {
    const double nits = NitsOf(code);
    if (nits <= 0.0) return 1.0;
    const double t = std::clamp((code - low) / (high - low), 0.0, 1.0), s = 1.0 - t;
    const double curve = 5.0 * t * s * s * s * s * kAnchors[0] + 10.0 * t * t * s * s * s * kAnchors[1] + 10.0 * t * t * t * s * s * kAnchors[2] +
                         5.0 * t * t * t * t * s * kAnchors[3] + t * t * t * t * t;
    return NitsOf(black + (white - black) * curve) / nits;
}

std::array<float, 3> ToneMap::Apply(const std::array<float, 3>& code) const {
    const PictureLight::Primaries from = static_cast<PictureLight::Primaries>(primaries);
    const Matrix& toP3 = from == PictureLight::Primaries::Bt2020 ? k2020ToP3 : from == PictureLight::Primaries::Bt709 ? k709ToP3 : kIdentity;
    std::array<double, 3> light{};
    double scale = 1.0;
    const auto clamped = [&](int i) { return std::clamp(static_cast<double>(code[static_cast<std::size_t>(i)]), 0.0, 1.0); };
    if (transfer == static_cast<std::uint32_t>(PictureLight::Transfer::Hlg)) {
        light = Times(toP3, {HlgLight(clamped(0)), HlgLight(clamped(1)), HlgLight(clamped(2))});
        const double luma = std::abs(Dot(from == PictureLight::Primaries::Bt2020 ? kLuma2020 : from == PictureLight::Primaries::Bt709 ? kLuma709 : kLumaP3, light));
        scale = luma > 0.0 ? std::pow(luma, gamma - 1.0) : 1.0;
    } else {
        light = Times(toP3, {NitsOf(clamped(0)) / 10000.0, NitsOf(clamped(1)) / 10000.0, NitsOf(clamped(2)) / 10000.0});
        const double luma = Dot(kLumaP3, light), largest = std::max({light[0], light[1], light[2]});
        const double weight = mix + (1.0 - mix) * std::clamp(luma, 0.0, 1.0) * std::clamp(luma, 0.0, 1.0);
        scale = Scale(PqOf(std::abs(largest + (luma - largest) * weight) * 10000.0)) * 10000.0 / peak;
    }
    std::array<double, 3> out = Times(kP3To709, light);
    std::array<float, 3> result{};
    for (std::size_t i = 0; i < 3; ++i) result[i] = static_cast<float>(std::pow(std::clamp(out[i] * scale, 0.0, 1.0), 1.0 / 2.2));
    return result;
}

} // namespace Lumen
