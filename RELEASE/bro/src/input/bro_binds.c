/* [acct2-bro] Big Red One port: the keyboard's and the mouse's binds, as CoD3's (owner 2026-11-08 09:18, 09:21: "if
 * you can add binding similar to that of cod3 too that would be great").
 *
 * Each key calls one of the game's own actions, never a controller button the keyboard pretends to press, as CoD3's
 * key binds do (COD_3_WAW_Setup-tool/recomp/src/game/keybinds/model.cpp): the same action ids, the same default keys
 * (World at War's), the same key names (MOUSE1, MWHEELDOWN, SHIFT, CTRL, SPACE, F, ...), up to two keys an action and
 * up to three actions a key. Big Red One registers the same commands as CoD3 (its default.xbe has +attack, +speed,
 * +activate, +reload, +activatereload, +melee, +activatemelee, +grenadeattack, +sprint, +leanleft, +leanright,
 * +leanleftswitchnext, +leanrightswitchnext, +gostand, +moveup, +activatemoveup, +movedown, +prone, +scores,
 * togglecrouch, toggleprone, lowerstance, raisestance, weapnext, weapprev and weapalt). CoD3's smoke grenade,
 * binoculars, hold breath and weapon slots have no command of their own here, so they stay on the controller's
 * buttons ([keys] in bro.toml); CoD3's Shift (sprint / hold breath) is sprint.
 *
 * How the game is told: the command's text goes into the game's command buffer the way Cbuf_AddText (0x002AABB0) puts
 * it there (cmd_text: the data pointer at 0x00935328, its size at 0x0093532C, its length at 0x00935330), and the game
 * runs it at its next Cbuf_Execute. The pad is read from the game's own input code on the game's thread, so nothing
 * runs at the same time. A button action sends "+attack <id> <time>" on the press and "-attack <id> <time>" on the
 * release, each key with an id of its own (two keys are two holders, as two controller buttons are, and letting one go
 * doesn't let go of the other); a one-time action sends its command on the press (a wheel notch is a press). Text that
 * doesn't fit in the buffer waits for the next poll, in order, so no release is lost.
 *
 * The <time> is the game's com_frameTime (0x00947710) when the key changed, as Quake III's key events give it. The
 * game's IN_KeyUp (0x002ABF50) adds "the time since the press" to the button when it gets one; without one it adds half
 * a frame (frame_msec at 0x0092F130, halved), so a held look key kept turning for half a frame after it was let go:
 * 1.1 degrees at 60 fps, 3.5 at 20 (t238, t241). With the time, a hold counts the frames it was held and no more.
 *
 * Only in play: in the game's menus, on loading screens and in movies the keys are the controller's ([keys] in
 * bro.toml: Space A, Escape back, ...) so the menus work as before. In play a key that has an action does only the
 * action (its controller button isn't pressed; bro_binds_claims), and keys without one stay the controller's (WASD
 * move, the arrows look, Return start, Escape back). In play = the game makes commands from the controls (CL_MouseMove
 * flips cl.mouseIndex, 0x0096174C, as raw_mouse in bro_pad.c checks), the world is being drawn (ngl_mesh_world_lists
 * moves; the first test run, t232, found the commands made for a second at start-up, before any level), both within
 * the last 250 ms, and the byte CL_KeyEvent tests with 3 at 0x00934880 (Quake III's cls.keyCatchers: 1 the console, 2 a
 * menu) is clear of both; its changes are logged. BRO_BINDS_CATCHERS=0 leaves that byte out. Leaving play lets go of
 * every held action.
 *
 * Settings, as CoD3's (bro/config/bro.toml):
 *   [binds] fire = "MOUSE1", melee = "V, MOUSE3", usereload = "" (unbound), ...   one line an action, two keys at most
 *   input.binds_kbm = "fire=MOUSE1;aim=MOUSE2;..."   CoD3's own text (cod3.toml's cod3_binds_kbm_p1), so a CoD3 line
 *                                                    works here; [binds] wins over it; actions not given keep CoD3's
 *                                                    defaults unless their key went to another action
 *   input.binds = false                              no action binds: every key is the controller's, as before
 * Key names: CoD3's (SPACE TAB ENTER ESCAPE BACKSPACE SHIFT CTRL ALT CAPSLOCK UPARROW DOWNARROW LEFTARROW RIGHTARROW
 * INS DEL HOME END PGUP PGDN F1-F12 KP_0-KP_9 KP_ENTER SEMICOLON COMMA MOUSE1-MOUSE5 MWHEELUP MWHEELDOWN, letters,
 * digits, = - . / ` [ \ ] '), or SDL's ("Left Ctrl", "Return", ...).
 *
 * [input-port] 2026-11-24: the key names, the action table's rules and the text form are the project's shared
 * inputkit (inputkit/include/inputkit/inputkit.h, the C interface of the code CoD3's binds use), so the two games
 * read a line the same way, word for word. Key codes here are inputkit's (SHIFT, CTRL and ALT are either side's
 * key); SDL's scancodes and mouse buttons are turned into them as the keys are read. ` / ~ and ESCAPE are never
 * bound, as in CoD3.
 *
 * BRO_BINDS_TEST=<ms>:<command>[:<hold ms>],... sends commands as a key would, at times counted in play only (a load
 * in between doesn't count) ("+lookup" is held for <hold ms> from its press, 150 by default, then let go; others are
 * sent once) and logs the view's angles and the world's field of view at each, so a run without a keyboard checks the
 * whole path ("20000:+lookup:2000": the view pitches up for 2 s). */
