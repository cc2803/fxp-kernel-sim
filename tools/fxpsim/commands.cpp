#include "commands.hpp"

#include "cli.hpp"
#include "fxp/analysis/report.hpp"
#include "fxp/analysis/scenario.hpp"
#include "fxp/analysis/sweep.hpp"
#include "fxp/arith.hpp"
#include "fxp/golden/export.hpp"
#include "fxp/golden/vector_io.hpp"
#include "fxp/golden/verify.hpp"
#include "fxp/qformat.hpp"
#include "fxp/version.hpp"

#include <cmath>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace fxpsim {

namespace {

using fxp::OverflowMode;
using fxp::QFormat;
using fxp::RoundingMode;
using fxp::analysis::ScenarioSpec;
using fxp::kernels::KernelKind;

const std::vector<std::string> kFlags = {"help", "version", "no-svh"};

const std::vector<std::string> kScenarioOptions = {
    "kernel",   "input",  "coeff",  "output", "guard",     "rounding", "overflow",
    "acc-overflow", "stimulus", "length", "amplitude", "frequency", "seed", "taps",
    "cutoff",   "rows",   "cols",   "weight-amplitude", "clamp", "help"};

std::vector<std::string> with(std::vector<std::string> base,
                              std::initializer_list<const char*> extra) {
    for (const char* e : extra) {
        base.emplace_back(e);
    }
    return base;
}

// ---------------------------------------------------------------------------
// Option value conversion
// ---------------------------------------------------------------------------

QFormat format_option(const std::string& text, const std::string& what) {
    try {
        return QFormat::parse(text);
    } catch (const fxp::FormatError& e) {
        throw UsageError(what + ": " + e.what());
    }
}

std::vector<RoundingMode> rounding_list(const std::string& text) {
    if (text == "all") {
        return {fxp::kAllRoundingModes.begin(), fxp::kAllRoundingModes.end()};
    }
    std::vector<RoundingMode> modes;
    for (const std::string& item : split_list(text)) {
        const auto mode = fxp::parse_rounding_mode(item);
        if (!mode) {
            throw UsageError("unknown rounding mode '" + item +
                             "' (expected trunc, rtz, rhu, rne or all)");
        }
        modes.push_back(*mode);
    }
    if (modes.empty()) {
        throw UsageError("--rounding needs at least one mode");
    }
    return modes;
}

std::vector<OverflowMode> overflow_list(const std::string& text) {
    if (text == "all") {
        return {fxp::kAllOverflowModes.begin(), fxp::kAllOverflowModes.end()};
    }
    std::vector<OverflowMode> modes;
    for (const std::string& item : split_list(text)) {
        const auto mode = fxp::parse_overflow_mode(item);
        if (!mode) {
            throw UsageError("unknown overflow mode '" + item + "' (expected wrap, sat or all)");
        }
        modes.push_back(*mode);
    }
    if (modes.empty()) {
        throw UsageError("--overflow needs at least one mode");
    }
    return modes;
}

template <typename T>
T single(const std::vector<T>& list, const std::string& option) {
    if (list.size() != 1) {
        throw UsageError("--" + option + " takes a single mode for this command");
    }
    return list.front();
}

fxp::golden::VectorFormat vector_format_option(const std::string& text) {
    const auto format = fxp::golden::parse_vector_format(text);
    if (!format) {
        throw UsageError("unknown vector format '" + text + "' (expected hex, bin, csv or raw)");
    }
    return *format;
}

fxp::golden::VectorFormat vector_format_for(const std::string& path,
                                            const std::optional<std::string>& override_text) {
    if (override_text) {
        return vector_format_option(*override_text);
    }
    const std::string ext = std::filesystem::path(path).extension().string();
    if (ext.size() > 1) {
        if (const auto format = fxp::golden::parse_vector_format(ext.substr(1))) {
            return *format;
        }
    }
    throw UsageError("cannot tell the vector format of '" + path +
                     "' from its extension; pass --vector-format");
}

// ---------------------------------------------------------------------------
// Scenario construction with per-kernel defaults
// ---------------------------------------------------------------------------

struct KernelDefaults {
    QFormat input;
    QFormat coeff;
    QFormat output;
    double amplitude;
};

/// Defaults sized so the default stimulus neither overflows the inputs nor
/// the outputs: the output integer bits cover the kernel's gain.
KernelDefaults defaults_for(KernelKind kind) {
    switch (kind) {
        case KernelKind::Mac:  // random walk of 4096 products: |y| stays well below 32
            return {fxp::sq(0, 15), fxp::sq(0, 15), fxp::sq(5, 10), 0.9};
        case KernelKind::Fir:  // unity DC gain low-pass: |y| < 2
            return {fxp::sq(0, 15), fxp::sq(0, 15), fxp::sq(1, 14), 0.9};
        case KernelKind::Dot:  // 64-term products with |w| < 0.5: |y| < 8
            return {fxp::sq(0, 15), fxp::sq(0, 15), fxp::sq(3, 12), 0.9};
        case KernelKind::Activation:  // ReLU6 on [-7, 7]
            return {fxp::sq(3, 12), fxp::sq(0, 15), fxp::uq(3, 13), 7.0};
    }
    return {};
}

std::uint64_t accumulation_terms(const ScenarioSpec& spec) {
    switch (spec.kernel) {
        case KernelKind::Mac:
            return spec.stimulus.length;
        case KernelKind::Fir:
            return spec.taps;
        case KernelKind::Dot:
            return spec.dot_length;
        case KernelKind::Activation:
            return 1;
    }
    return 1;
}

/// Builds the scenario; rounding/overflow are left at their defaults when
/// `with_policies` is false (sweeps set them per point).
ScenarioSpec scenario_from(const ParsedArgs& args, bool with_policies) {
    ScenarioSpec spec;
    const std::string kernel_text = args.get("kernel", "fir");
    const auto kernel = fxp::kernels::parse_kernel_kind(kernel_text);
    if (!kernel) {
        throw UsageError("unknown kernel '" + kernel_text + "' (expected mac, fir, dot or act)");
    }
    spec.kernel = *kernel;
    const KernelDefaults d = defaults_for(spec.kernel);

    auto& cfg = spec.config;
    cfg.input = args.has("input") ? format_option(args.get("input", ""), "--input") : d.input;
    cfg.coeff = args.has("coeff") ? format_option(args.get("coeff", ""), "--coeff") : d.coeff;
    cfg.output = args.has("output") ? format_option(args.get("output", ""), "--output") : d.output;
    if (with_policies) {
        cfg.rounding = single(rounding_list(args.get("rounding", "rne")), "rounding");
        cfg.overflow = single(overflow_list(args.get("overflow", "sat")), "overflow");
    }
    cfg.accumulator_overflow = single(overflow_list(args.get("acc-overflow", "wrap")), "acc-overflow");

    const std::string stim_text = args.get("stimulus", "uniform");
    const auto stim = fxp::analysis::parse_stimulus_kind(stim_text);
    if (!stim) {
        throw UsageError("unknown stimulus '" + stim_text +
                         "' (expected uniform, gaussian, sine or chirp)");
    }
    spec.stimulus.kind = *stim;
    spec.stimulus.length = parse_u64(args.get("length", "4096"), "--length");
    spec.stimulus.amplitude =
        args.has("amplitude") ? parse_double(args.get("amplitude", ""), "--amplitude") : d.amplitude;
    const std::string default_freq = spec.stimulus.kind == fxp::analysis::StimulusKind::Chirp
                                         ? "0.45"
                                         : "0.0123";
    spec.stimulus.frequency = parse_double(args.get("frequency", default_freq), "--frequency");
    spec.stimulus.seed = parse_u64(args.get("seed", "1"), "--seed");

    spec.taps = parse_u64(args.get("taps", "32"), "--taps");
    spec.cutoff = parse_double(args.get("cutoff", "0.1"), "--cutoff");
    spec.dot_rows = parse_u64(args.get("rows", "256"), "--rows");
    spec.dot_length = parse_u64(args.get("cols", "64"), "--cols");
    spec.weight_amplitude = parse_double(args.get("weight-amplitude", "0.5"), "--weight-amplitude");
    const auto [lo, hi] = parse_pair(args.get("clamp", "0:6"), "--clamp");
    spec.activation = {lo, hi};

    const std::string guard = args.get("guard", "auto");
    cfg.guard_bits = guard == "auto" ? fxp::guard_bits_for(accumulation_terms(spec))
                                     : parse_int(guard, "--guard");
    return spec;
}

std::string describe_scenario(const ScenarioSpec& spec) {
    std::string text = std::format("kernel={}", fxp::kernels::to_string(spec.kernel));
    switch (spec.kernel) {
        case KernelKind::Fir:
            text += std::format(" taps={} cutoff={}", spec.taps, spec.cutoff);
            break;
        case KernelKind::Dot:
            text += std::format(" rows={} cols={} weight-amplitude={}", spec.dot_rows,
                                spec.dot_length, spec.weight_amplitude);
            break;
        case KernelKind::Mac:
            text += std::format(" weight-amplitude={}", spec.weight_amplitude);
            break;
        case KernelKind::Activation:
            text += std::format(" clamp=[{}, {}]", spec.activation.lo, spec.activation.hi);
            break;
    }
    text += std::format(" stimulus={} length={} amplitude={} seed={}",
                        fxp::analysis::to_string(spec.stimulus.kind),
                        spec.kernel == KernelKind::Dot ? spec.dot_length : spec.stimulus.length,
                        spec.stimulus.amplitude, spec.stimulus.seed);
    return text;
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

int cmd_info(const ParsedArgs& args, std::ostream& out) {
    require_known_options(args, std::vector<std::string>{"help"});
    if (args.positionals.empty()) {
        throw UsageError("info needs at least one Q format, e.g. 'fxpsim info sQ3.12'");
    }
    for (const std::string& text : args.positionals) {
        const QFormat f = format_option(text, "format");
        out << f.to_string() << "\n";
        out << std::format("  signedness   {}\n", f.is_signed() ? "signed" : "unsigned");
        if (f.integer_bits() >= 0) {
            out << std::format("  word length  {} bits ({}{} integer + {} fractional)\n",
                               f.word_length(), f.is_signed() ? "1 sign + " : "",
                               f.integer_bits(), f.fractional_bits());
        } else {
            // Negative integer bits: the binary point sits above the word's MSB.
            out << std::format(
                "  word length  {} bits ({}{} stored bits; binary point {} bits above the MSB)\n",
                f.word_length(), f.is_signed() ? "1 sign + " : "",
                f.word_length() - (f.is_signed() ? 1 : 0), -f.integer_bits());
        }
        out << std::format("  resolution   {:.10g} (2^-{})\n", f.resolution(), f.fractional_bits());
        out << std::format("  range        [{:.10g}, {:.10g}]\n", f.min_value(), f.max_value());
        out << std::format("  raw range    [{}, {}]  hex [{}, {}]\n", f.min_raw(), f.max_raw(),
                           fxp::golden::format_word_hex(f.min_raw(), f),
                           fxp::golden::format_word_hex(f.max_raw(), f));
    }
    return kExitOk;
}

int cmd_quantize(const ParsedArgs& args, std::ostream& out) {
    require_known_options(args, std::vector<std::string>{"format", "rounding", "overflow", "help"});
    if (!args.has("format")) {
        throw UsageError("quantize needs --format, e.g. --format sQ0.15");
    }
    if (args.positionals.empty()) {
        throw UsageError("quantize needs at least one value");
    }
    const QFormat f = format_option(args.get("format", ""), "--format");
    const RoundingMode r = single(rounding_list(args.get("rounding", "rne")), "rounding");
    const OverflowMode o = single(overflow_list(args.get("overflow", "sat")), "overflow");
    out << std::format("format {}  rounding {}  overflow {}\n", f.to_string(), fxp::to_string(r),
                       fxp::to_string(o));
    out << std::format("{:>16} {:>14} {:>18} {:>20} {:>13}  {}\n", "value", "raw", "hex",
                       "quantized", "error", "flags");
    for (const std::string& text : args.positionals) {
        const double x = parse_double(text, "value");
        const fxp::Quantized q = fxp::quantize(x, f, r, o);
        const double v = fxp::to_double(q.raw, f);
        out << std::format("{:>16.10g} {:>14} {:>18} {:>20.12g} {:>+13.4e}  {}\n", x, q.raw,
                           fxp::golden::format_word_hex(q.raw, f), v, v - x,
                           q.overflow ? "OVERFLOW" : "");
    }
    return kExitOk;
}

int cmd_sweep(const ParsedArgs& args, std::ostream& out) {
    require_known_options(args, with(kScenarioOptions, {"axis", "range", "csv"}));
    fxp::analysis::SweepSpec spec;
    spec.scenario = scenario_from(args, false);
    const std::string axis_text = args.get("axis", "bits");
    const auto axis = fxp::analysis::parse_sweep_axis(axis_text);
    if (!axis) {
        throw UsageError("unknown sweep axis '" + axis_text + "' (expected bits or guard)");
    }
    spec.axis = *axis;
    const std::string default_range =
        spec.axis == fxp::analysis::SweepAxis::WordLength
            ? "8:24:2"
            : std::format("0:{}:1", spec.scenario.config.guard_bits + 2);
    const IntRange range = parse_range(args.get("range", default_range), "--range");
    spec.first = range.first;
    spec.last = range.last;
    spec.step = range.step;
    spec.roundings = rounding_list(args.get("rounding", "rne"));
    spec.overflows = overflow_list(args.get("overflow", "sat"));

    const auto result = fxp::analysis::run_sweep(spec);
    out << describe_scenario(spec.scenario) << "\n";
    out << fxp::analysis::format_sweep_table(result);
    if (args.has("csv")) {
        const std::filesystem::path path = args.get("csv", "");
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        std::ofstream csv(path);
        if (!csv) {
            throw std::runtime_error("cannot open " + path.string() + " for writing");
        }
        fxp::analysis::write_sweep_csv(result, csv);
        out << "csv written to " << path.generic_string() << "\n";
    }
    return kExitOk;
}

int cmd_golden(const ParsedArgs& args, std::ostream& out) {
    require_known_options(args, with(kScenarioOptions, {"out", "prefix", "vector-formats", "no-svh"}));
    if (!args.has("out")) {
        throw UsageError("golden needs --out DIR");
    }
    const ScenarioSpec spec = scenario_from(args, true);
    fxp::golden::ExportOptions opts;
    opts.directory = args.get("out", "");
    opts.prefix = args.get("prefix", std::string(fxp::kernels::to_string(spec.kernel)));
    if (!fxp::golden::is_valid_prefix(opts.prefix)) {
        throw UsageError("--prefix must start with a letter and contain only letters, digits "
                         "and underscores");
    }
    opts.formats.clear();
    for (const std::string& item : split_list(args.get("vector-formats", "hex,bin,csv"))) {
        opts.formats.push_back(vector_format_option(item));
    }
    if (opts.formats.empty()) {
        throw UsageError("--vector-formats needs at least one format");
    }
    opts.write_sv_header = !args.has("no-svh");

    const auto result = fxp::analysis::run_scenario(spec);
    const auto summary = fxp::golden::export_golden(spec, result, opts);

    out << describe_scenario(spec) << "\n";
    out << "config: " << spec.config.describe() << " acc=" << spec.config.accumulator_format().to_string()
        << "\n";
    out << std::format("words: input={} coeff={} expected={}\n", result.input.raw.size(),
                       result.coeff.raw.size(), result.output.raw.size());
    out << std::format("overflows: input={} coeff={} accumulator={} output={}\n",
                       result.input.overflows, result.coeff.overflows,
                       result.output.stats.accumulator_overflows,
                       result.output.stats.output_overflows);
    out << "accuracy vs double reference: " << fxp::analysis::describe_metrics(result.metrics)
        << "\n";
    out << "files:\n";
    for (const auto& f : summary.vectors) {
        out << std::format("  {:<9} {:<4} {}\n", f.role, fxp::golden::to_string(f.format),
                           f.path.generic_string());
    }
    out << std::format("  {:<9} {:<4} {}\n", "manifest", "json", summary.manifest.generic_string());
    if (!summary.sv_header.empty()) {
        out << std::format("  {:<9} {:<4} {}\n", "params", "svh", summary.sv_header.generic_string());
    }
    return kExitOk;
}

std::vector<fxp::raw_t> load_vector(const std::string& path, QFormat fmt,
                                    fxp::golden::VectorFormat format) {
    std::ifstream in(path, fxp::golden::is_binary(format) ? std::ios::binary : std::ios::in);
    if (!in) {
        throw std::runtime_error("cannot open " + path);
    }
    try {
        return fxp::golden::read_vector(in, fmt, format);
    } catch (const fxp::golden::VectorFormatError& e) {
        throw std::runtime_error(path + ": " + e.what());
    }
}

int cmd_verify(const ParsedArgs& args, std::ostream& out) {
    require_known_options(args, std::vector<std::string>{"expected", "actual", "format",
                                                         "vector-format", "max-report", "help"});
    if (!args.has("expected") || !args.has("actual") || !args.has("format")) {
        throw UsageError("verify needs --expected FILE --actual FILE --format Q");
    }
    const QFormat fmt = format_option(args.get("format", ""), "--format");
    const std::optional<std::string> override_format =
        args.has("vector-format") ? std::optional<std::string>(args.get("vector-format", ""))
                                  : std::nullopt;
    const std::string expected_path = args.get("expected", "");
    const std::string actual_path = args.get("actual", "");
    const auto expected =
        load_vector(expected_path, fmt, vector_format_for(expected_path, override_format));
    const auto actual = load_vector(actual_path, fmt, vector_format_for(actual_path, override_format));
    const auto max_report = parse_u64(args.get("max-report", "10"), "--max-report");

    const auto r = fxp::golden::verify_vectors(expected, actual, max_report);
    out << std::format("compared {} words ({} expected, {} actual) as {}\n", r.compared,
                       r.expected_count, r.actual_count, fmt.to_string());
    for (const auto& m : r.first_mismatches) {
        out << std::format("  mismatch at {:>6}: expected {} ({}) actual {} ({})\n", m.index,
                           fxp::golden::format_word_hex(m.expected, fmt), m.expected,
                           fxp::golden::format_word_hex(m.actual, fmt), m.actual);
    }
    if (r.expected_count != r.actual_count) {
        out << "  length mismatch\n";
    }
    out << (r.passed() ? "PASS" : std::format("FAIL: {} mismatching words", r.mismatch_count))
        << "\n";
    return r.passed() ? kExitOk : kExitMismatch;
}

}  // namespace

std::string usage() {
    return R"(fxpsim - bit-accurate fixed-point kernel simulator and golden vector generator

usage: fxpsim <command> [options]
       fxpsim --version | --help

commands:
  info <Q>...                 describe Q formats (e.g. sQ3.12, uQ4.12, Q15)
  quantize --format Q <x>...  quantize real values and show raw words and errors
      [--rounding R] [--overflow O]
  sweep [scenario] [--axis bits|guard] [--range A:B[:S]] [--csv FILE]
      bit-width or guard-bit sweep; --rounding / --overflow accept lists or 'all'
  golden [scenario] --out DIR [--prefix P] [--vector-formats hex,bin,csv,raw] [--no-svh]
      export input/coeff/expected vectors, manifest.json and a SystemVerilog header
  verify --expected FILE --actual FILE --format Q [--vector-format F] [--max-report N]
      bit-exact comparison of DUT output against expected words (exit 1 on mismatch)

scenario options (defaults depend on the kernel):
  --kernel mac|fir|dot|act    kernel (default fir)
  --input Q --coeff Q --output Q
                              operand and result formats
  --guard N|auto              accumulator guard bits (auto = ceil(log2 terms))
  --rounding trunc|rtz|rhu|rne      output/quantisation rounding (default rne)
  --overflow wrap|sat               output/quantisation overflow (default sat)
  --acc-overflow wrap|sat           accumulator overflow (default wrap)
  --stimulus uniform|gaussian|sine|chirp  --length N  --amplitude A
  --frequency F  --seed S     signal parameters (frequency in cycles/sample)
  --taps N --cutoff C         FIR low-pass design (default 32 taps, cutoff 0.1)
  --rows N --cols N           dot-product matrix shape (default 256 x 64)
  --weight-amplitude A        dot weights / MAC operand b amplitude (default 0.5)
  --clamp LO:HI               activation bounds (default 0:6, i.e. ReLU6)

exit codes: 0 ok, 1 verify mismatch, 2 usage error, 3 runtime error
)";
}

