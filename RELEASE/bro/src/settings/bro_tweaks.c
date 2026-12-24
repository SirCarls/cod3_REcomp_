/* Big Red One: small gameplay settings, each off (the game's own behaviour) unless the player turns it on.
 *
 * [waw-decomp/bro1] 2026-11-25, the gaps found against the CoD2-BRO-Native-Loader (its code isn't used; only what it
 * offers was checked against the game's own code here):
 *   - input.aim_assist (BRO_AIM_ASSIST, true): false turns off the pad's sticky aim. [waw-decomp/bro1] 2026-12-01 M8:
 *     input.aim_assist_mouse (BRO_AIM_ASSIST_MOUSE, false) leaves it off while the keyboard and mouse were used last
 *     (see bro_pm_update_sticky_aim). PM_UpdateStickyAim (0x002DB7D0,
 *     thiscall on the pmove, two stack arguments the caller pops) slows the view near a target; with the setting off
 *     it returns at once and the view turns as the stick says.
 *   - display.skip_intro (BRO_SKIP_INTRO, false): true leaves out the start-up films (the legal notice, Activision's
 *     and Treyarch's logos). The front end plays them by name through 0x00332230 (the name in esi: "legal" or its
 *     _FR/_ES/_IT, "ATVI", "Treyarch"; one argument the caller pops; 0x003367A0's sequence); a film it is told to skip
 *     returns at once, as one the player skipped. The attract film behind the title and every mission's film stay.
 *   - input.sprint_seconds (BRO_SPRINT_SECONDS, 1.5): how long a full sprint lasts. PM_UpdateStaminaMeter (0x002C2B40)
 *     empties the meter (1.0) by msec x 0.001 x the float at 0x0082E908 (2/3: 1.5 s) and refills it at 1/3 a second
 *     after a second's rest; this writes 1 / seconds there (0: unlimited, nothing drained). Only that function reads
 *     it (one read in the program). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <time.h>

#include "recomp_types.h"
#include "bro_settings.h"
#include "bro_pad.h"            /* [waw-decomp/bro1] 2026-12-01 M8: bro_pad_kbm_in_use */

#define SPRINT_DRAIN        0x0082E908u     /* float: the meter drained a second of sprint (2/3 on the disc) */

void sub_002DB7D0_lifted(void);
void sub_00332230_lifted(void);
#if !defined(BRO_MP)        /* [bro1-native1] 2026-12-15 no tank bar in the multiplayer program */
void sub_00318840_lifted(void);
#endif /* BRO_MP */

/* [waw-decomp/bro1] 2026-11-30 display.widescreen_fixes (BRO_WIDESCREEN_FIXES, true: it fixes the original's own bug).
 * The tank health bar (HudCompTankHealth_Update 0x00318840, thiscall, ret 4; the component in ecx): its bar picture
 * (component +0x0C) holds one quad (picture +0x20 -> [0]; corners at +0x40, 0x14 bytes each, x then y), whose far x
 * the update sets to x0 + width x scale (+0x34) x health. In the game's widescreen mode (0x00948F64 nonzero, as
 * cg_widescreen) the bar picture itself is narrowed by UIPicture_ScaleXForAspect's 0.75 (0x0083EB58), but the fill
 * keeps the 4:3 width, so a full bar runs a third past the frame (the CoD2-BRO-Native-Loader notes found the same;
 * read for the facts only). Here, after the update, the fill's x's are narrowed toward its left edge by the same
 * factor. Only when the update wrote new x's (it returns early when hidden or without a tank), so a held frame is
 * never narrowed twice. Off with display.widescreen off (0x00948F64 0). */
#define CG_WIDESCREEN       0x00948F64u
#define ASPECT_NARROWING    0x0083EB58u     /* float 0.75: UIPicture_ScaleXForAspect's */

