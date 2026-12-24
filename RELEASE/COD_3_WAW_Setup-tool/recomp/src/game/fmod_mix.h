// cod3 - [native-fmod-mix] what FMOD's channel mixer does, as native code.
//
// FMOD Ex's software mixer adds every playing sound into the mix buffer through the seven functions below. Each has a
// Prepare that reads a call's arguments and says whether the native version takes it, and a Compute with the
// arithmetic. fmod_mix_native.cpp hooks the functions, fmod_mix_check.cpp compares both ways.
//
// Rounding: Compute does the same operations in the same order as the translated console code and rounds each as that
// does (translated_math.h). The vector unit's denormal flush is switched where the console code switches it and left as
// that leaves it.
//
// A native version only runs where it is provably the same. Prepare decides that before anything is written: counts in
// range, every address aligned as the console code needs it and in ordinary guest memory, nothing written over
// anything read or over the part of the stack the console code uses, no NaN or infinity in what is read. All other
// calls go to the game's code.
//
// Both programs: mp/mp_aliases.h points each function at its cod3mp twin, COD3_ADDR gives the constants' addresses.

#pragma once

#include <cstdint>

#include <rex/ppc.h>

#include "game/native_guest_access.h"
#include "game/program.h"
#include "game/translated_math.h"

namespace cod3::fmod_mix {

enum Kernel : int {
  // The vector kernels, out[] += in[] * gain (fmod_mix_kernels.cpp).
  kMonoStereo = 0,
  kStereoStereo,
  kMonoSix,
  kSixSix,
  // The mix while a volume or pan changes, and what sets such a change up (fmod_mix_ramp.cpp).
  kRamp,
  kRampSetup,
  // The connection mix, which calls the others (fmod_mix_connection.cpp).
  kConnection,
  kKernelCount
};

enum Why : int {
  kOk = 0,
  kShape,     // more frames or channels than the native code takes
  kAlign,     // in, out, the gains or the stack not aligned as the game's code needs them
  kMemory,    // an address that isn't ordinary guest memory
  kOverlaps,  // what the call writes lies over what it reads, or over the stack it uses
  kSpecial,   // a NaN or an infinity in what it reads, or a gain larger than a float
  kRamping,   // the connection mix with a volume change under way (that part is native by itself)
  kWhyCount
};

constexpr uint32_t kMaxFrames = 65536;

// ---------------------------------------------------------------------------------------------------------------------
// The vector kernels: in r3, out r4, frames r5; stereo gains f1 and f2, 6-channel gains at r6, r7 and r8
// ---------------------------------------------------------------------------------------------------------------------

constexpr uint32_t kInChannels[] = {1, 2, 1, 6};
constexpr uint32_t kOutChannels[] = {2, 2, 6, 6};
constexpr uint32_t kGroupShift[] = {3, 3, 2, 2};  // a vector group is 8 frames, 4 for the 6-channel kernels

inline bool GainsInMemory(Kernel k) { return k == kMonoSix || k == kSixSix; }

struct KernelCall {
  Kernel kernel = kMonoStereo;
  uint32_t in = 0, out = 0, frames = 0;
  uint32_t groups = 0, tail = 0;  // vector groups, and the frames after them, done one at a time
  uint32_t in_bytes = 0, out_bytes = 0;
  double left_gain = 0, right_gain = 0;  // the stereo kernels', as the registers hold them
  uint32_t gain_bits[12]{};              // the 6-channel kernels', four each from r6, r7 and r8
  bool flush_end = false;                // the flush is left on: the last step was a vector one
};

Why PrepareKernel(uint8_t* base, const PPCContext& ctx, Kernel k, KernelCall* call);

// Fills in what follows from the kernel and the number of frames.
void SplitFrames(KernelCall* call);

// in and old_out are read, new_out is written (it may be old_out).
void ComputeKernel(rex::ppc::FPSCRRegister& state, const KernelCall& call, const uint8_t* in, const uint8_t* old_out,
                   uint8_t* new_out);

// ---------------------------------------------------------------------------------------------------------------------
// A connection between two of FMOD's units: a table of volume levels, one row for each output
// ---------------------------------------------------------------------------------------------------------------------

constexpr int32_t kRows = 6;         // rows a connection has room for
constexpr int32_t kMaxInputs = 32;

// Its fields, as offsets.
constexpr uint32_t kOutputs = 20;    // s32
constexpr uint32_t kInputs = 24;     // s32
constexpr uint32_t kTargets = 28;    // float*[6]: the levels being changed to
constexpr uint32_t kLevels = 52;     // float*[6]: the levels now
constexpr uint32_t kSteps = 76;      // float*[6]: what each frame adds to them
constexpr uint32_t kFramesLeft = 160;  // s32: frames until the change is done
constexpr uint32_t kVolume = 164;    // float

constexpr uint32_t kChangeFrames = 64;  // how long a volume change takes

constexpr uint32_t kZeroAddress = COD3_ADDR(0x820014D4, 0x82001574);  // 0.0f, where the sums start

// ---------------------------------------------------------------------------------------------------------------------
// The mix during a volume change: mix(connection r3, out r4, in r5, outputs r6, inputs r7, frames r8) -> 0
//   For each frame and output: sum += in[i] * level[i], then level[i] += step[i]; out += sum. Then the frames left go
//   down by the frames done.
// ---------------------------------------------------------------------------------------------------------------------

struct RampCall {
  uint32_t connection = 0, out = 0, in = 0, frames = 0, outputs = 0, inputs = 0;
  uint32_t levels[kRows]{}, steps[kRows]{};
  uint32_t zero_bits = 0;
};

Why PrepareRamp(uint8_t* base, const PPCContext& ctx, RampCall* call);

// out and levels are read and written in place. The caller takes the frames off the connection's count afterwards.
void ComputeRamp(rex::ppc::FPSCRRegister& state, const RampCall& call, const uint8_t* in, uint8_t* out,
                 uint8_t* const* levels, const uint8_t* const* steps);

// ---------------------------------------------------------------------------------------------------------------------
// Setting a volume change up: setup(connection r3) -> 0
//   step = (target * volume - level) * a constant; when the steps add up to more than a threshold, the change
//   takes 64 frames.
// ---------------------------------------------------------------------------------------------------------------------

struct SetupCall {
  uint32_t connection = 0;
  int32_t outputs = 0;
  uint32_t row = 0;  // levels in a row: 6 with six inputs, else as many as there are outputs
  uint32_t targets[kRows]{}, levels[kRows]{}, steps[kRows]{};
  uint32_t zero_bits = 0, scale_bits = 0, threshold_bits = 0, volume_bits = 0;
};

Why PrepareSetup(uint8_t* base, const PPCContext& ctx, SetupCall* call);

// Writes the steps; true when the change is to take its 64 frames.
bool ComputeSetup(rex::ppc::FPSCRRegister& state, const SetupCall& call, const uint8_t* const* targets,
                  const uint8_t* const* levels, uint8_t* const* steps);

// ---------------------------------------------------------------------------------------------------------------------
// The connection mix: mix(connection r3, out r4, in r5, outputs r6, inputs r7, frames r8) -> 0
// ---------------------------------------------------------------------------------------------------------------------

enum Path : int {
  kPathNone = 0,       // nothing to mix: no frames, or the volume is 0
  kPathMonoStereo,     // 1 into 2: one frame at a time up to a 16-byte boundary, then the vector kernel
  kPathStereoStereo,   // 2 into 2 without cross levels: the same
  kPathStereoFull,     // 2 into 2 with cross levels: the full sum for each frame
  kPathMonoSix,        // 1 into 6: up to a boundary, then the kernel
  kPathStereoSix,      // 2 into 6 without cross levels: left into 0 and right into 1 only
  kPathStereoSixFull,  // 2 into 6 with cross levels: the full sum for each frame
  kPathSixSix,         // 6 into 6 at volume 1, each channel into its own: up to a boundary, then the kernel
  kPathGeneral,        // anything else: every output the sum of every input times its level
  kPathCount
};
extern const char* const kPathName[kPathCount];

struct ConnectionCall {
  uint32_t connection = 0, out = 0, in = 0, frames = 0;
  int32_t outputs = 0, inputs = 0;
  bool volume_read = false;  // the flush is off from here on
  Path path = kPathNone;
  uint32_t zero_bits = 0;
  uint32_t level[kRows][kRows]{};  // the levels the console code keeps in registers; 0.0 where a row is missing
  uint32_t rows[kRows]{};          // where the rows are; 0 for a missing one
  uint32_t targets_read = 0;       // how many targets the test for "each channel into its own" looked at
  uint32_t out_bytes = 0;
  uint32_t frames_before = 0;      // frames done one at a time before the kernel
  KernelCall kernel;               // the kernel's call
};

// How many levels of a row the console code reads.
uint32_t LevelsRead(const ConnectionCall& call, uint32_t row);

Why PrepareConnection(uint8_t* base, const PPCContext& ctx, ConnectionCall* call);

// rows: where the general path reads the levels.
void ComputeConnection(rex::ppc::FPSCRRegister& state, const ConnectionCall& call, const uint8_t* in, uint8_t* out,
                       const uint8_t* const* rows);

// ---------------------------------------------------------------------------------------------------------------------
// Arithmetic the parts share
// ---------------------------------------------------------------------------------------------------------------------

// A value the compiler must take as changed here, so that nothing computed from it moves above this point (the switch
// of the flush mode before it).
template <class T>
inline T Here(T value) {
#if defined(__GNUC__) || defined(__clang__)
  asm volatile("" : "+m"(value));
#endif
  return value;
}

// *p += in * gain, for one float in guest memory.
inline void AddScaled(uint8_t* p, double in, double gain) {
  native::StoreFloat(p, translated::MultiplyAddSingle(in, gain, native::LoadFloat(p)));
}

}  // namespace cod3::fmod_mix
