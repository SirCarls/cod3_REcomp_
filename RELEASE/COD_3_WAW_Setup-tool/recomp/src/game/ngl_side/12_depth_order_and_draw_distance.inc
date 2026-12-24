// ngl_side/12_depth_order_and_draw_distance.inc: part 12 of 33 of ngl_side.cpp, 1108 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [acct2-bro] 2026-11-28 tents1128 rz: cod3_debug_depth_order (debug, off by default). On a frame it names: does the
// native depth keep two points a little apart along the view in the order their exact depth has? One on the terrain
// (a world-space draw: no world matrix) and one on the placed model nearest it, 1/1024 to 4 units farther, both
// ways round, by the eye's distance; beside it the same for the game's own matrix through float math into its
// D24FS8 depth. On the CPU, from this frame's matrices as ngl_vk and the GPU take them: push_mesh_draw's fold in
// floats, fused multiply-adds for the vertex, z / w in floats, D32_SFLOAT. A tie counts as wrong (it passes both
// ways).
namespace depthorder {

struct Cam {
  float raw[16];     // the scene's own view-projection, as read
  float native[16];  // SceneCamera's (the draws' until something after it changes them)
  bool reversed;     // the game's depth backward (near 1)
};
thread_local std::vector<Cam> t_cams;  // SceneCamera's this frame (Count clears them)

int Every() { return REXCVAR_GET(cod3_debug_depth_order); }
bool Armed() { return Every() > 0; }

void Record(const float raw[16], const float native[16], bool reversed) {
  if (t_cams.size() >= 64) return;
  for (const Cam& c : t_cams) {
    if (std::memcmp(c.native, native, sizeof c.native) == 0) return;
  }
  Cam c{};
  std::memcpy(c.raw, raw, sizeof c.raw);
  std::memcpy(c.native, native, sizeof c.native);
  c.reversed = reversed;
  t_cams.push_back(c);
}

// The depth (2) and w (3) columns of world x view-projection, summed in floats in push_mesh_draw's order
void Fold(const float* world, const float* vp, float m[16]) {
  for (int row = 0; row < 4; ++row) {
    for (int column = 2; column < 4; ++column) {
      float sum = row == 3 ? vp[12 + column] : 0.0f;
      for (int k = 0; k < 3; ++k) sum += world[row * 4 + k] * vp[k * 4 + column];
      m[row * 4 + column] = sum;
    }
  }
}

// A point's z / w through a folded matrix: the vertex shader's fused multiply-adds, then the divide, in floats
float Depth(const float m[16], const float p[3]) {
  const float z = std::fma(p[0], m[2], std::fma(p[1], m[6], std::fma(p[2], m[10], m[14])));
  const float w = std::fma(p[0], m[3], std::fma(p[1], m[7], std::fma(p[2], m[11], m[15])));
  return z / w;
}

// Xenos D24FS8, the game's depth: 20 mantissa bits, a 4-bit exponent (taken as rounded to the nearest)
float D24FS8(float v) {
  if (!(v > 0.0f)) return v;
  int e = 0;
  const double m = std::frexp(static_cast<double>(v), &e);  // v = m 2^e, m in [0.5, 1)
  if (e - 1 < -15) return static_cast<float>(std::nearbyint(static_cast<double>(v) * 0x1p35) * 0x1p-35);
  return static_cast<float>(std::ldexp(std::nearbyint(m * 0x1p21), e - 21));
}

// The view depth (clip w) of a point through the game's matrix, in doubles
double ExactW(const float vp[16], const double p[3]) {
  return p[0] * vp[3] + p[1] * vp[7] + p[2] * vp[11] + vp[15];
}
double ExactZ(const float vp[16], const double p[3]) {
  return p[0] * vp[2] + p[1] * vp[6] + p[2] * vp[10] + vp[14];
}

bool SameZW(const float* a, const float* b) {
  for (int k : {2, 3, 6, 7, 10, 11, 14, 15}) {
    if (std::memcmp(a + k, b + k, sizeof(float)) != 0) return false;
  }
  return true;
}

bool Terrain(const float* w) {
  for (int k = 0; k < 16; ++k) {
    if (w[k] != (k % 5 == 0 ? 1.0f : 0.0f)) return false;
  }
  return true;
}

template <typename Draws>
void Count(const Draws& draws, uint64_t frame) {
  const int every = Every();
  if (every <= 0 || frame % static_cast<uint64_t>(every) != 0 || t_cams.empty()) {
    t_cams.clear();
    return;
  }
  size_t best = 0, best_count = 0;  // the camera most draws carry: the world's
  for (size_t c = 0; c < t_cams.size(); ++c) {
    size_t n = 0;
    for (const auto& d : draws) n += SameZW(d.view_projection, t_cams[c].native) ? 1 : 0;
    if (n > best_count) best = c, best_count = n;
  }
  const Cam cam = t_cams[best];
  t_cams.clear();
  if (best_count == 0) return;
  std::vector<size_t> models;
  size_t terrain_draws = 0;
  for (size_t i = 0; i < draws.size(); ++i) {
    if (!SameZW(draws[i].view_projection, cam.native)) continue;
    if (Terrain(draws[i].world)) ++terrain_draws;
    else models.push_back(i);
  }
  // the eye, where the game's x, y and w are 0 (rebase::Note's way)
  const float* r = cam.raw;
  const double a[3][3] = {{r[0], r[1], r[3]}, {r[4], r[5], r[7]}, {r[8], r[9], r[11]}};
  const double b[3] = {-r[12], -r[13], -r[15]};
  double co[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
      co[i][j] = a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1];
    }
  }
  const double det = a[0][0] * co[0][0] + a[0][1] * co[0][1] + a[0][2] * co[0][2];
  if (!(std::fabs(det) > 1e-12)) return;
  double eye[3], fwd[3] = {r[3], r[7], r[11]}, right[3] = {r[0], r[4], r[8]}, up[3] = {r[1], r[5], r[9]};
  for (int j = 0; j < 3; ++j) eye[j] = (b[0] * co[j][0] + b[1] * co[j][1] + b[2] * co[j][2]) / det;
  auto unit = [](double v[3]) {
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0.0) v[0] /= l, v[1] /= l, v[2] /= l;
  };
  unit(fwd);
  for (double* v : {right, up}) {  // less their part along the view
    const double along = v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2];
    for (int k = 0; k < 3; ++k) v[k] -= along * fwd[k];
    unit(v);
  }
  constexpr double kEdges[7] = {0.0, 1000.0, 2500.0, 4000.0, 6000.0, 7500.0, 1e30};
  constexpr double kGaps[5] = {1.0 / 1024.0, 1.0 / 64.0, 0.125, 1.0, 4.0};
  uint64_t n[6][5] = {}, native_wrong[6][5] = {}, game_wrong[6][5] = {};
  const bool native_reversed = ReversedDepth();
  static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  float terrain_native[16] = {}, terrain_game[16] = {};
  Fold(kIdentity, cam.native, terrain_native);
  Fold(kIdentity, cam.raw, terrain_game);
  struct Vertex {
    float at[3];       // as the draw's vertex buffer holds it (its own space)
    double world[3];   // where that is, exactly
    const float* native;  // the folded matrices it is drawn through
    const float* game;
  };
  for (int sx = -2; sx <= 2; ++sx) {
    for (int sy = -1; sy <= 1; ++sy) {
      double dir[3];
      for (int k = 0; k < 3; ++k) dir[k] = fwd[k] + 0.3 * sx * right[k] + 0.3 * sy * up[k];
      unit(dir);
      for (double distance = 125.0; distance < 10000.0; distance += 125.0) {
        double x[3];
        for (int k = 0; k < 3; ++k) x[k] = eye[k] + distance * dir[k];
        const float xf[3] = {static_cast<float>(x[0]), static_cast<float>(x[1]), static_cast<float>(x[2])};
        const double xe[3] = {xf[0], xf[1], xf[2]};
        const double w_x = ExactW(cam.raw, xe), g_x = ExactZ(cam.raw, xe) / w_x;
        if (!(w_x > 1.0) || !(g_x > 0.0 && g_x < 1.0)) continue;  // behind the eye or past the far plane
        int band = 0;
        while (band < 5 && w_x >= kEdges[band + 1]) ++band;
        // the placed model nearest the point, and its own space
        const auto* model = static_cast<const ngl_vk_mesh_draw*>(nullptr);
        double best_d2 = 1e300;
        for (size_t i : models) {
          const float* t = draws[i].world + 12;
          const double d2 = (t[0] - xe[0]) * (t[0] - xe[0]) + (t[1] - xe[1]) * (t[1] - xe[1]) +
                            (t[2] - xe[2]) * (t[2] - xe[2]);
          if (d2 < best_d2) best_d2 = d2, model = &draws[i];
        }
        double inv[3][3] = {};
        float model_native[16] = {}, model_game[16] = {};
        if (model) {
          const float* m = model->world;
          const double ra[3][3] = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}};
          double c2[3][3];
          for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
              const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
              c2[i][j] = ra[i1][j1] * ra[i2][j2] - ra[i1][j2] * ra[i2][j1];
            }
          }
          const double d = ra[0][0] * c2[0][0] + ra[0][1] * c2[0][1] + ra[0][2] * c2[0][2];
          if (std::fabs(d) > 1e-12) {
            for (int i = 0; i < 3; ++i)
              for (int j = 0; j < 3; ++j) inv[i][j] = c2[j][i] / d;  // row vectors: local = (world - t) inv
            Fold(m, model->view_projection, model_native);
            Fold(m, cam.raw, model_game);
          } else {
            model = nullptr;
          }
        }
        auto on_terrain = [&](const double p[3]) {
          Vertex v{};
          for (int k = 0; k < 3; ++k) v.at[k] = static_cast<float>(p[k]), v.world[k] = v.at[k];
          v.native = terrain_native;
          v.game = terrain_game;
          return v;
        };
        auto on_model = [&](const double p[3]) {
          if (!model) return on_terrain(p);
          const float* m = model->world;
          Vertex v{};
          for (int j = 0; j < 3; ++j) {
            double s = 0.0;
            for (int i = 0; i < 3; ++i) s += (p[i] - m[12 + i]) * inv[i][j];
            v.at[j] = static_cast<float>(s);
          }
          for (int j = 0; j < 3; ++j) {
            v.world[j] = m[12 + j];
            for (int i = 0; i < 3; ++i) v.world[j] += static_cast<double>(v.at[i]) * m[4 * i + j];
          }
          v.native = model_native;
          v.game = model_game;
          return v;
        };
        for (int g = 0; g < 5; ++g) {
          double q[3];
          for (int k = 0; k < 3; ++k) q[k] = xe[k] + kGaps[g] * fwd[k];
          const Vertex pairs[2][2] = {{on_terrain(xe), on_model(q)}, {on_model(xe), on_terrain(q)}};
          for (const auto& pair : pairs) {
            const Vertex &front = pair[0], &back = pair[1];  // (not near / far: windows.h's macros)
            if (!(ExactW(cam.raw, back.world) > ExactW(cam.raw, front.world))) continue;  // rounded out of order
            ++n[band][g];
            const float dn = Depth(front.native, front.at), df = Depth(back.native, back.at);
            if (!(native_reversed ? df < dn : df > dn)) ++native_wrong[band][g];
            const float gn = D24FS8(Depth(front.game, front.at)), gf = D24FS8(Depth(back.game, back.at));
            if (!(cam.reversed ? gf < gn : gf > gn)) ++game_wrong[band][g];
          }
        }
      }
    }
  }
  static const char* const kBands[6] = {"under 1000", "1000-2500", "2500-4000", "4000-6000", "6000-7500",
                                        "7500 on"};
  for (int band = 0; band < 6; ++band) {
    if (!n[band][0]) continue;
    REXLOG_INFO("cod3: ngl side: depth order frame {} ({} depth; {} draws on the world's camera, {} terrain, {} "
                "models): eye distance {}: {} pairs a gap; wrong at 1/1024 1/64 1/8 1 4 units: native {} {} {} {} "
                "{}, the game's (float math, D24FS8) {} {} {} {} {}",
                frame, native_reversed ? "reversed" : "standard", best_count, terrain_draws, models.size(),
                kBands[band], n[band][0], native_wrong[band][0], native_wrong[band][1], native_wrong[band][2],
                native_wrong[band][3], native_wrong[band][4], game_wrong[band][0], game_wrong[band][1],
                game_wrong[band][2], game_wrong[band][3], game_wrong[band][4]);
  }
}

}  // namespace depthorder