#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* XBOX_PTR */
#include "bro_binds.h"
#include "inputkit/inputkit.h"
#include "bro_settings.h"
#include "ngl_mesh.h"          /* ngl_mesh_world_lists (in play?), ngl_mesh_world_fov (BRO_BINDS_TEST's log) */

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

#define CMD_TEXT_DATA       0x00935328u     /* cmd_text: the buffer's guest address */
#define CMD_TEXT_SIZE       0x0093532Cu     /* its size */
#define CMD_TEXT_LENGTH     0x00935330u     /* the text in it now */
#define CL_MOUSE_INDEX      0x0096174Cu     /* cl.mouseIndex: CL_MouseMove flips it each command made from the controls */
#define KEY_CATCHERS        0x00934880u     /* cls.keyCatchers (a byte): 1 the console, 2 a menu */
#define CL_VIEW_PITCH       0x00961798u     /* cl.viewangles (for BRO_BINDS_TEST's log) */
#define CL_VIEW_YAW         0x0096179Cu
#define COM_FRAME_TIME      0x00947710u     /* com_frameTime: the frame's time in ms, the base of a key's <time> */
#define PLAY_IDLE_MS        250             /* BRO_BINDS_BY_TIME=1: the old test (ms since the last flip) */
/* [waw-decomp/bro1] 2026-12-01 item J (BRO-FPS-AUDIT addendum 1). Root cause: "in play" asked whether cl.mouseIndex had
 * flipped and the world had been drawn within the last 250 ms of wall time, but both happen once a game frame, so at
 * 4 fps or below play never counted (keys did nothing) and one 250 ms hitch at 5 fps let go of fire, aim, sprint and
 * a cooked grenade. Now: within the last PLAY_IDLE_FRAMES game frames (Com_Frame's count, FRAME_COUNT), whatever
 * they last. A paused game (no flip while frames go on) leaves play after those frames, as before. */
#define FRAME_COUNT         0x008DDA98u     /* +1 a Com_Frame (bro_server_step.c) */
#define PLAY_IDLE_FRAMES    3

/* bro_pad.c's codes for the controller layer's keys: SDL scancodes, and 1000 + an SDL mouse button. */
#define PAD_MOUSE_BASE      1000
#define KEY_ID_BASE         3000            /* + the key's inputkit code: the key's id in "+attack <id>" */

