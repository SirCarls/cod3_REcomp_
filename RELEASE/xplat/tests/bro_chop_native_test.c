/* bro_chop_native_test.c: Big Red One's native chop math (bro/src/runtime/bro_chop_wrappers.c) against the game's own
 * recompiled code run the old way (MXCSR switched to chop around it). Zero differences or it fails.
 *
 * [waw-decomp/bro1-native1] 2026-12-01. Built by run_bro_chop_test.sh: the four lifted functions are cut out of the
 * generated C (sub_000A06E0_lifted, sub_000A6250_lifted, sub_00049CD0_lifted, sub_00044EE0_lifted) into one file,
 * compiled with the game's flags (-O1 -ffp-contract=off), and linked with this file and bro_chop_wrappers.c.
 * Memory: 64 MB at an ordinary host address, the player's own default.xbe's sections copied in (argv[1]); nothing
 * from the disc is written out or kept.
 *
 * FastSinCos 0x000110F0 has no lifted body (it was a native stand-in already): its reference is the landed
 * bro_fast_sincos.c (the project folder's, which switched MXCSR to chop itself), compiled under another name.
 *
 * For each function and each case: the same inputs into memory and registers, (1) the lifted code under MXCSR chop
 * exactly as the old wrapper ran it, state saved; (2) the stand-in entry (bro_chop_*) with the host's nearest
 * rounding, as the port now runs it. Compared: every byte the function may write (outputs, the random seed, the
 * caller's stack above esp), eax/ecx/edx/ebx/esi/edi/esp, the x87 stack, and every xmm register the game's code does
 * not write (they must be left alone). Not compared: the scratch below esp, the xmm registers the game's code
 * writes (callers treat them as clobbered), g_ebp/g_seh_ebp (frame bookkeeping the caller sets again). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <xmmintrin.h>

#include "recomp_types.h"
#include "bro_chop_native.h"

/* ---- the runtime's globals (the port's kernel layer defines them) ---- */
ptrdiff_t g_xbox_mem_offset;
int g_force_return;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top;
RECOMP_TLS uint32_t g_fs_base, g_seh_ebp, g_ebp, g_eflags, g_mxcsr;
RECOMP_TLS int g_df, g_fp_cmp;
RECOMP_TLS uint16_t g_fp_control_word, g_fp_cc;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4, g_xmm5, g_xmm6, g_xmm7;

uint64_t xbox_ReadTimeStampCounter(void) { return 0; }
void sub_0004F810_lifted(void) { abort(); }        /* cdOcean: not native yet, not tested here */

void sub_000A06E0_lifted(void);
void sub_000A6250_lifted(void);
void sub_00049CD0_lifted(void);
void sub_00044EE0_lifted(void);
void bro_chop_aps_sin_cos(void);
void bro_fast_sincos(void);                         /* the new FastSinCos (native1's bro_fast_sincos.c) */
void old_bro_fast_sincos(void);                     /* the landed one (MXCSR switch), renamed at compile time */
void bro_chop_fx_circle_domain(void);
void bro_chop_pulse_color(void);
void bro_chop_water_get_height(void);

#define MEM_SIZE   0x04000000u
#define STACK_TOP  0x03F00000u
#define SCRATCH    0x03E00000u      /* outputs and inputs the test makes */

static uint8_t *memory;

static void load_xbe(const char *path)
{
    FILE *f = fopen(path, "rb");
    long size;
    uint8_t *d;
    uint32_t base, n, headers;

    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
    d = malloc((size_t)size);
    if (fread(d, 1, (size_t)size, f) != (size_t)size) { perror("read"); exit(2); }
    fclose(f);
    memcpy(&base, d + 0x104, 4);
    memcpy(&n, d + 0x11C, 4);
    memcpy(&headers, d + 0x120, 4);
    headers -= base;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s[6];

        memcpy(s, d + headers + i * 56u, sizeof s);         /* flags, va, vsize, raw, rsize, name */
        if (s[1] + s[2] > MEM_SIZE || s[3] + s[4] > (uint32_t)size) { fprintf(stderr, "bad section\n"); exit(2); }
        memcpy(memory + s[1], d + s[3], s[4] < s[2] ? s[4] : s[2]);
    }
    free(d);
}

