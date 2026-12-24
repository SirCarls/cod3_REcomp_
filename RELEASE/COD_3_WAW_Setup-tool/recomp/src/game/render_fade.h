// cod3 - render-only fades in real time (part B of helpers/vmalign/VMALIGN.md), header only.
//
// [rexglue-native thread2 vmalign] 2026-12-07 (owner: "All of these need to function without pop-in at any FPS";
// "needs to be better than the console"). The game picks a model's level of detail, a light's strength and place, a
// model's light and a patch's subdivision once per frame or per update, and the picture snaps when it changes. These
// helpers only change what is drawn: they keep a per-view record of the game's last choice and ease the drawn value
// toward it over a fixed real-time span. Nothing here is written back to guest memory, so gameplay, scripts, AI, the
// drawn bit (model +0xC4) and the cull see exactly the game's own values.
//
// Every span is in real milliseconds of the render-instant clock (the native frame's time), never in frames: a fade
// counted in frames lasts 9 x 33.3 = 300 ms at 30 fps and 9 x 6.9 = 62 ms at 144 (VMALIGN.md B.0). With a time
// span T the fade ends between T - d and T + d after it starts, d being the longest frame interval in it.
//
// Pieces (each behind its own setting in ngl_side.cpp, default off, see VMALIGN.md part B):
//   - LodFade: the game's level-of-detail choice for one drawn thing in one view; while it changes, both levels are
//     drawn with complementary dither masks (a pixel shows one of them, never both or neither). Its alpha only grows
//     until the fade ends, so a pixel never flips back; a new choice during a fade restarts it from the level shown.
//   - Ease: a value (a light's strength, a color, a place) eased toward the game's value with the time constant tau:
//     x += (y - x) * (1 - exp(-dt / tau)). After any frames summing to t ms the error left is exp(-t / tau) of the
//     start's (the product of exp(-dt_k / tau)), whatever the frame rate. A jump larger than the cut limit is taken at
//     once (a light switched on, a teleport): easing is for small steps, not for cuts.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace cod3::render_fade {

// Most local views (split screen); every record below is per view.
inline constexpr int kViews = 4;

// The fade between two levels of detail of one drawn thing in one view.
struct LodFade {
  int shown = -1;      // the level drawn fully (the game's choice when no fade runs); -1: not seen yet
  int incoming = -1;   // the level fading in (-1: none)
  double start_ms = 0.0;
  float alpha = 0.0f;  // the incoming level's share of the pixels, 0..1, only growing during one fade

  // The game chose `level` for this frame drawn at native time now_ms; span_ms the fade's length (0: snap, as the
  // game). Returns true while two levels are drawn.
  bool Note(int level, double now_ms, double span_ms) {
    if (shown < 0 || span_ms <= 0.0) {
      shown = level;
      incoming = -1;
      alpha = 0.0f;
      return false;
    }
    if (incoming < 0) {
      if (level == shown) return false;
      incoming = level;  // a new choice: fade it in from 0
      start_ms = now_ms;
      alpha = 0.0f;
    } else if (level != incoming) {
      // The game changed its mind during a fade. Keep what most pixels show as the base and fade the new choice in:
      // if the incoming level already covers half or more, it becomes the base (it is what the eye sees now).
      if (alpha >= 0.5f) shown = incoming;
      if (level == shown) {
        incoming = -1;
        alpha = 0.0f;
        return false;
      }
      incoming = level;
      start_ms = now_ms;
      alpha = 0.0f;
    }
    const double into = (now_ms - start_ms) / span_ms;
    alpha = std::max(alpha, static_cast<float>(std::clamp(into, 0.0, 1.0)));  // never back down within one fade
    if (alpha >= 1.0f) {
      shown = incoming;
      incoming = -1;
      alpha = 0.0f;
      return false;
    }
    return true;
  }
};

