// ngl_side/33_model_light_keep_and_draw_hooks.inc: part 33 of 33 of ngl_side.cpp, 851 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {

// [rexglue-native flicker 2026-11-17] fl6: the game's side of cod3_debug_ngl_side_flash_probe: the block's two point
// lights at each draw whose pass refilled it (as KeepMovingLights reads them), gathered by game frame (g_frames as
// the game draws the picture of that frame); at the next frame, one fl6g line for each light that falls off
namespace flash6g {  // (outside the unnamed namespace that holds flash6)
struct GameLight {
  float light[8];
  std::unordered_set<uint32_t> first, second;  // the objects that took it in the block's first / second slot
  int draws = 0;
};
std::mutex g_game_mutex;
uint64_t g_game_frame = 0;
std::vector<GameLight> g_game_lights;
void FlushGame() {  // under g_game_mutex
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  for (const GameLight& g : g_game_lights) {
    if (!flash6::Falls(g.light) || g_game_frame < 1000 || !flash6::Take()) continue;
    REXLOG_INFO("cod3: ngl side: fl6g frame {}: the game's block held a light at {:.0f} {:.0f} {:.0f}, range {:.0f}, "
                "color {:.2f} {:.2f} {:.2f}: {} objects in its first slot, {} in its second, at {} draws",
                g_game_frame, g.light[0], g.light[1], g.light[2], 1.0f / g.light[3], g.light[4], g.light[5],
                g.light[6], g.first.size(), g.second.size(), g.draws);
  }
#endif
  g_game_lights.clear();
}
void NoteGame(uint8_t* base, uint32_t object) {
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 without ngl_vk: no fl6 probe
  if (!flash6::On()) return;
#else
  return;
#endif
  std::lock_guard<std::mutex> lock(g_game_mutex);
  const uint64_t now = g_frames;
  if (now != g_game_frame) {
    FlushGame();
    g_game_frame = now;
  }
  for (const uint32_t slot : {0x30u, 0x60u}) {
    float light[8] = {};
    for (uint32_t i = 0; i < 3; ++i) {
      light[i] = g::ReadF32(base, kModelLights + slot + 0x10 + 4 * i);
      light[4 + i] = g::ReadF32(base, kModelLights + slot + 4 * i);
    }
    light[3] = g::ReadF32(base, kModelLights + slot + 0x20);
    bool numbers = true;
    for (const float v : light) numbers = numbers && std::isfinite(v) && std::fabs(v) < 1.0e7f;
    if (!numbers || !(light[3] > 0.0f) || !(light[4] + light[5] + light[6] > 0.0f)) continue;
    GameLight* found = nullptr;
    for (GameLight& g : g_game_lights) {
      if (std::fabs(g.light[0] - light[0]) < 0.5f && std::fabs(g.light[1] - light[1]) < 0.5f &&
          std::fabs(g.light[2] - light[2]) < 0.5f && g.light[3] == light[3]) {
        found = &g;
        break;
      }
    }
    if (!found) {
      if (g_game_lights.size() >= 64) continue;
      g_game_lights.emplace_back();
      found = &g_game_lights.back();
    }
    std::memcpy(found->light, light, sizeof light);
    (slot == 0x30u ? found->first : found->second).insert(object);
    ++found->draws;
  }
}
}  // namespace flash6g

// side184: the light the game hands a lit model's draw (kModelLights, kModelLightRows), kept for its native draw
// [acct2-bro] 2026-11-13 rn81a: kept values copied with only the entries read (DrawnValue, their one reader, stops at
// count): the header, then count offsets and count values (a whole copy is 1 KB)
void CopyDrawnValues(DrawnValues& to, const DrawnValues& from) {
  to.frame = from.frame;
  to.block = from.block;
  std::memcpy(to.at, from.at, sizeof to.at);
  to.placed = from.placed;
  to.count = from.count;
  std::memcpy(to.offsets, from.offsets, from.count * sizeof from.offsets[0]);
  std::memcpy(to.values, from.values, from.count * sizeof from.values[0]);
}

// [acct2-bro] 2026-11-13 rn83a: what KeepModelLight did under g_model_light_mutex, as a function (the caller holds
// it): the model's light by its object (and by place), and when offsets were wanted its pass's values by object and
// block (and by place for the block). drawn's header and first count entries are set when wanted.
void StoreKept(const GameModelLight& light, uint32_t object, uint32_t block, bool by_place, bool wanted,
               const DrawnValues& drawn) {
  if (wanted) {
    const uint64_t key = DrawnValuesKey(object, block);
    // [acct2-bro] 2026-11-13 rn80a: trimmed at the list send (TrimKeptLights); here only past kKeptHardFactor times
    // the size, a last resort (was: the old ones dropped, else all, at the size, as the worker drew)
    const size_t values_hard = kKeptHardFactor * kMaxDrawnValues;
    if (g_drawn_values.size() >= values_hard && !g_drawn_values.count(key)) g_drawn_values.clear();
    if (drawn.count) CopyDrawnValues(g_drawn_values[key], drawn);  // rn81a (was a whole copy)
    if (t_store_steps) t_store_steps->Step(6);  // [acct2-bro] 2026-11-21 rn106: the values by object
    if (drawn.count && drawn.placed) {  // rn43c: and by where the model stood, for its block
      if (g_drawn_cells.size() >= kKeptHardFactor * kMaxDrawnCells) g_drawn_cells.clear();  // rn80a (was at the size)
      DrawnCell& cell = g_drawn_cells[DrawnCellKey(block, KeptLightCellOf(drawn.at[0]), KeptLightCellOf(drawn.at[1]),
                                                   KeptLightCellOf(drawn.at[2]))];
      int slot = 0;  // its own entry, else an empty one, else the oldest (as the lights' cells)
      for (int k = 0; k < kKeptLightsPerCell; ++k) {
        if (cell.objects[k] == object && cell.values[k].block == block) {
          slot = k;
          break;
        }
        if (!cell.objects[slot]) continue;
        if (!cell.objects[k] || cell.values[k].frame < cell.values[slot].frame) slot = k;
      }
      cell.objects[slot] = object;
      CopyDrawnValues(cell.values[slot], drawn);  // rn81a (was a whole copy)
    }
    if (t_store_steps) t_store_steps->Step(7);  // rn106: by place
  }
  // [acct2-bro] 2026-11-13 rn80a: rn42w's trim (the old ones dropped, and all only if that isn't enough) is at the list
  // send now (TrimKeptLights); here only past kKeptHardFactor times the size, a last resort
  if (g_model_lights.size() >= kKeptHardFactor * kMaxModelLights && !g_model_lights.count(object)) {
    g_model_lights.clear();
  }
  g_model_lights[object] = light;
  lightkey::KeepExact(light);  // [acct2-bro] 2026-11-28 tents1128 lk: the key's index (light.model: 0 when off)
  if (t_store_steps) t_store_steps->Step(8);  // rn106: the light by object
  if (!by_place || !light.placed) return;
  if (g_kept_light_cells.size() >= kKeptHardFactor * kMaxKeptLightCells) g_kept_light_cells.clear();  // rn80a
  KeptLightCell& cell = g_kept_light_cells[KeptLightCellKey(KeptLightCellOf(light.at[0]), KeptLightCellOf(light.at[1]),
                                                            KeptLightCellOf(light.at[2]))];
  int slot = 0;  // its own entry, else an empty one, else the oldest
  for (int k = 0; k < kKeptLightsPerCell; ++k) {
    if (cell.objects[k] == object) {
      slot = k;
      break;
    }
    if (!cell.objects[slot]) continue;
    if (!cell.objects[k] || cell.lights[k].frame < cell.lights[slot].frame) slot = k;
  }
  cell.objects[slot] = object;
  cell.lights[slot] = light;
  if (t_store_steps) t_store_steps->Step(9);  // rn106: by place
}

