/* [acct2-bro] Big Red One port: NGL's frame clock.
 *
 * On the Xbox, NGL counts vertical blanks. nglInit hands D3DDevice_SetVerticalBlankCallback a callback (0x000643E0)
 * that adds one to NGL's vblank count (0x009028E4) at every vblank, 60 times a second. nglBeginFrame copies the
 * count (to 0x009028E8) and the time stamp counter (to 0x00902BA8) when a frame begins, and the game turns the count
 * into its frame time (nglBeginSceneRender: vblanks x 16.667 ms). nglEndFrame waits until the count has moved on by
 * the frame interval nglSetVBlankMode chose (0x008A2CB0: 0 = don't wait, 1 = every vblank, 2 = every other one;
 * Big Red One asks for 2, so it runs at 30 frames a second), presents, and records the frame's times (0x00064330).
 *
 * nglInit, nglBeginFrame and nglEndFrame are stand-ins in this port (NGL is being rewritten on Vulkan), so with
 * nothing else the vblank count stayed 0, every frame took no time, and the frame loop ran millions of times a
 * second. This file does the timing part of those three functions natively: a 60 Hz vblank clock from the host's
 * monotonic clock, the frame interval's wait, and, at the end of each frame, the game's own vblank callback once
 * for each vblank that went by and then the game's own end-of-frame bookkeeping. The game's code still does the
 * counting; this only supplies the vblanks, as the Xbox's vblank interrupt did.
 *
 * The wait goes through the kernel's KeDelayExecutionThread, so the game's other threads run meanwhile, as they did
 * while the Xbox's Present waited for the vblank.
 *
 * After the wait, the thread's deferred file-read completions (APCs) run, as they would at an alertable wait. The
 * kernel defers them to the thread's next alertable wait (main.c turns that on), and the movie player reads its
 * file asynchronously (Movie_QueueReads 0x000CF1E0, completion Movie_OnReadComplete 0x000CF7C0). Once the movie
 * code is the only thing running, nothing on this thread waits alertably any more, so the second movie's reads
 * never completed and it never showed a frame (runs 19-25).
 *
 * The frame's picture is drawn (ngl_present.c) before the wait, as the Xbox's Present queued the flip and then
 * waited for its vblank.
 *
 * BRO_FRAME_PACING=0 turns the wait off (for test runs that should go as fast as they can); the vblank count still
 * follows real time.
 *
 * [acct2-bro-game] The frame limit: display.max_fps in bro.toml (BRO_MAX_FPS). Not set, frames come at the game's
 * own pace as above (the Xbox's 30 a second). Set, the game's interval is not waited for and the port paces the
 * frames itself: 0 is no limit (as BRO_FRAME_PACING=0), 1 to 1000 at most that many frames a second (a frame starts
 * no sooner than 1/max_fps after the one before; the wait sleeps, then spins its last quarter millisecond, so a high
 * limit is kept to within a few microseconds). The vblanks follow real time either way, so the game's clock doesn't
 * change with the limit.
 *
 * The frame's parts are measured each frame, host time: the game (from the end of one frame to nglEndFrame of the
 * next: the game's own code and NGL's scene building), the drawing (ngl_present.c and the end-of-frame lists), and
 * the wait. Once a second they go to the counter on screen (display.show_fps, ngl_fps_counter.c), and every
 * display.fps_log seconds (BRO_FPS_LOG; 0, the default, is never) to a log line:
 *   [fps] 12 s: 143.2 fps, frame 6.98 ms (worst 9.10), game 2.31, drawing 1.12, wait 3.55, game clock 1.000,
 *         GPU wait 0.85 (143), staged 0.42 MB (0 flushes)
 * The game clock is how fast the game's level time (ms) went against real time: 1.000 when the game's speed is
 * right, whatever the frame rate (the frame-rate audit's first check). The GPU wait is how long ngl_vk waited for the
 * GPU to finish the frame before (ms a frame, and how many waits), and staged is how much of the meshes' corners and
 * indices ngl_vk copied to the GPU's own memory (MB a frame, and how many times a full staging buffer was copied and
 * waited for at once); both from ngl_vk, over the same last second as the other numbers.
 *
 * With the log on, a frame over 100 ms outside its wait also gets a line of its own (at most 200 a run), with the
 * thread's own processor time beside each part: about the same means the work itself is slow; far less means the
 * thread stood waiting (a disc read, the driver, or a PC busy with other things).
 *   [slow] 25.3 s: frame 266 ms: game 2 (cpu 2), drawing 250 (cpu 40), rest 0
 *
 * The view's settings (display.fov, bro_view.c) are put in once a frame here, at the frame's end, before the next
 * frame's view is made.
 *
 * Movies keep their own pace with a limit too: the movie player decodes a picture each time it is called, once a
 * frame, so ngl_movie.c holds its decoder calls back to the game's frame interval when the port paces the frames
 * (ngl_frame_clock_paced() is 0). The frames themselves keep the limit.
 *
 * NGL's shader time (0x00901E90, seconds) is the clock the sky's drifting cloud layers, the ocean's waves and other
 * moving materials read. The game advances it once a frame (0x0023BDFB) through nglAdvanceShaderTime (0x00045640)
 * by its frame time (0x008DDAA0), so it follows game time, not the frame count, as on the Xbox. That function is a
 * stand-in too, and until run 115 it did nothing, so the time stayed 0 and nothing moved (run 114). */
#include <math.h>               /* [waw-decomp/bro1] 2026-12-01 BRO_JITTER_LOG */
#include <stdatomic.h>              /* [waw-decomp/bro1] 2026-12-08 f2live (f2-function bro-liveapply) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bro_native_data.h"
#include "kernel.h"             /* the guest kernel's waits; on Windows also Windows' own Sleep */
#include "recomp_types.h"
#include "ngl_vk.h"             /* the GPU wait and the staging, for the log line */
#if defined(BRO_MP)
#include "bro_mp_trace.h"
#include "bro_xnet.h"
#endif
#include "bro_settings.h"
#include "bro_view.h"
#include "bro_game_cvars.h"         /* [f2-menus] */
#include "ngl_frame_clock.h"
#include "ngl_fps_counter.h"
#include "ngl_present.h"
#include "ngl_quad.h"
#include "ngl_mesh.h"
#include "ngl_quad_batch.h"
#include "bro_debug.h"          /* [waw-decomp/bro1] 2026-12-07 the stall watchdog's notes */
#include "ngl_movie.h"
#include "ngl_log.h"              /* [waw-decomp/bro1] bro_server_step_restore */
#include "bro_viewstate.h"        /* [waw-decomp/bro1] 2026-12-01 P9: the mode and the frame count live here */
#include "xbox_memory_layout.h"   /* [waw-decomp/bro1] 2026-12-01 BRO_HEAP_TEST (xbox_HeapAlloc) */

/* The game's code and data (the campaign program). */
#define NGL_VBLANK_CALLBACK  0x000643E0u    /* the callback nglInit registers for every vblank */
#define NGL_FRAME_DONE       0x00064330u    /* nglEndFrame once its wait is over: frame times, the count at the flip */
#define NGL_FRAME_INTERVAL   0x008A2CB0u    /* vblanks per frame (int), set by nglSetVBlankMode */
#define NGL_VBLANK_COUNT     0x009028E4u    /* vblanks so far, counted by the callback */
#define NGL_FRAME_VBLANK     0x009028E8u    /* the count when the frame began */
#define NGL_FRAME_START_TSC  0x00902BA8u    /* the time stamp counter when the frame began, 64 bits */
#define NGL_SHADER_TIME      0x00901E90u    /* seconds, a float: what moving materials read */
#define NGL_SHADER_VECTOR    0x00901EA0u    /* four words nglAdvanceShaderTime keeps for the shaders */
#define NGL_CUR_SCENE        0x0090259Cu    /* ngl_curScene */
#define SCENE_TIME           0x3CCu         /* a scene's time, set by nglSetSceneTime (0x0005E550) */
#define GAME_LEVEL_TIME      0x0098540Cu    /* the game's level time (ms; the CoD2-BRO-Native-Loader's name) */
/* [waw-decomp/coord2] 2026-11-23: the front end's fade-out step (float seconds, 1/30 on the disc). Only FE_FadeOut
 * 0x0032D890 reads it (one reference, 0x0032D8CA): a loop that adds it to its time and draws two frames per step
 * until 0x008D2090 (0.3 s) has gone by. At the Xbox's 30 frames a second a step takes 2/30 s and adds 1/30. */
