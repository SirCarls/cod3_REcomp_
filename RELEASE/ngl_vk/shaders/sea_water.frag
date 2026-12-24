// The sea's surface (ngl_vk/sea_water.h), as World at War's "water_dynamic_far" and "water_dynamic_near" pixel shaders
// make it: the scene seen through the water, tinted by its depth; the sky's color, the scene and the sun or moon
// mirrored on it, more the lower one looks; ripples; foam; the fog. It is worked out whole here, the scene behind it
// included, so it is drawn over the picture without blending.
#version 450
#extension GL_GOOGLE_include_directive : require
#include "sea_water_draw.glsl"

// 1: a moving tile near the eye, 0: the far sea. (0 and 1 are the renderer's other shaders'.)
layout(constant_id = 2) const int MOVING_TILE = 0;

layout(set = 0, binding = 1) uniform sampler2D scene_picture;   // the opaque scene, as drawn so far
layout(set = 0, binding = 2) uniform sampler2D scene_depth;     // and its depth
layout(set = 0, binding = 3) uniform sampler2D cut_outs;        // 1 inside a shape that it stays out of
layout(set = 1, binding = 0) uniform sampler2D ripple_map;      // two of a ripple's directions: x and w
layout(set = 2, binding = 0) uniform sampler2D foam_map;        // x

layout(location = 0) in vec4 color;
layout(location = 1) in vec3 surface;
layout(location = 2) in vec3 place;
layout(location = 3) in vec3 normal;
layout(location = 4) in vec3 tangent;
layout(location = 5) in vec3 seen_at;
layout(location = 6) in vec3 mirrored_at;
layout(location = 7) in vec4 push;
layout(location = 8) in float shore_share;
layout(location = 9) flat in int draw_number;

layout(location = 0) out vec4 picture;

const float TILES_REACH = 0.9;          // the tiles end a little farther out than where the far sea begins
const float RIPPLE_NEAR = 0.00066666666;    // 1 / 1500: up to here the ripples keep their size

// The three sizes of ripples at a distance: each is twice the last one's size, and fades in and out as the distance
// grows, so none ever pops up.
vec2 ripple_slopes(SeaWaterDraw water, float from_eye)
{
    float size = max(log2(from_eye * RIPPLE_NEAR), 0.0);
    vec3 sizes = vec3(size, size + 0.333000004, size + 0.666000009);
    vec3 shares = fract(sizes);
    vec3 shrink = exp2(-floor(sizes));
    float seconds = water.sky_color.w;
    vec2 at = surface.xy / water.bump.x + water.bump.zw * seconds;
    vec4 first = texture(ripple_map, (at + water.ripple.zw * seconds) * shrink.x);
    vec4 second = texture(ripple_map, (at + water.ripple_drift.xy * seconds) * shrink.y);
    vec4 third = texture(ripple_map, (at + water.ripple_drift.zw * seconds) * shrink.z);

    shares = shares - shares * shares;
    return (first.xw - 0.5) * shares.x + (second.xw - 0.5) * shares.y + (third.xw - 0.5) * shares.z;
}

// How much foam two foam pictures drifting past each other leave here.
float foam_pattern(SeaWaterDraw water)
{
    vec2 at = surface.xy / water.foam.z;
    float drift = water.sky_color.w * 0.0625;
    float one = texture(foam_map, vec2(drift - at.x, -at.y)).x;
    float other = texture(foam_map, vec2(at.x, at.y + drift)).x;

    return one * other * 3.0;
}

// How deep the water is along the line of sight at a place of the picture: 0 none, 1 no longer clear.
float depth_seen(SeaWaterDraw water, vec2 at)
{
    float stored = textureLod(scene_depth, clamp(at, water.view_edges.xy, water.view_edges.zw), 0.0).x;
    float scene_ahead = water.depth_to_distance.x / max(abs(stored - water.depth_to_distance.y), 1e-8);

    return clamp((scene_ahead - seen_at.z) / water.shore.x, 0.0, 1.0);
}

vec4 scene_at(SeaWaterDraw water, vec2 at)
{
    return textureLod(scene_picture, clamp(at, water.view_edges.xy, water.view_edges.zw), 0.0);
}

