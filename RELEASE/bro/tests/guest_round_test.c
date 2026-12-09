/* guest_round_test.c: bro_guest_round.h against the CPU's own x87 and SSE units. [waw-decomp/bro1-native1] 2026-12-08
 *
 * For each form the generated code now calls (bgr_fadd/fsub/fmul/fdiv/fsqrt, bgr_fst32, bgr_ss_*, bgr_cvtsi2ss), the
 * same inputs go through the real instruction with the guest's mode loaded into the CPU (x87: fldcw with precision 24,
 * 53, 64 and every rounding mode; SSE: MXCSR chop with every FTZ/DAZ combination), and the bits are compared. The
 * x87 reference keeps its result in the 80-bit register and stores it to a double (exact under precision 24 and 53;
 * under 64 a directed rounding to 64 bits and then to 53 is one directed rounding, which is what the double-backed
 * stack models). Inputs: edge cases, float-valued doubles (what fld of a float gives), full 53-bit doubles and integer
 * values, signs mixed, exponents near and far apart.
 *
 *   gcc -O2 -ffp-contract=off -I<xboxrecomp>/templates/runtime -I<xplat>/include -I<bro>/src/runtime \
 *       guest_round_test.c -lm -o guest_round_test && ./guest_round_test [cases]
 * Exit 0 and "0 differ" for every line: pass. x86-64 hosts only (it runs the x87 and SSE instructions directly). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <xmmintrin.h>
#include "recomp_types.h"

RECOMP_TLS uint16_t g_fp_control_word = 0x037F;
RECOMP_TLS uint32_t g_mxcsr = 0x1F80;
int bro_guest_rounding = 1;

#include "bro_guest_round.h"

static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint64_t next64(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return rng;
}

static uint64_t dbits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static double from_bits(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
static int same(double a, double b) { return dbits(a) == dbits(b) || (a != a && b != b); }
static int same_f(float a, float b) { return rz_bits(a) == rz_bits(b) || (a != a && b != b); }

/* An input of one of the shapes the game's x87 values take. */
static double input(void)
{
    const uint64_t r = next64();
    const int kind = (int)(r % 8);
    const double sign = (r >> 8) & 1 ? -1.0 : 1.0;
    const int exp = (int)((r >> 9) % 80) - 40;           /* 2^-40 .. 2^40 */
    const uint64_t m = next64();

    switch (kind) {
    case 0: case 1: case 2:                              /* a float (fld dword) */
        return sign * ldexp((double)((m & 0xFFFFFF) | 0x800000), exp - 23);
    case 3: case 4:                                      /* a full double */
        return sign * ldexp((double)((m & 0xFFFFFFFFFFFFFull) | 0x10000000000000ull), exp - 52);
    case 5:                                              /* an integer (fild) */
        return sign * (double)(int32_t)(m >> 32);
    case 6:                                              /* small, near a power of two */
        return sign * ldexp(1.0 + ((double)(m & 7) - 3.0) * ldexp(1.0, -23), exp);
    default: {                                           /* edge values */
        static const double edge[] = { 0.0, -0.0, 1.0, -1.0, 0.5, 3.0, 12582912.0, 1e30, 1e-30, 0.1 };
        return edge[m % (sizeof edge / sizeof edge[0])];
    }
    }
}

/* ---- the CPU's x87 ---- */
__attribute__((noinline)) static double x87_ref(int op, double a, double b, uint16_t cw)
{
    uint16_t old;
    volatile long double x = a, y = b, r;
    volatile double out;

    __asm__ volatile("fnstcw %0" : "=m"(old) :: "memory");
    __asm__ volatile("fldcw %0" :: "m"(cw) : "memory");
    switch (op) {
    case 0: r = x + y; break;
    case 1: r = x - y; break;
    case 2: r = x * y; break;
    case 3: r = x / y; break;
    default: { long double t = x; __asm__ volatile("fsqrt" : "+t"(t)); r = t; break; }
    }
    out = (double)r;
    __asm__ volatile("fldcw %0" :: "m"(old) : "memory");
    return out;
}

__attribute__((noinline)) static float x87_store_ref(double v, uint16_t cw)
{
    uint16_t old;
    volatile long double x = v;
    volatile float out;

    __asm__ volatile("fnstcw %0" : "=m"(old) :: "memory");
    __asm__ volatile("fldcw %0" :: "m"(cw) : "memory");
    out = (float)x;
    __asm__ volatile("fldcw %0" :: "m"(old) : "memory");
    return out;
}

/* ---- the CPU's SSE with MXCSR set ---- */
__attribute__((noinline)) static float sse_ref(int op, float a, float b, unsigned mxcsr)
{
    const unsigned old = _mm_getcsr();
    volatile float x = a, y = b, r;

    _mm_setcsr(mxcsr);
    switch (op) {
    case 0: r = x + y; break;
    case 1: r = x - y; break;
    case 2: r = x * y; break;
    case 3: r = x / y; break;
    default: r = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); break;
    }
    _mm_setcsr(old);
    return r;
}

__attribute__((noinline)) static float sse_cvt_ref(int32_t i, unsigned mxcsr)
{
    const unsigned old = _mm_getcsr();
    volatile float r;

    _mm_setcsr(mxcsr);
    r = _mm_cvtss_f32(_mm_cvtsi32_ss(_mm_setzero_ps(), i));
    _mm_setcsr(old);
    return r;
}

