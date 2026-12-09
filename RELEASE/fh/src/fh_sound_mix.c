/* [fh-native] 2026-12-01: the native sound mixer's game-neutral core: decoding, the voice's play and loop, the 3D
 * math and the I3DL2 room. See fh_sound_mix.h; fh_sound.c is the game's DirectSound on top of it.
 *
 * Sources for the numbers (all read from Finest Hour's own default.xbe, section DSOUND, unless said):
 * - Xbox ADPCM: 36 bytes a channel make 64 frames, the header's sample then 63 nibbles (the game's own byte rate,
 *   rate * 36 / 64 at 0x0016268B, and the project's bro/src/audio/bro_sound.c decoder).
 * - CFullHRTFSource_GetDistanceVolume 0x00236DC1: 0 inside the minimum distance; silence at or past the maximum when
 *   the buffer mutes there; the distance held to the maximum; with a rolloff curve, the curve's linear points spread
 *   evenly from the minimum to the maximum (1.0 at the minimum) and interpolated; else MetersToVolume(rolloff *
 *   (distance / minimum - 1)) (Math_MetersToVolume 0x00236A77).
 * - DS3DBUFFER and DS3DLISTENER defaults: 0x002509EC.. and CDirectSoundSettings_ctor 0x00235A85 (0x00250A3C).
 * - The I3DL2 listener default (the XDK's "generic" room): 0x00250A08.
 * The panning between four speakers, the Doppler and the reverb's inside are this file's own (the console did them
 * with its HRTF filters and its DSP image, which the port does not run): plain textbook math. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fh_sound_mix.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int fsm_format_ok(const fsm_format *f)
{
    if (f->channels < 1 || f->channels > FSM_MAX_CH || f->rate < 1000 || f->rate > 192000)
        return 0;
    if (f->tag == FSM_TAG_PCM)
        return (f->bits == 8 || f->bits == 16) && f->block_align == f->channels * f->bits / 8;
    return f->tag == FSM_TAG_XADPCM && f->channels <= 2;
}

uint32_t fsm_frames_of(const fsm_format *f, uint32_t bytes)
{
    if (f->tag == FSM_TAG_XADPCM)
        return bytes / (FSM_ADPCM_BYTES * f->channels) * FSM_ADPCM_FRAMES;
    return f->block_align ? bytes / f->block_align : 0;
}

uint32_t fsm_bytes_of(const fsm_format *f, uint32_t frames)
{
    if (f->tag == FSM_TAG_XADPCM)
        return frames / FSM_ADPCM_FRAMES * FSM_ADPCM_BYTES * f->channels;
    return frames * f->block_align;
}

static const int16_t step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int8_t index_table[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

/* One block: per channel a 4-byte header {sample, step index, 0}, then the channels' 4-byte groups of 8 nibbles in
 * turn (low nibble first). */
void fsm_adpcm_block(const uint8_t *block, int channels, int16_t out[2][FSM_ADPCM_FRAMES])
{
    for (int c = 0; c < channels && c < 2; c++) {
        const uint8_t *header = block + 4 * c;
        int predictor = (int16_t)(header[0] | header[1] << 8);
        int index = header[2] > 88 ? 88 : header[2];

        out[c][0] = (int16_t)predictor;
        for (int n = 1; n < (int)FSM_ADPCM_FRAMES; n++) {
            const int k = n - 1;
            const uint8_t *group = block + 4 * channels + 4 * (channels * (k / 8) + c);
            const int byte = group[(k % 8) / 2];
            const int nibble = k % 2 ? byte >> 4 : byte & 15;
            const int step = step_table[index];
            int diff = step >> 3;

            if (nibble & 1)
                diff += step >> 2;
            if (nibble & 2)
                diff += step >> 1;
            if (nibble & 4)
                diff += step;
            predictor += nibble & 8 ? -diff : diff;
            predictor = predictor < -32768 ? -32768 : predictor > 32767 ? 32767 : predictor;
            index += index_table[nibble];
            index = index < 0 ? 0 : index > 88 ? 88 : index;
            out[c][n] = (int16_t)predictor;
        }
    }
}

