# Phase 2: the fixed-point arithmetic core

Headers: `include/fxp/qformat.hpp`, `policies.hpp`, `arith.hpp`, `detail/int128.hpp`, `accumulator.hpp`, `fixed.hpp`.
Sources: `src/qformat.cpp`, `policies.cpp`, `arith.cpp`, `accumulator.cpp`.

## 1. Q formats

A fixed-point number is an integer `raw` with an implied binary point:

```
value = raw · 2^-F          (F = fractional bits)
```

| Notation | Layout | Word length W | Range | LSB |
|----------|--------|---------------|-------|-----|
| `sQm.n` | sign + m integer + n fractional | 1 + m + n | [-2^m, 2^m − 2^-n] | 2^-n |
| `uQm.n` | m integer + n fractional | m + n | [0, 2^m − 2^-n] | 2^-n |

Examples: `sQ0.15` is the classic 16-bit Q15 format, with range [−1, 1). `uQ4.12` is 16-bit with range [0, 16). `sQ-2.17` is a 16-bit word with |x| ≤ 0.25, which suits small filter coefficients that would otherwise waste their top bits.

```cpp
fxp::QFormat f = fxp::sq(3, 12);              // sQ3.12
auto g = fxp::QFormat::parse("uQ4.12");       // also "Q15", "s3.12", "sQ-2.17"
auto h = fxp::QFormat::signed_word(16, 15);   // = sQ0.15
f.max_raw(); f.min_raw(); f.resolution(); f.max_value(); f.to_string();
```

**Limits.** Signed words are at most 64 bits and unsigned words at most 63 bits (so every raw value fits a non-negative `int64`). Fractional bits must lie in [0, 62]. The constructor validates these limits and throws `fxp::FormatError`. Because it is `constexpr`, an invalid format inside a template argument is a *compile* error.

Why F ≤ 62: aligning two formats shifts a word left by at most 62 bits. A 64-bit word shifted by 62 bits still fits in 128 bits with headroom, so every alignment in the library is exact (see §3).

## 2. Bit growth: full-precision result formats

These rules give the smallest format that holds the exact result for **every** pair of operands. They are the same rules a hardware designer uses to size adders and multipliers.

| Operation | Fractional bits | Integer bits | Signed if |
|-----------|-----------------|--------------|-----------|
| `add_result_format(a, b)` | max(Fa, Fb): align binary points | max(Ia, Ib) + 1: carry bit | either is signed |
| `sub_result_format(a, b)` | max(Fa, Fb) | max(Ia, Ib) + 1 | always |
| `mul_result_format(a, b)` | Fa + Fb | Ia + Ib (+1 if both signed) | either is signed |
| `with_guard_bits(f, G)` | F | I + G | unchanged |

The multiplier rule gives Wa + Wb bits, i.e. a Wa×Wb multiplier produces a (Wa+Wb)-bit product. The surprising "+1" for two signed operands exists only for (−2^Ia)·(−2^Ib) = +2^(Ia+Ib). This is why Q15 × Q15 is `sQ1.30` rather than `sQ0.30`: (−1)·(−1) = +1 does not fit in [−1, 1).

`guard_bits_for(N)` returns ⌈log2 N⌉, the number of extra bits that make a sum of N terms overflow-proof.

## 3. The arithmetic pipeline (`arith.hpp`)

Every operation follows the same four stages as a hardware datapath:

```
1. Align   shift the coarser operand left to the finer binary point (exact: appends zero LSBs)
2. Compute exactly in a 128-bit intermediate
3. Round   drop the fractional bits the destination cannot hold      (RoundingMode)
4. Fit     place the integer part into the destination word           (OverflowMode)
```

```cpp
fxp::Quantized r = fxp::mul(a, fa, b, fb, out_fmt, RoundingMode::RoundNearestEven,
                            OverflowMode::Saturate);
// r.raw is always a valid word of out_fmt; r.overflow says whether stage 4 had to intervene
```

Available operations: `quantize(double)`, `to_double`, `requantize`, `add`, `sub`, `mul`, `negate`, `scale_pow2` (×2^k), `clamp_raw`. To get an exact result, pass the matching `*_result_format()` as the destination; those operations can then never round or overflow, and the tests check this exhaustively.

### Magnitude invariant

Every 128-bit intermediate satisfies |v| ≤ 2^126:

- raw words are below 2^63;
- a product of two of them is at most 2^126;
- alignment shifts are at most 62 bits, so aligned sums stay below 2^125 + 2^63.

The rounding code relies on this: for example, rounding never adds before shifting, so it cannot overflow.

### Rounding (`detail::round_shift_right`)

C++20 defines `>>` on negative signed integers as an arithmetic shift, which is **floor division** by 2^s. The rounder computes `floor_q = v >> s` and the remainder `v − (floor_q << s)`, which lies in [0, 2^s). That remainder is exactly the "discarded bits" field a hardware rounder sees. Each mode then decides whether to add 1:

| Mode | Rule | 2.5 | −2.5 | 2.75 | −2.25 | Hardware cost | Bias (k dropped bits) |
|------|------|-----|------|------|-------|---------------|-----------------------|
| `Truncate` | floor (drop the bits) | 2 | −3 | 2 | −3 | none: it is wiring | −½·(1 − 2^-k) LSB |
| `RoundTowardZero` | truncate the magnitude | 2 | −2 | 2 | −2 | sign-conditioned +1 | 0 on symmetric data, sign-correlated |
| `RoundHalfUp` | floor(x + ½) | 3 | −2 | 3 | −2 | one adder | +2^-(k+1) LSB |
| `RoundNearestEven` | nearest, ties to even | 2 | −2 | 3 | −2 | sticky bit + LSB | 0 (unbiased) |

