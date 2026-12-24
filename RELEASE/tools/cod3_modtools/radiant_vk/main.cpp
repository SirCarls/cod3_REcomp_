// CoD3 Mod Tools native SDL3 + Vulkan 3D Radiant + Halo 3 Forge Viewport.
#include "scene_io.h"
#include "viewport_math.h"
#include "vk_renderer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#if COD3_HAS_SDL3_VULKAN
#include <SDL3/SDL.h>
#endif

namespace {

int RunSelfTest() {
    using namespace cod3::radiant;
    const std::string sample = R"({
      "format": "cod3_c3map",
      "brushes": [
        { "id": 1, "name": "floor", "bounds": [[-256.0, -256.0, -16.0], [256.0, 256.0, 0.0]] }
      ],
      "entities": [
        { "id": 1, "classname": "spawn_dm", "origin": [0.0, 0.0, 16.0] }
      ],
      "forge_objects": [
        { "id": 1, "palette_id": "block_1x1", "origin": [0.0, 0.0, 64.0], "angles": [0.0, 45.0, 0.0] },
        { "id": 2, "palette_id": "gad_tele_send", "origin": [128.0, 0.0, 32.0], "angles": [0.0, 0.0, 0.0] }
      ]
    })";
    SceneDocument doc;
    ExtractBoundsFromText(sample, doc);
    if (doc.brushes.size() != 1 || doc.entities.size() != 1 || doc.forge_objects.size() != 2) {
        std::cerr << "ExtractBoundsFromText failed\n";
        return 1;
    }
    const auto tris = BuildSceneTriangles(doc, 1);
    if (tris.size() != 144) {
        std::cerr << "BuildSceneTriangles expected 144 verts (4 boxes), got " << tris.size() << "\n";
        return 1;
    }
    const Ray hit_ray{{-500.0f, 0.0f, -8.0f}, {1.0f, 0.0f, 0.0f}};
    if (!IntersectRayAABB(hit_ray, doc.brushes[0].bmin, doc.brushes[0].bmax).has_value()) {
        std::cerr << "IntersectRayAABB failed\n";
        return 1;
    }
    if (std::abs(SnapToGrid(23.0f, 16) - 16.0f) > 1e-4f) {
        std::cerr << "SnapToGrid failed\n";
        return 1;
    }
    Camera3D cam;
    cam.MoveLocal(10.0f, 0.0f, 5.0f);
    const Mat4 vp = cam.BuildViewProjection(16.0f / 9.0f);
    if (std::abs(vp.m[3]) < 1e-6f && std::abs(vp.m[7]) < 1e-6f && std::abs(vp.m[11]) < 1e-6f) {
        std::cerr << "Camera3D projection degenerate\n";
        return 1;
    }
    std::cout << "radiant_vk self-test passed (verts=" << tris.size()
              << ", entities=" << doc.entities.size()
              << ", forge_objects=" << doc.forge_objects.size() << ")\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--self-test") {
            return RunSelfTest();
        }
    }

    cod3::radiant::SceneDocument doc;
    if (argc >= 2) {
        if (!cod3::radiant::LoadC3MapScene(argv[1], doc)) {
            std::cerr << "radiant_vk: unable to open map: " << argv[1] << "\n";
            return 1;
        }
    } else {
        doc.brushes.push_back({1, "default_floor", "default", {-256.f, -256.f, -16.f}, {256.f, 256.f, 0.f}});
        doc.entities.push_back({1, "info_player_start", {0.f, 0.f, 16.f}});
    }

