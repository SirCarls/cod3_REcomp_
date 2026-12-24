// ngl_side/06_foliage_and_stale_blocks.inc: part 6 of 33 of ngl_side.cpp, 990 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
namespace staleblock {

Kind KindOf(uint32_t type, uint32_t* bytes) {
  switch (type) {
    case 0x0B: *bytes = 4; return kKindTexture;
    case 0x17: *bytes = 16; return kKindSize;
    case 0x18: *bytes = 4; return kKindFrame;
    case 0x19: *bytes = 4; return kKindTime;
    case 0x3C: case 0x3D: case 0x3E: case 0x3F: case 0x40: case 0x41: case 0x42: case 0x43:
    case 0x48: case 0x49: case 0x4A: case 0x4B: *bytes = 64; return kKindMatrix;
    default: *bytes = 0; return kKinds;
  }
}
void Count(std::atomic<uint64_t>& counter) {
  if (REXCVAR_GET(cod3_debug_staleblock) > 0) counter.fetch_add(1, std::memory_order_relaxed);
}

bool Apply(uint8_t* base, uint32_t state, uint32_t scene, uint32_t at, uint32_t floats, float* into, Reader reader) {
  if (!Pointer(state) || !GrassReadable(state + kList) || floats == 0 || floats > 4) return false;
  const uint32_t end = at + 4 * floats;
  bool replaced = false;
  uint32_t entry = g::ReadU32(base, state + kList);
  for (int n = 0; n < kMostEntries && Pointer(entry) && GrassReadable(entry + kTarget); ++n) {
    uint32_t bytes = 0;
    const Kind kind = KindOf(g::ReadU32(base, entry + kType), &bytes);
    const uint32_t target = g::ReadU32(base, entry + kTarget);
    const uint32_t low = bytes == 4 ? target : target & ~0xFu;  // the vector kinds store to the aligned quadword
    entry = g::ReadU32(base, entry + kNext);
    if (kind == kKinds || end <= low || at >= low + bytes) continue;
    bool made = false;
    if (kind == kKindTime && REXCVAR_GET(cod3_staleblock_time) && Pointer(scene)) {
      if (at <= low && low < end) {
        into[(low - at) / 4] = SceneWindTime(base, scene);
        made = true;
      }
    } else if (kind == kKindSize && REXCVAR_GET(cod3_staleblock_screen_size) && Pointer(scene) &&
               GrassReadable(scene + kSceneTargetSize)) {
      const uint32_t target_size = g::ReadU32(base, scene + kSceneTargetSize);
      if (Pointer(target_size) && GrassReadable(target_size + 4)) {
        // the job's: lfd/fcfid of the two signed words, frsp; then two 0.0
        const float lanes[4] = {static_cast<float>(static_cast<int32_t>(g::ReadU32(base, target_size))),
                                static_cast<float>(static_cast<int32_t>(g::ReadU32(base, target_size + 4))), 0.0f,
                                0.0f};
        for (uint32_t i = 0; i < floats; ++i) {
          const uint32_t lane_at = at + 4 * i;
          if (lane_at >= low && lane_at < low + 16) into[i] = lanes[(lane_at - low) / 4];
        }
        made = true;
      }
    }
    Count(made ? g_fixed[reader][kind] : g_stale[reader][kind]);
    replaced = replaced || made;
  }
  if (REXCVAR_GET(cod3_debug_staleblock) > 0) {
    for (uint32_t i = 0; i < floats; ++i) {
      if (std::bit_cast<uint32_t>(into[i]) == kUnwritten) {
        Count(g_stale[reader][kKindGarbage]);
        break;
      }
    }
  }
  return replaced;
}
// The counts so far ('sb1 reader kind fixed stale'), every cod3_debug_staleblock drawn frames
void Line(uint64_t frame) {
  const int32_t every = REXCVAR_GET(cod3_debug_staleblock);
  if (every <= 0 || frame % static_cast<uint64_t>(every) != 0) return;
  std::string text;
  for (int r = 0; r < kReaders; ++r) {
    for (int k = 0; k < kKinds; ++k) {
      const uint64_t fixed = g_fixed[r][k].load(std::memory_order_relaxed);
      const uint64_t stale = g_stale[r][k].load(std::memory_order_relaxed);
      if (fixed || stale) {
        text += std::string(" ") + kReaderNames[r] + "/" + kKindNames[k] + " " + std::to_string(fixed) + " " +
                std::to_string(stale);
      }
    }
  }
  REXLOG_INFO("cod3: sb1 {}{}", frame, text.empty() ? std::string(" none") : text);
}
}  // namespace staleblock

// a register bound to the state's value block (slot 1), read as up to four floats; false when it isn't (or a value
// isn't finite). rn43a: as the game drew the object, when that was kept (DrawnValue). [thread2 staleblock] then the
// lanes the render job's per-pass list writes, as it writes them for this draw (staleblock::Apply).
bool ReadBound(uint8_t* base, const PassBinding& binding, uint32_t constant, float* into, uint32_t floats) {
  if (!binding.values || !constant || constant >= PassBinding::kMaxRegisters || binding.slot[constant] != 1) {
    return false;
  }
  const uint32_t from = binding.values + binding.offset[constant];
  if (!GrassReadable(from) || !GrassReadable(from + 4 * (floats - 1))) return false;
  if (floats <= 4 && DrawnValue(base, binding.values, binding.offset[constant], into, floats)) {
    staleblock::Apply(base, binding.state, t_draw_scene, from, floats, into, staleblock::kReadBound);
    return true;
  }
  for (uint32_t i = 0; i < floats; ++i) into[i] = g::ReadF32(base, from + 4 * i);
  if (floats <= 4) staleblock::Apply(base, binding.state, t_draw_scene, from, floats, into, staleblock::kReadBound);
  bool finite = true;
  for (uint32_t i = 0; i < floats; ++i) finite = finite && std::isfinite(into[i]);
  return finite;
}
// [rexglue-native thread2 helper] 2026-11-25 byname: a pass's pixel constants by the names its own shader gives them. A
// material can be drawn with its "NoShadows" technique twin (FUN_82145088 picks it per object: the object's flags 0x100
// and a technique whose flags have bit 4). The twin's pixel shader drops or moves the sun's shadow constants, so the
// HLSL compiler packs the later ones at other registers (the water's 99861CE2 has __34_Time c20 ... Opacity c29 and
// PROJCOLOR c19; its twin, runs/rexglue-native-lvl-al-mace2/shots/ngl-side-draw39-ps-header.bin, has __34_Time c19 ...
// Opacity c28 and PROJCOLOR c30). A reader that reads fixed register numbers then takes the wrong values. The shader's
// own constant table (ShaderConstantTable, as ReadWorldBumpPass reads it) says where each one is. PassConstantRegister:
// the register the pixel shader of the node's first pass (pass +0xB4, the shader whose list is compiled +0xC0, the one
// ReadPassBinding reads) gives a float constant of that name; -1 when it names none or its table can't be read. Names
// are compared without case and without the compiler's decorations ("__45_" or "_8_" in front, "_cmn" behind), so
// "COD_SHADOW_PROJCOLOR" finds __1_, __19_, __73_ and __80_COD_SHADOW_PROJCOLOR_cmn alike. Kept by the shader object
// (256 places); no allocation once a shader's table is kept.
// PassRegistersByName: a reader's registers in one go. Each want is a name and the register the reader has always read
// it from (its "fixed" register: 0 = the shader has none, and then nothing is looked up). into[i] gets the named
// register; for a name the table lacks, the fixed one only when the table could not be read or every name it does have
// sits at its fixed register (the layout is the one the fixed numbers were taken from), else 0 (ReadBound reads nothing
// at 0). So on a shader whose table agrees with the fixed numbers every register is the old one, by construction: the
// reads, and the picture, stay bit-identical. A shader whose table disagrees, or lacks a name, is logged once a shader
// and reader (the first 32), with what each name gave.
struct PassRegisterWant {
  const char* name;
  uint32_t fixed;
};
#if defined(COD3_NGL_VK)
[[maybe_unused]] int PassConstantRegister(uint8_t* base, uint32_t node, const char* name);
void PassRegistersByName(uint8_t* base, uint32_t node, const char* reader, const PassRegisterWant* want, int count,
                         uint32_t* into);
