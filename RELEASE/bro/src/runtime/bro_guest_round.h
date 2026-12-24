/* bro_guest_round.h: the game's float maths rounded the way the game asked for, without touching the host's mode.
 *
 * [waw-decomp/bro1-native1] 2026-12-08. Big Red One sets round-toward-zero ("chop") for both its x87 (control word,
 * Phys_Init 0x00234450 and the CRT's _controlfp) and its SSE code (MXCSR |= 0x6000), and the Xbox's Pentium III
 * rounded every inexact result that way. The lifted code computed with the host's default, round to nearest: measured
 * on real x87 (proof/PROOF-native-x87.md, "rounding direction"), 47% of results came out one unit in the last place
 * away from the Xbox's. The rounding direction was the only difference left.
 *
 * tools/bro_decomp/guest_round.py rewrites the generated C's rounding points to call these: x87 add, subtract,
 * multiply, divide and square root (formerly RECOMP_FP_PC(a op b)), x87 stores to a float, and SSE addss / subss /
 * mulss / divss / sqrtss, addps / subps / mulps / divps and cvtsi2ss. Each reads the guest's own rounding bits
 * (g_fp_control_word bits 10-11 for the x87, g_mxcsr bits 13-14 for SSE; both thread-local, so each game thread
 * follows its own) and:
 *   - round to nearest: today's operation, unchanged;
 *   - toward zero (and, for the x87, down and up): the exactly rounded result, computed in the host's default mode.
 * SSE down/up are left to the host's nearest: the game never sets them (searched: 3 ldmxcsr sites, all 0x1F80 |
 * 0x6000 or the value saved before).
 *
 * How the x87 forms are exact: the host computes p = the double nearest to the true result t and, with error-free
 * transformations valid in round-to-nearest (TwoSum; Dekker's product split, no FMA needed), the sign of t - p. That
 * sign is all a directed rounding needs: under precision control 24 bits, cut p to 24 bits; the cut is too far from
 * zero only when p itself sits on the 24-bit grid and t lies nearer zero, so step one 24-bit unit toward zero then.
 * Under 53 or 64 bits (the stack is double-backed, as before), step p one double unit when t lies on the other side.
 * Division and square root get the sign from an exact remainder (a - q*b, x - s*s by the same product split).
 * The SSE forms use xplat/rz_float.h, whose results match the CPU's own chop instructions bit for bit.
 *
 * Proof: bro/tests/guest_round_test.c runs every form against the CPU's own x87 (fldcw, precision 24/53/64, all
 * four rounding modes) and SSE (MXCSR chop, FTZ/DAZ combinations) on edge cases and random inputs; zero differences.
 *
 * Needs the host in round to nearest on the game threads (the default; nothing in the port changes it unless the
 * A/B switches BRO_HOST_MXCSR=1 or BRO_CHOP_NATIVE=0 are given, and then BRO_GUEST_ROUNDING turns itself off).
 * BRO_GUEST_ROUNDING=0 runs today's nearest-everywhere code (A/B runs only). */
#ifndef BRO_GUEST_ROUND_H
#define BRO_GUEST_ROUND_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "xplat/rz_float.h"

/* 1: follow the guest's rounding (default); 0: nearest everywhere (BRO_GUEST_ROUNDING=0, A/B only). Set once at
 * start-up in bro_chop_wrappers.c. */
extern int bro_guest_rounding;

/* ---- x87 ------------------------------------------------------------------------------------------------------ */

static inline uint64_t bgr_bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline double bgr_double(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }

/* t - p for p = a * b rounded to nearest: Dekker's exact product error (inputs well inside double's range). */
static inline double bgr_product_error(double a, double b, double p)
{
    const double split = 134217729.0;                   /* 2^27 + 1 */
    const double ca = split * a, cb = split * b;
    const double ah = ca - (ca - a), al = a - ah;
    const double bh = cb - (cb - b), bl = b - bh;

    return ((ah * bh - p) + ah * bl + al * bh) + al * bl;
}

/* The guest's rounding of the true result t, given p (t rounded to nearest double) and the sign of t - p (above,
 * below or 0). cw is the guest's x87 control word: RC bits 10-11 (1 down, 2 up, 3 toward zero), PC bits 8-9 (0 = 24
 * bits; otherwise the double-backed stack's 53). Never called for RC 0. */
