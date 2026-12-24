// cod3 - what the campaign's sprint buttons mean at each press (see sprint_input.h).

#include "game/movement/sprint_input.h"

#include "game/movement/program.h"

namespace cod3::movement {

KeyAction SprintInput::OnSprintDown(int key, int time, bool enabled) {
  if (!enabled) return {};
  return {KeyAction::kPress, key, time};
}

KeyAction SprintInput::OnSprintUp(int key, int time) {
  // Also with sprint switched off meanwhile: the button must never stay down.
  return {KeyAction::kRelease, key, time};
}

KeyAction SprintInput::OnSprintBreathDown(int key, int time, bool enabled, bool aiming) {
  if (aiming) {
    breath_held_ = true;
    breath_key_ = key;
    return {KeyAction::kHoldBreathPress, key, time};
  }
  return OnSprintDown(key, time, enabled);
}

KeyAction SprintInput::OnSprintBreathUp(int key, int time) {
  if (breath_held_ && (key == breath_key_ || key == -1)) {
    breath_held_ = false;
    return {KeyAction::kHoldBreathRelease, key, time};
  }
  return OnSprintUp(key, time);
}

KeyAction SprintInput::OnBinocularsDown(int key, int time, bool enabled, const PlayerView& view, int forwardmove,
                                        bool* handled) {
  *handled = false;
  if (!enabled || key != kKeyPadL3) return {};
  if (view.in_binoculars) return {};  // looking through them: L3 is the game's (steady)
  if (forwardmove < kPadSprintForward) return {};
  *handled = true;
  l3_sprint_ = true;
  return OnSprintDown(key, time, enabled);
}

KeyAction SprintInput::OnBinocularsUp(int key, int time, bool* handled) {
  *handled = false;
  if (!l3_sprint_ || key != kKeyPadL3) return {};
  *handled = true;
  l3_sprint_ = false;
  return OnSprintUp(key, time);
}

}  // namespace cod3::movement
