#pragma once

// Bit-accurate fixed-point kernels.
//
// Every kernel takes raw words already quantised into the formats named in
// the KernelConfig (input words in `config.input`, coefficients/weights in
// `config.coeff`) and returns raw words in `config.output`. The results are
// what an RTL implementation with the same formats and policies must produce
// bit for bit, so they are suitable as expected vectors in a testbench.

#include "fxp/arith.hpp"
#include "fxp/kernels/config.hpp"

#include <cstddef>
#include <span>

namespace fxp::kernels {

/// Running multiply-accumulate. One MAC unit consumes a[n] (input format) and
/// b[n] (coefficient format) per cycle, and its accumulator is read out
/// through the output stage every cycle:
///
///     acc[n] = acc[n-1] + a[n] * b[n],   y[n] = Q_out(acc[n])
///
/// Useful for watching accumulator growth and guard-bit overflow over time.
/// Throws std::invalid_argument when the spans differ in length.
[[nodiscard]] KernelOutput mac_stream(std::span<const raw_t> a, std::span<const raw_t> b,
                                      const KernelConfig& config);

/// Direct-form FIR filter with zero initial state, one output per input:
///
///     y[n] = Q_out( sum_{k=0}^{T-1} h[k] * x[n-k] ),   x[m] = 0 for m < 0
///
/// x is in the input format and h (the taps) in the coefficient format.
/// Each output is a fresh accumulation, so only the final rounding differs
/// from exact arithmetic unless the accumulator lacks guard bits.
/// Throws std::invalid_argument when there are no taps.
[[nodiscard]] KernelOutput fir(std::span<const raw_t> x, std::span<const raw_t> taps,
                               const KernelConfig& config);

/// Batched dot products, the inner loop of a fully connected layer:
///
///     y[r] = Q_out( sum_{c=0}^{C-1} W[r][c] * x[c] ),   r = 0..R-1
///
/// `weights` is row-major R x C in the coefficient format; x has C elements
/// in the input format. Throws std::invalid_argument on a shape mismatch.
[[nodiscard]] KernelOutput dot_rows(std::span<const raw_t> weights, std::size_t cols,
                                    std::span<const raw_t> x, const KernelConfig& config);

/// Clamp bounds of an activation, as real values (quantised into the input
/// format with the config's policies before use).
struct ActivationBounds {
    double lo = 0.0;
    double hi = 6.0;  ///< Default: ReLU6.
};

/// Clamped activation, applied element-wise:
///
///     y[n] = Q_out( clamp(x[n], lo, hi) )
///
/// The clamp is a pair of comparators on the input word; the output stage
/// then moves the value into the output format, rounding when it has fewer
/// fractional bits and overflowing when the clamp range exceeds its range.
/// Throws std::invalid_argument when lo > hi.
[[nodiscard]] KernelOutput clamped_activation(std::span<const raw_t> x, ActivationBounds bounds,
                                              const KernelConfig& config);

}  // namespace fxp::kernels
