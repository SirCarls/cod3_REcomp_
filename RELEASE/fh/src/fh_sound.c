/* [fh-native] 2026-12-01: Finest Hour's game sound, mixed natively behind the game's own DirectSound calls.
 *
 * Every DirectSound function of the game is a stand-in (fh/config/stand_in_functions.tsv); the 45 the game calls
 * (all from RenderWare Audio's driver, .text 0x00161D00-0x001638C0, and its listener code 0x00164xxx) now answer
 * here, and a mixer on the PC plays what they describe. No Xbox audio chip is emulated: the calls are read for what
 * they mean (read from the game's own DSOUND code, the XBE's section of the XDK library) and the sound is made with
 * fh_sound_mix.c's plain math. Replaces fh_sound_timing.c (r17/r18), whose timing it keeps: a sound plays for its
 * play region's length at its rate, and GetStatus / GetCurrentPosition say so, now from the mixer's own position.
 *
 * What the game does (read from its code):
 * - one buffer per sound bank (CreateSoundBuffer with no length, SetBufferData on the bank's bytes); before a sound,
 *   SetFormat (PCM or Xbox ADPCM), SetPlayRegion(offset in the bank, length), SetLoopRegion(0, length) and
 *   SetCurrentPosition (0, or a kept position), both relative to the play region; then Play (looping or not).
 * - 2D sounds pan by their mix bins' volumes (0x0016368D-0x0016371E: left 1 - pan, right 1 + pan, as LinearToVolume).
 * - 3D sounds (DSBCAPS_CTRL3D) take SetAllParameters (a DS3DBUFFER), a rolloff curve, SetI3DL2Source; the listener
 *   takes its position, velocity, orientation and factors each frame (0x001648C0, x negated: RenderWare is
 *   right-handed), all immediate (apply 0), and the room by SetI3DL2Listener.
 * - submixes: a MIXIN / FXIN buffer (0x0016336B) and SetOutputBuffer into one (0x0016274B).
 * The voice's level, as the XDK's: volume - headroom (600 mB unless the buffer's flags have 0x382010: CDirectSound-
 * VoiceSettings_Initialize 0x00235BE5) + each mix bin's volume, + the 3D distance and cone (fh_sound_mix.c).
 * Mix bins: 0-5 the speakers, 6-9 the 3D sound's four speakers (panned by where the sound is), 10 the I3DL2 room
 * (fh_sound_mix.c's reverb), 11-30 effect sends (into an FXIN buffer listening on that bin; else not heard: the
 * console's DSP image is not run). The mix is 48 kHz, made into stereo (center and rears at 0.707), no limiter (the
 * console had none), at the SOUND page's volume.
 * [f2-function] 2026-12-08 fh-surround: corrected: the output is stereo, 5.1 or 7.1 (sound.speakers), with a soft
 * limiter above 0.8 on every channel (soft_limit). In stereo a 3D sound is panned at constant power, one gain a side.
 * [fh-native] 2026-12-08 center and subwoofer fill (sound.upmix, on; 5.1 and 7.1 only, results/fh-native/up/up.md):
 * the game sends nothing to the center or LFE bins (every voice keeps the XDK default bins), so each voice's front
 * pair is spread over L, C and R at the same power (fill_center), and the LFE gets the mix's bass (lfe_fill).
 *
 * Settings: sound.game (FH_GAME_SOUND, on): off makes no device and keeps only the timing. sound.trace
 * (FH_SOUND_TRACE): a level line every 5 s. FH_SOUND_WAV=<file>: the mix also written to a WAV file (for tests).
 * The play time never depends on the frame rate: the mixer runs on the sound device's clock (or, with no device, the
 * PC's clock), not the game's frames. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"           /* MEM32, MEM16, XBOX_PTR */
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);   /* the kernel's guest heap (xbox_memory_layout.c) */
#include "fh_host.h"                /* fh_fopen */
#include "fh_settings.h"
#include "fh_sound_mix.h"
#include "fh_sound.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#endif
#if FH_HAVE_SDL3
#include <SDL3/SDL.h>
#endif

#define MAX_BUFFERS         1024
#define BUFFER_BLOCK_BYTES  0x100u      /* the guest object the game holds: our magic and slot, nothing else read */
#define BLOCK_MAGIC         0x534E4846u /* "FHNS" */
#define MAX_PAIRS           16
#define MAX_ROUTES          24
#define MAX_CURVE           64
#define OUT_MAX_CH          8           /* [f2-function] 2026-12-08 fh-surround: 2, 6 or 8 (out_ch) */
#define WAV_CH              2           /* FH_SOUND_WAV keeps the front pair (the stereo mix in stereo) */
/* DSBUFFERDESC (Xbox): dwSize, dwFlags, dwBufferBytes, lpwfxFormat, lpMixBins, dwInputMixBin */
#define DESC_FLAGS          0x04u
#define DESC_BYTES          0x08u
#define DESC_FORMAT         0x0Cu
#define DESC_MIXBINS        0x10u
#define DESC_INPUT_BIN      0x14u
#define DSBCAPS_CTRL3D      0x00000010u
#define DSBCAPS_MIXIN       0x00002000u
#define DSBCAPS_MUTE3DATMAX 0x00020000u
#define DSBCAPS_FXIN        0x00080000u
#define NO_HEADROOM_FLAGS   0x00382010u /* 0x00235BE5: these flags make the default headroom 0, else 600 */
#define DEFAULT_HEADROOM    600
#define DSBPLAY_LOOPING     0x00000001u
#define DSBSTOPEX_RELEASEWAVEFORM 0x00000002u
#define DSBSTATUS_PLAYING   0x00000001u
#define DSBSTATUS_LOOPING   0x00000004u
#define BIN_XTLK_FL         6
#define BIN_I3DL2           10
#define BIN_FX_FIRST        11
#define BIN_COUNT           31
#ifndef E_OUTOFMEMORY
#define E_OUTOFMEMORY       0x8007000Eu
#endif
/* targets of a route: the speakers 0-5 (FL FR C LFE BL BR), the room, a submix's channel */
#define T_REVERB            6
#define T_SUBMIX            100         /* + buffer slot * FSM_MAX_CH + channel */

struct pair { uint32_t bin; int32_t volume; };
struct route { int ch, target, filtered; float gain; };

struct sbuf {
    uint32_t handle, freed_block;
    uint32_t flags;
    uint32_t data, bytes;                       /* the guest's bytes (SetBufferData, or the creation's own) */
    fsm_format fmt;
    int fmt_ok;
    uint32_t region_start, region_len;          /* bytes; 0 long: to the end */
    uint32_t loop_start, loop_len;              /* bytes in the play region */
    fsm_source src;
    int playing;
    int32_t volume, headroom;
    uint32_t frequency;
    struct pair pairs[MAX_PAIRS];
    int pair_count;
    int output;                                 /* SetOutputBuffer's submix slot, or -1 */
    uint32_t input_bin;                         /* an FXIN buffer's bin */
    int submix;                                 /* MIXIN / FXIN: takes others' sound */
    float *accum;                               /* a submix's input this step, [FSM_MAX_CH][FSM_BLOCK] */
    /* 3D */
    int is3d;
    fsm_3d p3d, p3d_next;
    float curve[MAX_CURVE];
    int curve_n;
    int32_t i3dl2[9], i3dl2_next[9];            /* lDirect, lDirectHF, lRoom, lRoomHF, flRoomRolloff (float),
                                                   obstruction {lHF, flLFRatio}, occlusion {lHF, flLFRatio} */
    int deferred;
    /* the mixer's own */
    struct route routes[MAX_ROUTES], last[MAX_ROUTES];
    int route_count, last_count;
    float lp[FSM_MAX_CH];
};

