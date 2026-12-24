/* Big Red One: the game's update in fixed steps whatever the frame rate, and the moving things drawn between them.
 *
 * [waw-decomp/bro1] 2026-11-25, the owner's frame-rate work (coordinator's audit G1, C5, M1, M2; acct2-fh's
 * BRO-FRAMERATE-AUDIT.md B2). Call of Duty 3's game/server_step.cpp is the same idea for its sibling engine; nothing
 * of it is used here (Big Red One is x86 code with other structures), only the plan.
 *
 * How a frame runs (read from the generated C of default.xbe; names from the CoD2-BRO-Native-Loader's table):
 * Com_Frame (0x002A70C0) takes the frame's whole milliseconds from Com_ModifyMsec (0x002937A0), writes the frame
 * globals (0x008DDA9C msec, 0x008DDAA0 msec / 1000, 0x008DDAA4 1000 / msec, 0x008DDAA8 a float clock += msec / 1000),
 * runs the script threads (Scr_RunThreads 0x0030B9E0) and then SV_Frame (0x002F4400), which calls SV_RunGameFrame
 * (0x002F2E40) -> G_RunFrame (0x00274660) ONCE with the frame's msec, then SV_SendClientMessages; then CL_Frame draws.
 * The player's own movement is not in G_RunFrame (ClientThink runs once a usercmd through G_vmMain), so it is not
 * touched here. G_RunFrame moves the AI (Actor_Think), entities, missiles, vehicles, the animations of everything
 * with a model (0x002CF530 / 0x002D7F20, by the step's seconds) and advances level.time by its msec.
 *
 * So the AI thought once a drawn frame: twice as often at 60 as on the Xbox's 30, 5x at 144; everything counted per
 * G_RunFrame (Actor_RecordMoveHistory's 10-frame slots, audit M1; the turrets' 1000/msec rate, M4) changed with the
 * frame rate, and above 100 fps the frames' whole milliseconds alternate (6/7 at 144, 2/3 above 300: M3).
 *
 * Here:
 *  - SV_RunGameFrame is done natively: G_RunFrame runs in whole steps of 1/BRO_SERVER_HZ s (60 by default: 16, 17,
 *    17 ms, the game's own milliseconds at 60 fps), none, one or several in a frame, each with the frame globals set
 *    to the step's (so AI, turrets and vehicles see the step they run in). Time is never lost or added: the steps'
 *    milliseconds add up to the frames' (a carry of under one step stays). As the physics (bro_physics_step.c), a
 *    step is taken once three quarters of one is due, so at 60 fps every frame gets exactly one step. A paused frame
 *    (0 ms) runs G_RunFrame(0) once, as the game does. BRO_SERVER_HZ=0: one update a frame, as the game does.
 *  - Drawing between steps (BRO_SERVER_SMOOTH, on): the client game draws the server's own entities (an actor's
 *    drawn origin is its r.currentOrigin, +0x140, CG_CalcEntityLerpPositions 0x002821E0). After the steps, each
 *    TR_INTERPOLATE entity (actors, vehicles: pos.trType +0x14 == 1) but the player gets its origin and angles set
 *    between the last two steps (one step behind at most, by how far the clock is into the next step); the server's
 *    own values are put back after the frame is drawn (nglEndFrame) or, at the latest, before the next step.
 *  - The drawing's frame time (audit C5): after the steps, 0x008DDAA0 (read by RE_BeginFrame's shader time,
 *    FX_DrawEffects, R_SetupEntityLighting, CameraShake_Evaluate) is the frame's real time with the part of a
 *    millisecond the game's clock didn't count, so effects move by the real frame time (6.94 ms at 144, not 6/7/7).
 *    The sum stays the game's (the fractions telescope). BRO_DRAW_SUBMS=0: msec / 1000, as the game.
 *  - The script threads (Scr_RunThreads 0x0030B9E0, once a Com_Frame by the frame's seconds, before SV_Frame) run
 *    once a step instead, by the step's seconds, just before its G_RunFrame (as Call of Duty 3's scripts follow its
 *    server tick): a thread waiting a frame now waits a step at any frame rate, and the scripts' clock is the level's.
 *    Com_Frame's call is kept for the step; if no step takes it (a frame SV_Frame didn't run), the next call runs it.
 *  - The front end's float clock 0x008DDAA8 (audit M2): Com_ModifyMsec is done natively (the same rules) and puts
 *    the clock back to a double total before Com_Frame adds the next frame, so its rounding no longer piles up over a
 *    long session (after 9 hours a 1 ms step rounded to 0 and the menus' timers stopped). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>              /* [waw-decomp/bro1] 2026-12-01 probes R and W: their seconds */

#include "recomp_types.h"
#include "ngl_log.h"
#include "ngl_scene.h"      /* ngl_call_game */
#include "bro_viewstate.h"  /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */
#include "bro_debug.h"      /* [waw-decomp/bro1] 2026-12-07 the stall watchdog's notes (BRO_STALL_LABEL) */
#include "bro_cmd_split.h"  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step: BRO_CMD_PER_STEP */

#define G_RUN_FRAME             0x00274660u /* G_RunFrame(int msec), cdecl */
#define SV_GAME_FRAME_COUNT     0x0093FC28u /* +1 an update, never 0 */
#define SV_IN_GAME_FRAME        0x0095F510u /* 1 while G_RunFrame runs, and for the whole of SV_PacketEvent (0x002C9DE0) */
#define SV_TIME                 0x0092F094u /* SV_Frame's copy of level.time, for the client game */
#define LEVEL_TIME              0x0098540Cu /* level.time (ms): moved a step at a time with (T); the frames' clock without it (E4) */
#define LEVEL_FRAMENUM          0x00985408u /* level.framenum: +1 an update (G_RunEntity runs an entity once a number) */
#define LEVEL_PREVIOUS_TIME     0x00985410u /* level.previousTime */

#define FRAME_MSEC              0x008DDA9Cu /* int: max(msec, 1) */
#define FRAME_SECONDS           0x008DDAA0u /* float: msec / 1000 */
#define FRAME_RATE              0x008DDAA4u /* float: 1000 / msec */
#define FE_CLOCK                0x008DDAA8u /* float: += msec / 1000 every frame */
#define FRAME_COUNT             0x008DDA98u /* +1 a Com_Frame */

#define DVAR_FIXEDTIME          0x0093FCC0u /* -> dvar, int at +0x20 */
#define DVAR_TIMESCALE          0x0093FCE4u /* -> dvar, float at +0x1C */
#define DVAR_PAUSED             0x0093FCD8u /* -> dvar, int at +0x20 */
#define COM_FRAME_TIME          0x0098F2D4u /* int: the frame's time on the game's millisecond clock */
#define SYS_TSC_NEED_BASE       0x008FEF19u /* byte: 1 until Sys_Milliseconds takes its base */
#define SYS_TSC_BASE            0x0098B7F8u /* 64-bit rdtsc at the first Sys_Milliseconds */
#define SYS_MS_PER_TICK         0x0083ED64u /* float: 1 / 733,333 */

#define ENT_LIST                0x00984CECu /* -> the entity handles G_RunFrame walks */
#define ENT_LIST_COUNT          0x00984CF4u
#define ENT_TABLE               0x0097A968u /* 8 bytes an entry: the entity, its handle's sequence */
#define ENT_TABLE_SIZE          0x540u
#define CG_PLAYER               0x0095F534u /* -> +4: the player's entity */
#define ENT_POS_TYPE            0x14u       /* pos.trType: 1 = TR_INTERPOLATE */
#define ENT_POS_BASE            0x20u
#define ENT_APOS_TYPE           0x38u
#define ENT_APOS_BASE           0x44u
#define ENT_ORIGIN              0x140u      /* r.currentOrigin */
#define ENT_ANGLES              0x150u      /* r.currentAngles */
/* [waw-decomp/bro1] 2026-12-01 (S2) s.eFlags and its teleport bit: GScr_ActorTryTeleport (0x003063C0) does
 * eFlags ^= 8 at 0x00306571 when the move is over 128 units (distance squared > 16384.0, 0x0083EE50), and
 * Turret_ClampPlayerViewAngles (0x0026CE50) at 0x0026D06D; TeleportPlayer (0x0024EEC0) the same bit in the player's
 * state (+0x23C -> +0xC0). The game toggles it so a teleport is not drawn as a move. */
#define ENT_EFLAGS              0x10u
#define ENT_TREAD               0xA0u       /* [waw-decomp/bro1] 2026-12-07 B4 the tread scroll (int, u x 1000) */
#define ENT_VEHICLE             0x248u      /* [waw-decomp/bro1] 2026-12-07 B4 the vehicle info (0: not a vehicle) */
static int tread_lerp = 1;          /* [waw-decomp/bro1] 2026-12-07 B4 BRO_TREAD_LERP */
#define EF_TELEPORT_BIT         0x8u

/* [waw-decomp/bro1] 2026-11-25 on again (tree12): one G_RunFrame a drawn frame at most (run_update below) keeps the
 * soldiers drawn; frame dumps at 30, 144 and uncapped steady (runs f12g-troina_*). */
#define DEFAULT_HZ              60
#define MOST_HZ                 240
#define MOST_STEPS              6           /* Com_ModifyMsec caps a frame at 100 ms: 6 steps of 1/60 */
#define SNAP_DISTANCE           256.0f      /* moved farther in one step: a teleport, drawn where it is */
#define REPORT_FRAMES           18000ul

/* The settings, read once. */
static int server_hz = -1, smooth = 1, draw_subms = 1, step_log;
static int smooth_bones = 1;            /* [waw-decomp/bro1] the skeletons drawn between updates too */
static int smooth_time = 1;             /* [waw-decomp/bro1] (G3) the client game's time between updates too */
static int step_time = 1;               /* [bro1-native1] the level's clock and frame number moved a step at a time */
/* [waw-decomp/bro1] 2026-12-01 (E) whether to draw between updates, decided by the frame rate (more drawn frames than
 * updates over seconds) instead of by one frame's length; (D) the most steps in a frame from the rate, not 6. */
static int by_rate = 1, most_steps = MOST_STEPS;
/* [waw-decomp/bro1] 2026-12-01 (S1) bones drawn between updates as rigid motions (rotation slerped by the shortest arc,
 * translation lerped); (S2) a teleport drawn where it is when the game's own teleport bit toggled. */
static int bone_slerp = 1, snap_by_bit = 1;
/* [waw-decomp/bro1] 2026-12-01 jitter (proof/PROOF-jitter.md): (F1) drawn between updates at every frame rate on one
 * exact drawn time, the player's clock with it; (F2) the view's origin at that exact time; (F3) the physics objects
 * drawn between updates too */
static int interp_always = 1, view_subms = 1, phys_between = 1;
/* BRO_ONE_RENDER_TIME (proof/PROOF-onetime.md, ALIGN-CLOCKS.md): one render time a [waw-decomp/bro1] 2026-12-07
 * drawn frame, every moved model drawn at it, the shader time derived from it; env [waw-decomp/bro1] 2026-12-07
 * only, default on, 0 = as before. BRO_TIME_GAP_LOG=1: each mover kind's gap to the [waw-decomp/bro1] 2026-12-07
 * render time every BRO_TIME_GAP_FRAMES frames (120). [waw-decomp/bro1] 2026-12-07 */
static int one_time = 1, gap_log, gap_frames = 120;  /* [waw-decomp/bro1] 2026-12-07 */
/* its three parts, named as CoD3's (CLOCKALIGN.md section 3), each its own switch under [waw-decomp/bro1] 2026-12-07
 * the umbrella (each default on; the umbrella 0 turns all three off): [waw-decomp/bro1] 2026-12-07
 * BRO_SCENE_TIME_DRAW_INSTANT the shader time = base + R (and each update's own time [waw-decomp/bro1] 2026-12-07
 * inside it, for the floaters); BRO_DRAW_MOVERS_AT_INSTANT the client time (movers, the [waw-decomp/bro1] 2026-12-07
 * player's clock) at R on every frame (G3 at alpha 1 too: "- due"); [waw-decomp/bro1] 2026-12-07
 * BRO_DRAW_UPDATE_SNAPSHOT every model that moved in the last update kept around it and [waw-decomp/bro1] 2026-12-07
 * drawn at R (bones and trType 0 poses). [waw-decomp/bro1] 2026-12-07 */
static int scene_instant = 1, movers_instant = 1, update_snapshot = 1;  /* [waw-decomp/bro1] 2026-12-07 */

static int env_int(const char *name, int fallback)
{
    const char *value = getenv(name);

    return value && *value ? atoi(value) : fallback;
}

static void read_settings(void)
{
    if (server_hz >= 0)
        return;
    server_hz = env_int("BRO_SERVER_HZ", DEFAULT_HZ);
    if (server_hz < 0 || server_hz > MOST_HZ)
        server_hz = DEFAULT_HZ;
    smooth = env_int("BRO_SERVER_SMOOTH", 1) != 0;
    tread_lerp = env_int("BRO_TREAD_LERP", 1) != 0;     /* [waw-decomp/bro1] 2026-12-07 B4 */
    smooth_bones = smooth && env_int("BRO_SERVER_SMOOTH_BONES", 1) != 0;   /* [waw-decomp/bro1] the skeletons too */
    smooth_time = smooth && env_int("BRO_SERVER_SMOOTH_TIME", 1) != 0;     /* [waw-decomp/bro1] (G3) */
    by_rate = smooth && env_int("BRO_INTERP_BY_RATE", 1) != 0;              /* [waw-decomp/bro1] 12-01 (E) */
    /* [waw-decomp/bro1] 12-01 (D) Com_ModifyMsec's 100 ms cap in steps of this rate, rounded up: 6 at 60, 24 at 240
     * (a constant 6 dropped time at a raised rate below 40 fps). BRO_MOST_STEPS_BY_HZ=0: 6, as before. */
    most_steps = server_hz && env_int("BRO_MOST_STEPS_BY_HZ", 1) ? (100 * server_hz + 999) / 1000 : MOST_STEPS;
    draw_subms = env_int("BRO_DRAW_SUBMS", 1) != 0;
    step_time = env_int("BRO_SERVER_STEP_TIME", 1) != 0;                    /* [bro1-native1] (T) */
    /* [waw-decomp/bro1] 2026-12-01 (S1) BRO_BONE_SLERP=0: each of a bone's 16 floats mixed alone, as before (a turn
     * of D drawn shrunk by sqrt(1 - 2a(1-a)(1 - cos D))). (S2) BRO_SNAP_BY_TELEPORT_BIT=0: snapped by the distance
     * (SNAP_DISTANCE) alone, as before. Both default on: they fix the port's drawing between updates. */
    bone_slerp = env_int("BRO_BONE_SLERP", 1) != 0;
    snap_by_bit = env_int("BRO_SNAP_BY_TELEPORT_BIT", 1) != 0;
    step_log = env_int("BRO_SERVER_LOG", 0);
    /* [waw-decomp/bro1] 2026-12-01 jitter F1-F3, each default on (they fix the port's drawing between updates);
     * BRO_INTERP_ALWAYS=0 is the E window as before (BRO_INTERP_BY_RATE then counts), BRO_VIEW_SUBMS=0 and
     * BRO_PHYSICS_DRAWN_BETWEEN=0 as before */
    interp_always = smooth && server_hz && env_int("BRO_INTERP_ALWAYS", 1) != 0;
    view_subms = env_int("BRO_VIEW_SUBMS", 1) != 0;
    phys_between = smooth && server_hz && env_int("BRO_PHYSICS_DRAWN_BETWEEN", 1) != 0;
    one_time = env_int("BRO_ONE_RENDER_TIME", 1) != 0;     /* [waw-decomp/bro1] 2026-12-07 */
    scene_instant = one_time && env_int("BRO_SCENE_TIME_DRAW_INSTANT", 1) != 0;    /* [waw-decomp/bro1] 2026-12-07 */
    movers_instant = one_time && env_int("BRO_DRAW_MOVERS_AT_INSTANT", 1) != 0;  /* [waw-decomp/bro1] 2026-12-07 */
    update_snapshot = one_time && env_int("BRO_DRAW_UPDATE_SNAPSHOT", 1) != 0;  /* [waw-decomp/bro1] 2026-12-07 */
    gap_log = env_int("BRO_TIME_GAP_LOG", 0);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_frames = env_int("BRO_TIME_GAP_FRAMES", 120);  /* [waw-decomp/bro1] 2026-12-07 */
    if (gap_frames < 1)  /* [waw-decomp/bro1] 2026-12-07 */
        gap_frames = 120;  /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[server] one render time a frame %s (BRO_ONE_RENDER_TIME=%d); "  /* [waw-decomp/bro1] 2026-12-07 */
            "time gaps %s (BRO_TIME_GAP_LOG=%d, every %d frames)\n",  /* [waw-decomp/bro1] 2026-12-07 */
            one_time ? "on: every moved model, the shader time and the floaters' "  /* [waw-decomp/bro1] 2026-12-07 */
            "waves at it"  /* [waw-decomp/bro1] 2026-12-07 */
            : "off, as before", one_time, gap_log ? "logged" : "not logged",  /* [waw-decomp/bro1] 2026-12-07 */
            gap_log,  /* [waw-decomp/bro1] 2026-12-07 */
            gap_frames);  /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[server] one render time parts: scene time at the draw "  /* [waw-decomp/bro1] 2026-12-07 */
            "instant %d "  /* [waw-decomp/bro1] 2026-12-07 */
            "(BRO_SCENE_TIME_DRAW_INSTANT), movers at the instant %d "  /* [waw-decomp/bro1] 2026-12-07 */
            "(BRO_DRAW_MOVERS_AT_INSTANT), draw-update snapshot %d "  /* [waw-decomp/bro1] 2026-12-07 */
            "(BRO_DRAW_UPDATE_SNAPSHOT)\n", scene_instant, movers_instant,  /* [waw-decomp/bro1] 2026-12-07 */
            update_snapshot);  /* [waw-decomp/bro1] 2026-12-07 */
    if (server_hz)
        fprintf(stderr, "[server] the game's update in fixed steps of 1/%d s, whatever the frame rate%s "
                "(BRO_SERVER_HZ=0: one update a frame, as the game does)\n", server_hz,
                smooth ? ", moving things drawn between them" : "");
    else
        fprintf(stderr, "[server] one update a frame with the frame's time, as the game does (BRO_SERVER_HZ=0)\n");
    if (server_hz && smooth)    /* [waw-decomp/bro1] 2026-12-01 (S1, S2) */
        fprintf(stderr, "[server] bones between updates %s (BRO_BONE_SLERP=%d); teleports snapped by %s "
                "(BRO_SNAP_BY_TELEPORT_BIT=%d)\n", bone_slerp ? "as rigid turns (slerp)" : "mixed per float, as before",
                bone_slerp, snap_by_bit ? "the game's teleport bit, then by distance" : "distance alone, as before",
                snap_by_bit);
    if (server_hz && smooth)    /* [waw-decomp/bro1] 2026-12-01 jitter F1-F3 */
        fprintf(stderr, "[server] drawn between updates %s (BRO_INTERP_ALWAYS=%d); the view at its exact time %s "
                "(BRO_VIEW_SUBMS=%d); physics objects %s (BRO_PHYSICS_DRAWN_BETWEEN=%d)\n",
                interp_always ? "at every rate, one update behind, the player's clock with it" : "by the rate (E)",
                interp_always, view_subms ? "on" : "off", view_subms,
                phys_between ? "drawn between updates" : "at their last update, as before", phys_between);
}

/* The game's millisecond clock with the part of a millisecond it hasn't counted: 0 to 1 past COM_FRAME_TIME. */
static double sub_ms_fraction(void)
{
    uint64_t tsc, base;
    double ms, frac;
    uint32_t timescale = MEM32(DVAR_TIMESCALE);

    if (MEM8(SYS_TSC_NEED_BASE) || !MEM32(DVAR_FIXEDTIME) || MEM32(MEM32(DVAR_FIXEDTIME) + 0x20) ||
        !timescale || MEMF(timescale + 0x1C) != 1.0f)
        return 0.0;
    tsc = xbox_ReadTimeStampCounter();
    base = (uint64_t)MEM32(SYS_TSC_BASE) | ((uint64_t)MEM32(SYS_TSC_BASE + 4) << 32);
    ms = (double)(int64_t)(tsc - base) * (double)MEMF(SYS_MS_PER_TICK);
    frac = ms - (double)(int32_t)MEM32(COM_FRAME_TIME);
    return frac < 0.0 ? 0.0 : frac > 1.0 ? 1.0 : frac;
}

