/* Big Red One: a mounted gun aims, places the eye and poses its barrel every drawn frame, not only in 60 Hz steps.
 *
 * [waw-decomp/bro1-native1] 2026-12-07, the owner's complaint: on a mounted MG, mouse aiming looks like 60 fps although
 * the game draws at 144 and more. Paper: proof/TURRET-VIEW-RATE.md section 2 (data path) and section 5 (this file).
 *
 * Why. The drawn view angles are the client game's own prediction, rebuilt every frame: CG_PredictPlayerState
 * 0x0028ACC0 copies the server's player state into 0x00972550 (0x148 dwords) and calls PM_UpdateViewAngles 0x002E5530,
 * which sets the angles (0x009725EC) from the newest usercmd + delta_angles. Everything a mounted gun adds to that runs
 * only in G_RunFrame steps (60 a second, bro_server_step.c): G_RunFrame 0x00274660 -> ClientEndFrame ->
 * Player_UpdateTurretUse 0x00272360 -> Turret_UpdatePlayerFire 0x00271B60 ->
 *   Turret_ClampPlayerViewAngles 0x0026CE50: the gun's aim = the view (client +0x9C) - the turret's angles (+0x150),
 *     wrapped to [-180, 180], clamped to the arc (turretInfo = turret +0x24C: minimums at +0x2C, maximums at +0x34),
 *     then turned at most 300 deg/s (0x0083ED04) x the step's seconds (0x008DDAA0) from the gun's angles (+0x90/+0x94);
 *     if either clamp bit, SetClientViewAngle 0x0024EBF0 puts the view on the gun; then Turret_UpdateTurnFxAndBones
 *     0x00288DF0 (dl = 1) poses the gun's bones from +0x90/+0x94;
 *   Turret_PlacePlayerBehind 0x00258A70: the eye = the turret's origin (+0x140) - 34.0 (0x00830660) x the forward
 *     vector of (turret angles + gun angles) (FastSinCos 0x000110F0), z kept.
 * So above 60 fps the view turned every frame while the eye and the barrel in front of it moved once a step: the gun
 * wobbled against the view 60 times a second, and a view turned past the arc or faster than 300 deg/s was drawn past
 * the gun until the next step pulled it back.
 *
 * What (BRO_TURRET_VIEW, on by default since 2026-12-15; "0": the game's code alone, for A/B runs):
 *  (A-draw)+(B) after CG_PredictPlayerState has built this frame's view, while the player is on a turret (the ps
 *     field the server sets, ps +0x464 = 0x009729B4 nonzero, and ps +0x468 = 0x009729B8 the handle of an entity of
 *     type 0xA, the type G_RunFrame poses turrets for), the gun's aim for this frame is worked out exactly as
 *     Turret_ClampPlayerViewAngles does, from the predicted view and the gun's angles the last step left, with the
 *     turn budget 300 deg/s x the real time since that step (the drawn frames' seconds, 0x008DDAA0 after the steps,
 *     counted from the start of the frame that ran it, at most one step's seconds). If it clamps, the predicted
 *     angles are put on the gun (as SetClientViewAngle would at the next step); the predicted origin's x and y get
 *     Turret_PlacePlayerBehind's place for that aim (the same float steps and FastSinCos, so on a frame with no turn
 *     since the step it is the server's place bit for bit), z kept.
 *     Nothing of this reaches the server: the usercmd angles come from the input, not from these; the predicted state
 *     is rebuilt from the server's every frame. Still, before the next CG_PredictPlayerState runs, every value written
 *     here that is still as written is put back, so even a frame that skipped the rebuild starts from the game's own
 *     values.
 *  (C) BRO_TURRET_VIEW_BONES=1 (with BRO_TURRET_VIEW=1; off by default: UNSETTLED, section 5.5): the barrel posed for
 *     the drawn aim. In each step, G_RunFrame rebuilds the gun's skeleton (DObj_UpdateSkeletons 0x002DF880) and
 *     0x00288DF0 rotates four tags on it (G_DObjSetBoneRotation 0x002DE420, tags hashed into 0x0098F1E0, DC, D8, D4):
 *     the first two by (pitch, yaw, 0), the third by (0, yaw, 0), the fourth by (pitch, 0, 0). Whether that rotation is
 *     absolute or on top of the bone's pose isn't settled on paper, so nothing here depends on it: the skeleton is kept
 *     as it was before the step's first posing ("base") and after it ("step"), and the draw puts the base back and
 *     replays the same posing calls with the drawn aim in place of the player's clamp call's angles. No turn sound, no
 *     effects, no turn state (those are 0x00288DF0's other half, which isn't called). The step's pose goes back at the
 *     start of the next G_RunFrame (if the skeleton is still as drawn), before anything of the step reads it. The first
 *     records are checked: replaying the step's own angles must give the step's pose byte for byte, else (C) turns off
 *     with a log line.
 *  (A-server), the per-usercmd arc clamp through delta_angles, is left out: it would change what the server keeps.
 *
 * BRO_TURRET_VIEW_STEP_FRAME=0: the frame that ran the step doesn't count toward the budget (right if that step already
 * used this frame's usercmd; UNSETTLED, the trace's step frames settle it: section 5.6).
 * BRO_TURRET_TRACE=1: while on a turret, a stderr line a frame with the game's values (the ones TURRET-VIEW-RATE.md
 * 2.4 asks for) and, with the fix on, the drawn ones; and a line a second with how often 0x00288DF0 ran.
 *
 * Frame rate: nothing counts frames. The budget is seconds x 300 deg/s, the eye and bones are functions of the aim, and
 * at or below the step rate every frame runs a step, so the drawn values are the step's (section 5.3 works it at 20
 * and 144 fps). Split screen: Big Red One's campaign has one local player; the predicted state 0x00972550 is that
 * player's (section 5.4). Plain C, no system calls: Linux and Windows alike. No outside code; names from
 * dev/bro-decomp/bro_sp/names.tsv (the CoD2-BRO native loader's symbol table), facts from the generated C of default.xbe
 * (lift9s/gen: recomp_0045.c 0x0026CE50, 0x00258A70, 0x00274660; recomp_0047.c 0x00288DF0, 0x0028ACC0, 0x002880A0). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "ngl_scene.h"          /* ngl_call_game_args */