// A pixel's dither key, 0..1, fixed per pixel and per thing (so two things fading at once don't share a pattern):
// the incoming level draws the pixel when key < alpha, the shown level when key >= alpha, so each pixel shows exactly
// one of them and the incoming level covers alpha of the pixels on average. (The same rule goes in the fragment
// shader; this is the CPU copy the unit test checks.)
inline float DitherKey(uint32_t x, uint32_t y, uint32_t salt) {
  uint32_t h = x * 0x8DA6B343u ^ y * 0xD8163841u ^ salt * 0xCB1AB31Fu;
  h ^= h >> 16;
  h *= 0x7FEB352Du;
  h ^= h >> 15;
  h *= 0x846CA68Bu;
  h ^= h >> 16;
  return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

// A value eased toward the game's by real time.
struct Ease {
  bool have = false;
  float value = 0.0f;
  double last_ms = 0.0;

  // y: the game's value this frame; tau_ms the time constant (0: snap); cut: a step at least this large is taken at
  // once. Returns the value to draw.
  float Step(float y, double now_ms, float tau_ms, float cut) {
    if (!have || tau_ms <= 0.0f || !std::isfinite(value) || std::fabs(y - value) >= cut) {
      have = true;
      value = y;
      last_ms = now_ms;
      return value;
    }
    const double dt = std::max(0.0, now_ms - last_ms);
    last_ms = now_ms;
    const float keep = static_cast<float>(std::exp(-dt / static_cast<double>(tau_ms)));
    value = y + (value - y) * keep;
    return value;
  }
};

// Three components eased together (a place or a color), one cut test for the whole vector.
struct Ease3 {
  bool have = false;
  float value[3] = {};
  double last_ms = 0.0;

  void Step(const float y[3], double now_ms, float tau_ms, float cut, float out[3]) {
    float d2 = 0.0f;
    for (int k = 0; k < 3; ++k) d2 += (y[k] - value[k]) * (y[k] - value[k]);
    if (!have || tau_ms <= 0.0f || !(d2 < cut * cut)) {
      have = true;
      for (int k = 0; k < 3; ++k) value[k] = y[k];
      last_ms = now_ms;
    } else {
      const double dt = std::max(0.0, now_ms - last_ms);
      last_ms = now_ms;
      const float keep = static_cast<float>(std::exp(-dt / static_cast<double>(tau_ms)));
      for (int k = 0; k < 3; ++k) value[k] = y[k] + (value[k] - y[k]) * keep;
    }
    for (int k = 0; k < 3; ++k) out[k] = value[k];
  }
};

// A tessellation or patch level drawn between two whole levels: the drawn level moves toward the game's at a fixed
// rate (levels per second), so a change of one level takes 1000 / rate ms at any frame rate. The fraction is for a
// geomorph: a new vertex slides from its place on the coarser level's edge to its own place as the fraction goes 0->1.
struct LevelMorph {
  bool have = false;
  float level = 0.0f;
  double last_ms = 0.0;

  float Step(int target, double now_ms, float levels_per_second) {
    if (!have || levels_per_second <= 0.0f) {
      have = true;
      level = static_cast<float>(target);
      last_ms = now_ms;
      return level;
    }
    const double dt = std::max(0.0, now_ms - last_ms);
    last_ms = now_ms;
    const float step = static_cast<float>(dt * 0.001 * levels_per_second);
    const float goal = static_cast<float>(target);
    level = level < goal ? std::min(goal, level + step) : std::max(goal, level - step);
    return level;
  }
};

// =====================================================================================================================
// [rexglue-native thread2 vmalign] 2026-12-07 part B wiring (diffs/vmalign-B-wire.diff): the state ngl_side.cpp keeps
// per view between frames, here so tools/render_fade_test.cpp checks it without the game. Rules kept: every span in
// real milliseconds of the frame's render instant; "the frame before" is only ever a presence test (was the thing in
// the last picture), never a length; nothing allocates once the buffers have grown to the largest frame (Init and the
// vectors' capacity; clear() keeps it); every pass is linear in the frame's draws.

// Several values (a point light's color; a model's light: its ambient, its directional lights, its irradiance rows and
// its grid's colors) drawn as the game's, except for a swap: the game's value going back and forth between two states
// (the lightgrid's keep-3-strongest ranking flipping as the lighting origin bobs, NPCLIGHT section 6; a light's A-B-A).
// No lag and no delay on anything else:
//  - a change (the value moved more than `still`: near_rel x |value| + near_abs; not named "near", a Windows macro)
//    that is not part of a swap is drawn on its frame, exactly the game's value (a light switched on, a muzzle flash, entering shade, a turn, a step to a third value);
//  - a swap is found when the game's value comes back (at least 3/4 of the way) to what it was before its last change
//    within `window_ms` (A-B-A).
//    That first return is drawn as the game's (the B frame was already shown: no delay is possible without a lag);
//  - from then on, for `memory_ms` after the last turn, a change between the swap's two states is a turn: the drawn
//    value keeps where it was and the difference (only the swap's part) fades out with tau. Whatever else the value
//    does meanwhile (a soldier's light drifting as he walks) passes through at once: only the offset is eased;
//  - a change to a third state ends the swap at once (the game's value from that frame).
// Times are real ms (the render instant), never frames. Step returns false when out is exactly y.
struct SwapTiming {
  float tau_ms;      // the turn's fade
  float window_ms;   // A-B-A: back within this after the change
  float memory_ms;   // the swap is remembered this long after its last turn
  float near_rel;    // a move under near_rel x |value| + near_abs is no change
  float near_abs;
};
template <int N>
struct SwapEase {
  // "Back" (a return, or a turn to one of the swap's states): within a quarter of the swap's size, so a value drifting
  // meanwhile (a soldier walking through the grid) still counts
  static constexpr float kBack = 0.25f;
  bool have = false, changed = false, swapping = false;
  float offset[N] = {};  // drawn minus the game's
  float prev[N] = {};    // the game's value the frame before
  float before[N] = {};  // the game's value before its last change
  float state_a[N] = {}, state_b[N] = {};  // the swap's two states, followed as they drift
  double last_ms = 0.0, changed_ms = 0.0, turned_ms = 0.0;

  static float Dist(const float* a, const float* b) {
    float s = 0.0f;
    for (int k = 0; k < N; ++k) s += (a[k] - b[k]) * (a[k] - b[k]);
    return std::sqrt(s);
  }
  static float Norm(const float* a) {
    float s = 0.0f;
    for (int k = 0; k < N; ++k) s += a[k] * a[k];
    return std::sqrt(s);
  }
  void Restart(const float* y, double now_ms) {
    have = true;
    changed = swapping = false;
    for (int k = 0; k < N; ++k) offset[k] = 0.0f, prev[k] = before[k] = state_a[k] = state_b[k] = y[k];
    last_ms = now_ms;
  }
  bool Step(const float* y, double now_ms, const SwapTiming& p, bool cut, float* out) {
    bool finite = true;
    for (int k = 0; k < N; ++k) finite = finite && std::isfinite(y[k]) && std::isfinite(offset[k]);
    if (!have || cut || !finite) {
      Restart(y, now_ms);
      for (int k = 0; k < N; ++k) out[k] = y[k];
      return false;
    }
    const double dt = std::max(0.0, now_ms - last_ms);
    last_ms = now_ms;
    const float still = p.near_abs + p.near_rel * std::max(Norm(prev), Norm(y));
    float drawn[N];  // what was drawn the frame before
    for (int k = 0; k < N; ++k) drawn[k] = prev[k] + offset[k];
    bool turn = false;
    if (swapping && now_ms - turned_ms > p.memory_ms) swapping = false;  // forgotten: the offset has long gone
    if (Dist(y, prev) > still) {
      if (swapping) {
        const float da = Dist(y, state_a), db = Dist(y, state_b);
        if (std::min(da, db) <= std::max(still, kBack * Dist(state_a, state_b))) {
          turn = true;  // between the swap's two states: another turn
          turned_ms = now_ms;
        } else {
          swapping = false;  // a third state: a real change
        }
      }
      if (!swapping && changed && now_ms - changed_ms <= p.window_ms &&
          Dist(y, before) <= std::max(still, kBack * Dist(prev, before))) {
        swapping = true;  // A-B-A: this return is drawn as the game's, the next turns fade
        turned_ms = now_ms;
        for (int k = 0; k < N; ++k) state_a[k] = y[k], state_b[k] = prev[k];
        for (int k = 0; k < N; ++k) offset[k] = 0.0f;
      }
      for (int k = 0; k < N; ++k) before[k] = prev[k];
      changed = true;
      changed_ms = now_ms;
    } else {
      for (int k = 0; k < N; ++k) before[k] += y[k] - prev[k];  // a drift, not a change: the state before follows it
    }
    bool eased = false;
    if (!swapping) {
      for (int k = 0; k < N; ++k) offset[k] = 0.0f;
    } else {
      const float keep = static_cast<float>(std::exp(-dt / static_cast<double>(std::max(p.tau_ms, 1.0e-3f))));
      const float gone = 1.0f / 4096.0f * still;  // under this the offset is nothing: drawn as the game's
      for (int k = 0; k < N; ++k) {
        offset[k] = (turn ? drawn[k] - y[k] : offset[k]) * keep;
        if (std::fabs(offset[k]) <= gone) offset[k] = 0.0f;
        eased = eased || offset[k] != 0.0f;
      }
      float* nearer = Dist(y, state_a) <= Dist(y, state_b) ? state_a : state_b;  // follow the state's drift
      for (int k = 0; k < N; ++k) nearer[k] = y[k];
    }
    for (int k = 0; k < N; ++k) prev[k] = y[k];
    for (int k = 0; k < N; ++k) out[k] = eased ? y[k] + offset[k] : y[k];
    return eased;
  }
};

// Which views were in the last picture, and where: a view (the caller's index, 0..kViews-1, by its player's part of
// the screen) is fresh when it was not in the last picture or its part changed (a split-screen layout change): what
// its state held belonged to another view or to none, and is reset, never shared.
struct ViewSlots {
  struct Slot {
    bool used = false;
    int32_t x = 0, y = 0;
    uint32_t w = 0, h = 0;
    uint64_t frame = 0;  // the last drawn frame it was in
  };
  Slot slot[kViews];

  // True once a frame for a view whose state must be reset (its first note in that frame decides)
  bool Note(int view, int32_t x, int32_t y, uint32_t w, uint32_t h, uint64_t frame) {
    if (view < 0 || view >= kViews) return false;
    Slot& s = slot[view];
    if (s.used && s.frame == frame) return false;  // noted already this frame
    const bool fresh = !s.used || s.frame + 1 != frame || s.x != x || s.y != y || s.w != w || s.h != h;
    s = Slot{true, x, y, w, h, frame};
    return fresh;
  }
  void Reset() {
    for (Slot& s : slot) s = Slot{};
  }
};

// The eye of a view-projection (Direct3D's row vectors: clip = (place, 1) x vp): the one point whose clip x, y and w
// are all 0. False when the matrix has no such point (not a perspective).
inline bool EyeOf(const float vp[16], float eye[3]) {
  const int column[3] = {0, 1, 3};
  double a[3][3], b[3];
  for (int i = 0; i < 3; ++i) {
    for (int r = 0; r < 3; ++r) a[i][r] = vp[4 * r + column[i]];
    b[i] = -static_cast<double>(vp[12 + column[i]]);
  }
  const auto det3 = [](const double m[3][3]) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  };
  const double det = det3(a);
  if (!std::isfinite(det) || det == 0.0) return false;
  for (int r = 0; r < 3; ++r) {
    double m[3][3];
    for (int i = 0; i < 3; ++i)
      for (int c = 0; c < 3; ++c) m[i][c] = c == r ? b[i] : a[i][c];
    eye[r] = static_cast<float>(det3(m) / det);
    if (!std::isfinite(eye[r])) return false;
  }
  return true;
}

