#pragma once

#include <cstdio>
#include <string>

inline int g_failures = 0;
inline int g_checks = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                                     \
    do {                                                                                                       \
        ++g_checks;                                                                                            \
        std::string va = (a), vb = (b);                                                                        \
        if (va != vb) {                                                                                        \
            ++g_failures;                                                                                      \
            std::printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, va.c_str(), vb.c_str());         \
        }                                                                                                      \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                           \
    do {                                                                                                \
        ++g_checks;                                                                                     \
        double va = (a), vb = (b);                                                                      \
        if (!(va - vb <= (eps) && vb - va <= (eps))) {                                                  \
            ++g_failures;                                                                               \
            std::printf("FAIL %s:%d: %s = %.6f, expected %.6f\n", __FILE__, __LINE__, #a, va, vb);     \
        }                                                                                               \
    } while (0)

inline int finishTests() {
    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
