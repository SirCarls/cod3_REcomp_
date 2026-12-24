// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: the static-model draw for the native world pass, run
// as the generated code on the port's own memory (see model_draw.h).
//
// Why it is exact: the draw is the generated code itself (model_draw.inc, transcribed line for line by
// tools/gen_model_draw.py and pinned by hash), the same simde calls on the same PPCContext fields, the same
// double-then-float scalar steps and the same flush switches on the same cached FPSCR word (ctx.fpscr.csr starts as
// this thread's MXCSR, which is put back after each draw). Only memory differs, as DrawMemory below routes it. Built
// with -ffp-contract=off and -ffp-model=strict like pass_values.cpp and the generated code's own build, so the compiler
// moves no float operation across a flush switch. The transcription was checked against the generated code on the CPU
// (worldpass/tools/model_draw_test.cpp: every transcribed function, both programs, the same writes and registers).

#include "game/model_draw.h"

#include <cstring>
#include <unordered_map>
#include <vector>

#include <rex/platform.h>
#include <rex/ppc.h>  // PPCContext, VectorMaskL and the vector helpers the generated code calls

#include "game/host_nodes.h"

#if !(defined(__x86_64__) || defined(_M_X64))
#error "model_draw.cpp runs the x86 generated code's float mode (MXCSR); an ARM64 host needs the ARM64 generated code"
#endif

namespace cod3::modeldraw {
namespace {

namespace hn = cod3::hostnodes;

// The frame allocator's word (the list memory's next free byte): 0x82150A20, nglListAddMesh and every AddNode bump it
#if defined(COD3_MP)
constexpr uint32_t kAllocWord = 0x82A8C144u;
#else
constexpr uint32_t kAllocWord = 0x8290E9BCu;
#endif
constexpr uint32_t kSceneHeads[4] = {0x334, 0x338, 0x344, 0x34C};  // opaque, blended, late, decals (both programs)
constexpr uint32_t kModelStamp = 228;   // 0x8242AB68 writes float(view) here before the draw
constexpr uint32_t kRecordBytes = 228;  // the model's own bytes the draw keeps (everything before the stamp)
constexpr size_t kMaxRecords = 8192;    // more models than any level has; past it all records are dropped

// The port's own stack: guest addresses no game data uses (below the image and every heap), as pass_values.h's
constexpr uint32_t kStackBottom = 0x00100000u;
constexpr uint32_t kStackTop = 0x00110000u;

#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && defined(REX_ARCH_ARM64))
constexpr uint32_t kHighViewOffset = 0x1000;  // as REX_PHYS_HOST_OFFSET maps the 0xE0000000 view
#else
constexpr uint32_t kHighViewOffset = 0;
#endif

struct Failed {
  Failure reason;
  uint32_t at;
};

// ---------------------------------------------------------------------------------------------------------------
// DrawMemory: the generated code's memory macros (model_draw.inc calls these in place of REX_LOAD_* / REX_STORE_*
// and the REX_RAW_ADDR loads and stores)
// ---------------------------------------------------------------------------------------------------------------

class DrawMemory {
 public:
  static constexpr uint32_t kLines = 1u << 16;  // a power of two; a view's draws write some thousands of lines

  void BeginView(uint8_t* base, uint32_t slot_begin, uint32_t slot_end, bool watch) {
    base_ = base;
    watch_ = watch;
    slot_begin_ = slot_begin;
    slot_end_ = slot_end;
    if (++generation_ == 0) {  // after 2^32 views the old lines' numbers come round: clear them once
      for (Line& line : lines_) line.generation = 0;
      generation_ = 1;
    }
    used_ = 0;
    undo_.clear();
    logging_ = false;
  }
  uint32_t used() const { return used_; }
  uint64_t TakeStaleReads() {
    const uint64_t n = stale_reads_;
    stale_reads_ = 0;
    return n;
  }
  uint64_t TakeEscapedWrites() {
    const uint64_t n = escaped_;
    escaped_ = 0;
    return n;
  }

  // The undo log: from Mark on, every write records what it replaced; Rollback puts it back.
  void Mark() {
    undo_.clear();
    logging_ = true;
  }
  void Commit() {
    undo_.clear();
    logging_ = false;
  }
  void Rollback() {
    for (size_t i = undo_.size(); i-- > 0;) {
      const Undo& u = undo_[i];
      if (u.line) {
        if (Escapes(u.line->bytes, 16)) continue;
        u.line->written = u.written;
        std::memcpy(u.line->bytes, u.bytes, 16);
      } else if (!Escapes(Window(u.address), 16)) {
        std::memcpy(Window(u.address), u.bytes, 16);
      }
    }
    Commit();
  }

