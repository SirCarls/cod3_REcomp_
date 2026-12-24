// ngl_side/10_list_send_and_strings.inc: part 10 of 33 of ngl_side.cpp, 727 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
namespace trace2 {

#if defined(COD3_MP)
// cod3mp's twins (dev/waw-decomp/cod3/mp/globals_sp_to_mp.tsv, its votes in brackets; pose_blend.cpp's round K)
constexpr uint32_t kInstanceBuckets = 0x82BCC834;  // (7 of 8) the static instances' buckets, [+4 i] for i 1..99
constexpr uint32_t kFrameCounter = 0x82A8C1A0;     // (12 of 12) 0x82130E10's counter: bit 0 the frame's parity
constexpr uint32_t kAnimatedList = 0x82C2A864;     // pose_blend.cpp: +0 the handles, +8 how many
constexpr uint32_t kEntityHandles = 0x82BD1DC0 + 512;
constexpr uint32_t kEntModel = 0x1EC;
constexpr uint32_t kModelClass = 0xB4;             // +0xB4, +0xB8, +0xBC: the detail classes (pose_blend.cpp)
constexpr uint32_t kModelArmed = 0xC0;             // one bit per local view: drawn since the update (pose_blend.cpp)
constexpr bool kHasStamp = false;                  // cod3mp's model has no +0xAC stamp, nor the update counter
constexpr uint32_t kModelStamp = 0, kAnimUpdateCounter = 0;
constexpr uint32_t kRefdefDetail = 0;              // tr.refdef +0x13C: no cod3mp twin listed (read as not known)
constexpr uint32_t kLodScaleDvar = 0x82BA333C;     // limits' r_lodscale (2 of 2)
constexpr uint32_t kListStart = 0x82A8C140, kListCursor = 0x82A8C144, kListSize = 0x82A8C148;  // list_memory.cpp's
#else
constexpr uint32_t kInstanceBuckets = 0x82A2AB78;  // 0x8245C0B0: bucket [+4 i], i 1..99 (DESIGN.md 4c)
constexpr uint32_t kFrameCounter = 0x8290F28C;     // 0x82130E10 returns it; 0x8245C0B0 takes its bit 0
constexpr uint32_t kAnimatedList = 0x82A50E24;     // pose_blend.cpp: +0 the handles, +8 how many
constexpr uint32_t kEntityHandles = 0x82A2DAD0 + 512;
constexpr uint32_t kEntModel = 0x1FC;
constexpr uint32_t kModelClass = 0xB8;             // +0xB8 distance class, +0xBC, +0xC0 (0x8241D8A0's choice)
constexpr uint32_t kModelArmed = 0xC4;             // bit 0: not drawn since the last update (0x82421AA8)
constexpr bool kHasStamp = true;
constexpr uint32_t kModelStamp = 0xAC;             // the update that animated it last
constexpr uint32_t kAnimUpdateCounter = 0x82A2ABC0;  // the animation's update counter (ride_bones.cpp)
constexpr uint32_t kRefdefDetail = 0x82AAD8DC;     // tr.refdef 0x82AAD7A0 +0x13C: RE_RenderScene's detail scale
constexpr uint32_t kLodScaleDvar = 0x82A11B5C;     // r_lodscale's cvar_t* (limits' kLodScaleDvar)
constexpr uint32_t kListStart = 0x8290E9B8, kListCursor = 0x8290E9BC, kListSize = 0x8290E9C0;  // list_memory.cpp's
#endif
// A bucket: +0x20 how many entries, +0x24 the entries (16 bytes; +4 the first group). A group: +0 its base mesh
// (0x820D27E0 hands it to 0x8214CD00), +0xC how many records, +0x18 the records, +0x34 the next group. A record:
// 0x90 bytes, a 4x4 matrix first (0x8214CD00 copies it: its place at +0x30), +0x80 the skip word (0x820D27E0 draws
// only records whose word is 0; 0x8245C0B0 clears a word holding the frame's parity bit).
constexpr uint32_t kBucketCount = 0x20, kBucketEntries = 0x24, kEntryBytes = 16, kEntryGroup = 4;
constexpr uint32_t kGroupMesh = 0x00, kGroupRecordCount = 0x0C, kGroupRecords = 0x18, kGroupNext = 0x34;
constexpr uint32_t kRecordBytes = 0x90, kRecordPlace = 0x30, kRecordSkip = 0x80;
constexpr uint32_t kModelBones = 0x70, kBoneRecords = 0x30;  // pose_blend.cpp: the model's bones, their records
constexpr size_t kMaxHiddenPlaces = 8192;  // hidden records' places kept a frame (enough for a level's)
constexpr uint32_t kMaxRecords = 1u << 18;  // records walked a frame at most (a bad pointer can't run on)

// Caps hit (DESIGN.md A): counted where they cut, summed until the next summary (any thread)
std::atomic<uint64_t> g_node_cap_hits{0}, g_scene_cap_hits{0};

uint32_t U32(uint8_t* base, uint32_t a) { return a && ReadableHere(a) ? g::ReadU32(base, a) : 0; }
float F32(uint8_t* base, uint32_t a) { return a && ReadableHere(a) ? g::ReadF32(base, a) : 0.0f; }

// One list send's readings, by the frame the list is drawn as
struct TakeTime {
  uint64_t frame = ~uint64_t{0};
  uint32_t loads = 0;                       // g_native_level_loads then
  uint32_t arena_used = 0, arena_size = 0;  // the frame arena (the render list memory) used, its size
  uint32_t records = 0, hidden = 0;         // static instance records walked, of them with a skip word
  uint32_t other_parity = 0;                // of those, holding the other parity's bit only (drawn next frame)
  uint32_t changed = 0;                     // records hidden this frame and not the last, or the other way
  std::vector<float> hidden_places;         // x y z of each hidden record (kMaxHiddenPlaces at most)
};
constexpr size_t kTakeRing = 8;
std::mutex g_take_mutex;  // guards everything below it (the game's thread writes, the drawing thread reads)
std::array<TakeTime, kTakeRing> g_take;
std::vector<uint32_t> g_new_bases;                       // base meshes the walk found, for the drawing side
std::unordered_map<uint32_t, uint32_t> g_bones_to_model;  // an NGL object's bones (+0xA8) -> its animated model
float g_lodscale = std::numeric_limits<float>::quiet_NaN();       // r_lodscale's value
float g_refdef_detail = std::numeric_limits<float>::quiet_NaN();  // tr.refdef +0x13C (campaign)
double g_detail_setting = 0.0;                                    // cod3_model_detail_distance

// The frame's readings (a copy), or false when that frame's list send wasn't read
bool TakeOf(uint64_t frame, TakeTime* out) {
  std::lock_guard<std::mutex> lock(g_take_mutex);
  const TakeTime& t = g_take[frame % kTakeRing];
  if (t.frame != frame) return false;
  *out = t;
  return true;
}

void AtListSend(uint8_t* base, uint64_t frame) {
  if (!On()) return;
  static uint32_t loads_seen = ~0u;
  static std::unordered_set<uint32_t> bases_seen, hidden_before;
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (loads != loads_seen) {  // a new level: its meshes and records are new
    loads_seen = loads;
    bases_seen.clear();
    hidden_before.clear();
  }
  TakeTime t;
  t.frame = frame;
  t.loads = loads;
  // A: the frame arena at take time (no end check in the game: used past the size is an overrun, not a cut)
  const uint32_t start = U32(base, kListStart), cursor = U32(base, kListCursor);
  t.arena_size = U32(base, kListSize);
  if (start && cursor >= start && cursor - start < (64u << 20)) t.arena_used = cursor - start;
  // D: the static instances' skip words, and their groups' base meshes (for the LOD tables, C)
  const uint32_t parity = U32(base, kFrameCounter) & 1u;
  std::unordered_set<uint32_t> hidden_now;
  std::vector<uint32_t> new_bases;
  for (uint32_t i = 1; i <= 99 && t.records < kMaxRecords; ++i) {
    const uint32_t bucket = U32(base, kInstanceBuckets + 4 * i);
    const uint32_t count = U32(base, bucket + kBucketCount), entries = U32(base, bucket + kBucketEntries);
    if (!bucket || !entries || count > 4096) continue;
    for (uint32_t e = 0; e < count && t.records < kMaxRecords; ++e) {
      uint32_t group = U32(base, entries + kEntryBytes * e + kEntryGroup);
      for (int chain = 0; group && chain < 4096 && t.records < kMaxRecords; ++chain) {
        const uint32_t mesh = U32(base, group + kGroupMesh);
        if (mesh && bases_seen.insert(mesh).second) new_bases.push_back(mesh);
        const uint32_t n = U32(base, group + kGroupRecordCount), records = U32(base, group + kGroupRecords);
        for (uint32_t r = 0; records && n <= 65536 && r < n && t.records < kMaxRecords; ++r) {
          const uint32_t record = records + kRecordBytes * r;
          ++t.records;
          const uint32_t word = U32(base, record + kRecordSkip);
          if (!word) continue;
          ++t.hidden;
          if (!((word >> parity) & 1u) && ((word >> (parity ^ 1u)) & 1u)) ++t.other_parity;
          hidden_now.insert(record);
          if (t.hidden_places.size() < 3 * kMaxHiddenPlaces) {
            for (uint32_t c = 0; c < 3; ++c) t.hidden_places.push_back(F32(base, record + kRecordPlace + 4 * c));
          }
        }
        group = U32(base, group + kGroupNext);
      }
    }
  }
  for (uint32_t record : hidden_now) t.changed += hidden_before.count(record) ? 0 : 1;
  for (uint32_t record : hidden_before) t.changed += hidden_now.count(record) ? 0 : 1;
  hidden_before = std::move(hidden_now);
  // E: the animated models (pose_blend.cpp's walk of the animated list), by where their bone matrices are, so a
  // skinned NGL object (+0xA8 its bones' 4x4s) finds its model: the records start 0x30 into the model's bones
  std::unordered_map<uint32_t, uint32_t> soldiers;
  const uint32_t handles = U32(base, kAnimatedList);
  const uint32_t listed = std::min<uint32_t>(U32(base, kAnimatedList + 8), 4096);
  for (uint32_t i = 0; handles && i < listed; ++i) {
    const uint32_t h = U32(base, handles + 4 * i), index = h & 0x3FFF;
    if (index >= 4096) continue;
    const uint32_t slot = kEntityHandles + 8 * index;
    if (U32(base, slot + 4) != (h >> 14)) continue;
    const uint32_t model = U32(base, U32(base, slot) + kEntModel);
    const uint32_t bones = U32(base, model + kModelBones);
    if (!model || !bones) continue;
    soldiers[bones + kBoneRecords] = model;
    soldiers[bones] = model;
  }
  // 3e: the model detail values. No reader of the detail scale (refdef +0x13C) was found on paper (DESIGN.md 3e), so
  // there is nothing to hook: the values are logged as they change and the LOD picks are counted on the drawing side
  const float lodscale_dvar_value = [&] {
    const uint32_t dvar = U32(base, kLodScaleDvar);
    return dvar ? F32(base, dvar + 0x1C) : std::numeric_limits<float>::quiet_NaN();
  }();
  const float refdef_detail = kRefdefDetail ? F32(base, kRefdefDetail) : std::numeric_limits<float>::quiet_NaN();
  const double setting = REXCVAR_GET(cod3_model_detail_distance);
  static int detail_lines = 0;
  {
    std::lock_guard<std::mutex> lock(g_take_mutex);
    const auto differs = [](float a, float b) { return !(a == b) && !(std::isnan(a) && std::isnan(b)); };
    if ((differs(lodscale_dvar_value, g_lodscale) || differs(refdef_detail, g_refdef_detail) ||
         setting != g_detail_setting) && detail_lines < 64) {
      ++detail_lines;
      REXLOG_INFO("cod3: ngl side: tr2 detail at frame {}: r_lodscale {:.3f}, the refdef's detail scale (+0x13C) {:.3f}"
                  "{}, cod3_model_detail_distance {:.2f}; no reader of the detail scale was found on paper (DESIGN.md "
                  "3e): the summary's LOD picks by index show whether it changes anything", frame,
                  lodscale_dvar_value, refdef_detail, kRefdefDetail ? "" : " (not known in cod3mp)", setting);
    }
    g_lodscale = lodscale_dvar_value;
    g_refdef_detail = refdef_detail;
    g_detail_setting = setting;
    g_take[frame % kTakeRing] = std::move(t);
    g_new_bases.insert(g_new_bases.end(), new_bases.begin(), new_bases.end());
    g_bones_to_model = std::move(soldiers);
  }
}
}  // namespace trace2

