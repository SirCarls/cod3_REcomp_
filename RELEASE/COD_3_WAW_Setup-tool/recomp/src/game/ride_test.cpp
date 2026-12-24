// cod3 and cod3mp - [rexglue-native thread2 helper] 2026-12-01 ridetest: a deterministic vehicle ride for tests
// (cod3_test_ride, cod3_test_ride_pad) and the VEHICLES V4 counter line (cod3_debug_vehicle_counters). Tests and debug
// only; every switch is off by default and nothing here runs or changes anything while they are off. game/ride_test.h
// has the switch syntax.
//
// What the game does, and what we call (read in P/dev/waw-decomp/cod3, decomp/*.c and mp/decomp/*.c; tables found in
// each program's image):
// - The game's use of an entity is an export of the game module: campaign 0x824AA3F0 (in the export table at
//   0x825F61DC), cod3mp 0x824C87B0 (stored at export +0x714 by mp/decomp/824D0000.c:716). It takes the used entity's
//   handle and the user's, notifies the used entity with the user, then calls the entity's use handler from the use
//   array (campaign 0x825F3890, cod3mp 0x825FD088) by its handler byte +0x303 with (entity, user, user)
//   (decomp/824A0000.c FUN_824aa3f0; mp/decomp/824C0000.c FUN_824c87b0). A vehicle's byte is 3:
//   - campaign 0x82561110 (decomp/82560000.c:583): a rider gets the exit 0x8255FC50 (-> 0x8255A820, the exit the
//     vehicle fixes use); anyone else gets the enter 0x8255FDB8 (decomp/82550000.c:10122), which starts the vehicle
//     class's interaction for the active local client (class +0x274 or +0x294; 0x82501BA8) or claims the class's
//     seat (spClientSeat, class +0x40) directly with 0x8255ABB8 (decomp/82550000.c:6867). Exception: a vehicle whose
//     info +0x538 is set with health under 0.2 hurts the user instead (0x82410B20).
//   - cod3mp 0x82579CB8 (mp/decomp/82570000.c): at most one use a second in the whole game (0x82C9DF0C against level
//     time 0x82C2826C); a non-rider's use picks the seat by the use point nearest the user (0x8256EAE8: the cached
//     tags at info +0x4B4, tag_enter_right/left/back/back_left/back_right/wheel_front, at most 50 units away; seat map
//     0x825FDC6C = 2,0,1,1,1,1, i.e. left = the driver's seat 0, right = passenger seat 2, the others the gunner's seat
//     1; a vehicle of class type 2 (tanks) takes the first free seat), then sends the host the seat request (message
//     0x49, 0x823E7340), whose handler 0x823FD558 seats the player with 0x82585540 (vehicle, player, ..., seat): the
//     enter that mirrors the exit 0x8257E118. A vehicle with info +0x518 set AND health (entity +0x198) under 0.2
//     (0x82683630) hurts the user instead (0x824278E8). The request goes through the session's player manager (the
//     network holder *0x82BCCAC0, its +0 the manager; map_session_mp.cpp): with no session (a map command with
//     cod3mp_debug_map_session 0) the handler returns before it, so here the game's enter 0x82585540 is called
//     instead, with what the request's handler passes (vehicle, player, the vehicle's own +0x308, seat, 0).
// [rexglue-native thread2 helper] 2026-12-07 ridefix1: BL-4 (cod3mp, mp_merv, map_session 0) logged "5 matching, none
//     usable": the first draft took info +0x518 alone as "burning". It is the vehicle's effect object, made at spawn
//     for every class that names one (mp/decomp/82570000.c:8995-9008, class +0x21C), so every mp_merv vehicle was
//     refused. The game's own test is +0x518 and health < 0.2 (generated sub_82579CB8: lwz 1304, lfs 408,
//     fcmpu against 0x82683630 = 0.2; the campaign's 0x82561110: +0x538 and health < 0.2). The handler byte (+0x303 =
//     3, set by the vehicle spawn 0x8257BAB0, mp/decomp/82570000.c) and the seat words were right. The wait line now
//     counts each reason.
// - Before the use, the player is put at that use point by the setviewpos command's own core (campaign
//   Cmd_SetViewpos_f 0x82543048: 0x8253D020 origin, SetClientViewAngle 0x82540168, SV_LinkEntity 0x82513198 with the
//   entity still in r3; cod3mp Scr_setviewpos 0x82565688: 0x8255E118, 0x82560C28, 0x82530720) without its cheat test.
//   The use point is the vehicle's own tag (cod3mp: the cached use-point tag; campaign: tag_enter_driver, else
//   tag_enter_left, looked up as the seat claim does: NameHash 0x820CEBB8, the model's tag 0x8241D820, the tag's
//   world matrix 0x8254D2A8 with the position at +0x30; cod3mp 0x820E10E0, 0x82435668, 0x8256E808). The campaign's
//   claim then moves the player into the seat itself (0x8253D020 at decomp/82550000.c:6970).
// - Riding: playerState flags (campaign gclient +0xD0, cod3mp +0xF0) bit 0x100000 and the player entity's +0x1B0 =
//   the vehicle's handle; the claim sets both and the exit clears both (decomp/82550000.c:6699-6866, 6990-7000).
//
// Split screen: one entry per local player (p1-p4), each its own spawn wait, vehicle, ride and pad; cod3mp's one use
// a second is kept by starting entries at least kUseGapMs apart. The counter line is one per local player.
//
// [searched first] VEHICLES.md (V4-V8), fix-v4/README.md, fix-v678 (vehicle_fixes.cpp: layouts, the use array
// indexes), fix-v5v1 (which maps have which vehicles), keybinds/NOTES.md (c) (the vehicle aliases), the layouts'
// buttonalias/stickalias lines (config/xenon_a.cfg, mp_xenon_a.cfg, ts_def.cfg, ts_sp.cfg), test_autojoin_mp.cpp
// (the spawn test and its addresses), addresses.h / addresses_mp.h (kSetViewPos). Nothing here was run.

