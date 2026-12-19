#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& failureCount() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({ name, fn }); }
};

inline void reportFailure(const char* file, int line, const std::string& message) {
    ++failureCount();
    std::fprintf(stderr, "  %s:%d: %s\n", file, line, message.c_str());
}

} // namespace test

#define TEST_CASE(name) \
    static void name(); \
    static ::test::Registrar registrar_##name(#name, &name); \
    static void name()

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            ::test::reportFailure(__FILE__, __LINE__, "CHECK failed: " #condition); \
        } \
    } while (false)

#define CHECK_NEAR(actual, expected, epsilon) \
    do { \
        const double actual_value_ = static_cast<double>(actual); \
        const double expected_value_ = static_cast<double>(expected); \
        if (std::abs(actual_value_ - expected_value_) > static_cast<double>(epsilon)) { \
            ::test::reportFailure(__FILE__, __LINE__, \
                    "CHECK_NEAR failed: " #actual " (" + std::to_string(actual_value_) + ") vs " #expected " (" + \
                            std::to_string(expected_value_) + ")"); \
        } \
    } while (false)
