// ngl_side/13_frame_probes.inc: part 13 of 33 of ngl_side.cpp, 1257 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [rexglue-native flicker 2026-11-17] fl7: cod3_debug_ngl_side_moving_lights_drop_ended, and with
// cod3_debug_ngl_side_flash_probe its lines (fl7 a: each light taken off, with how many frames ago it left the scenes'
// sets and how many frames it had been in them; fl7 f: the scene in front, the gun's lights by frame), on a line budget
// of their own (the setting's number)
namespace flash7 {
struct Track {  // a light of the scenes' sets: the native frames it was first and last in them
  float place[3];
  float inverse;
  uint64_t first, last;
};
constexpr uint64_t kKeepFrames = 4;  // as kModelLightFrames: how old a kept light may be
std::vector<Track> g_tracks;         // the frame-building thread's
std::atomic<int> g_lines{0};
bool Take() { return g_lines.fetch_add(1, std::memory_order_relaxed) < REXCVAR_GET(cod3_debug_ngl_side_flash_probe); }
bool Near(const float* a, const float* b) {
  return std::fabs(a[0] - b[0]) < 0.5f && std::fabs(a[1] - b[1]) < 0.5f && std::fabs(a[2] - b[2]) < 0.5f;
}
bool InSets(const float* l, const MovingLight* lights, size_t from_sets) {
  for (size_t k = 0; k < from_sets; ++k) {
    if (Near(lights[k].light, l) && lights[k].light[3] == l[3]) return true;
  }
  return false;
}
// the track of a light that was in the sets in the last kKeepFrames frames and isn't in this frame's
const Track* Ended(const float* l, uint64_t frame) {
  for (const Track& t : g_tracks) {
    if (Near(t.place, l) && t.inverse == l[3] && t.last < frame && t.last + kKeepFrames >= frame) return &t;
  }
  return nullptr;
}
struct Taken {
  const Track* track;
  float light[8];
  int world, models, front;
};
// after the frame's lights went to its draws, when the scenes' sets were read
void AfterFrame(uint64_t frame, std::vector<ngl_vk_mesh_draw>& draws, const MovingLight* lights, size_t from_sets) {
  const bool drop = REXCVAR_GET(cod3_debug_ngl_side_moving_lights_drop_ended);
  const bool probe = flash6::On() && frame >= 1000;
  std::vector<Taken> taken;
  int ended_front = 0, front_lit = 0, front_now = 0;
  float front_place[3] = {};
  float front_lights[2][8] = {};
  uint32_t front_count = 0;
  bool front_seen = false;
  for (size_t at = 0; at < draws.size(); ++at) {
    ngl_vk_mesh_draw& d = draws[at];
    const bool world = d.lightmap && d.lightmap_scale > 0.0f;
    const bool model = d.lit && !d.lightmap;
    if (!world && !model) continue;
    const bool front = probe && model && ztie::Front(d);
    const uint32_t n = std::min<uint32_t>(d.point_light_count, 2u);
    uint32_t kept = 0;
    for (uint32_t s = 0; s < n; ++s) {
      const float* p = d.point_light[s];
      const Track* t = p[3] > 0.0f && !InSets(p, lights, from_sets) ? Ended(p, frame) : nullptr;
      if (t) {
        if (front) ++ended_front;
        if (probe) {
          Taken* e = nullptr;
          for (Taken& x : taken) e = x.track == t ? &x : e;
          if (!e) {
            taken.push_back(Taken{t, {}, 0, 0, 0});
            e = &taken.back();
            std::memcpy(e->light, p, sizeof e->light);
          }
          ++(world ? e->world : e->models);
          e->front += front ? 1 : 0;
        }
        if (drop) continue;
      }
      if (kept != s) std::memcpy(d.point_light[kept], p, sizeof d.point_light[kept]);
      ++kept;
    }
    if (drop) d.point_light_count = kept;
    if (front) {
      ++front_lit;
      bool now = false;
      for (uint32_t s = 0; s < d.point_light_count && s < 2; ++s) {
        now = now || InSets(d.point_light[s], lights, from_sets);
      }
      front_now += now ? 1 : 0;
      if (!front_seen) {
        front_seen = true;
        for (int i = 0; i < 3; ++i) front_place[i] = d.world[12 + i];
        if (const float* noted = g_draw_notes.PlaceOf(at)) std::copy_n(noted, 3, front_place);
        front_count = std::min<uint32_t>(d.point_light_count, 2u);
        std::memcpy(front_lights, d.point_light, sizeof front_lights);
      }
    }
  }
  if (probe) {
    for (const Taken& e : taken) {
      if (!Take()) break;
      const float* l = e.light;
      REXLOG_INFO("cod3: ngl side: fl7 frame {}: {} a light that left the scenes' sets {} frames ago, after {} frames "
                  "in them, from {} world draws and {} lit models ({} of the scene in front): at {:.0f} {:.0f} "
                  "{:.0f}, range {:.0f}, color {:.2f} {:.2f} {:.2f}",
                  frame, drop ? "took off" : "left on (the setting off)", frame - e.track->last,
                  e.track->last - e.track->first + 1, e.world, e.models, e.front, l[0], l[1], l[2],
                  l[3] > 0.0f ? 1.0f / l[3] : 0.0f, l[4], l[5], l[6]);
    }
    bool flash = false;
    for (size_t k = 0; k < from_sets; ++k) {
      const float* l = lights[k].light;
      flash = flash || (flash6::Falls(l) && l[4] + l[5] + l[6] >= 3.0f);
    }
    if ((flash || ended_front > 0) && front_seen && Take()) {
      double camera[3] = {};
      for (const rebase::Camera& c : rebase::t_cameras) {
        if (c.front) std::memcpy(camera, c.place, sizeof camera);
      }
      std::string text;
      for (uint32_t s = 0; s < front_count; ++s) {
        const float* l = front_lights[s];
        char one[160];
        std::snprintf(one, sizeof one, " [%.0f %.0f %.0f range %.0f color %.2f %.2f %.2f%s]", l[0], l[1], l[2],
                      l[3] > 0.0f ? 1.0f / l[3] : 0.0f, l[4], l[5], l[6], InSets(l, lights, from_sets) ? " now" : "");
        text += one;
      }
      std::string reach;
      for (size_t k = 0; k < from_sets; ++k) {
        const float* l = lights[k].light;
        if (!flash6::Falls(l) || l[4] + l[5] + l[6] < 3.0f) continue;
        const float x = l[0] - front_place[0], y = l[1] - front_place[1], z = l[2] - front_place[2];
        char one[96];
        std::snprintf(one, sizeof one, " %.0f (range %.0f)", std::sqrt(x * x + y * y + z * z), 1.0f / l[3]);
        reach += one;
      }
      REXLOG_INFO("cod3: ngl side: fl7 frame {}: the scene in front: {} lit draws ({} with a light of this frame's "
                  "sets, {} with an ended one); the first at {:.0f} {:.0f} {:.0f} (its camera at {:.0f} {:.0f} "
                  "{:.0f}), its lights:{}; this frame's flash lights from it:{}",
                  frame, front_lit, front_now, ended_front, front_place[0], front_place[1], front_place[2], camera[0],
                  camera[1], camera[2], text.empty() ? std::string(" none") : text,
                  reach.empty() ? std::string(" none") : reach);
    }
  }
  // this frame's set lights into the tracks; tracks not seen for kKeepFrames frames go
  for (size_t k = 0; k < from_sets; ++k) {
    const float* l = lights[k].light;
    Track* t = nullptr;
    for (Track& x : g_tracks) t = Near(x.place, l) && x.inverse == l[3] ? &x : t;
    if (t) {
      t->last = frame;
    } else {
      Track n{};
      for (int i = 0; i < 3; ++i) n.place[i] = l[i];
      n.inverse = l[3];
      n.first = n.last = frame;
      g_tracks.push_back(n);
    }
  }
  for (size_t k = 0; k < g_tracks.size();) {
    if (g_tracks[k].last + kKeepFrames < frame) {
      g_tracks.erase(g_tracks.begin() + static_cast<std::ptrdiff_t>(k));
    } else {
      ++k;
    }
  }
}
}  // namespace flash7

