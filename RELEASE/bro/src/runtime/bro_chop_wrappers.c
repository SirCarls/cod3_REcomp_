/* Big Red One: the game's functions that only work with rounding toward zero ("chop"), done natively.
 *
 * [waw-decomp/bro1] 2026-11-25, the owner's x87 question (coordinator's x87 audit #1, #2). The game sets round toward
 * zero at start-up (Phys_Init 0x00234450: __controlfp chop and MXCSR |= 0x6000); the port keeps the host rounding to
 * nearest (a standing player crept with chop everywhere, d243), so only code that relies on chop gets it. These
 * reduce an angle or a phase by adding and taking off 1.5 x 2^23 (12582912.0): under chop that gives x's whole part,
 * under nearest the nearest whole number, so the remainder lands in [-0.5, 0.5] instead of [0, 1): sines off by up to
 * 0.40 (39,211 of 72,001 angles off by more than 1e-3 in the audit's test; 2.6e-6 at worst under chop):
 *   apsSinCos 0x000A06E0 (effect emitters' quaternions, 8 Fx*_DrawQuads), Water_GetHeight 0x00044EE0 (two folds;
 *   G_FloatOnWater), FxCircleDomain_Generate 0x000A6250, cdSimpleAlpha_PulseColor 0x00049CD0,
 *   cdOcean_SetWaveConstants 0x0004F810 (the add-then-sub form: floor under chop, round under nearest).
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (owner: native only, no stand-in as a final state): the first four are now the
 * game's math written out here in C (FastSinCos 0x000110F0's too, for bro_fast_sincos.c), each float step through rz_float.h (exact chop arithmetic in the host's normal
 * rounding), so nothing switches the CPU's rounding mode for them any more. The steps, their order and the game's
 * constants are the game's (the constants read once from where the game keeps them); the results are bit for bit
 * what the game's own code gave under the old MXCSR switch: xplat/tests/bro_chop_native_test.c runs both on
 * millions of inputs (proof/PROOF-native-x87.md). Registers: what the game's code leaves in eax/ecx/edx is set the
 * same; xmm registers and the scratch below esp are not written (callers built with link-time code generation may
 * keep values in xmm registers the callee doesn't touch, so leaving them all alone is the safe side).
 * cdOcean_SetWaveConstants still runs the game's own code under the MXCSR switch until its callees are settled
 * (NATIVE-PLAN.md, WS2). BRO_CHOP_WRAPPERS=0: the old behavior (the game's code under the host's nearest rounding),
 * for A/B runs only; BRO_CHOP_NATIVE=0: the game's code under the old MXCSR switch (A/B against native);
 * BRO_CHOP_VERIFY=1: both on every call, compared (below).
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
#include "bro_sys_time.h"          /* [waw-decomp/bro1] 2026-12-01 jitter: the exact time of each call */
#include "xplat/rz_float.h"
#include "bro_chop_native.h"

#define MXCSR_ROUND_TO_ZERO 0x6000u     /* RC (bits 13-14) = 11 */
#define MXCSR_FTZ_DAZ       0x8040u     /* flush to zero (bit 15), denormals are zero (bit 6) */
#define MXCSR_ALL_MASKED    0x1F80u     /* every exception masked */

#define SYS_TSC_NEED_BASE   0x008FEF19u /* byte: 1 until the first call takes the base */
#define SYS_TSC_BASE        0x0098B7F8u /* 64-bit time stamp at the first call */
#define SYS_MS_PER_TICK     0x0083ED64u /* float: 1 / 733,333 */

/* ---- the game's constants, by the guest address its code reads them at ---------------------------------------- */

/* The cosine step all of these share (FastSinCos's, see bro_fast_sincos.c): for a lane value v,
 *   x = -|v| * S;  n = (x - B) + B  (x's whole part under chop);  y = |(n - x) - H| - Q;
 *   result = ((((c9 y^9 + c7 y^7) + c5 y^5) + c3 y^3) + c1 y),
 *   y^3 = y y^2, y^4 = y^2 y^2, y^5 = y y^4, y^7 = y^3 y^4, y^9 = y^5 y^4,
 * which is sin(2 pi y) = cos(v) (S = 1 / (2 pi), H = 1/2, Q = 1/4). Each function has its own copy of the tables,
 * one value a lane. */
struct chop_cos_table {
    uint32_t sign_mask[4];
    float scale[4], rounder[4], half[4], quarter[4], c1[4], c3[4], c5[4], c7[4], c9[4];
};

