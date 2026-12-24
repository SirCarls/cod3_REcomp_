/* [menus-native] 2026-11-30 Big Red One's own Options page's settings (see bro_game_options.h). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* XBOX_PTR: guest memory */
#include "bro_settings.h"
#include "bro_game_options.h"

#define FRONT_END_MANAGER   0x0095F8F8u     /* null in a level (bro_menu_mouse.c); the in-game one exists from start */
#define IN_GAME_MANAGER     0x0095F8FCu     /* the in-game screen manager (bro_menu_mouse.c): +0x04 its screens */
#define SOUND_SYSTEM        0x0095F4C4u     /* the apply sets its +0x6018 (the music level) */
#define MUSIC_HANDLE        0x0095F4CCu     /* the apply hands it to 0x002BD140 without a null check */
#define CROSSHAIR_SHOWN     0x008DCE69u     /* the pause screen's +0x40 is copied here when the game goes on */
#define OPTIONS_APPLY       0x00331340u     /* esi = the Options screen; plain ret */
#define PAUSE_CROSSHAIR     0x40u           /* the pause screen (screen 0): the crosshair while paused */
#define LEVEL_SCREEN_COUNT  2u              /* screens 0 (pause) and 1 (the game's Options) */

/* [waw-decomp/bro1] 2026-12-01 OPT_ prefix: xr1201's xbox_winnt.h typedefs BYTE and INT */
enum { OPT_BYTE, OPT_BOOL_INT, OPT_INT };

static const struct option {
    const char *key;
    uint32_t global;        /* in the profile block */
    uint32_t field;         /* in the Options screen (0x003291A0's copy); 0: none (the layout) */
    int width;              /* OPT_BYTE: a 0/1 byte; OPT_BOOL_INT: an int read as 0/1; OPT_INT: 0..max */
    int max;
    const char *fallback;   /* 0x00329330 (Reset to Defaults); the layout: 0, style_h.cfg */
} options[] = {
    {"game.invert_look", 0x008DCE71u, 0xBEu, OPT_BYTE, 1, "false"},
    {"game.vibration", 0x008DCE72u, 0xBFu, OPT_BYTE, 1, "true"},
    {"game.look_speed_x", 0x008DCE74u, 0xA4u, OPT_INT, 50, "25"},
    {"game.look_speed_y", 0x008DCE78u, 0xA8u, OPT_INT, 50, "25"},
    {"game.crosshair", CROSSHAIR_SHOWN, 0xBCu, OPT_BYTE, 1, "true"},
    {"game.friendly_names", 0x008DCE6Au, 0xBDu, OPT_BYTE, 1, "true"},
    {"game.music", 0x008DCE88u, 0xACu, OPT_INT, 50, "50"},
    {"game.subtitles", 0x008DCE68u, 0xC0u, OPT_BYTE, 1, "false"},
    {"game.tank_controls", 0x008DCE6Cu, 0xC1u, OPT_BOOL_INT, 1, "false"},
    {"game.aim_toggle", 0x008DCE70u, 0xC2u, OPT_BYTE, 1, "false"},
    {"game.controller_layout", 0x008DCE7Cu, 0, OPT_INT, 3, "0"},
};
#define OPTION_COUNT ((int)(sizeof options / sizeof options[0]))

/* [waw-decomp/bro1] 2026-12-07 PARITY F4 (rule 47, CoD3's "Highest sensitivity"): the look speeds' top. The game's
 * own slider stops at 50 (the slider widget's +0x58, sub_0032AF10); the stick look itself multiplies the stored int
 * by 0.04 (sub_002B39E0, recomp_0052.c:8056) with no clamp, so a stored 68 turns 2.72x the default (25). The top is
 * input.look_speed_top (BRO_LOOK_SPEED_TOP, 68, kept to 50..200); 50 gives the game's own range, as before. */
static int option_max(const struct option *o)
{
    if (o->global == 0x008DCE74u || o->global == 0x008DCE78u) {
        const char *t = bro_setting_text("input.look_speed_top", "BRO_LOOK_SPEED_TOP");
        long top = t && *t ? strtol(t, NULL, 10) : 68;

        return top < 50 ? 50 : top > 200 ? 200 : (int)top;
    }
    return o->max;
}

