// Overflow handling, quantization from real values, and the arithmetic
// operators, including exhaustive "full precision is exact" checks.

#include "fxp/arith.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {

using fxp::OverflowMode;
using fxp::QFormat;
using fxp::Quantized;
using fxp::RoundingMode;
using fxp::sq;
using fxp::uq;

constexpr auto kRne = RoundingMode::RoundNearestEven;
constexpr auto kTrunc = RoundingMode::Truncate;
constexpr auto kSat = OverflowMode::Saturate;
constexpr auto kWrap = OverflowMode::Wrap;

// ---------------------------------------------------------------------------
// Overflow: wrap vs. saturate
// ---------------------------------------------------------------------------

TEST(Overflow, SaturateClampsToRange) {
    const QFormat f = QFormat::signed_word(8, 0);  // [-128, 127]
    EXPECT_EQ(fxp::detail::fit(200, f, kSat), (Quantized{127, true}));
    EXPECT_EQ(fxp::detail::fit(-129, f, kSat), (Quantized{-128, true}));
    EXPECT_EQ(fxp::detail::fit(127, f, kSat), (Quantized{127, false}));
    EXPECT_EQ(fxp::detail::fit(-128, f, kSat), (Quantized{-128, false}));
}

TEST(Overflow, WrapIsTwosComplementModular) {
    const QFormat f = QFormat::signed_word(8, 0);
    EXPECT_EQ(fxp::detail::fit(128, f, kWrap), (Quantized{-128, true}));
    EXPECT_EQ(fxp::detail::fit(200, f, kWrap), (Quantized{200 - 256, true}));
    EXPECT_EQ(fxp::detail::fit(-129, f, kWrap), (Quantized{127, true}));
    EXPECT_EQ(fxp::detail::fit(1000, f, kWrap), (Quantized{1000 - 4 * 256, true}));
    const QFormat u = QFormat::unsigned_word(8, 0);
    EXPECT_EQ(fxp::detail::fit(256, u, kWrap), (Quantized{0, true}));
    EXPECT_EQ(fxp::detail::fit(-1, u, kWrap), (Quantized{255, true}));
    EXPECT_EQ(fxp::detail::fit(-1, u, kSat), (Quantized{0, true}));
}

TEST(Overflow, WrapAgreesWithModularArithmeticExhaustively) {
    for (int width = 1; width <= 10; ++width) {
        const QFormat s = QFormat::signed_word(width, 0);
        const long long modulus = 1LL << width;
        for (long long v = -3 * modulus; v <= 3 * modulus; ++v) {
            const auto got = fxp::detail::fit(v, s, kWrap);
            long long expected = ((v % modulus) + modulus) % modulus;
            if (expected >= modulus / 2) {
                expected -= modulus;
            }
            ASSERT_EQ(got.raw, expected) << "width=" << width << " v=" << v;
            ASSERT_EQ(got.overflow, !s.contains_raw(v));
        }
    }
}

