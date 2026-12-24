/* [waw-decomp/bro1-native1] 2026-12-15: a player overlapping a character is pushed out of him sideways only.
 *
 * G_PushAwayFromEntities 0x002D5D50 runs up to 6 times in each of the player's moves (G_SeparateFromSolids 0x002E6260).
 * For each character closer than two capsule radii it puts the player at the character's origin plus a level push,
 * and so at the character's HEIGHT too. On a slope that sinks him into the ground (7 units at Piano Lupo's corner, run
 * heldw-n_0), the capsule push then throws him up and back, and the next frame does it again: the harder the more
 * frames a second there are. Here he keeps his own height, so the push ends at the same place however often it runs.
 *
 * The game's test for "he is above the character's head" compares x with x + 72 where it means z (0x002D5F98), so it
 * never skips anybody. With the game's jump in height the trace that follows found the floor between and took the push
 * back; a level push would not be, so the test is made on z here. The rest is the game's function as it is.
 *
 * On by default; BRO_PUSH_APART=0 runs the game's own code. Both programs have the function (multiplayer 0x00246110).
 * Names from dev/bro-decomp/bro_sp/names.tsv; the reading is our own disassembly. No outside code. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_native_rows.h"

#define ENT_TABLE           0x0097A968u     /* 8 bytes an entry: the entity, its sequence number */
#define ENT_TABLE_SIZE      0x540u
#define PM_MASK             0x5Cu           /* pmove_t: what the player collides with */
#define PM_MINS_Z           0x108u
#define PM_MAXS_Z           0x118u
#define PS_ENTITY           0x7Cu           /* playerState_t: the player's own entity handle */
#define ENTITY_ORIGIN       0x140u
#define MOST_NEAR           128u
#define SEARCH_HEIGHT       100.0f          /* up and down from the capsule's middle */
#define CHARACTER_HEIGHT    72.0f
#define HEAD_ROOM           2.0f
#define APART               0.01f           /* left between the two, so that the next pass finds them apart */

void sub_002D5D50_lifted(void);             /* the game's own code */
void sub_002CC400(void);                    /* SV_AreaEntities(mins in eax, maxs in ecx, list, most, mask), cdecl */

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

/* A handle's entity: the low 12 bits its place in the table, the rest the sequence number; 0 when it is gone. */
static uint32_t entity_of(uint32_t handle)
{
    const uint32_t index = handle & 0xFFFu;

    if (index >= ENT_TABLE_SIZE || MEM32(ENT_TABLE + 8u * index + 4u) != handle >> 12)
        return 0;
    return MEM32(ENT_TABLE + 8u * index);
}

/* The handles of what is in the box, written to the guest address `list`. */
static uint32_t entities_in_box(const float mins[3], const float maxs[3], uint32_t list, uint32_t mask)
{
    const uint32_t box = list + 4u * MOST_NEAR;     /* two vec4 */
    const uint32_t saved_esp = g_esp;
    int i;

    for (i = 0; i < 3; i++) {
        write_float(box + 4u * (uint32_t)i, mins[i]);
        write_float(box + 16u + 4u * (uint32_t)i, maxs[i]);
    }
    MEM32(box + 12u) = MEM32(box + 28u) = 0;
    g_esp = list - 16u;
    MEM32(g_esp) = list;
    MEM32(g_esp + 4u) = MOST_NEAR;
    MEM32(g_esp + 8u) = mask;
    g_esp -= 4u;
    MEM32(g_esp) = 0x002D5ED8u;             /* the game's return address; only the callee's ret reads it */
    g_eax = box;
    g_ecx = box + 16u;
    sub_002CC400();
    g_esp = saved_esp;
    return g_eax;
}

/* bool G_PushAwayFromEntities(pmove_t *pm in esi, float radius in xmm3): al = 1 when the player was moved. */
void bro_push_away_from_entities(void)
{
    static int setting = -1;
    const uint32_t pm = g_esi, ps = MEM32(pm), own = entity_of(MEM32(ps + PS_ENTITY));
    const uint32_t list = (g_esp - 0x400u) & ~0xFu;     /* scratch on the guest stack: the handles, then the box */
    const float radius = g_xmm3.f[0];
    const float z = read_float(ps + 8u), top = z + read_float(pm + PM_MAXS_Z);
    const float middle = z + (read_float(pm + PM_MINS_Z) + read_float(pm + PM_MAXS_Z)) * 0.5f;
    float at[2] = { read_float(ps), read_float(ps + 4u) };
    uint32_t count, i, moved = 0;

    if (setting < 0) {
        const char *value = getenv("BRO_PUSH_APART");

        setting = !(value && value[0] == '0');
    }
    if (!setting) {
        sub_002D5D50_lifted();
        return;
    }
    {
        const float mins[3] = { at[0] - 2.0f * radius, at[1] - 2.0f * radius, middle - SEARCH_HEIGHT };
        const float maxs[3] = { at[0] + 2.0f * radius, at[1] + 2.0f * radius, middle + SEARCH_HEIGHT };

        count = entities_in_box(mins, maxs, list, MEM32(pm + PM_MASK));
    }
    for (i = 0; i < count && i < MOST_NEAR; i++) {
        const uint32_t entity = entity_of(MEM32(list + 4u * i));
        float x, y, height, dx, dy, squared, distance;

        if (!entity || entity == own)
            continue;
        x = read_float(entity + ENTITY_ORIGIN);
        y = read_float(entity + ENTITY_ORIGIN + 4u);
        height = read_float(entity + ENTITY_ORIGIN + 8u);
        if (height > top + HEAD_ROOM || z > height + CHARACTER_HEIGHT)
            continue;                       /* over the player's head, or under his feet */
        dx = at[0] - x;
        dy = at[1] - y;
        squared = dx * dx + dy * dy;
        if (!(squared < 4.0f * radius * radius))
            continue;
        distance = sqrtf(squared);
        if (distance > 0.01f) {
            dx /= distance;
            dy /= distance;
        } else {                            /* in the very same place: along x, as the game does */
            dx = 1.0f;
            dy = 0.0f;
        }
        at[0] = x + dx * (2.0f * radius + APART);
        at[1] = y + dy * (2.0f * radius + APART);
        moved = 1;
    }
    if (moved) {
        write_float(ps, at[0]);
        write_float(ps + 4u, at[1]);
    }
    g_eax = moved;
    g_esp += 4u;                            /* ret */
}
