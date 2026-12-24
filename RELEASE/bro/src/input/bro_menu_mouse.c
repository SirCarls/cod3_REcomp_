/* Big Red One: the mouse in the game's own menus.
 *
 * [waw-decomp/bro1] 2026-11-25, input.menu_mouse (BRO_MENU_MOUSE, false; a new player option, so off by default).
 * The layout of the game's menu objects is from the CoD2-BRO-Native-Loader's notes (src/engine/client/ui_menu.h and
 * runtime/loader/patches.cpp, GPL: read for the facts only, none of its code is used) and checked against the
 * recompiled code (lift4/gen) and the default.xbe's vtables.
 *
 * The UI is run by three screen managers, each a pointer: the front end 0x0095F8F8 (null in a level), the in-game one
 * 0x0095F8FC (the pause menu; the HUD is a screen without items) and the dialogs 0x0095F900. Every frame each one reads
 * the pad (UIScreenMgr_HandleInput 0x0031FC10, the manager in ecx) and hands the first new press to its active screen.
 *   manager: +0x04 the screens, +0x0C the active one (-1 none)
 *   screen (a menu): +0x04 the items, +0x22 the selection (int16), +0x26 the item count (int16), +0x30 locked (while
 *     it moves), +0x31 plays the move sound; vtable +0x10 the move sound, +0x88 select (index, 1) (thiscall)
 *   item: +0x08 / +0x0A / +0x0C / +0x0E the neighbour up / down / left / right (int16, -1 none), +0x10 its text
 *   text (vtable 0x008298B8; the multi-line one 0x0082A450): +0x10 bit 2 shown, +0x2C x and +0x30 y in 640 x 480,
 *     +0x5C the alignment (0x10 left, 0x20 right, else centred; 0x40 top, 0x80 bottom, else centred); vtable +0x3C
 *     draws it (UITextBase_Draw 0x00321160), +0xD0 / +0xD4 its width / height (thiscall, float in st0)
 * So: every text drawn is dated by the frame (bro_ui_text_draw). Before each manager reads the pad
 * (bro_ui_handle_input), its active screen's items whose texts were drawn in the last two frames are the targets, each
 * the box around its text. Hovering an item selects it (as the d-pad would, with its sound), a left click on it taps
 * A, a right click anywhere taps B, the wheel taps up and down. Right of an option's label (its value: arrows, a
 * slider) a click taps left or right of the value's middle. A screen whose items are linked only left and right (a
 * picker) steps left and right with the wheel, and with a click away from the middle when its texts aren't the
 * items. A dialog's items take the mouse over the screens under it. The front end keeps the pointer on screens with
 * no items too (the title screen: a click taps A), and so do the "press A to start" screens after a level loads once
 * they are ready (+0x38). A click on an item that couldn't be selected yet (the screen locked) waits up to half a
 * second. The taps go through the pad (bro_menu_mouse_pad), each held for at least two frames and 40 ms and let go as
 * long, so the game sees each press at any frame rate. Without the setting nothing here runs and the mouse is as
 * before.
 * For test runs: BRO_MENU_MOUSE_TEST="<ms>:<x>:<y>[:click|rclick|up|down],..." puts the pointer at (x, y) in the
 * 640 x 480 screen that many ms after the first menu took it (instead of the real mouse), with a left or right click
 * or a wheel notch there; what the pointer does is logged ([menu mouse]). */
/* [bro1-native1] 2026-12-15 the multiplayer program's menus have other classes (their vtables aren't mapped yet), so
 * there the pointer isn't offered and the screens read the pad as the game does. */
#if !defined(BRO_MP)
#include "bro_menu_mouse.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_settings.h"

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

#if defined(BRO_HAVE_F2)
int bro_f2_game_gets_input(void);   /* bro_f2.h */
#endif

void sub_0031FC10_lifted(void);
void sub_00321160_lifted(void);

#define FRONT_END_MANAGER   0x0095F8F8u
#define DIALOG_MANAGER      0x0095F900u
#define IN_GAME_MANAGER     0x0095F8FCu  /* [menus-native] 2026-11-30 the pause menu's (bro_ui_paused) */
#define TEXT_VTABLE         0x008298B8u
#define MULTI_LINE_VTABLE   0x0082A450u
#define POINTING_MS         200
#define HELD_CLICK_MS       500
#define TAP_MS              40
#define TAP_FRAMES          2
#define MAX_DRAWN           512
#define MAX_ITEMS           64
#define BOX_MARGIN          3.0f