// [acct2-bro] 2026-11-13 rn83a: a keep filed for the next list send (cod3_native_deferred_keeps): the light, where it
// goes, drawn's header, and its count entries in the two lists beside (g_pending_offsets, g_pending_values). The game
// keeps 1,400 a frame on the island; the lists keep their room from frame to frame.
struct PendingKeep {
  GameModelLight light;
  uint32_t object = 0, block = 0;
  bool by_place = false, wanted = false;
  uint64_t frame = 0;  // drawn's header (set when wanted)
  float at[3] = {};
  bool placed = false;
  uint32_t first = 0, count = 0;  // its entries
};
constexpr size_t kMaxPendingKeeps = 32768;  // (dropped all at once past this: list sends that stopped coming)
std::mutex g_pending_mutex;  // the game's threads that keep, against the list send that takes them in
std::vector<PendingKeep> g_pending_keeps;
std::vector<uint32_t> g_pending_offsets;
std::vector<std::array<float, 4>> g_pending_values;

void DeferKeep(const GameModelLight& light, uint32_t object, uint32_t block, bool by_place, bool wanted,
               const DrawnValues& drawn) {
  std::lock_guard<std::mutex> lock(g_pending_mutex);
  if (g_pending_keeps.size() >= kMaxPendingKeeps) {
    g_pending_keeps.clear();
    g_pending_offsets.clear();
    g_pending_values.clear();
  }
  PendingKeep& p = g_pending_keeps.emplace_back();
  p.light = light;
  p.object = object;
  p.block = block;
  p.by_place = by_place;
  p.wanted = wanted;
  p.first = static_cast<uint32_t>(g_pending_offsets.size());
  if (!wanted) return;
  p.frame = drawn.frame;
  std::memcpy(p.at, drawn.at, sizeof p.at);
  p.placed = drawn.placed;
  p.count = drawn.count;
  for (uint32_t k = 0; k < drawn.count; ++k) {
    g_pending_offsets.push_back(drawn.offsets[k]);
    g_pending_values.push_back({drawn.values[k][0], drawn.values[k][1], drawn.values[k][2], drawn.values[k][3]});
  }
}

// rn83a: the filed keeps taken in, in the order filed, at the list send (OnListSend, right after WaitForWorker: the
// worker idle). The list send's alone (one thread), so its lists are its own and keep their room.
void ApplyPendingKeeps() {
  static std::vector<PendingKeep> keeps;
  static std::vector<uint32_t> offsets;
  static std::vector<std::array<float, 4>> values;
  {
    std::lock_guard<std::mutex> lock(g_pending_mutex);
    keeps.swap(g_pending_keeps);
    offsets.swap(g_pending_offsets);
    values.swap(g_pending_values);
  }
  if (keeps.empty()) return;
  const bool timed = REXCVAR_GET(cod3_debug_ngl_side_solid_laps);
  const auto from = std::chrono::steady_clock::now();
  thread_local DrawnValues drawn;
  {
    std::lock_guard<std::mutex> lock(g_model_light_mutex);  // (the worker is idle here: no wait on either side)
    for (const PendingKeep& p : keeps) {
      KeepSteps steps(t_keeps_taken);  // [acct2-bro] 2026-11-21 rn106 (debug)
      drawn.frame = p.frame;
      drawn.block = p.block;
      std::memcpy(drawn.at, p.at, sizeof drawn.at);
      drawn.placed = p.placed;
      drawn.count = std::min<uint32_t>(p.count, kDrawnOffsets);
      for (uint32_t k = 0; k < drawn.count && p.first + k < offsets.size(); ++k) {
        drawn.offsets[k] = offsets[p.first + k];
        std::memcpy(drawn.values[k], values[p.first + k].data(), sizeof drawn.values[k]);
      }
      steps.Step(5);  // rn106: copied
      t_store_steps = steps.on() ? &steps : nullptr;
      StoreKept(p.light, p.object, p.block, p.by_place, p.wanted, drawn);
      t_store_steps = nullptr;
    }
    if (timed) {  // rn106 (debug): the maps' sizes, for the laps' line
      g_drawn_blocks_size.store(g_drawn_offsets.size(), std::memory_order_relaxed);
      g_drawn_values_size.store(g_drawn_values.size(), std::memory_order_relaxed);
      g_model_lights_size.store(g_model_lights.size(), std::memory_order_relaxed);
    }
  }
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  if (timed) {
    const auto ns = std::chrono::steady_clock::now() - from;
    g_apply_keeps_ns.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(ns).count()),
                               std::memory_order_relaxed);
    g_applied_keeps.fetch_add(keeps.size(), std::memory_order_relaxed);
  }
#endif
  keeps.clear();
  offsets.clear();
  values.clear();
}