int run(std::span<const std::string> args, std::ostream& out, std::ostream& err) {
    try {
        const ParsedArgs parsed = parse_args(args, kFlags);
        if (parsed.command.empty()) {
            if (parsed.has("version")) {
                out << fxp::build_info() << "\n";
                return kExitOk;
            }
            if (parsed.has("help")) {
                out << usage();
                return kExitOk;
            }
            err << usage();
            return kExitUsage;
        }
        if (parsed.has("help")) {
            out << usage();
            return kExitOk;
        }
        if (parsed.command == "info") {
            return cmd_info(parsed, out);
        }
        if (parsed.command == "quantize") {
            return cmd_quantize(parsed, out);
        }
        if (parsed.command == "sweep") {
            return cmd_sweep(parsed, out);
        }
        if (parsed.command == "golden") {
            return cmd_golden(parsed, out);
        }
        if (parsed.command == "verify") {
            return cmd_verify(parsed, out);
        }
        throw UsageError("unknown command '" + parsed.command + "'");
    } catch (const UsageError& e) {
        err << "fxpsim: error: " << e.what() << "\nrun 'fxpsim --help' for usage\n";
        return kExitUsage;
    } catch (const std::exception& e) {
        err << "fxpsim: " << e.what() << "\n";
        return kExitFailure;
    }
}

}  // namespace fxpsim
