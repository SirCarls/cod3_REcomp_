// cod3 - [native-fmod-mix] FMOD's four vector kernels: out[] += in[] * gain (fmod_mix.h).
//
//   sub_823BD5D8 (cod3mp sub_8238CC60): mono into stereo, gains f1 (left) and f2 (right)
//   sub_823BD6C0 (cod3mp sub_8238CD48): stereo into stereo, the same gains
//   sub_823BD7C0 (cod3mp sub_8238CE48): mono into 6 channels, gains at r6, r7 and r8: four floats each, for two frames
//   sub_823BD998 (cod3mp sub_8238D020): 6 channels into 6, gains the same way
//
// Each works through groups of 8 frames (4 for the 6-channel ones) on the vector unit with the denormal flush on, then
// does the rest one frame at a time with fmadds and the flush off. The console code also leaves copies of the gains
// and saved registers below its stack pointer; nothing reads them, so the native version doesn't write them.

#include "game/fmod_mix.h"

#include <cfloat>
#include <cmath>

namespace cod3::fmod_mix {
namespace {

using native::LoadFloat;
using native::LoadWord;
using native::Range;
using translated::MultiplyAddSingle;

// The part of the stack below r1 that each kernel's console code writes.
constexpr uint32_t kStackBelow[] = {16, 32, 64, 256};

// Four big-endian floats in memory order. (The translated code keeps them the other way round; every operation here is
// lane by lane, so only which lanes meet matters.)
struct Lanes {
  alignas(16) float f[4];
};

inline simde__m128i SwapBytes(simde__m128i words) {
  return simde_mm_shuffle_epi8(words, simde_mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12));
}
inline Lanes LoadLanes(const uint8_t* p) {
  Lanes lanes;
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(lanes.f),
                       SwapBytes(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(p))));
  return lanes;
}
inline void StoreLanes(uint8_t* p, const Lanes& lanes) {
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(p),
                        SwapBytes(simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(lanes.f))));
}

// The groups, four outputs at a time (vmaddfp). Output n of the call takes sample n, or sample n / channels of a mono
// input; the gains repeat after 12 outputs.
template <Kernel k>
void MixGroups(const KernelCall& call, const Lanes (&gains)[3], const uint8_t* in, const uint8_t* old_out,
               uint8_t* new_out) {
  constexpr uint32_t kOuts = kOutChannels[k];
  const uint32_t vectors = (call.groups << kGroupShift[k]) * kOuts / 4;
  for (uint32_t v = 0; v < vectors; ++v) {
    Lanes samples;
    if constexpr (kInChannels[k] == 1) {
      for (uint32_t lane = 0; lane < 4; ++lane) {
        samples.f[lane] = native::FloatFromBits(LoadWord(in + 4 * ((4 * v + lane) / kOuts)));
      }
    } else {
      samples = LoadLanes(in + 16 * v);
    }
    Lanes sum = LoadLanes(old_out + 16 * v);
    translated::MultiplyAddVector(sum.f, samples.f, gains[v % 3].f, sum.f);
    StoreLanes(new_out + 16 * v, sum);
  }
}

// The frames after the groups, one output at a time (fmadds).
template <Kernel k>
void MixFrames(const KernelCall& call, const double* gains, const uint8_t* in, const uint8_t* old_out,
               uint8_t* new_out) {
  constexpr uint32_t kIns = kInChannels[k], kOuts = kOutChannels[k];
  for (uint32_t frame = call.groups << kGroupShift[k]; frame < call.frames; ++frame) {
    for (uint32_t channel = 0; channel < kOuts; ++channel) {
      const double sample = LoadFloat(in + 4 * (frame * kIns + (kIns == 1 ? 0 : channel)));
      const uint32_t at = 4 * (frame * kOuts + channel);
      native::StoreFloat(new_out + at, MultiplyAddSingle(sample, gains[channel], LoadFloat(old_out + at)));
    }
  }
}