struct chop_cos_addresses {
    uint32_t sign_mask, scale, rounder, half, quarter, c1, c3, c5, c7, c9;
};

static void load_vec(float out[4], uint32_t address)
{
    for (int i = 0; i < 4; i++)
        out[i] = MEMF(address + 4u * (uint32_t)i);
}

static void load_cos_table(struct chop_cos_table *t, const struct chop_cos_addresses *a)
{
    for (int i = 0; i < 4; i++)
        t->sign_mask[i] = MEM32(a->sign_mask + 4u * (uint32_t)i);
    load_vec(t->scale, a->scale);
    load_vec(t->rounder, a->rounder);
    load_vec(t->half, a->half);
    load_vec(t->quarter, a->quarter);
    load_vec(t->c1, a->c1);
    load_vec(t->c3, a->c3);
    load_vec(t->c5, a->c5);
    load_vec(t->c7, a->c7);
    load_vec(t->c9, a->c9);
}

/* One lane of the shared cosine step in chop arithmetic; andnps / xorps with the sign mask as the game does. */
static float chop_cos_lane(const struct chop_cos_table *t, int lane, float v)
{
    const uint32_t mask = t->sign_mask[lane];
    const float x = rz_mul(rz_float(mask ^ (~mask & rz_bits(v))), t->scale[lane]);       /* -|v| * S */
    const float n = rz_add(rz_sub(x, t->rounder[lane]), t->rounder[lane]);               /* x's whole part */
    const float d = rz_sub(rz_sub(n, x), t->half[lane]);
    const float y = rz_sub(rz_float(~mask & rz_bits(d)), t->quarter[lane]);
    const float y2 = rz_mul(y, y), y4 = rz_mul(y2, y2);
    const float y3 = rz_mul(y, y2), y5 = rz_mul(y, y4);
    const float y9 = rz_mul(y5, y4), y7 = rz_mul(y3, y4);
    float sum = rz_add(rz_mul(y9, t->c9[lane]), rz_mul(y7, t->c7[lane]));

    sum = rz_add(sum, rz_mul(y5, t->c5[lane]));
    sum = rz_add(sum, rz_mul(y3, t->c3[lane]));
    return rz_add(sum, rz_mul(y, t->c1[lane]));
}

/* FastSinCos 0x000110F0 (the steps are in bro_fast_sincos.c) */
static const struct chop_cos_addresses fast_addresses = {
    0x0082E0B0u, 0x0082E1E0u, 0x008FEBD0u, 0x0082E1F0u, 0x0082E200u,
    0x0082E210u, 0x0082E220u, 0x0082E230u, 0x0082E240u, 0x0082E250u,
};
#define FAST_THREE_QUARTERS 0x0083EFE0u

/* apsSinCos 0x000A06E0 */
static const struct chop_cos_addresses aps_addresses = {
    0x007C8700u, 0x007C8830u, 0x008BBBD0u, 0x007C8840u, 0x007C8850u,
    0x007C8860u, 0x007C8870u, 0x007C8880u, 0x007C8890u, 0x007C88A0u,
};
#define APS_THREE_QUARTERS 0x0083EFE0u      /* K: lane 0 takes angle + K (its cosine is the sine) */

/* FxCircleDomain_Generate 0x000A6250 */
static const struct chop_cos_addresses circle_addresses = {
    0x007C90C0u, 0x007C91F0u, 0x008BBC80u, 0x007C9200u, 0x007C9210u,
    0x007C9220u, 0x007C9230u, 0x007C9240u, 0x007C9250u, 0x007C9260u,
};
#define CIRCLE_OFFSETS     0x007C9290u      /* added to the four lanes */
#define CIRCLE_SEED        0x00909F6Cu      /* the effects' random number */
#define CIRCLE_ONE         0x0083EB20u      /* taken off the random float in [1, 2) */
#define CIRCLE_TURN        0x0083EDACu      /* times this: an angle */

/* cdSimpleAlpha_PulseColor 0x00049CD0 */
static const struct chop_cos_addresses pulse_addresses = {
    0x007B4A10u, 0x007B4B40u, 0x00898220u, 0x007B4B50u, 0x007B4B60u,
    0x007B4B70u, 0x007B4B80u, 0x007B4B90u, 0x007B4BA0u, 0x007B4BB0u,
};
#define PULSE_TURN         0x0083EDACu
#define PULSE_ONE          0x007B4C68u
#define PULSE_HALF         0x0083EB24u