// A cut in one view: its eye moved farther than cut_units between two drawn frames (a teleport, a camera cut, a
// respawn; server_step's kMaxSmoothedMove, 128 units, is the same bound for one update), or it is the view's first
// frame. On a cut the view's fades are reset: drawn as the game's, with no smear across the cut.
struct ViewCut {
  bool have = false;
  float eye[3] = {};

  bool Note(const float now[3], float cut_units) {
    float d2 = 0.0f;
    for (int k = 0; k < 3; ++k) d2 += (now[k] - eye[k]) * (now[k] - eye[k]);
    const bool cut = !have || !(d2 <= cut_units * cut_units);
    have = true;
    for (int k = 0; k < 3; ++k) eye[k] = now[k];
    return cut;
  }
};

// A fixed-size table, key -> value, by open addressing: made once (Init), then no allocation. Key 0 is never stored
// (keys are taken with their low bit set). Full (7/8): Get returns nullptr and the caller draws that thing as the
// game's. Sweep drops what was not touched for `keep` frames, into the second table made at Init (linear in its size).
template <typename V>
class FrameMap {
 public:
  void Init(size_t capacity_pow2) {
    if (!table_.empty()) return;
    table_.assign(capacity_pow2, Entry{});
    scratch_.assign(capacity_pow2, Entry{});
    mask_ = capacity_pow2 - 1;
  }
  bool Ready() const { return !table_.empty(); }
  size_t Count() const { return count_; }
  size_t Capacity() const { return table_.size(); }
  void Clear() {
    for (Entry& e : table_) e.key = 0;
    count_ = 0;
  }
  V* Find(uint64_t key) {
    if (table_.empty()) return nullptr;
    key |= 1;
    for (size_t i = Spread(key) & mask_;; i = (i + 1) & mask_) {
      if (table_[i].key == key) return &table_[i].value;
      if (table_[i].key == 0) return nullptr;
    }
  }
  V* Get(uint64_t key, uint64_t frame, bool* created) {
    *created = false;
    if (table_.empty()) return nullptr;
    key |= 1;
    size_t i = Spread(key) & mask_;
    for (; table_[i].key != 0; i = (i + 1) & mask_) {
      if (table_[i].key == key) {
        table_[i].frame = frame;
        return &table_[i].value;
      }
    }
    if (count_ >= table_.size() - table_.size() / 8) return nullptr;
    table_[i].key = key;
    table_[i].frame = frame;
    table_[i].value = V{};
    ++count_;
    *created = true;
    return &table_[i].value;
  }
  void Sweep(uint64_t frame, uint64_t keep) {
    for (Entry& e : scratch_) e.key = 0;
    size_t kept = 0;
    for (Entry& e : table_) {
      if (e.key == 0 || e.frame + keep < frame) continue;
      size_t i = Spread(e.key) & mask_;
      while (scratch_[i].key != 0) i = (i + 1) & mask_;
      scratch_[i] = std::move(e);
      ++kept;
    }
    table_.swap(scratch_);
    count_ = kept;
  }

