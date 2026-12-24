// ngl_side/25_frame_limits_and_flicker.inc: part 25 of 33 of ngl_side.cpp, 1256 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native-limits] 2026-11-11: the sizes the game was built with for the Xbox 360 that can cut what is drawn,
// made visible (cod3_debug_ngl_side_limits, off). Observation only: guest memory is read here, never written, so
// nothing the game simulates, its speed or its timescale changes; with the setting off, one setting read a list send
// and a flag read where a native frame counts. Each limit's address, size, what the game does at it and who checks
// it: dev/agents/rexglue-native/RENDER-NOTES.md, "limits".
//  - At each list send (AtListSend, the game's main thread): the particles (0x820FACA8 refuses past +0's 12000; the
//    frame's count is taken at the batcher's draws, AtDraw), the
//    effects' apsMemory pools (0x820F8D30, 512 blocks each) and the apsEffect pool (memory-360's NOTES.md has both),
//    the impact marks (0x82416D08 / 0x82422DA8: 150 a set, then the oldest is reused), the shadow slots' lights
//    (0x82426468: five), the grass patches kept (0x823F10A8: the nearest 88, 500 only with capture_movie), the
//    streaming banks (0x8245D7F0: 96 at most), the render list memory (the game's 4 MB; list_memory.cpp adds room).
//  - In the native frame (native mode only; counted for the frame built after the last send): draws reached by more
//    point lights than the game's slots (two for the lightmapped world, one for a lit model: 0x82142360; its rn47z
//    choice), the frame's moving lights at kMaxMovingLights (a native size), lit models whose place lies past the
//    frame's far plane (0x825CDA6C, which 0x82430210 sets from r_zfar) or past the end of their whole fog.
//  - Lines: one a level (the sizes, the far plane, fog and LOD dvars); one on a list send where a limit is reached or
//    within 5% of it (when that set changes, or every 600 sends while it lasts); a summary every 600 sends.
namespace limits {
#if defined(COD3_MP)
// cod3mp's twins: dev/waw-decomp/cod3/mp/globals_sp_to_mp.tsv (its votes in brackets)
constexpr uint32_t kParticles = 0x82A88440;       // (1 of 1)
constexpr uint32_t kParticleFlush = 0x8210CDF8;   // the quad batcher (fx_timing.cpp)
constexpr uint32_t kApsList = 0x82A883F0;         // (6 of 6)
constexpr uint32_t kApsEffect = 0x82A8786C;       // (6 of 6)
constexpr uint32_t kMarks = 0x82BCCA44;           // (4 of 4)
constexpr uint32_t kSlotLights = 0x82BCC978;      // (11 of 11)
constexpr uint32_t kBanks = 0x82BCC820;           // (12 of 12)
constexpr uint32_t kGrassKept = 0x82BCCAB0;       // (3 of 3)
constexpr uint32_t kGrassMost = 0x825D5414;       // (1 of 1)
constexpr uint32_t kListStart = 0x82A8C140, kListCursor = 0x82A8C144, kListSize = 0x82A8C148;  // list_memory.cpp's
constexpr uint32_t kZFar = 0x825D68B8;            // (4 of 4)
constexpr uint32_t kViewForward = 0x82C9A05C;     // (2 of 2)
constexpr uint32_t kZFarDvar = 0x82BA330C;        // (3 of 3)
constexpr uint32_t kZNearDvar = 0x82BA3464;       // (6 of 6)
constexpr uint32_t kLodBiasDvar = 0x82BA331C;     // (1 of 1)
constexpr uint32_t kLodScaleDvar = 0x82BA333C;    // (2 of 2)
constexpr uint32_t kTestShadowDvar = 0x82BA342C;  // (2 of 3)
constexpr uint32_t kFxCullDvar = 0x82B55478, kFxCullScaleDvar = 0x82B55444, kFxCullBiasDvar = 0x82B53DF8;  // (1 of 1)
constexpr uint32_t kCorpseDvar = 0;               // no AI in cod3mp
constexpr uint32_t kScreen = 0x82A8BA70;          // (17 of 17)
constexpr uint32_t kImageHigh = 0x82DD6000;       // native_memory.cpp's kImageHigh
#else
constexpr uint32_t kParticles = 0x8290B5B0;       // +0 how many fit, +0x10 a refusal (kept), +0x14 this frame's
constexpr uint32_t kParticleFlush = 0x820FAED0;   // the quad batcher: its D3D draw, then +0x14 += [kParticles - 4]
constexpr uint32_t kApsList = 0x8290B560;         // -> {+0 the pools, +6 how many}; a pool +0 blocks, +4 in use
constexpr uint32_t kApsEffect = 0x8290A9DC;       // -> +8 the apsEffect pool, the same layout
constexpr uint32_t kMarks = 0x82A2ACFC;           // -> {+4, +8} {key, set}s; a set +4 its size, +8 how many
constexpr uint32_t kSlotLights = 0x82A2AC30;      // light*[5] (addresses.h shadows::kSlotLights)
constexpr uint32_t kBanks = 0x82A2AB64;           // -> +0..+8 the free banks (set: free), +0x18 how many (a float)
constexpr uint32_t kGrassKept = 0x82A2AD80;       // the patches 0x823F10A8 kept this frame
constexpr uint32_t kGrassMost = 0x825CC590;       // how many it keeps (88; 500 with capture_movie; 0x823F2778: <= 2048)
constexpr uint32_t kListStart = 0x8290E9B8, kListCursor = 0x8290E9BC, kListSize = 0x8290E9C0;  // list_memory.cpp's
constexpr uint32_t kZFar = 0x825CDA6C;            // the frame's far plane (0x82430210: r_zfar, 8192 when 0)
constexpr uint32_t kViewForward = 0x82AAD7AC;     // the view's forward axis; its origin 12 bytes before (0x824214D8)
constexpr uint32_t kZFarDvar = 0x82A11B2C;        // cvar_t* (R_Register 0x82426A28): r_zfar "8192"
constexpr uint32_t kZNearDvar = 0x82A11C84;       // r_znear "6.0"
constexpr uint32_t kLodBiasDvar = 0x82A11B3C;     // r_lodbias "0"
constexpr uint32_t kLodScaleDvar = 0x82A11B5C;    // r_lodscale "1"
constexpr uint32_t kTestShadowDvar = 0x82A11C4C;  // r_testshadow "1"
constexpr uint32_t kFxCullDvar = 0x829C91D0, kFxCullScaleDvar = 0x829C919C, kFxCullBiasDvar = 0x829C8E48;
constexpr uint32_t kCorpseDvar = 0x829B1C90;      // ai_corpseCount "20" (the dvar table's row at 0x825F3BC8)
constexpr uint32_t kScreen = 0x8290EBC0;          // {width, height} (addresses.h live_video::kPresentParams)
constexpr uint32_t kImageHigh = 0x82BEB000;       // native_memory.cpp's kImageHigh
#endif
constexpr uint32_t kSlots = 5;
constexpr uint64_t kEvery = 600;  // list sends between summaries (10 s at 60)

enum Item : int {
  kParticleItem, kPoolItem, kEffectPoolItem, kMarkItem, kSlotItem, kGrassItem, kBankItem, kListItem, kLightCutItem,
  kMovingItem, kPastFarItem, kFoggedItem, kItems
};
constexpr const char* kItemNames[kItems] = {
    "particles", "effects pools", "the apsEffect pool", "impact marks", "shadow slots", "grass patches",
    "streaming banks", "render list memory", "point lights per draw", "moving lights (native)",
    "lit models past the far plane", "lit models past their whole fog"};

std::atomic<bool> g_on{false};
bool On() { return g_on.load(std::memory_order_relaxed); }

// the view at the last list send (main thread), for the native frame built from it (Dump, after the send)
float g_view[7] = {};  // origin x y z, forward x y z, far plane
bool g_view_ok = false;
// the native frame's counts (Dump: main thread or the worker), taken by the next send
std::atomic<uint32_t> g_cut_draws{0}, g_cut_lights{0}, g_moving{0}, g_models{0}, g_past_far{0}, g_fogged{0};
std::atomic<uint32_t> g_farthest{0};
std::atomic<int> g_model_lines{0};
std::atomic<uint64_t> g_model_line_frame{0};
// the particles drawn this frame: +0x14 counts the batcher's flushes on the render job and 0x820FACF0 zeroes it before
// the next list send, so it is read at each flush's draw (AtDraw) and the most kept until the send
std::atomic<uint32_t> g_particles_drawn{0};

bool In(uint32_t a, uint32_t bytes) {
  if (a & 3) return false;
  return (a >= 0x82000000u && a + bytes <= kImageHigh) || (Physical(a) && Physical(a + bytes - 1));
}
uint32_t U32(uint8_t* base, uint32_t a) { return In(a, 4) ? g::ReadU32(base, a) : 0; }
float F32(uint8_t* base, uint32_t a) { return In(a, 4) ? g::ReadF32(base, a) : 0.0f; }
float DvarValue(uint8_t* base, uint32_t slot) {  // a cvar_t*'s value (+0x1C), NaN when there is none
  const uint32_t dvar = slot ? U32(base, slot) : 0;
  return In(dvar, 0x24) ? g::ReadF32(base, dvar + 0x1C) : std::numeric_limits<float>::quiet_NaN();
}

struct Reading {
  uint32_t particles = 0, particles_cap = 0;
  bool refused = false;
  uint32_t pools = 0, pools_full = 0, pools_near = 0, worst_pool = 0, worst_used = 0, worst_blocks = 0, pool_blocks = 0;
  uint32_t effect_used = 0, effect_blocks = 0;
  uint32_t mark_sets = 0, mark_sets_full = 0, marks = 0, mark_size = 0;
  uint32_t slots = 0;
  uint32_t banks = 0, banks_used = 0;
  uint32_t grass = 0, grass_most = 0;
  uint32_t list_used = 0, list_size = 0;
  uint32_t cut_draws = 0, cut_lights = 0, moving = 0, models = 0, past_far = 0, fogged = 0, farthest = 0;
};

Reading Read(uint8_t* base) {
  Reading r;
  r.particles_cap = U32(base, kParticles);
  r.refused = U32(base, kParticles + 0x10) != 0;
  r.particles = g_particles_drawn.exchange(0, std::memory_order_relaxed);
  const uint32_t list = U32(base, kApsList);
  if (In(list, 8)) {
    const uint32_t pools = g::ReadU32(base, list), n = g::ReadU32(base, list + 4) & 0xFFFF;
    for (uint32_t i = 0; n <= 32 && i < n && In(pools, 4 * n); ++i) {
      const uint32_t pool = g::ReadU32(base, pools + 4 * i);
      if (!In(pool, 12)) continue;
      const uint32_t blocks = g::ReadU32(base, pool), used = g::ReadU32(base, pool + 4);
      if (!blocks) continue;
      ++r.pools;
      r.pool_blocks = std::max(r.pool_blocks, blocks);
      if (used >= blocks) ++r.pools_full;
      else if (uint64_t(used) * 20 >= uint64_t(blocks) * 19) ++r.pools_near;
      if (!r.worst_blocks || uint64_t(used) * r.worst_blocks > uint64_t(r.worst_used) * blocks) {
        r.worst_pool = i;
        r.worst_used = used;
        r.worst_blocks = blocks;
      }
    }
  }
  const uint32_t effect = U32(base, kApsEffect);
  if (In(effect + 8, 8)) {
    r.effect_blocks = g::ReadU32(base, effect + 8);
    r.effect_used = g::ReadU32(base, effect + 12);
  }
  const uint32_t marks = U32(base, kMarks);
  if (In(marks, 12)) {
    const uint32_t first = g::ReadU32(base, marks + 4), end = g::ReadU32(base, marks + 8);
    for (uint32_t at = first; at < end && end - first <= 8 * 64 && In(at, 8); at += 8) {
      const uint32_t set = g::ReadU32(base, at + 4);
      if (!In(set, 12)) continue;
      const uint32_t size = g::ReadU32(base, set + 4), count = g::ReadU32(base, set + 8);
      if (!size || size > 4096) continue;
      ++r.mark_sets;
      r.mark_size = std::max(r.mark_size, size);
      r.marks += std::min(count, size);
      if (count >= size) ++r.mark_sets_full;
    }
  }
  for (uint32_t i = 0; i < kSlots; ++i) r.slots += U32(base, kSlotLights + 4 * i) != 0 ? 1 : 0;
  const uint32_t banks = U32(base, kBanks);
  if (In(banks, 0x1C)) {
    const float count = g::ReadF32(base, banks + 0x18);
    if (count > 0.0f && count <= 96.0f) {
      r.banks = static_cast<uint32_t>(count + 0.5f);
      uint32_t free_banks = 0;
      for (uint32_t w = 0; w < 3 && 32 * w < r.banks; ++w) {
        uint32_t mask = g::ReadU32(base, banks + 4 * w);
        if (r.banks - 32 * w < 32) mask &= (1u << (r.banks - 32 * w)) - 1;
        free_banks += static_cast<uint32_t>(__builtin_popcount(mask));
      }
      r.banks_used = r.banks - std::min(free_banks, r.banks);
    }
  }
  r.grass = U32(base, kGrassKept);
  r.grass_most = std::min<uint32_t>(U32(base, kGrassMost), 0x800);
  const uint32_t start = U32(base, kListStart), cursor = U32(base, kListCursor);
  r.list_size = U32(base, kListSize);
  if (start && cursor >= start && cursor - start < (64u << 20)) r.list_used = cursor - start;
  r.cut_draws = g_cut_draws.exchange(0, std::memory_order_relaxed);
  r.cut_lights = g_cut_lights.exchange(0, std::memory_order_relaxed);
  r.moving = g_moving.exchange(0, std::memory_order_relaxed);
  r.models = g_models.exchange(0, std::memory_order_relaxed);
  r.past_far = g_past_far.exchange(0, std::memory_order_relaxed);
  r.fogged = g_fogged.exchange(0, std::memory_order_relaxed);
  r.farthest = g_farthest.exchange(0, std::memory_order_relaxed);
  return r;
}

// 0 none, 1 within 5%, 2 reached
int Near(uint64_t value, uint64_t cap) { return !cap ? 0 : value >= cap ? 2 : value * 20 >= cap * 19 ? 1 : 0; }

void Add(std::string& text, const char* item) {
  if (!text.empty()) text += ", ";
  text += item;
}

struct State {
  uint32_t loads = ~0u;
  uint64_t level_sends = 0, since = 0, last_line = 0;
  uint32_t last_mask = 0, seen_mask = 0;
  // [acct2-bro] 2026-11-11: "almost" was named "near", which Windows' headers define as a macro (the mingw build)
  uint64_t hit[kItems] = {}, almost[kItems] = {};
  Reading most;
  float far_seen = -1.0f;
  int view_lines = 0;
  bool refused_said = false;
};
State g_state;

void LevelLine(uint8_t* base, uint64_t frame) {
  g_model_lines.store(0, std::memory_order_relaxed);
  const Reading r = Read(base);
  const uint32_t width = U32(base, kScreen), height = U32(base, kScreen + 4);
  REXLOG_INFO("cod3: ngl side: limits level (frame {}): the game's screen {}x{} (quarter targets {}x{}, effects' "
              "half {}x{}); particles at most {}; {} effects pools of up to {} blocks, apsEffect {} blocks; impact "
              "marks {} a set ({} sets so far); shadow slots {} (slot 0 1024, 1-4 512; r_testshadow {:.0f}); grass "
              "patches kept at most {}; streaming banks {} (96 at most); render list memory {} KB a frame (the "
              "game's); r_zfar {:.0f}, r_znear {:.2f}, r_lodbias {:.2f}, r_lodscale {:.2f}, fx_cull {:.0f} "
              "fx_cullscale {:.2f} fx_cullbias {:.2f}, ai_corpseCount {:.0f}; the frame's far plane {:.0f} "
              "(native x{:.2f} x{:.2f} x{:.2f} x{:.2f}, players 1-4, cod3_native_draw_distance{})",
              frame, width, height, (width + 3) / 4, (height + 3) / 4, width / 2, height / 2, r.particles_cap,
              r.pools, r.pool_blocks, r.effect_blocks, r.mark_size, r.mark_sets, kSlots,
              DvarValue(base, kTestShadowDvar), r.grass_most, r.banks, r.list_size / 1024,
              DvarValue(base, kZFarDvar), DvarValue(base, kZNearDvar), DvarValue(base, kLodBiasDvar),
              DvarValue(base, kLodScaleDvar), DvarValue(base, kFxCullDvar), DvarValue(base, kFxCullScaleDvar),
              DvarValue(base, kFxCullBiasDvar), DvarValue(base, kCorpseDvar), F32(base, kZFar),
              drawdist::PlayerScale(0), drawdist::PlayerScale(1), drawdist::PlayerScale(2), drawdist::PlayerScale(3),
              drawdist::Split() ? ", split by quarter" : "");
}

// At each list send, before the frame is drawn (OnListSend).
void AtListSend(uint8_t* base, uint64_t frame) {
  trace2::AtListSend(base, frame);  // [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2; off: nothing)
  const bool on = REXCVAR_GET(cod3_debug_ngl_side_limits);
  g_on.store(on, std::memory_order_relaxed);
  if (!on) return;
  State& s = g_state;
  // the view this send's native frame is built from
  for (uint32_t i = 0; i < 3; ++i) {
    g_view[i] = F32(base, kViewForward - 12 + 4 * i);
    g_view[3 + i] = F32(base, kViewForward + 4 * i);
  }
  g_view[6] = F32(base, kZFar);
  g_view_ok = std::isfinite(g_view[0] + g_view[1] + g_view[2] + g_view[3] + g_view[4] + g_view[5] + g_view[6]);
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (loads != s.loads) {
    s = State{};
    s.loads = loads;
    s.since = frame;
    LevelLine(base, frame);
  }
  ++s.level_sends;
  if (g_view_ok && g_view[6] != s.far_seen && s.view_lines < 16) {  // r_zfar can change in a level
    ++s.view_lines;
    REXLOG_INFO("cod3: ngl side: limits view (frame {}): the far plane {:.0f} (was {:.0f}; r_zfar {:.0f}), the view "
                "at {:.0f} {:.0f} {:.0f}", frame, g_view[6], s.far_seen, DvarValue(base, kZFarDvar), g_view[0],
                g_view[1], g_view[2]);
    s.far_seen = g_view[6];
  }
  const Reading r = Read(base);
  int level[kItems] = {};
  level[kParticleItem] = r.refused && !s.refused_said ? 2 : Near(r.particles, r.particles_cap);
  level[kPoolItem] = r.pools_full ? 2 : r.pools_near ? 1 : 0;
  level[kEffectPoolItem] = Near(r.effect_used, r.effect_blocks);
  level[kMarkItem] = r.mark_sets_full ? 2 : 0;
  level[kSlotItem] = r.slots >= kSlots ? 2 : 0;
  level[kGrassItem] = r.grass_most && r.grass >= r.grass_most ? 2 : 0;
  level[kBankItem] = Near(r.banks_used, r.banks);
  level[kListItem] = Near(r.list_used, r.list_size);
  level[kLightCutItem] = r.cut_draws ? 2 : 0;
  level[kMovingItem] = r.moving >= kMaxMovingLights ? 2 : 0;
  level[kPastFarItem] = r.past_far ? 2 : 0;
  level[kFoggedItem] = r.fogged ? 2 : 0;
  uint32_t mask = 0;
  for (int i = 0; i < kItems; ++i) {
    if (level[i] == 2) ++s.hit[i];
    if (level[i] == 1) ++s.almost[i];
    if (level[i]) mask |= 1u << i;
  }
  Reading& m = s.most;
  m.particles = std::max(m.particles, r.particles);
  if (r.worst_blocks &&
      uint64_t(r.worst_used) * std::max(m.worst_blocks, 1u) >= uint64_t(m.worst_used) * r.worst_blocks) {
    m.worst_pool = r.worst_pool;
    m.worst_used = r.worst_used;
    m.worst_blocks = r.worst_blocks;
  }
  m.pools_full = std::max(m.pools_full, r.pools_full);
  m.effect_used = std::max(m.effect_used, r.effect_used);
  m.mark_sets_full = std::max(m.mark_sets_full, r.mark_sets_full);
  m.mark_sets = std::max(m.mark_sets, r.mark_sets);
  m.slots = std::max(m.slots, r.slots);
  m.grass = std::max(m.grass, r.grass);
  m.banks_used = std::max(m.banks_used, r.banks_used);
  m.list_used = std::max(m.list_used, r.list_used);
  m.cut_draws = std::max(m.cut_draws, r.cut_draws);
  m.cut_lights += r.cut_lights;
  m.moving = std::max(m.moving, r.moving);
  m.past_far = std::max(m.past_far, r.past_far);
  m.fogged = std::max(m.fogged, r.fogged);
  m.farthest = std::max(m.farthest, r.farthest);
  // a line when an item is reached or near for the first time in the level, when the set changes (at most one a
  // second), and every kEvery sends while any lasts
  const uint64_t since_line = s.level_sends - s.last_line;
  if ((mask & ~s.seen_mask) || (mask != s.last_mask && since_line >= 60) || (mask && since_line >= kEvery)) {
    std::string text;
    char item[256];
    const char* at[3] = {"", " (within 5%)", " (reached)"};
    if (level[kParticleItem]) {
      std::snprintf(item, sizeof item, "particles %u/%u%s%s", r.particles, r.particles_cap, at[level[kParticleItem]],
                    r.refused ? ", a request was refused" : "");
      Add(text, item);
    }
    if (level[kPoolItem]) {
      std::snprintf(item, sizeof item, "effects pools full %u, within 5%% %u (pool %u at %u/%u)", r.pools_full,
                    r.pools_near, r.worst_pool, r.worst_used, r.worst_blocks);
      Add(text, item);
    }
    if (level[kEffectPoolItem]) {
      std::snprintf(item, sizeof item, "apsEffect pool %u/%u%s", r.effect_used, r.effect_blocks,
                    at[level[kEffectPoolItem]]);
      Add(text, item);
    }
    if (level[kMarkItem]) {
      std::snprintf(item, sizeof item, "impact marks: %u of %u sets at their %u (the oldest reused), %u marks",
                    r.mark_sets_full, r.mark_sets, r.mark_size, r.marks);
      Add(text, item);
    }
    if (level[kSlotItem]) {
      std::snprintf(item, sizeof item, "shadow slots %u/%u", r.slots, kSlots);
      Add(text, item);
    }
    if (level[kGrassItem]) {
      std::snprintf(item, sizeof item, "grass patches %u/%u (the farther ones dropped)", r.grass, r.grass_most);
      Add(text, item);
    }
    if (level[kBankItem]) {
      std::snprintf(item, sizeof item, "streaming banks %u/%u%s", r.banks_used, r.banks, at[level[kBankItem]]);
      Add(text, item);
    }
    if (level[kListItem]) {
      std::snprintf(item, sizeof item, "render list memory %u/%u KB%s", r.list_used / 1024, r.list_size / 1024,
                    at[level[kListItem]]);
      Add(text, item);
    }
    if (level[kLightCutItem]) {
      std::snprintf(item, sizeof item, "point lights per draw: %u draws reached by more than their slots, %u cut",
                    r.cut_draws, r.cut_lights);
      Add(text, item);
    }
    if (level[kMovingItem]) {
      std::snprintf(item, sizeof item, "moving lights %u/%u (native)", r.moving,
                    static_cast<uint32_t>(kMaxMovingLights));
      Add(text, item);
    }
    if (level[kPastFarItem]) {
      std::snprintf(item, sizeof item, "%u of %u lit models past the far plane %.0f (farthest %u)", r.past_far,
                    r.models, g_view[6], r.farthest);
      Add(text, item);
    }
    if (level[kFoggedItem]) {
      std::snprintf(item, sizeof item, "%u lit models past their whole fog", r.fogged);
      Add(text, item);
    }
    REXLOG_INFO("cod3: ngl side: limits frame {}: {}", frame, mask ? text : std::string("none reached or near now"));
    s.last_mask = mask;
    s.seen_mask |= mask;
    s.last_line = s.level_sends;
  }
  if (r.refused) s.refused_said = true;
  if (s.level_sends % kEvery == 0) {
    std::string text;
    for (int i = 0; i < kItems; ++i) {
      if (!s.hit[i] && !s.almost[i]) continue;
      char item[128];
      std::snprintf(item, sizeof item, "%s%s %llu reached, %llu near", text.empty() ? "" : "; ", kItemNames[i],
                    static_cast<unsigned long long>(s.hit[i]), static_cast<unsigned long long>(s.almost[i]));
      text += item;
    }
    REXLOG_INFO("cod3: ngl side: limits {} sends to frame {}: {}; the most: particles {}, pool {} at {}/{} ({} full), "
                "apsEffect {}, impact-mark sets full {}/{}, shadow slots {}, grass {}, banks {}, list {} KB, draws "
                "with lights cut {} ({} lights in all), moving lights {}, lit models past the far plane {} "
                "(farthest {}), past their fog {}",
                s.level_sends, frame, text.empty() ? "no limit reached or near" : text, m.particles, m.worst_pool,
                m.worst_used, m.worst_blocks, m.pools_full, m.effect_used, m.mark_sets_full, m.mark_sets, m.slots,
                m.grass, m.banks_used, m.list_used / 1024, m.cut_draws, m.cut_lights, m.moving, m.past_far,
                m.farthest, m.fogged);
    for (int i = 0; i < kItems; ++i) s.hit[i] = s.almost[i] = 0;
    m = Reading{};
  }
}

void NoteLightsCut(uint32_t cut) {
  g_cut_draws.fetch_add(1, std::memory_order_relaxed);
  g_cut_lights.fetch_add(cut, std::memory_order_relaxed);
}
void NoteMovingLights(size_t count) { g_moving.store(static_cast<uint32_t>(count), std::memory_order_relaxed); }

// At each of the game's Direct3D draws (OnDraw, the render job's threads): the particle batcher's draw adds this
// flush's particles ([kParticles - 4]) to those drawn before it in the frame (+0x14).
void AtDraw(uint8_t* base, uint32_t call_site) {
  if (!On() || call_site - kParticleFlush >= 0x100u) return;
  const uint32_t drawn = U32(base, kParticles + 0x14) + U32(base, kParticles - 4);
  uint32_t most = g_particles_drawn.load(std::memory_order_relaxed);
  while (drawn > most && !g_particles_drawn.compare_exchange_weak(most, drawn, std::memory_order_relaxed)) {
  }
}

#if defined(COD3_NGL_VK)
// The native frame's lit models (as rn47z tells them: lit, no lightmap) against the view of the last send.
void NoteDraws(const std::vector<ngl_vk_mesh_draw>& draws, uint64_t frame) {
  if (!On() || !g_view_ok) return;
  uint32_t models = 0, past_far = 0, fogged = 0;
  float farthest = 0.0f;
  for (const ngl_vk_mesh_draw& d : draws) {
    if (!d.lit || d.lightmap) continue;
    const float x = d.world[12] - g_view[0], y = d.world[13] - g_view[1], z = d.world[14] - g_view[2];
    const float depth = x * g_view[3] + y * g_view[4] + z * g_view[5];
    const float distance = std::sqrt(x * x + y * y + z * z);
    if (!std::isfinite(distance)) continue;
    ++models;
    farthest = std::max(farthest, distance);
    const bool past = g_view[6] > 0.0f && depth > g_view[6];
    const bool whole_fog = d.fog[0] >= 0.0f && d.fog[1] > d.fog[0] && distance > d.fog[1] && d.fog[2] >= 0.99f;
    past_far += past ? 1 : 0;
    fogged += whole_fog ? 1 : 0;
    if ((past || whole_fog) && frame >= g_model_line_frame.load(std::memory_order_relaxed) + 120 &&
        g_model_lines.fetch_add(1, std::memory_order_relaxed) < 12) {
      g_model_line_frame.store(frame, std::memory_order_relaxed);
      REXLOG_INFO("cod3: ngl side: limits frame {}: a lit model (mesh {}) at {:.0f} {:.0f} {:.0f}: {:.0f} from the "
                  "view, {:.0f} along it (far plane {:.0f}); its fog from {:.0f} to {:.0f}, {:.2f} at the end",
                  frame, d.mesh, d.world[12], d.world[13], d.world[14], distance, depth, g_view[6], d.fog[0], d.fog[1],
                  d.fog[2]);
    }
  }
  g_models.store(models, std::memory_order_relaxed);
  g_past_far.store(past_far, std::memory_order_relaxed);
  g_fogged.store(fogged, std::memory_order_relaxed);
  g_farthest.store(static_cast<uint32_t>(farthest), std::memory_order_relaxed);
}
#endif
}  // namespace limits
// [rexglue-native-limits] 2026-11-11: end of the limits block