// [rexglue-native] 2026-11-09 split screen (SplitPart, below, reads it from a scene): a projection's part of the
// picture. A split-screen player's projection puts that player's view in its part of the screen: its row 2's x and y
// (elements 8 and 9; w from element 11) are the part's center in clip space, 0.5 from the middle across a split, 0
// across a whole side. Returns the part (left, top, right, bottom, from the picture's top-left corner, 0 to 1) and true
// for a split view; false for a whole-screen one (one player, every campaign scene).
// [rexglue-native thread2] 2026-12-08 drawdist part 2: split out of SplitPart (the same steps), so drawdist::For can
// tell a view's player from the projection it is given.
bool PartOfProjection(float p8, float p9, float p11, float part[4]) {
  const float w = p11;
  float cx = p8, cy = p9;
  if (!std::isfinite(w) || !std::isfinite(cx) || !std::isfinite(cy) || std::fabs(w) < 1e-6f) return false;
  cx /= w;
  cy /= w;
  auto side = [](float c, bool& split) {  // a split side: 0.5 from the middle; a whole side: 0
    split = std::fabs(std::fabs(c) - 0.5f) < 0.02f;
    return split || std::fabs(c) < 0.02f;
  };
  bool split_x = false, split_y = false;
  if (!side(cx, split_x) || !side(cy, split_y) || !(split_x || split_y)) return false;
  const float half_x = split_x ? 0.5f : 1.0f, half_y = split_y ? 0.5f : 1.0f;
  // clip space (x right, y up, -1 to 1) to the picture's (from the top-left corner, 0 to 1)
  part[0] = (cx - half_x + 1.0f) * 0.5f;
  part[1] = (1.0f - (cy + half_y)) * 0.5f;
  part[2] = (cx + half_x + 1.0f) * 0.5f;
  part[3] = (1.0f - (cy - half_y)) * 0.5f;
  return true;
}

