#include "fxp/version.hpp"

#include <string>

namespace fxp {

namespace {

std::string compiler_description() {
#if defined(__clang__)
    return "clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__) +
           "." + std::to_string(__clang_patchlevel__);
#elif defined(__GNUC__)
    return "gcc " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__) + "." +
           std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return "msvc " + std::to_string(_MSC_VER);
#else
    return "unknown compiler";
#endif
}

}  // namespace

std::string build_info() {
    std::string info = "fxp-kernel-sim ";
    info += kVersionString;
    info += " (";
    info += compiler_description();
    info += ", C++";
    info += std::to_string(__cplusplus / 100 % 100);
    info += ")";
    return info;
}

}  // namespace fxp
