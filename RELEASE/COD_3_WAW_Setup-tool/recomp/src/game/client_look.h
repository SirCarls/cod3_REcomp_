// cod3 - the client game looks at the game at least every 100 ms of game time, however long a frame is. Both programs.
//
// What happens in the game is heard and seen only once the client game looks at it, and the game doesn't wait for that:
//  - an entity keeps its last four events (shots, footsteps, sounds);
//  - an entity made for one event (an impact, an explosion, a sound) is gone 200 ms after it;
//  - the server keeps its last 64 messages for a player (sounds, music, hints, objectives).
// On the console one look a frame is enough, because no frame is worth more than 100 ms of game time. Here a long frame
// is worth all of its time (frame_step.cpp) and runs many updates, so one look at its end would miss what came and
// went before the last of them. So the client game also looks between two updates whenever 100 ms would pass without a
// look: it takes the snapshot, handles messages and events, and moves the player's predicted state, as it does at the
// start of every picture. Frames of 100 ms or less are exactly as before.
#pragma once

#include <cstdint>

#include "game/guest.h"

namespace cod3 {

// Lets the client game look at the game between the updates of a long frame, so that no sound or effect is missed.
class ClientLook {
 public:
  static constexpr int kLongestGapMs = 100;  // the console's longest frame

  static ClientLook& Get();

  // For the loop that runs a frame's updates. Game thread only.
  void BeginFrame();
  // After planning an update of `update_ms` that isn't the frame's last: whether the client looks before the next one.
  // Then this update sends its snapshot.
  bool PlanAfter(int update_ms, int next_update_ms);
  bool Planned() const { return planned_; }
  // The two halves of a planned look; the player's own usercmd goes between them. Without one (`player_moved` false)
  // the predicted state stays as it is: the game would copy the snapshot's and drop the damage shown with it.
  void ReceiveSnapshot(PPCContext& ctx, uint8_t* base);
  void Take(PPCContext& ctx, uint8_t* base, bool player_moved);

  // The game's CG_PredictPlayerState, in a look or in a picture.
  void PredictPlayer(PPCContext& ctx, uint8_t* base);

 private:
  void MoveClientClock(uint8_t* base);

  int since_look_ms_ = 0;  // the game time run since the client last looked
  bool planned_ = false;
  bool taking_ = false;    // inside Take
  bool looked_ = false;    // since the last picture; the two moments below are set then
  int32_t last_picture_ms_ = 0;     // on the client game's clock
  int32_t last_prediction_ms_ = 0;
};

}  // namespace cod3
