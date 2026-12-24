/* [acct2-bro] Big Red One port: DirectSound buffers and the mixer, native.
 *
 * The game's sound effects are DirectSound buffers: DirectSoundCreateBuffer, then SetFormat / SetBufferData to
 * point the buffer at sound data the game keeps itself (PCM or Xbox ADPCM), then Play / PlayEx with or without
 * looping, Stop / StopEx, GetStatus, SetVolume, SetFrequency, SetCurrentPosition and the play and loop regions.
 * On the Xbox the library hands all of that to the APU; here every one of those functions is a stand-in
 * (config/stand_in_functions.tsv) that calls this file, and the buffers are voices of a small software mixer.
 *
 * - A buffer is a 0x20-byte block in guest memory ("BROS", its voice number), so the game's pointer is real.
 * - The voices read the game's own sound data while they play, so a buffer the game keeps writing into (the
 *   movies' sound) plays what it writes.
 * - Streams (bro_media.c) hand their packets here as they are queued; those are decoded at once into a ring.
 * - Output is SDL3 when the build has it (the SDL CoD3's SDK builds): 48 kHz stereo, float, mixed on SDL's audio
 *   thread under the mixer's own lock. Without SDL3, or when no device opens, DirectSoundDoWork moves the voices on by the time that has passed, so
 *   GetStatus still says when a sound has ended.
 * - [rexglue-native-broaudio] 2026-11-17 With SDL3, a small thread watches the output (watch()): while no device is
 *   open it moves the voices on by the clock and tries the default playback device again every 2 s (every 5 s after
 *   the first 30 s), so the sound starts when an output appears (a sound server that starts after the game, no
 *   output yet, a device plugged in later) without the game calling its sound code; a device that took no sound for
 *   2 s, or that SDL says went away, is closed and tried again the same way. Nothing changes while a device works.
 *   [rexglue-native-broaudio] 2026-11-17 (main 07:38, 09:05) After 5 minutes without a device the tries slow to every
 *   30 s. SDL's audio is started again (on the main thread, which it stalls for 20-30 ms) only when that can find
 *   something new: on Linux when a sound server's socket appears (sock_watch); else every 5th failed try where no
 *   socket can be watched, and after this session's device went away. Windows: never at the start (WASAPI only).
 * - BRO_SOUND_MUTE=1 sends silence to the device (test runs); BRO_SOUND_WAV=<file> also writes the mix to a WAV
 *   file, so a test can check that something played; BRO_SOUND_TRACE=1 logs the first few hundred buffer calls.
 * - A voice's level is its volume times its headroom (SetHeadroom; a new buffer starts at 600, 6 dB, taken to be
 *   the library's default: the game only sets it on a few buffers). A voice the game places in 3D
 *   (SetAllParameters, SetMode) is also turned down with distance (min distance / distance, as DirectSound does,
 *   no quieter past the max distance) and panned left and right from the listener (IDirectSound_SetPosition and
 *   SetOrientation). The mix goes through a soft limiter above 0.8 so many loud voices do not clip.
 * Not yet: mix bins (only logged), cones, Doppler, reverb and envelopes.
 *
 * [waw-decomp/bro1] 2026-12-01 the gain chain brought to the console's (proof/AUDIO-GAIN.md, PROOF-audio-gain.md).
 * Each fix has a switch, read once at start(), so one build can compare them; the defaults are the fixes:
 * - BRO_SOUND_STREAM_3D (1): 3D streams are placed like 3D buffers (IDirectSoundStream_SetAllParameters, SetMode,
 *   SetRolloffCurve), so they fade with distance and pan. 0: every stream in both speakers at full level, as before.
 * - BRO_SOUND_ROLLOFF_CURVE (1): a voice with a rolloff curve (SetRolloffCurve, buffers and streams) fades by it:
 *   linear between its points over min..max distance, its first point inside the min distance, its last past the
 *   max (the game's last point is 0: silent). A voice without one keeps min / distance. 0: min / distance always.
 * - BRO_SOUND_LIMITER (clip): nothing below full scale; above it a hard clip at 1.0, as the console's output
 *   saturates. "peak": a per-chunk peak limiter (the chunk is its lookahead) with a hard clip behind it. "old": the
 *   tanh above 0.8 of before.
 * - BRO_SOUND_RESAMPLE (linear): a voice read between its frames by linear interpolation. "nearest": as before.
 * - BRO_SOUND_MIXBINS (0): 1 makes the mix bins (SetMixBins, the streams' SetMixBins and SetMixBinVolumes) a level
 *   mask per side; 0: kept but not used, as before. Off until the console's bin headroom is measured.
 * - Every second of output one "[sound] mix second" line (peak, pre-limit peak, RMS, samples over 0.8 and 1.0, the
 *   3D voices near, mid and past their max distance, 3D streams, 2D voices), and a summary at exit. */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdatomic.h>              /* [waw-decomp/bro1] 2026-12-08 surround: the Speakers choice (bro_sound_reload) */

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* xbox_HeapAlloc */
#include "bro_sound.h"
#include "bro_settings.h"         /* [waw-decomp/bro1] sound.*_volume */
#include "bro_path.h"             /* BRO_SOUND_WAV: a UTF-8 path [waw-decomp/bro1] 2026-12-07 */
#include "bro_viewstate.h"        /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */
#include "bro_debug.h"            /* [waw-decomp/bro1] 2026-12-07 the stall watchdog's notes */

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

#define S_OK                0x00000000u
#define E_OUTOFMEMORY       0x8007000Eu
#define E_INVALIDARG        0x80070057u

#define BUFFER_MAGIC        0x534F5242u     /* "BROS" in guest memory */
#define BUFFER_BYTES        0x20u
#define MAX_VOICES          512
#define MAX_STREAMS         32
#define OUTPUT_RATE         48000
#define STREAM_RING_FRAMES  (OUTPUT_RATE * 4)     /* a stream's first ring, frames at its own rate */
#define STREAM_RING_MOST    (OUTPUT_RATE * 64)    /* how far it grows: the game queues two 5.5 s movie packets */

#define DSBPLAY_LOOPING     0x00000001u
#define DSBSTATUS_PLAYING   0x00000001u
#define DSBSTATUS_PAUSED    0x00000002u
#define DSBSTATUS_LOOPING   0x00000004u
#define DSBSTOPEX_RELEASEWAVEFORM 0x00000002u

#define DS3DMODE_NORMAL         0u
#define DS3DMODE_HEADRELATIVE   1u
#define DS3DMODE_DISABLE        2u
#define NOT_PLACED              -1          /* a voice the game never put in 3D */
#define DEFAULT_HEADROOM        600u        /* hundredths of a decibel */
/* [waw-decomp/bro1] 2026-12-01 the console library's voice start (BRO's own copy: 0x003C8C12, G/recomp_0171.c:28959,
 * stores the creation flags at +8, then headroom +0x20): 0 for a voice with any of these flags (3D, mix-in, effect-in
 * kinds), DEFAULT_HEADROOM for every other one; SetHeadroom changes it later */
#define HEADROOM_ZERO_FLAGS_A   0x00182000u
#define HEADROOM_ZERO_FLAGS_B   0x00200010u
#define LIMIT_KNEE              0.8f
/* [waw-decomp/bro1] 2026-12-01 */
#define MAX_CURVE_POINTS        64          /* a rolloff curve's points kept (the game's has 11) */
#define MAX_BINS                8           /* a voice's mix bins kept (DSMIXBINS; the game's most is 7) */
#define BIN_FRONT_LEFT          0u          /* the XDK's DSMIXBIN_* numbers */
#define BIN_FRONT_RIGHT         1u
#define BIN_CENTER              2u
#define BIN_BACK_LEFT           4u
#define BIN_BACK_RIGHT          5u
#define BIN_XTLK_FRONT_LEFT     6u
#define BIN_XTLK_FRONT_RIGHT    7u
#define BIN_XTLK_BACK_LEFT      8u
#define BIN_XTLK_BACK_RIGHT     9u
#define CENTER_FOLD             0.70710678f /* -3 dB to each side */
#define ZONE_NEAR               0           /* a 3D voice inside its min distance */
#define ZONE_MID                1           /* between its min and max distance */
#define ZONE_FAR                2           /* past its max distance */
#define LIMITER_CLIP            0
#define LIMITER_PEAK            1
#define LIMITER_OLD             2
#define LIMIT_RELEASE_FRAMES    (OUTPUT_RATE / 12)  /* the peak limiter's gain back to 1 in about 80 ms */
#define REPORT_FRAMES           (OUTPUT_RATE * 10)
#define MAX_REPORTS             30
#define MAX_TRACE               400

#define WAVE_FORMAT_PCM         0x0001u
#define WAVE_FORMAT_XBOX_ADPCM  0x0069u
#define ADPCM_BLOCK_BYTES       36u     /* a channel's share of a block */
#define ADPCM_BLOCK_FRAMES      64u

struct format {
    uint16_t tag, channels, block_align, bits;
    uint32_t rate;
};

/* [waw-decomp/bro1] 2026-12-01 where a 3D voice is and what that makes its two speaker gains, for buffers and
 * streams alike (was in struct voice) */
struct spot {
    int mode;                               /* DS3DMODE_*, or NOT_PLACED */
    float where[3], min_distance, max_distance;
    float left, right;                      /* distance and pan, from place() */
    float corner[4];                        /* [waw-decomp/bro1] 2026-12-08 surround: FL FR BL BR gains for 5.1 / 7.1, from place() */
    int zone;                               /* ZONE_*, from place(), for the counters */
    uint32_t curve_points;                  /* SetRolloffCurve: 0 none */
    float curve[MAX_CURVE_POINTS];
};

/* [waw-decomp/bro1] 2026-12-01 a voice's mix bins: SetMixBins routes it, SetMixBinVolumes changes their volumes */
struct bins {
    uint32_t count;                         /* 0: never set, played as before */
    uint32_t bin[MAX_BINS];
    float gain[MAX_BINS];                   /* the bin's volume as a gain (-10000 and below: 0) */
};

struct voice {
    int used;
    uint32_t object;
    struct format format;
    uint32_t data, bytes;                   /* the game's sound data */
    uint32_t play_start, play_length;       /* frames; length 0: to the end */
    uint32_t loop_start, loop_length;       /* frames; length 0: the play region */
    double position;                        /* frames from the start of the data */
    int playing, looping, paused, release;  /* release: stop looping and play out */
    float gain;                             /* SetVolume */
    float headroom;                         /* SetHeadroom, as a gain */
    uint32_t frequency;                     /* 0: the format's */
    int32_t cached_block;                   /* ADPCM: the block decoded into cache */
    int16_t cache[2][ADPCM_BLOCK_FRAMES];
    struct spot spot;                       /* 3D ([waw-decomp/bro1] 2026-12-01 its own struct) */
    struct bins bins;                       /* [waw-decomp/bro1] 2026-12-01 */
};

struct stream_voice {
    float (*ring)[2];                       /* capacity frames, made and grown as packets come */
    uint32_t capacity;
    uint32_t head, count;                   /* frames */
    double fraction;
    uint32_t rate;
    float gain;                             /* IDirectSoundStream_SetVolume */
    float headroom;                         /* IDirectSoundStream_SetHeadroom, as a gain (0 dB until set) */
    float peak;                             /* the loudest sample queued, for the log */
    unsigned long packets, dropped;         /* dropped: frames that did not fit the ring */
    struct spot spot;                       /* [waw-decomp/bro1] 2026-12-01 a 3D stream's place (NOT_PLACED: 2D) */
    struct bins bins;                       /* [waw-decomp/bro1] 2026-12-01 */
    int paused;                             /* [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_Pause: held, not read */
};

static struct voice voices[MAX_VOICES];
static struct stream_voice *streams[MAX_STREAMS];
static int started, muted;
static FILE *wav;
static uint32_t wav_frames;
/* [waw-decomp/bro1] 2026-12-08 surround: BRO_SOUND_WAV_ALL=1: the WAV holds every output channel (the proof's per-speaker levels), fixed
 * at the first mix that writes it; else, or once the channels change, the front pair as before */
static int wav_ch = 0;
static double last_pump;
static unsigned long buffers_made, plays;
static int tracing;
static unsigned long traced;

/* the listener (IDirectSound_SetPosition / SetOrientation), DirectSound's left-handed axes */
static float listener[3], listener_front[3] = {0.0f, 0.0f, 1.0f}, listener_top[3] = {0.0f, 1.0f, 0.0f};
/* [waw-decomp/bro1] 2026-12-01 P9: the listener is one slot the game thread writes in parts and the audio thread mixes
 * from. The game sets it once a frame as SetPosition, SetVelocity, SetOrientation, all DS3D_DEFERRED, then
 * CommitDeferredSettings (0x000C7730), so the Xbox applies the three at once. They were applied one by one, and a mix
 * between SetPosition and SetOrientation placed every voice from this frame's place facing last frame's way. Now a
 * deferred part waits here until the commit (all under the mixer's lock); BRO_SOUND_DEFERRED=0: applied at once, as
 * before. listener_half and half_mixes are the BRO_VIEWSTATE_CHECK=1 count of mixes that saw a half-set listener. */
#define DS3D_DEFERRED           1u
#define PENDING_POSITION        1
#define PENDING_ORIENTATION     2
static float pending_position[3], pending_front[3], pending_top[3];
static int pending_parts;           /* PENDING_*: what the commit puts in (under the lock) */
static int deferred_setting = -1;   /* BRO_SOUND_DEFERRED: 1 (default) the game's deferred parts wait for the commit */
static int listener_half;           /* a deferred part was applied at once and the commit hasn't come (the check) */
static unsigned long half_mixes;    /* mixes that ran while listener_half (under the lock) */

/* what the last 10 s of mixing looked like, for the report */
static uint32_t report_frames;
static float report_peak;
static unsigned long report_limited, reports;

/* [waw-decomp/bro1] 2026-12-01 the switches (see the top), read once at start() */
static int stream_3d = 1, rolloff_curve = 1, limiter = LIMITER_CLIP, resample_linear = 1, mixbins_on = 0;
/* [waw-decomp/bro1] 2026-12-01 BRO_SOUND_HEADROOM_RULE (1): a voice's starting headroom by its flags, as the
 * console's 0x003C8C12; 0: as before (every buffer 600, every stream 0). The counts: voices started at 0 and at 600,
 * and the game's later SetHeadroom calls (buffers and streams). */
static int headroom_rule = 1;
static unsigned long headroom_started_0, headroom_started_600, headroom_set_calls;
/* BRO_SOUND_CALLBACK_FIX (1): nothing is written to stderr under the mixer's lock or in [waw-decomp/bro1] 2026-12-07
 * SDL's callback (the mixer's lines wait in mixer_lines and are written outside every [waw-decomp/bro1] 2026-12-07
 * lock: by the watcher, or by DirectSoundDoWork), and a callback still inside the mixer [waw-decomp/bro1] 2026-12-07
 * is not taken for a device that takes no sound (the device is kept). A stderr write [waw-decomp/bro1] 2026-12-07
 * that stalls (Wine's runs/wfc-on_144: 10 s, the C runtime's stderr lock held) then [waw-decomp/bro1] 2026-12-07
 * stalls only the writer, not the callback, the mixer's lock and every sound call of the [waw-decomp/bro1] 2026-12-07
 * game behind it, nor closes and opens the device again. 0: as before. [waw-decomp/bro1] 2026-12-07 */
static int callback_fix = 1;                                                        /* [waw-decomp/bro1] 2026-12-07 */

/* [waw-decomp/bro1] 2026-12-01 a voice's starting headroom (hundredths of a dB) from its creation flags */
static uint32_t start_headroom(uint32_t flags, int stream)
{
    uint32_t h;

    if (!headroom_rule)
        h = stream ? 0u : DEFAULT_HEADROOM;
    else
        h = flags & (HEADROOM_ZERO_FLAGS_A | HEADROOM_ZERO_FLAGS_B) ? 0u : DEFAULT_HEADROOM;
    if (h)
        headroom_started_600++;
    else
        headroom_started_0++;
    return h;
}
static float limit_gain = 1.0f;             /* the peak limiter's gain now */
/* [waw-decomp/bro1] 2026-12-08 surround (from f2-function's bro-surround): the output's channels, 2, 6 (5.1) or 8 (7.1), in SDL3's
 * order FL FR FC LFE BL BR SL SR. Set when a device opens, under the mixer's lock; read by the mixer under it. FC and
 * LFE stay empty (the console's levels for them came from its DSP image, not read). */
static int out_ch = 2;
static atomic_int speakers_changed;         /* the F2 window changed sound.speakers (bro_sound_reload) */

