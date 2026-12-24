// ngl_side/08_sun_and_model_lights.inc: part 8 of 33 of ngl_side.cpp, 2352 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// [rexglue-native thread2] 2026-12-01 fix A phase A2 (fixa-a2/A2.md): the draw being built's own pass values, made
// at take time by the port of the game's per-pass fill (pass_values.cpp; takepass, below). Active only with
// cod3_ngl_model_light "game", inside a lit draw's scope in SolidDraws. Words: the three words at address as the
// game's fill leaves them for this draw (false: no draw in scope, or the port doesn't answer: read the block).
namespace takepass {
bool Active();
bool Words(uint8_t* base, uint32_t address, uint32_t* words, uint32_t count);
// [rexglue-native thread2] 2026-12-15 solids: Words for the value of a sun code (0x35, 0x37, 0x2A), without the fill
// when it can be told without it
bool SunWords(uint8_t* base, uint32_t code, uint32_t address, uint32_t* words);
}  // namespace takepass

bool StateSun(uint8_t* base, uint32_t state, Sun& sun) {
  if (!Pointer(state) || !Readable(state)) return false;
  bool placed = false, colored = false, refused = false;
  uint32_t parameter = g::ReadU32(base, state + kStateParameters);
  for (int k = 0; k < 24 && Pointer(parameter) && Readable(parameter); ++k) {
    const uint32_t code = g::ReadU32(base, parameter + kParameterCode);
    // [rexglue-native thread2] 2026-12-15 solids: only these three are used below; the others' values (a matrix, the
    // fog and so on) were each read through the fill for nothing
    if (code != kCodeLightPosition && code != kCodeLightColor && code != kCodeAmbient) {
      parameter = g::ReadU32(base, parameter + kParameterNext);
      continue;
    }
    const uint32_t value = g::ReadU32(base, parameter + kParameterValue);
    // fix A phase A2: the value as the game's fill writes it for this draw's own object (takepass), else as the
    // block holds it now (the last object's: what #14 and #15 held and kept)
    uint32_t w[3] = {};
    const bool readable = Pointer(value) && Readable(value) && Readable(value + 12);
    if (readable && !takepass::SunWords(base, code, value, w)) {
      for (uint32_t i = 0; i < 3; ++i) w[i] = g::ReadU32(base, value + 4 * i);
    }
    refused = refused || ((code == kCodeLightPosition || code == kCodeLightColor) && readable &&
                          w[0] == kUnwrittenFill);
    const bool unwritten = readable &&  // rn18
                           (w[0] == kUnwrittenFill || w[1] == kUnwrittenFill || w[2] == kUnwrittenFill);
    if (readable && !unwritten) {
      float v[3];
      std::memcpy(v, w, sizeof v);
      const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
      const bool color_ok = v[0] >= 0.0f && v[1] >= 0.0f && v[2] >= 0.0f && v[0] <= kSunColorMost &&
                            v[1] <= kSunColorMost && v[2] <= kSunColorMost;  // rn18 (false for a NaN too)
      if (code == kCodeLightPosition && !placed && std::isfinite(length) && length > kSunFarAway) {
        for (int i = 0; i < 3; ++i) sun.direction[i] = -v[i] / length;
        placed = true;
      } else if (code == kCodeLightColor && !colored && std::isfinite(length) && color_ok) {
        for (int i = 0; i < 3; ++i) sun.color[i] = v[i];
        colored = true;
      } else if (code == kCodeAmbient && std::isfinite(length)) {
        for (int i = 0; i < 3; ++i) sun.ambient[i] = v[i];
      }
    }
    parameter = g::ReadU32(base, parameter + kParameterNext);
  }
  sun.ok = placed && colored;
  static std::atomic<int> refused_shown{0};  // rn18
  if (refused && refused_shown.fetch_add(1, std::memory_order_relaxed) < 2) {
    REXLOG_INFO("cod3: ngl side: state {:08X}'s sun was never written (0xCDCDCDCD): no scene sun from it", state);
  }
  return sun.ok;
}

// [acct2-bro] 2026-11-13 rn85a: StateSun held against one-frame reads (cod3_debug_ngl_side_sun_hold). Per shader
// state: the sun its draws take, and a different one read lately. A different sun is taken on the state's next frame
// when that frame's first read gives it again; a frame whose first read gives the one in use forgets it. On the
// thread that builds the frame (the game's own, or the worker), one frame at a time, so the table needs no lock;
// ForgetEverything empties it at a new level.
struct HeldSun {
  Sun used;                 // the sun the state's draws take
  Sun pending;              // a different one read on pending_frame
  bool pending_ok = false;
  uint64_t pending_frame = 0;
  uint64_t frame = 0;       // the last frame the state was read on
};
std::unordered_map<uint32_t, HeldSun> g_held_suns;  // shader state -> its held sun
constexpr size_t kHeldSunsMost = 8192;               // more states than a level has: start again

bool SameSun(const Sun& a, const Sun& b) { return a.ok == b.ok && SunKey(a) == SunKey(b); }

// held: set when the sun read was not the one handed back (the one in use was)
bool HeldStateSun(uint8_t* base, uint32_t state, uint64_t frame, Sun& sun, bool* held) {
  *held = false;
  if (!StateSun(base, state, sun)) return false;
  if (!REXCVAR_GET(cod3_debug_ngl_side_sun_hold)) return true;
  if (g_held_suns.size() >= kHeldSunsMost && !g_held_suns.count(state)) g_held_suns.clear();
  HeldSun& h = g_held_suns[state];
  const bool first_read = h.frame != frame;  // this state's first read in this frame
  const uint64_t last_frame = h.frame;
  h.frame = frame;
  if (!h.used.ok) {  // the state's first sun: as read
    h.used = sun;
    return true;
  }
  if (SameSun(sun, h.used)) {
    if (first_read) h.pending_ok = false;  // the different one was one frame's
    return true;
  }
  if (first_read && h.pending_ok && h.pending_frame == last_frame && SameSun(sun, h.pending)) {
    h.used = sun;  // read again on the state's next frame: a real change
    h.pending_ok = false;
    return true;
  }
  if (!h.pending_ok || h.pending_frame != frame) {
    h.pending = sun;
    h.pending_ok = true;
    h.pending_frame = frame;
  }
  sun = h.used;
  *held = true;
  return true;
}

// side89: a surface's own lights. Like Big Red One's nglListAddMesh, a surface's render parameters (object +0x84) can
// hold a light set (the light-set parameter, its number at 0x8290F2B0; cod3mp 0x82A8C1C4): the soldiers' (0x82427D18
// passes theirs, made from the lighting where they stand) and the instanced props' (0x820D27E0, Big Red One's
// cdSimpleInstance_AddListToScene: nglCreateLightSet 0x82150A20, one directional light 0x82150A88, the ambient
// 0x8214FEC0). The game's lighting (0x82142360) walks that set, so a soldier in the trees' shade is dark, where the
// one sun lit every soldier alike. A set is 0x70 bytes: +0x00 eight light lists (one per light group, each ending at
// the set), +0x60 the ambient (red, green, blue, clamped to 0..1). A light: +4 x group the next in that group, +0x28
// its kind (1 directional), +0x2C its data: +0x00 the way it travels, +0x10 its color. Here the strongest directional
// light of any group is the draw's light and the others are added to the ambient at half, as for Big Red One
// (ngl_mesh.c read_lights). side99: the four strongest are the draw's lights, as the game's vertex shaders take four
// (only the ones after those go to the ambient at half).
#if defined(COD3_MP)
constexpr uint32_t kLightSetParameter = 0x82A8C1C4;  // mp/globals_sp_to_mp.tsv: 6 of 6 uses
#else
constexpr uint32_t kLightSetParameter = 0x8290F2B0;
#endif
constexpr uint32_t kLightSetAmbient = 0x60;
constexpr uint32_t kLightGroups = 8;
constexpr uint32_t kLightKind = 0x28;
constexpr uint32_t kLightData = 0x2C;
constexpr uint32_t kLightDirectional = 1;
constexpr uint32_t kMaxSetLights = 16;
// oldclasses batch 3: the 16-byte rows a light's data has, by its kind, as the game reads them (for the debug dumps
// only; 0: not known, nothing read past the pointer). 0x82150210 [0x82168128]: a kind 1's +0x00..+0x1F (its way, its
// color); a kind 3's or 4's +0x08, +0x0C, +0x30..+0x3F and +0x50..+0x5F; kinds 0, 5, 6 and 7 the record itself
// (+0x00..+0x2B; 0x82150108 its +0x10, +0x20, +0x24). Kind 8: the nine rows 0x82142360 adds (side100-101).
constexpr uint32_t LightDataRows(uint32_t kind) {
  return kind == 1 ? 2 : kind == 3 || kind == 4 ? 6 : kind == 0 || (kind >= 5 && kind <= 7) ? 3 : kind == 8 ? 9 : 0;
}


// [rexglue-native] 2026-11-10 rn40j: an object's light set (its render parameters' light-set parameter), 0 for none
uint32_t ObjectLightSet(uint8_t* base, uint32_t object) {
  if (!Pointer(object)) return 0;
  const uint32_t bit = g::ReadU32(base, kLightSetParameter);  // a global of the image
  const uint32_t parameters =
      Readable(object + kObjectRenderParameters) ? g::ReadU32(base, object + kObjectRenderParameters) : 0;
  if (bit >= 64 || !Readable(parameters) || !Readable(parameters + 4 * (bit + 2))) return 0;
  const uint64_t mask = uint64_t{g::ReadU32(base, parameters)} << 32 | g::ReadU32(base, parameters + 4);
  if (!((mask >> bit) & 1)) return 0;
  const uint32_t set = g::ReadU32(base, parameters + 4 * (bit + 2));
  return Pointer(set) ? set : 0;
}

// [rexglue-native thread2] 2026-11-30 flicker1130 (cod3_debug_flicker_trace): a digest of what a light set holds: its
// ambient and, for each light once, its kind and its data's nine rows (what 0x82142360 reads). FNV-1a; 0 for no set.
uint64_t SetDigest(uint8_t* base, uint32_t set) {
  if (!Pointer(set) || !Readable(set + 0x6C)) return 0;
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&h](uint32_t v) {
    for (int i = 0; i < 4; ++i) h = (h ^ ((v >> (8 * i)) & 0xFF)) * 1099511628211ull;
  };
  for (uint32_t i = 0; i < 3; ++i) mix(g::ReadU32(base, set + kLightSetAmbient + 4 * i));
  uint32_t seen[kMaxSetLights];
  uint32_t seen_count = 0;
  for (uint32_t group = 0; group < kLightGroups; ++group) {
    uint32_t light = g::ReadU32(base, set + 4 * group);
    for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights;
         light = g::ReadU32(base, light + 4 * group), ++n) {
      bool again = false;
      for (uint32_t k = 0; k < seen_count; ++k) again = again || seen[k] == light;
      if (again || seen_count == kMaxSetLights) continue;
      seen[seen_count++] = light;
      mix(g::ReadU32(base, light + kLightKind));
      const uint32_t data = g::ReadU32(base, light + kLightData);
      if (!Pointer(data) || !Readable(data + 0x8C)) continue;
      for (uint32_t w = 0; w < 36; ++w) mix(g::ReadU32(base, data + 4 * w));
    }
  }
  return h ? h : 1;
}

// rn40j: a model's place (its world matrix's translation, object +0x30); false when it can't be read or isn't sane
bool ObjectPlace(uint8_t* base, uint32_t object, float at[3]) {
  if (!Pointer(object) || !Readable(object + 0x3C)) return false;
  for (int i = 0; i < 3; ++i) {
    at[i] = g::ReadF32(base, object + 0x30 + 4 * i);
    if (!std::isfinite(at[i]) || std::fabs(at[i]) > 1.0e6f) return false;
  }
  return true;
}