/* Water_GetHeight 0x00044EE0 */
static const struct chop_cos_addresses water_addresses = {
    0x007B3270u, 0x007B33A0u, 0x00897920u, 0x007B33B0u, 0x007B33C0u,
    0x007B33D0u, 0x007B33E0u, 0x007B33F0u, 0x007B3400u, 0x007B3410u,
};
#define WATER_TABLE        0x00901B30u      /* 0xD0 bytes a water: 13 vectors */
#define WATER_STRIDE       0xD0u
#define WATER_TIME         0x00901E90u
#define WATER_SCALE        0x007B3390u
#define WATER_DIVISOR      0x0083EB60u
#define WATER_THREE_QUARTERS 0x0083EFE0u
#define WATER_ONE          0x0083EB20u
#define WATER_FLOOR_MIN    0x0083EAFCu
#define WATER_TWO          0x007B32A0u      /* Newton's step: r (2 - r m) */
#define WATER_PHASE_SCALE  0x0083EBA8u
#define WATER_TOP          0x007B3290u

static struct chop_tables {
    struct chop_cos_table fast, aps, circle, pulse, water;
    float fast_k, aps_k, circle_offsets[4], circle_one, circle_turn, pulse_turn, pulse_one, pulse_half;
    float water_scale, water_divisor, water_k, water_one, water_floor_min, water_two[4], water_phase_scale,
        water_top[4];
} tables;
static volatile int tables_ready;

/* The game's constants never change after the image is loaded; a second thread loading them at the same moment
 * writes the same bytes. */
static void load_tables(void)
{
    if (tables_ready)
        return;
    load_cos_table(&tables.fast, &fast_addresses);
    load_cos_table(&tables.aps, &aps_addresses);
    load_cos_table(&tables.circle, &circle_addresses);
    load_cos_table(&tables.pulse, &pulse_addresses);
    load_cos_table(&tables.water, &water_addresses);
    tables.fast_k = MEMF(FAST_THREE_QUARTERS);
    tables.aps_k = MEMF(APS_THREE_QUARTERS);
    load_vec(tables.circle_offsets, CIRCLE_OFFSETS);
    tables.circle_one = MEMF(CIRCLE_ONE);
    tables.circle_turn = MEMF(CIRCLE_TURN);
    tables.pulse_turn = MEMF(PULSE_TURN);
    tables.pulse_one = MEMF(PULSE_ONE);
    tables.pulse_half = MEMF(PULSE_HALF);
    tables.water_scale = MEMF(WATER_SCALE);
    tables.water_divisor = MEMF(WATER_DIVISOR);
    tables.water_k = MEMF(WATER_THREE_QUARTERS);
    tables.water_one = MEMF(WATER_ONE);
    tables.water_floor_min = MEMF(WATER_FLOOR_MIN);
    load_vec(tables.water_two, WATER_TWO);
    tables.water_phase_scale = MEMF(WATER_PHASE_SCALE);
    load_vec(tables.water_top, WATER_TOP);
    tables_ready = 1;
}

/* ---- FastSinCos(angle): sine (eax), cosine (ecx) ---------------------------------------------------------------- */
void bro_native_fast_sin_cos(float angle, float out[2])
{
    load_tables();
    out[0] = chop_cos_lane(&tables.fast, 0, rz_add(angle, tables.fast_k));
    out[1] = chop_cos_lane(&tables.fast, 1, rz_add(angle, 0.0f));
}

/* ---- apsSinCos(angle, &sine, &cosine) ---------------------------------------------------------------------------- */
void bro_native_aps_sin_cos(float angle, float out[2])
{
    load_tables();
    out[0] = chop_cos_lane(&tables.aps, 0, rz_add(angle, tables.aps_k));        /* cos(a + 3 pi / 2) = sin(a) */
    out[1] = chop_cos_lane(&tables.aps, 1, rz_add(angle, 0.0f));               /* cos(a) */
}