void KeepModelLight(uint8_t* base, uint32_t object) {
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  const HelperLap helper_lap(3);  // [acct2-bro] 2026-11-13 rn81b (debug)
#endif
  KeepSteps steps(t_keeps_made);  // [acct2-bro] 2026-11-21 rn106 (debug)
  GameModelLight light;
  bool any = false;
  for (uint32_t r = 0; r < 9; ++r) {
    for (uint32_t c = 0; c < 3; ++c) {
      const float v = g::ReadF32(base, kModelLightRows + 16 * r + 4 * c);
      if (!std::isfinite(v) || std::fabs(v) > 1000.0f) return;
      light.rows[r][c] = v;
      any = any || v != 0.0f;
    }
  }
  if (!any) return;
  bool point = true;
  for (uint32_t i = 0; i < 3; ++i) {  // the nearest point light: +0x30 its color, +0x40 its place, +0x50 1 / radius
    light.point[i] = g::ReadF32(base, kModelLights + 0x40 + 4 * i);
    light.point[4 + i] = g::ReadF32(base, kModelLights + 0x30 + 4 * i);
  }
  light.point[3] = g::ReadF32(base, kModelLights + 0x50);
  {  // rn42w: the main light (+0x00 its color, +0x10 its way), kept for cod3_debug_ngl_side_model_sun
    bool numbers = true;
    float way_length = 0.0f;
    for (uint32_t i = 0; i < 3; ++i) {
      light.main_color[i] = g::ReadF32(base, kModelLights + 4 * i);
      light.main_way[i] = g::ReadF32(base, kModelLights + 0x10 + 4 * i);
      numbers = numbers && std::isfinite(light.main_color[i]) && std::isfinite(light.main_way[i]) &&
                light.main_color[i] >= 0.0f && light.main_color[i] <= kSunColorMost;
      way_length += light.main_way[i] * light.main_way[i];
    }
    light.main = numbers && std::isfinite(way_length) && way_length > 1e-8f;
  }
#if defined(COD3_NGL_VK) && !defined(COD3_MP)
  // [rexglue-native] 2026-11-09 rn23: rn22 read the GPU's own constants at the soldiers' draws (LogWatched): a
  // LIGHT_COLOR1 of 3.75 and irradiance rows of 0.19 with direction terms, where the native side had a point light
  // of 10 with 1 / radius 0 (dropped) and rows of 0.29-0.37. To learn how the game turns these numbers into its
  // constants, the CPU side of the same draws: up to kPairedDraws lit draws from frame 1500 on, each with the world
  // matrix's translation from the vertex constants (c0.w c1.w c2.w, the key LogWatched prints too), the main light,
  // the point light as read here, and the red of the nine rows. Debug only (cod3_debug_ngl_side).
  // rn25: from frame 2900 (the near soldier of rn18-rn24's crops at 3000), and only lights not logged before (the
  // GPU side's lines are kept to new values the same way), so the soldiers' values show beside the view model's
  {
    constexpr int kPairedDraws = 40;
    static std::atomic<int> paired{0};
    static std::mutex seen_mutex;
    static std::vector<uint64_t> seen;
    const uint32_t device = g::ReadU32(base, kDevicePointer);
    bool fresh = false;
    // rn25b: only blocks with a lit nearest point light (rn25's 40 lines were all spent on frame 2900's unlit ones)
    const bool lit_point = g::ReadF32(base, kModelLights + 0x30) + g::ReadF32(base, kModelLights + 0x34) +
                               g::ReadF32(base, kModelLights + 0x38) > 0.0f;
    if (REXCVAR_GET(cod3_debug_ngl_side) && g_frames >= 2900 && lit_point &&
        paired.load(std::memory_order_relaxed) < kPairedDraws) {
      uint64_t signature = 1469598103934665603ull;
      for (uint32_t at = 0; at < 0x180; at += 4) {  // the block and the rows, rounded to 1/1000
        const float v = g::ReadF32(base, kModelLights + at);
        const double rounded = std::isfinite(v) ? std::round(std::clamp(double{v}, -1e9, 1e9) * 1000.0) : 0.0;
        signature = (signature ^ static_cast<uint64_t>(static_cast<int64_t>(rounded))) * 1099511628211ull;
      }
      std::lock_guard<std::mutex> lock(seen_mutex);
      fresh = std::find(seen.begin(), seen.end(), signature) == seen.end();
      if (fresh) seen.push_back(signature);
    }
    if (fresh && DeviceReadable(device) && paired.fetch_add(1, std::memory_order_relaxed) < kPairedDraws) {
      const uint32_t vc = device + kDeviceVertexConstants;
      std::string rows;
      char item[40];
      for (uint32_t r = 0; r < 9; ++r) {
        std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, kModelLightRows + 16 * r));
        rows += item;
      }
      REXLOG_INFO("cod3: ngl side: rn23 cpu draw of {:08X} (frame {}): key {:.4g} {:.4g} {:.4g}; main light {:.3f} "
                  "{:.3f} {:.3f}; point at {:.1f} {:.1f} {:.1f}, 1 / radius {:.6f}, color {:.3f} {:.3f} {:.3f} (w "
                  "{:.4g}); rows (red) xx yy zz xy yz zx x y z:{}",
                  object, g_frames, g::ReadF32(base, vc + 12), g::ReadF32(base, vc + 28), g::ReadF32(base, vc + 44),
                  g::ReadF32(base, kModelLights), g::ReadF32(base, kModelLights + 4),
                  g::ReadF32(base, kModelLights + 8), light.point[0], light.point[1], light.point[2], light.point[3],
                  light.point[4], light.point[5], light.point[6], g::ReadF32(base, kModelLights + 0x3C), rows);
    }
  }