The bias column is not a claim taken on trust. `RoundingBias.MatchesTheDocumentedBias` computes the mean error over every discarded-bit pattern and compares it with these closed forms to 1e-12.

Why bias matters: truncation's −½ LSB average error is a DC offset. In an accumulating structure such as an IIR filter, an integrator or a long FIR, that offset adds up. Phase 4 shows it directly as a negative `mean error` in the sweep tables.

### Overflow (`detail::fit`)

| Mode | Behaviour | Hardware | Effect on a signal |
|------|-----------|----------|--------------------|
| `Wrap` | keep the low W bits (two's complement) | free: a plain adder | a large positive value becomes a large negative one, which is catastrophic |
| `Saturate` | clamp to [min, max] | overflow detector + mux | bounded clipping error |

Wrap has one valuable property: modular addition is associative, so **intermediate wraps cancel**. If the final sum of a chain of additions fits, it is correct even if partial sums overflowed. Accumulators exploit this (see §4).

### Converting real values (`quantize`)

`x` is scaled by 2^F with `std::ldexp`, which is exact because only the exponent changes. The scaled value is then rounded with the same four rules, which `round_scaled()` implements in double precision with exact tie detection. Finally it is fitted. Special cases:

- **NaN** becomes 0, flagged as overflow.
- **±inf** becomes the extreme code, flagged as overflow, in either mode (a non-finite value has no modular image).
- **|scaled| ≥ 2^120**: saturates, or wraps to exactly 0, because such a double is a multiple of 2^68.

## 4. The guard-bit accumulator (`accumulator.hpp`)

```
|<- guard ->|<---------- full product width --------->|
| G G G G G | S I I I . F F F F F F F F F F F F F F F |
```

`Accumulator::format_for(a, b, G)` is `mul_result_format(a, b)` plus G integer bits. With G ≥ ⌈log2 N⌉ a sum of N products cannot overflow, and the only error in a dot product is the **single rounding** when the register is read out with `read(out_fmt, rounding, overflow)`. A typical DSP: the TI C54x pairs 16×16-bit products with a 40-bit accumulator, i.e. 32 + 8 guard bits, enough for 256 worst-case terms.

- `mac(a, fa, b, fb)` adds the exact product. `add(v, fv)` adds a bias term aligned to the register.
- Overflow events are counted: `overflow_count()`, `operation_count()`.
- In `Wrap` mode the tests show partial sums overflowing and the final result still coming out exactly right. In `Saturate` mode the clipped information is lost for good.
- If a term has more fractional bits than the register (a datapath that truncates products before accumulating), it is rounded with the accumulator's `term_rounding`.
- A coarse term that would exceed the 128-bit intermediate when aligned is reported as overflow and handled per policy, without ever forming the out-of-range value.

## 5. The typed layer: `Fixed<I, F, S, R, O>` (`fixed.hpp`)

```cpp
using Q15 = fxp::SQ<0, 15>;              // Fixed<0, 15, Signed, RNE, Saturate>
Q15 a = Q15::from_double(0.3), b = Q15::from_double(-0.7);
auto p = a * b;                           // fxp::SQ<1, 30>: exact product, bit growth in the type
auto s = p + p;                           // fxp::SQ<2, 30>: exact sum
Q15 y = fxp::fixed_cast<Q15>(s);          // the single, deliberate rounding + saturation point
```

- Binary operators are **exact**: they return the full-precision type and never round or overflow. Precision is lost only at `fixed_cast<To>` (which uses `To`'s policies) or at a compound assignment (`+=`, `-=`, `*=`, which narrow into the left operand's type). This mirrors how RTL is written: wide internal wires and one explicit quantisation point.
- The format is a `static constexpr QFormat`, so an impossible format, or a product wider than 64 bits, fails to compile.
- Everything except `from_double` / `to_double` is `constexpr`, and the test file checks several results with `static_assert`.
- The typed layer calls the same `fxp::add/sub/mul/requantize` as the runtime API, so the two cannot diverge. `Fixed.AgreesWithRuntimeArithmetic` checks this.
- Aliases: `SQ<I, F>`, `UQ<I, F>`, `Q7`, `Q15`, `Q31` (Q31 × Q31 = `SQ<1, 62>`, the widest exact product that fits in 64 bits).

## 6. How it is tested

59 cases across `test_qformat.cpp`, `test_rounding.cpp`, `test_arith.cpp`, `test_accumulator.cpp` and `test_fixed.cpp`:

| Property | How |
|----------|-----|
| Rounder correctness | **Exhaustive** over v ∈ [−2048, 2048] and s ∈ [0, 8], for all 4 modes, against an independent libm oracle (`floor`, `trunc`, `floor(x+½)`, `nearbyint`) |
| Rounding bias | Mean error over every discarded pattern equals the closed-form bias |
| Wrap semantics | Exhaustive against modular arithmetic for widths 1–10 |
| Bit-growth rules | Exhaustive: full-precision add, sub and mul never overflow and match exact real arithmetic, across mixed signedness and binary points |
| Extremes | 64-bit words, int64 min/max, shifts ≥ 127 bits, NaN/inf/1e300 inputs |
| Typed layer | `static_assert`s on result types and constexpr evaluation; parity with the runtime API |

The rounder has a subtle edge case, which these tests caught during development. For shifts of 127 bits or more, a quotient of exactly +½ (2^126 / 2^127) must round **up** under `RoundHalfUp`; the first draft returned 0.
