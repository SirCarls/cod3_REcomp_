/* rz_float.h: single-precision float math rounded toward zero, exact, without touching the CPU's rounding mode.
 *
 * [waw-decomp/bro1-native1] 2026-12-01. Shared by Big Red One and Finest Hour (both original Xbox games). Both games
 * set the FPU to round toward zero ("chop") at start-up and some of their code only works that way: Big Red One's
 * SSE code (Phys_Init 0x00234450: MXCSR |= 0x6000) folds angles by adding and taking off 1.5 x 2^23, which gives a
 * number's whole part only under chop; Finest Hour sets the x87 to 24-bit precision and chop once (its xbe 0x12CB70).
 * The ports used to get that by switching the host's rounding mode around the game's own code. This header computes
 * the same results with ordinary code that runs in the host's default mode (round to nearest), so native rewrites of
 * those functions need no mode switch, and give the same bits on every compiler and CPU.
 *
 * How each operation is exact (a, b are floats; "exact" means the double result is the true real result):
 *   - a * b: two 24-bit significands make at most 48 bits and float exponents stay far inside double's range, so the
 *     double product is exact. Truncating its bits to float is chop.
 *   - a + b: when the exponents of a and b differ by at most 28 the exact sum needs at most 53 bits: the double sum
 *     is exact. When they differ by more, the smaller one is below half a float step of the larger one, so the chop
 *     result is the larger one (same signs) or the float one step nearer zero (opposite signs).
 *   - a / b: the double quotient is within one float step of the truth; the candidate and its neighbor away from zero
 *     are checked with exact double products (candidate x b against a) and the right one kept.
 *   - The conversion double -> float works on the bits: the significand is cut, never rounded; past the largest float
 *     it gives the largest float (chop never reaches infinity); below the smallest normal it gives the denormal
 *     with the bits cut (or zero with flush to zero).
 * NaN rules are the SSE ones: the first operand's NaN (quieted), else the second's; invalid operations give the
 * default NaN 0xFFC00000.
 *
 * Flags: RZ_FTZ (results that would be denormal become zero of the same sign, as MXCSR bit 15) and RZ_DAZ (denormal
 * inputs read as zero of the same sign, as MXCSR bit 6). Big Red One runs with neither (its MXCSR is 0x1F80 | 0x6000).
 *
 * The x87 24-bit precision mode (Finest Hour): rz24_* keep a value in a double with its significand cut to 24 bits and
 * the exponent unbounded (the x87 register's range), as the x87 does before a value is stored; rz24_store_float()
 * then converts to float as fst does under chop.
 *
 * Proof: xplat/tests/rz_float_test.c compares every operation with the CPU's own instructions run in chop mode
 * (SSE with every MXCSR flag combination; x87 with control word precision 24 bits, chop) on edge cases and hundreds
 * of millions of random bit patterns; it must report zero differences. Written from the IEEE 754 rules and Intel's
 * SDM descriptions of ADDSS/MULSS/DIVSS/SUBSS and MXCSR; no outside code. */
#ifndef RZ_FLOAT_H
#define RZ_FLOAT_H

#include <stdint.h>
#include <string.h>
#include <math.h>

#define RZ_FTZ 1u
#define RZ_DAZ 2u

#define RZ_DEFAULT_NAN 0xFFC00000u
#define RZ_QUIET_BIT   0x00400000u

