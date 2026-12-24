/* glyphkit - the button glyphs every game shares: controller buttons of every family, keyboard keys and mouse
 * buttons, drawn from our own vector shapes straight at the size they are shown. [glyph-suite] 2026-12-01
 *
 * Owner 2026-12-01 ~02:46 PT: "make ALL kinds of glyphs really make this a suite for the player to choose their
 * customization. This needs to apply to all games", "like alternate xbox types and playstation or nintendo".
 *
 * What a game does with it:
 *   1. Keep one style per local player (gk_style), read from and written to its own setting as text
 *      (gk_style_parse / gk_style_format), shown in its F2 menu (the choice tables below).
 *   2. Each frame a prompt shows a button: pick the family the player is holding (gk_resolve_family, from
 *      gk_family_from_device and the keyboard/mouse-in-use answer of inputkit/activity.h), measure the glyph for
 *      the text's height in OUTPUT pixels (gk_measure), and draw the picture gk_render (or a gk_cache) made at exactly
 *      that pixel size, one texel per pixel. Nothing is upscaled and no size is fixed: everything follows the text
 *      height the game hands in, so 720p, 4K and a split-screen quarter all get sharp glyphs.
 *
 * Frame rate: nothing here counts frames. A picture depends only on its inputs; the one animated look (rainbow)
 * takes the caller's real-time clock in milliseconds and moves in fixed steps of that clock, so it looks the same
 * at 20, 30, 60, 144 fps or uncapped (tests/test_frame_rate.c).
 *
 * Art: every shape is our own geometry (circles, rounded boxes, strokes, our own stroke font). No console maker's
 * logo, artwork, font or exact button outline is copied; colors only hint at which button to press. MIT.
 *
 * Thread-safe: gk_render, gk_measure and the parse/format functions keep no state. A gk_cache is one thread's.
 */
#ifndef GLYPHKIT_GLYPHKIT_H
#define GLYPHKIT_GLYPHKIT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GLYPHKIT_VERSION 1

/* ---- Families: what the glyphs look like. ---------------------------------------------------------------------- */
typedef enum gk_family {
  GK_FAMILY_AUTO = 0,      /* follow the device in the player's hands (gk_resolve_family) */
  GK_FAMILY_XBOX,          /* the original Xbox pad: A B X Y, BLACK and WHITE, BACK / START */
  GK_FAMILY_XBOX360,       /* Xbox 360: A B X Y, LB RB LT RT, BACK / START, the guide button */
  GK_FAMILY_XBOXONE,       /* Xbox One: VIEW / MENU (two-symbol buttons) */
  GK_FAMILY_XBOXSERIES,    /* Xbox Series: as One, plus SHARE */
  GK_FAMILY_PS2,           /* DualShock 2: shapes, L1 R1 L2 R2, SELECT / START, domed buttons */
  GK_FAMILY_PS3,           /* DualShock 3: shapes, SELECT / START, the PS button */
  GK_FAMILY_PS4,           /* DualShock 4: shapes, SHARE / OPTIONS, the touch pad */
  GK_FAMILY_PS5,           /* DualSense: shapes, CREATE / OPTIONS, the touch pad, thinner strokes */
  GK_FAMILY_SWITCH,        /* Switch Pro: A east, B south, X north, Y west; L R ZL ZR; + and - */
  GK_FAMILY_JOYCON,        /* a Joy-Con pair: as Switch, SL / SR */
  GK_FAMILY_GAMECUBE,      /* GameCube: big A, small B, X / Y caps, Z, the C stick */
  GK_FAMILY_STEAMDECK,     /* Steam Deck: A B X Y, L4 R4 L5 R5, the two trackpads, the ... and the view buttons */
  GK_FAMILY_GENERIC,       /* any pad: the face buttons as a diamond with the one to press lit; numbered 1-4 */
  GK_FAMILY_KEYBOARD,      /* keyboard keys and mouse buttons (always used for GK_BTN_KEY and the mouse buttons) */
  GK_FAMILY_COUNT
} gk_family;

