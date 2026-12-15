#pragma once

// Human-readable and machine-readable sweep reports.

#include "fxp/analysis/metrics.hpp"
#include "fxp/analysis/sweep.hpp"

#include <ostream>
#include <string>

namespace fxp::analysis {

/// Fixed-width text table: one row per sweep point, followed by the float32
/// baseline and, for word-length sweeps, the fitted SNR slope per series.
[[nodiscard]] std::string format_sweep_table(const SweepResult& result);

/// CSV with a header row; one row per sweep point. Non-finite SNR values are
/// written as "inf" / "-inf".
void write_sweep_csv(const SweepResult& result, std::ostream& out);

/// Formats a value in dB, using "inf" / "-inf" for non-finite values.
[[nodiscard]] std::string format_db(double db);

/// One-paragraph description of an ErrorMetrics value.
[[nodiscard]] std::string describe_metrics(const ErrorMetrics& m);

}  // namespace fxp::analysis
