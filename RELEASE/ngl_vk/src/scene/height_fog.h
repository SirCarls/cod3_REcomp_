// The fog that thins with height (ngl_vk.h fog_thinning, fog_distance) of one mesh draw, written as the two vec4s
// mesh.vert reads in the draw's slot (FOG_HEIGHT_FLOATS_AT). World at War uses it; a draw that sets neither number is
// left as it was.
#pragma once

#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class HeightFog {
public:
    // Written for every draw of every frame: vec4 31 says whether the draw uses it (all zero: it doesn't, and
    // mesh.vert leaves the distance alone and does not read vec4 30).
    static void write(float *slot, const ngl_vk_mesh_draw &draw);

private:
    static bool is_used_by(const ngl_vk_mesh_draw &draw);
};

}  // namespace
