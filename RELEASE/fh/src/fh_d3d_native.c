/* [fh-native] 2026-12-01: native answers for D3D stand-ins the game calls that had none (the D3D census:
 * fh/docs/D3D-CENSUS.md). Read from the game's own XBE (section D3D and its callers in .text).
 *
 * SetRenderState_Simple (0x00222360) takes an NV2A push-buffer method in ecx and a value in edx: the XDK's inline
 * SetRenderState for the "simple" states writes the method its table gives (0x002DB628, one dword per state, states
 * 0-83) and the value as it is. RenderWare's own copies of that inline call it straight (its state cache at
 * 0x00183269 and its stencil set-up 0x001CF333-0x001CF433: STENCILZFAIL, STENCILPASS, STENCILFUNC, STENCILREF,
 * STENCILMASK, STENCILWRITEMASK, COLORWRITEENABLE), so as a stand-in doing nothing those states never reached the
 * renderer. Here the method is looked up in the game's own table and the state handed to fh_d3d_set_render_state.
 *
 * SetScreenSpaceOffset / GetScreenSpaceOffset (0x00220A60 / 0x0021F370): the device keeps x + 0.53 and y + 0.53 and
 * the getter hands back the kept value - 0.53, so the game gets back what it set; as a stand-in the getter left the
 * caller's floats unwritten. */
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"           /* MEM32 */
#include "fh_d3d_state.h"           /* fh_d3d_set_render_state */
#include "fh_d3d_native.h"
#include "fh_d3d.h"                  /* fh_d3d_back_buffer */
#include "fh_vsh.h"                 /* fh_vsh_gpu_constants */
#include "fh_push.h"                /* fh_push_make_space */
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define SIMPLE_TABLE        0x002DB628u     /* the XDK's method of each simple state */
#define SIMPLE_STATES       84u             /* D3DRS_SIMPLE_MAX: the table's later dwords are other states' */

uint32_t fh_d3d_set_render_state_simple(uint32_t method, uint32_t value)
{
    static uint32_t table[SIMPLE_STATES];
    static int read, unknown_said;

    if (!read) {
        for (uint32_t i = 0; i < SIMPLE_STATES; i++)
            table[i] = MEM32(SIMPLE_TABLE + 4 * i);
        read = 1;
    }
    for (uint32_t i = 0; i < SIMPLE_STATES; i++)
        if (table[i] == method)
            return fh_d3d_set_render_state(i, value);
    if (unknown_said++ < 4)
        fprintf(stderr, "[d3d] SetRenderState_Simple: method 0x%08X is no simple state's (value 0x%08X)\n", method,
                value);
    return 0;
}

static uint32_t offset_x, offset_y;     /* the floats' bits, as set (0.0 until set: the device's own start) */

uint32_t fh_d3d_set_screen_space_offset(uint32_t x_bits, uint32_t y_bits)
{
    offset_x = x_bits;
    offset_y = y_bits;
    return 0;
}

uint32_t fh_d3d_get_screen_space_offset(uint32_t out_x, uint32_t out_y)
{
    if (out_x)
        MEM32(out_x) = offset_x;
    if (out_y)
        MEM32(out_y) = offset_y;
    return 0;
}

/* ---- [fh-native] 2026-12-01 the getters RenderWare's state block reads -------------------------------------------
 * RenderWare keeps a D3D state block (capture 0x0018352E, apply 0x001836C1, both through 0x0017CA99 in the vtable at
 * 0x002F27C8). The capture reads GetCreationParameters, GetRenderTarget, GetDepthStencilSurface, GetTexture x 4,
 * GetScissors, GetViewport, GetScreenSpaceOffset, GetVertexShader, GetPixelShader and GetVertexShaderConstant
 * (c-96..c-39 and c-36..c-1); the apply sets each back (SetViewport 0x0021FBA0, SetTexture 0x00220220,
 * SetVertexShader 0x00221B70 ...). As stand-ins that did nothing, the getters left the block's words as they were,
 * so an apply set the viewport, the vertex shader and the textures from stale memory. Each getter below answers
 * from the port's own state, which the real setters keep (fh_d3d_state.c, fh_vsh.c), the same words in the same
 * places as the XDK's code (read from the game's XBE at each address). */