// [rexglue-native] 2026-11-23 rn117a v4 (cod3_debug_ngl_side_sun_as_drawn): a shader state's sun as the game drew a
// model at its place. NoteState (the thread that builds the frame) notes where a state's sun parameters' values are
// (their codes and addresses, in the state's order). KeepAtDraw (OnDraw, the game's render job: the first draw after
// each pass of a noted state) reads them as StateSun reads them and keeps the sun by key (the state, the object's model
// at +0x80, its place at +0x30) and turn (the k-th keep of that key in the frame). Find (the native draw) takes the
// turn of its own key it is at in the native walk. A record is written under a sequence word (odd while written) and
// read twice-checked. Fixed tables; a key not found, kept too lately or too long ago: the state's sun as before.
namespace sun_drawn {
constexpr uint32_t kStateSlots = 8192;     // states noted (a power of two)
constexpr int kStateProbes = 8;
constexpr int kMost = 8;                   // sun parameters a state may have (StateSun looks at its first 24)
constexpr uint32_t kRecords = 16384;       // keys kept (a power of two)
constexpr int kRecordProbes = 8;
constexpr uint32_t kTurns = 3;             // turns of a key kept a frame (a later turn takes the last kept)
constexpr int32_t kSettleMs = 100;         // a key first kept less than this before is not taken (a moving model's)
constexpr int32_t kStaleMs = 2000;         // nor one not kept again for this long
constexpr int32_t kFreeMs = 5000;          // a record not kept for this long may take another key
constexpr uint32_t kObjectModelAt = 0x80;  // the object's model (as kObjectModel)
constexpr int kSunWords = 10;              // direction, color, ambient (float words), then 1 when it is a sun
struct StateSlot {
  std::atomic<uint32_t> state{0};  // set last (release), once its parameters are
  std::atomic<uint32_t> count{0};
  std::atomic<uint32_t> code[kMost];   // kCodeLightPosition, kCodeLightColor or kCodeAmbient
  std::atomic<uint32_t> value[kMost];  // where its value's three words are
};
struct Record {
  std::atomic<uint32_t> seq{0};            // odd while written
  std::atomic<uint32_t> key[5];            // the state (0: empty), the model, the place's three float words
  std::atomic<uint32_t> first_ms{0};       // when the key was first kept (again after kStaleMs)
  std::atomic<uint32_t> last_ms{0};        // when it was last kept
  std::atomic<uint64_t> frame{0};          // the game frame (g_frames) of the last keep
  std::atomic<uint32_t> turns{0};          // keeps of the key in that frame
  std::atomic<uint32_t> turns_before{0};   // keeps in the frame before it (0 when it was not drawn then)
  std::atomic<uint32_t> sun[kTurns][kSunWords];
};
StateSlot g_states_noted[kStateSlots];
Record g_records[kRecords];
std::atomic<uint32_t> g_noted{0};          // states noted (none: KeepAtDraw keeps nothing)
std::atomic<uint32_t> g_now_ms{0};         // the native frame's clock, read by the game's keeps too
const std::chrono::steady_clock::time_point g_clock_start = std::chrono::steady_clock::now();
std::unordered_set<uint32_t> g_looked;      // states looked at (the frame-building thread's; emptied with Forget)
std::unordered_map<uint64_t, uint32_t> g_turns_seen;  // this native frame's turns by key (the same thread's)
thread_local uint32_t t_state = 0;          // the state of the pass being drawn (OnPass), on the game's render job
thread_local bool t_pending = false;        // its first draw not seen yet
// counts for cod3_debug_ngl_side_sun_as_drawn_log: the native draws' (the frame-building thread's) ...
uint64_t g_this_frame = 0, g_before = 0, g_before_far = 0, g_unnoted = 0, g_unplaced = 0, g_none = 0;
uint64_t g_unsettled = 0, g_old = 0, g_busy = 0, g_unread = 0, g_later_turns = 0;
uint64_t g_tick_frame = ~uint64_t{0}, g_log_frame = 0;
// ... and the game's keeps (its render job's)
std::atomic<uint64_t> g_keeps{0}, g_keeps_full{0}, g_keeps_busy{0}, g_keeps_unplaced{0}, g_keeps_mixed{0};

uint64_t KeyHash(const uint32_t key[5]) {
  uint64_t h = 1469598103934665603ull;  // FNV-1a over the five words
  for (int i = 0; i < 5; ++i) h = (h ^ key[i]) * 1099511628211ull;
  return h ^ (h >> 31);
}
StateSlot* Noted(uint32_t state) {  // null: not noted
  const uint32_t start = (state * 0x9E3779B1u) >> 19;  // 13 bits: kStateSlots
  for (int k = 0; k < kStateProbes; ++k) {
    StateSlot& slot = g_states_noted[(start + k) & (kStateSlots - 1)];
    const uint32_t there = slot.state.load(std::memory_order_acquire);
    if (there == state) return &slot;
    if (!there) return nullptr;
  }
  return nullptr;
}
// a state's sun parameters (as StateSun walks them: its first 24 parameters), noted once
void NoteState(uint8_t* base, uint32_t state) {
  if (!g_looked.insert(state).second) return;
  uint32_t codes[kMost] = {}, values[kMost] = {};
  uint32_t count = 0;
  uint32_t parameter = g::ReadU32(base, state + kStateParameters);
  for (int k = 0; k < 24 && Pointer(parameter) && Readable(parameter); ++k) {
    const uint32_t code = g::ReadU32(base, parameter + kParameterCode);
    const uint32_t value = g::ReadU32(base, parameter + kParameterValue);
    if ((code == kCodeLightPosition || code == kCodeLightColor || code == kCodeAmbient) && Pointer(value) &&
        Readable(value) && Readable(value + 12)) {
      if (count == kMost) return;  // more than kMost: as before (the state's sun read now)
      codes[count] = code;
      values[count++] = value;
    }
    parameter = g::ReadU32(base, parameter + kParameterNext);
  }
  if (!count) return;
  const uint32_t start = (state * 0x9E3779B1u) >> 19;
  for (int k = 0; k < kStateProbes; ++k) {
    StateSlot& slot = g_states_noted[(start + k) & (kStateSlots - 1)];
    if (slot.state.load(std::memory_order_relaxed)) continue;
    for (uint32_t i = 0; i < count; ++i) {
      slot.code[i].store(codes[i], std::memory_order_relaxed);
      slot.value[i].store(values[i], std::memory_order_relaxed);
    }
    slot.count.store(count, std::memory_order_relaxed);
    slot.state.store(state, std::memory_order_release);
    g_noted.fetch_add(1, std::memory_order_relaxed);
    return;
  }
}
// the key of object's draw with state: false when its place can't be read
bool KeyOf(uint8_t* base, uint32_t object, uint32_t state, uint32_t key[5]) {
  float at[3];
  if (!state || !ObjectPlace(base, object, at)) return false;
  key[0] = state;
  key[1] = Readable(object + kObjectModelAt) ? g::ReadU32(base, object + kObjectModelAt) : 0;
  for (int i = 0; i < 3; ++i) std::memcpy(&key[2 + i], &at[i], sizeof(uint32_t));
  return true;
}
// the sun of a noted state's values as they are now, read as StateSun reads them (words[9] 1 when it is one)
void SunNow(uint8_t* base, const StateSlot& noted, uint32_t words[kSunWords]) {
  const uint32_t count = std::min<uint32_t>(noted.count.load(std::memory_order_relaxed), kMost);
  Sun sun;
  bool placed = false, colored = false;
  for (uint32_t k = 0; k < count; ++k) {
    const uint32_t code = noted.code[k].load(std::memory_order_relaxed);
    const uint32_t value = noted.value[k].load(std::memory_order_relaxed);
    const uint32_t w[3] = {g::ReadU32(base, value), g::ReadU32(base, value + 4), g::ReadU32(base, value + 8)};
    if (w[0] == kUnwrittenFill || w[1] == kUnwrittenFill || w[2] == kUnwrittenFill) continue;  // rn18
    float v[3];
    std::memcpy(v, w, sizeof v);
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    const bool color_ok = v[0] >= 0.0f && v[1] >= 0.0f && v[2] >= 0.0f && v[0] <= kSunColorMost &&
                          v[1] <= kSunColorMost && v[2] <= kSunColorMost;
    if (code == kCodeLightPosition && !placed && std::isfinite(length) && length > kSunFarAway) {
      for (int i = 0; i < 3; ++i) sun.direction[i] = -v[i] / length;
      placed = true;
    } else if (code == kCodeLightColor && !colored && std::isfinite(length) && color_ok) {
      for (int i = 0; i < 3; ++i) sun.color[i] = v[i];
      colored = true;
    } else if (code == kCodeAmbient && std::isfinite(length)) {
      for (int i = 0; i < 3; ++i) sun.ambient[i] = v[i];
    }
  }
  std::memcpy(&words[0], sun.direction, 3 * sizeof(uint32_t));
  std::memcpy(&words[3], sun.color, 3 * sizeof(uint32_t));
  std::memcpy(&words[6], sun.ambient, 3 * sizeof(uint32_t));
  words[9] = placed && colored ? 1u : 0u;
}
bool SameKey(const Record& r, const uint32_t key[5]) {
  for (int i = 0; i < 5; ++i) {
    if (r.key[i].load(std::memory_order_relaxed) != key[i]) return false;
  }
  return true;
}
bool Hold(Record& r) {  // the record to write (its sequence word made odd); false when another writes it
  uint32_t seq = r.seq.load(std::memory_order_relaxed);
  return !(seq & 1) && r.seq.compare_exchange_strong(seq, seq + 1, std::memory_order_acquire);
}
// at the game's first draw after a pass of object with a noted state: its sun kept by key and turn
void KeepAtDraw(uint8_t* base, uint32_t object, uint32_t state, uint64_t frame) {
  if (!object || !state || !g_noted.load(std::memory_order_relaxed)) return;
  const StateSlot* noted = Noted(state);
  if (!noted) return;
  uint32_t key[5];
  if (!KeyOf(base, object, state, key)) {
    g_keeps_unplaced.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  uint32_t words[kSunWords];
  SunNow(base, *noted, words);
  const uint32_t now = g_now_ms.load(std::memory_order_relaxed);
  const uint32_t first = static_cast<uint32_t>(KeyHash(key)) & (kRecords - 1);
  Record* record = nullptr;
  Record* free_one = nullptr;
  bool fresh = false;
  for (int p = 0; p < kRecordProbes && !record; ++p) {
    Record& r = g_records[(first + static_cast<uint32_t>(p)) & (kRecords - 1)];
    if (SameKey(r, key)) {
      if (!Hold(r)) {
        g_keeps_busy.fetch_add(1, std::memory_order_relaxed);
        return;
      }
      record = &r;
    } else if (!free_one && (!r.key[0].load(std::memory_order_relaxed) ||
                             static_cast<int32_t>(now - r.last_ms.load(std::memory_order_relaxed)) > kFreeMs)) {
      free_one = &r;
    }
  }
  if (!record) {
    if (!free_one || !Hold(*free_one)) {
      g_keeps_full.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    record = free_one;
    fresh = true;
    for (int i = 0; i < 5; ++i) record->key[i].store(key[i], std::memory_order_relaxed);
    record->first_ms.store(now, std::memory_order_relaxed);
    record->frame.store(0, std::memory_order_relaxed);
    record->turns.store(0, std::memory_order_relaxed);
    record->turns_before.store(0, std::memory_order_relaxed);
  }
  Record& r = *record;
  if (!fresh && static_cast<int32_t>(now - r.last_ms.load(std::memory_order_relaxed)) > kStaleMs) {
    r.first_ms.store(now, std::memory_order_relaxed);  // back after a while: it settles again
  }
  const uint64_t was = r.frame.load(std::memory_order_relaxed);
  if (was != frame) {
    r.turns_before.store(was + 1 == frame ? r.turns.load(std::memory_order_relaxed) : 0, std::memory_order_relaxed);
    r.frame.store(frame, std::memory_order_relaxed);
    r.turns.store(0, std::memory_order_relaxed);
  }
  const uint32_t turn = r.turns.load(std::memory_order_relaxed);
  if (turn > 0) {  // (debug count) another turn of the key in one frame with another sun than its first
    for (int i = 0; i < kSunWords; ++i) {
      if (r.sun[0][i].load(std::memory_order_relaxed) != words[i]) {
        g_keeps_mixed.fetch_add(1, std::memory_order_relaxed);
        break;
      }
    }
  }
  if (turn < kTurns) {
    for (int i = 0; i < kSunWords; ++i) r.sun[turn][i].store(words[i], std::memory_order_relaxed);
  }
  r.turns.store(turn + 1, std::memory_order_relaxed);
  r.last_ms.store(now, std::memory_order_relaxed);
  r.seq.fetch_add(1, std::memory_order_release);
  g_keeps.fetch_add(1, std::memory_order_relaxed);
}
// the sun the game drew this draw's key with, at the draw's turn of that key in the native walk: 1 this frame's (the
// game has drawn it already), 2 an earlier frame's, 0 none (the state's then, as before)
int Find(uint8_t* base, uint32_t object, uint32_t state, uint64_t frame, Sun& sun) {
  if (!Noted(state)) {
    ++g_unnoted;
    return 0;
  }
  uint32_t key[5];
  if (!KeyOf(base, object, state, key)) {
    ++g_unplaced;
    return 0;
  }
  const uint64_t hash = KeyHash(key);
  const uint32_t turn = g_turns_seen[hash]++;
  if (turn) ++g_later_turns;
  const uint32_t first = static_cast<uint32_t>(hash) & (kRecords - 1);
  for (int p = 0; p < kRecordProbes; ++p) {
    Record& r = g_records[(first + static_cast<uint32_t>(p)) & (kRecords - 1)];
    if (!SameKey(r, key)) continue;
    for (int tries = 0; tries < 16; ++tries) {
      const uint32_t seq = r.seq.load(std::memory_order_acquire);
      if (seq & 1) continue;
      const uint32_t first_ms = r.first_ms.load(std::memory_order_relaxed);
      const uint32_t last_ms = r.last_ms.load(std::memory_order_relaxed);
      const uint64_t kept_frame = r.frame.load(std::memory_order_relaxed);
      const uint32_t turns = r.turns.load(std::memory_order_relaxed);
      const uint32_t turns_before = r.turns_before.load(std::memory_order_relaxed);
      // this frame's turns so far, else the last frame's; a turn past them takes the last one kept
      const uint32_t kept = std::min(kept_frame == frame ? std::max(turns, turns_before) : turns, kTurns);
      const uint32_t pick = kept ? std::min(turn, kept - 1) : 0;
      uint32_t words[kSunWords];
      for (int i = 0; i < kSunWords; ++i) words[i] = r.sun[pick][i].load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      if (r.seq.load(std::memory_order_relaxed) != seq || !SameKey(r, key)) continue;
      const uint32_t now = g_now_ms.load(std::memory_order_relaxed);
      if (!kept) {
        ++g_none;
        return 0;
      }
      if (static_cast<int32_t>(now - last_ms) > kStaleMs) {
        ++g_old;
        return 0;
      }
      if (static_cast<int32_t>(now - first_ms) < kSettleMs) {
        ++g_unsettled;
        return 0;
      }
      if (!words[9]) {
        ++g_unread;
        return 0;
      }
      std::memcpy(sun.direction, &words[0], 3 * sizeof(uint32_t));
      std::memcpy(sun.color, &words[3], 3 * sizeof(uint32_t));
      std::memcpy(sun.ambient, &words[6], 3 * sizeof(uint32_t));
      sun.ok = true;
      if (kept_frame == frame && pick < turns) {
        ++g_this_frame;
        return 1;
      }
      ++g_before;
      if (kept_frame + 1 < frame) ++g_before_far;
      return 2;
    }
    ++g_busy;
    return 0;
  }
  ++g_none;
  return 0;
}
// a new level (or ngl_vk's room taken back): nothing noted or kept
void Forget() {
  for (StateSlot& slot : g_states_noted) slot.state.store(0, std::memory_order_relaxed);
  g_noted.store(0, std::memory_order_relaxed);
  for (Record& r : g_records) r.key[0].store(0, std::memory_order_relaxed);
  g_looked.clear();
  g_turns_seen.clear();
}
// once a native frame: the clock, the walk's turns, the log line (cod3_debug_ngl_side_sun_as_drawn_log)
void Tick(uint64_t frame) {
  if (frame == g_tick_frame) return;
  g_tick_frame = frame;
  g_turns_seen.clear();
  g_now_ms.store(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                           std::chrono::steady_clock::now() - g_clock_start)
                                           .count()),
                 std::memory_order_relaxed);
  const int32_t every = REXCVAR_GET(cod3_debug_ngl_side_sun_as_drawn_log);
  if (every <= 0) return;
  if (!g_log_frame) g_log_frame = frame;
  if (frame < g_log_frame + static_cast<uint64_t>(every)) return;
  const uint32_t now = g_now_ms.load(std::memory_order_relaxed);
  uint32_t in_use = 0;
  for (const Record& r : g_records) {
    in_use += r.key[0].load(std::memory_order_relaxed) &&
              static_cast<int32_t>(now - r.last_ms.load(std::memory_order_relaxed)) <= kStaleMs;
  }
  REXLOG_INFO("cod3: ngl side: rn117a v4 suns, frames {}-{}: lightmapped draws as the game drew them: this frame {}, "
              "an earlier frame {} (of those, 2 or more frames before {}); the state's sun as before: its state not "
              "noted {}, no place {}, never kept {}, kept under 100 ms (moving) {}, not kept for 2 s {}, being written "
              "{}, not a sun {}; turns after a key's first in the walk {}; the game's keeps {} (no room {}, being "
              "written {}, no place {}, another sun on a later turn of one key in one frame {}); states noted {}, keys "
              "kept {}",
              g_log_frame, frame - 1, g_this_frame, g_before, g_before_far, g_unnoted, g_unplaced, g_none, g_unsettled,
              g_old, g_busy, g_unread, g_later_turns, g_keeps.exchange(0, std::memory_order_relaxed),
              g_keeps_full.exchange(0, std::memory_order_relaxed), g_keeps_busy.exchange(0, std::memory_order_relaxed),
              g_keeps_unplaced.exchange(0, std::memory_order_relaxed),
              g_keeps_mixed.exchange(0, std::memory_order_relaxed), g_noted.load(std::memory_order_relaxed), in_use);
  g_this_frame = g_before = g_before_far = g_unnoted = g_unplaced = g_none = 0;
  g_unsettled = g_old = g_busy = g_unread = g_later_turns = 0;
  g_log_frame = frame;
}
}  // namespace sun_drawn

// [rexglue-native] 2026-11-23 rn117a v4: the sun of a node's shader state for the native draw of object: for a
// lightmapped draw as the game drew that model at its place (cod3_debug_ngl_side_sun_as_drawn), else the state's
// (HeldStateSun, whose hold is kept up to date by every read either way). how: 0 the state's, 1 as drawn this frame, 2
// as drawn an earlier frame.
bool NodeStateSun(uint8_t* base, uint32_t state, uint32_t object, bool world_lit, uint64_t frame, Sun& sun,
                  bool* held, int* how) {
  *how = 0;
  if (takepass::Active()) {  // fix A phase A2: the state's sun from this draw's own pass values: nothing to hold
    *held = false;
    return StateSun(base, state, sun);
  }
  static std::mutex held_suns;  // the suns kept from frame to frame, HeldStateSun's and sun_drawn's
  const std::lock_guard<std::mutex> lock(held_suns);
  const bool read = HeldStateSun(base, state, frame, sun, held);
  if (world_lit && REXCVAR_GET(cod3_debug_ngl_side_sun_as_drawn) && Pointer(state) &&
      Readable(state + kStateParameters)) {
    sun_drawn::Tick(frame);
    sun_drawn::NoteState(base, state);
    Sun drawn = sun;  // (its extra lights, none from a state, as read)
    const int found = sun_drawn::Find(base, object, state, frame, drawn);
    if (found) {
      sun = drawn;
      *held = false;
      *how = found;
      return true;
    }
  }
  return read;
}