// One list's nodes in the order they came (the list is pushed at its head).
std::vector<uint32_t> ListNodes(uint8_t* base, uint32_t head) {
  std::vector<uint32_t> nodes;
  const uint32_t end = g::ReadU32(base, kListEndPointer);
  for (uint32_t n = head; Pointer(n) && n != end && nodes.size() < kMaxNodes; n = g::ReadU32(base, n + kNodeNext)) {
    nodes.push_back(n);
  }
  // [rexglue-native thread2] 2026-12-01 tr2: a list cut at kMaxNodes (counted for the summary only)
  if (nodes.size() >= kMaxNodes && trace2::On()) trace2::g_node_cap_hits.fetch_add(1, std::memory_order_relaxed);
  std::reverse(nodes.begin(), nodes.end());
  return nodes;
}

Quad ReadQuad(uint8_t* base, uint32_t quad) {
  Quad q;
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t vertex = quad + i * kQuadVertexBytes;
    q.x[i] = g::ReadF32(base, vertex);
    q.y[i] = g::ReadF32(base, vertex + 4);
    q.u[i] = g::ReadF32(base, vertex + 8);
    q.v[i] = g::ReadF32(base, vertex + 12);
    q.color[i] = g::ReadU32(base, vertex + 16);
  }
  q.texture = g::ReadU32(base, quad + kQuadTexture);
  for (uint32_t k = 0; k < 4; ++k) q.extra[k] = g::ReadU32(base, quad + 0x50 + 4 * k);
  return q;
}

