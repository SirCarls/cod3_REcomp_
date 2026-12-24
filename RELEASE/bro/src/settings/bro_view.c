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
#include <time.h>                 /* [waw-decomp/bro1] 2026-12-01 clock_gettime */

#include "recomp_types.h"
#include "bro_settings.h"
#include "bro_view.h"
#include "bro_game_cvars.h"        /* [waw-decomp/bro1] cg_fov's own default */
#include "bro_viewstate.h"         /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */

#include <math.h>
#include <stdatomic.h>              /* [waw-decomp/bro1] 2026-12-08 f2live: bro_view_reload */

/* The game's data (the campaign program). */
#define CG_FOV          0x0094C3E0u     /* cg_fov as the client game keeps it */
#define VMCVAR_VALUE    0x8u            /* the value as a float */

#define FOV_LOWEST      1.0
#define FOV_HIGHEST     160.0           /* the game's own cap (CG_GetViewFov: 0x0083EF28 = 160.0; F2's row stops here too) */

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
    if (!(wanted >= FOV_LOWEST && wanted <= FOV_HIGHEST)) {   /* written so NaN is refused too ("nan" parses) */
        fprintf(stderr, "[view] display.fov %g is not within %g to %g: the game's own field of view stays\n", wanted,
                FOV_LOWEST, FOV_HIGHEST);
        return;
    }
    fov = (float)wanted;
    memcpy(&fov_bits, &fov, sizeof fov_bits);
    setting = 1;
    fprintf(stderr, "[view] field of view: %g degrees (display.fov)\n", wanted);
}

/* The player's angle back in cg_fov, noting (once each) an angle the game set itself. */
static void keep_player_fov(void)
{
    const uint32_t bits = MEM32(CG_FOV + VMCVAR_VALUE);

    if (bits != fov_bits && bits != game_bits) {
        float game;

        memcpy(&game, &bits, sizeof game);
        fprintf(stderr, "[view] the game set its field of view to %g; it stays %g\n", game, fov);
        game_bits = bits;
    }
    MEM32(CG_FOV + VMCVAR_VALUE) = fov_bits;
}

/* [waw-decomp/bro1] 2026-12-08 f2live (from f2-function's bro-liveapply): display.fov changed in the F2 window
 * (bro_f2_store.cpp). Any thread may ask; bro_view_apply reads it again on the game's thread. Turned off, the game's own
 * angle goes back into cg_fov at once (the last one the game set, or cg_fov's default), as Call of Duty 3's does,
 * instead of the player's staying until a restart. */
static atomic_int reload_wanted;
static double game_fov(void);     /* below */

void bro_view_reload(void);
void bro_view_reload(void)
{
    atomic_store(&reload_wanted, 1);
}

void bro_view_apply(void)
{
    bro_tweaks_apply();             /* [waw-decomp/bro1] bro_tweaks.c, once */
    if (atomic_exchange(&reload_wanted, 0)) {
        const int was = setting;

        read_setting();
        if (was == 1 && setting != 1) {
            const float game = (float)game_fov();
            uint32_t bits;

            memcpy(&bits, &game, sizeof bits);
            MEM32(CG_FOV + VMCVAR_VALUE) = bits;
            fprintf(stderr, "[view] field of view back to the game's own %g\n", game);
        }
    }
    if (setting < 0)
        read_setting();
    if (!setting)
        return;
    keep_player_fov();
}

