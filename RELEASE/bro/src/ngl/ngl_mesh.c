/* [acct2-bro] Big Red One port: NGL's meshes, as the game hands them to nglListAddMesh (0x00068850).
 *
 * The nglListAddMesh stand-in hands each call here (ngl_log.c). Each mesh is kept for the frame with its world matrix
 * and the current scene's view and projection; at the end of the frame ngl_present.c draws them through ngl_vk, each
 * section's triangles made once (ngl_mesh_section_triangles). For now a section is drawn with its base texture and one
 * fixed light: its corners' positions (the first 3 floats of each vertex), the base texture's coordinates and its
 * index list; the rest of its material and its vertex shader come later.
 *
 * Layouts, from nglListAddMesh, nglParseMesh (0x00067950), nglCreateVertexBufferPhysical (0x000668D0),
 * nglDrawMeshSection (0x00078890) and nglRelocateMeshSection (0x0007A450):
 *
 *   mesh     +0x08 section count, +0x0C sections (8 bytes each, the section at +4), +0x18 LOD table (nonzero:
 *            nglSelectMeshLod picks the mesh), +0x20/+0x24/+0x28 bounding-sphere centre, +0x30 radius
 *   section  +0x04 material, +0x28 D3D primitive type, +0x2C index count (0: not indexed), +0x30 16-bit indices,
 *            +0x34/+0x38 a prebuilt push buffer (when +0x38 is set it is run instead), +0x40 vertex count,
 *            +0x44 the vertex data (nglParseMesh relocates it; +0x48 its size in bytes, +0x4C the Direct3D vertex
 *            buffer made over it), +0x50 the stride, +0x5C relocated (a pointer to a pointer)
 *   material +0x04 its type, whose first word is a vtable: Register, GetName, AddToList (called by nglListAddMesh as
 *            (record, section, material) to put the section in the frame's lists), LoadTextures, ReleaseTextures,
 *            Relocate. +0x18 the base texture's name and +0x1C the texture (every class's LoadTextures:
 *            nglMaterial_LoadTexture 0x0004E710, nglMaterial_LoadBaseAndOptional 0x0004C6E0 for cdWorld,
 *            cdWorldBlend_LoadTextures 0x00052730), then the class's other textures.
 *   vertex   per material class, from each class's vertex programs (out/ngl_spec/nv2a_vsh.tsv): the position is
 *            3 floats at 0, and the base texture's coordinates 2 floats at 12 (cdWorld, cdWorldBlend, cdSky,
 *            cdDecal, ...) or 16 (cdSimple, cdChar, cdGun, ...); cdWorld's lightmap coordinates at 20, and a
 *            D3DCOLOR in the vertex-lit classes. See classes below.
 *   scene    (ngl_curScene, 0x0090259C) +0x150 the view matrix (3x4, rows of 4 floats; nglGetMatrix kind 2),
 *            +0x110 the projection (4x4; kind 1), +0x190 kind 3, which nglListAddMesh multiplies the mesh's by.
 *            They are made lazily: a change to the camera or perspective sets +0x3B8, and nglListAddMesh and
 *            nglGetMatrix call nglUpdateScene(0) (0x0005FC90) first when it is set. So does the stand-in here
 *            (in run 59 the projection and +0x190 were still zero when the meshes came).
 *            +0x110 is the NV2A's projection, the viewport already in it (nglUpdateScene makes it from the matrices
 *            at +0x10, +0x50 and +0x90): x/w and y/w come out in screen pixels, y down, and z/w in 0..2^24, a
 *            24-bit depth buffer's (run 60: | 477.8 0 0 0 | 0 -454.4 0 0 | 384 128 1.679e7 1 | 0 0 -1.007e8 0 |
 *            with near 6 and far 8192). screen_to_clip takes it back to Direct3D's clip space for ngl_vk.
 *
 * Skinning (cdChar), from cdChar_Draw (0x0004BD00) and nglSetSkinningConstants (0x00076620): nglListAddMesh copies
 * its 48-byte params into the frame's record; params[0] is the flags and params[2] the bone matrices (4x4, 64 bytes
 * each). A section names the bones its vertices use: +0x08 the count, +0x0C a list of 16-bit bone numbers. Each one
 * becomes three vertex-shader constants (the matrix's columns): flags 0x04 bind (mesh +0x14, 64 bytes a bone) x bone x
 * the world's inverse; else 0x08 bind x bone; else 0x10 the bone alone; else none (identity). A cdChar vertex (32
 * bytes) holds four bone slots and four weights as bytes at +24 and +28 (the program scales the slot by 765 = 255 x 3,
 * one slot per byte value). Here that is done on the CPU for each draw (ngl_mesh_skinned_corners).
 * The bind matrices' last column is not (0, 0, 0, 1) but a copy of the third, so they are read as affine (the game's
 * multiply never looks at it); taken as a full 4x4 it adds the bone's translation into the rotation rows and the
 * characters explode (runs 62 and 63). Checked by hand in run 64: model vertex x bind lands within a unit of its
 * bone, and x bone puts it back near where it started, in the new pose.
 *
 * BRO_MESH_CENSUS=1 also reports the first meshes, their sections and matrices, and every material type behind them.
 * Each line can be read against the export: vtable entries are guest function addresses (functions.tsv names them). */
#include <math.h>
#include <stdarg.h>                 /* [acct2-bro] 2026-11-28 bro1128 caps: ngl_cap_reached */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_settings.h"         /* [waw-decomp/bro1] 2026-11-30 display.mesh_lod */
#include "xbox_memory_layout.h"     /* MEM32 */
#include "ngl_mesh.h"
#include "ngl_frame_clock.h"     /* [waw-decomp/bro1] 2026-12-01 C5 ngl_frame_clock_shader_seconds */
#include "ngl_scene.h"         /* ngl_call_game */
#include "ngl_texture_load.h"  /* ngl_texture_lookup */
#include "bro_viewstate.h"     /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */
int bro_server_step_skeleton_state(uint32_t bone_ptr);     /* [waw-decomp/bro1] 2026-11-30 bro_server_step.c */

#define NGL_CUR_SCENE       0x0090259Cu
#define SCENE_VIEW          0x150u
#define SCENE_PROJECTION    0x110u
#define SCENE_DIRTY         0x3B8u      /* a byte: the matrices need making */
#define SCENE_FOG           0x388u      /* nglSetFog: start, end, amount before the start, amount at the end (floats) */
#define SCENE_FOG_COLOR     0x3A0u      /* nglSetFogColor: red, green, blue (floats, 0..1), then 1 */
#define NGL_UPDATE_SCENE    0x0005FC90u /* nglUpdateScene, the game's own */
#define NGL_LIGHT_SET       0x00902E44u /* the current light set (nglCreateLightSet makes one and makes it current) */
#define NGL_FRAME_LIGHT_SET 0x00902E40u /* [waw-decomp/bro1] 12-01 the frame's own (ngl_scene_begin_frame keeps it) */
#define SCENE_LIGHT_SET     0x314u      /* the scene's own, for a mesh with none (nglSelectMeshLightSet) */
#define SCENE_ASPECT_FOV    0x3BCu      /* aspect, field of view, near, far (floats) */
#define CDWORLD_REGISTER    0x000531C0u /* cdWorld's Register function (classes below) */

static float world_fov;     /* [acct2-bro] 2026-11-08 ngl_mesh_world_fov: the world's scene's field of view */
static uint32_t world_lists;    /* [acct2-bro] 2026-11-08 ngl_mesh_world_lists */

/* [waw-decomp/bro1] 2026-12-01 P9 (bro_viewstate.h, BRO_VIEWSTATE_CHECK=1): this file's program-wide slots that hold
 * one scene's value (world_fov, the shadow projector, the current light set taken as a fallback) and the per-draw
 * snapshots of a scene taken when a mesh is added (camera, fog, light set), which the Xbox reads when it renders. */
static struct bro_viewstate_slot vs_world_fov = { .name = "world_fov (ngl_mesh.c)" };
static struct bro_viewstate_slot vs_projector = { .name = "shadow projector (ngl_mesh.c)" };
static struct bro_viewstate_slot vs_light_fallback = { .name = "current light set (ngl_mesh.c read_lights)" };
static struct bro_viewstate_slot vs_camera = { .name = "scene camera at add vs render (ngl_mesh.c)" };
static struct bro_viewstate_slot vs_fog = { .name = "scene fog at add vs render (ngl_mesh.c)" };
static struct bro_viewstate_slot vs_scene_lights = { .name = "scene light set at add vs render (ngl_mesh.c)" };
static uint32_t projector_record;   /* the record the projector rows came from (P9 check only) */

float ngl_mesh_world_fov(void)
{
    return world_fov;
}

uint32_t ngl_mesh_world_lists(void)
{
    return world_lists;
}
#define TEXTURE_FRAME_PARAM 0x00902918u /* the texture-frame param's number among a draw's params */
#define LIGHT_SET_PARAM     0x00902914u /* the light-set param's number (nglSelectMeshLightSet 0x0006FE00) */
#define DECAL_BIAS_PARAM    0x0090291Cu /* [waw-decomp/bro1] the decal depth bias param's number (ShaderPCUV_Draw) */
#define UV_ANIM_PARAM       0x00902908u /* [waw-decomp/bro1] 2026-12-07 B2: the UV-anim param's number (cdSimpleUVAnim_GetUVParams 0x4D560) */
#define UV_ANIM_DEFAULT     0x007B5B80u /* [waw-decomp/bro1] 2026-12-07 B2: its 16 bytes for a draw without the param */
#define UV_ANIM_ROW         0x30u       /* [waw-decomp/bro1] 2026-12-07 B2: the param points at a 4 x 4; GetUVParams copies row 3 */
#define CDSIMPLEUVANIM_REGISTER 0x0004D400u /* [waw-decomp/bro1] 2026-12-07 B2 */
static void uv_anim_param(uint32_t block, float shift[2]);    /* [waw-decomp/bro1] 2026-12-07 B2 */
#define DEFAULT_PARAMS      0x009028F8u /* the param block nglListAddMesh keeps for a draw given none */
#define PARAMS_SCALE        0x02u       /* nglMeshParams flag: scale the matrix's rows by +0x10/+0x14/+0x18 */
#define PARAMS_SCALE_XYZ    0x10u       /* (nglScaleMeshMatrix 0x00068680) */
#define SCENE_TIME          0x3CCu      /* a float: the scene's own time (nglSetSceneTime 0x0005E550), 0 for none */
#define NGL_FRAME_VBLANK    0x009028E8u /* the vblank count when the frame began (nglBeginFrame; ngl_frame_clock.c) */
#define SCENE_TEXTURE_FRAME 0x3D4u      /* the frame nglBeginSceneRender (0x00073ED0) would set (scene_texture_frame) */
#define TEXTURE_FRAME_RATE  0x008A2978u
#define LIGHT_SET_AMBIENT   0x60u       /* nglSetAmbientColor: red, green, blue, 1 (floats) */
#define LIGHT_NEXT_SLOTS    8           /* a light set: 8 lists (light groups) at +0x00.., ended by the set itself */
#define LIGHT_KIND          0x28u       /* a light: +4*group the next in that group, +0x28 0 point / 1 directional, */
#define LIGHT_DATA          0x2Cu       /* +0x2C its data: direction or position (4 floats), color (4), near, far */
#define MESH_LIGHT_GROUP    7u          /* a mesh's byte: its light group + 1 (0: no lights) */
#define MESH_CENTER         0x20u
#define MESH_RADIUS         0x30u

#define MAX_DRAWS           4096        /* meshes kept a frame at first: the room doubles when a frame needs more */
#define MAX_SECTION_CORNERS 65536u      /* 16-bit indices */
#define FAR_AWAY            1.0e6f      /* a corner further out than this isn't a float position */

#define MAX_MESHES_SHOWN    40
#define CDCHAR_REGISTER     0x0004BC40u /* cdChar_Register: the skinned class */
#define CDCHAR_STRIDE       32u
/* The water classes, whose vertices are 2 floats of position (their vertex programs make the height and the texture
 * coordinates): cdRiver (run 66) and, by its place just after it and the levels it shows on (Omaha, Gela; none on
 * inland Troina, run 107), cdOcean. Read as 3 floats they came out as big flat shapes across Gela's sky. Both are drawn
 * by cdOcean_Draw (0x000505C0) with the same constants (run 129: cdRiver_AddToList, 0x0004E810, pushes a node whose
 * vtable, 0x007B661C, starts with it): see ngl_mesh_ocean_corners. */
#define CDRIVER_REGISTER    0x0004E8A0u
#define CDSKY_REGISTER      0x00054A20u
#define TEXTURE_FORMAT      0x08u       /* an nglTexture's format (nglLoadDDS's numbers; ngl_texture_load.c) */
#define CDOCEAN_REGISTER    0x0004F2A0u
#define SHADER_PCUV_REGISTER 0x00047230u  /* its draw picks an animated texture's frame (nglSetTextureAnimFrame) */
#define CDWATER_REGISTER    0x00051100u /* its draw, like cdOcean's, shows the scene's frame */
#define SKIN_FLAGS          (0x04u | 0x08u | 0x10u)
#define MAX_BONES           64u
#define MAX_SKINS_SHOWN     4
#define MAX_TYPES           64

/* Direct3D's primitive types (the Xbox's numbering) */
enum { PRIM_TRIANGLE_LIST = 5, PRIM_TRIANGLE_STRIP = 6, PRIM_TRIANGLE_FAN = 7, PRIM_QUAD_LIST = 8 };

/* [waw-decomp/bro1] 2026-12-01 the frame's meshes: the room starts at MAX_DRAWS and doubles when a frame needs more,
 * so no mesh is ever dropped by its place in the order (the gun and hands came last and went first); a refused
 * allocation is the only drop, counted and logged at once. The peak a frame is logged every 600 frames. */
static struct ngl_mesh_draw *draws;
static unsigned draw_count, draw_room, draw_peak;
static unsigned long frames, dropped;
static unsigned long skin_draws, skin_odd, skin_world_odd, skin_world_odd_shadow;  /* BRO_SKIN_WATCH (watch_skin) */
static int skin_watch_on(void);

static int census = -1;
static uint32_t meshes_seen[MAX_MESHES_SHOWN];
static int meshes_shown;
static uint32_t types[MAX_TYPES];
static unsigned long type_sections[MAX_TYPES];
static int type_count;
static unsigned long calls;

static int census_on(void)
{
    if (census < 0) {
        const char *v = getenv("BRO_MESH_CENSUS");
        census = v && *v && *v != '0';
    }
    return census;
}

/* Guest memory is the low 64 MB (and the contiguous window at 0x80000000); anything else isn't read. */
static int readable(uint32_t address)
{
    return (address >= 0x10000u && address < 0x04000000u) || (address >= 0x80000000u && address < 0x84000000u);
}

static uint32_t word(uint32_t address)
{
    return readable(address) ? MEM32(address) : 0;
}

static float real(uint32_t address)
{
    uint32_t bits = word(address);
    float f;

    memcpy(&f, &bits, sizeof f);
    return f;
}

/* ---- the census ------------------------------------------------------------------------------------------- */

static void note_type(uint32_t type)
{
    int i;

    for (i = 0; i < type_count && types[i] != type; i++)
        ;
    if (i == type_count) {
        uint32_t vtable = word(type);

        if (type_count == MAX_TYPES)
            return;
        types[type_count++] = type;
        fprintf(stderr, "[mesh] material type 0x%08X vtable 0x%08X:", type, vtable);
        for (int e = 0; e < 8; e++)
            fprintf(stderr, " %08X", word(vtable + 4u * (uint32_t)e));
        fprintf(stderr, "\n");
    }
    type_sections[i]++;
}

static void show_mesh(uint32_t mesh)
{
    uint32_t sections = word(mesh + 0x08), table = word(mesh + 0x0C);

    fprintf(stderr, "[mesh] mesh 0x%08X: %u sections at 0x%08X, lod 0x%08X, sphere %g %g %g r %g\n", mesh,
            sections, table, word(mesh + 0x18), real(mesh + 0x20), real(mesh + 0x24), real(mesh + 0x28),
            real(mesh + 0x30));
    for (uint32_t i = 0; i < sections && i < 8; i++) {
        uint32_t section = word(table + 4 + i * 8), material = word(section + 0x04);
        uint32_t data = word(section + 0x44);

        fprintf(stderr, "[mesh]   section %u 0x%08X: material 0x%08X type 0x%08X; prim %u, %u indices at 0x%08X, "
                "push buffer 0x%08X/0x%08X, %u vertices at 0x%08X (%u bytes) stride %u\n",
                i, section, material, word(material + 0x04), word(section + 0x28), word(section + 0x2C),
                word(section + 0x30), word(section + 0x34), word(section + 0x38), word(section + 0x40), data,
                word(section + 0x48), word(section + 0x50));
        if (data) {
            fprintf(stderr, "[mesh]     first vertex:");
            for (uint32_t w = 0; w < 12 && w * 4 < word(section + 0x50); w++)
                fprintf(stderr, " %08X", word(data + w * 4));
            fprintf(stderr, "  (as floats %g %g %g)\n", real(data), real(data + 4), real(data + 8));
        }
    }
}

static void show_floats(const char *what, uint32_t address, int count)
{
    fprintf(stderr, "[mesh]   %s at 0x%08X:", what, address);
    for (int i = 0; i < count; i++)
        fprintf(stderr, "%s%g", i % 4 ? " " : " | ", real(address + 4u * (uint32_t)i));
    fprintf(stderr, "\n");
}

/* The matrices a mesh is drawn with: its own (nglListAddMesh's second argument) and the current scene's, as
 * nglGetMatrix hands them out, and the scene's aspect, field of view, near and far (+0x3BC). */