#include "bro_chop_native.h"    /* bro_native_fast_sin_cos: FastSinCos 0x000110F0 bit for bit */
#include "bro_native_rows.h"

void sub_00274660_lifted(void);     /* G_RunFrame */
void sub_00288DF0_lifted(void);     /* Turret_UpdateTurnFxAndBones */
void sub_0028ACC0_lifted(void);     /* CG_PredictPlayerState */

/* ---- the game's data, by guest address ---------------------------------------------------------------------------- */

#define PS_ORIGIN               0x00972550u /* the predicted player state (ps +0 = origin, as gclient +0) */
#define PS_ANGLES               0x009725ECu /* ps +0x9C: view angles (pitch, yaw, roll) */
#define PS_TURRET_USE           0x009729B4u /* ps +0x464: 1 aiming, 2 firing (Turret_FireForUser), 0 off the gun */
#define PS_PM_FLAGS             0x00972610u /* ps +0xC0 */
#define REFDEF_ANGLES           0x00972BF0u /* the camera's angles (cg.refdefViewAngles) */
#define PS_TURRET_HANDLE        0x009729B8u /* ps +0x468: the turret's handle (turret +0x224) */
#if defined(BRO_MP)         /* [bro1-native1] 2026-12-15 multiplayer's player state has 0x14 bytes more before these two
                             * (11269 paired functions compared; the fields of the entity and the gun are the same) */
#define CLIENT_TURRET_USE       0x478u
#define CLIENT_TURRET_HANDLE    0x47Cu
#else
#define CLIENT_TURRET_USE       0x464u
#define CLIENT_TURRET_HANDLE    0x468u
#endif

#define FRAME_COUNT             0x008DDA98u /* +1 a Com_Frame */
#define FRAME_SECONDS           0x008DDAA0u /* in a step: the step's seconds; at drawing: the frame's real seconds */

#define ENT_TABLE               0x0097A968u /* 8 bytes an entry: the entity, its handle's sequence */
#define ENT_TABLE_SIZE          0x540u
#define CG_PLAYER               0x0095F534u /* -> +4: the player's entity */
#define ENT_TYPE                0x0u        /* byte */
#define ENT_TYPE_TURRET         0xAu        /* G_RunFrame 0x0027478A: type 10 gets 0x00288DF0 */
#define ENT_POS_TYPE            0x14u       /* pos.trType */
#define ENT_ORIGIN              0x140u      /* r.currentOrigin */
#define ENT_ANGLES              0x150u      /* r.currentAngles */
#define ENT_OWNER_HANDLE        0x1A0u      /* a turret's user */
#define ENT_HANDLE              0x224u      /* the entity's own handle */
#define ENT_DOBJ                0x22Cu
#define ENT_CLIENT              0x23Cu
#define ENT_IS_CLIENT           0x297u      /* byte: 1 for a player (Player_UpdateTurretUse's test) */
#define ENT_HEALTH              0x350u
#define TURRET_GUN_ANGLES       0x90u       /* pitch, yaw (+0x98 roll = 0) */
#define TURRET_INFO             0x24Cu
#define INFO_ARC_MIN            0x2Cu       /* pitch, yaw */
#define INFO_ARC_MAX            0x34u

#define TURN_RATE               0x0083ED04u /* 300.0 deg/s */
#define EYE_BEHIND              0x00830660u /* 34.0 */
#define DEGREES_TO_RADIANS      0x0083EDD8u
#define HALF_TURN               0x0083EB60u /* 180.0 */
#define MINUS_HALF_TURN         0x0083EBD0u /* -180.0 */
#define FULL_TURN               0x0083EBCCu /* 360.0f */
#define FULL_TURN_DOUBLE        0x0083ED40u /* 360.0 (the fmod's divisor) */

#define DOBJ_SKELETON           0x20u
#define DOBJ_BONE_COUNT         0x2Fu       /* byte */
#define SKELETON_HEAD           0x30u
#define BONE_BYTES              64u
#define GUN_TAG_READY           0x0098F1E4u /* bits 1, 2, 4, 8: the four hashes below made */
#define GUN_TAG_AIM_BOTH_1      0x0098F1E0u /* rotated by (pitch, yaw, 0) */
#define GUN_TAG_AIM_BOTH_2      0x0098F1DCu /* rotated by (pitch, yaw, 0) */
#define GUN_TAG_YAW             0x0098F1D8u /* rotated by (0, yaw, 0) */
#define GUN_TAG_PITCH           0x0098F1D4u /* rotated by (pitch, 0, 0) */
#define GUN_BONE_OFFSET         0x0082EEC0u /* the offset vector 0x00288DF0 passes (0, 0, 0) */
#define DOBJ_GET_TAG_INDEX      0x0023AEA0u /* eax = DObj, esi = tag hash -> eax = bone index or < 0 */
#define G_DOBJ_SET_BONE_ROTATION 0x002DE420u /* cdecl (entity, offset, angles, bone, 0) */

/* ---- settings ---------------------------------------------------------------------------------------------------- */

static struct {
    int read, view, bones, trace;
    int gun;                        /* (D) the gun's angles drawn for the linked camera (default 1 with view) */
    int count_step_frame;           /* the step frame's own time counts toward the turn budget (default 1) */
} setting;

static int env_on(const char *name)
{
    const char *value = getenv(name);

    return value && value[0] == '1';
}