/* ---- M2: Com_ModifyMsec (0x002937A0), ecx = the frame's msec, returns it in eax ---- */

static double fe_clock_total;           /* the front end's clock as a double */
static int fe_clock_started;
static uint32_t recorded_frame = 0xFFFFFFFFu;  /* the Com_Frame whose FRAME_SECONDS the server step overwrote */
static float recorded_seconds;
/* [waw-decomp/bro1] 2026-12-01 jitter F1: the frame's own time sample, exact (Com_Frame takes com_frameTime from
 * Com_EventLoop's last Sys_Milliseconds, gen/recomp_0049.c:34845-34860, then calls Com_ModifyMsec), and its part of
 * a millisecond (-1: not this frame's, e.g. a later call rolled over to the next millisecond) */
static double frame_sample_ms, frame_sample_frac = -1.0;
static double frame_step_ms;            /* the time the game steps this frame, exact (BRO_JITTER_LOG) */

double bro_server_step_frame_sample_ms(void)
{
    return frame_sample_ms;
}

double bro_server_step_frame_step_ms(void)
{
    return frame_step_ms;
}

/* The part of a millisecond the game's clock dropped from this frame's time: its own sample when known, else the old
 * read (sub_ms_fraction: the clock when SV_RunGameFrame runs). 0 under a fixed time or a time scale, as there. */
static double sample_fraction(void)
{
    const uint32_t timescale = MEM32(DVAR_TIMESCALE);

    if (MEM8(SYS_TSC_NEED_BASE) || !MEM32(DVAR_FIXEDTIME) || MEM32(MEM32(DVAR_FIXEDTIME) + 0x20) ||
        !timescale || MEMF(timescale + 0x1C) != 1.0f)
        return 0.0;
    return frame_sample_frac >= 0.0 ? frame_sample_frac : sub_ms_fraction();
}

void bro_modify_msec(void)
{
    int32_t msec = (int32_t)g_ecx;
    const uint32_t fixed = MEM32(MEM32(DVAR_FIXEDTIME) + 0x20);
    const float timescale = MEMF(MEM32(DVAR_TIMESCALE) + 0x1C);

    {   /* [waw-decomp/bro1] 2026-12-01 jitter F1: the frame's sample, kept by Sys_Milliseconds (bro_chop_wrappers.c) */
        const double exact = bro_sys_milliseconds_exact();
        const double whole = (double)(int32_t)MEM32(COM_FRAME_TIME);

        static double last_sample;
        const uint32_t scale = MEM32(DVAR_TIMESCALE);
        const int in_play = MEM32(LEVEL_TIME) != 0 && !fixed && scale && MEMF(scale + 0x1C) == 1.0f &&
                            !MEM32(MEM32(DVAR_PAUSED) + 0x20);
        double plan;

        frame_sample_ms = exact;
        frame_sample_frac = exact >= whole && exact - whole < 1.0 ? exact - whole : -1.0;
        /* [waw-decomp/bro1] 2026-12-01 smooth pacing (ngl_frame_clock.c): the game steps by the planned show times
         * instead, and the frame's time is its plan (so the drawn time, jitter F1, is the time it is shown at) */
        if (ngl_frame_clock_smooth_step(exact, in_play, &msec, &plan)) {
            frame_sample_ms = plan;
            frame_sample_frac = plan - floor(plan);
        }
        frame_step_ms = last_sample > 0.0 ? frame_sample_ms - last_sample : 0.0;
        last_sample = frame_sample_ms;
    }

    /* the front end's clock: last frame's step in double; then the float clock is that total again */
    if (!fe_clock_started) {
        fe_clock_total = MEMF(FE_CLOCK);
        fe_clock_started = 1;
    } else {
        const float seconds = recorded_frame == MEM32(FRAME_COUNT) ? recorded_seconds : MEMF(FRAME_SECONDS);

        fe_clock_total += (double)lrintf(seconds * 1000.0f) / 1000.0;   /* Com_Frame is its only writer */
    }
    MEMF(FE_CLOCK) = (float)fe_clock_total;

    /* Com_ModifyMsec as the game has it */
    if (fixed) {
        msec = (int32_t)fixed;
    } else if (timescale != 0.0f) {
        msec = (int32_t)((float)msec * timescale);
    }
    if (msec < 1 && timescale != 0.0f)
        msec = 1;
    if (msec > 100)
        msec = 100;
    if (MEM32(MEM32(DVAR_PAUSED) + 0x20))
        msec = 0;
    g_eax = (uint32_t)msec;
    g_esp += 4;
}

/* ---- G1b: the script threads once a step ---- */

void sub_0030B9E0_lifted(void);         /* the game's own Scr_RunThreads (the recompiler's name for it) */

static int scripts_pending;
static float scripts_seconds;
static uint32_t scripts_vm;             /* esi at Com_Frame's call: the script VM (0x008DD1D8) */

/* [acct2-bro] 2026-11-28 bro1128 S1: the script threads always run at one guest stack depth.
 * Scr_ResumeThread (0x002FE100) puts a waiting thread's saved stack back 8 KB below its own frame (local_2014 -
 * size) and jumps into it, and that stack holds absolute addresses into itself (the frames' saved ebp, pointers to
 * locals such as the output string Scr_WaitTillOutputStr_ORAN 0x004B14F0 assigns after its wait). So a thread may
 * only be resumed at the depth it waited at: the game calls Scr_RunThreads from Com_Frame alone (0x002A70C0), at
 * one depth. Here it ran from two: a step (bro_sv_run_game_frame, inside SV_Frame) and, when no step took the
 * frame's scripts (SV_Frame 0x002F4400 skipped SV_RunGameFrame: cl_paused set in that frame, CheckReloadStatus),
 * Com_Frame's own call, higher on the stack. A thread that waited at one and was woken at the other ran with esp
 * in the new copy of its stack and ebp in the old one, which the next thread's stack overwrote. So the call is made
 * at one fixed esp, SCRIPTS_GAP below the first call's: below both callers' frames, which stay untouched (the gap
 * between is left unused). BRO_SCRIPTS_ONE_DEPTH=0: as before (the A/B test); bro_script_threads.c counts the
 * threads that resume at another stack base than they waited at. */
#define SCRIPTS_GAP             0x4000u     /* below the first call's esp; the guest stack is 1-8 MB */
static uint32_t scripts_esp;            /* the one esp Scr_RunThreads is called at (0: not yet) */
static int one_depth = -1;

/* Scr_RunThreads with its register argument (esi, the VM Com_Frame hands it) and the caller's registers kept: inside
 * SV_Frame esi is the frame's msec, which SV_Frame stores after SV_RunGameFrame returns. */
static void run_scripts(float seconds, int from_step)
{
    const uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi, caller_esp = g_esp;
    static uint32_t last_esp[2];
    uint32_t bits;

    if (!scripts_vm)
        return;
    if (one_depth < 0) {
        one_depth = env_int("BRO_SCRIPTS_ONE_DEPTH", 1) != 0;
        fprintf(stderr, "[server] the script threads run at %s (BRO_SCRIPTS_ONE_DEPTH=%d)\n",
                one_depth ? "one guest stack depth" : "their caller's depth, as before", one_depth);
    }
    if (caller_esp != last_esp[from_step]) {    /* each caller's depth when it changes: a few times a level */
        static int shown;
        if (shown++ < 12)
            fprintf(stderr, "[server] the script threads' call from %s is at guest esp 0x%08X\n",
                    from_step ? "a step" : "Com_Frame", caller_esp);
        last_esp[from_step] = caller_esp;
    }
    if (one_depth) {
        if (!scripts_esp)
            scripts_esp = (caller_esp - SCRIPTS_GAP) & ~0xFu;
        if (caller_esp >= scripts_esp + 0x100u) {
            g_esp = scripts_esp;
        } else {
            static int reported;
            if (!reported++)
                fprintf(stderr, "[server] a script call at guest esp 0x%08X, under the scripts' 0x%08X: run where "
                        "it is\n", caller_esp, scripts_esp);
        }
    }
    g_esi = scripts_vm;
    memcpy(&bits, &seconds, sizeof bits);
    g_esp -= 4u;
    MEM32(g_esp) = bits;
    g_esp -= 4u;
    MEM32(g_esp) = 0x0030B9E0u;         /* a return address; only the callee's ret reads it */
    sub_0030B9E0_lifted();
    g_esp = caller_esp;                 /* [acct2-bro] 2026-11-28 S1: was += 4 (the argument); the same in place */
    g_ebx = saved_ebx;
    g_esi = saved_esi;
    g_edi = saved_edi;
}

