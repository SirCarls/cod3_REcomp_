// The camo paint, drawn and compared with its sums (README.md).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ngl_vk.h"

namespace {

constexpr uint32_t SIDE = 128;          // the picture's
constexpr float AMBIENT = 0.8f;         // the light on the square, the same from all sides
constexpr int CLOSE_ENOUGH = 2;         // of 255: a texture's and the picture's own rounding

struct Color {
    float red, green, blue, alpha = 1.0f;
};

Color operator*(Color color, float by) { return { color.red * by, color.green * by, color.blue * by, color.alpha }; }

template <typename Sum>
Color each_channel(Color a, Color b, Sum sum)
{
    return { sum(a.red, b.red), sum(a.green, b.green), sum(a.blue, b.blue) };
}

// Pictures of one color, or of one color left and another right.
class Pictures {
public:
    static uint32_t even(Color color) { return halves(color, color); }

    static uint32_t halves(Color left, Color right)
    {
        constexpr uint32_t WIDTH = 64;
        std::vector<uint8_t> pixels;

        for (uint32_t pixel = 0; pixel < WIDTH * WIDTH; pixel++) {
            const Color &color = pixel % WIDTH < WIDTH / 2 ? left : right;

            for (float part : { color.blue, color.green, color.red, color.alpha })
                pixels.push_back((uint8_t)std::lround(part * 255.0f));
        }
        return ngl_vk_texture(pixels.data(), WIDTH, WIDTH);
    }
};

// The square: a side of 2, one unit before the eye, which fills the picture; its texture runs from 0 to 1 across.
class Square {
public:
    Square()
    {
        const float corners[4][2] = { { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, -1 } };
        const uint16_t triangles[6] = { 0, 1, 2, 2, 1, 3 };
        std::vector<float> numbers;

        for (const float (&corner)[2] : corners) {
            const float u = (corner[0] + 1.0f) / 2.0f, v = (1.0f - corner[1]) / 2.0f;

            for (float number : { corner[0], corner[1], 1.0f, u, v, 0.0f, 0.0f, white(), 0.0f, 0.0f, -1.0f })
                numbers.push_back(number);
        }
        mesh_ = ngl_vk_mesh(numbers.data(), 4, triangles, 6);
    }

    struct ngl_vk_mesh_draw draw(uint32_t gun_texture) const
    {
        struct ngl_vk_mesh_draw draw = {};

        draw.mesh = mesh_;
        draw.texture = gun_texture;
        draw.shading = NGL_VK_SHADE_LIGHT;
        draw.lit = 1;
        for (float &part : draw.ambient)
            part = AMBIENT;
        for (int i = 0; i < 4; i++)
            draw.world[i * 5] = 1.0f;
        draw.view_projection[0] = draw.view_projection[5] = draw.view_projection[10] = 1.0f;
        draw.view_projection[11] = 1.0f;        // clip w is the distance, the near plane at a quarter
        draw.view_projection[14] = -0.25f;
        return draw;
    }

private:
    static float white()
    {
        const uint32_t color = 0xFFFFFFFFu;
        float number;

        static_assert(sizeof number == sizeof color, "a color takes a float's place");
        memcpy(&number, &color, sizeof number);
        return number;
    }

    uint32_t mesh_ = 0;
};

class CamoPaintTest {
public:
    CamoPaintTest() : gun_(Pictures::even(GUN)) {}

    int run()
    {
        expect("the gun without a camo", square_.draw(gun_), GUN * AMBIENT, GUN * AMBIENT, 0);
        color_in_the_light();
        strength();
        shine();
        environment_without_shine();
        glow();
        slide();
        scale();
        return failed_;
    }

private:
    static constexpr Color GUN = { 0.4f, 0.4f, 0.6f }, PAINT = { 0.8f, 0.4f, 0.2f }, OTHER = { 0.2f, 0.6f, 0.4f };