#if COD3_HAS_SDL3_VULKAN
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "radiant_vk: SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("CoD3 Radiant + Halo 3 Forge Vulkan 3D", 1280, 800, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!win) {
        std::cerr << "radiant_vk: SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        SDL_Quit();
        return 1;
    }

    cod3::radiant::VulkanViewportRenderer renderer;
    const std::string exe_dir = std::filesystem::path(argv[0]).parent_path().string();
    if (!renderer.Init(win, exe_dir)) {
        std::cerr << "radiant_vk: Vulkan renderer initialization failed\n";
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    bool running = true;
    bool precision_mode = false;
    int held_forge_id = -1;
    float carry_dist = 192.0f;
    uint64_t last_ns = SDL_GetTicksNS();

    while (running) {
        const uint64_t now_ns = SDL_GetTicksNS();
        const float dt = std::min(0.1f, static_cast<float>(now_ns - last_ns) * 1e-9f);
        last_ns = now_ns;

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                const auto k = ev.key.key;
                if (k == SDLK_ESCAPE) running = false;
                else if (k == SDLK_P) precision_mode = !precision_mode;
                else if (k == SDLK_F) {
                    if (held_forge_id >= 0) {
                        held_forge_id = -1;
                    } else {
                        cod3::radiant::Vec3 f, r, u;
                        doc.camera.Basis(f, r, u);
                        float best_t = 1e9f;
                        for (const auto& fo : doc.forge_objects) {
                            const cod3::radiant::Vec3 h{32.f, 32.f, 32.f};
                            auto hit = cod3::radiant::IntersectRayAABB({doc.camera.position, f}, fo.origin - h, fo.origin + h);
                            if (hit && *hit < best_t) {
                                best_t = *hit;
                                held_forge_id = fo.id;
                                carry_dist = std::clamp(best_t, 64.0f, 512.0f);
                            }
                        }
                    }
                } else if (k >= SDLK_1 && k <= SDLK_5) {
                    const char* presets[] = {"block_1x1", "wall_single", "ramp_steps", "wep_garand", "gad_tele_two"};
                    cod3::radiant::Vec3 f, r, u;
                    doc.camera.Basis(f, r, u);
                    cod3::radiant::ForgeObjectEntry fo;
                    fo.id = static_cast<int>(doc.forge_objects.size()) + 1;
                    fo.palette_id = presets[k - SDLK_1];
                    fo.origin = doc.camera.position + f * 180.0f;
                    doc.forge_objects.push_back(fo);
                    held_forge_id = fo.id;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION && (ev.motion.state & SDL_BUTTON_RMASK)) {
                const float sens = precision_mode ? 0.08f : 0.25f;
                doc.camera.yaw_deg -= ev.motion.xrel * sens;
                doc.camera.pitch_deg = std::clamp(doc.camera.pitch_deg - ev.motion.yrel * sens, -85.0f, 85.0f);
            }
        }

        const bool* keys = SDL_GetKeyboardState(nullptr);
        const float speed = (precision_mode ? 80.0f : 380.0f) * dt;
        if (keys[SDL_SCANCODE_W]) doc.camera.MoveLocal(speed, 0.0f, 0.0f);
        if (keys[SDL_SCANCODE_S]) doc.camera.MoveLocal(-speed, 0.0f, 0.0f);
        if (keys[SDL_SCANCODE_D]) doc.camera.MoveLocal(0.0f, speed, 0.0f);
        if (keys[SDL_SCANCODE_A]) doc.camera.MoveLocal(0.0f, -speed, 0.0f);
        if (keys[SDL_SCANCODE_E]) doc.camera.MoveLocal(0.0f, 0.0f, speed);
        if (keys[SDL_SCANCODE_Q]) doc.camera.MoveLocal(0.0f, 0.0f, -speed);

        if (held_forge_id >= 0) {
            cod3::radiant::Vec3 f, r, u;
            doc.camera.Basis(f, r, u);
            for (auto& fo : doc.forge_objects) {
                if (fo.id == held_forge_id) {
                    fo.origin = doc.camera.position + f * carry_dist;
                    break;
                }
            }
        }

        const auto vp = doc.camera.BuildViewProjection(renderer.Aspect());
        const auto verts = cod3::radiant::BuildSceneTriangles(doc, held_forge_id);
        renderer.DrawFrame(vp, verts);
    }

    renderer.Shutdown();
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
#else
    std::cout << "Built without SDL3/Vulkan headers; loaded " << doc.brushes.size()
              << " brushes and " << doc.forge_objects.size() << " forge objects.\n";
    return 0;
#endif
}
