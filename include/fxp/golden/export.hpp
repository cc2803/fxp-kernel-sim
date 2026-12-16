#pragma once

// Golden vector sets for hardware testbenches.
//
// A golden set is everything a testbench needs to check an RTL
// implementation of a kernel against this model, bit for bit:
//
//   <prefix>_input.<ext>     stimulus words, in the input format
//   <prefix>_coeff.<ext>     taps / weights / second operand (not for activation)
//   <prefix>_expected.<ext>  bit-exact expected output words
//   <prefix>_manifest.json   formats, policies, stimulus parameters, seed,
//                            overflow counts and accuracy metrics
//   <prefix>_params.svh      SystemVerilog localparams: widths, depths, file
//                            names, ready to `include in a testbench
//
// The expected words are the fixed-point model's output, not the real-valued
// reference: an RTL design with the same formats and policies must match them
// exactly, with zero tolerance. The csv form of the expected vector also
// carries the double-precision reference and the error per sample, for
// analysis.

#include "fxp/analysis/scenario.hpp"
#include "fxp/golden/vector_io.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace fxp::golden {

struct ExportOptions {
    std::filesystem::path directory = ".";
    /// File name prefix and SystemVerilog identifier prefix: a letter
    /// followed by letters, digits or underscores.
    std::string prefix = "golden";
    std::vector<VectorFormat> formats = {VectorFormat::Hex, VectorFormat::Bin, VectorFormat::Csv};
    bool write_sv_header = true;
};

struct ExportedFile {
    std::string role;  ///< "input", "coeff" or "expected"
    VectorFormat format = VectorFormat::Hex;
    std::filesystem::path path;
    std::size_t words = 0;
};

struct ExportSummary {
    std::vector<ExportedFile> vectors;
    std::filesystem::path manifest;
    /// Empty when ExportOptions::write_sv_header is false.
    std::filesystem::path sv_header;
};

/// Writes the golden set for a scenario that has already been run. Creates
/// the directory if needed. Throws std::invalid_argument for a bad prefix or
/// an empty format list, and std::runtime_error when a file cannot be written.
ExportSummary export_golden(const analysis::ScenarioSpec& spec,
                            const analysis::ScenarioResult& result, const ExportOptions& options);

/// The manifest document (JSON) for a scenario and the files it lists.
[[nodiscard]] std::string manifest_json(const analysis::ScenarioSpec& spec,
                                        const analysis::ScenarioResult& result,
                                        const std::vector<ExportedFile>& files);

/// The SystemVerilog parameter header for a scenario.
[[nodiscard]] std::string sv_header(const analysis::ScenarioSpec& spec,
                                    const analysis::ScenarioResult& result,
                                    const ExportOptions& options);

/// True when `prefix` is usable as both a file prefix and an identifier.
[[nodiscard]] bool is_valid_prefix(const std::string& prefix) noexcept;

}  // namespace fxp::golden