// (its body, by the technique; PassRegistersByName hands it the one the node is drawn with)
void TechniqueRegistersByName(uint8_t* base, uint32_t node, uint32_t technique, const char* reader,
                              const PassRegisterWant* want, int count, uint32_t* into);
void ForgetPassConstantNames();  // byname: for ForgetEverything (a new level's shader objects can reuse the places)
#else  // a build without ngl_vk has no ShaderConstantTable: no table, so every reader keeps its fixed registers
[[maybe_unused]] inline int PassConstantRegister(uint8_t*, uint32_t, const char*) { return -1; }
inline void PassRegistersByName(uint8_t*, uint32_t, const char*, const PassRegisterWant* want, int count,
                                uint32_t* into) {
  for (int i = 0; i < count; ++i) into[i] = want[i].fixed;
}
inline void TechniqueRegistersByName(uint8_t* base, uint32_t node, uint32_t, const char* reader,
                                     const PassRegisterWant* want, int count, uint32_t* into) {
  PassRegistersByName(base, node, reader, want, count, into);
}
#endif

// [rexglue-native] 2026-11-10 rn46q: an object's shadow rows as the game drew it. The passes that read the sun's
// shadow map bind four vertex registers in a row to the value block's +0x540, +0x550, +0x560, +0x570 (rn46k's lines:
// c24-c27 in standard_10 and standard_18, c25-c28 in standard_4 and standard_12, c35-c38 in standard_22); the
// register is looked up once a pass (0: the pass binds none). False when the pass has none or a row isn't read.
// rn46z: what the rows are. rn46y read the soldiers' (Saint-Lo, frame 3000, the same at a head's +0x530 and a
// body's +0x550): (-0.052688 0 0.0076771 430.11) (0.0048598 0.041218 0.033353 -445.81) (2.2779e-05 -0.00012919
// 0.00015634 1.6) (0 0 0 1): an orthographic map, not the scene's perspective one: x and y rows square to each other
// and of one length (0.0533: a box 37.5 units wide), the depth row along the sun's way (it is square to the scene
// matrix's x and w rows), w's row 0 0 0 1. So a soldier reads a map of its own (the game aims one 1024 map and
// four 512 ones a frame: dev/agents/shadows/NOTES.md), and ShadowRowsOf's test of w's row turned every soldier away.
enum ShadowRowsKind : int {
  kShadowRowsNone = 0,   // the pass binds none, or what is there is no shadow matrix
  kShadowRowsScene = 1,  // the scene's map (perspective: w's row a unit vector)
  kShadowRowsOwn = 2,    // a map of the object's own (orthographic: w's row 0 0 0 1)
};
int ShadowRowsOf(uint8_t* base, uint32_t node, float rows[4][4]) {
  // rn46u: the whole list is looked through, not ReadVertexBinding's first 64 registers: a skinned pass's bones take
  // c16 and up for a hundred registers and more, its shadow rows come after them (rn46t: no soldier's rows were found)
  // rn46x: and the rows are not at +0x540 in every pass. rn46w's lists of the soldiers' passes (Saint-Lo): the
  // uniforms' vertex shaders take them at +0x550..+0x580 (c164-c167 or c161-c164, after 144 bone registers), the
  // heads' at +0x530..+0x560 (every value of theirs 0x20 lower: rn32), and some passes take them in the pixel
  // shader instead (c285-c288 = +0x530.., c286-c289 = +0x550..: the shadow place worked out per pixel). So: four
  // registers in a row bound to the value block 0x10 apart from +0x530, +0x540 or +0x550, in the vertex shader's
  // list, else in the pixel shader's; the pass's first offset is kept (0: none).
  using Answers = SolidAnswers<struct ShadowRowsQuestion, uint32_t, uint32_t>;  // as binds, for the solids being made
  static std::mutex mutex;
  static std::unordered_map<uint32_t, uint32_t> binds;  // pass -> the value block offset of its first row, or 0
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + kNodeShaderState) : 0;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0xE0) || !GrassReadable(values)) return kShadowRowsNone;
  uint32_t first = 0;
  bool known = false;
  if (const uint32_t* answer = Answers::Find(pass)) {
    first = *answer;
    known = true;
  } else {
    std::lock_guard<std::mutex> lock(mutex);
    const auto found = binds.find(pass);
    if (found != binds.end()) {
      first = found->second;
      known = true;
      Answers::Keep(pass, first);
    }
  }
  if (!known) {
    for (uint32_t at = compiled + 0x80; at <= compiled + 0xC0 && !first; at += 0x40) {  // vertex, then pixel
      const uint32_t count = g::ReadU32(base, at + 0x08), list = g::ReadU32(base, at + 0x20);
      uint32_t in_a_row = 0, run_first = 0;
      for (uint32_t k = 0; k < count && k < 256 && GrassReadable(list + 8 * k) && !first; ++k) {
        const uint32_t slot = g::ReadU32(base, list + 8 * k) / 4, offset = g::ReadU32(base, list + 8 * k + 4);
        if (slot == 1 && in_a_row && offset == run_first + 0x10 * in_a_row) {
          ++in_a_row;
        } else if (slot == 1 && (offset == 0x530 || offset == 0x540 || offset == 0x550)) {
          in_a_row = 1;
          run_first = offset;
        } else {
          in_a_row = 0;
        }
        if (in_a_row == 4) first = run_first;
      }
    }
    std::lock_guard<std::mutex> lock(mutex);
    if (binds.size() > 16384) binds.clear();
    binds[pass] = first;
  }
  if (!first) return kShadowRowsNone;
  for (uint32_t r = 0; r < 4; ++r) {
    const uint32_t offset = first + 0x10 * r;
    if (DrawnValue(base, values, offset, rows[r], 4)) continue;  // as the game drew the object, when that was kept
    if (!GrassReadable(values + offset) || !GrassReadable(values + offset + 12)) return kShadowRowsNone;
    for (uint32_t i = 0; i < 4; ++i) {
      rows[r][i] = g::ReadF32(base, values + offset + 4 * i);
      if (!std::isfinite(rows[r][i])) return kShadowRowsNone;
    }
  }
  // w's row is of unit length in every one read (rn46n); anything else isn't a shadow matrix (the heap's fill, a
  // block not written yet)
  const float* w = rows[3];
  const float w_length = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
  if (w_length > 0.5f && w_length < 2.0f && std::isfinite(w[3])) return kShadowRowsScene;
  // rn46z: a map of the object's own: w's row 0 0 0 1, x and y rows square to each other and of like length
  const float* x = rows[0];
  const float* y = rows[1];
  const float x_length = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
  const float y_length = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
  const float across = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
  const bool own = w_length < 1e-6f && std::fabs(w[3] - 1.0f) < 1e-4f && x_length > 1e-6f &&
                   y_length > 0.5f * x_length && y_length < 2.0f * x_length &&
                   std::fabs(across) < 0.05f * x_length * y_length;
  return own ? kShadowRowsOwn : kShadowRowsNone;
}