float SaneScale(float scale) { return scale > 0.0f && scale < 100.0f ? scale : 1.0f; }

// A control code's number, as nglBuildTextGlyphs reads it: one byte, the number, one byte.
double CodeNumber(const std::string& s, size_t& i, bool hex) {
  if (i < s.size()) ++i;
  const char* begin = s.c_str() + i;
  char* end = nullptr;
  const double value = hex ? static_cast<double>(std::strtoul(begin, &end, 16)) : std::strtod(begin, &end);
  i += static_cast<size_t>(end - begin);
  if (i < s.size()) ++i;
  return value;
}

// A string node's glyphs as quads, laid out the way nglBuildTextGlyphs does (bro/src/ngl/ngl_font.c, lay_out): byte 1
// starts a color (hex RRGGBBAA), 2 a scale, 3 an x and a y scale; a tab is four spaces, a new line goes down the cell
// height times the line's largest y scale, back to the start.
void TakeString(uint8_t* base, uint32_t scene, uint32_t node, std::vector<Quad>& out, Census& census) {
  Text t;
  t.node = node;
  t.font = g::ReadU32(base, node + kStringFont);
  t.color = g::ReadU32(base, node + kStringColor);
  t.x = g::ReadF32(base, node + kStringX);
  t.y = g::ReadF32(base, node + kStringY);
  t.scale_x = g::ReadF32(base, node + kStringScaleX);
  t.scale_y = g::ReadF32(base, node + kStringScaleY);
  t.glyphs = 0;
  const uint32_t text = g::ReadU32(base, node + kStringText);
  if (text >= 0x10000) {
    const char* p = reinterpret_cast<const char*>(g::At(base, text));  // [rexglue-native/win-port] g::At
    t.text.assign(p, strnlen(p, kMaxText));
  }
  const uint32_t font = t.font;
  const uint32_t glyphs = Pointer(font) ? g::ReadU32(base, font + kFontGlyphs) : 0;
  const int32_t first = Pointer(font) ? static_cast<int32_t>(g::ReadU32(base, font + kFontFirst)) : 0;
  const int32_t count = Pointer(font) ? static_cast<int32_t>(g::ReadU32(base, font + kFontCount)) : 0;
  if (!Pointer(glyphs) || count <= 0 || count > 0x10000) {
    census.texts.push_back(t);
    return;
  }
  const uint32_t texture = g::ReadU32(base, font + kFontTexture);
  const float cell = static_cast<float>(static_cast<int32_t>(g::ReadU32(base, font + kFontCellHeight)));
  const float texture_width = Pointer(texture) ? static_cast<float>(g::ReadU32(base, texture + kTextureWidth)) : 0.0f;
  const float texture_height = Pointer(texture) ? static_cast<float>(g::ReadU32(base, texture + kTextureHeight)) : 0.0f;
  // a glyph: x, y, width, height, x offset, y offset, advance; -1 when the font has none for c
  auto glyph = [&](unsigned char c, int32_t m[7]) -> int32_t {
    const int32_t index = static_cast<int32_t>(c) - first;
    if (index < 0 || index >= count) return -1;
    for (uint32_t k = 0; k < 7; ++k) {
      m[k] = static_cast<int32_t>(g::ReadU32(base, glyphs + static_cast<uint32_t>(index) * kGlyphBytes + 4 * k));
    }
    return index;
  };
  int32_t space[7] = {};
  // rn47b: a space's width as measured in the game's picture (cod3_debug_ngl_side_text_space; a tab is left at four
  // of the glyph's advances: none has been seen in the game's text to measure)
  const float glyph_space = glyph(' ', space) >= 0 ? static_cast<float>(space[6]) : 0.0f;
  const float space_advance = glyph_space;
  const float space_width =
      REXCVAR_GET(cod3_debug_ngl_side_text_space) && glyph_space >= 1.0f ? 2.0f * glyph_space - 1.0f : glyph_space;
  float scale_x = SaneScale(t.scale_x), scale_y = SaneScale(t.scale_y);
  float x = t.x, y = t.y, line_scale = scale_y;
  uint32_t color = t.color;
  const std::string& s = t.text;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i++]);
    switch (c) {
      case 1: {
        const uint32_t rgba = static_cast<uint32_t>(CodeNumber(s, i, true));
        color = rgba << 24 | rgba >> 8;
        break;
      }
      case 2:
        scale_x = scale_y = SaneScale(static_cast<float>(CodeNumber(s, i, false)));
        line_scale = std::max(line_scale, scale_y);
        break;
      case 3:
        scale_x = SaneScale(static_cast<float>(CodeNumber(s, i, false)));
        --i;  // the two numbers share the byte between them
        scale_y = SaneScale(static_cast<float>(CodeNumber(s, i, false)));
        line_scale = std::max(line_scale, scale_y);
        break;
      case '\t':
        x += space_advance * scale_x * 4.0f;
        break;
      case '\n':
        y += cell * line_scale;
        x = t.x;
        line_scale = scale_y;
        break;
      case ' ':
        x += space_width * scale_x;
        break;
      default: {
        int32_t m[7];
        const int32_t index = glyph(c, m);
        if (index < 0) break;
        if (m[2] > 0 && m[3] > 0) {
          float u0, v0, u1, v1;
          if (texture_width > 0.0f && texture_height > 0.0f) {
            u0 = static_cast<float>(m[0]) / texture_width;
            v0 = static_cast<float>(m[1]) / texture_height;
            u1 = u0 + static_cast<float>(m[2]) / texture_width;
            v1 = v0 + static_cast<float>(m[3]) / texture_height;
          } else {
            u0 = v0 = u1 = v1 = 0.0f;
          }
          const float left = static_cast<float>(m[4]) * scale_x + x, top = static_cast<float>(m[5]) * scale_y + y;
          const float right = static_cast<float>(m[2]) * scale_x + left;
          const float bottom = static_cast<float>(m[3]) * scale_y + top;
          Quad q;
          const float xs[4] = {left, right, left, right}, ys[4] = {top, top, bottom, bottom};
          const float us[4] = {u0, u1, u0, u1}, vs[4] = {v0, v0, v1, v1};
          for (int k = 0; k < 4; ++k) {
            q.x[k] = xs[k];
            q.y[k] = ys[k];
            q.u[k] = us[k];
            q.v[k] = vs[k];
            q.color[k] = color;
          }
          q.texture = texture;
          q.scene = scene;
          out.push_back(q);
          t.glyphs++;
          census.glyphs++;
        }
        x += static_cast<float>(m[6]) * scale_x;
        break;
      }
    }
  }
  census.texts.push_back(t);
}

