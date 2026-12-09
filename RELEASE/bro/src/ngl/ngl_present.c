/* [acct2-bro] Big Red One port: the picture each frame ends with, through ngl_vk (../../../ngl_vk).
 *
 * Until NGL's draws are rewritten on Vulkan, a frame is the last texture the game locked and wrote, then the frame's
 * quads (ngl_quad.c) on top. While a movie plays the locked texture is the back buffer, which the movie player decodes
 * each frame straight into (see ngl_texture.c), so it is the frame's background, as it was on the Xbox.
 *
 * Quads with a texture the game loaded (nglLoadTexture, ngl_texture_load.c) draw it, with its alpha; each texture is
 * handed to ngl_vk the first time a quad uses it. A quad whose texture has no pixels (one this port doesn't make yet)
 * is left out; BRO_VK_PLACEHOLDERS=1 draws those as faint boxes of their color, to see where they go.
 *
 * The frame's 3D meshes (nglListAddMesh, ngl_mesh.c) are drawn first, under the quads: each mesh section is handed to
 * ngl_vk once (its corners, base-texture coordinates and triangles), and drawn with the mesh's world matrix and its
 * scene's view and projection, in its material's base texture (or, without one, a color its material picks) under
 * one fixed light. A skinned section (a character's) gets this frame's corners for each draw, moved by the draw's
 * bones on the CPU (ngl_mesh_skinned_corners). Sections ngl_mesh.c can't read yet are counted at the dump frames.
 *
 * ngl_vk draws into a picture of its own (the target: 640 x 480 offscreen, 1280 x 960 with a window), which can be
 * saved to check it. When SDL3 has a display, the target is also shown in a window of its own, scaled to fit
 * (open_window: an SDL window made for Vulkan, its surface made by SDL_Vulkan_CreateSurface, on Windows from the
 * window's handle; the swapchain by ngl_vk); closing the window ends the game, as SIGINT and SIGTERM do with or without a window (check_quit). Without
 * a display (the test runs' sandbox) frames are drawn offscreen.
 *
 *   BRO_VK=1                    draw each frame through Vulkan (off by default while it is only this)
 *   BRO_WINDOW=0                no window even when there is a display (bro.toml: display.window)
 *   BRO_FULLSCREEN=1            the window fills the screen (display.fullscreen)
 *   BRO_MONITOR=<name or number>  the display the window opens on: its name as SDL gives it, or its number counting
 *                               from 1 (display.monitor; empty or 0: the system's choice) (window_display)
 *   BRO_VSYNC=0                 frames shown as they come (mailbox) instead of in step with the display
 *                               (display.vsync)
 *   BRO_MOUSE_LOOK=0            the mouse isn't captured for looking around (bro_pad.c)
 *   BRO_VK_SIZE=<w>x<h>         the target's size (the window shows it scaled to fit) (display.size)
 *   BRO_SHOW_FPS=1              the frame-rate counter over the picture and in the title (display.show_fps,
 *                               ngl_fps_counter.c)
 *   BRO_VK_PLACEHOLDERS=1       draw quads whose texture has no pixels yet as faint boxes
 *   BRO_VK_DUMP=<frame>[,<frame>...]  save what Vulkan drew at those frames (counting from 1) ...
 *   BRO_VK_DUMP_PATH=<file.ppm>       ... to this file; a %lu in the name becomes the frame's number */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* XBOX_PTR: guest memory */
#include "ngl_texture.h"
#include "ngl_quad.h"
#include "ngl_texture_load.h"
#include "ngl_mesh.h"
#include "ngl_quad_batch.h"
#include "ngl_scene.h"
#include "ngl_fps_counter.h"
#include "ngl_movie.h"              /* [acct2-bro] 2026-11-14: a film's picture held until its time */
#include "bro_screenshot.h"          /* [waw-decomp/bro1] 2026-11-25 screenshots */
#if defined(BRO_HAVE_F2)
#include "bro_f2.h"                  /* [f2-menus] the F2 settings window */
#endif
#include "bro_settings.h"
#include "bro_view.h"                /* [waw-decomp/bro1] bro_view_width_factor */
#include "ngl_present.h"
#include "bro_menu_mouse.h"            /* [waw-decomp/bro1] 2026-11-25 the mouse in the menus */

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

/* [acct2-bro] 2026-11-29 the sub-process host (xplat/subhost; the header ngl_vk/include/subhost_child.h, whose code
 * bro_relaunch.c holds): started by it, the window goes inside the host's window, which is the one that fills the
 * screen, and keeps it through every restart */
#if defined(__has_include)
#if __has_include(<subhost_child.h>)
#include <subhost_child.h>
#define BRO_SUBHOST 1
#endif
#endif

#if defined(BRO_HAVE_SDL3)
static int window_clicked;      /* a mouse button went down since the last pump_window (check_quit notes it) */
#endif

/* SDL catches SIGINT and SIGTERM once any part of it is started (the window, the sound or the controllers) and turns
 * them into SDL_EVENT_QUIT, as it does closing the window. Only pump_window read SDL's queue, and only with a window,
 * so a game without one kept running when asked to quit. Checked every frame, with or without a window or Vulkan:
 * SDL_EVENT_QUIT ends the game. The queue's other events are dropped (a mouse click is noted first, for
 * pump_window), the window's own left for pump_window. */
static void check_quit(void)
{
#if defined(BRO_HAVE_SDL3)
    SDL_Event event;

    if (!SDL_WasInit(SDL_INIT_EVENTS))
        return;
    SDL_PumpEvents();
    if (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_QUIT, SDL_EVENT_QUIT) > 0) {
        fprintf(stderr, "[ngl] asked to quit (the window was closed, or SIGINT or SIGTERM): ending\n");
        fflush(NULL);
        exit(0);
    }
#if defined(BRO_HAVE_F2)
    bro_f2_events();            /* [f2-menus] F2, and the window's keys, text and mouse, before they are dropped */
#endif
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_DOWN) > 0) {
        window_clicked = 1;
        bro_menu_mouse_event(event.button.button, 0.0f);    /* [waw-decomp/bro1] input.menu_mouse */
    }
    /* [waw-decomp/bro1] the wheel, for input.menu_mouse */
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_MOUSE_WHEEL, SDL_EVENT_MOUSE_WHEEL) > 0)
        bro_menu_mouse_event(0, event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_WINDOW_FIRST - 1);
    SDL_FlushEvents(SDL_EVENT_WINDOW_LAST + 1, SDL_EVENT_LAST);
#endif
}

#ifdef BRO_HAVE_VULKAN
#include "ngl_vk.h"
#if defined(BRO_HAVE_SDL3)
#if defined(_WIN32)
#define VK_USE_PLATFORM_WIN32_KHR   /* vkCreateWin32SurfaceKHR, for open_window's surface */
#include <vulkan/vulkan.h>
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#endif

#define SCREEN_WIDTH   640u
#define SCREEN_HEIGHT  480u
#define MAX_VERTICES   ((8192u + 1u) * 6u)     /* the background and every quad ngl_quad.c keeps */
#define PLACEHOLDER_ALPHA_SHIFT 2              /* placeholder boxes at a quarter of their color's alpha */

#define MAX_VK_TEXTURES 2048u
#define QUADS_A_TEXTURE_DESCRIBED 3u           /* at the dump frame, each texture's first quads are written out */
#define TEXTURES_DESCRIBED        64u
#define UNTEXTURED_QUADS_DESCRIBED 12u         /* and the first quads without a texture */

#define SECTION_SLOTS   65536u                 /* sections handed to ngl_vk; a power of two */
#define MAX_MESH_DRAWS  16384u                 /* sections drawn a frame (ngl_vk's limit) */
#define MAX_CASTERS     128u                   /* meshes in R_RenderTestShadow's scene a frame (run 133) */
#define MAX_ORDERED     64u                    /* sections a mesh may have to be drawn in layer order */
#define EFFECT_QUADS    8192u                  /* an effect draw's quads at most (ngl_quad_batch.c's frame) */

static struct ngl_vk_vertex vertices[MAX_VERTICES];
static struct {
    uint32_t section, data, vk, texture;    /* section -> ngl_vk's mesh, and its base texture's ngl_vk number */
    uint32_t shape;                         /* [acct2-bro] 2026-11-28 bro1128 F1: section_shape when it was made */
    uint32_t lightmap;                      /* its lightmap's ngl_vk number, or 0 */
    uint32_t blend_texture, blend_light;    /* cdWorldBlend's second and third textures' ngl_vk numbers, or 0 */
    int shading, wants_lightmap;            /* NGL_SHADE_*; whether its class has a lightmap (or a cdWorldBlend
                                             * texture) not loaded yet */
    int alpha;                              /* NGL_ALPHA_* */
    int result;
    uint32_t material, base;                /* [waw-decomp/bro1] 2026-11-30 identity: its material and base texture
                                             * when its textures were looked up (cache_identity) */
} sections[SECTION_SLOTS];
static unsigned section_count, textured_sections;
static unsigned long skinned_draws, unskinned_draws;    /* draws of skinned sections, with and without their bones */
static float skin_corners[65536 * NGL_CORNER_FLOATS];   /* one skinned draw's corners */
static float foam_corners[65536 * NGL_CORNER_FLOATS];   /* an ocean draw's foam's corners */
static unsigned long section_results[NGL_SECTION_RESULTS];
static struct ngl_vk_mesh_draw mesh_draws[MAX_MESH_DRAWS];
static float effect_corners[EFFECT_QUADS * 4 * NGL_CORNER_FLOATS];   /* one effect draw's corners */
static unsigned long effect_draws, untextured_effect_draws;

/* At a dump frame, the effects' quads by texture and blend: how much of the screen they cover (each quad's projected
 * box as a share of the screen, overlaps counted again), how see-through their corners are, and how many reach
 * behind the eye (those aren't in the cover). */
#define EFFECT_GROUPS 32u
static struct {
    uint32_t texture, blend;
    unsigned long quads, behind_eye;
    double cover, alpha;
} effect_groups[EFFECT_GROUPS];
static unsigned effect_group_count;
static int describing_effects;
static unsigned long described_frame;     /* the frame being described */
/* [acct2-bro] 2026-11-28 bro1128 F1: nglTexture -> ngl_vk's number, an open hash (it was a list searched from the
 * start at every look-up: up to 2048 compares for each section without a texture, each frame) */
#define VK_TEXTURE_SLOTS (2u * MAX_VK_TEXTURES)    /* a power of two, twice the most entries */
static struct { uint32_t texture, vk, ident; } vk_textures[VK_TEXTURE_SLOTS];  /* [waw-decomp/bro1] + ident */
static unsigned vk_texture_count;

/* [acct2-bro] 2026-11-28 bro1128 F1 (the 11-28 audit's F1): native memory was never given back. BRO's textures pass
 * 2048 around Troina (the SP census: 2043 after Troina, 2234 after Omaha, 2866 in all), and the mesh corners (3.67M)
 * are below the campaign's 5.35M; a refusal was silent and kept for good (a section's vk 0, a texture 0 at every
 * look-up). Now, as CoD3's ForgetEverything (ngl_side.cpp side228/side230): everything native is forgotten when a new
 * level is loaded (the map's name at 0x009355D8, which CM_LoadMap 0x002C1AE0 copies in) and when any pool passes 90%
 * or refuses; what the next frame needs is made again from the game's memory (one slow frame, as at a level's start).
 * The first refusal of each kind is logged. pools1128's per-texture free + LRU would go into vk_texture_for, where a
 * refused texture now asks for the forget (pool_refused), freeing the least recently used numbers instead. */
static unsigned long pool_frames, pool_forgets, texture_refusals, mesh_refusals, section_refusals;
static unsigned long sections_made_again;   /* a cached section whose shape changed at the same addresses */
static int pool_refused;                    /* a pool refused this frame: forget before the next one */

static uint32_t vk_texture_slot(uint32_t texture)
{
    uint32_t slot = (texture >> 2) * 2654435761u & (VK_TEXTURE_SLOTS - 1u);

    while (vk_textures[slot].texture && vk_textures[slot].texture != texture)
        slot = (slot + 1u) & (VK_TEXTURE_SLOTS - 1u);
    return slot;
}

/* [waw-decomp/bro1] 2026-11-30 display.cache_identity (BRO_CACHE_IDENTITY, true). The game builds what it draws
 * fresh each frame, but frees textures and meshes and reuses their addresses; the two caches here that outlive a
 * frame are keyed by address (vk_textures by the nglTexture, sections[] by the section and its vertex data). So each
 * entry also keeps who it was made for, and a hit whose owner changed under the same key is made again from the
 * game's memory: a texture by its name hash and size (nglTexture +0x54, +0x10, +0x14), a section's textures, shading
 * and alpha by its material and base texture. Off: only counted. The counts go in the "[cache]" line. */
static unsigned long stale_textures, stale_sections;

static int cache_identity(void)
{
    static int on = -1;

    if (on < 0) {
        on = bro_setting_bool("display.cache_identity", "BRO_CACHE_IDENTITY", 1);
        fprintf(stderr, "[cache] identity checks %s (display.cache_identity)\n", on ? "on: stale entries are made again"
                : "off: stale entries only counted");
    }
    return on;
}

static uint32_t texture_identity(uint32_t texture)
{
    return MEM32(texture + 0x54u) ^ (MEM32(texture + 0x10u) << 16) ^ MEM32(texture + 0x14u);
}

/* ngl_vk's number for a texture the game loaded, made the first time; 0 if it has no pixels. */
static uint32_t vk_texture_for(uint32_t texture)
{
    const struct ngl_loaded_texture *loaded;
    uint32_t slot = vk_texture_slot(texture), vk;

    if (vk_textures[slot].texture == texture) {
        if (vk_textures[slot].ident == texture_identity(texture))
            return vk_textures[slot].vk;
        if (!stale_textures++)
            fprintf(stderr, "[cache] texture 0x%08X is another texture now (same address)\n", texture);
        if (!cache_identity())
            return vk_textures[slot].vk;
        /* made again below in the same slot (the probe chain stays whole); the old one stays in ngl_vk */
    }
    loaded = ngl_texture_loaded(texture);
    if (!loaded)
        return 0;
    vk = vk_texture_count == MAX_VK_TEXTURES ? 0
       : loaded->level_count > 1
           ? ngl_vk_texture_levels((const void *const *)loaded->levels, loaded->level_count, loaded->width,
                                   loaded->height)
           : ngl_vk_texture(loaded->pixels, loaded->width, loaded->height);
    if (!vk) {      /* [acct2-bro] 2026-11-28 bro1128 F1: refused (the LRU's place, see above) */
        uint32_t made = 0, room = 0;
        /* a pool's refusal when the pools hold a quarter or more; else this texture's own (its size, the GPU's
         * memory): kept as refused until the next forget, so it isn't tried again every frame */
        const int pool = vk_texture_count >= MAX_VK_TEXTURES / 4u || (ngl_vk_room(&made, &room, NULL, NULL),
                                                                       room && made >= room / 4u);

        if (!texture_refusals++)
            fprintf(stderr, "[pools] first refusal: texture 0x%08X (%ux%u, %u levels): %u of %u in the table, ngl_vk "
                    "holds %u of %u; %s\n", texture, loaded->width, loaded->height, loaded->level_count,
                    vk_texture_count, MAX_VK_TEXTURES, made, room,
                    pool ? "everything is forgotten before the next frame" : "not the pools': left out");
        pool_refused |= pool;
        vk_textures[slot].texture = texture;
        vk_textures[slot].vk = 0;
        vk_textures[slot].ident = texture_identity(texture);
        return 0;
    }
    vk_textures[slot].texture = texture;
    vk_textures[slot].vk = vk;
    vk_textures[slot].ident = texture_identity(texture);       /* [waw-decomp/bro1] */
    vk_texture_count++;
    return vk;
}

/* A cached section's base texture as ngl_vk's number, looked up again while it has none: a material's texture can
 * load after its mesh is first drawn. */
static void section_texture(uint32_t slot)
{
    uint32_t base = ngl_mesh_section_texture(sections[slot].section), lightmap = 0;

    sections[slot].material = MEM32(sections[slot].section + 0x04u);   /* [waw-decomp/bro1] identity */
    sections[slot].base = base;

    if (!sections[slot].texture) {
        sections[slot].texture = base ? vk_texture_for(base) : 0;
        textured_sections += sections[slot].texture != 0;
    }
    sections[slot].shading = ngl_mesh_section_shading(sections[slot].section, &lightmap);
    sections[slot].alpha = ngl_mesh_section_alpha(sections[slot].section);
    sections[slot].lightmap = lightmap ? vk_texture_for(lightmap) : 0;
    sections[slot].wants_lightmap = lightmap && !sections[slot].lightmap;
    if (sections[slot].shading == NGL_SHADE_LIGHTMAP && !sections[slot].lightmap)
        sections[slot].shading = NGL_SHADE_LIGHT;
    {
        uint32_t second, third;
        static int shown;

        if (ngl_mesh_section_blend(sections[slot].section, &second, &third)) {
            sections[slot].blend_texture = second ? vk_texture_for(second) : 0;
            sections[slot].blend_light = third ? vk_texture_for(third) : 0;
            sections[slot].wants_lightmap |= (second && !sections[slot].blend_texture) ||
                                             (third && !sections[slot].blend_light);
            if (shown < 6) {
                shown++;
                fprintf(stderr, "[present] two-texture section 0x%08X: base %u, second 0x%08X (%u), third 0x%08X "
                        "(%u)\n", sections[slot].section, sections[slot].texture, second, sections[slot].blend_texture,
                        third, sections[slot].blend_light);
            }
        }
    }
}

/* [acct2-bro] 2026-11-28 bro1128 F1: what a section holds, besides its addresses: zones stream out and in within a
 * level (Stream_ReleaseMeshFiles 0x0028CE60), so a new section can sit at a released one's section and data addresses;
 * its material, primitive type, index count, vertex count and stride tell them apart (a match is made again). */
static uint32_t section_shape(uint32_t section)
{
    uint32_t h = 2166136261u;
    static const uint32_t at[] = { 0x04u, 0x28u, 0x2Cu, 0x40u, 0x50u };

    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++)
        h = (h ^ MEM32(section + at[i])) * 16777619u;
    return h | 1u;
}

/* The cache slot of a section's ngl_vk mesh, made the first time it is drawn (with the same vertex data); -1 if it
 * can't be drawn. */
