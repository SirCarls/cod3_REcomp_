// A made-up game: frames that use everything the renderer's interface offers, picked by repeatable random numbers. Run
// with the tracing loader (compare_calls.py) it shows whether two versions of the renderer make the same Vulkan calls
// in places the recorded games never reach.
//
//   made_up_game own|window|borrowed START_NUMBER FRAMES FOLDER [scaled]
//
// own, window, borrowed    how the renderer is started (every_start.cpp)
// START_NUMBER             another one plays another game
// FOLDER                   an empty folder for the game's pipeline cache
// scaled                   the size the 3D scene is drawn at changes too (all else is the same game without it)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "made_up_draws.h"
#include "made_up_things.h"
#include "ngl_vk.h"
#include "ngl_vk_backend.h"
#include "random_numbers.h"
#include "renderer_host.h"

namespace {

// What a game chooses before it starts the renderer, and what its player can change while it runs.
class Settings {
public:
    Settings(RandomNumbers &random, bool borrowed, bool in_window)
        : random_(random), borrowed_(borrowed), in_window_(in_window)
    {
    }

    void choose_before_start(const char *folder)
    {
        static const uint32_t SAMPLES[] = { 1, 1, 2, 4, 8 };

        ngl_vk_set_msaa(random_.one_of(SAMPLES));
        ngl_vk_set_anisotropy(random_.one_of(ANISOTROPIES), borrowed_);
        if (random_.chance(30))
            ngl_vk_set_anisotropy_floor(random_.between(1.0f, 16.0f));
        ngl_vk_set_effect_count(random_.chance(50), borrowed_ && random_.chance(50));
        ngl_vk_set_block_textures(random_.chance(80), borrowed_);
        ngl_vk_set_geometry_on_gpu(random_.chance(90));     // (off is slow to trace: all of it is the program's memory)
        ngl_vk_set_reversed_depth(random_.chance(40));
        ngl_vk_set_readback(random_.chance(80));
        if (random_.chance(40))
            ngl_vk_debug_zprobe(1, WIDTH / 2, HEIGHT / 2, borrowed_);
        if (random_.chance(25))
            ngl_vk_set_f1_probe(random_.below(0x200), random_.below(10));
        if (random_.chance(70))
            ngl_vk_set_pipeline_cache_name("made_up_game", folder);
        ngl_vk_set_pipeline_cache_feedback(borrowed_ && random_.chance(30));
    }
    void choose_after_start(TextureShelf &textures)
    {
        ngl_vk_set_batched_textures(random_.chance(70));
        if (random_.chance(50))
            ngl_vk_set_texture_reuse(TextureShelf::reused, &textures);
        ngl_vk_set_decal_depth_bias(random_.between(-32.0f, 32.0f), random_.between(-4.0f, 4.0f));
    }
    // Now and then the scene gets another scale between two frames, picked by numbers of its own.
    void change_scene_scale()
    {
#if defined(NGL_VK_SCENE_SCALE)
        static const uint32_t PERCENTS[] = { 25, 50, 77, 100, 133, 200 };
        uint32_t width = 0, height = 0;

        if (!scale_numbers_.chance(30))
            return;
        const uint32_t percent = scale_numbers_.one_of(PERCENTS);
        const int result = ngl_vk_set_scene_scale(percent);

        ngl_vk_scene_size(&width, &height);
        printf("scene scale %u: %d, drawn at %u x %u\n", percent, result, width, height);
#endif
    }
    // Now and then one of the settings changes between two frames.
    void change()
    {
        const int on = random_.chance(50);

        switch (random_.below(in_window_ ? 33 : 23)) {
        case 0: ngl_vk_set_msaa_layers(on); break;
        case 1: ngl_vk_set_sun_shadow_fade(random_.between(0.0f, 0.5f)); break;
        case 2: ngl_vk_set_far_fade(random_.between(0.0f, 5.0f), random_.between(0.0f, 2.0f)); break;
        case 3: ngl_vk_set_add_color_on(on); break;
        case 4: ngl_vk_set_far_fade_models(random_.between(0.0f, 5.0f)); break;
        case 5: set_far_fade_of_quarters(); break;
        case 6: ngl_vk_set_world_depth_floor(on ? random_.between(0.0f, 0.2f) : 0.0f); break;
        case 7: ngl_vk_set_draw_light_limit(random_.below(3) * 256); break;
        case 8: ngl_vk_set_reversed_depth(on); break;
        case 9: ngl_vk_set_effect_depth_share(random_.between(0.0f, 1.0f)); break;
        case 10: ngl_vk_set_decal_depth_bias(random_.between(-32.0f, 32.0f), random_.between(-4.0f, 4.0f)); break;
        case 11: ngl_vk_set_afterimage_small(on); break;
        case 12: ngl_vk_set_anisotropy_floor(random_.between(1.0f, 16.0f)); break;
        case 13: ngl_vk_set_anisotropy_live(on ? random_.between(1.0f, 16.0f) : random_.one_of(ANISOTROPIES)); break;
        case 14: ngl_vk_set_shown_scale(1 + random_.below(3)); break;
        case 15: case 16: change_target_size(); break;
        case 17: ngl_vk_debug_loose_positions(on); break;
        case 18: case 19: ngl_vk_debug_grass_plain_multiply(on); break;
        case 20: ngl_vk_debug_shadow_addressing(on); break;
        case 21: ngl_vk_set_batched_textures(on); break;
        case 22: ngl_vk_set_overlay(on ? draw_over_picture : nullptr, this); break;
        case 23: case 24: ngl_vk_set_window_scaling((int)random_.below(NGL_VK_SCALE_FSR + 1)); break;
        case 25: ngl_vk_set_window_fit((int)random_.below(3)); break;
        case 26: ngl_vk_set_present_mode((int)random_.below(3)); break;
        case 27: ngl_vk_window_resized(200 + random_.below(800), 150 + random_.below(600)); break;
        case 28: ngl_vk_set_window_overlay(on ? draw_over_window : nullptr, this); break;
        case 29: ngl_vk_set_window_readback(on); break;
        case 30: case 31: set_window_table(random_.chance(80)); break;
        case 32:
            ngl_vk_set_window_sharpness(random_.between(0.0f, 1.0f), random_.between(0.0f, 2.0f), (int)random_.below(3));
            break;
        }
    }

private:
    void set_far_fade_of_quarters()
    {
        float depths[NGL_VK_FAR_FADE_QUARTERS];

        random_.fill(depths, NGL_VK_FAR_FADE_QUARTERS, 0.0f, 5.0f);
        ngl_vk_set_far_fade_models_quarters(depths);
    }
    void change_target_size()
    {
        const uint32_t width = 64 + random_.below(400), height = 64 + random_.below(300);

        printf("target %u x %u: %d\n", width, height, ngl_vk_set_target_size(width, height));
    }
    void set_window_table(int on)
    {
        uint32_t table[256];

        random_.fill_bytes((uint8_t *)table, sizeof table);
        ngl_vk_set_window_table(on ? table : nullptr);
    }
    static void draw_over_picture(VkCommandBuffer, void *) { printf("drawing over the picture\n"); }
    static void draw_over_window(const struct ngl_vk_window_overlay_frame *frame, void *)
    {
        printf("drawing over the window: %u x %u, format %u, image %u of %u, the picture at %d, %d, %u x %u\n", frame->width,
               frame->height, frame->format, frame->image_index, frame->image_count, frame->picture_x, frame->picture_y,
               frame->picture_width, frame->picture_height);
    }

