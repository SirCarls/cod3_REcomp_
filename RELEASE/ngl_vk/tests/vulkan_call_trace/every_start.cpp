// A small program that starts the renderer in each of the ways the games do, draws a few frames and shuts it down. Run
// with the tracing loader it shows whether two versions of the renderer make the same Vulkan calls (compare_calls.py).
//
//   every_start own                       the renderer's own device, nothing asked for (Finest Hour's tools)
//   every_start own_with_everything       its own device with every feature a game can ask for
//   every_start own_twice                 started, shut down and started again
//   every_start window                    its own device with a window (Big Red One, Finest Hour)
//   every_start window_without_surface    a window that cannot be used: it must go on offscreen
//   every_start borrowed                  the game's device, the frame put in the game's image (Call of Duty 3)
//
// Built with MOVE_ONE_CORNER it draws one quad a pixel wider: the check's own test, which must notice it.
#include <cstdio>
#include <cstring>
#include <string>

#include "ngl_vk.h"
#include "renderer_host.h"

namespace {

const int FRAMES = 5;
#if defined(MOVE_ONE_CORNER)
const float QUAD_WIDTH = 61.0f;
#else
const float QUAD_WIDTH = 60.0f;
#endif

// A few things to draw: a textured triangle in the world and a quad over it, both moving from frame to frame.
class Scene {
public:
    Scene()
    {
        uint8_t large[8 * 8 * 4], medium[4 * 4 * 4], small[2 * 2 * 4], smallest[4];

        paint(large, sizeof large);
        paint(medium, sizeof medium);
        paint(small, sizeof small);
        paint(smallest, sizeof smallest);
        const void *levels[4] = { large, medium, small, smallest };
        texture_ = ngl_vk_texture_levels(levels, 4, 8, 8);
        mesh_ = make_triangle();
    }

    void draw(int frame) const
    {
        const float clear_color[3] = { 0.1f, 0.2f, 0.05f * frame };
        struct ngl_vk_mesh_draw triangle;

        memset(&triangle, 0, sizeof triangle);
        triangle.mesh = mesh_;
        triangle.texture = texture_;
        triangle.tint = 0xFFFFFFFFu;
        triangle.shading = NGL_VK_SHADE_UNLIT;
        for (int i = 0; i < 4; i++)
            triangle.world[i * 5] = triangle.view_projection[i * 5] = 1.0f;
        triangle.world[12] = 0.1f * frame;
        ngl_vk_set_clear_color(clear_color);
        ngl_vk_set_meshes(&triangle, 1);
        draw_quad(20.0f + 30.0f * frame, 20.0f);
    }

private:
    static void paint(uint8_t *pixels, size_t size)
    {
        for (size_t i = 0; i < size; i++)
            pixels[i] = i % 4 == 3 ? 255 : (uint8_t)(i * 37);
    }
    static uint32_t make_triangle()
    {
        const float places[3][3] = { { -0.8f, -0.8f, 0.5f }, { 0.8f, -0.8f, 0.5f }, { 0.0f, 0.8f, 0.5f } };
        const uint16_t indices[3] = { 0, 1, 2 };
        const uint32_t white = 0xFFFFFFFFu;
        float corners[3 * NGL_VK_CORNER_FLOATS] = {};

        for (int corner = 0; corner < 3; corner++) {
            float *at = &corners[corner * NGL_VK_CORNER_FLOATS];

            memcpy(at, places[corner], sizeof places[corner]);  // position, texture place, color, normal
            at[3] = places[corner][0] * 0.5f + 0.5f;
            at[4] = places[corner][1] * 0.5f + 0.5f;
            memcpy(&at[7], &white, sizeof white);
            at[10] = -1.0f;
        }
        return ngl_vk_mesh(corners, 3, indices, 3);
    }
    void draw_quad(float left, float top) const
    {
        const float right = left + QUAD_WIDTH, bottom = top + 60.0f;
        const float places[6][2] = { { left, top }, { right, top }, { left, bottom },
                                     { right, top }, { right, bottom }, { left, bottom } };
        struct ngl_vk_vertex corners[6];

        memset(corners, 0, sizeof corners);
        for (int corner = 0; corner < 6; corner++) {
            corners[corner].x = places[corner][0];
            corners[corner].y = places[corner][1];
            corners[corner].u = places[corner][0] == left ? 0.0f : 1.0f;
            corners[corner].v = places[corner][1] == top ? 0.0f : 1.0f;
            corners[corner].color = 0xFFFF8040u;
            corners[corner].textured = 1.0f;
            corners[corner].texture = texture_;
        }
        if (ngl_vk_draw_quads(corners, 6, (float)WIDTH, (float)HEIGHT, nullptr, 0, 0, 0) != 0)
            printf("a frame was not drawn\n");
    }

