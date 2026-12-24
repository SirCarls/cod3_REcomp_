// ngl_side/20_lights_and_draw_watch.inc: part 20 of 33 of ngl_side.cpp, 896 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [acct2-bro] 2026-11-13 rn66a: the lights cdSimple's own draw hands its vertex shader (see
// cod3_debug_ngl_side_simple_light): the set's ambient and the first four lights of the object's list, as 0x82150F18
// and 0x82150498 make them. The game puts each light it takes in front of its list, so the first four are the
// group's last four.
// rn66b: the positional lights too. 0x82150F18 lists a kind 0 only when its place is within its reach plus the
// model's radius of the model's middle (model +0x20 the middle, +0x2C the radius, through the object's rows), a
// kind 5 always (kinds 6 and 7 never). 0x82150108 makes each a light that travels from its place to that middle,
// its color (data +0x10) times saturate(1 - (the distance - data +0x20) / (data +0x24 - data +0x20)); closer than
// a thousandth of a unit: straight along y at its full color.
constexpr uint32_t kSceneLightSet = 0x36C;  // the scene's own light set, for an object without one
constexpr uint32_t kSimpleCull = 0x14;      // rn67a: in cdSimple's material: 2 both sides drawn, else one side
constexpr uint32_t kModelMiddle = 0x20;     // in the object's model (object +0x80): its middle, then its radius
struct SimpleLights {
  float ambient[3] = {};
  uint32_t count = 0;        // the lights taken, four at most
  float way[4][3] = {};      // the way each travels, in the world
  float color[4][3] = {};
  uint32_t listed = 0;       // the lights of the model's group in the set
  uint32_t positional = 0;   // of the lights the game would list, the positional ones
  uint32_t out_of_reach = 0; // kind 0 lights the game leaves out: the model is beyond their reach
  uint32_t set = 0;          // the set read
  bool own_set = false;      // it is the object's own (else the scene's)
  int group = -1;            // the model's light group (-1: none, the list stays empty)
  std::string kinds;         // rn66c (debug, filled when asked for): each listed light's kind and data
};

// [acct2-bro] 2026-11-13 rn68a: the cull mode a node's technique's first pass asks for: the pass's word at +0x30,
// as 0x82141180 reads it (2: D3DCULL_CW, 6: D3DCULL_CCW, anything else none). kCullUnread: the node's technique or
// pass can't be read.
// rn69b: and as 0x82141180 sets it: nothing while the scene being drawn has a word at +0x328 (kCullKept: the state
// stays as it was), and 2 and 6 swapped while the scene's +0x364 is 6. b44 took the word as it is and dropped the
// faces the game shows (m44a). The scene's two words are logged once per scene (LogSceneCull).
constexpr uint32_t kCullUnread = 0xFFFFFFFFu;
constexpr uint32_t kCullKept = 0xFFFFFFFEu;
constexpr uint32_t kSceneCullOff = 0x328;   // rn69b: 0x82141180 sets no cull mode while this is not 0
constexpr uint32_t kSceneCullSwap = 0x364;  // rn69b: and swaps 2 and 6 while this is 6
// rn70a: and what the GPU really gets in such a scene (every scene, t66): a pass's register writes are compiled once
// (its +0xDC, by 0x82155A90) and copied into the command stream as the pass starts (0x821563A8), before its draw. The
// block at +0x40 writes PA_SU_SC_MODE_CNTL alone (header 0x2205), its value at +0x44: the low three bits are the
// mode (bit 0 drops the front faces, bit 1 the back ones, bit 2 makes the clockwise winding the front). viewmodel_
// flip.cpp found the block (claude-9b, 2026-10-27); rd35 (the GPU's own states, rn44q) has 2 on most of The Mace's
// draws, which b44's inside-out picture (it dropped the other side) agrees with. The view model's scene, marked by
// viewmodel_flip.cpp while the gun is mirrored, gets bit 2 turned, as that file turns the game's copy. kCullKept: the
// pass has no compiled block yet (0x82143F70 makes it at the pass's first draw), or the block doesn't set the mode.
constexpr uint32_t kPassCompiled = 0xDC;
constexpr uint32_t kCompiledCullHeader = 0x40, kCompiledCull = 0x44;
constexpr uint32_t kCullRegisterHeader = 0x2205;  // a PM4 type-0 header: the one register PA_SU_SC_MODE_CNTL
constexpr uint32_t kSceneNameWord = 0x428;        // the scene's name (viewmodel_flip.cpp's kSceneName)
#if defined(COD3_MP)
constexpr uint32_t kMirroredViewModels = 0x8207994C + 6;  // viewmodel_flip.cpp's mark: "ViewModels" in the name
#else
constexpr uint32_t kMirroredViewModels = 0x8207A154 + 6;
#endif
void LogSceneCull(uint32_t scene, uint32_t off, uint32_t swap);  // (below)
uint32_t PassCullMode(uint8_t* base, uint32_t node, uint32_t scene = 0) {
  const uint32_t technique = GrassReadable(node + 0x1C) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique + 0x0C) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!Pointer(technique) || !Pointer(pass) || !GrassReadable(pass + 0x30)) return kCullUnread;
  const uint32_t word = g::ReadU32(base, pass + 0x30);
  const uint32_t cull = word == 2 || word == 6 ? word : 0;
  if (!scene) return cull;  // rn68a's count: the word as it is
  if (!Pointer(scene) || !GrassReadable(scene + kSceneCullSwap)) return kCullUnread;
  const uint32_t off = g::ReadU32(base, scene + kSceneCullOff), swap = g::ReadU32(base, scene + kSceneCullSwap);
  LogSceneCull(scene, off, swap);
  if (off != 0) {  // rn70a: the pass's compiled mode
    const uint32_t compiled = GrassReadable(pass + kPassCompiled) ? g::ReadU32(base, pass + kPassCompiled) : 0;
    if (!Pointer(compiled) || !GrassReadable(compiled + kCompiledCull) ||
        g::ReadU32(base, compiled + kCompiledCullHeader) != kCullRegisterHeader) {
      return kCullKept;
    }
    const uint32_t mode = g::ReadU32(base, compiled + kCompiledCull) & 7;
    const bool turned =
        GrassReadable(scene + kSceneNameWord) && g::ReadU32(base, scene + kSceneNameWord) == kMirroredViewModels;
    if (!turned) {
      // [acct2-bro] 2026-11-14 rn87b: whether a pass outside the mirrored scene sets the facing bit itself (rn87b
      // takes the materials' own as 0 in the mirrored scene); said once
      static std::atomic<bool> said_own_face{false};
      if ((mode & 4) && !said_own_face.exchange(true)) {
        REXLOG_INFO("cod3: ngl side: rn87b pass {:08X} sets the facing bit itself (compiled mode {}) outside the "
                    "mirrored view model's scene",
                    pass, mode);
      }
      return mode;
    }
    // [acct2-bro] 2026-11-14 rn87b (the owner, 13:00: "with the left handed model it flckers"): while the game's own
    // back end copies a pass in the mirrored scene, viewmodel_flip.cpp turns the facing bit in the pass's block and
    // puts it back right after. The native worker reads the same block meanwhile, now and then took the bit turned
    // already, turned it again here and dropped the gun's outside faces for that frame. On: the cull bits as read and
    // the facing turned from the materials' own (0; rn87b's first line says when a pass sets it itself).
    if (REXCVAR_GET(cod3_debug_ngl_side_flip_face_steady)) {
      static std::atomic<uint32_t> reads{0}, read_turned{0};
      const uint32_t n = reads.fetch_add(1, std::memory_order_relaxed) + 1;
      const uint32_t turned_now = (mode & 4) ? 1u : 0u;
      const uint32_t t = read_turned.fetch_add(turned_now, std::memory_order_relaxed) + turned_now;
      if (n == 2000 || n % 20000 == 0) {
        REXLOG_INFO("cod3: ngl side: rn87b mirrored scene: {} pass reads, {} of them with the facing bit turned "
                    "already (viewmodel_flip.cpp's copy in progress)",
                    n, t);
      }
      return (mode & 3) | 4;
    }
    return mode ^ 4;
  }
  return swap == 6 && cull ? 8 - cull : cull;  // 2 <-> 6
}

