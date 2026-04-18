#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <iomanip>
#include <chrono>

/**
 * @file test_framework.h
 * @brief Minimal unit testing framework for v2.7 components
 *
 * Provides:
 * - Test case registration and execution
 * - Assert macros with helpful failure messages
 * - Performance timing and benchmarking
 * - Test statistics (pass/fail counts)
 *
 * Design: Header-only, no external dependencies
 * All tests run synchronously with results summary
 */

namespace testing {

/**
 * @class TestCase
 * @brief Single test case with name and function
 */
struct TestCase {
    std::string name;
    std::function<void()> test_func;
    bool passed = false;
    double duration_ms = 0.0;
    std::string failure_message;
};

/**
 * @class TestSuite
 * @brief Collection of related test cases
 */
class TestSuite {
public:
    static TestSuite& getInstance() {
        static TestSuite instance;
        return instance;
    }
    
    /**
     * @brief Register a test case
     */
    void registerTest(const std::string& suite_name, const std::string& test_name, 
                     std::function<void()> test_func) {
        test_cases_.push_back({
            suite_name + "::" + test_name,
            test_func,
            false,
            0.0,
            ""
        });
    }
    
    /**
     * @brief Run all registered tests
     */
    void runAllTests() {
        std::cout << "\n" << std::string(70, '=') << "\n";
        std::cout << "TubeBender v2.7 Unit Test Suite\n";
        std::cout << std::string(70, '=') << "\n\n";
        
        int passed = 0, failed = 0;
        double total_time = 0.0;
        
        for (auto& test : test_cases_) {
            auto start = std::chrono::high_resolution_clock::now();
            
            try {
                test.test_func();
                test.passed = true;
                passed++;
            } catch (const std::exception& e) {
                test.passed = false;
                test.failure_message = e.what();
                failed++;
            } catch (...) {
                test.passed = false;
                test.failure_message = "Unknown exception";
                failed++;
            }
            
            auto end = std::chrono::high_resolution_clock::now();
            test.duration_ms = std::chrono::duration<double, std::milli>(end - start).count();
            total_time += test.duration_ms;
            
            // Print result
            std::cout << (test.passed ? "✓ " : "✗ ");
            std::cout << std::left << std::setw(60) << test.name;
            std::cout << std::right << std::setw(8) << std::fixed << std::setprecision(2) 
                      << test.duration_ms << "ms\n";
            
            if (!test.passed && !test.failure_message.empty()) {
                std::cout << "  Error: " << test.failure_message << "\n";
            }
        }
        
        // Print summary
        std::cout << "\n" << std::string(70, '-') << "\n";
        std::cout << "Results: " << passed << " passed, " << failed << " failed";
        std::cout << " (" << (100 * passed / (passed + failed)) << "% pass rate)\n";
        std::cout << "Total time: " << std::fixed << std::setprecision(2) << total_time << "ms\n";
        std::cout << std::string(70, '=') << "\n\n";
    }
    
    /**
     * @brief Get statistics
     */
    struct Statistics {
        int total = 0;
        int passed = 0;
        int failed = 0;
        double total_time_ms = 0.0;
        
        int passRate() const {
            return total > 0 ? (100 * passed / total) : 0;
        }
    };
    
    Statistics getStatistics() const {
        Statistics stats;
        stats.total = test_cases_.size();
        for (const auto& test : test_cases_) {
            if (test.passed) stats.passed++;
            else stats.failed++;
            stats.total_time_ms += test.duration_ms;
        }
        return stats;
    }

private:
    std::vector<TestCase> test_cases_;
};

/**
 * @brief Assert that condition is true
 *
 * @param condition Condition to test
 * @param message Error message if condition false
 */
inline void assertTrue(bool condition, const std::string& message = "") {
    if (!condition) {
        throw std::runtime_error(message.empty() ? "Assertion failed" : message);
    }
}

/**
 * @brief Assert that condition is false
 */
inline void assertFalse(bool condition, const std::string& message = "") {
    if (condition) {
        throw std::runtime_error(message.empty() ? "Assertion failed (expected false)" : message);
    }
}

/**
 * @brief Assert that two values are equal
 */
template<typename T>
inline void assertEqual(const T& expected, const T& actual, const std::string& message = "") {
    if (expected != actual) {
        throw std::runtime_error(
            message.empty() ? "Assertion failed (values not equal)" : message
        );
    }
}

/**
 * @brief Assert that two integers are approximately equal (within tolerance)
 */
inline void assertApproxEqual(int32_t expected, int32_t actual, int32_t tolerance = 1) {
    if (std::abs(expected - actual) > tolerance) {
        throw std::runtime_error("Assertion failed (values not approximately equal)");
    }
}

/**
 * @brief Assert that two floating-point values are approximately equal
 */
inline void assertApproxEqual(double expected, double actual, double tolerance = 1e-6) {
    if (std::abs(expected - actual) > tolerance) {
        throw std::runtime_error("Assertion failed (float values not approximately equal)");
    }
}

/**
 * @brief Helper macro for test registration
 *
 * Usage:
 * TEST_CASE("Protocol Tests", "CRC Validation") {
 *     // Test code
 *     assertTrue(condition);
 * }
 */
#define TEST_CASE(suite, name) \
    void test_##suite##_##name(); \
    struct Registrar_##suite##_##name { \
        Registrar_##suite##_##name() { \
            testing::TestSuite::getInstance().registerTest(suite, name, test_##suite##_##name); \
        } \
    } static_registrar_##suite##_##name; \
    void test_##suite##_##name()

}  // namespace testing

#endif  // TEST_FRAMEWORK_H