// [rexglue-native] 2026-11-09: split screen (cod3mp's 2 to 4 local players). Each player's scene has its own
// projection, and it already puts that player's view in its part of the screen: its row 2's x and y (the scene's
// +0x150 and +0x154; Direct3D's row vectors, w from row 2's last) are that part's center in clip space, 0.5 from the
// middle across a split, 0 across a whole side. rn2's 4-player mp_merv: (-0.5, 0.5) (0.5, 0.5) (-0.5, -0.5) (0.5, -0.5),
// the projection's x and y scales halved. The game keeps each view inside its part; ngl_vk needs a scissor for that
// (else what a view sees past its edge lands in the next player's part). Sets the draw's scissor to the scene's part
// of the native picture and returns true for such a scene; a whole-screen scene (one player, every campaign scene)
// gets none and false.
// SplitPart: the same part as a fraction of the picture (left, top, right, bottom, from its top-left corner, 0 to 1),
// also for the 2D quads (rn6: each player's clearing quad comes just before that player's 3D).
bool SplitPart(uint8_t* base, uint32_t scene, float part[4]) {
  // [rexglue-native thread2] 2026-12-08 drawdist part 2: the steps are PartOfProjection's (above drawdist), unchanged
  return PartOfProjection(g::ReadF32(base, scene + kSceneProjection + 4 * 8),
                          g::ReadF32(base, scene + kSceneProjection + 4 * 9),
                          g::ReadF32(base, scene + kSceneProjection + 4 * 11), part);
}

// [rexglue-native thread2] 2026-12-01 P16 (#6, #8, #11, #16, the no-view callbacks): the view a render-job draw or call
// belongs to, as the game's own identity: the part of the screen the scene being drawn (kCurrentScene) puts its view
// in (SplitPart, from its projection). False, and the whole picture, for a scene that isn't split (one player, the
// campaign, a scene without a projection).
bool CurrentScenePart(uint8_t* base, float part[4]) {
  part[0] = part[1] = 0.0f;
  part[2] = part[3] = 1.0f;
  const uint32_t scene = g::ReadU32(base, kCurrentScene);
  if (!Pointer(scene) || !Readable(scene + kSceneProjection + 4 * 12)) return false;
  float p[4];
  if (!SplitPart(base, scene, p)) return false;
  std::memcpy(part, p, sizeof p);
  return true;
}
bool SamePart(const float a[4], const float b[4]) {
  for (int k = 0; k < 4; ++k)
    if (std::fabs(a[k] - b[k]) > 0.01f) return false;
  return true;
}
// A draw kept inside a part of the picture (as SplitScissor, from the part itself)
bool PartScissor(const float part[4], ngl_vk_mesh_draw& d) {
  const auto x0 = static_cast<int32_t>(std::lround(part[0] * static_cast<float>(g_target_width)));
  const auto x1 = static_cast<int32_t>(std::lround(part[2] * static_cast<float>(g_target_width)));
  const auto y0 = static_cast<int32_t>(std::lround(part[1] * static_cast<float>(g_target_height)));
  const auto y1 = static_cast<int32_t>(std::lround(part[3] * static_cast<float>(g_target_height)));
  if (x1 <= x0 || y1 <= y0) return false;
  d.scissor_x = x0;
  d.scissor_y = y0;
  d.scissor_width = static_cast<uint32_t>(x1 - x0);
  d.scissor_height = static_cast<uint32_t>(y1 - y0);
  return true;
}

bool SplitScissor(uint8_t* base, uint32_t scene, ngl_vk_mesh_draw& d) {
  float part[4];
  if (!SplitPart(base, scene, part)) return false;
  const float left = part[0], top = part[1], right = part[2], bottom = part[3];
  const auto x0 = static_cast<int32_t>(std::lround(left * static_cast<float>(g_target_width)));
  const auto x1 = static_cast<int32_t>(std::lround(right * static_cast<float>(g_target_width)));
  const auto y0 = static_cast<int32_t>(std::lround(top * static_cast<float>(g_target_height)));
  const auto y1 = static_cast<int32_t>(std::lround(bottom * static_cast<float>(g_target_height)));
  if (x1 <= x0 || y1 <= y0) return false;
  d.scissor_x = x0;
  d.scissor_y = y0;
  d.scissor_width = static_cast<uint32_t>(x1 - x0);
  d.scissor_height = static_cast<uint32_t>(y1 - y0);
  return true;
}

// side223: the world scene's camera as SceneCamera gives it, this frame's (set by SolidDraws) and the one before
// (EffectDraws), on the thread that draws the native frames
struct WorldCamera {
  bool ok = false;
  float view_projection[16] = {};
};
WorldCamera g_world_camera, g_world_camera_before;

// [rexglue-native thread2 ssview] 2026-12-08 (cod3_native_split_view_state): each split-screen player's world camera,
// by the player's part of the picture (SplitPart, the game's own identity of a view, as P16's ViewSlot), this frame's
// (SolidDraws) and the one before (EffectDraws), on the thread that draws the native frames. Fixed room (four players),
// copied by value: nothing is allocated. A single screen's frame has none (count 0).
struct SplitCamera {
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};  // left, top, right, bottom, 0 to 1 from the top-left
  float view_projection[16] = {};           // SceneCamera's, as the player's world draws carry it
};
struct SplitCameras {
  uint32_t count = 0;
  SplitCamera views[4];
};
SplitCameras g_split_cameras, g_split_cameras_before;

// A part's camera in a frame's set (nullptr: none there)
const SplitCamera* SplitCameraOf(const SplitCameras& set, const float part[4]) {
  for (uint32_t v = 0; v < set.count; ++v)
    if (SamePart(set.views[v].part, part)) return &set.views[v];
  return nullptr;
}

// SolidDraws: a split-screen player's world camera (the first one of a part is kept; a fifth part has no room)
void NoteSplitCamera(const float part[4], const float view_projection[16]) {
  if (SplitCameraOf(g_split_cameras, part) || g_split_cameras.count >= 4) return;
  SplitCamera& c = g_split_cameras.views[g_split_cameras.count++];
  std::memcpy(c.part, part, sizeof c.part);
  std::memcpy(c.view_projection, view_projection, sizeof c.view_projection);
}

// Whether two of SceneCamera's view-projections are the same camera (within a part in a thousand of the largest)
bool SameCamera(const float* a, const float* b) {
  float largest = 0.0f, apart = 0.0f;
  for (int k = 0; k < 16; ++k) {
    largest = std::max(largest, std::max(std::fabs(a[k]), std::fabs(b[k])));
    apart = std::max(apart, std::fabs(a[k] - b[k]));
  }
  return largest > 0.0f && apart <= 1e-3f * largest;
}

// side125: the world scene's depth (ngl_vk's: 0 near to 1 far, turned over as SceneCamera turns it) at a distance
// from the eye, from its projection, for the depth of field's distances (DepthOfField).
// [rexglue-native thread2] 2026-11-24 rz: DepthAt is the game's own depth either way; DepthOfField's forward() makes
// ngl_vk's of it (with cod3_native_reversed_depth: WorldShare() x it, as SceneCamera draws the world).
struct WorldDepth {
  bool ok = false, reversed = false;
  float p10 = 0.0f, p11 = 0.0f, p14 = 0.0f, p15 = 0.0f;
};
WorldDepth g_world_depth;  // this frame's (the main thread's)

WorldDepth WorldDepthOf(uint8_t* base, uint32_t scene) {
  WorldDepth w;
  if (!scene) return w;
  w.p10 = g::ReadF32(base, scene + kSceneProjection + 4 * 10);
  w.p11 = g::ReadF32(base, scene + kSceneProjection + 4 * 11);
  w.p14 = g::ReadF32(base, scene + kSceneProjection + 4 * 14);
  w.p15 = g::ReadF32(base, scene + kSceneProjection + 4 * 15);
  if (const drawdist::Remap remap = drawdist::ForScene(base, scene); remap.on) {  // drawdist: SceneCamera's depth
    w.p10 = static_cast<float>(remap.alpha * w.p10 + remap.beta * w.p11);
    w.p14 = static_cast<float>(remap.alpha * w.p14 + remap.beta * w.p15);
  }
  w.ok = std::isfinite(w.p10) && std::isfinite(w.p11) && std::isfinite(w.p14) && std::isfinite(w.p15) &&
         std::fabs(w.p11) + std::fabs(w.p15) > 0.0f;
  return w;
}

