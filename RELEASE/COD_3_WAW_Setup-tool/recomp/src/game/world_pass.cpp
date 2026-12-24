// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: the native world pass, the root fix for the world
// cells missing at the sides of a picture wider than 16:9 (native renderer only; cod3_native_world_pass, off).
//
// Why cells go missing. Each view, the game's world pass 0x8242E168 [cod3mp 0x82446170] walks the level's cells and
// portals from the camera's cell (R_CellForCamera 0x8241C190) inside the view volume R_SetupFrustum 0x82426858 builds
// from tr's fov_x (tr +320). fov_x is the game's own (CG_CalcFov's, made for 16:9); the picture is wider (Hor+: the
// same fov_y, the picture's shape A through nglSetAspect). A cell seen only through a portal at the side of the
// picture is never reached, never stamped (cell +0x30 = the view counter tr +0x0C) and its meshes never added, so no
// render node exists for it. The owner's rule (native rendering only) keeps the game's own volume as it is: it decides
// the drawn bit (model +0xC4) that animation detail and the AI read.
//
// What this does, per view, with nothing written to guest memory (addresses campaign, cod3mp in brackets):
//   1. After the game's world pass returns (the hook below calls the game's first and changes no register), it reads
//      this view's camera and fov_y from tr, the near and far planes the game set up (walk block +0x90, *(+0xD4)),
//      the start cell, the occlusion switch, and makes the picture's side planes with the game's own arithmetic
//      (world_pass_math.h) from the picture's fov_x, 2 atan(tan(fov_y / 2) A), A the shape this view was given.
//   2. It walks the same cells and portals from the same start with those planes, as 0x8242C900 does.
//   3. Each reached cell the game's walk did not stamp this view is drawn as the game's cell draw 0x82427230 would:
//      each of its meshes (cell +0x44, +0x40 of them, the game's index rule) through nglListAddMesh 0x8214CD00
//      [0x82164BA8] with the identity matrix, no parameters, no material and the cell callback 0x8241FCE8
//      [0x82437C78], then the list submit 0x8214C2B8 [0x82164160]: each surface's material class's AddNode (its
//      class vtable's fourth entry) makes the render node. All of it ported, operation for operation as the generated
//      code (flush mode where the code sets it), into host memory (host_nodes.h): the 160-byte object (matrix, the
//      matrix times the view matrix transposed, the mesh or the LOD 0x8214C708 [0x821645B0] picks from the centre's
//      view depth, the default material, a copy of the default parameters right after it, the scale), the view
//      sphere test 0x820C1A18 [0x820D2080] against the scene's planes (scene +656, the picture's), and the nodes:
//        - the generic AddSurface 0x82145088 [0x8215CE50]: the technique (the material's index into the shader
//          state's table, or with parameter flag 0x100 the first entry with bit 4), the decal / blended / opaque /
//          late choice, the sort key, the distance rule (0x825A231C, scene +48, 0x8291122C, scene +808, the render
//          parameter bit 0x82911274, 0x824F4928 [cod3mp's inline list test]) and 0x82A2ABC4 (campaign only);
//        - the old classes' simple AddNodes (table kSimpleAddNodes, made from their disassembly by
//          tools/addnode_table.py and checked there against each template's exact shape, both programs): node size,
//          node vtable, key, the byte or word they set, cdWorld's and cdWorldBlend's sphere test 0x820D2D18;
//        - 0x82144CA8 [0x8215CA98] (a bare blr): no node, as in the game.
//      The nodes go into this view's host lists (as the scene's +0x334 / +0x338 / +0x344 / +0x34C, newest first, ended
//      by the game's end marker), which ngl_side's TakeScene takes with the scene's own lists (TakeHostLists).
//   4. The static models (0x8242AB68's list at cell +52) in every reached cell that the game did not draw this view
//      (+228 is not this view's stamp) and whose box is inside the picture's planes (0x8241C6A8, ported): each is
//      drawn by the game's own draw 0x82429478 [0x82440358], run as the generated code on the port's own memory
//      (model_draw.h / model_draw.cpp, model_draw.inc made at build time by tools/gen_model_draw.py): its light set,
//      state block, objects and nodes are allocated in this view's arena, its nodes are spliced onto the view's
//      host lists in front of the cell meshes' (newer, as in the game's list), and its lighting record (+0..8, the
//      probe rows, the state +100) is kept per model in host memory. Nothing is written to guest memory.
//   5. Gaps (each counted; the log line names them): a material whose AddNode is none of the above (by address), a
//      scene with its state flush pending (0x8212D0E8 would write guest memory), a view whose arena is full, and a
//      static model whose draw could not finish (an indirect call model_draw.inc doesn't have, by address; its arena
//      full; the overlay full): it is rolled back whole and counted as not drawn.
//
// Nothing extra at 16:9 or narrower, by construction: the pass runs only when the picture's tan(fov_x / 2) is above
// the game's by more than 1 part in 10,000, and even then a cell the game stamped is never added. Split screen: each
// view is its own call of the world pass with its own camera, fov, shape and scene, and gets its own arena and lists.
// The game's globals the ports read are read right after the game's own world pass for that view, as its own cell
// draws read them.

#include "game/world_pass.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc.h>
#include <rex/ppc/func.h>

#include "game/console_math.h"
#include "game/host_nodes.h"
#include "game/model_draw.h"
#include "game/ultrawide.h"
#include "game/world_pass_math.h"

#if defined(__clang__)
#pragma clang fp contract(off)
#pragma STDC FP_CONTRACT OFF
#endif

REXCVAR_DEFINE_BOOL(cod3_native_world_pass, false, "cod3/Display",
                    "Native renderer, pictures wider than 16:9: the world cells at the picture's sides that the game's "
                    "own 16:9 walk leaves out are found and drawn natively (the game's own state is not touched)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_world_pass_guest_writes, false, "cod3",
                    "Debug: check every store the native world pass and its static-model draw make, and count any "
                    "whose destination is not their own host memory (guest memory above all; such a store is not "
                    "made). Shown in the world pass's log line; it must read 0. For proof runs; costs a little time")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::hostnodes {
namespace {
alignas(64) uint8_t g_window_bytes[kWindowBytes + kPad];
}  // namespace
uint8_t* const g_window = g_window_bytes;
std::atomic<bool> g_active{false};
}  // namespace cod3::hostnodes

