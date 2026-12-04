// cod2mp - Call of Duty 2 title update 3's multiplayer fixes, rebuilt as our own code on the disc program. [tu-rebuild]
//
// The owner's rule (2026-11-09 17:28, repeated 2026-11-25): "replicate the patches without actually needing them".
// The port keeps running the disc's default_mp.xex; nothing from the update is shipped, loaded or needed. What the
// update changed and how it was read: dev/agents/tu-rebuild/TITLE-UPDATES.md (studied on the developer's PC only).
//
// Fix 1, out-of-bounds spots (cod2_tu_kill_triggers, on). The update's patch zone gave each of the twelve stock maps a
// list of upright cylinders around places players could climb to that the maps never meant them to reach (roofs,
// wall tops, gaps in the scenery), and a new script that kills a player standing in one. We do the same check in our
// own code after each server frame (G_RunFrame), from the table below.
//   - A cylinder is (x, y, z, radius, height). It reaches from z - 16 up to z - 16 + height (the update lowers every
//     cylinder by 16 units once, when the map starts).
//   - A player is in it when the feet (the entity's origin) are inside that height range and the distance across the
//     ground between the feet and the axis is less than radius + 16 (16 is the update's player radius).
//   - Only players who are alive and playing count (session state "playing", health above 0), as in the update.
//   - The player dies as by the game's own suicide (PlayerCmd_Suicide, the script method suicide()), which is what
//     the update's script calls, so the kill feed, score and respawn are the game's.
// Frame rate: the check runs once per server frame, which the game steps at a fixed rate independent of the drawn
// frame rate; the update checked at most every 0.05 s (four players per step), so checking every server frame is
// at least as strict.
//
// The table's numbers are the update's positions (facts about the stock maps), written out in our own table.

#if defined(COD2_MP)

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/dvar_peek.h"

REXCVAR_DEFINE_BOOL(cod2_tu_kill_triggers, true, "cod2/Fixes",
                    "Title update 3's out-of-bounds fix, rebuilt: on the twelve stock maps a player who reaches one of "
                    "the spots the maps never meant to be reachable (roofs, wall tops, gaps) dies, as with the update");

REXCVAR_DEFINE_BOOL(cod2_debug_tu_fixes, false, "cod2/Debug",
                    "Debug: log the title-update fixes' view of player 0 (position, health, session state) every 2 s");

// G_RunFrame(levelTime r3): the server's game frame (dev/cod2-decomp/x360_mp/names.tsv, 0x823D4F80).
REX_EXTERN(__imp__sub_823D4F80);
// PlayerCmd_Suicide(entref r3: entity number in the high half, class 0 in the low half), handler of the script
// method "suicide" (0x823E4900): clears god mode, sets health 0 and calls player_die(..., MOD_SUICIDE).
REX_EXTERN(sub_823E4900);

