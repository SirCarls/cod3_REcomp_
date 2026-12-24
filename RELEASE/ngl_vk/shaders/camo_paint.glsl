// A weapon camo painted onto the gun before the light falls on it (ngl_vk.h camo_texture; src/scene/camo_paint.h).
// Included by mesh.frag's NGL_VK_CAMO_PAINT build alone, after its own functions.
//
// The sums are Black Ops', whose camo packs these pictures are made for (docs/formats/camos_and_arms.md, "Sources").
// They add light up, so they run on squared colors: a color's square is close to the light it stands for.
//   the color's light   = (arriving light x color)^2 x env.a
//   the shine's light   = around^2 x mirror^2 x MIRROR_SHARE x (s^2 + (1 - s^2) x f) x env.rgb
//   the finished pixel  = sqrt(both added)
// with s the specular map's color, `around` the light at the gun from all sides, `mirror` the surroundings' reflection
// over their mean (blurred by the specular map's alpha: 0 a mirror, 1 an even shine), and f the rim's gain,
// (1 - N.V)^3 / (3.5 x specular.a + 1).

layout(set = 7, binding = 0) uniform sampler2D camo_colors;
layout(set = 7, binding = 1) uniform sampler2D camo_specular;
layout(set = 7, binding = 2) uniform sampler2D camo_environment;
layout(set = 7, binding = 3) uniform sampler2D camo_glow;

const uint CAMO_AT = 23u;                   // CamoPaint's numbers in the draw's slot (its FLOATS_AT / 4)

// How much light Black Ops' reflections give a mirror, against the light at the gun: the mean of 8 x probe^2 over its
// maps' reflection cubes.
const float MIRROR_SHARE = 0.6;
// The environment map of a camo that brings none: the even one that nearly all camo packs ship (200 of 255, opaque).
const vec4 EVEN_ENVIRONMENT = vec4(vec3(200.0 / 255.0), 1.0);
// "Around" a place of the gun's color map is that map's fifth level from its end: 16 texels over its longer side.
const int LEVELS_OF_WHOLE = 5;

struct CamoPaint {
    vec3 color;             // before the light
    vec4 specular;
    vec4 environment;
    vec3 glow;
    float solid;            // 1: no glow behind this place
    float strength;
    bool has_shine;         // the camo's own takes the place of the gun's
};

vec4 camo_numbers(uint slot, uint row)
{
    return draw_lights[DRAW_LIGHT_VEC4S * (slot - 1u) + CAMO_AT + row];
}

float brightness_of(vec3 rgb)
{
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}

// How much brighter or darker the gun's own color map is here than around here: its scratches, seams and letters.
float gun_detail(vec3 own)
{
    int whole = textureQueryLevels(base_texture) - LEVELS_OF_WHOLE;
    float around = whole > 0 ? brightness_of(textureLod(base_texture, fract(texture_uv), float(whole)).rgb) : 0.0;

    return around > 1.0 / 255.0 ? clamp(brightness_of(own) / around, 0.0, 2.0) : 1.0;
}

// The camo's maps at this pixel. It takes derivatives, so it comes before any discard. own: the gun's color map.
CamoPaint camo_paint(uint slot, vec3 own)
{
    vec4 place = camo_numbers(slot, 0u);    // the scale, the pattern's slide to the right and down, the strength
    vec4 slides = camo_numbers(slot, 1u);   // the glow's two copies' slides, each to the right and down
    vec4 has = camo_numbers(slot, 2u);      // 1 for a specular map, an environment map, a glow, a camo that is paint
    vec2 on_camo = texture_uv * place.x;
    vec4 colors = texture(camo_colors, on_camo - place.yz);
    vec4 specular = texture(camo_specular, on_camo - place.yz);
    vec4 environment = texture(camo_environment, on_camo - place.yz);
    vec3 glow = texture(camo_glow, on_camo - slides.xy).rgb * texture(camo_glow, on_camo - slides.zw).rgb;
    float detail = gun_detail(own);
    CamoPaint paint;

    paint.color = colors.rgb * (has.w > 0.5 ? detail : 1.0);
    paint.specular = specular;
    paint.environment = has.y > 0.5 ? environment : has.x > 0.5 ? EVEN_ENVIRONMENT : vec4(1.0);
    paint.glow = glow;
    paint.solid = has.z > 0.5 ? mix(1.0, colors.a, place.w) : 1.0;
    paint.strength = place.w;
    paint.has_shine = has.x > 0.5;
    return paint;
}

