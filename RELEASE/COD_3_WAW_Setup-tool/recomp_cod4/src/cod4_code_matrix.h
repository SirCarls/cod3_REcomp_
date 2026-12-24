// Call of Duty 4's matrices among its code constants (the values the game hands to its shaders by number).
// [split-detail] 2026-12-22
//
// From constant 58 on they come in fours: a matrix, its inverse, its transpose, and both. The game makes them that way
// itself (cod4mp 0x82141A98: "number ^ 2" goes through the transpose at 0x821D6BF8). Its matrices are for (p, 1) from
// the left, so a plain one's registers are the matrix's rows, and a transposed one's are its columns: the shaders dot
// those with (p, 1).
#pragma once

#include <cstdint>

namespace cod4 {

class CodeMatrix {
 public:
  static constexpr uint32_t kWorld = 58, kViewProjection = 74, kWorldViewProjection = 78;

  explicit constexpr CodeMatrix(uint32_t code_constant) : number_(code_constant - kWorld) {}

  // One of the two forms that the native renderer reads: the matrix or its transpose, not an inverse.
  constexpr bool Is(uint32_t matrix) const { return (number_ & ~kTransposed) == matrix - kWorld; }

  constexpr bool RegistersAreColumns() const { return (number_ & kTransposed) != 0; }

 private:
  static constexpr uint32_t kTransposed = 2u;

  uint32_t number_;
};

}  // namespace cod4
