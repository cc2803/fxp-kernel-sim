# Sanitizer support.
#
# fxp_resolve_sanitizer(<kind> <out_compile> <out_link> <out_description>)
#
# Resolves a sanitizer name ("address" or "undefined") into the compile and
# link flags the current toolchain can actually honour, by probing it:
#
#   * address   -> -fsanitize=address; skipped when libasan is unavailable
#                  (for example MinGW-w64, which ships no ASan runtime).
#   * undefined -> -fsanitize=undefined with the full diagnostic runtime when
#                  libubsan links; otherwise it falls back to trap mode
#                  (-fsanitize-trap=undefined), which needs no runtime and
#                  turns every UB check into an illegal-instruction trap.
#
# When a sanitizer cannot be supported at all, <out_description> is empty.

include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

function(_fxp_probe_flags result_var flags)
    cmake_push_check_state(RESET)
    list(JOIN flags " " joined)
    set(CMAKE_REQUIRED_FLAGS "${joined}")
    set(CMAKE_REQUIRED_LINK_OPTIONS ${flags})
    set(CMAKE_REQUIRED_QUIET ON)
    unset(${result_var} CACHE)
    check_cxx_source_compiles("int main(int argc, char**) { return argc - 1; }" ${result_var})
    cmake_pop_check_state()
    set(${result_var} ${${result_var}} PARENT_SCOPE)
endfunction()

function(fxp_resolve_sanitizer kind out_compile out_link out_description)
    set(compile_flags "")
    set(link_flags "")
    set(description "")

    if(kind STREQUAL "address")
        set(candidate -fsanitize=address -fno-omit-frame-pointer)
        _fxp_probe_flags(FXP_SANITIZER_PROBE_ADDRESS "${candidate}")
        if(FXP_SANITIZER_PROBE_ADDRESS)
            set(compile_flags ${candidate})
            set(link_flags -fsanitize=address)
            set(description "AddressSanitizer")
        endif()
    elseif(kind STREQUAL "undefined")
        set(candidate -fsanitize=undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
        _fxp_probe_flags(FXP_SANITIZER_PROBE_UNDEFINED "${candidate}")
        if(FXP_SANITIZER_PROBE_UNDEFINED)
            set(compile_flags ${candidate})
            set(link_flags -fsanitize=undefined)
            set(description "UndefinedBehaviorSanitizer")
        else()
            set(trap_candidate -fsanitize=undefined -fsanitize-trap=undefined)
            _fxp_probe_flags(FXP_SANITIZER_PROBE_UNDEFINED_TRAP "${trap_candidate}")
            if(FXP_SANITIZER_PROBE_UNDEFINED_TRAP)
                set(compile_flags ${trap_candidate})
                set(link_flags ${trap_candidate})
                set(description "UndefinedBehaviorSanitizer (trap mode, no runtime)")
            endif()
        endif()
    else()
        message(FATAL_ERROR "Unknown sanitizer '${kind}'; expected 'address' or 'undefined'.")
    endif()

    set(${out_compile} ${compile_flags} PARENT_SCOPE)
    set(${out_link} ${link_flags} PARENT_SCOPE)
    set(${out_description} "${description}" PARENT_SCOPE)
endfunction()