/* [waw-decomp/bro1] 2026-11-25 The other views kept in step with the player's field of view (the CoD2-BRO-Native-Loader
 * does the same; nothing of its code is used). CG_GetViewFov (0x0027A7B0) starts from cg_fov but hands back the
 * weapon's own angles where it has them: aiming down the sights (adsZoomFov, weapon +0x624), a mounted gun or a tank's
 * turret (turretFov / turretAdsFov, +0x848 ...), each an angle made for the game's own 70 (cg_fov's default). With display.fov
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

    /* [waw-decomp/bro1] 2026-12-01 P9: cg_fov is one slot the game and this file both write. The game's own write (a
     * profile, a level's start, a script) lands mid-frame and CG_CalcFov (0x002843E0: this function, then cg_fov
     * itself twice) read it before bro_view_apply put the player's angle back at the frame's end, so that frame was
     * drawn at the game's angle (a one-frame zoom). Now the player's angle is put back here, right before its only
     * readers. BRO_FOV_AT_READ=0: only at the frame's end, as before. */
    {
        static int at_read = -1;

        if (at_read < 0) {
            const char *v = getenv("BRO_FOV_AT_READ");

            at_read = !(v && v[0] == '0');
        }
        if (setting < 0)
            read_setting();
        if (setting == 1 && MEM32(CG_FOV + VMCVAR_VALUE) != fov_bits) {
            if (bro_viewstate_on()) {
                static struct bro_viewstate_slot vs_fov = { .name = "cg_fov (bro_view.c)" };
                char what[160];
                float game;
                uint32_t bits = MEM32(CG_FOV + VMCVAR_VALUE);

                memcpy(&game, &bits, sizeof game);
                snprintf(what, sizeof what, "the view read the game's %g, not display.fov %g: %s", game, fov,
                         at_read ? "put back before the read" : "this frame drawn at the game's angle");
                bro_viewstate_mismatch(&vs_fov, what);
            }
            if (at_read)
                keep_player_fov();
        }
    }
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

/* ---- [waw-decomp/bro1] 2026-12-01 true widescreen: Hor+ at the picture's own shape (proof/PROOF-widescreen.md) ----
 *
 * What the game does (read from lift9s/gen): R_RenderView (0x00247350) calls nglSetAspect (0x00061CC0) with 16/9
 * (0x0083F254) when cg_widescreen (0x00948F64) is on, else 4/3 (0x0083EB80), then nglSetPerspective (0x00061CE0) with
 * the view's vertical angle (refdef +0x128); NGL's matrices and its frustum planes (nglUpdateScene 0x0005FC90, the
 * planes nglSphereInFrustum 0x00029200 and FxEmitter_UpdateVisibility 0x000973B0 test) take x as aspect x tan(angle
 * / 2): Hor+ by construction. The world's own cull planes (R_SetupFrustum 0x0023F130, then R_CopyFrustumPlanes, the
 * portals and R_CullPointAndRadius) are made from the refdef's horizontal angle (+0x124), which CG_CalcFov (0x002843E0)
 * writes into cg's refdef (0x00972BA0; the vertical one 0x00972BA4): with cg_widescreen off 2 atan(4/3 tan(v / 2)),
 * exact for 4:3; with it on 2 atan(16 / 9) = 121.3 degrees whatever the angle (the constants 16 and 9 at 0x0083EBB8 /
 * 0x0083EEF8, no tangent), which is wider than a 16:9 view at the game's angles but narrower than a 32:9 one at
 * display.fov 100 (138.8): things at the sides would be culled while in view (pop-in).
 *
 * Here: nglSetAspect is given the picture's own width / height in place of the game's 4/3 or 16/9 (only those two
 * values, R_RenderView's: R_RenderTestShadow's 1.0 is left alone), and after CG_CalcFov the horizontal angle is made
 * from the vertical one and that aspect, 2 atan(aspect x tan(v / 2)), so the cull planes, the projection and the
 * client game's own projections (CG_ProjectViewDirToScreen 0x0027FF20, CG_DrawWeaponReticle 0x00285260) all have the
 * one view. The vertical angle is the game's (from cg_fov or display.fov and its zooms, CG_GetViewFov above), so the
 * picture's height shows what a 4:3 TV showed. A picture 4:3 or narrower is drawn as the game's 4:3 (narrower would
 * crop the sides). */
#define ASPECT_WIDE         0x0083F254u     /* the game's 16/9 */
#define ASPECT_NARROW       0x0083EB80u     /* the game's 4/3 */
#define CG_REFDEF_FOV_X     0x00972BA0u
#define CG_REFDEF_FOV_Y     0x00972BA4u
#define CG_ZOOM_SENSITIVITY 0x008DA6D8u     /* CG_CalcFov: min(1, the horizontal angle / cg_fov) */
#define CG_FOV_NOW          (CG_FOV + VMCVAR_VALUE)
#define GAME_UNITS_DOWN     480.0           /* the game's 2D screen, 640 x 480 */
#define GAME_UNITS_ACROSS   640.0