/* ---- Buttons: what to press. The face buttons are named by position, so one action maps to every family. ------- */
typedef enum gk_button {
  GK_BTN_SOUTH = 0, GK_BTN_EAST, GK_BTN_WEST, GK_BTN_NORTH,  /* Xbox A B X Y; PS cross circle square triangle */
  GK_BTN_LB, GK_BTN_RB, GK_BTN_LT, GK_BTN_RT,                  /* shoulders and triggers (PS L1 R1 L2 R2) */
  GK_BTN_L3, GK_BTN_R3,                                        /* stick clicks */
  GK_BTN_LSTICK, GK_BTN_RSTICK,                                /* a stick, any direction */
  GK_BTN_LSTICK_UP, GK_BTN_LSTICK_DOWN, GK_BTN_LSTICK_LEFT, GK_BTN_LSTICK_RIGHT,
  GK_BTN_LSTICK_UPDOWN, GK_BTN_LSTICK_LEFTRIGHT,
  GK_BTN_RSTICK_UP, GK_BTN_RSTICK_DOWN, GK_BTN_RSTICK_LEFT, GK_BTN_RSTICK_RIGHT,
  GK_BTN_RSTICK_UPDOWN, GK_BTN_RSTICK_LEFTRIGHT,
  GK_BTN_DPAD,                                                 /* the D-pad, any direction */
  GK_BTN_DPAD_UP, GK_BTN_DPAD_DOWN, GK_BTN_DPAD_LEFT, GK_BTN_DPAD_RIGHT,
  GK_BTN_DPAD_UPDOWN, GK_BTN_DPAD_LEFTRIGHT,
  GK_BTN_START,                                                /* START / MENU / OPTIONS / + */
  GK_BTN_BACK,                                                 /* BACK / VIEW / SELECT / SHARE / CREATE / - */
  GK_BTN_GUIDE,                                                /* the guide / PS / HOME button */
  GK_BTN_TOUCHPAD,                                             /* PS4/5 touch pad; Steam Deck trackpads */
  GK_BTN_CAPTURE,                                              /* Series SHARE, Switch capture */
  GK_BTN_BLACK, GK_BTN_WHITE,                                  /* the original Xbox pad's two extra buttons */
  GK_BTN_PADDLE1, GK_BTN_PADDLE2, GK_BTN_PADDLE3, GK_BTN_PADDLE4,  /* back buttons (Deck L4 R4 L5 R5) */
  GK_BTN_MOUSE_LEFT, GK_BTN_MOUSE_RIGHT, GK_BTN_MOUSE_MIDDLE, GK_BTN_MOUSE_4, GK_BTN_MOUSE_5,
  GK_BTN_WHEEL_UP, GK_BTN_WHEEL_DOWN, GK_BTN_MOUSE_MOVE,
  GK_BTN_KEY,                                                  /* a keyboard key: its name is the label */
  GK_BTN_COUNT
} gk_button;

/* ---- Looks the player chooses. ---------------------------------------------------------------------------------- */
typedef enum gk_color_mode {
  GK_COLOR_ORIGINAL = 0,  /* colors close to the controller's own buttons (keys: the theme's) */
  GK_COLOR_MONO,          /* one color (gk_style.mono) for everything, dark writing on it when filled */
  GK_COLOR_THEME,         /* the game's own look: gk_style.accent edge and writing on gk_style.fill (CoD3's gold) */
  GK_COLOR_CUSTOM,        /* the theme, with the four face buttons in gk_style.face[] */
  GK_COLOR_RAINBOW,       /* slowly round the color wheel (once every 6 s of the caller's clock), each button on */
  GK_COLOR_COUNT
} gk_color_mode;

typedef enum gk_shape {
  GK_SHAPE_FILLED = 0,    /* solid buttons with writing on them */
  GK_SHAPE_OUTLINE,       /* only the edges and the writing: lighter on the picture */
  GK_SHAPE_COUNT
} gk_shape;

typedef struct gk_style {
  gk_family family;       /* GK_FAMILY_AUTO by default */
  gk_color_mode color;
  gk_shape shape;
  float size;             /* the glyph's height as a fraction of the text's height: 0.6 .. 2.0, default 1.0 */
  uint32_t accent;        /* 0xRRGGBBAA: THEME / CUSTOM edge and writing (default D6AC68FF, CoD3's menu gold) */
  uint32_t fill;          /* 0xRRGGBBAA: THEME / CUSTOM inside (default 14100ACC) */
  uint32_t mono;          /* 0xRRGGBBAA: MONO's color (default F0F0F0FF) */
  uint32_t face[4];       /* 0xRRGGBBAA: CUSTOM's south, east, west, north buttons */
  int shadow;             /* 1: a soft drop shadow under each glyph (default), 0: none */
  int ps_swap;            /* 1: confirm on circle (east) as Japanese PlayStation games did; 0 default. Display only. */
} gk_style;

void gk_style_default(gk_style* style);

/* Text settings, so every game stores the same words: "family=ps5 color=original shape=filled size=1.25 accent=D6AC68
 * fill=14100ACC mono=F0F0F0 face=7CACEA,EE6060,EC84D6,48CEA0 shadow=1". Fields may come in any order, separated by
 * spaces or ';'; unknown fields and bad values are skipped (the default stays) and counted.
 * Returns the number of fields it could not use (0: all read). Colors take RRGGBB or RRGGBBAA, '#' allowed. */