// rn70a: the faces a mode drops, as ngl_vk names them: bit 1 drops the back faces, bit 0 the front ones, and bit 2
// makes the clockwise winding the front, so 2 drops the faces winding clockwise on the screen (the mesh pipeline's
// front, rn67a's oak) and 6 the others; both or neither (and kCullKept / kCullUnread): none dropped here.
uint32_t VkCull(uint32_t mode) {
  if (mode > 7) return NGL_VK_CULL_NONE;
  const bool drop_front = mode & 1, drop_back = mode & 2, front_clockwise = mode & 4;
  if (drop_front == drop_back) return NGL_VK_CULL_NONE;
  return (drop_back != front_clockwise) ? NGL_VK_CULL_CW : NGL_VK_CULL_CCW;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 3: the cull mode an old class's Render sets itself, as
// the GPU gets it. cdSimpleUVAnim (0x820D7868 [0x820E9958]), cdPropeller (0x820DC600 [0x820EE698]) and cdSimplePrelit
// (0x820E0160 [0x820F21F8]) all open with the same five instructions: lwz r11, 20(node) (the material); lwz r11,
// 20(r11) (its +0x14); addi -2; cntlzw; rlwinm 28,30,30; xori 2: the mode is 0 when material +0x14 is 2, else 2, set
// through 0x822E6CD8 [0x822B5AA0] (PA_SU_SC_MODE_CNTL's low three bits). cdBackground sets 0. viewmodel_flip.cpp's
// hook on that set turns 2 into 6 while the left-handed gun's mirrored scene draws (its Turned: the scene marked by
// the name word kMirroredViewModels, as PassCullMode reads it), so the same turn is made here for that scene.
// by_material false: the class sets 0 (cdBackground).
uint32_t OldClassCullMode(uint8_t* base, uint32_t scene, uint32_t material, bool by_material) {
  const uint32_t mode =
      by_material && !(FieldEnd::IsReadable(material + kSimpleCull + 3) && g::ReadU32(base, material + kSimpleCull) == 2) ? 2u
                                                                                                                : 0u;
  const bool turned = Pointer(scene) && GrassReadable(scene + kSceneNameWord) &&
                      g::ReadU32(base, scene + kSceneNameWord) == kMirroredViewModels;
  return turned && (mode & 2u) ? mode ^ 4u : mode;  // viewmodel_flip.cpp's Turned
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12: The cull 0x820D8380 sets: 2 when material +0x14 is 1, else 0; turned in the mirrored ViewModels scene as every cull
// (OldClassCullMode's note).
uint32_t FlagCullMode(uint8_t* base, uint32_t scene, uint32_t material) {
  const uint32_t mode = FieldEnd::IsReadable(material + kSimpleCull + 3) && g::ReadU32(base, material + kSimpleCull) == 1 ? 2u : 0u;
  const bool turned = Pointer(scene) && GrassReadable(scene + kSceneNameWord) &&
                      g::ReadU32(base, scene + kSceneNameWord) == kMirroredViewModels;
  return turned && (mode & 2u) ? mode ^ 4u : mode;
}


// rn70a (debug): a line once per effect and mode (the first 40): the pass's word beside its compiled mode
void LogCompiledCull(const std::string& effect, uint32_t word, uint32_t mode, const char* kind, uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<std::string> said;
  const std::string key = effect + "/" + std::to_string(mode);
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (said.size() >= 40 || !said.insert(key).second) return;
  }
  REXLOG_INFO("cod3: ngl side: rn70a effect \"{}\" ({} draw): its pass's word {}, its compiled cull mode {} (frame {})",
              effect, kind, word == kCullUnread ? std::string("unread") : std::to_string(word),
              mode > 7 ? std::string("unread") : std::to_string(mode), frame);
}

// rn69b (debug, with cod3_debug_ngl_side): the first 8 scenes' two words, once each
void LogSceneCull(uint32_t scene, uint32_t off, uint32_t swap) {
  if (!REXCVAR_GET(cod3_debug_ngl_side)) return;
  static std::mutex mutex;
  static std::unordered_set<uint32_t> said;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (said.size() >= 8 || !said.insert(scene).second) return;
  }
  REXLOG_INFO("cod3: ngl side: rn69b scene {:08X}: its +0x328 {:08X} (0x82141180 sets no cull mode unless 0), +0x364 "
              "{:08X} (6: the passes' 2 and 6 swapped)",
              scene, off, swap);
}

// rn68a (debug): a line once per effect and cull mode (the first 32), with the kind of draw that asked
void LogPassCull(const std::string& effect, uint32_t cull, const char* kind, bool alpha_tested, uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<std::string> said;
  const std::string key = effect + "/" + std::to_string(cull) + "/" + kind;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (said.size() >= 32 || !said.insert(key).second) return;
  }
  REXLOG_INFO("cod3: ngl side: rn68a pass cull {} ({}) asked by effect \"{}\" for a {} draw{} (frame {})", cull,
              cull == 2 ? "the faces winding clockwise on the screen dropped" : "the others dropped", effect, kind,
              alpha_tested ? ", alpha-tested" : "", frame);
}

// rn67b: whether a world matrix mirrors: its 3x3's determinant below 0 (ngl_vk.c's own test, push_mesh_draw)
bool Mirroring(const float w[16]) {
  return w[0] * (w[5] * w[10] - w[6] * w[9]) + w[1] * (w[6] * w[8] - w[4] * w[10]) +
             w[2] * (w[4] * w[9] - w[5] * w[8]) < -1e-12f;
}

// rn66d: a set light's data, readable. A kind 1's is in the frame's own memory (the physical views). MappedGuest
// asks the guest's page table for anything else, asked each time (the page can go with the level).
// [acct2-bro] 2026-11-13 rn66e: the scene's sun, kind 3, has its data in the program's own globals (The Mace:
// 0x82A9ED50; b41's log), past kImageEnd (the campaign's 0x82A00000, which Readable keeps), and MappedGuest says no
// for the image's pages (their page-table entries carry no protection here). The decompile names globals to
// 0x82BEAAF8 in the campaign (results/acct2-bro-1112/gp/rd30.txt), so the image is there, mapped, to the end of
// that page; cod3mp's runs to 0x82DD6000 (kImageEnd's note). rn66d had taken the address for the heap's unread.
#if defined(COD3_MP)
constexpr uint32_t kImageGlobalsEnd = 0x82DD6000;  // rn66e
#else
constexpr uint32_t kImageGlobalsEnd = 0x82BEB000;  // rn66e: the page past 0x82BEAAF8, the last global named
#endif
bool SetLightReadable(uint32_t address) {
  return !(address & 3) && (ReadableHere(address) || (address >= 0x82000000u && address < kImageGlobalsEnd) ||
                            MappedGuest(address));
}

