// cod3 - the game's sound library as our code sees it: its sounds, the voices they play on, FMOD's channels. Both
// programs.
//
// The library is Treyarch's own, on top of FMOD Ex. Whatever the game wants to hear is a Sound. To be heard it needs
// one of a fixed number of Voices, and FMOD plays the voice's sound on a Channel. Once a frame the library goes over
// all of them (sound_start.cpp tells how).
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "game/guest.h"
#include "game/program.h"

namespace cod3::sounds {

// One of the sound library's fixed number of voices, read from the game's memory.
class Voice {
 public:
  enum class State : uint8_t {
    kFree,
    kNew,
    kOpening,  // a stream: its file is being opened
    kReady,    // made, and paused
    kPlaying,
    kPaused,
    kDone,
    kStopping,
  };
  // What the library has told the voice to do. Its next look at the voices (nslFmodUpdate) carries it out.
  enum Order : uint8_t { kStart = 1, kPause = 2, kResume = 4, kStop = 8 };

  template <typename Visitor>
  static void ForEach(uint8_t* base, Visitor visit) {
    const uint32_t voices = guest::ReadU32(base, kVoices), fmod_voices = guest::ReadU32(base, kFmodVoices);
    if (!voices || !fmod_voices) return;
    const uint32_t count = std::min(guest::ReadU32(base, kCount), kMost);
    for (uint32_t number = 0; number < count; ++number)
      visit(Voice(base, number, voices + number * kVoiceBytes, fmod_voices + number * kFmodVoiceBytes));
  }

  uint32_t Number() const { return number_; }
  State GetState() const { return State(guest::ReadU8(base_, voice_ + 0x108)); }
  bool IsTold(Order order) const { return (guest::ReadU8(base_, voice_ + 0x109) & order) != 0; }
  void Tell(Order order) { guest::WriteU8(base_, voice_ + 0x109, guest::ReadU8(base_, voice_ + 0x109) | order); }

  uint32_t SoundHandle() const { return guest::ReadU32(base_, voice_ + 0x114); }
  bool IsStream() const { return (guest::ReadU8(base_, voice_ + 0x10B) & 1) != 0; }
  bool Loops() const { return (guest::ReadU8(base_, voice_ + 0x10B) & 2) != 0; }
  float Pitch() const { return guest::ReadF32(base_, voice_ + 0x0C); }  // 1: the sound's own rate
  uint32_t ChannelHandle() const { return guest::ReadU32(base_, fmod_voice_ + 4); }  // 0: it has none

  // Whether FMOD can start its stream part way in: the stream's file then has a table of where each packet begins.
  bool CanStartPartWay() const {
    const uint32_t fmod_sound = guest::ReadU32(base_, fmod_voice_);
    const uint32_t codec = fmod_sound ? guest::ReadU32(base_, fmod_sound + 0x3C) : 0;
    if (!codec || guest::ReadU32(base_, codec + 0x7C) != kXmaSetPosition) return false;
    const uint32_t packet_table = guest::ReadU32(base_, codec + 0xDC);
    return packet_table && guest::ReadU32(base_, packet_table + 4) > 1;
  }

 private:
  static constexpr uint32_t kCount = COD3_ADDR(0x825A16AC, 0x825B183C);
  static constexpr uint32_t kVoices = COD3_ADDR(0x8290CC0C, 0x82A89AE0);      // pointer
  static constexpr uint32_t kFmodVoices = COD3_ADDR(0x8290CC10, 0x82A89AE4);  // pointer
  static constexpr uint32_t kVoiceBytes = 0x140;
  static constexpr uint32_t kFmodVoiceBytes = COD3_ADDR(0x674, 0x1F4);
  static constexpr uint32_t kMost = 256;
  static constexpr uint32_t kXmaSetPosition = COD3_ADDR(0x823B9298, 0x82388920);  // FMOD's XMA decoder

  Voice(uint8_t* base, uint32_t number, uint32_t voice, uint32_t fmod_voice)
      : base_(base), number_(number), voice_(voice), fmod_voice_(fmod_voice) {}

  uint8_t* base_;
  uint32_t number_, voice_, fmod_voice_;
};

// One sound the game wants to be heard, read from the sound library's memory.
class Sound {
 public:
  enum class State : uint8_t { kNone, kNew, kAskedFor, kReady, kPlaying, kPaused };

