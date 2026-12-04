// cod4mp - Call of Duty 4 title update 4's multiplayer fixes, rebuilt as our own code on the disc program. [tu-rebuild]
//
// The owner's rule (2026-11-09 17:28, repeated 2026-11-25): "replicate the patches without actually needing them".
// The port keeps running the disc's default_mp.xex; nothing from the update is shipped, loaded or needed. What the
// update changed and how it was read: dev/agents/tu-rebuild/TITLE-UPDATES.md (studied on the developer's PC only).
//
// Fix 1, more team start spawns (cod4_tu_extra_spawns, on). On six maps the update added start spawn points for the
// gametypes' first spawns (Team Deathmatch, Domination, Sabotage starts, Search and Destroy attackers and defenders), so
// a full lobby doesn't start stacked on too few points. The update did it in script: it spawned helper entities and
// taught the spawn logic to merge them into each list. We do it in the engine instead: right after the map's own
// entities are spawned (G_LoadStructs, called by G_InitGame before any level or gametype script runs) we spawn one
// entity per extra point with the spawn point's own classname, origin and facing. The disc's unchanged spawn scripts
// then find them as ordinary spawn points (getentarray by classname), which is what the update's merged list gives.
//   - A new entity takes its classname string from one of the map's own spawn points of that kind (the same string id,
//     through the game's Scr_SetString, which counts the reference). A kind the map has none of is skipped and logged.
//   - Facing: pitch 0, the listed yaw, roll 0 (as the update).
// The table's numbers are the update's positions (facts about the stock maps), written out in our own table.

#if defined(COD4_MP)

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(cod4_tu_extra_spawns, true, "cod4",
                    "Multiplayer: title update 4's extra team start spawns on Backlot, Bloc, District, Convoy, Crash and "
                    "Overgrown, rebuilt (64 points), so a full lobby doesn't start stacked");

// G_LoadStructs (0x8224DC90, dev/x360-family/cod4_360/mp/names_kisak.tsv): G_InitGame calls it right after the
// map's entities are spawned and before the level's and gametype's scripts start.
REX_EXTERN(__imp__sub_8224DC90);
REX_EXTERN(sub_8224A508);  // G_Spawn() -> gentity_s* (GScr_Spawn calls it)
REX_EXTERN(sub_8221D6D0);  // Scr_SetString(uint16_t* to r3, uint16_t from r4) (GScr_Spawn sets the classname with it)