static void show_matrices(uint32_t matrix)
{
    uint32_t scene = word(NGL_CUR_SCENE);

    show_floats("world", matrix, 16);
    fprintf(stderr, "[mesh]   scene 0x%08X\n", scene);
    if (!scene)
        return;
    show_floats("view (+0x150)", scene + SCENE_VIEW, 16);
    show_floats("projection (+0x110)", scene + SCENE_PROJECTION, 16);
    show_floats("+0x190", scene + 0x190, 16);
    show_floats("+0x10", scene + 0x10, 16);
    show_floats("+0x50", scene + 0x50, 16);
    show_floats("+0x90", scene + 0x90, 16);
    show_floats("viewport? (+0x338)", scene + 0x338, 8);
    show_floats("aspect, fov, near, far (+0x3BC)", scene + 0x3BC, 4);
}

static uint32_t section_class(uint32_t section);

/* A skinned draw's bones and its cdChar sections' bone lists and first vertices' slot and weight bytes. */
static void show_skin(uint32_t mesh, uint32_t params)
{
    uint32_t sections = word(mesh + 0x08), table = word(mesh + 0x0C);

    fprintf(stderr, "[mesh] skin: mesh 0x%08X, params", mesh);
    for (int i = 0; i < 12; i++)
        fprintf(stderr, " %08X", word(params + 4u * (uint32_t)i));
    fprintf(stderr, ", bind matrices (mesh +0x14) 0x%08X\n", word(mesh + 0x14));
    show_floats("bone 0", word(params + 8), 16);
    for (uint32_t i = 0; i < sections && i < 16; i++) {
        uint32_t section = word(table + 4 + i * 8), count = word(section + 0x08), list = word(section + 0x0C);
        uint32_t data = word(section + 0x44);

        if (section_class(section) != CDCHAR_REGISTER)
            continue;
        fprintf(stderr, "[mesh]   section 0x%08X: %u bones (", section, count);
        for (uint32_t b = 0; b < count && b < 12; b++)
            fprintf(stderr, " %u", (word(list + (b & ~1u) * 2) >> ((b & 1u) * 16)) & 0xFFFFu);
        fprintf(stderr, " ), stride %u, first vertices' bytes +24 / +28:", word(section + 0x50));
        for (uint32_t v = 0; v < 6; v++)
            fprintf(stderr, " %08X/%08X", word(data + v * CDCHAR_STRIDE + 24), word(data + v * CDCHAR_STRIDE + 28));
        fprintf(stderr, "\n");
        /* vertex 0's position and, for each slot it uses, its bone's and bind matrix's rows */
        fprintf(stderr, "[mesh]   vertex 0 at (%g, %g, %g)\n", real(data), real(data + 4), real(data + 8));
        for (int k = 0; k < 4; k++) {
            uint32_t slot = (word(data + 24) >> (8 * k)) & 255u, weight = (word(data + 28) >> (8 * k)) & 255u;
            uint32_t number = slot < count ? (word(list + (slot & ~1u) * 2) >> ((slot & 1u) * 16)) & 0xFFFFu : 0;
            char what[64];

            if (!weight || slot >= count)
                continue;
            fprintf(stderr, "[mesh]   slot %u (weight %u): bone %u\n", slot, weight, number);
            snprintf(what, sizeof what, "bone %u", number);
            show_floats(what, word(params + 8) + number * 64u, 16);
            snprintf(what, sizeof what, "bind %u", number);
            show_floats(what, word(mesh + 0x14) + number * 64u, 16);
        }
    }
    for (uint32_t b = 0; b < 8; b++) {
        char what[64];

        snprintf(what, sizeof what, "bone %u's row 3, then bind %u's", b, b);
        show_floats(what, word(params + 8) + b * 64u + 48u, 4);
        show_floats(what, word(mesh + 0x14) + b * 64u + 48u, 4);
    }
}

/* The params of the first meshes drawn with an animated texture list (characters' uniform variants), and NGL's
 * index of the texture-frame param (nglSetTextureAnimFrame reads it), to see where a draw's frame comes from. */
static void show_variant(uint32_t mesh, uint32_t params)
{
    static uint32_t shown[8];
    static int shown_count;
    uint32_t sections = word(mesh + 0x08), table = word(mesh + 0x0C), frames = 0, texture = 0;

    if (shown_count == 8 || !params)
        return;
    for (uint32_t i = 0; i < sections && i < 64 && !frames; i++) {
        texture = ngl_mesh_section_texture(word(table + 4 + i * 8));
        frames = texture ? ngl_texture_frame_count(texture) : 0;
    }
    if (!frames)
        return;
    for (int i = 0; i < shown_count; i++)
        if (shown[i] == mesh)
            return;
    shown[shown_count++] = mesh;
    fprintf(stderr, "[mesh] variant: mesh 0x%08X, texture 0x%08X (%u frames), frame param index %u, scene default "
            "%u; params", mesh, texture, frames, word(0x00902918u), word(word(NGL_CUR_SCENE) + 0x3D4));
    for (int i = 0; i < 12; i++)
        fprintf(stderr, " %08X", word(params + 4u * (uint32_t)i));
    fprintf(stderr, "\n");
}

static void count_census(uint32_t mesh, uint32_t matrix, uint32_t params, uint32_t out)
{
    static int raw_shown, matrices_shown, skins_shown;

    if (raw_shown < 4) {
        raw_shown++;
        fprintf(stderr, "[mesh] nglListAddMesh(0x%08X, 0x%08X, 0x%08X, 0x%08X)%s\n", mesh, matrix, params, out,
                readable(mesh) ? "" : "  (mesh outside the ranges read)");
    }
    if (!readable(mesh))
        return;
    if (skins_shown < MAX_SKINS_SHOWN && (word(params) & SKIN_FLAGS) && readable(word(params + 8))) {
        skins_shown++;
        show_skin(mesh, params);
    }
    if (matrices_shown < 3 && readable(matrix)) {
        matrices_shown++;
        show_matrices(matrix);
    }
    show_variant(mesh, params);
    calls++;
    {
        uint32_t sections = word(mesh + 0x08), table = word(mesh + 0x0C);

        for (uint32_t i = 0; i < sections && i < 64; i++) {
            uint32_t material = word(word(table + 4 + i * 8) + 0x04);

            if (material)
                note_type(word(material + 0x04));
        }
    }
    if (meshes_shown < MAX_MESHES_SHOWN) {
        for (int i = 0; i < meshes_shown; i++)
            if (meshes_seen[i] == mesh)
                return;
        meshes_seen[meshes_shown++] = mesh;
        fprintf(stderr, "[mesh] call %lu, params 0x%08X (flags 0x%08X)\n", calls, params, word(params));
        show_mesh(mesh);
    }
    if (calls % 20000 == 0) {
        fprintf(stderr, "[mesh] %lu meshes so far; sections by material type:", calls);
        for (int i = 0; i < type_count; i++)
            fprintf(stderr, " %08X x%lu", types[i], type_sections[i]);
        fprintf(stderr, "\n");
    }
}

/* ---- the frame's meshes ----------------------------------------------------------------------------------- */

/* A 4x4 matrix from guest memory; affine ones (the view) get their last column made (0, 0, 0, 1), as nglGetMatrix
 * hands them out. */
static void read_matrix(uint32_t address, int affine, float m[16])
{
    for (int i = 0; i < 16; i++)
        m[i] = real(address + 4u * (uint32_t)i);
    if (affine) {
        m[3] = m[7] = m[11] = 0.0f;
        m[15] = 1.0f;
    }
}

/* From the NV2A's screen space (the game's 640 x 480 pixels, y down; depth 0..2^24 - 1) to Direct3D's clip space
 * (x and y -1..1, y up; z 0..1), as a row-vector matrix: x' = x / 320 - w, y' = w - y / 240, z' = z / (2^24 - 1). */
static const float screen_to_clip[16] = {
    1.0f / 320.0f, 0.0f,           0.0f,                0.0f,
    0.0f,          -1.0f / 240.0f, 0.0f,                0.0f,
    0.0f,          0.0f,           1.0f / 16777215.0f,  0.0f,
    -1.0f,         1.0f,           0.0f,                1.0f,
};

/* out = a * b, Direct3D's row-vector matrices (16 floats, row by row) */
static void multiply(const float a[16], const float b[16], float out[16])
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            out[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c] + a[r * 4 + 1] * b[1 * 4 + c] +
                             a[r * 4 + 2] * b[2 * 4 + c] + a[r * 4 + 3] * b[3 * 4 + c];
}

static float read_float(uint32_t address)
{
    uint32_t bits = word(address);
    float f;

    memcpy(&f, &bits, sizeof f);
    return f;
}

static uint32_t unit_byte(float f)
{
    return f <= 0.0f ? 0u : f >= 1.0f ? 255u : (uint32_t)(f * 255.0f + 0.5f);
}

/* The scene's fog (nglSetFog, nglSetFogColor) into a draw, the way the classes' vertex programs get it: the amount
 * goes from the first value to the second between start and end. Logged when it changes (the first 20 times). */
/* [waw-decomp/bro1] 2026-12-01 a scene's fog as read_fog keeps it, without its log (the P9 check reads it too) */
static void fog_values(uint32_t scene, float f[7], float fog[3], uint32_t *fog_color)
{
    for (int i = 0; i < 4; i++)
        f[i] = read_float(scene + SCENE_FOG + 4u * (uint32_t)i);
    for (int i = 0; i < 3; i++)
        f[4 + i] = read_float(scene + SCENE_FOG_COLOR + 4u * (uint32_t)i);
    fog[0] = f[0];
    fog[1] = f[1];
    fog[2] = f[3];
    *fog_color = unit_byte(f[4]) | unit_byte(f[5]) << 8 | unit_byte(f[6]) << 16 | unit_byte(f[2]) << 24;
}

static void read_fog(uint32_t scene, struct ngl_mesh_draw *d)
{
    static float last[7];
    static int changes;
    float f[7];

    fog_values(scene, f, d->fog, &d->fog_color);
    if (memcmp(f, last, sizeof f) && changes < 20) {
        changes++;
        memcpy(last, f, sizeof f);
        fprintf(stderr, "[mesh] fog: start %g, end %g, amount %g to %g, color %g %g %g\n", f[0], f[1], f[2], f[3],
                f[4], f[5], f[6]);
    }
}

/* A draw's param n from its param block (a 64-bit mask, low word first, then a word for each param: param n at
 * +4 (n + 2)), when its bit is set. nglListAddMesh keeps the block its fourth argument points at (the first word
 * there), or DEFAULT_PARAMS for none, as the record's +0x8C; nglSetTextureAnimFrame and nglSelectMeshLightSet read it
 * from there. Run 119 read the mesh params (the third argument) instead. */
static uint32_t param_block(uint32_t out)
{
    return out && readable(out) ? word(out) : DEFAULT_PARAMS;
}

static int block_param(uint32_t block, uint32_t n, uint32_t *value)
{
    uint64_t mask;

    if (n >= 64 || !readable(block) || !readable(block + 4 * (n + 2)))
        return 0;
    mask = (uint64_t)word(block + 4) << 32 | word(block);
    if (!((mask >> n) & 1))
        return 0;
    *value = word(block + 4 * (n + 2));
    return 1;
}

/* The light set's light for a mesh, as nglSelectMeshLightSet (0x0006FE00) picks them and nglComputeObjectLights
 * (0x00070200) hands up to four to the vertex program: the draw's light-set param (the set the game made for it:
 * R_AddDObjSurfaces, R_AddStaticModel, cdSimpleInstance_AddListToScene), else the scene's (the set current when the
 * mesh was added if the scene has none); the lights of the mesh's light group (mesh byte +7, minus 1), directional
 * ones always and point ones whose range reaches the mesh's bounding sphere; and the set's ambient. Here the strongest
 * becomes the draw's first directional light (a point light: from it to the mesh's centre, dimmed linearly from near
 * to far) and the next three its extra lights (run 130: ngl_vk lights by four, as the game's vertex programs do; a
 * muzzle flash or a fire near a soldier lights him beside the sun); any more are added to the ambient at half their
 * color, as all but the strongest were until run 129. Lights that add nothing are skipped (run 131). */
/* This frame's shadow projector (read_lights keeps it; ngl_mesh_end_frame forgets it): its 4x3 matrix's rows. */
static float projector_rows[4][3];
static int projector_live;

int ngl_mesh_projector(float light_view_projection[16])
{
    if (!projector_live)
        return 0;
    /* the record takes a world position (row vector) to the texture's u and v (0 to 1, 0.5 at its centre) and a depth
     * (0 at the light, falling 0.002 a unit below it); clip x = 2u - 1, y = 1 - 2v (the texture's v runs down), z as
     * it is */
    for (int row = 0; row < 4; row++) {
        light_view_projection[4 * row + 0] = 2.0f * projector_rows[row][0];
        light_view_projection[4 * row + 1] = -2.0f * projector_rows[row][1];
        light_view_projection[4 * row + 2] = projector_rows[row][2];
        light_view_projection[4 * row + 3] = 0.0f;
    }
    light_view_projection[12] -= 1.0f;
    light_view_projection[13] += 1.0f;
    light_view_projection[15] = 1.0f;
    return 1;
}

static void read_lights(uint32_t scene, uint32_t mesh, uint32_t block, struct ngl_mesh_draw *d)
{
    uint32_t set = 0;
    float center[3], radius;
    float top_luminance[4], top_direction[4][3], top_color[4][3];  /* the strongest four, strongest first */
    int group, count = 0, top = 0;

    d->lit = 0;
    d->dyn_set = 0;                                 /* [waw-decomp/bro1] 2026-12-08 B3 */
    memset(d->ambient, 0, sizeof d->ambient);
    memset(d->light_direction, 0, sizeof d->light_direction);
    memset(d->light_color, 0, sizeof d->light_color);
    d->extra_light_count = 0;
    memset(d->extra_light_direction, 0, sizeof d->extra_light_direction);
    memset(d->extra_light_color, 0, sizeof d->extra_light_color);
    if (block_param(block, word(LIGHT_SET_PARAM), &set) && readable(set)) {
        static int shown;

        if (shown < 8) {
            shown++;
            fprintf(stderr, "[mesh] light set 0x%08X from the draw's params (mesh 0x%08X, group %u, ambient %g %g %g)\n",
                    set, mesh, word(mesh + 4) >> 24 & 0xFFu, read_float(set + LIGHT_SET_AMBIENT),
                    read_float(set + LIGHT_SET_AMBIENT + 4), read_float(set + LIGHT_SET_AMBIENT + 8));
        }
    } else {
        set = word(scene + SCENE_LIGHT_SET);
    }
    if (!set || !readable(set)) {
        set = word(NGL_LIGHT_SET);
        /* [waw-decomp/bro1] 2026-12-01 P9: the Xbox's nglSelectMeshLightSet (0x0006FE00) takes the draw's set or its
         * scene's (+0x314), never the current one; the current one is whichever set was made last (an instanced
         * prop's, a soldier's), so a draw that comes here is lit by another draw's lights */
        if (bro_viewstate_on() && set && set != word(NGL_FRAME_LIGHT_SET)) {
            char what[200];

            snprintf(what, sizeof what, "mesh 0x%08X (scene 0x%08X, +0x314 0x%08X) took the current light set "
                     "0x%08X, not the frame's 0x%08X: another draw's", mesh, scene, word(scene + SCENE_LIGHT_SET), set,
                     word(NGL_FRAME_LIGHT_SET));
            bro_viewstate_mismatch(&vs_light_fallback, what);
        }
    }
    if (!set || !readable(set))
        return;
    d->dyn_set = set;                               /* [waw-decomp/bro1] 2026-12-08 B3 */
    d->lit = 1;
    for (int i = 0; i < 3; i++)
        d->ambient[i] = read_float(set + LIGHT_SET_AMBIENT + 4u * (uint32_t)i);
    {
        /* Run 132: the light set's projectors (+0x30, nglLightSetAddProjector from nglAddShadowProjector 0x000704F0),
         * as cdWorld_Draw (0x00053440) reads the first: +0x2C its record, +0x88 the texture, +0xA0 / +0xA4 its centre's
         * x and y, the 4x3 matrix at +0x00 (rows +0x00, +0x10, +0x20, +0x30). */
        static int projector_shown;
        uint32_t node = word(set + 0x30);

        if (node && node != set + 0x30 && readable(node) && readable(word(node + 0x2C))) {
            uint32_t record = word(node + 0x2C);    /* run 133: kept for the frame (ngl_mesh_projector) */
            float before[4][3];
            const int was_live = projector_live;

            memcpy(before, projector_rows, sizeof before);
            for (uint32_t row = 0; row < 4; row++)
                for (uint32_t column = 0; column < 3; column++)
                    projector_rows[row][column] = read_float(record + 16u * row + 4u * column);
            projector_live = 1;
            /* [waw-decomp/bro1] 2026-12-01 P9: one slot for the frame; the last mesh with a projector sets it for
             * every shadowed draw. Two different ones in a frame (another record, or the record rewritten between two
             * adds) make the sun shadow hang on which mesh came last */
            if (bro_viewstate_on()) {
                if (was_live && (record != projector_record || memcmp(before, projector_rows, sizeof before))) {
                    char what[200];

                    snprintf(what, sizeof what, "record 0x%08X (light set 0x%08X, scene 0x%08X) after record 0x%08X "
                             "(scene 0x%08X)%s; the sun shadow takes the last", record, set, scene, projector_record,
                             vs_projector.view, record == projector_record ? ", rewritten between adds" : "");
                    bro_viewstate_mismatch(&vs_projector, what);
                }
                projector_record = record;
                bro_viewstate_write(&vs_projector, scene, BRO_PASS_ADD);
            }
        }
        if (projector_shown < 6 && node && node != set + 0x30 && readable(node)) {
            uint32_t record = word(node + 0x2C);

            projector_shown++;
            fprintf(stderr, "[mesh] light set 0x%08X has a projector: record 0x%08X", set, record);
            if (record && readable(record))
                fprintf(stderr, ", texture 0x%08X, centre %g %g, rows %g %g %g / %g %g %g / %g %g %g / %g %g %g",
                        word(record + 0x88), read_float(record + 0xA0), read_float(record + 0xA4),
                        read_float(record), read_float(record + 4), read_float(record + 8), read_float(record + 16),
                        read_float(record + 20), read_float(record + 24), read_float(record + 32),
                        read_float(record + 36), read_float(record + 40), read_float(record + 48),
                        read_float(record + 52), read_float(record + 56));
            fprintf(stderr, "\n");
        }
    }
    group = (int)(word(mesh + 4) >> 24 & 0xFFu) - 1;     /* the byte at +7 (the top of the little-endian word at +4) */
    if (group < 0 || group >= LIGHT_NEXT_SLOTS)
        return;
    for (int i = 0; i < 3; i++)                         /* the bounding sphere's centre, in the world (row vector) */
        center[i] = d->world[12 + i] + read_float(mesh + MESH_CENTER) * d->world[i] +
                    read_float(mesh + MESH_CENTER + 4) * d->world[4 + i] +
                    read_float(mesh + MESH_CENTER + 8) * d->world[8 + i];
    radius = read_float(mesh + MESH_RADIUS);
    for (uint32_t light = word(set + 4u * (uint32_t)group); light && light != set && readable(light) && count < 64;
         light = word(light + 4u * (uint32_t)group), count++) {
        uint32_t kind = word(light + LIGHT_KIND), data = word(light + LIGHT_DATA);
        float direction[3], color[3], strength = 1.0f, luminance;

        if (!data || !readable(data) || kind > 1)
            continue;
        for (int i = 0; i < 3; i++) {
            direction[i] = read_float(data + 4u * (uint32_t)i);
            color[i] = read_float(data + 16u + 4u * (uint32_t)i);
        }
        if (kind == 0) {                                /* a point light: data +0 its position, +32 near, +36 far */
            float near_range = read_float(data + 32), far_range = read_float(data + 36), length = 0.0f;

            for (int i = 0; i < 3; i++) {
                direction[i] = center[i] - direction[i];
                length += direction[i] * direction[i];
            }
            length = sqrtf(length);
            if (length > far_range + radius)
                continue;
            if (length > 0.0f)
                for (int i = 0; i < 3; i++)
                    direction[i] /= length;
            strength = far_range > near_range ? (far_range - length) / (far_range - near_range) : 1.0f;
            strength = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
        }
        /* A light that adds nothing here (black, or a point light at its far edge) takes no slot (run 131); a dark
         * light (negative color) still counts, since the vertex program adds it like any other. */
        if (strength == 0.0f || (color[0] == 0.0f && color[1] == 0.0f && color[2] == 0.0f))
            continue;
        luminance = strength * (0.3f * color[0] + 0.59f * color[1] + 0.11f * color[2]);
        {
            int slot = top;

            while (slot > 0 && top_luminance[slot - 1] < luminance)
                slot--;
            if (slot >= 4) {                            /* weaker than the four kept: to the ambient */
                for (int i = 0; i < 3; i++)
                    d->ambient[i] += 0.5f * strength * color[i];
                continue;
            }
            if (top == 4) {                             /* the fourth gives way and goes to the ambient */
                for (int i = 0; i < 3; i++)
                    d->ambient[i] += 0.5f * top_color[3][i];
            } else {
                top++;
            }
            for (int k = top - 1; k > slot; k--) {
                top_luminance[k] = top_luminance[k - 1];
                memcpy(top_direction[k], top_direction[k - 1], sizeof top_direction[k]);
                memcpy(top_color[k], top_color[k - 1], sizeof top_color[k]);
            }
            top_luminance[slot] = luminance;
            memcpy(top_direction[slot], direction, sizeof direction);
            for (int i = 0; i < 3; i++)
                top_color[slot][i] = strength * color[i];
        }
    }
    if (top > 0) {
        memcpy(d->light_direction, top_direction[0], sizeof d->light_direction);
        memcpy(d->light_color, top_color[0], sizeof d->light_color);
    }
    d->extra_light_count = top > 1 ? (uint32_t)(top - 1) : 0u;
    for (int k = 1; k < top; k++) {
        memcpy(d->extra_light_direction[k - 1], top_direction[k], sizeof d->extra_light_direction[k - 1]);
        memcpy(d->extra_light_color[k - 1], top_color[k], sizeof d->extra_light_color[k - 1]);
    }
    if (top > 1) {
        static int shown_lights;

        if (shown_lights < 8) {
            shown_lights++;
            fprintf(stderr, "[mesh] %d lights kept for mesh 0x%08X (group %d): luminance %g, %g, %g, %g\n", top, mesh,
                    group, top_luminance[0], top_luminance[1], top > 2 ? top_luminance[2] : 0.0f,
                    top > 3 ? top_luminance[3] : 0.0f);
        }
    }
}

