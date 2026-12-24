/* [fh-native] 2026-12-07: the in-play update in whole 60ths below 60 frames a second (fh-fps-audit A2; the root fix
 * for A1, C1, C2, E1, F1 and F2 in FPS-AUDIT-TRACKER.md).
 *
 * What the game does (Europe v3 default.xbe; read from our recompiled C, sw1/work/fh/gen/recomp_0011.c):
 *   the in-play loop 0x000A32C0 calls 0x0012C8D0 (the disc's state, returns 1), then the loop body 0x000A2FE0, then
 *   0x0012C970, once a frame. The body calls the frame timer (0x000A44C0, fh_frame_clock.c) first, then, in play and
 *   with a step above 0, the update (its block 7: 0x000A305F-0x000A3214, 0x0006B320 the sound among it) and the
 *   drawing 0x000DCB90(0) at 0x000A3221 (returning to 0x000A3228), which ends in the game's Swap. The body's return
 *   value is not used (0x000A3381 calls 0x0012C970 next).
 *   Everything in the update is moved by the frame's step (0x0032166C, 60ths, at most 5). On the Xbox that step was
 *   about 1; below 60 frames a second it is 2 (30), 3 (20) or more, and code that was only ever run with about 1
 *   goes wrong with it: things cut to whole numbers each frame, integrations that overshoot, gravity and turns that
 *   go further a frame (FPS-AUDIT-TRACKER.md A1, C1, C2, E1 0x00070FE0, F1 0x000C9E30, F2 0x000F5200).
 *
 * What this does: game.whole_60ths_below_60 (FH_WHOLE_60THS, on by default) runs the body once per whole 60th of the
 * frame's time, each with a step of exactly 1 (x the time scale), and draws once, after the last. The frame timer
 * (fh_frame_clock.c, split_long_frame) works out how many: n = whole part of (the frame's 60ths + what was carried
 * + 0.1), at most 5 (the game's own limit), the rest carried to the next frame (between -0.1 and 1, so a 60th
 * measured at 16.5 or 16.9 ms is still one update and 60 frames a second never doubles or drops one). 0 updates
 * only when a frame and the carry add up to under 0.9 of a 60th (a held frame, as above 60).
 *   - sub_000A2FE0 (here) calls the game's body; then, while the timer says more are due, calls it again (the
 *     return address the loop pushed, put back each time). Before each further call it checks that the game would
 *     have run the body again without the loop's own work in between: the loop's flags (0x003B46D0) still say in
 *     the loop (bit 0) with none of its jobs asked for (0x02 a load, 0x04 the end, 0x08, 0x10 draw-only, 0x20),
 *     0x003BE2C9 clear, and the timer's mode still 0 or 6. Otherwise the rest are dropped.
 *   - The timer, on a further call, only steps the game: a step of 1 (x the time scale), the countdown, the game's
 *     time and its frame count, the camera shake's frame time (the frame's time / n); not the tick counts.
 *   - sub_000DCB90 (here) skips the drawing on all but the last of a frame's updates when called from 0x000A3221
 *     (the ret only, so 0x000A3228's add esp, 4 takes the argument), and on the last draws with the step set to all
 *     the steps since the last drawing (at most 5), as the original's one frame of that length would: what the
 *     drawing moves by the step (the screen fade 0x000DC320, 0x000DC520, 0x000DC5A0, 0x000A84E0; found with
 *     a2/step_readers.py) sees the same step as before. If the further updates stopped early, the drawing is done
 *     here after them, as the game would have drawn after its update.
 * At 60 and above nothing changes: one update a frame, with whole 60ths as before (the step only rounds to 1 where
 * the frame measured 0.9-1.1 of a 60th). game.fixed_step_above_60 off or game.fine_frame_clock off turns this off
 * too (the timer's own step every frame). Ours, from the project's any-frame-rate rule and CoD3's fixed 1/60 s
 * updates (server_step.cpp); FinestHourRemastered runs the game at 60 only. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"           /* MEM8, MEM32, PUSH32, g_esp and the other registers: guest state */
#include "fh_frame_clock.h"
#include "fh_subtitle.h"
#include "fh_weapon_animations.h"

#define PLAY_FLAGS          0x003B46D0u     /* the in-play loop's flags */
#define PLAY_LOOP_ON        0x01u           /* the loop goes on while set (0x000A33A7) */
#define PLAY_JOBS           0x3Eu           /* 0x02, 0x04, 0x08, 0x10, 0x20: work the loop does between bodies */
#define PLAY_PENDING        0x003BE2C9u     /* byte: 0x000A4360 is due at the loop's top */
#define MODE                0x003B479Cu     /* the timer's mode: 0 and 6 step by the time */
#define STEP                0x0032166Cu
#define STEP_UNLIMITED      0x00321670u
#define DRAW_RETURN         0x000A3228u     /* the in-play update's call of the drawing (at 0x000A3221) returns here */