/* [waw-decomp/bro1] 2026-12-01 the counters of the second being mixed, and of the session (summary at exit) */
struct second_counts {
    uint32_t frames;
    float peak, pre_peak;                   /* after and before the limiter */
    double squares;                         /* sum of the output's squares, both channels */
    unsigned long over_knee, over_full;     /* samples over 0.8 and over 1.0, before the limiter */
    int mixed;                              /* there was an output buffer (a device or the WAV) */
    float stream_peak;                      /* [waw-decomp/bro1] 2026-12-01 the streams' loudest sample, pre-limit */
};
static struct second_counts second;
static unsigned long seconds_done, seconds_mixed, seconds_over_full;
static float session_peak, session_pre_peak;
static double session_squares;
static unsigned long long session_samples, session_over_knee, session_over_full;
static int most_voices, most_far, most_streams_3d;

#if defined(BRO_HAVE_SDL3)
static SDL_AudioStream *device;     /* the output: a stream on the default playback device, fed by audio_callback */
/* [rexglue-native-audio] 2026-11-16 the mixer's own lock. It was the device stream's, so it existed only once a device
 * had opened; now a device can open later or go away while the game plays, and a LOCK() taken before that must still
 * be the one UNLOCK() frees. [rexglue-native-broaudio] 2026-11-17 made on first use (mixer_lock()), so a LOCK() that
 * comes before start() (a stream's volume) is the same lock too. */
static SDL_Mutex *mix_lock;
static SDL_Mutex *mixer_lock(void);
/* the stall watchdog (bro_debug.h) notes who holds each of this file's locks and from [waw-decomp/bro1] 2026-12-07
 * where (only while it is on) [waw-decomp/bro1] 2026-12-07 */
#define LOCK()   BRO_STALL_LOCK(BRO_LOCK_MIXER, SDL_LockMutex(mixer_lock()))        /* [waw-decomp/bro1] 2026-12-07 */
#define UNLOCK() BRO_STALL_UNLOCK(BRO_LOCK_MIXER, SDL_UnlockMutex(mixer_lock()))    /* [waw-decomp/bro1] 2026-12-07 */
#define API_LOCK()   BRO_STALL_LOCK(BRO_LOCK_SOUND_API, SDL_LockMutex(api_lock))    /* [waw-decomp/bro1] 2026-12-07 */
#define API_UNLOCK() BRO_STALL_UNLOCK(BRO_LOCK_SOUND_API, SDL_UnlockMutex(api_lock))  /* [waw-decomp/bro1] 2026-12-07 */
/* [rexglue-native-broaudio] 2026-11-17 the output's watcher (watch()) and what it shares. `device` changes only on
 * the watcher (and once in start(), before the watcher exists), under the mixer's lock; device_open mirrors it so the
 * game's DirectSoundDoWork needn't take the lock while a device plays. */
static SDL_AtomicInt device_open;
static SDL_AtomicU32 callback_ms;   /* SDL_GetTicks() of the device's last callback, low 32 bits */
/* [waw-decomp/bro1] 2026-12-07 1 while audio_callback runs (BRO_SOUND_CALLBACK_FIX: then no device is judged) */
static SDL_AtomicInt callback_inside;                                               /* [waw-decomp/bro1] 2026-12-07 */
static SDL_AtomicU32 device_id;     /* the open stream's logical device, 0 without one (device_event) */
static SDL_AtomicInt device_lost;   /* SDL said that device went away */
static SDL_AtomicInt device_added;  /* a playback device appeared: try one at once */
static SDL_AtomicU32 added_quiet_ms;/* [rexglue-native-broaudio] 2026-11-17 device_event ignores "added" until then */
static SDL_AtomicInt watch_quit;    /* the watcher stops (stop_watch, at exit) */
static SDL_AtomicInt reinit_pending;/* SDL's audio is to be started again on the main thread (reinit_on_main) */
static SDL_Thread *watch_thread;
static SDL_Mutex *watch_lock;       /* with watch_wake: the watcher's sleep, cut short by wake() */
static SDL_Condition *watch_wake;
static SDL_Mutex *api_lock;         /* SDL's audio calls of this file (start, open, close) on one thread at a time */
static int sdl_audio_up;            /* our SDL_InitSubSystem(SDL_INIT_AUDIO) worked (under api_lock) */
/* [rexglue-native-broaudio] 2026-11-17 (main 09:05) why the main thread is asked to start SDL's audio again, and what
 * those restarts cost it (they run in the game's event pump) */
#define RESTART_TRIES   1           /* every 5th failed try: no socket to watch, or this session's device went away */
#define RESTART_SOCKET  2           /* a sound server's socket appeared, or was made anew, since SDL's audio started */
static SDL_AtomicInt reinit_why;
#define RESTART_SICK 100    /* [waw-decomp/bro1] 2026-12-15 reinit_why: the device ran ahead, or a new one never asked for sound */
static SDL_AtomicInt device_ahead;  /* [waw-decomp/bro1] 2026-12-15 the callback saw the device take sound faster than it plays */
static SDL_AtomicU32 device_calls;  /* [waw-decomp/bro1] 2026-12-15 callbacks since the device opened */
static unsigned restarts;           /* on the main thread only */
static Uint64 restart_ns;
static int event_watch_added;       /* device_event is one of SDL's event watchers (the watcher's) */
#else
#define LOCK()   do { } while (0)
#define UNLOCK() do { } while (0)
#endif