static struct sbuf bufs[MAX_BUFFERS];
static int buf_count;
static fsm_listener listener, listener_next;
static fsm_i3dl2 room, room_next;
static int listener_deferred, room_deferred;
static fsm_reverb *reverb;
static float master = 1.0f;
/* [f2-function] 2026-12-08 fh-surround: the output's channels (2, 6 = 5.1, 8 = 7.1: SDL3's order FL FR FC LFE BL BR
 * SL SR) and the SOUND page's Speakers (0 Automatic: the device's own count). All three under the mixer's lock. */
static int out_ch = 2, speakers_want, speakers_changed;
/* [fh-native] 2026-12-08 the center and subwoofer fill (sound.upmix), under the mixer's lock; the LFE filter's state
 * (reset at each device open) and its level at the end of the last step (ramped, as the voices' gains) */
static int upmix = 1;
static double lfe_z[2][2];
static float lfe_level;
static unsigned seen_generation = ~0u;
static int opened, game_sound = 1, trace;
static FILE *wav;
static uint64_t wav_frames;
static uint32_t plays;
/* the levels for the trace */
static float trace_peak;
static double trace_sum;
static uint64_t trace_frames, trace_total;
static int trace_voices;

/* ---- the lock and the clock ------------------------------------------------------------------------------- */
#ifdef _WIN32
static CRITICAL_SECTION lock_cs;
static INIT_ONCE lock_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK lock_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o, (void)p, (void)c;
    InitializeCriticalSection(&lock_cs);
    return TRUE;
}
static void lock(void) { InitOnceExecuteOnce(&lock_once, lock_init, NULL, NULL); EnterCriticalSection(&lock_cs); }
static void unlock(void) { LeaveCriticalSection(&lock_cs); }
static uint64_t now_ns(void)
{
    static LARGE_INTEGER frequency;
    LARGE_INTEGER t;

    if (!frequency.QuadPart)
        QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&t);
    return (uint64_t)((double)t.QuadPart * 1e9 / (double)frequency.QuadPart);
}
#else
static pthread_mutex_t lock_mx = PTHREAD_MUTEX_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&lock_mx); }
static void unlock(void) { pthread_mutex_unlock(&lock_mx); }
static uint64_t now_ns(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
#endif

static float f32(uint32_t bits)
{
    float f;

    memcpy(&f, &bits, sizeof f);
    return f;
}

/* ---- buffers ------------------------------------------------------------------------------------------------ */

static struct sbuf *find(uint32_t handle)
{
    uint32_t slot;

    if (!handle || MEM32(handle) != BLOCK_MAGIC)
        return NULL;
    slot = MEM32(handle + 4);
    if (slot >= (uint32_t)buf_count || bufs[slot].handle != handle)
        return NULL;
    return &bufs[slot];
}

static int slot_of(const struct sbuf *b) { return (int)(b - bufs); }

/* the XDK's default mix bins (0x00234B23): by channels, or the 3D set */
static void default_bins(struct sbuf *b)
{
    static const uint32_t three_d[5] = {6, 8, 7, 9, BIN_I3DL2};
    const int ch = b->fmt_ok ? b->fmt.channels : 1;

    if (b->is3d) {
        for (int i = 0; i < 5; i++)
            b->pairs[i].bin = three_d[i], b->pairs[i].volume = 0;
        b->pair_count = 5;
    } else if (ch == 1) {
        b->pairs[0].bin = 0, b->pairs[1].bin = 1;
        b->pairs[0].volume = b->pairs[1].volume = 0;
        b->pair_count = 2;
    } else {
        static const uint32_t four[4] = {0, 1, 4, 5};

        b->pair_count = ch > FSM_MAX_CH ? FSM_MAX_CH : ch;
        for (int i = 0; i < b->pair_count; i++)
            b->pairs[i].bin = ch == 4 ? four[i] : (uint32_t)i, b->pairs[i].volume = 0;
    }
}

static void read_format(uint32_t at, fsm_format *f)
{
    f->tag = MEM16(at);
    f->channels = MEM16(at + 2);
    f->rate = MEM32(at + 4);
    f->block_align = MEM16(at + 12);
    f->bits = MEM16(at + 14);
}

/* the mixer's view of the buffer's bytes, after a change of data, format or regions */
static void refresh_source(struct sbuf *b)
{
    fsm_source *s = &b->src;
    uint32_t start = b->region_start, len = b->region_len;

    s->fmt = b->fmt;
    fsm_source_reset_cache(s);
    if (!b->data || !b->fmt_ok || start >= b->bytes) {
        s->data = NULL;
        s->frames = 0;
        return;
    }
    if (!len || (uint64_t)start + len > b->bytes)
        len = b->bytes - start;
    s->data = (const uint8_t *)(uintptr_t)XBOX_PTR(b->data + start);
    s->frames = fsm_frames_of(&b->fmt, len);
    s->loop_start = fsm_frames_of(&b->fmt, b->loop_start);
    s->loop_frames = fsm_frames_of(&b->fmt, b->loop_len);
    if (s->loop_start >= s->frames)
        s->loop_start = 0, s->loop_frames = 0;
}

/* ---- the mix ------------------------------------------------------------------------------------------------ */

static void add_route(struct sbuf *b, int ch, int target, float gain, int filtered)
{
    if (b->route_count < MAX_ROUTES && gain > 0.0f) {
        struct route *r = &b->routes[b->route_count++];

        r->ch = ch, r->target = target, r->gain = gain, r->filtered = filtered;
    }
}

/* the submix listening on effect bin `bin`, or -1 */
static int fxin_for(uint32_t bin)
{
    for (int i = 0; i < buf_count; i++)
        if (bufs[i].handle && bufs[i].submix && (bufs[i].flags & DSBCAPS_FXIN) && bufs[i].input_bin == bin)
            return i;
    return -1;
}

/* where each of the voice's channels goes this step, and how loud; the step's pitch and HF */
static void plan_voice(struct sbuf *b, int channels, double *step, float *hf_gain)
{
    float base = (float)(b->volume - b->headroom), direct = 0.0f, direct_hf = 0.0f, room_mb = 0.0f;
    float speaker[4] = {1.0f, 1.0f, 1.0f, 1.0f}, pitch = 1.0f;
    const uint32_t rate = b->submix ? FSM_RATE : b->frequency ? b->frequency : b->fmt.rate;

    b->route_count = 0;
    *hf_gain = 1.0f;
    if (b->is3d) {
        fsm_3d_out o;
        const int32_t *s = b->i3dl2;
        const float room_rolloff = f32((uint32_t)s[4]), obs_lf = f32((uint32_t)s[6]), occ_lf = f32((uint32_t)s[8]);

        fsm_3d_compute(&listener, &b->p3d, b->curve_n ? b->curve : NULL, b->curve_n,
                       (b->flags & DSBCAPS_MUTE3DATMAX) != 0, &o);
        base += o.att_mb;
        pitch = o.pitch;
        memcpy(speaker, o.speaker, sizeof speaker);
        if (out_ch == 2) {
            /* [f2-function] 2026-12-08 fh-surround: in stereo, one constant-power gain a side on the front bus, so
             * the fold (rear at 0.707) never adds a side's front and rear in amplitude: power 1 at every direction */
            speaker[0] = sqrtf(speaker[0] * speaker[0] + speaker[2] * speaker[2]);
            speaker[1] = sqrtf(speaker[1] * speaker[1] + speaker[3] * speaker[3]);
            speaker[2] = speaker[3] = 0.0f;
        }
        /* I3DL2 source: the direct path (lDirect, with the obstruction's and occlusion's low part) and its HF; the
         * room send (lRoom, the occlusion, the room's own rolloff by distance) */
        direct = (float)s[0] + (float)s[5] * obs_lf + (float)s[7] * occ_lf;
        direct_hf = (float)s[1] + (float)s[5] * (1.0f - obs_lf) + (float)s[7] * (1.0f - occ_lf);
        room_mb = (float)s[2] + (float)s[7] * occ_lf - o.att_mb;   /* the room doesn't hear the direct rolloff */
        room_mb += fsm_meters_mb((room_rolloff + room.room_rolloff) *
                                 (b->p3d.min_distance > 0.0f && o.distance > b->p3d.min_distance ?
                                  o.distance / b->p3d.min_distance - 1.0f : 0.0f));
        if (direct_hf < 0.0f)
            *hf_gain = fsm_mb_gain(direct_hf);
    }
    *step = (double)rate * pitch / FSM_RATE;
    if (b->output >= 0 && bufs[b->output].handle && bufs[b->output].submix) {    /* SetOutputBuffer */
        const struct sbuf *o = &bufs[b->output];
        const int dch = o->fmt_ok ? o->fmt.channels : 1;
        const float g = fsm_mb_gain(base + direct);

        for (int c = 0; c < channels; c++)
            add_route(b, c, T_SUBMIX + b->output * FSM_MAX_CH + c % dch, g, 1);
        return;
    }
    for (int i = 0; i < b->pair_count; i++) {
        const uint32_t bin = b->pairs[i].bin;
        const int ch = i % channels;
        const float mb = base + (float)b->pairs[i].volume;

        if (bin < 6)
            add_route(b, ch, (int)bin, fsm_mb_gain(mb + direct), 1);
        else if (bin < BIN_I3DL2) {
            static const int speaker_of[4] = {0, 1, 4, 5};      /* XTLK FL, FR, BL, BR */
            const int k = (int)bin - BIN_XTLK_FL;

            add_route(b, ch, speaker_of[k], fsm_mb_gain(mb + direct) * (b->is3d ? speaker[k] : 1.0f), 1);
        } else if (bin == BIN_I3DL2)
            add_route(b, ch, T_REVERB, fsm_mb_gain(mb + room_mb), 0);
        else if (bin < BIN_COUNT) {
            const int fx = fxin_for(bin);

            if (fx >= 0 && fx != slot_of(b)) {
                const int dch = bufs[fx].fmt_ok ? bufs[fx].fmt.channels : 1;

                for (int c = 0; c < dch; c++)
                    add_route(b, ch, T_SUBMIX + fx * FSM_MAX_CH + c, fsm_mb_gain(mb), 0);
            }
        }
    }
}

static float bus[7][FSM_BLOCK];

static float *target_of(int target)
{
    if (target < T_SUBMIX)
        return bus[target];
    {
        const int slot = (target - T_SUBMIX) / FSM_MAX_CH, c = (target - T_SUBMIX) % FSM_MAX_CH;

        return bufs[slot].accum ? bufs[slot].accum + c * FSM_BLOCK : NULL;
    }
}

/* [fh-native] 2026-12-08 the center fill (up.md): each source channel's front pair (gL on bus 0, gR on bus 1) spread
 * over L, C and R at the same power: C = sqrt2 gL gR / sqrt P, L and R times k = sqrt(1 - 2 gL^2 gR^2 / P^2), with
 * P = gL^2 + gR^2. A sound on one side only is unchanged; a centered one gets C at its stereo level and L, R at
 * -3 dB; no speaker ever gets more than the louder stereo side. Per voice, so two different sounds left and right
 * never make a center. Only for 5.1 and 7.1, after the 3D point's channels are one. */
static void fill_center(struct sbuf *b)
{
    float gl[FSM_MAX_CH][2], gr[FSM_MAX_CH][2];
    int seen[FSM_MAX_CH][2], n = 0;
    struct route keep[MAX_ROUTES];

    memset(gl, 0, sizeof gl), memset(gr, 0, sizeof gr), memset(seen, 0, sizeof seen);
    for (int r = 0; r < b->route_count; r++) {
        const struct route *rt = &b->routes[r];

        if ((rt->target == 0 || rt->target == 1) && rt->ch >= 0 && rt->ch < FSM_MAX_CH) {
            const int f = rt->filtered ? 1 : 0;

            if (rt->target == 0)
                gl[rt->ch][f] += rt->gain;
            else
                gr[rt->ch][f] += rt->gain;
            seen[rt->ch][f] = 1;
        } else
            keep[n++] = *rt;
    }
    for (int c = 0; c < FSM_MAX_CH; c++)
        for (int f = 0; f < 2; f++) {
            const float l = gl[c][f], r = gr[c][f], p = l * l + r * r;
            float k = 1.0f, g = 0.0f;

            if (!seen[c][f])
                continue;
            if (l > 0.0f && r > 0.0f && p > 1e-12f && n + 3 <= MAX_ROUTES) {
                const float q = 2.0f * l * l * r * r / (p * p);

                g = 1.41421356f * l * r / sqrtf(p);
                k = sqrtf(q < 1.0f ? 1.0f - q : 0.0f);
            }
            if (k * l > 0.0f && n < MAX_ROUTES)
                keep[n].ch = c, keep[n].target = 0, keep[n].filtered = f, keep[n++].gain = k * l;
            if (k * r > 0.0f && n < MAX_ROUTES)
                keep[n].ch = c, keep[n].target = 1, keep[n].filtered = f, keep[n++].gain = k * r;
            if (g > 0.0f && n < MAX_ROUTES)
                keep[n].ch = c, keep[n].target = 2, keep[n].filtered = f, keep[n++].gain = g;
        }
    memcpy(b->routes, keep, sizeof(struct route) * (size_t)n);
    b->route_count = n;
}

/* the gain a route had last step, to ramp from (0 for a new one) */
static float last_gain(const struct sbuf *b, const struct route *r)
{
    for (int i = 0; i < b->last_count; i++)
        if (b->last[i].ch == r->ch && b->last[i].target == r->target && b->last[i].filtered == r->filtered)
            return b->last[i].gain;
    return 0.0f;
}

static void mix_voice(struct sbuf *b, int n)
{
    static float src[FSM_MAX_CH][FSM_BLOCK], low[FSM_MAX_CH][FSM_BLOCK];
    double step;
    float hf;
    int channels;

    if (b->submix) {
        channels = b->fmt_ok ? b->fmt.channels : 1;
        for (int c = 0; c < channels; c++)
            memcpy(src[c], b->accum + c * FSM_BLOCK, sizeof(float) * (size_t)n);
        plan_voice(b, channels, &step, &hf);
    } else {
        if (!b->playing || !b->src.data)
            return;
        channels = b->fmt.channels;
        plan_voice(b, channels, &step, &hf);    /* first: the render needs the step */
        if (fsm_source_render(&b->src, step, src, n) < n)
            b->playing = 0;                     /* it ended this step */
    }
    if (b->is3d && channels > 1) {              /* a 3D sound is a point: its channels as one */
        for (int i = 0; i < n; i++) {
            float sum = 0.0f;

            for (int c = 0; c < channels; c++)
                sum += src[c][i];
            src[0][i] = sum / (float)channels;
        }
        for (int r = 0; r < b->route_count; r++)
            b->routes[r].ch = 0;
    }
    if (out_ch >= 6 && upmix)                   /* [fh-native] 2026-12-08 the center fill (5.1 and 7.1) */
        fill_center(b);
    if (hf < 0.9999f) {                         /* the I3DL2 direct HF: one pole at the room's HF reference */
        const float w = 2.0f * 3.14159265f * room.hf_reference / FSM_RATE, c = cosf(w), r2 = hf * hf;
        const float p = 1.0f - r2 * c, q = 1.0f - r2, disc = p * p - q * q;
        float a = q > 1e-6f ? (p - sqrtf(disc > 0.0f ? disc : 0.0f)) / q : 0.0f;

        a = a < 0.0f ? 0.0f : a > 0.999f ? 0.999f : a;
        for (int c2 = 0; c2 < channels && c2 < FSM_MAX_CH; c2++)
            for (int i = 0; i < n; i++)
                low[c2][i] = b->lp[c2] += (1.0f - a) * (src[c2][i] - b->lp[c2]);
    }
    for (int r = 0; r < b->route_count; r++) {
        const struct route *rt = &b->routes[r];
        float *dst = target_of(rt->target);
        const float *in = rt->filtered && hf < 0.9999f ? low[rt->ch] : src[rt->ch];
        const float g0 = last_gain(b, rt), dg = (rt->gain - g0) / (float)n;

        if (!dst)
            continue;
        for (int i = 0; i < n; i++)
            dst[i] += in[i] * (g0 + dg * (float)i);
    }
    memcpy(b->last, b->routes, sizeof(struct route) * (size_t)b->route_count);
    b->last_count = b->route_count;
}

/* one step of n frames (n <= FSM_BLOCK) into out (stereo, interleaved) */
/* [fh-native] 2026-12-01 a soft limiter above 0.8, so many loud voices round off instead of clipping: the same knee
 * and curve as BRO's mixer (bro/src/audio/bro_sound.c soft_limit), never past full scale */
#define LIMIT_KNEE 0.8f
static float soft_limit(float x)
{
    float a = fabsf(x);

    if (!(a > LIMIT_KNEE))
        return a == a ? x : 0.0f;           /* NaN: silence */
    a = LIMIT_KNEE + (1.0f - LIMIT_KNEE) * tanhf((a - LIMIT_KNEE) / (1.0f - LIMIT_KNEE));
    return x < 0.0f ? -a : a;
}

/* [fh-native] 2026-12-08 the subwoofer fill (up.md): the main speakers' mono sum / sqrt5 at -10 dB (a receiver
 * plays LFE 10 dB up), through a Linkwitz-Riley 24 dB/octave low-pass at 80 Hz (two Butterworth biquads, double: the
 * poles sit near 1). Bass only, a copy on top of the fronts' own; the worst case (full scale, one sign on all five)
 * is 0.75, under the limiter's knee. Per sample at 48 kHz: no frame rate in it. */
#define LFE_HZ      80.0
#define LFE_SEND    0.14142136f         /* 10^(-10/20) / sqrt(5) */
static double lfe_b0, lfe_b1, lfe_a1, lfe_a2;  /* b2 = b0 */

static float lfe_filter(float x)
{
    double v = x;

    if (lfe_b0 == 0.0) {
        const double w = 2.0 * 3.14159265358979 * LFE_HZ / FSM_RATE, cw = cos(w), al = sin(w) / (2.0 * 0.70710678);

        lfe_b0 = (1.0 - cw) / 2.0 / (1.0 + al), lfe_b1 = (1.0 - cw) / (1.0 + al);
        lfe_a1 = -2.0 * cw / (1.0 + al), lfe_a2 = (1.0 - al) / (1.0 + al);
    }
    for (int s = 0; s < 2; s++) {       /* transposed direct form II */
        const double y = lfe_b0 * v + lfe_z[s][0];

        lfe_z[s][0] = lfe_b1 * v - lfe_a1 * y + lfe_z[s][1];
        lfe_z[s][1] = lfe_b0 * v - lfe_a2 * y;
        v = y;
    }
    return (float)v;
}

static void mix_step(float *out, int n)
{
    const float lfe_to = upmix ? 1.0f : 0.0f, lfe_from = lfe_level;
    float left[FSM_BLOCK], right[FSM_BLOCK];
    int voices = 0;

    memset(bus, 0, sizeof bus);
    for (int i = 0; i < buf_count; i++)
        if (bufs[i].handle && bufs[i].submix && bufs[i].accum)
            memset(bufs[i].accum, 0, sizeof(float) * FSM_MAX_CH * FSM_BLOCK);
    for (int i = 0; i < buf_count; i++)         /* the voices, then the submixes they fed, in the order made */
        if (bufs[i].handle && !bufs[i].submix && bufs[i].playing) {
            mix_voice(&bufs[i], n);
            voices++;
        }
    for (int i = 0; i < buf_count; i++)
        if (bufs[i].handle && bufs[i].submix && bufs[i].accum)
            mix_voice(&bufs[i], n);
    for (int i = 0; i < n; i++) {
        if (out_ch == 2) {      /* the stereo fold: center and rears at 0.707, LFE left out */
            left[i] = bus[0][i] + 0.70710678f * (bus[2][i] + bus[4][i]);
            right[i] = bus[1][i] + 0.70710678f * (bus[2][i] + bus[5][i]);
        } else {                /* [f2-function] 2026-12-08 fh-surround: 5.1 and 7.1, each bus on its own speaker */
            left[i] = bus[0][i];
            right[i] = bus[1][i];
        }
    }
    if (reverb)                 /* the room: into the front pair, as before */
        fsm_reverb_process(reverb, bus[T_REVERB], left, right, n);
    for (int i = 0; i < n; i++) {
        float l = left[i] * master, r = right[i] * master;
        float *o = out + (size_t)i * (size_t)out_ch;

        l = soft_limit(l);
        r = soft_limit(r);
        o[0] = l;
        o[1] = r;
        if (out_ch >= 6) {
            o[2] = soft_limit(bus[2][i] * master);          /* FC */
            {   /* LFE: the game's own bin, + the fill's bass (ramped over the step when it is turned on or off) */
                const float g = lfe_from + (lfe_to - lfe_from) * (float)i / (float)n;
                const float bass = lfe_filter((left[i] + right[i] + bus[2][i] + bus[4][i] + bus[5][i]) * master *
                                              LFE_SEND);

                o[3] = soft_limit(bus[3][i] * master + g * bass);
            }
            if (out_ch == 8) {  /* each rear on its back and side speaker at 0.707: 5.1's power (CoD3's WideMix) */
                o[4] = o[6] = soft_limit(bus[4][i] * master * 0.70710678f);
                o[5] = o[7] = soft_limit(bus[5][i] * master * 0.70710678f);
            } else {
                o[4] = soft_limit(bus[4][i] * master);      /* BL */
                o[5] = soft_limit(bus[5][i] * master);      /* BR */
            }
        }
        if (trace) {
            const float a = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);

            trace_peak = a > trace_peak ? a : trace_peak;
            trace_sum += (double)l * l + (double)r * r;
        }
    }
    lfe_level = lfe_to;
    if (wav) {
        if (out_ch == WAV_CH)
            fwrite(out, sizeof(float) * WAV_CH, (size_t)n, wav);
        else
            for (int i = 0; i < n; i++)     /* the front pair of each frame */
                fwrite(out + (size_t)i * (size_t)out_ch, sizeof(float) * WAV_CH, 1, wav);
        wav_frames += (uint64_t)n;
    }
    if (trace) {
        trace_frames += (uint64_t)n;
        trace_total += (uint64_t)n;
        trace_voices = voices > trace_voices ? voices : trace_voices;
        if (trace_frames >= 5u * FSM_RATE) {
            const double rms = sqrt(trace_sum / (2.0 * (double)trace_frames));

            fprintf(stderr, "[sound] %.0f s: up to %d voices, peak %.1f dBFS, level %.1f dBFS (rms)\n",
                    (double)trace_total / FSM_RATE, trace_voices,
                    trace_peak > 0.0f ? 20.0 * log10(trace_peak) : -120.0, rms > 0.0 ? 20.0 * log10(rms) : -120.0);
            trace_frames = 0, trace_sum = 0.0, trace_peak = 0.0f, trace_voices = 0;
        }
    }
}

