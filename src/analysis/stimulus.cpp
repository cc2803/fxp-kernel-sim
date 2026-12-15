#include "fxp/analysis/stimulus.hpp"

#include "fxp/analysis/rng.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

namespace fxp::analysis {

std::string_view to_string(StimulusKind kind) noexcept {
    switch (kind) {
        case StimulusKind::Uniform:
            return "uniform";
        case StimulusKind::Gaussian:
            return "gaussian";
        case StimulusKind::Sine:
            return "sine";
        case StimulusKind::Chirp:
            return "chirp";
    }
    return "unknown";
}

std::optional<StimulusKind> parse_stimulus_kind(std::string_view text) {
    std::string name(text);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (name == "uniform" || name == "random") {
        return StimulusKind::Uniform;
    }
    if (name == "gaussian" || name == "normal") {
        return StimulusKind::Gaussian;
    }
    if (name == "sine" || name == "sin" || name == "tone") {
        return StimulusKind::Sine;
    }
    if (name == "chirp" || name == "sweep") {
        return StimulusKind::Chirp;
    }
    return std::nullopt;
}

std::vector<double> generate_signal(const StimulusSpec& spec) {
    std::vector<double> out(spec.length);
    Xoshiro256 rng(spec.seed);
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    switch (spec.kind) {
        case StimulusKind::Uniform:
            for (double& v : out) {
                v = rng.uniform(-spec.amplitude, spec.amplitude);
            }
            break;
        case StimulusKind::Gaussian:
            for (double& v : out) {
                v = rng.normal() * (spec.amplitude / 3.0);
            }
            break;
        case StimulusKind::Sine: {
            // A seeded random phase keeps different seeds distinct.
            const double phase = rng.uniform(0.0, kTwoPi);
            for (std::size_t n = 0; n < out.size(); ++n) {
                out[n] = spec.amplitude *
                         std::sin(kTwoPi * spec.frequency * static_cast<double>(n) + phase);
            }
            break;
        }
        case StimulusKind::Chirp: {
            // Instantaneous frequency f(n) = frequency * n / N, so the phase is
            // the integral 2*pi * frequency * n^2 / (2N).
            const double length = spec.length > 0 ? static_cast<double>(spec.length) : 1.0;
            for (std::size_t n = 0; n < out.size(); ++n) {
                const auto t = static_cast<double>(n);
                out[n] = spec.amplitude * std::sin(kTwoPi * spec.frequency * t * t / (2.0 * length));
            }
            break;
        }
    }
    return out;
}

std::vector<double> lowpass_taps(std::size_t taps, double cutoff) {
    if (taps == 0) {
        throw std::invalid_argument("lowpass_taps: at least one tap is required");
    }
    if (!(cutoff > 0.0 && cutoff < 0.5)) {
        throw std::invalid_argument("lowpass_taps: cutoff must be in (0, 0.5) cycles/sample");
    }
    std::vector<double> h(taps);
    const double centre = static_cast<double>(taps - 1) / 2.0;
    constexpr double kPi = std::numbers::pi;
    double sum = 0.0;
    for (std::size_t k = 0; k < taps; ++k) {
        const double m = static_cast<double>(k) - centre;
        const double sinc = (m == 0.0) ? 2.0 * cutoff : std::sin(2.0 * kPi * cutoff * m) / (kPi * m);
        const double window =
            taps == 1 ? 1.0
                      : 0.54 - 0.46 * std::cos(2.0 * kPi * static_cast<double>(k) /
                                               static_cast<double>(taps - 1));
        h[k] = sinc * window;
        sum += h[k];
    }
    for (double& v : h) {
        v /= sum;
    }
    return h;
}

std::vector<double> random_weights(std::size_t count, double amplitude, std::uint64_t seed) {
    std::vector<double> out(count);
    Xoshiro256 rng(seed);
    for (double& v : out) {
        v = rng.uniform(-amplitude, amplitude);
    }
    return out;
}

}  // namespace fxp::analysis
