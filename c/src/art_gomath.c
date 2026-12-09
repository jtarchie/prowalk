// Go's math.Sin, Cos and Atan2 as compiled for arm64: pure Go Cephes with the compiler's FMA fusions, so pixels match.
#include "art_internal.h"

#include <math.h>
#include <string.h>

#pragma clang fp contract(off)

static const double sinC[6] = {
    1.58962301576546568060e-10, -2.50507477628578072866e-8, 2.75573136213857245213e-6,
    -1.98412698295895385996e-4, 8.33333333332211858878e-3,  -1.66666666666666307295e-1,
};
static const double cosC[6] = {
    -1.13585365213876817300e-11, 2.08757008419747316778e-9,  -2.75573141792967388112e-7,
    2.48015872888517045348e-5,   -1.38888888888730564116e-3, 4.16666666666665929218e-2,
};

#define PI4A 7.85398125648498535156e-1
#define PI4B 3.77489470793079817668e-8
#define PI4C 2.69515142907905952645e-15
#define FOUR_OVER_PI 0x1.45f306dc9c883p+0
#define REDUCE_THRESHOLD 536870912.0

static double poly(const double *c, double zz) {
    double p = fma(c[0], zz, c[1]);
    for (int i = 2; i < 6; i++) {
        p = fma(p, zz, c[i]);
    }
    return p;
}

static double reduce(double x, uint64_t *j) {
    uint64_t jj = (uint64_t)(x * FOUR_OVER_PI);
    double y = (double)jj;
    if ((jj & 1) == 1) {
        jj++;
        y++;
    }
    j[0] = jj & 7;
    double z = fma(-y, PI4A, x);
    z = fma(-y, PI4B, z);
    return fma(-y, PI4C, z);
}

static double sinPoly(double z, double zz) { return fma(z * zz, poly(sinC, zz), z); }

static double cosPoly(double zz) { return fma(zz * zz, poly(cosC, zz), fma(-0.5, zz, 1.0)); }

double art_sin(double x) {
    if (x == 0 || isnan(x)) {
        return x;
    }
    if (isinf(x)) {
        return (double)NAN;
    }
    bool sign = false;
    if (x < 0) {
        x = -x;
        sign = true;
    }
    if (x >= REDUCE_THRESHOLD) {
        return sign ? -sin(x) : sin(x); // ponytail: libm past 2^29; port Go's trigReduce if art ever gets such angles
    }
    uint64_t j = 0;
    double z = reduce(x, &j);
    if (j > 3) {
        sign = !sign;
        j -= 4;
    }
    double zz = z * z;
    double y = (j == 1 || j == 2) ? cosPoly(zz) : sinPoly(z, zz);
    return sign ? -y : y;
}

double art_cos(double x) {
    if (isnan(x) || isinf(x)) {
        return (double)NAN;
    }
    x = fabs(x);
    if (x >= REDUCE_THRESHOLD) {
        return cos(x); // ponytail: libm past 2^29; port Go's trigReduce if art ever gets such angles
    }
    bool sign = false;
    uint64_t j = 0;
    double z = reduce(x, &j);
    if (j > 3) {
        j -= 4;
        sign = !sign;
    }
    if (j > 1) {
        sign = !sign;
    }
    double zz = z * z;
    double y = (j == 1 || j == 2) ? sinPoly(z, zz) : cosPoly(zz);
    return sign ? -y : y;
}

static double xatan(double x) {
    const double P0 = -8.750608600031904122785e-01, P1 = -1.615753718733365076637e+01,
                 P2 = -7.500855792314704667340e+01, P3 = -1.228866684490136173410e+02,
                 P4 = -6.485021904942025371773e+01, Q0 = +2.485846490142306297962e+01,
                 Q1 = +1.650270098316988542046e+02, Q2 = +4.328810604912902668951e+02,
                 Q3 = +4.853903996359136964868e+02, Q4 = +1.945506571482613964425e+02;
    double z = x * x;
    double num = fma(fma(fma(fma(P0, z, P1), z, P2), z, P3), z, P4);
    double den = fma(fma(fma(fma(fma(x, x, Q0), z, Q1), z, Q2), z, Q3), z, Q4);
    z = z * num / den;
    return fma(x, z, x);
}

static double satan(double x) {
    const double morebits = 6.123233995736765886130e-17, tan3pio8 = 2.41421356237309504880;
    if (x <= 0.66) {
        return xatan(x);
    }
    if (x > tan3pio8) {
        return M_PI / 2 - xatan(1 / x) + morebits;
    }
    return M_PI / 4 + xatan((x - 1) / (x + 1)) + 0.5 * morebits;
}

static double goAtan(double x) {
    if (x == 0) {
        return x;
    }
    if (x > 0) {
        return satan(x);
    }
    return -satan(-x);
}

double art_atan2(double y, double x) {
    if (isnan(y) || isnan(x)) {
        return (double)NAN;
    }
    if (y == 0) {
        if (x >= 0 && !signbit(x)) {
            return copysign(0, y);
        }
        return copysign(M_PI, y);
    }
    if (x == 0) {
        return copysign(M_PI / 2, y);
    }
    if (isinf(x) || isinf(y)) {
        return atan2(y, x); // ponytail: libm for infinities; the art never feeds them
    }
    double q = goAtan(y / x);
    if (x < 0) {
        if (q <= 0) {
            return q + M_PI;
        }
        return q - M_PI;
    }
    return q;
}

