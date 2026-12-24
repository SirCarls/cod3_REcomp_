// ngl_side/31_host_draw_logs.inc: part 31 of 33 of ngl_side.cpp, 1534 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)
// side215: cod3_debug_host_draws. The host backend calls Draw on the GPU command thread for each of the game's
// draws (resolves aside) with the registers as the game set them; only that thread touches the counts.
namespace host_draws {

constexpr uint32_t kColorInfo = 0x2001;    // RB_COLOR_INFO: 16-19 format, 20-25 exponent bias (signed)
constexpr uint32_t kColorMask = 0x2104;    // RB_COLOR_MASK: 0-3 render target 0's channels
constexpr uint32_t kBlend0 = 0x2201;       // RB_BLENDCONTROL0
constexpr uint32_t kModeControl = 0x2208;  // RB_MODECONTROL: 0-2 EDRAM mode
constexpr uint64_t kSkyCloudsShader = 0x24CFBA2A030227A9ull;  // the sky's cloud layers' vertex shader (side194)

struct Key {
  uint64_t vertex_shader = 0;
  uint64_t pixel_shader = 0;
  uint32_t target = 0;  // render target 0's format and exponent bias (RB_COLOR_INFO 16-25), the EDRAM mode in 0-2,
                        // 1 << 31 when it writes no color
  uint32_t blend = 0;
  bool operator==(const Key& o) const {
    return vertex_shader == o.vertex_shader && pixel_shader == o.pixel_shader && target == o.target &&
           blend == o.blend;
  }
};
struct KeyHash {
  size_t operator()(const Key& k) const {
    return size_t(k.vertex_shader * 0x9E3779B97F4A7C15ull ^ k.pixel_shader ^ (uint64_t(k.target) << 32 | k.blend));
  }
};

const uint32_t* g_registers = nullptr;
uint32_t g_register_count = 0;
uint64_t g_clip_disabled_draws = 0, g_clip_disabled_color = 0;  // [rexglue-native thread2] D-P1 census (GPU thread)
// [acct2-bro] 2026-11-29 (debug, with the census) the clip-disabled color draws by shader pair: which of the game's
// draws keep what lies past the far plane (cl1: about 4 such color draws a frame in play; the first 8 logged were the
// 2D shader's at frame 0), to settle cod3_native_far_clamp (Saint-Lo's P-47s). The GPU thread only.
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_clip_color_pairs;
std::unordered_map<Key, uint64_t, KeyHash> g_counts;
uint64_t g_draws = 0;
std::chrono::steady_clock::time_point g_next_log;

int ExpBias(uint32_t target) { return int(int32_t(target << 6) >> 26); }  // bits 20-25, signed
uint32_t Format(uint32_t target) { return (target >> 16) & 0xF; }

std::string Describe(const Key& k, uint64_t count) {
  char text[160];
  std::snprintf(text, sizeof text, "vs %016llX ps %016llX %s format %u bias %+d blend %08X: %llu",
                (unsigned long long)k.vertex_shader, (unsigned long long)k.pixel_shader,
                (k.target >> 31) ? "no color," : "color", Format(k.target), ExpBias(k.target), k.blend,
                (unsigned long long)count);
  return text;
}

void Log() {
  std::map<int, uint64_t> by_bias;
  std::vector<std::pair<Key, uint64_t>> biased, sky;
  for (const auto& [key, count] : g_counts) {
    if (key.target >> 31) continue;
    by_bias[ExpBias(key.target)] += count;
    if (ExpBias(key.target) != 0) biased.push_back({key, count});
    if (key.vertex_shader == kSkyCloudsShader) sky.push_back({key, count});
  }
  std::string biases;
  for (const auto& [bias, count] : by_bias) {
    char item[48];
    std::snprintf(item, sizeof item, " %+d: %llu", bias, (unsigned long long)count);
    biases += item;
  }
  REXLOG_INFO("cod3: host draws: {} of the game's draws so far, {} kinds; color draws by exponent bias:{}", g_draws,
              g_counts.size(), biases.empty() ? " none" : biases);
  // [rexglue-native thread2] 2026-11-24 D-P1 (A2, the P-47s): how many of the game's draws had PA_CL_CLIP_CNTL's
  // CLIP_DISABLE (bit 16) set, and the depth range and shader pair of the first such color draws
  REXLOG_INFO("cod3: host draws: thread2 clip census: {} of {} draws with clipping disabled ({} of them color draws)",
              g_clip_disabled_draws, g_draws, g_clip_disabled_color);
  {  // [acct2-bro] 2026-11-29 (debug) the clip-disabled color draws' shader pairs, the most first (8 at most)
    std::vector<std::pair<std::pair<uint64_t, uint64_t>, uint64_t>> pairs(g_clip_color_pairs.begin(),
                                                                          g_clip_color_pairs.end());
    std::sort(pairs.begin(), pairs.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (size_t i = 0; i < pairs.size() && i < 8; ++i)
      REXLOG_INFO("cod3: host draws: clip disabled color vs {:016X} ps {:016X}: {} draws", pairs[i].first.first,
                  pairs[i].first.second, pairs[i].second);
  }
  auto by_count = [](const auto& a, const auto& b) { return a.second > b.second; };
  std::sort(biased.begin(), biased.end(), by_count);
  for (size_t i = 0; i < biased.size() && i < 24; ++i)
    REXLOG_INFO("cod3: host draws: biased {}", Describe(biased[i].first, biased[i].second));
  for (const auto& [key, count] : sky) REXLOG_INFO("cod3: host draws: sky clouds {}", Describe(key, count));
  if (biased.empty()) {  // no bias anywhere: the render targets the color draws use, to see what else differs
    std::map<uint32_t, uint64_t> targets;
    for (const auto& [key, count] : g_counts)
      if (!(key.target >> 31)) targets[key.target & 0x03FF0007u] += count;
    std::string text;
    for (const auto& [target, count] : targets) {
      char item[64];
      std::snprintf(item, sizeof item, " (format %u mode %u: %llu)", Format(target), target & 7,
                    (unsigned long long)count);
      text += item;
    }
    REXLOG_INFO("cod3: host draws: color draws by render target 0:{}", text);
  }
}

int32_t Start(void*, const RexHostGpu* gpu) {
  if (gpu->struct_size < offsetof(RexHostGpu, register_count) + sizeof(uint32_t) || !gpu->registers ||
      gpu->register_count <= kModeControl)
    return 0;
  g_registers = gpu->registers;
  g_register_count = gpu->register_count;
  g_next_log = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  return 1;
}

// [rexglue-native] 2026-11-09 rn22: the constants and fetch constants the GPU really has at the soldiers' and the
// rifle's draws. Their effect parameters go into the command buffer, not into Direct3D's shadow of the constants, so
// ProbeModelShader read 0 from c16 up (rn20), and the native side doesn't know the light those shaders were given.
// The register file holds 512 float4 ALU constants from 0x4000 (the vertex shader's c0-c255, then the pixel
// shader's) and 32 six-dword fetch constants from 0x4800. Each watched pixel shader's first kWatchedLogged draws,
// logged with its light constants and how its textures are fetched (base and format, signs, exponent).
constexpr uint32_t kPixelConstants = 0x4000 + 256 * 4;
constexpr uint32_t kFetchConstants = 0x4800;
constexpr int kWatchedLogged = 40;  // rn23: 40 (rn22: 4), to pair them with the CPU side's draws by their key
struct Watched {
  uint64_t pixel_shader;
  const char* what;
  int first, last;  // the pixel constants logged
};
constexpr Watched kWatched[] = {
    {0x3BA30872B3955C23ull, "fabric (the uniforms; c17 LIGHT_COLOR1, c18-c26 irradiance, c27 PROJCOLOR)", 16, 27},
    {0xCFC45995D1294CCEull, "Springfield (c18 LIGHT_COLOR1, c19-c27 irradiance, c28 PROJCOLOR, c29-c32 material)", 16,
     32},
    {0xCDBAC6026B525050ull, "gun and arms (bumped)", 16, 28},
};
int g_watched_logged[std::size(kWatched)] = {};

void LogWatched(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6) return;
  // rn25: from frame 2900, as the CPU side's lines (a debug read of the game's count; rn23: 1500), and only constants
  // not logged before (c17 up: c16, the eye, moves every frame), so the soldiers show beside the view model
  if (g_frames < 2900) return;
  static std::vector<uint64_t> seen[std::size(kWatched)];  // (the GPU thread only)
  for (size_t w = 0; w < std::size(kWatched); ++w) {
    if (draw->pixel_shader != kWatched[w].pixel_shader || g_watched_logged[w] >= kWatchedLogged) continue;
    uint64_t signature = 1469598103934665603ull;
    // rn27: the fabric's lines by their diffuse texture (tf5's base) and their rows (c18) instead, so the flickering
    // fire (c17) on the view model's sleeves doesn't take every line and each soldier's diffuse shows once
    const bool by_texture = kWatched[w].pixel_shader == 0x3BA30872B3955C23ull;
    const int from = by_texture ? 18 : kWatched[w].first + 1, to = by_texture ? 18 : kWatched[w].last;
    if (by_texture) signature = (signature ^ (g_registers[kFetchConstants + 6 * 5 + 1] & ~0xFFFu)) * 1099511628211ull;
    for (int c = from; c <= to; ++c) {
      for (int i = 0; i < 4; ++i) {
        float v;
        std::memcpy(&v, g_registers + kPixelConstants + 4 * c + i, sizeof v);
        const double scale = by_texture ? 100.0 : 1000.0;
        const double rounded = std::isfinite(v) ? std::round(std::clamp(double{v}, -1e9, 1e9) * scale) : 0.0;
        signature = (signature ^ static_cast<uint64_t>(static_cast<int64_t>(rounded))) * 1099511628211ull;
      }
    }
    if (std::find(seen[w].begin(), seen[w].end(), signature) != seen[w].end()) continue;
    seen[w].push_back(signature);
    ++g_watched_logged[w];
    std::string constants, fetches;
    char item[112];
    for (int c = kWatched[w].first; c <= kWatched[w].last; ++c) {
      float v[4];
      std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
      std::snprintf(item, sizeof item, " c%d=(%.4g %.4g %.4g %.4g)", c, v[0], v[1], v[2], v[3]);
      constants += item;
    }
    for (int slot = 1; slot <= 6; ++slot) {
      const uint32_t* f = g_registers + kFetchConstants + 6 * slot;
      const int raw = static_cast<int>((f[3] >> 13) & 0x3F);
      std::snprintf(item, sizeof item, " tf%d %08X/%u signs %02X exp %d", slot, f[1] & ~0xFFFu, f[1] & 0x3F,
                    (f[0] >> 2) & 0xFF, raw >= 32 ? raw - 64 : raw);
      fetches += item;
    }
    // rn23: the key the CPU side's "rn23 cpu draw" lines carry: the vertex constants' c0.w c1.w c2.w (the world
    // matrix's translation)
    float key[3];
    for (int i = 0; i < 3; ++i) std::memcpy(&key[i], g_registers + 0x4000 + 4 * i + 3, sizeof key[i]);
    REXLOG_INFO("cod3: host draws: {} (draw {}): key {:.4g} {:.4g} {:.4g}; pixel{}; fetch{}", kWatched[w].what, g_draws,
                key[0], key[1], key[2], constants, fetches);
  }
}

// [rexglue-native] 2026-11-09 rn28: the game's draws that read one of the diffuse textures the native side draws as
// fabric (g_fabric_diffuse), through any pixel shader but the fabric one: once per (pixel shader, texture), up to
// kFabricShadersLogged, with the shaders, which fetch slot holds it, the pixel constants c16-c31 and the first eight
// fetch slots' bases. From frame 2900 (debug only, host draws).
constexpr int kFabricShadersLogged = 24;
void LogFabricTextureDraws(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6 || g_frames < 2900) return;
  if (draw->pixel_shader == 0x3BA30872B3955C23ull) return;
  static int logged = 0;  // (the GPU thread only)
  static std::vector<std::pair<uint64_t, uint32_t>> seen;
  if (logged >= kFabricShadersLogged) return;
  const uint32_t count = g_fabric_diffuse_count.load(std::memory_order_acquire);
  if (!count) return;
  for (int slot = 0; slot < 16; ++slot) {
    const uint32_t at = g_registers[kFetchConstants + 6 * slot + 1] & 0x1FFFF000u;
    if (!at) continue;
    bool kept = false;
    for (uint32_t i = 0; i < count && !kept; ++i) kept = g_fabric_diffuse[i].load(std::memory_order_relaxed) == at;
    if (!kept) continue;
    const std::pair<uint64_t, uint32_t> pair{draw->pixel_shader, at};
    if (std::find(seen.begin(), seen.end(), pair) != seen.end()) return;
    seen.push_back(pair);
    ++logged;
    std::string constants, fetches;
    char item[112];
    // rn29: and c252-c255, where the shader's own literal constants sit (rn21: the first 64 bytes of its block)
    for (int c : {16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 252, 253, 254, 255}) {
      float v[4];
      std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
      std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
      constants += item;
    }
    for (int f = 0; f < 8; ++f) {
      std::snprintf(item, sizeof item, " tf%d %08X", f, g_registers[kFetchConstants + 6 * f + 1] & 0x1FFFF000u);
      fetches += item;
    }
    float key[3];
    for (int i = 0; i < 3; ++i) std::memcpy(&key[i], g_registers + 0x4000 + 4 * i + 3, sizeof key[i]);
    REXLOG_INFO("cod3: host draws: rn28 fabric diffuse {:08X} in tf{} of vs {:016X} ps {:016X} (draw {}): key {:.4g} "
                "{:.4g} {:.4g}; pixel{}; fetch{}", at, slot, draw->vertex_shader, draw->pixel_shader, g_draws, key[0],
                key[1], key[2], constants, fetches);
    return;
  }
}

