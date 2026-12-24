/* [waw-decomp/bro1-native1] 2026-12-08: a player standing still stays exactly where he is, at any frame rate.
 *
 * The bug. Standing still on troina, the player crept about 0.4 units a second at 60 fps (9.3 units in 25 s with the
 * guest's chop rounding on, 0.19 with it off) and more at higher frame rates. Runs lpm2 and lpm3 (proof/NATIVE-LOG.md,
 * 2026-12-08) put all of it in one function: G_PushCapsuleOutOfSolids 0x002E2F50, which G_SeparateFromSolids
 * 0x002E6260 calls once per Pmove and again, up to 5 more times, while it reports a push.
 *
 * Why it moves a player it doesn't push. G_PushCapsuleOutOfSolids(pm, radius) pushes the player's capsule out of
 * what it overlaps, as three spheres (origin.z + radius, + height / 2, + height - radius). For each sphere it:
 *   - adds the sphere's height to origin.z and takes it off again at the end (0x002E3200, 0x002E361C);
 *   - for every entity in range that has a collision model, turns the position into the entity's own space
 *     (G_GetEntityMatrix 0x002DE120), lets CM_PushPointOutOfBrush 0x002C6400 push it there, and turns it back into
 *     world space (0x002E33A6). It turns it back even when no brush pushed it.
 * Neither float round trip gives back the same bits, so every call nudges the origin by a few units in the last
 * place, and every frame calls it. With chop rounding the nudges all lean the same way and add up; the drift can also
 * carry the capsule into a brush, which then pushes and reports a push, so the function runs 6 times a frame instead
 * of once (8679 calls for 1500 frames in lpm3). The more frames, the more creep: a frame-rate bug.
 *
 * The fix. The function returns al = 1 when anything pushed the capsule (an entity's box, CM_PushPointOutOfBrush or
 * CM_PushSphereOutOfTriangle 0x002D1F30) and al = 0 when nothing did. With al = 0 the game means the origin to be
 * left alone, so this puts back the 16 bytes it read (origin x, y, z and the word after it) bit for bit. A real push
 * (al = 1) is the game's result, untouched. Runs lpm4 (bn1k25): standing on troina for 40 s, the origin doesn't move
 * by a single bit with chop rounding at 144 fps or without it at 60, where it moved 3.6 units before; walking after
 * that works as before.
 *
 * On by default; BRO_PM_EXACT_REST=0 turns it off (the game's function alone, for A/B runs). cdecl, two stack
 * arguments (pm, radius), plain ret: the stand-in runs the game's own function with the same stack. The names come
 * from dev/bro-decomp/bro_sp/names.tsv (CoD2-BRO-Native-Loader's symbol list, docs/SOURCES.md); the reading of the
 * function is our own disassembly of default.xbe. No outside code. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_native_rows.h"
#include "bro_player_held.h"

#define UNSTICK_RADIUS 0x4171999Au  /* 15.1f: only ClientThink_real's push of a player who is stuck passes it */

void sub_002E2F50_lifted(void);     /* G_PushCapsuleOutOfSolids, the game's code */

static int exact_rest(void)
{
    static int setting = -1;

    if (setting < 0) {
        const char *value = getenv("BRO_PM_EXACT_REST");

        setting = !(value && value[0] == '0');
    }
    return setting;
}

/* BRO_PM_TRACE=1 (a test log, off by default): what the player runs into. One line when the things he touches or the
 * push change, and one every 64 calls: pmove_t's touch list (count at +0x7C, entries at +0x80, filled by
 * PM_AddTouchEnt 0x002BCDA0), his origin and velocity, and whether this call pushed him. */
static void trace_touches(uint32_t pm, uint32_t ps, unsigned pushed)
{
    static int setting = -1;
    static uint32_t last_first, last_count;
    static unsigned last_pushed, calls, pushes;
    uint32_t count, first;
    float v[6];
    int k;

    if (setting < 0) {
        const char *value = getenv("BRO_PM_TRACE");

        setting = value && value[0] == '1';
    }
    if (!setting)
        return;
    count = MEM32(pm + 0x7Cu);
    first = count ? MEM32(pm + 0x80u) : 0u;
    calls++;
    pushes += pushed != 0u;
    if (count == last_count && first == last_first && pushed == last_pushed && calls % 64u)
        return;
    last_count = count;
    last_first = first;
    last_pushed = pushed;
    for (k = 0; k < 6; k++) {
        const uint32_t bits = MEM32(ps + 4u * (uint32_t)(k < 3 ? k : k + 1));   /* origin +0, velocity +0x10 */

        memcpy(&v[k], &bits, sizeof bits);
    }
    fprintf(stderr, "[pm] call %u pushes %u pushed %u origin %.2f %.2f %.2f velocity %.1f %.1f %.1f touches %u: %08X %08X %08X\n",
            calls, pushes, pushed, v[0], v[1], v[2], v[3], v[4], v[5], count, first,
            count > 1u ? MEM32(pm + 0x84u) : 0u, count > 2u ? MEM32(pm + 0x88u) : 0u);
}