/* Scr_RunThreads (0x0030B9E0), stdcall (ret 4), one float: the frame's seconds (0: the scripts don't run). */
void bro_scr_run_threads(void)
{
    const float seconds = MEMF(g_esp + 4);

    read_settings();
    scripts_vm = g_esi;
    if (scripts_pending) {              /* no step took the last one (SV_Frame didn't run): run it now */
        static unsigned long late;      /* [acct2-bro] 2026-11-28 S1: how often this path runs */

        scripts_pending = 0;
        if (++late <= 8 || late % 100 == 0)
            fprintf(stderr, "[server] scripts no step took, run from Com_Frame (#%lu, frame %u)\n", late,
                    MEM32(FRAME_COUNT));
        run_scripts(scripts_seconds, 0);
    }
#if defined(BRO_MP)
    /* [bro1-native1] 2026-12-15 multiplayer's server keeps its own frames (SV_Frame), so no step takes the scripts */
    if (0) {
#else
    if (server_hz && seconds != 0.0f && env_int("BRO_SERVER_SCRIPTS", 1)) {
#endif
        scripts_pending = 1;            /* bro_sv_run_game_frame runs it once a step */
        scripts_seconds = seconds;
    } else {
        run_scripts(seconds, 0);
    }
    /* [bro1-native1] 2026-12-15 was += 4: the game's own ends "ret 4" (the argument too; both programs), so Com_Frame
     * popped its saved edi, esi and ebx one word off and handed its caller wrong ones */
    g_esp += 8u;
}

/* ---- G1: the steps ---- */

struct kept {
    uint32_t entity, sequence;
    float prev_origin[3], prev_angles[3];   /* before the last step */
    float cur_origin[3], cur_angles[3];     /* after it */
    int have_prev, have_cur, applied;
    float drawn_origin[3], drawn_angles[3];
    /* [waw-decomp/bro1] 2026-12-01 (S2) eFlags after the last step, and whether its teleport bit toggled in it */
    uint32_t eflags;
    int have_eflags, teleported;
    /* [waw-decomp/bro1] 2026-12-07 B4 (BRO_TREAD_LERP): a vehicle's tread scroll (+0xA0, an int the renderer reads as
     * u x 1000; Vehicle_UpdateTreadScroll 0x00253ED0 adds to it each step) before and after the step, and as drawn */
    int32_t tread_prev, tread_cur, tread_drawn;
    int tread_have_prev, tread_have_cur, tread_applied;
};
static struct kept kept[ENT_TABLE_SIZE];
static int any_applied;

/* (1) The skeletons too (BRO_SERVER_SMOOTH_BONES, on with BRO_SERVER_SMOOTH): an animated model's bones are one
 * buffer, its skeleton (DObj +0x20, made by DObj_CreateSkeleton 0x00240C00: a 0x30-byte head, then 64 bytes a bone,
 * DObj +0x2F bones), written by the game update (DObj_UpdateSkeletons 0x002DF880, in G_RunFrame) and only read by the
 * drawing. So above the update rate a soldier's limbs moved in 60 Hz steps while his place was drawn between updates.
 * Here each bone's 16 floats are drawn between the last two updates by the same alpha, as the places are, and put back
 * after the frame is drawn. (Call of Duty 3 draws the last update's pose; this goes one step further.) A straight mix
 * of two bone matrices 1/60 s apart turns them by at most a few degrees, so they stay as good as rigid.
 * [waw-decomp/bro1] 2026-12-01 (S1) Not so: an animation started without a blend, a death, a script angle or a turn on
 * the spot turns a bone by tens of degrees in one update, and a mix of two rotations is not a rotation (a turn of D
 * drawn shrunk by sqrt(1 - 2a(1-a)(1 - cos D)): 29 % at 90 deg, a flat limb at 180). The bone's form, from the
 * generated code: 64 bytes, four rows of four floats (BoneMatrix_Load 0x0029C790 reads x, y, z of each row and never
 * the fourth); rows 0-2 the bone's axes (XModel_CalcSkeleton 0x0023DF00: the model's local 3x3 times the parent's),
 * row 3 its place; in the model's space, not the world's (G_DObjGetWorldBoneMatrix 0x002D6800 multiplies by the
 * entity's axis at +0x160). So blend_bone draws each bone as a rigid motion: the axes' lengths (a scale, 1 for the
 * game's bones) lerped, the rotation as a unit quaternion slerped by the shortest arc, the place lerped. */
#define SKELETON              0x20u       /* DObj: the skeleton */
#define SKELETON_BONES        0x2Fu       /* DObj: a byte, how many bones */
#define SKELETON_HEAD         0x30u
#define BONE_FLOATS           16u
struct bones {
    uint32_t entity, sequence, skeleton, count, capacity;  /* count: floats */
    float *prev, *cur, *drawn;
    int have_prev, have_cur, applied;
    uint32_t drawn_serial;  /* [waw-decomp/bro1] 2026-11-30 the draw pass it was last drawn between updates in */
    int moved;              /* [waw-decomp/bro1] 2026-12-07 the skeleton changed in the last update */
};
static struct bones bones[ENT_TABLE_SIZE];
static unsigned long bones_drawn;
static uint32_t draw_serial;            /* [waw-decomp/bro1] 2026-11-30 one a draw pass (apply_one's) */

static uint32_t skeleton_of(uint32_t entity, uint32_t *count)
{
    const uint32_t dobj = MEM32(entity + 0x22Cu);
    uint32_t skeleton;

    *count = 0;
    if (!dobj || !(skeleton = MEM32(dobj + SKELETON)))
        return 0;
    *count = MEM8(dobj + SKELETON_BONES) * BONE_FLOATS;
    return *count ? skeleton : 0;
}

static void keep_bones(uint32_t index, uint32_t entity, uint32_t sequence, int before)
{
    struct bones *b = &bones[index];
    uint32_t count, skeleton = smooth_bones ? skeleton_of(entity, &count) : 0;
    float *to;

    if (!skeleton) {
        b->have_prev = b->have_cur = 0;
        b->moved = 0;               /* [waw-decomp/bro1] 2026-12-07 */
        return;
    }
    if (b->entity != entity || b->sequence != sequence || b->skeleton != skeleton || b->count != count) {
        b->entity = entity;
        b->sequence = sequence;
        b->skeleton = skeleton;
        /* count only once all three buffers hold it: it was set before the [waw-decomp/bro1] 2026-12-07
         * reallocs, so one that failed left count above the buffers' size and [waw-decomp/bro1] 2026-12-07
         * the next update (count unchanged, so no realloc) copied past them. [waw-decomp/bro1] 2026-12-07
         * 0 until then, so the next update tries again. */                          /* [waw-decomp/bro1] 2026-12-07 */
        b->count = 0;                                                                /* [waw-decomp/bro1] 2026-12-07 */
        b->have_prev = b->have_cur = b->applied = 0;
        b->moved = 0;               /* [waw-decomp/bro1] 2026-12-07 */
        if (count > b->capacity) {
            float *p = realloc(b->prev, count * sizeof *p), *c = realloc(b->cur, count * sizeof *c),
                  *d = realloc(b->drawn, count * sizeof *d);

            if (p) b->prev = p;
            if (c) b->cur = c;
            if (d) b->drawn = d;
            if (!p || !c || !d) {                                                    /* [waw-decomp/bro1] 2026-12-07 */
                static int told;                                                     /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
                if (!told++)                                                         /* [waw-decomp/bro1] 2026-12-07 */
                    fprintf(stderr, "[server] no memory for a skeleton's %u floats; " /* [waw-decomp/bro1] 2026-12-07 */
                            "drawn unsmoothed\n", count);                            /* [waw-decomp/bro1] 2026-12-07 */
                return;
            }                                                                        /* [waw-decomp/bro1] 2026-12-07 */
            b->capacity = count;
        }
        b->count = count;                                                            /* [waw-decomp/bro1] 2026-12-07 */
        if (!before)
            return;                 /* nothing from before this update: drawn as it is */
    }
    to = before ? b->prev : b->cur;
    memcpy(to, (const void *)XBOX_PTR(skeleton + SKELETON_HEAD), count * sizeof *to);
    if (before) {
        b->have_prev = 1;
        b->have_cur = 0;
        b->moved = 0;       /* [waw-decomp/bro1] 2026-12-07 */
    } else {
        b->have_cur = 1;
        b->moved = b->have_prev && memcmp(b->prev, b->cur, count * sizeof *to) != 0;  /* [waw-decomp/bro1] 2026-12-07 */
    }
}

/* [waw-decomp/bro1] 2026-12-01 (S1) A bone's rotation (rows 0-2 made unit) to a unit quaternion and back. One
 * convention both ways; slerp commutes with the conjugate, so whether the rows are read as rows or columns does not
 * change the drawn turn. */
static void axes_to_quat(const float m[9], float q[4])
{
    const float trace = m[0] + m[4] + m[8];
    float s;

    if (trace > 0.0f) {
        s = sqrtf(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * s;
        q[0] = (m[7] - m[5]) / s;
        q[1] = (m[2] - m[6]) / s;
        q[2] = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        s = sqrtf(1.0f + m[0] - m[4] - m[8]) * 2.0f;
        q[3] = (m[7] - m[5]) / s;
        q[0] = 0.25f * s;
        q[1] = (m[1] + m[3]) / s;
        q[2] = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        s = sqrtf(1.0f + m[4] - m[0] - m[8]) * 2.0f;
        q[3] = (m[2] - m[6]) / s;
        q[0] = (m[1] + m[3]) / s;
        q[1] = 0.25f * s;
        q[2] = (m[5] + m[7]) / s;
    } else {
        s = sqrtf(1.0f + m[8] - m[0] - m[4]) * 2.0f;
        q[3] = (m[3] - m[1]) / s;
        q[0] = (m[2] + m[6]) / s;
        q[1] = (m[5] + m[7]) / s;
        q[2] = 0.25f * s;
    }
}

static void quat_to_axes(const float q[4], float m[9])
{
    const float x = q[0], y = q[1], z = q[2], w = q[3];

    m[0] = 1.0f - 2.0f * (y * y + z * z);
    m[1] = 2.0f * (x * y - z * w);
    m[2] = 2.0f * (x * z + y * w);
    m[3] = 2.0f * (x * y + z * w);
    m[4] = 1.0f - 2.0f * (x * x + z * z);
    m[5] = 2.0f * (y * z - x * w);
    m[6] = 2.0f * (x * z - y * w);
    m[7] = 2.0f * (y * z + x * w);
    m[8] = 1.0f - 2.0f * (x * x + y * y);
}

/* A bone's rows 0-2 as unit axes and their lengths, with a mirror (a negative determinant) carried by row 2's length.
 * 0 when an axis has no length (no rotation to take). */
static int bone_axes(const float *bone, float axes[9], float scale[3])
{
    float det;

    for (int r = 0; r < 3; r++) {
        const float *row = bone + 4 * r;
        const float len = sqrtf(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);

        if (!(len > 1e-6f))
            return 0;
        scale[r] = len;
        for (int c = 0; c < 3; c++)
            axes[3 * r + c] = row[c] / len;
    }
    det = axes[0] * (axes[4] * axes[8] - axes[5] * axes[7]) - axes[1] * (axes[3] * axes[8] - axes[5] * axes[6]) +
          axes[2] * (axes[3] * axes[7] - axes[4] * axes[6]);
    if (det < 0.0f) {
        scale[2] = -scale[2];
        for (int c = 0; c < 3; c++)
            axes[6 + c] = -axes[6 + c];
    }
    return 1;
}

static unsigned long bones_slerped, bones_mixed;

/* One bone drawn a of the way from prev to cur (16 floats each) as a rigid motion. A bone whose rotation can't be
 * taken (an axis of no length, a mirror on one side only) is mixed per float as before and counted. */
static void blend_bone(const float *prev, const float *cur, float alpha, float *out)
{
    float pa[9], ca[9], ps[3], cs[3], pq[4], cq[4], q[4], axes[9], dot = 0.0f, len = 0.0f;

    if (!bone_axes(prev, pa, ps) || !bone_axes(cur, ca, cs) || (ps[2] < 0.0f) != (cs[2] < 0.0f)) {
        for (int i = 0; i < 16; i++)
            out[i] = prev[i] + (cur[i] - prev[i]) * alpha;
        bones_mixed++;
        return;
    }
    axes_to_quat(pa, pq);
    axes_to_quat(ca, cq);
    for (int i = 0; i < 4; i++)
        dot += pq[i] * cq[i];
    if (dot < 0.0f) {               /* the shortest arc: q and -q are one rotation */
        dot = -dot;
        for (int i = 0; i < 4; i++)
            cq[i] = -cq[i];
    }
    if (dot > 0.9995f) {            /* nearly one rotation: the straight mix, made unit below */
        for (int i = 0; i < 4; i++)
            q[i] = pq[i] + (cq[i] - pq[i]) * alpha;
    } else {
        const float theta = acosf(dot > 1.0f ? 1.0f : dot), sin_theta = sinf(theta);
        const float wp = sinf((1.0f - alpha) * theta) / sin_theta, wc = sinf(alpha * theta) / sin_theta;

        for (int i = 0; i < 4; i++)
            q[i] = pq[i] * wp + cq[i] * wc;
    }
    for (int i = 0; i < 4; i++)
        len += q[i] * q[i];
    len = sqrtf(len);
    for (int i = 0; i < 4; i++)
        q[i] /= len;
    quat_to_axes(q, axes);
    for (int r = 0; r < 3; r++) {
        const float s = ps[r] + (cs[r] - ps[r]) * alpha;

        for (int c = 0; c < 3; c++)
            out[4 * r + c] = axes[3 * r + c] * s;
    }
    for (int c = 0; c < 3; c++)     /* the place */
        out[12 + c] = prev[12 + c] + (cur[12 + c] - prev[12 + c]) * alpha;
    for (int r = 0; r < 4; r++)     /* the fourth float of each row: the game never reads it; mixed as before */
        out[4 * r + 3] = prev[4 * r + 3] + (cur[4 * r + 3] - prev[4 * r + 3]) * alpha;
    bones_slerped++;
}

static void apply_bones(uint32_t index, uint32_t entity, float alpha)
{
    struct bones *b = &bones[index];
    uint32_t count, skeleton = skeleton_of(entity, &count);
    float *live;

    if (!smooth_bones || !b->have_prev || !b->have_cur || b->entity != entity || skeleton != b->skeleton ||
        count != b->count)
        return;
    live = (float *)XBOX_PTR(skeleton + SKELETON_HEAD);
    if (memcmp(live, b->cur, count * sizeof *live))
        return;                     /* changed since the update: drawn as it is */
    if (bone_slerp) {               /* [waw-decomp/bro1] 2026-12-01 (S1) each bone a rigid motion */
        for (uint32_t i = 0; i + BONE_FLOATS <= count; i += BONE_FLOATS)
            blend_bone(b->prev + i, b->cur + i, alpha, b->drawn + i);
        for (uint32_t i = 0; i < count; i++)
            if (!(b->drawn[i] == b->drawn[i]) || isinf(b->drawn[i]))
                b->drawn[i] = b->cur[i];
    } else {
        for (uint32_t i = 0; i < count; i++) {
            const float d = b->prev[i] + (b->cur[i] - b->prev[i]) * alpha;

            b->drawn[i] = d == d ? d : b->cur[i];
        }
    }
    memcpy(live, b->drawn, count * sizeof *live);
    b->applied = 1;
    b->drawn_serial = draw_serial;
    bones_drawn++;
}

static void restore_bones(uint32_t index)
{
    struct bones *b = &bones[index];
    float *live;

    if (!b->applied)
        return;
    b->applied = 0;
    if (MEM32(ENT_TABLE + index * 8u) != b->entity || MEM32(ENT_TABLE + 4u + index * 8u) != b->sequence)
        return;
    live = (float *)XBOX_PTR(b->skeleton + SKELETON_HEAD);
    if (!memcmp(live, b->drawn, b->count * sizeof *live))
        memcpy(live, b->cur, b->count * sizeof *live);
}

static void read3(uint32_t address, float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = MEMF(address + 4u * (uint32_t)i);
}

static void write3(uint32_t address, const float in[3])
{
    for (int i = 0; i < 3; i++)
        MEMF(address + 4u * (uint32_t)i) = in[i];
}

static int same3(uint32_t address, const float in[3])
{
    for (int i = 0; i < 3; i++)
        if (MEMF(address + 4u * (uint32_t)i) != in[i])
            return 0;
    return 1;
}

/* Calls fn for each live entity G_RunFrame walks: its table index and pointer. */
static void each_entity(void (*fn)(uint32_t index, uint32_t entity, uint32_t sequence))
{
    const uint32_t list = MEM32(ENT_LIST);
    int32_t count = (int32_t)MEM32(ENT_LIST_COUNT);

    if (!list || count <= 0)
        return;
    for (int32_t i = 0; i < count; i++) {
        const uint32_t handle = MEM32(list + 4u * (uint32_t)i), index = handle & 0xFFFu;
        uint32_t entity;

        if (index >= ENT_TABLE_SIZE || (handle >> 12) != MEM32(ENT_TABLE + 4u + index * 8u))
            continue;
        entity = MEM32(ENT_TABLE + index * 8u);
        if (entity)
            fn(index, entity, handle >> 12);
    }
}

/* The server's values back where drawing between steps changed them (only those still as it left them). */
static void restore_index(uint32_t index)
{
    struct kept *k = &kept[index];

    if (!k->applied)
        return;
    k->applied = 0;
    if (MEM32(ENT_TABLE + index * 8u) != k->entity || MEM32(ENT_TABLE + 4u + index * 8u) != k->sequence)
        return;
    if (same3(k->entity + ENT_ORIGIN, k->drawn_origin)) {
        write3(k->entity + ENT_ORIGIN, k->cur_origin);
        if (same3(k->entity + ENT_POS_BASE, k->drawn_origin))
            write3(k->entity + ENT_POS_BASE, k->cur_origin);
    }
    if (same3(k->entity + ENT_ANGLES, k->drawn_angles)) {
        write3(k->entity + ENT_ANGLES, k->cur_angles);
        if (same3(k->entity + ENT_APOS_BASE, k->drawn_angles))
            write3(k->entity + ENT_APOS_BASE, k->cur_angles);
    }
}

static int trace_after_draw;             /* frames left to log every modelled entity after it is drawn */
static int trace_steps_drawn;

static void log_model(uint32_t index, uint32_t entity, uint32_t sequence)
{
    (void)sequence;
    if (!MEM32(entity + 0x22Cu))
        return;
    fprintf(stderr, "[server] trace   #%u type %u flags %08X pos %u: origin (%.1f %.1f %.1f) drawn (%.1f %.1f %.1f)\n",
            index, MEM8(entity + 4u), MEM32(entity + 0x10u), MEM32(entity + ENT_POS_TYPE), MEMF(entity + ENT_ORIGIN),
            MEMF(entity + ENT_ORIGIN + 4u), MEMF(entity + ENT_ORIGIN + 8u), MEMF(entity + 0x60u),
            MEMF(entity + 0x64u), MEMF(entity + 0x68u));
}

/* [waw-decomp/bro1] 2026-11-30 For ngl_mesh.c's skinned draws: 1 when bones (a skinned draw's bone pointer, the
 * param block's +8) lie in a skeleton drawn between updates in this draw pass, 2 when that skeleton is already back
 * at its update (restored before the picture read it), 0 otherwise. */
int bro_server_step_skeleton_state(uint32_t bone_ptr)
{
    for (uint32_t i = 0; i < ENT_TABLE_SIZE; i++) {
        const struct bones *b = &bones[i];

        if (b->drawn_serial == draw_serial && draw_serial && bone_ptr >= b->skeleton + SKELETON_HEAD &&
            bone_ptr < b->skeleton + SKELETON_HEAD + b->count * 4u)
            return b->applied ? 1 : 2;
    }
    return 0;
}

/* ---- BRO_VEHICLE_VIEW (proof/VEHICLE-STEP.md P1, P2; 1 default, 0 as before) ---- [waw-decomp/bro1] 2026-12-07
 * Kept around each update (run_update): the player's origin (+0x140, set by G_ClientUpdateLinkTo 0x002E38A0 in a seat
 * or on a ride), his link angles (ps +0x46C, the same function) and, on a mounted gun (ps pm_flags & 0x6000), the
 * gun's gunAngles (+0x90/+0x94, Turret_ClampPlayerViewAngles 0x0026CE50). Drawn with the world's draw_alpha (R):
 * P2: the gun's gunAngles lerped in the draw stage (CG_CalcLinkedViewOrigin 0x00286340 reads them from the server's
 * entity for the camera) and put back with the entities.
 * vehview2 (owner rule, no band-aid): P1 is no correction of the view. In the draw stage, after the parent is drawn,
 * the linked player's ps.origin (gclient +0) is placed by his link on the DRAWN parent: eye = O_d + R_d R_n^T
 * (eye_n - O_n) (the same rigid link G_ClientUpdateLinkTo 0x002E38A0 made at the update, on the parent's drawn
 * place and axes), and a ride's link angles (ps +0x46C) take the drawn parent's turn since the update times the
 * link's factors (gclient +0x614). The snapshot, CG_PredictPlayerState, the refdef, the arms and the listener then all
 * read the drawn eye as the game made it. Riders of the vehicle the player drives (placed in G_RunFrame from its pose
 * one update older, because it moves in ClientEndFrame: VEHICLE-STEP finding 6) are drawn by their link on the drawn
 * parent the same way: child = O_d + R_d R_prev^T (child_n - O_prev). All put back with the entities. */
static int veh_view = -1, veh_log;
struct veh_pair { uint32_t entity, pending, serial; float before[3], prev[3], cur[3]; };
static struct veh_pair veh_gun;
static uint32_t veh_gun_written_entity;
static float veh_gun_server[2], veh_gun_written[2];
static int veh_gun_applied;
static unsigned long veh_eye_count, veh_turn_count, veh_gun_count, veh_rider_count;
static uint32_t veh_eye_gclient;        /* the gclient whose ps origin / link angles were written (0: none) */
static float veh_eye_server[6], veh_eye_written[6];
static int veh_eye_applied, veh_link_applied;

static void veh_gun_restore(void)       /* the gun's own step values back (with the entities) */
{
    if (!veh_gun_applied)
        return;
    veh_gun_applied = 0;
    for (uint32_t i = 0; i < 2u; i++)
        if (MEMF(veh_gun_written_entity + 0x90u + 4u * i) == veh_gun_written[i])
            MEMF(veh_gun_written_entity + 0x90u + 4u * i) = veh_gun_server[i];
}

static void tread_restore(void);        /* [waw-decomp/bro1] 2026-12-07 B4 */
static void veh_eye_restore(void)       /* the player's own step values back (with the entities) */
{
    for (uint32_t i = 0; i < 6u; i++) {
        const uint32_t at = veh_eye_gclient + (i < 3u ? 4u * i : 0x46Cu + 4u * (i - 3u));

        if ((i < 3u ? veh_eye_applied : veh_link_applied) && MEMF(at) == veh_eye_written[i])
            MEMF(at) = veh_eye_server[i];
    }
    veh_eye_applied = veh_link_applied = 0;
}

void bro_server_step_restore(void)
{
    if (trace_after_draw > 0) {
        fprintf(stderr, "[server] trace after a frame of %d step(s):\n", trace_steps_drawn);
        each_entity(log_model);
        trace_after_draw--;
    }
    veh_gun_restore();              /* [waw-decomp/bro1] 2026-12-07 BRO_VEHICLE_VIEW P2 */
    veh_eye_restore();              /* [waw-decomp/bro1] 2026-12-08 BRO_VEHICLE_VIEW P1 (vehview2) */
    tread_restore();                /* [waw-decomp/bro1] 2026-12-07 B4 */
    if (!any_applied)
        return;
    any_applied = 0;
    for (uint32_t i = 0; i < ENT_TABLE_SIZE; i++) {
        restore_index(i);
        restore_bones(i);
    }
}

static int interpolated(uint32_t entity)
{
    const uint32_t cg_player = MEM32(CG_PLAYER);

    return MEM32(entity + ENT_POS_TYPE) == 1u && !(cg_player && entity == MEM32(cg_player + 4u));
}
/* [waw-decomp/bro1] 2026-12-07 BRO_ONE_RENDER_TIME: the player's own entity (never drawn between updates) */
static int is_player(uint32_t entity)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    const uint32_t cg_player = MEM32(CG_PLAYER);  /* [waw-decomp/bro1] 2026-12-07 */
    return cg_player && entity == MEM32(cg_player + 4u);  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
/* whose skeleton is kept around each update: the interpolated ones as before; with [waw-decomp/bro1] 2026-12-07
 * BRO_ONE_RENDER_TIME every other modelled entity but the player too (tree bursts and [waw-decomp/bro1] 2026-12-07
 * falls, script models), and with BRO_TIME_GAP_LOG (only read then: apply_one draws [waw-decomp/bro1] 2026-12-07
 * them only with BRO_ONE_RENDER_TIME). Kept buffers grow when an entity's slot or [waw-decomp/bro1] 2026-12-07
 * skeleton changes (keep_bones), never a frame. [waw-decomp/bro1] 2026-12-07 */
static int keeps_bones(uint32_t entity)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    if (interpolated(entity))  /* [waw-decomp/bro1] 2026-12-07 */
        return 1;  /* [waw-decomp/bro1] 2026-12-07 */
    return (update_snapshot || gap_log) && MEM32(entity + 0x22Cu) &&  /* [waw-decomp/bro1] 2026-12-07 */
           !is_player(entity);  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */

static void keep_before_step(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index];

    if (k->entity != entity || k->sequence != sequence) {
        memset(k, 0, sizeof *k);
        k->entity = entity;
        k->sequence = sequence;
    }
    read3(entity + ENT_ORIGIN, k->prev_origin);
    read3(entity + ENT_ANGLES, k->prev_angles);
    k->have_prev = 1;
    k->tread_have_prev = MEM32(entity + ENT_VEHICLE) != 0;     /* [waw-decomp/bro1] 2026-12-07 B4 */
    k->tread_prev = (int32_t)MEM32(entity + ENT_TREAD);         /* [waw-decomp/bro1] 2026-12-07 B4 */
    k->tread_have_cur = 0;                                      /* [waw-decomp/bro1] 2026-12-07 B4 */
    k->have_cur = 0;
    if ((update_snapshot || gap_log) ? keeps_bones(entity) : interpolated(entity))   /* [waw-decomp/bro1] 2026-12-07 */
        keep_bones(index, entity, sequence, 1);
}

static void keep_after_step(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index];

    if (k->entity != entity || k->sequence != sequence) {   /* spawned in this step: nothing to draw from */
        memset(k, 0, sizeof *k);
        k->entity = entity;
        k->sequence = sequence;
    }
    read3(entity + ENT_ORIGIN, k->cur_origin);
    read3(entity + ENT_ANGLES, k->cur_angles);
    k->have_cur = 1;
    k->tread_have_cur = MEM32(entity + ENT_VEHICLE) != 0;      /* [waw-decomp/bro1] 2026-12-07 B4 */
    k->tread_cur = (int32_t)MEM32(entity + ENT_TREAD);          /* [waw-decomp/bro1] 2026-12-07 B4 */
    {
        /* [waw-decomp/bro1] 2026-12-01 (S2) the teleport bit against the last step's (a script that ran outside a
         * step, between two, is caught too); an entity new in this step has nothing to draw from anyway */
        const uint32_t eflags = MEM32(entity + ENT_EFLAGS);

        k->teleported = k->have_eflags && ((eflags ^ k->eflags) & EF_TELEPORT_BIT);
        k->eflags = eflags;
        k->have_eflags = 1;
    }
    if ((update_snapshot || gap_log) ? keeps_bones(entity) : interpolated(entity))   /* [waw-decomp/bro1] 2026-12-07 */
        keep_bones(index, entity, sequence, 0);
}

static float lerp_angle(float a, float b, float t)
{
    float d = fmodf(b - a, 360.0f);

    if (d > 180.0f)
        d -= 360.0f;
    else if (d < -180.0f)
        d += 360.0f;
    return a + d * t;
}

static float draw_alpha;
static unsigned long drawn_count;

/* ---- [waw-decomp/bro1] 2026-12-01 jitter F3 (audit F): the physics objects drawn between updates ----
 * PhysObj_UpdateAll (0x00230930) puts each object where its body is through G_SetPoseFromPhysics (0x002DDF80,
 * gen/recomp_0054.c:42088-42230): r.currentOrigin/Angles, pos/apos.trBase and pos/apos.trType = 0 (TR_STATIONARY),
 * so interpolated() never took them: boxes, debris and doors moved at the update rate at any frame rate. Here an
 * entity whose origin or angles PhysObj_UpdateAll changed (compared across the call, bro_physics_step.c) in the last
 * update is drawn between updates as an actor is (origin, angles and both trBases; restored after the picture). An
 * object at rest isn't changed by the call, so it isn't touched. */
static uint32_t update_serial;          /* +1 an update (run_update) */
static uint32_t phys_moved[ENT_TABLE_SIZE], phys_sequence[ENT_TABLE_SIZE];   /* update moved in; sequence + 1 */
static float phys_pose[ENT_TABLE_SIZE][6];
static unsigned long phys_drawn, views_moved_on;

static void phys_before(uint32_t index, uint32_t entity, uint32_t sequence)
{
    if (MEM32(entity + ENT_POS_TYPE) == 1u)
        return;
    read3(entity + ENT_ORIGIN, phys_pose[index]);
    read3(entity + ENT_ANGLES, phys_pose[index] + 3);
    phys_sequence[index] = sequence + 1u;
}

static void phys_after(uint32_t index, uint32_t entity, uint32_t sequence)
{
    if (phys_sequence[index] != sequence + 1u || MEM32(entity + ENT_POS_TYPE) == 1u)
        return;
    if (!same3(entity + ENT_ORIGIN, phys_pose[index]) || !same3(entity + ENT_ANGLES, phys_pose[index] + 3))
        phys_moved[index] = update_serial;
}

void bro_server_step_physics_objects(int after)
{
    read_settings();
    if (phys_between && update_serial)
        each_entity(after ? phys_after : phys_before);
}

/* Drawn between updates: the game's TR_INTERPOLATE entities (actors, vehicles), and (F3) a physics object moved in
 * the last update; never the player. */
static int drawn_between(uint32_t index, uint32_t entity, uint32_t sequence, int *physics)
{
    const uint32_t cg_player = MEM32(CG_PLAYER);

    *physics = 0;
    if (interpolated(entity))
        return 1;
    if (!phys_between || phys_moved[index] != update_serial || phys_sequence[index] != sequence + 1u ||
        (cg_player && entity == MEM32(cg_player + 4u)))
        return 0;
    *physics = 1;
    return 1;
}
static unsigned long snapped_by_bit, snapped_by_distance;  /* [waw-decomp/bro1] 2026-12-01 (S2) */
/* ---- BRO_ONE_RENDER_TIME (2): every model that moved in the last update ---- [waw-decomp/bro1] 2026-12-07
 * interpolated() takes pos.trType 1 only (actors, vehicles) and F3 PhysObj_UpdateAll's [waw-decomp/bro1] 2026-12-07
 * objects; every other modelled entity was drawn at the last update (ALIGN-CLOCKS N): [waw-decomp/bro1] 2026-12-07
 * tree bursts (BroScr_TreeBurstSetup 0x0015D7B0, playBurst 0x0015DEF0), treefall [waw-decomp/bro1] 2026-12-07
 * (0x001288E0) and script models (BroScr_ReplaceWithScriptModel 0x00134100), whose [waw-decomp/bro1] 2026-12-07
 * bones G_RunFrame animates, and TR_STATIONARY props and floaters (G_FloatOnWater [waw-decomp/bro1] 2026-12-07
 * 0x0024E690 sets pos.trType 0). CG_CalcEntityLerpPositions (0x002821E0, [waw-decomp/bro1] 2026-12-07
 * gen/recomp_0046.c:25160) draws trType 1 at r.currentOrigin and every other type by [waw-decomp/bro1] 2026-12-07
 * its trajectory at cg.time (BG_EvaluateTrajectory 0x002D62C0): for trType 0 that is [waw-decomp/bro1] 2026-12-07
 * pos.trBase, so those get origin, angles and both trBases between updates (as F3); a [waw-decomp/bro1] 2026-12-07
 * trajectory mover (trType 2 and up) is already placed at the client's time (G3: floor [waw-decomp/bro1] 2026-12-07
 * of the render time), so only its bones are. ONE_POSE: trType 0 and its origin or [waw-decomp/bro1] 2026-12-07
 * angles changed in the last update; ONE_BONES: its skeleton changed in the last update [waw-decomp/bro1] 2026-12-07
 * (keep_bones). Never the player. [waw-decomp/bro1] 2026-12-07 */