// [rexglue-native thread2] 2026-12-08 drawdist: cod3_native_draw_distance (its definition). The native far plane,
// latched once a frame (Latch, before any camera is made) so every reader of one frame's cameras moves it alike. For
// a world view (a plain perspective whose far plane is this frame's, the game's 0x825CDA6C / cod3mp 0x825D68B8: each
// split-screen player's world scene; not the gun's scene, far 128, nor a shadow's) the depth column of the
// projection becomes alpha x itself + beta x the w column, which keeps the near plane's depth and puts the far
// plane's depth at scale x F (DRAWDIST.md section 3 has the algebra and its check). Guest memory is only read here.
// [rexglue-native thread2] 2026-12-08 drawdist part 2 (DRAWDIST.md section 10): the scale is the view's own player's.
// A view is told by its part of the picture (PartOfProjection, the game's own identity of a view, as P16's ViewSlot
// and ssview's split cameras), and a part's player by the game's layout of each local client (cod3mp 0x82C7A31C +
// client x 3208, as ultrawide.cpp's MpLayout: 3 / 4 the top / bottom half, 5-8 the quarters top left, top right,
// bottom left, bottom right; hud_area.h LayoutRect). Every layout is a half or a quarter, so the latch keeps one scale
// per quarter of the picture (a half gives both its quarters its player's), and the same table gives ngl_vk the
// models' fade by quarter (ngl_vk_set_far_fade_models_quarters): each view's camera and fade come from one number.
// A whole-screen view (one player, the campaign) is player 1's. Nothing the game reads is changed: the layouts and the
// local player count are only read.
namespace drawdist {
#if defined(COD3_MP)
constexpr uint32_t kFrameFar = 0x825D68B8;  // limits::kZFar, cod3mp's twin
constexpr uint32_t kLocalPlayers = 0x82BCC878;  // local players in the match (ultrawide.cpp kMpLocalPlayers)
constexpr uint32_t kClientLayout = 0x82C7A31C, kClientLayoutStride = 3208;  // ultrawide.cpp kMpClientLayout
#else
constexpr uint32_t kFrameFar = 0x825CDA6C;  // limits::kZFar: the frame's far plane (0x82430210: r_zfar, 8192 when 0)
#endif
constexpr int kPlayers = 4, kQuarters = 4;  // the quarters: 0 top left, 1 top right, 2 bottom left, 3 bottom right
// This frame's (Latch), read by every thread that makes a camera: each player's scale, each quarter's player (-1:
// none, player 1's scale) and layout, whether the frame is split and whether any scale is above 1. One field at a
// time: a reader that meets a change mid-way gets one frame of a mix, as part 1's latch could (rebase::Note's memcmp
// then skips that camera's rebase for that frame, by its own guard).
std::atomic<float> g_player_scale[kPlayers] = {1.0f, 1.0f, 1.0f, 1.0f};
std::atomic<int> g_quarter_player[kQuarters] = {-1, -1, -1, -1};
std::atomic<uint32_t> g_quarter_layout[kQuarters] = {0, 0, 0, 0};
std::atomic<bool> g_split{false}, g_any{false};
std::atomic<int> g_view_lines{0};
constexpr int kMostViewLines = 400;
std::atomic<uint64_t> g_view_logged[kQuarters + 1] = {};  // cod3_debug_draw_distance: each view's last line (0: none)

// Player 1's (the whole screen's)
float Scale() { return g_player_scale[0].load(std::memory_order_relaxed); }
float PlayerScale(int player) {
  return player >= 0 && player < kPlayers ? g_player_scale[player].load(std::memory_order_relaxed) : Scale();
}
// The scale of a quarter of the picture (its player's; player 1's when no local client's layout has it)
float QuarterScale(int quarter) {
  const int player = quarter >= 0 && quarter < kQuarters ? g_quarter_player[quarter].load(std::memory_order_relaxed)
                                                         : -1;
  return PlayerScale(player >= 0 ? player : 0);
}
bool Split() { return g_split.load(std::memory_order_relaxed); }
// The quarter a split view's part starts in (its top-left corner): a half's first quarter, a quarter's own
int QuarterOf(const float part[4]) { return (part[0] >= 0.25f ? 1 : 0) + (part[1] >= 0.25f ? 2 : 0); }

float ScaleOfText(const std::string& asked, float otherwise) {
  if (asked.empty()) return otherwise;  // players 2 to 4: empty is player 1's
  const int percent = std::atoi(asked.c_str());
  return percent > 100 && percent <= 400 ? static_cast<float>(percent) / 100.0f : 1.0f;
}

void Latch(uint8_t* base) {
  float scale[kPlayers];
  scale[0] = ScaleOfText(REXCVAR_GET(cod3_native_draw_distance), 1.0f);  // (never empty: not an allowed value)
#if defined(COD3_MP)
  scale[1] = ScaleOfText(REXCVAR_GET(cod3_native_draw_distance_p2), scale[0]);
  scale[2] = ScaleOfText(REXCVAR_GET(cod3_native_draw_distance_p3), scale[0]);
  scale[3] = ScaleOfText(REXCVAR_GET(cod3_native_draw_distance_p4), scale[0]);
#else
  scale[1] = scale[2] = scale[3] = scale[0];  // the campaign has one player
#endif
  int quarter_player[kQuarters] = {-1, -1, -1, -1};
  uint32_t quarter_layout[kQuarters] = {0, 0, 0, 0};
  bool split = false;
#if defined(COD3_MP)
  const uint32_t players = g::ReadU32(base, kLocalPlayers);
  for (uint32_t client = 0; players >= 2 && players <= 4 && client < players; ++client) {
    const uint32_t layout = g::ReadU32(base, kClientLayout + client * kClientLayoutStride);
    // the quarters a layout covers (bit q: quarter q)
    const uint32_t covers = layout == 3 ? 0x3u : layout == 4 ? 0xCu : layout >= 5 && layout <= 8 ? 1u << (layout - 5)
                                                                                                  : 0u;
    for (int q = 0; q < kQuarters; ++q) {
      if (!(covers & (1u << q))) continue;
      quarter_player[q] = static_cast<int>(client);
      quarter_layout[q] = layout;
      split = true;
    }
  }
#else
  (void)base;
#endif
  bool any = false;
  for (int p = 0; p < kPlayers; ++p) {
    g_player_scale[p].store(scale[p], std::memory_order_relaxed);
    any |= scale[p] > 1.0f;
  }
  for (int q = 0; q < kQuarters; ++q) {
    g_quarter_player[q].store(quarter_player[q], std::memory_order_relaxed);
    g_quarter_layout[q].store(quarter_layout[q], std::memory_order_relaxed);
  }
  g_split.store(split, std::memory_order_relaxed);
  g_any.store(any, std::memory_order_relaxed);
}

// cod3_debug_draw_distance: a world view's native far plane, when it changes (view: a quarter, or kQuarters for the
// whole screen). Any thread; the line names the player, the layout, the scale, the game's far plane and the native one.
void NoteView(int view, int player, uint32_t layout, double scale, double game_far) {
  if (!REXCVAR_GET(cod3_debug_draw_distance) || view < 0 || view > kQuarters) return;
  const uint64_t key = (uint64_t(uint32_t(player + 1)) << 56) ^ (uint64_t(layout & 0xFF) << 48) ^
                       (uint64_t(uint32_t(std::lround(scale * 100.0))) << 32) ^
                       uint64_t(uint32_t(std::lround(game_far)));
  if (g_view_logged[view].exchange(key, std::memory_order_relaxed) == key) return;
  if (g_view_lines.fetch_add(1, std::memory_order_relaxed) >= kMostViewLines) return;
  static constexpr const char* kViewNames[kQuarters + 1] = {"top left", "top right", "bottom left", "bottom right",
                                                           "whole screen"};
  const char* name = layout == 3 ? "top half" : layout == 4 ? "bottom half" : kViewNames[view];
  REXLOG_INFO("cod3: drawdist: view {} (player {}, layout {}): native far plane {:.0f} = x{:.2f} the game's {:.0f}",
              name, player + 1, layout, scale * game_far, scale, game_far);
}

struct Remap {
  bool on = false;
  double alpha = 1.0, beta = 0.0;  // the new depth column: alpha x the old one + beta x the w column
};

Remap For(uint8_t* base, const float projection[16]) {
  Remap r;
  if (!g_any.load(std::memory_order_relaxed)) return r;  // every player at "100": nothing is made, as before
  // the view's player, by its part of the picture (a whole-screen view, or a part no layout has: player 1's)
  int view = kQuarters, player = 0;
  uint32_t layout = 0;
  float part[4];
  if (Split() && PartOfProjection(projection[8], projection[9], projection[11], part)) {
    view = QuarterOf(part);
    player = std::max(g_quarter_player[view].load(std::memory_order_relaxed), 0);
    layout = g_quarter_layout[view].load(std::memory_order_relaxed);
  }
  const double scale = PlayerScale(player);
  const double p10 = projection[10], p14 = projection[14], p11 = projection[11], p15 = projection[15];
  // a plain perspective only: depth and w from the view depth alone (p2 p6 p3 p7 0, p15 0)
  const double size = std::fabs(p10) + std::fabs(p14) + std::fabs(p11);
  if (!(size > 0.0) || std::fabs(projection[2]) + std::fabs(projection[6]) + std::fabs(projection[3]) +
                               std::fabs(projection[7]) + std::fabs(p15) > 1e-6 * size) {
    return r;
  }
  // near and far as NearPlane and FarPlane read them: where depth is 1 (p14 / (p11 - p10)) and 0 (-p14 / p10)
  double n = 0.0, f = 0.0;
  for (const double z : {p11 != p10 ? p14 / (p11 - p10) : 0.0, p10 != 0.0 ? -p14 / p10 : 0.0}) {
    if (!std::isfinite(z) || !(z > 0.0)) continue;
    n = n == 0.0 ? z : std::min(n, z);
    f = std::max(f, z);
  }
  if (!(n > 0.0) || !(f > n)) return r;
  const double frame_far = g::ReadF32(base, kFrameFar);
  if (!(frame_far > 0.0) || std::fabs(f - frame_far) > 1e-3 * frame_far) return r;  // not a world view
  NoteView(view, player, layout, scale, f);  // drawdist part 2 (debug, off): this view's far plane
  if (!(scale > 1.0)) return r;  // this view's player at "100": nothing is made, as before
  const auto depth = [&](double d) { return (p10 * d + p14) / (p11 * d + p15); };
  const double dn = depth(n), df = depth(f), g_far = scale * f;
  // depth'(n) = depth(n) and depth'(g_far) = depth(f), w unchanged
  const double q10 = (df * (p11 * g_far + p15) - dn * (p11 * n + p15)) / (g_far - n);
  const double q14 = dn * (p11 * n + p15) - q10 * n;
  const double det = p10 * p15 - p14 * p11;
  if (!(std::fabs(det) > 0.0)) return r;
  r.alpha = (q10 * p15 - q14 * p11) / det;
  r.beta = (p10 * q14 - p14 * q10) / det;
  r.on = std::isfinite(r.alpha) && std::isfinite(r.beta);
  return r;
}

void Apply(const Remap& r, float m[16]) {
  for (int row = 0; row < 4; ++row) {
    m[4 * row + 2] = static_cast<float>(r.alpha * m[4 * row + 2] + r.beta * m[4 * row + 3]);
  }
}
void Apply(const Remap& r, double m[16]) {
  for (int row = 0; row < 4; ++row) m[4 * row + 2] = r.alpha * m[4 * row + 2] + r.beta * m[4 * row + 3];
}

// The scene's projection with the native far plane (WorldDepthOf, rebase::Note)
Remap ForScene(uint8_t* base, uint32_t scene) {
  float projection[16];
  for (uint32_t k = 0; k < 16; ++k) projection[k] = g::ReadF32(base, scene + kSceneProjection + 4 * k);
  return For(base, projection);
}
}  // namespace drawdist

