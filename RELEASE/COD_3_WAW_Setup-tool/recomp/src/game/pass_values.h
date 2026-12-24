// cod3 - [rexglue-native thread2] 2026-12-01 fix A phase A2: the values the game's per-pass parameter fill
// (0x82142F20; cod3mp 0x8215ACD8) writes for one object, made without the game, so a native draw reads its own
// object's values at take time instead of values kept from the render job (band-aids #12 late_sun_block, #13
// drawn_values, #14 HeldStateSun, #15 sun_drawn). Design and evidence: thread2 flicker1130/fixa-a2/A2.md. DRAFT,
// UNTESTED.
//
// How: the fill and the helpers it calls run here as the recompiler generated them (pass_fill.inc, made by
// tools/gen_pass_fill.py from the generated code, never edited by hand), each program its own function, so every
// code's value (light and shadow codes, matrix products, texture binds) is the game's own arithmetic, bit for bit,
// flush-mode switches included. Its guest memory goes through PassMemory: reads see the guest except what the call
// itself wrote, and writes go to PassMemory only, so the port never writes guest memory. Three of its calls are
// FillHooks: the model light (0x82142360: modellight::Compute's Block is written in, as the game's call writes it)
// and the two bone uploads (0x82140A90, 0x82154ED0: not values a native reader takes, A2.md section 2.4).
//
// Two inputs the game's call reads from its globals are given, not read: the current scene (the solid's own scene at
// take time) and the kept sun record (0x82911238: the game's value at that draw, from the take's walk in the game's
// draw order, A2.md section 3).
//
// Pure: no guest writes, no allocation (the caller owns Values, ~30 KB, made once per thread), re-entrant.
#pragma once

#include <cstdint>

#include <simde/x86/sse2.h>

#include "game/model_light.h"

namespace cod3::passvalues {

// The guest addresses the port itself supplies (everything else the fill reads, it reads by its own instructions).
struct Addresses {
  uint32_t current_scene;    // the fill reads its scene here (+0x328, +0x42C)
  uint32_t sun_record;       // the kept sun record: the model light writes it, the fill reads it
  uint32_t light_quadwords;  // where the model light keeps its nine quadwords (the block's rows come in r6)
  uint32_t mode_copy;        // the model light's copy of the mode word
};
// Each with its votes in A2.md section 5.
constexpr Addresses kCampaign = {0x8290E9AC, 0x82911238, 0x82911390, 0x82912540};
constexpr Addresses kMultiplayer = {0x82A8C134, 0x82A8E148, 0x82A8E2A0, 0x82A8F450};
#if defined(COD3_MP)
inline constexpr const Addresses& kProgram = kMultiplayer;
#else
inline constexpr const Addresses& kProgram = kCampaign;
#endif

// The port's own stack for the fill: guest addresses no game data uses (below the image and every heap). A read of
// stack bytes the call didn't write is counted (kErrorStaleStack): the game would have read its own stack there.
constexpr uint32_t kStackBottom = 0x00100000;
constexpr uint32_t kStackTop = 0x00110000;

// One draw: the game's r3, r4, r5, and the scene its fill reads as current.
struct Inputs {
  uint32_t state;
  uint32_t object;
  uint32_t surface;  // the fill's r5: the batch head's surface (0x82143F70; the node's own by 0x82144D40, A2.md 3.3)
  uint32_t scene;
};

// The model light's part: its Block for (object, surface) in this scene (null when the scene has no color target:
// the game doesn't call it then), and the kept sun record as the game has it just before this call.
struct LightResult {
  const modellight::Block* block;
  uint32_t sun_record_before;
};

enum Error : uint32_t {
  kErrorLightUnported = 0,  // the fill called the model light but no ported Block was given
  kErrorLightInputs,        // the model light was called with other inputs than the Block was made for
  kErrorStaleStack,         // the fill read stack bytes the call hadn't written
  kErrorMemoryFull,         // more distinct 16-byte lines written than PassMemory holds
  kErrorKinds
};

enum Flag : uint32_t {
  kLightCalled = 1u << 0,  // the scene has a color target: the model light ran
  kBones = 1u << 1,        // a bone upload ran (code 0x10): it writes nothing a native reader takes
  kBoneRing = 1u << 2,     // a bone ring slot was written (code 0x13): its 4 bytes are refused
};

// The fill's memory: the bytes written by the call, in 16-byte lines, by a small open-addressed table. A line of an
// earlier call is stale by its generation, so starting a call costs nothing. A line also records the parameter entry
// being filled when it was last written (for the parity log).
// Not named FillMemory: windows.h defines FillMemory as RtlFillMemory, which renamed the class only in files that
// include it, and the Windows link failed (tr8, 2026-12-01).
class PassMemory {
 public:
  static constexpr uint32_t kSlots = 1024;  // a power of two; a fill writes some hundreds of lines at most

  void Begin(const uint8_t* base, const uint32_t* entry_register);
  bool full() const { return full_; }
  bool stale_read() const { return stale_read_; }

  // The generated code's memory macros (REX_RAW_ADDR loads and stores, REX_LOAD_* / REX_STORE_*)
  simde__m128i Load16(uint32_t address) const;  // the 16 bytes as they lie in memory (guest order)
  void Store16(uint32_t address, simde__m128i value);
  uint8_t LoadU8(uint32_t address) const;
  uint16_t LoadU16(uint32_t address) const;
  uint32_t LoadU32(uint32_t address) const;
  uint64_t LoadU64(uint32_t address) const;
  void StoreU8(uint32_t address, uint8_t value);
  void StoreU16(uint32_t address, uint16_t value);
  void StoreU32(uint32_t address, uint32_t value);
  void StoreU64(uint32_t address, uint64_t value);
  // A value given, not written by the call (the current scene, the kept sun record): readable, never an output
  void Seed(uint32_t address, uint32_t value);
  // Bytes the call writes with a value the port doesn't make (the bone ring's slot): reads of them are refused
  void MarkUnknown(uint32_t address, uint32_t count);

