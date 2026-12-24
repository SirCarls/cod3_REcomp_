// ngl_side/05_material_pass_binding.inc: part 5 of 33 of ngl_side.cpp, 1274 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// rn77a: visit(x, y, z) for each cell that can hold a place within kKeptLightNear of at, in the order the 3 x 3 x 3
// cells around at's own were looked in before (x, then y, then z, each upward). On each axis the span at +-
// kKeptLightNear touches two cells or three (kKeptLightNear is under kKeptLightCell); a cell whose nearest point is
// farther than kKeptLightNear (a corner of the box) is left out. The places found are the same: a place within reach
// lies in one of the cells visited (the 2% margin keeps a place right at the edge). t80's q52: the 27 hash lookups of
// each by-place search were most of FindKeptLight's 1.1 to 1.6 ms a frame.
// [acct2-bro] 2026-11-29 fk2: within `reach` of at (kKeptLightNear, or wider with cod3_native_light_reach_updates)
template <typename Visit>
void ForNearKeptLightCells(const float* at, float reach, Visit&& visit) {
  const float kReach = reach * reach * 1.02f;
  int64_t low[3], high[3];
  for (int i = 0; i < 3; ++i) {
    low[i] = KeptLightCellOf(at[i] - reach);
    high[i] = KeptLightCellOf(at[i] + reach);
  }
  for (int64_t x = low[0]; x <= high[0]; ++x) {
    const float gx = KeptLightAxisGap(at[0], x);
    for (int64_t y = low[1]; y <= high[1]; ++y) {
      const float gy = KeptLightAxisGap(at[1], y);
      if (gx * gx + gy * gy > kReach) continue;
      for (int64_t z = low[2]; z <= high[2]; ++z) {
        const float gz = KeptLightAxisGap(at[2], z);
        if (gx * gx + gy * gy + gz * gz > kReach) continue;
        visit(x, y, z);
      }
    }
  }
}
template <typename Visit>
void ForNearKeptLightCells(const float* at, Visit&& visit) {
  ForNearKeptLightCells(at, kKeptLightNear, std::forward<Visit>(visit));
}
// [rexglue-native] 2026-11-10 rn43a: a pass's values as the game drew an object (cod3_debug_ngl_side_drawn_values).
// For each value block (a shader state's +0x1C), the offsets the native side has read from it (ReadBound notes them,
// up to kDrawnOffsets a block); at each lit draw (KeepModelLight) the block's values at those offsets, four floats each,
// kept by object and block. Under g_model_light_mutex.
// rn43f: a model's first native draw still read its values late (The Mace's mesh 375 at 2103: sun 0.773 for 0.905):
// the native side draws a model some two frames after the game first does, and until its first read no offset was
// noted for the model's block, so the game's first draws of it kept nothing. Now every offset read from any block is
// noted too (g_drawn_offsets_any), and a lit draw keeps its block's values at its own noted offsets and then at
// those, as far as there is room: a block the native side has not read yet has its values kept from its first draw.
// rn43h: rn43f's 24 were too few (its log line: offsets up to +0x1630; St-Bert kept late reads), and rn43g's try,
// the block's first 0x300 bytes kept whole, lost nearly all of them (the blocks are some 6 KB, too much to keep at
// each draw). Now 64 offsets; a block whose own offsets were noted more than kModelLightFrames frames ago keeps only
// its own (since: when its first one was noted).
constexpr uint32_t kDrawnOffsets = 64;  // (rn43f: 24, before 16)
constexpr size_t kMaxDrawnBlocks = 1024;  // blocks whose offsets are noted (all forgotten when full)
constexpr size_t kMaxDrawnValues = 8192;  // objects' kept values; when full, those too old are dropped
// [acct2-bro] 2026-11-21 rn106: the offsets below kOffsetBitsEnd (word-aligned) are kept as bits too (offset / 4),
// so whether one is listed costs one bit, not a walk of up to 64 (DrawnValue's two at each read, KeepModelLight's
// up to 64 x 64 at each keep); any other is looked for in the list, as before
constexpr uint32_t kOffsetBitsEnd = 8192;
struct DrawnOffsets {
  uint64_t since = 0;  // rn43h: the frame its first offset was noted on
  uint32_t count = 0;
  uint32_t offsets[kDrawnOffsets] = {};
  uint64_t bits[kOffsetBitsEnd / 256] = {};  // rn106: bit offset / 4 for each listed offset below kOffsetBitsEnd
  bool Walked(uint32_t offset) const {  // rn106: listed, found as before rn106
    bool known = false;
    for (uint32_t k = 0; k < count; ++k) known = known || offsets[k] == offset;
    return known;
  }
  bool Has(uint32_t offset) const {  // rn106: Walked's answer (every listed offset was added by Add)
    if (offset >= kOffsetBitsEnd || (offset & 3)) return Walked(offset);
    return (bits[offset >> 8] >> ((offset >> 2) & 63)) & 1;
  }
  void Add(uint32_t offset) {  // (the caller checked: count < kDrawnOffsets, and not listed)
    offsets[count++] = offset;
    if (offset < kOffsetBitsEnd && !(offset & 3)) bits[offset >> 8] |= uint64_t{1} << ((offset >> 2) & 63);
  }
};
// [acct2-bro] 2026-11-21 rn106 (debug, with cod3_debug_ngl_side_solid_laps): where the game's thread spends its
// keeps (x190 on the island: KeepModelLight 1.8 ms a frame for 1,400 keeps, ApplyPendingKeeps 0.7, on the thread
// that limits that level's frame). Every 8th keep a thread makes, and every 8th it takes in, is timed by step
// (LogSolidLaps shows the steps' ms a frame times 8); every keep is counted by what it read; and the bits are
// checked against the walks on another 8th (g_offset_bits_differ, g_keep_lists_differ: 0 when they agree).
constexpr int kKeepSteps = 10;  // 0-4 KeepModelLight's, 5-9 ApplyPendingKeeps' (6-9 in StoreKept)
std::atomic<uint64_t> g_keep_step_ns[kKeepSteps];
std::atomic<uint64_t> g_keep_noted{0}, g_keep_settled{0}, g_keep_wanted{0}, g_keep_read{0};
std::atomic<uint64_t> g_drawn_blocks_cleared{0}, g_offset_bits_differ{0}, g_keep_lists_differ{0};
std::atomic<uint64_t> g_drawn_blocks_size{0}, g_drawn_values_size{0}, g_model_lights_size{0};
thread_local uint32_t t_keeps_made = 0, t_keeps_taken = 0;
class KeepSteps {
 public:
  explicit KeepSteps(uint32_t& made) : made_(++made), on_(Laps() && (made_ & 7) == 0) {
    if (on_) at_ = std::chrono::steady_clock::now();
  }
  bool on() const { return on_; }
  bool check() const { return Laps() && (made_ & 7) == 4; }  // another 8th, untimed: the bits checked
  void Step(int step) {
    if (!on_) return;
    const auto now = std::chrono::steady_clock::now();
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - at_).count();
    g_keep_step_ns[step].fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);
    at_ = now;
  }
  KeepSteps(const KeepSteps&) = delete;
  KeepSteps& operator=(const KeepSteps&) = delete;

 private:
  static bool Laps() { return REXCVAR_GET(cod3_debug_ngl_side_solid_laps); }
  uint32_t made_;
  bool on_;
  std::chrono::steady_clock::time_point at_;
};
thread_local KeepSteps* t_store_steps = nullptr;  // rn106: ApplyPendingKeeps' timer, for StoreKept's steps
struct DrawnValues {
  uint64_t frame = 0;  // g_frames when kept
  uint32_t block = 0;  // rn43c: the value block they were read from
  float at[3] = {};    // rn43c: where the model stood (its light's place), when placed
  bool placed = false;
  uint32_t count = 0;
  uint32_t offsets[kDrawnOffsets] = {};
  float values[kDrawnOffsets][4] = {};
};
std::unordered_map<uint32_t, DrawnOffsets> g_drawn_offsets;  // value block -> the offsets read from it
DrawnOffsets g_drawn_offsets_any;  // rn43f: the offsets read from any block (the first kDrawnOffsets different ones)
bool g_drawn_offsets_any_full = false;  // rn43f: one more came when it was full (said once in the log)
std::unordered_map<uint64_t, DrawnValues> g_drawn_values;     // DrawnValuesKey(object, block) -> its values
uint64_t DrawnValuesKey(uint32_t object, uint32_t block) { return uint64_t{object} << 32 | block; }
// [rexglue-native] 2026-11-10 rn43c: the same values kept by where their models stood, for each block (as the lights,
// rn40j): rn43a's The Mace showed models whose light was taken by place, or from their own address's last model (a
// different part by then), with no values kept for their own block, so their sun was read late (0.773, 0.373) on
// those frames. A grid of kKeptLightCell units per block, each cell the last kKeptLightsPerCell models' values.
constexpr size_t kMaxDrawnCells = 8192;  // (block, cell)s kept (all dropped when full)
struct DrawnCell {
  uint32_t objects[kKeptLightsPerCell] = {};
  DrawnValues values[kKeptLightsPerCell];
};
std::unordered_map<uint64_t, DrawnCell> g_drawn_cells;  // DrawnCellKey(block, cell) -> its models' values
uint64_t DrawnCellKey(uint32_t block, int64_t x, int64_t y, int64_t z) {
  return KeptLightCellKey(x, y, z) ^ (uint64_t{block} * 0x9E3779B97F4A7C15ull);  // (each entry names its block)
}
thread_local uint32_t t_lit_values = 0;  // the value block of the pass being drawn (OnPass), 0 when not known
// [rexglue-native] 2026-11-09 rn25c: lit draws in passes that didn't refill the light block, so not kept (OnDraw)
std::atomic<uint64_t> g_light_block_stale_draws{0};
// [rexglue-native] 2026-11-10 rn40h: the Polish infantry's helmets (5931940F174EA055) have no kept light natively
// (rn40g: the helmet object A8B13900's nine rows all 0, the same soldier's head A8B18C40's there), though the GPU's
// helmet draw has the soldier's rows (rn40d: its c21-c23 = the skin draw's c20-c22). To see which passes and draws the
// game gives a helmet's object: WatchDraw names up to kWatchedLightObjects helmet objects whose maps are watched
// (cod3_debug_ngl_side_watch), with their places (object +0x30), and OnPass / OnDraw log what comes for them, and
// OnPass the passes of other objects near them (rn40i: rn40h's first try watched every helmet and spent its lines on
// the ulans', which have their light). Debug only (cod3_debug_ngl_side); written by the native side, read by the
// render job.
constexpr int kWatchedLightObjects = 8;
constexpr float kWatchedNear = 100.0f;  // how near another object's place counts (game units)
struct WatchedLightObjectPlace {
  uint32_t object = 0;
  float at[3] = {};
};
std::mutex g_watched_light_mutex;
WatchedLightObjectPlace g_watched_light_objects[kWatchedLightObjects];  // (g_watched_light_mutex)
std::atomic<int> g_watched_light_count{0};
void WatchLightObject(uint32_t object, const float at[3]) {
  std::lock_guard<std::mutex> lock(g_watched_light_mutex);
  const int count = g_watched_light_count.load(std::memory_order_relaxed);
  for (int k = 0; k < count; ++k) {
    if (g_watched_light_objects[k].object == object) return;
  }
  if (count == kWatchedLightObjects) return;
  g_watched_light_objects[count].object = object;
  for (int i = 0; i < 3; ++i) g_watched_light_objects[count].at[i] = at[i];
  g_watched_light_count.store(count + 1, std::memory_order_relaxed);
}
// 1: a watched object; 2: near one (its place within kWatchedNear; *near the watched one); 0: neither
// (rn43d: "near" is a macro in the Windows headers, so near_one)
int WatchedLightObject(uint32_t object, const float* at, uint32_t* near_one) {
  if (!object || g_watched_light_count.load(std::memory_order_relaxed) == 0) return 0;
  std::lock_guard<std::mutex> lock(g_watched_light_mutex);
  const int count = g_watched_light_count.load(std::memory_order_relaxed);
  for (int k = 0; k < count; ++k) {
    if (g_watched_light_objects[k].object == object) return 1;
  }
  for (int k = 0; at && k < count; ++k) {
    float distance = 0.0f;
    for (int i = 0; i < 3; ++i) {
      const float delta = at[i] - g_watched_light_objects[k].at[i];
      distance += delta * delta;
    }
    if (distance < kWatchedNear * kWatchedNear) {
      if (near_one) *near_one = g_watched_light_objects[k].object;
      return 2;
    }
  }
  return 0;
}
// [rexglue-native] 2026-11-09 rn28: the diffuse textures (their physical base, as a fetch constant holds it) the native
// side draws as the uniforms' fabric, for the host-draw log to find which pixel shader the game draws them with
// (rn27: none of the soldiers' bodies came through the fabric shader 3BA30872B3955C23, only the view model's sleeves).
// Written by the native side, read by the GPU thread; debug only (cod3_debug_ngl_side).
constexpr uint32_t kFabricDiffuseKept = 32;
std::atomic<uint32_t> g_fabric_diffuse[kFabricDiffuseKept];  // (zero as a global)
std::atomic<uint32_t> g_fabric_diffuse_count{0};
std::mutex g_fabric_diffuse_mutex;  // the writers only
void KeepFabricDiffuse(uint32_t physical) {
  if (!physical) return;
  std::lock_guard<std::mutex> lock(g_fabric_diffuse_mutex);
  const uint32_t count = g_fabric_diffuse_count.load(std::memory_order_relaxed);
  for (uint32_t i = 0; i < count; ++i) {
    if (g_fabric_diffuse[i].load(std::memory_order_relaxed) == physical) return;
  }
  if (count == kFabricDiffuseKept) return;
  g_fabric_diffuse[count].store(physical, std::memory_order_relaxed);
  g_fabric_diffuse_count.store(count + 1, std::memory_order_release);
}
// [rexglue-native] 2026-11-09 rn35: the watched color maps (cod3_debug_ngl_side_watch), kept the same way for the
// host-draw log. True when the texture is new to the list (its native draw is logged then).
constexpr uint32_t kWatchedKept = 32;
std::atomic<uint32_t> g_watched_diffuse[kWatchedKept];  // (zero as a global)
std::atomic<uint32_t> g_watched_diffuse_count{0};
std::mutex g_watched_diffuse_mutex;  // the writers only
bool KeepWatchedDiffuse(uint32_t physical) {
  if (!physical) return false;
  std::lock_guard<std::mutex> lock(g_watched_diffuse_mutex);
  const uint32_t count = g_watched_diffuse_count.load(std::memory_order_relaxed);
  for (uint32_t i = 0; i < count; ++i) {
    if (g_watched_diffuse[i].load(std::memory_order_relaxed) == physical) return false;
  }
  if (count == kWatchedKept) return false;
  g_watched_diffuse[count].store(physical, std::memory_order_relaxed);
  g_watched_diffuse_count.store(count + 1, std::memory_order_release);
  return true;
}
// [rexglue-native] 2026-11-10 rn46a: the trees' branch and frond maps (their Direct3D bases), kept the same way for
// the host-draw log of the game's tree draws (host_draws::LogTreeDraws). Debug only.
constexpr uint32_t kTreeMapsKept = 16;
std::atomic<uint32_t> g_tree_maps[kTreeMapsKept];  // (zero as a global)
std::atomic<uint32_t> g_tree_map_count{0};
std::mutex g_tree_maps_mutex;  // the writers only
void KeepTreeMap(uint32_t physical) {
  if (!physical) return;
  std::lock_guard<std::mutex> lock(g_tree_maps_mutex);
  const uint32_t count = g_tree_map_count.load(std::memory_order_relaxed);
  for (uint32_t i = 0; i < count; ++i) {
    if (g_tree_maps[i].load(std::memory_order_relaxed) == physical) return;
  }
  if (count == kTreeMapsKept) return;
  g_tree_maps[count].store(physical, std::memory_order_relaxed);
  g_tree_map_count.store(count + 1, std::memory_order_release);
}
// side188: the lightmapped world's objects whose material has no color map but an environment map and a normal map
// (island's puddles: "island_env" and "water_ripple01_n"), drawn natively in whatever texture comes first (bright
// cyan), for OnDraw to save the game's shaders for them (cod3_debug_ngl_side)
std::mutex g_water_mutex;
std::unordered_set<uint32_t> g_water_objects;