/* ---- FxCircleDomain_Generate(this, unused, out): a random point on the emitter's circle ------------------------ */
void bro_native_fx_circle_domain(uint32_t self, uint32_t out)
{
    const uint32_t seed_times = MEM32(CIRCLE_SEED) * 0x3E39B193u;              /* imul: the low 32 bits */
    const uint32_t seed = (0x3039u - seed_times) & 0x7FFFFFFFu;
    float centre[3], axis_a[3], axis_b[3], t, m0, m1, radius;

    load_tables();
    MEM32(CIRCLE_SEED) = seed;
    t = rz_float((seed >> 8) | 0x3F800000u);                                    /* a float in [1, 2) */
    t = rz_mul(rz_sub(t, tables.circle_one), tables.circle_turn);
    radius = MEMF(self + 0x1Cu);
    m0 = rz_mul(chop_cos_lane(&tables.circle, 0, rz_add(t, tables.circle_offsets[0])), radius);
    m1 = rz_mul(chop_cos_lane(&tables.circle, 1, rz_add(t, tables.circle_offsets[1])), radius);
    for (int i = 0; i < 3; i++) {                                               /* all read before any write */
        centre[i] = MEMF(self + 0x10u + 4u * (uint32_t)i);
        axis_a[i] = MEMF(self + 0x20u + 4u * (uint32_t)i);
        axis_b[i] = MEMF(self + 0x30u + 4u * (uint32_t)i);
    }
    for (int i = 0; i < 3; i++)                                                 /* w (out + 12) is kept */
        MEMF(out + 4u * (uint32_t)i) = rz_add(rz_add(centre[i], rz_mul(axis_a[i], m0)), rz_mul(axis_b[i], m1));
    g_edx = seed_times;                                                         /* as the game's code leaves them */
    g_eax = out;
}

/* ---- cdSimpleAlpha_PulseColor: rate (xmm1), color (ecx), out (eax); stack: low0, high0, low1, high1, time ------- */
static float clamp01(float v, float one)
{
    if (0.0f > v)                       /* comiss / jbe as the game: a NaN goes through */
        return 0.0f;
    if (v > one)
        return one;
    return v;
}

void bro_native_pulse_color(float rate, uint32_t color, uint32_t out, const float args[5])
{
    float s, k, f, g, rest, rgba[4];

    load_tables();
    s = chop_cos_lane(&tables.pulse, 0, rz_mul(rz_mul(rate, args[4]), tables.pulse_turn));
    k = rz_mul(rz_add(s, tables.pulse_one), tables.pulse_half);                 /* (cos + 1) / 2 */
    f = clamp01(rz_add(rz_mul(rz_sub(args[1], args[0]), k), args[0]), tables.pulse_one);
    g = clamp01(rz_add(rz_mul(rz_sub(args[3], args[2]), k), args[2]), tables.pulse_one);
    for (int i = 0; i < 4; i++)
        rgba[i] = MEMF(color + 4u * (uint32_t)i);
    rest = rz_sub(tables.pulse_one, f);
    MEMF(out + 0) = rz_add(rz_mul(f, rgba[0]), rest);                          /* the color pulled toward white */
    MEMF(out + 4) = rz_add(rz_mul(f, rgba[1]), rest);
    MEMF(out + 8) = rz_add(rz_mul(f, rgba[2]), rest);
    MEMF(out + 12) = rz_mul(g, rgba[3]);                                        /* alpha scaled */
}

/* ---- Water_GetHeight(water, x, y): the height of the water surface at (x, y) ----------------------------------- */
static float rcp_approx(float v)
{
    return _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(v)));    /* rcpps: the CPU's own approximation, as the lifted code */
}

static float vmax(float a, float b) { return a > b ? a : b; }  /* maxps: the second operand on ties and NaN */
static float vmin(float a, float b) { return a < b ? a : b; }  /* minps */

