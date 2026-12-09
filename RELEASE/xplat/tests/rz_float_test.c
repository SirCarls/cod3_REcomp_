/* rz_float_test.c: rz_float.h against the CPU's own chop arithmetic. Zero differences or it fails.
 *
 * [waw-decomp/bro1-native1] 2026-12-01. Build (x86-64, gcc or clang):
 *   cc -O2 -ffp-contract=off -frounding-math -I../include rz_float_test.c -o rz_float_test
 * Run: ./rz_float_test [millions of random cases per operation and mode, default 100]
 *
 * SSE: ADDSS, SUBSS, MULSS, DIVSS with MXCSR = 0x1F80 | chop, under each of the four FTZ/DAZ combinations, against
 * rz_*_bits with the same flags. x87: control word 0x0C3F (precision 24 bits, chop, all masked): fadd, fsub, fmul on
 * float inputs and on chained 24-bit results (a*b + c, exponents past float's range), stored as double, against
 * rz24_*; and fstp to float against rz24_store_float.
 * Inputs: every pair from an edge list (zeros, denormals, the smallest and largest normals, powers of two and their
 * neighbors, 1.5 x 2^23 and its neighbors, infinities, NaNs) and random cases: fully random bit patterns, pairs with
 * close exponents, pairs with exponents 26-32 apart (the add's exact/inexact border), and denormal-heavy pairs. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xmmintrin.h>

#include "xplat/rz_float.h"

static uint64_t rng_state = 0x9E3779B97F4A7C15ull;
static uint32_t rnd32(void)
{
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

enum { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_COUNT };
static const char *const op_name[OP_COUNT] = { "add", "sub", "mul", "div" };

static uint32_t hw_sse(int op, uint32_t a, uint32_t b, unsigned flags)
{
    const unsigned int saved = _mm_getcsr();
    __m128 x = _mm_set_ss(rz_float(a)), y = _mm_set_ss(rz_float(b)), r;

    _mm_setcsr(0x1F80u | 0x6000u | ((flags & RZ_FTZ) ? 0x8000u : 0) | ((flags & RZ_DAZ) ? 0x0040u : 0));
    __asm__ volatile("" : "+x"(x), "+x"(y));
    switch (op) {
    case OP_ADD: r = _mm_add_ss(x, y); break;
    case OP_SUB: r = _mm_sub_ss(x, y); break;
    case OP_MUL: r = _mm_mul_ss(x, y); break;
    default:     r = _mm_div_ss(x, y); break;
    }
    __asm__ volatile("" : "+x"(r));
    _mm_setcsr(saved);
    return rz_bits(_mm_cvtss_f32(r));
}

static uint32_t sw_sse(int op, uint32_t a, uint32_t b, unsigned flags)
{
    switch (op) {
    case OP_ADD: return rz_add_bits(a, b, flags);
    case OP_SUB: return rz_sub_bits(a, b, flags);
    case OP_MUL: return rz_mul_bits(a, b, flags);
    default:     return rz_div_bits(a, b, flags);
    }
}

/* x87 under control word 0x0C3F: a op b, both loaded as doubles (exact 24-bit values), result stored as double. */
static double hw_x87(int op, double a, double b)
{
    unsigned short cw_saved, cw = 0x0C3F;
    double r;

    __asm__ volatile("fnstcw %0" : "=m"(cw_saved));
    __asm__ volatile("fldcw %0" : : "m"(cw));
    switch (op) {
    case OP_ADD: __asm__ volatile("fldl %1\n\tfaddl %2\n\tfstpl %0" : "=m"(r) : "m"(a), "m"(b)); break;
    case OP_SUB: __asm__ volatile("fldl %1\n\tfsubl %2\n\tfstpl %0" : "=m"(r) : "m"(a), "m"(b)); break;
    default:     __asm__ volatile("fldl %1\n\tfmull %2\n\tfstpl %0" : "=m"(r) : "m"(a), "m"(b)); break;
    }
    __asm__ volatile("fldcw %0" : : "m"(cw_saved));
    return r;
}

/* x87 a*b+c chained in the register (the product keeps its exponent past float's range) */
static double hw_x87_fma_chain(double a, double b, double c)
{
    unsigned short cw_saved, cw = 0x0C3F;
    double r;

    __asm__ volatile("fnstcw %0" : "=m"(cw_saved));
    __asm__ volatile("fldcw %0" : : "m"(cw));
    __asm__ volatile("fldl %1\n\tfmull %2\n\tfaddl %3\n\tfstpl %0" : "=m"(r) : "m"(a), "m"(b), "m"(c));
    __asm__ volatile("fldcw %0" : : "m"(cw_saved));
    return r;
}

static float hw_x87_store_float(double a)
{
    unsigned short cw_saved, cw = 0x0C3F;
    float r;

    __asm__ volatile("fnstcw %0" : "=m"(cw_saved));
    __asm__ volatile("fldcw %0" : : "m"(cw));
    __asm__ volatile("fldl %1\n\tfstps %0" : "=m"(r) : "m"(a));
    __asm__ volatile("fldcw %0" : : "m"(cw_saved));
    return r;
}

static double sw_x87(int op, double a, double b)
{
    switch (op) {
    case OP_ADD: return rz24_add(a, b);
    case OP_SUB: return rz24_sub(a, b);
    default:     return rz24_mul(a, b);
    }
}

static unsigned long long checked, failed;