bool SceneCamera(uint8_t* base, uint32_t scene, float view_projection[16], bool* reversed) {
  float projection[16];
  float sum = 0.0f;
  for (uint32_t k = 0; k < 16; ++k) {
    view_projection[k] = g::ReadF32(base, scene + kSceneViewProjection + 4 * k);
    projection[k] = g::ReadF32(base, scene + kSceneProjection + 4 * k);
    if (!std::isfinite(view_projection[k]) || !std::isfinite(projection[k])) return false;
    sum += std::fabs(view_projection[k]);
  }
  if (const drawdist::Remap remap = drawdist::For(base, projection); remap.on) {  // drawdist
    drawdist::Apply(remap, projection);
    drawdist::Apply(remap, view_projection);
  }
  if (sum == 0.0f) return false;
  // the w column (Direct3D row-vector: element [row][column] is at 4 * row + column) moves with the position
  if (std::fabs(view_projection[3]) + std::fabs(view_projection[7]) + std::fabs(view_projection[11]) < 1e-6f) {
    return false;
  }
  auto depth = [&projection](float z) {
    const float w = z * projection[11] + projection[15];
    return (z * projection[10] + projection[14]) / (w != 0.0f ? w : 1.0f);
  };
  *reversed = depth(1000.0f) < depth(10.0f);
  // [acct2-bro] 2026-11-28 tents1128 rz: cod3_debug_depth_order: the game's own matrix beside what is made of it
  float raw[16];
  const bool noting = depthorder::Armed();
  if (noting) std::memcpy(raw, view_projection, sizeof raw);
  if (ReversedDepth()) {
    // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth. ngl_vk keeps the game's convention (near 1):
    // a backward row passes through, a forward one is turned over (w - z), and either is scaled into the world's share
    // [0, WorldShare()] (the front squeeze, SolidDraws, moves the gun's scene above it). rebase::Note repeats these
    // steps; keep them in step.
    for (int row = 0; row < 4; ++row) {
      const float z = view_projection[4 * row + 2], w = view_projection[4 * row + 3];
      view_projection[4 * row + 2] = WorldShare() * (*reversed ? z : w - z);
    }
    if (noting) depthorder::Record(raw, view_projection, *reversed);  // [acct2-bro] 2026-11-28 tents1128 rz
    return true;
  }
  if (*reversed) {
    for (int row = 0; row < 4; ++row) {
      view_projection[4 * row + 2] = view_projection[4 * row + 3] - view_projection[4 * row + 2];
    }
  }
  if (noting) depthorder::Record(raw, view_projection, *reversed);  // [acct2-bro] 2026-11-28 tents1128 rz
  return true;
}

