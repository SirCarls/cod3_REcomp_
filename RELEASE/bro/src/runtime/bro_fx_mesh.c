/* [bro1-native1] 2026-12-08 B1 (proof/NATIVE-RENDER.md): an effect that draws a model (FxOp31, a projectile's shell
 * or rocket), drawn natively. Until now its only draw call, nglDrawMeshSection (0x00078890), was a stand-in that did
 * nothing, so the model never showed (seen on troina, 61 s into the Rp runs: one mesh moving about 7,000 units a
 * second).
 *
 * What the game does. FxOp31_Draw (0x000A66B0, an effect node's Render, called by ngl_quad_batch_render_effects with
 * the node's scene current) sets, once for the node:
 *   - nglSetTexture(stage 0, the effect's texture (node +0x80 -> +0x10), 2, 3);
 *   - alpha blend (source alpha, one minus source alpha, add), alpha test GREATER 0, cull none, fog off;
 *   - the vertex program of FxOp31_InitShaders (0x008BBDC0, 15 instructions) and its pixel program (0x008BBEB8:
 *     the texture times the vertex color).
 * Then, for each instance of the node (count +0x74, records at +0x70, stride +0x78: position at +0, alpha at +0x0C,
 * rotation at +0x10), it works out the instance's matrices and lights with its own code and hands 13 vertex program
 * constants to Direct3D at register 6 (D3DDevice_SetVertexShaderConstantNotInlineFast 0x003E7490, ecx 6, 0x34
 * dwords), turns depth writes on when the alpha is at least 0.4 (0x0083EC44) and off below it, and calls
 * nglDrawMeshSection(the effect's mesh +0x0C -> +4).
 *
 * The vertex program (decoded by tools/bro_decomp/nv2a_vsh.py --show 0x008BBDC0), Direct3D's register numbers:
 *   position:  clip = (v0 . c6, v0 . c7, v0 . c8, v0 . c9)      c6..c9: the instance's world times the scene's
 *                                                               matrix at scene +0x190, as columns
 *   lights:    r0 = max(0, (n . c10, n . c11, n . c12, n . c13)) four directional lights in the model's space
 *              color.rgb = (r0 . c14, r0 . c15, r0 . c16) + c17   their colors by channel, plus the ambient
 *              color.a = c18.w                                     the instance's alpha
 *   texture:   oT0 = v2.
 * (max takes c1.x, a constant NGL sets once to 0; it isn't in the 13 registers.)
 *
 * What this does: the game's own code still runs and still works out every number. These stand-ins keep the
 * constants and the texture it hands over, and at nglDrawMeshSection draw the section through the native effect
 * path (ngl_quad_batch, the same draws as the game's particles: alpha blended, depth tested, in the node's scene and
 * sort order). The triangle list comes from the section (ngl_mesh_section_triangles); each corner is read by
 * FxOp31's own vertex layout (nv2a_vsh.tsv, program 0x008BBDC0: v0 position float3 at 0, v1 normal NORMPACKED3 at 12,
 * v2 texture coordinates float2 at 16, 24 bytes; the same layout as cdSimple's), not by a material class: an
 * effect's model has no class in ngl_mesh.c's table, which gave it no normals and texture coordinates 0 (ln14's
 * "no normals read" line, 12-08). Each one is lit on the CPU with the
 * program's formula above and placed in the world. The quad batch takes the world position and applies the
 * scene's own view and projection: the world matrix is the constants' matrix times the inverse of the scene's
 * +0x190 matrix, which is exactly how FxOp31_Draw made it. Each triangle goes in as a quad with its last corner
 * doubled (the second triangle has no area).
 *
 * Not the same as the Xbox: the quad batch never writes depth, so an instance at alpha 0.4 or more doesn't hide
 * what is drawn after it in the same translucent list. A section drawn only by a prebuilt push buffer (+0x38) isn't
 * read; it is counted and said once.
 *
 * On by default (2026-12-08, coordinator 16:20, after runs n17 and bn1k17's at 5 caps on Linux and Wine);
 * BRO_NGL_MESHSECTION=0 turns it off: nothing drawn, as before.
 * No outside code; names from dev/bro-decomp/bro_sp/names.tsv. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "ngl_mesh.h"               /* ngl_mesh_section_triangles, NGL_CORNER_FLOATS */
#include "ngl_quad_batch.h"
#include "bro_native_rows.h"