// rn66c (debug): one listed light for SimpleLights::kinds: its kind, and for any but a kind 0 the floats its data
// holds where 0x821502F8 reads a way and a color (+0x00, +0x10 for kind 1; +0x40, +0x50 for kinds 3 and 4).
// oldclasses batch 3: only those: a kind 1's data ends at +0x1F (LightDataRows), and +0x40 / +0x50 past it are other
// memory (the r5/r6 dumps' "-nan"); any other kind's rows aren't printed.
std::string DescribeSetLight(uint8_t* base, uint32_t kind, uint32_t data) {
  char item[64];
  std::snprintf(item, sizeof item, " | kind %u", kind);
  std::string text = item;
  if (kind == 0) return text;
  std::snprintf(item, sizeof item, " data %08X", data);
  text += item;
  if (!Pointer(data)) return text;
  if (kind != 1 && kind != 3 && kind != 4) return text;
  for (const uint32_t at : {0x00u, 0x10u, 0x40u, 0x50u}) {
    if (kind == 1 && at >= 0x40u) break;
    if (!SetLightReadable(data + at) || !SetLightReadable(data + at + 12)) {  // rn66d
      std::snprintf(item, sizeof item, " +%02X not readable", at);
    } else {
      std::snprintf(item, sizeof item, " +%02X (%.5g %.5g %.5g %.5g)", at, g::ReadF32(base, data + at),
                    g::ReadF32(base, data + at + 4), g::ReadF32(base, data + at + 8),
                    g::ReadF32(base, data + at + 12));
    }
    text += item;
  }
  return text;
}

bool SimpleNodeLights(uint8_t* base, uint32_t scene, uint32_t object, const float world[16], SimpleLights& out,
                      bool describe = false) {
  uint32_t set = ObjectLightSet(base, object);
  out.own_set = set != 0;
#if !defined(COD3_MP)  // (scene +0x36C is the campaign's 0x82150F18; cod3mp's twin isn't read yet)
  if (!set && Pointer(scene) && Readable(scene + kSceneLightSet)) set = g::ReadU32(base, scene + kSceneLightSet);
#endif
  if (!Pointer(set) || !Readable(set + kLightSetAmbient + 12)) return false;
  const uint32_t model = Readable(object + kObjectModel) ? g::ReadU32(base, object + kObjectModel) : 0;
  if (!Pointer(model) || !Readable(model + 4) || !Readable(model + kModelMiddle + 12)) return false;
  out.set = set;
  for (uint32_t i = 0; i < 3; ++i) {
    out.ambient[i] = g::ReadF32(base, set + kLightSetAmbient + 4 * i);
    if (!std::isfinite(out.ambient[i]) || out.ambient[i] < 0.0f || out.ambient[i] > 4.0f) return false;
  }
  out.group = static_cast<int>(g::ReadU32(base, model + 4) >> 24) - 1;  // the byte at model +4, less one
  if (out.group < 0 || out.group >= static_cast<int>(kLightGroups)) {
    out.group = -1;
    return true;  // the game's list stays empty: the ambient alone
  }
  // the model's middle in the world (row vectors: the fourth row is the move) and its radius
  float middle[3], in_model[3];
  for (uint32_t i = 0; i < 3; ++i) in_model[i] = g::ReadF32(base, model + kModelMiddle + 4 * i);
  for (uint32_t i = 0; i < 3; ++i) {
    middle[i] = in_model[0] * world[i] + in_model[1] * world[4 + i] + in_model[2] * world[8 + i] + world[12 + i];
  }
  const float radius = g::ReadF32(base, model + kModelMiddle + 12);
  const bool placed = std::isfinite(middle[0] + middle[1] + middle[2] + radius);
  const uint32_t next = 4 * static_cast<uint32_t>(out.group);
  struct One {
    float way[3], color[3];
  } all[kMaxSetLights];
  uint32_t taken = 0;
  uint32_t light = g::ReadU32(base, set + next);
  for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights;
       light = g::ReadU32(base, light + next), ++n) {
    ++out.listed;
    const uint32_t kind = g::ReadU32(base, light + kLightKind);
    const uint32_t data = g::ReadU32(base, light + kLightData);
    if (describe) out.kinds += DescribeSetLight(base, kind, data);  // rn66c
    One one{};
    bool sane = Pointer(data);
    if (kind == kLightDirectional || kind == 3 || kind == 4) {
      const uint32_t way_at = kind == kLightDirectional ? data : data + 0x40;
      const uint32_t color_at = kind == kLightDirectional ? data + 0x10 : data + 0x50;
      sane = sane && SetLightReadable(way_at) && SetLightReadable(way_at + 8) && SetLightReadable(color_at) &&
             SetLightReadable(color_at + 8);  // rn66d
      for (uint32_t i = 0; sane && i < 3; ++i) {
        one.way[i] = g::ReadF32(base, way_at + 4 * i);
        one.color[i] = g::ReadF32(base, color_at + 4 * i);
        sane = std::isfinite(one.way[i]) && std::fabs(one.way[i]) <= 2.0f;
      }
    } else if (kind == 0 || kind == 5) {  // rn66b: positional
      sane = sane && placed && Readable(data) && Readable(data + 0x24);
      if (!sane) continue;
      float apart[3], squared = 0.0f;
      for (uint32_t i = 0; i < 3; ++i) {
        apart[i] = middle[i] - g::ReadF32(base, data + 4 * i);
        squared += apart[i] * apart[i];
      }
      const float start = g::ReadF32(base, data + 0x20), end = g::ReadF32(base, data + 0x24);
      const float reach = end + radius;
      if (!std::isfinite(squared)) continue;
      if (kind == 0 && !(squared <= reach * reach)) {  // 0x82150F18 leaves it out of the list
        ++out.out_of_reach;
        continue;
      }
      ++out.positional;
      float share = 1.0f;
      if (squared < 1e-6f) {
        one.way[1] = 1.0f;
      } else {
        const float distance = std::sqrt(squared);
        share = 1.0f - (distance - start) / (end - start);
        share = share >= 0.0f ? std::min(share, 1.0f) : 0.0f;  // (not a number: 0, as the game's compare has it)
        for (uint32_t i = 0; i < 3; ++i) one.way[i] = apart[i] / distance;
      }
      for (uint32_t i = 0; i < 3; ++i) one.color[i] = g::ReadF32(base, data + 0x10 + 4 * i) * share;
    } else {
      continue;  // kind 8 (the rows) and the others give this draw no light
    }
    for (uint32_t i = 0; sane && i < 3; ++i) {
      sane = std::isfinite(one.color[i]) && one.color[i] >= 0.0f && one.color[i] <= 16.0f;
    }
    if (sane && taken < kMaxSetLights) all[taken++] = one;
  }
  for (uint32_t k = taken > 4 ? taken - 4 : 0; k < taken; ++k) {
    std::memcpy(out.way[out.count], all[k].way, sizeof all[k].way);
    std::memcpy(out.color[out.count], all[k].color, sizeof all[k].color);
    ++out.count;
  }
  return true;
}

