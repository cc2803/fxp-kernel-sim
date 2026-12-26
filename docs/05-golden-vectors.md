# Phase 5: golden vectors and verification

Headers: `include/fxp/golden/vector_io.hpp`, `export.hpp`, `verify.hpp`.
Sources: `src/golden/*.cpp`.

## Why "golden" vectors

An RTL implementation of a kernel is verified by driving it with a stimulus file and comparing what it produces against an expected-output file. Those expected words come from this library's **bit-accurate fixed-point model**, not from the real-valued reference. An RTL design with the same formats and policies must therefore match them **exactly, with zero tolerance**. A single differing bit points to a real difference in rounding, overflow handling, alignment or accumulator width, which is precisely the class of bug that "within 1e-3 of float" checks miss.

## File formats (`vector_io.hpp`)

Every format stores each word as a **W-bit two's-complement** pattern. For example, −1 in a 12-bit word is `fff`, not `ffffffffffffffff`.

| Format | Extension | Line / record | Loaded by |
|--------|-----------|---------------|-----------|
| `hex` | `.hex` | one word, ⌈W/4⌉ lowercase hex digits | Verilog `$readmemh` |
| `bin` | `.bin` | one word, exactly W binary digits | Verilog `$readmemb` |
| `csv` | `.csv` | `index,raw,hex,value[,reference,error]` | Python, MATLAB, spreadsheets |
| `raw` | `.raw` | ⌈W/8⌉ bytes per word, little-endian, sign-extended to whole bytes | C/C++ or DPI-C testbenches (`fread`) |

The text formats begin with `//` comment lines. `$readmemh` and `$readmemb` skip them, and so does `read_vector()`:

```
// sQ0.11, 12-bit words, 64 entries
// fir expected vector; in=sQ0.11 coeff=sQ0.11 out=sQ1.10 guard=3 round=rne ovf=sat acc-ovf=wrap
00f
ff3
...
```

API:

- `format_word_hex` / `format_word_bin` / `parse_word_hex` / `parse_word_bin` handle single words. The parsers sign-extend and reject values wider than W bits.
- `write_vector(out, words, fmt, format, {comment, reference})` writes a whole vector. A word outside the format's range is a `VectorFormatError`.
- `read_vector(in, fmt, format)` is the inverse. Its errors carry line numbers.

## Golden sets (`export.hpp`)

```cpp
auto spec = /* ScenarioSpec */;
auto result = fxp::analysis::run_scenario(spec);
fxp::golden::ExportOptions opts;
opts.directory = "golden/fir";
opts.prefix = "fir";                       // file prefix and SystemVerilog identifier prefix
opts.formats = {VectorFormat::Hex, VectorFormat::Bin, VectorFormat::Csv};
auto summary = fxp::golden::export_golden(spec, result, opts);
```

This writes:

| File | Content |
|------|---------|
| `fir_input.<ext>` | stimulus words (input format) |
| `fir_coeff.<ext>` | taps, weights or MAC operand b (coefficient format); omitted for activation |
| `fir_expected.<ext>` | bit-exact expected output words; the csv adds the double reference and the error per sample |
| `fir_manifest.json` | generator version; kernel; all formats with width, integer and fractional bits and sign; rounding and overflow policies; stimulus kind, length, amplitude, frequency and **seed**; kernel parameters; counts; overflow counts; accuracy against the double reference |
| `fir_params.svh` | SystemVerilog `localparam`s, ready to `` `include `` |

Example `fir_params.svh` excerpt:

```systemverilog
localparam int    FIR_INPUT_WIDTH = 16;
localparam int    FIR_INPUT_FRAC  = 15;
localparam bit    FIR_INPUT_SIGNED = 1'b1;
localparam int    FIR_INPUT_DEPTH = 4096;
localparam string FIR_INPUT_HEX_FILE = "fir_input.hex";
...
localparam int    FIR_ACC_WIDTH = 36;
localparam int    FIR_GUARD_BITS = 4;
localparam int    FIR_TAPS = 32;
```

A testbench then needs only `$readmemh(FIR_INPUT_HEX_FILE, mem)` and a compare loop.

**Reproducibility.** The manifest records everything needed to regenerate the set: the seed plus the parameters. Stimuli come from the portable PRNG (phase 4), so regeneration is byte-identical, and a test exports a set twice to confirm it. The prefix must be a letter followed by letters, digits or underscores, because it also becomes the SystemVerilog identifier prefix.

The JSON is written by a small private `JsonWriter` (two-space indentation, string escaping). Non-finite numbers such as an infinite SNR are written as `null`, because JSON has no spelling for infinity.

## Verifying DUT output (`verify.hpp`)

```cpp
auto r = fxp::golden::verify_vectors(expected, actual, /*max_reported=*/16);
r.passed();          // same length and every word identical
r.mismatch_count;    // all mismatches are counted ...
r.first_mismatches;  // ... the first 16 are reported as {index, expected, actual}
```

The CLI's `verify` command (phase 6) wraps this so that you can check a simulator's dump file against `*_expected.hex` from the command line.

## How it is tested (`tests/test_golden.cpp`, 13 cases)

- Word formatting at 1-, 10-, 12- and 64-bit widths, including the 10-bit case where the top hex digit carries only 2 bits.
- Parsing with sign extension; rejection of over-wide or non-hex/non-binary input.
- **Round-trips** of min, max, 0 and 200 random words in all 4 formats, for 7 formats from 1 to 64 bits, signed and unsigned.
- The exact header-comment layout; csv reference and error columns; malformed files (bad hex, a partial raw word, an out-of-range csv word).
- A full export: the files exist, `expected.hex` and `coeff.raw` read back to the kernel's words, `input.raw` has the right size, and the manifest and `.svh` contain the expected entries.
- Byte-identical regeneration; no coefficient file for activation; prefix validation; the verifier's counting and reporting.

Two Windows-specific test issues were found and fixed:

- Input streams must be closed before `remove_all`, because Windows refuses to delete open files.
- Scratch directories get a random suffix, so the plain and sanitizer suites can run under `ctest --parallel` without colliding.