bool ObjectSun(uint8_t* base, uint32_t object, Sun& sun, SunsSeen& suns) {
  const uint32_t bit = g::ReadU32(base, kLightSetParameter);  // a global of the image
  const uint32_t parameters =
      Readable(object + kObjectRenderParameters) ? g::ReadU32(base, object + kObjectRenderParameters) : 0;
  if (bit >= 64 || !Readable(parameters) || !Readable(parameters + 4 * (bit + 2))) return false;
  const uint64_t mask = uint64_t{g::ReadU32(base, parameters)} << 32 | g::ReadU32(base, parameters + 4);
  if (!((mask >> bit) & 1)) return false;
  const uint32_t set = g::ReadU32(base, parameters + 4 * (bit + 2));
  if (!Pointer(set) || !Readable(set + kLightSetAmbient + 12)) return false;
  Sun own;
  for (uint32_t i = 0; i < 3; ++i) own.ambient[i] = g::ReadF32(base, set + kLightSetAmbient + 4 * i);
  uint32_t seen[kMaxSetLights];
  uint32_t seen_count = 0;
  struct Light {
    float direction[3], color[3], luminance;
  } lights[kMaxSetLights];
  uint32_t light_count = 0;
  for (uint32_t group = 0; group < kLightGroups; ++group) {
    uint32_t light = g::ReadU32(base, set + 4 * group);
    for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights;
         light = g::ReadU32(base, light + 4 * group), ++n) {
      bool again = false;
      for (uint32_t k = 0; k < seen_count; ++k) again = again || seen[k] == light;
      if (again || seen_count == kMaxSetLights) continue;
      seen[seen_count++] = light;
      const uint32_t data = g::ReadU32(base, light + kLightData);
      const uint32_t kind = g::ReadU32(base, light + kLightKind);
      static std::atomic<int> others_shown{0};
      // oldclasses batch 3: only the rows the kind's data has (LightDataRows): a kind 1's 0x20 bytes are followed by
      // other memory, which the nine rows read before (the r5/r6 dumps' "-nan" under kind 1)
      const uint32_t data_rows = LightDataRows(kind);
      if (others_shown < 8 && Pointer(data) && data_rows && Readable(data + 16 * data_rows - 4)) {
        // side100-101: what each light of a set holds (the game's lighting, 0x82142360, takes kind 3 as the sun,
        // kind 8 as nine four-float rows it adds the ambient and the other directional lights into, kinds 0 and 5 as
        // the two nearest point lights)
        ++others_shown;
        std::string rows;
        for (uint32_t r = 0; r < data_rows; ++r) {
          char row[96];
          std::snprintf(row, sizeof row, " (%.4g %.4g %.4g %.4g)", g::ReadF32(base, data + 16 * r),
                        g::ReadF32(base, data + 16 * r + 4), g::ReadF32(base, data + 16 * r + 8),
                        g::ReadF32(base, data + 16 * r + 12));
          rows += row;
        }
        REXLOG_INFO("cod3: ngl side: light set {:08X}: light {:08X} of kind {}, its data {:08X}:{}", set, light, kind,
                    data, rows);
      } else if (others_shown < 8) {
        ++others_shown;
        REXLOG_INFO("cod3: ngl side: light set {:08X}: light {:08X} of kind {}, its data {:08X} ({})", set, light,
                    kind, data, data_rows ? "not readable" : "no rows known for this kind");
      }
      if (kind != kLightDirectional || !Pointer(data) || !Readable(data + 0x1C)) continue;
      Light& l = lights[light_count];
      for (uint32_t i = 0; i < 3; ++i) {
        l.direction[i] = g::ReadF32(base, data + 4 * i);
        l.color[i] = g::ReadF32(base, data + 0x10 + 4 * i);
      }
      l.luminance = 0.3f * l.color[0] + 0.59f * l.color[1] + 0.11f * l.color[2];
      if (std::isfinite(l.luminance) && l.luminance > 0.0f) ++light_count;
    }
  }
  std::stable_sort(lights, lights + light_count,
                   [](const Light& a, const Light& b) { return a.luminance > b.luminance; });
  const bool found = light_count > 0;
  if (found) {
    std::memcpy(own.direction, lights[0].direction, sizeof own.direction);
    std::memcpy(own.color, lights[0].color, sizeof own.color);
    suns.NoteWay(own.direction);  // side108
  }
  for (uint32_t k = 1; k < light_count; ++k) {
    if (k <= 3) {
      std::memcpy(own.more_direction[k - 1], lights[k].direction, sizeof own.more_direction[k - 1]);
      std::memcpy(own.more_color[k - 1], lights[k].color, sizeof own.more_color[k - 1]);
      own.more = k;
    } else {
      for (int i = 0; i < 3; ++i) own.ambient[i] += 0.5f * lights[k].color[i];
    }
  }
  if (!found) {
    for (float& c : own.color) c = 0.0f;
  }
  own.ok = true;
  static int shown = 0;
  if (shown < 8) {
    ++shown;
    REXLOG_INFO("cod3: ngl side: object {:08X}'s own light set {:08X}: ambient {:.3f} {:.3f} {:.3f}, {} light(s), the "
                "strongest travels {:.3f} {:.3f} {:.3f}, color {:.3f} {:.3f} {:.3f}; {} more drawn",
                object, set, own.ambient[0], own.ambient[1], own.ambient[2], seen_count, own.direction[0],
                own.direction[1], own.direction[2], own.color[0], own.color[1], own.color[2], own.more);
    for (uint32_t k = 0; k < own.more; ++k)
      REXLOG_INFO("cod3: ngl side:   light {}: travels {:.3f} {:.3f} {:.3f}, color {:.3f} {:.3f} {:.3f}", k + 2,
                  own.more_direction[k][0], own.more_direction[k][1], own.more_direction[k][2],
                  own.more_color[k][0], own.more_color[k][1], own.more_color[k][2]);
  }
  sun = own;
  return true;
}

// side182: the world's nearby lights aren't shader-state parameters (side181: only the sun's are), so the game's
// lighting (0x82142360) must hand them from the object's light set, as a model's (kinds 0 and 5 the two nearest point
// lights, side100-101). For the lightmapped world: how many objects have a set, how many of those hold lights other
// than directional ones, and the first such lights' data (nine four-float rows).
std::atomic<uint32_t> g_world_sets{0}, g_world_point_sets{0};

void SurveyWorldLights(uint8_t* base, uint32_t object) {
  const uint32_t bit = g::ReadU32(base, kLightSetParameter);
  const uint32_t parameters =
      Readable(object + kObjectRenderParameters) ? g::ReadU32(base, object + kObjectRenderParameters) : 0;
  if (bit >= 64 || !Readable(parameters) || !Readable(parameters + 4 * (bit + 2))) return;
  const uint64_t mask = uint64_t{g::ReadU32(base, parameters)} << 32 | g::ReadU32(base, parameters + 4);
  if (!((mask >> bit) & 1)) return;
  const uint32_t set = g::ReadU32(base, parameters + 4 * (bit + 2));
  if (!Pointer(set) || !Readable(set + kLightSetAmbient + 12)) return;
  g_world_sets.fetch_add(1, std::memory_order_relaxed);
  bool point = false;
  static std::atomic<int> shown{0};
  for (uint32_t group = 0; group < kLightGroups; ++group) {
    uint32_t light = g::ReadU32(base, set + 4 * group);
    for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights;
         light = g::ReadU32(base, light + 4 * group), ++n) {
      const uint32_t kind = g::ReadU32(base, light + kLightKind);
      const uint32_t data = g::ReadU32(base, light + kLightData);
      if (kind == kLightDirectional || kind == 8) continue;
      point = true;
      if (!Pointer(data) || !Readable(data + 0x8C) || shown.fetch_add(1, std::memory_order_relaxed) >= 12) continue;
      std::string rows;
      for (uint32_t r = 0; r < 9; ++r) {
        char row[96];
        std::snprintf(row, sizeof row, " (%.4g %.4g %.4g %.4g)", g::ReadF32(base, data + 16 * r),
                      g::ReadF32(base, data + 16 * r + 4), g::ReadF32(base, data + 16 * r + 8),
                      g::ReadF32(base, data + 16 * r + 12));
        rows += row;
      }
      REXLOG_INFO("cod3: ngl side: world object {:08X}'s light set {:08X}: group {} light {:08X} of kind {}, data "
                  "{:08X}:{}", object, set, group, light, kind, data, rows);
    }
  }
  if (point) g_world_point_sets.fetch_add(1, std::memory_order_relaxed);
}

#if defined(COD3_NGL_VK)  // the native draws' light and fog
// rn47z: notes the place the game's lighting measures from for the draw about to be appended at `index`
void NoteDrawPlace(DrawNotes& notes, uint8_t* base, size_t index, uint32_t surface, const ngl_vk_mesh_draw& d) {
  if (!Pointer(surface) || !Readable(surface) || !Readable(surface + 12)) return;
  const float middle[3] = {g::ReadF32(base, surface), g::ReadF32(base, surface + 4), g::ReadF32(base, surface + 8)};
  DrawNotes::Place place{};
  for (int i = 0; i < 3; ++i) {
    place[i] = middle[0] * d.world[i] + middle[1] * d.world[4 + i] + middle[2] * d.world[8 + i] + d.world[12 + i];
  }
  if (!std::isfinite(place[0] + place[1] + place[2])) return;
  place[3] = 1.0f;
  notes.NotePlace(index, place);
}

// [rexglue-native flicker 2026-11-17] fl6: cod3_debug_ngl_side_flash_probe's lines, both sides (one budget)
namespace flash6 {
std::atomic<int> g_lines{0};
bool On() { return REXCVAR_GET(cod3_debug_ngl_side_flash_probe) > 0; }
bool Take() { return g_lines.fetch_add(1, std::memory_order_relaxed) < REXCVAR_GET(cod3_debug_ngl_side_flash_probe); }
bool Falls(const float* l) { return l[3] >= 1.0e-5f; }  // not the lightning (1 / radius about 0.000001)
// the scenes whose light sets held each light read this frame (the thread that builds the frame)
struct SetLight {
  float place[3];
  float inverse;
  uint32_t scenes[4];
  uint32_t scene_count;
  uint32_t kind;
};
std::vector<SetLight> g_set_lights;
void BeginFrame() { g_set_lights.clear(); }
void NoteSetLight(uint32_t scene, uint32_t kind, const float* l) {
  if (!On()) return;
  for (SetLight& s : g_set_lights) {
    if (std::fabs(s.place[0] - l[0]) < 0.5f && std::fabs(s.place[1] - l[1]) < 0.5f &&
        std::fabs(s.place[2] - l[2]) < 0.5f && s.inverse == l[3]) {
      if (s.scene_count < 4) s.scenes[s.scene_count++] = scene;
      return;
    }
  }
  SetLight s{};
  for (int i = 0; i < 3; ++i) s.place[i] = l[i];
  s.inverse = l[3];
  s.scenes[0] = scene;
  s.scene_count = 1;
  s.kind = kind;
  g_set_lights.push_back(s);
}
// after the frame's lights went to its draws: one line a light that falls off
void NoteNative(uint64_t frame, const MovingLight* lights, size_t count, size_t from_sets, bool sets_read,
                const std::vector<ngl_vk_mesh_draw>& draws) {
  if (!On() || frame < 1000) return;
  for (size_t k = 0; k < count; ++k) {
    const float* l = lights[k].light;
    if (!Falls(l)) continue;
    int world = 0, models = 0, reached = 0, plants = 0;
    std::unordered_set<int64_t> places;
    float nearest = 1.0e9f, strongest = 0.0f, sum = 0.0f;
    const float range = 1.0f / l[3];
    for (size_t at = 0; at < draws.size(); ++at) {
      const ngl_vk_mesh_draw& d = draws[at];
      const bool is_world = d.lightmap && d.lightmap_scale > 0.0f;
      const bool is_model = d.lit && !d.lightmap;
      if (!is_world && !is_model) continue;
      float place[3] = {d.world[12], d.world[13], d.world[14]};
      if (const float* noted = g_draw_notes.PlaceOf(at)) std::copy_n(noted, 3, place);
      const float x = l[0] - place[0], y = l[1] - place[1], z = l[2] - place[2];
      const float away = std::sqrt(x * x + y * y + z * z);
      if (away > range + 500.0f) continue;
      if (g_draw_notes.IsPlant(at, d)) {
        ++plants;
        continue;
      }
      bool given = false;
      for (uint32_t s = 0; s < d.point_light_count && s < 2; ++s) {
        const float* p = d.point_light[s];
        given = given || (std::fabs(p[0] - l[0]) < 0.5f && std::fabs(p[1] - l[1]) < 0.5f &&
                          std::fabs(p[2] - l[2]) < 0.5f && p[3] == l[3]);
      }
      if (!given) {
        ++reached;
        continue;
      }
      ++(is_world ? world : models);
      places.insert(static_cast<int64_t>(std::lround(place[0] / 8.0f)) * 73856093 ^
                    static_cast<int64_t>(std::lround(place[1] / 8.0f)) * 19349663 ^
                    static_cast<int64_t>(std::lround(place[2] / 8.0f)) * 83492791);
      const float falloff = std::clamp(1.0f - away * l[3], 0.0f, 1.0f);
      nearest = std::min(nearest, away);
      strongest = std::max(strongest, falloff);
      sum += falloff;
    }
    std::string scenes = "-";
    uint32_t kind = 99;
    for (const SetLight& s : g_set_lights) {
      if (std::fabs(s.place[0] - l[0]) < 0.5f && std::fabs(s.place[1] - l[1]) < 0.5f &&
          std::fabs(s.place[2] - l[2]) < 0.5f && s.inverse == l[3]) {
        scenes.clear();
        for (uint32_t i = 0; i < s.scene_count; ++i) {
          char one[16];
          std::snprintf(one, sizeof one, "%s%08X", i ? "," : "", static_cast<unsigned>(s.scenes[i]));
          scenes += one;
        }
        kind = s.kind;
      }
    }
    if (!Take()) return;
    REXLOG_INFO("cod3: ngl side: fl6n frame {}: light {} of {} ({} from the sets, sets read {}) at {:.0f} {:.0f} "
                "{:.0f}, range {:.0f}, color {:.2f} {:.2f} {:.2f}, kind {}, scenes {}: to {} world draws and {} lit "
                "models ({} places), {} reached it but took nearer lights, {} plants left out; nearest {:.0f}, falloff "
                "there {:.3f}, falloff summed {:.2f}",
                frame, k, count, from_sets, sets_read ? 1 : 0, l[0], l[1], l[2], range, l[4], l[5], l[6], kind,
                scenes, world, models, places.size(), reached, plants, nearest < 1.0e9f ? nearest : -1.0f, strongest,
                sum);
  }
}
}  // namespace flash6

// side183: a lightmapped world draw's two nearby lights, from its object's light set: the first two lit point lights
// (kind 0; data row 0 the place in the world, row 1 the color, row 2 .y the range), as the game's lighting
// (0x82142360) hands them to the shaders' LIGHT_POSITION1/2, LIGHT_COLOR1/2 and LIGHT_INVFAR1/2 (1 / the range);
// the world vertex shader 5B41B3324503BB90 fades each as saturate(1 - distance x LIGHT_INVFAR).
constexpr uint32_t kLightPoint = 0;

void NearbyLights(uint8_t* base, uint32_t object, ngl_vk_mesh_draw& d) {
  d.point_light_count = 0;
  const uint32_t bit = g::ReadU32(base, kLightSetParameter);
  const uint32_t parameters =
      Readable(object + kObjectRenderParameters) ? g::ReadU32(base, object + kObjectRenderParameters) : 0;
  if (bit >= 64 || !Readable(parameters) || !Readable(parameters + 4 * (bit + 2))) return;
  const uint64_t mask = uint64_t{g::ReadU32(base, parameters)} << 32 | g::ReadU32(base, parameters + 4);
  if (!((mask >> bit) & 1)) return;
  const uint32_t set = g::ReadU32(base, parameters + 4 * (bit + 2));
  if (!Pointer(set) || !Readable(set + kLightSetAmbient + 12)) return;
  uint32_t seen[kMaxSetLights];
  uint32_t seen_count = 0;
  for (uint32_t group = 0; group < kLightGroups && d.point_light_count < 2; ++group) {
    uint32_t light = g::ReadU32(base, set + 4 * group);
    for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights &&
                         d.point_light_count < 2;
         light = g::ReadU32(base, light + 4 * group), ++n) {
      bool again = false;
      for (uint32_t k = 0; k < seen_count; ++k) again = again || seen[k] == light;
      if (again || seen_count == kMaxSetLights) continue;
      seen[seen_count++] = light;
      const uint32_t data = g::ReadU32(base, light + kLightData);
      if (g::ReadU32(base, light + kLightKind) != kLightPoint || !Pointer(data) || !Readable(data + 0x2C)) continue;
      float place[3], color[3];
      for (uint32_t i = 0; i < 3; ++i) {
        place[i] = g::ReadF32(base, data + 4 * i);
        color[i] = g::ReadF32(base, data + 0x10 + 4 * i);
      }
      const float range = g::ReadF32(base, data + 0x24);
      const float brightness = color[0] + color[1] + color[2];
      if (!(range > 0.0f) || !std::isfinite(range) || !(brightness > 0.0f) || !std::isfinite(brightness) ||
          !std::isfinite(place[0] + place[1] + place[2]))
        continue;
      float* l = d.point_light[d.point_light_count++];
      for (int i = 0; i < 3; ++i) {
        l[i] = place[i];
        l[4 + i] = color[i];
      }
      l[3] = 1.0f / range;
    }
  }
}

