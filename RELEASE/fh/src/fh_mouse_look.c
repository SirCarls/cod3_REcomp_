/* fh_mouse_look.c: true mouse look for Finest Hour, on the game's own view angles.
 *
 * [fh] 2026-12-01: built from the input-port draft (dev/agents/input-port/sens-alt/fh-mouse-v2). The mouse turns the
 * view itself, 1:1, with no cap and no acceleration. sub_000CE790 is the player's on-foot control update (gen
 * recomp_0014.c), the one place the game writes the view from the controls:
 *   pitch: player+0x530 += action 5 * tuning+0x154, then clamped to -90..90 (sub_000181A0) and stored. Degrees.
 *          sub_000CA440 (0x000CA923) then adds +0x3F0 to it and clamps it to -89..89 (0x42B20000): the range the
 *          game keeps between steps. [fh] 2026-12-01: the mouse clamps to that, not 90: two mv2 runs (cap 20,
 *          cap 5) set 90 and crashed 1 to 2 s later on a broken guest list (signal 11 in sub_001BF690).
 *   yaw:   player+0xE8 = action 1 * tuning+0x1B4 * 4.0 (0x2DBD24). The yaw rate; the heading is stepped from it later.
 * player = ecx at entry, tuning = MEM32(player+0x34C), controller = MEM32(player+0x3D8).
 *
 * Pitch: the counts are degrees (input.mouse_sensitivity), added after the game's own update and clamped as the game
 * clamps. Yaw: the mouse adds the rate that turns exactly its degrees in this one step: deg / (yaw_scale * step s).
 * input.mouse_yaw_scale is the game's degrees a second for one unit of that rate, set from the calibration run.
 * The counts wait in fh_pad.c until an update for pad 0's player runs, so a frame with no game step loses nothing and
 * turns nothing twice, at any frame rate.
 *
 * [fh-native] 2026-12-08 landed (owner 12-08: "FH need mouse support"), taken over from the FH port thread's mv2.
 * A frame's counts are shared out over that frame's updates: below 60 a frame runs 2 to 5 updates of a 60th
 * (fh_frame_split.c, game.whole_60ths_below_60), and each takes what is left over the updates still due
 * (fh_frame_clock_split_more), so the view turns evenly through the frame as a 60 frames a second game would see it,
 * and the last update takes the rest exactly. Above 60 the held frames run no update and their counts wait for the
 * next one. A long stall (more than 5 60ths, the rest dropped) keeps what it could not share for the next frame:
 * every count turns the view once, at any frame rate and through hitches. The test-only aim-assist hook of mv2
 * (sub_000A84E0, FH_TEST_AIM_ASSIST) is not carried. Ours, after Call of Duty 3's port (the mouse's counts added to
 * the view angles once per game update); no third-party code.
 *
 * debug.mouse_look_log (FH_MOUSE_LOOK_LOG): one line an update with the counts, the step, the rate and the pitch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "fh_settings.h"
#include "fh_frame_clock.h"     /* [fh-native] 12-08 fh_frame_clock_split_more: the updates still due this frame */

void fh_lifted_000CE790(void);
void sub_000CE790(void);

int fh_pad_take_mouse(float *dx, float *dy);    /* fh_pad.c */

enum {
    PLAYER_YAW_RATE = 0xE8,     /* the yaw rate the update writes */
    PLAYER_PITCH = 0x530,       /* the pitch, degrees, -90..90 */
    PLAYER_CONTROLLER = 0x3D8,  /* which pad drives this player */
    STEP_60THS = 0x0032166C,    /* this step's length in 60ths of a second (as fh_fade.c) */
    KBM_CONTROLLER = 0,         /* the keyboard and mouse are pad 0 (fh_pad.c) */
};
static const float PITCH_LIMIT = 89.0f;     /* sub_000CA440's clamp, 0x42B20000 and 0xC2B20000 (see above) */

static float get_float(uint32_t a)
{
    uint32_t b = MEM32(a);
    float v;

    memcpy(&v, &b, sizeof v);
    return v;
}

static void set_float(uint32_t a, float v)
{
    uint32_t b;

    memcpy(&b, &v, sizeof b);
    MEM32(a) = b;
}

