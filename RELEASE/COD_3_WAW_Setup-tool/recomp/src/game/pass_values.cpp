// cod3 - [rexglue-native thread2] 2026-12-01 fix A phase A2: the per-pass parameter fill (campaign 0x82142F20,
// cod3mp 0x8215ACD8) run on the port's own memory (pass_values.h; design thread2 flicker1130/fixa-a2/A2.md). DRAFT,
// UNTESTED.
//
// Why it is bit-exact: the fill is the generated code itself (pass_fill.inc), the same simde calls on the same
// PPCContext fields, the same double-then-float scalar steps and the same enableFlushMode / disableFlushMode switches
// on the same FPSCR state (ctx.fpscr.csr starts as the thread's MXCSR, as the render job's context does, and the
// caller's MXCSR is put back on return). Only memory differs: PassMemory gives the generated code the bytes the game's
// call would see (the guest's, the call's own writes, the two given inputs) and keeps its writes. Build with
// -ffp-contract=off and clang's -ffp-model=strict (GCC: -frounding-math), like model_light.cpp and like the generated
// code's own build, so the compiler moves no float operation across a flush switch.

#include "game/pass_values.h"
#include "game/host_nodes.h"  // [thread2 widescreen] 2026-12-07: GuestByte routes host nodes

#include <cstring>

#include <rex/ppc.h>  // PPCContext, VectorMaskL and the vector helpers the generated code calls

#if !(defined(__x86_64__) || defined(_M_X64))
#error "pass_values.cpp runs the x86 generated code's float mode (MXCSR); an ARM64 host needs the ARM64 generated code"
#endif

