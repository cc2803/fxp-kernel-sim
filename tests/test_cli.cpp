// End-to-end tests of the fxpsim command layer, driven through in-memory
// streams exactly as main() drives it through std::cout / std::cerr.

#include "cli.hpp"
#include "commands.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct CliResult {
    int code;
    std::string out;
    std::string err;
};

CliResult invoke(std::vector<std::string> args) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = fxpsim::run(args, out, err);
    return {code, out.str(), err.str()};
}

std::filesystem::path scratch_dir(const std::string& name) {
    std::random_device entropy;
    const auto dir = std::filesystem::temp_directory_path() /
                     ("fxpsim_test_" + name + "_" + std::to_string(entropy()));
    std::filesystem::remove_all(dir);
    return dir;
}

// ---------------------------------------------------------------------------
// Argument parsing
// ---------------------------------------------------------------------------

TEST(CliArgs, OptionsFlagsAndPositionals) {
    const std::vector<std::string> flags = {"help", "no-svh"};
    const std::vector<std::string> args = {"golden", "--out", "dir", "--prefix=p", "--no-svh",
                                           "extra"};
    const auto parsed = fxpsim::parse_args(args, flags);
    EXPECT_EQ(parsed.command, "golden");
    EXPECT_EQ(parsed.get("out", ""), "dir");
    EXPECT_EQ(parsed.get("prefix", ""), "p");
    EXPECT_TRUE(parsed.has("no-svh"));
    EXPECT_EQ(parsed.get("missing", "fallback"), "fallback");
    ASSERT_EQ(parsed.positionals.size(), 1U);
    EXPECT_EQ(parsed.positionals[0], "extra");
}

TEST(CliArgs, Errors) {
    const std::vector<std::string> flags = {"help"};
    const std::vector<std::string> missing = {"sweep", "--range"};
    EXPECT_THROW((void)fxpsim::parse_args(missing, flags), fxpsim::UsageError);
    const std::vector<std::string> repeated = {"sweep", "--seed", "1", "--seed", "2"};
    EXPECT_THROW((void)fxpsim::parse_args(repeated, flags), fxpsim::UsageError);
    const std::vector<std::string> early = {"--seed", "1", "sweep"};
    EXPECT_THROW((void)fxpsim::parse_args(early, flags), fxpsim::UsageError);
}

