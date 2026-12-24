/* [waw-decomp/bro1] 2026-12-01 Big Red One port: the game's button prompts show the player's keys while the keyboard
 * or the mouse was used last (owner: "in-game hints/prompts should show the right button for the player's input").
 * Design, hook and tests: O/proof/PROOF-hint-glyphs.md; the game's side: O/proof/HINT-INVENTORY.md.
 *
 * How the game makes a prompt. Its text says "[USE]" or "[PRESS_USE]"; the resolver 0x0032EED0 (cdecl, the token
 * at [esp+4], ret 4; reached through a vtable) asks 0x002B3450 which controller button the command (+activate) is on
 * and returns that button's `~token` ("~square"), or "Press ~square" (INGAME_PRESS_*). The UI line layout
 * (UITextLine_LayoutTokens 0x003207F0) turns each `~token` into one character of the button font
 * i_button_icons_xb_<lang> (UI_TranslateButtonToken 0x00315620: ~cross '"', ~square '#', ...), and that character
 * is drawn on its own (nglListAddText with the icon font: ngl_font.c add_text).
 *
 * So the prompt is one character in the text all the way, and two notes are enough to draw a key in its place:
 *   - here, after the original resolver: which action the [ACTION] named, by the character its `~token` becomes
 *     ('#' -> "use"); the game's text and layout are not touched;
 *   - in ngl_font.c, when that character is drawn (or measured) in the icon font: the action's key from
 *     bro_binds.c ([binds] / input.binds_kbm), drawn as a cap by the port (ngl_font.c key_cap).
 * A `~token` written into the text itself (the menus' "~cross Select", no [ACTION]) has no action: its key is the
 * one bro_pad.c's [keys] gives that controller button (Space for A, Escape for B, Return for Start, ...), which is
 * what the keyboard does in the menus.
 *
 * The device: the last one used wins (bro_pad.c reports each poll). A controller counts from a button, a trigger or
 * a stick pushed past half way (a resting stick's drift doesn't); the keyboard and the mouse from a key, a button or
 * the mouse moving. Before any input: the controller if one is open, else the keyboard.
 *
 * Setting: input.key_prompts (BRO_KEY_PROMPTS), true: see the proof for why this is on (it fixes prompts that show
 * a controller's button to a player without one). false: the game's own glyphs always. BRO_PROMPT_DEVICE=kbm|pad
 * fixes the device for screenshot tests. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* XBOX_PTR */
#include "bro_key_prompts.h"
#include "bro_settings.h"

void sub_0032EED0_lifted(void);     /* the game's own resolver (the recompiler's name for it) */

/* bro_binds.c / bro_pad.c: the keys (inputkit's names), "" for none */
const char *bro_binds_action_key(const char *action);
const char *bro_pad_button_key(const char *button);

#define MAX_TOKEN       32
#define FIRST_CODE      33
#define LAST_CODE       49

/* UI_TranslateButtonToken's pairs (0x00315620, recomp_0059.c:18381..18761), with the controller input bro_pad.c
 * names that button ([keys]); "updown" and the like are two or four of them. */
static const struct {
    const char *token;
    unsigned char code;
    const char *buttons;    /* bro_pad.c button names, '/'-separated */
} tokens[] = {
    { "cross", '"', "a" },          { "circle", '%', "b" },         { "menu_back", '%', "b" },
    { "square", '#', "x" },         { "triangle", '$', "y" },       { "l2", '&', "lt" },
    { "r2", '!', "rt" },            { "r1", '\'', "white" },        { "l1", '(', "black" },
    { "gc_z", '(', "black" },       { "start", '-', "start" },      { "select", '1', "back" },
    { "forward", ')', "up" },       { "back", ',', "down" },        { "left", '+', "left" },
    { "right", '*', "right" },      { "updown", '/', "up/down" },   { "both_lr", '.', "left/right" },
    { "navig_all", '0', "up/down/left/right" },
};
#define TOKEN_COUNT ((int)(sizeof tokens / sizeof tokens[0]))

/* sub_0032EED0's [ACTION] names (HINT-INVENTORY.md section 1) and bro_binds.c's actions for them, best first (the
 * second where the first is unbound by default: CoD3's binds have no key on moveup / lowerstance / the lean
 * switches). START and SELECT have no action: the controller's Start and Back keys ([keys]). */