static int vk_mesh_for(uint32_t section)
{
    uint32_t data = ngl_mesh_section_data(section), slot = (section >> 4) * 2654435761u & (SECTION_SLOTS - 1);
    uint32_t shape = section_shape(section);
    struct ngl_section_triangles t;
    int older = 0;                  /* [acct2-bro] 2026-11-28 bro1128 F1: an entry at these addresses, another shape */

    while (sections[slot].section && (sections[slot].section != section || sections[slot].data != data ||
                                      sections[slot].shape != shape)) {
        older |= sections[slot].section == section && sections[slot].data == data;
        slot = (slot + 1) & (SECTION_SLOTS - 1);
    }
    if (sections[slot].section) {
        if (sections[slot].vk && (sections[slot].material != MEM32(section + 0x04u) ||
                                  sections[slot].base != ngl_mesh_section_texture(section))) {
            if (!stale_sections++)  /* [waw-decomp/bro1] 2026-11-30 another material under the same addresses */
                fprintf(stderr, "[cache] section 0x%08X has another material now (same addresses)\n", section);
            if (cache_identity()) {
                sections[slot].texture = 0;
                section_texture(slot);
            }
        }
        if (sections[slot].vk && (!sections[slot].texture || sections[slot].wants_lightmap))
            section_texture(slot);  /* its textures may have loaded since */
        return sections[slot].vk ? (int)slot : -1;
    }
    if (section_count >= SECTION_SLOTS * 3 / 4) {
        if (!section_refusals++)    /* [acct2-bro] 2026-11-28 bro1128 F1 */
            fprintf(stderr, "[pools] first refusal: section 0x%08X: the section table holds %u (its most); everything "
                    "is forgotten before the next frame\n", section, section_count);
        pool_refused = 1;
        return -1;                  /* full: draw no new sections */
    }
    section_count++;
    sections_made_again += older;   /* the older one stays in ngl_vk until the next forget */
    sections[slot].section = section;
    sections[slot].data = data;
    sections[slot].shape = shape;
    sections[slot].result = ngl_mesh_section_triangles(section, &t);
    section_results[sections[slot].result]++;
    if (sections[slot].result == NGL_SECTION_OK) {
        sections[slot].vk = ngl_vk_mesh(t.corners, t.corner_count, t.indices, t.index_count);
        if (!sections[slot].vk) {   /* [acct2-bro] 2026-11-28 bro1128 F1: refused; made again after the forget */
            uint32_t corners = 0, room = 0;

            ngl_vk_room(NULL, NULL, &corners, &room);
            if (!mesh_refusals++)
                fprintf(stderr, "[pools] first refusal: section 0x%08X (%u corners, %u indices): ngl_vk holds %u of %u "
                        "corners; %s\n", section, t.corner_count, t.index_count, corners, room,
                        corners >= room / 4u ? "everything is forgotten before the next frame" : "not the pools'");
            pool_refused |= corners >= room / 4u;   /* (the indices' pool is ngl_vk's; a quarter of the corners) */
        }
        section_texture(slot);
        if (!sections[slot].texture)
            ngl_mesh_report_untextured(section);
        ngl_mesh_free_triangles(&t);
    }
    return sections[slot].vk ? (int)slot : -1;
}

/* The frame's effect quads (ngl_quad_batch.c) after its meshes, from draw n: each draw's quads as this frame's
 * corners, drawn with one mesh's triangles (made the first time: 0 1 2 and 2 1 3 a quad) as far as it has quads;
 * unlit (the texture times the corners' colors, as the effects' quads are), blended as its material says, in the
 * order they came, in its scene's view. A draw whose texture has no pixels (yet) is left out. Returns the draws' count
 * after them. */
static void note_effect_quads(const struct ngl_quad_batch *b, const float *corners, unsigned corner_count)
{
    const float *m = b->view_projection;    /* Direct3D's row vectors: clip = (x, y, z, 1) x m */
    unsigned g = 0;

    while (g < effect_group_count && (effect_groups[g].texture != b->texture || effect_groups[g].blend != b->blend))
        g++;
    if (g == effect_group_count) {
        if (g == EFFECT_GROUPS)
            return;
        memset(&effect_groups[g], 0, sizeof effect_groups[g]);
        effect_groups[g].texture = b->texture;
        effect_groups[g].blend = b->blend;
        effect_group_count++;
    }
    for (unsigned q = 0; q + 4u <= corner_count; q += 4u) {
        float left = 1.0f, right = -1.0f, bottom = 1.0f, top = -1.0f;
        int behind = 0;

        for (unsigned c = q; c < q + 4u; c++) {
            const float *p = corners + (size_t)c * NGL_CORNER_FLOATS;
            float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
            float y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
            float w = p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15];
            uint8_t bytes[4];

            memcpy(bytes, p + 7, sizeof bytes);     /* the D3DCOLOR's bytes: blue, green, red, alpha */
            effect_groups[g].alpha += bytes[3] / 255.0;
            if (w <= 0.01f) {
                behind = 1;
                continue;
            }
            x /= w;
            y /= w;
            left = x < left ? x : left;
            right = x > right ? x : right;
            bottom = y < bottom ? y : bottom;
            top = y > top ? y : top;
        }
        effect_groups[g].quads++;
        if (behind) {
            effect_groups[g].behind_eye++;
            continue;
        }
        left = left < -1.0f ? -1.0f : left;
        right = right > 1.0f ? 1.0f : right;
        bottom = bottom < -1.0f ? -1.0f : bottom;
        top = top > 1.0f ? 1.0f : top;
        if (right > left && top > bottom)
            effect_groups[g].cover += (double)(right - left) * (top - bottom) / 4.0;
    }
}

static void report_effect_groups(unsigned long frame)
{
    for (unsigned g = 0; g < effect_group_count; g++)
        fprintf(stderr, "[fx] frame %lu: texture 0x%08X blend %u: %lu quads covering %.2f screens, mean corner "
                "alpha %.2f, %lu reaching behind the eye\n", frame, effect_groups[g].texture,
                effect_groups[g].blend, effect_groups[g].quads, effect_groups[g].cover,
                effect_groups[g].quads ? effect_groups[g].alpha / (4.0 * effect_groups[g].quads) : 0.0,
                effect_groups[g].behind_eye);
    effect_group_count = 0;
}

/* [waw-decomp/bro1] 2026-11-25 The depth range the scenes in front of the world (the arms and gun) keep to themselves:
 * their z is squeezed into [0, FRONT_DEPTH] (below), and the world's (with its effects and the sun shadow's camera)
 * is moved into [FRONT_DEPTH, 1], z' = k w + (1 - k) z, so after the divide z'/w = k + (1 - k) z/w: the same order
 * and depth 1 (the sky, z = w) stays 1, but a wall just past the near plane no longer draws over the gun (its z/w
 * under 0.02 shared the gun's range). Decal pulls are applied first, so their offsets scale with everything else. */
#define FRONT_DEPTH 0.02f

/* [waw-decomp/bro1] 2026-11-25 The first-person arms and gun drawn at the game's own field of view: with display.fov
 * wider the picture widens by bro_view_width_factor (tangents), so their projection's x and y are multiplied back by
 * it. display.gun_fov_kept = false (BRO_GUN_FOV_KEPT=0): drawn at the player's angle, as before. */
static float gun_width_factor(void)
{
    static int kept = -1;

    if (kept < 0)
        kept = bro_setting_bool("display.gun_fov_kept", "BRO_GUN_FOV_KEPT", 1);
    return kept ? (float)bro_view_width_factor() : 1.0f;
}

static void world_behind_front(float view_projection[16])
{
    for (int r = 0; r < 4; r++)
        view_projection[4 * r + 2] = FRONT_DEPTH * view_projection[4 * r + 3] +
                                     (1.0f - FRONT_DEPTH) * view_projection[4 * r + 2];
}

/* [acct2-bro] 2026-11-28 bro1128 F2, F7: the scenes as NGL renders them. nglRenderSceneTree (0x00074330) renders a
 * scene's children first (+0x2D8 the first, +0x2D4 the next), then the scene: its opaque list (+0x304), then its
 * translucent list (+0x308) sorted largest key first (nglRenderTranslucentList 0x000754F0, nglSortTranslucentNodes_r
 * 0x00075370, equal keys by node address). Each frame the tree is walked the same way from the root and each scene
 * gets its place in that order (its rank). The scenes' classes (the world, in front of it, behind it) were by call
 * order and "most meshes", for 8 scenes, and every effect batch was put in the world's depth range: now the world is
 * the scene its cdWorld meshes are in (most meshes when none), a scene is in front when NGL renders it after the world
 * (behind when before; by call order where the tree doesn't hold both), 16 scenes are kept and a scene not among them
 * is classed by its rank too, and an effect batch takes its own scene's depth range (the shadow projector's scene,
 * never shown, draws none). */
#define SCENE_NEXT_SIBLING  0x2D4u
#define SCENE_FIRST_CHILD   0x2D8u
#define MAX_RANKED_SCENES   64u
#define MAX_SCENES          16u     /* scenes a frame classed by their meshes (was 8) */
enum { SCENE_WORLD, SCENE_FRONT, SCENE_FAR };
static uint32_t ranked_scenes[MAX_RANKED_SCENES];
static unsigned ranked_count;
static uint32_t classed_scene[MAX_SCENES], world_scene_now, shadow_scene_now;
static int classed_as[MAX_SCENES];
static unsigned classed_count;

static int scene_readable(uint32_t address)    /* the guest memory this port maps (as ngl_quad_batch.c's) */
{
    return !(address & 3u) &&
           ((address >= 0x10000u && address < 0x04000000u) || (address >= 0x80000000u && address < 0x84000000u));
}

static void rank_scene_tree(uint32_t scene, int depth)
{
    unsigned n = 0;

    if (depth > 16 && scene_readable(scene))    /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("the scene tree's ranking depth (16) reached: a scene at depth %d and the scenes under it "
                        "have no rank", depth);
    if (!scene_readable(scene) || depth > 16)
        return;
    for (uint32_t child = MEM32(scene + SCENE_FIRST_CHILD); scene_readable(child) && n < MAX_RANKED_SCENES;
         child = MEM32(child + SCENE_NEXT_SIBLING), n++)
        rank_scene_tree(child, depth + 1);
    if (ranked_count < MAX_RANKED_SCENES)
        ranked_scenes[ranked_count++] = scene;
    else    /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("MAX_RANKED_SCENES (%u) reached: scene %u or more of the tree has no rank",
                        MAX_RANKED_SCENES, MAX_RANKED_SCENES + 1u);
}

static int scene_rank(uint32_t scene)
{
    for (unsigned i = 0; i < ranked_count; i++)
        if (ranked_scenes[i] == scene)
            return (int)i;
    return -1;
}

/* A scene's class this frame (frame_meshes sets the table first); a scene with no meshes by its rank, else the world's
 * range (the one that never shares the gun's depths). */
static int scene_class(uint32_t scene)
{
    int rank, world_rank;

    for (unsigned j = 0; j < classed_count; j++)
        if (classed_scene[j] == scene)
            return classed_as[j];
    if (scene == world_scene_now)
        return SCENE_WORLD;
    rank = scene_rank(scene);
    world_rank = scene_rank(world_scene_now);
    return rank >= 0 && world_rank >= 0 ? (rank > world_rank ? SCENE_FRONT : SCENE_FAR) : SCENE_WORLD;
}

/* A draw's depth as its scene's class takes it (see FRONT_DEPTH and frame_meshes). */
static void scene_depth(float view_projection[16], int scene_class_of)
{
    if (scene_class_of == SCENE_FRONT) {
        /* [waw-decomp/bro1] 2026-11-25 the arms and gun at the game's own angle whatever display.fov is (wider,
         * they'd shrink and show the arms' ends): their x and y by the picture's widening */
        const float gun = gun_width_factor();

        for (int r = 0; r < 4; r++) {
            view_projection[4 * r + 2] *= FRONT_DEPTH;
            view_projection[4 * r + 0] *= gun;
            view_projection[4 * r + 1] *= gun;
        }
    } else if (scene_class_of == SCENE_FAR) {
        for (int r = 0; r < 4; r++)     /* z = w */
            view_projection[4 * r + 2] = view_projection[4 * r + 3];
    } else {
        world_behind_front(view_projection);     /* [waw-decomp/bro1] behind the gun */
    }
}

/* [acct2-bro] 2026-11-28 bro1128 F2: each draw's place in NGL's order (sort_blended) */
struct draw_order {
    uint32_t rank;          /* its scene's rank (unranked scenes after the ranked ones) */
    uint32_t translucent;   /* 0: its scene's opaque list, 1: the translucent list */
    uint32_t seq;           /* the order it came in (equal keys: the game's order, as the node addresses) */
    float key;              /* the translucent list's key, largest first */
};
static struct draw_order orders[MAX_MESH_DRAWS];

static uint32_t order_rank(uint32_t scene)
{
    int rank = scene_rank(scene);

    if (rank >= 0)
        return (uint32_t)rank;
    for (unsigned j = 0; j < classed_count; j++)
        if (classed_scene[j] == scene)
            return MAX_RANKED_SCENES + j;
    return MAX_RANKED_SCENES + MAX_SCENES;
}

static void note_order(unsigned n, uint32_t scene, int translucent, float key)
{
    orders[n].rank = order_rank(scene);
    orders[n].translucent = translucent != 0;
    orders[n].seq = n;
    orders[n].key = isfinite(key) ? key : 0.0f;
}

/* [acct2-bro] 2026-11-28 bro1128 F5: every mesh class's draw and nglQuadBatch_SetMaterial ask nglSetTexture for flag 2
 * (nglSetTextureAddressMode 0x0006AD00: MAGFILTER and MINFILTER linear, MIPFILTER point: the nearest level); flag 4
 * is trilinear (as ngl_vk's own sampler), 8 anisotropic (taken as trilinear), none of them point. The draws took
 * trilinear always. display.game_filters = false (BRO_GAME_FILTERS=0): as before. */
static uint32_t game_filter(uint32_t flags)
{
    static int on = -1;

    if (on < 0) {
        on = bro_setting_bool("display.game_filters", "BRO_GAME_FILTERS", 1);
        fprintf(stderr, "[present] the textures' filters: %s\n",
                on ? "the game's own (display.game_filters)" : "linear between levels (display.game_filters off)");
    }
#if defined(NGL_VK_DRAW_FILTER)
    if (on)
        return flags & 2u ? NGL_VK_FILTER_BILINEAR : flags & (4u | 8u) ? 0u : NGL_VK_FILTER_POINT;
#endif
    (void)flags;
    return 0;
}

/* [acct2-bro] 2026-11-28 bro1128 caps: ngl_vk_frame_corners, and once a session a line when it gives a draw with
 * corners none: ngl_vk's frame corners (its FRAME_CORNERS, 512 << 10 a frame) have no room left for them, or their
 * copy failed (or ngl_vk has no corner buffer at all). The draw then goes as before. */
static uint32_t frame_corners(const float *corners, uint32_t count)
{
    uint32_t first = ngl_vk_frame_corners(corners, count);

    if (!first && corners && count)
        NGL_CAP_REACHED("ngl_vk's FRAME_CORNERS (%u a frame) reached: no room for a draw's %u corners (drawn "
                        "without them, or not at all)", 512u << 10, count);
    return first;
}

/* [acct2-bro] 2026-11-28 bro1128 caps: the counts the two lines below give, worked out only when they are written:
 * the frame's meshes in the shadow scene, and the draws it asked for (at most: its meshes' sections, its effect
 * batches) */
static unsigned shadow_meshes(const struct ngl_mesh_draw *list, unsigned count)
{
    unsigned n = 0;

    for (unsigned i = 0; i < count; i++)
        n += list[i].shadow_scene != 0;
    return n;
}

static unsigned draws_asked(const struct ngl_mesh_draw *list, unsigned count)
{
    const struct ngl_quad_batch *batches;
    unsigned n = ngl_quad_batch_frame(&batches);

    for (unsigned i = 0; i < count; i++)
        n += list[i].shadow_scene ? 0 : ngl_mesh_section_count(list[i].mesh);
    return n;
}

static uint32_t quad_mesh;      /* [acct2-bro] 2026-11-28 bro1128 F1: the effects' quads' mesh (forget_everything) */
static int no_mesh;
static unsigned long effects_unfogged, effects_cut, effects_in_shadow_scene;

