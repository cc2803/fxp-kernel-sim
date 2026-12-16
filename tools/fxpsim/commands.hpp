#pragma once

// fxpsim commands. Kept out of main.cpp so they can be unit-tested with
// in-memory streams.

#include <ostream>
#include <span>
#include <string>

namespace fxpsim {

/// Exit codes.
inline constexpr int kExitOk = 0;
inline constexpr int kExitMismatch = 1;  ///< `verify` found differing words
inline constexpr int kExitUsage = 2;     ///< bad command line
inline constexpr int kExitFailure = 3;   ///< runtime failure (I/O, invalid configuration)

/// Runs fxpsim with `args` (program name excluded), writing normal output to
/// `out` and diagnostics to `err`. Returns one of the exit codes above.
int run(std::span<const std::string> args, std::ostream& out, std::ostream& err);

/// The full usage text.
[[nodiscard]] std::string usage();

}  // namespace fxpsim
