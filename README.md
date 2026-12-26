# fxp-kernel-sim

[![CI](https://github.com/cc2803/fxp-kernel-sim/actions/workflows/ci.yml/badge.svg)](https://github.com/cc2803/fxp-kernel-sim/actions/workflows/ci.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

Bit-accurate fixed-point DSP and ML kernels for C++20, with a quantization error analyzer
and a golden-vector generator for RTL testbenches. The library has no third-party
dependencies.

| Component | Description |
|---|---|
| `fxp::Fixed<I, F>` | Fixed-point value with its Q format, rounding and overflow policy in the type |
| `fxp::kernels` | MAC, FIR, dot product and clamped activation, with `float` and `double` references |
| `fxp::analysis` | Reproducible stimuli, error metrics, and bit-width and guard-bit sweeps |
| `fxp::golden` | Test vector export and bit-exact verification |
| `fxpsim` | Command-line tool for all of the above |

## Features

- **Configurable Q formats.** Signed words up to 64 bits and unsigned words up to 63,
  chosen at compile time or at run time.
- **Explicit rounding and overflow.** Truncate, toward-zero, half-up and nearest-even
  rounding; wrapping or saturating overflow, with every kernel overflow counted.
- **Exact intermediates.** Arithmetic is carried out in 128 bits and rounded once, at the
  output stage.
- **Error analysis.** MSE, maximum and mean error, SNR, ENOB and overflow counts, reported
  as text or CSV.
- **Testbench-ready vectors.** Hex and binary files for `$readmemh` and `$readmemb`, CSV,
  raw binary, a JSON manifest and a SystemVerilog parameter header.
- **Sanitizer-tested.** The full test suite runs under AddressSanitizer and
  UndefinedBehaviorSanitizer with both GCC and Clang.

## Usage

### Command line

Measure how FIR accuracy changes with word length, for every rounding mode:

```sh
fxpsim sweep --kernel fir --range 6:24:2 --rounding all
```

Generate a set of golden vectors, then check a device's output against it:

```sh
fxpsim golden --kernel fir --length 256 --taps 16 --out golden/fir --vector-formats hex,bin,csv
fxpsim verify --expected golden/fir/fir_expected.hex --actual dut_out.hex --format sQ1.14
```

| Command | Purpose |
|---|---|
| `info` | Describe the range and resolution of a Q format |
| `quantize` | Quantize real values and show the raw words and errors |
| `sweep` | Measure error against word length or accumulator guard bits |
| `golden` | Export stimulus, coefficient and expected-output vectors |
| `verify` | Compare two vector files bit for bit; exits with status 1 on a mismatch |

Run `fxpsim --help` for the full list of options. The executable is built at
`build/release/tools/fxpsim/fxpsim`.

### Fixed-point types

```cpp
#include <fxp/fixed.hpp>

using Q15 = fxp::SQ<0, 15>;  // sQ0.15, nearest-even rounding, saturating

Q15 a = Q15::from_double(0.3);
Q15 b = Q15::from_double(-0.7);

auto product = a * b;                               // fxp::SQ<1, 30>, exact
Q15 result = fxp::fixed_cast<Q15>(product + product);  // rounds and saturates here
```

### Kernels

```cpp
#include <fxp/kernels/kernels.hpp>

std::vector<fxp::raw_t> samples = {16384, 8192, -8192, 4096};  // sQ0.15 words
std::vector<fxp::raw_t> taps = {8192, 16384, 8192};            // sQ0.15 words

fxp::kernels::KernelConfig config;  // sQ0.15 operands, nearest-even, saturating
config.output = fxp::sq(1, 14);
config.guard_bits = fxp::guard_bits_for(taps.size());

auto output = fxp::kernels::fir(samples, taps, config);
// output.raw:   sQ1.14 words
// output.stats: MAC operations, accumulator overflows, output overflows
```

## Installation

fxp-kernel-sim requires CMake 3.25 or later and a 64-bit C++20 compiler with `__int128`.

```cmake
include(FetchContent)
FetchContent_Declare(fxp_kernel_sim
    GIT_REPOSITORY https://github.com/cc2803/fxp-kernel-sim.git
    GIT_TAG        main)
FetchContent_MakeAvailable(fxp_kernel_sim)

target_link_libraries(my_app PRIVATE fxp::core)
```

### Supported platforms

| Platform | Compiler |
|---|---|
| Linux | GCC, Clang |
| Windows | GCC (MinGW-w64 UCRT) |

MSVC is not supported because it does not provide `__int128`. Other toolchains are not
currently tested.

## Results

SNR is measured against a `double` model that uses the unquantized stimuli, so it covers
input, coefficient and output quantization together. All results use seed 1.

### Word length and rounding

A 32-tap low-pass FIR filter over 4096 uniform samples, with equal input, coefficient and
output word lengths:

```sh
fxpsim sweep --kernel fir --range 8:24:4 --rounding all
```

| Bits | Truncate | Toward zero | Nearest even |
|---:|---:|---:|---:|
| 8 | 22.28 dB | 22.58 dB | 27.83 dB |
| 12 | 44.92 dB | 45.36 dB | 52.49 dB |
| 16 | 69.50 dB | 67.75 dB | 76.27 dB |
| 20 | 93.69 dB | 92.56 dB | 101.21 dB |
| 24 | 118.39 dB | 117.50 dB | 124.50 dB |

Each additional bit adds about 6 dB, as theory predicts. At 16 bits, truncation costs
6.8 dB compared with nearest-even rounding and leaves a mean error of −4.7e-05, against
−2.0e-07.

### Kernels

Nearest-even rounding with saturation:

| Kernel | 8 bits | 12 bits | 16 bits | 20 bits | `float` |
|---|---:|---:|---:|---:|---:|
| Dot product, 64 terms | 34.28 dB | 58.53 dB | 82.13 dB | 106.70 dB | 136.1 dB |
| MAC, 4096 terms | 44.38 dB | 68.80 dB | 92.47 dB | 116.84 dB | 124.2 dB |
| ReLU6 | 47.34 dB | 71.48 dB | 95.64 dB | – | 153.4 dB |

On the 4096-term MAC, a 22-bit fixed-point datapath reaches 127.1 dB and overtakes
`float`, which rounds its running sum at every step.

### Overflow

A near-full-scale sine through the 16-bit FIR filter with an `sQ0.15` output, where 4 of
4096 output samples overflow:

```sh
fxpsim sweep --kernel fir --stimulus sine --frequency 0.01 --amplitude 0.99 \
    --output sQ0.15 --range 16:16 --overflow all
```

| Overflow mode | Maximum error | SNR |
|---|---:|---:|
| Wrap | 2.000 | 20.97 dB |
| Saturate | 0.051 | 55.90 dB |

### Guard bits

A 64-term dot product on near-full-scale data, with a wrapping accumulator:

```sh
fxpsim sweep --kernel dot --axis guard --range 0:8 --amplitude 0.99 \
    --weight-amplitude 0.99 --output sQ7.8
```

| Guard bits | Accumulator overflows | SNR |
|---:|---:|---:|
| 0 | 768 | −1.10 dB |
| 1 | 151 | −0.71 dB |
| 2 or more | 0 | 66.39 dB |

The worst-case rule, ⌈log₂ 64⌉, calls for 6 guard bits; this data needs only 2.

## Golden vectors

`fxpsim golden` writes one set of files per run:

| File | Contents |
|---|---|
| `*_input`, `*_coeff`, `*_expected` | Vectors in each requested format (`.hex`, `.bin`, `.csv`, `.raw`) |
| `*_manifest.json` | Formats, policies, stimulus parameters, seed, overflow counts and accuracy |
| `*_params.svh` | SystemVerilog `localparam` definitions for widths, depths and file names |

Hex and binary files hold one two's-complement word per line:

```text
// sQ0.15, 16-bit words, 256 entries
// fir input vector; in=sQ0.15 coeff=sQ0.15 out=sQ1.14 guard=4 round=rne ovf=sat acc-ovf=wrap
2ec1
04b5
1113
e6f6
```

`fxpsim verify` reports each mismatching word. Here the output under test was generated
with truncation instead of nearest-even rounding:

```text
compared 256 words (256 expected, 256 actual) as sQ1.14
  mismatch at      1: expected ffe1 (-31) actual ffe0 (-32)
  mismatch at      2: expected ffdc (-36) actual ffdb (-37)
  mismatch at      4: expected 0100 (256) actual 00ff (255)
  ...
FAIL: 173 mismatching words
```

## Design

Every kernel that accumulates products follows the same datapath, and each point where
precision can be lost has an explicit policy:

```mermaid
flowchart LR
    x["Input"] --> mul["Multiply<br/>(exact)"]
    h["Coefficient"] --> mul
    mul --> acc["Accumulate<br/>(product width + guard bits)"]
    acc --> round["Round"]
    round --> fit["Wrap or saturate"]
    fit --> y["Output"]
```

- **Alignment.** Operands are shifted to a common binary point before they are added,
  which only appends zero bits.
- **Accumulation.** The accumulator keeps every fractional bit of the product. Guard bits
  add headroom, so a sum with enough of them is exact.
- **Rounding.** Truncation is free in hardware but biased toward negative infinity.
  Nearest-even rounding costs extra logic and is unbiased.
- **Overflow.** Wrapping turns a large positive value into a large negative one.
  Saturation limits the error to clipping.

## Usage notes

- `sQm.n` has `m` integer bits, `n` fractional bits and a separate sign bit, so `sQ0.15`
  is a 16-bit word. Unsigned formats are written `uQm.n`.
- Fractional bits are limited to 62, and the accumulator, including guard bits, must fit
  in 64 bits. Invalid configurations are rejected with an exception.
- The accumulator wraps on overflow by default, independently of the output stage. Set
  `accumulator_overflow` or `--acc-overflow` to change this.
- `verify` has been tested with simulated output only, not yet with an RTL simulator or
  hardware.

## Building from source

Building requires CMake 3.25 or later and Ninja. GoogleTest is downloaded during
configuration.

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
```

| Preset | Purpose |
|---|---|
| `release` | Optimized build (`-O3`) |
| `debug` | Debug build |
| `sanitize` | Tests under AddressSanitizer and UndefinedBehaviorSanitizer |
| `ci`, `ci-sanitize` | The builds used in CI, with warnings treated as errors |

MinGW has no sanitizer runtimes. There, the `sanitize` preset skips AddressSanitizer and
runs UndefinedBehaviorSanitizer in trap mode.

| CMake option | Default | Purpose |
|---|---|---|
| `FXP_BUILD_TESTS` | On for top-level builds | Build the test suite |
| `FXP_BUILD_TOOLS` | On for top-level builds | Build `fxpsim` |
| `FXP_WARNINGS_AS_ERRORS` | Off | Treat compiler warnings as errors |
| `FXP_SANITIZER_TESTS` | Empty | Sanitizers to build instrumented tests for |

## Documentation

The [documentation index](docs/00-index.md) links to a guide for each part of the project:
[build system](docs/01-build-system.md), [fixed-point core](docs/02-fixed-point-core.md),
[kernels](docs/03-kernels.md), [error analysis](docs/04-error-analysis.md),
[golden vectors](docs/05-golden-vectors.md) and [command line](docs/06-cli.md).

## Contributing

Issues and pull requests are welcome. Please format changes with the included
`.clang-format` and make sure the test suite passes.

## License

fxp-kernel-sim is released under the [MIT License](LICENSE).
