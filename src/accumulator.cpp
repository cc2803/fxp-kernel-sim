#include "fxp/accumulator.hpp"

namespace fxp {

Accumulator::Accumulator(QFormat format, OverflowMode overflow,
                         RoundingMode term_rounding) noexcept
    : format_(format), overflow_(overflow), term_rounding_(term_rounding) {}

QFormat Accumulator::format_for(QFormat a, QFormat b, int guard_bits) {
    return with_guard_bits(mul_result_format(a, b), guard_bits);
}

void Accumulator::reset() noexcept {
    raw_ = 0;
    overflows_ = 0;
    operations_ = 0;
}

void Accumulator::mac(raw_t a, QFormat fa, raw_t b, QFormat fb) noexcept {
    const detail::int128_t product = static_cast<detail::int128_t>(a) * b;
    accumulate(product, fa.fractional_bits() + fb.fractional_bits());
}

void Accumulator::add(raw_t v, QFormat fv) noexcept {
    accumulate(v, fv.fractional_bits());
}

Quantized Accumulator::read(QFormat out, RoundingMode rounding,
                            OverflowMode overflow) const noexcept {
    return requantize(raw_, format_, out, rounding, overflow);
}

void Accumulator::accumulate(detail::int128_t term, int term_frac) noexcept {
    ++operations_;
    const int acc_frac = format_.fractional_bits();
    detail::int128_t aligned = 0;
    if (term_frac >= acc_frac) {
        // The term is at least as fine as the register: drop its extra LSBs.
        aligned = detail::round_shift_right(term, term_frac - acc_frac, term_rounding_);
    } else {
        // The term is coarser: append zero LSBs. If even the shifted term would
        // reach 2^125, the result is far outside any 64-bit register, so it is
        // an overflow; handle it without forming the out-of-range value.
        const int k = acc_frac - term_frac;
        const detail::int128_t limit = detail::pow2(125 - k);
        if (term >= limit || term <= -limit) {
            ++overflows_;
            if (overflow_ == OverflowMode::Saturate) {
                raw_ = term > 0 ? format_.max_raw() : format_.min_raw();
            } else {
                raw_ = detail::wrap_to_format(
                    static_cast<detail::uint128_t>(raw_) + (static_cast<detail::uint128_t>(term) << k),
                    format_);
            }
            return;
        }
        aligned = term << k;
    }
    // |raw_| < 2^63 and |aligned| <= 2^126, so the exact sum fits in 128 bits.
    const Quantized result = detail::fit(static_cast<detail::int128_t>(raw_) + aligned, format_,
                                         overflow_);
    raw_ = result.raw;
    if (result.overflow) {
        ++overflows_;
    }
}

}  // namespace fxp