float DepthAt(const WorldDepth& w, float distance) {
  const float wd = distance * w.p11 + w.p15;
  const float d = (distance * w.p10 + w.p14) / (wd != 0.0f ? wd : 1.0f);
  return d;
}

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-11-24: the light coronas' depth probes (game/coronas.cpp, ngl_vk.h
// ngl_vk_probe_depth; work folder drafts/MACE-LAMP-DEPTH.md). The game hides a corona by one texel of the scene's
// depth at its screen point (the Xbox 360's resolved depth); in native mode the ray that stood in
// (cod3_corona_trace) can't see static models or vehicles with model collision, so The Mace's lamp glowed through
// the tank. Here the native scene's own depth answers instead:
//  - the corona pass (the main thread) asks for a corona by its view and record, its world place and the eye (Ask);
//  - the list send (the main thread, the worker idle) files this list's asks under the native frame that draws
//    this list (Seal), so each is placed with the camera of the frame it was asked in;
//  - that frame (the drawing thread, Send, before ngl_vk_draw_quads) projects each through the same view-projection
//    its world draws carry (SolidDraws' world views: the world scene and each split-screen player's), hands the
//    points to ngl_vk, which places them through the meshes' own viewport (the 16:9 screen fitted to the picture),
//    and reads a finished frame's depths back without waiting (1 or 2 frames later);
//  - a corona is shown when the depth there is no nearer than its place moved kTowardEye units toward the eye (the
//    depth convention and the margin: MACE-LAMP-DEPTH.md, "The two math checks"); its answer is kept by key for
//    coronas.cpp (Answered), which falls back to the ray when there is none.
namespace depthprobe {

constexpr float kTowardEye = 8.0f;   // world units: what the corona's own lamp model may stand in front of it
constexpr size_t kMostAsks = 256;    // asks kept between two list sends (The Mace: 9 a pass)
constexpr uint64_t kKeptLists = 4;   // lists whose asks wait for their native frame
constexpr size_t kMostAnswers = 4096;
constexpr size_t kMostViews = 8;     // a frame's world views (1, or one per split-screen player)
constexpr float kEyeMatch = 2.0f;    // world units: a view whose camera stands this near the ask's eye is its view

struct Request {
  uint64_t key;  // the view (the active local client) << 32 | the corona's record
  float pos[3], eye[3];
};
struct Answer {
  bool visible;
  std::chrono::steady_clock::time_point when;
  // [rexglue-native thread2] 2026-11-24 (debug, CoronaDepthDetails): what decided it
  float depth, near_depth, ndc[2];
  float view_projection[16];
};
struct View {
  float view_projection[16];  // SceneCamera's (forward depth, 0 near .. 1 far; reversed, 1 near .. 0 far, with
                              // cod3_native_reversed_depth: InFlight::reversed_depth), as the world draws carry it
  float part[4];              // its part of the picture: left, top, right, bottom, 0 to 1 from the top-left
};
struct Placed {
  uint64_t key;
  float near_depth;  // the depth the scene must not be nearer than for the corona to show
  float ndc[2];      // where it was probed, and through which view (for CoronaDepthDetails' unprojection)
  float view_projection[16];
};
struct InFlight {
  uint64_t probe_frame;  // ngl_vk_probe_depth's frame number
  std::vector<Placed> placed;
  // [rexglue-native thread2] 2026-11-24 rz: the depth convention that frame was drawn in (cod3_native_reversed_depth:
  // near 1, far 0, nothing drawn 0, the gun above FrontStart()), so a change between asking and reading can't mix them
  bool reversed_depth = false;
};

std::mutex g_mutex;  // the asks and the answers (the main thread and the drawing thread)
std::vector<Request> g_asks;                         // since the last list send
std::map<uint64_t, std::vector<Request>> g_sealed;   // by the native frame that draws their list
std::unordered_map<uint64_t, Answer> g_answers;  // by key
// the drawing thread's own (one thread at a time draws: the worker, or the main thread without it)
std::vector<View> g_views;           // this frame's world views (SolidDraws)
std::vector<InFlight> g_in_flight;   // frames handed to ngl_vk, oldest first

void Ask(uint64_t key, const float pos[3], const float eye[3]) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_asks.size() >= kMostAsks) return;
  Request a{key, {pos[0], pos[1], pos[2]}, {eye[0], eye[1], eye[2]}};
  g_asks.push_back(a);
}

// At a list send: the asks since the last one belong to the native frame `frame` (the one that draws this list)
void Seal(uint64_t frame) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_sealed[frame] = std::move(g_asks);
  g_asks.clear();
  for (auto it = g_sealed.begin(); it != g_sealed.end();) {
    it = it->first + kKeptLists < frame || it->first > frame ? g_sealed.erase(it) : std::next(it);
  }
}

bool Answered(uint64_t key, double max_age_s, bool* visible) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_answers.find(key);
  if (it == g_answers.end()) return false;
  if (std::chrono::duration<double>(std::chrono::steady_clock::now() - it->second.when).count() > max_age_s) {
    return false;
  }
  *visible = it->second.visible;
  return true;
}

// [rexglue-native thread2] 2026-11-24 (debug): (x y z 1) through the inverse of a Direct3D row-vector matrix, over w:
// the world point a probed pixel's (ndc x, ndc y, depth) came from. Gauss-Jordan in doubles; false when singular.
bool Unproject(const float m[16], const float ndc_depth[3], float world[3]) {
  double a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      a[r][c] = m[4 * r + c];
      a[r][4 + c] = r == c ? 1.0 : 0.0;
    }
  }
  for (int c = 0; c < 4; ++c) {
    int pivot = c;
    for (int r = c + 1; r < 4; ++r) {
      if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
    }
    if (std::fabs(a[pivot][c]) < 1e-12) return false;
    if (pivot != c) {
      for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[pivot][k]);
    }
    const double scale = 1.0 / a[c][c];
    for (int k = 0; k < 8; ++k) a[c][k] *= scale;
    for (int r = 0; r < 4; ++r) {
      if (r == c || a[r][c] == 0.0) continue;
      const double f = a[r][c];
      for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
    }
  }
  const double v[4] = {ndc_depth[0], ndc_depth[1], ndc_depth[2], 1.0};
  double out[4] = {};
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) out[c] += v[r] * a[r][4 + c];
  }
  if (std::fabs(out[3]) < 1e-12) return false;
  for (int c = 0; c < 3; ++c) world[c] = static_cast<float>(out[c] / out[3]);
  return true;
}

bool Details(uint64_t key, float* depth, float* near_depth, float ndc[2], float occluder[3], bool* occluder_ok) {
  Answer a;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_answers.find(key);
    if (it == g_answers.end()) return false;
    a = it->second;
  }
  *depth = a.depth;
  *near_depth = a.near_depth;
  ndc[0] = a.ndc[0];
  ndc[1] = a.ndc[1];
  const float point[3] = {a.ndc[0], a.ndc[1], a.depth};
  *occluder_ok = Unproject(a.view_projection, point, occluder);
  return true;
}

// SolidDraws: a new frame's views, then each world view as its camera is made
void BeginViews() { g_views.clear(); }
void NoteView(const float view_projection[16], const float part[4]) {
  if (g_views.size() >= kMostViews) return;
  View v;
  std::memcpy(v.view_projection, view_projection, sizeof v.view_projection);
  std::memcpy(v.part, part, sizeof v.part);
  g_views.push_back(v);
}

// Direct3D's row vectors: clip = (p, 1) x M, M row by row
void Project(const float m[16], const float p[3], float clip[4]) {
  for (int j = 0; j < 4; ++j) clip[j] = p[0] * m[j] + p[1] * m[4 + j] + p[2] * m[8 + j] + m[12 + j];
}