  [[noreturn]] void Unknown(uint32_t target) { throw Failed{kFailUnknownCall, target}; }

  simde__m128i Load16(uint32_t address) {
    alignas(16) uint8_t bytes[16];
    Read(address, bytes, 16);
    return simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(bytes));
  }
  void Store16(uint32_t address, simde__m128i value) {
    alignas(16) uint8_t bytes[16];
    simde_mm_store_si128(reinterpret_cast<simde__m128i*>(bytes), value);
    Write(address, bytes, 16);
  }
  uint8_t LoadU8(uint32_t address) {
    uint8_t v;
    Read(address, &v, 1);
    return v;
  }
  uint16_t LoadU16(uint32_t address) {
    uint8_t b[2];
    Read(address, b, 2);
    return uint16_t(b[0] << 8 | b[1]);
  }
  uint32_t LoadU32(uint32_t address) {
    uint8_t b[4];
    Read(address, b, 4);
    return uint32_t{b[0]} << 24 | uint32_t{b[1]} << 16 | uint32_t{b[2]} << 8 | b[3];
  }
  uint64_t LoadU64(uint32_t address) { return uint64_t{LoadU32(address)} << 32 | LoadU32(address + 4); }
  void StoreU8(uint32_t address, uint8_t value) { Write(address, &value, 1); }
  void StoreU16(uint32_t address, uint16_t value) {
    const uint8_t b[2] = {uint8_t(value >> 8), uint8_t(value)};
    Write(address, b, 2);
  }
  void StoreU32(uint32_t address, uint32_t value) {
    const uint8_t b[4] = {uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value)};
    Write(address, b, 4);
  }
  void StoreU64(uint32_t address, uint64_t value) {
    StoreU32(address, uint32_t(value >> 32));
    StoreU32(address + 4, uint32_t(value));
  }

  // A byte the draws wrote in the overlay (false: none; the window's bytes are not asked here)
  bool Written(uint32_t address, uint8_t* value) const {
    const Line* l = Find(address & ~0xFu);
    if (!l || !((l->written >> (address & 0xF)) & 1)) return false;
    *value = l->bytes[address & 0xF];
    return true;
  }
  // Every overlay byte the draws wrote this view: visit(address, byte)
  template <typename Visit>
  void ForEachWritten(Visit&& visit) const {
    for (const Line& l : lines_) {
      if (l.generation != generation_) continue;
      for (uint32_t i = 0; i < 16; ++i)
        if ((l.written >> i) & 1) visit(l.address + i, l.bytes[i]);
    }
  }
  // The guest's own byte (never the overlay's, never a host node's)
  uint8_t GuestByte(uint32_t address) const {
    return base_[uint64_t{address} + (address >= 0xE0000000u ? kHighViewOffset : 0u)];
  }

 private:
  struct Line {
    uint32_t address = 0;     // 16-byte aligned
    uint32_t generation = 0;  // the view that owns it (0: never)
    uint16_t written = 0;     // which bytes the draws wrote
    uint8_t bytes[16] = {};
  };
  struct Undo {
    Line* line;        // an overlay line, or null for a window line at `address`
    uint32_t address;  // 16-byte aligned
    uint16_t written;
    uint8_t bytes[16];
  };

  uint8_t* Window(uint32_t address) const { return hn::g_window + (address - hn::kWindowBase); }

  // The guest-write watch (View::watch_writes, a debug switch): every store goes to the window's host bytes or to an
  // overlay line, by construction (the generator refuses any REX_ macro or `base` use in model_draw.inc, so every
  // store comes through Write). With the watch on, each store's real host destination is checked against those two
  // ranges; one outside them (guest memory above all) is counted and not written. The count must stay 0.
  bool Escapes(const uint8_t* to, uint32_t n) {
    if (!watch_) return false;
    const uintptr_t p = reinterpret_cast<uintptr_t>(to);
    const uintptr_t window = reinterpret_cast<uintptr_t>(hn::g_window);
    const uintptr_t overlay = reinterpret_cast<uintptr_t>(lines_);
    if (p >= window && p + n <= window + hn::kWindowBytes) return false;
    if (p >= overlay && p + n <= overlay + sizeof lines_) return false;
    ++escaped_;
    return true;
  }