// [rexglue-native] 2026-11-11 rn46t (debug, cod3_debug_ngl_side_pass_probe with cod3_debug_ngl_side_shadow_game): a
// lit object's pass in which ShadowRowsOf found no rows: once a pass, up to 48, from frame 3000: the effect, the
// color map, and every vertex register the pass fills from the value block, with the four floats there now (not as
// drawn: nothing is noted for DrawnValue), to find the passes that keep their shadow rows at other offsets (a
// register whose floats are a row of the frame's matrix, which the first line gives).
std::string PassEffect(uint8_t* base, uint32_t node);  // (below)
// [rexglue-native] 2026-11-11 rn46w (debug): a compiled pass's four constant lists in short (compiled +0x00, +0x40,
// +0x80 the vertex shader's floats, +0xC0 the pixel shader's): each list's row count and first register, then its
// rows as runs "c<first>[-<last>]=<slot>+<offset>" (a run: the same slot, offsets 0x10 apart, as the bones are).
// rn46v's picture showed every soldier still without shadow rows after rn46u looked through the whole vertex list.
std::string PassListsShort(uint8_t* base, uint32_t compiled) {
  std::string text;
  char item[96];
  for (uint32_t at = compiled; at < compiled + 0x100 && text.size() < 1800; at += 0x40) {
    if (!GrassReadable(at) || !GrassReadable(at + 0x24)) break;
    const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
    const uint32_t first_raw = g::ReadU32(base, at + 0x1C), first = (first_raw & 0x7FF) / 4;
    std::snprintf(item, sizeof item, " || list +%X: %u rows from c%u (raw %08X):", at - compiled, count, first,
                  first_raw);
    text += item;
    if (count > 1024 || !GrassReadable(rows)) continue;
    uint32_t run_from = 0, run_slot = 0, run_offset = 0, run_length = 0;
    const auto say_run = [&] {
      if (!run_length) return;
      if (run_length == 1) {
        std::snprintf(item, sizeof item, " c%u=%u+%X", run_from, run_slot, run_offset);
      } else {
        std::snprintf(item, sizeof item, " c%u-%u=%u+%X..", run_from, run_from + run_length - 1, run_slot,
                      run_offset);
      }
      text += item;
    };
    for (uint32_t k = 0; k < count && GrassReadable(rows + 8 * k) && text.size() < 1800; ++k) {
      const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
      if (run_length && slot == run_slot && offset == run_offset + 0x10 * run_length) {
        ++run_length;
        continue;
      }
      say_run();
      run_from = first + k;
      run_slot = slot;
      run_offset = offset;
      run_length = 1;
    }
    say_run();
  }
  return text;
}
void LogPassWithoutRows(uint8_t* base, uint32_t node, uint32_t color_map, bool skinned, uint64_t frame) {
  static std::mutex mutex;
  static std::unordered_set<uint32_t> seen;
  static bool matrix_said = false;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass)) return;
  bool say_matrix = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 48 || !seen.insert(pass).second) return;
    say_matrix = !matrix_said && t_game_shadow.frame == frame && t_game_shadow.count > 0;
    if (say_matrix) matrix_said = true;
  }
  char item[112];
  if (say_matrix) {
    std::string rows;
    for (int r = 0; r < 4; ++r) {
      const float* v = t_game_shadow.rows[0][r];
      std::snprintf(item, sizeof item, " | %.6g %.6g %.6g %.6g", v[0], v[1], v[2], v[3]);
      rows += item;
    }
    REXLOG_INFO("cod3: ngl side: rn46t the frame's shadow matrix (frame {}):{}", frame, rows);
  }
  const PassBinding binding = ReadVertexBinding(base, node);
  const std::string name = GameTexture(base, color_map).Name("-");
  std::string text;
  for (uint32_t c = 16; binding.ok && c < PassBinding::kMaxRegisters; ++c) {
    if (binding.slot[c] == 0) continue;
    if (binding.slot[c] != 1) {
      std::snprintf(item, sizeof item, " | c%u=%u+%X", c, binding.slot[c], binding.offset[c]);
      text += item;
      continue;
    }
    const uint32_t from = binding.values + binding.offset[c];
    if (!binding.values || !GrassReadable(from) || !GrassReadable(from + 12)) continue;
    std::snprintf(item, sizeof item, " | c%u=+%X (%.5g %.5g %.5g %.5g)", c, binding.offset[c],
                  g::ReadF32(base, from), g::ReadF32(base, from + 4), g::ReadF32(base, from + 8),
                  g::ReadF32(base, from + 12));
    text += item;
  }
  REXLOG_INFO("cod3: ngl side: rn46t no shadow rows found: pass {:08X} (effect \"{}\", color map \"{}\", {}, frame "
              "{}); vertex registers:{}",
              pass, PassEffect(base, node), name, skinned ? "skinned" : "rigid", frame, text);
  const uint32_t compiled = g::ReadU32(base, pass + 0xDC);
  if (skinned && GrassReadable(compiled)) {  // rn46w
    REXLOG_INFO("cod3: ngl side: rn46w pass {:08X} (effect \"{}\", color map \"{}\"), its lists:{}", pass,
                PassEffect(base, node), name, PassListsShort(base, compiled));
  }
}