#if !defined(BRO_MP)
void bro_tank_health_update(void)
{
    static int on = -1;
    uint32_t self = g_ecx, bar = self ? MEM32(self + 0x0Cu) : 0, pictures = bar ? MEM32(bar + 0x20u) : 0;
    uint32_t quad = pictures ? MEM32(pictures) + 0x40u : 0;
    float before[4] = { 0 };
    int i;

    if (on < 0)
        on = bro_setting_bool("display.widescreen_fixes", "BRO_WIDESCREEN_FIXES", 1);
    if (quad > 0x40u)
        for (i = 0; i < 4; i++)
            before[i] = MEMF(quad + (uint32_t)i * 0x14u);
    sub_00318840_lifted();
    if (!on || !MEM32(CG_WIDESCREEN) || quad <= 0x40u)
        return;
    for (i = 0; i < 4 && MEMF(quad + (uint32_t)i * 0x14u) == before[i]; i++)
        ;
    if (i == 4)
        return;                         /* nothing new written this time */
    {
        const float left = MEMF(quad), k = MEMF(ASPECT_NARROWING);

        if (!(k > 0.5f && k < 1.0f))
            return;
        static unsigned long narrowed;
        const float right = MEMF(quad + 3u * 0x14u);

        for (i = 1; i < 4; i++)
            MEMF(quad + (uint32_t)i * 0x14u) = left + (MEMF(quad + (uint32_t)i * 0x14u) - left) * k;
        if (narrowed++ % 600 == 0)      /* the proof's line: the first time, then every 600th */
            fprintf(stderr, "[widescreen] tank bar fill %lu: x %.1f..%.1f narrowed to %.1f (x %.2f)\n", narrowed, left,
                    right, MEMF(quad + 3u * 0x14u), k);
    }
}
#endif /* BRO_MP */

/* [waw-decomp/bro1] 2026-12-01 M8 probe: BRO_STICKY_PROBE=1 logs once a second how often PM_UpdateStickyAim ran and
 * for whose state. What it is called with (read from the generated C): its caller 0x002E5530 (a PM_UpdateViewAngles,
 * the state in eax) sets ecx = that state before the call at 0x002E6228; 0x002DB7D0 keeps it in ebx and reads
 * +0x9C / +0xA0 (the view angles), +0x7C (an entity handle: index & 0xFFF into 0x0097A968) and +0x80. So ecx is the
 * playerState, not the pmove, and +0x80 is its weapon (the index into the weapon defs at [0x0095F4D8], as PmoveSingle
 * 0x002F1643 reads it), not a client number. No clientNum field is read anywhere on this path, so the client number
 * is found as the server does: the entity whose client pointer (+0x23C, as G_AddEvent 0x002A80B0 reads it) is this
 * state; the gclient starts with its playerState (G_AddEvent writes ps.events at client +0xC4..). The local player:
 * the entity at [CG_PLAYER] + 4. Callers of 0x002E5530: 0x002F18F4 (PmoveSingle 0x002F1590), 0x00287DC1,
 * 0x0028AF1E, 0x0028B15E. */
#define ENT_TABLE           0x0097A968u     /* 8 bytes an entry: the entity, its handle's sequence */
#define ENT_TABLE_SIZE      0x540u
#define ENT_CLIENT          0x23Cu          /* -> the gclient (its playerState first), 0 for a non-client */
#define CG_PLAYER           0x0095F534u     /* -> +4: the player's entity */
#define PS_WEAPON           0x80u

static long long tweaks_now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int entity_of_state(uint32_t ps)
{
    for (uint32_t i = 0; ps && i < ENT_TABLE_SIZE; i++) {
        const uint32_t entity = MEM32(ENT_TABLE + i * 8u);

        if (entity && MEM32(entity + ENT_CLIENT) == ps)
            return (int)i;
    }
    return -1;
}

static void sticky_probe(uint32_t ps)
{
    static int on = -1;
    static long long since;
    static unsigned long calls, local_calls, other_calls;
    static struct { uint32_t ps; int entity; unsigned long calls; } seen[4];
    static int seen_count;
    long long now;
    uint32_t player, local_ps;
    int k;

    if (on < 0) {
        const char *setting = getenv("BRO_STICKY_PROBE");

        on = setting && setting[0] == '1';
        if (on)
            fprintf(stderr, "[sticky] probe on: PM_UpdateStickyAim's calls and whose state, once a second\n");
    }
    if (!on)
        return;
    now = tweaks_now_ms();
    if (!since)
        since = now;
    player = MEM32(CG_PLAYER) ? MEM32(MEM32(CG_PLAYER) + 4u) : 0u;
    local_ps = player ? MEM32(player + ENT_CLIENT) : 0u;
    calls++;
    if (ps && ps == local_ps)
        local_calls++;
    for (k = 0; k < seen_count && seen[k].ps != ps; k++)
        ;
    if (k == seen_count && seen_count < 4) {
        seen[seen_count].ps = ps;
        seen[seen_count].entity = entity_of_state(ps);
        seen[seen_count].calls = 0;
        fprintf(stderr, "[sticky] new state 0x%08X: entity (client) #%d, %s, weapon %u\n", ps, seen[k].entity,
                ps == local_ps ? "the local player's" : "NOT the local player's", ps ? MEM32(ps + PS_WEAPON) : 0u);
        seen_count++;
    }
    if (k < seen_count)
        seen[k].calls++;
    else
        other_calls++;
    if (now - since >= 1000) {
        char list[256];
        size_t used = 0;

        list[0] = '\0';
        for (k = 0; k < seen_count && used < sizeof list; k++)
            used += (size_t)snprintf(list + used, sizeof list - used, "%s0x%08X #%d %lu", k ? ", " : "", seen[k].ps,
                                     seen[k].entity, seen[k].calls);
        fprintf(stderr, "[sticky] %lld ms: %lu calls, %lu with the local player's state (#%d), %lu others; by "
                "state: %s%s\n", now - since, calls, local_calls, entity_of_state(local_ps), calls - local_calls,
                list, other_calls ? " (and more states)" : "");
        since = now;
        calls = local_calls = other_calls = 0;
        for (k = 0; k < seen_count; k++)
            seen[k].calls = 0;
    }
}