#define GUEST_DEVICE_POINTER 0x002309B8u    /* the XDK's g_pDevice */

/* 0x0021EF80 GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *): adapter 0, HAL, no window, behavior
 * HARDWARE_VERTEXPROCESSING (0x40), and PUREDEVICE (0x10) when the device's flags byte (+8) has 0x10 */
uint32_t fh_d3d_get_creation_parameters(uint32_t out)
{
    const uint32_t device = MEM32(GUEST_DEVICE_POINTER);
    uint32_t behavior = 0x40;

    if (!out)
        return 0;
    if (device && (MEM8(device + 8) & 0x10))
        behavior |= 0x10;
    MEM32(out) = 0;
    MEM32(out + 4) = 1;
    MEM32(out + 8) = 0;
    MEM32(out + 12) = behavior;
    return 0;
}

/* 0x0021F170 GetViewport(D3DVIEWPORT8 *): X, Y, Width, Height, MinZ, MaxZ as SetViewport kept them */
uint32_t fh_d3d_get_viewport(uint32_t out)
{
    const struct fh_d3d_state *s = fh_d3d_state();
    uint32_t bits;

    if (!out)
        return 0;
    for (int i = 0; i < 4; i++)
        MEM32(out + 4 * i) = s->viewport[i];
    memcpy(&bits, &s->viewport_depth[0], 4);
    MEM32(out + 16) = bits;
    memcpy(&bits, &s->viewport_depth[1], 4);
    MEM32(out + 20) = bits;
    return 0;
}

/* 0x0021F260 GetScissors(DWORD *count, BOOL *exclusive, D3DRECT *rects): the device's own words (+0x1C00 count,
 * +0x1C04 exclusive, +0x1B80 the rects, 16 bytes each), as the XDK's code reads them. SetScissors (0x002205B0) is
 * not drawn yet, so these hold what the device was made with: no scissors. */
uint32_t fh_d3d_get_scissors(uint32_t out_count, uint32_t out_exclusive, uint32_t out_rects)
{
    const uint32_t device = MEM32(GUEST_DEVICE_POINTER);
    uint32_t count;

    if (!device)
        return 0;
    count = MEM32(device + 0x1C00);
    if (out_count)
        MEM32(out_count) = count;
    if (out_exclusive)
        MEM32(out_exclusive) = MEM32(device + 0x1C04);
    if (out_rects && count <= 8)            /* the device keeps 8 (0x1B80..0x1C00) */
        for (uint32_t i = 0; i < count * 4; i++)
            MEM32(out_rects + 4 * i) = MEM32(device + 0x1B80 + 4 * i);
    return 0;
}

/* 0x002201F0 GetTexture(stage): the texture SetTexture gave the stage (the XDK also AddRefs it; the port keeps no
 * reference counts: AddRef and Release are stand-ins that do nothing) */
uint32_t fh_d3d_get_texture(uint32_t stage)
{
    return stage < FH_D3D_STAGES ? fh_d3d_state()->textures[stage] : 0;
}

/* 0x00221430 GetVertexShader(DWORD *handle) */
uint32_t fh_d3d_get_vertex_shader(uint32_t out)
{
    if (out)
        MEM32(out) = fh_d3d_state()->vertex_shader;
    return 0;
}

/* 0x002216D0 GetVertexShaderConstant(int register, void *data, DWORD count): count registers from c(register) on,
 * 16 bytes each; register n is the NV2A's n + 96 */
uint32_t fh_d3d_get_vertex_shader_constant(uint32_t reg, uint32_t out, uint32_t count)
{
    static float c[FH_VSH_CONSTANT_REGISTERS][4];
    const int32_t first = (int32_t)reg + 96;

    if (!out)
        return 0;
    fh_vsh_gpu_constants(c);
    for (uint32_t i = 0; i < count; i++) {
        const int32_t r = first + (int32_t)i;

        for (int w = 0; w < 4; w++) {
            uint32_t bits = 0;

            if (r >= 0 && r < FH_VSH_CONSTANT_REGISTERS)
                memcpy(&bits, &c[r][w], 4);
            MEM32(out + 16 * i + 4 * (uint32_t)w) = bits;
        }
    }
    return 0;
}