#include "game/ride_test.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/engine.h"  // QueueGuestTask: the guest calls run on the game's thread with a context
#include "game/guest.h"
#include "game/pose_blend.h"
#include "game/ride_bones.h"
#include "test_input.h"  // ScriptedInputDriver::PressNow

REXCVAR_DEFINE_STRING(cod3_test_ride, "", "cod3",
                      "Tests only: put local players in vehicles through the game's own use, once each has spawned: "
                      "<player>:<vehicle class part|nearest>[:driver|gunner|passenger|beside], joined with ';' (\"1:nearest;"
                      "2:mp_shermanTank\"); empty: off");
REXCVAR_DEFINE_DOUBLE(cod3_test_ride_after_s, 3.0, "cod3",
                      "Tests only: seconds after a player has spawned (and cod3_test_ride_settle_ms) before its "
                      "cod3_test_ride entry runs")
    .range(0.0, 600.0);
REXCVAR_DEFINE_INT32(cod3_test_ride_settle_ms, 3000, "cod3",
                     "Tests only: how long a player must have been spawned and on foot before cod3_test_ride counts it")
    .range(0, 60000);
REXCVAR_DEFINE_INT32(cod3_test_ride_wait_s, 300, "cod3",
                     "Tests only: seconds from the program's start (or a ride step's) that a cod3_test_ride entry may "
                     "wait for its player and vehicle before it logs VOID")
    .range(10, 1800);
REXCVAR_DEFINE_STRING(cod3_test_ride_pad, "", "cod3",
                      "Tests only: pad presses relative to each rider's ride start, joined with '|': [pN:]<seconds>:"
                      "<what as in cod3_test_input>[:<hold seconds>] (\"0.5:RT+LX=0.6:8|9:B:2\"); empty: off");
REXCVAR_DEFINE_INT32(cod3_debug_vehicle_counters, 0, "cod3/Debug",
                     "Debug: every N seconds one line per local player with its vehicle, its ride_bones view's counts "
                     "and pose_blend's vehicle counts (VEHICLES V4); 0: off")
    .range(0, 3600);

namespace cod3::ride_test {
namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

// --- program layouts -------------------------------------------------------------------------------------------
struct Layout {
  const char* program;
  uint32_t ent_table;     // the entity handle table's (entity, generation) pairs, 8 bytes a slot (vehicle_fixes.cpp)
  uint32_t players;       // -> the player entity list: + 4 * (local client + 1)
  uint32_t ent_handle;    // entity: its own handle
  uint32_t ent_client;    // entity: its gclient (playerState first)
  uint32_t ent_vehicle;   // entity: the vehicle info (0 for anything else)
  uint32_t ent_model;     // entity: its model (the tag lookups')
  uint32_t ps_flags;      // playerState flags; 0x100000 riding
  uint32_t ps_seat;       // playerState: the seat ridden (-1 none)
  uint32_t seat_words;    // vehicle info: seat 0's occupant handle; + 0x1C a seat
  int32_t seats;          // seats the game's own loops walk
  uint32_t class_table;   // vehicle classes by info +0x178; class +0: its name (char[32]), +0x20 type, +0x40 SP seat
  uint32_t level_time;    // the level's milliseconds
  uint32_t burning;       // vehicle info: set, with health under 0.2, = the use handler hurts the user instead
  uint32_t use_export;    // UseEntity(entity handle, user handle)
  uint32_t teleport;      // the setviewpos core: origin
  uint32_t view_angle;    // SetClientViewAngle(entity, angles)
  uint32_t link;          // SV_LinkEntity(entity)
  uint32_t name_hash;     // NameHash(name) -> token
  uint32_t tag_index;     // (model, token) -> tag index (-1 none)
  uint32_t tag_matrix;    // (entity, tag index, out) -> the tag's world matrix, position at +0x30
};
#if defined(COD3_MP)
constexpr Layout kL{"cod3mp",     0x82BD1FC0, 0x82BCC7FC, 0x1E4,      0x200,      0x20C,      0x1EC,
                    0xF0,         0x514,      0x1E4,      11,         0x82B2DC90, 0x82C2826C, 0x518,
                    0x824C87B0,   0x8255E118, 0x82560C28, 0x82530720, 0x820E10E0, 0x82435668, 0x8256E808};
#else
constexpr Layout kL{"cod3",       0x82A2DCD0, 0x82A2AB40, 0x1F4,      0x210,      0x21C,      0x1FC,
                    0xD0,         0x4F4,      0x1AC,      14,         0x829B1950, 0x82A4E82C, 0x538,
                    0x824AA3F0,   0x8253D020, 0x82540168, 0x82513198, 0x820CEBB8, 0x8241D820, 0x8254D2A8};
#endif
constexpr uint32_t kEntOrigin = 0x150;    // entity: its position (both programs; the seat picker reads the user's)
constexpr uint32_t kEntAngles = 0x160;    // entity: its angles
constexpr uint32_t kEntLink = 0x1B0;      // player: the ridden vehicle's handle
constexpr uint32_t kEntUseHandler = 0x303;  // entity: the use array index (3: a vehicle's)
constexpr uint32_t kEntHealthFrac = 0x198;  // entity: health as a fraction (the use handler's hurt test)
constexpr float kHurtBelow = 0.2f;          // cod3mp 0x82683630; the campaign's 0x82561110 literal
constexpr uint32_t kInfoClass = 0x178;    // vehicle info: class index (int16)
constexpr uint32_t kRiding = 0x100000;
constexpr uint32_t kSeatStride = 0x1C;
constexpr uint32_t kEntities = 0x1000;
#if defined(COD3_MP)
constexpr int kLocalPlayers = 4;
constexpr uint32_t kClassType = 0x20;  // class: type (int16; 2: tanks take the first free seat)
// cod3mp's use-point tags (info +0x4B4, 6 of them) and the seat each gives (0x825FDC6C).
constexpr uint32_t kInfoUsePoints = 0x4B4;
constexpr int kUsePoints = 6;
constexpr int kUsePointSeat[kUsePoints] = {2, 0, 1, 1, 1, 1};
constexpr int32_t kTankType = 2;
// Who plays and has spawned (test_autojoin_mp.cpp's constants; server_step_mp.cpp's local client words).
constexpr uint32_t kLocalClientState = 0x82C7A31C + 0xC;  // + 3208 * n: 0 none, 1 signed in, 2 in the match
constexpr uint32_t kLocalClientStride = 3208;
constexpr uint32_t kClientState = 0x82C2DAC8;  // 2 while the client plays in a match (session.cpp)
constexpr uint32_t kMenuSystems = 0x82C6B2CC;  // + 4 * local player: the in-match menu system; +0x1C its open page
constexpr uint32_t kMenuCurrent = 0x1C;
constexpr uint32_t kPauseFlags = 0x82C73024;   // + local player: 1 while a menu has the player paused
constexpr uint32_t kEntTeamClient = 0x208;     // entity: its client; client + 4: its team (1 axis, 2 allies)
constexpr int64_t kUseGapMs = 1500;            // more than the use handler's one second
constexpr uint32_t kNetHolder = 0x82BCCAC0;    // -> the network holder; its +0 the session's player manager (0: none)
constexpr uint32_t kEnter = 0x82585540;        // the seat request's enter (vehicle, player, health, seat, 0)
constexpr uint32_t kEntHealth = 0x308;         // entity: health (0x82585540 writes its third argument there)
#else
constexpr int kLocalPlayers = 1;
constexpr uint32_t kClassSpSeat = 0x40;  // class: the campaign player's seat (spClientSeat)
constexpr int64_t kUseGapMs = 500;
#endif
constexpr int64_t kSeatWaitMs = 5000;  // a use that doesn't seat the player in this long is tried again
constexpr int kAttempts = 3;

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}
const int64_t g_start_ms = NowMs();
double SinceStartS(int64_t ms) { return double(ms - g_start_ms) / 1000.0; }

