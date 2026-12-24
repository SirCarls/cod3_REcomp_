// cod3 - the sound library's mixer keeps to real time, so that no sound is late after a freeze. Both programs.
//
// The library (FMOD Ex) mixes every voice in software, in blocks of 256 samples (5.33 ms), into a ring of four blocks
// that the console's sound system (XAudio) plays. A thread of the library looks at the play position about every
// millisecond and mixes one block for each block the position has moved on. Mixing is what moves the sounds on, so
// every block that is never mixed leaves all playing sounds 5.33 ms late for their scene, for good. On a PC that
// happens whenever that thread is held up for longer than the ring lasts (21 ms), or the sound device's thread is held
// up and nothing is played for a while.
//
// timing/mixer_pace.h works out how many blocks are due by real time. Here the library's own code mixes that many.
//
// While nothing new is mixed the ring would be played round and round, which is heard as a buzz. It is played once and
// then falls silent.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/game_time.h"
#include "game/guest.h"
#include "game/program.h"
#include "game/sound_pace_log.h"
#include "game/test_hold.h"
#include "timing/mixer_pace.h"

REXCVAR_DEFINE_BOOL(cod3_sound_keeps_time, true, "cod3/Game",
                    "After a freeze every playing sound goes on where it would be without the freeze, in step with its "
                    "scene. Off: it stays late by what the freeze took, as the game's sound library does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_hold_mixer_ms, 0, "cod3/Debug",
                     "Tests only: hold the sound library's mixing thread this long every 10 seconds")
    .range(0, 5000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_hold_sound_output_ms, 0, "cod3/Debug",
                     "Tests only: hold the sound output's thread this long every 10 seconds")
    .range(0, 5000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_8239FE58);
REX_EXTERN(__imp__sub_8239FE00);
REX_EXTERN(__imp__sub_823BFBE0);
REX_EXTERN(__imp__sub_8238A2F8);
REX_EXTERN(__imp__sub_82379420);
REX_EXTERN(__imp__sub_822C4B48);

namespace {
namespace g = cod3::guest;

constexpr uint32_t kMixerPoll = COD3_ADDR(0x8239FE58, 0x8236F528);       // (mixer)
constexpr uint32_t kUpdateStreams = COD3_ADDR(0x8237A3A0, 0x82349A28);   // (): refills what the streams have played
constexpr uint32_t kStreamListLock = COD3_ADDR(0x8291F7B8, 0x82A9B8E0);  // pointer, 0 until the first stream

constexpr uint32_t kMixerInOutput = 0xD0;  // the mixer is a part of the library's output object
constexpr uint32_t kOutputSystem = 0x2C;   // pointer to the library's system object
constexpr uint32_t kSystemBlockSamples = 0x3A0;
constexpr uint32_t kSystemRingSamples = 0x3A4;
constexpr uint32_t kMixerNextBlock = 0x124;  // the block of the ring that is filled next
constexpr uint32_t kVoicePlaying = 0x85;     // u8 of the voice that plays the ring

constexpr uint32_t kBlockSamples = 256;
constexpr int kRingBlocks = 4;
constexpr double kBlockMs = 1000.0 * kBlockSamples / 48000.0;
constexpr int64_t kBlockNs = int64_t(kBlockMs * double(timing::kNanosecondsPerMs));
// A stream has 400 ms decoded ahead, and an update refills what the one before it saw played.
constexpr int kBlocksPerStreamUpdate = 8;

constexpr int InRing(int block) { return ((block % kRingBlocks) + kRingBlocks) % kRingBlocks; }

// Set on the thread that polls, until the poll has read the play position.
thread_local bool poll_reads_position = false;

// Mixes as many blocks as are due by real time, with the library's own code.
class SoundMixer {
 public:
  // The library's poll: look at the play position, mix. All that is due is mixed when this returns. It runs on the
  // library's mixing thread, and on the game's thread in BeforeSoundStarts.
  void Poll(PPCContext& ctx, uint8_t* base) {
    std::lock_guard lock(mutex_);
    mixer_ = ctx.r3.u32;
    looked_ = false;
    blocks_due_ = blocks_mixed_ = correction_ = 0;
    const int64_t began_ns = cod3::GameTime().NowNanoseconds();
    int64_t fastest_round_ns = MixRound(ctx, base);
    int streams_updated_at = 0;
    while (ctx.r3.u32 == 0 && blocks_due_ > 0) {
      if (TooSlow(cod3::GameTime().NowNanoseconds() - began_ns, fastest_round_ns)) {
        LeaveToLibrary();
        break;
      }
      if (blocks_mixed_ - streams_updated_at >= kBlocksPerStreamUpdate) {
        streams_updated_at = blocks_mixed_;
        if (g::ReadU32(base, kStreamListLock)) g::Call(ctx, base).Invoke(kUpdateStreams);
      }
      fastest_round_ns = std::min(fastest_round_ns, MixRound(ctx, base));
    }
    if (correction_ != 0)
      cod3::SoundPaceLog::Get().Corrected(correction_, cod3::GameTime().NowNanoseconds() - began_ns);
  }