void fh_lifted_000A2FE0(void);
void fh_lifted_000DCB90(void);
void sub_000A2FE0(void);
void sub_000DCB90(void);

static int drawing_late;                    /* [glyphs-1221] draw_now: no update since the drawing left out */
static int draw_skipped;                    /* the last in-play drawing was skipped for a further update */
static unsigned long frames_split, frames_stopped, draws_after;

static uint32_t float_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static int may_run_again(uint32_t flags_at_start)
{
    const uint32_t flags = MEM32(PLAY_FLAGS);
    const uint32_t mode = MEM32(MODE);

    if (!(flags & PLAY_LOOP_ON) || (flags & PLAY_JOBS) || flags != flags_at_start)
        return 0;
    if (MEM8(PLAY_PENDING) || (mode != 0 && mode != 6))
        return 0;
    return 1;
}

/* The in-play drawing, as the body calls it at 0x000A3221 (cdecl, 0), every register put back after. */
static void draw_now(void)
{
    uint32_t eax_was = g_eax, ebx_was = g_ebx, ecx_was = g_ecx, edx_was = g_edx;
    uint32_t esi_was = g_esi, edi_was = g_edi, ebp_was = g_ebp, esp_was = g_esp;

    PUSH32(g_esp, 0u);
    PUSH32(g_esp, DRAW_RETURN);
    drawing_late = 1;
    sub_000DCB90();
    drawing_late = 0;
    g_eax = eax_was;
    g_ebx = ebx_was;
    g_ecx = ecx_was;
    g_edx = edx_was;
    g_esi = esi_was;
    g_edi = edi_was;
    g_ebp = ebp_was;
    g_esp = esp_was;
}

void sub_000A2FE0(void)
{
    const uint32_t ret = MEM32(g_esp);      /* 0x000A3381: the loop's call */
    const uint32_t flags = MEM32(PLAY_FLAGS);
    int ran = 1;

    fh_lifted_000A2FE0();                   /* the timer in it says how many more updates this frame is due */
    while (fh_frame_clock_split_more() > 0) {
        if (!may_run_again(flags)) {
            fh_frame_clock_split_drop();
            if (++frames_stopped <= 5)
                fprintf(stderr, "[fh] update: further updates of a frame stopped after %d (flags 0x%02X, mode %u)\n",
                        ran, (unsigned)(MEM32(PLAY_FLAGS) & 0xFFu), (unsigned)MEM32(MODE));
            break;
        }
        fh_frame_clock_split_next();        /* the timer's next call only steps the game by 1 */
        PUSH32(g_esp, ret);
        fh_lifted_000A2FE0();
        ran++;
    }
    if (ran > 1 && ++frames_split == 1)
        fprintf(stderr, "[fh] update: first frame run as %d updates of a 60th (game.whole_60ths_below_60)\n", ran);
    if (draw_skipped) {                     /* stopped before the last update drew */
        draw_now();
        if (++draws_after <= 5)
            fprintf(stderr, "[fh] update: drawn after %d updates (the last didn't reach the drawing)\n", ran);
    }
    fh_weapon_animations_update();          /* [fh-rocket] 2026-12-22 */
}

void sub_000DCB90(void)
{
    double owed, owed_unlimited, limit;
    uint32_t step_was, unlimited_was;

    if (MEM32(g_esp) != DRAW_RETURN || !fh_frame_clock_split_on()) {
        fh_subtitle_before_drawing(!fh_frame_clock_drawing_held());     /* [glyphs-1221] 2026-12-21 */
        fh_lifted_000DCB90();
        return;
    }
    if (fh_frame_clock_split_more() > 0) {  /* another update follows: the drawing after it */
        g_esp += 4;                         /* the ret; 0x000A3228's add esp, 4 takes the argument */
        draw_skipped = 1;
        fh_subtitle_drawing_left_out();     /* [glyphs-1221] 2026-12-21 */
        fh_frame_clock_split_draw_skipped(1);
        return;
    }
    fh_frame_clock_split_draw_steps(&owed, &owed_unlimited, &limit);
    draw_skipped = 0;
    fh_frame_clock_split_draw_skipped(0);
    step_was = MEM32(STEP);
    unlimited_was = MEM32(STEP_UNLIMITED);
    MEM32(STEP) = float_bits((float)(owed > limit ? limit : owed));
    MEM32(STEP_UNLIMITED) = float_bits((float)owed_unlimited);
    fh_subtitle_before_drawing(!drawing_late);  /* [glyphs-1221] 2026-12-21 */
    fh_lifted_000DCB90();
    MEM32(STEP) = step_was;
    MEM32(STEP_UNLIMITED) = unlimited_was;
}