  const Line* Find(uint32_t line) const {
    uint32_t slot = (line >> 4) * 2654435761u & (kLines - 1);
    for (uint32_t probe = 0; probe < kLines; ++probe, slot = (slot + 1) & (kLines - 1)) {
      const Line& l = lines_[slot];
      if (l.generation != generation_) return nullptr;  // an empty slot ends the probe (lines are never removed)
      if (l.address == line) return &l;
    }
    return nullptr;
  }
  Line* Take(uint32_t line) {
    uint32_t slot = (line >> 4) * 2654435761u & (kLines - 1);
    for (uint32_t probe = 0; probe < kLines; ++probe, slot = (slot + 1) & (kLines - 1)) {
      Line& l = lines_[slot];
      if (l.generation == generation_ && l.address == line) return &l;
      if (l.generation != generation_) {
        if (used_ * 4 >= kLines * 3) break;  // kept under 3/4 full so probes stay short
        l = Line{};
        l.address = line;
        l.generation = generation_;
        ++used_;
        return &l;
      }
    }
    throw Failed{kFailOverlayFull, line};
  }

  // Reads and writes, one 16-byte line at a time (the window starts on a 64 KB boundary: no line is partly in it)
  void Read(uint32_t address, uint8_t* out, uint32_t size) {
    while (size) {
      const uint32_t in_line = 16 - (address & 0xF);
      const uint32_t n = size < in_line ? size : in_line;
      if (hn::Is(address)) {
        std::memcpy(out, Window(address), n);
      } else {
        const Line* l = Find(address & ~0xFu);
        for (uint32_t i = 0; i < n; ++i) {
          const uint32_t a = address + i;
          if (l && ((l->written >> (a & 0xF)) & 1)) {
            out[i] = l->bytes[a & 0xF];
          } else if (a >= kStackBottom && a < kStackTop) {
            ++stale_reads_;  // the game's stack held something here; the port's holds nothing
            out[i] = 0;
          } else {
            out[i] = GuestByte(a);
          }
        }
      }
      address += n;
      out += n;
      size -= n;
    }
  }
  void Write(uint32_t address, const uint8_t* in, uint32_t size) {
    while (size) {
      const uint32_t in_line = 16 - (address & 0xF);
      const uint32_t n = size < in_line ? size : in_line;
      const uint32_t line = address & ~0xFu;
      if (hn::Is(address)) {
        if (address < slot_begin_ || address + n > slot_end_) throw Failed{kFailOutsideSlot, address};
        if (logging_) {
          Undo u{nullptr, line, 0, {}};
          std::memcpy(u.bytes, Window(line), 16);
          undo_.push_back(u);
        }
        if (!Escapes(Window(address), n)) std::memcpy(Window(address), in, n);
      } else {
        Line* l = Take(line);
        if (logging_) {
          Undo u{l, line, l->written, {}};
          std::memcpy(u.bytes, l->bytes, 16);
          undo_.push_back(u);
        }
        if (!Escapes(&l->bytes[address & 0xF], n)) {  // n bytes inside this one line
          for (uint32_t i = 0; i < n; ++i) {
            const uint32_t k = (address + i) & 0xF;
            l->bytes[k] = in[i];
            l->written |= uint16_t(1u << k);
          }
        }
      }
      address += n;
      in += n;
      size -= n;
    }
  }

  uint8_t* base_ = nullptr;
  uint32_t slot_begin_ = 0, slot_end_ = 0;
  uint32_t generation_ = 0, used_ = 0;
  uint64_t stale_reads_ = 0, escaped_ = 0;
  bool logging_ = false, watch_ = false;
  std::vector<Undo> undo_;
  Line lines_[kLines];
};

#include "model_draw.inc"  // made at build time by tools/gen_model_draw.py into the build folder

// ---------------------------------------------------------------------------------------------------------------
// The per-model lighting records
// ---------------------------------------------------------------------------------------------------------------

struct Record {
  uint8_t bytes[kRecordBytes];   // the draw's values
  uint8_t guest[kRecordBytes];   // the guest's own bytes when it was kept: a change means the game drew the model
  uint8_t written[kRecordBytes];  // 1: the draw wrote the byte
};

struct State {
  DrawMemory memory;
  View view{};
  uint32_t caller_csr = 0;
  uint32_t records_world = 0;
  std::unordered_map<uint32_t, Record> records;
  Counts counts;
};
State* g_state = nullptr;  // the game's thread only; made on first use (the overlay is 2 MB)

