#pragma once

// Q-format descriptors.
//
// A fixed-point number is an integer `raw` together with an implied binary
// point. Its real value is
//
//     value = raw * 2^-F
//
// where F is the number of fractional bits. The notation used throughout this
// project is
//
//     sQm.n : signed, 1 sign bit + m integer bits + n fractional bits
//     uQm.n : unsigned,           m integer bits + n fractional bits
//
// so sQ0.15 is the classic 16-bit "Q15" format with range [-1, 1 - 2^-15] and
// resolution (one LSB) of 2^-15. The integer-bit count may be negative: sQ-2.17
// is a 16-bit word whose largest magnitude is 2^-2, useful for small filter
// coefficients that would otherwise waste their top bits.
//
// Storage limits: words are carried in std::int64_t, so a signed format may be
// up to 64 bits wide and an unsigned one up to 63 bits. Fractional bits are
// limited to [0, 62]; this keeps the binary-point alignment of any two formats,
// and the full product of any two words, exact inside a 128-bit intermediate.

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fxp {

enum class Signedness : std::uint8_t { Unsigned, Signed };

/// Largest word length (sign bit included) of a signed format.
inline constexpr int kMaxSignedWordLength = 64;
/// Largest word length of an unsigned format (it must fit a non-negative int64).
inline constexpr int kMaxUnsignedWordLength = 63;
/// Largest number of fractional bits of any format.
inline constexpr int kMaxFractionalBits = 62;

/// Thrown when a format description is outside the supported limits.
class FormatError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

class QFormat {
public:
    /// The default format is sQ0.15 (Q15).
    constexpr QFormat() noexcept = default;

    /// Builds and validates a format; throws FormatError when out of limits.
    constexpr QFormat(int integer_bits, int fractional_bits,
                      Signedness signedness = Signedness::Signed)
        : integer_bits_(integer_bits), fractional_bits_(fractional_bits), signedness_(signedness) {
        if (fractional_bits < 0 || fractional_bits > kMaxFractionalBits) {
            throw FormatError("fractional bits must be within [0, 62]");
        }
        const int width = word_length();
        if (width < 1) {
            throw FormatError("word length must be at least one bit");
        }
        if (is_signed() && width > kMaxSignedWordLength) {
            throw FormatError("signed word length must not exceed 64 bits");
        }
        if (!is_signed() && width > kMaxUnsignedWordLength) {
            throw FormatError("unsigned word length must not exceed 63 bits");
        }
    }

    /// Builds a signed format of the given total width (sign bit included).
    [[nodiscard]] static constexpr QFormat signed_word(int word_length, int fractional_bits) {
        return QFormat(word_length - 1 - fractional_bits, fractional_bits, Signedness::Signed);
    }

    /// Builds an unsigned format of the given total width.
    [[nodiscard]] static constexpr QFormat unsigned_word(int word_length, int fractional_bits) {
        return QFormat(word_length - fractional_bits, fractional_bits, Signedness::Unsigned);
    }

    /// Parses "sQ3.12", "uQ4.12", "Q1.15", "s3.12", "Q15" (= sQ0.15), "sQ-2.17".
    [[nodiscard]] static QFormat parse(std::string_view text);

    [[nodiscard]] constexpr int integer_bits() const noexcept { return integer_bits_; }
    [[nodiscard]] constexpr int fractional_bits() const noexcept { return fractional_bits_; }
    [[nodiscard]] constexpr Signedness signedness() const noexcept { return signedness_; }
    [[nodiscard]] constexpr bool is_signed() const noexcept {
        return signedness_ == Signedness::Signed;
    }

    /// Total number of bits in the word, sign bit included.
    [[nodiscard]] constexpr int word_length() const noexcept {
        return (is_signed() ? 1 : 0) + integer_bits_ + fractional_bits_;
    }

    /// Largest representable raw integer: 2^(W-1) - 1 signed, 2^W - 1 unsigned.
    [[nodiscard]] constexpr std::int64_t max_raw() const noexcept {
        const int magnitude_bits = is_signed() ? word_length() - 1 : word_length();
        return static_cast<std::int64_t>((std::uint64_t{1} << magnitude_bits) - 1U);
    }

    /// Smallest representable raw integer: -2^(W-1) signed, 0 unsigned.
    [[nodiscard]] constexpr std::int64_t min_raw() const noexcept {
        return is_signed() ? -max_raw() - 1 : 0;
    }

    /// True when `raw` lies inside [min_raw(), max_raw()].
    [[nodiscard]] constexpr bool contains_raw(std::int64_t raw) const noexcept {
        return raw >= min_raw() && raw <= max_raw();
    }

    /// Weight of one LSB, 2^-F.
    [[nodiscard]] double resolution() const noexcept;
    /// Real value of max_raw().
    [[nodiscard]] double max_value() const noexcept;
    /// Real value of min_raw().
    [[nodiscard]] double min_value() const noexcept;

    /// Canonical text form, e.g. "sQ3.12".
    [[nodiscard]] std::string to_string() const;

    friend constexpr bool operator==(const QFormat&, const QFormat&) noexcept = default;

private:
    int integer_bits_ = 0;
    int fractional_bits_ = 15;
    Signedness signedness_ = Signedness::Signed;
};

/// Convenience constructors: sq(3, 12) == sQ3.12, uq(4, 12) == uQ4.12.
[[nodiscard]] constexpr QFormat sq(int integer_bits, int fractional_bits) {
    return QFormat(integer_bits, fractional_bits, Signedness::Signed);
}
[[nodiscard]] constexpr QFormat uq(int integer_bits, int fractional_bits) {
    return QFormat(integer_bits, fractional_bits, Signedness::Unsigned);
}

// ---------------------------------------------------------------------------
// Full-precision result formats (bit growth).
//
// These describe the smallest format that holds the *exact* result of an
// operation for every possible pair of operands. Hardware designers use the
// same rules to size adders and multipliers so that nothing is lost before an
// explicit rounding/saturation stage.
// ---------------------------------------------------------------------------

/// a + b: the binary points are aligned to max(Fa, Fb) fractional bits, and
/// one extra integer bit absorbs the carry out of the top: the sum of two
/// m-bit magnitudes needs m + 1 bits. The result is signed if either input is.
[[nodiscard]] constexpr QFormat add_result_format(QFormat a, QFormat b) {
    const int frac = a.fractional_bits() > b.fractional_bits() ? a.fractional_bits()
                                                               : b.fractional_bits();
    const int ints =
        (a.integer_bits() > b.integer_bits() ? a.integer_bits() : b.integer_bits()) + 1;
    const Signedness sign =
        (a.is_signed() || b.is_signed()) ? Signedness::Signed : Signedness::Unsigned;
    return QFormat(ints, frac, sign);
}

/// a - b: same alignment and carry bit as addition, but the result is always
/// signed because the difference of two unsigned values can be negative.
[[nodiscard]] constexpr QFormat sub_result_format(QFormat a, QFormat b) {
    const int frac = a.fractional_bits() > b.fractional_bits() ? a.fractional_bits()
                                                               : b.fractional_bits();
    const int ints =
        (a.integer_bits() > b.integer_bits() ? a.integer_bits() : b.integer_bits()) + 1;
    return QFormat(ints, frac, Signedness::Signed);
}

/// a * b: fractional bits add (2^-Fa * 2^-Fb = 2^-(Fa+Fb)) and so do word
/// lengths: a Wa x Wb multiplier yields a (Wa + Wb)-bit product. For two
/// signed operands that leaves Ia + Ib + 1 integer bits: the extra bit exists
/// only for the single corner case (-2^Ia) * (-2^Ib) = +2^(Ia+Ib), which is
/// why a Q15 x Q15 product is sQ1.30 rather than sQ0.30.
[[nodiscard]] constexpr QFormat mul_result_format(QFormat a, QFormat b) {
    const int frac = a.fractional_bits() + b.fractional_bits();
    const bool both_signed = a.is_signed() && b.is_signed();
    const int ints = a.integer_bits() + b.integer_bits() + (both_signed ? 1 : 0);
    const Signedness sign =
        (a.is_signed() || b.is_signed()) ? Signedness::Signed : Signedness::Unsigned;
    return QFormat(ints, frac, sign);
}

/// Widens a format by `guard_bits` extra integer bits (see accumulator.hpp).
[[nodiscard]] constexpr QFormat with_guard_bits(QFormat f, int guard_bits) {
    return QFormat(f.integer_bits() + guard_bits, f.fractional_bits(), f.signedness());
}

/// Number of guard bits that make a sum of `terms` values overflow-proof:
/// ceil(log2(terms)). Summing N values of magnitude < 2^m stays below N * 2^m,
/// which fits in m + ceil(log2 N) bits.
[[nodiscard]] constexpr int guard_bits_for(std::uint64_t terms) noexcept {
    int bits = 0;
    std::uint64_t capacity = 1;
    while (capacity < terms && bits < 64) {
        capacity <<= 1U;
        ++bits;
    }
    return bits;
}

}  // namespace fxp