// [acct2-bro] 2026-11-14 rn90a: cod3_native_rebase. The first-person gun and arms stand where the camera is, far from
// the world's origin (mp_merv's arms at -548.7 -2661.8 31.5), and their scene's near plane is 0.05 (its far 128).
// ngl_vk folds a draw's world matrix into its view-projection in floats (push_mesh_draw), and SceneCamera turns the
// game's backward depth over (w - z) in floats: both round numbers in the thousands, to about 0.0002, and they do it
// apart in the depth's column and in w's. What the depth keeps of the scene, z / w = 1 - (the near plane's share) / w,
// then carries an error of that 0.0002 against the near plane's 0.05: a hand and the gun's side within a few
// hundredths of a unit of each other (the BAR's charging handle; the owner, 2026-11-14 15:43) take turns in front as
// the camera moves. The game's own depth stays backward (z / w, z the near plane's share, exact), so its only error is
// w's, the same for the whole object. With this on, such a draw is drawn about the camera's place: its world matrix's
// place, its point lights' and its lens sun's places less the camera's, and its view-projection moved by the camera's
// place, turned over and squeezed in doubles from the scene's own, so every big number cancels before it is rounded.
// The same picture otherwise, ngl_vk unchanged; undone once ngl_vk_set_meshes has copied the draws.
namespace rebase {

struct Camera {
  float absolute[16];  // the view-projection as the draws carry it (SceneCamera's; squeezed for a front scene)
  float around[16];    // the same about the camera's place
  float raw[16];       // the scene's own, as read
  double place[3];     // the camera's place in the world
  bool reversed, front;
};
thread_local std::vector<Camera> t_cameras;  // this frame's (cleared as a frame starts; a few at most)
constexpr size_t kMostCameras = 32;

struct Kept {  // what Apply changed in one draw, for Restore
  size_t index;
  float world[3], lights[2][3], sun[3], view_projection[16];
};
thread_local std::vector<Kept> t_kept;
std::atomic<int> g_lines{0};

int Mode() { return REXCVAR_GET(cod3_native_rebase); }

// The scene's camera, read again, when SceneCamera (and the front squeeze, `front`) made `absolute` of it: what it is
// about the camera's place, for Apply
void Note(uint8_t* base, uint32_t scene, const float absolute[16], bool reversed, bool front) {
  Camera c{};
  float check[16];
  double raw[16];
  for (uint32_t k = 0; k < 16; ++k) {
    c.raw[k] = check[k] = g::ReadF32(base, scene + kSceneViewProjection + 4 * k);
    raw[k] = c.raw[k];
  }
  // drawdist: SceneCamera's far plane, the same float steps for the check and in doubles for `around`
  if (const drawdist::Remap remap = drawdist::ForScene(base, scene); remap.on) {
    drawdist::Apply(remap, c.raw);
    drawdist::Apply(remap, check);
    drawdist::Apply(remap, raw);
  }
  const bool reversed_depth = ReversedDepth();  // [rexglue-native thread2] 2026-11-24 rz: SceneCamera's convention
  for (int row = 0; row < 4; ++row) {  // the same steps in floats: the draws must carry exactly this
    if (reversed_depth) {  // [rexglue-native thread2] 2026-11-24 rz: as SceneCamera's and the front squeeze's, reversed
      const float z = check[4 * row + 2], w = check[4 * row + 3];
      check[4 * row + 2] = WorldShare() * (reversed ? z : w - z);
      if (front) check[4 * row + 2] = FrontRow(check[4 * row + 2], w);  // fb1: as SolidDraws' front squeeze
      continue;
    }
    if (reversed) check[4 * row + 2] = check[4 * row + 3] - check[4 * row + 2];
    if (front) check[4 * row + 2] *= kFrontDepth;
  }
  if (std::memcmp(check, absolute, sizeof check) != 0) return;  // the scene changed since: left as it is
  for (const Camera& known : t_cameras) {
    if (std::memcmp(known.absolute, absolute, sizeof known.absolute) == 0) return;
  }
  // the camera's place p: where x, y and w are 0; p a = b, a rows 0-2 of columns 0, 1 and 3, b row 3's less
  const double a[3][3] = {{raw[0], raw[1], raw[3]}, {raw[4], raw[5], raw[7]}, {raw[8], raw[9], raw[11]}};
  const double b[3] = {-raw[12], -raw[13], -raw[15]};
  double co[3][3], scale = 0.0;  // the cofactors (the cyclic form carries their signs)
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
      co[i][j] = a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1];
      scale = std::max(scale, std::fabs(a[i][j]));
    }
  }
  const double det = a[0][0] * co[0][0] + a[0][1] * co[0][1] + a[0][2] * co[0][2];
  if (!(std::fabs(det) > 1e-9 * scale * scale * scale)) return;  // no perspective: no place to move about
  for (int j = 0; j < 3; ++j) c.place[j] = (b[0] * co[j][0] + b[1] * co[j][1] + b[2] * co[j][2]) / det;
  double around[16];  // moved by the place: row 3 becomes p x rows 0-2 + row 3
  for (int k = 0; k < 12; ++k) around[k] = raw[k];
  for (int column = 0; column < 4; ++column) {
    around[12 + column] = raw[12 + column];
    for (int k = 0; k < 3; ++k) around[12 + column] += c.place[k] * raw[4 * k + column];
  }
  for (int row = 0; row < 4; ++row) {  // then as SceneCamera and the squeeze, in doubles
    if (reversed_depth) {  // [rexglue-native thread2] 2026-11-24 rz: reversed (the steps above, in doubles)
      const double z = around[4 * row + 2], w = around[4 * row + 3];
      around[4 * row + 2] = static_cast<double>(WorldShare()) * (reversed ? z : w - z);
      if (front) {
        around[4 * row + 2] = static_cast<double>(FrontStart()) * w +
                              static_cast<double>(FrontShare()) / static_cast<double>(WorldShare()) *
                                  around[4 * row + 2];  // fb1: the reversed front share
      }
      continue;
    }
    if (reversed) around[4 * row + 2] = around[4 * row + 3] - around[4 * row + 2];
    if (front) around[4 * row + 2] *= static_cast<double>(kFrontDepth);
  }
  for (int k = 0; k < 16; ++k) c.around[k] = static_cast<float>(around[k]);
  std::memcpy(c.absolute, absolute, sizeof c.absolute);
  c.reversed = reversed;
  c.front = front;
  if (t_cameras.size() >= kMostCameras) t_cameras.erase(t_cameras.begin());
  t_cameras.push_back(c);
}

// The near plane's share ngl_vk's matrix keeps at a draw's place: w - z (/ the squeeze), row 3 as push_mesh_draw sums
// it in floats (rn90a's log: how far the matrices as they were and about the camera are from the exact one)
float NearShare(const float* world, const float* vp, bool front) {
  float z = vp[14], w = vp[15];
  for (int k = 0; k < 3; ++k) {
    z += world[12 + k] * vp[4 * k + 2];
    w += world[12 + k] * vp[4 * k + 3];
  }
  // [rexglue-native thread2] 2026-11-24 rz: reversed, the share is the game's own z undone from the squeezes
  if (ReversedDepth()) return front ? (z - FrontStart() * w) / FrontShare() : z / WorldShare();  // fb1
  return front ? w - z / kFrontDepth : w - z;
}

// Each draw whose view-projection is a noted camera's, drawn about that camera's place; Restore undoes it
template <typename Draws>
void Apply(Draws& draws, uint64_t frame) {
  t_kept.clear();
  if (t_cameras.empty()) return;
  const Camera* last = nullptr;
  for (size_t i = 0; i < draws.size(); ++i) {
    ngl_vk_mesh_draw& d = draws[i];
    const Camera* c = nullptr;
    if (last && d.view_projection[15] == last->absolute[15] &&
        std::memcmp(d.view_projection, last->absolute, sizeof d.view_projection) == 0) {
      c = last;
    } else {
      for (const Camera& e : t_cameras) {
        if (d.view_projection[15] == e.absolute[15] && d.view_projection[14] == e.absolute[14] &&
            std::memcmp(d.view_projection, e.absolute, sizeof d.view_projection) == 0) {
          c = &e;
          break;
        }
      }
    }
    if (!c) continue;
    last = c;
    Kept k{};
    k.index = i;
    std::memcpy(k.world, d.world + 12, sizeof k.world);
    for (int l = 0; l < 2; ++l) std::memcpy(k.lights[l], d.point_light[l], sizeof k.lights[l]);
    std::memcpy(k.sun, d.lens_sun_place, sizeof k.sun);
    std::memcpy(k.view_projection, d.view_projection, sizeof k.view_projection);
    for (int j = 0; j < 3; ++j) {
      d.world[12 + j] = static_cast<float>(d.world[12 + j] - c->place[j]);
      for (int l = 0; l < 2; ++l) d.point_light[l][j] = static_cast<float>(d.point_light[l][j] - c->place[j]);
      d.lens_sun_place[j] = static_cast<float>(d.lens_sun_place[j] - c->place[j]);
    }
    std::memcpy(d.view_projection, c->around, sizeof d.view_projection);
    if (t_kept.empty() && c->reversed && g_lines.load(std::memory_order_relaxed) < 6) {
      g_lines.fetch_add(1, std::memory_order_relaxed);
      double exact = c->raw[14];  // the game's own z at the draw's place (backward: the near plane's share)
      for (int j = 0; j < 3; ++j) exact += static_cast<double>(k.world[j]) * c->raw[4 * j + 2];
      float before[16];
      std::memcpy(before, d.world, sizeof before);
      std::memcpy(before + 12, k.world, sizeof k.world);
      REXLOG_INFO("cod3: ngl side: rn90a frame {}: drawn about the camera at {:.2f} {:.2f} {:.2f} ({} scene); the "
                  "first draw at {:.2f} {:.2f} {:.2f}: the near plane's share in its matrix {:.7f} as before, {:.7f} "
                  "about the camera, {:.7f} exact",
                  frame, c->place[0], c->place[1], c->place[2], c->front ? "the front" : "a", k.world[0],
                  k.world[1], k.world[2], NearShare(before, k.view_projection, c->front),
                  NearShare(d.world, d.view_projection, c->front), exact);
    }
    t_kept.push_back(k);
  }
}