#endif
  for (float v : light.point) point = point && std::isfinite(v);
  if (!point || !(light.point[3] > 0.0f) || !(light.point[4] + light.point[5] + light.point[6] > 0.0f)) {
    for (float& v : light.point) v = 0.0f;
  }
  light.frame = g_frames;
  static std::atomic<int> shown{0};
  if (shown.fetch_add(1, std::memory_order_relaxed) < 6) {
    std::string rows;
    char item[48];
    for (uint32_t r = 0; r < 9; ++r) {
      std::snprintf(item, sizeof item, " (%.3f %.3f %.3f)", light.rows[r][0], light.rows[r][1], light.rows[r][2]);
      rows += item;
    }
    REXLOG_INFO("cod3: ngl side: object {:08X}'s lit draw (frame {}): irradiance rows xx yy zz xy yz zx x y z:{}; "
                "nearest point light {:.1f} {:.1f} {:.1f}, 1 / radius {:.5f}, color {:.2f} {:.2f} {:.2f}",
                object, light.frame, rows, light.point[0], light.point[1], light.point[2], light.point[3],
                light.point[4], light.point[5], light.point[6]);
    // rn18: and what else the game hands that draw: the main light (kModelLights +0x00 its color, +0x10 its way) and
    // the pixel shader's constants the model shaders name LIGHT_COLOR1 (c17), position_Light0 (c27) and
    // __1_COD_SHADOW_PROJCOLOR_cmn (c28), as the device holds them at the draw (a check: is there a sun in The Mace?)
    std::string constants = " -";
#if defined(COD3_NGL_VK)  // (DeviceReadable)
    const uint32_t device = g::ReadU32(base, kDevicePointer);
    if (DeviceReadable(device)) {
      constants.clear();
      for (uint32_t c : {17u, 27u, 28u}) {
        const uint32_t at = device + kDevicePixelConstants + 16 * c;
        char constant[128];
        std::snprintf(constant, sizeof constant, " c%u (%g %g %g %g)", c, g::ReadF32(base, at),
                      g::ReadF32(base, at + 4), g::ReadF32(base, at + 8), g::ReadF32(base, at + 12));
        constants += constant;
      }
    }
#endif
    REXLOG_INFO("cod3: ngl side: object {:08X}'s lit draw: main light color {:.3f} {:.3f} {:.3f}, way {:.3f} {:.3f} "
                "{:.3f}; pixel{}",
                object, g::ReadF32(base, kModelLights), g::ReadF32(base, kModelLights + 4),
                g::ReadF32(base, kModelLights + 8), g::ReadF32(base, kModelLights + 0x10),
                g::ReadF32(base, kModelLights + 0x14), g::ReadF32(base, kModelLights + 0x18), constants);
  }
  steps.Step(0);  // [acct2-bro] 2026-11-21 rn106: the light's numbers
  // rn40j: where the model stands and its light set, for models drawn there whose own objects are made anew
  const bool by_place = REXCVAR_GET(cod3_debug_ngl_side_light_by_place);
  if (by_place) {
    light.placed = ObjectPlace(base, object, light.at);
    light.set = ObjectLightSet(base, object);
  }
  steps.Step(1);  // rn106: its place and light set
  light.object = object;
  // [acct2-bro] 2026-11-28 tents1128 lk: with cod3_native_light_key or its count, the model too (lightkey's key),
  // and its place even when the lights aren't kept by place
  if (REXCVAR_GET(cod3_native_light_key) || lightkey::Armed()) {
    light.model = lightkey::ModelOf(base, object);
    if (!light.placed) light.placed = ObjectPlace(base, object, light.at);
  }
  // rn43a: this pass's values as the game draws the object (cod3_debug_ngl_side_drawn_values), at the offsets the
  // native side reads from its block
  const uint32_t block = t_lit_values;
  // [acct2-bro] 2026-11-13 rn81a: the offsets wanted are found under the lock (DrawnValue notes them), the values
  // read from the block with it released, and what was read kept under it again (one hold of 1.3 to 2 microseconds
  // before, the worker's waits)
  DrawnOffsets wanted;
  {
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 without ngl_vk: rn78a's timed lock is in its block
    const ModelLightLock lock(2);  // [acct2-bro] 2026-11-13 rn78a (was a lock_guard)
#else
    std::lock_guard<std::mutex> lock(g_model_light_mutex);
#endif
    const auto noted = block && REXCVAR_GET(cod3_debug_ngl_side_drawn_values) ? g_drawn_offsets.find(block)
                                                                               : g_drawn_offsets.end();
    // rn43f: its block's own noted offsets first, then those noted for any block (a block not read yet: only those)
    if (block && REXCVAR_GET(cod3_debug_ngl_side_drawn_values)) {
      const bool own = noted != g_drawn_offsets.end();
      // rn43h: those of any block only while its own are new (or none yet)
      const bool settled = own && noted->second.count && g_frames > noted->second.since + kModelLightFrames;
      // the walk, as before rn106: each of any block's offsets looked for in the list so far
      const auto walk = [&](DrawnOffsets& list) {
        if (own) list = noted->second;
        for (uint32_t k = 0; !settled && k < g_drawn_offsets_any.count && list.count < kDrawnOffsets; ++k) {
          bool have = false;
          for (uint32_t j = 0; j < list.count; ++j) have = have || list.offsets[j] == g_drawn_offsets_any.offsets[k];
          if (!have) list.offsets[list.count++] = g_drawn_offsets_any.offsets[k];
        }
      };
      if (REXCVAR_GET(cod3_native_keep_offset_bits)) {
        // [acct2-bro] 2026-11-21 rn106: the same list in one pass. Any block's offsets differ from each other
        // (DrawnValue adds only a new one), so one of them is left out only when the block's own list has it.
        if (own) {
          wanted.count = noted->second.count;
          std::memcpy(wanted.offsets, noted->second.offsets, wanted.count * sizeof wanted.offsets[0]);
        }
        for (uint32_t k = 0; !settled && k < g_drawn_offsets_any.count && wanted.count < kDrawnOffsets; ++k) {
          const uint32_t offset = g_drawn_offsets_any.offsets[k];
          if (!own || !noted->second.Has(offset)) wanted.offsets[wanted.count++] = offset;
        }
        if (steps.check()) {  // rn106 (debug): the list as the walk makes it
          DrawnOffsets walked;
          walk(walked);
          if (walked.count != wanted.count ||
              std::memcmp(walked.offsets, wanted.offsets, wanted.count * sizeof wanted.offsets[0]) != 0) {
            g_keep_lists_differ.fetch_add(1, std::memory_order_relaxed);
          }
        }
      } else {
        walk(wanted);
      }
      if (REXCVAR_GET(cod3_debug_ngl_side_solid_laps)) {  // rn106 (debug): what the keeps read
        g_keep_noted.fetch_add(own ? 1 : 0, std::memory_order_relaxed);
        g_keep_settled.fetch_add(settled ? 1 : 0, std::memory_order_relaxed);
        g_keep_wanted.fetch_add(wanted.count, std::memory_order_relaxed);
      }
    }
  }
  steps.Step(2);  // rn106: the offsets wanted
  thread_local DrawnValues drawn;  // rn81a: the thread's scratch; only its header and the first count entries are set
  drawn.count = 0;
  if (wanted.count) {
    drawn.frame = g_frames;
    drawn.block = block;
    drawn.placed = light.placed;  // rn43c
    for (int i = 0; i < 3; ++i) drawn.at[i] = light.at[i];
    for (uint32_t k = 0; k < wanted.count; ++k) {
      const uint32_t from = block + wanted.offsets[k];
      if (!GrassReadable(from) || !GrassReadable(from + 12)) continue;
      drawn.offsets[drawn.count] = wanted.offsets[k];
      for (uint32_t i = 0; i < 4; ++i) drawn.values[drawn.count][i] = g::ReadF32(base, from + 4 * i);
      ++drawn.count;
    }
  }
  steps.Step(3);  // rn106: the values
  if (REXCVAR_GET(cod3_debug_ngl_side_solid_laps)) g_keep_read.fetch_add(drawn.count, std::memory_order_relaxed);
  // [acct2-bro] 2026-11-13 rn83a: filed for the next list send, or kept now (the second take of the lock, rn81a)
  if (REXCVAR_GET(cod3_native_deferred_keeps)) {
    DeferKeep(light, object, block, by_place, wanted.count != 0, drawn);
    steps.Step(4);  // rn106: filed
    return;
  }
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 without ngl_vk: rn78a's timed lock is in its block
  const ModelLightLock lock(2);  // rn81a: the second take, to keep them
