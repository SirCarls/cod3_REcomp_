/* Big Red One: the game's functions that only work with SSE rounding toward zero, run that way.
 *
 * [waw-decomp/bro1] 2026-11-25, the owner's x87 question (coordinator's x87 audit #1, #2). The game sets round toward
 * zero at start-up (Phys_Init 0x00234450: __controlfp chop and MXCSR |= 0x6000); the port keeps the host rounding to
 * nearest (a standing player crept with chop everywhere, d243), so only code that relies on chop gets it, as the fast
 * sine and cosine already does (bro_fast_sincos.c, 0x000110F0). These five reduce an angle or a phase by adding and
 * taking off 1.5 x 2^23 (12582912.0): under chop that gives x's whole part, under nearest the nearest whole number,
 * so the remainder lands in [-0.5, 0.5] instead of [0, 1): sines off by up to 0.40 (39,211 of 72,001 angles off by
 * more than 1e-3 in the audit's test; 2.6e-6 at worst under chop):
 *   apsSinCos 0x000A06E0 (effect emitters' quaternions, 8 Fx*_DrawQuads), Water_GetHeight 0x00044EE0 (two folds;
 *   G_FloatOnWater), FxCircleDomain_Generate 0x000A6250, cdSimpleAlpha_PulseColor 0x00049CD0,
 *   cdOcean_SetWaveConstants 0x0004F810 (the add-then-sub form: floor under chop, round under nearest).
 * Each is the game's own code (the recompiler's sub_<address>_lifted) run with the host's MXCSR set to chop and the
 * game's own flush-to-zero / denormals-are-zero bits, then put back. (nglUpdateScene's and nglInitDebugMeshes' copies
 * are in stand-ins / debug code and never run.) BRO_CHOP_WRAPPERS=0: run them as the rest, rounding to nearest.
 *
 * Also Sys_Milliseconds (0x002B1CA0) natively: the game takes the time stamp counter since its first call x
 * 1 / 733,333 (0x0083ED64) at the 24-bit precision Phys_Init sets, so the clock coarsened in long sessions (0.25 ms
 * steps after 1 hour, 1 ms after 2.3 h, 4 ms after 9.3 h: msec at 144 fps went 6/8, then 4/8). Here in double:
 * whole milliseconds whatever the session's length; _ftol's truncation as the game's tail jump does. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xmmintrin.h>

#include "recomp_types.h"
#include "ngl_log.h"
#include "xbox_memory_layout.h"     /* xbox_HeapAlloc */

#define MXCSR_ROUND_TO_ZERO 0x6000u     /* RC (bits 13-14) = 11 */
#define MXCSR_FTZ_DAZ       0x8040u     /* flush to zero (bit 15), denormals are zero (bit 6) */
#define MXCSR_ALL_MASKED    0x1F80u     /* every exception masked */

#define SYS_TSC_NEED_BASE   0x008FEF19u /* byte: 1 until the first call takes the base */
#define SYS_TSC_BASE        0x0098B7F8u /* 64-bit time stamp at the first call */
#define SYS_MS_PER_TICK     0x0083ED64u /* float: 1 / 733,333 */

static int chop_on = -1;

static void run_chopped(void (*lifted)(void))
{
    unsigned int host;

    if (chop_on < 0) {
        const char *setting = getenv("BRO_CHOP_WRAPPERS");

        chop_on = !(setting && setting[0] == '0');
    }
    if (!lifted)
        return;
    if (!chop_on) {
        lifted();
        return;
    }
    host = _mm_getcsr();
    _mm_setcsr((host & ~(MXCSR_ROUND_TO_ZERO | MXCSR_FTZ_DAZ)) | MXCSR_ALL_MASKED | MXCSR_ROUND_TO_ZERO |
               (g_mxcsr & MXCSR_FTZ_DAZ));
    lifted();
    _mm_setcsr(host);
}

#define CHOPPED(name, address)                                          \
    void sub_##address##_lifted(void);                                  \
    void bro_chop_##name(void) { run_chopped(sub_##address##_lifted); }

void sub_000A06E0_lifted(void);

/* BRO_CHOP_SELFTEST=1: on apsSinCos's first call, the game's own apsSinCos(angle, &sine, &cosine) over 72,001 angles
 * (two turns each way, every 0.01 degree) with chop and with nearest, against libm; one log line. */
static void aps_self_test(void)
{
    const uint32_t out = xbox_HeapAlloc(16, 16);
    double worst[2] = { 0.0, 0.0 };
    long off[2] = { 0, 0 };

    if (!out)
        return;
    for (int chop = 0; chop < 2; chop++) {
        const int saved = chop_on;

        chop_on = chop;
        for (int i = 0; i <= 72000; i++) {
            const float a = (float)((i - 36000) * M_PI / 18000.0);
            uint32_t bits;
            double e;

            memcpy(&bits, &a, sizeof bits);
            g_esp -= 12u;
            MEM32(g_esp) = bits;
            MEM32(g_esp + 4) = out;
            MEM32(g_esp + 8) = out + 4u;
            g_esp -= 4u;
            MEM32(g_esp) = 0x000A06E0u;    /* a return address; only the callee's ret reads it */
            run_chopped(sub_000A06E0_lifted);
            g_esp += 12u;                   /* cdecl: the caller pops */
            e = fmax(fabs(MEMF(out) - sin(a)), fabs(MEMF(out + 4u) - cos(a)));
            worst[chop] = fmax(worst[chop], e);
            off[chop] += e > 1e-3;
        }
        chop_on = saved;
    }
    fprintf(stderr, "[chop] apsSinCos self-test, 72001 angles: toward zero worst %.2e (%ld off by >1e-3); "
            "to nearest worst %.3f (%ld off by >1e-3)\n", worst[1], off[1], worst[0], off[0]);
}

void bro_chop_aps_sin_cos(void)
{
    static int tested;

    if (!tested) {
        const char *setting = getenv("BRO_CHOP_SELFTEST");

        tested = 1;
        if (chop_on < 0)
            run_chopped(NULL);              /* reads the setting only */
        if (setting && setting[0] == '1')
            aps_self_test();
    }
    run_chopped(sub_000A06E0_lifted);
}
CHOPPED(water_get_height, 00044EE0)
CHOPPED(fx_circle_domain, 000A6250)
CHOPPED(pulse_color, 00049CD0)
CHOPPED(ocean_wave_constants, 0004F810)

/* Sys_Milliseconds (0x002B1CA0): no arguments; whole milliseconds since its first call in eax (edx: the high half, as
 * _ftol leaves it). */
void bro_sys_milliseconds(void)
{
    const uint64_t now = xbox_ReadTimeStampCounter();
    uint64_t base;
    int64_t ms;

    if (MEM8(SYS_TSC_NEED_BASE)) {
        MEM32(SYS_TSC_BASE) = (uint32_t)now;
        MEM32(SYS_TSC_BASE + 4) = (uint32_t)(now >> 32);
        MEM8(SYS_TSC_NEED_BASE) = 0;
    }
    base = (uint64_t)MEM32(SYS_TSC_BASE) | ((uint64_t)MEM32(SYS_TSC_BASE + 4) << 32);
    ms = (int64_t)((double)(int64_t)(now - base) * (double)MEMF(SYS_MS_PER_TICK));    /* truncated, as _ftol */
    g_eax = (uint32_t)ms;
    g_edx = (uint32_t)((uint64_t)ms >> 32);
    g_esp += 4u;
}