    struct ngl_vk_mesh_draw painted(uint32_t colors) const
    {
        struct ngl_vk_mesh_draw draw = square_.draw(gun_);

        draw.camo_texture = colors;
        draw.camo_scale = 1.0f;
        draw.camo_strength = 1.0f;
        draw.camo_is_paint = 1;
        return draw;
    }

    void color_in_the_light()
    {
        expect("a camo's colors in the light", painted(Pictures::halves(PAINT, OTHER)), PAINT * AMBIENT,
               OTHER * AMBIENT);
    }
    void strength()
    {
        struct ngl_vk_mesh_draw draw = painted(Pictures::even(PAINT));
        const Color half = each_channel(GUN * AMBIENT, PAINT * AMBIENT, [](float gun, float camo) {
            return (gun + camo) / 2.0f;
        });

        draw.camo_strength = 0.5f;
        expect("half its strength", draw, half, half);
    }
    void shine()
    {
        const Color specular = { 0.6f, 0.4f, 0.0f, 0.5f }, environment = { 0.5f, 0.5f, 1.0f, 0.36f };
        struct ngl_vk_mesh_draw draw = painted(Pictures::even(PAINT));

        draw.camo_is_paint = 0;
        draw.camo_specular_texture = Pictures::even(specular);
        const Color bare = in_light(PAINT, specular, { 200.0f / 255.0f, 200.0f / 255.0f, 200.0f / 255.0f, 1.0f });
        expect("a shine without an environment map", draw, bare, bare);
        draw.camo_environment_texture = Pictures::even(environment);
        const Color with_environment = in_light(PAINT, specular, environment);
        expect("a shine and an environment map", draw, with_environment, with_environment);
    }
    void environment_without_shine()
    {
        struct ngl_vk_mesh_draw draw = painted(Pictures::even(PAINT));

        draw.camo_environment_texture = Pictures::even({ 1.0f, 1.0f, 1.0f, 0.25f });
        expect("an environment map alone", draw, PAINT * (AMBIENT * 0.5f), PAINT * (AMBIENT * 0.5f));
    }
    void glow()
    {
        // left a window, right a wall; the glow's own halves lie the other way round in its second copy
        const Color window = { PAINT.red, PAINT.green, PAINT.blue, 0.0f };
        const Color bright = { 0.9f, 0.3f, 0.6f }, dim = { 0.5f, 0.9f, 0.3f };
        struct ngl_vk_mesh_draw draw = painted(Pictures::halves(window, PAINT));

        draw.camo_glow_texture = Pictures::halves(bright, dim);
        draw.camo_glow_slides[2] = 0.5f;
        const Color glowing = each_channel(bright, dim, [](float a, float b) { return std::sqrt(a * b); });
        expect("a glow behind a window", draw, glowing, PAINT * AMBIENT);
    }
    void slide()
    {
        // (sampled at a quarter and three quarters: a quarter to the right brings what was at 0 and at a half)
        struct ngl_vk_mesh_draw draw = painted(Pictures::halves(PAINT, OTHER));

        draw.camo_slide[0] = 0.2f;
        expect("a pattern slid to the right", draw, PAINT * AMBIENT, OTHER * AMBIENT);
        draw.camo_slide[0] = 0.3f;
        expect("a pattern slid farther to the right", draw, OTHER * AMBIENT, PAINT * AMBIENT);
        draw.camo_slide[0] = -0.2f;
        expect("a pattern slid to the left", draw, PAINT * AMBIENT, OTHER * AMBIENT);
        draw.camo_slide[0] = -0.3f;
        expect("a pattern slid farther to the left", draw, OTHER * AMBIENT, PAINT * AMBIENT);
    }
    void scale()
    {
        struct ngl_vk_mesh_draw draw = painted(Pictures::halves(PAINT, OTHER));

        draw.camo_scale = 2.5f;         // a quarter of the way is now at 0.625, three quarters at 1.875
        expect("a smaller pattern", draw, OTHER * AMBIENT, OTHER * AMBIENT);
        draw.camo_scale = 1.5f;         // 0.375 and 1.125
        expect("a slightly smaller pattern", draw, PAINT * AMBIENT, PAINT * AMBIENT);
    }