// [rexglue-native thread2 helper impactmark] 2026-12-07: whether a node is cdDynamicDecal's (an impact-mark
// bucket's mesh of this frame), with the switch on or off: the im1 line counts them either way
bool ImpactNode(uint8_t* base, uint32_t vtable) {
  return Pointer(vtable) && Readable(vtable) && g::ReadU32(base, vtable + kVtableRender) == kImpactDraw;
}

// side90: which old material class a node's Render is, if any.
int OldClassOf(uint8_t* base, uint32_t vtable) {
  if (!Pointer(vtable) || !Readable(vtable)) return kNotOld;
  const uint32_t render = g::ReadU32(base, vtable + kVtableRender);
  if (render == kDecalDraw) return REXCVAR_GET(cod3_native_decals) ? kOldDecal : kNotOld;  // rn48e
  if (render == kImpactDraw) return REXCVAR_GET(cod3_native_impact_marks) ? kOldImpact : kNotOld;  // impactmark
  if (render == kGunDraw || render == kGunSightDraw) return kOldGun;  // turretmg
  if (render == kUvAnimDraw) return REXCVAR_GET(cod3_native_uv_anim) ? kOldUvAnim : kNotOld;        // oldclasses
  if (render == kPropellerDraw) return REXCVAR_GET(cod3_native_propellers) ? kOldPropeller : kNotOld;  // oldclasses
  if (render == kPrelitDraw) return REXCVAR_GET(cod3_native_prelit) ? kOldPrelit : kNotOld;  // oldclasses batch 2
  if (render == kBackgroundDraw) return REXCVAR_GET(cod3_native_backgrounds) ? kOldBackground : kNotOld;  // (b2)
  if (render == kWorldBlendDraw) return REXCVAR_GET(cod3_native_world_blend) ? kOldWorldBlend : kNotOld;  // (b4)
  if (render == kWheelMarkDraw) return REXCVAR_GET(cod3_native_wheel_marks) ? kOldWheelMark : kNotOld;  // (b5)
  if (render == kWaterDraw) return REXCVAR_GET(cod3_native_water) ? kOldWater : kNotOld;  // (b7)
  if (render == kSimpleAlphaDraw) return REXCVAR_GET(cod3_native_simple_alpha) ? kOldSimpleAlpha : kNotOld;  // (b9)
  if (render == kAirplaneMetalDraw) {
    return REXCVAR_GET(cod3_native_airplane_metal) ? kOldAirplaneMetal : kNotOld;  // (b9)
  }
  if (render == kFlagDraw) return REXCVAR_GET(cod3_native_flags) ? kOldFlag : kNotOld;  // (b12)
  if (render == kPlainMeshDraw) return REXCVAR_GET(cod3_native_plain_meshes) ? kOldPlainMesh : kNotOld;
  return render == kSimpleDraw ? kOldSimple : render == kWorldDraw ? kOldWorld : kNotOld;
}