static void read_settings(void)
{
    if (setting.read)
        return;
    setting.read = 1;
    {
        /* [bro1-native1] 2026-12-15 on by default: proven mounted at 20/30/60/144/uncapped on Linux and Wine (ntm11,
         * wtm11: the player's clamp 60 a second at every cap, the drawn view held at the arc). "0" = the game alone. */
        const char *value = getenv("BRO_TURRET_VIEW");

        setting.view = !(value && value[0] == '0');
    }
    setting.bones = setting.view && env_on("BRO_TURRET_VIEW_BONES");
    {
        const char *value = getenv("BRO_TURRET_VIEW_GUN");

        setting.gun = setting.view && !(value && value[0] == '0');
    }
    setting.trace = env_on("BRO_TURRET_TRACE");
    {
        const char *value = getenv("BRO_TURRET_VIEW_STEP_FRAME");

        setting.count_step_frame = !(value && value[0] == '0');
    }
    if (setting.view || setting.trace)
        fprintf(stderr, "[turret] mounted gun drawn per frame: view and eye %s, gun angles for the camera %s, barrel %s, "
                "trace %s\n", setting.view ? "on" : "off", setting.gun ? "on" : "off", setting.bones ? "on" : "off",
                setting.trace ? "on" : "off");
}

/* ---- the guest's registers around native calls into the game -------------------------------------------------- */

struct guest_registers {
    uint32_t eax_, ecx_, edx_, ebx_, esi_, edi_, ebp_, seh_ebp, eflags;
    int df, fp_top;
    double fp_stack[8];
    RecompXmm xmm[8];
};

static void save_registers(struct guest_registers *r)
{
    r->eax_ = g_eax; r->ecx_ = g_ecx; r->edx_ = g_edx; r->ebx_ = g_ebx;
    r->esi_ = g_esi; r->edi_ = g_edi; r->ebp_ = g_ebp; r->seh_ebp = g_seh_ebp;
    r->eflags = g_eflags; r->df = g_df; r->fp_top = g_fp_top;
    memcpy(r->fp_stack, g_fp_stack, sizeof r->fp_stack);
    r->xmm[0] = g_xmm0; r->xmm[1] = g_xmm1; r->xmm[2] = g_xmm2; r->xmm[3] = g_xmm3;
    r->xmm[4] = g_xmm4; r->xmm[5] = g_xmm5; r->xmm[6] = g_xmm6; r->xmm[7] = g_xmm7;
}

/* Everything back as the game's own code left it: the caller of the wrapped function may keep values in any register
 * the wrapped function doesn't write (link-time code generation), and the game calls made here write others. */
static void restore_registers(const struct guest_registers *r)
{
    g_eax = r->eax_; g_ecx = r->ecx_; g_edx = r->edx_; g_ebx = r->ebx_;
    g_esi = r->esi_; g_edi = r->edi_; g_ebp = r->ebp_; g_seh_ebp = r->seh_ebp;
    g_eflags = r->eflags; g_df = r->df; g_fp_top = r->fp_top;
    memcpy(g_fp_stack, r->fp_stack, sizeof r->fp_stack);
    g_xmm0 = r->xmm[0]; g_xmm1 = r->xmm[1]; g_xmm2 = r->xmm[2]; g_xmm3 = r->xmm[3];
    g_xmm4 = r->xmm[4]; g_xmm5 = r->xmm[5]; g_xmm6 = r->xmm[6]; g_xmm7 = r->xmm[7];
}

/* ---- entities ---------------------------------------------------------------------------------------------------- */

static uint32_t entity_from_handle(uint32_t handle)
{
    const uint32_t index = handle & 0xFFFu;

    if (index >= ENT_TABLE_SIZE || (handle >> 12) != MEM32(ENT_TABLE + 4u + index * 8u))
        return 0;
    return MEM32(ENT_TABLE + index * 8u);
}

static uint32_t local_player_client(void)
{
    const uint32_t cg_player = MEM32(CG_PLAYER);
    const uint32_t player = cg_player ? MEM32(cg_player + 4u) : 0;

    return player ? MEM32(player + ENT_CLIENT) : 0;
}

/* The turret the local player is on, by the predicted state (what this frame draws), or 0. */
static uint32_t mounted_turret(void)
{
    uint32_t turret;

    if (!MEM32(PS_TURRET_USE))
        return 0;
    turret = entity_from_handle(MEM32(PS_TURRET_HANDLE));
    if (!turret || MEM8(turret + ENT_TYPE) != ENT_TYPE_TURRET || !MEM32(turret + TURRET_INFO))
        return 0;
    return turret;
}

/* The server's own test: this turret is the one the local player's client is on. */
static int is_local_players_turret(uint32_t turret)
{
    const uint32_t client = local_player_client();

    return client && MEM32(client + CLIENT_TURRET_USE) && MEM32(client + CLIENT_TURRET_HANDLE) == MEM32(turret + ENT_HANDLE);
}

/* 0x00288DF0 with dl = 0 (G_RunFrame's skeleton pass) returns before posing when a living player uses the turret
 * (0x00288DF8..0x00288E36: the user's +0x297 == 1 and +0x350 > 0); the player's clamp then poses it (dl = 1). */
static int posing_call(uint32_t turret, int from_player_clamp)
{
    uint32_t user;

    if (from_player_clamp)
        return 1;
    user = entity_from_handle(MEM32(turret + ENT_OWNER_HANDLE));
    return !(user && MEM8(user + ENT_IS_CLIENT) == 1 && (int32_t)MEM32(user + ENT_HEALTH) > 0);
}

/* ---- the game's angle math (Turret_ClampPlayerViewAngles 0x0026CE50, its loop at 0x0026CEC0) ------------------- */

/* fld a; fsub b (x87 at the game's precision control); fmod by 360.0 (0x0033ACDA); fstp float; then > 180: - 360,
 * then -180 > it: + 360. */
static float wrapped_difference(float a, float b)
{
    float d = (float)fmod(RECOMP_FP_PC((double)a - (double)b), MEMD(FULL_TURN_DOUBLE));

    if (d > MEMF(HALF_TURN))
        d -= MEMF(FULL_TURN);
    if (MEMF(MINUS_HALF_TURN) > d)
        d += MEMF(FULL_TURN);
    return d;
}