// The light at the gun from all sides, as the average over every way a surface could face: of the irradiance rows
// their xx, yy and zz (a third each; the others cancel out), of a light that falls one way a quarter.
vec3 light_around(uint slot, vec3 first_light, uint count)
{
    uint at = DRAW_LIGHT_VEC4S * (max(slot, 1u) - 1u);
    vec3 sum = ambient;

    if (has_irradiance(slot))
        sum = (draw_lights[at + IRRADIANCE_AT].rgb + draw_lights[at + IRRADIANCE_AT + 1u].rgb +
               draw_lights[at + IRRADIANCE_AT + 2u].rgb) / 3.0;
    for (uint i = 0u; i < count; i++)
        sum += 0.25 * (i == 0u ? first_light : unpacked_color(light_colors[i]));
    for (uint k = 0u; slot != 0u && k < 2u; k++) {
        vec4 place = draw_lights[at + 2u * k];
        vec4 nearby = draw_lights[at + 2u * k + 1u];

        if (nearby.w > 0.0)
            sum += 0.25 * nearby.rgb * clamp(1.0 - length(place.xyz - object_position) * place.w, 0.0, 1.0);
    }
    return max(sum, vec3(0.0));
}

// What a cube shows on average: its smallest level's six sides.
vec3 cube_mean()
{
    float smallest = float(textureQueryLevels(metal_cube) - 1);

    return (textureLod(metal_cube, vec3(1.0, 0.0, 0.0), smallest).rgb +
            textureLod(metal_cube, vec3(-1.0, 0.0, 0.0), smallest).rgb +
            textureLod(metal_cube, vec3(0.0, 1.0, 0.0), smallest).rgb +
            textureLod(metal_cube, vec3(0.0, -1.0, 0.0), smallest).rgb +
            textureLod(metal_cube, vec3(0.0, 0.0, 1.0), smallest).rgb +
            textureLod(metal_cube, vec3(0.0, 0.0, -1.0), smallest).rgb) / 6.0;
}

// The surroundings seen in the gun, over their mean, so that only their pattern comes from the cube and the strength
// from the light at the gun. blur: 0 a mirror, 1 an even shine. 1 where the gun has no cube (or a black one).
vec3 camo_mirror(uint slot, bool has_cube, vec3 normal, vec3 to_eye, float blur)
{
    uint at = DRAW_LIGHT_VEC4S * (max(slot, 1u) - 1u) + METAL_AT;
    // a direction in the mesh's space into world space, as the gun metal's own reflection above
    mat3 columns = mat3(draw_lights[at + 1u].xyz, draw_lights[at + 2u].xyz, draw_lights[at + 3u].xyz);
    vec3 n = normal * columns, v = to_eye * columns;
    vec3 mean = has_cube ? cube_mean() : vec3(0.0);

    if (brightness_of(mean) <= 1.0 / 255.0 || dot(n, n) <= 0.0 || dot(v, v) <= 0.0)
        return vec3(1.0);
    vec3 r = reflect(-normalize(v), normalize(n)) + draw_lights[at].w;

    return textureLod(metal_cube, r.xzy, blur * float(textureQueryLevels(metal_cube) - 1)).rgb / brightness_of(mean);
}

// The painted gun in the light, in place of the gun's own finished color. arriving: the light on this pixel;
// around: light_around's; gun_shine: the gun's own highlights and reflection, which a camo without a specular map keeps.
vec3 camo_in_light(CamoPaint paint, uint slot, bool has_cube, vec3 normal, vec3 arriving, vec3 around, vec3 gun_shine,
                   vec3 gun)
{
    vec3 lit = paint.color * arriving * sqrt(paint.environment.a);
    vec3 painted;

    if (paint.has_shine) {
        vec3 to_eye = vec3(eye_x.w, eye_y.w, eye_w.w) - object_position;
        float facing = dot(to_eye, to_eye) > 0.0 ? clamp(dot(normal, normalize(to_eye)), 0.0, 1.0) : 1.0;
        float rim = pow(1.0 - facing, 3.0) / (3.5 * paint.specular.a + 1.0);
        vec3 mirror = camo_mirror(slot, has_cube, normal, to_eye, paint.specular.a);
        vec3 own = paint.specular.rgb * paint.specular.rgb;
        vec3 share = (own + (1.0 - own) * rim) * paint.environment.rgb;

        painted = sqrt(lit * lit + share * mirror * mirror * around * around * MIRROR_SHARE);
    } else {
        painted = lit + gun_shine;
    }
    return mix(gun, min(painted, vec3(1.0)), paint.strength);
}

// The glow behind the camo's windows, which no light falls on.
vec3 camo_with_glow(CamoPaint paint, vec3 rgb)
{
    return paint.solid < 1.0 ? sqrt(mix(paint.glow, rgb * rgb, paint.solid)) : rgb;
}
