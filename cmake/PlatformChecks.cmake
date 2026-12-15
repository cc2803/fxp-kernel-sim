# Toolchain capability checks.
#
# The arithmetic core carries intermediate products and aligned sums in a
# 128-bit integer so that a 64 x 64-bit multiply, or an aligned 64-bit add,
# is exact before requantisation. GCC and Clang provide __int128 on every
# 64-bit target; MSVC does not.

include(CheckCXXSourceCompiles)

function(fxp_require_int128)
    check_cxx_source_compiles(
        "
        __extension__ typedef __int128 i128;
        int main() {
            i128 v = static_cast<i128>(1) << 100;
            return static_cast<int>(v >> 100) - 1;
        }
        "
        FXP_HAVE_INT128)
    if(NOT FXP_HAVE_INT128)
        message(FATAL_ERROR
            "fxp_kernel_sim needs a compiler with __int128 support (GCC or Clang on a 64-bit target).")
    endif()
endfunction()
