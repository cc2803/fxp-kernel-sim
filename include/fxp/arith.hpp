#pragma once

// Bit-accurate fixed-point arithmetic on raw integers.
//
// Every operation follows the same pipeline a hardware datapath does:
//
//   1. Align  - bring both operands to a common binary point by shifting the
//               coarser one left (exact, only appends zero LSBs).
//   2. Compute exactly in a 128-bit intermediate (no information lost).
//   3. Round  - discard fractional bits the destination cannot hold, using an
//               explicit RoundingMode.
//   4. Fit    - if the integer part does not fit the destination word, apply
//               the OverflowMode (wrap or saturate) and report it.
//
// Keeping these stages separate and explicit is what makes the result
// bit-identical to an RTL implementation using the same choices, and lets a
// testbench reproduce it exactly.
//
// Magnitude invariant: every 128-bit intermediate handled here satisfies
// |v| <= 2^126. Raw words are below 2^63 in magnitude, a product of two of
// them is at most 2^126, and alignment shifts are at most 62 bits (the
// fractional-bit limit), so an aligned sum stays below 2^125 + 2^63.

#include "fxp/detail/int128.hpp"
#include "fxp/policies.hpp"
#include "fxp/qformat.hpp"

#include <cstdint>
#include <stdexcept>

namespace fxp {

using raw_t = std::int64_t;

/// Result of an operation that may round and/or overflow.
struct Quantized {
    raw_t raw = 0;          ///< Destination word, always inside the destination range.
    bool overflow = false;  ///< True when the exact value did not fit and was wrapped/saturated.

