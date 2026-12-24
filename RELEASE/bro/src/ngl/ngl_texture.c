/* [acct2-bro] Big Red One port: the part of nglTexture_Lock the game's own code depends on.
 *
 * nglTexture_Lock(texture, flags) (0x0006A820) locks level 0 of the texture's Direct3D texture (at +0x30) into the
 * texture's own D3DLOCKED_RECT, pitch at +0x1C and pixel pointer at +0x20, and returns 1. Callers then write through
 * that pointer: the movie player (0x000CE210) decodes every frame straight into a locked texture. The stand-in left
 * the rectangle as it was (zero, in the zeroed block nglGetBackBufferTexture hands out), so the movie wrote its first
 * frame from guest address 0 upward, over the game's own code, and the decoder's next switch jump read pixels where
 * its jump table had been.
 *
 * Until NGL is rewritten on Vulkan, every lock gets guest memory and a pitch of width x 4 bytes; what is written
 * there is thrown away, except the picture the present shows. ([waw-decomp/bro1] 2026-12-01: a buffer per texture,
 * sized to it, see C2 below; it was one 8 MB buffer for every lock.) A texture with no size recorded at
 * +0x10 / +0x14 (the stand-in back buffer) is taken as the 640 x 480 screen the stand-ins report.
 *
 * Not done: the real function also sets up XGraphics' swizzler (Swizzler_Init) for swizzled textures; nothing is
 * drawn yet, so nothing reads swizzled pixels back.
 *
 * nglGetBackBufferTexture (0x0006AAE0) hands out the stand-in back buffer: its zeroed block with the screen's size
 * written at +0x10 / +0x14. The game's viewport code (0x00061B70) takes a scene's size from its render target (scene
 * +0x2F8) unless that texture's flags (+0x28) say "the screen"; with a size of 0 it divided by zero, every scene's
 * viewport (+0x338) came out NaN, and so did every projection nglUpdateScene made from it (run 102). That size wasn't
 * the one missing (run 103): the scenes had no render target at all (+0x2F8 zero, run 104), because nglSetRenderTarget
 * (0x00073A70) was a stand-in that did nothing. It only records the target in the current scene (scene +0x2F8, and
 * +0x08 = 6), so it is done here as the game does it.
 *
 * For checking what the game writes before anything is drawn: BRO_DUMP_LOCK=<n> BRO_DUMP_PATH=<file.ppm> saves the
 * lock buffer, as the n-th lock finds it (what the texture's lock before it wrote), as a picture, taking the pixels
 * as 32-bit X8R8G8B8 in rows of the pitch. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* xbox_HeapAlloc: guest memory */
#include "ngl_texture.h"
#include "ngl_log.h"                /* ngl_stand_in_block */
#include "bro_viewstate.h"          /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */
#include "bro_path.h"               /* BRO_DUMP_PATH: a UTF-8 path [waw-decomp/bro1] 2026-12-07 */

/* nglTexture fields (from nglTexture_Lock itself) */
#define TEXTURE_WIDTH        0x10u
#define TEXTURE_HEIGHT       0x14u
#define TEXTURE_LOCK_PITCH   0x1Cu
#define TEXTURE_LOCK_BITS    0x20u

#define LOCK_BYTES           (8u << 20)
#define BYTES_PER_PIXEL      4u
#define SCREEN_WIDTH         640u
#define SCREEN_HEIGHT        480u

#define NGL_VBLANK_COUNT     0x009028E4u    /* see ngl_frame_clock.c */
#define NGL_CURRENT_SCENE    0x0090259Cu    /* the scene being set up */
#define SCENE_STATE          0x08u
#define SCENE_RENDER_TARGET  0x2F8u