namespace {

// Disc program layout (read from its code, 2026-11-25):
//   level_locals 0x82A05F40: +4 gentities, +12 num_entities (G_Spawn); gentity 628 bytes (G_Spawn: mulli 628);
//   gentity +0x13C r.currentOrigin, +0x148 r.currentAngles, +0x170 classname (u16 string id) (the entity field table
//   at 0x82046D18); the script string table's base pointer at 0x82B8405C, text of id n at base + n * 12 + 4
//   (G_CallSpawnEntity, GScr_Spawn); the "mapname" dvar's pointer at 0x849AF4A4 (registered in 0x82201148), a
//   string dvar's value pointer at +12.
constexpr uint32_t kLevel = 0x82A05F40;
constexpr uint32_t kEntitySize = 628;
constexpr uint32_t kEntityOrigin = 0x13C;
constexpr uint32_t kEntityAngles = 0x148;
constexpr uint32_t kEntityClassname = 0x170;
constexpr uint32_t kStringTableBase = 0x82B8405C;
constexpr uint32_t kMapnameDvar = 0x849AF4A4;

struct Spawn {
  const char* classname;
  float x, y, z, yaw;
};
struct MapSpawns {
  const char* map;
  std::vector<Spawn> spawns;
};

const std::vector<MapSpawns>& Table() {
  static const std::vector<MapSpawns> table = {
    {"mp_backlot",
     {{"mp_tdm_spawn_axis_start", -32, -2472, 128, 90},
      {"mp_sab_spawn_axis_start", -32, -2472, 120, 90},
      {"mp_dom_spawn_axis_start", -624, -2384, 80, 0}}},
    {"mp_bloc",
     {{"mp_tdm_spawn_axis_start", -1416, -3846, 28, 270},
      {"mp_dom_spawn_axis_start", -1416, -3846, 28, 270},
      {"mp_sab_spawn_axis_start", -1416, -3846, 28, 270},
      {"mp_sd_spawn_attacker", -1416, -3846, 28, 270},
      {"mp_tdm_spawn_allies_start", 4354, -6400, 28, 180},
      {"mp_dom_spawn_allies_start", 4354, -6400, 28, 180},
      {"mp_sab_spawn_allies_start", 4354, -6400, 28, 180},
      {"mp_sd_spawn_defender", 4354, -6400, 28, 180}}},
    {"mp_citystreets",
     {{"mp_sd_spawn_defender", 4816, 1520, 32, 270},
      {"mp_sd_spawn_defender", 4800, 1444, 32, 270},
      {"mp_sd_spawn_defender", 4728, 1440, 32, 270},
      {"mp_sd_spawn_defender", 4604, 1432, 32, 270},
      {"mp_sd_spawn_defender", 4668, 1425, 32, 270},
      {"mp_sd_spawn_attacker", 4904, -2567, 0, 90},
      {"mp_sd_spawn_attacker", 4964, -2567, 0, 90},
      {"mp_tdm_spawn_axis_start", 2192, -402, -44, 0},
      {"mp_tdm_spawn_axis_start", 2188, -462, -44, 0},
      {"mp_tdm_spawn_axis_start", 2188, -522, -44, 0},
      {"mp_tdm_spawn_axis_start", 2300, -462, -44, 0},
      {"mp_tdm_spawn_allies_start", 6292, -292, 12, 180},
      {"mp_tdm_spawn_allies_start", 6312, -364, 12, 180},
      {"mp_dom_spawn_axis_start", 2350, 646, 8, 0},
      {"mp_dom_spawn_axis_start", 2350, 690, 8, 0},
      {"mp_dom_spawn_allies_start", 6292, -292, 12, 180},
      {"mp_dom_spawn_allies_start", 6312, -364, 12, 180},
      {"mp_sab_spawn_axis_start", 2404.5, 646.7, 28, 0},
      {"mp_sab_spawn_axis_start", 2404.5, 690.7, 28, 0},
      {"mp_sab_spawn_axis_start", 2394, -412, -48, 0},
      {"mp_sab_spawn_axis_start", 2398, -472, -48, 0},
      {"mp_sab_spawn_allies_start", 6292, -292, 12, 180},
      {"mp_sab_spawn_allies_start", 6312, -364, 12, 180}}},
    {"mp_convoy",
     {{"mp_tdm_spawn_axis_start", 2712, -272, -44, 180},
      {"mp_sd_spawn_attacker", 2712, -272, -44, 180},
      {"mp_sab_spawn_axis_start", 2712, -272, -44, 180},
      {"mp_dom_spawn_axis_start", 2712, -272, -44, 180},
      {"mp_tdm_spawn_allies_start", -2496, 712, -44, 0},
      {"mp_sd_spawn_defender", -2496, 712, -44, 0},
      {"mp_sab_spawn_allies_start", -2496, 712, -44, 0},
      {"mp_dom_spawn_allies_start", -2496, 712, -44, 0}}},
    {"mp_crash",
     {{"mp_tdm_spawn_axis_start", -376, 2224, 260, 270},
      {"mp_dom_spawn_axis_start", -384, 2224, 256, 270},
      {"mp_sab_spawn_axis_start", -392, 2224, 256, 270},
      {"mp_dom_spawn_allies_start", 1184, -1824, 64, 90},
      {"mp_tdm_spawn_allies_start", 1184, -1832, 68, 90},
      {"mp_sab_spawn_allies_start", 1184, -1832, 64, 90}}},
    {"mp_overgrown",
     {{"mp_dom_spawn_axis_start", 368, 672, -168, 270},
      {"mp_dom_spawn_axis_start", 448, 752, -168, 270},
      {"mp_dom_spawn_axis_start", 370, 438, -111, 270},
      {"mp_sab_spawn_axis_start", 544, 344, -144, 270},
      {"mp_sd_spawn_defender", 560, 344, -168, 270},
      {"mp_sd_spawn_defender", 480, 376, -168, 270},
      {"mp_sd_spawn_defender", 423, 348, -116, 270},
      {"mp_tdm_spawn_axis_start", 2340.9, -902, -170.3, 270},
      {"mp_tdm_spawn_allies_start", -1637.4, -4423.9, -114.2, 90},
      {"mp_dom_spawn_allies_start", -1228, -4986, -120, 90},
      {"mp_dom_spawn_allies_start", -1452, -4970, -120, 90},
      {"mp_dom_spawn_allies_start", -1225, -5108, -107, 90},
      {"mp_sab_spawn_allies_start", 1253, -4301, -60, 70},
      {"mp_sd_spawn_attacker", -1228, -4986, -120, 90},
      {"mp_sd_spawn_attacker", -1452, -4970, -120, 90},
      {"mp_sd_spawn_attacker", -1200, -5076, -100, 90}}},
  };
  return table;
}

uint32_t Load32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap32(v);
}