#define NGL_CURRENT_SCENE       0x0090259Cu     /* ngl_curScene */
#define SCENE_FX_MATRIX         0x190u          /* the matrix FxOp31_Draw multiplies each instance's world by */
#define SECTION_PUSH_BUFFER     0x38u           /* nglDrawMeshSection: nonzero, drawn by a prebuilt push buffer */
#define FX_CONSTANT_FIRST       6u              /* the register FxOp31_Draw starts its constants at */
#define FX_CONSTANT_DWORDS      0x34u           /* and how many dwords: 13 registers */
#define FX_VERTEX_BYTES         24u             /* FxOp31's vertex: position, packed normal, u, v */
#define SECTION_VERTEX_COUNT    0x40u
#define SECTION_VERTEX_DATA     0x44u
#define SECTION_STRIDE          0x50u
#define QUAD_CORNER_BYTES       24u             /* position (3 floats), D3DCOLOR, u, v: FxOp53_DrawQuads's corner */

static int setting = -1;
static float constants[FX_CONSTANT_DWORDS];     /* c6..c18, as handed over */
static int have_constants;
static uint32_t texture;                        /* stage 0's, from nglSetTexture */
/* [waw-decomp/bro1-native1] 12-08 stale reads (proof/STALE-READS.md): FxOp31_Draw (0x000A66B0) sets the texture once
 * per node (nglSetTexture at 0x000A66D6, before its instance loop) and the constants once per instance, right before
 * that instance's nglDrawMeshSection (0x000A6DC9, 0x000A6DD5). So the texture stays bound for the node's instances, as
 * the NV2A's stage 0 did, and the constants are used up by the one draw that follows them, drawn or not: a draw never
 * takes an earlier instance's or an earlier frame's. */
static void forget_handed_over(void)
{
    have_constants = 0;
}
static unsigned long draws, triangles, skipped_push_buffer, skipped_no_constants, skipped_unread, skipped_room;

static int mesh_section_on(void)
{
    if (setting < 0) {
        const char *value = getenv("BRO_NGL_MESHSECTION");
        setting = !(value && value[0] == '0');
        fprintf(stderr, "[fxmesh] the effects' models (FxOp31, nglDrawMeshSection): %s (BRO_NGL_MESHSECTION)\n",
                setting ? "drawn natively" : "not drawn");
    }
    return setting;
}

/* D3DDevice_SetVertexShaderConstantNotInlineFast(register in ecx, data in edx, dword count on the stack). Every
 * effect op calls it; only FxOp31's call (register 6, 0x34 dwords) is kept. */
uint32_t bro_fx_mesh_vs_constants(uint32_t first_register, uint32_t data, uint32_t dwords)
{
    if (first_register == FX_CONSTANT_FIRST && dwords == FX_CONSTANT_DWORDS && data && mesh_section_on()) {
        for (uint32_t i = 0; i < FX_CONSTANT_DWORDS; i++)
            constants[i] = MEMF(data + 4u * i);
        have_constants = 1;
    }
    return 0;
}

/* nglSetTexture(stage, texture, filter, address mode): FxOp31_Draw's call is the only one left in play. */
uint32_t bro_fx_mesh_set_texture(uint32_t stage, uint32_t nGL_texture)
{
    if (stage == 0) {
        texture = nGL_texture;
    }
    return 0;
}

/* m = the inverse of a (row-major 4x4), by Gauss-Jordan with partial pivoting in double. 0 when a is singular. */
static int invert(const double a[16], double m[16])
{
    double t[4][8];

    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 8; c++)
            t[r][c] = c < 4 ? a[4 * r + c] : (c - 4 == r);
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int r = c + 1; r < 4; r++)
            if (fabs(t[r][c]) > fabs(t[p][c]))
                p = r;
        if (fabs(t[p][c]) < 1e-12)
            return 0;
        if (p != c)
            for (int k = 0; k < 8; k++) {
                double s = t[c][k];
                t[c][k] = t[p][k];
                t[p][k] = s;
            }
        double d = t[c][c];
        for (int k = 0; k < 8; k++)
            t[c][k] /= d;
        for (int r = 0; r < 4; r++)
            if (r != c && t[r][c] != 0.0) {
                double f = t[r][c];
                for (int k = 0; k < 8; k++)
                    t[r][k] -= f * t[c][k];
            }
    }
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            m[4 * r + c] = t[r][4 + c];
    return 1;
}

static uint32_t channel(float x)
{
    if (!(x > 0.0f))
        return 0;
    if (x >= 1.0f)
        return 255;
    return (uint32_t)(x * 255.0f + 0.5f);
}