    uint32_t texture_ = 0, mesh_ = 0;
};

void ask_for_every_feature(int borrowed_device_has_them)
{
    ngl_vk_set_anisotropy(8.0f, borrowed_device_has_them);
    ngl_vk_set_effect_count(1, borrowed_device_has_them);
    ngl_vk_set_block_textures(1, borrowed_device_has_them);
    ngl_vk_set_msaa(4);
    ngl_vk_debug_zprobe(1, WIDTH / 2, HEIGHT / 2, borrowed_device_has_them);
}

void draw_frames(const Scene &scene, const GameDevice *game_device)
{
    for (int frame = 0; frame < FRAMES; frame++) {
        scene.draw(frame);
        say_frame(frame);
        if (game_device && !game_device->show_frame())
            printf("frame %d was not put in the game's image\n", frame);
    }
}

// The settings a player can change while a game runs in its window, one more in each frame.
void draw_frames_in_window(const Scene &scene)
{
    draw_frames(scene, nullptr);
    ngl_vk_set_window_scaling(NGL_VK_SCALE_SHARP);
    draw_frames(scene, nullptr);
    ngl_vk_set_present_mode(0);
    draw_frames(scene, nullptr);
    ngl_vk_window_resized(500, 280);
    ngl_vk_set_window_scaling(NGL_VK_SCALE_CAS);
    draw_frames(scene, nullptr);
    ngl_vk_set_window_scaling(NGL_VK_SCALE_FSR);
    draw_frames(scene, nullptr);
}

int run(const std::string &way)
{
    const Loader loader;
    GameDevice game_device(loader);
    const char *surface_extensions[] = { "VK_KHR_surface", "VK_EXT_headless_surface" };
    const bool in_window = way == "window", borrowed = way == "borrowed";
    int starts = way == "own_twice" ? 2 : 1;

    if (way == "own_with_everything" || borrowed)
        ask_for_every_feature(borrowed);
    if (in_window || way == "window_without_surface")
        ngl_vk_set_window(surface_extensions, 2, in_window ? make_hidden_surface : make_no_surface, (void *)&loader, 640,
                          480, 1);
    if (borrowed && !game_device.make()) {
        printf("the game's device could not be made\n");
        return 2;
    }
    for (; starts; starts--) {
        if ((borrowed ? game_device.start_renderer() : ngl_vk_init(WIDTH, HEIGHT)) != 0) {
            printf("the renderer did not start\n");
            return 3;
        }
        printf("started: %s, showing in a window: %d, block textures: %d, anisotropy: %g\n", ngl_vk_device_name(),
               ngl_vk_showing(), ngl_vk_block_textures(), ngl_vk_anisotropy());
        const Scene scene;

        if (in_window)
            draw_frames_in_window(scene);
        else
            draw_frames(scene, borrowed ? &game_device : nullptr);
        ngl_vk_shutdown();
    }
    if (borrowed)
        printf("the game's queue was asked for %d times\n", game_device.times_locked());
    return 0;
}

}  // namespace

int main(int count, char **arguments)
{
    if (count != 2) {
        fprintf(stderr, "usage: every_start own|own_with_everything|own_twice|window|window_without_surface|borrowed\n");
        return 1;
    }
    return run(arguments[1]);
}
