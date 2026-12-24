// cod3 and cod3mp - a tracer is drawn only once its flight has started.
//
// CG_SpawnTracer (campaign 0x82436400, cod3mp 0x8244F728) makes a tracer whose flight starts 30 ms later
// ("trTime = cg.time + 30"). The game's trajectory function (BG_EvaluateTrajectory) does not stop at the start: before
// it, it runs the straight path backwards. At the console's 30 frames a second the picture after the shot comes 33 ms
// later, when the flight has started. A picture drawn sooner, above about 33 frames a second, showed the tracer far
// behind where it starts. The player's own tracer starts at the eye, so there it crossed the camera and filled much of
// the screen with a white band for one picture (seen in Laison). So no tracer is drawn before its start.
// The console does draw a tracer made while the game thinks in that same picture, 30 ms early: a short streak behind
// the shooter, which for the player's own shot is behind the camera. That streak is left out too.
#pragma once

#include <cstdint>

namespace cod3 {

// Says whether a tracer's flight has started at the moment it is drawn.
class TracerStart {
 public:
  // For the game's draw of one tracer, at the game's time. tracer: what the draw is given (its r3; campaign 0x8243AAB8,
  // hooked in tracer_native.cpp; cod3mp 0x82454140, hooked in split_screen/tracer_views.cpp).
  static bool Started(uint8_t* base, uint32_t tracer);
  // For a draw at another moment (tracer_native.cpp's own). at_ms: that moment; start_ms: the tracer's trTime.
  static bool Started(double at_ms, int32_t start_ms);

 private:
  static constexpr uint32_t kFlightStart = 0x14;  // ms of game time: the tracer's trajectory (+0x10), its second word
};

}  // namespace cod3
