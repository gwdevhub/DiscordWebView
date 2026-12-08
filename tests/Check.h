// Checks for the core tests. CHECK counts a failure and carries on, so one run reports every failing check.
#pragma once

#include <cstdio>

namespace core_test {

inline int failures = 0;

}  // namespace core_test

#define CHECK(condition)                                                                        \
    do {                                                                                        \
        if (!(condition)) {                                                                     \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition);  \
            ++core_test::failures;                                                              \
        }                                                                                       \
    } while (0)