 private:
  struct Entry {
    uint64_t key = 0;
    uint64_t frame = 0;
    V value{};
  };
  static size_t Spread(uint64_t k) {
    k ^= k >> 33;
    k *= 0xFF51AFD7ED558CCDull;
    k ^= k >> 33;
    return static_cast<size_t>(k);
  }
  std::vector<Entry> table_, scratch_;
  size_t count_ = 0, mask_ = 0;
};

// Piece 2: the point lights of one view (place 0-2, 1 / range 3, color 4-6, 7 as given, ngl_vk's point_light), each
// followed from frame to frame. The place is never eased: it is the game's every frame (part A puts the light at R
// with its source, so the light stays on its source with no lag). Only the color's swaps are faded (SwapEase): a lamp
// flickering A-B-A. A light is followed by its range and its place: the nearest light of the frame before with the
// same 1 / range within `reach` units. A light that was not in the last picture starts as the game has it (a light
// switched on, a muzzle flash, shows at full on its frame); a light the game drops is gone at once; a jump past
// `reach` is another light (as the game's). Which draws take which light stays the game's choice.
struct LightTracks {
  static constexpr int kTracks = 32;
  struct Track {
    bool used = false;
    uint64_t frame = 0;  // the last drawn frame it was in
    float raw[8] = {};   // the game's light then
    float out[8] = {};   // what was drawn for it then
    SwapEase<3> color;
  };
  Track track[kTracks];

