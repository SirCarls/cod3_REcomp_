/* [waw-decomp/bro1-native1] 2026-12-15: a player held between a squadmate and a wall gets free at any frame rate.
 *
 * The bug (Piano Lupo, runs pt2 and pt3, proof/NATIVE-LOG.md 2026-12-15). Walking into the gap between a wall and a
 * squadmate who holds a position, the player was stuck for good at 20 and 60 fps and got by after 0.1 to 0.4 s at 144,
 * because only there did the squadmate step aside. Two of the game's tests decide that, and both count frames:
 *
 *  - ClientThink_real 0x00271C30, at 0x00271F1D: move keys held and the origin the same bits after Pmove as before it:
 *    G_PushCapsuleOutOfSolids with radius 15.1. A character is pushed out of by his square box there, while movement
 *    meets his capsule, so next to one the push is about 4 units.
 *  - Player_Touch 0x002538F0, called after that (ClientImpacts 0x00250BF0): a squadmate at his claimed node gets asked
 *    to move out of the way (actor +0x1390 = the player) only if the player is within 0.1 units of where his frame
 *    began (client +0x5B0). The push has just moved him 4 units, so the frames that hold him never pass. At 144 fps he
 *    stops over one more frame, with a step of 0.003 units, and that one passes.
 *
 * Here both use time. The push comes once he hasn't moved for an Xbox frame (the game's test at 30 fps). The squadmate
 * is asked once the player's own walking, without the push, has been under 0.1 units in 1/30 s (3 units a second) for
 * as long. HELD_MS is a little under 1/30 s because the frames' whole milliseconds may add up to 32 or 33.
 *
 * On by default; BRO_PLAYER_HELD=0 gives the game's own tests (A/B runs). Names from dev/bro-decomp/bro_sp/names.tsv
 * (CoD2-BRO-Native-Loader's symbol list, docs/SOURCES.md); the reading is our own disassembly. No outside code. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_native_rows.h"
#include "bro_player_held.h"

#define HELD_MS             30              /* an Xbox frame, 33.3 ms, less the rounding to whole milliseconds */
#define HELD_SPEED          3.0f            /* units a second: the game's 0.1 units in a frame of 1/30 s */
#define CONTINUES_MS        100             /* two frames further apart than this aren't one hold */
#define PML_FRAMETIME       0x0095FFA4u     /* seconds: the step Pmove just took */
#define PS_COMMAND_TIME     0x20u           /* ms; the client structure starts with the player state */
#define CLIENT_OLD_ORIGIN   0x5B0u          /* the origin when this frame's ClientThink began */
#define ENTITY_ORIGIN       0x140u
#define ENTITY_CLIENT       0x23Cu

static float read_float(uint32_t address)
{
    const uint32_t bits = MEM32(address);
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static void write_float(uint32_t address, float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    MEM32(address) = bits;
}

static int enabled(void)
{
    static int setting = -1;

    if (setting < 0) {
        const char *value = getenv("BRO_PLAYER_HELD");

        setting = !(value && value[0] == '0');
    }
    return setting;
}

static int32_t step_ms(void)
{
    return (int32_t)(1000.0f * read_float(PML_FRAMETIME) + 0.5f);
}

static struct {
    uint32_t ps, at[3];         /* the player and the origin (bits) he is stuck at */
    int32_t time, ms;           /* the last frame that found him there, and for how long by then */
} stuck;

static struct {
    uint32_t ps;
    int32_t time;
    float x, y;
} push;

int bro_player_held_unstick_due(uint32_t ps)
{
    const int32_t now = (int32_t)MEM32(ps + PS_COMMAND_TIME);
    const uint32_t at[3] = { MEM32(ps), MEM32(ps + 4u), MEM32(ps + 8u) };
    const int32_t since = now - stuck.time;

    if (!enabled())
        return 1;
    if (stuck.ps == ps && since >= 0 && since <= CONTINUES_MS && !memcmp(at, stuck.at, sizeof at))
        stuck.ms += since;
    else
        stuck.ms = step_ms();
    stuck.ps = ps;
    stuck.time = now;
    memcpy(stuck.at, at, sizeof at);
    return stuck.ms >= HELD_MS;
}

void bro_player_held_note_push(uint32_t ps, const float before[2])
{
    push.ps = ps;
    push.time = (int32_t)MEM32(ps + PS_COMMAND_TIME);
    push.x = read_float(ps) - before[0];
    push.y = read_float(ps + 4u) - before[1];
}

#if !defined(BRO_MP)        /* multiplayer has no squadmates, and its program no Player_Touch */
void sub_002538F0_lifted(void);             /* Player_Touch, the game's code */

/* Has the player's own walking come to a stop for an Xbox frame? */
static int walking_held(uint32_t entity, uint32_t client)
{
    static uint32_t held_client;
    static int32_t held_time, held_ms;
    const int32_t now = (int32_t)MEM32(client + PS_COMMAND_TIME);
    const int32_t since = now - held_time;
    const float seconds = read_float(PML_FRAMETIME);
    float x = read_float(entity + ENTITY_ORIGIN) - read_float(client + CLIENT_OLD_ORIGIN);
    float y = read_float(entity + ENTITY_ORIGIN + 4u) - read_float(client + CLIENT_OLD_ORIGIN + 4u);

    if (push.ps == client && push.time == now) {
        x -= push.x;
        y -= push.y;
    }
    if (x * x + y * y >= HELD_SPEED * HELD_SPEED * seconds * seconds && (x != 0.0f || y != 0.0f))
        held_ms = 0;
    else if (held_client == client && held_ms > 0 && since >= 0 && since <= step_ms() + 2)
        held_ms += since;                   /* 0 for the second thing he touches in a frame */
    else
        held_ms = step_ms();
    held_client = client;
    held_time = now;
    return held_ms >= HELD_MS;
}

/* Player_Touch(player, other, touched), cdecl. The game's code runs with the origin its test compares against set to
 * give the answer above; it is put back after. */
void bro_player_touch(void)
{
    const uint32_t entity = MEM32(g_esp + 4u);
    const uint32_t client = entity ? MEM32(entity + ENTITY_CLIENT) : 0u;
    uint32_t old[2];
    float away;

    if (!enabled() || !client) {
        sub_002538F0_lifted();
        return;
    }
    old[0] = MEM32(client + CLIENT_OLD_ORIGIN);
    old[1] = MEM32(client + CLIENT_OLD_ORIGIN + 4u);
    away = walking_held(entity, client) ? 0.0f : 1.0f;
    write_float(client + CLIENT_OLD_ORIGIN, read_float(entity + ENTITY_ORIGIN) + away);
    write_float(client + CLIENT_OLD_ORIGIN + 4u, read_float(entity + ENTITY_ORIGIN + 4u));
    sub_002538F0_lifted();
    MEM32(client + CLIENT_OLD_ORIGIN) = old[0];
    MEM32(client + CLIENT_OLD_ORIGIN + 4u) = old[1];
}
#endif /* BRO_MP */
