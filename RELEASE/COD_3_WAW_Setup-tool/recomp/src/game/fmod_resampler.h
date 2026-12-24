// cod3 - [native-resampler] FMOD's linear resampler as native code.
//
// FMOD Ex's software mixer changes the pitch and rate of every playing sound with one function, sub_823BA518
// (cod3mp sub_82389BA0):
//
//   resample(out r3, frames r4, source r5, format r6, &position r7, &speed r8, channels r9)
//
// Each output sample lies on the line between a source frame and the next one. The position is fixed point: the high
// word is the source frame, the low word how far it is on the way to the next. The speed is added to it after each
// output frame.
//
// The console's compiler made 13 versions of that loop, by format and channel count, and they don't all round the
// same way: which product is rounded first changes from channel to channel, and some versions do most of their frames
// on the vector unit. fmod_resampler.cpp says what each does. Compute repeats it, operation by operation, and rounds as
// the translated code does (translated_math.h).
//
// As in fmod_mix.h, Prepare decides before anything is written whether the native version is provably the same: the
// speed in FMOD's range, a format and channel count it knows, every address aligned and in ordinary guest memory,
// nothing written over anything read, no NaN or infinity in a float source. All other calls go to the game's code.

#pragma once

#include <cstdint>

#include <rex/ppc.h>

#include "game/program.h"

namespace cod3::fmod_resampler {

enum Version : int {
  kMono8 = 0, kStereo8, kMany8,
  kMono16, kStereo16, kMany16,
  kMono24, kMany24,
  kMono32, kMany32,
  kMonoFloat, kStereoFloat, kManyFloat,
  kVersionCount
};

enum Format : int32_t { kPcm8 = 1, kPcm16, kPcm24, kPcm32, kFloat };

enum Why : int {
  kOk = 0,
  kSpeed,     // outside FMOD's range: the game's code logs it and writes silence
  kShape,     // a format, channel count or number of frames the native code doesn't take
  kAlign,     // the output not aligned as the native code needs it
  kMemory,    // an address that isn't ordinary guest memory, or that passes the end of it
  kOverlaps,  // what the call writes lies over what it reads
  kSpecial,   // a NaN or an infinity in a float source
  kWhyCount
};

constexpr int32_t kMaxFrames = 65536;
constexpr int32_t kMaxChannels = 32;

// FMOD's limits for the speed's high word, both signed words.
constexpr uint32_t kSlowestAddress = COD3_ADDR(0x829AFBDC, 0x82B2BD04);
constexpr uint32_t kFastestAddress = COD3_ADDR(0x825CC054, 0x825D1564);

struct ResampleCall {
  uint32_t out = 0, source = 0, position_address = 0, speed_address = 0;
  int32_t frames = 0, format = 0, channels = 0;
  Version version = kMono8;
  uint32_t sample_bytes = 0, frame_bytes = 0;    // of the source
  uint32_t out_bytes = 0;
  uint64_t position = 0, speed = 0;
  uint64_t position_end = 0;
  uint32_t lowest_frame = 0, highest_frame = 0;  // of the source; the frame after each is read too
  double fraction_scale = 0, sample_scale = 0;   // the game's constants
  uint32_t one_bits = 0, half_bits = 0;

  // What it reads of the source; 64-bit, so nothing wraps.
  uint64_t ReadBegin() const { return uint64_t(source) + uint64_t(lowest_frame) * frame_bytes; }
  uint64_t ReadEnd() const { return uint64_t(source) + (uint64_t(highest_frame) + 2) * frame_bytes; }
};

// The version for a format and a number of channels.
Version VersionFor(int32_t format, int32_t channels);
uint32_t SampleBytes(int32_t format);

Why Prepare(uint8_t* base, const PPCContext& ctx, ResampleCall* call);

// read is where the source frames the call reads begin (ReadBegin). The caller stores the end position.
void Compute(rex::ppc::FPSCRRegister& state, const ResampleCall& call, const uint8_t* read, uint8_t* out);

}  // namespace cod3::fmod_resampler