// [rexglue-native thread2 helper turretmg] 2026-12-07 (debug, cod3_debug_ngl_side_kinds): a node kind TakeList takes
// into no native list (not a quad, string, generic, tree or grass node, nor an old class drawn here) is named once
// a run: its vtable, its Render (the vtable's third word; ngl_census.cpp's kDraws gives the class of an old class's
// Render) and the scene and list it came from, so no kind the game draws is left out without a word again.
void NoteUntakenKind(uint8_t* base, uint32_t vtable, uint32_t scene, int list) {
  if (!REXCVAR_GET(cod3_debug_ngl_side_kinds)) return;
  static std::mutex mutex;
  static std::unordered_set<uint32_t> named;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (named.size() >= 64 || !named.insert(vtable).second) return;
  }
  const uint32_t render = Pointer(vtable) && Readable(vtable) ? g::ReadU32(base, vtable + kVtableRender) : 0;
  REXLOG_INFO("cod3: ngl side: kinds: node kind {:08X} (Render {:08X}) is taken into no native list by TakeList (first "
              "seen in scene {:08X}, list {}; drawn natively only if another path reads it)", vtable, render, scene, list);
}

void TakeList(uint8_t* base, uint32_t scene, uint32_t head, bool blended, std::vector<Quad>& out, Census& census,
              int list = -1, uint32_t host_head = 0) {
  std::vector<uint32_t> nodes = ListNodes(base, head);
  // [thread2 widescreen] 2026-12-07: the world pass's host nodes of the same list (made after the game's in its frame,
  // so after them in the list's order; the blended sort below orders both by key)
  if (host_head) {
    const std::vector<uint32_t> host = ListNodes(base, host_head);
    nodes.insert(nodes.end(), host.begin(), host.end());
  }
  if (blended) {
    // [rexglue-native] 2026-11-11 rn47r: the game's own order. Its sort of this list (0x8212F990: the list copied
    // into an array of node and key, sorted, linked again in the array's order) compares two nodes by key, the
    // larger first, and nodes with one key by address, the lower first (0x8212E508: a.key > b.key, or the keys equal
    // and a < b). A frame's nodes are handed out upward, so among equal keys the one made first is drawn first.
    // The list itself holds the newest first, and until now equal keys kept that order, the wrong way round: in a
    // concussion the screen's echo, made last in its scene with every key 0, was drawn before the hurt red, the
    // grenade arrow and the crosshair instead of over them (rn47q's list: lvl an, The Mace frames 1799 and 1800).
    // (A key that is not a number counts as the farthest, so the order stays one std::sort can keep.)
    const auto key = [base](uint32_t n) {
      const float k = g::ReadF32(base, n + kNodeKey);
      return std::isnan(k) ? std::numeric_limits<float>::infinity() : k;
    };
    std::sort(nodes.begin(), nodes.end(), [&key](uint32_t a, uint32_t b) {
      const float ka = key(a), kb = key(b);
      return ka > kb || (ka == kb && a < b);
    });
  }
  for (const uint32_t n : nodes) {
    const uint32_t vtable = g::ReadU32(base, n);
    if (vtable == kQuadNode) {
      out.push_back(ReadQuad(base, n + kNodePayload));
      out.back().scene = scene;
      out.back().key = g::ReadF32(base, n + kNodeKey);  // rn47q
      out.back().list = list;
      census.quads++;
    } else if (vtable == kStringNode) {
      census.strings++;
      TakeString(base, scene, n, out, census);
    } else {
      census.other_nodes++;
      census.others[vtable]++;
      ShowNode(base, scene, n, vtable);
      if (vtable == kGenericNode) {
        census.solids.push_back({scene, n});
        ShowSurface(base, n);
      } else if (const int old = OldClassOf(base, vtable)) {
        census.solids.push_back({scene, n, old});
        census.old_nodes++;
        if (old == kOldImpact) census.impact_nodes++;  // impactmark
      } else if (vtable == kTreeNode) {
        census.trees.push_back({scene, n});
        ShowTree(base, n);
      } else if (kGrassNode && vtable == kGrassNode) {
        census.grass.push_back({scene, n});
        ShowGrass(base, n);
      } else {
        if (ImpactNode(base, vtable)) census.impact_nodes++;  // impactmark (the switch off)
        NoteUntakenKind(base, vtable, scene, list);  // turretmg
      }
    }
  }
}

