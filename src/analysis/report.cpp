#include "fxp/analysis/report.hpp"

#include "fxp/policies.hpp"

#include <cmath>
#include <format>
#include <sstream>
#include <string>

namespace fxp::analysis {

std::string format_db(double db) {
    if (std::isinf(db)) {
        return db > 0 ? "inf" : "-inf";
    }
    return std::format("{:.2f}", db);
}

std::string describe_metrics(const ErrorMetrics& m) {
    return std::format("n={} mse={:.3e} rmse={:.3e} max|err|={:.3e} mean={:+.3e} snr={} dB enob={}",
                       m.count, m.mse, m.rmse, m.max_abs_error, m.mean_error, format_db(m.snr_db),
                       std::isfinite(m.enob) ? std::format("{:.2f}", m.enob) : "inf");
}

std::string format_sweep_table(const SweepResult& result) {
    std::ostringstream out;
    const bool word_axis = result.spec.axis == SweepAxis::WordLength;
    const ScenarioSpec& sc = result.spec.scenario;

    out << "kernel=" << kernels::to_string(sc.kernel)
        << " stimulus=" << to_string(sc.stimulus.kind) << " seed=" << sc.stimulus.seed
        << " acc-ovf=" << fxp::to_string(sc.config.accumulator_overflow) << "\n";

    out << std::format("{:>5} {:>9} {:>9} {:>9} {:>5} {:>4} {:>8} {:>10} {:>10} {:>10} {:>8} {:>6} "
                       "{:>7} {:>7} {:>7}\n",
                       word_axis ? "bits" : "guard", "input", "coeff", "output", "round", "ovf",
                       "acc", "mse", "max|err|", "mean err", "snr dB", "enob", "in-ovf", "acc-ovf",
                       "out-ovf");
    out << std::string(130, '-') << "\n";

    for (const SweepPoint& p : result.points) {
        const std::string enob =
            std::isfinite(p.metrics.enob) ? std::format("{:.2f}", p.metrics.enob) : "inf";
        out << std::format(
            "{:>5} {:>9} {:>9} {:>9} {:>5} {:>4} {:>8} {:>10.3e} {:>10.3e} {:>+10.2e} {:>8} {:>6} "
            "{:>7} {:>7} {:>7}\n",
            p.axis_value, p.config.input.to_string(), p.config.coeff.to_string(),
            p.config.output.to_string(), fxp::to_string(p.config.rounding),
            fxp::to_string(p.config.overflow), p.config.accumulator_format().to_string(),
            p.metrics.mse, p.metrics.max_abs_error, p.metrics.mean_error,
            format_db(p.metrics.snr_db), enob, p.input_overflows + p.coeff_overflows,
            p.stats.accumulator_overflows, p.stats.output_overflows);
    }

    out << "\nfloat32 baseline: snr " << format_db(result.float_baseline.snr_db) << " dB, max|err| "
        << std::format("{:.3e}", result.float_baseline.max_abs_error) << "\n";
    if (word_axis) {
        for (const SnrSlope& s : snr_slopes(result)) {
            out << std::format("snr slope [{}/{}]: {:.2f} dB/bit over {} overflow-free points\n",
                               fxp::to_string(s.rounding), fxp::to_string(s.overflow),
                               s.db_per_bit, s.points_used);
        }
    }
    return out.str();
}

void write_sweep_csv(const SweepResult& result, std::ostream& out) {
    out << to_string(result.spec.axis)
        << ",input,coeff,output,accumulator,rounding,overflow,acc_overflow_mode,count,mse,rmse,"
           "max_abs_error,mean_error,snr_db,enob,input_overflows,coeff_overflows,"
           "accumulator_overflows,output_overflows,mac_operations\n";
    for (const SweepPoint& p : result.points) {
        out << std::format("{},{},{},{},{},{},{},{},{},{:.9e},{:.9e},{:.9e},{:.9e},{},{},{},{},{},{},{}\n",
                           p.axis_value, p.config.input.to_string(), p.config.coeff.to_string(),
                           p.config.output.to_string(), p.config.accumulator_format().to_string(),
                           fxp::to_string(p.config.rounding), fxp::to_string(p.config.overflow),
                           fxp::to_string(p.config.accumulator_overflow), p.metrics.count,
                           p.metrics.mse, p.metrics.rmse, p.metrics.max_abs_error,
                           p.metrics.mean_error, format_db(p.metrics.snr_db),
                           std::isfinite(p.metrics.enob) ? std::format("{:.4f}", p.metrics.enob)
                                                         : std::string("inf"),
                           p.input_overflows, p.coeff_overflows, p.stats.accumulator_overflows,
                           p.stats.output_overflows, p.stats.mac_operations);
    }
}

}  // namespace fxp::analysis