/* [waw-decomp/bro1] 2026-12-01 C2 and audit O (BRO-32BIT-AUDIT 2.7, 3.5): each locked texture gets a buffer of its
 * own, pitch x height bytes (checked in 64 bits), kept for its next lock and grown if it grows. The game locks five
 * places (nglCreateWhiteTexture 0x00063402, nglWriteTGA 0x0006AF53, 0x000726C0's 0x00072807, nglUpdateFogTable
 * 0x000729AE, the film decoder 0x000CE4F7), each unlocking before any other lock: locks never nest, but a picture
 * is read by ngl_present.c after its unlock, so a second texture locked in that frame (a fog table) used to write
 * over it in the one shared buffer. "The last lock" for the present is now the last lock of a picture (a texture of
 * PICTURE_PIXELS or more), each texture keeping its own pixels. A side over LOCK_MOST_SIDE (the console's largest
 * texture) is refused loudly: a pitch of 0 and a one-row sink, so every row lands on row 0 and nothing past it is
 * written (unless the width itself is over LOCK_MOST_SIDE, which is logged as not made safe). nglTexture_Lock's
 * stand-in returns 1 whatever happens (no caller checks it), so the refusal can't be an error code.
 * BRO_TEXLOCK_LEGACY=1: as before (one 8 MB buffer for every lock, any lock is "the last"). */
#define LOCK_SLOTS           16
#define LOCK_MOST_SIDE       4096u
#define PICTURE_PIXELS       (320u * 240u)

struct lock_slot {
    uint32_t texture, buffer, bytes;        /* bytes: what buffer holds */
    uint32_t width, height;                 /* the size its last lock handed out (0: never locked) */
};

static struct lock_slot slots[LOCK_SLOTS];
static int slots_used, legacy = -1;
static uint32_t sink;                       /* the refused locks' one row */
static uint32_t lock_buffer;                /* BRO_TEXLOCK_LEGACY's one buffer */
static uint32_t last_buffer, last_pitch;    /* [waw-decomp/bro1] 2026-12-01 the last picture lock's */
static uint32_t last_width, last_height;   /* the size the last lock handed out */
static uint32_t last_texture;              /* and the nglTexture it was for */
static unsigned long lock_total;           /* [rexglue-native] 2026-11-11: locks so far (ngl_texture_lock_count) */
/* [waw-decomp/bro1] 2026-12-01 P9: every texture's lock is the one buffer, and the frame's picture is the last lock's:
 * two textures locked in one frame write over each other (a film's picture, nglUpdateFogTable's table) */
static struct bro_viewstate_slot vs_lock = { .name = "texture lock buffer (ngl_texture.c)" };

static int legacy_lock(void)
{
    if (legacy < 0) {
        const char *v = getenv("BRO_TEXLOCK_LEGACY");

        legacy = v && v[0] == '1';
        fprintf(stderr, "[ngl] texture locks: %s (BRO_TEXLOCK_LEGACY=%d)\n",
                legacy ? "one 8 MB buffer for all, as before" : "a buffer per texture, sized to it", legacy);
    }
    return legacy;
}

/* Save what the lock before this one wrote to buffer, if this is the lock BRO_DUMP_LOCK names. */
static void dump_if_asked(unsigned long lock_number, uint32_t buffer, uint32_t bytes, uint32_t width,
                          uint32_t height)
{
    const char *number = getenv("BRO_DUMP_LOCK");
    const char *path = bro_getenv_utf8("BRO_DUMP_PATH");      /* UTF-8 [waw-decomp/bro1] 2026-12-07 */
    const uint8_t *pixels;
    unsigned long nonblack = 0;
    FILE *out;
    uint32_t x, y;

    if (!number || !path || strtoul(number, NULL, 0) != lock_number || !width || !buffer)
        return;
    if ((uint64_t)width * BYTES_PER_PIXEL * height > bytes)
        return;
    out = bro_fopen_utf8(path, "wb");                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (!out) {
        fprintf(stderr, "[ngl] nglTexture_Lock: can't write %s\n", path);
        return;
    }
    pixels = (const uint8_t *)XBOX_PTR(buffer);
    fprintf(out, "P6\n%u %u\n255\n", width, height);
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            const uint8_t *p = pixels + ((size_t)y * width + x) * BYTES_PER_PIXEL;
            uint8_t rgb[3] = { p[2], p[1], p[0] };

            nonblack += (rgb[0] | rgb[1] | rgb[2]) != 0;
            fwrite(rgb, 1, sizeof rgb, out);
        }
    }
    fclose(out);
    fprintf(stderr, "[ngl] nglTexture_Lock: lock %lu, saved %ux%u to %s (%lu of %u pixels not black), vblank %u\n",
            lock_number, width, height, path, nonblack, width * height, MEM32(NGL_VBLANK_COUNT));
}