TEST(CliArgs, ValueParsers) {
    EXPECT_EQ(fxpsim::parse_int("-12", "x"), -12);
    EXPECT_THROW((void)fxpsim::parse_int("12a", "x"), fxpsim::UsageError);
    EXPECT_EQ(fxpsim::parse_u64("4096", "x"), 4096U);
    EXPECT_THROW((void)fxpsim::parse_u64("-1", "x"), fxpsim::UsageError);
    EXPECT_DOUBLE_EQ(fxpsim::parse_double("-1e-3", "x"), -1e-3);
    EXPECT_THROW((void)fxpsim::parse_double("0.5x", "x"), fxpsim::UsageError);
    EXPECT_EQ(fxpsim::split_list("hex,,bin,"), (std::vector<std::string>{"hex", "bin"}));

    const auto r = fxpsim::parse_range("8:24:4", "r");
    EXPECT_EQ(r.first, 8);
    EXPECT_EQ(r.last, 24);
    EXPECT_EQ(r.step, 4);
    EXPECT_EQ(fxpsim::parse_range("5", "r").last, 5);
    EXPECT_EQ(fxpsim::parse_range("2:6", "r").step, 1);
    EXPECT_THROW((void)fxpsim::parse_range("9:3", "r"), fxpsim::UsageError);
    EXPECT_THROW((void)fxpsim::parse_range("1:3:0", "r"), fxpsim::UsageError);
    EXPECT_EQ(fxpsim::parse_pair("-1:6", "c"), (std::pair<double, double>{-1.0, 6.0}));
    EXPECT_THROW((void)fxpsim::parse_pair("6", "c"), fxpsim::UsageError);
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

TEST(Cli, HelpVersionAndBadInvocations) {
    EXPECT_EQ(invoke({"--help"}).code, fxpsim::kExitOk);
    EXPECT_NE(invoke({"--help"}).out.find("commands:"), std::string::npos);
    const CliResult version = invoke({"--version"});
    EXPECT_EQ(version.code, fxpsim::kExitOk);
    EXPECT_NE(version.out.find("fxp-kernel-sim"), std::string::npos);
    EXPECT_EQ(invoke({}).code, fxpsim::kExitUsage);
    const CliResult unknown = invoke({"frobnicate"});
    EXPECT_EQ(unknown.code, fxpsim::kExitUsage);
    EXPECT_NE(unknown.err.find("unknown command"), std::string::npos);
    const CliResult typo = invoke({"sweep", "--kernal", "fir"});
    EXPECT_EQ(typo.code, fxpsim::kExitUsage);
    EXPECT_NE(typo.err.find("--kernal"), std::string::npos);
}

TEST(Cli, Info) {
    const CliResult r = invoke({"info", "sQ3.12", "uQ0.8"});
    ASSERT_EQ(r.code, fxpsim::kExitOk) << r.err;
    EXPECT_NE(r.out.find("16 bits (1 sign + 3 integer + 12 fractional)"), std::string::npos);
    EXPECT_NE(r.out.find("hex [8000, 7fff]"), std::string::npos);
    EXPECT_NE(r.out.find("range        [0, 0.99609375]"), std::string::npos);
    const CliResult negative = invoke({"info", "sQ-2.17"});
    EXPECT_NE(negative.out.find("16 bits (1 sign + 15 stored bits; binary point 2 bits above the MSB)"),
              std::string::npos)
        << negative.out;
    EXPECT_EQ(invoke({"info", "sQ99.0"}).code, fxpsim::kExitUsage);
    EXPECT_EQ(invoke({"info"}).code, fxpsim::kExitUsage);
}

TEST(Cli, Quantize) {
    const CliResult r = invoke({"quantize", "--format", "sQ0.15", "--rounding", "trunc", "0.5", "-1.5"});
    ASSERT_EQ(r.code, fxpsim::kExitOk) << r.err;
    EXPECT_NE(r.out.find("16384"), std::string::npos);
    EXPECT_NE(r.out.find("4000"), std::string::npos);
    EXPECT_NE(r.out.find("OVERFLOW"), std::string::npos);
    EXPECT_EQ(invoke({"quantize", "0.5"}).code, fxpsim::kExitUsage);
    EXPECT_EQ(invoke({"quantize", "--format", "Q15", "--rounding", "rne,trunc", "0.5"}).code,
              fxpsim::kExitUsage);
}

TEST(Cli, SweepPrintsTableAndWritesCsv) {
    const auto dir = scratch_dir("sweep");
    const auto csv = dir / "fir.csv";
    const CliResult r = invoke({"sweep", "--kernel", "fir", "--length", "512", "--range", "10:14:2",
                          "--rounding", "trunc,rne", "--csv", csv.string()});
    ASSERT_EQ(r.code, fxpsim::kExitOk) << r.err;
    EXPECT_NE(r.out.find("kernel=fir taps=32"), std::string::npos);
    EXPECT_NE(r.out.find("snr dB"), std::string::npos);
    EXPECT_NE(r.out.find("dB/bit"), std::string::npos);
    ASSERT_TRUE(std::filesystem::exists(csv));
    {
        std::ifstream in(csv);
        std::string line;
        int lines = 0;
        while (std::getline(in, line)) {
            ++lines;
        }
        EXPECT_EQ(lines, 1 + 3 * 2);  // header + 3 widths x 2 rounding modes
    }
    std::filesystem::remove_all(dir);
}

TEST(Cli, GuardSweepDefaultsAroundTheAutoGuardBits) {
    const CliResult r = invoke({"sweep", "--kernel", "dot", "--rows", "16", "--axis", "guard"});
    ASSERT_EQ(r.code, fxpsim::kExitOk) << r.err;
    EXPECT_NE(r.out.find("guard"), std::string::npos);
    // auto = ceil(log2 64) = 6 guard bits; the default range runs to 6 + 2 = 8.
    EXPECT_NE(r.out.find("sQ9.30"), std::string::npos);
    EXPECT_EQ(r.out.find("sQ10.30"), std::string::npos);
}

TEST(Cli, SweepRejectsImpossibleWidths) {
    const CliResult r = invoke({"sweep", "--kernel", "act", "--range", "3:4"});
    EXPECT_EQ(r.code, fxpsim::kExitFailure);
    EXPECT_NE(r.err.find("cannot build 3-bit formats"), std::string::npos);
}

TEST(Cli, GoldenThenVerifyRoundTrip) {
    const auto dir = scratch_dir("golden");
    const CliResult g = invoke({"golden", "--kernel", "fir", "--length", "128", "--taps", "16",
                          "--input", "sQ0.11", "--coeff", "sQ0.11", "--output", "sQ1.10",
                          "--out", dir.string(), "--vector-formats", "hex,raw"});
    ASSERT_EQ(g.code, fxpsim::kExitOk) << g.err;
    EXPECT_NE(g.out.find("fir_expected.hex"), std::string::npos);
    EXPECT_EQ(g.out.find('\\'), std::string::npos);  // portable '/' separators only
    EXPECT_NE(g.out.find("accuracy vs double reference"), std::string::npos);
    EXPECT_TRUE(std::filesystem::exists(dir / "fir_params.svh"));
    EXPECT_TRUE(std::filesystem::exists(dir / "fir_manifest.json"));

    const std::string expected = (dir / "fir_expected.hex").string();
    const CliResult same = invoke({"verify", "--expected", expected, "--actual", expected, "--format",
                             "sQ1.10"});
    EXPECT_EQ(same.code, fxpsim::kExitOk) << same.err;
    EXPECT_NE(same.out.find("PASS"), std::string::npos);

    // A DUT dump with one flipped word.
    const std::string dut = (dir / "dut.hex").string();
    {
        std::ifstream in(expected);
        std::ofstream out(dut);
        std::string line;
        int data_line = 0;
        while (std::getline(in, line)) {
            if (line.rfind("//", 0) != 0 && data_line++ == 5) {
                line = line == "000" ? "001" : "000";
            }
            out << line << "\n";
        }
    }
    const CliResult diff = invoke({"verify", "--expected", expected, "--actual", dut, "--format",
                             "sQ1.10"});
    EXPECT_EQ(diff.code, fxpsim::kExitMismatch);
    EXPECT_NE(diff.out.find("mismatch at      5"), std::string::npos);
    EXPECT_NE(diff.out.find("FAIL: 1 mismatching words"), std::string::npos);

    // The raw vectors decode to the same words as the hex ones.
    const CliResult raw = invoke({"verify", "--expected", expected, "--actual",
                            (dir / "fir_expected.raw").string(), "--format", "sQ1.10"});
    EXPECT_EQ(raw.code, fxpsim::kExitOk) << raw.out << raw.err;
    std::filesystem::remove_all(dir);
}

TEST(Cli, GoldenAndVerifyArgumentErrors) {
    EXPECT_EQ(invoke({"golden", "--kernel", "fir"}).code, fxpsim::kExitUsage);
    EXPECT_EQ(invoke({"golden", "--out", "x", "--prefix", "9bad"}).code, fxpsim::kExitUsage);
    EXPECT_EQ(invoke({"golden", "--out", "x", "--vector-formats", "xml"}).code,
              fxpsim::kExitUsage);
    EXPECT_EQ(invoke({"verify", "--expected", "a.hex"}).code, fxpsim::kExitUsage);
    const CliResult missing = invoke({"verify", "--expected", "does_not_exist.hex", "--actual",
                                "also_missing.hex", "--format", "Q15"});
    EXPECT_EQ(missing.code, fxpsim::kExitFailure);
    const CliResult no_ext = invoke({"verify", "--expected", "file", "--actual", "file", "--format",
                               "Q15"});
    EXPECT_EQ(no_ext.code, fxpsim::kExitUsage);
}

}  // namespace