/* 0x00220490 GetDisplayFieldStatus(D3DFIELD_STATUS *): {Field, VBlankCount}. The port's output is progressive
 * (D3DFIELD_PROGRESSIVE 3, the XDK's answer without an interlaced mode); the count is the 60 Hz vertical blanks
 * since the first call, from the PC's clock, so it is the same at any frame rate */
uint32_t fh_d3d_get_display_field_status(uint32_t out)
{
    static double start = -1.0;
    double now;

#ifdef _WIN32
    LARGE_INTEGER f, t;

    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    now = (double)t.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    now = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
    if (start < 0.0)
        start = now;
    if (out) {
        MEM32(out) = 3;
        MEM32(out + 4) = (uint32_t)((now - start) * 60.0);
    }
    return 0;
}

/* 0x00223C40 D3DResource_GetType(resource): from the resource's Common word (+0) and, for textures, its Format
 * word (+0xC), as the XDK's code decides it: 0 -> 6 (index buffer), 0x10000 -> 7 (vertex buffer), 0x20000 -> 8
 * (push buffer), 0x30000 -> 9 (palette), 0x40000 -> texture: 5 (cube map) with format bit 2, else 3 (texture) or 4
 * (volume) by the dimension bits, 0x50000 -> 1 (surface) or 2 (volume) the same way, anything else 10 (fixup) */
uint32_t fh_d3d_resource_get_type(uint32_t resource)
{
    uint32_t kind, format;

    if (!resource)
        return 0;
    kind = MEM32(resource) & 0x70000u;
    format = MEM32(resource + 0xC);
    switch (kind) {
    case 0x00000: return 6;
    case 0x10000: return 7;
    case 0x20000: return 8;
    case 0x30000: return 9;
    case 0x40000: return (format & 4) ? 5 : ((format & 0xF0) > 0x20 ? 4 : 3);
    case 0x50000: return (format & 0xF0) > 0x20 ? 2 : 1;
    default: return 10;
    }
}

/* 0x0021F490 GetDisplayMode(D3DDISPLAYMODE *): {Width, Height, RefreshRate, Flags, Format}. The XDK reads the back
 * buffer's Format and Size words (device +0x1A18): with Size 0 the width and height are 1 << the Format word's
 * log2 fields (bits 20-23, 24-27), else (Size & 0xFFF) + 1 and ((Size >> 12) & 0xFFF) + 1; the format is the Format
 * word's byte 1. Here from the port's own back buffer, the same way. The port shows a progressive picture at 60 Hz:
 * Flags D3DPRESENTFLAG_PROGRESSIVE (0x40), never FIELD (0x80), so the caller (0x00183DF8) adds no field offset. */
uint32_t fh_d3d_get_display_mode(uint32_t out)
{
    const uint32_t surface = fh_d3d_back_buffer(0);
    uint32_t width = 640, height = 480, format = 0;

    if (!out)
        return 0;
    if (surface) {
        const uint32_t fmt = MEM32(surface + 0xC), size = MEM32(surface + 0x10);

        if (size) {
            width = (size & 0xFFF) + 1;
            height = ((size >> 12) & 0xFFF) + 1;
        } else {
            width = 1u << ((fmt >> 20) & 0xF);
            height = 1u << ((fmt >> 24) & 0xF);
        }
        format = (fmt >> 8) & 0xFF;
    }
    MEM32(out) = width;
    MEM32(out + 4) = height;
    MEM32(out + 8) = 60;
    MEM32(out + 12) = 0x40;
    MEM32(out + 16) = format;
    return 0;
}

