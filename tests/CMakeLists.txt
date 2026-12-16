include(GoogleTest)

set(FXP_TEST_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/test_accumulator.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_analysis.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_arith.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_fixed.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_golden.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_kernels.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_qformat.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_rounding.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_version.cpp")

# When the CLI is built, its command sources are compiled straight into each
# test binary, so the sanitizer variants exercise the CLI as well.
get_property(FXP_CLI_SOURCES GLOBAL PROPERTY FXP_CLI_SOURCES)
get_property(FXP_CLI_INCLUDE_DIR GLOBAL PROPERTY FXP_CLI_INCLUDE_DIR)
if(FXP_CLI_SOURCES)
    list(APPEND FXP_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_cli.cpp" ${FXP_CLI_SOURCES})
endif()

# fxp_add_test_executable(<name> <core-library-target>)
#
# One GoogleTest binary containing every test source, linked against the given
# variant of the core library (plain or sanitizer-instrumented).
function(fxp_add_test_executable name core_target)
    add_executable(${name} ${FXP_TEST_SOURCES})
    target_link_libraries(${name} PRIVATE ${core_target} GTest::gtest_main)
    if(FXP_CLI_INCLUDE_DIR)
        target_include_directories(${name} PRIVATE "${FXP_CLI_INCLUDE_DIR}")
    endif()
    fxp_target_defaults(${name})
endfunction()

fxp_add_test_executable(fxp_tests fxp_core)
gtest_discover_tests(
    fxp_tests
    DISCOVERY_MODE PRE_TEST
    PROPERTIES LABELS unit)

# Sanitizer test targets: for every sanitizer requested in FXP_SANITIZER_TESTS
# the core library and the full suite are rebuilt with instrumentation, giving
# fxp_tests_address / fxp_tests_undefined next to the plain fxp_tests binary.
set(_fxp_sanitizer_targets "")
foreach(sanitizer IN LISTS FXP_SANITIZER_TESTS)
    fxp_resolve_sanitizer(${sanitizer} san_compile san_link san_description)
    if(san_description STREQUAL "")
        message(WARNING
            "Sanitizer '${sanitizer}' is not supported by this toolchain; its test target is skipped.")
        continue()
    endif()
    message(STATUS "Sanitizer test target fxp_tests_${sanitizer}: ${san_description}")

    fxp_add_core_library(fxp_core_${sanitizer}
        COMPILE_OPTIONS ${san_compile}
        LINK_OPTIONS ${san_link})
    fxp_add_test_executable(fxp_tests_${sanitizer} fxp_core_${sanitizer})
    gtest_discover_tests(
        fxp_tests_${sanitizer}
        DISCOVERY_MODE PRE_TEST
        TEST_PREFIX "${sanitizer}."
        PROPERTIES
            LABELS sanitizer
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1;UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1")
    list(APPEND _fxp_sanitizer_targets fxp_tests_${sanitizer})
endforeach()

if(_fxp_sanitizer_targets)
    add_custom_target(
        check-sanitizers
        COMMAND ${CMAKE_CTEST_COMMAND} -L sanitizer --output-on-failure
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
        DEPENDS ${_fxp_sanitizer_targets}
        COMMENT "Running sanitizer-instrumented unit tests"
        USES_TERMINAL)
endif()

add_custom_target(
    check
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
    DEPENDS fxp_tests ${_fxp_sanitizer_targets}
    COMMENT "Running the full unit test suite"
    USES_TERMINAL)