// Every texture a material points to (first 0x60 bytes, and one pointer deep in the first 0x40 bytes of each),
// for the listing: "+14: 1024x512 format 18, +28 -> +04: ...". side164: read through GpuU32: side162's Fuel Plant run
// ended here (cod3_debug_ngl_side on: 5 crash lines, off: 0) reading A539DA48, a pointer one deep whose page the
// guest's 0xA0000000 view doesn't map (side137's grass blades were in the same pages).
std::string MaterialTextures(uint8_t* base, uint32_t material, uint32_t bytes = 0x60) {
  std::string text;
  // [rexglue-native-mem] 2026-11-11: DataU32 below for the material and texture objects (game data)
  auto add = [&](const std::string& where, uint32_t texture) {
    const uint32_t d3d = DataU32(base, texture + kTextureDirect3D);  // [rexglue-native-mem]
    char item[96];
    std::snprintf(item, sizeof item, "%s%s: %08X %ux%u format %u", text.empty() ? "" : ", ", where.c_str(), texture,
                  DataU32(base, texture + kTextureWidth), DataU32(base, texture + kTextureHeight),
                  DataU32(base, d3d + kFetchConstant + 4) & 0x3F);  // [rexglue-native-mem]
    text += item;
  };
  char where[32];
  for (uint32_t at = 0; at < bytes; at += 4) {
    const uint32_t word = DataU32(base, material + at);  // [rexglue-native-mem]
    if (IsTexture(base, word)) {
      std::snprintf(where, sizeof where, "+%02X", at);
      add(where, word);
    } else if (GameData(word) && !(word & 3) && word != material) {  // [rexglue-native-mem] 2026-11-11
      for (uint32_t k = 0; k < 0x80; k += 4) {
        const uint32_t inner = DataU32(base, word + k);  // [rexglue-native-mem]
        if (!IsTexture(base, inner)) continue;
        std::snprintf(where, sizeof where, "+%02X -> +%02X", at, k);
        add(where, inner);
      }
    }
  }
  return text.empty() ? "none" : text;
}

