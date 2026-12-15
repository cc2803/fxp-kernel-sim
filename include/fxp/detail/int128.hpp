#pragma once

// 128-bit integer aliases used for exact intermediate arithmetic.
//
// A hardware datapath never loses bits between the multiplier and the
// rounding stage: a W1 x W2 multiplier produces a full (W1 + W2)-bit product.
// To model that exactly for operands up to 64 bits, intermediates are held in
// a 128-bit integer. `__extension__` silences -Wpedantic, which otherwise
// warns that ISO C++ has no __int128; the CMake configuration refuses
// toolchains that do not provide it.

#include <cstdint>

namespace fxp::detail {

__extension__ typedef __int128 int128_t;
__extension__ typedef unsigned __int128 uint128_t;

/// 2^k as a signed 128-bit value, for 0 <= k <= 126.
[[nodiscard]] constexpr int128_t pow2(int k) noexcept {
    return static_cast<int128_t>(1) << k;
}

/// Magnitude of a 128-bit value as unsigned, well defined for every input.
[[nodiscard]] constexpr uint128_t magnitude(int128_t v) noexcept {
    const auto u = static_cast<uint128_t>(v);
    return v < 0 ? (~u + 1U) : u;
}

}  // namespace fxp::detail