static void mix_frames(float *out, int frames)
{
    while (frames > 0) {
        const int n = frames > FSM_BLOCK ? FSM_BLOCK : frames;

        mix_step(out, n);
        out += n * out_ch;
        frames -= n;
    }
}

/* ---- the output: the device's clock, or with none the PC's -------------------------------------------------- */
#if FH_HAVE_SDL3
static SDL_AudioStream *device;     /* set and cleared under the lock; opened and closed outside it */
static SDL_AtomicU32 pull_ms;       /* SDL_GetTicks() of the device's last pull, low 32 bits */

static void SDLCALL pull(void *user, SDL_AudioStream *stream, int additional, int total)
{
    static float block[FSM_BLOCK * OUT_MAX_CH];

    (void)user, (void)total;
    SDL_SetAtomicU32(&pull_ms, (uint32_t)SDL_GetTicks());
    while (additional > 0) {
        int bytes;

        lock();
        mix_frames(block, FSM_BLOCK);
        bytes = (int)(sizeof(float) * FSM_BLOCK * (size_t)out_ch);     /* the stream was opened at out_ch */
        unlock();
        SDL_PutAudioStreamData(stream, block, bytes);
        additional -= bytes;
    }
}
#endif

static uint64_t clock_ns;           /* with no device: the PC's time mixed up to */