#define FE_FADE_STEP         0x008D208Cu
#define FADE_STEP_MIN        (1.0 / 4000.0) /* [waw-decomp/bro1] 2026-11-25 the step's bounds: 4000 down to 10 fps
                                             * (was 1/480: uncapped runs of 400-720 fps had shorter fades) */
#define FADE_STEP_MAX        0.1

#define NS_PER_SECOND        1000000000ull
#define VBLANKS_PER_SECOND   60ull          /* NTSC, the rate NGL's own arithmetic assumes (16.667 ms) */
#define MAX_INTERVAL         4u             /* a frame interval above this is not one nglSetVBlankMode sets */
#define MAX_CATCH_UP         600ull         /* vblanks run at once after a long stall: 10 seconds' worth */
#define MAX_FPS_LIMIT        1000           /* the highest display.max_fps */
#define SPIN_NS              250000ll       /* the frame limit's wait spins its last quarter millisecond */
#define NS_PER_MS            1000000.0

static int64_t clock_start;     /* host time of vblank 0: the first frame's end */
static uint64_t vblanks_run;    /* vblank callbacks run so far */
static uint64_t flip_vblank;    /* the vblank the last frame ended at */
static int pacing = 1;          /* wait for the game's own frame interval */
static int64_t limit_ns;        /* the port's frame limit: the shortest frame (0: none) */
static int64_t next_start;      /* the soonest the next frame may start under the limit */
static int fade_realtime = -1;  /* [waw-decomp/coord2] fade step from real time: on unless BRO_FADE_REALTIME=0 */
static int64_t frame_ends[2];   /* [waw-decomp/coord2] host times the last two frames ended, older first */
/* [waw-decomp/bro1] 2026-12-01 a test only (PROOF-jitter.md): BRO_CAP_TEST=<fps A>:<fps B>:<period ms> switches the
 * frame limit between A and B every period (0: no limit), so a run sees the frame rate change as a player's does */
static struct {
    int fps[2], current;
    int64_t period_ns;
} cap_test = { { 0, 0 }, -1, 0 };

/* [waw-decomp/bro1] 2026-12-01 P9 (bro_viewstate.h): BRO_VIEWSTATE_CHECK=1 turns the per-view state checks on */
int bro_viewstate_mode = -1;
unsigned long bro_viewstate_frame;
static struct bro_viewstate_slot *viewstate_slots;     /* every slot touched, for the summary at exit */

void bro_viewstate_list(struct bro_viewstate_slot *s)
{
    s->listed = 1;
    s->next = viewstate_slots;
    viewstate_slots = s;
}

/* [waw-decomp/bro1] 2026-12-01 P9 cross-frame: at exit, each slot's three counts since the start */
static void viewstate_summary(void)
{
    fprintf(stderr, "[viewstate] summary after %lu frames:\n", bro_viewstate_frame);
    for (const struct bro_viewstate_slot *s = viewstate_slots; s; s = s->next)
        fprintf(stderr, "[viewstate] summary %s: wrong view %lu, wrong frame %lu, wrong thread %lu\n", s->name,
                s->total[BRO_MISMATCH_VIEW], s->total[BRO_MISMATCH_FRAME], s->total[BRO_MISMATCH_THREAD]);
}

int bro_viewstate_read_mode(void)
{
    const char *value = getenv("BRO_VIEWSTATE_CHECK");

    bro_viewstate_mode = value && value[0] == '1';
    if (bro_viewstate_mode) {
        fprintf(stderr, "[viewstate] on (BRO_VIEWSTATE_CHECK=1): per-view, per-frame and per-thread slots checked; "
                "one line per slot at most every %lu frames, a summary at exit\n", BRO_VIEWSTATE_EVERY);
        atexit(viewstate_summary);
    }
    return bro_viewstate_mode;
}

/* The frame's parts (see the top of the file), added up until they are shown. */
static struct {
    int64_t frame_end;          /* host time the last frame ended (after its wait and callbacks) */
    int64_t since;              /* when the numbers started adding up */
    int64_t game, drawing, wait, worst;
    unsigned frames;
    int64_t log_every;          /* display.fps_log in ns (0: no log line) */
    int64_t next_log;
    uint32_t level_time;        /* the game's level time when the numbers started adding up */
} parts;

/* [bro1-native1] 2026-12-15 the thread's processor time at the last frame's end and around the drawing (the log) */
#define SLOW_FRAME_NS        100000000ll
#define SLOW_FRAME_LINES     200u
static struct {
    int64_t frame_end, draw_start, draw_end;
    unsigned lines;
} cpu;

static int64_t now_ns(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * (int64_t)NS_PER_SECOND + t.tv_nsec;
}

/* This thread's processor time, in ns (0 without the log, so a game without it makes no extra call). */
static int64_t cpu_ns(void)
{
    if (!parts.log_every)
        return 0;
#if defined(_WIN32)
    {
        FILETIME made, gone, kernel, user;

        if (!GetThreadTimes(GetCurrentThread(), &made, &gone, &kernel, &user))
            return 0;
        return (((int64_t)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime) +
                ((int64_t)user.dwHighDateTime << 32 | user.dwLowDateTime)) * 100;
    }
#else
    {
        struct timespec t;

        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
        return (int64_t)t.tv_sec * (int64_t)NS_PER_SECOND + t.tv_nsec;
    }
#endif
}

/* The vblank number at host time t, and the host time vblank n comes (rounded up). */
static uint64_t vblank_at(int64_t t)
{
    return t <= clock_start ? 0 : (uint64_t)(t - clock_start) * VBLANKS_PER_SECOND / NS_PER_SECOND;
}

static int64_t time_of_vblank(uint64_t n)
{
    return clock_start + (int64_t)((n * NS_PER_SECOND + VBLANKS_PER_SECOND - 1) / VBLANKS_PER_SECOND);
}

/* Sleep until host time t, letting the game's other threads run. */
static void wait_until(int64_t t)
{
    int64_t left = t - now_ns();
    LARGE_INTEGER interval;

    if (left <= 0)
        return;
    interval.QuadPart = -((left + 99) / 100);     /* relative, in 100 ns units */
    xbox_KeDelayExecutionThread((KPROCESSOR_MODE)0, 0, &interval);
}

/* Wait until host time t to within a few microseconds, for the frame limit. The guest kernel's delay counts whole
 * milliseconds (and at least one), too coarse for a limit of hundreds of frames a second, so the host's own sleep
 * takes all but the last SPIN_NS, and a spin on the clock the rest. */
static void wait_precisely_until(int64_t t)
{
    int64_t left = t - now_ns() - SPIN_NS;

    if (left > 0) {
#if defined(_WIN32)
        if (left >= 2000000)
            Sleep((DWORD)(left / 1000000 - 1));     /* Windows sleeps in its timer's steps: whole ms, less one */
#else
        struct timespec pause = { (time_t)(left / (int64_t)NS_PER_SECOND), (long)(left % (int64_t)NS_PER_SECOND) };

        nanosleep(&pause, NULL);
#endif
    }
    while (now_ns() < t)
        ;
}

/* [waw-decomp/bro1] 2026-12-08 f2live (from f2-function's bro-liveapply): display.max_fps or display.fps_log changed in
 * the F2 window. Any thread may ask; ngl_frame_clock_end_frame reads both again on the game's thread, from the defaults
 * (the game's own interval, no limit), and the next frame's start is not held to the old limit. */
static atomic_int reload_wanted;

void ngl_frame_clock_reload(void);
void ngl_frame_clock_reload(void)
{
    atomic_store(&reload_wanted, 1);
}

/* The frame limit, read at the start and again on ngl_frame_clock_reload: display.max_fps (BRO_MAX_FPS), or
 * BRO_FRAME_PACING=0 for no limit. */