static const uint32_t press_start_vtables[] = { 0x00829180u, 0x0082A1F8u, 0x00828718u, 0x008295A0u };

static int on = -1;
static uint32_t frame;                  /* presented frames */
static uint64_t pointing_ms;            /* when a menu last took the pointer; 0 never */
static struct { uint32_t widget, frame; } drawn[MAX_DRAWN];
static int drawn_count;
static int clicks, right_clicks;        /* since the last poll that took them */
static float wheel;
static int held_clicks;                 /* a click on an item not selectable yet */
static uint64_t held_since;
static uint32_t dialog_frame;
static int dialog_seen;
static float last_x = -1.0f, last_y = -1.0f;

enum { TAP_A, TAP_B, TAP_UP, TAP_DOWN, TAP_LEFT, TAP_RIGHT };
static int taps[8], tap_first, tap_count;
static int tap_phase;                   /* 0 idle, 1 held, 2 let go */
static uint64_t tap_ms;
static uint32_t tap_frame;

struct box { int index; float left, top, right, bottom; };

#define MAX_STEPS 32
static struct step { uint64_t at; float x, y; char action; } steps_of_test[MAX_STEPS];
static int test_steps = -1, test_done;  /* -1: not read; test_done: the steps already acted on */
static uint64_t test_start;

static void read_test(void)
{
    const char *text = getenv("BRO_MENU_MOUSE_TEST");
    char copy[1024], *entry, *save = NULL;

    test_steps = 0;
    if (!text || !*text)
        return;
    snprintf(copy, sizeof copy, "%s", text);
    for (entry = strtok_r(copy, ",", &save); entry && test_steps < MAX_STEPS; entry = strtok_r(NULL, ",", &save)) {
        struct step *st = &steps_of_test[test_steps];
        unsigned long at;
        char action[16] = "";

        if (sscanf(entry, "%lu:%f:%f:%15s", &at, &st->x, &st->y, action) < 3)
            continue;
        st->at = at;
        st->action = !strcmp(action, "click") ? 'c' : !strcmp(action, "rclick") ? 'r' : !strcmp(action, "up") ? 'u'
                     : !strcmp(action, "down") ? 'd' : 0;
        test_steps++;
    }
    fprintf(stderr, "[menu mouse] test: %d steps (BRO_MENU_MOUSE_TEST)\n", test_steps);
}

/* The test's pointer now, with the actions of the steps it has passed; 0 before its first step. */
static int test_pointer(uint64_t now, float *x, float *y)
{
    int shown = 0;

    if (!test_start)
        test_start = now ? now : 1;
    for (int i = 0; i < test_steps && now - test_start >= steps_of_test[i].at; i++) {
        *x = steps_of_test[i].x;
        *y = steps_of_test[i].y;
        shown = 1;
        if (i >= test_done) {
            test_done = i + 1;
            if (steps_of_test[i].action == 'c')
                clicks++;
            else if (steps_of_test[i].action == 'r')
                right_clicks++;
            else if (steps_of_test[i].action)
                wheel += steps_of_test[i].action == 'u' ? 1.0f : -1.0f;
            fprintf(stderr, "[menu mouse] test step %d: (%.0f, %.0f) %c\n", i, *x, *y,
                    steps_of_test[i].action ? steps_of_test[i].action : '-');
        }
    }
    return shown;
}

/* A text's string, for the log (+0x1C its script string: the characters at +6). */
static const char *text_of(uint32_t widget)
{
    static char out[64];
    uint32_t rep = widget ? MEM32(widget + 0x1Cu) : 0;
    size_t i = 0;

    if (rep)
        for (; i + 1 < sizeof out && MEM8(rep + 6u + i); i++)
            out[i] = MEM8(rep + 6u + i) == '\n' ? '|' : (char)MEM8(rep + 6u + i);
    out[i] = '\0';
    return out;
}

static uint32_t item_text(uint32_t menu, int index)
{
    uint32_t items = MEM32(menu + 4u), item = items ? MEM32(items + (uint32_t)index * 4u) : 0;

    return item ? MEM32(item + 0x10u) : 0;
}

static const char *const tap_names[] = { "A", "B", "up", "down", "left", "right" };