// rn66a: those lights on a native draw. Lights that travel the same way are one light (their colors added: the
// shader's sum is the same). None of them is the draw's first light: ShadowFor dims a lit draw's first light by
// the sun's shadow map, and this class's shader reads no shadow. So up to three go in as the extra lights, a
// fourth (none seen yet) as the first after all; the sum is held to 1 as the shader's add_sat holds it.
void LightSimpleNode(ngl_vk_mesh_draw& d, const SimpleLights& simple) {
  float way[4][3] = {}, color[4][3] = {};
  uint32_t count = 0;
  for (uint32_t k = 0; k < simple.count; ++k) {
    uint32_t same = count;
    for (uint32_t j = 0; j < count && same == count; ++j) {
      const float dot = way[j][0] * simple.way[k][0] + way[j][1] * simple.way[k][1] + way[j][2] * simple.way[k][2];
      const float lengths =
          std::sqrt((way[j][0] * way[j][0] + way[j][1] * way[j][1] + way[j][2] * way[j][2]) *
                    (simple.way[k][0] * simple.way[k][0] + simple.way[k][1] * simple.way[k][1] +
                     simple.way[k][2] * simple.way[k][2]));
      if (lengths > 0.0f && dot >= 0.9999f * lengths) same = j;
    }
    if (same == count) {
      std::memcpy(way[count], simple.way[k], sizeof way[count]);
      ++count;
    }
    for (int i = 0; i < 3; ++i) color[same][i] += simple.color[k][i];
  }
  d.lit = 1;
  std::memcpy(d.ambient, simple.ambient, sizeof d.ambient);
  for (float& c : d.light_color) c = 0.0f;
  d.extra_light_count = std::min<uint32_t>(count, 3);
  for (uint32_t k = 0; k < d.extra_light_count; ++k) {
    std::memcpy(d.extra_light_direction[k], way[k], sizeof way[k]);
    std::memcpy(d.extra_light_color[k], color[k], sizeof color[k]);
  }
  if (count == 4) {
    std::memcpy(d.light_direction, way[3], sizeof way[3]);
    std::memcpy(d.light_color, color[3], sizeof color[3]);
  }
  d.light_saturate = 1;
  d.irradiance_rows = 0;
  d.point_light_count = 0;
}

// rn66a (debug): what was read for the first objects, with the light the draw had before
void LogSimpleNode(uint32_t object, const SimpleLights& simple, const ngl_vk_mesh_draw& before, uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<uint32_t> said;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (said.size() >= 12 || !said.insert(object).second) return;
  }
  std::string lights;
  char item[112];
  for (uint32_t k = 0; k < simple.count; ++k) {
    std::snprintf(item, sizeof item, " | travels %.3f %.3f %.3f, color %.3f %.3f %.3f", simple.way[k][0],
                  simple.way[k][1], simple.way[k][2], simple.color[k][0], simple.color[k][1], simple.color[k][2]);
    lights += item;
  }
  REXLOG_INFO("cod3: ngl side: rn66c that node's listed lights (object {:08X}):{}", object, simple.kinds);
  REXLOG_INFO("cod3: ngl side: rn66a an old class's simple node (frame {}), object {:08X}: light set {:08X} ({}), "
              "group {}, {} lights listed ({} positional ones taken, {} out of reach), ambient {:.3f} {:.3f} {:.3f}, "
              "{} taken:{}; it had: ambient {:.3f} {:.3f} {:.3f}, light {:.3f} {:.3f} {:.3f}, {} extra, saturate {}",
              frame, object, simple.set, simple.own_set ? "its own" : "the scene's", simple.group, simple.listed,
              simple.positional, simple.out_of_reach, simple.ambient[0], simple.ambient[1], simple.ambient[2],
              simple.count, lights,
              before.ambient[0], before.ambient[1], before.ambient[2], before.light_color[0], before.light_color[1],
              before.light_color[2], static_cast<int>(before.extra_light_count),
              static_cast<int>(before.light_saturate));
}