static inline uint32_t rz_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float rz_float(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint64_t rz_bits64(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline double rz_double(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }

static inline int rz_is_nan(uint32_t u) { return (u & 0x7FFFFFFFu) > 0x7F800000u; }
static inline int rz_is_inf_or_nan(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u; }
static inline int rz_is_denormal(uint32_t u) { return (u & 0x7F800000u) == 0 && (u & 0x007FFFFFu) != 0; }

/* DAZ: a denormal input reads as zero of the same sign. */
static inline uint32_t rz_in(uint32_t u, unsigned flags)
{
    return ((flags & RZ_DAZ) && rz_is_denormal(u)) ? (u & 0x80000000u) : u;
}

/* FTZ on a float result. */
static inline uint32_t rz_out(uint32_t u, unsigned flags)
{
    return ((flags & RZ_FTZ) && rz_is_denormal(u)) ? (u & 0x80000000u) : u;
}

/* An exact double (or any double) to float, cutting the significand: chop. */
static inline uint32_t rz_from_double_bits(double d, unsigned flags)
{
    const uint64_t u = rz_bits64(d);
    const uint32_t sign = (uint32_t)(u >> 32) & 0x80000000u;
    const int exp = (int)((u >> 52) & 0x7FF);
    const uint64_t mant = u & 0x000FFFFFFFFFFFFFull;
    int e;

    if (exp == 0x7FF) {
        if (mant == 0)
            return sign | 0x7F800000u;                                  /* infinity stays infinity */
        return sign | 0x7F800000u | RZ_QUIET_BIT | (uint32_t)(mant >> 29);   /* NaN: payload cut, quieted */
    }
    if (exp == 0)
        return sign;                                                    /* zero or a double denormal: zero */
    e = exp - 1023;
    if (e > 127)
        return sign | 0x7F7FFFFFu;                                      /* past the largest float: the largest */
    if (e >= -126)
        return sign | ((uint32_t)(e + 127) << 23) | (uint32_t)(mant >> 29);
    if (flags & RZ_FTZ)
        return sign;
    {
        const int shift = 52 - (e + 149);                               /* denormal: units of 2^-149 */
        const uint64_t m = mant | 0x0010000000000000ull;

        return sign | (shift >= 64 ? 0u : (uint32_t)(m >> shift));
    }
}

/* SSE NaN rule for a two-operand instruction: the first operand's NaN, quieted, else the second's. */
static inline int rz_nan_operand(uint32_t a, uint32_t b, uint32_t *out)
{
    if (rz_is_nan(a)) { *out = a | RZ_QUIET_BIT; return 1; }
    if (rz_is_nan(b)) { *out = b | RZ_QUIET_BIT; return 1; }
    return 0;
}

/* floor(log2 |x|) of a finite non-zero float, denormals included. */
static inline int rz_exponent(uint32_t u)
{
    const int field = (int)((u >> 23) & 0xFF);
    uint32_t m = u & 0x007FFFFFu;
    int p = -1;

    if (field)
        return field - 127;
    while (m) { m >>= 1; p++; }
    return -149 + p;
}

static inline uint32_t rz_mul_bits(uint32_t a, uint32_t b, unsigned flags)
{
    uint32_t r;

    a = rz_in(a, flags);
    b = rz_in(b, flags);
    if (rz_nan_operand(a, b, &r))
        return r;
    if (rz_is_inf_or_nan(a) || rz_is_inf_or_nan(b)) {
        if (((a & 0x7FFFFFFFu) == 0) || ((b & 0x7FFFFFFFu) == 0))
            return RZ_DEFAULT_NAN;                                      /* infinity x zero */
        return ((a ^ b) & 0x80000000u) | 0x7F800000u;
    }
    return rz_out(rz_from_double_bits((double)rz_float(a) * (double)rz_float(b), flags), flags);
}

static inline uint32_t rz_add_bits(uint32_t a, uint32_t b, unsigned flags)
{
    uint32_t r, big, small;

    a = rz_in(a, flags);
    b = rz_in(b, flags);
    if (rz_nan_operand(a, b, &r))
        return r;
    if (rz_is_inf_or_nan(a) || rz_is_inf_or_nan(b)) {
        if (rz_is_inf_or_nan(a) && rz_is_inf_or_nan(b) && ((a ^ b) & 0x80000000u))
            return RZ_DEFAULT_NAN;                                      /* infinity minus infinity */
        return rz_is_inf_or_nan(a) ? a : b;
    }
    if ((a & 0x7FFFFFFFu) == 0 || (b & 0x7FFFFFFFu) == 0) {
        if ((a & 0x7FFFFFFFu) == 0 && (b & 0x7FFFFFFFu) == 0)
            return a & b & 0x80000000u;                                 /* -0 only from -0 + -0 under chop */
        return rz_out((a & 0x7FFFFFFFu) ? a : b, flags);
    }
    if ((a & 0x7FFFFFFFu) >= (b & 0x7FFFFFFFu)) { big = a; small = b; } else { big = b; small = a; }
    if (rz_exponent(big) - rz_exponent(small) <= 28) {
        const double sum = (double)rz_float(a) + (double)rz_float(b);   /* exact (see the header) */

        if (sum == 0.0)
            return 0u;                                                  /* x + (-x) is +0 under chop */
        return rz_out(rz_from_double_bits(sum, flags), flags);
    }
    if (!((big ^ small) & 0x80000000u))
        return big;                                                     /* the small one is cut off */
    return rz_out(big - 1u, flags);                                     /* one step nearer zero */
}

static inline uint32_t rz_sub_bits(uint32_t a, uint32_t b, unsigned flags)
{
    uint32_t r;

    if (rz_nan_operand(rz_in(a, flags), rz_in(b, flags), &r))
        return r;                                                       /* the NaN as given, sign not flipped */
    return rz_add_bits(a, b ^ 0x80000000u, flags);
}

static inline uint32_t rz_div_bits(uint32_t a, uint32_t b, unsigned flags)
{
    uint32_t r, mag, sign;
    double qa, qb;

    a = rz_in(a, flags);
    b = rz_in(b, flags);
    if (rz_nan_operand(a, b, &r))
        return r;
    sign = (a ^ b) & 0x80000000u;
    if (rz_is_inf_or_nan(a))
        return rz_is_inf_or_nan(b) ? RZ_DEFAULT_NAN : (sign | 0x7F800000u);
    if (rz_is_inf_or_nan(b))
        return sign;
    if ((b & 0x7FFFFFFFu) == 0)
        return (a & 0x7FFFFFFFu) == 0 ? RZ_DEFAULT_NAN : (sign | 0x7F800000u);
    if ((a & 0x7FFFFFFFu) == 0)
        return sign;
    qa = (double)rz_float(a & 0x7FFFFFFFu);
    qb = (double)rz_float(b & 0x7FFFFFFFu);
    mag = rz_from_double_bits(qa / qb, 0);                              /* |q| cut: at most one step off */
    if (mag && (double)rz_float(mag) * qb > qa)                       /* products of floats: exact in double */
        mag -= 1u;                                                      /* too big: one step down */
    else if (mag < 0x7F7FFFFFu && (double)rz_float(mag + 1u) * qb <= qa)
        mag += 1u;                                                      /* the next one still fits */
    return rz_out(sign | mag, flags);
}

/* sqrtss under chop. [bro1-native1 2026-12-08] The double square root of a float is the true root rounded to nearest;
 * cut to float it is at most one step too big (only when it rounded up onto a float), and a float's square is exact in
 * double, so one comparison settles it. sqrt(-0) is -0, a negative number gives the default NaN. */
static inline uint32_t rz_sqrt_bits(uint32_t a, unsigned flags)
{
    uint32_t r;
    double x, rf;

    a = rz_in(a, flags);
    if (rz_is_nan(a))
        return a | RZ_QUIET_BIT;
    if ((a & 0x7FFFFFFFu) == 0)
        return a;
    if (a & 0x80000000u)
        return RZ_DEFAULT_NAN;
    if (a == 0x7F800000u)
        return a;
    x = (double)rz_float(a);
    r = rz_from_double_bits(sqrt(x), 0);
    rf = (double)rz_float(r);
    if (rf * rf > x)
        r -= 1u;
    return rz_out(r, flags);
}

static inline float rz_mul(float a, float b) { return rz_float(rz_mul_bits(rz_bits(a), rz_bits(b), 0)); }
static inline float rz_add(float a, float b) { return rz_float(rz_add_bits(rz_bits(a), rz_bits(b), 0)); }
static inline float rz_sub(float a, float b) { return rz_float(rz_sub_bits(rz_bits(a), rz_bits(b), 0)); }
static inline float rz_div(float a, float b) { return rz_float(rz_div_bits(rz_bits(a), rz_bits(b), 0)); }
static inline float rz_sqrt(float a) { return rz_float(rz_sqrt_bits(rz_bits(a), 0)); }

/* ---- x87, precision 24 bits, chop (Finest Hour's mode) -------------------------------------------------------
 * A value in an x87 register is kept as a double whose significand has at most 24 bits; its exponent may go past
 * float's range (the register has 15 exponent bits), so these never clamp. Inputs are such values (floats loaded with
 * fld are exact). */
static inline double rz24_cut(double d)
{
    uint64_t u = rz_bits64(d);

    if (((u >> 52) & 0x7FF) == 0x7FF || ((u >> 52) & 0x7FF) == 0)
        return d;                       /* NaN, infinity, zero; double denormals don't arise from float inputs */
    u &= ~((1ull << 29) - 1u);
    return rz_double(u);
}
static inline double rz24_mul(double a, double b) { return rz24_cut(a * b); }   /* 24 x 24 bits: exact in double */
static inline double rz24_add(double a, double b)
{
    const uint64_t ua = rz_bits64(a), ub = rz_bits64(b);
    const int ea = (int)((ua >> 52) & 0x7FF), eb = (int)((ub >> 52) & 0x7FF);

    if (ea == 0 || eb == 0 || ea == 0x7FF || eb == 0x7FF || (ea > eb ? ea - eb : eb - ea) <= 28) {
        const double sum = a + b;       /* exact for 24-bit inputs this close */

        return sum == 0.0 && ea && eb ? 0.0 : rz24_cut(sum);
    }
    {
        const double big = ea > eb ? a : b, small = ea > eb ? b : a;
        uint64_t u = rz_bits64(big);

        if ((rz_bits64(big) ^ rz_bits64(small)) >> 63 == 0)
            return big;
        /* one 24-bit step nearer zero; at a power of two the step below is half as big */
        u -= 1ull << 29;
        return rz_double(u);
    }
}
static inline double rz24_sub(double a, double b) { return rz24_add(a, -b); }
/* fst / fstp to a float under chop: the 24-bit value cut to float range (the largest float past it; denormals cut). */
static inline float rz24_store_float(double d) { return rz_float(rz_from_double_bits(d, 0)); }

#endif