static uint64_t now_ms(void)
{
#if defined(BRO_HAVE_SDL3)
    return SDL_GetTicks();
#else
    return 0;
#endif
}

/* [menus-native] 2026-11-30 bro_menus.cpp (the native Options): 1 while the in-game screen manager's active
 * screen is a menu (it has items: the pause menu and the screens it opens; the HUD has none), in a level (no
 * front end). The same reads as point() below. A dialog over it (DIALOG_MANAGER) still counts as paused. */
int bro_ui_paused(void)
{
    uint32_t manager = MEM32(IN_GAME_MANAGER), screens, menu = 0;
    int32_t active;

    if (!manager || MEM32(FRONT_END_MANAGER))
        return 0;
    screens = MEM32(manager + 4u);
    active = (int32_t)MEM32(manager + 0x0Cu);
    if (screens && active >= 0 && active < 64)
        menu = MEM32(screens + (uint32_t)active * 4u);
    return menu && (int16_t)MEM16(menu + 0x26u) > 0;
}

int bro_menu_mouse_on(void)
{
    if (on < 0) {
        on = bro_setting_bool("input.menu_mouse", "BRO_MENU_MOUSE", 0);
        if (on)
            fprintf(stderr, "[menu mouse] the mouse points in the game's menus (input.menu_mouse)\n");
    }
    return on;
}

int bro_menu_mouse_pointing(void)
{
    return bro_menu_mouse_on() && pointing_ms && now_ms() - pointing_ms <= POINTING_MS;
}

void bro_menu_mouse_frame(void)
{
    frame++;
}

void bro_menu_mouse_event(int button, float notches)
{
    if (!bro_menu_mouse_pointing())
        return;                         /* in play the buttons and the wheel are the game's */
    if (button == 1)
        clicks++;
    else if (button == 3)
        right_clicks++;
    wheel += notches;
}

static void queue_tap(int tap)
{
    fprintf(stderr, "[menu mouse] tap %s\n", tap_names[tap]);
    if (tap_count < (int)(sizeof taps / sizeof taps[0]))
        taps[(tap_first + tap_count++) % (int)(sizeof taps / sizeof taps[0])] = tap;
}

void bro_menu_mouse_pad(uint16_t *digital, uint8_t *analog, uint8_t analog_values[8])
{
    static const uint16_t dpad[] = { 0, 0, 0x0001u, 0x0002u, 0x0004u, 0x0008u };   /* XINPUT_GAMEPAD_DPAD_* */
    uint64_t now;

    if (!tap_count && !tap_phase)
        return;
    now = now_ms();
    if (tap_phase == 0) {
        tap_phase = 1;
        tap_ms = now;
        tap_frame = frame;
    }
    if (tap_phase == 1) {
        int tap = taps[tap_first];

        if (now - tap_ms >= TAP_MS && frame - tap_frame >= TAP_FRAMES) {
            tap_phase = 2;              /* let go, as long */
            tap_ms = now;
            tap_frame = frame;
        } else if (tap == TAP_A || tap == TAP_B) {
            analog_values[tap == TAP_A ? 0 : 1] = 0xFF;
            *analog |= (uint8_t)(tap == TAP_A ? 1u : 2u);
        } else {
            *digital |= dpad[tap];
        }
    }
    if (tap_phase == 2 && now - tap_ms >= TAP_MS && frame - tap_frame >= TAP_FRAMES) {
        tap_phase = 0;
        tap_first = (tap_first + 1) % (int)(sizeof taps / sizeof taps[0]);
        tap_count--;
    }
}

/* ---- calling the game's methods */
static recomp_func_t game_function(uint32_t address)
{
    recomp_func_t fn = recomp_lookup_manual(address);

    return fn ? fn : recomp_lookup(address);
}

/* A thiscall method: self in ecx, the arguments pushed; the stack is put back after, whoever pops. */
static int call_method(uint32_t address, uint32_t self, int count, const uint32_t *arguments)
{
    recomp_func_t fn = game_function(address);
    uint32_t esp = g_esp;

    if (!fn)
        return 0;
    for (int i = count - 1; i >= 0; i--) {
        g_esp -= 4u;
        MEM32(g_esp) = arguments[i];
    }
    g_esp -= 4u;
    MEM32(g_esp) = address;             /* the return address; only the callee's ret reads it */
    g_ecx = self;
    fn();
    g_esp = esp;
    return 1;
}