    static constexpr float ANISOTROPIES[] = { 1.0f, 2.0f, 8.0f, 16.0f };

    RandomNumbers &random_;
    const bool borrowed_, in_window_;
    RandomNumbers scale_numbers_{ 1 };
};

// What a game asks for one frame at a time: shadows, grass and the effects on the finished picture.
class FrameEffects {
public:
    FrameEffects(RandomNumbers &random, const TextureShelf &textures) : random_(random), textures_(textures)
    {
        make_grass_blades();
    }

    // Most frames ask for little; some for nearly everything at once.
    void ask()
    {
        static void (FrameEffects::*const EFFECTS[])() = {
            &FrameEffects::sun_shadow, &FrameEffects::sun_shadows, &FrameEffects::grass, &FrameEffects::more_grass,
            &FrameEffects::depth_of_field, &FrameEffects::depth_of_field_in_bands, &FrameEffects::blankets,
            &FrameEffects::views, &FrameEffects::tint, &FrameEffects::color_lookup, &FrameEffects::brightness,
            &FrameEffects::film_tweak, &FrameEffects::motion_blur, &FrameEffects::afterimage, &FrameEffects::film,
            &FrameEffects::glow, &FrameEffects::glow_in_views, &FrameEffects::bloom, &FrameEffects::warp,
            &FrameEffects::quads_under_effects, &FrameEffects::depth_probes, &FrameEffects::clear_color,
        };

        const uint32_t percent = random_.chance(60) ? 10 : 45;

        for (const auto effect : EFFECTS)
            if (random_.chance(percent))
                (this->*effect)();
    }

private:
    float share() { return random_.between(0.0f, 1.0f); }
    // The depth the effects keep away from: none in most frames.
    float keep_depth() { return random_.chance(30) ? share() : 0.0f; }

