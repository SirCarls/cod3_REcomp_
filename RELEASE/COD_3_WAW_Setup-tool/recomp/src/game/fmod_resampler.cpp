// cod3 - [native-resampler] fmod_resampler.h's code.
//
// What the console's 13 versions of the loop do, read out of the generated code with a symbolic run of each. A blend is
// this * (1 - f) + next * f, where f is how far the position is on the way to the next frame. "This fused" rounds
// next * f first and then this * (1 - f) + that together; "next fused" is the other way round.
//
//   1 channel, 8 and 16 bits and float: this fused up to a 16-byte boundary of the output, then 8 frames at a time on
//     the vector unit, the rest this fused
//   2 channels, 16 bits and float: this fused up to a 32-byte boundary, then 4 frames at a time on the vector unit,
//     the rest next fused
//   2 channels, 8 bits: in groups of 4 frames, left next fused and right this fused, but the fourth frame's right next
//     fused; the frames after the last group next fused
//   1 channel, 24 and 32 bits: this fused
//   more channels, 8 and 16 bits and float: next fused
//   more channels (2 too), 24 and 32 bits: in groups of 4 channels three next fused and one this fused; the channels
//     after the last group this fused
//
// The vector unit's denormal flush is on for the vector frames only, and is left on when a call ends with them.

#include "game/fmod_resampler.h"

#include <algorithm>
#include <initializer_list>

#include "game/native_guest_access.h"
#include "game/translated_math.h"

// The separate roundings are part of what the console code computes.
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma STDC FP_CONTRACT OFF
#endif

namespace cod3::fmod_resampler {

using native::BitsOf;
using native::FloatFromBits;
using native::Host;
using native::LoadDoubleword;
using native::LoadHalf;
using native::LoadWord;
using native::Range;
using translated::MultiplyAddSingle;
using translated::MultiplySingle;
using translated::SubtractSingle;

namespace {

// The game's constants, all floats.
constexpr uint32_t kOneAddress = COD3_ADDR(0x820014D0, 0x82001570);
constexpr uint32_t kHalfAddress = COD3_ADDR(0x820014D8, 0x82001578);
constexpr uint32_t kFractionScaleAddress = COD3_ADDR(0x82018B28, 0x82019FC4);  // 2^-32
constexpr uint32_t kScale8Address = COD3_ADDR(0x8207C868, 0x8208552C);         // 1/128
constexpr uint32_t kScale16Address = COD3_ADDR(0x8207C768, 0x820853F4);        // 1/32768
constexpr uint32_t kScale24Address = COD3_ADDR(0x82017738, 0x82017438);        // 2^-23
constexpr uint32_t kScale32Address = COD3_ADDR(0x82060284, 0x8205ECB4);        // -2^-31: FMOD's sign for 32 bits

// What the vector unit's conversions from integers divide by (vcfux and vcfsx).
constexpr uint32_t kTwoToMinus31 = 0x30000000u;
constexpr uint32_t kTwoToMinus15 = 0x38000000u;
constexpr uint32_t kTwoToMinus7 = 0x3C000000u;

bool StereoOnVectorUnit(Version version) { return version == kStereo16 || version == kStereoFloat; }

uint32_t ScaleAddress(int32_t format) {
  switch (format) {
    case kPcm8: return kScale8Address;
    case kPcm16: return kScale16Address;
    case kPcm24: return kScale24Address;
    default: return kScale32Address;
  }
}

// Which of a blend's products is rounded together with the sum.
enum class Fused { kThis, kNext };

double Blend(Fused fused, double this_sample, double next_sample, double f, double one_minus_f) {
  if (fused == Fused::kThis) return MultiplyAddSingle(this_sample, one_minus_f, MultiplySingle(next_sample, f));
  return MultiplyAddSingle(next_sample, f, MultiplySingle(this_sample, one_minus_f));
}

// A run over one call's frames. Each step writes some frames and moves the position on.
class Resampler {
 public:
  Resampler(rex::ppc::FPSCRRegister& state, const ResampleCall& call, const uint8_t* read, uint8_t* out)
      : state_(state), call_(call), read_(read), out_(out), position_(call.position) {}

