// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: the native world pass (native renderer only; switch
// cod3_native_world_pass, off by default). See world_pass.cpp and host_nodes.h.

#pragma once

#include <cstdint>

namespace cod3::worldpass {

bool On();

// One view's host render lists, as the game's scene keeps its own: each a chain of host nodes (handles, see
// host_nodes.h) through +4, newest first, ended by the game's list end marker; 0 when the list has none.
// opaque: the scene's +0x334 list, blended +0x338, late +0x344, decals +0x34C.
struct HostLists {
  uint32_t opaque = 0, blended = 0, late = 0, decals = 0;
};

// The host lists the world pass made for `scene` (a view's scene, as nglListAddMesh's *0x8290E9A4 named it) in the
// frame being taken. Each view's lists are given once; nothing when the switch is off, at 16:9 or narrower, or when
// the scene had no world pass.
HostLists TakeHostLists(uint32_t scene);

}  // namespace cod3::worldpass