#define ONE_POSE                1  /* [waw-decomp/bro1] 2026-12-07 */
#define ONE_BONES               2  /* [waw-decomp/bro1] 2026-12-07 */
static unsigned long one_drawn_poses, one_drawn_bones;  /* [waw-decomp/bro1] 2026-12-07 */
static int differ3(const float a[3], const float b[3])  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    return a[0] != b[0] || a[1] != b[1] || a[2] != b[2];  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
static int one_time_kind(uint32_t index, uint32_t entity, uint32_t sequence,  /* [waw-decomp/bro1] 2026-12-07 */
                         int read_only)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    const struct kept *k = &kept[index];  /* [waw-decomp/bro1] 2026-12-07 */
    const struct bones *b = &bones[index];  /* [waw-decomp/bro1] 2026-12-07 */
    int kind = 0;  /* [waw-decomp/bro1] 2026-12-07 */
    if ((!update_snapshot && !read_only) || !MEM32(entity + 0x22Cu) ||  /* [waw-decomp/bro1] 2026-12-07 */
        is_player(entity) || interpolated(entity))  /* [waw-decomp/bro1] 2026-12-07 */
        return 0;  /* [waw-decomp/bro1] 2026-12-07 */
    if (MEM32(entity + ENT_POS_TYPE) == 0u && k->have_prev && k->have_cur &&  /* [waw-decomp/bro1] 2026-12-07 */
        (differ3(k->prev_origin, k->cur_origin) ||  /* [waw-decomp/bro1] 2026-12-07 */
         differ3(k->prev_angles, k->cur_angles)))  /* [waw-decomp/bro1] 2026-12-07 */
        kind |= ONE_POSE;  /* [waw-decomp/bro1] 2026-12-07 */
    if (smooth_bones && b->entity == entity && b->sequence == sequence &&  /* [waw-decomp/bro1] 2026-12-07 */
        b->have_cur && b->moved)  /* [waw-decomp/bro1] 2026-12-07 */
        kind |= ONE_BONES;  /* [waw-decomp/bro1] 2026-12-07 */
    return kind;  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */

static void apply_one(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index];
    float dist = 0.0f;
    int physics;            /* [waw-decomp/bro1] 2026-12-01 jitter F3 */
    int kind = 0;           /* [waw-decomp/bro1] 2026-12-07 BRO_ONE_RENDER_TIME: ONE_POSE / ONE_BONES */

    if (k->entity != entity || k->sequence != sequence || !k->have_prev ||  /* [waw-decomp/bro1] 2026-12-07 */
        !k->have_cur)  /* [waw-decomp/bro1] 2026-12-07 */
        return;     /* [waw-decomp/bro1] 2026-12-07 */
    if (!drawn_between(index, entity, sequence, &physics) &&  /* [waw-decomp/bro1] 2026-12-07 */
        !(kind = one_time_kind(index, entity, sequence, 0)))  /* [waw-decomp/bro1] 2026-12-07 */
        return;             /* [waw-decomp/bro1] 2026-12-07 neither the old kinds nor a moved model */
    /* drawn only while the server's values are still what the last step left */
    if (!same3(entity + ENT_ORIGIN, k->cur_origin) || !same3(entity + ENT_ANGLES, k->cur_angles))
        return;
    /* [waw-decomp/bro1] 2026-12-01 (S2) a teleport by the game's own bit is drawn where it is, at any distance (before,
     * only a move over SNAP_DISTANCE was: a teleport of up to 256 units was slid across (1 - a) of it for a frame or
     * more above 60 fps, its bones blended across it too). The distance stays as the backstop for placements the
     * game doesn't flag (GScr_ActorTeleport 0x002F87F0, script origin writes, TryTeleport under 128 units). */
    if (snap_by_bit && k->teleported) {
        snapped_by_bit++;
        return;
    }
    for (int i = 0; i < 3; i++)
        dist += (k->cur_origin[i] - k->prev_origin[i]) * (k->cur_origin[i] - k->prev_origin[i]);
    if (dist > SNAP_DISTANCE * SNAP_DISTANCE) {
        snapped_by_distance++;
        return;
    }
    if (kind && !(kind & ONE_POSE)) {  /* [waw-decomp/bro1] 2026-12-07 */
        /* [waw-decomp/bro1] 2026-12-07 bones only (origin by its trajectory, or unmoved): restore is a no-op */
        memcpy(k->drawn_origin, k->cur_origin, sizeof k->drawn_origin);  /* [waw-decomp/bro1] 2026-12-07 */
        memcpy(k->drawn_angles, k->cur_angles, sizeof k->drawn_angles);  /* [waw-decomp/bro1] 2026-12-07 */
    } else {                /* [waw-decomp/bro1] 2026-12-07 the old kinds and ONE_POSE: as before */
    for (int i = 0; i < 3; i++) {
        k->drawn_origin[i] = k->prev_origin[i] + (k->cur_origin[i] - k->prev_origin[i]) * draw_alpha;
        k->drawn_angles[i] = lerp_angle(k->prev_angles[i], k->cur_angles[i], draw_alpha);
    }
    write3(entity + ENT_ORIGIN, k->drawn_origin);
    if (same3(entity + ENT_POS_BASE, k->cur_origin))
        write3(entity + ENT_POS_BASE, k->drawn_origin);
    write3(entity + ENT_ANGLES, k->drawn_angles);
    if ((MEM32(entity + ENT_APOS_TYPE) == 1u || physics || (kind & ONE_POSE)) &&   /* [waw-decomp/bro1] 2026-12-07 */
        same3(entity + ENT_APOS_BASE, k->cur_angles))                           /* [waw-decomp/bro1] 2026-12-07 */
        write3(entity + ENT_APOS_BASE, k->drawn_angles);   /* F3: a physics object's angles are drawn from it */
    }                       /* [waw-decomp/bro1] 2026-12-07 */
    phys_drawn += (unsigned long)physics;
    one_drawn_poses += (kind & ONE_POSE) != 0;     /* [waw-decomp/bro1] 2026-12-07 */
    one_drawn_bones += (kind & ONE_BONES) != 0;    /* [waw-decomp/bro1] 2026-12-07 */
    if (!kind || (kind & ONE_BONES))                /* [waw-decomp/bro1] 2026-12-07 an unmoved skeleton: as it is */
        apply_bones(index, entity, draw_alpha);  /* [waw-decomp/bro1] 2026-12-07 */
    k->applied = 1;
    any_applied = 1;
    drawn_count++;
    if (step_log >= 2 && drawn_count % 4000 == 1)
        fprintf(stderr, "[server] drawn #%u at a %.3f: (%.2f %.2f %.2f) between (%.2f %.2f %.2f) and "
                "(%.2f %.2f %.2f)\n", index, draw_alpha, k->drawn_origin[0], k->drawn_origin[1], k->drawn_origin[2],
                k->prev_origin[0], k->prev_origin[1], k->prev_origin[2], k->cur_origin[0], k->cur_origin[1],
                k->cur_origin[2]);
}

/* BRO_SERVER_TRACE=<from>-<to> (seconds since the first step): a line a frame with the steps, the alpha and how many
 * modelled entities (+0x22C) are flagged not to draw (+0x10 bit 7, CG_Actor's test), for finding the frames that
 * left soldiers out (run f10-troina_144dump). */
static double trace_from = -1.0, trace_to = -1.0;
static unsigned trace_nodraw, trace_models;

static void count_models(uint32_t index, uint32_t entity, uint32_t sequence)
{
    (void)index;
    (void)sequence;
    if (MEM32(entity + 0x22Cu)) {
        trace_models++;
        trace_nodraw += (MEM8(entity + 0x10u) & 0x80u) != 0;
    }
}

static int last_update_ms = 16;      /* the last G_RunFrame's msec: what drawing between updates spans */

/* ---- [waw-decomp/bro1] 2026-12-01 Probe R (BRO_EVENT_PROBE=1): events lost to the ring between snapshots ----
 * The event rings, read from the generated C. G_AddEvent (0x002A80B0, the entity in eax, event and parm as bytes on
 * the stack): an entity with a client (+0x23C, the gclient, its playerState first) writes ps.events[seq & 3] (ints,
 * +0xC8), ps.eventParms[seq & 3] (+0xD8) and ps.eventSequence++ (+0xC4); any other entity writes s.events[seq & 3]
 * (bytes, +0xB4), s.eventParms (+0xB8) and s.eventSequence++ (+0xB0); both set eventTime (+0x1A8) = level.time. The
 * player's movement adds its own the same way inline (ps +0xC4 & 3, e.g. PM_Weapon's helpers 0x002F0D40). So both
 * rings hold 4 (Q3's MAX_PS_EVENTS is 2; here the playerState's ring is 4 as well). BG_PlayerStateToEntityState
 * (0x002BCDF0) copies the player's new events into s.events from ps.
 * The snapshot: SV_Frame (0x002F4400) runs SV_RunGameFrame (bro_sv_run_game_frame here) and then
 * SV_SendClientMessages once a drawn frame, so a frame's end here is the moment just before a snapshot. Each step's
 * moves are summed (before and after every G_RunFrame, in run_step); at the frame's end every entity whose sequence
 * moved by more than the ring since the last frame's end (the last snapshot) is logged, with how much of it came in
 * the steps (the rest came outside them: ClientThink, scripts). A per-second summary follows. */
#define ENT_CLIENT              0x23Cu      /* -> the gclient (playerState first), 0 for any other entity */
#define ES_EVENT_SEQUENCE       0xB0u
#define PS_EVENT_SEQUENCE       0xC4u
#define PS_EVENTS               0xC8u       /* int events[4] */
#define EVENT_RING              4u          /* "& 3" in G_AddEvent, both rings */
#define EVENT_LINES_A_FRAME     6
#define EVENT_LINES_A_SECOND    40

static int ev_probe = -1, fire_probe = -1;
static struct ev_track {
    uint32_t entity, sequence;      /* whose slot: the entity and its handle's sequence */
    uint32_t base;                  /* its eventSequence at the last frame's end (the last snapshot) */
    uint32_t before;                /* before the step running now */
    uint32_t step_moved, worst_step;
    int have;
} ev_tracks[ENT_TABLE_SIZE];
static struct {
    unsigned long frames, steps, over, lost, events, lines;
    uint32_t worst, worst_index, worst_type;
    long long since;
} ev_second;

static long long probe_now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void probe_settings(void)
{
    if (ev_probe >= 0)
        return;
    ev_probe = env_int("BRO_EVENT_PROBE", 0) == 1;
    fire_probe = env_int("BRO_FIRE_PROBE", 0) == 1;
    if (ev_probe)
        fprintf(stderr, "[evprobe] on: entities whose event sequence moved by more than the ring (%u) between two "
                "snapshots, each frame, and a summary each second\n", EVENT_RING);
    if (fire_probe)
        fprintf(stderr, "[fire] on: the player's shots each second against the weapon's fire time\n");
}

static uint32_t event_sequence(uint32_t entity)
{
    const uint32_t client = MEM32(entity + ENT_CLIENT);

    return client ? MEM32(client + PS_EVENT_SEQUENCE) : MEM32(entity + ES_EVENT_SEQUENCE);
}

static struct ev_track *ev_track_of(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct ev_track *t = &ev_tracks[index];

    if (!t->have || t->entity != entity || t->sequence != sequence) {   /* new in this slot: counted from now */
        memset(t, 0, sizeof *t);
        t->entity = entity;
        t->sequence = sequence;
        t->base = t->before = event_sequence(entity);
        t->have = 1;
    }
    return t;
}

static void ev_before_step(uint32_t index, uint32_t entity, uint32_t sequence)
{
    ev_track_of(index, entity, sequence)->before = event_sequence(entity);
}

static void ev_after_step(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct ev_track *t = ev_track_of(index, entity, sequence);
    const uint32_t moved = event_sequence(entity) - t->before;

    t->step_moved += moved;
    if (moved > t->worst_step)
        t->worst_step = moved;
}

static int ev_frame_steps, ev_frame_lines;

static void ev_frame_end_one(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct ev_track *t = ev_track_of(index, entity, sequence);
    const uint32_t now = event_sequence(entity), moved = now - t->base;

    ev_second.events += moved;
    if (moved > EVENT_RING) {
        ev_second.over++;
        ev_second.lost += moved - EVENT_RING;
        if (moved > ev_second.worst) {
            ev_second.worst = moved;
            ev_second.worst_index = index;
            ev_second.worst_type = MEM8(entity + 4u);
        }
        if (ev_frame_lines < EVENT_LINES_A_FRAME && ev_second.lines < EVENT_LINES_A_SECOND) {
            ev_frame_lines++;
            ev_second.lines++;
            fprintf(stderr, "[evprobe] frame %u: #%u type %u%s moved %u events since the last snapshot (ring %u: %u "
                    "lost), %u in %d step(s) (most in one %u), %u outside the steps\n", MEM32(FRAME_COUNT), index,
                    MEM8(entity + 4u), MEM32(entity + ENT_CLIENT) ? " (a client)" : "", moved, EVENT_RING,
                    moved - EVENT_RING, t->step_moved, ev_frame_steps, t->worst_step, moved - t->step_moved);
        }
    }
    t->base = t->before = now;
    t->step_moved = t->worst_step = 0;
}

/* ---- [waw-decomp/bro1] 2026-12-01 Probe W (BRO_FIRE_PROBE=1): the player's shots a second ----
 * Read from the generated C: pm is at [0x0092EFF4] (pm->ps at +0), the current weapon def at [0x00960020] (set by
 * PmoveSingle 0x002F1590 from the defs at [0x0095F4D8] by ps +0x80, the weapon). ps +0x34 is weaponTime, +0x38
 * weaponDelay, +0x84 weaponstate. The fire (0x002F0D40, called last from PM_Weapon 0x002F1220): ammo through
 * 0x002BC630 (weapon in ecx, 1 pushed), weaponTime = def +0x5DC for the def's +0x94 class 1 or 5, then the event
 * 0xA6 or 0xA3 (0xA6 when 0x002BC5E0 says so: the last round, it seems) added to ps.events. 0x002C21F0 (the start of
 * a shot) sets weaponDelay = def +0x5D4 and weaponTime = def +0x5DC; it reads the clip at ps +0x280 + 4 x def +0x5A0
 * (0 there: event 0xA2, an empty click). So: shots = the 0xA3 / 0xA6 events seen in ps.events (counted from the
 * sequence; more than 4 between two looks are "lost", their kind unknown), clip drops from ps +0x280 + 4 x clip
 * index, the fire time def +0x5DC and the fire delay def +0x5D4. Looked at once a drawn frame (a frame's end).
 * Event numbers and field names are this reading's, not symbols. */
#define WEAPON_DEFS             0x0095F4D8u
#define PS_WEAPON_TIME          0x34u
#define PS_WEAPON_DELAY         0x38u
#define PS_WEAPON               0x80u
#define PS_AMMO_CLIP            0x280u
#define WD_CLIP_INDEX           0x5A0u
#define WD_FIRE_DELAY           0x5D4u
#define WD_FIRE_TIME            0x5DCu
#define EV_SHOT                 0xA3u
#define EV_SHOT_LAST            0xA6u
#define EV_EMPTY_CLICK          0xA2u

static uint32_t weapon_def(uint32_t weapon)
{
    const uint32_t defs = MEM32(WEAPON_DEFS);

    return defs && weapon < 256u ? MEM32(defs + 4u * weapon) : 0u;
}

static void fire_probe_frame(void)
{
    static struct {
        int have;
        uint32_t ps, sequence, weapon, clip;
        unsigned long frames, shots, last_shots, clicks, drops, lost;
        long long since;
    } w;
    const uint32_t player = MEM32(CG_PLAYER) ? MEM32(MEM32(CG_PLAYER) + 4u) : 0u;
    const uint32_t ps = player ? MEM32(player + ENT_CLIENT) : 0u;
    uint32_t sequence, weapon, def, clip_index, clip = 0;
    long long now;

    if (!ps)
        return;
    now = probe_now_ms();
    sequence = MEM32(ps + PS_EVENT_SEQUENCE);
    weapon = MEM32(ps + PS_WEAPON);
    def = weapon_def(weapon);
    clip_index = def ? MEM32(def + WD_CLIP_INDEX) : 0xFFFFFFFFu;
    if (clip_index < 128u)
        clip = MEM32(ps + PS_AMMO_CLIP + 4u * clip_index);
    if (!w.have || w.ps != ps) {
        memset(&w, 0, sizeof w);
        w.have = 1;
        w.ps = ps;
        w.since = now;
    } else {
        const uint32_t moved = sequence - w.sequence, seen = moved > EVENT_RING ? EVENT_RING : moved;

        for (uint32_t i = 0; i < seen; i++) {
            const uint32_t ev = MEM32(ps + PS_EVENTS + 4u * ((sequence - seen + i) & (EVENT_RING - 1u)));

            w.shots += ev == EV_SHOT || ev == EV_SHOT_LAST;
            w.last_shots += ev == EV_SHOT_LAST;
            w.clicks += ev == EV_EMPTY_CLICK;
        }
        w.lost += moved - seen;
        if (weapon == w.weapon && clip < w.clip)
            w.drops += w.clip - clip;
    }
    w.sequence = sequence;
    w.weapon = weapon;
    w.clip = clip;
    w.frames++;
    if (now - w.since >= 1000) {
        const uint32_t fire_time = def ? MEM32(def + WD_FIRE_TIME) : 0u;
        const double seconds = (double)(now - w.since) / 1000.0;

        if (w.shots || w.drops || w.clicks || w.lost)
            fprintf(stderr, "[fire] %.2f s, %lu frames: weapon %u, fire time %u ms (fire delay %u): %lu shots (%.1f a "
                    "second; at most %.1f by the fire time), %lu of them 0x%X, clip down %lu, empty clicks %lu, events "
                    "lost to the ring %lu; weaponTime now %d, weaponDelay %d\n", seconds, w.frames, weapon, fire_time,
                    def ? MEM32(def + WD_FIRE_DELAY) : 0u, w.shots, (double)w.shots / seconds,
                    fire_time ? 1000.0 / (double)fire_time : 0.0, w.last_shots, EV_SHOT_LAST, w.drops, w.clicks,
                    w.lost, (int32_t)MEM32(ps + PS_WEAPON_TIME), (int32_t)MEM32(ps + PS_WEAPON_DELAY));
        w.since = now;
        w.frames = w.shots = w.last_shots = w.clicks = w.drops = w.lost = 0;
    }
}

/* At the end of bro_sv_run_game_frame, just before SV_Frame's snapshot. */
static void probes_frame_end(int steps)
{
    long long now;

    probe_settings();
    if (fire_probe)
        fire_probe_frame();
    if (!ev_probe)
        return;
    ev_frame_steps = steps;
    ev_frame_lines = 0;
    each_entity(ev_frame_end_one);
    ev_second.frames++;
    ev_second.steps += (unsigned long)steps;
    now = probe_now_ms();
    if (!ev_second.since)
        ev_second.since = now;
    if (now - ev_second.since >= 1000) {
        fprintf(stderr, "[evprobe] %lld ms: %lu frames, %lu steps, %lu events; %lu times an entity moved past the "
                "ring between snapshots, %lu events lost%s", now - ev_second.since, ev_second.frames, ev_second.steps,
                ev_second.events, ev_second.over, ev_second.lost, ev_second.over ? "" : "\n");
        if (ev_second.over)
            fprintf(stderr, " (most: #%u type %u, %u in one frame)\n", ev_second.worst_index, ev_second.worst_type,
                    ev_second.worst);
        memset(&ev_second, 0, sizeof ev_second);
        ev_second.since = now;
    }
}

