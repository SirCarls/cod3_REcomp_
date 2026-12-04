/* Big Red One: small gameplay settings, each off (the game's own behaviour) unless the player turns it on.
 *
 * [waw-decomp/bro1] 2026-11-25, the gaps found against the CoD2-BRO-Native-Loader (its code isn't used; only what it
 * offers was checked against the game's own code here):
 *   - input.aim_assist (BRO_AIM_ASSIST, true): false turns off the pad's sticky aim. PM_UpdateStickyAim (0x002DB7D0,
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

#include "recomp_types.h"
#include "bro_settings.h"

#define SPRINT_DRAIN        0x0082E908u     /* float: the meter drained a second of sprint (2/3 on the disc) */

void sub_002DB7D0_lifted(void);
void sub_00332230_lifted(void);

void bro_pm_update_sticky_aim(void)
{
    static int on = -1;

    if (on < 0) {
        on = bro_setting_bool("input.aim_assist", "BRO_AIM_ASSIST", 1);
        if (!on)
            fprintf(stderr, "[tweaks] aim assist off (input.aim_assist)\n");
    }
    if (on) {
        sub_002DB7D0_lifted();
        return;
    }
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