static unsigned frame_effects(unsigned n)
{
    const struct ngl_quad_batch *list;
    unsigned count = ngl_quad_batch_frame(&list);

    if (!count || no_mesh)
        return n;
    if (!quad_mesh) {
        static uint16_t indices[EFFECT_QUADS * 6];
        static const float four[4 * NGL_CORNER_FLOATS];    /* never drawn: the draws bring their own corners */

        for (uint32_t q = 0; q < EFFECT_QUADS; q++) {
            uint16_t *i = indices + q * 6, c = (uint16_t)(q * 4);

            i[0] = c;
            i[1] = (uint16_t)(c + 1);
            i[2] = (uint16_t)(c + 2);
            i[3] = (uint16_t)(c + 2);
            i[4] = (uint16_t)(c + 1);
            i[5] = (uint16_t)(c + 3);
        }
        quad_mesh = ngl_vk_mesh(four, 4, indices, EFFECT_QUADS * 6);
        no_mesh = !quad_mesh;
        if (no_mesh) {
            fprintf(stderr, "[present] no room in ngl_vk for the effects' quads: no particles\n");
            pool_refused = 1;       /* [acct2-bro] 2026-11-28 bro1128 F1: made again after the forget */
            return n;
        }
    }
    for (unsigned i = 0; i < count && n < MAX_MESH_DRAWS; i++) {
        const struct ngl_quad_batch *b = &list[i];
        uint32_t texture = b->texture ? vk_texture_for(b->texture) : 0, corners = 0;
        unsigned corner_count;

        if (!texture) {
            untextured_effect_draws++;
            continue;
        }
        if (b->scene && b->scene == shadow_scene_now) {     /* [acct2-bro] 2026-11-28 bro1128 F7: never on screen */
            effects_in_shadow_scene++;
            continue;
        }
        corner_count = ngl_quad_batch_corners(b, effect_corners, EFFECT_QUADS * 4);
        if (describing_effects)
            note_effect_quads(b, effect_corners, corner_count);
        if (corner_count)
            corners = frame_corners(effect_corners, corner_count);
        if (!corners)
            continue;       /* never with the mesh's own corners: it has four */
        memset(&mesh_draws[n], 0, sizeof mesh_draws[n]);
        mesh_draws[n].mesh = quad_mesh;
        mesh_draws[n].texture = texture;
        /* The corners' colors as they are, and fogged: the effects' pixel shaders (FxOp1d5 to FxOp53, all but
         * FxOp31) end in a final combiner that mixes toward the fog color by the vertex program's fog
         * (0x008BD1C0: oFog from the depth by FxShader_SetFadeConstant's slope and offset, made from the scene's
         * nglSetFog start, end and amounts). The unlit shading isn't fogged (it's the sky's), so these are the
         * corners' colors multiplied once, which is the same color. */
        mesh_draws[n].shading = NGL_VK_SHADE_VERTEX_COLOR;
        mesh_draws[n].light_once = 1;
        mesh_draws[n].alpha = NGL_VK_ALPHA_BLEND;
        mesh_draws[n].corners = corners;
        mesh_draws[n].index_count = corner_count / 4 * 6;
        mesh_draws[n].blend = b->blend;    /* NGL_QUAD_BLEND_* is NGL_VK_BLEND_* */
        for (int k = 0; k < 16; k += 5)
            mesh_draws[n].world[k] = 1.0f;
        memcpy(mesh_draws[n].view_projection, b->view_projection, sizeof mesh_draws[n].view_projection);
        scene_depth(mesh_draws[n].view_projection, scene_class(b->scene));     /* [acct2-bro] bro1128 F7: its own */
        /* [acct2-bro] 2026-11-28 bro1128 F3: fogged only when its material turned D3DRS_FOGENABLE on (fog 0, 0, 0:
         * none); kept only above its alpha reference, on the final alpha (ALPHAFUNC GREATER) */
        if (b->fog_enable)
            memcpy(mesh_draws[n].fog, b->fog, sizeof mesh_draws[n].fog);
        else
            effects_unfogged++;
        mesh_draws[n].fog_color = b->fog_color;
#if defined(NGL_VK_FINAL_ALPHA_CUT)
        if (b->alpha_reference) {
            mesh_draws[n].final_cut = NGL_VK_FINAL_CUT | (b->alpha_reference < 255u ? b->alpha_reference + 1u : 255u);
            effects_cut++;
        }
#endif
#if defined(NGL_VK_DRAW_FILTER)
        mesh_draws[n].filter = game_filter(2u);     /* nglQuadBatch_SetMaterial: nglSetTexture(0, texture, 2, 3) */
#endif
        note_order(n, b->scene, (int)b->translucent, b->key);      /* [acct2-bro] bro1128 F2 */
        effect_draws++;
        n++;
    }
    return n;
}

/* At a dumped frame: one draw as ngl_vk gets it, with where its mesh's origin lands on the screen (x and y from -1 to
 * 1, z from 0 to 1 is in view) and the light it gets. For a level whose 3D comes out black. */
static void describe_draw(unsigned long frame, const struct ngl_mesh_draw *from, const struct ngl_vk_mesh_draw *d,
                          uint32_t section)
{
    static const char *shades[] = { "light", "lightmap", "vertex color", "unlit" };
    const float *w = from->world, *m = d->view_projection;
    float clip[4];

    for (int c = 0; c < 4; c++)
        clip[c] = w[12] * m[c] + w[13] * m[4 + c] + w[14] * m[8 + c] + m[12 + c];
    fprintf(stderr, "[present] frame %lu scene 0x%08X mesh 0x%08X section 0x%08X: %s, alpha %u, texture %u, lightmap "
            "%u, tint 0x%X; origin %.1f %.1f %.1f at %.2f %.2f depth %.3f (w %.1f); lit %u ambient %.2f %.2f %.2f "
            "light %.2f %.2f %.2f; fog %.0f to %.0f\n", frame, from->scene, from->mesh, section,
            d->shading < 4 ? shades[d->shading] : "?", d->alpha, d->texture, d->lightmap, d->tint, w[12], w[13], w[14],
            clip[3] ? clip[0] / clip[3] : 0.0f, clip[3] ? clip[1] / clip[3] : 0.0f, clip[3] ? clip[2] / clip[3] : 0.0f,
            clip[3], d->lit, d->ambient[0], d->ambient[1], d->ambient[2], d->light_color[0], d->light_color[1],
            d->light_color[2], d->fog[0], d->fog[1]);
}

/* A mesh's sections in the order they are drawn, into order[]: a sky's by layer (ngl_mesh_section_layer; Gela's city
 * silhouettes go over its fires and clouds), in the order they came where layers are equal. Returns 0 (take them as
 * they come) for a mesh of more than MAX_ORDERED sections. */
static int section_order(uint32_t mesh, unsigned count, unsigned *order)
{
    unsigned layer[MAX_ORDERED];

    if (count > MAX_ORDERED) {
        NGL_CAP_REACHED("MAX_ORDERED (%u) reached: a mesh of %u sections is drawn in the order they came, not by "
                        "layer", MAX_ORDERED, count);     /* [acct2-bro] 2026-11-28 bro1128 caps */
        return 0;
    }
    for (unsigned s = 0; s < count; s++) {
        uint32_t section = ngl_mesh_section(mesh, s);
        unsigned key = section ? ngl_mesh_section_layer(section) : 0, at = s;

        while (at > 0 && layer[at - 1] > key) {
            layer[at] = layer[at - 1];
            order[at] = order[at - 1];
            at--;
        }
        layer[at] = key;
        order[at] = s;
    }
    return 1;
}

/* [waw-decomp/bro1] 2026-11-23 The decals' pull toward the eye (ngl_mesh_section_decal says how far, as the game's
 * class draws set it on the Xbox): on unless BRO_DECAL_BIAS=0. */
static int decal_depth_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *setting = getenv("BRO_DECAL_BIAS");

        on = !(setting && setting[0] == '0');
        fprintf(stderr, "[present] decals pulled toward the eye as the game's draws pull them: %s\n",
                on ? "on (BRO_DECAL_BIAS=0 turns it off)" : "off (BRO_DECAL_BIAS=0)");
    }
    return on;
}

/* The slope part of cdDecal_Draw's polygon offset (nglSetDecalZBias(10): -10 / 4), for ngl_vk's decal pipelines;
 * Vulkan's slope factor means what the NV2A's scale factor means. */
#define DECAL_SLOPE (-10.0f / 4.0f)
#define DEPTH_STEPS 16777215.0f       /* the Xbox's 24-bit depth buffer: depth 0..1 in this many steps */

/* A draw's depth moved toward the eye by the game's two parts (ngl_mesh_section_decal): steps of the 24-bit depth
 * buffer at every pixel (z/w - steps / 2^24, as the NV2A's polygon offset bias), and pull off its screen depth
 * before the divide (z/w - pull / 2^24 / w), both through its view-projection (Direct3D row vectors; z is column 2,
 * w column 3; the mesh's corners come with w 1). ngl_vk's depth is the Xbox's (z/w over 0..1, screen_to_clip). */
static void pull_toward_eye(float view_projection[16], float steps, float pull)
{
    for (int r = 0; r < 4; r++)
        view_projection[4 * r + 2] -= steps / DEPTH_STEPS * view_projection[4 * r + 3];
    view_projection[14] -= pull / DEPTH_STEPS;
}

/* [acct2-bro] 2026-11-28 bro1128 F4: the NV2A takes a polygon offset's slope per pixel of the game's 640 x 480 screen;
 * Vulkan's slope factor is per framebuffer pixel. The meshes are drawn through the game's screen (640 x 480, or 853 x
 * 480 for a world frame with display.widescreen) scaled to fit the target, so one game pixel down spans
 * s = min(W / screen width, H / 480) framebuffer pixels and |dz/dy| per framebuffer pixel is 1/s of the game's: the
 * slope factor times s gives the game's offset (exactly where a game pixel is square on the target; anamorphic 16:9
 * pixels are 4/3 as wide, so a slope taken across the screen keeps between 3/4 and 1 of the game's). It was -2.5
 * whatever the size: 0.50 of the game's at 960 lines, 0.44 at 1080, 0.22 at 2160. display.decal_slope_scaled = false
 * (BRO_DECAL_SLOPE_SCALED=0): as before. */
static uint32_t target_w = SCREEN_WIDTH, target_h = SCREEN_HEIGHT;    /* the target's size (ngl_present_frame) */
static unsigned long pcuv_slopes;   /* ShaderPCUV draws given their slope (frame_meshes) */
static int widescreen(void);

static int decal_slope_scaled(void)
{
    static int on = -1;

    if (on < 0)
        on = bro_setting_bool("display.decal_slope_scaled", "BRO_DECAL_SLOPE_SCALED", 1);
    return on;
}

static float decal_pixel_scale(void)
{
    const float screen_w = widescreen() ? SCREEN_WIDTH * (4.0f / 3.0f) : (float)SCREEN_WIDTH;
    const float across = (float)target_w / screen_w, down = (float)target_h / (float)SCREEN_HEIGHT;
    const float s = across < down ? across : down;

    return decal_slope_scaled() && isfinite(s) && s > 0.0f ? s : 1.0f;
}

/* [acct2-bro] 2026-11-28 bro1128 F2 (the 11-28 audit's F2): the blended draws went to ngl_vk in nglListAddMesh's call
 * order, every effect after every mesh, all scenes merged. NGL draws scene by scene in the tree's order (children
 * first), each scene's opaque list (cdDecal, cdWater, cdOcean, ... and the effects so marked) before its translucent
 * list, and that list largest key first (cdGlass, cdSimpleAlpha, cdPropeller and translucent ShaderPCUV by
 * nglNode_ViewDepth, cdSky by 1000 - layer, the effects by their node's view depth), equal keys in the game's order.
 * ngl_vk draws every opaque draw first and then the blended ones in the order given, so the blended ones are put in
 * that order here (sorted by scene rank, list, key, arrival) in the blended draws' own slots; the opaque draws keep
 * their order (and so their equal-depth outcomes). display.sort_blended = false (BRO_SORT_BLENDED=0): as before. */
static struct draw_order blended_orders[MAX_MESH_DRAWS];
static uint32_t blended_at[MAX_MESH_DRAWS];
static struct ngl_vk_mesh_draw blended_draws[MAX_MESH_DRAWS];
static unsigned long sorted_frames, sorted_draws, sorted_moved;

static int ngl_order(const void *a, const void *b)
{
    const struct draw_order *x = a, *y = b;

    if (x->rank != y->rank)
        return x->rank < y->rank ? -1 : 1;
    if (x->translucent != y->translucent)
        return x->translucent < y->translucent ? -1 : 1;
    if (x->translucent && x->key != y->key)
        return x->key > y->key ? -1 : 1;
    return x->seq < y->seq ? -1 : x->seq > y->seq ? 1 : 0;
}

static void sort_blended(unsigned n)
{
    static int on = -1;
    unsigned count = 0, moved = 0, shown = 0;

    if (on < 0) {
        on = bro_setting_bool("display.sort_blended", "BRO_SORT_BLENDED", 1);
        fprintf(stderr, "[present] blended draws: %s\n", on ? "in NGL's order (scene, list, key; display.sort_blended)"
                                                             : "in the order they came (display.sort_blended off)");
    }
    for (unsigned i = 0; i < n; i++)
        if (mesh_draws[i].alpha == NGL_VK_ALPHA_BLEND) {
            blended_at[count] = i;
            blended_orders[count] = orders[i];
            blended_orders[count++].seq = i;
        }
    if (!on || count < 2)
        return;
    qsort(blended_orders, count, sizeof blended_orders[0], ngl_order);
    for (unsigned k = 0; k < count; k++) {
        blended_draws[k] = mesh_draws[blended_orders[k].seq];
        moved += blended_orders[k].seq != blended_at[k];
    }
    for (unsigned k = 0; k < count; k++)
        mesh_draws[blended_at[k]] = blended_draws[k];
    sorted_frames++;
    sorted_draws += count;
    sorted_moved += moved;
    if (describing_effects)     /* the order as drawn, against NGL's key (checked: non-increasing in each list) */
        for (unsigned k = 0; k < count && shown < 48; k++, shown++)
            fprintf(stderr, "[sort] frame %lu: blended #%u (was #%u): scene rank %u, %s list, key %.2f, blend %u\n",
                    described_frame, k, blended_orders[k].seq, blended_orders[k].rank,
                    blended_orders[k].translucent ? "translucent" : "opaque", blended_orders[k].key,
                    blended_draws[k].blend);
    if (sorted_frames % 1800u == 0)
        fprintf(stderr, "[sort] last 1800 sorted frames: %lu blended draws, %lu of them moved\n", sorted_draws,
                sorted_moved), sorted_draws = sorted_moved = 0;
}