static void read_frame_limit(void)
{
    const char *old_switch = getenv("BRO_FRAME_PACING");
    double fps_log;

    if (bro_setting_given("display.max_fps", "BRO_MAX_FPS")) {
        int max_fps = bro_setting_int("display.max_fps", "BRO_MAX_FPS", 0);

        if (max_fps < 0)
            max_fps = 0;
        if (max_fps > MAX_FPS_LIMIT)
            max_fps = MAX_FPS_LIMIT;
        pacing = 0;
        limit_ns = max_fps ? (int64_t)NS_PER_SECOND / max_fps : 0;
        if (max_fps)
            fprintf(stderr, "[fps] frame limit: %d frames a second (the port paces the frames)\n", max_fps);
        else
            fprintf(stderr, "[fps] frame limit: none\n");
    } else if (old_switch && old_switch[0] == '0') {
        pacing = 0;
        fprintf(stderr, "[fps] frame limit: none (BRO_FRAME_PACING=0)\n");
    }
    {   /* [waw-decomp/bro1] 2026-12-01 BRO_CAP_TEST (see cap_test) */
        const char *test = getenv("BRO_CAP_TEST");
        int a, b;
        long long period;

        if (test && sscanf(test, "%d:%d:%lld", &a, &b, &period) == 3 && period > 0) {
            cap_test.fps[0] = a < 0 ? 0 : a > MAX_FPS_LIMIT ? MAX_FPS_LIMIT : a;
            cap_test.fps[1] = b < 0 ? 0 : b > MAX_FPS_LIMIT ? MAX_FPS_LIMIT : b;
            cap_test.period_ns = (int64_t)period * 1000000ll;
            pacing = 0;
            fprintf(stderr, "[fps] cap test: the limit switches between %d and %d frames a second (0: none) every "
                    "%lld ms (BRO_CAP_TEST)\n", cap_test.fps[0], cap_test.fps[1], period);
        }
    }
    fps_log = bro_setting_number("display.fps_log", "BRO_FPS_LOG", 0.0);
    parts.log_every = fps_log > 0.0 ? (int64_t)(fps_log * (double)NS_PER_SECOND) : 0;
}

/* One frame's parts added up; once a second they go to the counter, and every display.fps_log seconds to the log. */
static void count_frame(int64_t draw_start, int64_t draw_end, int64_t wait_end, int64_t frame_end, int64_t held)
{
    int64_t frame;
    double seconds;

    if (!parts.frame_end) {         /* the first frame: nothing to measure from yet */
        parts.frame_end = parts.since = frame_end;
        parts.next_log = frame_end + parts.log_every;
        parts.level_time = MEM32(GAME_LEVEL_TIME);
        return;
    }
    frame = frame_end - parts.frame_end;
    parts.game += draw_start - parts.frame_end;
    parts.drawing += draw_end - draw_start - held;  /* [acct2-bro] 2026-11-14: a film picture's hold is a wait */
    parts.wait += wait_end - draw_end + held;
    if (frame > parts.worst)
        parts.worst = frame;
    if (parts.log_every && frame - (wait_end - draw_end + held) > SLOW_FRAME_NS && cpu.lines < SLOW_FRAME_LINES) {
        struct ngl_present_made made;

        cpu.lines++;
        ngl_present_last_made(&made);
        fprintf(stderr, "[slow] %.1f s: frame %.0f ms: game %.0f (cpu %.0f), drawing %.0f (cpu %.0f), rest %.0f; made "
                "%u textures (%.1f ms), %u sections (%.1f), Vulkan %.1f, events %.1f, window %.1f, title %.1f\n",
                (double)(frame_end - clock_start) / (double)NS_PER_SECOND, (double)frame / NS_PER_MS,
                (double)(draw_start - parts.frame_end) / NS_PER_MS,
                (double)(cpu.draw_start - cpu.frame_end) / NS_PER_MS,
                (double)(draw_end - draw_start - held) / NS_PER_MS,
                (double)(cpu.draw_end - cpu.draw_start) / NS_PER_MS, (double)(frame_end - wait_end) / NS_PER_MS,
                made.textures, (double)made.texture_ns / NS_PER_MS, made.sections,
                (double)made.section_ns / NS_PER_MS, (double)made.vulkan_ns / NS_PER_MS,
                (double)made.events_ns / NS_PER_MS, (double)made.window_ns / NS_PER_MS, (double)made.title_ns / NS_PER_MS);
    }
#if !defined(BRO_MP)
    bro_native_data_check((double)(frame_end - clock_start) / (double)NS_PER_SECOND);
#endif
    parts.frames++;
    parts.frame_end = frame_end;
    seconds = (double)(frame_end - parts.since) / (double)NS_PER_SECOND;
    if (seconds < 1.0)
        return;
    ngl_fps_counter_set(parts.frames / seconds, seconds * 1000.0 / parts.frames);
    if (parts.log_every) {
        /* ngl_vk's counts since the last second, taken every second so they cover the same frames as the rest */
        uint32_t gpu_waits = 0;
        uint64_t flushes = 0;
        uint64_t gpu_wait = ngl_vk_take_gpu_wait(&gpu_waits);
        uint64_t staged = ngl_vk_take_staging(&flushes);

        if (frame_end >= parts.next_log) {
            /* the game's level clock against real time (1.000: the game's speed is right; it stands still in menus) */
            uint32_t level_time = MEM32(GAME_LEVEL_TIME);
            double clock = (double)(uint32_t)(level_time - parts.level_time) / (seconds * 1000.0);

            fprintf(stderr, "[fps] %.0f s: %.1f fps, frame %.2f ms (worst %.2f), game %.2f, drawing %.2f, wait %.2f, "
                    "game clock %.3f, GPU wait %.2f (%u), staged %.2f MB (%llu flushes)\n",
                    (double)(frame_end - clock_start) / (double)NS_PER_SECOND,
                    parts.frames / seconds, seconds * 1000.0 / parts.frames, (double)parts.worst / NS_PER_MS,
                    (double)parts.game / NS_PER_MS / parts.frames, (double)parts.drawing / NS_PER_MS / parts.frames,
                    (double)parts.wait / NS_PER_MS / parts.frames, clock,
                    (double)gpu_wait / NS_PER_MS / parts.frames, gpu_waits,
                    (double)staged / (1024.0 * 1024.0) / parts.frames, (unsigned long long)flushes);
            parts.next_log = frame_end + parts.log_every;
        }
    }
    parts.level_time = MEM32(GAME_LEVEL_TIME);
    parts.since = frame_end;
    parts.game = parts.drawing = parts.wait = parts.worst = 0;
    parts.frames = 0;
}

/* Run one of the game's own functions that takes no arguments, as a call from here. Registers a caller may expect
 * kept across a stand-in are put back. */