  void Run() {
    state_.disableFlushMode();
    switch (call_.version) {
      case kMono8:
      case kMono16:
      case kMonoFloat: RunWithVectors(16, 8, Fused::kThis); break;
      case kStereo16:
      case kStereoFloat: RunWithVectors(32, 4, Fused::kNext); break;
      case kStereo8: RunStereo8(); break;
      case kMono24:
      case kMono32: Frames(call_.frames, [](int32_t) { return Fused::kThis; }); break;
      case kMany24:
      case kMany32: RunManyWide(); break;
      default: Frames(call_.frames, [](int32_t) { return Fused::kNext; }); break;
    }
  }

 private:
  // Up to a boundary of the output one frame at a time, whole groups on the vector unit, then the rest.
  void RunWithVectors(uint32_t boundary, int32_t group, Fused rest) {
    const uint32_t out_frame_bytes = 4 * uint32_t(call_.channels);
    const uint32_t to_boundary = (0u - call_.out) & (boundary - 1);
    Frames(std::min(int32_t(to_boundary / out_frame_bytes), call_.frames), [](int32_t) { return Fused::kThis; });
    const int32_t vector_frames = (call_.frames - done_) / group * group;
    if (vector_frames > 0) {
      state_.enableFlushMode();
      VectorFrames(vector_frames);
    }
    if (done_ == call_.frames) return;
    state_.disableFlushMode();
    Frames(call_.frames - done_, [rest](int32_t) { return rest; });
  }

  void RunStereo8() {
    const int32_t in_groups = call_.frames / 4 * 4;
    while (done_ < call_.frames) {
      const bool right_this = done_ < in_groups && done_ % 4 != 3;
      Frames(1, [right_this](int32_t channel) { return channel == 1 && right_this ? Fused::kThis : Fused::kNext; });
    }
  }

  void RunManyWide() {
    const int32_t in_groups = call_.channels / 4 * 4;
    Frames(call_.frames, [in_groups](int32_t channel) {
      return channel >= in_groups || channel % 4 == 3 ? Fused::kThis : Fused::kNext;
    });
  }

  // count frames one value at a time; order(channel) says which product is fused.
  template <class Order>
  void Frames(int32_t count, Order order) {
    for (const int32_t end = done_ + count; done_ < end; ++done_) {
      const uint8_t* frame = SourceFrame(position_);
      const double f = Fraction(position_), one_minus_f = SubtractSingle(One(), f);
      for (int32_t channel = 0; channel < call_.channels; ++channel) {
        const uint8_t* sample = frame + uint32_t(channel) * call_.sample_bytes;
        Store(Blend(order(channel), Sample(sample), Sample(sample + call_.frame_bytes), f, one_minus_f));
      }
      position_ += call_.speed;
    }
  }

  // count frames on the vector unit, four output values at a time: four frames of one channel, or two of two.
  void VectorFrames(int32_t count) {
    const int32_t channels = call_.channels, frames_each = 4 / channels;
    for (int32_t frame = 0; frame < count; frame += frames_each) {
      uint32_t fraction[4], this_raw[4], next_raw[4];
      for (int32_t lane = 0; lane < 4; ++lane) {
        const uint8_t* sample = SourceFrame(position_) + uint32_t(lane % channels) * call_.sample_bytes;
        fraction[lane] = uint32_t(position_);
        this_raw[lane] = RawSample(sample);
        next_raw[lane] = RawSample(sample + call_.frame_bytes);
        if (lane % channels == channels - 1) position_ += call_.speed;
      }
      StoreBlend(Lanes(fraction), VectorSamples(this_raw), VectorSamples(next_raw));
    }
    done_ += count;
  }

