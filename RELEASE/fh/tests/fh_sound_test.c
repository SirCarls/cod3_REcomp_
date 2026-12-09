/* [fh-native] 2026-12-01: offline tests of the native sound mixer (src/fh_sound_mix.c) and of the game's DirectSound
 * calls on it (src/fh_sound.c, included here with a fake guest memory and no device).
 *
 * Build and run (Linux or Windows, any C11 compiler):
 *   cc -std=c11 -O1 -I<xboxrecomp>/templates/runtime -Isrc tests/fh_sound_test.c -lm -lpthread
 * Prints each check and exits 1 if any fails. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "../src/fh_sound_mix.c"     /* its tables too, for the encoder */

/* ---- the fake guest ---------------------------------------------------------------------------------------- */
ptrdiff_t g_xbox_mem_offset;
static uint8_t *arena;
static uint32_t arena_used = 0x10000;
#define ARENA_BYTES (64u << 20)

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment)
{
    uint32_t at = (arena_used + alignment - 1) & ~(alignment - 1);

    if (at + size > ARENA_BYTES)
        return 0;
    arena_used = at + size;
    return at;
}

static const char *env_or(const char *env) { return env ? getenv(env) : NULL; }
int fh_setting_bool(const char *key, const char *env, int fallback)
{
    const char *v = env_or(env);

    (void)key;
    return v && v[0] ? v[0] != '0' : fallback;
}
double fh_setting_number(const char *key, const char *env, double fallback)
{
    const char *v = env_or(env);

    (void)key;
    return v && v[0] ? atof(v) : fallback;
}
unsigned fh_settings_generation(void) { return 1; }

#undef FH_HAVE_SDL3
#define FH_HAVE_SDL3 0
#include "../src/fh_sound.c"

static int failures;
#define CHECK(cond, ...) do { int ok_ = (cond); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); \
                              printf("\n"); if (!ok_) failures++; } while (0)

/* ---- an IMA ADPCM encoder in the Xbox's layout, to test the decoder by its round trip --------------------- */
static void encode_block(const int16_t *pcm, uint8_t *out)  /* mono: 64 frames -> 36 bytes */
{
    static int index = 20;          /* carried from block to block, as an encoder does */
    int predictor = pcm[0];

    memset(out, 0, 36);
    out[0] = (uint8_t)(predictor & 255);
    out[1] = (uint8_t)((predictor >> 8) & 255);
    out[2] = (uint8_t)index;
    for (int n = 1; n < 64; n++) {
        const int k = n - 1, step = step_table[index];
        int diff = pcm[n] - predictor, nibble = 0, vpdiff = step >> 3;

        if (diff < 0)
            nibble = 8, diff = -diff;
        if (diff >= step)
            nibble |= 4, diff -= step, vpdiff += step;
        if (diff >= step >> 1)
            nibble |= 2, diff -= step >> 1, vpdiff += step >> 1;
        if (diff >= step >> 2)
            nibble |= 1, vpdiff += step >> 2;
        predictor += nibble & 8 ? -vpdiff : vpdiff;
        predictor = predictor < -32768 ? -32768 : predictor > 32767 ? 32767 : predictor;
        index += index_table[nibble];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        out[4 + 4 * (k / 8) + (k % 8) / 2] |= (uint8_t)(k % 2 ? nibble << 4 : nibble);
    }
}

