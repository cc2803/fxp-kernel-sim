#pragma once

// Error metrics of a fixed-point result against a reference.
//
// With e[n] = actual[n] - reference[n]:
//
//   MSE        mean(e^2): quantisation noise power
//   max error  max |e|: the worst case, what a testbench tolerance must cover
//   mean error mean(e): bias, e.g. the DC offset left by truncation
//   SNR        10*log10( sum(ref^2) / sum(e^2) ) in dB (often called SQNR
//              when the noise is quantisation noise)
//   ENOB       (SNR - 1.76) / 6.02: effective number of bits, the word length
//              of an ideal quantiser of a full-scale sine with the same SNR
//
// The rule of thumb behind ENOB: each extra fractional bit halves the LSB,
// cutting noise power by 4x, so SNR improves by ~6.02 dB per bit until the
// result is limited by something else (overflow, coefficient quantisation, or
// the reference itself).

#include <cstddef>
#include <span>

namespace fxp::analysis {

struct ErrorMetrics {
    std::size_t count = 0;
    double mse = 0.0;
    double rmse = 0.0;
    double max_abs_error = 0.0;
    double mean_error = 0.0;
    double signal_power = 0.0;
    /// +inf when the error is exactly zero; -inf when the reference is all zeros
    /// but the error is not.
    double snr_db = 0.0;
    double enob = 0.0;
};

/// Computes the metrics; throws std::invalid_argument when lengths differ.
/// Empty inputs give count == 0 and all-zero metrics.
[[nodiscard]] ErrorMetrics compute_error_metrics(std::span<const double> reference,
                                                 std::span<const double> actual);

}  // namespace fxp::analysis
