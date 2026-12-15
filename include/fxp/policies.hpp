#pragma once

// Rounding and overflow policies.
//
// Rounding happens whenever fractional bits are discarded, i.e. when a value
// moves to a format with fewer fractional bits (a product being narrowed back
// to the operand width, an accumulator being written out). Each mode trades
// hardware cost against bias, where bias is the average error it introduces.
// Let `d` be the discarded bits interpreted as a fraction of one output LSB,
// so 0 <= d < 1:
//
//   Truncate          Drop the low bits. In two's complement this is floor()
//                     (round toward -inf) for both signs. Free in hardware (it
//                     is just wiring), but the error is always <= 0: on
//                     uniformly distributed inputs the mean error is -LSB/2
//                     (shrinking toward -LSB/2 * (1 - 2^-k) for k dropped bits),
//                     a DC offset that accumulates through a filter.
//
//   RoundTowardZero   Truncate the magnitude (sign-magnitude truncation).
//                     Positive values round down and negative values round up,
//                     so the bias cancels for zero-mean signals, but the error
//                     correlates with the sign and adds a small dead zone
//                     around 0. Needs a sign-conditioned +1.
//
//   RoundHalfUp       Add half an LSB, then truncate (floor(x + 1/2)). The most
//                     common cheap "round to nearest": one adder. Ties (d == 1/2)
//                     always go up, which leaves a small positive bias of
//                     +LSB/2^(k+1) for k dropped bits.
//
//   RoundNearestEven  Round to nearest; on an exact tie pick the even
//                     neighbour (convergent rounding, the IEEE-754 default).
//                     Ties split evenly up and down, so the rounding is
//                     unbiased. Needs a sticky OR over the dropped bits plus
//                     the LSB.
//
// Overflow happens when a result's integer part does not fit the destination:
//
//   Wrap              Keep the low W bits (modular, two's-complement wrap).
//                     This is what a plain adder does at no cost. A large
//                     positive value becomes a large negative one, which is
//                     catastrophic for a signal. It has one useful property:
//                     intermediate wraps cancel out, so if the final result of
//                     a chain of additions fits, it is correct even if partial
//                     sums wrapped.
//
//   Saturate          Clamp to [min, max]. Costs an overflow detector and a
//                     multiplexer, but turns a sign-flipping error into a
//                     bounded clipping error, the usual choice for DSP and ML
//                     output stages.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace fxp {

enum class RoundingMode : std::uint8_t {
    Truncate,
    RoundTowardZero,
    RoundHalfUp,
    RoundNearestEven,
};

enum class OverflowMode : std::uint8_t {
    Wrap,
    Saturate,
};

inline constexpr std::array<RoundingMode, 4> kAllRoundingModes = {
    RoundingMode::Truncate,
    RoundingMode::RoundTowardZero,
    RoundingMode::RoundHalfUp,
    RoundingMode::RoundNearestEven,
};

inline constexpr std::array<OverflowMode, 2> kAllOverflowModes = {
    OverflowMode::Wrap,
    OverflowMode::Saturate,
};

/// Short canonical names: "trunc", "rtz", "rhu", "rne".
[[nodiscard]] std::string_view to_string(RoundingMode mode) noexcept;
/// Short canonical names: "wrap", "sat".
[[nodiscard]] std::string_view to_string(OverflowMode mode) noexcept;

/// Accepts the canonical names plus common aliases (case-insensitive), e.g.
/// "truncate", "floor", "round-toward-zero", "half-up", "nearest-even",
/// "convergent". Returns std::nullopt for unknown names.
[[nodiscard]] std::optional<RoundingMode> parse_rounding_mode(std::string_view text);
/// Accepts "wrap"/"wraparound"/"modular" and "sat"/"saturate"/"clamp".
[[nodiscard]] std::optional<OverflowMode> parse_overflow_mode(std::string_view text);

}  // namespace fxp