static int pending[OPTION_COUNT];   /* -1: nothing to put in */
static int seen[OPTION_COUNT];      /* the game's value after our last look; -1: not looked yet */
static int ready;                   /* the arrays set */
static int kept_in;                 /* the kept values went in (once a level runs) */

static void start(void)
{
    int i;

    if (ready)
        return;
    ready = 1;
    for (i = 0; i < OPTION_COUNT; i++)
        pending[i] = seen[i] = -1;
}

static int find(const char *key)
{
    int i;

    for (i = 0; key && i < OPTION_COUNT; i++)
        if (!strcmp(key, options[i].key))
            return i;
    return -1;
}

static int is_bool(const struct option *o)
{
    return o->width != OPT_INT;
}

/* "true" / "1" / "on" and numbers; -1 when it isn't a value of this option */
static int parse(const struct option *o, const char *text)
{
    char *end;
    long v;

    if (!text)
        return -1;
    if (is_bool(o)) {
        if (!strcmp(text, "true") || !strcmp(text, "1") || !strcmp(text, "on") || !strcmp(text, "yes"))
            return 1;
        if (!strcmp(text, "false") || !strcmp(text, "0") || !strcmp(text, "off") || !strcmp(text, "no"))
            return 0;
        return -1;
    }
    v = strtol(text, &end, 10);
    if (end == text || *end)
        return -1;
    return v < 0 ? 0 : v > option_max(o) ? option_max(o) : (int)v;
}

static void format(const struct option *o, int value, char *out, size_t size)
{
    if (is_bool(o))
        snprintf(out, size, "%s", value ? "true" : "false");
    else
        snprintf(out, size, "%d", value);
}

/* The in-game manager's screen, or 0 (no level yet). */
static uint32_t level_screen(uint32_t index)
{
    uint32_t manager = MEM32(IN_GAME_MANAGER), screens;

    if (!manager || index >= LEVEL_SCREEN_COUNT)
        return 0;
    screens = MEM32(manager + 4u);
    return screens ? MEM32(screens + index * 4u) : 0;
}

static int level_runs(void)
{
#if defined(BRO_MP)     /* [waw-decomp/bro1] 2026-12-15 the campaign's screens and their apply: none in multiplayer, values only kept */
    return 0;
#else
    /* the in-game manager is made at start (0x002A788F), so its screens alone don't say a level runs: the front end's
     * manager is null only in one */
    return !MEM32(FRONT_END_MANAGER) && level_screen(0) && level_screen(1) && MEM32(SOUND_SYSTEM)
           && MEM32(MUSIC_HANDLE);
#endif
}

/* What the game has now (0x003291A0's reads; the crosshair from the pause screen, where the game's page puts it). */
static int game_value(int i)
{
    const struct option *o = &options[i];

    if (o->global == CROSSHAIR_SHOWN && level_screen(0))
        return MEM8(level_screen(0) + PAUSE_CROSSHAIR) != 0;
    switch (o->width) {
    case OPT_BYTE:
        return MEM8(o->global) != 0;
    case OPT_BOOL_INT:
        return MEM32(o->global) != 0;
    default: {
        int32_t v = (int32_t)MEM32(o->global);

        return v < 0 ? 0 : v > option_max(o) ? option_max(o) : (int)v;
    }
    }
}

int bro_game_option_known(const char *key)
{
    return find(key) >= 0;
}

const char *bro_game_option_default(const char *key)
{
    int i = find(key);

    return i >= 0 ? options[i].fallback : NULL;
}

int bro_game_option_get(const char *key, char *out, size_t size)
{
    int i = find(key), v;
    const char *kept;

    if (i < 0)
        return 0;
    start();
    if (pending[i] >= 0)
        v = pending[i];
    else if (level_runs() && kept_in)
        v = game_value(i);
    else if ((kept = bro_setting_text(key, NULL)) != NULL && parse(&options[i], kept) >= 0)
        v = parse(&options[i], kept);
    else
        v = parse(&options[i], options[i].fallback);
    format(&options[i], v, out, size);
    return 1;
}