    // The square faces the eye and has no reflection cube: no rim, and the mirror shows the mean.
    static Color in_light(Color paint, Color specular, Color environment)
    {
        constexpr float MIRROR_SHARE = 0.6f;
        const Color lit = paint * (AMBIENT * std::sqrt(environment.alpha));
        const Color shine = each_channel(specular, environment, [](float own, float around) {
            return own * own * around * AMBIENT * AMBIENT * MIRROR_SHARE;
        });

        return each_channel(lit, shine, [](float color, float light) {
            return std::fmin(std::sqrt(color * color + light), 1.0f);
        });
    }

    void expect(const char *what, const struct ngl_vk_mesh_draw &draw, Color left, Color right, uint32_t painted = 1)
    {
        struct ngl_vk_vertex no_quads[1] = {};
        uint32_t width = 0, height = 0;

        ngl_vk_set_meshes(&draw, 1);
        const int drawn = ngl_vk_draw_quads(no_quads, 0, (float)SIDE, (float)SIDE, nullptr, 0, 0, 0);
        const uint8_t *pixels = drawn == 0 ? ngl_vk_target_pixels(&width, &height) : nullptr;

        if (pixels == nullptr || width != SIDE || height != SIDE) {
            fail(what, "nothing was drawn");
            return;
        }
        const uint32_t painted_now = ngl_vk_camo_count() - painted_before_;    /* the renderer counts from its start */
        painted_before_ += painted_now;
        if (painted_now != painted)
            fail(what, "the wrong number of painted draws: " + std::to_string(painted_now));
        const std::string found = compare("left", pixels, SIDE / 4, left) + compare("right", pixels, SIDE * 3 / 4, right);
        if (found.empty())
            printf("  as worked out: %s\n", what);
        else
            fail(what, found);
    }
    static std::string compare(const char *side, const uint8_t *pixels, uint32_t column, Color expected)
    {
        const uint8_t *pixel = pixels + (SIDE / 2 * SIDE + column) * 4;
        const float channels[3] = { expected.red, expected.green, expected.blue };
        char words[160];
        bool close = true;

        for (int i = 0; i < 3; i++)
            close = close && std::abs((int)pixel[i] - (int)std::lround(channels[i] * 255.0f)) <= CLOSE_ENOUGH;
        if (close)
            return "";
        snprintf(words, sizeof words, " %s is %d %d %d, not %ld %ld %ld;", side, pixel[0], pixel[1], pixel[2],
                 std::lround(channels[0] * 255.0f), std::lround(channels[1] * 255.0f),
                 std::lround(channels[2] * 255.0f));
        return words;
    }
    void fail(const char *what, const std::string &why)
    {
        printf("  FAILED: %s: %s\n", what, why.c_str());
        failed_++;
    }

    const Square square_;
    const uint32_t gun_;
    uint32_t painted_before_ = 0;
    int failed_ = 0;
};

int run_with_samples(uint32_t samples)
{
    ngl_vk_set_msaa(samples);
    ngl_vk_set_readback(1);
    if (ngl_vk_init(SIDE, SIDE) != 0) {
        printf("the renderer did not start\n");
        return 1;
    }
    printf("%s, %u samples a pixel:\n", ngl_vk_device_name(), ngl_vk_msaa());
    const int failed = CamoPaintTest().run();
    ngl_vk_shutdown();
    return failed;
}

}  // namespace

int main()
{
    const int failed = run_with_samples(1) + run_with_samples(4);

    printf("camo paint: %d failed\n", failed);
    return failed ? 1 : 0;
}