  // The poll has read the play position (samples, at `position`). It goes on to mix the blocks from the one it fills
  // next up to the one being played, so three at most. Both are set here so that the blocks between them are the ones
  // due, and the poll runs again while there are more.
  void PositionRead(uint8_t* base, uint32_t voice, uint32_t position) {
    if (!poll_reads_position) return;
    poll_reads_position = false;
    if (!looked_ && !Look(base, voice, int(g::ReadU32(base, position) / kBlockSamples) % kRingBlocks)) return;
    const int blocks = std::min(blocks_due_, kRingBlocks - 1);
    blocks_due_ -= blocks;
    next_block_ = InRing(next_block_ + blocks);
    g::WriteU32(base, position, uint32_t(next_block_) * kBlockSamples);
  }

  // The library has mixed a block into the ring, at `buffer`.
  void BlockMixed(uint8_t* base, uint32_t output, uint32_t buffer) {
    if (output + kMixerInOutput != mixer_) return;
    ++blocks_mixed_;
    cod3::SoundPaceLog::Get().BlockMixed();
    const uint32_t block = g::ReadU32(base, mixer_ + kMixerNextBlock);
    if (block == 0) ring_ = buffer;
    if (block == 1 && ring_ && buffer > ring_) ring_bytes_ = (buffer - ring_) * kRingBlocks;
  }

  // The sound output's thread takes the next block of the ring. If the mixer hasn't looked since it took the last four,
  // there is nothing new in the ring.
  void BlockAsked(uint8_t* base) {
    cod3::SoundPaceLog::Get().BlockAsked();
    const uint32_t asked_since_look = blocks_asked_++ - asked_at_look_;
    if (asked_since_look != kRingBlocks || !ring_bytes_ || !REXCVAR_GET(cod3_sound_keeps_time)) return;
    std::memset(g::Ptr(base, ring_), 0, ring_bytes_);
  }

  // The game's thread starts a sound. Blocks that were missed until now belong to the time before it, so they are mixed
  // first. Mixed afterwards they would move the new sound on as well, and its beginning would be cut off.
  void BeforeSoundStarts(PPCContext& ctx, uint8_t* base) {
    const uint32_t mixer = mixer_;
    if (!mixer || !REXCVAR_GET(cod3_sound_keeps_time)) return;
    if (cod3::GameTime().NowNanoseconds() - last_look_ns_ < 2 * kBlockNs) return;
    g::Call(ctx, base).Invoke(kMixerPoll, {mixer});
  }

  // The library's mixing thread has ended.
  void OutputClosed() { mixer_ = ring_ = ring_bytes_ = 0; }

 private:
  // Runs the library's own poll once. Returns how long it took for each block it mixed.
  int64_t MixRound(PPCContext& ctx, uint8_t* base) {
    const int64_t began_ns = cod3::GameTime().NowNanoseconds();
    const int mixed_before = blocks_mixed_;
    ctx.r3.u64 = mixer_;
    poll_reads_position = true;
    __imp__sub_8239FE58(ctx, base);
    poll_reads_position = false;
    return (cod3::GameTime().NowNanoseconds() - began_ns) / std::max(blocks_mixed_ - mixed_before, 1);
  }

  // Works out what is due. False: it is left to the library.
  bool Look(uint8_t* base, uint32_t voice, int playing_block) {
    looked_ = true;
    const uint32_t blocks_asked = blocks_asked_;
    const int64_t now_ns = cod3::GameTime().NowNanoseconds();
    asked_at_look_ = blocks_asked;
    last_look_ns_ = now_ns;
    const bool playing = g::ReadU8(base, voice + kVoicePlaying) != 0;
    cod3::SoundPaceLog::Get().PositionRead(playing_block, playing);
    if (!playing || now_ns < left_to_library_until_ns_ || !REXCVAR_GET(cod3_sound_keeps_time) || !KnownFormat(base)) {
      pace_.Stop();
      return false;
    }
    const int next_to_mix = int(g::ReadU32(base, mixer_ + kMixerNextBlock));
    blocks_due_ = pace_.BlocksToMix({now_ns, blocks_asked, playing_block, next_to_mix});
    next_block_ = InRing(playing_block - blocks_due_);
    g::WriteU32(base, mixer_ + kMixerNextBlock, uint32_t(next_block_));
    correction_ = blocks_due_ - InRing(playing_block - next_to_mix);
    return true;
  }

