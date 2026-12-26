# Phase 6: the `fxpsim` command-line tool

Sources: `tools/fxpsim/cli.{hpp,cpp}` (argument parsing), `tools/fxpsim/commands.{hpp,cpp}` (commands), `tools/fxpsim/main.cpp`.
Binary: `build/<preset>/tools/fxpsim/fxpsim(.exe)`.

## Structure

`main.cpp` only forwards `argv` to `fxpsim::run(args, std::cout, std::cerr)`. All behaviour lives in the `fxpsim_cli` library and writes to `std::ostream&`, which lets the unit tests drive the real command code with in-memory streams. `tests/CMakeLists.txt` compiles the CLI sources into every test binary, so the **sanitizer suites cover the CLI as well**.

Parsing is two-stage:

1. `parse_args()` is purely syntactic. It produces the command, `--name value` / `--name=value` options, flags (`--help`, `--version`, `--no-svh`) and positionals. A missing value or a repeated option is a `UsageError`.
2. Each command calls `require_known_options()` with its own allow-list. A misspelt option such as `--kernal` is therefore an error, not something silently ignored.

Exit codes: `0` ok, `1` verify mismatch, `2` usage error (message plus a hint on stderr), `3` runtime error (I/O, impossible format).

## Commands

### `info <Q>...`

```
$ fxpsim info sQ0.15 sQ-2.17
sQ0.15
  signedness   signed
  word length  16 bits (1 sign + 0 integer + 15 fractional)
  resolution   3.051757812e-05 (2^-15)
  range        [-1, 0.9999694824]
  raw range    [-32768, 32767]  hex [8000, 7fff]
sQ-2.17
  ...
  word length  16 bits (1 sign + 15 stored bits; binary point 2 bits above the MSB)
  range        [-0.25, 0.2499923706]
```

### `quantize --format Q [--rounding R] [--overflow O] <x>...`

This command shows exactly what a real value becomes in hardware:

```
$ fxpsim quantize --format sQ3.4 --rounding trunc 2.53125 -2.53125
           value            raw                hex            quantized         error  flags
         2.53125             40                 28                  2.5   -3.1250e-02
        -2.53125            -41                 d7              -2.5625   -3.1250e-02
$ fxpsim quantize --format sQ3.4 --rounding rne 2.53125 -2.53125
         2.53125             40                 28                  2.5   -3.1250e-02
        -2.53125            -40                 d8                 -2.5   +3.1250e-02
```

Truncation rounds both values *down*, so the error has the same sign every time. That is the bias. Nearest-even rounding moves them in opposite directions.

### `sweep [scenario] [--axis bits|guard] [--range A:B[:S]] [--rounding list|all] [--overflow list|all] [--csv FILE]`

Runs a phase 4 sweep and prints the table. `--rounding` and `--overflow` accept comma lists or `all`. Default ranges:

- the `bits` axis runs 8:24:2;
- the `guard` axis runs from 0 to the auto guard bits + 2.

```
fxpsim sweep --kernel fir --range 6:24:2 --rounding all --csv results/fir_bits.csv
fxpsim sweep --kernel dot --axis guard --range 0:8 --amplitude 0.99 --weight-amplitude 0.99 --output sQ7.8
fxpsim sweep --kernel fir --output sQ0.15 --amplitude 0.99 --stimulus sine --overflow wrap,sat
```

### `golden [scenario] --out DIR [--prefix P] [--vector-formats hex,bin,csv,raw] [--no-svh]`

Runs the scenario once and exports a phase 5 golden set. It prints the config, word counts, overflow counts, accuracy and the list of files written. The prefix defaults to the kernel name.

```
fxpsim golden --kernel fir --length 256 --taps 16 --out golden/fir --vector-formats hex,bin,csv,raw
fxpsim golden --kernel act --length 64 --out golden/relu6 --prefix relu6
fxpsim golden --kernel dot --rows 8 --cols 16 --out golden/dot --prefix fc8x16
```

