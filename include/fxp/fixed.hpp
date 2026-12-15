#pragma once

// Compile-time typed fixed-point values.
//
// Fixed<I, F, S, R, O> carries its Q format (sQI.F or uQI.F) and its rounding
// and overflow policies in the type, so mixing formats cannot happen by
// accident and the bit growth of every operation shows up in the types:
//
//     using Q15 = Fixed<0, 15>;                    // sQ0.15
//     Q15 a = Q15::from_double(0.5), b = ...;
//     auto p = a * b;                              // Fixed<1, 30>: exact product
//     auto s = p + p;                              // Fixed<2, 30>: exact sum
//     Q15 y = fixed_cast<Q15>(s);                  // rounding + saturation happen here, once
//
// The binary operators are exact: they return the full-precision result
// format (see qformat.hpp), so they never round and never overflow. Precision
// is lost only at an explicit fixed_cast<> or a compound assignment, which use
// the policies of the destination type. This mirrors how RTL is written: wide
// internal wires, and a single, deliberate quantisation point.
//
// All arithmetic shares the runtime implementation in arith.hpp, so typed and
// runtime-configured code produce bit-identical results.

#include "fxp/arith.hpp"
#include "fxp/policies.hpp"
#include "fxp/qformat.hpp"

#include <compare>
#include <concepts>
#include <type_traits>

namespace fxp {

template <int IntBits, int FracBits, Signedness S = Signedness::Signed,
          RoundingMode R = RoundingMode::RoundNearestEven, OverflowMode O = OverflowMode::Saturate>
class Fixed {
public:
    /// The Q format. Evaluated at compile time, so an invalid format is a
    /// compile error rather than a runtime exception.
    static constexpr QFormat format{IntBits, FracBits, S};
    static constexpr RoundingMode rounding = R;
    static constexpr OverflowMode overflow = O;

    constexpr Fixed() noexcept = default;

    /// Wraps a raw code. Codes outside the word are brought into range with
    /// this type's overflow policy, so a Fixed always holds a valid code.
    [[nodiscard]] static constexpr Fixed from_raw(raw_t raw) noexcept {
        Fixed out;
        out.raw_ = detail::fit(raw, format, O).raw;
        return out;
    }

    /// Quantizes a real number with this type's rounding and overflow policies.
    [[nodiscard]] static Fixed from_double(double value) noexcept {
        Fixed out;
        out.raw_ = quantize(value, format, R, O).raw;
        return out;
    }

    [[nodiscard]] static constexpr Fixed max() noexcept { return from_raw(format.max_raw()); }
    [[nodiscard]] static constexpr Fixed min() noexcept { return from_raw(format.min_raw()); }
    /// The smallest positive step, one LSB (2^-F).
    [[nodiscard]] static constexpr Fixed epsilon() noexcept { return from_raw(1); }

    [[nodiscard]] constexpr raw_t raw() const noexcept { return raw_; }
    [[nodiscard]] double to_double() const noexcept { return fxp::to_double(raw_, format); }

    /// Negation in the same format; -min() overflows and follows the policy.
    [[nodiscard]] constexpr Fixed operator-() const noexcept {
        return from_raw(negate(raw_, format, O).raw);
    }

    /// Compound assignment: exact operation, then narrowing to this type.
    template <typename Other>
    constexpr Fixed& operator+=(const Other& rhs) noexcept;
    template <typename Other>
    constexpr Fixed& operator-=(const Other& rhs) noexcept;
    template <typename Other>
    constexpr Fixed& operator*=(const Other& rhs) noexcept;

    friend constexpr bool operator==(const Fixed&, const Fixed&) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(const Fixed& a, const Fixed& b) noexcept {
        return a.raw_ <=> b.raw_;
    }

private:
    raw_t raw_ = 0;
};

// ---------------------------------------------------------------------------
// Type traits
// ---------------------------------------------------------------------------

template <typename T>
struct is_fixed : std::false_type {};

template <int I, int F, Signedness S, RoundingMode R, OverflowMode O>
struct is_fixed<Fixed<I, F, S, R, O>> : std::true_type {};

template <typename T>
concept FixedPoint = is_fixed<std::remove_cvref_t<T>>::value;

namespace detail {

template <FixedPoint A, FixedPoint B>
struct binary_result {
    static constexpr QFormat add_fmt = add_result_format(A::format, B::format);
    static constexpr QFormat sub_fmt = sub_result_format(A::format, B::format);
    static constexpr QFormat mul_fmt = mul_result_format(A::format, B::format);

