// inputkit - the mouse's motion from the window to the game, and the PC turn it makes: shared by every game.
//
// [input-port] 2026-11-24, taken out of Call of Duty 3's game/mouse_look.{h,cpp} (claude-9b, owner 2026-10-29 "the
// way you turn with kbm now has some judder"; on by default since 2026-11-02, the owner confirmed it).
//
// MotionQueue: the window thread hands the mouse's counts over in batches, as often as it runs its event loop; the
// game takes them once per command (usercmd) it builds. Taken whole, some frames above the event loop's rate turned
// by nothing and the next by a whole batch: an uneven turn at high frame rates. With `resample` on, each batch is
// spread over the time since the batch before (at most 8 ms) and a take gets the motion up to "now less the longest
// recent gap between batches" (at most 8 ms): every frame turns by its own share. Every count is applied in the end;
// the cost is up to that gap of delay. With it off, a take gets everything that arrived.
// [input-port] 2026-11-24 (owner: "every game needs to be able to function properly regardless of FPS"): the wait was
// the average gap; when the event loop's batches come unevenly (1 to 6 ms apart), a frame reading just before a late
// batch found nothing due and the next found double, so above ~144 fps a steady hand turned unevenly from frame to
// frame (7-59% spread, tests/test_frame_rate.cpp). Waiting for the longest recent gap (forgotten slowly, toward the
// average) keeps every frame's share steady at 20 to 1000 fps (under 9%), for 1-2 ms more delay at most.
//
// Every game uses it the same way: the window's mouse listener calls Add, the game's own read (CoD3's
// CL_AdjustAngles, the IW games' CL_GetMouseMovement, Big Red One's pad poll) calls Take, and Clear when the mouse
// is taken or let go. A game with several local players takes only for the player the mouse drives, and must decide
// that before it takes (CoD3's split screen lost player 1's motion to players 2-4 until 2026-11-24).
//
// Turn: the World at War / Quake III mouse look, for games that turn the view themselves (CoD3, Big Red One):
//     yaw   -= dx * sensitivity * m_yaw
//     pitch += dy * sensitivity * m_pitch    (x -1 when inverted)
// with the sensitivity scaled by (FOV / base FOV) x the zoom sensitivity while zoomed in, and by the game's own
// multipliers (weapon groups, the controller rows). Games whose code has the PC's mouse look (World at War, CoD2,
// CoD4) give it the counts instead and let the game turn.
//
// [rexglue-native thread2 mousehz] 2026-12-01, on top of [waw-decomp/bro1]'s fold (tree46; BRO found the same
// 256-batch drop and SDL's queue filling, proof/MOUSE-HZ.md). Owner: "Just wanna make sure the mouse hz doesn't cause
// ANY problems", "check for up to 16k hz". The windows add one batch per SDL event, so at 8-16 kHz the ring filled
// between two frames below 30-60 fps; BRO's fold hands a full ring's oldest batch to the next Take instead of
// dropping it. On top of that:
//   - exact sums: motion is kept in whole units of 1/256 count (every device reports whole counts, Wayland 1/256ths);
//     a batch's takes are its share rounded to a whole unit and its last take is the rest, so a batch hands out
//     exactly its units; Take turns the units into a float and carries what the float couldn't hold into the next
//     Take. 48,000 counts in are 48,000 out at any polling rate, frame rate or hitch (tests/test_mouse_hz.cpp);
//   - batches by time: an Add within kJoinNs of a young, untouched batch's first Add joins it, so the ring holds about
//     a batch a millisecond at any rate (and rarely folds). SetJoin(false): a batch per Add, as before (A/B);
//   - the gap statistics that set the resampling delay follow time, not the number of Adds, so a 16 kHz mouse and a
//     1 kHz one forget a stall equally fast;
//   - GetStats()/GlobalStats(): what came in, was taken, folded and cleared, in units.
// [rexglue-native thread2 mouse8k] 2026-12-07 (owner: "the mouse needs to be up to 8k"; coordinator: the fold has no
// switch): a full ring always folds. SetFold() and ik_motion_set_fold are gone, and so is the drop that
// SetLegacyForTests used to bring back: nothing in any game called them, and a drop is never a behavior to compare
// against. Folded() and ik_motion_folded (BRO's) stay. The join keeps its A/B: SetJoin(false), or SetLegacyForTests
// (CoD3: cod3_mouse_queue_legacy, from the command line or the environment only).
//
// Thread-safe (one mutex; the counters process-wide are atomics): Add may be called from any thread, e.g. an SDL
// event filter on SDL's raw-input thread (Windows) while the game thread takes. No allocation after construction.

#pragma once

#include <array>
#include <cstdint>
#include <mutex>

namespace inputkit::mouse {

class MotionQueue {
 public:
  // Motion is kept in these units: whole counts are exact, and so are Wayland's 1/256ths.
  static constexpr int64_t kUnitsPerCount = 256;

