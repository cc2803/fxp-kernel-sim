# fxp-kernel-sim: developer documentation

There is one document per development phase, written as that phase landed. Each one covers what was built, why it was built that way, how to use it, and how it is tested.

| # | Phase | Document | Pull request |
|---|-------|----------|--------------|
| 1 | Build system, sanitizers, CI | [01-build-system.md](01-build-system.md) | #1 (merged) |
| 2 | Fixed-point arithmetic core | [02-fixed-point-core.md](02-fixed-point-core.md) | #2 (merged) |
| 3 | Compute kernels and reference models | [03-kernels.md](03-kernels.md) | #3 (merged) |
| 4 | Error analysis and bit-width sweeps | [04-error-analysis.md](04-error-analysis.md) | #4 (merged) |
| 5 | Golden vector export and verification | [05-golden-vectors.md](05-golden-vectors.md) | #5 (merged) |
| 6 | `fxpsim` command-line tool | [06-cli.md](06-cli.md) | #6 (merged) |

## Architecture at a glance

The library is layered. Each layer depends only on the layers listed above it.

```
include/fxp/
├── qformat.hpp, policies.hpp      formats (sQm.n / uQm.n), rounding and overflow modes
├── arith.hpp, detail/int128.hpp   bit-accurate raw arithmetic: align → compute → round → fit
├── accumulator.hpp                MAC register with guard bits
├── fixed.hpp                      compile-time typed Fixed<I, F, S, R, O>
├── kernels/                       MAC, FIR, dot product, clamped activation + float/double refs
├── analysis/                      stimuli, metrics, scenario runner, sweeps, reports
└── golden/                        test-vector I/O, golden-set export, DUT verification
tools/fxpsim/                      command-line front end (phase 6)
```

The data flow of an experiment:

```
StimulusSpec ─► real stimuli ─┬─► quantize ─► fixed-point kernel ─► raw output words ─┬─► golden vectors
                              │                                                       │
                              └─► double reference (ground truth) ────────────────────┴─► ErrorMetrics
                                  float reference (baseline)
```

## Conventions used across the code

- **Raw words** are `std::int64_t` (`fxp::raw_t`). A format describes how to read them: `value = raw · 2^-F`.
- **Precision loss is always explicit.** Every narrowing operation takes a `RoundingMode` and an `OverflowMode`. Nothing rounds implicitly.
- **Overflow is reported, not hidden.** Low-level operations return `Quantized{raw, overflow}`, and kernels count events in `KernelStats`.
- **Determinism.** Stimuli come from a fully specified PRNG, so results and exported vectors are reproducible across compilers and platforms.
