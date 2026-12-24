// ngl_side/28_effect_keep.inc: part 28 of 33 of ngl_side.cpp, 682 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK) && defined(NGL_VK_BLEND_HEAT_MASK)
// [rexglue-native-fx] 2026-11-11 fx1: the game's heat haze strip as its draw left it (cod3_native_heat_haze has the
// whole of it), read when its draw function returns (campaign 0x820DB008, cod3mp 0x820ED090; hooked at the end of this
// file) from Direct3D's copies of the vertex constants c0..c16 it set and of vertex fetch constant 95 (its strip: 2176
// corners of 24 bytes, x y z u v and a 16-bit number 0 to 15 in the top half of the last word, as the CPU wrote them).
// Each corner placed as its vertex shader places it: (x, y) x c16.xy + c[number].xy (Direct3D's -1 to 1, y up: turned
// over for ngl_vk), reading the copy at (u, v) x c16.xy + c16.zw. Kept by the list it was drawn in, as the effects are;
// with more than one view in a list (split screen) the first view's strip is kept.
constexpr uint32_t kHeatHazeCorners = 2176;
constexpr uint32_t kHeatHazeCornerBytes = 24;
struct HeatHazeStrip {
  uint64_t list = 0;
  float c16[4] = {};
  std::vector<float> corners;  // x, y (y down), u, v a corner
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};  // P16 #6: the view it was drawn for (its scene's part)
  bool split = false;
};
std::mutex g_heat_mutex;
// the two newest lists' strips; P16 #6: one a view of each (eight), the old way the first view's of each (the first two)
HeatHazeStrip g_heat_strips[8];
std::atomic<uint32_t> g_heat_mask_flushes{0};  // the mask flushes EffectDraws handed ngl_vk (for the log line)

void KeepHeatHaze(uint8_t* base) {
  if (!HeatHazeOn() || !Watching()) return;
  static std::atomic<int> refused{0};
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t vertex_at = device + kDeviceFetchConstants + 8 * kSkyVertexFetch;
  const uint32_t word0 = DeviceVertexWord(base, device, g::ReadU32(base, vertex_at));  // [acct2-decomp] stage 5
  const uint32_t word1 = g::ReadU32(base, vertex_at + 4);
  const uint32_t vertices = GuestAddress(BufferData(word0));
  const uint32_t words = (word1 >> 2) & 0xFFFFFF, endian = word1 & 3;
  if ((word0 & 3) != 3 || !Physical(vertices) || words < kHeatHazeCorners * kHeatHazeCornerBytes / 4) {
    if (refused.fetch_add(1, std::memory_order_relaxed) < 4)
      REXLOG_INFO("cod3: ngl side: fx1 the heat haze's strip not read: vertex fetch constant 95 is {:08X} {:08X}",
                  word0, word1);
    return;
  }
  HeatHazeStrip strip;
  strip.list = g_list_sends.load(std::memory_order_relaxed);
  float c[17][2];
  for (uint32_t k = 0; k < 16; ++k) {
    c[k][0] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * k);
    c[k][1] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * k + 4);
  }
  for (uint32_t i = 0; i < 4; ++i) strip.c16[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 16 + 4 * i);
  for (const float v : strip.c16)
    if (!std::isfinite(v)) return;
  strip.corners.resize(4 * kHeatHazeCorners);
  for (uint32_t v = 0; v < kHeatHazeCorners; ++v) {
    const uint32_t at = vertices + kHeatHazeCornerBytes * v;
    uint32_t packed = GpuU32(base, at + 20);
    if (endian == 0) packed = __builtin_bswap32(packed);
    const uint32_t k = std::min<uint32_t>((packed >> 16) & 0xFFFF, 15);  // its vertex shader's a0 (the fetch's y)
    float* out = &strip.corners[4 * static_cast<size_t>(v)];
    out[0] = VertexFloat(base, at, endian) * strip.c16[0] + c[k][0];
    out[1] = -(VertexFloat(base, at + 4, endian) * strip.c16[1] + c[k][1]);  // y down
    out[2] = VertexFloat(base, at + 12, endian) * strip.c16[0] + strip.c16[2];
    out[3] = VertexFloat(base, at + 16, endian) * strip.c16[1] + strip.c16[3];
    for (int i = 0; i < 4; ++i)
      if (!std::isfinite(out[i])) return;
  }
  strip.split = CurrentScenePart(base, strip.part);  // P16 #6
  std::lock_guard<std::mutex> lock(g_heat_mutex);
  if (!p16::Old()) {
    // [rexglue-native thread2] 2026-12-01 P16 #6: each view's own strip (the same view again in a list: the newer);
    // a new one takes a free slot or the oldest list's
    HeatHazeStrip* slot = nullptr;
    for (HeatHazeStrip& kept : g_heat_strips)  // this view's again in this list
      if (!slot && kept.list == strip.list && !kept.corners.empty() && SamePart(kept.part, strip.part)) slot = &kept;
    for (HeatHazeStrip& kept : g_heat_strips)  // else a free slot
      if (!slot && kept.corners.empty()) slot = &kept;
    if (!slot) {  // else the oldest list's
      slot = &g_heat_strips[0];
      for (HeatHazeStrip& kept : g_heat_strips)
        if (kept.list < slot->list) slot = &kept;
    }
    *slot = std::move(strip);
    return;
  }
  if (g_heat_strips[0].list == strip.list && !g_heat_strips[0].corners.empty()) return;  // a second view
  g_heat_strips[1] = std::move(g_heat_strips[0]);
  g_heat_strips[0] = std::move(strip);
}

