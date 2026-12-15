#include "fxp/fixed.hpp"

#include <gtest/gtest.h>

#include <type_traits>

namespace {

using fxp::Fixed;
using fxp::fixed_cast;
using fxp::OverflowMode;
using fxp::Q15;
using fxp::RoundingMode;
using fxp::Signedness;
using fxp::SQ;
using fxp::UQ;

// Bit growth is visible in the types.
static_assert(std::is_same_v<decltype(Q15{} * Q15{}), SQ<1, 30>>);
static_assert(std::is_same_v<decltype(Q15{} + Q15{}), SQ<1, 15>>);
static_assert(std::is_same_v<decltype(UQ<4, 4>{} - UQ<4, 4>{}), SQ<5, 4>>);
static_assert(std::is_same_v<decltype(SQ<3, 4>{} + SQ<1, 10>{}), SQ<4, 10>>);
static_assert(fxp::FixedPoint<Q15>);
static_assert(!fxp::FixedPoint<int>);

// Everything except real-number conversion is usable in constant expressions.
constexpr Q15 kHalf = Q15::from_raw(16384);
constexpr auto kQuarterFull = kHalf * kHalf;  // sQ1.30, exact
static_assert(kQuarterFull.raw() == (1LL << 28));
static_assert(fixed_cast<Q15>(kQuarterFull).raw() == 8192);
static_assert(Q15::max().raw() == 32767 && Q15::min().raw() == -32768);
static_assert((-Q15::min()).raw() == 32767);  // saturating negation
static_assert(Q15::from_raw(40000).raw() == 32767);  // out-of-range raw saturates

TEST(Fixed, FromAndToDouble) {
    const auto x = Q15::from_double(0.25);
    EXPECT_EQ(x.raw(), 8192);
    EXPECT_DOUBLE_EQ(x.to_double(), 0.25);
    EXPECT_EQ(Q15::from_double(2.0).raw(), 32767);
    using WrapQ15 = SQ<0, 15, RoundingMode::RoundNearestEven, OverflowMode::Wrap>;
    EXPECT_EQ(WrapQ15::from_double(1.0).raw(), -32768);
}

TEST(Fixed, ExactOperatorsThenSingleRounding) {
    const auto a = Q15::from_double(0.3);
    const auto b = Q15::from_double(-0.7);
    const auto product = a * b;
    EXPECT_DOUBLE_EQ(product.to_double(), a.to_double() * b.to_double());
    const auto sum = product + product;
    EXPECT_DOUBLE_EQ(sum.to_double(), 2.0 * product.to_double());
    const Q15 y = fixed_cast<Q15>(sum);
    EXPECT_NEAR(y.to_double(), sum.to_double(), Q15::format.resolution() / 2.0);
}

TEST(Fixed, CastUsesDestinationPolicies) {
    const auto v = SQ<3, 4>::from_raw(11);  // 0.6875
    using Coarse = SQ<3, 2, RoundingMode::Truncate>;
    using CoarseRne = SQ<3, 2, RoundingMode::RoundNearestEven>;
    EXPECT_EQ(fixed_cast<Coarse>(v).raw(), 2);
    EXPECT_EQ(fixed_cast<CoarseRne>(v).raw(), 3);
    using Narrow = SQ<0, 4, RoundingMode::Truncate, OverflowMode::Wrap>;
    EXPECT_EQ(fixed_cast<Narrow>(SQ<3, 4>::from_raw(40)).raw(), 40 - 32);  // 2.5 wraps to 0.5
}

TEST(Fixed, CompoundAssignmentNarrowsToOwnFormat) {
    auto acc = Q15::from_double(0.75);
    acc += Q15::from_double(0.5);  // 1.25 saturates
    EXPECT_EQ(acc, Q15::max());
    acc -= Q15::from_double(0.25);
    EXPECT_NEAR(acc.to_double(), 0.75, 1e-4);
    acc *= Q15::from_double(0.5);
    EXPECT_NEAR(acc.to_double(), 0.375, 1e-4);
}

TEST(Fixed, ComparisonsFollowRawOrder) {
    EXPECT_LT(Q15::from_double(-0.5), Q15::from_double(0.25));
    EXPECT_EQ(Q15::from_double(0.5), Q15::from_raw(16384));
    EXPECT_GT(Q15::max(), Q15::epsilon());
}

TEST(Fixed, MixedSignednessAndQ31) {
    const auto u = UQ<4, 4>::from_double(3.5);
    const auto s = SQ<1, 6>::from_double(-1.25);
    const auto p = u * s;
    static_assert(decltype(p)::format.is_signed());
    EXPECT_DOUBLE_EQ(p.to_double(), -4.375);

    const auto q = fxp::Q31::from_double(-0.5);
    const auto qq = q * q;  // sQ1.62: the widest exact product that fits 64 bits
    static_assert(decltype(qq)::format.word_length() == 64);
    EXPECT_DOUBLE_EQ(qq.to_double(), 0.25);
}

TEST(Fixed, AgreesWithRuntimeArithmetic) {
    for (int i = -50; i <= 50; ++i) {
        const auto a = Q15::from_double(i / 51.0);
        const auto b = Q15::from_double((50 - i) / 77.0);
        const auto typed = fixed_cast<Q15>(a * b);
        const auto runtime = fxp::mul(a.raw(), Q15::format, b.raw(), Q15::format, Q15::format,
                                      Q15::rounding, Q15::overflow);
        ASSERT_EQ(typed.raw(), runtime.raw);
    }
}

}  // namespace