#define SLOTS               IK_SLOTS        /* keys an action (CoD3's kSlots) */

enum delivery { BUTTON, ONCE };

static const struct action {
    const char *id;
    enum delivery delivery;
    const char *command;
    const char *defaults;           /* CoD3's: up to two key names, comma-separated */
} actions[] = {
    /* Combat */
    { "fire", BUTTON, "attack", "MOUSE1" },
    { "aim", BUTTON, "speed", "MOUSE2" },
    { "use", BUTTON, "activate", "F" },
    { "reload", BUTTON, "reload", "R" },
    { "usereload", BUTTON, "activatereload", "" },
    { "melee", BUTTON, "melee", "V,MOUSE3" },
    { "usemelee", BUTTON, "activatemelee", "" },
    { "frag", BUTTON, "grenadeattack", "G" },
    { "sprint", BUTTON, "sprint", "SHIFT" },
    { "leanleft", BUTTON, "leanleft", "Q" },
    { "leanright", BUTTON, "leanright", "E" },
    { "leanleftnext", BUTTON, "leanleftswitchnext", "" },
    { "leanrightnext", BUTTON, "leanrightswitchnext", "" },
    /* Stance */
    { "jump", BUTTON, "gostand", "SPACE" },
    { "moveup", BUTTON, "moveup", "" },
    { "usemoveup", BUTTON, "activatemoveup", "" },
    { "crouch", ONCE, "togglecrouch", "C" },
    { "crouchhold", BUTTON, "movedown", "" },
    { "prone", ONCE, "toggleprone", "CTRL" },
    { "pronehold", BUTTON, "prone", "" },
    { "lowerstance", ONCE, "lowerstance", "" },
    { "raisestance", ONCE, "raisestance", "" },
    /* Weapons */
    { "weapnext", ONCE, "weapnext", "MWHEELDOWN" },
    { "weapprev", ONCE, "weapprev", "MWHEELUP" },
    { "weapalt", ONCE, "weapalt", "" },
    /* General */
    { "scores", BUTTON, "scores", "" },
};
#define ACTION_COUNT ((int)(sizeof actions / sizeof actions[0]))

static struct {
    int ready, on;
    ik_binds *binds;                /* the actions' keys (inputkit) */
    int keys[64][SLOTS];            /* per action, its keys' inputkit codes (0: none), from binds */
    int down[IK_KEY_CODE_COUNT];    /* per key code: held at the last poll */
    int check_catchers;
} b;

static atomic_int wheel_up_notches, wheel_down_notches;

/* Text for the command buffer that didn't fit yet, in order. */
static char pending[4096];
static size_t pending_length;

static long long now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static float mem_float(uint32_t address)
{
    union { uint32_t bits; float value; } v;

    v.bits = MEM32(address);
    return v.value;
}

static void let_go_of_everything(void);

static int action_by_id(const char *id)
{
    for (int a = 0; a < ACTION_COUNT; a++)
        if (!strcasecmp(id, actions[a].id))
            return a;
    return -1;
}

/* Whether any action has this key now (inputkit code). */
static int key_has_action(int code)
{
    int found[IK_MAX_ACTIONS_PER_KEY];

    return code > 0 && ik_binds_actions_of_key(b.binds, (uint16_t)code, found, IK_MAX_ACTIONS_PER_KEY) > 0;
}

/* Appends "id=keys;" to text (size bytes), when it fits. */
static void add_entry(char *text, size_t size, const char *id, const char *keys)
{
    size_t used = strlen(text);

    snprintf(text + used, size - used, "%s=%s;", id, keys);
}

/* One text in CoD3's form for inputkit: input.binds_kbm's entries for Big Red One's actions (CoD3's others, smoke,
 * binoculars, the vehicles' ..., are left out quietly, as before), each replaced by a [binds] line where there is
 * one. Actions neither names keep their defaults unless their key went to another action (inputkit's Parse, CoD3's
 * rule). */
