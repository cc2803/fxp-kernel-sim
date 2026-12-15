#pragma once

// Multiply-accumulate register with guard bits.
//
// A MAC unit computes acc <- acc + a * b repeatedly. Each product of a
// Wa-bit and a Wb-bit operand is (Wa + Wb) bits wide (see mul_result_format),
// and the running sum of N such products can be up to N times larger, which
// needs ceil(log2 N) more integer bits. Those extra MSBs are the guard bits:
//
//     |<- guard ->|<---------- full product width --------->|
//     | G G G G G | S I I I . F F F F F F F F F F F F F F F |
//
// With enough guard bits the accumulator cannot overflow no matter what the
// data is, and the only error in a dot product comes from the single rounding
// when the result is narrowed to the output format. DSPs size them so: the
// TI C54x has a 40-bit accumulator for 16x16-bit products (32 + 8 guard bits),
// good for 256 worst-case terms.
//
// With too few guard bits the accumulator overflows. In Wrap mode the partial
// sums wrap modulo 2^W, and the final value is still correct if it fits:
// modular addition is associative, so intermediate wraps cancel. In Saturate
// mode each clipping event loses information permanently. Both behaviours are
// modelled and every event is counted.

#include "fxp/arith.hpp"
#include "fxp/policies.hpp"
#include "fxp/qformat.hpp"

#include <cstdint>

namespace fxp {

class Accumulator {
public:
    /// An accumulator of the given format. `term_rounding` only matters when a
    /// term has more fractional bits than the accumulator (for example a
    /// datapath that truncates products before accumulating them).
    explicit Accumulator(QFormat format, OverflowMode overflow = OverflowMode::Wrap,
                         RoundingMode term_rounding = RoundingMode::Truncate) noexcept;

    /// The usual sizing: the full product format of `a` x `b` plus
    /// `guard_bits` extra integer bits, so products accumulate with no rounding.
    [[nodiscard]] static QFormat format_for(QFormat a, QFormat b, int guard_bits);

    /// Clears the register and the statistics.
    void reset() noexcept;

    /// acc <- acc + a * b with the exact product.
    void mac(raw_t a, QFormat fa, raw_t b, QFormat fb) noexcept;

    /// acc <- acc + v (for example a bias term), aligned to the accumulator.
    void add(raw_t v, QFormat fv) noexcept;

    /// Narrows the accumulator to an output format (the final rounding step).
    [[nodiscard]] Quantized read(QFormat out, RoundingMode rounding,
                                 OverflowMode overflow) const noexcept;

    [[nodiscard]] raw_t raw() const noexcept { return raw_; }
    [[nodiscard]] QFormat format() const noexcept { return format_; }
    [[nodiscard]] double value() const noexcept { return to_double(raw_, format_); }
    /// Number of accumulate steps whose result did not fit the register.
    [[nodiscard]] std::uint64_t overflow_count() const noexcept { return overflows_; }
    /// Number of accumulate steps performed since the last reset.
    [[nodiscard]] std::uint64_t operation_count() const noexcept { return operations_; }

private:
    void accumulate(detail::int128_t term, int term_frac) noexcept;

    QFormat format_;
    OverflowMode overflow_;
    RoundingMode term_rounding_;
    raw_t raw_ = 0;
    std::uint64_t overflows_ = 0;
    std::uint64_t operations_ = 0;
};

}  // namespace fxp