static uint64_t rng = 0x243F6A8885A308D3ull;
static uint32_t r32(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 11); }
static float runi(float lo, float hi) { return lo + (hi - lo) * (float)(r32() >> 8) * (1.0f / 16777216.0f); }

/* A float input: mostly the sizes the game uses, some anything at all. */
static float rfloat(float range)
{
    uint32_t u;

    switch (r32() & 7u) {
    case 0: u = r32(); return *(float *)&u;                                   /* any bits: NaN, inf, denormals */
    case 1: return ldexpf(runi(-1.0f, 1.0f), (int)(r32() % 60u) - 30);        /* wide exponents */
    case 2: return (float)(int)runi(-range, range) * 0.5f;                    /* halves and wholes (fold edges) */
    default: return runi(-range, range);
    }
}

struct snapshot {
    uint32_t eax, ecx, edx, ebx, esi, edi, esp;
    int fp_top;
    double fp[8];
    RecompXmm xmm[8];
};

static void save(struct snapshot *s)
{
    s->eax = g_eax; s->ecx = g_ecx; s->edx = g_edx; s->ebx = g_ebx; s->esi = g_esi; s->edi = g_edi; s->esp = g_esp;
    s->fp_top = g_fp_top;
    memcpy(s->fp, g_fp_stack, sizeof s->fp);
    s->xmm[0] = g_xmm0; s->xmm[1] = g_xmm1; s->xmm[2] = g_xmm2; s->xmm[3] = g_xmm3;
    s->xmm[4] = g_xmm4; s->xmm[5] = g_xmm5; s->xmm[6] = g_xmm6; s->xmm[7] = g_xmm7;
}

static void restore(const struct snapshot *s)
{
    g_eax = s->eax; g_ecx = s->ecx; g_edx = s->edx; g_ebx = s->ebx; g_esi = s->esi; g_edi = s->edi; g_esp = s->esp;
    g_fp_top = s->fp_top;
    memcpy(g_fp_stack, s->fp, sizeof s->fp);
    g_xmm0 = s->xmm[0]; g_xmm1 = s->xmm[1]; g_xmm2 = s->xmm[2]; g_xmm3 = s->xmm[3];
    g_xmm4 = s->xmm[4]; g_xmm5 = s->xmm[5]; g_xmm6 = s->xmm[6]; g_xmm7 = s->xmm[7];
}

static void random_registers(void)
{
    struct snapshot s;

    s.eax = r32(); s.ecx = r32(); s.edx = r32(); s.ebx = r32(); s.esi = r32(); s.edi = r32(); s.esp = STACK_TOP;
    s.fp_top = (int)(r32() & 7u);
    for (int i = 0; i < 8; i++) {
        s.fp[i] = (double)rfloat(100.0f);
        for (int j = 0; j < 4; j++)
            s.xmm[i].u[j] = r32();
    }
    restore(&s);
}

static void run_lifted_chopped(void (*fn)(void))
{
    const unsigned int host = _mm_getcsr();

    _mm_setcsr(0x1F80u | 0x6000u);          /* the old wrapper's MXCSR: chop, all masked, no FTZ/DAZ */
    fn();
    _mm_setcsr(host);
}

static unsigned long long cases, diffs, nan_payload_only;

/* The x87 stacks the same, except that two NaNs count as the same: which NaN's payload a NaN result carries depends on
 * the order the C compiler puts a commutative operation's operands in (gcc and clang differ), so the lifted code
 * itself has no single answer there; only "NaN" is the game's behavior. Counted apart (nan_payload_only). */
static int fp_same(const struct snapshot *a, const struct snapshot *b, int *nan_only)
{
    *nan_only = 0;
    for (int i = 0; i < 8; i++)
        if (memcmp(&a->fp[i], &b->fp[i], 8) != 0) {
            if (a->fp[i] != a->fp[i] && b->fp[i] != b->fp[i])
                *nan_only = 1;
            else
                return 0;
        }
    return 1;
}