static void report(const char *what, int op, unsigned flags, uint32_t a, uint32_t b, uint64_t hw, uint64_t sw)
{
    if (++failed <= 20)
        fprintf(stderr, "DIFF %s %s flags %u: a %08X b %08X hw %llX sw %llX\n", what, op < OP_COUNT ? op_name[op] : "?",
                flags, a, b, (unsigned long long)hw, (unsigned long long)sw);
}

static void check_pair(uint32_t a, uint32_t b)
{
    for (int op = 0; op < OP_COUNT; op++)
        for (unsigned flags = 0; flags < 4; flags++) {
            const uint32_t h = hw_sse(op, a, b, flags), s = sw_sse(op, a, b, flags);

            checked++;
            if (h != s)
                report("sse", op, flags, a, b, h, s);
        }
    /* x87: float inputs (no NaN payload games: NaNs and infinities are left to the SSE side) */
    if (!rz_is_inf_or_nan(a) && !rz_is_inf_or_nan(b)) {
        const double da = rz_float(a), db = rz_float(b);

        for (int op = 0; op < 3; op++) {
            const double h = hw_x87(op, da, db), s = sw_x87(op, da, db);

            checked++;
            if (rz_bits64(h) != rz_bits64(s))
                report("x87", op, 9, a, b, rz_bits64(h), rz_bits64(s));
        }
        {   /* chained: a*b + c in the register, the product's exponent unbounded */
            const double p = rz24_mul(da, db);
            const double c = (double)rz_float(rnd32());
            const double h = hw_x87_fma_chain(da, db, c);
            const double s = rz24_add(p, c);

            checked++;
            if (!(h != h && s != s) && rz_bits64(h) != rz_bits64(s))
                report("x87chain", 0, 9, a, b, rz_bits64(h), rz_bits64(s));
            {   /* store to float */
                const float hf = hw_x87_store_float(p), sf = rz24_store_float(p);

                checked++;
                if (p == p && rz_bits(hf) != rz_bits(sf))
                    report("x87store", 0, 9, a, b, rz_bits(hf), rz_bits(sf));
            }
        }
    }
}

static uint32_t random_close(uint32_t a)
{
    const int delta = (int)(rnd32() % 61u) - 30;           /* exponent within 30 of a's */
    int e = (int)((a >> 23) & 0xFF) + delta;

    if (e < 0) e = 0;
    if (e > 254) e = 254;
    return (rnd32() & 0x807FFFFFu) | ((uint32_t)e << 23);
}

int main(int argc, char **argv)
{
    const long millions = argc > 1 ? atol(argv[1]) : 100;
    static const uint32_t edge_base[] = {
        0x00000000, 0x00000001, 0x00000002, 0x007FFFFF, 0x00400000, 0x00800000, 0x00800001, 0x00FFFFFF,
        0x01000000, 0x0C000000, 0x33800000, 0x33FFFFFF, 0x34000000, 0x3EFFFFFF, 0x3F000000, 0x3F000001,
        0x3F7FFFFF, 0x3F800000, 0x3F800001, 0x3FFFFFFF, 0x40000000, 0x4B3FFFFF, 0x4B400000, 0x4B400001,
        0x4B7FFFFF, 0x4B800000, 0x4C000000, 0x5F000000, 0x7E7FFFFF, 0x7EFFFFFF, 0x7F000000, 0x7F7FFFFE,
        0x7F7FFFFF, 0x7F800000, 0x7F800001, 0x7FBFFFFF, 0x7FC00000, 0x7FC00001, 0x7FFFFFFF, 0x3DCCCCCD,
        0x3EAAAAAB, 0x40490FDB, 0x40C90FDB, 0x3E22F983, 0x4096CBE4,
    };
    const int nbase = (int)(sizeof edge_base / sizeof edge_base[0]);
    uint32_t edges[2 * sizeof edge_base / sizeof edge_base[0]];
    int nedge = 0;

    for (int i = 0; i < nbase; i++) {
        edges[nedge++] = edge_base[i];
        edges[nedge++] = edge_base[i] | 0x80000000u;
    }
    for (int i = 0; i < nedge; i++)
        for (int j = 0; j < nedge; j++)
            check_pair(edges[i], edges[j]);
    fprintf(stderr, "edges: %llu checks, %llu differences\n", checked, failed);

    for (long m = 0; m < millions; m++) {
        for (int k = 0; k < 1000000 / 4; k++) {
            const uint32_t a = rnd32();
            uint32_t b;

            switch (k & 3) {
            case 0:  b = rnd32(); break;                                       /* any bits */
            case 1:  b = random_close(a); break;                                /* exponents within 30 */
            case 2: {                                                           /* gap 26-32 (add's border) */
                const int gap = 26 + (int)(rnd32() % 7u);
                int e = (int)((a >> 23) & 0xFF) - gap;
                b = (rnd32() & 0x807FFFFFu) | ((uint32_t)(e < 0 ? 0 : e) << 23);
                break;
            }
            default: b = rnd32() & 0x80FFFFFFu; break;                          /* denormals and tiny normals */
            }
            check_pair(a, b);
            check_pair(b, a);
        }
        if ((m + 1) % 10 == 0)
            fprintf(stderr, "%ld/%ld million rounds: %llu checks, %llu differences\n", m + 1, millions, checked,
                    failed);
    }
    printf("rz_float_test: %llu checks, %llu differences\n", checked, failed);
    return failed ? 1 : 0;
}