namespace cod3::worldpass {
namespace {

namespace hn = cod3::hostnodes;

// ---------------------------------------------------------------------------
// Addresses
// ---------------------------------------------------------------------------

struct Addresses {
  uint32_t tr;              // +0x0C the view counter, +0x10 origin, +0x1C/+0x28/+0x34 the axes, +320 / +324 fov_x /
                            // fov_y, +648 flags (bit 0: no world pass), +656 the world
  uint32_t walk;            // the walk block: +0 the walk's origin, +0x90 the near plane, +0xD0 / +0xD4 the near and
                            // far planes' pointers (0x8241C6A8 reads them)
  uint32_t start_cell;      // the camera's cell (R_CellForCamera's result; < 0: outside)
  uint32_t portals_off;     // a dvar: its +0x20 set, the game draws the camera's cell only
  uint32_t occlusion;       // set: a cell with +0x4C set is not drawn by the walk
  uint32_t scene;           // the ngl list nglListAddMesh adds to (the view's scene)
  uint32_t frame;           // NGL's frame number (the render job adds 1 a frame): the arenas' age
  uint32_t list_end;        // the lists' end marker (a pointer to it)
  uint32_t default_scale, perm, sphere_consts, default_params, default_material;  // nglListAddMesh's
  uint32_t cb_enable, cb_block, cb_extra_radius, cb_point;  // the cell callback's
  uint32_t generic_add, generic_vtable, no_node_add;        // AddSurface, the generic node's vtable, the bare blr
  uint32_t near_scale, one, zero, param_bit, far_scale;     // AddSurface's globals
  uint32_t blend_all;       // campaign: AddSurface's 0x82A2ABC4 (every node blended); cod3mp: none (0)
  uint32_t tech_search;     // cod3mp: AddSurface's 0x825D69B4 (search the technique table always); campaign: none
  uint32_t busy_list;       // 0x824F4928's list (campaign: counts entries with byte +25; cod3mp: not empty)
};
#if defined(COD3_MP)
constexpr Addresses kA{0x82C9A040u, 0x82C91EC0u, 0x825D5CF4u, 0x82BA33F0u, 0x82BCC8A8u, 0x82A8C12Cu, 0x82A8C1A0u,
                       0x825B2570u, 0x82001570u, 0x8201D910u, 0x820640A0u, 0x82A8FAF0u, 0x825C34FCu,
                       0x82BCC9B4u, 0x82BCC978u, 0x820856BCu, 0x82C900A0u,
                       0x8215CE50u, 0x8201D75Cu, 0x8215CA98u,
                       0x825B26BCu, 0x82001570u, 0x82001574u, 0x82A8E184u, 0x82A8E13Cu,
                       0u, 0x825D69B4u, 0x825FEF40u};
#else
constexpr Addresses kA{0x82AAD790u, 0x82AA5610u, 0x825CCEA8u, 0x82A11C10u, 0x82A2ABD8u, 0x8290E9A4u, 0x8290F28Cu,
                       0x825A1B34u, 0x820014D0u, 0x8201C5C0u, 0x820654F0u, 0x82912BE0u, 0x825B315Cu,
                       0x82A2AC6Cu, 0x82A2AC30u, 0x8207CA00u, 0x82AA4DE0u,
                       0x82145088u, 0x8201C3FCu, 0x82144CA8u,
                       0x825A231Cu, 0x820014D0u, 0x820014D4u, 0x82911274u, 0x8291122Cu,
                       0x82A2ABC4u, 0u, 0x825F51A0u};
#endif

constexpr uint32_t kTrViewCount = 0x0C, kTrOrigin = 0x10, kTrAxis = 0x1C, kTrFovX = 320, kTrFovY = 324;
constexpr uint32_t kTrFlags = 648, kTrWorld = 656;
constexpr uint32_t kWalkNear = 0x90, kWalkNearAt = 0xD0, kWalkFar = 0xD4;
constexpr uint32_t kWorldCells = 0x100;
constexpr uint32_t kCellsCount = 0x18, kCellsArray = 0x1C, kCellSize = 0x50;
constexpr uint32_t kCellPortals = 0x20, kCellPortalCount = 0x24, kCellStamp = 0x30, kCellModels = 0x34;
constexpr uint32_t kCellMeshCount = 0x40, kCellMeshes = 0x44, kCellOccluded = 0x4C;
constexpr uint32_t kPortalSize = 0x30, kPortalTo = 0x20, kPortalCorners = 0x24, kPortalCornerCount = 0x28;
constexpr uint32_t kModelBox = 160, kModelStamp = 228;
constexpr uint32_t kScenePending = 1032;
constexpr uint32_t kSceneSize = 48, kSceneView = 368, kSceneViewMatrix = 432, kScenePlanes = 656, kSceneTarget = 808;
constexpr uint32_t kObjectBytes = 160, kParamBytes = 32, kGenericBytes = 32;
constexpr int kMaxDepth = 64, kMaxCells = 1 << 14, kMaxPortals = 1024, kMaxMeshes = 4096, kMaxModels = 4096;
constexpr float kWiderBy = 1.0001f;  // the gate: the picture's tan(fov_x/2) over the game's
constexpr uint32_t kKeepFrames = 6;  // an arena is reused 6 NGL frames after it was made (taken, held, drawn)

// The old classes' simple AddNodes: tools/addnode_table.py's rows (A: key *(*G + 12); B: a constant key; C: A and a
// byte; D: A with the top bit; E: cdWorld's (the sphere test 0x820D2D18, word +24 = its 0, byte +28); F: the sphere
// test and A). All push onto the opaque list (+820, count +828).
struct SimpleAddNode {
  uint32_t add;         // the AddNode (the class vtable's fourth entry)
  uint32_t size;        // the node's bytes (the allocator's bump)
  uint32_t vtable;      // the node's vtable (its Render is the third entry)
  uint32_t key_global;  // key = *(*key_global + 12) | key_or; 0: key = key_const
  uint32_t key_const, key_or;
  uint32_t byte_at, byte_value;  // a byte the AddNode sets (0: none)
  bool word24;          // +24 = the sphere test's result (0)
  bool sphere;          // 0x820D2D18 first: no node when the surface's sphere is outside the scene's planes
};
constexpr SimpleAddNode kSimpleAddNodes[] = {
#if defined(COD3_MP)
    {0x820E7090u, 28, 0x82001D98u, 0x82A86B5Cu, 0x00000000u, 0x80000000u, 0, 0, false, false},  // D
    {0x820E9868u, 96, 0x82001FB8u, 0x82A86B7Cu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EA3F0u, 24, 0x820020A4u, 0x82A86B94u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EB768u, 24, 0x82002F10u, 0x82A86FE0u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EBF60u, 24, 0x82002F58u, 0x82A86FE4u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EC738u, 24, 0x82002F9Cu, 0x82A86FE8u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EEE08u, 24, 0x820031A0u, 0x82A8704Cu, 0x00000000u, 0x80000000u, 0, 0, false, false},  // D
    {0x820EF648u, 24, 0x820031F0u, 0x82A87050u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820EFE68u, 24, 0x8200322Cu, 0x82A87054u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F0810u, 24, 0x82003274u, 0x82A87058u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F0EE0u, 24, 0x82003348u, 0x82A8705Cu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F19A8u, 24, 0x820033FCu, 0x82A87060u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F2178u, 24, 0x82003448u, 0x82A87064u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F2488u, 28, 0x82003494u, 0x82A87068u, 0x00000000u, 0x00000000u, 24, 1, false, false},  // C
    {0x820F2AC8u, 28, 0x82003494u, 0x82A8706Cu, 0x00000000u, 0x00000000u, 24, 0, false, false},  // C
    {0x820F3720u, 24, 0x8200353Cu, 0x00000000u, 0xFFFFFFFEu, 0x00000000u, 0, 0, false, false},  // B
    {0x820F2FA8u, 24, 0x82003564u, 0x00000000u, 0xFFFFFFFEu, 0x00000000u, 0, 0, false, false},  // B
    {0x820F4580u, 24, 0x820036D0u, 0x00000000u, 0xFFFFFFFFu, 0x00000000u, 0, 0, false, false},  // B
    {0x820F4958u, 32, 0x8200371Cu, 0x82A8707Cu, 0x00000000u, 0x00000000u, 28, 1, true, true},    // E
    {0x820F5060u, 24, 0x82003800u, 0x82A87080u, 0x00000000u, 0x00000000u, 0, 0, false, true},    // F
    {0x820F6B10u, 24, 0x820039A8u, 0x82A87090u, 0x00000000u, 0x00000000u, 0, 0, false, true},    // F
    {0x820F77A0u, 24, 0x820039F8u, 0x82A8709Cu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820F7FF8u, 32, 0x8200371Cu, 0x82A870A0u, 0x00000000u, 0x00000000u, 28, 0, true, true},    // E (cdWorld)
    {0x820F8C18u, 24, 0x82003AE8u, 0x82A870ACu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
#else
    {0x820D4EE8u, 28, 0x82001D2Cu, 0x82909ECCu, 0x00000000u, 0x80000000u, 0, 0, false, false},  // D
    {0x820D7778u, 96, 0x82001F58u, 0x82909EECu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A (cdSimpleUVAnim)
    {0x820D8300u, 24, 0x82002044u, 0x82909F04u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820D96C8u, 24, 0x82002ED0u, 0x8290A350u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820D9EC0u, 24, 0x82002F18u, 0x8290A354u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DA698u, 24, 0x82002F5Cu, 0x8290A358u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DCD70u, 24, 0x82003160u, 0x8290A3BCu, 0x00000000u, 0x80000000u, 0, 0, false, false},  // D (cdDecal)
    {0x820DD5F8u, 24, 0x820031B4u, 0x8290A3C0u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DDE18u, 24, 0x820031F0u, 0x8290A3C4u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DE7C0u, 24, 0x82003238u, 0x8290A3C8u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DEE48u, 24, 0x82003308u, 0x8290A3CCu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820DF910u, 24, 0x820033BCu, 0x8290A3D0u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820E00E0u, 24, 0x82003408u, 0x8290A3D4u, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A (cdSimplePrelit)
    {0x820E03F0u, 28, 0x82003454u, 0x8290A3D8u, 0x00000000u, 0x00000000u, 24, 1, false, false},  // C
    {0x820E0A30u, 28, 0x82003454u, 0x8290A3DCu, 0x00000000u, 0x00000000u, 24, 0, false, false},  // C
    {0x820E16D0u, 24, 0x820034FCu, 0x00000000u, 0xFFFFFFFEu, 0x00000000u, 0, 0, false, false},  // B
    {0x820E0F10u, 24, 0x82003524u, 0x00000000u, 0xFFFFFFFEu, 0x00000000u, 0, 0, false, false},  // B
    {0x820E2540u, 24, 0x82003690u, 0x00000000u, 0xFFFFFFFFu, 0x00000000u, 0, 0, false, false},  // B
    {0x820E2918u, 32, 0x820036DCu, 0x8290A3ECu, 0x00000000u, 0x00000000u, 28, 1, true, true},    // E
    {0x820E3020u, 24, 0x820037C0u, 0x8290A3F0u, 0x00000000u, 0x00000000u, 0, 0, false, true},    // F
    {0x820E4AD0u, 24, 0x82003968u, 0x8290A400u, 0x00000000u, 0x00000000u, 0, 0, false, true},    // F (cdWorldBlend)
    {0x820E5760u, 24, 0x820039B8u, 0x8290A40Cu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A
    {0x820E5FB8u, 32, 0x820036DCu, 0x8290A410u, 0x00000000u, 0x00000000u, 28, 0, true, true},    // E (cdWorld)
    {0x820E6BD8u, 24, 0x82003AA8u, 0x8290A41Cu, 0x00000000u, 0x00000000u, 0, 0, false, false},  // A (cdBackground)
#endif
};

// ---------------------------------------------------------------------------
// Memory: guest reads (through the window for host images) and host writes. Never a guest write.
// ---------------------------------------------------------------------------

#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && defined(REX_ARCH_ARM64))
constexpr uint32_t kHighViewOffset = 0x1000;  // as the SDK maps the 0xE0000000 view (ngl_side's g::At)
#else
constexpr uint32_t kHighViewOffset = 0;
#endif
inline const uint8_t* Mem(uint8_t* base, uint32_t a) {
  if (const uint8_t* host = hn::Route(a)) return host;
  return base + a + (a >= 0xE0000000u ? kHighViewOffset : 0u);
}
inline uint32_t R(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, Mem(base, a), 4);
  return __builtin_bswap32(v);
}
inline uint8_t U8(uint8_t* base, uint32_t a) { return *Mem(base, a); }
inline uint64_t R64(uint8_t* base, uint32_t a) { return (uint64_t(R(base, a)) << 32) | R(base, a + 4); }
inline float F(uint8_t* base, uint32_t a) { return Float(R(base, a)); }
inline double D(uint8_t* base, uint32_t a) { return double(F(base, a)); }  // lfs
inline uint8_t* HostAt(uint32_t handle) { return hn::g_window + (handle - hn::kWindowBase); }

// The guest-write watch (cod3_debug_world_pass_guest_writes, read once per view): every store in this file goes
// through HostWrite, to the window's host bytes. With the watch on, each store's real host destination is checked;
// one outside the window's bytes (guest memory above all) is counted and not made. The count must stay 0.
bool g_watch_writes = false;
uint64_t g_escaped_writes = 0;
inline uint8_t* HostWrite(uint32_t handle, uint32_t bytes) {
  uint8_t* const to = HostAt(handle);
  if (!g_watch_writes) return to;
  const uintptr_t p = reinterpret_cast<uintptr_t>(to), window = reinterpret_cast<uintptr_t>(hn::g_window);
  if (p >= window && p + bytes <= window + hn::kWindowBytes) return to;
  ++g_escaped_writes;
  return nullptr;
}
inline void W(uint32_t handle, uint32_t v) {
  v = __builtin_bswap32(v);
  if (uint8_t* to = HostWrite(handle, 4)) std::memcpy(to, &v, 4);
}

using V = simde__m128;
inline simde__m128i MaskL() {
  return simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(rex::ppc::VectorMaskL));
}
// lvx: 16 bytes at the address rounded down, element 0 in lane 3 (the generated code's layout)
inline V LoadV(uint8_t* base, uint32_t a) {
  const simde__m128i raw = simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(Mem(base, a & ~0xFu)));
  return simde_mm_castsi128_ps(simde_mm_shuffle_epi8(raw, MaskL()));
}
inline void StoreHostV(uint32_t handle, V v) {  // stvx into a host image
  if (uint8_t* to = HostWrite(handle & ~0xFu, 16))
    simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(to),
                          simde_mm_shuffle_epi8(simde_mm_castps_si128(v), MaskL()));
}
inline V Elements(float e0, float e1, float e2, float e3) { return simde_mm_set_ps(e0, e1, e2, e3); }
inline V Mul(V a, V b) { return rex::ppc::VmxFloat::Multiply(a, b); }
inline V Madd(V a, V b, V c) { return ConsoleVector::MultiplyAdd(a, b, c); }  // vmaddfp
inline V Perm(V a, V b, V c) {
  return simde_mm_castsi128_ps(rex::ppc::simde_mm_perm_epi8_(simde_mm_castps_si128(a), simde_mm_castps_si128(b),
                                                             simde_mm_castps_si128(c)));
}
inline V Splat(V v, int element) {  // vspltw
  switch (element) {
    case 0: return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0xFF));
    case 1: return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0xAA));
    case 2: return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0x55));
    default: return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0x00));
  }
}
inline V Unpack(V a, V b, bool high) {
  return simde_mm_castsi128_ps(high ? simde_mm_unpackhi_epi32(simde_mm_castps_si128(a), simde_mm_castps_si128(b))
                                    : simde_mm_unpacklo_epi32(simde_mm_castps_si128(a), simde_mm_castps_si128(b)));
}
inline uint32_t Elem(V v, int k) {  // element k as stvx then lwz/lfs reads it
  alignas(16) uint32_t t[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(t), simde_mm_castps_si128(v));
  return t[3 - k];
}
// The scalar instructions as the generated code calls them (double registers, each result rounded once to single)
inline double Fadds(double a, double b) { return rex::ppc::ScalarSingle::Add(a, b); }
inline double Fmuls(double a, double b) { return rex::ppc::ScalarSingle::Multiply(a, b); }
inline double FmaddsD(double a, double b, double c) { return rex::ppc::ScalarSingle::MultiplyAdd(a, b, c); }
inline bool Less(double a, double b) { return !(std::isnan(a) || std::isnan(b)) && a < b; }      // cr lt
inline bool Greater(double a, double b) { return !(std::isnan(a) || std::isnan(b)) && a > b; }   // cr gt

