// The reflection cubes a level's surfaces lend to those whose material names none.
//
// A surface that names a cube is followed by others that borrow the last one named, so what a surface gets depends on
// those before it in the list. A part of the list made on its own starts from a guess of what came before.
// StartMattered tells afterwards whether something was borrowed from a guess that was wrong.
#pragma once

#include <cstdint>

namespace cod3::ngl_side {

class LentCubes {
 public:
  struct Pair {
    uint32_t level = 0;  // the last environment cube named (the guns' metal)
    uint32_t lens = 0;   // the last reflection cube named (the goggles' glass)
  };

  LentCubes() = default;
  explicit LentCubes(Pair start) : start_(start), now_(start) {}

  void NameLevel(uint32_t cube) {
    now_.level = cube;
    level_named_ = true;
  }
  void NameLens(uint32_t cube) {
    now_.lens = cube;
    lens_named_ = true;
  }
  uint32_t BorrowLevel() {
    level_start_borrowed_ |= !level_named_;
    return now_.level;
  }
  uint32_t BorrowLens() {
    lens_start_borrowed_ |= !lens_named_;
    return now_.lens;
  }

  bool StartMattered(Pair real) const {
    return (level_start_borrowed_ && real.level != start_.level) || (lens_start_borrowed_ && real.lens != start_.lens);
  }
  // What the surfaces after these find, when these came after `before`.
  Pair After(Pair before) const {
    return {level_named_ ? now_.level : before.level, lens_named_ ? now_.lens : before.lens};
  }

 private:
  Pair start_, now_;
  bool level_named_ = false, lens_named_ = false;
  bool level_start_borrowed_ = false, lens_start_borrowed_ = false;
};

}  // namespace cod3::ngl_side