static double now_seconds(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static float as_float(uint32_t bits)
{
    float f;

    memcpy(&f, &bits, sizeof f);
    return isfinite(f) ? f : 0.0f;
}

/* hundredths of a decibel (0 or less) as a gain */
static float gain_of(int32_t hundredths)
{
    if (hundredths > 0)
        hundredths = 0;
    return hundredths <= -10000 ? 0.0f : powf(10.0f, hundredths / 2000.0f);
}

/* BRO_SOUND_TRACE=1: the first MAX_TRACE buffer calls */
static void trace(const char *format, ...)
{
    va_list args;

    if (!tracing || traced >= MAX_TRACE)
        return;
    traced++;
    va_start(args, format);
    fputs("[sound] trace ", stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

static float dot3(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* ---- formats and sample reading ---- */

static int read_format(uint32_t address, struct format *f)
{
    if (!address)
        return 0;
    f->tag = MEM16(address);
    f->channels = MEM16(address + 2);
    f->rate = MEM32(address + 4);
    f->block_align = MEM16(address + 12);
    f->bits = MEM16(address + 14);
    if (f->channels < 1 || f->channels > 2 || f->rate < 1000 || f->rate > 96000)
        return 0;
    if (f->tag == WAVE_FORMAT_PCM)
        return (f->bits == 8 || f->bits == 16) && f->block_align == f->channels * f->bits / 8;
    return f->tag == WAVE_FORMAT_XBOX_ADPCM;
}

/* frames in `bytes` bytes of the format */
static uint32_t frames_of(const struct format *f, uint32_t bytes)
{
    if (f->tag == WAVE_FORMAT_XBOX_ADPCM)
        return bytes / (ADPCM_BLOCK_BYTES * f->channels) * ADPCM_BLOCK_FRAMES;
    return f->block_align ? bytes / f->block_align : 0;
}

static const int16_t step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int8_t index_table[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

/* One Xbox ADPCM block (36 bytes a channel: a 4-byte header {first sample, step index}, then 4-byte groups of 8
 * nibbles, the channels' groups in turn) into 64 frames: the header's sample, then 63 nibbles. */
static void decode_adpcm_block(const uint8_t *block, int channels, int16_t out[2][ADPCM_BLOCK_FRAMES])
{
    int c;

    for (c = 0; c < channels; c++) {
        const uint8_t *header = block + 4 * c;
        int predictor = (int16_t)(header[0] | header[1] << 8);
        int index = header[2] > 88 ? 88 : header[2];
        int n;

        out[c][0] = (int16_t)predictor;
        for (n = 1; n < (int)ADPCM_BLOCK_FRAMES; n++) {
            int nibble_number = n - 1;
            const uint8_t *group = block + 4 * channels + 4 * (channels * (nibble_number / 8) + c);
            int byte = group[(nibble_number % 8) / 2];
            int nibble = nibble_number % 2 ? byte >> 4 : byte & 15;
            int step = step_table[index], diff = step >> 3;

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

/* the frame's two channels (a mono voice gives the same to both), -1..1 */
static void read_frame(struct voice *v, uint32_t frame, float *left, float *right)
{
    const struct format *f = &v->format;
    float l = 0.0f, r;

    if (f->tag == WAVE_FORMAT_XBOX_ADPCM) {
        int32_t block = (int32_t)(frame / ADPCM_BLOCK_FRAMES);

        if (block != v->cached_block) {
            uint32_t at = v->data + (uint32_t)block * ADPCM_BLOCK_BYTES * f->channels;

            decode_adpcm_block((const uint8_t *)(uintptr_t)XBOX_PTR(at), f->channels, v->cache);
            v->cached_block = block;
        }
        l = v->cache[0][frame % ADPCM_BLOCK_FRAMES] / 32768.0f;
        r = f->channels == 2 ? v->cache[1][frame % ADPCM_BLOCK_FRAMES] / 32768.0f : l;
    } else if (f->bits == 16) {
        uint32_t at = v->data + frame * f->block_align;

        l = (int16_t)MEM16(at) / 32768.0f;
        r = f->channels == 2 ? (int16_t)MEM16(at + 2) / 32768.0f : l;
    } else {
        uint32_t at = v->data + frame * f->block_align;

        l = (MEM8(at) - 128) / 128.0f;
        r = f->channels == 2 ? (MEM8(at + 1) - 128) / 128.0f : l;
    }
    *left = l;
    *right = r;
}

/* ---- the mixer ---- */

static uint32_t voice_frames(const struct voice *v)
{
    return v->data ? frames_of(&v->format, v->bytes) : 0;
}

/* [waw-decomp/bro1] 2026-12-01 a rolloff curve at t, the distance over min..max as 0..1: linear between its points,
 * which are spread evenly over 0..1 (DirectSound's SetRolloffCurve); each point taken as 0..1, never a gain */
static float curve_at(const struct spot *p, float t)
{
    uint32_t n = p->curve_points, i;
    float x, a, b;

    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    if (n == 1)
        return p->curve[0];
    x = t * (float)(n - 1);
    i = (uint32_t)x;
    if (i >= n - 1)
        return p->curve[n - 1];
    a = p->curve[i];
    b = p->curve[i + 1];
    return a + (b - a) * (x - (float)i);
}

/* A 3D voice's two speaker gains from where it is and where the listener is: min distance / distance past the min
 * distance (no quieter past the max distance), then an equal-power pan on the listener's right axis. A voice that
 * is not placed, or has 3D turned off, plays in both speakers as it is. Called under the lock.
 * [waw-decomp/bro1] 2026-12-01 for buffers and streams (a struct spot); with a rolloff curve and a max distance
 * (BRO_SOUND_ROLLOFF_CURVE) the fade is the curve's (curve_at) instead; the zone is kept for the counters. */
/* [waw-decomp/bro1] 2026-12-08 surround (f2-function's bro-surround): constant-power pan between the neighbouring 5.1 corners, ITU
 * angles (BL -110, FL -30, FR +30, BR +110 degrees; theta 0 ahead, positive to the right). g: FL FR BL BR. Straight
 * ahead gives 0.707 to each front speaker, as the stereo pan does; the power (sum of squares) is fade^2 everywhere. */
static void pan_corners(float theta, float fade, float g[4])
{
    static const float at[5] = {-1.9198622f, -0.5235988f, 0.5235988f, 1.9198622f, 4.3633231f};  /* BL FL FR BR BL */
    static const int who[5] = {2, 0, 1, 3, 2};
    int s;
    float t;

    if (theta < at[0])
        theta += 6.2831853f;
    for (s = 0; s < 3 && theta > at[s + 1]; s++)
        ;
    t = (theta - at[s]) / (at[s + 1] - at[s]);
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    g[0] = g[1] = g[2] = g[3] = 0.0f;
    g[who[s]] = fade * cosf(t * 1.5707963f);
    g[who[s + 1]] += fade * sinf(t * 1.5707963f);
}

static void place(struct spot *v)
{
    float away[3], right[3], distance, near_distance, far_distance, fade = 1.0f, pan = 0.0f, angle;
    float ahead = 1.0f;                     /* [waw-decomp/bro1] 2026-12-08 surround: the front component, for 5.1 / 7.1 */
    const float *front = listener_front, *top = listener_top;
    int k;

    if (v->mode == NOT_PLACED || v->mode == (int)DS3DMODE_DISABLE) {
        v->left = v->right = 1.0f;
        v->corner[0] = v->corner[1] = v->corner[2] = v->corner[3] = 0.0f;    /* [waw-decomp/bro1] 2026-12-08 surround: not used */
        v->zone = ZONE_NEAR;
        return;
    }
    for (k = 0; k < 3; k++)
        away[k] = v->mode == (int)DS3DMODE_HEADRELATIVE ? v->where[k] : v->where[k] - listener[k];
    if (v->mode == (int)DS3DMODE_HEADRELATIVE) {
        static const float ahead[3] = {0.0f, 0.0f, 1.0f}, up[3] = {0.0f, 1.0f, 0.0f};

        front = ahead;
        top = up;
    }
    /* right = top x front (left-handed: front +z and top +y give right +x) */
    right[0] = top[1] * front[2] - top[2] * front[1];
    right[1] = top[2] * front[0] - top[0] * front[2];
    right[2] = top[0] * front[1] - top[1] * front[0];
    distance = sqrtf(dot3(away, away));
    near_distance = v->min_distance > 0.0f ? v->min_distance : 1.0f;
    far_distance = v->max_distance > near_distance ? v->max_distance : 0.0f;
    v->zone = distance <= near_distance ? ZONE_NEAR : far_distance && distance > far_distance ? ZONE_FAR : ZONE_MID;
    if (rolloff_curve && v->curve_points && far_distance)
        fade = curve_at(v, (distance - near_distance) / (far_distance - near_distance));
    else if (distance > near_distance)
        fade = near_distance / (far_distance && distance > far_distance ? far_distance : distance);
    if (distance > 1e-4f) {
        float length = sqrtf(dot3(right, right));

        if (length > 1e-6f)
            pan = dot3(away, right) / (distance * length);
        length = sqrtf(dot3(front, front));     /* [waw-decomp/bro1] 2026-12-08 surround */
        if (length > 1e-6f)
            ahead = dot3(away, front) / (distance * length);
    }
    if (distance > 1e-4f)                   /* [waw-decomp/bro1] 2026-12-08 surround: the full direction, for 5.1 / 7.1 */
        pan_corners(atan2f(pan, ahead), fade, v->corner);
    else                                    /* at the listener's head: all four, power fade^2 */
        v->corner[0] = v->corner[1] = v->corner[2] = v->corner[3] = 0.5f * fade;
    pan = pan < -1.0f ? -1.0f : pan > 1.0f ? 1.0f : pan;
    angle = (pan + 1.0f) * 0.78539816f;     /* 0 .. pi/2 */
    v->left = fade * cosf(angle);
    v->right = fade * sinf(angle);
}

static void place_all(void)
{
    int i;

    for (i = 0; i < MAX_VOICES; i++)
        if (voices[i].used && voices[i].spot.mode != NOT_PLACED)
            place(&voices[i].spot);
    for (i = 0; i < MAX_STREAMS; i++)     /* [waw-decomp/bro1] 2026-12-01 the 3D streams too */
        if (streams[i] && streams[i]->spot.mode != NOT_PLACED)
            place(&streams[i]->spot);
}

/* [waw-decomp/bro1] 2026-12-01 a DS3DBUFFER {size, position, velocity, inside and outside cone angles, cone
 * orientation, cone outside volume, min distance, max distance, mode, ...} into a spot; 0 if it isn't one. Under the
 * lock. Was in bro_sound_buffer_set_3d, now for the streams too. */
static int read_3d(struct spot *p, uint32_t params)
{
    if (!params || MEM32(params) < 64)
        return 0;
    p->where[0] = as_float(MEM32(params + 4));
    p->where[1] = as_float(MEM32(params + 8));
    p->where[2] = as_float(MEM32(params + 12));
    p->min_distance = as_float(MEM32(params + 52));
    p->max_distance = as_float(MEM32(params + 56));
    p->mode = MEM32(params + 60) <= DS3DMODE_DISABLE ? (int)MEM32(params + 60) : (int)DS3DMODE_NORMAL;
    place(p);
    return 1;
}

/* [waw-decomp/bro1] 2026-12-01 SetRolloffCurve(object, pflPoints, dwPointCount, dwApply): the points kept as the
 * game gives them (each held to 0..1). A count of 0, or more than MAX_CURVE_POINTS, clears the curve (min / distance
 * again). Under the lock; 1 if a curve is kept. */
static int read_curve(struct spot *p, uint32_t points, uint32_t count)
{
    uint32_t k;

    if (!points || !count || count > MAX_CURVE_POINTS) {
        p->curve_points = 0;
        place(p);
        return 0;
    }
    for (k = 0; k < count; k++) {
        float f = as_float(MEM32(points + 4 * k));

        p->curve[k] = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    }
    p->curve_points = count;
    place(p);
    return 1;
}

/* [waw-decomp/bro1] 2026-12-01 DSMIXBINS {count, pairs}, a pair {mix bin, volume}: SetMixBins (route = 1) makes them
 * the voice's bins; SetMixBinVolumes (route = 0) only changes the volumes of bins it already has. Under the lock. */
static void read_bins(struct bins *b, uint32_t bins, int route)
{
    uint32_t count, pairs, k, j;

    if (!bins)
        return;
    count = MEM32(bins);
    pairs = MEM32(bins + 4);
    if (!pairs)
        return;
    if (route)
        b->count = 0;
    for (k = 0; k < count && k < 16; k++) {
        uint32_t bin = MEM32(pairs + 8 * k);
        float gain = gain_of((int32_t)MEM32(pairs + 8 * k + 4));

        if (route) {
            if (b->count < MAX_BINS) {
                b->bin[b->count] = bin;
                b->gain[b->count++] = gain;
            }
            continue;
        }
        for (j = 0; j < b->count; j++)
            if (b->bin[j] == bin)
                b->gain[j] = gain;
    }
}

/* [waw-decomp/bro1] 2026-12-01 BRO_SOUND_MIXBINS=1: the bins folded to stereo as a level mask per side, so the
 * routing can turn a side down or off but never up. Left: FRONT_LEFT, BACK_LEFT, XTLK_FRONT_LEFT, XTLK_BACK_LEFT;
 * right: the same on the right; CENTER at -3 dB to both, for 2D voices only (what the console sends a 3D voice's
 * center is not known on paper); LFE and the effect sends (I3DL2 and up) no dry output. A side takes its loudest
 * bin (a mask, not an energy sum: how the console's bins add up at the speakers is not modelled). A voice whose bins
 * were never set, or with the switch off, plays as before (1, 1). */
static void bin_mask(const struct bins *b, int placed, float *left, float *right)
{
    float l = 0.0f, r = 0.0f;
    uint32_t k;

    if (!mixbins_on || !b->count) {
        *left = *right = 1.0f;
        return;
    }
    for (k = 0; k < b->count; k++) {
        float g = b->gain[k];

        switch (b->bin[k]) {
        case BIN_FRONT_LEFT: case BIN_BACK_LEFT: case BIN_XTLK_FRONT_LEFT: case BIN_XTLK_BACK_LEFT:
            l = g > l ? g : l;
            break;
        case BIN_FRONT_RIGHT: case BIN_BACK_RIGHT: case BIN_XTLK_FRONT_RIGHT: case BIN_XTLK_BACK_RIGHT:
            r = g > r ? g : r;
            break;
        case BIN_CENTER:
            if (!placed) {
                l = g * CENTER_FOLD > l ? g * CENTER_FOLD : l;
                r = g * CENTER_FOLD > r ? g * CENTER_FOLD : r;
            }
            break;
        default:
            break;
        }
    }
    *left = l;
    *right = r;
}

static float soft_limit(float x)
{
    float a = fabsf(x);

    if (a <= LIMIT_KNEE)
        return x;
    a = LIMIT_KNEE + (1.0f - LIMIT_KNEE) * tanhf((a - LIMIT_KNEE) / (1.0f - LIMIT_KNEE));
    return x < 0.0f ? -a : a;
}

/* [waw-decomp/bro1] 2026-12-01 the limiter over one mixed chunk (stereo, `frames` frames), by BRO_SOUND_LIMITER:
 * - clip (the default): untouched up to full scale, held to +-1.0 past it, as the console's output saturates;
 * - peak: the chunk's peak known before any of it is played (the chunk is the lookahead, up to 21 ms): a gain that
 *   brings that peak to 1.0 is reached by the chunk's first loud sample, ramped from the gain before, and goes back
 *   to 1 over about 80 ms; the hard clip stays behind it for what the ramp misses;
 * - old: the tanh above 0.8 of before. */
static void limit(float *out, int frames)
{
    int i;

    if (limiter == LIMITER_OLD) {
        for (i = 0; i < out_ch * frames; i++)   /* [waw-decomp/bro1] 2026-12-08 surround: every channel */
            out[i] = soft_limit(out[i]);
        return;
    }
    if (limiter == LIMITER_PEAK) {
        float peak = 0.0f, target, from = limit_gain, step = 0.0f;
        int first = -1;

        for (i = 0; i < out_ch * frames; i++) {
            float a = fabsf(out[i]);

            if (a > 1.0f && first < 0)
                first = i / out_ch;
            if (a > peak)
                peak = a;
        }
        target = peak > 1.0f ? 1.0f / peak : 1.0f;
        if (target < limit_gain) {
            /* down: reached by the first sample over full scale (at once if that is the first frame) */
            step = first > 0 ? (target - from) / (float)first : 0.0f;
            if (first <= 0)
                from = target;
        }
        for (i = 0; i < frames; i++) {
            float g;

            if (target < limit_gain) {
                g = i < first ? from + step * (float)i : target;
            } else {    /* back up, never past what keeps this chunk's peak at 1.0 */
                g = from + (1.0f - from) * (float)i / (float)LIMIT_RELEASE_FRAMES;
                g = g > target ? target : g;
            }
            for (int c = 0; c < out_ch; c++)  /* [waw-decomp/bro1] 2026-12-08 surround */
                out[i * out_ch + c] *= g;
        }
        if (target < limit_gain) {
            limit_gain = target;
        } else {
            limit_gain = from + (1.0f - from) * (float)frames / (float)LIMIT_RELEASE_FRAMES;
            limit_gain = limit_gain > target ? target : limit_gain;
        }
    }
    for (i = 0; i < out_ch * frames; i++)
        out[i] = out[i] > 1.0f ? 1.0f : out[i] < -1.0f ? -1.0f : out[i];
}

/* [waw-decomp/bro1] 2026-11-25 the player's volumes, 0 to 1 (1: the game's own level): sound.master_volume
 * [BRO_MASTER_VOLUME] for everything, sound.effects_volume [BRO_EFFECTS_VOLUME] for the buffers (effects, voices,
 * speech) and sound.music_volume [BRO_MUSIC_VOLUME] for the streams (music, ambience, the films' sound). Read once
 * at start(). The game's mix bins are still only logged, so speech can't yet be told apart from the other effects. */
static float effects_volume = 1.0f, music_volume = 1.0f;

static float volume_setting(const char *key, const char *env)
{
    double v = bro_setting_number(key, env, 1.0);

    return (float)(v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v);
}

static void read_volumes(void)
{
    const float master = volume_setting("sound.master_volume", "BRO_MASTER_VOLUME");
    const float effects = master * volume_setting("sound.effects_volume", "BRO_EFFECTS_VOLUME");
    const float music = master * volume_setting("sound.music_volume", "BRO_MUSIC_VOLUME");

    LOCK();     /* [waw-decomp/bro1] 2026-12-08 surround: also read again from the F2 window's thread; the line below outside the lock */
    effects_volume = effects;
    music_volume = music;
    UNLOCK();
    if (effects != 1.0f || music != 1.0f)
        fprintf(stderr, "[sound] volumes: effects %.2f, music and streams %.2f (sound.*_volume)\n", effects, music);
}

/* [waw-decomp/bro1] 2026-12-01 an on/off switch: unset or empty is `fallback`, "0" off, anything else on */
static int switch_on(const char *env, int fallback)
{
    const char *v = getenv(env);

    return v && v[0] ? v[0] != '0' : fallback;
}

/* [waw-decomp/bro1] 2026-12-01 the switches (see the top), once at start(), and one line that says what they are */
static void read_switches(void)
{
    const char *l = getenv("BRO_SOUND_LIMITER"), *r = getenv("BRO_SOUND_RESAMPLE");
    callback_fix = switch_on("BRO_SOUND_CALLBACK_FIX", 1);                          /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[sound] callback: %s (BRO_SOUND_CALLBACK_FIX=%d)\n",           /* [waw-decomp/bro1] 2026-12-07 */
            callback_fix ? "the mixer's lines written outside its lock, "           /* [waw-decomp/bro1] 2026-12-07 */
            "a busy callback keeps the device" : "as before", callback_fix);        /* [waw-decomp/bro1] 2026-12-07 */

    stream_3d = switch_on("BRO_SOUND_STREAM_3D", 1);
    rolloff_curve = switch_on("BRO_SOUND_ROLLOFF_CURVE", 1);
    mixbins_on = switch_on("BRO_SOUND_MIXBINS", 0);
    headroom_rule = switch_on("BRO_SOUND_HEADROOM_RULE", 1);
    limiter = l && strcmp(l, "old") == 0 ? LIMITER_OLD : l && strcmp(l, "peak") == 0 ? LIMITER_PEAK : LIMITER_CLIP;
    resample_linear = !(r && strcmp(r, "nearest") == 0);
    fprintf(stderr, "[sound] mixer: 3D streams %s, rolloff curve %s, limiter %s, resampling %s, mix bins %s, "
            "starting headroom %s\n",
            stream_3d ? "placed" : "off (as before)", rolloff_curve ? "used" : "off (min/distance)",
            limiter == LIMITER_OLD ? "old (tanh above 0.8)" : limiter == LIMITER_PEAK ? "peak + clip at 1.0"
            : "clip at 1.0", resample_linear ? "linear" : "nearest", mixbins_on ? "on" : "off",
            headroom_rule ? "by the voice's flags (0x003C8C12)" : "as before (buffers 600, streams 0)");
}

/* [waw-decomp/bro1] 2026-12-01 the frame after `frame` that the voice plays (the loop's start past its end), or the
 * frame itself at the end of what plays: what linear resampling reads between */
static uint32_t next_frame(const struct voice *v, uint32_t frame, uint32_t stop, uint32_t loop_start,
                           uint32_t loop_end)
{
    if (frame + 1 < stop)
        return frame + 1;
    if (v->looping && !v->release && loop_end > loop_start)
        return loop_start;
    return frame;
}

/* [menus-native] 2026-11-30 the F2 window's and the native Options' change, at once (bro_f2_store.cpp). The mixer
 * reads the two floats as it goes; a change lands between two of its buffers.
 * [waw-decomp/bro1] 2026-12-08 surround: and sound.speakers: the watcher reopens the device when the choice differs from the one it
 * was opened for (never for a volume, never for "auto" against "auto"). */
#if defined(BRO_HAVE_SDL3)
static void wake(void);
#endif
void bro_sound_reload(void);
void bro_sound_reload(void)
{
    read_volumes();
    atomic_store(&speakers_changed, 1);
#if defined(BRO_HAVE_SDL3)
    if (watch_lock)
        wake();
#endif
}

static void mix_voice(struct voice *v, float *out, int frames)
{
    uint32_t total = voice_frames(v);
    uint32_t end = v->play_length ? v->play_start + v->play_length : total;
    uint32_t loop_start = v->loop_length ? v->loop_start : v->play_start;
    uint32_t loop_end = v->loop_length ? v->loop_start + v->loop_length : end;
    double step = (double)(v->frequency ? v->frequency : v->format.rate) / OUTPUT_RATE;
    float level = v->gain * v->headroom * effects_volume;
    float left = level * v->spot.left, right = level * v->spot.right, mask_left, mask_right;
    int mono = v->spot.mode != NOT_PLACED && v->spot.mode != (int)DS3DMODE_DISABLE;     /* 3D: one source, panned */
    /* [waw-decomp/bro1] 2026-12-01 linear resampling: the frames read now (a) and next (b), kept between samples so
     * each frame is read once and in order (an ADPCM block is decoded once) */
    float a_left = 0.0f, a_right = 0.0f, b_left = 0.0f, b_right = 0.0f;
    uint32_t have = UINT32_MAX, have_next = UINT32_MAX;
    int i;

    bin_mask(&v->bins, mono, &mask_left, &mask_right);      /* [waw-decomp/bro1] 2026-12-01 1, 1 unless MIXBINS */
    left *= mask_left;
    right *= mask_right;
    if (end > total)
        end = total;
    if (loop_end > total)
        loop_end = total;
    for (i = 0; i < frames; i++) {
        uint32_t frame = (uint32_t)v->position;
        uint32_t stop = v->looping && !v->release ? loop_end : end;
        float l, r;

        if (frame >= stop) {
            if (v->looping && !v->release && loop_end > loop_start) {
                v->position = loop_start + (v->position - stop);
                frame = (uint32_t)v->position;
                if (frame >= loop_end)
                    frame = loop_start;
            } else {
                v->playing = 0;
                v->position = v->play_start;
                return;
            }
        }
        if (out) {
            if (resample_linear) {
                uint32_t next = next_frame(v, frame, stop, loop_start, loop_end);
                float t = (float)(v->position - (double)frame);

                if (frame != have) {
                    if (frame == have_next) {
                        a_left = b_left;
                        a_right = b_right;
                    } else {
                        read_frame(v, frame, &a_left, &a_right);
                    }
                    have = frame;
                    have_next = UINT32_MAX;
                }
                if (next != have_next) {
                    read_frame(v, next, &b_left, &b_right);
                    have_next = next;
                }
                t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
                l = a_left + (b_left - a_left) * t;
                r = a_right + (b_right - a_right) * t;
            } else {
                read_frame(v, frame, &l, &r);
            }
            if (mono)
                l = r = 0.5f * (l + r);
            if (mono && out_ch >= 6) {      /* [waw-decomp/bro1] 2026-12-08 surround: the corners (7.1's rears: mix()) */
                float *o = out + (size_t)i * (size_t)out_ch;

                o[0] += l * level * mask_left * v->spot.corner[0];
                o[1] += l * level * mask_right * v->spot.corner[1];
                o[4] += l * level * mask_left * v->spot.corner[2];
                o[5] += l * level * mask_right * v->spot.corner[3];
            } else {
                out[(size_t)i * (size_t)out_ch] += l * left;
                out[(size_t)i * (size_t)out_ch + 1] += r * right;
            }
        }
        v->position += step;
    }
}

/* [waw-decomp/bro1] 2026-12-01 a stream the game placed in 3D (SetAllParameters, SetMode) */
static int stream_placed(const struct stream_voice *s)
{
    return s->spot.mode != NOT_PLACED && s->spot.mode != (int)DS3DMODE_DISABLE;
}

/* [waw-decomp/bro1] 2026-12-01 a 3D stream (BRO_SOUND_STREAM_3D) is one source, faded and panned like a 3D buffer;
 * read between its frames by linear interpolation (BRO_SOUND_RESAMPLE); its mix bins as a mask (BRO_SOUND_MIXBINS) */
static void mix_stream(struct stream_voice *s, float *out, int frames)
{
    double step = (double)(s->rate ? s->rate : OUTPUT_RATE) / OUTPUT_RATE;
    float level = s->gain * s->headroom * music_volume, left = level, right = level, mask_left, mask_right;
    int placed = stream_3d && stream_placed(s);
    int i;

    if (placed) {
        left *= s->spot.left;
        right *= s->spot.right;
    }
    bin_mask(&s->bins, placed, &mask_left, &mask_right);
    left *= mask_left;
    right *= mask_right;
    if (s->paused)
        return;     /* [waw-decomp/bro1] 2026-12-01 paused (IDirectSoundStream_Pause): nothing read, nothing heard */
    for (i = 0; i < frames && s->count; i++) {
        if (out) {
            float l = s->ring[s->head][0], r = s->ring[s->head][1];

            if (resample_linear && s->count > 1) {
                uint32_t next = (s->head + 1) % s->capacity;
                float t = (float)s->fraction;

                l += (s->ring[next][0] - l) * t;
                r += (s->ring[next][1] - r) * t;
            }
            if (placed)
                l = r = 0.5f * (l + r);
            if (placed && out_ch >= 6) {    /* [waw-decomp/bro1] 2026-12-08 surround: a 3D stream from all around too */
                float *o = out + (size_t)i * (size_t)out_ch;

                o[0] += l * level * mask_left * s->spot.corner[0];
                o[1] += l * level * mask_right * s->spot.corner[1];
                o[4] += l * level * mask_left * s->spot.corner[2];
                o[5] += l * level * mask_right * s->spot.corner[3];
            } else {
                out[(size_t)i * (size_t)out_ch] += l * left;
                out[(size_t)i * (size_t)out_ch + 1] += r * right;
            }
            if (fabsf(l * left) > second.stream_peak)       /* [waw-decomp/bro1] 2026-12-01 */
                second.stream_peak = fabsf(l * left);
            if (fabsf(r * right) > second.stream_peak)
                second.stream_peak = fabsf(r * right);
        }
        s->fraction += step;
        while (s->fraction >= 1.0 && s->count) {
            s->fraction -= 1.0;
            s->head = (s->head + 1) % s->capacity;
            s->count--;
        }
    }
}

static void write_wav_header(uint32_t frames)
{
    const uint32_t ch = wav_ch > 0 ? (uint32_t)wav_ch : 2u, align = 2u * ch, rate = OUTPUT_RATE * align;
    uint32_t data = frames * align, riff = 36 + data;
    uint8_t h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                     0x80, 0xBB, 0, 0, 0, 0xEE, 2, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0};

    h[22] = (uint8_t)ch;                /* [waw-decomp/bro1] 2026-12-08 surround */
    memcpy(h + 28, &rate, 4);
    h[32] = (uint8_t)align;
    memcpy(h + 4, &riff, 4);
    memcpy(h + 40, &data, 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, wav);
    fseek(wav, 0, SEEK_END);
}

/* [waw-decomp/bro1] 2026-12-01 the voices playing now, by kind: 3D buffers inside their min distance, between min and
 * max, past their max; 3D streams with sound queued; 2D buffers and 2D streams with sound queued. Under the lock. */
static void count_voices(int *near_count, int *mid_count, int *far_count, int *streams_3d, int *flat)
{
    int i;

    *near_count = *mid_count = *far_count = *streams_3d = *flat = 0;
    for (i = 0; i < MAX_VOICES; i++) {
        const struct voice *v = &voices[i];

        if (!v->used || !v->playing || v->paused)
            continue;
        if (v->spot.mode == NOT_PLACED || v->spot.mode == (int)DS3DMODE_DISABLE)
            (*flat)++;
        else if (v->spot.zone == ZONE_FAR)
            (*far_count)++;
        else if (v->spot.zone == ZONE_MID)
            (*mid_count)++;
        else
            (*near_count)++;
    }
    for (i = 0; i < MAX_STREAMS; i++)
        if (streams[i] && streams[i]->count && !streams[i]->paused) {   /* [waw-decomp/bro1] 2026-12-01 */
            if (stream_placed(streams[i]))
                (*streams_3d)++;    /* placed by the game, whether BRO_SOUND_STREAM_3D uses it or not */
            else
                (*flat)++;
        }
}

/* the mixer's log lines (count_second, the mix report). BRO_SOUND_CALLBACK_FIX=1: kept [waw-decomp/bro1] 2026-12-07
 * here (under the mixer's lock, where they are made; no allocation) and written by [waw-decomp/bro1] 2026-12-07
 * flush_mixer_lines outside every lock; 0: written at once. [waw-decomp/bro1] 2026-12-07 */
#define MIXER_LINES     4                                                           /* [waw-decomp/bro1] 2026-12-07 */
#define MIXER_LINE_CHARS 512                                                        /* [waw-decomp/bro1] 2026-12-07 */
static char mixer_lines[MIXER_LINES][MIXER_LINE_CHARS];                             /* [waw-decomp/bro1] 2026-12-07 */
static int mixer_line_count;                                                        /* [waw-decomp/bro1] 2026-12-07 */
static unsigned long mixer_lines_dropped;                                           /* [waw-decomp/bro1] 2026-12-07 */
static void mix_say(const char *format, ...)                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    va_list args;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    va_start(args, format);                                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (!callback_fix)                                                              /* [waw-decomp/bro1] 2026-12-07 */
        vfprintf(stderr, format, args);                                             /* [waw-decomp/bro1] 2026-12-07 */
    else if (mixer_line_count < MIXER_LINES)                                        /* [waw-decomp/bro1] 2026-12-07 */
        vsnprintf(mixer_lines[mixer_line_count++], MIXER_LINE_CHARS, format, args);  /* [waw-decomp/bro1] 2026-12-07 */
    else                                                                            /* [waw-decomp/bro1] 2026-12-07 */
        mixer_lines_dropped++;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    va_end(args);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static void flush_mixer_lines(void);    /* [waw-decomp/bro1] 2026-12-07 below the lock's own functions */
/* [waw-decomp/bro1] 2026-12-01 one line for the second of output just mixed, then the counters start again. On the
 * mixing thread, under the lock: a few hundred voices looked at once a second. */
static void count_second(void)
{
    int near_count, mid_count, far_count, streams_3d, flat, paused = 0, i;
    double samples = 2.0 * second.frames;

    count_voices(&near_count, &mid_count, &far_count, &streams_3d, &flat);
    for (i = 0; i < MAX_STREAMS; i++)       /* [waw-decomp/bro1] 2026-12-01 streams held by IDirectSoundStream_Pause */
        paused += streams[i] && streams[i]->paused;
    seconds_done++;
    if (near_count + mid_count + far_count + streams_3d + flat > most_voices)
        most_voices = near_count + mid_count + far_count + streams_3d + flat;
    if (far_count > most_far)
        most_far = far_count;
    if (streams_3d > most_streams_3d)
        most_streams_3d = streams_3d;
    if (second.mixed) {
        seconds_mixed++;
        seconds_over_full += second.over_full > 0;
        session_peak = second.peak > session_peak ? second.peak : session_peak;
        session_pre_peak = second.pre_peak > session_pre_peak ? second.pre_peak : session_pre_peak;
        session_squares += second.squares;
        session_samples += (unsigned long long)samples;
        session_over_knee += second.over_knee;
        session_over_full += second.over_full;
        mix_say("[sound] mix second %lu: peak %.3f (pre-limit %.3f), "              /* [waw-decomp/bro1] 2026-12-07 */
                "rms %.4f, samples over 0.8: %lu, "                                 /* [waw-decomp/bro1] 2026-12-07 */
                "over 1.0: %lu; voices: near %d, mid %d, far %d (past max), 3D streams %d, 2D %d; stream peak %.3f, "
                "streams paused %d\n", seconds_done, second.peak, second.pre_peak,
                samples > 0.0 ? sqrt(second.squares / samples) : 0.0, second.over_knee, second.over_full, near_count,
                mid_count, far_count, streams_3d, flat, second.stream_peak, paused);
    } else {
        mix_say("[sound] mix second %lu: not mixed (no device, no WAV); "           /* [waw-decomp/bro1] 2026-12-07 */
                "voices: near %d, mid %d, far %d (past "                            /* [waw-decomp/bro1] 2026-12-07 */
                "max), 3D streams %d, 2D %d; streams paused %d\n", seconds_done, near_count, mid_count, far_count,
                streams_3d, flat, paused);
    }
    memset(&second, 0, sizeof second);
}

/* [waw-decomp/bro1] 2026-12-01 at exit (atexit, from start()): the session's counters in one line */
static void sound_summary(void)
{
    flush_mixer_lines();                                                            /* [waw-decomp/bro1] 2026-12-07 */
    LOCK();
    fprintf(stderr, "[sound] mix summary: %lu s of output, %lu mixed; peak %.3f (pre-limit %.3f), %lu s with samples "
            "over 1.0; rms %.4f; samples over 0.8: %llu (%.3f%%), over 1.0: %llu (%.3f%%); most at once: %d voices, "
            "%d past max, %d 3D streams; 3D streams %s, rolloff curve %s, limiter %s, resampling %s, mix bins %s\n",
            seconds_done, seconds_mixed, session_peak, session_pre_peak, seconds_over_full,
            session_samples ? sqrt(session_squares / (double)session_samples) : 0.0, session_over_knee,
            session_samples ? 100.0 * (double)session_over_knee / (double)session_samples : 0.0, session_over_full,
            session_samples ? 100.0 * (double)session_over_full / (double)session_samples : 0.0, most_voices, most_far,
            most_streams_3d, stream_3d ? "on" : "off", rolloff_curve ? "on" : "off",
            limiter == LIMITER_OLD ? "old" : limiter == LIMITER_PEAK ? "peak" : "clip",
            resample_linear ? "linear" : "nearest", mixbins_on ? "on" : "off");
    fprintf(stderr, "[sound] headroom summary: voices started at 0: %lu, at 600: %lu; SetHeadroom calls: %lu "
            "(starting headroom %s)\n", headroom_started_0, headroom_started_600, headroom_set_calls,
            headroom_rule ? "by flags" : "as before");
    UNLOCK();
}

/* Mixes `frames` frames of every playing voice into out (stereo float, cleared here); out may be NULL to only
 * move the voices on. */
static void mix(float *out, int frames)
{
    int i;

    if (out)
        memset(out, 0, sizeof(float) * (size_t)out_ch * (size_t)frames);
    for (i = 0; i < MAX_VOICES; i++)
        if (voices[i].used && voices[i].playing && !voices[i].paused)
            mix_voice(&voices[i], out, frames);
    for (i = 0; i < MAX_STREAMS; i++)
        if (streams[i])
            mix_stream(streams[i], out, frames);
    if (out && out_ch == 8)                 /* [waw-decomp/bro1] 2026-12-08 surround: each rear on back and side at 0.7071 (CoD3's 7.1) */
        for (i = 0; i < frames; i++) {
            float *o = out + (size_t)i * 8u;

            o[6] = o[4] *= 0.70710678f;
            o[7] = o[5] *= 0.70710678f;
        }
    if (out) {
        for (i = 0; i < out_ch * frames; i++) {
            float a = fabsf(out[i]);

            if (a > report_peak)
                report_peak = a;
            if (a > LIMIT_KNEE)
                report_limited++;
            /* [waw-decomp/bro1] 2026-12-01 the second's counters, before the limiter */
            if (a > second.pre_peak)
                second.pre_peak = a;
            second.over_knee += a > LIMIT_KNEE;
            second.over_full += a > 1.0f;
        }
        limit(out, frames);     /* [waw-decomp/bro1] 2026-12-01 was soft_limit() on each sample (now LIMITER=old) */
        for (i = 0; i < out_ch * frames; i++) {
            float a = fabsf(out[i]);

            if (a > second.peak)
                second.peak = a;
            second.squares += (double)out[i] * out[i];
        }
        second.mixed = 1;
    }
    /* [waw-decomp/bro1] 2026-12-01 a line a second of output (a clock's chunk can make it up to 2 s) */
    second.frames += (uint32_t)frames;
    if (second.frames >= OUTPUT_RATE)
        count_second();
    report_frames += (uint32_t)frames;
    if (report_frames >= REPORT_FRAMES) {
        if (reports++ < MAX_REPORTS) {
            int playing = 0, placed = 0, flowing = 0;
            unsigned long dropped = 0;

            for (i = 0; i < MAX_VOICES; i++)
                if (voices[i].used && voices[i].playing && !voices[i].paused) {
                    playing++;
                    placed += voices[i].spot.mode != NOT_PLACED && voices[i].spot.mode != (int)DS3DMODE_DISABLE;
                }
            for (i = 0; i < MAX_STREAMS; i++)
                if (streams[i]) {
                    flowing += streams[i]->count > 0 && !streams[i]->paused;     /* [waw-decomp/bro1] 2026-12-01 */
                    dropped += streams[i]->dropped;
                }
            mix_say("[sound] mix: %d voice(s) playing (%d in 3D), "                 /* [waw-decomp/bro1] 2026-12-07 */
                    "%d stream(s) with sound queued (%lu frames "                   /* [waw-decomp/bro1] 2026-12-07 */
                    "dropped so far), peak %.2f, %.2f%% of samples limited\n", playing, placed, flowing, dropped,
                    report_peak, 100.0 * report_limited / ((double)out_ch * report_frames));
        }
        report_frames = 0;
        report_peak = 0.0f;
        report_limited = 0;
    }
    if (wav && out) {
        int16_t pcm[8 * 1024];
        int done = 0, wc;

        if (!wav_ch) {                      /* [waw-decomp/bro1] 2026-12-08 surround */
            const char *all = getenv("BRO_SOUND_WAV_ALL");

            wav_ch = all && all[0] == '1' ? out_ch : 2;
        }
        wc = wav_ch;                        /* the file keeps its own count; if the output's changed: front pair, rest 0 */
        while (done < frames) {
            int n = frames - done > 1024 ? 1024 : frames - done, k;

            for (k = 0; k < wc * n; k++) {
                const int c = k % wc;
                float s = c < out_ch && (wav_ch == out_ch || c < 2)
                              ? out[(size_t)(done + k / wc) * (size_t)out_ch + (size_t)c] : 0.0f;

                pcm[k] = (int16_t)(s > 1.0f ? 32767 : s < -1.0f ? -32768 : s * 32767.0f);
            }
            fwrite(pcm, 2u * (size_t)wc, (size_t)n, wav);
            done += n;
        }
        wav_frames += (uint32_t)frames;
        if (wav_frames % OUTPUT_RATE < (uint32_t)frames)
            write_wav_header(wav_frames);   /* about once a second, so the file is whole if the game is killed */
    }
}

#if defined(BRO_HAVE_SDL3)
/* [rexglue-native-broaudio] 2026-11-17 the mixer's lock, made by the first caller (a spinlock keeps two threads from
 * making two). If it can't be made, every LOCK() and UNLOCK() does nothing (SDL_LockMutex(NULL)), as before. */
static SDL_Mutex *mixer_lock(void)
{
    static SDL_SpinLock making;
    static SDL_AtomicInt made;

    if (SDL_GetAtomicInt(&made))
        return mix_lock;
    SDL_LockSpinlock(&making);
    if (!SDL_GetAtomicInt(&made)) {
        mix_lock = SDL_CreateMutex();
        if (!mix_lock)
            fprintf(stderr, "[sound] the mixer's lock could not be made (%s)\n", SDL_GetError());
        SDL_SetAtomicInt(&made, 1);
    }
    SDL_UnlockSpinlock(&making);
    return mix_lock;
}

/* SDL asks for more sound: mix that much (8 bytes a stereo frame) and hand it over. SDL holds the stream's lock. */
static void audio_callback(void *user, SDL_AudioStream *stream, int wanted, int total)
{
    /* [waw-decomp/bro1] 2026-12-15 how fast the device takes sound: a second of it in much less than a second is the
     * device's side running ahead (run lsur-troina-s51_0: 8 times real time from 32 s on). Said at most 5 times. */
    static Uint64 pace_from;
    static unsigned long pace_frames;
    static unsigned pace_calls, pace_said;
    static float chunk[8 * 1024];       /* [waw-decomp/bro1] 2026-12-08 surround: up to 7.1 */
    const int frame_bytes = 4 * (int)(intptr_t)user;   /* the stream's own channels (open_device), as it was opened */
    const int most = 1024;

    (void)total;
    if (!pace_from || SDL_GetTicksNS() - pace_from > 5000000000ull)
        pace_from = SDL_GetTicksNS(), pace_frames = 0, pace_calls = 0;
    pace_calls++;
    pace_frames += (unsigned long)(wanted / frame_bytes);
    SDL_AddAtomicU32(&device_calls, 1);
    if (pace_frames >= (unsigned long)OUTPUT_RATE) {
        const double took = (double)(SDL_GetTicksNS() - pace_from) / 1e9;

        if (took < 0.5)     /* a device that catches up after a stall takes 0.5 s extra at most (proof/sdlpace f4) */
            SDL_SetAtomicInt(&device_ahead, 1);
        if (took < 0.5 && pace_said < 5u) {
            pace_said++;
            LOCK();
            mix_say("[sound] output: the device took %.1f s of sound in %.2f s (%u callbacks, the last for %d frames, "
                    "driver %s)\n", (double)pace_frames / OUTPUT_RATE, took, pace_calls, wanted / frame_bytes,
                    SDL_GetCurrentAudioDriver());
            UNLOCK();
        }
        pace_from = SDL_GetTicksNS();
        pace_frames = 0;
        pace_calls = 0;
    }
    BRO_STALL_LABEL(BRO_STALL_CALLBACK,                                             /* [waw-decomp/bro1] 2026-12-07 */
                    "in the callback: mixing, SDL_PutAudioStreamData");             /* [waw-decomp/bro1] 2026-12-07 */
    SDL_SetAtomicU32(&callback_ms, (Uint32)SDL_GetTicks());   /* [rexglue-native-audio] 2026-11-16 for the watcher */
    SDL_SetAtomicInt(&callback_inside, 1);                                          /* [waw-decomp/bro1] 2026-12-07 */
    while (wanted > 0) {
        int frames = wanted / frame_bytes < most ? wanted / frame_bytes : most;

        if (frames <= 0)
            frames = 1;
        LOCK();     /* [rexglue-native-audio] 2026-11-16 the mixer's own lock (SDL holds the stream's) */
        if (listener_half)
            half_mixes++;           /* [waw-decomp/bro1] 2026-12-01 P9 (only set with BRO_VIEWSTATE_CHECK=1) */
        mix(chunk, frames);
        UNLOCK();
        if (muted)
            memset(chunk, 0, (size_t)frames * (size_t)frame_bytes);
        SDL_PutAudioStreamData(stream, chunk, frames * frame_bytes);
        wanted -= frames * frame_bytes;
    }
    SDL_SetAtomicInt(&callback_inside, 0);                                          /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABEL(BRO_STALL_CALLBACK, "idle: between SDL's callbacks");           /* [waw-decomp/bro1] 2026-12-07 */
}

#ifndef _WIN32
/* [rexglue-native-broaudio] 2026-11-17 (main 09:05) the sockets PipeWire's and PulseAudio's clients connect to, found
 * the way libpipewire and libpulse find them (their own variables first), so that a sound server that starts after
 * SDL's audio did is seen when its socket appears: a stat on the watcher thread, nothing on the main thread. Linux and
 * the other Unix systems; Windows has no such server and restarts nothing at the start. */
struct sock_watch {
    char path[512];                 /* empty: not watched */
    int there;                      /* at SDL's last audio start */
    Sint64 made;                    /* its create time then */
};
static struct sock_watch socks[2];  /* PipeWire, PulseAudio (under api_lock) */
static int sock_watched, sock_retries;

/* once, in start(): PIPEWIRE_RUNTIME_DIR (else XDG_RUNTIME_DIR) / PIPEWIRE_REMOTE (else pipewire-0); PULSE_SERVER when
 * it names a local socket first (unix:/path or /path; a network server isn't watched), else PULSE_RUNTIME_PATH/native,
 * else XDG_RUNTIME_DIR/pulse/native */
static void sock_paths(void)
{
    const char *dir = getenv("PIPEWIRE_RUNTIME_DIR"), *remote = getenv("PIPEWIRE_REMOTE");
    const char *server = getenv("PULSE_SERVER"), *runtime = getenv("XDG_RUNTIME_DIR");

    if (!dir || !dir[0])
        dir = runtime;
    if (!remote || !remote[0])
        remote = "pipewire-0";
    if (remote[0] == '/')
        snprintf(socks[0].path, sizeof socks[0].path, "%s", remote);
    else if (dir && dir[0])
        snprintf(socks[0].path, sizeof socks[0].path, "%s/%s", dir, remote);
    if (server && server[0]) {
        const char *at = strncmp(server, "unix:", 5) == 0 ? server + 5 : server;

        if (at[0] == '/')
            snprintf(socks[1].path, sizeof socks[1].path, "%.*s", (int)strcspn(at, " \t"), at);
    } else {
        const char *pulse = getenv("PULSE_RUNTIME_PATH");

        if (pulse && pulse[0])
            snprintf(socks[1].path, sizeof socks[1].path, "%s/native", pulse);
        else if (runtime && runtime[0])
            snprintf(socks[1].path, sizeof socks[1].path, "%s/pulse/native", runtime);
    }
    sock_watched = socks[0].path[0] || socks[1].path[0];
}

/* SDL's audio (re)started: the sockets there now are not new. Under api_lock. */
static void sock_mark(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        SDL_PathInfo info;

        SDL_zero(info);
        socks[i].there = socks[i].path[0] && SDL_GetPathInfo(socks[i].path, &info);
        socks[i].made = socks[i].there ? info.create_time : 0;
    }
}

/* a watched socket there now that wasn't at SDL's last audio start, or was made anew since (a server that started, or
 * restarted): a bit per socket. Under api_lock. */
static int sock_new(void)
{
    int i, fresh = 0;

    for (i = 0; i < 2; i++) {
        SDL_PathInfo info;

        SDL_zero(info);
        if (socks[i].path[0] && SDL_GetPathInfo(socks[i].path, &info) &&
            (!socks[i].there || info.create_time != socks[i].made))
            fresh |= 1 << i;
    }
    return fresh;
}
#else
static void sock_paths(void)
{
}

static void sock_mark(void)
{
}
#endif

/* [rexglue-native-broaudio] 2026-11-17 SDL's audio started (if it isn't) and the default playback device opened as a
 * stream fed by audio_callback, as start() always did; 1 when it opened, else 0 and why. Called with api_lock held and
 * never under the mixer's lock (opening can take a while; the game's sound calls go on meanwhile). */
/* [waw-decomp/bro1] 2026-12-08 surround: sound.speakers [BRO_SPEAKERS]: 0 auto, else 2, 6 or 8 channels */
static int speakers_setting(void)
{
    const char *sp = bro_setting_text("sound.speakers", "BRO_SPEAKERS");

    return !sp ? 0 : !strcmp(sp, "stereo") ? 2 : !strcmp(sp, "5.1") ? 6 : !strcmp(sp, "7.1") ? 8 : 0;
}

static int opened_want = -1;    /* [waw-decomp/bro1] 2026-12-08 surround: the choice the open device was opened for (under api_lock) */
static char opened_default[256];    /* [waw-decomp/bro1] 2026-12-08 surround v3: the system default's name at that open (api_lock) */

/* [waw-decomp/bro1] 2026-12-08 surround: the channels to open: the choice, or for auto the default device's own count (2 or fewer:
 * stereo; 8 or more: 7.1; else 5.1), as Call of Duty 3's output decides. Wine reports the sound server's. api_lock. */
static int wanted_channels(void)
{
    SDL_AudioSpec have;
    const int want = speakers_setting();
    const char *name = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
    int dev = 0;

    opened_want = want;
    SDL_strlcpy(opened_default, name ? name : "", sizeof opened_default);   /* surround v3: for the moved-default check */
    if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &have, NULL) && have.channels > 0)
        dev = have.channels;
    if (!want)
        return dev >= 8 ? 8 : dev > 2 ? 6 : 2;
    /* surround v3: 7.1 on a 3-7 channel device is made as 5.1 (SDL's own 7.1 -> 5.1 takes 5.7 dB off); 5.1 on a 7.1
     * device stays 5.1 (sides silent, the player's choice); a surround choice on a device that reports 2 channels is
     * kept (some under-report; the system mixes it down). Asked before the stream opens. */
    if (want == 8 && dev > 2 && dev < 8)
        return 6;
    return want;
}

static int open_device(char *why, size_t why_size)
{
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, OUTPUT_RATE };
    SDL_AudioStream *opened;
    int ch;

    BRO_STALL_LABEL(BRO_STALL_DEVICE,                                               /* [waw-decomp/bro1] 2026-12-07 */
                    "opening: SDL_InitSubSystem, SDL_OpenAudioDeviceStream");       /* [waw-decomp/bro1] 2026-12-07 */
    if (!sdl_audio_up) {
        if (!(sdl_audio_up = SDL_InitSubSystem(SDL_INIT_AUDIO))) {
            snprintf(why, why_size, "SDL's audio didn't start: %s", SDL_GetError());
            return 0;
        }
        sock_mark();    /* [rexglue-native-broaudio] 2026-11-17 (main 09:05) */
    }
    ch = wanted_channels();             /* [waw-decomp/bro1] 2026-12-08 surround */
    spec.channels = ch;
    opened = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_callback, (void *)(intptr_t)ch);
    if (!opened) {
        snprintf(why, why_size, "%s", SDL_GetError());
        return 0;
    }
    SDL_SetAtomicU32(&callback_ms, (Uint32)SDL_GetTicks());
    SDL_SetAtomicInt(&device_lost, 0);
    SDL_SetAtomicInt(&device_ahead, 0);             /* [waw-decomp/bro1] 2026-12-15 */
    SDL_SetAtomicU32(&device_calls, 0);             /* [waw-decomp/bro1] 2026-12-15 */
    SDL_SetAtomicU32(&device_id, (Uint32)SDL_GetAudioStreamDevice(opened));
    LOCK();
    device = opened;
    out_ch = ch;                        /* [waw-decomp/bro1] 2026-12-08 surround: the mixer makes this many from the first callback */
    SDL_SetAtomicInt(&device_open, 1);
    UNLOCK();
    fprintf(stderr, "[sound] output: %s\n", ch == 8 ? "7.1" : ch == 6 ? "5.1" : "stereo");   /* outside the locks */
    BRO_STALL_LABEL(BRO_STALL_DEVICE,                                               /* [waw-decomp/bro1] 2026-12-07 */
                    "opening: SDL_ResumeAudioStreamDevice");                        /* [waw-decomp/bro1] 2026-12-07 */
    SDL_ResumeAudioStreamDevice(opened);
    BRO_STALL_LABEL(BRO_STALL_DEVICE, "idle: the device opened");                   /* [waw-decomp/bro1] 2026-12-07 */
    return 1;
}

/* [waw-decomp/bro1] 2026-12-08 surround: the output's channels while a device plays (2, 6, 8), else 0: F2's
 * "Mixing for" (any thread; a plain read of an int set under the mixer's lock) */
int bro_sound_output_channels(void);
int bro_sound_output_channels(void)
{
    return SDL_GetAtomicInt(&device_open) ? out_ch : 0;
}

/* [rexglue-native-broaudio] 2026-11-17 the device closed (it took no sound for 2 s, or SDL said it went away): the
 * clock moves the voices on again from now. Called with api_lock held. */
static void drop_device(const char *why)
{
    SDL_AudioStream *gone;

    LOCK();
    gone = device;
    device = NULL;
    SDL_SetAtomicInt(&device_open, 0);
    last_pump = now_seconds();
    UNLOCK();
    SDL_SetAtomicU32(&device_id, 0);
    BRO_STALL_LABEL(BRO_STALL_DEVICE,                                               /* [waw-decomp/bro1] 2026-12-07 */
                    "closing: SDL_DestroyAudioStream (ends SDL's audio thread)");   /* [waw-decomp/bro1] 2026-12-07 */
    if (gone)
        SDL_DestroyAudioStream(gone);   /* not under the mixer's lock: the callback may be waiting for it */
    BRO_STALL_LABEL(BRO_STALL_DEVICE, "idle: the device closed");                   /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[sound] output: %s; voices kept by the clock, a device tried again every 2 s\n", why);
}

/* [rexglue-native-broaudio] 2026-11-17 the watcher's sleep cut short (a device event, a re-start done, the exit) */
static void wake(void)
{
    BRO_STALL_LOCK(BRO_LOCK_SOUND_WATCH, SDL_LockMutex(watch_lock));                /* [waw-decomp/bro1] 2026-12-07 */
    SDL_SignalCondition(watch_wake);
    BRO_STALL_UNLOCK(BRO_LOCK_SOUND_WATCH, SDL_UnlockMutex(watch_lock));            /* [waw-decomp/bro1] 2026-12-07 */
}

/* [rexglue-native-broaudio] 2026-11-17 one of SDL's event watchers (called where SDL posts the event, on the thread
 * that pumps events): the open device went away, or a new playback device appeared. Only flags and a wake here. */
static bool SDLCALL device_event(void *unused, SDL_Event *event)
{
    (void)unused;
    if (event->type == SDL_EVENT_AUDIO_DEVICE_REMOVED) {
        Uint32 open = SDL_GetAtomicU32(&device_id);

        if (open && (Uint32)event->adevice.which == open) {
            SDL_SetAtomicInt(&device_lost, 1);
            wake();
        }
    } else if (event->type == SDL_EVENT_AUDIO_DEVICE_ADDED && !event->adevice.recording) {
        /* [rexglue-native-broaudio] 2026-11-17 not the devices a restart of the same driver lists again (a second try
         * of what just failed, and 4 more ALSA lines) */
        if ((Sint32)((Uint32)SDL_GetTicks() - SDL_GetAtomicU32(&added_quiet_ms)) >= 0) {
            SDL_SetAtomicInt(&device_added, 1);
            wake();
        }
    }
    return true;
}

/* [rexglue-native-broaudio] 2026-11-17 on the main thread (SDL starts and stops its subsystems there), from its event
 * pump: SDL's audio stopped and started again while no device opens, so SDL looks for its drivers and devices anew
 * (a sound server that came up after SDL settled on another driver; a device list made before the output existed).
 * Asked for by the watcher (reinit_why). [rexglue-native-broaudio] 2026-11-17 (main 07:38, 09:05) logged at most once
 * a minute, with why and what the restarts cost this thread (they run in the game's event pump; stop_watch sums them
 * up); when SDL comes back on another driver the watcher tries a device at once (device_added). */
#ifndef _WIN32
static int on_fallback_driver(void);
#endif

static void SDLCALL reinit_on_main(void *unused)
{
    static double said_at = -1e9;
    static Uint64 longest_ns;
    int why = SDL_GetAtomicInt(&reinit_why);

    (void)unused;
    if (!SDL_GetAtomicInt(&watch_quit) && SDL_TryLockMutex(api_lock)) {
        if (bro_stall_on)                                                           /* [waw-decomp/bro1] 2026-12-07 */
            bro_stall_lock_taken(BRO_LOCK_SOUND_API, __FILE__, __LINE__);           /* [waw-decomp/bro1] 2026-12-07 */
        if (sdl_audio_up && !SDL_GetAtomicInt(&device_open)) {
            const char *driver, *was = SDL_GetCurrentAudioDriver();
            char before[32] = "";
            Uint64 t0 = SDL_GetTicksNS(), took;
            double now;

            if (was)
                SDL_strlcpy(before, was, sizeof before);
            BRO_STALL_LABEL(BRO_STALL_DEVICE,                                       /* [waw-decomp/bro1] 2026-12-07 */
                            "restarting SDL's audio (main thread)");                /* [waw-decomp/bro1] 2026-12-07 */
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            sdl_audio_up = SDL_InitSubSystem(SDL_INIT_AUDIO);
            BRO_STALL_LABEL(BRO_STALL_DEVICE, "idle: SDL's audio restarted");       /* [waw-decomp/bro1] 2026-12-07 */
            driver = sdl_audio_up ? SDL_GetCurrentAudioDriver() : SDL_GetError();
            took = SDL_GetTicksNS() - t0;
            if (took > longest_ns)
                longest_ns = took;
            restarts++;
            restart_ns += took;
            now = now_seconds();
            if (now - said_at >= 60.0) {
                said_at = now;
                fprintf(stderr, "[sound] output: SDL's audio started again to look for outputs, as %s (%u times, "
                        "%.1f ms in all; this one %.1f ms, the longest %.1f ms): %s\n",
                        why == RESTART_SOCKET ? "a sound server's socket appeared" :
                        why == RESTART_SICK ? "the open device did not play in step" : "tries kept failing", restarts,
                        restart_ns / 1e6, took / 1e6, longest_ns / 1e6, driver ? driver : "?");
            }
#ifndef _WIN32
            /* the socket's server not taken (SDL back on the same fallback driver: not listening yet?): the socket
             * stays new, so it is tried again (the watcher waits 2 s between), 3 times at most */
            if (!(why == RESTART_SOCKET && sdl_audio_up && driver && SDL_strcmp(driver, before) == 0 &&
                  on_fallback_driver() && ++sock_retries < 3)) {
                sock_mark();
                sock_retries = 0;
            }
#endif
            /* another driver: tried at once; the same one: the devices it lists again are not new */
            if (sdl_audio_up && driver && SDL_strcmp(driver, before) != 0)
                SDL_SetAtomicInt(&device_added, 1);
            else if (sdl_audio_up)
                SDL_SetAtomicU32(&added_quiet_ms, (Uint32)SDL_GetTicks() + 1000u);
        }
        API_UNLOCK();                                                               /* [waw-decomp/bro1] 2026-12-07 */
    }
    SDL_SetAtomicInt(&reinit_pending, 0);
    wake();
}

#ifndef _WIN32
/* [rexglue-native-broaudio] 2026-11-17 (main 07:38) whether SDL fell back: its driver is not the first one it would
 * choose (SDL_GetAudioDriver(0); on Linux PipeWire, then PulseAudio, then ALSA) and SDL_AUDIO_DRIVER doesn't hold it to
 * one. On SDL's first choice, or a driver it is held to, a fresh start comes back to the same driver, whose own device
 * events (a new sink, a new endpoint) and the plain tries already find a new output. (main 09:05) Used for the
 * every-5th-try restart where no socket can be watched, and to tell a socket's server not taken yet. Called with
 * api_lock held and SDL's audio up. */
static int on_fallback_driver(void)
{
    const char *held = SDL_GetHint(SDL_HINT_AUDIO_DRIVER), *now, *first;

    if (held && held[0])
        return 0;
    now = SDL_GetCurrentAudioDriver();
    first = SDL_GetNumAudioDrivers() > 0 ? SDL_GetAudioDriver(0) : NULL;
    return now && first && SDL_strcmp(now, first) != 0;
}
#endif
#endif

/* [rexglue-native-broaudio] 2026-11-17 no device: the voices moved on by the time that has passed (at most a second at
 * a time), into the WAV file if there is one, under the mixer's lock. From DirectSoundDoWork (bro_sound_pump) and,
 * with SDL3, from the watcher, so the clock no longer stops when the game stops calling its sound code. */
static void clock_mix(void)
{
    double now;
    int frames;

    LOCK();
#if defined(BRO_HAVE_SDL3)
    if (device) {
        UNLOCK();
        return;
    }
#endif
    now = now_seconds();
    frames = (int)((now - last_pump) * OUTPUT_RATE);
    if (frames > 0) {
        if (frames > OUTPUT_RATE)
            frames = OUTPUT_RATE;
        last_pump += (double)frames / OUTPUT_RATE;
        if (wav) {
            static float scratch[8 * OUTPUT_RATE];     /* [waw-decomp/bro1] 2026-12-08 surround: up to 7.1 */

            mix(scratch, frames);
        } else {
            mix(NULL, frames);
        }
    }
    UNLOCK();
}
/* the mixer's waiting lines, taken under its lock and written outside it [waw-decomp/bro1] 2026-12-07
 * (BRO_SOUND_CALLBACK_FIX=1) [waw-decomp/bro1] 2026-12-07 */
static void flush_mixer_lines(void)                                                 /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    char lines[MIXER_LINES][MIXER_LINE_CHARS];                                      /* [waw-decomp/bro1] 2026-12-07 */
    unsigned long dropped;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    int count, i;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (!callback_fix)                                                              /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    LOCK();                                                                         /* [waw-decomp/bro1] 2026-12-07 */
    count = mixer_line_count;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    memcpy(lines, mixer_lines, sizeof lines);                                       /* [waw-decomp/bro1] 2026-12-07 */
    dropped = mixer_lines_dropped;                                                  /* [waw-decomp/bro1] 2026-12-07 */
    mixer_line_count = 0;                                                           /* [waw-decomp/bro1] 2026-12-07 */
    mixer_lines_dropped = 0;                                                        /* [waw-decomp/bro1] 2026-12-07 */
    UNLOCK();                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < count; i++)                                                     /* [waw-decomp/bro1] 2026-12-07 */
        fputs(lines[i], stderr);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (dropped)                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[sound] %lu of the mixer's lines left out "                /* [waw-decomp/bro1] 2026-12-07 */
                "(the writer was behind)\n", dropped);                              /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */

