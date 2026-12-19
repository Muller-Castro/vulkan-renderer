#include "test_framework.hpp"

#include <cstdio>

int main() {
    int failedTests = 0;
    const auto& tests = test::registry();
    for (const test::TestCase& testCase : tests) {
        const int failuresBefore = test::failureCount();
        testCase.fn();
        if (test::failureCount() != failuresBefore) {
            ++failedTests;
            std::printf("FAIL %s\n", testCase.name);
        } else {
            std::printf("PASS %s\n", testCase.name);
        }
    }
    std::printf("%zu tests, %d failed, %d checks failed\n", tests.size(), failedTests, test::failureCount());
    return failedTests == 0 ? 0 : 1;
}
