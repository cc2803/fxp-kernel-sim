// Rounding: exhaustive comparison of the integer rounder against an
// independent floating-point oracle, plus hand-checked tie cases and the
// statistical bias each mode is documented to have.

#include "fxp/arith.hpp"
#include "fxp/policies.hpp"

#include <gtest/gtest.h>

#include <cfenv>
#include <cmath>
#include <string>

namespace {

using fxp::RoundingMode;
using fxp::detail::int128_t;
using fxp::detail::round_shift_right;

/// Reference rounding of an exactly representable quotient using libm.
double oracle(double q, RoundingMode mode) {
    switch (mode) {
        case RoundingMode::Truncate:
            return std::floor(q);
        case RoundingMode::RoundTowardZero:
            return std::trunc(q);
        case RoundingMode::RoundHalfUp:
            return std::floor(q + 0.5);
        case RoundingMode::RoundNearestEven:
            return std::nearbyint(q);  // default FE_TONEAREST is ties-to-even
    }
    return 0.0;
}

std::string mode_name(RoundingMode mode) {
    return std::string(fxp::to_string(mode));
}

TEST(RoundShiftRight, MatchesOracleExhaustively) {
    ASSERT_EQ(std::fegetround(), FE_TONEAREST);
    for (const RoundingMode mode : fxp::kAllRoundingModes) {
        for (int s = 0; s <= 8; ++s) {
            for (long long v = -2048; v <= 2048; ++v) {
                const double q = std::ldexp(static_cast<double>(v), -s);
                const auto got = static_cast<long long>(round_shift_right(v, s, mode));
                ASSERT_EQ(static_cast<double>(got), oracle(q, mode))
                    << "mode=" << mode_name(mode) << " v=" << v << " s=" << s;
            }
        }
    }
}

TEST(RoundShiftRight, TieCasesPerMode) {
    // value = raw / 4: 2.5 (10/4), -2.5 (-10/4), 3.5 (14/4), -3.5 (-14/4)
    struct Case {
        long long v;
        long long trunc, rtz, rhu, rne;
    };
    const Case cases[] = {
        {10, 2, 2, 3, 2},
        {-10, -3, -2, -2, -2},
        {14, 3, 3, 4, 4},
        {-14, -4, -3, -3, -4},
        {9, 2, 2, 2, 2},       // 2.25
        {-9, -3, -2, -2, -2},  // -2.25
        {11, 2, 2, 3, 3},      // 2.75
        {-11, -3, -2, -3, -3}, // -2.75
    };
    for (const Case& c : cases) {
        EXPECT_EQ(static_cast<long long>(round_shift_right(c.v, 2, RoundingMode::Truncate)),
                  c.trunc)
            << c.v;
        EXPECT_EQ(
            static_cast<long long>(round_shift_right(c.v, 2, RoundingMode::RoundTowardZero)),
            c.rtz)
            << c.v;
        EXPECT_EQ(static_cast<long long>(round_shift_right(c.v, 2, RoundingMode::RoundHalfUp)),
                  c.rhu)
            << c.v;
        EXPECT_EQ(
            static_cast<long long>(round_shift_right(c.v, 2, RoundingMode::RoundNearestEven)),
            c.rne)
            << c.v;
    }
}

TEST(RoundShiftRight, VeryLargeShiftsCollapseToZeroOrMinusOne) {
    const int128_t big = fxp::detail::pow2(126);
    for (const RoundingMode mode : fxp::kAllRoundingModes) {
        // 2^126 / 2^127 is exactly +1/2: only half-up rounds the tie upward.
        EXPECT_EQ(static_cast<long long>(round_shift_right(big, 127, mode)),
                  mode == RoundingMode::RoundHalfUp ? 1 : 0);
        EXPECT_EQ(static_cast<long long>(round_shift_right(big, 128, mode)), 0);
        EXPECT_EQ(static_cast<long long>(round_shift_right(-big, 127, mode)),
                  mode == RoundingMode::Truncate ? -1 : 0);
        EXPECT_EQ(static_cast<long long>(round_shift_right(-big, 200, mode)),
                  mode == RoundingMode::Truncate ? -1 : 0);
        EXPECT_EQ(static_cast<long long>(round_shift_right(0, 150, mode)), 0);
    }
}

TEST(RoundShiftRight, WorksAtFullProductWidth) {
    // (2^62 + 2^61) / 2^62 = 1.5 -> tie.
    const int128_t v = fxp::detail::pow2(124) + fxp::detail::pow2(123);
    EXPECT_EQ(static_cast<long long>(round_shift_right(v, 124, RoundingMode::RoundNearestEven)), 2);
    EXPECT_EQ(static_cast<long long>(round_shift_right(v, 124, RoundingMode::Truncate)), 1);
    EXPECT_EQ(static_cast<long long>(round_shift_right(-v, 124, RoundingMode::RoundHalfUp)), -1);
    EXPECT_EQ(static_cast<long long>(round_shift_right(-v, 124, RoundingMode::RoundTowardZero)),
              -1);
}

/// Mean rounding error, in output LSBs, over every k-bit discarded pattern
/// across a symmetric span of inputs.
double mean_error_lsb(RoundingMode mode, int k) {
    double sum = 0.0;
    long long count = 0;
    for (long long v = -(1LL << 12); v < (1LL << 12); ++v) {
        const auto r = static_cast<double>(round_shift_right(v, k, mode));
        sum += r - std::ldexp(static_cast<double>(v), -k);
        ++count;
    }
    return sum / static_cast<double>(count);
}

TEST(RoundingBias, MatchesTheDocumentedBias) {
    const int k = 4;
    const double lsb_fraction = std::ldexp(1.0, -k);
    // Truncation: -1/2 * (1 - 2^-k) LSB.
    EXPECT_NEAR(mean_error_lsb(RoundingMode::Truncate, k), -0.5 * (1.0 - lsb_fraction), 1e-12);
    // Round half up: +2^-(k+1) LSB from always rounding ties upward.
    EXPECT_NEAR(mean_error_lsb(RoundingMode::RoundHalfUp, k), std::ldexp(1.0, -(k + 1)), 1e-12);
    // Convergent rounding and round-toward-zero are unbiased on a symmetric span.
    EXPECT_NEAR(mean_error_lsb(RoundingMode::RoundNearestEven, k), 0.0, 1e-12);
    EXPECT_NEAR(mean_error_lsb(RoundingMode::RoundTowardZero, k), 0.0, 1e-3);
}

TEST(Policies, NamesRoundTrip) {
    for (const RoundingMode mode : fxp::kAllRoundingModes) {
        EXPECT_EQ(fxp::parse_rounding_mode(fxp::to_string(mode)), mode);
    }
    for (const fxp::OverflowMode mode : fxp::kAllOverflowModes) {
        EXPECT_EQ(fxp::parse_overflow_mode(fxp::to_string(mode)), mode);
    }
}

TEST(Policies, AliasesAndCaseInsensitivity) {
    EXPECT_EQ(fxp::parse_rounding_mode("Convergent"), RoundingMode::RoundNearestEven);
    EXPECT_EQ(fxp::parse_rounding_mode("round_toward_zero"), RoundingMode::RoundTowardZero);
    EXPECT_EQ(fxp::parse_rounding_mode("FLOOR"), RoundingMode::Truncate);
    EXPECT_EQ(fxp::parse_rounding_mode("half-up"), RoundingMode::RoundHalfUp);
    EXPECT_EQ(fxp::parse_overflow_mode("Saturate"), fxp::OverflowMode::Saturate);
    EXPECT_EQ(fxp::parse_overflow_mode("modular"), fxp::OverflowMode::Wrap);
    EXPECT_FALSE(fxp::parse_rounding_mode("banker").has_value());
    EXPECT_FALSE(fxp::parse_overflow_mode("").has_value());
}

}  // namespace