/* A scene's animated-texture frame, made here the way nglBeginSceneRender (0x00073ED0) makes it at the start of the
 * scene's drawing, which the native drawing never runs (run 120: always 0): the scene's own time (+0x3CC,
 * nglSetSceneTime) when it has one, else the frame's vblank count x 16.667 ms (NTSC; nglIsPAL50 would say 20 ms),
 * times 0x008A2978 (30 frames a second), rounded. The vblank count comes from the host's clock
 * (ngl_frame_clock.c), so the textures move at the same speed at any frame rate. */
static uint32_t scene_texture_frame(uint32_t scene)
{
    float seconds = real(scene + SCENE_TIME);

    if (seconds == 0.0f)
        seconds = (float)word(NGL_FRAME_VBLANK) * 16.666666f * 0.001f;
    return (uint32_t)lrintf(seconds * real(TEXTURE_FRAME_RATE));
}

/* Which frame of an animated texture list a draw shows, as nglSetTextureAnimFrame (0x000476B0) picks it (Call of
 * Duty 3's 0x820D48F0 does the same): the draw's own texture-frame param when its bit is set, else the scene's
 * frame. Only ShaderPCUV's draw (0x000472E0) calls it (ngl_mesh_section_frame); the characters' uniform variants
 * (cdChar) keep the first frame (run 69). */
static uint32_t texture_frame(uint32_t block, uint32_t scene)
{
    uint32_t n = word(TEXTURE_FRAME_PARAM), frame;
    static uint32_t next_shown;
    static int shown;

    if (shown < 4 && word(NGL_FRAME_VBLANK) >= next_shown && readable(scene + SCENE_TEXTURE_FRAME)) {
        shown++;
        next_shown = word(NGL_FRAME_VBLANK) + 1200;     /* every 20 seconds */
        fprintf(stderr, "[mesh] texture frames: param %u, scene time %g, vblank %u, rate %g: scene frame %u\n", n,
                real(scene + SCENE_TIME), word(NGL_FRAME_VBLANK), real(TEXTURE_FRAME_RATE),
                scene_texture_frame(scene));
    }
    if (block_param(block, n, &frame))
        return frame;
    return scene_texture_frame(scene);
}

/* [waw-decomp/bro1] 2026-11-23 A draw's decal depth bias, as ShaderPCUV_Draw (0x000472E0) reads it: the float param
 * whose number is at 0x0090291C, when its bit is set, cut to a whole number (the game's _ftol) and handed to
 * nglSetDecalZBias; 0 when the bit isn't set (the game's draw then leaves the offset at 0). A value nglSetDecalZBias
 * couldn't mean (not a number, below 1 or very large) counts as none. */
static float decal_bias_param(uint32_t block)
{
    uint32_t bits;
    float b;

    if (!block_param(block, word(DECAL_BIAS_PARAM), &bits))
        return 0.0f;
    memcpy(&b, &bits, sizeof b);
    return isfinite(b) && b >= 1.0f && b < 4096.0f ? (float)(int)b : 0.0f;
}

/* nglScaleMeshMatrix (0x00068680), for a draw whose params have the scale flag (cdSimpleInstance_AddListToScene's
 * props): the matrix's first three rows times the params' x, y and z scale; the translation as it was. */
static void scale_matrix(uint32_t params, float world[16])
{
    static int shown;

    if (!params || !readable(params + PARAMS_SCALE_XYZ + 8) || !(word(params) & PARAMS_SCALE))
        return;
    if (shown < 4) {
        shown++;
        fprintf(stderr, "[mesh] scaled draw: params 0x%08X flags 0x%X, scale %g %g %g, at %.1f %.1f %.1f\n", params,
                word(params), real(params + PARAMS_SCALE_XYZ), real(params + PARAMS_SCALE_XYZ + 4),
                real(params + PARAMS_SCALE_XYZ + 8), world[12], world[13], world[14]);
    }
    for (int r = 0; r < 3; r++) {
        float s = real(params + PARAMS_SCALE_XYZ + 4u * (uint32_t)r);

        for (int c = 0; c < 4; c++)
            world[4 * r + c] *= s;
    }
}

/* [acct2-bro] 2026-11-08 BRO_SKIN_WATCH=1, run t236: the bones were all rigid, but the matrix nglListAddMesh gets for a
 * skinned draw had a row as short as 0.64 in up to half of them (the soldier squashed along that axis). Here, for such
 * a matrix (a row below 0.9 or above 1.1), at most one a frame, every 15th frame, 80 in all: where it is, the draw's
 * mesh, params flags and scene, the three row lengths, how square the rows are to each other (the cosines between
 * them: 0 for a rotation) and the determinant (the volume: 1 for a rotation), and the matrix itself. A scale keeps the
 * rows square; a blend of two turns shortens them and leaves them square; a shear doesn't. */
static void watch_skin_matrix(const struct ngl_mesh_draw *d, uint32_t matrix)
{
    static int shown;
    static unsigned long last_frame = ~0ul;
    const float *m = d->world;
    float len[3], cosine[3];
    float det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
                m[2] * (m[4] * m[9] - m[5] * m[8]);
    int odd = 0;

    for (int r = 0; r < 3; r++) {
        len[r] = sqrtf(m[4 * r] * m[4 * r] + m[4 * r + 1] * m[4 * r + 1] + m[4 * r + 2] * m[4 * r + 2]);
        odd |= len[r] < 0.9f || len[r] > 1.1f;
    }
    if (!odd || shown >= 80 || frames == last_frame || frames % 15)
        return;
    for (int k = 0; k < 3; k++) {
        int a = k == 2 ? 1 : 0, b = k == 0 ? 1 : 2;
        float dot = m[4 * a] * m[4 * b] + m[4 * a + 1] * m[4 * b + 1] + m[4 * a + 2] * m[4 * b + 2];

        cosine[k] = len[a] > 0.0f && len[b] > 0.0f ? dot / (len[a] * len[b]) : 0.0f;
    }
    shown++;
    last_frame = frames;
    fprintf(stderr, "[skin] frame %lu: matrix 0x%08X mesh 0x%08X flags 0x%X scene 0x%08X%s: rows %.3f %.3f %.3f, "
            "cosines 01 %.3f 02 %.3f 12 %.3f, det %.3f; %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f "
            "%.3f | %.1f %.1f %.1f %.3f\n", frames, matrix, d->mesh, d->skin_flags, d->scene,
            d->shadow_scene ? " (the shadow scene)" : "", len[0], len[1], len[2], cosine[0], cosine[1], cosine[2], det,
            real(matrix), real(matrix + 4), real(matrix + 8), real(matrix + 12), real(matrix + 16), real(matrix + 20),
            real(matrix + 24), real(matrix + 28), real(matrix + 32), real(matrix + 36), real(matrix + 40),
            real(matrix + 44), real(matrix + 48), real(matrix + 52), real(matrix + 56), real(matrix + 60));
}
/* [waw-decomp/bro1] 2026-11-30 display.mesh_lod (BRO_MESH_LOD, true: as the original). The original nglListAddMesh
 * (0x00068850, read in the xbe: 0x000689DD-0x000689FB) picks a mesh's level of detail before anything else is done
 * with it: when the mesh has an LOD table (count +0x18, entries +0x1C of {mesh, distance}) it puts the mesh's center
 * (+0x20) through the draw's matrix (x row0 + y row1 + z row2 + row3), then calls nglSelectMeshLod (0x00068560, cdecl;
 * the mesh in eax; the param block's flags word (0 without one), the param block, the center's address, 16-byte
 * aligned for its movaps) and draws the mesh it returns. The stand-in never did, so every mesh was drawn at full
 * detail (popin/POPIN.md). Here the same call is made, on the recompiled nglSelectMeshLod. The flag 2 matrix of
 * 0x00068680 (a param block scale) isn't applied to the center: the distance then misses that scale only. */
void sub_00068560(void);

static uint32_t select_lod(uint32_t mesh, uint32_t matrix, uint32_t params)
{
    static int on = -1;
    static unsigned long picked, lower;
    const uint32_t saved_esp = g_esp, saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t at, chosen;
    float c[3];

    if (on < 0) {
        on = bro_setting_bool("display.mesh_lod", "BRO_MESH_LOD", 1);
        fprintf(stderr, "[mesh] levels of detail: %s (display.mesh_lod)\n", on ? "the game's, as the original" :
                "off, every mesh at full detail");
    }
    if (!on || !readable(mesh) || !word(mesh + 0x18) || !readable(matrix))
        return mesh;
    for (int i = 0; i < 3; i++)
        c[i] = real(mesh + 0x20u + 4u * (uint32_t)i);
    at = (g_esp - 0x40u) & ~0xFu;       /* the center, 16-byte aligned, below the caller's stack */
    for (int k = 0; k < 4; k++)
        MEMF(at + 4u * (uint32_t)k) = c[0] * real(matrix + 4u * (uint32_t)k) + c[1] * real(matrix + 16u + 4u *
            (uint32_t)k) + c[2] * real(matrix + 32u + 4u * (uint32_t)k) + real(matrix + 48u + 4u * (uint32_t)k);
    g_esp = at;
    g_esp -= 4u; MEM32(g_esp) = at;
    g_esp -= 4u; MEM32(g_esp) = params;
    g_esp -= 4u; MEM32(g_esp) = params ? word(params) : 0u;
    g_esp -= 4u; MEM32(g_esp) = 0x000689F5u;      /* the original's return address */
    g_eax = mesh;
    sub_00068560();
    chosen = g_eax;
    g_esp = saved_esp; g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
    picked++;
    if (chosen != mesh)
        lower++;
    if (picked == 1 || picked % 20000 == 0)
        fprintf(stderr, "[mesh] lod: %lu meshes with a table, %lu drawn at a lower level\n", picked, lower);
    return readable(chosen) ? chosen : mesh;
}


static void flick_note(uint32_t asked, uint32_t chosen, uint32_t matrix, uint32_t scene);  /* [waw-decomp/bro1] */
static void flick_end_frame(void);  /* [waw-decomp/bro1] 2026-12-01 used in nglEndFrame before its body */