static void run_game_function(uint32_t va)
{
    static int reported;
    recomp_func_t fn = recomp_lookup(va);
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx;

    if (!fn) {
        if (reported++ < 4)
            fprintf(stderr, "[ngl] frame clock: no recompiled function at 0x%08X\n", va);
        return;
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;       /* the return address; the function's ret takes it off again */
    fn();
    g_eax = eax;
    g_ecx = ecx;
    g_edx = edx;
}

/* This thread's deferred file-read completions, run now as an alertable wait would run them. */
static void run_read_completions(void)
{
    static int announced;
    int ran = xbox_RunDeferredIoApcs();

    if (ran && !announced) {
        announced = 1;
        fprintf(stderr, "[ngl] frame end: ran %d deferred read completion(s); from now on every frame does\n", ran);
    }
}

/* BRO_MOVIE_TRACE=1: every 30 frames, the current movie's read slots and state (Movie_Open 0x00332030 keeps the
 * movie at 0x0095F454 and loops on Movie_IsReady 0x000CF750 until its reads are in). Offsets from Movie_IsReady and
 * Movie_HasPendingReads, Movie_QueueReads and Movie_FetchBytes: +0x44 file, +0x58..+0x64 pending reads (-1 = none),
 * +0x68..+0x6B slot ready flags, +0x84 read slot, +0x88 slot to move to, +0x80 write slot, +0x90 slot holding the
 * file's last chunk, +0x78 file size, +0x7C next read offset, +0x70 state. */
static void trace_movie(void)
{
    static int setting = -1;
    static unsigned frames;
    uint32_t m;

    if (setting < 0) {
        const char *value = getenv("BRO_MOVIE_TRACE");

        setting = value && value[0] == '1';
    }
    if (!setting || frames++ % 30)
        return;
    m = MEM32(0x0095F454u);
    if (!m) {
        fprintf(stderr, "[movie] frame %u: no movie\n", frames - 1);
        return;
    }
    fprintf(stderr, "[movie] frame %u: movie 0x%08X file %08X pending %08X %08X %08X %08X ready %u%u%u%u read %u "
            "next %u write %u last-slot %u size %u at %u state %u open-done %u\n", frames - 1, m, MEM32(m + 0x44),
            MEM32(m + 0x58), MEM32(m + 0x5C), MEM32(m + 0x60), MEM32(m + 0x64), MEM8(m + 0x68), MEM8(m + 0x69),
            MEM8(m + 0x6A), MEM8(m + 0x6B), MEM32(m + 0x84), MEM32(m + 0x88), MEM32(m + 0x80), MEM32(m + 0x90),
            MEM32(m + 0x78), MEM32(m + 0x7C), MEM32(m + 0x70), MEM8(0x0095F46Cu));
    /* What decides whether the main menu (its draw: 0x00331260) decodes its background movie: 0x008DCE55 must be
     * clear, the menu's movie flag (+0x38) set, and 0x0095F916 clear; and who is ending this frame, from the code
     * addresses on the guest stack (the newest first). */
    {
        uint32_t i, found = 0, sp = g_esp;

        /* SCR_UpdateScreen 0x002F1E60 draws only with 0x00933EE4 set and 0x009403F4 clear; SCR_DrawScreenField
         * 0x002F1D90 then draws the menus through 0x003153D0 (0x0095F919 set) and 0x00315440 (0x0095F918 set),
         * whatever cls_state (0x0092BDF0) is, unless it is 5; both need ngl_curScene (0x0090259C) set. */
        fprintf(stderr, "[movie]   gates: 8DCE55 %u 95F916 %u 95F91E %u; screen 933EE4 %u 9403F4 %u cls_state %u "
                "menus 95F919 %u 95F918 %u ngl_curScene %08X; stack:", MEM8(0x008DCE55u), MEM8(0x0095F916u),
                MEM8(0x0095F91Eu), MEM32(0x00933EE4u), MEM8(0x009403F4u), MEM32(0x0092BDF0u), MEM8(0x0095F919u),
                MEM8(0x0095F918u), MEM32(0x0090259Cu));
        for (i = 0; i < 256 && found < 8; i++) {
            uint32_t value = MEM32(sp + i * 4);

            if (value >= 0x00011000u && value < 0x007B0000u) {
                fprintf(stderr, " %08X", value);
                found++;
            }
        }
        fprintf(stderr, "\n");
    }
}

int ngl_frame_clock_paced(void)
{
    return pacing;
}

/* [acct2-bro] 2026-11-14: the port's frame limit's shortest frame (ns), 0 with no limit. */
int64_t ngl_frame_clock_limit_ns(void)
{
    return limit_ns;
}

void ngl_frame_clock_begin_frame(void)
{
    {   /* [waw-decomp/bro1] 2026-12-01 a test only: BRO_STALL_TEST=<ms>:<length ms>[,...] stalls one frame for that long
         * at that many ms after the first frame (a hitch: a load, a pagefault storm, a busy PC) */
        static int parsed;
        static long long at[8], len[8], start;
        static int count, next;
        struct timespec now_ts;
        long long now;

        clock_gettime(CLOCK_MONOTONIC, &now_ts);
        now = now_ts.tv_sec * 1000ll + now_ts.tv_nsec / 1000000;
        if (!parsed) {
            const char *s = getenv("BRO_STALL_TEST");

            parsed = 1;
            start = now;
            while (s && *s && count < 8) {
                long long a2, l2;
                int used = 0;

                if (sscanf(s, "%lld:%lld%n", &a2, &l2, &used) != 2)
                    break;
                at[count] = a2;
                len[count++] = l2;
                s += used;
                if (*s == ',')
                    s++;
            }
        }
        if (next < count && now - start >= at[next]) {
            struct timespec d = { (time_t)(len[next] / 1000), (long)(len[next] % 1000) * 1000000l };

            fprintf(stderr, "[stall] test: this frame stalls %lld ms (at %lld ms)\n", len[next], now - start);
#if defined(_WIN32)
            (void)d;
            Sleep((DWORD)len[next]);                /* the same stall on Windows (line 207's own way) */
#else
            nanosleep(&d, NULL);
#endif
            next++;
        }
    }
    {   /* [waw-decomp/bro1] 2026-12-01 32-bit audit C1, a test only (BRO_HEAP_TEST=1): at the first frame, ask the
         * guest heap for 0xFFFFFFF0 bytes, a guest's negative size, as a game could; the Xbox's allocators return NULL.
         * Without the heap-bounds patch the request wraps the heap's top check and the runtime clears gigabytes. */
        static int heap_tested;

        if (!heap_tested) {
            const char *t = getenv("BRO_HEAP_TEST");

            heap_tested = 1;
            if (t && t[0] == '1') {
                uint32_t got;

                fprintf(stderr, "[heap] test: asking the guest heap for 0xFFFFFFF0 bytes\n");
                fflush(stderr);
                got = xbox_HeapAlloc(0xFFFFFFF0u, 16);
                fprintf(stderr, "[heap] test: got 0x%08X (%s)\n", got, got ? "WRONG: a block for a negative size" :
                        "refused, as the Xbox does");
            }
        }
    }
    uint64_t tsc = xbox_ReadTimeStampCounter();

    MEM32(NGL_FRAME_VBLANK) = MEM32(NGL_VBLANK_COUNT);
    MEM32(NGL_FRAME_START_TSC) = (uint32_t)tsc;
    MEM32(NGL_FRAME_START_TSC + 4) = (uint32_t)(tsc >> 32);
}

/* [waw-decomp/coord2] 2026-11-23: FE_FadeOut's step follows real time. The loop draws two frames per step and adds
 * the step, so the step that keeps the fade as long as on the Xbox (0.6 s at 30 frames a second) is half of what the
 * last two frames took: 1/30 at 30 frames a second, as on the disc, and 1/60 at 60, where the disc's 1/30 made the
 * fade twice as fast (the CoD2-BRO-Native-Loader's notes; re-read here from FE_FadeOut's own code). */
static void update_fade_step(int64_t frame_end)
{
    union { float f; uint32_t bits; } step;
    double seconds;

    if (fade_realtime < 0) {
        const char *value = getenv("BRO_FADE_REALTIME");

        fade_realtime = !(value && value[0] == '0');  /* [waw-decomp/coord2] on: owner 2026-11-24 12:38, any fps */
    }
    if (fade_realtime && frame_ends[0]) {
        seconds = (double)(frame_end - frame_ends[0]) / 2.0 / (double)NS_PER_SECOND;
        if (seconds < FADE_STEP_MIN)
            seconds = FADE_STEP_MIN;
        if (seconds > FADE_STEP_MAX)
            seconds = FADE_STEP_MAX;
        step.f = (float)seconds;
        MEM32(FE_FADE_STEP) = step.bits;
    }
    frame_ends[0] = frame_ends[1];
    frame_ends[1] = frame_end;
}

/* ---- [waw-decomp/bro1] 2026-12-01 display.smooth_pacing (BRO_SMOOTH_PACING, on; PROOF-jitter.md J5) ----
 * Before: the picture went to the screen as soon as the frame's work ended (ngl_present_frame), and only then did the
 * limit (or the game's interval) wait; the game stepped by Com_Frame's start-to-start time. So a frame was on screen
 * for its step plus the change in work time from the frame before: uneven at a steady limit, more so when the limit
 * or the load changes. Now each frame in play gets a planned show time when it starts (Com_ModifyMsec, the frame's
 * own time sample): no sooner than the last plan plus the limit's interval (or the game's interval when the port
 * doesn't pace; none uncapped), and no sooner than its start plus the work it is expected to take plus 0.5 ms. The
 * game steps by this plan less the last one (in whole ms of the plan's own clock, so the sums stay exact), the picture
 * waits for the plan before it is presented, and the limit's wait after it is left out (the plan keeps the limit). A
 * frame that comes in late is caught up by the next one's step (its start is later, so its plan is). The expected
 * work follows the frames' work (start to ready to present): up by half of a longer one, down by 1/16 of a shorter
 * one, so one slow frame lifts it at once and it comes back slowly. Out of play (menus, films, a pause, a fixed time
 * or a time scale) nothing changes. BRO_SMOOTH_PACING=0 (display.smooth_pacing false): as before. The game's clock
 * (the time stamp counter, Sys_Milliseconds) is used for the plan; the host's monotonic clock for the waits. */
static int smooth_pacing = -1;
static struct {
    int active, have;               /* this frame is planned; a plan before it */
    double plan, last, start;       /* ms, the game's clock */
    double expected;                /* the work expected, ms */
} pace = { 0, 0, 0.0, 0.0, 0.0, 2.0 };

int ngl_frame_clock_smooth_step(double start_ms, int in_play, int32_t *msec, double *plan_ms)
{
    double floor_ms = 0.0, plan;

    if (smooth_pacing < 0) {
        smooth_pacing = bro_setting_bool("display.smooth_pacing", "BRO_SMOOTH_PACING", 1);
        fprintf(stderr, "[fps] smooth pacing %s (display.smooth_pacing / BRO_SMOOTH_PACING=%d)\n",
                smooth_pacing ? "on: each frame shown at its planned time, the game stepped by the plans" :
                "off: shown when ready, the game stepped start to start, as before", smooth_pacing);
    }
    pace.active = 0;
    if (!smooth_pacing || !in_play || !(start_ms > 0.0)) {
        pace.have = 0;
        return 0;
    }
    if (limit_ns)
        floor_ms = (double)limit_ns / NS_PER_MS;
    else if (pacing) {
        uint32_t interval = MEM32(NGL_FRAME_INTERVAL);

        floor_ms = (interval > MAX_INTERVAL ? MAX_INTERVAL : interval) * 1000.0 / (double)VBLANKS_PER_SECOND;
    }
    plan = start_ms + pace.expected + 0.5;
    if (pace.have && pace.last + floor_ms > plan)
        plan = pace.last + floor_ms;
    if (pace.have)
        *msec = (int32_t)(floor(plan) - floor(pace.last));
    pace.last = pace.plan = plan;
    pace.start = start_ms;
    pace.have = pace.active = 1;
    *plan_ms = plan;
    return 1;
}

/* At the frame's end, before the picture: the work's length into the expectation, then the wait for the plan. */
static int smooth_present_wait(void)
{
    double now_ms, work;

    if (!pace.active)
        return 0;
    now_ms = bro_sys_now_ms();
    work = now_ms - pace.start;
    if (work > pace.expected)
        pace.expected += (work - pace.expected) / 2.0;
    else
        pace.expected -= (pace.expected - work) / 16.0;
    if (pace.expected > 100.0)
        pace.expected = 100.0;
    if (pace.plan > now_ms && pace.plan - now_ms < 200.0)
        wait_precisely_until(now_ns() + (int64_t)((pace.plan - now_ms) * NS_PER_MS));
    return 1;
}

/* ---- [waw-decomp/bro1] 2026-12-01 BRO_JITTER_LOG=1 (PROOF-jitter.md): how evenly the view moves on screen ----
 * Each presented frame: the host time just after ngl_present_frame, the view's origin (cg's refdef.vieworg
 * 0x00972BB0, set by CG_CalcViewValues 0x002880A0 from the predicted player state and moved on by jitter F2), its
 * yaw (cg.refdefViewAngles 0x00972BF4), the client's time (cl.serverTime 0x009606B0, the player's clock), the level
 * time and how long after the frame's time sample it was presented. Once a second a "[jitter]" line: the origin's
 * RMS and largest distance from a constant-velocity line fitted over each 250 ms of steady motion (units, and ms of
 * motion at that speed), the frame-to-frame speed ratio |v_i / v_i-1 - 1| (p50, p99, max; speeds over present
 * time), the same for the yaw (degrees, deg/s), the present intervals, the sample-to-present delay, and the client
 * time less the level time. BRO_JITTER_LOG=2: also a "[jitter] f" line a frame (ms, x y z, yaw, client time, level
 * time, sample to present ms, the game's step ms). Also each frame's |present interval - game step| (p99, the
 * share over 2 and over 4 ms): what smooth pacing evens out. The thresholds: moving over 20 units/s, turning
 * over 5 deg/s. */
#define JIT_VIEWORG          0x00972BB0u
#define JIT_YAW              0x00972BF4u
#define JIT_CLIENT_TIME      0x009606B0u
#define JIT_MAX              4096
#define JIT_CHUNK_MS         250.0
#define JIT_MOVING           20.0           /* units a second */
#define JIT_TURNING          5.0            /* degrees a second */

static int jitter_log = -1;
static struct jit_frame {
    double t, yaw, delay;           /* ms (host), degrees (unwrapped), ms */
    double step;                    /* the time the game stepped this frame, ms (exact) */
    double o[3];
    int32_t client_time, level;
} jit[JIT_MAX];
static int jit_count;
static int64_t jit_since, jit_start;
static double jit_yaw_last, jit_yaw_unwrapped;

static int jit_compare(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;

    return x < y ? -1 : x > y;
}

static double jit_pct(double *v, int n, double q)
{
    if (n <= 0)
        return 0.0;
    qsort(v, (size_t)n, sizeof *v, jit_compare);
    return v[(int)(q * (n - 1) + 0.5)];
}

/* A constant-velocity line fitted (least squares, by present time) to frames [from, to) of one quantity (dims 3: the
 * origin, 1: the yaw); each frame's distance from it added to the sums; the line's speed returned. */
static double jit_fit(int from, int to, int dims, double *sum_sq, double *most, int *count)
{
    double mt = 0.0, mean[3] = { 0 }, sxx = 0.0, slope[3] = { 0 }, speed = 0.0;
    const int n = to - from;

    for (int i = from; i < to; i++) {
        mt += jit[i].t / n;
        for (int d = 0; d < dims; d++)
            mean[d] += (dims == 1 ? jit[i].yaw : jit[i].o[d]) / n;
    }
    for (int i = from; i < to; i++) {
        sxx += (jit[i].t - mt) * (jit[i].t - mt);
        for (int d = 0; d < dims; d++)
            slope[d] += (jit[i].t - mt) * ((dims == 1 ? jit[i].yaw : jit[i].o[d]) - mean[d]);
    }
    if (!(sxx > 0.0))
        return 0.0;
    for (int d = 0; d < dims; d++) {
        slope[d] /= sxx;
        speed += slope[d] * slope[d];
    }
    for (int i = from; i < to; i++) {
        double e = 0.0;

        for (int d = 0; d < dims; d++) {
            const double r = (dims == 1 ? jit[i].yaw : jit[i].o[d]) - (mean[d] + slope[d] * (jit[i].t - mt));

            e += r * r;
        }
        *sum_sq += e;
        if (sqrt(e) > *most)
            *most = sqrt(e);
        (*count)++;
    }
    return sqrt(speed) * 1000.0;    /* per second */
}

/* Speed of the origin (dims 3) or the yaw (1) from frame i - 1 to i, per second of present time. */
static double jit_speed(int i, int dims)
{
    const double dt = jit[i].t - jit[i - 1].t;
    double d2 = 0.0;

    if (!(dt > 0.0))
        return 0.0;
    if (dims == 1)
        return fabs(jit[i].yaw - jit[i - 1].yaw) / dt * 1000.0;
    for (int d = 0; d < 3; d++)
        d2 += (jit[i].o[d] - jit[i - 1].o[d]) * (jit[i].o[d] - jit[i - 1].o[d]);
    return sqrt(d2) / dt * 1000.0;
}

/* One quantity's line of numbers: the chunks' fits over steady motion, then the frame-to-frame ratios. */
static void jit_measure(int dims, double threshold, double out[8], int *frames)
{
    static double ratios[JIT_MAX];
    double sum_sq = 0.0, most = 0.0, speed_sum = 0.0;
    int count = 0, chunks = 0, n = 0;

    for (int from = 0; from < jit_count;) {
        int to = from + 1, steady = 1;

        while (to < jit_count && jit[to].t - jit[from].t < JIT_CHUNK_MS)
            to++;
        for (int i = from + 1; i < to; i++)
            steady &= jit_speed(i, dims) > threshold;
        if (steady && to - from >= 4) {
            speed_sum += jit_fit(from, to, dims, &sum_sq, &most, &count);
            chunks++;
        }
        from = to;
    }
    for (int i = 2; i < jit_count; i++) {
        const double before = jit_speed(i - 1, dims);

        if (before > threshold)
            ratios[n++] = fabs(jit_speed(i, dims) / before - 1.0);
    }
    *frames = count;
    out[0] = count ? sqrt(sum_sq / count) : 0.0;
    out[1] = most;
    out[2] = chunks && speed_sum > 0.0 ? out[0] / (speed_sum / chunks) * 1000.0 : 0.0;    /* ms of motion */
    out[3] = chunks && speed_sum > 0.0 ? out[1] / (speed_sum / chunks) * 1000.0 : 0.0;
    out[4] = jit_pct(ratios, n, 0.5);
    out[5] = jit_pct(ratios, n, 0.99);
    out[6] = n ? ratios[n - 1] : 0.0;   /* sorted by jit_pct */
    out[7] = n;
}

static void jitter_report(void)
{
    static double spare[JIT_MAX];
    double move[8], turn[8], dt_p50, dt_p99, dt_max = 0.0, delay_p50, delay_p99, miss_p99;
    int moving, turning, n = 0, over2 = 0, over4 = 0;

    jit_measure(3, JIT_MOVING, move, &moving);
    jit_measure(1, JIT_TURNING, turn, &turning);
    for (int i = 1; i < jit_count; i++) {
        spare[n] = jit[i].t - jit[i - 1].t;
        if (spare[n] > dt_max)
            dt_max = spare[n];
        n++;
    }
    dt_p50 = jit_pct(spare, n, 0.5);
    dt_p99 = jit_pct(spare, n, 0.99);
    n = 0;
    for (int i = 0; i < jit_count; i++)
        if (jit[i].delay > 0.0 && jit[i].delay < 1000.0)
            spare[n++] = jit[i].delay;
    delay_p50 = jit_pct(spare, n, 0.5);
    delay_p99 = jit_pct(spare, n, 0.99);
    n = 0;
    for (int i = 1; i < jit_count; i++)     /* the screen's interval against the game's step (smooth pacing's aim) */
        if (jit[i].step > 0.0 && jit[i].step < 1000.0) {
            spare[n] = fabs((jit[i].t - jit[i - 1].t) - jit[i].step);
            over2 += spare[n] > 2.0;
            over4 += spare[n] > 4.0;
            n++;
        }
    miss_p99 = jit_pct(spare, n, 0.99);
    fprintf(stderr, "[jitter] %.0f s: %d frames; move %d: off the line rms %.3f max %.3f units (%.2f / %.2f ms of "
            "motion), speed ratio p50 %.3f p99 %.3f max %.3f; turn %d: off the line rms %.4f max %.4f deg (%.2f / "
            "%.2f ms), rate ratio p50 %.3f p99 %.3f max %.3f; presented every p50 %.2f p99 %.2f max %.2f ms; sample "
            "to present p50 %.2f p99 %.2f ms; |interval - step| p99 %.2f ms, over 2 ms %.1f %%, over 4 ms %.1f %%; "
            "client time - level %d ms\n",
            (double)(jit_since - jit_start) / (double)NS_PER_SECOND, jit_count, moving, move[0], move[1], move[2],
            move[3], move[4], move[5], move[6], turning, turn[0], turn[1], turn[2], turn[3], turn[4], turn[5], turn[6],
            dt_p50, dt_p99, dt_max, delay_p50, delay_p99, miss_p99, n ? 100.0 * over2 / n : 0.0,
            n ? 100.0 * over4 / n : 0.0,
            jit_count ? jit[jit_count - 1].client_time - jit[jit_count - 1].level : 0);
}

static void jitter_frame(int64_t presented)
{
    struct jit_frame *f;
    double yaw, sample;

    if (jitter_log < 0) {
        const char *v = getenv("BRO_JITTER_LOG");

        jitter_log = v && *v ? atoi(v) : 0;
        if (jitter_log)
            fprintf(stderr, "[jitter] on (BRO_JITTER_LOG=%d): the view's evenness once a second\n", jitter_log);
    }
    if (jitter_log <= 0)
        return;
    if (!jit_start)
        jit_start = jit_since = presented;
    if (presented - jit_since >= (int64_t)NS_PER_SECOND) {
        jitter_report();
        jit_count = 0;
        jit_since = presented;
    }
    if (jit_count >= JIT_MAX)
        return;
    f = &jit[jit_count++];
    f->t = (double)(presented - jit_start) / NS_PER_MS;
    for (int d = 0; d < 3; d++)
        f->o[d] = MEMF(JIT_VIEWORG + 4u * (uint32_t)d);
    yaw = MEMF(JIT_YAW);
    if (jit_count > 1 || jit_yaw_unwrapped != 0.0) {    /* unwrapped: the turn since the last frame, -180..180 */
        double step = fmod(yaw - jit_yaw_last, 360.0);

        if (step > 180.0)
            step -= 360.0;
        else if (step < -180.0)
            step += 360.0;
        jit_yaw_unwrapped += step;
    } else {
        jit_yaw_unwrapped = yaw;
    }
    jit_yaw_last = yaw;
    f->yaw = jit_yaw_unwrapped;
    f->client_time = (int32_t)MEM32(JIT_CLIENT_TIME);
    f->level = (int32_t)MEM32(GAME_LEVEL_TIME);
    sample = bro_server_step_frame_sample_ms();
    f->delay = sample > 0.0 ? bro_sys_now_ms() - sample : -1.0;
    f->step = bro_server_step_frame_step_ms();
    if (jitter_log >= 2)
        fprintf(stderr, "[jitter] f %.3f %.3f %.3f %.3f %.4f %d %d %.3f %.3f\n", f->t, f->o[0], f->o[1], f->o[2],
                f->yaw, f->client_time, f->level, f->delay, f->step);
}

void ngl_frame_clock_end_frame(void)
{
    int64_t now = now_ns(), drawn, waited, show_at, held = 0;
    int paced_before;                   /* [waw-decomp/bro1] 2026-12-01 smooth pacing waited before the picture */
    uint32_t interval = MEM32(NGL_FRAME_INTERVAL);
    uint64_t vblank, due;

    /* [waw-decomp/bro1] 2026-11-30 the server's entities back (G1) once the picture is made: skinned draws read their
     * bones from the game's memory while ngl_present_frame draws, so a restore before it showed the limbs at the last
     * update while the bodies were drawn between updates (above the update rate). BRO_RESTORE_AFTER_DRAW=0: as before
     * (restore first). bro_server_step.c restores again before the next update in any case. */
    static int restore_after = -1;

    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "frame end: before the picture (a film, smooth pacing)");       /* [waw-decomp/bro1] 2026-12-07 */
    if (restore_after < 0)
        restore_after = getenv("BRO_RESTORE_AFTER_DRAW") ? atoi(getenv("BRO_RESTORE_AFTER_DRAW")) != 0 : 1;
    if (!restore_after)
        bro_server_step_restore();
    if (!clock_start) {
        read_frame_limit();
        clock_start = now;
    } else if (atomic_exchange(&reload_wanted, 0)) {   /* [waw-decomp/bro1] 2026-12-08 f2live */
        pacing = 1;
        limit_ns = 0;
        next_start = 0;
        read_frame_limit();
    }
    cpu.draw_start = cpu_ns();
    if (interval > MAX_INTERVAL)
        interval = MAX_INTERVAL;
    /* [acct2-bro] 2026-11-14: a full-screen film's decoded picture goes on the screen at its own time (ngl_movie.c,
     * display.movie_lead_ms). While the next frame could still be drawn before that time, this one shows the picture
     * before it (ngl_movie_held_picture); otherwise this frame waits for the time and shows it. The wait is never
     * longer than until the next frame could have started (next_start, the frame limit), so the frame rate stays;
     * a time far off (a clock that jumped) is not waited for. */
    show_at = ngl_movie_show_at();
    if (show_at) {
        int64_t t = now_ns(), soonest_next = next_start > t ? next_start : t;

        if (show_at - t > 100000000) {
            ngl_movie_show_now();
        } else if (show_at <= soonest_next + 300000) {
            if (show_at > t) {
                wait_precisely_until(show_at);
                held = now_ns() - t;
            }
            ngl_movie_show_now();
        }
    }
    if (bro_viewstate_on())
        ngl_mesh_viewstate_check();     /* [waw-decomp/bro1] 2026-12-01 P9: added draws against their scenes now */
    paced_before = smooth_present_wait();   /* [waw-decomp/bro1] 2026-12-01 smooth pacing: shown at its plan */
    ngl_present_frame();
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "frame end: after the picture (end-of-frame lists)");           /* [waw-decomp/bro1] 2026-12-07 */
    jitter_frame(now_ns());             /* [waw-decomp/bro1] 2026-12-01 BRO_JITTER_LOG */
    ngl_movie_frame_drawn(now_ns());    /* [acct2-bro] 2026-11-14: for the film's evenness numbers */
    ngl_quad_end_frame();
    ngl_mesh_end_frame();
    ngl_quad_batch_end_frame();
    if (restore_after)
        bro_server_step_restore();      /* [waw-decomp/bro1] 2026-11-30 after the picture (see above) */
    drawn = now_ns();
    cpu.draw_end = cpu_ns();

    if (cap_test.period_ns) {           /* [waw-decomp/bro1] 2026-12-01 BRO_CAP_TEST: this period's limit */
        const int fps = cap_test.fps[((drawn - clock_start) / cap_test.period_ns) % 2];

        if (fps != cap_test.current) {
            cap_test.current = fps;
            limit_ns = fps ? (int64_t)NS_PER_SECOND / fps : 0;
            fprintf(stderr, "[fps] cap test: %d frames a second from now (%.1f s)\n", fps,
                    (double)(drawn - clock_start) / (double)NS_PER_SECOND);
        }
    }
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "frame wait (the game's interval or the frame limit)");         /* [waw-decomp/bro1] 2026-12-07 */
    vblank = vblank_at(now);
    due = flip_vblank + interval;
    if (paced_before) {
        /* [waw-decomp/bro1] 2026-12-01 smooth pacing: the plan held the limit (or the interval) before the picture */
        vblank = vblank_at(now_ns());
        next_start = now_ns() + limit_ns;
    } else if (pacing && vblank < due) {
        wait_until(time_of_vblank(due));
        vblank = vblank_at(now_ns());
        if (vblank < due)
            vblank = due;           /* woke a moment early */
    } else if (limit_ns) {
        /* the port's limit: this frame's end is the next frame's start; no catching up after a slow frame */
        if (next_start > drawn)
            wait_precisely_until(next_start);
        waited = now_ns();
        next_start = (next_start > waited - limit_ns ? next_start : waited) + limit_ns;
        vblank = vblank_at(waited);
    }
    waited = now_ns();
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "frame end: read completions, vblank callbacks");               /* [waw-decomp/bro1] 2026-12-07 */
    run_read_completions();
    trace_movie();
    ngl_movie_frame_end(waited);

    /* The vblanks that went by, each through the game's own callback, as the vblank interrupt ran it. */
    if (vblank > vblanks_run + MAX_CATCH_UP)
        vblanks_run = vblank - MAX_CATCH_UP;
    while (vblanks_run < vblank) {
        run_game_function(NGL_VBLANK_CALLBACK);
        vblanks_run++;
    }
    run_game_function(NGL_FRAME_DONE);
    flip_vblank = vblank;
    bro_view_apply();
