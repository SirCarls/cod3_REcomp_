// cod3 - [native-fmod-mix] comparing the mixer's native versions (fmod_mix.h) with the game's own code.

#pragma once

#include <cstdint>

#include <rex/ppc.h>

#include "game/fmod_mix.h"
#include "game/native_check.h"

namespace cod3::fmod_mix {

// The game's own code for a function.
void RunGameCode(Kernel k, PPCContext& ctx, uint8_t* base);

// One call laid out on the scratch block: made up at random, or copied from a call in play. Then both versions run on
// it, the native one into a copy of what the call writes.
class MixComparison {
 public:
  MixComparison(PPCContext& caller, uint8_t* base, uint32_t scratch)
      : caller_(caller), base_(base), scratch_(scratch) {}

  // False when the call is too large for the block.
  bool MakeUp(Kernel k, native::Random& random);
  bool Copy(const KernelCall& call);
  bool Copy(const RampCall& call);
  bool Copy(const SetupCall& call);
  bool Copy(const ConnectionCall& call);

  native::Comparison Run(Kernel k, bool flush_on);

 private:
  uint8_t* At(uint32_t address) const { return native::Host(base_, address); }
  uint32_t ConnectionAddress() const;
  uint32_t ArrayAddress(uint32_t field, uint32_t row) const;  // field: kTargets, kLevels or kSteps

  // Where the samples go: the same place within 16 bytes as in the call, since the vector code depends on it.
  bool Place(uint32_t in_bytes, uint32_t out_bytes, uint32_t in_alignment, uint32_t out_alignment);
  void PlaceConnection();
  void CopySamples(uint32_t in, uint32_t in_bytes, uint32_t out, uint32_t out_bytes);
  void CopyConnection(uint32_t connection);
  void CopyArray(uint32_t field, uint32_t row, uint32_t address, uint32_t count);

  void MakeUpSamples(uint32_t in_bytes, uint32_t out_bytes, native::Random& random);
  void MakeUpArrays(native::Random& random);
  bool MakeUpKernel(Kernel k, native::Random& random);
  bool MakeUpRamp(native::Random& random);
  bool MakeUpSetup(native::Random& random);
  bool MakeUpConnection(native::Random& random);

  void SetArguments(Kernel k, PPCContext& game) const;
  native::Comparison RunKernel(Kernel k, bool flush_on);
  native::Comparison RunRamp(bool flush_on);
  native::Comparison RunSetup(bool flush_on);
  native::Comparison RunConnection(bool flush_on);

  PPCContext& caller_;
  uint8_t* base_;
  uint32_t scratch_;

  // The call's arguments; the gains and the connection have fixed places on the block.
  uint32_t in_ = 0, out_ = 0, frames_ = 0;
  int32_t outputs_ = 0, inputs_ = 0;
  double left_gain_ = 0, right_gain_ = 0;
};

}  // namespace cod3::fmod_mix