float fsm_mb_gain(float mb)
{
    if (mb <= -10000.0f)
        return 0.0f;
    if (mb >= 0.0f)
        return mb > 1200.0f ? 3.98107f : powf(10.0f, mb / 2000.0f);
    return powf(10.0f, mb / 2000.0f);
}

float fsm_gain_mb(float gain)
{
    if (!(gain > 0.0f))
        return -10000.0f;
    if (gain >= 1.0f)
        return 0.0f;
    {
        const float mb = 2000.0f * log10f(gain);

        return mb < -10000.0f ? -10000.0f : mb;
    }
}

float fsm_meters_mb(float meters)
{
    if (!(meters > 0.0f))
        return 0.0f;
    {
        const float mb = -2000.0f * log10f(1.0f + meters);

        return mb < -10000.0f ? -10000.0f : mb;
    }
}

/* ---- a source ---------------------------------------------------------------------------------------------- */

void fsm_source_reset_cache(fsm_source *s)
{
    s->cached_block = -1;
}

/* frame `frame` of the region (in range), channel by channel, -1..1 */
static void read_frame(fsm_source *s, uint32_t frame, float *out)
{
    const fsm_format *f = &s->fmt;
    const int ch = f->channels;

    if (f->tag == FSM_TAG_XADPCM) {
        const int32_t block = (int32_t)(frame / FSM_ADPCM_FRAMES);

        if (block != s->cached_block) {
            fsm_adpcm_block(s->data + (uint32_t)block * FSM_ADPCM_BYTES * ch, ch, s->cache);
            s->cached_block = block;
        }
        for (int c = 0; c < ch; c++)
            out[c] = s->cache[c][frame % FSM_ADPCM_FRAMES] * (1.0f / 32768.0f);
    } else if (f->bits == 16) {
        const uint8_t *p = s->data + (size_t)frame * f->block_align;

        for (int c = 0; c < ch; c++)
            out[c] = (int16_t)(p[2 * c] | p[2 * c + 1] << 8) * (1.0f / 32768.0f);
    } else {
        const uint8_t *p = s->data + (size_t)frame * f->block_align;

        for (int c = 0; c < ch; c++)
            out[c] = ((int)p[c] - 128) * (1.0f / 128.0f);
    }
}

/* where a loop ends (frames from the region's start) */
static uint32_t loop_end(const fsm_source *s)
{
    uint32_t end = s->loop_frames ? s->loop_start + s->loop_frames : s->frames;

    return end > s->frames ? s->frames : end;
}

/* the frame after `frame`, following the loop; UINT32_MAX past a sound's end */
static uint32_t next_frame(const fsm_source *s, uint32_t frame)
{
    const uint32_t end = s->looping ? loop_end(s) : s->frames;

    if (frame + 1 < end)
        return frame + 1;
    if (s->looping && s->loop_start < end)
        return s->loop_start;
    return UINT32_MAX;
}

int fsm_source_render(fsm_source *s, double step, float out[FSM_MAX_CH][FSM_BLOCK], int n)
{
    const int ch = s->fmt.channels;
    float a[FSM_MAX_CH], b[FSM_MAX_CH];
    int i = 0;

    if (!s->data || !s->frames || ch < 1 || ch > FSM_MAX_CH || !(step > 0.0)) {
        for (int c = 0; c < FSM_MAX_CH; c++)
            memset(out[c], 0, sizeof(float) * (size_t)n);
        return 0;
    }
    if (s->looping) {
        const uint32_t end = loop_end(s);

        if (s->loop_start >= end)               /* an empty loop: play the region to its end once more */
            s->looping = 0;
        else if (s->pos >= end)                 /* set past the loop (a kept position): back into it */
            s->pos = s->loop_start + fmod(s->pos - s->loop_start, (double)(end - s->loop_start));
    }
    for (; i < n; i++) {
        uint32_t f0 = (uint32_t)s->pos, f1;
        float t;

        if (s->pos >= s->frames || s->pos < 0.0)
            break;
        t = (float)(s->pos - f0);
        read_frame(s, f0, a);
        f1 = next_frame(s, f0);
        if (f1 == UINT32_MAX)
            memset(b, 0, sizeof b);
        else
            read_frame(s, f1, b);
        for (int c = 0; c < ch; c++)
            out[c][i] = a[c] + (b[c] - a[c]) * t;
        s->pos += step;
        if (s->looping) {
            const uint32_t end = loop_end(s);

            while (s->pos >= end)
                s->pos -= end - s->loop_start;
        }
    }
    for (int c = 0; c < FSM_MAX_CH; c++)
        if (c >= ch)
            memset(out[c], 0, sizeof(float) * (size_t)n);
        else if (i < n)
            memset(out[c] + i, 0, sizeof(float) * (size_t)(n - i));
    return i;
}

