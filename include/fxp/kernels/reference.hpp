#pragma once

// Floating-point reference models of the kernels.
//
// These are the "golden math" the fixed-point kernels are judged against.
// They are templated on the arithmetic type: instantiated with double they
// act as the ground truth (error ~1e-16, far below any fixed-point LSB of
// interest); instantiated with float they show what a single-precision
// implementation would achieve, a useful baseline when choosing word lengths.

#include <algorithm>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>

namespace fxp::reference {

template <typename T>
[[nodiscard]] std::vector<T> mac_stream(std::span<const T> a, std::span<const T> b) {
    if (a.size() != b.size()) {
        throw std::invalid_argument("mac_stream: operand lengths differ");
    }
    std::vector<T> y(a.size());
    T acc{};
    for (std::size_t n = 0; n < a.size(); ++n) {
        acc += a[n] * b[n];
        y[n] = acc;
    }
    return y;
}

template <typename T>
[[nodiscard]] std::vector<T> fir(std::span<const T> x, std::span<const T> taps) {
    if (taps.empty()) {
        throw std::invalid_argument("fir: at least one tap is required");
    }
    std::vector<T> y(x.size());
    for (std::size_t n = 0; n < x.size(); ++n) {
        T acc{};
        const std::size_t count = std::min(taps.size(), n + 1);
        for (std::size_t k = 0; k < count; ++k) {
            acc += taps[k] * x[n - k];
        }
        y[n] = acc;
    }
    return y;
}

template <typename T>
[[nodiscard]] std::vector<T> dot_rows(std::span<const T> weights, std::size_t cols,
                                      std::span<const T> x) {
    if (cols == 0 || x.size() != cols || weights.size() % cols != 0) {
        throw std::invalid_argument("dot_rows: weights must be rows x cols and x must have cols elements");
    }
    const std::size_t rows = weights.size() / cols;
    std::vector<T> y(rows);
    for (std::size_t r = 0; r < rows; ++r) {
        T acc{};
        for (std::size_t c = 0; c < cols; ++c) {
            acc += weights[r * cols + c] * x[c];
        }
        y[r] = acc;
    }
    return y;
}

template <typename T>
[[nodiscard]] std::vector<T> clamped_activation(std::span<const T> x, T lo, T hi) {
    if (lo > hi) {
        throw std::invalid_argument("clamped_activation: lo must not exceed hi");
    }
    std::vector<T> y(x.size());
    for (std::size_t n = 0; n < x.size(); ++n) {
        y[n] = std::clamp(x[n], lo, hi);
    }
    return y;
}

}  // namespace fxp::reference