void sub_00061CC0_lifted(void);
void sub_002843E0_lifted(void);
void bro_server_step_view_subms(void);  /* [waw-decomp/bro1] 2026-12-01 bro_server_step.c (jitter F2) */

static uint32_t picture_w, picture_h;      /* the target this frame draws into (ngl_present.c) */

int bro_widescreen_mode(void)
{
    /* [waw-decomp/bro1] 2026-12-01 live (the Options row and F2 apply at once): read again at most every 250 ms and
     * logged when it changes */
    static int mode = -1;
    static uint64_t read_at;
    struct timespec ts;
    uint64_t now;

    clock_gettime(CLOCK_MONOTONIC, &ts);   /* (mingw has it too, as ngl_frame_clock.c uses) */
    now = (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;

    if (mode < 0 || now - read_at >= 250) {
        const int on = bro_setting_bool("display.widescreen", "BRO_WIDESCREEN", 1);
        const int anamorphic = bro_setting_bool("display.widescreen_anamorphic", "BRO_WIDESCREEN_ANAMORPHIC", 0);
        const int was = mode;

        read_at = now;
        mode = !on ? BRO_WIDESCREEN_OFF : anamorphic ? BRO_WIDESCREEN_ANAMORPHIC : BRO_WIDESCREEN_HOR_PLUS;
        if (mode == was)
            return mode;
        fprintf(stderr, "[widescreen] %s\n", mode == BRO_WIDESCREEN_OFF ? "off: the game's 4:3 (display.widescreen)" :
                mode == BRO_WIDESCREEN_ANAMORPHIC ? "the game's own 16:9 mode, anamorphic "
                "(display.widescreen_anamorphic)" : "Hor+ at the picture's own shape (display.widescreen)");
    }
    return mode;
}

void bro_widescreen_target(uint32_t width, uint32_t height)
{
    picture_w = width;
    picture_h = height;
}

/* [waw-decomp/bro1] 2026-12-07 display.aspect (BRO_ASPECT, "auto"): the shape the world is drawn at with
 * display.widescreen, as CoD3's Aspect ratio row lists them: "auto" (the window's shape: the picture's own, as
 * before), "render" (the render resolution's: in this port the picture is always drawn at its render size and shown
 * unstretched, so the same numbers), "4:3", "16:10", "16:9", "21:9", "32:9", or a custom one from 4:3 to 48:9
 * ("<w>:<h>" or a number such as 2.37; outside that range it is held at the nearer end). A fixed shape the picture
 * doesn't have is boxed in it (ngl_vk fits the game's screen, 480 x the aspect units across, to the target and
 * centers it: black bars, nothing stretched), the same way the game's 4:3 is boxed in a wider picture. "4:3" is the
 * game's own 4:3. Read again at most every 250 ms (and at once after bro_widescreen_reload), into one number:
 * nothing is made per frame. 0: the picture's own shape. */
#define ASPECT_LOWEST       (4.0 / 3.0)     /* [waw-decomp/bro1] 2026-12-07 CoD3's custom range */
#define ASPECT_HIGHEST      (48.0 / 9.0)    /* [waw-decomp/bro1] 2026-12-07 */

static int aspect_stale = 1;                /* [waw-decomp/bro1] 2026-12-07 read display.aspect again */

void bro_widescreen_reload(void)            /* [waw-decomp/bro1] 2026-12-07 F2: a change shows at the next frame */
{                                           /* [waw-decomp/bro1] 2026-12-07 */
    aspect_stale = 1;                       /* [waw-decomp/bro1] 2026-12-07 */
}                                           /* [waw-decomp/bro1] 2026-12-07 */

static double aspect_wanted(void)           /* [waw-decomp/bro1] 2026-12-07 */
{                                           /* [waw-decomp/bro1] 2026-12-07 */
    static const struct { const char *name; double aspect; } named[] = { /* [waw-decomp/bro1] 2026-12-07 */
        {"auto", 0.0}, {"render", 0.0}, {"4:3", 4.0 / 3.0}, {"16:10", 16.0 / 10.0}, /* [waw-decomp/bro1] 2026-12-07 */
        {"16:9", 16.0 / 9.0}, {"21:9", 21.0 / 9.0}, {"32:9", 32.0 / 9.0}, /* [waw-decomp/bro1] 2026-12-07 */
    };                                      /* [waw-decomp/bro1] 2026-12-07 */
    static double wanted;                   /* [waw-decomp/bro1] 2026-12-07 */
    static uint64_t read_at;                /* [waw-decomp/bro1] 2026-12-07 */
    static char said[64]; /* [waw-decomp/bro1] 2026-12-07 the last value logged, so each is said once */
    const char *text;                       /* [waw-decomp/bro1] 2026-12-07 */
    struct timespec ts;                     /* [waw-decomp/bro1] 2026-12-07 */
    uint64_t now;                           /* [waw-decomp/bro1] 2026-12-07 */
    double value = 0.0, w, h;               /* [waw-decomp/bro1] 2026-12-07 */
    char *end = NULL, now_said[64];         /* [waw-decomp/bro1] 2026-12-07 */
    unsigned i;                             /* [waw-decomp/bro1] 2026-12-07 */
    int known = 0;                          /* [waw-decomp/bro1] 2026-12-07 */

    clock_gettime(CLOCK_MONOTONIC, &ts);    /* [waw-decomp/bro1] 2026-12-07 */
    now = (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;      /* [waw-decomp/bro1] 2026-12-07 */
    if (!aspect_stale && now - read_at < 250)                                   /* [waw-decomp/bro1] 2026-12-07 */
        return wanted;                      /* [waw-decomp/bro1] 2026-12-07 */
    aspect_stale = 0;                       /* [waw-decomp/bro1] 2026-12-07 */
    read_at = now;                          /* [waw-decomp/bro1] 2026-12-07 */
    text = bro_setting_text("display.aspect", "BRO_ASPECT");                    /* [waw-decomp/bro1] 2026-12-07 */
    if (!text || !text[0])                  /* [waw-decomp/bro1] 2026-12-07 unset: "auto", as before */
        text = "auto";                      /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < sizeof named / sizeof named[0] && !known; i++) {            /* [waw-decomp/bro1] 2026-12-07 */
        if (!strcmp(text, named[i].name)) { /* [waw-decomp/bro1] 2026-12-07 */
            value = named[i].aspect;        /* [waw-decomp/bro1] 2026-12-07 */
            known = 1;                      /* [waw-decomp/bro1] 2026-12-07 */
        }                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                       /* [waw-decomp/bro1] 2026-12-07 */
    /* [waw-decomp/bro1] 2026-12-07 a custom "<w>:<h>" */
    if (!known && sscanf(text, "%lf:%lf", &w, &h) == 2 && w > 0.0 && h > 0.0) { /* [waw-decomp/bro1] 2026-12-07 */
        value = w / h;                      /* [waw-decomp/bro1] 2026-12-07 */
        known = 1;                          /* [waw-decomp/bro1] 2026-12-07 */
    }                                       /* [waw-decomp/bro1] 2026-12-07 */
    if (!known) {                           /* [waw-decomp/bro1] 2026-12-07 a custom number */
        value = strtod(text, &end);         /* [waw-decomp/bro1] 2026-12-07 */
        known = end != text && *end == '\0' && value > 0.0;                    /* [waw-decomp/bro1] 2026-12-07 */
    }                                       /* [waw-decomp/bro1] 2026-12-07 */
    if (!known)                             /* [waw-decomp/bro1] 2026-12-07 */
        value = 0.0;                        /* [waw-decomp/bro1] 2026-12-07 */
    else if (value > 0.0 && value < ASPECT_LOWEST)                              /* [waw-decomp/bro1] 2026-12-07 */
        value = ASPECT_LOWEST;              /* [waw-decomp/bro1] 2026-12-07 */
    else if (value > ASPECT_HIGHEST)        /* [waw-decomp/bro1] 2026-12-07 */
        value = ASPECT_HIGHEST;             /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(now_said, sizeof now_said, "%.40s %.4f", text, value);             /* [waw-decomp/bro1] 2026-12-07 */
    if (strcmp(now_said, said)) {           /* [waw-decomp/bro1] 2026-12-07 */
        memcpy(said, now_said, sizeof said);                                    /* [waw-decomp/bro1] 2026-12-07 */
        if (!known)                         /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[widescreen] display.aspect \"%s\" is not one of its " /* [waw-decomp/bro1] 2026-12-07 */
                    "values: \"auto\" is used\n", text);  /* [waw-decomp/bro1] 2026-12-07 */
        else if (value > 0.0)               /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[widescreen] aspect %.4f (display.aspect \"%s\")\n", /* [waw-decomp/bro1] 2026-12-07 */
                    value, text);           /* [waw-decomp/bro1] 2026-12-07 */
        else                                /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[widescreen] aspect: the picture's own shape " /* [waw-decomp/bro1] 2026-12-07 */
                    "(display.aspect \"%s\")\n", text);    /* [waw-decomp/bro1] 2026-12-07 */
    }                                       /* [waw-decomp/bro1] 2026-12-07 */
    wanted = value;                         /* [waw-decomp/bro1] 2026-12-07 */
    return wanted;                          /* [waw-decomp/bro1] 2026-12-07 */
}                                           /* [waw-decomp/bro1] 2026-12-07 */

