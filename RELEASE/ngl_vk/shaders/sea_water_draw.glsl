// What the sea's three shaders know of the water they draw (ngl_vk/sea_water.h): one block of numbers for each draw,
// written by SeaWater (src/scene/sea_water.cpp, struct DrawNumbers, the same fields in the same order).

struct SeaWaterDraw {
    // Direct3D's row-vector matrices, read here as their transposes, so matrix * vector is Direct3D's vector * matrix.
    // The eye is at 0, 0, 0 in the world they work in.
    mat4 view_projection;
    mat4 world;
    vec4 view_part;         // the view's clip space to the whole picture's: a scale (x, y), then an offset (z, w)
    vec4 picture_lookup;    // the same, to the finished picture's texture coordinates
    vec4 view_edges;        // the lowest (x, y) and highest (z, w) texture coordinates inside the view
    vec4 depth_to_distance; // a stored depth to the distance ahead: x / max(|depth - y|, 1e-8)
    vec4 tile;              // x: the share of the older step already gone; y: 1 / the distance where the tiles end;
                            // z: the water's height above the eye; w: 1 when it stays out of the cut-outs
    vec4 shore;             // x: how deep the water is no longer clear; y: where its edge begins; z: foam in the shallows
    vec4 bump;              // x: how many of a corner's coordinates one ripple picture spans; y: how far ripples move
                            // the mirrored scene; z, w: the water's drift a second
    vec4 foam;              // x: how strong; z: how many of a corner's coordinates one foam picture spans
    vec4 mirror;            // how much is mirrored: x at least, y more toward the edge, z how fast
    vec4 ripple;            // x: how steep the ripples are; y: how far they push what is seen through the water;
                            // z, w: the first ripples' drift a second
    vec4 ripple_drift;      // the second ripples' (x, y) and the third's (z, w)
    vec4 sky_color;         // w: the game's clock in seconds
    vec4 sun_direction;     // toward the sun or the moon; w: how narrow its glint is
    vec4 sun_color;         // w: how bright the glint is
    vec4 fog_color;
    vec4 fog;               // the game's fogConsts: x falloff with height, y density, z distance scale, w offset
};

layout(std430, set = 0, binding = 0) readonly buffer SeaWaterDraws {
    SeaWaterDraw sea_draws[];
};