namespace cod3::passvalues {
namespace {

namespace ml = cod3::modellight;

constexpr uint32_t kStateValues = 0x1C;
constexpr uint32_t kEntryTarget = 0x14;
constexpr uint32_t kRowBytes = ml::kRowBytes;  // the block's rows the model light writes at r6 (0xF0 bytes)

bool InStack(uint32_t address) { return address >= kStackBottom && address < kStackTop; }

// The guest's byte at an address, as REX_LOAD_U8 reads it (the generated code's host offset for the physical
// mirror at 0xE0000000 and up exists on Windows only)
uint8_t GuestByte(const uint8_t* base, uint32_t address) {
  // [thread2 widescreen] 2026-12-07: a host node's or object's byte (host_nodes.h; never while the world pass is off)
  if (const uint8_t* host = cod3::hostnodes::Route(address)) return *host;
#if defined(_WIN32)
  const uint32_t mirror = address >= 0xE0000000u ? 0x1000u : 0u;
#else
  const uint32_t mirror = 0;
#endif
  return base[uint64_t{address} + mirror];
}

// [rexglue-native thread2] 2026-12-15 solids: the guest's bytes of a 16-byte line, for an access that stays in it. The
// stack, the host nodes' window and the mirror all begin and end on line borders, so a line's bytes have one source.
const uint8_t* GuestLine(const uint8_t* base, uint32_t line) {
  static_assert((kStackBottom & 15) == 0 && (kStackTop & 15) == 0);
  static_assert((cod3::hostnodes::kWindowBase & 15) == 0 && (cod3::hostnodes::kWindowBytes & 15) == 0);
  if (const uint8_t* host = cod3::hostnodes::Route(line)) return host;
#if defined(_WIN32)
  const uint32_t mirror = line >= 0xE0000000u ? 0x1000u : 0u;
#else
  const uint32_t mirror = 0;
#endif
  return base + (uint64_t{line} + mirror);
}

uint32_t Big32(const uint8_t* p) {
  return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
}
void PutBig32(uint8_t* p, uint32_t v) {
  for (uint32_t i = 0; i < 4; ++i) p[i] = uint8_t(v >> (24 - 8 * i));
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// PassMemory
// ---------------------------------------------------------------------------------------------------------------

void PassMemory::Begin(const uint8_t* base, const uint32_t* entry_register) {
  base_ = base;
  entry_register_ = entry_register;
  if (++generation_ == 0) {  // after 2^32 calls the old lines' numbers come round: clear them once
    for (Line& line : lines_) line.generation = 0;
    generation_ = 1;
  }
  used_ = 0;
  full_ = false;
  stale_read_ = false;
}

const PassMemory::Line* PassMemory::Find(uint32_t line) const {
  uint32_t slot = (line >> 4) * 2654435761u & (kSlots - 1);
  for (uint32_t probe = 0; probe < kSlots; ++probe, slot = (slot + 1) & (kSlots - 1)) {
    const Line& l = lines_[slot];
    if (l.generation != generation_) return nullptr;  // an empty slot ends the probe (lines are never removed)
    if (l.address == line) return &l;
  }
  return nullptr;
}

PassMemory::Line* PassMemory::Take(uint32_t line) {
  uint32_t slot = (line >> 4) * 2654435761u & (kSlots - 1);
  for (uint32_t probe = 0; probe < kSlots; ++probe, slot = (slot + 1) & (kSlots - 1)) {
    Line& l = lines_[slot];
    if (l.generation == generation_ && l.address == line) return &l;
    if (l.generation != generation_) {
      if (used_ * 4 >= kSlots * 3) {  // kept under 3/4 full so probes stay short
        full_ = true;
        return nullptr;
      }
      l = Line{};
      l.address = line;
      l.generation = generation_;
      ++used_;
      return &l;
    }
  }
  full_ = true;
  return nullptr;
}

uint8_t PassMemory::GetByte(uint32_t address) const {
  if (const Line* l = Find(address & ~0xFu)) {
    const uint32_t i = address & 0xF;
    if (((l->written | l->seeded) >> i) & 1) return l->bytes[i];
  }
  if (InStack(address)) {  // the game's stack held something here; the port's holds nothing
    stale_read_ = true;
    return 0;
  }
  return GuestByte(base_, address);
}

void PassMemory::PutByte(uint32_t address, uint8_t value, bool seed) {
  Line* l = Take(address & ~0xFu);
  if (!l) return;
  const uint32_t i = address & 0xF;
  l->bytes[i] = value;
  if (seed) {
    l->seeded |= uint16_t(1u << i);
  } else {
    l->written |= uint16_t(1u << i);
    l->unknown &= uint16_t(~(1u << i));
    l->entry = entry_register_ ? *entry_register_ : 0;
  }
}

// [rexglue-native thread2] 2026-12-15 solids: a whole access inside one line takes one look-up (it was one for every
// byte, the dearest part of a solid draw); one that crosses a line goes byte by byte as before. Same bytes, same flags.
void PassMemory::GetBytes(uint32_t address, uint8_t* into, uint32_t count) const {
  const uint32_t i = address & 0xF;
  if (i + count > 16) {
    for (uint32_t k = 0; k < count; ++k) into[k] = GetByte(address + k);
    return;
  }
  const uint32_t line = address & ~0xFu;
  const uint32_t want = ((1u << count) - 1) << i;
  const Line* l = Find(line);
  const uint32_t have = l ? (uint32_t{l->written} | l->seeded) & want : 0;
  if (have == want) {
    std::memcpy(into, l->bytes + i, count);
    return;
  }
  if (InStack(address)) {  // as GetByte: what the call hasn't written there is stale, and 0
    stale_read_ = true;
    std::memset(into, 0, count);
  } else {
    std::memcpy(into, GuestLine(base_, line) + i, count);
  }
  for (uint32_t k = 0; have && k < count; ++k) {
    if ((have >> (i + k)) & 1) into[k] = l->bytes[i + k];
  }
}

void PassMemory::PutBytes(uint32_t address, const uint8_t* from, uint32_t count) {
  const uint32_t i = address & 0xF;
  if (i + count > 16) {
    for (uint32_t k = 0; k < count; ++k) PutByte(address + k, from[k], false);
    return;
  }
  Line* l = Take(address & ~0xFu);
  if (!l) return;
  const uint32_t mask = ((1u << count) - 1) << i;
  std::memcpy(l->bytes + i, from, count);
  l->written |= uint16_t(mask);
  l->unknown &= uint16_t(~mask);
  l->entry = entry_register_ ? *entry_register_ : 0;
}

simde__m128i PassMemory::Load16(uint32_t address) const {
  alignas(16) uint8_t bytes[16];
  GetBytes(address, bytes, 16);
  return simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(bytes));
}
void PassMemory::Store16(uint32_t address, simde__m128i value) {
  alignas(16) uint8_t bytes[16];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(bytes), value);
  PutBytes(address, bytes, 16);
}
uint8_t PassMemory::LoadU8(uint32_t address) const { return GetByte(address); }
uint16_t PassMemory::LoadU16(uint32_t address) const {
  return uint16_t(GetByte(address) << 8 | GetByte(address + 1));
}
uint32_t PassMemory::LoadU32(uint32_t address) const {
  uint8_t bytes[4];
  GetBytes(address, bytes, 4);
  return Big32(bytes);
}
uint64_t PassMemory::LoadU64(uint32_t address) const {
  return uint64_t{LoadU32(address)} << 32 | LoadU32(address + 4);
}
void PassMemory::StoreU8(uint32_t address, uint8_t value) { PutByte(address, value, false); }
void PassMemory::StoreU16(uint32_t address, uint16_t value) {
  PutByte(address, uint8_t(value >> 8), false);
  PutByte(address + 1, uint8_t(value), false);
}
void PassMemory::StoreU32(uint32_t address, uint32_t value) {
  uint8_t bytes[4];
  PutBig32(bytes, value);
  PutBytes(address, bytes, 4);
}
void PassMemory::StoreU64(uint32_t address, uint64_t value) {
  StoreU32(address, uint32_t(value >> 32));
  StoreU32(address + 4, uint32_t(value));
}
void PassMemory::Seed(uint32_t address, uint32_t value) {
  for (uint32_t i = 0; i < 4; ++i) PutByte(address + i, uint8_t(value >> (24 - 8 * i)), true);
}
void PassMemory::MarkUnknown(uint32_t address, uint32_t count) {
  for (uint32_t i = 0; i < count; ++i) {
    if (Line* l = Take((address + i) & ~0xFu)) l->unknown |= uint16_t(1u << ((address + i) & 0xF));
  }
}
uint8_t PassMemory::Byte(uint32_t address, bool* written, bool* unknown) const {
  *written = false;
  *unknown = false;
  if (const Line* l = Find(address & ~0xFu)) {
    const uint32_t i = address & 0xF;
    *unknown = (l->unknown >> i) & 1;
    if ((l->written >> i) & 1) {
      *written = true;
      return l->bytes[i];
    }
  }
  return InStack(address) ? 0 : GuestByte(base_, address);
}

// [rexglue-native thread2] 2026-12-15 solids: Byte() for bytes of one line; the count written, and the unknown ones' bits
uint32_t PassMemory::Bytes(uint32_t address, uint8_t* into, uint32_t count, uint32_t* unknown) const {
  const uint32_t i = address & 0xF, line = address & ~0xFu;
  if (InStack(address)) {
    std::memset(into, 0, count);
  } else {
    std::memcpy(into, GuestLine(base_, line) + i, count);
  }
  const Line* l = Find(line);
  if (!l) return 0;
  *unknown = (uint32_t{l->unknown} >> i) & ((1u << count) - 1);
  uint32_t written = 0;
  for (uint32_t k = 0; k < count; ++k) {
    if (!((l->written >> (i + k)) & 1)) continue;
    into[k] = l->bytes[i + k];
    ++written;
  }
  return written;
}

uint32_t PassMemory::EntryAt(uint32_t address) const {
  const Line* l = Find(address & ~0xFu);
  return l && ((l->written >> (address & 0xF)) & 1) ? l->entry : 0;
}

// ---------------------------------------------------------------------------------------------------------------
// The fill's calls the port doesn't transcribe
// ---------------------------------------------------------------------------------------------------------------

class FillHooks {
 public:
  FillHooks(const Addresses& a, const Inputs& in, const LightResult& light, PassMemory& m, Values* out)
      : a_(a), in_(in), light_(light), m_(m), out_(out) {}