static const struct {
    const char *name;
    const char *actions[2];
} commands[] = {
    { "USE", { "use", "usereload" } },          { "ACTIVATE", { "use", "usereload" } },
    { "ATTACK", { "fire", NULL } },             { "AIM", { "aim", NULL } },
    { "TOGGLE_AIM", { "aim", NULL } },          { "MELEE", { "melee", "usemelee" } },
    { "GRENADE", { "frag", NULL } },            { "SPRINT", { "sprint", NULL } },
    { "RELOAD", { "reload", "usereload" } },    { "STANCE_UP", { "moveup", "jump" } },
    { "STANCE_DOWN", { "lowerstance", "crouch" } },
    { "WEAPON_SWAP", { "weapnext", NULL } },    { "LEAN_LEFT", { "leanleftnext", "leanleft" } },
    { "LEAN_RIGHT", { "leanrightnext", "leanright" } },
    { "SELECT", { NULL, NULL } },               { "START", { NULL, NULL } },
};
#define COMMAND_COUNT ((int)(sizeof commands / sizeof commands[0]))

static struct {
    int on;                     /* input.key_prompts: -1 not read yet */
    int forced;                 /* BRO_PROMPT_DEVICE: -1 none, 0 pad, 1 kbm */
    int keys;                   /* the last device: -1 unknown, 0 the controller, 1 the keyboard or mouse */
    int command[LAST_CODE + 1]; /* per icon character: the commands[] index its [ACTION] last named, or -1 */
    int logged;
} s = { -1, -1, -1, { 0 }, 0 };

static void read_settings(void)
{
    const char *device = getenv("BRO_PROMPT_DEVICE");

    s.on = bro_setting_bool("input.key_prompts", "BRO_KEY_PROMPTS", 1);
    s.forced = device && !strcmp(device, "kbm") ? 1 : device && !strcmp(device, "pad") ? 0 : -1;
    for (int c = 0; c <= LAST_CODE; c++)
        s.command[c] = -1;
    fprintf(stderr, "[prompts] input.key_prompts %s%s\n", s.on ? "on: the keys while the keyboard or mouse is used"
            : "off: the game's own glyphs", s.forced < 0 ? "" : s.forced ? " (BRO_PROMPT_DEVICE=kbm)"
            : " (BRO_PROMPT_DEVICE=pad)");
}

void bro_key_prompts_input(int pad_used, int kbm_used, int controller_open)
{
    int was = s.keys;

    if (s.on < 0)
        read_settings();
    if (s.keys < 0)
        s.keys = !controller_open;
    if (pad_used && !kbm_used)
        s.keys = 0;
    else if (kbm_used && !pad_used)
        s.keys = 1;
    if (s.keys != was && s.on)
        fprintf(stderr, "[prompts] the %s was used last: %s\n", s.keys ? "keyboard or mouse" : "controller",
                s.keys ? "prompts show its keys" : "the game's own glyphs");
}

/* [waw-decomp/bro1] 2026-12-01 M8: the last device whatever input.key_prompts says (the sticky-aim gate reads it
 * through bro_pad_kbm_in_use): -1 before the first poll, 0 the controller, 1 the keyboard or mouse. */
int bro_key_prompts_last_device(void)
{
    return s.keys;
}

int bro_key_prompts_keys_now(void)
{
    if (s.on < 0)
        read_settings();
    if (!s.on)
        return 0;
    return s.forced >= 0 ? s.forced : s.keys == 1;
}

/* "[PRESS_USE]" / "[USE]" / "PRESS_USE" -> the commands[] index, or -1. */
static int command_of(const char *token)
{
    char name[MAX_TOKEN];
    size_t n = 0;

    if (*token == '[')
        token++;
    if (!strncmp(token, "PRESS_", 6))
        token += 6;
    while (token[n] && token[n] != ']' && n + 1 < sizeof name) {
        name[n] = token[n];
        n++;
    }
    name[n] = '\0';
    for (int i = 0; i < COMMAND_COUNT; i++)
        if (!strcmp(name, commands[i].name))
            return i;
    return -1;
}