/* The gun's aim for the view, from gun_from with a turn of at most 300 deg/s x seconds: the arc clamp, then the turn
 * clamp, as the game's loop does them. Returns 1 when either clamped (the game then calls SetClientViewAngle). */
static int turret_aim(uint32_t turret, const float view[2], const float gun_from[2], float seconds, float aim_out[2])
{
    const uint32_t info = MEM32(turret + TURRET_INFO);
    const float most_turn = seconds * MEMF(TURN_RATE);      /* mulss, as 0x0026CE8B */
    int clamped = 0;

    for (uint32_t i = 0; i < 2; i++) {
        float aim = wrapped_difference(view[i], MEMF(turret + ENT_ANGLES + 4u * i));
        float turn;

        if (aim > MEMF(info + INFO_ARC_MAX + 4u * i)) {
            aim = MEMF(info + INFO_ARC_MAX + 4u * i);
            clamped = 1;
        } else if (MEMF(info + INFO_ARC_MIN + 4u * i) > aim) {
            aim = MEMF(info + INFO_ARC_MIN + 4u * i);
            clamped = 1;
        }
        turn = wrapped_difference(aim, gun_from[i]);
        if (fabsf(turn) > most_turn) {
            clamped = 1;
            aim = turn > 0.0f ? gun_from[i] + most_turn : gun_from[i] - most_turn;
        }
        aim_out[i] = aim;
    }
    return clamped;
}

/* Turret_PlacePlayerBehind 0x00258A70's x and y for the gun angles: origin - 34 x (cos p cos y, cos p sin y), in the
 * game's order of float steps (movss/mulss/subss; the build has -ffp-contract=off). */
static void eye_place(uint32_t turret, const float gun[2], float xy_out[2])
{
    const float to_radians = MEMF(DEGREES_TO_RADIANS), behind = MEMF(EYE_BEHIND);
    const float yaw = (MEMF(turret + ENT_ANGLES + 4u) + gun[1]) * to_radians;
    const float pitch = (MEMF(turret + ENT_ANGLES) + gun[0]) * to_radians;
    float yaw_sc[2], pitch_sc[2];   /* [0] sine, [1] cosine */
    float forward_x, forward_y;

    bro_native_fast_sin_cos(yaw, yaw_sc);
    bro_native_fast_sin_cos(pitch, pitch_sc);
    forward_x = pitch_sc[1] * yaw_sc[1];
    forward_y = pitch_sc[1] * yaw_sc[0];
    forward_x = forward_x * behind;
    forward_y = forward_y * behind;
    xy_out[0] = MEMF(turret + ENT_ORIGIN) - forward_x;
    xy_out[1] = MEMF(turret + ENT_ORIGIN + 4u) - forward_y;
}

/* ---- what the steps leave (Turret_UpdateTurnFxAndBones 0x00288DF0 and G_RunFrame 0x00274660) --------------------- */

static struct {
    uint32_t turret;
    float seconds;                  /* the step's 0x008DDAA0: what its turn budget was */
    unsigned serial;                /* +1 each time the player's clamp posed the local turret */
} last_step;

static unsigned run_frame_serial;   /* +1 a G_RunFrame */
/* [waw-decomp/bro1-native1] 12-08 attached-at-draw (ALIGN-CLOCKS.md, attachments table): the mounted turret's origin as
 * the last step left it. Between steps bro_server_step.c draws a turret on a moving parent (G_GeneralLink 0x002E6490
 * makes a linked entity TR_INTERPOLATE, so it is drawn between the last two steps) at its drawn origin, while the
 * player's z (Turret_PlacePlayerBehind keeps it) is the step's. The eye follows the gun's drawn place by the turret's
 * drawn - step offset; on a turret that doesn't move it is 0 and nothing changes. */
static struct {
    uint32_t turret;
    float origin[3];
} step_place;
static unsigned long eye_z_moved;   /* drawn frames whose eye height followed a moving turret, and the most it moved */
static float eye_z_most;
static unsigned steps_since_draw;
static unsigned long pose_calls, pose_calls_from_clamp, pose_calls_from_run_frame;

/* (C) the gun's skeleton around the step's posing calls */
#define MOST_POSING_CALLS 4
#define VERIFY_RECORDS    32
static struct {
    uint32_t turret, dobj, skeleton, bytes;
    unsigned serial;                /* the G_RunFrame it was recorded in */
    int calls, from_clamp[MOST_POSING_CALLS];
    float angles[MOST_POSING_CALLS][2];
    uint8_t *base, *step, *drawn;
    uint32_t capacity;
    int have_base, have_step, applied, verified_records, broken;
    unsigned verified_serial;      /* the record last checked (once a record) */
} pose;

static int skeleton_of(uint32_t turret, uint32_t *dobj, uint32_t *skeleton, uint32_t *bytes)
{
    *dobj = MEM32(turret + ENT_DOBJ);
    *skeleton = *dobj ? MEM32(*dobj + DOBJ_SKELETON) : 0;
    *bytes = *skeleton ? SKELETON_HEAD + MEM8(*dobj + DOBJ_BONE_COUNT) * BONE_BYTES : 0;
    return *skeleton && *bytes > SKELETON_HEAD;
}

static int same_skeleton(void)
{
    uint32_t dobj, skeleton, bytes;

    return pose.turret && skeleton_of(pose.turret, &dobj, &skeleton, &bytes) && dobj == pose.dobj &&
           skeleton == pose.skeleton && bytes == pose.bytes;
}

static uint8_t *live_skeleton(void)
{
    return (uint8_t *)XBOX_PTR(pose.skeleton);
}

