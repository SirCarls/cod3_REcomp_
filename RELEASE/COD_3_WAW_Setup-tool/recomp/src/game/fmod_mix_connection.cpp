// cod3 - [native-fmod-mix] FMOD's connection mix, sub_823B07C8 (cod3mp sub_8237FE50), which adds one unit's output to
// the next one's input (fmod_mix.h).
//
// The console code first mixes a volume change that is under way; calls like that go to the game's code, whose parts
// are native by themselves. Then, unless the volume is 0, it loads the levels and picks one of the paths of enum Path.
// The native version takes the same path with the same operations in the same order.

#include <initializer_list>

#include "game/fmod_mix.h"

namespace cod3::fmod_mix {

const char* const kPathName[kPathCount] = {"none",     "1 into 2",      "2 into 2", "2 into 2 full", "1 into 6",
                                           "2 into 6", "2 into 6 full", "6 into 6", "general"};

namespace {

using native::Host;
using native::LoadFloat;
using native::LoadWord;
using native::Range;
using native::StoreFloat;
using translated::AddSingle;
using translated::MultiplyAddSingle;

constexpr uint32_t kOneAddress = COD3_ADDR(0x820014D0, 0x82001570);             // 1.0f
constexpr uint32_t kCrossThresholdAddress = COD3_ADDR(0x8207C880, 0x82016F40);  // a cross level this high counts
constexpr uint32_t kStackUsed = 240 + 256;  // its own stack frame, and what the kernels write below that

Range Words(uint64_t address, uint64_t count) { return Range{address, address + 4 * count}; }

double FloatValue(uint32_t bits) { return double(native::FloatFromBits(bits)); }

// Everything a call reads, to compare with what it writes. A fixed list: this runs for every sound in every mix.
class ReadRanges {
 public:
  void Add(const Range& range) {
    if (count_ < kMost) ranges_[count_++] = range;
    else full_ = true;
  }
  bool Full() const { return full_; }
  bool Touches(const Range& written) const {
    for (int i = 0; i < count_; ++i) {
      if (Overlap(written, ranges_[i])) return true;
    }
    return false;
  }

 private:
  static constexpr int kMost = 64;
  Range ranges_[kMost];
  int count_ = 0;
  bool full_ = false;
};

// Reads a call's arguments one by one, as the console code does, and picks its path.
class ConnectionReader {
 public:
  ConnectionReader(uint8_t* base, ConnectionCall* call) : base_(base), call_(*call) {}

  Why Read(const PPCContext& ctx) {
    call_.connection = ctx.r3.u32;
    call_.out = ctx.r4.u32;
    call_.in = ctx.r5.u32;
    call_.outputs = ctx.r6.s32;
    call_.inputs = ctx.r7.s32;
    call_.frames = ctx.r8.u32;
    if (call_.frames > kMaxFrames || call_.outputs < 0 || call_.outputs > kRows || call_.inputs < 0 ||
        call_.inputs > kMaxInputs) {
      return kShape;
    }
    const uint32_t stack = ctx.r1.u32;
    if (((call_.connection | call_.out | call_.in) & 3) != 0 || (stack & 15) != 0) return kAlign;
    if (stack < kStackUsed) return kMemory;
    const Range fields{uint64_t(call_.connection) + kOutputs, uint64_t(call_.connection) + kVolume + 4};
    if (!Plain(base_, fields)) return kMemory;
    if (Field(kFramesLeft) != 0) return kRamping;
    read_.Add(fields);
    if (call_.frames == 0) return kOk;  // the console code returns before it touches a float

    const uint32_t outputs = uint32_t(call_.outputs), inputs = uint32_t(call_.inputs);
    call_.out_bytes = 4 * outputs * call_.frames;
    const Range in = Words(call_.in, uint64_t(inputs) * call_.frames);
    const Range out{call_.out, uint64_t(call_.out) + call_.out_bytes};
    const Range zero = Words(kZeroAddress, 1);
    if (!Plain(base_, zero) || !Plain(base_, in) || !Plain(base_, out)) return kMemory;
    read_.Add(zero);
    read_.Add(in);
    call_.zero_bits = LoadWord(Host(base_, kZeroAddress));
    const uint32_t volume_bits = Field(kVolume);
    if (native::NanOrInfinity(call_.zero_bits) || native::NanOrInfinity(volume_bits)) return kSpecial;
    call_.volume_read = true;
    if (FloatValue(volume_bits) == FloatValue(call_.zero_bits)) return kOk;  // silent: it reads nothing more

    Why why = ReadLevels();
    if (why == kOk) why = PickPath();
    if (why == kOk) why = SetUpKernel();
    if (why != kOk) return why;

    const Range stack_used{uint64_t(stack) - kStackUsed, stack};
    if (read_.Full()) return kMemory;
    if (read_.Touches(out) || read_.Touches(stack_used) || Overlap(out, stack_used)) return kOverlaps;
    const bool reads_input = !(call_.path == kPathGeneral && outputs == 0);
    if ((reads_input && native::AnyNanOrInfinity(Host(base_, call_.in), inputs * call_.frames)) ||
        native::AnyNanOrInfinity(Host(base_, call_.out), outputs * call_.frames)) {
      return kSpecial;
    }
    return kOk;
  }