// The view whose camera stands at `eye` (clip w is the view's depth, 0 at the camera; its column's length is 1 for
// a perspective: w = the distance along the view's axis), or null
const View* ViewAt(const float eye[3]) {
  const View* best = nullptr;
  float best_off = kEyeMatch;
  for (const View& v : g_views) {
    const float* m = v.view_projection;
    const float length = std::sqrt(m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
    if (!(length > 0.0f)) continue;
    float clip[4];
    Project(m, eye, clip);
    const float off = std::fabs(clip[3]) / length;
    if (off < best_off) {
      best_off = off;
      best = &v;
    }
  }
  return best;
}

#if defined(COD3_NGL_VK) && defined(NGL_VK_DEPTH_PROBE)
// The drawing thread, before the frame's ngl_vk_draw_quads: the finished frames' depths become answers, then this
// frame's asks become its points
void Send(uint64_t frame) {
  const auto now = std::chrono::steady_clock::now();
  {  // the newest finished frame's depths
    float depths[NGL_VK_DEPTH_PROBES];
    uint64_t done = 0;
    const uint32_t count = ngl_vk_probe_results(depths, NGL_VK_DEPTH_PROBES, &done);
    for (const InFlight& f : g_in_flight) {
      if (f.probe_frame != done || f.placed.size() != count) continue;
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_answers.size() > kMostAnswers) g_answers.clear();
      for (uint32_t i = 0; i < count; ++i) {
        // [rexglue-native thread2] 2026-11-24: a depth inside the front scenes' share (the gun, depth < kFrontDepth) is
        // not the world's: the game's own read saw only the world scene's depth (its resolve into COD_ZBUFFER_TEXTURE,
        // 0x8241BC00, is a callback of the world scene itself: 0x824209F0 / 0x824208D8, set by FUN_8212af30(1, ...)
        // in 0x82430xxx; the gun is a scene of its own drawn after it), so the gun never hid a glow. The ray answers.
        // [rexglue-native thread2] 2026-11-24 rz: reversed (f.reversed_depth), the gun's scene is above FrontStart()
        // and the world's never reaches it; -1 still means off the target
        const bool gun = f.reversed_depth ? depths[i] > FrontStart() : depths[i] < kFrontDepth;
        if (depths[i] < 0.0f || gun) {  // off the target after all, or the gun: the ray answers
          g_answers.erase(f.placed[i].key);
        } else {
          const Placed& p = f.placed[i];
          Answer& a = g_answers[p.key];
          // reversed: shown when the scene there is no nearer (no larger) than the corona's place
          a.visible = f.reversed_depth ? depths[i] <= p.near_depth : depths[i] >= p.near_depth;
          a.when = now;
          a.depth = depths[i];
          a.near_depth = p.near_depth;
          a.ndc[0] = p.ndc[0];
          a.ndc[1] = p.ndc[1];
          std::memcpy(a.view_projection, p.view_projection, sizeof a.view_projection);
        }
      }
    }
    if (count) {  // that frame and the ones before it are done
      g_in_flight.erase(std::remove_if(g_in_flight.begin(), g_in_flight.end(),
                                       [done](const InFlight& f) { return f.probe_frame <= done; }),
                        g_in_flight.end());
    }
  }
  std::vector<Request> asks;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_sealed.find(frame);
    if (it != g_sealed.end()) {
      asks = std::move(it->second);
      g_sealed.erase(it);
    }
  }
  float points[NGL_VK_DEPTH_PROBES][2];
  InFlight flight{0, {}};
  flight.reversed_depth = ReversedDepth();  // [rexglue-native thread2] 2026-11-24 rz: this frame's, as its views
  std::vector<uint64_t> unplaced;
  for (const Request& a : asks) {
    const View* v = ViewAt(a.eye);
    float clip[4] = {};
    if (v) Project(v->view_projection, a.pos, clip);
    const float w = clip[3];
    const float x = w > 1e-3f ? clip[0] / w : 2.0f, y = w > 1e-3f ? clip[1] / w : 2.0f;
    // its place in the picture (0 to 1 from the top-left), which must be in its view's part
    const float across = (x + 1.0f) * 0.5f, down = (1.0f - y) * 0.5f;
    if (!v || flight.placed.size() >= NGL_VK_DEPTH_PROBES || across < v->part[0] || across >= v->part[2] ||
        down < v->part[1] || down >= v->part[3]) {
      unplaced.push_back(a.key);
      continue;
    }
    // the corona moved kTowardEye toward the eye; nearer the eye than that: always shown (depth 0, the nearest)
    // [rexglue-native thread2] 2026-11-24 rz: reversed, the nearest is 1 (and the test is depth <= near_depth)
    float near_depth = flight.reversed_depth ? 1.0f : 0.0f;
    const float to_eye[3] = {a.eye[0] - a.pos[0], a.eye[1] - a.pos[1], a.eye[2] - a.pos[2]};
    const float distance = std::sqrt(to_eye[0] * to_eye[0] + to_eye[1] * to_eye[1] + to_eye[2] * to_eye[2]);
    if (distance > 2.0f * kTowardEye) {
      const float k = kTowardEye / distance;
      const float nearer[3] = {a.pos[0] + to_eye[0] * k, a.pos[1] + to_eye[1] * k, a.pos[2] + to_eye[2] * k};
      float near_clip[4];
      Project(v->view_projection, nearer, near_clip);
      // beyond the far plane (above 1): shown only where nothing was drawn (the cleared 1, or the sky's z = w)
      // [rexglue-native thread2] 2026-11-24 rz: reversed, beyond the far plane is below 0, clamped to 0: shown only
      // over the cleared 0 or the sky's z = 0; behind the eye: 1, always shown (as 0 is, standard)
      near_depth = near_clip[3] > 1e-3f ? std::clamp(near_clip[2] / near_clip[3], 0.0f, 1.0f)
                                        : (flight.reversed_depth ? 1.0f : 0.0f);
      // [acct2-bro] 2026-11-28 proven1128 (5): where the world's banded viewport puts that depth (0 stays 0: shown)
      if (near_depth > 0.0f) near_depth = worldband::Map(near_depth);
      // [acct2-bro] 2026-11-28 rz-on-popv: reversed (flight.reversed_depth), worldband::K() is 0 (the world camera's
      // depth runs backward, NoteWorld), so Map is the identity and the 1 behind the eye stands; the world band
      // there is rz's own [0, WorldShare()] = [0, 1 - kFrontDepth], already in the depth projected above
    }
    points[flight.placed.size()][0] = x;
    points[flight.placed.size()][1] = y;
    Placed placed{a.key, near_depth, {x, y}, {}};
    std::memcpy(placed.view_projection, v->view_projection, sizeof placed.view_projection);
    flight.placed.push_back(placed);
  }
  if (!unplaced.empty()) {  // no stale answer for a corona this frame can't place: the ray answers it at once
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const uint64_t key : unplaced) g_answers.erase(key);
  }
  if (flight.placed.empty()) return;
  flight.probe_frame = ngl_vk_probe_depth(points, static_cast<uint32_t>(flight.placed.size()));
  if (!flight.probe_frame) return;
  g_in_flight.push_back(std::move(flight));
  if (g_in_flight.size() > kKeptLists) g_in_flight.erase(g_in_flight.begin());
}
#else
void Send(uint64_t) {}
#endif

}  // namespace depthprobe

struct Geometry {
  uint32_t vertices = 0, vertex_start = 0, vertex_count = 0, vertex_bytes = 0, stride = 0, endian = 0;
  uint32_t indices = 0, index_start = 0, index_count = 0, index_bytes = 0, index_size = 2;
  int32_t position = -1;            // byte offsets in a vertex (-1: none)
  int32_t uv[3] = {-1, -1, -1};     // texture coordinates 0, 1 and 2 (side195: the terrain's second layer's)
  bool uv_half[3] = {false, false, false};  // as two 16-bit floats, else two floats
  int32_t color = -1;               // side195: the corners' color (D3DCOLOR; -1: none)
  uint32_t color_type = 0;          // oldclasses batch 12: its declared type (kDeclD3dColor for a D3DCOLOR)
  int32_t blend_weights = -1, blend_indices = -1;  // a skinned vertex's (offsets; -1: none)
  uint32_t blend_weights_type = 0, blend_indices_type = 0;
  int32_t normal = -1;              // side134: the normal's offset (-1: none) and its type
  uint32_t normal_type = 0;
  // oldclasses batch 2: the tangent and binormal (D3DDECLUSAGE 6 and 7, index 0), which cdWorld's dynamic-light
  // vertex shaders read (-1: none)
  int32_t tangent = -1, binormal = -1;
  uint32_t tangent_type = 0, binormal_type = 0;
  bool unindexed = false;           // pt1: drawn without an index buffer (corners 0 to n - 1, as the game's draw)
};

// Xbox 360 vertex element types (D3DDECLTYPE) and uses (D3DDECLUSAGE) read here.
constexpr uint32_t kDeclFloat2 = 0x2C23A5, kDeclFloat3 = 0x2A23B9, kDeclHalf2 = 0x2C235F;
// oldclasses batch 12: D3DDECLTYPE_D3DCOLOR (FMT_8_8_8_8 normalized, read as 0xAARRGGBB: x red), the type of every
// COLOR0 element in the game's own static declarations (6 in each program's image, none of another type)
constexpr uint32_t kDeclD3dColor = 0x182886;
constexpr uint32_t kUsagePosition = 0, kUsageBlendWeight = 1, kUsageBlendIndices = 2, kUsageNormal = 3,
                   kUsageTexcoord = 5, kUsageColor = 10;
constexpr uint32_t kUsageTangent = 6, kUsageBinormal = 7;  // oldclasses batch 2
// A type's low six bits are the GPU's vertex format; 0x100 marks a signed one, 0x200 one read as whole numbers.
constexpr uint32_t kFormat2_10_10_10 = 0x07, kFormat32_32_32Float = 0x39, kTypeSigned = 0x100, kTypeWhole = 0x200;

