#include "fxp/analysis/metrics.hpp"
#include "fxp/analysis/report.hpp"
#include "fxp/analysis/rng.hpp"
#include "fxp/analysis/scenario.hpp"
#include "fxp/analysis/stimulus.hpp"
#include "fxp/analysis/sweep.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using fxp::OverflowMode;
using fxp::RoundingMode;
using fxp::sq;
using fxp::analysis::ScenarioSpec;
using fxp::analysis::StimulusKind;
using fxp::analysis::SweepAxis;
using fxp::analysis::SweepSpec;
using fxp::kernels::KernelKind;

// ---------------------------------------------------------------------------
// Random numbers and stimuli
// ---------------------------------------------------------------------------

TEST(Rng, SplitMix64ReferenceValue) {
    // First output of the reference SplitMix64 for seed 0.
    fxp::analysis::SplitMix64 sm(0);
    EXPECT_EQ(sm.next(), 0xE220A8397B1DCDAFULL);
}

TEST(Rng, DeterministicAndSeedSensitive) {
    fxp::analysis::Xoshiro256 a(42);
    fxp::analysis::Xoshiro256 b(42);
    fxp::analysis::Xoshiro256 c(43);
    bool differs = false;
    for (int i = 0; i < 100; ++i) {
        const auto va = a.next();
        EXPECT_EQ(va, b.next());
        differs = differs || (va != c.next());
    }
    EXPECT_TRUE(differs);
}

TEST(Rng, UniformAndNormalMoments) {
    fxp::analysis::Xoshiro256 rng(7);
    const int n = 200000;
    double sum = 0.0;
    double nsum = 0.0;
    double nsq = 0.0;
    for (int i = 0; i < n; ++i) {
        const double u = rng.uniform01();
        ASSERT_GE(u, 0.0);
        ASSERT_LT(u, 1.0);
        sum += u;
        const double g = rng.normal();
        nsum += g;
        nsq += g * g;
    }
    EXPECT_NEAR(sum / n, 0.5, 0.005);
    EXPECT_NEAR(nsum / n, 0.0, 0.01);
    EXPECT_NEAR(nsq / n, 1.0, 0.02);
}

TEST(Stimulus, SignalsRespectLengthAndAmplitude) {
    for (const StimulusKind kind :
         {StimulusKind::Uniform, StimulusKind::Sine, StimulusKind::Chirp}) {
        fxp::analysis::StimulusSpec spec;
        spec.kind = kind;
        spec.length = 1000;
        spec.amplitude = 0.75;
        spec.frequency = 0.05;
        const auto s = fxp::analysis::generate_signal(spec);
        ASSERT_EQ(s.size(), 1000U);
        for (const double v : s) {
            ASSERT_LE(std::fabs(v), 0.75 + 1e-12);
        }
        EXPECT_EQ(s, fxp::analysis::generate_signal(spec)) << to_string(kind);
    }
    fxp::analysis::StimulusSpec g;
    g.kind = StimulusKind::Gaussian;
    g.length = 50000;
    g.amplitude = 0.9;
    const auto s = fxp::analysis::generate_signal(g);
    const double var = std::inner_product(s.begin(), s.end(), s.begin(), 0.0) / 50000.0;
    EXPECT_NEAR(std::sqrt(var), 0.3, 0.01);
}

TEST(Stimulus, KindNamesRoundTrip) {
    for (const StimulusKind k : {StimulusKind::Uniform, StimulusKind::Gaussian,
                                 StimulusKind::Sine, StimulusKind::Chirp}) {
        EXPECT_EQ(fxp::analysis::parse_stimulus_kind(to_string(k)), k);
    }
    EXPECT_FALSE(fxp::analysis::parse_stimulus_kind("square").has_value());
}

TEST(Stimulus, LowpassTapsAreSymmetricWithUnityDcGain) {
    const auto h = fxp::analysis::lowpass_taps(31, 0.1);
    ASSERT_EQ(h.size(), 31U);
    EXPECT_NEAR(std::accumulate(h.begin(), h.end(), 0.0), 1.0, 1e-12);
    for (std::size_t k = 0; k < h.size(); ++k) {
        EXPECT_NEAR(h[k], h[h.size() - 1 - k], 1e-15);
    }
    EXPECT_EQ(std::max_element(h.begin(), h.end()) - h.begin(), 15);
    EXPECT_THROW((void)fxp::analysis::lowpass_taps(0, 0.1), std::invalid_argument);
    EXPECT_THROW((void)fxp::analysis::lowpass_taps(8, 0.5), std::invalid_argument);
    EXPECT_EQ(fxp::analysis::lowpass_taps(1, 0.2), std::vector<double>{1.0});
}

// ---------------------------------------------------------------------------
// Metrics
// ---------------------------------------------------------------------------