static inline double bgr_round_directed(double p, double t_minus_p, uint16_t cw)
{
    const unsigned rc = (cw >> 10) & 3u;
    const int negative = p < 0.0;
    uint64_t u;

    if (p != p || p == INFINITY || p == -INFINITY || p == 0.0)
        return p;                       /* NaN, infinity, an exact zero (p = 0 only when t = 0) */
    u = bgr_bits(p);
    if ((cw & 0x300u) == 0) {           /* precision 24: one unit is 2^29 in the double's bits */
        const uint64_t unit = 1ull << 29;
        const uint64_t cut = u & ~(unit - 1u);
        /* t is exactly on the 24-bit grid only when p is and the error is 0 */
        const int exact = cut == u && t_minus_p == 0.0;
        /* where t sits against the cut: toward zero of it (only possible when p was on the grid and t is nearer 0) */
        const int below_cut = cut == u && t_minus_p != 0.0 && ((t_minus_p < 0.0) != negative);
        uint64_t chop = below_cut ? cut - unit : cut;   /* |t| cut to 24 bits; the bits are sign + magnitude */

        if (exact || rc == 3u)
            return bgr_double(chop);
        /* down: toward zero for t > 0, one unit away for t < 0; up: the mirror */
        if ((rc == 1u) == negative)
            chop += unit;
        return bgr_double(chop);
    }
    if (t_minus_p == 0.0)
        return p;
    if (rc == 3u)                       /* toward zero: p is too far out when t is on p's zero side */
        return ((t_minus_p < 0.0) != negative) ? bgr_double(u - 1u) : p;
    if (rc == 1u)                       /* down: t below p */
        return t_minus_p < 0.0 ? nextafter(p, -INFINITY) : p;
    return t_minus_p > 0.0 ? nextafter(p, INFINITY) : p;
}

static inline int bgr_x87_directed(uint16_t cw) { return (cw & 0xC00u) != 0 && bro_guest_rounding; }

static inline double bgr_fadd(double a, double b)
{
    const double p = a + b;
    const uint16_t cw = g_fp_control_word;

    if (!bgr_x87_directed(cw))
        return RECOMP_FP_PC(p);
    {
        const double bb = p - a;        /* TwoSum: the exact error of a + b */
        const double e = (a - (p - bb)) + (b - bb);

        if (p == 0.0 && e == 0.0)       /* an exact zero sum: -0 only from -0 + -0, or rounding down */
            return ((cw >> 10) & 3u) == 1u ? ((signbit(a) || signbit(b)) ? -0.0 : 0.0)
                                            : ((signbit(a) && signbit(b)) ? -0.0 : 0.0);
        return bgr_round_directed(p, e, cw);
    }
}
static inline double bgr_fsub(double a, double b) { return bgr_fadd(a, -b); }

static inline double bgr_fmul(double a, double b)
{
    const double p = a * b;
    const uint16_t cw = g_fp_control_word;

    if (!bgr_x87_directed(cw))
        return RECOMP_FP_PC(p);
    /* [fast] both significands in 26 bits (the low 27 of 52 zero: every value precision 24 or a float left on the
     * stack): the product has at most 52 bits, exact in a double, so no error term (Dekker's split is the slow part) */
    if (((bgr_bits(a) | bgr_bits(b)) & 0x7FFFFFFull) == 0)
        return bgr_round_directed(p, 0.0, cw);
    return bgr_round_directed(p, bgr_product_error(a, b, p), cw);
}

static inline double bgr_fdiv(double a, double b)
{
    const double q = a / b;
    const uint16_t cw = g_fp_control_word;

    if (!bgr_x87_directed(cw))
        return RECOMP_FP_PC(q);
    if (q != q || q == INFINITY || q == -INFINITY || q == 0.0)
        return q;
    {
        const double qb = q * b;
        const double r = (a - qb) - bgr_product_error(q, b, qb);  /* a - q*b, its sign exact (Sterbenz) */

        return bgr_round_directed(q, b < 0.0 ? -r : r, cw);      /* t - q has the sign of r / b */
    }
}