struct Samplers {
  uint32_t color = 0, lightmap = 0;  // NGL textures, 0 for none
  uint32_t looks = 0;                // the set of looks the color map was picked from (side86), 0 for none
  uint32_t env = 0, env_mask = 0;    // side88: a shiny surface's environment map and its specular map
  uint32_t normal = 0;               // side117: its normal map (Normal_Map_Texture, k98_n_Texture, ...)
  uint32_t color_b = 0;              // side195: the terrain's second color map (DiffuseMapB), 0 for none
  // [rexglue-native] 2026-11-09 rn24: the uniforms' fabric (Fabric_Mask_Texture, Normal_Swatch_Texture), 0 for none
  uint32_t fabric_mask = 0, normal_swatch = 0;
  // rn32: the heads' and arms' Noise_Swatch_Texture (c_generic_headsw_s, ...), 0 for none
  uint32_t noise_swatch = 0;
  // rn34: the guns' scratch map (the Springfield's Scratch05_SPEC; never taken as the specular map), 0 for none
  uint32_t scratch = 0;
  // rn36: the vehicles' detail normal map (the tank body's Detail_Texture "v_metal_detail01_n"), 0 for none
  uint32_t detail = 0;
  // rn40e: the helmets' Reflection_Cube_Map_Texture (canyon2), 0 for none
  uint32_t reflection_cube = 0;
  // rn46m: the props' Overlay_Map_Texture (stains), 0 for none
  uint32_t overlay = 0;
};

std::string Lower(const std::string& name) {
  std::string lower;
  for (char c : name) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return lower;
}

// Whether a texture variable's name says it is the color map, in any case: Color_Map_Texture, Diffuse_Texture,
// k98_diffuse_Texture, BSpringfield_diff_Texture, bullet_D_tga_Texture (side47: "_d" as a word is the diffuse).
// side195: the terrain's second layer's color map (its texture variable "DiffuseMapB..."; checked before
// ColorMapName, which would take it for the first's).
bool SecondColorMapName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("diffusemapb") != std::string::npos || lower.find("colormapb") != std::string::npos;
}

bool ColorMapName(const std::string& name) {
  const std::string lower = Lower(name);
  for (const char* word : {"color", "colour", "diff", "albedo"}) {
    if (lower.find(word) != std::string::npos) return true;
  }
  const size_t d = lower.find("_d_");
  return d != std::string::npos || (lower.size() > 2 && lower.compare(lower.size() - 2, 2, "_d") == 0);
}

// Whether a texture variable's name says it is something else (side47: the gun's environment map was taken for its
// color map, so it came out gold).
bool OtherMapName(const std::string& name) {
  const std::string lower = Lower(name);
  for (const char* word : {"env", "reflect", "spec", "normal", "_n_", "mask", "noise", "swatch", "bump", "light"}) {
    if (lower.find(word) != std::string::npos) return true;
  }
  return false;
}

// side88: a shiny surface's maps. The guns (side86's logs) name an environment map (Springfield and the bullets:
// "environment_Texture", "env_map_Texture", 128 x 128 DXT1) and specular maps ("springfield_s_Texture",
// "w_mp40_spec_Texture", "Scratch05_SPEC_Texture"); the first of each is taken. The K98's "reflection_tint" is
// neither.
bool EnvMapName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("environment") != std::string::npos || lower.find("env_map") != std::string::npos ||
         lower.compare(0, 4, "env_") == 0;
}

bool SpecularMapName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("spec") != std::string::npos || lower.find("_s_") != std::string::npos ||
         (lower.size() > 2 && lower.compare(lower.size() - 2, 2, "_s") == 0);
}