static void combined_text(char *text, size_t size)
{
    const char *kbm = bro_setting_text("input.binds_kbm", "BRO_BINDS_KBM");
    const char *line[ACTION_COUNT];
    char key[48];
    int a;

    text[0] = '\0';
    for (a = 0; a < ACTION_COUNT; a++) {
        snprintf(key, sizeof key, "binds.%s", actions[a].id);
        line[a] = bro_setting_text(key, NULL);
        /* a ; or = would end the entry early and start another: refused here, as one key name never has them */
        if (line[a] && (strchr(line[a], ';') || strchr(line[a], '='))) {
            fprintf(stderr, "[binds] %s: \"%s\" isn't a list of keys; left out\n", key, line[a]);
            line[a] = NULL;
        }
    }
    if (kbm && *kbm) {
        char *copy = strdup(kbm), *entry, *save = NULL;

        for (entry = strtok_r(copy, ";", &save); entry; entry = strtok_r(NULL, ";", &save)) {
            char *equals = strchr(entry, '=');

            if (!equals)
                continue;
            *equals = '\0';
            while (*entry == ' ')
                entry++;
            a = action_by_id(entry);
            if (a >= 0 && !line[a])
                add_entry(text, size, actions[a].id, equals + 1);
        }
        free(copy);
    }
    for (a = 0; a < ACTION_COUNT; a++)
        if (line[a])
            add_entry(text, size, actions[a].id, line[a]);
}

static void read_binds(void)
{
    static ik_action table[ACTION_COUNT];
    char text[4096];
    int a, notes;

    b.ready = 1;
    b.on = bro_setting_bool("input.binds", "BRO_BINDS", 1);
    b.check_catchers = bro_setting_bool("input.binds_menu_check", "BRO_BINDS_CATCHERS", 1);
    if (!b.on) {
        fprintf(stderr, "[binds] off (input.binds): every key is the controller's\n");
        return;
    }
    let_go_of_everything();         /* what is held goes with the old keys (bro_binds_reload while in play) */
    if (!b.binds) {
        for (a = 0; a < ACTION_COUNT; a++) {
            table[a].id = actions[a].id;
            table[a].label = actions[a].id;
            table[a].kind = 0;
            table[a].defaults = actions[a].defaults;
        }
        b.binds = ik_binds_new(table, ACTION_COUNT, "input.binds_kbm / [binds]");
    }
    combined_text(text, sizeof text);
    notes = ik_binds_parse(b.binds, text);
    for (int i = 0; i < notes; i++)
        fprintf(stderr, "[binds] %s\n", ik_binds_note(b.binds, i));
    for (a = 0; a < ACTION_COUNT; a++)
        for (int s = 0; s < SLOTS; s++)
            b.keys[a][s] = ik_binds_key(b.binds, a, s);
    fprintf(stderr, "[binds] in play the keys do CoD3's actions:");
    for (a = 0; a < ACTION_COUNT; a++)
        if (b.keys[a][0])
            fprintf(stderr, " %s", actions[a].id);
    fprintf(stderr, " (bro.toml [binds]); in menus they are the controller's\n");
}

/* Puts text into the game's command buffer as Cbuf_AddText does, after what is still waiting. */
static void flush_pending(void)
{
    uint32_t data = MEM32(CMD_TEXT_DATA);
    int32_t size = (int32_t)MEM32(CMD_TEXT_SIZE), length = (int32_t)MEM32(CMD_TEXT_LENGTH);

    if (!pending_length || !data || size <= 0 || length < 0)
        return;
    if (length + (int32_t)pending_length >= size)
        return;                     /* no room this time: the next poll */
    /* [acct2-ocr] 2026-11-12 (written by acct2-bro): the cast, which the Windows build needs */
    memcpy((void *)(uintptr_t)XBOX_PTR(data + (uint32_t)length), pending, pending_length);
    MEM32(CMD_TEXT_LENGTH) = (uint32_t)(length + (int32_t)pending_length);
    pending_length = 0;
}