/* written_xmm: bit i set when the game's code writes xmm i (not compared) */
static void compare(const char *name, unsigned long long n, const struct snapshot *a, const struct snapshot *b,
                    unsigned written_xmm, const uint8_t *mem_a, const uint8_t *mem_b, size_t mem_len)
{
    int nan_only = 0;
    int bad = a->eax != b->eax || a->ecx != b->ecx || a->edx != b->edx || a->ebx != b->ebx || a->esi != b->esi ||
              a->edi != b->edi || a->esp != b->esp || a->fp_top != b->fp_top ||
              !fp_same(a, b, &nan_only) || memcmp(mem_a, mem_b, mem_len) != 0;

    for (int i = 0; i < 8; i++)
        if (!(written_xmm & (1u << i)) && memcmp(&a->xmm[i], &b->xmm[i], sizeof a->xmm[i]) != 0)
            bad = 1;
    cases++;
    if (!bad && nan_only)
        nan_payload_only++;
    if (bad && ++diffs <= 20) {
        fprintf(stderr, "DIFF %s case %llu: eax %08X/%08X ecx %08X/%08X edx %08X/%08X esp %08X/%08X fp_top %d/%d\n",
                name, n, a->eax, b->eax, a->ecx, b->ecx, a->edx, b->edx, a->esp, b->esp, a->fp_top, b->fp_top);
        {
            uint64_t fa, fb;

            memcpy(&fa, &a->fp[a->fp_top & 7], 8);
            memcpy(&fb, &b->fp[b->fp_top & 7], 8);
            fprintf(stderr, "   st0 %016llX (%g) / %016llX (%g)\n", (unsigned long long)fa, a->fp[a->fp_top & 7],
                    (unsigned long long)fb, b->fp[b->fp_top & 7]);
        }
        for (size_t i = 0; i < mem_len; i += 4)
            if (memcmp(mem_a + i, mem_b + i, 4))
                fprintf(stderr, "   bytes +%zu: %08X / %08X\n", i, *(const uint32_t *)(mem_a + i),
                        *(const uint32_t *)(mem_b + i));
    }
}

/* The bytes a test watches: a copy of [from, from + len) of guest memory. */
#define WATCH 0x200u
struct watch { uint32_t at[4]; uint32_t len[4]; int count; };
static void grab(const struct watch *w, uint8_t *out)
{
    size_t o = 0;

    for (int i = 0; i < w->count; i++) {
        memcpy(out + o, memory + w->at[i], w->len[i]);
        o += w->len[i];
    }
}
static size_t watch_len(const struct watch *w)
{
    size_t o = 0;

    for (int i = 0; i < w->count; i++)
        o += w->len[i];
    return o;
}

/* One case: set up (fills memory and registers), run both, compare. */
typedef void (*setup_fn)(void);
static void one_case(const char *name, unsigned long long n, setup_fn setup, void (*lifted)(void),
                     void (*native)(void), const struct watch *w, unsigned written_xmm, uint32_t ret_args_bytes)
{
    static uint8_t before[0x20000], after_a[0x4000], after_b[0x4000];
    const uint32_t region = STACK_TOP - 0x1000u;            /* the stack frame the function may scribble below */
    struct snapshot start, a, b;

    (void)ret_args_bytes;
    setup();
    save(&start);
    memcpy(before, memory + region, 0x2000);
    grab(w, before + 0x4000);                               /* watched bytes before */
    {
        uint8_t saved_watch[0x4000];
        const size_t len = watch_len(w);

        memcpy(saved_watch, before + 0x4000, len);
        run_lifted_chopped(lifted);
        save(&a);
        grab(w, after_a);
        /* put everything back */
        memcpy(memory + region, before, 0x2000);
        {
            size_t o = 0;

            for (int i = 0; i < w->count; i++) {
                memcpy(memory + w->at[i], saved_watch + o, w->len[i]);
                o += w->len[i];
            }
        }
        restore(&start);
        native();
        save(&b);
        grab(w, after_b);
        /* the caller's part of the stack (return address and arguments) must be the same too */
        compare(name, n, &a, &b, written_xmm, after_a, after_b, len);
        {
            uint8_t s_b[0x1000];

            memcpy(s_b, memory + STACK_TOP, 0x100);
            (void)s_b;
        }
    }
}