#if defined(BRO_MP)
    bro_xnet_frame();           /* [bro1-native1] 2026-12-15 the network layer's own traffic, by elapsed time */
    bro_mp_trace_frame();
#endif
    bro_game_cvars_frame();     /* [f2-menus] the F2 window's changes to the game's cvars go in at the frame's end */
    update_fade_step(waited);   /* [waw-decomp/coord2] */
    count_frame(now, drawn, waited, now_ns(), held);
    bro_viewstate_frame++;      /* [waw-decomp/bro1] 2026-12-01 P9: the next frame's tags */
    bro_stall_frame_done();                                                         /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "the game frame (the game's own code, the level's load)");      /* [waw-decomp/bro1] 2026-12-07 */
    if (bro_viewstate_mode > 0 && bro_viewstate_frame % 18000ul == 0)
        viewstate_summary();    /* [waw-decomp/bro1] 2026-12-01 also every 18000 frames (a run killed at its end) */
    cpu.frame_end = cpu_ns();
}

/* nglAdvanceShaderTime (0x00045640): time += seconds, the vector's four words kept at 0x00901EA0, and then, as the
 * original's call to nglSetSceneTime does, the current scene's time set to the new time. */
/* [waw-decomp/bro1] 2026-12-01 32-bit audit C5 (frame-rate audit B): the sum was kept in the game's float, so each
 * frame's step was rounded to the float's spacing at the running total: at 2^14 s (4.55 h) the spacing is 2 ms and a
 * 1 ms step (1000 fps) rounds to 2 ms (twice the speed); at 2^15 s (9.1 h) it rounds to 0 and the sky and water stop;
 * at 144 fps the same at 36.4 h, at 60 fps at 72.8 h. Now the sum is a double (exact to well under a microsecond for
 * centuries); the game's float gets the double's value each frame (rounded once, never accumulated), and the port's
 * own readers take the double. A value the game wrote itself (a new level's reset) is taken over. */