/* This frame's meshes for ngl_vk, a draw for each section it can draw, then the effects'. Returns how many. */
static unsigned frame_meshes(void)
{
    const struct ngl_mesh_draw *list;
    unsigned count = ngl_mesh_frame(&list), n = 0;
    /* The scene with the most meshes is the world. A scene whose meshes come after the world's (the first-person
     * arms and gun: the game clears depth before drawing it) goes in front of the world: ngl_vk has one depth buffer
     * for everything, so its depth is squeezed into the nearest 2% instead. A scene before the world (the sky) goes
     * at the far plane, every pixel at depth 1: the world covers it, the sky's layers cover each other in the order
     * they came (depth test less or equal), and its blended layers, which ngl_vk draws after the world, stay behind
     * the world (run 110 drew Gela's glow layer over the soldiers). */
    uint32_t scenes[MAX_SCENES], world_scene = 0;     /* [acct2-bro] 2026-11-28 bro1128 F7: 16, was 8 */
    unsigned counts[MAX_SCENES], first[MAX_SCENES], worlds[MAX_SCENES], kinds = 0, best = 0, world_first = 0;
    unsigned described[MAX_SCENES] = { 0 }, shaded[5] = { 0 }, untextured = 0, unlit_light = 0;
    unsigned filtered[3] = { 0 };   /* [acct2-bro] 2026-11-28 bro1128 F5: draws by filter, at a dump frame */
    static int scenes_shown;
    /* Run 133: the world's shadow projector. R_RenderTestShadow (0x00241290, every frame: r_testshadow defaults to 1)
     * draws the soldiers again, from above, into a 512 x 512 texture, and cdWorld_Draw / cdWorldBlend_Draw darken the
     * world where it falls (the projector's matrix from the light set). Its scene is never drawn on screen (until run
     * 132 it was taken for the first-person one). Its meshes mark the same meshes in the world (the same mesh at the
     * same place) as casters of ngl_vk's sun shadow, cast with the projector's matrix; the world's lightmapped and
     * mixed draws take it. */
    uint32_t caster_mesh[MAX_CASTERS];
    float caster_at[MAX_CASTERS][3], light_view_projection[16];
    unsigned casters = 0, cast = 0, shadowed = 0;
    const float *camera = NULL;
    static int shadow_shown;

    ranked_count = 0;               /* [acct2-bro] 2026-11-28 bro1128 F2, F7: the scenes' render order this frame */
    rank_scene_tree(ngl_scene_root(), 0);
    shadow_scene_now = 0;
    for (unsigned i = 0; i < count; i++) {
        unsigned j = 0;

        if (list[i].shadow_scene) {
            shadow_scene_now = list[i].scene;
            if (casters < MAX_CASTERS) {
                caster_mesh[casters] = list[i].mesh;
                memcpy(caster_at[casters++], list[i].world + 12, sizeof caster_at[0]);
            } else {    /* [acct2-bro] 2026-11-28 bro1128 caps */
                NGL_CAP_REACHED("MAX_CASTERS (%u) reached: the shadow scene has %u meshes; the rest cast no sun "
                                "shadow", MAX_CASTERS, shadow_meshes(list, count));
            }
            continue;
        }
        while (j < kinds && scenes[j] != list[i].scene)
            j++;
        if (j == kinds) {
            if (kinds == MAX_SCENES) {  /* [acct2-bro] 2026-11-28 bro1128 caps */
                NGL_CAP_REACHED("MAX_SCENES (%u) reached: scene %u or more of a frame is classed by its rank alone",
                                MAX_SCENES, MAX_SCENES + 1u);
                continue;
            }
            scenes[kinds] = list[i].scene;
            counts[kinds] = worlds[kinds] = 0;
            first[kinds++] = i;
        }
        counts[j]++;
        worlds[j] += list[i].is_world != 0;
    }
    {   /* [acct2-bro] 2026-11-28 bro1128 F7: the world is the scene of the cdWorld meshes (the most of them), else the
         * scene with the most meshes (as before); the others in front or behind by NGL's render order */
        unsigned best_worlds = 0, w = 0;
        int world_rank;
        static int disagreements_shown;

        for (unsigned j = 0; j < kinds; j++)
            if (worlds[j] > best_worlds || (!best_worlds && counts[j] > best)) {
                if (worlds[j] > best_worlds)
                    best_worlds = worlds[j];
                best = counts[j];
                w = j;
            }
        world_scene = kinds ? scenes[w] : 0;
        world_first = kinds ? first[w] : 0;
        world_scene_now = world_scene;
        world_rank = scene_rank(world_scene);
        classed_count = kinds;
        for (unsigned j = 0; j < kinds; j++) {
            const int rank = scene_rank(scenes[j]), by_calls = first[j] > world_first ? SCENE_FRONT : SCENE_FAR;

            classed_scene[j] = scenes[j];
            classed_as[j] = scenes[j] == world_scene ? SCENE_WORLD
                          : rank >= 0 && world_rank >= 0 ? (rank > world_rank ? SCENE_FRONT : SCENE_FAR) : by_calls;
            if (classed_as[j] != SCENE_WORLD && classed_as[j] != by_calls && disagreements_shown < 8) {
                disagreements_shown++;
                fprintf(stderr, "[present] scene 0x%08X: NGL renders it %s the world (rank %d, the world's %d); its "
                        "first mesh came %s the world's\n", scenes[j], rank > world_rank ? "after" : "before", rank,
                        world_rank, by_calls == SCENE_FRONT ? "after" : "before");
            }
        }
    }
    if (kinds > 1 && scenes_shown < 3) {
        scenes_shown++;
        for (unsigned j = 0; j < kinds; j++)
            fprintf(stderr, "[present] scene 0x%08X: %u meshes (%u cdWorld) from #%u, rank %d%s\n", scenes[j],
                    counts[j], worlds[j], first[j], scene_rank(scenes[j]), classed_as[j] == SCENE_WORLD ? " (the world)"
                    : classed_as[j] == SCENE_FRONT ? " (in front)" : " (far)");
    }

    int projected = casters > 0 && ngl_mesh_projector(light_view_projection);

    for (unsigned i = 0; i < count && n < MAX_MESH_DRAWS; i++) {
        unsigned section_total, order[MAX_ORDERED];
        int ordered, caster = 0;

        if (list[i].shadow_scene)
            continue;
        section_total = ngl_mesh_section_count(list[i].mesh);
        ordered = section_order(list[i].mesh, section_total, order);
        if (projected && list[i].scene == world_scene) {
            if (!camera)
                camera = list[i].view_projection;
            for (unsigned c = 0; c < casters && !caster; c++)
                caster = caster_mesh[c] == list[i].mesh && fabsf(caster_at[c][0] - list[i].world[12]) < 0.5f &&
                         fabsf(caster_at[c][1] - list[i].world[13]) < 0.5f &&
                         fabsf(caster_at[c][2] - list[i].world[14]) < 0.5f;
        }

        for (unsigned k = 0; k < section_total && n < MAX_MESH_DRAWS; k++) {
            uint32_t section = ngl_mesh_section(list[i].mesh, ordered ? order[k] : k);
            int slot = section ? vk_mesh_for(section) : -1;
            uint32_t foam = 0, foam_texture = 0;     /* an ocean's foam: its frame corners and texture */

            if (slot < 0)
                continue;
            mesh_draws[n].mesh = sections[slot].vk;
            mesh_draws[n].tint = ngl_mesh_section_material(section) >> 4;
            mesh_draws[n].texture = sections[slot].texture;
            {   /* an animated texture list shows the frame its class's draw picks (ngl_mesh_section_frame) */
                uint32_t list_texture = ngl_mesh_section_texture(section), at;
                unsigned frames = list_texture ? ngl_texture_frame_count(list_texture) : 0;

                if (frames > 1 && ngl_mesh_section_frame(section, &list[i], &at)) {
                    uint32_t frame = ngl_texture_list_frame(list_texture, at % frames);
                    uint32_t vk = frame ? vk_texture_for(frame) : 0;
                    static uint32_t shown[16];
                    static unsigned shown_count;
                    unsigned s = 0;

                    if (vk)
                        mesh_draws[n].texture = vk;
                    while (s < shown_count && shown[s] != (list_texture ^ (at % frames)))
                        s++;
                    if (s == shown_count && shown_count < 16) {
                        shown[shown_count++] = list_texture ^ (at % frames);
                        fprintf(stderr, "[present] animated texture 0x%08X (%u frames): frame %u (of %u) is 0x%08X "
                                "(%u)\n", list_texture, frames, at % frames, at, frame, vk);
                    }
                }
            }
            mesh_draws[n].lightmap = sections[slot].lightmap;
            mesh_draws[n].blend_texture = sections[slot].blend_texture;
            mesh_draws[n].blend_light = sections[slot].blend_light;
            /* Big Red One multiplies the lightmap and the vertex colors once: cdWorld's pixel shader (0x008A0280) is
             * t0 x t1, and the prelit classes' vertex programs pass the color straight to oD0 (cdWorldVertexLit
             * 0x0089F770, cdSimplePrelit 0x0089C850, cdPrelit 0x0089BCD0) for pixel shaders doing t0 x v0
             * (tools/bro_decomp/nv2a_vsh.py and nv2a_psh.py --show) */
            mesh_draws[n].light_once = 1;
            mesh_draws[n].index_count = 0;         /* all of it (an effect draw may have had this slot) */
            mesh_draws[n].blend_by_alpha = 0;
            mesh_draws[n].blend = NGL_VK_BLEND_ALPHA;
            mesh_draws[n].shading = (uint32_t)sections[slot].shading;      /* NGL_SHADE_* is NGL_VK_SHADE_* */
            mesh_draws[n].alpha = (uint32_t)sections[slot].alpha;          /* NGL_ALPHA_* is NGL_VK_ALPHA_* */
            mesh_draws[n].corners = 0;
#if defined(NGL_VK_DRAW_FILTER)     /* [acct2-bro] 2026-11-28 bro1128: set for every draw (the slots are reused) */
            mesh_draws[n].filter = game_filter(ngl_mesh_section_filter(section));     /* F5 */
#endif
#if defined(NGL_VK_DRAW_DECAL_SLOPE)
            mesh_draws[n].decal_slope_set = 0;      /* F4 */
#endif
#if defined(NGL_VK_FINAL_ALPHA_CUT)
            mesh_draws[n].final_cut = 0;            /* F3 */
#endif
            if (ngl_mesh_section_bone_count(section)) {
                uint32_t corners = ngl_mesh_skinned_corners(&list[i], section, skin_corners, 65536);

                mesh_draws[n].corners = corners ? frame_corners(skin_corners, corners) : 0;
                if (mesh_draws[n].corners)
                    skinned_draws++;
                else
                    unskinned_draws++;
            } else {
                uint32_t foam_source = ngl_mesh_ocean_foam_texture(section);
                int ocean;
                uint32_t corners;

                foam_texture = foam_source ? vk_texture_for(foam_source) : 0;
                ocean = ngl_mesh_ocean_corners(section, list[i].world, skin_corners, foam_texture ? foam_corners : NULL,
                                               65536);
                corners = ocean >= 0 ? (uint32_t)ocean
                                     : ngl_mesh_drifted_corners(section, skin_corners, 65536);   /* a sky's */
                mesh_draws[n].corners = corners ? frame_corners(skin_corners, corners) : 0;
                if (ocean >= 0 && !mesh_draws[n].corners)
                    continue;       /* the ocean without its waves would be drawn at the node's own height */
                mesh_draws[n].blend_by_alpha = ocean >= 0;     /* its second layer by its own alpha too */
                if (ocean > 0 && foam_texture)
                    foam = frame_corners(foam_corners, corners);
            }
            memcpy(mesh_draws[n].world, list[i].world, sizeof mesh_draws[n].world);
            memcpy(mesh_draws[n].view_projection, list[i].view_projection, sizeof mesh_draws[n].view_projection);
            {   /* [waw-decomp/bro1] 2026-11-23 a decal pulled toward the eye as its class draw pulls it */
                float steps, pull;

                if (decal_depth_on() && ngl_mesh_section_decal(section, &list[i], &steps, &pull)) {
                    pull_toward_eye(mesh_draws[n].view_projection, steps, pull);
#if defined(NGL_VK_BLEND_DECAL_ALPHA)
                    if (mesh_draws[n].alpha == NGL_VK_ALPHA_BLEND && mesh_draws[n].blend == NGL_VK_BLEND_ALPHA)
                        mesh_draws[n].blend = NGL_VK_BLEND_DECAL_ALPHA;     /* + the slope part, red green blue */
#endif
#if defined(NGL_VK_BLEND_DECAL_DEPTH) && defined(NGL_VK_DRAW_DECAL_SLOPE)
                    /* [acct2-bro] 2026-11-28 bro1128 F4: ShaderPCUV's own bias (ShaderPCUV_Draw 0x000472E0 hands its
                     * param b to nglSetDecalZBias 0x00047590: bias -b, slope -b/4) had only its constant part (the
                     * draw is opaque, and only the decal pipelines have a slope): drawn now by ngl_vk's depth-writing
                     * decal pipeline (not blended, red green blue), with -b/4 per Xbox pixel as its own slope */
                    else if (mesh_draws[n].alpha == NGL_VK_ALPHA_OPAQUE && steps > 0.0f && decal_slope_scaled()) {
                        mesh_draws[n].alpha = NGL_VK_ALPHA_BLEND;   /* the decal pipelines draw in the blended part */
                        mesh_draws[n].blend = NGL_VK_BLEND_DECAL_DEPTH;
                        mesh_draws[n].decal_alpha = NGL_VK_ALPHA_OPAQUE;
                        mesh_draws[n].decal_slope_set = NGL_VK_DECAL_SLOPE_SET;
                        mesh_draws[n].decal_slope = -steps / 4.0f * decal_pixel_scale();
                        pcuv_slopes++;
                    }
#endif
                }
            }
            /* [acct2-bro] 2026-11-28 bro1128 F7: its scene's depth range (scene_class, scene_depth) */
            scene_depth(mesh_draws[n].view_projection, scene_class(list[i].scene));
            {   /* [acct2-bro] 2026-11-28 bro1128 F2: its list and key, as its class's AddToList gives them */
                float key;
                int translucent = ngl_mesh_section_sort(section, &list[i], &key);

                note_order(n, list[i].scene, translucent, key);
            }
            memcpy(mesh_draws[n].fog, list[i].fog, sizeof mesh_draws[n].fog);
            mesh_draws[n].fog_color = list[i].fog_color;
            mesh_draws[n].lit = list[i].lit;
            memcpy(mesh_draws[n].ambient, list[i].ambient, sizeof mesh_draws[n].ambient);
            memcpy(mesh_draws[n].light_direction, list[i].light_direction, sizeof mesh_draws[n].light_direction);
            memcpy(mesh_draws[n].light_color, list[i].light_color, sizeof mesh_draws[n].light_color);
            mesh_draws[n].extra_light_count = list[i].extra_light_count;     /* run 130: four lights */
            memcpy(mesh_draws[n].extra_light_direction, list[i].extra_light_direction,
                   sizeof mesh_draws[n].extra_light_direction);
            memcpy(mesh_draws[n].extra_light_color, list[i].extra_light_color, sizeof mesh_draws[n].extra_light_color);
            /* run 133: a caster's opaque sections cast; the world's lightmapped and mixed sections take the shadow */
            mesh_draws[n].shadow_caster = caster && mesh_draws[n].alpha != NGL_VK_ALPHA_BLEND;
            mesh_draws[n].sun_shadowed = projected && list[i].scene == world_scene &&
                                         (mesh_draws[n].shading == NGL_SHADE_LIGHTMAP || mesh_draws[n].blend_texture);
            cast += mesh_draws[n].shadow_caster;
            shadowed += mesh_draws[n].sun_shadowed;
            if (describing_effects) {
                unsigned j = 0;

                while (j < kinds && scenes[j] != list[i].scene)
                    j++;
#if defined(NGL_VK_DRAW_FILTER)
                filtered[mesh_draws[n].filter == NGL_VK_FILTER_BILINEAR ? 0
                         : mesh_draws[n].filter == NGL_VK_FILTER_POINT ? 1 : 2]++;    /* bro1128 F5 */
#endif
                shaded[mesh_draws[n].shading < 4 ? mesh_draws[n].shading : 4]++;
                untextured += !mesh_draws[n].texture;
                unlit_light += mesh_draws[n].shading == NGL_SHADE_LIGHT && !list[i].ambient[0] && !list[i].ambient[1] &&
                               !list[i].ambient[2] && !list[i].light_color[0] && !list[i].light_color[1] &&
                               !list[i].light_color[2];
                if (j < kinds && described[j] < 3) {
                    described[j]++;
                    describe_draw(described_frame, &list[i], &mesh_draws[n], section);
                }
            }
            n++;
            /* cdOcean's foam, added over its water (see ngl_mesh_ocean_corners): its texture times its alpha times the
             * corners' (the crests' share), times the water's map over the sea (blend_light, kept), faded by the fog
             * toward black as an added color must be */
            if (foam && n < MAX_MESH_DRAWS) {
                mesh_draws[n] = mesh_draws[n - 1];
                mesh_draws[n].texture = foam_texture;
                mesh_draws[n].lightmap = mesh_draws[n].blend_texture = 0;
                mesh_draws[n].blend_by_alpha = 0;
                mesh_draws[n].shading = NGL_VK_SHADE_VERTEX_COLOR;
                mesh_draws[n].light_once = 1;
                mesh_draws[n].alpha = NGL_VK_ALPHA_BLEND;
                mesh_draws[n].blend = NGL_VK_BLEND_ADD;
                mesh_draws[n].corners = foam;
                mesh_draws[n].fog_color &= 0xFF000000u;
                mesh_draws[n].shadow_caster = mesh_draws[n].sun_shadowed = 0;
                note_order(n, list[i].scene, 0, 0.0f);     /* [acct2-bro] bro1128 F2: cdOcean's opaque-list node */
                n++;
            }
        }
    }
    if (describing_effects) {
        fprintf(stderr, "[present] frame %lu: %u draws: %u by light (%u of them with no light at all), %u by lightmap, "
                "%u by vertex color, %u unlit, %u other; %u without a texture\n", described_frame, n, shaded[0],
                unlit_light, shaded[1], shaded[2], shaded[3], shaded[4], untextured);
        fprintf(stderr, "[present] frame %lu: filters: %u linear in the nearest level, %u point, %u as before; decal "
                "slope %g a framebuffer pixel (x%.3f); %lu ShaderPCUV slopes so far\n", described_frame, filtered[0],
                filtered[1], filtered[2], DECAL_SLOPE * decal_pixel_scale(), decal_pixel_scale(), pcuv_slopes);
    }
    if (camera) {   /* [waw-decomp/bro1] the camera's clip space as the world is drawn (world_behind_front) */
        static float camera_drawn[16];

        memcpy(camera_drawn, camera, sizeof camera_drawn);
        world_behind_front(camera_drawn);
        camera = camera_drawn;
    }
    ngl_vk_set_sun_shadow(projected && cast && camera ? light_view_projection : NULL, camera);
    if (projected && shadow_shown < 6) {
        shadow_shown++;
        fprintf(stderr, "[present] the shadow projector: %u meshes in its scene, %u sections cast, %u take it; its "
                "matrix x %g %g %g %g, y %g %g %g %g, z %g %g %g %g\n", casters, cast, shadowed,
                light_view_projection[0], light_view_projection[4], light_view_projection[8],
                light_view_projection[12], light_view_projection[1], light_view_projection[5],
                light_view_projection[9], light_view_projection[13], light_view_projection[2],
                light_view_projection[6], light_view_projection[10], light_view_projection[14]);
    }
    n = frame_effects(n);
    if (n == MAX_MESH_DRAWS)    /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("MAX_MESH_DRAWS (%u) reached: the frame asked for up to %u (its meshes' sections and effect "
                        "batches); the rest are not drawn", MAX_MESH_DRAWS, draws_asked(list, count));
    sort_blended(n);                /* [acct2-bro] 2026-11-28 bro1128 F2 */
    ngl_vk_set_meshes(mesh_draws, n);
    return n;
}

/* Two triangles for the corners in NGL's order: 0 top left, 1 top right, 2 bottom left, 3 bottom right. */
/* [waw-decomp/bro1] 2026-11-30 display.fill_edges (BRO_FILL_EDGES, true: it fixes the original's look on a PC). The
 * Xbox's TV hid a few pixels at each edge (overscan), and the game leaned on it: the fade quad starts at (4, 4) and
 * leaves a strip at the left and the top; some bars stop short of the bottom. A quad spanning the whole screen in one
 * direction (within EDGE_SLACK at both ends) has each edge that lies within EDGE_SLACK of the screen's moved onto it
 * (a stretch of a few pixels; its picture coordinates stay). Other quads are as the game made them. */
#define EDGE_SLACK 8.0f

static void fill_edges(const float in_x[4], const float in_y[4], float x[4], float y[4])
{
    static int on = -1;
    float lo_x = in_x[0], hi_x = in_x[0], lo_y = in_y[0], hi_y = in_y[0], nlo_x, nhi_x, nlo_y, nhi_y;
    int i;

    memcpy(x, in_x, 4 * sizeof *x);
    memcpy(y, in_y, 4 * sizeof *y);
    if (on < 0)
        on = bro_setting_bool("display.fill_edges", "BRO_FILL_EDGES", 1);
    if (!on)
        return;
    for (i = 1; i < 4; i++) {
        lo_x = fminf(lo_x, in_x[i]);
        hi_x = fmaxf(hi_x, in_x[i]);
        lo_y = fminf(lo_y, in_y[i]);
        hi_y = fmaxf(hi_y, in_y[i]);
    }
    if (!(lo_x <= EDGE_SLACK && hi_x >= SCREEN_WIDTH - EDGE_SLACK) &&
        !(lo_y <= EDGE_SLACK && hi_y >= SCREEN_HEIGHT - EDGE_SLACK))
        return;                         /* not across the screen */
    if (!(hi_x - lo_x > EDGE_SLACK && hi_y - lo_y > EDGE_SLACK))
        return;
    nlo_x = lo_x > 0.0f && lo_x <= EDGE_SLACK ? 0.0f : lo_x;
    nhi_x = hi_x < SCREEN_WIDTH && hi_x >= SCREEN_WIDTH - EDGE_SLACK ? (float)SCREEN_WIDTH : hi_x;
    nlo_y = lo_y > 0.0f && lo_y <= EDGE_SLACK ? 0.0f : lo_y;
    nhi_y = hi_y < SCREEN_HEIGHT && hi_y >= SCREEN_HEIGHT - EDGE_SLACK ? (float)SCREEN_HEIGHT : hi_y;
    for (i = 0; i < 4; i++) {
        x[i] = nlo_x + (in_x[i] - lo_x) * (nhi_x - nlo_x) / (hi_x - lo_x);
        y[i] = nlo_y + (in_y[i] - lo_y) * (nhi_y - nlo_y) / (hi_y - lo_y);
    }
    if (nlo_x != lo_x || nhi_x != hi_x || nlo_y != lo_y || nhi_y != hi_y) {
        static unsigned long moved;

        if (moved++ % 3000 == 0)        /* the proof's line: the first time, then every 3000th */
            fprintf(stderr, "[edges] quad %lu: %.1f,%.1f - %.1f,%.1f to the picture's edges (%.1f,%.1f - %.1f,%.1f)\n",
                    moved, lo_x, lo_y, hi_x, hi_y, nlo_x, nlo_y, nhi_x, nhi_y);
    }
}

static unsigned add_quad(unsigned at, const float in_x[4], const float in_y[4], const float u[4], const float v[4],
                         const uint32_t color[4], float textured, uint32_t texture)
{
    static const int corners[6] = { 0, 1, 2, 2, 1, 3 };
    float x[4], y[4];                   /* [waw-decomp/bro1] fill_edges */
    int i;

    fill_edges(in_x, in_y, x, y);
    for (i = 0; i < 6; i++) {
        struct ngl_vk_vertex *out = &vertices[at + i];
        int c = corners[i];

        out->x = x[c];
        out->y = y[c];
        out->u = u[c];
        out->v = v[c];
        out->color = color[c];
        out->textured = textured;
        out->texture = texture;
    }
    return at + 6;
}