// rn46q: an object's rows put with the frame's matrices (GameShadowRows)
void KeepShadowRows(uint64_t frame, const float rows[4][4]) {
  GameShadowRows& kept = t_game_shadow;
  if (kept.frame != frame) {
    kept = GameShadowRows{};
    kept.frame = frame;
  }
  auto length3 = [](const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
  const float w_length = length3(rows[3]), x_length = length3(rows[0]);
  for (int k = 0; k < kept.count; ++k) {
    const float* w = kept.rows[k][3];
    const float cosine = (w[0] * rows[3][0] + w[1] * rows[3][1] + w[2] * rows[3][2]) / (length3(w) * w_length);
    const float kept_x = length3(kept.rows[k][0]);
    if (cosine > 0.999f && std::fabs(w[3] - rows[3][3]) < 0.02f * std::fabs(w[3]) + 50.0f &&
        x_length > 0.9f * kept_x && x_length < 1.1f * kept_x) {
      ++kept.objects[k];
      return;
    }
  }
  if (kept.count >= GameShadowRows::kMost) {
    ++kept.others;
    return;
  }
  std::memcpy(kept.rows[kept.count], rows, sizeof kept.rows[0]);
  kept.objects[kept.count++] = 1;
}
// rn46z: an object with a map of its own (kShadowRowsOwn), counted for the frame's line: how many such objects and
// how many different maps (the x and y rows' constants within 0.01 of a kept one's: the same map)
// rn47a: `at` is the object's place (or null: not placed), for the map's spread
void KeepOwnRows(uint64_t frame, const float rows[4][4], const float* at) {
  GameShadowRows& kept = t_game_shadow;
  if (kept.frame != frame) {
    kept = GameShadowRows{};
    kept.frame = frame;
  }
  ++kept.own;
  int map = -1;
  for (int k = 0; k < kept.own_maps && map < 0; ++k) {
    if (std::fabs(kept.own_at[k][0] - rows[0][3]) < 0.01f && std::fabs(kept.own_at[k][1] - rows[1][3]) < 0.01f) map = k;
  }
  if (map < 0) {
    if (kept.own_maps >= GameShadowRows::kMost) return;
    map = kept.own_maps++;
    kept.own_at[map][0] = rows[0][3];
    kept.own_at[map][1] = rows[1][3];
    const float* x = rows[0];
    kept.own_box[map] = 2.0f / std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
  }
  ++kept.own_objects[map];
  if (!at) return;
  for (int i = 0; i < 3; ++i) {
    kept.own_low[map][i] = kept.own_placed[map] ? std::min(kept.own_low[map][i], at[i]) : at[i];
    kept.own_high[map][i] = kept.own_placed[map] ? std::max(kept.own_high[map][i], at[i]) : at[i];
  }
  ++kept.own_placed[map];
}

// [rexglue-native] 2026-11-10 rn46g: whether a color map is one of the foliage shader's, by its own name's start
// ("foliage_masked$"); kept per texture with the name it was judged by (a texture's place can be another's on the
// next level).
bool FoliageMap(uint8_t* base, uint32_t texture) {
  static thread_local FrameAnswers<uint32_t, bool> answers;
  if (const bool* known = answers.Find(texture)) return *known;
  static std::mutex mutex;
  static std::unordered_map<uint32_t, std::pair<uint32_t, bool>> kept;
  if (!texture || !IsTexture(base, texture)) return false;
  const uint32_t name_at = g::ReadU32(base, texture + kTextureName);
  if (!Pointer(name_at) || !Readable(name_at)) return false;
  std::lock_guard<std::mutex> lock(mutex);
  const auto it = kept.find(texture);
  const bool same = it != kept.end() && it->second.first == name_at;
  const bool foliage = same ? it->second.second : InlineName(base, name_at + 4).rfind("foliage_masked$", 0) == 0;
  if (!same && (kept.size() < 8192 || it != kept.end())) kept[texture] = {name_at, foliage};
  answers.Keep(texture, foliage);
  return foliage;
}

// [rexglue-native] 2026-11-10 rn46h (debug, cod3_debug_ngl_side_foliage_probe): where the foliage shader's c28 comes
// from. It is 0.39 at every foliage draw of the Forest and St-Bert and 0.3 at every one of Saint-Lo (rn46f), the same
// for every foliage material of a level. For the first six foliage materials: the material's first words, its
// parameter table (rn41o's layout: +0x24 the count, +0x28 entries of 0x24 bytes: the name, +0x10 the type, +0x14 the
// value) with each value's four floats, every float from 0.29 to 0.40 in the object's and the material's first 0x200
// bytes and one pointer deep from the material, and (rn46i) the pass's vertex constants' binding. (rn46h also searched
// the game's own data, 0x82000000 up, for three floats in a row all 0.39 or all 0.3: none on three levels.)
void LogFoliageMaterial(uint8_t* base, uint32_t node, uint32_t object, uint32_t material) {
  static std::mutex mutex;
  static std::unordered_set<uint32_t> seen;
  static bool scanned = false;
  bool scan = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 6 || !seen.insert(material).second) return;
    scan = !scanned;
    scanned = true;
  }
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  // [rexglue-native-mem] 2026-11-11: DataU32 in this function (the material: game data)
  auto f32 = [base](uint32_t a) {
    const uint32_t bits = DataU32(base, a);  // [rexglue-native-mem]
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
  };
  auto close_to = [](float f) { return f >= 0.29f && f <= 0.40f; };
  char item[96];
  if (safe(material, 0x200)) {
    std::string entries;
    const uint32_t count = DataU32(base, material + 0x24), table = DataU32(base, material + 0x28);
    for (uint32_t k = 0; k < count && k < 24 && safe(table + 0x24 * k, 0x24); ++k) {
      const uint32_t entry = table + 0x24 * k;
      const uint32_t name = DataU32(base, entry), type = DataU32(base, entry + 0x10);  // [rexglue-native-mem]
      const uint32_t value = DataU32(base, entry + 0x14);                                // [rexglue-native-mem]
      std::snprintf(item, sizeof item, " | %u \"%s\" type %u value %08X", k,
                    safe(name, 8) ? InlineName(base, name + 4).c_str() : "-", type, value);
      entries += item;
      if (safe(value, 0x10)) {
        std::snprintf(item, sizeof item, ": %.4g %.4g %.4g %.4g", f32(value), f32(value + 4), f32(value + 8),
                      f32(value + 12));
        entries += item;
      }
    }
    std::string floats;
    int found = 0;
    for (uint32_t at = 0; at < 0x200 && found < 40; at += 4) {
      const uint32_t word = DataU32(base, material + at);  // [rexglue-native-mem]
      if (close_to(f32(material + at))) {
        std::snprintf(item, sizeof item, " +%X %.4g", at, f32(material + at));
        floats += item;
        ++found;
      } else if (at < 0x80 && word != material && safe(word, 0x100)) {
        for (uint32_t deep = 0; deep < 0x100 && found < 40; deep += 4) {
          if (!close_to(f32(word + deep))) continue;
          std::snprintf(item, sizeof item, " +%X>+%X %.4g", at, deep, f32(word + deep));
          floats += item;
          ++found;
        }
      }
    }
    std::string own;
    if (safe(object, 0x200)) {
      for (uint32_t at = 0; at < 0x200; at += 4) {
        if (!close_to(f32(object + at))) continue;
        std::snprintf(item, sizeof item, " +%X %.4g", at, f32(object + at));
        own += item;
      }
    }
    REXLOG_INFO("cod3: ngl side: rn46h foliage material {:08X} (object {:08X}): {}; {} parameters at {:08X}:{}; "
                "floats 0.29-0.40 in the material:{}; in the object:{}",
                material, object, Words(base, material, 24), count, table, entries, floats, own);
  }
  (void)scan;  // rn46h's search of the game's own data for three such floats in a row found none on three levels
  // rn46i: the pass's vertex shader float constants as the pass binds them (0x82154C08: the list at compiled +0x80;
  // the pixel shader's is at +0xC0, ReadPassBinding): its first words, each register's slot and offset with the
  // floats there now (slot 1 the state's value block, 2 NGL's globals, 3 0x829118E0, 4 the light block, 6
  // 0x829124E0, 7 what 0x829111B0 points to), and the masked entries 0x82154DC0 copies (+0x34 how many, +0x38 entries
  // of 0x30 bytes: slot x 4, offset, then two vectors of literals).
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + 0x18) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0x180)) return;
  // [rexglue-native-render] 2026-11-11 rn48j (the release check, tools/mp_aliases.py --check): the bases by their
  // names, which have cod3mp's twins (kCurrentScene, kPassBase3/4/6, kPassBase7Pointer; globals_sp_to_mp.tsv), not
  // the campaign's addresses written out
  const uint32_t bases[8] = {0,
                             GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0,
                             g::ReadU32(base, kCurrentScene),
                             kPassBase3,
                             kPassBase4,
                             0,
                             kPassBase6,
                             g::ReadU32(base, kPassBase7Pointer)};
  for (uint32_t list : {0x80u, 0x140u}) {
    const uint32_t at = compiled + list;
    const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
    const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
    std::string text;
    for (uint32_t k = 0; k < count && k < 40 && GrassReadable(rows + 8 * k); ++k) {
      const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
      std::snprintf(item, sizeof item, " | c%u=slot %u+%X", first + k, slot, offset);
      text += item;
      const uint32_t from = slot < 8 ? bases[slot] + offset : 0;
      if (slot && slot < 8 && bases[slot] && GrassReadable(from) && GrassReadable(from + 12)) {
        std::snprintf(item, sizeof item, " (%.4g %.4g %.4g %.4g)", g::ReadF32(base, from), g::ReadF32(base, from + 4),
                      g::ReadF32(base, from + 8), g::ReadF32(base, from + 12));
        text += item;
      }
    }
    const uint32_t masked = g::ReadU32(base, at + 0x34), entries = g::ReadU32(base, at + 0x38);
    std::string pairs;
    for (uint32_t k = 0; k < masked && k < 8 && GrassReadable(entries + 0x30 * k) &&
                         GrassReadable(entries + 0x30 * k + 0x2C); ++k) {
      const uint32_t entry = entries + 0x30 * k;
      std::snprintf(item, sizeof item, " | slot %u+%X:", g::ReadU32(base, entry) / 4, g::ReadU32(base, entry + 4));
      pairs += item;
      for (uint32_t w = 0x10; w < 0x30; w += 4) {
        std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, entry + w));
        pairs += item;
      }
    }
    REXLOG_INFO("cod3: ngl side: rn46i foliage material {:08X} pass {:08X} compiled {:08X} state {:08X} values "
                "{:08X}, list +{:X}: {}; {} vectors from register {}:{}; {} masked:{}",
                material, pass, compiled, state, bases[1], list, Words(base, at, 16), count, first, text, masked,
                pairs);
  }
}