  void Reset() {
    for (Track& t : track) t = Track{};
  }
  // The light to draw for the game's light `raw` in the drawn frame `frame` at now_ms
  void Apply(const float raw[8], uint64_t frame, double now_ms, const SwapTiming& timing, float reach, float out[8]) {
    int best = -1;
    float best_d2 = reach * reach;
    for (int k = 0; k < kTracks; ++k) {  // the same light already given to another draw this frame
      Track& t = track[k];
      if (t.used && t.frame == frame && std::memcmp(t.raw, raw, sizeof t.raw) == 0) {
        std::memcpy(out, t.out, sizeof t.out);
        return;
      }
    }
    for (int k = 0; k < kTracks; ++k) {  // the same light in the frame before, moved or changed
      const Track& t = track[k];
      if (!t.used || t.frame + 1 != frame) continue;
      if (!(std::fabs(t.raw[3] - raw[3]) <= 1.0e-4f * std::fabs(raw[3]))) continue;
      float d2 = 0.0f;
      for (int i = 0; i < 3; ++i) d2 += (t.raw[i] - raw[i]) * (t.raw[i] - raw[i]);
      if (d2 < best_d2) {
        best_d2 = d2;
        best = k;
      }
    }
    bool fresh = false;
    if (best < 0) {
      for (int k = 0; k < kTracks && best < 0; ++k) {
        if (!track[k].used || track[k].frame + 1 < frame) best = k;  // free, or not in the last picture
      }
      fresh = true;
    }
    if (best < 0) {  // more lights in one frame than kTracks: as the game's
      std::memcpy(out, raw, 8 * sizeof(float));
      return;
    }
    Track& t = track[best];
    if (fresh) t = Track{};
    t.used = true;
    t.frame = frame;
    std::memcpy(t.raw, raw, sizeof t.raw);
    std::memcpy(out, raw, 8 * sizeof(float));  // the place, the range and 7: the game's
    t.color.Step(raw + 4, now_ms, timing, fresh, out + 4);
    std::memcpy(t.out, out, sizeof t.out);
  }
};

