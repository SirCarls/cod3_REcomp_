// ngl_side/23_shadows_and_painter.inc: part 23 of 33 of ngl_side.cpp, 1356 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// Direct3D's device at a draw (docs/COD3_D3D.md, "The device's state shadow"; owner 2026-11-05 12:56: use the
// decompiled Direct3D). The device keeps a copy of the GPU's registers that each draw sends, so at a draw it holds
// everything the GPU will use, constants the game wrote into it directly included: +0x0700 the vertex shader's 256 float
// constants and +0x1700 the pixel shader's, 16 bytes each; +0x284C the registers 0x2100-0x2114, RB_FOG_COLOR (0x2109)
// at +0x2870. No surface's parameter list carries the haze (side35's hunt for "fog" names found none), so at dumps 3
// and 6 the next draws are read on the render job's thread: for each new pair of call site and set of non-zero pixel
// constants, up to kDrawsLogged, the non-zero pixel constants, and for the first kVertexDrawsLogged the vertex ones.
#if defined(COD3_MP)
constexpr uint32_t kDevicePointer = 0x82A8C0FC;  // d3d_mp_twins.tsv
#else
constexpr uint32_t kDevicePointer = 0x8290F24C;
#endif
constexpr uint32_t kDeviceVertexConstants = 0x0700;
constexpr uint32_t kDevicePixelConstants = 0x1700;
constexpr uint32_t kDeviceFogColor = 0x2870;
constexpr uint32_t kDeviceColorMask = 0x285C;  // [rexglue-native] rn42g: RB_COLOR_MASK (0x2104)
constexpr int kDeviceConstants = 256;
constexpr int kConstantsListed = 64;
constexpr int kDrawsRead = 4000;  // about four frames of forest's draws
constexpr int kDrawsLogged = 32;
constexpr int kVertexDrawsLogged = 4;

std::atomic<int> g_draws_to_read{0};
std::mutex g_draw_mutex;
std::unordered_set<uint64_t> g_draw_keys;
int g_draws_logged = 0;

// The device lives in the guest's heap or physical memory; it is in use, so its pages are there.
// [rexglue-native-mem] 2026-11-11: ReadableHere, and a refusal noted (by the caller's line)
bool DeviceReadable(uint32_t device, uint32_t line = std::source_location::current().line()) {
  if (Pointer(device) && (ReadableHere(device) || (device >= 0x40000000u && device < 0x80000000u))) return true;
  NoteRefused(device, line, "DeviceReadable");  // [rexglue-native-mem]
  return false;                                 // [rexglue-native-mem]
}

// ---------------------------------------------------------------------------------------------------------------
// The colors as the game's picture is shown (side92; owner 2026-11-05 22:10: "consider the colorspaces and the patch
// we had to apply"). The GPU emulation presents the front buffer through the display's 256-entry gamma table, and the
// game's own screenshot is taken after it. Direct3D's SetGammaRamp (0x822E94D0; cod3mp 0x822B8218) puts the curve of
// the display the system reports (VdGetCurrentDisplayGamma, so kernel_display_gamma_type, which cod3_color_space sets
// through SDK patch 0040; game/color_output.cpp) on top of the game's own ramp (its brightness). It keeps the result in
// the device at +0x3510 (256 big-endian 16-bit values each of red, green and blue), and 0x822FCF50 writes their top 10
// bits to the table. With cod3_color_space bt709, patch 0040's display_output_transfer (bt1886) is folded into the
// presented table too. ngl_vk draws the game's values, so its pictures go through the same table here, the way the
// presenter applies it, before they are saved (the untouched picture is saved as well, "-drawn"). HDR output (patch
// 0044) comes after the table and isn't in the game's screenshot. The display format (+0x33A0) is logged beside the
// table: a 10-bit front buffer would be shown through the PWL table instead, which this doesn't read.
#if defined(COD3_NGL_VK)
// The presented table, as 8-bit values for each of the game's 8-bit values, per channel.
struct ShownColors {
  std::array<std::array<uint8_t, 256>, 3> table{};
  bool from_device = false;  // false: no device yet, so a plain ramp
  bool bt1886 = false;
  bool identity = true;
  uint32_t display_format = 0;
};

ShownColors ShownColorsNow(uint8_t* base) {
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  const bool bt1886 = rex::cvar::GetFlagInfo("display_output_transfer") &&
                      rex::cvar::GetFlagByName("display_output_transfer") == "bt1886";
  const iw::x360::gpu::D3dGamma gamma(iw::x360::gpu::kGammaCod3);
  const auto tbl = gamma.ReadTable(base, DeviceReadable(device) ? device : 0u, bt1886);
  ShownColors shown;
  shown.table = tbl.channels;
  shown.from_device = tbl.from_device;
  shown.bt1886 = tbl.bt1886;
  shown.identity = tbl.identity;
  shown.display_format = tbl.display_format;
  return shown;
}

// A copy of an rgba picture through the presented table; the table is logged whenever it changes.
std::vector<uint8_t> AsShown(uint8_t* base, const uint8_t* rgba, uint32_t width, uint32_t height) {
  const ShownColors shown = ShownColorsNow(base);
  const auto& t = shown.table;
  char text[320];
  std::snprintf(text, sizeof(text),
                "%s%s, display format %08X: red 0/32/64/128/192/255 -> %u/%u/%u/%u/%u/%u, green 128 -> %u, "
                "blue 128 -> %u%s",
                shown.from_device ? "the game's" : "no device yet, a plain ramp",
                shown.bt1886 ? ", with BT.1886 shown on sRGB" : "", shown.display_format, t[0][0], t[0][32], t[0][64],
                t[0][128], t[0][192], t[0][255], t[1][128], t[2][128], shown.identity ? " (none: as drawn)" : "");
  static std::mutex logged_mutex;
  static std::string logged;
  {
    std::lock_guard lock(logged_mutex);
    if (logged != text) {
      logged = text;
      REXLOG_INFO("cod3: ngl side: presented gamma table: {}", text);
    }
  }
  std::vector<uint8_t> out(rgba, rgba + static_cast<size_t>(width) * height * 4);
  if (!shown.identity) {
    for (size_t i = 0; i < out.size(); i += 4) {
      for (int c = 0; c < 3; ++c) out[i + c] = t[c][out[i + c]];
    }
  }
  return out;
}

// Saves both: <stem>.ppm as shown (through the presented table, what side_compare.py sets beside the game's own
// screenshot) and <stem>-drawn.ppm as ngl_vk drew it.
void SaveShownPpm(uint8_t* base, const std::filesystem::path& folder, const std::string& stem, const uint8_t* rgba,
                  uint32_t width, uint32_t height) {
  const std::vector<uint8_t> shown = AsShown(base, rgba, width, height);
  SavePpm(folder / (stem + ".ppm"), shown.data(), width, height);
  SavePpm(folder / (stem + "-drawn.ppm"), rgba, width, height);
}
#endif  // COD3_NGL_VK

// The non-zero float constants of a block of kDeviceConstants, as "cN=(x y z w)"; key takes which ones they are.
std::string ConstantsText(uint8_t* base, uint32_t at, uint64_t* key) {
  std::string text;
  char item[96];
  int listed = 0;
  for (int c = 0; c < kDeviceConstants; ++c) {
    const uint32_t a = at + 16u * static_cast<uint32_t>(c);
    if (!(g::ReadU32(base, a) | g::ReadU32(base, a + 4) | g::ReadU32(base, a + 8) | g::ReadU32(base, a + 12))) continue;
    if (key) *key = (*key ^ static_cast<uint64_t>(c + 1)) * 1099511628211ull;
    if (++listed > kConstantsListed) continue;
    std::snprintf(item, sizeof item, " c%d=(%.4g %.4g %.4g %.4g)", c, g::ReadF32(base, a), g::ReadF32(base, a + 4),
                  g::ReadF32(base, a + 8), g::ReadF32(base, a + 12));
    text += item;
  }
  if (listed > kConstantsListed) text += " ... (" + std::to_string(listed) + " in all)";
  return text.empty() ? std::string(" none") : text;
}

