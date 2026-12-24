// waw - World at War's native renderer: the sea of Makin and the Pacific's other levels, from the game's draws to the
// renderer's (ngl_vk/sea_water.h).
//
// The game draws it in two parts that go together: the far sea, a sheet of the level (technique "water_dynamic_far"),
// and the moving tiles near the player (surface type 5, "water_dynamic_near"). With split screen the game itself sends
// no tiles, and tells the far sea to begin at the eye. Each draw brings its own view along, so any number of players'
// views can be in a frame.
//
// A draw of the sea that can't be drawn is counted by its reason, and the reasons are logged: none is lost silently.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "waw_sea_look.h"
#include "waw_sea_sheets.h"
#include "waw_sea_step.h"
#include "waw_sea_tiles.h"

namespace waw::native {

// The sea from the game's draws to the renderer's; counts and logs what can't be drawn.
class SeaWater {
 public:
  // What the native side lends to it at the frame's end.
  struct Lender {
    std::function<uint32_t(const TextureFetch&)> texture;      // the renderer's texture; 0: none
    std::function<void(float view_projection[16])> use_depth;  // the game's depth made the renderer's
    float screen_width, screen_height;                         // all of the game's 3D screen, in its own pixels
  };

  // A lit draw is the sea's when it is of this surface type, or its technique's name begins so.
  static constexpr uint32_t kTileSurfaceType = 5;
  static constexpr const char* kTechniqueName = "water_dynamic";
  // The draws of this technique type go into the picture of the effects' lights.
  static constexpr uint32_t kLightsTechniqueType = 7;

  // Keeps a draw of the sea as the game makes it.
  void Keep(const uint8_t* base, uint32_t state, uint32_t arguments);
  // One draw into the picture of the effects' lights, which the console's sea mirrors and ours doesn't yet.
  void CountLightsDraw() { ++lights_draws_; }

  // Hands the frame's sea to the renderer (none, when there is none). false: the renderer has no room for a mesh.
  bool Show(const uint8_t* base, const Lender& lender);

  // What became of the frame's draws, for the log line of a saved frame.
  std::string Summary() const;

  // The next frame begins.
  void Clear();
  // The renderer has forgotten every mesh.
  void ForgetMeshes() { sheets_.Forget(); }

 private:
  static constexpr uint32_t kMostTriangles = 65536;  // of one draw; more is a misread
  static constexpr uint32_t kFramesInALogLine = 600;

  struct KeptDraw {
    ngl_vk_sea_water_draw draw{};
    std::array<int32_t, 4> viewport{};  // x, y, width, height
    TextureFetch ripple_map{}, foam_map{};
    SeaSheetPlace sheet;                // a sheet's
  };
  // Of one of a draw's streams of corners.
  struct Stream {
    uint32_t stride = 0;
    uint32_t address = 0;  // in the GPU's memory; 0: it has none
  };

  static Stream StreamOf(const uint8_t* base, uint32_t state, uint32_t number);
  // nullptr, or why the draw can't be drawn.
  const char* KeepCorners(const uint8_t* base, uint32_t state, uint32_t arguments, KeptDraw& kept);
  static void PlaceView(const KeptDraw& kept, const Lender& lender, ngl_vk_sea_water_draw& draw);
  void LeaveOut(const char* reason, const std::string& technique);
  // The numbers of the first sheet and the first tile, to hold against the level's own.
  void LogFirstOfItsKind(const ngl_vk_sea_water_draw& draw);
  void LogNowAndThen();

  SeaLook look_;
  SeaTiles tiles_;
  SeaSheets sheets_;
  SeaStepLog step_;
  std::vector<KeptDraw> kept_;
  uint32_t shown_ = 0, frame_left_out_ = 0;    // of this frame's draws
  bool shown_before_ = false;                  // the renderer has some water from the last frame

  // Since the last log line
  std::map<std::string, uint64_t> left_out_;   // by reason
  uint64_t handed_over_ = 0, lights_draws_ = 0;
  uint32_t frames_with_sea_ = 0;

  bool logged_kinds_[2] = {};                  // NGL_VK_SEA_SHEET, NGL_VK_SEA_TILE
  std::set<std::string> named_;                // the reasons that were logged at once, with their technique
};

}  // namespace waw::native
