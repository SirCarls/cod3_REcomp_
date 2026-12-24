// cod3 - [native-fmod-mix] fmod_mix_check.h's code.

#include "game/fmod_mix_check.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <rex/hook.h>

REX_EXTERN(__imp__sub_823BD5D8);
REX_EXTERN(__imp__sub_823BD6C0);
REX_EXTERN(__imp__sub_823BD7C0);
REX_EXTERN(__imp__sub_823BD998);
REX_EXTERN(__imp__sub_823AF9E0);
REX_EXTERN(__imp__sub_823AFB68);
REX_EXTERN(__imp__sub_823B07C8);

namespace cod3::fmod_mix {
namespace {

using native::BitsOf;
using native::Comparison;
using native::LoadWord;
using native::Random;
using native::StoreWord;

// Where things lie on the scratch block.
constexpr uint32_t kInAt = 64;
constexpr uint32_t kOutAt = 96 * 1024;
constexpr uint32_t kGainsAt = 192 * 1024;       // what r6, r7 and r8 point at, 16 bytes each
constexpr uint32_t kConnectionAt = 200 * 1024;
constexpr uint32_t kArraysAt = 204 * 1024;      // the connection's targets, levels and steps, 18 rows
constexpr uint32_t kArrayBytes = 256;
constexpr uint32_t kMostBytes = 60 * 1024;      // of input, and of output
constexpr uint32_t kConnectionBytes = 200;

// A volume: mostly an everyday one, sometimes any float.
uint32_t AnyLevel(Random& random) {
  return random.OneIn(4) ? random.FloatBits() : BitsOf(float(random.Below(200001)) / 100000.0f);
}

// What a frame adds to a volume: mostly little, sometimes any float.
uint32_t AnyStep(Random& random) {
  return random.OneIn(4) ? random.FloatBits() : BitsOf(float(int32_t(random.Below(2001)) - 1000) / 64000.0f);
}

// A gain as a register holds it: a float's value, any double, or one too small for a float.
double AnyRegisterGain(Random& random) {
  switch (random.Below(6)) {
    case 0: return double(float(random.Below(200001)) / 100000.0f);
    case 1: return (double(random.Next() >> 11) / double(1ull << 53) - 0.5) * 8.0;
    case 2: return 3.0e-39 * double(1 + random.Below(100));
    case 3: return 1.0e-310 * double(1 + random.Below(100));
    case 4: return 0.0;
    default: return double(native::FloatFromBits(random.FloatBits()));
  }
}

uint32_t AnyFrames(Random& random, Kernel k) {
  const uint32_t group = 1u << kGroupShift[k];
  switch (random.Below(4)) {
    case 0: return random.Below(2 * group + 1);
    case 1: return group * (1 + random.Below(8)) + random.Below(2) * (group - 1);
    default: return random.Below(1100);
  }
}

std::string Described(std::string difference, const std::string& call) {
  return difference.empty() ? difference : difference + "; " + call;
}

// What a call leaves besides memory: the flush mode, and 0 as the result of the functions that have one.
std::string EndDifference(const PPCContext& game, const rex::ppc::FPSCRRegister& native_state, bool has_result) {
  if (has_result && game.r3.u32 != 0) return "the result";
  return native::FlushDifference(game.fpscr, native_state);
}

}  // namespace

void RunGameCode(Kernel k, PPCContext& ctx, uint8_t* base) {
  switch (k) {
    case kMonoStereo: __imp__sub_823BD5D8(ctx, base); break;
    case kStereoStereo: __imp__sub_823BD6C0(ctx, base); break;
    case kMonoSix: __imp__sub_823BD7C0(ctx, base); break;
    case kSixSix: __imp__sub_823BD998(ctx, base); break;
    case kRamp: __imp__sub_823AF9E0(ctx, base); break;
    case kRampSetup: __imp__sub_823AFB68(ctx, base); break;
    default: __imp__sub_823B07C8(ctx, base); break;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Laying a call out
// ---------------------------------------------------------------------------------------------------------------------

uint32_t MixComparison::ConnectionAddress() const { return scratch_ + kConnectionAt; }

uint32_t MixComparison::ArrayAddress(uint32_t field, uint32_t row) const {
  // The connection's three pointer tables follow each other, and so do the arrays here.
  return scratch_ + kArraysAt + kArrayBytes * ((field - kTargets) / 4 + row);
}

bool MixComparison::Place(uint32_t in_bytes, uint32_t out_bytes, uint32_t in_alignment, uint32_t out_alignment) {
  if (in_bytes > kMostBytes || out_bytes > kMostBytes) return false;
  in_ = scratch_ + kInAt + in_alignment;
  out_ = scratch_ + kOutAt + out_alignment;
  native::NativeOutput::FillMargins(At(out_), out_bytes);
  return true;
}

void MixComparison::PlaceConnection() {
  uint8_t* connection = At(ConnectionAddress());
  for (uint32_t i = 0; i < kConnectionBytes; ++i) connection[i] = uint8_t(0x5A ^ i);
  std::memset(At(scratch_ + kArraysAt), 0, 3 * kRows * kArrayBytes);
  for (uint32_t field : {kTargets, kLevels, kSteps}) {
    for (uint32_t row = 0; row < uint32_t(kRows); ++row) {
      StoreWord(connection + field + 4 * row, ArrayAddress(field, row));
    }
  }
}

void MixComparison::CopySamples(uint32_t in, uint32_t in_bytes, uint32_t out, uint32_t out_bytes) {
  std::memcpy(At(in_), At(in), in_bytes);
  std::memcpy(At(out_), At(out), out_bytes);
}

// Everything but the pointers to its arrays, which lead to the block.
void MixComparison::CopyConnection(uint32_t connection) {
  PlaceConnection();
  uint8_t* copy = At(ConnectionAddress());
  const uint8_t* original = At(connection);
  std::memcpy(copy + kOutputs, original + kOutputs, kTargets - kOutputs);
  std::memcpy(copy + kFramesLeft, original + kFramesLeft, kVolume + 4 - kFramesLeft);
}

void MixComparison::CopyArray(uint32_t field, uint32_t row, uint32_t address, uint32_t count) {
  std::memcpy(At(ArrayAddress(field, row)), At(address), 4 * count);
}

bool MixComparison::Copy(const KernelCall& call) {
  if (!Place(call.in_bytes, call.out_bytes, call.in & 15, call.out & 15)) return false;
  CopySamples(call.in, call.in_bytes, call.out, call.out_bytes);
  for (uint32_t i = 0; i < 12; ++i) StoreWord(At(scratch_ + kGainsAt + 4 * i), call.gain_bits[i]);
  frames_ = call.frames;
  left_gain_ = call.left_gain;
  right_gain_ = call.right_gain;
  return true;
}

bool MixComparison::Copy(const RampCall& call) {
  const uint32_t in_bytes = 4 * call.inputs * call.frames, out_bytes = 4 * call.outputs * call.frames;
  if (!Place(in_bytes, out_bytes, call.in & 15, call.out & 15)) return false;
  CopySamples(call.in, in_bytes, call.out, out_bytes);
  CopyConnection(call.connection);
  for (uint32_t row = 0; row < call.outputs && call.frames > 0; ++row) {
    CopyArray(kLevels, row, call.levels[row], call.inputs);
    CopyArray(kSteps, row, call.steps[row], call.inputs);
  }
  frames_ = call.frames;
  outputs_ = int32_t(call.outputs);
  inputs_ = int32_t(call.inputs);
  return true;
}

bool MixComparison::Copy(const SetupCall& call) {
  CopyConnection(call.connection);
  for (int32_t row = 0; row < call.outputs; ++row) {
    CopyArray(kTargets, uint32_t(row), call.targets[row], call.row);
    CopyArray(kLevels, uint32_t(row), call.levels[row], call.row);
    CopyArray(kSteps, uint32_t(row), call.steps[row], call.row);
  }
  return true;
}

bool MixComparison::Copy(const ConnectionCall& call) {
  const uint32_t in_bytes = 4 * uint32_t(call.inputs) * call.frames;
  if (!Place(in_bytes, call.out_bytes, call.in & 15, call.out & 15)) return false;
  CopySamples(call.in, in_bytes, call.out, call.out_bytes);
  CopyConnection(call.connection);
  if (call.path != kPathNone) {
    for (uint32_t row = 0; row < uint32_t(kRows); ++row) {
      if (call.rows[row] != 0) CopyArray(kLevels, row, call.rows[row], LevelsRead(call, row));
      else StoreWord(At(ConnectionAddress() + kLevels + 4 * row), 0);
    }
    for (uint32_t i = 0; i < call.targets_read; ++i) {
      const uint32_t targets = LoadWord(At(call.connection + kTargets + 4 * (i / 6)));
      StoreWord(At(ArrayAddress(kTargets, i / 6) + 4 * (i % 6)), LoadWord(At(targets + 4 * (i % 6))));
    }
  }
  frames_ = call.frames;
  outputs_ = call.outputs;
  inputs_ = call.inputs;
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Making a call up
// ---------------------------------------------------------------------------------------------------------------------

void MixComparison::MakeUpSamples(uint32_t in_bytes, uint32_t out_bytes, Random& random) {
  for (uint32_t i = 0; i < in_bytes; i += 4) StoreWord(At(in_ + i), random.FloatBits());
  for (uint32_t i = 0; i < out_bytes; i += 4) StoreWord(At(out_ + i), random.FloatBits());
}

void MixComparison::MakeUpArrays(Random& random) {
  PlaceConnection();
  for (uint32_t i = 0; i < kRows * kArrayBytes; i += 4) {
    StoreWord(At(ArrayAddress(kTargets, 0) + i), AnyLevel(random));
    StoreWord(At(ArrayAddress(kLevels, 0) + i), AnyLevel(random));
    StoreWord(At(ArrayAddress(kSteps, 0) + i), AnyStep(random));
  }
  StoreWord(At(ConnectionAddress() + kFramesLeft), uint32_t(random.Next()));
  StoreWord(At(ConnectionAddress() + kVolume), AnyLevel(random));
}

bool MixComparison::MakeUp(Kernel k, Random& random) {
  switch (k) {
    case kRamp: return MakeUpRamp(random);
    case kRampSetup: return MakeUpSetup(random);
    case kConnection: return MakeUpConnection(random);
    default: return MakeUpKernel(k, random);
  }
}

bool MixComparison::MakeUpKernel(Kernel k, Random& random) {
  frames_ = AnyFrames(random, k);
  const uint32_t in_bytes = 4 * frames_ * kInChannels[k], out_bytes = 4 * frames_ * kOutChannels[k];
  // Groups need 16-byte alignment, single frames don't.
  const bool any_alignment = (frames_ >> kGroupShift[k]) == 0 && random.OneIn(2);
  if (!Place(in_bytes, out_bytes, any_alignment ? 4 * random.Below(4) : 0, any_alignment ? 4 * random.Below(4) : 0)) {
    return false;
  }
  MakeUpSamples(in_bytes, out_bytes, random);
  for (uint32_t i = 0; i < 48; i += 4) StoreWord(At(scratch_ + kGainsAt + i), AnyLevel(random));
  left_gain_ = AnyRegisterGain(random);
  right_gain_ = AnyRegisterGain(random);
  return true;
}

bool MixComparison::MakeUpRamp(Random& random) {
  constexpr int32_t kInputCounts[] = {1, 2, 3, 4, 5, 6, 6, 6, 7, 8, 13, 32};
  outputs_ = 1 + int32_t(random.Below(6));
  inputs_ = kInputCounts[random.Below(12)];
  frames_ = std::min(random.OneIn(4) ? random.Below(4) : random.Below(300),
                     kMostBytes / (8 * uint32_t(std::max(inputs_, outputs_))));
  const uint32_t in_bytes = 4 * uint32_t(inputs_) * frames_, out_bytes = 4 * uint32_t(outputs_) * frames_;
  if (!Place(in_bytes, out_bytes, 0, 0)) return false;
  MakeUpSamples(in_bytes, out_bytes, random);
  MakeUpArrays(random);
  return true;
}

bool MixComparison::MakeUpSetup(Random& random) {
  constexpr uint32_t kInputCounts[] = {6, 6, 6, 1, 2, 8};
  MakeUpArrays(random);
  StoreWord(At(ConnectionAddress() + kOutputs), random.Below(8));  // 0 returns at once, 7 is one too many
  StoreWord(At(ConnectionAddress() + kInputs), kInputCounts[random.Below(6)]);
  if (random.OneIn(4)) {  // levels already at their targets: no steps
    std::memcpy(At(ArrayAddress(kTargets, 0)), At(ArrayAddress(kLevels, 0)), kRows * kArrayBytes);
    StoreWord(At(ConnectionAddress() + kVolume), BitsOf(1.0f));
  }
  return true;
}

bool MixComparison::MakeUpConnection(Random& random) {
  constexpr struct {
    int32_t outputs, inputs;
  } kShapes[] = {{2, 1}, {2, 2}, {2, 2}, {6, 1}, {6, 2}, {6, 2}, {6, 6}, {6, 6},
                 {6, 6}, {1, 1}, {2, 6}, {6, 3}, {4, 2}, {0, 2}, {2, 0}};
  const auto& shape = kShapes[random.Below(15)];
  outputs_ = shape.outputs;
  inputs_ = shape.inputs;
  MakeUpArrays(random);
  const uint32_t connection = ConnectionAddress();
  StoreWord(At(connection + kFramesLeft), 0);
  const auto for_each_level = [](auto set) {
    for (uint32_t row = 0; row < 6; ++row) {
      for (uint32_t column = 0; column < 6; ++column) set(row, column);
    }
  };
  if (random.OneIn(2)) {  // no cross levels
    for_each_level([&](uint32_t row, uint32_t column) {
      if (row != column) StoreWord(At(ArrayAddress(kLevels, row) + 4 * column), 0);
    });
  }
  if (random.OneIn(8)) StoreWord(At(connection + kLevels + 4 * (2 + random.Below(4))), 0);  // a missing row
  const uint32_t volume = random.Below(10);
  if (volume < 4) {
    StoreWord(At(connection + kVolume), BitsOf(1.0f));
    if (!random.OneIn(3)) {  // each channel into its own, or all but one
      for_each_level([&](uint32_t row, uint32_t column) {
        StoreWord(At(ArrayAddress(kTargets, row) + 4 * column), BitsOf(row == column ? 1.0f : 0.0f));
      });
      if (random.OneIn(4)) StoreWord(At(ArrayAddress(kTargets, random.Below(6)) + 4 * random.Below(6)), BitsOf(0.5f));
    }
  } else if (volume == 4) {
    StoreWord(At(connection + kVolume), random.OneIn(2) ? 0x80000000u : 0u);
  }
  frames_ = std::min(random.OneIn(5) ? random.Below(6) : random.Below(300),
                     kMostBytes / (8 * uint32_t(std::max({1, inputs_, outputs_}))));
  const bool aligned = random.OneIn(2);  // the vector kernels then get their groups
  const uint32_t in_bytes = 4 * uint32_t(inputs_) * frames_, out_bytes = 4 * uint32_t(outputs_) * frames_;
  if (!Place(in_bytes, out_bytes, aligned ? 0 : 4 * random.Below(4), aligned ? 0 : 4 * random.Below(4))) return false;
  MakeUpSamples(in_bytes, out_bytes, random);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Running both versions
// ---------------------------------------------------------------------------------------------------------------------

void MixComparison::SetArguments(Kernel k, PPCContext& game) const {
  game.r1.u32 = (caller_.r1.u32 - 0x1000) & ~0xFu;
  if (k <= kSixSix) {
    game.r3.u64 = in_;
    game.r4.u64 = out_;
    game.r5.u64 = frames_;
    game.r6.u64 = scratch_ + kGainsAt;
    game.r7.u64 = scratch_ + kGainsAt + 16;
    game.r8.u64 = scratch_ + kGainsAt + 32;
    game.f1.f64 = left_gain_;
    game.f2.f64 = right_gain_;
    return;
  }
  game.r3.u64 = ConnectionAddress();
  if (k == kRampSetup) return;
  game.r4.u64 = out_;
  game.r5.u64 = in_;
  game.r6.s64 = outputs_;
  game.r7.s64 = inputs_;
  game.r8.u64 = frames_;
}

Comparison MixComparison::Run(Kernel k, bool flush_on) {
  switch (k) {
    case kRamp: return RunRamp(flush_on);
    case kRampSetup: return RunSetup(flush_on);
    case kConnection: return RunConnection(flush_on);
    default: return RunKernel(k, flush_on);
  }
}

Comparison MixComparison::RunKernel(Kernel k, bool flush_on) {
  rex::CallFrame frame(caller_);
  PPCContext& game = frame.ctx;
  SetArguments(k, game);
  KernelCall call;
  if (PrepareKernel(base_, game, k, &call) != kOk) return {};
  native::NativeOutput output(At(out_), call.out_bytes);
  rex::ppc::FPSCRRegister state = caller_.fpscr;
  native::SetFlush(state, flush_on);
  ComputeKernel(state, call, At(in_), output.data(), output.data());
  native::SetFlush(game.fpscr, flush_on);
  RunGameCode(k, game, base_);

  std::string difference = output.Difference();
  if (difference.empty()) difference = EndDifference(game, state, false);
  return {true, Described(difference, std::to_string(frames_) + " frames")};
}

Comparison MixComparison::RunRamp(bool flush_on) {
  rex::CallFrame frame(caller_);
  PPCContext& game = frame.ctx;
  SetArguments(kRamp, game);
  RampCall call;
  if (PrepareRamp(base_, game, &call) != kOk) return {};
  native::NativeOutput output(At(out_), 4 * call.outputs * call.frames);
  const uint8_t* game_levels = At(ArrayAddress(kLevels, 0));
  std::vector<uint8_t> native_levels(game_levels, game_levels + kRows * kArrayBytes);
  const uint8_t* frames_left = At(ConnectionAddress() + kFramesLeft);
  const uint32_t native_left = LoadWord(frames_left) - call.frames;
  uint8_t* levels[kRows];
  const uint8_t* steps[kRows];
  for (uint32_t row = 0; row < uint32_t(kRows); ++row) {
    levels[row] = native_levels.data() + kArrayBytes * row;
    steps[row] = At(ArrayAddress(kSteps, row));
  }
  rex::ppc::FPSCRRegister state = caller_.fpscr;
  native::SetFlush(state, flush_on);
  ComputeRamp(state, call, At(in_), output.data(), levels, steps);
  native::SetFlush(game.fpscr, flush_on);
  RunGameCode(kRamp, game, base_);

  std::string difference = output.Difference();
  if (difference.empty()) {
    difference = native::FirstDifference("the levels", game_levels, native_levels.data(), kRows * kArrayBytes);
  }
  if (difference.empty() && LoadWord(frames_left) != native_left) difference = "the frames left";
  if (difference.empty()) difference = EndDifference(game, state, true);
  return {true, Described(difference, std::to_string(outputs_) + " out, " + std::to_string(inputs_) + " in, " +
                                          std::to_string(frames_) + " frames")};
}

Comparison MixComparison::RunSetup(bool flush_on) {
  rex::CallFrame frame(caller_);
  PPCContext& game = frame.ctx;
  SetArguments(kRampSetup, game);
  SetupCall call;
  if (PrepareSetup(base_, game, &call) != kOk) return {};
  const uint8_t* game_steps = At(ArrayAddress(kSteps, 0));
  std::vector<uint8_t> native_steps(game_steps, game_steps + kRows * kArrayBytes);
  const uint8_t *targets[kRows], *levels[kRows];
  uint8_t* steps[kRows];
  for (uint32_t row = 0; row < uint32_t(kRows); ++row) {
    targets[row] = At(ArrayAddress(kTargets, row));
    levels[row] = At(ArrayAddress(kLevels, row));
    steps[row] = native_steps.data() + kArrayBytes * row;
  }
  const uint8_t* frames_left = At(ConnectionAddress() + kFramesLeft);
  const uint32_t left_before = LoadWord(frames_left);
  rex::ppc::FPSCRRegister state = caller_.fpscr;
  native::SetFlush(state, flush_on);
  const uint32_t native_left = ComputeSetup(state, call, targets, levels, steps) ? kChangeFrames : left_before;
  native::SetFlush(game.fpscr, flush_on);
  RunGameCode(kRampSetup, game, base_);

  std::string difference = native::FirstDifference("the steps", game_steps, native_steps.data(), kRows * kArrayBytes);
  if (difference.empty() && LoadWord(frames_left) != native_left) difference = "the frames left";
  if (difference.empty()) difference = EndDifference(game, state, true);
  return {true, Described(difference, std::to_string(call.outputs) + " rows of " + std::to_string(call.row))};
}

Comparison MixComparison::RunConnection(bool flush_on) {
  rex::CallFrame frame(caller_);
  PPCContext& game = frame.ctx;
  SetArguments(kConnection, game);
  ConnectionCall call;
  if (PrepareConnection(base_, game, &call) != kOk) return {};
  native::NativeOutput output(At(out_), call.out_bytes);
  const uint8_t* rows[kRows];
  for (uint32_t row = 0; row < uint32_t(kRows); ++row) rows[row] = At(call.rows[row]);
  rex::ppc::FPSCRRegister state = caller_.fpscr;
  native::SetFlush(state, flush_on);
  ComputeConnection(state, call, At(in_), output.data(), rows);
  native::SetFlush(game.fpscr, flush_on);
  RunGameCode(kConnection, game, base_);

  std::string difference = output.Difference();
  if (difference.empty()) difference = EndDifference(game, state, true);
  return {true, Described(difference, std::string(kPathName[call.path]) + ", " + std::to_string(outputs_) + " out, " +
                                          std::to_string(inputs_) + " in, " + std::to_string(frames_) + " frames")};
}

}  // namespace cod3::fmod_mix
