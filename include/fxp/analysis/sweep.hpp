#pragma once

// Bit-width and guard-bit sweeps.
//
// A word-length sweep re-runs one scenario with every format widened or
// narrowed to W bits while keeping its integer bits (and so its range)
// fixed: only the fractional bits change. That isolates resolution from
// range. Each point is repeated for every requested rounding and overflow
// mode, so the effect of the policy choice is visible next to the effect of
// the word length.
//
// A guard-bit sweep keeps the formats fixed and varies the accumulator's
// guard bits, showing where accumulator overflow starts to dominate the error.
//
// All points of a sweep share the same real-valued stimuli.

#include "fxp/analysis/metrics.hpp"
#include "fxp/analysis/scenario.hpp"
#include "fxp/kernels/config.hpp"
#include "fxp/policies.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace fxp::analysis {

enum class SweepAxis : std::uint8_t {
    WordLength,  ///< Vary the word length W of input, coefficient and output.
    GuardBits,   ///< Vary the accumulator guard bits.
};

[[nodiscard]] std::string_view to_string(SweepAxis axis) noexcept;
[[nodiscard]] std::optional<SweepAxis> parse_sweep_axis(std::string_view text);

struct SweepSpec {
    /// Base scenario. For a word-length sweep the integer bits and signedness
    /// of its input, coefficient and output formats are kept.
    ScenarioSpec scenario;
    SweepAxis axis = SweepAxis::WordLength;
    int first = 8;
    int last = 24;
    int step = 2;
    std::vector<RoundingMode> roundings = {RoundingMode::RoundNearestEven};
    std::vector<OverflowMode> overflows = {OverflowMode::Saturate};
};

struct SweepPoint {
    /// Word length or guard bits, depending on the axis.
    int axis_value = 0;
    kernels::KernelConfig config;
    ErrorMetrics metrics;
    kernels::KernelStats stats;
    std::uint64_t input_overflows = 0;
    std::uint64_t coeff_overflows = 0;
};

/// Least-squares SNR slope (dB per bit) of one (rounding, overflow) series.
struct SnrSlope {
    RoundingMode rounding = RoundingMode::RoundNearestEven;
    OverflowMode overflow = OverflowMode::Saturate;
    double db_per_bit = 0.0;
    std::size_t points_used = 0;
};

struct SweepResult {
    SweepSpec spec;
    std::vector<SweepPoint> points;
    /// float32 reference vs. double ground truth on the same stimuli.
    ErrorMetrics float_baseline;
};

/// Returns `base` with each format resized to `word_length` bits, keeping
/// integer bits and signedness. Throws FormatError when a format cannot be
/// realised (for example fewer bits than its integer part needs).
[[nodiscard]] kernels::KernelConfig with_word_length(const kernels::KernelConfig& base,
                                                     int word_length);

/// Runs the sweep. Throws std::invalid_argument for an empty or inverted
/// range, a non-positive step or an empty policy list.
[[nodiscard]] SweepResult run_sweep(const SweepSpec& spec);

/// SNR slope per (rounding, overflow) series of a word-length sweep, fitted
/// over the points with finite SNR and no overflow of any kind. These are
/// the points where noise is pure quantisation noise; theory predicts
/// ~6.02 dB/bit. Series with fewer than two such points are omitted.
[[nodiscard]] std::vector<SnrSlope> snr_slopes(const SweepResult& result);

}  // namespace fxp::analysis
