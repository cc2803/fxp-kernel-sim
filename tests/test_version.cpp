#include "fxp/version.hpp"

#include <gtest/gtest.h>

#include <string>

namespace {

TEST(Version, ComponentsMatchVersionString) {
    const std::string expected = std::to_string(fxp::kVersionMajor) + "." +
                                 std::to_string(fxp::kVersionMinor) + "." +
                                 std::to_string(fxp::kVersionPatch);
    EXPECT_EQ(fxp::kVersionString, expected);
}

TEST(Version, BuildInfoMentionsVersionAndLanguageLevel) {
    const std::string info = fxp::build_info();
    EXPECT_NE(info.find(fxp::kVersionString), std::string::npos);
    EXPECT_NE(info.find("C++20"), std::string::npos);
}

}  // namespace
