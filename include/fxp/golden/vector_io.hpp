#pragma once

// Reading and writing test vectors in the formats hardware testbenches use.
//
//   hex  One word per line as two's-complement hex, zero padded to
//        ceil(W/4) digits: what Verilog's $readmemh loads. A W-bit word
//        occupies only its low W bits, so -1 in a 12-bit word is "fff".
//   bin  One word per line as W binary digits ($readmemb).
//   csv  index,raw,hex,value[,reference,error]: decimal and real values for
//        people and scripts (Python, MATLAB, spreadsheets).
//   raw  Packed little-endian binary: ceil(W/8) bytes per word, sign-extended
//        to whole bytes, for C/C++ or DPI testbenches that fread() stimuli.
//
// Text formats begin with "//" comment lines naming the Q format; $readmemh
// and $readmemb skip comments, and so does read_vector().

#include "fxp/arith.hpp"
#include "fxp/qformat.hpp"

#include <cstdint>
#include <istream>
#include <optional>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fxp::golden {

enum class VectorFormat : std::uint8_t { Hex, Bin, Csv, Raw };

[[nodiscard]] std::string_view to_string(VectorFormat format) noexcept;
[[nodiscard]] std::optional<VectorFormat> parse_vector_format(std::string_view text);
/// File extension including the dot: ".hex", ".bin", ".csv", ".raw".
[[nodiscard]] std::string_view file_extension(VectorFormat format) noexcept;
/// True for formats that must be opened in binary mode.
[[nodiscard]] bool is_binary(VectorFormat format) noexcept;

/// Thrown for malformed vector files or words that do not fit their format.
class VectorFormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Low W bits of `raw` as zero-padded lowercase hex (ceil(W/4) digits).
[[nodiscard]] std::string format_word_hex(raw_t raw, QFormat fmt);
/// Low W bits of `raw` as W binary digits.
[[nodiscard]] std::string format_word_bin(raw_t raw, QFormat fmt);

/// Parses a hex word written by format_word_hex (or any hex string whose
/// value fits in W bits) and sign-extends it for signed formats.
[[nodiscard]] raw_t parse_word_hex(std::string_view text, QFormat fmt);
/// Parses a binary word and sign-extends it for signed formats.
[[nodiscard]] raw_t parse_word_bin(std::string_view text, QFormat fmt);

struct WriteOptions {
    /// Text added as "//" comment lines at the top of text formats.
    std::string comment;
    /// Optional per-word reference values: csv adds reference and error columns.
    std::span<const double> reference;
};

/// Writes `words` (raw codes in `fmt`) to `out`. Throws VectorFormatError when
/// a word lies outside the format's range or the reference length differs.
void write_vector(std::ostream& out, std::span<const raw_t> words, QFormat fmt,
                  VectorFormat format, const WriteOptions& options = {});

/// Reads words written by write_vector (the csv reader uses the raw column).
[[nodiscard]] std::vector<raw_t> read_vector(std::istream& in, QFormat fmt, VectorFormat format);

}  // namespace fxp::golden