std::string PassEffect(uint8_t* base, uint32_t node);  // (below)
// [rexglue-native] 2026-11-10 rn46k (debug, cod3_debug_ngl_side_pass_probe): what each lit rigid object's pass reads.
// The foliage pass takes its sun times a level's factor from the state's value block (c28 = slot 1 +0x930: rn46i);
// Saint-Lo's crates and barrels come out brighter natively than in the game (lvl j), so the other vertex-lit passes
// may take such a factor too, where the native side takes 1. Once per pass, up to 48: the effect's name, the color
// map's, the vertex shader's constants (the list at compiled +0x80) and the pixel shader's (+0xC0) as {register = slot
// + offset (the floats there now)} (slots as in LogFoliageMaterial), and the native draw's light.
void LogLitPass(uint8_t* base, uint32_t node, uint32_t color_map, const char* kind, const std::string& native_light) {
  static std::mutex mutex;
  static std::unordered_set<uint32_t> seen;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + 0x18) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0x140)) return;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 48 || !seen.insert(pass).second) return;
  }
  // [rexglue-native-render] 2026-11-11 rn48j (the release check, tools/mp_aliases.py --check): the bases by their
  // names, which have cod3mp's twins (kCurrentScene, kPassBase3/4/6, kPassBase7Pointer; globals_sp_to_mp.tsv), not
  // the campaign's addresses written out
  const uint32_t bases[8] = {0,
                             GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0,
                             g::ReadU32(base, kCurrentScene),
                             kPassBase3,
                             kPassBase4,
                             0,
                             kPassBase6,
                             g::ReadU32(base, kPassBase7Pointer)};
  const std::string name = GameTexture(base, color_map).Name("-");
  std::string text;
  char item[96];
  for (uint32_t list : {0x80u, 0xC0u}) {
    const uint32_t at = compiled + list;
    const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
    const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
    std::snprintf(item, sizeof item, " || %s, %u from register %u:", list == 0x80 ? "vertex" : "pixel", count, first);
    text += item;
    for (uint32_t k = 0; k < count && k < 40 && GrassReadable(rows + 8 * k); ++k) {
      const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
      std::snprintf(item, sizeof item, " | c%u=%u+%X", list == 0x80 ? first + k : first + k - 256, slot, offset);
      text += item;
      const uint32_t from = slot < 8 ? bases[slot] + offset : 0;
      if (slot && slot < 8 && bases[slot] && GrassReadable(from) && GrassReadable(from + 12)) {
        std::snprintf(item, sizeof item, " (%.4g %.4g %.4g %.4g)", g::ReadF32(base, from), g::ReadF32(base, from + 4),
                      g::ReadF32(base, from + 8), g::ReadF32(base, from + 12));
        text += item;
      }
    }
  }
  REXLOG_INFO("cod3: ngl side: rn46k {} pass {:08X} (effect \"{}\", color map \"{}\", state {:08X}, values {:08X}); "
              "native: {}{}",
              kind, pass, PassEffect(base, node), name, state, bases[1], native_light, text);
}

// [rexglue-native] 2026-11-10 rn46i: the foliage shader's diffuse factor (its vertex c28) as the object's pass binds
// it: the register's row in the pass's vertex constants (the list at compiled +0x80: LogFoliageMaterial), when it is
// filled from the state's value block (slot 1), read there. False when it isn't bound so or isn't a sane color.
// rn46i's runs: every foliage pass of Saint-Lo and the Forest and most of St-Bert's bind c24 to the light block's
// +0x110 (the irradiance rows' zz row), c25 to its +0x170 (their z row), c26 and c27 to the value block's +0x7C0 and
// +0x880 (the sun's place and color) and c28 to its +0x930: 0.3 0.3 0.3 at Saint-Lo, 0.39 0.39 0.39 at St-Bert and the
// Forest. One St-Bert material with a foliage map ("hedgerows_di", which has a lightmap too) has another pass (c24
// the light block's +0x30, c28 the value block's +0x6F0, not a color): another shader, not this one.
// rn46j: so the pass is this shader's only when c24 is bound to the light block's +0x110 as well.
// [acct2-bro] 2026-11-13 rn63d: FoliageSun is what the same pass binds right before the factor: the sun's color (c27,
// the twin's c25) and before that the sun's place (c26, the twin's c24), each read only when its register is filled
// from the state's value block (slot 1) and the floats are sane; as the game drew the object when that was kept
// (DrawnValue, as ReadBound), else as the block holds them now. FoliageDiffuse fills it when asked to.
struct FoliageSun {
  bool color_read = false, place_read = false;
  float color[3] = {}, place[3] = {};
};