/* ---- [fh-native] 2026-12-01 a texture's level as a surface: render to texture ----------------------------------
 * Texture_GetSurfaceLevel (0x00223FA0) and CubeTexture_GetCubeMapSurface (0x00224020) hand back a D3DSurface that
 * describes one level (and face) of a texture, the target RenderWare's camera rasters set (0x001CEEE0, 0x001D5AB1,
 * 0x001D60CE). The XDK works the level out (0x002269B0) and makes the surface (0x00223D80):
 *   +0x00 Common  0x01050001 (one reference, D3DCOMMON_TYPE_SURFACE)
 *   +0x04 Data    the texture's Data + the face's and level's offset, low 28 bits
 *   +0x08 Lock    0
 *   +0x0C Format  the texture's Format with the level's log2 width, height, depth in bits 20-23, 24-27, 28-31
 *   +0x10 Size    the texture's Size (0 for a swizzled texture; a linear one's own width, height, pitch)
 *   +0x14 Parent  the texture
 * A swizzled texture's levels follow each other, each (1 << (log2w + log2h + log2d)) * bits per pixel / 8 bytes
 * (DXT formats 0x0C, 0x0E, 0x0F: width and height at least 4, i.e. log2 at least 2); a cube's faces each hold all
 * its levels, each face rounded up to 128 bytes. A linear texture has one level: the surface is the texture's own
 * memory. The bits per pixel are the XDK's table at 0x0022E280 (byte & 0x3C), read from the game.
 * The XDK allocates a new surface each call and the caller Releases it; the port keeps no reference counts (Release
 * is a stand-in that does nothing), so one block per texture, face and level is kept and its words written again on
 * every call: no leak however often the game asks, and a texture made again at the same address gets fresh words. */
#define FORMAT_BITS_TABLE   0x0022E280u
#define SURFACE_BLOCKS      256

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);

static uint32_t level_surface(uint32_t texture, uint32_t face, uint32_t level)
{
    static struct { uint32_t texture, face, level, block; } kept[SURFACE_BLOCKS];
    static unsigned next;
    uint32_t fmt, size, data, out_format, block = 0;
    unsigned i;

    if (!texture)
        return 0;
    fmt = MEM32(texture + 0xC);
    size = MEM32(texture + 0x10);
    data = MEM32(texture + 4);
    out_format = fmt;
    if (!size) {
        const uint32_t code = (fmt >> 8) & 0xFF, bpp = MEM8(FORMAT_BITS_TABLE + code) & 0x3C;
        const uint32_t floor = (code == 0x0C || code == 0x0E || code == 0x0F) ? 2 : 0;
        uint32_t w = (fmt >> 20) & 0xF, h = (fmt >> 24) & 0xF, d = fmt >> 28, offset = 0;

        if (face) {                         /* every level of each earlier face, rounded to 128 bytes */
            uint32_t fw = w, fh = h, fd = d, face_bytes = 0;

            for (uint32_t n = (fmt >> 16) & 0xF; n; n--) {
                face_bytes += ((1u << ((fw > floor ? fw : floor) + (fh > floor ? fh : floor) + fd)) * bpp) >> 3;
                fw -= fw > 0, fh -= fh > 0, fd -= fd > 0;
            }
            offset += ((face_bytes + 0x7F) & ~0x7Fu) * face;
        }
        for (uint32_t n = level; n; n--) {
            offset += ((1u << ((w > floor ? w : floor) + (h > floor ? h : floor) + d)) * bpp) >> 3;
            w -= w > 0, h -= h > 0, d -= d > 0;
        }
        out_format = (((d << 4 | h) << 4 | w) << 20) | (fmt & 0xFFFFF);
        data = (data | 0x80000000u) + offset;
    }
    for (i = 0; i < SURFACE_BLOCKS; i++)
        if (kept[i].block && kept[i].texture == texture && kept[i].face == face && kept[i].level == level) {
            block = kept[i].block;
            break;
        }
    if (!block) {
        i = next++ % SURFACE_BLOCKS;
        if (!kept[i].block)
            kept[i].block = xbox_HeapAlloc(0x18, 16);
        kept[i].texture = texture;
        kept[i].face = face;
        kept[i].level = level;
        block = kept[i].block;
        if (!block)
            return 0;
    }
    MEM32(block) = 0x01050001u;
    MEM32(block + 4) = data & 0x0FFFFFFFu;
    MEM32(block + 8) = 0;
    MEM32(block + 0xC) = out_format;
    MEM32(block + 0x10) = size;
    MEM32(block + 0x14) = texture;
    return block;
}

/* 0x00223FA0 Texture_GetSurfaceLevel(texture, level) */
uint32_t fh_d3d_get_surface_level(uint32_t texture, uint32_t level)
{
    return level_surface(texture, 0, level);
}

/* 0x00224020 CubeTexture_GetCubeMapSurface(cube, face, level) */
uint32_t fh_d3d_get_cube_map_surface(uint32_t cube, uint32_t face, uint32_t level)
{
    return level_surface(cube, face, level);
}

