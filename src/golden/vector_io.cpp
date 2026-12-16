#include "fxp/golden/vector_io.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <format>
#include <string>
#include <system_error>

namespace fxp::golden {

namespace {

/// The low W bits of a word as an unsigned pattern (two's complement).
std::uint64_t to_pattern(raw_t raw, QFormat fmt) {
    if (!fmt.contains_raw(raw)) {
        throw VectorFormatError(std::format("word {} is outside the range of {}", raw,
                                            fmt.to_string()));
    }
    const int width = fmt.word_length();
    const std::uint64_t mask = width == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1U;
    return static_cast<std::uint64_t>(raw) & mask;
}

/// Reinterprets a W-bit pattern as a word of `fmt` (sign extension).
raw_t from_pattern(std::uint64_t pattern, QFormat fmt, std::string_view text) {
    const int width = fmt.word_length();
    if (width < 64 && (pattern >> width) != 0U) {
        throw VectorFormatError(std::format("'{}' does not fit a {}-bit word ({})", text, width,
                                            fmt.to_string()));
    }
    if (fmt.is_signed() && width < 64 && ((pattern >> (width - 1)) & 1U) != 0U) {
        pattern |= ~std::uint64_t{0} << width;  // sign-extend
    }
    return static_cast<raw_t>(pattern);
}

std::uint64_t parse_pattern(std::string_view text, int base) {
    if (text.empty()) {
        throw VectorFormatError("empty word");
    }
    std::uint64_t value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        throw VectorFormatError(std::format("'{}' is not a base-{} word", text, base));
    }
    return value;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
        s.remove_suffix(1);
    }
    return s;
}

int bytes_per_word(QFormat fmt) {
    return (fmt.word_length() + 7) / 8;
}

void write_comment(std::ostream& out, QFormat fmt, std::size_t count, const std::string& comment) {
    out << "// " << fmt.to_string() << ", " << fmt.word_length() << "-bit words, " << count
        << " entries\n";
    std::size_t start = 0;
    while (start < comment.size()) {
        const std::size_t end = comment.find('\n', start);
        const std::size_t stop = end == std::string::npos ? comment.size() : end;
        out << "// " << comment.substr(start, stop - start) << "\n";
        start = stop + 1;
    }
}

}  // namespace

std::string_view to_string(VectorFormat format) noexcept {
    switch (format) {
        case VectorFormat::Hex:
            return "hex";
        case VectorFormat::Bin:
            return "bin";
        case VectorFormat::Csv:
            return "csv";
        case VectorFormat::Raw:
            return "raw";
    }
    return "unknown";
}

std::optional<VectorFormat> parse_vector_format(std::string_view text) {
    std::string name(trim(text));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (name == "hex" || name == "readmemh") {
        return VectorFormat::Hex;
    }
    if (name == "bin" || name == "binary" || name == "readmemb") {
        return VectorFormat::Bin;
    }
    if (name == "csv" || name == "text" || name == "txt") {
        return VectorFormat::Csv;
    }
    if (name == "raw" || name == "packed") {
        return VectorFormat::Raw;
    }
    return std::nullopt;
}

std::string_view file_extension(VectorFormat format) noexcept {
    switch (format) {
        case VectorFormat::Hex:
            return ".hex";
        case VectorFormat::Bin:
            return ".bin";
        case VectorFormat::Csv:
            return ".csv";
        case VectorFormat::Raw:
            return ".raw";
    }
    return ".dat";
}

bool is_binary(VectorFormat format) noexcept {
    return format == VectorFormat::Raw;
}

std::string format_word_hex(raw_t raw, QFormat fmt) {
    const auto digits = static_cast<std::size_t>((fmt.word_length() + 3) / 4);
    std::string text = std::format("{:x}", to_pattern(raw, fmt));
    if (text.size() < digits) {
        text.insert(0, digits - text.size(), '0');
    }
    return text;
}

std::string format_word_bin(raw_t raw, QFormat fmt) {
    const std::uint64_t pattern = to_pattern(raw, fmt);
    const int width = fmt.word_length();
    std::string text(static_cast<std::size_t>(width), '0');
    for (int bit = 0; bit < width; ++bit) {
        if (((pattern >> bit) & 1U) != 0U) {
            text[static_cast<std::size_t>(width - 1 - bit)] = '1';
        }
    }
    return text;
}

raw_t parse_word_hex(std::string_view text, QFormat fmt) {
    text = trim(text);
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    return from_pattern(parse_pattern(text, 16), fmt, text);
}

raw_t parse_word_bin(std::string_view text, QFormat fmt) {
    text = trim(text);
    return from_pattern(parse_pattern(text, 2), fmt, text);
}

