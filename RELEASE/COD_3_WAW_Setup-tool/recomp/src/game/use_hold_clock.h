// cod3 - how long each player has really held the Use button. Both programs; no game addresses, tested on its own
// (tests/test_use_hold_clock.cpp).
//
// The game goes by its level time and by the frames it sees the button in. In slow motion its level time runs slower than
// real time, and a key tapped for 100 ms stays down for two frames: at 5 frames a second that is a hold of 400 ms. A hold
// is the player's finger, so this goes by the times the button itself went down and up.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>

namespace cod3::use_hold {

// Knows how long each player's Use button is, or was, really down.
// Any thread: a button is pressed on the client's side and checked on the server's. Players 0 to 3; times in
// milliseconds of one clock (the game's Sys_Milliseconds, which its button functions are given).
class HoldClock {
 public:
  // The player's Use button `key` went down or up at `time`; `now` is the clock's time.
  void ButtonDown(int player, int key, int32_t time, int32_t now);
  void ButtonUp(int player, int key, int32_t time);
  // How long the player's last press has lasted so far, or did last. 0: there was none.
  int HeldMs(int player, int32_t now);
  // The key of the player's press that is still held, as far as this clock knows.
  std::optional<int> KeyHeld(int player);

 private:
  struct Press {
    int key = 0;
    int32_t down = 0;
    std::optional<int32_t> up;
  };
  std::optional<Press>* LastOf(int player);

  std::mutex mutex_;
  std::array<std::optional<Press>, 4> last_;
};

}  // namespace cod3::use_hold
