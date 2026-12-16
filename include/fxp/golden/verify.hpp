#pragma once

// Bit-exact comparison of a device-under-test's output against expected words.

#include "fxp/arith.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace fxp::golden {

struct Mismatch {
    std::size_t index = 0;
    raw_t expected = 0;
    raw_t actual = 0;
};

struct VerifyResult {
    std::size_t expected_count = 0;
    std::size_t actual_count = 0;
    /// Number of positions present in both vectors.
    std::size_t compared = 0;
    std::size_t mismatch_count = 0;
    /// The first mismatches, up to the limit passed to verify_vectors().
    std::vector<Mismatch> first_mismatches;

    /// Same length and every word identical.
    [[nodiscard]] bool passed() const noexcept {
        return expected_count == actual_count && mismatch_count == 0;
    }
};

/// Compares word by word; records at most `max_reported` mismatches but
/// counts all of them.
[[nodiscard]] VerifyResult verify_vectors(std::span<const raw_t> expected,
                                          std::span<const raw_t> actual,
                                          std::size_t max_reported = 16);

}  // namespace fxp::golden