// [rexglue-native thread2] 2026-12-01 P16 #6: a split view's strip into its part of the game's screen. The strip's
// places (x, y, -1 to 1) and reads (u, v, 0 to 1) are moved into the part only when they spread past it (the view's
// own -1..1); ones already inside it are the screen's and stay (which the game gives isn't settled on paper: the
// fx1 log line shows the first corner per view, and the proof switch compares).
std::atomic<uint64_t> g_heat_placed{0}, g_heat_kept_as_is{0};
void PlaceInPart(std::vector<float>& corners, const float part[4]) {
  float lo[4] = {1e9f, 1e9f, 1e9f, 1e9f}, hi[4] = {-1e9f, -1e9f, -1e9f, -1e9f};
  for (size_t i = 0; i + 3 < corners.size(); i += 4)
    for (int k = 0; k < 4; ++k) lo[k] = std::min(lo[k], corners[i + k]), hi[k] = std::max(hi[k], corners[i + k]);
  const float slack = 0.02f;
  const bool place_inside = lo[0] >= 2.0f * part[0] - 1.0f - slack && hi[0] <= 2.0f * part[2] - 1.0f + slack &&
                            lo[1] >= 2.0f * part[1] - 1.0f - slack && hi[1] <= 2.0f * part[3] - 1.0f + slack;
  const bool read_inside = lo[2] >= part[0] - slack && hi[2] <= part[2] + slack && lo[3] >= part[1] - slack &&
                           hi[3] <= part[3] + slack;
  (place_inside && read_inside ? g_heat_kept_as_is : g_heat_placed).fetch_add(1, std::memory_order_relaxed);
  for (size_t i = 0; i + 3 < corners.size(); i += 4) {
    if (!place_inside) {
      corners[i + 0] = 2.0f * (part[0] + (corners[i + 0] + 1.0f) * 0.5f * (part[2] - part[0])) - 1.0f;
      corners[i + 1] = 2.0f * (part[1] + (corners[i + 1] + 1.0f) * 0.5f * (part[3] - part[1])) - 1.0f;
    }
    if (!read_inside) {
      corners[i + 2] = part[0] + corners[i + 2] * (part[2] - part[0]);
      corners[i + 3] = part[1] + corners[i + 3] * (part[3] - part[1]);
    }
  }
}

// [rexglue-native-fx] 2026-11-11 fx1: the strip of the list whose effects this frame draws (EffectDraws: the last list
// sent) to ngl_vk, which draws it only where this frame has mask draws
void HeatHaze(uint64_t frame) {
  if (!HeatHazeOn()) return;
  std::vector<float> corners;
  float c16[4] = {};
  {
    std::lock_guard<std::mutex> lock(g_heat_mutex);
    const uint64_t now = KeptListNow();  // [clocksweep] batch 2
    for (const HeatHazeStrip& strip : g_heat_strips) {
      if (strip.list + 1 != now || strip.corners.empty()) continue;
      if (p16::Old()) {
        corners = strip.corners;
        std::memcpy(c16, strip.c16, sizeof c16);
        break;
      }
      // [rexglue-native thread2] 2026-12-01 P16 #6: every view's strip, each in its own part, joined by two repeated
      // corners (empty triangles) into one strip for ngl_vk
      std::vector<float> placed = strip.corners;
      if (strip.split) PlaceInPart(placed, strip.part);
      if (!corners.empty()) {
        corners.insert(corners.end(), corners.end() - 4, corners.end());
        corners.insert(corners.end(), placed.begin(), placed.begin() + 4);
      } else {
        std::memcpy(c16, strip.c16, sizeof c16);
      }
      corners.insert(corners.end(), placed.begin(), placed.end());
    }
    if (corners.size() / 4 > NGL_VK_WARP_MOST_CORNERS) corners.resize(4 * size_t{NGL_VK_WARP_MOST_CORNERS});
  }
  const uint32_t masks = g_heat_mask_flushes.exchange(0, std::memory_order_relaxed);
  if (corners.empty()) return;
  ngl_vk_set_screen_warp(corners.data(), static_cast<uint32_t>(corners.size() / 4));
  static int lines = 0;  // (debug) every 300 frames, 40 lines at most
  if (REXCVAR_GET(cod3_debug_ngl_side) && lines < 40 && frame % 300 == 0) {
    ++lines;
    REXLOG_INFO("cod3: ngl side: frame {}: fx1 the heat haze: {} corners, c16 ({:.4g} {:.4g} {:.4g} {:.4g}), the "
                "first corner at ({:.4f} {:.4f}) reading ({:.4f} {:.4f}); {} mask flushes since the last frame",
                frame, corners.size() / 4, c16[0], c16[1], c16[2], c16[3], corners[0], corners[1], corners[2],
                corners[3], masks);
  }
}
#elif defined(COD3_NGL_VK)
void HeatHaze(uint64_t) {}  // [rexglue-native-fx] 2026-11-11 fx1: (an ngl_vk without the screen warp)
#endif