  // The game keeps a handle. The sound is gone when it has ended or was given up.
  static std::optional<Sound> Find(uint8_t* base, uint32_t handle) {
    const uint32_t place = (guest::ReadU32(base, kList + kPlaceMask) | kFreePlace) & handle;
    if (place >= guest::ReadU32(base, kList + kPlaces) || HandleAt(base, place) != handle) return std::nullopt;
    return Sound(base, place);
  }

  template <typename Visitor>
  static void ForEach(uint8_t* base, Visitor visit) {
    const uint32_t places = guest::ReadU32(base, kList + kPlaces);
    for (uint32_t place = 0; place < places; ++place)
      if ((HandleAt(base, place) & kFreePlace) == 0) visit(Sound(base, place));
  }

  State GetState() const { return State(guest::ReadU8(base_, sound_ + 0x120)); }
  void SetState(State state) { guest::WriteU8(base_, sound_ + 0x120, uint8_t(state)); }
  bool IsToPlay() const { return (guest::ReadU8(base_, sound_ + 0x122) & 2) != 0; }  // or only to be made ready
  bool IsToPause() const { return (guest::ReadU8(base_, sound_ + 0x123) & 2) != 0; }
  bool HasVoice() const { return guest::ReadU32(base_, sound_ + 0x118) != kNoVoice; }
  // How often the library has looked for a free voice for it in vain.
  int VoiceSearches() const { return guest::ReadS32(base_, sound_ + 0x124); }
  void SetVoiceSearches(int searches) { guest::WriteU32(base_, sound_ + 0x124, uint32_t(searches)); }
  uint32_t LengthMs() const { return guest::ReadU32(base_, sound_ + 0x12C); }  // 0: not known

 private:
  // The list of handles, a place for each sound. A free place's handle has the top bit set.
  static constexpr uint32_t kList = COD3_ADDR(0x8290C99C, 0x82A8982C);
  static constexpr uint32_t kPlaceBytes = 0x1C, kPlaces = 0x20, kPlaceMask = 0x24;  // in the list; pointer to it at 0
  static constexpr uint32_t kPlaceHandle = 8;
  static constexpr uint32_t kFreePlace = 0x80000000;

  static constexpr uint32_t kSounds = COD3_ADDR(0x8290C9C8, 0x82A89858);  // pointer
  static constexpr uint32_t kSoundBytes = 0x148;
  static constexpr uint32_t kNoVoice = 0xFFFFFFFF;

  Sound(uint8_t* base, uint32_t place)
      : base_(base), sound_(guest::ReadU32(base, kSounds) + place * kSoundBytes) {}

  static uint32_t HandleAt(uint8_t* base, uint32_t place) {
    const uint32_t first_place = guest::ReadU32(base, kList);
    return guest::ReadU32(base, first_place + place * guest::ReadU32(base, kList + kPlaceBytes) + kPlaceHandle);
  }

  uint8_t* base_;
  uint32_t sound_;
};

// FMOD's own functions for a channel.
class Channel {
 public:
  Channel(PPCContext& ctx, uint8_t* base, uint32_t handle)
      : call_(ctx, base), base_(base), handle_(handle), answer_((call_.PushString("one answer") + 3) & ~3u) {}

  // How far its sound has played.
  std::optional<uint32_t> PositionMs() {
    if (uint32_t(call_.Invoke(kGetPosition, {handle_, answer_, kMilliseconds})) != 0) return std::nullopt;
    return guest::ReadU32(base_, answer_);
  }

  // A stream reads and decodes what comes next before this returns.
  bool SetPositionMs(uint32_t position_ms) {
    if (uint32_t(call_.Invoke(kFindChannel, {handle_, answer_})) != 0) return false;
    const uint32_t channel = guest::ReadU32(base_, answer_);
    return uint32_t(call_.Invoke(kSetPosition, {channel, position_ms, kMilliseconds})) == 0;
  }

 private:
  static constexpr uint32_t kGetPosition = COD3_ADDR(0x82379700, 0x82348D88);  // (handle, u32* position, unit)
  static constexpr uint32_t kFindChannel = COD3_ADDR(0x8238A4C0, 0x82359BE0);  // (handle, channel** found)
  static constexpr uint32_t kSetPosition = COD3_ADDR(0x8238D8A0, 0x8235CFC0);  // (channel, position, unit)
  static constexpr uint32_t kMilliseconds = 1;

  guest::Call call_;
  uint8_t* base_;
  uint32_t handle_, answer_;
};

}  // namespace cod3::sounds