// [rexglue-native] 2026-11-09 rn35: the game's draws of the watched color maps (cod3_debug_ngl_side_watch, kept by the
// native side in g_watched_diffuse): once per (pixel shader, texture), up to kWatchedShadersLogged, with the shaders,
// the fetch slot, the render target's format, exponent bias and blend, the pixel constants c16-c40 and c252-c255 (the
// shader's literals), and the first eight fetch slots' bases, formats and exponents. From frame 2900 (debug only, host
// draws).
// [acct2-bro] 2026-11-13 rn65c: and the pixel constants c0-c7 and the vertex constants from c0 (it was from c16):
// an old class's draw hands its shaders everything below c16 (cdSimple's 0x820E0AB8: c0-c11 the object's rows, up
// to four lights' ways and colors, c12-c13 from 0x82157470).
constexpr int kWatchedShadersLogged = 32;
constexpr int kAfterWatchedLogged = 2, kAfterWatchedTimes = 4;  // rn41k (LogAfterWatched)
int g_after_watched = 0, g_after_watched_times = 0;              // (the GPU thread only)
void LogWatchedTextureDraws(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6 || g_frames < kWatchFrom) return;  // rn88a
  static int logged = 0;  // (the GPU thread only)
  static std::vector<std::pair<uint64_t, uint32_t>> seen;
  if (logged >= kWatchedShadersLogged) return;
  const uint32_t count = g_watched_diffuse_count.load(std::memory_order_acquire);
  if (!count) return;
  for (int slot = 0; slot < 16; ++slot) {
    const uint32_t at = g_registers[kFetchConstants + 6 * slot + 1] & 0x1FFFF000u;
    if (!at) continue;
    bool kept = false;
    for (uint32_t i = 0; i < count && !kept; ++i) kept = g_watched_diffuse[i].load(std::memory_order_relaxed) == at;
    if (!kept) continue;
    const std::pair<uint64_t, uint32_t> pair{draw->pixel_shader, at};
    if (std::find(seen.begin(), seen.end(), pair) != seen.end()) return;
    seen.push_back(pair);
    ++logged;
    std::string constants, fetches;
    char item[112];
    for (int c = 0; c <= 255; c = c == 7 ? 16 : c == 40 ? 252 : c + 1) {  // rn65c: from c0 (it was from c16)
      float v[4];
      std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
      std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
      constants += item;
    }
    for (int f = 0; f < 8; ++f) {
      const uint32_t* w = g_registers + kFetchConstants + 6 * f;
      const int raw = static_cast<int>((w[3] >> 13) & 0x3F);
      std::snprintf(item, sizeof item, " tf%d %08X/%u exp %d", f, w[1] & 0x1FFFF000u, w[1] & 0x3F,
                    raw >= 32 ? raw - 64 : raw);
      fetches += item;
    }
    float key[3];
    for (int i = 0; i < 3; ++i) std::memcpy(&key[i], g_registers + 0x4000 + 4 * i + 3, sizeof key[i]);
    // rn46f: the vertex constants c16-c31 too (the foliage shaders, C6FBD58C7DDD5DB1 and kin with pixel shader
    // 958A306F47544AEF, light in the vertex shader: c24 + c25, c27 x c28 by the sun's height from c26, a nearby
    // light c21-c23)
    std::string vertex_constants;
    for (int c = 0; c <= 31; ++c) {  // rn65c: from c0 (it was from c16)
      float v[4];
      std::memcpy(v, g_registers + 0x4000 + 4 * c, sizeof v);
      std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
      vertex_constants += item;
    }
    float watched_ref;  // [acct2-bro] 2026-11-14 rn88a: RB_ALPHA_REF
    std::memcpy(&watched_ref, g_registers + 0x210E, sizeof watched_ref);
    REXLOG_INFO("cod3: host draws: rn35 watched {:08X} in tf{} of vs {:016X} ps {:016X} (draw {}): target format {} "
                "bias {:+d} blend {:08X} colorcontrol {:08X} alpha ref {:.4g} depthcontrol {:08X}; key {:.4g} {:.4g} "
                "{:.4g}; pixel{}; fetch{}; vertex{}", at, slot,
                draw->vertex_shader, draw->pixel_shader, g_draws, Format(g_registers[kColorInfo]),
                ExpBias(g_registers[kColorInfo]), g_registers[kBlend0], g_registers[0x2202], watched_ref,  // rn88a
                g_registers[0x2200], key[0], key[1], key[2], constants, fetches,
                vertex_constants);
    // [rexglue-native thread2 2026-11-24] (debug) PA_CL_CLIP_CNTL (0x2204): bit 16 CLIP_DISABLE. With it set the
    // SDK clamps the depth instead of clipping (vulkan/pipeline_cache.cpp depthClampEnable), so the game's picture
    // keeps what lies past its far plane (Saint-Lo's P-47s, about 9,000 units off against r_zfar 8192); native clips.
    float z_port[2];  // PA_CL_VPORT_ZSCALE / ZOFFSET (0x2113 / 0x2114)
    std::memcpy(z_port, g_registers + 0x2113, sizeof z_port);
    REXLOG_INFO("cod3: host draws: thread2 clip {:08X} (draw {}): PA_CL_CLIP_CNTL {:08X} (clip disabled {}), "
                "viewport z scale {:.6g} offset {:.6g}", at, g_draws, g_registers[0x2204],
                (g_registers[0x2204] >> 16) & 1, z_port[0], z_port[1]);
    if (REXCVAR_GET(cod3_debug_ngl_side_decal_watch)) {  // [rexglue-native stlo 2026-11-17] patch16 (debug)
      float port[6];
      std::memcpy(port, g_registers + 0x210F, sizeof port);
      REXLOG_INFO("cod3: host draws: stlo raster {:08X} (draw {}): PA_SU_VTX_CNTL {:08X} (pixel center {}), "
                  "PA_CL_VTE_CNTL {:08X}, PA_SU_SC_MODE_CNTL {:08X}, PA_SC_WINDOW_OFFSET {:08X}, viewport scale and "
                  "offset x {:.6g} {:.6g} y {:.6g} {:.6g} z {:.6g} {:.6g}", at, g_draws, g_registers[0x2302],
                  g_registers[0x2302] & 1, g_registers[0x2206], g_registers[0x2205], g_registers[0x2080], port[0],
                  port[1], port[2], port[3], port[4], port[5]);
    }
    if (g_after_watched_times < kAfterWatchedTimes) {  // rn41k
      ++g_after_watched_times;
      g_after_watched = kAfterWatchedLogged;
    }
    return;
  }
}

// [rexglue-native] 2026-11-10 rn41k: the draws right after a watched one. rn41j: the game draws the lantern's glass
// with 5DD7AA099EE15C4F (its color map times the corners' colors, blended by the map's alpha), the first of its
// technique's two passes; 0x82143F70 draws such a technique's passes one after another, so the second pass is the next
// draw. kAfterWatchedLogged draws after each of the first kAfterWatchedTimes watched ones, with their shaders, blend,
// fetch slots, and vertex (c16-c31) and pixel (c16-c40, c252-c255) constants (debug only, host draws).
void LogAfterWatched(const RexHostDraw* draw) {
  if (g_after_watched <= 0 || g_register_count < kFetchConstants + 32 * 6) return;
  --g_after_watched;
  std::string vertex, pixel, fetches;
  char item[112];
  for (int c = 16; c <= 31; ++c) {
    float v[4];
    std::memcpy(v, g_registers + 0x4000 + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    vertex += item;
  }
  for (int c = 16; c <= 255; c = c == 40 ? 252 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    pixel += item;
  }
  for (int f = 0; f < 8; ++f) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    const int raw = static_cast<int>((w[3] >> 13) & 0x3F);
    std::snprintf(item, sizeof item, " tf%d %08X/%u exp %d", f, w[1] & 0x1FFFF000u, w[1] & 0x3F,
                  raw >= 32 ? raw - 64 : raw);
    fetches += item;
  }
  REXLOG_INFO("cod3: host draws: rn41k after watched: vs {:016X} ps {:016X} (draw {}): target format {} bias {:+d} "
              "blend {:08X}; fetch{}; vertex{}; pixel{}", draw->vertex_shader, draw->pixel_shader, g_draws,
              Format(g_registers[kColorInfo]), ExpBias(g_registers[kColorInfo]), g_registers[kBlend0], fetches,
              vertex, pixel);
}

// [rexglue-native] 2026-11-10 rn41t: the game's leaf draws (St-Bert rn41s: the native leaves come out flat dark green,
// the game's lit yellow-green toward the sun). SpeedTree's leaves (sub_823F5028) are drawn with pixel shader
// 6189945E43D7FBC8: out = saturate(the leaf map x (the vertex shader's light x c16 g_fDiffuseScale + c17
// g_vMaterialAmbient)) x c22.w, cut out below c18 g_fTreeAlphaTestValue; its vertex shader lights each leaf from c58 /
// c59 g_vLightColor0 / 1 and c60 / c61 g_vLightDir0 / 1 (rn41s's saved shaders, named by tools' ps_names.py). The
// game sets these by its effect's handles, not in the device's copy, so they are read here at the GPU's draws: up to
// kLeafDrawsLogged draws whose values differ, from frame 1500, with the shaders, the leaf map's base, the pixel
// constants c16-c22 and c252-c255 and the vertex constants c40-c95 (rn41w: from c40, for c45 g_vMaterialDiffuse) and
// c252-c255 (debug only, host draws).
constexpr uint64_t kLeafPixelShader = 0x6189945E43D7FBC8ull;
constexpr int kLeafDrawsLogged = 8;
void LogLeafDraws(const RexHostDraw* draw) {
  if (draw->pixel_shader != kLeafPixelShader || g_register_count < kFetchConstants + 32 * 6 || g_frames < 1500 ||
      !REXCVAR_GET(cod3_debug_ngl_side))
    return;
  static int logged = 0;  // (the GPU thread only)
  static std::vector<uint64_t> seen;
  if (logged >= kLeafDrawsLogged) return;
  uint64_t signature = 1469598103934665603ull;  // the material's and the lights' values, as stored
  for (int c = 16; c <= 18; ++c) {
    for (int i = 0; i < 4; ++i) signature = (signature ^ g_registers[kPixelConstants + 4 * c + i]) * 1099511628211ull;
  }
  for (int c = 57; c <= 61; ++c) {
    for (int i = 0; i < 4; ++i) signature = (signature ^ g_registers[0x4000 + 4 * c + i]) * 1099511628211ull;
  }
  if (std::find(seen.begin(), seen.end(), signature) != seen.end()) return;
  seen.push_back(signature);
  ++logged;
  std::string vertex, pixel;
  char item[112];
  for (int c = 16; c <= 255; c = c == 22 ? 252 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    pixel += item;
  }
  for (int c = 40; c <= 255; c = c == 95 ? 252 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + 0x4000 + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    vertex += item;
  }
  const uint32_t* map = g_registers + kFetchConstants;  // the leaf map is tf0 (samCompositeLeafMap s0)
  REXLOG_INFO("cod3: host draws: rn41t leaves: vs {:016X} ps {:016X} (draw {}, frame {}): leaf map {:08X}/{}; "
              "blend {:08X}; pixel{}; vertex{}", draw->vertex_shader, draw->pixel_shader, g_draws, g_frames,
              map[1] & 0x1FFFF000u, map[1] & 0x3F, g_registers[kBlend0], pixel, vertex);
}