// Piece 1's dither as ngl_vk carries it: the draw's marks (ngl_vk.c lod_dither_marks: 16 dithered, 32 outgoing, bits
// 6-13 the salt, 14-23 the alpha x 1023) and whether a pixel keeps the draw (mesh.frag lod_dither_keeps). CPU copies,
// so the test proves the two levels of one thing never share a pixel and never both leave one.
inline uint32_t DitherMarks(uint32_t salt, float alpha, bool outgoing) {
  if (!(alpha >= 0.0f && alpha <= 1.0f)) return 0u;
  return 16u | (outgoing ? 32u : 0u) | (salt & 0xFFu) << 6 | static_cast<uint32_t>(alpha * 1023.0f + 0.5f) << 14;
}
inline bool DitherKeeps(uint32_t marks, uint32_t x, uint32_t y) {
  if ((marks & 16u) == 0u) return true;
  const float alpha = static_cast<float>((marks >> 14) & 1023u) / 1023.0f;
  const bool below = DitherKey(x, y, (marks >> 6) & 255u) < alpha;
  return (marks & 32u) == 0u ? below : !below;
}

// Piece 1: the level-of-detail crossfade of one view. The game picks a thing's level (0x8214C708); the frame's
// draws of it are noted here, and when its level changes the draws of the level it had (kept from the frame before)
// are drawn again for span_ms beside the new level's, both dithered by the same alpha and salt. Draw is the caller's
// copy of one draw with whatever its notes need. The kept and held draws live in two buffers each, by the drawn
// frame's parity, cleared at BeginFrame (capacity kept).
template <typename Draw>
class LodCrossfade {
 public:
  struct Record {
    LodFade fade;
    uint64_t frame = 0;       // the last drawn frame the game drew the thing in this view
    int level = -1;           // the game's level then
    uint64_t kept_frame = 0;  // the frame whose draws kept_head chains (in kept_[kept_frame & 1])
    int32_t kept_head = -1;
    int held_level = -1;      // the outgoing level's draws, while a fade runs (in held_[held_frame & 1])
    uint64_t held_frame = 0;
    int32_t held_head = -1;
    size_t sample = 0;        // the caller's index of one of this frame's draws of it (its place, its camera)
    uint32_t salt = 0;
    double last_ms = 0.0;     // the render instant of its last frame
    double max_dt_ms = 0.0;   // the longest frame interval since its fade started (the proof's d)
    double ended_ms = -1.0;   // a fade that ended this frame: its length (from its start to the frame it ended)
  };
  struct Node {
    Draw draw;
    int32_t next = -1;
  };

  void Init(size_t capacity_pow2) { records_.Init(capacity_pow2); }
  bool Ready() const { return records_.Ready(); }
  void Reset() {
    records_.Clear();
    for (int p = 0; p < 2; ++p) {
      kept_[p].clear();
      held_[p].clear();
      fading_[p].clear();
    }
  }
  void BeginFrame(uint64_t frame) {
    const int p = static_cast<int>(frame & 1);
    kept_[p].clear();
    held_[p].clear();
    fading_[p].clear();
    if (records_.Count() > records_.Capacity() / 2) records_.Sweep(frame, 2);
  }