// [acct2-bro] 2026-11-29 fk1 (debug, cod3_debug_frame_kinds): each taken list's game updates, kept by its frame number
// (g_frames) on the game's main thread at the list send (after the frame's updates ran), read where the frame is
// drawn (the worker, or the main thread). A ring of 256: one atomic word a frame, the frame number above the updates.
namespace framekinds {
constexpr uint64_t kRing = 256;
std::atomic<uint64_t> g_ring[kRing];
bool On() { return REXCVAR_GET(cod3_debug_frame_kinds) > 0; }
void Taken(uint64_t frame) {
  if (!On()) return;
#if !defined(COD3_MP)
  const int updates = std::clamp(cod3::server_step::FrameUpdates(), 0, 254);
#else
  // [rexglue-native thread2] 2026-11-30 flicker1130: cod3mp's from server_step_mp's UpdatesTotal (fk3), the updates
  // since the last taken list (every frame kind must be counted in multiplayer too)
  static uint64_t last_total = 0;
  static bool have_last = false;
  const uint64_t total = cod3::server_step::UpdatesTotal();
  const int updates = have_last ? static_cast<int>(std::min<uint64_t>(total - last_total, 254)) : 255;
  last_total = total;
  have_last = true;
#endif
  g_ring[frame % kRing].store(frame << 8 | static_cast<uint64_t>(updates), std::memory_order_release);
}
int Of(uint64_t frame) {  // the frame's game updates, -1 if not kept (or cod3mp)
  const uint64_t word = g_ring[frame % kRing].load(std::memory_order_acquire);
  return word >> 8 == frame && (word & 0xFF) != 255 ? static_cast<int>(word & 0xFF) : -1;
}
int Bin(int updates) { return updates < 0 ? 3 : updates >= 2 ? 2 : updates; }  // 0, 1, 2 or more, not known
struct Tally {
  uint64_t frames = 0, odd = 0, gone = 0, more = 0, relit = 0, moved = 0;  // judged frames, of them with a change
  uint64_t drawn = 0, draws = 0;                                           // frames counted, their draws
};
Tally g_tally[4];
std::map<std::string, uint64_t> g_patterns;  // the changed frames' updates before, then, after ("1 0 1")
uint64_t g_judged = 0;
// Every frame Note counts: its draws, by its updates
void Drawn(uint64_t frame, size_t draws) {
  Tally& t = g_tally[Bin(Of(frame))];
  ++t.drawn;
  t.draws += draws;
}
// A judged frame (the one before Note's frame, between its neighbors): its one-frame changes, by its updates
void Judged(uint64_t frame, int gone, int more, int relit, int moved) {
  const int updates = Of(frame);
  Tally& t = g_tally[Bin(updates)];
  ++t.frames;
  const bool changed = gone || more || relit || moved;
  if (changed) {
    ++t.odd;
    t.gone += gone, t.more += more, t.relit += relit, t.moved += moved;
    ++g_patterns[std::to_string(Of(frame - 1)) + " " + std::to_string(updates) + " " + std::to_string(Of(frame + 1))];
  }
  const int every = REXCVAR_GET(cod3_debug_frame_kinds);
  if (every <= 0 || ++g_judged % static_cast<uint64_t>(every) != 0) return;
  const auto four = [](uint64_t Tally::*field) {
    return fmt::format("{}/{}/{}/{}", g_tally[0].*field, g_tally[1].*field, g_tally[2].*field, g_tally[3].*field);
  };
  const auto mean = [](const Tally& t) { return t.drawn ? double(t.draws) / double(t.drawn) : 0.0; };
  std::vector<std::pair<uint64_t, std::string>> top;
  for (const auto& [pattern, n] : g_patterns) top.emplace_back(n, pattern);
  std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::string patterns;
  for (size_t i = 0; i < top.size() && i < 8; ++i)
    patterns += fmt::format("{}\"{}\" {}", i ? ", " : "", top[i].second, top[i].first);
  REXLOG_INFO("cod3: ngl side: fk1 frame kinds (the frame's game updates 0/1/2+/not known): judged frames {}; with a "
              "one-frame change {}; draws gone {}, more {}, lit differently {}, kinds placed differently {}; frames "
              "counted {}, draws a frame {:.1f}/{:.1f}/{:.1f}/{:.1f}; changed frames' updates (before, then, "
              "after): {}",
              four(&Tally::frames), four(&Tally::odd), four(&Tally::gone), four(&Tally::more), four(&Tally::relit),
              four(&Tally::moved), four(&Tally::drawn), mean(g_tally[0]), mean(g_tally[1]), mean(g_tally[2]),
              mean(g_tally[3]), patterns.empty() ? "none" : patterns);
  for (Tally& t : g_tally) t = Tally{};
  g_patterns.clear();
}
}  // namespace framekinds

