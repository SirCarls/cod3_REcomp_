// overhead - which network or game issue icon floats above a player's head, for whom, and how strongly.
// [acct2-decomp] 2026-11-29, owner: "there's also icons that'll float above the head when a network or game issue
// comes up. Please add and flush out their logic along side these." The design is docs/MOVEMENT_PROFILES.md 13.
//
// Plain logic, like movesync.h: no game address, no drawing. The adapter feeds each player's signals once a frame
// (from its own position updates, msnet's link statistics, movesync's agreement and checks, and the player's own
// status message), asks Show() for each player a local view could draw, and draws the icon at the head (the game's
// IGOHeadIcons place) with the alpha and scale it gets.
//
// Rules that keep it honest and safe:
//  - Network icons come only from what this machine measured itself (gaps, round trips, loss). A player can't
//    hide their own lag icon, and can't put one over anyone else.
//  - What a player says about their own machine (frame rate, away, loading) is shown as theirs, rate limited, and
//    never hides a network icon.
//  - An icon over an enemy shows only when this view could already see that enemy's head (the adapter's line of
//    sight test, as the game's own enemy names). Never through walls: otherwise it would be a wallhack.
//  - The movement checker's suspicion is never shown to players. Only a host's view may show it, only when the host
//    turned that on, and never while a network icon explains odd movement.
//  - Every icon has an on threshold, a lower off threshold and a shortest time on, so nothing flickers at 120
//    updates a second.

#pragma once

#include <cstdint>