/* [waw-decomp/bro1] 2026-12-01 S: sticky aim at the console's command rate (proof/PROOF-stick-turn.md).
 * CL_MouseMove (0x002B39E0) turns the view by the stick times the frame's milliseconds, so the stick's own turn is
 * the same at any frame rate. PM_UpdateStickyAim (0x002DB7D0) is not: it runs once a Pmove, i.e. once a usercmd,
 * and a usercmd is made once a drawn frame (30 a second on the Xbox, 144 or 400 here). Each run it tests whether the
 * view ray passes a target (0x000AFF30 against the target's range), and only a run whose previous run also had one
 * slows the view: the aim point is pulled back toward the stored one by k (0.35 at 200 units .. 0.65 at 750,
 * 0x0083F064 / 0x0083F08C), so a run keeps 1 - k of the turn made since the run before, through ps.delta_angles
 * (+0x54). The pull is linear in that turn (it is the same for one run over 33 ms as for many over it), but the test
 * is sampled: at 30 runs a second a full-stick turn moves the view ~12 degrees a run and steps over a far target's
 * few degrees, at 144 or 400 runs it stays on it for several runs and is slowed there. So the heading after a turn
 * depends on how many commands a second there are, not on how long the stick was held.
 * Here the original runs only on a command that crosses a 1000/30 ms boundary of command time (cmd.serverTime, the
 * same on the server and in the client's prediction, so both decide alike); on the others it is not called and its
 * state (ps +0x500 / +0x504 / +0x508) waits. A run then pulls back the whole turn since the last run, as the
 * console's run did 33 ms after its last. input.aim_assist_console_rate (BRO_STICKY_CONSOLE_RATE, true); false:
 * once a command, as before. Arguments at entry: [esp+4] the usercmd, [esp+8] the command before it (cmd +0:
 * serverTime, as CL_FinishMove writes it). */
#define CONSOLE_COMMANDS_A_SECOND   30
#define PS_VIEW_YAW                 0xA0u   /* playerState viewangles: +0x9C pitch, +0xA0 yaw (0x002DB7D0 reads both) */

static int sticky_console_step(void)
{
    static int on = -1;
    const uint32_t cmd = MEM32(g_esp + 4u), oldcmd = MEM32(g_esp + 8u);
    int64_t now, before;

    if (on < 0) {
        on = bro_setting_bool("input.aim_assist_console_rate", "BRO_STICKY_CONSOLE_RATE", 1);
        fprintf(stderr, "[sticky] runs %s (input.aim_assist_console_rate)\n",
                on ? "at the console's 30 commands a second" : "once a command (the original's, any frame rate)");
    }
    if (!on || !cmd || !oldcmd)
        return 1;
    now = (int32_t)MEM32(cmd);
    before = (int32_t)MEM32(oldcmd);
    if (now <= before || before <= 0)       /* a first command, a restart or a map change: run it */
        return 1;
    return now * CONSOLE_COMMANDS_A_SECOND / 1000 != before * CONSOLE_COMMANDS_A_SECOND / 1000;
}

/* BRO_STICKY_PROBE=1: once a second, the runs and skips and the local player's view yaw (the server's playerState,
 * cl.viewangles plus the sticky pull) next to cl.viewangles' yaw (the stick's alone) */