static inline double bgr_fsqrt(double a)
{
    const double s = sqrt(a);
    const uint16_t cw = g_fp_control_word;

    if (!bgr_x87_directed(cw))
        return RECOMP_FP_PC(s);
    if (!(s > 0.0) || s == INFINITY)
        return s;                       /* 0, -0, NaN, infinity */
    {
        const double ss = s * s;

        return bgr_round_directed(s, (a - ss) - bgr_product_error(s, s, ss), cw);
    }
}

/* fst / fstp to a float: rounds by RC whatever the precision. Toward zero: the significand cut (past float's range the
 * largest float, below it the denormal cut), as the x87 does with overflow and underflow masked. */
static inline float bgr_fst32(double v)
{
    const unsigned rc = (g_fp_control_word >> 10) & 3u;

    if (rc == 3u && bro_guest_rounding) {
        const uint64_t u = bgr_bits(v);
        const unsigned e = (unsigned)(u >> 52) & 0x7FFu;

        if (e >= 1023u - 126u && e <= 1023u + 127u)     /* [fast] a normal float after the cut: cut the significand */
            return (float)bgr_double(u & ~((1ull << 29) - 1u));
        return rz_float(rz_from_double_bits(v, 0));
    }
    return (float)v;                    /* nearest (and down/up, which the game never stores under) */
}

/* ---- SSE ------------------------------------------------------------------------------------------------------- */

static inline int bgr_sse_chop(void) { return ((g_mxcsr >> 13) & 3u) == 3u && bro_guest_rounding; }
static inline unsigned bgr_sse_flags(void)
{
    return ((g_mxcsr & 0x8000u) ? RZ_FTZ : 0u) | ((g_mxcsr & 0x40u) ? RZ_DAZ : 0u);
}

/* [fast] 2026-12-08 (coordinator: uncapped 452 -> 330 fps on Linux, 315 -> 164 under Wine with the rz_* forms): the
 * common case in doubles. With both inputs normal floats (or zero) and the result a normal float, chop = the double
 * nearest the true result (p) cut to 24 bits, one float unit nearer zero when p sits on the float grid and the true
 * result lies nearer zero (the same rule as bgr_round_directed's precision 24; the float grid is part of the double
 * grid, so p can't be on the far side of a float point). The sign of the true result minus p comes from TwoSum (add),
 * is 0 (a float product is exact in a double), or from Dekker's exact remainder (divide, square root). Anything else
 * (a denormal in or out, which FTZ/DAZ decide, an exact zero sum, infinity, NaN, past float's range) takes the rz_*
 * bit-exact path as before. */