namespace {

// Disc program layout (read from its code, 2026-11-25):
//   g_entities 0x8366A900, 560 bytes each (PlayerCmd_Suicide: mulli 560, base 0x8366A900);
//   gentity +0x138 r.currentOrigin (the entity field table's "origin"), +0x158 client, +0x194 health (field "health");
//   gclient +0x26A8 sess.sessionState, 0 = playing (the client field "sessionstate"'s getter and setter).
constexpr uint32_t kEntities = 0x8366A900;
constexpr uint32_t kEntitySize = 560;
constexpr uint32_t kEntityOrigin = 0x138;
constexpr uint32_t kEntityClient = 0x158;
constexpr uint32_t kEntityHealth = 0x194;
constexpr uint32_t kClientSessionState = 0x26A8;
constexpr uint32_t kSessionPlaying = 0;
constexpr uint32_t kMaxClients = 64;

constexpr float kLowered = 16.0f;       // every cylinder starts this far below its listed height
constexpr float kPlayerRadius = 16.0f;  // added to every radius

struct Zone {
  float x, y, z, radius, height;
};
struct MapZones {
  const char* map;
  std::vector<Zone> zones;
};

const std::vector<MapZones>& Table() {
  static const std::vector<MapZones> table = {
    {"mp_breakout",
     {{5628, 4852, 312, 300, 300},
      {3840, 3776, 344, 310, 320},
      {3752, 5064, 344, 270, 240},
      {4070, 4132, 244, 12, 12},
      {4996, 5796, 392, 150, 100},
      {4692, 5212, 248, 110, 150},
      {5656, 5672, 180, 210, 180},
      {5884, 5444, 180, 210, 180},
      {5456, 3928, 270, 280, 200}}},
    {"mp_brecourt",
     {{-3086, 884, 168, 8, 12},
      {-1736, -1688, 184, 20, 12},
      {-1062, -1284, 180, 20, 12},
      {1220, -2930, 148, 27, 12}}},
    {"mp_burgundy",
     {{96, 2296, 168, 165, 170},
      {88, 2696, 200, 165, 140},
      {552, 2686, 200, 150, 140},
      {1144, 2000, 125, 165, 230},
      {1144, 1328, 147, 205, 200},
      {1444, 1948, 108, 27, 12},
      {144, 734, 130, 35, 12},
      {452, 981, 132, 16, 12}}},
    {"mp_carentan",
     {{976, 600, 316, 375, 270},
      {672, 368, 224, 100, 92},
      {928, 368, 224, 100, 92},
      {768, 1220, 310, 255, 180},
      {1180, 1524, 300, 360, 220},
      {354, 1918, 318, 530, 330},
      {168, 332, 152, 68, 128},
      {112, 604, 286, 244, 210},
      {1040, 3180, 294, 425, 320},
      {1328, 2432, 268, 355, 320},
      {-9, 187, 156, 21, 12},
      {956, 157, 156, 21, 12},
      {94, 1212, 150, 21, 12},
      {1218, 1764, 64, 60, 12},
      {1361, 1271, 64, 41, 12},
      {1820, 2050, 66, 136, 12},
      {-232, 2409, 76, 46, 6}}},
    {"mp_dawnville",
     {{-44, -15292, 168, 192, 80},
      {-1340, -16068, 24, 64, 80},
      {-1340, -16212, 24, 64, 80},
      {-528, -16488, 92, 12, 12},
      {1024, -16416, 244, 260, 120},
      {196, -15596, 243, 280, 180},
      {192, -16100, 227, 280, 180},
      {220, -16992, 250, 165, 100},
      {148, -16672, 250, 210, 170},
      {1024, -14720, 120, 192, 80}}},
    {"mp_downtown",
     {{1540, 33, 172, 17, 6},
      {1878, 60, 176, 17, 4}}},
    {"mp_farmhouse",
     {{-2808, 1308, 241, 280, 200},
      {-544, 232, 180, 121, 138},
      {-460, 416, 208, 161, 110},
      {-708, 368, 208, 161, 30},
      {-568, -144, 168, 64, 30},
      {-536, -536, 203, 243, 120},
      {-478, -308, 164, 93, 40},
      {-642, -336, 164, 93, 40},
      {12, -598, 252, 12, 12}}},
    {"mp_leningrad",
     {{330, 1098, 288, 72, 12},
      {630, 1096, 288, 72, 12},
      {-928, -640, 264, 136, 160},
      {-1200, -1024, 264, 465, 160},
      {-160, -736, 352, 360, 170},
      {990, 894, 224, 40, 80}}},
    {"mp_matmata",
     {{3856, 5632, 267, 276, 200},
      {4277, 5405, 160, 12, 12},
      {3578, 6055, 281, 16, 12},
      {3235, 6392, 147, 12, 12},
      {4379, 7373, 220, 12, 12},
      {3816, 6320, 292, 337, 140}}},
    {"mp_railyard",
     {{-1580, -1832, 476, 256, 12},
      {-880, 1888, 312, 256, 40},
      {-792, 1096, 288, 256, 60},
      {-224, 2296, 372, 565, 330},
      {236, 3264, 82, 105, 140},
      {-772, 528, 362, 330, 260},
      {-692, 72, 239, 138, 140},
      {392, 80, 200, 24, 30}}},
    {"mp_toujane",
     {{2025, 1835, 316, 277, 80},
      {1968, 1572, 284, 50, 30},
      {2060, 1584, 284, 50, 30},
      {736, 1652, 232, 110, 140},
      {584, 944, 296, 280, 140},
      {1850, 2855, 298, 12, 12},
      {1616, 720, 256, 12, 12},
      {1320, 536, 302, 12, 12},
      {1932, 1054, 336, 12, 12}}},
    {"mp_trainstation",
     {{4320, -4553, 130, 40, 12},
      {3940, -4565, 122, 21, 12},
      {3776, -4164, 136, 21, 12},
      {4092, -4038, 130, 21, 12},
      {6820, -3458, 144, 21, 12},
      {7224, -3390, 114, 18, 12},
      {7034, -2824, 114, 18, 12},
      {6441, -2980, 198, 25, 12},
      {6366, -2241, 114, 18, 12},
      {5037, -1955, 112, 18, 12},
      {6581, -2826, 104, 16, 12},
      {6690, -4634, 200, 128, 128},
      {7656, -1628, 106, 24, 12}}},
  };
  return table;
}

uint32_t Load32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap32(v);
}