 private:
  uint32_t Field(uint32_t offset) const { return LoadWord(Host(base_, call_.connection + offset)); }

  // The levels the console code loads into registers: the first two of each row and the one on the diagonal.
  Why ReadLevels() {
    for (uint32_t row = 0; row < uint32_t(kRows); ++row) {
      const uint32_t address = Field(kLevels + 4 * row);
      call_.rows[row] = address;
      for (uint32_t& bits : call_.level[row]) bits = call_.zero_bits;
      if (address == 0) continue;  // a missing row counts as 0.0
      if ((address & 3) != 0) return kAlign;
      const uint32_t diagonal = row >= 2 ? row : 1;
      const Range levels = Words(address, diagonal + 1);
      if (!Plain(base_, levels)) return kMemory;
      read_.Add(levels);
      for (uint32_t column : {0u, 1u, diagonal}) {
        const uint32_t bits = LoadWord(Host(base_, address + 4 * column));
        if (native::NanOrInfinity(bits)) return kSpecial;
        call_.level[row][column] = bits;
      }
    }
    return kOk;
  }

  Why PickPath() {
    call_.path = kPathGeneral;
    bool cross = false;
    if (call_.outputs == 2 && call_.inputs == 1) {
      call_.path = kPathMonoStereo;
    } else if (call_.outputs == 6 && call_.inputs == 1) {
      call_.path = kPathMonoSix;
    } else if ((call_.outputs == 2 || call_.outputs == 6) && call_.inputs == 2) {
      if (!CrossLevels(&cross)) return kSpecial;
      if (call_.outputs == 2) call_.path = cross ? kPathStereoFull : kPathStereoStereo;
      else call_.path = cross ? kPathStereoSixFull : kPathStereoSix;
    } else if (call_.outputs == 6 && call_.inputs == 6) {
      bool own_channels = false;
      if (!EachIntoItsOwn(&own_channels)) return kMemory;
      if (own_channels) call_.path = kPathSixSix;
    }
    if (call_.path != kPathGeneral || call_.inputs == 0) return kOk;
    for (uint32_t row = 0; row < uint32_t(call_.outputs); ++row) {
      const uint32_t address = call_.rows[row];
      const Range levels = Words(address, uint32_t(call_.inputs));
      // The console code would read through a missing row here.
      if (address == 0 || !Plain(base_, levels)) return kMemory;
      read_.Add(levels);
      if (native::AnyNanOrInfinity(Host(base_, address), uint32_t(call_.inputs))) return kSpecial;
    }
    return kOk;
  }

  // Whether any level from left to right or right to left, or into a channel past the first two, reaches the threshold.
  // False when the threshold can't be read.
  bool CrossLevels(bool* cross) {
    const Range threshold = Words(kCrossThresholdAddress, 1);
    if (!Plain(base_, threshold)) return false;
    read_.Add(threshold);
    const uint32_t bits = LoadWord(Host(base_, kCrossThresholdAddress));
    if (native::NanOrInfinity(bits)) return false;
    for (int32_t row = 0; row < call_.outputs; ++row) {
      for (int32_t column = 0; column < 2; ++column) {
        if (row != column && FloatValue(call_.level[row][column]) >= FloatValue(bits)) *cross = true;
      }
    }
    return true;
  }

  // The console code's test (sub_823AFD30, cod3mp sub_8237F3B8): volume 1 and targets of 1 on the diagonal, 0 off it.
  // It stops at the first that isn't, and so does this. False when a target can't be read.
  bool EachIntoItsOwn(bool* own_channels) {
    const Range one = Words(kOneAddress, 1);
    if (!Plain(base_, one)) return false;
    read_.Add(one);
    const uint32_t one_bits = LoadWord(Host(base_, kOneAddress));
    if (native::NanOrInfinity(one_bits)) return false;
    if (FloatValue(Field(kVolume)) != FloatValue(one_bits)) return true;
    for (uint32_t row = 0; row < 6; ++row) {
      const uint32_t targets = Field(kTargets + 4 * row);
      if ((targets & 3) != 0) return false;
      for (uint32_t column = 0; column < 6; ++column) {
        const Range target = Words(uint64_t(targets) + 4 * column, 1);
        if (!Plain(base_, target)) return false;
        read_.Add(target);
        ++call_.targets_read;
        const uint32_t bits = LoadWord(Host(base_, targets + 4 * column));
        if (native::NanOrInfinity(bits)) return false;
        if (FloatValue(bits) != FloatValue(row == column ? one_bits : call_.zero_bits)) return true;
      }
    }
    *own_channels = true;
    return true;
  }