static void test_core(void)
{
    /* decibels */
    CHECK(fabsf(fsm_mb_gain(-600) - 0.501187f) < 1e-4f, "600 mB of headroom is a gain of 0.501");
    CHECK(fsm_mb_gain(-10000) == 0.0f, "-10000 mB is silence");
    CHECK(fabsf(fsm_gain_mb(0.5f) + 602.06f) < 0.1f, "LinearToVolume(0.5) = -602 mB");
    CHECK(fabsf(fsm_meters_mb(9.0f) + 2000.0f) < 0.5f, "MetersToVolume(9) = -2000 mB");

    /* ADPCM round trip */
    {
        int16_t pcm[64 * 50], out[2][64];
        uint8_t block[36];
        double err = 0.0, sig = 0.0;

        for (int i = 0; i < 64 * 50; i++)
            pcm[i] = (int16_t)(12000.0 * sin(2.0 * M_PI * 440.0 * i / 22050.0));
        for (int b = 0; b < 50; b++) {
            encode_block(pcm + 64 * b, block);
            fsm_adpcm_block(block, 1, out);
            for (int i = 0; i < 64; i++) {
                const double d = out[0][i] - pcm[64 * b + i];

                err += d * d;
                sig += (double)pcm[64 * b + i] * pcm[64 * b + i];
            }
        }
        CHECK(10.0 * log10(sig / err) > 25.0, "Xbox ADPCM decodes a 440 Hz tone at %.1f dB SNR",
              10.0 * log10(sig / err));
    }
    {
        fsm_format f = {FSM_TAG_XADPCM, 2, 4, 72, 22050};

        CHECK(fsm_frames_of(&f, 72 * 10) == 640 && fsm_bytes_of(&f, 640) == 720, "ADPCM bytes and frames agree");
    }

    /* a source: its length at a rate, and its loop */
    {
        static int16_t pcm[24000];
        static float out[FSM_MAX_CH][FSM_BLOCK];
        fsm_source s;
        long made = 0;
        int n;

        for (int i = 0; i < 24000; i++)
            pcm[i] = (int16_t)(i & 0x3FFF);
        memset(&s, 0, sizeof s);
        s.data = (const uint8_t *)pcm;
        s.fmt = (fsm_format){FSM_TAG_PCM, 1, 16, 2, 24000};
        s.frames = 24000;
        fsm_source_reset_cache(&s);
        while ((n = fsm_source_render(&s, 0.5, out, FSM_BLOCK)) == FSM_BLOCK)
            made += n;
        made += n;
        CHECK(made == 48000, "1 s at 24 kHz plays 48000 frames at 48 kHz (%ld)", made);

        memset(&s, 0, sizeof s);
        s.data = (const uint8_t *)pcm;
        s.fmt = (fsm_format){FSM_TAG_PCM, 1, 16, 2, 24000};
        s.frames = 24000;
        s.looping = 1;
        s.loop_start = 1000;
        s.loop_frames = 500;
        fsm_source_reset_cache(&s);
        made = 0;
        for (int k = 0; k < 1000; k++)
            made += fsm_source_render(&s, 1.0, out, FSM_BLOCK);
        CHECK(made == 1000 * FSM_BLOCK && s.pos >= 1000.0 && s.pos < 1500.0,
              "a looping sound stays in its loop (at %.0f after %ld frames)", s.pos, made);
    }

    /* 3D */
    {
        fsm_listener l;
        fsm_3d b;
        fsm_3d_out o;
        const float curve[4] = {0.5f, 0.25f, 0.1f, 0.0f};

        fsm_listener_default(&l);
        fsm_3d_default(&b);
        b.pos[2] = 10.0f;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(fabsf(o.att_mb + 2000.0f) < 0.5f, "10 m ahead (min 1) is -2000 mB (%.1f)", o.att_mb);
        CHECK(fabsf(o.speaker[0] - 0.7071f) < 1e-3f && fabsf(o.speaker[1] - 0.7071f) < 1e-3f && o.speaker[2] < 1e-3f,
              "ahead: the front pair, equal (%.3f %.3f %.3f %.3f)", o.speaker[0], o.speaker[1], o.speaker[2],
              o.speaker[3]);
        b.pos[2] = 0.0f, b.pos[0] = 5.0f;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(o.speaker[1] > 0.7f && o.speaker[3] > 0.7f && o.speaker[0] < 1e-3f,
              "to the right (+x): front and back right");
        b.pos[0] = 0.0f, b.pos[2] = -5.0f;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(o.speaker[2] > 0.7f && o.speaker[3] > 0.7f, "behind: the back pair");
        /* the listener turned to face +x: a sound at +x is ahead */
        l.front[0] = 1.0f, l.front[2] = 0.0f;
        b.pos[0] = 5.0f, b.pos[2] = 0.0f;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(fabsf(o.speaker[0] - o.speaker[1]) < 1e-3f && o.speaker[2] < 1e-3f, "a turned listener hears it ahead");
        fsm_listener_default(&l);
        /* the rolloff curve: min 1, max 9, 4 points at 3, 5, 7, 9; at 2 m halfway from 1.0 to 0.5 */
        b.pos[0] = 0.0f, b.pos[2] = 2.0f;
        b.max_distance = 9.0f;
        fsm_3d_compute(&l, &b, curve, 4, 0, &o);
        CHECK(fabsf(o.att_mb - fsm_gain_mb(0.75f)) < 1.0f, "the curve: 0.75 at 2 m (%.1f mB)", o.att_mb);
        b.pos[2] = 20.0f;
        fsm_3d_compute(&l, &b, NULL, 0, 1, &o);
        CHECK(o.att_mb <= -10000.0f, "past the max distance, muted when asked");
        /* the cone: facing away, outside volume */
        b.pos[2] = 5.0f;
        b.max_distance = 1e9f;
        b.inside_cone = 90, b.outside_cone = 180, b.cone_outside_volume = -3000;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(fabsf(o.att_mb - (fsm_meters_mb(4.0f) - 3000.0f)) < 1.0f, "a sound facing away is at its outside "
              "volume");
        /* Doppler: a sound coming at 34.33 m/s */
        fsm_3d_default(&b);
        b.pos[2] = 10.0f, b.vel[2] = -34.33f;
        fsm_3d_compute(&l, &b, NULL, 0, 0, &o);
        CHECK(fabsf(o.pitch - 343.3f / (343.3f - 34.33f)) < 1e-3f, "Doppler: coming at 10%% of sound, %.4f", o.pitch);
    }

    /* the room: stable, and its tail falls 60 dB in about the decay time */
    {
        fsm_reverb *r = fsm_reverb_new();
        fsm_i3dl2 p;
        static float in[FSM_RATE * 3], l[FSM_RATE * 3], rr[FSM_RATE * 3];
        double e_early = 0.0, e_late = 0.0;

        fsm_i3dl2_default(&p);
        p.room = 0;
        fsm_reverb_set(r, &p);
        in[0] = 1.0f;
        fsm_reverb_process(r, in, l, rr, FSM_RATE * 3);
        for (int i = (int)(0.05 * FSM_RATE); i < (int)(0.15 * FSM_RATE); i++)
            e_early += (double)l[i] * l[i] + (double)rr[i] * rr[i];
        for (int i = (int)(1.49 * FSM_RATE); i < (int)(1.59 * FSM_RATE); i++)
            e_late += (double)l[i] * l[i] + (double)rr[i] * rr[i];
        {
            const double drop = 10.0 * log10(e_early / (e_late > 1e-30 ? e_late : 1e-30));

            CHECK(drop > 45.0 && drop < 75.0, "the generic room falls %.1f dB over its 1.49 s decay (60 wanted)", drop);
        }
        p.density = 0.0f, p.diffusion = 0.0f, p.decay_time = 20.0f, p.decay_hf_ratio = 2.0f;
        fsm_reverb_set(r, &p);
        memset(l, 0, sizeof l), memset(rr, 0, sizeof rr);
        for (int i = 0; i < FSM_RATE * 3; i++)
            in[i] = (float)((i * 7919) % 2001 - 1000) / 1000.0f;
        fsm_reverb_process(r, in, l, rr, FSM_RATE * 3);
        {
            float peak = 0.0f;

            for (int i = 0; i < FSM_RATE * 3; i++)
                peak = fabsf(l[i]) > peak ? fabsf(l[i]) : peak;
            CHECK(isfinite(peak) && peak < 100.0f, "the longest room stays bounded (peak %.2f)", peak);
        }
        /* [fh-native] 2026-12-01 the generic room's tail in a minute of silence ends at zero, never in denormals */
        fsm_i3dl2_default(&p);
        p.room = 0;
        fsm_reverb_set(r, &p);
        memset(in, 0, sizeof in);
        in[0] = 1.0f;
        for (int s = 0; s < 20; s++) {
            memset(l, 0, sizeof l), memset(rr, 0, sizeof rr);
            fsm_reverb_process(r, in, l, rr, FSM_RATE * 3);
            in[0] = 0.0f;
        }
        {
            int tiny = 0;

            for (int i = 0; i < FSM_RATE * 3; i++)
                tiny += (l[i] != 0.0f && fabsf(l[i]) < 1e-30f) + (rr[i] != 0.0f && fabsf(rr[i]) < 1e-30f);
            CHECK(tiny == 0, "a minute of silence leaves no denormal output (%d tiny samples)", tiny);
        }
        fsm_reverb_free(r);
    }
}