void ReadNextDraws() {
  std::lock_guard<std::mutex> lock(g_draw_mutex);
  g_draw_keys.clear();
  g_draws_logged = 0;
  g_draws_to_read.store(kDrawsRead, std::memory_order_relaxed);
}

uint64_t g_frames = 0;
int g_dumps = 0;
// [rexglue-native-render] 2026-11-11 rn48s: the game's compare picture asked for at the next list send
// (cod3_debug_ngl_side_shot_matched): its name (report-<date>-<time>-<frame>) and frame; empty when none waits
std::string g_matched_report;
uint64_t g_matched_frame = 0;
bool g_listed = false;

#if defined(COD3_NGL_VK)
std::vector<ngl_vk_mesh_draw> SkyDraws(uint8_t* base, uint64_t frame);
std::vector<ngl_vk_mesh_draw> EffectDraws(uint8_t* base, uint64_t frame, const ngl_vk_mesh_draw* fog_from,
                                          const std::vector<const ngl_vk_mesh_draw*>& fog_by_view);
std::vector<ngl_vk_mesh_draw> RainDraws(uint8_t* base, uint64_t frame);  // rn16
#if !defined(COD3_MP)
void TracerDraws(uint8_t* base, uint32_t world_scene, std::vector<ngl_vk_mesh_draw>& draws);  // [clocksweep b3] 2026-12-08
#endif
void HeatHaze(uint64_t frame);  // [rexglue-native-fx] 2026-11-11 fx1

// side108: the sun's shadow. The game draws three orthographic maps around the camera every frame (0x8242BAA0: 384,
// 1024 and 2048 units wide, far plane 5000; dev/agents/shadows/NOTES.md), with the soldiers, props and trees in them
// (trees in a scene without a perspective camera, TreeDraws' count); a model's first light, the sun, comes through
// them, so under the trees the soldiers keep little more than their ambient (side106: the light sets' sun is the
// same 0.627 0.568 0.446 everywhere; side106off, `cod3_shadow_quality=off`, lights them). Natively one map,
// kShadowWidth units wide, centered kShadowAhead ahead of the camera along the ground, kShadowDepth each side along
// the sun's way; the casters and the shadowed are the world scene's draws lit by the sun (soldiers, props, trees),
// not the lightmapped world (its sun is in its lightmaps) and nothing blended.
constexpr float kShadowWidth = 3072.0f;
constexpr float kShadowAhead = 1200.0f;
// [acct2-bro] 2026-11-28 proven1128 (1): with cod3_native_shadow_edge_fade. Full shadow reaches 0.9 x the half width
// (1382.4) from the map's center in every direction across the sun (the shorter way), so a place whose distance from
// the camera is at most 0.9 x 1536 - A is inside it for every way the camera looks; A = 0.9 x 1536 - 1024 = 358.4
// makes that the game's own widest cascade (2048 wide about the camera, +-1024). PROOF.md (1).
constexpr float kShadowEdgeShare = 0.1f;
constexpr float kShadowAheadFaded = 0.9f * 1536.0f - 1024.0f;
float ShadowAhead() { return REXCVAR_GET(cod3_native_shadow_edge_fade) ? kShadowAheadFaded : kShadowAhead; }
constexpr float kShadowDepth = 4000.0f;
constexpr float kShadowTexels = 2048.0f;  // ngl_vk's map, a side

// [rexglue-native thread2 2026-11-24] split: one map for each view (ngl_vk_set_sun_shadows, up to
// NGL_VK_SUN_SHADOWS). With one map only the camera most sun-lit draws shared got a shadow, so in split screen the
// other players had none, and which player had it hopped as the counts changed (848 against 844 draws, 2-12 hops in
// 120 frames: the shadows flickered on and off). Each view (its scissor rectangle) now gets its own camera's map, at
// full resolution; a single screen has one view, so it is as before.
struct SunShadow {
  bool ok = false;
  uint32_t count = 0;
  float light[NGL_VK_SUN_SHADOWS][16];   // world to each map's light clip space (Direct3D row vectors)
  float camera[NGL_VK_SUN_SHADOWS][16];  // the view-projection of each map's shadowed draws
};

bool Inverse4(const float m[16], double out[16]) {
  double a[16], cofactor[16], determinant = 0.0;
  for (int i = 0; i < 16; ++i) a[i] = m[i];
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      double minor[9];
      int n = 0;
      for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
          if (r != row && c != column) minor[n++] = a[r * 4 + c];
        }
      }
      cofactor[row * 4 + column] = ((row + column) & 1 ? -1.0 : 1.0) *
                                   (minor[0] * (minor[4] * minor[8] - minor[5] * minor[7]) -
                                    minor[1] * (minor[3] * minor[8] - minor[5] * minor[6]) +
                                    minor[2] * (minor[3] * minor[7] - minor[4] * minor[6]));
    }
  }
  for (int column = 0; column < 4; ++column) determinant += a[column] * cofactor[column];
  if (!(std::fabs(determinant) > 1e-30)) return false;
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) out[row * 4 + column] = cofactor[column * 4 + row] / determinant;
  }
  return true;
}

