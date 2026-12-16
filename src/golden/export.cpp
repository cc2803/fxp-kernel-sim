#include "fxp/golden/export.hpp"

#include "fxp/version.hpp"

#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <ios>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fxp::golden {

namespace {

using analysis::ScenarioResult;
using analysis::ScenarioSpec;
using kernels::KernelKind;

/// Minimal JSON emitter: objects, arrays and scalar members, pretty-printed
/// with two-space indentation. Keys and strings are escaped.
class JsonWriter {
public:
    void begin_object(std::string_view key = {}) { open(key, '{'); }
    void end_object() { close('}'); }
    void begin_array(std::string_view key = {}) { open(key, '['); }
    void end_array() { close(']'); }

    void value(std::string_view key, std::string_view text) {
        member(key);
        out_ << quote(text);
    }
    void value(std::string_view key, const char* text) { value(key, std::string_view(text)); }
    void value(std::string_view key, bool flag) {
        member(key);
        out_ << (flag ? "true" : "false");
    }
    void value(std::string_view key, std::uint64_t number) {
        member(key);
        out_ << number;
    }
    void value(std::string_view key, int number) {
        member(key);
        out_ << number;
    }
    /// Non-finite numbers have no JSON spelling and are written as null.
    void value(std::string_view key, double number) {
        member(key);
        out_ << (std::isfinite(number) ? std::format("{}", number) : std::string("null"));
    }

    [[nodiscard]] std::string str() const { return out_.str() + "\n"; }

private:
    void open(std::string_view key, char bracket) {
        member(key);
        out_ << bracket;
        first_.push_back(true);
    }
    void close(char bracket) {
        const bool empty = first_.back();
        first_.pop_back();
        if (!empty) {
            out_ << '\n' << std::string(2 * first_.size(), ' ');
        }
        out_ << bracket;
    }
    void member(std::string_view key) {
        if (!first_.empty()) {
            if (!first_.back()) {
                out_ << ',';
            }
            first_.back() = false;
            out_ << '\n' << std::string(2 * first_.size(), ' ');
        }
        if (!key.empty()) {
            out_ << quote(key) << ": ";
        }
    }
    static std::string quote(std::string_view text) {
        std::string q = "\"";
        for (const char c : text) {
            switch (c) {
                case '"':
                    q += "\\\"";
                    break;
                case '\\':
                    q += "\\\\";
                    break;
                case '\n':
                    q += "\\n";
                    break;
                case '\t':
                    q += "\\t";
                    break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20U) {
                        q += std::format("\\u{:04x}", static_cast<unsigned>(c));
                    } else {
                        q += c;
                    }
            }
        }
        return q + "\"";
    }

    std::ostringstream out_;
    std::vector<bool> first_;
};

void write_format(JsonWriter& json, std::string_view key, QFormat f) {
    json.begin_object(key);
    json.value("q", f.to_string());
    json.value("signed", f.is_signed());
    json.value("word_length", f.word_length());
    json.value("integer_bits", f.integer_bits());
    json.value("fractional_bits", f.fractional_bits());
    json.end_object();
}

bool has_coeff(const ScenarioSpec& spec) {
    return spec.kernel != KernelKind::Activation;
}

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

void write_file(const std::filesystem::path& path, VectorFormat format,
                std::span<const raw_t> words, QFormat fmt, const WriteOptions& options) {
    std::ofstream out(path, is_binary(format) ? std::ios::binary | std::ios::trunc
                                              : std::ios::out | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot open " + path.string() + " for writing");
    }
    write_vector(out, words, fmt, format, options);
}

void write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out || !(out << text)) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

}  // namespace

bool is_valid_prefix(const std::string& prefix) noexcept {
    if (prefix.empty() || std::isalpha(static_cast<unsigned char>(prefix.front())) == 0) {
        return false;
    }
    for (const char c : prefix) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '_') {
            return false;
        }
    }
    return true;
}