/* [rexglue-native] 2026-11-11: the loading screen's map (owner 02:30: the route line and "Press A to start the game"
 * on black). When a mission's film ends or is skipped the game loads the mission's map under the name "texload"
 * (textures\en\sicily.dds for Gela), draws it as one quad in two frames, one for each of the Xbox's two screen
 * buffers, and releases the texture. From then on its frames only draw the black bars, the route line and the text:
 * the map is still in the screen buffers, which the Xbox doesn't clear. Here every frame starts empty, so the map was
 * gone after those two frames and the frames showed the last picture the game had locked instead (a film's last
 * picture, or black). So the map's quad is kept when it is drawn and is every later frame's first quad, in place of
 * the locked picture, until the game locks a new picture (the next film) or draws the world (frame_has_meshes). */
#define LOADING_MAP_NAME "texload"
static struct ngl_quad kept_map;        /* the map's quad as the game drew it */
static uint32_t kept_map_vk;            /* its ngl_vk texture; 0: no map is kept */
static unsigned long kept_map_locks;    /* ngl_texture_lock_count() when it was kept */
static int frame_has_meshes;            /* this frame draws the world (set by ngl_present_frame) */

/* This frame's vertices: the locked picture over the whole screen (when there is one: picture_texture not 0), then
 * each quad. */