// =====================================================================================================================
// [rexglue-native thread2] 2026-12-01 tr8 debug lanes (all off by default; a private proof build's, not a landing's):
//   aba   the A-B-A detector (flicker1130/PATTERNS-B.md section D(a)) with the weapon lane's and the foliage lane's
//         fields (weapon-p1/WEAPON-TRACER.md, FOLIAGE.md section 10), views keyed by viewport rectangle (H9);
//   dual  the model light made both ways at the same take (cod3_ngl_model_light "game" and "old"), counted where
//         they differ;
//   n1    the N1 census (PATTERNS.md H5/P13b): lit draws with corners that have no normal, why, and their vertex
//         shader; and the lit draws whose eye way (mesh.frag's eye_w) is zero;
//   cube  C1-cube's proof switch: a gun pass whose material names no cube takes the level's own (WEAPON.md #19).
// Everything runs on the thread that builds the frame (SolidDraws, then Dump's end), so the tables take no lock; they
// are fixed arrays made once, and nothing is allocated per frame or per draw.
// =====================================================================================================================
namespace framekinds {
int Of(uint64_t frame);  // below (fk1): the frame's game updates, -1 if not known
}  // namespace framekinds

namespace tr8 {

uint64_t Mix(uint64_t h, uint64_t v) {  // a 64-bit mix of v into h (splitmix64's finalizer on the sum)
  uint64_t z = h + 0x9E3779B97F4A7C15ull + v;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
// A float quantized to 1/scale (a NaN or infinity to one value of its own), so tiny float noise isn't a change
int64_t Quantized(float v, float scale) {
  if (!std::isfinite(v)) return INT64_MIN;
  const double q = std::nearbyint(static_cast<double>(v) * scale);
  return q > 4e18 ? INT64_MAX : q < -4e18 ? INT64_MIN + 1 : static_cast<int64_t>(q);
}
uint64_t MixFloats(uint64_t h, const float* v, size_t n, float scale) {
  for (size_t i = 0; i < n; ++i) h = Mix(h, static_cast<uint64_t>(Quantized(v[i], scale)));
  return h;
}

// H9: a view is the player's part of the screen, by where its rectangle sits (top-left 0, top-right 1, bottom-left 2,
// bottom-right 3; a full-width half is 0 or 2, a full-height one 0 or 1), never the scenes' order, which renumbers
// whenever a scene is added before it. No rectangle (a single screen's one view): 0.
constexpr int kViews = 4;
int ViewOf(int32_t x, int32_t y, uint32_t width, uint32_t height) {
  if (!width || !height || !g_target_width || !g_target_height) return 0;
  const int64_t cx = int64_t{x} + width / 2, cy = int64_t{y} + height / 2;
  const bool narrow = uint64_t{width} * 2 <= uint64_t{g_target_width} + 1;
  const bool low = uint64_t{height} * 2 <= uint64_t{g_target_height} + 1;
  const int column = narrow && cx * 2 >= int64_t{g_target_width} ? 1 : 0;
  const int row = low && cy * 2 >= int64_t{g_target_height} ? 1 : 0;
  return row * 2 + column;
}
int ViewOf(const ngl_vk_mesh_draw& d) { return ViewOf(d.scissor_x, d.scissor_y, d.scissor_width, d.scissor_height); }

// A model light's hash (rows, point light, main light), 1/256 apart; 0 for none
uint32_t LightHash(const GameModelLight* light) {
  if (!light) return 0;
  uint64_t h = Mix(0x4C49u, light->main ? 1u : 2u);
  h = MixFloats(h, &light->rows[0][0], 27, 256.0f);
  h = MixFloats(h, light->point, 7, 256.0f);
  if (light->main) h = MixFloats(MixFloats(h, light->main_color, 3, 256.0f), light->main_way, 3, 256.0f);
  return static_cast<uint32_t>(h) | 1u;
}
// A draw's light as ngl_vk gets it (the lit flag, ambient, sun, more lights, point lights, rows), 1/256 apart
uint32_t DrawLightHash(const ngl_vk_mesh_draw& d) {
  uint64_t h = Mix(0x444Cu, d.lit);
  if (!d.lit) return static_cast<uint32_t>(h);
  h = MixFloats(h, d.ambient, 3, 256.0f);
  h = MixFloats(h, d.light_color, 3, 256.0f);
  h = MixFloats(h, d.light_direction, 3, 256.0f);
  h = Mix(h, d.extra_light_count);
  for (uint32_t k = 0; k < d.extra_light_count && k < 3; ++k) h = MixFloats(h, d.extra_light_color[k], 3, 256.0f);
  h = Mix(h, d.point_light_count & 0xFFFFu);
  for (uint32_t k = 0; k < (d.point_light_count & 0xFFFFu) && k < 2; ++k) h = MixFloats(h, d.point_light[k], 8, 256.0f);
  h = Mix(h, d.irradiance_rows);
  if (d.irradiance_rows == 9) h = MixFloats(h, &d.irradiance[0][0], 27, 256.0f);
  return static_cast<uint32_t>(h);
}

// ---------------------------------------------------------------------------------------------------------------------
// aba: the A-B-A detector. Each draw of a frame gets a stable identity (below) and a record per frame: present, its
// light (hash), its LOD (the mesh drawn; the tree's or the soldier's LOD index), its look (textures, the gun's cube,
// sampling, address and alpha tests: the weapon lane's and the foliage lane's fields) and its coverage (how many draws
// of it). Frame N-1 is judged when frame N comes: a field with f(N-2) == f(N) != f(N-1), or present in N-2 and N but
// not N-1 (or the reverse), is an event, with the frame kind of N-1 (its game updates), how long N-1 was on the
// screen (its own present to N's) and whether that view's camera stood still over the three.
// Identity (stable across frames; the game's objects are made anew each list, rn43c):
//   - a gun part (the front scene): (view, its model, its surface), the weapon lane's key;
//   - a skinned draw: (view, its soldier: pose_blend's model, else its model, its surface, its place to 32 units);
//   - another model's draw: (view, its model, its surface, its place to 1/8 unit): a static instance's own place;
//   - a draw with no model (the trees' parts, the effects' meshes): (view, its texture, its place to 1/8 unit);
//   - a grass patch: (view, its place in the world, c84.zw, to 1/8 unit).
// Doubt (README): the level record and the entity number + generation of PATTERNS-B D(a) aren't read here; a moving
// draw's identity moves with it, so it can't make an A-B-A of presence unless it goes back to the same place.
namespace aba {
enum Class : uint8_t { kStatic, kSkinned, kGun, kTree, kGrass, kClasses };
constexpr const char* kClassNames[kClasses] = {"static", "skinned", "gun", "tree/unsourced", "grass"};
enum Field : uint8_t { kGone, kMore, kLight, kLod, kLook, kCoverage, kFields };
constexpr const char* kFieldNames[kFields] = {"gone one frame", "one frame only", "light", "LOD", "look", "coverage"};
constexpr uint32_t kSlots = 1u << 16;  // records a table holds: (view, identity) pairs over three frames
constexpr uint32_t kProbes = 48;
struct Rec {
  uint32_t frame = 0;  // low 32 bits of the frame this is for (0: none)
  uint32_t light = 0, lod = 0, look = 0;
  uint16_t coverage = 0;
};
struct Entry {
  uint64_t key = 0;  // (view, identity); 0: empty
  uint8_t cls = 0;
  uint8_t view = 0;
  Rec rec[3];
};
struct FrameNote {
  uint64_t frame = 0;
  int64_t presented_us = 0;
  int kind = -1;
  uint32_t loads = 0;
  uint64_t camera[kViews] = {};
};
// The counts, by class x field x frame kind (0, 1, 2+, not known) x view x camera (still, moved)
uint64_t g_events[kClasses][kFields][4][kViews][2] = {};
uint64_t g_judged = 0, g_judged_by_kind[4] = {}, g_skipped = 0, g_table_full = 0, g_lines = 0;
uint64_t g_duration_bins[kFields][5] = {};  // the B frame's time on screen: < 10, 10-33, 33-100, 100-250, > 250 ms
double g_duration_most[kFields] = {};
Entry* g_table = nullptr;   // kSlots entries, made at the first use (once)
Entry* g_spare = nullptr;   // the same, for the compaction
uint32_t g_used = 0;
FrameNote g_frames[3];

// a frame's 32-bit stamp in a record (0: none; three frames in a row never share one)
uint32_t Stamp(uint64_t frame) { return static_cast<uint32_t>(frame) + 1u; }

bool On() { return REXCVAR_GET(cod3_debug_aba) > 0 && REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0; }

Entry* Find(uint64_t key, uint32_t frame32) {
  uint32_t at = static_cast<uint32_t>(Mix(key, 0)) & (kSlots - 1);
  Entry* stale = nullptr;
  for (uint32_t probe = 0; probe < kProbes; ++probe, at = (at + 1) & (kSlots - 1)) {
    Entry& e = g_table[at];
    if (e.key == key) return &e;
    if (e.key == 0) {
      Entry* slot = stale ? stale : &e;
      if (slot == &e) ++g_used;
      *slot = Entry{};
      slot->key = key;
      return slot;
    }
    bool live = false;
    for (const Rec& r : e.rec) live = live || (r.frame && frame32 - r.frame < 3);
    if (!live && !stale) stale = &e;
  }
  if (stale) {
    *stale = Entry{};
    stale->key = key;
    return stale;
  }
  ++g_table_full;
  return nullptr;
}

void Note(uint64_t frame, int view, Class cls, uint64_t identity, uint32_t light, uint32_t lod, uint32_t look) {
  const uint32_t frame32 = Stamp(frame);
  Entry* e = Find(Mix(identity, static_cast<uint64_t>(view)) | 1u, frame32);
  if (!e) return;
  e->cls = cls;
  e->view = static_cast<uint8_t>(view);
  Rec& r = e->rec[frame % 3];
  if (r.frame != frame32) {
    r = Rec{};
    r.frame = frame32;
    r.light = light, r.lod = lod, r.look = look;
  } else {  // a second draw of the same identity this frame: its fields join the first's, in either order
    r.light += light;
    r.lod += lod;
    r.look += look;
  }
  if (r.coverage < 0xFFFF) ++r.coverage;
}

// Keeps only the entries with a record of the last three frames, when the table is half full (linear, rare)
void Compact(uint64_t frame) {
  if (g_used < kSlots / 2) return;
  const uint32_t frame32 = Stamp(frame);
  std::swap(g_table, g_spare);
  for (uint32_t i = 0; i < kSlots; ++i) g_table[i] = Entry{};
  g_used = 0;
  for (uint32_t i = 0; i < kSlots; ++i) {
    const Entry& old = g_spare[i];
    bool live = false;
    for (const Rec& r : old.rec) live = live || (r.frame && frame32 - r.frame < 4);
    if (!old.key || !live) continue;
    if (Entry* e = Find(old.key, frame32)) {
      const uint64_t key = e->key;
      *e = old;
      e->key = key;
    }
  }
}

uint32_t LookHash(const ngl_vk_mesh_draw& d) {
  uint64_t h = Mix(0x4C4Fu, d.texture);
  h = Mix(h, d.metal_cube);  // the weapon lane's cube (#19, C1-cube)
  h = Mix(h, d.normal_map);
  h = Mix(h, d.specular_map);
  h = Mix(h, d.alpha);
#if defined(NGL_VK_DRAW_ADDRESS)
  h = Mix(h, d.address);
#endif
#if defined(NGL_VK_DRAW_SAMPLING)
  h = Mix(h, d.sampling_tag);
  for (uint8_t s : d.sampling) h = Mix(h, s);  // weapon-p1 C4: the mip, filter and anisotropy asked
#endif
#if defined(NGL_VK_DRAW_CUT)
  h = Mix(h, d.cut_func);  // the foliage lane's cut (drawcut)
  h = Mix(h, static_cast<uint64_t>(Quantized(d.cut_ref, 65536.0f)));
#endif
  return static_cast<uint32_t>(h);
}

uint64_t CameraHash(const ngl_vk_mesh_draw& d) { return MixFloats(0x4341u, d.view_projection, 16, 1000.0f); }

// The frame's draws (SolidDraws' with their sources in g_flicker_from, and the rest) and its grass views
void NoteDraws(const std::vector<ngl_vk_mesh_draw>& draws, uint64_t frame, FrameNote& note) {
  bool camera_known[kViews] = {};
  for (size_t i = 0; i < draws.size(); ++i) {
    const ngl_vk_mesh_draw& d = draws[i];
    const int view = ViewOf(d);
    const FlickerFrom* from = i < g_flicker_from.size() && g_flicker_from[i].object ? &g_flicker_from[i] : nullptr;
    Class cls = kTree;
    uint64_t id = 0;
    if (from && from->front) {
      cls = kGun;
      id = Mix(Mix(0x47u, from->model), from->surface);
    } else if (from && d.corners) {
      cls = kSkinned;
      id = Mix(Mix(Mix(0x53u, from->soldier ? from->soldier : from->model), from->surface),
               MixFloats(0, &d.world[12], 3, 1.0f / 32.0f));
    } else if (from) {
      cls = kStatic;
      id = Mix(Mix(Mix(0x4Du, from->model), from->surface), MixFloats(0, &d.world[12], 3, 8.0f));
    } else {
      id = Mix(Mix(0x54u, d.texture), MixFloats(0, &d.world[12], 3, 8.0f));
    }
    const uint32_t lod = static_cast<uint32_t>(Mix(d.mesh, from ? static_cast<uint64_t>(from->lod_index) : 0));
    Note(frame, view, cls, id, DrawLightHash(d), lod, LookHash(d));
    if (cls != kGun && !camera_known[view]) {
      camera_known[view] = true;
      note.camera[view] = CameraHash(d);
    }
  }
}
void NoteGrass(const ngl_vk_mesh_draw& part, const ngl_vk_grass_patch* patches, size_t count, uint64_t frame) {
  const int view = ViewOf(part);
  for (size_t k = 0; k < count; ++k) {
    const uint64_t id = MixFloats(0x4752u, &patches[k].place[2], 2, 8.0f);
    Note(frame, view, kGrass, id, 0, patches[k].index_count,
         static_cast<uint32_t>(Mix(patches[k].color_texture, patches[k].cell_texture)));
  }
}

int Bin(int updates) { return updates < 0 ? 3 : updates >= 2 ? 2 : updates; }

void Event(const Entry& e, Field field, uint64_t judged, const FrameNote& before, const FrameNote& at,
           const FrameNote& after, int view, bool still, double ms, const Rec* a, const Rec* b, const Rec* c) {
  ++g_events[e.cls][field][Bin(at.kind)][view][still ? 0 : 1];
  const int bin = ms < 10.0 ? 0 : ms < 33.0 ? 1 : ms < 100.0 ? 2 : ms < 250.0 ? 3 : 4;
  ++g_duration_bins[field][bin];
  g_duration_most[field] = std::max(g_duration_most[field], ms);
  if (g_lines >= static_cast<uint64_t>(REXCVAR_GET(cod3_debug_ngl_side_flicker))) return;
  ++g_lines;
  auto value = [field](const Rec* r) -> uint32_t {
    if (!r) return 0;
    return field == kLight ? r->light : field == kLod ? r->lod : field == kLook ? r->look : r->coverage;
  };
  REXLOG_INFO("cod3: ngl side: aba event frame {} (updates {} / {} / {}; on screen {:.1f} ms): view {} camera {}, {} "
              "{}, identity {:016X}: {:08X} / {:08X} / {:08X}",
              judged, before.kind, at.kind, after.kind, ms, view, still ? "still" : "moved", kClassNames[e.cls],
              kFieldNames[field], e.key, value(a), value(b), value(c));
}

void Summary(uint64_t frame) {
  std::string cells;
  for (int k = 0; k < kClasses; ++k) {
    for (int f = 0; f < kFields; ++f) {
      uint64_t still = 0, moved = 0, by_kind[4] = {}, by_view[kViews] = {};
      for (int u = 0; u < 4; ++u) {
        for (int v = 0; v < kViews; ++v) {
          still += g_events[k][f][u][v][0];
          moved += g_events[k][f][u][v][1];
          by_kind[u] += g_events[k][f][u][v][0] + g_events[k][f][u][v][1];
          by_view[v] += g_events[k][f][u][v][0] + g_events[k][f][u][v][1];
        }
      }
      if (!still && !moved) continue;
      cells += fmt::format("; {} {}: {} still, {} moved (updates 0/1/2+/?: {}/{}/{}/{}; views {}/{}/{}/{})",
                           kClassNames[k], kFieldNames[f], still, moved, by_kind[0], by_kind[1], by_kind[2],
                           by_kind[3], by_view[0], by_view[1], by_view[2], by_view[3]);
    }
  }
  std::string durations;
  for (int f = 0; f < kFields; ++f) {
    const uint64_t* b = g_duration_bins[f];
    if (b[0] + b[1] + b[2] + b[3] + b[4] == 0) continue;
    durations += fmt::format("; {}: {}/{}/{}/{}/{} (most {:.1f} ms)", kFieldNames[f], b[0], b[1], b[2], b[3], b[4],
                             g_duration_most[f]);
  }
  REXLOG_INFO("cod3: ngl side: aba whole log at frame {}: judged {} (updates 0/1/2+/?: {}/{}/{}/{}), skipped {} (a "
              "level load or a gap), table full {}; events{}; durations < 10 / 10-33 / 33-100 / 100-250 / > 250 ms{}",
              frame, g_judged, g_judged_by_kind[0], g_judged_by_kind[1], g_judged_by_kind[2], g_judged_by_kind[3],
              g_skipped, g_table_full, cells.empty() ? std::string(": none") : cells,
              durations.empty() ? std::string(": none") : durations);
}

// After the frame's draws are made (Dump, beside flicker::Note): this frame's records, then frame - 1 judged
template <typename GrassViews>
void Frame(const std::vector<ngl_vk_mesh_draw>& draws, const GrassViews& grass, uint64_t frame) {
  if (!On()) return;
  if (!g_table) {  // once: two tables of kSlots entries (72 bytes an entry: about 4.7 MB each)
    static std::vector<Entry> table(kSlots), spare(kSlots);
    g_table = table.data();
    g_spare = spare.data();
  }
  FrameNote& note = g_frames[frame % 3];
  note = FrameNote{};
  note.frame = frame;
  note.presented_us = std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::steady_clock::now().time_since_epoch()).count();
  note.kind = framekinds::Of(frame);
  note.loads = g_native_level_loads.load(std::memory_order_relaxed);
  NoteDraws(draws, frame, note);
  for (const auto& view : grass) {
    if (!view.patches.empty()) NoteGrass(view.part, view.patches.data(), view.patches.size(), frame);
  }
  if (frame < 2) return;
  const FrameNote& before = g_frames[(frame - 2) % 3];
  const FrameNote& at = g_frames[(frame - 1) % 3];
  if (before.frame != frame - 2 || at.frame != frame - 1 || before.loads != note.loads) {
    ++g_skipped;
    Compact(frame);
    return;
  }
  const uint64_t judged = frame - 1;
  ++g_judged;
  ++g_judged_by_kind[Bin(at.kind)];
  const double ms = static_cast<double>(note.presented_us - at.presented_us) / 1000.0;
  const uint32_t f0 = Stamp(frame - 2), f1 = Stamp(frame - 1), f2 = Stamp(frame);
  for (uint32_t i = 0; i < kSlots; ++i) {
    const Entry& e = g_table[i];
    if (!e.key) continue;
    const Rec* a = e.rec[(frame - 2) % 3].frame == f0 ? &e.rec[(frame - 2) % 3] : nullptr;
    const Rec* b = e.rec[(frame - 1) % 3].frame == f1 ? &e.rec[(frame - 1) % 3] : nullptr;
    const Rec* c = e.rec[frame % 3].frame == f2 ? &e.rec[frame % 3] : nullptr;
    const int view = e.view;
    const bool still = before.camera[view] == at.camera[view] && at.camera[view] == note.camera[view];
    if (a && c && !b) {
      Event(e, kGone, judged, before, at, note, view, still, ms, a, b, c);
    } else if (!a && !c && b) {
      Event(e, kMore, judged, before, at, note, view, still, ms, a, b, c);
    } else if (a && b && c) {
      if (a->light == c->light && b->light != a->light) {
        Event(e, kLight, judged, before, at, note, view, still, ms, a, b, c);
      }
      if (a->lod == c->lod && b->lod != a->lod) Event(e, kLod, judged, before, at, note, view, still, ms, a, b, c);
      if (a->look == c->look && b->look != a->look) Event(e, kLook, judged, before, at, note, view, still, ms, a, b, c);
      if (a->coverage == c->coverage && b->coverage != a->coverage) {
        Event(e, kCoverage, judged, before, at, note, view, still, ms, a, b, c);
      }
    }
  }
  const int every = REXCVAR_GET(cod3_debug_aba);
  if (every > 0 && g_judged % static_cast<uint64_t>(every) == 0) Summary(frame);
  Compact(frame);
}
}  // namespace aba

// ---------------------------------------------------------------------------------------------------------------------
// dual: with cod3_debug_dual_light, every lit model draw that asks for the game's light has it made both ways at the
// same take: the path that draws (cod3_ngl_model_light) and the other one (with "game", the light kept from the
// render job, GameLightFor, whose keeps are then made too; with "old", the port, takelight::Take, whose inputs are
// then read too). Nothing drawn changes. Counted per frame: the draws compared and those whose light differs (1/256
// apart), by kind: static (in the same place as the frame before), moving, entering the view (not drawn in it the
// frame before), and by view (H9's). A line every 1800 frames and the whole log's totals.
namespace dual {
enum Kind : uint8_t { kStatic, kMoving, kEntering, kKinds };
constexpr const char* kKindNames[kKinds] = {"static", "moving", "entering view"};
constexpr uint32_t kSlots = 1u << 15;
constexpr uint32_t kProbes = 32;
constexpr uint64_t kEvery = 1800;
struct Seen {
  uint64_t key = 0;  // (view, model, surface, place to 4 units)
  uint64_t frame = 0;
  float at[3] = {};
};
struct Totals {
  uint64_t frames = 0, compared = 0, differ = 0, one_side_none = 0, most_in_a_frame = 0;
  uint64_t compared_by_kind[kKinds] = {}, differ_by_kind[kKinds] = {};
  uint64_t compared_by_view[kViews] = {}, differ_by_view[kViews] = {};
};
Seen* g_seen = nullptr;
Totals g_window, g_whole;
uint64_t g_frame = 0, g_frame_differ = 0, g_window_start = 0;
bool g_game_drawing = false;

bool On() { return REXCVAR_GET(cod3_debug_dual_light) != 0; }

// The draw's kind, from the table of the draws seen (no allocation: the table is made once)
Kind KindOf(uint64_t key, const float at[3], uint64_t frame) {
  if (!g_seen) {
    static std::vector<Seen> seen(kSlots);
    g_seen = seen.data();
  }
  uint32_t slot = static_cast<uint32_t>(Mix(key, 1)) & (kSlots - 1);
  Seen* oldest = &g_seen[slot];
  for (uint32_t probe = 0; probe < kProbes; ++probe, slot = (slot + 1) & (kSlots - 1)) {
    Seen& s = g_seen[slot];
    if (s.key == key) {
      Kind kind = s.frame + 1 < frame ? kEntering : kStatic;
      if (kind == kStatic) {
        for (int i = 0; i < 3; ++i) kind = std::fabs(s.at[i] - at[i]) > 1e-3f ? kMoving : kind;
      }
      s.frame = frame;
      std::memcpy(s.at, at, sizeof s.at);
      return kind;
    }
    if (!s.key || s.frame + 2 < frame) {  // free, or not seen for two frames: taken
      s = Seen{key, frame, {at[0], at[1], at[2]}};
      return kEntering;
    }
    if (s.frame < oldest->frame) oldest = &s;
  }
  *oldest = Seen{key, frame, {at[0], at[1], at[2]}};  // (full here: the oldest gives way)
  return kEntering;
}

void Line(const char* what, const Totals& t, uint64_t frame) {
  std::string kinds, views;
  for (int k = 0; k < kKinds; ++k) {
    kinds += fmt::format("{}{} {}/{}", k ? ", " : "", kKindNames[k], t.differ_by_kind[k], t.compared_by_kind[k]);
  }
  for (int v = 0; v < kViews; ++v) {
    views += fmt::format("{}{}/{}", v ? ", " : "", t.differ_by_view[v], t.compared_by_view[v]);
  }
  REXLOG_INFO("cod3: ngl side: dual light {} at frame {} ({} drawing, {} computed beside it): {} frames, {} draws "
              "compared, {} differ ({:.2f} a frame, most {} in one), {} with a light on one side only; by kind "
              "(differ/compared) {}; by view {}",
              what, frame, g_game_drawing ? "\"game\"" : "\"old\"", g_game_drawing ? "\"old\"" : "\"game\"",
              t.frames, t.compared, t.differ, t.frames ? double(t.differ) / double(t.frames) : 0.0,
              t.most_in_a_frame, t.one_side_none, kinds, views);
}

void EndFrame(uint64_t next) {
  if (!g_frame) {
    g_frame = next;
    g_window_start = next;
    return;
  }
  for (Totals* t : {&g_window, &g_whole}) {
    ++t->frames;
    t->most_in_a_frame = std::max(t->most_in_a_frame, g_frame_differ);
  }
  g_frame_differ = 0;
  g_frame = next;
  if (next >= g_window_start + kEvery) {
    Line("(the last 1800 frames)", g_window, next);
    Line("whole log", g_whole, next);
    g_window = Totals{};
    g_window_start = next;
  }
}

// One lit model draw's two lights: drawn (the path in use) and other; a null light: that path has none for it
void Note(uint64_t frame, int view, uint32_t model, uint32_t surface, const float at[3], bool skinned,
          bool game_drawing, const GameModelLight* drawn, const GameModelLight* other) {
  if (frame != g_frame) EndFrame(frame);
  g_game_drawing = game_drawing;
  const uint64_t key =
      Mix(Mix(Mix(Mix(0x44u, static_cast<uint64_t>(view)), model), surface), MixFloats(0, at, 3, 0.25f));
  Kind kind = KindOf(key, at, frame);
  if (kind == kStatic && skinned) kind = kMoving;  // a skinned draw moves in place
  const uint32_t a = LightHash(drawn), b = LightHash(other);
  const bool differ = a != b;
  for (Totals* t : {&g_window, &g_whole}) {
    ++t->compared;
    ++t->compared_by_kind[kind];
    ++t->compared_by_view[view];
    if (!differ) continue;
    ++t->differ;
    ++t->differ_by_kind[kind];
    ++t->differ_by_view[view];
    if (!a || !b) ++t->one_side_none;
  }
  g_frame_differ += differ;
}
}  // namespace dual

// ---------------------------------------------------------------------------------------------------------------------
// n1: the N1 census (PATTERNS.md H5 and P13b C1). With cod3_debug_n1_census, each mesh made notes how many of its
// corners have no normal and why: (a) its vertex format has no NORMAL element, (b) a NORMAL of a type not read here
// (its type), (c) one read but left out by VertexNormal's length check (not finite, under 0.1 or over 2: ours). Each
// lit draw of such a mesh is then counted once per (vertex shader, declaration, case), with its vertex shader as the
// pass names it (+0xB0, the object beside rn50a's pixel shader at +0xB4: its literal block's first 32 words hashed,
// XXH64, the id a dump's block can be matched to; not the SDK's dump name, which hashes the microcode). Also counted:
// the lit draws whose world-view-projection has no w row (mesh.frag's eye_w zero: 1049's normalize(0) without
// perspective), split by whether a specular map is drawn. A line per new (shader, type, case), the first 64, and the
// totals every N frames.
namespace n1 {
constexpr uint32_t kMeshes = 1u << 14;
struct MeshNote {
  uint32_t mesh = 0;
  uint32_t no_element = 0, unread_type = 0, filtered = 0, corners = 0;
  uint32_t normal_type = 0;
};
MeshNote* g_meshes = nullptr;
std::mutex g_mutex;  // meshes are made on the frame builder's thread, but a load may make them elsewhere
uint64_t g_draws_a = 0, g_draws_b = 0, g_draws_c = 0, g_lit_draws = 0, g_eye_zero = 0, g_eye_zero_specular = 0;
uint64_t g_said_keys[64] = {};
uint32_t g_said = 0;
uint64_t g_last_frame = 0;

bool On() { return REXCVAR_GET(cod3_debug_n1_census) > 0; }

MeshNote* Slot(uint32_t mesh) {
  if (!g_meshes) {
    static std::vector<MeshNote> meshes(kMeshes);
    g_meshes = meshes.data();
  }
  return &g_meshes[mesh & (kMeshes - 1)];  // (ngl_vk numbers meshes from 1 up; one a slot until 16384 meshes)
}

// A mesh made: its corners' normals as VertexNormal took them
void NoteMesh(uint32_t mesh, uint32_t corners, uint32_t no_element, uint32_t unread_type, uint32_t filtered,
              uint32_t normal_type) {
  if (!mesh) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  MeshNote* note = Slot(mesh);
  *note = MeshNote{mesh, no_element, unread_type, filtered, corners, normal_type};
}

uint64_t VertexShaderId(uint8_t* base, uint32_t node) {
  const uint32_t technique = Pointer(node) && GrassReadable(node + 0x1C) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = Pointer(technique) && GrassReadable(technique + 0x0C) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!Pointer(pass) || !GrassReadable(pass + 0xB4)) return 0;
  const uint32_t shader = g::ReadU32(base, pass + 0xB0);
  if (!Pointer(shader) || !GrassReadable(shader + 0x1C)) return 0;
  const uint32_t block = g::ReadU32(base, shader + 0x18);
  if (!Pointer(block) || !GrassReadable(block + 4 * 31)) return 0;
  uint8_t bytes[128];
  for (uint32_t i = 0; i < 32; ++i) {
    const uint32_t w = g::ReadU32(base, block + 4 * i);
    std::memcpy(bytes + 4 * i, &w, 4);
  }
  return Xxh64(bytes, sizeof bytes);
}

// A lit draw (SolidDraws, after its light): counted when its mesh has corners without a normal, and its eye way
void NoteDraw(uint8_t* base, uint32_t node, const ngl_vk_mesh_draw& d, uint64_t frame) {
  if (!d.lit) return;
  ++g_lit_draws;
  float w[3];
  for (int row = 0; row < 3; ++row) {
    w[row] = 0.0f;
    for (int k = 0; k < 3; ++k) w[row] += d.world[4 * row + k] * d.view_projection[4 * k + 3];
  }
  if (w[0] == 0.0f && w[1] == 0.0f && w[2] == 0.0f) {
    ++g_eye_zero;
    g_eye_zero_specular += d.specular_map ? 1 : 0;
  }
  MeshNote note;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const MeshNote* slot = Slot(d.mesh);
    if (slot->mesh == d.mesh) note = *slot;
  }
  if (note.mesh && (note.no_element || note.unread_type || note.filtered)) {
    const char kase = note.no_element ? 'a' : note.unread_type ? 'b' : 'c';
    (kase == 'a' ? g_draws_a : kase == 'b' ? g_draws_b : g_draws_c)++;
    const uint64_t shader = VertexShaderId(base, node);
    const uint64_t key = Mix(Mix(shader, note.normal_type), static_cast<uint64_t>(kase));
    bool said = false;
    for (uint32_t i = 0; i < g_said; ++i) said = said || g_said_keys[i] == key;
    if (!said && g_said < 64) {
      g_said_keys[g_said++] = key;
      REXLOG_INFO("cod3: ngl side: n1 frame {}: lit draw of mesh {} with corners without a normal: case ({}) {}; "
                  "vertex shader block {:016X}; NORMAL element {} type {:06X}; corners {} (a {}, b {}, c {}); "
                  "specular map {}",
                  frame, d.mesh, kase,
                  kase == 'a'   ? "no NORMAL in its declaration"
                  : kase == 'b' ? "a NORMAL type not read"
                                : "read, left out by our length check",
                  shader, note.no_element ? "absent" : "present", note.normal_type, note.corners, note.no_element,
                  note.unread_type, note.filtered, d.specular_map ? "yes" : "no");
    }
  }
  const int every = REXCVAR_GET(cod3_debug_n1_census);
  if (every > 0 && frame >= g_last_frame + static_cast<uint64_t>(every)) {
    g_last_frame = frame;
    REXLOG_INFO("cod3: ngl side: n1 totals at frame {}: {} lit draws; with corners without a normal: (a) {}, (b) {}, "
                "(c) {}; eye way zero (no perspective) {} ({} with a specular map)",
                frame, g_lit_draws, g_draws_a, g_draws_b, g_draws_c, g_eye_zero, g_eye_zero_specular);
  }
}
}  // namespace n1