/* The texture's slot, made on its first lock; when all are taken the least recently locked other one is taken over
 * (its texture's pixels are lost, which is all a lock's pixels ever were before). */
static struct lock_slot *slot_for(uint32_t texture)
{
    static unsigned long stamp[LOCK_SLOTS], lock_clock;
    static int said_full;
    int i, oldest = 0;

    lock_clock++;
    for (i = 0; i < slots_used; i++)
        if (slots[i].texture == texture) {
            stamp[i] = lock_clock;
            return &slots[i];
        }
    if (slots_used < LOCK_SLOTS) {
        i = slots_used++;
    } else {
        for (i = 1; i < LOCK_SLOTS; i++)
            if (stamp[i] < stamp[oldest])
                oldest = i;
        i = oldest;
        if (!said_full++) {
            int k;

            fprintf(stderr, "[ngl] nglTexture_Lock: all %d lock buffers taken; texture 0x%08X takes over 0x%08X's. "
                    "The table:\n", LOCK_SLOTS, texture, slots[i].texture);
            for (k = 0; k < LOCK_SLOTS; k++)
                fprintf(stderr, "[ngl]   lock buffer %2d: texture 0x%08X, %ux%u, %u bytes at 0x%08X\n", k,
                        slots[k].texture, slots[k].width, slots[k].height, slots[k].bytes, slots[k].buffer);
        }
        if (last_texture == slots[i].texture)
            last_texture = last_buffer = last_width = last_height = last_pitch = 0;
    }
    slots[i].texture = texture;
    slots[i].width = slots[i].height = 0;
    stamp[i] = lock_clock;
    return &slots[i];
}

static void lock_legacy(uint32_t texture, uint32_t width, uint32_t height, unsigned long locks)
{
    static int reported;

    if (!lock_buffer) {
        lock_buffer = xbox_HeapAlloc(LOCK_BYTES, 4096);
        if (!lock_buffer) {
            fprintf(stderr, "[ngl] no guest memory for texture locks\n");
            return;
        }
        memset((void *)XBOX_PTR(lock_buffer), 0, LOCK_BYTES);
    }
    if ((uint64_t)width * BYTES_PER_PIXEL * height > LOCK_BYTES && reported++ < 4)
        fprintf(stderr, "[ngl] nglTexture_Lock: texture 0x%08X is %ux%u, more than the %u MB lock buffer\n",
                texture, width, height, LOCK_BYTES >> 20);
    dump_if_asked(locks, lock_buffer, LOCK_BYTES, last_width, last_height);
    last_width = width;
    last_height = height;
    last_texture = texture;
    last_buffer = lock_buffer;
    last_pitch = width * BYTES_PER_PIXEL;
    lock_total++;
    MEM32(texture + TEXTURE_LOCK_PITCH) = width * BYTES_PER_PIXEL;
    MEM32(texture + TEXTURE_LOCK_BITS) = lock_buffer;
}

/* [waw-decomp/bro1] 2026-12-01 a lock too big to be safe: every row on one row of the sink */
static void refuse(uint32_t texture, uint32_t width, uint32_t height)
{
    static int refused;

    if (!sink && (sink = xbox_HeapAlloc(LOCK_MOST_SIDE * BYTES_PER_PIXEL, 4096)) != 0)
        memset((void *)XBOX_PTR(sink), 0, LOCK_MOST_SIDE * BYTES_PER_PIXEL);
    if (refused++ < 16)
        fprintf(stderr, "[ngl] nglTexture_Lock: REFUSED texture 0x%08X, %ux%u (a side over %u): pitch 0 into a "
                "one-row sink%s\n", texture, width, height, LOCK_MOST_SIDE,
                width > LOCK_MOST_SIDE ? "; ITS WIDTH IS OVER THE SINK, NOT MADE SAFE" : "");
    MEM32(texture + TEXTURE_LOCK_PITCH) = 0;
    MEM32(texture + TEXTURE_LOCK_BITS) = sink;
}

