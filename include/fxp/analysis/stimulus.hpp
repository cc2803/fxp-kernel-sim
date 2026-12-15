#pragma once

// Real-valued stimulus generation: input signals, FIR taps and weights.
//
// All generators are deterministic functions of their parameters and seed
// (see rng.hpp), so a sweep or a golden-vector set can be regenerated
// exactly from the parameters recorded in its manifest.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace fxp::analysis {

enum class StimulusKind : std::uint8_t {
    Uniform,   ///< i.i.d. uniform in [-amplitude, amplitude)
    Gaussian,  ///< i.i.d. normal with sigma = amplitude / 3 (unclipped)
    Sine,      ///< amplitude * sin(2*pi*frequency*n + phase)
    Chirp,     ///< linear sweep from 0 to `frequency` cycles/sample over the length
};

[[nodiscard]] std::string_view to_string(StimulusKind kind) noexcept;
[[nodiscard]] std::optional<StimulusKind> parse_stimulus_kind(std::string_view text);

struct StimulusSpec {
    StimulusKind kind = StimulusKind::Uniform;
    std::size_t length = 4096;
    double amplitude = 0.9;
    /// Cycles per sample: the tone frequency (Sine) or the end frequency (Chirp).
    double frequency = 0.0123;
    std::uint64_t seed = 1;
};

/// Generates the signal described by `spec`.
[[nodiscard]] std::vector<double> generate_signal(const StimulusSpec& spec);

/// Linear-phase low-pass FIR taps: a windowed sinc (Hamming window) with the
/// given cutoff in cycles/sample (0 < cutoff < 0.5), normalised to unity DC
/// gain. Throws std::invalid_argument for zero taps or an invalid cutoff.
[[nodiscard]] std::vector<double> lowpass_taps(std::size_t taps, double cutoff);

/// i.i.d. uniform weights in [-amplitude, amplitude).
[[nodiscard]] std::vector<double> random_weights(std::size_t count, double amplitude,
                                                 std::uint64_t seed);

}  // namespace fxp::analysis