#if defined(COD3_NGL_VK)
// [rexglue-native] 2026-11-09 rn16: the rain (The Mace's storm; rn14 found its draw, rn15 read it). sub_820D0428 draws
// it as one strip (66 corners in The Mace) of a cylinder around the camera: each corner (x, y) on the unit circle, z 0
// at the bottom and 1 at the top, w the way around (0 to 1). Its vertex shader A5F3656820FFD606 (constants
// WorldToScreen c0-c3, Stretch c4, Thickness c5, CrossHatch c6, Color c7; its literals 0.5, 100, 4000, 1) puts a
// corner at (100 x, 100 y, 4000 (z - 0.5)) through c0-c3 and hands the pixel shader two sets of texture coordinates,
// (w Thickness + z CrossHatch, z Stretch) and (w Thickness - z CrossHatch, z Stretch), and 2 Color x (1 - z) (its
// "adds" doubles c7.x; rn16b drew it with Color alone, half as bright as the game's rain). Its pixel
// shader 14997E3ECCF3DB8F (Offset c0, Density c1, DepthRange c2, InvScreenSize c3, RainTexture s0, ZBuffer s1; its
// literals 9, 3, 8) looks at the rain texture four times: the second set x 9 and x 3, the first x 8 and x 2, each
// with Offset added to v (the fall). It sums color x alpha and alpha, times that color and saturate(the scene's depth
// x DepthRange.x + DepthRange.y) (no rain over what's near), plus Density. Blended one / one minus source alpha,
// without the depth test. Natively (RainDraws): the cylinder drawn four times, one look each, blended by alpha (four
// over each other come to the game's sum where the streaks don't overlap), depth-tested, and faded by ngl_vk's soft
// depth with -DepthRange.x as the scale (rn16d): saturate((the scene's depth - the rain's) x 27.1), where the game has
// saturate(1.14 - 27.1 x the scene's depth) (its backward depth): the same where the rain's own depth is 1.14 / 27.1,
// 0.042 backward. rn16d left the rain's depth where its cylinder stands, which isn't that depth (the cylinder runs
// 4000 up and down), and drew rain over a near soldier the game fades (rn16c and rn16d). rn17 sets every rain pixel's
// own depth to that one depth (1 + DepthRange.y / DepthRange.x turned over: 0.958), so the fade is the game's
// everywhere; the depth test then hides the rain only where that fade is 0 anyway.
constexpr uint32_t kRainMaxCorners = 4096;
constexpr float kRainRadius = 100.0f;   // the vertex shader's literals
constexpr float kRainHeight = 4000.0f;
struct RainDraw {
  float columns[16] = {};  // the matrix c0..c3 makes, as its rows (as EffectDraw's columns: clip x = row 0 . corner)
  float stretch = 0.0f, thickness = 0.0f, cross = 0.0f, color = 0.0f;  // c4.x .. c7.x
  float offset = 0.0f, density = 0.0f;                                 // the pixel shader's c0.x and c1.x
  float depth_range = 0.0f;                                            // its c2.x (DepthRange's scale)
  float depth_offset = 0.0f;                                           // rn17: its c2.y (DepthRange's offset)
  uint32_t texture[6] = {};                                            // fetch constant 0
  bool reversed = false;  // c0..c3's depth runs backward (as KeepEffectDraw's reversed_screen)
  uint64_t list = 0;
  std::vector<float> corners;  // x, y, z, w a corner
};
std::mutex g_rain_mutex;
std::vector<RainDraw> g_rain;
#endif

#if defined(COD3_NGL_VK) && !defined(COD3_MP)
// rn16: the rain's draw, kept as KeepEffectDraw keeps the effects (on the frames a picture uses), for RainDraws. It is
// known by its shaders' constant tables (the vertex shader's names CrossHatch, the pixel shader's RainTexture).
void KeepRainDraw(uint8_t* base) {
  if (!Live() && g_frames % DumpEvery() != DumpEvery() - 1) return;
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  if (!ShaderNames(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, "CrossHatch") ||
      !ShaderNames(base, g::ReadU32(base, device + kDevicePixelShader), 0x28, "RainTexture")) {
    return;
  }
  const uint32_t vertex_at = device + kDeviceFetchConstants + 8 * kSkyVertexFetch;
  const uint32_t word0 = DeviceVertexWord(base, device, g::ReadU32(base, vertex_at));  // [acct2-decomp] stage 5
  const uint32_t word1 = g::ReadU32(base, vertex_at + 4);
  const uint32_t vertices = GuestAddress(BufferData(word0));
  const uint32_t count = ((word1 >> 2) & 0xFFFFFF) / 4, endian = word1 & 3;
  static std::atomic<int> refused{0}, shown{0};
  if ((word0 & 3) != 3 || !Physical(vertices) || count < 4 || count > kRainMaxCorners ||
      (g::ReadU32(base, device + kDeviceFetchConstants) & 3) != 2) {
    if (refused.fetch_add(1, std::memory_order_relaxed) < 4) {
      REXLOG_INFO("cod3: ngl side: rain left out: vertex fetch 95 {:08X} {:08X}, {} corners", word0, word1, count);
    }
    return;
  }
  RainDraw r;
  // rn16b: the rain's vertex shader takes c0..c3 as the matrix's columns (x c0 + y c1 + z c2 + c3, by mul and mad),
  // the effects' as its rows (dp4 each); kept here as rows, as the effects' are, for the code that follows
  // (rn16's first build used them as rows: its rain landed nowhere on the screen)
  for (uint32_t i = 0; i < 4; ++i) {
    for (uint32_t j = 0; j < 4; ++j) {
      r.columns[4 * j + i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * i + 4 * j);
    }
  }
  r.stretch = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 4);
  r.thickness = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 5);
  r.cross = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 6);
  r.color = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 7);
  r.offset = g::ReadF32(base, device + kDevicePixelConstants);
  r.density = g::ReadF32(base, device + kDevicePixelConstants + 16);
  r.depth_range = g::ReadF32(base, device + kDevicePixelConstants + 32);
  r.depth_offset = g::ReadF32(base, device + kDevicePixelConstants + 36);  // rn17
  for (uint32_t i = 0; i < 6; ++i) r.texture[i] = g::ReadU32(base, device + kDeviceFetchConstants + 4 * i);
  DeviceTextureWhole(base, device, 0, r.texture);  // [acct2-decomp] stage 5
  {  // as KeepEffectDraw's reversed_screen: two points along the view (w 10 and 1000) and their depths z / w
    const float* z_row = &r.columns[8];
    const float* w_row = &r.columns[12];
    const float along = w_row[0] * w_row[0] + w_row[1] * w_row[1] + w_row[2] * w_row[2];
    const float z_along = z_row[0] * w_row[0] + z_row[1] * w_row[1] + z_row[2] * w_row[2];
    const auto screen_depth = [&](float w) { return ((w - w_row[3]) / along * z_along + z_row[3]) / w; };
    r.reversed = std::isfinite(along) && along > 0.0f && screen_depth(1000.0f) < screen_depth(10.0f);
  }
  r.corners.resize(static_cast<size_t>(4) * count);
  bool numbers = std::isfinite(r.stretch) && std::isfinite(r.thickness) && std::isfinite(r.cross) &&
                 std::isfinite(r.color) && std::isfinite(r.offset);
  for (uint32_t i = 0; i < 4 * count && numbers; ++i) {
    r.corners[i] = VertexFloat(base, vertices + 4 * i, endian);
    numbers = std::isfinite(r.corners[i]);
  }
  if (!numbers) {
    if (refused.fetch_add(1, std::memory_order_relaxed) < 4) {
      REXLOG_INFO("cod3: ngl side: rain left out: a corner or constant isn't a number");
    }
    return;
  }
  r.list = g_list_sends.load(std::memory_order_relaxed);
  if (shown.fetch_add(1, std::memory_order_relaxed) < 4) {
    REXLOG_INFO("cod3: ngl side: rain: {} corners, stretch {:.4g}, thickness {:.4g}, cross-hatch {:.4g}, color "
                "{:.4g}, offset {:.4g}, density {:.4g}, depth range {:.4g} {:.4g}, texture {:08X}{}; corner 1 ({:.3f} "
                "{:.3f} {:.3f} {:.3f})",
                count, r.stretch, r.thickness, r.cross, r.color, r.offset, r.density, r.depth_range, r.depth_offset,
                TexturePage(r.texture[1]), r.reversed ? ", depth backward" : "", r.corners[4], r.corners[5],
                r.corners[6], r.corners[7]);
  }
  std::lock_guard<std::mutex> lock(g_rain_mutex);
  const uint64_t list = r.list;
  g_rain.erase(std::remove_if(g_rain.begin(), g_rain.end(),
                              [list](const RainDraw& kept) { return kept.list + 1 < list; }),
               g_rain.end());
  if (g_rain.size() < 8) g_rain.push_back(std::move(r));
}

