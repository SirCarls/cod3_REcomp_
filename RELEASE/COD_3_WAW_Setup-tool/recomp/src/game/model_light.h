// cod3 - [rexglue-native thread2] 2026-12-01 fix A phase 0: the game's per-object model light (0x82142360 with the
// light filter 0x82150F18 and the sun read 0x82150210 it calls) as a pure function, so each draw's light can be made
// from its own list at take time instead of being kept from the render job (design: thread2 flicker1130/FIX-A.md).
// DRAFT, UNTESTED. Campaign addresses only: cod3mp's twin (0x8215A118) waits for its instruction-by-instruction diff.
//
// The port is bit-exact by construction, not by approximation: every vector operation is the same simde call, on the
// same lane layout, in the same operand order and the same flush mode as the generated code; every scalar operation
// is the same double-then-float rounding. The parity hook (ngl_census.cpp, cod3_debug_model_light_parity) proves it
// byte for byte over the bytes the game writes.
//
// Pure: no global writes (the host's float mode is changed inside a call and restored before it returns), no
// allocation, re-entrant; every guest read goes through a const GuestView.
#pragma once

#include <cstdint>

#include "game/host_nodes.h"  // [thread2 widescreen] 2026-12-07: GuestView routes host nodes

namespace cod3::modellight {

// The image of the game's light block: rows 0-4 (240 bytes at the block the caller passes in r6) followed by the
// nine quadwords the game keeps at 0x82911390. When r6 is 0x829112A0, as it is for the draws seen so far, the two
// parts are one contiguous 384-byte block in guest memory.
constexpr uint32_t kRowBytes = 0xF0;
constexpr uint32_t kQuadwordsOffset = kRowBytes;
constexpr uint32_t kQuadwordCount = 9;
constexpr uint32_t kBlockBytes = kRowBytes + kQuadwordCount * 16;  // 384

// Most kept lights a filter can return before the result is marked unported (it is never truncated silently).
constexpr uint32_t kMaxKeptNodes = 256;
// A group walk longer than this is a broken ring (the game would loop forever); the result is marked unported.
constexpr uint32_t kMaxWalkSteps = 4096;
// How many of the active nodes' kinds the result records for the parity log.
constexpr uint32_t kRecordedKinds = 16;

// Guest addresses the port reads. Campaign values come from the generated code of 0x82142360 / 0x82150F18 /
// 0x82150210 (their lis/addi pairs); FIX-A.md section 1 lists them with cod3mp's 1-vote twins, which are not used
// until that diff is done.
struct Addresses {
  // Globals (read per take; the game writes none of them while it draws, globals.tsv names no writer).
  uint32_t current_scene;          // the game's current scene; the parity path's set fallback and scene light
  uint32_t set_bit_index;          // which bit of an object's parameter mask selects its own light set
  uint32_t shadow_view_parameter;  // addresses.h kShadowView: the per-object parameter P
  uint32_t mode_word;              // copied by the game to 0x82912540 (an output, never read back by the light)
  uint32_t scene_light_flag;       // nonzero: row 2 is the scene light
  uint32_t ambient_table_flag;     // nonzero: ambient goes through the table when P is set to 0
  uint32_t ambient_table;          // pointer to the table's nine quadwords
  uint32_t color_scale;            // K1
  uint32_t ambient_tint;           // K2
  uint32_t table_scale;            // K3
  uint32_t scene_light_color;      // a quadword
  uint32_t scene_light_range;
  // Constants (.rdata, read once).
  uint32_t clear_vector;           // CLR
  uint32_t w_source;               // WSRC: the w of every place the game writes
  uint32_t place_permute;          // PERM: vperm control, "xyz from the first operand, w from the second"
  uint32_t row_scalar;             // RS: rows' +0x20
  uint32_t far_key;                // the starting nearest-point key
  uint32_t one;                    // F6: clamp top and 1/range numerator
  uint32_t zero;                   // F3: clamp floor and the ambient tint's w
  uint32_t scale;                  // F7
  uint32_t quad_scale;             // F5
  uint32_t quad_bias;              // F4
};

constexpr Addresses kCampaign = {
    0x8290E9AC, 0x8290F2B0, 0x8290F2B8, 0x82A2ABFC, 0x82911228, 0x825A2350, 0x825A2320, 0x825A233C,
    0x825A2344, 0x825A2340, 0x825A2360, 0x825A2310, 0x8201C260, 0x8201C270, 0x8201C2D0, 0x8207C614,
    0x82012200, 0x820014D0, 0x820014D4, 0x820014DC, 0x8201C428, 0x8207C860,
};

// cod3mp's twin 0x8215A118 (with 0x82168E30 and 0x82168128): the same 751 instructions as 0x82142360 (88 and 50
// for the callees), differing only in addresses; each address below is the one at the same instruction in the twin
// (thread2 flicker1130/fixa-p1/MP-DIFF.md, which lists the instruction index and the globals_sp_to_mp vote for each).
constexpr Addresses kMultiplayer = {
    0x82A8C134, 0x82A8C1C4, 0x82A8C1CC, 0x82BCC8E4, 0x82A8E138, 0x825B26F0, 0x825B26C0, 0x825B26DC,
    0x825B26E4, 0x825B26E0, 0x825B2700, 0x825B26B0, 0x8201D5C0, 0x8201D5D0, 0x8201D630, 0x820852B4,
    0x820121C0, 0x82001570, 0x82001574, 0x8200157C, 0x82085A94, 0x8201D788,
};

// Read-only access to guest memory (big-endian). base is the host address of guest address 0, as hooks receive it.
// The port reads exactly the addresses the game's function reads, including guest page 0 for a null data pointer.
struct GuestView {
  const uint8_t* base;

