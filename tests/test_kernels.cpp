#include "fxp/kernels/kernels.hpp"
#include "fxp/kernels/reference.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>

namespace {

using fxp::OverflowMode;
using fxp::QFormat;
using fxp::raw_t;
using fxp::RoundingMode;
using fxp::sq;
using fxp::uq;
using fxp::kernels::KernelConfig;
using fxp::kernels::KernelKind;

/// Uniform random raw words covering the whole range of `fmt`.
std::vector<raw_t> random_words(QFormat fmt, std::size_t n, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    const auto span = static_cast<std::uint64_t>(fmt.max_raw() - fmt.min_raw()) + 1U;
    std::vector<raw_t> out(n);
    for (auto& w : out) {
        w = fmt.min_raw() + static_cast<raw_t>(rng() % span);
    }
    return out;
}

std::vector<double> real(std::span<const raw_t> raw, QFormat fmt) {
    return fxp::kernels::dequantize_vector(raw, fmt);
}

KernelConfig q15_config(int guard_bits) {
    KernelConfig c;
    c.input = sq(0, 15);
    c.coeff = sq(0, 15);
    c.output = sq(4, 15);  // wide enough for the sums used below
    c.guard_bits = guard_bits;
    return c;
}

TEST(KernelConfig, AccumulatorFormatAndValidation) {
    KernelConfig c = q15_config(8);
    EXPECT_EQ(c.accumulator_format(), sq(9, 30));
    EXPECT_NO_THROW(c.validate());
    c.guard_bits = -1;
    EXPECT_THROW(c.validate(), fxp::FormatError);
    c.guard_bits = 40;  // 32 + 40 bits > 64
    EXPECT_THROW(c.validate(), fxp::FormatError);
    EXPECT_NE(q15_config(2).describe().find("guard=2"), std::string::npos);
}

TEST(KernelKind, NamesRoundTrip) {
    for (const KernelKind k :
         {KernelKind::Mac, KernelKind::Fir, KernelKind::Dot, KernelKind::Activation}) {
        EXPECT_EQ(fxp::kernels::parse_kernel_kind(fxp::kernels::to_string(k)), k);
    }
    EXPECT_EQ(fxp::kernels::parse_kernel_kind("ReLU6"), KernelKind::Activation);
    EXPECT_FALSE(fxp::kernels::parse_kernel_kind("conv").has_value());
}

TEST(QuantizeVector, CountsOverflows) {
    const std::vector<double> v = {0.5, -0.25, 1.5, -3.0, 0.999};
    const auto q = fxp::kernels::quantize_vector(v, sq(0, 15), RoundingMode::RoundNearestEven,
                                                 OverflowMode::Saturate);
    EXPECT_EQ(q.overflows, 2U);
    EXPECT_EQ(q.raw[0], 16384);
    EXPECT_EQ(q.raw[2], 32767);
    EXPECT_EQ(q.raw[3], -32768);
}

TEST(Fir, ImpulseResponseReproducesTheTaps) {
    KernelConfig c = q15_config(4);
    c.output = sq(0, 15);
    const std::vector<raw_t> taps = {1000, -2000, 3000, 8000, -12000};
    std::vector<raw_t> x(8, 0);
    x[0] = 16384;  // 0.5: products are exact halves of the even taps
    const auto y = fxp::kernels::fir(x, taps, c);
    for (std::size_t n = 0; n < taps.size(); ++n) {
        EXPECT_EQ(y.raw[n], taps[n] / 2) << n;
    }
    for (std::size_t n = taps.size(); n < x.size(); ++n) {
        EXPECT_EQ(y.raw[n], 0) << n;
    }
    EXPECT_EQ(y.stats.output_overflows, 0U);
    EXPECT_EQ(y.stats.accumulator_overflows, 0U);
}

TEST(Fir, WithinHalfLsbOfReferenceWhenGuardBitsSuffice) {
    const std::size_t n_taps = 31;
    KernelConfig c = q15_config(fxp::guard_bits_for(n_taps));
    c.output = sq(5, 15);  // the sum of 31 Q15 products fits within +/-32
    const auto x = random_words(c.input, 500, 1);
    const auto h = random_words(c.coeff, n_taps, 2);
    const auto y = fxp::kernels::fir(x, h, c);
    const auto ref = fxp::reference::fir<double>(real(x, c.input), real(h, c.coeff));
    const double half_lsb = c.output.resolution() / 2.0;
    for (std::size_t n = 0; n < y.raw.size(); ++n) {
        ASSERT_LE(std::fabs(fxp::to_double(y.raw[n], c.output) - ref[n]), half_lsb) << n;
    }
    EXPECT_EQ(y.stats.accumulator_overflows, 0U);
    EXPECT_EQ(y.stats.output_overflows, 0U);
    // MACs: sum over n of min(n + 1, taps).
    const std::uint64_t expected_macs = (n_taps * (n_taps + 1)) / 2 + (500 - n_taps) * n_taps;
    EXPECT_EQ(y.stats.mac_operations, expected_macs);
}

TEST(Fir, NarrowOutputSaturatesAndIsCounted) {
    KernelConfig c = q15_config(6);
    c.output = sq(0, 15);
    const std::vector<raw_t> taps(8, 32767);  // all ~1.0
    const std::vector<raw_t> x(20, 32767);
    const auto y = fxp::kernels::fir(x, taps, c);
    EXPECT_GT(y.stats.output_overflows, 0U);
    EXPECT_EQ(y.raw.back(), c.output.max_raw());
    EXPECT_THROW((void)fxp::kernels::fir(x, std::vector<raw_t>{}, c), std::invalid_argument);
}

TEST(DotRows, ExactWithIntegerFormats) {
    KernelConfig c;
    c.input = sq(7, 0);
    c.coeff = sq(7, 0);
    c.output = sq(20, 0);
    c.guard_bits = 2;
    const std::vector<raw_t> w = {1, 2, 3, -4, 5, -6};  // 2 x 3
    const std::vector<raw_t> x = {10, -20, 30};
    const auto y = fxp::kernels::dot_rows(w, 3, x, c);
    ASSERT_EQ(y.raw.size(), 2U);
    EXPECT_EQ(y.raw[0], 10 - 40 + 90);
    EXPECT_EQ(y.raw[1], -40 - 100 - 180);
    EXPECT_EQ(y.stats.mac_operations, 6U);
    EXPECT_THROW((void)fxp::kernels::dot_rows(w, 4, x, c), std::invalid_argument);
    EXPECT_THROW((void)fxp::kernels::dot_rows(w, 0, x, c), std::invalid_argument);
}

TEST(DotRows, MatchesReferenceAndSingleRounding) {
    const std::size_t rows = 16;
    const std::size_t cols = 64;
    KernelConfig c = q15_config(fxp::guard_bits_for(cols));
    c.output = sq(7, 8);  // coarser output: real rounding happens
    const auto w = random_words(c.coeff, rows * cols, 3);
    const auto x = random_words(c.input, cols, 4);
    const auto y = fxp::kernels::dot_rows(w, cols, x, c);
    const auto ref = fxp::reference::dot_rows<double>(real(w, c.coeff), cols, real(x, c.input));
    for (std::size_t r = 0; r < rows; ++r) {
        const auto expected = fxp::quantize(ref[r], c.output, c.rounding, c.overflow);
        ASSERT_EQ(y.raw[r], expected.raw) << "row " << r;  // exact sum, one rounding
    }
}

TEST(DotRows, MissingGuardBitsCorruptTheResult) {
    const std::size_t cols = 64;
    KernelConfig c = q15_config(0);  // needs 6 guard bits for worst-case data
    c.output = sq(7, 15);
    const std::vector<raw_t> w(cols, c.coeff.max_raw());
    const std::vector<raw_t> x(cols, c.input.max_raw());
    const auto wrapped = fxp::kernels::dot_rows(w, cols, x, c);
    EXPECT_GT(wrapped.stats.accumulator_overflows, 0U);
    // 64 products of ~1.0 sum to ~64, but a wrapping sQ1.30 register holds [-2, 2).
    EXPECT_LT(std::fabs(fxp::to_double(wrapped.raw[0], c.output)), 2.0);

    c.guard_bits = fxp::guard_bits_for(cols);
    const auto good = fxp::kernels::dot_rows(w, cols, x, c);
    EXPECT_EQ(good.stats.accumulator_overflows, 0U);
    EXPECT_NEAR(fxp::to_double(good.raw[0], c.output), 64.0 * 0.99993896484375, 1e-3);
}

TEST(MacStream, LastOutputEqualsDotProduct) {
    KernelConfig c = q15_config(8);
    const auto a = random_words(c.input, 200, 5);
    const auto b = random_words(c.coeff, 200, 6);
    const auto stream = fxp::kernels::mac_stream(a, b, c);
    const auto dot = fxp::kernels::dot_rows(b, b.size(), a, c);
    EXPECT_EQ(stream.raw.back(), dot.raw[0]);
    EXPECT_EQ(stream.stats.mac_operations, 200U);
    const auto ref = fxp::reference::mac_stream<double>(real(a, c.input), real(b, c.coeff));
    for (std::size_t n = 0; n < a.size(); ++n) {
        ASSERT_LE(std::fabs(fxp::to_double(stream.raw[n], c.output) - ref[n]),
                  c.output.resolution() / 2.0);
    }
    EXPECT_THROW((void)fxp::kernels::mac_stream(a, std::span(b).first(10), c),
                 std::invalid_argument);
}

TEST(ClampedActivation, Relu6WithFormatConversion) {
    KernelConfig c;
    c.input = sq(3, 12);   // [-8, 8)
    c.output = uq(3, 5);   // [0, 8): coarser, unsigned
    c.rounding = RoundingMode::RoundNearestEven;
    const std::vector<double> xs = {-3.0, -0.001, 0.0, 0.5, 2.71828, 5.99, 6.0, 7.5};
    const auto x = fxp::kernels::quantize_vector(xs, c.input, c.rounding, c.overflow);
    const auto y = fxp::kernels::clamped_activation(x.raw, {0.0, 6.0}, c);
    const auto ref = fxp::reference::clamped_activation<double>(real(x.raw, c.input), 0.0, 6.0);
    for (std::size_t n = 0; n < xs.size(); ++n) {
        EXPECT_LE(std::fabs(fxp::to_double(y.raw[n], c.output) - ref[n]),
                  c.output.resolution() / 2.0)
            << xs[n];
    }
    EXPECT_EQ(y.raw[0], 0);
    EXPECT_EQ(y.raw[7], 6 * 32);
    EXPECT_EQ(y.stats.output_overflows, 0U);
    EXPECT_EQ(y.stats.mac_operations, 0U);
}

TEST(ClampedActivation, ClampRangeWiderThanOutputOverflows) {
    KernelConfig c;
    c.input = sq(3, 12);
    c.output = sq(1, 6);  // [-2, 2)
    const auto x = fxp::kernels::quantize_vector(std::vector<double>{-1.0, 1.0, 4.0}, c.input,
                                                 c.rounding, c.overflow);
    const auto y = fxp::kernels::clamped_activation(x.raw, {-6.0, 6.0}, c);
    EXPECT_EQ(y.stats.output_overflows, 1U);
    EXPECT_EQ(y.raw[2], c.output.max_raw());
    EXPECT_THROW((void)fxp::kernels::clamped_activation(x.raw, {1.0, -1.0}, c),
                 std::invalid_argument);
}

TEST(Reference, FloatBaselineIsCloseButNotExact) {
    std::vector<float> xf(1000);
    std::vector<double> xd(1000);
    for (std::size_t i = 0; i < xf.size(); ++i) {
        xd[i] = std::sin(0.01 * static_cast<double>(i)) * 0.9;
        xf[i] = static_cast<float>(xd[i]);
    }
    const auto yd = fxp::reference::mac_stream<double>(xd, xd);
    const auto yf = fxp::reference::mac_stream<float>(xf, xf);
    EXPECT_NEAR(static_cast<double>(yf.back()), yd.back(), 1e-3);
    EXPECT_THROW((void)fxp::reference::fir<double>(xd, std::span<const double>{}),
                 std::invalid_argument);
}

}  // namespace