// One map: its light matrix around `camera`'s view, and the draws seen through that camera marked as map `map`'s
// (shadow_caster and sun_shadowed map + 1). Returns whether any draw takes it.
bool AimShadow(std::vector<ngl_vk_mesh_draw>& draws, uint64_t frame, const float camera[16], uint32_t map,
               float light_out[16]) {
  struct {
    float light[16];
    float camera[16];
  } s;
  std::memcpy(s.camera, camera, sizeof s.camera);
  // side169: the scene's sun (COD_SHADOW_POSITION, the place the game's own shadow cascades look from) first; the last
  // light set's main light only without it. Black Burn's last set was a tank's fixed light (0, -0.707, -0.707) while
  // the sun travels (0.433, 0.250, -0.866), so its shadows fell the wrong way.
  // [rexglue-native thread2] 2026-12-01 fix A phase 1 (#16, #18): with cod3_ngl_model_light "game", the world view's
  // own sun (its scene's default set, takelight::BeginTake), not the last node's or the last set's read
  const float* way = ModelLightFromGame() ? (takelight::g_shadow_way_known ? takelight::g_shadow_way : nullptr)
                     : g_sun.ok           ? g_sun.direction
                     : g_sun_way_known    ? g_sun_way
                                          : nullptr;
  if (!way) return false;
  double inverse[16];
  if (!Inverse4(s.camera, inverse)) return false;
  // the eye is where clip x, y and w are 0: clip (0, 0, 1, 0) back into the world, the inverse's third row; the view's
  // middle far away is clip (0, 0, 1, 1), the third and fourth rows
  // [rexglue-native thread2] 2026-11-24 rz: with cod3_native_reversed_depth, clip (0, 0, 1, 1) is the near plane's
  // middle (just short of it: the world's depth is WorldShare() of the range), still ahead of the eye; only the way
  // from the eye is used, so nothing changes here (and the light's matrix stays standard: 0 nearest the sun)
  const double* e = inverse + 8;
  const double far_w = inverse[11] + inverse[15];
  if (std::fabs(e[3]) < 1e-12 || std::fabs(far_w) < 1e-12) return false;
  double eye[3], ahead[3];
  for (int i = 0; i < 3; ++i) {
    eye[i] = e[i] / e[3];
    ahead[i] = (inverse[8 + i] + inverse[12 + i]) / far_w - eye[i];
  }
  ahead[2] = 0.0;  // along the ground (z is up)
  const double ahead_length = std::sqrt(ahead[0] * ahead[0] + ahead[1] * ahead[1]);
  double center[3] = {eye[0], eye[1], eye[2]};
  if (ahead_length > 1e-6) {
    for (int i = 0; i < 2; ++i) center[i] += ahead[i] / ahead_length * ShadowAhead();  // proven1128 (1)
  }
  // the light's frame: forward the way the sun travels, right and up across it
  double f[3] = {way[0], way[1], way[2]};
  const double f_length = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  if (!(f_length > 1e-6)) return false;
  for (double& v : f) v /= f_length;
  const double up0[3] = {std::fabs(f[2]) < 0.99 ? 0.0 : 1.0, 0.0, std::fabs(f[2]) < 0.99 ? 1.0 : 0.0};
  double r[3] = {up0[1] * f[2] - up0[2] * f[1], up0[2] * f[0] - up0[0] * f[2], up0[0] * f[1] - up0[1] * f[0]};
  const double r_length = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
  for (double& v : r) v /= r_length;
  const double u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
  // the center snapped to whole texels across the map, so the shadows don't crawl as the camera moves
  const double texel = kShadowWidth / kShadowTexels, half = kShadowWidth / 2.0;
  const double cr = std::round((center[0] * r[0] + center[1] * r[1] + center[2] * r[2]) / texel) * texel;
  const double cu = std::round((center[0] * u[0] + center[1] * u[1] + center[2] * u[2]) / texel) * texel;
  const double cf = center[0] * f[0] + center[1] * f[1] + center[2] * f[2];
  for (int i = 0; i < 3; ++i) {
    s.light[i * 4 + 0] = static_cast<float>(r[i] / half);
    s.light[i * 4 + 1] = static_cast<float>(u[i] / half);
    s.light[i * 4 + 2] = static_cast<float>(f[i] / (2.0 * kShadowDepth));
    s.light[i * 4 + 3] = 0.0f;
  }
  s.light[12] = static_cast<float>(-cr / half);
  s.light[13] = static_cast<float>(-cu / half);
  s.light[14] = static_cast<float>((kShadowDepth - cf) / (2.0 * kShadowDepth));
  s.light[15] = 1.0f;
  // rn46p (a trial): the game's own rows for this frame: x, y, w as they are, the depth as w - depth (the game's
  // grows toward the sun, ngl_vk's map keeps the smallest). rn46q: of the frame's matrices, the one most objects
  // were drawn with (ngl_vk has one map); the first frames' and then every 600th's matrices are logged.
  if (map == 0 && REXCVAR_GET(cod3_debug_ngl_side_shadow_game) && t_game_shadow.frame == frame &&
      t_game_shadow.count > 0) {  // (the trial's rows are the one view's)
    const GameShadowRows& kept = t_game_shadow;
    int most = 0;
    for (int k = 1; k < kept.count; ++k) {
      if (kept.objects[k] > kept.objects[most]) most = k;
    }
    const float (*rows)[4] = kept.rows[most];
    for (int i = 0; i < 4; ++i) {  // world x, y, z, then the constant
      s.light[i * 4 + 0] = rows[0][i];
      s.light[i * 4 + 1] = rows[1][i];
      s.light[i * 4 + 2] = rows[3][i] - rows[2][i];
      s.light[i * 4 + 3] = rows[3][i];
    }
    static std::atomic<int> said{0};
    if ((frame >= 3000 && said.load(std::memory_order_relaxed) < 3) || frame % 600 == 0) {
      if (said.fetch_add(1, std::memory_order_relaxed) < 24) {
        std::string text;
        char item[160];
        for (int k = 0; k < kept.count; ++k) {
          const float* x = kept.rows[k][0];
          const float* w = kept.rows[k][3];
          const float* y = kept.rows[k][1];
          std::snprintf(item, sizeof item, " | %d objects: w %.4f %.4f %.4f %.1f, x's length %.4f, y's %.4f",
                        kept.objects[k], w[0], w[1], w[2], w[3], std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]),
                        std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]));
          text += item;
        }
        for (int k = 0; k < kept.own_maps; ++k) {  // rn47a
          std::snprintf(item, sizeof item, " | own map %d: %d objects (%d placed), its box %.1f units, their places "
                        "spread %.1f %.1f %.1f", k, kept.own_objects[k], kept.own_placed[k], kept.own_box[k],
                        kept.own_high[k][0] - kept.own_low[k][0], kept.own_high[k][1] - kept.own_low[k][1],
                        kept.own_high[k][2] - kept.own_low[k][2]);
          text += item;
        }
        REXLOG_INFO("cod3: ngl side: rn46q the game's shadow rows (frame {}): {} matrices, the map through number {}; "
                    "{} objects' rows not read, {} past the eighth; {} objects with a map of their own ({} "
                    "different, rn46z):{}",
                    frame, kept.count, most + 1, kept.unread, kept.others, kept.own, kept.own_maps, text);
      }
    }
  }
  // rn46r: with the game's rows, a draw whose pass binds none takes no shadow (it still casts one)
  const bool game_rows = map == 0 && REXCVAR_GET(cod3_debug_ngl_side_shadow_game) &&
                         t_game_shadow.frame == frame && t_game_shadow.count > 0;
  int marked = 0, ground = 0;
  const bool world_shadowed = REXCVAR_GET(cod3_debug_ngl_side_world_shadow);
  for (ngl_vk_mesh_draw& d : draws) {
    if ((d.alpha == NGL_VK_ALPHA_BLEND && !d.corner_alpha) ||  // side195: the second layer is shadowed as the first
        std::memcmp(d.view_projection, s.camera, sizeof s.camera) != 0)
      continue;
    if (d.shading == NGL_VK_SHADE_LIGHTMAP && d.lightmap_scale > 0.0f && world_shadowed) {
      d.sun_shadowed = map + 1;  // side165: the lightmapped world takes the shadow, its sun x it (the shaders' DEPTHMAP kin)
      ++ground;
      continue;
    }
    if (d.shading != NGL_VK_SHADE_LIGHT) continue;
    if (d.shadow_caster != kNotGameCaster) d.shadow_caster = map + 1;  // fuelplnt: the game's casters only
    // rn46s: lvl o (rn46r: such a draw unshadowed) was a little worse than lvl m in Saint-Lo (7.12 against 7.00, the
    // sandbags' and crates' sixteenths 11.35 and 7.40 against 10.66 and 6.90). rn46t found why: no skinned pass's
    // rows were found (they lie past the 64 registers ReadVertexBinding keeps), so every soldier lost its shadow.
    // rn46u: ShadowRowsOf looks through the whole list; tried again behind cod3_debug_ngl_side_shadow_rowless (off:
    // every lit draw takes the shadow, as before).
    const bool unshadowed_without_rows = REXCVAR_GET(cod3_debug_ngl_side_shadow_rowless);
    const bool without_rows = game_rows && d.sun_shadowed == kNoShadowRows;
    d.sun_shadowed = unshadowed_without_rows && without_rows ? 0 : map + 1;
    if (without_rows && REXCVAR_GET(cod3_debug_ngl_side_shadow_rowless_mark)) {  // rn46v: seen by eye
      d.texture = 0;
      d.tint = 0xFF00FFu;
    }
    ++marked;
  }
  std::memcpy(light_out, s.light, sizeof s.light);
  // [acct2-bro] 2026-11-28 proven1128 (1) (cod3_debug_ngl_side_proven): the shadow's weight on the eye's level, by the
  // map's own coordinates as mesh.frag's sun_reaching takes them, out from the eye ahead (the view's way along the
  // ground), behind and across: the last distance at full weight and the first with none (in steps of 2 units)
  if (REXCVAR_GET(cod3_debug_ngl_side_proven) && (frame % 600 == 0 || frame == 3000) && ahead_length > 1e-6) {
    const double share = REXCVAR_GET(cod3_native_shadow_edge_fade) ? kShadowEdgeShare : 0.0;
    const auto weight_at = [&s, share](double x, double y, double z) {
      const double px = x * s.light[0] + y * s.light[4] + z * s.light[8] + s.light[12];
      const double py = x * s.light[1] + y * s.light[5] + z * s.light[9] + s.light[13];
      const double q = std::max(std::fabs(px), std::fabs(py));
      if (q >= 1.0) return 0.0;  // off the map: the full sun, no shadow
      return share > 0.0 ? std::clamp((1.0 - q) / share, 0.0, 1.0) : 1.0;
    };
    const double ax = ahead[0] / ahead_length, ay = ahead[1] / ahead_length;
    const double ways[3][2] = {{ax, ay}, {-ax, -ay}, {-ay, ax}};
    int full[3] = {0, 0, 0}, none[3] = {0, 0, 0};
    for (int k = 0; k < 3; ++k) {
      for (int at = 0; at <= 6000; at += 2) {
        const double w = weight_at(eye[0] + ways[k][0] * at, eye[1] + ways[k][1] * at, eye[2]);
        if (w >= 1.0) full[k] = at;
        if (w <= 0.0) {
          none[k] = at;
          break;
        }
      }
    }
    REXLOG_INFO("cod3: ngl side: proven1128 (1) frame {} map {}: center {:.1f} ahead, edge share {:.2f}; on the eye's "
                "level the full shadow reaches {} / {} / {} units (ahead / behind / across), none from {} / {} / {}; "
                "at the eye the weight is {:.3f}",
                frame, map + 1, ShadowAhead(), share, full[0], full[1], full[2], none[0], none[1], none[2],
                weight_at(eye[0], eye[1], eye[2]));
  }
  if (!g_quiet || g_live_shot)  // rn42t: and the live frames saved (debug only)
    REXLOG_INFO("cod3: ngl side: frame {}: the sun's shadow{}: {} draws cast and take it, {} lightmapped take it; eye "
                "({:.0f} {:.0f} {:.0f}), map center ({:.0f} {:.0f} {:.0f}), the sun traveling {:.3f} {:.3f} {:.3f}",
                frame, map ? fmt::format(" (map {})", map + 1) : std::string(), marked, ground, eye[0], eye[1], eye[2],
                center[0], center[1], center[2], f[0], f[1], f[2]);
  return marked > 0;
}