  // [thread2 widescreen] 2026-12-07: a host node's or object's address reads its host image (host_nodes.h, the
  // native world pass; never while it is off), so model_light and pass_values read host objects as game ones
  const uint8_t* At(uint32_t address) const {
    if (const uint8_t* host = cod3::hostnodes::Route(address)) return host;
    return base + address;
  }
  uint8_t U8(uint32_t address) const { return *At(address); }
  uint32_t U32(uint32_t address) const {
    const uint8_t* p = At(address);
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
  }
  uint64_t U64(uint32_t address) const { return (uint64_t(U32(address)) << 32) | U32(address + 4); }
};

// A quadword in guest byte order, as lvx would see it from a 16-byte aligned address.
struct GuestQuad {
  uint8_t bytes[16];
};

// The .rdata constants, loaded once (LoadConstants).
struct Constants {
  GuestQuad clear_vector, w_source, place_permute;
  uint32_t row_scalar, far_key, one, zero, scale, quad_scale, quad_bias;  // float bits
  // True when place_permute has the expected shape. The port uses a generic byte permute either way; the shape
  // only decides which bytes of the scene light's place can't be known (the game builds that operand on its stack
  // and its w lane is stale stack).
  bool permute_shape_ok;
  // Bit i: output byte i of a place permute comes from the first operand's w lane (bytes 12-15).
  uint16_t permute_reads_first_w;
};

// The globals, read once per take (LoadGlobals). The parity path reads them just before the game's own call.
struct Globals {
  uint32_t set_bit_index, shadow_view_parameter, mode_word;
  uint32_t scene_light_flag, ambient_table_flag, ambient_table;
  uint32_t color_scale, ambient_tint, table_scale, scene_light_range;  // float bits
  GuestQuad scene_light_color;
};

// Per view (per scene). In split screen each view's scene build makes its own objects and set, so nothing here is
// shared between views.
struct ViewLights {
  uint32_t scene;        // the solid's own scene at take time; the game's current scene on the parity path
  uint32_t default_set;  // [scene + 0x36C]: the set used when the object's parameter mask doesn't select one
};

// Per lit draw: the game's r3 and r4.
struct Inputs {
  uint32_t object;  // object: matrix rows at +0x00..+0x3F (move in row 3), model at +0x80, parameters at +0x84
  uint32_t place;   // the point lit (the surface, as 0x82142F20 passes it): x, y, z at +0x00..+0x08
};

enum Flag : uint32_t {
  kSunFound = 1u << 0,         // a kind 3 light set row 0; Block::sun_data holds the game's [0x82911238]
  kRowsFromSet = 1u << 1,      // a kind 8 light copied the nine quadwords
  kPoint1 = 1u << 2,           // the nearest point light was written to rows 1 (and its old value to 2)
  kPoint2 = 1u << 3,           // a second point light was written to row 2
  kSceneLight = 1u << 4,       // row 2 is the scene light
  kAmbientFromTable = 1u << 5, // ambient went through the table
  kPromotedDirection = 1u << 6 // a kind 1 light became row 0's color (and maybe the ambient's tint)
};

// Each kind is counted by the parity log. All are expected to be 0.
enum Error : uint32_t {
  kErrorNoSet = 0,           // the set pointer is 0 (the game would read guest page 0 as a light set): unported
  kErrorUnusualGroup,        // group != 6: the game links through another field (FIX-A.md: "g >= 8")
  kErrorTooManyNodes,        // more than kMaxKeptNodes kept: unported
  kErrorWalkTooLong,         // the group ring didn't close in kMaxWalkSteps: unported
  kErrorNullData,            // a kind 1, 3, 5 or 8 light with data 0 (read from guest page 0, as the game does)
  kErrorPermuteShape,        // place_permute isn't "xyz from the first operand, w from the second"
  kErrorKinds
};

struct Block {
  uint8_t image[kBlockBytes];         // guest byte order: compare with the game's memory byte for byte
  uint8_t written[kBlockBytes / 8];   // bit (i & 7) of written[i >> 3]: the game writes byte i
  uint32_t flags;                     // Flag bits
  uint32_t errors;                    // bit e: Error e happened
  uint32_t sun_data;                  // the game's [0x82911238], when kSunFound
  uint32_t mode_word;                 // the game's [0x82912540]
  uint32_t set;                       // the light set used
  uint32_t group;                     // the group the filter walked
  uint32_t kept;                      // lights the filter kept
  uint8_t active_kinds[kRecordedKinds];  // the first kept lights' kinds, in the game's active (reversed) order
  // [rexglue-native thread2 helper impactmark] 2026-12-07: and their nodes, in the same order: the set's active
  // chain (+0x20 links) as 0x82150F18 leaves it, which cdDynamicDecal's Render 0x820D6928 walks for its four lights
  uint32_t active_nodes[kRecordedKinds];