/* ---- FastSinCos: angle on the stack, sine to [eax], cosine to [ecx] ---- */
#define FAST_OUT (SCRATCH + 0x600u)
static void setup_fast(void)
{
    float angle;

    random_registers();
    switch (r32() & 3u) {
    case 0: angle = rfloat(1000.0f); break;
    case 1: angle = (float)((int)(r32() % 64u) - 32) * (float)(M_PI / 4.0) + ldexpf(runi(-1, 1), -(int)(r32() % 24u)); break;
    default: angle = runi(-7.0f, 7.0f); break;
    }
    g_eax = FAST_OUT;
    g_ecx = FAST_OUT + 4u;
    g_esp = STACK_TOP - 16u;
    MEM32(g_esp) = 0x00011111u;
    MEMF(g_esp + 4) = angle;
    MEM32(FAST_OUT) = r32();
    MEM32(FAST_OUT + 4) = r32();
}

/* ---- apsSinCos ---- */
#define APS_OUT (SCRATCH + 0x100u)
static void setup_aps(void)
{
    float angle;

    random_registers();
    switch (r32() & 3u) {
    case 0: angle = rfloat(1000.0f); break;
    case 1: angle = (float)((int)(r32() % 64u) - 32) * (float)(M_PI / 4.0) + ldexpf(runi(-1, 1), -(int)(r32() % 24u)); break;
    default: angle = runi(-7.0f, 7.0f); break;
    }
    g_esp = STACK_TOP - 16u;
    MEM32(g_esp) = 0x00011111u;                             /* a return address */
    MEMF(g_esp + 4) = angle;
    MEM32(g_esp + 8) = APS_OUT;
    MEM32(g_esp + 12) = APS_OUT + 4u;
    MEM32(APS_OUT) = r32();
    MEM32(APS_OUT + 4) = r32();
}

/* ---- FxCircleDomain_Generate ---- */
#define CIRCLE_SELF (SCRATCH + 0x200u)
#define CIRCLE_OUT  (SCRATCH + 0x300u)
static void setup_circle(void)
{
    random_registers();
    MEM32(0x00909F6Cu) = r32() & 0x7FFFFFFFu;
    for (int i = 0; i < 16; i++)
        MEMF(CIRCLE_SELF + 4u * (uint32_t)i) = rfloat(500.0f);
    MEMF(CIRCLE_SELF + 0x1C) = (r32() & 1u) ? runi(0.0f, 64.0f) : rfloat(10.0f);
    for (int i = 0; i < 4; i++)
        MEM32(CIRCLE_OUT + 4u * (uint32_t)i) = r32();
    g_ecx = CIRCLE_SELF;
    g_esp = STACK_TOP - 16u;
    MEM32(g_esp) = 0x00011111u;
    MEM32(g_esp + 4) = r32();
    MEM32(g_esp + 8) = CIRCLE_OUT;
}

/* ---- cdSimpleAlpha_PulseColor ---- */
#define PULSE_COLOR (SCRATCH + 0x400u)
#define PULSE_OUT   (SCRATCH + 0x500u)
static void setup_pulse(void)
{
    random_registers();
    for (int i = 0; i < 4; i++) {
        MEMF(PULSE_COLOR + 4u * (uint32_t)i) = (r32() & 3u) ? runi(0.0f, 1.0f) : rfloat(2.0f);
        MEM32(PULSE_OUT + 4u * (uint32_t)i) = r32();
    }
    g_xmm1.f[0] = (r32() & 3u) ? runi(0.0f, 10.0f) : rfloat(100.0f);
    g_ecx = PULSE_COLOR;
    g_eax = PULSE_OUT;
    g_esp = STACK_TOP - 32u;
    MEM32(g_esp) = 0x00011111u;
    for (int i = 0; i < 4; i++)
        MEMF(g_esp + 4u + 4u * (uint32_t)i) = (r32() & 3u) ? runi(-0.5f, 1.5f) : rfloat(4.0f);
    MEMF(g_esp + 20) = (r32() & 3u) ? runi(0.0f, 600.0f) : rfloat(1e5f);
}