// [rexglue-native] 2026-11-09 rn35: a watched color map's native draw (cod3_debug_ngl_side_watch), once per color map
// from frame 2900: its material's maps as SurveyMaterial lists them, how the native side draws it, the light it gives
// it (before the sun's shadow is set for the frame, ShadowFor), and its pass's binding (LogPassBinding). Its physical
// base is kept for the host-draw log's rn35 lines. Debug only.
// [acct2-bro] 2026-11-14 rn88a: from cod3_debug_ngl_side_watch_from (was the constant 2900)
uint64_t WatchFrom() { return static_cast<uint64_t>(REXCVAR_GET(cod3_debug_ngl_side_watch_from)); }
#define kWatchFrom WatchFrom()  // [acct2-bro] 2026-11-14 rn88a: the old name kept for its ten uses
// rn40d: a color map whose name doesn't hold the text (or that has none, as the Polish infantry's helmets) is watched
// by its normal map's name instead: that map's base is kept, so the host-draw log gives every draw that reads it.
// [acct2-bro] 2026-11-13 rn65c: old_class: the node is an old material class's (cdSimple's, cdWorld's, cdDecal's).
// Its color is then its material's first texture (the caller's MaterialTexture), its material has no sampler list
// and the node no technique of its own (rn57k), so neither is read; a line gives the node's own words instead.
void WatchDraw(uint8_t* base, uint32_t node, uint32_t object, uint32_t material, uint32_t color, uint32_t normal,
               bool skinned, bool front, const ngl_vk_mesh_draw& d, uint64_t frame, bool old_class = false) {
  std::string watch;
  {
    static std::mutex mutex;
    static uint64_t read_at = ~uint64_t{0};
    static std::string text;
    std::lock_guard<std::mutex> lock(mutex);
    if (read_at != frame) {
      read_at = frame;
      text = Lower(REXCVAR_GET(cod3_debug_ngl_side_watch));
    }
    watch = text;
  }
  if (watch.empty()) return;
  const auto own_name = [&](uint32_t texture) { return GameTexture(base, texture).Name(""); };
  std::string name = own_name(color);
  uint32_t watched = color;
  if (name.empty() || !WatchHolds(watch, Lower(name))) {  // rn63b
    name = own_name(normal);
    watched = normal;
  }
  if (name.empty() || !WatchHolds(watch, Lower(name))) return;
  // [rexglue-native] 2026-11-10 rn40i: a watched helmet (5931940F174EA055): its object and the light kept for it, and
  // the object watched for the game's passes and draws (WatchLightObject)
  if (d.lens_cube && d.lens_opaque == 1 && REXCVAR_GET(cod3_debug_ngl_side) && Readable(object + 0x38)) {
    float at[3];
    for (int i = 0; i < 3; ++i) at[i] = g::ReadF32(base, object + 0x30 + 4 * i);
    if (WatchedLightObject(object, nullptr, nullptr) != 1) {
      WatchLightObject(object, at);
      std::string kept = "none";
      {
        std::lock_guard<std::mutex> lock(g_model_light_mutex);
        const auto it = g_model_lights.find(object);
        if (it != g_model_lights.end()) {
          kept = std::to_string(static_cast<int64_t>(frame) - static_cast<int64_t>(it->second.frame)) +
                 " frames old, row xx red " + std::to_string(it->second.rows[0][0]);
        }
      }
      REXLOG_INFO("cod3: ngl side: rn40i watching helmet object {:08X} \"{}\" (frame {}) at {:.1f} {:.1f} {:.1f}: kept "
                  "light {}", object, name, frame, at[0], at[1], at[2], kept);
      // rn40k: the way to its sun (lens_sun_place) in the mesh's own space (the world's rows are the mesh's axes in
      // the world), the rows' lengths, and the draw's world translation (to see whether N.L can be right)
      float way[3] = {d.lens_sun_place[0] - d.world[12], d.lens_sun_place[1] - d.world[13],
                      d.lens_sun_place[2] - d.world[14]};
      const float way_length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
      float mesh_way[3] = {}, lengths[3] = {};
      for (int i = 0; i < 3; ++i) {
        lengths[i] = std::sqrt(d.world[4 * i] * d.world[4 * i] + d.world[4 * i + 1] * d.world[4 * i + 1] +
                               d.world[4 * i + 2] * d.world[4 * i + 2]);
        if (way_length > 0.0f && lengths[i] > 0.0f) {
          mesh_way[i] = (d.world[4 * i] * way[0] + d.world[4 * i + 1] * way[1] + d.world[4 * i + 2] * way[2]) /
                        (way_length * lengths[i]);
        }
      }
      REXLOG_INFO("cod3: ngl side: rn40k helmet object {:08X}: sun at {:.1f} {:.1f} {:.1f}, the draw's world at {:.1f} "
                  "{:.1f} {:.1f}; the way to the sun in the mesh's space {:.3f} {:.3f} {:.3f}; the world's rows' "
                  "lengths {:.3f} {:.3f} {:.3f}; floor {:.3g}, fade {:.3g}, sun color {:.3f} {:.3f} {:.3f}; rows {}",
                  object, d.lens_sun_place[0], d.lens_sun_place[1], d.lens_sun_place[2], d.world[12], d.world[13],
                  d.world[14], mesh_way[0], mesh_way[1], mesh_way[2], lengths[0], lengths[1], lengths[2],
                  d.lens_shadow_floor, d.lens_shadow_fade, d.lens_sun_color[0], d.lens_sun_color[1],
                  d.lens_sun_color[2], d.irradiance_rows);
      // rn40n: what ngl_vk.c's lens_draw checks (a texture, no normal map, environment map or second texture, lit,
      // the scene's light), and the draw's alpha
      REXLOG_INFO("cod3: ngl side: rn40n helmet object {:08X}: lens_cube {}, texture {}, normal_map {}, env_texture {}, "
                  "blend_texture {}, blend_light {}, lit {}, shading {}, alpha {}, show {}",
                  object, d.lens_cube, d.texture, d.normal_map, d.env_texture, d.blend_texture, d.blend_light, d.lit,
                  d.shading, d.alpha, d.lens_show);
    }
  }
  // [rexglue-native] 2026-11-10 rn40q: every watched draw of frames 2900-2903, not only the first of each map (the
  // helmet's own draw may share the head's maps): its object and place, rigid or skinned, how it is drawn, its rows
  if (frame >= kWatchFrom && frame <= kWatchFrom + 3 && REXCVAR_GET(cod3_debug_ngl_side)) {  // rn88a
    static std::atomic<int> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 40) {
      const char* kind = d.metal_cube     ? "metal"
                         : d.lens_cube    ? (d.lens_opaque == 1   ? "5931940F (eyes)"
                                             : d.lens_opaque == 2 ? "D464FD2E (scope)"  // [acct2-bro] defect E
                                                                  : "glass with a cube")
                         : d.env_texture  ? "shiny"
                         : d.fabric_mask  ? "fabric"
                         : d.noise_swatch ? "skin"
                         : d.normal_map   ? (d.specular_map ? "bumped with a specular map" : "bumped")
                         : d.lightmap     ? "lightmapped"
                                          : "plain";
      REXLOG_INFO("cod3: ngl side: rn40q draw (frame {}) of \"{}\": object {:08X} at {:.1f} {:.1f} {:.1f} ({}), "
                  "material {:08X}, mesh {}, corners {}, {}, lit {}, rows {} (xx red {:.3f}), normal map {}, "
                  "specular map {}; light {:.3f} {:.3f} {:.3f} traveling {:.3f} {:.3f} {:.3f}, ambient {:.3f}, "
                  "shading {}, texture {}",
                  frame, name, object, d.world[12], d.world[13], d.world[14], skinned ? "skinned" : "rigid", material,
                  d.mesh, d.corners, kind, d.lit, d.irradiance_rows, d.irradiance[0][0], d.normal_map,
                  d.specular_map, d.light_color[0], d.light_color[1], d.light_color[2], d.light_direction[0],
                  d.light_direction[1], d.light_direction[2], d.ambient[0], d.shading, d.texture);
    }
  }
  uint32_t fetch[6];
  if (!ReadFetch(base, g::ReadU32(base, watched + kTextureDirect3D), fetch)) return;
  const uint32_t at = TexturePage(fetch[1]);
  if (!KeepWatchedDiffuse(at)) return;
  std::string maps;
  // rn65c: an old class's material has no such list
  for (const TextureSlot& slot : TextureList(base, old_class ? 0 : material)) {
    const std::string own = GameTexture(base, slot.texture).Name("-");
    const std::string variable = SamplerParameter(base, slot.parameter).LogName();
    char item[256];
    std::snprintf(item, sizeof item, "%s%u %s \"%s\" %08X", maps.empty() ? "" : ", ", slot.number,
                  variable.c_str(), own.c_str(), slot.fetch[1] & ~0xFFFu);
    maps += item;
  }
  if (old_class) maps = "an old class's material: no sampler list, its first texture";  // rn65c
  const char* how = d.metal_cube     ? "metal"
                    : d.lens_cube    ? (d.lens_opaque == 1   ? "the eyes with a cube"
                                        : d.lens_opaque == 2 ? "a scope's glass"  // [acct2-bro] defect E
                                                             : "glass with a cube")
                    : d.env_texture  ? "shiny"
                    : d.fabric_mask  ? "fabric"
                    : d.detail_map   ? "detail-mapped metal"
                    : d.vehicle_bumped ? "a bumped vehicle part"
                    : d.noise_swatch ? "skin"
                    : d.normal_map   ? (d.specular_map ? "bumped with a specular map" : "bumped")
                    : d.lightmap     ? "lightmapped"
                                     : "plain";
  REXLOG_INFO("cod3: ngl side: rn35 watched draw (frame {}): color map \"{}\" at {:08X}, object {:08X} ({}{}), "
              "material {:08X}: {}", frame, name, at, object, skinned ? "skinned" : "rigid", front ? ", in front" : "",
              material, maps);
  REXLOG_INFO("cod3: ngl side: rn35 watched draw of \"{}\": native {}, shading {}, lit {}, saturate {}; ambient {:.3f} "
              "{:.3f} {:.3f}; light {:.3f} {:.3f} {:.3f} traveling {:.3f} {:.3f} {:.3f}; {} extra; rows {}: xx {:.3f} "
              "{:.3f} {:.3f}, yy {:.3f} {:.3f} {:.3f}, zz {:.3f} {:.3f} {:.3f}, z {:.3f} {:.3f} {:.3f}", name, how,
              d.shading, d.lit, d.light_saturate, d.ambient[0], d.ambient[1], d.ambient[2], d.light_color[0],
              d.light_color[1], d.light_color[2], d.light_direction[0], d.light_direction[1], d.light_direction[2],
              d.extra_light_count, d.irradiance_rows, d.irradiance[0][0], d.irradiance[0][1], d.irradiance[0][2],
              d.irradiance[1][0], d.irradiance[1][1], d.irradiance[1][2], d.irradiance[2][0], d.irradiance[2][1],
              d.irradiance[2][2], d.irradiance[8][0], d.irradiance[8][1], d.irradiance[8][2]);
  // rn40: where the mesh's own origin falls in the picture, through the draw's view-projection (Direct3D's row vectors):
  // 0 to 1 across from the left and down from the top; -1 -1 behind the eye
  float clip[4] = {};
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 3; ++row) clip[column] += d.world[12 + row] * d.view_projection[4 * row + column];
    clip[column] += d.view_projection[12 + column];
  }
  const float across = clip[3] > 0.0f ? 0.5f + 0.5f * clip[0] / clip[3] : -1.0f;
  const float down = clip[3] > 0.0f ? 0.5f - 0.5f * clip[1] / clip[3] : -1.0f;
  REXLOG_INFO("cod3: ngl side: rn35 watched draw of \"{}\": {} point light(s): color {:.3f} {:.3f} {:.3f}, 1 / range "
              "{:.6f}; world at {:.1f} {:.1f} {:.1f} (in the picture at {:.3f} {:.3f}); fog {:.0f} to {:.0f} ({:.3f})",
              name, d.point_light_count, d.point_light[0][4], d.point_light[0][5], d.point_light[0][6],
              d.point_light[0][3], d.world[12], d.world[13], d.world[14], across, down, d.fog[0], d.fog[1], d.fog[2]);
  // [acct2-bro] 2026-11-14 rn88a: how the native side draws it (ngl_vk.h's numbers)
  REXLOG_INFO("cod3: ngl side: rn88a watched draw of \"{}\": alpha {}, cut out {}, blend {}, corner alpha {}, cull "
              "{}, texture {}, mesh {}, normal map {}, specular map {}",
              name, static_cast<int>(d.alpha), FactsOfTexture(d.texture).cut_out ? 1 : 0, static_cast<int>(d.blend),
              static_cast<int>(d.corner_alpha), static_cast<int>(d.cull), d.texture, d.mesh, d.normal_map,
              d.specular_map);
  if (old_class) {  // rn65c: the node's and the material's own words; its class's draw picks a vertex shader by
    // the node's byte at +0x18 (cdSimple's 0x820E0AB8) and reads the material's texture at +0x10
    REXLOG_INFO("cod3: ngl side: rn65c watched \"{}\" is an old class's node {:08X}: node +0x10 {}; material {:08X} "
                "{}", name, node, Words(base, node + 0x10, 4), material, Words(base, material, 8));
    return;
  }
  LogPassBinding(base, node, ("watched " + name).c_str());
}

