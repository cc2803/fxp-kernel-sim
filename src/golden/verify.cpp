#include "fxp/golden/verify.hpp"

#include <algorithm>

namespace fxp::golden {

VerifyResult verify_vectors(std::span<const raw_t> expected, std::span<const raw_t> actual,
                            std::size_t max_reported) {
    VerifyResult result;
    result.expected_count = expected.size();
    result.actual_count = actual.size();
    result.compared = std::min(expected.size(), actual.size());
    for (std::size_t i = 0; i < result.compared; ++i) {
        if (expected[i] != actual[i]) {
            ++result.mismatch_count;
            if (result.first_mismatches.size() < max_reported) {
                result.first_mismatches.push_back(Mismatch{i, expected[i], actual[i]});
            }
        }
    }
    return result;
}

}  // namespace fxp::golden
