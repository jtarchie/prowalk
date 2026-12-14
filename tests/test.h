// A dozen lines of test harness beat a dependency: every *_test.c is its own binary with main().
#ifndef PROWALK_TEST_H
#define PROWALK_TEST_H
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int test_failures;
#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: CHECK(%s) failed: ", __FILE__, __LINE__, #cond);                                   \
            fprintf(stderr, __VA_ARGS__);                                                                              \
            fputc('\n', stderr);                                                                                       \
            test_failures++;                                                                                           \
        }                                                                                                              \
    } while (0)
#define RUN(fn)                                                                                                        \
    do {                                                                                                               \
        int before_ = test_failures;                                                                                   \
        if (getenv("TEST") && !strstr(#fn, getenv("TEST"))) /* TEST=name runs only the tests it names */               \
            break;                                                                                                     \
        fn();                                                                                                          \
        fprintf(stderr, "%s %s\n", test_failures == before_ ? "ok  " : "FAIL", #fn);                                   \
    } while (0)
#define TEST_END() (test_failures ? (fprintf(stderr, "%d failure(s)\n", test_failures), 1) : 0)

#include <inttypes.h>
#include <stdint.h>
#include <string.h>

// Close enough when within an absolute or relative epsilon.
static inline int near(double a, double b, double eps) {
    double d = fabs(a - b);
    return d <= eps || d <= eps * fmax(fabs(a), fabs(b));
}
#endif
