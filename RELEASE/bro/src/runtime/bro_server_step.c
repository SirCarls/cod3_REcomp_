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

#include "recomp_types.h"
#include "ngl_log.h"
#include "ngl_scene.h"      /* ngl_call_game */

#define G_RUN_FRAME             0x00274660u /* G_RunFrame(int msec), cdecl */
#define SV_GAME_FRAME_COUNT     0x0093FC28u /* +1 an update, never 0 */
#define SV_IN_GAME_FRAME        0x0095F510u /* 1 while G_RunFrame runs */
#define SV_TIME                 0x0092F094u /* SV_Frame's copy of level.time, for the client game */
#define LEVEL_TIME              0x0098540Cu /* level.time (ms) */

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
    smooth_bones = smooth && env_int("BRO_SERVER_SMOOTH_BONES", 1) != 0;   /* [waw-decomp/bro1] the skeletons too */
    smooth_time = smooth && env_int("BRO_SERVER_SMOOTH_TIME", 1) != 0;     /* [waw-decomp/bro1] (G3) */
    draw_subms = env_int("BRO_DRAW_SUBMS", 1) != 0;
    step_log = env_int("BRO_SERVER_LOG", 0);
    if (server_hz)
        fprintf(stderr, "[server] the game's update in fixed steps of 1/%d s, whatever the frame rate%s "
                "(BRO_SERVER_HZ=0: one update a frame, as the game does)\n", server_hz,
                smooth ? ", moving things drawn between them" : "");
    else
        fprintf(stderr, "[server] one update a frame with the frame's time, as the game does (BRO_SERVER_HZ=0)\n");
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

void bro_modify_msec(void)
{
    int32_t msec = (int32_t)g_ecx;
    const uint32_t fixed = MEM32(MEM32(DVAR_FIXEDTIME) + 0x20);
    const float timescale = MEMF(MEM32(DVAR_TIMESCALE) + 0x1C);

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

/* Scr_RunThreads (0x0030B9E0), cdecl, one float: the frame's seconds (0: the scripts don't run). */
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
    if (server_hz && seconds != 0.0f && env_int("BRO_SERVER_SCRIPTS", 1)) {
        scripts_pending = 1;            /* bro_sv_run_game_frame runs it once a step */
        scripts_seconds = seconds;
    } else {
        run_scripts(seconds, 0);
    }
    g_esp += 4u;
}

/* ---- G1: the steps ---- */

struct kept {
    uint32_t entity, sequence;
    float prev_origin[3], prev_angles[3];   /* before the last step */
    float cur_origin[3], cur_angles[3];     /* after it */
    int have_prev, have_cur, applied;
    float drawn_origin[3], drawn_angles[3];
};
static struct kept kept[ENT_TABLE_SIZE];
static int any_applied;

/* (1) The skeletons too (BRO_SERVER_SMOOTH_BONES, on with BRO_SERVER_SMOOTH): an animated model's bones are one
 * buffer, its skeleton (DObj +0x20, made by DObj_CreateSkeleton 0x00240C00: a 0x30-byte head, then 64 bytes a bone,
 * DObj +0x2F bones), written by the game update (DObj_UpdateSkeletons 0x002DF880, in G_RunFrame) and only read by the
 * drawing. So above the update rate a soldier's limbs moved in 60 Hz steps while his place was drawn between updates.
 * Here each bone's 16 floats are drawn between the last two updates by the same alpha, as the places are, and put back
 * after the frame is drawn. (Call of Duty 3 draws the last update's pose; this goes one step further.) A straight mix
 * of two bone matrices 1/60 s apart turns them by at most a few degrees, so they stay as good as rigid. */