int gk_style_parse(gk_style* style, const char* text);
/* Writes the style's text into out (always 0-terminated when size > 0); returns the length it needed. */
size_t gk_style_format(const gk_style* style, char* out, size_t size);

/* The choices for a menu: the word stored in the setting and the words shown to the player. NULL past the end. */
const char* gk_family_key(gk_family f);     /* "auto", "xbox", "xbox360", ... */
const char* gk_family_label(gk_family f);   /* "Automatic (your controller)", "Xbox (original)", ... */
const char* gk_color_key(gk_color_mode c);
const char* gk_color_label(gk_color_mode c);
const char* gk_shape_key(gk_shape s);
const char* gk_shape_label(gk_shape s);
const char* gk_button_key(gk_button b);     /* "south", "lb", "dpad_up", "mouse_left", "key", ... */
int gk_family_from_key(const char* key, gk_family* out);  /* 1 when known */
int gk_button_from_key(const char* key, gk_button* out);  /* 1 when known */

/* ---- Which family to draw. -------------------------------------------------------------------------------------- */
/* The family a connected pad belongs to, from its USB vendor and product ids (0 when unknown) and its name (may be
 * NULL; SDL's name or the OS's). GK_FAMILY_GENERIC when nothing matches. */
gk_family gk_family_from_device(uint16_t vendor, uint16_t product, const char* name);
/* The family to draw for a player: their chosen one, or with AUTO the device's (GENERIC when it is unknown, then
 * XBOX360 if `fallback` is AUTO; a game passes its console's family as fallback, e.g. CoD3 XBOX360, BRO/FH XBOX).
 * keyboard_mouse: that player is on the keyboard and mouse now (inputkit activity), which gives KEYBOARD. */
gk_family gk_resolve_family(const gk_style* style, gk_family device, int keyboard_mouse, gk_family fallback);
/* The family that draws `button` when `family` is asked for: mouse buttons and keys always draw as KEYBOARD. */
gk_family gk_family_for_button(gk_family family, gk_button button);

/* What the button is called on that family, for words around the glyph or screen readers: "RT", "R2", "ZR", "CROSS",
 * "OPTIONS", "Left Stick" ... (English). Keys: the label passed in. */
const char* gk_button_name(gk_family family, gk_button button);

/* ---- Drawing. --------------------------------------------------------------------------------------------------- */
/* The size of a glyph for text `text_px` output pixels tall (the line's cap-to-baseline box the game lays out; any
 * float > 0). Its height is round(text_px * style->size) (at least 4 px); its width follows the glyph (a key's
 * width grows with its name). `label`: a key's name for GK_BTN_KEY ("SPACE", "F", "ENTER"), else NULL. */
void gk_measure(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
                int* width, int* height);

/* Draws the glyph into `rgba` (width x height pixels as gk_measure gave them, `stride` bytes a row, top row first),
 * premultiplied RGBA8 (R, G, B, A bytes), replacing what was there. time_ms: the caller's real-time clock (only the
 * rainbow uses it). Returns 0, or -1 when the arguments are bad. */
int gk_render(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
              int64_t time_ms, uint8_t* rgba, int stride, int width, int height);

/* A key for "the same picture": equal keys draw equal pixels. A game's texture cache may key on it. */
uint64_t gk_picture_key(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
                        int64_t time_ms);

/* ---- A cache of drawn pictures (one per thread that draws). ----------------------------------------------------- */
typedef struct gk_image {
  int width, height;      /* pixels */
  const uint8_t* rgba;    /* premultiplied RGBA8, width * 4 bytes a row */
  uint64_t key;           /* gk_picture_key */
} gk_image;

typedef struct gk_cache gk_cache;
gk_cache* gk_cache_create(int max_pictures);  /* least recently used pictures go first; 256 is plenty */
void gk_cache_destroy(gk_cache* cache);
/* The picture, drawn now if the cache doesn't hold it. It stays valid until gk_cache_clear or until max_pictures
 * other pictures were fetched after it (a game uploads it to its texture at once, so that is plenty). */
const gk_image* gk_cache_get(gk_cache* cache, const gk_style* style, gk_family family, gk_button button,
                             const char* label, float text_px, int64_t time_ms);
void gk_cache_clear(gk_cache* cache);

/* Writes RGBA8 pixels (premultiplied, as gk_render and the cache make them; stride bytes a row) to a PNG file at
 * path, for previews and proof runs. Returns 1 when written. */
int gk_write_png(const char* path, const uint8_t* rgba, int stride, int width, int height);

#ifdef __cplusplus
}
#endif

#endif /* GLYPHKIT_GLYPHKIT_H */