  // The paths with a vector kernel do single frames until the output is at a 16-byte boundary.
  Why SetUpKernel() {
    KernelCall& kernel = call_.kernel;
    switch (call_.path) {
      case kPathMonoStereo: kernel.kernel = kMonoStereo; break;
      case kPathStereoStereo: kernel.kernel = kStereoStereo; break;
      case kPathMonoSix: kernel.kernel = kMonoSix; break;
      case kPathSixSix: kernel.kernel = kSixSix; break;
      default: return kOk;
    }
    const uint32_t in_step = 4 * kInChannels[kernel.kernel], out_step = 4 * kOutChannels[kernel.kernel];
    kernel.in = call_.in;
    kernel.out = call_.out;
    kernel.frames = call_.frames;
    while ((kernel.out & 15) != 0 && kernel.frames != 0) {
      kernel.out += out_step;
      kernel.in += in_step;
      --kernel.frames;
      ++call_.frames_before;
    }
    SplitFrames(&kernel);
    if (kernel.groups > 0 && ((kernel.in | kernel.out) & 15) != 0) return kAlign;

    // Left and right come from the first two rows, the 6-channel gains from all six (twice: they serve two frames).
    // A mono input uses the first column, the others the diagonal.
    const bool mono = call_.inputs == 1;
    kernel.left_gain = FloatValue(call_.level[0][0]);
    kernel.right_gain = FloatValue(call_.level[1][mono ? 0 : 1]);
    for (uint32_t i = 0; i < 12; ++i) kernel.gain_bits[i] = call_.level[i % 6][mono ? 0 : i % 6];
    return kOk;
  }

  uint8_t* base_;
  ConnectionCall& call_;
  ReadRanges read_;
};

// One frame at a time up to the boundary, then the kernel, all with the kernel's gains.
void MixWithKernel(rex::ppc::FPSCRRegister& state, const ConnectionCall& call, const uint8_t* in, uint8_t* out) {
  KernelCall before = call.kernel;
  before.frames = before.tail = call.frames_before;
  before.groups = 0;
  before.flush_end = false;
  ComputeKernel(state, before, in, out, out);
  in += 4 * kInChannels[call.kernel.kernel] * call.frames_before;
  out += 4 * kOutChannels[call.kernel.kernel] * call.frames_before;
  ComputeKernel(state, call.kernel, in, out, out);
}

void MixGeneral(const ConnectionCall& call, const uint8_t* in, uint8_t* out, const uint8_t* const* rows) {
  const uint32_t outputs = uint32_t(call.outputs), inputs = uint32_t(call.inputs);
  for (uint32_t frame = 0; frame < call.frames; ++frame) {
    for (uint32_t row = 0; row < outputs; ++row) {
      double sum = FloatValue(call.zero_bits);
      for (uint32_t i = 0; i < inputs; ++i) {
        sum = MultiplyAddSingle(LoadFloat(in + 4 * (inputs * frame + i)), LoadFloat(rows[row] + 4 * i), sum);
      }
      uint8_t* mixed = out + 4 * (outputs * frame + row);
      StoreFloat(mixed, AddSingle(LoadFloat(mixed), sum));
    }
  }
}

}  // namespace

uint32_t LevelsRead(const ConnectionCall& call, uint32_t row) {
  const uint32_t in_registers = row >= 2 ? row + 1 : 2;
  const bool whole_row = call.path == kPathGeneral && row < uint32_t(call.outputs);
  return whole_row && uint32_t(call.inputs) > in_registers ? uint32_t(call.inputs) : in_registers;
}

Why PrepareConnection(uint8_t* base, const PPCContext& ctx, ConnectionCall* call) {
  return ConnectionReader(base, call).Read(ctx);
}

void ComputeConnection(rex::ppc::FPSCRRegister& state, const ConnectionCall& call, const uint8_t* in, uint8_t* out,
                       const uint8_t* const* rows) {
  // The console code saves and restores some float registers, so the flush is off at both ends whatever it does.
  state.disableFlushMode();
  const auto level = [&](uint32_t row, uint32_t column) { return FloatValue(call.level[row][column]); };
  switch (call.path) {
    case kPathNone:
      break;
    case kPathMonoStereo:
    case kPathStereoStereo:
    case kPathMonoSix:
    case kPathSixSix:
      MixWithKernel(state, call, in, out);
      break;
    case kPathStereoSix:
      for (uint32_t frame = 0; frame < call.frames; ++frame) {
        AddScaled(out + 24 * frame, LoadFloat(in + 8 * frame), level(0, 0));
        AddScaled(out + 24 * frame + 4, LoadFloat(in + 8 * frame + 4), level(1, 1));
      }
      break;
    case kPathStereoFull:
    case kPathStereoSixFull:
      for (uint32_t frame = 0; frame < call.frames; ++frame) {
        const double left = LoadFloat(in + 8 * frame), right = LoadFloat(in + 8 * frame + 4);
        for (uint32_t channel = 0; channel < uint32_t(call.outputs); ++channel) {
          uint8_t* mixed = out + 4 * (uint32_t(call.outputs) * frame + channel);
          AddScaled(mixed, left, level(channel, 0));
          AddScaled(mixed, right, level(channel, 1));
        }
      }
      break;
    default:
      MixGeneral(call, in, out, rows);
      break;
  }
  state.disableFlushMode();
}

}  // namespace cod3::fmod_mix