#if defined(COD3_NGL_VK)
// [acct2-bro] 2026-11-12 rn57a (debug): see cod3_debug_ngl_side_flicker. On the thread that draws the frame (the
// game's own, or the worker), one frame at a time, so its tables need no lock.
namespace flicker {
struct Kind {
  uint32_t count = 0;    // draws of this mesh with this texture
  uint32_t skinned = 0;  // of those, with this frame's own corners
  float light = 0.0f;    // the lit ones' ambient and light colors summed
  float place[3] = {};   // where the last one stands
  // rn57e: its draws' world matrices summed (each value's size), to see a draw stand elsewhere for one frame
  double spot = 0.0;
  struct One {  // one of its draws
    float at[3] = {};
    float size[3] = {};  // the lengths of its world matrix's three rows (1 for a model at its own size)
    float light = 0.0f;  // its ambient and light colors summed; -1 when not lit
    FlickerFrom from;
  };
  One one[3];  // the first three
};

// rn57e: a kind's first draws in words (kinds of up to three draws only: the others would fill the line)
std::string Describe(uint8_t* base, const Kind& kind) {
  std::string text;
  if (kind.count > 3) return text;
  for (uint32_t i = 0; i < kind.count; ++i) {
    const Kind::One& one = kind.one[i];
    char item[384];
    std::snprintf(item, sizeof item, "%sat %.0f %.0f %.0f size %.3g %.3g %.3g light %.4g, object %08X model %08X "
                  "surface %08X node %08X technique %08X (%s), light: %s, sun: %s", i ? " | " : "", one.at[0],
                  one.at[1], one.at[2], one.size[0], one.size[1], one.size[2], one.light, one.from.object,
                  one.from.model, one.from.surface, one.from.node, one.from.technique,
                  one.from.old_class   ? "an old class's node: none"
                  : one.from.technique ? TechniqueEffect(base, one.from.technique).c_str()
                                       : "",
                  one.from.light,
                  one.from.sun);
    text += item;
    if (trace2::On()) {  // [rexglue-native thread2] 2026-12-01 tr2: its view, depth, LOD and soldier fields
      char more[320];
      std::snprintf(more, sizeof more, ", view %d depth %.0f dist %.0f%s, lod %d of base %08X", one.from.view,
                    one.from.depth, one.from.dist, one.from.edge ? ", near the frustum's edge" : "",
                    one.from.lod_index, one.from.lod_base);
      text += more;
      if (one.from.soldier) {
        std::snprintf(more, sizeof more, ", soldier %08X class %d %d %d, armed word %08X, stamp %u%s",
                      one.from.soldier, one.from.soldier_class[0], one.from.soldier_class[1],
                      one.from.soldier_class[2], one.from.soldier_armed, one.from.soldier_stamp,
                      one.from.soldier_latest ? " (the latest update's)" : "");
        text += more;
      }
    }
  }
  return text;
}
// [rexglue-native thread2] 2026-11-30 flicker1130 (cod3_debug_flicker_trace): one-frame changes by class
std::map<std::string, uint64_t> g_trace;
uint64_t g_trace_judged = 0, g_trace_lines = 0;
const char* TraceSet(const FlickerFrom& before, const FlickerFrom& odd, const FlickerFrom& after) {
  if (!before.set_digest || !odd.set_digest || !after.set_digest) return "game set not read";
  if (before.set_digest == odd.set_digest && odd.set_digest == after.set_digest) return "game set same";
  if (before.set_digest == after.set_digest) return "game set changed that frame";
  return "game set changing";
}
void TraceNote(const std::string& what, int updates, uint64_t n = 1) {
  static const char* kBins[] = {"0 updates", "1 update", "2+ updates", "updates not known"};
  g_trace[what + " | " + kBins[framekinds::Bin(updates)]] += n;
}
// [rexglue-native thread2] 2026-12-01 tr2: the class summary runs every tr1's frames, or tr2's when tr1 is off
int TraceEvery() {
  const int every = REXCVAR_GET(cod3_debug_flicker_trace);
  return every > 0 ? every : REXCVAR_GET(cod3_debug_flicker_trace2);
}
bool TraceOn() { return TraceEvery() > 0; }
void TraceSummary(uint64_t frame) {
  const int every = TraceEvery();  // tr2: was cod3_debug_flicker_trace alone (the same when tr2 is off)
  if (every <= 0 || ++g_trace_judged % static_cast<uint64_t>(every) != 0 || g_trace_lines >= 200) return;
  ++g_trace_lines;
  std::vector<std::pair<uint64_t, std::string>> rows;
  for (const auto& [key, n] : g_trace) rows.emplace_back(n, key);
  std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::string text;
  const size_t shown = trace2::On() ? 40 : 24;  // tr2: its classes carry the view and mechanism, so more of them
  for (size_t i = 0; i < rows.size() && i < shown; ++i)
    text += "; " + std::to_string(rows[i].first) + " " + rows[i].second;
  REXLOG_INFO("cod3: ngl side: flicker1130 trace by frame {} ({} judged frames): {} classes{}", frame, g_trace_judged,
              rows.size(), text.empty() ? std::string("; none") : text);
}
// mesh << 32 | texture -> its draws; [rexglue-native thread2] 2026-12-01 tr2: with cod3_debug_flicker_trace2 the top
// byte is the draw's view (ngl_vk's mesh numbers stay under 2^17, so the byte is free)
using Draws = std::unordered_map<uint64_t, Kind>;
Draws g_two_back, g_one_back;  // the two frames before the one counted now
uint64_t g_one_back_frame = 0;
bool g_in_a_row = false;  // g_two_back is the frame right before g_one_back
int g_lines = 0;
// rn57d: the same two frames' reasons and generic surfaces
std::unordered_map<std::string, int> g_reasons_two_back, g_reasons_one_back;
uint32_t g_surfaces_two_back = 0, g_surfaces_one_back = 0;

// [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2): the judged frame's one-frame events, each with
// its view, the view's camera over the three frames and the mechanism that explains it (DESIGN.md C, D, E, F)
namespace tr2 {
constexpr int kOtherView = 255;  // the key's view byte for draws without a view (the trees, grass and effects after)
enum Type : int { kFewer, kMore, kOnce };
constexpr const char* kTypes[3] = {"fewer", "more", "one frame only"};
struct Event {
  Type type;
  uint64_t key;
  const Kind* before;  // the kind in frame N-2 (the fewer and more events; null for one frame only)
  const Kind* odd;     // the kind in the judged frame N-1 (null when it drew none)
  uint32_t n;          // draws
  bool surfaces_same;  // the game's own surface count the same in N-2 and N-1
};
std::array<uint64_t, trace2::kViews> g_hash_two_back{}, g_hash_one_back{};  // the views' hashes in N-2 and N-1
uint32_t g_loads_two_back = 0, g_loads_one_back = 0;  // g_native_level_loads in N-2 and N-1
uint64_t g_judged = 0, g_skipped = 0, g_lines = 0;
uint64_t g_draw_caps_seen = 0;  // caps::g_full_frames at the last summary
// Summed between summaries
struct Period {
  uint64_t frames = 0, takes = 0;  // judged frames, of them with the list send's readings
  uint32_t arena_most = 0, arena_size = 0;
  uint64_t arena_over = 0;
  uint64_t records = 0, hidden = 0, hidden_most = 0, other_parity = 0, changed = 0;
  std::map<int, std::array<uint64_t, 3>> views;  // view -> draws in fewer / more / one-frame-only events
  std::map<std::string, uint64_t> mechanisms;
};
Period g_period;

int ViewOf(uint64_t key) {
  const int view = static_cast<int>(key >> 56);
  return view == kOtherView ? -1 : view;
}
uint64_t KeyView(int view) {
  return static_cast<uint64_t>(view >= 0 && view < kOtherView ? view : kOtherView) << 56;
}
// The view's camera over the frames N-2, N-1 and N (N's hashes are trace2::g_view_hash, made by this frame's
// SolidDraws)
const char* Camera(int view) {
  if (view < 0 || view >= trace2::kViews) return "camera not read";
  const uint64_t a = g_hash_two_back[view], b = g_hash_one_back[view], c = trace2::g_view_hash[view];
  if (!a || !b || !c) return "camera not read";
  return a == b && b == c ? "camera still" : "camera moved";
}
// A kind's known places: its first three draws' and its last one's
int Places(const Kind& kind, float out[4][3]) {
  int n = 0;
  for (uint32_t i = 0; i < kind.count && i < 3; ++i, ++n) std::memcpy(out[n], kind.one[i].at, sizeof out[n]);
  std::memcpy(out[n++], kind.place, sizeof out[0]);
  return n;
}
bool Near(const float a[3], const float b[3], float reach) {
  const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return x * x + y * y + z * z <= reach * reach;
}
bool SamePlace(const Kind& a, const Kind& b) {
  float pa[4][3], pb[4][3];
  const int na = Places(a, pa), nb = Places(b, pb);
  for (int i = 0; i < na; ++i)
    for (int j = 0; j < nb; ++j)
      if (Near(pa[i], pb[j], 1.0f)) return true;
  return false;
}
bool Hidden(const trace2::TakeTime* take, const Kind& kind) {  // a place of the kind's among the take's hidden records
  if (!take) return false;
  float places[4][3];
  const int n = Places(kind, places);
  const std::vector<float>& hidden = take->hidden_places;
  for (size_t h = 0; h + 2 < hidden.size(); h += 3)
    for (int i = 0; i < n; ++i)
      if (Near(places[i], &hidden[h], 1.0f)) return true;
  return false;
}
// The kind the event is about: the one that went (fewer: as N-2 drew it) or came (more, one frame only: as N-1 did)
const Kind& Subject(const Event& e) { return e.type == kFewer || !e.odd ? *e.before : *e.odd; }
// The event's mechanism, the first of these that fits (DESIGN.md's order): a soldier's class, an LOD swap (a fewer on
// one mesh and a more on another of the same base mesh, in the same view and place), an instance its parity word
// hid, the frustum's edge, or none of these
std::string Mechanism(const Event& e, const std::vector<Event>& events, const trace2::TakeTime* take_two_back,
                      const trace2::TakeTime* take_one_back, const trace2::TakeTime* take_now) {
  const Kind& subject = Subject(e);
  const FlickerFrom& from = subject.one[0].from;
  const Event* partner = nullptr;
  for (const Event& other : events) {
    if (&other == &e || (other.type == kFewer) == (e.type == kFewer) || ViewOf(other.key) != ViewOf(e.key)) continue;
    const FlickerFrom& them = Subject(other).one[0].from;
    if (from.lod_base && them.lod_base && from.lod_base != them.lod_base) continue;  // another object's meshes
    if (SamePlace(subject, Subject(other))) {
      partner = &other;
      break;
    }
  }
  if (subject.skinned) {
    if (!from.soldier) return "soldier (model not found)";
    if (!partner) return "soldier (unpaired)";
    const FlickerFrom& them = Subject(*partner).one[0].from;
    if (!them.soldier) return "soldier (partner's model not found)";
    return std::equal(std::begin(from.soldier_class), std::end(from.soldier_class), std::begin(them.soldier_class))
               ? "soldier class same"
               : "soldier class change";
  }
  if (partner) {
    const FlickerFrom& them = Subject(*partner).one[0].from;
    const uint32_t lod_base = from.lod_base ? from.lod_base : them.lod_base;
    const auto table = trace2::g_tables.find(lod_base);
    if (!lod_base || table == trace2::g_tables.end()) return "lod swap (base not known)";
    for (uint32_t i = 0; i < table->second.count; ++i) {
      const float at = table->second.switches[i];
      for (const float depth : {from.depth, them.depth})
        if (std::fabs(depth - at) <= 0.02f * std::fabs(at)) return "lod swap (near switch)";
    }
    return "lod swap (not near a switch)";
  }
  // D: a fewer whose instance the parity word hid in N-1; a more or once whose instance it hid in N-2 or N
  if (e.type == kFewer ? Hidden(take_one_back, subject)
                       : Hidden(take_two_back, subject) || Hidden(take_now, subject)) {
    return "parity hidden";
  }
  for (uint32_t i = 0; i < subject.count && i < 3; ++i)
    if (subject.one[i].from.edge) return "frustum edge";
  if (!take_one_back) return "none of these (parity not read)";
  return "none of these";
}

// The judged frame's readings into the period; every cod3_debug_flicker_trace2 judged frames, a summary line
void Judged(uint64_t frame, const trace2::TakeTime* take) {
  Period& p = g_period;
  ++p.frames;
  if (take) {
    ++p.takes;
    p.arena_most = std::max(p.arena_most, take->arena_used);
    p.arena_size = take->arena_size;
    p.arena_over += take->arena_size && take->arena_used > take->arena_size ? 1 : 0;
    p.records += take->records;
    p.hidden += take->hidden;
    p.hidden_most = std::max<uint64_t>(p.hidden_most, take->hidden);
    p.other_parity += take->other_parity;
    p.changed += take->changed;
  }
  const int every = REXCVAR_GET(cod3_debug_flicker_trace2);
  if (every <= 0 || ++g_judged % static_cast<uint64_t>(every) != 0 || g_lines >= 200) return;
  ++g_lines;
  const uint64_t draw_caps = caps::g_full_frames.load(std::memory_order_relaxed);
  const double takes = p.takes ? static_cast<double>(p.takes) : 1.0;
  std::string views;
  for (const auto& [view, n] : p.views)
    views += fmt::format("{}view {} {}/{}/{}", views.empty() ? "" : ", ", view < 0 ? std::string("other")
                         : std::to_string(view), n[kFewer], n[kMore], n[kOnce]);
  std::string mechanisms;
  for (const auto& [mechanism, n] : p.mechanisms)
    mechanisms += fmt::format("{}{} {}", mechanisms.empty() ? "" : ", ", mechanism, n);
  float lodscale, refdef;
  double setting;
  {
    std::lock_guard<std::mutex> lock(trace2::g_take_mutex);
    lodscale = trace2::g_lodscale;
    refdef = trace2::g_refdef_detail;
    setting = trace2::g_detail_setting;
  }
  const uint64_t* picks = trace2::g_lod_picks;
  REXLOG_INFO("cod3: ngl side: tr2 summary by frame {} ({} judged frames, {} skipped in all: a level load or a map "
              "restart): caps: render list arena at most {} of {} KB ({} frames over), nodes-cap {}, scenes-cap {}, "
              "draws-cap {}; parity: {:.0f} instance records a frame, {:.1f} hidden (at most {}), {:.1f} holding the "
              "other parity only, {:.1f} changing a frame ({} of {} frames read); events (draws fewer/more/one frame "
              "only) by view: {}; by mechanism: {}; detail: r_lodscale {:.3f}, refdef detail scale {:.3f}, "
              "cod3_model_detail_distance {:.2f} (no reader of the scale found on paper); LOD picks base {}, 1 {}, "
              "2 {}, 3 {}, 4 {}, 5+ {}, not known {}",
              frame, p.frames, g_skipped, p.arena_most / 1024, p.arena_size / 1024, p.arena_over,
              trace2::g_node_cap_hits.exchange(0, std::memory_order_relaxed),
              trace2::g_scene_cap_hits.exchange(0, std::memory_order_relaxed), draw_caps - g_draw_caps_seen,
              static_cast<double>(p.records) / takes, static_cast<double>(p.hidden) / takes, p.hidden_most,
              static_cast<double>(p.other_parity) / takes, static_cast<double>(p.changed) / takes, p.takes, p.frames,
              views.empty() ? std::string("none") : views, mechanisms.empty() ? std::string("none") : mechanisms,
              lodscale, refdef, setting, picks[0], picks[1], picks[2], picks[3], picks[4],
              picks[5] + picks[6] + picks[7] + picks[8], picks[9]);
  g_draw_caps_seen = draw_caps;
  for (int i = 0; i < 10; ++i) trace2::g_lod_picks[i] = 0;
  g_period = Period{};
}
}  // namespace tr2

std::string TextureName(uint8_t* base, uint32_t id) {
  if (!id) return "no texture";
  for (const auto& [address, cached] : g_textures) {
    if (cached.id != id) continue;
    return GameTexture(base, address).Name("unnamed");
  }
  return "not an NGL texture";
}

void Note(uint8_t* base, const std::vector<ngl_vk_mesh_draw>& draws, uint64_t frame) {
  const int most = REXCVAR_GET(cod3_debug_ngl_side_flicker);
  if (most <= 0) return;
  framekinds::Drawn(frame, draws.size());  // [acct2-bro] 2026-11-29 fk1 (cod3_debug_frame_kinds)
  Draws now;
  now.reserve(draws.size());
  const bool tr2_on = trace2::On();  // [rexglue-native thread2] 2026-12-01 tr2
  for (const ngl_vk_mesh_draw& d : draws) {
    uint64_t key = static_cast<uint64_t>(d.mesh) << 32 | d.texture;
    if (tr2_on) {  // tr2: and its view (the draws past SolidDraws' have none: "other")
      const size_t at = static_cast<size_t>(&d - draws.data());
      key |= tr2::KeyView(at < g_flicker_from.size() ? g_flicker_from[at].view : -1);
    }
    Kind& k = now[key];
    ++k.count;
    k.skinned += d.corners ? 1 : 0;
    if (d.lit) {
      for (int i = 0; i < 3; ++i) k.light += d.ambient[i] + d.light_color[i];
    }
    std::memcpy(k.place, &d.world[12], sizeof k.place);
    for (int i = 0; i < 15; ++i) k.spot += std::fabs(double{d.world[i]});  // rn57e
    if (k.count <= 3) {
      Kind::One& one = k.one[k.count - 1];
      std::memcpy(one.at, &d.world[12], sizeof one.at);
      for (int row = 0; row < 3; ++row) {
        one.size[row] = std::sqrt(d.world[4 * row] * d.world[4 * row] + d.world[4 * row + 1] * d.world[4 * row + 1] +
                                  d.world[4 * row + 2] * d.world[4 * row + 2]);
      }
      one.light = d.lit ? 0.0f : -1.0f;
      for (int i = 0; d.lit && i < 3; ++i) one.light += d.ambient[i] + d.light_color[i];
      const size_t index = static_cast<size_t>(&d - draws.data());
      if (index < g_flicker_from.size()) one.from = g_flicker_from[index];
    }
  }
  // the frame before this one, between its own neighbors: frames N-2, N-1 and N in a row
  // [acct2-bro] 2026-11-29 fk1: with cod3_debug_frame_kinds every such frame is judged, also past the lines' limit
  // [rexglue-native thread2] 2026-12-01 tr2 (d): a judged frame that spans a level load, or whose list was replaced
  // (a map restart: half the kinds of N-2 gone in N-1 or N; the tracer saw 29k-34k events on such frames), is skipped
  const uint32_t loads_now = g_native_level_loads.load(std::memory_order_relaxed);
  bool tr2_skip = false;
  if (tr2_on && g_in_a_row && frame == g_one_back_frame + 1) {
    size_t kept_odd = 0, kept_now = 0;
    for (const auto& [key, kind] : g_two_back) {
      kept_odd += g_one_back.count(key);
      kept_now += now.count(key);
    }
    tr2_skip = loads_now != tr2::g_loads_one_back || tr2::g_loads_one_back != tr2::g_loads_two_back ||
               (g_two_back.size() >= 20 && (kept_odd * 2 < g_two_back.size() || kept_now * 2 < g_two_back.size()));
    if (tr2_skip) ++tr2::g_skipped;
  }
  if (g_in_a_row && frame == g_one_back_frame + 1 && (g_lines < most || framekinds::On() || tr2_on) && !tr2_skip) {
    int gone = 0, more = 0, relit = 0, kinds = 0, moved = 0;  // rn57e: moved
    std::vector<tr2::Event> tr2_events;  // [rexglue-native thread2] 2026-12-01 tr2: classed after the walk
    std::string text;
    // rn57e: odd, when given, is the kind as the odd frame drew it
    const auto say = [&](uint64_t key, const Kind& kind, const char* what, float before, float middle,
                         const Kind* odd = nullptr) {
      if (++kinds > 6 || g_lines >= most) return;  // [acct2-bro] 2026-11-29 fk1: no text past the lines' limit
      char item[288];
      // [rexglue-native thread2] 2026-12-01 tr2: the key's view byte named, not read as part of the mesh
      const std::string view = tr2_on ? "view " + std::to_string(tr2::ViewOf(key)) + " " : std::string();
      std::snprintf(item, tr2_on ? sizeof item : 256,  // tr2 off: the line as long as rn57a's was
                    "; %smesh %u, texture %u (%s) x%u at %.0f %.0f %.0f%s: %s (%.4g, then %.4g)",
                    view.c_str(), static_cast<uint32_t>(key >> 32) & (tr2_on ? 0xFFFFFFu : 0xFFFFFFFFu),
                    static_cast<uint32_t>(key),
                    TextureName(base, static_cast<uint32_t>(key)).c_str(), kind.count, kind.place[0], kind.place[1],
                    kind.place[2], kind.skinned ? ", skinned" : "", what, before, middle);
      text += item;
      if (kinds <= 3 || odd == &kind) {  // rn57e (the first three kinds of a line); rn59c: and a one-frame kind
        const std::string was = odd == &kind ? std::string() : Describe(base, kind);
        const std::string then = odd ? Describe(base, *odd) : std::string();
        if (!was.empty()) text += " [before: " + was + "]";
        if (!then.empty()) text += " [that frame: " + then + "]";
      }
    };
    for (const auto& [key, before] : g_two_back) {
      const auto after = now.find(key);
      if (after == now.end() || after->second.count != before.count) continue;  // a lasting change, not one frame's
      const auto found = g_one_back.find(key);
      const uint32_t middle = found == g_one_back.end() ? 0 : found->second.count;
      const Kind* odd = found == g_one_back.end() ? nullptr : &found->second;  // rn57e
      if (middle < before.count) {
        gone += static_cast<int>(before.count - middle);
        if (tr2_on)  // tr2: classed after the walk
          tr2_events.push_back({tr2::kFewer, key, &before, odd, before.count - middle,
                                g_surfaces_one_back == g_surfaces_two_back});
        else if (REXCVAR_GET(cod3_debug_flicker_trace) > 0)  // flicker1130
          TraceNote(std::string("fewer | game surfaces ") +
                        (g_surfaces_one_back == g_surfaces_two_back ? "same" : "changed"),
                    framekinds::Of(frame - 1), before.count - middle);
        say(key, before, "fewer for one frame", static_cast<float>(before.count), static_cast<float>(middle), odd);
      } else if (middle > before.count) {
        more += static_cast<int>(middle - before.count);
        if (tr2_on)  // tr2: classed after the walk
          tr2_events.push_back({tr2::kMore, key, &before, odd, middle - before.count,
                                g_surfaces_one_back == g_surfaces_two_back});
        else if (REXCVAR_GET(cod3_debug_flicker_trace) > 0)  // flicker1130
          TraceNote(std::string("more | game surfaces ") +
                        (g_surfaces_one_back == g_surfaces_two_back ? "same" : "changed"),
                    framekinds::Of(frame - 1), middle - before.count);
        say(key, before, "more for one frame", static_cast<float>(before.count), static_cast<float>(middle), odd);
      } else {
        const float scale = std::max(before.light, 0.3f);
        if (std::fabs(found->second.light - before.light) > 0.15f * scale &&
            std::fabs(after->second.light - before.light) < 0.05f * scale) {
          relit += static_cast<int>(before.count);
          say(key, before, "lit differently for one frame", before.light, found->second.light, odd);
          if (TraceOn()) {  // flicker1130: native's path, the game's set, the updates (tr2: and the view, camera)
            const FlickerFrom& o = found->second.one[0].from;
            TraceNote(std::string("lit: ") + (o.light && *o.light ? o.light : "?") + " (before: " +
                          (before.one[0].from.light && *before.one[0].from.light ? before.one[0].from.light : "?") +
                          ") | " + TraceSet(before.one[0].from, o, after->second.one[0].from) +
                          (tr2_on ? " | view " + std::to_string(tr2::ViewOf(key)) + " | " +
                                        tr2::Camera(tr2::ViewOf(key))
                                  : std::string()),
                      framekinds::Of(frame - 1), before.count);
          }
        } else {  // rn57e: or stood elsewhere for one frame (a matrix value sum that jumps and comes back)
          const double jump = std::fabs(found->second.spot - before.spot);
          const double back = std::fabs(after->second.spot - before.spot);
          if (jump > 1.0e-3 * (before.spot + 1.0) && back < 0.25 * jump) {
            ++moved;
            say(key, before, "placed differently for one frame", static_cast<float>(before.spot),
                static_cast<float>(found->second.spot), odd);
          }
        }
      }
    }
    for (const auto& [key, middle] : g_one_back) {  // the kinds that frame alone drew
      if (g_two_back.count(key) || now.count(key)) continue;
      more += static_cast<int>(middle.count);
      say(key, middle, "drawn for one frame only", 0.0f, static_cast<float>(middle.count), &middle);
      if (tr2_on)  // tr2: classed after the walk
        tr2_events.push_back({tr2::kOnce, key, nullptr, &middle, middle.count,
                              g_surfaces_one_back == g_surfaces_two_back});
      else if (REXCVAR_GET(cod3_debug_flicker_trace) > 0)  // flicker1130
        TraceNote(std::string("one frame only | game surfaces ") +
                      (g_surfaces_one_back == g_surfaces_two_back ? "same" : "changed"),
                  framekinds::Of(frame - 1), middle.count);
    }
    if (tr2_on) {  // [rexglue-native thread2] 2026-12-01 tr2: each event's view, camera and mechanism
      trace2::TakeTime takes[3];  // the list sends of N-2, N-1 and N
      bool have[3];
      for (int i = 0; i < 3; ++i) have[i] = trace2::TakeOf(frame - 2 + i, &takes[i]);
      for (const tr2::Event& e : tr2_events) {
        const int view = tr2::ViewOf(e.key);
        const std::string mechanism = tr2::Mechanism(e, tr2_events, have[0] ? &takes[0] : nullptr,
                                                     have[1] ? &takes[1] : nullptr, have[2] ? &takes[2] : nullptr);
        TraceNote(std::string(tr2::kTypes[e.type]) + " | view " + (view < 0 ? std::string("other")
                  : std::to_string(view)) + " | " + tr2::Camera(view) + " | " + mechanism + " | game surfaces " +
                      (e.surfaces_same ? "same" : "changed"),
                  framekinds::Of(frame - 1), e.n);
        tr2::g_period.views[view][e.type] += e.n;
        tr2::g_period.mechanisms[mechanism] += e.n;
      }
      tr2::Judged(frame - 1, have[1] ? &takes[1] : nullptr);
    }
    framekinds::Judged(frame - 1, gone, more, relit, moved);  // [acct2-bro] 2026-11-29 fk1
    TraceSummary(frame - 1);  // flicker1130
    if (kinds && g_lines < most) {  // rn57d: why: the reasons counted differently, the largest changes first
      std::vector<std::pair<int, std::string>> changed;
      const auto count_in = [](const std::unordered_map<std::string, int>& counts, const std::string& key) {
        const auto found = counts.find(key);
        return found == counts.end() ? 0 : found->second;
      };
      const auto note_reason = [&](const std::string& key) {
        const int before = count_in(g_reasons_two_back, key), middle = count_in(g_reasons_one_back, key);
        if (before == middle || key.rfind("(drawn in scene", 0) == 0) return;  // a scene's address changes each frame
        changed.emplace_back(std::abs(middle - before),
                             key + " " + std::to_string(before) + " -> " + std::to_string(middle));
      };
      for (const auto& [key, n] : g_reasons_two_back) note_reason(key);
      for (const auto& [key, n] : g_reasons_one_back) {
        if (!g_reasons_two_back.count(key)) note_reason(key);
      }
      std::sort(changed.begin(), changed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
      text += "; surfaces in the game's lists " + std::to_string(g_surfaces_two_back) + ", " +
              std::to_string(g_surfaces_one_back) + ", " + std::to_string(g_flicker_surfaces) + "; reasons:";
      for (size_t i = 0; i < changed.size() && i < 10; ++i) text += (i ? ", " : " ") + changed[i].second;
      if (changed.empty()) text += " none counted differently";
      ++g_lines;
      REXLOG_INFO("cod3: ngl side: rn57a frame {} alone ({}): {} draws gone, {} more, {} lit differently, {} kinds "
                  "placed differently, in {} kinds of the {} drawn (frames {} and {} agree){}{}",
                  frame - 1, g_quiet ? "the frame after it live" : "the frame after it dumped", gone, more, relit,
                  moved, kinds, g_one_back.size(), frame - 2, frame, text,
                  g_lines == most ? " (no more of these lines)" : "");
    }
  }
  g_in_a_row = frame == g_one_back_frame + 1;
  g_two_back = std::move(g_one_back);
  g_one_back = std::move(now);
  g_one_back_frame = frame;
  g_flicker_frame = frame;
  g_reasons_two_back = std::move(g_reasons_one_back);  // rn57d
  g_reasons_one_back = std::move(g_flicker_reasons);
  g_flicker_reasons.clear();
  g_surfaces_two_back = g_surfaces_one_back;
  g_surfaces_one_back = g_flicker_surfaces;
  // [rexglue-native thread2] 2026-12-01 tr2: the views' hashes and the level loads move down a frame too
  tr2::g_hash_two_back = tr2::g_hash_one_back;
  if (tr2_on)
    tr2::g_hash_one_back = trace2::g_view_hash;
  else
    tr2::g_hash_one_back.fill(0);
  tr2::g_loads_two_back = tr2::g_loads_one_back;
  tr2::g_loads_one_back = loads_now;
}
}  // namespace flicker
#endif

// side119: pictures false is a live frame (cod3_ngl_side_live): drawn, but nothing saved or logged. root is the root
// scene as nglListSend found it (side212: read before the game's nglListSend clears it).
// rn58a: with taken, the list's nodes as they were taken at its own list send (root is not read then).
#if defined(NGL_VK_ZPROBE)
// [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe's log (WEAPON.md 1.3). Each probed frame:
// one line per fragment (up to kZprobeLinesEach) and a summary: fragments, re-passes of the same corners (a camo or
// a multisampled record and a one-sample record whose 1/w agree to 1e-6: the same surface again), of them with other
// depth bits and their largest gap in ulps, the two nearest front surfaces' gap in ulps (the front band's precision,
// WEAPON.md section 2), and the front writer (the nearest one-sample or multisampled front fragment) and whether it
// changed from the last probed frame. A run summary every 600 probed frames and when the probe ends.
namespace zprobe {
constexpr uint32_t kZprobeLinesEach = 24;
struct Totals {
  uint64_t frames = 0, fragments = 0, repasses = 0, z_different = 0, writer_changes = 0, kept_short = 0;
  uint32_t most_ulps = 0;
  uint64_t gap_histogram[6] = {};  // the front gap in ulps: 0, 1, 2-3, 4-15, 16-255, 256 and up
};
Totals g_totals;
uint64_t g_last_frame = 0;
int g_frames_left = -1;  // -1: not started since the switch went on
uint32_t g_last_writer_bits = 0;
bool g_had_writer = false;
bool g_on = false;

uint32_t UlpsApart(float a, float b) {  // both >= 0 (depths): the floats' bit patterns are ordered as the numbers
  uint32_t x, y;
  std::memcpy(&x, &a, sizeof x);
  std::memcpy(&y, &b, sizeof y);
  return x > y ? x - y : y - x;
}
bool InFront(float depth) {  // the gun's band (kFrontDepth's share at the near end)
  return ReversedDepth() ? depth >= FrontStart() : depth <= kFrontDepth;
}
bool Nearer(float a, float b) { return ReversedDepth() ? a > b : a < b; }

void LogTotals(const char* when) {
  const Totals& t = g_totals;
  REXLOG_INFO("cod3: ngl side: weapon zprobe run ({}): {} frames, {} fragments ({} past the buffer), same-corner "
              "re-passes {}, of them z-different {} (most {} ulps), front writer changes {}; front gaps in ulps: "
              "0: {}, 1: {}, 2-3: {}, 4-15: {}, 16-255: {}, 256+: {}",
              when, t.frames, t.fragments, t.kept_short, t.repasses, t.z_different, t.most_ulps, t.writer_changes,
              t.gap_histogram[0], t.gap_histogram[1], t.gap_histogram[2], t.gap_histogram[3], t.gap_histogram[4],
              t.gap_histogram[5]);
}

void Frame(uint64_t frame) {
  const int asked = REXCVAR_GET(cod3_debug_weapon_zprobe);
  if (asked <= 0 || g_frames_left == 0) {
    if (g_on) {
      ngl_vk_debug_zprobe(0, 0, 0, g_shared_device ? 1 : 0);
      g_on = false;
      LogTotals("ended");
    }
    if (asked <= 0) g_frames_left = -1;  // (a new value starts it again)
    return;
  }
  if (g_frames_left < 0) {
    g_frames_left = asked;
    g_totals = Totals{};
    g_had_writer = false;
  }
  const int x = REXCVAR_GET(cod3_debug_weapon_zprobe_x), y = REXCVAR_GET(cod3_debug_weapon_zprobe_y);
  const uint32_t px = x >= 0 ? static_cast<uint32_t>(x) : g_target_width * 62 / 100;
  const uint32_t py = y >= 0 ? static_cast<uint32_t>(y) : g_target_height * 78 / 100;
  ngl_vk_debug_zprobe(1, px, py, g_shared_device ? 1 : 0);  // (the window's device: fragment stores always on)
  g_on = true;
  static std::vector<ngl_vk_zprobe_record> records(NGL_VK_ZPROBE_RECORDS);  // (the drawing thread only)
  uint32_t total = 0;
  uint64_t done = 0;
  const uint32_t count = ngl_vk_zprobe_results(records.data(), NGL_VK_ZPROBE_RECORDS, &total, &done);
  if (!done || done == g_last_frame) return;  // nothing new finished yet
  g_last_frame = done;
  --g_frames_left;
  Totals& t = g_totals;
  ++t.frames;
  t.fragments += count;
  t.kept_short += total - count;
  uint64_t repasses = 0, z_different = 0;
  uint32_t most = 0;
  int writer = -1;
  std::vector<float> front;
  for (uint32_t i = 0; i < count; ++i) {
    const ngl_vk_zprobe_record& r = records[i];
    if (i < kZprobeLinesEach) {
      uint32_t bits;
      std::memcpy(&bits, &r.depth, sizeof bits);
      REXLOG_INFO("cod3: ngl side: weapon zprobe: frame {} px {},{}: kind {} samples {:02X} flags {:08X} tint {:08X} "
                  "z 0x{:08X} ({:.9g}) 1/w {:.7g} front {} at {:.4g} {:.4g} {:.4g}",
                  done, px, py, r.kind, r.samples, r.flags, r.tint, bits, r.depth, r.inverse_w,
                  InFront(r.depth) ? 1 : 0, r.where[0], r.where[1], r.where[2]);
    }
    if (InFront(r.depth) && r.kind != 2) {
      front.push_back(r.depth);
      if (writer < 0 || Nearer(r.depth, records[writer].depth)) writer = static_cast<int>(i);
    }
    if (r.kind == 0) continue;
    for (uint32_t j = 0; j < count; ++j) {  // its one-sample twin: the same surface, by 1/w
      const ngl_vk_zprobe_record& o = records[j];
      if (o.kind != 0 || std::fabs(o.inverse_w - r.inverse_w) > 1e-6f * std::fabs(r.inverse_w)) continue;
      ++repasses;
      const uint32_t ulps = UlpsApart(o.depth, r.depth);
      if (ulps) ++z_different;
      most = std::max(most, ulps);
      break;
    }
  }
  std::sort(front.begin(), front.end());
  front.erase(std::unique(front.begin(), front.end()), front.end());
  uint32_t gap = 0;
  if (front.size() >= 2) {
    // the two nearest distinct front depths: the largest two reversed, the smallest two standard
    gap = ReversedDepth() ? UlpsApart(front[front.size() - 1], front[front.size() - 2])
                          : UlpsApart(front[0], front[1]);
    const int slot = gap == 0 ? 0 : gap == 1 ? 1 : gap < 4 ? 2 : gap < 16 ? 3 : gap < 256 ? 4 : 5;
    ++t.gap_histogram[slot];
  }
  uint32_t writer_bits = 0;
  if (writer >= 0) std::memcpy(&writer_bits, &records[writer].depth, sizeof writer_bits);
  const bool changed = g_had_writer && writer >= 0 && writer_bits != g_last_writer_bits;
  t.writer_changes += changed ? 1 : 0;
  if (writer >= 0) {
    g_last_writer_bits = writer_bits;
    g_had_writer = true;
  }
  t.repasses += repasses;
  t.z_different += z_different;
  t.most_ulps = std::max(t.most_ulps, most);
  REXLOG_INFO("cod3: ngl side: weapon zprobe sum: frame {} px {},{}: fragments {} (GPU counted {}), same-corner "
              "re-passes {}, z-different {} (most {} ulps), front surfaces {}, nearest two {} ulps apart, front "
              "writer z 0x{:08X}{}",
              done, px, py, count, total, repasses, z_different, most, front.size(), gap, writer_bits,
              changed ? " (changed)" : "");
  if (t.frames % 600 == 0) LogTotals("so far");
}
}  // namespace zprobe
#endif

#if defined(COD3_NGL_VK)
// [rexglue-native thread2] 2026-12-15 solids at the send (cod3_native_solids_at_send): a live frame whose solids are
// built beside the game's render job. The sky is drawn first but made last, so its places in the draw list are held
// with draws without a mesh, which ngl_vk passes over; the solids' notes are kept by their index, so it can't move.
void TookJobsProducts(bool own_list);  // beside KeptListNow
class SolidsAtSend {
 public:
  static constexpr size_t kPlaces = 64;  // the most sky layers a frame has, all players' views together (kSkyMaxDraws)

