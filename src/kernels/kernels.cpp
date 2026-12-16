#include "fxp/kernels/kernels.hpp"

#include "fxp/accumulator.hpp"

#include <algorithm>
#include <stdexcept>

namespace fxp::kernels {

namespace {

/// Reads the accumulator through the output stage and records the result.
void emit(const Accumulator& acc, const KernelConfig& config, KernelOutput& out, std::size_t n) {
    const Quantized q = acc.read(config.output, config.rounding, config.overflow);
    out.raw[n] = q.raw;
    if (q.overflow) {
        ++out.stats.output_overflows;
    }
}

KernelOutput make_output(std::size_t length, const KernelConfig& config) {
    config.validate();
    return KernelOutput{std::vector<raw_t>(length), config.output, KernelStats{}};
}

}  // namespace

KernelOutput mac_stream(std::span<const raw_t> a, std::span<const raw_t> b,
                        const KernelConfig& config) {
    if (a.size() != b.size()) {
        throw std::invalid_argument("mac_stream: operand lengths differ");
    }
    KernelOutput out = make_output(a.size(), config);
    Accumulator acc(config.accumulator_format(), config.accumulator_overflow);
    for (std::size_t n = 0; n < a.size(); ++n) {
        acc.mac(a[n], config.input, b[n], config.coeff);
        emit(acc, config, out, n);
    }
    out.stats.mac_operations = acc.operation_count();
    out.stats.accumulator_overflows = acc.overflow_count();
    return out;
}

KernelOutput fir(std::span<const raw_t> x, std::span<const raw_t> taps,
                 const KernelConfig& config) {
    if (taps.empty()) {
        throw std::invalid_argument("fir: at least one tap is required");
    }
    KernelOutput out = make_output(x.size(), config);
    Accumulator acc(config.accumulator_format(), config.accumulator_overflow);
    for (std::size_t n = 0; n < x.size(); ++n) {
        acc.reset();
        const std::size_t count = std::min(taps.size(), n + 1);
        for (std::size_t k = 0; k < count; ++k) {
            acc.mac(taps[k], config.coeff, x[n - k], config.input);
        }
        emit(acc, config, out, n);
        out.stats.mac_operations += acc.operation_count();
        out.stats.accumulator_overflows += acc.overflow_count();
    }
    return out;
}

KernelOutput dot_rows(std::span<const raw_t> weights, std::size_t cols, std::span<const raw_t> x,
                      const KernelConfig& config) {
    if (cols == 0 || x.size() != cols || weights.size() % cols != 0) {
        throw std::invalid_argument(
            "dot_rows: weights must be rows x cols and x must have cols elements");
    }
    const std::size_t rows = weights.size() / cols;
    KernelOutput out = make_output(rows, config);
    Accumulator acc(config.accumulator_format(), config.accumulator_overflow);
    for (std::size_t r = 0; r < rows; ++r) {
        acc.reset();
        for (std::size_t c = 0; c < cols; ++c) {
            acc.mac(weights[r * cols + c], config.coeff, x[c], config.input);
        }
        emit(acc, config, out, r);
        out.stats.mac_operations += acc.operation_count();
        out.stats.accumulator_overflows += acc.overflow_count();
    }
    return out;
}

KernelOutput clamped_activation(std::span<const raw_t> x, ActivationBounds bounds,
                                const KernelConfig& config) {
    if (bounds.lo > bounds.hi) {
        throw std::invalid_argument("clamped_activation: lo must not exceed hi");
    }
    KernelOutput out = make_output(x.size(), config);
    // The bounds become constants in the input format; bounds outside the
    // input range are pinned to it (a comparator cannot exceed its width).
    const raw_t lo = quantize(bounds.lo, config.input, config.rounding, OverflowMode::Saturate).raw;
    const raw_t hi = quantize(bounds.hi, config.input, config.rounding, OverflowMode::Saturate).raw;
    for (std::size_t n = 0; n < x.size(); ++n) {
        const raw_t clamped = clamp_raw(x[n], lo, hi);
        const Quantized q =
            requantize(clamped, config.input, config.output, config.rounding, config.overflow);
        out.raw[n] = q.raw;
        if (q.overflow) {
            ++out.stats.output_overflows;
        }
    }
    return out;
}

}  // namespace fxp::kernels