/* with no device, mix (and drop) what the PC's clock says has played; called under the lock by every call */
static void catch_up(void)
{
    static float block[FSM_BLOCK * OUT_MAX_CH];
    uint64_t now, frames;

#if FH_HAVE_SDL3
    if (device)
        return;
#endif
    if (!opened)
        return;
    now = now_ns();
    if (!clock_ns || now <= clock_ns) {
        clock_ns = clock_ns ? clock_ns : now;
        return;
    }
    frames = (now - clock_ns) * FSM_RATE / 1000000000ull;
    if (frames > 2u * FSM_RATE) {           /* a long stall (a load): play it out quickly, as the device would */
        frames = 2u * FSM_RATE;
        clock_ns = now - frames * 1000000000ull / FSM_RATE;
    }
    frames -= frames % FSM_BLOCK;
    for (uint64_t i = 0; i < frames; i += FSM_BLOCK)
        mix_step(block, FSM_BLOCK);
    clock_ns += frames * 1000000000ull / FSM_RATE;
}

static void close_wav(void)
{
    lock();     /* [fh-native] 2026-12-07 review round 2: wav and wav_frames read under the lock */
    if (wav) {
        const uint32_t data = (uint32_t)(wav_frames * WAV_CH * sizeof(float)), riff = data + 36;

        fseek(wav, 4, SEEK_SET);
        fwrite(&riff, 4, 1, wav);
        fseek(wav, 40, SEEK_SET);
        fwrite(&data, 4, 1, wav);
        fclose(wav);
        wav = NULL;
    }
    unlock();
}

