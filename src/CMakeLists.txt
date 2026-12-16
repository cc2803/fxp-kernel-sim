configure_file("${PROJECT_SOURCE_DIR}/include/fxp/version.hpp.in"
               "${PROJECT_BINARY_DIR}/generated/include/fxp/version.hpp" @ONLY)

# Every translation unit of the core library, as absolute paths so that
# instrumented variants (see fxp_add_core_library) can be created from any
# directory without re-listing sources.
set(FXP_CORE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/accumulator.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/metrics.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/report.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/rng.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/scenario.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/stimulus.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/analysis/sweep.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/arith.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/golden/export.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/golden/vector_io.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/golden/verify.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/config.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/kernels.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/policies.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/qformat.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/version.cpp")

# fxp_add_core_library(<name> [COMPILE_OPTIONS <flags...>] [LINK_OPTIONS <flags...>])
#
# Builds the core library from FXP_CORE_SOURCES. The plain `fxp_core` target
# is created below; the test tree calls this again to create
# sanitizer-instrumented variants that link into dedicated test executables.
function(fxp_add_core_library name)
    cmake_parse_arguments(ARG "" "" "COMPILE_OPTIONS;LINK_OPTIONS" ${ARGN})
    add_library(${name} STATIC ${FXP_CORE_SOURCES})
    target_include_directories(
        ${name}
        PUBLIC "${PROJECT_SOURCE_DIR}/include"
               "${PROJECT_BINARY_DIR}/generated/include")
    fxp_target_defaults(${name})
    if(ARG_COMPILE_OPTIONS)
        target_compile_options(${name} PUBLIC ${ARG_COMPILE_OPTIONS})
    endif()
    if(ARG_LINK_OPTIONS)
        target_link_options(${name} PUBLIC ${ARG_LINK_OPTIONS})
    endif()
endfunction()

fxp_add_core_library(fxp_core)
add_library(fxp::core ALIAS fxp_core)

set(FXP_CORE_SOURCES ${FXP_CORE_SOURCES} PARENT_SCOPE)
