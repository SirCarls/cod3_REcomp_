// ngl_side/21_water_and_primitive_census.inc: part 21 of 33 of ngl_side.cpp, 1491 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

void LogSolidLaps(double frames) {  // rn73b: with the live lines (frames: the frames since the last ones)
  if (!REXCVAR_GET(cod3_debug_ngl_side_solid_laps) || frames <= 0.0) return;
  double ms[kSolidSteps];
  for (int k = 0; k < kSolidSteps; ++k) {
    ms[k] = static_cast<double>(g_solid_step_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
  }
  const double solids = static_cast<double>(g_solid_lap_count.exchange(0, std::memory_order_relaxed)) / frames;
  // [acct2-bro] 2026-11-13 rn76a: every step by name, then the two helpers (ms a frame and calls a frame)
  std::string text;
  char item[128];  // [acct2-bro] 2026-11-13 rn78a: (was 96)
  for (int k = 0; k < kSolidSteps; ++k) {
    std::snprintf(item, sizeof item, "%s%s %.3f", k ? ", " : "", kSolidStepNames[k], ms[k]);
    text += item;
  }
  const char* const helper_names[kHelpers] = {"DrawnValue", "FindKeptLight", "SkinnedCorners",  // rn78b
                                              "the game's KeepModelLight"};                     // rn81b
  for (int k = 0; k < kHelpers; ++k) {
    const double helper_ms =
        static_cast<double>(g_helper_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
    const double calls = static_cast<double>(g_helper_calls[k].exchange(0, std::memory_order_relaxed)) / frames;
    std::snprintf(item, sizeof item, "%s%s %.3f (%.0f calls)", k ? ", " : "; of which ", helper_names[k], helper_ms,
                  calls);
    text += item;
  }
  // [acct2-bro] 2026-11-13 rn78b: SkinnedCorners' corners a frame; rn78a: for each of the lock's takers, the ms a frame
  // it waited, the takes that waited and all its takes a frame, and the ms a frame it held the lock
  std::snprintf(item, sizeof item, " (%.0f corners)",
                static_cast<double>(g_skinned_corners.exchange(0, std::memory_order_relaxed)) / frames);
  text += item;
  const char* const taker_names[kLockTakers] = {"DrawnValue", "FindKeptLight", "the game's KeepModelLight"};
  std::string locks;
  for (int k = 0; k < kLockTakers; ++k) {
    const double waited = static_cast<double>(g_lock_wait_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
    const double waits = static_cast<double>(g_lock_waits[k].exchange(0, std::memory_order_relaxed)) / frames;
    const double takes = static_cast<double>(g_lock_takes[k].exchange(0, std::memory_order_relaxed)) / frames;
    const double held = static_cast<double>(g_lock_hold_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
    const double spun = static_cast<double>(g_lock_spun[k].exchange(0, std::memory_order_relaxed)) / frames;  // rn79a
    std::snprintf(item, sizeof item, "%s%s waited %.3f (%.0f of %.0f takes, %.0f of those spinning), held %.3f",
                  k ? ", " : "", taker_names[k], waited, waits, takes, spun, held);
    locks += item;
    // [acct2-bro] 2026-11-13 rn80b: of the time held, the holds over 20 microseconds
    const double long_holds = static_cast<double>(g_lock_long_holds[k].exchange(0, std::memory_order_relaxed)) / frames;
    const double long_ms =
        static_cast<double>(g_lock_long_hold_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
    std::snprintf(item, sizeof item, " (%.3f in %.1f holds over 20 us)", long_ms, long_holds);
    locks += item;
  }
  // [acct2-bro] 2026-11-13 rn80a: TrimKeptLights at the list sends: its ms a frame and the trims a frame
  const double trim_ms = static_cast<double>(g_trim_ns.exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
  const double trims = static_cast<double>(g_trims.exchange(0, std::memory_order_relaxed)) / frames;
  std::snprintf(item, sizeof item, "; rn80a the list sends' trims %.3f (%.2f a frame)", trim_ms, trims);
  locks += item;
  // [acct2-bro] 2026-11-13 rn83b: the deferred keeps taken in at the list sends: ms a frame, keeps a frame
  const double apply_ms = static_cast<double>(g_apply_keeps_ns.exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
  const double applied = static_cast<double>(g_applied_keeps.exchange(0, std::memory_order_relaxed)) / frames;
  std::snprintf(item, sizeof item, "; rn83b the deferred keeps %.3f (%.0f a frame)", apply_ms, applied);
  locks += item;
  // [acct2-bro] 2026-11-21 rn106: the keeps' steps (every 8th timed: ms a frame, times 8), what the keeps read a
  // frame, the maps' sizes at the last list send, and the bits' checks (totals; 0 when they agree with the walks)
  double keep_ms[kKeepSteps];
  for (int k = 0; k < kKeepSteps; ++k) {
    keep_ms[k] = 8.0 * static_cast<double>(g_keep_step_ns[k].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
  }
  const auto per_frame = [frames](std::atomic<uint64_t>& n) {
    return static_cast<double>(n.exchange(0, std::memory_order_relaxed)) / frames;
  };
  const double kept_noted = per_frame(g_keep_noted), kept_settled = per_frame(g_keep_settled);
  const double kept_wanted = per_frame(g_keep_wanted), kept_read = per_frame(g_keep_read);
  const double kept_cleared = per_frame(g_drawn_blocks_cleared);
  char keep_item[640];
  std::snprintf(keep_item, sizeof keep_item,
                "; rn106 the keeps' steps (x8): numbers %.3f, place %.3f, offsets %.3f, values %.3f, filed %.3f; "
                "taken in: copied %.3f, values by object %.3f, by place %.3f, light by object %.3f, by place %.3f; "
                "a frame %.0f keeps' blocks noted, %.0f settled, %.0f offsets wanted, %.0f read, %.3f blocks "
                "cleared; %llu blocks, %llu values, %llu lights; bits differ %llu, lists differ %llu",
                keep_ms[0], keep_ms[1], keep_ms[2], keep_ms[3], keep_ms[4], keep_ms[5], keep_ms[6], keep_ms[7],
                keep_ms[8], keep_ms[9], kept_noted, kept_settled, kept_wanted, kept_read, kept_cleared,
                static_cast<unsigned long long>(g_drawn_blocks_size.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(g_drawn_values_size.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(g_model_lights_size.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(g_offset_bits_differ.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(g_keep_lists_differ.load(std::memory_order_relaxed)));
  locks += keep_item;
  REXLOG_INFO("cod3: ngl side: live: rn76a the solids' steps in ms a frame: {} ({:.0f} solids a frame); rn78a the "
              "models' light lock in ms a frame: {}",
              text, solids, locks);
}

#if defined(NGL_VK_COD3_WATER)
// [acct2-bro] 2026-11-13 rn86a: Call of Duty 3's water as its pixel shader 99861CE203379D5B draws it (side189 left it
// out natively). That shader reads its ripple normal map (tf4) twice, at (uv + c20.x x c21.xy) x c22.x and at
// (uv + c20.x x c23.xy) x c24.x (instructions 16-27; c20.x the time), bends the normal by c25.x, reads the environment
// cube (tf3, c16.x its bias), the lightmap (tf2) and the sun's shadow (tf1, four taps), mixes by a Fresnel-like term
// (c26.x the material's eta, c29), colors the reflection by c27 and the water by c28, is blended SRC_ALPHA /
// INV_SRC_ALPHA (07060706) and is softened where it meets the ground by the depth buffer (tf5: not done here yet).
// The registers are read as the draw's pass binds them (ReadBound); for one it doesn't bind, the material's parameter
// of that name when there is one (Diffuse_Color, Opacity, eta), else a default. What was read is logged once a
// material (cod3_debug_ngl_side_water_log). False when the ripple map or the cube can't be had (then left out).
// [acct2-bro] 2026-11-13 rn86c: the water pass's vertex constants as it binds them (the list at compiled +0x80, as
// FoliageDiffuse reads it): each register's slot and offset, and for slot 1 (the state's value block) its four floats
// as the block holds them now. For the log only.
std::string WaterVertexBindings(uint8_t* base, uint32_t node) {
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + kNodeShaderState) : 0;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0xA0)) return " (no pass)";
  const uint32_t at = compiled + 0x80;
  const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
  const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
  std::string out;
  char item[128];
  std::snprintf(item, sizeof item, " from c%u, %u rows:", first, count);
  out += item;
  for (uint32_t k = 0; k < count && k < 48 && GrassReadable(rows + 8 * k + 4); ++k) {
    const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
    std::snprintf(item, sizeof item, " c%u=%u:%X", first + k, slot, offset);
    out += item;
    if (slot == 1 && offset < 0x4000 && GrassReadable(values) && GrassReadable(values + offset + 12)) {
      float v[4];
      for (int i = 0; i < 4; ++i) v[i] = g::ReadF32(base, values + offset + 4 * i);
      std::snprintf(item, sizeof item, "(%.4g %.4g %.4g %.4g)", v[0], v[1], v[2], v[3]);
      out += item;
    }
  }
  return out;
}
struct Cod3WaterParameters {  // the material's parameters of the names the water's shader takes
  bool color_ok = false, opacity_ok = false, eta_ok = false;
  float color[3] = {}, opacity = 0.0f, eta = 0.0f;
  // [rexglue-native thread2 2026-11-24] red water: the rest of the shader's own parameters by name (its constant table,
  // results/acct2-bro-side188/water-ps.txt: Normal_translate_a c21, Normal_scale_a c22, Normal_translate_b c23,
  // Normal_scale_b c24, HeightScale c25, eta c26, Specular c27, Diffuse_Color c28, Opacity c29)
  bool specular_ok = false, translate_ok[2] = {}, scale_ok[2] = {}, height_ok = false;
  float specular[3] = {}, translate[2][2] = {}, scale[2] = {}, height = 0.0f;
  std::string names;  // every parameter, for the log
};
Cod3WaterParameters Cod3WaterMaterial(uint8_t* base, uint32_t material) {
  Cod3WaterParameters out;
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  auto f32 = [base](uint32_t a) {
    const uint32_t bits = DataU32(base, a);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
  };
  if (!safe(material, 0x30)) return out;
  const uint32_t count = DataU32(base, material + 0x24), table = DataU32(base, material + 0x28);
  char item[128];
  for (uint32_t k = 0; k < count && k < 24 && safe(table + 0x24 * k, 0x24); ++k) {
    const uint32_t entry = table + 0x24 * k;
    const uint32_t name_at = DataU32(base, entry), type = DataU32(base, entry + 0x10);
    const uint32_t value = DataU32(base, entry + 0x14);
    const std::string name = safe(name_at, 8) ? InlineName(base, name_at + 4) : std::string("-");
    const bool floats = safe(value, 0x10);
    float v[4] = {};
    for (int i = 0; floats && i < 4; ++i) v[i] = f32(value + 4 * i);
    std::snprintf(item, sizeof item, " | %s type %u", name.c_str(), type);
    out.names += item;
    if (floats) {
      std::snprintf(item, sizeof item, ": %.4g %.4g %.4g %.4g", v[0], v[1], v[2], v[3]);
      out.names += item;
    }
    const std::string lower = Lower(name);
    const bool finite = std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
    if (!floats || !finite) continue;
    if (lower == "diffuse_color") {
      std::memcpy(out.color, v, sizeof out.color);
      out.color_ok = true;
    } else if (lower == "opacity") {
      out.opacity = v[0];
      out.opacity_ok = true;
    } else if (lower == "eta") {
      out.eta = v[0];
      out.eta_ok = true;
    } else if (lower == "specular") {  // thread2 red water: the rest by name
      std::memcpy(out.specular, v, sizeof out.specular);
      out.specular_ok = true;
    } else if (lower == "normal_translate_a" || lower == "normal_translate_b") {
      const int k = lower.back() == 'a' ? 0 : 1;
      out.translate[k][0] = v[0];
      out.translate[k][1] = v[1];
      out.translate_ok[k] = true;
    } else if (lower == "normal_scale_a" || lower == "normal_scale_b") {
      const int k = lower.back() == 'a' ? 0 : 1;
      out.scale[k] = v[0];
      out.scale_ok[k] = true;
    } else if (lower == "heightscale") {
      out.height = v[0];
      out.height_ok = true;
    }
  }
  return out;
}
bool Cod3Water(uint8_t* base, uint32_t node, uint32_t scene, uint32_t material, const Samplers& samplers,
               ngl_vk_mesh_draw& d) {
  const uint32_t ripples = TextureFor(base, samplers.normal);
  const uint32_t sky = IsCubeTexture(base, samplers.env) ? CubeFor(base, samplers.env) : 0;
  if (!ripples || !sky) return false;
  const PassBinding binding = ReadPassBinding(base, node);
  float c[30][4] = {};
  bool bound[30] = {};
  // [rexglue-native thread2 helper] 2026-11-25 byname: c[r] and bound[r] keep 99861CE2's numbering (the code below is
  // written in it), but each is read from the register the pass's own pixel shader gives that constant's name
  // (PassRegistersByName; 99861CE2's number when the table can't be read, or lacks the name while agreeing on the
  // rest). The water's NoShadows twin (the work folder's runs/rexglue-native-lvl-al-mace2/shots/
  // ngl-side-draw39-ps-header.bin and 12 more copies) has zero c16, LIGHT_COLOR1 c17, LIGHT_COLOR2 c18, __34_Time c19,
  // Normal_translate_a c20 ... Opacity c28, __48_z_feather_range c29 and __80_COD_SHADOW_PROJCOLOR_cmn c30: everything
  // after LIGHT_COLOR2 one lower, PROJCOLOR moved to the end. z_feather_range (c30 in 99861CE2) is only looked up, for
  // the log.
  const PassRegisterWant water_want[15] = {
      {"zero", 16},          {"LIGHT_COLOR1", 17},       {"LIGHT_COLOR2", 18},   {"COD_SHADOW_PROJCOLOR", 19},
      {"Time", 20},          {"Normal_translate_a", 21}, {"Normal_scale_a", 22}, {"Normal_translate_b", 23},
      {"Normal_scale_b", 24}, {"HeightScale", 25},       {"eta", 26},            {"Specular", 27},
      {"Diffuse_Color", 28}, {"Opacity", 29},            {"z_feather_range", 30}};
  uint32_t water_at[15];
  PassRegistersByName(base, node, "water", water_want, 15, water_at);
  for (uint32_t r = 16; r < 30; ++r) bound[r] = ReadBound(base, binding, water_at[r - 16], c[r], 4);
  const Cod3WaterParameters own = Cod3WaterMaterial(base, material);
  // [rexglue-native thread2 2026-11-24] red water: the material's own parameters, by name, before the registers. The
  // registers read through the pass's binding came one off on mp_merv's stream and one of Saint-Lo's waters (c20 held
  // Normal_translate_a, c27 Diffuse_Color, c28 Opacity: the color took the opacity 0.35 with green and blue from
  // memory never written, 0xCDCDCDCD, so the water came out red; the ripples' clock stood at 0.02 and the bump took
  // eta). By name each takes the value the game's own upload puts in its register (the shader's constant table above).
  // With the names, the time is the scene's (+0x420, as the flames' c16 in rn41q), c20 being one of the shifted ones.
  const bool by_name = own.translate_ok[0] && own.translate_ok[1] && own.scale_ok[0] && own.scale_ok[1];
  // the registers are the shadowed shader's (c21 holds Normal_translate_a itself): its c20 is the game's Time, kept as
  // before; the NoShadows twin's are one lower, so there the scene's clock stands in (its Time register isn't known)
  const bool registers_right = !by_name || (bound[21] && c[21][0] == own.translate[0][0] &&
                                            c[21][1] == own.translate[0][1]);
  const float seconds = registers_right && bound[20] ? c[20][0]
               : Pointer(scene) && REXCVAR_GET(cod3_staleblock_water_time) ? SceneWindTime(base, scene)  // staleblock
               : Pointer(scene) && GrassReadable(scene + 0x420) ? g::ReadF32(base, scene + 0x420) : 0.0f;
  // the two layers: (uv + time x speed) x scale = uv x scale + time x speed x scale, the offset kept within 0..1
  const float speed[2][2] = {{by_name ? own.translate[0][0] : bound[21] ? c[21][0] : 0.02f,
                              by_name ? own.translate[0][1] : bound[21] ? c[21][1] : 0.013f},
                             {by_name ? own.translate[1][0] : bound[23] ? c[23][0] : -0.017f,
                              by_name ? own.translate[1][1] : bound[23] ? c[23][1] : 0.011f}};
  const float scale[2] = {by_name ? own.scale[0] : bound[22] ? c[22][0] : 1.0f,
                          by_name ? own.scale[1] : bound[24] ? c[24][0] : 0.63f};
  for (int k = 0; k < 2; ++k) {
    d.cod3_water_ripple[k][0] = scale[k];
    for (int axis = 0; axis < 2; ++axis) {
      const double offset = double{seconds} * speed[k][axis] * scale[k];
      d.cod3_water_ripple[k][1 + axis] = static_cast<float>(offset - std::floor(offset));
    }
  }
  d.cod3_water_bump = own.height_ok ? own.height : bound[25] ? c[25][0] : 0.35f;  // thread2: HeightScale by name
  d.cod3_water_cube_bias = bound[16] ? c[16][0] : 0.0f;
  // the Fresnel term: Schlick's, its floor from eta (c26.x, else the material's, else water's 1.333)
  const float eta = own.eta_ok && own.eta > 1.0f ? own.eta : bound[26] && c[26][0] > 1.0f ? c[26][0] : 1.333f;  // thread2: by name first
  const float f0 = ((eta - 1.0f) / (eta + 1.0f)) * ((eta - 1.0f) / (eta + 1.0f));
  d.cod3_water_fresnel[0] = f0;
  d.cod3_water_fresnel[1] = 1.0f - f0;
  d.cod3_water_fresnel[2] = 5.0f;
  for (int part = 0; part < 3; ++part) {  // thread2 red water: Specular and Diffuse_Color by name first
    d.cod3_water_reflection[part] = own.specular_ok ? own.specular[part] : bound[27] ? c[27][part] : 1.0f;
    d.cod3_water_color[part] = own.color_ok ? own.color[part] : bound[28] ? c[28][part] : 0.12f;
  }
  d.cod3_water_opacity = own.opacity_ok ? std::clamp(own.opacity, 0.0f, 1.0f) : 0.5f;
  // [acct2-bro] 2026-11-13 rn86e: mesh.frag forms the game's alpha, 1 - (1 - opacity) x f; a negative opacity asks it
  // for rn86a's, opacity + (1 - opacity) x f (cod3_debug_ngl_side_water_alpha 1)
  if (REXCVAR_GET(cod3_debug_ngl_side_water_alpha) == 1) d.cod3_water_opacity = -d.cod3_water_opacity;
  d.cod3_water_power = 64.0f;
  d.cod3_water = 1;
  d.water_cube = sky;
  d.texture = ripples;
  d.alpha = NGL_VK_ALPHA_BLEND;
  d.blend = NGL_VK_BLEND_ALPHA;
  if (REXCVAR_GET(cod3_debug_ngl_side_water_log)) {
    static std::mutex mutex;
    static std::unordered_set<uint32_t> seen;
    bool show = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      show = seen.size() < 24 && seen.insert(material).second;
    }
    if (show) {
      std::string registers;
      char item[96];
      for (uint32_t r = 16; r < 30; ++r) {
        if (r > 16 && r < 20) continue;
        if (bound[r]) {
          std::snprintf(item, sizeof item, " c%u=(%.4g %.4g %.4g %.4g)", r, c[r][0], c[r][1], c[r][2], c[r][3]);
        } else {
          std::snprintf(item, sizeof item, " c%u not bound (slot %u)", r, binding.slot[r]);
        }
        registers += item;
      }
      REXLOG_INFO("cod3: ngl side: rn86a water: material {:08X} node {:08X}: ripples {:08X} cube {:08X}, time {:.3f};"
                  "{}; taken: color {:.3f} {:.3f} {:.3f}, opacity {:.3f}, eta {:.3f}, bump {:.3f}, scales {:.3f} "
                  "{:.3f}; parameters{}; rn86c vertex constants{}", material, node, samplers.normal, samplers.env,
                  seconds, registers, d.cod3_water_color[0], d.cod3_water_color[1], d.cod3_water_color[2],
                  d.cod3_water_opacity, eta, d.cod3_water_bump, scale[0], scale[1], own.names,
                  WaterVertexBindings(base, node));
    }
  }
  return true;
}
#endif

#if defined(NGL_VK_COD3_WATER)
// [acct2-bro] 2026-11-13 rn86b: a water draw held until the frame's other solid draws are in the list, with what the
// notes (DrawNotes) take when it is appended (NoteDrawPlace's surface, the flicker log's FlickerFrom)
struct LateWater {
  ngl_vk_mesh_draw draw;
  uint32_t surface;
  FlickerFrom from;
};
#endif

// [rexglue-native stlo 2026-11-17] (debug) a saved frame's decal list draws by color map
struct StloNote {
  int count = 0;
  uint32_t material = 0, blend = 0, alpha = 0, lit = 0;
  std::string places;  // [rexglue-native stlo 2026-11-17] patch17: the first draws' middles on the game's 1280 x 720 screen
};
thread_local std::map<std::string, StloNote> t_stlo_notes;

#if defined(NGL_VK_CAMO)
// [acct2-bro] 2026-11-22 Camo lane c519: the gun's key from its color map's own name. x514 found no name in the
// held-weapon chain (the campaign's word reads 0, cod3mp's def +8 is no pointer), but the first-person gun's
// own textures name it: w_springfield_c, weapon_m1garand_c, w_m1garand_diff. A gun's textures start w_ or weapon_;
// the arms, hands, gloves, sleeves, lenses, glass, reticles, flashes and third-person (world) models are not taken.
// The key is the name, lower case, without that start and its _c / _d / _diff / _col ends ("springfield",
// "m1garand"): F2's rows are these keys; "" for anything else (no camo). Cached by texture and its name's pointer.
std::string CamoGunKeyOf(const std::string& own) {
  std::string key;
  for (char c : own) key.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  if (key.rfind("weapon_", 0) == 0) key.erase(0, 7);
  else if (key.rfind("w_", 0) == 0) key.erase(0, 2);
  else return {};
  for (const char* no : {"arms", "hand", "glove", "sleeve", "lens", "glass", "reticle", "flash", "world"})
    if (key.find(no) != std::string::npos) return {};
  for (bool cut = true; cut;) {
    cut = false;
    for (const char* end : {"_diff", "_col", "_c", "_d"}) {
      const size_t n = std::strlen(end);
      if (key.size() > n + 1 && key.compare(key.size() - n, n, end) == 0) {
        key.resize(key.size() - n);
        cut = true;
        break;
      }
    }
  }
  if (key.empty() || key.size() > 48) return {};
  for (char c : key)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return {};  // ngl_camo's IsWeaponName
  return key;
}

const std::string& CamoGunKey(uint8_t* base, uint32_t texture) {
  struct Entry {
    uint32_t texture = 0, name = 0;
    std::string key;
  };
  thread_local std::array<Entry, 64> cache;  // the drawing thread's; a texture's name pointer tells a reused address
  static const std::string none;
  if (!IsTexture(base, texture)) return none;
  const uint32_t name = g::ReadU32(base, texture + kTextureName);
  Entry& e = cache[(texture >> 4) & 63];
  if (e.texture != texture || e.name != name) {
    e.texture = texture;
    e.name = name;
    e.key = CamoGunKeyOf(TextureOwnName(base, texture));
  }
  return e.key;
}

// split screen: the local player a scene's view belongs to, from its part of the screen (SplitPart): two players
// top 1, bottom 2; more: top left 1, top right 2, bottom left 3, bottom right 4. A whole-screen scene: 1.
int CamoPlayer(uint8_t* base, uint32_t scene) {
  float part[4];
  if (!SplitPart(base, scene, part)) return 1;
  const bool bottom = part[1] >= 0.49f, right = part[0] >= 0.49f, whole_width = part[2] - part[0] > 0.75f;
  return whole_width ? (bottom ? 2 : 1) : 1 + (bottom ? 2 : 0) + (right ? 1 : 0);
}

// One front rigid draw: the layer chosen for its player and gun (ngl_camo::LayerFor, after this frame's BeginFrame),
// into the draw's camo fields. The gun is named by its color map (CamoGunKey): a draw that names none takes none.
void CamoLayer(uint8_t* base, uint32_t scene, uint64_t frame, uint32_t color, ngl_vk_mesh_draw& d) {
  const std::string& weapon = CamoGunKey(base, color);
  if (weapon.empty()) return;
  const int player = CamoPlayer(base, scene);
  // The camos' notes (the gun in each player's hands, the camos worn, what the log has said) and their textures are
  // one cache for all solid threads, so the renderer's turn is taken before they are asked, not only for the log.
  const RendererTurn turn;
  cod3::ngl_camo::Layer layer;
  if (!cod3::ngl_camo::LayerFor(player, weapon, &layer) || !layer.color) return;
  d.camo_texture = layer.color;
  d.camo_params[0] = layer.scale;
  d.camo_params[1] = layer.offset[0];
  d.camo_params[2] = layer.offset[1];
  d.camo_params[3] = layer.strength;
  for (int i = 0; i < 3; ++i) d.camo_params[4 + i] = layer.mean[i];
  d.camo_params[7] = 0.0f;
  static std::atomic<int> said{0};
  static uint64_t said_frame = 0;  // the first 8, then every 1200 frames or so while a camo is drawn
  const bool first = said.load(std::memory_order_relaxed) < 8;
  if (first || frame >= said_frame + 1200) {
    if (first) said.fetch_add(1, std::memory_order_relaxed);
    said_frame = frame;
    REXLOG_INFO("cod3: camo: player {} {}: texture {}, scale {:.3f}, mean {:.3f} {:.3f} {:.3f}, strength {:.2f} "
                "(frame {}; ngl_vk's camo passes so far {})",
                player, weapon, layer.color, layer.scale, layer.mean[0], layer.mean[1], layer.mean[2], layer.strength,
                frame, ngl_vk_camo_count());
  }
}
#endif

// [rexglue-native thread 3] 2026-11-24 fl3 (cod3_native_wait_first_bind): a material's sampler list (+0x30) reads 0
// until the game has drawn the material once (0x82140898, in the generic node's Render), and the native side reads
// the scene before the game's own draw of that frame. So on the first frame a model was drawn, its maps came from no
// list (MaterialTexture's guess for the color map, no normal map or lightmap) and it was drawn wrong for that one
// frame (on Saint-Lo: a grenade, the barbed wire, a Garand, a crate as they came into view; rn57j's note above). Now
// such a model waits: it is left out until its list reads, for at most kFirstBindFrames frames from the frame its
// material was first seen, then drawn as before (a material the game never binds is not lost). Counted in frames,
// not time: the game binds within its own first draw of the material, one game frame at any frame rate (rule 14).
constexpr uint64_t kFirstBindFrames = 2;
bool WaitsForFirstBind(uint8_t* base, uint32_t material, uint64_t frame) {
  struct Seen {
    uint64_t since = 0;
    bool bound = false, given_up = false;
  };
  static std::unordered_map<uint32_t, Seen> seen;
  static uint64_t held = 0, held_materials = 0, given_up = 0, said_frame = 0;
  static int said = 0;
  if (!Pointer(material) || !Readable(material)) return false;
  static thread_local FrameAnswers<uint32_t, bool> bound_ones;
  if (bound_ones.Find(material)) return false;
  static std::mutex mutex;
  const std::lock_guard<std::mutex> lock(mutex);
  const bool bound = TextureList(base, material).Bound();
  if (held && frame >= said_frame + 600) {
    said_frame = frame;
    REXLOG_INFO("cod3: ngl side: fl3 by frame {}: {} draws waited for their material's first bind ({} materials); "
                "{} materials drawn after the wait without one", frame, held, held_materials, given_up);
  }
  if (seen.size() > 65536) seen.clear();
  auto [it, fresh] = seen.try_emplace(material);
  Seen& m = it->second;
  if (bound) {
    m.bound = true;
    bound_ones.Keep(material, true);
    return false;
  }
  if (fresh || m.bound) {  // not bound yet, or an address used again by another material (a new level's)
    m = Seen{frame, false, false};
    ++held_materials;
  }
  const bool wait = frame >= m.since && frame - m.since < kFirstBindFrames;
  if (wait) {
    ++held;
    if (said < 8) {
      ++said;
      REXLOG_INFO("cod3: ngl side: fl3 frame {}: material {:08X} has no sampler list yet (first seen on frame {}): "
                  "its model waits for the game's first draw of it", frame, material, m.since);
    }
  } else if (!m.given_up) {
    m.given_up = true;
    ++given_up;
  }
  return wait;
}

// [rexglue-native thread2] 2026-11-24 (debug, cod3_debug_corona_trace): the vehicles' places, to name what hides a
// corona (game/coronas.cpp's probe-hides lines; drafts/MACE-LAMP-DEPTH.md, "Proving the hidden ones"). Every 600
// frames, each surface whose color map's name says vehicle (The Mace's are sherman_*): its sphere in the world (the
// surface's first float4, center and radius in the model's space, as cdDecal's depth reads it; the center through
// the draw's world matrix, the radius times its largest axis's length). At most 8 lines a sample, 40 a run.
void LogVehicleSphere(uint8_t* base, uint32_t surface, uint32_t color, const ngl_vk_mesh_draw& d, bool skinned,
                      uint64_t frame) {
  static int lines = 0, this_sample = 0;
  static uint64_t sample = ~0ull;
  if (frame % 600 != 0 || lines >= 40) return;
  if (frame != sample) {
    sample = frame;
    this_sample = 0;
  }
  if (this_sample >= 8 || !IsTexture(base, color)) return;
  const std::string name = Lower(TextureOwnName(base, color));
  static const char* const kVehicleWords[] = {"tank", "tiger", "panzer", "sherman", "stug", "halftrack", "vehicle"};
  bool vehicle = false;
  for (const char* word : kVehicleWords) vehicle = vehicle || name.find(word) != std::string::npos;
  const uint32_t sphere = surface & ~0xFu;
  if (!vehicle || !Readable(sphere + 0x0C)) return;
  float local[4];
  for (int i = 0; i < 4; ++i) local[i] = g::ReadF32(base, sphere + 4 * i);
  float center[3], largest = 0.0f;
  for (int c = 0; c < 3; ++c) {
    center[c] = d.world[12 + c];
    for (int r = 0; r < 3; ++r) center[c] += local[r] * d.world[4 * r + c];
  }
  for (int r = 0; r < 3; ++r) {
    largest = std::max(largest, std::sqrt(d.world[4 * r] * d.world[4 * r] + d.world[4 * r + 1] * d.world[4 * r + 1] +
                                          d.world[4 * r + 2] * d.world[4 * r + 2]));
  }
  ++lines;
  ++this_sample;
  REXLOG_INFO("cod3: coronas: vehicle frame {}: {} surface {:08X}{}: origin {:.1f} {:.1f} {:.1f}, sphere center "
              "{:.1f} {:.1f} {:.1f} radius {:.1f} (model's {:.1f} x scale {:.3f})", frame, name, surface,
              skinned ? " (skinned)" : "", d.world[12], d.world[13], d.world[14], center[0], center[1], center[2],
              local[3] * largest, local[3], largest);
}

// [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2, debug, off): the drawing side of the second
// tracer, on the thread that draws the frame (SolidDraws, then flicker::Note), so its tables need no lock. Each of
// SolidDraws' draws gets its view, its view-space depth and distance, whether its sphere is near the frustum's edge,
// its mesh's place in its base mesh's LOD table, and a skinned draw its animated model's detail classes (FlickerFrom).
namespace trace2 {
constexpr int kViews = 64;  // views (scene orders) kept a frame; later scenes are counted as "other"
// A base mesh's LOD table (0x8214C708: mesh +0x14 how many, +0x18 {LOD mesh*, switch depth} pairs, ascending; the
// last entry whose switch the depth passes is drawn, none: the base)
struct LodTable {
  uint32_t count = 0;
  float switches[8] = {};
};
std::unordered_map<uint32_t, LodTable> g_tables;                       // base mesh -> its table
std::unordered_map<uint32_t, std::pair<uint32_t, int>> g_lod_of;       // a mesh -> {its base, its index (0: base)}
std::unordered_set<uint32_t> g_meshes_read;                            // meshes whose table was looked for
std::unordered_map<uint32_t, uint32_t> g_soldiers;                     // the frame's bones -> model (a copy)
uint32_t g_draw_loads = ~0u;
std::array<uint64_t, kViews> g_view_hash{};  // this frame's view matrices' hashes by view (0: none)
uint64_t g_lod_picks[10] = {};               // draws by LOD index since the summary: 0 base, 1-8, 9 not known

void ReadTable(uint8_t* base, uint32_t mesh) {
  if (!mesh || !g_meshes_read.insert(mesh).second) return;
  const uint32_t count = U32(base, mesh + 0x14), table = U32(base, mesh + 0x18);
  if (!count || count > 8 || !table) return;
  LodTable t;
  t.count = count;
  float last = 0.0f;
  for (uint32_t i = 0; i < count; ++i) {
    const float at = F32(base, table + 8 * i + 4);
    if (!std::isfinite(at) || at < last) return;  // not a table (the switches ascend)
    t.switches[i] = last = at;
  }
  g_tables[mesh] = t;
  g_lod_of[mesh] = {mesh, 0};
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t lod = U32(base, table + 8 * i);
    if (lod && lod != mesh) g_lod_of.emplace(lod, std::make_pair(mesh, static_cast<int>(i + 1)));
  }
}

// At the start of SolidDraws: the bases the walk found, the soldiers' models and each view's camera
void BeginFrame(uint8_t* base, const Census& census) {
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (loads != g_draw_loads) {
    g_draw_loads = loads;
    g_tables.clear();
    g_lod_of.clear();
    g_meshes_read.clear();
  }
  std::vector<uint32_t> bases;
  {
    std::lock_guard<std::mutex> lock(g_take_mutex);
    bases.swap(g_new_bases);
    g_soldiers = g_bones_to_model;
  }
  for (uint32_t mesh : bases) ReadTable(base, mesh);
  // F: each view's matrix (scene +0x170, 16 floats) hashed; a view whose hash stays the same holds a still camera
  g_view_hash.fill(0);
  for (const auto& [scene, order] : census.scene_order) {
    if (order < 0 || order >= kViews || !Readable(scene + kSceneView + 60)) continue;
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0; i < 16; ++i) hash = (hash ^ g::ReadU32(base, scene + kSceneView + 4 * i)) * 1099511628211ull;
    g_view_hash[order] = hash | 1;
  }
}

// One of SolidDraws' draws (d complete: its world matrix and view-projection), into its FlickerFrom
void From(uint8_t* base, int view, uint32_t scene, uint32_t object, uint32_t surface, const ngl_vk_mesh_draw& d,
          FlickerFrom& f) {
  f.view = view;
  const uint32_t matrix = scene + kSceneView;
  if (Readable(matrix + 60)) {  // the object's place in the view's space (the view is rigid: its length the distance)
    float at[3];
    for (int c = 0; c < 3; ++c) {
      at[c] = g::ReadF32(base, matrix + 4 * (12 + c));
      for (int r = 0; r < 3; ++r) at[c] += d.world[12 + r] * g::ReadF32(base, matrix + 4 * (4 * r + c));
    }
    f.depth = at[2];
    f.dist = std::sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
  }
  // E (frustum edge): the surface's sphere (its first float4, 16-aligned: center and radius, as the vehicle probe reads
  // it) through the world matrix and the view-projection (Direct3D's row vectors): near the edge when the center's
  // distance past -1 or 1 on either axis is within the sphere's size there (at least 2% of the view)
  const uint32_t sphere = surface & ~0xFu;
  if (Readable(sphere + 0x0C)) {
    float local[4], center[3], scale = 0.0f;
    for (int i = 0; i < 4; ++i) local[i] = g::ReadF32(base, sphere + 4 * i);
    for (int c = 0; c < 3; ++c) {
      center[c] = d.world[12 + c];
      for (int r = 0; r < 3; ++r) center[c] += local[r] * d.world[4 * r + c];
    }
    for (int r = 0; r < 3; ++r) {
      scale = std::max(scale, std::sqrt(d.world[4 * r] * d.world[4 * r] + d.world[4 * r + 1] * d.world[4 * r + 1] +
                                        d.world[4 * r + 2] * d.world[4 * r + 2]));
    }
    float clip[4] = {};
    for (int c = 0; c < 4; ++c) {
      for (int r = 0; r < 3; ++r) clip[c] += center[r] * d.view_projection[4 * r + c];
      clip[c] += d.view_projection[12 + c];
    }
    const float radius = std::fabs(local[3]) * scale;
    if (std::isfinite(clip[3]) && std::isfinite(radius)) {
      if (clip[3] <= radius) {
        f.edge = true;  // the sphere reaches the eye's plane: the near plane cuts it
      } else {
        for (int axis = 0; axis < 2 && !f.edge; ++axis) {
          const float* p = d.view_projection;
          const float reach = radius * std::sqrt(p[axis] * p[axis] + p[4 + axis] * p[4 + axis] +
                                                 p[8 + axis] * p[8 + axis]) / clip[3];
          f.edge = std::fabs(std::fabs(clip[axis] / clip[3]) - 1.0f) <= std::max(reach, 0.02f);
        }
      }
    }
  }
  if (d.corners) {  // E: a skinned draw's animated model, by its bones (pose_blend.cpp's model fields)
    const auto found = g_soldiers.find(U32(base, object + kObjectBones));
    if (found != g_soldiers.end()) {
      const uint32_t model = found->second;
      f.soldier = model;
      for (int k = 0; k < 3; ++k) f.soldier_class[k] = static_cast<int32_t>(U32(base, model + kModelClass + 4 * k));
      f.soldier_armed = U32(base, model + kModelArmed);
      if (kHasStamp) {
        f.soldier_stamp = U32(base, model + kModelStamp);
        f.soldier_latest = f.soldier_stamp == U32(base, kAnimUpdateCounter);
      }
    }
    return;  // a skinned model's +0x80 is a model with a skeleton, not an NGL mesh with a LOD table
  }
  // C: the mesh drawn (object +0x80) in its base's LOD table; a mesh not yet known may be a base itself
  if (!g_lod_of.count(f.model)) ReadTable(base, f.model);
  const auto lod = g_lod_of.find(f.model);
  if (lod != g_lod_of.end()) {
    f.lod_base = lod->second.first;
    f.lod_index = lod->second.second;
  }
  ++g_lod_picks[f.lod_index >= 0 && f.lod_index <= 8 ? f.lod_index : 9];
}
}  // namespace trace2

namespace framekinds {
int Of(uint64_t frame);  // below (fk1): the frame's game updates, -1 if not known
}  // namespace framekinds

// [rexglue-native thread2 helper tess] 2026-12-01 (debug, cod3_debug_ngl_side_prim_census): see the cvar.
namespace primcensus {
constexpr uint32_t kSurfacePrimitive = 0x64;   // xenos::PrimitiveType, as 0x82141108 passes it to the draw
constexpr uint32_t kSurfaceIndexCount = 0x58;  // 0: drawn without an index buffer (0x82143F70's choice)
constexpr uint32_t kNodeTechnique = 0x1C;      // as ReadPassBinding
constexpr uint32_t kTechniquePassCount = 0x08, kTechniquePasses = 0x0C;  // 0x82143F70 tessellates only with one pass
constexpr uint32_t kPassTessellationMode = 0x7C, kPassTessellationLevel = 0x80;
constexpr size_t kTopNames = 4;

int Every() { return REXCVAR_GET(cod3_debug_ngl_side_prim_census); }
bool On() { return Every() > 0; }

const char* TypeName(uint32_t type) {
  switch (type) {
    case 1: return "point list";
    case 2: return "line list";
    case 3: return "line strip";
    case 4: return "triangle list";
    case 5: return "triangle fan";
    case 6: return "triangle strip";
    case 8: return "rectangle list";
    case 12: return "line loop";
    case 13: return "quad list";
    case 14: return "quad strip";
    case 17: return "triangle patch";
    case 18: return "quad patch";
    default: return "other";
  }
}

struct NetFrame {
  uint64_t issued = 0, submitted = 0;
  std::map<std::string, uint64_t> drops;
  bool operator==(const NetFrame& o) const {
    return issued == o.issued && submitted == o.submitted && drops == o.drops;
  }
};

std::mutex g_mutex;  // the native take and the host draws (the GPU's thread)
uint64_t g_frames = 0;
std::map<std::string, uint64_t> g_window, g_run;               // "type, indexed, tessellated: outcome"
std::map<std::string, std::map<std::string, uint64_t>> g_names;  // non-list keys: their maps' names, whole run
std::map<std::string, uint64_t> g_host_window, g_host_run;     // the game's own draws by type (emulated GPU)
NetFrame g_net_frame, g_net_last;
NetFrame g_net_run;
uint64_t g_net_changes[4] = {}, g_net_frames[4] = {};          // by the frame's game updates 0, 1, 2+, not known

// The first texture's own name of the material (an old class's: its one texture), and whether any is "cloth_masked"
std::string MaterialName(uint8_t* base, uint32_t material, bool old_class, bool* cloth) {
  *cloth = false;
  std::string first;
  const auto own = [&](uint32_t texture) { return GameTexture(base, texture).Name(""); };
  if (!Pointer(material)) return "-";
  if (old_class) {
    first = own(MaterialTexture(base, material));
  } else {
    const TextureList textures(base, material);
    if (!textures.Bound()) return "-";
    for (const TextureSlot& slot : textures) {
      const std::string name = own(slot.texture);
      if (name.empty()) continue;
      if (first.empty()) first = name;
      if (Lower(name).find("cloth_masked") != std::string::npos) *cloth = true;
    }
  }
  if (Lower(first).find("cloth_masked") != std::string::npos) *cloth = true;
  return first.empty() ? "-" : first;
}

// One surface of the native take: read when made, counted when it goes out of scope (a continue included)
class Note {
 public:
  Note(uint8_t* base, const Solid& s, const std::vector<ngl_vk_mesh_draw>& draws)
      : on_(On()), draws_(draws), start_(draws.size()) {
    if (!on_) return;
    const uint32_t surface = g::ReadU32(base, s.node + kNodeSurface);
    if (Pointer(surface) && Readable(surface + kSurfacePrimitive)) {
      type_ = g::ReadU32(base, surface + kSurfacePrimitive);
      indexed_ = g::ReadU32(base, surface + kSurfaceIndexCount) != 0;
    }
    if (s.old_class == kNotOld) {
      const uint32_t technique = g::ReadU32(base, s.node + kNodeTechnique);
      if (Pointer(technique) && Readable(technique + kTechniquePasses)) {
        const uint32_t passes = g::ReadU32(base, technique + kTechniquePassCount);
        const uint32_t pass = g::ReadU32(base, technique + kTechniquePasses);
        if (passes == 1 && Pointer(pass) && Readable(pass + kPassTessellationLevel)) {
          const uint32_t mode = g::ReadU32(base, pass + kPassTessellationMode);
          if (mode != 0xFFFFFFFFu) {
            tessellated_ = true;
            mode_ = mode;
            level_ = g::ReadF32(base, pass + kPassTessellationLevel);
          }
        }
      }
    }
    bool cloth = false;
    name_ = MaterialName(base, g::ReadU32(base, s.node + kNodeMaterial), s.old_class != kNotOld, &cloth);
    net_ = tessellated_ || cloth;
  }
  ~Note() {
    if (!on_) return;
    const bool drawn = submitted_ || (why_.empty() && draws_.size() > start_);
    const std::string outcome = drawn ? (type_ == 4 ? "drawn as a list" : "drawn as a list (not the game's type)")
                                      : "dropped: " + (why_.empty() ? std::string("later (see the left-out lines)")
                                                                    : why_);
    std::string key = fmt::format("{} ({}), {}", TypeName(type_), type_, indexed_ ? "indexed" : "no index buffer");
    if (tessellated_) key += fmt::format(", tessellated mode {} level {:g}", mode_, level_);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_window[key + ": " + outcome]++;
    g_run[key + ": " + outcome]++;
    if (type_ != 4 || tessellated_ || !indexed_) g_names[key][name_]++;
    if (net_) {
      g_net_frame.issued++;
      if (drawn) {
        g_net_frame.submitted++;
      } else {
        g_net_frame.drops[why_.empty() ? std::string("later (see the left-out lines)") : why_]++;
      }
    }
  }
  void Drop(const std::string& why) { why_ = why; }
  void Submitted() { submitted_ = true; }  // drawn by another way (held water, the gloves)

 private:
  bool on_;
  const std::vector<ngl_vk_mesh_draw>& draws_;
  size_t start_;
  uint32_t type_ = 0, mode_ = 0;
  float level_ = 0.0f;
  bool indexed_ = false, tessellated_ = false, net_ = false, submitted_ = false;
  std::string why_, name_;
};

// The game's own Direct3D draws (the emulated GPU's hook): by type, and tessellated by its VGT registers
void OnHostDraw(const RexHostDraw* draw, const uint32_t* registers, uint32_t register_count) {
  if (!On()) return;
  constexpr uint32_t kOutputPath = 0x2284, kHosControl = 0x2285, kHosMaxLevel = 0x2286;  // register_table.inc
  std::string key = fmt::format("{} ({}), {}", TypeName(draw->primitive_type), draw->primitive_type,
                                draw->indexed ? "indexed" : "auto-indexed");
  if (draw->major_mode_explicit && registers && register_count > kHosMaxLevel &&
      (registers[kOutputPath] & 3) == 1) {
    float level;
    std::memcpy(&level, &registers[kHosMaxLevel], sizeof level);
    key += fmt::format(", tessellated mode {} level {:g}", registers[kHosControl] & 3, level);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_host_window[key]++;
  g_host_run[key]++;
}

std::string Join(const std::map<std::string, uint64_t>& counts) {
  std::string s;
  for (const auto& [key, n] : counts) s += fmt::format("{}{} {}", s.empty() ? "" : "; ", key, n);
  return s.empty() ? "none" : s;
}

// The frame's end (after SolidDraws' loop): the net watch's frame line when it changed, the summary every N frames
void EndFrame(uint64_t frame) {
  if (!On()) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  const int updates = framekinds::Of(frame);
  const int bin = updates < 0 ? 3 : updates >= 2 ? 2 : updates;
  ++g_net_frames[bin];
  if (!(g_net_frame == g_net_last)) {
    ++g_net_changes[bin];
    REXLOG_INFO("cod3: ngl side: tess net frame {} (game updates {}): issued {}, submitted {}, dropped: {}", frame,
                updates, g_net_frame.issued, g_net_frame.submitted, Join(g_net_frame.drops));
  }
  g_net_run.issued += g_net_frame.issued;
  g_net_run.submitted += g_net_frame.submitted;
  for (const auto& [why, n] : g_net_frame.drops) g_net_run.drops[why] += n;
  g_net_last = g_net_frame;
  g_net_frame = NetFrame{};
  if (++g_frames % static_cast<uint64_t>(Every()) != 0) return;
  std::string names;
  for (const auto& [key, by_name] : g_names) {
    std::vector<std::pair<uint64_t, std::string>> top;
    for (const auto& [name, n] : by_name) top.emplace_back(n, name);
    std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    names += fmt::format("{}[{}:", names.empty() ? "" : " ", key);
    for (size_t i = 0; i < top.size() && i < kTopNames; ++i)
      names += fmt::format(" \"{}\" {}", top[i].second, top[i].first);
    names += "]";
  }
  REXLOG_INFO("cod3: ngl side: tess census frame {} ({} frames): surfaces this window: {}; whole run: {}; names "
              "(non-list, tessellated or unindexed, whole run): {}; the game's draws this window: {}; whole run: {}; "
              "net watch whole run: issued {}, submitted {}, dropped: {}; frames with a net change (updates "
              "0/1/2+/not known) {}/{}/{}/{} of {}/{}/{}/{}",
              frame, g_frames, Join(g_window), Join(g_run), names.empty() ? "none" : names, Join(g_host_window),
              Join(g_host_run), g_net_run.issued, g_net_run.submitted, Join(g_net_run.drops), g_net_changes[0],
              g_net_changes[1], g_net_changes[2], g_net_changes[3], g_net_frames[0], g_net_frames[1],
              g_net_frames[2], g_net_frames[3]);
  g_window.clear();
  g_host_window.clear();
}
}  // namespace primcensus

// [rexglue-native thread2 vmalign] 2026-12-07: the frame's render instant for the fades (g_live_clock_us, below)
int64_t FadeClockUs();
#if defined(NGL_VK_LOD_DITHER)
// =====================================================================================================================
// [rexglue-native thread2 vmalign] 2026-12-07 part B wiring (helpers/vmalign/VMALIGN.md section 6; owner 2026-12-07:
// no pop-in at any frame rate, "better than the console"). Four render-only fades, each behind its own setting, all
// off by default (each is drawn as the game draws it until its proof row, VMALIGN.md section 7 V6, passes):
//   cod3_native_fade_lod          (1) a change of a thing's level of detail crossfades with a dither over 150 ms;
//   cod3_native_fade_lights       (2) the point lights' places and colors eased per drawn frame (tau 40 ms);
//   cod3_native_fade_model_light  (3) a soldier's light from the grid (the keep-3-strongest swaps) eased (tau 60 ms);
//   cod3_native_fade_tess         (4) a tessellated net's level moves 8 levels a second, the two whole levels between
//                                     crossfaded by the same dither (the console snaps from one to the other).
// Nothing here writes guest memory: the game's level choice (0x8214C708), its light ranking and lights, the drawn
// bit (+0xC4), the cull and everything gameplay, scripts and AI read stay the game's. Only what is drawn changes, and
// only how a change of the game's choice is shown: no threshold moves, nothing is chosen differently.
// Every span is in real milliseconds of the frame's render instant (the frame's clock, rn92c's FrameClockMicroseconds,
// as the drawn list's; steady time where there is none: cod3mp), never a frame count (render_fade_test: equal lengths
// at caps 20/30/60/144/uncapped, a 30-144 swing and hitches). Split screen: one setting for the whole screen (the
// same rule for every player; no _p2.._p4), and every state per view (tr8::ViewOf, the player's part of the screen):
// a view's fades never read another's. A cut in a view (its eye moved more than 128 units between two drawn frames:
// a teleport, a camera cut, a respawn), a view that was not in the last picture or whose part changed, and a level
// load reset that view's fades (drawn as the game's at once, no smear). Memory is made once when a setting is first
// on (FrameMap::Init; the kept draws' vectors grow to the largest frame and stay); each pass is linear in the draws.
namespace fadewire {
namespace rf = cod3::render_fade;
constexpr double kLodSpanMs = 150.0;           // (1) the crossfade's length
// (2) and (3): only swaps are faded (render_fade.h SwapEase): A-B-A within 250 ms, remembered 1 s after its last turn,
// each turn's difference fading with tau; every other change is the game's on its frame, and no place is eased
constexpr rf::SwapTiming kLightSwap{40.0f, 250.0f, 1000.0f, 1.0f / 16.0f, 1.0f / 1024.0f};
constexpr rf::SwapTiming kModelSwap{60.0f, 250.0f, 1000.0f, 1.0f / 16.0f, 1.0f / 1024.0f};
constexpr float kLightReach = 64.0f;           // (2) a light moved farther in one drawn frame is another (or a jump)
constexpr float kTessLevelsPerSecond = 8.0f;   // (4) one level in 125 ms
constexpr float kCutUnits = 128.0f;            // server_step.cpp's kMaxSmoothedMove: farther is a teleport
constexpr size_t kLodRecords = 8192, kModelRecords = 1024, kTessRecords = 512, kFamilies = 16384;  // powers of 2
constexpr int kModelFloats = 3 + 3 + 3 + 9 + 9 + 27 + 24;  // ambient, light, extra lights, irradiance, grid colors

// A level-of-detail draw kept for the frame after (its notes as SolidDraws made them for it)
struct Held {
  ngl_vk_mesh_draw d;
  uint32_t surface = 0;
  bool game_lit = false;
};
struct ModelLight {
  rf::SwapEase<kModelFloats> ease;
  uint32_t shape = 0;   // what its numbers are (rows, grid, light count): another shape is taken at once
  uint64_t frame = 0;   // the last drawn frame it was drawn in
};
struct TessMorph {
  rf::LevelMorph morph;
  uint64_t frame = 0;
};
// A mesh's place in a level-of-detail table (0x8214C708: base +0x14 how many, +0x18 {mesh, switch depth} pairs,
// ascending): base 0, level -1 for a mesh that is no base and whose base has not been drawn yet
struct Family {
  uint32_t base = 0;
  int level = -1;
};
struct View {
  rf::ViewCut cut;
  rf::LodCrossfade<Held> lod;
  rf::LightTracks lights;
  rf::FrameMap<ModelLight> model;
  rf::FrameMap<TessMorph> tess;
  void Reset() {
    cut = rf::ViewCut{};
    if (lod.Ready()) lod.Reset();
    lights.Reset();
    model.Clear();
    tess.Clear();
  }
};
struct State {
  rf::ViewSlots slots;
  View views[rf::kViews];
  rf::FrameMap<Family> families;
  uint32_t loads = ~0u;
  uint64_t frame = 0;
  double now_ms = 0.0;
  bool lod = false, lights = false, model = false, tess = false;  // this frame's settings
  bool any_before = false;
  int log_left = 0;
};
State& S() {  // the one thread that builds a frame (SolidDraws and the rest of LiveFrame)
  static State s;
  return s;
}

uint64_t Mix64(uint64_t h, uint64_t v) {
  h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
  h ^= h >> 31;
  h *= 0xBF58476D1CE4E5B9ull;
  return h ^ (h >> 29);
}
uint64_t PlaceKey(uint64_t h, const float world[16]) {  // the thing's place to 1/16 unit and its first axis to 1/1024
  for (int i = 12; i < 15; ++i) h = Mix64(h, static_cast<uint64_t>(std::llround(double(world[i]) * 16.0)));
  for (int i = 0; i < 3; ++i) h = Mix64(h, static_cast<uint64_t>(std::llround(double(world[i]) * 1024.0)));
  return h;
}

// Start of SolidDraws: this frame's settings and render instant; a new level resets everything
void BeginFrame(uint64_t frame) {
  State& s = S();
  s.lod = REXCVAR_GET(cod3_native_fade_lod);
  s.lights = REXCVAR_GET(cod3_native_fade_lights);
  s.model = REXCVAR_GET(cod3_native_fade_model_light);
  s.tess = REXCVAR_GET(cod3_native_fade_tess);
  const bool any = s.lod || s.lights || s.model || s.tess;
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (!any || loads != s.loads || !s.any_before) {  // off, a new level, or just turned on: nothing carried over
    s.slots.Reset();
    for (View& v : s.views) v.Reset();
    s.families.Clear();
    s.loads = loads;
  }
  s.any_before = any;
  if (!any) return;
  if (!s.families.Ready()) {  // made once, the first time any is on
    s.families.Init(kFamilies);
    for (View& v : s.views) {
      v.lod.Init(kLodRecords);
      v.model.Init(kModelRecords);
      v.tess.Init(kTessRecords);
    }
    s.log_left = REXCVAR_GET(cod3_debug_fade_log);
  }
  s.frame = frame;
  const int64_t clock_us = FadeClockUs();
  const double now_ms = clock_us > 0 ? static_cast<double>(clock_us) / 1000.0
                                     : std::chrono::duration<double, std::milli>(
                                           std::chrono::steady_clock::now().time_since_epoch()).count();
  s.now_ms = std::max(s.now_ms, now_ms);  // never backward (a held list's clock is its own frame's)
  if (s.lod) {
    for (View& v : s.views) v.lod.BeginFrame(frame);
  }
}
bool Any() {
  const State& s = S();
  return s.lod || s.lights || s.model || s.tess;
}

// The draw's view (its player's part of the screen), reset when it is new in this frame
View& ViewFor(int32_t x, int32_t y, uint32_t w, uint32_t h) {
  State& s = S();
  const int k = std::clamp(tr8::ViewOf(x, y, w, h), 0, rf::kViews - 1);
  if (s.slots.Note(k, x, y, w, h, s.frame)) s.views[k].Reset();
  return s.views[k];
}
View& ViewFor(const ngl_vk_mesh_draw& d) { return ViewFor(d.scissor_x, d.scissor_y, d.scissor_width, d.scissor_height); }

// SolidDraws, a world view's camera (once a frame a view, before its draws): a cut resets the view's fades
void NoteCamera(const float view_projection[16], int32_t x, int32_t y, uint32_t w, uint32_t h) {
  if (!Any()) return;
  View& v = ViewFor(x, y, w, h);
  float eye[3];
  if (rf::EyeOf(view_projection, eye) && v.cut.Note(eye, kCutUnits)) {
    const rf::ViewCut kept = v.cut;
    v.Reset();
    v.cut = kept;
  }
}

Family FamilyOf(uint8_t* base, uint32_t mesh) {
  State& s = S();
  bool created = false;
  Family* f = s.families.Get(mesh, 0, &created);
  if (!f) return Family{};
  if (!created) return *f;
  const uint32_t count = Pointer(mesh) && Readable(mesh + 0x18) ? g::ReadU32(base, mesh + 0x14) : 0;
  const uint32_t table = count ? g::ReadU32(base, mesh + 0x18) : 0;
  if (!count || count > 8 || !Pointer(table) || !Readable(table + 8 * count - 4)) return *f;  // no base
  float last = 0.0f;
  for (uint32_t i = 0; i < count; ++i) {  // as trace2::ReadTable: the switches ascend
    const float at = g::ReadF32(base, table + 8 * i + 4);
    if (!std::isfinite(at) || at < last) return *f;
    last = at;
  }
  *f = Family{mesh, 0};
  const Family whole = *f;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t lod = g::ReadU32(base, table + 8 * i);
    if (!Pointer(lod) || lod == mesh) continue;
    bool made = false;
    if (Family* g = s.families.Get(lod, 0, &made)) *g = Family{mesh, static_cast<int>(i + 1)};
  }
  return whole;
}

// (1) and (3), just before SolidDraws appends d at `index`. (1): a rigid draw of a level-of-detail table's mesh, in a
// world view, opaque or cut out: its fade decided and the draw kept for the frame after. (3): a lit skinned draw's
// model light's swaps faded (a one-way change is the game's on its frame).
void AtDraw(uint8_t* base, uint32_t object, uint32_t surface, bool skinned, bool front, bool decal, bool water,
            bool game_lit, ngl_vk_mesh_draw& d, size_t index) {
  State& s = S();
  if (s.lod && !skinned && !front && !decal && !water && d.alpha != NGL_VK_ALPHA_BLEND && !d.corners &&
      Readable(object + kObjectModel + 4)) {
    const Family fam = FamilyOf(base, g::ReadU32(base, object + kObjectModel));
    if (fam.base) {
      View& v = ViewFor(d);
      const uint64_t key = PlaceKey(Mix64(fam.base, 0x10Dull), d.world);
      bool fading = false;
      float alpha = 0.0f;
      uint32_t salt = 0;
      auto* r = v.lod.Note(key, fam.level, s.frame, s.now_ms, kLodSpanMs, index, &fading, &alpha, &salt);
      if (r) {
        Held h;
        h.d = d;
        h.surface = surface;
        h.game_lit = game_lit;
        v.lod.Keep(r, h, s.frame);
        if (fading) {
          d.lod_dither = NGL_VK_LOD_DITHER_TAG | (salt & NGL_VK_LOD_DITHER_SALT_MASK);
          d.lod_alpha = alpha;
        }
        if (r->ended_ms >= 0.0 && r->sample == index && s.log_left > 0) {  // once a fade (its first draw)
          --s.log_left;
          REXLOG_INFO("cod3: fade1 lod view {} key {:016X} start {:.3f} end {:.3f} span {:.0f} d {:.3f} (frame {})",
                      tr8::ViewOf(d), key, s.now_ms - r->ended_ms, s.now_ms, kLodSpanMs, r->max_dt_ms, s.frame);
        }
      }
    }
  }
  if (s.model && skinned && d.lit && !d.lightmap && Readable(object + kObjectBones + 4)) {
    View& v = ViewFor(d);
    const uint64_t key = Mix64(Mix64(g::ReadU32(base, object + kObjectBones), surface), front ? 2 : 1);
    bool created = false;
    ModelLight* m = v.model.Get(key, s.frame, &created);
    if (m) {
      const uint32_t shape = d.irradiance_rows | (d.grid_cube ? 0x100u : 0u) | (d.light_saturate ? 0x200u : 0u);
      const bool cut = created || m->frame + 1 != s.frame || m->shape != shape;
      float y[kModelFloats], out[kModelFloats];
      int n = 0;
      for (int i = 0; i < 3; ++i) y[n++] = d.ambient[i];
      for (int i = 0; i < 3; ++i) y[n++] = d.light_direction[i];
      for (int i = 0; i < 3; ++i) y[n++] = d.light_color[i];
      for (int l = 0; l < 3; ++l)
        for (int i = 0; i < 3; ++i) y[n++] = d.extra_light_direction[l][i];
      for (int l = 0; l < 3; ++l)  // a light past the game's count is dark (one leaving the top 3 in a swap fades out)
        for (int i = 0; i < 3; ++i) y[n++] = l < static_cast<int>(d.extra_light_count) ? d.extra_light_color[l][i] : 0.0f;
      for (int r = 0; r < 9; ++r)
        for (int i = 0; i < 3; ++i) y[n++] = d.irradiance[r][i];
      for (int c = 0; c < 6; ++c)
        for (int i = 0; i < 4; ++i) y[n++] = d.grid_colors[c][i];
      const bool eased = m->ease.Step(y, s.now_ms, kModelSwap, cut, out);
      m->shape = shape;
      m->frame = s.frame;
      if (!eased) return;  // no swap fading: the draw keeps the game's values, bit for bit
      const auto unit = [](float* v3) {
        const float len = std::sqrt(v3[0] * v3[0] + v3[1] * v3[1] + v3[2] * v3[2]);
        if (len > 1.0e-6f && std::isfinite(len))
          for (int i = 0; i < 3; ++i) v3[i] /= len;
      };
      n = 0;
      for (int i = 0; i < 3; ++i) d.ambient[i] = out[n++];
      for (int i = 0; i < 3; ++i) d.light_direction[i] = out[n++];
      if (std::fabs(d.light_direction[0]) + std::fabs(d.light_direction[1]) + std::fabs(d.light_direction[2]) > 0.0f)
        unit(d.light_direction);
      for (int i = 0; i < 3; ++i) d.light_color[i] = out[n++];
      for (int l = 0; l < 3; ++l) {
        for (int i = 0; i < 3; ++i) d.extra_light_direction[l][i] = out[n++];
        unit(d.extra_light_direction[l]);
      }
      uint32_t count = d.extra_light_count;
      for (int l = 0; l < 3; ++l) {
        for (int i = 0; i < 3; ++i) d.extra_light_color[l][i] = out[n++];
        if (d.extra_light_color[l][0] + d.extra_light_color[l][1] + d.extra_light_color[l][2] > 1.0f / 512.0f)
          count = std::max<uint32_t>(count, static_cast<uint32_t>(l + 1));  // one leaving the top 3, fading out
      }
      d.extra_light_count = count;
      for (int r = 0; r < 9; ++r)
        for (int i = 0; i < 3; ++i) d.irradiance[r][i] = out[n++];
      for (int c = 0; c < 6; ++c)
        for (int i = 0; i < 4; ++i) d.grid_colors[c][i] = out[n++];
    }
  }
}

// (4), just before SolidDraws appends d: a tessellated surface (pt1's shape) drawn at the morph's level. Between two
// whole levels the lower is d (outgoing) and the upper goes in *partner (incoming), the same alpha and salt; true:
// append *partner after d (with d's notes). A level whose mesh can't be made: d as the game's.
bool Tess(uint8_t* base, uint32_t surface, const primtypes::Shape& shape, ngl_vk_mesh_draw& d,
          ngl_vk_mesh_draw* partner) {
  State& s = S();
  if (!s.tess || !shape.honor || !shape.tessellated || d.lod_dither) return false;
  const float whole = std::round(shape.level);
  if (!(std::fabs(shape.level - whole) <= 1.0e-3f) || whole < 0.0f || whole > 14.0f) return false;  // continuous
  View& v = ViewFor(d);
  const uint64_t key = PlaceKey(Mix64(surface, 0x7E55ull), d.world);
  bool created = false;
  TessMorph* t = v.tess.Get(key, s.frame, &created);
  if (!t) return false;
  if (created || t->frame + 1 != s.frame) t->morph = rf::LevelMorph{};  // not in the last picture: as the game's
  t->frame = s.frame;
  const float drawn = t->morph.Step(static_cast<int>(whole), s.now_ms, kTessLevelsPerSecond);
  const float low = std::floor(drawn);
  const float share = drawn - low;
  const auto mesh_at = [&](float level) -> uint32_t {
    if (level == whole) return d.mesh;  // the game's own level: its mesh as made
    primtypes::Shape other = shape;
    other.level = level;
    std::string why;
    Geometry geo;
    return MeshFor(base, surface, why, false, &geo, &other);
  };
  const uint32_t low_mesh = mesh_at(low);
  if (!low_mesh) return false;
  if (share * 4095.0f < 0.5f) {  // on a whole level
    d.mesh = low_mesh;
    return false;
  }
  const uint32_t high_mesh = mesh_at(low + 1.0f);
  if (!high_mesh) return false;
  const uint32_t salt = static_cast<uint32_t>((key >> 20) & NGL_VK_LOD_DITHER_SALT_MASK);
  *partner = d;
  d.mesh = low_mesh;
  d.lod_dither = NGL_VK_LOD_DITHER_TAG | NGL_VK_LOD_DITHER_OUTGOING | salt;
  d.lod_alpha = share;
  partner->mesh = high_mesh;
  partner->lod_dither = NGL_VK_LOD_DITHER_TAG | salt;
  partner->lod_alpha = share;
  return true;
}

// (1), after SolidDraws' loop: each fading thing's outgoing level, drawn again where and as this frame draws the thing
// (its place, its camera, its part of the screen from one of this frame's draws of it), dithered against it; not a
// shadow caster (the incoming level casts the thing's shadow). Appended with its notes (place, game light).
template <typename NoteFn>
void Outgoing(std::vector<ngl_vk_mesh_draw>& draws, NoteFn&& note) {
  State& s = S();
  if (!s.lod) return;
  for (View& v : s.views) {
    if (!v.lod.Ready()) continue;
    const size_t end = draws.size();  // the frame's draws before these (a sample is one of them)
    v.lod.ForEachOutgoing(s.frame, [&](const Held& h, const rf::LodCrossfade<Held>::Record& r) {
      if (r.sample >= end || draws.size() >= kMaxDraws) return;
      const ngl_vk_mesh_draw& now = draws[r.sample];
      ngl_vk_mesh_draw out = h.d;
      std::memcpy(out.world, now.world, sizeof out.world);
      std::memcpy(out.view_projection, now.view_projection, sizeof out.view_projection);
      out.scissor_x = now.scissor_x;
      out.scissor_y = now.scissor_y;
      out.scissor_width = now.scissor_width;
      out.scissor_height = now.scissor_height;
      out.shadow_caster = 0;
      out.lod_dither = NGL_VK_LOD_DITHER_TAG | NGL_VK_LOD_DITHER_OUTGOING | (r.salt & NGL_VK_LOD_DITHER_SALT_MASK);
      out.lod_alpha = r.fade.alpha;
      note(draws.size(), h.surface, h.game_lit, out);
      draws.push_back(out);
    });
  }
}

// (2), in LiveFrame once the frame's point lights are on its draws (the moving lights' pass): each draw's point
// lights with their color's swaps faded (the place always the game's), the same light the same in every draw of a view
void Lights(std::vector<ngl_vk_mesh_draw>& draws) {
  State& s = S();
  if (!s.lights) return;
  for (ngl_vk_mesh_draw& d : draws) {
    const uint32_t count = std::min<uint32_t>(d.point_light_count, 2);
    if (!count) continue;
    View& v = ViewFor(d);
    for (uint32_t k = 0; k < count; ++k) {
      float out[8];
      v.lights.Apply(d.point_light[k], s.frame, s.now_ms, kLightSwap, kLightReach, out);
      std::memcpy(d.point_light[k], out, sizeof out);
    }
  }
}
}  // namespace fadewire
#endif  // NGL_VK_LOD_DITHER
// [rexglue-native thread2 useglow] 2026-12-07: the p_objective pulse (cod3_native_objective_glow) into d.add_color.
// The pass's own pixel shader names its constants (PassConstantRegister: the plain names, the compiler's "__12_" and
// "__13_" left off), so the effect is told by Pulse_Rate and Tint together, and the NoShadows twin, whose registers
// are packed differently, is read the same way. Time is the value the game bound for this draw (ReadBound: as the
// game drew the object when that was kept), so the pulse follows the game's clock at any frame rate; when the pass
// doesn't take it from the value block, the scene's clock stands in (SceneWindTime: the world scene's time, the same
// game clock). TEMP2 0 when it isn't read (the effect's default). The arithmetic is the shader's, in 32-bit floats.
// False (and nothing changed) for any other draw, or when Tint or Pulse_Rate can't be read.
bool ObjectiveGlow(uint8_t* base, uint32_t node, uint32_t scene, ngl_vk_mesh_draw& d) {
#if defined(NGL_VK_ADD_COLOR)
  if (!REXCVAR_GET(cod3_native_objective_glow)) return false;
  const int pulse_at = PassConstantRegister(base, node, "Pulse_Rate");
  const int tint_at = pulse_at > 0 ? PassConstantRegister(base, node, "Tint") : -1;
  if (pulse_at <= 0 || tint_at <= 0) return false;
  const int temp_at = PassConstantRegister(base, node, "TEMP2");
  const int time_at = PassConstantRegister(base, node, "Time");
  const PassBinding binding = ReadPassBinding(base, node);
  if (!binding.ok) return false;
  float tint[3] = {}, rate = 0.0f, temp = 0.0f, seconds = 0.0f;
  if (!ReadBound(base, binding, static_cast<uint32_t>(tint_at), tint, 3) ||
      !ReadBound(base, binding, static_cast<uint32_t>(pulse_at), &rate, 1)) {
    return false;
  }
  if (temp_at <= 0 || !ReadBound(base, binding, static_cast<uint32_t>(temp_at), &temp, 1)) temp = 0.0f;
  const bool own_time = time_at > 0 && ReadBound(base, binding, static_cast<uint32_t>(time_at), &seconds, 1);
  if (!own_time) seconds = SceneWindTime(base, scene);
  // 612A0228's 25-27 and 35-41: phase = Time x (1 / (2 pi)) x Pulse_Rate + 0.5; s = sin(2 pi frac(phase) - pi)
  constexpr float kOneTurn = 6.28318548f, kPerTurn = 0.159154937f, kHalfTurn = 3.14159274f;  // c254.z, .y, -.x
  const float phase = seconds * kPerTurn * rate + 0.5f;
  const float s = std::sin((phase - std::floor(phase)) * kOneTurn - kHalfTurn);
  const float pulse = 0.5f * s + 0.5f;
  const float keep = 1.0f - temp;  // 24-25: r12 = (1 - TEMP2) x Tint
  for (int c = 0; c < 3; ++c) {
    const float v = tint[c] * keep * pulse;
    d.add_color[c] = std::isfinite(v) ? std::min(std::max(v, 0.0f), 1.0f) : 0.0f;
  }
  if (REXCVAR_GET(cod3_debug_ngl_side)) {
    static std::atomic<int> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
      REXLOG_INFO("cod3: ngl side: useglow objective draw (node {:08X}): Tint c{} {:.3f} {:.3f} {:.3f}, Pulse_Rate c{} "
                  "{:.3f}, TEMP2 c{} {:.3f}, Time {} {:.3f} -> pulse {:.3f}, added {:.3f} {:.3f} {:.3f}", node, tint_at,
                  tint[0], tint[1], tint[2], pulse_at, rate, temp_at, temp,
                  own_time ? "the pass's c" + std::to_string(time_at) : std::string("the scene's"), seconds, pulse,
                  d.add_color[0], d.add_color[1], d.add_color[2]);
    }
  }
  return true;
#else
  (void)base, (void)node, (void)scene, (void)d;
  return false;
#endif
}

// [rexglue-native thread2 useglow] 2026-12-07: cod3_debug_ngl_side_fallback_log. A pass's pixel shader object is the
// one at pass +0xB4 (ReadPassBinding's); its literal block's first 32 words, XXH64, name it (match its saved block
// against an SDK dump with match_shader.py for the SDK's name). Once per id, the first 64.
void LogPlainFallback(uint8_t* base, uint32_t node, uint32_t material, const ngl_vk_mesh_draw& d) {
  const uint32_t technique = Pointer(node) && GrassReadable(node + 0x1C) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = Pointer(technique) && GrassReadable(technique + 0x0C) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!Pointer(pass) || !GrassReadable(pass + 0xB8)) return;
  const uint32_t shader = g::ReadU32(base, pass + 0xB4);
  if (!Pointer(shader) || !GrassReadable(shader + 0x1C)) return;
  const uint32_t block = g::ReadU32(base, shader + 0x18);
  if (!Pointer(block) || !GrassReadable(block + 4 * 31)) return;
  uint8_t bytes[128];
  for (uint32_t i = 0; i < 32; ++i) {
    const uint32_t w = g::ReadU32(base, block + 4 * i);
    std::memcpy(bytes + 4 * i, &w, 4);
  }
  const uint64_t id = Xxh64(bytes, sizeof bytes);
  {
    static std::mutex mutex;
    static std::vector<uint64_t> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 64 || std::find(seen.begin(), seen.end(), id) != seen.end()) return;
    seen.push_back(id);
  }
  REXLOG_INFO("cod3: ngl side: useglow plain fallback: pixel shader {:016X} (object {:08X}), effect {}, {}{}{}, "
              "samplers: {}", id, shader, PassEffect(base, node), d.normal_map ? "bumped" : "not bumped",
              d.specular_map ? ", specular map" : "", d.lit ? ", lit" : "", SamplerNames(base, material));
  LogPassBinding(base, node, "useglow fallback");
}

// [rexglue-native thread2 helper fuelplnt] 2026-12-08 (cod3_native_game_casters): an object's place (its world
// matrix's last row, +0x30..+0x38) as the bits nglListAddMesh (0x8214CD00) copied from the matrix it was handed. The
// game hands the same matrix to the entity's own add and to its shadow add (0x8242D080: 0x8214D140 and 0x82427C10 both
// take local_150), so the view's object and the shadow scenes' object stand at the same bits; their surfaces may differ
// (each add picks its mesh's level of detail for its own scene's camera, 0x8214C708), so the place alone is the key.
struct CasterPlace {
  uint32_t bits[3] = {};
  bool operator==(const CasterPlace& o) const {
    return bits[0] == o.bits[0] && bits[1] == o.bits[1] && bits[2] == o.bits[2];
  }
};
struct CasterPlaceHash {
  size_t operator()(const CasterPlace& p) const noexcept {
    return (static_cast<size_t>(p.bits[0]) * 0x9E3779B1u) ^ (static_cast<size_t>(p.bits[1]) * 0x85EBCA77u) ^
           (static_cast<size_t>(p.bits[2]) * 0xC2B2AE3Du);
  }
};
bool CasterPlaceOf(uint8_t* base, uint32_t node, CasterPlace& out) {
  const uint32_t object = g::ReadU32(base, node + kNodeObject);
  if (!Pointer(object) || !Readable(object + 0x38)) return false;
  for (uint32_t i = 0; i < 3; ++i) out.bits[i] = g::ReadU32(base, object + 0x30 + 4 * i);
  return true;
}
// A scene the game draws a sun shadow map into: a depth target and no color target ("the light's scenes (shadow
// casters) have a depth target only", rn48k), not the world, and not a split-screen player's view of it.
bool GameShadowScene(uint8_t* base, uint32_t scene, uint32_t world_scene) {
  if (scene == world_scene || !Readable(scene + kSceneDepthTarget + 4)) return false;
  if (g::ReadU32(base, scene + kSceneColorTarget) != 0 || g::ReadU32(base, scene + kSceneDepthTarget) == 0) return false;
  ngl_vk_mesh_draw part{};
  return !SplitScissor(base, scene, part);
}
// The places of the objects in the game's shadow scenes this frame (kept between frames to reuse their room).
const std::unordered_set<CasterPlace, CasterPlaceHash>& GameCasterPlaces(uint8_t* base, const Census& census,
                                                                         uint32_t world_scene) {
  static thread_local std::unordered_set<CasterPlace, CasterPlaceHash> places;
  static thread_local std::unordered_map<uint32_t, bool> shadow_scene;
  places.clear();
  shadow_scene.clear();
  for (const Solid& s : census.solids) {
    auto kind = shadow_scene.find(s.scene);
    if (kind == shadow_scene.end()) kind = shadow_scene.emplace(s.scene, GameShadowScene(base, s.scene, world_scene)).first;
    CasterPlace place;
    if (kind->second && CasterPlaceOf(base, s.node, place)) places.insert(place);
  }
  return places;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: the draws each node of a water scene added in
// SolidDraws' loop (Solid::water_order), for the tail (TailDraws); a reused buffer (no allocation once grown), filled
// only in scenes with a cdWater node
struct TailSpan {
  uint32_t scene;
  size_t from, to;
  int order;
  bool water;
  bool operator==(const TailSpan&) const = default;
};
thread_local std::vector<TailSpan> g_tail_spans;  // the frame's, on the thread that builds it
struct TailSpanNote {  // made at the top of the loop's body: notes the node's draws whatever way the body ends
  const Solid& solid;
  const std::vector<ngl_vk_mesh_draw>& draws;
  std::vector<TailSpan>& spans;
  size_t from;
  TailSpanNote(const Solid& s, const std::vector<ngl_vk_mesh_draw>& d, std::vector<TailSpan>& into)
      : solid(s), draws(d), spans(into), from(d.size()) {}
  ~TailSpanNote() {
    if (solid.water_order != 0 && draws.size() > from) {
      spans.push_back(TailSpan{solid.scene, from, draws.size(), solid.water_order, solid.old_class == kOldWater});
    }
  }
};
#if defined(NGL_VK_TAIL_DRAW)
// A water draw the tail takes (ngl_vk.c's tail_water_kind: the blended pair it has twins for)
bool TailWaterDraw(const ngl_vk_mesh_draw& d) {
  return d.alpha == NGL_VK_ALPHA_BLEND && (d.blend == NGL_VK_BLEND_ALPHA || d.blend == NGL_VK_BLEND_ALPHA_DEPTH) &&
         !d.effect_layer && !d.soft_depth;
}
#endif
// The game draws a scene's opaque list in key order with the list's depth write on (Batch 8 item 1), so a cdWater
// node there writes depth and every node keyed after it (and the late list, drawn after the opaque list) is drawn
// after it: under its surface such a node is hidden. ngl_vk draws a scene's opaque draws in its first half and the
// water in its blended half, so those nodes came before the water (Census::after_water_opaque). Here, per scene, the
// water's draws are marked NGL_VK_TAIL_WATER and every draw of a node after it NGL_VK_TAIL_AFTER: ngl_vk draws them
// after the first half's other draws, in this order (the game's), the moved draws still opaque (their sun shadow, MSAA
// twins and camo as before), so each one lies under the water as on the console. A scene is left as before, its nodes
// counted, when ngl_vk can't draw the tail, when its water made no draw the tail takes, or when a node keyed before
// the water has a blended draw (it comes in ngl_vk's blended half, after the water: under it, it would be hidden,
// where the game draws it first). Returns the nodes after a water node not handled; *handled: those handled.
int TailDraws(std::vector<ngl_vk_mesh_draw>& draws, Reasons& left_out, int* handled) {
  int unhandled = 0;
  *handled = 0;
#if defined(NGL_VK_TAIL_DRAW)
  const bool on = REXCVAR_GET(cod3_native_water_tail);
  const bool ready = on && ngl_vk_tail_ready() != 0;
  for (size_t from = 0; from < g_tail_spans.size();) {
    size_t to = from;
    while (to < g_tail_spans.size() && g_tail_spans[to].scene == g_tail_spans[from].scene) ++to;
    bool blended_before = false, water = false;
    int after_nodes = 0;
    for (size_t k = from; k < to; ++k) {
      const TailSpan& span = g_tail_spans[k];
      for (size_t i = span.from; i < std::min(span.to, draws.size()); ++i) {
        if (span.order < 0 && draws[i].alpha == NGL_VK_ALPHA_BLEND) blended_before = true;
        if (span.order > 0 && span.water && TailWaterDraw(draws[i])) water = true;
      }
      if (span.order > 0 && !span.water) after_nodes++;
    }
    const char* why = !on      ? "(oldclasses: a water scene left as before: cod3_native_water_tail off)"
                      : !ready ? "(oldclasses: a water scene left as before: ngl_vk can't draw the tail)"
                      : blended_before
                          ? "(oldclasses: a water scene left as before: a node keyed before its water has a blended draw)"
                      : !water ? "(oldclasses: a water scene left as before: its water made no draw the tail takes)"
                               : nullptr;
    if (why) {
      left_out[why]++;
      unhandled += after_nodes;
    } else {
      for (size_t k = from; k < to; ++k) {
        const TailSpan& span = g_tail_spans[k];
        if (span.order <= 0) continue;
        for (size_t i = span.from; i < std::min(span.to, draws.size()); ++i) {
          if (!span.water) {
            draws[i].tail_draw = NGL_VK_TAIL_AFTER;
          } else if (TailWaterDraw(draws[i])) {
            draws[i].tail_draw = NGL_VK_TAIL_WATER;
          }
        }
      }
      *handled += after_nodes;
    }
    from = to;
  }
#else
  for (const TailSpan& span : g_tail_spans) unhandled += span.order > 0 && !span.water;
  (void)draws;
  (void)left_out;
#endif
  g_tail_spans.clear();
  return unhandled;
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