// side184: a lit model's native draw takes the light the game handed its own draws lately
// (cod3_debug_ngl_side_model_irradiance): the irradiance rows turned into the mesh's own space, the nearest point
// light, and no extra lights (the rows hold them). The rows are a form in the world normal, n' M n + b . n (M's
// cross terms halved); with R the world's rotation (its first three rows made unit, each the mesh's axis in the
// world), the world normal is R' times the mesh's, so the mesh's form is R M R' and R b. False when there is none.
// rn40j: when its own object has none lately (an object made anew each frame), the light kept lately for a model drawn
// where it stands (cod3_debug_ngl_side_light_by_place): of the kept lights within kKeptLightNear of its place, one of
// its own light set first, else the nearest; *by_place says it was taken so.
// rn42t: *kept_frame, when given, gets the frame the light taken was kept on (debug only). rn42w: *taken, when given,
// the whole light taken (its main light for cod3_debug_ngl_side_model_sun).
// rn43a: the light kept for an object standing at `at` (its own, else by place as below; at null: its own only), as
// GameLightFor takes it; false when there is none. Takes g_model_light_mutex.
// [acct2-bro] 2026-11-13 rn76a (debug, with cod3_debug_ngl_side_solid_laps): the time spent in two helpers the
// native solids call from several of their steps, and how many calls: 0 DrawnValue (a pass's value as the game drew it;
// its first call for an object includes a FindKeptLight), 1 FindKeptLight (the light kept for a model: by its object,
// else by place, 27 cells). Both take g_model_light_mutex, which the game's thread takes while it keeps the models'
// light. LogSolidLaps adds them to its line.
// [acct2-bro] 2026-11-13 rn78b: and 2 SkinnedCorners (a skinned solid's corners posed by its bones), with the corners
// it made (g_skinned_corners)
constexpr int kHelpers = 4;  // [acct2-bro] 2026-11-13 rn81b: and 3 KeepModelLight (the game's thread), whole
std::atomic<uint64_t> g_helper_ns[kHelpers], g_helper_calls[kHelpers];
std::atomic<uint64_t> g_skinned_corners{0};
struct HelperLap {
  int which;
  bool on;
  std::chrono::steady_clock::time_point at;
  explicit HelperLap(int which_) : which(which_), on(REXCVAR_GET(cod3_debug_ngl_side_solid_laps)) {
    if (on) at = std::chrono::steady_clock::now();
  }
  ~HelperLap() {
    if (!on) return;
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - at).count();
    g_helper_ns[which].fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);
    g_helper_calls[which].fetch_add(1, std::memory_order_relaxed);
  }
  HelperLap(const HelperLap&) = delete;
  HelperLap& operator=(const HelperLap&) = delete;
};

// [acct2-bro] 2026-11-13 rn78a (debug, with cod3_debug_ngl_side_solid_laps): b53 halved FindKeptLight's time but not
// the solids': whether the two threads wait for each other at g_model_light_mutex. The worker's DrawnValue (0) and
// FindKeptLight (1) and the game's thread keeping a model's light (2) take it through ModelLightLock, which counts the
// takes, the takes that had to wait (the other thread held it), the time waited and the time held. With the laps off
// it only locks, as the lock_guard it replaces.
constexpr int kLockTakers = 3;
std::atomic<uint64_t> g_lock_takes[kLockTakers], g_lock_waits[kLockTakers], g_lock_wait_ns[kLockTakers],
    g_lock_hold_ns[kLockTakers];
// [acct2-bro] 2026-11-13 rn79a: t84's q54 (The Mace): 6 to 7 % of the worker's takes found the lock held and each
// waited about 7 microseconds, the time the OS takes to put a thread to sleep and wake it, while a holder keeps it 0.1
// to 1 microsecond: 1.2 ms of the worker's frame, 0.1 to 0.2 ms of the game's thread's. So a taker that finds it held
// tries again, a pause between tries, for up to kLockSpinNs before it sleeps on it. g_lock_spun counts the waits that
// ended spinning (with the laps).
constexpr int kLockSpinTries = 4096;    // at most (the time below ends it first)
constexpr int64_t kLockSpinNs = 4000;  // 4 microseconds
std::atomic<uint64_t> g_lock_spun[kLockTakers];
// [acct2-bro] 2026-11-13 rn80b (debug, with the laps): the holds of more than kLongHoldNs, and their time
constexpr uint64_t kLongHoldNs = 20000;
// [acct2-bro] 2026-11-13 rn80a (debug, with the laps): TrimKeptLights' time, and the list sends it trimmed at
std::atomic<uint64_t> g_trim_ns{0}, g_trims{0};
// [acct2-bro] 2026-11-13 rn83b (debug, with the laps): ApplyPendingKeeps' time at the list sends, and the keeps it
// took in
std::atomic<uint64_t> g_apply_keeps_ns{0}, g_applied_keeps{0};
std::atomic<uint64_t> g_lock_long_holds[kLockTakers], g_lock_long_hold_ns[kLockTakers];
inline void SpinPause() {  // tells the CPU this is a spin (frees the core's other thread a moment)
#if defined(_WIN32)
  YieldProcessor();
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#else
  std::this_thread::yield();
#endif
}
class ModelLightLock {
 public:
  explicit ModelLightLock(int taker)
      : taker_(taker), on_(REXCVAR_GET(cod3_debug_ngl_side_solid_laps)), lock_(g_model_light_mutex, std::defer_lock) {
    if (!on_) {
      if (!lock_.try_lock()) Take();  // [acct2-bro] 2026-11-13 rn79a (was lock_.lock())
      return;
    }
    if (!lock_.try_lock()) {  // held by the other thread (or a rare spurious failure): wait, timed
      const auto from = std::chrono::steady_clock::now();
      if (Take()) g_lock_spun[taker_].fetch_add(1, std::memory_order_relaxed);  // rn79a (was lock_.lock())
      g_lock_wait_ns[taker_].fetch_add(NsSince(from), std::memory_order_relaxed);
      g_lock_waits[taker_].fetch_add(1, std::memory_order_relaxed);
    }
    g_lock_takes[taker_].fetch_add(1, std::memory_order_relaxed);
    held_from_ = std::chrono::steady_clock::now();
  }
  ~ModelLightLock() {  // (lock_ unlocks after this body)
    if (!on_) return;
    const uint64_t held = NsSince(held_from_);
    g_lock_hold_ns[taker_].fetch_add(held, std::memory_order_relaxed);
    if (held > kLongHoldNs) {  // [acct2-bro] 2026-11-13 rn80b
      g_lock_long_holds[taker_].fetch_add(1, std::memory_order_relaxed);
      g_lock_long_hold_ns[taker_].fetch_add(held, std::memory_order_relaxed);
    }
  }
  ModelLightLock(const ModelLightLock&) = delete;
  ModelLightLock& operator=(const ModelLightLock&) = delete;

 private:
  static uint64_t NsSince(std::chrono::steady_clock::time_point from) {
    const auto ns = std::chrono::steady_clock::now() - from;
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(ns).count());
  }
  // [acct2-bro] 2026-11-13 rn79a: the lock was held: try again, a pause between tries, for up to kLockSpinNs (the
  // clock read every eighth try), then sleep on it as before. True when a try got it.
  bool Take() {
    const auto from = std::chrono::steady_clock::now();
    for (int i = 1; i <= kLockSpinTries; ++i) {
      SpinPause();
      if (lock_.try_lock()) return true;
      if (i % 8 == 0 && std::chrono::steady_clock::now() - from > std::chrono::nanoseconds(kLockSpinNs)) break;
    }
    lock_.lock();
    return false;
  }
  int taker_;
  bool on_;
  std::chrono::steady_clock::time_point held_from_;
  std::unique_lock<std::mutex> lock_;
};

// [acct2-bro] 2026-11-28 tents1128 lk: cod3_native_light_key and its count, cod3_debug_light_key (PROOF.md section 5).
// FindKeptLightNow hands its question here when either is on, under its hold. Find answers it by the key or by
// FindKeptLightNow's own rule (a copy, kept in step with it); the count says what each rule answers, by eye distance
// (the eye is limits::g_view, set with cod3_debug_ngl_side_limits; else every answer counts as "unknown").
namespace limits {
extern float g_view[7];  // the view at the last list send: origin, forward, far plane (defined there)
extern bool g_view_ok;
}  // namespace limits
namespace lightkey {

struct Now {
  uint32_t model = 0;  // the object's model (+0x80), 0 when not readable
  float at[3] = {};    // where it stands (+0x30, ObjectPlace)
  bool placed = false;
};

uint32_t ModelOf(uint8_t* base, uint32_t object) {
  return Pointer(object) && Readable(object + sun_drawn::kObjectModelAt)
             ? g::ReadU32(base, object + sun_drawn::kObjectModelAt)
             : 0;
}

Now NowOf(uint8_t* base, uint32_t object) {
  Now now;
  now.model = ModelOf(base, object);
  now.placed = ObjectPlace(base, object, now.at);
  return now;
}

// kept for the same model at exactly this place (to the bit: a model standing still is placed the same each frame)
bool Same(const GameModelLight& kept, const Now& now) {
  return now.model != 0 && kept.model == now.model && now.placed && kept.placed &&
         std::memcmp(kept.at, now.at, sizeof kept.at) == 0;
}

// a place the cells can be searched around (FindKeptLightNow's test)
bool Reachable(const float* at) {
  return at && std::isfinite(at[0] + at[1] + at[2]) && std::fabs(at[0]) <= 1.0e6f && std::fabs(at[1]) <= 1.0e6f &&
         std::fabs(at[2]) <= 1.0e6f;
}

// the key's index: the newest light kept for each (model, place to the bit), under g_model_light_mutex. Filled with
// the key or its count on (KeepModelLight reads the model only then); entries older than kModelLightFrames go when it
// fills, and all only if that isn't enough. An entry found is checked with Same (two keys can meet in the hash).
// [acct2-bro] 2026-11-29 cod3_native_light_key_still: each entry with the last frame it was kept or found (used), so
// the trail a moving model leaves (a new place each frame, never asked for again) goes first and a still model's
// light stays while it is drawn (under g_model_light_mutex, as the rest)
struct Exact {
  GameModelLight light;
  uint64_t used = 0;
};
std::unordered_map<uint64_t, Exact> g_exact;
constexpr size_t kMaxExact = 16384;
// [acct2-bro] 2026-11-29 cod3_native_light_key_still: how old an exact one may be (same model, same place to the bit)
constexpr uint64_t kExactKeepFrames = 300;

uint64_t ExactKey(uint32_t model, const float at[3]) {
  uint64_t key = uint64_t{model} * 0x9E3779B97F4A7C15ull;
  for (int i = 0; i < 3; ++i) {
    uint32_t bits;
    std::memcpy(&bits, &at[i], sizeof bits);
    key = (key ^ bits) * 0x100000001B3ull;
  }
  return key;
}

void KeepExact(const GameModelLight& light) {
  if (!light.model || !light.placed) return;
  if (g_exact.size() >= kMaxExact) {
    // [acct2-bro] 2026-11-29 those neither kept nor found for kModelLightFrames (a moving model's trail) or past
    // kExactKeepFrames first; then those not used in the last frame; all only if that isn't enough
    for (auto e = g_exact.begin(); e != g_exact.end();)
      e = e->second.used + kModelLightFrames < light.frame || e->second.light.frame + kExactKeepFrames < light.frame
              ? g_exact.erase(e)
              : std::next(e);
    if (g_exact.size() >= kMaxExact * 3 / 4) {
      for (auto e = g_exact.begin(); e != g_exact.end();)
        e = e->second.used + 1 < light.frame ? g_exact.erase(e) : std::next(e);
    }
    if (g_exact.size() >= kMaxExact) g_exact.clear();
  }
  Exact& x = g_exact[ExactKey(light.model, light.at)];
  x.light = light;
  x.used = std::max(x.used, light.frame);
}

int Every() { return REXCVAR_GET(cod3_debug_light_key); }
bool Armed() { return Every() > 0; }

// the count: what the old rule took (whose light: its address's or by place; the same model where it stands now,
// the same model moved, another model, not known), how old the light drawn was, and what the key took
enum Kind : int {
  kAsked,
  kOwnSame,
  kOwnMoved,
  kOwnOther,
  kOwnUnknown,
  kPlaceSame,
  kPlaceMoved,
  kPlaceOther,
  kPlaceUnknown,
  kNone,
  kAge0,      // the light drawn: kept in the frame drawn
  kAge1,      // ... one frame before
  kAgeOlder,  // ... two to four before
  kAgeAhead,  // ... in a later frame (the game ahead of the frame drawn)
  kKeySame,   // the key: kept for the same model at exactly its place
  kKeyNone,   // ... none: the draw takes its own light set's light
  kKeyNoSet,  // ... none, and the object has no light set either
  kKeyLost,   // ... none where the old rule took the same model's light
  kKeyMoved,  // [acct2-bro] 2026-11-29 ... the old rule's light, the same model's moved (cod3_native_light_key_moved)
  kKeyStill,  // [acct2-bro] 2026-11-29 ... the exact one, older than kModelLightFrames (cod3_native_light_key_still)
  kStillMid,  // ... of those, 5-15 frames old
  kStillOld,  // ... 16 or more
  kKinds
};
constexpr int kBands = 6;
const char* const kBandNames[kBands] = {"under 1000", "1000-2500", "2500-4000", "4000-6000", "6000 on", "unknown"};
std::atomic<uint64_t> g_counts[kBands][kKinds];
constexpr uint64_t kUnset = ~uint64_t{0};
std::atomic<uint64_t> g_since{kUnset};

int BandOf(const Now& now) {
  if (!now.placed || !limits::g_view_ok) return kBands - 1;
  float d2 = 0.0f;
  for (int i = 0; i < 3; ++i) d2 += (now.at[i] - limits::g_view[i]) * (now.at[i] - limits::g_view[i]);
  const float d = std::sqrt(d2);
  return d < 1000.0f ? 0 : d < 2500.0f ? 1 : d < 4000.0f ? 2 : d < 6000.0f ? 3 : 4;
}

int Whose(const GameModelLight* kept, bool by_place, const Now& now) {
  if (!kept) return kNone;
  const int first = by_place ? kPlaceSame : kOwnSame;
  if (!now.model || !kept->model || !now.placed || !kept->placed) return first + 3;
  if (kept->model != now.model) return first + 2;
  return std::memcmp(kept->at, now.at, sizeof kept->at) == 0 ? first : first + 1;
}

void Count(uint64_t frame, bool keyed, const Now& now, const GameModelLight* old_light, bool old_by_place,
           int key_kind, bool no_set, const GameModelLight* drawn) {
  std::atomic<uint64_t>* c = g_counts[BandOf(now)];
  const auto add = [c](int k) { c[k].fetch_add(1, std::memory_order_relaxed); };
  add(kAsked);
  add(Whose(old_light, old_by_place, now));
  if (drawn) {
    const uint64_t age = frame - drawn->frame;  // (wraps when kept after the frame drawn)
    add(drawn->frame > frame ? kAgeAhead : age == 0 ? kAge0 : age == 1 ? kAge1 : kAgeOlder);
  }
  add(key_kind);
  if (key_kind == kKeyStill && drawn) add(frame - drawn->frame <= 15 ? kStillMid : kStillOld);
  if (key_kind == kKeyNone && no_set) add(kKeyNoSet);
  if (key_kind == kKeyNone && old_light && now.model && old_light->model == now.model) add(kKeyLost);
  uint64_t since = g_since.load(std::memory_order_relaxed);
  if (since == kUnset) {
    g_since.compare_exchange_strong(since, frame, std::memory_order_relaxed);
    return;
  }
  if (frame < since + static_cast<uint64_t>(Every()) || !g_since.compare_exchange_strong(since, frame)) return;
  for (int b = 0; b < kBands; ++b) {
    uint64_t n[kKinds];
    for (int k = 0; k < kKinds; ++k) n[k] = g_counts[b][k].exchange(0, std::memory_order_relaxed);
    if (!n[kAsked]) continue;
    REXLOG_INFO("cod3: ngl side: light key frames {}-{} (key {}): eye distance {}: asked {}; the old rule took its "
                "address's: same {} moved {} other {} unknown {}, by place: same {} moved {} other {} unknown {}, "
                "none {}; drawn kept: this frame {}, 1 before {}, 2-4 before {}, after {}; the key: same {}, none {} "
                "({} without a light set; lost {}), moved {}, still {} (5-15 frames old {}, older {})",
                since, frame, keyed ? "on" : "off", kBandNames[b], n[kAsked], n[kOwnSame], n[kOwnMoved],
                n[kOwnOther], n[kOwnUnknown], n[kPlaceSame], n[kPlaceMoved], n[kPlaceOther], n[kPlaceUnknown],
                n[kNone], n[kAge0], n[kAge1], n[kAgeOlder], n[kAgeAhead], n[kKeySame], n[kKeyNone], n[kKeyNoSet],
                n[kKeyLost], n[kKeyMoved], n[kKeyStill], n[kStillMid], n[kStillOld]);
  }
}

// FindKeptLightNow's question (asked under its hold): the key's answer with cod3_native_light_key, else its own rule's
// (the copy below: keep the two in step); both rules answer while counted
bool Find(uint8_t* base, uint32_t object, uint64_t frame, const float* at,
          std::unordered_map<uint32_t, GameModelLight>::iterator it, GameModelLight& light, bool* by_place,
          bool* own_none) {
  const bool keyed = REXCVAR_GET(cod3_native_light_key), armed = Armed();
  const bool moved_ok = keyed && REXCVAR_GET(cod3_native_light_key_moved);  // [acct2-bro] 2026-11-29
  const bool still_ok = keyed && REXCVAR_GET(cod3_native_light_key_still);  // [acct2-bro] 2026-11-29
  const bool have = it != g_model_lights.end();
  const Now now = NowOf(base, object);
  // FindKeptLightNow's rule (rn43c, rn40j, rn77a), as it is there
  const GameModelLight* old_light = nullptr;
  bool old_by_place = false;
  if (!keyed || armed || moved_ok) {
    bool same_place = true;
    float here[3] = {};
    if (have && it->second.placed && REXCVAR_GET(cod3_debug_ngl_side_own_light_place) &&
        ObjectPlace(base, object, here)) {
      float distance = 0.0f;
      for (int i = 0; i < 3; ++i) distance += (it->second.at[i] - here[i]) * (it->second.at[i] - here[i]);
      const float reach = kKeptLightNear * updates::Reach(it->second.frame, frame);  // [acct2-bro] 2026-11-29 fk2
      same_place = distance <= reach * reach;
    }
    if (have && frame <= it->second.frame + kModelLightFrames && same_place) {
      old_light = &it->second;
    } else if (Reachable(at) && REXCVAR_GET(cod3_debug_ngl_side_light_by_place) && !g_kept_light_cells.empty()) {
      const uint32_t set = ObjectLightSet(base, object);
      bool best_same_set = false;
      float best_distance = kKeptLightNear * kKeptLightNear;
      const float widest = kKeptLightNear * updates::Widest(frame);  // [acct2-bro] 2026-11-29 fk2
      ForNearKeptLightCells(at, widest, [&](int64_t x, int64_t y, int64_t z) {
        const auto cell = g_kept_light_cells.find(KeptLightCellKey(x, y, z));
        if (cell == g_kept_light_cells.end()) return;
        for (int k = 0; k < kKeptLightsPerCell; ++k) {
          const GameModelLight& kept = cell->second.lights[k];
          if (!cell->second.objects[k] || !kept.placed || frame > kept.frame + kModelLightFrames) continue;
          float distance = 0.0f;
          for (int i = 0; i < 3; ++i) distance += (kept.at[i] - at[i]) * (kept.at[i] - at[i]);
          const float reach = kKeptLightNear * updates::Reach(kept.frame, frame);  // [acct2-bro] 2026-11-29 fk2
          if (!(distance <= reach * reach)) continue;
          const bool same_set = set != 0 && kept.set == set;
          if (old_light && (best_same_set && !same_set)) continue;
          if (old_light && best_same_set == same_set && distance >= best_distance) continue;
          old_light = &kept;
          best_same_set = same_set;
          best_distance = distance;
        }
      });
      old_by_place = old_light != nullptr;
    }
  }
  // the key: its own address's light when kept for the same model at exactly its place, else the index's (the newest
  // kept for the same model at exactly its place: its own, kept at another address), else none
  const GameModelLight* key_light = nullptr;
  bool key_by_place = false, no_set = false;
  int key_kind = kKeyNone;
  if (keyed || armed) {
    if (have && frame <= it->second.frame + kModelLightFrames && Same(it->second, now)) {
      key_light = &it->second;
      key_kind = kKeySame;
    } else if (now.model && now.placed) {
      const auto e = g_exact.find(ExactKey(now.model, now.at));
      const GameModelLight* x = e != g_exact.end() && Same(e->second.light, now) ? &e->second.light : nullptr;
      if (x) e->second.used = std::max(e->second.used, frame);  // [acct2-bro] 2026-11-29 asked for: kept
      if (x && frame <= x->frame + kModelLightFrames) {
        key_light = x;
        key_by_place = true;
        key_kind = kKeySame;
      } else if (x && still_ok && frame <= x->frame + kExactKeepFrames && x->frame <= frame) {
        // [acct2-bro] 2026-11-29 cod3_native_light_key_still: the newest kept for it here, older (the game hasn't
        // lit it again: its own block still holds that light)
        key_light = x;
        key_by_place = true;
        key_kind = kKeyStill;
      }
    }
    // [acct2-bro] 2026-11-29 cod3_native_light_key_moved: none exact, and the old rule's is the same model's, kept
    // within kKeptLightNear of where it stands now (checked here too, so the debug switches above can't widen it)
    float moved2 = kKeptLightNear * kKeptLightNear + 1.0f;
    float reach2 = kKeptLightNear * kKeptLightNear;  // [acct2-bro] 2026-11-29 fk2: wider by the game's updates
    if (!key_light && moved_ok && old_light && now.model && old_light->model == now.model && old_light->placed &&
        now.placed) {
      moved2 = 0.0f;
      for (int i = 0; i < 3; ++i) moved2 += (old_light->at[i] - now.at[i]) * (old_light->at[i] - now.at[i]);
      const float reach = kKeptLightNear * updates::Reach(old_light->frame, frame);
      reach2 = reach * reach;
    }
    if (!key_light && moved2 <= reach2) {
      key_light = old_light;
      key_by_place = old_by_place;
      key_kind = kKeyMoved;
    }
    if (!key_light && armed) no_set = ObjectLightSet(base, object) == 0;
  }
  const GameModelLight* taken = keyed ? key_light : old_light;
  if (by_place) *by_place = keyed ? key_by_place : old_by_place;
  if (own_none) *own_none = !have;
  if (armed) Count(frame, keyed, now, old_light, old_by_place, key_kind, no_set, taken);
  if (!taken) return false;
  light = *taken;
  return true;
}

}  // namespace lightkey