std::string manifest_json(const ScenarioSpec& spec, const ScenarioResult& result,
                          const std::vector<ExportedFile>& files) {
    const kernels::KernelConfig& cfg = spec.config;
    JsonWriter json;
    json.begin_object();
    json.value("generator", std::string("fxp-kernel-sim ") + std::string(kVersionString));
    json.value("kernel", kernels::to_string(spec.kernel));

    json.begin_object("config");
    write_format(json, "input", cfg.input);
    write_format(json, "coeff", cfg.coeff);
    write_format(json, "output", cfg.output);
    write_format(json, "accumulator", cfg.accumulator_format());
    json.value("guard_bits", cfg.guard_bits);
    json.value("rounding", fxp::to_string(cfg.rounding));
    json.value("overflow", fxp::to_string(cfg.overflow));
    json.value("accumulator_overflow", fxp::to_string(cfg.accumulator_overflow));
    json.end_object();

    json.begin_object("stimulus");
    json.value("kind", analysis::to_string(spec.stimulus.kind));
    json.value("length", static_cast<std::uint64_t>(spec.stimulus.length));
    json.value("amplitude", spec.stimulus.amplitude);
    json.value("frequency", spec.stimulus.frequency);
    json.value("seed", spec.stimulus.seed);
    json.end_object();

    json.begin_object("kernel_parameters");
    switch (spec.kernel) {
        case KernelKind::Mac:
            json.value("operand_b_amplitude", spec.weight_amplitude);
            break;
        case KernelKind::Fir:
            json.value("taps", static_cast<std::uint64_t>(spec.taps));
            json.value("cutoff", spec.cutoff);
            json.value("design", "hamming-windowed sinc low-pass, unity DC gain");
            break;
        case KernelKind::Dot:
            json.value("rows", static_cast<std::uint64_t>(spec.dot_rows));
            json.value("cols", static_cast<std::uint64_t>(spec.dot_length));
            json.value("weight_amplitude", spec.weight_amplitude);
            json.value("layout", "row-major weights");
            break;
        case KernelKind::Activation:
            json.value("clamp_lo", spec.activation.lo);
            json.value("clamp_hi", spec.activation.hi);
            break;
    }
    json.end_object();

    json.begin_object("counts");
    json.value("input", static_cast<std::uint64_t>(result.input.raw.size()));
    json.value("coeff", static_cast<std::uint64_t>(result.coeff.raw.size()));
    json.value("expected", static_cast<std::uint64_t>(result.output.raw.size()));
    json.end_object();

    json.begin_object("overflows");
    json.value("input_quantization", result.input.overflows);
    json.value("coeff_quantization", result.coeff.overflows);
    json.value("accumulator", result.output.stats.accumulator_overflows);
    json.value("output", result.output.stats.output_overflows);
    json.value("mac_operations", result.output.stats.mac_operations);
    json.end_object();

    json.begin_object("accuracy_vs_double_reference");
    json.value("mse", result.metrics.mse);
    json.value("rmse", result.metrics.rmse);
    json.value("max_abs_error", result.metrics.max_abs_error);
    json.value("mean_error", result.metrics.mean_error);
    json.value("snr_db", result.metrics.snr_db);
    json.value("enob", result.metrics.enob);
    json.value("float32_snr_db", result.float_metrics.snr_db);
    json.end_object();

    json.begin_array("files");
    for (const ExportedFile& f : files) {
        json.begin_object();
        json.value("role", f.role);
        json.value("format", to_string(f.format));
        json.value("path", f.path.filename().string());
        json.value("words", static_cast<std::uint64_t>(f.words));
        json.end_object();
    }
    json.end_array();
    json.end_object();
    return json.str();
}