#if defined(BRO_HAVE_SDL3)
/* [waw-decomp/bro1] 2026-12-15 how long ago the device last called back. The callback's time is read first and the clock
 * after it: the watcher used the clock it read at the top of its turn, and when the callback ran while the turn was
 * busy (the check of the system's default device every 2 s waits for locks) the difference was below 0, 49 days as an
 * unsigned number, so a working device was closed as "took no sound for 2 s" and opened again every 2 s (run
 * lsur-troina-s71_30, 30 times; "inside the mixer for 4294967.1 s"). */
static Uint32 callback_age_ms(void)
{
    const Uint32 called = SDL_GetAtomicU32(&callback_ms);
    const Sint32 age = (Sint32)((Uint32)SDL_GetTicks() - called);

    return age > 0 ? (Uint32)age : 0u;
}

/* [rexglue-native-broaudio] 2026-11-17 the output's watcher, for the whole session. While a device is open it looks
 * every 0.5 s whether the device still takes sound (the callback ran within 2 s) and whether SDL said it went away;
 * while none is open it moves the voices on by the clock every 0.1 s and tries the default playback device every 2 s
 * (every 5 s once 30 s have gone by without one, [rexglue-native-broaudio] 2026-11-17 every 30 s after 5 minutes; at
 * once when SDL reports a new playback device or comes back on another driver). It sleeps on a condition between
 * those (no busy loop) and ends when stop_watch() sets watch_quit. */
