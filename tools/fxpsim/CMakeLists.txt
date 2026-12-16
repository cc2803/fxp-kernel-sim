# The command logic lives in a library so the test suite can drive it with
# in-memory streams; main.cpp only forwards argv.
set(_fxpsim_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/cli.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/commands.cpp")

# Exported for tests/CMakeLists.txt, which compiles these sources into every
# test binary (including the sanitizer-instrumented ones).
set_property(GLOBAL PROPERTY FXP_CLI_SOURCES ${_fxpsim_sources})
set_property(GLOBAL PROPERTY FXP_CLI_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(fxpsim_cli STATIC ${_fxpsim_sources})
target_include_directories(fxpsim_cli PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fxpsim_cli PUBLIC fxp::core)
fxp_target_defaults(fxpsim_cli)

add_executable(fxpsim main.cpp)
target_link_libraries(fxpsim PRIVATE fxpsim_cli)
fxp_target_defaults(fxpsim)