static float float_method(uint32_t address, uint32_t self)
{
    float value;

    if (!call_method(address, self, 0, NULL))
        return 0.0f;
    value = (float)g_fp_stack[g_fp_top];
    g_fp_top = (g_fp_top + 1u) & 7u;    /* the caller's fstp */
    return value;
}

/* ---- the texts drawn */
void bro_ui_text_draw(void)
{
    uint32_t widget = g_ecx;

    if (on > 0 && widget && (MEM8(widget + 0x10u) & 4u)) {
        int i, stale = -1;

        for (i = 0; i < drawn_count && drawn[i].widget != widget; i++)
            if (stale < 0 && frame - drawn[i].frame > 2u)
                stale = i;
        if (i == drawn_count) {
            if (drawn_count < MAX_DRAWN)
                drawn_count++;
            else
                i = stale >= 0 ? stale : (int)(frame % MAX_DRAWN);
            drawn[i].widget = widget;
        }
        drawn[i].frame = frame;
    }
    sub_00321160_lifted();
}

static int drawn_lately(uint32_t widget)
{
    for (int i = 0; i < drawn_count; i++)
        if (drawn[i].widget == widget)
            return frame - drawn[i].frame <= 2u;
    return 0;
}

static int is_text(uint32_t widget)
{
    uint32_t vtable = widget ? MEM32(widget) : 0;

    return vtable == TEXT_VTABLE || vtable == MULTI_LINE_VTABLE;
}

/* The text's box in 640 x 480, a little larger than its letters; 0 for a text with no size. */
static int text_box(uint32_t widget, struct box *box)
{
    uint32_t vtable = MEM32(widget);
    float width = float_method(MEM32(vtable + 0xD0u), widget);
    float height = float_method(MEM32(vtable + 0xD4u), widget);
    uint8_t align = MEM8(widget + 0x5Cu);
    float left = MEMF(widget + 0x2Cu), top = MEMF(widget + 0x30u);

    if (!(width > 0.0f && height > 0.0f && width < 4000.0f && height < 4000.0f))
        return 0;
    left -= (align & 0x20u) ? width : (align & 0x10u) ? 0.0f : width / 2.0f;
    top -= (align & 0x80u) ? height : (align & 0x40u) ? 0.0f : height / 2.0f;
    box->left = left - BOX_MARGIN;
    box->top = top - BOX_MARGIN;
    box->right = left + width + BOX_MARGIN;
    box->bottom = top + height + BOX_MARGIN;
    return 1;
}

/* The screen's items whose texts were drawn lately, with their boxes. */
static int shown_items(uint32_t menu, struct box *boxes)
{
    int n = 0, count = (int16_t)MEM16(menu + 0x26u);
    uint32_t items = MEM32(menu + 4u);

    for (int i = 0; items && i < count && n < MAX_ITEMS; i++) {
        uint32_t item = MEM32(items + (uint32_t)i * 4u), widget = item ? MEM32(item + 0x10u) : 0;

        if (!is_text(widget) || !drawn_lately(widget))
            continue;
        boxes[n].index = i;
        if (text_box(widget, &boxes[n]))
            n++;
    }
    return n;
}

/* An option row shows its value right of its label. The middle of the value: the texts drawn on the row's line right
 * of the label (the value, and its arrows), else the same for the other rows whose labels start in its column (a
 * slider has no text), else for a label in the left half halfway to the right edge; -1 for none. */
static float value_middle(const struct box *items, int n, const struct box *row)
{
    float own = -1.0f, others = 0.0f;
    int other_count = 0;

    for (int k = 0; k < n; k++) {
        const struct box *item = &items[k];
        float middle = (item->top + item->bottom) / 2.0f, left = 1e9f, right = -1e9f;

        if (item->index != row->index && fabsf(item->left - row->left) >= 4.0f)
            continue;
        for (int i = 0; i < drawn_count; i++) {
            struct box text;

            if (frame - drawn[i].frame > 2u || !is_text(drawn[i].widget) || !text_box(drawn[i].widget, &text))
                continue;
            if (fabsf((text.top + text.bottom) / 2.0f - middle) > (item->bottom - item->top) / 2.0f ||
                text.left < item->right)
                continue;
            left = fminf(left, text.left);
            right = fmaxf(right, text.right);
        }
        if (right < left)
            continue;
        if (item->index == row->index)
            own = (left + right) / 2.0f;
        else {
            others += (left + right) / 2.0f;
            other_count++;
        }
    }
    if (own >= 0.0f)
        return own;
    if (other_count)
        return others / (float)other_count;
    return row->right > 320.0f ? -1.0f : (row->right + 640.0f) / 2.0f;
}