bool FoliageDiffuse(uint8_t* base, uint32_t node, float* into, FoliageSun* sun = nullptr) {
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + 0x18) : 0;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0xC0) || !GrassReadable(values)) return false;
  const uint32_t at = compiled + 0x80;
  const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
  const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
  // [acct2-bro] 2026-11-13 rn63c: the shader has a twin without the wind's two registers (vertex shader
  // 022E6861F1D75173, The Mace's bare trees; t47's host-draw lines: c22 the ambient, c24 the sun's place, c25 its
  // color, c26 the factor), taken as bound the same way two registers lower. Each layout: the ambient's register,
  // then the factor's. into is written only when a layout fits.
  constexpr uint32_t kLayouts[2][2] = {{24, 28}, {22, 26}};
  if (count > 64) return false;
  for (const auto& layout : kLayouts) {
    const uint32_t ambient = layout[0], factor = layout[1];
    if (ambient < first || factor >= first + count) continue;
    const uint32_t ambient_row = rows + 8 * (ambient - first);
    if (!GrassReadable(ambient_row) || !GrassReadable(ambient_row + 4)) continue;
    if (g::ReadU32(base, ambient_row) / 4 != 4 || g::ReadU32(base, ambient_row + 4) != 0x110) continue;  // rn46j
    const uint32_t row = rows + 8 * (factor - first);
    if (!GrassReadable(row) || !GrassReadable(row + 4)) continue;
    const uint32_t slot = g::ReadU32(base, row) / 4, offset = g::ReadU32(base, row + 4);
    const uint32_t from = values + offset;
    if (slot != 1 || offset > 0x4000 || !GrassReadable(from) || !GrassReadable(from + 8)) continue;
    float read[3];
    bool sane = true;
    // [thread2] 2026-12-15: the draw's own material's factor; the shared block has the last drawn material's
    if (!takepass::Active() || !DrawnValue(base, values, offset, read, 3)) {
      for (uint32_t i = 0; i < 3; ++i) read[i] = g::ReadF32(base, from + 4 * i);
    }
    staleblock::Apply(base, state, t_draw_scene, from, 3, read, staleblock::kFoliageDiffuse);  // [thread2 staleblock]
    for (uint32_t i = 0; i < 3; ++i) sane = sane && std::isfinite(read[i]) && read[i] >= 0.0f && read[i] <= 4.0f;
    if (!sane) continue;
    for (uint32_t i = 0; i < 3; ++i) into[i] = read[i];
    if (sun) {  // rn63d: the two registers before the factor's
      auto bound = [&](uint32_t reg, float* held, float low, float high) {
        if (reg < first) return false;
        const uint32_t reg_row = rows + 8 * (reg - first);
        if (!GrassReadable(reg_row) || !GrassReadable(reg_row + 4)) return false;
        const uint32_t where = g::ReadU32(base, reg_row + 4), at_value = values + where;
        if (g::ReadU32(base, reg_row) / 4 != 1 || where > 0x4000) return false;
        if (!GrassReadable(at_value) || !GrassReadable(at_value + 8)) return false;
        const bool drawn = DrawnValue(base, values, where, held, 3);
        if (!drawn) {
          for (uint32_t i = 0; i < 3; ++i) held[i] = g::ReadF32(base, at_value + 4 * i);
        }
        staleblock::Apply(base, state, t_draw_scene, at_value, 3, held, staleblock::kFoliageDiffuse);  // staleblock
        for (uint32_t i = 0; i < 3; ++i) {
          if (!std::isfinite(held[i]) || held[i] < low || held[i] > high) return false;
        }
        return true;
      };
      sun->color_read = bound(factor - 1, sun->color, 0.0f, 16.0f);
      sun->place_read = bound(factor - 2, sun->place, -1e9f, 1e9f);
    }
    return true;
  }
  return false;
}

// [rexglue-native] 2026-11-10 rn41q: the effect a node's first pass was compiled from, by the pass's own text
// (rn41n-p: a pass's +0xD8 points to {its annotations, a count, its state text}, and the text reads "Draw=Geometry;"
// then "... PixelShader = compile ps_3_0 standard_7_1_PixelShader(); ..."): "standard_7_1", or "" when there is
// no such text. Read only through Readable and the GPU view (rn41m), and kept per pass (a pass's text doesn't change).
// [acct2-bro] 2026-11-12 rn57f: TechniqueEffect is PassEffect's body, by the technique itself (for the technique
// a material names, MaterialTechnique); PassEffect hands it the node's.
struct KeptEffectNames {
  std::mutex mutex;
  std::unordered_map<uint32_t, std::string> by_pass;
};
KeptEffectNames& EffectNames() {
  static KeptEffectNames names;
  return names;
}
// [clock-effects-audit] 2026-12-22: a new level's passes can lie where the last one's did (ForgetEverything)
void ForgetEffectNames() {
  KeptEffectNames& names = EffectNames();
  std::lock_guard<std::mutex> lock(names.mutex);
  names.by_pass.clear();
}
std::string TechniqueEffect(uint8_t* base, uint32_t technique) {
  static thread_local FrameAnswers<uint32_t, std::string> answers;  // by the pass
  std::mutex& mutex = EffectNames().mutex;
  std::unordered_map<uint32_t, std::string>& kept = EffectNames().by_pass;
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  // [rexglue-native-mem] 2026-11-11: DataU32 in this function (technique, pass, text: game data)
  const uint32_t pass = safe(technique, 0x10) ? DataU32(base, technique + 0x0C) : 0;  // [rexglue-native-mem]
  if (!safe(pass, 0xE0)) return {};
  if (const std::string* known = answers.Find(pass)) return *known;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const auto it = kept.find(pass);
    if (it != kept.end()) {
      answers.Keep(pass, it->second);
      return it->second;
    }
  }
  constexpr uint32_t kTextBytes = 0x200;
  std::string name;
  const uint32_t block = DataU32(base, pass + 0xD8);  // [rexglue-native-mem]
  const uint32_t text = safe(block, 0x0C) ? DataU32(base, block + 8) : 0;  // [rexglue-native-mem]
  if (safe(text, kTextBytes)) {
    std::string chars;
    for (uint32_t i = 0; i < kTextBytes; ++i) {  // the words' bytes, high first
      chars += static_cast<char>((DataU32(base, text + (i & ~3u)) >> (8 * (3 - (i & 3)))) & 0xFF);
    }
    const std::string key = "PixelShader = compile ps_3_0 ", tail = "_PixelShader";
    const size_t at = chars.find(key);
    if (chars.compare(0, 5, "Draw=") == 0 && at != std::string::npos) {
      size_t end = at + key.size();
      while (end < chars.size() && (std::isalnum(static_cast<unsigned char>(chars[end])) || chars[end] == '_')) ++end;
      const std::string function = chars.substr(at + key.size(), end - at - key.size());
      if (function.size() > tail.size() && function.compare(function.size() - tail.size(), tail.size(), tail) == 0) {
        name = function.substr(0, function.size() - tail.size());
      }
    }
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (kept.size() < 8192) kept.emplace(pass, name);
  return name;
}