void ngl_mesh_list_add(uint32_t mesh, uint32_t matrix, uint32_t params, uint32_t out)
{
    uint32_t scene = word(NGL_CUR_SCENE);
    struct ngl_mesh_draw *d;
    float view[16], projection[16], view_screen[16];

    if (scene && readable(scene) && (word(scene + SCENE_DIRTY) & 0xFFu))
        ngl_call_game(NGL_UPDATE_SCENE, 1, 0);      /* as nglListAddMesh does */
    {
        const uint32_t asked = mesh;

        mesh = select_lod(mesh, matrix, params);        /* [waw-decomp/bro1] 2026-11-30 */
        flick_note(asked, mesh, matrix, scene);         /* [waw-decomp/bro1] 2026-12-01 BRO_FLICKER */
    }
    if (census_on())
        count_census(mesh, matrix, params, out);
    if (!readable(mesh) || !readable(matrix) || !scene)
        return;
    if (draw_count == draw_room) {
        const unsigned room = draw_room ? draw_room * 2u : MAX_DRAWS;
        struct ngl_mesh_draw *grown = realloc(draws, (size_t)room * sizeof *grown);

        if (grown) {
            draws = grown;
            draw_room = room;
            if (room > MAX_DRAWS)
                fprintf(stderr, "[mesh] room for %u meshes a frame now (a frame needed more than %u)\n", room,
                        room / 2u);
        }
    }
    if (draw_count == draw_room) {
        dropped++;
        return;
    }
    d = &draws[draw_count++];
    d->mesh = mesh;
    d->scene = scene;
    d->is_world = 0;                /* [acct2-bro] 2026-11-28 bro1128 F7 */
    if (word(mesh + 0x08) && readable(word(mesh + 0x0C)) &&
        section_class(word(word(mesh + 0x0C) + 4)) == CDWORLD_REGISTER) {
        if (bro_viewstate_on()) {   /* [waw-decomp/bro1] 2026-12-01 P9: two scenes' fields of view in one slot */
            const float fov = real(scene + SCENE_ASPECT_FOV + 4);

            if (bro_viewstate_this_frame(&vs_world_fov) && vs_world_fov.view != scene && fov != world_fov) {
                char what[160];

                snprintf(what, sizeof what, "scene 0x%08X set %g after scene 0x%08X set %g; the pad's zoom reads the "
                         "last", scene, fov, vs_world_fov.view, world_fov);
                bro_viewstate_mismatch(&vs_world_fov, what);
            }
            bro_viewstate_write(&vs_world_fov, scene, BRO_PASS_ADD);
        }
        world_fov = real(scene + SCENE_ASPECT_FOV + 4);     /* [acct2-bro] 2026-11-08 ngl_mesh_world_fov */
        world_lists++;
        d->is_world = 1;
    }
    d->skin_flags = params ? word(params) : 0;
    d->bones = params ? word(params + 8) : 0;
    d->texture_frame = texture_frame(param_block(out), scene);
    d->decal_bias = decal_bias_param(param_block(out));     /* [waw-decomp/bro1] 2026-11-23 */
    uv_anim_param(param_block(out), d->uv_shift);           /* [waw-decomp/bro1] 2026-12-07 B2 */
    read_matrix(matrix, 1, d->world);
    scale_matrix(params, d->world);
    read_matrix(scene + SCENE_VIEW, 1, view);
    read_matrix(scene + SCENE_PROJECTION, 0, projection);
    multiply(view, projection, view_screen);
    multiply(view_screen, screen_to_clip, d->view_projection);
    for (int r = 0; r < 4; r++)     /* [acct2-bro] 2026-11-28 bro1128 F2: nglNode_ViewDepth's column */
        d->view_z[r] = real(scene + SCENE_VIEW + 16u * (uint32_t)r + 8u);
    {
        /* Run 132: each scene its meshes come in, once, with its render target (+0x2F8: +0x10 width, +0x14 height, +0x28
         * flags) and whether its projection is orthographic (+0x110: row 3 col 3 is 1, col 2 is 0). R_RenderTestShadow
         * (0x00241290, every frame while r_testshadow is 1, its default) draws the soldiers again into a 512 x 512
         * texture (0x0095F6C8) from above for the world's shadow projector; the native side may be drawing them on
         * screen instead. */
        static uint32_t seen_scene[16], seen_target[16];
        static int seen;
        uint32_t target = word(scene + 0x2F8);
        int known = 0;

        d->shadow_scene = target && target == word(0x0095F6C8u);     /* run 133 */
        for (int i = 0; i < seen; i++)
            known |= seen_scene[i] == scene && seen_target[i] == target;
        if (!known && seen < 16) {
            seen_scene[seen] = scene;
            seen_target[seen++] = target;
            fprintf(stderr, "[mesh] scene 0x%08X: render target 0x%08X", scene, target);
            if (target && readable(target))
                fprintf(stderr, " (%u x %u, flags 0x%02X)", word(target + 0x10), word(target + 0x14),
                        word(target + 0x28) & 0xFFu);
            fprintf(stderr, ", projection row 3: %g %g %g %g%s; first mesh 0x%08X; the shadow texture 0x%08X\n",
                    projection[12], projection[13], projection[14], projection[15],
                    projection[15] == 1.0f && projection[11] == 0.0f ? " (orthographic)" : "", mesh,
                    word(0x0095F6C8u));
        }
    }
    {
        /* Since run 99 every perspective scene's view-projection is NaN (run 99p): the first few such scenes' view,
         * projection and camera numbers, to see which of them is NaN first (run 101). */
        static int nan_shown;
        int nan = 0;

        for (int i = 0; i < 16; i++)
            nan |= isnan(d->view_projection[i]);
        if (nan && nan_shown < 3) {
            nan_shown++;
            fprintf(stderr, "[mesh] NaN view-projection, mesh 0x%08X (view NaN %d, projection NaN %d):\n", mesh,
                    isnan(view[0]) || isnan(view[5]) || isnan(view[10]) || isnan(view[12]) || isnan(view[13]) ||
                        isnan(view[14]),
                    isnan(projection[0]) || isnan(projection[5]) || isnan(projection[10]) || isnan(projection[14]));
            show_matrices(matrix);
            /* run 102: nglUpdateScene's tables are sound; the NaN comes from the scene's viewport, which the viewport
             * code (0x00061B70) makes from its render target's size (+0x2F8: +0x10 width, +0x14 height, +0x28 flags,
             * 4 = the screen's size instead). Run 103 gave the back buffer stand-in a size and changed nothing: so the
             * scene's render target, and the screen rectangle (+0x328..+0x334) made from it (run 104). */
            {
                uint32_t target = word(scene + 0x2F8);

                fprintf(stderr, "[mesh]   render target (+0x2F8) 0x%08X", target);
                if (target && readable(target))
                    fprintf(stderr, ": size %u x %u, flags +0x28 0x%02X, first words %08X %08X %08X %08X",
                            word(target + 0x10), word(target + 0x14), word(target + 0x28) & 0xFFu, word(target),
                            word(target + 4), word(target + 8), word(target + 12));
                fprintf(stderr, "\n");
                show_floats("screen rectangle (+0x328)", scene + 0x328, 4);
            }
        }
    }
    read_fog(scene, d);
    if (bro_viewstate_on())
        d->scene_light_set = word(scene + SCENE_LIGHT_SET);    /* [waw-decomp/bro1] 2026-12-01 P9 */
    read_lights(scene, mesh, param_block(out), d);
    if ((d->skin_flags & SKIN_FLAGS) && skin_watch_on())
        watch_skin_matrix(d, matrix);
}

/* cdSimpleInstance_AddListToScene (0x00046560, fastcall: ecx the list), done natively. The recompiler leaves every
 * stand-in's body unlifted, so the game's own can't simply come back (run 120's first build failed to link). The
 * lists are Scn_AddModelInstances' (0x002D90F0), drawn every frame from R_RenderView through
 * R_AddSimpleInstancesToScene (0x002A8D30): +0x00 the mesh, +0x0C the count, +0x10 the instances (0x80 bytes each,
 * cdSimpleInstance_AddInstance 0x000463C0): +0x00 the matrix (its third row made from the first two), +0x40 the
 * scale, +0x50 the light's direction, +0x60 its color, +0x70 the ambient. For each, as the game does: a param block
 * from the frame arena (8-aligned, 2 + 0x00902904 words, the mask cleared) holding a new light set (the game's
 * nglCreateLightSet) as the light-set param; the game's nglAddDirectionalLight (all groups) and nglSetAmbientColor
 * on it; and nglListAddMesh (here ngl_mesh_list_add) with params { flags PARAMS_SCALE, scale x 4 at +0x10 }. Nothing
 * when cdSimpleInstance_Toggle has turned them off (bit 2 of the byte at 0x00901E8E). */
#define NGL_FRAME_ARENA_PTR     0x009025A8u
#define PARAM_WORDS             0x00902904u /* how many params a param block holds */
#define SIMPLE_INSTANCE_FLAGS   0x00901E8Cu /* the word holding the byte at 0x00901E8E: bit 2 there, props off */
#define SIMPLE_INSTANCES_OFF    (0x02u << 16)
#define NGL_CREATE_LIGHT_SET    0x0006F7C0u
#define NGL_ADD_DIRECTIONAL_LIGHT 0x0006F960u
#define NGL_SET_AMBIENT_COLOR   0x0006F8D0u
#define INSTANCE_BYTES          0x80u
#define MESH_PARAMS_BYTES       0x30u       /* what nglListAddMesh copies of its params */
#define MAX_INSTANCES           65536u

static uint32_t arena_take(uint32_t bytes, uint32_t align)
{
    uint32_t at = (word(NGL_FRAME_ARENA_PTR) + align - 1u) & ~(align - 1u);

    MEM32(NGL_FRAME_ARENA_PTR) = at + bytes;
    return at;
}

void ngl_mesh_add_instance_list(void)
{
    uint32_t list = g_ecx, mesh = word(list), count = word(list + 0x0C), instances = word(list + 0x10);
    static unsigned long lists, added;

    if (count > MAX_INSTANCES && readable(list))    /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("MAX_INSTANCES (%u) reached: an instance list of %u props is not drawn", MAX_INSTANCES, count);
    if (readable(list) && !(word(SIMPLE_INSTANCE_FLAGS) & SIMPLE_INSTANCES_OFF) && readable(mesh) &&
        readable(instances) && word(NGL_FRAME_ARENA_PTR) && count <= MAX_INSTANCES) {
        for (uint32_t i = 0; i < count; i++) {
            uint32_t instance = instances + i * INSTANCE_BYTES, n = word(LIGHT_SET_PARAM), block, params;
            uint32_t light[3] = { 0xFFFFFFFFu, instance + 0x50, instance + 0x60 };
            uint32_t ambient[3] = { word(instance + 0x70), word(instance + 0x74), word(instance + 0x78) };

            block = arena_take(4u * (word(PARAM_WORDS) + 2u), 8);
            MEM32(block) = 0;
            MEM32(block + 4) = 0;
            ngl_call_game(NGL_CREATE_LIGHT_SET, 0, 0);
            MEM32(block) |= 1u << (n & 31u);
            MEM32(block + 4u * (n + 2u)) = g_eax;                  /* the new set */
            ngl_call_game_args(NGL_ADD_DIRECTIONAL_LIGHT, 3, light);
            ngl_call_game_args(NGL_SET_AMBIENT_COLOR, 3, ambient);
            params = arena_take(MESH_PARAMS_BYTES + 4u, 16);
            for (uint32_t k = 0; k < MESH_PARAMS_BYTES; k += 4)
                MEM32(params + k) = 0;
            MEM32(params) = PARAMS_SCALE;
            for (uint32_t k = 0; k < 4; k++)
                MEM32(params + PARAMS_SCALE_XYZ + 4u * k) = word(instance + 0x40);
            MEM32(params + MESH_PARAMS_BYTES) = block;               /* the fourth argument points at the block */
            ngl_mesh_list_add(mesh, instance, params, params + MESH_PARAMS_BYTES);
            added++;
        }
        if (++lists <= 4 || (lists & (lists - 1)) == 0)
            fprintf(stderr, "[mesh] instanced props: list %lu (0x%08X, mesh 0x%08X, %u), %lu added so far\n", lists,
                    list, mesh, count, added);
    }
    g_esp += 4u;    /* ret: fastcall, nothing on the stack */
}

uint32_t ngl_mesh_current_scene(struct ngl_mesh_draw *d)
{
    uint32_t scene = word(NGL_CUR_SCENE);
    float view[16], projection[16], view_screen[16];

    memset(d, 0, sizeof *d);
    if (!scene || !readable(scene))
        return 0;
    if (word(scene + SCENE_DIRTY) & 0xFFu)
        ngl_call_game(NGL_UPDATE_SCENE, 1, 0);      /* as nglListAddMesh does */
    d->scene = scene;
    for (int i = 0; i < 16; i += 5)
        d->world[i] = 1.0f;
    read_matrix(scene + SCENE_VIEW, 1, view);
    read_matrix(scene + SCENE_PROJECTION, 0, projection);
    multiply(view, projection, view_screen);
    multiply(view_screen, screen_to_clip, d->view_projection);
    read_fog(scene, d);
    return scene;
}

unsigned ngl_mesh_frame(const struct ngl_mesh_draw **list)
{
    *list = draws;
    return draw_count;
}

void ngl_mesh_end_frame(void)
{
    frames++;
    flick_end_frame();      /* [waw-decomp/bro1] 2026-12-01 BRO_FLICKER */
    if (skin_watch_on() && frames % 600 == 0) {
        fprintf(stderr, "[skin] frames %lu-%lu: %lu skinned draws, %lu with a palette row off 1 by over 10 %%, %lu with "
                "a world row (%lu of them in the shadow scene)\n", frames - 599, frames, skin_draws, skin_odd,
                skin_world_odd, skin_world_odd_shadow);
        skin_draws = skin_odd = skin_world_odd = skin_world_odd_shadow = 0;
    }
    if (dropped) {      /* [waw-decomp/bro1] 12-01 only when the room couldn't grow: loud, every frame it happens */
        fprintf(stderr, "[mesh] [caps] %lu meshes not drawn this frame: no memory for more than %u\n", dropped,
                draw_room);
        dropped = 0;
    }
    if (draw_count > draw_peak)
        draw_peak = draw_count;
    if (frames % 600 == 0) {
        fprintf(stderr, "[mesh] peak %u meshes a frame in the last 600 frames (room %u)\n", draw_peak, draw_room);
        draw_peak = 0;
    }
    draw_count = 0;
    projector_live = 0;
}

/* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1): each draw keeps its scene's camera, fog and light set as
 * they were when it was added; the Xbox renders the whole list with the scene's values at the end of the frame
 * (nglRenderSceneTree, nglSelectMeshLightSet). A scene whose values changed after some of its meshes were added (one
 * scene used for two views, a camera or fog set late) shows those meshes from another view than the rest. Called
 * before ngl_present_frame (whose effects make dirty scenes again): a scene still marked dirty had its camera changed
 * after its last add. One line per kind at most every BRO_VIEWSTATE_EVERY frames. */
#define VIEWSTATE_SCENES 32u

static int differs(const float *a, const float *b, int n)
{
    for (int i = 0; i < n; i++)
        if (!(fabsf(a[i] - b[i]) <= 1e-4f * (1.0f + fabsf(b[i]))))
            return 1;
    return 0;
}

void ngl_mesh_viewstate_check(void)
{
    static struct {
        uint32_t scene, lights, fog_color;
        int dirty;
        float view_projection[16], fog[3];
    } now[VIEWSTATE_SCENES];
    unsigned known = 0, cameras = 0, fogs = 0, lights = 0, dirty = 0;
    uint32_t camera_scene = 0, fog_scene = 0, light_scene = 0, dirty_scene = 0, light_was = 0, light_now = 0;
    char what[200];

    for (unsigned i = 0; i < draw_count; i++) {
        const struct ngl_mesh_draw *d = &draws[i];
        unsigned j = 0;

        while (j < known && now[j].scene != d->scene)
            j++;
        if (j == known) {
            float view[16], projection[16], view_screen[16], f[7];

            if (known == VIEWSTATE_SCENES || !readable(d->scene))
                continue;
            known++;
            now[j].scene = d->scene;
            now[j].dirty = (word(d->scene + SCENE_DIRTY) & 0xFFu) != 0;
            now[j].lights = word(d->scene + SCENE_LIGHT_SET);
            read_matrix(d->scene + SCENE_VIEW, 1, view);
            read_matrix(d->scene + SCENE_PROJECTION, 0, projection);
            multiply(view, projection, view_screen);
            multiply(view_screen, screen_to_clip, now[j].view_projection);
            fog_values(d->scene, f, now[j].fog, &now[j].fog_color);
        }
        if (now[j].dirty) {
            dirty++;
            dirty_scene = d->scene;
            continue;
        }
        if (differs(d->view_projection, now[j].view_projection, 16)) {
            cameras++;
            camera_scene = d->scene;
        }
        if (differs(d->fog, now[j].fog, 3) || d->fog_color != now[j].fog_color) {
            fogs++;
            fog_scene = d->scene;
        }
        if (d->scene_light_set != now[j].lights) {
            lights++;
            light_scene = d->scene;
            light_was = d->scene_light_set;
            light_now = now[j].lights;
        }
    }
    if (cameras || dirty) {
        snprintf(what, sizeof what, "%u of %u draws added with another camera than their scene renders with (last "
                 "scene 0x%08X); %u in scenes changed after their last add (0x%08X)", cameras, draw_count,
                 camera_scene, dirty, dirty_scene);
        bro_viewstate_mismatch(&vs_camera, what);
    }
    if (fogs) {
        snprintf(what, sizeof what, "%u of %u draws added with another fog than their scene's now (last scene "
                 "0x%08X)", fogs, draw_count, fog_scene);
        bro_viewstate_mismatch(&vs_fog, what);
    }
    if (lights) {
        snprintf(what, sizeof what, "%u of %u draws added under scene light set 0x%08X, the scene has 0x%08X now "
                 "(scene 0x%08X)", lights, draw_count, light_was, light_now, light_scene);
        bro_viewstate_mismatch(&vs_scene_lights, what);
    }
}

unsigned ngl_mesh_section_count(uint32_t mesh)
{
    uint32_t sections = word(mesh + 0x08);

    return sections < 256 ? sections : 0;
}

uint32_t ngl_mesh_section(uint32_t mesh, unsigned i)
{
    return word(word(mesh + 0x0C) + 4 + i * 8u);
}

uint32_t ngl_mesh_section_material(uint32_t section)
{
    return word(section + 0x04);
}

uint32_t ngl_mesh_section_data(uint32_t section)
{
    return word(section + 0x44);
}

/* A normal's offset in the class table for the classes whose vertex programs read v1 as packedx1 (NORMPACKED3, one word
 * at +12: x and y signed 11 bits, z signed 10 bits; out/ngl_spec/nv2a_vsh.tsv: cdChar, cdGun, cdGunSight, ...). A
 * plain offset is three floats (cdAirplaneMetal's, whose texture coordinates start at 24). */
#define NORMAL_PACKED 0x80000000u

/* What a vertex holds where, and how the class is lit, by material class (the class's Register function, entry 0 of
 * its type's vtable), from the inputs of the class's vertex programs (out/ngl_spec/nv2a_vsh.tsv): the base texture's
 * coordinates, the lightmap's (cdWorld's second set), and a vertex color (D3DCOLOR). Classes not listed get no
 * texture; cdOcean's and cdRiver's positions are 2 floats, and their height and texture coordinates are made each
 * frame (ngl_mesh_ocean_corners).
 * The alpha column is what each class's draw (cdX_Draw) sets on the NV2A: TEST is alpha test on, alpha greater than
 * 0x80, no blending (cdChar, cdGun, cdSimple, ...; cdBackground: greater or equal); BLEND is source-alpha blending
 * (cdGlass, cdDecal, cdWater, cdPropeller, cdSimpleAlpha); OPAQUE neither (cdWorld's extra blended passes aren't drawn
 * yet; cdSky's cloud layers blend, see ngl_mesh_section_alpha). */