static unsigned frame_vertices(uint32_t picture_texture, int placeholders, unsigned *drawn, unsigned *placeheld)
{
    static const float screen_x[4] = { 0.0f, SCREEN_WIDTH, 0.0f, SCREEN_WIDTH };
    static const float screen_y[4] = { 0.0f, 0.0f, SCREEN_HEIGHT, SCREEN_HEIGHT };
    static const float corner_u[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float corner_v[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    static const uint32_t opaque[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    const struct ngl_quad *quads;
    unsigned count = ngl_quad_frame(&quads), at, i;

    *drawn = *placeheld = 0;
    {   /* [rexglue-native] 2026-11-11: the loading screen's map (see kept_map) */
        int map_in_frame = 0;

        for (i = 0; i < count; i++) {
            uint32_t vk = ngl_texture_named(quads[i].texture, LOADING_MAP_NAME) ? vk_texture_for(quads[i].texture) : 0;

            if (vk) {
                if (vk != kept_map_vk)
                    fprintf(stderr, "[ngl] the loading screen's map: texture 0x%08X kept as the frames' background\n",
                            quads[i].texture);
                kept_map = quads[i];
                kept_map_vk = vk;
                kept_map_locks = ngl_texture_lock_count();
                map_in_frame = 1;
                break;
            }
        }
        if (kept_map_vk && (frame_has_meshes || ngl_texture_lock_count() != kept_map_locks)) {
            fprintf(stderr, "[ngl] the loading screen's map: let go (%s)\n",
                    frame_has_meshes ? "the world is drawn" : "the game locked a new picture");
            kept_map_vk = 0;
        }
        if (kept_map_vk) {
            picture_texture = 0;        /* the map is what the screen holds, not the last locked picture */
            if (!map_in_frame) {
                at = add_quad(0, kept_map.x, kept_map.y, kept_map.u, kept_map.v, kept_map.color, 2.0f, kept_map_vk);
                goto quads_after_background;
            }
        }
    }
    at = picture_texture ? add_quad(0, screen_x, screen_y, corner_u, corner_v, opaque, 1.0f, 0) : 0;
quads_after_background:
    for (i = 0; i < count && at + 6 <= MAX_VERTICES; i++) {
        const struct ngl_quad *q = &quads[i];

        uint32_t vk_texture = q->texture && q->texture != picture_texture ? vk_texture_for(q->texture) : 0;
        /* a picture RE_RegisterShader named that no texture has (yet): the original drew ngl's white texture */
        uint32_t texture = vk_texture || !ngl_texture_frame_count(q->texture) ? q->texture : 0;

        if (q->texture && q->texture == picture_texture) {
            at = add_quad(at, q->x, q->y, q->u, q->v, q->color, 1.0f, 0);
            (*drawn)++;
        } else if (vk_texture) {
            at = add_quad(at, q->x, q->y, q->u, q->v, q->color, 2.0f, vk_texture);
            (*drawn)++;
        } else if (placeholders || !texture) {
            uint32_t faint[4];
            int c;

            for (c = 0; c < 4; c++) {
                uint32_t alpha = q->color[c] >> 24;

                faint[c] = (q->color[c] & 0x00FFFFFFu) |
                           ((texture ? alpha >> PLACEHOLDER_ALPHA_SHIFT : alpha) << 24);
            }
            at = add_quad(at, q->x, q->y, q->u, q->v, faint, 0.0f, 0);
            if (texture)
                (*placeheld)++;
            else
                (*drawn)++;
        }
    }
    return at;
}

/* How much of a loaded texture a quad covers isn't transparent: the alpha at the middle of its texture coordinates,
 * and how many of the texels inside them have alpha above 0. */
static void texture_under_quad(const struct ngl_loaded_texture *t, const struct ngl_quad *q, int *middle_alpha,
                               unsigned long *covered, unsigned long *visible)
{
    float u0 = q->u[0] < q->u[3] ? q->u[0] : q->u[3], u1 = q->u[0] < q->u[3] ? q->u[3] : q->u[0];
    float v0 = q->v[0] < q->v[3] ? q->v[0] : q->v[3], v1 = q->v[0] < q->v[3] ? q->v[3] : q->v[0];
    long left = (long)(u0 * (float)t->width), right = (long)(u1 * (float)t->width);
    long top = (long)(v0 * (float)t->height), bottom = (long)(v1 * (float)t->height);
    long x, y, mx, my;

    left = left < 0 ? 0 : left > (long)t->width - 1 ? (long)t->width - 1 : left;
    right = right < left ? left : right > (long)t->width - 1 ? (long)t->width - 1 : right;
    top = top < 0 ? 0 : top > (long)t->height - 1 ? (long)t->height - 1 : top;
    bottom = bottom < top ? top : bottom > (long)t->height - 1 ? (long)t->height - 1 : bottom;
    *covered = *visible = 0;
    for (y = top; y <= bottom; y++)
        for (x = left; x <= right; x++) {
            (*covered)++;
            *visible += t->pixels[((size_t)y * t->width + (size_t)x) * 4 + 3] != 0;
        }
    mx = (left + right) / 2;
    my = (top + bottom) / 2;
    *middle_alpha = t->pixels[((size_t)my * t->width + (size_t)mx) * 4 + 3];
}

/* At the dump frame: each texture's first few quads as they go to Vulkan, with what the texture holds under them. */
static void describe_quads(unsigned long frame, uint32_t picture_texture)
{
    struct { uint32_t texture; unsigned described; } seen[TEXTURES_DESCRIBED];      /* this frame's */
    unsigned seen_count = 0;
    const struct ngl_quad *quads;
    unsigned count = ngl_quad_frame(&quads), i, j;

    for (i = 0; i < count; i++) {
        const struct ngl_quad *q = &quads[i];
        const struct ngl_loaded_texture *t = q->texture ? ngl_texture_loaded(q->texture) : NULL;
        unsigned long covered = 0, visible = 0;
        int middle_alpha = -1;

        for (j = 0; j < seen_count && seen[j].texture != q->texture; j++)
            ;
        if (j == seen_count) {
            if (seen_count == TEXTURES_DESCRIBED)
                continue;
            seen[seen_count].texture = q->texture;
            seen[seen_count++].described = 0;
        }
        if (seen[j].described++ >= (q->texture ? QUADS_A_TEXTURE_DESCRIBED : UNTEXTURED_QUADS_DESCRIBED))
            continue;
        if (t && t->pixels && t->width && t->height)
            texture_under_quad(t, q, &middle_alpha, &covered, &visible);
        fprintf(stderr, "[ngl] Vulkan: frame %lu quad %u (%.1f,%.1f)-(%.1f,%.1f) uv (%.3f,%.3f)-(%.3f,%.3f) color %08X "
                "z %.3f blend %u texture %08X%s vk %u %ux%u: middle alpha %d, %lu of %lu texels not transparent\n",
                frame, i, q->x[0], q->y[0], q->x[3], q->y[3], q->u[0], q->v[0], q->u[3], q->v[3], q->color[0], q->z,
                q->blend, q->texture,
                q->texture && q->texture == picture_texture ? " (the picture)" : "",
                q->texture && q->texture != picture_texture ? vk_texture_for(q->texture) : 0, t ? t->width : 0,
                t ? t->height : 0, middle_alpha, visible, covered);
    }
}

/* The game's gamma ramp (owner 2026-11-05 22:10: "consider the colorspaces"). Direct3D's SetGammaRamp (0x003E5770)
 * keeps two ramps in its device (the pointer at 0x003F8318), each BYTE red[256], green[256], blue[256], at +0x1E04 and
 * +0x2104, and writes the index of the newest at +0x240C; the Xbox put it on the screen at the next vertical blank (at
 * once with D3DSGR_IMMEDIATE). It is the game's brightness. There is no window yet, so for now it goes into the saved
 * pictures (the drawn colors are what the difference to the game's picture is measured on). A device without a ramp yet
 * (all zero) leaves the colors as drawn. When the window comes, the same table goes before the output color space. */
#define D3D_DEVICE_POINTER 0x003F8318u
#define D3D_DEVICE_GAMMA_RAMPS 0x1E04u
#define D3D_DEVICE_GAMMA_RAMP_NEWEST 0x240Cu
#define D3D_GAMMA_RAMP_BYTES 0x300u

/* The ramp the game set last (red, green, blue: 256 each); 0 when there is none or it changes nothing. */
static int game_gamma_ramp(uint8_t ramp[3][256])
{
    static uint8_t logged[3][256];
    static int logged_once;
    uint32_t device = *(const uint32_t *)XBOX_PTR(D3D_DEVICE_POINTER);
    uint32_t newest, c, i;
    int identity = 1, empty = 1;

    if (!device)
        return 0;
    newest = *(const uint32_t *)XBOX_PTR(device + D3D_DEVICE_GAMMA_RAMP_NEWEST) & 1;
    memcpy(ramp, (const void *)XBOX_PTR(device + D3D_DEVICE_GAMMA_RAMPS + newest * D3D_GAMMA_RAMP_BYTES),
           D3D_GAMMA_RAMP_BYTES);
    for (c = 0; c < 3; c++) {
        for (i = 0; i < 256; i++) {
            identity &= ramp[c][i] == i;
            empty &= ramp[c][i] == 0;
        }
    }
    if (!logged_once || memcmp(logged, ramp, sizeof logged)) {
        logged_once = 1;
        memcpy(logged, ramp, sizeof logged);
        fprintf(stderr, "[ngl] the game's gamma ramp (slot %u): red 0/32/64/128/192/255 -> %u/%u/%u/%u/%u/%u, "
                "green 128 -> %u, blue 128 -> %u%s\n", newest, ramp[0][0], ramp[0][32], ramp[0][64], ramp[0][128],
                ramp[0][192], ramp[0][255], ramp[1][128], ramp[2][128],
                empty ? " (none set yet: colors as drawn)" : identity ? " (changes nothing)" : "");
    }
    return !empty && !identity;
}

/* [acct2-ocr] 2026-11-13 gam2: the gamma ramp Big Red One's own nglInit (0x00064BC0) hands Direct3D, once, at
 * 0x00064D34: SetGammaRamp (0x003E5770) of the table at 0x008A29B0. It is not the identity (a gentle curve: a little
 * darker in the middle, brighter toward white), and the Xbox showed every frame through it. bro/'s nglInit is native
 * (ngl_scene_init), so the game's Direct3D device is never made (its pointer at 0x003F8318 stays 0) and
 * game_gamma_ramp finds no ramp; the table is read from the game's image instead. The game's only other caller of
 * SetGammaRamp (0x00064540) is never called. 0 when the table changes nothing. */
#define NGL_INIT_GAMMA_RAMP 0x008A29B0u

static int ngl_init_gamma_ramp(uint8_t ramp[3][256])
{
    static int said;
    uint32_t c, i;
    int identity = 1, empty = 1;

    memcpy(ramp, (const void *)XBOX_PTR(NGL_INIT_GAMMA_RAMP), D3D_GAMMA_RAMP_BYTES);
    for (c = 0; c < 3; c++) {
        for (i = 0; i < 256; i++) {
            identity &= ramp[c][i] == i;
            empty &= ramp[c][i] == 0;
        }
    }
    if (!said) {
        said = 1;
        fprintf(stderr, "[ngl] no Direct3D gamma ramp: the window takes nglInit's (0x%08X): red 0/32/64/128/192/255 -> "
                "%u/%u/%u/%u/%u/%u, green 128 -> %u, blue 128 -> %u%s\n", NGL_INIT_GAMMA_RAMP, ramp[0][0], ramp[0][32],
                ramp[0][64], ramp[0][128], ramp[0][192], ramp[0][255], ramp[1][128], ramp[2][128],
                empty ? " (empty: colors as drawn)" : identity ? " (changes nothing)" : "");
    }
    return !empty && !identity;
}

/* [acct2-ocr] 2026-11-13: the game's gamma ramp on screen (the audit's #3). Each frame the ramp the game's Direct3D
 * device holds (game_gamma_ramp), or else nglInit's (ngl_init_gamma_ramp, gam2), goes to ngl_vk as the window's color
 * table, so the window shows what the Xbox's display showed; NULL (the target as drawn) when neither changes anything.
 * BRO_GAMMA=0: the target as drawn, as before. The saved pictures (save_target) are as they were: game_gamma_ramp
 * only. */
static uint8_t shown_ramp[3][256];      /* [waw-decomp/bro1] the table the window shows this frame through */
static int shown_ramped;                /* [waw-decomp/bro1] 0: none (screenshots save the target as drawn) */

static void window_gamma(void)
{
    static int on = -1;
    static uint32_t words[256];
    uint8_t ramp[3][256];
    unsigned i;

    if (on < 0) {
        const char *setting = getenv("BRO_GAMMA");

        on = !(setting && setting[0] == '0');
        if (!on)
            fprintf(stderr, "[ngl] no gamma ramp in the window (BRO_GAMMA=0)\n");
    }
    shown_ramped = 0;
    {   /* [waw-decomp/bro1] 2026-11-25 display.brightness (BRO_BRIGHTNESS, 1: the game's): the shown picture times this
         * share after the game's ramp, 0.5 to 2, on the window's colour table (screenshots too) */
        static double brightness = -1.0;
        const int ramped = on && (game_gamma_ramp(ramp) || ngl_init_gamma_ramp(ramp));

        if (brightness < 0.0) {
            brightness = bro_setting_number("display.brightness", "BRO_BRIGHTNESS", 1.0);
            if (!(brightness >= 0.5 && brightness <= 2.0))
                brightness = 1.0;
            if (brightness != 1.0)
                fprintf(stderr, "[ngl] brightness x%g (display.brightness)\n", brightness);
        }
        if (!ramped && brightness == 1.0) {
            ngl_vk_set_window_table(NULL);
            return;
        }
        for (i = 0; i < 256; i++)
            for (int c = 0; c < 3; c++) {
                const double v = (ramped ? ramp[c][i] : i) * brightness + 0.5;

                ramp[c][i] = (uint8_t)(v > 255.0 ? 255.0 : v);
            }
    }
    memcpy(shown_ramp, ramp, sizeof shown_ramp);    /* [waw-decomp/bro1] for bro_screenshot.c */
    shown_ramped = 1;
    for (i = 0; i < 256; i++)
        words[i] = (uint32_t)ramp[0][i] | (uint32_t)ramp[1][i] << 8 | (uint32_t)ramp[2][i] << 16 | 0xFF000000u;
    ngl_vk_set_window_table(words);
}

/* Big Red One's glow (acct2-ocr's audit #2, drawn first in its private build glow1, 2026-11-13; on by default since
 * [waw-decomp/bro1] 2026-11-23), drawn by ngl_vk's sky glow. Each frame in the world the view's render function
 * (0x00234D90) writes a mask into the screen's alpha (two alpha-only quads: 0 over the whole screen, then 0.5 wherever
 * the scene lies beyond 0.9 x the float at 0x0095E514, by the depth test) and adds a custom node (0x00045850, made by
 * 0x00045EF0) that takes the screen times that alpha into a 256 x 256 target, blurs it `passes` times (the mean of
 * four taps in a plus, k x spread texels out on blur k, times 2 x the blur's alpha) and adds the last blur over the
 * screen at 2 x the add's alpha. bro/ draws neither (nglListAddCustomNode is a stand-in; nglSetColorWriteMask only
 * stores the mask). Call of Duty 3's glow in ngl_vk is the same chain with the sky ("nothing drawn") as its mask at 1,
 * so the mask's 0.5 goes into the strength (glow1's runs: Big Red One's sky counts as "nothing drawn" there). The
 * switches are the game's, read each frame: on (0x00897950), the add's and the blur's strengths (floats at 0x00897954
 * and 0x0089795C, as the game makes its alpha: min(int(s x 128), 255) / 255), the spread (0x00897958) and the passes
 * (0x00897960); the game's setters 0x002F50E0..0x002F5110 and the levels change them (Omaha Beach: 6 passes). ngl_vk
 * draws at most 8 blurs (the image's default is 4). BRO_GLOW=0: not drawn. */
#define GLOW_ON 0x00897950u
#define GLOW_ADD 0x00897954u
#define GLOW_SPREAD 0x00897958u
#define GLOW_BLUR 0x0089795Cu
#define GLOW_PASSES 0x00897960u
#define GLOW_MASK_DISTANCE 0x0095E514u     /* x 0.9: the mask's depth (0x00234E8E) */

static float glow_alpha(float s)
{
    float a = s * 128.0f;

    if (!(a > 0.0f))
        return 0.0f;                /* (the game would wrap a negative one) */
    return a >= 255.0f ? 1.0f : (float)(int)a / 255.0f;
}

static void game_glow(int meshes)
{
    static int on = -1;
    static uint32_t said[6] = { 0xFFFFFFFFu };     /* the six words last logged (compared as bits) */
    uint32_t enabled, passes, now[6];
    float add, spread, blur, distance;

    if (on < 0) {
        const char *setting = getenv("BRO_GLOW");

        on = !(setting && setting[0] == '0');
        fprintf(stderr, "[ngl] the game's glow: %s\n",
                on ? "drawn (BRO_GLOW=0 leaves it out)" : "left out (BRO_GLOW=0)");
    }
    if (!on || !meshes)
        return;
    enabled = *(const uint32_t *)XBOX_PTR(GLOW_ON);
    passes = *(const uint32_t *)XBOX_PTR(GLOW_PASSES);
    memcpy(&add, (const void *)XBOX_PTR(GLOW_ADD), sizeof add);
    memcpy(&spread, (const void *)XBOX_PTR(GLOW_SPREAD), sizeof spread);
    memcpy(&blur, (const void *)XBOX_PTR(GLOW_BLUR), sizeof blur);
    memcpy(&distance, (const void *)XBOX_PTR(GLOW_MASK_DISTANCE), sizeof distance);
    now[0] = enabled;
    now[1] = passes;
    memcpy(now + 2, &add, 4);
    memcpy(now + 3, &spread, 4);
    memcpy(now + 4, &blur, 4);
    memcpy(now + 5, &distance, 4);
    if (memcmp(now, said, sizeof now)) {
        memcpy(said, now, sizeof said);
        fprintf(stderr, "[ngl] the game's glow: %s, %u passes, spread %g, blur %g (gain %.4f), add %g (strength %.4f); "
                "its mask from %g (0.9 x %g)\n", enabled ? "on" : "off", passes, spread, blur,
                2.0f * glow_alpha(blur), add, glow_alpha(add), 0.9f * distance, distance);
    }
    if (!enabled || !passes || !isfinite(spread) || !isfinite(blur) || !isfinite(add))
        return;
    ngl_vk_set_glow(spread, 2.0f * glow_alpha(blur), passes, glow_alpha(add), 0.0f, NULL);
}

/* Save the target as a picture (RGBA in, RGB out), and say how far it is from the game's picture it was drawn from
 * when the two are the same size (then each target pixel is one picture pixel). */
static void save_target(unsigned long frame, const char *path, const uint8_t *picture, uint32_t picture_width,
                        uint32_t picture_height, uint32_t pitch)
{
    uint32_t width, height, i;
    unsigned long difference = 0, largest = 0;
    uint32_t left = UINT32_MAX, top = UINT32_MAX, right = 0, bottom = 0;   /* where they differ */
    const uint8_t *pixels = ngl_vk_target_pixels(&width, &height);
    unsigned long lit = 0;
    unsigned long alpha_zero = 0, alpha_full = 0;  /* [acct2-ocr] 2026-11-13: the target's alpha (the glow's mask) */
    double alpha_sum = 0.0, masked_sum = 0.0;
    FILE *out;
    uint8_t ramp[3][256];
    const int ramped = game_gamma_ramp(ramp);

    if (!pixels)
        return;
    out = fopen(path, "wb");
    if (!out) {
        fprintf(stderr, "[ngl] Vulkan: can't write %s\n", path);
        return;
    }
    fprintf(out, "P6\n%u %u\n255\n", width, height);
    for (i = 0; i < width * height; i++) {
        lit += (pixels[i * 4] | pixels[i * 4 + 1] | pixels[i * 4 + 2]) != 0;
        alpha_zero += pixels[i * 4 + 3] == 0;
        alpha_full += pixels[i * 4 + 3] == 255;
        alpha_sum += pixels[i * 4 + 3];
        masked_sum += (double)pixels[i * 4 + 3] * (pixels[i * 4] + pixels[i * 4 + 1] + pixels[i * 4 + 2]) / 3.0;
        if (picture_width == width && picture_height == height) {
            const uint8_t *source = picture + (size_t)(i / width) * pitch + (size_t)(i % width) * 4;
            int c;

            for (c = 0; c < 3; c++) {      /* target red, green, blue; picture blue, green, red */
                int d = (int)pixels[i * 4 + c] - (int)source[2 - c];
                unsigned long size = (unsigned long)(d < 0 ? -d : d);

                difference += size;
                if (size > largest)
                    largest = size;
                if (size) {
                    uint32_t x = i % width, y = i / width;

                    left = x < left ? x : left;
                    right = x > right ? x : right;
                    top = y < top ? y : top;
                    bottom = y > bottom ? y : bottom;
                }
            }
        }
        if (ramped) {               /* as the game's ramp shows it */
            const uint8_t shown[3] = {ramp[0][pixels[i * 4]], ramp[1][pixels[i * 4 + 1]], ramp[2][pixels[i * 4 + 2]]};

            fwrite(shown, 1, 3, out);
        } else {
            fwrite(pixels + (size_t)i * 4, 1, 3, out);
        }
    }
    fclose(out);
    fprintf(stderr, "[ngl] Vulkan: frame %lu saved to %s, %ux%u (%lu pixels not black)\n", frame, path, width, height,
            lit);
    if (width && height)        /* [acct2-ocr] 2026-11-13: what the glow (audit #2) would take as its mask */
        fprintf(stderr, "[ngl] Vulkan: frame %lu alpha: %lu of %lu pixels 0, %lu 255, mean %.1f; color x alpha mean "
                "%.1f (of 255)\n", frame, alpha_zero, (unsigned long)width * height, alpha_full,
                alpha_sum / ((double)width * height), masked_sum / (255.0 * width * height));
    if (picture_width == width && picture_height == height)
        fprintf(stderr, "[ngl] Vulkan: frame %lu differs from the game's picture by %.3f on average, %lu at most "
                "(of 255)\n", frame, (double)difference / ((double)width * height * 3), largest);
    if (largest)
        fprintf(stderr, "[ngl] Vulkan: frame %lu differs within (%u,%u)-(%u,%u)\n", frame, left, top, right, bottom);
}

/* Whether frame is one of the comma-separated numbers in list. */
static int in_list(const char *list, unsigned long frame)
{
    char *end;

    while (*list) {
        unsigned long n = strtoul(list, &end, 0);

        if (end == list)
            return 0;
        if (n == frame)
            return 1;
        if (*end != ',')
            return 0;
        list = end + 1;
    }
    return 0;
}

static int resize_follows_window = -1;  /* [waw-decomp/bro1] 1: the target follows the window (no display.size) */
static uint32_t resize_width, resize_height;    /* [waw-decomp/bro1] a window size not yet applied, 0 for none */
static float shown_screen_width = 640.0f;       /* [waw-decomp/bro1] the last frame's screen width (640 or 853) */

#if defined(BRO_HAVE_SDL3)
static SDL_Window *window;

#if defined(_WIN32)
/* The SDK builds SDL3 for Windows without its Vulkan part (rexglue-sdk/thirdparty/CMakeLists.txt turns SDL_VULKAN off
 * for MinGW), so on Windows the window is a plain one: its surface is made here from the window's handle, with the two
 * instance extensions a Windows surface needs (the Vulkan header is included above, for Windows). */
static const char *const window_extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
#define WINDOW_FLAGS (SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY)

static int make_window_surface(void *instance, void *surface, void *user)
{
    VkWin32SurfaceCreateInfoKHR info = {VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};

    info.hinstance = GetModuleHandleW(NULL);
    info.hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties((SDL_Window *)user),
                                             SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!info.hwnd)
        return -1;
    return vkCreateWin32SurfaceKHR((VkInstance)instance, &info, NULL, (VkSurfaceKHR *)surface) == VK_SUCCESS ? 0 : -1;
}

static const char *const *window_instance_extensions(Uint32 *count)
{
    *count = (Uint32)(sizeof window_extensions / sizeof window_extensions[0]);
    return window_extensions;
}
#else
#define WINDOW_FLAGS (SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY)

static int make_window_surface(void *instance, void *surface, void *user)
{
    return SDL_Vulkan_CreateSurface((SDL_Window *)user, (VkInstance)instance, NULL, (VkSurfaceKHR *)surface) ? 0 : -1;
}

static const char *const *window_instance_extensions(Uint32 *count)
{
    return SDL_Vulkan_GetInstanceExtensions(count);
}
#endif

#if defined(_WIN32)
/* display.start_in_background on Windows: the window, still hidden, goes to the bottom of the stacking order, so SDL
 * shows it there without activating it. */
static void send_behind_other_windows(SDL_Window *w)
{
    HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);

    if (hwnd)
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}
#else
/* display.start_in_background on X11 uses EWMH hints SDL has no call for, through Xlib loaded at run time (BRO
 * doesn't link it). Each does nothing when the window isn't an X11 one:
 * - a _NET_WM_USER_TIME of 0 on the window before it's mapped asks the window manager not to focus it when it's
 *   mapped; the window managers that honor it (Muffin/Mutter, KWin, Xfwm, Openbox, as the SDK's patch 0063 notes)
 *   also stack it below the focused window (ask_x11_not_to_focus_on_map);
 * - _NET_WM_STATE_BELOW keeps it under the normal windows whatever opens or closes (keep_x11_window_below);
 * - the root's _NET_ACTIVE_WINDOW is read for the window event log (x11_active_window). */
typedef unsigned long x11_atom;
typedef unsigned long (*x11_intern_atom_fn)(void *display, const char *name, int only_if_exists);
typedef int (*x11_change_property_fn)(void *display, unsigned long window, x11_atom property, x11_atom type,
                                      int format, int mode, const unsigned char *data, int count);
typedef int (*x11_flush_fn)(void *display);
typedef int (*x11_send_event_fn)(void *display, unsigned long window, int propagate, long mask, void *event);
typedef unsigned long (*x11_default_root_window_fn)(void *display);
typedef int (*x11_get_window_property_fn)(void *display, unsigned long window, x11_atom property, long offset,
                                          long length, int remove, x11_atom type, x11_atom *actual_type,
                                          int *actual_format, unsigned long *count, unsigned long *bytes_after,
                                          unsigned char **data);
typedef int (*x11_free_fn)(void *data);
#define X11_XA_CARDINAL         6ul                         /* Xatom.h */
#define X11_ANY_PROPERTY_TYPE   0ul                         /* X.h */
#define X11_PROP_MODE_REPLACE   0                           /* Xlib.h */
#define X11_CLIENT_MESSAGE      33                          /* X.h */
#define X11_SUBSTRUCTURE_MASKS  ((1l << 19) | (1l << 20))   /* SubstructureNotifyMask | SubstructureRedirectMask */

static struct {
    SDL_SharedObject *library;
    void *display;
    unsigned long window, root;
    x11_intern_atom_fn intern_atom;
    x11_change_property_fn change_property;
    x11_flush_fn flush;
    x11_send_event_fn send_event;
    x11_get_window_property_fn get_window_property;
    x11_free_fn free;
} xlib;

/* Loads Xlib and finds the window's X11 display, window and root, once. Returns 1 when all of that worked. */
static int load_xlib(SDL_Window *w)
{
    SDL_PropertiesID props = SDL_GetWindowProperties(w);
    x11_default_root_window_fn default_root_window;

    if (xlib.library)
        return 1;
    xlib.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
    xlib.window = (unsigned long)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (!xlib.display || !xlib.window || !(xlib.library = SDL_LoadObject("libX11.so.6")))
        return 0;
    xlib.intern_atom = (x11_intern_atom_fn)SDL_LoadFunction(xlib.library, "XInternAtom");
    xlib.change_property = (x11_change_property_fn)SDL_LoadFunction(xlib.library, "XChangeProperty");
    xlib.flush = (x11_flush_fn)SDL_LoadFunction(xlib.library, "XFlush");
    xlib.send_event = (x11_send_event_fn)SDL_LoadFunction(xlib.library, "XSendEvent");
    xlib.get_window_property = (x11_get_window_property_fn)SDL_LoadFunction(xlib.library, "XGetWindowProperty");
    xlib.free = (x11_free_fn)SDL_LoadFunction(xlib.library, "XFree");
    default_root_window = (x11_default_root_window_fn)SDL_LoadFunction(xlib.library, "XDefaultRootWindow");
    if (!xlib.intern_atom || !xlib.change_property || !xlib.flush || !xlib.send_event || !xlib.get_window_property ||
        !xlib.free || !default_root_window) {
        SDL_UnloadObject(xlib.library);
        xlib.library = NULL;
        return 0;
    }
    xlib.root = default_root_window(xlib.display);
    return 1;
}

static int ask_x11_not_to_focus_on_map(SDL_Window *w)
{
    x11_atom user_time;
    long zero = 0;

    if (!load_xlib(w) || !(user_time = xlib.intern_atom(xlib.display, "_NET_WM_USER_TIME", 0)))
        return 0;
    xlib.change_property(xlib.display, xlib.window, user_time, X11_XA_CARDINAL, 32, X11_PROP_MODE_REPLACE,
                         (const unsigned char *)&zero, 1);
    xlib.flush(xlib.display);
    return 1;
}

/* [rexglue-native-monitor] 2026-11-16: a window that starts full screen, on X11. SDL asks the window manager for full
 * screen only once the window is mapped, so it was first shown as a window and filled the screen a moment later.
 * _NET_WM_STATE_FULLSCREEN set on the window before it's mapped (EWMH: the window manager reads it when it maps the
 * window) makes it full screen from its first frame, on the display its position is on, as CoD3's SDK does (its patch
 * 0075). Added to what SDL set there. */
#define X11_XA_ATOM             4ul                         /* Xatom.h */
#define X11_PROP_MODE_APPEND    2                           /* Xlib.h */
static int ask_x11_fullscreen_on_map(SDL_Window *w)
{
    x11_atom state, fullscreen, type = 0;
    int format = 0, present = 0;
    unsigned long count = 0, bytes_after = 0, i;
    unsigned char *data = NULL;

    if (!load_xlib(w) || !(state = xlib.intern_atom(xlib.display, "_NET_WM_STATE", 0)) ||
        !(fullscreen = xlib.intern_atom(xlib.display, "_NET_WM_STATE_FULLSCREEN", 0)))
        return 0;
    if (xlib.get_window_property(xlib.display, xlib.window, state, 0, 64, 0, X11_XA_ATOM, &type, &format, &count,
                                 &bytes_after, &data) == 0 && data) {
        for (i = 0; i < count; ++i)
            present |= ((unsigned long *)data)[i] == fullscreen;     /* Xlib hands 32-bit items over as longs */
        xlib.free(data);
    }
    if (!present)
        xlib.change_property(xlib.display, xlib.window, state, X11_XA_ATOM, 32, X11_PROP_MODE_APPEND,
                             (const unsigned char *)&fullscreen, 1);
    xlib.flush(xlib.display);
    return 1;
}

/* Adds (below = 1) or takes off (0) _NET_WM_STATE_BELOW on the mapped window. A client asks for it with a message to
 * the root window (EWMH), laid out as Xlib's XClientMessageEvent inside an XEvent's 24 longs. */
static void keep_x11_window_below(int below)
{
    union {
        struct {
            int type;
            unsigned long serial;
            int send_event;
            void *display;
            unsigned long window;
            x11_atom message_type;
            int format;
            long data[5];
        } message;
        long size[24];
    } event;
    x11_atom state, state_below;

    if (!xlib.library || !(state = xlib.intern_atom(xlib.display, "_NET_WM_STATE", 0)) ||
        !(state_below = xlib.intern_atom(xlib.display, "_NET_WM_STATE_BELOW", 0)))
        return;
    memset(&event, 0, sizeof event);
    event.message.type = X11_CLIENT_MESSAGE;
    event.message.window = xlib.window;
    event.message.message_type = state;
    event.message.format = 32;
    event.message.data[0] = below ? 1 : 0;      /* _NET_WM_STATE_ADD or _NET_WM_STATE_REMOVE */
    event.message.data[1] = (long)state_below;
    event.message.data[3] = 1;                  /* asked by an application */
    xlib.send_event(xlib.display, xlib.root, 0, X11_SUBSTRUCTURE_MASKS, &event);
    xlib.flush(xlib.display);
}

/* The root's _NET_ACTIVE_WINDOW, the window the window manager calls active (0 when it can't be read). */
static unsigned long x11_active_window(void)
{
    x11_atom active, type = 0;
    int format = 0;
    unsigned long count = 0, bytes_after = 0, id = 0;
    unsigned char *data = NULL;

    if (!xlib.library || !(active = xlib.intern_atom(xlib.display, "_NET_ACTIVE_WINDOW", 0)))
        return 0;
    if (xlib.get_window_property(xlib.display, xlib.root, active, 0, 1, 0, X11_ANY_PROPERTY_TYPE, &type, &format,
                                 &count, &bytes_after, &data) == 0 && data && format == 32 && count == 1)
        id = *(unsigned long *)data;            /* Xlib hands 32-bit items over as longs */
    if (data)
        xlib.free(data);
    return id;
}
#endif

static int fullscreen_waits_for_focus;  /* display.start_in_background with display.fullscreen: until the first focus */

/* [acct2-bro] 2026-11-29 display.fullscreen; inside the sub-process host it goes to the host (its window is the one
 * that fills the screen) and this window stays a window inside it, at the host's size. */
static int wants_fullscreen(void)
{
    int on = bro_setting_bool("display.fullscreen", "BRO_FULLSCREEN", 0);
#if defined(BRO_SUBHOST)
    static int told = -1;

    if (subhost_child_hosted()) {
        if (told != on && subhost_child_fullscreen(on) == 0)
            told = on;
        return 0;
    }
#endif
    return on;
}

static int background_window;           /* display.start_in_background: the window event log is on */
/* display.start_in_background on X11, from the window's first SHOWN to its first click: it can't take the focus
 * (WM_HINTS input False, the ICCCM "no input" model: SDL lists no WM_TAKE_FOCUS, so the window manager never hands
 * it the focus) and stays under the other windows (_NET_WM_STATE_BELOW). Not from its creation: a window made
 * unfocusable (SDL_WINDOW_NOT_FOCUSABLE) stayed on top of everything (build g4), likely because one that can't take
 * the focus is never denied it and so isn't stacked under the focused window. */
static int kept_in_background;
static int background_done;             /* the first click has brought it forward: not again */

/* [rexglue-native-monitor] 2026-11-16 (the owner, 11-16 13:26: the window starts on the monitor with the cursor and
 * then swaps to its own; "we need to eliminate the need to switch"): the display the window opens on, found before
 * the window is made, as CoD3's SDK finds its own (patches 0068, 0074 and 0075). display.monitor (BRO_MONITOR) names
 * it: a display's name as SDL gives it, or its number counting from 1 in SDL's order; empty or 0 is the system's
 * choice. The window is made centered on it, so it shows there from its first frame. With the system's choice, or a
 * display that isn't connected, a window goes where the system puts it and a full-screen one is made on the primary
 * display: SDL makes a window without a position full screen on the primary display, so it was first shown where the
 * window manager put it (X11: on the screen with the mouse) and then moved there. 0: no position. */
static SDL_DisplayID window_display(int fullscreen)
{
    const char *setting = bro_setting_text("display.monitor", "BRO_MONITOR");
    SDL_DisplayID *ids, found = 0;
    int count = 0, i;

    ids = SDL_GetDisplays(&count);
    for (i = 0; ids && i < count; ++i) {   /* the names and numbers display.monitor takes, once */
        const char *name = SDL_GetDisplayName(ids[i]);
        SDL_Rect bounds;

        SDL_zero(bounds);
        SDL_GetDisplayBounds(ids[i], &bounds);
        fprintf(stderr, "%s%d \"%s\" %dx%d%s%s", i ? "; " : "[ngl] displays: ", i + 1, name ? name : "", bounds.w,
                bounds.h, ids[i] == SDL_GetPrimaryDisplay() ? " (primary)" : "", i + 1 == count ? "\n" : "");
    }
    if (setting && setting[0] && strcmp(setting, "0") != 0) {
        char *end = NULL;
        long n = strtol(setting, &end, 10);

        if (end != setting && *end == '\0') {
            if (ids && n >= 1 && n <= count)
                found = ids[n - 1];
        } else {
            for (i = 0; ids && i < count && !found; ++i) {
                const char *name = SDL_GetDisplayName(ids[i]);

                if (name && strcmp(name, setting) == 0)
                    found = ids[i];
            }
        }
        if (!found)
            fprintf(stderr, "[ngl] display.monitor \"%s\" isn't connected: %s\n", setting,
                    fullscreen ? "full screen on the primary display" : "the system places the window");
    }
    if (!found && fullscreen)
        found = SDL_GetPrimaryDisplay();
    for (i = 0; found && ids && i < count; ++i) {
        if (ids[i] == found) {
            const char *name = SDL_GetDisplayName(found);

            fprintf(stderr, "[ngl] window on display %d \"%s\"%s\n", i + 1, name ? name : "",
                    fullscreen ? ", full screen" : "");
        }
    }
    SDL_free(ids);
    return found;
}

/* A window for ngl_vk to show the frames in, when SDL3 has a display (display.window off, BRO_WINDOW=0: none).
 * display.start_in_background (BRO_START_IN_BACKGROUND: test runs on a PC someone is using) opens it the way CoD3's
 * start_in_background does (the project's SDK patch 0063): created hidden, shown without activating it
 * (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN "0", no XDG_ACTIVATION_TOKEN) and below the window in use (X11:
 * _NET_WM_USER_TIME 0 before it's mapped; Windows: the bottom of the stacking order). On X11, once it's shown, it
 * also can't take the focus and stays under the other windows until it's clicked (kept_in_background, pump_window).
 * Clicking it gives it the focus, and only then does it go full screen if display.fullscreen asks for that
 * (pump_window). Without the focus the mouse isn't captured either. Returns 1 when there is one. */
static int open_window(void)
{
    const char *const *extensions;
    int windowed = bro_setting_bool("display.window", "BRO_WINDOW", 1);
    int fullscreen = wants_fullscreen();
    int vsync = bro_setting_bool("display.vsync", "BRO_VSYNC", 1);
    int background = bro_setting_bool("display.start_in_background", "BRO_START_IN_BACKGROUND", 0);
    Uint32 count = 0;
    int width = 0, height = 0;
    SDL_WindowFlags flags = WINDOW_FLAGS | SDL_WINDOW_HIDDEN;   /* placed (and set up) before it's first shown */
    SDL_DisplayID display;
    SDL_PropertiesID props;

    if (!windowed)
        return 0;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        fprintf(stderr, "[ngl] no window (%s): drawing offscreen\n", SDL_GetError());
        return 0;
    }
    if (background) {
        fullscreen_waits_for_focus = fullscreen;
        background_window = 1;
    }
    /* [rexglue-native-monitor] 2026-11-16: made on its display (window_display), hidden; before, it was made without
     * a position, shown at once, and a full-screen one (SDL_WINDOW_FULLSCREEN) was then moved to the primary display */
    display = window_display(fullscreen && !background);
    props = SDL_CreateProperties();
    if (props) {
        SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Call of Duty 2: Big Red One");
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 2 * SCREEN_WIDTH);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 2 * SCREEN_HEIGHT);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, (Sint64)flags);
        if (display) {
            SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
            SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
        }
        window = SDL_CreateWindowWithProperties(props);
        SDL_DestroyProperties(props);
    }
    if (!window || !(extensions = window_instance_extensions(&count))) {
        fprintf(stderr, "[ngl] no window for Vulkan (%s): drawing offscreen\n", SDL_GetError());
        if (window)
            SDL_DestroyWindow(window);
        window = NULL;
        return 0;
    }
    if (background) {
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
        if (SDL_getenv("XDG_ACTIVATION_TOKEN"))
            SDL_unsetenv_unsafe("XDG_ACTIVATION_TOKEN");    /* Wayland: it would let the compositor focus it */
#if defined(_WIN32)
        send_behind_other_windows(window);
#else
        ask_x11_not_to_focus_on_map(window);
#endif
        SDL_ShowWindow(window);
        SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
        fprintf(stderr, "[ngl] window opened in the background (display.start_in_background, X11 window 0x%lx)%s\n",
                (unsigned long)SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                                     SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0),
                fullscreen ? "; full screen when it's first clicked" : "");
    } else {
        if (fullscreen) {
            SDL_SetWindowFullscreen(window, true);  /* the desktop's own size, with no mode change; once it's shown */
#if !defined(_WIN32)
            ask_x11_fullscreen_on_map(window);      /* X11: full screen from its first frame */
#endif
        }
        SDL_ShowWindow(window);
    }
    SDL_GetWindowSizeInPixels(window, &width, &height);
    ngl_vk_set_window(extensions, count, make_window_surface, window, (uint32_t)width, (uint32_t)height,
                      vsync ? 0 : 1);
    return 1;
}