double bro_widescreen_world_aspect(void)
{
    double aspect, fixed;                   /* [waw-decomp/bro1] 2026-12-07 fixed: display.aspect */

    if (bro_widescreen_mode() != BRO_WIDESCREEN_HOR_PLUS || !picture_w || !picture_h)
        return 0.0;
    aspect = (double)picture_w / (double)picture_h;
    fixed = aspect_wanted();                /* [waw-decomp/bro1] 2026-12-07 0: the picture's own (auto, render) */
    if (fixed > 0.0)                        /* [waw-decomp/bro1] 2026-12-07 */
        aspect = fixed;                     /* [waw-decomp/bro1] 2026-12-07 */
    return aspect > (4.0 / 3.0) * 1.001 ? aspect : 0.0;
}

/* nglSetAspect (0x00061CC0): one float on the stack, written to the current scene's +0x3BC; the scene's matrices and
 * planes are made again from it (its tail jump to nglUpdateScene). */
void bro_ngl_set_aspect(void)
{
    static float said;
    const double aspect = bro_widescreen_world_aspect();
    const uint32_t asked = MEM32(g_esp + 4u);

    if (aspect > 0.0 && (asked == MEM32(ASPECT_WIDE) || asked == MEM32(ASPECT_NARROW))) {
        const float game = MEMF(g_esp + 4u);

        MEMF(g_esp + 4u) = (float)aspect;
        if ((float)aspect != said) {
            said = (float)aspect;
            fprintf(stderr, "[widescreen] world aspect %.4f in place of the game's %.4f: picture %ux%u\n", aspect,
                    (double)game, picture_w, picture_h);
        }
    }
    sub_00061CC0_lifted();
}