static const struct material_class {
    uint32_t register_function;
    uint32_t uv, lightmap_uv, color;        /* offsets in a vertex; 0: none */
    int shading;
    int alpha;                              /* NGL_ALPHA_* */
    const char *name;
    uint32_t normal;                        /* the normal's offset: NORMAL_PACKED at 12 (NORMPACKED3), or floats */
    uint32_t third_uv;                      /* a third texture's coordinates (cdWorldBlend), in the normal's place */
} classes[] = {
    { 0x000531C0u, 12, 20, 0, NGL_SHADE_LIGHTMAP, NGL_ALPHA_OPAQUE, "cdWorld", 0 },
    { 0x00051890u, 12, 20, 36, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_OPAQUE, "cdWorldBlend", 0, 28 },
    { 0x00052B90u, 12, 0, 20, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_OPAQUE, "cdWorldVertexLit", 0 },
    { 0x00054A20u, 12, 0, 20, NGL_SHADE_UNLIT, NGL_ALPHA_OPAQUE, "cdSky", 0 },
    { 0x000543E0u, 12, 0, 20, NGL_SHADE_UNLIT, NGL_ALPHA_TEST, "cdBackground", 0 },
    { 0x0004B4A0u, 12, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_BLEND, "cdDecal", 0 },
    { 0x0004DCA0u, 12, 0, 20, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_TEST, "cdSimplePrelit", 0 },
    { 0x00047230u, 12, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_OPAQUE, "ShaderPCUV", 0 },
    { 0x00048920u, 12, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_BLEND, "cdGlass", 0 },
    { 0x00051100u, 12, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_BLEND, "cdWater", 0 },
    { 0x0004E390u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_TEST, "cdSimple", NORMAL_PACKED },
    { 0x0004D400u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_TEST, "cdSimpleUVAnim", NORMAL_PACKED },
    { 0x00049B90u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_BLEND, "cdSimpleAlpha", NORMAL_PACKED },
    { 0x0004BC40u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_TEST, "cdChar", NORMAL_PACKED },
    { 0x0004C380u, 16, 0, 12, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_OPAQUE, "cdPrelit", 0 },
    { 0x00048260u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_TEST, "cdGun", NORMAL_PACKED },
    { 0x00047A50u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_TEST, "cdGunSight", NORMAL_PACKED },
    { 0x0004ACA0u, 16, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_BLEND, "cdPropeller", NORMAL_PACKED },
    { 0x0004CAF0u, 24, 0, 0, NGL_SHADE_LIGHT, NGL_ALPHA_OPAQUE, "cdAirplaneMetal", 12 },
    /* positions 2 floats at 0, stage 3's coordinates at 8 (the third texture's place); the rest is made each frame */
    { CDOCEAN_REGISTER, 0, 0, 0, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_OPAQUE, "cdOcean", 0, 8 },  /* fogged */
    /* positions 2 floats at 0, its own coordinates at 8 (v1, stages 0-2 less their drift), stage 3's at 16 (v2) */
    { CDRIVER_REGISTER, 8, 0, 0, NGL_SHADE_VERTEX_COLOR, NGL_ALPHA_OPAQUE, "cdRiver", 0, 16 },  /* fogged */
};

/* A section's material class: its type's Register function (vtable entry 0), or 0. */
static uint32_t section_class(uint32_t section)
{
    uint32_t material = word(section + 0x04), type = material ? word(material + 0x04) : 0;

    return type ? word(word(type)) : 0;
}

/* A section's class in the table above, or NULL when it isn't there or its vertices are too short for it. */
static const struct material_class *section_class_info(uint32_t section)
{
    uint32_t register_function = section_class(section), stride = word(section + 0x50);

    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        const struct material_class *c = &classes[i];

        if (c->register_function == register_function)
            return c->uv + 8 <= stride && c->lightmap_uv + 8 <= stride && c->color + 4 <= stride &&
                   c->third_uv + 8 <= stride ? c : NULL;
    }
    return NULL;
}

/* [waw-decomp/bro1] 2026-12-01 BRO_FLICKER=1: the 1-frame detector (proof/FLICKER-PATTERNS.md section 4, the meshes'
 * part). Each mesh added is keyed by the mesh asked for (before the level of detail) and its place (4-unit buckets);
 * the level of detail chosen is kept. Over the last three frames, with the world's view nearly still (each frame's
 * view matrix within 0.02 in rotation and 2 units in translation of the last), a key there two frames ago and now but
 * missing in between (on-off-on), one there only in between (off-on-off), or a level of detail A-B-A, is a 1-frame
 * flicker: counted per material class, the first 40 logged, a summary every 600 frames. Nothing changes what is
 * drawn. */
#define FLICK_SLOTS 16384u
struct flick_entry { uint32_t key, asked, chosen, klass; };
static struct flick_entry flick_frame[3][FLICK_SLOTS];
static unsigned flick_used[3];
static int flick_on = -1, flick_now, flick_frames_seen;
static float flick_view[3][16];
static int flick_view_set[3];
static unsigned long flick_onoff[32], flick_lod[32], flick_checked, flick_logged, flick_frames_still;
static uint32_t flick_class_reg[32];
static const char *flick_class_name[32];
static int flick_classes;

static int flick_class_index(uint32_t asked)
{
    uint32_t reg = 0;
    const char *name = "?";

    if (word(asked + 0x08) && readable(word(asked + 0x0C))) {
        const struct material_class *c = section_class_info(word(word(asked + 0x0C) + 4));

        reg = section_class(word(word(asked + 0x0C) + 4));
        if (c)
            name = c->name;
    }
    for (int i = 0; i < flick_classes; i++)
        if (flick_class_reg[i] == reg)
            return i;
    if (flick_classes == 32)
        return 31;
    flick_class_reg[flick_classes] = reg;
    flick_class_name[flick_classes] = name;
    return flick_classes++;
}

static struct flick_entry *flick_find(int f, uint32_t key, uint32_t asked)
{
    for (uint32_t h = (key * 2654435761u) & (FLICK_SLOTS - 1), n = 0; n < FLICK_SLOTS;
         n++, h = (h + 1) & (FLICK_SLOTS - 1)) {
        struct flick_entry *e = &flick_frame[f][h];

        if (!e->asked)
            return e;
        if (e->key == key && e->asked == asked)
            return e;
    }
    return NULL;
}

static void flick_note(uint32_t asked, uint32_t chosen, uint32_t matrix, uint32_t scene)
{
    struct flick_entry *e;
    uint32_t key;

    if (flick_on < 0) {
        const char *v = getenv("BRO_FLICKER");

        flick_on = v && v[0] == '1';
        if (flick_on)
            fprintf(stderr, "[flick] 1-frame detector on (BRO_FLICKER): meshes on-off-on / off-on-off and level of "
                    "detail A-B-A while the view is still\n");
    }
    if (!flick_on || !readable(asked) || !readable(matrix) || !scene)
        return;
    if (scene && word(scene + 0x2F8) && word(scene + 0x2F8) == word(0x0095F6C8u))
        return;                 /* the shadow projector's scene: not on screen */
    if (word(asked + 0x08) && readable(word(asked + 0x0C)) &&
        section_class(word(word(asked + 0x0C) + 4)) == CDWORLD_REGISTER) {
        float v[16];

        read_matrix(scene + SCENE_VIEW, 1, v);
        memcpy(flick_view[flick_now], v, sizeof v);
        flick_view_set[flick_now] = 1;
    }
    key = ((uint32_t)(int32_t)(real(matrix + 48u) / 4.0f) * 73856093u) ^
          ((uint32_t)(int32_t)(real(matrix + 52u) / 4.0f) * 19349663u) ^
          ((uint32_t)(int32_t)(real(matrix + 56u) / 4.0f) * 83492791u);
    if (flick_used[flick_now] >= FLICK_SLOTS / 2)
        return;
    e = flick_find(flick_now, key, asked);
    if (e && !e->asked) {
        e->key = key;
        e->asked = asked;
        e->chosen = chosen;
        e->klass = (uint32_t)flick_class_index(asked);
        flick_used[flick_now]++;
    }
}

static int flick_still(int a, int b)
{
    if (!flick_view_set[a] || !flick_view_set[b])
        return 0;
    for (int i = 0; i < 16; i++) {
        const float d = fabsf(flick_view[a][i] - flick_view[b][i]);

        if (d > ((i % 4) == 3 || i >= 12 ? 2.0f : 0.02f))
            return 0;
    }
    return 1;
}

static void flick_end_frame(void)
{
    const int t = flick_now, t1 = (flick_now + 2) % 3, t2 = (flick_now + 1) % 3;

    if (flick_on != 1)
        return;
    flick_frames_seen++;
    if (flick_frames_seen >= 3 && flick_still(t2, t1) && flick_still(t1, t)) {
        flick_frames_still++;
        for (uint32_t i = 0; i < FLICK_SLOTS; i++) {     /* on two frames ago */
            const struct flick_entry *a = &flick_frame[t2][i], *b, *c;

            if (!a->asked)
                continue;
            flick_checked++;
            b = flick_find(t1, a->key, a->asked);
            c = flick_find(t, a->key, a->asked);
            if (c && c->asked && (!b || !b->asked)) {
                flick_onoff[a->klass]++;
                if (flick_logged++ < 40)
                    fprintf(stderr, "[flick] frame %lu: %s mesh 0x%08X on, off, on (view still)\n", frames,
                            flick_class_name[a->klass], a->asked);
            } else if (b && b->asked && c && c->asked && a->chosen == c->chosen && b->chosen != a->chosen) {
                flick_lod[a->klass]++;
                if (flick_logged++ < 40)
                    fprintf(stderr, "[flick] frame %lu: %s mesh 0x%08X level of detail 0x%08X, 0x%08X, 0x%08X (view "
                            "still)\n", frames, flick_class_name[a->klass], a->asked, a->chosen, b->chosen, c->chosen);
            }
        }
        for (uint32_t i = 0; i < FLICK_SLOTS; i++) {     /* on only in between */
            const struct flick_entry *b = &flick_frame[t1][i], *a, *c;

            if (!b->asked)
                continue;
            a = flick_find(t2, b->key, b->asked);
            c = flick_find(t, b->key, b->asked);
            if ((!a || !a->asked) && (!c || !c->asked)) {
                flick_onoff[b->klass]++;
                if (flick_logged++ < 40)
                    fprintf(stderr, "[flick] frame %lu: %s mesh 0x%08X off, on, off (view still)\n", frames,
                            flick_class_name[b->klass], b->asked);
            }
        }
    }
    if (frames % 600 == 0) {
        unsigned long on = 0, lod = 0;

        for (int k = 0; k < flick_classes; k++) {
            on += flick_onoff[k];
            lod += flick_lod[k];
        }
        fprintf(stderr, "[flick] frames %lu: %lu still, %lu mesh checks; on/off %lu, level of detail %lu", frames,
                flick_frames_still, flick_checked, on, lod);
        for (int k = 0; k < flick_classes; k++)
            if (flick_onoff[k] || flick_lod[k])
                fprintf(stderr, "; %s %lu/%lu", flick_class_name[k], flick_onoff[k], flick_lod[k]);
        fprintf(stderr, "\n");
    }
    flick_now = (flick_now + 1) % 3;
    memset(flick_frame[flick_now], 0, sizeof flick_frame[flick_now]);
    flick_used[flick_now] = 0;
    flick_view_set[flick_now] = 0;
}

/* The base texture's coordinates' offset in a section's vertices, or 0 if not known. */
static uint32_t section_uv_offset(uint32_t section)
{
    const struct material_class *c = section_class_info(section);

    return c ? c->uv : 0;
}

/* A material's texture at +offset, or, while that is 0, the one loaded under the name just before it:
 * nglMaterial_LoadTexture looks the name up once, as the mesh loads, and a texture loaded after its mesh is found
 * here instead. */
static uint32_t material_texture(uint32_t material, uint32_t offset)
{
    uint32_t texture = word(material + offset), name = word(material + offset - 4);

    if (!texture && readable(name) && readable(name + 31) && word(name))
        texture = ngl_texture_lookup(name);
    return texture;
}

/* The classes cdOcean_Draw draws: cdOcean, and cdRiver (its own vertex program and the same pixel shaders, run 129). */
static int waves_class(uint32_t type)
{
    return type == CDOCEAN_REGISTER || type == CDRIVER_REGISTER;
}

/* cdOcean's material (cdRiver's too: the class shares its texture loading, 0x0004EA90): four name / texture pairs,
 * its stages 0-3 (+0x1C/+0x20 the water, +0x24/+0x28 its second layer, +0x2C/+0x30 the foam, +0x34/+0x38 a map over
 * the whole grid), then +0x3C its wave set (run 113). */
#define OCEAN_WATER         0x20u
#define OCEAN_SECOND        0x28u
#define OCEAN_FOAM          0x30u
#define OCEAN_MAP           0x38u
#define OCEAN_WAVE_SET      0x3Cu

uint32_t ngl_mesh_section_texture(uint32_t section)
{
    uint32_t material = word(section + 0x04);

    if (material && waves_class(section_class(section)))
        return material_texture(material, OCEAN_WATER);
    return material && section_uv_offset(section) ? material_texture(material, 0x1C) : 0;
}

/* The draws that set the frame nglSetTexture (0x0006A760) picks an animated list's texture by (0x009026FC): ShaderPCUV
 * through nglSetTextureAnimFrame (the draw's param, else the scene's frame); cdOcean_Draw (0x000505C0) and
 * cdWater_Draw (0x000511C0) the scene's frame. The other classes leave whatever frame was set last. */
int ngl_mesh_section_frame(uint32_t section, const struct ngl_mesh_draw *d, uint32_t *frame)
{
    uint32_t type = section_class(section);

    if (type == SHADER_PCUV_REGISTER) {
        *frame = d->texture_frame;
        return 1;
    }
    if (waves_class(type) || type == CDWATER_REGISTER) {
        *frame = scene_texture_frame(d->scene);
        return 1;
    }
    return 0;
}

/* ---- decals ------------------------------------------------------------------------------------------------- */

/* [waw-decomp/bro1] 2026-11-23 The surfaces that lie on others (bullet marks, scorches, posters: cdDecal) are pulled
 * toward the eye by their draw, so that they win against the surface under them. Without it the two meet at the same
 * depth and take turns from frame to frame (acct2-ocr's flicker audit, 11-12: small patches on kasserine_pass,
 * piano_lupo, omaha_beach and troina switching between two brightnesses). Read from the game's own code:
 *   - nglSetDecalZBias (0x00047590, on the NV2A state cache 0x00902F08) takes b and sets the NV2A's polygon offset:
 *     bias -b (method 0x0388) and scale factor b x the float at 0x007B4150 (-0.25), so -b / 4 (method 0x0384);
 *     b = 0 turns it off.
 *   - cdDecal_Draw (0x0004B560) calls it with b = 10, and also takes material +0x20 x the float at 0x0083F010
 *     (10000) / max(the node's view depth, the float at 0x0083EC9C, 3) off element [11] of the matrix it hands the
 *     vertex program (copied from the node's record +0x40; that program's z row: z before the divide by w, in the
 *     0..2^24 units of the 24-bit depth buffer, ngl_mesh.c's header). The view depth is nglNode_ViewDepth's
 *     (0x00046DF0): the node's +0x10 (the section, +0x10 its center in the mesh's space) through the record's world
 *     matrix and the scene's view (+0x150), its z.
 *   - ShaderPCUV_Draw (0x000472E0) calls it with the draw's own param (decal_bias_param), and with 0 when done.
 * ngl_present.c turns these into the draw's depth (the constant part and the pull through its view-projection, the
 * slope part through ngl_vk's decal pipeline). */
#define CDDECAL_REGISTER    0x0004B4A0u /* cdDecal_Register */
#define CDDECAL_BIAS        10.0f       /* cdDecal_Draw: nglSetDecalZBias(10) */
#define DECAL_MATERIAL_PULL 0x20u       /* a cdDecal material's pull toward the eye (a float) */
#define DECAL_PULL_SCALE    0x0083F010u /* 10000.0: what that is multiplied by */
#define DECAL_NEAREST       0x0083EC9Cu /* 3.0: the least view depth it is divided by */
#define SECTION_CENTER      0x10u       /* a section's center, in the mesh's space (nglNode_ViewDepth) */

/* A float of the game's image, or fallback when it doesn't read as one near what the game's code expects. */
static float image_float(uint32_t address, float fallback)
{
    float f = real(address);

    return isfinite(f) && f > 0.5f * fallback && f < 2.0f * fallback ? f : fallback;
}

int ngl_mesh_section_decal(uint32_t section, const struct ngl_mesh_draw *d, float *steps, float *pull)
{
    uint32_t type = section_class(section), material = word(section + 0x04);
    static int shown;

    *steps = *pull = 0.0f;
    if (type == SHADER_PCUV_REGISTER && d->decal_bias > 0.0f) {
        *steps = d->decal_bias;
    } else if (type == CDDECAL_REGISTER && material) {
        const float *m = d->world, *vp = d->view_projection;
        float c[3] = { real(section + SECTION_CENTER), real(section + SECTION_CENTER + 4),
                       real(section + SECTION_CENTER + 8) };
        float world_at[3], depth, amount = real(material + DECAL_MATERIAL_PULL);

        for (int k = 0; k < 3; k++)
            world_at[k] = c[0] * m[k] + c[1] * m[4 + k] + c[2] * m[8 + k] + m[12 + k];
        /* the view depth: the scene's projection puts it in w (ngl_mesh.c's header), which screen_to_clip keeps */
        depth = world_at[0] * vp[3] + world_at[1] * vp[7] + world_at[2] * vp[11] + vp[15];
        if (!isfinite(depth) || depth < image_float(DECAL_NEAREST, 3.0f))
            depth = image_float(DECAL_NEAREST, 3.0f);
        *steps = CDDECAL_BIAS;
        if (isfinite(amount) && fabsf(amount) < 1.0e4f)
            *pull = amount * image_float(DECAL_PULL_SCALE, 10000.0f) / depth;
        if (shown < 4) {
            shown++;
            fprintf(stderr, "[mesh] decal: section 0x%08X material 0x%08X: pull %g / view depth %g x 10000 = %g "
                    "(center %.1f %.1f %.1f, the mesh's %.1f %.1f %.1f)\n", section, material, amount, depth, *pull,
                    c[0], c[1], c[2], real(d->mesh + MESH_CENTER), real(d->mesh + MESH_CENTER + 4),
                    real(d->mesh + MESH_CENTER + 8));
        }
    }
    return *steps > 0.0f || *pull != 0.0f;
}