// [acct2-bro] 2026-11-13 rn65b (debug): cod3_debug_ngl_side_pick (see the setting). A draw covers the point when its
// surface's sphere does: the surface's first float4 (the middle in the object's space, then the radius:
// NoteDrawPlace, rn48e), through the draw's world rows and the camera's (row vectors, the fourth row the move: the
// top of this file). The camera's clip space has x to the right and y up, -1 to 1 (SplitScissor); the lengths of
// its x and y columns are the projection's two scales, so the sphere's half size in the picture is its radius
// times the scale over twice its distance (clip w). A sphere the eye is inside of covers every point.
struct PickedDraw {
  bool covered = false;
  float at[2] = {};       // the sphere's middle in the picture, fractions from its top-left corner
  float radius = 0.0f;    // its radius as a fraction of the picture's height (99: the eye is inside it)
  float distance = 0.0f;  // the middle's clip w
};
constexpr float kPickMarkRadius = 0.34f;  // part_mark's bit 4 paints only spheres smaller than this

// the picked point, read once a frame (a hot-reload setting); false when none is given
bool PickPoint(uint64_t frame, float point[2]) {
  static std::mutex mutex;
  static uint64_t read_at = ~uint64_t{0};
  static bool given = false;
  static float kept[2] = {};
  std::lock_guard<std::mutex> lock(mutex);
  if (read_at != frame) {
    read_at = frame;
    const std::string text = REXCVAR_GET(cod3_debug_ngl_side_pick);
    float x = 0.0f, y = 0.0f;
    given = !text.empty() && std::sscanf(text.c_str(), "%f,%f", &x, &y) == 2 && x >= 0.0f && x <= 1.0f &&
            y >= 0.0f && y <= 1.0f;
    kept[0] = x;
    kept[1] = y;
  }
  point[0] = kept[0];
  point[1] = kept[1];
  return given;
}

PickedDraw PickSphere(uint8_t* base, uint32_t surface, const ngl_vk_mesh_draw& d, const float point[2]) {
  PickedDraw picked;
  if (!Pointer(surface) || !Readable(surface) || !Readable(surface + 12)) return picked;
  const float middle[3] = {g::ReadF32(base, surface), g::ReadF32(base, surface + 4), g::ReadF32(base, surface + 8)};
  const float radius = g::ReadF32(base, surface + 12);
  float place[3], clip[4];
  for (int i = 0; i < 3; ++i) {
    place[i] = middle[0] * d.world[i] + middle[1] * d.world[4 + i] + middle[2] * d.world[8 + i] + d.world[12 + i];
  }
  const float* vp = d.view_projection;
  for (int i = 0; i < 4; ++i) clip[i] = place[0] * vp[i] + place[1] * vp[4 + i] + place[2] * vp[8 + i] + vp[12 + i];
  // the radius in the world: times the object's own scale (its first row's length)
  const float grown =
      radius * std::sqrt(d.world[0] * d.world[0] + d.world[1] * d.world[1] + d.world[2] * d.world[2]);
  if (!std::isfinite(clip[0] + clip[1] + clip[3] + grown) || grown <= 0.0f) return picked;
  picked.distance = clip[3];
  if (clip[3] <= grown) {  // the eye is inside the sphere, or the sphere is behind it
    picked.covered = clip[3] > -grown;
    picked.radius = 99.0f;
    return picked;
  }
  const float scale_x = std::sqrt(vp[0] * vp[0] + vp[4] * vp[4] + vp[8] * vp[8]);
  const float scale_y = std::sqrt(vp[1] * vp[1] + vp[5] * vp[5] + vp[9] * vp[9]);
  const float wide = grown * scale_x / clip[3] * 0.5f, high = grown * scale_y / clip[3] * 0.5f;
  picked.at[0] = clip[0] / clip[3] * 0.5f + 0.5f;
  picked.at[1] = 0.5f - clip[1] / clip[3] * 0.5f;
  picked.radius = high;
  if (wide <= 0.0f || high <= 0.0f) return picked;
  const float dx = (point[0] - picked.at[0]) / wide, dy = (point[1] - picked.at[1]) / high;
  picked.covered = dx * dx + dy * dy <= 1.0f;
  return picked;
}

// one line for each (color map, surface) picked, 160 at most; the light is the draw's before any mark and before
// the frame's sun shadow is set (ShadowFor)
void LogPickedDraw(uint8_t* base, uint32_t node, uint32_t object, uint32_t surface, uint32_t color,
                   const ngl_vk_mesh_draw& d, const PickedDraw& picked, const char* kind, bool old_class,
                   uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<uint64_t> logged;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (logged.size() >= 160 || !logged.insert(static_cast<uint64_t>(color) << 32 | surface).second) return;
  }
  const std::string name = GameTexture(base, color).Name("-");
  REXLOG_INFO("cod3: ngl side: rn65b picked draw (frame {}) of \"{}\", object {:08X}, surface {:08X}, effect \"{}\", "
              "{}{}: its sphere at {:.3f} {:.3f} of the picture, radius {:.3f} of its height, {:.0f} away; alpha {}, "
              "shading {}, lit {}, ambient {:.3f} {:.3f} {:.3f}, sun {:.3f} {:.3f} {:.3f}, rows {} (zz {:.3f} {:.3f} "
              "{:.3f}), lightmap {}, normal map {}, sun shadowed {}, tint {:06X}",
              frame, name, object, surface, old_class ? std::string() : PassEffect(base, node), kind,
              old_class ? ", an old class's node" : "", picked.at[0], picked.at[1], picked.radius, picked.distance,
              static_cast<int>(d.alpha), static_cast<int>(d.shading), static_cast<int>(d.lit), d.ambient[0],
              d.ambient[1], d.ambient[2], d.light_color[0], d.light_color[1], d.light_color[2],
              static_cast<int>(d.irradiance_rows), d.irradiance[2][0], d.irradiance[2][1], d.irradiance[2][2],
              static_cast<unsigned>(d.lightmap), static_cast<unsigned>(d.normal_map),
              static_cast<int>(d.sun_shadowed), static_cast<unsigned>(d.tint & 0xFFFFFFu));
}