bool FindKeptLightNow(uint8_t* base, uint32_t object, uint64_t frame, const float* at, GameModelLight& light,
                      bool* by_place, bool* own_none) {
  if (by_place) *by_place = false;
  if (own_none) *own_none = false;
  const ModelLightLock lock(1);  // [acct2-bro] 2026-11-13 rn78a (was a lock_guard)
  const auto it = g_model_lights.find(object);
  // [acct2-bro] 2026-11-28 tents1128 lk: with cod3_native_light_key or cod3_debug_light_key, lightkey::Find answers
  // (the key, or this rule's copy there); with both off, this rule, as before
  if (REXCVAR_GET(cod3_native_light_key) || lightkey::Armed())
    return lightkey::Find(base, object, frame, at, it, light, by_place, own_none);
  // rn43c: and kept where the model stands now. Objects are made anew each frame and their addresses come round again
  // every few frames, so the light kept at its address may be another model's: rn43a's The Mace, a soldier's own
  // light kept two frames before at its address read 0.905 where his was 0.832, for one frame.
  // Both places are the objects' own (+0x30, ObjectPlace), as KeepModelLight keeps it.
  bool same_place = true;
  float here[3] = {};
  if (it != g_model_lights.end() && it->second.placed && REXCVAR_GET(cod3_debug_ngl_side_own_light_place) &&
      ObjectPlace(base, object, here)) {
    float distance = 0.0f;
    for (int i = 0; i < 3; ++i) distance += (it->second.at[i] - here[i]) * (it->second.at[i] - here[i]);
    same_place = distance <= kKeptLightNear * kKeptLightNear;
  }
  if (it != g_model_lights.end() && frame <= it->second.frame + kModelLightFrames && same_place) {
    light = it->second;
    return true;
  }
  if (own_none) *own_none = it == g_model_lights.end();  // else its own was too old
  if (!at || !REXCVAR_GET(cod3_debug_ngl_side_light_by_place) || g_kept_light_cells.empty() ||
      !std::isfinite(at[0] + at[1] + at[2]) || std::fabs(at[0]) > 1.0e6f || std::fabs(at[1]) > 1.0e6f ||
      std::fabs(at[2]) > 1.0e6f)
    return false;
  const uint32_t set = ObjectLightSet(base, object);
  const GameModelLight* best = nullptr;
  bool best_same_set = false;
  float best_distance = kKeptLightNear * kKeptLightNear;
  // [acct2-bro] 2026-11-13 rn77a: only the cells that can hold a place within reach (was the 27 around at's own)
  ForNearKeptLightCells(at, [&](int64_t x, int64_t y, int64_t z) {
    const auto cell = g_kept_light_cells.find(KeptLightCellKey(x, y, z));
    if (cell == g_kept_light_cells.end()) return;
    for (int k = 0; k < kKeptLightsPerCell; ++k) {
      const GameModelLight& kept = cell->second.lights[k];
      if (!cell->second.objects[k] || !kept.placed || frame > kept.frame + kModelLightFrames) continue;
      float distance = 0.0f;
      for (int i = 0; i < 3; ++i) distance += (kept.at[i] - at[i]) * (kept.at[i] - at[i]);
      if (!(distance <= kKeptLightNear * kKeptLightNear)) continue;
      const bool same_set = set != 0 && kept.set == set;
      if (best && (best_same_set && !same_set)) continue;
      if (best && best_same_set == same_set && distance >= best_distance) continue;
      best = &kept;
      best_same_set = same_set;
      best_distance = distance;
    }
  });
  if (!best) return false;
  light = *best;
  if (by_place) *by_place = true;
  return true;
}

// [acct2-bro] 2026-11-13 rn77c: FindKeptLightNow's answer for an object and a place (or none), kept for the rest of
// the frame on the thread that asked: a model's parts ask for the same object at the same place, each at its first
// pass value (DrawnValue) and again for its light (GameLightFor). A new frame starts the table again.
struct KeptLightAnswer {
  uint32_t object = 0;  // what it was asked for (checked: two keys could meet)
  bool has_at = false;
  float at[3] = {};
  bool found = false, by_place = false, own_none = false;
  GameModelLight light;
};
struct KeptLightAnswers {
  uint64_t frame = ~uint64_t{0};
  std::unordered_map<uint64_t, KeptLightAnswer> answers;
};
thread_local KeptLightAnswers t_kept_light_answers;
uint64_t KeptLightAnswerKey(uint32_t object, const float* at) {
  uint64_t key = uint64_t{object} * 0x9E3779B97F4A7C15ull;
  for (int i = 0; at && i < 3; ++i) {
    uint32_t bits;
    std::memcpy(&bits, &at[i], sizeof bits);
    key = (key ^ bits) * 0x100000001B3ull;
  }
  return at ? key : key ^ 0xA5A5A5A5u;
}
bool FindKeptLight(uint8_t* base, uint32_t object, uint64_t frame, const float* at, GameModelLight& light,
                   bool* by_place, bool* own_none) {
  const HelperLap helper_lap(1);  // [acct2-bro] 2026-11-13 rn76a (debug)
  KeptLightAnswers& kept = t_kept_light_answers;
  if (kept.frame != frame) {
    kept.frame = frame;
    kept.answers.clear();
  }
  const uint64_t key = KeptLightAnswerKey(object, at);
  auto found = kept.answers.find(key);
  const bool same = found != kept.answers.end() && found->second.object == object &&
                    found->second.has_at == (at != nullptr) &&
                    (!at || std::memcmp(found->second.at, at, sizeof found->second.at) == 0);
  if (!same) {
    KeptLightAnswer answer;
    answer.object = object;
    answer.has_at = at != nullptr;
    if (at) std::memcpy(answer.at, at, sizeof answer.at);
    answer.found = FindKeptLightNow(base, object, frame, at, answer.light, &answer.by_place, &answer.own_none);
    found = kept.answers.insert_or_assign(key, answer).first;
  }
  const KeptLightAnswer& answer = found->second;
  if (by_place) *by_place = answer.by_place;
  if (own_none) *own_none = answer.own_none;
  if (answer.found) light = answer.light;
  return answer.found;
}

// [rexglue-native thread2] 2026-12-01 fix A phase 1: GameLightFor's second half on its own, so the light made at take
// time (takelight::Take) and the light kept from the render job (GameLightFor, cod3_ngl_model_light "old") go onto
// the draw the same way: the nine rows turned from the object's space into the world's, and the nearest point light.
// False (the draw keeps the light it has) when the world matrix has a row of no length.
bool ApplyModelLight(const GameModelLight& light, ngl_vk_mesh_draw& d) {
  double r[3][3];
  for (int i = 0; i < 3; ++i) {
    const double length = std::sqrt(double{d.world[4 * i]} * d.world[4 * i] +
                                    double{d.world[4 * i + 1]} * d.world[4 * i + 1] +
                                    double{d.world[4 * i + 2]} * d.world[4 * i + 2]);
    if (!(length > 1e-6)) return false;
    for (int j = 0; j < 3; ++j) r[i][j] = d.world[4 * i + j] / length;
  }
  for (int c = 0; c < 3; ++c) {  // red, green, blue
    const float(&w)[9][3] = light.rows;
    const double m[3][3] = {{w[0][c], 0.5 * w[3][c], 0.5 * w[5][c]},
                            {0.5 * w[3][c], w[1][c], 0.5 * w[4][c]},
                            {0.5 * w[5][c], 0.5 * w[4][c], w[2][c]}};
    const double b[3] = {w[6][c], w[7][c], w[8][c]};
    double turned[3][3] = {}, along[3] = {};
    for (int i = 0; i < 3; ++i) {
      for (int l = 0; l < 3; ++l) {
        for (int j = 0; j < 3; ++j) {
          for (int k = 0; k < 3; ++k) turned[i][l] += r[i][j] * m[j][k] * r[l][k];
        }
      }
      for (int j = 0; j < 3; ++j) along[i] += r[i][j] * b[j];
    }
    d.irradiance[0][c] = static_cast<float>(turned[0][0]);
    d.irradiance[1][c] = static_cast<float>(turned[1][1]);
    d.irradiance[2][c] = static_cast<float>(turned[2][2]);
    d.irradiance[3][c] = static_cast<float>(2.0 * turned[0][1]);
    d.irradiance[4][c] = static_cast<float>(2.0 * turned[1][2]);
    d.irradiance[5][c] = static_cast<float>(2.0 * turned[2][0]);
    for (int i = 0; i < 3; ++i) d.irradiance[6 + i][c] = static_cast<float>(along[i]);
  }
  d.irradiance_rows = 9;
  d.extra_light_count = 0;
  d.light_saturate = 0;  // the per-pixel shaders don't hold the light to 1
  d.point_light_count = 0;
  if (light.point[3] > 0.0f) {  // the models' shaders take the nearest one (LIGHT_POSITION1)
    std::memcpy(d.point_light[0], light.point, sizeof light.point);
    d.point_light[0][7] = 0.0f;
    d.point_light_count = 1;
  }
  return true;
}

// [split-sky] 2026-12-22: a draw whose corners already carry its whole light, as the game's old simple classes are lit
// (cdSimple: mounted guns, parts of vehicles, props; cdSimpleUVAnim: tank treads; cdPropeller). It hands the renderer
// no lights of its own. Every model is first given its lights (ApplyModelLight), these too; ngl_vk keeps a draw's
// first light in the same four numbers of its slot as a cdSimple draw's fog color, and the light wins. So near a shot
// the gun was mixed with the light's place instead of the fog color: one solid color, or black, for that moment.
class CornerLitDraw {
 public:
  explicit CornerLitDraw(ngl_vk_mesh_draw& draw) : draw_(draw) {}

  void TakeBackOwnLights() {
    draw_.irradiance_rows = 0;
    draw_.extra_light_count = 0;
    draw_.point_light_count = 0;
    draw_.light_saturate = 0;
  }

 private:
  ngl_vk_mesh_draw& draw_;
};

bool GameLightFor(uint8_t* base, uint32_t object, uint64_t frame, ngl_vk_mesh_draw& d, bool* by_place,
                  bool* own_none, uint64_t* kept_frame = nullptr, GameModelLight* taken = nullptr) {
  GameModelLight light;
  if (kept_frame) *kept_frame = 0;
  if (taken) *taken = GameModelLight{};
  const float at[3] = {d.world[12], d.world[13], d.world[14]};
  if (!FindKeptLight(base, object, frame, at, light, by_place, own_none)) return false;
  if (kept_frame) *kept_frame = light.frame;
  if (taken) *taken = light;
  return ApplyModelLight(light, d);
}

// [rexglue-native thread2] 2026-12-01 fix A phase 1 (thread2 flicker1130/FIX-A.md, fixa-p1/README.md): each lit
// model's light made at take time, from its own list, per object and per view, by the port of the game's own
// function (0x82142360 with 0x82150F18 and 0x82150210: model_light.cpp, bit-equal to the game on 609,467 calls in
// phase 0). Before, the native draw took the light the game's render job had last handed its object, which for list
// N is list N-1's, found again by object address, place or model (KeepModelLight, GameLightFor and the keeps behind
// them): a model whose object came round at a new address, or moved, or whose keep was too old, was lit by another
// path for one frame (ROOT-CAUSE.md row 2). Here nothing is kept between frames and nothing is counted in frames:
// the object, its sets and their lights are list N's own (its frame arena half, which the game doesn't reuse until
// list N+2). Only a light's data record outside that arena is read as it is at take time (FIX-A.md section 1).
//
// Runs on the thread that builds the frame (the worker, or the game's thread with drawn_list or the worker off), the
// same thread and moment as GameLightFor did. Fixed tables only: no allocation per draw or per frame.
// rn66d, rn66e: defined beside SimpleNodeLights; a kind 3 light's data lives in the image's globals
bool SetLightReadable(uint32_t address);

