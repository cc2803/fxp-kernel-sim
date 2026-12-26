# Phase 3: compute kernels and reference models

Headers: `include/fxp/kernels/config.hpp`, `kernels.hpp`, `reference.hpp`.
Sources: `src/kernels/config.cpp`, `src/kernels/kernels.cpp`.

## The datapath model

Every fixed-point kernel models the same datapath, with three explicit quantisation points:

```
x (input format)  ──┐
                    ├─► multiplier ─► accumulator (+G guard bits) ─► round / fit ─► y (output format)
h (coeff format)  ──┘     exact        exact unless it overflows       explicit policy
```

The multiplier is exact because it produces the full product. The accumulator is the full product format plus `guard_bits`, so it is exact unless G is too small. That leaves the **output stage** as the only deliberate loss of precision. This is the standard way DSP and ML accelerators are built, and it means the error of a correctly sized kernel is bounded by ½ output LSB (for RNE or half-up rounding) relative to exact arithmetic on the quantised inputs.

## `KernelConfig`

```cpp
fxp::kernels::KernelConfig cfg;
cfg.input  = fxp::sq(0, 15);        // x words
cfg.coeff  = fxp::sq(0, 15);        // taps / weights / second operand
cfg.output = fxp::sq(4, 15);        // y words
cfg.guard_bits = 5;                 // accumulator = mul_result_format(input, coeff) + 5 integer bits
cfg.rounding = RoundingMode::RoundNearestEven;   // output stage, and quantising real stimuli
cfg.overflow = OverflowMode::Saturate;           // output stage, and quantising real stimuli
cfg.accumulator_overflow = OverflowMode::Wrap;   // inside the accumulator (adders usually wrap)
cfg.accumulator_format();           // sQ6.30 here
cfg.validate();                     // throws FormatError if the accumulator exceeds 64 bits
```

Each kernel returns a `KernelOutput { raw words, output format, KernelStats }`. `KernelStats` counts `mac_operations`, `accumulator_overflows` and `output_overflows`.

`quantize_vector()` and `dequantize_vector()` convert between real vectors and raw words. `quantize_vector` also reports how many inputs overflowed.

## The kernels

| Kernel | Function | Definition | Notes |
|--------|----------|------------|-------|
| MAC | `mac_stream(a, b, cfg)` | acc[n] = acc[n−1] + a[n]·b[n], y[n] = Q_out(acc[n]) | One MAC unit read out every cycle. Shows accumulator growth over time. |
| FIR | `fir(x, taps, cfg)` | y[n] = Q_out(Σ_k h[k]·x[n−k]), with x[m<0] = 0 | Direct form, one output per input, a fresh accumulation per output |
| Dot product | `dot_rows(W, cols, x, cfg)` | y[r] = Q_out(Σ_c W[r][c]·x[c]) | Row-major R×C weights: the matrix-vector product of a fully connected layer |
| Clamped activation | `clamped_activation(x, {lo, hi}, cfg)` | y = Q_out(clamp(x, lo, hi)) | ReLU6 is `{0, 6}`. Two comparators, then the output stage |

Details worth knowing:

- **FIR** feeds the taps through the *coefficient* format and the samples through the *input* format.
- **Activation bounds** are real numbers. They are quantised into the input format with the config's rounding and **saturation**, because a comparator constant cannot exceed the comparator's width. The output stage can still overflow, if the clamp range is wider than the output format's range, and that is counted.
- **Argument checks:** mismatched lengths, no taps, a non-rectangular weight matrix or `lo > hi` throw `std::invalid_argument`. An unrealisable config throws `FormatError`.

## Reference models (`reference.hpp`)

`fxp::reference::{mac_stream, fir, dot_rows, clamped_activation}<T>` are header-only and templated on the arithmetic type:

- `double` is the **ground truth**. Its rounding error (~1e-16 relative) is many orders of magnitude below any fixed-point LSB of interest.
- `float` is the **single-precision baseline**. The sweeps report it next to the fixed-point rows, which answers "is 16-bit fixed point better or worse than float32 here?".

## How it is tested (`tests/test_kernels.cpp`, 13 cases)

| Test | What it proves |
|------|----------------|
| `Fir.ImpulseResponseReproducesTheTaps` | an impulse of 0.5 returns exactly taps/2: indexing and the zero initial state are right |
| `Fir.WithinHalfLsbOfReferenceWhenGuardBitsSuffice` | 500 random samples, 31 random taps: every output is within ½ LSB of the double reference; the MAC count equals Σ min(n+1, T) |
| `DotRows.MatchesReferenceAndSingleRounding` | output == `quantize(double reference)` **exactly**, so the datapath rounds once and only once |
| `DotRows.MissingGuardBitsCorruptTheResult` | 64 products of ~1.0 in a wrapping `sQ1.30` register give garbage, with overflows counted; ⌈log2 64⌉ guard bits fix it |
| `MacStream.LastOutputEqualsDotProduct` | the streaming and batched paths agree bit for bit |
| `ClampedActivation.Relu6WithFormatConversion` | `sQ3.12 → uQ3.5` conversion with clamping is within ½ LSB |
| `ClampedActivation.ClampRangeWiderThanOutputOverflows` | output-stage overflow is detected |
| `Reference.FloatBaselineIsCloseButNotExact` | the float model differs from double by a small but non-zero amount |