static struct {
    unsigned generation;
    int read;
    float deg_per_count;
    int invert;
    float yaw_scale;
    int log;
    unsigned updates;
    float pool_x, pool_y;       /* [fh-native] 12-08 the counts taken and not yet turned (this frame's share-out) */
    double turned_x, turned_y;  /* [fh-native] 12-08 all counts turned, for the log's running totals */
} ml;

static void read_settings(void)
{
    if (ml.read && ml.generation == fh_settings_generation())
        return;
    ml.generation = fh_settings_generation();
    ml.deg_per_count = (float)fh_setting_number("input.mouse_sensitivity", "FH_MOUSE_SENSITIVITY", 0.022);
    if (!(ml.deg_per_count > 0.0f && ml.deg_per_count <= 2.0f)) {
        fprintf(stderr, "[fh] mouse look: input.mouse_sensitivity %g is outside 0 to 2; 0.022\n", ml.deg_per_count);
        ml.deg_per_count = 0.022f;
    }
    ml.invert = fh_setting_bool("input.invert_mouse", "FH_INVERT_MOUSE", 0);
    ml.yaw_scale = (float)fh_setting_number("input.mouse_yaw_scale", "FH_MOUSE_YAW_SCALE", 57.29578);
    if (!(ml.yaw_scale > 0.0f))
        ml.yaw_scale = 57.29578f;
    ml.log = fh_setting_bool("debug.mouse_look_log", "FH_MOUSE_LOOK_LOG", 0);
    fprintf(stderr, "[fh] mouse look: %g degrees a count, invert %d, yaw scale %g\n",
            ml.deg_per_count, ml.invert, ml.yaw_scale);
    ml.read = 1;
}

void sub_000CE790(void)
{
    const uint32_t player = g_ecx;    /* taken before the call: the lifted code changes ecx */
    float dx = 0.0f, dy = 0.0f, tx = 0.0f, ty = 0.0f, step_s, pitch;
    int left;

    read_settings();
    fh_lifted_000CE790();           /* the game's own update, stick and all, unchanged */
    ml.updates++;
    if (!(player != 0 && MEM32(player + PLAYER_CONTROLLER) == KBM_CONTROLLER))
        return;
    if (!fh_pad_take_mouse(&tx, &ty)) {
        ml.pool_x = ml.pool_y = 0.0f;   /* mouse look off, or the game hasn't the input: nothing kept */
        return;
    }
    /* [fh-native] 12-08 this update's share: what is left over the updates still due this frame, this one included */
    ml.pool_x += tx;
    ml.pool_y += ty;
    left = fh_frame_clock_split_more();
    if (left > 0) {
        dx = ml.pool_x / (float)(left + 1);
        dy = ml.pool_y / (float)(left + 1);
    } else {
        dx = ml.pool_x;
        dy = ml.pool_y;
    }
    ml.pool_x -= dx;
    ml.pool_y -= dy;
    ml.turned_x += dx;
    ml.turned_y += dy;
    step_s = get_float(STEP_60THS) / 60.0f;
    pitch = get_float(player + PLAYER_PITCH);
    if (dx != 0.0f || dy != 0.0f) {
        float yaw_deg = dx * ml.deg_per_count;              /* right is positive */
        float pitch_deg = -dy * ml.deg_per_count;           /* the mouse's y is down-positive; up looks up */

        if (ml.invert)
            pitch_deg = -pitch_deg;
        pitch += pitch_deg;
        pitch = pitch > PITCH_LIMIT ? PITCH_LIMIT : pitch < -PITCH_LIMIT ? -PITCH_LIMIT : pitch;
        set_float(player + PLAYER_PITCH, pitch);
        /* Why no cap: the rate is the mouse's own motion over this step, a flick is a large rate for one step. */
        if (step_s > 0.0f)
            set_float(player + PLAYER_YAW_RATE,
                      get_float(player + PLAYER_YAW_RATE) + yaw_deg / (ml.yaw_scale * step_s));
    }
    if (ml.log && (dx != 0.0f || dy != 0.0f))
        fprintf(stderr, "[fh] mouse-look: u %u dx %.2f dy %.2f left %d step %.4f rate %.5f pitch %.3f "
                "turned %.1f %.1f\n",
                ml.updates, dx, dy, left, step_s, get_float(player + PLAYER_YAW_RATE), pitch, ml.turned_x,
                ml.turned_y);
}