namespace movesync {
namespace overhead {

// Highest priority first: one icon per player, the most important one.
enum class Icon : uint8_t {
  kNone = 0,
  kConnectionLost,  // nothing from the player's machine for kLostMs: they may be gone
  kLagging,         // their updates arrive late or in bursts: positions can jump
  kOutOfSync,       // their machine disagrees with the host about who moves how (Agreement's odd peer)
  kPacketLoss,      // many of their messages lost
  kHighPing,        // a long round trip to their machine
  kLoading,         // they say their game is loading or stalled
  kAway,            // they say their game window lost focus or a menu is open
  kLowFrameRate,    // they say their game runs under 20 fps
  kSafeMovement,    // their machine fell back to the game's own movement (stock) for this round
  kOldVersion,      // their build can't run the match's movement profiles (shown for a few seconds at spawn)
  kSuspicious,      // the host's view only, when turned on: the movement checker's score passed its mark
  kCount
};
const char* Name(Icon icon);  // a short stable name for logs and the adapter's icon table

// What the player's own machine says about itself (msnet's status message): untrusted, informational.
struct SelfStatus {
  uint8_t fps_band = 0;  // 0 unknown, 1 under 20 fps, 2 20 to 40, 3 40 and up
  bool away = false;
  bool loading = false;
};

// One player's signals, as this machine sees them, every frame.
struct Signals {
  bool present = false;            // in the match (a slot with an owner)
  bool local = false;              // one of this machine's own players (never an overhead icon)
  bool alive = false;
  int32_t last_update_ms = 0;      // when this machine last got the player's position update
  bool any_update = false;         // one has arrived since the player spawned
  int32_t update_interval_ms = 0;  // the interval the owner sends at (8 at 120 Hz, 250 on the console); 0 unknown
  int32_t last_heard_ms = 0;       // anything from the owner's machine (msnet)
  bool heard = false;
  float rtt_ms = -1.0f;            // msnet's round trip to the owner's machine; < 0 unknown
  float loss = -1.0f;              // msnet's loss fraction over its window; < 0 unknown
  float jitter_ms = 0.0f;          // msnet's arrival jitter
  bool odd = false;                // Agreement::OddPeers has the owner's machine
  bool safe_movement = false;      // the owner's machine moves its players stock this round
  bool old_version = false;        // the owner's machine is stock-only (protocol or build)
  int32_t spawned_ms = 0;          // the player's last spawn this machine saw
  float suspicion = 0.0f;          // MotionChecker::Score()
  SelfStatus self;                 // the owner's own report
  bool self_known = false;
  int32_t self_at_ms = 0;          // when the report came
};

// Who is looking.
struct Viewer {
  bool same_team = false;          // the player is on the viewer's team (free-for-all: false)
  bool line_of_sight = false;      // the adapter's trace from the view's eye to the player's head is clear
  bool teammates_through_walls = false;  // the game draws teammates' names through walls in this mode
  float distance = 0.0f;           // units from the view to the head
  bool host_view = false;          // this machine is the match's host
  bool show_suspicion = false;     // the host turned the checker's icon on (off by default)
  uint8_t mode = 2;                // the viewer's setting: 0 off, 1 teammates only, 2 everyone
};

struct Shown {
  Icon icon = Icon::kNone;
  float alpha = 0.0f;  // 0 to 1, faded in and out
  float scale = 1.0f;  // 0.5 to 1 by distance
  bool pulse = false;  // kConnectionLost and kLagging blink (the adapter's choice of how)
};

// This machine's own connection, for a screen-corner icon (never over the local player's head).
struct LocalSignals {
  bool in_match = false;
  bool is_host = false;
  int32_t last_heard_host_ms = 0;
  bool heard_host = false;
  bool safe_movement = false;  // Agreement::Failed() on this machine
};
enum class LocalIcon : uint8_t { kNone = 0, kConnectionInterrupted, kSafeMovement };

class Board {
 public:
  static constexpr int kSlots = 64;
  // Thresholds (ms, units): on / off pairs, and how long an icon stays at least.
  static constexpr int32_t kLostMs = 3000;          // nothing heard: kConnectionLost on
  static constexpr int32_t kLagGapMinMs = 400;      // an update gap this long (or 4 intervals) is lag
  static constexpr float kLagJitterOn = 150.0f, kLagJitterOff = 80.0f;
  static constexpr int32_t kLagClearMs = 1500;      // clean this long: kLagging off
  static constexpr float kLossOn = 0.12f, kLossOff = 0.08f;  // well above normal loss; off well above its noise
  static constexpr float kPingOn = 250.0f, kPingOff = 200.0f;
  static constexpr int32_t kSelfStaleMs = 5000;     // a self report older than this counts no more
  static constexpr int32_t kSelfSpacingMs = 500;    // self reports change an icon at most this often
  static constexpr int32_t kLowFpsHoldMs = 2000;    // under 20 fps this long before the icon
  static constexpr int32_t kOldVersionShowMs = 5000;  // after each spawn
  static constexpr int32_t kMinOnMs = 1000;         // an icon, once on, stays at least this long
  static constexpr int32_t kFadeInMs = 150, kFadeOutMs = 300;
  static constexpr float kEnemyMaxDistance = 2500.0f;
  static constexpr float kSuspicionMark = 5.0f;     // MotionChecker::kSuspicious

  // Once a frame per player slot; a slot with !present is cleared.
  void Update(int slot, const Signals& s, int32_t now_ms);
  // What a view draws over this player now (kNone with alpha 0 when nothing).
  Shown Show(int slot, const Viewer& v, int32_t now_ms) const;
  // The icon the player has now, before the viewer's rules (logs, the scoreboard, tests).
  Icon Current(int slot) const;
  bool Active(int slot, Icon icon) const;
  static LocalIcon Local(const LocalSignals& s, int32_t now_ms);

 private:
  struct State {
    bool present = false;
    bool alive = false;
    bool on[static_cast<int>(Icon::kCount)] = {};
    int32_t since[static_cast<int>(Icon::kCount)] = {};
    int32_t lag_clear_from = 0;
    bool lag_clean = false;
    int32_t low_fps_from = 0;
    bool low_fps_pending = false;
    SelfStatus self_used;      // the self report as applied (spaced by kSelfSpacingMs)
    int32_t self_used_at = 0;
    bool self_any = false;
    Icon top = Icon::kNone;    // the icon shown, kept kMinOnMs
    int32_t top_since = 0;
    Icon fading = Icon::kNone; // the one fading out
    int32_t fade_from = 0;
    bool suspicious = false;
  };
  void Set(State& st, Icon icon, bool on, int32_t now_ms);
  State slots_[kSlots];
};

}  // namespace overhead
}  // namespace movesync