// side108, split (thread2 2026-11-24): the frame's maps. The sun-lit draws (not blended) are grouped by their view,
// the scissor rectangle SplitScissor gave them (none: the whole picture, a single screen's one view), in the order
// of their rectangles' top-left corners (top first, then left), so a view keeps its map from frame to frame. Each
// view's map follows the view-projection most of its sun-lit draws share: its world camera (the gun's scene, nearer,
// has far fewer). Up to NGL_VK_SUN_SHADOWS views; ties in a view go to the lower view-projection (std::map's order).
SunShadow ShadowFor(std::vector<ngl_vk_mesh_draw>& draws, uint64_t frame) {
  SunShadow s;
  // [rexglue-native thread2] 2026-12-07 lowspec: Shadow quality "Off" (F2 > VIDEO > Quality, the low-end preset): the
  // game draws its maps empty (game/shadows.h), so no sun shadow map here either: the debug switch's own way out,
  // the sun undimmed. It had been drawn natively whatever the setting, so "Off" saved no GPU time.
  if (!REXCVAR_GET(cod3_debug_ngl_side_shadow) || cod3::DynamicShadowsOff()) return s;
  using Rect = std::array<int64_t, 4>;  // y, x, height, width: sorted top first, then left
  std::map<Rect, std::map<std::array<float, 16>, int>> views;
  for (const ngl_vk_mesh_draw& d : draws) {
    if (d.shading != NGL_VK_SHADE_LIGHT || d.alpha == NGL_VK_ALPHA_BLEND) continue;
    const Rect rect = d.scissor_width ? Rect{d.scissor_y, d.scissor_x, d.scissor_height, d.scissor_width}
                                      : Rect{0, 0, 0, 0};
    std::array<float, 16> vp;
    std::memcpy(vp.data(), d.view_projection, sizeof d.view_projection);
    views[rect][vp]++;
  }
  // In split screen a few sun-lit draws come without a player's part (15 in mp_merv's 2-4 player tests: drawn over
  // the whole picture); they would take a map of their own, the first, and push the fourth player's out. A frame
  // with players' parts gives maps to those alone (those draws had no map before either: none had their camera).
  const bool split = views.size() > 1 || (views.size() == 1 && views.begin()->first[3] != 0);
  for (const auto& [rect, counts] : views) {
    if (s.count == NGL_VK_SUN_SHADOWS) break;
    if (split && rect[3] == 0) continue;
    const auto best = std::max_element(counts.begin(), counts.end(),
                                       [](const auto& a, const auto& b) { return a.second < b.second; });
    // a view whose camera is another view's already (the same camera, two rectangles) shares that map
    bool known = false;
    for (uint32_t k = 0; k < s.count; ++k) known = known || std::memcmp(s.camera[k], best->first.data(), 64) == 0;
    if (known) continue;
    std::memcpy(s.camera[s.count], best->first.data(), sizeof s.camera[0]);
    if (AimShadow(draws, frame, s.camera[s.count], s.count, s.light[s.count])) ++s.count;
  }
  s.ok = s.count > 0;
  return s;
}
#endif

#if defined(COD3_NGL_VK)
// side120: the native picture in the game's window. It is handed to the presenter as the guest output, as the
// emulated GPU's swap does, so the window shows it with everything the presenter adds (its scaling and effects, the
// overlays). [microstutter] 2026-12-21 How: 23b_picture_queue.inc. What is counted here is for the live lines.
struct Feed {
  bool failed = false;
  uint64_t shown = 0;
  // side121: since the last live line (OnListSend): pictures handed over, pictures left out, and the drawing
  // thread's time in the hand-over
  uint64_t handed = 0, dropped = 0;
  double show_ms = 0.0;
};
Feed g_feed;

int64_t SteadyUs(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count();
}
// [acct2-bro] 2026-11-14 rn92c: the clock of the frame being drawn (server_step's FrameClockMicroseconds), set on the
// game's main thread at the list send before the frame is drawn or posted to the worker; read where it is shown (the
// worker is idle when it is set: OnListSend waits for it first). 0: none (cod3mp, or no frame yet).
int64_t g_live_clock_us = 0;
// [rexglue-native thread2 vmalign] 2026-12-07 part B: the fades' render instant (fadewire::BeginFrame), the frame
// being drawn's clock; 0: none (cod3mp: the fades take the steady clock then)
int64_t FadeClockUs() { return g_live_clock_us; }
int64_t FrameClockNow() {
#if !defined(COD3_MP)
  return cod3::server_step::FrameClockMicroseconds();
#else
  return 0;
#endif
}
// [acct2-bro] 2026-11-14 rn92d / rn92e: cod3_native_present_pacing. When a picture is handed to the window: the moment
// it should reach it, its frame's clock plus the delay (fixed, or the 90th percentile of the last 64 pictures' gaps
// from their clocks to here, those over 20 ms left out); 0 when off. The picture queue waits for it.
int64_t PaceTarget() {
  const int32_t mode = REXCVAR_GET(cod3_native_present_pacing);
  if (mode <= 0 || g_live_clock_us <= 0) return 0;
  using Clock = std::chrono::steady_clock;
  constexpr int64_t kMostUs = 20000;
  static int64_t gaps[64] = {};
  static size_t count = 0, next = 0;
  static bool said = false;
  const int64_t gap = SteadyUs(Clock::now()) - g_live_clock_us;
  if (gap >= 0 && gap <= kMostUs) {
    gaps[next] = gap;
    next = (next + 1) % 64;
    count = std::min<size_t>(count + 1, 64);
  }
  int64_t delay = mode;
  if (mode == 1) {
    if (count < 16) return 0;  // not enough pictures yet to know the frames' gaps
    int64_t sorted[64];
    std::copy(gaps, gaps + count, sorted);
    std::nth_element(sorted, sorted + count * 9 / 10, sorted + count);
    delay = sorted[count * 9 / 10];
  }
  if (!said) {
    said = true;
    REXLOG_INFO("cod3: ngl side: rn92d each picture shown {} after its frame's clock (cod3_native_present_pacing)",
                mode == 1 ? std::string("the recent frames' 90th percentile")
                          : std::to_string(mode) + " microseconds");
  }
  return delay > gap ? g_live_clock_us + delay : 0;  // already that late: at once
}
// [microstutter] 2026-12-21
int64_t g_live_input_ns = 0;  // when the input of the frame being drawn was read (steady clock; 0: not known)
// [microstutter] 2026-12-21 the picture queue (23b_picture_queue.inc)
void HandPictureOnGpu(uint8_t* base);
void HandPictureFromCpu(uint8_t* base, const uint8_t* rgba, uint32_t width, uint32_t height);

