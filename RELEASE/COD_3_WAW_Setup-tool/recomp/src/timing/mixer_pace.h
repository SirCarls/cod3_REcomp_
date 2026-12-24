// Keeps a software sound mixer on real time.
//
// Such a mixer fills a ring of blocks that the sound output plays. It looks at the play position again and again and
// mixes one block for each block the output has moved on. Two things make it lose time for good:
//  - Its thread is held up for longer than the ring. The play position has gone all the way round by then, which looks
//    as if it had moved less, or not at all.
//  - The output stands still (the sound device's thread was held up). Nothing is played, so nothing is mixed.
// The game goes on in real time, so from then on every sound that was playing is late for its scene, and stays late.
// On a busy PC the output can also ask for more than real time needs, by a tenth for minutes: its system throws sound
// away and asks for the next. A mixer that follows it is ahead of the scene by seconds soon.
//
// MixerPace says how many blocks to mix, so that this can't happen. The missed blocks are mixed as well, although
// newer ones take their place in the ring before anyone can hear them: mixing is what moves the sounds on.
//
// Nothing here knows a particular game or sound library.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "timing/game_clock.h"

namespace timing {

// Tells a sound mixer how many blocks are due by real time, also after a freeze.
class MixerPace {
 public:
  // How far the output may fall behind before the mixer goes on without it. Outputs ask for their blocks in bursts, so
  // some of this is normal, and what is left of it is too little to notice. (The SDK keeps at most 8 blocks of 5.33 ms
  // waiting for the sound device: 43 ms.)
  static constexpr double kSlackMs = 43.0;
  // How far it may run ahead of the furthest it was when it had filled its store. That was full, so this is less.
  static constexpr double kAheadMs = 21.0;
  // Two looks further apart are not made up, as GameClock does not make up such a frame.
  static constexpr double kLongestGapMs = GameClock::kLongestFrameMs;
  // The sound device's clock may run slower or faster than the timer by this much without being corrected.
  static constexpr double kClockDifference = 500e-6;
  // For so long after a start the output may fill its own store of blocks, however large that is.
  static constexpr double kFillingMs = 1000.0;

  MixerPace(double block_ms, int ring_blocks) : block_ms_(block_ms), ring_blocks_(ring_blocks) {}

  // The mixer looks at the output.
  struct Look {
    int64_t now_ns = 0;         // the game's timer
    uint32_t blocks_asked = 0;  // counted up whenever the output takes a block; read after ring_block
    int ring_block = 0;         // the block of the ring that the output plays next
    int next_to_mix = 0;        // the block of the ring that the mixer would fill next
  };

  // How many blocks to mix now. They belong right before `ring_block`, so that the output plays them in order.
  int BlocksToMix(const Look& look) {
    const double since_last = double(look.now_ns - last_.now_ns) / double(kNanosecondsPerMs) / block_ms_;
    if (!started_ || since_last < 0.0 || since_last > kLongestGapMs / block_ms_) return Start(look);
    const int moved = Moved(look);
    last_ = look;
    behind_ += since_last - moved;
    const int blocks = moved + Correction(moved);
    behind_ -= blocks - moved;
    FollowOutput(since_last);
    return blocks;
  }

  // The output does not play: its position means nothing until it does.
  void Stop() { started_ = false; }

  // Blocks mixed because the output stood still, and left out because it then ran ahead.
  int64_t mixed_without_output() const { return without_output_; }
  int64_t left_out() const { return left_out_; }

 private:
  int InRing(int blocks) const { return ((blocks % ring_blocks_) + ring_blocks_) % ring_blocks_; }

  int Start(const Look& look) {
    started_ = true;
    last_ = look;
    behind_ = least_behind_ = 0.0;
    filling_ = kFillingMs / block_ms_;
    return InRing(look.ring_block - look.next_to_mix);
  }

  // How many blocks the output has played since the last look. The ring's position gives it exactly but for whole laps,
  // and the count of blocks asked for gives the laps. That count is read a moment later, so it can be one off.
  int Moved(const Look& look) const {
    const int in_ring = InRing(look.ring_block - last_.ring_block);
    const int asked = int(look.blocks_asked - last_.blocks_asked);
    const int laps = std::max(asked - in_ring + 1, 0) / ring_blocks_;
    return in_ring + laps * ring_blocks_;
  }

  // behind_ is how many blocks the mixed sound is behind real time, counted from where it started, if the mixer follows
  // the output. When all goes well it keeps to its least value, which changes only as slowly as two clocks differ.
  int Correction(int moved) {
    const double late = behind_ - least_behind_ - slack_;
    if (late > 0.0) {
      const int missing = int(std::ceil(late));
      without_output_ += missing;
      return missing;
    }
    const double early = lowest_allowed_ - behind_;
    if (filling_ <= 0.0 && early > 0.0) {
      const int surplus = std::min(int(std::ceil(early)), moved);
      left_out_ += surplus;
      return -surplus;
    }
    return 0;
  }

  // least_behind_ may sink to lowest_allowed_. That follows it by the difference of the clocks only, so an output that
  // asks for too much, however slowly, takes the sound no further ahead than kAheadMs.
  void FollowOutput(double since_last) {
    const double clocks_differ = since_last * kClockDifference;
    least_behind_ = std::min(least_behind_ + clocks_differ, behind_);
    const double lowest = least_behind_ - kAheadMs / block_ms_;
    lowest_allowed_ = filling_ > 0.0 ? lowest : std::max(lowest_allowed_ - clocks_differ, lowest);
    filling_ -= since_last;
  }

  const double block_ms_;
  const double slack_ = kSlackMs / block_ms_;  // from here on in blocks
  const int ring_blocks_;
  bool started_ = false;
  Look last_;
  double behind_ = 0.0, least_behind_ = 0.0, lowest_allowed_ = 0.0;
  double filling_ = 0.0;  // what is left of kFillingMs
  int64_t without_output_ = 0, left_out_ = 0;
};

}  // namespace timing
