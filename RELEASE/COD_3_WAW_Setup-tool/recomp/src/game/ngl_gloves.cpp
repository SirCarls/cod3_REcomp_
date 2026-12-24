// The game's door to its gloves (what and why: ngl_gloves.h). Three things live here and nowhere else: the glove
// settings, the draws handed to the renderer, and the one object that holds everything (game/gloves/gloves_system.h).
#include "game/ngl_gloves.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/gloves/arms_choices.h"
#include "game/gloves/front_side.h"
#include "game/gloves/gloves_system.h"
#include "game/ngl_camo.h"
#include "game/ngl_renderer_meshes.h"
#include "game/ngl_renderer_textures.h"

#if defined(COD3_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#endif

REXCVAR_DEFINE_BOOL(cod3_gloves_on, true, "cod3/Display",
                    "With cod3_native_vulkan, the arms and gloves chosen in F2 (Game > Camos) in place of the game's own "
                    "first-person arms. Off: the game's own arms (the kill switch)");
REXCVAR_DEFINE_STRING(cod3_glove_choices, "", "cod3/Display",
                      "The first-person arms of each player, F2's choices: 'p1 *=viewmodel_usa_marine_arms_e50276e7; p2 "
                      "garand=...' (player 1-4, the gun as its own textures name it, or * for every gun, a pair of "
                      "data/cod3/arms/index.tsv)");
REXCVAR_DEFINE_INT32(cod3_glove_cache_mb, 64, "cod3/Display",
                     "How much video memory the pictures of arms that nobody on screen wears may keep, in megabytes, so "
                     "that switching back to them is instant (0 = none)")
    .range(0, 4096);

namespace cod3::ngl_gloves {
namespace {

// Everything the gloves keep, made the first time it is asked for and kept until the program ends.
class Gloves {
 public:
  static Gloves& Get() {
    static Gloves everything;
    return everything;
  }

  ngl_camo::RendererTextures textures;
  RendererMeshes meshes;
  gloves::GlovesSystem system;

 private:
  Gloves()   // (the arms' folder is beside the camos')
      : system(&textures, &meshes, ngl_camo::Folder().parent_path() / "arms",
               [](const std::string& line) { REXLOG_INFO("cod3: gloves: {}", line); }) {
    const std::u8string folder = system.folder().generic_u8string();
    REXLOG_INFO("cod3: gloves: arms are read from {}", std::string(folder.begin(), folder.end()));
  }
};

gloves::GlovesSettings SettingsNow() {
  gloves::GlovesSettings settings;
  settings.on = REXCVAR_GET(cod3_gloves_on);
  settings.choices_text = REXCVAR_GET(cod3_glove_choices);
  settings.pictures = ngl_camo::StoreSettingsNow();   // motion speed and largest side are one choice for both
  settings.pictures.cache_bytes = uint64_t(std::clamp(REXCVAR_GET(cod3_glove_cache_mb), 0, 4096)) << 20;
  return settings;
}

#if defined(COD3_NGL_VK)
// Turns one surface of the worn arms into a draw that stands where the game's surface would have stood.
class WornDraw {
 public:
  explicit WornDraw(const ngl_vk_mesh_draw& of_the_game)
      : game_(of_the_game),
        front_(gloves::FrontSide::OnTheScreen(of_the_game.world, of_the_game.view_projection)) {}

  // A plain lit draw: all zero (every special shading off), then the surface, then the game's place and light.
  ngl_vk_mesh_draw Of(const gloves::WornSurface& surface) const {
    ngl_vk_mesh_draw draw{};
    draw.mesh = surface.mesh;
    draw.corners = surface.corners;
    draw.texture = surface.picture.colour;
    draw.tint = draw.texture ? kWhite : kPlainGrey;
    draw.shading = NGL_VK_SHADE_LIGHT;
    draw.alpha = AlphaOf(surface.look);
    draw.cull = CullOf(surface);
#if defined(NGL_VK_BLENDED_CULL)
    draw.blended_cull = draw.alpha == NGL_VK_ALPHA_BLEND && draw.cull != NGL_VK_CULL_NONE;
#endif
    if (draw.texture) {   // (the renderer takes bumps and shine only over a colour picture)
      draw.normal_map = surface.normal;
      draw.specular_map = surface.shine;
    }
    // Painted with its own picture, the surface looks the same, and the glow behind the picture shows.
    if (surface.picture.glow) ngl_camo::PutOn(surface.picture, &draw);
    PutWhereTheGameIs(&draw);
    LightAsTheGameDoes(&draw);
    return draw;
  }

 private:
  static constexpr uint32_t kWhite = 0xFFFFFF, kPlainGrey = 0xB0B0B0;   // grey: arms without a colour picture