void ngl_texture_lock(uint32_t texture)
{
    static unsigned long locks;
    static int grown_shown;
    struct lock_slot *slot;
    uint32_t width, height, pitch, prev_width, prev_height;
    uint64_t bytes;

    if (!texture)
        return;
    width = MEM32(texture + TEXTURE_WIDTH);
    height = MEM32(texture + TEXTURE_HEIGHT);
    if (!width || !height) {
        width = SCREEN_WIDTH;
        height = SCREEN_HEIGHT;
    }
    if (++locks == 1)
        fprintf(stderr, "[ngl] nglTexture_Lock: first lock, texture 0x%08X, %ux%u\n", texture, width, height);
    if (bro_viewstate_on()) {
        if (bro_viewstate_read(&vs_lock, texture, BRO_PASS_ADD)) {
            char what[160];

            snprintf(what, sizeof what, "texture 0x%08X locked after texture 0x%08X in one frame: one buffer for "
                     "both, the picture is the last's", texture, vs_lock.view);
            bro_viewstate_mismatch(&vs_lock, what);
        }
        bro_viewstate_write(&vs_lock, texture, BRO_PASS_ADD);
    }
    if (legacy_lock()) {
        lock_legacy(texture, width, height, locks);
        return;
    }
    if (width > LOCK_MOST_SIDE || height > LOCK_MOST_SIDE) {
        refuse(texture, width, height);
        return;
    }
    pitch = width * BYTES_PER_PIXEL;
    bytes = (uint64_t)pitch * height;           /* at most 64 MiB here */
    slot = slot_for(texture);
    prev_width = slot->width;
    prev_height = slot->height;
    if (bytes > slot->bytes) {
        uint32_t grown = xbox_HeapAlloc((uint32_t)bytes, 4096);

        if (!grown) {
            fprintf(stderr, "[ngl] nglTexture_Lock: no guest memory for texture 0x%08X's %llu bytes\n", texture,
                    (unsigned long long)bytes);
            refuse(texture, width, height);
            return;
        }
        memset((void *)XBOX_PTR(grown), 0, (size_t)bytes);
        if (slot->buffer)
            xbox_HeapFree(slot->buffer);
        if (grown_shown++ < 16)
            fprintf(stderr, "[ngl] nglTexture_Lock: texture 0x%08X, %ux%u: a lock buffer of %llu bytes at 0x%08X "
                    "(%d texture(s) locked so far)\n", texture, width, height, (unsigned long long)bytes, grown,
                    slots_used);
        slot->buffer = grown;
        slot->bytes = (uint32_t)bytes;
        prev_width = prev_height = 0;
    }
    dump_if_asked(locks, slot->buffer, slot->bytes, prev_width, prev_height);
    slot->width = width;
    slot->height = height;
    if ((uint64_t)width * height >= PICTURE_PIXELS) {   /* a picture: what the present shows */
        last_width = width;
        last_height = height;
        last_texture = texture;
        last_buffer = slot->buffer;
        last_pitch = pitch;
        lock_total++;
    }
    MEM32(texture + TEXTURE_LOCK_PITCH) = pitch;
    MEM32(texture + TEXTURE_LOCK_BITS) = slot->buffer;
}

uint32_t ngl_texture_last_locked(void)
{
    return last_texture;
}

unsigned long ngl_texture_lock_count(void)
{
    return lock_total;
}

int ngl_texture_last_lock(uint32_t *buffer, uint32_t *width, uint32_t *height, uint32_t *pitch)
{
    if (!last_buffer || !last_width)
        return 0;
    if (legacy_lock() && (uint64_t)last_width * BYTES_PER_PIXEL * last_height > LOCK_BYTES)
        return 0;
    *buffer = last_buffer;
    *width = last_width;
    *height = last_height;
    *pitch = last_pitch;
    return 1;
}

uint32_t ngl_back_buffer_texture(void)
{
    uint32_t texture = ngl_stand_in_block(NGL_NGLGETBACKBUFFERTEXTURE);

    if (texture && !MEM32(texture + TEXTURE_WIDTH)) {
        MEM32(texture + TEXTURE_WIDTH) = SCREEN_WIDTH;
        MEM32(texture + TEXTURE_HEIGHT) = SCREEN_HEIGHT;
    }
    return texture;
}

uint32_t ngl_set_render_target(uint32_t texture)
{
    uint32_t scene = MEM32(NGL_CURRENT_SCENE);

    if (scene) {
        MEM32(scene + SCENE_RENDER_TARGET) = texture;
        MEM32(scene + SCENE_STATE) = 6;
    }
    return 0;
}
