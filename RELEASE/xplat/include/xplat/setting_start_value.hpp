// xplat/setting_start_value.hpp - another start value for one of a game's own settings. [nglvk-oop] 2026-12-22
//
// The Call of Duty engine registers each of its settings ("r_effectLimit") once, with a name and a start value, and goes
// back to that start value at every level's start. A port that wants another value changes it there, so that nothing has
// to be set again later. Used by World at War (recomp_waw/src/waw_effect_limit.cpp) and Black Ops
// (recomp_bo1/src/bo1_effect_limit.cpp).

#pragma once

#include <cstdint>

namespace xplat {

// What one yes/no setting starts with; every other setting keeps the game's own start value.
class SettingStartValue {
 public:
  // `name_address`: where the setting's name stands in the game's memory.
  constexpr SettingStartValue(uint32_t name_address, bool on) : name_address_(name_address), on_(on) {}

  // `registered_name`: the address of the name that the game is registering; `games_own`: the game's own start value.
  constexpr uint64_t StartValue(uint32_t registered_name, uint64_t games_own) const {
    return registered_name == name_address_ ? uint64_t(on_) : games_own;
  }

 private:
  uint32_t name_address_;
  bool on_;
};

}  // namespace xplat