// [acct2-bro] 2026-11-13 rn64b (the owner, 11-13 01:18: the depth of field while aiming): the game's depth of field
// mix (pixel shader 257C1107399A3162, drawn by the pass 0x82149C80) with the constants the GPU has at its draw: c0
// (the near plane, then the depths at 10 units, at the near distance and at the far one) and c252 to c255, the
// shader's own literals (c255: x the blur of what is nearer than 10 units, y the blur's growth per unit of depth, z
// what the depth is taken from), with the three textures' bases and formats. Up to kDofDrawsLogged lines, one every 60
// frames at most (debug only, host draws).
constexpr uint64_t kDofMixShader = 0x257C1107399A3162ull;
constexpr int kDofDrawsLogged = 12;
void LogDepthOfFieldDraws(const RexHostDraw* draw) {
  if (draw->pixel_shader != kDofMixShader || g_register_count < kFetchConstants + 32 * 6 ||
      !REXCVAR_GET(cod3_debug_ngl_side))
    return;
  static int logged = 0;  // (the GPU thread only)
  static uint64_t last_frame = 0;
  if (logged >= kDofDrawsLogged || (logged && g_frames < last_frame + 60)) return;
  last_frame = g_frames;
  ++logged;
  constexpr int kRegisters[] = {0, 252, 253, 254, 255};
  std::string pixel, fetches;
  char item[112];
  for (int c : kRegisters) {
    float v[4];
    std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.9g %.9g %.9g %.9g)", c, v[0], v[1], v[2], v[3]);
    pixel += item;
  }
  for (int f = 0; f < 3; ++f) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    std::snprintf(item, sizeof item, " tf%d %08X/%u %ux%u", f, w[1] & 0x1FFFF000u, w[1] & 0x3F, (w[2] & 0x1FFF) + 1,
                  ((w[2] >> 13) & 0x1FFF) + 1);
    fetches += item;
  }
  REXLOG_INFO("cod3: host draws: rn64b the depth of field's mix: vs {:016X} (draw {}, frame {}): blend {:08X}; "
              "pixel{}; fetch{}", draw->vertex_shader, g_draws, g_frames, g_registers[kBlend0], pixel, fetches);
}

// [rexglue-native] 2026-11-10 rn42d: the game's effect draws (the quad batcher's vertex shaders: the plain pair's
// 6AB7A24B1D031539 and the soft pair's AACFBC52742E4628), to see which textures the GPU samples. rn42c: one flush's
// texture kept from Direct3D's copy of fetch constant 0 (KeepEffectDraw) was 0D84C000, a 16 x 16 opaque white frame
// with a dark middle (NGL's default texture?), drawn natively as the tank barrel's square smoke (owner 09:13), where
// the game's picture has soft haze. Once per distinct (shaders, fetch slots 0-3 bases), up to 48 lines, from frame 600:
// the shaders, the blend, fetch slots 0-3 (base, format, size) and pixel c0 (debug only, host draws).
constexpr uint64_t kEffectPlainVertexShader = 0x6AB7A24B1D031539ull;
constexpr uint64_t kEffectSoftVertexShader = 0xAACFBC52742E4628ull;
void LogEffectHostDraws(const RexHostDraw* draw) {
  if ((draw->vertex_shader != kEffectPlainVertexShader && draw->vertex_shader != kEffectSoftVertexShader) ||
      g_register_count < kFetchConstants + 32 * 6 || g_frames < 600 || !REXCVAR_GET(cod3_debug_ngl_side))
    return;
  static int logged = 0;  // (the GPU thread only)
  static std::vector<uint64_t> seen;
  if (logged >= 48) return;
  uint64_t signature = draw->vertex_shader * 31 + draw->pixel_shader;
  for (int f = 0; f < 4; ++f) signature = signature * 1000003 + (g_registers[kFetchConstants + 6 * f + 1] & 0x1FFFF000u);
  if (std::find(seen.begin(), seen.end(), signature) != seen.end()) return;
  seen.push_back(signature);
  ++logged;
  std::string fetches;
  char item[96];
  for (int f = 0; f < 4; ++f) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    std::snprintf(item, sizeof item, " tf%d %08X/%u %ux%u", f, w[1] & 0x1FFFF000u, w[1] & 0x3F, (w[2] & 0x1FFF) + 1,
                  ((w[2] >> 13) & 0x1FFF) + 1);
    fetches += item;
  }
  float c0[4];
  std::memcpy(c0, g_registers + kPixelConstants, sizeof c0);
  REXLOG_INFO("cod3: host draws: rn42d effect draw: vs {:016X} ps {:016X} (draw {}, frame {}): blend {:08X};{}; pixel "
              "c0 ({:.4g} {:.4g} {:.4g} {:.4g})",
              draw->vertex_shader, draw->pixel_shader, g_draws, g_frames, g_registers[kBlend0], fetches, c0[0], c0[1],
              c0[2], c0[3]);
}

// [rexglue-native] 2026-11-10 rn42e/rn42f: which texture the GPU draws the native side's square flushes with. Both effect
// vertex shaders (rn9's dump: shader_AACFBC52742E4628 / 6AB7A24B1D031539.ucode.vert) move a corner to c25 (NAN_VALUE)
// when (c255.x > w) and ((c255.w > its alpha, and |x| or |y| > w x c255.z) != c255.y); rn42e read the literals,
// c255 = (200 0 1.5 0.05): a corner nearer than 200 that is faint (alpha under 0.05) and off the screen by half
// again. That hides no visible quad, so the shaders don't explain the squares. rn42e's 24 GPU draws with 0D84C000
// (frames 1965-1988) were all of one effect (c14 -0.000769 1.154), while the native side's 10-quad square flush is
// another (c14 -0.0005882 1.176). rn42f: once per distinct (fetch slot 0's base, index count, kind, shaders), up to 60
// lines from frame 600, the effect draws whose texture is 0D84C000 or whose c14.x is that flush's: the texture, the
// count, c14, c16, and the first corner (vertex fetch constant 95 at the draw's first index: place and color), to
// pair the GPU's draw of that flush with the native side's (KeepEffectDraw's rn42f lines; debug only, host draws).
float VertexConstant(int c, int i) {
  float v;
  std::memcpy(&v, g_registers + 0x4000 + 4 * c + i, sizeof v);
  return v;
}

// [rexglue-native] 2026-11-10 rn42m: the game's own effect draws on each frame (the alpha-only ones aside, as
// natively), logged on the frames cod3_debug_ngl_side_live_shots saves and the four after (the GPU runs behind), to set
// beside the native frames' effects lines: does the game draw the same flushes every frame, or alternate (rn42l, with
// cod3_native_effects_whole_list, drew 138 and 118 flushes on alternate frames)? A frame's effects end at their
// blend-back (VS 118071C8F97830EA), which the game draws once a frame after them.
constexpr uint64_t kEffectBlendBackVertexShader = 0x118071C8F97830EAull;
void CountEffectFrame(const RexHostDraw* draw) {
  static uint32_t draws = 0, quads = 0;  // (the GPU thread only)
  static std::map<uint32_t, uint32_t> textures;
  if (draw->vertex_shader == kEffectPlainVertexShader || draw->vertex_shader == kEffectSoftVertexShader) {
    if (!(g_registers[kColorMask] & 7u) || g_register_count < kFetchConstants + 32 * 6) return;
    ++draws;
    quads += draw->index_count / 6;
    ++textures[g_registers[kFetchConstants + 1] & 0x1FFFF000u];
    return;
  }
  if (draw->vertex_shader != kEffectBlendBackVertexShader) return;
  const uint64_t frame = g_frames;
  bool window = false;
  for (uint64_t back = 0; back <= 4 && !window; ++back) window = frame >= back && LiveShotFrame(frame - back);
  if (window && REXCVAR_GET(cod3_debug_ngl_side)) {
    std::string list;
    for (const auto& [address, count] : textures) {
      char item[24];
      std::snprintf(item, sizeof item, " %08X x%u", address, count);
      list += item;
    }
    REXLOG_INFO("cod3: host draws: rn42m GPU effects (native frame {}): {} draws, {} quads;{}", frame, draws, quads,
                list);
  }
  draws = quads = 0;
  textures.clear();
}

void LogEffectFlushes(const RexHostDraw* draw) {
  if ((draw->vertex_shader != kEffectPlainVertexShader && draw->vertex_shader != kEffectSoftVertexShader) ||
      g_register_count < kFetchConstants + 32 * 6 || g_frames < 600 || !REXCVAR_GET(cod3_debug_ngl_side))
    return;
  const uint32_t tf0 = g_registers[kFetchConstants + 1] & 0x1FFFF000u;
  const bool square_kind = std::fabs(VertexConstant(14, 0) + 0.0005882f) < 0.00002f;
  // rn42g: and, to compare, the first 8 other textures' draws from frame 1800 (once per texture)
  static int others = 0;  // (the GPU thread only)
  static std::vector<uint32_t> other_seen;
  const bool other = tf0 != 0x0D84C000u && !square_kind;
  if (other) {
    if (others >= 8 || g_frames < 1800 ||
        std::find(other_seen.begin(), other_seen.end(), tf0) != other_seen.end())
      return;
    other_seen.push_back(tf0);
    ++others;
  }
  static int logged = 0;
  static std::vector<uint64_t> seen;
  if (!other) {
    if (logged >= 60) return;
    const uint64_t key = (uint64_t{tf0} << 32) ^ (uint64_t{draw->index_count} << 4) ^ (square_kind ? 1u : 0u) ^
                         (draw->vertex_shader == kEffectSoftVertexShader ? 2u : 0u);
    if (std::find(seen.begin(), seen.end(), key) != seen.end()) return;
    seen.push_back(key);
    ++logged;
  }
  // rn42g: where the draw goes. RB_SURFACE_INFO (0x2000: 0-13 the surface's pitch), RB_COLOR_INFO (0x2001: 0-11 the
  // EDRAM base, 16-19 the format), RB_DEPTH_INFO (0x2002: 0-11 the depth's EDRAM base), RB_COLOR_MASK (0x2104),
  // RB_DEPTHCONTROL (0x2200: bit 1 the depth test, 2 its write, 4-6 the function), PA_SC_WINDOW_SCISSOR_TL / BR
  // (0x2081 / 0x2082: x 0-14, y 16-30) and PA_CL_VPORT_XSCALE / YSCALE (0x210F / 0x2111, floats).
  auto real_register = [](uint32_t r) {
    float f;
    std::memcpy(&f, g_registers + r, sizeof f);
    return f;
  };
  char target[200];
  std::snprintf(target, sizeof target,
                "surface %08X color %08X depth %08X mask %X depthcontrol %08X scissor %u,%u-%u,%u viewport scale "
                "%.4g %.4g",
                g_registers[0x2000], g_registers[0x2001], g_registers[0x2002], g_registers[kColorMask] & 0xF,
                g_registers[0x2200], g_registers[0x2081] & 0x7FFF, (g_registers[0x2081] >> 16) & 0x7FFF,
                g_registers[0x2082] & 0x7FFF, (g_registers[0x2082] >> 16) & 0x7FFF, real_register(0x210F),
                real_register(0x2111));
  // The first corner: vertex fetch constant 95 (2 dwords: type 3 and the address in bytes; the size in dwords in the
  // second's bits 2-25, its endianness in bits 0-1), at the draw's first index (16-bit, as the batcher's buffer).
  char corner[160] = " -";
  uint8_t* physical = PhysicalBase();
  const uint32_t d0 = g_registers[kFetchConstants + 190], d1 = g_registers[kFetchConstants + 191];
  if (physical && (d0 & 3) == 3 && draw->indexed && draw->index_format == 0 && draw->index_guest_address &&
      draw->index_guest_address < 0x20000000u) {
    const uint8_t* index = physical + draw->index_guest_address;
    const uint32_t first =
        draw->index_endian ? (uint32_t{index[0]} << 8 | index[1]) : (uint32_t{index[1]} << 8 | index[0]);
    const uint32_t at = (d0 & 0x1FFFFFFCu) + 48 * first;
    if (uint64_t{12} * (first + 1) <= ((d1 >> 2) & 0xFFFFFFu) && at < 0x20000000u) {
      auto word = [&](uint32_t from) {
        uint32_t w;
        std::memcpy(&w, physical + from, 4);
        return (d1 & 3) == 2 ? __builtin_bswap32(w) : w;
      };
      float p[3];
      for (int k = 0; k < 3; ++k) {
        const uint32_t w = word(at + 4 * k);
        std::memcpy(&p[k], &w, 4);
      }
      std::snprintf(corner, sizeof corner, " index %u: (%.1f %.1f %.1f) color %08X", first, p[0], p[1], p[2],
                    word(at + 12));
    }
  }
  REXLOG_INFO("cod3: host draws: rn42f effect flush{}: vs {:016X} (draw {}, frame {}): tf0 {:08X} {}x{}, count {}, c14 "
              "({:.4g} {:.4g}), c16 ({:.3g} {:.3g} {:.3g} {:.3g}), blend {:08X}; {}; first corner{}",
              other ? " (other)" : "", draw->vertex_shader, g_draws, g_frames, tf0,
              (g_registers[kFetchConstants + 2] & 0x1FFF) + 1, ((g_registers[kFetchConstants + 2] >> 13) & 0x1FFF) + 1,
              draw->index_count, VertexConstant(14, 0), VertexConstant(14, 1), VertexConstant(16, 0),
              VertexConstant(16, 1), VertexConstant(16, 2), VertexConstant(16, 3), g_registers[kBlend0], target,
              corner);
}

