// A moving tile of the sea near the eye (ngl_vk/sea_water.h, NGL_VK_SEA_TILE): 17 x 17 corners the game works out itself,
// two steps of its own clock at once, as World at War's "water_dynamic_near" vertex shader unpacks and blends them.
#version 450
#extension GL_GOOGLE_include_directive : require
#include "sea_water_draw.glsl"

layout(location = 0) in uvec4 older_place;      // x, y, z of a corner in 1/8 cells, w: foam and a wrap
layout(location = 1) in uvec4 older_slopes;     // two of the surface's directions, x and y of each
layout(location = 2) in vec4 corner_color;
layout(location = 3) in uvec4 cell;             // x, y: where in the sea; z: how close to the shore; w: how old the step is
layout(location = 4) in uvec4 newer_place;
layout(location = 5) in uvec4 newer_slopes;

layout(location = 0) out vec4 color;
layout(location = 1) out vec3 surface;          // the ripples' coordinates, and the foam the corner brings along
layout(location = 2) out vec3 place;            // from the eye
layout(location = 3) out vec3 normal;
layout(location = 4) out vec3 tangent;
layout(location = 5) out vec3 seen_at;          // where in the finished picture: x and y are divided by z, the
                                                // distance ahead
layout(location = 6) out vec3 mirrored_at;      // the same for what the water mirrors
layout(location = 7) out vec4 push;             // how ripples along x (x, y) and y (z, w) move what is seen through it
layout(location = 8) out float shore_share;     // how close to the shore
layout(location = 9) flat out int draw_number;

const float UNITS_PER_STEP = 3.12812519;        // of a corner's byte
const float SLOPE_PER_STEP = 0.00787401572;     // 1 / 127
const float LEAST_HEIGHT = 5.0;                 // the surface is never closer to the eye's height than this
const float MOST_PUSH = 0.1;                    // of the picture

// One of the surface's directions from its x and y. (The console's own way, not a unit vector's z.)
vec3 direction_of(vec2 slope)
{
    return vec3(slope, 1.0 - length(slope));
}

// A move in the picture for a step along `along` in the world, no longer than MOST_PUSH.
vec2 push_along(SeaWaterDraw water, vec3 along, float ahead)
{
    vec4 clip = water.view_projection * (water.world * vec4(along, 0.0));
    vec2 move = clip.xy * water.picture_lookup.xy * water.ripple.y / ahead;
    float far = length(move);

    return move * (min(far, MOST_PUSH) / max(far, 1e-20));
}

void main()
{
    SeaWaterDraw water = sea_draws[gl_InstanceIndex];

    // the two steps blended by the game's clock
    float blend = clamp(water.tile.x - (float(cell.w) - 128.0) * 0.001953125, 0.0, 1.0);
    vec4 packed_place = vec4(older_place) + (vec4(newer_place) - vec4(older_place)) * blend;
    vec4 slopes = (vec4(older_slopes) + (vec4(newer_slopes) - vec4(older_slopes)) * blend - 128.0) * SLOPE_PER_STEP;
    vec4 placed = water.world * vec4((packed_place.xyz - 64.0) * UNITS_PER_STEP, 1.0);

    // the place's fourth part: the foam, and whether the corner lies in the next cell along y (128) or x (64)
    float rest = packed_place.w;
    float next_y = step(128.0, rest);
    float next_x = step(64.0, rest - 128.0 * next_y);
    float corner_foam = fract(rest * 0.0158730168);
    vec2 in_the_sea = vec2(cell.xy) + 256.0 * vec2(next_x, next_y);

    // waves are drawn at their full height only far off, or when the eye is high above the water
    float height = water.tile.z;
    float from_eye = length(placed.xyz);
    float eye_share = clamp(abs(height) * 0.01, 0.0, 1.0);
    float far_share = clamp((from_eye - 100.0) * 0.005, 0.0, 1.0);

    placed.z = height + (placed.z - height) * (eye_share + (1.0 - eye_share) * far_share);
    placed.z += (LEAST_HEIGHT - min(abs(height), LEAST_HEIGHT)) * sign(height);
    vec4 clip = water.view_projection * placed;

    tangent = direction_of(slopes.xy);
    normal = normalize(cross(tangent, direction_of(slopes.zw)));

    // what the water mirrors: the scene some way off along the mirrored line of sight
    vec3 sight = normalize(placed.xyz);
    float reach = max(clip.w * 0.2, 100.0);
    vec4 mirrored = water.view_projection * vec4(placed.xyz + vec3(sight.xy, abs(sight.z)) * reach, 1.0);

    color = corner_color;
    surface = vec3(in_the_sea, corner_foam);
    place = placed.xyz;
    seen_at = vec3(clip.xy * water.picture_lookup.xy + clip.w * water.picture_lookup.zw, clip.w);
    mirrored_at = vec3(mirrored.xy * water.picture_lookup.xy + mirrored.w * water.picture_lookup.zw, mirrored.w);
    // (the game's own directions: down the picture for a step up along the first, and the second one against it)
    push = vec4(push_along(water, tangent, clip.w), push_along(water, normalize(cross(normal, tangent)), clip.w))
         * vec4(1.0, -1.0, -1.0, 1.0);
    shore_share = clamp((float(cell.z) - 128.0) / water.shore.x, 0.0, 1.0);
    draw_number = gl_InstanceIndex;
    gl_Position = vec4(clip.xy * water.view_part.xy + clip.w * water.view_part.zw, clip.zw);
    gl_Position.y = -gl_Position.y;             // Direct3D's clip space has y up, Vulkan's down
}