bool Pointer(uint32_t p) { return p >= 0x10000u && (p & 3u) == 0; }

// ---------------------------------------------------------------------------
// Arenas: one per view, each a slot of the window
// ---------------------------------------------------------------------------

struct Slot {
  bool used = false, ready = false, taken = false;
  uint32_t scene = 0, frame = 0;
  HostLists lists;
};
std::mutex g_mutex;
std::array<Slot, hn::kSlots> g_slots;

struct Counts {  // the game thread's (Log reads them there); `taken` is the take's
  uint64_t views = 0, walked = 0, edge_cells = 0, meshes = 0, lods = 0, culled_meshes = 0, nodes = 0, no_node = 0;
  uint64_t far_culled = 0, opaque = 0, blended = 0, late = 0, decals = 0;
  // the gaps
  uint64_t unported_add = 0, flush_pending = 0, arena_full = 0, static_models = 0, bad_mesh = 0;
  uint64_t models_found = 0, models_skipped = 0, chains_broken = 0;  // static models (model_draw.h has the rest)
  std::map<uint32_t, uint64_t> by_add;  // unported AddNodes by address
};
Counts g_counts;
std::atomic<uint64_t> g_taken{0};

// The arena being filled for one view (the game thread only).
class Arena {
 public:
  Arena(uint32_t slot, uint32_t list_end)
      : top_(hn::kWindowBase + slot * hn::kSlotBytes), end_(top_ + hn::kSlotBytes) {
    for (uint32_t& head : lists_) head = list_end;
  }
  // The allocator as the game's: the top rounded up, then bumped. 0 when full (a gap).
  uint32_t Alloc(uint32_t bytes, uint32_t align) {
    const uint32_t at = (top_ + align - 1) & ~(align - 1);
    if (at + bytes > end_) {
      full_ = true;
      return 0;
    }
    if (uint8_t* to = HostWrite(at, bytes)) std::memset(to, 0, bytes);
    top_ = at + bytes;
    return at;
  }
  // node +4 = the list's head, head = node (the game's push); which: 0 opaque, 1 blended, 2 late, 3 decals
  void Push(int which, uint32_t node) {
    W(node + 4, lists_[which]);
    lists_[which] = node;
    ++pushed_[which];
  }
  // The static models' nodes (model_draw.h): their chain in front of this list (they are newer, as in the game's)
  void Splice(int which, const cod3::modeldraw::Chain& c) {
    if (!c.count) return;
    W(c.tail + 4, lists_[which]);
    lists_[which] = c.head;
    pushed_[which] += c.count;
  }
  // The rest of the slot cleared, for the models' draws (the game's allocator hands out list memory as it is; the
  // slot's old bytes would be a previous view's, so they are made 0 once, as the cell meshes' Alloc does)
  void ClearRest() {
    if (top_ < end_)
      if (uint8_t* to = HostWrite(top_, end_ - top_)) std::memset(to, 0, end_ - top_);
  }
  void SetTop(uint32_t top) {
    if (top >= top_ && top <= end_) top_ = top;
  }
  uint32_t top() const { return top_; }
  uint32_t end() const { return end_; }
  HostLists Lists() const {
    HostLists l;
    l.opaque = pushed_[0] ? lists_[0] : 0;
    l.blended = pushed_[1] ? lists_[1] : 0;
    l.late = pushed_[2] ? lists_[2] : 0;
    l.decals = pushed_[3] ? lists_[3] : 0;
    return l;
  }
  bool full() const { return full_; }
  uint64_t pushed(int which) const { return pushed_[which]; }