  void StoreBlend(simde__m128i fraction, simde__m128 this_samples, simde__m128 next_samples) {
    const simde__m128 half_f = simde_mm_mul_ps(rex::ppc::simde_mm_cvtepu32_ps_(fraction), Splat(kTwoToMinus31));
    const simde__m128 f = simde_mm_mul_ps(half_f, Splat(call_.half_bits));
    alignas(16) float this_part[4], one_minus_f[4], next_part[4];
    simde_mm_store_ps(this_part, this_samples);
    simde_mm_store_ps(one_minus_f, simde_mm_sub_ps(Splat(call_.one_bits), f));
    simde_mm_store_ps(next_part, simde_mm_mul_ps(next_samples, f));
    alignas(16) float blend[4];
    translated::MultiplyAddVector(blend, this_part, one_minus_f, next_part);
    for (const float value : blend) Store(value);
  }

  const uint8_t* SourceFrame(uint64_t position) const {
    return read_ + uint64_t(uint32_t(position >> 32) - call_.lowest_frame) * call_.frame_bytes;
  }

  double One() const { return double(FloatFromBits(call_.one_bits)); }

  // The position's low word as a float, times 2^-32.
  double Fraction(uint64_t position) const {
    return MultiplySingle(double(float(int64_t(uint32_t(position)))), call_.fraction_scale);
  }

  // A sample as the one-at-a-time code reads it: to a double, rounded to a float, times the format's scale.
  double Sample(const uint8_t* p) const {
    if (call_.format == kFloat) return native::LoadFloat(p);
    return MultiplySingle(double(float(Integer(p))), call_.sample_scale);
  }

  // A sample's integer, or a float's bits.
  int32_t Integer(const uint8_t* p) const {
    switch (call_.format) {
      case kPcm8: return int8_t(p[0]);
      case kPcm16: return int16_t(LoadHalf(p));
      case kPcm24: return int32_t(uint32_t(p[2]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[0]) << 8) >> 8;
      default: return int32_t(LoadWord(p));
    }
  }
  uint32_t RawSample(const uint8_t* p) const { return uint32_t(Integer(p)); }

  // Four samples as the vector code converts them.
  simde__m128 VectorSamples(const uint32_t raw[4]) const {
    if (call_.format == kFloat) return simde_mm_castsi128_ps(Lanes(raw));
    return simde_mm_mul_ps(simde_mm_cvtepi32_ps(Lanes(raw)),
                           Splat(call_.format == kPcm8 ? kTwoToMinus7 : kTwoToMinus15));
  }

  static simde__m128i Lanes(const uint32_t values[4]) {
    return simde_mm_set_epi32(int(values[3]), int(values[2]), int(values[1]), int(values[0]));
  }
  static simde__m128 Splat(uint32_t bits) { return simde_mm_castsi128_ps(simde_mm_set1_epi32(int(bits))); }

  void Store(double value) {
    native::StoreFloat(out_, value);
    out_ += 4;
  }