/* The icon character of the first `~token` in text ("Press ~square" -> '#'), or 0. */
static unsigned char code_in(const char *text)
{
    const char *tilde = strchr(text, '~');

    if (!tilde)
        return 0;
    tilde++;
    for (int i = 0; i < TOKEN_COUNT; i++) {
        size_t n = strlen(tokens[i].token);
        char after = tilde[n];

        if (!strncmp(tilde, tokens[i].token, n) && !(after >= 'a' && after <= 'z') && after != '_' &&
            !(after >= '0' && after <= '9'))
            return tokens[i].code;
    }
    return 0;
}

/* [waw-decomp/bro1] 2026-12-01 the glyph suite's settings' generation (bro_key_prompts.h): 1 at start, one up each
 * time the F2 rows change one. */
static volatile unsigned glyph_generation = 1;

void bro_key_prompts_glyph_reload(void)
{
    glyph_generation++;
}

unsigned bro_key_prompts_glyph_generation(void)
{
    return glyph_generation;
}

/* [waw-decomp/bro1] 2026-12-01 glyphkit (ngl_font.c, INTEGRATION.md "Big Red One"): interface.glyph_suite
 * (BRO_GLYPH_SUITE, false; the earlier input.glyphkit / BRO_GLYPHKIT still turns it on, as an old name). True: the
 * button font's characters, the stick clicks and the menus' footer buttons are drawn as glyphkit's pictures; false
 * (or a build without glyphkit, BRO_HAVE_GLYPHKIT): the game's glyphs and the key caps, as before. Read again when the
 * F2 row changes it (the generation). */
int bro_key_prompts_glyphkit(void)
{
#if defined(BRO_HAVE_GLYPHKIT)
    static int on = -1;
    static unsigned read_at;

    if (on < 0 || read_at != glyph_generation) {
        const int was = on;

        read_at = glyph_generation;
        on = bro_setting_bool("interface.glyph_suite", "BRO_GLYPH_SUITE", 0) ||
             bro_setting_bool("input.glyphkit", "BRO_GLYPHKIT", 0);
        if (on != was)
            fprintf(stderr, "[prompts] interface.glyph_suite %s\n", on
                    ? "on: glyphkit's button pictures, ~l3 / ~r3 and the menu footers as pictures"
                    : "off: the game's glyphs (and the key caps)");
    }
    return on;
#else
    return 0;
#endif
}

/* [waw-decomp/bro1] 2026-12-01 glyphkit: ~l3 / ~r3 have no character in the button font, so the resolver gives words
 * for them (sub_0032EED0 at 0x0032F563 / 0x0032F585: "~l3" -> Loc_GetString("INGAME_L3_XBOX"-like key at
 * 0x0082D3F0), "~r3" -> the key at 0x0082D3DC; Loc_GetString 0x0029D5F0 takes the key in esi). With input.glyphkit
 * on, a result that is those words becomes a one-character string, BRO_PROMPT_L3 / _R3, which ngl_font.c draws as
 * glyphkit's L3 / R3 picture (or the key, on the keyboard). The words of the other paths (0x0082D404 / 0x0082D434,
 * the sticks) are left alone. */
#define LOC_GET_STRING      0x0029D5F0u
#define L3_WORDS_KEY        0x0082D3F0u
#define R3_WORDS_KEY        0x0082D3DCu
#define LOC_RETURN_ADDRESS  0x0032F57Fu     /* the resolver's own return point after its Loc_GetString */

void sub_0029D5F0(void);

static int stick_click_command[2] = { -1, -1 };     /* the commands[] index each of L3 / R3 last stood for */

static uint32_t loc_words(uint32_t key)
{
    const uint32_t eax = g_eax, ebx = g_ebx, ecx = g_ecx, edx = g_edx, esi = g_esi, edi = g_edi, esp = g_esp;
    uint32_t words;

    g_esi = key;
    g_esp -= 4u;
    MEM32(g_esp) = LOC_RETURN_ADDRESS;
    sub_0029D5F0();                 /* pops its return address */
    words = g_eax;
    g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx; g_esi = esi; g_edi = edi; g_esp = esp;
    return words;
}

