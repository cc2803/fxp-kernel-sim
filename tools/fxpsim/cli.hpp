#pragma once

// Command-line parsing for fxpsim.
//
// Grammar:  fxpsim <command> [--option value | --option=value | --flag | positional]...
//
// Parsing is purely syntactic; each command validates the options it accepts
// (see commands.hpp), so a misspelt option is reported instead of ignored.

#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fxpsim {

/// A user error on the command line: reported with usage, exit code 2.
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ParsedArgs {
    std::string command;
    std::map<std::string, std::string> options;  ///< "--name value" pairs (flags map to "")
    std::vector<std::string> positionals;

    [[nodiscard]] bool has(const std::string& name) const { return options.contains(name); }
    [[nodiscard]] std::string get(const std::string& name, const std::string& fallback) const;
};

/// Splits arguments (program name excluded) into command, options and
/// positionals. Options named in `flags` take no value. Throws UsageError for
/// a missing value or a repeated option.
[[nodiscard]] ParsedArgs parse_args(std::span<const std::string> args,
                                    std::span<const std::string> flags);

/// Throws UsageError naming the first option not in `allowed`.
void require_known_options(const ParsedArgs& args, std::span<const std::string> allowed);

// Typed value parsers; each throws UsageError mentioning `what` on bad input.
[[nodiscard]] int parse_int(const std::string& text, const std::string& what);
[[nodiscard]] std::uint64_t parse_u64(const std::string& text, const std::string& what);
[[nodiscard]] double parse_double(const std::string& text, const std::string& what);
/// Comma-separated list, empty items removed.
[[nodiscard]] std::vector<std::string> split_list(const std::string& text);

struct IntRange {
    int first = 0;
    int last = 0;
    int step = 1;
};
/// "A:B" or "A:B:S" (or a single "A", meaning A:A).
[[nodiscard]] IntRange parse_range(const std::string& text, const std::string& what);

/// "LO:HI" as two doubles.
[[nodiscard]] std::pair<double, double> parse_pair(const std::string& text,
                                                   const std::string& what);

}  // namespace fxpsim
