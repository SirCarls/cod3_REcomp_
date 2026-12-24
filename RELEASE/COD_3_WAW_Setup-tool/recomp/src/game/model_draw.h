// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: the static-model draw for the native world pass
// (world_pass.cpp; native renderer only, cod3_native_world_pass).
//
// A static model in a cell at a wide picture's side (0x8242AB68's list at cell +52) is drawn by the game's own draw,
// campaign 0x82429478 [cod3mp 0x82440358], run as the generated code itself (model_draw.inc, made at build time from
// the player's recompiler output by tools/gen_model_draw.py, like pass_fill.inc), on the port's own memory:
//   - reads see the guest's bytes, the port's own earlier writes and the world pass's host nodes (host_nodes.h);
//   - the frame allocator's word is seeded with the view's arena top, so every light set, state block, object,
//     parameter copy and node the draw allocates is made inside this view's window slot, in host bytes;
//   - the scene's four list heads are seeded with the end marker, so the nodes the AddNodes push form chains the
//     world pass splices onto the view's host lists;
//   - every other write (the game's scratch globals, the stack, the model's own lighting record, statistics, the
//     submit's frame stamps on the mesh) goes to an overlay that is dropped after the view. Nothing is written to
//     guest memory.
// The model's lighting record (the bytes it writes in itself before the view stamp at +228: the lighting origin
// +0..8, the probe rows, the state +100) is kept per model in host memory, so the state machine goes 0 -> 2 as in the
// game, and dropped when the guest's own bytes there change (the game drew the model itself) or the world changes.
// A draw that can't finish (an indirect call to a function not transcribed, a write past the view's slot, the
// overlay full) is rolled back whole: its nodes, allocations and record are as if it never ran, and it is counted.

#pragma once

#include <cstdint>
#include <map>

namespace cod3::modeldraw {

// What a view hands the draws.
struct View {
  uint8_t* base;       // guest memory
  uint32_t scene;      // the view's scene (nglListAddMesh's *0x8290E9A4 [0x82A8C12C])
  uint32_t top, end;   // the view's arena in the window: the next free byte and the slot's end
  uint32_t list_end;   // the lists' end marker (the value the game's empty lists hold)
  uint32_t world;      // tr +656: the records are dropped when it changes
  uint32_t view;       // tr +0x0C: the view counter (0x8242AB68 stamps the model's +228 with it as a float)
  bool watch_writes = false;  // the guest-write watch (cod3_debug_world_pass_guest_writes): check every store
};

enum Failure : int {
  kFailUnknownCall = 0,  // an indirect call to a function model_draw.inc doesn't have (by address in `unknown`)
  kFailOutsideSlot,      // a write into the window outside this view's slot (the arena is full)
  kFailOverlayFull,      // more distinct 16-byte lines written in one view than the overlay holds
  kFailKinds
};

struct Counts {
  uint64_t drawn = 0;                    // models whose draw ran to the end
  uint64_t failed[kFailKinds] = {};      // models rolled back, by reason
  uint64_t records_kept = 0;             // draws that started from a kept lighting record
  uint64_t records_dropped = 0;          // kept records dropped because the guest's bytes changed
  uint64_t stale_stack_reads = 0;        // reads of the port's stack bytes no draw had written (read as 0)
  uint64_t discarded_lines = 0;          // overlay lines dropped after views (scratch, statistics, stamps)
  std::map<uint32_t, uint64_t> unknown;  // kFailUnknownCall by target
  uint64_t escaped_writes = 0;           // (watch on) stores whose host destination was neither the window's bytes
                                         // nor an overlay line, guest memory above all; not written. Must stay 0.
};

// One list's nodes the view's draws pushed: newest first through +4, `tail` the oldest (its +4 the end marker).
struct Chain {
  uint32_t head = 0, tail = 0;
  uint64_t count = 0;
};
struct Chains {
  Chain list[4];     // 0 opaque (scene +0x334), 1 blended (+0x338), 2 late (+0x344), 3 decals (+0x34C)
  uint32_t top = 0;  // the arena's next free byte after the draws
  bool broken = false;  // a chain didn't end at the marker inside the slot (never expected): none is spliced
};

// The calls, in order, on the game's thread: Begin, Draw for each model, End.
void Begin(const View& view);
bool Draw(uint32_t model);
Chains End();

const Counts& GetCounts();

// True when model_draw.inc was made with --unpinned (a parity build proving a new SDK's form; never a release).
bool Unpinned();

}  // namespace cod3::modeldraw