/* [fh-native] 2026-12-01: the push buffer the game writes itself (Begin/EndPush), and resource Register.
 *
 * Read from the XBE's code (Europe v3 default.xbe):
 *   0x002252D0 (words): the device (0x002309C0, pointed at by 0x002309B8) keeps the next word at +0 and the end of
 *     room at +4. When next + 4 x words is under end + 0x200 it returns next; otherwise it makes room (0x00225180,
 *     as MakeSpace 0x002252C0) and returns the new next word.
 *   0x00224E00 BeginPush(count): 0x0022A300(0) on the device (sends the state the device keeps lazily), then
 *     0x002252D0(count + 1) by a tail jump. 0x00224E20 EndPush(next): the device's next word = next.
 *   The game's only callers outside Direct3D are RenderWare's: 0x001CF4EC and 0x001D5CEF (screen quads) and
 *     0x001D7C48, Im2D's RenderPrimitive (0x001D7990, in RenderWare's device table at 0x00331CA4). Under 0x2000 bytes
 *     of vertices, the last writes them into the push buffer: 0x17FC (begin) = the primitive (its table 0x00331C20),
 *     0x1818 (inline array, the same method for every word) = the vertices as the vertex format set just before
 *     (0x001CB200: 0x142, 24 bytes; 0x42, 16 bytes), 0x17FC = 0 (end). At 0x2000 bytes and over it draws the same
 *     vertices with the same primitive through a vertex buffer (0x001D7D0C), which the port draws.
 * Their stand-ins returned 0, so the writes went to guest address 0 and the small Im2D draws were never drawn.
 *
 * Here: 0x002252D0 hands out room in the port's push area (fh_push.c, as MakeSpace does), BeginPush too (the lazy state
 * is the port's own already), and EndPush sets the next word and draws what Im2D wrote: each begin/inline array/end
 * becomes the draw the large path makes, fh_d3d_draw_vertices_up(primitive, words x 4 / stride, the words, stride),
 * the stride from the vertex format now set. fh_push_read() passes over these words (it keeps only the constants).
 * [fh-native] 2026-12-08 every writer's draws are drawn, as the game wrote them: Im2D's and the two screen-quad
 * callers' (effects sweep F3). Read from their code (results/acct2-fh/audit/pushquads.txt): 0x001CF4EC writes a quad
 * list of 4 XYZRHW vertices (a camera clear by quad), 0x001D5CEF one of 4 XYZRHW + UV vertices (a screen blit), both
 * as this decodes them. Neither fired on levels 1 and 2_1 (runs quads2 and quadsw2, five caps, Linux and Wine: only
 * Im2D's at 0x001D7C4D, errors 0); the per-writer log names them when a level does. FH_PUSH_DRAW=im2d draws only
 * Im2D's, FH_PUSH_DRAW=0 none (comparison runs). The first PUSH_LOGGED draws of each writer are logged. */
#define PUSH_NEXT           0x002309C0u     /* the device's next word */
#define PUSH_END_OF_ROOM    0x002309C4u
#define PUSH_ROOM_OVER      0x200u          /* 0x002252D0 lets a writer go this far past the end of room */
#define IM2D_PUSH_RETURN    0x001D7C4Du     /* Im2D RenderPrimitive's BeginPush call returns here */
#define METHOD_BEGIN_END    0x17FCu
#define METHOD_INLINE_ARRAY 0x1818u
#define PUSH_LOGGED         4                /* a writer */
#define PUSH_WRITERS        4

static uint32_t begun_at, begun_from;

static int push_drawing(void)   /* 0 none, 1 Im2D's, 2 all */
{
    static int drawing = -1;

    if (drawing < 0) {
        const char *v = getenv("FH_PUSH_DRAW");

        drawing = !v || !v[0] ? 2 : strcmp(v, "0") == 0 ? 0 : strcmp(v, "im2d") == 0 || strcmp(v, "1") == 0 ? 1 : 2;
    }
    return drawing;
}