static void record_before_posing(uint32_t turret, int from_clamp)
{
    uint32_t dobj, skeleton, bytes;

    if (pose.broken || !skeleton_of(turret, &dobj, &skeleton, &bytes))
        return;
    if (pose.serial != run_frame_serial || pose.turret != turret || pose.dobj != dobj || pose.skeleton != skeleton ||
        pose.bytes != bytes || !pose.have_base) {
        if (bytes > pose.capacity) {    /* grows once per bigger gun; nothing allocated per frame */
            uint8_t *b = realloc(pose.base, bytes), *s = realloc(pose.step, bytes), *d = realloc(pose.drawn, bytes);

            if (b) pose.base = b;
            if (s) pose.step = s;
            if (d) pose.drawn = d;
            if (!b || !s || !d) {
                pose.have_base = pose.have_step = 0;
                return;
            }
            pose.capacity = bytes;
        }
        pose.turret = turret;
        pose.dobj = dobj;
        pose.skeleton = skeleton;
        pose.bytes = bytes;
        pose.serial = run_frame_serial;
        pose.calls = 0;
        pose.have_step = 0;
        pose.applied = 0;
        memcpy(pose.base, live_skeleton(), bytes);
        pose.have_base = 1;
    }
    if (pose.calls >= MOST_POSING_CALLS) {
        pose.have_base = 0;             /* more than the game ever makes in a step: not drawn per frame */
        return;
    }
    pose.from_clamp[pose.calls] = from_clamp;
    pose.angles[pose.calls][0] = MEMF(turret + TURRET_GUN_ANGLES);
    pose.angles[pose.calls][1] = MEMF(turret + TURRET_GUN_ANGLES + 4u);
    pose.calls++;
}

static void record_after_posing(uint32_t turret)
{
    if (!pose.have_base || pose.turret != turret || !same_skeleton())
        return;
    memcpy(pose.step, live_skeleton(), pose.bytes);
    pose.have_step = 1;
}

/* (D) [waw-decomp/bro1-native1] 2026-12-08, VEHICLE-STEP.md 3.5 (finding 3): on a mounted gun the camera is not the
 * predicted view. CG_CalcLinkedViewOrigin 0x00286340 (when ps pm_flags 0x972610 has 0x2000/0x4000, which turret_use
 * 0x0025C3D0 sets) writes the refdef angles 0x00972BF0 = the gun's drawn apos (BG_EvaluateTrajectory on +0x38) + the
 * gun's gunAngles +0x90/+0x94, and the refdef origin 0x00972BB0 = the gun's tag 0x00838A54 (G_DObjGetWorldTagMatrix
 * 0x002E3780, on the skeleton (C) poses), every frame; nothing later puts the predicted angles back. gunAngles is
 * written only by Turret_ClampPlayerViewAngles in a step, so the camera turned at 60 Hz whatever (A-draw) did. So
 * during the draw the gun's +0x90/+0x94 hold this frame's aim (the same value (A) clamps the view to and (C) poses the
 * barrel with); the step's values go back before the next G_RunFrame and before the next prediction reads them, only
 * where still as written. Nothing of it reaches the server (its step reads the put-back values). At or below the step
 * rate the budget is a whole step, the aim is the step's own and nothing changes. BRO_TURRET_VIEW_GUN=0: off (A/B). */
static struct {
    int written;
    uint32_t turret;
    float old_angles[2], new_angles[2];
} drawn_gun;

static void put_back_gun(void)
{
    if (!drawn_gun.written)
        return;
    drawn_gun.written = 0;
    for (uint32_t i = 0; i < 2; i++)
        if (MEMF(drawn_gun.turret + TURRET_GUN_ANGLES + 4u * i) == drawn_gun.new_angles[i])
            MEMF(drawn_gun.turret + TURRET_GUN_ANGLES + 4u * i) = drawn_gun.old_angles[i];
}

/* The step's pose back where the draw changed it (only if still as drawn). */
static void put_back_step_pose(void)
{
    if (!pose.applied)
        return;
    pose.applied = 0;
    if (same_skeleton() && pose.have_step && !memcmp(live_skeleton(), pose.drawn, pose.bytes))
        memcpy(live_skeleton(), pose.step, pose.bytes);
}

/* G_RunFrame 0x00274660 (cdecl, int msec): counts the steps and puts the step's gun pose back before it runs. */
void bro_turret_g_run_frame(void)
{
    read_settings();
    run_frame_serial++;
    steps_since_draw++;
    put_back_gun();
    put_back_step_pose();
    sub_00274660_lifted();
    {   /* the step's own turret place, before anything draws between steps (bro_server_step.c applies after the steps) */
        const uint32_t turret = mounted_turret();

        step_place.turret = turret;
        for (uint32_t i = 0; turret && i < 3; i++)
            step_place.origin[i] = MEMF(turret + ENT_ORIGIN + 4u * i);
    }
}

/* [bro1-native1] 2026-12-15 BRO_TURRET_TRACE: each turret in the level once, so a test can find one the player can use:
 * where it is, its user, Turret_IsUsableBy 0x00258A10's first test (turretInfo +3 & 0x10) and how far the player is. */
static void list_turret_once(uint32_t turret)
{
    static uint32_t seen[32];
    static int seen_count;
    uint32_t player, info;
    float dx = 0, dy = 0, dz = 0;

    for (int i = 0; i < seen_count; i++)
        if (seen[i] == turret)
            return;
    if (seen_count == 32)
        return;
    seen[seen_count++] = turret;
    player = MEM32(CG_PLAYER) ? MEM32(MEM32(CG_PLAYER) + 4u) : 0;
    info = MEM32(turret + TURRET_INFO);
    if (player) {
        dx = MEMF(turret + ENT_ORIGIN) - MEMF(player + ENT_ORIGIN);
        dy = MEMF(turret + ENT_ORIGIN + 4u) - MEMF(player + ENT_ORIGIN + 4u);
        dz = MEMF(turret + ENT_ORIGIN + 8u) - MEMF(player + ENT_ORIGIN + 8u);
    }
    fprintf(stderr, "[turret] in level: 0x%08X at %.0f %.0f %.0f, user handle 0x%X, usable flag %u, from the player %.0f %.0f %.0f\n",
            turret, MEMF(turret + ENT_ORIGIN), MEMF(turret + ENT_ORIGIN + 4u), MEMF(turret + ENT_ORIGIN + 8u),
            MEM32(turret + ENT_OWNER_HANDLE), info ? (MEM8(info + 3u) & 0x10u) != 0 : 0u, dx, dy, dz);
}