int bro_game_option_set(const char *key, const char *value)
{
    int i = find(key), v;
    char text[16];

    if (i < 0 || (v = parse(&options[i], value)) < 0)
        return -1;
    start();
    format(&options[i], v, text, sizeof text);
    if (bro_settings_set(key, text) != 0)
        return -1;
    pending[i] = v;
    return 0;
}

/* ---- the game's apply ---------------------------------------------------------------------------------------- */

/* 0x00331340 with esi = the game's Options screen, its values first loaded as 0x003291A0 loads them (without that
 * function's text updates: the screen's texts exist only once its panel was built), then the pending ones over them.
 * The caller's registers and stack are put back after. */
static void apply(void)
{
    uint32_t screen = level_screen(1);
    uint32_t eax = g_eax, ebx = g_ebx, ecx = g_ecx, edx = g_edx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    uint32_t esp = g_esp;
    recomp_func_t fn = recomp_lookup(OPTIONS_APPLY);
    int i;

    if (!fn) {
        fprintf(stderr, "[options] no recompiled function at 0x%08X; the game's options left as they are\n",
                OPTIONS_APPLY);
        return;
    }
    for (i = 0; i < OPTION_COUNT; i++) {
        const struct option *o = &options[i];
        int v = pending[i] >= 0 ? pending[i] : game_value(i);

        if (!o->field)
            MEM32(o->global) = (uint32_t)v;                 /* the layout: the apply reads the profile's */
        else if (o->width == OPT_INT)
            MEM32(screen + o->field) = (uint32_t)v;
        else
            MEM8(screen + o->field) = (uint8_t)v;
    }
    g_esp -= 64u;   /* room between the caller's stack and the game's */
    g_esp &= ~15u;
    g_esp -= 4u;
    MEM32(g_esp) = 0u;      /* the return address; the function's ret takes it off */
    g_esi = screen;
    fn();
    g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    g_esp = esp;
    /* the crosshair goes from the pause screen to the shown one when the game goes on; outside the pause, now */
    MEM8(CROSSHAIR_SHOWN) = MEM8(level_screen(0) + PAUSE_CROSSHAIR);
}

static void take_kept(void)
{
    int i, count = 0;

    for (i = 0; i < OPTION_COUNT; i++) {
        const char *kept = pending[i] < 0 ? bro_setting_text(options[i].key, NULL) : NULL;
        int v = kept ? parse(&options[i], kept) : -1;

        if (v >= 0 && v != game_value(i)) {
            pending[i] = v;
            count++;
        }
    }
    if (count)
        fprintf(stderr, "[options] %d of the game's options from bro.toml's [game]\n", count);
}

void bro_game_options_frame(void)
{
    int i, any = 0;

    start();
    if (!level_runs())
        return;
    if (!kept_in) {
        take_kept();
        kept_in = 1;
    }
    for (i = 0; i < OPTION_COUNT; i++)
        any |= pending[i] >= 0;
    if (any) {
        apply();
        for (i = 0; i < OPTION_COUNT; i++) {
            if (pending[i] >= 0 && game_value(i) != pending[i])
                fprintf(stderr, "[options] %s: the game has %d, not %d\n", options[i].key, game_value(i), pending[i]);
            else if (pending[i] >= 0)       /* [waw-decomp/bro1] 2026-12-08 f2live: the proof's line */
                fprintf(stderr, "[options] %s: the game has %d\n", options[i].key, pending[i]);
            pending[i] = -1;
            seen[i] = game_value(i);
        }
        return;
    }
    /* the game's own page changed one (it applies when it closes): kept, as F2 keeps a cvar the game set */
    for (i = 0; i < OPTION_COUNT; i++) {
        int v = game_value(i);

        if (seen[i] >= 0 && v != seen[i]) {
            char text[16];

            format(&options[i], v, text, sizeof text);
            bro_settings_set(options[i].key, text);
            fprintf(stderr, "[options] the game set %s to %s; kept\n", options[i].key, text);
        }
        seen[i] = v;
    }
}