// The draws Apply moved, as they were
template <typename Draws>
void Restore(Draws& draws) {
  for (const Kept& k : t_kept) {
    ngl_vk_mesh_draw& d = draws[k.index];
    std::memcpy(d.world + 12, k.world, sizeof k.world);
    for (int l = 0; l < 2; ++l) std::memcpy(d.point_light[l], k.lights[l], sizeof k.lights[l]);
    std::memcpy(d.lens_sun_place, k.sun, sizeof k.sun);
    std::memcpy(d.view_projection, k.view_projection, sizeof k.view_projection);
  }
  t_kept.clear();
}

}  // namespace rebase

// [rexglue-native flicker 2026-11-16] fl2: the depth-tie probe (cod3_debug_ngl_side_ztie, debug, off by default).
// Apply moves each chosen draw's depth by +-eps of the depth range (the view-projection's depth column plus eps times
// its w column, so z / w gains +-eps all over the draw), the way set by a hash of its mesh and texture and the frame's
// parity; Restore puts the column back once ngl_vk_set_meshes has copied the draws. Called after rebase::Apply (the
// draws it moved keep its exact matrices, this step on top) and undone before rebase::Restore. The shadow casters
// are drawn with the light's matrix, so the sun's shadow map doesn't move.
// [rexglue-native stlo 2026-11-17] patch16 (cod3_debug_ngl_side_pixel_center): the draws' clip space moved half a game pixel right
// and down (Direct3D's clip space, y up: x + w / 1280, y - w / 720, the view-projection's x and y columns given w's), and
// the columns put back exactly after ngl_vk took the draws
namespace quadcenter {
float GamePixel();
}
namespace pixelcenter {
constexpr float kGameWidth = 1280.0f, kGameHeight = 720.0f;  // the game's back buffer (PA_CL_VPORT_XSCALE 640, YSCALE 360)
thread_local std::vector<std::array<float, 8>> t_kept;
// [acct2-bro] 2026-11-28 proven1128 (4): the game's picture in its own pixels across and down the 3D's clip space
// (the 640 x g_screen_height screen both the 3D and the 2D fill), for half of its pixel: x + w / width, y - w / height.
// With cod3_native_pixel_center_game_size the render plan's (quadcenter::GamePixel, the 2D's), else 1280 x 720 as
// before. At a 1280x720 plan on a 16:9 picture GamePixel is 0.5 exactly, so the two are the same floats there.
void Size(float* width, float* height) {
  *width = kGameWidth;
  *height = kGameHeight;
  if (!REXCVAR_GET(cod3_native_pixel_center_game_size)) return;
  const float unit = quadcenter::GamePixel();
  if (!(unit > 0.0f) || !std::isfinite(unit)) return;
  *width = kScreenWidth / unit;
  *height = g_screen_height / unit;
}
void Apply(std::vector<ngl_vk_mesh_draw>& draws) {
  t_kept.clear();
  if (REXCVAR_GET(cod3_debug_ngl_side_pixel_center) != 0) return;
  float width, height;  // [acct2-bro] 2026-11-28 proven1128 (4)
  Size(&width, &height);
  t_kept.resize(draws.size());
  for (size_t i = 0; i < draws.size(); ++i) {
    float* m = draws[i].view_projection;
    for (int r = 0; r < 4; ++r) {
      t_kept[i][2 * r] = m[4 * r];
      t_kept[i][2 * r + 1] = m[4 * r + 1];
      m[4 * r] += m[4 * r + 3] / width;
      m[4 * r + 1] -= m[4 * r + 3] / height;
    }
  }
}
void Restore(std::vector<ngl_vk_mesh_draw>& draws) {
  for (size_t i = 0; i < t_kept.size() && i < draws.size(); ++i) {
    float* m = draws[i].view_projection;
    for (int r = 0; r < 4; ++r) {
      m[4 * r] = t_kept[i][2 * r];
      m[4 * r + 1] = t_kept[i][2 * r + 1];
    }
  }
  t_kept.clear();
}
}  // namespace pixelcenter

// [rexglue-native stlo 2026-11-17] patch17: the decal list's pull toward the eye as the game's picture has it. The game draws the
// list with its polygon offset on (0x8214F770: DepthBias *0x825B30BC 0.0001, SlopeScaleDepthBias *0x825B30B8 0.5); at
// those draws (host draws, p25m's rn44q census: surface 14000500, depth info 000102D0, a float depth, D24FS8; mode
// 00219802; polygon offset scale 8, offset 0.0001) the host's Vulkan backend (rexglue-sdk vulkan/command_processor.cpp,
// util/draw.h) keeps the depth in D32_SFLOAT and sets the constant factor 0.0001 x 2^24
// (kD3D10PolygonOffsetFactorFloat24) and the slope factor 8 / 16: Vulkan's r for a float depth is 2^(e - 23), e the
// exponent of the primitive's largest depth, so the game's pull is 1 to 2 times 0.0001 of its own depth there (backward:
// near 1, far 0, the depth about near plane / distance). Native's depth is 1 - the game's (SceneCamera), and its
// constant factor -0.0001 x 2^24 (r 2^-24 from 0.5 to 1) gave 0.0001 of depth at every distance: 2^-(e + 1) times the
// game's, 16 times at 100 units and 64 times at 500, so a decal-list surface up to a few units behind another came
// through it (the island's burnt roof under its shingles; Saint-Lo's strands behind the hedge-top coils). Here each
// decal-list draw (NGL_VK_BLEND_DECAL, _ALPHA, _DEPTH) has its depth moved by k = sqrt(2) x DepthBias of the game's
// depth at each pixel (the middle of the game's 1 to 2 times, between its exponent's steps), through its projection's
// depth column: z += k (z - w), native depth d -> d - k (1 - d), the game's depth times 1 + k; the slope's part stays
// in ngl_vk's dynamic bias. Applied after rebase / ztie / pixelcenter, restored after (as pixelcenter's).
namespace decaldepth {
thread_local float t_pull = 0.0f;           // k for the frame being built (SolidDraws' decal list; 0: none)
thread_local std::vector<size_t> t_forward;  // decal draws of a scene whose depth runs forward (not moved)
thread_local std::vector<std::pair<size_t, std::array<float, 4>>> t_kept;
bool Decal(const ngl_vk_mesh_draw& d) {
#if defined(NGL_VK_BLEND_DECAL) && defined(NGL_VK_BLEND_DECAL_ALPHA) && defined(NGL_VK_BLEND_DECAL_DEPTH)
  return d.alpha == NGL_VK_ALPHA_BLEND &&
         (d.blend == NGL_VK_BLEND_DECAL || d.blend == NGL_VK_BLEND_DECAL_ALPHA || d.blend == NGL_VK_BLEND_DECAL_DEPTH);
#else
  (void)d;
  return false;
#endif
}
void Apply(std::vector<ngl_vk_mesh_draw>& draws) {
  t_kept.clear();
  const float k = t_pull;
  if (!(std::fabs(k) > 0.0f && std::fabs(k) < 0.01f)) return;
  // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth: native depth is WorldShare() x the game's, so
  // the game's depth times 1 + k is z += k z (toward the eye: larger)
  const bool reversed_depth = ReversedDepth();
  for (size_t i = 0; i < draws.size(); ++i) {
    if (!Decal(draws[i]) || std::find(t_forward.begin(), t_forward.end(), i) != t_forward.end()) continue;
    float* m = draws[i].view_projection;
    std::array<float, 4> keep;
    for (int r = 0; r < 4; ++r) {
      keep[r] = m[4 * r + 2];
      if (reversed_depth) {
        m[4 * r + 2] += k * m[4 * r + 2];
        continue;
      }
      m[4 * r + 2] += k * (m[4 * r + 2] - m[4 * r + 3]);
    }
    t_kept.emplace_back(i, keep);
  }
}
void Restore(std::vector<ngl_vk_mesh_draw>& draws) {
  for (const auto& [i, keep] : t_kept) {
    if (i >= draws.size()) continue;
    for (int r = 0; r < 4; ++r) draws[i].view_projection[4 * r + 2] = keep[r];
  }
  t_kept.clear();
}
}  // namespace decaldepth