// [rexglue-native] 2026-11-09 rn25: where a surface's pixel shader constants come from, as the game itself binds them
// (debug only, once per pass, at most 4). Read from the game's own tables, not guessed: the node's technique (+0x1C)
// holds its passes (+0x0C, 0xE0 bytes each; 0x82143F70 draws the first one when there is one), a pass's compiled
// uploads at +0xDC (made by 0x82155A90), and in them the pixel shader's float constants at +0xC0 (+0x100 is the
// depth-only variant, ReadPassBinding): a SET_CONSTANT packet whose first register x 4 is in +0x1C's low 11 bits, then
// +0x08 vectors of {byte offset into the bases, offset} at +0x20 (0x82155EC0; the bases as ShowGrass reads them:
// slot 1 the state's value block, 2 NGL's globals, 3 0x829118E0, 4 the light block 0x829112A0, 6 0x829124E0). A light
// block offset tells which of 0x82142360's records a constant is (+0x00 the main light, +0x30 the nearest point
// light, +0xF0.. the irradiance rows).
bool GrassReadable(uint32_t a, uint32_t line = std::source_location::current().line());  // [rexglue-native-mem]
std::string InlineName(uint8_t* base, uint32_t at);  // rn41l
std::string DeepName(uint8_t* base, uint32_t at);    // rn41l
void LogPassBinding(uint8_t* base, uint32_t node, const char* what) {
  static std::mutex mutex;
  static std::vector<std::pair<std::string, uint32_t>> seen;  // rn34: at most 4 passes of each kind (was 4 in all)
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  if (!GrassReadable(compiled)) return;
  {
    std::lock_guard<std::mutex> lock(mutex);
    size_t of_kind = 0;
    for (const auto& kept : seen) {
      if (kept.first != what) continue;
      if (kept.second == pass) return;
      ++of_kind;
    }
    if (of_kind >= 4) return;
    seen.emplace_back(what, pass);
  }
  std::string text;
  char item[64];
  for (uint32_t list : {0xC0u, 0x100u}) {
    const uint32_t at = compiled + list;
    const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
    const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
    std::snprintf(item, sizeof item, " | list +%X: %u vectors from register %u:", list, count, first);
    text += item;
    for (uint32_t k = 0; k < count && k < 24 && GrassReadable(rows); ++k) {
      std::snprintf(item, sizeof item, " %u=slot %u+%X", first + k, g::ReadU32(base, rows + 8 * k) / 4,
                    g::ReadU32(base, rows + 8 * k + 4));
      text += item;
    }
  }
  REXLOG_INFO("cod3: ngl side: rn25 {} pass {:08X} (technique {:08X}, {} passes), compiled {:08X}:{}", what, pass,
              technique, g::ReadU32(base, technique + 0x08), compiled, text);
  // [rexglue-native] 2026-11-10 rn41i: a technique of more than one pass (rn41e: the lantern's glass has 2, the first
  // binding no pixel constants): the technique's, the first pass's and its compiled object's words, to find the second
  // pass and the shaders both draw with (debug only: the callers log watched draws)
  const uint32_t passes = g::ReadU32(base, technique + 0x08);
  // rn41p: and a watched draw's technique of one pass too (rn41o: the lanterns' flames, "flames", are a node of their
  // own, drawn by the game's 1DF1E9465C1429B4 strip)
  const bool watched_one = passes == 1 && std::strncmp(what, "watched", 7) == 0;
  if ((passes > 1 || watched_one) && passes < 8 && GrassReadable(technique + 0x40) && GrassReadable(pass + 0x100) &&
      GrassReadable(compiled + 0x40)) {
    REXLOG_INFO("cod3: ngl side: rn41i {} technique {:08X}: {}", what, technique, Words(base, technique, 16));
    REXLOG_INFO("cod3: ngl side: rn41i {} first pass {:08X}: {} | +C0: {}", what, pass, Words(base, pass, 16),
                Words(base, pass + 0xC0, 16));
    REXLOG_INFO("cod3: ngl side: rn41i {} its compiled {:08X}: {}", what, compiled, Words(base, compiled, 16));
    // rn41k: every pass (rn41i: the second starts 0xE0 after the first, its words begin as the first's do; 0x82143F70
    // draws a technique of more passes one pass after another through 0x8213C9F8, without the per-light loop), each
    // with its compiled uploads' four lists (+0x80 and +0x140 the vertex shader's, +0xC0 and +0x100 the pixel
    // shader's; decoded as above)
    auto lists = [base](uint32_t uploads) {
      std::string text;
      char item[64];
      for (uint32_t list : {0x80u, 0xC0u, 0x100u, 0x140u}) {
        const uint32_t at = uploads + list;
        const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
        const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
        std::snprintf(item, sizeof item, " | list +%X: %u vectors from register %u:", list, count, first);
        text += item;
        for (uint32_t k = 0; k < count && k < 24 && GrassReadable(rows); ++k) {
          std::snprintf(item, sizeof item, " %u=slot %u+%X", first + k, g::ReadU32(base, rows + 8 * k) / 4,
                        g::ReadU32(base, rows + 8 * k + 4));
          text += item;
        }
      }
      return text;
    };
    for (uint32_t p = 0; p < passes; ++p) {
      const uint32_t at = pass + 0xE0 * p;
      if (!GrassReadable(at + 0xE0)) break;
      const uint32_t uploads = g::ReadU32(base, at + 0xDC);
      REXLOG_INFO("cod3: ngl side: rn41k {} pass {} {:08X}: {} | +C0: {} | compiled {:08X}{}", what, p + 1, at,
                  Words(base, at, 16), Words(base, at + 0xC0, 8), uploads,
                  GrassReadable(uploads + 0x180) ? ": " + Words(base, uploads, 16) + lists(uploads)
                                                 : std::string(" (not yet)"));
    }
    // rn41l: where the second pass's map and time come from. rn41k: the lantern glass's second pass is the game's
    // 1DF1E9465C1429B4, an 8-frame strip played at 24 a second (frame floor(c16.x x 24 + 0.5), 1/8 of the width
    // each; c16.x 42.54 at that draw) read from tf1 = 11A44000, which is not among the material's samplers. Logged:
    // the node's shader state's parameters (+0x34, next +0x0C, code +0x10, value +0x14; COD3-NGL-MAP.md) by name,
    // each value's first floats or the texture it is or points to (its physical base, as the host-draw log shows
    // them); each pass's +0xD8 words and the textures they or one pointer deep point to; the scene's time (+0x420)
    // [rexglue-native-mem] 2026-11-11: DataU32 in this block for the texture objects and passes (game data)
    auto texture_text = [base](uint32_t texture) {
      const GameTexture found(base, texture);
      char item[160];
      std::snprintf(item, sizeof item, "texture %08X %ux%u at %08X/%u flags %X \"%s\"", texture,
                    found.Width(), found.Height(), found.Page(), found.Format(), found.Flags(),
                    found.Name("-").c_str());
      return std::string(item);
    };
    const uint32_t state = g::ReadU32(base, node + 0x18);
    uint32_t parameter = GrassReadable(state) ? g::ReadU32(base, state + 0x34) : 0;
    std::string text;
    for (int k = 0; k < 32 && Pointer(parameter) && Readable(parameter); ++k) {
      const uint32_t value = g::ReadU32(base, parameter + 0x14);
      const uint32_t inner = Pointer(value) && Readable(value) ? g::ReadU32(base, value) : 0;
      std::string shown;
      if (IsTexture(base, value)) {
        shown = texture_text(value);
      } else if (IsTexture(base, inner)) {
        shown = "-> " + texture_text(inner);
      } else if (Pointer(value) && Readable(value + 12)) {
        char item[96];
        std::snprintf(item, sizeof item, "(%g %g %g %g)", g::ReadF32(base, value), g::ReadF32(base, value + 4),
                      g::ReadF32(base, value + 8), g::ReadF32(base, value + 12));
        shown = item;
      } else {
        shown = "-";
      }
      char head[96];
      std::snprintf(head, sizeof head, " | %s code %02X value %08X ", DeepName(base, parameter).c_str(),
                    g::ReadU32(base, parameter + 0x10), value);
      text += head + shown;
      parameter = g::ReadU32(base, parameter + 0x0C);
    }
    const uint32_t scene = g::ReadU32(base, kCurrentScene);
    REXLOG_INFO("cod3: ngl side: rn41l {} state {:08X}, scene time {}; parameters:{}", what, state,
                Pointer(scene) && Readable(scene + 0x420) ? g::ReadF32(base, scene + 0x420) : -1.0f, text);
    for (uint32_t p = 0; p < passes; ++p) {
      const uint32_t at = pass + 0xE0 * p;
      if (!GrassReadable(at + 0xE0)) break;
      const uint32_t block = g::ReadU32(base, at + 0xD8);
      if (!GrassReadable(block + 0x40)) continue;
      std::string found;
      for (uint32_t w = 0; w < 0x40; w += 4) {
        const uint32_t word = g::ReadU32(base, block + w);
        if (IsTexture(base, word)) {
          found += " +" + std::to_string(w) + ": " + texture_text(word);
        } else if (Readable(word) && Readable(word + 0x40)) {  // rn41n: both ends, read through the GPU view
          for (uint32_t k = 0; k < 0x40; k += 4) {
            const uint32_t deeper = DataU32(base, word + k);  // [rexglue-native-mem]
            if (IsTexture(base, deeper)) found += " +" + std::to_string(w) + "->+" + std::to_string(k) + ": " +
                                                  texture_text(deeper);
          }
        }
      }
      REXLOG_INFO("cod3: ngl side: rn41l {} pass {} +D8 {:08X}: {} | textures:{}", what, p + 1, block,
                  Words(base, block, 16), found.empty() ? std::string(" none") : found);
      // rn41m: rn41l found no NGL texture there (and the shader state has only world and worldit; the second pass's
      // c16.x is the scene's time, 43.0884 both). +D8 holds {B1D80458, 6, a list}: the first word's and the list's
      // words, and any Direct3D texture (a fetch constant of type 2 at +0x1C) or NGL texture they or one pointer deep
      // hold, with its physical base (the second pass's map is at 11A44000, the first's at 11C80000).
      // rn41n: only through Readable (the physical views and the image) and GpuU32: rn41m's GrassReadable let a word
      // at 0x70203D3C through (its 0x40000000-0x80000000 allowance), unmapped, and the ngl worker crashed there
      auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
      // [rexglue-native-mem] 2026-11-11: DataU32 below (passes, lists, Direct3D headers: game data)
      auto is_d3d = [base, safe](uint32_t d3d) {
        return safe(d3d, 0x40) && (DataU32(base, d3d + kFetchConstant) & 3) == 2;  // [rexglue-native-mem]
      };
      auto d3d_text = [base](uint32_t d3d) {
        const uint32_t word1 = DataU32(base, d3d + kFetchConstant + 4);  // [rexglue-native-mem]
        char item[64];
        std::snprintf(item, sizeof item, "d3d %08X at %08X/%u", d3d, TexturePage(word1), word1 & 0x3F);
        return std::string(item);
      };
      const uint32_t head = safe(block, 0x0C) ? DataU32(base, block) : 0;  // [rexglue-native-mem]
      const uint32_t list = safe(block, 0x0C) ? DataU32(base, block + 8) : 0;  // [rexglue-native-mem]
      std::string d3ds;
      char where[48];
      for (uint32_t from : {head, list}) {
        if (!safe(from, 0xC0)) continue;
        for (uint32_t w = 0; w < 0xC0; w += 4) {
          const uint32_t word = DataU32(base, from + w);  // [rexglue-native-mem]
          std::snprintf(where, sizeof where, " %08X+%02X: ", from, w);
          if (IsTexture(base, word)) {
            d3ds += where + texture_text(word);
          } else if (is_d3d(word)) {
            d3ds += where + d3d_text(word);
          } else if (word != from && safe(word, 0x40)) {
            for (uint32_t k = 0; k < 0x40; k += 4) {
              const uint32_t deeper = DataU32(base, word + k);  // [rexglue-native-mem]
              std::snprintf(where, sizeof where, " %08X+%02X->+%02X: ", from, w, k);
              if (IsTexture(base, deeper)) {
                d3ds += where + texture_text(deeper);
              } else if (is_d3d(deeper)) {
                d3ds += where + d3d_text(deeper);
              }
            }
          }
        }
      }
      REXLOG_INFO("cod3: ngl side: rn41m {} pass {} +D8's {:08X}: {} | its list {:08X}: {} / {} / {} | textures:{}", what,
                  p + 1, head, safe(head, 0x40) ? Words(base, head, 16) : std::string("-"), list,
                  safe(list, 0xC0) ? Words(base, list, 16) : std::string("-"),
                  safe(list, 0xC0) ? Words(base, list + 0x40, 16) : std::string("-"),
                  safe(list, 0xC0) ? Words(base, list + 0x80, 16) : std::string("-"),
                  d3ds.empty() ? std::string(" none") : d3ds);
    }
    // rn41o: rn41n found the +0xD8 lists to be the effect's own pass texts (pass 1 "CullMode = CW; ...", pass 2
    // "CullMode = CCW; ..."; the effect standard_7_1), with no texture. Logged now, still looking for pass 2's map
    // (11A44000), and read only through Readable and the GPU view (rn41m):
    //   - each pass's text, as characters (up to 0x280 bytes; anything not printable as '|');
    //   - the material (node +0x14) as the fastfile lays one out (cod3-formats.md: +0x14 the effect, +0x24 the
    //     parameter count, +0x28 a table of 0x24-byte entries: +0x00 the name, +0x10 the type, 11 a texture, +0x14
    //     the value, whose first field is the TEX), its first words, and each entry;
    //   - the shader state's effect objects (+0x20, +0x24): any NGL or Direct3D texture in their first 0x100 bytes or
    //     one pointer deep.
    {
      auto safe_at = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
      // [rexglue-native-mem] 2026-11-11: DataU32 below (passes, materials, states: game data)
      auto d3d_is = [base, safe_at](uint32_t d3d) {
        return safe_at(d3d, 0x40) && (DataU32(base, d3d + kFetchConstant) & 3) == 2;  // [rexglue-native-mem]
      };
      auto d3d_line = [base](uint32_t d3d) {
        const uint32_t word1 = DataU32(base, d3d + kFetchConstant + 4);  // [rexglue-native-mem]
        char item[64];
        std::snprintf(item, sizeof item, "d3d %08X at %08X/%u", d3d, TexturePage(word1), word1 & 0x3F);
        return std::string(item);
      };
      for (uint32_t p = 0; p < passes; ++p) {
        const uint32_t at = pass + 0xE0 * p;
        const uint32_t block = safe_at(at, 0xE0) ? DataU32(base, at + 0xD8) : 0;  // [rexglue-native-mem]
        const uint32_t list = safe_at(block, 0x0C) ? DataU32(base, block + 8) : 0;  // [rexglue-native-mem]
        if (!safe_at(list, 0x280)) continue;
        std::string chars;
        for (uint32_t i = 0; i < 0x280; ++i) {
          const uint32_t word = DataU32(base, list + (i & ~3u));  // [rexglue-native-mem]
          const char c = static_cast<char>((word >> (8 * (3 - (i & 3)))) & 0xFF);  // big-endian bytes
          chars += c >= 0x20 && c < 0x7F ? c : '|';
        }
        REXLOG_INFO("cod3: ngl side: rn41o {} pass {} text: {}", what, p + 1, chars);
      }
      const uint32_t material = safe_at(node, 0x18) ? DataU32(base, node + 0x14) : 0;  // [rexglue-native-mem]
      if (safe_at(material, 0x60)) {
        const uint32_t count = DataU32(base, material + 0x24), table = DataU32(base, material + 0x28);
        std::string entries;
        for (uint32_t k = 0; k < count && k < 16 && safe_at(table + 0x24 * k, 0x24); ++k) {
          const uint32_t entry = table + 0x24 * k;
          const uint32_t name = DataU32(base, entry), type = DataU32(base, entry + 0x10);  // [rexglue-native-mem]
          const uint32_t value = DataU32(base, entry + 0x14);  // [rexglue-native-mem]
          const uint32_t first = safe_at(value, 4) ? DataU32(base, value) : 0;  // [rexglue-native-mem]
          std::string shown;
          if (IsTexture(base, first)) {
            shown = texture_text(first);
          } else if (IsTexture(base, value)) {
            shown = texture_text(value);
          } else if (safe_at(value, 0x10)) {
            shown = Words(base, value, 4);
          } else {
            shown = "-";
          }
          char head[160];
          std::snprintf(head, sizeof head, " | %u \"%s\" type %u value %08X: ", k,
                        safe_at(name, 8) ? InlineName(base, name + 4).c_str() : "-", type, value);
          entries += head + shown;
        }
        REXLOG_INFO("cod3: ngl side: rn41o {} material {:08X}: {} / {}; {} parameters at {:08X}:{}", what, material,
                    Words(base, material, 16), Words(base, material + 0x40, 8), count, table, entries);
      }
      for (uint32_t field : {0x20u, 0x24u}) {
        const uint32_t object = safe_at(state, 0x28) ? DataU32(base, state + field) : 0;  // [rexglue-native-mem]
        if (!safe_at(object, 0x100)) continue;
        std::string found;
        char where[48];
        for (uint32_t w = 0; w < 0x100; w += 4) {
          const uint32_t word = DataU32(base, object + w);  // [rexglue-native-mem]
          std::snprintf(where, sizeof where, " +%02X: ", w);
          if (IsTexture(base, word)) {
            found += where + texture_text(word);
          } else if (d3d_is(word)) {
            found += where + d3d_line(word);
          } else if (word != object && safe_at(word, 0x40)) {
            for (uint32_t k = 0; k < 0x40; k += 4) {
              const uint32_t deeper = DataU32(base, word + k);  // [rexglue-native-mem]
              std::snprintf(where, sizeof where, " +%02X->+%02X: ", w, k);
              if (IsTexture(base, deeper)) {
                found += where + texture_text(deeper);
              } else if (d3d_is(deeper)) {
                found += where + d3d_line(deeper);
              }
            }
          }
        }
        REXLOG_INFO("cod3: ngl side: rn41o {} state +{:02X} {:08X}: {} | textures:{}", what, field, object,
                    Words(base, object, 16), found.empty() ? std::string(" none") : found);
      }
    }
  }
}