/* [acct2-bro] 2026-11-28 bro1128 F2, F5: the classes' lists and keys (ngl_mesh.h ngl_mesh_section_sort), read from
 * their AddToList functions: cdGlass_AddToList 0x00049150, cdSimpleAlpha_AddToList 0x0004A7E0, cdPropeller_AddToList
 * 0x0004B000 and ShaderPCUV_AddToList 0x000474E0 (when +0x20 is neither 0 nor 1) put the node at the scene's +0x308
 * with nglNode_ViewDepth as its key; cdSky_AddToList 0x00055330 at +0x308 with 1000 - layer; cdDecal, cdWater, cdOcean,
 * cdRiver, cdWorld, cdWorldBlend, cdWorldVertexLit, cdBackground, cdChar, cdGun, cdSimple and the rest at +0x304. */
#define CDGLASS_REGISTER        0x00048920u
#define CDSIMPLE_ALPHA_REGISTER 0x00049B90u
#define CDPROPELLER_REGISTER    0x0004ACA0u
#define SECTION_SORT_BIAS       0x20u       /* a float nglNode_ViewDepth adds to the depth */
#define PCUV_LIST               0x20u       /* ShaderPCUV's material: 0 or 1 the opaque list */
#define PCUV_FILTER             0x24u       /* and the filter flags its draw hands nglSetTexture (a byte) */
#define SKY_SORT_LAYER          0x30u       /* a cdSky material's layer (SKY_LAYER, below) */

int ngl_mesh_section_sort(uint32_t section, const struct ngl_mesh_draw *d, float *key)
{
    uint32_t type = section_class(section), material = word(section + 0x04);
    const float *m = d->world, *v = d->view_z;
    float c[3], at[3];

    *key = 0.0f;
    if (type == CDSKY_REGISTER && material && readable(material + SKY_SORT_LAYER)) {
        *key = 1000.0f - (float)(int32_t)word(material + SKY_SORT_LAYER);
        return 1;
    }
    if (!(type == CDGLASS_REGISTER || type == CDSIMPLE_ALPHA_REGISTER || type == CDPROPELLER_REGISTER ||
          (type == SHADER_PCUV_REGISTER && material && word(material + PCUV_LIST) > 1u)))
        return 0;
    c[0] = real(section + SECTION_CENTER);
    c[1] = real(section + SECTION_CENTER + 4);
    c[2] = real(section + SECTION_CENTER + 8);
    for (int k = 0; k < 3; k++)     /* the record's matrix, row vectors (as the node's +0x0C) */
        at[k] = c[0] * m[k] + c[1] * m[4 + k] + c[2] * m[8 + k] + m[12 + k];
    *key = v[3] + v[0] * at[0] + v[1] * at[1] + v[2] * at[2] + real(section + SECTION_SORT_BIAS);
    if (!isfinite(*key))
        *key = 0.0f;
    return 1;
}

uint32_t ngl_mesh_section_filter(uint32_t section)
{
    uint32_t material = word(section + 0x04);

    if (section_class(section) == SHADER_PCUV_REGISTER && material)
        return word(material + PCUV_FILTER) & 0xFFu;
    return 2u;      /* nglSetTexture(stage, texture, 2, 3) in every other class's draw and nglQuadBatch_SetMaterial */
}

uint32_t ngl_mesh_ocean_foam_texture(uint32_t section)
{
    uint32_t material = word(section + 0x04);

    return material && waves_class(section_class(section)) ? material_texture(material, OCEAN_FOAM) : 0;
}

int ngl_mesh_section_shading(uint32_t section, uint32_t *lightmap)
{
    const struct material_class *c = section_class_info(section);
    uint32_t material = word(section + 0x04);

    *lightmap = 0;
    if (!c || !material)
        return NGL_SHADE_LIGHT;
    if (c->shading != NGL_SHADE_LIGHTMAP)
        return c->shading;
    *lightmap = material_texture(material, 0x24);      /* nglMaterial_LoadBaseAndOptional's second texture */
    return *lightmap ? NGL_SHADE_LIGHTMAP : NGL_SHADE_LIGHT;
}

/* cdWorldBlend's vertex program (0x0089EA20) passes its three coordinate sets (12, 20, 28) to texture stages 0-2 and
 * the color (36) as v0; its pixel shader mixes stage 0 and 1 by v0's alpha and multiplies by stage 2 when the
 * material has a third texture (cdWorldBlend_LoadTextures leaves +0x2C 0 when it would be the default one). */
int ngl_mesh_section_blend(uint32_t section, uint32_t *second, uint32_t *third)
{
    const struct material_class *c = section_class_info(section);
    uint32_t material = word(section + 0x04);

    *second = *third = 0;
    if (!c || !c->third_uv || !material)
        return 0;
    if (waves_class(c->register_function)) {     /* see ngl_mesh_ocean_corners */
        *second = material_texture(material, OCEAN_SECOND);
        *third = material_texture(material, OCEAN_MAP);
        return 1;
    }
    *second = material_texture(material, 0x24);
    *third = material_texture(material, 0x2C);
    return 1;
}

/* A cdSky material's fields (run 111: Gela's twelve sections, Omaha's five): +0x20 is 0 for the backdrop (drawn
 * opaque) and 1 for every layer over it, blended by its texture's alpha (clouds, glows, the moon, the city's
 * silhouette: DXT1 ones by their one-bit alpha); +0x30 is the layer's place, the backdrop 0, drawn lowest first (Gela's
 * city goes over its fires; its node's sort key is 1000 - layer, 0x55330); +0x24 and +0x28 are the layer's drift
 * (ngl_mesh_drifted_corners). The blended layers stay behind the world: ngl_present puts the sky at the far plane. */
#define SKY_BLENDED 0x20u
#define SKY_LAYER   0x30u

static uint32_t sky_material(uint32_t section)
{
    const struct material_class *c = section_class_info(section);
    uint32_t material = c && c->register_function == CDSKY_REGISTER ? word(section + 0x04) : 0;

    return material && readable(material + SKY_LAYER) ? material : 0;
}

/* [waw-decomp/bro1] 2026-12-01 the alpha test the game's own draw of this section's class sets (proof/
 * PROOF-draw-cut.md; FOLIAGE-MATH.md 08:45 addendum: each class's ALPHA_TEST_ENABLE / ALPHA_FUNC / ALPHA_REF from the
 * NV2A push-buffer writes in its Draw): 0 when the class tests nothing of its own (as now); else *func is the D3DCMP
 * number (5 GREATER, 7 GREATEREQUAL), *ref the reference (0..1), *final 1 when the test is on a blended draw's final
 * alpha. */
int ngl_mesh_section_cut(uint32_t section, float *ref, unsigned *func, int *final)
{
    const struct material_class *c = section_class_info(section);
    uint32_t sky = sky_material(section);

    *final = 0;
    if (sky) {      /* cdSky_Draw: the test on with GREATER 0 for its blended layers (recomp_0008.c:13452) */
        if (!(word(sky + SKY_BLENDED) & 0xFFu))
            return 0;
        *func = 5u;
        *ref = 0.0f;
        *final = 1;
        return 1;
    }
    if (!c)
        return 0;
    if (!strcmp(c->name, "cdSimple") || !strcmp(c->name, "cdSimplePrelit") || !strcmp(c->name, "cdSimpleUVAnim") ||
        !strcmp(c->name, "cdChar") || !strcmp(c->name, "cdGun") || !strcmp(c->name, "cdGunSight")) {
        *func = 5u;             /* GREATER 0x80 (recomp_0007.c:21417 and the rest) */
        *ref = 128.0f / 255.0f;
        return 1;
    }
    if (!strcmp(c->name, "cdBackground")) {
        *func = 7u;             /* GREATEREQUAL 0x80 (recomp_0008.c:12130) */
        *ref = 128.0f / 255.0f;
        return 1;
    }
    if (!strcmp(c->name, "cdSimpleAlpha")) {
        *func = 5u;             /* blended, GREATER 0x80 (recomp_0007.c:8709, 9141) */
        *ref = 128.0f / 255.0f;
        *final = 1;
        return 1;
    }
    if (!strcmp(c->name, "cdWater")) {
        *func = 5u;             /* blended, GREATER 0 (recomp_0008.c:3801) */
        *ref = 0.0f;
        *final = 1;
        return 1;
    }
    return 0;
}

int ngl_mesh_section_alpha(uint32_t section)
{
    const struct material_class *c = section_class_info(section);
    uint32_t sky = sky_material(section);

    if (sky)
        return word(sky + SKY_BLENDED) ? NGL_ALPHA_BLEND : NGL_ALPHA_OPAQUE;
    return c ? c->alpha : NGL_ALPHA_OPAQUE;
}

/* cdSky's drift (its node's render, 0x54AD0): each frame a layer's texture coordinates move by the fractions of
 * +0x24 x time x 0.1 and +0x28 x time x 0.1, time being NGL's clock in seconds (0x00901E90, which 0x45640 advances by
 * each frame's time step), so the clouds move at the game's speed whatever the frame rate. */
#define SKY_DRIFT_U     0x24u
#define SKY_DRIFT_V     0x28u
#define SKY_DRIFT_SCALE 0.1f
#define NGL_TIME        0x00901E90u

/* [waw-decomp/bro1] 2026-12-07 B2: the draw's UV-anim shift, as cdSimpleUVAnim_GetUVParams (0x0004D560) picks it: the
 * param's pointer +0x30 (row 3 of the 4 x 4 R_AddDObjSurfaces 0x00244020 makes: (0.001 x the vehicle's +0xA0, 0, 0, 1)),
 * or the zeros at 0x007B5B80; x and y are what the vertex program (0x0089C4D0, instruction 19) adds to u and v. */
static void uv_anim_param(uint32_t block, float shift[2])
{
    uint32_t p, from = UV_ANIM_DEFAULT;

    if (block_param(block, word(UV_ANIM_PARAM), &p) && readable(p + UV_ANIM_ROW + 4))
        from = p + UV_ANIM_ROW;
    shift[0] = readable(from + 4) ? real(from) : 0.0f;
    shift[1] = readable(from + 4) ? real(from + 4) : 0.0f;
    if (!isfinite(shift[0]) || !isfinite(shift[1]))
        shift[0] = shift[1] = 0.0f;
}

static int uv_anim_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *v = getenv("BRO_UVANIM");

        on = !(v && v[0] == '0');
        fprintf(stderr, "[uvanim] cdSimpleUVAnim's texture shift %s (BRO_UVANIM=%d)\n", on ? "on" : "off", on);
    }
    return on;
}

uint32_t ngl_mesh_uv_anim_corners(const struct ngl_mesh_draw *d, uint32_t section, float *out, uint32_t count,
                                  uint32_t max)
{
    static unsigned long shifted, shown;

    if (!d || !uv_anim_on() || section_class(section) != CDSIMPLEUVANIM_REGISTER ||
        (d->uv_shift[0] == 0.0f && d->uv_shift[1] == 0.0f))
        return count;
    if (!count) {
        struct ngl_section_triangles t;

        if (ngl_mesh_section_triangles(section, &t) != NGL_SECTION_OK)
            return 0;
        count = t.corner_count <= max ? t.corner_count : 0;
        if (count)
            memcpy(out, t.corners, (size_t)count * NGL_CORNER_FLOATS * sizeof(float));
        ngl_mesh_free_triangles(&t);
    }
    for (uint32_t i = 0; i < count; i++) {
        out[i * NGL_CORNER_FLOATS + 3] += d->uv_shift[0];
        out[i * NGL_CORNER_FLOATS + 4] += d->uv_shift[1];
    }
    if (count && (shown < 8 || ++shifted % 600 == 0)) {
        shown++;
        fprintf(stderr, "[uvanim] section 0x%08X: u, v + %.4f %.4f (%u corners)\n", section, (double)d->uv_shift[0],
                (double)d->uv_shift[1], count);
    }
    return count;
}

/* ---- B3, BRO_DYNLIGHT ---- [waw-decomp/bro1] 2026-12-08 (proof/effects/DESIGN-B2-B4.md)
 * cdWorld_Draw: the light set's ring (first node at set +0x20, next at node +0x20, back at the set), at most four,
 * each through nglLightVectorWorld (0x0006F850): kind (+0x28) 0, a point light: its record (+0x2C), the position at
 * +0x00 and the radius at +0x24; kind 1, a directional one: a point 1e12 units back along its way (record +0x00) from
 * the mesh's centre, radius 1e24; other kinds none. The vertex programs (0x0089FC58 one light, 0x0089FDE0 two) per
 * light, with c6 = (0.5, 2) and the corner's normal N, tangent T, binormal B (NORMPACKED3 at +28, +32, +36):
 *   d = (L - P).N; a = d x (d >= 0 ? 1 : -1); Q = L - a N; r = P - Q; k = rsq(|R^2 - a^2|) (the NV2A's RSQ of |x|)
 *   uv = (T.r, B.r) x k x 0.5 + 0.5;  w = clamp(1 - a / R, 0, 1)
 * all in floats as the NV2A does them (R^2 of 1e24 is infinite and its rsq 0: a directional light's disc is the
 * texture's centre at full weight). Lights in the set's own (world) space, as the game hands them to the program. */
#define DYNLIGHT_TEXTURE_PTR    0x00901F6Cu
#define DYNLIGHT_FAR_BACK       0x007BED14u     /* 1e12 */
#define DYNLIGHT_FAR_RADIUS     0x007BED10u     /* 1e24 */
#define DYNLIGHT_MOST           4

static int dynlight_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *v = getenv("BRO_DYNLIGHT");

        on = !(v && v[0] == '0');
        fprintf(stderr, "[dynlight] cdWorld's dynamic-light passes %s (BRO_DYNLIGHT=%d)\n", on ? "on" : "off", on);
    }
    return on;
}

uint32_t ngl_mesh_dynlight_texture(void)
{
    return word(DYNLIGHT_TEXTURE_PTR);
}

static void read_packed(uint32_t at, float out[3])
{
    uint32_t n = word(at);

    out[0] = (float)((int32_t)(n << 21) >> 21) / 1023.0f;
    out[1] = (float)((int32_t)(n << 10) >> 21) / 1023.0f;
    out[2] = (float)((int32_t)n >> 22) / 511.0f;
}

static float dot3(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* one light's disc coordinates and weight at a corner (the vertex program's maths, in floats) */
static void dynlight_corner(const float light[4], const float p[3], const float n[3], const float t[3],
                            const float b[3], float uv[2], float *w)
{
    float r2[3], q[3], r[3], d, a, rr, k;

    for (int i = 0; i < 3; i++)
        r2[i] = light[i] - p[i];
    d = dot3(r2, n);
    a = d * ((d >= 0.0f ? 1.0f : 0.0f) - 0.5f) * 2.0f;
    for (int i = 0; i < 3; i++) {
        q[i] = light[i] - a * n[i];
        r[i] = p[i] - q[i];
    }
    rr = light[3] * light[3] - a * a;
    k = 1.0f / sqrtf(fabsf(rr));
    uv[0] = dot3(t, r) * k * 0.5f + 0.5f;
    uv[1] = dot3(b, r) * k * 0.5f + 0.5f;
    *w = fmaxf(fminf(-a * (1.0f / light[3]) + 1.0f, 1.0f), 0.0f);
    if (!isfinite(uv[0]) || !isfinite(uv[1]) || !isfinite(*w))
        uv[0] = uv[1] = 0.5f, *w = isfinite(*w) ? *w : 0.0f;
}

int ngl_mesh_dynlight_passes(const struct ngl_mesh_draw *d, uint32_t section, float *out, uint32_t max,
                             uint32_t *corner_count)
{
    static unsigned long by_count[DYNLIGHT_MOST + 1], shown;
    float lights[DYNLIGHT_MOST][4], center[3] = {0.0f, 0.0f, 0.0f};
    uint32_t set, node, count = 0, data, stride, corners;
    int pass_light[2][2], passes;     /* the lights of each pass (-1: none) */
    struct ngl_section_triangles t;

    *corner_count = 0;
    if (!d || !dynlight_on())
        return 0;
    {   /* [waw-decomp/bro1] 2026-12-15 why no section had a light: what was asked, counted, every 2 million asks */
        static unsigned long asked, other_class, no_set, no_texture, empty;
        const int world = section_class(section) == CDWORLD_REGISTER;

        set = d->dyn_set;
        other_class += !world;
        no_set += world && (!set || !readable(set + 0x24));
        no_texture += world && set && !ngl_mesh_dynlight_texture();
        empty += world && set && readable(set + 0x24) && (!word(set + 0x20) || word(set + 0x20) == set);
        if (++asked % 2000000ul == 0)
            fprintf(stderr, "[dynlight] %lu sections asked: %lu not cdWorld's, %lu without a light set, %lu without the "
                    "texture, %lu with an empty light list\n", asked, other_class, no_set, no_texture, empty);
        if (!world || !set || !readable(set + 0x24) || !ngl_mesh_dynlight_texture())
            return 0;
    }
    if (readable(d->mesh + 0x2C))      /* the mesh's centre in the world (as select_lod moves it) */
        for (int k = 0; k < 3; k++)
            center[k] = real(d->mesh + 0x20) * d->world[k] + real(d->mesh + 0x24) * d->world[4 + k] +
                        real(d->mesh + 0x28) * d->world[8 + k] + d->world[12 + k];
    for (node = word(set + 0x20); node && node != set && readable(node + 0x2C) && count < DYNLIGHT_MOST;
         node = word(node + 0x20)) {
        uint32_t kind = word(node + 0x28), record = word(node + 0x2C);

        if (!readable(record + 0x28))
            break;
        if (kind == 0) {
            for (int k = 0; k < 3; k++)
                lights[count][k] = real(record + 4u * (uint32_t)k);
            lights[count][3] = real(record + 0x24);
        } else if (kind == 1) {
            for (int k = 0; k < 3; k++)
                lights[count][k] = center[k] - real(record + 4u * (uint32_t)k) * real(DYNLIGHT_FAR_BACK);
            lights[count][3] = real(DYNLIGHT_FAR_RADIUS);
        } else {
            continue;   /* nglLightVectorWorld gives none */
        }
        count++;
    }
    by_count[count]++;
    if (shown < 6 && count) {
        shown++;
        fprintf(stderr, "[dynlight] section 0x%08X: %u lights (first at %g %g %g, radius %g); draws so far by count "
                "0-4: %lu %lu %lu %lu %lu\n", section, count, (double)lights[0][0], (double)lights[0][1],
                (double)lights[0][2], (double)lights[0][3], by_count[0], by_count[1], by_count[2], by_count[3],
                by_count[4]);
    }
    if (!count)
        return 0;
    /* the passes as cdWorld_Draw picks the programs: count > 2 a first pass by table entry count, then count - 2 */
    passes = 0;
    {
        uint32_t left = count;

        if (left > 2) {
            pass_light[passes][0] = 0;
            pass_light[passes][1] = left == 4 ? 1 : -1;
            passes++;
            left -= 2;
        }
        pass_light[passes][0] = 0;
        pass_light[passes][1] = left == 2 ? 1 : -1;
        passes++;
    }
    data = word(section + 0x44);
    stride = word(section + 0x50);
    if (stride < 40 || ngl_mesh_section_triangles(section, &t) != NGL_SECTION_OK)
        return 0;
    corners = t.corner_count;
    if (!corners || corners * (uint32_t)passes > max || corners != word(section + 0x40) ||
        !readable(data + corners * stride - 1)) {
        ngl_mesh_free_triangles(&t);
        return 0;
    }
    for (int p = 0; p < passes; p++)
        for (uint32_t i = 0; i < corners; i++) {
            const float *c = &t.corners[i * NGL_CORNER_FLOATS];
            float *o = &out[((uint32_t)p * corners + i) * NGL_CORNER_FLOATS];
            float n[3], tn[3], bn[3], uv[2][2] = {{0.5f, 0.5f}, {0.5f, 0.5f}}, w[2] = {0.0f, 0.0f};
            const uint32_t white_clear = 0x00FFFFFFu;   /* alpha 0: the mixed draw's mix leaves the base as it is */

            read_packed(data + i * stride + 28u, n);
            read_packed(data + i * stride + 32u, tn);
            read_packed(data + i * stride + 36u, bn);
            for (int l = 0; l < 2; l++)
                if (pass_light[p][l] >= 0)
                    dynlight_corner(lights[pass_light[p][l]], c, n, tn, bn, uv[l], &w[l]);
            memcpy(o, c, NGL_CORNER_FLOATS * sizeof(float));
            o[3] = uv[0][0];
            o[4] = uv[0][1];
            o[5] = uv[1][0];
            o[6] = uv[1][1];
            memcpy(&o[7], &white_clear, sizeof white_clear);
            o[8] = w[0];
            o[9] = w[1];
            o[10] = 0.0f;
        }
    ngl_mesh_free_triangles(&t);
    *corner_count = corners;
    return passes;
}