static void run_step(int msec, int first)
{
    const uint32_t count = MEM32(SV_GAME_FRAME_COUNT) + 1u;

    if (first)
        MEM32(SV_GAME_FRAME_COUNT) = count ? count : 1u;
    probe_settings();               /* [waw-decomp/bro1] 2026-12-01 Probe R: each step's moves */
    if (ev_probe)
        each_entity(ev_before_step);
    MEM32(SV_IN_GAME_FRAME) = 1;
    ngl_call_game(G_RUN_FRAME, 1, (uint32_t)msec);
    MEM32(SV_IN_GAME_FRAME) = 0;
    if (ev_probe)
        each_entity(ev_after_step);
}

static void set_frame_globals(int msec)
{
    MEM32(FRAME_MSEC) = (uint32_t)(msec > 1 ? msec : 1);
    MEMF(FRAME_SECONDS) = (float)msec / 1000.0f;
    MEMF(FRAME_RATE) = 1000.0f / (float)msec;
}

/* (L) Why two G_RunFrames in a drawn frame left the soldiers' bodies out: at its end G_RunFrame marks every model
 * (DObj +0x9C bit 0, 0x0027500F: for each entity with a DObj, |= 1) as not drawn since this update, and the renderer
 * clears the mark when it draws the model (R_AddDObjSurfaces 0x00244020: &= ~1). At its start the next update gives a
 * model still marked the coarsest detail (G_UpdateEntityLOD 0x002B8450: mark set -> DObj_SetLod 5), which isn't drawn
 * (Call of Duty 3's +196 bit 0 is the same). With two updates and no drawing between, the second saw every model as
 * not drawn. So before each update after the first in a drawn frame, the models the last frame drew get their mark
 * cleared again, as if that frame had been drawn between: then several updates a frame are as good as one. */
#define DOBJ_NOT_DRAWN          1u          /* DObj +0x9C bit 0 */
static uint32_t drawn_sequence[ENT_TABLE_SIZE];  /* the entity's sequence + 1 when its model was drawn last frame */

static void note_drawn(uint32_t index, uint32_t entity, uint32_t sequence)
{
    const uint32_t dobj = MEM32(entity + 0x22Cu);

    drawn_sequence[index] = dobj && !(MEM32(dobj + 0x9Cu) & DOBJ_NOT_DRAWN) ? sequence + 1u : 0u;
}

static void keep_drawn(uint32_t index, uint32_t entity, uint32_t sequence)
{
    const uint32_t dobj = MEM32(entity + 0x22Cu);

    if (dobj && drawn_sequence[index] == sequence + 1u)
        MEM32(dobj + 0x9Cu) &= ~DOBJ_NOT_DRAWN;
}

/* One G_RunFrame of msec with the frame globals set to it, the scripts before it and the entities kept around it. */
static int multi = -1;

/* BRO_ONE_RENDER_TIME (3): the end time of each update on the game's ms clock (the last [waw-decomp/bro1] 2026-12-07
 * update ended at level - due, E4; each update after it ends msec later), and the [waw-decomp/bro1] 2026-12-07
 * shader float each update read (what G_FloatOnWater's Water_GetHeight 0x00044EE0 [waw-decomp/bro1] 2026-12-07
 * sees), the last two, for the gap log [waw-decomp/bro1] 2026-12-07 */
/* NGL's shader time (ngl_frame_clock.c NGL_SHADER_TIME) [waw-decomp/bro1] 2026-12-07 */
#define SHADER_TIME_FLOAT       0x00901E90u  /* [waw-decomp/bro1] 2026-12-07 */
static double upd_clock_ms;  /* [waw-decomp/bro1] 2026-12-07 */
static int upd_clock_valid;  /* [waw-decomp/bro1] 2026-12-07 */
static double wave_prev_s, wave_last_s;  /* [waw-decomp/bro1] 2026-12-07 */
static int wave_prev_pushed, wave_last_pushed;  /* [waw-decomp/bro1] 2026-12-07 */

/* ---- BRO_VEHICLE_VIEW: the pairs around each update, the gun's aim drawn ---- [waw-decomp/bro1] 2026-12-07 */
#define VEH_PS_PM_TYPE          0x24u       /* ps pm_type: 1 or 5 linked (CG_CalcViewValues 0x002880A0) */
#define VEH_PS_PM_FLAGS         0xC0u       /* ps pm_flags: 0x100000 seat, 0x2000/0x4000 mounted gun */
#define VEH_PS_TURRET_HANDLE    0x468u      /* ps: the gun's handle (turret_use 0x0025C3D0) */
#define VEH_PS_LINK_ANGLES      0x46Cu      /* ps: link angles (G_ClientUpdateLinkTo) */
#define VEH_GUN_ANGLES          0x90u       /* the gun: gunAngles pitch, yaw */
#define VEH_PM_GUN              0x6000u
#define VEH_PM_SEAT             0x100000u

static void veh_settings(void)
{
    if (veh_view >= 0)
        return;
    veh_view = env_int("BRO_VEHICLE_VIEW", 1) != 0;
    veh_log = env_int("BRO_VEHICLE_LOG", 0);
    fprintf(stderr, "[vehicle-view] seat/ride eye and turn, mounted-gun aim drawn at the render time %s "
            "(BRO_VEHICLE_VIEW=%d)\n", veh_view ? "on" : "off", veh_view);
}

static uint32_t veh_player(void)
{
    const uint32_t cg_player = MEM32(CG_PLAYER);

    return cg_player ? MEM32(cg_player + 4u) : 0u;
}

static uint32_t veh_from_handle(uint32_t handle)
{
    const uint32_t index = handle & 0xFFFu;

    if (!handle || index >= ENT_TABLE_SIZE || (handle >> 12) != MEM32(ENT_TABLE + 4u + index * 8u))
        return 0u;
    return MEM32(ENT_TABLE + index * 8u);
}

/* The player's mounted gun (the server's ps), or 0. */
static uint32_t veh_gun_entity(uint32_t gclient)
{
    if (!gclient || !(MEM32(gclient + VEH_PS_PM_FLAGS) & VEH_PM_GUN))
        return 0u;
    return veh_from_handle(MEM32(gclient + VEH_PS_TURRET_HANDLE));
}

/* before (after = 0) or after an update: a pair only when the same owner is there both times */
static void veh_take(struct veh_pair *p, uint32_t owner, uint32_t address, int n, int after)
{
    if (!after) {
        p->pending = owner;
        if (owner)
            for (int i = 0; i < n; i++)
                p->before[i] = MEMF(address + 4u * (uint32_t)i);
        return;
    }
    if (!owner || owner != p->pending) {
        p->serial = 0;
        return;
    }
    for (int i = 0; i < n; i++) {
        p->prev[i] = p->before[i];
        p->cur[i] = MEMF(address + 4u * (uint32_t)i);
    }
    p->entity = owner;
    p->serial = update_serial;
}

static void veh_keep(int after)
{
    const uint32_t player = veh_player();
    const uint32_t gclient = player ? MEM32(player + ENT_CLIENT) : 0u;
    const uint32_t gun = veh_gun_entity(gclient);

    veh_settings();
    if (!veh_view)
        return;
    veh_take(&veh_gun, gun, gun + VEH_GUN_ANGLES, 2, after);
}

static int veh_native_turret = -1;      /* [waw-decomp/bro1] 2026-12-15 */
static unsigned long veh_gun_left;
/* In the draw stage (after apply_one): the gun's aim at the render time. Only while the player is still on that gun
 * and the gun holds the last update's values. */
static void veh_gun_apply(void)
{
    const uint32_t player = veh_player();
    const uint32_t gclient = player ? MEM32(player + ENT_CLIENT) : 0u;
    const uint32_t gun = veh_gun.entity;

    veh_settings();
    /* [waw-decomp/bro1] 2026-12-15 native1's bro_turret_view.c (on by default) aims the gun from this frame's own view:
     * the aim between two updates written here first would be its starting point, up to one update late. Only one. */
    if (veh_native_turret < 0)
        veh_native_turret = env_int("BRO_TURRET_VIEW", 1) != 0;
    if (veh_native_turret && gun && veh_gun_entity(gclient) == gun) {
        if (veh_log && ++veh_gun_left % 600ul == 1ul)
            fprintf(stderr, "[vehicle-view] mounted gun: aimed per drawn frame by BRO_TURRET_VIEW, %lu frames\n",
                    veh_gun_left);
        return;
    }
    if (!veh_view || veh_gun_applied || veh_gun.serial != update_serial || !gun || veh_gun_entity(gclient) != gun)
        return;
    for (uint32_t i = 0; i < 2u; i++)
        if (MEMF(gun + VEH_GUN_ANGLES + 4u * i) != veh_gun.cur[i])
            return;
    for (uint32_t i = 0; i < 2u; i++) {
        veh_gun_server[i] = veh_gun.cur[i];
        veh_gun_written[i] = lerp_angle(veh_gun.prev[i], veh_gun.cur[i], draw_alpha);
        MEMF(gun + VEH_GUN_ANGLES + 4u * i) = veh_gun_written[i];
    }
    veh_gun_written_entity = gun;
    veh_gun_applied = 1;
    any_applied = 1;
    veh_gun_count++;
}

/* Quake axes of angles (pitch, yaw, roll in degrees): forward, left (= -right), up; and back. */
static void veh_axes(const float angles[3], double axis[3][3])
{
    const double r = 3.14159265358979323846 / 180.0;
    const double sp = sin(angles[0] * r), cp = cos(angles[0] * r), sy = sin(angles[1] * r), cy = cos(angles[1] * r);
    const double sr = sin(angles[2] * r), cr = cos(angles[2] * r);

    axis[0][0] = cp * cy; axis[0][1] = cp * sy; axis[0][2] = -sp;
    axis[1][0] = sr * sp * cy - cr * sy; axis[1][1] = sr * sp * sy + cr * cy; axis[1][2] = sr * cp;
    axis[2][0] = cr * sp * cy + sr * sy; axis[2][1] = cr * sp * sy - sr * cy; axis[2][2] = cr * cp;
}

static void veh_angles_of(const double axis[3][3], float angles[3])
{
    const double d = 180.0 / 3.14159265358979323846;

    angles[0] = (float)(-asin(axis[0][2] > 1.0 ? 1.0 : axis[0][2] < -1.0 ? -1.0 : axis[0][2]) * d);
    angles[1] = (float)(atan2(axis[0][1], axis[0][0]) * d);
    angles[2] = (float)(atan2(axis[1][2], axis[2][2]) * d);
}

/* p placed by a rigid link on a parent at (o_from, a_from), moved onto the parent at (o_to, a_to) */
static void veh_relink(const float o_from[3], const float a_from[3], const float o_to[3], const float a_to[3],
                       const float p[3], float out[3])
{
    double f[3][3], t[3][3], local[3];

    veh_axes(a_from, f);
    veh_axes(a_to, t);
    for (int i = 0; i < 3; i++)
        local[i] = f[i][0] * (p[0] - o_from[0]) + f[i][1] * (p[1] - o_from[1]) + f[i][2] * (p[2] - o_from[2]);
    for (int j = 0; j < 3; j++)
        out[j] = (float)(o_to[j] + t[0][j] * local[0] + t[1][j] * local[1] + t[2][j] * local[2]);
}

/* the rotation R_to R_from^T applied to angles a */
static void veh_reangle(const float a_from[3], const float a_to[3], const float a[3], float out[3])
{
    double f[3][3], t[3][3], c[3][3], m[3][3];

    veh_axes(a_from, f);
    veh_axes(a_to, t);
    veh_axes(a, c);
    for (int k = 0; k < 3; k++) {           /* each axis vector v of a: R_to (R_from^T v) */
        double local[3];

        for (int i = 0; i < 3; i++)
            local[i] = f[i][0] * c[k][0] + f[i][1] * c[k][1] + f[i][2] * c[k][2];
        for (int j = 0; j < 3; j++)
            m[k][j] = t[0][j] * local[0] + t[1][j] * local[1] + t[2][j] * local[2];
    }
    veh_angles_of(m, out);
}

static uint32_t veh_parent(uint32_t entity)    /* G_EntLinkTo 0x002DF740: tagInfo at +0x3CC, its parent at +0 */
{
    const uint32_t tag = entity ? MEM32(entity + 0x3CCu) : 0u;

    return tag ? MEM32(tag) : 0u;
}

static struct kept *veh_kept_of(uint32_t entity)    /* the entity's kept pair, drawn this frame, or 0 */
{
    const uint32_t index = MEM32(entity + 0x224u) & 0xFFFu;     /* its own handle */

    if (index >= ENT_TABLE_SIZE || kept[index].entity != entity || !kept[index].have_prev || !kept[index].have_cur)
        return 0;
    return &kept[index];
}

static uint32_t veh_driven;             /* the vehicle the player drives (riders drawn on it below) */
static void veh_rider(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index], *v;
    float o[3], a[3];

    (void)sequence;
    if (!k->applied || k->entity != entity || veh_parent(entity) != veh_driven || entity == veh_player() ||
        !(v = veh_kept_of(veh_driven)) || !v->applied)
        return;
    if (!same3(entity + ENT_ORIGIN, k->drawn_origin) || !same3(entity + ENT_ANGLES, k->drawn_angles))
        return;
    veh_relink(v->prev_origin, v->prev_angles, v->drawn_origin, v->drawn_angles, k->cur_origin, o);
    veh_reangle(v->prev_angles, v->drawn_angles, k->cur_angles, a);
    if (same3(entity + ENT_POS_BASE, k->drawn_origin))
        write3(entity + ENT_POS_BASE, o);
    if (same3(entity + ENT_APOS_BASE, k->drawn_angles))
        write3(entity + ENT_APOS_BASE, a);
    write3(entity + ENT_ORIGIN, o);
    write3(entity + ENT_ANGLES, a);
    memcpy(k->drawn_origin, o, sizeof o);
    memcpy(k->drawn_angles, a, sizeof a);
    veh_rider_count++;
}

/* In the draw stage, after apply_one: the linked player's eye (and a ride's link angles) by his link on the drawn
 * parent, then the riders of the vehicle he drives. Nothing when the parent isn't drawn between updates this frame. */
static float veh_eye_drawn[3], veh_link_drawn[3];
static void veh_eye_apply(void)
{
    const uint32_t player = veh_player();
    const uint32_t gclient = player ? MEM32(player + ENT_CLIENT) : 0u;
    const uint32_t parent = veh_parent(player);
    uint32_t pm_flags, pm_type;
    struct kept *v;

    veh_driven = 0;
    veh_settings();
    if (!veh_view || veh_eye_applied || veh_link_applied || !gclient || !parent || !(v = veh_kept_of(parent)) ||
        !v->applied)
        return;
    pm_flags = MEM32(gclient + VEH_PS_PM_FLAGS);
    pm_type = MEM32(gclient + VEH_PS_PM_TYPE);
    if (pm_flags & 0x200000u)           /* driving (Vehicle_PlayerDriveThink 0x002664A0) */
        veh_driven = parent;
    if (!(pm_flags & VEH_PM_GUN) && ((pm_flags & VEH_PM_SEAT) || pm_type == 1u || pm_type == 5u)) {
        float eye[3];

        read3(gclient, eye);
        veh_relink(v->cur_origin, v->cur_angles, v->drawn_origin, v->drawn_angles, eye, veh_eye_drawn);
        veh_eye_gclient = gclient;
        for (uint32_t i = 0; i < 3u; i++) {
            veh_eye_server[i] = eye[i];
            veh_eye_written[i] = veh_eye_drawn[i];
            MEMF(gclient + 4u * i) = veh_eye_drawn[i];
        }
        veh_eye_applied = 1;
        veh_eye_count++;
        if (pm_type == 1u && !(pm_flags & 0x106000u)) {     /* CG_ApplyVehicleTurnToView's ride */
            for (uint32_t i = 0; i < 3u; i++) {
                const float server = MEMF(gclient + VEH_PS_LINK_ANGLES + 4u * i);
                const float turn = fmodf(v->drawn_angles[i] - v->cur_angles[i] + 540.0f, 360.0f) - 180.0f;

                veh_link_drawn[i] = server + turn * MEMF(gclient + 0x614u + 4u * i);
                veh_eye_server[3u + i] = server;
                veh_eye_written[3u + i] = veh_link_drawn[i];
                MEMF(gclient + VEH_PS_LINK_ANGLES + 4u * i) = veh_link_drawn[i];
            }
            veh_link_applied = 1;
            veh_turn_count++;
        }
        any_applied = 1;
    }
    if (veh_driven)
        each_entity(veh_rider);
}

/* ---- B4, BRO_TREAD_LERP (1 default, 0 as before) ---- [waw-decomp/bro1] 2026-12-07
 * R_AddDObjSurfaces (0x00244020) reads a vehicle's +0xA0 when the frame is drawn and gives cdSimpleUVAnim's vertex
 * program u + 0.001 x it (c18, the param 0x00902908's row 3; proof/effects/DESIGN-B2-B4.md). The game adds to it once
 * a step, so above the step rate the tread stood still between steps and jumped. Drawn at R like the hull: the last
 * step's two values, the wrap-safe int difference times the draw's alpha, to the nearest thousandth of u; as it is when
 * it is 0 (the game's reset), when the entity snapped (teleport), or when anything changed it since the step. */
static unsigned long tread_drawn_count, tread_shown;

static void tread_apply(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index];
    int32_t delta, step;
    double moved;

    if (k->entity != entity || k->sequence != sequence || !k->tread_have_prev || !k->tread_have_cur ||
        k->teleported || !MEM32(entity + ENT_VEHICLE) || (int32_t)MEM32(entity + ENT_TREAD) != k->tread_cur ||
        k->tread_cur == 0 || k->tread_prev == 0)
        return;
    delta = (int32_t)((uint32_t)k->tread_cur - (uint32_t)k->tread_prev);
    moved = (double)delta * ((double)draw_alpha - 1.0);     /* drawn = cur - (1 - alpha) x delta */
    step = (int32_t)lround(moved);
    k->tread_drawn = (int32_t)((uint32_t)k->tread_cur + (uint32_t)step);
    if (k->tread_drawn == k->tread_cur)
        return;
    MEM32(entity + ENT_TREAD) = (uint32_t)k->tread_drawn;
    k->tread_applied = 1;
    tread_drawn_count++;
    if (tread_shown < 8 || tread_drawn_count % 600 == 0) {
        tread_shown++;
        fprintf(stderr, "[tread] entity %u: step %d -> %d, alpha %.4f, drawn %d (u shift %.4f), %lu drawn\n", index,
                k->tread_prev, k->tread_cur, (double)draw_alpha, k->tread_drawn, 0.001 * (double)k->tread_drawn,
                tread_drawn_count);
    }
}

static void tread_restore(void)
{
    for (uint32_t i = 0; i < ENT_TABLE_SIZE; i++) {
        struct kept *k = &kept[i];

        if (!k->tread_applied)
            continue;
        k->tread_applied = 0;
        if (MEM32(ENT_TABLE + i * 8u) == k->entity && MEM32(ENT_TABLE + 4u + i * 8u) == k->sequence &&
            (int32_t)MEM32(k->entity + ENT_TREAD) == k->tread_drawn)
            MEM32(k->entity + ENT_TREAD) = (uint32_t)k->tread_cur;
    }
}

/* (T) [bro1-native1] 2026-12-08 The level's clock (level.time, level.framenum, level.previousTime) is not moved by
 * G_RunFrame: SV_Frame (0x002F4400) moves it once a FRAME before SV_RunGameFrame, by VM_Call(10, msec) at 0x002C4EB1
 * -> G_vmMain case 10 (0x00273E22): framenum + 1, previousTime = time, time + msec. So with several steps in a frame
 * the second and later ones ran at the same time and frame number: G_RunEntity (0x002744E0) runs an entity only when
 * its +0x2AC differs from level.framenum (it skipped every entity: movers, items, vehicles), and Vehicle_Think
 * (0x00271870) asks for its next think at level.time + 1. Below 60 fps the vehicles moved one step's distance a
 * frame: the troina/oran opening ride ran at a third of its speed at 20 fps and stopped short (runs lride-r_tro_20
 * and _60 on bn1k28: Vehicle_Think 80 calls a second for 4 vehicles at 20 fps, 240 at 60). So the frame's own move
 * is taken back and each step moves the clock by its msec, as one G_RunFrame a frame did at the game's rate. Only when
 * the game moved the clock by exactly this frame's msec and one frame number since the last frame (anything else,
 * a map start or a frame SV_Frame didn't move it, is left as the game has it). BRO_SERVER_STEP_TIME=0: as before. */
