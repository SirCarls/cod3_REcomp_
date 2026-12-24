// cod3 - [native-fmod-mix] FMOD's mix while a sound's volume or pan changes, and what sets such a change up
// (fmod_mix.h).
//
//   sub_823AF9E0 (cod3mp sub_8237F068): the mix; every level moves a little with each frame
//   sub_823AFB68 (cod3mp sub_8237F1F0): the set-up, run on the game's thread when a sound's levels are set
//
// Both work one value at a time with the flush off from their first float load.

#include <initializer_list>

#include "game/fmod_mix.h"

namespace cod3::fmod_mix {
namespace {

using native::Host;
using native::LoadFloat;
using native::LoadWord;
using native::Range;
using native::StoreFloat;
using translated::AddSingle;
using translated::MultiplyAddSingle;
using translated::MultiplySingle;
using translated::MultiplySubtractSingle;

constexpr uint32_t kStepScaleAddress = COD3_ADDR(0x8204D178, 0x820857AC);
constexpr uint32_t kThresholdAddress = COD3_ADDR(0x820164B0, 0x820161A0);

Range Words(uint64_t address, uint64_t count) { return Range{address, address + 4 * count}; }

double Magnitude(double value) { return __builtin_fabs(value); }  // fabs: only the sign bit changes

}  // namespace

Why PrepareRamp(uint8_t* base, const PPCContext& ctx, RampCall* call) {
  call->connection = ctx.r3.u32;
  call->out = ctx.r4.u32;
  call->in = ctx.r5.u32;
  call->frames = ctx.r8.u32;
  const int32_t outputs = ctx.r6.s32, inputs = ctx.r7.s32;
  if (call->frames > kMaxFrames || outputs < 1 || outputs > kRows || inputs < 1 || inputs > kMaxInputs) return kShape;
  call->outputs = uint32_t(outputs);
  call->inputs = uint32_t(inputs);
  if (((call->connection | call->out | call->in) & 3) != 0) return kAlign;
  const Range left = Words(uint64_t(call->connection) + kFramesLeft, 1);
  if (!Plain(base, left)) return kMemory;
  if (call->frames == 0) return kOk;  // the console code only writes the count back

  const Range pointers = Words(uint64_t(call->connection) + kLevels, 2 * kRows);
  const Range zero = Words(kZeroAddress, 1);
  const Range in = Words(call->in, uint64_t(call->inputs) * call->frames);
  const Range out = Words(call->out, uint64_t(call->outputs) * call->frames);
  for (const Range& range : {pointers, zero, in, out}) {
    if (!Plain(base, range)) return kMemory;
  }
  Range levels[kRows], steps[kRows];
  for (uint32_t row = 0; row < call->outputs; ++row) {
    call->levels[row] = LoadWord(Host(base, call->connection + kLevels + 4 * row));
    call->steps[row] = LoadWord(Host(base, call->connection + kSteps + 4 * row));
    if (((call->levels[row] | call->steps[row]) & 3) != 0) return kAlign;
    levels[row] = Words(call->levels[row], call->inputs);
    steps[row] = Words(call->steps[row], call->inputs);
    if (!Plain(base, levels[row]) || !Plain(base, steps[row])) return kMemory;
  }
  // What it writes, the output, the levels and the count, lies over nothing else it reads or writes.
  for (const Range& read : {in, pointers, zero, left}) {
    if (Overlap(out, read)) return kOverlaps;
    for (const Range& row : levels) {
      if (Overlap(row, read)) return kOverlaps;
    }
  }
  for (uint32_t row = 0; row < call->outputs; ++row) {
    if (Overlap(out, levels[row]) || Overlap(out, steps[row])) return kOverlaps;
    for (uint32_t other = 0; other < call->outputs; ++other) {
      if (Overlap(levels[row], steps[other])) return kOverlaps;
      if (other != row && Overlap(levels[row], levels[other])) return kOverlaps;
    }
  }
  call->zero_bits = LoadWord(Host(base, kZeroAddress));
  if (native::NanOrInfinity(call->zero_bits) ||
      native::AnyNanOrInfinity(Host(base, call->in), call->inputs * call->frames) ||
      native::AnyNanOrInfinity(Host(base, call->out), call->outputs * call->frames)) {
    return kSpecial;
  }
  for (uint32_t row = 0; row < call->outputs; ++row) {
    if (native::AnyNanOrInfinity(Host(base, call->levels[row]), call->inputs) ||
        native::AnyNanOrInfinity(Host(base, call->steps[row]), call->inputs)) {
      return kSpecial;
    }
  }
  return kOk;
}

void ComputeRamp(rex::ppc::FPSCRRegister& state, const RampCall& call, const uint8_t* in, uint8_t* out,
                 uint8_t* const* levels, const uint8_t* const* steps) {
  if (call.frames == 0) return;  // no float is touched, so the flush isn't either
  state.disableFlushMode();
  const double zero = Here(double(native::FloatFromBits(call.zero_bits)));
  for (uint32_t frame = 0; frame < call.frames; ++frame) {
    const uint8_t* samples = in + 4 * call.inputs * frame;
    for (uint32_t row = 0; row < call.outputs; ++row) {
      double sum = zero;
      for (uint32_t i = 0; i < call.inputs; ++i) {
        const double level = LoadFloat(levels[row] + 4 * i);
        StoreFloat(levels[row] + 4 * i, AddSingle(LoadFloat(steps[row] + 4 * i), level));
        sum = MultiplyAddSingle(LoadFloat(samples + 4 * i), level, sum);
      }
      uint8_t* mixed = out + 4 * (call.outputs * frame + row);
      StoreFloat(mixed, AddSingle(LoadFloat(mixed), sum));
    }
  }
}

Why PrepareSetup(uint8_t* base, const PPCContext& ctx, SetupCall* call) {
  call->connection = ctx.r3.u32;
  if ((call->connection & 3) != 0) return kAlign;
  const Range counts = Words(uint64_t(call->connection) + kOutputs, 2);
  const Range zero = Words(kZeroAddress, 1);
  if (!Plain(base, counts) || !Plain(base, zero)) return kMemory;
  call->outputs = int32_t(LoadWord(Host(base, call->connection + kOutputs)));
  const bool six_inputs = LoadWord(Host(base, call->connection + kInputs)) == 6;
  call->zero_bits = LoadWord(Host(base, kZeroAddress));
  if (call->outputs <= 0) return kOk;  // the console code returns at once
  if (call->outputs > kRows) return kShape;
  call->row = six_inputs ? 6u : uint32_t(call->outputs);
  const Range pointers = Words(uint64_t(call->connection) + kTargets, 3 * kRows);
  const Range left_and_volume = Words(uint64_t(call->connection) + kFramesLeft, 2);
  const Range scale = Words(kStepScaleAddress, 1), threshold = Words(kThresholdAddress, 1);
  for (const Range& range : {pointers, left_and_volume, scale, threshold}) {
    if (!Plain(base, range)) return kMemory;
  }
  Range targets[kRows], levels[kRows], steps[kRows];
  for (int32_t row = 0; row < call->outputs; ++row) {
    call->targets[row] = LoadWord(Host(base, call->connection + kTargets + 4 * row));
    call->levels[row] = LoadWord(Host(base, call->connection + kLevels + 4 * row));
    call->steps[row] = LoadWord(Host(base, call->connection + kSteps + 4 * row));
    if (((call->targets[row] | call->levels[row] | call->steps[row]) & 3) != 0) return kAlign;
    targets[row] = Words(call->targets[row], call->row);
    levels[row] = Words(call->levels[row], call->row);
    steps[row] = Words(call->steps[row], call->row);
    if (!Plain(base, targets[row]) || !Plain(base, levels[row]) || !Plain(base, steps[row])) return kMemory;
  }
  // The steps and the count, which it writes, lie over nothing else it reads or writes.
  for (int32_t row = 0; row < call->outputs; ++row) {
    for (const Range& read : {counts, pointers, left_and_volume, zero, scale, threshold}) {
      if (Overlap(steps[row], read)) return kOverlaps;
    }
    for (int32_t other = 0; other < call->outputs; ++other) {
      if (Overlap(steps[row], targets[other]) || Overlap(steps[row], levels[other])) return kOverlaps;
      if (other != row && Overlap(steps[row], steps[other])) return kOverlaps;
    }
  }
  call->scale_bits = LoadWord(Host(base, kStepScaleAddress));
  call->threshold_bits = LoadWord(Host(base, kThresholdAddress));
  call->volume_bits = LoadWord(Host(base, call->connection + kVolume));
  for (uint32_t bits : {call->zero_bits, call->scale_bits, call->threshold_bits, call->volume_bits}) {
    if (native::NanOrInfinity(bits)) return kSpecial;
  }
  for (int32_t row = 0; row < call->outputs; ++row) {
    if (native::AnyNanOrInfinity(Host(base, call->targets[row]), call->row) ||
        native::AnyNanOrInfinity(Host(base, call->levels[row]), call->row)) {
      return kSpecial;
    }
  }
  return kOk;
}

bool ComputeSetup(rex::ppc::FPSCRRegister& state, const SetupCall& call, const uint8_t* const* targets,
                  const uint8_t* const* levels, uint8_t* const* steps) {
  state.disableFlushMode();
  double total = Here(double(native::FloatFromBits(call.zero_bits)));
  if (call.outputs <= 0) return false;
  const double scale = double(native::FloatFromBits(call.scale_bits));
  const double volume = double(native::FloatFromBits(call.volume_bits));
  for (int32_t row = 0; row < call.outputs; ++row) {
    for (uint32_t i = 0; i < call.row; ++i) {
      const double target = LoadFloat(targets[row] + 4 * i), level = LoadFloat(levels[row] + 4 * i);
      const double distance = MultiplySubtractSingle(target, volume, level);
      const double step = MultiplySingle(distance, scale);
      StoreFloat(steps[row] + 4 * i, step);
      total = AddSingle(Magnitude(step), total);
    }
  }
  return total > double(native::FloatFromBits(call.threshold_bits));
}

}  // namespace cod3::fmod_mix