static int SDLCALL watch(void *unused)
{
    double no_device_since = now_seconds(), next_try = no_device_since + 2.0, last_try = no_device_since;
    double next_say = no_device_since + 60.0;
    Uint32 last_wake = (Uint32)SDL_GetTicks();
    unsigned tries = 0, failed_in_a_row = 0;
    int lost_before = 0, slowed = 0;    /* [rexglue-native-broaudio] 2026-11-17 (main 07:38) */
    int busy_said = 0;                  /* [waw-decomp/bro1] 2026-12-07 the busy callback's line written */
    double default_checked = 0.0;       /* [waw-decomp/bro1] 2026-12-08 surround v3 */
    double sick_asked = -1e9;           /* [waw-decomp/bro1] 2026-12-15 the last restart for a device out of step */
    double sick_wait = 5.0;
#ifndef _WIN32
    double sock_seen = 0.0, sock_asked = -1e9;  /* [rexglue-native-broaudio] 2026-11-17 (main 09:05) */
#endif

    (void)unused;
    while (!SDL_GetAtomicInt(&watch_quit)) {
        Uint32 now_ms = (Uint32)SDL_GetTicks();
        double now = now_seconds();
        int have = SDL_GetAtomicInt(&device_open);
        flush_mixer_lines();    /* [waw-decomp/bro1] 2026-12-07 outside every lock (BRO_SOUND_CALLBACK_FIX=1) */

        if (atomic_exchange(&speakers_changed, 0)) {   /* [waw-decomp/bro1] 2026-12-08 surround: a new Speakers choice reopens */
            int reopen;

            API_LOCK();
            reopen = have && speakers_setting() != opened_want;
            if (reopen)
                drop_device("the Speakers choice changed");   /* its line is written outside the mixer's lock */
            API_UNLOCK();
            if (reopen) {
                have = 0;
                no_device_since = last_try = now;
                next_try = now;     /* opened again at once, for the new choice */
                next_say = now + 60.0;
            }
        }
        if (have && now - default_checked >= 2.0) {    /* [waw-decomp/bro1] 2026-12-08 surround v3: did the system default move? */
            int moved;

            default_checked = now;
            API_LOCK();
            {
                const char *name = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);

                /* SDL moves the stream to the new default but keeps its channels: opened again, its count asked anew */
                moved = name && opened_default[0] && SDL_strcmp(name, opened_default) != 0;
            }
            if (moved)
                drop_device("the system default output moved");
            API_UNLOCK();
            if (moved) {
                have = 0;
                no_device_since = last_try = now;
                next_try = now;
                next_say = now + 60.0;
            }
        }

        if (!event_watch_added && SDL_WasInit(SDL_INIT_EVENTS))
            event_watch_added = SDL_AddEventWatch(device_event, NULL);
        if (have) {
            const char *why = NULL;
            /* BRO_SOUND_CALLBACK_FIX=1: a callback inside the mixer 2 s is not the [waw-decomp/bro1] 2026-12-07
             * device's [waw-decomp/bro1] 2026-12-07 */
            int busy = callback_fix && SDL_GetAtomicInt(&callback_inside) &&        /* [waw-decomp/bro1] 2026-12-07 */
                       callback_age_ms() >= 2000u;            /* [waw-decomp/bro1] 2026-12-07 */

            SDL_SetAtomicInt(&device_added, 0);
            if (SDL_GetAtomicInt(&device_lost))
                why = "the device went away";
            /* [waw-decomp/bro1] 2026-12-15 PipeWire (1.0.5) with another program joining at a small buffer: the stream is
             * asked for a whole buffer every graph cycle (8 times real time), and a device opened after that in this
             * process is never asked at all (runs m15lsur-troina-*). Opening again doesn't help, SDL's audio started
             * anew does (a new connection to the server). */
            else if (SDL_GetAtomicInt(&device_ahead))
                why = "the device took sound faster than it plays";
            /* a stall of this thread too (a suspend, a debugger) says nothing about the device: not judged then */
            else if (now_ms - last_wake < 1500u &&                                  /* [waw-decomp/bro1] 2026-12-07 */
                     callback_age_ms() >= 2000u && !busy)     /* [waw-decomp/bro1] 2026-12-07 */
                why = "the device took no sound for 2 s";
            else if (busy && !busy_said) {                                          /* [waw-decomp/bro1] 2026-12-07 */
                /* [waw-decomp/bro1] 2026-12-07 once a time: the callback is in BRO's mixer, SDL's device is fine */
                busy_said = 1;                                                      /* [waw-decomp/bro1] 2026-12-07 */
                fprintf(stderr, "[sound] output: the callback has been inside "     /* [waw-decomp/bro1] 2026-12-07 */
                        "the mixer for %.1f s: the device is kept "                 /* [waw-decomp/bro1] 2026-12-07 */
                        "(BRO_SOUND_CALLBACK_FIX=1)\n",                             /* [waw-decomp/bro1] 2026-12-07 */
                        (callback_age_ms()) / 1000.0);        /* [waw-decomp/bro1] 2026-12-07 */
            }                                                                       /* [waw-decomp/bro1] 2026-12-07 */
            if (callback_age_ms() < 2000u)                    /* [waw-decomp/bro1] 2026-12-07 */
                busy_said = 0;                                                      /* [waw-decomp/bro1] 2026-12-07 */
            if (why) {
                API_LOCK();                                                         /* [waw-decomp/bro1] 2026-12-07 */
                drop_device(why);
                API_UNLOCK();                                                       /* [waw-decomp/bro1] 2026-12-07 */
                no_device_since = last_try = now;
                next_try = now;     /* tried again at once, then every 2 s */
                next_say = now + 60.0;
                tries = failed_in_a_row = 0;
                have = 0;
                lost_before = 1;
                slowed = 0;
                /* [waw-decomp/bro1] 2026-12-15 out of step, or never asked for sound: SDL's audio started again first
                 * (on the main thread, 20-30 ms), then the device; at most every 5 s, then 10, 20 ... 60 s */
                if (SDL_GetAtomicInt(&device_ahead) || SDL_GetAtomicU32(&device_calls) == 0u) {
                    if (now - sick_asked > 120.0)
                        sick_wait = 5.0;
                    if (now - sick_asked >= sick_wait && SDL_CompareAndSwapAtomicInt(&reinit_pending, 0, 1)) {
                        if (sick_asked > 0.0 && sick_wait < 60.0)
                            sick_wait *= 2.0;
                        sick_asked = now;
                        SDL_SetAtomicInt(&reinit_why, RESTART_SICK);
                        if (!SDL_RunOnMainThread(reinit_on_main, NULL, false))
                            SDL_SetAtomicInt(&reinit_pending, 0);
                    }
                }
            }
        }
        if (!have) {
            /* [waw-decomp/bro1] 2026-12-15 not while SDL's audio is about to be started again (2 s at most) */
            int due = now >= next_try && !(SDL_GetAtomicInt(&reinit_pending) && now - sick_asked < 2.0);

            clock_mix();
            if (due || (SDL_GetAtomicInt(&device_added) && now - last_try >= 0.5)) {
                char why[256] = "";
                int opened, ask_reinit = 0;

                SDL_SetAtomicInt(&device_added, 0);
                tries++;
                last_try = now;
                if (due) {
                    double without = now - no_device_since;

                    /* [rexglue-native-broaudio] 2026-11-17 (main 07:38) every 30 s after 5 minutes: fewer tries, so
                     * fewer of the lines a driver prints for each one that fails (ALSA: 4) */
                    next_try = now + (without < 30.0 ? 2.0 : without < 300.0 ? 5.0 : 30.0);
                    if (without >= 300.0 && !slowed) {
                        slowed = 1;
                        fprintf(stderr, "[sound] output: no device for 5 min: tries slowed to every 30 s\n");
                    }
                }
                API_LOCK();                                                         /* [waw-decomp/bro1] 2026-12-07 */
                opened = open_device(why, sizeof why);
                /* [rexglue-native-broaudio] 2026-11-17 (main 07:38, 09:05) SDL's audio started again (on the main
                 * thread) after every 5th scheduled try in a row that failed with SDL's audio up, only: after this
                 * session's device went away (the driver's link to a restarted server may be what died), or, on
                 * Linux, on a fallback driver where no server socket can be watched. A socket that appears asks for
                 * one below, at once. Never for the tries a device event asked for. */
                if (!opened && due) {
                    failed_in_a_row++;
                    if (sdl_audio_up && failed_in_a_row % 5 == 0) {
                        if (lost_before)
                            ask_reinit = 1;
#ifndef _WIN32
                        else if (!sock_watched && on_fallback_driver())
                            ask_reinit = 1;
#endif
                    }
                }
                API_UNLOCK();                                                       /* [waw-decomp/bro1] 2026-12-07 */
                if (opened) {
                    fprintf(stderr, "[sound] output: SDL3 device opened after %.1f s without one (%u tries)\n",
                            now - no_device_since, tries);
                    failed_in_a_row = 0;
                } else {
                    if (now >= next_say) {
                        next_say = now + 60.0;
                        fprintf(stderr, "[sound] output: still no device after %.0f s (%u tries): %s\n",
                                now - no_device_since, tries, why);
                    }
                    if (ask_reinit && SDL_CompareAndSwapAtomicInt(&reinit_pending, 0, 1)) {
                        SDL_SetAtomicInt(&reinit_why, RESTART_TRIES);
                        if (!SDL_RunOnMainThread(reinit_on_main, NULL, false))
                            SDL_SetAtomicInt(&reinit_pending, 0);
                    }
                }
            }
#ifndef _WIN32
            /* [rexglue-native-broaudio] 2026-11-17 (main 09:05) a sound server's socket that appeared (or was made
             * anew) since SDL's audio last started: once it has been there 0.5 s (the server listening), SDL's audio
             * is started again so SDL can pick that server; 2 s at least between two such asks */
            if (sock_watched && !SDL_GetAtomicInt(&device_open)) {
                int fresh;

                API_LOCK();                                                         /* [waw-decomp/bro1] 2026-12-07 */
                fresh = sdl_audio_up ? sock_new() : 0;
                API_UNLOCK();                                                       /* [waw-decomp/bro1] 2026-12-07 */
                if (!fresh) {
                    sock_seen = 0.0;
                } else if (sock_seen == 0.0) {
                    sock_seen = now;
                } else if (now - sock_seen >= 0.5 && now - sock_asked >= 2.0 &&
                           SDL_CompareAndSwapAtomicInt(&reinit_pending, 0, 1)) {
                    sock_asked = now;
                    SDL_SetAtomicInt(&reinit_why, RESTART_SOCKET);
                    if (!SDL_RunOnMainThread(reinit_on_main, NULL, false))
                        SDL_SetAtomicInt(&reinit_pending, 0);
                }
            }
#endif
        }
        last_wake = now_ms;
        BRO_STALL_LABEL(BRO_STALL_DEVICE,                                           /* [waw-decomp/bro1] 2026-12-07 */
                        "sleeping: the watcher's wait (0.5 s, or 0.1 s)");          /* [waw-decomp/bro1] 2026-12-07 */
        BRO_STALL_LOCK(BRO_LOCK_SOUND_WATCH, SDL_LockMutex(watch_lock));            /* [waw-decomp/bro1] 2026-12-07 */
        if (!SDL_GetAtomicInt(&watch_quit)) {                                       /* [waw-decomp/bro1] 2026-12-07 */
            /* [waw-decomp/bro1] 2026-12-07 let go of while it waits */
            BRO_STALL_UNLOCK(BRO_LOCK_SOUND_WATCH, (void)0);                        /* [waw-decomp/bro1] 2026-12-07 */
            SDL_WaitConditionTimeout(watch_wake, watch_lock, SDL_GetAtomicInt(&device_open) ? 500 : 100);
            if (bro_stall_on)                                                       /* [waw-decomp/bro1] 2026-12-07 */
                bro_stall_lock_taken(BRO_LOCK_SOUND_WATCH, __FILE__, __LINE__);     /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */
        BRO_STALL_UNLOCK(BRO_LOCK_SOUND_WATCH, SDL_UnlockMutex(watch_lock));        /* [waw-decomp/bro1] 2026-12-07 */
        BRO_STALL_LABEL(BRO_STALL_DEVICE,                                           /* [waw-decomp/bro1] 2026-12-07 */
                        "watching: the last callback, the tries, the clock");       /* [waw-decomp/bro1] 2026-12-07 */
    }
    return 0;
}

