#include "fxp/policies.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace fxp {

namespace {

std::string lowercase(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    // Treat '_' and '-' as the same separator.
    std::replace(out.begin(), out.end(), '_', '-');
    return out;
}

}  // namespace

std::string_view to_string(RoundingMode mode) noexcept {
    switch (mode) {
        case RoundingMode::Truncate:
            return "trunc";
        case RoundingMode::RoundTowardZero:
            return "rtz";
        case RoundingMode::RoundHalfUp:
            return "rhu";
        case RoundingMode::RoundNearestEven:
            return "rne";
    }
    return "unknown";
}

std::string_view to_string(OverflowMode mode) noexcept {
    switch (mode) {
        case OverflowMode::Wrap:
            return "wrap";
        case OverflowMode::Saturate:
            return "sat";
    }
    return "unknown";
}

std::optional<RoundingMode> parse_rounding_mode(std::string_view text) {
    const std::string name = lowercase(text);
    if (name == "trunc" || name == "truncate" || name == "floor") {
        return RoundingMode::Truncate;
    }
    if (name == "rtz" || name == "round-toward-zero" || name == "toward-zero" || name == "fix") {
        return RoundingMode::RoundTowardZero;
    }
    if (name == "rhu" || name == "half-up" || name == "round-half-up" || name == "nearest") {
        return RoundingMode::RoundHalfUp;
    }
    if (name == "rne" || name == "nearest-even" || name == "round-nearest-even" ||
        name == "convergent") {
        return RoundingMode::RoundNearestEven;
    }
    return std::nullopt;
}

std::optional<OverflowMode> parse_overflow_mode(std::string_view text) {
    const std::string name = lowercase(text);
    if (name == "wrap" || name == "wraparound" || name == "modular") {
        return OverflowMode::Wrap;
    }
    if (name == "sat" || name == "saturate" || name == "clamp") {
        return OverflowMode::Saturate;
    }
    return std::nullopt;
}

}  // namespace fxp