/* ---- the game's calls ---------------------------------------------------------------------------------------- */
static uint32_t galloc(uint32_t n) { return xbox_HeapAlloc(n, 16); }

static double rms_of(const float *s, int frames)
{
    double e = 0.0;

    for (int i = 0; i < frames * 2; i++)
        e += (double)s[i] * s[i];
    return sqrt(e / (frames * 2));
}

static void test_calls(void)
{
    static float out[FSM_RATE * 2 * 2];
    const uint32_t ds = galloc(64), desc = galloc(0x18), wfx = galloc(20), bank = galloc(48000 * 2 + 64);
    const uint32_t out_buf = galloc(4), status = galloc(4), play = galloc(4), write = galloc(4);
    const uint32_t bins = galloc(8), pairs = galloc(16), params = galloc(4 * 19);
    uint32_t buf = 0, buf3d, st;

    (void)ds;
    /* a 1 s 1 kHz tone at 24 kHz, mono 16-bit, full scale */
    for (int i = 0; i < 24000; i++)
        ((int16_t *)(uintptr_t)XBOX_PTR(bank))[i] = (int16_t)(32767.0 * sin(2.0 * M_PI * 1000.0 * i / 24000.0));
    MEM16(wfx) = 1, MEM16(wfx + 2) = 1, MEM32(wfx + 4) = 24000, MEM32(wfx + 8) = 48000;
    MEM16(wfx + 12) = 2, MEM16(wfx + 14) = 16;
    memset((void *)(uintptr_t)XBOX_PTR(desc), 0, 0x18);
    MEM32(desc) = 0x18, MEM32(desc + DESC_FORMAT) = wfx;
    CHECK(fh_sound_create_buffer(ds, desc, out_buf) == 0 && (buf = MEM32(out_buf)) != 0, "CreateSoundBuffer");
    fh_sound_set_buffer_data(buf, bank, 48000);
    fh_sound_set_format(buf, wfx);
    fh_sound_set_play_region(buf, 24000, 24000);       /* the second half: 0.5 s */
    fh_sound_set_loop_region(buf, 0, 24000);
    fh_sound_set_position(buf, 0);
    fh_sound_play(buf, 0);
    fh_sound_get_status(buf, status);
    CHECK(MEM32(status) == DSBSTATUS_PLAYING, "it plays");
    lock();
    mix_frames(out, 12000);                            /* 0.25 s */
    unlock();
    fh_sound_get_position(buf, play, write);
    CHECK(MEM32(play) == 12000, "a quarter second in: byte 12000 of the play region (%u)", MEM32(play));
    {
        /* mono to FL and FR at 0 mB, -600 mB headroom: each side 0.501 of a full sine (rms 0.3544) */
        const double r = rms_of(out + 2 * 1024, 8000);

        CHECK(fabs(r - 0.3544) < 0.01, "a 2D sound's level with the 600 mB headroom: rms %.4f", r);
    }
    lock();
    mix_frames(out, 12000);
    mix_frames(out, 256);
    unlock();
    fh_sound_get_status(buf, status);
    CHECK(MEM32(status) == 0, "after 0.5 s the sound has ended");

    /* looping: still playing after 2 s; then StopEx RELEASEWAVEFORM lets it end */
    fh_sound_set_position(buf, 0);
    fh_sound_play(buf, DSBPLAY_LOOPING);
    lock();
    mix_frames(out, FSM_RATE);
    mix_frames(out, FSM_RATE);
    unlock();
    fh_sound_get_status(buf, status);
    st = MEM32(status);
    CHECK(st == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING), "a looping sound plays on (status %u)", st);
    fh_sound_stop_ex(buf, DSBSTOPEX_RELEASEWAVEFORM);
    lock();
    mix_frames(out, FSM_RATE);
    unlock();
    fh_sound_get_status(buf, status);
    CHECK(MEM32(status) == 0, "StopEx(release waveform) plays it out and it ends");

    /* pan by mix bin volumes (as the game's 0x0016371E): right at LinearToVolume(0) leaves the left only */
    MEM32(bins) = 2, MEM32(bins + 4) = pairs;
    MEM32(pairs) = 0, MEM32(pairs + 4) = 0;
    MEM32(pairs + 8) = 1, MEM32(pairs + 12) = (uint32_t)-10000;
    fh_sound_set_mix_bin_volumes(buf, bins);
    fh_sound_set_headroom(buf, 0);
    fh_sound_set_position(buf, 0);
    fh_sound_play(buf, DSBPLAY_LOOPING);
    lock();
    mix_frames(out, 4096);
    unlock();
    {
        double l = 0.0, r = 0.0;

        for (int i = 1024; i < 4096; i++)
            l += (double)out[2 * i] * out[2 * i], r += (double)out[2 * i + 1] * out[2 * i + 1];
        CHECK(r == 0.0 && sqrt(l / 3072) > 0.69, "panned hard left: left only (rms %.3f)", sqrt(l / 3072));
    }
    fh_sound_stop(buf);

    /* a 3D sound 10 m to the right: -2000 mB, right only (stereo of FR and BR) */
    MEM32(desc + DESC_FLAGS) = DSBCAPS_CTRL3D;
    fh_sound_create_buffer(ds, desc, out_buf);
    buf3d = MEM32(out_buf);
    fh_sound_set_buffer_data(buf3d, bank, 48000);
    fh_sound_set_format(buf3d, wfx);
    memset((void *)(uintptr_t)XBOX_PTR(params), 0, 4 * 19);
    {
        fsm_3d p;
        uint32_t w[18];

        fsm_3d_default(&p);
        p.pos[0] = 10.0f;
        memcpy(w, p.pos, 12), memcpy(w + 3, p.vel, 12), w[6] = p.inside_cone, w[7] = p.outside_cone;
        memcpy(w + 8, p.cone_dir, 12), w[11] = 0, memcpy(w + 12, &p.min_distance, 4);
        memcpy(w + 13, &p.max_distance, 4), w[14] = 0, memcpy(w + 15, &p.distance_factor, 4);
        memcpy(w + 16, &p.rolloff_factor, 4), memcpy(w + 17, &p.doppler_factor, 4);
        for (int i = 0; i < 18; i++)
            MEM32(params + 4 + 4 * i) = w[i];
    }
    fh_sound_set_all_parameters(buf3d, params, 0);
    MEM32(params) = (uint32_t)-10000;                   /* the room off, to see the direct path alone */
    for (int i = 1; i < 12; i++)
        MEM32(params + 4 * i) = 0;
    fh_sound_set_i3dl2_listener(params, 0);
    fh_sound_set_headroom(buf3d, 0);
    fh_sound_play(buf3d, DSBPLAY_LOOPING);
    lock();
    mix_frames(out, 8192);
    unlock();
    {
        double l = 0.0, r = 0.0;

        for (int i = 2048; i < 8192; i++)
            l += (double)out[2 * i] * out[2 * i], r += (double)out[2 * i + 1] * out[2 * i + 1];
        l = sqrt(l / 6144), r = sqrt(r / 6144);
        /* right: FR 0.707 + 0.707 * BR 0.707 = 1.207 of the -20 dB sine (0.0707 rms) */
        CHECK(l < 1e-4 && fabs(r - 0.0707 * 1.2071) < 0.004, "3D at 10 m right: left %.4f right %.4f", l, r);
    }
    fh_sound_release(buf3d);
    fh_sound_release(buf);
    CHECK(find(buf) == NULL, "Release frees the buffer");
}

int main(void)
{
    arena = calloc(1, ARENA_BYTES);
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)arena;
    test_core();
    test_calls();
    printf("%s: %d failed\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
