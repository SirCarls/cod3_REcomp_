// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22, debug only: what a split screen's detail really is
// and how full the memory behind it gets, written to the log every few seconds.
//
// Each player's view has a set of lists to itself: the games hand one view to the renderer and empty the lists before
// the next. Full detail fills them as far as a single player does. A game drops what no longer fits without a word
// (its own warning is an empty function on the console), so the log compares the fullest each list got with its size.
#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "guest_memory/guest_words.h"

namespace split_screen {

// One list in the data the game fills for each view.
struct ViewPool {
  std::string_view name;
  uint32_t used;                  // where in the view's data its count is
  uint32_t size;                  // what fits, in the count's own unit
  bool count_elsewhere = false;   // the view's data holds the count's address, not the count
};

// The small objects of a level that a player can knock over: one place for each, with a mark of 0 when it is left out.
struct ObjectList {
  uint32_t count;         // two bytes: how many there are
  uint32_t first;         // the address of the first place is kept here
  uint32_t place_bytes;
  uint32_t mark;          // where in a place its two-byte mark is
};

// Where a game keeps what the log tells. An address of 0: this game doesn't have it.
struct DetailPlaces {
  std::string_view game;
  uint32_t setting_value;   // where in a setting's record its value is
  uint32_t lod_scale_rigid, lod_scale_skinned;   // the settings' records are found through these addresses
  uint32_t model_limit, brush_limit;
  uint32_t bodies_allowed;
  uint32_t view_data;       // the address of the data being filled is kept here
  std::span<const ViewPool> pools;
};

// Writes to the log what detail split screen has and how full the lists behind it get.
class DetailLog {
 public:
  explicit DetailLog(const DetailPlaces& places) : places_(places), fullest_(places.pools.size()) {}

  // Before the game empties the lists for the next view, on the thread that does so.
  void SawView(const guest_memory::GuestWords& words, int players);

  // After the game or its server has set up a level's objects. Written at once.
  void SawObjects(const guest_memory::GuestWords& words, std::string_view whose, const ObjectList& objects) const;

 private:
  // The fullest one of the game's lists has been since the last line.
  struct Fullest {
    uint32_t used = 0;
    uint32_t times_full = 0;
  };

  void SawPools(const guest_memory::GuestWords& words);
  std::string Settings(const guest_memory::GuestWords& words) const;
  std::string Pools() const;
  void StartOver();

  static constexpr std::chrono::seconds kReportEvery{5};
  const DetailPlaces places_;
  std::vector<Fullest> fullest_;   // one for each of the game's pools
  uint32_t views_ = 0;
  std::chrono::steady_clock::time_point since_ = std::chrono::steady_clock::now();
};

}  // namespace split_screen