  // 0x82142360 (cod3mp 0x8215A118): r3 object, r4 surface, r5 state, r6 the block. Writes what the game's call
  // writes that anything reads back: the block's rows at r6 (the bytes it writes), the nine quadwords at their home,
  // the kept sun record (only when it found a sun) and the mode word's copy. (Its other effects, the model's group
  // bits, the set being lit and the sets' active chains, are read by nothing in the fill.)
  void ModelLight(PPCContext& ctx) {
    out_->flags |= kLightCalled;
    const ml::Block* b = light_.block;
    if (!b) {
      out_->errors |= 1u << kErrorLightUnported;
      return;
    }
    if (ctx.r3.u32 != in_.object || ctx.r4.u32 != in_.surface) out_->errors |= 1u << kErrorLightInputs;
    for (uint32_t i = 0; i < ml::kBlockBytes;) {  // [thread2] 2026-12-15 solids: runs, each inside one line
      if (!b->Written(i)) {
        ++i;
        continue;
      }
      const uint32_t at = i < kRowBytes ? ctx.r6.u32 + i : a_.light_quadwords + (i - kRowBytes);
      const uint32_t part_end = i < kRowBytes ? kRowBytes : ml::kBlockBytes;
      uint32_t count = 1;
      while (i + count < part_end && ((at + count) & 0xF) && b->Written(i + count)) ++count;
      m_.PutBytes(at, b->image + i, count);
      i += count;
    }
    if (b->flags & ml::kSunFound) m_.StoreU32(a_.sun_record, b->sun_data);
    m_.StoreU32(a_.mode_copy, b->mode_word);
  }
  // 0x82140A90 (cod3mp 0x82158848), code 0x10: the bones into the game's own bone constants (0x829118E0..); nothing
  // at the entry's target. The native draw skins from list N's skeleton itself (A2.md 2.4).
  void Bones(PPCContext&) { out_->flags |= kBones; }
  // 0x82154ED0 (cod3mp 0x8216CDC8), code 0x13 (r3 the entry): the bones copied into a ring, and at the target the
  // ring slot's number / 512, a counter of the game's draws. No native reader takes it (A2.md 2.4): refused.
  void BoneRing(PPCContext& ctx) {
    out_->flags |= kBoneRing;
    m_.MarkUnknown(m_.LoadU32(ctx.r3.u32 + kEntryTarget), 4);
  }