float LoadF32(const uint8_t* base, uint32_t address) {
  const uint32_t bits = Load32(base, address);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

// The map now loaded, from the game's own "mapname" dvar (a string dvar: its value pointer at +8).
std::string MapName(PPCContext& ctx, uint8_t* base) {
  static uint32_t dvar = 0;
  if (dvar == 0) dvar = cod2::dvar_peek::FindDvar(ctx, base, "mapname");
  if (dvar == 0 || base[dvar + 6] != 7) return {};
  const uint32_t text = Load32(base, dvar + 8);
  if (text == 0) return {};
  std::string name;
  for (uint32_t i = 0; i < 64 && base[text + i]; ++i) name += char(base[text + i]);
  return name;
}

const std::vector<Zone>* ZonesFor(const std::string& map) {
  for (const MapZones& m : Table()) {
    if (map == m.map) return &m.zones;
  }
  return nullptr;
}

// Calls the game's suicide for one player from inside the frame hook: a fresh frame below the hooked function's,
// every register put back afterwards (as dvar_peek.cpp's FindDvar does).
void Suicide(PPCContext& ctx, uint8_t* base, uint32_t entnum) {
  const PPCContext saved = ctx;
  ctx.r1.u64 = (ctx.r1.u32 - 0x300) & ~0xFu;
  ctx.r3.u64 = uint64_t(entnum) << 16;
  sub_823E4900(ctx, base);
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
}

void CheckKillTriggers(PPCContext& ctx, uint8_t* base) {
  static std::string last_map;
  const std::string map = MapName(ctx, base);
  const std::vector<Zone>* zones = ZonesFor(map);
  if (map != last_map) {
    last_map = map;
    REXLOG_INFO("cod2mp: tu fixes: kill triggers: map {}: {} spots", map.empty() ? "?" : map,
                zones ? zones->size() : 0);
  }
  if (REXCVAR_GET(cod2_debug_tu_fixes)) {
    static int frames = 0;
    if (++frames % 40 == 0) {
      const uint32_t client = Load32(base, kEntities + kEntityClient);
      REXLOG_INFO("cod2mp: tu fixes: player 0: client {:08X} health {} state {} at ({:.0f} {:.0f} {:.0f})", client,
                  int32_t(Load32(base, kEntities + kEntityHealth)),
                  client ? Load32(base, client + kClientSessionState) : 99u, LoadF32(base, kEntities + kEntityOrigin),
                  LoadF32(base, kEntities + kEntityOrigin + 4), LoadF32(base, kEntities + kEntityOrigin + 8));
    }
  }
  if (!zones) return;
  for (uint32_t n = 0; n < kMaxClients; ++n) {
    const uint32_t ent = kEntities + n * kEntitySize;
    const uint32_t client = Load32(base, ent + kEntityClient);
    if (client == 0) continue;
    if (int32_t(Load32(base, ent + kEntityHealth)) <= 0) continue;
    if (Load32(base, client + kClientSessionState) != kSessionPlaying) continue;
    const float px = LoadF32(base, ent + kEntityOrigin);
    const float py = LoadF32(base, ent + kEntityOrigin + 4);
    const float pz = LoadF32(base, ent + kEntityOrigin + 8);
    for (const Zone& z : *zones) {
      const float bottom = z.z - kLowered;
      if (pz < bottom || pz > bottom + z.height) continue;
      const float dx = z.x - px, dy = z.y - py;
      if (std::sqrt(dx * dx + dy * dy) >= z.radius + kPlayerRadius) continue;
      REXLOG_INFO("cod2mp: tu fixes: kill triggers: player {} at ({:.0f} {:.0f} {:.0f}) inside ({:.0f} {:.0f} {:.0f} r{:.0f} "
                  "h{:.0f}) on {}: suicide",
                  n, px, py, pz, z.x, z.y, z.z, z.radius, z.height, map);
      Suicide(ctx, base, n);
      break;
    }
  }
}

}  // namespace

REX_HOOK_RAW(sub_823D4F80) {
  __imp__sub_823D4F80(ctx, base);
  if (REXCVAR_GET(cod2_tu_kill_triggers)) CheckKillTriggers(ctx, base);
}

#endif  // COD2_MP
