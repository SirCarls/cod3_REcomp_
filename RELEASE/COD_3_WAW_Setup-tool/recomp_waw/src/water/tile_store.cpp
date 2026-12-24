// waw - enough water tiles for a picture of any length. [clock-effects-audit] 2026-12-22
// See water/tile_store.h.

#include "water/tile_store.h"

#include <algorithm>

namespace waw::water {
namespace {

constexpr uint32_t kFreeList = 0x84C430A0;
constexpr uint32_t kFreeCount = 0x84C43A98;
constexpr uint32_t kWaitingRing = 0x84C43B68;   // 1024 places of {calls left, tile}
constexpr uint32_t kWaitingFirst = 0x84C43B60;
constexpr uint32_t kWaitingEnd = 0x84C43B64;
constexpr uint32_t kWaitingMask = 1024 - 1;

}  // namespace

uint32_t GameTileLists::FreeCount() const { return words_.Word(kFreeCount); }

void GameTileLists::PutFree(uint32_t tile) const {
  const uint32_t count = FreeCount();
  words_.SetWord(kFreeList + count * 4, tile);
  words_.SetWord(kFreeCount, count + 1);
}

std::vector<uint32_t> GameTileLists::TakeAllFree() const {
  std::vector<uint32_t> tiles(FreeCount());
  for (uint32_t i = 0; i < tiles.size(); ++i) tiles[i] = words_.Word(kFreeList + i * 4);
  words_.SetWord(kFreeCount, 0);
  return tiles;
}

std::vector<GameTileLists::Waiting> GameTileLists::TakeAllWaiting() const {
  std::vector<Waiting> waiting;
  const uint32_t end = words_.Word(kWaitingEnd);
  for (uint32_t i = words_.Word(kWaitingFirst); i != end; i = (i + 1) & kWaitingMask) {
    const uint32_t place = kWaitingRing + i * 8;
    waiting.push_back({words_.Word(place), words_.Word(place + 4)});
  }
  words_.SetWord(kWaitingFirst, end);
  return waiting;
}

TileStore& TileStore::Shared() {
  static TileStore store;
  return store;
}

void TileStore::StartOver(const GameTileLists& game) {
  running_ = true;
  waiting_.clear();
  spare_.clear();
  // Taken from the back, so the tiles that are used most stay together at the start of the memory.
  for (uint32_t tile = kTiles; tile-- > kGameTiles;) spare_.push_back(tile * kTileCorners);
  std::vector<uint32_t> own = game.TakeAllFree();
  spare_.insert(spare_.end(), own.rbegin(), own.rend());
  fewest_spare_ = uint32_t(spare_.size());
}

// What the game does at the start of its own water call: a tile that has waited through three of them is spare again.
void TileStore::TakeBack(const GameTileLists& game) {
  const std::vector<GameTileLists::Waiting> done_with = game.TakeAllWaiting();
  waiting_.insert(waiting_.end(), done_with.begin(), done_with.end());
  std::erase_if(waiting_, [this](GameTileLists::Waiting& entry) {
    if (entry.calls_left > 1) {
      --entry.calls_left;
      return false;
    }
    spare_.push_back(entry.tile);
    return true;
  });
}

void TileStore::Prepare(const GameTileLists& game, uint32_t due_ms) {
  if (!running_) return;
  TakeBack(game);
  const uint32_t wanted = std::min(due_ms / kStepMs * kTilesAStep, GameTileLists::kRoom);
  while (game.FreeCount() < wanted && !spare_.empty()) {
    game.PutFree(spare_.back());
    spare_.pop_back();
  }
  fewest_spare_ = std::min(fewest_spare_, uint32_t(spare_.size()));
}

}  // namespace waw::water