// side117: a normal map's name (the gun's pixel shader CDBAC6026B525050 samples "Normal_Map"; the materials name
// theirs Normal_Map_Texture, k98_n_Texture, ..._nrm_...; hd-correctness's survey: normalmap_texture, DXT5).
// [acct2-bro] 2026-11-14 rn93a: and "_norm" as a word's start: the BAR's wood (the K98 shader's samplers on
// w_us_bar_*: k98_Norm_Texture "w_us_bar_n", k98_diffuse_Texture, k98_Spec_Texture) was drawn with its color map
// alone, its normal map taken for nothing and so its specular map unused too (t126's census). "_norm" is in no
// other sampler name of the island's census but the ones "normal" already takes.
// [acct2-bro] 2026-11-22 rn110a: "_n" with a number and then "_" or the end ("shotgun_N1_Texture": the trench
// shotgun's second metal material in multiplayer names its normal map so, beside "Shotgun_N_Sampler"'s; taken for
// no normal map, its pass was never asked whether it is a gun metal's). Lower case in.
bool NumberedNormalName(const std::string& lower) {
  for (size_t at = lower.find("_n"); at != std::string::npos; at = lower.find("_n", at + 1)) {
    size_t i = at + 2;
    while (i < lower.size() && lower[i] >= '0' && lower[i] <= '9') ++i;
    if (i > at + 2 && (i == lower.size() || lower[i] == '_')) return true;
  }
  return false;
}
bool NormalMapName(const std::string& name) {
  const std::string lower = Lower(name);
  if (lower.find("swatch") != std::string::npos) return false;  // [rexglue-native] rn24: a detail swatch isn't it
  return lower.find("normal") != std::string::npos || lower.find("_n_") != std::string::npos ||
         lower.find("nrm") != std::string::npos || lower.find("bump") != std::string::npos ||
         lower.find("_norm") != std::string::npos ||  // [acct2-bro] 2026-11-14 rn93a
         (REXCVAR_GET(cod3_debug_ngl_side_rn110) && NumberedNormalName(lower)) ||  // [acct2-bro] rn110a
         (lower.size() > 2 && lower.compare(lower.size() - 2, 2, "_n") == 0);
}

