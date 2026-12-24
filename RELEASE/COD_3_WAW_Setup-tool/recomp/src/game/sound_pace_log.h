// cod3 - what the log says about the pace of the sound output. Both programs; changes nothing.
//
// The sound library mixes in blocks of 256 samples, and the console's sound system asks for a block 187.5 times a
// second (sound_mixer.cpp tells how they work together). So in every second the blocks asked for and the blocks mixed
// must both be what real time says. If one of them isn't, every sound runs too fast or too slow, whatever speed the
// game asked for. cod3_debug_sound_pace logs both every second.
//
// Without that setting there is one line when the mixer had to make up for a freeze, at most every 30 seconds.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>

namespace cod3 {

// Logs once a second whether the mixer keeps up with the sound output.
class SoundPaceLog {
 public:
  static SoundPaceLog& Get();

  void BlockAsked();  // the sound output's thread
  void PositionRead(int ring_block, bool playing);  // the mixer looked at the output's play position
  void BlockMixed();
  // The mixer mixed this many blocks more than the library's own rule would have, or fewer (negative), in one go.
  void Corrected(int blocks, int64_t took_ns);

 private:
  static constexpr int kRingBlocks = 4;

  struct Second {
    int asked = 0, back_to_back = 0, not_playing = 0, mixed = 0;
    int64_t longest_gap_ns = 0;
    std::array<int, kRingBlocks> moved_by{};  // how often the position had moved on by 0, 1, 2, 3 blocks
    int made_up = 0, left_out = 0;
  };
  struct Corrections {
    int made_up = 0, left_out = 0;
    int most_at_once = 0;
    int64_t took_ns = 0;  // to mix those
  };

  void ReportEverySecond(int64_t now_ns);
  void ReportCorrections();

  std::mutex mutex_;  // several threads count
  Second second_;
  Corrections corrections_;
  int64_t second_began_ns_ = 0, last_asked_ns_ = 0, corrections_told_ns_ = 0;
  int last_block_ = 0;
};

}  // namespace cod3
