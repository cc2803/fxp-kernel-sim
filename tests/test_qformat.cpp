#include "fxp/qformat.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <utility>

namespace {

using fxp::FormatError;
using fxp::QFormat;
using fxp::Signedness;
using fxp::sq;
using fxp::uq;

TEST(QFormat, DefaultIsQ15) {
    constexpr QFormat f;
    EXPECT_EQ(f, sq(0, 15));
    EXPECT_EQ(f.word_length(), 16);
}

TEST(QFormat, SignedRangeAndResolution) {
    constexpr QFormat f = sq(3, 12);  // 16-bit, range [-8, 8 - 2^-12]
    static_assert(f.word_length() == 16);
    static_assert(f.max_raw() == 32767);
    static_assert(f.min_raw() == -32768);
    EXPECT_DOUBLE_EQ(f.resolution(), 1.0 / 4096.0);
    EXPECT_DOUBLE_EQ(f.max_value(), 8.0 - 1.0 / 4096.0);
    EXPECT_DOUBLE_EQ(f.min_value(), -8.0);
}

TEST(QFormat, UnsignedRange) {
    constexpr QFormat f = uq(4, 12);  // 16-bit, range [0, 16 - 2^-12]
    static_assert(f.word_length() == 16);
    static_assert(f.max_raw() == 65535);
    static_assert(f.min_raw() == 0);
    EXPECT_DOUBLE_EQ(f.max_value(), 16.0 - 1.0 / 4096.0);
}

TEST(QFormat, NegativeIntegerBitsShrinkTheRange) {
    constexpr QFormat f = sq(-2, 17);  // 16-bit word, |x| <= 2^-2
    static_assert(f.word_length() == 16);
    EXPECT_DOUBLE_EQ(f.min_value(), -0.25);
    EXPECT_LT(f.max_value(), 0.25);
}

TEST(QFormat, ExtremeWidths) {
    constexpr QFormat s64 = QFormat::signed_word(64, 0);
    static_assert(s64.max_raw() == std::numeric_limits<std::int64_t>::max());
    static_assert(s64.min_raw() == std::numeric_limits<std::int64_t>::min());
    constexpr QFormat u63 = QFormat::unsigned_word(63, 10);
    static_assert(u63.max_raw() == std::numeric_limits<std::int64_t>::max());
    constexpr QFormat one_bit = QFormat::signed_word(1, 0);  // just a sign bit: {-1, 0}
    static_assert(one_bit.max_raw() == 0 && one_bit.min_raw() == -1);
}

TEST(QFormat, RejectsOutOfLimitFormats) {
    EXPECT_THROW(QFormat(64, 0, Signedness::Signed), FormatError);   // 65 bits
    EXPECT_THROW(QFormat(64, 0, Signedness::Unsigned), FormatError);  // 64 unsigned bits
    EXPECT_THROW(QFormat(0, 63, Signedness::Signed), FormatError);    // F > 62
    EXPECT_THROW(QFormat(0, -1, Signedness::Signed), FormatError);    // F < 0
    EXPECT_THROW(QFormat(-5, 4, Signedness::Unsigned), FormatError);  // W < 1
}

TEST(QFormat, SignedAndUnsignedWordHelpers) {
    EXPECT_EQ(QFormat::signed_word(16, 15), sq(0, 15));
    EXPECT_EQ(QFormat::signed_word(12, 8), sq(3, 8));
    EXPECT_EQ(QFormat::unsigned_word(8, 8), uq(0, 8));
}

TEST(QFormat, ParseAcceptsCommonSpellings) {
    EXPECT_EQ(QFormat::parse("sQ3.12"), sq(3, 12));
    EXPECT_EQ(QFormat::parse("uQ4.12"), uq(4, 12));
    EXPECT_EQ(QFormat::parse("Q1.15"), sq(1, 15));
    EXPECT_EQ(QFormat::parse("s3.12"), sq(3, 12));
    EXPECT_EQ(QFormat::parse("u0.8"), uq(0, 8));
    EXPECT_EQ(QFormat::parse("Q15"), sq(0, 15));
    EXPECT_EQ(QFormat::parse("uq16"), uq(0, 16));
    EXPECT_EQ(QFormat::parse("  sQ-2.17 "), sq(-2, 17));
    EXPECT_EQ(QFormat::parse("SQ+1.6"), sq(1, 6));
}

TEST(QFormat, ParseRejectsGarbage) {
    EXPECT_THROW((void)QFormat::parse(""), FormatError);
    EXPECT_THROW((void)QFormat::parse("Q"), FormatError);
    EXPECT_THROW((void)QFormat::parse("sQ3."), FormatError);
    EXPECT_THROW((void)QFormat::parse("sQ.12"), FormatError);
    EXPECT_THROW((void)QFormat::parse("sQ3.12x"), FormatError);
    EXPECT_THROW((void)QFormat::parse("xQ3.12"), FormatError);
    EXPECT_THROW((void)QFormat::parse("sQ70.0"), FormatError);
}

TEST(QFormat, ToStringRoundTrips) {
    for (const QFormat f : {sq(0, 15), sq(3, 12), uq(4, 12), sq(-2, 17), uq(0, 1)}) {
        EXPECT_EQ(QFormat::parse(f.to_string()), f) << f.to_string();
    }
    EXPECT_EQ(sq(3, 12).to_string(), "sQ3.12");
    EXPECT_EQ(uq(4, 12).to_string(), "uQ4.12");
}

TEST(BitGrowth, AddAlignsBinaryPointAndAddsCarryBit) {
    EXPECT_EQ(fxp::add_result_format(sq(0, 15), sq(0, 15)), sq(1, 15));
    EXPECT_EQ(fxp::add_result_format(sq(3, 4), sq(1, 10)), sq(4, 10));
    EXPECT_EQ(fxp::add_result_format(uq(4, 0), uq(2, 2)), uq(5, 2));
    EXPECT_EQ(fxp::add_result_format(uq(4, 0), sq(7, 0)), sq(8, 0));
}

TEST(BitGrowth, SubtractionIsAlwaysSigned) {
    EXPECT_EQ(fxp::sub_result_format(uq(4, 4), uq(4, 4)), sq(5, 4));
    EXPECT_EQ(fxp::sub_result_format(sq(0, 15), sq(0, 15)), sq(1, 15));
}

TEST(BitGrowth, MultiplyAddsWidths) {
    // Q15 x Q15 -> sQ1.30: the famous extra integer bit for (-1) * (-1).
    EXPECT_EQ(fxp::mul_result_format(sq(0, 15), sq(0, 15)), sq(1, 30));
    EXPECT_EQ(fxp::mul_result_format(uq(4, 4), uq(2, 6)), uq(6, 10));
    EXPECT_EQ(fxp::mul_result_format(sq(3, 4), uq(2, 6)), sq(5, 10));
    for (const auto& [a, b] : {std::pair{sq(0, 15), sq(3, 4)}, std::pair{uq(4, 4), sq(1, 6)},
                               std::pair{uq(3, 3), uq(5, 1)}}) {
        EXPECT_EQ(fxp::mul_result_format(a, b).word_length(), a.word_length() + b.word_length());
    }
}

TEST(BitGrowth, ProductTooWideForStorageIsRejected) {
    EXPECT_THROW((void)fxp::mul_result_format(sq(0, 31), sq(1, 31)), FormatError);
}

TEST(BitGrowth, GuardBitsForTermCount) {
    static_assert(fxp::guard_bits_for(0) == 0);
    static_assert(fxp::guard_bits_for(1) == 0);
    static_assert(fxp::guard_bits_for(2) == 1);
    static_assert(fxp::guard_bits_for(3) == 2);
    static_assert(fxp::guard_bits_for(256) == 8);
    static_assert(fxp::guard_bits_for(257) == 9);
    static_assert(fxp::guard_bits_for(std::numeric_limits<std::uint64_t>::max()) == 64);
    EXPECT_EQ(fxp::with_guard_bits(sq(1, 30), 8), sq(9, 30));
}

}  // namespace