#else
  std::lock_guard<std::mutex> lock(g_model_light_mutex);
#endif
  StoreKept(light, object, block, by_place, wanted.count != 0, drawn);
}

// side116c-d: the order of the front objects' passes and their draws, the first few times they come (side116c's one
// frame, the one before the third dump, had none: the front objects' places recur only on some frames)
// [rexglue-native thread2] 2026-12-01 fix A phase A2: the parity hook's check of the take's sun walk (ngl_census.cpp,
// the render job's thread), and the game's resets of the kept sun record (shadow setup and shutdown, the game's
// thread): the next take's walk starts from the record itself
void CheckPassSunBefore(uint32_t object, uint32_t state, uint32_t game_sun_before) {
  takepass::CheckSunBefore(object, state, game_sun_before);
}
void OnSunRecordReset() { takepass::OnSunRecordReset(); }

void OnPass(uint8_t* base, uint32_t object, uint32_t state) {
  t_lit_object = object;
  sun_drawn::t_state = state;  // [rexglue-native] 2026-11-23 rn117a v4: kept at the pass's first draw
  sun_drawn::t_pending = true;
  // rn43a: the value block this pass fills for its object (the shader state's +0x1C, as ReadPassBinding reads it)
  t_lit_values = 0;
  if (state && GrassReadable(state) && GrassReadable(state + 0x1C)) {
    const uint32_t values = g::ReadU32(base, state + 0x1C);
    if (GrassReadable(values)) t_lit_values = values;
  }
  {  // rn25c: the game's own test before it refills the light block (0x82142F20)
    const uint32_t scene = g::ReadU32(base, kCurrentScene);
    t_light_block_filled = Pointer(scene) && Readable(scene + 0x328) && g::ReadU32(base, scene + 0x328) != 0;
  }
  // [rexglue-native] 2026-11-10 rn40h: a watched helmet object's passes; rn40i: and the passes of objects near one
  if (REXCVAR_GET(cod3_debug_ngl_side) && g_watched_light_count.load(std::memory_order_relaxed) != 0) {
    float at[3] = {};
    const bool placed = Pointer(object) && Readable(object + 0x38);
    for (int i = 0; placed && i < 3; ++i) at[i] = g::ReadF32(base, object + 0x30 + 4 * i);
    uint32_t near_one = 0;
    const int watched = WatchedLightObject(object, placed ? at : nullptr, &near_one);
    static std::atomic<int> shown[2];  // (zero as statics)
    if (watched && shown[watched - 1].fetch_add(1, std::memory_order_relaxed) < 24) {
      char near_text[24] = "";
      if (watched == 2) std::snprintf(near_text, sizeof near_text, " (near %08X)", near_one);
      REXLOG_INFO("cod3: ngl side: rn40i pass of {} {:08X} (frame {}) at {:.1f} {:.1f} {:.1f}{}: the light block "
                  "refilled {}",
                  watched == 1 ? "watched object" : "an object near one,", object, g_frames, at[0], at[1], at[2],
                  near_text, t_light_block_filled ? 1 : 0);
    }
  }
  t_pass_object = 0;
  t_front_object = 0;
  if (!Watching()) return;
  std::lock_guard<std::mutex> lock(g_front_mutex);
  const bool front = g_front_objects.count(object) != 0;
  if (front) t_front_object = object;
  if (front && REXCVAR_GET(cod3_debug_ngl_side)) t_pass_object = object;
  static thread_local bool last_front = false;  // the pass before was a front object's (to see where they end)
  static std::atomic<int> shown{0};
  if ((front || last_front) && REXCVAR_GET(cod3_debug_ngl_side) &&
      shown.fetch_add(1, std::memory_order_relaxed) < 24) {
    REXLOG_INFO("cod3: ngl side: light order: pass of {:08X}{} (frame {})", object, front ? " (a front object)" : "",
                g_frames);
  }
  last_front = front;
}

bool WaitForRenderJobFirst() {
  // side224: only where it matters (native mode); the game waits for the same job right after anyway
  // rn42n: and for the compare pictures (cod3_debug_ngl_side), whose effects split between two lists the same way
  // (rn42m: 114 then 57, 237 then 19 flushes on frames in a row)
  // [acct2-bro] 2026-11-12 rn58a: and with cod3_native_drawn_list (the list before must be drawn by then)
  return (g_native.load(std::memory_order_relaxed) || REXCVAR_GET(cod3_debug_ngl_side)) &&
         (REXCVAR_GET(cod3_native_effects_whole_list) || REXCVAR_GET(cod3_native_drawn_list));
}

bool SkipGameDraw() {
  const bool skip = t_skip_game_draw;
  t_skip_game_draw = false;
  if (skip) return true;
  // side222: in native mode the game's draws are drawn by no one (cod3_native_skip_game_draws)
  return g_native.load(std::memory_order_relaxed) && REXCVAR_GET(cod3_native_skip_game_draws) &&
         !REXCVAR_GET(cod3_debug_host_draws);
}