/* [rexglue-native-broaudio] 2026-11-17 at exit (atexit, registered once the watcher runs): the watcher told to stop,
 * woken and waited for, so it ends cleanly and touches nothing while the program tears down. The device is left as it
 * was (as before). The locks are kept: the program is ending, and a late callback may still take the mixer's. */
static void stop_watch(void)
{
    SDL_Thread *thread = watch_thread;

    if (!thread)
        return;
    SDL_SetAtomicInt(&watch_quit, 1);
    wake();
    SDL_WaitThread(thread, NULL);
    watch_thread = NULL;
    if (event_watch_added)
        SDL_RemoveEventWatch(device_event, NULL);
    fprintf(stderr, "[sound] output: the device watcher stopped\n");
    /* [rexglue-native-broaudio] 2026-11-17 (main 09:05) */
    fprintf(stderr, "[sound] output: SDL's audio was started again %u times this session, %.1f ms on the main thread "
            "in all\n", restarts, restart_ns / 1e6);
}
#endif

static void start(void)
{
    const char *path = bro_getenv_utf8("BRO_SOUND_WAV");  /* getenv: ANSI [waw-decomp/bro1] 2026-12-07 */
#if defined(BRO_HAVE_SDL3)
    static SDL_AtomicInt claimed;   /* [rexglue-native-broaudio] 2026-11-17 one thread starts the output */
    char why[256] = "";

    if (started || !SDL_CompareAndSwapAtomicInt(&claimed, 0, 1))
        return;
#else
    if (started)
        return;
#endif
    started = 1;
    read_volumes();                 /* [waw-decomp/bro1] */
    read_switches();                /* [waw-decomp/bro1] 2026-12-01 */
    atexit(sound_summary);          /* [waw-decomp/bro1] 2026-12-01 */
    muted = getenv("BRO_SOUND_MUTE") && getenv("BRO_SOUND_MUTE")[0] == '1';
    tracing = getenv("BRO_SOUND_TRACE") && getenv("BRO_SOUND_TRACE")[0] == '1';
    /* the WAV's path as UTF-8 on Windows too: getenv and fopen took ANSI [waw-decomp/bro1] 2026-12-07 */
    if (path && path[0] && (wav = bro_fopen_utf8(path, "wb")) != NULL)               /* [waw-decomp/bro1] 2026-12-07 */
        write_wav_header(0);
#if defined(BRO_HAVE_SDL3)
    /* [rexglue-native-broaudio] 2026-11-17 the first device opened here, as before; else the watcher tries again */
    mixer_lock();
    sock_paths();       /* [rexglue-native-broaudio] 2026-11-17 (main 09:05) */
    api_lock = SDL_CreateMutex();
    watch_lock = SDL_CreateMutex();
    watch_wake = SDL_CreateCondition();
    LOCK();
    last_pump = now_seconds();  /* a DirectSoundDoWork on another thread while the device opens counts from here */
    UNLOCK();
    API_LOCK();                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    open_device(why, sizeof why);
    API_UNLOCK();                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[sound] output: %s%s%s\n", device ? "SDL3 device opened"
            : "no device (voices kept by the clock; tried again every 2 s)",
            muted ? ", muted" : "", wav ? ", also to the WAV file" : "");
    if (!device)
        fprintf(stderr, "[sound] output: no device yet: %s\n", why);
    LOCK();
    last_pump = now_seconds();
    UNLOCK();
    if (api_lock && watch_lock && watch_wake && (watch_thread = SDL_CreateThread(watch, "bro_sound_watch", NULL)))
        atexit(stop_watch);
    else
        fprintf(stderr, "[sound] output: the device watcher didn't start (%s): no other device will be tried\n",
                SDL_GetError());