  // The game drew the thing `key` at `level` in drawn frame `frame` at now_ms; sample: the caller's index of this
  // draw. Returns its record (nullptr: no room, drawn as the game's); *fading: two levels are drawn, *alpha the
  // incoming level's share and *salt the pair's dither salt.
  Record* Note(uint64_t key, int level, uint64_t frame, double now_ms, double span_ms, size_t sample, bool* fading,
               float* alpha, uint32_t* salt) {
    *fading = false;
    bool created = false;
    Record* r = records_.Get(key, frame, &created);
    if (!r) return nullptr;
    if (r->frame != frame) {  // its first draw this frame: the fade is decided once a frame
      const bool seen_before = !created && r->frame + 1 == frame;
      if (!seen_before) *r = Record{};
      const int32_t before_head = seen_before && r->kept_frame + 1 == frame ? r->kept_head : -1;
      const int before_level = seen_before ? r->level : -1;
      const double dt = seen_before ? std::max(0.0, now_ms - r->last_ms) : 0.0;
      const int incoming_before = r->fade.incoming;
      const double start_before = r->fade.start_ms;
      r->frame = frame;
      r->level = level;
      r->sample = sample;
      r->salt = static_cast<uint32_t>((key >> 20) & 0xFFu);
      r->last_ms = now_ms;
      r->ended_ms = -1.0;
      bool two = r->fade.Note(level, now_ms, span_ms);
      if (two && (incoming_before < 0 || r->fade.start_ms != start_before)) {
        r->max_dt_ms = 0.0;  // a fade starts now
      } else if (incoming_before >= 0) {
        r->max_dt_ms = std::max(r->max_dt_ms, dt);
        if (!two && r->fade.shown == incoming_before) r->ended_ms = now_ms - start_before;  // it ended this frame
      }
      if (two) {
        if (r->held_level == r->fade.shown && r->held_head >= 0 && r->held_frame + 1 == frame) {
          r->held_head = CopyChain(held_[(frame - 1) & 1], r->held_head, held_[frame & 1]);  // still fading
          r->held_frame = frame;
        } else if (before_level == r->fade.shown && before_head >= 0) {  // a fade starts from last frame's draws
          r->held_head = CopyChain(kept_[(frame - 1) & 1], before_head, held_[frame & 1]);
          r->held_level = before_level;
          r->held_frame = frame;
        } else {  // the level to fade from is not at hand: as the game (no fade)
          r->fade = LodFade{};
          r->fade.Note(level, now_ms, span_ms);
          two = false;
        }
        if (two) fading_[frame & 1].push_back(key);
      }
      if (!two) {
        r->held_head = -1;
        r->held_level = -1;
      }
    }
    *fading = r->fade.incoming >= 0 && r->held_head >= 0 && r->held_frame == frame;
    *alpha = r->fade.alpha;
    *salt = r->salt;
    return r;
  }
  // One of this frame's draws of the thing, kept for the frame after (it may be the level that fades out then)
  void Keep(Record* r, const Draw& d, uint64_t frame) {
    std::vector<Node>& kept = kept_[frame & 1];
    kept.push_back(Node{d, r->kept_frame == frame ? r->kept_head : -1});
    r->kept_head = static_cast<int32_t>(kept.size() - 1);
    r->kept_frame = frame;
  }
  // Each held (outgoing) draw of the things fading in this frame, with its record: f(const Draw&, const Record&)
  template <typename F>
  void ForEachOutgoing(uint64_t frame, F&& f) {
    const std::vector<Node>& held = held_[frame & 1];
    for (const uint64_t key : fading_[frame & 1]) {
      const Record* r = records_.Find(key);
      if (!r || r->frame != frame || r->held_frame != frame) continue;
      for (int32_t i = r->held_head; i >= 0; i = held[static_cast<size_t>(i)].next) f(held[static_cast<size_t>(i)].draw, *r);
    }
  }
  size_t KeptCapacity() const { return kept_[0].capacity() + kept_[1].capacity(); }

 private:
  static int32_t CopyChain(const std::vector<Node>& from, int32_t head, std::vector<Node>& to) {
    int32_t first = -1, last = -1;
    for (int32_t i = head; i >= 0; i = from[static_cast<size_t>(i)].next) {
      to.push_back(Node{from[static_cast<size_t>(i)].draw, -1});
      const int32_t at = static_cast<int32_t>(to.size() - 1);
      if (last >= 0) to[static_cast<size_t>(last)].next = at; else first = at;
      last = at;
    }
    return first;
  }
  FrameMap<Record> records_;
  std::vector<Node> kept_[2], held_[2];
  std::vector<uint64_t> fading_[2];
};

}  // namespace cod3::render_fade