/* [bro1-native1] 2026-12-15 BRO_TEST_MOUNT=SECONDS (test runs only, unset by default): after that much game time
 * the player mounts the nearest free usable turret within 1000 units, the way the level scripts' UseBy does it
 * (GScr_UseBy 0x002FF320: the turret's use function from the table at 0x008DA840 by turret +0x33C, called with
 * (turret, player, player); for a misc_turret that is turret_use 0x0025C3D0). Everything after it is the game's own
 * mounted-gun path, so a run can test that path at every frame cap without walking to a gun. Runs inside G_RunFrame's
 * pass over the turrets, where the script's UseBy also runs. Game time is the sum of the steps' seconds. */
#define TURRET_USE_INDEX        0x33Cu
#define ENT_USE_TABLE           0x008DA840u

static void test_mount_step(uint32_t turret)
{
    static int state = -1;                  /* -1 unread, 0 off or done, 1 waiting */
    static double wait_seconds, game_seconds;
    static uint32_t clock_turret, best;
    static float best_distance;
    uint32_t player, fn, arguments[3];
    float d[3], distance;

    if (state < 0) {
        const char *s = getenv("BRO_TEST_MOUNT");
        wait_seconds = s ? atof(s) : 0.0;
        state = wait_seconds > 0.0 ? 1 : 0;
    }
    if (state != 1)
        return;
    player = MEM32(CG_PLAYER) ? MEM32(MEM32(CG_PLAYER) + 4u) : 0;
    if (!player)
        return;
    if (!clock_turret)
        clock_turret = turret;
    if (MEM32(turret + TURRET_INFO) && (MEM8(MEM32(turret + TURRET_INFO) + 3u) & 0x10u) && !MEM32(turret + ENT_OWNER_HANDLE)) {
        for (int i = 0; i < 3; i++)
            d[i] = MEMF(turret + ENT_ORIGIN + 4u * i) - MEMF(player + ENT_ORIGIN + 4u * i);
        distance = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (distance < 1000.0f && (!best || distance < best_distance)) {
            best = turret;
            best_distance = distance;
        }
    }
    if (turret != clock_turret)
        return;
    game_seconds += MEMF(FRAME_SECONDS);
    if (game_seconds < wait_seconds || !best)
        return;
    state = 0;
    fn = MEM32(ENT_USE_TABLE + 4u * MEM32(best + TURRET_USE_INDEX));
    fprintf(stderr, "[turret] BRO_TEST_MOUNT: at %.1f s game time the player uses turret 0x%08X (%.0f units away) "
            "through 0x%08X\n", game_seconds, best, best_distance, fn);
    if (!fn)
        return;
    arguments[0] = best;
    arguments[1] = player;
    arguments[2] = player;
    ngl_call_game_args(fn, 3, arguments);
}

/* Turret_UpdateTurnFxAndBones 0x00288DF0: edi = the turret, dl = 1 from the player's clamp, 0 from G_RunFrame. */
void bro_turret_update_turn_fx_and_bones(void)
{
    const uint32_t turret = g_edi;
    const int from_clamp = (g_edx & 0xFFu) != 0;
    int local, keep_pose;

    read_settings();
    if (setting.trace && !from_clamp)
        list_turret_once(turret);
    if (!from_clamp)
        test_mount_step(turret);
    local = (setting.view || setting.trace) && is_local_players_turret(turret);
    keep_pose = setting.bones && local && posing_call(turret, from_clamp);
    pose_calls++;
    if (from_clamp)
        pose_calls_from_clamp++;
    else
        pose_calls_from_run_frame++;
    if (keep_pose)
        record_before_posing(turret, from_clamp);
    sub_00288DF0_lifted();
    if (keep_pose)
        record_after_posing(turret);
    if (local && from_clamp) {
        last_step.turret = turret;
        last_step.seconds = MEMF(FRAME_SECONDS);
        last_step.serial++;
    }
}

/* ---- (C) at drawing: the gun posed for the drawn aim ------------------------------------------------------------- */

/* 0x00288DF0's posing part (0x00288F36..0x002890D0), the calls alone: no sound, no effects, no turn state. */
static void pose_gun(uint32_t turret, float pitch, float yaw)
{
    static const uint32_t tags[4] = { GUN_TAG_AIM_BOTH_1, GUN_TAG_AIM_BOTH_2, GUN_TAG_YAW, GUN_TAG_PITCH };
    uint32_t angles_at;

    g_esp -= 0x20u;                 /* the angles live on the guest stack, as the game's own call has them */
    angles_at = g_esp + 0x10u;
    MEMF(angles_at) = pitch;
    MEMF(angles_at + 4u) = yaw;
    MEMF(angles_at + 8u) = 0.0f;
    for (int k = 0; k < 4; k++) {
        const uint32_t dobj = MEM32(turret + ENT_DOBJ);
        uint32_t no_arguments = 0, arguments[5];
        int32_t bone;

        if (k == 2) {
            MEMF(angles_at) = 0.0f;
            MEMF(angles_at + 4u) = yaw;
            MEMF(angles_at + 8u) = 0.0f;
        } else if (k == 3) {
            MEMF(angles_at) = pitch;
            MEMF(angles_at + 4u) = 0.0f;
            MEMF(angles_at + 8u) = 0.0f;
        }
        if (!dobj)
            continue;
        g_eax = dobj;
        g_esi = MEM32(tags[k]);
        ngl_call_game_args(DOBJ_GET_TAG_INDEX, 0, &no_arguments);
        bone = (int32_t)g_eax;
        if (bone < 0)
            continue;
        arguments[0] = turret;
        arguments[1] = GUN_BONE_OFFSET;
        arguments[2] = angles_at;
        arguments[3] = (uint32_t)bone;
        arguments[4] = 0;
        ngl_call_game_args(G_DOBJ_SET_BONE_ROTATION, 5, arguments);
    }
    g_esp += 0x20u;
}