void OnDraw(uint8_t* base, uint32_t call_site) {
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  g_game_draws_since_send.fetch_add(1, std::memory_order_relaxed);  // rn47h
#endif
  limits::AtDraw(base, call_site);  // [rexglue-native-limits] 2026-11-11: the particles a frame draws
#if defined(COD3_NGL_VK)  // [rexglue-native] 2026-11-23 rn117a v4: the sun of the state the pass filled, by its key
  if (sun_drawn::t_pending) {
    sun_drawn::t_pending = false;
    // fix A phase A2: with "game" nothing reads a kept sun (takepass), so none is kept
    if (t_lit_object && sun_drawn::t_state && REXCVAR_GET(cod3_debug_ngl_side_sun_as_drawn) && !ModelLightFromGame()) {
      sun_drawn::KeepAtDraw(base, t_lit_object, sun_drawn::t_state, g_frames);
    }
  }
#endif
  if (REXCVAR_GET(cod3_debug_ngl_side)) CountDrawSite(call_site);  // rn13
  {  // rn13: cod3_debug_skip_game_call_site
    const int32_t skip_site = REXCVAR_GET(cod3_debug_skip_game_call_site);
    if (skip_site != 0 && static_cast<uint32_t>(skip_site) == call_site) t_skip_game_draw = true;
  }
  if (REXCVAR_GET(cod3_debug_ngl_side) &&
      g_mesh_section_draws.load(std::memory_order_relaxed) >= kMeshSectionProbed) {
    CensusShader(base, call_site);
  }
  if (t_pass_object && REXCVAR_GET(cod3_debug_ngl_side)) {  // side91: a draw of the gun: what the GPU is handed
    static std::atomic<int> probed{0};
    const uint32_t device = g::ReadU32(base, kDevicePointer);
    if (DeviceReadable(device) && probed.fetch_add(1, std::memory_order_relaxed) < 3) {
      REXLOG_INFO("cod3: ngl side: gun draw (object {:08X}, from {:08X}): vertex constants:{}", t_pass_object,
                  call_site, ConstantsText(base, device + kDeviceVertexConstants, nullptr));
      REXLOG_INFO("cod3: ngl side: gun draw: object +40: {} / {}", Words(base, t_pass_object + 0x40, 8),
                  Words(base, t_pass_object + 0x60, 8));
    }
    t_pass_object = 0;
  }
  // [rexglue-native] 2026-11-11 rn48a: in cod3mp too (see the front scene's light in SolidDraws)
  // side116: the light a front object's lit draws are handed, for its native draw. side116b looked for them among the
  // mesh sections' draws and found none in a front pass; the gun's draws all return to the models' draw
  // (kModelDrawReturn), where the main light comes two ways (the sun's color 1.097 0.994 0.780 and 0.670 0.564 0.442,
  // both with the sun's far place as the way). side116c: every draw in a front pass is logged with its shaders, to tell
  // the lit draw from the rest; the last model draw's light is kept. side116d: each new pixel shader a front draw uses
  // (up to four) is saved as ngl-side-front<N> with its vertex shader (census_match.py RUN front SHOTS DUMP names
  // them), with the vertex constants it is handed (c18 the sun's way, c19 its color / 1.75 at the gun's first draw).
  const bool front_draw = t_front_object && Watching();
  if (front_draw && REXCVAR_GET(cod3_debug_ngl_side)) {
    static std::atomic<int> front_shown{0};
    static std::mutex saved_mutex;
    static std::vector<uint32_t> saved_pixel_shaders;
    const uint32_t device = g::ReadU32(base, kDevicePointer);
    const bool readable = DeviceReadable(device);
    const uint32_t vertex_shader = readable ? g::ReadU32(base, device + kDeviceVertexShader) : 0;
    const uint32_t pixel_shader = readable ? g::ReadU32(base, device + kDevicePixelShader) : 0;
    int save_as = -1;
    if (readable) {
      std::lock_guard<std::mutex> lock(saved_mutex);
      if (saved_pixel_shaders.size() < 4 &&
          std::find(saved_pixel_shaders.begin(), saved_pixel_shaders.end(), pixel_shader) ==
              saved_pixel_shaders.end()) {
        save_as = static_cast<int>(saved_pixel_shaders.size());
        saved_pixel_shaders.push_back(pixel_shader);
      }
    }
    if (save_as >= 0) {
      const std::string prefix = "ngl-side-front" + std::to_string(save_as);
      REXLOG_INFO("cod3: ngl side: {} (front object {:08X}, a draw from {:08X}): vertex constants:{}", prefix,
                  t_front_object, call_site, ConstantsText(base, device + kDeviceVertexConstants, nullptr));
      SaveShader(base, vertex_shader, 0x368, 0x1C, true, prefix);
      SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
    }
    if (readable && front_shown.fetch_add(1, std::memory_order_relaxed) < 60) {
      REXLOG_INFO("cod3: ngl side: light order: draw from {:08X} (front object {:08X}), shaders {:08X} / {:08X}, main "
                  "light color {:.3f} {:.3f} {:.3f} {:.3f} way {:.1f} {:.1f} {:.1f}, red in rows xx {:.3f} yy {:.3f} zz "
                  "{:.3f}",
                  call_site, t_front_object, g::ReadU32(base, device + kDeviceVertexShader),
                  g::ReadU32(base, device + kDevicePixelShader), g::ReadF32(base, kModelLights),
                  g::ReadF32(base, kModelLights + 4), g::ReadF32(base, kModelLights + 8),
                  g::ReadF32(base, kModelLights + 12), g::ReadF32(base, kModelLights + 0x10),
                  g::ReadF32(base, kModelLights + 0x14), g::ReadF32(base, kModelLights + 0x18),
                  g::ReadF32(base, kModelLightRows), g::ReadF32(base, kModelLightRows + 16),
                  g::ReadF32(base, kModelLightRows + 32));
    }
  }
  // fix A phase 1 (A2): with cod3_ngl_model_light "game" the front scene's light is made from its own list
  if (front_draw && call_site == kModelDrawReturn && !ModelLightFromGame()) {
    FrontLight light;
    bool numbers = true;
    for (uint32_t i = 0; i < 3; ++i) {
      light.color[i] = g::ReadF32(base, kModelLights + 4 * i);
      light.way[i] = g::ReadF32(base, kModelLights + 0x10 + 4 * i);
      light.ambient[i] = (g::ReadF32(base, kModelLightRows + 4 * i) + g::ReadF32(base, kModelLightRows + 16 + 4 * i) +
                          g::ReadF32(base, kModelLightRows + 32 + 4 * i)) / 3.0f;
      numbers = numbers && std::isfinite(light.color[i]) && std::isfinite(light.way[i]) &&
                std::isfinite(light.ambient[i]);
    }
    if (numbers) {
      static std::atomic<int> kept_shown{0};
      if (kept_shown.fetch_add(1, std::memory_order_relaxed) < 4) {
        REXLOG_INFO("cod3: ngl side: front object {:08X}'s draw light: color {:.3f} {:.3f} {:.3f}, way {:.3f} {:.3f} "
                    "{:.3f}, ambient {:.3f} {:.3f} {:.3f}", t_front_object, light.color[0], light.color[1],
                    light.color[2], light.way[0], light.way[1], light.way[2], light.ambient[0], light.ambient[1],
                    light.ambient[2]);
        // side134: the whole light the game hands it: the nine rows of its quadratic form in the normal (xx, yy, zz,
        // the cross terms, x, y, z; the arms' pixel shader CDBAC6026B525050 reads them as c18-c26, the sun as c27),
        // and the pixel constants the draw was given, to match the native ambient to the game's
        std::string rows;
        char item[64];
        for (uint32_t r = 0; r < 9; ++r) {
          std::snprintf(item, sizeof item, " [%.3f %.3f %.3f %.3f]", g::ReadF32(base, kModelLightRows + 16 * r),
                        g::ReadF32(base, kModelLightRows + 16 * r + 4), g::ReadF32(base, kModelLightRows + 16 * r + 8),
                        g::ReadF32(base, kModelLightRows + 16 * r + 12));
          rows += item;
        }
        const uint32_t device = g::ReadU32(base, kDevicePointer);
        REXLOG_INFO("cod3: ngl side: front object {:08X}'s light rows:{}; main light w {:.3f}; pixel constants:{}",
                    t_front_object, rows, g::ReadF32(base, kModelLights + 12),
                    DeviceReadable(device) ? ConstantsText(base, device + kDevicePixelConstants, nullptr)
                                           : std::string(" -"));
      }
      std::lock_guard<std::mutex> lock(g_front_mutex);
      if (g_front_lights.size() < 64 || g_front_lights.count(t_front_object)) g_front_lights[t_front_object] = light;
    }
  }
  // side184: every lit model's draws (the models' draw and the mesh sections'), for
  // cod3_debug_ngl_side_model_irradiance (side194: cod3mp's too)
  const bool lit_draw =
      call_site == kModelDrawReturn || (call_site >= kMeshSectionStart && call_site < kMeshSectionEnd);
  // [rexglue-native] 2026-11-10 rn40h: a watched helmet object's draws: from where, taken as lit or not, and the light
  // block's rows then (red xx yy zz)
  if (t_lit_object && REXCVAR_GET(cod3_debug_ngl_side) &&
      WatchedLightObject(t_lit_object, nullptr, nullptr) == 1) {
    static std::atomic<int> shown{0};
    if (shown.fetch_add(1, std::memory_order_relaxed) < 24) {
      REXLOG_INFO("cod3: ngl side: rn40h draw of watched object {:08X} from {:08X} (frame {}): a lit draw {}, the "
                  "light block refilled {}, its rows (red) xx {:.4f} yy {:.4f} zz {:.4f}",
                  t_lit_object, call_site, g_frames, lit_draw ? 1 : 0, t_light_block_filled ? 1 : 0,
                  g::ReadF32(base, kModelLightRows), g::ReadF32(base, kModelLightRows + 16),
                  g::ReadF32(base, kModelLightRows + 32));
    }
  }
  // rn47w: the block's point lights at every draw whose pass refilled it, a model's or the world's
  // fix A phase 1 (#25): not kept with cod3_ngl_model_light "game" (Dump uses only this list's sets then)
  if (t_lit_object && t_light_block_filled && REXCVAR_GET(cod3_debug_ngl_side_moving_lights) && Watching() &&
      Readable(kModelLights + 0x8C) && !ModelLightFromGame()) {
    KeepMovingLights(base);
  }
  // [rexglue-native flicker 2026-11-17] fl6 (debug, off): the same block's lights for cod3_debug_ngl_side_flash_probe
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  if (t_lit_object && t_light_block_filled && flash6::On() && Readable(kModelLights + 0x8C)) {
    flash6g::NoteGame(base, t_lit_object);
  }
#endif
  // fix A phase A2: with "game" the keeps have no reader left (the light: phase 1; the pass values: takepass), so
  // the game's render job keeps nothing (#1-#9)
  if (t_lit_object && lit_draw && REXCVAR_GET(cod3_debug_ngl_side_model_irradiance) != 0 && Watching() &&
      (!ModelLightFromGame() || tr8::dual::On())) {  // tr8 dual: the old path beside "game" needs its keeps
    if (t_light_block_filled) {
      KeepModelLight(base, t_lit_object);
    } else if (REXCVAR_GET(cod3_debug_ngl_side)) {  // rn25c: what was overwriting the kept light, and from where
      const uint64_t stale = g_light_block_stale_draws.fetch_add(1, std::memory_order_relaxed);
      if (stale < 6) {
        const uint32_t scene = g::ReadU32(base, kCurrentScene);
        REXLOG_INFO("cod3: ngl side: rn25c lit draw of {:08X} from {:08X} (frame {}) in a pass that didn't refill the "
                    "light block: scene {:08X}, its +0x328 {:08X}; the block's row xx red {:.4f}, point light color "
                    "{:.3f} {:.3f} {:.3f}",
                    t_lit_object, call_site, g_frames, scene,
                    Pointer(scene) && Readable(scene + 0x328) ? g::ReadU32(base, scene + 0x328) : 0u,
                    g::ReadF32(base, kModelLightRows), g::ReadF32(base, kModelLights + 0x30),
                    g::ReadF32(base, kModelLights + 0x34), g::ReadF32(base, kModelLights + 0x38));
      }
    }
  }
#if defined(COD3_NGL_VK) && !defined(COD3_MP)
  // rn20: the per-pixel lit models' shaders and constants as the game draws them (debug only)
  if (t_lit_object && lit_draw && REXCVAR_GET(cod3_debug_ngl_side)) ProbeModelShader(base, call_site, t_lit_object);
#endif
#if !defined(COD3_MP)
  if (t_lit_object && REXCVAR_GET(cod3_debug_ngl_side)) {  // side188: the puddles' shaders, as the game draws them
    bool water = false;
    {
      std::lock_guard<std::mutex> lock(g_water_mutex);
      water = g_water_objects.count(t_lit_object) != 0;
    }
    static std::mutex water_mutex;
    static std::vector<uint32_t> water_shaders;
    const uint32_t device = water ? g::ReadU32(base, kDevicePointer) : 0;
    if (water && DeviceReadable(device)) {
      const uint32_t pixel_shader = g::ReadU32(base, device + kDevicePixelShader);
      int save_as = -1;
      {
        std::lock_guard<std::mutex> lock(water_mutex);
        if (water_shaders.size() < 3 &&
            std::find(water_shaders.begin(), water_shaders.end(), pixel_shader) == water_shaders.end()) {
          save_as = static_cast<int>(water_shaders.size());
          water_shaders.push_back(pixel_shader);
        }
      }
      if (save_as >= 0) {
        const std::string prefix = "ngl-side-water" + std::to_string(save_as);
        REXLOG_INFO("cod3: ngl side: {} (object {:08X}, a draw from {:08X}): blend {:08X}; pixel constants:{}",
                    prefix, t_lit_object, call_site, g::ReadU32(base, device + kDeviceBlendControl0),
                    ConstantsText(base, device + kDevicePixelConstants, nullptr));
        REXLOG_INFO("cod3: ngl side: {}: vertex constants:{}", prefix,
                    ConstantsText(base, device + kDeviceVertexConstants, nullptr));
        SaveShader(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, 0x1C, true, prefix);
        SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
      }
    }
  }
#endif
  if (call_site >= kMeshSectionStart && call_site < kMeshSectionEnd && Watching()) {
    if (REXCVAR_GET(cod3_debug_ngl_side)) {
      const int index = g_mesh_section_draws.fetch_add(1, std::memory_order_relaxed);
      if (index >= kMeshSectionProbed && index < kMeshSectionProbed + kMeshSectionsLogged) {
        ProbeMeshSection(base, call_site, index);
      }
    }
    KeepSkyDraw(base);
  }
#if defined(COD3_NGL_VK)
  if (call_site == kEffectDrawReturn && Watching()) KeepEffectDraw(base);  // side104, side110
  // rn12: cod3_debug_skip_game_effect, the effect flushes with this texture left out of the game's own picture
  if (call_site == kEffectDrawReturn) {
    const int32_t skip = REXCVAR_GET(cod3_debug_skip_game_effect);
    const uint32_t device = skip != 0 ? g::ReadU32(base, kDevicePointer) : 0;
    if (skip != 0 && DeviceReadable(device) &&
        static_cast<uint32_t>(skip) == (g::ReadU32(base, device + kDeviceFetchConstants + 4) & 0x1FFFF000)) {
      t_skip_game_draw = true;
    }
  }
#endif
#if defined(COD3_NGL_VK) && !defined(COD3_MP)
  if (call_site == kPlainDrawReturn && REXCVAR_GET(cod3_debug_ngl_side)) ProbePlainDraw(base);  // rn15
  if (call_site == kPlainDrawReturn && Watching()) KeepRainDraw(base);                          // rn16
#endif
#if !defined(COD3_MP)
  const bool section_draw = call_site >= kMeshSectionStart && call_site < kMeshSectionEnd;
  if ((call_site == kModelDrawReturn || section_draw) && REXCVAR_GET(cod3_debug_ngl_side) &&
      g_frames >= 3 * DumpEvery() - 1 && g_frames % DumpEvery() == DumpEvery() - 1) {
    // side107: the lights the game hands a model, on the frames before a dump; side109: the mesh sections' draws too
    // (the per-pixel lit models and the gun, shader FC767C09)
    static std::atomic<int> shown{0}, sections_shown{0};
    if ((section_draw ? sections_shown : shown).fetch_add(1, std::memory_order_relaxed) < (section_draw ? 24 : 36)) {
      auto vec = [&](uint32_t at) {
        char text[80];
        std::snprintf(text, sizeof text, "(%.3f %.3f %.3f %.3f)", g::ReadF32(base, at), g::ReadF32(base, at + 4),
                      g::ReadF32(base, at + 8), g::ReadF32(base, at + 12));
        return std::string(text);
      };
      std::string rows;
      for (uint32_t r = 0; r < 9; ++r) rows += " " + vec(kModelLightRows + 16 * r);
      REXLOG_INFO("cod3: ngl side: {} draw from {:08X} (frame {}): main light color {} way {}; point lights {} at {} / "
                  "{} at {}; rows:{}", section_draw ? "section" : "model", call_site, g_frames, vec(kModelLights),
                  vec(kModelLights + 0x10), vec(kModelLights + 0x30), vec(kModelLights + 0x40),
                  vec(kModelLights + 0x60), vec(kModelLights + 0x70), rows);
    }
  }
#endif
  if (call_site == kGrassDrawReturn && Watching()) {
    const uint32_t device = g::ReadU32(base, kDevicePointer);
    if (DeviceReadable(device)) {  // where this draw fetched the blades from (vertex fetch constant 95)
      const uint32_t at = device + kDeviceFetchConstants + kFetchConstantBytes * 31 + 16;
      g_grass_fetch.store(uint64_t{DeviceVertexWord(base, device, g::ReadU32(base, at))} << 32 |
                              g::ReadU32(base, at + 4),
                          std::memory_order_relaxed);  // [acct2-decomp] stage 5
    }
  }
  if (call_site == kGrassDrawReturn && REXCVAR_GET(cod3_debug_ngl_side)) {
    const int index = g_grass_draws.fetch_add(1, std::memory_order_relaxed);
    if (index >= kGrassDrawProbed && index < kGrassDrawProbed + kGrassDrawsLogged) ProbeGrass(base, index);
    if (index >= kGrassDrawProbed && index < kGrassCensusEnd) CountGrassShaders(base, index);
  }
  if (g_draws_to_read.load(std::memory_order_relaxed) <= 0) return;
  if (g_draws_to_read.fetch_sub(1, std::memory_order_relaxed) <= 0) return;
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  uint64_t key = call_site;
  const std::string pixel = ConstantsText(base, device + kDevicePixelConstants, &key);
  std::lock_guard<std::mutex> lock(g_draw_mutex);
  if (g_draws_logged >= kDrawsLogged || !g_draw_keys.insert(key).second) return;
  const int logged = g_draws_logged++;
  REXLOG_INFO("cod3: ngl side: draw from {:08X} (device {:08X}): RB_FOG_COLOR {:08X}; pixel constants:{}", call_site,
              device, g::ReadU32(base, device + kDeviceFogColor), pixel);
  if (logged < kVertexDrawsLogged) {
    REXLOG_INFO("cod3: ngl side:   its vertex constants:{}",
                ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  }
}

// [native1201] 2026-12-01 (E-movies; acct2-decomp's shared film player, claude-9b-think's native films): the PC's
// film pictures. The native picture is the window's (g_native): the film is drawn under the game's own quads, so its
// text lines come out as the game draws them.
bool TakesFilmPictures() { return g_native.load(std::memory_order_relaxed); }

// One RGBA picture (rows top to bottom) kept as BGRX for MovieFrameNow, from the game thread (native_movies.cpp's
// RenderNextFrame hook); shown while pictures keep coming (kMovieShownFor after the last one), as side123's were.
void KeepFilmPicture(const uint8_t* rgba, uint32_t width, uint32_t height) {
  if (!rgba || width < 16 || height < 16 || width > 4096 || height > 4096) return;
  static thread_local std::vector<uint8_t> work;
  work.resize(size_t{width} * height * 4);
  const size_t pixels = size_t{width} * height;
  for (size_t i = 0; i < pixels; ++i) {
    work[i * 4 + 0] = rgba[i * 4 + 2];  // blue
    work[i * 4 + 1] = rgba[i * 4 + 1];  // green
    work[i * 4 + 2] = rgba[i * 4 + 0];  // red
    work[i * 4 + 3] = 255;
  }
  std::lock_guard<std::mutex> lock(g_movie.mutex);
  g_movie.frame.swap(work);
  g_movie.width = width;
  g_movie.height = height;
  ++g_movie.sequence;
  g_movie.when = std::chrono::steady_clock::now();
}

}  // namespace cod3::ngl_side
