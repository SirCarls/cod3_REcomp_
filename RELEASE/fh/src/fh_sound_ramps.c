/* [fh-native] 2026-12-07: the music and ambience volume ramps last the same time at every frame rate
 * (results/fh-fps-audit/FINDINGS-11.md V1).
 *
 * What the game does (Europe v3 default.xbe; read from our recompiled C, build/wrapped/recomp_0007.c:8538-8640,
 * 0x0006B5EB-0x0006B6F9, and the audit's reading of 0x00098140):
 *   0x0006B320 is the sound update. Besides its voice timers (which use the step and are right), it moves four
 *   volume levels by a fixed amount per call, each amount 1 / N with N a whole number from the sound settings:
 *     0x00321088 falls by [0x00348210] down to [0x0034A978]   (a scale on every voice's level, 0x0006B1A0)
 *     0x0032108C falls by [0x00349628] down to [0x0034A968]
 *     0x0034A9F4 rises by [0x00348214] up to   [0x0034A974]   (a scale on the level written at 0x00069BC4)
 *     0x0034A9F8 rises by [0x00349620] up to   [0x0034A990]
 *   Each move is clamped at its target. The in-play loop calls 0x0006B320 once per update (0x000A311B), but the
 *   front-end and loading loops (0x000A4FF0, 0x000A53D0, 0x000A5680, 0x000A5810) call it once per drawn frame. A ramp
 *   of N calls then lasts N frames: 2.4x too short at 144 frames a second, 5x at 300, near instant unlimited, and 3x
 *   too long at 20.
 *
 * What this does: the port's sub_0006B320 (fh/config/wrapped_functions.tsv; fh_wrap.py renames the recompiled one
 * fh_lifted_0006B320) multiplies the four amounts by the frame's step in 60ths (0x0032166C, set by the loop's own call
 * of the frame timer, fh_frame_clock.c) for the call, then puts them back. A ramp then moves (step / N) a call, so a
 * full ramp takes N / 60 s of game time at any rate: the console's length at 60. The clamps stop any overshoot.
 *   - step 1 (60, or a whole 60th gathered above 60 in play): unchanged, as the console.
 *   - step 0 (a held frame, or the game stopped): the ramps don't move, as no time passed.
 *   - step 3 (20 frames a second): three 60ths' worth a call.
 *   - The step is the game's, so it is held to the game's limit of 5; below 12 frames a second the ramps follow game
 *     time, as everything else in the game does.
 * An amount the game changes during the call (a new sound setting) is kept, not put back.
 * Each ramp that runs from its start to its target is written to the log with its length in ms and calls
 * ("[fh] sound: ramp"), the first RAMP_LOGS_MOST of them: the same length at every frame rate is the proof.
 * sound.ramps_by_step = false (FH_SOUND_RAMPS_BY_STEP=0) is the game as it was.
 *
 * Ours, from the project's any-frame-rate rule; no third-party code. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"           /* MEM32: guest memory */
#include "fh_host.h"                /* fh_host_now_ns: a steady clock */
#include "fh_settings.h"

#define STEP            0x0032166Cu     /* float: the frame's step in 60ths (fh_frame_clock.c) */
#define STEP_MOST       5.0f            /* the game's own limit (0x002E38F0): a guard only */

void fh_lifted_0006B320(void);
void sub_0006B320(void);

static const uint32_t amounts[4] = { 0x00348210u, 0x00349628u, 0x00348214u, 0x00349620u };
static const uint32_t levels[4] = { 0x00321088u, 0x0032108Cu, 0x0034A9F4u, 0x0034A9F8u };
#define RAMP_LOGS_MOST  40              /* ramp lengths written to the log, for the proof at every frame rate */

static float get_float(uint32_t address)
{
    uint32_t bits = MEM32(address);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t float_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static int ramps_on(void)
{
    static int v = -1;
    if (v < 0) {
        v = fh_setting_bool("sound.ramps_by_step", "FH_SOUND_RAMPS_BY_STEP", 1);
        fprintf(stderr, "[fh] sound: the music and ambience volume ramps (0x0006B320) %s\n",
                v ? "move by the frame's step, so they last the same time at any frame rate (sound.ramps_by_step)"
                  : "move a fixed amount a call, as the game (sound.ramps_by_step off)");
    }
    return v;
}

/* A ramp's start and end, by watching the level move from one call to the next. */
static void watch_ramps(const uint32_t before[4])
{
    static uint64_t started_ns[4];
    static unsigned long calls[4];
    static float from[4];
    static unsigned logs;
    const uint64_t now = fh_host_now_ns();

    for (int i = 0; i < 4; i++) {
        const int moved = MEM32(levels[i]) != before[i];
        if (moved && !started_ns[i]) {
            uint32_t b = before[i];
            memcpy(&from[i], &b, sizeof from[i]);
            started_ns[i] = now;
            calls[i] = 0;
        }
        if (started_ns[i])
            calls[i]++;
        if (started_ns[i] && !moved) {
            if (logs < RAMP_LOGS_MOST && calls[i] > 2) {
                logs++;
                fprintf(stderr, "[fh] sound: ramp %d (0x%08X): %.4f -> %.4f in %.0f ms, %lu calls\n", i,
                        (unsigned)levels[i], (double)from[i], (double)get_float(levels[i]),
                        (double)(now - started_ns[i]) / 1e6, calls[i] - 1);
            }
            started_ns[i] = 0;
        }
    }
}

void sub_0006B320(void)
{
    static unsigned long calls_scaled, calls_held;
    uint32_t kept[4], written[4], before[4];
    float step = get_float(STEP);

    for (int i = 0; i < 4; i++)
        before[i] = MEM32(levels[i]);
    if (!ramps_on() || step == 1.0f || !(step == step)) {      /* off, as the console, or not a number */
        fh_lifted_0006B320();
        watch_ramps(before);
        return;
    }
    if (step < 0.0f)
        step = 0.0f;
    if (step > STEP_MOST)
        step = STEP_MOST;
    if (step == 0.0f)
        calls_held++;
    else if (++calls_scaled == 1)
        fprintf(stderr, "[fh] sound: first volume ramp call with a step of %.3f\n", step);

    for (int i = 0; i < 4; i++) {
        kept[i] = MEM32(amounts[i]);
        written[i] = float_bits(get_float(amounts[i]) * step);
        MEM32(amounts[i]) = written[i];
    }
    fh_lifted_0006B320();
    for (int i = 0; i < 4; i++)
        if (MEM32(amounts[i]) == written[i])        /* the game did not set a new amount during the call */
            MEM32(amounts[i]) = kept[i];
    watch_ramps(before);
}