// [rexglue-native] 2026-11-10 rn42i: how the game brings its quarter-size effects back into the picture (rn42g: its
// smoke, dust and fire go to a 640 x 360 target, surface 0A000280 color base 0x2D0, all four channels; the tank smoke's
// framed quads write only the full-size frame's alpha). On frames 1800, 1950 and 2100, from the first effect draw into
// the quarter-size target, the next kTraceEvents draws and resolves in order: a draw's shaders, primitive and count,
// fetch slots 0-3 (base and size), the surface and color target, the mask, the blend and the depth control; a resolve's
// RB_COPY_CONTROL (0x2318), destination base, pitch and info (0x2319-0x231B), and the surface and color it copies from
// (debug only, host draws).
constexpr int kTraceEvents = 420;  // rn44h: 140 until then; a busy frame draws over 170 effect flushes before the rest
int g_trace_left = 0;            // (the GPU thread only)
uint64_t g_trace_frame = 0;
std::vector<uint64_t> g_traced;  // the frames traced

// [rexglue-native] 2026-11-10 rn44r: with the alpha test. rn44q: the wreck is drawn as the world is (one depth range,
// test and offset), so the dust isn't hidden by the depth test; rn44p's pictures show the native side hazier over the
// whole view, not at the wreck alone. The haze is many faint quads laid over each other, and an alpha test would take
// each one's faint pixels away before they add up: RB_COLORCONTROL (0x2202: bits 0-2 the alpha function, bit 3 the
// alpha test, bit 4 alpha to mask) and RB_ALPHA_REF (0x210E, a float).
std::string TraceTarget() {
  char text[200];
  float alpha_ref;
  std::memcpy(&alpha_ref, g_registers + 0x210E, sizeof alpha_ref);
  std::snprintf(text, sizeof text,
                "surface %08X color %08X depth %08X mask %X blend %08X depthcontrol %08X colorcontrol %08X alpha ref "
                "%.5g",
                g_registers[0x2000], g_registers[0x2001], g_registers[0x2002], g_registers[kColorMask] & 0xF,
                g_registers[kBlend0], g_registers[0x2200], g_registers[0x2202], alpha_ref);
  return text;
}

// [rexglue-native] 2026-11-10 rn44a: for the native quarter-size effect pass. (1) What the game does BEFORE its first
// effect draw into the quarter-size target: the last kTraceBefore draws and resolves, kept from the frame before each
// trace and logged when the trace starts (how the 640 x 360 depth at EDRAM base 0x388 and the depth texture 053F2000
// the soft effects read are made from the full-size depth). (2) The blend-back draw's numbers (PS 8E6F505DEE7CDF9E):
// its pixel constants c0, c1 and c255, its viewport, and its three corners (vertex fetch constant 95: x y z u v).
// Debug only (cod3_debug_ngl_side with the host draw hook).
constexpr int kTraceBefore = 60;
std::string g_trace_before[kTraceBefore];
int g_trace_before_count = 0;  // events kept so far (the GPU thread only); the newest at (count - 1) % kTraceBefore
// each trace starts at the first effect draw from its frame on: 1800, 1950 and 2100 unless
// cod3_debug_host_draws_trace_from says another first frame (rn44h)
uint64_t TraceFrom(size_t trace) {
  const int32_t first = REXCVAR_GET(cod3_debug_host_draws_trace_from);
  return static_cast<uint64_t>(first > 0 ? first : 1800) + 150 * trace;
}
constexpr uint64_t kEffectBlendBackPixelShader = 0x8E6F505DEE7CDF9Eull;

std::string TraceFetches() {
  std::string fetches;
  char item[64];
  for (int f = 0; f < 4; ++f) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    if ((w[0] & 3) != 2) continue;
    std::snprintf(item, sizeof item, " tf%d %08X/%u %ux%u", f, w[1] & 0x1FFFF000u, w[1] & 0x3F, (w[2] & 0x1FFF) + 1,
                  ((w[2] >> 13) & 0x1FFF) + 1);
    fetches += item;
  }
  return fetches.empty() ? " no textures" : fetches;
}

float TraceRegister(uint32_t r) {
  float f;
  std::memcpy(&f, g_registers + r, sizeof f);
  return f;
}

// rn44a: whether events are kept for the lines before a trace (from the frame before its first one)
bool TraceKeeping() {
  return g_trace_left == 0 && g_traced.size() < 3 && g_frames + 1 >= TraceFrom(g_traced.size());
}

void TraceKeep(std::string line) {
  g_trace_before[g_trace_before_count % kTraceBefore] = std::move(line);
  ++g_trace_before_count;
}

std::string TraceDrawLine(const RexHostDraw* draw) {
  char text[520];  // (rn44r: TraceTarget grew)
  std::snprintf(text, sizeof text,
                "draw vs %016llX ps %016llX primitive %u count %u;%s; %s; viewport scale %.4g %.4g %.4g offset %.4g "
                "%.4g %.4g",
                static_cast<unsigned long long>(draw->vertex_shader),
                static_cast<unsigned long long>(draw->pixel_shader), static_cast<unsigned>(draw->primitive_type),
                static_cast<unsigned>(draw->index_count), TraceFetches().c_str(), TraceTarget().c_str(),
                TraceRegister(0x210F), TraceRegister(0x2111), TraceRegister(0x2113), TraceRegister(0x2110),
                TraceRegister(0x2112), TraceRegister(0x2114));
  std::string line = text;
  // rn44j: an effect draw's own vertex constants as the GPU got them (c12.x, c14.xy, c16, c17.xy, c255), to set
  // beside what the native side read for the same flush (EffectDraws' rn44j lines)
  if (draw->vertex_shader == kEffectPlainVertexShader || draw->vertex_shader == kEffectSoftVertexShader) {
    const auto c = [](uint32_t constant, uint32_t part) { return TraceRegister(0x4000 + 4 * constant + part); };
    std::snprintf(text, sizeof text,
                  "; c12.x %.6g, c14 %.6g %.6g, c16 %.4g %.4g %.4g %.4g, c17 %.4g %.4g, c255 %.4g %.4g %.4g %.4g",
                  c(12, 0), c(14, 0), c(14, 1), c(16, 0), c(16, 1), c(16, 2), c(16, 3), c(17, 0), c(17, 1), c(255, 0),
                  c(255, 1), c(255, 2), c(255, 3));
    line += text;
  }
  return line;
}

// [rexglue-native] 2026-11-10 rn44q: how the game draws everything BEFORE its effect pass, by state. rn44o / rn44p: the
// wrecked tank by St-Bert's barn (sherman_d1) stands clear in the game's picture where 45 and more dust quads lie
// between it and the eye (16 to 90 units deep, the hull 250-300), at 100% and at 200% resolution alike, and the game
// draws no model after its blend-back. So the dust must fail the depth test there: is the wreck (or any model) drawn
// with another depth range, depth test or offset than the world? Every draw kept for a trace's "before" lines (from
// the frame before the trace's first to its first effect draw: a frame or two) is counted by its shaders, target,
// mask, blend, depth control, the viewport's depth scale and offset, PA_SU_SC_MODE_CNTL (0x2205) and the polygon
// offset (0x2380 / 0x2381); logged when the trace starts, in the order each was first seen, up to 500 kinds (debug
// only, host draws).
struct TraceKind {
  uint32_t seen = 0;   // the order it was first seen in
  uint32_t draws = 0;
};
std::map<std::string, TraceKind> g_trace_census;  // (the GPU thread only)

void TraceCensusCount(const RexHostDraw* draw) {
  char key[420];  // (rn44r: TraceTarget grew)
  std::snprintf(key, sizeof key,
                "vs %016llX ps %016llX; %s; viewport depth x %.6g + %.6g; mode %08X polygon offset %.6g %.6g",
                static_cast<unsigned long long>(draw->vertex_shader),
                static_cast<unsigned long long>(draw->pixel_shader), TraceTarget().c_str(), TraceRegister(0x2113),
                TraceRegister(0x2114), g_registers[0x2205], TraceRegister(0x2380), TraceRegister(0x2381));
  TraceKind& kind = g_trace_census[key];
  if (!kind.draws) kind.seen = static_cast<uint32_t>(g_trace_census.size());
  ++kind.draws;
}

void TraceCensusLog(uint64_t frame) {
  std::vector<std::pair<uint32_t, const std::string*>> order;
  for (const auto& [key, kind] : g_trace_census) order.emplace_back(kind.seen, &key);
  std::sort(order.begin(), order.end());
  uint32_t shown = 0;
  for (const auto& [seen, key] : order) {
    if (shown++ >= 500) break;
    REXLOG_INFO("cod3: host draws: rn44q kind (frame {}, {}): {} draws: {}", frame, seen,
                g_trace_census[*key].draws, *key);
  }
  REXLOG_INFO("cod3: host draws: rn44q (frame {}): {} kinds of draw before the effect pass", frame,
              g_trace_census.size());
  g_trace_census.clear();
}