State& Get() {
  if (!g_state) g_state = new State();
  return *g_state;
}

uint32_t Bits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}

}  // namespace

void Begin(const View& view) {
  State& s = Get();
  s.view = view;
  s.caller_csr = simde_mm_getcsr();
  if (view.world != s.records_world || s.records.size() > kMaxRecords) {
    s.records.clear();
    s.records_world = view.world;
  }
  DrawMemory& m = s.memory;
  m.BeginView(view.base, view.top, view.end, view.watch_writes);
  // the view's starting state, as the draws would find it in the game's list memory and scene (not undone)
  m.StoreU32(kAllocWord, view.top);
  for (const uint32_t head : kSceneHeads) m.StoreU32(view.scene + head, view.list_end);
}

bool Draw(uint32_t model) {
  State& s = Get();
  DrawMemory& m = s.memory;

  m.Mark();
  PPCContext ctx{};
  try {
    // the kept record, if the guest's bytes are still the ones it was kept over
    if (auto it = s.records.find(model); it != s.records.end()) {
      const Record& r = it->second;
      bool same = true;
      for (uint32_t i = 0; i < kRecordBytes && same; ++i) same = m.GuestByte(model + i) == r.guest[i];
      if (!same) {
        s.records.erase(it);
        ++s.counts.records_dropped;
      } else {
        for (uint32_t i = 0; i < kRecordBytes; ++i)
          if (r.written[i]) m.StoreU8(model + i, r.bytes[i]);
        ++s.counts.records_kept;
      }
    }
    // 0x8242AB68's own steps before the call: the stamp, then r3 = the model
    m.StoreU32(model + kModelStamp, Bits(float(double(int64_t(int32_t(s.view.view))))));  // extsw, fcfid, frsp
    ctx.r1.u64 = kStackTop - 0x100;  // room above for the caller's frame the draw's prologue doesn't touch
    ctx.r3.u64 = model;
    ctx.fpscr.csr = s.caller_csr;  // the generated code's flush switches test this cached word, as the game's context's
    Md_Draw(ctx, m);
  } catch (const Failed& f) {
    m.Rollback();
    simde_mm_setcsr(s.caller_csr);
    ++s.counts.failed[f.reason];
    if (f.reason == kFailUnknownCall && (s.counts.unknown.size() < 64 || s.counts.unknown.count(f.at)))
      ++s.counts.unknown[f.at];
    return false;
  }
  m.Commit();
  simde_mm_setcsr(s.caller_csr);
  ++s.counts.drawn;

  Record r;
  bool any = false;
  for (uint32_t i = 0; i < kRecordBytes; ++i) {
    r.written[i] = m.Written(model + i, &r.bytes[i]) ? 1 : 0;
    if (!r.written[i]) r.bytes[i] = 0;
    r.guest[i] = m.GuestByte(model + i);
    any = any || r.written[i];
  }
  if (any) s.records[model] = r;
  return true;
}

Chains End() {
  State& s = Get();
  DrawMemory& m = s.memory;
  Chains out;
  out.top = m.LoadU32(kAllocWord);
  if (out.top < s.view.top || out.top > s.view.end) out.broken = true;
  for (int k = 0; k < 4 && !out.broken; ++k) {
    Chain& c = out.list[k];
    uint32_t node = m.LoadU32(s.view.scene + kSceneHeads[k]);
    uint32_t last = 0;
    while (node != s.view.list_end) {
      if (node < s.view.top || node + 8 > out.top || c.count > (hn::kSlotBytes >> 4)) {
        out.broken = true;  // never expected: every node the draws push is allocated in this view's slot
        break;
      }
      if (!c.head) c.head = node;
      last = node;
      ++c.count;
      node = m.LoadU32(node + 4);
    }
    c.tail = last;
  }
  s.counts.stale_stack_reads += m.TakeStaleReads();
  s.counts.escaped_writes += m.TakeEscapedWrites();
  s.counts.discarded_lines += m.used();
  if (out.broken) {  // nothing spliced; the slot's bytes past the old top stay unused
    Chains none;
    none.broken = true;
    none.top = s.view.top;
    return none;
  }
  return out;
}

const Counts& GetCounts() { return Get().counts; }

bool Unpinned() {
#if defined(COD3_MODEL_DRAW_UNPINNED)
  return true;
#else
  return false;
#endif
}

}  // namespace cod3::modeldraw