// [rexglue-native] 2026-11-09 rn15: The Mace's rain. rn14 left the game's draws from one call site at a time out of its
// own picture: only the draws returning at 0x820C7940 (the draw in sub_820C78D0, the plain draw helper that SpeedTree's
// leaves use too) took the rain away, and the trees kept their leaves. One caller is sub_820D0428: it sets two textures
// (its settings +72 and +76), their sampler states and its constants, then draws one strip (type 6) of [0x82909D40]
// from the vertex buffer at [0x82909D30] in the format at 0x82909D34; its settings start at 0x82909D70 (+0: on). The
// native picture has nothing for these draws yet. ProbePlainDraw logs each pair of shaders drawn from there once (the
// first 16): whether vertex fetch 95 holds that vertex buffer, the count, the format and its declaration, the first
// vertices, the constants, the depth and blend state and the textures (saved as ngl-side-plain<N>-tex<slot>.ppm, with
// -alpha.ppm), and saves the shaders as ngl-side-plain<N>-vs/-ps (tools/ps_names.py matches them to a shader dump).
constexpr uint32_t kPlainDrawReturn = 0x820C7940;
constexpr uint32_t kRainBuffer = 0x82909D30;
constexpr uint32_t kRainFormat = 0x82909D34;
constexpr uint32_t kRainCount = 0x82909D40;
constexpr uint32_t kRainSettings = 0x82909D70;
constexpr uint32_t kDeviceDepthControl = 0x28B4;  // register 0x2200; kDeviceBlendControl0 follows it