void TakeScene(uint8_t* base, uint32_t scene, int depth, std::vector<Quad>& out, Census& census) {
  if (!Pointer(scene)) return;
  if (depth > 16 || census.scenes >= static_cast<int>(kMaxScenes)) {
    // [rexglue-native thread2] 2026-12-01 tr2: a scene left out at kMaxScenes or depth 16 (counted for the summary)
    if (trace2::On()) trace2::g_scene_cap_hits.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  census.scenes++;
  // [rexglue-native-render] 2026-11-11 rn48k: a scene with neither target is not drawn by the game, nor its children
  if (REXCVAR_GET(cod3_debug_ngl_side_scene_targets) && Readable(scene + kSceneDepthTarget + 4) &&
      !g::ReadU32(base, scene + kSceneColorTarget) && !g::ReadU32(base, scene + kSceneDepthTarget)) {
    census.untargeted_scenes++;
    static std::atomic<int> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
      REXLOG_INFO("cod3: ngl side: rn48k scene {:08X} has no color or depth target: left out with its children (its "
                  "opaque list {:08X}, blended list {:08X}, first child {:08X}), as the game's scene render does",
                  scene, g::ReadU32(base, scene + kSceneOpaque), g::ReadU32(base, scene + kSceneBlended),
                  g::ReadU32(base, scene + kSceneFirstChild));
    }
    return;
  }
  for (uint32_t child = g::ReadU32(base, scene + kSceneFirstChild), n = 0; Pointer(child) && n < kMaxScenes;
       child = g::ReadU32(base, child + kSceneNextSibling), ++n) {
    TakeScene(base, child, depth + 1, out, census);
  }
  const uint32_t target = g::ReadU32(base, scene + kSceneColorTarget);
  if (Pointer(target) && !(g::ReadU32(base, target + kTargetFlags) & kTargetVirtualScreen)) {
    census.offscreen_scenes++;
    return;
  }
  census.scene_order[scene] = static_cast<int>(census.scene_order.size());
  const size_t solids_before = census.solids.size();
  const cod3::worldpass::HostLists host = cod3::worldpass::TakeHostLists(scene);  // [thread2 widescreen] (off: none)
  TakeList(base, scene, g::ReadU32(base, scene + kSceneOpaque), false, out, census, 0, host.opaque);
  const size_t opaque_end = census.solids.size();  // impactmark: where this scene's marks go (below)
  // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 6: cdWheelMark (and cdDecal) where the game draws
  // them in this list. The game sorts the opaque list (+0x334) before drawing it: 0x8212DE18 [cod3mp 0x82146E80] ->
  // 0x8212F8D8 [0x82148940] copies (node, node +0x08) pairs and sorts them by the key, smallest first, compared
  // unsigned (0x8212E430 [0x82147498]: subfc / subfe / clrlwi 31, i.e. a.key < b.key as unsigned words), then links
  // the list again in that order. Each class's AddNode stores its class object's +0x0C as the key; that word is a
  // small counter (0x82130D70: [0x8290F298]++, taken once per class at load by cdAepsShader's vfunc 1, 0x820C1B48).
  // Only cdWheelMark's AddNode (0x820D4EE8 [0x820E7090]) and cdDecal's (0x820DCD70 [0x820EEE08]) set bit 31
  // (`oris r11,r11,32768`), so in every scene's opaque list each of their nodes comes after every node of every other
  // class (the generic surfaces' 0x821055D0 stores -key of a negative key: below 2^31 too). Native draws both in
  // ngl_vk's blended part in this order, so they move, in place, to the end of this scene's opaque nodes, ordered by
  // that same key (an insertion sort: stable, no allocation): the world's dynamic-light passes and every other
  // blended draw from this list come before them, as in the game, and this scene's impact marks, decal list and
  // blended list after them (below), as in the game (0x8214F770: the opaque list, the late list, the decal list, the
  // blended list). Nodes with one key (one class) keep the list's order. What stays different is recorded in
  // OLDCLASSES.md (Batch 6, item 1): only a mark lying on a surface the game draws after it.
  if (REXCVAR_GET(cod3_native_wheel_marks)) {
    const auto late_kind = [](const Solid& solid) {
      return solid.old_class == kOldWheelMark || solid.old_class == kOldDecal;
    };
    const auto first = census.solids.begin() + static_cast<std::ptrdiff_t>(solids_before);
    auto tail = census.solids.begin() + static_cast<std::ptrdiff_t>(opaque_end);
    for (auto at = tail; at != first;) {  // from the end: each one found goes just before those already moved
      --at;
      if (!late_kind(*at)) continue;
      std::rotate(at, at + 1, tail);
      --tail;
    }
    const auto end = census.solids.begin() + static_cast<std::ptrdiff_t>(opaque_end);
    const auto key = [base](const Solid& solid) {
      return FieldEnd::IsReadable(solid.node + kNodeKey + 3) ? g::ReadU32(base, solid.node + kNodeKey) : 0xFFFFFFFFu;
    };
    for (auto at = tail; at != end; ++at) {  // insertion sort by the game's key, smallest first, stable
      for (auto back = at; back != tail && key(*(back - 1)) > key(*back); --back) std::iter_swap(back - 1, back);
    }
  }
  // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: in a scene with a cdWater node, this scene's
  // opaque nodes in the game's own order: the opaque list sorted by the key, smallest first, compared unsigned (batch
  // 6's note above: 0x8212DE18 -> 0x8212F8D8 -> 0x8212F698 / 0x8212E430), equal keys in the list's order. So the
  // blended draws native takes from this list (the water, the world's and WorldBlend's light passes, the wheel marks
  // and cdDecals, already last by their bit-31 keys) come in ngl_vk's blended part in the game's order, the water
  // among them by its key. The opaque draws (ngl_vk's opaque part) take the same order: the game's. Scenes without
  // water are not touched. The sort is (key, place) pairs in a reused buffer (no allocation once grown, n log n).
  // Still different, counted (Census::after_water_opaque): the opaque draws of nodes keyed after the water come
  // before it natively (ngl_vk draws every opaque draw first), so where one lies under the water it shows through.
  bool water_scene = false;  // oldclasses batch 11: this scene's late list is drawn after its water (below)
  if (REXCVAR_GET(cod3_native_water)) {
    const auto first = census.solids.begin() + static_cast<std::ptrdiff_t>(solids_before);
    const auto end = census.solids.begin() + static_cast<std::ptrdiff_t>(opaque_end);
    if (std::any_of(first, end, [](const Solid& solid) { return solid.old_class == kOldWater; })) {
      const auto key = [base](const Solid& solid) {
        return FieldEnd::IsReadable(solid.node + kNodeKey + 3) ? g::ReadU32(base, solid.node + kNodeKey) : 0xFFFFFFFFu;
      };
      thread_local std::vector<std::pair<uint32_t, uint32_t>> order;  // (key, place): equal keys keep their place
      thread_local std::vector<Solid> sorted;
      order.clear();
      sorted.clear();
      for (auto at = first; at != end; ++at) order.emplace_back(key(*at), static_cast<uint32_t>(at - first));
      std::sort(order.begin(), order.end());
      for (const auto& entry : order) sorted.push_back(*(first + entry.second));
      std::copy(sorted.begin(), sorted.end(), first);
      bool water_seen = false;
      for (auto at = first; at != end; ++at) {
        if (at->old_class == kOldWater) {
          water_seen = true;
        } else if (water_seen && at->old_class != kOldWheelMark && at->old_class != kOldDecal) {
          census.after_water_opaque++;
        }
        // oldclasses batch 11: each node's side of the first water node, for SolidDraws' tail (ngl_vk.h tail_draw)
        at->water_order = at->old_class == kOldWheelMark || at->old_class == kOldDecal ? 0 : water_seen ? 1 : -1;
      }
      water_scene = true;
    }
  }
  // [rexglue-native stlo 2026-11-16] the decal list (cod3_native_decal_list), its nodes marked: drawn in ngl_vk's blended part,
  // before the blended list's, as the game draws it before that list
  if (REXCVAR_GET(cod3_native_decal_list) && Readable(scene + kSceneDecalCount) &&
      (g::ReadU32(base, scene + kSceneDecalCount) != 0 || host.decals)) {  // [thread2 widescreen] or host decals
    const size_t decals_from = census.solids.size();
    TakeList(base, scene, g::ReadU32(base, scene + kSceneDecals), false, out, census, 3, host.decals);
    for (size_t i = decals_from; i < census.solids.size(); ++i) census.solids[i].decal = true;
    census.decal_solids += static_cast<int>(census.solids.size() - decals_from);
  }
  const size_t blended_from = census.solids.size();
  TakeList(base, scene, g::ReadU32(base, scene + kSceneBlended), true, out, census, 1, host.blended);
  for (size_t i = blended_from; i < census.solids.size(); ++i) census.solids[i].after_fog = true;  // p47fog
  // The third list: the far generic surfaces, and the grass. 0x82145088 (which makes every generic surface's node)
  // puts a surface there instead of in the opaque list when the camera is farther than 0x825A231C times its object's
  // size (object +0x8C, its sphere's radius, scene +0x30), and the scene's render (0x8214F770) draws it right after
  // the opaque list. Its surfaces are the near ones' kind (side41: the same surfaces, formats and materials, soldiers
  // among them), so they are drawn (side42: the distance filled in, no crumpled shape as in side39); trees would be
  // left out, but none came. The first few far surfaces are shown in full. The grass needs its own drawing.
  const size_t solids = census.solids.size(), trees = census.trees.size();
  TakeList(base, scene, g::ReadU32(base, scene + kSceneLate), true, out, census, 2, host.late);
  // oldclasses batch 11: 0x8214F770 draws the late list (+0x344) right after the opaque list, so after its water: its
  // far surfaces are nodes drawn after the water too (the impact marks, moved below, are blended: left as they are)
  if (water_scene) {
    for (size_t i = solids; i < census.solids.size(); ++i) {
      if (census.solids[i].old_class == kOldImpact) continue;
      census.solids[i].water_order = 1;
      census.after_water_opaque++;
    }
  }
  static int far_shown = 0;
  for (size_t i = solids; i < census.solids.size() && far_shown < kShownSurfaces; ++i) {
    REXLOG_INFO("cod3: ngl side: a far surface (third list), node {:08X}:", census.solids[i].node);
    ShowSurface(base, census.solids[i].node, far_shown);
  }
  census.far_solids += static_cast<int>(census.solids.size() - solids);
  census.far_trees += static_cast<int>(census.trees.size() - trees);
  // [rexglue-native thread2 helper impactmark] 2026-12-07: the impact marks where the game draws them. Its scene
  // render 0x8214F770 draws the late list (+0x344, where cdDynamicDecal's AddNode 0x820D68A0 puts the marks) right
  // after the opaque list, before the decal list (+0x34C) and the blended list (+0x338); this take reads the late list
  // last. So this scene's mark nodes move, in their order, to right after its opaque list's: in ngl_vk's blended part,
  // drawn in the order given, they come before this scene's decals and blended draws, as each view's scene draws them
  // (split screen: each view's own). Only the marks move (the far surfaces and their order stay as they were); in
  // place, no allocation.
  if (REXCVAR_GET(cod3_native_impact_marks)) {
    size_t to = opaque_end;
    for (size_t i = solids; i < census.solids.size(); ++i) {
      if (census.solids[i].old_class != kOldImpact) continue;
      std::rotate(census.solids.begin() + static_cast<std::ptrdiff_t>(to),
                  census.solids.begin() + static_cast<std::ptrdiff_t>(i),
                  census.solids.begin() + static_cast<std::ptrdiff_t>(i + 1));
      ++to;
    }
  }
  census.trees.resize(trees);
  if (!census.world_scene && census.solids.size() > solids_before) census.world_scene = scene;
}