// ---------------------------------------------------------------------------------------------------------------------
// cube: C1-cube's proof switch (cod3_debug_weapon_level_cube, off by default). A gun pass whose material names no cube
// (the M1 Garand's) is lent the last cube another draw named (LentCubes, rn51b): the native draw order decides
// which, and all views share it (#19). The game draws the Garand with forrest_hdr, the cube the other gun parts in its
// scene name (RENDER-NOTES 4911-4919). With the switch on, the lent cube is the first cube a front-scene (gun) draw
// names beside a normal map after a level load, kept for the whole level: the same on every frame and every view.
namespace cube {
uint32_t g_cube = 0, g_loads = ~0u;
bool On() { return REXCVAR_GET(cod3_debug_weapon_level_cube); }
// A front draw named a cube (guest texture) beside its normal map
void Offer(uint32_t cube) {
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (loads == g_loads && g_cube) return;
  g_loads = loads;
  g_cube = cube;
  REXLOG_INFO("cod3: ngl side: C1-cube: the level's gun cube is {:08X} (the first a gun part named, level load {})",
              cube, loads);
}
// The level's gun cube, 0 when none was named since the last level load
uint32_t Level() {
  return g_loads == g_native_level_loads.load(std::memory_order_relaxed) ? g_cube : 0;
}
}  // namespace cube

}  // namespace tr8
// =====================================================================================================================

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
