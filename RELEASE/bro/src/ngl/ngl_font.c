/* [acct2-bro] Big Red One port: NGL's fonts and text, natively.
 *
 * The game draws all its text through NGL: nglLoadFont (0x000658F0) makes a font from a small text file and the
 * texture of the same name, nglListAddText / nglListAddTextf (0x000661C0 / 0x00066490) queue a string for the frame,
 * and nglGetTextExtent* (0x00065F00, 0x000662C0, 0x00066310) measure one, which the menus use to place their text. On
 * the Xbox the string becomes a render node that nglRenderTextNode (0x00079FC0) turns into one textured quad a glyph
 * (laid out by nglBuildTextGlyphs 0x00065B60). Those are stand-ins here, so this does the same natively: it parses the
 * font file the way nglParseFontFile (0x00065590) does and lays the glyphs out the way nglBuildTextGlyphs does, as
 * quads for ngl_vk.
 *
 * The font file: "version" (hex), "cellheight", "ascent", "firstglyph", "numglyphs", then for each glyph its code
 * and "x", "y", "w" (the advance), "gx", "gy" (offsets), "gw", "gh" (size). nglFontParseKeyInt finds the next
 * occurrence of the key and reads the number right after it (strtol), which this copies exactly.
 *
 * The font object the game gets (0x54 bytes, as nglLoadFontFile makes it): the name +0x00 (32 bytes), use count
 * +0x20, texture +0x24, glyph table +0x28 (0x1C bytes a glyph: x, y, gw, gh, gx, gy, w), version +0x2C, cell height
 * +0x30, ascent +0x34, first glyph +0x38, glyph count +0x3C, flags +0x40, blend +0x44 / +0x48 (2, 2), and the
 * glyphs' texture coordinates +0x4C (u0, v0, u1, v1 each).
 *
 * In a string, byte 1 starts a color ("\1[RRGGBBAA]"-style: one byte, hex, one byte), 2 a scale (one number), 3 a
 * separate x and y scale (two numbers); 9 is a tab (four spaces), 10 a new line (the cell height times the line's
 * largest y scale down, back to the start x), 32 a space (the space glyph's advance). */
#include <limits.h>                 /* INT_MAX [waw-decomp/bro1] 2026-12-07 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* xbox_HeapAlloc, XBOX_PTR: guest memory */
#include "ngl_font.h"
#include "ngl_quad.h"
#include "ngl_texture_load.h"
#include "bro_pad.h"                /* bro_pad_text_drawn: the pad script's waits for a screen */
#include "bro_settings.h"           /* [waw-decomp/bro1] display.pc_wording */
#include "bro_path.h"               /* BRO_TEXT_LOG: a UTF-8 path [waw-decomp/bro1] 2026-12-07 */
#include "bro_key_prompts.h"        /* [waw-decomp/bro1] 2026-12-01 input.key_prompts: key caps */
/* [portable-1221] 2026-12-22 outside the glyphkit block: add_text marks its item in every build, and multiplayer
 * (bromp) is built without glyphkit, where the Windows compiler refused the two undeclared calls. */
#include "ngl_screen_item.h"
#if defined(BRO_HAVE_GLYPHKIT)
#include <math.h>
#include "glyphkit/glyphkit.h"      /* [waw-decomp/bro1] 2026-12-01 input.glyphkit (bro/CMakeLists.txt: optional) */
#include "ngl_present.h"            /* ngl_present_pixels_per_unit */
#endif

#define FONT_BYTES          0x54u
#define FONT_NAME_BYTES     0x20u
#define FONT_USE            0x20u
#define FONT_TEXTURE        0x24u
#define FONT_GLYPHS         0x28u
#define FONT_VERSION        0x2Cu
#define FONT_CELL_HEIGHT    0x30u
#define FONT_ASCENT         0x34u
#define FONT_FIRST          0x38u
#define FONT_COUNT          0x3Cu
#define FONT_FLAGS          0x40u
#define FONT_BLEND          0x44u
#define FONT_BLEND_ARG      0x48u
#define FONT_UVS            0x4Cu
#define GLYPH_BYTES         0x1Cu

#define TEXTURE_WIDTH       0x10u
#define TEXTURE_HEIGHT      0x14u

#define MAX_FONTS           64
#define MAX_FONT_FILE       (256u * 1024u)
#define MAX_TEXT            1024        /* the game's own vsprintf buffers are this size */
#define TEXTS_SHOWN         64          /* different strings written to the log, the first ones queued */

#define CODE_COLOR          1
#define CODE_SCALE          2
#define CODE_SCALE_XY       3

struct glyph {
    int x, y, w, h;             /* in the texture, pixels */
    int x_offset, y_offset;     /* from the pen */
    int advance;
    float u0, v0, u1, v1;
};

struct font {
    uint32_t guest;             /* the font object the game holds */
    uint8_t name[FONT_NAME_BYTES];
    int cell_height, ascent, first, count;
    struct glyph *glyphs;
    int uvs_done;               /* the texture coordinates need the texture's size */
    int icons;                  /* [waw-decomp/bro1] 2026-12-01 i_button_icons_xb_<lang>: the button font */
};

static struct font fonts[MAX_FONTS];
static int texts_shown;
static char last_shown[MAX_TEXT];      /* a string repeated each frame is shown once */
static int font_count;

static float as_float(uint32_t bits)
{
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t float_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    return bits;
}

/* nglFontParseKeyInt: past the next occurrence of key, the number there (0 when there is none). */
static long parse_key_int(const char **at, const char *key, int base)
{
    size_t length = strlen(key);
    const char *p = *at;

    while (*p) {
        if (!strncmp(p, key, length)) {
            char *end;
            long value = strtol(p + length, &end, base);

            *at = end;
            return value;
        }
        p++;
    }
    *at = p;
    return 0;
}

static struct font *font_for(uint32_t guest)
{
    int i;

    for (i = 0; i < font_count; i++)
        if (fonts[i].guest == guest)
            return &fonts[i];
    return NULL;
}

/* The font's texture (nglFindTextureAddRef by the font's name), and the glyphs' texture coordinates once its size is
 * known. The texture can be loaded after the font, so this is tried again when the font is drawn. */
static uint32_t font_texture(struct font *f)
{
    uint32_t texture = MEM32(f->guest + FONT_TEXTURE);
    float width, height;
    int i;

    if (!texture) {
        texture = ngl_texture_find(f->guest);
        if (!texture)
            return 0;
        MEM32(f->guest + FONT_TEXTURE) = texture;
    }
    if (!f->uvs_done) {
        uint32_t uvs = MEM32(f->guest + FONT_UVS);

        width = (float)MEM32(texture + TEXTURE_WIDTH);
        height = (float)MEM32(texture + TEXTURE_HEIGHT);
        if (width <= 0 || height <= 0)
            return 0;
        for (i = 0; i < f->count; i++) {
            struct glyph *g = &f->glyphs[i];

            g->u0 = (float)g->x / width;
            g->v0 = (float)g->y / height;
            g->u1 = (float)g->w / width + g->u0;
            g->v1 = (float)g->h / height + g->v0;
            if (uvs) {
                MEM32(uvs + (uint32_t)i * 16) = float_bits(g->u0);
                MEM32(uvs + (uint32_t)i * 16 + 4) = float_bits(g->v0);
                MEM32(uvs + (uint32_t)i * 16 + 8) = float_bits(g->u1);
                MEM32(uvs + (uint32_t)i * 16 + 12) = float_bits(g->v1);
            }
        }
        f->uvs_done = 1;
    }
    return texture;
}

uint32_t ngl_font_find(uint32_t name)
{
    int i;

    if (!name)
        return 0;
    for (i = 0; i < font_count; i++) {
        if (!memcmp(fonts[i].name, (const void *)XBOX_PTR(name), FONT_NAME_BYTES)) {
            MEM32(fonts[i].guest + FONT_USE) += 1;
            return fonts[i].guest;
        }
    }
    return 0;
}