// The window's presenter, and its Vulkan device in device when the window is drawn by Vulkan (else nullptr)
rex::ui::Presenter* WindowPresenter(const rex::ui::vulkan::VulkanDevice*& device) {
  auto* kernel = rex::system::kernel_state();
  auto* runtime = kernel ? kernel->emulator() : nullptr;
  auto* graphics = runtime ? runtime->graphics_system() : nullptr;
  auto* provider = graphics ? dynamic_cast<rex::ui::vulkan::VulkanProvider*>(graphics->provider()) : nullptr;
  device = provider ? provider->vulkan_device() : nullptr;
  return graphics ? graphics->presenter() : nullptr;
}

// [rexglue-native thread2] 2026-11-24 (SDK 0322): tells the presenter whether the guest output it shows is the native
// picture, drawn at exactly the size it is shown at (never scaled), or the emulated GPU's (scaled as before). Called
// at each native frame's hand-over; the presenter is told only when it changes.
void PresentExact(bool exact) {
#if defined(REX_UI_PRESENTER_GUEST_OUTPUT_NEVER_SCALED)
  static int told = -1;  // -1: not yet
  if (told == int(exact)) return;
  const rex::ui::vulkan::VulkanDevice* device = nullptr;
  rex::ui::Presenter* presenter = WindowPresenter(device);
  if (!presenter) return;
  presenter->SetGuestOutputNeverScaled(exact);
  told = int(exact);
  REXLOG_INFO("cod3: ngl side: the window {} the native picture between a resize and the next picture",
              exact ? "never scales" : "may stretch");
#else
  (void)exact;
#endif
}

// side210: ngl_vk on the presenter's own device (cod3_native_shared_device). It submits to the presenter's graphics
// queue, which the SDK guards with a mutex (VulkanDevice::AcquireQueue), so ngl_vk holds it around each use: taken and
// let go on the same thread.
thread_local std::optional<rex::ui::vulkan::VulkanDevice::Queue::Acquisition> t_queue_hold;

void* HoldQueue(void* user) {
  const auto* device = static_cast<const rex::ui::vulkan::VulkanDevice*>(user);
  t_queue_hold.emplace(device->AcquireQueue(device->queue_family_graphics_compute(), 0));
  return t_queue_hold->queue();
}

void ReleaseQueue(void*) { t_queue_hold.reset(); }

bool g_shared_device = false;  // ngl_vk draws on the presenter's device and hands its pictures over on the GPU
int g_gpu_hand_over_failures = 0;

// A Vulkan handle as the 64-bit value ngl_vk.h takes (a pointer on 64-bit builds)
template <typename Handle>
uint64_t HandleBits(Handle handle) {
  if constexpr (std::is_pointer_v<Handle>) {
    return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
  } else {
    return static_cast<uint64_t>(handle);
  }
}

// [rexglue-native thread2] 2026-11-24 (owner 07:48: the native renderer draws the required resolution, never scaled up
// or down; audit dev drafts NATIVE-RES-AUDIT.md fix 3): the native picture is exactly the window's picture, where the
// presenter shows it (cod3::GetWindowPicture: the window or screen with the picture's shape, its bars or its stretch,
// by the presenter's own rule), and it is handed to the presenter with that shape, so the presenter copies it one to
// one. Was the render plan's size (with cod3_render_percent and the named resolutions) forced to 16:9
// (FitSixteenByNine), chosen once at start: a 2560x1080 window got a 1920x1080 picture with bars, 75% got 1440x810
// stretched, a resize was stretched until the next start. The picture's shape is the game's (game/ultrawide.cpp: the
// 3D view widened or narrowed by the aspect math, Hor+, the 2D placed for it), which the native side takes with each
// scene's projection, so only the size is chosen here. The render plan is what the emulated GPU draws; the native
// picture doesn't use it. The Resolution scale (cod3_render_percent) changes the size of the 3D world in this picture,
// never the picture's own (SceneScale).
struct NativePicture {
  uint32_t width = 0, height = 0;    // the drawn picture (before cod3_native_antialiasing)
  uint32_t shape_x = 16, shape_y = 9;
  cod3::WindowPicture window;        // where it goes (window_width 0: not known)
  const char* from = "";
};
cod3::WindowPicture g_window_picture_now;  // the window's picture the target was last sized for

NativePicture NativePictureNow() {
  NativePicture n;
  if (cod3::GetWindowPicture(&n.window)) {
    n.width = n.window.picture_width;
    n.height = n.window.picture_height;
    if (n.window.drawn_width) {  // [win-builds] 2026-12-01 res-fix rev 3.3: a chosen size, scaled by ngl_vk
      n.width = n.window.drawn_width;
      n.height = n.window.drawn_height;
    }
    n.shape_x = n.window.shape_x;
    n.shape_y = n.window.shape_y;
    n.from = "the window's picture";
  } else {
    // Before the first UI frame (the window's size not noted yet): the plan's display size, made for the window at
    // start; the next frame after the window is known follows it (FollowWindowPicture)
    const cod3::RenderPlan plan = cod3::GetRenderPlan();
    n.width = plan.display_width;
    n.height = plan.display_height;
    n.from = "the start's plan for the window";
    if (n.width && n.height) {
      const float shape = static_cast<float>(n.width) / static_cast<float>(n.height);
      cod3::ShapeRatio(cod3::IsSixteenByNine(shape) ? cod3::kSixteenByNine : shape, &n.shape_x, &n.shape_y);
    }
  }
  if (!n.width || !n.height) {
    n.width = 1280;
    n.height = 720;
    n.shape_x = 16;
    n.shape_y = 9;
    n.from = "nothing better known";
  }
  return n;
}

// The 2D screen's height for a picture of this size (g_screen_height)
float ScreenHeightFor(uint32_t width, uint32_t height) {
  return kScreenWidth * static_cast<float>(height) / static_cast<float>(width);
}

// How the presenter shows the native picture in the window (the presenter's own placement, PictureInView), one line
void LogPlacement(const char* when) {
  const cod3::WindowPicture& w = g_window_picture_now;
  if (!w.window_width) {
    REXLOG_INFO("cod3: ngl side: {}: the native picture is {}x{}; the window's size isn't known yet", when,
                g_shown_width, g_shown_height);
    return;
  }
  const bool same = w.picture_width == g_shown_width && w.picture_height == g_shown_height;
  // [rexglue-native thread2] 2026-12-01 first frame: a chosen size is scaled into the window by ngl_vk itself (its
  // output image is the window's size, SetShownPicture), as Display scaling says; only a picture without one that
  // isn't the window's size would be scaled by the presenter (the old wording said that for both)
  const std::string how = same ? std::string("same size, exact")
                          : w.drawn_width ? fmt::format("scaled by ngl_vk (Display scaling: {} the window)",
                                                        cod3::DisplayScalingWords(w.fit))
                                          : std::string("NOT the same size: the presenter scales it");
  REXLOG_INFO("cod3: ngl side: {}: the native picture ({}x{}, shape {}:{}) is shown at {},{} as {}x{} in the window's "
              "{}x{}: {}",
              when, g_shown_width, g_shown_height, g_shape_x, g_shape_y, w.picture_x, w.picture_y, w.picture_width,
              w.picture_height, w.window_width, w.window_height, how);
}

