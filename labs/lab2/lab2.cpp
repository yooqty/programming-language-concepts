// sin(x) with a home-made 128-bit floating point (C++98), for |x| <= 100000.
// The computation uses only + - * / and integers.
// <math.h> is used only for the reference sin() and in the tests.

#include <stdio.h>
#include <math.h>

typedef unsigned long u32;

// value = sign * M * 2^(exp-127); M = 8 limbs of 16 bits, m[7] is the highest
struct F128 { int sign, exp; u32 m[8]; };

// W is a 10-limb number: value = sign * W * 2^(e-143)
static F128 normalize(u32 w[10], int sign, int e)
{
    F128 r = { 0, 0, {0} };
    int i;
    u32 any = 0, c;
    for (i = 0; i < 10; ++i) any |= w[i];
    if (!any) return r; // if all 0, return 0 (r with sign = 0)

    while (w[9]) {
        // too big: shift right
        for (i = 0; i < 9; ++i)
            w[i] = (w[i] >> 1) | ((w[i + 1] & 1) << 15);
        w[9] >>= 1; ++e;
    }
    while (!(w[8] & 0x8000UL)) { // 0x8000 = 32786 = 2^15; UL - insigned long
        // too small: shift left
        for (i = 8; i > 0; --i)
            w[i] = ((w[i] << 1) | (w[i - 1] >> 15)) & 0xFFFFUL; // left shift by 1 bit
        w[0] = (w[0] << 1) & 0xFFFFUL; --e;
    }
    c = w[0] >> 15; // round
    for (i = 0; i < 8; ++i) {
        c += w[i + 1]; r.m[i] = c & 0xFFFFUL; c >>= 16;
    }
    if (c) { r.m[7] = 0x8000UL; ++e; } // round-half-up
    r.sign = sign; r.exp = e;
    return r;
}

static F128 fromInt(long n) // |n| <= 65535
{
    u32 w[10] = {0};
    w[1] = (u32)(n < 0 ? -n : n);
    return normalize(w, n < 0 ? -1 : 1, 127);
}

static F128 add(F128 a, F128 b)
{
    if (!a.sign) return b; // if a = 0
    if (!b.sign) return a; // if b = 0

    int i, swap = b.exp > a.exp; // make |a| >= |b|
    if (b.exp == a.exp)
        for (i = 7; i >= 0; --i)
            if (a.m[i] != b.m[i]) { swap = b.m[i] > a.m[i]; break; }
    if (swap) { F128 t = a; a = b; b = t; }

    int d = a.exp - b.exp;
    if (d >= 144) return a;

    u32 w[10] = {0}, s[11] = {0};
    for (i = 0; i < 8; ++i) s[i + 1] = b.m[i];

    int ls = d / 16, bs = d % 16; // ls - full limbs shift; bs - bits shift
    u32 c = 0; // c - carry
    for (i = 0; i < 10; ++i) {
        u32 v = 0;
        if (i + ls < 10)
            v = ((s[i + ls] >> bs) | (s[i + ls + 1] << (16 - bs))) & 0xFFFFUL; // shift b to the right by d bit
        u32 u = (i >= 1 && i <= 8) ? a.m[i - 1] : 0;
        if (a.sign == b.sign) {
            c += u + v; w[i] = c & 0xFFFFUL; c >>= 16;
        } else {
            u32 t = 0x10000UL + u - v - c; // 0x10000 = 2^16
            w[i] = t & 0xFFFFUL; c = 1 - (t >> 16);
        }
    }
    return normalize(w, a.sign, a.exp);
}

static F128 neg(F128 a) { a.sign = -a.sign; return a; }

static F128 mul(const F128& a, const F128& b)
{
    u32 p[17] = {0}; // 8 + 8 + 1 = 17 - max for multiplication of two 8-limbed numbers
    int i, j;
    for (i = 0; i < 8; ++i) { // a limbs cycle
        u32 c = 0;
        for (j = 0; j < 8; ++j) { // b limbs cycle
            c += p[i + j] + a.m[i] * b.m[j];
            p[i + j] = c & 0xFFFFUL; c >>= 16;
        }
        p[i + 8] = c;
    }
    // keep the upper limbs p[7..16]
    return normalize(p + 7, a.sign * b.sign, a.exp + b.exp + 1);
}

static F128 divSmall(const F128& a, u32 d) // 0 < d <= 65535
{
    u32 w[10], rem = 0;
    int i;
    for (i = 9; i >= 0; --i) {
        u32 cur = (rem << 16) + (i >= 2 ? a.m[i - 2] : 0);
        w[i] = cur / d; rem = cur % d;
    }
    return normalize(w, a.sign, a.exp - 16);
}