// [clock-effects-audit] 2026-12-22: the memory a light set's nodes and their data are kept in, for the readers that
// follow the active light list (the bullet marks', cdWorld's moving lights, cdSimple's light record).
// Root cause it removes: those readers (12-07 and 12-08, never run until this lane's rows) asked Readable(), which
// knows physical memory, the move's memory and the image up to kImageEnd. A set light's data is also kept in the
// program's own globals past kImageEnd (the scene's sun: rn66e, b41's log) and on the heap, so every "simple" model
// with an active light was left out ("an active light whose data can't be read": 907 nodes in one 3-player run,
// proof/fields/linux/split-linux-3p-60-all), and the bullet marks' lights were dropped without a word.
// SetLightReadable is the check the take-light code has used for the same nodes since 11-13.
// Not covered: a light whose memory the guest itself has not mapped is still refused (the game would fault there).
class SetLightMemory {
 public:
  // Whether the bytes [first, first + bytes) can be read: asked for the first word and the last word's address.
  static bool IsReadable(uint32_t first, uint32_t bytes) {
    return Pointer(first) && bytes > 0 && SetLightReadable(first) && SetLightReadable((first + bytes - 1) & ~3u);
  }

  // lvx from a light's node or data: the 16 bytes at the address with its low four bits dropped.
  static bool ReadVector(uint8_t* base, uint32_t at, float out[4]) {
    at &= ~0xFu;
    if (!IsReadable(at, 16)) return false;
    for (uint32_t k = 0; k < 4; ++k) out[k] = g::ReadF32(base, at + 4 * k);
    return true;
  }
};

namespace takelight {

// One view (scene) of the list being taken: what the port reads per scene, and the view's own sun for the draws
// whose node has no sun of its own (#16 g_sun, #17 common_sun: a last writer and a vote across every view before).
struct ViewSlot {
  uint32_t scene = 0;
  Sun sun;  // ok false when its default set has no sun
  cod3::modellight::ViewLights lights{};
};
// kMaxScenes is TakeScene's own limit, so every scene of a list has a slot.
std::array<ViewSlot, kMaxScenes> g_views;
uint32_t g_view_count = 0;
float g_shadow_way[3] = {0.0f, 0.0f, -1.0f};  // #18: the world view's sun, for the native sun shadow
bool g_shadow_way_known = false;

namespace ml = cod3::modellight;
// [rexglue-native thread2] 2026-12-01 tr8 (as fixa-a2's landing): the model light's addresses in this program;
// cod3mp's twin 0x8215A118 is the campaign's function with other addresses (fixa-p1/MP-DIFF.md), proven by the parity
// hooks (ngl_census.cpp) before "game" becomes cod3mp's default
#if defined(COD3_MP)
const ml::Addresses& kLightAddresses = ml::kMultiplayer;
#else
const ml::Addresses& kLightAddresses = ml::kCampaign;
#endif
constexpr uint32_t kViewDefaultSet = 0x36C;  // scene +0x36C: the light set 0x82150F18 falls back to (kSceneLightSet)
constexpr uint32_t kSunKind = 3;             // 0x82150210's kind 3: the scene's sun (rn66e: data in the image)
constexpr uint32_t kSunWay = 0x40;           // a kind 3's way (the way it travels, as a kind 1's +0x00), rn66c
constexpr uint32_t kSunColor = 0x50;         // and its color
constexpr double kReportSeconds = 1.0;
constexpr int kUnportedDetails = 8;          // unported draws logged in full, a run

std::once_flag g_constants_once;
ml::Constants g_constants;
bool g_constants_ok = false;
ml::Globals g_globals;  // read once per take (BeginTake): the game writes none of them while it draws

// Counted for the tracer and the once-a-second line: draws lit here, results the port marks unported (never
// expected; the draw then keeps the light set's light it already has), results with a value that isn't a number,
// and the port's errors by kind (ml::Error).
struct Counts {
  LogCount taken, unported, not_numbers, no_view;
  LogCount errors[ml::kErrorKinds];
};
Counts g_counts;
std::chrono::steady_clock::time_point g_last_report{};
std::atomic<int> g_unported_shown{0};

float ImageFloat(const ml::Block& block, uint32_t offset) {
  const uint8_t* p = block.image + offset;  // guest byte order
  const uint32_t bits = uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | uint32_t{p[3]};
  float value;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

// A view's sun: the first kind 3 light of its default set in any group (the scene has one sun), else its first
// kind 1 (a set made by cdSimpleInstance carries its sun as a directional light, 0x82150A88). The ambient is the
// set's own (+0x60), as ObjectSun reads a set's.
Sun ViewSunOf(uint8_t* base, uint32_t set) {
  Sun sun;
  if (!Pointer(set) || !Readable(set + kLightSetAmbient + 12)) return sun;
  for (uint32_t i = 0; i < 3; ++i) sun.ambient[i] = g::ReadF32(base, set + kLightSetAmbient + 4 * i);
  uint32_t way_at = 0, color_at = 0;
  bool found_sun = false;
  for (uint32_t group = 0; group < kLightGroups && !found_sun; ++group) {
    uint32_t light = g::ReadU32(base, set + 4 * group);
    for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData) && n < kMaxSetLights;
         light = g::ReadU32(base, light + 4 * group), ++n) {
      const uint32_t kind = g::ReadU32(base, light + kLightKind), data = g::ReadU32(base, light + kLightData);
      if (!Pointer(data)) continue;
      if (kind == kSunKind) {
        way_at = data + kSunWay;
        color_at = data + kSunColor;
        found_sun = true;
        break;
      }
      if (kind == kLightDirectional && !way_at) {  // used only if no kind 3 comes in any group
        way_at = data;
        color_at = data + 0x10;
      }
    }
  }
  if (!way_at || !SetLightReadable(way_at + 8) || !SetLightReadable(color_at + 8)) return sun;
  float length = 0.0f;
  bool numbers = true;
  for (uint32_t i = 0; i < 3; ++i) {
    sun.direction[i] = g::ReadF32(base, way_at + 4 * i);
    sun.color[i] = g::ReadF32(base, color_at + 4 * i);
    numbers = numbers && std::isfinite(sun.direction[i]) && std::isfinite(sun.color[i]) && sun.color[i] >= 0.0f &&
              sun.color[i] <= kSunColorMost;
    length += sun.direction[i] * sun.direction[i];
  }
  if (!numbers || !(length > 1e-8f)) return Sun{};
  for (float& v : sun.direction) v /= std::sqrt(length);
  sun.ok = true;
  return sun;
}

// The slot of a scene in this take, filled at its first use. Linear in the take's scenes (a few in play; at most
// kMaxScenes).
ViewSlot* SlotFor(uint8_t* base, uint32_t scene) {
  for (uint32_t k = 0; k < g_view_count; ++k) {
    if (g_views[k].scene == scene) return &g_views[k];
  }
  if (g_view_count == g_views.size() || !Pointer(scene) || !Readable(scene + 0x370)) return nullptr;
  ViewSlot& slot = g_views[g_view_count];
  slot = ViewSlot{};
  slot.scene = scene;
  slot.lights.scene = scene;  // the solid's own scene: the game's current scene at its call is this one (rn25c)
  slot.lights.default_set = g::ReadU32(base, scene + kViewDefaultSet);
  slot.sun = ViewSunOf(base, slot.lights.default_set);
  ++g_view_count;
  return &slot;
}
// Fills the slots of all these solids' scenes, so that SlotFor only reads while several threads make them.
void ReadViews(uint8_t* base, const std::vector<Solid>& solids) {
  uint32_t last = 0;
  for (const Solid& s : solids) {
    if (s.scene != last) SlotFor(base, s.scene);
    last = s.scene;
  }
}

// At the top of SolidDraws: a new take. The views are filled as their draws come; the globals are read once.
void BeginTake(uint8_t* base, uint32_t world_scene, bool from_game) {
  g_view_count = 0;
  g_shadow_way_known = false;
  if (!from_game) return;
  const ml::GuestView view{base};
  std::call_once(g_constants_once, [&] { g_constants_ok = ml::LoadConstants(view, kLightAddresses, &g_constants); });
  ml::LoadGlobals(view, kLightAddresses, &g_globals);
  if (const ViewSlot* world = world_scene ? SlotFor(base, world_scene) : nullptr; world && world->sun.ok) {
    std::memcpy(g_shadow_way, world->sun.direction, sizeof g_shadow_way);
    g_shadow_way_known = true;
  }
  const auto now = std::chrono::steady_clock::now();
  if (REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0 &&
      std::chrono::duration<double>(now - g_last_report).count() >= kReportSeconds) {
    g_last_report = now;
    REXLOG_INFO("cod3: model light take: lit {} draws from their own list; unported {}, not numbers {}, no view {}; "
                "errors: no set {}, group {}, too many {}, walk {}, null data {}, permute {}",
                g_counts.taken.Value(), g_counts.unported.Value(), g_counts.not_numbers.Value(),
                g_counts.no_view.Value(), g_counts.errors[0].Value(), g_counts.errors[1].Value(),
                g_counts.errors[2].Value(), g_counts.errors[3].Value(), g_counts.errors[4].Value(),
                g_counts.errors[5].Value());
  }
}

// #16, #17: the sun of a draw whose node has none, from its own view (a Sun that isn't ok when the view has none)
const Sun& ViewSun(uint8_t* base, uint32_t scene) {
  static const Sun kNone;
  const ViewSlot* slot = SlotFor(base, scene);
  return slot ? slot->sun : kNone;
}

// One draw's light, made once: the front scene's light (A2) and the irradiance (side184) read the same block.
struct OwnLight {
  bool tried = false, ok = false;
  bool ported = false;  // A2: Compute made the block (ok also needs its numbers); the pass values read the block
  ml::Block block;
  GameModelLight light;
};

// The light the game would hand (object, surface) in this scene's view: what 0x82142360 writes for it, made from list
// N's inputs, as a GameModelLight (KeepModelLight's reading of the game's block, without its "all zero is no light":
// a dark object is dark in the game too). False when the port marks the result unported or a value isn't a number;
// both are counted and expected to stay 0.
bool Take(uint8_t* base, uint32_t scene, uint32_t object, uint32_t surface, uint64_t frame, OwnLight& own) {
  if (own.tried) return own.ok;
  own.tried = true;
  const ViewSlot* slot = SlotFor(base, scene);
  if (!slot || !g_constants_ok) {
    ++g_counts.no_view;
    return false;
  }
  const ml::GuestView view{base};
  const bool ported = ml::Compute(view, {object, surface}, slot->lights, g_constants, g_globals, &own.block);
  own.ported = ported;
  for (int e = 0; e < ml::kErrorKinds; ++e) g_counts.errors[e] += (own.block.errors >> e) & 1;
  if (!ported) {
    ++g_counts.unported;
    if (g_unported_shown.fetch_add(1, std::memory_order_relaxed) < kUnportedDetails) {
      REXLOG_INFO("cod3: model light take: unported: object {:08X} surface {:08X} scene {:08X} set {:08X} group {} "
                  "kept {} errors {:02X}", object, surface, scene, own.block.set, own.block.group, own.block.kept,
                  own.block.errors);
    }
    return false;
  }
  GameModelLight& light = own.light;
  light = GameModelLight{};
  bool numbers = true;
  for (uint32_t r = 0; r < 9; ++r) {
    for (uint32_t c = 0; c < 3; ++c) {
      light.rows[r][c] = ImageFloat(own.block, ml::kQuadwordsOffset + 16 * r + 4 * c);
      numbers = numbers && std::isfinite(light.rows[r][c]);
    }
  }
  if (!numbers) {
    ++g_counts.not_numbers;
    return false;
  }
  // the nearest point light (row 1: +0x30 its color, +0x40 its place, +0x50 1 / its range), only when the game
  // found one; ngl_vk takes place, 1 / range, color
  if (own.block.flags & ml::kPoint1) {
    for (uint32_t i = 0; i < 3; ++i) {
      light.point[i] = ImageFloat(own.block, 0x40 + 4 * i);
      light.point[4 + i] = ImageFloat(own.block, 0x30 + 4 * i);
    }
    light.point[3] = ImageFloat(own.block, 0x50);
    bool point = true;
    for (float v : light.point) point = point && std::isfinite(v);
    if (!point || !(light.point[3] > 0.0f) || !(light.point[4] + light.point[5] + light.point[6] > 0.0f)) {
      for (float& v : light.point) v = 0.0f;  // as KeepModelLight: a point ngl_vk can't draw is none
    }
  }
  {  // the main light (+0x00 its color, +0x10 its way), as KeepModelLight reads it for the model sun
    bool main_numbers = true;
    float way_length = 0.0f;
    for (uint32_t i = 0; i < 3; ++i) {
      light.main_color[i] = ImageFloat(own.block, 4 * i);
      light.main_way[i] = ImageFloat(own.block, 0x10 + 4 * i);
      main_numbers = main_numbers && std::isfinite(light.main_color[i]) && std::isfinite(light.main_way[i]) &&
                     light.main_color[i] >= 0.0f && light.main_color[i] <= kSunColorMost;
      way_length += light.main_way[i] * light.main_way[i];
    }
    light.main = main_numbers && std::isfinite(way_length) && way_length > 1e-8f;
  }
  light.frame = frame;
  light.object = object;
  light.set = own.block.set;
  light.placed = ObjectPlace(base, object, light.at);
  ++g_counts.taken;
  own.ok = true;
  return true;
}

// A2: the front scene's light (the gun, the arms) from the same block, as OnDraw read it from the game's block at
// the gun's draw: the main light's color and way, and the mean of the rows xx, yy, zz as the ambient.
bool FrontFrom(const OwnLight& own, FrontLight& front) {
  if (!own.ok) return false;
  for (uint32_t i = 0; i < 3; ++i) {
    front.color[i] = own.light.main_color[i];
    front.way[i] = own.light.main_way[i];
    front.ambient[i] = (own.light.rows[0][i] + own.light.rows[1][i] + own.light.rows[2][i]) / 3.0f;
    if (!std::isfinite(front.color[i]) || !std::isfinite(front.way[i]) || !std::isfinite(front.ambient[i])) {
      return false;
    }
  }
  return true;
}

// [rexglue-native thread2 helper impactmark] 2026-12-07: the active light list 0x82150F18 makes for this object in
// this scene's view, as cdDynamicDecal's Render 0x820D6928 walks it right after calling it (the set's +0x20 chain,
// the first four nodes; cod3mp's 0x820E8A08 the same): model_light's port of the same filter walk (Compute; its
// light is not used, only its active_nodes). The constants and this take's globals are read here, so the marks have
// their lights with any model light source (the take's from_game or not). Reads guest memory only. Returns how many nodes it wrote.
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: set_out (when given) receives the light set the walk
// used (the game's [0x82912CC4] after 0x82150F18 [cod3mp [0x82A8FBD4]]: the object's own set or its scene's +0x36C),
// 0 when nothing was walked; 0x82150498 reads that set's +0x60 ambient.
uint32_t ActiveLightNodes(uint8_t* base, uint32_t scene, uint32_t object, uint32_t place, uint32_t* nodes,
                          uint32_t max, uint32_t* set_out = nullptr) {
  if (set_out) *set_out = 0;
  const ViewSlot* slot = SlotFor(base, scene);
  if (!slot) return 0;
  const ml::GuestView view{base};
  std::call_once(g_constants_once, [&] { g_constants_ok = ml::LoadConstants(view, kLightAddresses, &g_constants); });
  if (!g_constants_ok) return 0;
  ml::Globals globals;
  ml::LoadGlobals(view, kLightAddresses, &globals);
  ml::Block block;
  ml::Compute(view, {object, place}, slot->lights, g_constants, globals, &block);  // false: its light is unported;
  // the walk (kept, active_nodes) is still the game's, and a walk error leaves kept 0
  if (set_out) *set_out = block.set;
  const uint32_t count = std::min({block.kept, max, static_cast<uint32_t>(ml::kRecordedKinds)});
  for (uint32_t i = 0; i < count; ++i) nodes[i] = block.active_nodes[i];
  return count;
}

}  // namespace takelight

// (OnListSend's count of the game's list sends: the take's list number, for the sun walk's carry)
extern std::atomic<uint64_t> g_list_sends;