float bro_native_water_get_height(uint32_t water, float x, float y)
{
    const struct chop_cos_table *t = &tables.water;
    const uint32_t w = WATER_TABLE + water * WATER_STRIDE;
    float p[4], a[4], b[4], dots[4], abs_dots[4], wave[4], term[4], m80[4], m90[4], r80[4], r90[4], radius[4];
    float wave_time;

    load_tables();
    wave_time = MEMF(WATER_TIME);
    for (int i = 0; i < 4; i++)                                         /* the four wave directions' numbers */
        p[i] = rz_div(rz_mul(MEMF(w + 0x70u + 4u * (uint32_t)i), tables.water_scale), tables.water_divisor);
    /* sine and cosine of p0 and p1 (lanes p0 + K, p0, p1 + K, p1), then of p2 and p3 */
    for (int j = 0; j < 2; j++) {
        a[2 * j] = chop_cos_lane(t, 2 * j, rz_add(p[j], tables.water_k));
        a[2 * j + 1] = chop_cos_lane(t, 2 * j + 1, rz_add(p[j], 0.0f));
        b[2 * j] = chop_cos_lane(t, 2 * j, rz_add(p[2 + j], tables.water_k));
        b[2 * j + 1] = chop_cos_lane(t, 2 * j + 1, rz_add(p[2 + j], 0.0f));
    }
    {
        float d1[4], d2[4];

        for (int i = 0; i < 4; i++) {
            const float r = MEMF(w + 0xA0u + 4u * (uint32_t)i);
            const float whole = rz_sub(rz_add(r, t->rounder[i]), t->rounder[i]);   /* chop: r's floor */
            const float q = (i & 1) ? y : x;                                        /* (x, y, x, y) */

            m80[i] = vmax(tables.water_one, MEMF(w + 0x80u + 4u * (uint32_t)i));
            m90[i] = vmax(tables.water_one, MEMF(w + 0x90u + 4u * (uint32_t)i));
            r80[i] = rcp_approx(m80[i]);
            r90[i] = rcp_approx(m90[i]);
            radius[i] = rz_mul(r, vmin(tables.water_one, vmax(tables.water_floor_min, whole)));
            d1[i] = rz_mul(rz_sub(q, MEMF(w + 0x50u + 4u * (uint32_t)i)), a[i]);
            d2[i] = rz_mul(rz_sub(q, MEMF(w + 0x60u + 4u * (uint32_t)i)), b[i]);
        }
        dots[0] = rz_add(d1[0], d1[1]);                                 /* (x - cx) dx + (y - cy) dy, a wave */
        dots[1] = rz_add(d1[2], d1[3]);
        dots[2] = rz_add(d2[0], d2[1]);
        dots[3] = rz_add(d2[2], d2[3]);
    }
    for (int i = 0; i < 4; i++) {
        const float ph = MEMF(w + 0xC0u + 4u * (uint32_t)i);
        const float inv90 = rz_mul(rz_sub(tables.water_two[i], rz_mul(r90[i], m90[i])), r90[i]);
        const float ph_whole = rz_sub(rz_add(ph, t->rounder[i]), t->rounder[i]);
        const float moved = rz_sub(rz_mul(ph, wave_time), ph_whole);
        float along, phase;

        abs_dots[i] = rz_float(~t->sign_mask[i] & rz_bits(dots[i]));
        along = rz_mul(abs_dots[i], inv90);
        phase = rz_mul(rz_mul(rz_add(rz_sub(MEMF(w + 0xB0u + 4u * (uint32_t)i), moved), along),
                              tables.water_phase_scale), tables.water_scale);
        wave[i] = chop_cos_lane(t, i, phase);
    }
    for (int i = 0; i < 4; i++) {
        const float inv80 = rz_mul(rz_sub(tables.water_two[i], rz_mul(r80[i], m80[i])), r80[i]);
        const float fade = vmax(tables.water_floor_min, vmin(tables.water_one, rz_mul(abs_dots[i], inv80)));

        term[i] = rz_mul(wave[i], rz_mul(rz_sub(tables.water_top[i], fade), radius[i]));
    }
    return rz_add(rz_add(rz_add(term[0], term[2]), rz_add(term[1], term[3])), MEMF(w));
}

/* ---- the stand-in entry points (bro/config/stand_in_functions.tsv): the game's registers and stack ------------- */

static int chop_on = -1;

static int chop_enabled(void)
{
    if (chop_on < 0) {
        const char *setting = getenv("BRO_CHOP_WRAPPERS");

        chop_on = !(setting && setting[0] == '0');
    }
    return chop_on;
}

static void run_chopped(void (*lifted)(void))
{
    unsigned int host;

    if (!chop_enabled()) {
        lifted();
        return;
    }
    host = _mm_getcsr();
    _mm_setcsr((host & ~(MXCSR_ROUND_TO_ZERO | MXCSR_FTZ_DAZ)) | MXCSR_ALL_MASKED | MXCSR_ROUND_TO_ZERO |
               (g_mxcsr & MXCSR_FTZ_DAZ));
    lifted();
    _mm_setcsr(host);
}

void sub_000A06E0_lifted(void);
void sub_00044EE0_lifted(void);
void sub_000A6250_lifted(void);
void sub_00049CD0_lifted(void);
void sub_0004F810_lifted(void);

/* The native math is the game's under its MXCSR without flush to zero or denormals are zero (Big Red One never sets
 * them); should the game's MXCSR ever have them, its own code runs under the switch instead. */
static int native_ok(void)
{
    static int native_on = -1;

    if (native_on < 0) {                    /* BRO_CHOP_NATIVE=0 (A/B runs only): the old MXCSR switch */
        const char *setting = getenv("BRO_CHOP_NATIVE");

        native_on = !(setting && setting[0] == '0');
    }
    return native_on && chop_enabled() && !(g_mxcsr & MXCSR_FTZ_DAZ);
}