uint16_t Load16(const uint8_t* base, uint32_t address) {
  uint16_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap16(v);
}

void StoreF32(uint8_t* base, uint32_t address, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  bits = __builtin_bswap32(bits);
  std::memcpy(base + address, &bits, sizeof(bits));
}

bool GuestPointer(uint32_t p) { return p >= 0x82000000u && p < 0xA0000000u; }

std::string GuestText(const uint8_t* base, uint32_t p) {
  std::string s;
  if (!GuestPointer(p)) return s;
  for (uint32_t i = 0; i < 64 && base[p + i]; ++i) s += char(base[p + i]);
  return s;
}

std::string MapName(const uint8_t* base) {
  const uint32_t dvar = Load32(base, kMapnameDvar);
  if (!GuestPointer(dvar)) return {};
  return GuestText(base, Load32(base, dvar + 12));
}

std::string StringText(const uint8_t* base, uint16_t id) {
  const uint32_t table = Load32(base, kStringTableBase);
  if (!GuestPointer(table) || id == 0) return {};
  return GuestText(base, table + uint32_t(id) * 12 + 4);
}

// The string id one of the map's own entities uses for `classname`, or 0.
uint16_t FindClassnameId(const uint8_t* base, const char* classname) {
  const uint32_t ents = Load32(base, kLevel + 4);
  const uint32_t count = Load32(base, kLevel + 12);
  if (!GuestPointer(ents) || count > 1024) return 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint16_t id = Load16(base, ents + i * kEntitySize + kEntityClassname);
    if (id != 0 && StringText(base, id) == classname) return id;
  }
  return 0;
}

// Calls one of the game's functions from inside the hook with a fresh frame below the hooked one's; every register
// is put back afterwards and r3 is returned.
template <typename F>
uint32_t CallGuest(PPCContext& ctx, uint8_t* base, F f, uint32_t r3 = 0, uint32_t r4 = 0) {
  const PPCContext saved = ctx;
  ctx.r1.u64 = (ctx.r1.u32 - 0x300) & ~0xFu;
  ctx.r3.u64 = r3;
  ctx.r4.u64 = r4;
  f(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
  return result;
}

void AddExtraSpawns(PPCContext& ctx, uint8_t* base) {
  const std::string map = MapName(base);
  const MapSpawns* entry = nullptr;
  for (const MapSpawns& m : Table()) {
    if (map == m.map) entry = &m;
  }
  if (!entry) {
    REXLOG_INFO("cod4mp: tu fixes: extra spawns: map {}: none", map.empty() ? "?" : map);
    return;
  }
  int added = 0, skipped = 0;
  for (const Spawn& s : entry->spawns) {
    const uint16_t id = FindClassnameId(base, s.classname);
    if (id == 0) {
      ++skipped;
      REXLOG_WARN("cod4mp: tu fixes: extra spawns: {} has no {} of its own; ({:.0f} {:.0f} {:.0f}) skipped", map,
                  s.classname, s.x, s.y, s.z);
      continue;
    }
    const uint32_t ent = CallGuest(ctx, base, sub_8224A508);
    if (!GuestPointer(ent)) {
      ++skipped;
      continue;
    }
    CallGuest(ctx, base, sub_8221D6D0, ent + kEntityClassname, id);
    StoreF32(base, ent + kEntityOrigin, s.x);
    StoreF32(base, ent + kEntityOrigin + 4, s.y);
    StoreF32(base, ent + kEntityOrigin + 8, s.z);
    StoreF32(base, ent + kEntityAngles, 0.0f);
    StoreF32(base, ent + kEntityAngles + 4, s.yaw);
    StoreF32(base, ent + kEntityAngles + 8, 0.0f);
    ++added;
  }
  REXLOG_INFO("cod4mp: tu fixes: extra spawns: map {}: {} added, {} skipped", map, added, skipped);
}

}  // namespace

REX_HOOK_RAW(sub_8224DC90) {
  __imp__sub_8224DC90(ctx, base);
  if (REXCVAR_GET(cod4_tu_extra_spawns)) AddExtraSpawns(ctx, base);
}

#endif  // COD4_MP