static void send_text(const char *text)
{
    static int logged;
    size_t n = strlen(text);

    if (pending_length + n >= sizeof pending) {
        fprintf(stderr, "[binds] the command buffer is full; \"%.*s\" dropped\n", (int)n - 1, text);
        return;
    }
    memcpy(pending + pending_length, text, n);
    pending_length += n;
    if (logged < 200) {
        logged++;
        fprintf(stderr, "[binds] %.*s\n", (int)n - 1, text);
    }
}

/* The time a key's press or release goes with: the game's com_frameTime now (see the top of this file). */
static uint32_t key_time(void)
{
    return MEM32(COM_FRAME_TIME);
}

static void send_action(int a, int code, int pressed)
{
    char text[64];

    if (actions[a].delivery == BUTTON)
        snprintf(text, sizeof text, "%c%s %d %u\n", pressed ? '+' : '-', actions[a].command, KEY_ID_BASE + code,
                 (unsigned)key_time());
    else if (pressed)
        snprintf(text, sizeof text, "%s\n", actions[a].command);
    else
        return;
    send_text(text);
}

/* A key went down or up: every action it has. */
static void key_changed(int code, int pressed)
{
    for (int a = 0; a < ACTION_COUNT; a++)
        for (int s = 0; s < SLOTS; s++)
            if (b.keys[a][s] == code)
                send_action(a, code, pressed);
}

static void let_go_of_everything(void)
{
    for (int code = 0; code < (int)(sizeof b.down / sizeof b.down[0]); code++)
        if (b.down[code]) {
            b.down[code] = 0;
            key_changed(code, 0);
        }
}

/* [f2-menus] 2026-11-11 input.binds, input.binds_kbm and binds.* read again at the next poll (bro_pad.c's
 * bro_pad_reload, on the game's thread, so nothing races the poll). */
void bro_binds_reload(void)
{
    b.ready = 0;
}

int bro_binds_in_play(void)
{
    static uint32_t last_slot = 2, last_world;
    static uint32_t last_slot_f = 2, last_world_f, flip_frame, world_frame;   /* [waw-decomp/bro1] 2026-12-01 J */
    static int by_frames = -1, primed;
    const uint32_t frame = MEM32(FRAME_COUNT);
    static long long last_flip_ms, last_world_ms = -1000000;
    static int last_catchers = -1, last_in_play = -1;
    uint32_t slot = MEM32(CL_MOUSE_INDEX) & 1u, world = ngl_mesh_world_lists();
    int catchers = MEM8(KEY_CATCHERS), in_play;
    long long now = now_ms();

    if (!b.ready)
        read_binds();
    if (slot != last_slot) {
        last_slot = slot;
        last_flip_ms = now;
    }
    if (world != last_world) {
        last_world = world;
        last_world_ms = now;
    }
    if (catchers != last_catchers) {
        fprintf(stderr, "[binds] key catchers 0x%02X (1: the console, 2: a menu)\n", catchers);
        last_catchers = catchers;
    }
    if (by_frames < 0) {
        const char *v = getenv("BRO_BINDS_BY_TIME");

        by_frames = !(v && v[0] == '1');
    }
    if (!primed) {      /* the first look is not a flip or a drawn world: counted as long ago (J run 12-01: in play
                         * for 9 s at start-up while the front end loaded, before any command or world) */
        primed = 1;
        last_slot_f = slot;
        last_world_f = world;
        flip_frame = world_frame = frame - 1000u;
    }
    if (slot != last_slot_f) {
        last_slot_f = slot;
        flip_frame = frame;
    }
    if (world != last_world_f) {
        last_world_f = world;
        world_frame = frame;
    }
    in_play = b.on && (by_frames ? frame - flip_frame <= PLAY_IDLE_FRAMES && frame - world_frame <= PLAY_IDLE_FRAMES
                                 : now - last_flip_ms <= PLAY_IDLE_MS && now - last_world_ms <= PLAY_IDLE_MS) &&
              (!b.check_catchers || !(catchers & 3));
    if (in_play != last_in_play) {
        fprintf(stderr, "[binds] %s\n", in_play ? "in play: the keys do their actions"
                                                : "not in play: the keys are the controller's");
        if (!in_play)
            let_go_of_everything();
        last_in_play = in_play;
    }
    return in_play;
}