// side176: how each scene drawn on the screen clears its target, in the order they are drawn
void LogClears(uint8_t* base, uint64_t frame, const Census& census) {
  std::vector<std::pair<int, uint32_t>> scenes;
  for (const auto& [scene, order] : census.scene_order) scenes.emplace_back(order, scene);
  std::sort(scenes.begin(), scenes.end());
  for (const auto& [order, scene] : scenes) {
    if (order >= 12 || !Readable(scene + kSceneClearColor + 12)) continue;
    REXLOG_INFO("cod3: ngl side: frame {}: scene {} ({:08X}{}) clears with flags {:08X}, depth {:.3f}, color ({:.3f} "
                "{:.3f} {:.3f} {:.3f}; words {:08X} {:08X})",
                frame, order, scene, scene == census.world_scene ? ", the world's" : "",
                g::ReadU32(base, scene + kSceneClearFlags), g::ReadF32(base, scene + kSceneClearDepth),
                g::ReadF32(base, scene + kSceneClearColor), g::ReadF32(base, scene + kSceneClearColor + 4),
                g::ReadF32(base, scene + kSceneClearColor + 8), g::ReadF32(base, scene + kSceneClearColor + 12),
                g::ReadU32(base, scene + kSceneClearColor), g::ReadU32(base, scene + kSceneClearColor + 4));
  }
}

// The NGL texture as the listing shows it: its size and the Direct3D texture's format, tiling and packing.
std::string TextureText(uint8_t* base, uint32_t texture) {
  if (!Pointer(texture)) return "none";
  const uint32_t d3d = g::ReadU32(base, texture + kTextureDirect3D);
  char text[160];
  if (!Pointer(d3d)) {
    std::snprintf(text, sizeof text, "%08X (no Direct3D texture)", texture);
    return text;
  }
  const uint32_t f0 = g::ReadU32(base, d3d + kFetchConstant), f1 = g::ReadU32(base, d3d + kFetchConstant + 4);
  const uint32_t f2 = g::ReadU32(base, d3d + kFetchConstant + 8), f3 = g::ReadU32(base, d3d + kFetchConstant + 12);
  const uint32_t f5 = g::ReadU32(base, d3d + kFetchConstant + 20);
  std::snprintf(text, sizeof text, "%08X %ux%u format %u endian %u%s%s swizzle %03X flags %X", texture,
                (f2 & 0x1FFF) + 1, ((f2 >> 13) & 0x1FFF) + 1, f1 & 0x3F, (f1 >> 6) & 3, (f0 >> 31) ? " tiled" : "",
                ((f5 >> 11) & 1) ? " packed" : "", (f3 >> 1) & 0xFFF, g::ReadU32(base, texture + kTextureFlags));
  return text;
}