    void sun_shadow()
    {
        float light[16], camera[16];

        random_.fill(light, 16, -1.0f, 1.0f);
        random_.fill(camera, 16, -1.0f, 1.0f);
        ngl_vk_set_sun_shadow(light, camera);
    }
    void sun_shadows()
    {
        float lights[NGL_VK_SUN_SHADOWS][16], cameras[NGL_VK_SUN_SHADOWS][16];

        random_.fill(lights[0], NGL_VK_SUN_SHADOWS * 16, -1.0f, 1.0f);
        random_.fill(cameras[0], NGL_VK_SUN_SHADOWS * 16, -1.0f, 1.0f);
        ngl_vk_set_sun_shadows(random_.below(NGL_VK_SUN_SHADOWS + 1), lights, cameras);
    }
    void make_grass_blades()
    {
        uint8_t blades[40 * NGL_VK_GRASS_VERTEX_BYTES];
        uint16_t order[50];

        random_.fill_bytes(blades, sizeof blades);
        for (uint16_t i = 0; i < 50; i++)
            order[i] = i % 5 == 4 ? 0xFFFFu : (uint16_t)(i / 5 * 4 + i % 5);
        printf("grass blades: %d\n", ngl_vk_grass_mesh(blades, 40, order, 50));
    }
    std::vector<struct ngl_vk_grass_patch> make_patches()
    {
        std::vector<struct ngl_vk_grass_patch> patches(1 + random_.below(12));

        for (struct ngl_vk_grass_patch &patch : patches) {
            patch.color_texture = textures_.flat();
            patch.cell_texture = textures_.flat();
            patch.index_count = 5 * (1 + random_.below(10));
            random_.fill(patch.place, 8, -2.0f, 2.0f);
        }
        return patches;
    }
    void grass()
    {
        const std::vector<struct ngl_vk_grass_patch> patches = make_patches();
        float constants[NGL_VK_GRASS_CONSTANTS * 4];

        random_.fill(constants, NGL_VK_GRASS_CONSTANTS * 4, -1.0f, 1.0f);
        ngl_vk_set_grass(constants, random_.below(2), textures_.flat(), patches.data(), (uint32_t)patches.size());
        if (random_.chance(30))
            ngl_vk_set_grass_scissor(10, 20, 100 + random_.below(100), 100);
    }
    // A second player's view of the grass.
    void more_grass()
    {
        const std::vector<struct ngl_vk_grass_patch> patches = make_patches();
        float constants[NGL_VK_GRASS_CONSTANTS * 4];

        random_.fill(constants, NGL_VK_GRASS_CONSTANTS * 4, -1.0f, 1.0f);
        ngl_vk_add_grass(constants, random_.below(2), textures_.flat(), patches.data(), (uint32_t)patches.size(), 0,
                         (int32_t)(HEIGHT / 2), WIDTH, HEIGHT / 2);
    }
    void depth_of_field() { ngl_vk_set_depth_of_field(share(), share(), keep_depth(), share()); }
    void depth_of_field_in_bands()
    {
        ngl_vk_set_depth_of_field_bands(share(), share(), keep_depth(), share(), share(), share(), share());
    }
    void blankets()
    {
        float rects[NGL_VK_BLANKET_RECTS][4], amounts[NGL_VK_BLANKET_RECTS], dims[NGL_VK_BLANKET_RECTS];

        random_.fill(rects[0], NGL_VK_BLANKET_RECTS * 4, 0.0f, 1.0f);
        random_.fill(amounts, NGL_VK_BLANKET_RECTS, 0.0f, 1.0f);
        random_.fill(dims, NGL_VK_BLANKET_RECTS, 0.0f, 1.0f);
        ngl_vk_set_blanket_rects(random_.below(NGL_VK_BLANKET_RECTS + 1), rects, amounts, dims);
    }
    // The picture's halves as two players' views, each with an effect of its own.
    void views()
    {
        const float top[4] = { 0.0f, 0.0f, 1.0f, 0.5f }, bottom[4] = { 0.0f, 0.5f, 1.0f, 1.0f };

        ngl_vk_set_post_view(0, top);
        tint();
        ngl_vk_set_post_view(1, bottom);
        brightness();
        if (random_.chance(50))
            depth_of_field();
        ngl_vk_set_post_view(-1, nullptr);
    }
    void tint()
    {
        float weights[3], color[3];

        random_.fill(weights, 3, 0.0f, 1.0f);
        random_.fill(color, 3, 0.0f, 1.5f);
        ngl_vk_set_tint(share(), weights, color, keep_depth());
    }
    void color_lookup() { ngl_vk_set_color_lookup(textures_.color_table(), keep_depth()); }
    void brightness() { ngl_vk_set_brightness(random_.between(0.5f, 2.0f), random_.between(0.5f, 2.0f), keep_depth()); }
    void film_tweak()
    {
        float bias[4], base[3], delta[3];

        random_.fill(bias, 4, -0.5f, 0.5f);
        random_.fill(base, 3, 0.0f, 1.0f);
        random_.fill(delta, 3, -0.5f, 0.5f);
        ngl_vk_set_film_tweak(bias, base, delta, keep_depth());
    }
    void motion_blur() { ngl_vk_set_motion_blur(share(), keep_depth()); }
    void afterimage() { ngl_vk_set_afterimage(share(), random_.between(0.0f, 0.1f), keep_depth()); }
    void film()
    {
        float first[4], gray[3], move[2];

        random_.fill(first, 4, 0.0f, 1.0f);
        random_.fill(gray, 3, 0.0f, 1.0f);
        random_.fill(move, 2, -0.1f, 0.1f);
        ngl_vk_set_film(first, gray, share(), move, share(), keep_depth());
    }
    void glow()
    {
        const float toward[2] = { share(), share() };

        ngl_vk_set_glow(share(), share(), random_.below(6), share(), share(), toward);
    }
    void glow_in_views()
    {
        float rects[NGL_VK_GLOW_VIEWS][4], leans[NGL_VK_GLOW_VIEWS], toward[NGL_VK_GLOW_VIEWS][2];

        glow();
        random_.fill(rects[0], NGL_VK_GLOW_VIEWS * 4, 0.0f, 1.0f);
        random_.fill(leans, NGL_VK_GLOW_VIEWS, 0.0f, 1.0f);
        random_.fill(toward[0], NGL_VK_GLOW_VIEWS * 2, 0.0f, 1.0f);
        ngl_vk_set_glow_views(1 + random_.below(NGL_VK_GLOW_VIEWS), rects, leans, toward);
    }
    void bloom()
    {
        float setup[4], taps[4 * 32];

        random_.fill(setup, 4, 0.0f, 1.0f);
        random_.fill(taps, 4 * 32, 0.0f, 0.2f);
        ngl_vk_set_bloom(setup, taps, random_.below(5), share(), random_.chance(50) ? share() : 0.0f);
    }
    void warp()
    {
        std::vector<float> corners((4 + random_.below(60)) * 4);

        random_.fill(corners.data(), corners.size(), -1.0f, 1.0f);
        ngl_vk_set_screen_warp(corners.data(), (uint32_t)corners.size() / 4);
    }
    void quads_under_effects() { ngl_vk_set_quads_under_effects(6 * random_.below(6)); }
    void depth_probes()
    {
        float points[NGL_VK_DEPTH_PROBES][2];
        const uint32_t count = 1 + random_.below(NGL_VK_DEPTH_PROBES);

        random_.fill(points[0], count * 2, 0.0f, 1.0f);
        printf("depth asked at %u points: %llu\n", count, (unsigned long long)ngl_vk_probe_depth(points, count));
    }
    void clear_color()
    {
        float color[3];

        random_.fill(color, 3, 0.0f, 1.0f);
        ngl_vk_set_clear_color(color);
    }