static F128 fromDouble(double x)
{
    F128 r = { 0, 0, {0} };
    if (x == 0.0) return r;
    r.sign = 1;
    if (x < 0) { r.sign = -1; x = -x; }
    while (x >= 2.0) { x /= 2.0; ++r.exp; }
    while (x < 1.0)  { x *= 2.0; --r.exp; }
    x *= 32768.0;
    for (int i = 7; i >= 0; --i) {
        r.m[i] = (u32)x;
        x = (x - (double)r.m[i]) * 65536.0;
    }
    return r;
}

static double toDouble(const F128& a)
{
    if (!a.sign) return 0.0;
    double k = (a.m[7] * 65536.0 + a.m[6]) * 65536.0 + a.m[5];
    k = k * 32.0 + (a.m[4] >> 11); // top 53 bits
    u32 guard = a.m[4] & 0x400UL;
    u32 sticky = (a.m[4] & 0x3FFUL) | a.m[3] | a.m[2] | a.m[1] | a.m[0];
    if (guard && (sticky || (a.m[4] & 0x800UL))) k += 1.0;
    int s = a.exp - 52;
    while (s > 0) { k *= 2.0; --s; }
    while (s < 0) { k /= 2.0; ++s; }
    return a.sign * k;
}

// atan(1/q) = 1/q - 1/(3q^3) + 1/(5q^5) - ...
static F128 atanInv(u32 q, int terms)
{
    F128 p = divSmall(fromInt(1), q), s = p;
    for (int k = 1; k < terms; ++k) {
        p = neg(divSmall(p, q * q));
        s = add(s, divSmall(p, 2 * k + 1));
    }
    return s;
}

static F128 g_pio2; // pi/2 (machin formula)

static void init()
{
    g_pio2 = add(mul(fromInt(8), atanInv(5, 30)),
                 neg(mul(fromInt(2), atanInv(239, 10))));
}

// sin(x + shift*pi/2): shift = 0 gives sin, shift = 1 gives cos
static F128 sin128(double x, int shift)
{
    double q = toDouble(fromDouble(x)) / toDouble(g_pio2);
    long n = (long)(q + (q >= 0 ? 0.5 : -0.5)); // round to the closet int
    F128 r = add(fromDouble(x), neg(mul(g_pio2, fromInt(n))));
    F128 r2 = mul(r, r);

    int quad = (int)(((n + shift) % 4 + 4) % 4);
    int odd = quad % 2; // odd quadrant: cosine series
    F128 one = fromInt(1), s = one;
    for (int k = 16; k >= 1; --k) { // taylor series, horner scheme
        u32 d = odd ? (2 * k - 1) * 2 * k : 2 * k * (2 * k + 1);
        s = add(one, neg(divSmall(mul(s, r2), d)));
    }
    if (!odd) s = mul(s, r);
    return quad >= 2 ? neg(s) : s;
}

double my_sin(double x)
{
    double ax = x < 0 ? -x : x;
    if (!(ax <= 100000.0)) { double z = 0.0; return z / z; } // NaN
    if (ax < 1e-8) return x; // sin(x) rounds to x
    return toDouble(sin128(x, 0));
}

int main()
{
    init();
    int i, total = 0, differ = 0;
    double maxStd = 0.0, maxId = 0.0;

    printf("      x                  my_sin                std::sin  err_std (ULP)\n");
    for (i = 0; i <= 100000; ++i) {
        // 50000 points on a wide range, the rest near multiples of pi/2
        double x = i < 50000 ? -100000.0 + i * 4.000037
                             : (i - 50000) * 1.5707963267948966;
        if (x > 100000.0 || x < -100000.0) continue;
        double mine = my_sin(x), lib = sin(x);
        double es = 0.0;
        if (x >= 1e-8 || x <= -1e-8) {
            F128 exact = sin128(x, 0);
            F128 diff = add(exact, neg(fromDouble(lib)));
            if (diff.sign) {
                diff.exp -= exact.exp - 52;
                es = fabs(toDouble(diff));
            }
            F128 c = sin128(x, 1); // sin^2 + cos^2 = 1
            double id = fabs(toDouble(add(add(mul(exact, exact), mul(c, c)),
                                          neg(fromInt(1)))));
            if (id > maxId) maxId = id;
        }
        ++total;
        if (mine != lib) ++differ;
        if (es > maxStd) maxStd = es;
        if (i % 5000 == 0)
            printf("%12.4f  %22.17g  %22.17g  %.3f\n", x, mine, lib, es);
    }
    printf("\npoints tested           : %d\n", total);
    printf("results that differ     : %d\n", differ);
    printf("max error of std::sin   : %.6f ULP\n", maxStd);
    printf("max |sin^2+cos^2-1|     : %.3g\n", maxId);
    return 0;
}