// [win-builds] 2026-12-01 res-fix rev 3.3: how ngl_vk fills the window or the output image with a target of another
// size (NGL_VK_FIT_ASPECT, _STRETCH, _CENTER; cod3_display_scaling), between frames. With no chosen size the target
// is the window's picture itself and the fit is ngl_vk's own default (ASPECT), as before.
void ApplyWindowFit(int fit) {
#if defined(NGL_VK_WINDOW_FIT)
  if (fit == g_window_fit || !g_target_chosen.load(std::memory_order_relaxed)) return;
  ngl_vk_set_window_fit(fit);
  if (g_window_fit != -1 || fit != cod3::kScalingFit)
    REXLOG_INFO("cod3: ngl side: the picture is {} the window (Display scaling)", cod3::DisplayScalingWords(fit));
  g_window_fit = fit;
#else
  (void)fit;
#endif
}

// The size ngl_vk draws the 3D world at now (g_target_*). Before ngl_vk has started there is no such answer, and the
// size stays the picture's.
void TakeSceneSize() {
#if defined(NGL_VK_SCENE_SCALE)
  ngl_vk_scene_size(&g_target_width, &g_target_height);
#endif
}

// The Resolution scale, cod3_render_percent: the share of the shown picture's width and height the 3D world is drawn at.
// The HUD, the menus, the text and the films keep every pixel of the picture; ngl_vk scales the world
// (ngl_vk_set_scene_scale). Added 2026-12-23: until then only the emulated plan followed the setting.
class SceneScale {
 public:
  // Between two frames: a changed setting is drawn from the next one on. A size that can't be made is said once and
  // tried again only when the setting changes.
  void Follow() {
#if defined(NGL_VK_SCENE_SCALE)
    const uint32_t percent = cod3::RenderPercentSetting();
    if (percent == percent_) return;
    percent_ = percent;
    if (ngl_vk_set_scene_scale(percent) != 0) {
      REXLOG_WARN("cod3: ngl side: Resolution scale {}%: that size can't be made; the 3D world stays {}x{}", percent,
                  g_target_width, g_target_height);
      return;
    }
    TakeSceneSize();
    REXLOG_INFO("cod3: ngl side: Resolution scale {}%: the 3D world is drawn at {}x{}, shown at {}x{}", percent,
                g_target_width, g_target_height, g_shown_width, g_shown_height);
#endif
  }

 private:
  uint32_t percent_ = 100;  // the setting last given to ngl_vk, which starts at 100
};
SceneScale g_scene_scale;

// Sets the sizes that follow the shown picture (g_shown_*, g_target_*, g_screen_height, g_shape_*)
void SetShownPicture(const NativePicture& n) {
  g_shown_width = n.width;
  g_shown_height = n.height;
  g_target_width = n.width * g_target_scale;
  g_target_height = n.height * g_target_scale;
  TakeSceneSize();
  g_screen_height = ScreenHeightFor(n.width, n.height);
  g_shape_x = n.shape_x;
  g_shape_y = n.shape_y;
  g_window_picture_now = n.window;
  // [win-builds] 2026-12-01 res-fix rev 3.3: the image it is copied into on the GPU, and how ngl_vk fills it
  if (n.window.drawn_width && n.window.window_width) {
    g_output_width = n.window.window_width;
    g_output_height = n.window.window_height;
    // [win-builds] rev 3.3.1: the window's exact shape (ShapeRatio rounds it, and keeps it between 4:3 and its widest,
    // which put bars, a crop with the overscan cutoff, or a squash on a portrait window), so the presenter paints the
    // image one to one and ngl_vk_output alone places the picture in it
    cod3::ExactShape(g_output_width, g_output_height, &g_output_shape_x, &g_output_shape_y);
  } else {
    g_output_width = n.width;
    g_output_height = n.height;
    g_output_shape_x = n.shape_x;
    g_output_shape_y = n.shape_y;
  }
  ApplyWindowFit(n.window.drawn_width ? n.window.fit : cod3::kScalingFit);
}

// [rexglue-native thread2] 2026-11-24: the MSAA samples a pixel: cod3_native_msaa (1, 2, 4, 8), or more when the old
// supersampling setting cod3_native_antialiasing asks for more (4 -> 4x, 9 or 16 -> 8x; 2-3 -> 2x), so a settings file
// that had supersampling still gets anti-aliasing, now drawn at the picture's own size. ngl_vk takes fewer where the
// GPU or its budget can't (ngl_vk_set_msaa, ngl_vk_set_target_size).
uint32_t MsaaAsked() {
  const uint32_t msaa = static_cast<uint32_t>(std::clamp(REXCVAR_GET(cod3_native_msaa), 1, 8));
  const int32_t old = std::clamp(REXCVAR_GET(cod3_native_antialiasing), 1, 16);
  const uint32_t from_old = old >= 9 ? 8u : old >= 4 ? 4u : old >= 2 ? 2u : 1u;
  if (from_old > msaa)
    REXLOG_INFO("cod3: ngl side: cod3_native_antialiasing {} (supersampling, no longer drawn) asks for {}x MSAA at the "
                "picture's own size instead (cod3_native_msaa {})",
                old, from_old, msaa);
  return std::max(msaa, from_old);
}

// [win-builds] 2026-11-30 res-fix (owner 11-30: "Make the resolutions function properly without any shortcuts"; the
// CoD3 thread: the device's real limits, not a flat 7680x4320): a picture larger than this graphics card's largest
// target (ngl_vk_max_target_size) is made smaller with its shape kept, said in the log; F2 and the resolution
// choices refuse such a size before it gets here (render_resolution.cpp NativeSizeAllowed), so this is only for a
// window made that large by hand. Was a fixed 7680x4320 ("ngl_vk's 8K"), which ngl_vk itself never had.
void KeepWithinDevice(NativePicture* n) {
  uint32_t most_w = 0, most_h = 0;
  if (!cod3::NativeTargetLimit(&most_w, &most_h) || (n->width <= most_w && n->height <= most_h)) return;
  const double shrink = std::min(double(most_w) / n->width, double(most_h) / n->height);
  REXLOG_WARN("cod3: ngl side: {}x{} is more than this graphics card draws ({}x{}): drawn at {}x{} and fitted to the "
              "window",
              n->width, n->height, most_w, most_h, uint32_t(n->width * shrink), uint32_t(n->height * shrink));
  n->width = static_cast<uint32_t>(n->width * shrink);
  n->height = static_cast<uint32_t>(n->height * shrink);
}

void ChooseTargetSize() {
  const std::string asked = REXCVAR_GET(cod3_native_resolution);
  if (!asked.empty())
    REXLOG_WARN("cod3: ngl side: cod3_native_resolution \"{}\" isn't used: the native picture is drawn at the "
                "window's own size, never scaled (owner 2026-11-24)",
                asked);
  NativePicture n = NativePictureNow();
  KeepWithinDevice(&n);  // [win-builds] 2026-11-30 res-fix: the card's own limit (was a fixed 7680x4320)
  // [rexglue-native thread2] 2026-11-24 (owner 07:48: no drawing bigger and shrinking; MSAA at the output size, the
  // owner's choice for anti-aliasing): the target is never a multiple of the shown size any more. Was rn61a:
  // cod3_native_antialiasing 4/9/16 drew the picture 2-4 times larger each way and averaged it down (supersampling).
  // That setting now asks for MSAA at the picture's own size instead (MsaaAsked).
  g_target_scale = 1;
  SetShownPicture(n);
  REXLOG_INFO("cod3: ngl side: the native picture is drawn at {}x{} ({})", g_target_width, g_target_height, n.from);
  LogPlacement("start");
}