/* CG_CalcFov (0x002843E0): reads no register, returns in eax (kept); the angles in cg's refdef after it. The zoom
 * sensitivity it writes from the horizontal angle (0x008DA6D8, against cg_fov) was 1 whenever cg_widescreen was on
 * (121.3 over the game's 70): with display.widescreen_fixes (BRO_WIDESCREEN_FIXES, true) it is made from the 4:3
 * horizontal angle, as the game makes it with cg_widescreen off, so aiming down the sights turns as slowly at any
 * shape. */
void bro_cg_calc_fov(void)
{
    static int fixes = -1;
    static float said_x, said_y;
    const double deg = 3.14159265358979323846 / 360.0;     /* half an angle in radians */
    const double aspect = bro_widescreen_world_aspect();
    double v, h, h43, cg;

    sub_002843E0_lifted();
    bro_server_step_view_subms();   /* [waw-decomp/bro1] 2026-12-01 jitter F2: the view's origin at its exact time */
    if (!(aspect > 0.0))
        return;
    v = MEMF(CG_REFDEF_FOV_Y);
    if (!(v > 0.0 && v < 179.0))
        return;
    h = 2.0 * atan(aspect * tan(v * deg)) / deg / 2.0;
    MEMF(CG_REFDEF_FOV_X) = (float)h;
    if ((float)h != said_x || (float)v != said_y) {
        static unsigned long changes;

        if (changes++ < 8 || changes % 600 == 0)    /* the proof's line; zooms change it often */
            fprintf(stderr, "[widescreen] view: vertical %.2f, horizontal %.2f degrees (aspect %.4f; the cull planes "
                    "take it) [%lu]\n", v, h, aspect, changes);
        said_x = (float)h;
        said_y = (float)v;
    }
    if (fixes < 0)
        fixes = bro_setting_bool("display.widescreen_fixes", "BRO_WIDESCREEN_FIXES", 1);
    cg = MEMF(CG_FOV_NOW);
    if (fixes && cg > 0.0) {
        h43 = 2.0 * atan((4.0 / 3.0) * tan(v * deg)) / deg / 2.0;
        MEMF(CG_ZOOM_SENSITIVITY) = (float)(h43 / cg < 1.0 ? h43 / cg : 1.0);
    }
}

