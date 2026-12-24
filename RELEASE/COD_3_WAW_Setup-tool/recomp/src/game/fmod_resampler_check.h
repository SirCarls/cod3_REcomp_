// cod3 - [native-resampler] comparing the native resampler (fmod_resampler.h) with the game's own code.

#pragma once

#include <cstdint>

#include <rex/ppc.h>

#include "game/fmod_resampler.h"
#include "game/native_check.h"
#include "game/native_guest_access.h"

namespace cod3::fmod_resampler {

// One call laid out on the scratch block: made up at random, or copied from a call in play. Then both versions run on
// it, the native one into a copy of the output.
class ResampleComparison {
 public:
  ResampleComparison(PPCContext& caller, uint8_t* base, uint32_t scratch)
      : caller_(caller), base_(base), scratch_(scratch) {}

  // False when the call is too large for the block, or when FMOD's limits leave no speed to try.
  bool MakeUp(Version version, native::Random& random);
  bool Copy(const ResampleCall& call);

  native::Comparison Run(bool flush_on);

 private:
  uint8_t* At(uint32_t address) const { return native::Host(base_, address); }
  uint32_t PositionAddress() const;
  uint32_t SpeedAddress() const;
  bool Place(uint64_t source_bytes, uint32_t source_alignment, uint32_t out_alignment);
  void SetArguments(PPCContext& game) const;

  PPCContext& caller_;
  uint8_t* base_;
  uint32_t scratch_;

  // The call's arguments; the position and the speed have fixed places on the block.
  uint32_t source_ = 0, out_ = 0;
  int32_t frames_ = 0, format_ = 0, channels_ = 0;
};

}  // namespace cod3::fmod_resampler