static void open_wav(void)
{
    const char *path = getenv("FH_SOUND_WAV");
    struct {
        char riff[4]; uint32_t size; char wave[4], fmt[4]; uint32_t fmt_size; uint16_t tag, channels;
        uint32_t rate, bytes_rate; uint16_t align, bits; char data[4]; uint32_t data_size;
    } h = {{'R', 'I', 'F', 'F'}, 36, {'W', 'A', 'V', 'E'}, {'f', 'm', 't', ' '}, 16, 3, WAV_CH, FSM_RATE,
           FSM_RATE * WAV_CH * 4, WAV_CH * 4, 32, {'d', 'a', 't', 'a'}, 0};

    if (!path || !path[0])
        return;
    wav = fh_fopen(path, "wb");    /* [fh-native] 2026-12-07 review round 2: UTF-8 paths on Windows */
    if (!wav) {
        fprintf(stderr, "[sound] FH_SOUND_WAV: %s could not be written\n", path);
        return;
    }
    fwrite(&h, sizeof h, 1, wav);
    atexit(close_wav);
    fprintf(stderr, "[sound] the mix is also written to %s\n", path);
}

/* the SOUND page's volume and mute: as the films' (fh_movie.c player_gain) */
static void follow_settings(void)
{
    const unsigned g = fh_settings_generation();

    if (g != seen_generation) {
        double volume = fh_setting_number("sound.volume", "FH_VOLUME", 100.0);

        seen_generation = g;
        if (fh_setting_bool("sound.mute", "FH_MUTE", 0) || !(volume > 0.0))
            volume = 0.0;
        master = (float)((volume > 100.0 ? 100.0 : volume) / 100.0);
        {   /* [f2-function] 2026-12-08 fh-surround: Speakers; a new choice reopens the device (the watcher) */
            const char *sp = fh_setting_text("sound.speakers", "FH_SPEAKERS");
            const int want = !sp ? 0 : !strcmp(sp, "stereo") ? 2 : !strcmp(sp, "5.1") ? 6 : !strcmp(sp, "7.1") ? 8 : 0;

            if (want != speakers_want) {
                speakers_want = want;
                speakers_changed = 1;
            }
        }
        upmix = fh_setting_bool("sound.upmix", "FH_UPMIX", 1);     /* [fh-native] 2026-12-08 the fill */
    }
}