template <Kernel k>
void Mix(rex::ppc::FPSCRRegister& state, const KernelCall& call, const uint8_t* in, const uint8_t* old_out,
         uint8_t* new_out) {
  state.disableFlushMode();  // the console code first copies its gains as floats, with the flush off
  double gains[kOutChannels[k]];
  Lanes gain_lanes[3];
  if constexpr (kOutChannels[k] == 2) {
    gains[0] = Here(call.left_gain);
    gains[1] = Here(call.right_gain);
    for (Lanes& lanes : gain_lanes) {
      for (int lane = 0; lane < 4; ++lane) lanes.f[lane] = translated::StoreSingle(gains[lane & 1]);
    }
  } else {
    for (int i = 0; i < 12; ++i) gain_lanes[i / 4].f[i % 4] = native::FloatFromBits(call.gain_bits[i]);
    for (int i = 0; i < 6; ++i) gains[i] = Here(double(native::FloatFromBits(call.gain_bits[i])));
  }
  if (call.groups > 0) {
    state.enableFlushMode();
    MixGroups<k>(call, gain_lanes, in, old_out, new_out);
  }
  if (call.tail > 0) {
    state.disableFlushMode();
    MixFrames<k>(call, gains, in, old_out, new_out);
  }
}

}  // namespace

void SplitFrames(KernelCall* call) {
  const Kernel k = call->kernel;
  call->groups = call->frames >> kGroupShift[k];
  call->tail = call->frames & ((1u << kGroupShift[k]) - 1u);
  call->in_bytes = 4u * call->frames * kInChannels[k];
  call->out_bytes = 4u * call->frames * kOutChannels[k];
  call->flush_end = call->groups > 0 && call->tail == 0;
}

Why PrepareKernel(uint8_t* base, const PPCContext& ctx, Kernel k, KernelCall* call) {
  call->kernel = k;
  call->in = ctx.r3.u32;
  call->out = ctx.r4.u32;
  call->frames = ctx.r5.u32;
  if (call->frames > kMaxFrames) return kShape;
  SplitFrames(call);
  const uint32_t stack = ctx.r1.u32;

  // The vector loads and stores drop the low four address bits, and the gains are read back from the stack that way.
  if ((call->in & 3) != 0 || (call->out & 3) != 0) return kAlign;
  if (call->groups > 0 && ((call->in | call->out | stack) & 15) != 0) return kAlign;

  if (stack < kStackBelow[k]) return kMemory;
  const Range in{call->in, uint64_t(call->in) + call->in_bytes};
  const Range out{call->out, uint64_t(call->out) + call->out_bytes};
  const Range below{uint64_t(stack) - kStackBelow[k], stack};
  if (!Plain(base, in) || !Plain(base, out)) return kMemory;
  if (Overlap(out, in) || Overlap(out, below) || Overlap(in, below)) return kOverlaps;

  if (GainsInMemory(k)) {
    const uint32_t pointers[3] = {ctx.r6.u32, ctx.r7.u32, ctx.r8.u32};
    for (int i = 0; i < 3; ++i) {
      if ((pointers[i] & 3) != 0) return kAlign;
      const Range gains{pointers[i], uint64_t(pointers[i]) + 16};
      if (!Plain(base, gains)) return kMemory;
      if (Overlap(gains, out) || Overlap(gains, below)) return kOverlaps;
      for (uint32_t n = 0; n < 4; ++n) call->gain_bits[4 * i + n] = LoadWord(native::Host(base, pointers[i] + 4 * n));
    }
    const int used = call->groups > 0 ? 12 : call->tail > 0 ? 6 : 0;  // single frames only read the first six
    for (int i = 0; i < used; ++i) {
      if (native::NanOrInfinity(call->gain_bits[i])) return kSpecial;
    }
  } else {
    call->left_gain = ctx.f1.f64;
    call->right_gain = ctx.f2.f64;
    const auto float_sized = [](double gain) { return std::fabs(gain) <= double(FLT_MAX); };  // false for a NaN
    if (!float_sized(call->left_gain) || !float_sized(call->right_gain)) return kSpecial;
  }
  if (native::AnyNanOrInfinity(native::Host(base, call->in), call->in_bytes / 4) ||
      native::AnyNanOrInfinity(native::Host(base, call->out), call->out_bytes / 4)) {
    return kSpecial;
  }
  return kOk;
}

void ComputeKernel(rex::ppc::FPSCRRegister& state, const KernelCall& call, const uint8_t* in, const uint8_t* old_out,
                   uint8_t* new_out) {
  switch (call.kernel) {
    case kMonoStereo: Mix<kMonoStereo>(state, call, in, old_out, new_out); break;
    case kStereoStereo: Mix<kStereoStereo>(state, call, in, old_out, new_out); break;
    case kMonoSix: Mix<kMonoSix>(state, call, in, old_out, new_out); break;
    default: Mix<kSixSix>(state, call, in, old_out, new_out); break;
  }
  if (call.flush_end) state.enableFlushMode();
  else state.disableFlushMode();
}

}  // namespace cod3::fmod_mix