 private:
  const Addresses& a_;
  const Inputs& in_;
  const LightResult& light_;
  PassMemory& m_;
  Values* out_;
};

namespace {
#include "pass_fill.inc"  // made at build time by tools/gen_pass_fill.py into the build folder
}  // namespace

bool FillUnpinned() {
#if defined(COD3_PASS_FILL_UNPINNED)
  return true;  // gen_pass_fill.py --unpinned: a parity build proving a new SDK's form (never a release)
#else
  return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------

bool Compute(const ml::GuestView& view, const Addresses& a, const Inputs& in, const LightResult& light,
             Values* out) {
  out->state = in.state;
  out->object = in.object;
  out->surface = in.surface;
  out->scene = in.scene;
  out->values = view.U32(in.state + kStateValues);
  out->flags = 0;
  out->errors = 0;

  PPCContext ctx{};
  PassMemory& m = out->memory;
  m.Begin(view.base, &ctx.r29.u32);
  m.Seed(a.current_scene, in.scene);
  m.Seed(a.sun_record, light.sun_record_before);
  ctx.r1.u64 = kStackTop - 0x100;  // room above for the caller's frame the fill's prologue doesn't touch
  ctx.r3.u64 = in.state;
  ctx.r4.u64 = in.object;
  ctx.r5.u64 = in.surface;
  const uint32_t caller_csr = simde_mm_getcsr();
  ctx.fpscr.csr = caller_csr;  // the generated code's flush switches test this cached word, as the game's context's

  FillHooks hooks(a, in, light, m, out);
  Fill(ctx, m, hooks);
  simde_mm_setcsr(caller_csr);

  if (m.stale_read()) out->errors |= 1u << kErrorStaleStack;
  if (m.full()) out->errors |= 1u << kErrorMemoryFull;
  out->sun_after = m.LoadU32(a.sun_record);
  constexpr uint32_t kUnported = 1u << kErrorLightUnported | 1u << kErrorLightInputs | 1u << kErrorMemoryFull;
  return (out->errors & kUnported) == 0;
}

// [rexglue-native thread2] 2026-12-15 solids: see the header. solids1215/run.sh checks it against the fill itself.
SunWord SunWords(const ml::GuestView& view, const SunInputs& in, uint32_t code, uint32_t words[3]) {
#if defined(COD3_MP)
  constexpr uint32_t kSunColor = 0x825B2970, kAmbientFloat = 0x825B26D8;
#else
  constexpr uint32_t kSunColor = 0x829112A0, kAmbientFloat = 0x825A2338;  // the light block's first quadword
#endif
  constexpr uint32_t kObjectSun = 0x90, kSunPlace = 0x30;
  switch (code) {
    case 0x35: {
      uint32_t from = 0;
      if (in.color_target && in.sun_after) {
        from = view.U32(in.object + kObjectSun);
        if (!from) from = in.sun_after;
      }
      if (!from) return kSunWordOwn;
      const uint32_t at = (from + kSunPlace) & ~0xFu;  // lvx
      for (uint32_t i = 0; i < 3; ++i) words[i] = view.U32(at + 4 * i);
      return kSunWordMade;
    }
    case 0x37: {
      if (kSunColorFromLight && in.color_target) {
        if (!in.block) return kSunWordFill;
        for (uint32_t i = 0; i < 12; ++i) {
          if (!in.block->Written(i)) return kSunWordFill;
        }
        for (uint32_t i = 0; i < 3; ++i) words[i] = Big32(in.block->image + 4 * i);
        return kSunWordMade;
      }
      for (uint32_t i = 0; i < 3; ++i) words[i] = view.U32(kSunColor + 4 * i);
      return kSunWordMade;
    }
    case 0x2A: {
      uint32_t bits = view.U32(kAmbientFloat);
      if ((bits & 0x7F800000u) == 0x7F800000u && (bits & 0x007FFFFFu)) bits |= 0x00400000u;  // lfs, stfs
      words[0] = words[1] = words[2] = bits;
      return kSunWordMade;
    }
    default:
      return kSunWordFill;
  }
}

Answer Read(const Values& values, uint32_t address, uint32_t size, uint8_t* into) {
  if (size == 0 || size > 64) return kAnswerRefused;
  uint32_t done = 0, written = 0;
  while (done < size) {  // [thread2] 2026-12-15 solids: a line at a time
    const uint32_t at = address + done, count = size - done < 16 - (at & 0xF) ? size - done : 16 - (at & 0xF);
    uint32_t unknown = 0;
    written += values.memory.Bytes(at, into + done, count, &unknown);
    if (unknown) return kAnswerRefused;
    done += count;
  }
  const bool any = written != 0, all = written == size;
  return !any ? kAnswerNone : all ? kAnswerAll : kAnswerPartly;
}

}  // namespace cod3::passvalues