/* Items linked only left and right. */
static int picker(uint32_t menu)
{
    int sideways = 0, count = (int16_t)MEM16(menu + 0x26u);
    uint32_t items = MEM32(menu + 4u);

    for (int i = 0; items && i < count; i++) {
        uint32_t item = MEM32(items + (uint32_t)i * 4u);

        if (!item)
            continue;
        if ((int16_t)MEM16(item + 0x08u) >= 0 || (int16_t)MEM16(item + 0x0Au) >= 0)
            return 0;
        sideways |= (int16_t)MEM16(item + 0x0Cu) >= 0 || (int16_t)MEM16(item + 0x0Eu) >= 0;
    }
    return sideways;
}

static int press_start_ready(uint32_t menu)
{
    for (size_t i = 0; i < sizeof press_start_vtables / sizeof press_start_vtables[0]; i++)
        if (MEM32(menu) == press_start_vtables[i])
            return MEM8(menu + 0x38u) != 0;
    return 0;
}

static void point(uint32_t manager)
{
    struct box boxes[MAX_ITEMS];
    const struct box *hit = NULL;
    uint32_t screens = MEM32(manager + 4u), menu = 0;
    int32_t active = (int32_t)MEM32(manager + 0x0Cu);
    int n = 0, take, take_right, moved, steps, sideways;
    float x, y, value_x = -1.0f;
    uint64_t now = now_ms();

    if (screens && active >= 0 && active < 64)
        menu = MEM32(screens + (uint32_t)active * 4u);
    if (menu)
        n = shown_items(menu, boxes);
    if (manager == MEM32(DIALOG_MANAGER)) {
        if (!n)
            return;
        dialog_frame = frame;
        dialog_seen = 1;
    } else if (dialog_seen && frame - dialog_frame <= 2u) {
        return;                         /* a dialog over this screen has the mouse */
    } else if (!n && manager != MEM32(FRONT_END_MANAGER) && !(menu && press_start_ready(menu))) {
        return;                         /* play: no menu */
    }
    if (!pointing_ms || now - pointing_ms > POINTING_MS) {
        clicks = right_clicks = 0;      /* nothing from before the pointer showed */
        wheel = 0.0f;
    }
    pointing_ms = now ? now : 1;
    {   /* the log: each screen the pointer works on, once, with its items' boxes */
        static uint32_t logged_menu = 1;
        static int logged_count = -1;

        if (menu != logged_menu || n != logged_count) {
            logged_menu = menu;
            logged_count = n;
            fprintf(stderr, "[menu mouse] manager 0x%08X screen %d (0x%08X, vtable 0x%08X): %d items shown\n", manager,
                    active, menu, menu ? MEM32(menu) : 0, n);
            for (int k = 0; k < n; k++)
                fprintf(stderr, "[menu mouse]   item %d \"%s\" at %.0f,%.0f - %.0f,%.0f\n", boxes[k].index,
                        text_of(item_text(menu, boxes[k].index)), boxes[k].left, boxes[k].top, boxes[k].right,
                        boxes[k].bottom);
        }
    }
    if (test_steps < 0)
        read_test();
    if (test_steps > 0 ? !test_pointer(now, &x, &y) : !ngl_present_pointer_to_menu(&x, &y)) {
        clicks = right_clicks = 0;
        wheel = 0.0f;
        return;
    }
    moved = fabsf(x - last_x) + fabsf(y - last_y) > 0.5f;
    last_x = x;
    last_y = y;
    take = clicks;
    take_right = right_clicks;
    clicks = right_clicks = 0;
    if (held_clicks && now - held_since <= HELD_CLICK_MS)
        take += held_clicks;
    held_clicks = 0;
    for (int k = 0; k < n; k++)         /* boxes of close lines overlap: the nearest line's */
        if (x >= boxes[k].left && x < boxes[k].right && y >= boxes[k].top && y < boxes[k].bottom &&
            (!hit || fabsf(y - (boxes[k].top + boxes[k].bottom) / 2.0f) < fabsf(y - (hit->top + hit->bottom) / 2.0f)))
            hit = &boxes[k];
    if (!hit) {                         /* right of a label on its line: the row's value */
        for (int k = 0; k < n; k++)
            if (x >= boxes[k].right && y >= boxes[k].top && y < boxes[k].bottom &&
                (!hit || fabsf(y - (boxes[k].top + boxes[k].bottom) / 2.0f) <
                             fabsf(y - (hit->top + hit->bottom) / 2.0f)))
                hit = &boxes[k];
        for (int k = 0; hit && k < n; k++)  /* another item further along the line: a grid, not a value */
            if (boxes[k].index != hit->index && boxes[k].left >= hit->right &&
                fabsf((boxes[k].top + boxes[k].bottom) / 2.0f - (hit->top + hit->bottom) / 2.0f) <
                    (hit->bottom - hit->top) / 2.0f)
                hit = NULL;
        if (hit && (value_x = value_middle(boxes, n, hit)) < 0.0f)
            hit = NULL;
    }
    if (hit && (moved || take) && hit->index != (int16_t)MEM16(menu + 0x22u) && !MEM8(menu + 0x30u)) {
        uint32_t vtable = MEM32(menu), arguments[2] = { (uint32_t)hit->index, 1u };

        if (MEM8(menu + 0x31u))
            call_method(MEM32(vtable + 0x10u), menu, 0, NULL);
        call_method(MEM32(vtable + 0x88u), menu, 2, arguments);
        fprintf(stderr, "[menu mouse] (%.0f, %.0f): item %d \"%s\" selected (now %d)\n", x, y, hit->index,
                text_of(item_text(menu, hit->index)), (int16_t)MEM16(menu + 0x22u));
    }
    if (take && hit && hit->index != (int16_t)MEM16(menu + 0x22u)) {
        if (!held_since || now - held_since > HELD_CLICK_MS)
            held_since = now;
        held_clicks = take > 2 ? 2 : take;  /* the screen is still locked: the click waits */
        return;
    }
    held_since = 0;
    sideways = menu && picker(menu);
    steps = (int)wheel;
    wheel -= (float)steps;
    if (take && value_x >= 0.0f)
        queue_tap(x < value_x - 10.0f ? TAP_LEFT : TAP_RIGHT);
    else if (take && sideways && !n && fabsf(x - 320.0f) > 64.0f)
        queue_tap(x < 320.0f ? TAP_LEFT : TAP_RIGHT);
    else if (take && (hit || !menu || (int16_t)MEM16(menu + 0x26u) <= 0 || (sideways && !n)))
        queue_tap(TAP_A);
    else if (take_right)
        queue_tap(TAP_B);
    for (; steps > 0 && tap_count < 4; steps--)
        queue_tap(sideways ? TAP_LEFT : TAP_UP);
    for (; steps < 0 && tap_count < 4; steps++)
        queue_tap(sideways ? TAP_RIGHT : TAP_DOWN);
}

