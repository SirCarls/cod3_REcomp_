// Everything the game's gloves need, as one object: which pair of arms each player wears with each gun, the pairs and
// their pictures in memory, the list for the menu. A pair is another game's whole first-person arms, sleeves and
// gloves alike, drawn in place of the game's own and moved by the game's own animation.
//
// The game owns one of these and calls it from two places: the drawing thread (BeginFrame, Draw, Forget) and the F2
// menu's thread (the rest). It reads no setting, no clock and none of the game's memory itself: the caller hands all
// of that in, so the tests can drive it at any frame rate.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "game/camo/camo_index.h"
#include "game/camo/camo_layer.h"
#include "game/camo/camo_store.h"
#include "game/camo/texture_maker.h"
#include "game/camo/wear_log.h"
#include "game/gloves/arms_choices.h"
#include "game/gloves/arms_store.h"
#include "game/gloves/drawn_corner.h"
#include "game/gloves/game_arms.h"
#include "game/gloves/known_arms.h"
#include "game/gloves/mesh_maker.h"

namespace cod3::gloves {

// The player's glove settings, as they stand at the start of a frame.
struct GlovesSettings {
  bool on = true;                  // off: the game's own arms
  std::string choices_text;        // which arms each player wears with which gun (ArmsChoices' text form)
  camo::StoreSettings pictures;
};

// One surface of worn arms, ready to be drawn. All numbers are the renderer's; a picture's is 0 for one it has not.
struct WornSurface {
  uint32_t mesh = 0, corners = 0;
  camo::CamoLayer picture;           // its colour picture, with the glow behind it when it has one
  uint32_t normal = 0, shine = 0;
  ArmsLook look = ArmsLook::Solid;
  bool both_sides = false;
};

// What to draw for one surface of the game's.
enum class Instead {
  GamesOwn,   // the game's surface, as it is
  Ours,       // the worn surfaces that were handed out, in its place
  Nothing,    // nothing more: this object's arms were handed out earlier in this frame
};

struct GlovesCounts {
  uint32_t refused = 0;       // arms files and pictures refused so far
  uint32_t waiting = 0;       // pictures being read or made
  uint64_t picture_bytes = 0; // memory their pictures take now
};

class GlovesSystem {
 public:
  using Log = camo::CamoStore::Log;

  GlovesSystem(camo::TextureMaker* textures, MeshMaker* meshes, std::filesystem::path folder, Log log);

  // The drawing thread, once a frame before the first arms are drawn. `seconds_since_last_frame` is real time.
  void BeginFrame(const GlovesSettings& settings, double seconds_since_last_frame);
  // The drawing thread: whether anyone wears other arms at all. When not, Draw needn't be asked.
  bool AnyoneWearsArms() const { return on_ && !choices_.empty(); }
  // The drawing thread: what to draw for this surface in the view of split-screen player `player` (1 to 4) who holds
  // `gun`. Our surfaces are added to `surfaces`, at most `room` of them.
  Instead Draw(int player, std::string_view gun, const GameSurface& surface, const GameArms& game, size_t room,
               std::vector<WornSurface>* surfaces);
  // The drawing thread: a new level; the renderer forgot every shape and texture, the game its models.
  void Forget();

  // The menu's thread.
  camo::CamoList List() { return index_.Entries(folder_); }
  void Rescan();
  GlovesCounts counts();
  const std::filesystem::path& folder() const { return folder_; }

 private:
  static constexpr int kMostPlayers = camo::GunChoices::kMostPlayers;

  LiveArms* ArmsToShow(int player, std::string_view gun);
  LiveArms* IfReady(const std::string& id);
  bool HandOut(LiveArms* arms, const GameArms& game, size_t room, std::vector<WornSurface>* surfaces);
  // One of the arms' pictures (null: it has none, or its file can't be used).
  const camo::LiveCamo* PictureOf(const std::string& picture);
  static void SlideUnder(std::span<DrawnCorner> corners, const camo::SlidSoFar& slid);

  const std::filesystem::path folder_;
  camo::CamoIndex index_;
  Log log_;
  camo::WearLog wear_log_;
  MeshMaker* meshes_;
  ArmsStore arms_;
  camo::CamoStore pictures_;   // each pair's pictures are files in a folder of their own: <folder>/<arms>/<picture>
  KnownArms known_arms_;
  // The frame's copy of the settings, taken in BeginFrame: a choice never changes in the middle of a frame.
  bool on_ = false;
  std::string choices_text_;
  ArmsChoices choices_;
  std::array<std::string, kMostPlayers> shown_;        // the arms each player was last seen with
  std::unordered_map<uint32_t, bool> drawn_as_ours_;   // this frame's answer for each object
  std::vector<DrawnCorner> corners_;                   // kept between frames only for its memory
  std::vector<SpaceMap> skin_;
  std::atomic<bool> read_again_{false};                // set by the menu's thread, done by the drawing thread
  std::atomic<uint32_t> arms_refused_{0};              // for the menu's thread
};

}  // namespace cod3::gloves