/* ---- the HUD's place: display.hud_safe_area and display.hud_layout (owner 07:56-07:57, the plan's R9-R12) ----
 *
 * display.hud_safe_area (BRO_HUD_SAFE_AREA): the part of the picture the HUD keeps to, "16:9" (default: the largest
 * 16:9 in the middle, the whole picture at 16:9, as on a 16:9 TV), "4:3" (the largest 4:3 in the middle, as on a 4:3
 * TV) or "edges" (the whole picture). display.hud_layout (BRO_HUD_LAYOUT): which of the game's own layouts is laid in
 * it, "auto" (default: its 16:9 layout when the safe area is 16:9 or wider, else its 4:3 one), "16:9" or "4:3"; the
 * game switches between them itself when cg_widescreen changes (HudManager_Update 0x00319DF0 calls
 * HudManager_SetWidescreen 0x00311800), and its 16:9 layout is the Xbox's, drawn for an anamorphic TV (x times 4/3,
 * the pictures narrowed by 0.75 about their anchors so they keep their shape there). The layout keeps its own margins
 * and shapes; its left third stays against the safe area's left edge, its right third against the right edge, its
 * middle third in the middle (only "edges" and a layout narrower than the safe area pull them apart); a layout wider
 * or taller than the safe area is scaled down to fit it, the same in both directions. Read afresh each frame, so a
 * change (F2, bro.toml) or a window drag shows at the next frame. No coordinates are typed in: the safe area comes from
 * the picture, the layout's width from the game's own 640 x 480 screen. */
static int hud_word(const char *key, const char *env, const char *const *words, int count, int fallback,
                    char warned[32])
{
    const char *text = bro_setting_text(key, env);

    if (!text || !text[0])
        return fallback;
    for (int i = 0; i < count; i++)
        if (!strcmp(text, words[i]))
            return i;
    if (strncmp(warned, text, 31)) {    /* said once for each wrong value */
        snprintf(warned, 32, "%s", text);
        fprintf(stderr, "[hud] %s \"%s\" is not one of its values: \"%s\" is used\n", key, text, words[fallback]);
    }
    return fallback;
}

enum { SAFE_EDGES, SAFE_16_9, SAFE_4_3 };
enum { LAYOUT_AUTO, LAYOUT_16_9, LAYOUT_4_3 };

static int hud_safe_area(void)
{
    static const char *const words[] = { "edges", "16:9", "4:3" };
    static char warned[32];

    return hud_word("display.hud_safe_area", "BRO_HUD_SAFE_AREA", words, 3, SAFE_16_9, warned);
}

static int hud_layout(void)
{
    static const char *const words[] = { "auto", "16:9", "4:3" };
    static char warned[32];

    return hud_word("display.hud_layout", "BRO_HUD_LAYOUT", words, 3, LAYOUT_AUTO, warned);
}

/* The safe area in units (480 down), for a picture screen_width across. */
static void safe_rect(int which, double screen_width, double *x, double *y, double *w, double *h)
{
    const double shape = which == SAFE_4_3 ? 4.0 / 3.0 : 16.0 / 9.0;

    if (which == SAFE_EDGES) {
        *w = screen_width;
        *h = GAME_UNITS_DOWN;
    } else if (screen_width / GAME_UNITS_DOWN >= shape) {
        *h = GAME_UNITS_DOWN;
        *w = GAME_UNITS_DOWN * shape;
    } else {
        *w = screen_width;
        *h = screen_width / shape;
    }
    *x = (screen_width - *w) / 2.0;
    *y = (GAME_UNITS_DOWN - *h) / 2.0;
}