std::string sv_header(const ScenarioSpec& spec, const ScenarioResult& result,
                      const ExportOptions& options) {
    const std::string p = upper(options.prefix);
    const kernels::KernelConfig& cfg = spec.config;
    std::ostringstream out;
    out << "// Golden vector parameters generated by fxp-kernel-sim " << kVersionString << "\n"
        << "// kernel: " << kernels::to_string(spec.kernel) << "\n"
        << "// config: " << cfg.describe() << "\n"
        << "// Expected words are bit-exact: compare with zero tolerance.\n\n";

    const auto emit_vector = [&](std::string_view role, QFormat fmt, std::size_t depth) {
        const std::string r = upper(role);
        out << std::format("localparam int    {}_{}_WIDTH = {};\n", p, r, fmt.word_length());
        out << std::format("localparam int    {}_{}_FRAC  = {};\n", p, r, fmt.fractional_bits());
        out << std::format("localparam bit    {}_{}_SIGNED = 1'b{};\n", p, r,
                           fmt.is_signed() ? 1 : 0);
        out << std::format("localparam int    {}_{}_DEPTH = {};\n", p, r, depth);
        for (const VectorFormat f : options.formats) {
            if (f == VectorFormat::Hex || f == VectorFormat::Bin) {
                out << std::format("localparam string {}_{}_{}_FILE = \"{}_{}{}\";\n", p, r,
                                   upper(to_string(f)), options.prefix, role, file_extension(f));
            }
        }
        out << "\n";
    };
    emit_vector("input", cfg.input, result.input.raw.size());
    if (has_coeff(spec)) {
        emit_vector("coeff", cfg.coeff, result.coeff.raw.size());
    }
    emit_vector("expected", cfg.output, result.output.raw.size());
    const QFormat acc = cfg.accumulator_format();
    out << std::format("localparam int    {}_ACC_WIDTH = {};\n", p, acc.word_length());
    out << std::format("localparam int    {}_ACC_FRAC  = {};\n", p, acc.fractional_bits());
    out << std::format("localparam int    {}_GUARD_BITS = {};\n", p, cfg.guard_bits);
    if (spec.kernel == KernelKind::Fir) {
        out << std::format("localparam int    {}_TAPS = {};\n", p, spec.taps);
    }
    if (spec.kernel == KernelKind::Dot) {
        out << std::format("localparam int    {}_ROWS = {};\n", p, spec.dot_rows);
        out << std::format("localparam int    {}_COLS = {};\n", p, spec.dot_length);
    }
    return out.str();
}

ExportSummary export_golden(const ScenarioSpec& spec, const ScenarioResult& result,
                            const ExportOptions& options) {
    if (!is_valid_prefix(options.prefix)) {
        throw std::invalid_argument("golden prefix '" + options.prefix +
                                    "' must start with a letter and contain only letters, "
                                    "digits and underscores");
    }
    if (options.formats.empty()) {
        throw std::invalid_argument("at least one vector format is required");
    }
    std::filesystem::create_directories(options.directory);

    struct Role {
        std::string name;
        std::span<const raw_t> words;
        QFormat fmt;
        std::span<const double> reference;
    };
    std::vector<Role> roles;
    roles.push_back({"input", result.input.raw, spec.config.input, {}});
    if (has_coeff(spec)) {
        roles.push_back({"coeff", result.coeff.raw, spec.config.coeff, {}});
    }
    roles.push_back({"expected", result.output.raw, spec.config.output, result.reference});

    ExportSummary summary;
    for (const Role& role : roles) {
        for (const VectorFormat format : options.formats) {
            const std::filesystem::path path =
                options.directory /
                (options.prefix + "_" + role.name + std::string(file_extension(format)));
            WriteOptions wopts;
            wopts.comment = std::string(kernels::to_string(spec.kernel)) + " " + role.name +
                            " vector; " + spec.config.describe();
            if (format == VectorFormat::Csv) {
                wopts.reference = role.reference;
            }
            write_file(path, format, role.words, role.fmt, wopts);
            summary.vectors.push_back(ExportedFile{role.name, format, path, role.words.size()});
        }
    }

    summary.manifest = options.directory / (options.prefix + "_manifest.json");
    write_text(summary.manifest, manifest_json(spec, result, summary.vectors));
    if (options.write_sv_header) {
        summary.sv_header = options.directory / (options.prefix + "_params.svh");
        write_text(summary.sv_header, sv_header(spec, result, options));
    }
    return summary;
}

}  // namespace fxp::golden