// [rexglue-native stlo 2026-11-17] patch20: cod3_native_quad_pixel_center_kinds. Each quad's six corners carry a tag from the vertex loop
// (bit 0 a string's glyph, bit 1 the screen echo), in t_tags beside the frame's vertices.
namespace quadcenter {
thread_local std::vector<uint8_t> t_tags;
int Kind(const ngl_vk_vertex* v, uint8_t tag) {
  if (tag & 2) return 9;
  float x0 = v[0].x, x1 = v[0].x, y0 = v[0].y, y1 = v[0].y;
  for (int j = 1; j < 6; ++j) {
    x0 = std::min(x0, v[j].x);
    x1 = std::max(x1, v[j].x);
    y0 = std::min(y0, v[j].y);
    y1 = std::max(y1, v[j].y);
  }
  const int mode = static_cast<int>(v[0].textured) & 3;
  const bool full = x0 <= 1.0f && y0 <= 1.0f && x1 >= kScreenWidth - 1.0f && y1 >= g_screen_height - 1.0f;
  if (full) return mode == 0 ? 3 : (v[0].texture == 0 ? 1 : 2);
  if (mode == 0) return 7;
  if (tag & 1) return 8;
  if ((x1 - x0) * (y1 - y0) >= 0.05f * kScreenWidth * g_screen_height) return 4;
  return mode == 2 ? 5 : 6;
}
uint8_t TagAt(size_t i) { return i < t_tags.size() ? t_tags[i] : 0; }
// [rexglue-native stlo 2026-11-17] patch22: a game pixel in the 640 x 360 screen's units. The game draws its own picture at the render plan's
// size (1280x720 at a 720p window, 1920x1080 at a 1080p screen: its back buffer, where its pixel centers are), its 2D
// screen in the picture's 16:9 part; 1280x720 when no plan is known.
float GamePixel() {
  const cod3::RenderPlan plan = cod3::GetRenderPlan();
  float width = static_cast<float>(plan.game_width), height = static_cast<float>(plan.game_height);
  if (width < 1.0f || height < 1.0f) {
    width = pixelcenter::kGameWidth;
    height = pixelcenter::kGameHeight;
  }
  return 1.0f / std::min(width / kScreenWidth, height / g_screen_height);
}
// [rexglue-native stlo 2026-11-17] patch23: kind 7's corners as they were before its edges were put on the game's pixel edges
thread_local std::vector<std::pair<size_t, std::array<float, 2>>> t_snapped;
// the quads of the kinds in mask moved by sign x half a game pixel (a quarter unit each way when the game draws 720p);
// [rexglue-native stlo 2026-11-17] patch23: kind 7 (a plain color) instead has its edges put on the game's pixel edges: the game's rule covers
// the pixels whose centers lie in [e0, e1), so from pixel ceil(e0) to before ceil(e1), at any picture size (at the
// game's own size the same pixels as the half-pixel move; at 2x the 720p line's rows, not one fine row lower); sign -1
// puts them back
void Shift(std::vector<ngl_vk_vertex>& v, uint32_t mask, float sign) {
  if (!mask) return;
  const float unit = GamePixel();
  const float half = sign * 0.5f * unit;  // [rexglue-native stlo 2026-11-17] patch22 (was half a 720p pixel)
  const float dx = half;
  const float dy = half;
  if (sign < 0.0f) {
    for (const auto& kept : t_snapped) {
      if (kept.first >= v.size()) continue;
      v[kept.first].x = kept.second[0];
      v[kept.first].y = kept.second[1];
    }
  } else {
    t_snapped.clear();
  }
  for (size_t q = 0; q + 6 <= v.size(); q += 6) {
    const int kind = Kind(&v[q], TagAt(q));
    if (!(mask & (1u << kind))) continue;
    if (kind == 7) {  // patch23
      if (sign > 0.0f) {
        for (size_t j = q; j < q + 6; ++j) {
          t_snapped.push_back({j, {v[j].x, v[j].y}});
          v[j].x = std::ceil(v[j].x / unit - 1e-3f) * unit;
          v[j].y = std::ceil(v[j].y / unit - 1e-3f) * unit;
        }
      }
      continue;
    }
    for (size_t j = q; j < q + 6; ++j) {
      v[j].x += dx;
      v[j].y += dy;
    }
  }
  if (sign < 0.0f) t_snapped.clear();
}
}  // namespace quadcenter

namespace ztie {

struct Kept {
  size_t index;
  float depth[4];  // the view-projection's depth column (rows 0 to 3) as it was
};
thread_local std::vector<Kept> t_kept;
std::atomic<int> g_lines{0};

// Whether a draw is of the scene drawn in front of the world (rn90a's noted cameras: the gun and the arms)
bool Front(const ngl_vk_mesh_draw& d) {
  for (const rebase::Camera& c : rebase::t_cameras) {
    if (!c.front) continue;
    if (std::memcmp(d.view_projection, c.around, sizeof c.around) == 0 ||
        std::memcmp(d.view_projection, c.absolute, sizeof c.absolute) == 0)
      return true;
  }
  return false;
}

template <typename Draws>
void Apply(Draws& draws, uint64_t frame) {
  t_kept.clear();
  const int mode = REXCVAR_GET(cod3_debug_ngl_side_ztie);
  if (mode <= 0) return;
  const float eps = static_cast<float>(std::clamp(static_cast<double>(REXCVAR_GET(cod3_debug_ngl_side_ztie_eps)),
                                                  0.0, 1.0));
  const uint32_t salt = static_cast<uint32_t>(REXCVAR_GET(cod3_debug_ngl_side_ztie_salt));
  size_t nearer = 0;
  for (size_t i = 0; i < draws.size(); ++i) {
    ngl_vk_mesh_draw& d = draws[i];
    if (mode == 2 && !Front(d)) continue;
    uint32_t h = (d.mesh * 0x9E3779B1u) ^ ((d.texture + 0x7F4A7C15u) * 0x85EBCA77u) ^ (salt * 0xC2B2AE3Du);
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    const bool away = ((h ^ static_cast<uint32_t>(frame)) & 1u) != 0;
    Kept k{};
    k.index = i;
    // [rexglue-native thread2] 2026-11-24 rz: reversed (cod3_native_reversed_depth), farther is a smaller depth
    const float step = ReversedDepth() ? (away ? -eps : eps) : (away ? eps : -eps);
    for (int row = 0; row < 4; ++row) {
      k.depth[row] = d.view_projection[4 * row + 2];
      d.view_projection[4 * row + 2] += step * d.view_projection[4 * row + 3];
    }
    if (!away) ++nearer;
    t_kept.push_back(k);
  }
  if (g_lines.load(std::memory_order_relaxed) < 8) {
    g_lines.fetch_add(1, std::memory_order_relaxed);
    REXLOG_INFO("cod3: ngl side: fl2 frame {}: the depth-tie probe {} (eps {:.8f}, salt {}): {} of {} draws moved "
                "({} nearer, {} farther)",
                frame, mode == 2 ? "on the gun and the arms" : "on every draw", eps, salt, t_kept.size(),
                draws.size(), nearer, t_kept.size() - nearer);
  }
}

template <typename Draws>
void Restore(Draws& draws) {
  for (const Kept& k : t_kept) {
    for (int row = 0; row < 4; ++row) draws[k.index].view_projection[4 * row + 2] = k.depth[row];
  }
  t_kept.clear();
}

}  // namespace ztie

