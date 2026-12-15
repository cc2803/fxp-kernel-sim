#include "fxp/qformat.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <system_error>

namespace fxp {

namespace {

int parse_int(std::string_view text, std::string_view original) {
    int value = 0;
    const char* first = text.data();
    const char* last = text.data() + text.size();
    // std::from_chars rejects a leading '+', so accept it explicitly.
    if (first != last && *first == '+') {
        ++first;
    }
    const auto [ptr, ec] = std::from_chars(first, last, value);
    if (ec != std::errc{} || ptr != last || first == last) {
        throw FormatError("invalid Q format '" + std::string(original) +
                          "': expected e.g. sQ3.12, uQ4.12 or Q15");
    }
    return value;
}

}  // namespace

QFormat QFormat::parse(std::string_view text) {
    const std::string_view original = text;
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }

    Signedness signedness = Signedness::Signed;
    if (!text.empty() && (text.front() == 's' || text.front() == 'S')) {
        text.remove_prefix(1);
    } else if (!text.empty() && (text.front() == 'u' || text.front() == 'U')) {
        signedness = Signedness::Unsigned;
        text.remove_prefix(1);
    }
    if (!text.empty() && (text.front() == 'q' || text.front() == 'Q')) {
        text.remove_prefix(1);
    }

    const auto dot = text.find('.');
    if (dot == std::string_view::npos) {
        // "Q15" shorthand: no integer bits, all fractional.
        return QFormat(0, parse_int(text, original), signedness);
    }
    const int integer_bits = parse_int(text.substr(0, dot), original);
    const int fractional_bits = parse_int(text.substr(dot + 1), original);
    return QFormat(integer_bits, fractional_bits, signedness);
}

double QFormat::resolution() const noexcept {
    return std::ldexp(1.0, -fractional_bits_);
}

double QFormat::max_value() const noexcept {
    return std::ldexp(static_cast<double>(max_raw()), -fractional_bits_);
}

double QFormat::min_value() const noexcept {
    return std::ldexp(static_cast<double>(min_raw()), -fractional_bits_);
}

std::string QFormat::to_string() const {
    std::string out = is_signed() ? "sQ" : "uQ";
    out += std::to_string(integer_bits_);
    out += '.';
    out += std::to_string(fractional_bits_);
    return out;
}

}  // namespace fxp