void write_vector(std::ostream& out, std::span<const raw_t> words, QFormat fmt,
                  VectorFormat format, const WriteOptions& options) {
    if (!options.reference.empty() && options.reference.size() != words.size()) {
        throw VectorFormatError("reference length differs from the number of words");
    }
    switch (format) {
        case VectorFormat::Hex:
            write_comment(out, fmt, words.size(), options.comment);
            for (const raw_t w : words) {
                out << format_word_hex(w, fmt) << '\n';
            }
            break;
        case VectorFormat::Bin:
            write_comment(out, fmt, words.size(), options.comment);
            for (const raw_t w : words) {
                out << format_word_bin(w, fmt) << '\n';
            }
            break;
        case VectorFormat::Csv: {
            write_comment(out, fmt, words.size(), options.comment);
            const bool with_ref = !options.reference.empty();
            out << "index,raw,hex,value" << (with_ref ? ",reference,error" : "") << '\n';
            for (std::size_t i = 0; i < words.size(); ++i) {
                const double value = to_double(words[i], fmt);
                out << std::format("{},{},{},{:.17g}", i, words[i], format_word_hex(words[i], fmt),
                                   value);
                if (with_ref) {
                    out << std::format(",{:.17g},{:.17g}", options.reference[i],
                                       value - options.reference[i]);
                }
                out << '\n';
            }
            break;
        }
        case VectorFormat::Raw: {
            const int nbytes = bytes_per_word(fmt);
            for (const raw_t w : words) {
                (void)to_pattern(w, fmt);  // range check
                const auto bits = static_cast<std::uint64_t>(w);  // sign-extended to 64 bits
                for (int b = 0; b < nbytes; ++b) {
                    out.put(static_cast<char>((bits >> (8 * b)) & 0xFFU));
                }
            }
            break;
        }
    }
    if (!out) {
        throw VectorFormatError("failed to write vector data");
    }
}

std::vector<raw_t> read_vector(std::istream& in, QFormat fmt, VectorFormat format) {
    std::vector<raw_t> words;
    if (format == VectorFormat::Raw) {
        const int nbytes = bytes_per_word(fmt);
        std::vector<char> buffer(static_cast<std::size_t>(nbytes));
        while (in.read(buffer.data(), nbytes)) {
            std::uint64_t bits = 0;
            for (int b = 0; b < nbytes; ++b) {
                bits |= static_cast<std::uint64_t>(static_cast<unsigned char>(
                            buffer[static_cast<std::size_t>(b)]))
                        << (8 * b);
            }
            const int width = fmt.word_length();
            const std::uint64_t mask =
                width == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1U;
            words.push_back(from_pattern(bits & mask, fmt, "raw word"));
        }
        if (in.gcount() != 0) {
            throw VectorFormatError("raw vector file ends with a partial word");
        }
        return words;
    }

    std::string line;
    bool header_seen = false;
    std::size_t line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        const std::string_view text = trim(line);
        if (text.empty() || text.starts_with("//")) {
            continue;
        }
        try {
            switch (format) {
                case VectorFormat::Hex:
                    words.push_back(parse_word_hex(text, fmt));
                    break;
                case VectorFormat::Bin:
                    words.push_back(parse_word_bin(text, fmt));
                    break;
                case VectorFormat::Csv: {
                    if (!header_seen) {
                        header_seen = true;
                        if (text.starts_with("index")) {
                            continue;
                        }
                    }
                    const std::size_t c1 = text.find(',');
                    const std::size_t c2 =
                        c1 == std::string_view::npos ? c1 : text.find(',', c1 + 1);
                    if (c2 == std::string_view::npos) {
                        throw VectorFormatError("expected index,raw,... columns");
                    }
                    const std::string_view field = text.substr(c1 + 1, c2 - c1 - 1);
                    raw_t value = 0;
                    const auto [ptr, ec] =
                        std::from_chars(field.data(), field.data() + field.size(), value);
                    if (ec != std::errc{} || ptr != field.data() + field.size()) {
                        throw VectorFormatError(std::format("'{}' is not a decimal word", field));
                    }
                    if (!fmt.contains_raw(value)) {
                        throw VectorFormatError(std::format("word {} is outside the range of {}",
                                                            value, fmt.to_string()));
                    }
                    words.push_back(value);
                    break;
                }
                case VectorFormat::Raw:
                    break;
            }
        } catch (const VectorFormatError& e) {
            throw VectorFormatError(std::format("line {}: {}", line_number, e.what()));
        }
    }
    return words;
}

}  // namespace fxp::golden