/* BRO_CHOP_VERIFY=1 (test runs only): every call runs both, the native math first (its results kept aside, anything it
 * wrote put back) and then the game's own code under the MXCSR switch, whose results the game gets; the two are
 * compared bit for bit (two NaNs count as the same: see the test's note on NaN payloads) and a line is logged on the
 * first call, every 4096 calls and at each of the first 5 differences. This is the in-game proof: real levels, real
 * inputs, every call. */
enum { V_FAST, V_APS, V_CIRCLE, V_PULSE, V_WATER, V_COUNT };
static const char *const verify_name[V_COUNT] = {
    "FastSinCos", "apsSinCos", "FxCircleDomain_Generate", "cdSimpleAlpha_PulseColor", "Water_GetHeight",
};
static int verify_on = -1;
static unsigned long verify_calls[V_COUNT], verify_diffs[V_COUNT];

int bro_chop_verify_enabled(void)
{
    if (verify_on < 0) {
        const char *setting = getenv("BRO_CHOP_VERIFY");

        verify_on = setting && setting[0] == '1';
    }
    return verify_on;
}

static int same_bits(uint32_t a, uint32_t b)
{
    return a == b || (rz_is_nan(a) && rz_is_nan(b));
}

/* One verified call: differ is whether native and game differed; what is a short note of the values. */
void bro_chop_verify_note(int which, int differ, const char *what)
{
    const unsigned long calls = __atomic_add_fetch(&verify_calls[which], 1, __ATOMIC_RELAXED);
    const unsigned long diffs = differ ? __atomic_add_fetch(&verify_diffs[which], 1, __ATOMIC_RELAXED)
                                       : __atomic_load_n(&verify_diffs[which], __ATOMIC_RELAXED);

    if (differ && diffs <= 5)
        fprintf(stderr, "[chop-verify] %s DIFFERS (call %lu): %s\n", verify_name[which], calls, what);
    if (calls == 1 || calls % 4096 == 0)
        fprintf(stderr, "[chop-verify] %s: %lu calls, %lu differ (native vs the game's code under chop)\n",
                verify_name[which], calls, diffs);
}

/* FastSinCos's verify (bro_fast_sincos.c): its steps under the old MXCSR switch */
void bro_chop_run_with_mxcsr_chop(void (*steps)(float), float angle)
{
    const unsigned int host = _mm_getcsr();

    _mm_setcsr((host & ~(MXCSR_ROUND_TO_ZERO | MXCSR_FTZ_DAZ)) | MXCSR_ALL_MASKED | MXCSR_ROUND_TO_ZERO |
               (g_mxcsr & MXCSR_FTZ_DAZ));
    steps(angle);
    _mm_setcsr(host);
}

static void verify_aps(void)
{
    const uint32_t sine_at = MEM32(g_esp + 8), cosine_at = MEM32(g_esp + 12);
    const float angle = MEMF(g_esp + 4);
    float r[2];
    char what[128];
    int differ;

    bro_native_aps_sin_cos(angle, r);
    run_chopped(sub_000A06E0_lifted);
    differ = !same_bits(rz_bits(r[0]), MEM32(sine_at)) || !same_bits(rz_bits(r[1]), MEM32(cosine_at));
    snprintf(what, sizeof what, "angle %08X native %08X %08X game %08X %08X", rz_bits(angle), rz_bits(r[0]),
             rz_bits(r[1]), MEM32(sine_at), MEM32(cosine_at));
    bro_chop_verify_note(V_APS, differ, what);
}

static void verify_circle(void)
{
    const uint32_t self = g_ecx, out = MEM32(g_esp + 8), seed = MEM32(CIRCLE_SEED);
    const uint32_t eax = g_eax, edx = g_edx;
    uint32_t keep[4], mine[4], mine_seed;
    char what[160];
    int differ = 0;

    for (int i = 0; i < 4; i++)
        keep[i] = MEM32(out + 4u * (uint32_t)i);
    bro_native_fx_circle_domain(self, out);
    for (int i = 0; i < 4; i++) {
        mine[i] = MEM32(out + 4u * (uint32_t)i);
        MEM32(out + 4u * (uint32_t)i) = keep[i];                /* put back: the game's code runs on the same state */
    }
    mine_seed = MEM32(CIRCLE_SEED);
    MEM32(CIRCLE_SEED) = seed;
    g_eax = eax;
    g_edx = edx;
    run_chopped(sub_000A6250_lifted);
    for (int i = 0; i < 4; i++)
        differ |= !same_bits(mine[i], MEM32(out + 4u * (uint32_t)i));
    differ |= mine_seed != MEM32(CIRCLE_SEED);
    snprintf(what, sizeof what, "seed %08X native %08X %08X %08X game %08X %08X %08X", seed, mine[0], mine[1],
             mine[2], MEM32(out), MEM32(out + 4), MEM32(out + 8));
    bro_chop_verify_note(V_CIRCLE, differ, what);
}