bool Live(uint8_t* base, uint32_t handle) {
  const uint32_t index = handle & 0x3FFF;
  if (index >= kEntities) return false;
  const uint32_t slot = kL.ent_table + 8 * index;
  return (handle >> 14) == g::ReadU32(base, slot + 4) && g::ReadU32(base, slot) != 0;
}
uint32_t Entity(uint8_t* base, uint32_t handle) {
  return Live(base, handle) ? g::ReadU32(base, kL.ent_table + 8 * (handle & 0x3FFF)) : 0;
}
uint32_t Number(uint8_t* base, uint32_t ent) { return g::ReadU32(base, ent + kL.ent_handle) & 0x3FFF; }

uint32_t Player(uint8_t* base, int c) {
  const uint32_t list = g::ReadU32(base, kL.players);
  return Valid(list) ? g::ReadU32(base, list + 4 * uint32_t(c + 1)) : 0;
}
uint32_t Client(uint8_t* base, uint32_t player) {
  return Valid(player) ? g::ReadU32(base, player + kL.ent_client) : 0;
}
bool Riding(uint8_t* base, uint32_t player) {
  const uint32_t ps = Client(base, player);
  return Valid(ps) && (g::ReadU32(base, ps + kL.ps_flags) & kRiding) != 0;
}
// The vehicle the player rides (0: none).
uint32_t RiddenBy(uint8_t* base, uint32_t player) {
  if (!Riding(base, player)) return 0;
  const uint32_t vehicle = Entity(base, g::ReadU32(base, player + kEntLink));
  return Valid(vehicle) && Valid(g::ReadU32(base, vehicle + kL.ent_vehicle)) ? vehicle : 0;
}
int32_t Seat(uint8_t* base, uint32_t player) {
  const uint32_t ps = Client(base, player);
  return Valid(ps) ? g::ReadS32(base, ps + kL.ps_seat) : -1;
}

uint32_t Class(uint8_t* base, uint32_t vehicle) {
  const uint32_t info = g::ReadU32(base, vehicle + kL.ent_vehicle);
  if (!Valid(info)) return 0;
  const int16_t index = int16_t(g::ReadU16(base, info + kInfoClass));
  return index < 0 ? 0 : g::ReadU32(base, kL.class_table + 4 * uint32_t(index));
}
std::string ClassName(uint8_t* base, uint32_t vehicle) {
  const uint32_t c = Class(base, vehicle);
  return Valid(c) ? g::ReadString(base, c, 32) : std::string("?");
}