    friend constexpr bool operator==(const Quantized&, const Quantized&) noexcept = default;
};

namespace detail {

/// Divides v by 2^s (s >= 0) and rounds the quotient to an integer.
///
/// Uses C++20 semantics: `>>` on a negative signed value is an arithmetic
/// shift, i.e. floor division by 2^s. The remainder v - floor(v/2^s) * 2^s
/// lies in [0, 2^s) and is the "discarded bits" field a hardware rounder sees.
[[nodiscard]] constexpr int128_t round_shift_right(int128_t v, int s, RoundingMode mode) noexcept {
    if (s <= 0) {
        return v;
    }
    if (s >= 127) {
        // |v| <= 2^126 <= 2^(s-1): the exact quotient lies in [-1/2, 1/2].
        // Flooring a negative value gives -1, and the single tie +1/2 rounds
        // up under half-up; everything else rounds to zero.
        if (mode == RoundingMode::Truncate && v < 0) {
            return -1;
        }
        if (mode == RoundingMode::RoundHalfUp && s == 127 && v == pow2(126)) {
            return 1;
        }
        return 0;
    }
    const int128_t floor_q = v >> s;
    const int128_t remainder = v - (floor_q << s);
    if (remainder == 0) {
        return floor_q;  // Exact: every rounding mode agrees.
    }
    const int128_t half = pow2(s - 1);
    switch (mode) {
        case RoundingMode::Truncate:
            return floor_q;
        case RoundingMode::RoundTowardZero:
            // floor() already moved positives toward zero; negatives with a
            // non-zero remainder were pushed away from zero, so step back.
            return v < 0 ? floor_q + 1 : floor_q;
        case RoundingMode::RoundHalfUp:
            // Equivalent to floor((v + 2^(s-1)) / 2^s) without the overflow-prone add.
            return remainder >= half ? floor_q + 1 : floor_q;
        case RoundingMode::RoundNearestEven:
            if (remainder > half) {
                return floor_q + 1;
            }
            if (remainder < half) {
                return floor_q;
            }
            // Exact tie: choose the even neighbour. Two's complement makes the
            // LSB test valid for negative quotients too.
            return (floor_q & 1) != 0 ? floor_q + 1 : floor_q;
    }
    return floor_q;
}

/// Keeps the low W bits of `bits` and reinterprets them in `fmt` (sign
/// extension for signed formats). This is exactly what discarding the carry
/// out of a W-bit register does.
[[nodiscard]] constexpr raw_t wrap_to_format(uint128_t bits, QFormat fmt) noexcept {
    const int width = fmt.word_length();
    const uint128_t mask = (static_cast<uint128_t>(1) << width) - 1U;
    auto value = static_cast<int128_t>(bits & mask);
    if (fmt.is_signed() && value >= pow2(width - 1)) {
        value -= pow2(width);
    }
    return static_cast<raw_t>(value);
}

/// Places an exact integer `v` (already at the destination's binary point)
/// into the destination word, applying the overflow policy.
[[nodiscard]] constexpr Quantized fit(int128_t v, QFormat fmt, OverflowMode overflow) noexcept {
    const int128_t lo = fmt.min_raw();
    const int128_t hi = fmt.max_raw();
    if (v >= lo && v <= hi) {
        return {static_cast<raw_t>(v), false};
    }
    if (overflow == OverflowMode::Saturate) {
        return {v > hi ? fmt.max_raw() : fmt.min_raw(), true};
    }
    return {wrap_to_format(static_cast<uint128_t>(v), fmt), true};
}

/// Moves an exact value with `from_frac` fractional bits into `to`.
///
/// Fewer destination fractional bits: round, then fit. More destination
/// fractional bits: the left shift is exact, but may push the value out of
/// range, so the range check happens before the shift (on the unshifted value)
/// to avoid overflowing the 128-bit intermediate.
[[nodiscard]] constexpr Quantized requantize_wide(int128_t v, int from_frac, QFormat to,
                                                  RoundingMode rounding,
                                                  OverflowMode overflow) noexcept {
    const int shift = from_frac - to.fractional_bits();
    if (shift >= 0) {
        return fit(round_shift_right(v, shift, rounding), to, overflow);
    }
    const int k = -shift;
    const int128_t hi = static_cast<int128_t>(to.max_raw()) >> k;
    const int128_t lo = -((-static_cast<int128_t>(to.min_raw())) >> k);
    if (v >= lo && v <= hi) {
        return {static_cast<raw_t>(v << k), false};
    }
    if (overflow == OverflowMode::Saturate) {
        return {v > 0 ? to.max_raw() : to.min_raw(), true};
    }
    return {wrap_to_format(static_cast<uint128_t>(v) << k, to), true};
}

/// Aligns two exact values to a common binary point (the finer one) and adds.
/// Returns the sum and its fractional-bit count. `negate_b` turns it into a
/// subtraction. Valid while both inputs come from 64-bit words.
struct AlignedSum {
    int128_t value;
    int frac;
};

[[nodiscard]] constexpr AlignedSum aligned_add(raw_t a, QFormat fa, raw_t b, QFormat fb,
                                               bool negate_b) noexcept {
    const int fa_bits = fa.fractional_bits();
    const int fb_bits = fb.fractional_bits();
    const int frac = fa_bits > fb_bits ? fa_bits : fb_bits;
    const int128_t va = static_cast<int128_t>(a) << (frac - fa_bits);
    int128_t vb = static_cast<int128_t>(b) << (frac - fb_bits);
    if (negate_b) {
        vb = -vb;
    }
    return {va + vb, frac};
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Format conversion
// ---------------------------------------------------------------------------

/// Moves `raw` from format `from` to format `to`, rounding away dropped
/// fractional bits and handling integer overflow per policy.
[[nodiscard]] constexpr Quantized requantize(raw_t raw, QFormat from, QFormat to,
                                             RoundingMode rounding, OverflowMode overflow) noexcept {
    return detail::requantize_wide(raw, from.fractional_bits(), to, rounding, overflow);
}

/// Quantizes a real number into `fmt`.
///
/// The value is scaled by 2^F with std::ldexp (exact: only the exponent
/// changes), rounded to an integer with `rounding`, then fitted to the word
/// with `overflow`. NaN maps to 0 and +/-inf to the extreme codes; both count
/// as overflow regardless of the overflow mode, because a non-finite value
/// has no modular image.
[[nodiscard]] Quantized quantize(double value, QFormat fmt, RoundingMode rounding,
                                 OverflowMode overflow) noexcept;

/// Real value of a raw word: raw * 2^-F. Exact whenever |raw| < 2^53.
[[nodiscard]] double to_double(raw_t raw, QFormat fmt) noexcept;

// ---------------------------------------------------------------------------
// Arithmetic. Each takes the destination format and policies explicitly; to
// get the exact (never rounding, never overflowing) result, pass the
// corresponding *_result_format() as the destination.
// ---------------------------------------------------------------------------

[[nodiscard]] constexpr Quantized add(raw_t a, QFormat fa, raw_t b, QFormat fb, QFormat out,
                                      RoundingMode rounding, OverflowMode overflow) noexcept {
    const auto sum = detail::aligned_add(a, fa, b, fb, false);
    return detail::requantize_wide(sum.value, sum.frac, out, rounding, overflow);
}

[[nodiscard]] constexpr Quantized sub(raw_t a, QFormat fa, raw_t b, QFormat fb, QFormat out,
                                      RoundingMode rounding, OverflowMode overflow) noexcept {
    const auto diff = detail::aligned_add(a, fa, b, fb, true);
    return detail::requantize_wide(diff.value, diff.frac, out, rounding, overflow);
}

/// The raw product a * b is exact with Fa + Fb fractional bits; no alignment
/// is needed for multiplication. Narrowing it to `out` is the rounding step.
[[nodiscard]] constexpr Quantized mul(raw_t a, QFormat fa, raw_t b, QFormat fb, QFormat out,
                                      RoundingMode rounding, OverflowMode overflow) noexcept {
    const detail::int128_t product = static_cast<detail::int128_t>(a) * b;
    return detail::requantize_wide(product, fa.fractional_bits() + fb.fractional_bits(), out,
                                   rounding, overflow);
}

/// -a in the same format. The one unrepresentable case is negating the most
/// negative code (-2^(W-1) has no positive counterpart), which overflows:
/// wrap returns it unchanged, saturate returns max_raw(). For an unsigned
/// format every non-zero value overflows.
[[nodiscard]] constexpr Quantized negate(raw_t a, QFormat fmt, OverflowMode overflow) noexcept {
    return detail::fit(-static_cast<detail::int128_t>(a), fmt, overflow);
}

/// a * 2^k in the same format (an arithmetic shift with explicit policies).
/// k > 0 may overflow; k < 0 drops LSBs and therefore rounds.
[[nodiscard]] constexpr Quantized scale_pow2(raw_t a, QFormat fmt, int k, RoundingMode rounding,
                                             OverflowMode overflow) {
    if (k < -120 || k > 120) {
        throw std::domain_error("scale_pow2: shift amount must be within [-120, 120]");
    }
    return detail::requantize_wide(a, fmt.fractional_bits() - k, fmt, rounding, overflow);
}

/// Clamps a value of `fmt` to [lo, hi] (raw codes of the same format).
[[nodiscard]] constexpr raw_t clamp_raw(raw_t a, raw_t lo, raw_t hi) noexcept {
    if (a < lo) {
        return lo;
    }
    if (a > hi) {
        return hi;
    }
    return a;
}

}  // namespace fxp
