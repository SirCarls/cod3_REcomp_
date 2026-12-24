// cod3 - the translated game code's float steps, for native versions that must give the same bits.
//
// A native version rounds through these functions and nowhere else. They are the SDK's own functions
// (rex/ppc/console_float/), which the translated code calls for the same instructions and which give the console's bits,
// also for results that are not numbers. When the SDK's translation of one of them changes, only this file has to
// follow. The checks that compare a native version with the game's own code (native_check.h) report it if it doesn't.
//
// The scalar steps take and return doubles, as the console's registers hold them.

#pragma once

#include <bit>

#include <rex/ppc/intrinsics.h>

namespace cod3::translated {

inline double AddSingle(double a, double b) { return rex::ppc::ScalarSingle::Add(a, b); }       // fadds
inline double SubtractSingle(double a, double b) { return rex::ppc::ScalarSingle::Subtract(a, b); }  // fsubs
inline double MultiplySingle(double a, double b) { return rex::ppc::ScalarSingle::Multiply(a, b); }  // fmuls

inline double MultiplyAddSingle(double a, double b, double c) {  // fmadds: a * b + c
  return rex::ppc::ScalarSingle::MultiplyAdd(a, b, c);
}
inline double MultiplySubtractSingle(double a, double b, double c) {  // fmsubs: a * b - c
  return rex::ppc::ScalarSingle::MultiplySubtract(a, b, c);
}
inline double NegativeMultiplySubtractSingle(double a, double b, double c) {  // fnmsubs: -(a * b - c)
  return rex::ppc::ScalarSingle::NegativeMultiplySubtract(a, b, c);
}

// stfs: the float the console stores for a register. Digits that don't fit a float are cut off, not rounded.
inline float StoreSingle(double value) { return std::bit_cast<float>(rex::ppc::StoredSingle::Store(value)); }

// vmaddfp, on four floats: result = a * b + c. The result may be one of the inputs.
inline void MultiplyAddVector(float* result, const float* a, const float* b, const float* c) {
  rex::ppc::VectorMultiplyAdd(result, a, b, c);
}

}  // namespace cod3::translated
