# Shared compile settings for every first-party target.
#
# Warnings are applied per target (never globally) so that third-party code
# such as GoogleTest is not held to the same standard.

function(fxp_target_defaults target)
    target_compile_features(${target} PUBLIC cxx_std_20)

    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(
            ${target}
            PRIVATE -Wall
                    -Wextra
                    -Wpedantic
                    -Wshadow
                    -Wconversion
                    -Wsign-conversion
                    -Wold-style-cast
                    -Wcast-align
                    -Wnon-virtual-dtor
                    -Woverloaded-virtual
                    -Wdouble-promotion
                    -Wformat=2
                    -Wimplicit-fallthrough
                    $<$<BOOL:${FXP_WARNINGS_AS_ERRORS}>:-Werror>
                    $<$<CONFIG:Release>:-O3>)
    elseif(MSVC)
        target_compile_options(
            ${target}
            PRIVATE /W4
                    /permissive-
                    $<$<BOOL:${FXP_WARNINGS_AS_ERRORS}>:/WX>
                    $<$<CONFIG:Release>:/O2>)
    endif()
endfunction()
