// cod3 - the console's float arithmetic for hand-written ports of the game's own code.
//
// A port has to give the bits the translated game code gives, and that code calls the SDK's console classes
// (rex/ppc/console_float/). These small classes offer the same operations on the types the ports use, so that no port
// writes its own version of an instruction:
//   ConsoleSingle  scalar single-precision steps on floats (fmadds, fmsubs, fnmsubs)
//   ConsoleVector  vector steps on four lanes (vmaddfp, vnmsubfp) and the dot products (vmsum3fp128, vmsum4fp128)
//   ConsoleLane    the same vector steps on one lane, for ports that work component by component. It reads and writes
//                  denormals as zero itself, so it is right on threads that don't run in the vector flush mode.
//
// Why not std::fma or "multiply, then add": the console rounds a multiply-add once, to single. A double std::fma turned
// into a float rounds twice, and so does a multiply followed by an add; both are off by one step now and then. A C
// library's fma can also differ between systems. Evidence: the Xbox 360's answers, dev/agents/cpu-rounding/FINDINGS.md.
#pragma once

#include <bit>
#include <cstdint>

#include <rex/ppc/intrinsics.h>

namespace cod3 {

class ConsoleSingle {
 public:
  static float MultiplyAdd(float a, float c, float b) {  // fmadds: a * c + b
    return static_cast<float>(rex::ppc::ScalarSingle::MultiplyAdd(double{a}, double{c}, double{b}));
  }
  static float MultiplySubtract(float a, float c, float b) {  // fmsubs: a * c - b
    return static_cast<float>(rex::ppc::ScalarSingle::MultiplySubtract(double{a}, double{c}, double{b}));
  }
  static float NegativeMultiplySubtract(float a, float c, float b) {  // fnmsubs: -(a * c - b)
    return static_cast<float>(rex::ppc::ScalarSingle::NegativeMultiplySubtract(double{a}, double{c}, double{b}));
  }
};

class ConsoleVector {
 public:
  using Lanes = simde__m128;

  static Lanes MultiplyAdd(Lanes a, Lanes c, Lanes b) {  // vmaddfp: a * c + b
    alignas(16) float result[4];
    const Operands operands(a, c, b);
    rex::ppc::VectorMultiplyAdd(result, operands.a, operands.c, operands.b);
    return simde_mm_load_ps(result);
  }
  static Lanes NegativeMultiplySubtract(Lanes a, Lanes c, Lanes b) {  // vnmsubfp: -(a * c - b)
    alignas(16) float result[4];
    const Operands operands(a, c, b);
    rex::ppc::VectorNegativeMultiplySubtract(result, operands.a, operands.c, operands.b);
    return simde_mm_load_ps(result);
  }

  // The dot products on elements in the console's order (x first). On whole registers: rex::ppc::XenonDotProduct.
  static float Dot3(const float a[3], const float b[3]) {  // vmsum3fp128
    return simde_mm_cvtss_f32(rex::ppc::XenonDotProduct::Dot3(simde_mm_set_ps(a[0], a[1], a[2], 0.0f),
                                                              simde_mm_set_ps(b[0], b[1], b[2], 0.0f)));
  }
  static float Dot4(const float a[4], const float b[4]) {  // vmsum4fp128
    return simde_mm_cvtss_f32(rex::ppc::XenonDotProduct::Dot4(simde_mm_set_ps(a[0], a[1], a[2], a[3]),
                                                              simde_mm_set_ps(b[0], b[1], b[2], b[3])));
  }

 private:
  struct Operands {  // as the SDK's functions take them
    Operands(Lanes first, Lanes second, Lanes third) {
      simde_mm_store_ps(a, first);
      simde_mm_store_ps(c, second);
      simde_mm_store_ps(b, third);
    }
    alignas(16) float a[4];
    alignas(16) float c[4];
    alignas(16) float b[4];
  };
};

class ConsoleLane {
 public:
  static float MultiplyAdd(float a, float c, float b) {  // vmaddfp: a * c + b
    return FromBits(rex::ppc::fused_detail::VectorMultiplyAddLane(Bits(a), Bits(c), Bits(b), false));
  }
  static float NegativeMultiplySubtract(float a, float c, float b) {  // vnmsubfp: -(a * c - b)
    return FromBits(rex::ppc::fused_detail::VectorMultiplyAddLane(Bits(a), Bits(c), Bits(b), true));
  }
  static float ReciprocalEstimate(float x) {  // vrefp
    return FromBits(rex::ppc::estimate_detail::ReciprocalEstimateLane(Bits(x)));
  }

 private:
  static uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }
  static float FromBits(uint32_t bits) { return std::bit_cast<float>(bits); }
};

}  // namespace cod3
