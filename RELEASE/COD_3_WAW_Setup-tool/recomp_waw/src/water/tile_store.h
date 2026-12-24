// waw - enough water tiles for a picture of any length. [clock-effects-audit] 2026-12-22
//
// World at War draws its moving water as 256 squares round the player. A square keeps the last two states of its
// surface, and every ripple step (18 ms) makes a new state for 16 squares. A state is a tile of memory that the GPU
// reads, so a tile that is done with has to wait for three more water calls before it is used again. The game has 608
// tiles: 512 are always in use and 96 are spare, enough for 6 steps in three pictures. Below about 28 pictures a second
// that is too few. The game then throws away the time it has no tiles for, and the water slows down: to 72 % at 20
// pictures a second, 36 % at 10, 18 % at 5.
//
// TileStore has tiles for pictures of up to 0.7 seconds, the most that the game's own list has room for, in memory of
// its own. It keeps the spare ones and, before each water call, puts as many into the game's list as that call will take.
#pragma once

#include <cstdint>
#include <vector>

#include "guest_memory/guest_words.h"

namespace waw::water {

using guest_memory::GuestWords;

// The game's two lists of tiles: the free ones, and the ones that wait until the GPU is done with them.
class GameTileLists {
 public:
  static constexpr uint32_t kRoom = 638;   // places in the list of free tiles

  struct Waiting {
    uint32_t calls_left;
    uint32_t tile;
  };

  explicit GameTileLists(GuestWords words) : words_(words) {}

  uint32_t FreeCount() const;
  void PutFree(uint32_t tile) const;
  std::vector<uint32_t> TakeAllFree() const;
  std::vector<Waiting> TakeAllWaiting() const;

 private:
  GuestWords words_;
};

class TileStore {
 public:
  static constexpr uint32_t kStepMs = 18;           // a ripple step
  static constexpr uint32_t kTilesAStep = 16;
  static constexpr uint32_t kCallsToWait = 3;
  static constexpr uint32_t kTilesInUse = 512;      // 256 squares, two states each
  static constexpr uint32_t kLongestPictureMs = 700;
  static constexpr uint32_t kStepsInLongest = (kLongestPictureMs + kStepMs - 1) / kStepMs;
  static constexpr uint32_t kTiles = kTilesInUse + kCallsToWait * kTilesAStep * kStepsInLongest;
  static constexpr uint32_t kGameTiles = 608;       // what the game makes for itself
  static constexpr uint32_t kTileCorners = 289;     // 17 x 17; the game numbers a tile by its first corner
  static constexpr uint32_t kTileBytes = kTileCorners * 16;
  static_assert(kStepsInLongest * kTilesAStep <= GameTileLists::kRoom);

  static TileStore& Shared();

  // The game has just filled its list with its own 608 tiles. The store takes them in and adds the rest of its own.
  void StartOver(const GameTileLists& game);

  // A water call begins, with `due_ms` to make up for.
  void Prepare(const GameTileLists& game, uint32_t due_ms);

  uint32_t FewestSpare() const { return fewest_spare_; }   // since StartOver
  bool Running() const { return running_; }

 private:
  void TakeBack(const GameTileLists& game);

  bool running_ = false;
  std::vector<uint32_t> spare_;
  std::vector<GameTileLists::Waiting> waiting_;
  uint32_t fewest_spare_ = 0;
};

}  // namespace waw::water