/* The font's UV table from the guest heap. BRO_TEST_FONT_ALLOC_FAIL=<n> [waw-decomp/bro1] 2026-12-07
 * makes the n-th font's (counting from 1) fail, "all" every font's: the [waw-decomp/bro1] 2026-12-07
 * test of nglLoadFont's path for a heap that is full. */                            /* [waw-decomp/bro1] 2026-12-07 */
static uint32_t font_uvs_alloc(uint32_t bytes)                                       /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    static int fail = -1;                                                            /* [waw-decomp/bro1] 2026-12-07 */
    static unsigned asked;                                                           /* [waw-decomp/bro1] 2026-12-07 */
    const unsigned n = ++asked;                                                      /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (fail < 0) {                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        const char *v = getenv("BRO_TEST_FONT_ALLOC_FAIL");                          /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        fail = !v || !v[0] ? 0 : !strcmp(v, "all") ? INT_MAX : atoi(v);              /* [waw-decomp/bro1] 2026-12-07 */
        if (fail > 0)                                                                /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[ngl] BRO_TEST_FONT_ALLOC_FAIL=%s: a font's UV table "  /* [waw-decomp/bro1] 2026-12-07 */
                    "is refused\n", v);                                              /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (fail == INT_MAX || (fail > 0 && n == (unsigned)fail))                        /* [waw-decomp/bro1] 2026-12-07 */
        return 0;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return xbox_HeapAlloc(bytes, 16);                                                /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
uint32_t ngl_font_load(uint32_t name, uint32_t data)
{
    struct font *f;
    const char *text, *at;
    char *copy;
    size_t length;
    uint32_t guest, table, uvs, found;                                               /* [waw-decomp/bro1] 2026-12-07 */
    int i;

    found = ngl_font_find(name);
    if (found)
        return found;
    if (!name || !data || font_count == MAX_FONTS)
        return 0;
    text = (const char *)XBOX_PTR(data);
    length = strnlen(text, MAX_FONT_FILE);
    copy = malloc(length + 1);
    guest = xbox_HeapAlloc(FONT_BYTES, 16);
    if (!copy || !guest) {
        free(copy);
        return 0;
    }
    memcpy(copy, text, length);
    copy[length] = '\0';

    f = &fonts[font_count];
    memset(f, 0, sizeof *f);
    memcpy(f->name, (const void *)XBOX_PTR(name), FONT_NAME_BYTES);
    f->guest = guest;
    memset((void *)XBOX_PTR(guest), 0, FONT_BYTES);
    memcpy((void *)XBOX_PTR(guest), f->name, FONT_NAME_BYTES);
    MEM32(guest + FONT_USE) = 1;
    MEM32(guest + FONT_BLEND) = 2;
    MEM32(guest + FONT_BLEND_ARG) = 2;

    at = copy;
    MEM32(guest + FONT_VERSION) = (uint32_t)parse_key_int(&at, "version", 16);
    f->cell_height = (int)parse_key_int(&at, "cellheight", 10);
    f->ascent = (int)parse_key_int(&at, "ascent", 10);
    f->first = (int)parse_key_int(&at, "firstglyph", 10);
    f->count = (int)parse_key_int(&at, "numglyphs", 10);
    if (f->count <= 0 || f->count > 0x10000) {
        fprintf(stderr, "[ngl] nglLoadFont: a font file with %d glyphs; not loaded\n", f->count);
        free(copy);
        return 0;
    }
    f->glyphs = calloc((size_t)f->count, sizeof *f->glyphs);
    table = xbox_HeapAlloc((uint32_t)f->count * GLYPH_BYTES, 16);
    /* The UV table was stored unchecked: a full heap left the font with a [waw-decomp/bro1] 2026-12-07
     * NULL table, which the game's text drawing reads. Now any of the three [waw-decomp/bro1] 2026-12-07
     * missing leaves the font out (0, as for a bad file), logged once, and [waw-decomp/bro1] 2026-12-07
     * gives back what was taken. */                                                 /* [waw-decomp/bro1] 2026-12-07 */
    uvs = font_uvs_alloc((uint32_t)f->count * 16);                                   /* [waw-decomp/bro1] 2026-12-07 */
    MEM32(guest + FONT_UVS) = uvs;                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (!f->glyphs || !table || !uvs) {                                              /* [waw-decomp/bro1] 2026-12-07 */
        static unsigned refused;                                                     /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (!refused++)                                                              /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[ngl] nglLoadFont: no memory for \"%.24s\"'s %d glyphs " /* [waw-decomp/bro1] 2026-12-07 */
                    "(%s); the font is left out (said once)\n",                      /* [waw-decomp/bro1] 2026-12-07 */
                    (const char *)f->name + 4, f->count, !f->glyphs ? "host"         /* [waw-decomp/bro1] 2026-12-07 */
                    : !table ? "guest glyph table" : "guest UV table");              /* [waw-decomp/bro1] 2026-12-07 */
        if (table)                                                                   /* [waw-decomp/bro1] 2026-12-07 */
            xbox_HeapFree(table);                                                    /* [waw-decomp/bro1] 2026-12-07 */
        if (uvs)                                                                     /* [waw-decomp/bro1] 2026-12-07 */
            xbox_HeapFree(uvs);                                                      /* [waw-decomp/bro1] 2026-12-07 */
        xbox_HeapFree(guest);                                                        /* [waw-decomp/bro1] 2026-12-07 */
        free(f->glyphs);
        f->glyphs = NULL;                                                            /* [waw-decomp/bro1] 2026-12-07 */
        free(copy);
        return 0;
    }
    for (i = 0; i < f->count; i++) {
        struct glyph g;
        long code;
        char *end;
        uint32_t entry;

        while (*at && (*at < '0' || *at > '9'))
            at++;
        code = strtol(at, &end, 10);
        at = end;
        g.x = (int)parse_key_int(&at, "x", 10);
        g.y = (int)parse_key_int(&at, "y", 10);
        g.advance = (int)parse_key_int(&at, "w", 10);
        g.x_offset = (int)parse_key_int(&at, "gx", 10);
        g.y_offset = (int)parse_key_int(&at, "gy", 10);
        g.w = (int)parse_key_int(&at, "gw", 10);
        g.h = (int)parse_key_int(&at, "gh", 10);
        g.u0 = g.v0 = g.u1 = g.v1 = 0;
        if (code - f->first < 0 || code - f->first >= f->count)
            continue;
        f->glyphs[code - f->first] = g;
        entry = table + (uint32_t)(code - f->first) * GLYPH_BYTES;
        MEM32(entry) = (uint32_t)g.x;
        MEM32(entry + 4) = (uint32_t)g.y;
        MEM32(entry + 8) = (uint32_t)g.w;
        MEM32(entry + 12) = (uint32_t)g.h;
        MEM32(entry + 16) = (uint32_t)g.x_offset;
        MEM32(entry + 20) = (uint32_t)g.y_offset;
        MEM32(entry + 24) = (uint32_t)g.advance;
    }
    free(copy);
    MEM32(guest + FONT_GLYPHS) = table;
    MEM32(guest + FONT_CELL_HEIGHT) = (uint32_t)f->cell_height;
    MEM32(guest + FONT_ASCENT) = (uint32_t)f->ascent;
    MEM32(guest + FONT_FIRST) = (uint32_t)f->first;
    MEM32(guest + FONT_COUNT) = (uint32_t)f->count;
    for (i = 0; i + 17 <= (int)FONT_NAME_BYTES; i++)     /* [waw-decomp/bro1] 2026-12-01 key prompts */
        if (!memcmp(f->name + i, "i_button_icons_xb", 17))
            f->icons = 1;
    font_count++;
    font_texture(f);
    fprintf(stderr, "[ngl] font %d: 0x%08X \"%.24s\" %d glyphs from %d, cell height %d, texture 0x%08X\n",
            font_count, guest, (const char *)f->name + 4, f->count, f->first, f->cell_height,
            MEM32(guest + FONT_TEXTURE));
    return guest;
}