/* ---- 3D ---------------------------------------------------------------------------------------------------- */

void fsm_listener_default(fsm_listener *l)
{
    memset(l, 0, sizeof *l);
    l->front[2] = 1.0f;
    l->top[1] = 1.0f;
    l->distance_factor = l->rolloff_factor = l->doppler_factor = 1.0f;
}

void fsm_3d_default(fsm_3d *b)
{
    memset(b, 0, sizeof *b);
    b->inside_cone = b->outside_cone = 360;
    b->cone_dir[2] = 1.0f;
    b->min_distance = 1.0f;
    b->max_distance = 1e9f;
    b->distance_factor = b->rolloff_factor = b->doppler_factor = 1.0f;
}

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float len3(const float *a) { return sqrtf(dot3(a, a)); }
static void cross3(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static int norm3(float *a)
{
    const float l = len3(a);

    if (!(l > 1e-12f))
        return 0;
    a[0] /= l, a[1] /= l, a[2] /= l;
    return 1;
}

static float distance_mb(const fsm_3d *b, float rolloff, const float *curve, int curve_n, int mute_at_max, float d)
{
    const float mn = b->min_distance > 0.0f ? b->min_distance : 1e-6f, mx = b->max_distance;

    if (d <= mn)
        return 0.0f;
    if (mute_at_max && d >= mx)
        return -10000.0f;
    if (d > mx)
        d = mx;
    if (curve && curve_n > 0 && mx > mn) {
        const float k = (float)curve_n / (mx - mn);
        float u = (d - mn) * k, lo, hi;
        int idx = (int)u;

        if (idx > curve_n - 1)
            idx = curve_n - 1;
        if (idx < 0)
            idx = 0;
        lo = idx ? curve[idx - 1] : 1.0f;
        hi = curve[idx];
        u -= (float)idx;
        return fsm_gain_mb(lo + (hi - lo) * u);
    }
    return fsm_meters_mb(rolloff * (d / mn - 1.0f));
}

/* power pan over FL(-45), FR(45), BR(135), BL(-135) degrees, 0 ahead, plus to the right */
static void pan4(float azimuth, float out[4])
{
    static const int order[4] = {0, 1, 3, 2};       /* FL, FR, BR, BL around the circle; out[] is FL FR BL BR */
    float a = azimuth + (float)(M_PI / 4.0);        /* 0 at FL */
    int seg;
    float t;

    while (a < 0.0f)
        a += (float)(2.0 * M_PI);
    while (a >= (float)(2.0 * M_PI))
        a -= (float)(2.0 * M_PI);
    seg = (int)(a / (float)(M_PI / 2.0));
    if (seg > 3)
        seg = 3;
    t = (a - seg * (float)(M_PI / 2.0)) / (float)(M_PI / 2.0);
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    out[order[seg]] = cosf(t * (float)(M_PI / 2.0));
    out[order[(seg + 1) & 3]] = sinf(t * (float)(M_PI / 2.0));
}

void fsm_3d_compute(const fsm_listener *l, const fsm_3d *b, const float *curve, int curve_n, int mute_at_max,
                    fsm_3d_out *o)
{
    float rel[3], front[3], top[3], right[3], local[3], to_listener[3];
    float d, horiz, spread, pan[4];
    const float rolloff = b->rolloff_factor * l->rolloff_factor;

    o->pitch = 1.0f;
    if (b->mode == 2) {                             /* DS3DMODE_DISABLE: in the listener's head */
        o->att_mb = o->distance_mb = 0.0f;
        o->distance = 0.0f;
        o->speaker[0] = o->speaker[1] = 0.70710678f;
        o->speaker[2] = o->speaker[3] = 0.0f;
        return;
    }
    memcpy(front, l->front, sizeof front);
    memcpy(top, l->top, sizeof top);
    if (!norm3(front))
        front[0] = 0.0f, front[1] = 0.0f, front[2] = 1.0f;
    cross3(top, front, right);                      /* left-handed: +x right, +y up, +z ahead */
    if (!norm3(right)) {
        const float up[3] = {0.0f, 1.0f, 0.0f}, ahead[3] = {0.0f, 0.0f, 1.0f};

        cross3(fabsf(front[1]) < 0.99f ? up : ahead, front, right);
        norm3(right);
    }
    cross3(front, right, top);                      /* square the top to the front */
    if (b->mode == 1) {                             /* head relative: already the listener's frame */
        memcpy(local, b->pos, sizeof local);
        memcpy(rel, b->pos, sizeof rel);
    } else {
        rel[0] = b->pos[0] - l->pos[0];
        rel[1] = b->pos[1] - l->pos[1];
        rel[2] = b->pos[2] - l->pos[2];
        local[0] = dot3(rel, right);
        local[1] = dot3(rel, top);
        local[2] = dot3(rel, front);
    }
    d = len3(rel);
    o->distance = d;
    o->distance_mb = distance_mb(b, rolloff, curve, curve_n, mute_at_max, d);
    o->att_mb = o->distance_mb;

    to_listener[0] = -rel[0], to_listener[1] = -rel[1], to_listener[2] = -rel[2];
    /* the cone: the angle between the sound's facing and the way to the listener */
    if ((b->inside_cone < 360 || b->outside_cone < 360) && norm3(to_listener)) {
        float dir[3] = {b->cone_dir[0], b->cone_dir[1], b->cone_dir[2]};

        if (norm3(dir)) {
            float c = dot3(dir, to_listener), angle, inside = b->inside_cone * 0.5f;
            float outside = b->outside_cone * 0.5f;

            c = c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c;
            angle = acosf(c) * (float)(180.0 / M_PI);
            if (outside < inside)
                outside = inside;
            if (angle >= outside)
                o->att_mb += (float)b->cone_outside_volume;
            else if (angle > inside)
                o->att_mb += (float)b->cone_outside_volume * (angle - inside) / (outside - inside);
        }
    }
    if (o->att_mb < -10000.0f)
        o->att_mb = -10000.0f;

    /* the speakers: power panned by the way to the sound, spread to all four as it nears the listener's head and
     * as it goes above or below */
    pan4(atan2f(local[0], local[2]), pan);
    horiz = sqrtf(local[0] * local[0] + local[2] * local[2]);
    spread = b->min_distance > 0.0f ? d / b->min_distance : 1.0f;      /* 0 at the head, 1 from min distance */
    spread = spread > 1.0f ? 1.0f : spread;
    if (d > 1e-6f)
        spread *= horiz / d;
    for (int k = 0; k < 4; k++)
        o->speaker[k] = sqrtf(spread * pan[k] * pan[k] + (1.0f - spread) * 0.25f);

    /* Doppler: c' = c - v.u with u from the sound to the listener, velocities in meters a second */
    {
        const float factor = b->doppler_factor * l->doppler_factor;
        const float meters = b->distance_factor * l->distance_factor;
        const float c = 343.3f;
        float u[3] = {-rel[0], -rel[1], -rel[2]};

        if (factor > 0.0f && norm3(u)) {
            float vs, vl;

            if (b->mode == 1)
                vs = dot3(b->vel, u), vl = 0.0f;
            else
                vs = dot3(b->vel, u), vl = dot3(l->vel, u);
            vs *= meters * factor;
            vl *= meters * factor;
            vs = vs > c * 0.5f ? c * 0.5f : vs < -c * 0.5f ? -c * 0.5f : vs;
            vl = vl > c * 0.5f ? c * 0.5f : vl < -c * 0.5f ? -c * 0.5f : vl;
            o->pitch = (c - vl) / (c - vs);
        }
    }
}

/* ---- the I3DL2 room ---------------------------------------------------------------------------------------- */

void fsm_i3dl2_default(fsm_i3dl2 *r)
{
    r->room = -1000;
    r->room_hf = -100;
    r->room_rolloff = 0.0f;
    r->decay_time = 1.49f;
    r->decay_hf_ratio = 0.83f;
    r->reflections = -2602;
    r->reflections_delay = 0.007f;
    r->reverb = 200;
    r->reverb_delay = 0.011f;
    r->diffusion = 100.0f;
    r->density = 100.0f;
    r->hf_reference = 5000.0f;
}

#define LINES       8
#define MAX_LINE    4096
#define PRE_MAX     (FSM_RATE / 2)          /* 0.5 s: more than the I3DL2 limits (0.3 s + 0.1 s) */
#define AP_STAGES   4
#define AP_MAX      1024

struct fsm_reverb {
    fsm_i3dl2 p;
    float in_gain, in_lp_a, in_lp;                 /* the room's level and its HF (room_hf) */
    float pre[PRE_MAX];
    int pre_at, refl_taps[4], late_tap;
    float refl_gain, late_gain;
    float ap[AP_STAGES][AP_MAX];
    int ap_len[AP_STAGES], ap_at[AP_STAGES];
    float ap_g;
    float line[LINES][MAX_LINE];
    int len[LINES], at[LINES];
    float g[LINES], damp_a[LINES], damp[LINES];
};

fsm_reverb *fsm_reverb_new(void)
{
    fsm_reverb *r = calloc(1, sizeof *r);
    fsm_i3dl2 p;

    if (r) {
        fsm_i3dl2_default(&p);
        fsm_reverb_set(r, &p);
    }
    return r;
}

void fsm_reverb_free(fsm_reverb *r) { free(r); }

/* the one-pole low pass y += (1 - a)(x - y) whose gain at w (radians a sample) is r (0 < r < 1) */
static float lowpass_for(float r, float w)
{
    const float c = cosf(w), r2 = r * r;
    float p, q, disc;

    if (!(r < 0.9999f))
        return 0.0f;
    if (r < 1e-3f)
        return 0.999f;
    p = 1.0f - r2 * c;
    q = 1.0f - r2;
    disc = p * p - q * q;
    if (disc < 0.0f)
        disc = 0.0f;
    {
        const float a = (p - sqrtf(disc)) / q;

        return a < 0.0f ? 0.0f : a > 0.999f ? 0.999f : a;
    }
}

void fsm_reverb_set(fsm_reverb *r, const fsm_i3dl2 *p)
{
    /* line lengths (samples at 48 kHz) from 29 to 52 ms, mutually prime, scaled 0.5..1 by the density */
    static const int base[LINES] = {1399, 1607, 1801, 1949, 2083, 2269, 2381, 2503};
    static const int ap_base[AP_STAGES] = {241, 347, 461, 563};
    const float density = p->density < 0.0f ? 0.0f : p->density > 100.0f ? 100.0f : p->density;
    const float decay = p->decay_time < 0.1f ? 0.1f : p->decay_time > 20.0f ? 20.0f : p->decay_time;
    const float ratio = p->decay_hf_ratio < 0.1f ? 0.1f : p->decay_hf_ratio > 2.0f ? 2.0f : p->decay_hf_ratio;
    const float hf = p->hf_reference < 20.0f ? 20.0f : p->hf_reference > 20000.0f ? 20000.0f : p->hf_reference;
    const float w = (float)(2.0 * M_PI) * hf / FSM_RATE;
    float energy = 0.0f;
    int pre_refl, pre_late;

    r->p = *p;
    r->in_gain = fsm_mb_gain((float)p->room);
    r->in_lp_a = lowpass_for(fsm_mb_gain((float)p->room_hf), w);
    pre_refl = (int)(p->reflections_delay * FSM_RATE);
    pre_late = pre_refl + (int)(p->reverb_delay * FSM_RATE);
    pre_refl = pre_refl < 1 ? 1 : pre_refl > PRE_MAX - 1 ? PRE_MAX - 1 : pre_refl;
    pre_late = pre_late < 1 ? 1 : pre_late > PRE_MAX - 1 ? PRE_MAX - 1 : pre_late;
    for (int k = 0; k < 4; k++) {           /* four early taps spread over 10 ms from the reflections' delay */
        int t = pre_refl + k * 131;

        r->refl_taps[k] = t > PRE_MAX - 1 ? PRE_MAX - 1 : t;
    }
    r->late_tap = pre_late;
    r->refl_gain = fsm_mb_gain((float)p->reflections) * 0.5f;      /* four taps: 0.5 each is unit power */
    r->ap_g = 0.7f * (p->diffusion < 0.0f ? 0.0f : p->diffusion > 100.0f ? 1.0f : p->diffusion / 100.0f);
    for (int k = 0; k < AP_STAGES; k++) {
        r->ap_len[k] = ap_base[k];
        if (r->ap_at[k] >= r->ap_len[k])
            r->ap_at[k] = 0;
    }
    for (int k = 0; k < LINES; k++) {
        const int n = (int)(base[k] * (0.5f + 0.5f * density / 100.0f));
        const float g = powf(10.0f, -3.0f * n / (decay * FSM_RATE));
        const float g_hf = powf(10.0f, -3.0f * n / (decay * ratio * FSM_RATE));

        r->len[k] = n < 16 ? 16 : n > MAX_LINE ? MAX_LINE : n;
        if (r->at[k] >= r->len[k])
            r->at[k] = 0;
        r->g[k] = g;
        r->damp_a[k] = g_hf < g ? lowpass_for(g_hf / g, w) : 0.0f;
        energy += g * g;
    }
    energy /= LINES;
    /* each line's tail holds 1 / (1 - g^2) of the energy it is given: scale the late part to the I3DL2 level */
    r->late_gain = fsm_mb_gain((float)p->reverb) * sqrtf(1.0f - (energy < 0.999f ? energy : 0.999f)) *
                   (1.0f / sqrtf((float)LINES / 2.0f));
}

/* [fh-native] 2026-12-01 a decaying tail goes to zero instead of into denormals: win3 run a (fh.exe under Wine, 20 fps)
 * logged peaks of -741 then -885 dBFS once the voices stopped, and denormal arithmetic is slow on every x86 FPU mode.
 * 1e-20 is -400 dBFS, far below anything audible or any 32-bit output. */
static inline float flush_tiny(float v)
{
    return fabsf(v) < 1e-20f ? 0.0f : v;
}

void fsm_reverb_process(fsm_reverb *r, const float *in, float *left, float *right, int n)
{
    for (int i = 0; i < n; i++) {
        float x = in[i] * r->in_gain, e_l, e_r, late, sum, outs[LINES];

        r->in_lp = flush_tiny(r->in_lp + (1.0f - r->in_lp_a) * (x - r->in_lp));
        x = r->in_lp;
        r->pre[r->pre_at] = x;
#define PRE(tap) r->pre[(r->pre_at - (tap) + PRE_MAX) % PRE_MAX]
        e_l = (PRE(r->refl_taps[0]) - PRE(r->refl_taps[2])) * r->refl_gain;
        e_r = (PRE(r->refl_taps[1]) - PRE(r->refl_taps[3])) * r->refl_gain;
        late = PRE(r->late_tap);
#undef PRE
        r->pre_at = (r->pre_at + 1) % PRE_MAX;
        for (int k = 0; k < AP_STAGES; k++) {      /* diffusion: Schroeder all-passes */
            float *buf = r->ap[k];
            const float delayed = buf[r->ap_at[k]];
            const float v = flush_tiny(late + r->ap_g * delayed);

            buf[r->ap_at[k]] = v;
            late = delayed - r->ap_g * v;
            r->ap_at[k] = (r->ap_at[k] + 1) % r->ap_len[k];
        }
        sum = 0.0f;
        for (int k = 0; k < LINES; k++) {
            float y = r->line[k][r->at[k]];

            r->damp[k] = flush_tiny(r->damp[k] + (1.0f - r->damp_a[k]) * (y - r->damp[k]));
            outs[k] = r->damp[k] * r->g[k];
            sum += outs[k];
        }
        sum *= 2.0f / LINES;                         /* Householder feedback: y - 2/N sum */
        {
            float l = 0.0f, rr = 0.0f;

            for (int k = 0; k < LINES; k++) {
                r->line[k][r->at[k]] = flush_tiny(outs[k] - sum + late);
                r->at[k] = (r->at[k] + 1) % r->len[k];
                if (k & 1)
                    rr += outs[k];
                else
                    l += outs[k];
            }
            left[i] += e_l + l * r->late_gain;
            right[i] += e_r + rr * r->late_gain;
        }
    }
}
