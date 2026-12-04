/* [acct2-bro-game] Big Red One port: the view's settings from bro.toml.
 *
 * The field of view. The client game keeps its cg_fov in Quake III's vmCvar_t layout: the cvar's handle (+0x0), its
 * modification count (+0x4), the value as a float (+0x8), and more after it. Only one place in the game reads that
 * float: CG_GetViewFov (0x0027A7B0), which keeps it between the game's two limits (the floats at 0x0083EB20 and
 * 0x0083EF28) and hands it to CG_CalcFov (0x002843E0) to make the view's angles from. It is the angle across the
 * picture, in degrees.
 *
 * display.fov in bro.toml (BRO_FOV), when given, is written into that float once a frame, so the view keeps the
 * player's angle whatever the game sets it to (its default when a level starts, a saved profile's). Each time the
 * game sets a value of its own, a log line says so:
 *   [view] the game set its field of view to 65; it stays 100
 * Left out, nothing is written and the game's own angle stays. 1 to 160, as in Quake III's cg_fov.
 *
 * The owner's 500 fps tests use 100. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_settings.h"
#include "bro_view.h"
#include "bro_game_cvars.h"        /* [waw-decomp/bro1] cg_fov's own default */

#include <math.h>

/* The game's data (the campaign program). */
#define CG_FOV          0x0094C3E0u     /* cg_fov as the client game keeps it */
#define VMCVAR_VALUE    0x8u            /* the value as a float */

#define FOV_LOWEST      1.0
#define FOV_HIGHEST     160.0

static int setting = -1;        /* -1: not read yet; 0: the game's own angle; 1: the player's */
static float fov;               /* the player's angle */
static uint32_t fov_bits;       /* the same as the float's bits, as the game's memory holds it */
static uint32_t game_bits;      /* the last angle the game set itself, so each one is logged once */

static void read_setting(void)
{
    double wanted;

    setting = 0;
    if (!bro_setting_given("display.fov", "BRO_FOV"))
        return;
    wanted = bro_setting_number("display.fov", "BRO_FOV", 0.0);
    if (wanted < FOV_LOWEST || wanted > FOV_HIGHEST) {
        fprintf(stderr, "[view] display.fov %g is not within %g to %g: the game's own field of view stays\n", wanted,
                FOV_LOWEST, FOV_HIGHEST);
        return;
    }
    fov = (float)wanted;
    memcpy(&fov_bits, &fov, sizeof fov_bits);
    setting = 1;
    fprintf(stderr, "[view] field of view: %g degrees (display.fov)\n", wanted);
}

void bro_view_apply(void)
{
    uint32_t bits;

    bro_tweaks_apply();             /* [waw-decomp/bro1] bro_tweaks.c, once */
    if (setting < 0)
        read_setting();
    if (!setting)
        return;
    bits = MEM32(CG_FOV + VMCVAR_VALUE);
    if (bits != fov_bits && bits != game_bits) {
        float game;

        memcpy(&game, &bits, sizeof game);
        fprintf(stderr, "[view] the game set its field of view to %g; it stays %g\n", game, fov);
        game_bits = bits;
    }
    MEM32(CG_FOV + VMCVAR_VALUE) = fov_bits;
}

/* [waw-decomp/bro1] 2026-11-25 The other views kept in step with the player's field of view (the CoD2-BRO-Native-Loader
 * does the same; nothing of its code is used). CG_GetViewFov (0x0027A7B0) starts from cg_fov but hands back the
 * weapon's own angles where it has them: aiming down the sights (adsZoomFov, weapon +0x624), a mounted gun or a tank's
 * turret (turretFov / turretAdsFov, +0x848 ...), each an angle made for the game's own 65 or so. With display.fov
 * those stayed as narrow as on the console, so the view jumped from the player's wide angle to a narrower one than
 * intended. Here every angle CG_GetViewFov hands back other than cg_fov itself is widened by the same factor, on the
 * tangent (the picture's width): angle' = 2 atan(tan(angle / 2) x tan(player / 2) / tan(game's / 2)). Only with
 * display.fov; display.fov_scale_others = false (BRO_FOV_SCALE_OTHERS=0) leaves them as the game has them. The game's
 * own angle is the last it set (logged above) or cg_fov's default. */
void sub_0027A7B0_lifted(void);

static int scale_others = -1;

static double game_fov(void)
{
    struct bro_cvar cv;
    float game;

    if (game_bits) {
        memcpy(&game, &game_bits, sizeof game);
        if (game >= FOV_LOWEST && game <= FOV_HIGHEST)
            return game;
    }
    if (bro_game_cvar_find("cg_fov", &cv) && cv.reset && atof(cv.reset) >= FOV_LOWEST)
        return atof(cv.reset);
    return 65.0;
}

/* The factor a picture's width grows by at the player's angle against the game's (1: no display.fov). */
double bro_view_width_factor(void)
{
    const double deg = 3.14159265358979323846 / 360.0;   /* half an angle in radians */
    double game;

    if (setting < 0)
        read_setting();
    if (setting != 1)
        return 1.0;
    game = game_fov();
    return tan((double)fov * deg) / tan(game * deg);
}

/* CG_GetViewFov (0x0027A7B0): no arguments, the angle in xmm0. */
void bro_cg_get_view_fov(void)
{
    const double deg = 3.14159265358979323846 / 360.0;
    float angle;

    sub_0027A7B0_lifted();
    if (scale_others < 0)
        scale_others = bro_setting_bool("display.fov_scale_others", "BRO_FOV_SCALE_OTHERS", 1);
    if (!scale_others || setting != 1)
        return;
    angle = g_xmm0.f[0];
    if (!(angle > 0.0f && angle < 179.0f) || angle == fov)
        return;                     /* cg_fov itself, or nothing sensible */
    g_xmm0.f[0] = (float)(2.0 * atan(tan((double)angle * deg) * bro_view_width_factor()) / deg / 2.0);
}