static const struct glyph *glyph_for(const struct font *f, unsigned char c)
{
    int index = (int)c - f->first;

    return index >= 0 && index < f->count ? &f->glyphs[index] : NULL;
}

static float space_advance(const struct font *f)
{
    const struct glyph *g = glyph_for(f, ' ');

    return g ? (float)g->advance : 0.0f;
}

/* Reads a control code's argument the way nglBuildTextGlyphs does: one byte, the value, one byte. */
static const char *skip_open(const char *p)
{
    return *p ? p + 1 : p;
}

static const char *skip_close(const char *p)
{
    return *p ? p + 1 : p;
}

/* [waw-decomp/bro1] 2026-12-01 input.key_prompts (bro/src/input/bro_key_prompts.c; O/proof/PROOF-hint-glyphs.md).
 * While the keyboard or the mouse was used last, a character of the button font (i_button_icons_xb_<lang>) is drawn
 * as the player's key: a cap the port draws (untextured quads, so it is sharp at any output size) with the key's
 * name in the game's own text font (the font the words around it were drawn in), or for a mouse button a small mouse
 * with that button filled. The look is CoD3's key caps (its hud_overlay DrawKeyCapBox, redrawn here in C, no code
 * taken): a shadow, a dark rounded box, an edge and the name in the menus' gold. It sits where the glyph's picture
 * would (the glyph's box: its gx, gy, gw, gh), as tall as it, and as wide as its name needs; the pen moves by that
 * width, and the line's measure (nglGetTextExtent*) gets the same width, so the game's layout makes room for it. A
 * character with no key (bro_key_prompts_name 0) stays the game's glyph. The fade is the glyph's own alpha. */
#define CAP_FILL            0xCC14100Au     /* AARRGGBB: CoD3's cod3_glyph_fill (14100ACC) */
#define CAP_GOLD            0xFFD6AC68u     /* the menus' gold: CoD3's cod3_glyph_color */
#define CAP_SHADOW          0x8C000000u
#define CAP_NAME_CHARS      32

static struct font *text_font;              /* the last font words were drawn in: the caps' names */

static void lay_out(struct font *f, const char *text, float x, float y, float z, float scale_x, float scale_y,
                    uint32_t color, int draw, float *width, float *height);

static uint32_t faded(uint32_t argb, uint32_t color)
{
    uint32_t alpha = ((argb >> 24) * (color >> 24) + 127u) / 255u;

    return alpha << 24 | (argb & 0x00FFFFFFu);
}

/* One untextured quad, corners a b c d going round (as the quads' 0 1 3 2), at depth z, after the glyphs before it. */
static void blend_quad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy,
                       uint32_t color, float z, uint32_t blend, uint32_t blend_arg)
{
    struct ngl_quad q;
    int i;

    memset(&q, 0, sizeof q);
    q.x[0] = ax; q.y[0] = ay;
    q.x[1] = bx; q.y[1] = by;
    q.x[3] = cx; q.y[3] = cy;
    q.x[2] = dx; q.y[2] = dy;
    for (i = 0; i < 4; i++)
        q.color[i] = color;
    q.z = z;
    q.blend = blend;
    q.blend_arg = blend_arg;
    q.texture = 0;
    ngl_quad_add_host(&q);
}

/* [waw-decomp/bro1] 2026-12-01 glyphkit G6: blend_quad (the quad as before, split so a picture can carry a game quad's
 * blend) with the icon font's blend. */
static void cap_quad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy, uint32_t color,
                     float z, const struct font *icons)
{
    blend_quad(ax, ay, bx, by, cx, cy, dx, dy, color, z, MEM32(icons->guest + FONT_BLEND),
               MEM32(icons->guest + FONT_BLEND_ARG));
}

static void cap_rect(float x0, float y0, float x1, float y1, uint32_t color, float z, const struct font *icons)
{
    if (x1 > x0 && y1 > y0)
        cap_quad(x0, y0, x1, y0, x1, y1, x0, y1, color, z, icons);
}

/* A box with its corners cut by r (an octagon: rounded enough at a glyph's size), filled. */
static void cap_box(float x0, float y0, float x1, float y1, float r, uint32_t color, float z, const struct font *f)
{
    cap_rect(x0, y0 + r, x1, y1 - r, color, z, f);
    cap_rect(x0 + r, y0, x1 - r, y0 + r, color, z, f);
    cap_rect(x0 + r, y1 - r, x1 - r, y1, color, z, f);
    cap_quad(x0 + r, y0, x0 + r, y0, x0 + r, y0 + r, x0, y0 + r, color, z, f);
    cap_quad(x1 - r, y0, x1 - r, y0, x1, y0 + r, x1 - r, y0 + r, color, z, f);
    cap_quad(x1, y1 - r, x1, y1 - r, x1 - r, y1, x1 - r, y1 - r, color, z, f);
    cap_quad(x0, y1 - r, x0, y1 - r, x0 + r, y1 - r, x0 + r, y1, color, z, f);
}

/* The same box's edge, t wide, inside it. */
static void cap_edge(float x0, float y0, float x1, float y1, float r, float t, uint32_t color, float z,
                     const struct font *f)
{
    cap_rect(x0 + r, y0, x1 - r, y0 + t, color, z, f);
    cap_rect(x0 + r, y1 - t, x1 - r, y1, color, z, f);
    cap_rect(x0, y0 + r, x0 + t, y1 - r, color, z, f);
    cap_rect(x1 - t, y0 + r, x1, y1 - r, color, z, f);
    cap_quad(x0 + r, y0, x0 + r, y0 + t, x0 + t, y0 + r, x0, y0 + r, color, z, f);
    cap_quad(x1 - r, y0, x1, y0 + r, x1 - t, y0 + r, x1 - r, y0 + t, color, z, f);
    cap_quad(x1, y1 - r, x1 - r, y1, x1 - r, y1 - t, x1 - t, y1 - r, color, z, f);
    cap_quad(x0, y1 - r, x0 + t, y1 - r, x0 + r, y1 - t, x0 + r, y1, color, z, f);
}

/* MOUSE1..MOUSE5 -> '1'..'5', MWHEELUP 'U', MWHEELDOWN 'D'; 0 for any other key. */
static char mouse_code(const char *name)
{
    if (!strncmp(name, "MOUSE", 5) && name[5] >= '1' && name[5] <= '5' && !name[6])
        return name[5];
    if (!strcmp(name, "MWHEELUP"))
        return 'U';
    if (!strcmp(name, "MWHEELDOWN"))
        return 'D';
    return 0;
}

/* A small mouse inside the cap (x0..x1, y0..y1), the button pressed filled: 1 left, 2 right, 3 or the wheel the
 * middle (with an arrow up or down for the wheel), 4 / 5 the side (back low, forward high). */
