#include "fxp/accumulator.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

using fxp::Accumulator;
using fxp::OverflowMode;
using fxp::QFormat;
using fxp::RoundingMode;
using fxp::sq;

constexpr QFormat kQ15 = sq(0, 15);

TEST(Accumulator, FormatForAddsGuardBitsToProductFormat) {
    EXPECT_EQ(Accumulator::format_for(kQ15, kQ15, 8), sq(9, 30));  // 40-bit DSP accumulator
    EXPECT_EQ(Accumulator::format_for(kQ15, kQ15, 8).word_length(), 40);
}

TEST(Accumulator, ExactDotProductWithEnoughGuardBits) {
    const int n = 300;
    const QFormat acc_fmt = Accumulator::format_for(kQ15, kQ15, fxp::guard_bits_for(n));
    Accumulator acc(acc_fmt, OverflowMode::Wrap);
    // Worst case: every product is (-1) * (-1) = +1.
    for (int i = 0; i < n; ++i) {
        acc.mac(kQ15.min_raw(), kQ15, kQ15.min_raw(), kQ15);
    }
    EXPECT_EQ(acc.overflow_count(), 0U);
    EXPECT_EQ(acc.operation_count(), static_cast<std::uint64_t>(n));
    EXPECT_DOUBLE_EQ(acc.value(), static_cast<double>(n));
}

TEST(Accumulator, TooFewGuardBitsOverflow) {
    const int n = 300;  // needs 9 guard bits
    Accumulator wrap(Accumulator::format_for(kQ15, kQ15, 4), OverflowMode::Wrap);
    Accumulator sat(Accumulator::format_for(kQ15, kQ15, 4), OverflowMode::Saturate);
    for (int i = 0; i < n; ++i) {
        wrap.mac(kQ15.min_raw(), kQ15, kQ15.min_raw(), kQ15);
        sat.mac(kQ15.min_raw(), kQ15, kQ15.min_raw(), kQ15);
    }
    EXPECT_GT(wrap.overflow_count(), 0U);
    EXPECT_GT(sat.overflow_count(), 0U);
    EXPECT_DOUBLE_EQ(sat.value(), sat.format().max_value());
    EXPECT_NE(wrap.value(), static_cast<double>(n));
}

TEST(Accumulator, WrapRecoversWhenTheFinalSumFits) {
    // Partial sums exceed the register, but the total is small: with wrapping
    // the intermediate overflows cancel (modular arithmetic is associative).
    const QFormat narrow = Accumulator::format_for(kQ15, kQ15, 0);  // sQ1.30, range [-2, 2)
    Accumulator wrap(narrow, OverflowMode::Wrap);
    Accumulator sat(narrow, OverflowMode::Saturate);
    const std::int64_t almost_one = kQ15.max_raw();
    const std::vector<int> signs = {+1, +1, +1, -1, -1, -1};  // total = 0
    for (const int sign : signs) {
        wrap.mac(almost_one * sign, kQ15, almost_one, kQ15);
        sat.mac(almost_one * sign, kQ15, almost_one, kQ15);
    }
    EXPECT_GT(wrap.overflow_count(), 0U);
    EXPECT_EQ(wrap.raw(), 0);  // correct despite intermediate overflow
    EXPECT_GT(sat.overflow_count(), 0U);
    EXPECT_NE(sat.raw(), 0);   // saturation lost information permanently
}

TEST(Accumulator, ReadRoundsOnceIntoOutputFormat) {
    Accumulator acc(Accumulator::format_for(kQ15, kQ15, 2));
    acc.mac(16384, kQ15, 3, kQ15);  // 0.5 * 3/32768 = 1.5 LSB of Q15: a tie
    EXPECT_EQ(acc.read(kQ15, RoundingMode::RoundNearestEven, OverflowMode::Saturate).raw, 2);
    EXPECT_EQ(acc.read(kQ15, RoundingMode::Truncate, OverflowMode::Saturate).raw, 1);
    acc.mac(32767, kQ15, 32767, kQ15);
    acc.mac(32767, kQ15, 32767, kQ15);
    const auto out = acc.read(kQ15, RoundingMode::RoundNearestEven, OverflowMode::Saturate);
    EXPECT_TRUE(out.overflow);
    EXPECT_EQ(out.raw, kQ15.max_raw());
}

TEST(Accumulator, AddBiasAndReset) {
    Accumulator acc(Accumulator::format_for(kQ15, kQ15, 4));
    acc.add(16384, kQ15);  // +0.5 aligned from 15 to 30 fractional bits
    acc.mac(16384, kQ15, 16384, kQ15);  // +0.25
    EXPECT_DOUBLE_EQ(acc.value(), 0.75);
    acc.reset();
    EXPECT_EQ(acc.raw(), 0);
    EXPECT_EQ(acc.operation_count(), 0U);
}

TEST(Accumulator, CoarserRegisterRoundsTerms) {
    // A register holding fewer fractional bits than the product truncates each term.
    Accumulator acc(sq(8, 15), OverflowMode::Saturate, RoundingMode::Truncate);
    for (int i = 0; i < 4; ++i) {
        acc.mac(1, kQ15, 1, kQ15);  // 2^-30 each: truncated to 0 at 15 fractional bits
    }
    EXPECT_EQ(acc.raw(), 0);
    Accumulator nearest(sq(8, 15), OverflowMode::Saturate, RoundingMode::RoundHalfUp);
    nearest.mac(16384, kQ15, 1, kQ15);  // 2^-16 = half an LSB: rounds up under half-up
    EXPECT_EQ(nearest.raw(), 1);
}

TEST(Accumulator, HugeCoarseTermOverflowsSafely) {
    // A coarse term shifted far left cannot be formed exactly; it must still
    // be reported as overflow and handled per policy.
    const QFormat fine = sq(1, 62);
    const QFormat integer64 = sq(63, 0);
    const std::int64_t big = std::int64_t{1} << 62;
    // Product 2^124 with 0 fractional bits, aligned to 62 bits -> 2^186.
    Accumulator sat(fine, OverflowMode::Saturate);
    sat.mac(big, integer64, big, integer64);
    EXPECT_EQ(sat.raw(), fine.max_raw());
    EXPECT_EQ(sat.overflow_count(), 1U);
    Accumulator sat_neg(fine, OverflowMode::Saturate);
    sat_neg.mac(-big, integer64, big, integer64);
    EXPECT_EQ(sat_neg.raw(), fine.min_raw());
    Accumulator wrap(fine, OverflowMode::Wrap);
    wrap.add(3, fine);
    wrap.mac(big, integer64, big, integer64);
    EXPECT_EQ(wrap.raw(), 3);  // 2^186 is a multiple of 2^64: only the old contents survive
    EXPECT_EQ(wrap.overflow_count(), 1U);
    // A smaller coarse term goes through the exact path and still overflows.
    Accumulator exact(fine, OverflowMode::Saturate);
    exact.add(big, integer64);
    EXPECT_EQ(exact.raw(), fine.max_raw());
    EXPECT_EQ(exact.overflow_count(), 1U);
}

}  // namespace