 private:
  uint32_t top_, end_;
  uint32_t lists_[4] = {0, 0, 0, 0};
  uint64_t pushed_[4] = {0, 0, 0, 0};
  bool full_ = false;
};

// ---------------------------------------------------------------------------
// The game's functions, ported (reads only; writes go to host images)
// ---------------------------------------------------------------------------

// 0x820C1A18 [0x820D2080]: the sphere (centre, radius) against the six planes at `planes`: 1 inside, 0 outside.
uint32_t SphereInside(PPCContext& ctx, uint8_t* base, V centre, double radius, uint32_t planes) {
  ctx.fpscr.disableFlushMode();
  const uint32_t r = Bits(float(radius));  // stfs f1 four times, read back as one vector
  const V v8 = LoadV(base, planes);
  V v0 = LoadV(base, kA.sphere_consts + 272);
  V v13 = LoadV(base, kA.sphere_consts - 176);
  V v12 = simde_mm_xor_ps(centre, v0);
  const V v7 = LoadV(base, kA.sphere_consts);
  const V v6 = LoadV(base, planes + 80);
  v13 = Perm(v12, v13, v7);
  V v11 = LoadV(base, planes + 48), v10 = LoadV(base, planes + 32), v9 = LoadV(base, planes + 16);
  ctx.fpscr.enableFlushModeUnconditional();
  v12 = rex::ppc::XenonDotProduct::Dot4(v13, v11);
  v11 = rex::ppc::XenonDotProduct::Dot4(v13, v10);
  v10 = rex::ppc::XenonDotProduct::Dot4(v13, v9);
  v0 = simde_mm_castsi128_ps(simde_mm_set1_epi32(int(r)));
  v9 = rex::ppc::XenonDotProduct::Dot4(v13, v8);
  V d8 = rex::ppc::XenonDotProduct::Dot4(v13, v6);
  const V v5 = LoadV(base, planes + 64);
  v13 = rex::ppc::XenonDotProduct::Dot4(v13, v5);
  v12 = rex::ppc::VmxFloat::Subtract(v0, v12);
  v11 = rex::ppc::VmxFloat::Subtract(v0, v11);
  v10 = rex::ppc::VmxFloat::Subtract(v0, v10);
  v9 = rex::ppc::VmxFloat::Subtract(v0, v9);
  d8 = rex::ppc::VmxFloat::Subtract(v0, d8);
  v0 = rex::ppc::VmxFloat::Subtract(v0, v13);
  const simde__m128i i13 = simde_mm_or_si128(simde_mm_castps_si128(v11), simde_mm_castps_si128(v12));
  const simde__m128i i12 = simde_mm_or_si128(simde_mm_castps_si128(v9), simde_mm_castps_si128(v10));
  const simde__m128i i0 = simde_mm_or_si128(
      simde_mm_or_si128(i12, i13), simde_mm_or_si128(simde_mm_castps_si128(v0), simde_mm_castps_si128(d8)));
  const simde__m128i gt = simde_mm_cmpgt_epi32(i0, simde_mm_set1_epi32(0));
  return simde_mm_movemask_ps(simde_mm_castsi128_ps(gt)) != 0 ? 1u : 0u;  // !cr6.eq
}

// x, y, z of `point` through the rows r0..r3, as the code's vmaddfp chain: row3 + x row0, + y row1, + z row2.
V ThroughRows(PPCContext& ctx, V point, V r0, V r1, V r2, V r3) {
  const V x = Splat(point, 0), y = Splat(point, 1), z = Splat(point, 2);
  ctx.fpscr.enableFlushModeUnconditional();
  V v = Madd(x, r0, r3);
  v = Madd(y, r1, v);
  return Madd(z, r2, v);
}
V ThroughRowsAt(PPCContext& ctx, uint8_t* base, V point, uint32_t rows) {  // rows in memory (guest or host)
  return ThroughRows(ctx, point, LoadV(base, rows), LoadV(base, rows + 16), LoadV(base, rows + 32),
                     LoadV(base, rows + 48));
}

// 0x820D4810 [0x820E6970]: the surface's radius + the view depth of its centre (surface +0) through the node's
// object and then the rows at m.
double SurfaceDepth(PPCContext& ctx, uint8_t* base, uint32_t node, uint32_t m) {
  const uint32_t surface = R(base, node + 16), object = R(base, node + 12);
  const V world = ThroughRowsAt(ctx, base, LoadV(base, surface), object);
  const V view = ThroughRowsAt(ctx, base, world, m);
  ctx.fpscr.disableFlushModeUnconditional();
  return Fadds(D(base, surface + 12), double(Float(Elem(view, 2))));
}

// 0x8214C708 [0x821645B0], flags 0 (the cell meshes'): the LOD for the centre's view depth, or the mesh itself.
uint32_t PickLod(PPCContext& ctx, uint8_t* base, uint32_t scene, uint32_t mesh, V centre) {
  int32_t k = int32_t(R(base, mesh + 20)) - 1;
  const V v = ThroughRowsAt(ctx, base, centre, scene + kSceneView);
  if (k < 0) return mesh;
  const uint32_t lods = R(base, mesh + 24);
  ctx.fpscr.disableFlushModeUnconditional();
  const double depth = double(Float(Elem(v, 2)));
  for (uint32_t at = lods + (uint32_t(k) << 3) + 4;; at -= 8) {
    ctx.fpscr.disableFlushMode();
    if (Greater(depth, D(base, at))) {
      const uint32_t pick = R(base, (uint32_t(k) << 3) + lods);
      return pick ? pick : mesh;
    }
    if (--k < 0) return mesh;
  }
}