// [rexglue-native thread2 2026-11-24] cod3_native_far_clamp (above). Apply pins each chosen draw's depth column to its
// w column (z = w, depth 1: the far plane, where LESS_OR_EQUAL still passes against the cleared 1), Restore puts the
// column back once ngl_vk has copied the draws (as pixelcenter and ztie do). Chosen: lit, no lightmap, not the scene in
// front of the world, not the decal list, and the object's origin (world row 3) past the far plane in the draw's own
// clip space (z > w, w > 0). The whole model moves to depth 1, so it is drawn over the sky and behind everything;
// within the model, later triangles win (a few pixels at that distance).
namespace farclamp {
struct Kept {
  size_t index;
  float depth[4];
};
thread_local std::vector<Kept> t_kept;
std::atomic<int> g_lines{0};

template <typename Draws>
void Apply(Draws& draws, uint64_t frame) {
  t_kept.clear();
  if (!REXCVAR_GET(cod3_native_far_clamp)) return;
  for (size_t i = 0; i < draws.size(); ++i) {
    ngl_vk_mesh_draw& d = draws[i];
    if (!d.lit || d.lightmap || ztie::Front(d) || decaldepth::Decal(d)) continue;
    const float* o = d.world + 12;  // the object's origin, row vector (x y z 1) through world
    const float* m = d.view_projection;
    const float z = o[0] * m[2] + o[1] * m[6] + o[2] * m[10] + o[3] * m[14];
    const float w = o[0] * m[3] + o[1] * m[7] + o[2] * m[11] + o[3] * m[15];
    // [rexglue-native thread2] 2026-11-24 rz: reversed (cod3_native_reversed_depth), past the far plane is z < 0, and
    // the far plane z = 0 (GREATER_OR_EQUAL still passes against the cleared 0 and the sky's 0)
    const bool reversed_depth = ReversedDepth();
    if (!(w > 0.0f) || !(reversed_depth ? z < 0.0f : z > w) || !std::isfinite(z)) continue;
    Kept k{i, {m[2], m[6], m[10], m[14]}};
    t_kept.push_back(k);
    for (int row = 0; row < 4; ++row) {
      d.view_projection[4 * row + 2] = reversed_depth ? 0.0f : d.view_projection[4 * row + 3];
    }
    if (!g_quiet && Watching() && g_lines.fetch_add(1, std::memory_order_relaxed) < 12) {
      REXLOG_INFO("cod3: ngl side: thread2 far clamp frame {}: mesh {} at {:.0f} {:.0f} {:.0f} (z/w {:.4f}) drawn at "
                  "the far plane", frame, d.mesh, o[0], o[1], o[2], z / w);
    }
  }
}

template <typename Draws>
void Restore(Draws& draws) {
  for (const Kept& k : t_kept) {
    for (int row = 0; row < 4; ++row) draws[k.index].view_projection[4 * row + 2] = k.depth[row];
  }
  t_kept.clear();
}
}  // namespace farclamp

// [acct2-bro] 2026-11-28 proven1128 (2) and (5) (PROOF.md): the far fade's and the world band's marks on the frame's
// draws. SolidDraws notes this frame's world views (the cameras the world's draws carry: the world scene's and the
// split-screen players', the same ones depthprobe notes) and the scenes squeezed in front of the world (the gun's),
// and the world scene's far plane (FarPlane, from the game's own projection); Mark, before rebase::Apply moves any
// matrix, then sets each draw's ngl_vk marks: far_fade where its view-projection is a world view's (so the sky, z = w,
// the rain and the gun are left alone), world_band on every draw but the front scenes' (the world's effects, rain,
// sky and grass are the world's: their depth must be in the world's band as what they are tested against is).
namespace farfade {
constexpr float kBandShare = 0.15f;  // the band: the last 15% of the far plane's distance
constexpr size_t kMostViews = 8;
thread_local std::vector<std::array<float, 16>> t_views;
thread_local float t_far = 0.0f;  // the world scene's far plane this frame (0: not known)
void Begin() {
  t_views.clear();
  t_far = 0.0f;
}
void NoteView(const float view_projection[16]) {
  std::array<float, 16> v;
  std::memcpy(v.data(), view_projection, sizeof(float) * 16);
  for (const auto& known : t_views) {
    if (known == v) return;
  }
  if (t_views.size() < kMostViews) t_views.push_back(v);
}
bool On() { return REXCVAR_GET(cod3_native_far_fade) && t_far > 0.0f && std::isfinite(t_far); }
bool WorldView(const float view_projection[16]) {
  for (const auto& v : t_views) {
    if (std::memcmp(v.data(), view_projection, sizeof(float) * 16) == 0) return true;
  }
  return false;
}
}  // namespace farfade

namespace worldband {
constexpr size_t kMostFronts = 8;
thread_local std::vector<std::array<float, 16>> t_fronts;
thread_local bool t_forward = false;  // the world camera's native depth runs forward (0 near, 1 far), as today
void Begin() {
  t_fronts.clear();
  t_forward = false;
}
// The depth floor this frame: kFrontDepth (where the front scenes' range ends) while on and the world's native depth
// runs forward; 0 (none) otherwise. (With a native depth that runs backward, the band would be the top of the range
// instead: then this stays 0 rather than guess.)
// [acct2-bro] 2026-11-28 rz-on-popv: with cod3_native_reversed_depth that top band is rz's own: SceneCamera
// draws the world into [0, WorldShare()] = [0, 1 - kFrontDepth] and the gun's scene above it (NoteWorld then finds the
// depth backward), so 0 here is exact: no floor, Map the identity, and every K-scaled fade rz's
float K() { return REXCVAR_GET(cod3_native_world_band) && t_forward ? kFrontDepth : 0.0f; }
// A world depth (0 near to 1 far, as ngl_vk's z / w) where the world's banded viewport puts it: K + (1 - K) d
float Map(float depth) {
  const float k = K();
  return k > 0.0f ? k + (1.0f - k) * depth : depth;
}
void NoteFront(const float view_projection[16]) {
  std::array<float, 16> v;
  std::memcpy(v.data(), view_projection, sizeof(float) * 16);
  for (const auto& known : t_fronts) {
    if (known == v) return;
  }
  if (t_fronts.size() < kMostFronts) t_fronts.push_back(v);
}
// Whether the world camera's depth (z / w through its view-projection, rows 0-2 of columns 2 and 3 and row 3) grows
// with the view depth: z = A w + B for a perspective camera, so z / w = A + B / w grows exactly when B < 0
void NoteWorld(const float* vp) {
  t_forward = false;
  if (!vp) return;
  double zw = 0.0, ww = 0.0;
  for (int row = 0; row < 3; ++row) {
    zw += static_cast<double>(vp[4 * row + 2]) * vp[4 * row + 3];
    ww += static_cast<double>(vp[4 * row + 3]) * vp[4 * row + 3];
  }
  if (!(ww > 0.0)) return;
  const double a = zw / ww, b = vp[14] - a * vp[15];
  t_forward = std::isfinite(b) && b < 0.0;
}
bool Front(const float view_projection[16]) {
  for (const auto& v : t_fronts) {
    if (std::memcmp(v.data(), view_projection, sizeof(float) * 16) == 0) return true;
  }
  return false;
}
}  // namespace worldband

#if defined(NGL_VK_PROVEN1128)
namespace proven {
std::atomic<int> g_lines{0};
// Each draw's marks (see above), before rebase::Apply; counts for the log: [0] far-faded, [1] in the world's band
template <typename Draws>
void Mark(Draws& draws, uint32_t counts[2]) {
  const bool fade = farfade::On(), band = worldband::K() > 0.0f;
  counts[0] = counts[1] = 0;
  for (ngl_vk_mesh_draw& d : draws) {
    d.far_fade = fade && farfade::WorldView(d.view_projection) ? 1u : 0u;
    d.world_band = band && !worldband::Front(d.view_projection) ? 1u : 0u;
    counts[0] += d.far_fade;
    counts[1] += d.world_band;
  }
}
// farclamp's draws (wholly past the far plane, drawn at it) are not faded out there
template <typename Draws>
void AfterFarClamp(Draws& draws) {
  for (const farclamp::Kept& k : farclamp::t_kept) {
    if (k.index < draws.size()) draws[k.index].far_fade = 0;
  }
}
}  // namespace proven
#endif

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