static void cap_mouse(float x0, float y0, float x1, float y1, char code, uint32_t gold, float z, const struct font *f)
{
    float h = (y1 - y0) * 0.70f, w = h * 0.62f, mx = (x0 + x1) * 0.5f, top = (y0 + y1) * 0.5f - h * 0.5f;
    float left = mx - w * 0.5f, right = mx + w * 0.5f, bottom = top + h, split = top + h * 0.42f;
    float t = h * 0.07f, r = w * 0.30f, wheel = w * 0.16f;

    cap_edge(left, top, right, bottom, r, t, gold, z, f);
    cap_rect(mx - t * 0.5f, top + t, mx + t * 0.5f, split, gold, z, f);         /* between the buttons */
    cap_rect(left + t, split - t * 0.5f, right - t, split + t * 0.5f, gold, z, f);
    if (code == '1')
        cap_box(left + t, top + t, mx - t * 0.5f, split - t * 0.5f, r - t, gold, z, f);
    else if (code == '2')
        cap_box(mx + t * 0.5f, top + t, right - t, split - t * 0.5f, r - t, gold, z, f);
    else if (code == '3' || code == 'U' || code == 'D')
        cap_rect(mx - wheel, top + h * 0.10f, mx + wheel, split - h * 0.06f, gold, z, f);
    else if (code == '4' || code == '5') {
        float sy = code == '4' ? split + h * 0.12f : split - h * 0.30f;

        cap_rect(left - t * 1.5f, sy, left + t, sy + h * 0.18f, gold, z, f);
    }
    if (code == 'U')        /* an arrow above the mouse */
        cap_quad(mx, y0 + (top - y0) * 0.15f, mx, y0 + (top - y0) * 0.15f, mx + w * 0.35f, top - t * 0.3f,
                 mx - w * 0.35f, top - t * 0.3f, gold, z, f);
    else if (code == 'D')   /* below */
        cap_quad(mx - w * 0.35f, bottom + t * 0.3f, mx + w * 0.35f, bottom + t * 0.3f, mx,
                 y1 - (y1 - bottom) * 0.15f, mx, y1 - (y1 - bottom) * 0.15f, gold, z, f);
}

/* The cap for icon character c with its glyph g at the pen (x, y): drawn when draw, and its width (the pen's move)
 * returned; *right gets its right edge (the line's measure). Returns < 0 when c has no key: the glyph is drawn. */
static float key_cap(struct font *icons, const struct glyph *g, unsigned char c, float x, float y, float z,
                     float scale_x, float scale_y, uint32_t color, int draw, float *right)
{
    char name[CAP_NAME_CHARS];
    struct font *tf = text_font;
    float cap_h, x0, y0, x1, y1, r, t, name_scale = 0, name_w = 0, gap;
    char mouse;

    if (!bro_key_prompts_name(c, name, sizeof name) || !name[0])
        return -1.0f;
    if (!tf) {
        int i;

        for (i = 0; i < font_count && !tf; i++)
            if (!fonts[i].icons)
                tf = &fonts[i];
    }
    mouse = strchr(name, '/') ? 0 : mouse_code(name);
    if (!tf && !mouse)
        return -1.0f;
    cap_h = (float)(g->h > 0 ? g->h : icons->cell_height * 2 / 3) * scale_y;
    x0 = (float)g->x_offset * scale_x + x;
    y0 = (float)g->y_offset * scale_y + y;
    y1 = y0 + cap_h;
    x1 = x0 + cap_h;                    /* at least square */
    if (!mouse) {
        float ascent = (float)(tf->ascent > 0 ? tf->ascent : tf->cell_height * 3 / 4);

        name_scale = cap_h * 0.62f / (ascent > 0 ? ascent : 1.0f);   /* capitals ~0.43 of the cap */
        lay_out(tf, name, 0, 0, 0, name_scale, name_scale, 0xFFFFFFFFu, 0, &name_w, NULL);
        if (x1 < x0 + name_w + cap_h * 0.6f)
            x1 = x0 + name_w + cap_h * 0.6f;    /* margins of 0.3 x the cap's height, as CoD3's */
    }
    gap = (float)(g->advance - g->w - g->x_offset) * scale_x;  /* the glyph's own room after its picture */
    if (gap < 0)
        gap = 0;
    if (right)
        *right = x1;
    if (draw) {
        uint32_t gold = faded(CAP_GOLD, color);

        r = cap_h * 0.16f;
        t = cap_h * 0.06f;
        if (t < 1.0f)
            t = 1.0f;
        cap_box(x0 + t * 1.3f, y0 + t * 1.3f, x1 + t * 1.3f, y1 + t * 1.3f, r, faded(CAP_SHADOW, color), z, icons);
        cap_box(x0, y0, x1, y1, r, faded(CAP_FILL, color), z, icons);
        cap_edge(x0, y0, x1, y1, r, t, gold, z, icons);
        if (mouse) {
            cap_mouse(x0, y0, x1, y1, mouse, gold, z, icons);
        } else {
            /* the capitals centered in the cap: they stand on the baseline (the ascent below the pen) and are
             * about 0.7 of the ascent tall, so their middle is 0.65 of the ascent below the pen */
            float ascent = (float)(tf->ascent > 0 ? tf->ascent : tf->cell_height * 3 / 4) * name_scale;

            lay_out(tf, name, (x0 + x1 - name_w) * 0.5f, (y0 + y1) * 0.5f - ascent * 0.65f, z, name_scale,
                    name_scale, gold, 1, NULL, NULL);
        }
    }
    return x1 - x + gap;
}

#if defined(BRO_HAVE_GLYPHKIT)
/* [waw-decomp/bro1] 2026-12-01 interface.glyph_suite (BRO_GLYPH_SUITE, false; bro_key_prompts_glyphkit): the button font's
 * characters, and the stick clicks the resolver now hands over as BRO_PROMPT_L3 / _R3, drawn as glyphkit's pictures
 * (glyph-suite/glyphkit/INTEGRATION.md, "Big Red One"). Built only when bro/CMakeLists.txt finds the project's
 * glyphkit/ folder (BRO_HAVE_GLYPHKIT); off, or without it, the game's glyphs and the key caps as before.
 *   - Which picture: the character's controller button (the table below, UI_TranslateButtonToken's pairs) in the
 *     family of the controller in use (gk_family_from_device on bro_pad.c's open pad; the original Xbox's,
 *     GK_FAMILY_XBOX, when none or unknown), or with the keyboard or mouse used last (input.key_prompts) the key
 *     bro_key_prompts_name gives, as GK_BTN_KEY (or a mouse button). The look: input.glyphs (BRO_GLYPHS), glyphkit's
 *     style text ("family=xbox color=original ..."), empty for its defaults.
 *   - Size from the live output (rule 1): the glyph's box (the icon font's gh, its height in the line) in target
 *     pixels (ngl_present_pixels_per_unit). One texel per pixel (rule 2): the picture is drawn at a whole pixel as
 *     untextured quads, one a run of equal pixels in a row (ngl_vk takes no picture from the port outside the game's
 *     own textures, and ngl_vk/ isn't this thread's to change); the font's blend, straight alpha. Any frame rate
 *     (rule 3): only the real-time clock goes in. The line's measure uses the picture's width (gap G5).
 *   - BRO_GLYPHKIT_PNG=<folder>: each new picture is written there once (gk_write_png), for the proof. */
#define GK_MOST_RUNS        3000        /* quads a picture at most (a 4K line's glyph: about 900) */

static const struct { unsigned char code; gk_button button; } gk_buttons[] = {
    { '"', GK_BTN_SOUTH }, { '%', GK_BTN_EAST }, { '#', GK_BTN_WEST }, { '$', GK_BTN_NORTH },
    { '&', GK_BTN_LT }, { '!', GK_BTN_RT }, { '\'', GK_BTN_WHITE }, { '(', GK_BTN_BLACK },
    { '-', GK_BTN_START }, { '1', GK_BTN_BACK }, { ')', GK_BTN_DPAD_UP }, { ',', GK_BTN_DPAD_DOWN },
    { '+', GK_BTN_DPAD_LEFT }, { '*', GK_BTN_DPAD_RIGHT }, { '/', GK_BTN_DPAD_UPDOWN },
    { '.', GK_BTN_DPAD_LEFTRIGHT }, { '0', GK_BTN_DPAD }, { BRO_PROMPT_L3, GK_BTN_L3 }, { BRO_PROMPT_R3, GK_BTN_R3 },
};