TEST(Overflow, SixtyFourBitWordWraps) {
    const QFormat f = QFormat::signed_word(64, 0);
    const auto above = static_cast<fxp::detail::int128_t>(std::numeric_limits<std::int64_t>::max()) + 1;
    EXPECT_EQ(fxp::detail::fit(above, f, kWrap).raw, std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(fxp::detail::fit(above, f, kSat).raw, std::numeric_limits<std::int64_t>::max());
}

// ---------------------------------------------------------------------------
// Quantization of real values
// ---------------------------------------------------------------------------

TEST(Quantize, ExactValuesAreExact) {
    const QFormat q15 = sq(0, 15);
    EXPECT_EQ(fxp::quantize(0.5, q15, kRne, kSat), (Quantized{16384, false}));
    EXPECT_EQ(fxp::quantize(-1.0, q15, kRne, kSat), (Quantized{-32768, false}));
    EXPECT_EQ(fxp::quantize(0.0, q15, kRne, kSat), (Quantized{0, false}));
    EXPECT_DOUBLE_EQ(fxp::to_double(16384, q15), 0.5);
}

TEST(Quantize, RoundingModesOnTies) {
    const QFormat f = sq(7, 0);  // integer grid
    EXPECT_EQ(fxp::quantize(2.5, f, RoundingMode::RoundNearestEven, kSat).raw, 2);
    EXPECT_EQ(fxp::quantize(3.5, f, RoundingMode::RoundNearestEven, kSat).raw, 4);
    EXPECT_EQ(fxp::quantize(-2.5, f, RoundingMode::RoundNearestEven, kSat).raw, -2);
    EXPECT_EQ(fxp::quantize(2.5, f, RoundingMode::RoundHalfUp, kSat).raw, 3);
    EXPECT_EQ(fxp::quantize(-2.5, f, RoundingMode::RoundHalfUp, kSat).raw, -2);
    EXPECT_EQ(fxp::quantize(-2.7, f, RoundingMode::RoundTowardZero, kSat).raw, -2);
    EXPECT_EQ(fxp::quantize(-2.2, f, RoundingMode::Truncate, kSat).raw, -3);
    EXPECT_EQ(fxp::quantize(2.7, f, RoundingMode::Truncate, kSat).raw, 2);
}

TEST(Quantize, MatchesIntegerRounderForEveryMode) {
    // Quantizing v / 2^s into an integer grid must agree with shifting v by s.
    const QFormat f = sq(20, 0);
    for (const RoundingMode mode : fxp::kAllRoundingModes) {
        for (long long v = -600; v <= 600; ++v) {
            const double x = std::ldexp(static_cast<double>(v), -3);
            ASSERT_EQ(fxp::quantize(x, f, mode, kSat).raw,
                      static_cast<long long>(fxp::detail::round_shift_right(v, 3, mode)))
                << "v=" << v;
        }
    }
}

TEST(Quantize, OverflowFollowsPolicy) {
    const QFormat q15 = sq(0, 15);
    EXPECT_EQ(fxp::quantize(1.0, q15, kRne, kSat), (Quantized{32767, true}));
    EXPECT_EQ(fxp::quantize(1.0, q15, kRne, kWrap), (Quantized{-32768, true}));
    EXPECT_EQ(fxp::quantize(-1.5, q15, kRne, kSat), (Quantized{-32768, true}));
    EXPECT_EQ(fxp::quantize(-1.5, q15, kRne, kWrap), (Quantized{16384, true}));
    // Rounding can be what overflows: 1 - 2^-17 rounds up to 1.0.
    EXPECT_EQ(fxp::quantize(1.0 - std::ldexp(1.0, -17), q15, kRne, kSat), (Quantized{32767, true}));
}

TEST(Quantize, NonFiniteAndHugeInputs) {
    const QFormat f = sq(3, 12);
    constexpr double kInf = std::numeric_limits<double>::infinity();
    EXPECT_EQ(fxp::quantize(std::nan(""), f, kRne, kWrap), (Quantized{0, true}));
    EXPECT_EQ(fxp::quantize(kInf, f, kRne, kWrap), (Quantized{f.max_raw(), true}));
    EXPECT_EQ(fxp::quantize(-kInf, f, kRne, kSat), (Quantized{f.min_raw(), true}));
    EXPECT_EQ(fxp::quantize(1e300, f, kRne, kSat), (Quantized{f.max_raw(), true}));
    // Beyond the exact 128-bit path: a multiple of 2^16, so it wraps to zero.
    EXPECT_EQ(fxp::quantize(std::ldexp(1.0, 200), f, kRne, kWrap), (Quantized{0, true}));
    EXPECT_EQ(fxp::quantize(-std::ldexp(3.0, 100), f, kRne, kWrap), (Quantized{0, true}));
    // Inside the exact path: (5 * 2^3 + 3) * 2^-12 scaled by 2^12 is 43, plus 2^20
    // which the 16-bit word discards.
    const double x = std::ldexp(43.0, -12) + 256.0;
    EXPECT_EQ(fxp::quantize(x, f, kRne, kWrap), (Quantized{43, true}));
    EXPECT_EQ(fxp::quantize(-x, f, kRne, kWrap), (Quantized{-43, true}));
}

TEST(Quantize, ErrorIsBoundedByHalfAnLsbForNearestModes) {
    const QFormat f = sq(2, 9);
    const double lsb = f.resolution();
    for (int i = -3000; i <= 3000; ++i) {
        const double x = i * 0.0013;
        for (const RoundingMode mode : {RoundingMode::RoundHalfUp, RoundingMode::RoundNearestEven}) {
            const auto q = fxp::quantize(x, f, mode, kSat);
            ASSERT_FALSE(q.overflow);
            ASSERT_LE(std::fabs(fxp::to_double(q.raw, f) - x), lsb / 2.0);
        }
        const auto t = fxp::quantize(x, f, RoundingMode::Truncate, kSat);
        const double err = fxp::to_double(t.raw, f) - x;
        ASSERT_LE(err, 0.0);
        ASSERT_GT(err, -lsb);
    }
}

// ---------------------------------------------------------------------------
// Requantization and arithmetic
// ---------------------------------------------------------------------------

TEST(Requantize, WideningIsExactAndNarrowingRounds) {
    const QFormat from = sq(3, 4);
    const QFormat wider = sq(5, 10);
    for (long long raw = from.min_raw(); raw <= from.max_raw(); ++raw) {
        const auto w = fxp::requantize(raw, from, wider, kTrunc, kWrap);
        ASSERT_FALSE(w.overflow);
        ASSERT_EQ(w.raw, raw << 6);
        const auto back = fxp::requantize(w.raw, wider, from, kTrunc, kWrap);
        ASSERT_EQ(back, (Quantized{raw, false}));
    }
    // 0b1011 with 4 fractional bits -> 2 fractional bits: 0.6875 -> 0.75 (RNE).
    EXPECT_EQ(fxp::requantize(11, sq(3, 4), sq(3, 2), kRne, kSat), (Quantized{3, false}));
    EXPECT_EQ(fxp::requantize(11, sq(3, 4), sq(3, 2), kTrunc, kSat), (Quantized{2, false}));
}

TEST(Requantize, MoreFractionalBitsCanOverflow) {
    // 3.0 in sQ3.0 does not fit sQ0.15 (range [-1, 1)).
    EXPECT_EQ(fxp::requantize(3, sq(3, 0), sq(0, 15), kRne, kSat), (Quantized{32767, true}));
    // Wrap keeps the low 16 bits of 3 << 15 = 0x18000 -> 0x8000 = -32768.
    EXPECT_EQ(fxp::requantize(3, sq(3, 0), sq(0, 15), kRne, kWrap), (Quantized{-32768, true}));
    EXPECT_EQ(fxp::requantize(-4, sq(3, 0), sq(0, 15), kRne, kSat), (Quantized{-32768, true}));
}

TEST(Arithmetic, FullPrecisionAddAndSubNeverOverflowExhaustively) {
    const QFormat a = sq(1, 3);  // 5 bits
    const QFormat b = uq(2, 1);  // 3 bits, different binary point and signedness
    const QFormat sum_fmt = fxp::add_result_format(a, b);
    const QFormat diff_fmt = fxp::sub_result_format(a, b);
    for (long long x = a.min_raw(); x <= a.max_raw(); ++x) {
        for (long long y = b.min_raw(); y <= b.max_raw(); ++y) {
            const double exact_sum = fxp::to_double(x, a) + fxp::to_double(y, b);
            const double exact_diff = fxp::to_double(x, a) - fxp::to_double(y, b);
            const auto s = fxp::add(x, a, y, b, sum_fmt, kTrunc, kWrap);
            const auto d = fxp::sub(x, a, y, b, diff_fmt, kTrunc, kWrap);
            ASSERT_FALSE(s.overflow);
            ASSERT_FALSE(d.overflow);
            ASSERT_EQ(fxp::to_double(s.raw, sum_fmt), exact_sum);
            ASSERT_EQ(fxp::to_double(d.raw, diff_fmt), exact_diff);
        }
    }
}

TEST(Arithmetic, FullPrecisionMultiplyNeverOverflowsExhaustively) {
    for (const auto& [a, b] : {std::pair{sq(1, 3), sq(0, 4)}, std::pair{uq(2, 2), sq(1, 2)},
                               std::pair{uq(3, 1), uq(1, 3)}}) {
        const QFormat p = fxp::mul_result_format(a, b);
        for (long long x = a.min_raw(); x <= a.max_raw(); ++x) {
            for (long long y = b.min_raw(); y <= b.max_raw(); ++y) {
                const auto r = fxp::mul(x, a, y, b, p, kTrunc, kWrap);
                ASSERT_FALSE(r.overflow);
                ASSERT_EQ(fxp::to_double(r.raw, p), fxp::to_double(x, a) * fxp::to_double(y, b));
            }
        }
    }
}

TEST(Arithmetic, Q15MultiplyCornerCase) {
    const QFormat q15 = sq(0, 15);
    // (-1) * (-1) = +1 needs the extra integer bit of sQ1.30 ...
    const auto full = fxp::mul(-32768, q15, -32768, q15, sq(1, 30), kRne, kSat);
    EXPECT_EQ(full, (Quantized{1LL << 30, false}));
    // ... and overflows when narrowed straight back to Q15.
    EXPECT_EQ(fxp::mul(-32768, q15, -32768, q15, q15, kRne, kSat), (Quantized{32767, true}));
    EXPECT_EQ(fxp::mul(-32768, q15, -32768, q15, q15, kRne, kWrap), (Quantized{-32768, true}));
}

TEST(Arithmetic, NarrowedMultiplyRoundsCorrectly) {
    const QFormat q7 = sq(0, 7);
    // 0.5 * (3/128) = 1.5/128: a tie at Q7 resolution.
    EXPECT_EQ(fxp::mul(64, q7, 3, q7, q7, RoundingMode::RoundNearestEven, kSat).raw, 2);
    EXPECT_EQ(fxp::mul(64, q7, 3, q7, q7, RoundingMode::Truncate, kSat).raw, 1);
    EXPECT_EQ(fxp::mul(64, q7, -3, q7, q7, RoundingMode::Truncate, kSat).raw, -2);
    EXPECT_EQ(fxp::mul(64, q7, -3, q7, q7, RoundingMode::RoundTowardZero, kSat).raw, -1);
    EXPECT_EQ(fxp::mul(64, q7, -3, q7, q7, RoundingMode::RoundHalfUp, kSat).raw, -1);
}

TEST(Arithmetic, SixtyFourBitOperandsStayExact) {
    const QFormat f = sq(31, 32);  // 64-bit word
    const std::int64_t big = std::numeric_limits<std::int64_t>::max();
    // Product of two 64-bit words, narrowed back with saturation.
    EXPECT_EQ(fxp::mul(big, f, big, f, f, kRne, kSat), (Quantized{big, true}));
    // Multiplying by one LSB (raw 1 = 2^-32) is a 32-bit right shift.
    const auto r = fxp::mul(big, f, 1, f, f, kTrunc, kSat);
    EXPECT_EQ(r, (Quantized{big >> 32, false}));
    // Aligned addition of extreme codes saturates rather than overflowing the intermediate.
    EXPECT_EQ(fxp::add(big, f, big, sq(63, 0), f, kRne, kSat), (Quantized{big, true}));
}

TEST(Arithmetic, NegateHandlesMostNegativeCode) {
    const QFormat f = QFormat::signed_word(8, 0);
    EXPECT_EQ(fxp::negate(5, f, kSat), (Quantized{-5, false}));
    EXPECT_EQ(fxp::negate(-128, f, kSat), (Quantized{127, true}));
    EXPECT_EQ(fxp::negate(-128, f, kWrap), (Quantized{-128, true}));
    EXPECT_EQ(fxp::negate(3, uq(8, 0), kSat), (Quantized{0, true}));
}

TEST(Arithmetic, ScalePow2) {
    const QFormat f = sq(3, 4);
    EXPECT_EQ(fxp::scale_pow2(16, f, 2, kRne, kSat), (Quantized{64, false}));   // 1.0 * 4
    EXPECT_EQ(fxp::scale_pow2(16, f, 3, kRne, kSat), (Quantized{127, true}));   // 8.0 overflows
    EXPECT_EQ(fxp::scale_pow2(16, f, 3, kRne, kWrap), (Quantized{-128, true}));
    EXPECT_EQ(fxp::scale_pow2(3, f, -1, kRne, kSat), (Quantized{2, false}));    // 1.5 -> 2 (even)
    EXPECT_EQ(fxp::scale_pow2(3, f, -1, kTrunc, kSat), (Quantized{1, false}));
    EXPECT_THROW((void)fxp::scale_pow2(1, f, 121, kRne, kSat), std::domain_error);
}

TEST(Arithmetic, ClampRaw) {
    EXPECT_EQ(fxp::clamp_raw(5, 0, 3), 3);
    EXPECT_EQ(fxp::clamp_raw(-5, 0, 3), 0);
    EXPECT_EQ(fxp::clamp_raw(2, 0, 3), 2);
}

}  // namespace