// [rexglue-native thread2] 2026-12-01 fix A phase A2 (thread2 flicker1130/fixa-a2/A2.md): each lit draw's pass values
// made at take time, from its own list, by the game's per-pass fill itself (0x82142F20; cod3mp 0x8215ACD8), run on
// the port's own memory (pass_values.cpp, pass_fill.inc). The fill writes a shader state's value block for each
// object it draws and the states are shared, so a block read later holds whichever object the game's render job
// filled it for last. Here each draw's values are what the fill writes for that draw: list N's object, scene and
// model light (the Block takelight::Take made for the same draw), and the game's kept sun record as it stands at that
// draw. Nothing is kept between frames but that record's value at the end of a take.
//
// The kept sun record (0x82911238; cod3mp 0x82A8E148, A2.md section 3): the model light stores the data of the sun
// it finds there, and only shadow setup and shutdown clear it (0x82419098, 0x824171A0; cod3mp 0x82430E70,
// 0x8242F208), so at any call it holds the sun the latest earlier call in the game's draw order found. BeginTake
// walks the take's solids in the game's own order (TakeScene's: the scenes, then each scene's node lists, the batches
// of 0x82143F70 in their chain order) and gives each its value before its call; the walk starts from where the take
// before ended (the list before, in the same order), or from the record itself when there was no such take or a
// reset came between (OnSunRecordReset). One walk per take, every view in it, no allocation once the room has grown.
//
// The batch head's surface (0x82143F70's batched calls at 0x82144364 and 0x8214443C pass the head node's surface
// with each node's object): BeginTake passes the head's, found the way 0x82144D40 tests a node against the head.
namespace takepass {
namespace ml = cod3::modellight;
namespace pv = cod3::passvalues;

constexpr uint32_t kNodeChainNext = 0x04;  // 0x82143F70's batch chain: node +4

// Per solid of the take (its index in the census): the kept sun record before its fill, and the fill's surface.
std::vector<uint32_t> g_sun_before;
std::vector<uint32_t> g_fill_surface;
// [rexglue-native thread2] 2026-12-15 solids: and the kept sun record after the solid's own model light, kSunUnsure
// when the walk can't promise it (SunWords then runs the fill)
std::vector<uint32_t> g_sun_after;
constexpr uint32_t kSunUnsure = ~0u;
std::atomic<uint64_t> g_sun_quick{0}, g_sun_quick_checked{0}, g_sun_quick_differs{0};
// Where the last take's walk ended, the list it was, and the resets seen then
uint32_t g_sun_carry = 0;
bool g_carry_ok = false;
uint64_t g_carry_list = 0;
uint32_t g_carry_epoch = 0;
std::atomic<uint32_t> g_reset_epoch{0};

// 0x82144D40's test of a node against its batch's head, without its last term (the head material's +0x2C is the
// empty list 0x829111C4): words +0x00, +0x10 (the surface), +0x14, +0x18 and +0x1C equal. The term left out only
// decides whether the node is its own head; either way the surface the fill gets is the node's own word +0x10.
bool BatchesWith(uint8_t* base, uint32_t head, uint32_t node) {
  for (uint32_t at : {0x00u, 0x10u, 0x14u, 0x18u, 0x1Cu}) {
    if (g::ReadU32(base, head + at) != g::ReadU32(base, node + at)) return false;
  }
  return true;
}

void OnSunRecordReset() { g_reset_epoch.fetch_add(1, std::memory_order_relaxed); }

// The walk's parity (cod3_debug_pass_values_parity, ngl_census.cpp): the parity hook asks, for the fill calls it
// checks, whether the kept sun record the game has before its call is the one this walk gave that (object, state).
// A fixed table made once (65,536 places, the latest take's notes over older ones); written by the take's thread,
// read by the render job's, each place's key published last. A repeat call of the same draw in one list (the second
// draw 0x82156810 makes) is counted as a repeat, not compared: the walk gives each draw its first call's value.
struct SunNote {
  std::atomic<uint64_t> key{0};  // object << 32 | state (0: empty)
  std::atomic<uint32_t> sun{0};
  std::atomic<uint32_t> list{0};
  std::atomic<uint32_t> checked_list{0};
};
constexpr uint32_t kSunNotes = 65536;
SunNote g_sun_notes[kSunNotes];
std::atomic<uint64_t> g_sun_checked{0}, g_sun_differs{0}, g_sun_unnoted{0}, g_sun_repeats{0};
SunNote& SunNoteFor(uint64_t key) { return g_sun_notes[(key * 0x9E3779B97F4A7C15ull) >> 48]; }
void NoteSun(uint32_t object, uint32_t state, uint32_t sun, uint64_t list) {
  if (REXCVAR_GET(cod3_debug_pass_values_parity) <= 0) return;
  const uint64_t key = uint64_t{object} << 32 | state;
  SunNote& n = SunNoteFor(key);
  n.key.store(0, std::memory_order_relaxed);
  n.sun.store(sun, std::memory_order_relaxed);
  n.list.store(static_cast<uint32_t>(list), std::memory_order_relaxed);
  n.checked_list.store(0, std::memory_order_relaxed);
  n.key.store(key, std::memory_order_release);
}
void CheckSunBefore(uint32_t object, uint32_t state, uint32_t game_sun) {
  const uint64_t key = uint64_t{object} << 32 | state;
  SunNote& n = SunNoteFor(key);
  if (n.key.load(std::memory_order_acquire) != key) {
    g_sun_unnoted.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const uint32_t sun = n.sun.load(std::memory_order_relaxed), list = n.list.load(std::memory_order_relaxed);
  if (n.key.load(std::memory_order_acquire) != key) {
    g_sun_unnoted.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (n.checked_list.exchange(list, std::memory_order_relaxed) == list) {
    g_sun_repeats.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  g_sun_checked.fetch_add(1, std::memory_order_relaxed);
  if (sun != game_sun) g_sun_differs.fetch_add(1, std::memory_order_relaxed);
}

// For the once-a-second take line (cod3_debug_ngl_side_flicker), totals over the whole run (the tr8 proof's
// counts, A2.md section 6): draws whose values were made, reads by answer and by the parameter code that wrote them
// (which codes the native readers really take), refused reads by code (expected 0: the bone ring is never read),
// and walks that started over from the record itself.
struct Counts {
  LogCount made, unported, reseeded;
  LogCount all, partly, none, refused;
  LogCount material;  // of none: the draw's material's own constants
  static constexpr uint32_t kBlockRows = 0x100;
  LogCount left_in_block[kBlockRows];  // of none, by row of 16 bytes: what an earlier draw left in the shader's block
  LogCount read_by_code[128], refused_by_code[128];
  LogCount errors[pv::kErrorKinds];
};
Counts g_counts;
std::chrono::steady_clock::time_point g_last_report{};
uint8_t* g_base_for_codes = nullptr;
uint32_t CodeAt(const pv::Values& values, uint32_t address) {
  const uint32_t entry = values.memory.EntryAt(address);
  return entry && g_base_for_codes ? g::ReadU32(g_base_for_codes, entry + 0x10) & 127 : 0;
}
void TakeLine() {
  const auto now = std::chrono::steady_clock::now();
  if (REXCVAR_GET(cod3_debug_ngl_side_flicker) <= 0 ||
      std::chrono::duration<double>(now - g_last_report).count() < 1.0) {
    return;
  }
  g_last_report = now;
  char codes[512];
  int used = 0;
  codes[0] = 0;
  for (int c = 0; c < 128 && used < int(sizeof codes) - 32; ++c) {
    if (g_counts.read_by_code[c].Value() || g_counts.refused_by_code[c].Value()) {
      used += std::snprintf(codes + used, sizeof codes - used, " %02X:%llu/%llu", c,
                            static_cast<unsigned long long>(g_counts.read_by_code[c].Value()),
                            static_cast<unsigned long long>(g_counts.refused_by_code[c].Value()));
    }
  }
  REXLOG_INFO("cod3: pass values take: made {} draws, unported {}; reads: all {}, partly {}, the block's own {} "
              "(the material's {}), refused {}; by code (read/refused):{}; walks started over {}; walk parity: checked {}, differs {}, "
              "not noted {}, repeats {}; errors: light {}, light inputs {}, stale stack {}, memory full {}; quick sun "
              "values {}, checked {}, differ {}",
              g_counts.made.Value(), g_counts.unported.Value(), g_counts.all.Value(), g_counts.partly.Value(),
              g_counts.none.Value(), g_counts.material.Value(), g_counts.refused.Value(),
              used ? codes : " none", g_counts.reseeded.Value(), g_sun_checked.load(), g_sun_differs.load(),
              g_sun_unnoted.load(), g_sun_repeats.load(), g_counts.errors[0].Value(), g_counts.errors[1].Value(),
              g_counts.errors[2].Value(), g_counts.errors[3].Value(), g_sun_quick.load(), g_sun_quick_checked.load(),
              g_sun_quick_differs.load());
  std::string rows;
  for (uint32_t row = 0; row < Counts::kBlockRows; ++row) {
    if (const uint64_t reads = g_counts.left_in_block[row].Value()) rows += fmt::format(" +{:03X}:{}", 16 * row, reads);
  }
  REXLOG_INFO("cod3: pass values take: read as an earlier draw left them in the block, by row:{}",
              rows.empty() ? " none" : rows);
}


// [rexglue-native thread2] 2026-12-15 solids at the send: the record as the list send found it, the last list's job done
// and this one's not queued. A take that runs beside its own list's job starts over from this, not from the record.
struct SunSeed {
  bool have = false;
  uint32_t record = 0;
};
SunSeed g_sun_seed;  // set at the list send, the worker idle
void NoteSunSeed(uint8_t* base, bool beside_the_job) {
  g_sun_seed = beside_the_job ? SunSeed{true, g::ReadU32(base, pv::kProgram.sun_record)} : SunSeed{};
}
// Where the last take's walk ended, to take one list twice (the early solids' check)
struct SunCarry {
  uint32_t sun = g_sun_carry;
  bool ok = g_carry_ok;
  uint64_t list = g_carry_list;
  uint32_t epoch = g_carry_epoch;
  void PutBack() const {
    g_sun_carry = sun;
    g_carry_ok = ok;
    g_carry_list = list;
    g_carry_epoch = epoch;
  }
};
void BeginTake(uint8_t* base, const std::vector<Solid>& solids, uint64_t list) {
  const ml::GuestView view{base};
  const uint32_t epoch = g_reset_epoch.load(std::memory_order_relaxed);
  uint32_t running = 0;
  // While the game's own surface draws are left out (surface_passes.h) the record no longer follows them: the last
  // take's end is then the newest, also after a list that wasn't taken.
  const bool carry_is_newest = g_carry_list + 1 == list || GameSurfacesUnseen();
  if (g_carry_ok && carry_is_newest && g_carry_epoch == epoch) {
    running = g_sun_carry;
  } else {  // the first take, a list not taken, or a reset since: the record as it is (the game's job is idle then)
    running = g_sun_seed.have ? g_sun_seed.record : g::ReadU32(base, pv::kProgram.sun_record);
    ++g_counts.reseeded;
  }
  if (g_sun_before.size() < solids.size()) {
    g_sun_before.resize(solids.size());
    g_fill_surface.resize(solids.size());
    g_sun_after.resize(solids.size());
  }
  uint32_t head = 0, head_scene = 0, previous = 0;
  for (size_t i = 0; i < solids.size(); ++i) {
    const Solid& s = solids[i];
    g_sun_before[i] = running;
    g_fill_surface[i] = 0;
    g_sun_after[i] = kSunUnsure;
    if (s.old_class || !Pointer(s.node) || !Readable(s.node + 0x20)) continue;  // no fill for these
    // [thread2 widescreen] 2026-12-07: a host node (host_nodes.h): its own surface, its own batch, and the kept sun
    // record does not move for it (the game never draws it), so every node of the game's gets the same value with the
    // world pass on or off
    if (cod3::hostnodes::Is(s.node)) {
      g_fill_surface[i] = g::ReadU32(base, s.node + kNodeSurface);
      continue;
    }
    const uint32_t object = g::ReadU32(base, s.node + kNodeObject);
    if (!(s.scene == head_scene && head && previous && g::ReadU32(base, previous + kNodeChainNext) == s.node &&
          BatchesWith(base, head, s.node))) {
      head = s.node;
      head_scene = s.scene;
    }
    previous = s.node;
    g_fill_surface[i] = g::ReadU32(base, head + kNodeSurface);
    NoteSun(object, g::ReadU32(base, s.node + kNodeShaderState), running, list);
    if (!Pointer(object) || !Readable(s.scene + kSceneColorTarget) || !g::ReadU32(base, s.scene + kSceneColorTarget)) {
      continue;  // no color target: the game doesn't call the model light, the record stays
    }
    const takelight::ViewSlot* slot = takelight::SlotFor(base, s.scene);
    uint32_t data = 0, walked = ml::kWalkUnported;
    if (slot && ml::SunRecordFound(view, {object, g_fill_surface[i]}, slot->lights, takelight::g_globals, &data,
                                   &walked)) {
      running = data;
    }
    if (walked <= ml::kMaxKeptNodes) g_sun_after[i] = running;  // (kWalkUnported is more)
  }
  g_sun_carry = running;
  g_carry_ok = true;
  g_carry_list = list;
  g_carry_epoch = epoch;
  g_base_for_codes = base;
  TakeLine();
}

// The draw being built (DrawScope), and its values, made at its first read.
struct Scope {
  bool active = false, tried = false, ok = false;
  uint32_t scene = 0, state = 0, object = 0, surface = 0, sun_before = 0;
  uint32_t material = 0;  // [thread2] 2026-12-15: 0 when it can't be read
  uint32_t sun_after = kSunUnsure;  // [thread2] 2026-12-15 solids
  uint64_t frame = 0;
  takelight::OwnLight* own = nullptr;
};
thread_local Scope t_scope;
thread_local pv::Values t_values;  // ~30 KB, made once per thread
thread_local std::optional<cod3::MaterialValues<ml::GuestView>> t_material;  // made at the draw's first use of it

// The values of the draw in scope, made once: the model light first (takelight::Take, the same Block the draw's
// light reads), then the fill.
bool Make(uint8_t* base) {
  Scope& s = t_scope;
  if (s.tried) return s.ok;
  s.tried = true;
  if (!s.own) return false;
  const ml::GuestView view{base};
  const bool color_target = Readable(s.scene + kSceneColorTarget) && g::ReadU32(base, s.scene + kSceneColorTarget);
  if (color_target) takelight::Take(base, s.scene, s.object, s.surface, s.frame, *s.own);
  s.ok = pv::Compute(view, pv::kProgram, {s.state, s.object, s.surface, s.scene},
                     {color_target && s.own->ported ? &s.own->block : nullptr, s.sun_before}, &t_values);
  for (int e = 0; e < pv::kErrorKinds; ++e) g_counts.errors[e] += (t_values.errors >> e) & 1;
  ++(s.ok ? g_counts.made : g_counts.unported);
  return s.ok;
}

bool Active() { return t_scope.active; }

// [rexglue-native thread2] 2026-12-15: the draw's own material's word for a word of the block (material_values.h), for
// what the fill doesn't write. The block itself has the constants of whichever material the render job drew last: a
// vehicle took another one's normal scale or specular power, a bush another's wind, for a frame at a time.
bool MaterialWord(uint8_t* base, uint32_t address, uint32_t* word) {
  if (!t_scope.material) return false;
  const ml::GuestView view{base};
  if (!t_material) t_material.emplace(view, t_scope.material, t_scope.state);
  const uint32_t from = t_material->Source(address);
  if (!from) return false;
  *word = view.U32(from);
  return true;
}
// Those of the words the material has; the others stay as they are. Whether it had any.
bool MaterialWords(uint8_t* base, uint32_t address, uint32_t* words, uint32_t count) {
  bool any = false;
  for (uint32_t i = 0; i < count; ++i) any |= MaterialWord(base, address + 4 * i, &words[i]);
  return any;
}

bool Words(uint8_t* base, uint32_t address, uint32_t* words, uint32_t count) {
  if (!t_scope.active || count == 0 || count > 4) return false;
  uint8_t bytes[16];
  const pv::Answer answer = Make(base) ? pv::Read(t_values, address, 4 * count, bytes) : pv::kAnswerNone;
  switch (answer) {
    case pv::kAnswerAll: ++g_counts.all; break;
    case pv::kAnswerPartly: ++g_counts.partly; break;
    case pv::kAnswerNone: ++g_counts.none; break;
    case pv::kAnswerRefused: ++g_counts.refused; break;
  }
  if (answer == pv::kAnswerRefused) {
    ++g_counts.refused_by_code[CodeAt(t_values, address)];
  } else if (answer != pv::kAnswerNone) {
    ++g_counts.read_by_code[CodeAt(t_values, address)];
  }
  if (answer == pv::kAnswerNone) {  // not the fill's: the material's, else the block's own bytes
    for (uint32_t i = 0; i < count; ++i) words[i] = g::ReadU32(base, address + 4 * i);
    if (!MaterialWords(base, address, words, count)) {  // (the reader reads the block)
      const uint32_t row = (address - g::ReadU32(base, t_scope.state + 0x1C)) / 16;
      if (row < Counts::kBlockRows) ++g_counts.left_in_block[row];
      return false;
    }
    ++g_counts.material;
    return true;
  }
  if (answer == pv::kAnswerRefused) return false;  // counted above (expected 0)
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* p = bytes + 4 * i;
    words[i] = uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | uint32_t{p[3]};
    if (answer == pv::kAnswerPartly && pv::Read(t_values, address + 4 * i, 4, bytes + 4 * i) == pv::kAnswerNone) {
      MaterialWord(base, address + 4 * i, &words[i]);
    }
  }
  return true;
}

// [rexglue-native thread2] 2026-12-15 solids: a sun value without the fill (pass_values.h, SunWords). The fill cost a
// solid draw about 4 us, for every lightmapped draw too, whose only reads are these. The fill runs as before when it
// has been run for the draw already, when the light is unported or the sun record unsure, and for a value not on a
// quadword border (the fill's stores are). With cod3_debug_pass_values_parity both are made and compared.
bool SunWords(uint8_t* base, uint32_t code, uint32_t address, uint32_t* words) {
  Scope& s = t_scope;
  if (!s.active) return false;
  if (s.tried || !s.own || (address & 15) || !takelight::g_constants_ok ||
      !takelight::g_constants.permute_shape_ok || !Readable(s.scene + kSceneColorTarget)) {
    return Words(base, address, words, 3);
  }
  const bool color_target = g::ReadU32(base, s.scene + kSceneColorTarget) != 0;
  if (color_target && s.sun_after == kSunUnsure) return Words(base, address, words, 3);
  const ml::GuestView view{base};
  pv::SunInputs in{s.object, color_target, s.sun_after, nullptr};
  if (pv::kSunColorFromLight && color_target && code == kCodeLightColor) {
    takelight::Take(base, s.scene, s.object, s.surface, s.frame, *s.own);
    if (!s.own->ported) return Words(base, address, words, 3);
    in.block = &s.own->block;
  }
  uint32_t quick[3] = {};
  const pv::SunWord answer = pv::SunWords(view, in, code, quick);
  if (answer == pv::kSunWordFill) return Words(base, address, words, 3);
  g_sun_quick.fetch_add(1, std::memory_order_relaxed);
  if (REXCVAR_GET(cod3_debug_pass_values_parity) > 0) {  // (debug)
    uint32_t full[3] = {};
    const bool made = Words(base, address, full, 3);
    const bool same = made == (answer == pv::kSunWordMade) && (!made || std::memcmp(full, quick, sizeof full) == 0);
    g_sun_quick_checked.fetch_add(1, std::memory_order_relaxed);
    if (!same && g_sun_quick_differs.fetch_add(1, std::memory_order_relaxed) < 8) {
      REXLOG_INFO("cod3: pass values: a quick sun value differs: code {:02X} state {:08X} object {:08X}: {} {:08X} "
                  "{:08X} {:08X}, the fill {} {:08X} {:08X} {:08X}", code, s.state, s.object,
                  answer == pv::kSunWordMade ? "made" : "own", quick[0], quick[1], quick[2], made ? "made" : "own",
                  full[0], full[1], full[2]);
    }
    s.tried = s.ok = false;  // so the next code is checked the quick way too
  }
  if (answer != pv::kSunWordMade) return false;
  std::memcpy(words, quick, sizeof quick);
  return true;
}

// SolidDraws' scope for one draw, by its index in the census (the walk's)
class DrawScope {
 public:
  DrawScope(bool from_game, uint32_t scene, uint32_t state, uint32_t material, uint32_t object, size_t solid,
            uint64_t frame, takelight::OwnLight& own) {
    t_scope = Scope{};
    t_material.reset();
    t_scope.active = from_game && Pointer(state) && Pointer(object) && solid < g_sun_before.size();
    t_scope.scene = scene;
    t_scope.state = state;
    t_scope.material = Pointer(material) && Readable(material) && Readable(material + 0x30) ? material : 0;
    t_scope.object = object;
    t_scope.surface = t_scope.active ? g_fill_surface[solid] : 0;
    t_scope.sun_before = t_scope.active ? g_sun_before[solid] : 0;
    t_scope.sun_after = t_scope.active ? g_sun_after[solid] : kSunUnsure;
    t_scope.frame = frame;
    t_scope.own = &own;
  }
  ~DrawScope() { t_scope = Scope{}; }
  DrawScope(const DrawScope&) = delete;
  DrawScope& operator=(const DrawScope&) = delete;
};
// The pass readers' floats (ReadBound, ShadowRowsOf, the foliage's): what DrawnValue answered from the keeps
bool Floats(uint8_t* base, uint32_t block, uint32_t offset, float* into, uint32_t floats) {
  uint32_t words[4];
  if (!block || !Words(base, block + offset, words, floats)) return false;
  std::memcpy(into, words, 4 * floats);
  return true;
}
}  // namespace takepass

// [rexglue-native] 2026-11-10 rn43a: the object whose native draw is being built (DrawnScope, in SolidDraws), for
// DrawnValue. At its first value read, the light kept for it is looked up as GameLightFor does (its own, else by
// place), and the values come from what was kept with that light (for the object it was kept for). used and late
// count the values taken as drawn and those read from the block as it is now (no value kept), for the census.
// rn43c: when that object kept none for this block, the values kept lately for this block nearest where the model
// stands (within kKeptLightNear, g_drawn_cells); by_place counts the values taken so.
struct DrawnLookup {
  uint32_t object = 0;
  uint64_t frame = 0;
  bool looked = false;
  uint32_t source = 0;  // the object the light found was kept for (0: none found)
  float at[3] = {};     // rn43c: where the model stands, when placed
  bool placed = false;
  int used = 0, late = 0, by_place = 0;
  // [acct2-bro] 2026-11-13 rn77b: where the by-place search found this model's values for block (cell key and slot,
  // and the object they were kept for), or that it found none; the block's next value looks there first
  uint32_t found_block = 0;
  uint64_t found_cell = 0;
  int found_slot = -1;
  uint32_t found_object = 0;
};
thread_local DrawnLookup t_drawn;
class DrawnScope {
 public:
  DrawnScope(uint32_t object, uint64_t frame) {
    t_drawn = DrawnLookup{};
    t_drawn.object = object;
    t_drawn.frame = frame;
  }
  ~DrawnScope() { t_drawn = DrawnLookup{}; }
  DrawnScope(const DrawnScope&) = delete;
  DrawnScope& operator=(const DrawnScope&) = delete;
};
bool DrawnValue(uint8_t* base, uint32_t block, uint32_t offset, float* into, uint32_t floats) {
  // fix A phase A2: with "game", the draw's own pass values, made at take time (takepass); nothing kept is read
  if (takepass::Active()) return floats <= 4 && takepass::Floats(base, block, offset, into, floats);
  const HelperLap helper_lap(0);  // [acct2-bro] 2026-11-13 rn76a (debug)
  if (!t_drawn.object || !block || floats > 4 || !REXCVAR_GET(cod3_debug_ngl_side_drawn_values)) return false;
  if (!t_drawn.looked) {
    t_drawn.looked = true;
    t_drawn.placed = ObjectPlace(base, t_drawn.object, t_drawn.at);  // (not placed: its own light only)
    GameModelLight light;
    if (FindKeptLight(base, t_drawn.object, t_drawn.frame, t_drawn.placed ? t_drawn.at : nullptr, light, nullptr,
                      nullptr)) {
      t_drawn.source = light.object;
    }
  }
  float kept[4] = {};
  bool found = false;
  {
    const ModelLightLock lock(0);  // [acct2-bro] 2026-11-13 rn78a (was a lock_guard)
    // the offset, noted for the block, so the lit draws from now on keep it
    auto noted = g_drawn_offsets.find(block);
    if (noted == g_drawn_offsets.end()) {
      if (g_drawn_offsets.size() >= kMaxDrawnBlocks) {
        g_drawn_offsets.clear();
        g_drawn_blocks_cleared.fetch_add(1, std::memory_order_relaxed);  // [acct2-bro] 2026-11-21 rn106 (debug)
      }
      noted = g_drawn_offsets.emplace(block, DrawnOffsets{}).first;
      noted->second.since = t_drawn.frame;  // rn43h (the frame being built: g_frames' count)
    }
    DrawnOffsets& offsets = noted->second;
    DrawnOffsets& any = g_drawn_offsets_any;  // rn43f: and for every block (below)
    // [acct2-bro] 2026-11-21 rn106: by its bit (cod3_native_keep_offset_bits), else by a walk of the list
    const bool bits = REXCVAR_GET(cod3_native_keep_offset_bits);
    const bool known = bits ? offsets.Has(offset) : offsets.Walked(offset);
    const bool known_any = bits ? any.Has(offset) : any.Walked(offset);
    static thread_local uint32_t checks = 0;  // rn106 (debug): every 8th read, the bits answer as the walks
    if (bits && REXCVAR_GET(cod3_debug_ngl_side_solid_laps) && (++checks & 7) == 0 &&
        (known != offsets.Walked(offset) || known_any != any.Walked(offset))) {
      g_offset_bits_differ.fetch_add(1, std::memory_order_relaxed);
    }
    if (!known && offsets.count < kDrawnOffsets) offsets.Add(offset);
    {  // rn43f: and for every block, so a block not read yet has its values kept from its first draw
      if (!known_any && any.count < kDrawnOffsets) {
        any.Add(offset);
      } else if (!known_any && !g_drawn_offsets_any_full) {
        g_drawn_offsets_any_full = true;
        REXLOG_INFO("cod3: ngl side: rn43f: more than {} different offsets are read from the passes' value blocks "
                    "(+0x{:X} not noted for all): a model's first native draw may read that value late",
                    kDrawnOffsets, offset);
      }
    }
    const auto values = t_drawn.source ? g_drawn_values.find(DrawnValuesKey(t_drawn.source, block))
                                       : g_drawn_values.end();
    const DrawnValues* taken = nullptr;
    if (values != g_drawn_values.end() && t_drawn.frame <= values->second.frame + kModelLightFrames) {
      taken = &values->second;
    } else if (t_drawn.placed && REXCVAR_GET(cod3_debug_ngl_side_light_by_place)) {  // rn43c: by place
      // [acct2-bro] 2026-11-13 rn77b: the block's earlier value for this model found them here (checked: the same
      // object's values for this block, still fresh), or found none
      bool searched = false;
      if (t_drawn.found_block == block) {
        searched = true;
        if (t_drawn.found_slot >= 0) {
          const auto cell = g_drawn_cells.find(t_drawn.found_cell);
          const int k = t_drawn.found_slot;
          if (cell != g_drawn_cells.end() && cell->second.objects[k] == t_drawn.found_object &&
              cell->second.values[k].block == block && cell->second.values[k].placed &&
              t_drawn.frame <= cell->second.values[k].frame + kModelLightFrames) {
            taken = &cell->second.values[k];
          } else {
            searched = false;  // gone since: searched again
          }
        }
      }
      if (!searched) {
        // [acct2-bro] 2026-11-29 fk2: as far as the game moved things since (cod3_native_light_reach_updates)
        const float widest = kKeptLightNear * updates::Widest(t_drawn.frame);
        float best_distance = widest * widest;
        uint64_t best_cell = 0;
        int best_slot = -1;
        uint32_t best_object = 0;
        // rn77a: only the cells that can hold a place within reach (was the 27 around the model's own)
        ForNearKeptLightCells(t_drawn.at, widest, [&](int64_t x, int64_t y, int64_t z) {
          const uint64_t key = DrawnCellKey(block, x, y, z);
          const auto cell = g_drawn_cells.find(key);
          if (cell == g_drawn_cells.end()) return;
          for (int k = 0; k < kKeptLightsPerCell; ++k) {
            const DrawnValues& kept_here = cell->second.values[k];
            if (!cell->second.objects[k] || kept_here.block != block || !kept_here.placed ||
                t_drawn.frame > kept_here.frame + kModelLightFrames)
              continue;
            float distance = 0.0f;
            for (int i = 0; i < 3; ++i) {
              const float apart = kept_here.at[i] - t_drawn.at[i];
              distance += apart * apart;
            }
            const float reach = kKeptLightNear * updates::Reach(kept_here.frame, t_drawn.frame);  // fk2
            if (!(distance <= reach * reach) || !(distance <= best_distance)) continue;
            taken = &kept_here;
            best_distance = distance;
            best_cell = key;
            best_slot = k;
            best_object = cell->second.objects[k];
          }
        });
        t_drawn.found_block = block;  // rn77b
        t_drawn.found_cell = best_cell;
        t_drawn.found_slot = best_slot;
        t_drawn.found_object = best_object;
      }
      if (taken) ++t_drawn.by_place;
    }
    for (uint32_t k = 0; taken && k < taken->count && !found; ++k) {
      if (taken->offsets[k] != offset) continue;
      found = true;
      for (uint32_t i = 0; i < 4; ++i) kept[i] = taken->values[k][i];
    }
  }
  for (uint32_t i = 0; found && i < floats; ++i) found = std::isfinite(kept[i]);
  if (!found) {
    ++t_drawn.late;
    return false;
  }
  for (uint32_t i = 0; i < floats; ++i) into[i] = kept[i];
  ++t_drawn.used;
  return true;
}

void LightWith(ngl_vk_mesh_draw& d, const Sun& sun) {
  if (!sun.ok) return;
  d.lit = 1;
  std::memcpy(d.ambient, sun.ambient, sizeof d.ambient);
  std::memcpy(d.light_direction, sun.direction, sizeof d.light_direction);
  std::memcpy(d.light_color, sun.color, sizeof d.light_color);
  d.extra_light_count = sun.more;
  std::memcpy(d.extra_light_direction, sun.more_direction, sizeof d.extra_light_direction);
  std::memcpy(d.extra_light_color, sun.more_color, sizeof d.extra_light_color);
  d.light_saturate = 1;  // the game's vertex shaders saturate the lit color (shader_C4130C72D4721102's add_sat)
}

// The scene's fog, as the game sets it for each view: R_SetupFog (0x82417E08, called by 0x82430210) passes its
// distances and amounts to nglSetFog (0x8212AE18) and its color to nglSetFogColor (0x8212B5C8), Big Red One's
// 0x5E4D0 and 0x5EB60 with the scene's fields 0x50 further on. +0x3D8 the distance the fog starts at (never nearer
// than the camera's near plane, +0x414), +0x3DC the distance it ends at, +0x3E0 its amount before the start, +0x3E4
// its amount at the end; +0x3F0 (16-byte aligned) its color, red, green and blue from 0 to 1, then 1.
constexpr uint32_t kSceneFog = 0x3D8;
constexpr uint32_t kSceneFogColor = 0x3F0;

uint32_t UnitByte(float f) {
  const float clamped = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
  return static_cast<uint32_t>(clamped * 255.0f + 0.5f);
}

// The scene's fog words (start, end, amount before, amount at the end, color): false when unreadable or not numbers.
// [thread2 ssview] 2026-12-08: split out of FogWith (no state, no log), so the render job's threads can read a
// flush's own scene's fog (KeepEffectDraw)
bool ReadSceneFog(uint8_t* base, uint32_t scene, float f[7]) {
  if (!Readable(scene + kSceneFogColor + 12)) return false;
  for (uint32_t i = 0; i < 4; ++i) f[i] = g::ReadF32(base, scene + kSceneFog + 4 * i);
  const uint32_t color = (scene + kSceneFogColor) & ~0xFu;
  for (uint32_t i = 0; i < 3; ++i) f[4 + i] = g::ReadF32(base, color + 4 * i);
  for (int i = 0; i < 7; ++i) {
    if (!std::isfinite(f[i])) return false;
  }
  return true;
}

void FogWith(uint8_t* base, uint32_t scene, ngl_vk_mesh_draw& d) {
  float f[7];
  if (!ReadSceneFog(base, scene, f)) return;
  static thread_local uint32_t last = 0;  // the same scene solid after solid: no lock
  static std::mutex mutex;
  static std::unordered_set<uint32_t> shown;
  const auto first_time = [&] {
    last = scene;
    const std::lock_guard<std::mutex> lock(mutex);
    return shown.size() < kShownScenes && shown.insert(scene).second;
  };
  if (scene != last && first_time()) {
    REXLOG_INFO("cod3: ngl side: scene {:08X} fog: from {:.1f} to {:.1f}, amount {:.3f} to {:.3f}, color {:.3f} {:.3f} "
                "{:.3f}", scene, f[0], f[1], f[2], f[3], f[4], f[5], f[6]);
  }
  if (!(f[1] > f[0])) return;  // no fog
  d.fog[0] = f[0];
  d.fog[1] = f[1];
  d.fog[2] = f[3];
  d.fog_color = UnitByte(f[4]) | UnitByte(f[5]) << 8 | UnitByte(f[6]) << 16 | UnitByte(f[2]) << 24;
}
#else
// rn43a: without ngl_vk no native draw is built, so no value is taken as drawn
bool DrawnValue(uint8_t*, uint32_t, uint32_t, float*, uint32_t) { return false; }
#endif

}  // namespace
}  // namespace cod3::ngl_side