uint32_t ngl_mesh_drifted_corners(uint32_t section, float *out, uint32_t max)
{
    uint32_t sky = sky_material(section), count;
    struct ngl_section_triangles t;
    float du, dv;
    double time;        /* [waw-decomp/bro1] 2026-12-01 C5: the full-precision clock (ngl_frame_clock.c) */

    if (!sky)
        return 0;
    time = ngl_frame_clock_shader_seconds();
    {
        static unsigned long calls;

        if (calls++ % 2000 == 0 && calls < 8000)
            fprintf(stderr, "[mesh] sky drift: NGL time %g s, layer drift %g %g\n", time, real(sky + SKY_DRIFT_U),
                    real(sky + SKY_DRIFT_V));
    }
    {   /* the drift's fraction taken in double, then made a float (no float product of a large time) */
        const double u = (double)real(sky + SKY_DRIFT_U) * time * SKY_DRIFT_SCALE;
        const double v = (double)real(sky + SKY_DRIFT_V) * time * SKY_DRIFT_SCALE;

        du = isfinite(u) ? (float)(u - (double)(int64_t)u) : 0.0f;
        dv = isfinite(v) ? (float)(v - (double)(int64_t)v) : 0.0f;
    }
    if (!isfinite(du) || !isfinite(dv) || fabsf(du) > 1.0e6f || fabsf(dv) > 1.0e6f || (du == 0.0f && dv == 0.0f))
        return 0;
    du -= (float)(int32_t)du;       /* the fraction, as the game keeps it (truncated toward zero) */
    dv -= (float)(int32_t)dv;
    if (ngl_mesh_section_triangles(section, &t) != NGL_SECTION_OK)
        return 0;
    count = t.corner_count <= max ? t.corner_count : 0;
    for (uint32_t i = 0; i < count; i++) {
        memcpy(&out[i * NGL_CORNER_FLOATS], &t.corners[i * NGL_CORNER_FLOATS], NGL_CORNER_FLOATS * sizeof(float));
        out[i * NGL_CORNER_FLOATS + 3] += du;
        out[i * NGL_CORNER_FLOATS + 4] += dv;
    }
    ngl_mesh_free_triangles(&t);
    return count;
}

unsigned ngl_mesh_section_layer(uint32_t section)
{
    uint32_t sky = sky_material(section);
    uint32_t layer = sky ? word(sky + SKY_LAYER) : 0;

    return layer < 256 ? layer : 255;
}

/* cdOcean's waves. Its vertex program (0x0089DA40, 60 instructions; nv2a_vsh.py --show) takes a corner's x and y (v0),
 * turns them by the node's matrix (c12, c13: its first two rows, without the position), adds four waves to the water's
 * level (c20.x) for the height, turns that back into the mesh's z (c18: the third row of the node's scaled inverse,
 * without its position), and makes stages 0-2's texture coordinates from the turned x and y (c21-c23: a scale, minus a
 * drift); stage 3 gets v1 as it is, and oD0's alpha the foam. cdOcean_SetWaveConstants (0x0004F810) makes those
 * constants each frame from the material's wave set, a 0xD0-byte entry of the table at 0x00901B30:
 *   +0x00 the level; +0x04 how much of the second layer shows (pixel c0.a); +0x08 the foam's scale;
 *   +0x10, +0x14 stage 0's drift and +0x20, +0x24 stages 1 and 2's (texture repeats a second, times NGL's clock);
 *   +0x30..+0x44 the three stages' tile sizes (x, y each; the scale is 1 / max(1, size));
 *   per wave i (0-3): +0x50 + 8i its origin (x, y), +0x70 + 4i its heading in degrees (the direction is (sin, cos)),
 *   +0x80 + 4i the distance over which it dies away, +0x90 + 4i its wavelength, +0xA0 + 4i its height,
 *   +0xB0 + 4i its phase and +0xC0 + 4i its speed (in turns and turns a second).
 * A wave's height at a corner: its height x (1 - min(1, d / max(1, distance))) x cos(d x 2 pi / max(1, wavelength) +
 * (phase + speed x time) x 2 pi), d being how far along its direction the corner is from its origin, either way (the
 * game's own cosine is a polynomial; the vertex program's c2 and c3). Time is NGL's clock (0x00901E90), which follows
 * the game's time, so the waves move at the game's speed whatever the frame rate. The pixel shader (0x0089E498, all
 * four stages) is stage 0 mixed with stage 1 by stage 1's alpha x c0.a, plus the foam, times stage 3: ngl_vk draws it
 * as a two-texture mix (by the second's alpha x the corners', c0.a: blend_by_alpha) times the third, fogged as the
 * final combiner does. The foam (stage 2, material +0x30) is added: its texture x its alpha x the color's alpha,
 * which the vertex program makes the crests' share (oD0.w = c32 . (cos_i x (1 - fade_i)), c32_i = +0x08 / 4 x
 * clamp(round(height_i), 0, 1); cdOcean_SetWaveConstants, 0x0004F810), at coordinates x / max(1, +0x40),
 * y / max(1, +0x44) less stage 1's drift (c23). ngl_vk draws it as a second, added draw (ngl_mesh_ocean_foam_texture),
 * times stage 3 at its own coordinates (v1, kept in the foam's corners where the normal goes, as for the water).
 * The editor's live copy of a wave set (0x00902124 set) isn't followed.
 * cdRiver's vertex program (0x0089CDB0) is the same 60 instructions but for four: stages 0-2 take the corner's own
 * coordinates (v1, at 8) less each stage's drift, not its turned x and y times a scale, and stage 3 takes v2 (at 16).
 * Its eight pixel shaders (0x0089D8F8) are cdOcean's, word for word (run 129). */
#define OCEAN_WAVE_SETS      0x00901B30u
#define OCEAN_WAVE_SET_BYTES 0xD0u
#define OCEAN_WAVE_SET_COUNT 4u         /* the editor's index is held to 0-3 */
#define OCEAN_EDITING        0x00902124u
#define OCEAN_TWO_PI         6.2831855f

struct ocean_constants {
    float level, second, foam;
    float scale[3][2], drift[3][2];     /* stages 0, 1 and the foam's */
    float crest[4];                     /* each wave's share of the foam (c32) */
    float origin[4][2], direction[4][2], fade[4], wavenumber[4], height[4], phase[4];
};

static float at_least_one(float f)
{
    return isfinite(f) && f > 1.0f ? f : 1.0f;
}

/* The fraction of x (x - floor(x)); 0 for a value that isn't a number or is too big to have one. */
static float fraction(double x)        /* [waw-decomp/bro1] 2026-12-01 C5: in double */
{
    return isfinite(x) ? (float)(x - floor(x)) : 0.0f;
}

static int ocean_constants(uint32_t set, double time, struct ocean_constants *o)
{
    if (!readable(set) || !readable(set + OCEAN_WAVE_SET_BYTES - 1))
        return 0;
    o->level = real(set + 0x00);
    o->second = real(set + 0x04);
    o->foam = real(set + 0x08);
    for (int s = 0; s < 3; s++)
        for (int k = 0; k < 2; k++) {
            o->scale[s][k] = 1.0f / at_least_one(real(set + 0x30 + 8u * (uint32_t)s + 4u * (uint32_t)k));
            o->drift[s][k] = fraction(real(set + (s ? 0x20u : 0x10u) + 4u * (uint32_t)k) * time);
        }
    for (uint32_t i = 0; i < 4; i++) {
        float heading = real(set + 0x70 + 4 * i) * 0.017453292f;

        o->origin[i][0] = real(set + 0x50 + 8 * i);
        o->origin[i][1] = real(set + 0x54 + 8 * i);
        o->direction[i][0] = sinf(heading);
        o->direction[i][1] = cosf(heading);
        o->fade[i] = 1.0f / at_least_one(real(set + 0x80 + 4 * i));
        o->wavenumber[i] = OCEAN_TWO_PI / at_least_one(real(set + 0x90 + 4 * i));
        o->height[i] = real(set + 0xA0 + 4 * i);
        o->phase[i] = fraction(real(set + 0xB0 + 4 * i) + real(set + 0xC0 + 4 * i) * time) * OCEAN_TWO_PI;
        o->crest[i] = o->foam * 0.25f * fminf(fmaxf(roundf(real(set + 0xA0 + 4 * i)), 0.0f), 1.0f);
    }
    for (size_t i = 0; i < sizeof *o / sizeof(float); i++)
        if (!isfinite(((const float *)o)[i]))
            return 0;
    return 1;
}

int ngl_mesh_ocean_corners(uint32_t section, const float world[16], float *out, float *foam, uint32_t max)
{
    uint32_t material = word(section + 0x04), set, count;
    struct ngl_section_triangles t;
    struct ocean_constants o;
    float inverse[3], det;
    uint32_t alpha;

    int river = section_class(section) == CDRIVER_REGISTER;

    if (!waves_class(section_class(section)))
        return -1;
    set = readable(material + OCEAN_WAVE_SET) ? word(material + OCEAN_WAVE_SET) : OCEAN_WAVE_SET_COUNT;
    if (set >= OCEAN_WAVE_SET_COUNT)
        return 0;
    if (!ocean_constants(OCEAN_WAVE_SETS + set * OCEAN_WAVE_SET_BYTES, ngl_frame_clock_shader_seconds(), &o))
        return 0;
    /* the third row of the inverse of the node's turn and scale (rows 0-2 of world): z's share of x, y and z */
    det = world[0] * (world[5] * world[10] - world[6] * world[9]) -
          world[1] * (world[4] * world[10] - world[6] * world[8]) +
          world[2] * (world[4] * world[9] - world[5] * world[8]);
    if (!isfinite(det) || fabsf(det) < 1.0e-12f)
        return 0;
    inverse[0] = (world[4] * world[9] - world[5] * world[8]) / det;
    inverse[1] = -(world[0] * world[9] - world[1] * world[8]) / det;
    inverse[2] = (world[0] * world[5] - world[1] * world[4]) / det;
    if (ngl_mesh_section_triangles(section, &t) != NGL_SECTION_OK)
        return 0;
    count = t.corner_count <= max ? t.corner_count : 0;
    alpha = (uint32_t)(fminf(fmaxf(isfinite(o.second) ? o.second : 0.0f, 0.0f), 1.0f) * 255.0f + 0.5f);
    for (uint32_t i = 0; i < count; i++) {
        float *c = &out[i * NGL_CORNER_FLOATS];
        float x, y, u, v, height = o.level, crests = 0.0f;
        uint32_t bgra = alpha << 24 | 0x00FFFFFFu;

        memcpy(c, &t.corners[i * NGL_CORNER_FLOATS], NGL_CORNER_FLOATS * sizeof(float));
        u = c[3];       /* cdRiver's own coordinates (v1) */
        v = c[4];
        x = c[0] * world[0] + c[1] * world[1];  /* as the program turns v0: dot with the matrix's first rows */
        y = c[0] * world[4] + c[1] * world[5];
        for (int w = 0; w < 4; w++) {
            float d = fabsf((x - o.origin[w][0]) * o.direction[w][0] + (y - o.origin[w][1]) * o.direction[w][1]);
            float fade = fminf(fmaxf(d * o.fade[w], 0.0f), 1.0f);

            float wave = (1.0f - fade) * cosf(d * o.wavenumber[w] + o.phase[w]);

            height += o.height[w] * wave;
            crests += o.crest[w] * wave;
        }
        c[2] = x * inverse[0] + y * inverse[1] + height * inverse[2];
        c[3] = (river ? u : x * o.scale[0][0]) - o.drift[0][0];
        c[4] = (river ? v : y * o.scale[0][1]) - o.drift[0][1];
        c[5] = (river ? u : x * o.scale[1][0]) - o.drift[1][0];
        c[6] = (river ? v : y * o.scale[1][1]) - o.drift[1][1];
        memcpy(&c[7], &bgra, sizeof bgra);
        if (foam) {     /* the same corner with the foam's coordinates, and its share of the foam as the alpha */
            float *f = &foam[i * NGL_CORNER_FLOATS];
            uint32_t share = (uint32_t)(fminf(fmaxf(crests, 0.0f), 1.0f) * 255.0f + 0.5f) << 24 | 0x00FFFFFFu;

            memcpy(f, c, NGL_CORNER_FLOATS * sizeof(float));
            f[3] = (river ? u : x * o.scale[2][0]) - o.drift[2][0];
            f[4] = (river ? v : y * o.scale[2][1]) - o.drift[2][1];
            f[5] = f[6] = 0.0f;
            memcpy(&f[7], &share, sizeof share);
            f[10] = 0.0f;   /* stage 3's coordinates stay at 8 and 9, as the water's */
        }
    }
    {
        static uint32_t shown[4];
        static unsigned shown_count;
        unsigned s = 0;

        while (s < shown_count && shown[s] != section)
            s++;
        if (s == shown_count && shown_count < 4 && count) {
            shown[shown_count++] = section;
            fprintf(stderr, "[mesh] %s section 0x%08X: wave set %u (editing %u): level %g, second layer %g, foam %g "
                    "(tiles %g %g), tiles "
                    "%g %g; waves (height, wavelength, fade, heading) %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g "
                    "%g %g; first corner (%g %g %g) uv (%g %g), %u corners\n", river ? "river" : "ocean", section, set,
                    word(OCEAN_EDITING),
                    o.level, o.second, o.foam, 1.0f / o.scale[2][0], 1.0f / o.scale[2][1],
                    1.0f / o.scale[0][0], 1.0f / o.scale[0][1],
                    o.height[0], OCEAN_TWO_PI / o.wavenumber[0], 1.0f / o.fade[0], real(OCEAN_WAVE_SETS + set *
                    OCEAN_WAVE_SET_BYTES + 0x70), o.height[1], OCEAN_TWO_PI / o.wavenumber[1], 1.0f / o.fade[1],
                    real(OCEAN_WAVE_SETS + set * OCEAN_WAVE_SET_BYTES + 0x74), o.height[2], OCEAN_TWO_PI /
                    o.wavenumber[2], 1.0f / o.fade[2], real(OCEAN_WAVE_SETS + set * OCEAN_WAVE_SET_BYTES + 0x78),
                    o.height[3], OCEAN_TWO_PI / o.wavenumber[3], 1.0f / o.fade[3], real(OCEAN_WAVE_SETS + set *
                    OCEAN_WAVE_SET_BYTES + 0x7C), out[0], out[1], out[2], out[3], out[4], count);
        }
    }
    ngl_mesh_free_triangles(&t);
    return (int)count;
}

void ngl_mesh_report_untextured(uint32_t section)
{
    uint32_t material = word(section + 0x04), register_function = section_class(section);
    uint32_t name = material ? word(material + 0x18) : 0, texture = material ? word(material + 0x1C) : 0;
    const char *class_name = "unknown";
    char text[33] = "";

    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++)
        if (classes[i].register_function == register_function)
            class_name = classes[i].name;
    for (uint32_t i = 0; i < 32 && readable(name + i); i++) {
        char c = (char)((word((name + i) & ~3u) >> (8 * ((name + i) & 3u))) & 255u);

        text[i] = c >= 32 && c <= 126 ? c : '.';
        text[i + 1] = 0;
    }
    fprintf(stderr, "[mesh] section 0x%08X without a texture: material 0x%08X, class %s (0x%08X), uv offset %u, "
            "texture (+0x1C) 0x%08X, name (+0x18) 0x%08X \"%s\"\n", section, material, class_name, register_function,
            section_uv_offset(section), texture, name, text);
}