void ProbePlainDraw(uint8_t* base) {
  static std::mutex pairs_lock;
  static std::unordered_map<uint64_t, int> pairs;  // vertex shader << 32 | pixel shader -> its number
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t vs = g::ReadU32(base, device + kDeviceVertexShader);
  const uint32_t ps = g::ReadU32(base, device + kDevicePixelShader);
  int number = 0;
  {
    std::lock_guard<std::mutex> hold(pairs_lock);
    const uint64_t key = uint64_t{vs} << 32 | ps;
    if (pairs.size() >= 16 || pairs.count(key)) return;
    number = static_cast<int>(pairs.size());
    pairs.emplace(key, number);
  }
  const std::string prefix = "ngl-side-plain" + std::to_string(number);
  const auto heap = [](uint32_t a) { return !(a & 3) && a >= 0x40000000u && a < 0x80000000u; };
  const uint32_t vertex_at = device + kDeviceFetchConstants + 8 * kSkyVertexFetch;
  const uint32_t word0 = DeviceVertexWord(base, device, g::ReadU32(base, vertex_at));  // [acct2-decomp] stage 5
  const uint32_t word1 = g::ReadU32(base, vertex_at + 4);
  const uint32_t vertices = (word0 & 3) == 3 ? GuestAddress(BufferData(word0)) : 0;
  const uint32_t buffer = g::ReadU32(base, kRainBuffer);
  const uint32_t rain_vertices =  // [rexglue-native-mem] 2026-11-11: ReadableHere (the heap is let through here)
      ReadableHere(buffer) || heap(buffer) ? GuestAddress(BufferData(g::ReadU32(base, buffer + kBufferFetch))) : 0;
  const uint32_t declaration = g::ReadU32(base, kRainFormat + 8);
  REXLOG_INFO("cod3: ngl side: {}: plain draw (vertex shader {:08X}, pixel {:08X}); vertex fetch 95 {:08X} {:08X} "
              "({:08X}, {} words, byte order {}); {} the rain's buffer {:08X} ({:08X}); the rain's count {}, format {}, "
              "declaration {:08X}: {}; settings: {} / {} / {}",
              prefix, vs, ps, word0, word1, vertices, (word1 >> 2) & 0xFFFFFF, word1 & 3,
              vertices && vertices == rain_vertices ? "it is" : "not", buffer, rain_vertices,
              g::ReadU32(base, kRainCount), Words(base, kRainFormat, 3), declaration,
              heap(declaration) || Readable(declaration) ? Words(base, declaration, 16) : std::string("-"),
              Words(base, kRainSettings, 8), Words(base, kRainSettings + 0x20, 8), Words(base, kRainSettings + 0x40, 8));
  if (Physical(vertices)) {
    REXLOG_INFO("cod3: ngl side: {}: first vertex words: {} / {} / {} / {}", prefix, Words(base, vertices, 8),
                Words(base, vertices + 0x20, 8), Words(base, vertices + 0x40, 8), Words(base, vertices + 0x60, 8));
  }
  REXLOG_INFO("cod3: ngl side: {}: depth and blend {}; vertex constants:{}", prefix,
              Words(base, device + kDeviceDepthControl, 12),
              ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  REXLOG_INFO("cod3: ngl side: {}: pixel constants:{}", prefix,
              ConstantsText(base, device + kDevicePixelConstants, nullptr));
  for (uint32_t slot = 0; slot < 4; ++slot) {
    uint32_t fetch[6];
    for (uint32_t i = 0; i < 6; ++i) {
      fetch[i] = g::ReadU32(base, device + kDeviceFetchConstants + kFetchConstantBytes * slot + 4 * i);
    }
    DeviceTextureWhole(base, device, slot, fetch);  // [acct2-decomp] stage 5
    if ((fetch[0] & 3) != 2) continue;
    std::vector<uint8_t> bgra;
    uint32_t width = 0, height = 0;
    std::string why;
    const bool decoded = DecodeFetch(base, fetch, bgra, width, height, why);
    REXLOG_INFO("cod3: ngl side: {}: texture {}: fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}: {}x{} format {}{}{}",
                prefix, slot, fetch[0], fetch[1], fetch[2], fetch[3], fetch[4], fetch[5], (fetch[2] & 0x1FFF) + 1,
                ((fetch[2] >> 13) & 0x1FFF) + 1, fetch[1] & 0x3F, decoded ? "" : ", not decoded: ", why);
    if (!decoded) continue;
    std::vector<uint8_t> rgba(bgra.size()), alpha(bgra.size());
    for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
      rgba[i] = bgra[i + 2];
      rgba[i + 1] = bgra[i + 1];
      rgba[i + 2] = bgra[i];
      alpha[i] = alpha[i + 1] = alpha[i + 2] = bgra[i + 3];
    }
    const std::string stem = prefix + "-tex" + std::to_string(slot);
    SavePpm(ScreenshotFolder() / (stem + ".ppm"), rgba.data(), width, height);
    SavePpm(ScreenshotFolder() / (stem + "-alpha.ppm"), alpha.data(), width, height);
  }
  SaveShader(base, vs, 0x368, 0x1C, true, prefix);
  SaveShader(base, ps, 0x28, 0x18, false, prefix);
}
#endif

#if defined(COD3_NGL_VK)
std::unordered_map<uint64_t, uint32_t> g_sky_meshes;    // vertices << 32 | indices -> mesh (0: not drawable)
std::unordered_map<uint64_t, std::vector<float>> g_sky_corners;  // the same key -> the mesh's corners (side102)
std::unordered_map<uint64_t, std::vector<uint16_t>> g_sky_indices;  // the same key -> the mesh's indices (side175)
std::unordered_map<uint64_t, uint32_t> g_sky_textures;  // texture address << 32 | size word -> texture (0: none)