  // The list send's thread, the worker idle: whether the frame about to be posted is built this way.
  void Choose(bool on) {
    on_ = on;
    if (on) gate_.Arm();
  }
  bool On() const { return on_; }
  void Open(bool job_done) { gate_.Open(job_done); }
  bool WaitForJob() { return gate_.Wait(); }

  static void HoldSky(std::vector<ngl_vk_mesh_draw>& draws) { draws.assign(kPlaces, ngl_vk_mesh_draw{}); }

  // The sky into its held places, in its order, right before the solids. Returns how many places stay empty; those get
  // a camera of this frame's, for the steps that compare cameras. A frame without any 3D keeps none of them.
  static size_t PlaceSky(std::vector<ngl_vk_mesh_draw>& draws, const std::vector<ngl_vk_mesh_draw>& sky) {
    const size_t shown = std::min(sky.size(), kPlaces), empty = kPlaces - shown;
    if (!shown && draws.size() == kPlaces) {
      draws.clear();
      return 0;
    }
    std::copy_n(sky.begin(), shown, draws.begin() + empty);
    const ngl_vk_mesh_draw& camera = draws[shown ? empty : kPlaces];
    for (size_t i = 0; i < empty; ++i) {
      std::memcpy(draws[i].world, camera.world, sizeof camera.world);
      std::memcpy(draws[i].view_projection, camera.view_projection, sizeof camera.view_projection);
    }
    return empty;
  }

  // cod3_debug_solids_at_send_check: the solids again, now that the render job is done and the game's thread is held
  // (OnListSent waits for the worker), compared word for word. sun: the walk's start as it was before the early ones.
  static bool CheckThis(uint64_t frame) {
    const int32_t every = REXCVAR_GET(cod3_debug_solids_at_send_check);
    return every > 0 && frame % static_cast<uint64_t>(every) == 0;
  }
  void Check(uint8_t* base, uint64_t frame, const Census& census, const std::vector<ngl_vk_mesh_draw>& early,
             const takepass::SunCarry& sun) {
    static std::vector<ngl_vk_mesh_draw> late;
    sun.PutBack();
    HoldSky(late);
    SolidDraws(base, frame, census, late);
    check_.Compare(frame, early, late, kPlaces);
    check_.Report();
  }

 private:
  bool on_ = false;
  cod3::FrameGate gate_;
  DrawListCheck check_{"solids at send check", "early", "late"};
};
SolidsAtSend g_at_send;
#endif

}  // namespace
}  // namespace cod3::ngl_side