// The first big dump's listing: each quad (where, its colors, its texture) and string (its text, font and place).
void List(uint8_t* base, uint64_t frame, const std::vector<Quad>& quads, const Census& census) {
  int listed = 0;
  for (const Quad& q : quads) {
    if (listed++ >= kListedQuads) break;
    const uint32_t target = Pointer(q.scene) ? g::ReadU32(base, q.scene + kSceneColorTarget) : 0;
    REXLOG_INFO("cod3: ngl side: frame {} quad {}: ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), uv ({:.3f}, {:.3f}) to "
                "({:.3f}, {:.3f}), colors {:08X} {:08X}, +50 {:08X} {:08X} {:08X} {:08X}, scene {:08X} target {:08X} "
                "flags {:X}, texture {}",
                frame, listed, q.x[0], q.y[0], q.x[3], q.y[3], q.u[0], q.v[0], q.u[3], q.v[3], q.color[0], q.color[3],
                q.extra[0], q.extra[1], q.extra[2], q.extra[3], q.scene, target,
                Pointer(target) ? g::ReadU32(base, target + kTargetFlags) : 0, TextureText(base, q.texture));
  }
  static std::unordered_set<uint32_t> fonts_shown;
  for (const Text& t : census.texts) {
    if (!Pointer(t.font) || !fonts_shown.insert(t.font).second) continue;
    for (uint32_t row = 0; row < 0x80; row += 0x20) {
      uint32_t w[8];
      for (uint32_t k = 0; k < 8; ++k) w[k] = g::ReadU32(base, t.font + row + 4 * k);
      REXLOG_INFO("cod3: ngl side: font {:08X} +{:02X}: {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}",
                  t.font, row, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    }
  }
  int shown = 0;
  for (const Text& t : census.texts) {
    if (shown++ >= 16) break;
    std::string printable;
    for (const char c : t.text) printable += (c >= 32 && c < 127) ? c : '?';
    REXLOG_INFO("cod3: ngl side: frame {} string \"{}\": font {:08X} (cell height {}, first {}, {} glyphs, texture "
                "{}), at ({:.1f}, {:.1f}), scale {:.2f} x {:.2f}, color {:08X}, {} glyphs drawn",
                frame, printable.substr(0, 60), t.font,
                Pointer(t.font) ? g::ReadU32(base, t.font + kFontCellHeight) : 0,
                Pointer(t.font) ? g::ReadU32(base, t.font + kFontFirst) : 0,
                Pointer(t.font) ? g::ReadU32(base, t.font + kFontCount) : 0,
                Pointer(t.font) ? TextureText(base, g::ReadU32(base, t.font + kFontTexture)) : std::string("none"), t.x,
                t.y, t.scale_x, t.scale_y, t.color, t.glyphs);
  }
}

// The other nodes' vtables, most first: "82012345 x120, ...".
// side178: with each kind's Render (the vtable's third word), to name the kinds the native side doesn't draw
std::string OthersText(uint8_t* base, const Census& census) {
  std::vector<std::pair<int, uint32_t>> sorted;
  for (const auto& [vtable, n] : census.others) sorted.emplace_back(n, vtable);
  std::sort(sorted.rbegin(), sorted.rend());
  std::string text;
  char item[64];
  for (size_t i = 0; i < sorted.size() && i < 8; ++i) {
    const uint32_t vtable = sorted[i].second;
    const uint32_t render = Pointer(vtable) && Readable(vtable) ? g::ReadU32(base, vtable + kVtableRender) : 0;
    std::snprintf(item, sizeof item, "%s%08X x%d (render %08X)", i ? ", " : "", vtable, sorted[i].first, render);
    text += item;
  }
  return text.empty() ? "none" : text;
}

// Helpers the native draws and the diagnostics share (also built without ngl_vk).
[[maybe_unused]] float VertexFloat(uint8_t* base, uint32_t at, uint32_t endian) {
  uint32_t word = GpuU32(base, at);  // as the GPU reads it with 8-in-32 swapping
  if (endian == 0) word = __builtin_bswap32(word);
  float f;
  std::memcpy(&f, &word, 4);
  return f;
}

// Diagnostics: count registers from first of a constant table (4 floats each), as one line.
std::string RegistersText(const float* c, int first, int count) {
  std::string text;
  char item[96];
  for (int r = first; r < first + count; ++r) {
    std::snprintf(item, sizeof item, " c%d=(%g %g %g %g)", r, c[4 * r], c[4 * r + 1], c[4 * r + 2], c[4 * r + 3]);
    text += item;
  }
  return text;
}

bool GrassReadable(uint32_t a, uint32_t line) {  // [rexglue-native-mem] 2026-11-11: ReadableHere, a refusal noted
  if (ReadableHere(a) || (!(a & 3) && a >= 0x40000000u && a < 0x80000000u)) return true;  // [rexglue-native-mem]
  NoteRefused(a, line, "GrassReadable");                                                  // [rexglue-native-mem]
  return false;                                                                           // [rexglue-native-mem]
}

// The grass's vertices where the game's own grass draw fetches them: vertex fetch constant 95's two words (the
// address, then the size and byte order), kept at each of the game's grass draws (OnDraw). The vertex buffer object
// in the manager (+0x04) is another buffer (224,000 bytes at 0x04EB3000; the drawn one is 84,000 at 0x04E9F000):
// side72 read the blades from it and they came out tens of units wide.
std::atomic<uint64_t> g_grass_fetch{0};

}  // namespace
}  // namespace cod3::ngl_side
