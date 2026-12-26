# Phase 4: error analysis and bit-width sweeps

Headers: `include/fxp/analysis/rng.hpp`, `stimulus.hpp`, `metrics.hpp`, `scenario.hpp`, `sweep.hpp`, `report.hpp`.
Sources: `src/analysis/*.cpp`.

## 1. Deterministic stimuli

### Why not `<random>` distributions?

The engines in `<random>` (`std::mt19937_64`, …) are fully specified. The *distributions* (`uniform_real_distribution`, `normal_distribution`) are not: libstdc++, libc++ and the MSVC STL return different numbers for the same seed. Golden vectors have to regenerate identically on any machine, from the seed recorded in their manifest, so the project uses its own fully specified generator:

- `SplitMix64` expands a 64-bit seed into state. The test checks the reference output 0xE220A8397B1DCDAF for seed 0.
- `Xoshiro256` (xoshiro256** 1.0) is the generator itself. `uniform01()` uses the top 53 bits, `x >> 11` times 2^-53, so every value is an exact double in [0, 1). `normal()` uses Box–Muller.

### Generators (`stimulus.hpp`)

| `StimulusKind` | Signal |
|----------------|--------|
| `Uniform` | i.i.d. uniform in [−A, A) |
| `Gaussian` | i.i.d. normal, σ = A/3 (unclipped, so ~0.3% of samples exceed A and may saturate) |
| `Sine` | A·sin(2πfn + φ), with φ drawn from the seed |
| `Chirp` | linear frequency sweep from 0 to f cycles/sample over the length |

Two more generators:

- `lowpass_taps(T, fc)`: a Hamming-windowed sinc, normalised to unity DC gain. It gives realistic FIR coefficients: symmetric, with a large centre tap and small tails.
- `random_weights(n, A, seed)`: uniform weights for the dot-product and MAC kernels.

## 2. Error metrics (`metrics.hpp`)

With e[n] = actual[n] − reference[n]:

| Metric | Formula | Reading |
|--------|---------|---------|
| MSE / RMSE | mean(e²) / √MSE | quantisation-noise power |
| max \|err\| | max \|e\| | worst case; the tolerance a float-vs-fixed testbench needs |
| mean err | mean(e) | **bias**, e.g. the DC offset left by truncation |
| SNR (dB) | 10·log10(Σref² / Σe²) | +inf for zero error; −inf for a zero reference with non-zero error |
| ENOB | (SNR − 1.76) / 6.02 | effective number of bits |

The rule of thumb behind ENOB is that each extra fractional bit halves the LSB, which cuts noise power by 4×, i.e. **+6.02 dB per bit**. This holds until something else becomes the limit: overflow, coefficient quantisation, or the precision of the reference itself.

## 3. Scenarios (`scenario.hpp`)

A `ScenarioSpec` is one complete experiment: the kernel, the stimulus, kernel parameters (taps and cutoff, dot rows and length, weight amplitude, activation bounds) and a `KernelConfig`. `run_scenario()` then:

1. generates the real stimuli (`make_scenario_data`);
2. quantises them into the input and coefficient formats, counting overflows;
3. runs the bit-accurate kernel;
4. runs the `double` and `float` references on the **unquantised** stimuli;
5. computes `metrics` (fixed vs double) and `float_metrics` (float vs double).

Because the reference sees the ideal data, the error covers the *whole* fixed-point design: input quantisation, coefficient quantisation, accumulator overflow and output rounding. That is the number that matters when choosing word lengths.

Stimuli can be generated once and passed to `run_scenario(spec, data)` repeatedly. Sweeps do this so that every point sees identical data.

## 4. Sweeps (`sweep.hpp`)

| Axis | What changes | What stays fixed |
|------|--------------|------------------|
| `WordLength` (`bits`) | W of input, coefficient and output: `with_word_length(cfg, W)` | each format's **integer bits** and signedness, so the range is fixed and only resolution changes |
| `GuardBits` (`guard`) | accumulator guard bits | all formats |

Each axis value is run for every combination in `roundings × overflows`. `SweepResult` contains:

- one `SweepPoint` per run: the axis value, the config, the metrics, the `KernelStats` and the input/coefficient overflow counts;
- the float32 baseline.

`snr_slopes()` fits a least-squares line of SNR against W for each (rounding, overflow) series. It uses only points with finite SNR and **no overflow of any kind**, because only there is the noise pure quantisation noise. Theory predicts ≈ 6.02 dB/bit, and the test checks 6.02 ± 0.5 on a 31-tap FIR.

A word length too small for a format's integer part throws `FormatError` with a message naming the formats.

## 5. Reports (`report.hpp`)

`format_sweep_table()` prints one aligned row per point:

```
 bits     input     coeff    output round  ovf      acc        mse   max|err|   mean err   snr dB   enob  in-ovf acc-ovf out-ovf
```

It ends with the float32 baseline and the fitted slopes. `write_sweep_csv()` writes the same data with full precision for plotting. Non-finite SNR is written as `inf`.

## 6. How it is tested (`tests/test_analysis.cpp`, 17 cases)

- **RNG:** the reference value, determinism, seed sensitivity, and uniform/normal moments over 200k samples.
- **Stimuli:** amplitude bounds, regeneration equality, Gaussian σ = A/3, tap symmetry, unity DC gain, argument validation.
- **Metrics:** hand-computed values and the ±inf edge cases.
- **Scenarios:** all four kernels run end to end at above 60 dB with no output overflow. Over-range input amplitude is counted and destroys SNR, as expected.
- **Sweeps:**
  - SNR rises by more than 9 dB per 2-bit step, and the slope is 6.02 ± 0.5 dB/bit.
  - Truncation's mean error is negative and more than 5× RNE's.
  - The guard-bit sweep goes from accumulator overflow to none.
  - Bad specs are rejected.
- **Reports:** table and CSV structure.