  rex::ppc::FPSCRRegister& state_;
  const ResampleCall& call_;
  const uint8_t* read_;
  uint8_t* out_;
  uint64_t position_;
  int32_t done_ = 0;  // output frames written
};

bool AllPlain(uint8_t* base, std::initializer_list<uint32_t> words) {
  for (const uint32_t address : words) {
    if (!Plain(base, Range{address, uint64_t(address) + 4})) return false;
  }
  return true;
}

// Steps through the call as the loop does: the source frames it reads and where the position ends.
void FollowPosition(ResampleCall* call) {
  uint32_t lowest = 0xFFFFFFFFu, highest = 0;
  uint64_t position = call->position;
  for (int32_t i = 0; i < call->frames; ++i, position += call->speed) {
    lowest = std::min(lowest, uint32_t(position >> 32));
    highest = std::max(highest, uint32_t(position >> 32));
  }
  call->position_end = position;
  call->lowest_frame = lowest;
  call->highest_frame = highest;
}

}  // namespace

Version VersionFor(int32_t format, int32_t channels) {
  switch (format) {
    case kPcm8: return channels == 1 ? kMono8 : channels == 2 ? kStereo8 : kMany8;
    case kPcm16: return channels == 1 ? kMono16 : channels == 2 ? kStereo16 : kMany16;
    case kPcm24: return channels == 1 ? kMono24 : kMany24;
    case kPcm32: return channels == 1 ? kMono32 : kMany32;
    default: return channels == 1 ? kMonoFloat : channels == 2 ? kStereoFloat : kManyFloat;
  }
}

uint32_t SampleBytes(int32_t format) { return format == kFloat ? 4 : uint32_t(format); }

Why Prepare(uint8_t* base, const PPCContext& ctx, ResampleCall* call) {
  call->out = ctx.r3.u32;
  call->frames = ctx.r4.s32;
  call->source = ctx.r5.u32;
  call->format = ctx.r6.s32;
  call->position_address = ctx.r7.u32;
  call->speed_address = ctx.r8.u32;
  call->channels = ctx.r9.s32;
  const Range position{call->position_address, uint64_t(call->position_address) + 8};
  const Range speed{call->speed_address, uint64_t(call->speed_address) + 8};
  if (!Plain(base, position) || !Plain(base, speed) || !AllPlain(base, {kSlowestAddress, kFastestAddress})) {
    return kMemory;
  }
  const int32_t whole_speed = int32_t(LoadWord(Host(base, call->speed_address)));
  if (whole_speed < int32_t(LoadWord(Host(base, kSlowestAddress))) ||
      whole_speed > int32_t(LoadWord(Host(base, kFastestAddress)))) {
    return kSpeed;
  }
  if (call->format < kPcm8 || call->format > kFloat || call->frames < 1 || call->frames > kMaxFrames ||
      call->channels < 1 || call->channels > kMaxChannels) {
    return kShape;
  }
  call->version = VersionFor(call->format, call->channels);
  call->sample_bytes = SampleBytes(call->format);
  call->frame_bytes = call->sample_bytes * uint32_t(call->channels);
  call->out_bytes = 4 * uint32_t(call->frames) * uint32_t(call->channels);
  if ((call->out & 3) != 0 || (StereoOnVectorUnit(call->version) && (call->out & 7) != 0)) return kAlign;

  const Range out{call->out, uint64_t(call->out) + call->out_bytes};
  if (!Plain(base, out)) return kMemory;
  if (Overlap(out, position) || Overlap(out, speed) || Overlap(position, speed)) return kOverlaps;

  call->position = LoadDoubleword(Host(base, call->position_address));
  call->speed = LoadDoubleword(Host(base, call->speed_address));
  FollowPosition(call);
  const Range read{call->ReadBegin(), call->ReadEnd()};
  if (!Plain(base, read)) return kMemory;
  if (Overlap(out, read) || Overlap(position, read)) return kOverlaps;

  const uint32_t scale = ScaleAddress(call->format);
  if (!AllPlain(base, {kOneAddress, kHalfAddress, kFractionScaleAddress, scale})) return kMemory;
  call->one_bits = LoadWord(Host(base, kOneAddress));
  call->half_bits = LoadWord(Host(base, kHalfAddress));
  call->fraction_scale = native::LoadFloat(Host(base, kFractionScaleAddress));
  call->sample_scale = native::LoadFloat(Host(base, scale));
  if (call->format == kFloat &&
      native::AnyNanOrInfinity(Host(base, uint32_t(read.begin)), uint32_t((read.end - read.begin) / 4))) {
    return kSpecial;
  }
  return kOk;
}

void Compute(rex::ppc::FPSCRRegister& state, const ResampleCall& call, const uint8_t* read, uint8_t* out) {
  Resampler(state, call, read, out).Run();
}

}  // namespace cod3::fmod_resampler
