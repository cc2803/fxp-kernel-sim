#include "fxp/analysis/sweep.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fxp::analysis {

namespace {

QFormat resize(QFormat f, int word_length) {
    const int sign = f.is_signed() ? 1 : 0;
    return QFormat(f.integer_bits(), word_length - sign - f.integer_bits(), f.signedness());
}

}  // namespace

std::string_view to_string(SweepAxis axis) noexcept {
    switch (axis) {
        case SweepAxis::WordLength:
            return "bits";
        case SweepAxis::GuardBits:
            return "guard";
    }
    return "unknown";
}

std::optional<SweepAxis> parse_sweep_axis(std::string_view text) {
    std::string name(text);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (name == "bits" || name == "word" || name == "word-length" || name == "width") {
        return SweepAxis::WordLength;
    }
    if (name == "guard" || name == "guard-bits") {
        return SweepAxis::GuardBits;
    }
    return std::nullopt;
}

kernels::KernelConfig with_word_length(const kernels::KernelConfig& base, int word_length) {
    kernels::KernelConfig cfg = base;
    try {
        cfg.input = resize(base.input, word_length);
        cfg.coeff = resize(base.coeff, word_length);
        cfg.output = resize(base.output, word_length);
    } catch (const FormatError& e) {
        throw FormatError("cannot build " + std::to_string(word_length) +
                          "-bit formats from in=" + base.input.to_string() +
                          " coeff=" + base.coeff.to_string() + " out=" + base.output.to_string() +
                          ": " + e.what());
    }
    return cfg;
}

SweepResult run_sweep(const SweepSpec& spec) {
    if (spec.step <= 0) {
        throw std::invalid_argument("sweep step must be positive");
    }
    if (spec.first > spec.last) {
        throw std::invalid_argument("sweep range is empty: first > last");
    }
    if (spec.roundings.empty() || spec.overflows.empty()) {
        throw std::invalid_argument("sweep needs at least one rounding and one overflow mode");
    }

    SweepResult result;
    result.spec = spec;
    const ScenarioData data = make_scenario_data(spec.scenario);

    for (int value = spec.first; value <= spec.last; value += spec.step) {
        kernels::KernelConfig shaped = spec.scenario.config;
        if (spec.axis == SweepAxis::WordLength) {
            shaped = with_word_length(shaped, value);
        } else {
            shaped.guard_bits = value;
        }
        for (const RoundingMode rounding : spec.roundings) {
            for (const OverflowMode overflow : spec.overflows) {
                ScenarioSpec point_spec = spec.scenario;
                point_spec.config = shaped;
                point_spec.config.rounding = rounding;
                point_spec.config.overflow = overflow;
                const ScenarioResult run = run_scenario(point_spec, data);
                result.float_baseline = run.float_metrics;
                result.points.push_back(SweepPoint{value, point_spec.config, run.metrics,
                                                   run.output.stats, run.input.overflows,
                                                   run.coeff.overflows});
            }
        }
    }
    return result;
}

std::vector<SnrSlope> snr_slopes(const SweepResult& result) {
    std::vector<SnrSlope> slopes;
    if (result.spec.axis != SweepAxis::WordLength) {
        return slopes;
    }
    for (const RoundingMode rounding : result.spec.roundings) {
        for (const OverflowMode overflow : result.spec.overflows) {
            double sx = 0.0;
            double sy = 0.0;
            double sxx = 0.0;
            double sxy = 0.0;
            std::size_t n = 0;
            for (const SweepPoint& p : result.points) {
                const bool clean = p.input_overflows == 0 && p.coeff_overflows == 0 &&
                                   p.stats.accumulator_overflows == 0 &&
                                   p.stats.output_overflows == 0;
                if (p.config.rounding != rounding || p.config.overflow != overflow || !clean ||
                    !std::isfinite(p.metrics.snr_db)) {
                    continue;
                }
                const auto x = static_cast<double>(p.axis_value);
                sx += x;
                sy += p.metrics.snr_db;
                sxx += x * x;
                sxy += x * p.metrics.snr_db;
                ++n;
            }
            if (n < 2) {
                continue;
            }
            const auto count = static_cast<double>(n);
            const double denom = count * sxx - sx * sx;
            if (denom == 0.0) {
                continue;
            }
            slopes.push_back(SnrSlope{rounding, overflow, (count * sxy - sx * sy) / denom, n});
        }
    }
    return slopes;
}

}  // namespace fxp::analysis