static void add_triangle(uint16_t *out, uint32_t *n, uint32_t a, uint32_t b, uint32_t c)
{
    if (a == b || b == c || a == c)
        return;     /* a strip's joins */
    out[(*n)++] = (uint16_t)a;
    out[(*n)++] = (uint16_t)b;
    out[(*n)++] = (uint16_t)c;
}

/* A vertex's normal (a class's normal column) into out[3]; 0, 0, 0 when it has none or it isn't a usable one. */
static void read_normal(uint32_t at, uint32_t normal, float out[3])
{
    out[0] = out[1] = out[2] = 0.0f;
    if (normal == NORMAL_PACKED) {
        uint32_t n = word(at + 12);

        out[0] = (float)((int32_t)(n << 21) >> 21) / 1023.0f;
        out[1] = (float)((int32_t)(n << 10) >> 21) / 1023.0f;
        out[2] = (float)((int32_t)n >> 22) / 511.0f;
    } else if (normal) {
        for (int k = 0; k < 3; k++)
            out[k] = real(at + normal + 4u * (uint32_t)k);
    }
    for (int k = 0; k < 3; k++)
        if (!isfinite(out[k]) || fabsf(out[k]) > 2.0f)
            out[0] = out[1] = out[2] = 0.0f;
}

int ngl_mesh_section_triangles(uint32_t section, struct ngl_section_triangles *t)
{
    uint32_t prim = word(section + 0x28), index_count = word(section + 0x2C), index_list = word(section + 0x30);
    uint32_t corners = word(section + 0x40), data = word(section + 0x44), stride = word(section + 0x50);
    const struct material_class *c = section_class_info(section);
    uint32_t uv = c ? c->uv : 0, lightmap_uv = c ? c->lightmap_uv : 0, color = c ? c->color : 0, count, i, n = 0;
    uint32_t normal = c && (c->normal == NORMAL_PACKED ? stride >= 16 : c->normal + 12 <= stride) ? c->normal : 0;
    uint32_t third_uv = c ? c->third_uv : 0;
    uint16_t *index;

    memset(t, 0, sizeof *t);
    int floats = waves_class(section_class(section)) ? 2 : 3;  /* their z: ngl_mesh_ocean_corners */

    if (corners > MAX_SECTION_CORNERS)  /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("MAX_SECTION_CORNERS (%u) reached: a section of %u corners is not drawn", MAX_SECTION_CORNERS,
                        corners);
    if (!corners || corners > MAX_SECTION_CORNERS || !data || stride < 12 || stride > 256 ||
        !readable(data + corners * stride - 1))
        return NGL_SECTION_NO_VERTICES;
    if (index_count && !readable(index_list + index_count * 2 - 1))
        return NGL_SECTION_NO_VERTICES;
    if (!index_count && word(section + 0x38))
        return NGL_SECTION_PUSH_BUFFER;
    if (prim < PRIM_TRIANGLE_LIST || prim > PRIM_QUAD_LIST)
        return NGL_SECTION_NOT_TRIANGLES;

    t->corners = malloc((size_t)corners * NGL_CORNER_FLOATS * sizeof(float));
    count = index_count ? index_count : corners;
    t->indices = malloc((size_t)(count < 3 ? 3 : count) * 3 * sizeof(uint16_t) * 2);
    index = malloc((size_t)count * sizeof(uint16_t));
    if (!t->corners || !t->indices || !index) {
        free(index);
        ngl_mesh_free_triangles(t);
        return NGL_SECTION_NO_VERTICES;
    }
    for (i = 0; i < corners; i++) {
        for (int k = 0; k < 3; k++) {
            float f = k < floats ? real(data + i * stride + 4u * (uint32_t)k) : 0.0f;

            if (!isfinite(f) || fabsf(f) > FAR_AWAY) {
                free(index);
                ngl_mesh_free_triangles(t);
                return NGL_SECTION_NOT_FLOATS;
            }
            t->corners[i * NGL_CORNER_FLOATS + (uint32_t)k] = f;
        }
        for (int k = 0; k < 2; k++) {
            float f = uv ? real(data + i * stride + uv + 4u * (uint32_t)k) : 0.0f;
            float g = lightmap_uv ? real(data + i * stride + lightmap_uv + 4u * (uint32_t)k) : 0.0f;

            t->corners[i * NGL_CORNER_FLOATS + 3 + (uint32_t)k] = isfinite(f) ? f : 0.0f;
            t->corners[i * NGL_CORNER_FLOATS + 5 + (uint32_t)k] = isfinite(g) ? g : 0.0f;
        }
        {
            uint32_t bgra = color ? word(data + i * stride + color) : 0xFFFFFFFFu;

            memcpy(&t->corners[i * NGL_CORNER_FLOATS + 7], &bgra, sizeof bgra);
        }
        if (third_uv) {
            for (int k = 0; k < 2; k++) {
                float f = real(data + i * stride + third_uv + 4u * (uint32_t)k);

                t->corners[i * NGL_CORNER_FLOATS + 8 + (uint32_t)k] = isfinite(f) ? f : 0.0f;
            }
            t->corners[i * NGL_CORNER_FLOATS + 10] = 0.0f;
        } else {
            read_normal(data + i * stride, normal, &t->corners[i * NGL_CORNER_FLOATS + 8]);
        }
    }
    t->corner_count = corners;
    for (i = 0; i < count; i++) {
        uint32_t v = index_count ? (uint32_t)(MEM32(index_list + (i & ~1u) * 2) >> ((i & 1u) * 16)) & 0xFFFFu : i;

        index[i] = (uint16_t)(v < corners ? v : 0);
    }
    switch (prim) {
    case PRIM_TRIANGLE_LIST:
        for (i = 0; i + 2 < count; i += 3)
            add_triangle(t->indices, &n, index[i], index[i + 1], index[i + 2]);
        break;
    case PRIM_TRIANGLE_STRIP:
        for (i = 0; i + 2 < count; i++)
            add_triangle(t->indices, &n, index[i], index[i + 1 + (i & 1u)], index[i + 2 - (i & 1u)]);
        break;
    case PRIM_TRIANGLE_FAN:
        for (i = 1; i + 1 < count; i++)
            add_triangle(t->indices, &n, index[0], index[i], index[i + 1]);
        break;
    case PRIM_QUAD_LIST:
        for (i = 0; i + 3 < count; i += 4) {
            add_triangle(t->indices, &n, index[i], index[i + 1], index[i + 2]);
            add_triangle(t->indices, &n, index[i], index[i + 2], index[i + 3]);
        }
        break;
    }
    free(index);
    t->index_count = n;
    if (!n) {
        ngl_mesh_free_triangles(t);
        return NGL_SECTION_NOT_TRIANGLES;
    }
    return NGL_SECTION_OK;
}

void ngl_mesh_free_triangles(struct ngl_section_triangles *t)
{
    free(t->corners);
    free(t->indices);
    memset(t, 0, sizeof *t);
}

/* [acct2-bro] 2026-11-28 bro1128 caps: the once-a-session line of a limit reached (ngl_mesh.h NGL_CAP_REACHED) */
void ngl_cap_reached(const char *format, ...)
{
    va_list args;

    fputs("[caps] ", stderr);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputs(" (said once a session)\n", stderr);
}

/* ---- skinning ------------------------------------------------------------------------------------------------ */

unsigned ngl_mesh_section_bone_count(uint32_t section)
{
    uint32_t count = word(section + 0x08);

    if (section_class(section) != CDCHAR_REGISTER || word(section + 0x50) != CDCHAR_STRIDE)
        return 0;
    if (count > MAX_BONES)  /* [acct2-bro] 2026-11-28 bro1128 caps */
        NGL_CAP_REACHED("MAX_BONES (%u) reached: a skinned section names %u bones; it is drawn without them",
                        MAX_BONES, count);
    return count && count <= MAX_BONES && readable(word(section + 0x0C)) ? count : 0;
}

/* The inverse of an affine row-vector matrix (rotation and scale in the top 3x3, translation in row 3). */
static void invert_affine(const float m[16], float out[16])
{
    float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    float r = det != 0.0f ? 1.0f / det : 0.0f;

    memset(out, 0, 16 * sizeof(float));
    out[0] = (e * i - f * h) * r;
    out[1] = (c * h - b * i) * r;
    out[2] = (b * f - c * e) * r;
    out[4] = (f * g - d * i) * r;
    out[5] = (a * i - c * g) * r;
    out[6] = (c * d - a * f) * r;
    out[8] = (d * h - e * g) * r;
    out[9] = (b * g - a * h) * r;
    out[10] = (a * e - b * d) * r;
    for (int k = 0; k < 3; k++)
        out[12 + k] = -(m[12] * out[0 + k] + m[13] * out[4 + k] + m[14] * out[8 + k]);
    out[15] = 1.0f;
}

/* Whether the four bytes at +28 are the weights (they add up to about 255 in the first vertices) or the ones at +24
 * are: the decoded vertex layout names them only v3 and v4. */
static int weights_at_28(uint32_t data, uint32_t corners)
{
    int sum28 = 0, sum24 = 0;

    for (uint32_t v = 0; v < corners && v < 16; v++) {
        uint32_t s24 = word(data + v * CDCHAR_STRIDE + 24), s28 = word(data + v * CDCHAR_STRIDE + 28), a = 0, b = 0;

        for (int k = 0; k < 4; k++) {
            a += (s24 >> (8 * k)) & 255u;
            b += (s28 >> (8 * k)) & 255u;
        }
        sum24 += a >= 250 && a <= 260;
        sum28 += b >= 250 && b <= 260;
    }
    return sum28 >= sum24;
}

/* [acct2-bro] 2026-11-08 BRO_SKIN_WATCH=1 (owner 10:12: "in BRO I also noticed the NPC randomly get wide or narrow"):
 * each skinned draw's bone palette and world matrix measured. A rigid bone's three rows are 1 long, so a palette row
 * well away from 1 stretches its corners along that axis. Every 600 frames a line: how many skinned draws had a
 * palette row below 0.9 or above 1.1, and how many a world row; the first 40 such draws with their mesh, section,
 * flags, bone count, the extremes and the frame. Off by default; changes nothing that is drawn. */
static int skin_watch_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *v = getenv("BRO_SKIN_WATCH");

        on = v && *v && *v != '0';
    }
    return on;
}

static void row_lengths(const float m[16], float *lo, float *hi)
{
    for (int r = 0; r < 3; r++) {
        float l = sqrtf(m[4 * r] * m[4 * r] + m[4 * r + 1] * m[4 * r + 1] + m[4 * r + 2] * m[4 * r + 2]);

        if (l < *lo)
            *lo = l;
        if (l > *hi)
            *hi = l;
    }
}

static void watch_skin(const struct ngl_mesh_draw *d, uint32_t section, const float palette[][16], uint32_t count,
                       uint32_t flags)
{
    static int shown;
    float lo = 1e9f, hi = 0.0f, world_lo = 1e9f, world_hi = 0.0f;
    int odd, world_odd;

    for (uint32_t i = 0; i < count; i++)
        row_lengths(palette[i], &lo, &hi);
    row_lengths(d->world, &world_lo, &world_hi);
    odd = lo < 0.9f || hi > 1.1f;
    world_odd = world_lo < 0.9f || world_hi > 1.1f;
    skin_draws++;
    skin_odd += odd;
    skin_world_odd += world_odd;
    skin_world_odd_shadow += world_odd && d->shadow_scene;
    if ((odd || world_odd) && shown < 40) {
        shown++;
        fprintf(stderr, "[skin] frame %lu: mesh 0x%08X section 0x%08X flags 0x%X, %u bones: palette rows %.3f-%.3f, "
                "world rows %.3f-%.3f%s\n", frames, d->mesh, section, flags, count, lo, hi, world_lo, world_hi,
                d->shadow_scene ? " (the shadow scene)" : "");
    }
}

uint32_t ngl_mesh_skinned_corners(const struct ngl_mesh_draw *d, uint32_t section, float *out, uint32_t max)
{
    static float palette[MAX_BONES][16];
    uint32_t count = ngl_mesh_section_bone_count(section), corners = word(section + 0x40), data = word(section + 0x44);
    uint32_t list = word(section + 0x0C), bind = word(d->mesh + 0x14), flags = d->skin_flags, weights, slots;
    float world_inverse[16], bone[16], bind_matrix[16], step[16];

    if (!count || !(flags & SKIN_FLAGS) || !readable(d->bones) || !corners || corners > max ||
        !readable(data + corners * CDCHAR_STRIDE - 1) || ((flags & (0x04u | 0x08u)) && !readable(bind)))
        return 0;
    if (flags & 0x04u)
        invert_affine(d->world, world_inverse);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t number = (word(list + (i & ~1u) * 2) >> ((i & 1u) * 16)) & 0xFFFFu;

        read_matrix(d->bones + number * 64u, 0, bone);
        if (i == 0) {           /* [waw-decomp/bro1] 2026-11-30 the proof's count: bones read between updates */
            static unsigned long between, restored, reads;
            int state = bro_server_step_skeleton_state(d->bones);

            between += state == 1;
            restored += state == 2;
            if (state == 2 && bro_viewstate_on()) {
                /* [waw-decomp/bro1] 2026-12-01 P9 cross-frame: this draw's body is placed between updates but its
                 * bones were put back to the update before the picture read them (BRO_RESTORE_AFTER_DRAW=0) */
                static struct bro_viewstate_slot vs_bones = { .name = "skeleton drawn vs restored (ngl_mesh.c)" };
                char what[160];

                snprintf(what, sizeof what, "mesh 0x%08X read bones 0x%08X already restored to the update, its body "
                         "drawn between updates", d->mesh, d->bones);
                bro_viewstate_mismatch_kind(&vs_bones, BRO_MISMATCH_FRAME, what);
            }
            if (++reads % 20000 == 0)
                fprintf(stderr, "[skin] %lu skinned draws: %lu read a skeleton drawn between updates, %lu one already "
                        "put back (restored before the picture)\n", reads, between, restored);
        }
        if (flags & (0x04u | 0x08u)) {
            read_matrix(bind + number * 64u, 1, bind_matrix);
            multiply(bind_matrix, bone, step);
            if (flags & 0x04u)
                multiply(step, world_inverse, palette[i]);
            else
                memcpy(palette[i], step, sizeof step);
        } else {
            memcpy(palette[i], bone, sizeof bone);
        }
    }
    if (skin_watch_on())
        watch_skin(d, section, (const float (*)[16])palette, count, flags);
    weights = weights_at_28(data, corners) ? 28u : 24u;
    slots = weights == 28u ? 24u : 28u;
    uint32_t unweighted = 0, first_unweighted = 0;
    for (uint32_t v = 0; v < corners; v++) {
        uint32_t at = data + v * CDCHAR_STRIDE, w = word(at + weights), s = word(at + slots);
        float p[3] = { real(at), real(at + 4), real(at + 8) }, sum[3] = { 0.0f, 0.0f, 0.0f }, total = 0.0f;
        float normal[3], turned[3] = { 0.0f, 0.0f, 0.0f };
        float *o = out + v * NGL_CORNER_FLOATS;

        read_normal(at, NORMAL_PACKED, normal);     /* cdChar's (NORMPACKED3 at +12) */
        for (int k = 0; k < 4; k++) {
            float weight = (float)((w >> (8 * k)) & 255u);
            uint32_t slot = (s >> (8 * k)) & 255u;
            const float *m;

            if (weight == 0.0f || slot >= count)
                continue;
            m = palette[slot];
            for (int c = 0; c < 3; c++) {
                sum[c] += weight * (p[0] * m[0 + c] + p[1] * m[4 + c] + p[2] * m[8 + c] + m[12 + c]);
                turned[c] += weight * (normal[0] * m[0 + c] + normal[1] * m[4 + c] + normal[2] * m[8 + c]);
            }
            total += weight;
        }
        /* A corner none of whose slots names one of the section's bones (or with no weight at all) would stay where
         * the bind pose has it, far from the posed mesh (the first-person sleeve was pulled into a spike): it goes with
         * the section's first bone instead. */
        if (total <= 0.0f) {
            const float *m = palette[0];

            if (!unweighted++)
                first_unweighted = v;
            for (int c = 0; c < 3; c++) {
                sum[c] = p[0] * m[0 + c] + p[1] * m[4 + c] + p[2] * m[8 + c] + m[12 + c];
                turned[c] = normal[0] * m[0 + c] + normal[1] * m[4 + c] + normal[2] * m[8 + c];
            }
            total = 1.0f;
        }
        for (int c = 0; c < 3; c++)
            o[c] = isfinite(sum[c]) ? sum[c] / total : p[c];
        o[3] = real(at + 16);       /* cdChar's base texture coordinates */
        o[4] = real(at + 20);
        if (!isfinite(o[3]) || !isfinite(o[4]))
            o[3] = o[4] = 0.0f;
        o[5] = o[6] = 0.0f;         /* no lightmap; the color white */
        {
            uint32_t white = 0xFFFFFFFFu;

            memcpy(&o[7], &white, sizeof white);
        }
        for (int c = 0; c < 3; c++)                 /* the shader normalizes */
            o[8 + c] = isfinite(turned[c]) ? turned[c] / total : normal[c];
    }
    {
        static int sections_shown;

        if (unweighted && sections_shown < 8) {
            uint32_t at = data + first_unweighted * CDCHAR_STRIDE;

            sections_shown++;
            fprintf(stderr, "[mesh] skin: section 0x%08X: %u of %u corners name none of its %u bones (weights at +%u); "
                    "corner %u: slots %08X weights %08X\n", section, unweighted, corners, count, weights,
                    first_unweighted, word(at + slots), word(at + weights));
        }
    }
    return corners;
}