static void sticky_rate_probe(int ran)
{
    static int on = -1;
    static long long since;
    static unsigned long runs, skips;
    long long now;

    if (on < 0) {
        const char *setting = getenv("BRO_STICKY_PROBE");

        on = setting && setting[0] == '1';
    }
    if (!on)
        return;
    if (ran)
        runs++;
    else
        skips++;
    now = tweaks_now_ms();
    if (!since)
        since = now;
    if (now - since >= 1000) {
        const uint32_t player = MEM32(CG_PLAYER) ? MEM32(MEM32(CG_PLAYER) + 4u) : 0u;
        const uint32_t ps = player ? MEM32(player + ENT_CLIENT) : 0u;

        fprintf(stderr, "[sticky] rate %lld ms: %lu runs, %lu skipped; view yaw %.3f (ps), %.3f (cl), engaged %u\n",
                now - since, runs, skips, ps ? MEMF(ps + PS_VIEW_YAW) : 0.0f, MEMF(0x0096179Cu),
                ps ? MEM32(ps + 0x500u) : 0u);
        since = now;
        runs = skips = 0;
    }
}

/* [waw-decomp/bro1] 2026-12-01 M8 gate (input-port's draft, aim-assist-bro/gate, applied): input.aim_assist_mouse
 * (BRO_AIM_ASSIST_MOUSE, false). input.aim_assist keeps its meaning for pads; with it on, sticky aim is skipped while
 * the keyboard and mouse were used last (bro_pad_kbm_in_use), so a mouse player turns 1:1 as in CoD3, unless
 * input.aim_assist_mouse is true. Logged once each time it changes. One local player (bro_pad has one pad): the
 * probe above shows whether other states ever come through here. */
void bro_pm_update_sticky_aim(void)
{
    static int on = -1, on_mouse = -1;
    static int was_skipped = -1;

    if (on < 0) {
        on = bro_setting_bool("input.aim_assist", "BRO_AIM_ASSIST", 1);
        if (!on)
            fprintf(stderr, "[tweaks] aim assist off (input.aim_assist)\n");
        on_mouse = bro_setting_bool("input.aim_assist_mouse", "BRO_AIM_ASSIST_MOUSE", 0);
    }
    sticky_probe(g_ecx);            /* [waw-decomp/bro1] 2026-12-01 BRO_STICKY_PROBE */
    if (on && (on_mouse || !bro_pad_kbm_in_use())) {
        if (was_skipped == 1)
            fprintf(stderr, "[tweaks] aim assist on again: the controller was used last\n");
        was_skipped = 0;
        if (!sticky_console_step()) {   /* [waw-decomp/bro1] 2026-12-01 S: not a console command: state waits */
            sticky_rate_probe(0);
            g_esp += 4u;            /* ret: the caller pops its two arguments */
            return;
        }
        sticky_rate_probe(1);
        sub_002DB7D0_lifted();
        return;
    }
    if (on && was_skipped != 1)     /* logged once each time it changes, not every frame */
        fprintf(stderr, "[tweaks] aim assist skipped: keyboard and mouse used last (input.aim_assist_mouse)\n");
    if (on)
        was_skipped = 1;
    g_esp += 4u;                    /* ret: the caller pops its two arguments */
}

void bro_play_front_end_film(void)
{
    static int skip = -1;
    const char *name = (const char *)XBOX_PTR(g_esi);

    if (skip < 0)
        skip = bro_setting_bool("display.skip_intro", "BRO_SKIP_INTRO", 0);
    if (skip && g_esi && (!strncasecmp(name, "legal", 5) || !strcasecmp(name, "ATVI") ||
                          !strcasecmp(name, "Treyarch"))) {
        fprintf(stderr, "[tweaks] start-up film \"%s\" left out (display.skip_intro)\n", name);
        g_esp += 4u;                /* ret: the caller pops its one argument */
        return;
    }
    sub_00332230_lifted();
}

/* Once, from bro_view_apply (each frame before the view is made). */
void bro_tweaks_apply(void)
{
    static int done;
    double seconds;

    if (done)
        return;
    done = 1;
    if (!bro_setting_given("input.sprint_seconds", "BRO_SPRINT_SECONDS"))
        return;
    seconds = bro_setting_number("input.sprint_seconds", "BRO_SPRINT_SECONDS", 1.5);
    if (seconds < 0.0)
        return;
    MEMF(SPRINT_DRAIN) = seconds > 0.0 ? (float)(1.0 / seconds) : 0.0f;
    if (seconds > 0.0)
        fprintf(stderr, "[tweaks] a full sprint lasts %g s (input.sprint_seconds; the game's own: 1.5 s)\n", seconds);
    else
        fprintf(stderr, "[tweaks] sprint without end (input.sprint_seconds 0)\n");
}