#if defined(NGL_VK_SET_TARGET_SIZE)
// [rexglue-native thread2] 2026-11-24: at the start of each native frame, before anything is drawn (ngl_vk's "between
// frames"): when the window's picture has changed (a resize, fullscreen, the picture shape or the bars), the target
// becomes its size (ngl_vk_set_target_size), so the next picture is again drawn at exactly the size it is shown at.
// The game's own projection and 2D follow the window at once (game/ultrawide.cpp), so the picture's shape and its
// contents change together. On failure (said once a size) the old target stays and the presenter scales it.
// The Resolution scale is followed here too: it is the same kind of change, at the same moment.
void FollowWindowPicture() {
  g_scene_scale.Follow();
  cod3::WindowPicture now;
  if (!cod3::GetWindowPicture(&now)) return;
  const cod3::WindowPicture& was = g_window_picture_now;
  if (now.window_width == was.window_width && now.window_height == was.window_height &&
      now.picture_x == was.picture_x && now.picture_y == was.picture_y && now.picture_width == was.picture_width &&
      now.picture_height == was.picture_height && now.shape_x == was.shape_x && now.shape_y == was.shape_y &&
      now.drawn_width == was.drawn_width && now.drawn_height == was.drawn_height && now.fit == was.fit)
    return;
  NativePicture n = NativePictureNow();
  KeepWithinDevice(&n);  // [win-builds] 2026-11-30 res-fix
  if (n.width == g_shown_width && n.height == g_shown_height) {  // only the place, the window or the shape moved
    SetShownPicture(n);
    LogPlacement("the window's picture moved");
    return;
  }
  const uint32_t was_width = g_shown_width, was_height = g_shown_height;
  static uint64_t failed_size = 0;
  const uint64_t size_key = uint64_t{n.width} << 32 | n.height;
  if (ngl_vk_set_target_size(n.width * g_target_scale, n.height * g_target_scale) != 0) {
    if (failed_size != size_key) {
      failed_size = size_key;
      REXLOG_WARN("cod3: ngl side: the native picture can't be remade at {}x{} for the window; it stays {}x{} and "
                  "the presenter scales it",
                  n.width * g_target_scale, n.height * g_target_scale, was_width, was_height);
    }
    g_window_picture_now = n.window;  // not tried again until the window's picture changes again
    return;
  }
  failed_size = 0;
  SetShownPicture(n);
  REXLOG_INFO("cod3: ngl side: the native picture follows the window: drawn at {}x{} (was {}x{}), the 3D world "
              "at {}x{}",
              g_shown_width, g_shown_height, was_width, was_height, g_target_width, g_target_height);
  LogPlacement("resize");
}
#endif

// [acct2-bro] 2026-11-12 rn52a: the most samples the Anisotropic filtering setting asks for (1: none). The setting is
// the SDK's anisotropic_override, by which the game's own renderer path filters every texture that has smaller levels
// and is read smoothly: -1 the game's own choice for each texture (not read natively yet: none here), 0 off,
// 1..5 = 1, 2, 4, 8, 16 samples (the default 3: 4). The native picture was drawn without any, so the ground ahead
// was smeared where the game's is crisp.
float AnisotropyAsked() {
  if (!REXCVAR_GET(cod3_debug_ngl_side_anisotropy) || !rex::cvar::GetFlagInfo("anisotropic_override")) return 1.0f;
  const int chosen = std::atoi(rex::cvar::GetFlagByName("anisotropic_override").c_str());
  if (chosen < 2 || chosen > 5) return 1.0f;
  return static_cast<float>(1 << (chosen - 1));
}

// Starts ngl_vk: on the presenter's device with cod3_native_shared_device (on its own device if that fails), else on
// its own. Returns 0 when it is ready.
// [win-builds] 2026-11-30 res-fix rev 3.2 (the CoD3 thread: the first target chosen against the device's limit, not
// left to ngl_vk_init): ngl_vk_init and ngl_vk_init_on_device make a first target over this GPU's limit smaller, its
// shape kept (ngl_vk.c fit_first_target); the sizes here follow the one it made, so F2's Now line and the picture's
// placement say what is drawn. Before the started flag is set (NativeDrawnSize reads these after it).
void TakeStartedTargetSize() {
#if defined(NGL_VK_TARGET_SIZE)
  uint32_t w = 0, h = 0;
  if (ngl_vk_target_size(&w, &h) != 0 || (w == g_target_width && h == g_target_height)) return;
  REXLOG_WARN("cod3: ngl side: the first target is {}x{}, not the {}x{} asked: this graphics card makes none larger",
              w, h, g_target_width, g_target_height);
  g_target_scale = 1;
  g_target_width = w;
  g_target_height = h;
  g_shown_width = w;
  g_shown_height = h;
  g_screen_height = ScreenHeightFor(w, h);
#endif
}

#if defined(NGL_VK_PIPELINE_CACHE)
// [rexglue-native thread2] 2026-12-07 vkcache: ngl_vk's pipeline cache file, one per program (cod3, cod3mp),
// beside the SDK's own shader cache: the runtime's cache_root (userdata/cache in the game folder,
// Cod3App::OnConfigurePaths, or the cache_root / user_data_root the player gave), so the game stays portable as the
// owner asked ([setup-layout] 2026-11-24); the game folder's userdata/cache if there is no runtime yet. Before ngl_vk
// starts (a setting there).
void NamePipelineCache() {
#if defined(COD3_MP)
  constexpr const char* kName = "cod3mp";
#else
  constexpr const char* kName = "cod3";
#endif
  std::filesystem::path folder;
  if (const rex::Runtime* runtime = rex::Runtime::instance(); runtime && !runtime->cache_root().empty())
    folder = runtime->cache_root() / "ngl_vk";
  else if (!cod3::user_root::DataRoot().empty())
    folder = cod3::user_root::DataRoot() / "userdata" / "cache" / "ngl_vk";
  const std::string utf8 = folder.empty() ? std::string() : cod3::PathToUtf8(folder);  // ngl_vk takes UTF-8
  if (ngl_vk_set_pipeline_cache_name(kName, utf8.empty() ? nullptr : utf8.c_str()) != 0)
    REXLOG_WARN("cod3: ngl side: ngl_vk's pipeline cache can't use {}: pipelines are compiled at every start", utf8);
}
#endif