static int64_t gk_now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void gk_proof_png(const gk_image *im, gk_family family, gk_button button)
{
    static int checked;
    static const char *folder;
    static uint64_t written[64];
    static unsigned written_count;
    char path[600];

    if (!checked) {
        checked = 1;
        folder = getenv("BRO_GLYPHKIT_PNG");
    }
    if (!folder || !*folder || written_count >= 64u)
        return;
    for (unsigned i = 0; i < written_count; i++)
        if (written[i] == im->key)
            return;
    written[written_count++] = im->key;
    snprintf(path, sizeof path, "%s/bro_gk_%u_%s_%s_%dx%d.png", folder, written_count, gk_family_key(family),
             gk_button_key(button), im->width, im->height);
    fprintf(stderr, "[glyphkit] %s %s\n", gk_write_png(path, im->rgba, im->width * 4, im->width, im->height)
            ? "wrote" : "could not write", path);
}

/* The picture's pixels as quads: px0, py0 its top left in target pixels. */
static void gk_draw_picture(const gk_image *im, float px0, float py0, float sx, float sy, float ox, float oy,
                            uint32_t color, float z, uint32_t blend, uint32_t blend_arg)
{
    int runs = 0;

    for (int row = 0; row < im->height; row++) {
        const uint8_t *line = im->rgba + (size_t)row * (size_t)im->width * 4u;
        const float y0 = (py0 + (float)row - oy) / sy, y1 = (py0 + (float)row + 1.0f - oy) / sy;

        for (int col = 0; col < im->width;) {
            const uint8_t *px = line + (size_t)col * 4u;
            int end = col + 1;
            uint32_t a, argb;

            while (end < im->width && !memcmp(line + (size_t)end * 4u, px, 4))
                end++;
            a = px[3];
            if (a && runs++ < GK_MOST_RUNS) {
                uint32_t r = (px[0] * 255u + a / 2u) / a, g = (px[1] * 255u + a / 2u) / a;
                uint32_t b = (px[2] * 255u + a / 2u) / a;     /* premultiplied -> straight */

                argb = a << 24 | (r > 255u ? 255u : r) << 16 | (g > 255u ? 255u : g) << 8 | (b > 255u ? 255u : b);
                const float x0 = (px0 + (float)col - ox) / sx, x1 = (px0 + (float)end - ox) / sx;

                blend_quad(x0, y0, x1, y0, x1, y1, x0, y1, faded(argb, color), z, blend, blend_arg);
            }
            col = end;
        }
    }
}

/* [waw-decomp/bro1] 2026-12-01 glyphkit G6: gk_glyph's look and picture cache, shared with the menu footers. */
static gk_style gk_look;
static gk_cache *gk_pictures;

static gk_cache *gk_ready(void)
{
    static unsigned read_at;

    /* [waw-decomp/bro1] 2026-12-01 the look, again whenever the F2 rows change a glyph setting (the generation):
     * input.glyphs' full style text (BRO_GLYPHS, empty: glyphkit's defaults), then the rows' family and shape on
     * top (interface.glyph_family / BRO_GLYPH_FAMILY "auto", interface.glyph_shape / BRO_GLYPH_SHAPE "filled");
     * the cached pictures of the old look are dropped. */
    if (read_at != bro_key_prompts_glyph_generation()) {
        const char *text = bro_setting_text("input.glyphs", "BRO_GLYPHS");
        const char *family_key = bro_setting_text("interface.glyph_family", "BRO_GLYPH_FAMILY");
        const char *shape_key = bro_setting_text("interface.glyph_shape", "BRO_GLYPH_SHAPE");
        gk_family family;

        read_at = bro_key_prompts_glyph_generation();
        gk_style_default(&gk_look);
        if (text && *text) {
            int bad = gk_style_parse(&gk_look, text);

            fprintf(stderr, "[glyphkit] input.glyphs \"%s\"%s\n", text, bad ? ": some fields not understood" : "");
        }
        if (family_key && *family_key) {
            if (gk_family_from_key(family_key, &family))
                gk_look.family = family;
            else
                fprintf(stderr, "[glyphkit] interface.glyph_family \"%s\" isn't a family; kept %s\n", family_key,
                        gk_family_key(gk_look.family));
        }
        if (shape_key && *shape_key) {
            int shape;

            for (shape = 0; shape < GK_SHAPE_COUNT && strcmp(shape_key, gk_shape_key((gk_shape)shape)); shape++)
                ;
            if (shape < GK_SHAPE_COUNT)
                gk_look.shape = (gk_shape)shape;
        }
        fprintf(stderr, "[glyphkit] look: family %s, shape %s\n", gk_family_key(gk_look.family),
                gk_shape_key(gk_look.shape));
        if (!gk_pictures)
            gk_pictures = gk_cache_create(256);
        else
            gk_cache_clear(gk_pictures);
    }
    return gk_pictures;
}

/* [waw-decomp/bro1] 2026-12-01 glyphkit G6: which picture stands for character c (gk_glyph's choice, split out for
 * the menu footers): *button, *family and, for a key, its name in name[] (*label); 0 when none. */
static int gk_choose(unsigned char c, char *name, size_t name_size, const char **label, gk_button *out_button,
                     gk_family *out_family)
{
    const char *device_name = NULL;
    gk_button button = GK_BTN_COUNT;
    gk_family family;
    uint16_t vendor = 0, product = 0;
    int keys;

    *label = NULL;
    keys = bro_key_prompts_keys_now() && bro_key_prompts_name(c, name, name_size) && name[0];
    if (keys) {
        const char m = strchr(name, '/') ? 0 : mouse_code(name);

        button = m == '1' ? GK_BTN_MOUSE_LEFT : m == '2' ? GK_BTN_MOUSE_RIGHT : m == '3' ? GK_BTN_MOUSE_MIDDLE
               : m == '4' ? GK_BTN_MOUSE_4 : m == '5' ? GK_BTN_MOUSE_5 : m == 'U' ? GK_BTN_WHEEL_UP
               : m == 'D' ? GK_BTN_WHEEL_DOWN : GK_BTN_KEY;
        if (button == GK_BTN_KEY)
            *label = name;
    } else {
        for (size_t i = 0; i < sizeof gk_buttons / sizeof gk_buttons[0]; i++)
            if (gk_buttons[i].code == c)
                button = gk_buttons[i].button;
        if (button == GK_BTN_COUNT)
            return 0;
    }
    family = gk_resolve_family(&gk_look, bro_pad_controller_ids(&vendor, &product, &device_name)
                               ? gk_family_from_device(vendor, product, device_name) : GK_FAMILY_AUTO, keys,
                               GK_FAMILY_XBOX);
    *out_family = gk_family_for_button(family, button);
    *out_button = button;
    return 1;
}

/* As key_cap: the picture for character c (g: its icon-font glyph, NULL for BRO_PROMPT_L3 / _R3 in a text font) at
 * the pen; drawn when draw; the pen's move returned, *right its right edge; < 0 when there is no picture for c. */
static float gk_glyph(struct font *f, const struct glyph *g, unsigned char c, float x, float y, float z,
                      float scale_x, float scale_y, uint32_t color, int draw, float *right)
{
    gk_cache *cache = gk_ready();
    char name[CAP_NAME_CHARS];
    const char *label = NULL;
    gk_button button = GK_BTN_COUNT;
    gk_family family = GK_FAMILY_XBOX;
    float sx = 1, sy = 1, ox = 0, oy = 0, box_h, x0, y0, text_px, gap = 0, width;
    int pic_w = 0, pic_h = 0;
    const gk_image *im = NULL;

    if (!cache || !gk_choose(c, name, sizeof name, &label, &button, &family))
        return -1.0f;
    ngl_present_pixels_per_unit(&sx, &sy, &ox, &oy);
    if (g) {
        box_h = (float)(g->h > 0 ? g->h : f->cell_height * 2 / 3) * scale_y;
        x0 = (float)g->x_offset * scale_x + x;
        y0 = (float)g->y_offset * scale_y + y;
        gap = (float)(g->advance - g->w - g->x_offset) * scale_x;
        if (gap < 0)
            gap = 0;
    } else {                            /* L3 / R3 among words: the text's capitals' height, mid-line */
        box_h = (float)(f->ascent > 0 ? f->ascent : f->cell_height * 3 / 4) * scale_y;
        x0 = x;
        y0 = y + ((float)f->cell_height * scale_y - box_h) * 0.5f;
        gap = box_h * 0.15f;
    }
    text_px = box_h * sy;
    if (!(text_px > 0.0f) || !(sx > 0.0f))
        return -1.0f;
    if (draw) {
        im = gk_cache_get(cache, &gk_look, family, button, label, text_px, gk_now_ms());
        if (!im || !im->rgba)
            return -1.0f;
        pic_w = im->width;
        pic_h = im->height;
    } else {
        gk_measure(&gk_look, family, button, label, text_px, &pic_w, &pic_h);
    }
    width = (float)pic_w / sx;
    if (right)
        *right = x0 + width;
    if (draw) {
        const float px0 = floorf(x0 * sx + ox + 0.5f);
        const float py0 = floorf((y0 + box_h * 0.5f) * sy + oy - (float)pic_h * 0.5f + 0.5f);

        gk_draw_picture(im, px0, py0, sx, sy, ox, oy, color, z, MEM32(f->guest + FONT_BLEND),
                        MEM32(f->guest + FONT_BLEND_ARG));
        gk_proof_png(im, family, button);
    }
    return x0 + width - x + gap;
}
#endif

