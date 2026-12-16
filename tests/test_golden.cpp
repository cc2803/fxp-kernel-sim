#include "fxp/analysis/scenario.hpp"
#include "fxp/golden/export.hpp"
#include "fxp/golden/vector_io.hpp"
#include "fxp/golden/verify.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

using fxp::QFormat;
using fxp::raw_t;
using fxp::sq;
using fxp::uq;
using fxp::golden::VectorFormat;
using fxp::golden::VectorFormatError;

constexpr VectorFormat kAllFormats[] = {VectorFormat::Hex, VectorFormat::Bin, VectorFormat::Csv,
                                        VectorFormat::Raw};

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// A fresh, empty directory under the system temp directory. The random
/// suffix keeps concurrent runs (plain and sanitizer suites under
/// `ctest --parallel`) from sharing a directory.
std::filesystem::path scratch_dir(const std::string& name) {
    std::random_device entropy;
    const auto dir = std::filesystem::temp_directory_path() /
                     ("fxp_golden_test_" + name + "_" + std::to_string(entropy()));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

TEST(WordFormat, HexIsTwosComplementPaddedToWidth) {
    const QFormat w12 = sq(3, 8);  // 12-bit
    EXPECT_EQ(fxp::golden::format_word_hex(-1, w12), "fff");
    EXPECT_EQ(fxp::golden::format_word_hex(1, w12), "001");
    EXPECT_EQ(fxp::golden::format_word_hex(-2048, w12), "800");
    EXPECT_EQ(fxp::golden::format_word_hex(2047, w12), "7ff");
    const QFormat w10 = sq(1, 8);  // 10-bit: 3 hex digits, top digit only 2 bits
    EXPECT_EQ(fxp::golden::format_word_hex(-1, w10), "3ff");
    EXPECT_EQ(fxp::golden::format_word_hex(std::numeric_limits<std::int64_t>::min(),
                                           QFormat::signed_word(64, 0)),
              "8000000000000000");
    EXPECT_THROW((void)fxp::golden::format_word_hex(4096, w12), VectorFormatError);
}

TEST(WordFormat, BinaryHasExactlyWidthDigits) {
    EXPECT_EQ(fxp::golden::format_word_bin(-3, sq(2, 3)), "111101");
    EXPECT_EQ(fxp::golden::format_word_bin(5, uq(4, 0)), "0101");
    EXPECT_EQ(fxp::golden::format_word_bin(-1, QFormat::signed_word(1, 0)), "1");
}

TEST(WordFormat, ParsingSignExtendsAndValidates) {
    const QFormat w12 = sq(3, 8);
    EXPECT_EQ(fxp::golden::parse_word_hex("fff", w12), -1);
    EXPECT_EQ(fxp::golden::parse_word_hex("0x800", w12), -2048);
    EXPECT_EQ(fxp::golden::parse_word_hex("7FF", w12), 2047);
    EXPECT_EQ(fxp::golden::parse_word_hex("fff", uq(12, 0)), 4095);
    EXPECT_EQ(fxp::golden::parse_word_bin("111101", sq(2, 3)), -3);
    EXPECT_THROW((void)fxp::golden::parse_word_hex("1000", w12), VectorFormatError);
    EXPECT_THROW((void)fxp::golden::parse_word_hex("xyz", w12), VectorFormatError);
    EXPECT_THROW((void)fxp::golden::parse_word_bin("102", w12), VectorFormatError);
    EXPECT_THROW((void)fxp::golden::parse_word_bin("", w12), VectorFormatError);
}

TEST(VectorIo, RoundTripsEveryFormatAndWidth) {
    std::mt19937_64 rng(11);
    for (const QFormat fmt : {QFormat::signed_word(1, 0), sq(0, 7), sq(3, 12), uq(4, 12),
                              sq(1, 22), QFormat::signed_word(64, 30),
                              QFormat::unsigned_word(63, 0)}) {
        std::vector<raw_t> words = {fmt.min_raw(), fmt.max_raw(), 0};
        const auto span = static_cast<std::uint64_t>(fmt.max_raw()) -
                          static_cast<std::uint64_t>(fmt.min_raw());
        for (int i = 0; i < 200; ++i) {
            const std::uint64_t offset = span == std::numeric_limits<std::uint64_t>::max()
                                             ? rng()
                                             : rng() % (span + 1U);
            words.push_back(static_cast<raw_t>(static_cast<std::uint64_t>(fmt.min_raw()) + offset));
        }
        for (const VectorFormat format : kAllFormats) {
            std::stringstream buffer(std::ios::in | std::ios::out | std::ios::binary);
            fxp::golden::write_vector(buffer, words, fmt, format, {"round trip", {}});
            buffer.seekg(0);
            EXPECT_EQ(fxp::golden::read_vector(buffer, fmt, format), words)
                << fmt.to_string() << " " << to_string(format);
        }
    }
}

TEST(VectorIo, TextFormatsCarryHeaderComments) {
    std::ostringstream out;
    const std::vector<raw_t> words = {1, -1};
    fxp::golden::write_vector(out, words, sq(0, 7), VectorFormat::Hex, {"line one\nline two", {}});
    EXPECT_EQ(out.str(), "// sQ0.7, 8-bit words, 2 entries\n// line one\n// line two\n01\nff\n");
}

TEST(VectorIo, CsvCarriesReferenceAndError) {
    std::ostringstream out;
    const std::vector<raw_t> words = {64};  // 0.5 in sQ0.7
    const std::vector<double> ref = {0.49};
    fxp::golden::write_vector(out, words, sq(0, 7), VectorFormat::Csv, {"", ref});
    const std::string text = out.str();
    EXPECT_NE(text.find("index,raw,hex,value,reference,error"), std::string::npos);
    EXPECT_NE(text.find("0,64,40,0.5,0.48999999999999999,"), std::string::npos);
    const std::vector<double> wrong_length = {0.1, 0.2};
    EXPECT_THROW(fxp::golden::write_vector(out, words, sq(0, 7), VectorFormat::Csv,
                                           {"", wrong_length}),
                 VectorFormatError);
}

TEST(VectorIo, ReadRejectsMalformedInput) {
    std::istringstream bad_hex("// header\n00\nzz\n");
    EXPECT_THROW((void)fxp::golden::read_vector(bad_hex, sq(0, 7), VectorFormat::Hex),
                 VectorFormatError);
    std::istringstream partial_raw(std::string("\x01\x00\x02", 3));
    EXPECT_THROW((void)fxp::golden::read_vector(partial_raw, sq(0, 15), VectorFormat::Raw),
                 VectorFormatError);
    std::istringstream bad_csv("index,raw\n0,999\n");
    EXPECT_THROW((void)fxp::golden::read_vector(bad_csv, sq(0, 7), VectorFormat::Csv),
                 VectorFormatError);
}

TEST(VectorIo, FormatNames) {
    for (const VectorFormat f : kAllFormats) {
        EXPECT_EQ(fxp::golden::parse_vector_format(to_string(f)), f);
        EXPECT_EQ(fxp::golden::file_extension(f).front(), '.');
    }
    EXPECT_EQ(fxp::golden::parse_vector_format("readmemh"), VectorFormat::Hex);
    EXPECT_FALSE(fxp::golden::parse_vector_format("xml").has_value());
    EXPECT_TRUE(fxp::golden::is_binary(VectorFormat::Raw));
    EXPECT_FALSE(fxp::golden::is_binary(VectorFormat::Hex));
}

fxp::analysis::ScenarioSpec small_fir() {
    fxp::analysis::ScenarioSpec spec;
    spec.kernel = fxp::kernels::KernelKind::Fir;
    spec.stimulus.length = 64;
    spec.stimulus.seed = 3;
    spec.taps = 8;
    spec.config.input = sq(0, 11);
    spec.config.coeff = sq(0, 11);
    spec.config.output = sq(1, 10);
    spec.config.guard_bits = 3;
    return spec;
}

TEST(GoldenExport, WritesVectorsManifestAndHeader) {
    const auto spec = small_fir();
    const auto result = fxp::analysis::run_scenario(spec);
    fxp::golden::ExportOptions opts;
    opts.directory = scratch_dir("export");
    opts.prefix = "fir8";
    opts.formats = {VectorFormat::Hex, VectorFormat::Raw, VectorFormat::Csv};
    const auto summary = fxp::golden::export_golden(spec, result, opts);

    ASSERT_EQ(summary.vectors.size(), 9U);  // 3 roles x 3 formats
    for (const auto& f : summary.vectors) {
        EXPECT_TRUE(std::filesystem::exists(f.path)) << f.path;
    }
    {
        // Scoped so the files are closed before the directory is removed
        // (Windows cannot delete open files).
        std::ifstream expected(opts.directory / "fir8_expected.hex");
        EXPECT_EQ(fxp::golden::read_vector(expected, spec.config.output, VectorFormat::Hex),
                  result.output.raw);
        std::ifstream coeff(opts.directory / "fir8_coeff.raw", std::ios::binary);
        EXPECT_EQ(fxp::golden::read_vector(coeff, spec.config.coeff, VectorFormat::Raw),
                  result.coeff.raw);
    }
    EXPECT_EQ(std::filesystem::file_size(opts.directory / "fir8_input.raw"), 64U * 2U);

    const std::string manifest = read_file(summary.manifest);
    EXPECT_NE(manifest.find("\"kernel\": \"fir\""), std::string::npos);
    EXPECT_NE(manifest.find("\"q\": \"sQ0.11\""), std::string::npos);
    EXPECT_NE(manifest.find("\"seed\": 3"), std::string::npos);
    EXPECT_NE(manifest.find("\"path\": \"fir8_expected.csv\""), std::string::npos);
    EXPECT_NE(manifest.find("\"taps\": 8"), std::string::npos);

    const std::string svh = read_file(summary.sv_header);
    EXPECT_NE(svh.find("localparam int    FIR8_INPUT_WIDTH = 12;"), std::string::npos);
    EXPECT_NE(svh.find("localparam int    FIR8_EXPECTED_DEPTH = 64;"), std::string::npos);
    EXPECT_NE(svh.find("FIR8_INPUT_HEX_FILE = \"fir8_input.hex\""), std::string::npos);
    EXPECT_NE(svh.find("FIR8_TAPS = 8;"), std::string::npos);
    std::filesystem::remove_all(opts.directory);
}

TEST(GoldenExport, RegenerationIsByteIdentical) {
    const auto spec = small_fir();
    fxp::golden::ExportOptions a;
    a.directory = scratch_dir("regen_a");
    fxp::golden::ExportOptions b = a;
    b.directory = scratch_dir("regen_b");
    const auto sa = fxp::golden::export_golden(spec, fxp::analysis::run_scenario(spec), a);
    const auto sb = fxp::golden::export_golden(spec, fxp::analysis::run_scenario(spec), b);
    ASSERT_EQ(sa.vectors.size(), sb.vectors.size());
    for (std::size_t i = 0; i < sa.vectors.size(); ++i) {
        EXPECT_EQ(read_file(sa.vectors[i].path), read_file(sb.vectors[i].path));
    }
    EXPECT_EQ(read_file(sa.manifest), read_file(sb.manifest));
    std::filesystem::remove_all(a.directory);
    std::filesystem::remove_all(b.directory);
}

TEST(GoldenExport, ActivationHasNoCoefficientFile) {
    auto spec = small_fir();
    spec.kernel = fxp::kernels::KernelKind::Activation;
    fxp::golden::ExportOptions opts;
    opts.directory = scratch_dir("act");
    opts.formats = {VectorFormat::Bin};
    opts.write_sv_header = false;
    const auto summary =
        fxp::golden::export_golden(spec, fxp::analysis::run_scenario(spec), opts);
    EXPECT_EQ(summary.vectors.size(), 2U);
    EXPECT_TRUE(summary.sv_header.empty());
    EXPECT_FALSE(std::filesystem::exists(opts.directory / "golden_coeff.bin"));
    std::filesystem::remove_all(opts.directory);
}

TEST(GoldenExport, RejectsBadOptions) {
    const auto spec = small_fir();
    const auto result = fxp::analysis::run_scenario(spec);
    fxp::golden::ExportOptions opts;
    opts.directory = scratch_dir("bad");
    for (const std::string bad : {"", "1abc", "has-dash", "sp ace"}) {
        opts.prefix = bad;
        EXPECT_THROW((void)fxp::golden::export_golden(spec, result, opts), std::invalid_argument)
            << bad;
    }
    opts.prefix = "ok_1";
    opts.formats.clear();
    EXPECT_THROW((void)fxp::golden::export_golden(spec, result, opts), std::invalid_argument);
    std::filesystem::remove_all(opts.directory);
}

TEST(Verify, CountsAndReportsMismatches) {
    const std::vector<raw_t> expected = {1, 2, 3, 4, 5};
    EXPECT_TRUE(fxp::golden::verify_vectors(expected, expected).passed());
    const std::vector<raw_t> actual = {1, 0, 3, 0, 0};
    const auto r = fxp::golden::verify_vectors(expected, actual, 2);
    EXPECT_FALSE(r.passed());
    EXPECT_EQ(r.mismatch_count, 3U);
    ASSERT_EQ(r.first_mismatches.size(), 2U);
    EXPECT_EQ(r.first_mismatches[0].index, 1U);
    EXPECT_EQ(r.first_mismatches[0].expected, 2);
    EXPECT_EQ(r.first_mismatches[0].actual, 0);
    const std::vector<raw_t> shorter = {1, 2, 3};
    const auto s = fxp::golden::verify_vectors(expected, shorter);
    EXPECT_EQ(s.mismatch_count, 0U);
    EXPECT_FALSE(s.passed());
    EXPECT_EQ(s.compared, 3U);
}

}  // namespace