// [rexglue-native] 2026-11-09 rn24: the uniforms' fabric maps (rn21's survey: the soldiers' body materials name
// Fabric_Mask_Texture, Normal_Map_Texture, Normal_Swatch_Texture, Diffuse_Map_Texture and Specular_Map_Texture; the
// heads' Noise_Swatch_Texture is another shader's and not a normal swatch)
bool FabricMaskName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("fabric") != std::string::npos && lower.find("mask") != std::string::npos;
}

bool NormalSwatchName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("swatch") != std::string::npos && lower.find("normal") != std::string::npos;
}

// rn32: the skin's detail map (the heads' Noise_Swatch_Texture; the arms' too, whose shader isn't the heads')
bool NoiseSwatchName(const std::string& name) {
  const std::string lower = Lower(name);
  return lower.find("swatch") != std::string::npos && lower.find("noise") != std::string::npos;
}

// [rexglue-native] 2026-11-09 rn34: the guns' scratch map (the Springfield's Scratch05_SPEC, which also says "spec")
bool ScratchName(const std::string& name) { return Lower(name).find("scratch") != std::string::npos; }

// [rexglue-native] 2026-11-09 rn36: the vehicles' detail normal map (the tank body's Detail_Texture; the lightmapped
// world's DetailMap_Texture says it too, but those draws are lightmapped and never take it)
bool DetailName(const std::string& name) { return Lower(name).find("detail") != std::string::npos; }

// [rexglue-native] 2026-11-10 rn46m: the props' "Overlay_Map_Texture" (stains: "wood$misc_crate_a_a",
// "wood$ammo_box_stain03a_a"); never the color map
bool OverlayName(const std::string& name) { return Lower(name).find("overlay") != std::string::npos; }

// [rexglue-native] 2026-11-10 rn40e: the soldiers' helmets' Reflection_Cube_Map_Texture (canyon2): not taken as an
// environment map (EnvMapName), which would draw them shiny; kept apart for the helmets' shader (ReadLensPass)
bool ReflectionCubeName(const std::string& name) {
  return Lower(name).find("reflection_cube") != std::string::npos;
}

// side49: a soldier's color sampler can hold a set of looks instead of one texture (its uniform or head; the set is
// named at +0x10, "c_..._ng_body_text"): +0x24 how many, +0x28 where the list is (right after the set), unused
// entries the image's default texture (not an NGL texture). Which look a soldier wears isn't read yet, so the first
// one is taken; until now these were drawn in their placeholder tint, which made the uniforms white.
constexpr uint32_t kLookCount = 0x24;
constexpr uint32_t kLookList = 0x28;
constexpr uint32_t kMaxLooks = 16;
uint32_t FirstLook(uint8_t* base, uint32_t set) {
  if (!Readable(set) || !Readable(set + kLookList)) return 0;
  const uint32_t count = g::ReadU32(base, set + kLookCount), looks = g::ReadU32(base, set + kLookList);
  if (count == 0 || count > kMaxLooks) return 0;
  for (uint32_t k = 0; k < count && Readable(looks + 4 * k); ++k) {
    const uint32_t texture = g::ReadU32(base, looks + 4 * k);
    if (IsTexture(base, texture)) return texture;
  }
  return 0;
}

// side86: which look a soldier wears, as the game picks it. A set of looks is an animated NGL texture (flag 4 at +0x18,
// its frames the looks), and the game draws frame F mod count of it: 0x82155000 binds a material's samplers so
// (0x8213EB90 does the same for a single texture). F is set for each surface just before, by 0x820D48F0: from the
// object's render parameters (object +0x84: a 64-bit mask, then a word for each parameter, parameter n at +4 (n + 2))
// when the texture-frame parameter's bit is set (its number is kept at 0x8290F2A4 when the parameters are registered),
// else the scene's own frame (scene +0x424).
constexpr uint32_t kObjectRenderParameters = 0x84;
constexpr uint32_t kSceneTextureFrame = 0x424;
#if defined(COD3_MP)
constexpr uint32_t kTextureFrameParameter = 0x82A8C1B8;  // cod3mp's (mp/globals_sp_to_mp.tsv: 5 of 5 uses)
#else
constexpr uint32_t kTextureFrameParameter = 0x8290F2A4;
#endif
constexpr uint32_t kMaxFrames = 256;

struct TextureFrame {
  uint32_t value = 0;
  bool own = false;  // from the object's render parameters (else the scene's frame)
};

TextureFrame FrameFor(uint8_t* base, uint32_t scene, uint32_t object) {
  TextureFrame frame;
  if (Readable(scene + kSceneTextureFrame)) frame.value = g::ReadU32(base, scene + kSceneTextureFrame);
  const uint32_t bit = g::ReadU32(base, kTextureFrameParameter);  // a global of the image
  const uint32_t parameters =
      Readable(object + kObjectRenderParameters) ? g::ReadU32(base, object + kObjectRenderParameters) : 0;
  if (bit >= 64 || !Readable(parameters) || !Readable(parameters + 4 * (bit + 2))) return frame;
  const uint64_t mask = uint64_t{g::ReadU32(base, parameters)} << 32 | g::ReadU32(base, parameters + 4);
  if ((mask >> bit) & 1) {
    frame.value = g::ReadU32(base, parameters + 4 * (bit + 2));
    frame.own = true;
  }
  return frame;
}

// The look a set's frame picks (frames[F mod count], as 0x82155000 takes it), or the first look that is a texture when
// that entry isn't one (an unused entry) or the set isn't flagged animated; 0 when there is none.
uint32_t LookFor(uint8_t* base, uint32_t set, uint32_t frame) {
  if (!Readable(set) || !Readable(set + kLookList)) return 0;
  if (!(g::ReadU32(base, set + kTextureFlags) & kTextureAnimated)) return FirstLook(base, set);
  const uint32_t count = g::ReadU32(base, set + kLookCount), looks = g::ReadU32(base, set + kLookList);
  if (count == 0 || count > kMaxFrames || !Readable(looks + 4 * (frame % count))) return FirstLook(base, set);
  const uint32_t texture = g::ReadU32(base, looks + 4 * (frame % count));
  return IsTexture(base, texture) ? texture : FirstLook(base, set);
}

