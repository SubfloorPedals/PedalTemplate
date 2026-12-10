# SPDX-License-Identifier: Apache-2.0
#
# Host build: unit tests for the Circle-free code in core/ and the host tools
# that use it. Driven by the top-level Makefile: `make test`, `make coverage`
# and `make image` (target pedal_image).

cmake_minimum_required(VERSION 3.20)
project(PedalTemplateHostTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(PEDAL_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

option(PEDAL_COVERAGE "Instrument core/ for line coverage and add the 'coverage' target" OFF)
option(PEDAL_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" ON)
set(PEDAL_COVERAGE_THRESHOLD 80 CACHE STRING "Minimum line coverage of core/ in percent")

# doctest comes pinned with circle-stdlib (MIT licensed).
set(PEDAL_DOCTEST_DIR "${PEDAL_REPO_ROOT}/external/circle-stdlib/libs/doctest")
if(NOT EXISTS "${PEDAL_DOCTEST_DIR}/doctest/doctest.h")
    message(FATAL_ERROR "doctest not found in ${PEDAL_DOCTEST_DIR}. "
                        "Run: git submodule update --init --recursive")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for clang-tidy (make lint) and clangd

# Warnings and sanitizers shared by core/ and the tests.
add_library(pedal_options INTERFACE)
target_compile_options(pedal_options INTERFACE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
if(PEDAL_SANITIZE)
    set(PEDAL_SANITIZER_FLAGS
        -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_compile_options(pedal_options INTERFACE ${PEDAL_SANITIZER_FLAGS})
    target_link_options(pedal_options INTERFACE ${PEDAL_SANITIZER_FLAGS})
endif()

# --- core/ ------------------------------------------------------------------

file(GLOB_RECURSE PEDAL_CORE_SOURCES CONFIGURE_DEPENDS "${PEDAL_REPO_ROOT}/core/src/*.cpp")

if(PEDAL_CORE_SOURCES)
    add_library(pedal_core STATIC ${PEDAL_CORE_SOURCES})
    target_include_directories(pedal_core PUBLIC "${PEDAL_REPO_ROOT}/core/include")
    # Glaze (MIT, header-only) for the settings documents; SYSTEM keeps its
    # headers out of the warning flags.
    target_include_directories(pedal_core SYSTEM PUBLIC "${PEDAL_REPO_ROOT}/external/glaze/include")
    target_link_libraries(pedal_core PRIVATE pedal_options)
    # Firmware rule (development_guidelines.md): core/ must work without both.
    target_compile_options(pedal_core PRIVATE -fno-exceptions -fno-rtti)
    if(PEDAL_COVERAGE)
        target_compile_options(pedal_core PRIVATE --coverage -O0 -g)
    endif()
else()
    # No core sources yet: headers only.
    add_library(pedal_core INTERFACE)
    target_include_directories(pedal_core INTERFACE "${PEDAL_REPO_ROOT}/core/include")
endif()

# --- tests ------------------------------------------------------------------

file(GLOB PEDAL_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

find_package(Threads REQUIRED)  # the triple buffer test runs a writer thread

add_executable(pedal_tests ${PEDAL_TEST_SOURCES})
target_link_libraries(pedal_tests PRIVATE pedal_core)
target_include_directories(pedal_tests SYSTEM PRIVATE "${PEDAL_DOCTEST_DIR}")
# Effects are tested through their headers: #include <passthrough/passthrough_effect.h>.
target_include_directories(pedal_tests PRIVATE "${PEDAL_REPO_ROOT}/effects")
target_link_libraries(pedal_tests PRIVATE pedal_options Threads::Threads)
if(PEDAL_COVERAGE)
    target_link_options(pedal_tests PRIVATE --coverage)
endif()

enable_testing()
add_test(NAME pedal_tests COMMAND pedal_tests)

# --- negative compile tests -------------------------------------------------

# PEDAL_REGISTER_EFFECT must fail the build for each broken rule (tasks 15.3,
# 15.5, 15.7, 21.7). Each case is a target outside `all`; its ctest test builds it
# and passes when the output carries the expected message, so the cases run
# again on every `make test`, against the current headers. The control case
# must build.
set(PEDAL_COMPILE_FAIL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/compile_fail")

function(pedal_compile_case name define expected)
    set(target "compile_case_${name}")
    set(sources "${PEDAL_COMPILE_FAIL_DIR}/register_effect.cpp")
    if(name STREQUAL "two_units")
        list(APPEND sources "${PEDAL_COMPILE_FAIL_DIR}/second_registration.cpp")
    endif()
    add_executable(${target} EXCLUDE_FROM_ALL ${sources})
    target_link_libraries(${target} PRIVATE pedal_core pedal_options)
    target_compile_options(${target} PRIVATE -fno-exceptions -fno-rtti)
    if(PEDAL_COVERAGE)
        target_link_options(${target} PRIVATE --coverage)  # pedal_core is instrumented
    endif()
    if(define)
        target_compile_definitions(${target} PRIVATE ${define})
    endif()
    add_test(NAME compile_fail.${name}
             COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target ${target})
    if(expected)
        set_tests_properties(compile_fail.${name} PROPERTIES PASS_REGULAR_EXPRESSION "${expected}")
    endif()
endfunction()

pedal_compile_case(control "" "")
pedal_compile_case(no_registration PEDAL_CASE_NO_REGISTRATION
    "undefined reference to .pedal::kRegisteredEffect|\"pedal::kRegisteredEffect\", referenced from")
pedal_compile_case(two_registrations PEDAL_CASE_TWO_REGISTRATIONS
    "redefinition of [^\n]*kRegisteredEffect")
pedal_compile_case(two_units PEDAL_CASE_TWO_UNITS
    "(duplicate symbol|multiple definition of) [^\n]*kRegisteredEffect")
pedal_compile_case(missing_device_id PEDAL_CASE_MISSING_DEVICE_ID
    "the effect must declare static constexpr pedal::DeviceId kDeviceId")
pedal_compile_case(pin_used_twice PEDAL_CASE_PIN_USED_TWICE "a GPIO is used twice")
pedal_compile_case(codec_zero_pin PEDAL_CASE_CODEC_ZERO_PIN "a GPIO the Codec Zero uses")
pedal_compile_case(relay_range PEDAL_CASE_RELAY_RANGE "the relay must be on BCM GPIO 9 to 27")
pedal_compile_case(spi0_overlap PEDAL_CASE_SPI0_OVERLAP "a GPIO of SPI0")
pedal_compile_case(display_without_driver PEDAL_CASE_DISPLAY_WITHOUT_DRIVER
    "the framework has no driver for this display")
pedal_compile_case(display_needs_service PEDAL_CASE_DISPLAY_NEEDS_SERVICE
    "undefined reference to .pedal::CreateDisplayService|CreateDisplayService[^\n]*, referenced from")

# --- host tools -------------------------------------------------------------

# Helper of the SD card image builder (tools/mkimage/mkimage.sh).
add_executable(pedal_image "${PEDAL_REPO_ROOT}/tools/mkimage/pedal_image.cpp")
target_link_libraries(pedal_image PRIVATE pedal_core pedal_options)
if(PEDAL_COVERAGE)
    target_link_options(pedal_image PRIVATE --coverage)
endif()

# --- coverage ---------------------------------------------------------------

if(PEDAL_COVERAGE)
    # gcov-compatible tool that matches the compiler that wrote the .gcno files.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        set(PEDAL_GCOV "xcrun llvm-cov gcov")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        find_program(PEDAL_LLVM_COV NAMES llvm-cov REQUIRED)
        set(PEDAL_GCOV "${PEDAL_LLVM_COV} gcov")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        string(REGEX MATCH "^[0-9]+" PEDAL_GCC_MAJOR "${CMAKE_CXX_COMPILER_VERSION}")
        find_program(PEDAL_GCOV_TOOL NAMES gcov-${PEDAL_GCC_MAJOR} gcov REQUIRED)
        set(PEDAL_GCOV "${PEDAL_GCOV_TOOL}")
    else()
        message(FATAL_ERROR "Coverage is not supported for compiler ${CMAKE_CXX_COMPILER_ID}")
    endif()

    add_custom_target(coverage
        COMMAND "${PEDAL_REPO_ROOT}/tools/coverage-check.sh"
                --build-dir "${CMAKE_BINARY_DIR}"
                --source-dir "${PEDAL_REPO_ROOT}/core"
                --threshold "${PEDAL_COVERAGE_THRESHOLD}"
                --gcov "${PEDAL_GCOV}"
        DEPENDS pedal_tests
        USES_TERMINAL
        COMMENT "Running tests and measuring line coverage of core/")
endif()