  // Any thread (the window's, or SDL's input thread from an event filter): counts that arrived at `now_ns` (a
  // monotonic clock, e.g. xplat_monotonic_ns; the same clock as Take's).
  void Add(float dx, float dy, int64_t now_ns, bool resample);
  // Game thread: the motion due by `now_ns` (everything, for batches added with resample off).
  void Take(int64_t now_ns, float* dx, float* dy);
  // Either thread: drop what isn't taken yet.
  void Clear();
  // The batches' typical spacing (an average; 0 before two batches), for logs.
  double BatchIntervalNs() const;
  // [waw-decomp/bro1] 2026-12-01 batches folded whole into the next Take because the ring was full (for logs/tests).
  unsigned long Folded() const;
  // [mousehz] false: every Add is a batch of its own, as before 2026-12-01 (A/B tests only).
  void SetJoin(bool join);

  // [mousehz] What this queue saw, in units. in == taken + cleared + waiting, exactly (dropped is always 0).
  struct Stats {
    uint64_t adds = 0;     // Add calls
    uint64_t batches = 0;  // batches started (Adds that didn't join the newest batch)
    uint64_t full = 0;     // full rings (Folded()): each one's oldest batch folded into the next Take
    uint64_t takes = 0;    // Take calls
    int64_t in_x = 0, in_y = 0;
    int64_t taken_x = 0, taken_y = 0;
    int64_t folded_x = 0, folded_y = 0;    // handed to the next Take whole (part of taken once taken)
    // [mouse8k] Never counted since a full ring always folds; kept so the audit lines that print it (CoD3's
    // cod3_debug_mouse_audit, mouse_loss.py) show the 0 instead of assuming it.
    int64_t dropped_x = 0, dropped_y = 0;
    int64_t cleared_x = 0, cleared_y = 0;  // dropped on purpose by Clear (the mouse taken or let go)
  };
  Stats GetStats() const;

 private:
  struct Batch {
    int64_t start_ns, end_ns;    // the time the motion is spread over
    int64_t first_ns;            // the arrival of its first Add (joining ends kJoinNs later)
    int64_t ux, uy;              // its motion, units
    int64_t taken_ux, taken_uy;  // the units already handed out
    float taken;                 // the share already taken
  };
  static constexpr int64_t kMaxSpanNs = 8'000'000;
  static constexpr int64_t kJoinNs = 1'000'000;          // Adds this close to a batch's first one join it
  static constexpr int64_t kGapTauNs = 20'000'000;       // the average gap follows about this much time
  static constexpr int64_t kLongestTauNs = 100'000'000;  // the longest recent gap is forgotten over about this
  static constexpr size_t kRing = 256;  // never read for a while: the oldest fold into the next Take

  // Called with mutex_ held.
  int64_t ToUnits(float d, double* carry);
  void Count(int64_t Stats::*x, int64_t Stats::*y, int64_t ux, int64_t uy);

  mutable std::mutex mutex_;
  int64_t whole_ux_ = 0, whole_uy_ = 0;   // added with resample off, and folded batches
  double in_carry_x_ = 0.0, in_carry_y_ = 0.0;    // Add's rounding to units (only for finer-than-1/256 input)
  double out_carry_x_ = 0.0, out_carry_y_ = 0.0;  // units Take's float couldn't hold, for the next Take
  std::array<Batch, kRing> ring_{};
  size_t head_ = 0, size_ = 0;  // the oldest batch, and how many
  int64_t last_add_ns_ = 0;
  double batch_interval_ns_ = 0.0;
  double longest_gap_ns_ = 0.0;  // the longest recent time between Adds, slowly forgotten
  unsigned long folded_ = 0;     // [waw-decomp/bro1] 2026-12-01 batches folded on a full ring
  bool join_ = true;  // [mousehz]
  Stats stats_;
};

// [mousehz] Every queue in the process together (for the audit lines of a game whose queue is private).
MotionQueue::Stats GlobalStats();
// [mousehz] Test only (the A/B proof in a game whose queue is private): true makes every queue batch as before
// 2026-12-01 (a batch per Add, the old gap statistics), whatever SetJoin says. A full ring still folds ([mouse8k]).
// Never a shipped setting: a game reaches it only from a test switch given on the command line or in the environment
// (CoD3's cod3_mouse_queue_legacy), never from its menus, F2, the console or its settings file.
void SetLegacyForTests(bool legacy);
bool LegacyForTests();

struct Turn {
  double sensitivity = 5.0;     // World at War's scale (its default 5)
  double m_yaw = 0.022;         // degrees a count at sensitivity 1
  double m_pitch = 0.022;
  double zoom_ratio = 1.0;      // FOV / base FOV now (1: not zoomed in); below 0.999 counts as zoomed
  double zoom_sensitivity = 1.0;  // on top of the ratio while zoomed
  double multiplier = 1.0;      // the game's own: weapon groups, rows ...
  double scale_x = 1.0, scale_y = 1.0;
  bool invert = false;
};

// The view's change for these counts: *yaw_delta to add to yaw, *pitch_delta to add to pitch (degrees).
void TurnFromCounts(const Turn& t, float dx, float dy, float* yaw_delta, float* pitch_delta);

// FOV / base FOV for Turn::zoom_ratio: 1 when either is unknown, else clamped to 0.05 .. 1 (CoD3's SetViewFov).
double ZoomRatio(double fov, double base_fov);

}  // namespace inputkit::mouse