void TraceDraw(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  // (the game's frame count moves on while the GPU thread is still on the frame before, so a trace runs by its count
  // of events, not until the count changes)
  const bool effect = draw->vertex_shader == kEffectPlainVertexShader || draw->vertex_shader == kEffectSoftVertexShader;
  if (g_trace_left == 0 && effect && g_traced.size() < 3 && g_frames >= TraceFrom(g_traced.size()) &&
      g_registers[0x2000] == 0x0A000280u) {
    // rn44a: first what came before it, oldest first
    const int kept = g_trace_before_count < kTraceBefore ? g_trace_before_count : kTraceBefore;
    for (int k = kept; k > 0; --k) {
      REXLOG_INFO("cod3: host draws: rn44a before (frame {}, {} before): {}", g_frames, k,
                  g_trace_before[(g_trace_before_count - k) % kTraceBefore]);
    }
    g_trace_before_count = 0;
    TraceCensusLog(g_frames);  // rn44q
    g_traced.push_back(g_frames);
    g_trace_frame = g_frames;
    g_trace_left = kTraceEvents;
  }
  if (TraceKeeping()) {
    TraceKeep(TraceDrawLine(draw));
    TraceCensusCount(draw);  // rn44q
  }
  if (g_trace_left <= 0) return;
  --g_trace_left;
  REXLOG_INFO("cod3: host draws: rn42i trace (frame {}, {} left): {}", g_trace_frame, g_trace_left,
              TraceDrawLine(draw));
  if (draw->pixel_shader == kEffectBlendBackPixelShader) {  // rn44a: the blend-back's numbers
    const uint32_t* c = g_registers + kPixelConstants;
    auto real = [](const uint32_t* w) {
      float f;
      std::memcpy(&f, w, sizeof f);
      return f;
    };
    char corners[400] = " -";
    uint8_t* physical = PhysicalBase();
    const uint32_t d0 = g_registers[kFetchConstants + 190], d1 = g_registers[kFetchConstants + 191];
    const uint32_t at = d0 & 0x1FFFFFFCu;
    if (physical && (d0 & 3) == 3 && at && at < 0x20000000u - 64 && ((d1 >> 2) & 0xFFFFFFu) >= 15) {
      float v[15];
      for (int k = 0; k < 15; ++k) {
        uint32_t w;
        std::memcpy(&w, physical + at + 4 * k, 4);
        if ((d1 & 3) == 2) w = __builtin_bswap32(w);
        std::memcpy(&v[k], &w, 4);
      }
      std::snprintf(corners, sizeof corners,
                    " (%.5g %.5g %.5g; %.6g %.6g) (%.5g %.5g %.5g; %.6g %.6g) (%.5g %.5g %.5g; %.6g %.6g)", v[0], v[1],
                    v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14]);
    }
    REXLOG_INFO("cod3: host draws: rn44a blend-back (frame {}): c0 {:.6g} {:.6g} {:.6g} {:.6g}; c1 {:.6g} {:.6g} {:.6g} "
                "{:.6g}; c255 {:.6g} {:.6g} {:.6g} {:.6g}; corners (x y z; u v){}",
                g_trace_frame, real(c + 0), real(c + 1), real(c + 2), real(c + 3), real(c + 4), real(c + 5),
                real(c + 6), real(c + 7), real(c + 255 * 4), real(c + 255 * 4 + 1), real(c + 255 * 4 + 2),
                real(c + 255 * 4 + 3), corners);
  }
}

// [rexglue-native] 2026-11-10 rn45a: the game's glow, not drawn natively yet (the sky's light bleeding over roofs and
// trees in Saint-Lo, the shafts under the gaps in the Forest's leaves; lvl-a's pictures). rn42i's trace has its start
// after the tint: VS CAD5D7F3BF72F94E with PS C8894F59B8CA31E6 from the picture into a small target (256 x 256
// texture 07DB9000), then PS AC63ECD48A1A99BF back and forth between 07DB9000 and 07DF9000; the trace ended there.
// By the microcode the first keeps the picture only where the depth (tf4) is 0, the sky, and the second is a
// four-tap blur times a gain (c1.x). To draw it natively the whole chain is needed with its numbers: every draw and
// resolve from the first CAD5D7F3 draw of a frame on (kGlowEvents of them, on three frames 600 apart from
// cod3_debug_host_draws_trace_from), each with its textures (stages 0-5), target and states, the pixel constants
// c0-c5 and c255, the vertex constants c0-c1 and the first 44 words of its corners (vertex fetch constant 95).
// Also the full-screen pass that reads the depth before the effects (PS 1EDE11881875F2A7: by its microcode a haze by
// distance, color c2, amount from c0 and c1): its constants, six times. Debug only, host draws.
constexpr uint64_t kGlowVertexShader = 0xCAD5D7F3BF72F94Eull;
constexpr uint64_t kDepthHazePixelShader = 0x1EDE11881875F2A7ull;
constexpr int kGlowEvents = 48;
// rn45b: four numbers the game's start-up sets to 0.95, 20, 1 and 7 (decomp 82140000.c, the function before
// 0x82147098's group: DAT_82912550..5C). Saint-Lo's glow has exactly those: its blur taps are 0.95 texels a pass apart
// and its strength constant is 0.2. The Forest's are 0 and 0.188, St-Bert's 0.329 and 0.235 (rn45a), so a level
// changes them. Not looked for in cod3mp yet.
#if defined(COD3_MP)
constexpr uint32_t kGlowSettings = 0, kGlowRenderSettings = 0, kGlowSceneSettings = 0, kGlowTableState = 0;
#else
constexpr uint32_t kGlowSettings = 0x82912550;
constexpr uint32_t kGlowRenderSettings = 0x82A2ABD8, kGlowSceneSettings = 0x825CDA98, kGlowTableState = 0x825CDB30;
#endif
int g_glow_left = 0;  // (the GPU thread only)
int g_glow_traces = 0;
uint64_t g_glow_frame = 0;

std::string GlowNumbers() {
  std::string text;
  char item[120];
  for (int f = 4; f < 6; ++f) {  // the stages TraceFetches leaves out
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    if ((w[0] & 3) != 2) continue;
    std::snprintf(item, sizeof item, " tf%d %08X/%u %ux%u", f, w[1] & 0x1FFFF000u, w[1] & 0x3F, (w[2] & 0x1FFF) + 1,
                  ((w[2] >> 13) & 0x1FFF) + 1);
    text += item;
  }
  text += "; pixel";
  for (int c : {0, 1, 2, 3, 4, 5, 255}) {
    std::snprintf(item, sizeof item, " c%d (%.6g %.6g %.6g %.6g)", c, TraceRegister(kPixelConstants + 4 * c),
                  TraceRegister(kPixelConstants + 4 * c + 1), TraceRegister(kPixelConstants + 4 * c + 2),
                  TraceRegister(kPixelConstants + 4 * c + 3));
    text += item;
  }
  text += "; vertex";
  for (int c : {0, 1}) {
    std::snprintf(item, sizeof item, " c%d (%.6g %.6g %.6g %.6g)", c, TraceRegister(0x4000 + 4 * c),
                  TraceRegister(0x4000 + 4 * c + 1), TraceRegister(0x4000 + 4 * c + 2),
                  TraceRegister(0x4000 + 4 * c + 3));
    text += item;
  }
  // rn45b: the blend's constant color (RB_BLEND_RED..ALPHA; the glow is added times the constant alpha, blend
  // 010E010E) and the game's own numbers around kGlowSettings, to see which of them make the draws' numbers
  std::snprintf(item, sizeof item, "; blend constant (%.6g %.6g %.6g %.6g)", TraceRegister(0x2105),
                TraceRegister(0x2106), TraceRegister(0x2107), TraceRegister(0x2108));
  text += item;
  if (kGlowSettings) {
    auto* kernel = REX_KERNEL_STATE();
    uint8_t* base = kernel && kernel->memory() ? kernel->memory()->virtual_membase() : nullptr;
    if (base) {
      text += "; the game's numbers from 16 bytes before its glow settings:";
      for (uint32_t a = kGlowSettings - 0x10; a < kGlowSettings + 0x20; a += 4) {
        std::snprintf(item, sizeof item, " %.6g", g::ReadF32(base, a));
        text += item;
      }
    }
  }
  text += "; corners' words";
  uint8_t* physical = PhysicalBase();
  const uint32_t d0 = g_registers[kFetchConstants + 190], d1 = g_registers[kFetchConstants + 191];
  const uint32_t at = d0 & 0x1FFFFFFCu, words = (d1 >> 2) & 0xFFFFFFu;
  if (physical && (d0 & 3) == 3 && at && at < 0x20000000u - 4 * 44) {
    std::snprintf(item, sizeof item, " (%u in all)", words);
    text += item;
    for (uint32_t k = 0; k < words && k < 44; ++k) {
      uint32_t w;
      std::memcpy(&w, physical + at + 4 * k, 4);
      if ((d1 & 3) == 2) w = __builtin_bswap32(w);
      float v;
      std::memcpy(&v, &w, 4);
      std::snprintf(item, sizeof item, " %.6g", v);
      text += item;
    }
  } else {
    text += " -";
  }
  return text;
}

void LogGlowDraws(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  const int32_t first = REXCVAR_GET(cod3_debug_host_draws_trace_from);
  const uint64_t from = static_cast<uint64_t>(first > 0 ? first : 1800);
  static int hazes = 0;
  if (draw->pixel_shader == kDepthHazePixelShader && hazes < 6 && g_frames >= from) {
    ++hazes;
    REXLOG_INFO("cod3: host draws: rn45a depth haze draw (frame {}): {};{}", g_frames, TraceDrawLine(draw),
                GlowNumbers());
  }
  if (g_glow_left == 0 && g_glow_traces < 3 && draw->vertex_shader == kGlowVertexShader &&
      g_frames >= from + 600u * static_cast<uint64_t>(g_glow_traces)) {
    ++g_glow_traces;
    g_glow_frame = g_frames;
    g_glow_left = kGlowEvents;
  }
  if (g_glow_left <= 0) return;
  --g_glow_left;
  REXLOG_INFO("cod3: host draws: rn45a glow (frame {}, {} left): {};{}", g_glow_frame, g_glow_left,
              TraceDrawLine(draw), GlowNumbers());
  // rn45c: the numbers at 0x82912550 stay 0.95, 20, 1, 7 on every level (rn45b), so they are not what a level
  // changes. Beside the adding draw: the game's render settings that its scene end clamps each frame (decomp
  // 82420000.c FUN_824209f0: 0x82A2ABEC..F8, 0x825CDA9C..BC) and the sky bloom table's running values (82410000.c
  // FUN_82419588, 0x825CDB38..60), to see which of them are the taps' width and the strength.
  if (kGlowSettings && draw->pixel_shader == 0xB8709E700697B204ull) {
    auto* kernel = REX_KERNEL_STATE();
    uint8_t* base = kernel && kernel->memory() ? kernel->memory()->virtual_membase() : nullptr;
    if (base) {
      std::string text;
      char item[48];
      const std::pair<uint32_t, uint32_t> blocks[3] = {{kGlowRenderSettings, kGlowRenderSettings + 0x28},
                                                       {kGlowSceneSettings, kGlowSceneSettings + 0x2C},
                                                       {kGlowTableState, kGlowTableState + 0x34}};
      for (const auto& [from, to] : blocks) {
        std::snprintf(item, sizeof item, " | from %08X:", from);
        text += item;
        for (uint32_t a = from; a < to; a += 4) {
          std::snprintf(item, sizeof item, " %.6g", g::ReadF32(base, a));
          text += item;
        }
      }
      REXLOG_INFO("cod3: host draws: rn45a glow settings (frame {}):{}", g_glow_frame, text);
    }
  }
}

// [rexglue-native stlo 2026-11-17] patch17 (debug, host draws; cod3_debug_ngl_side_raster_census): main 10:14's third item. patch16
// moved the native mesh draws half a game pixel right and down: the game's world draws rasterize by Direct3D 9's pixel
// centers (PA_SU_VTX_CNTL 0x2302 bit 0 = 0, PA_CL_VTE_CNTL 0x43F, viewport x 640 + 640, y -360 + 360); the 2D quads
// were left as they were, and the HUD's corner still lies -0.30 / -0.35 px off the game's on The Mace. Whether the
// game's HUD draws take the same rule: from the first draw of frame cod3_debug_ngl_side_watch_from + 10 on, for
// kRasterCensusDraws draws (a few frames), each kind of draw (its shaders, PA_SU_VTX_CNTL, PA_CL_VTE_CNTL, the viewport's
// x and y, PA_SC_WINDOW_OFFSET, the target's surface and color info) is counted, with the resolves before its first
// draw, and its first draw's textures and vertex constants c0-c7 (a 2D draw's screen transform); logged once, in the
// order first seen (at most 160 kinds). The GPU thread only.
constexpr uint64_t kRasterCensusDraws = 12000;
struct RasterKind {
  uint32_t seen = 0, draws = 0;
  uint64_t first = 0, resolves = 0;
  std::string first_draw;
};
std::map<std::string, RasterKind> g_raster_kinds;
uint64_t g_raster_start = 0, g_raster_frame = 0, g_raster_resolves = 0;
bool g_raster_done = false;