/* [waw-decomp/bro1] 2026-12-01 glyphkit G6, the menu footers (O/proof/PROOF-M8-R-W-glyphkit.md "Menu footers are
 * separate pictures"; HINT-INVENTORY.md "Other button and hint pictures"). The front end's panels draw the footers'
 * buttons as their own 32x32 textures (xbox_abutton, _bbutton, _xbutton, _ybutton), one game quad each, so the
 * button font's path above never sees them. With input.glyphkit on, ngl_quad_add hands each such quad here and it is
 * drawn as glyphkit's picture instead: the same choice as the font's A / B / X / Y characters (A -> SOUTH, B -> EAST,
 * X -> WEST, Y -> NORTH, in the family of the controller in use; on the keyboard the key bro_key_prompts_name gives),
 * the quad's height in target pixels (ngl_present_pixels_per_unit, so per draw, at any resolution), centered in the
 * quad's box at a whole pixel, the quad's fade (its alpha) and depth. The quad's own blend when it is translucent,
 * else the fonts' (2, 2): the picture's edges are partly transparent. Off (the default), or with no picture, the
 * game's quad as before. Any frame rate: nothing but the real-time clock (the cache's ages) goes in. */
int ngl_font_footer_picture(const struct ngl_quad *quad)
{
#if defined(BRO_HAVE_GLYPHKIT)
    static const struct { const char *texture; unsigned char code; } footers[] = {
        { "xbox_abutton", '"' }, { "xbox_bbutton", '%' }, { "xbox_xbutton", '#' }, { "xbox_ybutton", '$' },
    };
    static unsigned long drawn;
    gk_cache *cache;
    char name[CAP_NAME_CHARS];
    const char *label = NULL;
    gk_button button = GK_BTN_COUNT;
    gk_family family = GK_FAMILY_XBOX;
    const gk_image *im;
    float sx = 1, sy = 1, ox = 0, oy = 0, x0, y0, x1, y1;
    unsigned char c = 0;
    const char *texture = "";
    uint32_t blend = 2u, blend_arg = 2u;

    if (!quad || !quad->texture || !bro_key_prompts_glyphkit())
        return 0;
    for (size_t i = 0; i < sizeof footers / sizeof footers[0] && !c; i++)
        if (ngl_texture_quad_named(quad->texture, footers[i].texture)) {
            c = footers[i].code;
            texture = footers[i].texture;
        }
    if (!c || !(cache = gk_ready()) || !gk_choose(c, name, sizeof name, &label, &button, &family))
        return 0;
    x0 = x1 = quad->x[0];
    y0 = y1 = quad->y[0];
    for (int i = 1; i < 4; i++) {
        x0 = fminf(x0, quad->x[i]);
        x1 = fmaxf(x1, quad->x[i]);
        y0 = fminf(y0, quad->y[i]);
        y1 = fmaxf(y1, quad->y[i]);
    }
    ngl_present_pixels_per_unit(&sx, &sy, &ox, &oy);
    if (!(sx > 0.0f) || !(sy > 0.0f) || !((y1 - y0) * sy >= 1.0f) || !(x1 > x0))
        return 0;
    im = gk_cache_get(cache, &gk_look, family, button, label, (y1 - y0) * sy, gk_now_ms());
    if (!im || !im->rgba)
        return 0;
    if (((1u << (quad->blend & 31)) & 3u) == 0) {   /* translucent (ngl_quad.c's test): keep the game's blend */
        blend = quad->blend;
        blend_arg = quad->blend_arg;
    }
    gk_draw_picture(im, floorf((x0 + x1) * 0.5f * sx + ox - (float)im->width * 0.5f + 0.5f),
                    floorf((y0 + y1) * 0.5f * sy + oy - (float)im->height * 0.5f + 0.5f), sx, sy, ox, oy,
                    quad->color[0], quad->z, blend, blend_arg);
    gk_proof_png(im, family, button);
    if (!drawn++)
        fprintf(stderr, "[glyphkit] menu footer %s drawn as glyphkit's %s %s (%dx%d); counted from here on: "
                "BRO_GLYPHKIT_PNG writes each picture\n", texture, gk_family_key(family), gk_button_key(button),
                im->width, im->height);
    return 1;
#else
    (void)quad;
    return 0;
#endif
}

/* Lays out text as nglBuildTextGlyphs does; quads when draw, else only the extent. */
static void lay_out(struct font *f, const char *text, float x, float y, float z, float scale_x, float scale_y,
                    uint32_t color, int draw, float *width, float *height)
{
    float start_x = x, line_scale = scale_y, widest = 0, top = y, line_end = x;
    uint32_t texture = draw ? font_texture(f) : 0;
    const char *p = text;

    if (draw && !texture)
        return;
    while (*p) {
        unsigned char c = (unsigned char)*p++;
        char *end;

        switch (c) {
        case CODE_COLOR: {
            unsigned long rgba;

            p = skip_open(p);
            rgba = strtoul(p, &end, 16);
            p = skip_close(end);
            color = (uint32_t)(rgba << 24 | rgba >> 8);
            break;
        }
        case CODE_SCALE:
            p = skip_open(p);
            scale_x = scale_y = (float)strtod(p, &end);
            p = skip_close(end);
            if (line_scale < scale_y)
                line_scale = scale_y;
            break;
        case CODE_SCALE_XY:
            p = skip_open(p);
            scale_x = (float)strtod(p, &end);
            p = skip_close(end);
            scale_y = (float)strtod(p, &end);
            p = skip_close(end);
            if (line_scale < scale_y)
                line_scale = scale_y;
            break;
        case '\t':
            x += space_advance(f) * scale_x * 4.0f;
            break;
        case '\n':
            if (line_end - start_x > widest)
                widest = line_end - start_x;
            y += (float)f->cell_height * line_scale;
            x = line_end = start_x;
            line_scale = scale_y;
            break;
        case ' ':
            x += space_advance(f) * scale_x;
            break;
        default: {
            const struct glyph *g = glyph_for(f, c);

#if defined(BRO_HAVE_GLYPHKIT)
            /* [waw-decomp/bro1] 2026-12-01 input.glyphkit: the button font's characters and the stick clicks */
            if ((f->icons ? g != NULL : (c == BRO_PROMPT_L3 || c == BRO_PROMPT_R3)) && bro_key_prompts_glyphkit()) {
                float right = x, moved = gk_glyph(f, f->icons ? g : NULL, c, x, y, z, scale_x, scale_y, color, draw,
                                                  &right);

                if (moved >= 0) {
                    x += moved;
                    line_end = right;
                    break;
                }
            }
#endif
            if (!g)
                break;
            if (f->icons && bro_key_prompts_keys_now()) {      /* [waw-decomp/bro1] 2026-12-01 key prompts */
                float right = x, moved = key_cap(f, g, c, x, y, z, scale_x, scale_y, color, draw, &right);

                if (moved >= 0) {
                    x += moved;
                    line_end = right;
                    break;
                }
            }
            if (draw && g->w > 0 && g->h > 0) {
                struct ngl_quad q;
                float x0 = (float)g->x_offset * scale_x + x, y0 = (float)g->y_offset * scale_y + y;
                float x1 = (float)g->w * scale_x + x0, y1 = (float)g->h * scale_y + y0;
                int i;

                memset(&q, 0, sizeof q);
                q.x[0] = x0; q.y[0] = y0; q.u[0] = g->u0; q.v[0] = g->v0;
                q.x[1] = x1; q.y[1] = y0; q.u[1] = g->u1; q.v[1] = g->v0;
                q.x[2] = x0; q.y[2] = y1; q.u[2] = g->u0; q.v[2] = g->v1;
                q.x[3] = x1; q.y[3] = y1; q.u[3] = g->u1; q.v[3] = g->v1;
                for (i = 0; i < 4; i++)
                    q.color[i] = color;
                q.z = z;
                q.blend = MEM32(f->guest + FONT_BLEND);
                q.blend_arg = MEM32(f->guest + FONT_BLEND_ARG);
                q.texture = texture;
                ngl_quad_add_host(&q);
            }
            x += (float)g->advance * scale_x;
            /* nglGetTextExtent measures a line to its last glyph's right edge, not to the pen */
            line_end = (float)(g->x_offset - g->advance + g->w) * scale_x + x;
            break;
        }
        }
    }
    if (line_end - start_x > widest)
        widest = line_end - start_x;
    if (width)
        *width = widest;
    if (height)
        *height = y - top + (float)f->cell_height * line_scale;
}