/* ---- [fh-native] 2026-12-01 the device, kept working: BRO's way (bro/src/audio/bro_sound.c watch()) --------------
 * A small thread watches the output. While no device is open the mixer keeps time by the PC's clock (catch_up) and
 * the default playback device is tried again every 2 s, every 5 s after the first 30 s and every 30 s after 5
 * minutes, so sound starts when an output appears (a sound server that starts after the game, a device plugged in
 * later). A device that has pulled nothing for 2 s is closed and tried again the same way. Nothing changes while a
 * device works. The device is opened paused and only handed to the mixer under the lock, so the clock and the
 * device never both move the voices on. */
#if FH_HAVE_SDL3
static SDL_Thread *watcher;
static SDL_AtomicInt watch_quit;

/* [f2-function] 2026-12-08 fh-surround: the channels to open: the Speakers choice, or for Automatic the default
 * device's own count (2 or fewer: stereo; 8 or more: 7.1; else 5.1), as Call of Duty 3's SDK output decides it. Wine
 * reports the sound server's channel count, so a stereo Wine device gets the stereo fold. */
static char opened_default[256];     /* the system default's name at the last open (start, then the watcher only) */

static int wanted_channels(void)
{
    SDL_AudioSpec have;
    const char *name = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
    int want, dev = 0;

    lock();
    want = speakers_want;
    speakers_changed = 0;           /* this open answers the choice */
    unlock();
    SDL_strlcpy(opened_default, name ? name : "", sizeof opened_default);
    if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &have, NULL) && have.channels > 0)
        dev = have.channels;        /* asked before the stream opens: after, PipeWire reports the stream's count */
    if (!want)
        return dev >= 8 ? 8 : dev > 2 ? 6 : 2;
    /* a choice against a known device: 5.1 chosen stays 5.1 on any device (an HDMI receiver often reports 8 channels
     * with only 5.1 speakers wired, so the sides stay silent, as CoD3's 0361 decides); 7.1 on 3-7 channels is made
     * as 5.1 (SDL's 7.1->5.1 takes 5.7 dB off). A surround choice on a
     * device that reports 2 is kept: the way past one that under-reports (the system then mixes it down). */
    if (want == 8 && dev > 2 && dev < 8)
        return 6;
    return want;
}

static SDL_AudioStream *try_device(void)
{
    SDL_AudioSpec spec;
    SDL_AudioStream *d;
    int ch;

    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO))
        return NULL;
    ch = wanted_channels();
    spec.format = SDL_AUDIO_F32;
    spec.channels = ch;
    spec.freq = FSM_RATE;
    d = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, NULL);   /* opens paused */
    if (!d)
        return NULL;
    SDL_SetAtomicU32(&pull_ms, (uint32_t)SDL_GetTicks());
    lock();
    device = d;
    out_ch = ch;                    /* the mixer makes this many channels from the next pull */
    memset(lfe_z, 0, sizeof lfe_z); /* [fh-native] 2026-12-08 the LFE filter starts clean on each device */
    unlock();
    SDL_ResumeAudioStreamDevice(d);
    fprintf(stderr, "[sound] output: %s\n", ch == 8 ? "7.1" : ch == 6 ? "5.1" : "stereo");
    return d;
}

static void drop_device(const char *why)
{
    SDL_AudioStream *d;

    lock();
    d = device;
    device = NULL;
    clock_ns = now_ns();            /* the PC's clock takes over from here */
    unlock();
    if (d) {
        fprintf(stderr, "[sound] the audio device %s: closed, tried again\n", why);
        SDL_DestroyAudioStream(d);  /* waits for a pull in progress; the lock is not held */
    }
}

static int SDLCALL watch(void *unused)
{
    uint64_t lost_at = SDL_GetTicks(), next_try = lost_at + 2000;
    int have, reopen, ticks = 0;

    (void)unused;
    while (!SDL_GetAtomicInt(&watch_quit)) {
        const uint64_t now = SDL_GetTicks();

        lock();
        have = device != NULL;
        reopen = speakers_changed;
        unlock();
        if (have && !reopen && ++ticks % 8 == 0) {     /* every 2 s: did the system default move? */
            const char *name = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);

            /* SDL moves the stream to the new default but keeps its channels: open again, so they are asked anew */
            if (name && opened_default[0] && SDL_strcmp(name, opened_default) != 0) {
                drop_device("moved to a new system default");
                lost_at = now;
                next_try = now;
                have = 0;
            }
        }
        if (have && reopen) {       /* [f2-function] 2026-12-08 fh-surround: a new Speakers choice, at once */
            drop_device("changed speakers");
            lost_at = now;
            next_try = now;
        } else if (have && (uint32_t)now - SDL_GetAtomicU32(&pull_ms) > 2000u) {
            drop_device("took no sound for 2 s");
            lost_at = now;
            next_try = now + 2000;
        } else if (!have && now >= next_try) {
            if (try_device())
                fprintf(stderr, "[sound] an audio device opened: the game's sound plays\n");
            else {
                const uint64_t gone = now - lost_at;

                next_try = now + (gone >= 300000 ? 30000 : gone >= 30000 ? 5000 : 2000);
            }
        }
        SDL_Delay(250);
    }
    return 0;
}

static void stop_output(void)
{
    if (watcher) {
        SDL_SetAtomicInt(&watch_quit, 1);
        SDL_WaitThread(watcher, NULL);
        watcher = NULL;
    }
    drop_device("closed at exit");
}

/* called under the lock from open_mixer: the first try is made here, the rest by the watcher */
static void start_output(void)
{
    unlock();                       /* try_device takes the lock itself */
    if (!try_device())
        fprintf(stderr, "[sound] no audio device yet (%s): kept time, tried again\n", SDL_GetError());
    watcher = SDL_CreateThread(watch, "fh-sound-watch", NULL);
    atexit(stop_output);
    lock();
}
#endif

/* [f2-function] 2026-12-08 fh-surround: F2's "Mixing for" line: the channels in effect, 0 with no device */
int fh_sound_output_channels(void)
{
    int ch = 0;

    lock();
#if FH_HAVE_SDL3
    ch = device ? out_ch : 0;
#endif
    unlock();
    return ch;
}

static void open_mixer(void)
{
    if (opened)
        return;
    opened = 1;
    fsm_listener_default(&listener);
    listener_next = listener;
    fsm_i3dl2_default(&room);
    room_next = room;
    reverb = fsm_reverb_new();
    game_sound = fh_setting_bool("sound.game", "FH_GAME_SOUND", 1);
    trace = fh_setting_bool("sound.trace", "FH_SOUND_TRACE", 0);
    follow_settings();
    open_wav();
#if FH_HAVE_SDL3
    if (game_sound)
        start_output();
    fprintf(stderr, "[sound] the game's sound is mixed natively (%s, %d%%)\n",
            device ? (out_ch == 8 ? "48 kHz 7.1" : out_ch == 6 ? "48 kHz 5.1" : "48 kHz stereo") :
            game_sound ? "no device yet: timing kept, tried again" :
            "sound.game off: timing only", (int)(master * 100.0f + 0.5f));
#else
    fprintf(stderr, "[sound] the game's sound keeps time only: this build has no SDL3\n");
#endif
}

/* every call: the lock, the mixer open, the clock caught up */
static void enter(void)
{
    lock();
    if (!opened)
        open_mixer();
    follow_settings();
    catch_up();
}

/* ---- the calls ---------------------------------------------------------------------------------------------- */

uint32_t fh_sound_open(void)
{
    enter();
    unlock();
    return 0;
}