void RasterCensus(const RexHostDraw* draw) {
  if (g_raster_done || g_register_count < kFetchConstants + 32 * 6 || !REXCVAR_GET(cod3_debug_ngl_side_raster_census))
    return;
  if (!g_raster_start) {
    if (g_frames < kWatchFrom + 10) return;
    g_raster_start = g_draws;
    g_raster_frame = g_frames;
  }
  const uint64_t at = g_draws - g_raster_start;
  if (at >= kRasterCensusDraws) {
    std::vector<std::pair<uint32_t, const std::string*>> order;
    for (const auto& [key, kind] : g_raster_kinds) order.emplace_back(kind.seen, &key);
    std::sort(order.begin(), order.end());
    uint32_t shown = 0;
    for (const auto& [seen, key] : order) {
      if (shown++ >= 160) break;
      const RasterKind& kind = g_raster_kinds[*key];
      REXLOG_INFO("cod3: host draws: stlo raster kind {}: {} draws, the first at {} (after {} resolves): {};{}", seen,
                  kind.draws, kind.first, kind.resolves, *key, kind.first_draw);
    }
    REXLOG_INFO("cod3: host draws: stlo raster census from frame {}: {} kinds in {} draws, {} resolves", g_raster_frame,
                g_raster_kinds.size(), kRasterCensusDraws, g_raster_resolves);
    g_raster_kinds.clear();
    g_raster_done = true;
    return;
  }
  char key[400];
  std::snprintf(key, sizeof key,
                "vs %016llX ps %016llX; PA_SU_VTX_CNTL %08X (pixel center %u); PA_CL_VTE_CNTL %08X; viewport x %.6g + "
                "%.6g, y %.6g + %.6g; window offset %08X; surface %08X color %08X",
                static_cast<unsigned long long>(draw->vertex_shader),
                static_cast<unsigned long long>(draw->pixel_shader), g_registers[0x2302], g_registers[0x2302] & 1u,
                g_registers[0x2206], TraceRegister(0x210F), TraceRegister(0x2110), TraceRegister(0x2111),
                TraceRegister(0x2112), g_registers[0x2080], g_registers[0x2000], g_registers[0x2001]);
  RasterKind& kind = g_raster_kinds[key];
  if (!kind.draws) {
    kind.seen = static_cast<uint32_t>(g_raster_kinds.size());
    kind.first = at;
    kind.resolves = g_raster_resolves;
    std::string text = TraceFetches() + "; vertex";
    char item[96];
    for (int c = 0; c < 8; ++c) {
      const auto v = [c](int part) { return TraceRegister(static_cast<uint32_t>(0x4000 + 4 * c + part)); };
      std::snprintf(item, sizeof item, " c%d %.6g %.6g %.6g %.6g", c, v(0), v(1), v(2), v(3));
      text += item;
    }
    kind.first_draw = text;
  }
  ++kind.draws;
}

void Resolve(void*) {
  if (g_raster_start && !g_raster_done) ++g_raster_resolves;  // [rexglue-native stlo 2026-11-17] patch17 (debug)
  if (g_register_count < kFetchConstants + 32 * 6) return;
  if (g_glow_left > 0 && REXCVAR_GET(cod3_debug_ngl_side)) {  // rn45a
    --g_glow_left;
    REXLOG_INFO("cod3: host draws: rn45a glow (frame {}, {} left): resolve copy control {:08X} dest {:08X} pitch "
                "{:08X} info {:08X}; from {}",
                g_glow_frame, g_glow_left, g_registers[0x2318], g_registers[0x2319], g_registers[0x231A],
                g_registers[0x231B], TraceTarget());
  }
  const bool keeping = REXCVAR_GET(cod3_debug_ngl_side) && TraceKeeping();  // rn44a
  if (!keeping && g_trace_left <= 0) return;
  char text[260];
  std::snprintf(text, sizeof text, "resolve copy control %08X dest %08X pitch %08X info %08X; from %s",
                g_registers[0x2318], g_registers[0x2319], g_registers[0x231A], g_registers[0x231B],
                TraceTarget().c_str());
  if (keeping) TraceKeep(text);
  if (g_trace_left <= 0) return;
  --g_trace_left;
  REXLOG_INFO("cod3: host draws: rn42i trace (frame {}, {} left): {}", g_trace_frame, g_trace_left, text);
}

// [rexglue-native] 2026-11-10 rn44s: the LIT effect shaders. rn44q's count shows the batcher's pixel shaders drawn into
// the effect layer with two more vertex shaders: 3976B444FEDFEA07 (with the plain pixel shader; 36 draws on one frame)
// and 227B088771A5A8EB (with the soft one). Read from their microcode (rn9/effect-vs.txt): the plain and the soft one's
// work, and a light added to the color: rgb = color x c16 + c24.xyz x c19.xyz x saturate(N . c18), with N = the
// corner's words 4-6 (x, y, z) through c20, c21, c22 (N = x c20 + y c21 + z c22, all four parts; the dot takes all
// four too). The native side knows the plain and the soft pair only, so this smoke comes out unlit (darker), or not at
// all if it isn't flushed where KeepEffectDraw listens. The first 40 such draws from frame 600, once per (shader,
// texture, c18.x, c19.x, c24.x): where it goes, the constants and the first corner (place, color, words 4-6). Debug
// only, host draws.
constexpr uint64_t kEffectLitVertexShader = 0x3976B444FEDFEA07ull;
constexpr uint64_t kEffectLitSoftVertexShader = 0x227B088771A5A8EBull;
void LogLitEffectDraws(const RexHostDraw* draw) {
  if ((draw->vertex_shader != kEffectLitVertexShader && draw->vertex_shader != kEffectLitSoftVertexShader) ||
      g_register_count < kFetchConstants + 32 * 6 || g_frames < 600 || !REXCVAR_GET(cod3_debug_ngl_side))
    return;
  static uint32_t draws = 0;  // (the GPU thread only)
  static int logged = 0;
  static std::vector<uint64_t> seen;
  ++draws;
  if (logged >= 40) return;
  const uint32_t tf0 = g_registers[kFetchConstants + 1] & 0x1FFFF000u;
  const auto bits = [](int c) { return uint64_t{g_registers[0x4000 + 4 * c]}; };
  const uint64_t key = (uint64_t{tf0} << 32) ^ (bits(18) * 3u) ^ (bits(19) * 5u) ^ (bits(24) * 7u) ^
                       (draw->vertex_shader == kEffectLitSoftVertexShader ? 1u : 0u);
  if (std::find(seen.begin(), seen.end(), key) != seen.end()) return;
  seen.push_back(key);
  ++logged;
  // the first corner, as LogEffectFlushes reads it: place, color and words 4-6
  char corner[200] = " -";
  uint8_t* physical = PhysicalBase();
  const uint32_t d0 = g_registers[kFetchConstants + 190], d1 = g_registers[kFetchConstants + 191];
  if (physical && (d0 & 3) == 3 && draw->indexed && draw->index_format == 0 && draw->index_guest_address &&
      draw->index_guest_address < 0x20000000u) {
    const uint8_t* index = physical + draw->index_guest_address;
    const uint32_t first =
        draw->index_endian ? (uint32_t{index[0]} << 8 | index[1]) : (uint32_t{index[1]} << 8 | index[0]);
    const uint32_t at = (d0 & 0x1FFFFFFCu) + 48 * first;
    if (uint64_t{12} * (first + 1) <= ((d1 >> 2) & 0xFFFFFFu) && at < 0x20000000u) {
      auto word = [&](uint32_t from) {
        uint32_t w;
        std::memcpy(&w, physical + from, 4);
        return (d1 & 3) == 2 ? __builtin_bswap32(w) : w;
      };
      float p[7];
      for (int k = 0; k < 7; ++k) {
        const uint32_t w = word(at + 4 * (k < 3 ? k : k + 1));
        std::memcpy(&p[k], &w, 4);
      }
      std::snprintf(corner, sizeof corner, " index %u: (%.1f %.1f %.1f) color %08X words 4-6 (%.4g %.4g %.4g)", first,
                    p[0], p[1], p[2], word(at + 12), p[3], p[4], p[5]);
    }
  }
  std::string constants;
  for (int c : {14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 255}) {
    char item[96];
    std::snprintf(item, sizeof item, " c%d (%.5g %.5g %.5g %.5g)", c, VertexConstant(c, 0), VertexConstant(c, 1),
                  VertexConstant(c, 2), VertexConstant(c, 3));
    constants += item;
  }
  REXLOG_INFO("cod3: host draws: rn44s lit effect draw (frame {}, its {}th): vs {:016X} ps {:016X} count {};{}; {};{}; "
              "first corner{}",
              g_frames, draws, draw->vertex_shader, draw->pixel_shader, draw->index_count, TraceFetches(),
              TraceTarget(), constants, corner);
}

