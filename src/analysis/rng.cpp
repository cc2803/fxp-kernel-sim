#include "fxp/analysis/rng.hpp"

#include <cmath>
#include <numbers>

namespace fxp::analysis {

double Xoshiro256::normal() noexcept {
    // 1 - u lies in (0, 1], so the logarithm is always finite.
    const double u1 = 1.0 - uniform01();
    const double u2 = uniform01();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * std::numbers::pi * u2);
}

}  // namespace fxp::analysis
