// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: host render nodes (native renderer only).
//
// The native world pass (world_pass.cpp) builds render nodes and mesh objects for the world cells the game's own
// 16:9 walk leaves out, byte for byte as the game's nglListAddMesh 0x8214CD00 and the materials' AddNode functions
// (the generic AddSurface 0x82145088 and the old classes' simple AddNodes) would have built them, but in host memory:
// nothing is written to guest memory. Each node and object gets a guest-style address (a handle) inside a window
// that no game node, object, material or surface can have: part of the program's own code (0x820C0000-0x82540000,
// code in both programs: campaign 0x820A0000-0x82578E8C, cod3mp 0x820B0000-0x825A21D4). Nothing on the native side
// reads code bytes there.
//
// The one accessor layer: every reader that turns a guest address into a host pointer asks Route() first (ngl_side's
// g::At, so g::ReadU32 / ReadF32 / ReadU16 and every g::At caller; model_light's GuestView, so model_light and
// pass_values). An address in the window, while host nodes exist, reads the host image; any other address reads the
// guest as before. So the ~60 node-to-draw reads (material, shader state, technique, object, surface, parameters)
// need no special case: they read a host node exactly as they read a game node. With the world pass off the window is
// never active and Route() returns nullptr for every address, so nothing changes.
//
// The images are stored big-endian, as guest memory is, and laid out as the game's allocator would lay them out (the
// object's parameter copy right after its 160 bytes, so the reads past +0xA0 the native side makes of an object see
// what they would see after a game object).

#pragma once

#include <atomic>
#include <cstdint>

namespace cod3::hostnodes {

constexpr uint32_t kWindowBase = 0x820C0000u;
constexpr uint32_t kSlotBytes = 0x24000u;  // 144 KB: one view's host nodes (an arena)
constexpr uint32_t kSlots = 32;            // views in flight: 4 views x 6 frames, and room
constexpr uint32_t kWindowBytes = kSlotBytes * kSlots;
static_assert(kWindowBase + kWindowBytes <= 0x82578E8Cu, "the window stays inside both programs' code");
constexpr uint32_t kPad = 64;  // the window's host buffer is this much longer: a read that starts inside stays inside

// The window's host bytes (world_pass.cpp) and whether any host node was made since start-up.
extern uint8_t* const g_window;
extern std::atomic<bool> g_active;

// True for an address in the window (a host node's or object's handle). Cheap; no state.
inline bool Is(uint32_t address) { return address - kWindowBase < kWindowBytes; }

// The host bytes of a window address while host nodes exist; nullptr otherwise (the caller reads the guest).
inline uint8_t* Route(uint32_t address) {
  if (address - kWindowBase >= kWindowBytes || !g_active.load(std::memory_order_relaxed)) return nullptr;
  return g_window + (address - kWindowBase);
}

}  // namespace cod3::hostnodes