// [thread2 f1-wind] 2026-12-01 (README W2): the game's foliage sway for one draw, as its pass binds it. The wind
// build of the foliage vertex shader (45949C0D5F0EB710; its twin 022E6861F1D75173 has no wind and binds the light
// two registers lower, rn63c) reads c19 = (spatial frequency, amplitude, speed) and c20.x = the time. rn46k's logs
// (runs/rexglue-native-nlogx-*-saint_lo, 2026-11-11) show every foliage pass binding both from the state's value
// block (slot 1): c19 at +0x300 (-4.41 -1.201 3.5 on Saint-Lo), c20 at +0x3B0 (x 12.76 .. 12.88, rising: seconds).
// into = (c19.x, c19.y, c19.z x c20.x, 1), the product rounded to a float as the shader's muls does; false (into
// untouched) unless the pass is the wind build (c24 bound to the light block's +0x110, rn46j) with both rows in the
// value block and sane. Each value as the game drew the object when that was kept (DrawnValue), else as the block
// holds it now. Read once per draw at take time: nothing here counts frames.
// [thread2 swayreset] 2026-12-07: scene is the draw's own scene (Solid::scene). The time row is taken from it when the
// state's parameter list (state +0x30: entries next +0x0C, type +0x10, target +0x14, as 0x82141D40 walks it) has a
// type 0x19 entry whose target is that row's first float (cod3_foliage_wind_scene_time); any other row, as before.
float SceneWindTime(uint8_t* base, uint32_t scene);
thread_local float t_foliage_time = 0.0f;  // [thread2 clockalign] debug: the last FoliageWind's c20.x
thread_local float t_foliage_block_time = 0.0f;  // [thread2 swayreset] debug: what the block held for it
thread_local bool t_foliage_from_scene = false;  // [thread2 swayreset] debug: the time was the scene's
// [thread2 swayreset] whether the state's material time parameter (0x19) writes the u32 at target
bool TimeParameterTargets(uint8_t* base, uint32_t state, uint32_t target) {
  constexpr uint32_t kList = 0x30, kNext = 0x0C, kType = 0x10, kTarget = 0x14, kTimeType = 0x19;
  constexpr int kMostEntries = 256;  // as anim_clock's walk of the same list
  if (!GrassReadable(state + kList)) return false;
  uint32_t entry = g::ReadU32(base, state + kList);
  for (int i = 0; i < kMostEntries && Pointer(entry) && GrassReadable(entry + kTarget); ++i) {
    if (g::ReadU32(base, entry + kType) == kTimeType && g::ReadU32(base, entry + kTarget) == target) return true;
    entry = g::ReadU32(base, entry + kNext);
  }
  return false;
}
bool FoliageWind(uint8_t* base, uint32_t node, uint32_t scene, float* into) {
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  const uint32_t state = GrassReadable(node) ? g::ReadU32(base, node + 0x18) : 0;
  const uint32_t values = GrassReadable(state) ? g::ReadU32(base, state + 0x1C) : 0;
  if (!GrassReadable(compiled) || !GrassReadable(compiled + 0xC0) || !GrassReadable(values)) return false;
  const uint32_t at = compiled + 0x80;
  const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
  const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
  constexpr uint32_t kWindRow = 19, kTimeRow = 20, kAmbientRow = 24;  // the wind build's layout (rn63c)
  if (count > 64 || first > kWindRow || kAmbientRow >= first + count) return false;
  auto row_of = [&](uint32_t reg) { return rows + 8 * (reg - first); };
  const uint32_t ambient_row = row_of(kAmbientRow);
  if (!GrassReadable(ambient_row) || !GrassReadable(ambient_row + 4)) return false;
  if (g::ReadU32(base, ambient_row) / 4 != 4 || g::ReadU32(base, ambient_row + 4) != 0x110) return false;  // rn46j
  auto bound = [&](uint32_t reg, float* held) {
    const uint32_t row = row_of(reg);
    if (!GrassReadable(row) || !GrassReadable(row + 4)) return false;
    const uint32_t slot = g::ReadU32(base, row) / 4, where = g::ReadU32(base, row + 4);
    if (slot != 1 || where > 0x4000 || !GrassReadable(values + where) || !GrassReadable(values + where + 8)) {
      return false;
    }
    if (!DrawnValue(base, values, where, held, 3)) {
      for (uint32_t i = 0; i < 3; ++i) held[i] = g::ReadF32(base, values + where + 4 * i);
    }
    // [thread2 staleblock] the wind row (c19) is a material constant; the time row's own fix is swayreset's below,
    // so only the count goes through here (the scene is passed 0: nothing replaced)
    staleblock::Apply(base, state, 0, values + where, 3, held, staleblock::kFoliageWind);
    return std::isfinite(held[0]) && std::isfinite(held[1]) && std::isfinite(held[2]);
  };
  float wind[3], time[3];
  if (!bound(kWindRow, wind) || !bound(kTimeRow, time)) return false;
  // [thread2 swayreset] the time row: the job's value for this draw (its scene's time), not its last write
  t_foliage_block_time = time[0];
  t_foliage_from_scene = false;
  if (REXCVAR_GET(cod3_foliage_wind_scene_time) && Pointer(scene) &&
      TimeParameterTargets(base, state, values + g::ReadU32(base, row_of(kTimeRow) + 4))) {
    time[0] = SceneWindTime(base, scene);
    t_foliage_from_scene = true;
  }
  // sane: a sway of at most 100 units and a phase that a float still steps (|time x speed| < 2^24)
  if (std::fabs(wind[1]) > 100.0f || std::fabs(wind[0]) > 1000.0f || std::fabs(time[0] * wind[2]) > 16777216.0f) {
    return false;
  }
  into[0] = wind[0];
  into[1] = wind[1];
  into[2] = wind[2] * time[0];  // the shader's maxs c19.z, muls_prev c20.x (instructions 9-10)
  t_foliage_time = time[0];  // [thread2 clockalign] debug
  into[3] = 1.0f;
  return true;
}

// [thread2 swayreset] 2026-12-07 debug (cod3_debug_sway_continuity, default off): the sway time every swaying draw
// takes, checked per list and per view. A view is the k-th distinct scene a list's foliage draws come from (scene
// objects can change between lists; their order is the game's view order: the main views, then any other scene the
// list draws foliage in, such as a shadow caster's). Counted and logged ('sw2 kind list view scene time other step'):
// "back" a view's time below its time in the last list it drew in; "jump" a step over that list's world scene step
// (anim_clock's) + 1 ms; "draw" a draw whose time differs from its view's first in the list; "view" a view whose time
// differs from view 0's in the same list. Every 600 lists an 'sw3' line with the totals. On the take's thread, one
// list at a time; a lock only because the take can move between the game's thread and the worker.
struct SwayView {
  uint32_t scene = 0;
  float first = 0.0f;
};
struct SwayCheck {
  uint64_t list = ~0ull;
  double list_scene_s = 0.0;
  SwayView views[8];
  int view_count = 0;
  float last[8] = {};
  double last_scene_s[8] = {};
  bool had[8] = {};
  uint64_t lists = 0, draws = 0, back = 0, jump = 0, draw = 0, view = 0;
};
void SwayContinuity(uint32_t scene, float time) {
  static std::mutex mutex;
  static SwayCheck c;
  std::lock_guard<std::mutex> lock(mutex);
  const auto m = cod3::anim_clock::LastSceneMoment();
  auto line = [&](const char* kind, int v, float other, double step) {
    REXLOG_INFO("cod3: sw2 {} {} {} {:08X} {:.6f} {:.6f} {:.6f}", kind, m.frame, v, scene, time, other, step);
  };
  if (m.frame != c.list) {  // a new list: the last one's views become each view's last
    for (int v = 0; v < c.view_count; ++v) {
      c.last[v] = c.views[v].first;
      c.last_scene_s[v] = c.list_scene_s;
      c.had[v] = true;
    }
    c.list = m.frame;
    c.list_scene_s = m.scene_s;
    c.view_count = 0;
    if (++c.lists % 600 == 0) {
      REXLOG_INFO("cod3: sw3 lists {} draws {} back {} jump {} draw {} view {}", c.lists, c.draws, c.back, c.jump,
                  c.draw, c.view);
    }
  }
  ++c.draws;
  int v = 0;
  while (v < c.view_count && c.views[v].scene != scene) ++v;
  if (v == c.view_count) {
    if (v == 8) return;  // more scenes than views: not checked
    c.views[v] = SwayView{scene, time};
    ++c.view_count;
    if (c.had[v]) {
      const double step = c.list_scene_s - c.last_scene_s[v];
      if (time < c.last[v]) {
        ++c.back;
        line("back", v, c.last[v], step);
      } else if (double(time) - double(c.last[v]) > std::max(step, 0.0) + 0.001) {
        ++c.jump;
        line("jump", v, c.last[v], step);
      }
    }
    if (v > 0 && time != c.views[0].first) {
      ++c.view;
      line("view", v, c.views[0].first, 0.0);
    }
  } else if (time != c.views[v].first) {
    ++c.draw;
    line("draw", v, c.views[v].first, 0.0);
  }
}

std::string PassEffect(uint8_t* base, uint32_t node) {
  return TechniqueEffect(base, GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0);
}

