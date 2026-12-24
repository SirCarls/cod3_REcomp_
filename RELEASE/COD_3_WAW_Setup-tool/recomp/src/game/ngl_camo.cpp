// The game's door to its camos (what and why: ngl_camo.h). Three things live here and nowhere else: the camo
// settings, the frame's timer, and the one object that holds everything (game/camo/camo_system.h).
#include "game/ngl_camo.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/camo/camo_choices.h"
#include "game/camo/camo_folder.h"
#include "game/camo/camo_system.h"
#include "game/ngl_renderer_textures.h"

#if defined(COD3_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#endif

REXCVAR_DEFINE_BOOL(cod3_camo, true, "cod3/Display",
                    "With cod3_native_vulkan, the camos chosen in F2 (GAME > Camos) on the first-person guns. Off: "
                    "every gun exactly as the game draws it (the kill switch)");
REXCVAR_DEFINE_STRING(cod3_camo_choices, "", "cod3/Display",
                      "The camo of each player's guns, F2's choices: 'p1 springfield=camo_0123456789ab; p1 *=...' "
                      "(player 1-4, the gun as its own textures name it, or * for every gun, a camo of "
                      "data/cod3/camos/index.tsv)");
REXCVAR_DEFINE_INT32(cod3_camo_strength, 100, "cod3/Display",
                     "How strongly a chosen camo covers the gun, its shine included, in percent (100 = fully, as in "
                     "Black Ops)")
    .range(0, 100);
REXCVAR_DEFINE_INT32(cod3_camo_crawl, 100, "cod3/Display",
                     "How fast moving camos move (crawling ones, flip books and glows alike), in percent of their own "
                     "speed (0 = still, 100 = as imported)")
    .range(0, 400);
REXCVAR_DEFINE_INT32(cod3_camo_largest_side, 0, "cod3/Display",
                     "The largest side a camo is used at, in pixels (0 = its full size, the default). Lower it on a "
                     "graphics card with little memory: 2048, 1024 or 512")
    .range(0, 8192);
REXCVAR_DEFINE_INT32(cod3_camo_cache_mb, 128, "cod3/Display",
                     "How much video memory camos that no gun on screen wears may keep, in megabytes, so that "
                     "switching back to one is instant (0 = none: only worn camos stay loaded)")
    .range(0, 4096);
REXCVAR_DEFINE_BOOL(cod3_camo_cpu_blocks, false, "cod3/Debug",
                    "Debug: block-compressed camos decoded on the CPU and made as plain pixels even when the GPU could "
                    "take their blocks, to compare the two (the pictures must match)");
REXCVAR_DEFINE_BOOL(cod3_debug_camo_motion, false, "cod3/Debug",
                    "Debug: once a second the log says where each worn moving camo stands (its crawl, its flip-book "
                    "frame) and the real time it has moved for, to check that motion keeps real time at any frame rate");

namespace cod3::ngl_camo {
namespace {

// Real time from one frame to the next. This is the one place the camos and the gloves read a timer; when the game's
// shared frame clock is in the project, BeginFrame takes the frame's seconds from it and this class goes.
class FrameTimer {
 public:
  void StartFrame() {
    const auto now = std::chrono::steady_clock::now();
    seconds_of_this_frame_ = started_ ? std::chrono::duration<double>(now - last_frame_).count() : 0.0;
    last_frame_ = now;
    started_ = true;
  }
  double seconds_of_this_frame() const { return seconds_of_this_frame_; }

 private:
  std::chrono::steady_clock::time_point last_frame_;
  double seconds_of_this_frame_ = 0;
  bool started_ = false;
};

// Everything the camos keep, made the first time it is asked for and kept until the program ends.
class Camos {
 public:
  static Camos& Get() {
    static Camos camos;
    return camos;
  }

  RendererTextures renderer;
  FrameTimer timer;
  camo::CamoSystem system;