/* The game's vsprintf, for the *f functions: format and arguments in guest memory, cdecl (doubles take 8 bytes). */
static void guest_format(char *out, size_t size, uint32_t format, uint32_t args)
{
    const char *f = (const char *)XBOX_PTR(format);
    size_t used = 0;

    if (!format) {
        out[0] = '\0';
        return;
    }
    while (*f && used + 1 < size) {
        char spec[32], piece[MAX_TEXT];
        size_t n = 0;
        int written = 0;

        if (*f != '%') {
            out[used++] = *f++;
            continue;
        }
        spec[n++] = *f++;
        while (*f && strchr("-+ #0123456789.", *f) && n < sizeof spec - 4)
            spec[n++] = *f++;
        while (*f == 'l' || *f == 'h' || *f == 'I' || *f == '6' || *f == '4')
            f++;                                /* sizes: all 32-bit here but %f */
        if (!*f)
            break;
        spec[n++] = *f;
        spec[n] = '\0';
        switch (*f++) {
        case 'd': case 'i': case 'c':
            written = snprintf(piece, sizeof piece, spec, (int)MEM32(args));
            args += 4;
            break;
        case 'u': case 'x': case 'X': case 'o':
            written = snprintf(piece, sizeof piece, spec, (unsigned)MEM32(args));
            args += 4;
            break;
        case 's': {
            uint32_t s = MEM32(args);

            written = snprintf(piece, sizeof piece, spec, s ? (const char *)XBOX_PTR(s) : "(null)");
            args += 4;
            break;
        }
        case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': {
            uint64_t bits = (uint64_t)MEM32(args) | (uint64_t)MEM32(args + 4) << 32;
            double value;

            memcpy(&value, &bits, sizeof value);
            written = snprintf(piece, sizeof piece, spec, value);
            args += 8;
            break;
        }
        case '%':
            written = snprintf(piece, sizeof piece, "%%");
            break;
        default:
            written = snprintf(piece, sizeof piece, "%s", spec);
            break;
        }
        if (written > 0) {
            size_t take = (size_t)written < sizeof piece ? (size_t)written : sizeof piece - 1;

            if (take > size - 1 - used)
                take = size - 1 - used;
            memcpy(out + used, piece, take);
            used += take;
        }
    }
    out[used] = '\0';
}

/* [acct2-bro-game] BRO_TEXT_LOG=<file>: the text on the screen, for documenting the menus (dev/agents/acct2-bro-game/
 * MENUS.md) from scripted runs. Each second's strings, without their control codes, top to bottom (then left to
 * right), go into the file as one line ("<seconds>  <y>: <text> #<color> | ..."), when they differ from the second
 * before. The color (the string's own first color code, else the one it is drawn with) shows which item a menu has
 * picked out. The seconds count from the first text drawn. */
#define SCREEN_TEXTS        96
#define SCREEN_TEXT_CHARS   96

struct screen_text {
    float x, y;
    uint32_t color;
    char text[SCREEN_TEXT_CHARS];
};

static struct {
    int state;                  /* 0: BRO_TEXT_LOG not read yet, 1: logging, -1: off */
    FILE *file;
    struct timespec start;
    long second;
    int count, shown_count;
    struct screen_text now[SCREEN_TEXTS], shown[SCREEN_TEXTS];
} screen_log;

/* The text as it shows: the color and scale codes and other control bytes left out. The first color code's color
 * goes into *color; *color is left alone when there is none. */
static void plain_text(const char *text, char *out, size_t size, uint32_t *color)
{
    const char *p = text;
    size_t used = 0;
    int colored = 0;

    while (*p && used + 1 < size) {
        unsigned char c = (unsigned char)*p++;
        char *end;

        if (c == CODE_COLOR) {
            unsigned long code;

            p = skip_open(p);
            code = strtoul(p, &end, 16);
            p = skip_close(end);
            if (!colored) {
                *color = (uint32_t)code;
                colored = 1;
            }
        } else if (c == CODE_SCALE || c == CODE_SCALE_XY) {
            p = skip_open(p);
            strtod(p, &end);
            p = skip_close(end);
            if (c == CODE_SCALE_XY) {
                strtod(p, &end);
                p = skip_close(end);
            }
        } else if (c >= 0x20) {
            out[used++] = (char)c;
        } else if (c == '\n' || c == '\t') {
            out[used++] = ' ';
        }
    }
    out[used] = '\0';
}

static int by_place(const void *a, const void *b)
{
    const struct screen_text *s = a, *t = b;

    if (s->y != t->y)
        return s->y < t->y ? -1 : 1;
    return s->x < t->x ? -1 : s->x > t->x;
}

static void screen_log_second(void)
{
    int i, same = screen_log.count == screen_log.shown_count;

    qsort(screen_log.now, (size_t)screen_log.count, sizeof screen_log.now[0], by_place);
    for (i = 0; same && i < screen_log.count; i++)
        same = !strcmp(screen_log.now[i].text, screen_log.shown[i].text)
               && screen_log.now[i].color == screen_log.shown[i].color;
    if (!same && screen_log.count) {
        fprintf(screen_log.file, "%4ld ", screen_log.second);
        for (i = 0; i < screen_log.count; i++)
            fprintf(screen_log.file, "%s %.0f: %s #%08X", i ? " |" : "", screen_log.now[i].y, screen_log.now[i].text,
                    screen_log.now[i].color);
        fprintf(screen_log.file, "\n");
        fflush(screen_log.file);
    }
    memcpy(screen_log.shown, screen_log.now, sizeof screen_log.now);
    screen_log.shown_count = screen_log.count;
    screen_log.count = 0;
}