uint32_t SkyMesh(uint8_t* base, const SkyDraw& s, std::string& why) {
  const uint64_t key = uint64_t{s.vertices} << 32 | s.indices;
  const auto found = g_sky_meshes.find(key);
  if (found != g_sky_meshes.end()) {
    if (!found->second) why = "left out before";
    return found->second;
  }
  uint32_t& mesh = g_sky_meshes[key];
  const uint32_t count = s.vertex_words / kSkyVertexWords;
  std::vector<float> corners(static_cast<size_t>(count) * NGL_VK_CORNER_FLOATS, 0.0f);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = s.vertices + 4 * kSkyVertexWords * i;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    for (uint32_t k = 0; k < 5; ++k) c[k] = VertexFloat(base, at + 4 * k, s.vertex_endian);
    c[5] = c[3];
    c[6] = c[4];
    uint32_t color = GpuU32(base, at + 20);  // a D3DCOLOR, 0xAARRGGBB
    if (s.vertex_endian == 0) color = __builtin_bswap32(color);
    std::memcpy(&c[7], &color, 4);
    for (uint32_t k = 0; k < 5; ++k) {
      if (!std::isfinite(c[k])) {
        why = "a corner isn't a number";
        // side140: which, the first times (side144: and its words as they are; side146: once a layer, the depth
        // texture's draws, which aren't sky, not at all)
        static std::unordered_set<uint32_t> shown;
        if ((s.texture[1] & 0x3F) != 23 && shown.size() < 24 && shown.insert(s.vertices).second) {
          REXLOG_INFO("cod3: ngl side: sky layer at {:08X} left out: corner {} of {} isn't a number ({:08X} {:08X} "
                      "{:08X} {:08X} {:08X} {:08X}, byte order {}; {} words, texture format {})", s.vertices, i, count,
                      GpuU32(base, at), GpuU32(base, at + 4), GpuU32(base, at + 8), GpuU32(base, at + 12),
                      GpuU32(base, at + 16), GpuU32(base, at + 20), s.vertex_endian, s.vertex_words,
                      s.texture[1] & 0x3F);
        }
        return 0;
      }
    }
  }
  // the indices, in the byte order that keeps them all inside the corners
  const uint32_t index_count = s.index_bytes / 2 / 3 * 3;
  std::vector<uint16_t> indices(index_count);
  uint32_t lowest[2] = {~0u, ~0u}, highest[2] = {0, 0};
  for (int order = 0; order < 2; ++order) {
    // side140: in the byte order that keeps them inside the corners, as they are or counted from the lowest one
    // (mayenne's sky layers were all left out: their indices may count from where the draw's corners start in a
    // shared buffer)
    for (uint32_t i = 0; i < index_count; ++i) {
      const uint8_t* p = GpuPointer(base, s.indices + 2 * i);
      const uint32_t value = order == 0 ? (uint32_t{p[0]} << 8 | p[1]) : (uint32_t{p[1]} << 8 | p[0]);
      lowest[order] = std::min(lowest[order], value);
      highest[order] = std::max(highest[order], value);
    }
    for (const uint32_t from : {0u, lowest[order]}) {
      if (index_count == 0 || from > lowest[order] || highest[order] - from >= count) continue;
      for (uint32_t i = 0; i < index_count; ++i) {
        const uint8_t* p = GpuPointer(base, s.indices + 2 * i);
        const uint32_t value = order == 0 ? (uint32_t{p[0]} << 8 | p[1]) : (uint32_t{p[1]} << 8 | p[0]);
        indices[i] = static_cast<uint16_t>(value - from);
      }
      mesh = ngl_vk_mesh(corners.data(), count, indices.data(), index_count);
      if (!mesh) {
        why = "ngl_vk has no room";
        static int shown = 0;  // side144
        if (shown < 8) {
          ++shown;
          REXLOG_INFO("cod3: ngl side: sky layer at {:08X} left out: ngl_vk made no mesh of {} corners and {} indices",
                      s.vertices, count, index_count);
        }
      }
      if (mesh) {
        g_sky_corners[key] = std::move(corners);
        g_sky_indices[key] = indices;
      }
      return mesh;
    }
  }
  why = "indices past the corners";
  static std::unordered_set<uint32_t> shown;  // side146: once a layer
  if (shown.size() < 24 && shown.insert(s.vertices).second) {
    REXLOG_INFO("cod3: ngl side: sky layer at {:08X} left out: {} corners, {} indices from {} to {} (or {} to {} the "
                "other way round)", s.vertices, count, index_count, lowest[0], highest[0], lowest[1], highest[1]);
  }
  return 0;
}

// side175: where a sky layer's corners and triangles land on the screen, on a frame that is saved: its corners ahead of
// the eye and on the screen, how far they reach (x and y from -1 to 1 across the screen), and its triangles ahead of
// the eye, flat (no area on the screen) and turned away (the other winding)
void SkyLayerPlace(uint64_t frame, uint32_t layer, const SkyDraw& s, const float* view_projection) {
  const uint64_t key = uint64_t{s.vertices} << 32 | s.indices;
  const auto corners = g_sky_corners.find(key);
  const auto indices = g_sky_indices.find(key);
  if (corners == g_sky_corners.end() || indices == g_sky_indices.end()) return;
  const std::vector<float>& c = corners->second;
  if (c.size() < NGL_VK_CORNER_FLOATS) return;
  const uint32_t count = static_cast<uint32_t>(c.size() / NGL_VK_CORNER_FLOATS);
  std::vector<float> screen(static_cast<size_t>(count) * 3);  // x / w, y / w, w
  uint32_t ahead = 0, shown = 0;
  float low[2] = {1e30f, 1e30f}, high[2] = {-1e30f, -1e30f};
  for (uint32_t i = 0; i < count; ++i) {
    const float* p = &c[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    float clip[4];
    for (int j = 0; j < 4; ++j)
      clip[j] = p[0] * view_projection[j] + p[1] * view_projection[4 + j] + p[2] * view_projection[8 + j] +
                view_projection[12 + j];
    screen[3 * i + 2] = clip[3];
    if (!(clip[3] > 0.0f)) continue;
    ++ahead;
    screen[3 * i] = clip[0] / clip[3];
    screen[3 * i + 1] = clip[1] / clip[3];
    for (int j = 0; j < 2; ++j) {
      low[j] = std::min(low[j], screen[3 * i + j]);
      high[j] = std::max(high[j], screen[3 * i + j]);
    }
    if (std::fabs(screen[3 * i]) <= 1.0f && std::fabs(screen[3 * i + 1]) <= 1.0f) ++shown;
  }
  uint32_t color_low[4] = {255, 255, 255, 255}, color_high[4] = {0, 0, 0, 0};  // side177: bytes as stored
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t color = 0;
    std::memcpy(&color, &c[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS + 7], 4);
    for (int k = 0; k < 4; ++k) {
      const uint32_t byte = (color >> (8 * k)) & 0xFF;
      color_low[k] = std::min(color_low[k], byte);
      color_high[k] = std::max(color_high[k], byte);
    }
  }
  const std::vector<uint16_t>& t = indices->second;
  uint32_t triangles_ahead = 0, flat = 0, away = 0;
  for (size_t i = 0; i + 2 < t.size(); i += 3) {
    if (t[i] >= count || t[i + 1] >= count || t[i + 2] >= count) continue;
    const float* a = &screen[3 * t[i]];
    const float* b = &screen[3 * t[i + 1]];
    const float* e = &screen[3 * t[i + 2]];
    if (!(a[2] > 0.0f && b[2] > 0.0f && e[2] > 0.0f)) continue;
    ++triangles_ahead;
    const float area = (b[0] - a[0]) * (e[1] - a[1]) - (b[1] - a[1]) * (e[0] - a[0]);
    if (std::fabs(area) < 1e-6f) ++flat;
    else if (area < 0.0f) ++away;
  }
  REXLOG_INFO("cod3: ngl side: frame {}: sky layer {}: {} corners, {} ahead of the eye, {} on the screen, x {:.2f} to "
              "{:.2f}, y {:.2f} to {:.2f}; {} triangles, {} ahead ({} flat, {} the other way round); first corner "
              "({:.1f} {:.1f} {:.1f}) uv ({:.3f} {:.3f}); corner color bytes from {} {} {} {} to {} {} {} {}",
              frame, layer, count, ahead, shown, low[0], high[0], low[1], high[1], t.size() / 3, triangles_ahead, flat,
              away, c[0], c[1], c[2], c[3], c[4], color_low[0], color_low[1], color_low[2], color_low[3],
              color_high[0], color_high[1], color_high[2], color_high[3]);
}