static int stepping_time;               /* this frame: the clock is moved by the steps */
static int have_left;
static uint32_t left_time, left_framenum, left_previous;   /* the clock as the last frame left it */

static void begin_step_time(int msec)
{
    const uint32_t time = MEM32(LEVEL_TIME), framenum = MEM32(LEVEL_FRAMENUM);

    stepping_time = 0;
    if (!step_time || !have_left || time - left_time != (uint32_t)msec || framenum - left_framenum != 1u)
        return;
    MEM32(LEVEL_TIME) = left_time;
    MEM32(LEVEL_FRAMENUM) = left_framenum;
    MEM32(LEVEL_PREVIOUS_TIME) = left_previous;
    stepping_time = 1;
}

static void end_step_time(void)
{
    left_time = MEM32(LEVEL_TIME);
    left_framenum = MEM32(LEVEL_FRAMENUM);
    left_previous = MEM32(LEVEL_PREVIOUS_TIME);
    have_left = 1;
}
/* [waw-decomp/bro1] 2026-12-08 merge: the drawing code below was written for E4 (level.time = the frames' clock, the
 * last update ended "due" ms before it). With (T) level.time is the last update's end, so the frames' clock is it plus
 * due. Each place that meant the frames' clock reads it here, and its "- due" for the update's end stays right. */
static int32_t level_frame_clock(int due_ms)
{
    return (int32_t)MEM32(LEVEL_TIME) + (stepping_time ? (int32_t)due_ms : 0);
}
/* proof counter: updates of msec > 0 whose level.time didn't move from the one before (must be 0 with (T)) */
static unsigned long step_time_still, step_time_steps;
static uint32_t step_time_last;
static int step_time_have;

static void run_update(int msec, int first)
{
    int pushed = 0;                 /* [waw-decomp/bro1] 2026-12-07 */
    if (smooth)
        each_entity(keep_before_step);
    if (smooth)                     /* [waw-decomp/bro1] 2026-12-07 BRO_VEHICLE_VIEW */
        veh_keep(0);                /* [waw-decomp/bro1] 2026-12-07 */
    set_frame_globals(msec);
    if (upd_clock_valid)            /* [waw-decomp/bro1] 2026-12-07 this update's end */
        upd_clock_ms += msec;  /* [waw-decomp/bro1] 2026-12-07 */
    if (scene_instant && upd_clock_valid)   /* [waw-decomp/bro1] 2026-12-07 the waves at the update's own time */
        pushed = ngl_frame_clock_shader_time_push(upd_clock_ms);  /* [waw-decomp/bro1] 2026-12-07 */
    wave_prev_s = wave_last_s;      /* [waw-decomp/bro1] 2026-12-07 the gap log */
    wave_prev_pushed = wave_last_pushed;  /* [waw-decomp/bro1] 2026-12-07 */
    wave_last_s = (double)MEMF(SHADER_TIME_FLOAT);  /* [waw-decomp/bro1] 2026-12-07 */
    wave_last_pushed = pushed;  /* [waw-decomp/bro1] 2026-12-07 */
    if (scripts_pending)
        run_scripts((float)msec / 1000.0f, 1);
    /* [waw-decomp/bro1] 2026-12-08 the cmd piece was thought before (cmd_before_update), as the game thinks a cmd
     * before SV_Frame's move */
    if (stepping_time) {        /* (T) G_vmMain case 10's move for this step: after the scripts, as Com_Frame runs them
                                 * before SV_Frame moves the clock */
        MEM32(LEVEL_FRAMENUM) = MEM32(LEVEL_FRAMENUM) + 1u;
        MEM32(LEVEL_PREVIOUS_TIME) = MEM32(LEVEL_TIME);
        MEM32(LEVEL_TIME) = MEM32(LEVEL_TIME) + (uint32_t)msec;
    }
    if (msec > 0) {             /* [waw-decomp/bro1] 2026-12-08 proof counter */
        step_time_steps++;
        if (step_time_have && MEM32(LEVEL_TIME) == step_time_last)
            step_time_still++;
        step_time_last = MEM32(LEVEL_TIME);
        step_time_have = 1;
        if (step_time_steps % 1800u == 0u)  /* every 1800 updates (30 s of game at 60 Hz) */
            fprintf(stderr, "[server] step time %s: %lu updates, %lu whose level.time didn't move, framenum %u\n",
                    stepping_time ? "per step (T)" : "per frame", step_time_steps, step_time_still,
                    MEM32(LEVEL_FRAMENUM));
    }
    if (++update_serial == 0)       /* [waw-decomp/bro1] 2026-12-01 jitter F3: the update the physics marks belong to */
        update_serial = 1;
    run_step(msec, first);
    if (pushed)                     /* [waw-decomp/bro1] 2026-12-07 the drawn shader time back */
        ngl_frame_clock_shader_time_pop();  /* [waw-decomp/bro1] 2026-12-07 */
    if (smooth)
        each_entity(keep_after_step);
    if (smooth)                     /* [waw-decomp/bro1] 2026-12-07 BRO_VEHICLE_VIEW */
        veh_keep(1);                /* [waw-decomp/bro1] 2026-12-07 */
    last_update_ms = msec;
}

/* ---- the render time R and BRO_TIME_GAP_LOG ---- R: the game time (ms) the frame is [waw-decomp/bro1] 2026-12-07
 * drawn at, once a frame: with BRO_INTERP_ALWAYS the one drawn time X (jitter F1), else [waw-decomp/bro1] 2026-12-07
 * the last update's start + alpha x its length (what the interpolation draws), not [waw-decomp/bro1] 2026-12-07
 * smoothing: the last update's end. Each row is (the time a kind is drawn at) - R in [waw-decomp/bro1] 2026-12-07
 * ms, over BRO_TIME_GAP_FRAMES frames: mean, lo..hi, samples. interp: trType 1 entities [waw-decomp/bro1] 2026-12-07
 * that moved (drawn at Ts + alpha x last if drawn between, else at Te); models: every [waw-decomp/bro1] 2026-12-07
 * other modelled entity that moved in the last update (tree bursts and falls, script [waw-decomp/bro1] 2026-12-07
 * models, props, floaters; one_time_kind); bones-origin: an entity drawn between whose [waw-decomp/bro1] 2026-12-07
 * skeleton moved but was left at Te (the N1 pair); movers: the client time SV_TIME [waw-decomp/bro1] 2026-12-07
 * (cg.time: movers, rockets, doors); view: the player's view and gun (F2's exact time [waw-decomp/bro1] 2026-12-07
 * if it moved the view on, else SV_TIME); waves: the drawn shader time less the wave [waw-decomp/bro1] 2026-12-07
 * time a floater's drawn pose was made at; scene step: |the shader time's step - R's [waw-decomp/bro1] 2026-12-07
 * step|. Rows also for frames of 2+ updates (2up). [waw-decomp/bro1] 2026-12-07 */
struct gap_row {  /* [waw-decomp/bro1] 2026-12-07 */
    unsigned long n;  /* [waw-decomp/bro1] 2026-12-07 */
    double sum, lo, hi;  /* [waw-decomp/bro1] 2026-12-07 */
};  /* [waw-decomp/bro1] 2026-12-07 */
static struct gap_row gap_interp, gap_models, gap_bones, gap_movers;  /* [waw-decomp/bro1] 2026-12-07 */
static struct gap_row gap_view, gap_waves, gap_scene_step;  /* [waw-decomp/bro1] 2026-12-07 */
static struct gap_row gap_interp_2up, gap_models_2up;  /* [waw-decomp/bro1] 2026-12-07 */
static unsigned long gap_count, gap_models_seen, gap_models_drawn, gap_frames_2up;  /* [waw-decomp/bro1] 2026-12-07 */
static double render_ms, gap_ts, gap_te, last_render_ms, last_scene_s;  /* [waw-decomp/bro1] 2026-12-07 */
static int render_valid, gap_steps, gap_msec, have_last_scene;  /* [waw-decomp/bro1] 2026-12-07 */
static uint32_t render_frame;  /* [waw-decomp/bro1] 2026-12-07 */
static void gap_add(struct gap_row *r, double v)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    if (!r->n || v < r->lo)  /* [waw-decomp/bro1] 2026-12-07 */
        r->lo = v;  /* [waw-decomp/bro1] 2026-12-07 */
    if (!r->n || v > r->hi)  /* [waw-decomp/bro1] 2026-12-07 */
        r->hi = v;  /* [waw-decomp/bro1] 2026-12-07 */
    r->sum += v;  /* [waw-decomp/bro1] 2026-12-07 */
    r->n++;  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
static void gap_print(const char *name, struct gap_row *r)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, " %s %.2f (%.2f..%.2f, %lu);", name,  /* [waw-decomp/bro1] 2026-12-07 */
            r->n ? r->sum / (double)r->n : 0.0, r->lo, r->hi, r->n);  /* [waw-decomp/bro1] 2026-12-07 */
    memset(r, 0, sizeof *r);  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