/* ---- Water_GetHeight ---- */
static uint32_t water_index;
static void setup_water(void)
{
    const uint32_t w = 0x00901B30u + water_index * 0xD0u;

    random_registers();
    for (int i = 0; i < 0xD0 / 4; i++)
        MEMF(w + 4u * (uint32_t)i) = rfloat(256.0f);
    for (int i = 0; i < 4; i++) {                           /* realistic-looking waves part of the time */
        if (r32() & 1u) {
            MEMF(w + 0x70u + 4u * (uint32_t)i) = runi(-512.0f, 512.0f);        /* directions */
            MEMF(w + 0x80u + 4u * (uint32_t)i) = runi(0.0f, 2048.0f);
            MEMF(w + 0x90u + 4u * (uint32_t)i) = runi(0.0f, 2048.0f);
            MEMF(w + 0xA0u + 4u * (uint32_t)i) = runi(-4.0f, 4.0f);
            MEMF(w + 0xB0u + 4u * (uint32_t)i) = runi(-2.0f, 2.0f);
            MEMF(w + 0xC0u + 4u * (uint32_t)i) = runi(0.0f, 3.0f);
        }
    }
    MEMF(0x00901E90u) = (r32() & 3u) ? runi(0.0f, 3600.0f) : rfloat(1e6f);
    g_esp = STACK_TOP - 16u;
    MEM32(g_esp) = 0x00011111u;
    MEM32(g_esp + 4) = water_index;
    MEMF(g_esp + 8) = (r32() & 3u) ? runi(-8192.0f, 8192.0f) : rfloat(1e5f);
    MEMF(g_esp + 12) = (r32() & 3u) ? runi(-8192.0f, 8192.0f) : rfloat(1e5f);
}

int main(int argc, char **argv)
{
    const long millions = argc > 2 ? atol(argv[2]) : 1;
    const long per = 1000000;
    struct watch w_fast = { { FAST_OUT, STACK_TOP - 16u }, { 8, 16 }, 2 };
    struct watch w_aps = { { APS_OUT, STACK_TOP - 16u }, { 8, 16 }, 2 };
    struct watch w_circle = { { CIRCLE_OUT, 0x00909F6Cu, CIRCLE_SELF, STACK_TOP - 16u }, { 16, 4, 64, 16 }, 4 };
    struct watch w_pulse = { { PULSE_OUT, PULSE_COLOR, STACK_TOP - 32u }, { 16, 16, 32 }, 3 };
    struct watch w_water = { { 0x00901B30u, STACK_TOP - 16u }, { 0x380, 16 }, 2 };

    if (argc < 2) {
        fprintf(stderr, "usage: %s default.xbe [millions per function]\n", argv[0]);
        return 2;
    }
    memory = mmap(NULL, MEM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) { perror("mmap"); return 2; }
    g_xbox_mem_offset = (ptrdiff_t)memory;
    load_xbe(argv[1]);
    g_mxcsr = 0x1F80u | 0x6000u;            /* the game's MXCSR after Phys_Init */
    unsetenv("BRO_CHOP_WRAPPERS");

    for (long m = 0; m < millions; m++) {
        unsigned long long before = diffs;

        for (long i = 0; i < per; i++)
            one_case("FastSinCos", (unsigned long long)(m * per + i), setup_fast, old_bro_fast_sincos,
                     bro_fast_sincos, &w_fast, 0x7Eu, 4);
        for (long i = 0; i < per; i++)
            one_case("apsSinCos", (unsigned long long)(m * per + i), setup_aps, sub_000A06E0_lifted,
                     bro_chop_aps_sin_cos, &w_aps, 0x7Fu, 12);
        for (long i = 0; i < per; i++)
            one_case("FxCircleDomain", (unsigned long long)(m * per + i), setup_circle, sub_000A6250_lifted,
                     bro_chop_fx_circle_domain, &w_circle, 0x7Fu, 8);
        for (long i = 0; i < per; i++)
            one_case("PulseColor", (unsigned long long)(m * per + i), setup_pulse, sub_00049CD0_lifted,
                     bro_chop_pulse_color, &w_pulse, 0x7Fu, 20);
        for (long i = 0; i < per; i++) {
            water_index = r32() & 3u;
            one_case("Water_GetHeight", (unsigned long long)(m * per + i), setup_water, sub_00044EE0_lifted,
                     bro_chop_water_get_height, &w_water, 0xFFu, 12);
        }
        fprintf(stderr, "%ld/%ld million rounds: %llu cases, %llu differences (%llu this round)\n", m + 1, millions,
                cases, diffs, diffs - before);
    }
    printf("bro_chop_native_test: %llu cases, %llu differences (%llu more where both results are NaN with other "
           "payload bits)\n", cases, diffs, nan_payload_only);
    return diffs ? 1 : 0;
}