int bro_binds_claims(int pad_code)
{
    int code;

    if (pad_code <= 0)
        return 0;
    code = pad_code >= PAD_MOUSE_BASE ? ik_key_from_sdl_mouse_button(pad_code - PAD_MOUSE_BASE)
                                      : ik_key_from_sdl_scancode(pad_code);
    return key_has_action(code);
}

#if defined(BRO_HAVE_SDL3)
/* The wheel's notches, as they come (SDL calls this where the events are queued). A high-resolution wheel's small
 * steps add up to whole notches. */
static bool SDLCALL wheel_watch(void *userdata, SDL_Event *event)
{
    static float rest;

    (void)userdata;
    if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        float y = event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event->wheel.y : event->wheel.y;

        rest += y;
        while (rest >= 1.0f) {
            atomic_fetch_add(&wheel_up_notches, 1);
            rest -= 1.0f;
        }
        while (rest <= -1.0f) {
            atomic_fetch_add(&wheel_down_notches, 1);
            rest += 1.0f;
        }
    }
    return true;
}

/* Every key held now, by inputkit code: SDL's keyboard state and mouse buttons turned into inputkit's codes (both
 * shift keys are SHIFT, as CoD3's are). The mouse's buttons count only with the window focused. */
static void keys_held(int *held, const bool *keys, uint32_t mouse, int focused)
{
    memset(held, 0, sizeof(int) * IK_KEY_CODE_COUNT);
    for (int sc = 1; sc < SDL_SCANCODE_COUNT; sc++)
        if (keys[sc])
            held[ik_key_from_sdl_scancode(sc)] = 1;
    for (int button = 1; focused && button <= 5; button++)
        if (mouse & SDL_BUTTON_MASK(button))
            held[ik_key_from_sdl_mouse_button(button)] = 1;
    held[IK_NO_KEY] = 0;
}
#endif

/* BRO_BINDS_TEST: commands at set times, counted in play only. */
static void run_test(int in_play)
{
    static int parsed;
    static struct { long long at, hold, pressed; char command[40]; int state; } steps[32];
    static int count;
    static long long played, last_poll = -1;     /* ms in play so far; the last poll in play */
    long long t, now;

    if (!parsed) {
        const char *spec = getenv("BRO_BINDS_TEST");
        char *copy, *entry, *save = NULL;

        parsed = 1;
        if (!spec || !*spec)
            return;
        copy = strdup(spec);
        for (entry = strtok_r(copy, ",", &save); entry && count < 32; entry = strtok_r(NULL, ",", &save)) {
            char *command, *hold;

            steps[count].at = strtoll(entry, &command, 10);
            if (*command != ':')
                continue;
            command++;
            hold = strchr(command, ':');
            steps[count].hold = 150;
            if (hold) {
                *hold++ = '\0';
                steps[count].hold = strtoll(hold, NULL, 10);
            }
            snprintf(steps[count].command, sizeof steps[count].command, "%s", command);
            steps[count].state = 0;
            count++;
        }
        free(copy);
        fprintf(stderr, "[binds] BRO_BINDS_TEST: %d steps, counted in play only\n", count);
    }
    now = now_ms();
    if (!count || !in_play) {
        last_poll = -1;
        return;
    }
    if (last_poll >= 0)
        played += now - last_poll;
    last_poll = now;
    t = played;
    for (int i = 0; i < count; i++) {
        char text[64];
        int button = steps[i].command[0] == '+';

        if (steps[i].state == 0 && t >= steps[i].at) {
            snprintf(text, sizeof text, "%s %d %u\n", steps[i].command, KEY_ID_BASE + 999, (unsigned)key_time());
            if (!button)
                snprintf(text, sizeof text, "%s\n", steps[i].command);
            send_text(text);   /* [acct2-bro] 2026-11-28 bro1128 S2: a level command goes to SV_Map_f's stand-in */
            steps[i].state = 1;
            steps[i].pressed = t;
            fprintf(stderr, "[binds] test %lld ms: %s; view pitch %.2f yaw %.2f, world fov %.1f\n", t,
                    steps[i].command, mem_float(CL_VIEW_PITCH), mem_float(CL_VIEW_YAW), ngl_mesh_world_fov());
        } else if (steps[i].state == 1 && (!button || t >= steps[i].pressed + steps[i].hold)) {
            if (button) {
                snprintf(text, sizeof text, "-%s %d %u\n", steps[i].command + 1, KEY_ID_BASE + 999,
                         (unsigned)key_time());
                send_text(text);
            }
            steps[i].state = 2;
            fprintf(stderr, "[binds] test %lld ms: %s let go; view pitch %.2f yaw %.2f, world fov %.1f\n", t,
                    steps[i].command, mem_float(CL_VIEW_PITCH), mem_float(CL_VIEW_YAW), ngl_mesh_world_fov());
        }
    }
}