/* The bytes of one vertex of a fixed-function vertex format (D3DFVF), 0 when it isn't one (a program's handle). */
static uint32_t fvf_stride(uint32_t fvf)
{
    static const uint32_t position[8] = {0, 12, 16, 16, 20, 24, 28, 32};    /* XYZ, XYZRHW, XYZB1-XYZB5 */
    static const uint32_t texture[4] = {8, 12, 16, 4};                      /* 2, 3, 4 or 1 floats */
    uint32_t bytes;

    if ((fvf & 1u) || !((fvf >> 1) & 7u))
        return 0;
    bytes = position[(fvf >> 1) & 7u];
    bytes += (fvf & 0x010u) ? 12 : 0;   /* NORMAL */
    bytes += (fvf & 0x020u) ? 4 : 0;    /* PSIZE */
    bytes += (fvf & 0x040u) ? 4 : 0;    /* DIFFUSE */
    bytes += (fvf & 0x080u) ? 4 : 0;    /* SPECULAR */
    for (uint32_t t = 0; t < ((fvf >> 8) & 0xFu); t++)
        bytes += texture[(fvf >> (16 + 2 * t)) & 3u];
    return bytes;
}

static void draw_pushed(uint32_t at, uint32_t end, uint32_t from)
{
    static uint32_t writer[PUSH_WRITERS];
    static unsigned logged[PUSH_WRITERS];
    uint32_t primitive = 0, data = 0, words = 0;
    unsigned w = 0;

    while (w < PUSH_WRITERS - 1 && writer[w] && writer[w] != from)   /* the last slot takes any other writer */
        w++;
    writer[w] = writer[w] ? writer[w] : from;

    while (at + 4 <= end) {
        uint32_t head = MEM32(at), method = head & 0x1FFCu, count = (head >> 18) & 0x7FFu;

        if ((head & 3u) || (head & 0x20000000u))
            break;                          /* a jump, call or return: none of these writers make one */
        at += 4;
        if (method == METHOD_BEGIN_END && count == 1 && at + 4 <= end) {
            uint32_t value = MEM32(at), stride = fvf_stride(fh_d3d_state()->vertex_shader);

            if (value) {
                primitive = value;
            } else if (primitive && data && words) {
                if (stride && (words * 4) % stride == 0)
                    fh_d3d_draw_vertices_up(primitive, words * 4 / stride, data, stride);
                if (logged[w] < PUSH_LOGGED) {
                    logged[w]++;
                    fprintf(stderr, "[fh] push draw from 0x%08X: primitive %u, %u words, FVF 0x%08X, stride %u%s\n",
                            from, primitive, words, fh_d3d_state()->vertex_shader, stride,
                            stride && (words * 4) % stride == 0 ? "" : ": not a whole number of vertices, not drawn");
                }
                primitive = data = words = 0;
            }
        } else if (method == METHOD_INLINE_ARRAY) {
            data = at;
            words = count;
        }
        at += 4 * count;
    }
}

uint32_t fh_d3d_push_space(uint32_t words)
{
    uint32_t next = MEM32(PUSH_NEXT);

    if (!next || next + 4u * words >= MEM32(PUSH_END_OF_ROOM) + PUSH_ROOM_OVER)
        next = fh_push_make_space();
    return next;
}

uint32_t fh_d3d_begin_push(uint32_t count, uint32_t return_address)
{
    begun_at = fh_d3d_push_space(count + 1);
    begun_from = return_address;
    return begun_at;
}

uint32_t fh_d3d_end_push(uint32_t next_word)
{
    uint32_t at = begun_at;
    int drawing = push_drawing();

    MEM32(PUSH_NEXT) = next_word;
    begun_at = 0;
    if (at && next_word > at && next_word - at <= 0x10000u &&
        (drawing == 2 || (drawing == 1 && begun_from == IM2D_PUSH_RETURN)))
        draw_pushed(at, next_word, begun_from);
    return 0;
}

/* 0x00223CD0 D3DResource_Register(resource, base), read from its code: Data (+4) += base, kept to 28 bits unless
 * the resource's type ((Common >> 16) & 7) is 2 (a push buffer). Its caller is the game's resource loader at
 * 0x00182A62 (after it copies the data to memory of its own, 0x0022C3E0), which then asks the type (0x00223C40). */
uint32_t fh_d3d_resource_register(uint32_t resource, uint32_t base)
{
    uint32_t data = MEM32(resource + 4) + base;

    if ((MEM32(resource) & 0x70000u) != 0x20000u)
        data &= 0x0FFFFFFFu;
    MEM32(resource + 4) = data;
    return 0;
}