/* The name of a window event, for the log. */
static const char *window_event_name(Uint32 type)
{
    switch (type) {
    case SDL_EVENT_WINDOW_SHOWN: return "shown";
    case SDL_EVENT_WINDOW_HIDDEN: return "hidden";
    case SDL_EVENT_WINDOW_EXPOSED: return "exposed";
    case SDL_EVENT_WINDOW_MOVED: return "moved";
    case SDL_EVENT_WINDOW_RESIZED: return "resized";
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: return "pixel size changed";
    case SDL_EVENT_WINDOW_MINIMIZED: return "minimized";
    case SDL_EVENT_WINDOW_MAXIMIZED: return "maximized";
    case SDL_EVENT_WINDOW_RESTORED: return "restored";
    case SDL_EVENT_WINDOW_MOUSE_ENTER: return "mouse enter";
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: return "mouse leave";
    case SDL_EVENT_WINDOW_FOCUS_GAINED: return "focus gained";
    case SDL_EVENT_WINDOW_FOCUS_LOST: return "focus lost";
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return "close requested";
    case SDL_EVENT_WINDOW_OCCLUDED: return "occluded";
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: return "enter full screen";
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: return "leave full screen";
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED: return "display changed";
    case SDL_EVENT_WINDOW_DESTROYED: return "destroyed";
    default: return NULL;
    }
}

/* display.start_in_background: each window event in the log, with SDL's clock, so a run shows how the window got
 * the focus if it ever does (with, on X11, the window the window manager calls active then). At most 200 lines. */
static void log_window_event(Uint32 type)
{
    static unsigned lines;
    const char *name = window_event_name(type);
    double at = (double)SDL_GetTicks() / 1000.0;

    if (!background_window || lines >= 200)
        return;
    if (++lines == 200) {
        fprintf(stderr, "[ngl] window event log: 200 lines, no more\n");
        return;
    }
    if (name)
        fprintf(stderr, "[ngl] window event: %s at %.3f s", name, at);
    else
        fprintf(stderr, "[ngl] window event: 0x%x at %.3f s", (unsigned)type, at);
#if !defined(_WIN32)
    if (type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        fprintf(stderr, " (the active window: 0x%lx; this one: 0x%lx%s)", x11_active_window(), xlib.window,
                kept_in_background ? "; it was kept in the background" : "");
#endif
    fputc('\n', stderr);
}

/* display.start_in_background on X11: once the window is shown (placed under the active window), it can't take the
 * focus and stays under the other windows; its first click undoes both and asks for the focus. */
static void keep_in_background(int keep)
{
#if !defined(_WIN32)
    if (keep == kept_in_background || !xlib.library)
        return;
    SDL_SetWindowFocusable(window, !keep);
    keep_x11_window_below(keep);
    kept_in_background = keep;
    if (keep) {
        fprintf(stderr, "[ngl] the window takes no focus and stays under the others until it's clicked\n");
    } else {
        background_done = 1;
        SDL_RaiseWindow(window);
        fprintf(stderr, "[ngl] the window was clicked: it can take the focus now\n");
    }
#else
    (void)keep;
#endif
}

/* [waw-decomp/bro1] 2026-11-25 input.menu_mouse (bro_menu_mouse.c): while a menu takes the pointer the window shows
 * the cursor (mouse look, relative mode, off); back in play mouse look again, with the motion made meanwhile dropped.
 * [bo1-mouse] 2026-12-08 (owner: "the cursor doesn't lock to the camera when using mnk", BRO release test): mouse
 * look used to be switched on only by a FOCUS_GAINED event (pump_window) or by input.menu_mouse (off by default).
 * A window that has the focus before its first pump, a focus event taken while the window can't hold the pointer
 * yet, or SDL_SetWindowRelativeMouseMode failing once (Wine, X11 before the window is mapped) left the pointer free
 * for the whole run. Now it is checked every frame against what it should be, and set again until it holds:
 * held while the window has the focus and isn't minimized, mouse look isn't turned off (BRO_MOUSE_LOOK=0), the F2
 * window and the port's menus don't have the input (they do their own), and input.menu_mouse isn't pointing. */
static void mouse_look_hold(void)
{
    static int failed_want = -1;    /* the last state SDL refused, logged once until it changes */
    const char *look = getenv("BRO_MOUSE_LOOK");
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    bool want;

    if (look && look[0] == '0')
        return;
#if defined(BRO_HAVE_F2)
    if (!bro_f2_game_gets_input())
        return;
#endif
    want = (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & SDL_WINDOW_MINIMIZED) && !bro_menu_mouse_pointing();
    if (SDL_GetWindowRelativeMouseMode(window) == want) {
        failed_want = -1;
        return;
    }
    if (!SDL_SetWindowRelativeMouseMode(window, want)) {
        if (failed_want != (int)want)
            fprintf(stderr, "[mouse look] couldn't %s the pointer yet (%s): trying again each frame\n",
                    want ? "hold" : "let go of", SDL_GetError());
        failed_want = (int)want;
        return;
    }
    failed_want = -1;
    {
        float dx, dy;

        SDL_GetRelativeMouseState(&dx, &dy);    /* the motion made while it wasn't held isn't the view's */
    }
    fprintf(stderr, "[mouse look] %s\n", want ? "holds the pointer (relative mode)"
            : (flags & SDL_WINDOW_INPUT_FOCUS) ? "a menu: the pointer shown" : "the focus left: the pointer let go");
}

/* The window's events, which check_quit left in SDL's queue this frame: a new size goes to ngl_vk; the focus turns
 * mouse look on and off; a background window's first SHOWN and first click change how it takes the focus. The rest
 * are dropped. */
static void pump_window(void)
{
    SDL_Event event;

    if (!window)
        return;
#if defined(BRO_SUBHOST)
    {   /* [acct2-bro] 2026-11-29 into the host's window; the host's close asks this window to close */
        static int inside;

        if (subhost_child_tick() && !inside) {
            inside = 1;
            fprintf(stderr, "[ngl] the window is inside the sub-process host's window (it stays through restarts)\n");
        }
    }
#endif
    if (window_clicked && kept_in_background)
        keep_in_background(0);
    window_clicked = 0;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST) > 0) {
        log_window_event(event.type);
        if (event.type == SDL_EVENT_WINDOW_SHOWN && background_window && !background_done)
            keep_in_background(1);
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_RESIZED ||
            event.type == SDL_EVENT_WINDOW_MINIMIZED || event.type == SDL_EVENT_WINDOW_RESTORED ||
            event.type == SDL_EVENT_WINDOW_MAXIMIZED) {
            int width = 0, height = 0;

            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
                width = height = 0;
            else
                SDL_GetWindowSizeInPixels(window, &width, &height);
            ngl_vk_window_resized((uint32_t)width, (uint32_t)height);
            if (resize_follows_window == 1 && width >= 64 && height >= 48) {   /* [waw-decomp/bro1] */
                resize_width = (uint32_t)width;     /* applied between frames, in ngl_present_frame */
                resize_height = (uint32_t)height;
            }
        } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            /* the mouse looks around while the window has the focus (bro_pad.c reads its motion): mouse_look_hold
             * below sets it, the one place that does ([bro1-native1] 2026-12-08: setting it here too made the hold
             * find it already set and log nothing, and held the pointer on a focus while F2 or a menu pointed) */
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED && fullscreen_waits_for_focus) {
                fullscreen_waits_for_focus = 0;     /* display.start_in_background: full screen once clicked */
                SDL_SetWindowFullscreen(window, true);
            }
        }
    }
    mouse_look_hold();              /* [bo1-mouse] 2026-12-08 every frame, not only on focus events */
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
}
#else
static int open_window(void)
{
    return 0;
}

static void pump_window(void)
{
}
#endif

/* The target's size: display.size = "<w>x<h>" (BRO_VK_SIZE), else 640 x 480 offscreen and twice that with a
 * window.
 * [waw-decomp/bro1] 2026-11-24, the owner's rule for every native renderer: draw at the size that is shown, with no
 * scaling on the way to the screen. With a window and no display.size, the target is the largest 4:3 picture that fits
 * the window's pixels (the game draws 4:3), so ngl_vk's blit into the swapchain is one to one, black at the sides.
 * Full screen (display.fullscreen) goes on after the window is shown, so its size is the display's desktop mode in
 * pixels. display.native_size = false (BRO_NATIVE_SIZE=0) keeps the old 1280 x 960. */
#if defined(BRO_HAVE_SDL3)
static int window_pixels(uint32_t *width, uint32_t *height)
{
    int w = 0, h = 0;

    if (!window)
        return 0;
    if (wants_fullscreen()) {
        const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window));

        if (mode && mode->w > 0 && mode->h > 0) {
            float density = mode->pixel_density > 0.0f ? mode->pixel_density : 1.0f;

            w = (int)((float)mode->w * density + 0.5f);
            h = (int)((float)mode->h * density + 0.5f);
        }
    }
    if (w <= 0 || h <= 0)
        SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w < 64 || h < 48)
        return 0;
    *width = (uint32_t)w;
    *height = (uint32_t)h;
    return 1;
}

/* [waw-decomp/bro1] 2026-11-25 input.menu_mouse: the mouse in the game's 640 x 480 screen. ngl_vk shows the target
 * scaled to fit the window and centered (its default scaling; the port sets no other), and draws the game's screen
 * (640 x 480, or 853 x 480 for the world's frames with display.widescreen, whose x's are the game's times 4/3) scaled
 * to fit the target and centered; so the game's 640 spans that screen's width either way. */
int ngl_present_pointer_to_menu(float *x, float *y)
{
    int w = 0, h = 0;
    float mx, my, density, scale, tw, th, tx, ty, gw, gh, gx, gy, aspect = shown_screen_width / 480.0f;

    if (!window || SDL_GetMouseFocus() != window || !target_w || !target_h)
        return 0;
    SDL_GetMouseState(&mx, &my);
    SDL_GetWindowSizeInPixels(window, &w, &h);
    density = SDL_GetWindowPixelDensity(window);
    if (w <= 0 || h <= 0 || !(density > 0.0f))
        return 0;
    mx *= density;
    my *= density;
    scale = fminf((float)w / (float)target_w, (float)h / (float)target_h);
    tw = (float)target_w * scale;
    th = (float)target_h * scale;
    tx = ((float)w - tw) / 2.0f;
    ty = ((float)h - th) / 2.0f;
    if (tw / th > aspect) {
        gh = th;
        gw = th * aspect;
    } else {
        gw = tw;
        gh = tw / aspect;
    }
    gx = tx + (tw - gw) / 2.0f;
    gy = ty + (th - gh) / 2.0f;
    *x = (mx - gx) / gw * 640.0f;
    *y = (my - gy) / gh * 480.0f;
    return *x >= 0.0f && *x < 640.0f && *y >= 0.0f && *y < 480.0f;
}
#else
static int window_pixels(uint32_t *width, uint32_t *height)
{
    (void)width;
    (void)height;
    return 0;
}

int ngl_present_pointer_to_menu(float *x, float *y)     /* [waw-decomp/bro1] no window: no pointer */
{
    (void)x;
    (void)y;
    return 0;
}
#endif

/* [waw-decomp/bro1] 2026-11-25 display.widescreen (BRO_WIDESCREEN, false): the game's own 16:9 mode, as an Xbox
 * set to widescreen ran it. nglSelectVideoMode (0x000649E0; a stand-in here, bro_ngl_select_video_mode) is where the
 * console's NGL read the dashboard's video flags (XGetVideoFlags) into ngl_widescreen (byte 0x00902899); Sys_Main
 * reads that byte right after it and sets cg_widescreen to match (0x00224C4C), which turns on the HUD's widescreen
 * layout (HudManager_SetWidescreen 0x00311800) and nglSetDefaultSceneParams (0x00062A70) widens the world's view (more
 * to the sides, the same height). The Xbox then sent its 640 x 480 picture anamorphic, stretched across a 16:9 TV;
 * here frames with the world in them are drawn the same way (the game's x times 4/3, its screen 853 x 480, ngl_vk fits
 * it to the 16:9 target), and frames without (menus, loading screens, films) stay 4:3 in the middle. The window's
 * picture is the largest 16:9 that fits. Off: as before (ngl_widescreen 0, 4:3). */
