// The renderer's shaders, as SPIR-V. They are compiled from shaders/ when the library is built (CMakeLists.txt) and
// their words are part of each game's executable (parts/01_shader_code.inc).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

struct ShaderCode {
    const uint32_t *words;
    size_t bytes;
};

// Each is named after its file in shaders/. (Those that no class uses yet are still named in part 01.)
namespace shaders {

extern const ShaderCode quad_vert;          // one triangle over the whole viewport
extern const ShaderCode quad2d_vert;        // the 2D quads
extern const ShaderCode quad2d_frag;

// What FullscreenPipelines draws with it:
extern const ShaderCode quad_frag;          // a picture as it is
extern const ShaderCode dof_blur_frag;      // depth of field: a blur along one axis,
extern const ShaderCode dof_mix_frag;       // mixed in by the depth
extern const ShaderCode tint_frag;          // the tint, the film, the motion blur and the afterimage
extern const ShaderCode effect_depth_frag;  // the effect layer: its depth filled from the scene's,
extern const ShaderCode effect_back_frag;   // and its color blended back over the picture
extern const ShaderCode glow_first_frag;    // the sky glow: what glows,
extern const ShaderCode glow_blur_frag;     // blurred,
extern const ShaderCode glow_add_frag;      // and added to the picture
extern const ShaderCode bloom_first_frag;   // the IW games' bloom: what is bright,
extern const ShaderCode bloom_blur_frag;    // and blurred
extern const ShaderCode sky_bleed_frag;     // their sky's light over what stands before it
extern const ShaderCode output_frag;        // a picture through a color table
extern const ShaderCode window_cas_frag;    // AMD FidelityFX CAS
extern const ShaderCode window_easu_frag;   // AMD FSR 1's scaling up
extern const ShaderCode window_rcas_frag;   // and its sharpening
extern const ShaderCode sea_sheet_vert;     // the sea: the far sheet's corners,
extern const ShaderCode sea_tile_vert;      // the moving tiles',
extern const ShaderCode sea_water_frag;     // and the surface of both
extern const ShaderCode cut_out_vert;       // the closed shapes that it stays out of: their corners,
extern const ShaderCode cut_out_frag;       // and their marks

extern const ShaderCode mesh_camo_frag;     // CamoPaint: mesh.frag's build that paints a gun with its camo

}  // namespace shaders

}  // namespace