static inline int bgr_ss_normal_in(float f)     /* zero or a normal float: not a denormal, infinity or NaN */
{
    const uint32_t e = rz_bits(f) & 0x7F800000u;

    return e != 0x7F800000u && (e != 0 || (rz_bits(f) & 0x7FFFFFFFu) == 0);
}
/* p cut to a float, or 0 with *ok = 0 when the result isn't safely a normal float (|p| in [2^-125, 2^128)) */
static inline float bgr_ss_cut(double p, double t_minus_p, int *ok)
{
    uint64_t u = bgr_bits(p), cut;
    const unsigned e = (unsigned)(u >> 52) & 0x7FFu;

    if (e < 1023u - 125u || e > 1023u + 127u) {
        *ok = 0;
        return 0.0f;
    }
    cut = u & ~((1ull << 29) - 1u);
    if (cut == u && t_minus_p != 0.0 && ((t_minus_p < 0.0) != (p < 0.0)))
        cut -= 1ull << 29;
    *ok = 1;
    return (float)bgr_double(cut);
}
static inline float bgr_ss_add_chop(float a, float b)
{
    if (bgr_ss_normal_in(a) && bgr_ss_normal_in(b)) {
        const double x = a, y = b, p = x + y, bb = p - x, err = (x - (p - bb)) + (y - bb);
        int ok;
        const float r = bgr_ss_cut(p, err, &ok);

        if (ok)
            return r;
    }
    return rz_float(rz_add_bits(rz_bits(a), rz_bits(b), bgr_sse_flags()));
}
static inline float bgr_ss_sub_chop(float a, float b)
{
    if (bgr_ss_normal_in(a) && bgr_ss_normal_in(b)) {
        const double x = a, y = -(double)b, p = x + y, bb = p - x, err = (x - (p - bb)) + (y - bb);
        int ok;
        const float r = bgr_ss_cut(p, err, &ok);

        if (ok)
            return r;
    }
    return rz_float(rz_sub_bits(rz_bits(a), rz_bits(b), bgr_sse_flags()));    /* its own NaN rules, as before */
}
static inline float bgr_ss_mul_chop(float a, float b)
{
    if (bgr_ss_normal_in(a) && bgr_ss_normal_in(b)) {
        const double p = (double)a * (double)b;     /* exact: 24 x 24 bits */
        int ok;
        const float r = bgr_ss_cut(p, 0.0, &ok);

        if (ok)
            return r;
        if (p == 0.0)
            return (float)p;                        /* a zero factor: the zero with the product's sign */
    }
    return rz_float(rz_mul_bits(rz_bits(a), rz_bits(b), bgr_sse_flags()));
}
static inline float bgr_ss_div_chop(float a, float b)
{
    if (bgr_ss_normal_in(a) && bgr_ss_normal_in(b) && b != 0.0f) {
        const double x = a, y = b, q = x / y, qy = q * y;
        const double r = (x - qy) - bgr_product_error(q, y, qy);   /* x - q*y, its sign exact */
        int ok;
        const float f = bgr_ss_cut(q, y < 0.0 ? -r : r, &ok);

        if (ok)
            return f;
        if (q == 0.0)
            return (float)q;                        /* 0 / b: the zero with the quotient's sign */
    }
    return rz_float(rz_div_bits(rz_bits(a), rz_bits(b), bgr_sse_flags()));
}
static inline float bgr_ss_sqrt_chop(float a)
{
    if (bgr_ss_normal_in(a) && a > 0.0f) {
        const double x = a, s = sqrt(x), ss = s * s;
        int ok;
        const float f = bgr_ss_cut(s, (x - ss) - bgr_product_error(s, s, ss), &ok);

        if (ok)
            return f;
    }
    return rz_float(rz_sqrt_bits(rz_bits(a), bgr_sse_flags()));
}

static inline float bgr_ss_add(float a, float b) { return bgr_sse_chop() ? bgr_ss_add_chop(a, b) : a + b; }
static inline float bgr_ss_sub(float a, float b) { return bgr_sse_chop() ? bgr_ss_sub_chop(a, b) : a - b; }
static inline float bgr_ss_mul(float a, float b) { return bgr_sse_chop() ? bgr_ss_mul_chop(a, b) : a * b; }
static inline float bgr_ss_div(float a, float b) { return bgr_sse_chop() ? bgr_ss_div_chop(a, b) : a / b; }
static inline float bgr_ss_sqrt(float a) { return bgr_sse_chop() ? bgr_ss_sqrt_chop(a) : sqrtf(a); }
/* cvtsi2ss: a 32-bit integer is exact in a double; above 2^24 it rounds to float by MXCSR */
static inline float bgr_cvtsi2ss(int32_t i)
{
    if (!bgr_sse_chop())
        return (float)i;
    if (i > -(1 << 24) && i < (1 << 24))
        return (float)i;                            /* [fast] exact */
    return (float)bgr_double(bgr_bits((double)i) & ~((1ull << 29) - 1u));    /* |i| >= 2^24: cut to 24 bits */
}

#define BGR_PACKED(name, scalar, plain)                                    \
    static inline RecompXmm name(RecompXmm a, RecompXmm b) {               \
        if (!bgr_sse_chop()) return plain(a, b);                           \
        { RecompXmm r; int i;                                              \
          for (i = 0; i < 4; ++i) r.f[i] = scalar##_chop(a.f[i], b.f[i]);  \
          return r; }                                                      \
    }
BGR_PACKED(bgr_ps_add, bgr_ss_add, XMM_ADD)
BGR_PACKED(bgr_ps_sub, bgr_ss_sub, XMM_SUB)
BGR_PACKED(bgr_ps_mul, bgr_ss_mul, XMM_MUL)
BGR_PACKED(bgr_ps_div, bgr_ss_div, XMM_DIV)
#undef BGR_PACKED

#endif