static float guest_float(uint32_t address)
{
    const uint32_t bits = MEM32(address);
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

/* With BRO_PM_TRACE=2, after a push: each entity the function looked at (its list 0x98E490, count 0x98E460) whose box
 * is within 2 radii of one of the capsule's spheres: number, type, collision model, box, and how far the nearest sphere is
 * from the box. An entity without a model is pushed out of by its box alone (0x002E33FB), while the movement's trace
 * takes it for a capsule when its flags (+0xD4) have 0x200 (SV_ClipHandleForEntity 0x002CF830). */
static void trace_near_entities(uint32_t pm, const float at[3], float radius)
{
    const uint32_t count = MEM32(0x98E460u);
    const float height = guest_float(pm + 0x118u);
    const float z[3] = { radius, height * 0.5f, height - radius };
    uint32_t i;

    for (i = 0; i < count && i < 128u; i++) {
        const uint32_t handle = MEM32(0x98E490u + 4u * i), index = handle & 0xFFFu;
        const uint32_t entity = index < 0x540u ? MEM32(0x97A968u + 8u * index) : 0u;
        float nearest = 1e9f;
        int k, j;

        if (!entity)
            continue;
        for (k = 0; k < 3; k++) {
            const float sphere[3] = { at[0], at[1], at[2] + z[k] };
            float sum = 0.0f;

            for (j = 0; j < 3; j++) {
                const float low = guest_float(entity + 0x100u + 4u * (uint32_t)j);
                const float high = guest_float(entity + 0x110u + 4u * (uint32_t)j);
                const float off = sphere[j] < low ? low - sphere[j] : sphere[j] > high ? sphere[j] - high : 0.0f;

                sum += off * off;
            }
            nearest = sum < nearest ? sum : nearest;
        }
        if (nearest > 4.0f * radius * radius)
            continue;
        fprintf(stderr, "[push]   entity %u type %u flags %08X model %08X contents %08X box %.2f %.2f %.2f to %.2f %.2f %.2f origin %.2f %.2f %.2f, squared distance %.3f\n",
                index, MEM8(entity + 4u), MEM32(entity + 0xD4u), MEM32(entity + 0xDCu), MEM32(entity + 0x134u),
                guest_float(entity + 0x100u),
                guest_float(entity + 0x104u), guest_float(entity + 0x108u), guest_float(entity + 0x110u),
                guest_float(entity + 0x114u), guest_float(entity + 0x118u), guest_float(entity + 0x140u),
                guest_float(entity + 0x144u), guest_float(entity + 0x148u), nearest);
    }
}

/* BRO_PM_TRACE=2: every call, with the origin before and after it, the frame time Pmove uses (0x95FFA4) and the ground
 * plane's normal (0x95FFD0, valid while pml_groundPlane 0x95FFB0 is set). */
static void trace_each_push(uint32_t pm, uint32_t ps, const uint32_t before[4], float radius, unsigned pushed)
{
    static int setting = -1;
    float from[3];

    if (setting < 0) {
        const char *value = getenv("BRO_PM_TRACE");

        setting = value && value[0] == '2';
    }
    if (!setting)
        return;
    memcpy(from, before, sizeof from);
    fprintf(stderr, "[push] %.4f ms ground %u (%.3f %.3f %.3f) r %.3f pushed %u from %.4f %.4f %.4f by %.4f %.4f %.4f v %.2f %.2f %.2f\n",
            1000.0f * guest_float(0x95FFA4u), MEM32(0x95FFB0u) != 0u, guest_float(0x95FFD0u), guest_float(0x95FFD4u),
            guest_float(0x95FFD8u), radius, pushed, from[0], from[1], from[2], guest_float(ps) - from[0],
            guest_float(ps + 4u) - from[1], guest_float(ps + 8u) - from[2], guest_float(ps + 0x10u),
            guest_float(ps + 0x14u), guest_float(ps + 0x18u));
    if (pushed)
        trace_near_entities(pm, from, radius);
}

void bro_pm_push_capsule_out_of_solids(void)
{
    const uint32_t pm = MEM32(g_esp + 4u);              /* first argument: pmove_t *pm; pm->ps is its first field */
    const uint32_t ps = pm ? MEM32(pm) : 0u;
    uint32_t saved[4] = { 0u, 0u, 0u, 0u };
    const float radius = guest_float(g_esp + 8u);       /* second argument */
    const int unstick = ps && MEM32(g_esp + 8u) == UNSTICK_RADIUS;
    int k;

    if (unstick && !bro_player_held_unstick_due(ps)) {
        g_eax &= ~0xFFu;                                /* nothing pushed; a plain ret */
        g_esp += 4u;
        return;
    }
    if (!exact_rest() || !ps) {
        sub_002E2F50_lifted();
        return;
    }
    for (k = 0; k < 4; k++)
        saved[k] = MEM32(ps + 4u * (uint32_t)k);         /* ps->origin and the word the function writes after it */
    sub_002E2F50_lifted();
    if ((g_eax & 0xFFu) == 0u)                          /* nothing pushed: undo the round trips' rounding */
        for (k = 0; k < 4; k++)
            MEM32(ps + 4u * (uint32_t)k) = saved[k];
    if (unstick) {
        float from[2];

        memcpy(from, saved, sizeof from);
        bro_player_held_note_push(ps, from);
    }
    trace_touches(pm, ps, g_eax & 0xFFu);
    trace_each_push(pm, ps, saved, radius, g_eax & 0xFFu);
}
