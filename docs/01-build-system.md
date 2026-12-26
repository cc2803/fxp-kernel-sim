# Phase 1: build system, sanitizers and CI

## What was built

| File | Purpose |
|------|---------|
| `CMakeLists.txt` | Top-level project: C++20, build options, sub-directories |
| `CMakePresets.json` | `release`, `debug`, `sanitize`, `ci`, `ci-sanitize` presets (Ninja) |
| `cmake/CompilerWarnings.cmake` | `fxp_target_defaults()`: warnings, `-O3` in Release, optional `-Werror` |
| `cmake/PlatformChecks.cmake` | `fxp_require_int128()`: fails configuration without `__int128` |
| `cmake/Sanitizers.cmake` | `fxp_resolve_sanitizer()`: probes which sanitizer flags actually work |
| `cmake/Dependencies.cmake` | GoogleTest 1.17.0 through FetchContent, pinned by SHA-256 |
| `src/CMakeLists.txt` | `fxp_add_core_library()` and the `fxp_core` static library |
| `tests/CMakeLists.txt` | `fxp_tests`, sanitizer test targets, `check` / `check-sanitizers` |
| `.github/workflows/ci.yml` | Linux {gcc, clang} × {release, sanitizers} plus Windows MinGW |

## Building

```powershell
cmake --preset release            # configure into build/release (-O3)
cmake --build --preset release
ctest --preset release            # every unit test
```

Other presets:

- `debug`: no optimisation, for stepping through code.
- `sanitize`: RelWithDebInfo, plus instrumented copies of the test suite (see below).
- `ci`: Release with `FXP_WARNINGS_AS_ERRORS=ON`, as CI runs it.
- `ci-sanitize`: `sanitize` with `-Werror`.

### Options

| Option | Default | Meaning |
|--------|---------|---------|
| `FXP_BUILD_TESTS` | ON when top-level | Build the GoogleTest suite |
| `FXP_BUILD_TOOLS` | ON when top-level | Build `fxpsim` (once `tools/` exists) |
| `FXP_WARNINGS_AS_ERRORS` | OFF | Add `-Werror` (or `/WX`) |
| `FXP_SANITIZER_TESTS` | empty | `address;undefined`: build instrumented test targets |

## Design decisions

### Warnings are per target, not global

`fxp_target_defaults(target)` applies `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast -Wcast-align -Wnon-virtual-dtor -Woverloaded-virtual -Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough` only to first-party targets. GoogleTest is fetched with `SYSTEM`, so its headers do not produce warnings in our code. The strict set, especially `-Wconversion`, forces every narrowing between integer widths to be written as an explicit `static_cast`. That is exactly what you want in an arithmetic library whose whole point is controlling bit widths.

`-O3` is added explicitly in Release (`$<$<CONFIG:Release>:-O3>`). CMake's default Release flags already contain it on GCC and Clang. Stating it explicitly documents the requirement and keeps it if those defaults change.

### `__int128` is a hard requirement

The arithmetic core holds intermediate results in a 128-bit integer, so that a 64×64-bit product, or an aligned sum, is exact before rounding (see phase 2). GCC and Clang provide `__int128` on every 64-bit target; MSVC does not. `fxp_require_int128()` therefore stops configuration with a clear message instead of letting compilation fail later.

### Sanitizer test targets

`FXP_SANITIZER_TESTS="address;undefined"` makes `tests/CMakeLists.txt` build, for each sanitizer:

- `fxp_core_<san>`: the core library recompiled with instrumentation, created by `fxp_add_core_library()` from the same source list as `fxp_core`;
- `fxp_tests_<san>`: the whole test suite linked against it.

These tests are registered in CTest with the label `sanitizer` and the name prefix `address.` / `undefined.`. You can run them with `ctest -L sanitizer` or `cmake --build <dir> --target check-sanitizers`.

The flags are **probed** rather than assumed (`fxp_resolve_sanitizer()`), because toolchains differ:

| Toolchain | AddressSanitizer | UndefinedBehaviorSanitizer |
|-----------|------------------|----------------------------|
| Linux GCC / Clang | full runtime | full runtime, `-fno-sanitize-recover=all` |
| MinGW-w64 GCC (this dev machine) | no `libasan`: target skipped with a warning | no `libubsan`: falls back to **trap mode** (`-fsanitize-trap=undefined`) |

In trap mode every UB check becomes an illegal-instruction trap. There is no diagnostic message, but the test process dies, so UB cannot pass silently. This was checked on the dev machine: a deliberate signed overflow ended in `Illegal instruction` (exit code 132).

### One source list, several library variants

`src/CMakeLists.txt` keeps `FXP_CORE_SOURCES` as absolute paths and exports it to the parent scope, so the test directory can call `fxp_add_core_library(fxp_core_address COMPILE_OPTIONS ...)` without repeating the list. Adding a source file to the library is therefore a one-line change.

## Continuous integration

`.github/workflows/ci.yml` runs on every pull request and on pushes to `main`:

| Job | Toolchain | Preset |
|-----|-----------|--------|
| `linux / gcc / ci` | GCC (ubuntu-24.04) | Release, `-Werror` |
| `linux / clang / ci` | Clang | Release, `-Werror` |
| `linux / gcc / ci-sanitize` | GCC | ASan + UBSan suites |
| `linux / clang / ci-sanitize` | Clang | ASan + UBSan suites |
| `windows / mingw-gcc / ci` | MSYS2 UCRT64 GCC | Release, `-Werror` (mirrors local development) |

Running two compilers pays off quickly. Clang's `-Wdouble-promotion` caught a `float` → `double` promotion from the `INFINITY` macro that GCC did not flag (fixed in PR #2).

## Git workflow

Each phase lives on its own branch (`chore/…`, `feat/…`), with several focused commits. Each is opened as a PR and squash-merged once all five CI jobs pass. Later branches are stacked on earlier ones and rebased onto `main` after each merge.