#define WIDESCREEN_STRETCH  (4.0f / 3.0f)       /* 16:9 over 4:3 */
#define NGL_WIDESCREEN      0x00902899u

static int widescreen(void)
{
    static int on = -1;

    if (on < 0) {
        on = bro_setting_bool("display.widescreen", "BRO_WIDESCREEN", 0);
        if (on)
            fprintf(stderr, "[ngl] widescreen: the game's own 16:9 mode (display.widescreen)\n");
    }
    return on;
}

uint32_t bro_ngl_select_video_mode(void)
{
    MEM8(NGL_WIDESCREEN) = widescreen() ? 1u : 0u;
    return 0;
}

/* [waw-decomp/bro1] the largest 4:3 (16:9 with display.widescreen) that fits w x h */
static void fit_4_3(uint32_t w, uint32_t h, uint32_t *width, uint32_t *height)
{
    const uint32_t across = widescreen() ? 16u : 4u, down = widescreen() ? 9u : 3u;

    if ((uint64_t)w * down >= (uint64_t)h * across) {
        *height = h;
        *width = h * across / down;
    } else {
        *width = w;
        *height = w * down / across;
    }
    if (*width > 7680u || *height > 4320u) {    /* the same bounds as display.size */
        *width = 5760u;
        *height = 4320u;
    }
}

static void target_size(int windowed, uint32_t *width, uint32_t *height)
{
    const char *setting = bro_setting_text("display.size", "BRO_VK_SIZE");
    unsigned w = 0, h = 0;
    uint32_t shown_w, shown_h;

    if (setting && sscanf(setting, "%ux%u", &w, &h) == 2 && w >= 64 && h >= 48 && w <= 7680 && h <= 4320) {
        *width = w;
        *height = h;
    } else if (windowed && bro_setting_bool("display.native_size", "BRO_NATIVE_SIZE", 1) &&
               window_pixels(&shown_w, &shown_h)) {
        fit_4_3(shown_w, shown_h, width, height);
        resize_follows_window = 1;
        fprintf(stderr, "[ngl] Vulkan: drawing at the window's own size, %ux%u inside %ux%u\n", *width, *height,
                shown_w, shown_h);
    } else {
        *width = windowed ? 2 * SCREEN_WIDTH : SCREEN_WIDTH;
        *height = windowed ? 2 * SCREEN_HEIGHT : SCREEN_HEIGHT;
    }
}

/* [acct2-bro] 2026-11-28 bro1128 F1: everything native forgotten (see pool_refused): ngl_vk's textures and meshes and
 * every number kept of them here (the sections, the texture table, the effects' quad mesh, the loading screen's map,
 * the frame-rate counter's texture); what the next frame needs is made again from the game's memory, whose decoded
 * textures stay (ngl_texture_load.c). Between frames, on the drawing thread (ngl_vk_forget waits for the GPU). */
static void forget_everything(const char *why)
{
    uint32_t made = 0, room = 0, corners = 0, corner_room = 0;

    ngl_vk_room(&made, &room, &corners, &corner_room);
    fprintf(stderr, "[pools] %s: everything native is forgotten and made again as needed (frame %lu; ngl_vk held %u of "
            "%u textures, %u of %u corners; the table %u textures, %u sections; refusals: %lu textures, %lu meshes, "
            "%lu sections; %lu sections made again)\n", why, pool_frames, made, room, corners, corner_room,
            vk_texture_count, section_count, texture_refusals, mesh_refusals, section_refusals, sections_made_again);
    ngl_vk_forget();
    memset(sections, 0, sizeof sections);
    section_count = textured_sections = 0;
    memset(vk_textures, 0, sizeof vk_textures);
    vk_texture_count = 0;
    quad_mesh = 0;
    no_mesh = 0;
    ngl_fps_counter_forget();
    if (kept_map_vk) {              /* the loading screen's map stays shown: its pixels are still loaded */
        kept_map_vk = 0;
        kept_map_vk = vk_texture_for(kept_map.texture);
    }
    texture_refusals = mesh_refusals = section_refusals = 0;    /* the next first refusal is logged again */
    pool_refused = 0;
    pool_forgets++;
}

/* [acct2-bro] 2026-11-28 bro1128 F1: before each frame: a new level (the map's name CM_LoadMap keeps at 0x009355D8
 * changed to another one), a pool past 90% (ngl_vk's textures or corners, the texture table, the section table's
 * 49152) or a refusal last frame forget everything; a "full" forget at most once in 300 frames, so a level that needs
 * more than the pools can't make every frame slow. A line every 1800 frames with the pools. display.native_forget =
 * false (BRO_NATIVE_FORGET=0): never (as before; the lines stay). */
#define CM_MAP_NAME 0x009355D8u
#define CM_MAP_NAME_BYTES 128u

static void pools_check(void)
{
    static int on = -1;
    static char level[CM_MAP_NAME_BYTES];
    static unsigned long last_full = 0;
    char name[CM_MAP_NAME_BYTES];
    const char *guest = (const char *)XBOX_PTR(CM_MAP_NAME);
    uint32_t made = 0, room = 0, corners = 0, corner_room = 0;
    unsigned i;
    int full;

    if (on < 0) {
        on = bro_setting_bool("display.native_forget", "BRO_NATIVE_FORGET", 1);
        fprintf(stderr, "[pools] forget at a new level and near full: %s\n", on ? "on" : "off (display.native_forget)");
    }
    pool_frames++;
    for (i = 0; i + 1 < CM_MAP_NAME_BYTES && guest[i] >= 0x20 && guest[i] < 0x7F; i++)
        name[i] = guest[i];
    name[guest[i] ? 0 : i] = '\0';  /* a name that doesn't end where printing ends isn't taken */
    ngl_vk_room(&made, &room, &corners, &corner_room);
    if (pool_frames % 1800u == 0 || (name[0] && strcmp(name, level)))
        fprintf(stderr, "[pools] frame %lu, level \"%s\": ngl_vk %u of %u textures, %u of %u corners; the table %u of "
                "%u textures, %u sections; %lu forgets; refusals %lu %lu %lu; %lu sections made again\n", pool_frames,
                name, made, room, corners, corner_room, vk_texture_count, MAX_VK_TEXTURES, section_count, pool_forgets,
                texture_refusals, mesh_refusals, section_refusals, sections_made_again);
    if (name[0] && strcmp(name, level)) {
        char why[CM_MAP_NAME_BYTES * 2 + 32];
        const int first = !level[0];

        snprintf(why, sizeof why, "a new level (\"%s\" after \"%s\")", name, level);
        memcpy(level, name, sizeof level);
        if (on && !first) {
            forget_everything(why);
            return;
        }
    }
    full = (room && made >= room / 10u * 9u) || (corner_room && corners >= corner_room / 10u * 9u) ||
           vk_texture_count >= MAX_VK_TEXTURES / 10u * 9u || section_count >= SECTION_SLOTS * 3u / 4u / 10u * 9u ||
           pool_refused;
    if (on && full && (!last_full || pool_frames - last_full >= 300u)) {
        last_full = pool_frames;
        forget_everything(pool_refused ? "a pool refused" : "a pool past 90%");
    }
    pool_refused = 0;
}

void ngl_present_frame(void)
{
    static int state;               /* 0: not started, 1: drawing, -1: off */
    static unsigned long frames;
    static int placeholders;
    const char *dump_frame, *dump_path;
    uint32_t buffer, width, height, pitch;
    unsigned count, drawn, placeheld, meshes;
    const uint8_t *picture;
    uint32_t picture_texture;
    int shot;                       /* [waw-decomp/bro1] this frame is read back for a screenshot */
    float screen_width;             /* [waw-decomp/bro1] 640, or 853 for the world's frames with display.widescreen */

    check_quit();
    if (state == 0) {
        const char *setting = getenv("BRO_VK");

        uint32_t target_width, target_height;

        if (!setting || setting[0] == '0') {
            state = -1;
            return;
        }
        target_size(open_window(), &target_width, &target_height);
        /* BRO_VK_GEOMETRY_ON_GPU=0: the meshes' corners and indices stay in memory the host sees, as before ngl_vk's
         * side220, to compare the two ways (a test switch, not a setting) */
        setting = getenv("BRO_VK_GEOMETRY_ON_GPU");
        if (setting && setting[0] == '0') {
            ngl_vk_set_geometry_on_gpu(0);
            fprintf(stderr, "[ngl] Vulkan: the meshes' corners and indices stay in host memory "
                    "(BRO_VK_GEOMETRY_ON_GPU=0)\n");
        }
        if (ngl_vk_init(target_width, target_height)) {
            fprintf(stderr, "[ngl] Vulkan didn't start; frames are not drawn\n");
            state = -1;
            return;
        }
        target_w = target_width;    /* [acct2-bro] 2026-11-28 bro1128 F4 */
        target_h = target_height;
        fprintf(stderr, "[ngl] Vulkan: drawing on %s, %ux%u, %s\n", ngl_vk_device_name(), target_width, target_height,
                ngl_vk_showing() ? "shown in the window" : "offscreen");
#if defined(BRO_HAVE_F2) && defined(BRO_HAVE_SDL3)
        if (window)
            bro_f2_init(window);    /* [f2-menus] the F2 settings window, on ngl_vk's device */
#endif
        setting = getenv("BRO_VK_PLACEHOLDERS");
        placeholders = setting && setting[0] == '1';
        state = 1;
    }
    if (state < 0)
        return;
    pump_window();
    /* [waw-decomp/bro1] 2026-11-24: the window changed size; the target follows it (ngl_vk_set_target_size, right
     * after pump_window saw it and before this frame draws). On failure ngl_vk keeps the old target. */
    if (state == 1 && resize_width) {
        uint32_t w, h;

        fit_4_3(resize_width, resize_height, &w, &h);
        if (ngl_vk_set_target_size(w, h)) {
            fprintf(stderr, "[ngl] Vulkan: couldn't redraw at %ux%u; the picture is scaled to the window\n", w, h);
        } else {
            fprintf(stderr, "[ngl] Vulkan: drawing at the window's new size, %ux%u inside %ux%u\n", w, h,
                    resize_width, resize_height);
            target_w = w;           /* [acct2-bro] 2026-11-28 bro1128 F4 */
            target_h = h;
        }
        resize_width = resize_height = 0;
    }
    pools_check();                  /* [acct2-bro] 2026-11-28 bro1128 F1: before anything of this frame is made */
    ngl_quad_batch_render_effects(ngl_scene_root());   /* the effects' quads, as NGL's scene rendering makes them */

    frames++;
    if (frames % 600 == 0 && (stale_textures || stale_sections))   /* [waw-decomp/bro1] 2026-11-30 */
        fprintf(stderr, "[cache] frame %lu: %lu texture and %lu section entries found stale (%s)\n", frames,
                stale_textures, stale_sections, cache_identity() ? "made again" : "only counted");
    dump_frame = getenv("BRO_VK_DUMP");
    dump_path = getenv("BRO_VK_DUMP_PATH");
    describing_effects = dump_frame && dump_path && in_list(dump_frame, frames);
    described_frame = frames;
    if (ngl_texture_last_lock(&buffer, &width, &height, &pitch)) {
        const uint8_t *held;

        picture = (const uint8_t *)XBOX_PTR(buffer);
        picture_texture = ngl_texture_last_locked();
        /* [acct2-bro] 2026-11-14: a film's next picture is decoded ahead of its time; until then the frames show the
         * one before it (ngl_movie.c, display.movie_lead_ms) */
        if (ngl_movie_held_picture(&held, &width, &height, &pitch))
            picture = held;
    } else {
        picture = NULL;             /* nothing locked yet: the quads on black */
        picture_texture = 0;
        width = height = pitch = 0;
    }
    /* a frame with 3D meshes is the game's world: the last picture the game wrote (a loading screen) isn't its
     * background any more */
    meshes = frame_meshes();
    frame_has_meshes = meshes != 0;     /* [rexglue-native] 2026-11-11: for the loading screen's map (kept_map) */
    count = frame_vertices(meshes ? 0 : picture_texture, placeholders, &drawn, &placeheld);
    screen_width = (float)SCREEN_WIDTH;
    if (widescreen() && meshes) {   /* [waw-decomp/bro1] the world's frames anamorphic, as on a 16:9 TV */
        for (unsigned i = 0; i < count; i++)
            vertices[i].x *= WIDESCREEN_STRETCH;
        screen_width *= WIDESCREEN_STRETCH;
    }
    shown_screen_width = screen_width;  /* [waw-decomp/bro1] for ngl_present_pointer_to_menu */
    bro_menu_mouse_frame();
    count += ngl_fps_counter_vertices(vertices + count, MAX_VERTICES - count);
#if defined(BRO_HAVE_SDL3)
    if (window && ngl_fps_counter_on()) {
        char title[128];

        if (ngl_fps_counter_title(title, sizeof title))
            SDL_SetWindowTitle(window, title);
    }
#endif
    /* [acct2-bro-game] In a frame with 3D meshes no quad samples the picture (frame_vertices was given none), so it
     * isn't copied up to the GPU (ngl_vk then takes one white pixel): 1.2 MB a frame less. And the target is copied
     * back to the host only for a frame saved for checks (BRO_VK_DUMP, save_target): the window gets its picture on
     * the GPU, so the copy back was 4.9 MB a frame (at 1280 x 960) for nothing. */
    shot = bro_screenshot_frame_wanted();   /* [waw-decomp/bro1] a screenshot of this frame (bro_screenshot.c) */
    ngl_vk_set_readback(describing_effects || shot);
    window_gamma();                 /* [acct2-ocr] 2026-11-13: the game's brightness in the window */
    game_glow(meshes != 0);         /* [waw-decomp/bro1] 2026-11-23: the game's glow (acct2-ocr's glow1; BRO_GLOW=0) */
#if defined(NGL_VK_DECAL_DEPTH_BIAS)
    if (decal_depth_on())           /* [waw-decomp/bro1] 2026-11-23: cdDecal's slope part (frame_meshes) */
        ngl_vk_set_decal_depth_bias(0.0f, DECAL_SLOPE * decal_pixel_scale());   /* [acct2-bro] bro1128 F4: per pixel */
#endif
    /* [acct2-bro] 2026-11-28 bro-v2 (pools1128 C; built and run by bro1128): ngl_vk_draw_quads takes at most 8192
     * quads (8192 x 6 corners) and refuses more before drawing anything. MAX_VERTICES here is one quad more (the
     * background) and the fps counter's corners are added to the count, so a frame with all of ngl_quad.c's 8192
     * quads stopped every frame after it. As CoD4's (cod4-r8b): the last corners are cut, a draw that still fails is
     * drawn again without them, and a frame that can't be drawn at all is skipped. v2 (the coordinator's decision 3):
     * a failed draw never stops BRO's frames (BRO has no other picture to fall back on); each next frame is tried
     * again. */
    {
        static unsigned failed_in_a_row, cuts_logged, bare_logged;
        int failed;

        if (count > 8192u * 6u) {
            if (cuts_logged++ < 4)
                fprintf(stderr, "[ngl] frame %lu has %u corners; cut to ngl_vk's 8192 quads\n", frames,
                        (unsigned)count);
            count = 8192u * 6u;
        }
        failed = ngl_vk_draw_quads(vertices, count, screen_width, (float)SCREEN_HEIGHT, meshes ? NULL : picture,
                                   width, height, pitch);
        if (failed && count) {      /* [acct2-bro] bro1128: its own count (failed_in_a_row is 0 when this works) */
            if (++bare_logged <= 8 || bare_logged % 600 == 0)
                fprintf(stderr, "[ngl] Vulkan: frame %lu: its %u corners failed to draw; drawn without them (%u so "
                        "far)\n", frames, (unsigned)count, bare_logged);
            failed = ngl_vk_draw_quads(vertices, 0, screen_width, (float)SCREEN_HEIGHT, meshes ? NULL : picture,
                                       width, height, pitch);
        }
        if (failed) {               /* skipped; never state = -1 here (v2) */
            if (++failed_in_a_row == 1 || failed_in_a_row % 600 == 0)
                fprintf(stderr, "[ngl] Vulkan: frame %lu not drawn (%u in a row); the next one is tried\n", frames,
                        failed_in_a_row);
            return;
        }
        failed_in_a_row = 0;
    }
    if (shot) {                     /* [waw-decomp/bro1] the frame as the window shows it, to the writer thread */
        uint32_t shot_width, shot_height;
        const uint8_t *shot_pixels = ngl_vk_target_pixels(&shot_width, &shot_height);

        bro_screenshot_frame_drawn(shot_pixels, shot_width, shot_height,
                                   shown_ramped ? (const uint8_t (*)[256])shown_ramp : NULL);
    }
    if (describing_effects) {
        char path[1024];

        if (strstr(dump_path, "%lu"))
            snprintf(path, sizeof path, dump_path, frames);
        else
            snprintf(path, sizeof path, "%s", dump_path);
        fprintf(stderr, "[ngl] Vulkan: frame %lu: %u quads drawn, %u as placeholders; %u mesh sections\n", frames,
                drawn, placeheld, meshes);
        fprintf(stderr, "[ngl] Vulkan: sections so far: %lu drawable (%u with a texture), %lu without vertices, "
                "%lu push buffer only, %lu not triangles, %lu not float positions; skinned draws %lu, %lu without "
                "bones\n", section_results[NGL_SECTION_OK], textured_sections,
                section_results[NGL_SECTION_NO_VERTICES], section_results[NGL_SECTION_PUSH_BUFFER],
                section_results[NGL_SECTION_NOT_TRIANGLES], section_results[NGL_SECTION_NOT_FLOATS], skinned_draws,
                unskinned_draws);
        fprintf(stderr, "[ngl] Vulkan: effect draws so far: %lu drawn, %lu left out (texture without pixels); %lu "
                "without fog, %lu with the alpha test, %lu in the shadow scene left out\n", effect_draws,
                untextured_effect_draws, effects_unfogged, effects_cut, effects_in_shadow_scene);  /* bro1128 F3 */
        report_effect_groups(frames);
        describe_quads(frames, picture_texture);
        save_target(frames, path, picture, width, height, pitch);
    }
}

#else

void ngl_present_frame(void)
{
    check_quit();
}

int ngl_present_pointer_to_menu(float *x, float *y)     /* [waw-decomp/bro1] no Vulkan: no pointer */
{
    (void)x;
    (void)y;
    return 0;
}

#endif