int StartNglVk() {
  // [rexglue-native] 2026-11-09: ngl_vk opens the system's Vulkan loader itself (it no longer links one, so Windows
  // builds have it too): which one, or that there is none
  const char* loader = ngl_vk_loader();
  REXLOG_INFO("cod3: ngl side: ngl_vk's Vulkan loader: {}", loader ? loader : "none found (ngl_vk can't start)");
  if (!loader) return -1;
  ChooseTargetSize();  // [rexglue-native] 2026-11-09
#if defined(NGL_VK_PIPELINE_CACHE)
  NamePipelineCache();  // [rexglue-native thread2] 2026-12-07 vkcache
#endif
  ngl_vk_set_geometry_on_gpu(REXCVAR_GET(cod3_native_gpu_geometry) ? 1 : 0);  // side220
#if defined(NGL_VK_ANISOTROPY)
  const float anisotropy = AnisotropyAsked();  // [acct2-bro] 2026-11-12 rn52a
  ngl_vk_set_anisotropy(anisotropy, 0);
#endif
#if defined(NGL_VK_ANISOTROPY_FLOOR)
  // [rexglue-native thread2] 2026-12-01 weapon-p1: before the start, so ngl_vk's own device turns samplerAnisotropy
  // on whenever the GPU has it (the game's own per-texture anisotropy needs it even with the setting at "Game
  // default"); the floor then follows the setting every frame (ZprobeAndProofs)
  ngl_vk_set_anisotropy_floor(anisotropy);
#endif
#if defined(NGL_VK_ZPROBE)
  // [rexglue-native thread2] 2026-12-01 weapon-p1: the probe asked for at the start: ngl_vk's own device turns
  // fragmentStoresAndAtomics on when it can (the window's device always has it: the SDK requires it)
  if (REXCVAR_GET(cod3_debug_weapon_zprobe) > 0) ngl_vk_debug_zprobe(1, 0, 0, 1);
#endif
#if defined(NGL_VK_OUTPUT_BOX)
  ngl_vk_set_shown_scale(g_target_scale);  // [acct2-bro] 2026-11-12 rn61a
#endif
#if defined(NGL_VK_MSAA)
  ngl_vk_set_msaa(MsaaAsked());  // [acct2-bro] rn113; [rexglue-native thread2] 2026-11-24: and cod3_native_antialiasing
#endif
#if defined(NGL_VK_F1_PROBE)
  {  // [rexglue-native thread2] 2026-12-01 tr7 F1 probe: before ngl_vk makes its instance and device
    uint32_t limit = 0;
    const uint32_t switches = F1ProbeAsked(&limit);
    if (switches) {
      ngl_vk_set_f1_probe(switches, limit);
      REXLOG_INFO("cod3: ngl side: tr7 F1 probe: switches 0x{:03x}, grass draws a view {} (0: all)", switches, limit);
    }
  }
#endif
#if defined(NGL_VK_EFFECT_COUNT)
  ngl_vk_set_effect_count(1, 0);  // [acct2-bro] 2026-11-22 rn114: counted (cod3_native_fx_governor: if used)
#endif
#if defined(NGL_VK_REVERSED_DEPTH)
  // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth, before init so its pipelines are made that way
  // (no rebuild at the first draw); Dump latches it again each frame
  if (REXCVAR_GET(cod3_native_reversed_depth)) {
    ngl_vk_set_reversed_depth(1);
    g_reversed_told = true;
  }
#endif
#if defined(NGL_VK_BLOCK_TEXTURES)
  // [acct2-bro] 2026-11-23 c3camo v2: BC7 camo textures as their blocks. ngl_vk's own device turns
  // textureCompressionBC on when the GPU has it. The window's device (cod3_native_shared_device) never has it on: the
  // ReXGlue SDK's vulkan_device.cpp turns on only the features it lists and textureCompressionBC isn't one, so 0 here,
  // and BC7 camos are decoded on the CPU there (ngl_camo falls back by itself)
  ngl_vk_set_block_textures(1, 0);
#endif
  // [acct2-bro] 2026-11-12 rn61b: anti-aliasing (g_target_scale above 1) asks for the hand-over on the GPU too
  if (g_native.load(std::memory_order_relaxed) &&
      (REXCVAR_GET(cod3_native_shared_device) || g_target_scale > 1)) {
    const rex::ui::vulkan::VulkanDevice* device = nullptr;
    WindowPresenter(device);
#if defined(NGL_VK_ANISOTROPY)
    // [acct2-bro] 2026-11-12 rn52a: the window's device has the feature on when its GPU has it
    if (device) ngl_vk_set_anisotropy(anisotropy, device->properties().samplerAnisotropy ? 1 : 0);
#endif
#if defined(NGL_VK_PIPELINE_CACHE)
    // [rexglue-native thread2] 2026-12-07 vkcache: hits and misses in its summaries when the window's device is
    // Vulkan 1.3 (creation feedback is core there; the SDK asks for 1.3 and its device's apiVersion is the one in
    // effect)
    if (device) {
      const bool feedback = device->properties().apiVersion >= VK_MAKE_API_VERSION(0, 1, 3, 0);
      ngl_vk_set_pipeline_cache_feedback(feedback ? 1 : 0);
    }
#endif
    if (device && ngl_vk_init_on_device(g_target_width, g_target_height, device->vulkan_instance()->instance(),
                                        device->physical_device(), device->device(),
                                        device->queue_family_graphics_compute(), 0, HoldQueue, ReleaseQueue,
                                        const_cast<void*>(static_cast<const void*>(device))) == 0) {
      g_shared_device = true;
      REXLOG_INFO("cod3: ngl side: ngl_vk draws on the window's own Vulkan device; pictures go to it on the GPU");
#if defined(NGL_VK_MSAA)
      REXLOG_INFO("cod3: ngl side: rn113 MSAA: asked {}, in use {} (1: none)", REXCVAR_GET(cod3_native_msaa),
                  ngl_vk_msaa());  // [acct2-bro] 2026-11-22
#endif
#if defined(NGL_VK_ANISOTROPY)
      REXLOG_INFO("cod3: ngl side: rn52a anisotropic filtering: asked {:.0f}, in use {:.0f} (1: none)", anisotropy,
                  ngl_vk_anisotropy());  // [acct2-bro] 2026-11-12
#endif
      TakeStartedTargetSize();  // [win-builds] res-fix rev 3.2
      g_target_chosen.store(true, std::memory_order_release);  // [win-builds] res-fix: ngl_vk is up, its limit known
      // [rexglue-native thread2] 2026-12-01 the player's Display scaling before the first present: with the window's
      // picture not known yet, the fallback was kScalingFit (bars) whatever cod3_display_scaling said (sdkbuild pf2st).
      ApplyWindowFit(g_window_picture_now.drawn_width ? g_window_picture_now.fit : cod3::DisplayScaling());  // rev 3.3
      return 0;
    }
    REXLOG_WARN("cod3: ngl side: ngl_vk can't draw on the window's Vulkan device ({}); it uses one of its own",
                device ? "ngl_vk_init_on_device failed" : "the window isn't drawn by Vulkan");
  }
  if (g_target_scale > 1) {  // [acct2-bro] 2026-11-12 rn61a: the averaging is ngl_vk_output's, on the GPU hand-over
    REXLOG_WARN("cod3: ngl side: rn61a cod3_native_antialiasing needs the hand-over on the GPU (cod3_native_vulkan "
                "and a window drawn by Vulkan), which this start doesn't have; the picture is drawn at {}x{} without "
                "it", g_shown_width, g_shown_height);
    g_target_scale = 1;
    g_target_width = g_shown_width;
    g_target_height = g_shown_height;
#if defined(NGL_VK_OUTPUT_BOX)
    ngl_vk_set_shown_scale(1);
#endif
  }
  const int started = ngl_vk_init(g_target_width, g_target_height);
#if defined(NGL_VK_MSAA)
  if (started == 0) {  // [acct2-bro] 2026-11-22 rn113
    REXLOG_INFO("cod3: ngl side: rn113 MSAA: asked {}, in use {} (1: none)", REXCVAR_GET(cod3_native_msaa),
                ngl_vk_msaa());
  }
#endif
#if defined(NGL_VK_ANISOTROPY)
  if (started == 0) {  // [acct2-bro] 2026-11-12 rn52a
    REXLOG_INFO("cod3: ngl side: rn52a anisotropic filtering: asked {:.0f}, in use {:.0f} (1: none)", anisotropy,
                ngl_vk_anisotropy());
  }
#endif
  if (started == 0) {  // [win-builds] res-fix: as above (rev 3.2: the size it made first)
    TakeStartedTargetSize();
    g_target_chosen.store(true, std::memory_order_release);
    // [rexglue-native thread2] 2026-12-01 the player's Display scaling before the first present: with the window's
    // picture not known yet, the fallback was kScalingFit (bars) whatever cod3_display_scaling said (sdkbuild pf2st).
    ApplyWindowFit(g_window_picture_now.drawn_width ? g_window_picture_now.fit : cod3::DisplayScaling());  // rev 3.3
  }
  return started;
}

#endif

}  // namespace
}  // namespace cod3::ngl_side