### `verify --expected F --actual F --format Q [--vector-format F] [--max-report N]`

Compares a DUT's output dump bit for bit. The vector format is taken from each file's extension (`.hex`, `.bin`, `.csv`, `.raw`) unless `--vector-format` overrides it. That means a simulator's `.raw` dump can be compared directly with an expected `.hex` file.

```
$ fxpsim verify --expected golden/fir/fir_expected.hex --actual dut_out.hex --format sQ1.14 --max-report 5
compared 256 words (256 expected, 256 actual) as sQ1.14
  mismatch at      1: expected ffe1 (-31) actual ffe0 (-32)
  mismatch at      2: expected ffdc (-36) actual ffdb (-37)
  ...
FAIL: 173 mismatching words          (exit code 1)
```

This example uses a stand-in "DUT" generated with truncation instead of RNE. Every mismatch is exactly 1 LSB low, which is the fingerprint of a rounding-mode bug.

## Scenario options and per-kernel defaults

| Option | Meaning | Default |
|--------|---------|---------|
| `--kernel mac\|fir\|dot\|act` | kernel | `fir` |
| `--input`, `--coeff`, `--output` | Q formats | per kernel (below) |
| `--guard N\|auto` | accumulator guard bits | `auto` = ⌈log2 terms⌉ (taps, cols or length) |
| `--rounding`, `--overflow` | output stage and stimulus quantisation | `rne`, `sat` |
| `--acc-overflow` | accumulator overflow | `wrap` |
| `--stimulus`, `--length`, `--amplitude`, `--frequency`, `--seed` | signal | `uniform`, 4096, per kernel, 0.0123 (chirp: 0.45), 1 |
| `--taps`, `--cutoff` | FIR design | 32, 0.1 |
| `--rows`, `--cols`, `--weight-amplitude` | dot shape and weights (also MAC operand b) | 256, 64, 0.5 |
| `--clamp LO:HI` | activation bounds | `0:6` (ReLU6) |

| Kernel | input | coeff | output | amplitude | Why this output |
|--------|-------|-------|--------|-----------|-----------------|
| `fir` | sQ0.15 | sQ0.15 | sQ1.14 | 0.9 | a unity-DC-gain low-pass with ripple can slightly exceed 1 |
| `dot` | sQ0.15 | sQ0.15 | sQ3.12 | 0.9 | 64 terms with \|w\| < 0.5: σ ≈ 1.2, so \|y\| < 8 |
| `mac` | sQ0.15 | sQ0.15 | sQ5.10 | 0.9 | a random walk of 4096 products: σ ≈ 9.6, so \|y\| < 32 |
| `act` | sQ3.12 | (unused) | uQ3.13 | 7.0 | ReLU6 output lies in [0, 6] |

In a word-length sweep the **integer bits of these formats stay fixed**, so the ranges above hold at every W.

## How it is tested (`tests/test_cli.cpp`, 11 cases)

- **Parser:** flags, `--a=b`, positionals, missing and repeated values, and every typed value parser (`8:24:4`, `-1:6`, `hex,,bin,`).
- **Invocation:** `--help`, `--version`, no command, an unknown command, and an unknown option (`--kernal`).
- **`info`:** the text, including negative integer bits; rejection of an invalid format.
- **`quantize`:** raw, hex and the OVERFLOW flag; rejection of a rounding list where a single mode is required.
- **`sweep`:** the table, slope line and CSV row count (header + 3 widths × 2 modes); the guard-axis default range; a clean error for an impossible width.
- **golden → verify round trip:**
  - PASS on identical files;
  - exit 1 with the exact index when one word of a dump is flipped;
  - `.hex` and `.raw` expected files decode to identical words;
  - only portable `/` separators in printed paths.
- **Argument errors** for `golden` and `verify`: a missing `--out`, a bad prefix, an unknown vector format, a missing file, a file with no extension.