// [rexglue-native] 2026-11-10 rn42t: the lit models' light on the live frames saved (owner 10:29: the grass, bushes
// and other things "flicker with lighting"; rn42s: in The Mace, with the camera still, the sitting soldier and the
// tank on the right went dark, lit, dark, lit on frames in a row). Up to kLiveLightLines near lit models a frame, in
// the census's order: where each one's light came from and what was handed to ngl_vk, so the frames can be set side
// by side. Debug only (cod3_debug_ngl_side_live_shots).
// rn42y: and where the sun came from (sun_source) and whether the model is skinned; 48 lines within 800 units (rn42x's
// 24 within 1500 missed St-Bert's gunner, lit on 1801-1802 and dark on 1803-1806)
constexpr int kLiveLightLines = 48;
constexpr float kLiveLightNear = 800.0f;  // the model's clip w (about its distance from the eye, in game units)
void LogLiveLight(uint64_t frame, uint32_t object, const ngl_vk_mesh_draw& d, const float* view_projection,
                  bool front, const char* source, uint64_t kept, const char* sun_source, bool skinned,
                  const float* block_sun) {
  float clip[4] = {};
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 3; ++row) clip[column] += d.world[12 + row] * view_projection[4 * row + column];
    clip[column] += view_projection[12 + column];
  }
  if (!(clip[3] > 0.0f) || clip[3] > kLiveLightNear) return;
  const float across = 0.5f + 0.5f * clip[0] / clip[3], down = 0.5f - 0.5f * clip[1] / clip[3];
  if (!(across > -0.1f && across < 1.1f && down > -0.1f && down < 1.1f)) return;
  static std::mutex mutex;
  static uint64_t lines_frame = 0;
  static int lines = 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (lines_frame != frame) {
      lines_frame = frame;
      lines = 0;
    }
    if (lines >= kLiveLightLines) return;
    ++lines;
  }
  size_t objects_kept = 0, cells_kept = 0;
  {
    std::lock_guard<std::mutex> lock(g_model_light_mutex);
    objects_kept = g_model_lights.size();
    cells_kept = g_kept_light_cells.size();
  }
  REXLOG_INFO("cod3: ngl side: rn42t live light (frame {}): object {:08X}{} mesh {} at {:.0f} {:.0f} {:.0f} (picture "
              "{:.2f} {:.2f}, w {:.0f}): {} (kept on frame {}; {} objects' lights kept, {} cells); sun {:.3f} {:.3f} "
              "{:.3f} traveling {:.2f} {:.2f} {:.2f}; ambient {:.3f} {:.3f} {:.3f}; {} rows, xx yy zz red {:.3f} {:.3f} "
              "{:.3f}; {} point light(s), color {:.2f} {:.2f} {:.2f}; shading {}, normal map {}, fabric mask {}; "
              "rn42y: the sun from {}{}; its light block's main light {:.3f} {:.3f} {:.3f}",
              frame, object, front ? " (front scene)" : "", d.mesh, d.world[12], d.world[13], d.world[14], across, down,
              clip[3], source, kept, objects_kept, cells_kept, d.light_color[0], d.light_color[1], d.light_color[2],
              d.light_direction[0], d.light_direction[1], d.light_direction[2], d.ambient[0], d.ambient[1],
              d.ambient[2], d.irradiance_rows, d.irradiance[0][0], d.irradiance[1][0], d.irradiance[2][0],
              d.point_light_count, d.point_light[0][4], d.point_light[0][5], d.point_light[0][6],
              static_cast<int>(d.shading), d.normal_map, d.fabric_mask, sun_source, skinned ? ", skinned" : "",
              block_sun[0], block_sun[1], block_sun[2]);
}

// The frame's generic surfaces as ngl_vk draws, scene by scene; the reasons any are left out, counted.
// side213: appended to draws (the sky's are there already), so the frame's list isn't copied again
void ProbePassShaders(uint8_t* base, uint32_t node, const char* what);  // [rexglue-native-guns] 2026-11-11 rn49b
// [rexglue-native stlo 2026-11-17] a decal list surface's pass state as the GPU gets it at its draw. The pass's compiled register
// writes (pass +0xDC, made by 0x82155A90; 0x821563A8 copies its blocks at +0x30, +0x40, +0x50, +0x60 and +0x70 into the
// command stream, RENDER-NOTES rd37), walked as PM4 packets from +0x30 (the words before it are the block's own counts):
// type 0 writes registers from its base (count ((h >> 16) & 0x3FFF) + 1, base h & 0x7FFF), type 2 is a filler, type 3
// is skipped. Read: RB_DEPTHCONTROL (0x2200, bit 2 z write), RB_BLENDCONTROL0 (0x2201, color source bits 0-4, operation
// 5-7, destination 8-12), RB_COLORCONTROL (0x2202) and PA_SU_SC_MODE_CNTL (0x2205, bits 11 and 12 the polygon offset).
// [rexglue-native thread2] 2026-12-01 drawcut: and RB_ALPHA_REF (0x210E, the alpha test's fp32 reference; SDK
// register_table.inc kFloat; docs/COD3_D3D.md: AlphaRef 0x822E71A0 sets it, AlphaFunc 0x822E7208 and AlphaTestEnable
// 0x822E6D38 RB_COLORCONTROL bits 0-2 and 3) where the pass's blocks write it.
// s22: Saint-Lo's blocks hold 00022200 00000766 00010001 00000007 at +0x30 and 00002205 00219800 at +0x40; The Mace's
// blended one 00000762 07060706; the host-draw log gave the same at the game's draws (0x766 with ONE / ZERO for the
// opaque ones, 0x762 with SRC_ALPHA / 1-SRC_ALPHA for wallblast, scorchmark, generic_burnt_07 and crater_muddy2).
struct StloPassState {
  uint32_t pass = 0, compiled = 0;
  bool read = false, depth_known = false, blend_known = false, color_known = false, mode_known = false;
  uint32_t depth = 0, blend = 0, color = 0, mode = 0;
  bool alpha_ref_known = false;  // drawcut
  float alpha_ref = 0.0f;        // drawcut: RB_ALPHA_REF's float
  uint32_t words[32] = {};  // compiled +0x00..+0x7F as read (for the log)
};
StloPassState StloReadPassState(uint8_t* base, uint32_t node) {
  StloPassState st;
  const uint32_t technique = GrassReadable(node + 0x1C) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = Pointer(technique) && GrassReadable(technique + 0x0C) ? g::ReadU32(base, technique + 0x0C) : 0;
  static thread_local FrameAnswers<uint32_t, StloPassState> answers;  // by the pass: many surfaces share one
  if (const StloPassState* known = answers.Find(pass)) return *known;
  if (!Pointer(pass) || !GrassReadable(pass + kPassCompiled)) return st;
  st.pass = pass;
  st.compiled = g::ReadU32(base, pass + kPassCompiled);
  if (!Pointer(st.compiled) || !GrassReadable(st.compiled) || !GrassReadable(st.compiled + 0x7C)) return st;
  st.read = true;
  for (uint32_t i = 0; i < 32; ++i) st.words[i] = g::ReadU32(base, st.compiled + 4 * i);
  for (uint32_t i = 12; i < 32;) {  // the packets at +0x30 to +0x7F
    const uint32_t h = st.words[i];
    const uint32_t type = h >> 30, count = ((h >> 16) & 0x3FFF) + 1, reg = h & 0x7FFF;
    if (type == 2) {  // a filler
      ++i;
      continue;
    }
    if (type == 1) {  // two registers
      i += 3;
      continue;
    }
    if (type == 3) {
      i += 1 + count;
      continue;
    }
    if (i + count > 31) break;
    for (uint32_t k = 0; k < count; ++k) {
      const uint32_t r = (h & 0x8000) ? reg : reg + k, v = st.words[i + 1 + k];
      if (r == 0x2200 && !st.depth_known) st.depth = v, st.depth_known = true;
      if (r == 0x2201 && !st.blend_known) st.blend = v, st.blend_known = true;
      if (r == 0x2202 && !st.color_known) st.color = v, st.color_known = true;
      if (r == 0x2205 && !st.mode_known) st.mode = v, st.mode_known = true;
      if (r == 0x210E && !st.alpha_ref_known) st.alpha_ref = std::bit_cast<float>(v), st.alpha_ref_known = true;
    }
    i += 1 + count;
  }
  answers.Keep(pass, st);
  return st;
}