std::string InlineName(uint8_t* base, uint32_t at);

// side156: whether a texture handed under the lightmap's parameter is a lightmap. The world's are named lm0001 and so
// on; the vehicles' materials hand a detail normal map there ("v_metal_detail01_n", side155's survey), which taken as
// their light turned the jeeps and the trucks' insides near white. A texture whose own name says it is a normal,
// color, specular or detail map isn't one.
bool LightmapTextureByName(uint8_t* base, uint32_t name);

bool LightmapTexture(uint8_t* base, uint32_t texture) {
  if (!IsTexture(base, texture) || !GameData(texture)) return false;  // [rexglue-native-mem] 2026-11-11
  const uint32_t name = g::ReadU32(base, texture + kTextureName);
  if (!Pointer(name) || !Readable(name)) return true;
  static thread_local TextAnswers<bool> answers;  // side208
  return answers.Of(base, texture, name, [&] { return LightmapTextureByName(base, name); });
}

bool LightmapTextureByName(uint8_t* base, uint32_t name) {
  const std::string lower = Lower(InlineName(base, name + 4));
  const size_t size = lower.size();
  if (lower.find("detail") != std::string::npos) return false;
  for (const char* end : {"_n", "_c", "_s", "_d"}) {
    if (size > 2 && lower.compare(size - 2, 2, end) == 0) return false;
  }
  return true;
}

// A shader state's parameter list (node +0x18, the list at +0x34), for the first states seen: each parameter's
// semantic code, a name if one is found, its first words, and the four floats where its value goes (0x82142F20 fills
// them on each pass, so these are the game's last), to find FogColor and the lights' values:
// "state S parameter K: code C, value at V (a b c d), name N, words ...".
constexpr uint32_t kNodeShaderState = 0x18;
constexpr uint32_t kStateParameters = 0x34;
constexpr uint32_t kParameterNext = 0x0C;
constexpr uint32_t kParameterCode = 0x10;

