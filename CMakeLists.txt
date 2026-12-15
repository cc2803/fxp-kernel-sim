cmake_minimum_required(VERSION 3.25)

project(
    fxp_kernel_sim
    VERSION 0.1.0
    DESCRIPTION "Bit-accurate fixed-point kernel engine and golden vector generator"
    LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not supported; configure into a separate build directory.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

get_property(FXP_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT FXP_IS_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    message(STATUS "No build type selected; defaulting to Release")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(FXP_BUILD_TESTS "Build the unit test suite" ${PROJECT_IS_TOP_LEVEL})
option(FXP_BUILD_TOOLS "Build the fxpsim command-line tool" ${PROJECT_IS_TOP_LEVEL})
option(FXP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
set(FXP_SANITIZER_TESTS "" CACHE STRING
    "Semicolon-separated sanitizers (address;undefined) for which instrumented test targets are built")

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Sanitizers)
include(PlatformChecks)

fxp_require_int128()

add_subdirectory(src)

if(FXP_BUILD_TOOLS AND EXISTS "${PROJECT_SOURCE_DIR}/tools/CMakeLists.txt")
    add_subdirectory(tools)
endif()

if(FXP_BUILD_TESTS)
    enable_testing()
    include(Dependencies)
    add_subdirectory(tests)
endif()