static double goLog(double x) {
    const double ln2Hi = 6.93147180369123816490e-01, ln2Lo = 1.90821492927058770002e-10, L1 = 6.666666666666735130e-01,
                 L2 = 3.999999999940941908e-01, L3 = 2.857142874366239149e-01, L4 = 2.222219843214978396e-01,
                 L5 = 1.818357216161805012e-01, L6 = 1.531383769920937332e-01, L7 = 1.479819860511658591e-01;
    if (isnan(x) || (isinf(x) && x > 0)) {
        return x;
    }
    if (x < 0) {
        return (double)NAN;
    }
    if (x == 0) {
        return -(double)INFINITY;
    }
    int ki = 0;
    double f1 = frexp(x, &ki);
    if (f1 < M_SQRT2 / 2) {
        f1 += f1;
        ki--;
    }
    double f = f1 - 1;
    double k = (double)ki;
    double s = f / (2 + f);
    double s2 = s * s;
    double s4 = s2 * s2;
    double t1 = fma(s4, fma(s4, fma(s4, L7, L5), L3), L1);
    double t2 = s4 * fma(s4, fma(s4, L6, L4), L2);
    double R = fma(s2, t1, t2);
    double hf = 0.5 * f;
    double inner = fma(s, fma(hf, f, R), k * ln2Lo);
    return fma(k, ln2Hi, -(fma(hf, f, -inner) - f));
}

// goExp follows exp_arm64.s, Go's hand-written arm64 Exp.
static double goExp(double x) {
    const double ln2Hi = 6.93147180369123816490e-01, ln2Lo = 1.90821492927058770002e-10,
                 log2e = 1.44269504088896338700e+00, P1 = 1.66666666666666657415e-01, P2 = -2.77777777770155933842e-03,
                 P3 = 6.61375632143793436117e-05, P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08;
    if (isnan(x)) {
        return x;
    }
    if (x > 7.09782712893383973096e+02) {
        return (double)INFINITY;
    }
    if (x < -7.45133219101941108420e+02) {
        return 0;
    }
    if (fabs(x) < 0x1p-28) {
        return 1 + x;
    }
    double kf = x < 0 ? fma(log2e, x, -0.5) : fma(log2e, x, 0.5);
    int64_t k = (int64_t)kf;
    kf = (double)k;
    double hi = fma(-kf, ln2Hi, x);
    double lo = kf * ln2Lo;
    double r = hi - lo;
    double t = r * r;
    double p = fma(fma(fma(fma(P5, t, P4), t, P3), t, P2), t, P1);
    double c = fma(-p, t, r);
    double y = 1 - ((lo - (r * c) / (2 - c)) - hi);
    uint64_t bits = 0;
    memcpy(&bits, &y, sizeof bits);
    uint64_t frac = bits & 0x000fffffffffffffULL;
    int64_t e = (int64_t)(bits >> 52) + k;
    double m = 1;
    if (e < 1) {
        e += 52;
        m = 0x1p-52;
    }
    bits = ((uint64_t)e << 52) | frac;
    memcpy(&y, &bits, sizeof y);
    return y * m;
}

// art_pow is Go's math.Pow for the finite, non-negative bases the art feeds it.
double art_pow(double x, double y) {
    if (y == 0 || x == 1) {
        return 1;
    }
    if (y == 1) {
        return x;
    }
    if (isnan(x) || isnan(y) || x == 0 || x < 0 || isinf(x) || isinf(y)) {
        return pow(x, y); // ponytail: libm for the special cases; port Go's branches if a caller ever reaches them
    }
    if (y == 0.5) {
        return sqrt(x);
    }
    if (y == -0.5) {
        return 1 / sqrt(x);
    }
    double yi = 0;
    double yf = modf(fabs(y), &yi);
    if (yi >= 0x1p63) {
        return pow(x, y); // ponytail: as above, overflow territory
    }
    double a1 = 1.0;
    int ae = 0;
    if (yf != 0) {
        if (yf > 0.5) {
            yf--;
            yi++;
        }
        a1 = goExp(yf * goLog(x));
    }
    int xe = 0;
    double x1 = frexp(x, &xe);
    for (int64_t i = (int64_t)yi; i != 0; i >>= 1) {
        if (xe < -(1 << 12) || (1 << 12) < xe) {
            ae += xe;
            break;
        }
        if ((i & 1) == 1) {
            a1 *= x1;
            ae += xe;
        }
        double sq = x1 * x1;
        xe *= 2; // Go shifts a signed int; doubling avoids C UB on negatives
        if (sq < .5) {
            sq = fma(x1, x1, sq); // Go fuses x1 += x1 back into the squaring
            xe--;
        }
        x1 = sq;
    }
    if (y < 0) {
        a1 = 1 / a1;
        ae = -ae;
    }
    return ldexp(a1, ae);
}