std::vector<ngl_vk_mesh_draw> SkyDraws(uint8_t* base, uint64_t frame) {
  std::vector<SkyDraw> sky;
  const uint64_t now = g_list_sends.load(std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(g_sky_mutex);
    for (const SkyDraw& s : g_sky) {
      if (s.list + kSkyRecent >= now) sky.push_back(s);
    }
  }
  std::vector<ngl_vk_mesh_draw> draws;
  std::string text;
  const uint32_t shown_layers = static_cast<uint32_t>(REXCVAR_GET(cod3_debug_ngl_side_sky_layers));
  bool hidden = false;  // side171: a layer left out by cod3_debug_ngl_side_sky_layers
  uint32_t layer = 0;
  for (const SkyDraw& s : sky) {
    const bool shown = layer >= 32 || ((shown_layers >> layer) & 1u) != 0;
    ++layer;
    if (!shown) {
      text += " (left out by cod3_debug_ngl_side_sky_layers)";
      hidden = true;
      continue;
    }
    std::string why;
    const uint32_t mesh = SkyMesh(base, s, why);
    const uint64_t texture_key = uint64_t{TexturePage(s.texture[1])} << 32 | s.texture[2];
    auto texture = g_sky_textures.find(texture_key);
    if (texture == g_sky_textures.end()) {
      std::string texture_why;
      t_sky_texture = true;  // side192
      // rn10: the layers are drawn opaque or blended, never alpha-tested: the game's own levels
      const uint32_t id = MakeTexture(base, s.texture, TexturePage(s.texture[1]), texture_why, true);
      t_sky_texture = false;
      if (!id) REXLOG_INFO("cod3: ngl side: sky texture {:08X} not drawn: {}", TexturePage(s.texture[1]), texture_why);
      texture = g_sky_textures.emplace(texture_key, id).first;
    }
    if (!mesh || !texture->second) {
      text += " (left out: " + (mesh ? std::string("no texture") : why) + ")";
      continue;
    }
    UsedTexture(texture->second);  // [acct2-bro] 2026-11-28 pools1128
    ngl_vk_mesh_draw d{};
    d.mesh = mesh;
    d.texture = texture->second;
    const bool flat = layer <= 32 && ((static_cast<uint32_t>(REXCVAR_GET(cod3_debug_ngl_side_sky_flat)) >>
                                       (layer - 1)) & 1u) != 0;
    if (flat) {
      d.texture = 0;
      d.tint = 0xFF00FFu;
    }
    if ((s.drift[0] != 0.0f || s.drift[1] != 0.0f) && REXCVAR_GET(cod3_debug_ngl_side_sky_drift)) {
      // side102: this frame's corners, moved by the layer's drift
      const auto kept = g_sky_corners.find(uint64_t{s.vertices} << 32 | s.indices);
      if (kept != g_sky_corners.end()) {
        std::vector<float> moved = kept->second;
        for (size_t at = 0; at + NGL_VK_CORNER_FLOATS <= moved.size(); at += NGL_VK_CORNER_FLOATS) {
          moved[at + 3] += s.drift[0];
          moved[at + 4] += s.drift[1];
        }
        d.corners = caps::FrameCorners(moved.data(),  // [acct2-bro] 2026-11-29 C12
                                       static_cast<uint32_t>(moved.size() / NGL_VK_CORNER_FLOATS));
      }
    }
    d.shading = NGL_VK_SHADE_UNLIT;
    const bool base_blended = REXCVAR_GET(cod3_debug_ngl_side_sky_base_blended);
    const bool first = draws.empty() && !hidden && !base_blended;  // a layer after a hidden one keeps its own blend
    d.alpha = first ? NGL_VK_ALPHA_OPAQUE : NGL_VK_ALPHA_BLEND;
    d.blend = NGL_VK_BLEND_ALPHA;
    const char* how = first ? "opaque" : "blended";
    {  // side98: the layer's own blend state when the draw had one (Xenos factors: 0 zero, 1 one, 6 source alpha,
       // 7 one minus source alpha; operation 0 add)
      const uint32_t source = s.blend_control & 0x1F, operation = (s.blend_control >> 5) & 7;
      const uint32_t destination = (s.blend_control >> 8) & 0x1F;
      if (s.blend_control && source == 1 && destination == 0) {
        d.alpha = base_blended ? NGL_VK_ALPHA_BLEND : NGL_VK_ALPHA_OPAQUE;
        how = base_blended ? "opaque, through the blended pipeline" : "opaque";
      } else if (s.blend_control && operation == 0 && destination == 1) {
        d.alpha = NGL_VK_ALPHA_BLEND;
        d.blend = NGL_VK_BLEND_ADD;
        how = "added";
      } else if (s.blend_control && operation == 0 && source == 6 && destination == 7) {
        d.alpha = NGL_VK_ALPHA_BLEND;
        how = "blended";
      }
    }
    d.world[0] = d.world[5] = d.world[10] = d.world[15] = 1.0f;
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) d.view_projection[4 * row + column] = s.columns[4 * column + row];
      d.view_projection[4 * row + 2] = d.view_projection[4 * row + 3];  // z = w: at the far plane
      // [rexglue-native thread2] 2026-11-24 rz: reversed (cod3_native_reversed_depth), the far plane is z = 0
      if (ReversedDepth()) d.view_projection[4 * row + 2] = 0.0f;
    }
    if (!g_quiet) SkyLayerPlace(frame, layer, s, d.view_projection);
    if (s.split && !p16::Old()) PartScissor(s.part, d);  // P16 #8: kept to its view's part, as the world's draws
    char item[112];
    std::snprintf(item, sizeof item, " %s%s %ux%u (%08X, drift %.3f %.3f)", how, flat ? " flat" : "",
                  (s.texture[2] & 0x1FFF) + 1, ((s.texture[2] >> 13) & 0x1FFF) + 1, s.blend_control, s.drift[0],
                  s.drift[1]);
    text += item;
    draws.push_back(d);
  }
  if (!g_quiet)
    REXLOG_INFO("cod3: ngl side: frame {}: sky: {} of {} layers drawn:{}", frame, draws.size(), sky.size(),
                text.empty() ? std::string(" none") : text);
  return draws;
}
// side104: the last frame's effect flushes as blended draws of one shared quad mesh (kEffectMaxQuads quads of the
// game's corner order), each with its own corners for this frame; fogged as the world (fog_from: a world draw).
uint32_t g_effect_mesh = 0;
std::unordered_map<uint64_t, uint32_t> g_effect_textures;  // texture address << 32 | size word -> texture (0: none)