  // The game sets this format once. In another one, blocks would last another time.
  bool KnownFormat(uint8_t* base) const {
    const uint32_t system = g::ReadU32(base, mixer_ - kMixerInOutput + kOutputSystem);
    return g::ReadU32(base, system + kSystemBlockSamples) == kBlockSamples &&
           g::ReadU32(base, system + kSystemRingSamples) == kBlockSamples * kRingBlocks;
  }

  // Making something up only works on a PC that mixes a good deal faster than real time. On one that doesn't it would
  // never end, and the game's thread would wait for it whenever a sound starts. The fastest round tells: the others can
  // be slow only because other programs had the processor.
  static bool TooSlow(int64_t mixing_for_ns, int64_t fastest_round_ns) {
    constexpr int64_t kFairTrialNs = 100 * timing::kNanosecondsPerMs;
    return mixing_for_ns > kFairTrialNs && fastest_round_ns > kBlockNs / 2;
  }

  // The library's own rule for a while: sounds are late, but the game goes on.
  void LeaveToLibrary() {
    constexpr int64_t kPauseNs = 30'000 * timing::kNanosecondsPerMs;
    REXLOG_WARN("cod3: sound: this PC is too busy to make up for a freeze, {:.0f} ms of sound stay late",
                double(blocks_due_) * kBlockMs);
    left_to_library_until_ns_ = cod3::GameTime().NowNanoseconds() + kPauseNs;
    blocks_due_ = 0;
    pace_.Stop();
  }

  // One poll at a time, by whichever thread.
  std::mutex mutex_;
  timing::MixerPace pace_{kBlockMs, kRingBlocks};
  bool looked_ = false;
  int blocks_due_ = 0, blocks_mixed_ = 0, next_block_ = 0;
  int correction_ = 0;  // how many more blocks are due than the library's own rule would mix
  int64_t left_to_library_until_ns_ = 0;

  // Read by the sound output's and the game's thread as well.
  std::atomic<uint32_t> mixer_ = 0, ring_ = 0, ring_bytes_ = 0;
  std::atomic<uint32_t> blocks_asked_ = 0, asked_at_look_ = 0;
  std::atomic<int64_t> last_look_ns_ = 0;
};
SoundMixer g_sound_mixer;

}  // namespace

// The library's mixing thread, about every millisecond. (mixer)
REX_HOOK_RAW(sub_8239FE58) {
  static const std::thread::id library_thread = std::this_thread::get_id();  // the first to come here
  static cod3::TestHold hold;
  if (std::this_thread::get_id() == library_thread) hold.Hold(REXCVAR_GET(cod3_debug_hold_mixer_ms));
  g_sound_mixer.Poll(ctx, base);
}

// The library's Xenon voice: getPosition(voice, u32* position, unit)
REX_HOOK_RAW(sub_823BFBE0) {
  const uint32_t voice = ctx.r3.u32, position = ctx.r4.u32;
  __imp__sub_823BFBE0(ctx, base);
  if (ctx.r3.u32 == 0) g_sound_mixer.PositionRead(base, voice, position);
}

// The library mixes blocks into its output's ring. (output, buffer, samples)
REX_HOOK_RAW(sub_8238A2F8) {
  const uint32_t output = ctx.r3.u32, buffer = ctx.r4.u32;
  __imp__sub_8238A2F8(ctx, base);
  if (ctx.r3.u32 == 0) g_sound_mixer.BlockMixed(base, output, buffer);
}

// The library's setPaused(channel, paused). A sound is made paused and started with this.
REX_HOOK_RAW(sub_82379420) {
  if (ctx.r4.u32 == 0) g_sound_mixer.BeforeSoundStarts(ctx, base);
  __imp__sub_82379420(ctx, base);
}

// The library closes its output. (output)
REX_HOOK_RAW(sub_8239FE00) {
  __imp__sub_8239FE00(ctx, base);
  g_sound_mixer.OutputClosed();
}

// XAudio's render callback: the sound output takes one block of 256 samples.
REX_HOOK_RAW(sub_822C4B48) {
  static cod3::TestHold hold;
  hold.Hold(REXCVAR_GET(cod3_debug_hold_sound_output_ms));
  g_sound_mixer.BlockAsked(base);
  __imp__sub_822C4B48(ctx, base);
}
