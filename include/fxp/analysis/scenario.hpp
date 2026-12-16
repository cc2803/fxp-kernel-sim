#pragma once

// A scenario is one complete experiment: generate real-valued stimuli,
// quantise them into the configured formats, run the bit-accurate kernel, run
// the floating-point references on the *unquantised* stimuli, and measure the
// difference. The error therefore covers the whole fixed-point design (input
// quantisation, coefficient quantisation, accumulator overflow and output
// rounding), which is what matters when choosing word lengths.
//
// Both the bit-width sweep and the golden-vector exporter are built on this,
// so the vectors exported for a configuration are exactly the ones its
// metrics describe.

#include "fxp/analysis/metrics.hpp"
#include "fxp/analysis/stimulus.hpp"
#include "fxp/kernels/config.hpp"
#include "fxp/kernels/kernels.hpp"

#include <cstddef>
#include <vector>

namespace fxp::analysis {

struct ScenarioSpec {
    kernels::KernelKind kernel = kernels::KernelKind::Fir;
    /// The input signal. For Dot the signal length is `dot_length`, not
    /// `stimulus.length`.
    StimulusSpec stimulus;
    /// FIR: number of taps and low-pass cutoff (cycles/sample).
    std::size_t taps = 32;
    double cutoff = 0.1;
    /// Dot: y = W x with W of dot_rows x dot_length.
    std::size_t dot_length = 64;
    std::size_t dot_rows = 256;
    /// Amplitude of Dot weights and of the MAC kernel's second operand stream.
    double weight_amplitude = 0.5;
    /// Activation clamp bounds (real values).
    kernels::ActivationBounds activation{0.0, 0.5};
    kernels::KernelConfig config;
};

/// Real-valued stimuli of a scenario.
struct ScenarioData {
    /// x for FIR/Dot/Activation, operand a for MAC.
    std::vector<double> input;
    /// FIR taps, row-major Dot weights, or MAC operand b; empty for Activation.
    std::vector<double> coeff;
    /// Dot: number of columns of the weight matrix.
    std::size_t cols = 0;
};

struct ScenarioResult {
    kernels::QuantizedVector input;
    kernels::QuantizedVector coeff;
    kernels::KernelOutput output;
    /// Real value of each fixed-point output word.
    std::vector<double> output_real;
    /// Double-precision reference on unquantised stimuli (ground truth).
    std::vector<double> reference;
    /// Single-precision reference on the same stimuli, widened to double.
    std::vector<double> reference_float;
    /// Fixed-point output vs. ground truth.
    ErrorMetrics metrics;
    /// float32 implementation vs. ground truth (a baseline).
    ErrorMetrics float_metrics;
};

/// Deterministically generates the stimuli for `spec`.
[[nodiscard]] ScenarioData make_scenario_data(const ScenarioSpec& spec);

/// Runs the scenario on the given stimuli (generate them once and reuse them
/// across a sweep so every point sees identical data).
[[nodiscard]] ScenarioResult run_scenario(const ScenarioSpec& spec, const ScenarioData& data);

/// Convenience: make_scenario_data + run_scenario.
[[nodiscard]] ScenarioResult run_scenario(const ScenarioSpec& spec);

}  // namespace fxp::analysis