static double shader_seconds;
static uint32_t shader_written;     /* the float's bits this file wrote last */

double ngl_frame_clock_shader_seconds(void)
{
    if (MEM32(NGL_SHADER_TIME) != shader_written) {     /* the game set it (e.g. 0 at a level's start) */
        union { uint32_t bits; float value; } now = { MEM32(NGL_SHADER_TIME) };

        shader_seconds = now.value;
        shader_written = now.bits;
    }
    return shader_seconds;
}

/* BRO_ONE_RENDER_TIME (bro_server_step.c; PROOF-onetime.md). Before, the shader time [waw-decomp/bro1] 2026-12-07
 * was a sum of each drawn frame's seconds: "now" per drawn frame, while the world is [waw-decomp/bro1] 2026-12-07
 * drawn at the render time (one update behind), and G_FloatOnWater (0x0024E690) read [waw-decomp/bro1] 2026-12-07
 * the float inside the update, i.e. the previous drawn frame's value: a floater was [waw-decomp/bro1] 2026-12-07
 * posed on waves 1 frame old (50/33/17 ms at 20/30/60 fps) and drawn there. Now, while [waw-decomp/bro1] 2026-12-07
 * a render time is handed over each frame, the shader time is a line of it: anchor_s + [waw-decomp/bro1] 2026-12-07
 * (R - anchor_ms) / 1000, anchored where the sum stood when the render time came [waw-decomp/bro1] 2026-12-07
 * (entering play, after a pause or a level's new clock, or a value the game wrote [waw-decomp/bro1] 2026-12-07
 * itself). During each update the float holds that line at the update's own end time [waw-decomp/bro1] 2026-12-07
 * (push / pop), so a floater's poses are the waves' of their updates, and drawn between [waw-decomp/bro1] 2026-12-07
 * them at R (bro_server_step.c) it meets the waves drawn at R. Off (no render time): [waw-decomp/bro1] 2026-12-07
 * the sum as before. [waw-decomp/bro1] 2026-12-07 */