int bro_widescreen_wanted_layout(void)
{
    const double aspect = bro_widescreen_world_aspect();
    double x, y, w, h;
    int layout;

    if (bro_widescreen_mode() != BRO_WIDESCREEN_HOR_PLUS)
        return -1;
    if (!(aspect > 0.0))
        return 0;                   /* a 4:3 picture: the game's 4:3, as the original */
    layout = hud_layout();
    if (layout != LAYOUT_AUTO)
        return layout == LAYOUT_16_9;
    safe_rect(hud_safe_area(), aspect * GAME_UNITS_DOWN, &x, &y, &w, &h);
    return w / h >= 16.0 / 9.0 - 0.01;
}

void bro_widescreen_hud_place(int game_layout_wide, struct bro_hud_place *p)
{
    static char said[160];
    const double aspect = bro_widescreen_world_aspect();
    double sx, sy, sw, sh, screen_width, stretch, lw, s;
    char now[160];
    int which;

    memset(p, 0, sizeof *p);
    if (!(aspect > 0.0))
        return;
    which = hud_safe_area();
    screen_width = aspect * GAME_UNITS_DOWN;
    safe_rect(which, screen_width, &sx, &sy, &sw, &sh);
    stretch = game_layout_wide ? 4.0 / 3.0 : 1.0;
    lw = GAME_UNITS_ACROSS * stretch;
    s = sw / lw < sh / GAME_UNITS_DOWN ? sw / lw : sh / GAME_UNITS_DOWN;
    if (s > 1.0)
        s = 1.0;
    p->active = 1;
    p->screen_width = (float)screen_width;
    p->layout_stretch = (float)stretch;
    p->layout_width = (float)lw;
    p->scale = (float)s;
    p->group_x[BRO_HUD_LEFT] = (float)sx;
    p->group_x[BRO_HUD_CENTER] = (float)(sx + (sw - lw * s) / 2.0);
    p->group_x[BRO_HUD_RIGHT] = (float)(sx + sw - lw * s);
    p->top = (float)(sy + (sh - GAME_UNITS_DOWN * s) / 2.0);
    p->safe_x = (float)sx;
    p->safe_y = (float)sy;
    p->safe_w = (float)sw;
    p->safe_h = (float)sh;
    p->grouped = fabs(p->group_x[BRO_HUD_LEFT] - p->group_x[BRO_HUD_CENTER]) > 0.01f ||
                 fabs(p->group_x[BRO_HUD_RIGHT] - p->group_x[BRO_HUD_CENTER]) > 0.01f;
    {   /* the proof's line, once per change, in the picture's pixels */
        static const char *const names[] = { "edges", "16:9", "4:3" };
        /* [waw-decomp/bro1] 2026-12-07 the screen as fitted in the picture (display.aspect may box it); at the
         * picture's own shape this is picture_h / 480 with no offset, as before */
        const double px = fmin(picture_w / screen_width,                           /* [waw-decomp/bro1] 2026-12-07 */
                               picture_h / GAME_UNITS_DOWN);                       /* [waw-decomp/bro1] 2026-12-07 */
        const double ox = (picture_w - screen_width * px) / 2.0; /* [waw-decomp/bro1] 2026-12-07 */
        const double oy = (picture_h - GAME_UNITS_DOWN * px) / 2.0; /* [waw-decomp/bro1] 2026-12-07 */

        snprintf(now, sizeof now, "[hud] %s: target %ux%u, safe %.1f,%.1f %.1fx%.1f, layout %s, scale %.4f, groups "
                 "L / C / R at %.1f / %.1f / %.1f px\n",                     /* [waw-decomp/bro1] 2026-12-07 */
                 names[which], picture_w, picture_h,                             /* [waw-decomp/bro1] 2026-12-07 */
                 ox + sx * px, oy + sy * px, sw * px, sh * px, /* [waw-decomp/bro1] 2026-12-07 ox, oy */
                 game_layout_wide ? "16:9" : "4:3", s * px,                      /* [waw-decomp/bro1] 2026-12-07 */
                 ox + p->group_x[0] * px, ox + p->group_x[1] * px,             /* [waw-decomp/bro1] 2026-12-07 ox */
                 ox + p->group_x[2] * px);                                       /* [waw-decomp/bro1] 2026-12-07 */
        if (strcmp(now, said)) {
            memcpy(said, now, sizeof said);
            fputs(now, stderr);
        }
    }
}