static void gap_entity(uint32_t index, uint32_t entity, uint32_t sequence)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    const struct kept *k = &kept[index];  /* [waw-decomp/bro1] 2026-12-07 */
    const struct bones *b = &bones[index];  /* [waw-decomp/bro1] 2026-12-07 */
    const double between = gap_ts + (double)draw_alpha * (double)last_update_ms;  /* [waw-decomp/bro1] 2026-12-07 */
    const int bones_moved = b->entity == entity && b->sequence == sequence &&  /* [waw-decomp/bro1] 2026-12-07 */
                            b->have_cur && b->moved;  /* [waw-decomp/bro1] 2026-12-07 */
    double drawn;  /* [waw-decomp/bro1] 2026-12-07 */
    if (k->entity != entity || k->sequence != sequence || !k->have_prev ||  /* [waw-decomp/bro1] 2026-12-07 */
        !k->have_cur || is_player(entity))  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    drawn = k->applied ? between : gap_te;  /* [waw-decomp/bro1] 2026-12-07 */
    if (interpolated(entity)) {  /* [waw-decomp/bro1] 2026-12-07 */
        if (!differ3(k->prev_origin, k->cur_origin) &&  /* [waw-decomp/bro1] 2026-12-07 */
            !differ3(k->prev_angles, k->cur_angles) && !bones_moved)  /* [waw-decomp/bro1] 2026-12-07 */
            return;  /* [waw-decomp/bro1] 2026-12-07 */
        gap_add(&gap_interp, drawn - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
        if (gap_steps >= 2)  /* [waw-decomp/bro1] 2026-12-07 */
            gap_add(&gap_interp_2up, drawn - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
    } else if (one_time_kind(index, entity, sequence, 1)) {  /* [waw-decomp/bro1] 2026-12-07 */
        gap_models_seen++;  /* [waw-decomp/bro1] 2026-12-07 */
        gap_models_drawn += k->applied;  /* [waw-decomp/bro1] 2026-12-07 */
        gap_add(&gap_models, drawn - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
        if (gap_steps >= 2)  /* [waw-decomp/bro1] 2026-12-07 */
            gap_add(&gap_models_2up, drawn - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
    } else {  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    }  /* [waw-decomp/bro1] 2026-12-07 */
    /* bones drawn at Te while the origin is between: the N1 pair [waw-decomp/bro1] 2026-12-07 */
    if (k->applied && bones_moved)  /* [waw-decomp/bro1] 2026-12-07 */
        gap_add(&gap_bones, (b->applied && b->drawn_serial == draw_serial ?  /* [waw-decomp/bro1] 2026-12-07 */
                             between : gap_te) - between);  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
/* Once a frame, after apply_one: the rows; the line every gap_frames frames. [waw-decomp/bro1] 2026-12-07 */
static void gap_frame(void)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    if (!gap_log)  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    if (render_valid) {  /* [waw-decomp/bro1] 2026-12-07 */
        each_entity(gap_entity);  /* [waw-decomp/bro1] 2026-12-07 */
        gap_add(&gap_movers, (double)(int32_t)MEM32(SV_TIME) - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
        gap_frames_2up += gap_steps >= 2;  /* [waw-decomp/bro1] 2026-12-07 */
    }  /* [waw-decomp/bro1] 2026-12-07 */
    if (++gap_count % (unsigned long)gap_frames)  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[timegap] %lu frames (BRO_ONE_RENDER_TIME=%d: scene %d "  /* [waw-decomp/bro1] 2026-12-07 */
            "movers %d snapshot %d; 1/%d s updates, %lu with 2+), R %.2f ms; "  /* [waw-decomp/bro1] 2026-12-07 */
            "gap to R in ms:", gap_count, one_time, scene_instant, movers_instant,  /* [waw-decomp/bro1] 2026-12-07 */
            update_snapshot, server_hz, gap_frames_2up, render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("interp", &gap_interp);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("interp_2up", &gap_interp_2up);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("models", &gap_models);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("models_2up", &gap_models_2up);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("bones-origin", &gap_bones);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("movers", &gap_movers);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("view", &gap_view);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("waves", &gap_waves);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_print("scene_step", &gap_scene_step);  /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, " models moved %lu, drawn between %lu\n", gap_models_seen,  /* [waw-decomp/bro1] 2026-12-07 */
            gap_models_drawn);  /* [waw-decomp/bro1] 2026-12-07 */
    gap_models_seen = gap_models_drawn = gap_frames_2up = 0;  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
/* From ngl_frame_clock_advance_shader_time (RE_BeginFrame, after this frame's updates): [waw-decomp/bro1] 2026-12-07
 * the drawn shader time. A floater's drawn wave time: with the scene time at the [waw-decomp/bro1] 2026-12-07
 * instant its poses are the waves at the update ends, drawn between them; else its pose [waw-decomp/bro1] 2026-12-07
 * of the last update, made on the float that update read. BRO_TIME_GAP_LOG=2: also [waw-decomp/bro1] 2026-12-07
 * CoD3's per-frame line, "ca1 game_step_ms taken_step_ms R scene_before scene_after". [waw-decomp/bro1] 2026-12-07 */
void bro_server_step_note_shader(double seconds)  /* [waw-decomp/bro1] 2026-12-07 */
{  /* [waw-decomp/bro1] 2026-12-07 */
    double wave;  /* [waw-decomp/bro1] 2026-12-07 */
    if (!gap_log || !render_valid || render_frame != MEM32(FRAME_COUNT))  /* [waw-decomp/bro1] 2026-12-07 */
        return;  /* [waw-decomp/bro1] 2026-12-07 */
    wave = wave_last_s;  /* [waw-decomp/bro1] 2026-12-07 */
    if (wave_last_pushed && wave_prev_pushed)  /* [waw-decomp/bro1] 2026-12-07 */
        wave = wave_prev_s + (wave_last_s - wave_prev_s) * (double)draw_alpha;  /* [waw-decomp/bro1] 2026-12-07 */
    gap_add(&gap_waves, (seconds - wave) * 1000.0);  /* [waw-decomp/bro1] 2026-12-07 */
    if (have_last_scene)  /* [waw-decomp/bro1] 2026-12-07 */
        gap_add(&gap_scene_step, fabs((seconds - last_scene_s) * 1000.0 -  /* [waw-decomp/bro1] 2026-12-07 */
                                      (render_ms - last_render_ms)));  /* [waw-decomp/bro1] 2026-12-07 */
    if (gap_log >= 2)  /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[timegap] ca1 %d %.3f %.3f %.6f %.6f\n", gap_msec,  /* [waw-decomp/bro1] 2026-12-07 */
                have_last_scene ? (seconds - last_scene_s) * 1000.0 : 0.0,  /* [waw-decomp/bro1] 2026-12-07 */
                render_ms, last_scene_s, seconds);  /* [waw-decomp/bro1] 2026-12-07 */
    last_scene_s = seconds;  /* [waw-decomp/bro1] 2026-12-07 */
    last_render_ms = render_ms;  /* [waw-decomp/bro1] 2026-12-07 */
    have_last_scene = 1;  /* [waw-decomp/bro1] 2026-12-07 */
}  /* [waw-decomp/bro1] 2026-12-07 */
/* ---- [waw-decomp/bro1] 2026-12-01 jitter F2: the view at its exact time ----
 * The player's movement and view run on SV_TIME, whole milliseconds: CL_Frame (0x002F2630) copies it into
 * cl.serverTime (0x009606B0, gen/recomp_0055.c:29817-29820), CL_FinishMove puts that into the command
 * (bro_cl_finish_move), ClientThink_real (0x00271C30) and the client's prediction (CG_PredictPlayerState 0x0028ACC0)
 * move the player by the commands' time, and CG_CalcViewValues (0x002880A0) takes refdef.vieworg (0x00972BB0) from
 * the predicted state. So the view shows the time floor(t), drawn at t: at 144 fps 6 or 7 ms of motion in frames 6.94
 * ms apart. CG_CalcFov (0x002843E0) is the last thing CG_CalcViewValues does (gen/recomp_0047.c:1159), so at its end
 * (bro_cg_calc_fov) the origin is moved on along its own motion (its last two frames over their cl.serverTime) by the
 * part of a millisecond SV_TIME dropped. Not at a teleport (over 2 units a ms), a gap outside 1-100 ms, or a frame
 * whose client time isn't this frame's SV_TIME. Yaw is left: the stick's turn is CL_AdjustAngles (0x002B4170) by the
 * whole-ms cls.frametime (0x0092BE90), the mouse's is already by real time (bro_pad.c raw_mouse). */
#define CL_SERVER_TIME          0x009606B0u /* cl.serverTime: the commands' time */
#define CG_REFDEF_VIEWORG       0x00972BB0u /* cg's refdef +0x20: the view's origin */
static double view_exact_ms;            /* the exact time this frame's SV_TIME stands for */
static int32_t view_sv_time;
static int view_valid;

/* BRO_VEHICLE_VIEW proof, at CG_CalcFov's end (changes nothing): [waw-decomp/bro1] 2026-12-08
 * "eye minus drawn link": the eye the view was made from (cg's predicted ps origin 0x00972550 and link angles
 * 0x009729BC, copied from the snapshot) against the one placed on the drawn parent in the draw stage. Both 0 when the
 * drawn eye reached the view. Returns 1 when the eye was drawn this frame (F2's sub-ms move is then left out: the
 * parent is already at R, and F2 would add its own motion on top). */
#define VEH_PRED_PS             0x00972550u /* cg's predicted playerState (CG_PredictPlayerState 0x0028ACC0) */
static double veh_worst_eye, veh_worst_turn;
static unsigned long veh_checked;
static int veh_view_check(void)
{
    double e = 0.0, t = 0.0;

    if (!veh_eye_applied || !render_valid || render_frame != MEM32(FRAME_COUNT))
        return 0;
    for (uint32_t i = 0; i < 3u; i++) {
        const double d = (double)MEMF(VEH_PRED_PS + 4u * i) - (double)veh_eye_drawn[i];

        e += d * d;
        if (veh_link_applied) {
            const double a = fabs((double)MEMF(VEH_PRED_PS + VEH_PS_LINK_ANGLES + 4u * i) - (double)veh_link_drawn[i]);

            t = a > t ? a : t;
        }
    }
    e = sqrt(e);
    veh_worst_eye = e > veh_worst_eye ? e : veh_worst_eye;
    veh_worst_turn = t > veh_worst_turn ? t : veh_worst_turn;
    if (veh_log && ++veh_checked % 120u == 1u)
        fprintf(stderr, "[vehicle-view] eye-drawn %.6f u (worst %.6f), link-drawn %.6f deg (worst %.6f); alpha %.3f; "
                "eye %lu turn %lu rider %lu gun %lu\n", e, veh_worst_eye, t, veh_worst_turn, draw_alpha,
                veh_eye_count, veh_turn_count, veh_rider_count, veh_gun_count);
    return 1;
}

void bro_server_step_view_subms(void)
{
    static int32_t prev_time;
    static float prev_origin[3];
    static int have_prev;
    const int32_t time = (int32_t)MEM32(CL_SERVER_TIME);
    float origin[3];

    read_settings();
    if (veh_view_check())           /* [waw-decomp/bro1] 2026-12-08 BRO_VEHICLE_VIEW P1 (the eye already at R) */
        return;
    if (!view_subms)
        return;
    read3(CG_REFDEF_VIEWORG, origin);
    if (have_prev && view_valid && time == view_sv_time) {
        const int32_t gap = time - prev_time;
        const double part = view_exact_ms - (double)time;
        float moved = 0.0f;

        for (int i = 0; i < 3; i++)
            moved += (origin[i] - prev_origin[i]) * (origin[i] - prev_origin[i]);
        if (gap >= 1 && gap <= 100 && part > 0.0 && part < 1.5 && moved <= 4.0f * (float)gap * (float)gap) {
            const float share = (float)(part / (double)gap);

            for (int i = 0; i < 3; i++)
                MEMF(CG_REFDEF_VIEWORG + 4u * (uint32_t)i) = origin[i] + (origin[i] - prev_origin[i]) * share;
            views_moved_on++;
            if (gap_log && render_valid && render_frame == MEM32(FRAME_COUNT))  /* [waw-decomp/bro1] 2026-12-07 */
                gap_add(&gap_view, view_exact_ms - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
        } else if (gap_log && render_valid && render_frame == MEM32(FRAME_COUNT)) {  /* [waw-decomp/bro1] 2026-12-07 */
            gap_add(&gap_view, (double)time - render_ms);  /* [waw-decomp/bro1] 2026-12-07 */
        }
    }
    if (!have_prev || time != prev_time) {  /* the rate spans a real step of the client's time */
        prev_time = time;
        memcpy(prev_origin, origin, sizeof prev_origin);
        have_prev = 1;
    }
}

/* ---- BRO_CMD_PER_STEP: the player's usercmd handed to the frame's updates ---- [waw-decomp/bro1] 2026-12-07
 * The player's usercmd is thought once a drawn frame (SV_UserMove -> G_vmMain 6 -> ClientThink 0x002726B0 -> Pmove),
 * from Com_EventLoop, before the frame's updates; every update of the frame then reads that one cmd. The mounted gun
 * (Turret_ClampPlayerViewAngles 0x0026CE50, in G_RunFrame) turns the view at most 300 deg/s x the update's seconds
 * toward it, so the 2nd and later updates of a frame have nothing left to turn: the gun's top speed was
 * min(300, 5 x fps) deg/s at 60 Hz (100 at 20 fps, 150 at 30), the rest lost into delta_angles. CoD3's port found the
 * same (TURRETAIM.md).
 * Now: ClientThink's call from G_vmMain (return 0x00273DCE) between the client's frame (CL_FinishMove) and SV_Frame
 * is kept; SV_RunGameFrame thinks it once before each update, each time a copy of the cmd whose time and angles are
 * advanced by that update's share of the frame's change (bro_cmd_split.h: the same maths as CoD3's). Buttons, weapon
 * and moves are the cmd's own in each (a press reaches the first piece: ClientThink's old cmd is the last piece).
 * The last piece is the cmd itself, so nothing is added or lost. No clamp of our own.
 * BRO_CMD_PER_STEP=1 (default): split only while on a mounted gun (gclient +0x464, turret_use 0x0025C3D0) or in a
 * vehicle (eFlags +0xC0 & 0x200000, Vehicle_PlayerDriveThink 0x002664A0): on foot each frame's Pmove is as before.
 * =2: always split (on foot too: the frame's Pmove in update-sized pieces). =0: as the game does.
 * BRO_CMD_LOG=1: once a second, the frames split, the pieces, the cmds kept/run at once, and the mounted gun. */
#define CLIENT_THINK            0x002726B0u /* ClientThink(int entity handle), cdecl */
#define CLIENT_THINK_VMMAIN_RET 0x00273DCEu /* the return address of G_vmMain's call (SV_UserMove's path) */
#define SV_CLIENT_PTR           0x00927E8Cu /* -> the player's client_t; its usercmd at +0x30 (11 dwords) */
#define ENT_BY_INDEX            0x0097A968u /* entity table: [index * 8] -> entity, [index * 8 + 4] = its sequence */
#define ENT_GCLIENT             0x23Cu      /* entity -> gclient */
#define GC_CMD                  0x524u      /* gclient: the last cmd thought (ClientThink copies it to +0x550 first) */
#define GC_USE_STATE            0x464u      /* gclient: 1 on a mounted gun (turret_use), 0 off (StopUsingTurret) */
#define GC_EFLAGS               0xC0u       /* gclient: eFlags; 0x200000 while driving (Vehicle_PlayerDriveThink) */
#define EF_VEHICLE_DRIVE        0x200000u
#define CMD_DWORDS              11u
#define CMD_MOST_GAP_MS         250         /* the cmd's time this much past the last thought: thought whole */

void sub_002726B0_lifted(void);         /* the game's own ClientThink */

static int cmd_per_step = -1, cmd_log;
static int cmd_window;                  /* 1 from the client's frame (CL_FinishMove) to SV_Frame's updates */
static int cmd_kept;                    /* a cmd is waiting for this frame's updates */
static uint32_t cmd_kept_handle, cmd_last_handle, cmd_kept_frame, cmd_kept_cmd[CMD_DWORDS];
static int cmd_split_n, cmd_split_next;  /* this frame's pieces (0: whole) and the next one to think */
static uint32_t cmd_split_cmds[MOST_HZ / 10 + 2][CMD_DWORDS];
static struct bro_cmd_carry cmd_carry[3];
static unsigned long cmd_frames_split, cmd_pieces, cmd_kept_count, cmd_now_count, cmd_whole_count, cmd_dropped_count;
static int64_t cmd_log_ms;

static void cmd_settings(void)
{
    if (cmd_per_step >= 0)
        return;
    cmd_per_step = env_int("BRO_CMD_PER_STEP", 1);
    if (cmd_per_step < 0 || cmd_per_step > 2)
        cmd_per_step = 1;
    cmd_log = env_int("BRO_CMD_LOG", 0);
    fprintf(stderr, "[server] the player's usercmd %s (BRO_CMD_PER_STEP=%d: 0 once a frame, 1 split on a mounted gun "
            "or in a vehicle, 2 always split)\n", cmd_per_step == 0 ? "once a frame, as the game does"
            : cmd_per_step == 1 ? "split over the frame's updates on a mounted gun or in a vehicle"
            : "split over the frame's updates always", cmd_per_step);
}

/* The client's frame made its cmd (bro_cl_finish_move): the next ClientThink from SV_UserMove may wait for the
 * updates. */
void bro_server_step_client_cmd(void)
{
    cmd_window = 1;
}

static uint32_t cmd_gclient(uint32_t handle)
{
    const uint32_t index = handle & 0xFFFu;
    uint32_t entity;

    if (index >= 0x540u || (handle >> 12) != MEM32(ENT_BY_INDEX + index * 8u + 4u))
        return 0;
    entity = MEM32(ENT_BY_INDEX + index * 8u);
    return entity ? MEM32(entity + ENT_GCLIENT) : 0;
}

/* ClientThink with this cmd in client_t +0x30 (where it reads it), the client's own cmd back after. */
static void cmd_think(uint32_t handle, const uint32_t *cmd)
{
    const uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi, caller_esp = g_esp;
    const uint32_t client = MEM32(SV_CLIENT_PTR);
    const uint32_t saved_flag = MEM32(SV_IN_GAME_FRAME);    /* [waw-decomp/bro1] 2026-12-15 */
    uint32_t saved_cmd[CMD_DWORDS], i;

    MEM32(SV_IN_GAME_FRAME) = 1;        /* as SV_PacketEvent holds it while the game thinks a cmd */
    for (i = 0; i < CMD_DWORDS; i++) {
        saved_cmd[i] = MEM32(client + 0x30u + 4u * i);
        MEM32(client + 0x30u + 4u * i) = cmd[i];
    }
    g_esp -= 4u;
    MEM32(g_esp) = handle;
    g_esp -= 4u;
    MEM32(g_esp) = CLIENT_THINK;        /* a return address; only the callee's ret reads it */
    sub_002726B0_lifted();
    g_esp = caller_esp;
    g_ebx = saved_ebx;
    g_esi = saved_esi;
    g_edi = saved_edi;
    for (i = 0; i < CMD_DWORDS; i++)
        MEM32(client + 0x30u + 4u * i) = saved_cmd[i];
    MEM32(SV_IN_GAME_FRAME) = saved_flag;
}

static void cmd_run_kept_whole(void)
{
    if (!cmd_kept)
        return;
    cmd_kept = 0;
    cmd_split_n = 0;
    /* a cmd kept over more than a frame (a level's load, a frame without SV_Frame) or whose player is gone: dropped;
     * the next cmd's time covers it (Pmove runs by serverTime - commandTime) */
    if (MEM32(FRAME_COUNT) - cmd_kept_frame > 1u || !cmd_gclient(cmd_kept_handle)) {
        cmd_dropped_count++;
        return;
    }
    cmd_whole_count++;
    cmd_think(cmd_kept_handle, cmd_kept_cmd);
}

/* on a mounted gun or driving (or always, BRO_CMD_PER_STEP=2) [waw-decomp/bro1] 2026-12-15 */
static int cmd_wants_split(uint32_t gclient)
{
    return gclient && (cmd_per_step == 2 || MEM32(gclient + GC_USE_STATE) ||
                       (MEM32(gclient + GC_EFLAGS) & EF_VEHICLE_DRIVE));
}

/* ClientThink (0x002726B0), cdecl, the entity handle on the stack. */
void bro_client_think(void)
{
    const uint32_t ret = MEM32(g_esp), handle = MEM32(g_esp + 4u);
    const uint32_t client = MEM32(SV_CLIENT_PTR);
    uint32_t i;

    cmd_settings();
    cmd_last_handle = handle;
    cmd_run_kept_whole();               /* an earlier one first, in order */
    /* [waw-decomp/bro1] 2026-12-15 this also asked for SV_IN_GAME_FRAME == 0, but SV_PacketEvent, the way every cmd of
     * the player comes in, holds it at 1: no cmd was ever kept, so nothing was ever split (runs lcs-*, m15l-gun-gun_20:
     * kept 0). The return address alone says it is SV_UserMove's call. On foot a cmd is now thought at once, as before
     * (only =2 keeps those). */
    if (cmd_per_step && cmd_window && server_hz > 0 && ret == CLIENT_THINK_VMMAIN_RET && client &&
        cmd_wants_split(cmd_gclient(handle))) {
        for (i = 0; i < CMD_DWORDS; i++)
            cmd_kept_cmd[i] = MEM32(client + 0x30u + 4u * i);
        cmd_kept_handle = handle;
        cmd_kept_frame = MEM32(FRAME_COUNT);
        cmd_kept = 1;
        cmd_kept_count++;
    } else {
        const uint32_t caller_esp = g_esp;

        cmd_now_count++;
        sub_002726B0_lifted();          /* as called: its ret pops the return address */
        g_esp = caller_esp + 4u;
        return;
    }
    g_esp += 4u;                        /* ret: the caller pops the handle */
}

/* Before the frame's updates: n of them, of these lengths. Splits the kept cmd into n, or thinks it whole now. */
static void cmd_frame_begin(const int32_t *spans, int n)
{
    uint32_t gclient, prev[CMD_DWORDS], i;
    int32_t span_ms, cum[MOST_HZ / 10 + 2];
    int k, split;

    cmd_window = 0;
    cmd_split_n = cmd_split_next = 0;
    if (!cmd_kept)
        return;
    gclient = cmd_gclient(cmd_kept_handle);
    /* [waw-decomp/bro1] 2026-12-15 one older at most, not equal: Com_Frame (0x002A70C0) counts the frame up after its
     * event loop thought the cmd and before SV_Frame, so a kept cmd is always 1 old here and equal never split one */
    split = gclient && n >= 2 && n <= MOST_HZ / 10 + 2 && MEM32(FRAME_COUNT) - cmd_kept_frame <= 1u &&
            cmd_wants_split(gclient);
    if (split) {
        for (i = 0; i < CMD_DWORDS; i++)
            prev[i] = MEM32(gclient + GC_CMD + 4u * i);
        span_ms = (int32_t)(cmd_kept_cmd[0] - prev[0]);
        split = span_ms >= n && span_ms <= CMD_MOST_GAP_MS;     /* each piece moves the cmd's time on */
    }
    if (!split) {
        cmd_run_kept_whole();
        return;
    }
    /* the cmd's time: by the same split (whole ms, the last is the cmd's own) */
    if (!bro_cmd_split_cumulative((double)span_ms, spans, n, cum, &(struct bro_cmd_carry){0.0})) {
        cmd_run_kept_whole();
        return;
    }
    for (k = 0; k < n; k++)             /* [waw-decomp/bro1] 2026-12-07 ps4fix: every piece >= 1 ms, else whole */
        if (cum[k] <= (k ? cum[k - 1] : 0)) {  /* [waw-decomp/bro1] T >= n is not enough: 3 ms over 33,34,33 */
            cmd_run_kept_whole();       /* [waw-decomp/bro1] gives 0,2,1 (exact rule: T * shortest >= sum) */
            return;                     /* [waw-decomp/bro1] 2026-12-07 ps4fix */
        }                               /* [waw-decomp/bro1] 2026-12-07 ps4fix */
    for (k = 0; k < n; k++) {
        memcpy(cmd_split_cmds[k], cmd_kept_cmd, sizeof cmd_kept_cmd);
        cmd_split_cmds[k][0] = prev[0] + (uint32_t)cum[k];
    }
    for (i = 0; i < 3u; i++) {          /* the angles: the change wrapped to half a turn, the same split */
        const int32_t delta = (int16_t)(uint16_t)(cmd_kept_cmd[2u + i] - prev[2u + i]);

        if (!bro_cmd_split_cumulative((double)delta, spans, n, cum, &cmd_carry[i]))
            continue;
        for (k = 0; k < n; k++)         /* from the cmd's own angle back: the last is exactly it */
            cmd_split_cmds[k][2u + i] = (cmd_kept_cmd[2u + i] - (uint32_t)delta + (uint32_t)cum[k]) & 0xFFFFu;
    }
    cmd_kept = 0;
    cmd_split_n = n;
    cmd_frames_split++;
}

/* Before update k (0-based) of the frame: its piece of the cmd, when split. */
static void cmd_before_update(int k)
{
    if (cmd_split_n && k == cmd_split_next && k < cmd_split_n) {
        cmd_think(cmd_kept_handle, cmd_split_cmds[k]);
        cmd_split_next++;
        cmd_pieces++;
    }
}

/* BRO_CMD_LOG: the mounted gun's entity (the one Turret_ClampPlayerViewAngles turns: its +0x224 is what it writes to
 * gclient +0x468) and its yaw (+0x94, written by the clamp), to measure how fast it really turns. */
static uint32_t cmd_gun_key, cmd_gun_entity, cmd_gun_found;
static void cmd_find_gun(uint32_t index, uint32_t entity, uint32_t sequence)
{
    (void)index; (void)sequence;
    if (!cmd_gun_found && MEM32(entity + 0x224u) == cmd_gun_key && !MEM32(entity + ENT_GCLIENT)) {
        cmd_gun_entity = entity;
        cmd_gun_found = 1;
    }
}

/* After the frame's updates: any piece not thought (fewer updates than planned) now, and the log. */
static void cmd_frame_end(int64_t frames_ms)
{
    static double gun_turned, cmd_turned, last_gun_yaw;
    static int have_gun_yaw;
    static uint32_t last_cmd_yaw, have_cmd_yaw;
    const uint32_t gclient = cmd_gclient(cmd_last_handle);

    while (cmd_split_n && cmd_split_next < cmd_split_n)
        cmd_before_update(cmd_split_next);
    cmd_split_n = 0;
    cmd_run_kept_whole();
    if (!cmd_log)
        return;
    if (gclient) {
        const uint32_t yaw = MEM32(gclient + GC_CMD + 0xCu) & 0xFFFFu;   /* the last cmd's yaw */

        if (have_cmd_yaw)
            cmd_turned += fabs((double)(int16_t)(uint16_t)(yaw - last_cmd_yaw)) * (360.0 / 65536.0);
        last_cmd_yaw = yaw;
        have_cmd_yaw = 1;
        if (MEM32(gclient + GC_USE_STATE) == 1u) {
            if (!cmd_gun_found || cmd_gun_key != MEM32(gclient + 0x468u)) {
                cmd_gun_key = MEM32(gclient + 0x468u);
                cmd_gun_found = 0;
                have_gun_yaw = 0;
                each_entity(cmd_find_gun);
            }
            if (cmd_gun_found) {
                const double yaw_now = (double)MEMF(cmd_gun_entity + 0x94u);
                double d = yaw_now - last_gun_yaw;

                while (d > 180.0) d -= 360.0;
                while (d < -180.0) d += 360.0;
                if (have_gun_yaw && isfinite(d))
                    gun_turned += fabs(d);
                last_gun_yaw = yaw_now;
                have_gun_yaw = 1;
            }
        } else {
            have_gun_yaw = 0;
        }
    }
    if (frames_ms - cmd_log_ms >= 1000 || frames_ms < cmd_log_ms) {
        const double s = frames_ms > cmd_log_ms ? (double)(frames_ms - cmd_log_ms) / 1000.0 : 1.0;

        fprintf(stderr, "[cmdstep] frames split %lu, pieces %lu, kept %lu, at once %lu, whole %lu, dropped %lu; gun %u vehicle %u; "
                "cmd yaw %.1f deg/s, gun yaw %.1f deg/s\n", cmd_frames_split, cmd_pieces, cmd_kept_count,
                cmd_now_count, cmd_whole_count, cmd_dropped_count, gclient ? MEM32(gclient + GC_USE_STATE) : 0u,
                gclient ? !!(MEM32(gclient + GC_EFLAGS) & EF_VEHICLE_DRIVE) : 0u, cmd_turned / s, gun_turned / s);
        cmd_log_ms = frames_ms;
        cmd_turned = gun_turned = 0.0;
    }
}

static int32_t last_drawn_time;         /* (G3) the client time last drawn; [waw-decomp/bro1] 12-01 file scope (F1) */

/* SV_RunGameFrame (0x002F2E40), cdecl, one int on the stack: the frame's msec. */
/* [bro1-native1] 2026-12-15 is another step due this frame? Above the update rate (usual -1): when three quarters of one
 * is. At or below it, a frame takes the steps its own time asks for (`usual`: 1 at 60 fps, 2 at 30, 3 at 20) and
 * another number only when the clock has run half a step ahead or well over a step behind. The three-quarters test alone
 * had its edge wherever loading left the clock: there 60 fps ran 2, 0, 1 steps in every three frames, and the player,
 * who moves by the server's time, moved 33 ms, not at all, 17 ms (run heldw-n_60; worked out in NATIVE-LOG.md). */
static int step_is_due(int due, int step, int taken, int usual)
{
    if (usual < 0)
        return 4 * due >= 3 * step;
    if (taken < usual)
        return 2 * due >= step;
    return 4 * due >= 5 * step;
}

static void run_game_frame(void)       /* [waw-decomp/bro1] 2026-12-07 bro_sv_run_game_frame, below */
{
    static int due_ms, step_index, have_draw_total;
    static int64_t frames_ms;
    static double last_draw_total;
    static unsigned long frames, steps_taken, frames_without, frames_several;
    /* [waw-decomp/bro1] 12-01 (E) drawn frames and updates counted over a window of game time */
    static int between, win_frames, win_steps, mode_logs;
    static int64_t win_start;
    /* (E) the drawn time's steps against the real frame's (frames held, the mean miss), for the report line */
    static unsigned long held_frames, off_count;
    static double off_sum, prev_shown, prev_total;
    const int msec = (int)MEM32(g_esp + 4);
    const uint32_t saved_msec = MEM32(FRAME_MSEC);
    const float saved_seconds = MEMF(FRAME_SECONDS), saved_rate = MEMF(FRAME_RATE);
    int steps = 0, step_ms = 0, update_ms = 0, usual;

    read_settings();
    cmd_settings();                 /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
    if (multi < 0)
        multi = env_int("BRO_SERVER_MULTI", 1) != 0;   /* [waw-decomp/bro1] on since (L) (note_drawn) */
    bro_server_step_restore();      /* the server's own values before anything of the game runs */
    recorded_frame = MEM32(FRAME_COUNT);
    recorded_seconds = saved_seconds;
    view_valid = 0;                 /* [waw-decomp/bro1] 2026-12-01 jitter F2: set below for this frame */
    render_valid = 0;               /* [waw-decomp/bro1] 2026-12-07 set below for this frame */
    render_frame = MEM32(FRAME_COUNT);  /* [waw-decomp/bro1] 2026-12-07 */
    if (upd_clock_valid &&  /* [waw-decomp/bro1] 2026-12-07 */
        fabs((double)(int32_t)MEM32(LEVEL_TIME) - upd_clock_ms) > 250.0)  /* [waw-decomp/bro1] 2026-12-07 */
        upd_clock_valid = 0;        /* [waw-decomp/bro1] 2026-12-07 another level clock: no update time this frame */

    if (server_hz == 0 || msec <= 0) {
        if (scripts_pending) {
            scripts_pending = 0;
            run_scripts(scripts_seconds, 1);
        }
        cmd_window = 0;             /* [waw-decomp/bro1] 2026-12-07 cmd-per-step: the kept cmd whole, as the game does */
        cmd_run_kept_whole();       /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
        run_step(msec, 1);          /* off, or paused (0 ms): as the game does */
        cmd_frame_end(frames_ms);   /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
        if (msec <= 0 && interp_always && smooth_time) {
            /* [waw-decomp/bro1] 2026-12-01 jitter F1: paused, the client's time stays the drawn one (one update
             * behind), so it doesn't jump ahead now and back when the game goes on */
            const int32_t level = (int32_t)MEM32(LEVEL_TIME);

            if (last_drawn_time && level - last_drawn_time >= 0 && level - last_drawn_time < 1000)
                MEM32(SV_TIME) = (uint32_t)last_drawn_time;
        }
        probes_frame_end(1);        /* [waw-decomp/bro1] 2026-12-01 Probes R and W */
        ngl_frame_clock_set_render_ms(0.0, 0);  /* [waw-decomp/bro1] 2026-12-07 no render time: the sum */
        gap_frame();                /* [waw-decomp/bro1] 2026-12-07 */
        stepping_time = 0;
        end_step_time();
        g_esp += 4;
        return;
    }
    begin_step_time(msec);
    due_ms += msec;
    usual = 4 * msec * server_hz >= 3 * 1000 ? (2 * msec * server_hz + 1000) / 2000 : -1;
    {   /* [waw-decomp/bro1] 2026-12-07 cmd-per-step: the frame's updates and their lengths, ahead (the loop below's own test) */
        int32_t plan[MOST_HZ / 10 + 2];  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
        int plan_n = 0, d = due_ms, si = step_index;  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */

        for (;;) {  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
            const int sm = (int)(((int64_t)(si + 1) * 1000) / server_hz - ((int64_t)si * 1000) / server_hz);  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */

            if (plan_n >= most_steps || plan_n >= (int)(sizeof plan / sizeof plan[0]) ||  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
                ((between || interp_always) ? d < sm : !step_is_due(d, sm, plan_n, usual)))  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
                break;  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
            d -= sm;  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
            si = (si + 1) % server_hz;  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
            plan[plan_n++] = sm;  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
        }  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
        cmd_frame_begin(plan, multi ? plan_n : 1);  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step: BRO_SERVER_MULTI=0: one update, the cmd whole */
    }  /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
    /* The steps due this frame (they end where 1/hz of a second does on the game's millisecond clock: 16, 17, 17 at
     * 60), each its own G_RunFrame, so the game updates at the rate at any frame rate, below it too (two at 30 fps).
     * Two G_RunFrames in a drawn frame once left the soldiers' bodies out of the picture (runs f12-troina_30, every
     * frame at 30 fps): the drawn marks are kept between them now (note_drawn, runs l18-troina_multi30/50).
     * BRO_SERVER_MULTI=0: the steps due run as ONE G_RunFrame of their whole time (at or below the rate the game then
     * updates once a frame with the frame's time, as it always did). */
    for (;;) {
        step_ms = (int)(((int64_t)(step_index + 1) * 1000) / server_hz - ((int64_t)step_index * 1000) / server_hz);
        /* at or below the rate a step is taken at 3/4 due, so uneven frames (16, 17, 15 ms at 60) each take one; when
         * drawing between updates (E) only when a whole step is due, so the drawn time (due / step) runs on evenly */
        /* [waw-decomp/bro1] 2026-12-01 jitter F1: drawing between updates at every rate, so always a whole step */
        if (steps >= most_steps || ((between || interp_always) ? due_ms < step_ms : !step_is_due(due_ms, step_ms, steps, usual)))
            break;
        due_ms -= step_ms;
        update_ms += step_ms;
        step_index = (step_index + 1) % server_hz;
        steps++;
        if (multi) {
            cmd_before_update(steps - 1);   /* [waw-decomp/bro1] 2026-12-07 cmd-per-step: this update's piece of the player's cmd */
            each_entity(steps == 1 ? note_drawn : keep_drawn);
            run_update(step_ms, steps == 1);
            update_ms = 0;
        }
    }
    if (update_ms)
        run_update(update_ms, 1);
    cmd_frame_end(frames_ms);       /* [waw-decomp/bro1] 2026-12-07 cmd-per-step */
    scripts_pending = 0;            /* a frame without a step: no script frame either */
    if (stepping_time)
        MEM32(SV_TIME) = MEM32(LEVEL_TIME);     /* (T) the client game's copy: the time the steps reached */
    end_step_time();
    if (steps == most_steps && due_ms > step_ms)
        due_ms = 0;                 /* past the cap: dropped, as Com_ModifyMsec drops a long frame */

    /* the frame's globals back for the client and the drawing; the drawing's time with the sub-ms part (C5) */
    MEM32(FRAME_MSEC) = saved_msec;
    MEMF(FRAME_RATE) = saved_rate;
    MEMF(FRAME_SECONDS) = saved_seconds;
    {
        /* [waw-decomp/bro1] 2026-12-01 jitter F1: with one drawn time, this frame's own sample's part of a ms */
        const double frac = interp_always ? sample_fraction() : sub_ms_fraction();
        const double total = (double)(frames_ms + msec) + frac;
        double exact_time = (double)level_frame_clock(due_ms) + sample_fraction();   /* F2: what SV_TIME means */

        if (draw_subms && have_draw_total) {
            double seconds = (total - last_draw_total) / 1000.0;

            MEMF(FRAME_SECONDS) = (float)(seconds > 0.0 ? seconds : 0.0);
        }
        frames_ms += msec;
        last_draw_total = total;
        have_draw_total = 1;

        /* [waw-decomp/bro1] 12-01 (E) The old test (a frame of 3/4 of an update or longer: no drawing between) left
         * 61-79 fps undrawn between updates while only some frames took one: at 75 fps every 5th frame showed the last
         * frame's pose again. Now by the rate: drawn between updates once a 2 s window has 2 or more drawn frames than
         * updates (61 fps and up); back to each frame its own update (no delay, as the game) when a 4 s window has at
         * most 1 more (the gap keeps a 60 Hz screen's 60.01 from switching). Counted in game time: the same at any
         * cap. BRO_INTERP_BY_RATE=0: the old test. */
        if (by_rate && !interp_always) {   /* [waw-decomp/bro1] 2026-12-01 jitter F1: no switch with ALWAYS */
            const int64_t now_ms = frames_ms;
            const int span = between ? 4000 : 2000;

            win_frames++;
            win_steps += steps;
            if (now_ms - win_start >= span || now_ms < win_start) {
                const int was = between;

                if (now_ms >= win_start)
                    between = between ? win_frames > win_steps + 1 : win_frames >= win_steps + 2;
                if (between != was && mode_logs++ < 20)
                    fprintf(stderr, "[server] %s (%d drawn frames for %d updates in %lld ms)\n",
                            between ? "drawn between updates from now" : "each frame its own update from now",
                            win_frames, win_steps, (long long)(now_ms - win_start));
                win_start = now_ms;
                win_frames = win_steps = 0;
            }
        }
        if (smooth) {
            /* drawn between updates only when frames are shorter than three quarters of one (above the rate); at or
             * below it each frame shows its own update, as the game does (no delay) */
            double alpha = (by_rate ? !between : 4 * msec >= 3 * last_update_ms) ? 1.0
                         : ((double)due_ms + frac) / (double)last_update_ms;
            double drawn_exact = 0.0;   /* [waw-decomp/bro1] 2026-12-01 jitter F1: the one drawn time (ms) */

            if (interp_always) {
                /* [waw-decomp/bro1] 2026-12-01 jitter F1 (J1, J3, J4). The E switch drew between updates only above
                 * the rate and, with G3, moved the player's own clock (SV_TIME -> cl.serverTime -> his commands) by
                 * one update at each switch: a freeze, then a lurch, every time the rate crossed the update rate
                 * (50-70 fps at 60 Hz, 25-35 at 30 Hz); below the rate the world moved in 1- and 2-step chunks; and
                 * "on" lagged by the last update's length (16 or 17 ms), a 1 ms wobble a step. Now one drawn time for
                 * everything at every rate: the frame's exact time (level time, which runs with the frames' clock
                 * (E4), plus its sample's part of a ms) less one update period (1000 / hz, a constant). The world is
                 * drawn at it between the last two updates; the player's clock is it, in whole ms (G3 below). */
                static double last_x;
                static int have_x;
                const double level_ms = (double)level_frame_clock(due_ms);
                const double before = level_ms - due_ms - (double)last_update_ms;
                double x = level_ms + frac - 1000.0 / (double)server_hz;

                if (have_x && x < last_x && last_x - x < 2.0 * (double)last_update_ms)
                    x = last_x;         /* never back (a level's restart is more than 2 updates: taken over) */
                last_x = x;
                have_x = 1;
                drawn_exact = x;
                alpha = (x - before) / (double)last_update_ms;
            } else if (by_rate) {
                /* (E) never back: the drawn time (level time less the part of the update still to come) goes on from
                 * the last frame's, so switching to drawing between updates, or a step taken at 3/4, holds the
                 * picture a moment instead of showing the last update again (over 2 updates back: a new clock) */
                static double last_shown;
                static int have_shown;
                const double before = (double)level_frame_clock(due_ms) - due_ms - (double)last_update_ms;
                double shown = before + (alpha > 1.0 ? 1.0 : alpha) * (double)last_update_ms;

                if (have_shown && shown < last_shown && last_shown - shown < 2.0 * (double)last_update_ms) {
                    alpha = (last_shown - before) / (double)last_update_ms;
                    shown = last_shown;
                }
                last_shown = shown;
                have_shown = 1;
            }

            draw_alpha = (float)(alpha < 0.0 ? 0.0 : alpha > 1.0 ? 1.0 : alpha);
            {   /* [waw-decomp/bro1] 2026-12-07 R, once a frame: X (F1), else what the interpolation draws */
                const double ts = (double)level_frame_clock(due_ms) - due_ms -  /* [waw-decomp/bro1] 2026-12-07 */
                                  (double)last_update_ms;  /* [waw-decomp/bro1] 2026-12-07 */
                render_ms = interp_always ? drawn_exact :  /* [waw-decomp/bro1] 2026-12-07 */
                            ts + (double)draw_alpha * (double)last_update_ms;  /* [waw-decomp/bro1] 2026-12-07 */
                render_valid = 1;  /* [waw-decomp/bro1] 2026-12-07 */
            }  /* [waw-decomp/bro1] 2026-12-07 */
            {
                /* [waw-decomp/bro1] 12-01 (E) the measure, either way: how far the drawn time moved this frame against
                 * the frame's own time; a frame that moved it none (or back) showed the same pose again */
                const double shown = (double)level_frame_clock(due_ms) - due_ms - last_update_ms
                                   + (double)draw_alpha * last_update_ms;
                const double moved = shown - prev_shown, real = total - prev_total;

                if (prev_total > 0.0 && real > 0.0 && real < 100.0 && moved > -1000.0 && moved < 1000.0) {
                    held_frames += moved <= 0.0;
                    off_sum += moved > real ? moved - real : real - moved;
                    off_count++;
                }
                prev_shown = shown;
                prev_total = total;
            }
            draw_serial++;
            each_entity(apply_one);
            if (tread_lerp)                 /* [waw-decomp/bro1] 2026-12-07 B4 */
                each_entity(tread_apply);   /* [waw-decomp/bro1] 2026-12-07 B4 */
            veh_gun_apply();        /* [waw-decomp/bro1] 2026-12-07 BRO_VEHICLE_VIEW P2: the gun's aim at R */
            veh_eye_apply();        /* [waw-decomp/bro1] 2026-12-08 BRO_VEHICLE_VIEW P1: eye/ride/riders at R */
            /* (G3) the things that move by a trajectory (scripted movers, doors, rockets) are placed by the client
             * game at its own time, SV_Frame's copy of the level time from before this frame's update: above the rate
             * it stood still between updates, so they moved in 60 Hz steps. Between updates it goes on with the
             * clock, by the same alpha, never back (BRO_SERVER_SMOOTH_TIME=0: as the game does). */
            /* [waw-decomp/bro1] 12-01 (E5) while drawing between updates (by the rate) every frame, alpha 1 too: a
             * frame whose alpha reached 1 (due 16 of a 17 ms step) gave movers level.time itself, a jump of a step */
            /* BRO_DRAW_MOVERS_AT_INSTANT: every frame, so at alpha 1 the client time is [waw-decomp/bro1] 2026-12-07
             * the last update's end (level - due) where the entities are, not level [waw-decomp/bro1] 2026-12-07
             * itself (the old test's frames of 3/4 of an update and more, and the E [waw-decomp/bro1] 2026-12-07
             * window off: movers and the player "due" ms ahead) [waw-decomp/bro1] 2026-12-07 */
            if (smooth_time && (interp_always || movers_instant ||  /* [waw-decomp/bro1] 2026-12-07 */
                                (by_rate ? between : draw_alpha < 1.0f))) {  /* [waw-decomp/bro1] 2026-12-07 */
                /* [waw-decomp/bro1] 12-01 (E4) level.time runs with the frame's clock (trace Et2: +msec on frames
                 * without a step), so the last update ended "due" ms before it: the time between updates starts at
                 * level - due - last update. Before, it started at level - last update, which moved movers in a saw
                 * tooth above 80 fps (sv time +11, +11, +25 at 75 fps) and the never-back held them. */
                const int32_t level = level_frame_clock(due_ms), before = level - due_ms - last_update_ms;
                int32_t drawn = before + (int32_t)((float)last_update_ms * draw_alpha);

                if (interp_always)      /* [waw-decomp/bro1] 2026-12-01 jitter F1: the one drawn time, whole ms */
                    drawn = (int32_t)floor(drawn_exact);
                exact_time = interp_always ? drawn_exact : (double)before + (double)last_update_ms * draw_alpha;

                if (drawn - last_drawn_time < 0 && last_drawn_time - drawn < 1000) {
                    /* [waw-decomp/bro1] 2026-12-01 P9 cross-frame: an earlier frame's time kept; when the level's
                     * own time went back (a restart, a load) that is another level run's time, clamped below */
                    if (level - last_drawn_time < 0 && bro_viewstate_on()) {
                        static struct bro_viewstate_slot vs_time = {
                            .name = "client time SV_TIME (bro_server_step.c)" };
                        char what[160];

                        snprintf(what, sizeof what, "level time %d went back under the last drawn %d: the drawn time "
                                 "is held, then clamped to the level's", level, last_drawn_time);
                        bro_viewstate_mismatch_kind(&vs_time, BRO_MISMATCH_FRAME, what);
                    }
                    drawn = last_drawn_time;
                }
                if (drawn > level)
                    drawn = level;
                MEM32(SV_TIME) = (uint32_t)drawn;
                last_drawn_time = drawn;
            }
        }
        view_exact_ms = exact_time;     /* [waw-decomp/bro1] 2026-12-01 jitter F2 */
        view_sv_time = (int32_t)MEM32(SV_TIME);
        view_valid = 1;
        {   /* [waw-decomp/bro1] 2026-12-07 the last update's start and end; R without smoothing; the update clock */
            const double te = (double)level_frame_clock(due_ms) - (double)due_ms;  /* [waw-decomp/bro1] 2026-12-07 */
            gap_te = te;  /* [waw-decomp/bro1] 2026-12-07 */
            gap_ts = te - (double)last_update_ms;  /* [waw-decomp/bro1] 2026-12-07 */
            gap_steps = steps;  /* [waw-decomp/bro1] 2026-12-07 */
            gap_msec = msec;  /* [waw-decomp/bro1] 2026-12-07 */
            if (!render_valid) {  /* [waw-decomp/bro1] 2026-12-07 */
                render_ms = te;  /* [waw-decomp/bro1] 2026-12-07 */
                render_valid = 1;  /* [waw-decomp/bro1] 2026-12-07 */
            }  /* [waw-decomp/bro1] 2026-12-07 */
            upd_clock_ms = te;  /* [waw-decomp/bro1] 2026-12-07 */
            upd_clock_valid = 1;  /* [waw-decomp/bro1] 2026-12-07 */
            ngl_frame_clock_set_render_ms(render_ms, scene_instant);  /* [waw-decomp/bro1] 2026-12-07 */
            gap_frame();  /* [waw-decomp/bro1] 2026-12-07 */
        }  /* [waw-decomp/bro1] 2026-12-07 */
    }

    if (trace_from < 0.0) {
        const char *t = getenv("BRO_SERVER_TRACE");

        trace_from = 1e30;
        if (t && sscanf(t, "%lf-%lf", &trace_from, &trace_to) != 2)
            trace_from = 1e30;
    }
    {
        const double now = (double)frames_ms / 1000.0;

        if (now >= trace_from && now <= trace_to) {
            trace_nodraw = trace_models = 0;
            each_entity(count_models);
            static int events;

            if (steps > 1 && trace_after_draw < 1 && events++ < 6) {
                trace_after_draw = 2;       /* this frame and the next */
                trace_steps_drawn = steps;
            }
            fprintf(stderr, "[server] trace %.3f: frame %u, msec %d, steps %d, due %d, alpha %.3f, models %u, "
                    "flagged not drawn %u, level time %d, last update %d ms, sv time %d\n", now, MEM32(FRAME_COUNT),
                    msec, steps, due_ms, draw_alpha, trace_models, trace_nodraw, (int32_t)MEM32(LEVEL_TIME),
                    last_update_ms, (int32_t)MEM32(SV_TIME));   /* [waw-decomp/bro1] 12-01 (E) the times too */
        }
    }
    steps_taken += (unsigned long)steps;
    frames_without += steps == 0;
    frames_several += steps > 1;
    if (++frames % REPORT_FRAMES == 0 || (step_log && frames % 600 == 0))
        fprintf(stderr, "[server] %lu frames: %lu steps of 1/%d s, %lu frames without one, %lu with several, "
                "%lu entities drawn between steps (%lu skeletons); drawn time: %lu frames held, off by %.2f ms "
                "a frame; bones %lu as rigid turns, %lu mixed per float; snapped %lu by the teleport bit, %lu by "
                "distance\n", frames, steps_taken, server_hz, frames_without, frames_several, drawn_count,
                bones_drawn, held_frames, off_count ? off_sum / (double)off_count : 0.0, bones_slerped, bones_mixed,
                snapped_by_bit, snapped_by_distance);   /* [waw-decomp/bro1] 2026-12-01 (S1, S2) the counts too */
    if (frames % REPORT_FRAMES == 0 || (step_log && frames % 600 == 0))
        fprintf(stderr, "[server] %lu frames: %lu physics objects drawn between updates, %lu views moved on to their "
                "exact time (jitter F3, F2)\n", frames, phys_drawn, views_moved_on);  /* [waw-decomp/bro1] 12-01 */
    if (update_snapshot &&  /* [waw-decomp/bro1] 2026-12-07 */
        (frames % REPORT_FRAMES == 0 || (step_log && frames % 600 == 0)))  /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[server] %lu frames: moved models drawn between updates "  /* [waw-decomp/bro1] 2026-12-07 */
                "(BRO_DRAW_UPDATE_SNAPSHOT): %lu poses (trType 0), %lu skeletons\n",  /* [waw-decomp/bro1] 2026-12-07 */
                frames, one_drawn_poses, one_drawn_bones);  /* [waw-decomp/bro1] 2026-12-07 */
    probes_frame_end(multi ? steps : (steps > 0));  /* [waw-decomp/bro1] 2026-12-01 Probes R and W */
    g_esp += 4;                     /* ret: the caller pops the msec */
}
/* SV_RunGameFrame's stand-in: the steps above, with the main loop's stage noted for the [waw-decomp/bro1] 2026-12-07
 * stall watchdog [waw-decomp/bro1] 2026-12-07 */
void bro_sv_run_game_frame(void)                                                    /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "server step: SV_RunGameFrame (G_RunFrame, the scripts)");      /* [waw-decomp/bro1] 2026-12-07 */
    run_game_frame();                                                               /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABEL(BRO_STALL_MAIN,                                                 /* [waw-decomp/bro1] 2026-12-07 */
                    "the game frame (the game's own code, the level's load)");      /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