// [rexglue-native] 2026-11-10 rn46a: the game's draws of the trees' branches and fronds, found by their maps (kept by
// the native side in g_tree_maps): once per (shaders, map), up to kTreeDrawsLogged from frame 1500, with the fetch
// slot the map is in, the first four textures, the target and blend, the pixel constants c16-c24 and c252-c255 and
// the vertex constants c16-c95 and c252-c255. The frond pixel shader is F38DD169E44123DB (the leaf map x (the vertex
// shader's light x c16 x the self-shadow map + c17), cut out below c18); the branches' pair isn't known yet. Debug
// only, host draws.
constexpr int kTreeDrawsLogged = 16;
void LogTreeDraws(const RexHostDraw* draw) {
  if (g_register_count < kFetchConstants + 32 * 6 || g_frames < 1500 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  static int logged = 0;  // (the GPU thread only)
  static std::vector<std::pair<uint64_t, uint64_t>> seen;
  if (logged >= kTreeDrawsLogged) return;
  const uint32_t count = g_tree_map_count.load(std::memory_order_acquire);
  if (!count) return;
  int in_slot = -1;
  uint32_t map = 0;
  for (int slot = 0; slot < 8 && in_slot < 0; ++slot) {
    const uint32_t at = g_registers[kFetchConstants + 6 * slot + 1] & 0x1FFFF000u;
    if (!at) continue;
    for (uint32_t i = 0; i < count; ++i) {
      if (g_tree_maps[i].load(std::memory_order_relaxed) == at) {
        in_slot = slot;
        map = at;
        break;
      }
    }
  }
  if (in_slot < 0) return;
  const std::pair<uint64_t, uint64_t> pair{draw->vertex_shader, draw->pixel_shader ^ map};
  if (std::find(seen.begin(), seen.end(), pair) != seen.end()) return;
  seen.push_back(pair);
  ++logged;
  std::string vertex, pixel;
  char item[112];
  for (int c = 16; c <= 255; c = c == 24 ? 252 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    pixel += item;
  }
  for (int c = 16; c <= 255; c = c == 95 ? 252 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + 0x4000 + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    vertex += item;
  }
  REXLOG_INFO("cod3: host draws: rn46a tree draw: vs {:016X} ps {:016X} (draw {}, frame {}): map {:08X} in tf{};{}; "
              "{}; pixel{}; vertex{}", draw->vertex_shader, draw->pixel_shader, g_draws, g_frames, map, in_slot,
              TraceFetches(), TraceTarget(), pixel, vertex);
}

// [rexglue-native-guns] 2026-11-11 rn49a (debug only: cod3_debug_ngl_side with the host draws): the game's own sampler
// fields and its gun shaders, read from the GPU's registers at its draws. (1) Each new combination of a bound
// texture's filter fields (fetch constant dword 3 from bit 13: exponent, mag/min/mip filter, anisotropy, arbitrary
// filter; dword 4 but its mip levels: the aniso walks, LOD bias, gradient exponents; dword 5's tri-clamp, anisotropy
// bias and dimension; dword 0's clamp modes), with the pixel shader, slot, size, format and mip levels it came with
// (up to kSamplerKindsLogged), and every 1800 frames the draws counted for each (up to 4 times). (2) Each new pixel
// shader drawn with a cube texture bound (up to kCubeShadersLogged): its pixel constants c16-c40 and c248-c255 (the
// literals) and its fetch constants' six words.
constexpr int kSamplerKindsLogged = 96;  // [rexglue-native-guns]
constexpr int kCubeShadersLogged = 48;   // [rexglue-native-guns]
std::string SamplerFields(const uint32_t* w) {  // [rexglue-native-guns] rn49a
  static const char* kFilter[4] = {"point", "linear", "basemap", "fetch"};
  const uint32_t d3 = w[3], d4 = w[4], d5 = w[5];
  const int exp_adjust = static_cast<int>((d3 >> 13) & 0x3F), lod_bias = static_cast<int>((d4 >> 12) & 0x3FF);
  char text[256];
  std::snprintf(text, sizeof text,
                "mag %s min %s mip %s aniso %u arb %u exp %d | mips %u-%u bias %.3f grad %d/%d walk %u%u | tri %u "
                "abias %u dim %u packed %u | clamp %u/%u/%u border %u",
                kFilter[(d3 >> 19) & 3], kFilter[(d3 >> 21) & 3], kFilter[(d3 >> 23) & 3], (d3 >> 25) & 7,
                (d3 >> 28) & 7, exp_adjust >= 32 ? exp_adjust - 64 : exp_adjust, (d4 >> 2) & 0xF, (d4 >> 6) & 0xF,
                (lod_bias >= 512 ? lod_bias - 1024 : lod_bias) / 32.0, static_cast<int>((d4 >> 22) & 0x1F),
                static_cast<int>((d4 >> 27) & 0x1F), (d4 >> 10) & 1, (d4 >> 11) & 1, (d5 >> 3) & 3, (d5 >> 5) & 0xF,
                (d5 >> 9) & 3, (d5 >> 11) & 1, (w[0] >> 10) & 7, (w[0] >> 13) & 7, (w[0] >> 16) & 7, d3 >> 31);
  return text;
}
void LogSamplerKinds(const RexHostDraw* draw) {  // [rexglue-native-guns] rn49a
  if (g_register_count < kFetchConstants + 32 * 6 || g_frames < 300 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  static int logged = 0, summaries = 0;  // (the GPU thread only)
  static uint64_t next_summary = 1800;
  static std::vector<std::pair<uint64_t, uint64_t>> kinds;  // (key, draws)
  for (int slot = 0; slot < 16; ++slot) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * slot;
    if ((w[0] & 3) != 2 || !(w[1] & 0x1FFFF000u)) continue;
    const uint64_t key = (static_cast<uint64_t>(w[3] >> 13) << 40) ^ (static_cast<uint64_t>(w[4] & ~0x3FCu) << 8) ^
                         (w[5] & 0x7F8u) ^ (static_cast<uint64_t>((w[0] >> 10) & 0x1FF) << 31);
    auto it = std::find_if(kinds.begin(), kinds.end(), [key](const auto& k) { return k.first == key; });
    if (it != kinds.end()) {
      ++it->second;
      continue;
    }
    if (kinds.size() >= 512) continue;
    kinds.emplace_back(key, 1);
    if (logged >= kSamplerKindsLogged) continue;
    ++logged;
    REXLOG_INFO("cod3: host draws: rn49a sampler kind {} (frame {}): ps {:016X} tf{} {:08X}/{} {}x{}: {}; words {:08X} "
                "{:08X} {:08X} {:08X} {:08X} {:08X}",
                kinds.size() - 1, g_frames, draw->pixel_shader, slot, w[1] & 0x1FFFF000u, w[1] & 0x3F,
                (w[2] & 0x1FFF) + 1, ((w[2] >> 13) & 0x1FFF) + 1, SamplerFields(w), w[0], w[1], w[2], w[3], w[4],
                w[5]);
  }
  if (g_frames >= next_summary && summaries < 4) {
    next_summary = g_frames + 1800;
    ++summaries;
    std::string text;
    char item[48];
    for (size_t k = 0; k < kinds.size() && k < 96; ++k) {
      std::snprintf(item, sizeof item, " %zu:%llu", k, static_cast<unsigned long long>(kinds[k].second));
      text += item;
    }
    REXLOG_INFO("cod3: host draws: rn49a sampler kinds by bound textures drawn (frame {}, {} kinds):{}", g_frames,
                kinds.size(), text);
  }
}
void LogCubeShaders(const RexHostDraw* draw) {  // [rexglue-native-guns] rn49a
  if (g_register_count < kFetchConstants + 32 * 6 || g_frames < 300 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  static int logged = 0;  // (the GPU thread only)
  static std::vector<uint64_t> seen;
  if (logged >= kCubeShadersLogged) return;
  bool cube = false;
  for (int slot = 0; slot < 16 && !cube; ++slot) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * slot;
    cube = (w[0] & 3) == 2 && ((w[5] >> 9) & 3) == 3;
  }
  if (!cube || std::find(seen.begin(), seen.end(), draw->pixel_shader) != seen.end()) return;
  seen.push_back(draw->pixel_shader);
  ++logged;
  std::string pixel, fetches;
  char item[112];
  for (int c = 16; c <= 255; c = c == 40 ? 248 : c + 1) {
    float v[4];
    std::memcpy(v, g_registers + kPixelConstants + 4 * c, sizeof v);
    std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", c, v[0], v[1], v[2], v[3]);
    pixel += item;
  }
  for (int f = 0; f < 8; ++f) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * f;
    if ((w[0] & 3) != 2) continue;
    std::snprintf(item, sizeof item, " tf%d %08X %08X %08X %08X %08X %08X", f, w[0], w[1], w[2], w[3], w[4], w[5]);
    fetches += item;
  }
  float key[3];
  for (int i = 0; i < 3; ++i) std::memcpy(&key[i], g_registers + 0x4000 + 4 * i + 3, sizeof key[i]);
  REXLOG_INFO("cod3: host draws: rn49a cube shader {} vs {:016X} ps {:016X} (draw {}, frame {}): key {:.4g} {:.4g} "
              "{:.4g}; pixel{}; fetch{}",
              logged, draw->vertex_shader, draw->pixel_shader, g_draws, g_frames, key[0], key[1], key[2], pixel,
              fetches);
}

// [acct2-bro] 2026-11-12 rn55a (debug only: cod3_debug_host_draws with cod3_debug_ngl_side_texture_census): the
// game's draws by kind, counted the way Call of Duty 2's native renderer counts its own (recomp_cod2's
// native_side.cpp, its "kinds"; the owner, 11-12 15:11: "perhaps check how cod2's native renderer does things for
// help?"). There a draw's textures are read from the slots the game bound them to, and what a slot means comes from
// the game's shader; here the native side gives a material's textures their roles by their samplers' names, which
// is how textures went missing. A kind is a pair of the game's shaders. In the frames 1800-1801, 2400-2401, ... (up
// to kKindWindows times) every draw that writes color is counted by its kind with its triangles, and for each of
// the 16 texture slots the textures the game had bound there at the draw: how many different ones, their addresses
// (the first kKindBases) and the first one's format, size and sampler fields. After each pair of frames the kinds
// are logged, most triangles first (lines "rn55a kind"): what each of the game's pixel shaders had in its slots and
// how much of the frame it draws. A slot can still hold a texture an earlier draw left there, so only the slots the
// pixel shader fetches from are listed (ShaderTextureSlots, from its microcode as the backend hands it over), the
// others only counted. The census lines (rn54a, "at") name the same textures by the same addresses. The first
// kKindsWithConstants kinds also get a line with their first draw's pixel constants (lines "rn55a kind N
// constants"), the numbers the game set for the shader, to read its listing with.
constexpr int kKindWindows = 5;    // pairs of frames counted in a run
constexpr int kKindsShown = 90;    // kinds logged for each pair
constexpr uint32_t kKindBases = 4;  // different textures of a slot named by their addresses
constexpr int kKindConstants = 17;  // pixel constants kept for a kind: c16-c28, then c252-c255
constexpr int kKindsWithConstants = 24;  // kinds whose constants are logged for each pair
// The pixel constant a kind's kept number k is: c16-c28 (a material's own numbers and its lights), c252-c255 (the
// shader's own literals sit at the top).
constexpr int KindConstant(int k) { return k < 13 ? 16 + k : 252 + (k - 13); }
struct KindSlot {
  uint32_t first[6] = {};           // the first texture's fetch constant
  uint32_t bases[kKindBases] = {};  // the first different textures' addresses
  uint32_t different = 0;           // how many different textures (counted up to kKindBases)
  uint32_t draws = 0;               // draws with a texture in this slot
};
struct KindCount {
  uint32_t draws = 0;
  uint64_t triangles = 0;
  uint32_t primitive = 0, blend = 0, target = 0;  // the first draw's
  float constants[kKindConstants][4] = {};        // the first draw's pixel constants c16-c28 and c252-c255
  KindSlot slots[16];
};
std::map<std::pair<uint64_t, uint64_t>, KindCount> g_kinds;  // by vertex and pixel shader (the GPU thread only)
std::unordered_map<uint64_t, uint32_t> g_pixel_slots;        // a pixel shader's texture slots, bit s for tf s
uint64_t g_kinds_frame = 0;                                   // the first frame of the pair being counted
int g_kind_windows = 0;

// A draw's triangles by its primitive type (xenos::PrimitiveType: 4 a triangle list, 5 a fan, 6 a strip, 8 a
// rectangle list of three corners a rectangle, 13 a quad list); points and lines count none.
uint64_t KindTriangles(const RexHostDraw* draw) {
  const uint64_t n = draw->index_count;
  switch (draw->primitive_type) {
    case 4: return n / 3;
    case 5:
    case 6: return n > 2 ? n - 2 : 0;
    case 8: return n / 3 * 2;
    case 13: return n / 4 * 2;
    default: return 0;
  }
}

// The texture slots a shader's microcode fetches from (bit s: tf s), read the way the project's own decoder reads
// it (engine/crates/xenos_ucode, cf.rs and fetch.rs). The control flow instructions come first, 48 bits each, two
// to three words, and end where the first exec's instructions start; an exec one names its instructions (three
// words each, counted from the microcode's start) and says with two bits each which are fetches; a fetch whose
// opcode is 1 is a texture fetch, its slot in bits 20-24 of its first word.
uint32_t ShaderTextureSlots(const uint32_t* ucode, uint32_t dword_count) {
  struct Exec {
    uint32_t address, count, sequence;
  };
  std::vector<Exec> execs;
  uint32_t bound = dword_count / 3;
  for (uint32_t pair = 0; pair < bound; ++pair) {
    const uint32_t* d = ucode + 3 * pair;
    const uint32_t cf[2][2] = {{d[0], d[1] & 0xFFFFu}, {(d[1] >> 16) | (d[2] << 16), d[2] >> 16}};
    for (const auto& c : cf) {
      const uint32_t opcode = (c[1] >> 12) & 15u;
      if (!((opcode >= 1 && opcode <= 6) || opcode == 13 || opcode == 14)) continue;  // not an exec
      const uint32_t address = c[0] & 0xFFFu;
      bound = std::min(bound, address);
      execs.push_back({address, (c[0] >> 12) & 7u, (c[0] >> 16) & 0xFFFu});
    }
  }
  uint32_t slots = 0;
  for (const Exec& e : execs) {
    for (uint32_t k = 0; k < e.count; ++k) {
      if (!((e.sequence >> (2 * k)) & 1u) || 3 * (e.address + k) + 2 >= dword_count) continue;  // not a fetch
      const uint32_t word = ucode[3 * (e.address + k)];
      if ((word & 0x1Fu) == 1) slots |= 1u << ((word >> 20) & 0x1Fu);
    }
  }
  return slots;
}