TEST(Metrics, KnownValues) {
    const std::vector<double> ref = {1.0, -1.0, 2.0, 0.0};
    const std::vector<double> act = {1.5, -1.0, 1.0, 0.0};  // errors 0.5, 0, -1, 0
    const auto m = fxp::analysis::compute_error_metrics(ref, act);
    EXPECT_EQ(m.count, 4U);
    EXPECT_DOUBLE_EQ(m.mse, (0.25 + 1.0) / 4.0);
    EXPECT_DOUBLE_EQ(m.max_abs_error, 1.0);
    EXPECT_DOUBLE_EQ(m.mean_error, -0.125);
    EXPECT_DOUBLE_EQ(m.signal_power, 6.0 / 4.0);
    EXPECT_NEAR(m.snr_db, 10.0 * std::log10(6.0 / 1.25), 1e-12);
    EXPECT_NEAR(m.enob, (m.snr_db - 1.76) / 6.02, 1e-12);
}

TEST(Metrics, EdgeCases) {
    const std::vector<double> v = {0.25, -0.5};
    EXPECT_TRUE(std::isinf(fxp::analysis::compute_error_metrics(v, v).snr_db));
    EXPECT_GT(fxp::analysis::compute_error_metrics(v, v).snr_db, 0.0);
    const std::vector<double> zeros = {0.0, 0.0};
    EXPECT_LT(fxp::analysis::compute_error_metrics(zeros, v).snr_db, 0.0);
    EXPECT_EQ(fxp::analysis::compute_error_metrics({}, {}).count, 0U);
    const std::vector<double> shorter = {1.0};
    EXPECT_THROW((void)fxp::analysis::compute_error_metrics(v, shorter), std::invalid_argument);
}

// ---------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------

ScenarioSpec fir_scenario() {
    ScenarioSpec spec;
    spec.kernel = KernelKind::Fir;
    spec.stimulus.length = 2048;
    spec.taps = 31;
    spec.cutoff = 0.1;
    spec.config.input = sq(0, 15);
    spec.config.coeff = sq(0, 15);
    spec.config.output = sq(1, 14);
    spec.config.guard_bits = 5;
    return spec;
}

TEST(Scenario, EveryKernelRunsAndBeatsTwelveBits) {
    for (const KernelKind kind :
         {KernelKind::Mac, KernelKind::Fir, KernelKind::Dot, KernelKind::Activation}) {
        ScenarioSpec spec = fir_scenario();
        spec.kernel = kind;
        spec.stimulus.length = 512;
        if (kind == KernelKind::Mac) {
            spec.config.output = sq(6, 15);  // a random walk of 512 products
        }
        if (kind == KernelKind::Dot) {
            spec.config.output = sq(4, 15);
            spec.dot_rows = 32;
        }
        const auto r = fxp::analysis::run_scenario(spec);
        EXPECT_EQ(r.output.raw.size(), r.reference.size()) << to_string(kind);
        EXPECT_EQ(r.reference.size(), r.reference_float.size());
        EXPECT_GT(r.metrics.snr_db, 60.0) << to_string(kind);
        EXPECT_GT(r.float_metrics.snr_db, r.metrics.snr_db) << to_string(kind);
        EXPECT_EQ(r.output.stats.output_overflows, 0U) << to_string(kind);
    }
}

TEST(Scenario, DotShapesAndOverflowCounting) {
    ScenarioSpec spec = fir_scenario();
    spec.kernel = KernelKind::Dot;
    spec.dot_length = 16;
    spec.dot_rows = 10;
    spec.config.output = sq(0, 15);
    spec.weight_amplitude = 0.9;
    spec.stimulus.amplitude = 0.9;
    const auto data = fxp::analysis::make_scenario_data(spec);
    EXPECT_EQ(data.input.size(), 16U);
    EXPECT_EQ(data.coeff.size(), 160U);
    const auto r = fxp::analysis::run_scenario(spec, data);
    EXPECT_EQ(r.output.raw.size(), 10U);
    spec.dot_rows = 0;
    EXPECT_THROW((void)fxp::analysis::make_scenario_data(spec), std::invalid_argument);
}

TEST(Scenario, InputOverflowIsCountedWhenAmplitudeExceedsRange) {
    ScenarioSpec spec = fir_scenario();
    spec.stimulus.amplitude = 1.5;  // sQ0.15 covers [-1, 1)
    const auto r = fxp::analysis::run_scenario(spec);
    EXPECT_GT(r.input.overflows, 0U);
    EXPECT_LT(r.metrics.snr_db, 30.0);
}

// ---------------------------------------------------------------------------
// Sweeps
// ---------------------------------------------------------------------------