#if defined(NGL_VK_DRAW_CUT)
// [rexglue-native thread2] 2026-12-01 drawcut (tr8; cod3_debug_ngl_side_game_alpha_test): a scene draw's alpha test
// as its pass gives it to the GPU (StloReadPassState). Xenos tests the pixel shader's output alpha (oC0.a) against
// RB_ALPHA_REF as fp32, by RB_COLORCONTROL's function (bits 0-2, xenos::CompareFunction never 0 .. always 7) while
// bit 3 is set (the SDK's spirv_translator_rb.cpp does the same compare): ngl_vk's cut_func is that function + 1.
namespace gamealpha {
struct Test {
  bool read = false;       // the pass's compiled writes were read and set RB_COLORCONTROL
  bool on = false;         // its bit 3
  uint8_t func = 0;        // NGL_VK_CUT_* (the function + 1)
  bool ref_known = false;  // RB_ALPHA_REF was in the pass's writes
  float ref = 0.0f;
};
Test Of(const StloPassState& st) {
  Test t;
  if (!st.read || !st.color_known) return t;
  t.read = true;
  t.on = (st.color & 8u) != 0;
  t.func = static_cast<uint8_t>((st.color & 7u) + 1u);
  t.ref_known = st.alpha_ref_known;
  t.ref = st.alpha_ref;
  return t;
}
// The test on the draw: ngl_vk's fixed-function test (alpha_test_*), on the draw's final alpha whatever its alpha
// mode, as the GPU tests oC0.a after the shader. Independent of the shader's own kill (cut_*: the foliage's,
// SpeedTree's), which the game makes too: a pixel is kept only where both hold. ALWAYS: nothing to test.
void Apply(const Test& t, ngl_vk_mesh_draw& d) {
  if (t.func == NGL_VK_CUT_ALWAYS) return;
  d.alpha_test_func = t.func;
  d.alpha_test_ref = t.ref;
  d.alpha_test_flags = 0;  // Xenos compares fp32 as it is (DRAWCUT.md section 3)
}
// (debug, cod3_debug_ngl_side_alpha_census) one line per new effect, material and state (the first 256), and the
// totals every 1800 frames
void Census(uint8_t* base, uint32_t node, uint32_t material, const Test& t, bool texture_cut, const ngl_vk_mesh_draw& d,
            uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<std::string> said;
  static uint64_t draws = 0, unread = 0, on = 0, ref_known = 0, texture_only = 0, last_frame = 0;
  const std::string effect = PassEffect(base, node);
  char key[160];
  std::snprintf(key, sizeof key, "%s/%08X/%u/%u/%08X/%d", effect.c_str(), material, t.on ? 1u : 0u, t.func,
                t.ref_known ? std::bit_cast<uint32_t>(t.ref) : 0xFFFFFFFFu, texture_cut ? 1 : 0);
  std::lock_guard<std::mutex> lock(mutex);
  ++draws;
  unread += !t.read;
  on += t.on;
  ref_known += t.on && t.ref_known;
  texture_only += texture_cut && !t.on;
  if (said.size() < 256 && said.insert(key).second) {
    REXLOG_INFO("cod3: ngl side: drawcut alpha census (frame {}): effect \"{}\" material {:08X}: {}; test {}, "
                "function {} (ngl_vk cut_func), reference {}{:08X} ({:.6f}); cut out by its texture {}; alpha mode {}, "
                "corner alpha {}, extra lights {}",
                frame, effect, material, t.read ? "the pass's writes read" : "the pass's writes NOT read",
                t.on ? "on" : "off", t.func, t.ref_known ? "" : "not in the pass's writes, ",
                std::bit_cast<uint32_t>(t.ref), t.ref, texture_cut ? 1 : 0, static_cast<int>(d.alpha),
                static_cast<int>(d.corner_alpha), static_cast<int>(d.extra_light_count));
  }
  if (frame >= last_frame + 1800) {
    last_frame = frame;
    REXLOG_INFO("cod3: ngl side: drawcut alpha census totals (frame {}): {} scene draws, {} without the pass's writes, "
                "{} with the test on ({} with its reference in the writes), {} cut out by the texture alone",
                frame, draws, unread, on, ref_known, texture_only);
  }
}
}  // namespace gamealpha
#endif
// [acct2-bro] 2026-11-13 rn73b (debug): where the native solids' time goes. The native frame on its worker took 4.1
// ms on The Mace and 5.0 on St-Bert (t68's p46w), the solids 3.5 and 4.0 of it, for about 1,000 and 1,900 draws: 3 to
// 3.5 microseconds a draw. With cod3_debug_ngl_side_solid_laps on, each solid of the loop below times its steps:
// 0 its scene's camera (made once a scene), 1 its object, surface and mesh (MeshFor), 2 its geometry (ReadGeometry) and
// the logging hunts after it (ShowSamplers, ShowShaderState, HuntFog, HuntLights), 3 its material's samplers and
// textures (FrameFor, MaterialSamplers, TextureFor), 4 its light, fog, cull and everything after. A step ends where the
// next begins or where the solid is left out. LogSolidLaps puts each step's ms a frame beside the live lines.
// [acct2-bro] 2026-11-13 rn76a: step 4 took 3.2 to 3.4 ms of The Mace's 3.6 (t77's q49), so it is split: 4 the
// material's kind (metal, lens, shiny), 5 the bumped kinds' passes (from the start of their branch), 6 the sun and the
// light set (SurveyMaterial, StateSun, WorldLight, NearbyLights, ObjectSun, the front light, the pass's sun), 7 the
// fog and the checks after it, 8 the game's model light (GameLightFor), 9 decals, split screen, probes and skinning, 10
// the unlit effects, the shadow and the foliage, 11 the cull, mirroring, marks and watches, 12 the push and after.
constexpr int kSolidSteps = 13;
const char* const kSolidStepNames[kSolidSteps] = {
    "camera", "object and mesh", "geometry and hunts", "samplers and textures", "material kind",
    "bumped passes", "sun and light set", "fog and checks", "game model light", "decal, split, probes, skin",
    "unlit, shadow, foliage", "cull, marks, watches", "push and after"};
std::atomic<uint64_t> g_solid_step_ns[kSolidSteps];  // summed between two live lines
std::atomic<uint64_t> g_solid_lap_count{0};           // the solids timed
struct SolidLap {
  bool on;
  int step = 0;
  std::chrono::steady_clock::time_point at;
  explicit SolidLap(bool on_) : on(on_) {
    if (on) at = std::chrono::steady_clock::now();
  }
  void To(int next) {  // ends the step being timed; next begins
    if (!on) return;
    const auto now = std::chrono::steady_clock::now();
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - at).count();
    g_solid_step_ns[step].fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);
    step = next;
    at = now;
  }
  ~SolidLap() {
    if (!on) return;
    To(step);
    g_solid_lap_count.fetch_add(1, std::memory_order_relaxed);
  }
};

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
