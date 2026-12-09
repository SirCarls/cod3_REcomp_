/* guest_round_bench.c: what the game's rounding (bro_guest_round.h) costs per operation. [waw-decomp/bro1-native1]
 * 2026-12-08. Each line times a dependent chain (every result feeds the next operation, so nothing overlaps or
 * vectorizes away) of one form, with the guest's mode set as the game sets it (x87 chop + precision 24, MXCSR 0x7F80),
 * against today's nearest form (RECOMP_FP_PC / plain float). ns per operation, best of 5. Build as guest_round_test.c;
 * run it alone (a timing). The game-level cost is the uncapped fps of the A/B's g0 vs g1. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "recomp_types.h"

RECOMP_TLS uint16_t g_fp_control_word = 0x0F7F;   /* the game's: chop, precision 24 */
RECOMP_TLS uint32_t g_mxcsr = 0x7F80;             /* the game's: chop, masked */
int bro_guest_rounding = 1;

#include "bro_guest_round.h"

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static volatile double sink_d;
static volatile float sink_f;
#define N_OPS 20000000L
#define TIME(label, init, step, sink)                                                         \
    do {                                                                                      \
        double best = 1e9;                                                                    \
        for (int rep = 0; rep < 5; ++rep) {                                                   \
            init; double t0 = now();                                                          \
            for (long i = 0; i < N_OPS; ++i) { step; }                                        \
            double t = now() - t0; sink; if (t < best) best = t;                              \
        }                                                                                     \
        printf("%-34s %6.2f ns/op\n", label, best * 1e9 / N_OPS);                             \
    } while (0)

int main(void)
{
    volatile double kd = 1.0000001; volatile float kf = 1.0000001f;
    const double cd = kd, ed = 0.9999999; const float cf = kf, ef = 0.9999999f;
    double x; float y; RecompXmm v, w;

    TIME("x87 add, nearest (RECOMP_FP_PC)", x = 1.0, x = RECOMP_FP_PC((x + cd) - cd + 1e-9), sink_d = x);
    TIME("x87 add, chop (bgr_fadd)", x = 1.0, x = bgr_fadd(bgr_fadd(x, cd), -cd + 1e-9), sink_d = x);
    TIME("x87 mul, nearest (RECOMP_FP_PC)", x = 1.0, x = RECOMP_FP_PC(x * cd * ed), sink_d = x);
    TIME("x87 mul, chop (bgr_fmul)", x = 1.0, x = bgr_fmul(bgr_fmul(x, cd), ed), sink_d = x);
    TIME("x87 div, nearest (RECOMP_FP_PC)", x = 1.0, x = RECOMP_FP_PC(x / cd), sink_d = x);
    TIME("x87 div, chop (bgr_fdiv)", x = 1.0, x = bgr_fdiv(x, cd), sink_d = x);
    TIME("fst m32, nearest ((float))", x = 1.0, x = (double)(float)(x * cd), sink_d = x);
    TIME("fst m32, chop (bgr_fst32)", x = 1.0, x = (double)bgr_fst32(x * cd), sink_d = x);
    TIME("addss, nearest", y = 1.0f, y = (y + cf) - cf, sink_f = y);
    TIME("addss, chop (bgr_ss_add)", y = 1.0f, y = bgr_ss_add(bgr_ss_add(y, cf), -cf), sink_f = y);
    TIME("mulss, nearest", y = 1.0f, y = y * cf * ef, sink_f = y);
    TIME("mulss, chop (bgr_ss_mul)", y = 1.0f, y = bgr_ss_mul(bgr_ss_mul(y, cf), ef), sink_f = y);
    memset(&w, 0, sizeof w);
    for (int k = 0; k < 4; ++k) w.f[k] = cf;
    TIME("addps, nearest (XMM_ADD)", memset(&v, 0, sizeof v), v = XMM_ADD(v, w), sink_f = v.f[0]);
    TIME("addps, chop (bgr_ps_add)", memset(&v, 0, sizeof v), v = bgr_ps_add(v, w), sink_f = v.f[0]);
    return 0;
}