// [rexglue-native] 2026-11-09 rn30: which of the game's two uniform shaders draws a fabric pass, from that pass's own
// binding (LogPassBinding's tables; rn28): the view model's sleeves (3BA30872B3955C23) take the irradiance rows (the
// light block's +0xF0) from c18; the soldiers' own uniforms (21168F53BCF9D156) from c19, with c30 COD_SHADOW_FARZ and
// c31 COD_SHADOW_GREYLEVEL from the state's value block (slot 1: the state's +0x1C). Read for each draw, as the game
// reads them; when the pass can't be read the draw stays the view model's kind.
// rn31: and the sun as the pass binds it: __1_COD_SHADOW_PROJCOLOR_cmn (the state's +0x6B0: 3BA30872's c27,
// 21168F53's c29) and position_Light0 (+0x5F0: 21168F53's c28, the place the sun is taken from, about 2000 units from
// the soldier). rn30's log: the native sun of the near soldier's uniform (diffuse B4190000) was its light set's
// (0.373 0.358 0.309, the scene's sun / 2.4 x the light grid's share) where the game's c29 was 0.905 0.868 0.749.
// rn32: the soldiers' skin (the heads: 3949D29E09A78AA1, rows from c20) is told apart the same way. Each value is
// read from the register its shader reads it from, as the pass binds that register: the value block's layout is the
// state's own (rn32's skin pass binds c33 position_Light0 +0x5D0, c34 PROJCOLOR +0x690, c35 COD_SHADOW_FARZ +0xA40,
// c36 COD_SHADOW_GREYLEVEL +0xB00, each 0x20 below the uniforms' state's).
// where the irradiance rows (the light block's +0xF0) start: c18 the view model's sleeves (3BA30872B3955C23), c19 the
// soldiers' uniforms (21168F53BCF9D156, and ADC02DCE4FDC9253), c20 their skin
constexpr uint32_t kRowsViewModelFabric = 18;
constexpr uint32_t kRowsSoldierFabric = 19;
constexpr uint32_t kRowsSoldierSkin = 20;
// the registers each of those shaders reads the sun's place and color, COD_SHADOW_FARZ and COD_SHADOW_GREYLEVEL from
// (from their microcode, rn9/dump; 0: it has none)
struct SunRegisters {
  uint32_t rows, place, color, farz, grey;
};
constexpr SunRegisters kSunRegisters[] = {
    {kRowsViewModelFabric, 0, 27, 0, 0},  // 3BA30872B3955C23
    {kRowsSoldierFabric, 28, 29, 30, 31},  // 21168F53BCF9D156
    {kRowsSoldierSkin, 33, 34, 35, 36},    // 3949D29E09A78AA1
};
struct FabricPass {
  bool third_person = false;  // the soldiers' uniforms (rows from c19)
  bool skin = false;          // rn32: the soldiers' skin (rows from c20)
  float shadow_fade = 0.0f;   // COD_SHADOW_FARZ's x
  float shadow_floor = 0.0f;  // COD_SHADOW_GREYLEVEL's x
  bool sun_bound = false;     // rn31: the pass binds PROJCOLOR (as read: the caller checks it)
  float sun_color[3] = {};
  bool sun_placed = false;    // and position_Light0
  float sun_place[3] = {};
};
// rn34: a pass's pixel shader constants as the pass binds them (LogPassBinding's table: node +0x1C technique, +0x0C its
// first pass, pass +0xDC compiled, the pixel shader's float constants at +0xC0), register by register: the slot (0:
// none) and offset each is filled from, the register the irradiance rows (the light block's +0xF0) start at, and the
// state's value block (slot 1: the state's +0x1C; 0 when it can't be read). ok: the table was read.
struct PassBinding {
  static constexpr uint32_t kMaxRegisters = 64;
  uint32_t slot[kMaxRegisters] = {}, offset[kMaxRegisters] = {};
  uint32_t rows_at = 0;
  uint32_t values = 0;
  uint32_t state = 0;  // [thread2 staleblock] the shader state the values are (+0x1C), for its per-pass list
  bool ok = false;
};
// The technique the game draws a node with
uint32_t DrawnTechnique(uint8_t* base, uint32_t node) {
  return GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
}
// [clock-effects-audit] 2026-12-22: the same registers from the level file's own table of the pass, which the game
// makes the compiled list from when it first draws the pass (pass_constant_table.inc)
bool ListFromPassTable(uint8_t* base, uint32_t pass, PassBinding* into);
// The registers of a pass the game has drawn, from its compiled list
void ListFromCompiledPass(uint8_t* base, uint32_t compiled, PassBinding* into) {
  // [rexglue-native thread2 helper] 2026-11-25 byname: +0xC0 is right for every draw read here. 0x82155A90 builds the
  // pass's lists from its four tables: pass +0x90 -> compiled +0x80 (vertex), +0xB0 -> +0xC0 (pixel: the shader object
  // at pass +0xB4), +0xA0 -> +0x140 (a second vertex shader), +0xC0 -> +0x100 (a second pixel shader, pass +0xC4).
  // 0x82154C08, which 0x821563A8 (the pass's upload, via 0x82140080) and 0x82155D58 (its shaders) ask, picks +0x100 and
  // pass +0xC4 only when the scene being drawn has no color target ([0x8290E9AC]+0x328, kSceneColorTarget, is 0) and
  // pass +0xD0 is 2; a pass whose +0xD0 is 1 isn't drawn at all then (0x82140FD8). Every other case takes +0xC0 with
  // pass +0xB4, and the draws shown natively come from scenes with a color target (the shadow casters' scenes have a
  // depth target only; rn43b: a scene with no target is never shown as the world), so the old rn25 comment's "+0x100
  // for the unlit variant" was the comment's mistake, not the code's: +0x100 is the depth-only variant. (0x82156810
  // also draws a pass's +0x100 list a second time when the scene's byte +5 is set, +0xD0 is 2 and +0xC4 isn't 0: a
  // second draw the native side doesn't make.) PassConstantRegister reads the same pass +0xB4 shader's names, so the
  // two agree.
  const uint32_t at = compiled + 0xC0;  // the pixel shader's float constants (LogPassBinding)
  const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
  const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;  // from 256: the pixel shader's c0
  for (uint32_t k = 0; k < count && k < 32 && GrassReadable(rows + 8 * k); ++k) {
    const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
    const uint32_t constant = first + k - 256;
    if (constant >= PassBinding::kMaxRegisters) continue;
    into->slot[constant] = slot;
    into->offset[constant] = offset;
    if (slot == 4 && offset == 0xF0) into->rows_at = constant;
  }
}
// A technique's first pass, with the values of the node's state
PassBinding TechniqueBinding(uint8_t* base, uint32_t node, uint32_t technique) {
  PassBinding out;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass)) return out;
  const uint32_t compiled = g::ReadU32(base, pass + 0xDC);
  if (compiled) {
    if (!GrassReadable(compiled)) return out;
    ListFromCompiledPass(base, compiled, &out);
  } else if (!ListFromPassTable(base, pass, &out)) {
    return out;
  }
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + kNodeShaderState) : 0;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  out.values = GrassReadable(values) ? values : 0;
  out.state = out.values ? state : 0;  // [thread2 staleblock]
  out.ok = true;
  return out;
}
PassBinding ReadPassBinding(uint8_t* base, uint32_t node) {
  return TechniqueBinding(base, node, DrawnTechnique(base, node));
}
// [rexglue-native] 2026-11-10 rn46p: the game's shadow rows of the frame being built (cod3_debug_ngl_side_shadow_game):
// the first prop's c24-c27 as drawn, kept for ShadowFor (the same thread builds the draws and aims the shadow)
// rn46q: from every lit object whose pass binds them (ShadowRowsOf), gathered into the frame's different matrices
// (the game aims five maps a frame): two objects' rows are one matrix when w's rows point the same way (cosine above
// 0.999), their constants are within 2% + 50 and x's rows are of like length (within 10%); the values an object was
// last drawn with can be a frame old, so they are not equal to the digit while the camera moves.
struct GameShadowRows {
  static constexpr int kMost = 8;
  uint64_t frame = ~uint64_t{0};
  int count = 0;             // different matrices this frame
  int objects[kMost] = {};   // objects with each
  float rows[kMost][4][4] = {};
  int unread = 0, others = 0;  // objects whose rows weren't read; objects past kMost matrices
  // rn46z: objects whose rows are a map of their own (the soldiers: kShadowRowsOwn), and how many different ones
  // (told apart by the x and y rows' constants)
  int own = 0, own_maps = 0;
  float own_at[kMost][2] = {};
  // rn47a: each own map's box (how many units its x row spans: 2 / the row's length), its objects, and the lowest
  // and highest of their places (object +0x30), to see how far apart the objects of one map stand
  float own_box[kMost] = {};
  int own_objects[kMost] = {}, own_placed[kMost] = {};
  float own_low[kMost][3] = {}, own_high[kMost][3] = {};
};
thread_local GameShadowRows t_game_shadow;
// rn46r: a draw's sun_shadowed until ShadowFor has aimed the frame's shadow: its pass binds no shadow rows, so the
// game draws it without the sun's shadow map (the passes named NoShadows_N, the foliage, others). ShadowFor turns it
// into 0 when the frame's map is the game's, and into 1 (as before) when it is the native wide one.
constexpr uint32_t kNoShadowRows = 0xFFFFFFFFu;
// [rexglue-native thread2 helper fuelplnt] 2026-12-08 (cod3_native_game_casters): a lit draw's shadow_caster until
// ShadowFor: the game's shadow scenes don't hold its object this frame, so it casts no sun shadow. AimShadow leaves it
// out of the casters; after ShadowFor every such mark is 0 again (ngl_vk takes any value it doesn't know as map 1).
constexpr uint32_t kNotGameCaster = 0xFFFFFFFEu;
// [rexglue-native] 2026-11-10 rn46n: a pass's vertex shader constants the same way (the list at compiled +0x80, its
// first register the vertex shader's own number: LogFoliageMaterial), for ReadBound
PassBinding ReadVertexBinding(uint8_t* base, uint32_t node) {
  PassBinding out;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + kNodeShaderState) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0xA0)) return out;
  const uint32_t at = compiled + 0x80;
  const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
  const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  for (uint32_t k = 0; k < count && k < 48 && GrassReadable(rows + 8 * k); ++k) {
    const uint32_t constant = first + k;
    if (constant >= PassBinding::kMaxRegisters) continue;
    out.slot[constant] = g::ReadU32(base, rows + 8 * k) / 4;
    out.offset[constant] = g::ReadU32(base, rows + 8 * k + 4);
  }
  out.values = GrassReadable(values) ? values : 0;
  out.state = out.values ? state : 0;  // [thread2 staleblock]
  out.ok = true;
  return out;
}
// rn43a: the value at a value block's offset as the game drew the object being built (cod3_debug_ngl_side_drawn_values;
// false when none was kept: then read the block as it is now)
bool DrawnValue(uint8_t* base, uint32_t block, uint32_t offset, float* into, uint32_t floats);
namespace takepass { bool Active(); }  // whether DrawnValue answers from the draw's own values (below)
// [thread2 staleblock] 2026-12-07: the render job's per-pass values for the draw being built, made from its own scene.
// 0x82141D40 (cod3mp 0x82159AF8) walks the state's list (+0x30; entries next +0x0C, type +0x10, target +0x14) and
// writes, from the current scene S ([0x8290E9AC], cod3mp [0x82A8C134]):
//   0x0B  a texture handle by name (not a float: no native float reader)        0x17  (float(S+0x328[0]), [1], 0, 0)
//   0x18  ngl's frame counter 0x8290F28C (cod3mp 0x82A8C1A0)                    0x19  S +0x420 (the scene time)
//   0x3C-0x3F, 0x40-0x43, 0x48-0x4B  four rows from S's matrices (+0xF0, +0x130, +0x170, +0x1B0 blocks, transposed
//         or not) or the identity (0x41, 0x43, 0x49, 0x4B)
// Apply puts the draw's own value into every lane of `into` (read from guest address `at`, `floats` floats) that a
// 0x17 or 0x19 entry writes: 0x19 is SceneWindTime(scene) (+0x41C, which the job copies to +0x420 before it draws the
// scene), 0x17 the scene's own target size. The other kinds are counted only (cod3_debug_staleblock): no native float
// reader was found taking them (STALEBLOCK.md section 2); a count above 0 in the proof names the reader to port next.
// Returns whether any lane was replaced. Pure reads; nothing allocated.
float SceneWindTime(uint8_t* base, uint32_t scene);
thread_local uint32_t t_draw_scene = 0;  // [thread2 staleblock] the scene of the draw SolidDraws builds (0: none)
class DrawSceneScope {
 public:
  explicit DrawSceneScope(uint32_t scene) : before_(t_draw_scene) { t_draw_scene = scene; }
  ~DrawSceneScope() { t_draw_scene = before_; }
  DrawSceneScope(const DrawSceneScope&) = delete;
  DrawSceneScope& operator=(const DrawSceneScope&) = delete;

 private:
  uint32_t before_;
};
namespace staleblock {
enum Reader : int { kReadBound, kGrass, kFoliageDiffuse, kFoliageWind, kWater, kPropeller, kLeaf, kReaders };
enum Kind : int { kKindTime, kKindSize, kKindFrame, kKindMatrix, kKindTexture, kKindGarbage, kKindTreeLight, kKinds };
constexpr const char* kReaderNames[kReaders] = {"bound", "grass", "foliage", "wind", "water", "propeller", "leaf"};
constexpr const char* kKindNames[kKinds] = {"time", "size", "frame", "matrix", "texture", "0xCDCDCDCD", "treelight"};
std::atomic<uint64_t> g_fixed[kReaders][kKinds], g_stale[kReaders][kKinds];
constexpr uint32_t kList = 0x30, kNext = 0x0C, kType = 0x10, kTarget = 0x14;
constexpr uint32_t kSceneTargetSize = 0x328;  // the scene's color target: its first two words, width and height
constexpr uint32_t kUnwritten = 0xCDCDCDCDu;
constexpr int kMostEntries = 256;  // as anim_clock's walk of the same list

}  // namespace staleblock
}  // namespace
}  // namespace cod3::ngl_side
