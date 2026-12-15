#include "fxp/analysis/scenario.hpp"

#include "fxp/kernels/reference.hpp"

#include <span>
#include <stdexcept>

namespace fxp::analysis {

namespace {

using kernels::KernelKind;

/// Seed offsets keep the coefficient/weight streams independent of the signal.
constexpr std::uint64_t kCoeffSeedOffset = 0x5EED0001ULL;

template <typename T>
std::vector<T> run_reference(const ScenarioSpec& spec, std::span<const T> input,
                             std::span<const T> coeff, std::size_t cols) {
    switch (spec.kernel) {
        case KernelKind::Mac:
            return reference::mac_stream<T>(input, coeff);
        case KernelKind::Fir:
            return reference::fir<T>(input, coeff);
        case KernelKind::Dot:
            return reference::dot_rows<T>(coeff, cols, input);
        case KernelKind::Activation:
            return reference::clamped_activation<T>(input, static_cast<T>(spec.activation.lo),
                                                    static_cast<T>(spec.activation.hi));
    }
    throw std::invalid_argument("unknown kernel kind");
}

std::vector<float> narrow_to_float(const std::vector<double>& v) {
    std::vector<float> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        out[i] = static_cast<float>(v[i]);
    }
    return out;
}

std::vector<double> widen_to_double(const std::vector<float>& v) {
    std::vector<double> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        out[i] = static_cast<double>(v[i]);
    }
    return out;
}

}  // namespace

ScenarioData make_scenario_data(const ScenarioSpec& spec) {
    ScenarioData data;
    const std::uint64_t coeff_seed = spec.stimulus.seed + kCoeffSeedOffset;
    switch (spec.kernel) {
        case KernelKind::Mac:
            data.input = generate_signal(spec.stimulus);
            data.coeff = random_weights(data.input.size(), spec.weight_amplitude, coeff_seed);
            break;
        case KernelKind::Fir:
            data.input = generate_signal(spec.stimulus);
            data.coeff = lowpass_taps(spec.taps, spec.cutoff);
            break;
        case KernelKind::Dot: {
            if (spec.dot_length == 0 || spec.dot_rows == 0) {
                throw std::invalid_argument("dot scenario needs non-zero rows and length");
            }
            StimulusSpec x_spec = spec.stimulus;
            x_spec.length = spec.dot_length;
            data.input = generate_signal(x_spec);
            data.coeff =
                random_weights(spec.dot_rows * spec.dot_length, spec.weight_amplitude, coeff_seed);
            data.cols = spec.dot_length;
            break;
        }
        case KernelKind::Activation:
            data.input = generate_signal(spec.stimulus);
            break;
    }
    return data;
}

ScenarioResult run_scenario(const ScenarioSpec& spec, const ScenarioData& data) {
    const kernels::KernelConfig& cfg = spec.config;
    cfg.validate();

    ScenarioResult result;
    result.input = kernels::quantize_vector(data.input, cfg.input, cfg.rounding, cfg.overflow);
    result.coeff = kernels::quantize_vector(data.coeff, cfg.coeff, cfg.rounding, cfg.overflow);

    const std::span<const raw_t> x = result.input.raw;
    const std::span<const raw_t> h = result.coeff.raw;
    switch (spec.kernel) {
        case KernelKind::Mac:
            result.output = kernels::mac_stream(x, h, cfg);
            break;
        case KernelKind::Fir:
            result.output = kernels::fir(x, h, cfg);
            break;
        case KernelKind::Dot:
            result.output = kernels::dot_rows(h, data.cols, x, cfg);
            break;
        case KernelKind::Activation:
            result.output = kernels::clamped_activation(x, spec.activation, cfg);
            break;
    }
    result.output_real = kernels::dequantize_vector(result.output.raw, cfg.output);

    result.reference = run_reference<double>(spec, data.input, data.coeff, data.cols);
    const std::vector<float> input_f = narrow_to_float(data.input);
    const std::vector<float> coeff_f = narrow_to_float(data.coeff);
    result.reference_float =
        widen_to_double(run_reference<float>(spec, input_f, coeff_f, data.cols));

    result.metrics = compute_error_metrics(result.reference, result.output_real);
    result.float_metrics = compute_error_metrics(result.reference, result.reference_float);
    return result;
}

ScenarioResult run_scenario(const ScenarioSpec& spec) {
    return run_scenario(spec, make_scenario_data(spec));
}

}  // namespace fxp::analysis
