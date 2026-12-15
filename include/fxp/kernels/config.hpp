#pragma once

// Configuration and result types shared by every fixed-point kernel.
//
// A kernel datapath has three quantisation points, each with its own format:
//
//     x (input)  ──┐
//                  ├─► multiplier ─► accumulator (+ guard bits) ─► round/fit ─► y (output)
//     h (coeff)  ──┘      exact          exact unless it overflows     explicit policy
//
// The multiplier and accumulator are exact by construction (the accumulator
// is the full product format plus `guard_bits`). The only deliberate loss
// of precision is the output stage, controlled by `rounding` and `overflow`.
// The same rounding/overflow pair is used when real-valued stimuli are
// quantised into the input and coefficient formats.

#include "fxp/accumulator.hpp"
#include "fxp/arith.hpp"
#include "fxp/policies.hpp"
#include "fxp/qformat.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fxp::kernels {

enum class KernelKind : std::uint8_t {
    Mac,         ///< Running multiply-accumulate: y[n] = sum_{k<=n} a[k] * b[k]
    Fir,         ///< Direct-form FIR filter: y[n] = sum_k h[k] * x[n-k]
    Dot,         ///< Batched dot products (matrix-vector): y[r] = sum_c W[r][c] * x[c]
    Activation,  ///< Clamped activation: y = clamp(x, lo, hi), e.g. ReLU6
};

[[nodiscard]] std::string_view to_string(KernelKind kind) noexcept;
[[nodiscard]] std::optional<KernelKind> parse_kernel_kind(std::string_view text);

struct KernelConfig {
    QFormat input = sq(0, 15);
    QFormat coeff = sq(0, 15);
    QFormat output = sq(0, 15);
    /// Extra integer bits on top of the full product width.
    int guard_bits = 4;
    /// Rounding at the output stage and when quantising real stimuli.
    RoundingMode rounding = RoundingMode::RoundNearestEven;
    /// Overflow handling at the output stage and when quantising real stimuli.
    OverflowMode overflow = OverflowMode::Saturate;
    /// Overflow handling inside the accumulator (hardware adders usually wrap).
    OverflowMode accumulator_overflow = OverflowMode::Wrap;

    /// Full product format of input x coeff plus guard bits. Throws
    /// FormatError when that exceeds the 64-bit register limit.
    [[nodiscard]] QFormat accumulator_format() const;

    /// Throws FormatError when the configuration cannot be realised.
    void validate() const;

    /// One-line human-readable summary.
    [[nodiscard]] std::string describe() const;
};

struct KernelStats {
    std::uint64_t mac_operations = 0;
    std::uint64_t accumulator_overflows = 0;
    std::uint64_t output_overflows = 0;

    KernelStats& operator+=(const KernelStats& other) noexcept;
    friend bool operator==(const KernelStats&, const KernelStats&) noexcept = default;
};

/// Raw output words of a kernel, their format, and what happened on the way.
struct KernelOutput {
    std::vector<raw_t> raw;
    QFormat format;
    KernelStats stats;
};

/// A vector of words quantised from real values, with its overflow count.
struct QuantizedVector {
    std::vector<raw_t> raw;
    QFormat format;
    std::uint64_t overflows = 0;
};

/// Quantises every element of `values` into `fmt`.
[[nodiscard]] QuantizedVector quantize_vector(std::span<const double> values, QFormat fmt,
                                              RoundingMode rounding, OverflowMode overflow);

/// Real values of raw words in `fmt`.
[[nodiscard]] std::vector<double> dequantize_vector(std::span<const raw_t> raw, QFormat fmt);

}  // namespace fxp::kernels