static struct {  /* [waw-decomp/bro1] 2026-12-07 */
    int valid, anchored;  /* [waw-decomp/bro1] 2026-12-07 */
    uint32_t frame;                 /* FRAME_COUNT the render time is for [waw-decomp/bro1] 2026-12-07 */
    /* this frame's render time; the last one the line took [waw-decomp/bro1] 2026-12-07 */
    double render_ms, last_ms;  /* [waw-decomp/bro1] 2026-12-07 */
    double anchor_s, anchor_ms;     /* the line: shader seconds at game ms [waw-decomp/bro1] 2026-12-07 */
} one;  /* [waw-decomp/bro1] 2026-12-07 */
static struct {  /* [waw-decomp/bro1] 2026-12-07 */
    int active;  /* [waw-decomp/bro1] 2026-12-07 */
    uint32_t saved_bits, saved_written, pushed_bits;  /* [waw-decomp/bro1] 2026-12-07 */
    double saved_seconds;  /* [waw-decomp/bro1] 2026-12-07 */
} push;  /* [waw-decomp/bro1] 2026-12-07 */
/* +1 a Com_Frame (bro_server_step.c FRAME_COUNT) [waw-decomp/bro1] 2026-12-07 */
#define ONE_FRAME_COUNT      0x008DDA98u  /* [waw-decomp/bro1] 2026-12-07 */
/* the render time back by more: a new level clock [waw-decomp/bro1] 2026-12-07 */
#define ONE_NEW_CLOCK_MS     100.0  /* [waw-decomp/bro1] 2026-12-07 */
void ngl_frame_clock_set_render_ms(double render_ms, int valid)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    one.valid = valid && isfinite(render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
    one.render_ms = render_ms;  /* [waw-decomp/bro1] 2026-12-07 */
    one.frame = MEM32(ONE_FRAME_COUNT);  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
/* The update's own time on the line into the float, 1; 0 (nothing done) before the line is [waw-decomp/bro1] 2026-12-07
 * anchored. [waw-decomp/bro1] 2026-12-07 */
int ngl_frame_clock_shader_time_push(double game_ms)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    union { uint32_t bits; float value; } t;  /* [waw-decomp/bro1] 2026-12-07 */
    if (push.active || !one.anchored || !isfinite(game_ms))  /* [waw-decomp/bro1] 2026-12-07 */
        return 0;  /* [waw-decomp/bro1] 2026-12-07 */
    /* the game wrote it: re-anchor at the next draw [waw-decomp/bro1] 2026-12-07 */
    if (MEM32(NGL_SHADER_TIME) != shader_written) {  /* [waw-decomp/bro1] 2026-12-07 */
        one.anchored = 0;  /* [waw-decomp/bro1] 2026-12-07 */
        return 0;  /* [waw-decomp/bro1] 2026-12-07 */
    }  /* [waw-decomp/bro1] 2026-12-07 */
    push.saved_bits = MEM32(NGL_SHADER_TIME);  /* [waw-decomp/bro1] 2026-12-07 */
    push.saved_written = shader_written;  /* [waw-decomp/bro1] 2026-12-07 */
    push.saved_seconds = shader_seconds;  /* [waw-decomp/bro1] 2026-12-07 */
    t.value = (float)(one.anchor_s + (game_ms - one.anchor_ms) / 1000.0);  /* [waw-decomp/bro1] 2026-12-07 */
    push.pushed_bits = t.bits;  /* [waw-decomp/bro1] 2026-12-07 */
    MEM32(NGL_SHADER_TIME) = t.bits;  /* [waw-decomp/bro1] 2026-12-07 */
    /* ours: ngl_frame_clock_shader_seconds keeps the drawn value [waw-decomp/bro1] 2026-12-07 */
    shader_written = t.bits;  /* [waw-decomp/bro1] 2026-12-07 */
    push.active = 1;  /* [waw-decomp/bro1] 2026-12-07 */
    return 1;  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
void ngl_frame_clock_shader_time_pop(void)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    if (!push.active)  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    push.active = 0;  /* [waw-decomp/bro1] 2026-12-07 */
    if (MEM32(NGL_SHADER_TIME) == push.pushed_bits) {  /* [waw-decomp/bro1] 2026-12-07 */
        MEM32(NGL_SHADER_TIME) = push.saved_bits;  /* [waw-decomp/bro1] 2026-12-07 */
        shader_written = push.saved_written;  /* [waw-decomp/bro1] 2026-12-07 */
        shader_seconds = push.saved_seconds;  /* [waw-decomp/bro1] 2026-12-07 */
    } else {  /* [waw-decomp/bro1] 2026-12-07 */
        /* the game set it in the update (a level's start): taken over [waw-decomp/bro1] 2026-12-07 */
        one.anchored = 0;  /* [waw-decomp/bro1] 2026-12-07 */
    }  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
void ngl_frame_clock_advance_shader_time(uint32_t vector, uint32_t seconds_bits)
{
    static unsigned calls;
    union { uint32_t bits; float value; } time, seconds;
    uint32_t scene = MEM32(NGL_CUR_SCENE);
    int i;
    int by_render = 0;  /* [waw-decomp/bro1] 2026-12-07 BRO_ONE_RENDER_TIME: from the render time */

    seconds.bits = seconds_bits;
    /* never in an update (RE_BeginFrame 0x0023BDFB is the one caller) [waw-decomp/bro1] 2026-12-07 */
    ngl_frame_clock_shader_time_pop();  /* [waw-decomp/bro1] 2026-12-07 */
    if (one.valid && one.frame == MEM32(ONE_FRAME_COUNT)) {  /* [waw-decomp/bro1] 2026-12-07 */
        /* the game set it [waw-decomp/bro1] 2026-12-07 */
        const int foreign = MEM32(NGL_SHADER_TIME) != shader_written;  /* [waw-decomp/bro1] 2026-12-07 */
        const double now = ngl_frame_clock_shader_seconds();  /* [waw-decomp/bro1] 2026-12-07 */
        double r = one.render_ms;  /* [waw-decomp/bro1] 2026-12-07 */
        if (one.anchored && !foreign && r < one.last_ms) {  /* [waw-decomp/bro1] 2026-12-07 */
            if (one.last_ms - r > ONE_NEW_CLOCK_MS)  /* [waw-decomp/bro1] 2026-12-07 */
                one.anchored = 0;   /* a new level clock [waw-decomp/bro1] 2026-12-07 */
            else  /* [waw-decomp/bro1] 2026-12-07 */
                r = one.last_ms;    /* never back [waw-decomp/bro1] 2026-12-07 */
        }  /* [waw-decomp/bro1] 2026-12-07 */
        if (!one.anchored || foreign) {  /* [waw-decomp/bro1] 2026-12-07 */
            /* this frame steps as before, then the line [waw-decomp/bro1] 2026-12-07 */
            one.anchor_s = now + (double)seconds.value;  /* [waw-decomp/bro1] 2026-12-07 */
            one.anchor_ms = r;  /* [waw-decomp/bro1] 2026-12-07 */
            one.anchored = 1;  /* [waw-decomp/bro1] 2026-12-07 */
        }  /* [waw-decomp/bro1] 2026-12-07 */
        one.last_ms = r;  /* [waw-decomp/bro1] 2026-12-07 */
        by_render = 1;  /* [waw-decomp/bro1] 2026-12-07 */
        shader_seconds = one.anchor_s + (r - one.anchor_ms) / 1000.0;  /* [waw-decomp/bro1] 2026-12-07 */
        time.value = (float)shader_seconds;  /* [waw-decomp/bro1] 2026-12-07 */
    } else {  /* [waw-decomp/bro1] 2026-12-07 */
        /* no render time this frame: the sum, re-anchored when it comes back [waw-decomp/bro1] 2026-12-07 */
        one.anchored = 0;  /* [waw-decomp/bro1] 2026-12-07 */
    }  /* [waw-decomp/bro1] 2026-12-07 */
    if (!by_render)     /* [waw-decomp/bro1] 2026-12-07 the sum, as before: the block below */
    {   /* tests: BRO_SHADER_TIME_START=<s> starts the clock there (a long session without the wait);
         * BRO_SHADER_TIME_DOUBLE=0 sums in the float as before (the A/B) */
        static int start_done, as_float = -1;

        if (as_float < 0) {
            const char *v = getenv("BRO_SHADER_TIME_DOUBLE");

            as_float = v && v[0] == '0';
        }
        if (!start_done) {
            const char *v = getenv("BRO_SHADER_TIME_START");

            start_done = 1;
            if (v && *v) {
                union { uint32_t bits; float value; } start = { 0 };

                start.value = (float)atof(v);
                MEM32(NGL_SHADER_TIME) = start.bits;
                fprintf(stderr, "[ngl] shader time starts at %g s (BRO_SHADER_TIME_START)\n", start.value);
            }
        }
        if (as_float) {
            time.bits = MEM32(NGL_SHADER_TIME);
            time.value += seconds.value;
            shader_seconds = time.value;
        } else {
            shader_seconds = ngl_frame_clock_shader_seconds() + (double)seconds.value;
            time.value = (float)shader_seconds;
        }
    }
    shader_written = time.bits;
    MEM32(NGL_SHADER_TIME) = time.bits;
    if (vector)
        for (i = 0; i < 4; i++)
            MEM32(NGL_SHADER_VECTOR + 4 * i) = MEM32(vector + 4 * i);
    if (scene)
        MEM32(scene + SCENE_TIME) = time.bits;
    bro_server_step_note_shader(shader_seconds);    /* [waw-decomp/bro1] 2026-12-07 BRO_TIME_GAP_LOG */
    if (calls++ % 900 == 0)          /* [waw-decomp/bro1] 12-01: every 900 frames throughout (C5 tests) */
        fprintf(stderr, "[ngl] shader time %.6f s (the game's float %.6f; frame time %g s)\n", shader_seconds,
                (double)time.value, seconds.value);
}