uint32_t fh_sound_create_buffer(uint32_t dsound, uint32_t desc, uint32_t out_buffer)
{
    struct sbuf *b = NULL;
    uint32_t block;

    (void)dsound;
    enter();
    for (int i = 0; i < buf_count && !b; i++)
        if (!bufs[i].handle)
            b = &bufs[i];
    if (!b && buf_count < MAX_BUFFERS)
        b = &bufs[buf_count++];
    if (!b) {
        unlock();
        fprintf(stderr, "[sound] more than %d sound buffers at once\n", MAX_BUFFERS);
        return E_OUTOFMEMORY;
    }
    block = b->freed_block ? b->freed_block : xbox_HeapAlloc(BUFFER_BLOCK_BYTES, 16);
    if (!block) {
        unlock();
        return E_OUTOFMEMORY;
    }
    {
        float *accum = b->accum;

        memset(b, 0, sizeof *b);
        b->accum = accum;
    }
    memset((void *)(uintptr_t)XBOX_PTR(block), 0, BUFFER_BLOCK_BYTES);
    MEM32(block) = BLOCK_MAGIC;
    MEM32(block + 4) = (uint32_t)slot_of(b);
    b->handle = block;
    b->output = -1;
    b->src.cached_block = -1;
    if (desc) {
        const uint32_t format = MEM32(desc + DESC_FORMAT), bins = MEM32(desc + DESC_MIXBINS);

        b->flags = MEM32(desc + DESC_FLAGS);
        b->bytes = MEM32(desc + DESC_BYTES);
        b->input_bin = MEM32(desc + DESC_INPUT_BIN);
        if (format) {
            read_format(format, &b->fmt);
            b->fmt_ok = fsm_format_ok(&b->fmt);
        }
        b->is3d = (b->flags & DSBCAPS_CTRL3D) != 0;
        b->submix = (b->flags & (DSBCAPS_MIXIN | DSBCAPS_FXIN)) != 0;
        b->headroom = b->flags & NO_HEADROOM_FLAGS ? 0 : DEFAULT_HEADROOM;
        default_bins(b);
        if (bins) {
            const uint32_t count = MEM32(bins), at = MEM32(bins + 4);

            b->pair_count = 0;
            for (uint32_t i = 0; i < count && i < MAX_PAIRS && at; i++) {
                b->pairs[b->pair_count].bin = MEM32(at + 8 * i);
                b->pairs[b->pair_count].volume = (int32_t)MEM32(at + 8 * i + 4);
                b->pair_count++;
            }
        }
        if (b->bytes && !b->submix) {       /* a buffer with its own bytes (the films' did; the game's banks don't) */
            b->data = xbox_HeapAlloc(b->bytes, 16);
            if (b->data)
                memset((void *)(uintptr_t)XBOX_PTR(b->data), 0, b->bytes);
        }
    } else
        default_bins(b);
    b->volume = 0;                          /* 0x00235BE5: the level starts at -headroom (volume - headroom) */
    fsm_3d_default(&b->p3d);
    b->p3d_next = b->p3d;
    memset(b->i3dl2, 0, sizeof b->i3dl2);
    b->i3dl2[8] = 0x3E800000;               /* occlusion LF ratio 0.25 (0x00250A78) */
    memcpy(b->i3dl2_next, b->i3dl2, sizeof b->i3dl2);
    if (b->submix && !b->accum)
        b->accum = calloc(FSM_MAX_CH * FSM_BLOCK, sizeof(float));
    refresh_source(b);
    if (out_buffer)
        MEM32(out_buffer) = block;
    unlock();
    return 0;
}

uint32_t fh_sound_set_buffer_data(uint32_t buffer, uint32_t data, uint32_t bytes)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        b->data = data;
        b->bytes = bytes;
        b->region_start = b->region_len = b->loop_start = b->loop_len = 0;
        b->src.pos = 0.0;
        b->playing = 0;
        refresh_source(b);
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_format(uint32_t buffer, uint32_t format)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL && format) {
        read_format(format, &b->fmt);
        b->fmt_ok = fsm_format_ok(&b->fmt);
        if (!b->fmt_ok)
            fprintf(stderr, "[sound] a format the mixer can't play: tag 0x%X, %u channels, %u bits, %u Hz\n",
                    b->fmt.tag, b->fmt.channels, b->fmt.bits, b->fmt.rate);
        refresh_source(b);
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_play_region(uint32_t buffer, uint32_t start, uint32_t length)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        b->region_start = start;
        b->region_len = length;
        b->src.pos = 0.0;
        refresh_source(b);
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_loop_region(uint32_t buffer, uint32_t start, uint32_t length)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        b->loop_start = start;
        b->loop_len = length;
        refresh_source(b);
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_position(uint32_t buffer, uint32_t position)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL && b->fmt_ok) {
        b->src.pos = (double)fsm_frames_of(&b->fmt, position);
        if (b->src.pos >= b->src.frames)
            b->src.pos = 0.0;
    }
    unlock();
    return 0;
}

uint32_t fh_sound_get_position(uint32_t buffer, uint32_t out_play, uint32_t out_write)
{
    struct sbuf *b;
    uint32_t at = 0;

    enter();
    if ((b = find(buffer)) != NULL && b->fmt_ok && b->playing)
        at = fsm_bytes_of(&b->fmt, (uint32_t)b->src.pos);
    unlock();
    if (out_play)
        MEM32(out_play) = at;
    if (out_write)
        MEM32(out_write) = at;
    return 0;
}

uint32_t fh_sound_play(uint32_t buffer, uint32_t flags)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        b->src.looping = (flags & DSBPLAY_LOOPING) != 0;
        b->playing = b->src.data && b->src.frames;
        b->last_count = 0;                  /* a new sound starts at its level, not ramped from the last one's */
        memset(b->lp, 0, sizeof b->lp);
        if (!plays++)
            fprintf(stderr, "[sound] the game's first sound plays\n");
    }
    unlock();
    return 0;
}

uint32_t fh_sound_stop(uint32_t buffer)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL)
        b->playing = 0;
    unlock();
    return 0;
}

/* StopEx: DSBSTOPEX_RELEASEWAVEFORM lets the sound leave its loop and play to its end; else it stops now (the game
 * has no envelopes) */
uint32_t fh_sound_stop_ex(uint32_t buffer, uint32_t flags)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        if (flags & DSBSTOPEX_RELEASEWAVEFORM)
            b->src.looping = 0;
        else
            b->playing = 0;
    }
    unlock();
    return 0;
}

uint32_t fh_sound_get_status(uint32_t buffer, uint32_t out_status)
{
    struct sbuf *b;
    uint32_t status = 0;

    enter();
    if ((b = find(buffer)) != NULL && (b->playing || b->submix))
        status = DSBSTATUS_PLAYING | (b->src.looping ? DSBSTATUS_LOOPING : 0);
    unlock();
    if (out_status)
        MEM32(out_status) = status;
    return 0;
}

uint32_t fh_sound_release(uint32_t buffer)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        const int slot = slot_of(b);

        for (int i = 0; i < buf_count; i++)
            if (bufs[i].output == slot)
                bufs[i].output = -1;
        MEM32(b->handle) = 0;
        b->freed_block = b->handle;
        b->handle = 0;
        b->playing = 0;
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_volume(uint32_t buffer, uint32_t volume)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL)
        b->volume = (int32_t)volume;
    unlock();
    return 0;
}