TEST(Sweep, SnrGrowsAboutSixDbPerBit) {
    SweepSpec spec;
    spec.scenario = fir_scenario();
    spec.first = 8;
    spec.last = 20;
    spec.step = 2;
    const auto result = fxp::analysis::run_sweep(spec);
    ASSERT_EQ(result.points.size(), 7U);
    for (std::size_t i = 1; i < result.points.size(); ++i) {
        EXPECT_GT(result.points[i].metrics.snr_db, result.points[i - 1].metrics.snr_db + 9.0)
            << "W=" << result.points[i].axis_value;
        EXPECT_EQ(result.points[i].config.input.word_length(), result.points[i].axis_value);
    }
    const auto slopes = fxp::analysis::snr_slopes(result);
    ASSERT_EQ(slopes.size(), 1U);
    EXPECT_NEAR(slopes[0].db_per_bit, 6.02, 0.5);
    EXPECT_GT(result.float_baseline.snr_db, 120.0);
}

TEST(Sweep, TruncationBiasShowsUpAsMeanError) {
    SweepSpec spec;
    spec.scenario = fir_scenario();
    spec.first = 12;
    spec.last = 12;
    spec.roundings = {RoundingMode::Truncate, RoundingMode::RoundNearestEven};
    const auto result = fxp::analysis::run_sweep(spec);
    ASSERT_EQ(result.points.size(), 2U);
    const auto& trunc = result.points[0].metrics;
    const auto& rne = result.points[1].metrics;
    EXPECT_LT(trunc.mean_error, 0.0);
    EXPECT_GT(std::fabs(trunc.mean_error), 5.0 * std::fabs(rne.mean_error));
    EXPECT_GT(trunc.mse, rne.mse);
}

TEST(Sweep, GuardBitsRemoveAccumulatorOverflow) {
    SweepSpec spec;
    spec.scenario = fir_scenario();
    spec.scenario.kernel = KernelKind::Dot;
    spec.scenario.dot_length = 128;
    spec.scenario.dot_rows = 64;
    spec.scenario.weight_amplitude = 0.99;
    spec.scenario.stimulus.amplitude = 0.99;
    spec.scenario.config.output = sq(7, 8);
    spec.scenario.config.accumulator_overflow = OverflowMode::Wrap;
    spec.axis = SweepAxis::GuardBits;
    spec.first = 0;
    spec.last = 7;
    spec.step = 1;
    const auto result = fxp::analysis::run_sweep(spec);
    ASSERT_EQ(result.points.size(), 8U);
    EXPECT_GT(result.points.front().stats.accumulator_overflows, 0U);
    EXPECT_EQ(result.points.back().stats.accumulator_overflows, 0U);
    EXPECT_LT(result.points.front().metrics.snr_db, result.points.back().metrics.snr_db);
    EXPECT_TRUE(fxp::analysis::snr_slopes(result).empty());
}

TEST(Sweep, RejectsBadSpecs) {
    SweepSpec spec;
    spec.scenario = fir_scenario();
    spec.step = 0;
    EXPECT_THROW((void)fxp::analysis::run_sweep(spec), std::invalid_argument);
    spec.step = 1;
    spec.first = 10;
    spec.last = 8;
    EXPECT_THROW((void)fxp::analysis::run_sweep(spec), std::invalid_argument);
    spec.first = 8;
    spec.roundings.clear();
    EXPECT_THROW((void)fxp::analysis::run_sweep(spec), std::invalid_argument);
    spec.roundings = {RoundingMode::Truncate};
    spec.scenario.config.output = sq(10, 4);  // 15 bits: cannot shrink to 8
    EXPECT_THROW((void)fxp::analysis::run_sweep(spec), fxp::FormatError);
}

TEST(Sweep, AxisNamesRoundTrip) {
    EXPECT_EQ(fxp::analysis::parse_sweep_axis("bits"), SweepAxis::WordLength);
    EXPECT_EQ(fxp::analysis::parse_sweep_axis("GUARD"), SweepAxis::GuardBits);
    EXPECT_FALSE(fxp::analysis::parse_sweep_axis("depth").has_value());
}

TEST(Report, TableAndCsv) {
    SweepSpec spec;
    spec.scenario = fir_scenario();
    spec.first = 10;
    spec.last = 14;
    spec.step = 4;
    spec.overflows = {OverflowMode::Wrap, OverflowMode::Saturate};
    const auto result = fxp::analysis::run_sweep(spec);
    const std::string table = fxp::analysis::format_sweep_table(result);
    EXPECT_NE(table.find("snr dB"), std::string::npos);
    EXPECT_NE(table.find("sQ0.13"), std::string::npos);  // 14-bit input
    EXPECT_NE(table.find("float32 baseline"), std::string::npos);
    EXPECT_NE(table.find("dB/bit"), std::string::npos);

    std::ostringstream csv;
    fxp::analysis::write_sweep_csv(result, csv);
    const std::string text = csv.str();
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 5);  // header + 4 points
    EXPECT_EQ(text.rfind("bits,input,coeff,output", 0), 0U);
    EXPECT_EQ(fxp::analysis::format_db(std::numeric_limits<double>::infinity()), "inf");
    EXPECT_EQ(fxp::analysis::format_db(-std::numeric_limits<double>::infinity()), "-inf");
    EXPECT_EQ(fxp::analysis::format_db(12.345), "12.35");
}

}  // namespace