    RandomNumbers &random_;
    const TextureShelf &textures_;
};

// One start of the renderer and the frames played with it.
class MadeUpGame {
public:
    MadeUpGame(RandomNumbers &random, const GameDevice *game_device, Settings &settings, bool scaled)
        : random_(random), game_device_(game_device), settings_(settings), scaled_(scaled), textures_(random),
          meshes_(random), draws_(random, textures_, meshes_), effects_(random, textures_)
    {
        settings_.choose_after_start(textures_);
        textures_.fill();
        meshes_.fill();
    }

    void play(int frames)
    {
        for (int frame = 0; frame < frames; frame++) {
            change_things();
            if (random_.chance(5))
                play_own_commands();
            else if (random_.chance(5))
                show_picture();
            else
                draw_frame();
            say_frame(frame);
            if (game_device_)
                show_on_game_device();
            say_counts();
        }
    }

private:
    void change_things()
    {
        for (uint32_t changes = random_.below(4); changes; changes--)
            textures_.change();
        for (uint32_t changes = random_.below(3); changes; changes--)
            meshes_.change();
        for (uint32_t changes = random_.below(3); changes; changes--)
            settings_.change();
        if (scaled_)
            settings_.change_scene_scale();
        if (random_.chance(2))
            textures_.fill_the_table();
        if (random_.chance(2))
            meshes_.forget_all();
        if (random_.chance(2)) {
            textures_.forget_all();
            meshes_.start_again();
        }
    }
    void draw_frame()
    {
        const bool in_the_world = random_.chance(85);
        std::vector<struct ngl_vk_mesh_draw> draws;

        if (in_the_world) {
            for (uint32_t count = random_.below(random_.chance(4) ? 700 : 40); count; count--)
                draws.push_back(draws_.make());
            ngl_vk_set_meshes(draws.data(), (uint32_t)draws.size());
            printf("marked draws first half can take: %d\n", ngl_vk_tail_ready());
        }
        effects_.ask();
        draw_quads();
    }
    // The picture over the world: the menus and the player's instruments.
    void draw_quads()
    {
        const bool last_frame_kept = random_.chance(20) && ngl_vk_keep_last_frame();
        std::vector<struct ngl_vk_vertex> corners;
        std::vector<uint8_t> picture(64 * 32 * 4);

        corners.reserve(6);     // (a frame without quads still names a place for them)
        for (uint32_t quad = random_.below(20); quad; quad--) {
            const float left = random_.between(0.0f, 300.0f), top = random_.between(0.0f, 200.0f);
            const float places[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
            const uint32_t color = random_.below(0xFFFFFFFFu), texture = pick_quad_texture(last_frame_kept);
            const float textured = random_.chance(20) ? NGL_VK_QUAD_ADD : random_.chance(70) ? 1.0f : 0.0f;

            for (const float (&place)[2] : places)
                corners.push_back({ left + 40.0f * place[0], top + 30.0f * place[1], place[0], place[1], color, textured,
                                    texture });
        }
        random_.fill_bytes(picture.data(), picture.size());
        const bool with_picture = random_.chance(30);

        printf("drawn: %d\n", ngl_vk_draw_quads(corners.data(), (uint32_t)corners.size(), (float)WIDTH, (float)HEIGHT,
                                                with_picture ? picture.data() : nullptr, 64, 32, 64 * 4));
    }
    uint32_t pick_quad_texture(bool last_frame_kept)
    {
        if (last_frame_kept && random_.chance(20))
            return NGL_VK_LAST_FRAME;
        return random_.chance(5) ? NGL_VK_THIS_FRAME : random_.chance(10) ? 0 : textures_.flat();
    }
    void show_picture()
    {
        std::vector<uint8_t> picture(100 * 80 * 4);

        random_.fill_bytes(picture.data(), picture.size());
        printf("picture shown: %d\n", ngl_vk_draw_picture(picture.data(), 100, 80, 100 * 4));
    }
    // A frame a game records itself (Call of Duty 2, 4 and World at War): here, nothing.
    void play_own_commands()
    {
        struct ngl_vk_backend backend;

        printf("backend: %d", ngl_vk_backend(&backend));
        printf(", target %u x %u, commands given: %d", backend.width, backend.height, ngl_vk_begin_frame() != nullptr);
        printf(", shown: %d\n", ngl_vk_end_frame());
    }
    void show_on_game_device()
    {
        uint32_t table[256];

        random_.fill_bytes((uint8_t *)table, sizeof table);
        if (!game_device_->show_frame(random_.chance(30) ? table : nullptr))
            printf("the frame was not put in the game's image\n");
    }
    void say_counts()
    {
        struct ngl_vk_mesh_counts meshes;
        struct ngl_vk_texture_counts textures;
        struct ngl_vk_zprobe_record pixels[8];
        uint32_t numbers[4] = {}, waits = 0, peak = 0, limit = 0, width = 0, height = 0, format = 0;
        uint64_t refused_draws = 0, refused_frames = 0, samples = 0, screen = 0, flushes = 0, frame = 0;
        float depths[NGL_VK_DEPTH_PROBES] = {};

        ngl_vk_mesh_pool(&meshes);
        ngl_vk_texture_pool(&textures);
        ngl_vk_room(&numbers[0], &numbers[1], &numbers[2], &numbers[3]);
        ngl_vk_draw_light_stats(&peak, &limit, &refused_draws, &refused_frames);
        ngl_vk_take_gpu_wait(&waits);       // (a time: not the same twice)
        printf("meshes: highest %u, waiting %u, free %u; textures: made %u, waiting %u, refused %llu\n", meshes.highest,
               meshes.waiting, meshes.free_numbers, textures.made, textures.waiting, (unsigned long long)textures.refused);
        printf("room: %u of %u, %u of %u; lights: %u of %u, refused %llu, %llu\n", numbers[0], numbers[1], numbers[2],
               numbers[3], peak, limit, (unsigned long long)refused_draws, (unsigned long long)refused_frames);
        printf("staged %llu, uploaded %llu", (unsigned long long)ngl_vk_take_staging(&flushes),
               (unsigned long long)ngl_vk_take_texture_uploads(&flushes));
        printf("; effects counted: %d", ngl_vk_effect_count(&samples, &screen));
        printf("; marked draws: %u; camo: %u; blended with samples: %u\n", ngl_vk_tail_count(), ngl_vk_camo_count(),
               ngl_vk_msaa_layer_count());
        printf("depths: %u", ngl_vk_probe_results(depths, NGL_VK_DEPTH_PROBES, &frame));
        printf(" of frame %llu; the probed pixel: %u", (unsigned long long)frame,
               ngl_vk_zprobe_results(pixels, 8, &waits, &frame));
        printf("; window pixels: %d", ngl_vk_window_pixels(&width, &height, &format) != nullptr);
        ngl_vk_target_size(&width, &height);
        printf("; target %u x %u, samples %u, reversed depth %d, anisotropy %g of %g\n", width, height, ngl_vk_msaa(),
               ngl_vk_reversed_depth(), ngl_vk_anisotropy(), ngl_vk_anisotropy_most());
    }

    RandomNumbers &random_;
    const GameDevice *const game_device_;
    Settings &settings_;
    const bool scaled_;
    TextureShelf textures_;
    MeshShelf meshes_;
    DrawMaker draws_;
    FrameEffects effects_;
};

// Where a picture lands in a window, for every way to fit it: arithmetic only.
void say_window_fits(RandomNumbers &random)
{
    for (int i = 0; i < 40; i++) {
        const uint32_t picture[2] = { random.below(2000), random.below(2000) };
        const uint32_t window[2] = { random.below(4000), random.below(3000) };
        int32_t x = 0, y = 0;
        uint32_t width = 0, height = 0;

        ngl_vk_fit_rect((int)random.below(4), picture[0], picture[1], window[0], window[1], &x, &y, &width, &height);
        printf("fit %d, %d, %u, %u", x, y, width, height);
        ngl_vk_window_rect(picture[0], picture[1], window[0], window[1], &x, &y, &width, &height);
        printf("; as set %d (%d): %d, %d, %u, %u\n", ngl_vk_window_fit(), i, x, y, width, height);
    }
}

int run(const std::string &way, uint64_t start_number, int frames, const char *folder, bool scaled)
{
    const Loader loader;
    GameDevice game_device(loader);
    RandomNumbers random(start_number);
    const char *surface_extensions[] = { "VK_KHR_surface", "VK_EXT_headless_surface" };
    const bool in_window = way == "window", borrowed = way == "borrowed";
    Settings settings(random, borrowed, in_window);
    uint32_t width = 0, height = 0;

    if (borrowed && !game_device.make()) {
        printf("the game's device could not be made\n");
        return 2;
    }
    if (in_window)
        ngl_vk_set_window(surface_extensions, 2, make_hidden_surface, (void *)&loader, 640, 480, (int)random.below(3));
    if (random.chance(30))
        printf("largest target: %d", ngl_vk_query_target_limit(&width, &height));
    printf(" %u x %u\n", width, height);
    for (int starts = random.chance(30) ? 2 : 1; starts; starts--) {
        settings.choose_before_start(folder);
        if ((borrowed ? game_device.start_renderer() : ngl_vk_init(WIDTH, HEIGHT)) != 0) {
            printf("the renderer did not start\n");
            return 3;
        }
        printf("started: %s, showing in a window: %d\n", ngl_vk_device_name(), ngl_vk_showing());
        MadeUpGame(random, borrowed ? &game_device : nullptr, settings, scaled).play(frames);
        say_window_fits(random);
        ngl_vk_max_target_size(&width, &height);
        printf("largest target in use: %u x %u; cache saved: %d\n", width, height, ngl_vk_save_pipeline_cache());
        ngl_vk_shutdown();
    }
    return 0;
}

}  // namespace

int main(int count, char **arguments)
{
    const bool scaled = count == 6 && !strcmp(arguments[5], "scaled");

    if (count != 5 && !scaled) {
        fprintf(stderr, "usage: made_up_game own|window|borrowed START_NUMBER FRAMES FOLDER [scaled]\n");
        return 1;
    }
    return run(arguments[1], strtoull(arguments[2], nullptr, 10), atoi(arguments[3]), arguments[4], scaled);
}
