// cod3 - whose view each part of a shared picture is.
//
// The game gives each local player one layout: the top or bottom half, or one of the four quarters. With three players
// player 1 has the top half and players 2 and 3 have the two bottom quarters, so a view's place on the screen does not
// say its player's number. The game's own table of layouts does, and ViewOwners reads it.
#pragma once

#include <atomic>
#include <cstdint>

#include "game/guest.h"
#include "game/split_screen/local_players.h"

namespace cod3::split_screen {

// Which of the players on this screen each quarter of the picture belongs to.
//
// The frame's thread reads the game's table once a frame (Latch), before anything asks. Any thread may ask. The
// values are stored one at a time: a reader that meets a change of layout half way gets one frame of a mix.
class ViewOwners {
 public:
  static constexpr int kQuarters = 4;  // 0 top left, 1 top right, 2 bottom left, 3 bottom right

  static ViewOwners& Shared() {
    static ViewOwners owners;
    return owners;
  }

  // The quarter in which a view starts, from its part of the picture (left, top, right, bottom, each 0 to 1): a
  // half's first quarter, or a quarter's own.
  static int QuarterOf(const float part[4]) { return (part[0] >= 0.25f ? 1 : 0) + (part[1] >= 0.25f ? 2 : 0); }

  // Reads which player has which quarter now.
  void Latch(uint8_t* base) {
    int player[kQuarters] = {kNotLocal, kNotLocal, kNotLocal, kNotLocal};
    uint32_t layout[kQuarters] = {};
    bool split = false;
#if defined(COD3_MP)
    const int players = LocalPlayers(base).Count();
    for (int client = 0; players >= 2 && players <= kMostPlayers && client < players; ++client) {
      const uint32_t its_layout = guest::ReadU32(base, kClientLayout + client * kClientLayoutStride);
      const uint32_t covered = QuartersOf(its_layout);
      for (int quarter = 0; quarter < kQuarters; ++quarter) {
        if (!(covered & (1u << quarter))) continue;
        player[quarter] = client;
        layout[quarter] = its_layout;
        split = true;
      }
    }
#else
    (void)base;  // the campaign has one player
#endif
    for (int quarter = 0; quarter < kQuarters; ++quarter) {
      player_[quarter].store(player[quarter], std::memory_order_relaxed);
      layout_[quarter].store(layout[quarter], std::memory_order_relaxed);
    }
    split_.store(split, std::memory_order_relaxed);
  }

  // Whether the picture is shared between players.
  bool Split() const { return split_.load(std::memory_order_relaxed); }

  // The player whose view holds a quarter (0 is player 1), or kNotLocal when no player's layout has it.
  int PlayerIn(int quarter) const {
    return Holds(quarter) ? player_[quarter].load(std::memory_order_relaxed) : kNotLocal;
  }

  // The game's layout number of the view that holds a quarter (3 top half, 4 bottom half, 5 to 8 the quarters), or 0.
  uint32_t LayoutIn(int quarter) const { return Holds(quarter) ? layout_[quarter].load(std::memory_order_relaxed) : 0; }

 private:
#if defined(COD3_MP)
  // cod3mp's layout of each local client (ultrawide.cpp kMpClientLayout; hud_area.h LayoutRect draws them)
  static constexpr uint32_t kClientLayout = 0x82C7A31C;
  static constexpr uint32_t kClientLayoutStride = 3208;

  // The quarters a layout covers (bit q: quarter q).
  static uint32_t QuartersOf(uint32_t layout) {
    if (layout == 3) return 0x3u;  // the top half
    if (layout == 4) return 0xCu;  // the bottom half
    return layout >= 5 && layout <= 8 ? 1u << (layout - 5) : 0u;
  }
#endif

  static bool Holds(int quarter) { return quarter >= 0 && quarter < kQuarters; }

  std::atomic<int> player_[kQuarters] = {kNotLocal, kNotLocal, kNotLocal, kNotLocal};
  std::atomic<uint32_t> layout_[kQuarters] = {0, 0, 0, 0};
  std::atomic<bool> split_{false};
};

}  // namespace cod3::split_screen