// The backend's call for each shader the game loads (the GPU thread): a pixel shader's texture slots are kept.
void Shader(void*, const RexHostShader* shader) {
  if (!shader || shader->type != REX_HOST_SHADER_PIXEL || !shader->ucode || shader->dword_count < 3) return;
  if (g_pixel_slots.size() < 20000)
    g_pixel_slots[shader->hash] = ShaderTextureSlots(shader->ucode, shader->dword_count);
}

void KindsLog() {
  std::vector<std::pair<const std::pair<uint64_t, uint64_t>*, const KindCount*>> order;
  uint64_t all = 0;
  for (const auto& [key, kind] : g_kinds) {
    order.emplace_back(&key, &kind);
    all += kind.triangles;
  }
  std::sort(order.begin(), order.end(),
            [](const auto& a, const auto& b) { return a.second->triangles > b.second->triangles; });
  REXLOG_INFO("cod3: host draws: rn55a kinds (frames {}-{}): {} kinds, {} triangles in the draws that write color",
              g_kinds_frame, g_kinds_frame + 1, g_kinds.size(), all);
  static const char* kFilter[4] = {"point", "linear", "basemap", "fetch"};
  int shown = 0;
  for (const auto& [key, kind] : order) {
    if (shown >= kKindsShown) break;
    std::string slots;
    char item[320];
    const auto read = g_pixel_slots.find(key->second);  // which slots the pixel shader fetches from, when known
    uint32_t not_read = 0;                               // slots holding a texture the shader doesn't read
    for (int s = 0; s < 16; ++s) {
      const KindSlot& slot = kind->slots[s];
      if (read != g_pixel_slots.end() && !((read->second >> s) & 1u)) {
        if (slot.draws) ++not_read;
        continue;
      }
      if (!slot.draws) {
        if (read != g_pixel_slots.end()) {
          std::snprintf(item, sizeof item, " | tf%d: read, nothing bound", s);
          slots += item;
        }
        continue;
      }
      const uint32_t* w = slot.first;
      std::snprintf(item, sizeof item, " | tf%d: %u draws, %u%s textures, %ux%u format %u%s, clamp %u/%u mag %s min %s "
                    "mip %s aniso %u, at", s, slot.draws, slot.different, slot.different >= kKindBases ? "+" : "",
                    (w[2] & 0x1FFF) + 1, ((w[2] >> 13) & 0x1FFF) + 1, w[1] & 0x3F,
                    ((w[5] >> 9) & 3) == 3 ? " cube" : "", (w[0] >> 10) & 7, (w[0] >> 13) & 7,
                    kFilter[(w[3] >> 19) & 3], kFilter[(w[3] >> 21) & 3], kFilter[(w[3] >> 23) & 3], (w[3] >> 25) & 7);
      slots += item;
      for (uint32_t b = 0; b < slot.different && b < kKindBases; ++b) {
        std::snprintf(item, sizeof item, " %08X", slot.bases[b]);
        slots += item;
      }
    }
    REXLOG_INFO("cod3: host draws: rn55a kind {} (frames {}-{}): vs {:016X} ps {:016X}: {} draws, {} triangles "
                "({:.2f} % of them), primitive {}, blend {:08X}, target {:08X}, {}, {} more slots bound and not "
                "read{}", shown, g_kinds_frame, g_kinds_frame + 1, key->first, key->second, kind->draws,
                kind->triangles,
                all ? 100.0 * static_cast<double>(kind->triangles) / static_cast<double>(all) : 0.0, kind->primitive,
                kind->blend, kind->target,
                read != g_pixel_slots.end() ? "the slots its shader reads" : "its shader's slots not known: all bound",
                not_read, slots.empty() ? " | no textures" : slots);
    if (shown < kKindsWithConstants) {  // its numbers as the game set them, for reading its shader's listing
      std::string constants;
      for (int c = 0; c < kKindConstants; ++c) {
        const float* v = kind->constants[c];
        std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", KindConstant(c), v[0], v[1], v[2], v[3]);
        constants += item;
      }
      REXLOG_INFO("cod3: host draws: rn55a kind {} constants (frames {}-{}): ps {:016X}:{}", shown, g_kinds_frame,
                  g_kinds_frame + 1, key->second, constants);
    }
    ++shown;
  }
  g_kinds.clear();
}

void CountKinds(const RexHostDraw* draw) {
  if (!REXCVAR_GET(cod3_debug_ngl_side_texture_census) || g_register_count < kFetchConstants + 32 * 6) return;
  const uint64_t frame = g_frames;
  const bool counted = frame >= 1800 && frame % 600 < 2 && g_kind_windows < kKindWindows;
  if (!counted) {
    if (!g_kinds.empty()) {  // the pair of frames is over
      KindsLog();
      ++g_kind_windows;
    }
    return;
  }
  if (!(g_registers[kColorMask] & 0xF)) return;  // depth alone (the shadow maps, the depth before the color)
  if (g_kinds.empty()) g_kinds_frame = frame - frame % 600;
  if (g_kinds.size() >= 2000) return;
  KindCount& kind = g_kinds[{draw->vertex_shader, draw->pixel_shader}];
  if (!kind.draws) {
    kind.primitive = draw->primitive_type;
    kind.blend = g_registers[kBlend0];
    kind.target = (g_registers[kColorInfo] & 0x03FF0000u) | (g_registers[kModeControl] & 7u);
    for (int c = 0; c < kKindConstants; ++c)
      std::memcpy(kind.constants[c], g_registers + kPixelConstants + 4 * KindConstant(c), sizeof kind.constants[c]);
  }
  ++kind.draws;
  kind.triangles += KindTriangles(draw);
  for (int s = 0; s < 16; ++s) {
    const uint32_t* w = g_registers + kFetchConstants + 6 * s;
    const uint32_t at = w[1] & 0x1FFFF000u;
    if ((w[0] & 3) != 2 || !at) continue;
    KindSlot& slot = kind.slots[s];
    if (!slot.draws) std::memcpy(slot.first, w, sizeof slot.first);
    ++slot.draws;
    bool known = false;
    for (uint32_t b = 0; b < slot.different && !known; ++b) known = slot.bases[b] == at;
    if (!known && slot.different < kKindBases) slot.bases[slot.different++] = at;
  }
}

// [acct2-bro] 2026-11-13 rn74a (debug, host draws): which of the game's draws use the alpha test or alpha to mask.
// RB_COLORCONTROL (0x2202): bits 0-2 the alpha function, bit 3 the alpha test, bit 4 alpha to mask, bits 24-31 the
// mask's four dither offsets (two bits each); RB_ALPHA_REF (0x210E) the test's float. The forest's grass is fuller
// natively than in the game's picture (t75's f47a, frame 4000: the game's shows the ground between thinner blades), and
// ngl_vk's grass pipeline writes the blades' fade into alpha with nothing reading it. Each new pair of pixel shader and
// state (bits 0-4 and the offsets) is logged once (the first 96) with its vertex shader, triangles, blend and the
// frame's count of draws with alpha to mask so far. The GPU thread only.
void LogAlphaStates(const RexHostDraw* draw) {
  const uint32_t control = g_registers[0x2202];
  if (!(control & 0x18u)) return;  // neither the alpha test nor alpha to mask
  static std::map<std::pair<uint64_t, uint32_t>, int> seen;
  static uint64_t masked = 0, tested = 0;
  if (control & 0x10u) ++masked;
  if (control & 0x08u) ++tested;
  const uint32_t state = control & 0xFF00001Fu;
  if (seen.size() >= 96 || !seen.emplace(std::make_pair(draw->pixel_shader, state), 1).second) return;
  float alpha_ref;
  std::memcpy(&alpha_ref, g_registers + 0x210E, sizeof alpha_ref);
  REXLOG_INFO("cod3: ngl side: rn74a alpha state {:016X} / {:016X}: colorcontrol {:08X} (function {}, test {}, to mask "
              "{}, offsets {} {} {} {}), alpha ref {:.4f}, blend {:08X}, {} triangles; draws so far with alpha to mask "
              "{}, with the test {} (draw {})",
              draw->vertex_shader, draw->pixel_shader, control, control & 7u, (control >> 3) & 1u, (control >> 4) & 1u,
              (control >> 24) & 3u, (control >> 26) & 3u, (control >> 28) & 3u, (control >> 30) & 3u, alpha_ref,
              g_registers[kBlend0], KindTriangles(draw), masked, tested, g_draws);
}

void Draw(void*, const RexHostDraw* draw) {
  ++g_draws;
  if (g_register_count > 0x2204 && ((g_registers[0x2204] >> 16) & 1)) {  // [rexglue-native thread2] D-P1 census
    ++g_clip_disabled_draws;
    if (g_registers[kColorMask] & 0xF) {
      ++g_clip_disabled_color;
      if (g_clip_color_pairs.size() < 4096) ++g_clip_color_pairs[{draw->vertex_shader, draw->pixel_shader}];
      static int said = 0;
      if (said < 8) {
        ++said;
        float z_port[2];
        std::memcpy(z_port, g_registers + 0x2113, sizeof z_port);
        REXLOG_INFO("cod3: host draws: thread2 clip disabled: draw {} frame {} vs {:016X} ps {:016X}, viewport z scale "
                    "{:.6g} offset {:.6g}",
                    g_draws, g_frames, draw->vertex_shader, draw->pixel_shader, z_port[0], z_port[1]);
      }
    }
  }
  LogAlphaStates(draw);  // [acct2-bro] 2026-11-13 rn74a (debug)
  primcensus::OnHostDraw(draw, g_registers, g_register_count);  // [rexglue-native thread2 helper tess] (debug)
  RasterCensus(draw);  // [rexglue-native stlo 2026-11-17] patch17 (debug)
  CountKinds(draw);  // [acct2-bro] 2026-11-12 rn55a
  TraceDraw(draw);  // [rexglue-native] rn42i
  LogLitEffectDraws(draw);  // [rexglue-native] rn44s
  LogGlowDraws(draw);       // [rexglue-native] rn45a
  LogWatched(draw);
  LogFabricTextureDraws(draw);  // rn28
  LogAfterWatched(draw);         // [rexglue-native] rn41k: before, so the watched draw itself isn't one of them
  LogWatchedTextureDraws(draw);  // [rexglue-native] rn35
  LogLeafDraws(draw);            // [rexglue-native] rn41t
  LogDepthOfFieldDraws(draw);    // [acct2-bro] 2026-11-13 rn64b
  LogTreeDraws(draw);            // [rexglue-native] rn46a
  LogSamplerKinds(draw);         // [rexglue-native-guns] 2026-11-11 rn49a
  LogCubeShaders(draw);          // [rexglue-native-guns] 2026-11-11 rn49a
  LogEffectHostDraws(draw);      // [rexglue-native] rn42d
  LogEffectFlushes(draw);        // [rexglue-native] rn42f (rn42e)
  CountEffectFrame(draw);        // [rexglue-native] rn42m
  Key key;
  key.vertex_shader = draw->vertex_shader;
  key.pixel_shader = draw->pixel_shader;
  key.target = (g_registers[kColorInfo] & 0x03FF0000u) | (g_registers[kModeControl] & 7u);
  if (!(g_registers[kColorMask] & 0xF)) key.target |= 1u << 31;
  key.blend = g_registers[kBlend0];
  ++g_counts[key];
  if ((g_draws & 255) == 0 && std::chrono::steady_clock::now() >= g_next_log) {
    g_next_log += std::chrono::seconds(10);
    Log();
  }
}

const RexHostRenderer* Table() {
  static const RexHostRenderer table = [] {
    RexHostRenderer t = {};
    t.struct_size = uint32_t(sizeof(t));
    t.abi_version = REX_HOST_RENDERER_ABI_VERSION;
    t.name = "cod3_debug_host_draws";
    t.start = Start;
    t.draw = Draw;
    t.shader = Shader;  // [acct2-bro] 2026-11-12 rn55a: each pixel shader's texture slots, for the kinds
    t.resolve = Resolve;  // [rexglue-native] rn42i (debug: only logs while a trace runs)
    return t;
  }();
  return &table;
}

}  // namespace host_draws
#endif

}  // namespace
}  // namespace cod3::ngl_side