#else
    fprintf(stderr, "[sound] output: none in this build (voices kept by the clock)%s%s\n", muted ? ", muted" : "",
            wav ? ", mix to the WAV file" : "");
    last_pump = now_seconds();
#endif
}

void bro_sound_pump(void)
{
    start();
#if defined(BRO_HAVE_SDL3)
    if (SDL_GetAtomicInt(&device_open))
        return;     /* the device's callback mixes (no lock taken here, as before) */
#endif
    clock_mix();    /* [rexglue-native-broaudio] 2026-11-17 the clock's mixing, now shared with the watcher */
    flush_mixer_lines();    /* [waw-decomp/bro1] 2026-12-07 its lines, outside the lock (BRO_SOUND_CALLBACK_FIX=1) */
}

/* ---- buffers ---- */

static struct voice *voice_of(uint32_t object)
{
    uint32_t n;

    if (!object || MEM32(object) != BUFFER_MAGIC)
        return NULL;
    n = MEM32(object + 4);
    return n < MAX_VOICES && voices[n].used && voices[n].object == object ? &voices[n] : NULL;
}

/* DSBUFFERDESC {size, flags, buffer bytes, format, mix bins, input mix bin}; some layouts put a reserved word before
 * the format, so the format is taken from +0x0C, else +0x10, whichever is a WAVEFORMATEX this mixer reads. */
uint32_t bro_sound_create_buffer(uint32_t desc, uint32_t out)
{
    struct format f;
    uint32_t object, bytes;
    int n;

    start();
    if (!desc || !out)
        return E_INVALIDARG;
    for (n = 0; n < MAX_VOICES && voices[n].used; n++)
        ;
    /* [waw-decomp/bro1] 2026-12-01 S5 (BRO-32BIT-AUDIT 3.2): a full table is said once. Slots are never given back:
     * the game's only buffer Release (0x003C63B7) is reached only from CDirectSound_Release, and IDirectSound_Release
     * (0x003C63A1, a stand-in) is called only by XHV voice chat (0x000E0FFC, 0x000E186B), so no SP path frees one. */
    if (n == MAX_VOICES) {
        static int said;

        if (!said++)
            fprintf(stderr, "[sound] CreateSoundBuffer: ALL %d BUFFER SLOTS IN USE (%lu made); this buffer and any "
                    "later one fail with E_OUTOFMEMORY\n", MAX_VOICES, buffers_made);
        return E_OUTOFMEMORY;
    }
    if (!(object = xbox_HeapAlloc(BUFFER_BYTES, 16)))
        return E_OUTOFMEMORY;
    memset(&voices[n], 0, sizeof voices[n]);
    if (!read_format(MEM32(desc + 0x0C), &f) && !read_format(MEM32(desc + 0x10), &f))
        memset(&f, 0, sizeof f);
    bytes = MEM32(desc + 8);
    LOCK();
    voices[n].used = 1;
    voices[n].object = object;
    voices[n].format = f;
    voices[n].gain = 1.0f;
    voices[n].headroom = gain_of(-(int32_t)start_headroom(MEM32(desc + 4), 0));   /* DSBUFFERDESC flags */
    voices[n].spot.mode = NOT_PLACED;
    voices[n].spot.left = voices[n].spot.right = 1.0f;
    voices[n].cached_block = -1;
    if (bytes && bytes < (64u << 20) && (voices[n].data = xbox_HeapAlloc(bytes, 16)) != 0) {
        memset((void *)(uintptr_t)XBOX_PTR(voices[n].data), f.tag == WAVE_FORMAT_PCM && f.bits == 8 ? 128 : 0,
               bytes);
        voices[n].bytes = bytes;
    }
    UNLOCK();
    MEM32(object + 0) = BUFFER_MAGIC;
    MEM32(object + 4) = (uint32_t)n;
    MEM32(out) = object;
    if (buffers_made++ < 8)
        fprintf(stderr, "[sound] buffer %d (0x%08X): format %u, %u channel(s), %u Hz, %u bytes of its own\n", n, object,
                f.tag, f.channels, f.rate, bytes);
    return S_OK;
}

uint32_t bro_sound_buffer_set_format(uint32_t buffer, uint32_t format)
{
    struct voice *v = voice_of(buffer);
    struct format f;

    if (!v)
        return E_INVALIDARG;
    if (!read_format(format, &f)) {
        /* [waw-decomp/bro1] 2026-12-08 surround v3 (f2-function's region fix): the old format was kept, so the next
         * sound's bytes were read with the old channel count, rate and codec (noise, wrong pitch). Now the voice stops
         * with no format (Play refuses rate 0, frames_of gives 0) until a readable one comes. NSL's builder
         * (sub_000C7300) only ever sets PCM 8/16 or Xbox ADPCM, so this is hit only by a channel mask of more than 2
         * channels, none, or a rate under 1000 Hz: each such format is logged once (up to 16) so runs list them. */
        static uint32_t seen[16];
        static int nseen, said_none;
        const uint32_t key = (uint32_t)MEM16(format) << 16 ^ (uint32_t)MEM16(format + 2) << 12 ^ MEM32(format + 4);
        int k, fresh = format != 0;

        LOCK();
        memset(&v->format, 0, sizeof v->format);
        v->playing = 0;
        v->cached_block = -1;
        for (k = 0; k < nseen && fresh; k++)
            fresh = seen[k] != key;
        if (fresh && nseen < 16)
            seen[nseen++] = key;
        else
            fresh = 0;
        UNLOCK();
        if (fresh)  /* outside the mixer's lock */
            fprintf(stderr, "[sound] a buffer format this mixer can't play, voice kept silent: tag %u, %u channel(s), "
                    "%u Hz, %u bits, block %u (buffer 0x%08X)\n", MEM16(format), MEM16(format + 2), MEM32(format + 4),
                    MEM16(format + 14), MEM16(format + 12), buffer);
        else if (!format && !said_none++)
            fprintf(stderr, "[sound] SetFormat with no format: voice kept silent\n");
        return S_OK;
    }
    LOCK();
    v->format = f;
    v->cached_block = -1;
    UNLOCK();
    return S_OK;
}

uint32_t bro_sound_buffer_set_data(uint32_t buffer, uint32_t data, uint32_t bytes)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->data = data;
    v->bytes = data ? bytes : 0;
    v->play_start = v->play_length = v->loop_start = v->loop_length = 0;
    v->position = 0.0;
    v->cached_block = -1;
    if (!v->data)
        v->playing = 0;
    UNLOCK();
    trace("v%u data %08X, %u bytes", MEM32(buffer + 4), data, bytes);
    return S_OK;
}

uint32_t bro_sound_buffer_play(uint32_t buffer, uint32_t flags)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->looping = (flags & DSBPLAY_LOOPING) != 0;
    v->release = 0;
    v->paused = 0;
    v->playing = v->data != 0 && v->format.rate != 0;
    UNLOCK();
    trace("v%u play%s at sample %u (region %u+%u), volume %.3f, headroom %.3f, 3D %d", MEM32(buffer + 4),
          v->looping ? " looping" : "", (uint32_t)v->position, v->play_start, v->play_length, v->gain, v->headroom,
          v->spot.mode);
    if (plays++ < 8)
        fprintf(stderr, "[sound] play buffer %u: %u bytes, format %u, %u Hz%s\n", MEM32(buffer + 4), v->bytes,
                v->format.tag, v->format.rate, v->looping ? ", looping" : "");
    return S_OK;
}

uint32_t bro_sound_buffer_stop(uint32_t buffer, uint32_t flags)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    if (flags & DSBSTOPEX_RELEASEWAVEFORM)
        v->release = 1;     /* play out to the end of the region, without looping */
    else
        v->playing = 0;
    UNLOCK();
    trace("v%u stop%s at sample %u", MEM32(buffer + 4), flags & DSBSTOPEX_RELEASEWAVEFORM ? " (release)" : "",
          (uint32_t)v->position);
    return S_OK;
}

uint32_t bro_sound_buffer_pause(uint32_t buffer, uint32_t pause)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->paused = pause == 1;     /* DSBPAUSE_PAUSE */
    UNLOCK();
    return S_OK;
}

uint32_t bro_sound_buffer_get_status(uint32_t buffer, uint32_t out)
{
    struct voice *v = voice_of(buffer);
    uint32_t status = 0;

    bro_sound_pump();
    if (v) {
        LOCK();
        if (v->playing)
            status = DSBSTATUS_PLAYING | (v->looping && !v->release ? DSBSTATUS_LOOPING : 0) |
                     (v->paused ? DSBSTATUS_PAUSED : 0);
        UNLOCK();
    }
    if (out)
        MEM32(out) = status;
    return v ? S_OK : E_INVALIDARG;
}

uint32_t bro_sound_buffer_set_position(uint32_t buffer, uint32_t offset)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->position = frames_of(&v->format, offset);
    UNLOCK();
    trace("v%u position %u bytes", MEM32(buffer + 4), offset);
    return S_OK;
}

/* hundredths of a decibel, 0 down to -10000 */
uint32_t bro_sound_buffer_set_volume(uint32_t buffer, uint32_t volume)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->gain = gain_of((int32_t)volume);
    UNLOCK();
    trace("v%u volume %d", MEM32(buffer + 4), (int32_t)volume);
    return S_OK;
}

uint32_t bro_sound_buffer_set_frequency(uint32_t buffer, uint32_t hertz)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->frequency = hertz > 200000 ? 0 : hertz;
    UNLOCK();
    return S_OK;
}

uint32_t bro_sound_buffer_set_loop_region(uint32_t buffer, uint32_t start, uint32_t length)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->loop_start = frames_of(&v->format, start);
    v->loop_length = frames_of(&v->format, length);
    UNLOCK();
    return S_OK;
}

uint32_t bro_sound_buffer_set_play_region(uint32_t buffer, uint32_t start, uint32_t length)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->play_start = frames_of(&v->format, start);
    v->play_length = frames_of(&v->format, length);
    /* A stopped voice given a new region starts it from its beginning; before, a region earlier in the data than
     * the last one kept the old position and played the wrong sound, or nothing. */
    if (!v->playing || v->position < v->play_start ||
        (v->play_length && v->position >= (double)v->play_start + v->play_length))
        v->position = v->play_start;
    UNLOCK();
    trace("v%u region %u+%u bytes", MEM32(buffer + 4), start, length);
    return S_OK;
}

/* hundredths of a decibel of attenuation, 0 to 10000 */
uint32_t bro_sound_buffer_set_headroom(uint32_t buffer, uint32_t headroom)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->headroom = gain_of(-(int32_t)(headroom > 10000 ? 10000 : headroom));
    headroom_set_calls++;
    UNLOCK();
    trace("v%u headroom %u", MEM32(buffer + 4), headroom);
    return S_OK;
}

/* DSMIXBINS {count, pairs}; a pair is {mix bin, volume}. Logged only for now.
 * [waw-decomp/bro1] 2026-12-01 kept too (read_bins); used with BRO_SOUND_MIXBINS=1 (bin_mask). */
uint32_t bro_sound_buffer_set_mix_bins(uint32_t buffer, uint32_t bins)
{
    static int shown;
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    read_bins(&v->bins, bins, 1);
    UNLOCK();
    if (bins && shown < 12) {
        uint32_t count = MEM32(bins), pairs = MEM32(bins + 4), k;
        char text[256] = "";
        size_t at = 0;

        shown++;
        for (k = 0; k < count && k < 8 && pairs && at < sizeof text - 32; k++)
            at += (size_t)snprintf(text + at, sizeof text - at, " %u:%d", MEM32(pairs + 8 * k),
                                   (int32_t)MEM32(pairs + 8 * k + 4));
        fprintf(stderr, "[sound] mix bins of buffer %u: %u bin(s)%s\n", MEM32(buffer + 4), count, text);
    }
    return S_OK;
}

/* DS3DBUFFER {size, position, velocity, inside and outside cone angles, cone orientation, cone outside volume,
 * min distance, max distance, mode, ...} ([waw-decomp/bro1] 2026-12-01 read by read_3d, shared with the streams) */
uint32_t bro_sound_buffer_set_3d(uint32_t buffer, uint32_t params)
{
    static int shown;
    struct voice *v = voice_of(buffer);
    struct spot *p;
    int read;

    if (!v)
        return E_INVALIDARG;
    p = &v->spot;
    LOCK();
    read = read_3d(p, params);
    UNLOCK();
    if (!read) {
        if (shown++ < 8)
            fprintf(stderr, "[sound] 3D buffer %u: parameters of size %u, not read\n", MEM32(buffer + 4),
                    params ? MEM32(params) : 0);
        return S_OK;
    }
    if (shown++ < 8)
        fprintf(stderr, "[sound] 3D buffer %u: size %u, at %.1f %.1f %.1f, distance %.1f..%.1f, mode %d -> %.2f "
                "%.2f\n", MEM32(buffer + 4), MEM32(params), p->where[0], p->where[1], p->where[2], p->min_distance,
                p->max_distance, p->mode, p->left, p->right);
    trace("v%u 3D at %.1f %.1f %.1f, %.1f..%.1f, mode %d", MEM32(buffer + 4), p->where[0], p->where[1], p->where[2],
          p->min_distance, p->max_distance, p->mode);
    return S_OK;
}

