// The far sea (ngl_vk/sea_water.h, NGL_VK_SEA_SHEET): a flat mesh of the level, as World at War's
// "water_dynamic_far" vertex shader places it.
#version 450
#extension GL_GOOGLE_include_directive : require
#include "sea_water_draw.glsl"

layout(location = 0) in vec3 corner_place;
layout(location = 1) in vec3 corner_tangent;
layout(location = 2) in vec4 corner_color;
layout(location = 3) in vec3 corner_normal;

layout(location = 0) out vec4 color;
layout(location = 1) out vec3 surface;          // the ripples' coordinates, and the foam the corner brings along
layout(location = 2) out vec3 place;            // from the eye
layout(location = 3) out vec3 normal;
layout(location = 4) out vec3 tangent;
layout(location = 5) out vec3 seen_at;          // where in the finished picture: x and y are divided by z, the
                                                // distance ahead
layout(location = 6) out vec3 mirrored_at;      // the same for what the water mirrors (the tiles' alone)
layout(location = 7) out vec4 push;             // how ripples along x (x, y) and y (z, w) move what is seen through it
layout(location = 8) out float shore_share;     // how close to the shore (the tiles' alone)
layout(location = 9) flat out int draw_number;

const float SURFACE_PER_UNIT = 0.04;            // one coordinate for 25 units
const float LEAST_HEIGHT = 5.0;                 // the surface is never closer to the eye's height than this

void main()
{
    SeaWaterDraw water = sea_draws[gl_InstanceIndex];
    vec4 placed = water.world * vec4(corner_place, 1.0);
    float height = water.tile.z;

    placed.z += (LEAST_HEIGHT - min(abs(height), LEAST_HEIGHT)) * sign(height);
    vec4 clip = water.view_projection * placed;

    color = corner_color;
    surface = vec3(corner_place.xy * SURFACE_PER_UNIT, 0.0);
    place = placed.xyz;
    normal = corner_normal;
    tangent = corner_tangent;
    seen_at = vec3(clip.xy * water.picture_lookup.xy + clip.w * water.picture_lookup.zw, clip.w);
    mirrored_at = seen_at;
    push = vec4(0.0);
    shore_share = 0.0;
    draw_number = gl_InstanceIndex;
    gl_Position = vec4(clip.xy * water.view_part.xy + clip.w * water.view_part.zw, clip.zw);
    gl_Position.y = -gl_Position.y;             // Direct3D's clip space has y up, Vulkan's down
}
