#include "fxp/kernels/config.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace fxp::kernels {

std::string_view to_string(KernelKind kind) noexcept {
    switch (kind) {
        case KernelKind::Mac:
            return "mac";
        case KernelKind::Fir:
            return "fir";
        case KernelKind::Dot:
            return "dot";
        case KernelKind::Activation:
            return "act";
    }
    return "unknown";
}

std::optional<KernelKind> parse_kernel_kind(std::string_view text) {
    std::string name(text);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (name == "mac") {
        return KernelKind::Mac;
    }
    if (name == "fir") {
        return KernelKind::Fir;
    }
    if (name == "dot" || name == "matvec" || name == "dot-product") {
        return KernelKind::Dot;
    }
    if (name == "act" || name == "activation" || name == "clamp" || name == "relu6") {
        return KernelKind::Activation;
    }
    return std::nullopt;
}

QFormat KernelConfig::accumulator_format() const {
    return Accumulator::format_for(input, coeff, guard_bits);
}

void KernelConfig::validate() const {
    if (guard_bits < 0) {
        throw FormatError("guard bits must be non-negative");
    }
    try {
        (void)accumulator_format();
    } catch (const FormatError& e) {
        throw FormatError("accumulator for " + input.to_string() + " x " + coeff.to_string() +
                          " with " + std::to_string(guard_bits) +
                          " guard bits does not fit a 64-bit register: " + e.what());
    }
}

std::string KernelConfig::describe() const {
    std::string out = "in=" + input.to_string() + " coeff=" + coeff.to_string() +
                      " out=" + output.to_string() + " guard=" + std::to_string(guard_bits) +
                      " round=" + std::string(fxp::to_string(rounding)) +
                      " ovf=" + std::string(fxp::to_string(overflow)) +
                      " acc-ovf=" + std::string(fxp::to_string(accumulator_overflow));
    return out;
}

KernelStats& KernelStats::operator+=(const KernelStats& other) noexcept {
    mac_operations += other.mac_operations;
    accumulator_overflows += other.accumulator_overflows;
    output_overflows += other.output_overflows;
    return *this;
}

QuantizedVector quantize_vector(std::span<const double> values, QFormat fmt,
                                RoundingMode rounding, OverflowMode overflow) {
    QuantizedVector out{std::vector<raw_t>(values.size()), fmt, 0};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const Quantized q = quantize(values[i], fmt, rounding, overflow);
        out.raw[i] = q.raw;
        if (q.overflow) {
            ++out.overflows;
        }
    }
    return out;
}

std::vector<double> dequantize_vector(std::span<const raw_t> raw, QFormat fmt) {
    std::vector<double> out(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        out[i] = to_double(raw[i], fmt);
    }
    return out;
}

}  // namespace fxp::kernels