  static uint32_t AlphaOf(gloves::ArmsLook look) {
    switch (look) {
      case gloves::ArmsLook::CutOut: return NGL_VK_ALPHA_TEST;
      case gloves::ArmsLook::SeeThrough: return NGL_VK_ALPHA_BLEND;
      default: return NGL_VK_ALPHA_OPAQUE;
    }
  }

  // Which faces are left out: those that wind the other way than the front does on this screen.
  uint32_t CullOf(const gloves::WornSurface& surface) const {
    if (surface.both_sides || front_ == gloves::Winding::Unknown) return NGL_VK_CULL_NONE;
    return front_ == gloves::Winding::Clockwise ? NGL_VK_CULL_CCW : NGL_VK_CULL_CW;
  }

  void PutWhereTheGameIs(ngl_vk_mesh_draw* draw) const {
    std::memcpy(draw->world, game_.world, sizeof draw->world);
    std::memcpy(draw->view_projection, game_.view_projection, sizeof draw->view_projection);
    draw->scissor_x = game_.scissor_x, draw->scissor_y = game_.scissor_y;   // split screen: the player's part
    draw->scissor_width = game_.scissor_width, draw->scissor_height = game_.scissor_height;
  }

  void LightAsTheGameDoes(ngl_vk_mesh_draw* draw) const {
    std::memcpy(draw->fog, game_.fog, sizeof draw->fog);
    draw->fog_color = game_.fog_color;
    draw->lit = game_.lit;
    std::memcpy(draw->ambient, game_.ambient, sizeof draw->ambient);
    std::memcpy(draw->light_direction, game_.light_direction, sizeof draw->light_direction);
    std::memcpy(draw->light_color, game_.light_color, sizeof draw->light_color);
    draw->extra_light_count = game_.extra_light_count;
    std::memcpy(draw->extra_light_direction, game_.extra_light_direction, sizeof draw->extra_light_direction);
    std::memcpy(draw->extra_light_color, game_.extra_light_color, sizeof draw->extra_light_color);
    draw->light_saturate = game_.light_saturate;
    draw->sun_shadowed = game_.sun_shadowed;
    draw->point_light_count = game_.point_light_count;
    std::memcpy(draw->point_light, game_.point_light, sizeof draw->point_light);
    draw->irradiance_rows = game_.irradiance_rows;
    std::memcpy(draw->irradiance, game_.irradiance, sizeof draw->irradiance);
  }

  const ngl_vk_mesh_draw& game_;
  const gloves::Winding front_;
};
#endif

}  // namespace

void BeginFrame() { Gloves::Get().system.BeginFrame(SettingsNow(), ngl_camo::SecondsOfThisFrame()); }

bool AnyoneWearsArms() { return Gloves::Get().system.AnyoneWearsArms(); }

#if defined(COD3_NGL_VK)
bool DrawInstead(int player, const gloves::GameSurface& surface, const gloves::GameArms& game,
                 const ngl_vk_mesh_draw& d, size_t room, std::vector<ngl_vk_mesh_draw>* draws) {
  std::vector<gloves::WornSurface> worn;
  const gloves::Instead instead =
      Gloves::Get().system.Draw(player, ngl_camo::GunInHand(player), surface, game, room, &worn);
  const WornDraw worn_draw(d);
  for (const gloves::WornSurface& each : worn) draws->push_back(worn_draw.Of(each));
  return instead != gloves::Instead::GamesOwn;
}
#else
bool DrawInstead(int, const gloves::GameSurface&, const gloves::GameArms&, const ngl_vk_mesh_draw&, size_t,
                 std::vector<ngl_vk_mesh_draw>*) {
  return false;
}
#endif

void Forget() { Gloves::Get().system.Forget(); }

camo::CamoList List() { return Gloves::Get().system.List(); }
void Rescan() { Gloves::Get().system.Rescan(); }

// (The menu's thread touches the setting's text only: the drawing thread takes its own copy in BeginFrame.)
std::string Choice(int player, std::string_view weapon) {
  return gloves::ArmsChoices(REXCVAR_GET(cod3_glove_choices)).Exact(player, weapon);
}

void SetChoice(int player, std::string_view weapon, std::string_view arms_id) {
  gloves::ArmsChoices choices(REXCVAR_GET(cod3_glove_choices));
  if (choices.Set(player, weapon, arms_id)) REXCVAR_SET(cod3_glove_choices, choices.Text());
}

Counts GetCounts() {
  const gloves::GlovesCounts now = Gloves::Get().system.counts();
  Counts counts;
  counts.refused = now.refused, counts.waiting = now.waiting, counts.loaded_bytes = now.picture_bytes;
  return counts;
}

}  // namespace cod3::ngl_gloves