static void verify_pulse(void)
{
    const uint32_t color = g_ecx, out = g_eax;
    uint32_t keep[4], mine[4];
    float args[5];
    char what[160];
    int differ = 0;

    for (int i = 0; i < 5; i++)
        args[i] = MEMF(g_esp + 4u + 4u * (uint32_t)i);
    for (int i = 0; i < 4; i++)
        keep[i] = MEM32(out + 4u * (uint32_t)i);
    bro_native_pulse_color(g_xmm1.f[0], color, out, args);
    for (int i = 0; i < 4; i++) {
        mine[i] = MEM32(out + 4u * (uint32_t)i);
        MEM32(out + 4u * (uint32_t)i) = keep[i];
    }
    run_chopped(sub_00049CD0_lifted);
    for (int i = 0; i < 4; i++)
        differ |= !same_bits(mine[i], MEM32(out + 4u * (uint32_t)i));
    snprintf(what, sizeof what, "native %08X %08X %08X %08X game %08X %08X %08X %08X", mine[0], mine[1], mine[2],
             mine[3], MEM32(out), MEM32(out + 4), MEM32(out + 8), MEM32(out + 12));
    bro_chop_verify_note(V_PULSE, differ, what);
}

static void verify_water(void)
{
    const float height = bro_native_water_get_height(MEM32(g_esp + 4), MEMF(g_esp + 8), MEMF(g_esp + 12));
    const double game = (run_chopped(sub_00044EE0_lifted), g_fp_stack[g_fp_top & 7]);
    char what[96];

    snprintf(what, sizeof what, "native %.9g game %.9g", (double)height, game);
    bro_chop_verify_note(V_WATER, !((double)height == game || (height != height && game != game) ||
                                     memcmp(&(double){ (double)height }, &game, 8) == 0), what);
}

/* BRO_CHOP_SELFTEST=1: on apsSinCos's first call, the native apsSinCos over 72,001 angles (two turns each way, every
 * 0.01 degree) against libm; one log line. */
static void aps_self_test(void)
{
    double worst = 0.0;
    long off = 0;

    for (int i = 0; i <= 72000; i++) {
        const float a = (float)((i - 36000) * M_PI / 18000.0);
        float r[2];
        double e;

        bro_native_aps_sin_cos(a, r);
        e = fmax(fabs(r[0] - sin(a)), fabs(r[1] - cos(a)));
        worst = fmax(worst, e);
        off += e > 1e-3;
    }
    fprintf(stderr, "[chop] apsSinCos self-test (native), 72001 angles: worst %.2e (%ld off by >1e-3)\n", worst, off);
}

void bro_chop_aps_sin_cos(void)
{
    static int tested;
    uint32_t sine_at, cosine_at;
    float r[2];

    if (!tested) {
        const char *setting = getenv("BRO_CHOP_SELFTEST");

        tested = 1;
        if (setting && setting[0] == '1')
            aps_self_test();
    }
    if (!native_ok()) {
        run_chopped(sub_000A06E0_lifted);
        return;
    }
    if (bro_chop_verify_enabled()) {
        verify_aps();
        return;
    }
    sine_at = MEM32(g_esp + 8);
    cosine_at = MEM32(g_esp + 12);
    bro_native_aps_sin_cos(MEMF(g_esp + 4), r);
    MEMF(sine_at) = r[0];
    MEMF(cosine_at) = r[1];
    g_eax = sine_at;                        /* the game's code leaves the two pointers there */
    g_ecx = cosine_at;
    g_esp += 4;                             /* ret; the caller pops the arguments */
}

void bro_chop_fx_circle_domain(void)
{
    if (!native_ok()) {
        run_chopped(sub_000A6250_lifted);
        return;
    }
    if (bro_chop_verify_enabled()) {
        verify_circle();
        return;
    }
    bro_native_fx_circle_domain(g_ecx, MEM32(g_esp + 8));
    g_esp += 12;                            /* ret 8 */
}