  // A byte as the call leaves it. written: the call wrote it; unknown: written with a value the port doesn't make.
  uint8_t Byte(uint32_t address, bool* written, bool* unknown) const;
  // Byte() for count bytes that lie in one 16-byte line: returns how many the call wrote; unknown gets their bits
  uint32_t Bytes(uint32_t address, uint8_t* into, uint32_t count, uint32_t* unknown) const;
  // a whole store (1 to 16 bytes): one look-up when it stays in one line
  void PutBytes(uint32_t address, const uint8_t* from, uint32_t count);
  // The parameter entry being filled when the byte at address was last written (0: not written by the call)
  uint32_t EntryAt(uint32_t address) const;
  // Every byte the call wrote (seeds and the port's stack left out): visit(address, byte, entry)
  template <typename Visit>
  void ForEachOutput(Visit&& visit) const;

 private:
  struct Line {
    uint32_t address = 0;     // 16-byte aligned
    uint32_t generation = 0;  // the call that owns it (0: never)
    uint16_t written = 0;     // bit i: byte i written by the call
    uint16_t seeded = 0;      // bit i: byte i given (Seed)
    uint16_t unknown = 0;     // bit i: byte i written with a value the port doesn't make
    uint32_t entry = 0;       // the parameter entry being filled (r29) when it was last written
    uint8_t bytes[16] = {};
  };
  const Line* Find(uint32_t line) const;
  Line* Take(uint32_t line);
  void PutByte(uint32_t address, uint8_t value, bool seed);
  uint8_t GetByte(uint32_t address) const;
  void GetBytes(uint32_t address, uint8_t* into, uint32_t count) const;

  const uint8_t* base_ = nullptr;
  const uint32_t* entry_register_ = nullptr;  // the running fill's r29: the entry being filled (its +0x10 the code)
  uint32_t generation_ = 0;
  uint32_t used_ = 0;
  bool full_ = false;
  mutable bool stale_read_ = false;
  Line lines_[kSlots];
};

template <typename Visit>
void PassMemory::ForEachOutput(Visit&& visit) const {
  for (const Line& line : lines_) {
    if (line.generation != generation_ || !line.written) continue;
    if (line.address >= kStackBottom && line.address < kStackTop) continue;
    for (uint32_t i = 0; i < 16; ++i) {
      if ((line.written >> i) & 1) visit(line.address + i, line.bytes[i], line.entry);
    }
  }
}

struct Values {
  uint32_t state = 0, object = 0, surface = 0, scene = 0;
  uint32_t values = 0;     // [state + 0x1C], the value block the native readers name
  uint32_t sun_after = 0;  // the kept sun record as the call leaves it
  uint32_t flags = 0;      // Flag
  uint32_t errors = 0;     // bit e: Error e
  PassMemory memory;
};

// How a read is answered (Read).
enum Answer : int {
  kAnswerNone = 0,   // the call writes none of the bytes: they are the block's own (written by no per-draw code)
  kAnswerAll,        // every byte is the call's
  kAnswerPartly,     // some are the call's, the rest the block's own
  kAnswerRefused,    // a byte is one the port doesn't make (a bone ring slot)
};

// Whether this build's pass_fill.inc was made without the pin check (gen_pass_fill.py --unpinned, CMake option
// COD3_PASS_FILL_UNPINNED): a parity build proving a new SDK's form only. The parity hook's line says so.
bool FillUnpinned();

// What the fill writes for this draw. False when unported (see Error): then nothing may be read from it.
bool Compute(const modellight::GuestView& view, const Addresses& addresses, const Inputs& in,
             const LightResult& light, Values* out);

// The bytes [address, address + size) as the call leaves them: the call's where it wrote them, the guest's elsewhere.
// size is at most 64.
Answer Read(const Values& values, uint32_t address, uint32_t size, uint8_t* into);

// [rexglue-native thread2] 2026-12-15 solids: the three values a native draw's sun needs (codes 0x35 the sun's place,
// 0x37 its color, 0x2A the ambient), as the fill writes them, without running the fill: for most lightmapped draws they
// are all that is read. The fill's own cases (campaign 0x82143C38, 0x82143BDC, 0x82143B50; cod3mp 0x8215BA0C,
// 0x8215B9A0, 0x8215B914) only copy: the place from the kept sun record's +0x30, or the object's own at +0x90; the
// color from the light block's first quadword (cod3mp: a global); the ambient a global float three times.
enum SunWord : int {
  kSunWordMade,  // words filled, as the fill writes them
  kSunWordOwn,   // the fill writes nothing for it: the block's own value stands
  kSunWordFill,  // not known here: run the fill
};
struct SunInputs {
  uint32_t object;
  bool color_target;                // [scene + 0x328] isn't 0: the model light ran
  uint32_t sun_after;               // the kept sun record after the model light
  const modellight::Block* block;   // the ported light (campaign's 0x37 with a color target), else null
};
constexpr bool kSunColorFromLight =
#if defined(COD3_MP)
    false;
#else
    true;
#endif
SunWord SunWords(const modellight::GuestView& view, const SunInputs& in, uint32_t code, uint32_t words[3]);

}  // namespace cod3::passvalues