/* nglDrawMeshSection(section). */
uint32_t bro_fx_mesh_draw_section(uint32_t section)
{
    struct ngl_section_triangles t;
    double product[16], scene[16], inverse[16], world[16];
    uint32_t scene_address = MEM32(NGL_CURRENT_SCENE);
    const float *c = constants;

    uint32_t data = section ? MEM32(section + SECTION_VERTEX_DATA) : 0;
    uint32_t stride = section ? MEM32(section + SECTION_STRIDE) : 0;
    uint32_t vertices = section ? MEM32(section + SECTION_VERTEX_COUNT) : 0;

    if (!mesh_section_on() || !section) {
        forget_handed_over();
        return 0;
    }
    if (!have_constants || !scene_address) {
        if (!skipped_no_constants++)
            fprintf(stderr, "[fxmesh] a section drawn without FxOp31's constants or a scene: not drawn\n");
        forget_handed_over();
        return 0;
    }
    if (MEM32(section + SECTION_PUSH_BUFFER)) {
        if (!skipped_push_buffer++)
            fprintf(stderr, "[fxmesh] section 0x%08X is drawn by a prebuilt push buffer: not drawn\n", section);
        forget_handed_over();
        return 0;
    }
    if (stride < FX_VERTEX_BYTES || stride > 256u || !data || !vertices) {
        if (!skipped_unread++)
            fprintf(stderr, "[fxmesh] section 0x%08X: stride %u is not FxOp31's layout; not drawn\n", section, stride);
        forget_handed_over();
        return 0;
    }
    /* The constants' matrix, rows from columns: c6..c9 are its columns (clip.x = v0 . c6). */
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++)
            product[4 * r + col] = c[4 * col + r];
    for (int i = 0; i < 16; i++)
        scene[i] = MEMF(scene_address + SCENE_FX_MATRIX + 4u * (uint32_t)i);
    if (!invert(scene, inverse)) {
        forget_handed_over();
        return 0;
    }
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++) {
            double s = 0.0;
            for (int k = 0; k < 4; k++)
                s += product[4 * r + k] * inverse[4 * k + col];
            world[4 * r + col] = s;
        }
    if (ngl_mesh_section_triangles(section, &t) != NGL_SECTION_OK) {
        if (!skipped_unread++)
            fprintf(stderr, "[fxmesh] section 0x%08X: its vertices couldn't be read; not drawn\n", section);
        forget_handed_over();
        return 0;
    }
    uint32_t count = t.index_count / 3u;
    uint32_t quads = count ? ngl_quad_batch_reserve(count) : 0;

    if (count && !quads) {
        if (!skipped_room++)
            fprintf(stderr, "[fxmesh] no room in the frame's effect batch for %u triangles\n", count);
    }
    if (quads) {
        ngl_quad_batch_set_material(texture, NGL_QUAD_BLEND_ALPHA, 0u, 0u);   /* fog off: FxOp31_Draw turns it off */
        for (uint32_t tri = 0; tri < count; tri++)
            for (uint32_t k = 0; k < 4; k++) {
                uint32_t index = t.indices[3u * tri + (k < 3 ? k : 2u)];
                uint32_t at = data + (index < vertices ? index : 0u) * stride;
                uint32_t packed = MEM32(at + 12u);
                float v[5] = { MEMF(at), MEMF(at + 4u), MEMF(at + 8u), MEMF(at + 16u), MEMF(at + 20u) };
                float n[3] = {      /* NORMPACKED3: x and y signed 11 bits, z signed 10 bits (v1) */
                    (float)((int32_t)(packed << 21) >> 21) / 1023.0f,
                    (float)((int32_t)(packed << 10) >> 21) / 1023.0f,
                    (float)((int32_t)packed >> 22) / 511.0f,
                };
                uint32_t out = quads + (4u * tri + k) * QUAD_CORNER_BYTES;
                float lit[4], rgb[3];

                for (int l = 0; l < 4; l++) {
                    float d = n[0] * c[16 + 4 * l] + n[1] * c[17 + 4 * l] + n[2] * c[18 + 4 * l];
                    lit[l] = d > 0.0f ? d : 0.0f;
                }
                for (int ch = 0; ch < 3; ch++)
                    rgb[ch] = lit[0] * c[32 + 4 * ch] + lit[1] * c[33 + 4 * ch] + lit[2] * c[34 + 4 * ch] +
                              lit[3] * c[35 + 4 * ch] + c[44 + ch];
                for (int axis = 0; axis < 3; axis++)
                    MEMF(out + 4u * (uint32_t)axis) =
                        (float)(v[0] * world[axis] + v[1] * world[4 + axis] + v[2] * world[8 + axis] +
                                world[12 + axis]);
                MEM32(out + 12u) = channel(c[51]) << 24 | channel(rgb[0]) << 16 | channel(rgb[1]) << 8 |
                                   channel(rgb[2]);
                MEMF(out + 16u) = v[3];
                MEMF(out + 20u) = v[4];
            }
        ngl_quad_batch_draw();
        draws++;
        triangles += count;
        if (draws == 1)
            fprintf(stderr, "[fxmesh] first model drawn: section 0x%08X, %u triangles, texture 0x%08X, alpha %.2f, "
                    "stride %u, first corner uv %g %g\n", section, count, texture, c[51], stride,
                    MEMF(data + 16u), MEMF(data + 20u));
    }
    ngl_mesh_free_triangles(&t);
    forget_handed_over();   /* each instance hands over its own */
    return 0;
}