#define SKELETON              0x20u       /* DObj: the skeleton */
#define SKELETON_BONES        0x2Fu       /* DObj: a byte, how many bones */
#define SKELETON_HEAD         0x30u
#define BONE_FLOATS           16u
struct bones {
    uint32_t entity, sequence, skeleton, count, capacity;  /* count: floats */
    float *prev, *cur, *drawn;
    int have_prev, have_cur, applied;
    uint32_t drawn_serial;  /* [waw-decomp/bro1] 2026-11-30 the draw pass it was last drawn between updates in */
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
        return;
    }
    if (b->entity != entity || b->sequence != sequence || b->skeleton != skeleton || b->count != count) {
        b->entity = entity;
        b->sequence = sequence;
        b->skeleton = skeleton;
        b->count = count;
        b->have_prev = b->have_cur = b->applied = 0;
        if (count > b->capacity) {
            float *p = realloc(b->prev, count * sizeof *p), *c = realloc(b->cur, count * sizeof *c),
                  *d = realloc(b->drawn, count * sizeof *d);

            if (p) b->prev = p;
            if (c) b->cur = c;
            if (d) b->drawn = d;
            if (!p || !c || !d)
                return;
            b->capacity = count;
        }
        if (!before)
            return;                 /* nothing from before this update: drawn as it is */
    }
    to = before ? b->prev : b->cur;
    memcpy(to, (const void *)XBOX_PTR(skeleton + SKELETON_HEAD), count * sizeof *to);
    if (before) {
        b->have_prev = 1;
        b->have_cur = 0;
    } else {
        b->have_cur = 1;
    }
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
    for (uint32_t i = 0; i < count; i++) {
        const float d = b->prev[i] + (b->cur[i] - b->prev[i]) * alpha;

        b->drawn[i] = d == d ? d : b->cur[i];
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

void bro_server_step_restore(void)
{
    if (trace_after_draw > 0) {
        fprintf(stderr, "[server] trace after a frame of %d step(s):\n", trace_steps_drawn);
        each_entity(log_model);
        trace_after_draw--;
    }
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
    k->have_cur = 0;
    if (interpolated(entity))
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
    if (interpolated(entity))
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

static void apply_one(uint32_t index, uint32_t entity, uint32_t sequence)
{
    struct kept *k = &kept[index];
    float dist = 0.0f;

    if (k->entity != entity || k->sequence != sequence || !k->have_prev || !k->have_cur || !interpolated(entity))
        return;
    /* drawn only while the server's values are still what the last step left */
    if (!same3(entity + ENT_ORIGIN, k->cur_origin) || !same3(entity + ENT_ANGLES, k->cur_angles))
        return;
    for (int i = 0; i < 3; i++)
        dist += (k->cur_origin[i] - k->prev_origin[i]) * (k->cur_origin[i] - k->prev_origin[i]);
    if (dist > SNAP_DISTANCE * SNAP_DISTANCE)
        return;
    for (int i = 0; i < 3; i++) {
        k->drawn_origin[i] = k->prev_origin[i] + (k->cur_origin[i] - k->prev_origin[i]) * draw_alpha;
        k->drawn_angles[i] = lerp_angle(k->prev_angles[i], k->cur_angles[i], draw_alpha);
    }
    write3(entity + ENT_ORIGIN, k->drawn_origin);
    if (same3(entity + ENT_POS_BASE, k->cur_origin))
        write3(entity + ENT_POS_BASE, k->drawn_origin);
    write3(entity + ENT_ANGLES, k->drawn_angles);
    if (MEM32(entity + ENT_APOS_TYPE) == 1u && same3(entity + ENT_APOS_BASE, k->cur_angles))
        write3(entity + ENT_APOS_BASE, k->drawn_angles);
    apply_bones(index, entity, draw_alpha);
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

static void run_step(int msec, int first)
{
    const uint32_t count = MEM32(SV_GAME_FRAME_COUNT) + 1u;

    if (first)
        MEM32(SV_GAME_FRAME_COUNT) = count ? count : 1u;
    MEM32(SV_IN_GAME_FRAME) = 1;
    ngl_call_game(G_RUN_FRAME, 1, (uint32_t)msec);
    MEM32(SV_IN_GAME_FRAME) = 0;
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

static void run_update(int msec, int first)
{
    if (smooth)
        each_entity(keep_before_step);
    set_frame_globals(msec);
    if (scripts_pending)
        run_scripts((float)msec / 1000.0f, 1);
    run_step(msec, first);
    if (smooth)
        each_entity(keep_after_step);
    last_update_ms = msec;
}

/* SV_RunGameFrame (0x002F2E40), cdecl, one int on the stack: the frame's msec. */
void bro_sv_run_game_frame(void)
{
    static int due_ms, step_index, have_draw_total;
    static int64_t frames_ms;
    static double last_draw_total;
    static unsigned long frames, steps_taken, frames_without, frames_several;
    const int msec = (int)MEM32(g_esp + 4);
    const uint32_t saved_msec = MEM32(FRAME_MSEC);
    const float saved_seconds = MEMF(FRAME_SECONDS), saved_rate = MEMF(FRAME_RATE);
    int steps = 0, step_ms = 0, update_ms = 0;

    read_settings();
    if (multi < 0)
        multi = env_int("BRO_SERVER_MULTI", 1) != 0;   /* [waw-decomp/bro1] on since (L) (note_drawn) */
    bro_server_step_restore();      /* the server's own values before anything of the game runs */
    recorded_frame = MEM32(FRAME_COUNT);
    recorded_seconds = saved_seconds;

    if (server_hz == 0 || msec <= 0) {
        if (scripts_pending) {
            scripts_pending = 0;
            run_scripts(scripts_seconds, 1);
        }
        run_step(msec, 1);          /* off, or paused (0 ms): as the game does */
        g_esp += 4;
        return;
    }
    due_ms += msec;
    /* The steps due this frame (they end where 1/hz of a second does on the game's millisecond clock: 16, 17, 17 at
     * 60), each its own G_RunFrame, so the game updates at the rate at any frame rate, below it too (two at 30 fps).
     * Two G_RunFrames in a drawn frame once left the soldiers' bodies out of the picture (runs f12-troina_30, every
     * frame at 30 fps): the drawn marks are kept between them now (note_drawn, runs l18-troina_multi30/50).
     * BRO_SERVER_MULTI=0: the steps due run as ONE G_RunFrame of their whole time (at or below the rate the game then
     * updates once a frame with the frame's time, as it always did). */
    for (;;) {
        step_ms = (int)(((int64_t)(step_index + 1) * 1000) / server_hz - ((int64_t)step_index * 1000) / server_hz);
        if (steps >= MOST_STEPS || 4 * due_ms < 3 * step_ms)
            break;
        due_ms -= step_ms;
        update_ms += step_ms;
        step_index = (step_index + 1) % server_hz;
        steps++;
        if (multi) {
            each_entity(steps == 1 ? note_drawn : keep_drawn);
            run_update(step_ms, steps == 1);
            update_ms = 0;
        }
    }
    if (update_ms)
        run_update(update_ms, 1);
    scripts_pending = 0;            /* a frame without a step: no script frame either */
    if (steps == MOST_STEPS && due_ms > step_ms)
        due_ms = 0;                 /* past the cap: dropped, as Com_ModifyMsec drops a long frame */

    /* the frame's globals back for the client and the drawing; the drawing's time with the sub-ms part (C5) */
    MEM32(FRAME_MSEC) = saved_msec;
    MEMF(FRAME_RATE) = saved_rate;
    MEMF(FRAME_SECONDS) = saved_seconds;
    {
        const double frac = sub_ms_fraction();
        const double total = (double)(frames_ms + msec) + frac;

        if (draw_subms && have_draw_total) {
            double seconds = (total - last_draw_total) / 1000.0;

            MEMF(FRAME_SECONDS) = (float)(seconds > 0.0 ? seconds : 0.0);
        }
        frames_ms += msec;
        last_draw_total = total;
        have_draw_total = 1;

        if (smooth) {
            /* drawn between updates only when frames are shorter than three quarters of one (above the rate); at or
             * below it each frame shows its own update, as the game does (no delay) */
            double alpha = 4 * msec >= 3 * last_update_ms ? 1.0 : ((double)due_ms + frac) / (double)last_update_ms;

            draw_alpha = (float)(alpha < 0.0 ? 0.0 : alpha > 1.0 ? 1.0 : alpha);
            draw_serial++;
            each_entity(apply_one);
            /* (G3) the things that move by a trajectory (scripted movers, doors, rockets) are placed by the client
             * game at its own time, SV_Frame's copy of the level time from before this frame's update: above the rate
             * it stood still between updates, so they moved in 60 Hz steps. Between updates it goes on with the
             * clock, by the same alpha, never back (BRO_SERVER_SMOOTH_TIME=0: as the game does). */
            if (smooth_time && draw_alpha < 1.0f) {
                static int32_t last_drawn_time;
                const int32_t level = (int32_t)MEM32(LEVEL_TIME), before = level - last_update_ms;
                int32_t drawn = before + (int32_t)((float)last_update_ms * draw_alpha);

                if (drawn - last_drawn_time < 0 && last_drawn_time - drawn < 1000)
                    drawn = last_drawn_time;
                if (drawn > level)
                    drawn = level;
                MEM32(SV_TIME) = (uint32_t)drawn;
                last_drawn_time = drawn;
            }
        }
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
                    "flagged not drawn %u\n", now, MEM32(FRAME_COUNT), msec, steps, due_ms, draw_alpha,
                    trace_models, trace_nodraw);
        }
    }
    steps_taken += (unsigned long)steps;
    frames_without += steps == 0;
    frames_several += steps > 1;
    if (++frames % REPORT_FRAMES == 0 || (step_log && frames % 600 == 0))
        fprintf(stderr, "[server] %lu frames: %lu steps of 1/%d s, %lu frames without one, %lu with several, "
                "%lu entities drawn between steps (%lu skeletons)\n", frames, steps_taken, server_hz,
                frames_without, frames_several, drawn_count, bones_drawn);
    g_esp += 4;                     /* ret: the caller pops the msec */
}