void bro_ui_handle_input(void)
{
    if (bro_menu_mouse_on() && g_ecx
#if defined(BRO_HAVE_F2)
        && bro_f2_game_gets_input()
#endif
    ) {
        uint32_t eax = g_eax, ebx = g_ebx, ecx = g_ecx, edx = g_edx, esi = g_esi, edi = g_edi, ebp = g_ebp;
        uint32_t esp = g_esp;

        point(ecx);
        g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx; g_esi = esi; g_edi = edi; g_ebp = ebp;
        g_esp = esp;
    }
    sub_0031FC10_lifted();
}
#else /* BRO_MP */
#include "recomp_types.h"
#include "bro_menu_mouse.h"

void sub_0031FC10_lifted(void);         /* UIScreenMgr_HandleInput */

int bro_menu_mouse_on(void) { return 0; }
int bro_menu_mouse_pointing(void) { return 0; }
int bro_ui_paused(void) { return 0; }
void bro_menu_mouse_frame(void) { }
void bro_menu_mouse_event(int button, float notches) { (void)button; (void)notches; }
void bro_menu_mouse_pad(uint16_t *digital, uint8_t *analog, uint8_t analog_values[8])
{
    (void)digital; (void)analog; (void)analog_values;
}
void bro_ui_handle_input(void) { sub_0031FC10_lifted(); }
#endif /* BRO_MP */
