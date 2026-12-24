// cod3 - [native-resampler] fmod_resampler_check.h's code.

#include "game/fmod_resampler_check.h"

#include <algorithm>
#include <cstring>
#include <string>

#include <rex/hook.h>

#include "game/native_guest_access.h"

REX_EXTERN(__imp__sub_823BA518);

namespace cod3::fmod_resampler {
namespace {

using native::Comparison;
using native::LoadDoubleword;
using native::LoadWord;
using native::Random;
using native::StoreDoubleword;
using native::StoreWord;

// Where things lie on the scratch block.
constexpr uint32_t kMostSourceBytes = 128 * 1024;
constexpr uint32_t kOutAt = 132 * 1024;
constexpr uint32_t kMostOutBytes = 64 * 1024;
constexpr uint32_t kPositionAt = 200 * 1024;
constexpr uint32_t kSpeedAt = kPositionAt + 64;

constexpr int32_t kFormat[kVersionCount] = {kPcm8,  kPcm8,  kPcm8,  kPcm16, kPcm16, kPcm16, kPcm24,
                                            kPcm24, kPcm32, kPcm32, kFloat, kFloat, kFloat};

int32_t AnyChannels(Random& random, Version version) {
  constexpr int32_t kManyWide[] = {2, 3, 4, 5, 6, 8};  // with 24 and 32 bits two channels are "many" too
  constexpr int32_t kMany[] = {3, 4, 5, 6, 7, 8};
  switch (version) {
    case kMono8: case kMono16: case kMono24: case kMono32: case kMonoFloat: return 1;
    case kStereo8: case kStereo16: case kStereoFloat: return 2;
    case kMany24: case kMany32: return kManyWide[random.Below(6)];
    default: return kMany[random.Below(6)];
  }
}

// Often 1 or 1/2, else anything between the limits, sometimes very slow.
uint64_t AnySpeed(Random& random, int32_t slowest, int32_t fastest) {
  const uint32_t kind = random.Below(6);
  if (kind < 2) return uint64_t(1) << (32 - kind);
  const int32_t whole = slowest + int32_t(random.Below(uint32_t(fastest - slowest) + 1));
  const uint32_t fraction = uint32_t(random.Next());
  if (whole == 0 && random.OneIn(4)) return fraction & 0xFFFF;
  return uint64_t(uint32_t(whole)) << 32 | fraction;
}

}  // namespace

uint32_t ResampleComparison::PositionAddress() const { return scratch_ + kPositionAt; }
uint32_t ResampleComparison::SpeedAddress() const { return scratch_ + kSpeedAt; }

// The same place within 16 and 32 bytes as in the call, since the vector code depends on it.
bool ResampleComparison::Place(uint64_t source_bytes, uint32_t source_alignment, uint32_t out_alignment) {
  const uint32_t out_bytes = 4 * uint32_t(frames_) * uint32_t(channels_);
  if (source_bytes > kMostSourceBytes || out_bytes > kMostOutBytes) return false;
  source_ = scratch_ + source_alignment;
  out_ = scratch_ + kOutAt + out_alignment;
  native::NativeOutput::FillMargins(At(out_), out_bytes);
  return true;
}

bool ResampleComparison::MakeUp(Version version, Random& random) {
  // Up to two frames a step either way, within FMOD's limits.
  const int32_t slowest = std::max(int32_t(LoadWord(At(kSlowestAddress))), -2);
  const int32_t fastest = std::min(int32_t(LoadWord(At(kFastestAddress))), 2);
  if (fastest < slowest) return false;
  format_ = kFormat[version];
  channels_ = AnyChannels(random, version);
  frames_ = int32_t(1 + random.Below(random.OneIn(5) ? 8 : 300));

  const uint64_t speed = AnySpeed(random, slowest, fastest);
  const bool backwards = int64_t(speed) < 0;
  const uint32_t first = random.Below(64) + (backwards ? 2 * uint32_t(frames_) : 0);
  const uint64_t position = uint64_t(first) << 32 | uint32_t(random.Next());
  const uint64_t highest = (backwards ? position : position + uint64_t(frames_) * speed) >> 32;
  const uint64_t source_bytes = (highest + 2) * SampleBytes(format_) * uint32_t(channels_);
  const bool stereo_vectors = version == kStereo16 || version == kStereoFloat;  // they need 8-byte alignment
  if (!Place(source_bytes, 0, stereo_vectors ? 8 * random.Below(4) : 4 * random.Below(8))) return false;
  for (uint64_t i = 0; i < source_bytes; i += 4) {
    StoreWord(At(source_) + i, format_ == kFloat ? random.FloatBits() : uint32_t(random.Next()));
  }
  StoreDoubleword(At(PositionAddress()), position);
  StoreDoubleword(At(SpeedAddress()), speed);
  return true;
}

bool ResampleComparison::Copy(const ResampleCall& call) {
  frames_ = call.frames;
  format_ = call.format;
  channels_ = call.channels;
  const uint32_t read_begin = uint32_t(call.ReadBegin());
  const uint64_t read_bytes = call.ReadEnd() - call.ReadBegin();
  if (!Place(read_bytes, read_begin & 15, call.out & 31)) return false;
  std::memcpy(At(source_), At(read_begin), read_bytes);
  // Only the frames it reads are copied, so the position counts from the first of them.
  StoreDoubleword(At(PositionAddress()), call.position - (uint64_t(call.lowest_frame) << 32));
  StoreDoubleword(At(SpeedAddress()), call.speed);
  return true;
}

void ResampleComparison::SetArguments(PPCContext& game) const {
  game.r1.u32 = (caller_.r1.u32 - 0x1000) & ~0xFu;
  game.r3.u64 = out_;
  game.r4.s64 = frames_;
  game.r5.u64 = source_;
  game.r6.s64 = format_;
  game.r7.u64 = PositionAddress();
  game.r8.u64 = SpeedAddress();
  game.r9.s64 = channels_;
}

Comparison ResampleComparison::Run(bool flush_on) {
  rex::CallFrame frame(caller_);
  PPCContext& game = frame.ctx;
  SetArguments(game);
  ResampleCall call;
  if (Prepare(base_, game, &call) != kOk) return {};
  native::NativeOutput output(At(out_), call.out_bytes);
  rex::ppc::FPSCRRegister state = caller_.fpscr;
  native::SetFlush(state, flush_on);
  Compute(state, call, At(uint32_t(call.ReadBegin())), output.data());
  native::SetFlush(game.fpscr, flush_on);
  __imp__sub_823BA518(game, base_);

  std::string difference = output.Difference();
  if (difference.empty() && LoadDoubleword(At(PositionAddress())) != call.position_end) difference = "the position";
  if (difference.empty()) difference = native::FlushDifference(game.fpscr, state);
  if (!difference.empty()) {
    difference += "; " + std::to_string(frames_) + " frames, " + std::to_string(channels_) + " channels";
  }
  return {true, difference};
}

}  // namespace cod3::fmod_resampler