static void screen_log_text(const char *text, float x, float y, uint32_t color)
{
    struct timespec now;
    long second;
    char plain[SCREEN_TEXT_CHARS];
    int i;

    if (!screen_log.state) {
        const char *path = bro_getenv_utf8("BRO_TEXT_LOG");   /* UTF-8 [waw-decomp/bro1] 2026-12-07 */

        screen_log.file = path && *path ? bro_fopen_utf8(path, "w") : NULL;          /* [waw-decomp/bro1] 2026-12-07 */
        screen_log.state = screen_log.file ? 1 : -1;
        clock_gettime(CLOCK_MONOTONIC, &screen_log.start);
        screen_log.second = 0;
    }
    if (screen_log.state < 0)
        return;
    clock_gettime(CLOCK_MONOTONIC, &now);
    second = (long)(now.tv_sec - screen_log.start.tv_sec);
    if (second != screen_log.second) {
        screen_log_second();
        screen_log.second = second;
    }
    plain_text(text, plain, sizeof plain, &color);
    if (!plain[0] || screen_log.count == SCREEN_TEXTS)
        return;
    for (i = 0; i < screen_log.count; i++)
        if (!strcmp(screen_log.now[i].text, plain))
            return;
    screen_log.now[screen_log.count].x = x;
    screen_log.now[screen_log.count].y = y;
    screen_log.now[screen_log.count].color = color;
    memcpy(screen_log.now[screen_log.count].text, plain, sizeof plain);
    screen_log.count++;
}

/* [waw-decomp/bro1] 2026-11-25 display.pc_wording (BRO_PC_WORDING, false): the console's words in the game's text
 * said for a PC as it is drawn (and measured, so it stays centred): "Xbox" becomes "PC" ("your Xbox", "the Xbox's hard
 * disk", "Xbox console"), but not in "Xbox Live" (its menus stay as they are), and "START" in a "Press START" becomes
 * "ENTER or START". Every string the game draws comes through here (nglListAddText and its measures), in every language
 * the discs have; the words matched are the English ones, other languages keep theirs. Returns text, or out. */
static const char *pc_wording(const char *text, char *out, size_t size)
{
    static int on = -1;
    size_t n = 0;
    const char *at;

    if (on < 0)
        on = bro_setting_bool("display.pc_wording", "BRO_PC_WORDING", 0);
    if (!on || !text || (!strstr(text, "Xbox") && !strstr(text, "START")))
        return text;
    for (at = text; *at && n + 16 < size;) {
        if (!strncmp(at, "Xbox console", 12)) {
            memcpy(out + n, "PC", 2);
            n += 2;
            at += 12;
        } else if (!strncmp(at, "Xbox", 4) && strncmp(at, "Xbox Live", 9) && strncmp(at, "Xbox_", 5)) {
            memcpy(out + n, "PC", 2);
            n += 2;
            at += 4;
        } else if ((at == text || at[-1] == ' ') && !strncmp(at, "START", 5) && (at[5] == ' ' || at[5] == '\0' ||
                   at[5] == '.' || at[5] == ',') && at - text >= 6 && !strncmp(at - 6, "Press ", 6)) {
            memcpy(out + n, "ENTER or START", 14);
            n += 14;
            at += 5;
        } else {
            out[n++] = *at++;
        }
    }
    out[n] = '\0';
    return out;
}

static void add_text(uint32_t font, const char *text, uint32_t at)
{
    char worded[MAX_TEXT];

    text = pc_wording(text, worded, sizeof worded);     /* [waw-decomp/bro1] */
    struct font *f = font_for(font);

    /* at: x, y, z, color, scale x, scale y, as the guest passed them */
    if (!f || !text || !*text)
        return;
    if (!f->icons) {
        text_font = f;          /* [waw-decomp/bro1] 2026-12-01 the caps' names: the words' font */
        screen_log_text(text, as_float(MEM32(at)), as_float(MEM32(at + 4)), MEM32(at + 12));
    } else {
        /* [waw-decomp/bro1] 2026-12-01 BRO_TEXT_LOG: a button as "{a}" (the game's glyph) or "[F]" (a key cap), so a
         * screenshot test can read which was drawn */
        char shown[SCREEN_TEXT_CHARS], name[32];
        const char *p;
        size_t used = 0;
        int keys = bro_key_prompts_keys_now();

        shown[0] = '\0';
        for (p = text; *p && used + 40 < sizeof shown; p++) {
            unsigned char c = (unsigned char)*p;

            if (c <= ' ')
                continue;
            if (keys && bro_key_prompts_name(c, name, sizeof name))
                used += (size_t)snprintf(shown + used, sizeof shown - used, "[%s]", name);
            else
                used += (size_t)snprintf(shown + used, sizeof shown - used, "{%c}", c);
        }
        screen_log_text(shown, as_float(MEM32(at)), as_float(MEM32(at + 4)), MEM32(at + 12));
    }
    if (bro_pad_waiting_for_text()) {
        char plain[SCREEN_TEXT_CHARS];
        uint32_t color = 0;

        plain_text(text, plain, sizeof plain, &color);
        bro_pad_text_drawn(plain);
    }
    if (texts_shown < TEXTS_SHOWN && strcmp(text, last_shown)) {
        const struct ngl_loaded_texture *t = ngl_texture_loaded(font_texture(f));

        texts_shown++;
        snprintf(last_shown, sizeof last_shown, "%s", text);
        fprintf(stderr, "[ngl] text \"%.40s\" font %08X at (%.1f, %.1f) z %.3f color %08X scale %.2f x %.2f texture "
                "%08X %s\n", text, font, as_float(MEM32(at)), as_float(MEM32(at + 4)), as_float(MEM32(at + 8)),
                MEM32(at + 12),
                as_float(MEM32(at + 16)), as_float(MEM32(at + 20)), MEM32(font + FONT_TEXTURE),
                t ? "decoded" : "not decoded");
    }
    ngl_screen_item_begin();            /* a string alone is an item too; inside a prompt it is part of the prompt */
    lay_out(f, text, as_float(MEM32(at)), as_float(MEM32(at + 4)), as_float(MEM32(at + 8)),
            as_float(MEM32(at + 16)), as_float(MEM32(at + 20)), MEM32(at + 12), 1, NULL, NULL);
    ngl_screen_item_end();
}

void ngl_text_add(uint32_t font, uint32_t text, uint32_t args)
{
    if (text)
        add_text(font, (const char *)XBOX_PTR(text), args);
}

void ngl_text_addf(uint32_t args)
{
    char text[MAX_TEXT];

    guest_format(text, sizeof text, MEM32(args + 28), args + 32);
    add_text(MEM32(args), text, args + 4);
}

static void extent(uint32_t font, const char *text, uint32_t width_out, uint32_t height_out, float scale_x,
                   float scale_y)
{
    struct font *f = font_for(font);
    float width = 0, height = 0;
    char worded[MAX_TEXT];

    text = pc_wording(text, worded, sizeof worded);     /* [waw-decomp/bro1] measured as drawn */
    if (f && text)
        lay_out(f, text, 0, 0, 0, scale_x, scale_y, 0xFFFFFFFFu, 0, &width, &height);
    /* integers, truncated, as the original's _ftol stores them (its callers read them as unsigned ints) */
    if (width_out)
        MEM32(width_out) = (uint32_t)(int32_t)width;
    if (height_out)
        MEM32(height_out) = (uint32_t)(int32_t)height;
}

void ngl_text_extent(uint32_t args)
{
    uint32_t text = MEM32(args + 4);

    extent(MEM32(args), text ? (const char *)XBOX_PTR(text) : NULL, MEM32(args + 8), MEM32(args + 12),
           as_float(MEM32(args + 16)), as_float(MEM32(args + 20)));
}

void ngl_text_extentf(uint32_t args)
{
    char text[MAX_TEXT];

    guest_format(text, sizeof text, MEM32(args + 12), args + 16);
    extent(MEM32(args), text, MEM32(args + 4), MEM32(args + 8), 1.0f, 1.0f);
}

void ngl_text_sizef(uint32_t args)
{
    char text[MAX_TEXT];

    guest_format(text, sizeof text, MEM32(args + 20), args + 24);
    extent(MEM32(args), text, MEM32(args + 4), MEM32(args + 8), as_float(MEM32(args + 12)),
           as_float(MEM32(args + 16)));
}