uint32_t fh_sound_set_headroom(uint32_t buffer, uint32_t headroom)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL)
        b->headroom = headroom > 10000u ? 10000 : (int32_t)headroom;
    unlock();
    return 0;
}

uint32_t fh_sound_set_frequency(uint32_t buffer, uint32_t hz)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL)
        b->frequency = hz > 192000u ? 192000u : hz;
    unlock();
    return 0;
}

uint32_t fh_sound_set_mix_bins(uint32_t buffer, uint32_t mix_bins)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL) {
        if (!mix_bins)
            default_bins(b);
        else {
            const uint32_t count = MEM32(mix_bins), at = MEM32(mix_bins + 4);

            b->pair_count = 0;
            for (uint32_t i = 0; i < count && i < MAX_PAIRS && at; i++) {
                b->pairs[b->pair_count].bin = MEM32(at + 8 * i);
                b->pairs[b->pair_count].volume = (int32_t)MEM32(at + 8 * i + 4);
                b->pair_count++;
            }
        }
    }
    unlock();
    return 0;
}

/* the volumes of bins the buffer already has */
uint32_t fh_sound_set_mix_bin_volumes(uint32_t buffer, uint32_t mix_bins)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL && mix_bins) {
        const uint32_t count = MEM32(mix_bins), at = MEM32(mix_bins + 4);

        for (uint32_t i = 0; i < count && i < 64 && at; i++) {
            const uint32_t bin = MEM32(at + 8 * i);

            for (int k = 0; k < b->pair_count; k++)
                if (b->pairs[k].bin == bin)
                    b->pairs[k].volume = (int32_t)MEM32(at + 8 * i + 4);
        }
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_output_buffer(uint32_t buffer, uint32_t output)
{
    struct sbuf *b, *o;

    enter();
    if ((b = find(buffer)) != NULL) {
        o = output ? find(output) : NULL;
        b->output = o && o->submix && o != b ? slot_of(o) : -1;
    }
    unlock();
    return 0;
}

static void read_3d(uint32_t at, fsm_3d *p)
{
    uint32_t w[18];

    for (int i = 0; i < 18; i++)
        w[i] = MEM32(at + 4 + 4 * i);       /* after dwSize */
    for (int i = 0; i < 3; i++) {
        p->pos[i] = f32(w[i]);
        p->vel[i] = f32(w[3 + i]);
        p->cone_dir[i] = f32(w[8 + i]);
    }
    p->inside_cone = w[6];
    p->outside_cone = w[7];
    p->cone_outside_volume = (int32_t)w[11];
    p->min_distance = f32(w[12]);
    p->max_distance = f32(w[13]);
    p->mode = w[14];
    p->distance_factor = f32(w[15]);
    p->rolloff_factor = f32(w[16]);
    p->doppler_factor = f32(w[17]);
}

uint32_t fh_sound_set_all_parameters(uint32_t buffer, uint32_t params, uint32_t apply)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL && params) {
        read_3d(params, &b->p3d_next);
        if (apply & 1)
            b->deferred = 1;
        else
            b->p3d = b->p3d_next;
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_rolloff_curve(uint32_t buffer, uint32_t points, uint32_t count, uint32_t apply)
{
    struct sbuf *b;

    (void)apply;
    enter();
    if ((b = find(buffer)) != NULL) {
        b->curve_n = points ? (int)(count > MAX_CURVE ? MAX_CURVE : count) : 0;
        for (int i = 0; i < b->curve_n; i++)
            b->curve[i] = f32(MEM32(points + 4 * (uint32_t)i));
    }
    unlock();
    return 0;
}

uint32_t fh_sound_set_i3dl2_source(uint32_t buffer, uint32_t params, uint32_t apply)
{
    struct sbuf *b;

    enter();
    if ((b = find(buffer)) != NULL && params) {
        for (int i = 0; i < 9; i++)
            b->i3dl2_next[i] = (int32_t)MEM32(params + 4 * (uint32_t)i);
        if (apply & 1)
            b->deferred = 1;
        else
            memcpy(b->i3dl2, b->i3dl2_next, sizeof b->i3dl2);
    }
    unlock();
    return 0;
}

uint32_t fh_sound_listener_factor(int which, uint32_t value, uint32_t apply)
{
    const float v = f32(value);

    enter();
    if (which == 0)
        listener_next.distance_factor = v;
    else if (which == 1)
        listener_next.rolloff_factor = v;
    else
        listener_next.doppler_factor = v;
    if (apply & 1)
        listener_deferred = 1;
    else
        listener = listener_next;
    unlock();
    return 0;
}

uint32_t fh_sound_listener_vector(int which, uint32_t x, uint32_t y, uint32_t z, uint32_t apply)
{
    float *v;

    enter();
    v = which ? listener_next.vel : listener_next.pos;
    v[0] = f32(x), v[1] = f32(y), v[2] = f32(z);
    if (apply & 1)
        listener_deferred = 1;
    else
        listener = listener_next;
    unlock();
    return 0;
}

uint32_t fh_sound_listener_orientation(uint32_t args)
{
    enter();
    for (int i = 0; i < 3; i++) {
        listener_next.front[i] = f32(MEM32(args + 4 * (uint32_t)i));
        listener_next.top[i] = f32(MEM32(args + 12 + 4 * (uint32_t)i));
    }
    if (MEM32(args + 24) & 1)
        listener_deferred = 1;
    else
        listener = listener_next;
    unlock();
    return 0;
}

uint32_t fh_sound_set_i3dl2_listener(uint32_t params, uint32_t apply)
{
    enter();
    if (params) {
        room_next.room = (int32_t)MEM32(params);
        room_next.room_hf = (int32_t)MEM32(params + 4);
        room_next.room_rolloff = f32(MEM32(params + 8));
        room_next.decay_time = f32(MEM32(params + 12));
        room_next.decay_hf_ratio = f32(MEM32(params + 16));
        room_next.reflections = (int32_t)MEM32(params + 20);
        room_next.reflections_delay = f32(MEM32(params + 24));
        room_next.reverb = (int32_t)MEM32(params + 28);
        room_next.reverb_delay = f32(MEM32(params + 32));
        room_next.diffusion = f32(MEM32(params + 36));
        room_next.density = f32(MEM32(params + 40));
        room_next.hf_reference = f32(MEM32(params + 44));
        if (apply & 1)
            room_deferred = 1;
        else {
            room = room_next;
            if (reverb)
                fsm_reverb_set(reverb, &room);
        }
    }
    unlock();
    return 0;
}

uint32_t fh_sound_commit(void)
{
    enter();
    if (listener_deferred)
        listener = listener_next, listener_deferred = 0;
    if (room_deferred) {
        room = room_next, room_deferred = 0;
        if (reverb)
            fsm_reverb_set(reverb, &room);
    }
    for (int i = 0; i < buf_count; i++)
        if (bufs[i].handle && bufs[i].deferred) {
            bufs[i].p3d = bufs[i].p3d_next;
            memcpy(bufs[i].i3dl2, bufs[i].i3dl2_next, sizeof bufs[i].i3dl2);
            bufs[i].deferred = 0;
        }
    unlock();
    return 0;
}