 private:
  Camos()
      : system(&renderer, camo::CamoFolder::Find(),
               [](const std::string& line) { REXLOG_INFO("cod3: camo: {}", line); }) {
    // Said once, so a log shows where imported camos have to be for the game to find them.
    const std::u8string folder = system.folder().generic_u8string();
    REXLOG_INFO("cod3: camo: camos are read from {}", std::string(folder.begin(), folder.end()));
  }
};

// The player's camo settings as they stand now, held within their ranges.
camo::CamoSettings SettingsNow() {
  camo::CamoSettings settings;
  settings.on = REXCVAR_GET(cod3_camo);
  settings.choices_text = REXCVAR_GET(cod3_camo_choices);
  settings.strength = float(std::clamp(REXCVAR_GET(cod3_camo_strength), 0, 100)) / 100.0f;
  settings.store = StoreSettingsNow();
  return settings;
}

}  // namespace

CamoList List() { return Camos::Get().system.List(); }
void Rescan() { Camos::Get().system.Rescan(); }

void BeginFrame() {
  Camos& camos = Camos::Get();
  camos.timer.StartFrame();
  camos.system.BeginFrame(SettingsNow(), camos.timer.seconds_of_this_frame());
}

bool LayerFor(int player, std::string_view weapon, Layer* out) {
  return Camos::Get().system.LayerFor(player, weapon, out);
}

#if defined(COD3_NGL_VK)
void PutOn(const Layer& layer, ngl_vk_mesh_draw* draw) {
  draw->camo_texture = layer.colour;
  draw->camo_specular_texture = layer.specular;
  draw->camo_environment_texture = layer.environment;
  draw->camo_glow_texture = layer.glow;
  draw->camo_scale = layer.scale;
  draw->camo_slide[0] = layer.pattern.right, draw->camo_slide[1] = layer.pattern.down;
  draw->camo_glow_slides[0] = layer.glow_first.right, draw->camo_glow_slides[1] = layer.glow_first.down;
  draw->camo_glow_slides[2] = layer.glow_second.right, draw->camo_glow_slides[3] = layer.glow_second.down;
  draw->camo_strength = layer.strength;
  draw->camo_is_paint = layer.is_paint ? 1u : 0u;
}
#else
void PutOn(const Layer&, ngl_vk_mesh_draw*) {}
#endif

void Forget() { Camos::Get().system.Forget(); }

// The menu's thread reads and writes the setting's text only (the drawing thread takes its own copy in BeginFrame),
// so nothing here is shared with a frame.
std::string Choice(int player, std::string_view weapon) {
  return camo::CamoChoices(REXCVAR_GET(cod3_camo_choices)).Exact(player, weapon);
}

void SetChoice(int player, std::string_view weapon, std::string_view camo_id) {
  camo::CamoChoices choices(REXCVAR_GET(cod3_camo_choices));
  if (choices.Set(player, weapon, camo_id)) REXCVAR_SET(cod3_camo_choices, choices.Text());
}

std::vector<std::string> GunsSeen() { return Camos::Get().system.GunsSeen(); }

Counts GetCounts() {
  const camo::StoreCounts store = Camos::Get().system.counts();
  Counts counts;
  counts.refused = store.refused, counts.made = store.made, counts.waiting = store.waiting;
  counts.given_back = store.given_back, counts.loaded_bytes = store.live_bytes;
  return counts;
}

std::filesystem::path Folder() { return Camos::Get().system.folder(); }

const std::string& GunInHand(int player) { return Camos::Get().system.GunInHand(player); }

double SecondsOfThisFrame() { return Camos::Get().timer.seconds_of_this_frame(); }

camo::StoreSettings StoreSettingsNow() {
  camo::StoreSettings settings;
  settings.speed_scale = double(std::clamp(REXCVAR_GET(cod3_camo_crawl), 0, 400)) / 100.0;
  settings.largest_side = uint32_t(std::clamp(REXCVAR_GET(cod3_camo_largest_side), 0, 8192));
  settings.cache_bytes = uint64_t(std::clamp(REXCVAR_GET(cod3_camo_cache_mb), 0, 4096)) << 20;
  settings.decode_blocks_on_cpu = REXCVAR_GET(cod3_camo_cpu_blocks);
  settings.log_motion = REXCVAR_GET(cod3_debug_camo_motion);
  return settings;
}

}  // namespace cod3::ngl_camo
