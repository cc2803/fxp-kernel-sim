#include "fxp/arith.hpp"

#include <cmath>

namespace fxp {

namespace {

/// Rounds an already-scaled double to an integral double per `mode`.
///
/// For |x| < 2^52 the fractional part x - floor(x) is computed exactly in
/// double precision, so tie detection is exact. At or above 2^52 every double
/// is already an integer and is returned unchanged.
double round_scaled(double x, RoundingMode mode) noexcept {
    const double fl = std::floor(x);
    const double frac = x - fl;
    if (frac == 0.0) {
        return fl;
    }
    switch (mode) {
        case RoundingMode::Truncate:
            return fl;
        case RoundingMode::RoundTowardZero:
            return std::trunc(x);
        case RoundingMode::RoundHalfUp:
            return frac >= 0.5 ? fl + 1.0 : fl;
        case RoundingMode::RoundNearestEven:
            if (frac > 0.5) {
                return fl + 1.0;
            }
            if (frac < 0.5) {
                return fl;
            }
            return std::fmod(fl, 2.0) == 0.0 ? fl : fl + 1.0;
    }
    return fl;
}

}  // namespace

Quantized quantize(double value, QFormat fmt, RoundingMode rounding,
                   OverflowMode overflow) noexcept {
    if (std::isnan(value)) {
        return {0, true};
    }
    const double scaled = std::ldexp(value, fmt.fractional_bits());
    if (std::isinf(scaled)) {
        return {scaled > 0.0 ? fmt.max_raw() : fmt.min_raw(), true};
    }
    const double rounded = round_scaled(scaled, rounding);

    // 2^120 comfortably exceeds every 64-bit code while staying inside the
    // 128-bit intermediate, so values within it convert exactly.
    constexpr double kExactLimit = 0x1p120;
    if (std::fabs(rounded) < kExactLimit) {
        return detail::fit(static_cast<detail::int128_t>(rounded), fmt, overflow);
    }
    if (overflow == OverflowMode::Saturate) {
        return {rounded > 0.0 ? fmt.max_raw() : fmt.min_raw(), true};
    }
    // A double of magnitude >= 2^120 has a 53-bit mantissa scaled by at least
    // 2^68, so it is a multiple of 2^68 and its low 64 bits (more than any
    // word holds) are all zero: it wraps to exactly 0.
    return {0, true};
}

double to_double(raw_t raw, QFormat fmt) noexcept {
    return std::ldexp(static_cast<double>(raw), -fmt.fractional_bits());
}

}  // namespace fxp
