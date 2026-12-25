#pragma once

#include <Glassier/Components/ProgressIndicator.h>

#include <algorithm>
#include <array>
#include <chrono>

namespace Lumen {

// The clock the player's motions run on, in seconds.
inline double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

inline constexpr std::array<double, 4> LinearPoints{0.0, 0.0, 1.0, 1.0};
// kCAMediaTimingFunctionDefault.
inline constexpr std::array<double, 4> DefaultPoints{0.25, 0.1, 0.25, 1.0};

// A value on its way to another for a time, on a curve's points; a new target is taken from where it is.
class Ramp {
public:
    Ramp(double value, double duration, const std::array<double, 4>& points) : from_(value), to_(value), duration_(duration), points_(points) {}
    void To(double to, double now) {
        if (to_ == to) return;
        from_ = Value(now), to_ = to, at_ = now;
    }
    void Jump(double value) { from_ = to_ = value, at_ = -1e9; }
    double Value(double now) const {
        return from_ + (to_ - from_) * std::clamp(Glassier::Components::TimingFunctionAt(points_, now - at_, duration_), 0.0, 1.0);
    }
    bool Moving(double now) const { return now - at_ < duration_; }

private:
    double from_, to_, at_ = -1e9, duration_;
    std::array<double, 4> points_;
};

} // namespace Lumen