uint32_t bro_sound_buffer_set_mode(uint32_t buffer, uint32_t mode)
{
    struct voice *v = voice_of(buffer);

    if (!v)
        return E_INVALIDARG;
    LOCK();
    v->spot.mode = mode <= DS3DMODE_DISABLE ? (int)mode : (int)DS3DMODE_NORMAL;
    place(&v->spot);
    UNLOCK();
    trace("v%u 3D mode %u", MEM32(buffer + 4), mode);
    return S_OK;
}

/* [waw-decomp/bro1] 2026-12-01 IDirectSoundBuffer_SetRolloffCurve(buffer, pflPoints, dwPointCount, dwApply): the
 * game gives every 3D voice of its pool an 11-point curve 1.0, 0.9 .. 0.0 (0x8BECD4). Used by place() with
 * BRO_SOUND_ROLLOFF_CURVE. */
uint32_t bro_sound_buffer_set_rolloff(uint32_t buffer, uint32_t points, uint32_t count)
{
    static int shown;
    struct voice *v = voice_of(buffer);
    int kept;

    if (!v)
        return E_INVALIDARG;
    LOCK();
    kept = read_curve(&v->spot, points, count);
    UNLOCK();
    if (shown++ < 4)
        fprintf(stderr, "[sound] rolloff curve of buffer %u: %u point(s)%s, %.2f .. %.2f\n", MEM32(buffer + 4), count,
                kept ? "" : ", not kept", kept ? v->spot.curve[0] : 0.0, kept ? v->spot.curve[count - 1] : 0.0);
    trace("v%u rolloff curve %u point(s) at %08X", MEM32(buffer + 4), count, points);
    return S_OK;
}

/* ---- the listener ---- */

/* [waw-decomp/bro1] 2026-12-01 P9: 1 when a part given with this apply flag waits for the commit */
static int held_for_commit(uint32_t apply)
{
    if (deferred_setting < 0) {
        const char *v = getenv("BRO_SOUND_DEFERRED");

        deferred_setting = !(v && v[0] == '0');
    }
    return deferred_setting && (apply & 0xFFu) == DS3D_DEFERRED;
}

void bro_sound_listener_position(uint32_t x, uint32_t y, uint32_t z, uint32_t apply)
{
    static int shown;
    const int held = held_for_commit(apply);

    LOCK();
    if (held) {
        pending_position[0] = as_float(x);
        pending_position[1] = as_float(y);
        pending_position[2] = as_float(z);
        pending_parts |= PENDING_POSITION;
    } else {
        listener[0] = as_float(x);
        listener[1] = as_float(y);
        listener[2] = as_float(z);
        place_all();
        if ((apply & 0xFFu) == DS3D_DEFERRED && bro_viewstate_on())
            listener_half = 1;
    }
    UNLOCK();
    if (shown++ < 3)
        fprintf(stderr, "[sound] listener at %.1f %.1f %.1f\n", listener[0], listener[1], listener[2]);
}

void bro_sound_listener_orientation(uint32_t front_x, uint32_t front_y, uint32_t front_z, uint32_t top_x,
                                    uint32_t top_y, uint32_t top_z, uint32_t apply)
{
    static int shown;
    float front[3] = {as_float(front_x), as_float(front_y), as_float(front_z)};
    float top[3] = {as_float(top_x), as_float(top_y), as_float(top_z)};
    const int held = held_for_commit(apply);

    if (dot3(front, front) < 1e-8f || dot3(top, top) < 1e-8f)
        return;
    LOCK();
    if (held) {
        memcpy(pending_front, front, sizeof front);
        memcpy(pending_top, top, sizeof top);
        pending_parts |= PENDING_ORIENTATION;
    } else {
        memcpy(listener_front, front, sizeof front);
        memcpy(listener_top, top, sizeof top);
        place_all();
        if ((apply & 0xFFu) == DS3D_DEFERRED && bro_viewstate_on())
            listener_half = 1;
    }
    UNLOCK();
    if (shown++ < 3)
        fprintf(stderr, "[sound] listener facing %.2f %.2f %.2f, top %.2f %.2f %.2f\n", front[0], front[1], front[2],
                top[0], top[1], top[2]);
}

/* [waw-decomp/bro1] 2026-12-01 P9: IDirectSound_CommitDeferredSettings (0x003C8F89): the listener's deferred parts in
 * at once, and every voice placed from the whole of it. With BRO_VIEWSTATE_CHECK=1, the mixes that ran with a
 * half-set listener since the last commit (BRO_SOUND_DEFERRED=0 only; none can with the commit) are reported. */
void bro_sound_commit_deferred(void)
{
    static struct bro_viewstate_slot vs_listener = { .name = "sound listener (bro_sound.c)" };
    unsigned long torn;

    LOCK();
    if (pending_parts & PENDING_POSITION)
        memcpy(listener, pending_position, sizeof listener);
    if (pending_parts & PENDING_ORIENTATION) {
        memcpy(listener_front, pending_front, sizeof listener_front);
        memcpy(listener_top, pending_top, sizeof listener_top);
    }
    if (pending_parts)
        place_all();
    pending_parts = 0;
    torn = half_mixes;
    half_mixes = 0;
    listener_half = 0;
    UNLOCK();
    if (torn && bro_viewstate_on()) {
        char what[160];

        snprintf(what, sizeof what, "%lu mixes on the audio thread ran between the listener's first deferred "
                 "part and the commit: a half-set listener can be mixed (parts applied one by one)", torn);
        bro_viewstate_mismatch_kind(&vs_listener, BRO_MISMATCH_THREAD, what);
    }
}

/* ---- streams ---- */

/* The stream's voice, made on first use (a volume can come before the first packet); NULL if out of range. */
static struct stream_voice *stream_voice(int stream)
{
    struct stream_voice *made;

    if (stream < 0 || stream >= MAX_STREAMS)
        return NULL;
    if (streams[stream])
        return streams[stream];
    if (!(made = calloc(1, sizeof *made)))
        return NULL;
    made->gain = 1.0f;
    made->headroom = 1.0f;
    made->spot.mode = NOT_PLACED;       /* [waw-decomp/bro1] 2026-12-01 2D until the game places it */
    made->spot.left = made->spot.right = 1.0f;
    LOCK();
    streams[stream] = made;
    UNLOCK();
    return made;
}

void bro_sound_stream_packet(int stream, uint32_t format, uint32_t data, uint32_t bytes)
{
    struct format f;
    struct stream_voice *s;
    uint32_t frames, i;

    start();
    if (stream < 0 || stream >= MAX_STREAMS || !data || !bytes)
        return;
    if (!read_format(format, &f)) {
        static int said;

        if (said++ < 8)
            fprintf(stderr, "[sound] stream %d: a packet of %u bytes in a format not read (at 0x%08X: tag %u)\n",
                    stream, bytes, format, format ? MEM16(format) : 0);
        return;
    }
    if (!(s = stream_voice(stream)))
        return;
    frames = frames_of(&f, bytes);
    BRO_STALL_LABEL(BRO_STALL_REFILL,                                               /* [waw-decomp/bro1] 2026-12-07 */
                    "refilling: a stream packet decoded into its ring");            /* [waw-decomp/bro1] 2026-12-07 */
    LOCK();
    if (s->count + frames > s->capacity && s->capacity < STREAM_RING_MOST) {
        /* grow the ring (in order, from its head) so the packet fits */
        uint32_t want = s->capacity ? s->capacity : STREAM_RING_FRAMES, k;
        float (*grown)[2];

        while (want < s->count + frames && want < STREAM_RING_MOST)
            want *= 2;
        if (want > STREAM_RING_MOST)
            want = STREAM_RING_MOST;
        if ((grown = malloc(sizeof *grown * want)) != NULL) {
            for (k = 0; k < s->count; k++) {
                grown[k][0] = s->ring[(s->head + k) % s->capacity][0];
                grown[k][1] = s->ring[(s->head + k) % s->capacity][1];
            }
            free(s->ring);
            s->ring = grown;
            s->capacity = want;
            s->head = 0;
        }
    }
    s->rate = f.rate;
    for (i = 0; i < frames && s->count < s->capacity; i++) {
        uint32_t at = (s->head + s->count) % s->capacity;
        float l, r;

        if (f.tag == WAVE_FORMAT_XBOX_ADPCM) {
            static int16_t block[2][ADPCM_BLOCK_FRAMES];

            if (i % ADPCM_BLOCK_FRAMES == 0)
                decode_adpcm_block((const uint8_t *)(uintptr_t)XBOX_PTR(data + i / ADPCM_BLOCK_FRAMES *
                                                                         ADPCM_BLOCK_BYTES * f.channels),
                                   f.channels, block);
            l = block[0][i % ADPCM_BLOCK_FRAMES] / 32768.0f;
            r = f.channels == 2 ? block[1][i % ADPCM_BLOCK_FRAMES] / 32768.0f : l;
        } else if (f.bits == 16) {
            l = (int16_t)MEM16(data + i * f.block_align) / 32768.0f;
            r = f.channels == 2 ? (int16_t)MEM16(data + i * f.block_align + 2) / 32768.0f : l;
        } else {
            l = (MEM8(data + i * f.block_align) - 128) / 128.0f;
            r = f.channels == 2 ? (MEM8(data + i * f.block_align + 1) - 128) / 128.0f : l;
        }
        s->ring[at][0] = l;
        s->ring[at][1] = r;
        s->count++;
        if (fabsf(l) > s->peak)
            s->peak = fabsf(l);
    }
    s->dropped += frames - i;
    UNLOCK();
    BRO_STALL_LABEL(BRO_STALL_REFILL, "idle: the last stream packet queued");       /* [waw-decomp/bro1] 2026-12-07 */
    if (s->packets++ < 4)
        fprintf(stderr, "[sound] stream %d: packet of %u bytes, format %u, %u channel(s), %u Hz: %u frames, %u kept "
                "(ring %u), peak so far %.2f\n", stream, bytes, f.tag, f.channels, f.rate, frames, i, s->count, s->peak);
}

void bro_sound_stream_volume(int stream, int32_t volume)
{
    static int shown;
    struct stream_voice *s = stream_voice(stream);

    if (!s)
        return;
    LOCK();
    s->gain = gain_of(volume);
    UNLOCK();
    if (shown++ < 8)
        fprintf(stderr, "[sound] stream %d: volume %d\n", stream, volume);
}

/* [waw-decomp/bro1] 2026-12-01 a stream made with DSSTREAMDESC flags: its starting headroom by them (as 0x003C8C12) */
void bro_sound_stream_created(int stream, uint32_t flags)
{
    struct stream_voice *s;

    start();
    if (!(s = stream_voice(stream)))
        return;
    LOCK();
    s->headroom = gain_of(-(int32_t)start_headroom(flags, 1));
    UNLOCK();
}

void bro_sound_stream_headroom(int stream, uint32_t headroom)
{
    static int shown;
    struct stream_voice *s = stream_voice(stream);

    if (!s)
        return;
    LOCK();
    s->headroom = gain_of(-(int32_t)(headroom > 10000 ? 10000 : headroom));
    headroom_set_calls++;
    UNLOCK();
    if (shown++ < 8)
        fprintf(stderr, "[sound] stream %d: headroom %u\n", stream, headroom);
}

/* [waw-decomp/bro1] 2026-12-01 C3: a stream slot given back (bro_media.c) or taken again: its voice silent and as
 * stream_voice() makes it (gain, headroom, 3D place and curve, mix bins, counters); the ring stays for reuse. */
void bro_sound_stream_reset(int stream)
{
    struct stream_voice *s;

    if (stream < 0 || stream >= MAX_STREAMS || !(s = streams[stream]))
        return;
    LOCK();
    s->head = s->count = 0;
    s->fraction = 0.0;
    s->rate = 0;
    s->gain = 1.0f;
    s->headroom = 1.0f;
    s->peak = 0.0f;
    s->packets = s->dropped = 0;
    memset(&s->spot, 0, sizeof s->spot);
    s->spot.mode = NOT_PLACED;
    s->spot.left = s->spot.right = 1.0f;
    memset(&s->bins, 0, sizeof s->bins);
    s->paused = 0;                          /* [waw-decomp/bro1] 2026-12-01 */
    UNLOCK();
}

/* [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_Pause by stream number (bro_media.c decides when): a paused
 * stream's voice is skipped by the mix, so its ring keeps what is queued and it goes on from that frame on resume. */
void bro_sound_stream_pause(int stream, int paused)
{
    struct stream_voice *s = stream_voice(stream);

    if (!s)
        return;
    LOCK();
    s->paused = paused != 0;
    UNLOCK();
}

void bro_sound_stream_flush(int stream)
{
    if (stream < 0 || stream >= MAX_STREAMS || !streams[stream])
        return;
    LOCK();
    streams[stream]->count = 0;
    streams[stream]->fraction = 0.0;
    UNLOCK();
}

/* [waw-decomp/bro1] 2026-12-01 a 3D stream's IDirectSoundStream_SetAllParameters (a DS3DBUFFER, read as a buffer's),
 * SetMode and SetRolloffCurve, by stream number (bro_media.c maps the objects). The game makes its 3D streams (kind
 * 3) with SetMode(NORMAL) and the 11-point curve, and places them on every update. Kept whatever the switches; the
 * mix uses them with BRO_SOUND_STREAM_3D and BRO_SOUND_ROLLOFF_CURVE. */
void bro_sound_stream_set_3d(int stream, uint32_t params)
{
    static int shown;
    struct stream_voice *s;
    int read;

    start();
    if (!(s = stream_voice(stream)))
        return;
    LOCK();
    read = read_3d(&s->spot, params);
    UNLOCK();
    if (shown++ < 8)
        fprintf(stderr, "[sound] 3D stream %d: %s at %.1f %.1f %.1f, distance %.1f..%.1f, mode %d -> %.2f %.2f\n",
                stream, read ? "placed" : "parameters not read", s->spot.where[0], s->spot.where[1],
                s->spot.where[2], s->spot.min_distance, s->spot.max_distance, s->spot.mode, s->spot.left,
                s->spot.right);
}

void bro_sound_stream_set_mode(int stream, uint32_t mode)
{
    static int shown;
    struct stream_voice *s;

    start();
    if (!(s = stream_voice(stream)))
        return;
    LOCK();
    s->spot.mode = mode <= DS3DMODE_DISABLE ? (int)mode : (int)DS3DMODE_NORMAL;
    place(&s->spot);
    UNLOCK();
    if (shown++ < 8)
        fprintf(stderr, "[sound] 3D stream %d: mode %u\n", stream, mode);
}

void bro_sound_stream_set_rolloff(int stream, uint32_t points, uint32_t count)
{
    static int shown;
    struct stream_voice *s;
    int kept;

    start();
    if (!(s = stream_voice(stream)))
        return;
    LOCK();
    kept = read_curve(&s->spot, points, count);
    UNLOCK();
    if (shown++ < 4)
        fprintf(stderr, "[sound] rolloff curve of stream %d: %u point(s)%s\n", stream, count, kept ? "" : ", not kept");
}

/* [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_SetMixBins (route = 1) and SetMixBinVolumes (route = 0), a
 * DSMIXBINS each; used with BRO_SOUND_MIXBINS */
void bro_sound_stream_set_mix_bins(int stream, uint32_t bins, int route)
{
    static int shown;
    struct stream_voice *s;

    start();
    if (!(s = stream_voice(stream)))
        return;
    LOCK();
    read_bins(&s->bins, bins, route);
    UNLOCK();
    if (bins && shown < 12) {
        uint32_t count = MEM32(bins), pairs = MEM32(bins + 4), k;
        char text[256] = "";
        size_t at = 0;

        shown++;
        for (k = 0; k < count && k < 8 && pairs && at < sizeof text - 32; k++)
            at += (size_t)snprintf(text + at, sizeof text - at, " %u:%d", MEM32(pairs + 8 * k),
                                   (int32_t)MEM32(pairs + 8 * k + 4));
        fprintf(stderr, "[sound] mix bin %s of stream %d: %u bin(s)%s\n", route ? "routing" : "volumes", stream, count,
                text);
    }
}

#if !defined(BRO_HAVE_SDL3)
/* [waw-decomp/bro1] 2026-12-08 surround: no output in this build */
int bro_sound_output_channels(void);
int bro_sound_output_channels(void)
{
    return 0;
}
#endif
