/* [fh-native] 2026-12-01: the native sound mixer's game-neutral core (fh_sound_mix.c).
 *
 * No guest memory and no DirectSound here: a source reads host bytes it is given, the 3D math takes plain numbers,
 * and the reverb takes the I3DL2 values. fh_sound.c answers the game's DirectSound calls with these. Tested offline by
 * fh/tests/fh_sound_mix_test.c. */
#pragma once
#include <stdint.h>

#define FSM_RATE        48000           /* the mix's rate, the Xbox's own */
#define FSM_BLOCK       256             /* frames a mix step makes */
#define FSM_MAX_CH      6               /* channels a source may have */
#define FSM_TAG_PCM     0x0001u
#define FSM_TAG_XADPCM  0x0069u         /* Xbox ADPCM: 36 bytes a channel make 64 frames */
#define FSM_ADPCM_BYTES 36u
#define FSM_ADPCM_FRAMES 64u

typedef struct fsm_format {
    uint16_t tag, channels, bits, block_align;
    uint32_t rate;
} fsm_format;

int fsm_format_ok(const fsm_format *f);
uint32_t fsm_frames_of(const fsm_format *f, uint32_t bytes);
uint32_t fsm_bytes_of(const fsm_format *f, uint32_t frames);
void fsm_adpcm_block(const uint8_t *block, int channels, int16_t out[2][FSM_ADPCM_FRAMES]);

/* hundredths of a dB to a gain and back, as DirectSound counts: -10000 or less is silence */
float fsm_mb_gain(float mb);
float fsm_gain_mb(float gain);

/* One playing sound: a span of bytes (the play region) in a format, an optional loop inside it, a position. */
typedef struct fsm_source {
    const uint8_t *data;                /* the play region's first byte (host) */
    fsm_format fmt;
    uint32_t frames;                    /* frames in the play region */
    uint32_t loop_start, loop_frames;   /* in frames from the region's start; 0 frames: to its end */
    int looping;
    double pos;                         /* frames from the region's start */
    int32_t cached_block;
    int16_t cache[2][FSM_ADPCM_FRAMES];
} fsm_source;

void fsm_source_reset_cache(fsm_source *s);
/* n frames at `step` source frames an output frame, planar into out[channel][0..n), each channel's samples added to
 * nothing (they are written). Returns the frames made; fewer than n when a sound that doesn't loop ended (the rest
 * are zeros). */
int fsm_source_render(fsm_source *s, double step, float out[FSM_MAX_CH][FSM_BLOCK], int n);

/* DS3DLISTENER and DS3DBUFFER (after dwSize), field for field as the game passes them */
typedef struct fsm_listener {
    float pos[3], vel[3], front[3], top[3];
    float distance_factor, rolloff_factor, doppler_factor;
} fsm_listener;

typedef struct fsm_3d {
    float pos[3], vel[3];
    uint32_t inside_cone, outside_cone;
    float cone_dir[3];
    int32_t cone_outside_volume;
    float min_distance, max_distance;
    uint32_t mode;                      /* 0 normal, 1 head relative, 2 off */
    float distance_factor, rolloff_factor, doppler_factor;
} fsm_3d;

typedef struct fsm_3d_out {
    float att_mb;                       /* distance and cone, hundredths of a dB (<= 0) */
    float distance_mb;                  /* the distance part alone, for the room's rolloff */
    float speaker[4];                   /* FL, FR, BL, BR, power summing to 1 */
    float pitch;                        /* Doppler */
    float distance;
} fsm_3d_out;

void fsm_listener_default(fsm_listener *l);
void fsm_3d_default(fsm_3d *b);
void fsm_3d_compute(const fsm_listener *l, const fsm_3d *b, const float *curve, int curve_n, int mute_at_max,
                    fsm_3d_out *out);
/* MetersToVolume: 0 below 0 m, else -2000 log10(1 + m) */
float fsm_meters_mb(float meters);

/* I3DL2 listener (the room): DSI3DL2LISTENER as the game passes it */
typedef struct fsm_i3dl2 {
    int32_t room, room_hf;
    float room_rolloff, decay_time, decay_hf_ratio;
    int32_t reflections;
    float reflections_delay;
    int32_t reverb;
    float reverb_delay, diffusion, density, hf_reference;
} fsm_i3dl2;

void fsm_i3dl2_default(fsm_i3dl2 *r);   /* the XDK's own default, read from the game at 0x00250A08 */
typedef struct fsm_reverb fsm_reverb;
fsm_reverb *fsm_reverb_new(void);
void fsm_reverb_free(fsm_reverb *r);
void fsm_reverb_set(fsm_reverb *r, const fsm_i3dl2 *p);
/* the room's sound from a mono send, added into left and right */
void fsm_reverb_process(fsm_reverb *r, const float *in, float *left, float *right, int n);
