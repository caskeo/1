# CMakeLists.txt for TubeBender Testing (ETAP 9)
# 
# This file integrates unit tests into the main build process
# Enables: ctest, continuous integration, coverage analysis

cmake_minimum_required(VERSION 3.12)

# ============================================================================
# Testing Framework Configuration
# ============================================================================

enable_testing()

# Set default test environment variables
set(TEST_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/test_data")
set(TEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/test_output")

# Create test output directory
file(MAKE_DIRECTORY "${TEST_OUTPUT_DIR}")

# ============================================================================
# Test Framework Library
# ============================================================================

add_library(test_framework
    test_framework.cpp
    test_framework.h
)

target_include_directories(test_framework
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/..
)

# ============================================================================
# Individual Test Suites
# ============================================================================

# ETAP 1-2: Protocol Tests
add_executable(test_protocol
    unit_tests_protocol.cpp
)

target_link_libraries(test_protocol
    PRIVATE
        test_framework
        nlohmann_json::nlohmann_json
)

target_compile_definitions(test_protocol
    PRIVATE
        ENABLE_TEST_MAIN
        TEST_DATA_DIR="${TEST_DATA_DIR}"
)

add_test(
    NAME Protocol
    COMMAND test_protocol
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# ETAP 3-4: Motion Tests
add_executable(test_motion
    unit_tests_motion.cpp
)

target_link_libraries(test_motion
    PRIVATE
        test_framework
        # Link against main library if needed
)

target_compile_definitions(test_motion
    PRIVATE
        ENABLE_TEST_MAIN
)

add_test(
    NAME Motion
    COMMAND test_motion
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# ETAP 5-6: Rendering Tests
add_executable(test_rendering
    unit_tests_rendering.cpp
)

target_link_libraries(test_rendering
    PRIVATE
        test_framework
        # OpenGL libraries would go here
)

target_compile_definitions(test_rendering
    PRIVATE
        ENABLE_TEST_MAIN
)

add_test(
    NAME Rendering
    COMMAND test_rendering
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# ETAP 7-8: VFD and Calibration Tests
add_executable(test_vfd_calibration
    unit_tests_vfd_calibration.cpp
)

target_link_libraries(test_vfd_calibration
    PRIVATE
        test_framework
)

target_compile_definitions(test_vfd_calibration
    PRIVATE
        ENABLE_TEST_MAIN
)

add_test(
    NAME VFDCalibration
    COMMAND test_vfd_calibration
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

# ============================================================================
# Test Runner Application
# ============================================================================

add_executable(test_runner
    test_runner.cpp
)

target_link_libraries(test_runner
    PRIVATE
        test_framework
)

target_compile_definitions(test_runner
    PRIVATE
        ENABLE_COLORS
)

# Run all tests via this target
add_custom_target(run_all_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --verbose
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)

# ============================================================================
# Test Suite Group
# ============================================================================

# Create a custom target to build all tests
add_custom_target(build_tests
    COMMENT "Building all unit tests"
)

add_dependencies(build_tests
    test_protocol
    test_motion
    test_rendering
    test_vfd_calibration
    test_runner
)

# ============================================================================
# Coverage Configuration (optional)
# ============================================================================

# Enable code coverage if requested
if(ENABLE_COVERAGE)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-fprofile-arcs -ftest-coverage)
        link_libraries(-lgcov --coverage)
    elseif(MSVC)
        # MSVC coverage via OpenCppCoverage external tool
    endif()
endif()

# ============================================================================
# Test Configuration
# ============================================================================

# Set test properties
set_tests_properties(
    Protocol Motion Rendering VFDCalibration
    PROPERTIES
        TIMEOUT 10
        ENVIRONMENT "TEST_DATA_DIR=${TEST_DATA_DIR}"
)

# Add test label for categorization
set_tests_properties(Protocol PROPERTIES LABELS "ETAP1-2")
set_tests_properties(Motion PROPERTIES LABELS "ETAP3-4")
set_tests_properties(Rendering PROPERTIES LABELS "ETAP5-6")
set_tests_properties(VFDCalibration PROPERTIES LABELS "ETAP7-8")

# ============================================================================
# Continuous Integration Helpers
# ============================================================================

# Create CI script
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/run_ci_tests.bat"
"@echo off
cd /d ${CMAKE_BINARY_DIR}
cmake --build . --config Release --target build_tests
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%
ctest -C Release --verbose --output-on-failure
exit /b %ERRORLEVEL%
"
)

# Create report generator
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generate_test_report.py"
"#!/usr/bin/env python3
import subprocess
import json
import sys
from datetime import datetime

def run_tests():
    '''Run all tests and generate report'''
    result = subprocess.run(['ctest', '--verbose', '--output-on-failure'],
                          capture_output=True, text=True)
    
    report = {
        'timestamp': datetime.now().isoformat(),
        'success': result.returncode == 0,
        'output': result.stdout,
        'errors': result.stderr,
    }
    
    with open('test_report.json', 'w') as f:
        json.dump(report, f, indent=2)
    
    return result.returncode

if __name__ == '__main__':
    sys.exit(run_tests())
"
)

message(STATUS "Testing framework configured")
message(STATUS "  • Test suites: Protocol, Motion, Rendering, VFDCalibration")
message(STATUS "  • Run all tests: ctest --verbose")
message(STATUS "  • Run specific: ctest -R <test_name> --verbose")
message(STATUS "  • Build only: cmake --build . --target build_tests")
message(STATUS "  • Coverage: cmake -DENABLE_COVERAGE=ON .")
