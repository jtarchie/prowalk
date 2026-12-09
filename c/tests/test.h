// A dozen lines of test harness beat a dependency: every *_test.c is its own binary with main().
#ifndef PROWALK_TEST_H
#define PROWALK_TEST_H
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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
        fn();                                                                                                          \
        fprintf(stderr, "%s %s\n", test_failures == before_ ? "ok  " : "FAIL", #fn);                                   \
    } while (0)
#define TEST_END() (test_failures ? (fprintf(stderr, "%d failure(s)\n", test_failures), 1) : 0)

// Goldens live under c/testdata/golden, written by `make golden` from the Go reference.
static inline FILE *golden_open(const char *name) {
    char path[512];
    const char *dir = getenv("GOLDEN");
    snprintf(path, sizeof path, "%s/%s", dir ? dir : "testdata/golden", name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "missing golden %s: run `make golden`\n", path);
        exit(1);
    }
    return f;
}

#include <inttypes.h>
#include <stdint.h>
#include <string.h>

static inline double golden_f(FILE *f) {
    uint64_t bits = 0;
    if (fscanf(f, " f %" SCNx64, &bits) != 1) {
        fputs("golden: expected a float line\n", stderr);
        exit(1);
    }
    double v;
    memcpy(&v, &bits, sizeof v);
    return v;
}
static inline int64_t golden_i(FILE *f) {
    int64_t v = 0;
    if (fscanf(f, " i %" SCNd64, &v) != 1) {
        fputs("golden: expected an int line\n", stderr);
        exit(1);
    }
    return v;
}
static inline uint64_t golden_u(FILE *f) {
    uint64_t v = 0;
    if (fscanf(f, " u %" SCNu64, &v) != 1) {
        fputs("golden: expected a uint line\n", stderr);
        exit(1);
    }
    return v;
}
// Reads a "W H\n" + raw RGBA golden; the caller frees the pixels.
static inline uint8_t *golden_rgba(const char *name, int *w, int *h) {
    FILE *f = golden_open(name);
    if (fscanf(f, "%d %d", w, h) != 2 || fgetc(f) != '\n') {
        fprintf(stderr, "golden %s: bad header\n", name);
        exit(1);
    }
    size_t n = (size_t)*w * (size_t)*h * 4;
    uint8_t *pix = malloc(n ? n : 1);
    if (!pix || fread(pix, 1, n, f) != n) {
        fprintf(stderr, "golden %s: short read\n", name);
        exit(1);
    }
    fclose(f);
    return pix;
}
// Close enough when within an absolute or relative epsilon; Go and libm differ in the last bits.
static inline int near(double a, double b, double eps) {
    double d = fabs(a - b);
    return d <= eps || d <= eps * fmax(fabs(a), fabs(b));
}
#endif