static float finput(void)
{
    float f;
    const uint32_t r = (uint32_t)next64();
    switch (r % 4) {
    case 0: { uint32_t u = (uint32_t)next64(); memcpy(&f, &u, 4); return f; }      /* any bit pattern */
    case 1: { uint32_t u = (uint32_t)next64() & 0x807FFFFFu; memcpy(&f, &u, 4); return f; }   /* denormals */
    default: return (float)input();
    }
}

int main(int argc, char **argv)
{
    const long cases = argc > 1 ? atol(argv[1]) : 2000000;
    static const char *const opname[] = { "fadd", "fsub", "fmul", "fdiv", "fsqrt" };
    static const char *const rcname[] = { "nearest", "down", "up", "chop" };
    static const char *const pcname[] = { "24", "?", "53", "64" };
    int failed = 0;

    for (int pc = 0; pc < 4; pc += (pc == 0 ? 2 : 1))
        for (int rc = 0; rc < 4; ++rc)
            for (int op = 0; op < 5; ++op) {
                const uint16_t cw = (uint16_t)(0x007F | (pc << 8) | (rc << 10));
                long differ = 0;

                for (long i = 0; i < cases / 20; ++i) {
                    double a = input(), b = input(), want, got;

                    if (op == 4) a = fabs(a);
                    if (op == 3 && b == 0.0) b = 1.0;
                    /* the double-backed stack's values are what the guest's own precision left in it */
                    if (pc == 0) { a = rz24_cut(a); b = rz24_cut(b); }
                    want = x87_ref(op, a, b, cw);
                    g_fp_control_word = cw;
                    got = op == 0 ? bgr_fadd(a, b) : op == 1 ? bgr_fsub(a, b) : op == 2 ? bgr_fmul(a, b)
                        : op == 3 ? bgr_fdiv(a, b) : bgr_fsqrt(a);
                    if (rc == 0) continue;       /* nearest is today's model (RECOMP_FP_PC), not under test here */
                    if (!same(want, got)) {
                        if (++differ <= 3)
                            printf("  %s pc%s %s: %a %a: cpu %a ours %a\n", opname[op], pcname[pc], rcname[rc],
                                   a, b, want, got);
                    }
                }
                if (rc) {
                    printf("x87 %-5s precision %s %-7s: %ld cases, %ld differ\n", opname[op], pcname[pc], rcname[rc],
                           cases / 20, differ);
                    failed |= differ != 0;
                }
            }

    {   /* fst m32 under chop */
        long differ = 0;
        for (long i = 0; i < cases / 4; ++i) {
            double v = input();
            if (i % 3 == 0) v = ldexp(v, (int)(next64() % 300) - 150);    /* past float's range both ways */
            g_fp_control_word = 0x0C7F;
            if (!same_f(x87_store_ref(v, 0x0C7F), bgr_fst32(v)) && ++differ <= 3)
                printf("  fst32 %a: cpu %a ours %a\n", v, x87_store_ref(v, 0x0C7F), bgr_fst32(v));
        }
        printf("x87 fst m32 chop: %ld cases, %ld differ\n", cases / 4, differ);
        failed |= differ != 0;
    }

    for (unsigned fl = 0; fl < 4; ++fl) {   /* SSE under chop, FTZ/DAZ combinations */
        const unsigned mxcsr = 0x1F80u | 0x6000u | ((fl & 1) ? 0x8000u : 0) | ((fl & 2) ? 0x40u : 0);
        static const char *const sse[] = { "addss", "subss", "mulss", "divss", "sqrtss" };

        g_mxcsr = mxcsr;
        for (int op = 0; op < 5; ++op) {
            long differ = 0;
            for (long i = 0; i < cases / 20; ++i) {
                const float a = finput(), b = finput();
                const float want = sse_ref(op, a, b, mxcsr);
                const float got = op == 0 ? bgr_ss_add(a, b) : op == 1 ? bgr_ss_sub(a, b)
                                : op == 2 ? bgr_ss_mul(a, b) : op == 3 ? bgr_ss_div(a, b) : bgr_ss_sqrt(a);
                if (!same_f(want, got) && ++differ <= 3)
                    printf("  %s mxcsr %04X: %a %a: cpu %a ours %a\n", sse[op], mxcsr, a, b, want, got);
            }
            printf("sse %-6s mxcsr 0x%04X: %ld cases, %ld differ\n", sse[op], mxcsr, cases / 20, differ);
            failed |= differ != 0;
        }
        {
            long differ = 0;
            for (long i = 0; i < cases / 20; ++i) {
                const int32_t v = (int32_t)next64();
                if (!same_f(sse_cvt_ref(v, mxcsr), bgr_cvtsi2ss(v)) && ++differ <= 3)
                    printf("  cvtsi2ss %d: cpu %a ours %a\n", v, sse_cvt_ref(v, mxcsr), bgr_cvtsi2ss(v));
            }
            printf("sse cvtsi2ss mxcsr 0x%04X: %ld cases, %ld differ\n", mxcsr, cases / 20, differ);
            failed |= differ != 0;
        }
    }
    printf("%s\n", failed ? "FAILED" : "all forms match the CPU");
    return failed;
}