void bro_chop_pulse_color(void)
{
    float args[5];

    if (!native_ok()) {
        run_chopped(sub_00049CD0_lifted);
        return;
    }
    if (bro_chop_verify_enabled()) {
        verify_pulse();
        return;
    }
    for (int i = 0; i < 5; i++)
        args[i] = MEMF(g_esp + 4u + 4u * (uint32_t)i);
    bro_native_pulse_color(g_xmm1.f[0], g_ecx, g_eax, args);
    g_esp += 4;                             /* ret; the caller pops its five arguments */
}

void bro_chop_water_get_height(void)
{
    const uint32_t water = MEM32(g_esp + 4);
    const uint32_t w = WATER_TABLE + water * WATER_STRIDE;
    float height;

    if (!native_ok()) {
        run_chopped(sub_00044EE0_lifted);
        return;
    }
    if (bro_chop_verify_enabled()) {
        verify_water();
        return;
    }
    height = bro_native_water_get_height(water, MEMF(g_esp + 8), MEMF(g_esp + 12));
    g_eax = w;                              /* as the game's code leaves them */
    g_edx = MEM32(w + 0xA8u);
    g_ecx = MEM32(w + 0xACu);
    g_fp_top = (g_fp_top + 7u) & 7u;        /* fld: the height in st0 */
    g_fp_stack[g_fp_top] = (double)height;
    g_esp += 4;                             /* ret */
}

/* cdOcean_SetWaveConstants: only cdOcean_Draw (0x000505C0) calls it, and only nglRenderSceneTree (0x00074330) calls
 * that, through each scene node's Render; the native renderer walks the scenes itself and calls only the effect ops'
 * Render (ngl_quad_batch.c, 0x000A66A0-0x000AC1B0), and draws the ocean from the wave sets (ngl_mesh_ocean_corners).
 * So this is never reached in the port (NATIVE-PLAN WS2). Should it ever be, it still runs the game's own code the
 * old way and says so once, so a run would show it. */
void bro_chop_ocean_wave_constants(void)
{
    static int said;

    if (!said) {
        said = 1;
        fprintf(stderr, "[chop] cdOcean_SetWaveConstants reached (thought unreachable in the port): the game's code "
                "under the MXCSR switch\n");
    }
    run_chopped(sub_0004F810_lifted);
}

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
    bro_sys_time_record(now - base);     /* [waw-decomp/bro1] 2026-12-01 jitter (bro_sys_time.c) */
    ms = (int64_t)((double)(int64_t)(now - base) * (double)MEMF(SYS_MS_PER_TICK));    /* truncated, as _ftol */
    g_eax = (uint32_t)ms;
    g_edx = (uint32_t)((uint64_t)ms >> 32);
    g_esp += 4u;
}

/* ---- the game's rounding for all of its float maths (bro_guest_round.h, tools/bro_decomp/guest_round.py) -------- */

/* [waw-decomp/bro1-native1] 2026-12-08 1: the lifted code's float results are rounded the way the guest's control
 * word / MXCSR say (chop for Big Red One), computed in the host's default mode; 0: nearest everywhere, as before
 * (BRO_GUEST_ROUNDING=0). The exact forms need the host at round to nearest, so the two A/B switches
 * that change the host's mode on game threads (BRO_HOST_MXCSR=1, BRO_CHOP_NATIVE=0) turn it off. */
/* Default off (2026-12-08 A/B, proof/PROOF-native-x87.md): with the game's own rounding a player standing still on
 * troina creeps toward 0 at 60 fps and above (0.31 units/s at 60, 0.48 at 144, 1.04 uncapped; none at 20 and 30, the
 * Xbox's own rates). That's the game's movement code under round toward zero, a frame-rate-dependent drift, so it
 * stays off until that step is fixed at its source; BRO_GUEST_ROUNDING=1 turns it on for that work. */
int bro_guest_rounding = 0;

#if defined(__GNUC__) || defined(__clang__)
__attribute__((constructor))
#endif
static void guest_rounding_from_settings(void)
{
    const char *setting = getenv("BRO_GUEST_ROUNDING");
    const char *host = getenv("BRO_HOST_MXCSR");
    const char *native = getenv("BRO_CHOP_NATIVE");

    bro_guest_rounding = setting && setting[0] == '1';
    if (bro_guest_rounding && ((host && host[0] == '1') || (native && native[0] == '0'))) {
        bro_guest_rounding = 0;
        fprintf(stderr, "[round] the game's rounding is off: BRO_HOST_MXCSR=1 or BRO_CHOP_NATIVE=0 changes the "
                        "host's mode, which the exact forms can't run under\n");
    }
    fprintf(stderr, "[round] the game's float maths rounds as the game asks (chop): %s\n",
            bro_guest_rounding ? "on" : "off (nearest everywhere)");
}