// rn42c (owner 09:13: "smoke coming from the tank's barrel is square"; rn42a/rn42b: natively white-framed squares where
// the game draws soft puffs): each effect texture as decoded, once, up to 48 (debug only, with cod3_debug_ngl_side):
// two pictures in the screenshot folder, ngl-side-fx-<address>-color.ppm and -alpha.ppm (the alpha as grey), and a
// line with its size, format, fetch words, mean color and alpha, how much of it is see-through, and the flush's blend,
// soft flag, quad count, texture coordinate range and corner alpha range (the first flush that made it)
void SaveEffectTexture(uint8_t* base, const EffectDraw& e, uint32_t id) {
  static int saved = 0;
  if (!REXCVAR_GET(cod3_debug_ngl_side) || saved >= 48) return;
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!DecodeFetch(base, e.texture, bgra, width, height, why) || bgra.size() < 4) return;
  ++saved;
  const uint32_t address = TexturePage(e.texture[1]);
  std::vector<uint8_t> color(bgra.size()), alpha(bgra.size());
  uint64_t sum[4] = {};
  size_t clear = 0, solid = 0;
  for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
    color[i] = bgra[i + 2];
    color[i + 1] = bgra[i + 1];
    color[i + 2] = bgra[i];
    color[i + 3] = 255;
    alpha[i] = alpha[i + 1] = alpha[i + 2] = bgra[i + 3];
    alpha[i + 3] = 255;
    for (int k = 0; k < 4; ++k) sum[k] += bgra[i + k];
    clear += bgra[i + 3] < 16;
    solid += bgra[i + 3] > 239;
  }
  const uint64_t n = bgra.size() / 4;
  char name[64];
  std::snprintf(name, sizeof name, "ngl-side-fx-%08X-color.ppm", address);
  SavePpm(ScreenshotFolder() / name, color.data(), width, height);
  std::snprintf(name, sizeof name, "ngl-side-fx-%08X-alpha.ppm", address);
  SavePpm(ScreenshotFolder() / name, alpha.data(), width, height);
  float low_u = 1e9f, low_v = 1e9f, high_u = -1e9f, high_v = -1e9f;
  uint32_t low_a = 255, high_a = 0;
  const std::vector<float>& corners = e.corners->Made();
  for (size_t c = 0; c + NGL_VK_CORNER_FLOATS <= corners.size(); c += NGL_VK_CORNER_FLOATS) {
    low_u = std::min(low_u, corners[c + 3]);
    high_u = std::max(high_u, corners[c + 3]);
    low_v = std::min(low_v, corners[c + 4]);
    high_v = std::max(high_v, corners[c + 4]);
    uint32_t packed = 0;
    std::memcpy(&packed, &corners[c + 7], 4);
    low_a = std::min(low_a, packed >> 24);
    high_a = std::max(high_a, packed >> 24);
  }
  REXLOG_INFO("cod3: ngl side: rn42c effect texture {:08X} (ngl_vk {}): {}x{} format {}, fetch {:08X} {:08X} {:08X} "
              "{:08X} {:08X} {:08X}; mean red {} green {} blue {} alpha {}, {}% clear, {}% solid; blend {:08X}, {}, {} "
              "quads, u {:.3f}..{:.3f} v {:.3f}..{:.3f}, corner alpha {}..{}",
              address, id, width, height, e.texture[1] & 0x3F, e.texture[0], e.texture[1], e.texture[2], e.texture[3],
              e.texture[4], e.texture[5], sum[2] / n, sum[1] / n, sum[0] / n, sum[3] / n, 100 * clear / n,
              100 * solid / n, e.blend_control, e.soft ? "soft" : "plain", e.quads, low_u, high_u, low_v, high_v,
              low_a, high_a);
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