// The game's fog, which also thins out with height: 1 none of it, 0 nothing else.
float clear_of_fog(SeaWaterDraw water, float from_eye)
{
    float rise = place.z * water.fog.x + 1e-6;
    float amount = water.fog.z * from_eye;
    float with_height = amount * ((1.0 - exp2(-rise)) / rise);
    bool has_height = water.fog.x > 0.0 && abs(place.z) > 0.01;

    return clamp(exp2(water.fog.w - mix(amount, with_height, has_height) * water.fog.y), 0.0, 1.0);
}

void main()
{
    SeaWaterDraw water = sea_draws[draw_number];
    float from_eye = length(place);
    float tiles_end = from_eye * water.tile.y;      // 1 where the far sea begins

    // (read before any pixel is left out: how coarse a texture level they need comes from the neighbors)
    vec2 slopes = ripple_slopes(water, from_eye) * water.ripple.x;
    float pattern = foam_pattern(water);

    // the far sea leaves the tiles' place free, and they end just behind its beginning
    if (MOVING_TILE != 0 ? tiles_end * TILES_REACH > 1.0 : tiles_end < 1.0)
        discard;
    if (water.tile.w != 0.0 && texelFetch(cut_outs, ivec2(gl_FragCoord.xy), 0).x > 0.5)
        discard;
    float near_share = MOVING_TILE != 0 ? clamp(TILES_REACH - tiles_end * TILES_REACH, 0.0, 1.0) : 0.0;

    // the surface with its ripples, turned toward the eye where one looks along it
    vec3 sight = place / from_eye;
    vec3 up = normalize(normal + tangent * slopes.x + cross(normal, tangent) * slopes.y);

    up = normalize(up + sight * (pow(abs(sight.z), 0.05) - 1.0));

    // what is seen through it: ripples push it, but nothing that stands before the water into it
    vec2 straight = seen_at.xy / seen_at.z;
    vec2 seen = straight;
    float depth = depth_seen(water, straight);

    if (MOVING_TILE != 0) {
        vec2 pushed = straight + push.xy * up.x + push.zw * up.y;
        float pushed_depth = depth_seen(water, pushed);
        float least_depth = min(depth, pushed_depth);

        seen = straight + (pushed - straight) * least_depth;
        depth = depth + (pushed_depth - depth) * least_depth;
    }
    float shallow = 1.0 - depth;
    float edge = clamp((shallow - water.shore.y) / (1.0 - water.shore.y), 0.0, 1.0);
    vec4 behind = scene_at(water, seen);
    vec4 tint = clamp(color, 0.0, 1.0);
    vec3 body = behind.rgb * tint.rgb;

    body = body + (tint.rgb - body) * tint.a;

    // what it mirrors
    float facing = dot(sight, up);
    vec3 mirrored = sight - up * (2.0 * facing);
    float toward_sun = dot(vec3(mirrored.xy, abs(mirrored.z)), water.sun_direction.xyz);
    vec3 glint = water.sun_color.rgb * (exp2((toward_sun - 1.0) / water.sun_direction.w) * water.sun_color.w);
    vec3 surroundings = water.sky_color.rgb;

    if (MOVING_TILE != 0) {
        vec2 at = mirrored_at.xy / abs(mirrored_at.z) + (seen - straight) * water.bump.y;
        // (the scene is mirrored less toward the view's upper edge, where there is nothing more of it)
        float below_edge = clamp((at.y - water.picture_lookup.w - water.picture_lookup.y)
                                     / (-2.0 * water.picture_lookup.y), 0.0, 1.0);

        surroundings += (scene_at(water, at).rgb - surroundings) * (near_share * sqrt(sqrt(below_edge)));
    }
    float mirror_share = clamp(exp2(abs(facing) * water.mirror.z) * water.mirror.y + water.mirror.x, 0.0, 1.0);
    vec3 whole = body + (surroundings + glint - body) * mirror_share;

    // the foam: what the waves bring, and in the shallows
    float shallows = min(shallow, 1.0 - near_share * shore_share);
    float foam = clamp(surface.z + pattern - 1.0, 0.0, 1.0) + clamp(shallows * water.shore.z + pattern - 1.0, 0.0, 1.0);

    foam *= water.foam.x;
    float solid = 1.0 - shallow * shallow;      // the water fades out where it gets shallow
    float cover = solid * (1.0 - foam) + foam;

    whole = whole * solid * (1.0 - foam) + foam;
    vec3 fog = water.fog_color.rgb * cover;

    whole = fog + (whole - fog) * clear_of_fog(water, from_eye);
    picture = vec4(whole, cover) * (1.0 - edge) + behind * (1.0 - cover * (1.0 - edge));
}
