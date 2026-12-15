#include "fxp/analysis/metrics.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace fxp::analysis {

ErrorMetrics compute_error_metrics(std::span<const double> reference,
                                   std::span<const double> actual) {
    if (reference.size() != actual.size()) {
        throw std::invalid_argument("compute_error_metrics: length mismatch");
    }
    ErrorMetrics m;
    m.count = reference.size();
    if (m.count == 0) {
        return m;
    }
    double noise_energy = 0.0;
    double signal_energy = 0.0;
    double error_sum = 0.0;
    for (std::size_t i = 0; i < m.count; ++i) {
        const double e = actual[i] - reference[i];
        noise_energy += e * e;
        signal_energy += reference[i] * reference[i];
        error_sum += e;
        m.max_abs_error = std::fmax(m.max_abs_error, std::fabs(e));
    }
    const auto n = static_cast<double>(m.count);
    m.mse = noise_energy / n;
    m.rmse = std::sqrt(m.mse);
    m.mean_error = error_sum / n;
    m.signal_power = signal_energy / n;
    constexpr double kInf = std::numeric_limits<double>::infinity();
    if (noise_energy == 0.0) {
        m.snr_db = kInf;
    } else if (signal_energy == 0.0) {
        m.snr_db = -kInf;
    } else {
        m.snr_db = 10.0 * std::log10(signal_energy / noise_energy);
    }
    m.enob = (m.snr_db - 1.76) / 6.02;
    return m;
}

}  // namespace fxp::analysis
