#include "cli.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <system_error>
#include <utility>

namespace fxpsim {

std::string ParsedArgs::get(const std::string& name, const std::string& fallback) const {
    const auto it = options.find(name);
    return it == options.end() ? fallback : it->second;
}

ParsedArgs parse_args(std::span<const std::string> args, std::span<const std::string> flags) {
    ParsedArgs parsed;
    std::size_t i = 0;
    // The command is the first token that is not an option; leading flags such
    // as --help / --version are allowed before it.
    for (; i < args.size(); ++i) {
        const std::string& token = args[i];
        if (token.rfind("--", 0) == 0) {
            const std::string name = token.substr(2);
            if (std::find(flags.begin(), flags.end(), name) == flags.end()) {
                throw UsageError("option --" + name + " must follow a command");
            }
            parsed.options[name] = "";
            continue;
        }
        parsed.command = token;
        ++i;
        break;
    }
    for (; i < args.size(); ++i) {
        const std::string& token = args[i];
        if (token.rfind("--", 0) != 0 || token.size() == 2) {
            parsed.positionals.push_back(token);
            continue;
        }
        std::string name = token.substr(2);
        std::string value;
        const auto eq = name.find('=');
        const bool is_flag = std::find(flags.begin(), flags.end(), name) != flags.end();
        if (eq != std::string::npos) {
            value = name.substr(eq + 1);
            name = name.substr(0, eq);
        } else if (!is_flag) {
            if (i + 1 >= args.size()) {
                throw UsageError("option --" + name + " needs a value");
            }
            value = args[++i];
        }
        if (parsed.options.contains(name)) {
            throw UsageError("option --" + name + " given more than once");
        }
        parsed.options.emplace(std::move(name), std::move(value));
    }
    return parsed;
}

void require_known_options(const ParsedArgs& args, std::span<const std::string> allowed) {
    for (const auto& [name, value] : args.options) {
        if (std::find(allowed.begin(), allowed.end(), name) == allowed.end()) {
            throw UsageError("unknown option --" + name + " for '" + args.command + "'");
        }
    }
}

int parse_int(const std::string& text, const std::string& what) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size() || text.empty()) {
        throw UsageError("invalid integer for " + what + ": '" + text + "'");
    }
    return value;
}

std::uint64_t parse_u64(const std::string& text, const std::string& what) {
    std::uint64_t value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size() || text.empty()) {
        throw UsageError("invalid unsigned integer for " + what + ": '" + text + "'");
    }
    return value;
}

double parse_double(const std::string& text, const std::string& what) {
    // strtod accepts every usual spelling (0.5, -1e-3, 0x1p-15, inf, nan) and
    // is correctly rounded on the supported C libraries.
    if (text.empty()) {
        throw UsageError("invalid number for " + what + ": ''");
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end != text.c_str() + text.size()) {
        throw UsageError("invalid number for " + what + ": '" + text + "'");
    }
    return value;
}

std::vector<std::string> split_list(const std::string& text) {
    std::vector<std::string> items;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::size_t stop = comma == std::string::npos ? text.size() : comma;
        if (stop > start) {
            items.push_back(text.substr(start, stop - start));
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return items;
}

IntRange parse_range(const std::string& text, const std::string& what) {
    IntRange range;
    const auto first_colon = text.find(':');
    if (first_colon == std::string::npos) {
        range.first = range.last = parse_int(text, what);
        return range;
    }
    range.first = parse_int(text.substr(0, first_colon), what);
    const auto second_colon = text.find(':', first_colon + 1);
    if (second_colon == std::string::npos) {
        range.last = parse_int(text.substr(first_colon + 1), what);
    } else {
        range.last = parse_int(text.substr(first_colon + 1, second_colon - first_colon - 1), what);
        range.step = parse_int(text.substr(second_colon + 1), what);
    }
    if (range.step <= 0 || range.first > range.last) {
        throw UsageError("invalid range for " + what + ": '" + text +
                         "' (expected FIRST:LAST[:STEP] with FIRST <= LAST and STEP > 0)");
    }
    return range;
}

std::pair<double, double> parse_pair(const std::string& text, const std::string& what) {
    const auto colon = text.find(':');
    if (colon == std::string::npos) {
        throw UsageError("expected LO:HI for " + what + ", got '" + text + "'");
    }
    return {parse_double(text.substr(0, colon), what), parse_double(text.substr(colon + 1), what)};
}

}  // namespace fxpsim