    using add_type = Fixed<add_fmt.integer_bits(), add_fmt.fractional_bits(), add_fmt.signedness(),
                           A::rounding, A::overflow>;
    using sub_type = Fixed<sub_fmt.integer_bits(), sub_fmt.fractional_bits(), sub_fmt.signedness(),
                           A::rounding, A::overflow>;
    using mul_type = Fixed<mul_fmt.integer_bits(), mul_fmt.fractional_bits(), mul_fmt.signedness(),
                           A::rounding, A::overflow>;
};

}  // namespace detail

// ---------------------------------------------------------------------------
// Conversions
// ---------------------------------------------------------------------------

/// Requantizes `value` into `To` using To's rounding and overflow policies.
template <FixedPoint To, FixedPoint From>
[[nodiscard]] constexpr To fixed_cast(const From& value) noexcept {
    return To::from_raw(
        requantize(value.raw(), From::format, To::format, To::rounding, To::overflow).raw);
}

// ---------------------------------------------------------------------------
// Exact binary operators. The result type's policies are taken from the left
// operand; they only matter once the result is narrowed.
// ---------------------------------------------------------------------------

template <FixedPoint A, FixedPoint B>
[[nodiscard]] constexpr auto operator+(const A& a, const B& b) noexcept {
    using Result = typename detail::binary_result<A, B>::add_type;
    return Result::from_raw(
        add(a.raw(), A::format, b.raw(), B::format, Result::format, A::rounding, A::overflow).raw);
}

template <FixedPoint A, FixedPoint B>
[[nodiscard]] constexpr auto operator-(const A& a, const B& b) noexcept {
    using Result = typename detail::binary_result<A, B>::sub_type;
    return Result::from_raw(
        sub(a.raw(), A::format, b.raw(), B::format, Result::format, A::rounding, A::overflow).raw);
}

template <FixedPoint A, FixedPoint B>
[[nodiscard]] constexpr auto operator*(const A& a, const B& b) noexcept {
    using Result = typename detail::binary_result<A, B>::mul_type;
    return Result::from_raw(
        mul(a.raw(), A::format, b.raw(), B::format, Result::format, A::rounding, A::overflow).raw);
}

template <int I, int F, Signedness S, RoundingMode R, OverflowMode O>
template <typename Other>
constexpr Fixed<I, F, S, R, O>& Fixed<I, F, S, R, O>::operator+=(const Other& rhs) noexcept {
    static_assert(FixedPoint<Other>, "operand must be a Fixed type");
    raw_ = add(raw_, format, rhs.raw(), Other::format, format, R, O).raw;
    return *this;
}

template <int I, int F, Signedness S, RoundingMode R, OverflowMode O>
template <typename Other>
constexpr Fixed<I, F, S, R, O>& Fixed<I, F, S, R, O>::operator-=(const Other& rhs) noexcept {
    static_assert(FixedPoint<Other>, "operand must be a Fixed type");
    raw_ = sub(raw_, format, rhs.raw(), Other::format, format, R, O).raw;
    return *this;
}

template <int I, int F, Signedness S, RoundingMode R, OverflowMode O>
template <typename Other>
constexpr Fixed<I, F, S, R, O>& Fixed<I, F, S, R, O>::operator*=(const Other& rhs) noexcept {
    static_assert(FixedPoint<Other>, "operand must be a Fixed type");
    raw_ = mul(raw_, format, rhs.raw(), Other::format, format, R, O).raw;
    return *this;
}

// ---------------------------------------------------------------------------
// Common aliases
// ---------------------------------------------------------------------------

template <int I, int F, RoundingMode R = RoundingMode::RoundNearestEven,
          OverflowMode O = OverflowMode::Saturate>
using SQ = Fixed<I, F, Signedness::Signed, R, O>;

template <int I, int F, RoundingMode R = RoundingMode::RoundNearestEven,
          OverflowMode O = OverflowMode::Saturate>
using UQ = Fixed<I, F, Signedness::Unsigned, R, O>;

using Q7 = SQ<0, 7>;
using Q15 = SQ<0, 15>;
using Q31 = SQ<0, 31>;

}  // namespace fxp