void bro_binds_poll(const void *keys_state, uint32_t mouse, int focused)
{
    int in_play = bro_binds_in_play();

    flush_pending();
    run_test(in_play);
#if defined(BRO_HAVE_SDL3)
    {
        static int watching;
        const bool *keys = (const bool *)keys_state;

        if (!watching) {
            watching = 1;
            SDL_AddEventWatch(wheel_watch, NULL);
        }
        if (b.on && in_play && keys) {
            static int held[IK_KEY_CODE_COUNT];

            keys_held(held, keys, mouse, focused);
            /* [input-port] 2026-11-24: each key once, not once per action slot it is in (a key on two actions
             * changed once, but was looked at twice) */
            for (int code = 1; code < IK_KEY_CODE_COUNT; code++) {
                if (code == IK_WHEEL_UP || code == IK_WHEEL_DOWN || held[code] == b.down[code])
                    continue;
                if (!key_has_action(code) && !b.down[code])
                    continue;
                b.down[code] = held[code];
                key_changed(code, held[code]);
            }
        }
        {
            int up = atomic_exchange(&wheel_up_notches, 0), down = atomic_exchange(&wheel_down_notches, 0);

            for (; b.on && in_play && focused && up > 0; up--) {
                key_changed(IK_WHEEL_UP, 1);
                key_changed(IK_WHEEL_UP, 0);
            }
            for (; b.on && in_play && focused && down > 0; down--) {
                key_changed(IK_WHEEL_DOWN, 1);
                key_changed(IK_WHEEL_DOWN, 0);
            }
        }
    }
#else
    (void)keys_state;
    (void)mouse;
    (void)focused;
#endif
    flush_pending();
}

int bro_binds_aim_held(void)
{
    int a = action_by_id("aim");

    for (int s = 0; a >= 0 && s < SLOTS; s++) {
        int code = b.keys[a][s];

        if (code > 0 && code < (int)(sizeof b.down / sizeof b.down[0]) && b.down[code])
            return 1;
    }
    return 0;
}

/* [waw-decomp/bro1] 2026-12-01 key prompts (bro_key_prompts.c): an action's first key by inputkit's name ("F",
 * "MOUSE1", "SPACE"), "" when it has none, the binds are off or not read yet. */
const char *bro_binds_action_key(const char *id)
{
    static char name[32];
    int a = action_by_id(id);

    if (!b.ready || !b.on || a < 0 || b.keys[a][0] <= 0)
        return "";
    snprintf(name, sizeof name, "%s", ik_key_name((uint16_t)b.keys[a][0]));
    return name;
}