/* The base pose, then the step's posing calls again, the player's clamp call with drawn_aim (or its own angles). */
static void replay_posing(const float *drawn_aim)
{
    memcpy(live_skeleton(), pose.base, pose.bytes);
    for (int i = 0; i < pose.calls; i++) {
        const int last_clamp = pose.from_clamp[i] && i == pose.calls - 1;
        const float *a = drawn_aim && last_clamp ? drawn_aim : pose.angles[i];

        pose_gun(pose.turret, a[0], a[1]);
    }
}

static int bones_drawn;

static void draw_gun_pose(uint32_t turret, const float drawn_aim[2])
{
    uint8_t *live;

    bones_drawn = 0;
    if (!setting.bones || pose.broken || pose.turret != turret || !pose.have_base || !pose.have_step ||
        !pose.calls || !pose.from_clamp[pose.calls - 1] || !same_skeleton() ||
        (MEM32(GUN_TAG_READY) & 0xFu) != 0xFu)
        return;
    live = live_skeleton();
    if (memcmp(live, pose.step, pose.bytes) && !(pose.applied && !memcmp(live, pose.drawn, pose.bytes)))
        return;                     /* changed since the step by something else: drawn as it is */
    if (pose.verified_records < VERIFY_RECORDS && pose.verified_serial != pose.serial) {
        /* the replay with the step's own angles must give the step's pose, else this way of posing isn't the game's */
        replay_posing(NULL);
        if (memcmp(live, pose.step, pose.bytes)) {
            memcpy(live, pose.step, pose.bytes);
            pose.broken = 1;
            pose.applied = 0;
            fprintf(stderr, "[turret] barrel: replaying the step's posing doesn't give the step's pose; "
                    "BRO_TURRET_VIEW_BONES off for this run\n");
            return;
        }
        pose.verified_serial = pose.serial;
        pose.verified_records++;
        if (pose.verified_records == VERIFY_RECORDS)
            fprintf(stderr, "[turret] barrel: %d steps replayed byte for byte, the per-frame pose is the game's\n",
                    VERIFY_RECORDS);
    }
    if (drawn_aim[0] == pose.angles[pose.calls - 1][0] && drawn_aim[1] == pose.angles[pose.calls - 1][1]) {
        memcpy(live, pose.step, pose.bytes);    /* the step's own aim: its own pose */
        pose.applied = 0;
        return;
    }
    replay_posing(drawn_aim);
    memcpy(pose.drawn, live, pose.bytes);
    pose.applied = 1;
    bones_drawn = 1;
}

/* ---- (A-draw) + (B): CG_PredictPlayerState 0x0028ACC0 ------------------------------------------------------------ */

static struct {
    int angles_written, origin_written;
    float old_angles[3], new_angles[3], old_origin[3], new_origin[3];
} drawn_view;

/* Before the game rebuilds the predicted state: what the last frame wrote and nothing has changed since, back. */
static void put_back_view(void)
{
    if (drawn_view.angles_written)
        for (uint32_t i = 0; i < 3; i++)
            if (MEMF(PS_ANGLES + 4u * i) == drawn_view.new_angles[i])
                MEMF(PS_ANGLES + 4u * i) = drawn_view.old_angles[i];
    if (drawn_view.origin_written)
        for (uint32_t i = 0; i < 3; i++)
            if (MEMF(PS_ORIGIN + 4u * i) == drawn_view.new_origin[i])
                MEMF(PS_ORIGIN + 4u * i) = drawn_view.old_origin[i];
    drawn_view.angles_written = drawn_view.origin_written = 0;
}

static uint32_t last_frame_count = 0xFFFFFFFFu;
static unsigned seen_step_serial;
static float since_step;            /* real seconds from the start of the frame that ran the last turret step */
static double trace_seconds;
static unsigned trace_frames, trace_steps;

static void trace_second(void)
{
    if (trace_seconds < 1.0)
        return;
    fprintf(stderr, "[turret] last %.2f s: 0x00288DF0 ran %lu times (%lu from the player's clamp, %lu from G_RunFrame's "
            "skeleton pass), %u steps, %u frames; eye height moved with the turret in %lu frames (most %.3f)\n",
            trace_seconds, pose_calls, pose_calls_from_clamp, pose_calls_from_run_frame, trace_steps, trace_frames,
            eye_z_moved, eye_z_most);
    trace_seconds = 0.0;
    trace_frames = trace_steps = 0;
    pose_calls = pose_calls_from_clamp = pose_calls_from_run_frame = 0;
}