// [acct2-bro] 2026-11-12 rn57f: the technique a generic node's material names, as the game's node maker
// (0x82145088) finds it: the node's state (+0x18, the material's +0x14) holds a count (+0x08) and a list (+0x0C)
// of techniques, 0x18 bytes each, and the material's +0x20 is the entry. The node's own technique (+0x1C) is
// that one unless the object's flags (the word its +0x88 points to) have 0x100 and the list holds more than one:
// then it is the first technique whose own flags (its first word) have 4. 0 when it can't be read.
uint32_t MaterialTechnique(uint8_t* base, uint32_t node, uint32_t* entry = nullptr, uint32_t* entries = nullptr) {
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  if (!GrassReadable(node)) return 0;
  const uint32_t material = g::ReadU32(base, node + kNodeMaterial);
  const uint32_t state = g::ReadU32(base, node + 0x18);
  if (!Pointer(material) || !safe(material, 0x24) || !Pointer(state) || !safe(state, 0x10)) return 0;
  const uint32_t count = DataU32(base, state + 0x08), list = DataU32(base, state + 0x0C);
  const uint32_t index = DataU32(base, material + 0x20);
  if (!Pointer(list) || count == 0 || count > 64 || index >= count) return 0;
  const uint32_t technique = list + 0x18 * index;
  if (!safe(technique, 0x18)) return 0;
  if (entry) *entry = index;
  if (entries) *entries = count;
  return technique;
}

// rn57f: a node that carries another technique than its material names, once for each material, up to 24 lines
// (with the flicker log on): both techniques' words and effect names, the object's words from +0x80 and its flags,
// and the pass's binding (LogPassBinding: which of the game's shaders draws it).
void LogOtherTechnique(uint8_t* base, uint32_t node, uint32_t object, uint32_t material, uint32_t color,
                       uint64_t frame) {
  static std::mutex mutex;
  static std::vector<uint32_t> seen;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 24 || std::find(seen.begin(), seen.end(), material) != seen.end()) return;
    seen.push_back(material);
  }
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  uint32_t index = 0, count = 0;
  const uint32_t own = MaterialTechnique(base, node, &index, &count);
  const uint32_t technique = g::ReadU32(base, node + 0x1C);
  if (!own || !Pointer(technique) || !safe(technique, 0x18) || !safe(object, 0xA0)) return;
  const uint32_t flags_at = g::ReadU32(base, object + 0x88);
  const uint32_t flags = Pointer(flags_at) && Readable(flags_at) ? g::ReadU32(base, flags_at) : 0;
  const std::string name = GameTexture(base, color).Name("-");
  const auto named = [](const std::string& effect) { return effect.empty() ? std::string("no effect text") : effect; };
  REXLOG_INFO("cod3: ngl side: rn57f frame {}: node {:08X} of object {:08X} (color map {}, material {:08X}) carries "
              "technique {:08X} ({}: {}) where its material names {:08X} ({}: {}), entry {} of {} in its state "
              "{:08X}; the object's +0x80: {}; its flags at {:08X}: {:08X}",
              frame, node, object, name, material, technique, named(TechniqueEffect(base, technique)),
              Words(base, technique, 6), own, named(TechniqueEffect(base, own)), Words(base, own, 6), index, count,
              g::ReadU32(base, node + 0x18), Words(base, object + 0x80, 8), flags_at, flags);
  LogPassBinding(base, node, "rn57f other technique");
}

// [acct2-bro] 2026-11-12 rn57g (with the flicker log on): a draw taken for a lantern's flame or glass (rn41q:
// unlit, with the effect tint), said once for each material, up to 16; and such a material's draw NOT taken
// that way on another frame, once each too: the node's technique and the one the material names (their words
// and effect names, and the raw values MaterialTechnique reads), the material's and the state's words, the
// object's flags, and what the draw holds. The pass's binding follows (LogPassBinding).
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
void LogUnlitEffect(uint8_t* base, uint32_t node, uint32_t object, uint32_t material, uint32_t color,
                    const ngl_vk_mesh_draw& d, uint64_t frame, uint32_t look) {
  static std::mutex mutex;
  static std::unordered_map<uint32_t, int> said;  // by material: 1 said as taken, 2 said as not taken
  const bool taken = d.shading == NGL_VK_SHADE_UNLIT && (d.tint & NGL_VK_TINT_EFFECT) != 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const auto found = said.find(material);
    const int bit = taken ? 1 : 2;
    if (found == said.end() ? (!taken || said.size() >= 16) : (found->second & bit) != 0) return;
    said[material] |= bit;
  }
  auto safe = [](uint32_t a, uint32_t span) { return Readable(a) && Readable(a + span); };
  if (!GrassReadable(node) || !Pointer(material) || !safe(material, 0x30) || !safe(object, 0xA0)) return;
  const uint32_t technique = g::ReadU32(base, node + 0x1C), state = g::ReadU32(base, node + 0x18);
  if (!Pointer(technique) || !safe(technique, 0x18) || !Pointer(state) || !safe(state, 0x20)) return;
  uint32_t index = 0, count = 0;
  const uint32_t own = MaterialTechnique(base, node, &index, &count);
  const uint32_t flags_at = g::ReadU32(base, object + 0x88);
  const uint32_t flags = Pointer(flags_at) && Readable(flags_at) ? g::ReadU32(base, flags_at) : 0;
  const std::string name = GameTexture(base, color).Name("-");
  const auto named = [](const std::string& effect) { return effect.empty() ? std::string("no effect text") : effect; };
  REXLOG_INFO("cod3: ngl side: rn57g frame {}: node {:08X} of object {:08X} (color map {}, material {:08X}) {}: "
              "its technique {:08X} ({}: {}); its material names {:08X} ({}), entry {} of {}; the material: {}; "
              "its state {:08X}: {}; the object's flags at {:08X}: {:08X}; the draw: normal map {}, cube {}, "
              "lightmap {}, alpha {}, blend {}, shading {}, tint {:08X}, lit {}",
              frame, node, object, name, material, taken ? "TAKEN for a flame or glass" : "NOT taken this time",
              technique, named(TechniqueEffect(base, technique)), Words(base, technique, 6), own,
              own ? named(TechniqueEffect(base, own)) : std::string("not read"), index, count,
              Words(base, material, 12), state, Words(base, state, 8), flags_at, flags,
              static_cast<unsigned>(d.normal_map), static_cast<unsigned>(d.env_texture),
              static_cast<unsigned>(d.lightmap), static_cast<unsigned>(d.alpha), static_cast<unsigned>(d.blend),
              static_cast<unsigned>(d.shading), static_cast<unsigned>(d.tint), static_cast<unsigned>(d.lit));
  LogPassBinding(base, node, taken ? "rn57g taken" : "rn57g not taken");
  // rn57h: the material's sampler list as it reads on this frame (MaterialSamplers' entries), and the object's
  // texture frame (FrameFor, which picks a look from a set)
  const TextureList textures(base, material);
  std::string entries;
  for (const TextureSlot& slot : textures) {
    const uint32_t texture = slot.texture;
    char item[224];
    std::snprintf(item, sizeof item, "%s%u: <%s> kinds %04X texture %08X (%s)", slot.number ? "; " : "", slot.number,
                  SamplerParameter(base, slot.parameter).TextureName().c_str(), static_cast<unsigned>(slot.kinds),
                  texture, slot.holds_texture ? "a texture" : "NOT a texture");
    entries += item;
    if (!Pointer(texture) || !Readable(texture) || !Readable(texture + 0x3C)) continue;
    const uint32_t d3d = DataU32(base, texture + kTextureDirect3D);
    entries += " words " + Words(base, texture, 10) + ", its Direct3D " +
               (Pointer(d3d) && Readable(d3d) && Readable(d3d + 0x3C) ? Words(base, d3d, 14) : std::string("not read"));
  }
  REXLOG_INFO("cod3: ngl side: rn57h frame {}: material {:08X} ({}), the object's texture frame {}, sampler list "
              "{:08X}: {}", frame, material, taken ? "TAKEN" : "NOT taken", look, textures.Address(),
              entries.empty() ? std::string("no entries read") : entries);
}
#endif

}  // namespace
}  // namespace cod3::ngl_side