static void stick_click_as_picture(int command)
{
    static uint32_t strings;        /* two guest strings: BRO_PROMPT_L3, BRO_PROMPT_R3 */
    const uint32_t result = g_eax;

    for (int k = 0; k < 2; k++) {
        const uint32_t words = loc_words(k ? R3_WORDS_KEY : L3_WORDS_KEY);

        if (!words || (words != result && strcmp((const char *)XBOX_PTR(words), (const char *)XBOX_PTR(result))))
            continue;
        if (!strings) {
            strings = xbox_HeapAlloc(16, 16);
            if (!strings)
                return;
            MEM8(strings) = BRO_PROMPT_L3;
            MEM8(strings + 1u) = 0;
            MEM8(strings + 8u) = BRO_PROMPT_R3;
            MEM8(strings + 9u) = 0;
        }
        stick_click_command[k] = command;
        g_eax = strings + (k ? 8u : 0u);
        return;
    }
}

void bro_ui_resolve_action_token(void)
{
    uint32_t token = MEM32(g_esp + 4u);
    char name[MAX_TOKEN] = "";
    int command;
    unsigned char code;

    if (s.on < 0)
        read_settings();
    if (token)
        snprintf(name, sizeof name, "%s", (const char *)XBOX_PTR(token));
    sub_0032EED0_lifted();              /* pops its return address and its argument (ret 4) */
    if (g_eax && name[0] && bro_key_prompts_glyphkit() && !code_in((const char *)XBOX_PTR(g_eax)))
        stick_click_as_picture(command_of(name));   /* [waw-decomp/bro1] 2026-12-01 glyphkit: ~l3 / ~r3 */
    if (!s.on || !g_eax || !name[0])
        return;
    command = command_of(name);
    code = code_in((const char *)XBOX_PTR(g_eax));
    if (command < 0 || code < FIRST_CODE || code > LAST_CODE)
        return;
    if (s.command[code] != command && s.logged < 64) {
        s.logged++;
        fprintf(stderr, "[prompts] %s -> \"%.24s\": icon '%c' is %s\n", name, (const char *)XBOX_PTR(g_eax), code,
                commands[command].actions[0] ? commands[command].actions[0] : "the controller's key");
    }
    s.command[code] = command;
}

/* Appends the [keys] key of each '/'-separated controller button ("up/down" -> "1/2"); 0 if one has none. */
static int button_keys(const char *buttons, char *out, size_t size)
{
    char list[48], *button, *save = NULL;
    size_t used = 0;

    snprintf(list, sizeof list, "%s", buttons);
    out[0] = '\0';
    for (button = strtok_r(list, "/", &save); button; button = strtok_r(NULL, "/", &save)) {
        const char *key = bro_pad_button_key(button);

        if (!key || !*key)
            return 0;
        used += (size_t)snprintf(out + used, used < size ? size - used : 0, "%s%s", used ? "/" : "", key);
        if (used >= size)
            return 0;
    }
    return out[0] != '\0';
}

int bro_key_prompts_name(unsigned char c, char *out, size_t size)
{
    int command;

    if (out && size && (c == BRO_PROMPT_L3 || c == BRO_PROMPT_R3)) {    /* [waw-decomp/bro1] 2026-12-01 */
        const int k = c == BRO_PROMPT_R3;

        out[0] = '\0';
        command = s.on > 0 ? stick_click_command[k] : -1;
        for (int i = 0; command >= 0 && i < 2 && commands[command].actions[i]; i++) {
            const char *key = bro_binds_action_key(commands[command].actions[i]);

            if (key && *key) {
                snprintf(out, size, "%s", key);
                return 1;
            }
        }
        return button_keys(k ? "rthumb" : "lthumb", out, size);
    }
    if (!out || !size || c < FIRST_CODE || c > LAST_CODE)
        return 0;
    out[0] = '\0';
    command = s.on > 0 ? s.command[c] : -1;
    if (command >= 0) {
        for (int i = 0; i < 2 && commands[command].actions[i]; i++) {
            const char *key = bro_binds_action_key(commands[command].actions[i]);

            if (key && *key) {
                snprintf(out, size, "%s", key);
                return 1;
            }
        }
    }
    for (int i = 0; i < TOKEN_COUNT; i++)
        if (tokens[i].code == c)
            return button_keys(tokens[i].buttons, out, size);
    return 0;
}