void bro_turret_predict_player_state(void)
{
    const uint32_t frame = MEM32(FRAME_COUNT);
    const int new_frame = frame != last_frame_count;
    float frame_seconds, view[2], gun_from[2], aim[2], eye[2], budget, most;
    unsigned steps;
    uint32_t turret;
    int clamped;

    read_settings();
    put_back_view();
    put_back_gun();
    sub_0028ACC0_lifted();

    frame_seconds = MEMF(FRAME_SECONDS);
    steps = steps_since_draw;
    if (new_frame) {
        last_frame_count = frame;
        steps_since_draw = 0;
        if (last_step.serial != seen_step_serial) {
            seen_step_serial = last_step.serial;
            since_step = 0.0f;
            if (setting.count_step_frame)
                since_step += frame_seconds > 0.0f ? frame_seconds : 0.0f;
        } else {
            since_step += frame_seconds > 0.0f ? frame_seconds : 0.0f;
        }
        if (setting.trace) {
            trace_seconds += frame_seconds > 0.0f ? frame_seconds : 0.0f;
            trace_frames++;
            trace_steps += steps;
        }
    }
    /* [bro1-native1] 2026-12-08 BRO_POS_LOG=1 (test runs): the player's origin once a second of real time, for the
     * game's-rounding A/B (does a player standing still move: PROOF-native-x87.md). Reads only. */
    {
        static int pos_log = -1;
        static double pos_seconds, pos_total;

        if (pos_log < 0) {
            const char *value = getenv("BRO_POS_LOG");
            pos_log = value && value[0] == '1';
        }
        if (pos_log && new_frame) {
            const float dt = frame_seconds > 0.0f ? frame_seconds : 0.0f;
            pos_total += dt;
            pos_seconds += dt;
            if (pos_seconds >= 1.0) {
                pos_seconds = 0.0;
                fprintf(stderr, "[pos] %.1f s: origin %.4f %.4f %.4f\n", pos_total, MEMF(PS_ORIGIN),
                        MEMF(PS_ORIGIN + 4u), MEMF(PS_ORIGIN + 8u));
            }
        }
    }
    if (!setting.view && !setting.trace)
        return;
    turret = mounted_turret();
    if (!turret) {
        if (setting.trace && new_frame)
            trace_second();
        return;
    }

    /* The turn budget: the real time since the start of the frame whose step left the gun's angles (the step's view is
     * from that frame's usercmd or the one before, UNSETTLED which: counting the step frame's own time never holds a
     * turn under 300 deg/s back), at most one step's: the next step turns the gun at most 300 deg/s x its seconds from
     * these angles, and further steps in the same frame see the view it snapped back and turn no more (section 5.3). */
    view[0] = MEMF(PS_ANGLES);
    view[1] = MEMF(PS_ANGLES + 4u);
    gun_from[0] = MEMF(turret + TURRET_GUN_ANGLES);
    gun_from[1] = MEMF(turret + TURRET_GUN_ANGLES + 4u);
    most = last_step.turret == turret ? last_step.seconds : frame_seconds;
    budget = since_step < most ? since_step : most;
    clamped = turret_aim(turret, view, gun_from, budget, aim);
    eye_place(turret, aim, eye);

    if (setting.trace && new_frame) {
        const uint32_t client = local_player_client();

        /* prevref: the camera the last drawn frame used (refdef angles 0x00972BF0, written after this point by
         * CG_CalcViewValues / CG_CalcLinkedViewOrigin), and pm_flags 0x00972610: 0x2000/0x4000 = the linked gun camera
         * (VEHICLE-STEP.md section 6: the field that settles finding 3). */
        fprintf(stderr, "[turret] frame %u steps %u ang %.3f %.3f org %.3f %.3f gun %.3f %.3f trType %u use %u puse %u "
                "prevref %.3f %.3f pmf %x", frame, steps, view[0], view[1], MEMF(PS_ORIGIN), MEMF(PS_ORIGIN + 4u),
                gun_from[0], gun_from[1], MEM32(turret + ENT_POS_TYPE),
                client ? MEM32(client + CLIENT_TURRET_USE) : 0xFFFFFFFFu, MEM32(PS_TURRET_USE), MEMF(REFDEF_ANGLES),
                MEMF(REFDEF_ANGLES + 4u), MEM32(PS_PM_FLAGS) & 0x6000u);
        if (setting.view)
            fprintf(stderr, " | drawn ang %.3f %.3f org %.3f %.3f gunf %.3f %.3f budget %.2f ms clamped %d",
                    clamped ? MEMF(turret + ENT_ANGLES) + aim[0] : view[0],
                    clamped ? MEMF(turret + ENT_ANGLES + 4u) + aim[1] : view[1], eye[0], eye[1], aim[0], aim[1],
                    budget * 1000.0f, clamped);
    }

    if (setting.view) {
        if (clamped) {              /* SetClientViewAngle's angles: the turret's plus the gun's, roll 0 */
            for (uint32_t i = 0; i < 3; i++)
                drawn_view.old_angles[i] = MEMF(PS_ANGLES + 4u * i);
            drawn_view.new_angles[0] = MEMF(turret + ENT_ANGLES) + aim[0];
            drawn_view.new_angles[1] = MEMF(turret + ENT_ANGLES + 4u) + aim[1];
            drawn_view.new_angles[2] = 0.0f;
            for (uint32_t i = 0; i < 3; i++)
                MEMF(PS_ANGLES + 4u * i) = drawn_view.new_angles[i];
            drawn_view.angles_written = 1;
        }
        for (uint32_t i = 0; i < 2; i++) {
            drawn_view.old_origin[i] = MEMF(PS_ORIGIN + 4u * i);
            drawn_view.new_origin[i] = eye[i];
            MEMF(PS_ORIGIN + 4u * i) = eye[i];
        }
        drawn_view.old_origin[2] = drawn_view.new_origin[2] = MEMF(PS_ORIGIN + 8u);
        if (step_place.turret == turret) {     /* z: the turret's drawn height less the step's (0 when it stands) */
            const float dz = MEMF(turret + ENT_ORIGIN + 8u) - step_place.origin[2];

            if (isfinite(dz) && dz != 0.0f) {
                drawn_view.new_origin[2] = drawn_view.old_origin[2] + dz;
                MEMF(PS_ORIGIN + 8u) = drawn_view.new_origin[2];
                eye_z_moved++;
                if (fabsf(dz) > eye_z_most)
                    eye_z_most = fabsf(dz);
            }
        }
        drawn_view.origin_written = 1;
        /* finite only: the put-back compares with ==, which a NaN never passes (PS4 audit 12-08, point 4) */
        if (setting.gun && isfinite(aim[0]) && isfinite(aim[1]) && entity_from_handle(MEM32(turret + ENT_HANDLE)) == turret) {
            drawn_gun.turret = turret;
            for (uint32_t i = 0; i < 2; i++) {
                drawn_gun.old_angles[i] = MEMF(turret + TURRET_GUN_ANGLES + 4u * i);
                drawn_gun.new_angles[i] = aim[i];
                MEMF(turret + TURRET_GUN_ANGLES + 4u * i) = aim[i];
            }
            drawn_gun.written = 1;
        }
        if (setting.bones) {
            struct guest_registers saved;

            save_registers(&saved);
            draw_gun_pose(turret, aim);
            restore_registers(&saved);
        }
    }
    if (setting.trace && new_frame) {
        if (setting.view)
            fprintf(stderr, " bones %d", bones_drawn);
        fputc('\n', stderr);
        trace_second();
    }
}