struct Vec {
  float x = 0, y = 0, z = 0;
};
Vec Origin(uint8_t* base, uint32_t ent) {
  return {g::ReadF32(base, ent + kEntOrigin), g::ReadF32(base, ent + kEntOrigin + 4),
          g::ReadF32(base, ent + kEntOrigin + 8)};
}
float Dist(const Vec& a, const Vec& b) {
  const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::string Lower(std::string s) {
  for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

// Is the local player c in the game and spawned on foot (no menu, not paused)?
bool Plays(uint8_t* base, int c) {
#if defined(COD3_MP)
  return g::ReadU32(base, kLocalClientState + kLocalClientStride * uint32_t(c)) != 0;
#else
  (void)base;
  return c == 0;
#endif
}
bool SpawnedNow(uint8_t* base, int c, std::string* why) {
  const uint32_t player = Player(base, c);
  if (!Valid(player) || !Valid(Client(base, player))) {
    if (why) *why = "no player entity";
    return false;
  }
#if defined(COD3_MP)
  if (g::ReadU32(base, kClientState) != 2) {
    if (why) *why = "not in a match";
    return false;
  }
  const uint32_t system = g::ReadU32(base, kMenuSystems + 4 * uint32_t(c));
  if (Valid(system) && g::ReadU32(base, system + kMenuCurrent) != 0xFFFFFFFF) {
    if (why) *why = "an in-match page is open";
    return false;
  }
  if (g::ReadU8(base, kPauseFlags + uint32_t(c)) != 0) {
    if (why) *why = "paused";
    return false;
  }
  const uint32_t team_client = g::ReadU32(base, player + kEntTeamClient);
  const uint32_t team = Valid(team_client) ? g::ReadU32(base, team_client + 4) : 0;
  if (team != 1 && team != 2) {
    if (why) *why = "no team";
    return false;
  }
#endif
  if (Riding(base, player)) {
    if (why) *why = "riding a vehicle the game put it in";
    return false;
  }
  return true;
}

// --- the entries -----------------------------------------------------------------------------------------------
enum class Step { kWaitSpawn, kReady, kRequested, kRiding, kBeside, kDone, kFailed };
struct Entry {
  int player = 0;           // local client 0-3
  std::string target;       // "nearest" or a part of the class name (lower case)
  bool stand_beside = false;  // only put at the vehicle's use point: the test presses Use itself
  Vec vehicle_place;          // where the vehicle was then (stand_beside)
  int seat = 0;             // wanted: 0 driver, 1 gunner, 2 passenger (cod3mp; the campaign takes the class's)
  std::string text;         // as written
  Step step = Step::kWaitSpawn;
  int64_t first_ms = 0;     // when it first waited (the cod3_test_ride_wait_s clock)
  int64_t spawned_ms = -1;  // since when the player is spawned and on foot (-1: not now)
  int64_t ready_ms = 0;     // when it may request
  int64_t requested_ms = 0;
  int attempts = 0;
  uint32_t vehicle = 0, vehicle_handle = 0;  // asked for
  std::string vehicle_class;
  uint32_t ridden = 0;      // riding now (ride start seen)
  uint32_t ridden_number = 0;
  int64_t ride_start_ms = 0;
  std::string waiting_for;  // the last reason logged
  bool listed = false;      // the vehicle list was logged
};
struct PadStep {
  int player = -1;  // -1: every rider
  double at_s = 0, hold_s = 0.15;
  std::string what;
};
struct PendingPress {
  int player = 0;
  int64_t due_ms = 0;
  std::string what;
  double hold_s = 0;
};

std::mutex g_mutex;  // the entries: EachFrame (frame hook) and the guest tasks; both on the game's main thread
std::vector<Entry> g_entries;
bool g_parsed = false;
std::vector<PadStep> g_pad_steps;
std::vector<PendingPress> g_presses;
int64_t g_last_request_ms = 0;
uint32_t g_last_level_ms = 0;
uint32_t g_scratch = 0;  // guest memory for the tag matrix and the teleport's vectors (0x80 bytes)

bool ParseTarget(const std::string& text, Entry& e) {
  std::string target = text, seat;
  if (const size_t colon = text.find(':'); colon != std::string::npos) {
    target = text.substr(0, colon);
    seat = Lower(text.substr(colon + 1));
  }
  target = Lower(target);
  if (target.empty()) return false;
  e.target = target;
  if (seat.empty() || seat == "driver" || seat == "0") {
    e.seat = 0;
  } else if (seat == "gunner" || seat == "1") {
    e.seat = 1;
  } else if (seat == "passenger" || seat == "2") {
    e.seat = 2;
  } else if (seat == "beside") {
    e.stand_beside = true;
  } else {
    return false;
  }
  return true;
}

void ParseAll() {
  g_parsed = true;
  const std::string all = REXCVAR_GET(cod3_test_ride);
  size_t start = 0;
  while (start < all.size()) {
    size_t end = all.find(';', start);
    if (end == std::string::npos) end = all.size();
    const std::string text = all.substr(start, end - start);
    start = end + 1;
    if (text.empty()) continue;
    Entry e;
    e.text = text;
    const size_t colon = text.find(':');
    const std::string who = colon == std::string::npos ? std::string() : text.substr(0, colon);
    const std::string p = !who.empty() && (who[0] == 'p' || who[0] == 'P') ? who.substr(1) : who;
    const bool ok = p.size() == 1 && p[0] >= '1' && p[0] < char('1' + kLocalPlayers) &&
                    ParseTarget(text.substr(colon + 1), e);
    if (!ok) {
      REXLOG_WARN("{}: ride test: \"{}\" not understood (<player 1-{}>:<class part|nearest>[:driver|gunner|"
                  "passenger])", kL.program, text, kLocalPlayers);
      continue;
    }
    e.player = p[0] - '1';
    e.first_ms = NowMs();
    g_entries.push_back(e);
  }
  const std::string pads = REXCVAR_GET(cod3_test_ride_pad);
  start = 0;
  while (start < pads.size()) {
    size_t end = pads.find_first_of("|,", start);  // ',' too: a list line's value can't always hold '|'
    if (end == std::string::npos) end = pads.size();
    std::string text = pads.substr(start, end - start);
    start = end + 1;
    if (text.empty()) continue;
    PadStep s;
    if (text.size() > 3 && (text[0] == 'p' || text[0] == 'P') && text[1] >= '1' && text[1] <= '4' && text[2] == ':') {
      s.player = text[1] - '1';
      text = text.substr(3);
    }
    const size_t a = text.find(':');
    const size_t b = a == std::string::npos ? a : text.find(':', a + 1);
    char* tail = nullptr;
    s.at_s = std::strtod(text.c_str(), &tail);
    s.what = a == std::string::npos ? std::string() : text.substr(a + 1, b == std::string::npos ? b : b - a - 1);
    if (b != std::string::npos) s.hold_s = std::strtod(text.c_str() + b + 1, nullptr);
    if (a == std::string::npos || tail != text.c_str() + a || s.what.empty() || !std::isfinite(s.at_s) ||
        s.at_s < 0 || !std::isfinite(s.hold_s) || s.hold_s <= 0) {
      REXLOG_WARN("{}: ride test: pad step \"{}\" not understood ([pN:]<seconds>:<what>[:<hold>])", kL.program, text);
      continue;
    }
    g_pad_steps.push_back(s);
  }
  if (!g_entries.empty())
    REXLOG_INFO("{}: ride test: {} ride(s) asked, {} pad step(s) after each ride start", kL.program, g_entries.size(),
                g_pad_steps.size());
}

// Every vehicle now, for the log (number, class, distance from the player).
std::string VehicleList(uint8_t* base, const Vec& from) {
  std::string out;
  int n = 0;
  for (uint32_t i = 0; i < kEntities; ++i) {
    const uint32_t ent = g::ReadU32(base, kL.ent_table + 8 * i);
    if (!Valid(ent) || !Valid(g::ReadU32(base, ent + kL.ent_vehicle)) || Number(base, ent) != i) continue;
    if (n++ < 24)
      out += (out.empty() ? "" : ", ") + std::to_string(i) + " " + ClassName(base, ent) + " " +
             std::to_string(int(Dist(from, Origin(base, ent))));
  }
  return std::to_string(n) + (n ? " (number class distance): " + out : std::string());
}

// The occupant of a seat, as the game reads it (a live handle).
bool SeatTaken(uint8_t* base, uint32_t vehicle, int seat) {
  const uint32_t info = g::ReadU32(base, vehicle + kL.ent_vehicle);
  if (!Valid(info) || seat < 0 || seat >= kL.seats) return true;
  const uint32_t word = g::ReadU32(base, info + kL.seat_words + kSeatStride * uint32_t(seat));
  return word != 0 && Live(base, word);
}

// The seat the use would give (campaign: the class's; cod3mp: the asked one, a tank's first free).
int SeatFor(uint8_t* base, uint32_t vehicle, int wanted) {
#if defined(COD3_MP)
  const uint32_t vclass = Class(base, vehicle);
  if (Valid(vclass) && int16_t(g::ReadU16(base, vclass + kClassType)) == kTankType) {
    for (int s = 0; s < kL.seats; ++s)
      if (!SeatTaken(base, vehicle, s)) return s;
    return -1;
  }
  return wanted;
#else
  (void)wanted;
  const uint32_t vclass = Class(base, vehicle);
  return Valid(vclass) ? g::ReadS32(base, vclass + kClassSpSeat) : -1;
#endif
}

// The vehicle for an entry: its class (or any), usable (a use handler, not burning), the seat free, not another
// entry's; the nearest to the player, ties to the lowest number. why: the reason when none.
uint32_t Choose(uint8_t* base, const Entry& e, uint32_t player, std::string* why) {
  const Vec from = Origin(base, player);
  uint32_t best = 0;
  float best_d = 0;
  int matching = 0, no_handler = 0, burning = 0, seat_taken = 0, others = 0;
  for (uint32_t i = 0; i < kEntities; ++i) {
    const uint32_t ent = g::ReadU32(base, kL.ent_table + 8 * i);
    if (!Valid(ent) || Number(base, ent) != i) continue;
    const uint32_t info = g::ReadU32(base, ent + kL.ent_vehicle);
    if (!Valid(info)) continue;
    if (e.target != "nearest" && Lower(ClassName(base, ent)).find(e.target) == std::string::npos) continue;
    ++matching;
    if (g::ReadU8(base, ent + kEntUseHandler) == 0) {  // nothing to use
      ++no_handler;
      continue;
    }
    // The use handler's own hurt test: both, not the effect object alone (ridefix1).
    if (g::ReadU32(base, info + kL.burning) != 0 && g::ReadF32(base, ent + kEntHealthFrac) < kHurtBelow) {
      ++burning;
      continue;
    }
    const int seat = SeatFor(base, ent, e.seat);
    if (seat < 0 || SeatTaken(base, ent, seat)) {
      ++seat_taken;
      continue;
    }
    bool other = false;
    for (const Entry& o : g_entries)
      if (&o != &e && o.vehicle == ent &&
          (o.step == Step::kRequested || o.step == Step::kRiding || (o.stand_beside && o.player != e.player)))
        other = true;
    if (other) {
      ++others;
      continue;
    }
    const float d = Dist(from, Origin(base, ent));
    if (!best || d < best_d) {
      best = ent;
      best_d = d;
    }
  }
  if (!best && why)
    *why = matching ? std::to_string(matching) + " matching, none usable: no use handler " +
                          std::to_string(no_handler) + ", burning (effect and health < 0.2) " +
                          std::to_string(burning) + ", the seat taken " + std::to_string(seat_taken) +
                          ", another entry's " + std::to_string(others)
                    : std::string("no vehicle matching \"") + e.target + "\"";
  return best;
}

uint32_t Scratch() {
  if (!g_scratch) {
    auto* state = rex::system::kernel_state();
    if (!state || !state->memory()) return 0;
    const uint32_t p = state->memory()->SystemHeapAlloc(0x80);
    if (Valid(p)) g_scratch = p;
  }
  return g_scratch;
}

// The use point's position: the vehicle's own tag (see the header comment), else the vehicle's left side.
Vec UsePoint(PPCContext& ctx, uint8_t* base, uint32_t vehicle, int seat, uint32_t scratch, std::string* how) {
  g::Call call(ctx, base);
  int32_t tag = -1;
#if defined(COD3_MP)
  const uint32_t info = g::ReadU32(base, vehicle + kL.ent_vehicle);
  for (int pass = 0; pass < 2 && tag < 0; ++pass)
    for (int i = 0; i < kUsePoints && tag < 0; ++i) {
      const int32_t t = g::ReadS32(base, info + kInfoUsePoints + 4 * uint32_t(i));
      if (t >= 0 && (pass == 1 || kUsePointSeat[i] == seat)) {
        tag = t;
        *how = std::string("use point ") + std::to_string(i) + (pass ? " (none for the seat asked)" : "");
      }
    }
#else
  (void)seat;
  const uint32_t model = g::ReadU32(base, vehicle + kL.ent_model);
  for (const char* name : {"tag_enter_driver", "tag_enter_left"}) {
    if (!Valid(model) || tag >= 0) break;
    const uint32_t token = uint32_t(call.Invoke(kL.name_hash, {call.PushString(name)}));
    if (!token) continue;
    tag = int32_t(uint32_t(call.Invoke(kL.tag_index, {model, token})));
    if (tag >= 0) *how = name;
  }
#endif
  if (tag >= 0) {
    std::memset(base + scratch, 0, 0x40);
    call.Invoke(kL.tag_matrix, {vehicle, uint32_t(tag), scratch});
    const Vec p{g::ReadF32(base, scratch + 0x30), g::ReadF32(base, scratch + 0x34), g::ReadF32(base, scratch + 0x38)};
    if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && Dist(p, Origin(base, vehicle)) < 1000.0f)
      return p;
  }
  // No tag: 64 units to the vehicle's left at its height.
  *how = "no use-point tag: 64 units to the left";
  const float yaw = g::ReadF32(base, vehicle + kEntAngles + 4) * 3.14159265f / 180.0f;
  Vec o = Origin(base, vehicle);
  o.x += -std::sin(yaw) * 64.0f;
  o.y += std::cos(yaw) * 64.0f;
  return o;
}

// The guest side of a request (game thread, through QueueGuestTask): choose, teleport, use.
void Request(PPCContext& ctx, uint8_t* base, size_t index) {
  std::lock_guard lock(g_mutex);
  if (index >= g_entries.size()) return;
  Entry& e = g_entries[index];
  const int64_t now = NowMs();
  const uint32_t player = Player(base, e.player);
  std::string why;
  if (!SpawnedNow(base, e.player, &why)) {  // between the frame's check and now
    e.step = Step::kReady;
    e.ready_ms = now + 1000;
    return;
  }
  if (e.target == "current") {  // only the level's own ride (EachFrame's kWaitSpawn); never a use
    e.step = Step::kWaitSpawn;
    return;
  }
  const uint32_t vehicle = e.vehicle && Live(base, e.vehicle_handle) ? e.vehicle : Choose(base, e, player, &why);
  if (!vehicle) {
    if (why != e.waiting_for || !e.listed) {
      REXLOG_INFO("{}: ride test: p{} \"{}\" waits: {}; vehicles now {}", kL.program, e.player + 1, e.text, why,
                  VehicleList(base, Origin(base, player)));
      e.waiting_for = why;
      e.listed = true;
    }
    e.step = Step::kReady;
    e.ready_ms = now + 2000;
    return;
  }
  const uint32_t scratch = Scratch();
  if (!scratch) {
    e.step = Step::kReady;
    e.ready_ms = now + 2000;
    return;
  }
  e.vehicle = vehicle;
  e.vehicle_handle = g::ReadU32(base, vehicle + kL.ent_handle);
  e.vehicle_class = ClassName(base, vehicle);
  const int seat = SeatFor(base, vehicle, e.seat);
  std::string how;
  const Vec at = UsePoint(ctx, base, vehicle, seat, scratch, &how);
  const Vec v = Origin(base, vehicle);
  const float yaw = std::atan2(v.y - at.y, v.x - at.x) * 180.0f / 3.14159265f;
  // The setviewpos core (origin, view angles, link), then the game's use.
  g::WriteF32(base, scratch + 0x40, at.x);
  g::WriteF32(base, scratch + 0x44, at.y);
  g::WriteF32(base, scratch + 0x48, at.z);
  g::WriteF32(base, scratch + 0x50, 0.0f);
  g::WriteF32(base, scratch + 0x54, yaw);
  g::WriteF32(base, scratch + 0x58, 0.0f);
  {
    g::Call call(ctx, base);
    call.Invoke(kL.teleport, {player, scratch + 0x40});
    call.Invoke(kL.view_angle, {player, scratch + 0x50});
    call.Invoke(kL.link, {player});
  }
  if (e.stand_beside) {
    e.step = Step::kBeside;
    e.vehicle_place = v;
    REXLOG_INFO("{}: ride test: p{} stands beside veh {} ({}) at its {}", kL.program, e.player + 1,
                Number(base, vehicle), e.vehicle_class, how);
    return;
  }
  const uint32_t player_handle = g::ReadU32(base, player + kL.ent_handle);
  ++e.attempts;
  e.step = Step::kRequested;
  e.requested_ms = now;
  g_last_request_ms = now;
  REXLOG_INFO("{}: ride test: p{} uses veh {} ({}, {:.0f} units away before) for seat {} at its {} ({:.0f} {:.0f} "
              "{:.0f}), attempt {}", kL.program, e.player + 1, Number(base, vehicle), e.vehicle_class,
              Dist(Origin(base, player), v), seat, how, at.x, at.y, at.z, e.attempts);
  g::Call call(ctx, base);
#if defined(COD3_MP)
  // No session: the use handler would drop the seat request (ridefix1); the request's own enter instead.
  const uint32_t holder = g::ReadU32(base, kNetHolder);
  if (!Valid(holder) || g::ReadU32(base, holder) == 0) {
    REXLOG_INFO("{}: ride test: p{}: this match has no session (cod3mp_debug_map_session 0?), so the use's seat "
                "request can't be sent: the game's enter 0x{:08X} for seat {} directly", kL.program, e.player + 1,
                kEnter, seat);
    call.Invoke(kEnter, {vehicle, player, g::ReadU32(base, vehicle + kEntHealth), uint32_t(seat), 0});
    return;
  }
#endif
  call.Invoke(kL.use_export, {e.vehicle_handle, player_handle});
}

void Void(Entry& e, const std::string& why) {
  e.step = Step::kFailed;
  REXLOG_WARN("{}: ride test: ride FAILED p{} \"{}\": {} (no ride start: the run is VOID)", kL.program, e.player + 1,
              e.text, why);
}

// A player who was put beside a vehicle gets in and out by the test's own presses. Each time: where the two are, so a
// press that takes nothing can be told from a vehicle or a player that isn't there anymore.
void WatchBeside(uint8_t* base, Entry& e, uint32_t player) {
  if (!Valid(player)) return;
  const uint32_t ridden = RiddenBy(base, player);
  if (ridden == e.ridden) return;
  e.ridden = ridden;
  if (!Live(base, e.vehicle_handle)) {
    REXLOG_INFO("{}: ride test: p{} got {}; the vehicle they stood beside is gone", kL.program, e.player + 1,
                ridden ? "in" : "out");
    return;
  }
  const Vec vehicle = Origin(base, e.vehicle), at = Origin(base, player);
  REXLOG_INFO("{}: ride test: p{} got {} at ({:.0f} {:.0f} {:.0f}), {:.0f} units from veh {}, which moved {:.0f} units "
              "since they were put beside it", kL.program, e.player + 1, ridden ? "in" : "out", at.x, at.y, at.z,
              Dist(at, vehicle), Number(base, e.vehicle), Dist(vehicle, e.vehicle_place));
}

void Entries(uint8_t* base) {
  const int64_t now = NowMs();
  const int64_t wait_ms = int64_t(REXCVAR_GET(cod3_test_ride_wait_s)) * 1000;
  for (size_t i = 0; i < g_entries.size(); ++i) {
    Entry& e = g_entries[i];
    const uint32_t player = Player(base, e.player);
    switch (e.step) {
      case Step::kWaitSpawn: {
        // "current": the vehicle the level itself put the player in (the hostage intro's jeep), taken as it is: no use
        // is made, and the line says so.
        if (e.target == "current" && Plays(base, e.player) && RiddenBy(base, player)) {
          const uint32_t ridden = RiddenBy(base, player);
          e.step = Step::kRiding;
          e.vehicle = e.ridden = ridden;
          e.ridden_number = Number(base, ridden);
          e.ride_start_ms = now;
          REXLOG_INFO("{}: ride test: ride start p{} veh {} ({}, seat {}; the level's own ride, taken as it is; {:.1f} "
                      "s after the start)", kL.program, e.player + 1, e.ridden_number, ClassName(base, ridden),
                      Seat(base, player), SinceStartS(now));
          for (const PadStep& s : g_pad_steps)
            if (s.player < 0 || s.player == e.player)
              g_presses.push_back({e.player, now + int64_t(s.at_s * 1000.0), s.what, s.hold_s});
          break;
        }
        if (e.target == "current") {  // waits for the level to seat the player; never a use of ours
          if (e.waiting_for.empty()) {
            e.waiting_for = "the level to seat the player";
            REXLOG_INFO("{}: ride test: p{} \"{}\" waits for {}", kL.program, e.player + 1, e.text, e.waiting_for);
          }
          if (now - e.first_ms > wait_ms) Void(e, "the level never seated the player");
          break;
        }
        std::string why;
        const bool spawned = Plays(base, e.player) && SpawnedNow(base, e.player, &why);
        if (!spawned) {
          if (!Plays(base, e.player)) why = "not a local player in this game";
          e.spawned_ms = -1;
          if (why != e.waiting_for) {
            REXLOG_INFO("{}: ride test: p{} \"{}\" waits for its spawn: {}", kL.program, e.player + 1, e.text, why);
            e.waiting_for = why;
          }
          if (now - e.first_ms > wait_ms) Void(e, "never spawned on foot: " + why);
          break;
        }
        if (e.spawned_ms < 0) e.spawned_ms = now;
        const int64_t settle = REXCVAR_GET(cod3_test_ride_settle_ms);
        if (now - e.spawned_ms < settle) break;
        e.step = Step::kReady;
        e.ready_ms = now + int64_t(REXCVAR_GET(cod3_test_ride_after_s) * 1000.0);
        REXLOG_INFO("{}: ride test: p{} spawned (on foot {} ms); \"{}\" in {:.1f} s", kL.program, e.player + 1,
                    settle, e.text, REXCVAR_GET(cod3_test_ride_after_s));
        break;
      }
      case Step::kReady: {
        if (now - e.first_ms > wait_ms) {
          Void(e, e.waiting_for.empty() ? "timed out" : e.waiting_for);
          break;
        }
        if (now < e.ready_ms || now - g_last_request_ms < kUseGapMs) break;
        e.step = Step::kRequested;  // the task sets it again
        e.requested_ms = now;
        g_last_request_ms = now;
        cod3::Engine::Get().QueueGuestTask([i](PPCContext& ctx, uint8_t* b) { Request(ctx, b, i); });
        break;
      }
      case Step::kRequested: {
        const uint32_t ridden = RiddenBy(base, player);
        if (ridden) {
          e.step = Step::kRiding;
          e.ridden = ridden;
          e.ridden_number = Number(base, ridden);
          e.ride_start_ms = now;
          REXLOG_INFO("{}: ride test: ride start p{} veh {} ({}, seat {}{}; attempt {}, {:.1f} s after the start)",
                      kL.program, e.player + 1, e.ridden_number, ClassName(base, ridden), Seat(base, player),
                      ridden == e.vehicle ? "" : ", not the vehicle used: " + std::to_string(Number(base, e.vehicle)),
                      e.attempts, SinceStartS(now));
          for (const PadStep& s : g_pad_steps)
            if (s.player < 0 || s.player == e.player)
              g_presses.push_back({e.player, now + int64_t(s.at_s * 1000.0), s.what, s.hold_s});
          break;
        }
        if (now - e.requested_ms < kSeatWaitMs) break;
        if (e.attempts >= kAttempts) {
          Void(e, "not riding " + std::to_string(kAttempts) + " uses after (last veh " +
                      std::to_string(e.vehicle ? Number(base, e.vehicle) : 0) + " " + e.vehicle_class + ")");
        } else {
          e.step = Step::kReady;
          e.ready_ms = now;
          if (e.vehicle && !Live(base, e.vehicle_handle)) e.vehicle = 0;
        }
        break;
      }
      case Step::kRiding: {
        const uint32_t ridden = RiddenBy(base, player);
        if (ridden == e.ridden) break;
        e.step = Step::kDone;
        REXLOG_INFO("{}: ride test: ride end p{} veh {} (after {:.1f} s; {})", kL.program, e.player + 1,
                    e.ridden_number, double(now - e.ride_start_ms) / 1000.0,
                    ridden ? "now riding veh " + std::to_string(Number(base, ridden)) : std::string("on foot"));
        break;
      }
      case Step::kBeside:
        WatchBeside(base, e, player);
        break;
      case Step::kDone:
      case Step::kFailed:
        break;
    }
  }
}

void Presses() {
  if (g_presses.empty()) return;
  const int64_t now = NowMs();
  for (auto it = g_presses.begin(); it != g_presses.end();) {
    if (now < it->due_ms) {
      ++it;
      continue;
    }
    const bool ok = ScriptedInputDriver::PressNow(it->player, it->what, it->hold_s);
    REXLOG_INFO("{}: ride test: ride pad p{}: {} for {:.2f} s{}", kL.program, it->player + 1, it->what, it->hold_s,
                ok ? "" : " (NOT PRESSED: no scripted pad for this player; cod3_test_input \"pads=N\")");
    it = g_presses.erase(it);
  }
}

// --- cod3_debug_vehicle_counters --------------------------------------------------------------------------------
#if COD3_RIDE_BONES_TOTALS
cod3::ride_bones::ViewTotals g_prev_view[kLocalPlayers];
#endif
cod3::pose_blend::VehicleTotals g_prev_pose;
int64_t g_counter_next = 0;

void Counters(uint8_t* base) {
  const int32_t every_s = REXCVAR_GET(cod3_debug_vehicle_counters);
  if (every_s <= 0) {
    g_counter_next = 0;
    return;
  }
  const int64_t now = NowMs();
  if (g_counter_next == 0) {  // the first call: the baseline only
    g_counter_next = now + int64_t(every_s) * 1000;
    g_prev_pose = cod3::pose_blend::Vehicles();
#if COD3_RIDE_BONES_TOTALS
    for (int c = 0; c < kLocalPlayers && c < cod3::ride_bones::kTotalViews; ++c)
      g_prev_view[c] = cod3::ride_bones::Totals(c);
#endif
    return;
  }
  if (now < g_counter_next) return;
  g_counter_next = now + int64_t(every_s) * 1000;
  const cod3::pose_blend::VehicleTotals pt = cod3::pose_blend::Vehicles();
  const cod3::pose_blend::VehicleTotals& pp = g_prev_pose;
  const uint64_t drawn = pt.drawn - pp.drawn, blended = pt.blended - pp.blended, ridden = pt.ridden - pp.ridden,
                 old_path = pt.old_path - pp.old_path, changed = pt.changed - pp.changed,
                 verified = pt.verified - pp.verified;
  const uint64_t rest = drawn - std::min(drawn, blended + ridden + old_path + changed + verified);
  const std::string pose =
      "pose_blend (whole screen): vehicle draws " + std::to_string(drawn) + ", blended " + std::to_string(blended) +
      ", left to ride_bones (ridden) " + std::to_string(ridden) + ", old path " + std::to_string(old_path) +
      ", changed since the update " + std::to_string(changed) + ", verify only " + std::to_string(verified) +
      ", not blended (no pair, back 0, mode 0) " + std::to_string(rest);
  g_prev_pose = pt;
  for (int c = 0; c < kLocalPlayers; ++c) {
    if (!Plays(base, c)) continue;
    const uint32_t player = Player(base, c);
    const uint32_t vehicle = Valid(player) ? RiddenBy(base, player) : 0;
    std::string rb = "ride_bones: none in this program";
#if COD3_RIDE_BONES_TOTALS
    if (c < cod3::ride_bones::kTotalViews) {
      const cod3::ride_bones::ViewTotals t = cod3::ride_bones::Totals(c);
      const cod3::ride_bones::ViewTotals& p = g_prev_view[c];
      rb = "ride_bones view " + std::to_string(c) + ": vehicle " +
           (t.ent ? std::to_string(uint32_t(t.number) & 0x3FFF) : std::string("none")) + ", updates " +
           std::to_string(t.updates - p.updates) + " (pairs " + std::to_string(t.pairs - p.pairs) + ", guards " +
           std::to_string(t.guards - p.guards) + "), frames " + std::to_string(t.frames - p.frames) + ": blended " +
           std::to_string(t.blended - p.blended) + ", verify only " + std::to_string(t.verified - p.verified) +
           ", no pair " + std::to_string(t.no_pair - p.no_pair) + ", back 0 " + std::to_string(t.back0 - p.back0) +
           ", stale " + std::to_string(t.stale - p.stale) + ", shared " + std::to_string(t.shared - p.shared) +
           ", changed since the update " + std::to_string(t.changed - p.changed) + "; restored " +
           std::to_string(t.restored - p.restored) + " bones, kept " + std::to_string(t.kept - p.kept) +
           ", blends not drawn " + std::to_string(t.undrawn - p.undrawn);
      g_prev_view[c] = t;
    }
#endif
    REXLOG_INFO("{}: vehicle counters p{} ({} s): riding {}; {}; {}", kL.program, c + 1, every_s,
                vehicle ? "veh " + std::to_string(Number(base, vehicle)) + " " + ClassName(base, vehicle) + " seat " +
                              std::to_string(Seat(base, player))
                        : std::string("no"),
                rb, pose);
  }
}

}  // namespace

bool Start(int player, const std::string& target) {
  Entry e;
  e.text = "p" + std::to_string(player + 1) + ":" + target;
  if (player < 0 || player >= kLocalPlayers || !ParseTarget(target, e)) {
    REXLOG_WARN("{}: ride test: ride \"{}\" not understood", kL.program, e.text);
    return false;
  }
  e.player = player;
  e.step = Step::kReady;
  e.first_ms = e.ready_ms = NowMs();
  std::lock_guard lock(g_mutex);
  if (!g_parsed) ParseAll();
  g_entries.push_back(e);
  return true;
}

void EachFrame(uint8_t* base) {
  Counters(base);
  std::lock_guard lock(g_mutex);
  if (!g_parsed) ParseAll();
  if (g_entries.empty()) return;
  // A new level (its clock went back): players spawn again; entries done stay done (one ride each a run).
  const uint32_t level_ms = g::ReadU32(base, kL.level_time);
  if (level_ms + 1000 < g_last_level_ms)
    for (Entry& e : g_entries)
      if (e.step == Step::kWaitSpawn) e.spawned_ms = -1;
  g_last_level_ms = level_ms;
  Entries(base);
  Presses();
}

}  // namespace cod3::ride_test