  bool Written(uint32_t offset) const { return (written[offset >> 3] >> (offset & 7)) & 1; }
};

// Loads the .rdata constants. Returns false (and the port must not be used) only if the view can't be read.
bool LoadConstants(const GuestView& view, const Addresses& addresses, Constants* out);
// Loads the per-take globals.
void LoadGlobals(const GuestView& view, const Addresses& addresses, Globals* out);

// The model light of one draw: what 0x82142360 writes for (object, place) with the given view's set, as an image.
// Returns false when the result is unported (see Error); the block then holds no usable light. Never writes guest
// memory; the game's side effects (model+4 |= 0x07000000, [0x82912CC4], the sets' active chains, [0x82911238],
// [0x82912540] and the block itself) are left to the game.
bool Compute(const GuestView& view, const Inputs& in, const ViewLights& lights, const Constants& constants,
             const Globals& globals, Block* out);

// [rexglue-native thread2] 2026-12-01 fix A phase A2: what Compute would leave in the game's kept sun record
// (0x82911238; cod3mp 0x82A8E148) for (object, place) in this view, without the rest of the light: 0x82142360 stores
// the data of the first kind 3 light in its active order, which is the last kind 3 its filter walk keeps (the walk
// pushes each kept light to the front; kind 3 is always kept). Returns true and sets *data when there is one; false
// (the record keeps its value) when there is none or the result would be unported. For the take's walk in the game's
// draw order (A2.md section 3), so cheaper than Compute: no light is made.
// walked (when given): the lights walked, or kWalkUnported when Compute would be unported for want of a set or a closed
// ring; with at most kMaxKeptNodes walked Compute can't be unported for too many kept ones either.
constexpr uint32_t kWalkUnported = ~0u;
bool SunRecordFound(const GuestView& view, const Inputs& in, const ViewLights& lights, const Globals& globals,
                    uint32_t* data, uint32_t* walked = nullptr);

}  // namespace cod3::modellight