// 0x824F4928 [cod3mp: inline in AddSurface's call 0x8250D038]
bool BusyList(uint8_t* base) {
  const uint32_t list = kA.busy_list;
#if defined(COD3_MP)
  return R(base, list + 4) != list + 8;  // the list isn't empty
#else
  // 0x824F1E20: the entries with byte +25 set, counted; 0x824F4928 returns count != 0
  uint32_t r9 = R(base, list + 4), count = 0;
  uint32_t r11 = r9 ? R(base, r9) : 0;
  if (list + 8 == r9) r11 = r9 = 0;
  for (int guard = 0; r11 != 0 && guard < (1 << 16); ++guard) {
    if (U8(base, r9 + 25)) ++count;
    r9 = r11;
    r11 = R(base, r11);
  }
  return count != 0;
#endif
}

// 0x8241C6A8 (r6 0): the box at `box` (min x, y, z, max x, y, z) against the walk's planes, then the walk block's
// near plane and (when set) far plane: true when outside one of them.
bool BoxOutside(uint8_t* base, uint32_t box, const Plane* planes, int count) {
  const auto out = [&](const float n[3], float d, const uint8_t c[3]) {
    double f0 = Fmuls(D(base, box + c[1]), double(n[1]));
    f0 = FmaddsD(D(base, box + c[0]), double(n[0]), f0);
    f0 = FmaddsD(D(base, box + c[2]), double(n[2]), f0);
    return Less(f0, double(d));
  };
  for (int i = 0; i < count; ++i)
    if (out(planes[i].n, planes[i].d, planes[i].corner)) return true;
  for (const uint32_t which : {kWalkNearAt, kWalkFar}) {
    const uint32_t p = R(base, kA.walk + which);
    if (!Pointer(p)) break;  // the far plane is optional (the near one is always set in a level)
    const float n[3] = {F(base, p), F(base, p + 4), F(base, p + 8)};
    const uint8_t c[3] = {U8(base, p + 16), U8(base, p + 17), U8(base, p + 18)};
    if (out(n, F(base, p + 12), c)) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// The AddNodes
// ---------------------------------------------------------------------------

// 0x82145088 [0x8215CE50]: the generic material class's AddSurface.
void GenericAddSurface(PPCContext& ctx, uint8_t* base, Arena& arena, uint32_t scene, uint32_t object,
                       uint32_t surface, uint32_t material) {
  const uint32_t state = R(base, material + 20);
  if (state == 0) {
    ++g_counts.no_node;  // no shader state: no node, as in the game
    return;
  }
  const uint32_t table = R(base, state + 12);
  uint32_t tech = table + 24 * R(base, material + 32);
  const uint32_t flags = R(base, R(base, object + 136));
  bool search = (flags & 0x100) != 0;
  if (kA.tech_search) search = R(base, kA.tech_search) != 0 || search;  // cod3mp
  const int32_t entries = int32_t(R(base, state + 8));
  if (search && entries > 1) {
    for (int32_t i = 0; i < entries; ++i) {
      if (R(base, table + 24 * uint32_t(i)) & 4) {
        tech = table + 24 * uint32_t(i);
        break;
      }
    }
  }
  const uint32_t node = arena.Alloc(kGenericBytes, 16);
  if (!node) return;
  W(node + 0, kA.generic_vtable);
  W(node + 12, object);
  W(node + 16, surface);
  W(node + 20, material);
  W(node + 24, state);
  W(node + 28, tech);
  ++g_counts.nodes;
  if (R(base, material + 16) & 1) {  // a decal: the key is its depth
    W(node + 8, Bits(float(SurfaceDepth(ctx, base, node, scene + kSceneView))));
    arena.Push(3, node);
    return;
  }
  if (R(base, tech) & 1) {  // a blended technique
    W(node + 8, Bits(float(SurfaceDepth(ctx, base, node, scene + kSceneView))));
    arena.Push(1, node);
    return;
  }
  const uint32_t key = ((((material >> 1) ^ surface) >> 3) & 0xFFFFFu) ^ (((tech ^ state) & 0xFFFFu) << 16);
  const double f29 = SurfaceDepth(ctx, base, node, scene + kSceneView);
  ctx.fpscr.disableFlushMode();
  const double size = Fmuls(D(base, object + 140), D(base, surface + 12));
  const double f28 = Fmuls(size, D(base, scene + kSceneSize));
  const bool near = !Less(Fmuls(D(base, kA.near_scale), f28), f29);  // bge: taken when not lt
  double f31 = D(base, kA.one);
  const double f30 = D(base, kA.zero);
  if (R(base, scene + kSceneTarget) == 0) f31 = f30;
  const uint32_t bit = R(base, kA.param_bit) & 0x7F;  // sld uses 7 bits; 64 and up shift everything out
  const uint64_t one_bit = bit < 64 ? (uint64_t(1) << bit) : 0;
  if (one_bit & R64(base, R(base, object + 132))) f31 = f30;
  if (BusyList(base)) f31 = f30;
  const double far_limit = Fmuls(Fmuls(D(base, kA.far_scale), f31), f29);
  if (!Greater(f28, far_limit)) {  // ble: taken when not gt
    ++g_counts.far_culled;  // made but not linked, as in the game
    return;
  }
  if (kA.blend_all && int32_t(R(base, kA.blend_all)) != 0) {  // campaign: every node into the blended list
    W(node + 8, Bits(float(double(int64_t(key & 0x7FFFFFFFu)))));  // clrldi 33, fcfid, frsp
    arena.Push(1, node);
    return;
  }
  W(node + 8, key & 0x7FFFFFFFu);
  arena.Push(near ? 0 : 2, node);
}

// The old classes' simple AddNodes (kSimpleAddNodes).
void SimpleAdd(PPCContext& ctx, uint8_t* base, Arena& arena, uint32_t scene, const SimpleAddNode& a,
               uint32_t object, uint32_t surface, uint32_t material) {
  if (a.sphere) {  // 0x820D2D18: the surface's sphere (surface +0, radius +12) through the object; -1 outside
    const V centre = ThroughRowsAt(ctx, base, LoadV(base, surface), object);
    const uint32_t inside = SphereInside(ctx, base, centre, D(base, surface + 12), scene + kScenePlanes);
    if ((inside & 0xFF) == 0) {
      ++g_counts.no_node;  // outside: no node, as in the game
      return;
    }
  }
  const uint32_t node = arena.Alloc(a.size, 16);
  if (!node) return;
  W(node + 0, a.vtable);
  W(node + 12, object);
  W(node + 16, surface);
  W(node + 20, material);
  if (a.word24) W(node + 24, 0);  // the sphere test's result (0: inside)
  if (a.byte_at)
    if (uint8_t* to = HostWrite(node + a.byte_at, 1)) to[0] = uint8_t(a.byte_value);
  W(node + 8, a.key_global ? (R(base, R(base, a.key_global) + 12) | a.key_or) : a.key_const);
  ++g_counts.nodes;
  arena.Push(0, node);
}

// The submit 0x8214C2B8's virtual call for one surface: its material's class's AddNode.
void AddNode(PPCContext& ctx, uint8_t* base, Arena& arena, uint32_t scene, uint32_t object, uint32_t surface) {
  const uint32_t material = R(base, surface + 52);
  const uint32_t add = R(base, R(base, R(base, material + 4)) + 12);
  if (add == kA.no_node_add) return;  // a bare blr: no node
  if (add == kA.generic_add) return GenericAddSurface(ctx, base, arena, scene, object, surface, material);
  for (const SimpleAddNode& a : kSimpleAddNodes)
    if (a.add == add) return SimpleAdd(ctx, base, arena, scene, a, object, surface, material);
  ++g_counts.unported_add;
  ++g_counts.by_add[add];
}

// ---------------------------------------------------------------------------
// nglListAddMesh 0x8214CD00 with the cell draw's arguments, its callback, and the submit
// ---------------------------------------------------------------------------

// 0x82427230's matrix: rows made by vperm from 0x82064DA0 / 0x82064DB0 and 0x82064DC0 [cod3mp 0x82063960 base]:
// the identity (read from the image: row0 1,0,0,0 ... row3 0,0,0,1)
constexpr float kIdentity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

// The cell callback 0x8241FCE8 [0x82437C78]: parameter flag 0x100 for a mesh far from the point at cb_point.
void CellCallback(PPCContext& ctx, uint8_t* base, uint32_t node) {
  if (R(base, kA.cb_enable) == 0 || R(base, kA.cb_block + 16) == 0 || node == 0) return;
  const uint32_t mesh = R(base, node + 128);
  if (mesh == 0) return;
  const uint32_t params = R(base, node + 136);
  if (R(base, params) & 0x100) return;
  const V v10 = LoadV(base, node);
  const V v0 = LoadV(base, mesh + 32);
  double f0 = D(base, mesh + 44);
  const V x = Splat(v0, 0), y = Splat(v0, 1), z = Splat(v0, 2);
  const V v9 = LoadV(base, node + 48), v8 = LoadV(base, node + 16);
  const double f13 = D(base, kA.cb_extra_radius);
  ctx.fpscr.enableFlushModeUnconditional();
  V v12 = Madd(x, v10, v9);
  const V v13 = LoadV(base, kA.cb_point), v7 = LoadV(base, node + 32);
  ctx.fpscr.disableFlushModeUnconditional();
  f0 = Fadds(f0, f13);
  f0 = Fmuls(f0, f0);
  ctx.fpscr.enableFlushModeUnconditional();
  v12 = Madd(y, v8, v12);
  V v = Madd(z, v7, v12);
  v = rex::ppc::VmxFloat::Subtract(v, v13);
  v = rex::ppc::XenonDotProduct::Dot3(v, v);  // vmsum3fp128
  ctx.fpscr.disableFlushModeUnconditional();
  if (!Greater(double(Float(Elem(v, 0))), f0)) return;  // blelr
  W(params, R(base, params) | 0x100);  // the node's own parameter copy (host)
}

// One cell mesh: the object, the callback, the submit.
void AddCellMesh(PPCContext& ctx, uint8_t* base, Arena& arena, uint32_t scene, uint32_t mesh) {
  if (mesh == 0 || R(base, mesh + 8) == 0) return;
  ++g_counts.meshes;
  ctx.fpscr.disableFlushMode();
  const double radius = D(base, mesh + 44);
  const uint32_t scale_bits = R(base, kA.default_scale);
  const V row[4] = {Elements(kIdentity[0][0], kIdentity[0][1], kIdentity[0][2], kIdentity[0][3]),
                    Elements(kIdentity[1][0], kIdentity[1][1], kIdentity[1][2], kIdentity[1][3]),
                    Elements(kIdentity[2][0], kIdentity[2][1], kIdentity[2][2], kIdentity[2][3]),
                    Elements(kIdentity[3][0], kIdentity[3][1], kIdentity[3][2], kIdentity[3][3])};
  const V centre = ThroughRows(ctx, LoadV(base, mesh + 32), row[0], row[1], row[2], row[3]);
  if (SphereInside(ctx, base, centre, radius, scene + kScenePlanes) == 0) {
    ++g_counts.culled_meshes;  // outside the scene's planes: no node
    return;
  }
  if (R(base, mesh + 20) != 0) {
    const uint32_t lod = PickLod(ctx, base, scene, mesh, centre);
    if (lod != mesh) ++g_counts.lods;
    mesh = lod;
  }
  const uint32_t object = arena.Alloc(kObjectBytes, 64);
  if (!object) return;
  W(object + 128, mesh);
  for (uint32_t r = 0; r < 4; ++r) StoreHostV(object + 16 * r, row[r]);
  {  // the matrix times the view matrix (scene +432), transposed: 0x8214CD00's sequence (addmesh_native.cpp's port)
    const uint32_t view = scene + kSceneViewMatrix;
    V r13 = row[0], r12 = row[1], r9 = row[2], r8 = row[3];
    V r0 = LoadV(base, kA.perm + 96);
    V r10 = LoadV(base, kA.perm);
    V r11 = LoadV(base, kA.perm - 16);
    r13 = Perm(r13, r11, r0);
    r12 = Perm(r12, r11, r0);
    r11 = Perm(r9, r11, r0);
    r0 = Perm(r8, r10, r0);
    V r6 = Splat(r13, 0), r5 = Splat(r13, 1);
    r10 = LoadV(base, view);
    V r4 = Splat(r13, 2);
    r13 = Splat(r13, 3);
    ctx.fpscr.enableFlushMode();
    r6 = Mul(r6, r10);
    r9 = LoadV(base, view + 16);
    r8 = LoadV(base, view + 32);
    V r3 = Splat(r12, 0), r2 = Splat(r12, 1), r1 = Splat(r12, 2);
    V r7 = LoadV(base, view + 48);
    r12 = Splat(r12, 3);
    r3 = Mul(r3, r10);
    const V r30 = Splat(r0, 3);
    r6 = Madd(r5, r9, r6);
    r5 = Madd(r2, r9, r3);
    r3 = Splat(r11, 1);
    r2 = Splat(r0, 1);
    r6 = Madd(r4, r8, r6);
    r4 = Splat(r0, 0);
    const V r31 = Madd(r1, r8, r5);
    r5 = Splat(r11, 2);
    r1 = Splat(r0, 2);
    r13 = Madd(r13, r7, r6);
    r6 = Splat(r11, 0);
    r11 = Splat(r11, 3);
    r6 = Mul(r6, r10);
    r10 = Mul(r4, r10);
    r0 = Madd(r12, r7, r31);
    r6 = Madd(r3, r9, r6);
    r10 = Madd(r2, r9, r10);
    r12 = Unpack(r0, r13, true);
    r0 = Unpack(r0, r13, false);
    r9 = Madd(r5, r8, r6);
    r10 = Madd(r1, r8, r10);
    r11 = Madd(r11, r7, r9);
    r10 = Madd(r30, r7, r10);
    r7 = LoadV(base, kA.perm + 160);
    r6 = LoadV(base, kA.perm + 176);
    r13 = Unpack(r10, r11, true);
    r11 = Unpack(r10, r11, false);
    StoreHostV(object + 64, Perm(r12, r13, r7));
    StoreHostV(object + 80, Perm(r12, r13, r6));
    StoreHostV(object + 96, Perm(r0, r11, r7));
    StoreHostV(object + 112, Perm(r0, r11, r6));
  }
  ctx.fpscr.disableFlushMode();
  W(object + 140, scale_bits);
  const uint32_t params = arena.Alloc(kParamBytes, 16);  // the 32-byte copy of the default parameters
  if (!params) return;
  for (uint32_t k = 0; k < kParamBytes; k += 4) W(params + k, R(base, kA.default_params + k));
  W(object + 136, params);
  W(object + 132, R(base, kA.default_material));
  W(object + 144, 0);
  CellCallback(ctx, base, object);
  // the submit 0x8214C2B8: each surface of the (LOD) mesh, 8 bytes each, the surface at +4
  const uint32_t count = R(base, mesh + 8);
  if (count == 0 || count > 4096) {
    ++g_counts.bad_mesh;  // (the game's do-while would not end; never seen)
    return;
  }
  uint32_t at = R(base, mesh + 12) + 4;
  for (uint32_t left = count; left != 0 && !arena.full(); --left, at += 8) {
    const uint32_t surface = R(base, at);
    if (surface != 0) AddNode(ctx, base, arena, scene, object, surface);
  }
}

// ---------------------------------------------------------------------------
// The walk
// ---------------------------------------------------------------------------

void ReadPlane(uint8_t* base, uint32_t at, Plane& p) {
  for (int k = 0; k < 3; ++k) p.n[k] = F(base, at + 4 * k);
  p.d = F(base, at + 12);
  for (int k = 0; k < 3; ++k) p.corner[k] = U8(base, at + 16 + k);
}

// The walk (0x8242C900) with the picture's planes. Only reads.
class Walker {
 public:
  Walker(uint8_t* base, const float origin[3], const Plane* far, uint32_t view, bool occlusion)
      : base_(base), far_(far), view_(view), occlusion_(occlusion) {
    for (int k = 0; k < 3; ++k) o_[k] = origin[k];
    if (planes_.size() < static_cast<size_t>(kMaxDepth + 1)) planes_.resize(kMaxDepth + 1);
  }
  std::vector<uint32_t> edge_cells;
  std::vector<uint32_t> models;  // static models the game did not draw this view, inside the picture's planes

  void Walk(uint32_t cell, const Plane& entry, const Plane* planes, int plane_count, int depth) {
    if (depth > kMaxDepth) return;
    Visit(cell, planes, plane_count);
    const uint32_t portals = R(base_, cell + kCellPortals);
    const int32_t count = static_cast<int32_t>(R(base_, cell + kCellPortalCount));
    if (!Pointer(portals) || count <= 0 || count > kMaxPortals) return;
    for (int32_t j = 0; j < count; ++j) {
      const uint32_t portal = portals + static_cast<uint32_t>(j) * kPortalSize;
      if (std::find(path_.begin(), path_.end(), portal) != path_.end()) continue;  // the in-walk word (+0x2C)
      Plane own;
      ReadPlane(base_, portal, own);
      if (!(Dot3(o_, own.n) <= own.d)) continue;
      Polygon& corners = corners_;
      if (!ReadCorners(portal, corners)) continue;
      if (PortalOut(corners.v.data(), corners.count, planes, plane_count)) continue;
      std::vector<Plane>& next = planes_[static_cast<size_t>(depth)];
      next.resize(2 * kMaxCorners + 2 > plane_count ? 2 * kMaxCorners + 2 : plane_count);
      const int made = ClipPortal(corners, own.n, own.d, entry, far_, planes, plane_count, o_, next.data());
      if (made == 0) continue;
      const uint32_t to = R(base_, portal + kPortalTo);
      if (!Pointer(to)) continue;
      path_.push_back(portal);
      Walk(to, own, next.data(), made, depth + 1);
      path_.pop_back();
    }
  }

 private:
  void Visit(uint32_t cell, const Plane* planes, int plane_count) {
    if (occlusion_ && R(base_, cell + kCellOccluded) != 0) return;  // the game's walk draws nothing then
    // 0x8242AB68's list (cell +52: +0 the model, +4 the next), each model the game did not stamp this view
    // (+228 == float(view)) tested with 0x8241C6A8 against this path's planes: drawn after the cells' meshes
    const double stamp = double(float(double(int64_t(int32_t(view_)))));  // extsw, fcfid, frsp
    int guard = 0;
    for (uint32_t link = R(base_, cell + kCellModels); Pointer(link) && guard < kMaxModels;
         link = R(base_, link + 4), ++guard) {
      const uint32_t model = R(base_, link);
      if (!Pointer(model) || D(base_, model + kModelStamp) == stamp) continue;
      if (std::find(models.begin(), models.end(), model) != models.end()) continue;
      if (BoxOutside(base_, model + kModelBox, planes, plane_count)) continue;
      models.push_back(model);
    }
    if (R(base_, cell + kCellStamp) == view_) return;  // the game drew its meshes this view
    if (std::find(edge_cells.begin(), edge_cells.end(), cell) == edge_cells.end()) edge_cells.push_back(cell);
  }
  bool ReadCorners(uint32_t portal, Polygon& out) {
    const uint32_t at = R(base_, portal + kPortalCorners);
    const int32_t count = static_cast<int32_t>(R(base_, portal + kPortalCornerCount));
    if (!Pointer(at) || count <= 0 || count > kMaxCorners) return false;
    for (int32_t i = 0; i < count; ++i) {
      const uint32_t v = (at & ~15u) + 16u * static_cast<uint32_t>(i);  // lvx: 16-byte aligned
      out.v[i] = {F(base_, v), F(base_, v + 4), F(base_, v + 8), F(base_, v + 12)};
    }
    out.count = count;
    return true;
  }

  uint8_t* base_;
  const Plane* far_;
  uint32_t view_;
  bool occlusion_;
  float o_[3];
  std::vector<uint32_t> path_;
  Polygon corners_;
  static thread_local std::vector<std::vector<Plane>> planes_;
};
thread_local std::vector<std::vector<Plane>> Walker::planes_;

// A slot for scene's arena this frame (the game thread), or kSlots when none is free (a gap).
uint32_t ClaimSlot(uint32_t scene, uint32_t frame) {
  std::lock_guard<std::mutex> lock(g_mutex);
  uint32_t pick = hn::kSlots;
  for (uint32_t i = 0; i < hn::kSlots; ++i) {
    const Slot& s = g_slots[i];
    // free; or old enough that no take, held list or draw still reads it; or this view's own, never taken
    if (!s.used || frame - s.frame >= kKeepFrames || (s.ready && !s.taken && s.scene == scene)) {
      pick = i;
      break;
    }
  }
  if (pick < hn::kSlots) {
    Slot fresh;
    fresh.used = true;
    fresh.scene = scene;
    fresh.frame = frame;
    g_slots[pick] = fresh;
  }
  return pick;
}

void Log() {
  static uint64_t logged = 0;
  if (g_counts.views < logged + 3600) return;  // about once a minute at 60 views a second
  logged = g_counts.views;
  std::string by, calls;
  for (const auto& [add, n] : g_counts.by_add) {
    char one[40];
    std::snprintf(one, sizeof one, " %08X x%llu", add, static_cast<unsigned long long>(n));
    by += one;
  }
  const cod3::modeldraw::Counts& md = cod3::modeldraw::GetCounts();
  for (const auto& [target, n] : md.unknown) {
    char one[40];
    std::snprintf(one, sizeof one, " %08X x%llu", target, static_cast<unsigned long long>(n));
    calls += one;
  }
  REXLOG_INFO("cod3: world pass: {} views, {} walked wider than the game's; {} edge cells, {} meshes ({} culled by "
              "the scene's planes, {} drawn as an LOD), {} nodes ({} opaque, {} blended, {} late, {} decals; {} made "
              "and not linked by the distance rule, {} no node by the game's rules), {} lists taken; {} static "
              "models found, {} drawn by the game's draw on host memory ({} from a kept lighting record, {} records "
              "dropped as the game drew the model, {} unwritten stack bytes read, {} scratch lines dropped{}). Gaps: "
              "{} surfaces with an unported AddNode{}, {} views with the scene's flush pending, {} views whose arena "
              "filled, {} static models not drawn ({} skipped with the view, {} rolled back: {} an unknown call{}, {} "
              "the arena full, {} the overlay full), {} bad meshes",
              g_counts.views, g_counts.walked, g_counts.edge_cells, g_counts.meshes, g_counts.culled_meshes,
              g_counts.lods, g_counts.nodes, g_counts.opaque, g_counts.blended, g_counts.late, g_counts.decals,
              g_counts.far_culled, g_counts.no_node, g_taken.load(std::memory_order_relaxed), g_counts.models_found,
              md.drawn, md.records_kept, md.records_dropped, md.stale_stack_reads, md.discarded_lines,
              g_counts.chains_broken ? " (" + std::to_string(g_counts.chains_broken) + " views' chains broken)"
                                     : std::string(),
              g_counts.unported_add, by.empty() ? std::string() : " (by AddNode:" + by + ")", g_counts.flush_pending,
              g_counts.arena_full, g_counts.static_models + g_counts.models_skipped, g_counts.models_skipped,
              g_counts.static_models, md.failed[cod3::modeldraw::kFailUnknownCall],
              calls.empty() ? std::string() : " (by target:" + calls + ")",
              md.failed[cod3::modeldraw::kFailOutsideSlot], md.failed[cod3::modeldraw::kFailOverlayFull],
              g_counts.bad_mesh);
  if (REXCVAR_GET(cod3_debug_world_pass_guest_writes))
    REXLOG_INFO("cod3: world pass: guest-write watch on: {} stores outside host memory ({} by the world pass, {} by "
                "the static-model draw; must be 0)",
                g_escaped_writes + md.escaped_writes, g_escaped_writes, md.escaped_writes);
  if (cod3::modeldraw::Unpinned())
    REXLOG_WARN("cod3: world pass: model_draw.inc was made --unpinned (a parity build; never a release)");
}

// After the game's world pass for one view.
void RecordView(PPCContext& ctx, uint8_t* base) {
  ++g_counts.views;
  Log();
  g_watch_writes = REXCVAR_GET(cod3_debug_world_pass_guest_writes);
  const uint32_t tr = kA.tr;
  const uint32_t scene = R(base, kA.scene);
  if (!Pointer(scene)) return;
  const uint32_t view = R(base, tr + kTrViewCount);
  const float fov_x = F(base, tr + kTrFovX), fov_y = F(base, tr + kTrFovY);
  const float shape = cod3::SceneViewAspect();
  const bool screen_view = std::fabs(fov_x - fov_y) > 0.01f && fov_y > 1.0f && fov_y < 179.0f && fov_x < 179.0f;
  const double tan_y = std::tan(double(fov_y) * 3.14159265358979323846 / 360.0);
  const double picture_tan_x = tan_y * double(shape);
  const double game_tan_x = std::tan(double(fov_x) * 3.14159265358979323846 / 360.0);
  const uint32_t world = R(base, tr + kTrWorld);
  const int32_t start = static_cast<int32_t>(R(base, kA.start_cell));
  const uint32_t portals_off = R(base, kA.portals_off);
  if (!screen_view || !(shape > 0.0f) || !(picture_tan_x > game_tan_x * kWiderBy) || (R(base, tr + kTrFlags) & 1u) ||
      !Pointer(world) || start < 0 || (Pointer(portals_off) && R(base, portals_off + 0x20) != 0)) {
    return;  // nothing for this view
  }
  const uint32_t cells = R(base, world + kWorldCells);
  if (!Pointer(cells)) return;
  const uint32_t cell_count = R(base, cells + kCellsCount), cell_array = R(base, cells + kCellsArray);
  if (!Pointer(cell_array) || cell_count == 0 || cell_count > static_cast<uint32_t>(kMaxCells)) return;
  const uint32_t start_cell =
      cell_array + (static_cast<uint32_t>(start) < cell_count ? static_cast<uint32_t>(start) : 0u) * kCellSize;

  Camera camera;
  for (int k = 0; k < 3; ++k) camera.origin[k] = F(base, tr + kTrOrigin + 4 * k);
  for (int a = 0; a < 3; ++a)
    for (int k = 0; k < 3; ++k) camera.axis[a][k] = F(base, tr + kTrAxis + 12 * a + 4 * k);
  const float picture_fov_x = static_cast<float>(2.0 * std::atan(picture_tan_x) * 180.0 / 3.14159265358979323846);
  const std::array<Plane, 4> sides = SidePlanes(camera, picture_fov_x, fov_y);
  float origin[3];
  for (int k = 0; k < 3; ++k) origin[k] = F(base, kA.walk + 4 * k);  // the walk's own copy (824214D8)
  Plane near_plane, far_plane;
  ReadPlane(base, kA.walk + kWalkNear, near_plane);
  const uint32_t far_at = R(base, kA.walk + kWalkFar);
  if (Pointer(far_at)) ReadPlane(base, far_at, far_plane);

  Walker walker(base, origin, Pointer(far_at) ? &far_plane : nullptr, view, R(base, kA.occlusion) != 0);
  walker.Walk(start_cell, near_plane, sides.data(), 4, 0);
  ++g_counts.walked;
  g_counts.models_found += walker.models.size();
  if (walker.edge_cells.empty() && walker.models.empty()) return;
  if (U8(base, scene + kScenePending) != 0) {  // 0x8212D0E8 would run first, and it writes guest memory
    ++g_counts.flush_pending;
    g_counts.models_skipped += walker.models.size();
    return;
  }
  const uint32_t slot = ClaimSlot(scene, R(base, kA.frame));
  if (slot >= hn::kSlots) {
    ++g_counts.arena_full;
    g_counts.models_skipped += walker.models.size();
    return;
  }
  hn::g_active.store(true, std::memory_order_relaxed);
  const uint32_t list_end = R(base, kA.list_end);
  Arena arena(slot, list_end);
  for (const uint32_t cell : walker.edge_cells) {  // 0x82427230's loop, its index rule included
    ++g_counts.edge_cells;
    const uint32_t meshes = R(base, cell + kCellMeshes);
    const uint32_t mesh_count = std::min<uint32_t>(R(base, cell + kCellMeshCount), kMaxMeshes);
    if (!Pointer(meshes)) continue;
    for (uint32_t m = 0; m < mesh_count && !arena.full(); ++m) {
      const uint32_t index = m < R(base, cell + kCellMeshCount) ? m : 0;
      AddCellMesh(ctx, base, arena, scene, R(base, meshes + 4 * index));
    }
    if (arena.full()) break;
  }
  // The static models: the game's own draw on the port's memory (model_draw.h), in the walk's order, after the cells'
  // meshes (0x8242AB68 runs after 0x82427230 for each cell in the game's walk)
  if (!walker.models.empty() && arena.full()) g_counts.models_skipped += walker.models.size();
  if (!walker.models.empty() && !arena.full()) {
    arena.ClearRest();
    cod3::modeldraw::Begin({base, scene, arena.top(), arena.end(), list_end, world, view, g_watch_writes});
    uint64_t drawn_here = 0;
    for (const uint32_t model : walker.models) {
      if (cod3::modeldraw::Draw(model)) ++drawn_here;
      else ++g_counts.static_models;
    }
    const cod3::modeldraw::Chains chains = cod3::modeldraw::End();
    if (chains.broken) {
      // nothing of this view's is spliced, so its models aren't on screen: they count as not drawn too
      ++g_counts.chains_broken;
      g_counts.static_models += drawn_here;
    } else {
      for (int k = 0; k < 4; ++k) arena.Splice(k, chains.list[k]);
      arena.SetTop(chains.top);
    }
  }
  ctx.fpscr.disableFlushMode();
  if (arena.full()) ++g_counts.arena_full;
  g_counts.opaque += arena.pushed(0);
  g_counts.blended += arena.pushed(1);
  g_counts.late += arena.pushed(2);
  g_counts.decals += arena.pushed(3);
  std::lock_guard<std::mutex> lock(g_mutex);
  Slot& s = g_slots[slot];
  s.lists = arena.Lists();
  s.ready = true;
}

}  // namespace

bool On() { return REXCVAR_GET(cod3_native_world_pass); }

HostLists TakeHostLists(uint32_t scene) {
  if (!On() || !hn::g_active.load(std::memory_order_relaxed)) return {};
  std::lock_guard<std::mutex> lock(g_mutex);
  Slot* newest = nullptr;
  for (Slot& s : g_slots)
    if (s.used && s.ready && !s.taken && s.scene == scene && (!newest || int32_t(s.frame - newest->frame) > 0))
      newest = &s;
  if (!newest) return {};
  for (Slot& s : g_slots)  // an older untaken one of this view is never read: free
    if (&s != newest && s.used && s.ready && !s.taken && s.scene == scene) s = Slot{};
  newest->taken = true;
  g_taken.fetch_add(1, std::memory_order_relaxed);
  return newest->lists;
}

}  // namespace cod3::worldpass

// The game's world pass for one view (0x8242E168; cod3mp 0x82446170; neither has a name in names.toml,
// names_mp.toml or symbols.toml, so the generated symbols are sub_<address>): the game's own first, then ours.
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82446170);
REX_HOOK_RAW(sub_82446170) {
  __imp__sub_82446170(ctx, base);
  if (cod3::worldpass::On()) cod3::worldpass::RecordView(ctx, base);
}
#else
REX_EXTERN(__imp__sub_8242E168);
REX_HOOK_RAW(sub_8242E168) {
  __imp__sub_8242E168(ctx, base);
  if (cod3::worldpass::On()) cod3::worldpass::RecordView(ctx, base);
}
#endif
