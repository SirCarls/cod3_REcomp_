// movesync - every player's own movement, without desync, in every game of the project.
// [acct2-decomp] 2026-11-07, owner: "make a robust system where every player could potentially have different
// movements without desync. This will be applied to all games." The design is docs/MOVEMENT_PROFILES.md.
//
// Plain logic: no game address, no guest memory, no setting, no network call. Each game's adapter (the recomp's
// movement hooks for cod3 and cod3mp, a dedicated server, the other games' C++ ports) moves players and carries
// the bytes made here; this file decides *which* movement each player has, makes every machine agree on it, and
// checks what others send. Linux and Windows builds must decide alike, bit for bit: the test
// (dev/agents/acct2-decomp/tests/test_movesync.cpp) checks both against the same vectors (owner 2026-11-07:
// "no rust engine. it's C++").
//
// Arithmetic: f32 only, every operation written out in a fixed order, no fused multiply-add (build this file
// with -ffp-contract=off; MSVC's /fp:precise does not contract). sqrt is IEEE's correctly rounded one.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace movesync {

// The version of everything below: profiles, policies, records and the digest. Machines that announce
// another number (or nothing) are treated as stock-only (see Capabilities).
// 2 (2026-11-29): the kernel's jump rules (no jump on a 0 ms step or while rising fast, the cooldown kept in the
// kernel) and the motion checker's 120 Hz history; protocol 1 machines are treated as stock-only.
inline constexpr uint16_t kProtocol = 2;

using Bytes = std::vector<uint8_t>;

// --- bytes and text armor ------------------------------------------------------------------------------------
// FNV-1a, 64 bits (public domain; docs/SOURCES.md). Profile ids and the agreement digest.
uint64_t Fnv1a64(const uint8_t* data, size_t size, uint64_t hash = 0xcbf29ce484222325ull);
// RFC 4648 section 5 (URL-safe), no padding. Decoding is strict: only the alphabet, no padding, no
// leftover bits, at most `max_bytes` out.
std::string ToBase64Url(const Bytes& bytes);
bool FromBase64Url(std::string_view text, size_t max_bytes, Bytes* out);
std::string ToHex(const Bytes& bytes);  // lower case; logs and test vectors

// --- profiles ------------------------------------------------------------------------------------------------
// A movement profile is the complete description of how one player moves. Stock and Cod4 run the game's own
// code (and the existing CoD4 parts); the other styles run the velocity kernel below inside the game's own
// collision code. A profile is identified by its exact bytes (Encode), so two machines with the same id run
// the same numbers.
enum class Style : uint8_t {
  kStock = 0,       // the game's own movement, unchanged (console CoD3, PC CoD2 ...)
  kCod4 = 1,        // the recomp's CoD4 style (game/movement/rules.h Parts)
  kQuakeWorld = 2,  // QuakeWorld / Quake 1
  kQuake3 = 3,      // Quake III Arena
  kSource = 4,      // Source / Counter-Strike
};
inline constexpr int kStyleCount = 5;
// Bit (1 << style) in Capabilities::styles.
inline constexpr uint16_t StyleBit(Style s) { return static_cast<uint16_t>(1u << static_cast<unsigned>(s)); }

namespace flag {
inline constexpr uint16_t kSprint = 1u << 0;        // the player may sprint (the campaign's cod3_sprint)
inline constexpr uint16_t kCod4Sprint = 1u << 1;    // CoD4 parts (style kCod4 only)
inline constexpr uint16_t kCod4Speeds = 1u << 2;
inline constexpr uint16_t kCod4Jumps = 1u << 3;
inline constexpr uint16_t kAutoBhop = 1u << 4;      // jump held re-jumps on landing (kernel styles)
inline constexpr uint16_t kSnapVelocity = 1u << 5;  // round the velocity to whole units after each step (Q3)
inline constexpr uint16_t kNoFallDamage = 1u << 6;
inline constexpr uint16_t kJumpAdds = 1u << 7;      // jump adds to the vertical speed (QuakeWorld), not sets it
inline constexpr uint16_t kKnown = (1u << 8) - 1;   // any other bit set: refused
}  // namespace flag

inline constexpr uint16_t kGameJumpCooldown = 0xFFFF;  // jump_cooldown_ms: the game's own rule

struct Profile {
  Style style = Style::kStock;
  uint16_t flags = 0;
  // Kernel styles only; 0 for Stock and Cod4 (their numbers are the game's). Units per second unless noted.
  float max_speed = 0;       // the wish speed's ceiling
  float accelerate = 0;      // ground
  float air_accelerate = 0;
  float air_wish_cap = 0;    // the air wish speed's cap (QuakeWorld / Source 30); 0 = none
  float friction = 0;
  float stop_speed = 0;
  float edge_friction = 0;   // the friction's multiplier next to a drop (QuakeWorld 2); 1 = none
  float gravity = 0;
  float jump_speed = 0;
  float step_size = 0;       // the step-up height in units; 0 = the game's
  float crouch_scale = 0;    // the wish speed's scale while crouched; 0 = the game's
  float max_velocity = 0;    // horizontal speed ceiling, required for kernel styles (100-4000); the checker's bound
  uint16_t move_step_ms = 0;               // fixed movement steps; 0 = one step per user command
  uint16_t jump_cooldown_ms = kGameJumpCooldown;
};

inline constexpr size_t kProfileBytes = 56;
inline constexpr uint64_t kNoProfile = 0;

// nullptr when `p` is acceptable, else why not (a fixed string). Every number finite and in its range; Stock
// and Cod4 have all numbers 0 and only their own flags; unknown flags refused.
const char* Validate(const Profile& p);
// The canonical bytes (format 1, little-endian, -0.0 written as 0.0). Only for a valid profile.
Bytes Encode(const Profile& p);
// Strict: exactly kProfileBytes, format 1, valid, canonical (re-encoding gives the same bytes).
bool Decode(const uint8_t* data, size_t size, Profile* out);
// FNV-1a of the canonical bytes; never kNoProfile.
uint64_t IdOf(const Profile& p);

// Presets. Numbers: QuakeWorld and Quake III from their public defaults, Source from Counter-Strike's
// documented defaults (docs/MOVEMENT_PROFILES.md 3 gives each source).
Profile Stock(bool sprint);
Profile Cod4(bool sprint, bool speeds, bool jumps);
Profile QuakeWorld();
Profile Quake3();
Profile Source();
uint64_t StockId();  // IdOf(Stock(false)): the movement every game falls back to

// The settings' text form. Grammar (strict, at most 200 characters, no spaces):
//   name [ "," key "=" value ]*
//   name: stock | stock+sprint | cod4 | cod4:abcd | quakeworld | qw | quake3 | q3 | source | cs | 3 | 4abcd
//         (abcd: 0/1 digits for sprint, speeds, an unused part, jumps: the CoD4 code rules.h already sends)
//   keys (kernel styles only): maxspeed accel airaccel aircap friction stopspeed edgefriction gravity jumpspeed
//         stepsize crouchscale maxvelocity (decimal numbers, at most 12 characters), stepms jumpcooldown
//         (whole numbers; jumpcooldown "game" = the game's), autobhop snap nofalldamage jumpadds sprint (0/1)
// `why` gets a short reason on failure (never the input text).
bool ParseProfile(std::string_view text, Profile* out, std::string* why);
// The shortest text that parses back to the same profile (the preset's name plus the keys that differ).
std::string Describe(const Profile& p);

// --- what a machine can run ------------------------------------------------------------------------------------
// Announced by every console, client and server. A player is never given a profile their own machine can't
// run exactly: an original PC copy, an Xbox 360, an older build or a build without the kernel is
// {protocol 0, styles = Stock}.
struct Capabilities {
  uint16_t protocol = 0;
  uint16_t styles = StyleBit(Style::kStock);
};
Capabilities StockOnly();
// Encoded as 4 bytes (protocol, styles); Decode refuses unknown style bits.
Bytes Encode(const Capabilities& c);
bool Decode(const uint8_t* data, size_t size, Capabilities* out);

// --- the host's policy -----------------------------------------------------------------------------------------
enum class Mode : uint8_t {
  kEveryoneStock = 0,  // the game as shipped
  kEveryoneSame = 1,   // everyone moves with `fallback`
  kPlayersChoose = 2,  // each player's request, when it is in `allowed`; else `fallback`
  kPerTeam = 3,        // team[t] (0 = fallback)
  kAssigned = 4,       // the host names each player's profile (PlayerFacts::assigned)
};
enum class Timing : uint8_t {
  kAtSpawn = 0,       // a player's new profile starts at their next spawn
  kAtRoundStart = 1,  // ... at the next round start only
};
inline constexpr int kMaxTeams = 4;
inline constexpr int kMaxProfiles = 8;  // profiles one policy can name

struct Policy {
  Mode mode = Mode::kEveryoneStock;
  Timing timing = Timing::kAtSpawn;
  uint64_t fallback = kNoProfile;           // kNoProfile = stock
  uint64_t team[kMaxTeams] = {};
  std::vector<uint64_t> allowed;            // kPlayersChoose; sorted, unique
  std::vector<Profile> table;               // every profile the policy names, by value (sorted by id, unique)
};
// The policy as shipped: everyone stock.
Policy StockPolicy();
// nullptr when acceptable: every named id is in the table (or kNoProfile), sizes within limits, table valid,
// sorted and unique, allowed sorted and unique.
const char* Validate(const Policy& p);
// Puts the table and allowed lists in canonical order (call before Validate / Encode after editing).
void Canonicalize(Policy* p);
Bytes Encode(const Policy& p);
bool Decode(const uint8_t* data, size_t size, Policy* out);
// The definition of `id` in the policy's table, or nullptr. StockId() is always known.
const Profile* Find(const Policy& p, uint64_t id);

struct PlayerFacts {
  uint64_t requested = kNoProfile;  // the player's own choice (kPlayersChoose)
  uint8_t team = 0;
  uint64_t assigned = kNoProfile;   // the host's choice for this player (kAssigned)
  Capabilities caps = StockOnly();  // the player's own machine
};
// The profile this player must move with. Pure and total: every machine computes the same id from the same
// policy and facts. The result's style is always one the player's machine runs; StockId() when nothing fits.
uint64_t Resolve(const Policy& policy, const PlayerFacts& player);

// --- each player's timeline: profile changes are numbered epochs ------------------------------------------------
// A change never happens under a moving player: the owner (peer-to-peer) or the authority (client-server)
// promotes the wanted profile at a spawn or round start (Policy::timing) and numbers it. Everyone keeps the
// same short history, so a late packet or a prediction replay finds the profile that was in force.
struct EpochEntry {
  uint8_t epoch = 0;
  uint64_t id = kNoProfile;
  int32_t from_ms = 0;  // the game time the epoch began
};
class Timeline {
 public:
  static constexpr int kKeep = 8;
  // Start over from a full record (join, or a gap in the epochs).
  void Reset(uint8_t epoch, uint64_t id, int32_t from_ms);
  // The next epoch from the owner or authority. True when taken; false when stale or a duplicate (ignored) and
  // also false with *gap set when epochs were skipped (ask for a full record, then Reset). An epoch 128 or more
  // behind that started later than the newest kept one is a wrapped one far ahead: a gap, not stale.
  bool Apply(uint8_t epoch, uint64_t id, int32_t from_ms, bool* gap);
  void Clear() { count_ = 0; }  // a new map or match: the game clock starts again
  // The owner's or authority's side: at a spawn or round start, `wanted` becomes current. True (and a new
  // epoch) only when it differs.
  bool Promote(uint64_t wanted, int32_t now_ms);
  uint64_t Current() const;
  uint8_t Epoch() const;
  bool Known() const { return count_ > 0; }
  // The profile in force at `time_ms` / with `epoch`; kNoProfile when the history no longer has it.
  uint64_t At(int32_t time_ms) const;
  uint64_t ByEpoch(uint8_t epoch) const;

 private:
  EpochEntry entries_[kKeep];
  int count_ = 0;  // newest at entries_[count_ - 1]
  void Push(const EpochEntry& e);
};

// --- what machines tell each other ------------------------------------------------------------------------------
// One player's movement as its owner (peer-to-peer) or the authority (client-server) announces it.
struct PlayerRecord {
  uint8_t slot = 0;
  uint8_t team = 0;
  uint8_t epoch = 0;
  uint64_t requested = kNoProfile;
  uint64_t effective = kNoProfile;
  int32_t from_ms = 0;
};
inline constexpr size_t kRecordBytes = 23;
Bytes Encode(const PlayerRecord& r);
bool Decode(const uint8_t* data, size_t size, PlayerRecord* out);

// The digest every machine computes over the policy and every player's slot, team, epoch and effective profile
// (records in slot order; `requested` and `from_ms` are left out: they may legitimately differ in flight; of two
// records for one slot only the greatest by (epoch, effective) counts, so a stray copy can't split the digest).
// Machines compare digests; equal digests mean everyone agrees on who moves how.
// SHA-256 (FIPS 180-4): a two-faced host can't make two different policies with the same digest, as it could
// with a 64-bit hash (2^32 work). Ids stay 64-bit names inside one verified table (duplicates are refused).
using Digest32 = std::array<uint8_t, 32>;
Digest32 Sha256(const uint8_t* data, size_t size);
Digest32 Digest(const Policy& policy, std::vector<PlayerRecord> records);

// What machines compare, per player (protocol 2): one whole-state digest is almost never equal at any moment of a
// busy match (some record is always in flight somewhere), so a test on it either never settles or must forgive
// every change, and then a machine that is out of step but keeps changing escapes it. The summary is the policy's
// SHA-256 and each player's slot, team, epoch and the low 32 bits of the effective id: each player's entry changes
// only at that player's spawns, so it is equal nearly all the time and a lasting difference is a real one. (32 bits
// within one verified table of at most 8 profiles: a collision would need two of them to share them.)
struct Summary {
  struct Player {
    uint8_t slot = 0, team = 0, epoch = 0;
    uint32_t effective = 0;
    bool operator==(const Player& o) const {
      return slot == o.slot && team == o.team && epoch == o.epoch && effective == o.effective;
    }
  };
  Digest32 policy{};
  std::vector<Player> players;  // sorted by slot, one per slot
  bool operator==(const Summary& o) const { return policy == o.policy && players == o.players; }
  bool operator!=(const Summary& o) const { return !(*this == o); }
};
inline constexpr size_t kSummaryPlayerBytes = 7;
// The same rule as Digest for two records of one slot: the greatest by (epoch, effective) counts.
Summary Summarize(const Policy& policy, std::vector<PlayerRecord> records);
Bytes Encode(const Summary& s);  // policy (32), count, players (slot, team, epoch, effective u32)
bool Decode(const uint8_t* data, size_t size, Summary* out);  // strict: slots < 64 ascending, teams < kMaxTeams

// Peer-to-peer agreement. Summaries differ for a moment around every epoch change. A difference (the policy, or
// one player's entry) that lasts more than `grace_ms` is judged by who differs:
//  - this machine differs from the host: this machine moves its own players stock until the next round start
//    (Failed(); the adapter promotes StockId() for them, which every machine accepts at once);
//  - one peer differs from this machine (and the host agrees with it): that peer is the odd one (OddPeers()), the
//    match goes on, the host decides what to do about it; a single griefer can't stop everyone's profiles;
//  - two or more peers differ: nobody can tell who is right, so this machine fails too (the safe choice).
// A peer that stops reporting for `stale_ms` is forgotten (it left without a goodbye).
class Agreement {
 public:
  static constexpr int kMaxPeers = 32;
  explicit Agreement(int32_t grace_ms = 3000, int32_t stale_ms = 10000) : grace_ms_(grace_ms), stale_ms_(stale_ms) {}
  // The host's peer number; -1 when this machine is the host (or there is none).
  void SetHost(int peer) { host_ = peer; }
  // This machine joined a match (or a new map began): for 3 grace times nobody counts as differing, since
  // everyone is still catching up. A peer's own first report gets the same time.
  void Joined(int32_t now_ms) {
    joined_ms_ = now_ms;
    joined_ = true;
  }
  void Report(int peer, const Summary& summary, int32_t now_ms);  // peer 0..kMaxPeers-1
  // Anything else from the peer: it is there, its last summary still stands (not forgotten as stale).
  void Seen(int peer, int32_t now_ms) {
    if (peer >= 0 && peer < kMaxPeers && peers_[peer].known) peers_[peer].seen_ms = now_ms;
  }
  void Report(int peer, const Digest32& digest, int32_t now_ms) {  // the policy part only (tests, simple adapters)
    Summary s;
    s.policy = digest;
    Report(peer, s, now_ms);
  }
  void Forget(int peer);
  // Call every frame with this machine's own summary. False once this machine must move stock; it stays false
  // until RoundStart. With `slot_owner` (the session's owner of each of the 64 slots, -1 none) and this machine's
  // `self`, a player's entry counts against a peer only when that peer or this machine owns the player: two
  // machines that differ about a third's player say that the third's records reach them unevenly (a flood, a bad
  // link), not that either is wrong. The owner itself compares with both, so a machine that gets a player wrong is
  // still odd to that player's owner.
  bool Check(const Summary& own, int32_t now_ms, const int* slot_owner = nullptr, int self = -1);
  bool Check(const Digest32& own_digest, int32_t now_ms) {
    Summary s;
    s.policy = own_digest;
    return Check(s, now_ms);
  }
  void RoundStart();
  bool Failed() const { return failed_; }
  uint32_t OddPeers() const { return odd_; }  // bit p: peer p has differed past the grace time
  // How long the oldest current difference with any peer has lasted at the last Check (0: none): msnet sends its
  // heartbeat faster while it is over half a second, so a lost one can't make a peer look odd.
  int32_t Unsettled() const { return unsettled_; }
  // The peer's last report (logs); nullptr when none is known.
  const Summary* Reported(int peer) const {
    return peer >= 0 && peer < kMaxPeers && peers_[peer].known ? &peers_[peer].summary : nullptr;
  }
  int32_t ReportedAt(int peer) const { return peer >= 0 && peer < kMaxPeers ? peers_[peer].reported_ms : 0; }

 private:
  struct Peer {
    bool known = false;
    Summary summary;
    int32_t seen_ms = 0;
    int32_t reported_ms = 0;
    int32_t first_ms = 0;
    bool policy_differs = false;
    int32_t policy_since = 0;
    uint64_t differs = 0;      // bit s: player slot s's entry differs (or is on one side only)
    int32_t since[64] = {};
  };
  Peer peers_[kMaxPeers];
  int32_t joined_ms_ = 0;
  bool joined_ = false;
  int32_t grace_ms_;
  int32_t stale_ms_;
  int host_ = -1;
  uint32_t odd_ = 0;
  bool failed_ = false;
  int32_t unsettled_ = 0;
};

// --- checking what others send (peer-to-peer) -------------------------------------------------------------------
// Each console moves its own players, so a console could claim one profile and move another way (a cheat or a
// bug). Every console checks every remote player's updates against the bounds of their announced profile.
// The game's own stock numbers, from the adapter (cod3mp: g_speed 190, sprint x1.9167, jump 249.8, gravity 800).
struct GameLimits {
  float base_speed = 190.0f;
  float sprint_scale = 1.0f;
  float jump_speed = 0.0f;
  float gravity = 800.0f;
  // How fast a player can climb without jumping: ladders, mantles and the game's own unstick lifts. 0 = the base
  // speed (the safe default: a fly hack slower than walking pace isn't caught, a ladder never trips the check).
  float climb_speed = 0.0f;
};
struct MotionLimits {
  float max_horizontal = 0;  // units per second
  float max_rise = 0;        // upward speed, units per second
  float gravity = 0;
  float climb_speed = 0;     // sustained climbing without a jump, units per second
};
MotionLimits LimitsFor(const Profile& p, const GameLimits& game);
// The larger of each bound (gravity: the smaller). An epoch change is checked against this for a moment, since
// the updates in flight still follow the old epoch while the new one is taken.
MotionLimits Looser(const MotionLimits& a, const MotionLimits& b);
// True when `to` allows more than `from` in any way (faster, higher, a lower gravity).
bool AllowsMore(const MotionLimits& from, const MotionLimits& to);

struct MotionSample {
  int32_t time_ms = 0;  // when this machine received the update
  float origin[3] = {};
  float velocity[3] = {};
};
namespace violation {
inline constexpr uint32_t kSpeed = 1u << 0;        // the reported horizontal speed
inline constexpr uint32_t kRise = 1u << 1;         // the reported upward speed
inline constexpr uint32_t kDistance = 1u << 2;     // horizontal distance between two updates (a teleport)
inline constexpr uint32_t kClimb = 1u << 3;        // height gained between two updates
inline constexpr uint32_t kSustained = 1u << 4;    // distance over 2 s or more: a speed hack under the per-update slack
inline constexpr uint32_t kExcuseFlood = 1u << 5;  // jumps excused more often than real events allow
inline constexpr uint32_t kInvalid = 1u << 6;      // a position or velocity that isn't a finite number in the world
inline constexpr uint32_t kSustainedClimb = 1u << 7;  // height gained over 2 s or more beyond a jump and climbing
}  // namespace violation
// Tolerances cover the position updates' rounding (1 unit, a direction byte) and their arrival jitter. Nothing
// the checked player sends can turn a check off: only events this machine saw itself excuse a jump (Excuse).
// Any update rate works, from 1 a second to 120 and more: the 2 s checks use a history kept at most one sample per
// kHistoryStepMs, and a long silence is checked over its whole length (going quiet buys no teleport).
class MotionChecker {
 public:
  static constexpr float kSuspicious = 5.0f;     // score at which the adapter reports the player
  static constexpr int32_t kExcuseGapMs = 1000;  // at most one excused jump per second
  static constexpr int32_t kExcuseOpenMs = 2000; // an excuse covers the first update within this time, no later one
  static constexpr int32_t kLateExcuseMs = 300;  // an excuse this soon after a flagged update takes that flag back
  static constexpr int32_t kWindowMs = 2000;     // the sustained checks' span
  static constexpr int32_t kHistoryStepMs = 100; // the history keeps one sample per 100 ms at most
  static constexpr int32_t kClockResetMs = 5000; // time this far backwards is a new clock (a map change)
  static constexpr float kWorldExtent = 262144.0f;  // |coordinate| above this is not a place in any map
  static constexpr int kRing = 64;
  static constexpr float kSustainedSlope = 0.6f;  // the steepest average climb over 2 s or more (stairs, ramps)
  explicit MotionChecker(const MotionLimits& limits) : limits_(limits) {}
  void SetLimits(const MotionLimits& limits) {  // a new epoch: the window starts again
    limits_ = limits;
    count_ = 0;
  }
  const MotionLimits& Limits() const { return limits_; }
  // This machine saw the player spawn: the next update (within kExcuseOpenMs) may be anywhere. False (and a
  // kExcuseFlood violation on the next update) when asked more often than kExcuseGapMs.
  bool Excuse(int32_t now_ms);
  // A bounded event this machine saw (a vehicle exit, knockback it applied): the next update may be up to
  // `extra_units` further away and higher than the limits allow. Same rate rule as Excuse.
  bool ExcuseUpTo(int32_t now_ms, float extra_units);
  uint32_t Feed(const MotionSample& s);  // the violations in this update; adds to the score
  float Score() const { return score_; }
  bool Suspicious() const { return score_ >= kSuspicious; }
  void Reset();  // a new match: forget everything but the limits
  // The link's arrival jitter (the adapter's measure, or kJitterMs): every distance bound allows that much time.
  static constexpr int32_t kJitterMs = 250;
  void SetJitterMs(int32_t ms) { jitter_ms_ = ms < 0 ? 0 : ms > 1000 ? 1000 : ms; }

 private:
  bool Allow(int32_t now_ms);
  void Restart(const MotionSample& s);
  MotionLimits limits_;
  MotionSample newest_{};  // the last accepted update
  MotionSample ring_[kRing];  // the history, oldest first from head_
  int count_ = 0;          // history samples (0: nothing accepted yet)
  int head_ = 0;
  int32_t excuse_at_ = 0;
  float excuse_extra_ = -1.0f;  // -1 none, >= 0 a bounded excuse, kUnbounded a spawn
  bool flood_ = false;
  bool ever_excused_ = false;
  int32_t last_excuse_ = 0;
  float score_ = 0;
  // The last flagged update, for a late excuse: its time, the score it added, its sample.
  int32_t flagged_at_ = 0;
  float flagged_score_ = 0;
  bool flagged_ = false;
  int32_t jitter_ms_ = kJitterMs;
  uint32_t bit_seen_ = 0;
  int32_t bit_at_[8] = {};
};

// --- the authority's clock for each client (client-server games) ------------------------------------------------
// A client that runs its clock fast (a timescale speed hack) asks for more movement time than really passed. The
// authority grants each command at most the real time since the last one, plus a burst for late or bunched
// packets; the rest is refused (and counted for the log).
class CommandClock {
 public:
  static constexpr int32_t kBurstMs = 500;
  int Allow(int asked_ms, int32_t now_ms);  // the msec this command may move
  int64_t Refused() const { return refused_; }

 private:
  bool started_ = false;
  int32_t last_ = 0;
  int32_t credit_ = 0;
  int64_t refused_ = 0;
};

// --- one machine's checked view of every player (the host's view rules) ---------------------------------------
// Owner-moves games: every machine keeps one, and the host's verdicts are the ones that count ("players check in
// with the host"). Nothing a player's machine claims is taken on trust:
//  - only the session's owner of a slot may speak for it, only the host for the policy and the host's assignments;
//    the team is the game's own, read by this machine (SetTeam), never taken from a message;
//  - the profile a player moves with must be the one Resolve gives them; a record that doesn't match is held, not
//    used, and reported only when it still doesn't match kHoldMs later (facts and records may arrive out of order);
//  - the limits are those of the player's current epoch; a new epoch starts only at a spawn this machine saw (up to
//    kSpawnBeforeMs before or kSpawnGraceMs after the record), and for kSwitchMs from then on the looser of old and
//    new is allowed (updates in flight, and the owner's own switch, which waits for every machine to have the record
//    or kApplyMs); a looser epoch with no spawn in time gets the stricter of the two and is reported;
//    a stricter one is switched to without a spawn (it can't help a cheat);
//  - updates before the player's first record (a late joiner, a new map), or while that record can't be checked yet
//    (its facts or the policy still in flight), aren't judged for kHoldMs; after that they are, with the stock or
//    the stricter limits, so withholding anything buys nothing; a first look still unexplained kHoldMs after the
//    player's next spawn (a round start's, with Timing::kAtRoundStart) is reported (kWrongProfile): before it, it
//    may be an honest profile from before a policy change;
//  - a stock epoch is always taken at once: it is every machine's safe fallback (Agreement);
//  - request changes are spaced kFactsGapMs apart: a later one waits and is applied then, never dropped, so
//    every machine applies the same facts;
//  - a record that can't be checked (a late joiner's first look at a player) is taken with the stricter limits of
//    it and of what the policy gives now: a false claim gains nothing, an honest old profile isn't reported; when
//    the facts or policy that explain it arrive later, the epoch gets its own limits (records may outrun facts);
//  - after a host migration the policy stays the old host's until NewMatch (the project's rule, 2026-11-22).
// Problems found later (a held record's time running out, no spawn after a looser epoch) come from Tick.
namespace problem {
inline constexpr uint32_t kBadSlot = 1u << 0;
inline constexpr uint32_t kNotOwner = 1u << 1;         // a machine spoke for a player it doesn't own
inline constexpr uint32_t kNotHost = 1u << 2;          // a policy or assignment from a machine that isn't the host
inline constexpr uint32_t kWrongProfile = 1u << 3;     // the owner claims a profile the policy doesn't give
inline constexpr uint32_t kEpochGap = 1u << 4;         // epochs skipped: ask the owner for a full record
inline constexpr uint32_t kChangeWithoutSpawn = 1u << 5;  // a looser epoch with no spawn seen around it
inline constexpr uint32_t kTooSoon = 1u << 6;          // facts changed again within 5 s (they wait, not dropped)
inline constexpr uint32_t kInvalidPolicy = 1u << 7;
inline constexpr uint32_t kHostMigrated = 1u << 8;     // a policy from a promoted host: kept for the next match
}  // namespace problem

class PeerView {
 public:
  static constexpr int kSlots = 64;
  static constexpr int32_t kFactsGapMs = 5000;
  static constexpr int32_t kHoldMs = 3000;
  static constexpr int32_t kSpawnGraceMs = 2000;   // a spawn this soon after a looser record still counts
  static constexpr int32_t kSpawnBeforeMs = 8000;  // ... and one this long before it (resends, slow links)
  static constexpr int32_t kSwitchMs = 3000;       // an epoch change: old or new limits, whichever allows more
  static constexpr int32_t kApplyMs = 2000;        // the owner's switch to a looser epoch: all acked, or this long
  explicit PeerView(const GameLimits& game);
  // The session's host at the start of a match. A later different host is a migration (see above).
  void SetHost(int peer);
  // From the session layer (who joined with which slot), never from a movesync message. A join always starts the
  // slot afresh, even for the same peer (a leave and rejoin); Leave empties it.
  void SetOwner(int slot, int peer);
  void Leave(int slot);
  // A new match or map: the game clock starts again; every player starts stock; the host's rules apply again.
  void NewMatch(int host_peer);
  uint32_t SetPolicy(const Policy& p, int from_peer, int32_t now_ms);
  // The owner's request and its machine's capabilities (`team` and `assigned` in `f` are ignored).
  uint32_t SetFacts(int slot, const PlayerFacts& f, int from_peer, int32_t now_ms);
  void SetTeam(int slot, uint8_t team, int32_t now_ms);  // the game's own team, as this machine sees it
  uint32_t SetAssigned(int slot, uint64_t id, int from_peer, int32_t now_ms);  // the host's choice (kAssigned)
  uint32_t OnRecord(int from_peer, const PlayerRecord& r, int32_t now_ms);
  // The owner's answer to a gap: the timeline starts over from it. Nothing else changes: a record already known is
  // a refresh (0), a first look is checked like one, and a looser profile still needs a spawn, so a sender that
  // marks every record full gains nothing.
  uint32_t OnFullRecord(int from_peer, const PlayerRecord& r, int32_t now_ms);
  void OnSpawn(int slot, int32_t now_ms);  // this machine saw the player spawn
  void OnRoundStart(int32_t now_ms);
  bool Excuse(int slot, int32_t now_ms);   // another unbounded event this machine saw
  bool ExcuseUpTo(int slot, int32_t now_ms, float extra_units);
  uint32_t OnMotion(int slot, const MotionSample& s);  // violation:: flags, against the player's epoch
  void SetJitterMs(int slot, int32_t ms);  // the owner's link jitter, for the slot's motion checker
  // Deferred problems: writes each slot's new problem:: bits into out[kSlots]; returns how many slots have any.
  int Tick(int32_t now_ms, uint32_t* out);
  uint64_t Expected(int slot) const;       // the profile the policy gives this player now
  uint64_t Assigned(int slot) const { return slot >= 0 && slot < kSlots ? slots_[slot].assigned : kNoProfile; }
  uint64_t Current(int slot) const;        // the epoch this machine checks the player against (stock if none)
  const MotionChecker* Checker(int slot) const;
  const Timeline* TimelineOf(int slot) const;
  bool PolicyFrozen() const { return frozen_; }
  // This machine checks the player against `epoch` with `effective`'s limits (or looser, while switching): the
  // record is in and verified, not held, not a first look waiting for its facts, not waiting for a spawn.
  bool Settled(int slot, uint8_t epoch, uint64_t effective) const;
  const Policy& CurrentPolicy() const { return policy_; }
  uint8_t Team(int slot) const { return slot >= 0 && slot < kSlots ? slots_[slot].team : 0; }
  int Owner(int slot) const { return slot >= 0 && slot < kSlots ? slots_[slot].owner : -1; }
  const PlayerFacts* Facts(int slot) const {  // the owner's facts as applied here (team and assigned included)
    return slot >= 0 && slot < kSlots && slots_[slot].have_facts ? &facts_view_[slot] : nullptr;
  }

 private:
  struct Slot {
    int owner = -1;
    PlayerFacts facts;
    bool have_facts = false;
    int32_t facts_at = 0;
    PlayerFacts waiting;        // facts that came within kFactsGapMs: applied when the gap has passed
    bool have_waiting = false;
    uint8_t team = 0;
    uint64_t assigned = kNoProfile;
    Timeline timeline;
    MotionChecker checker{MotionLimits{}};
    uint64_t limits_id = kNoProfile;  // whose limits the checker has (kNoProfile: the stricter mix)
    int32_t last_spawn = 0;
    bool spawn_seen = false;    // since the last epoch
    bool await_spawn = false;   // a looser epoch taken without a spawn: upgrade if one comes in time
    int32_t await_until = 0;
    bool switching = false;     // between epochs: Looser(old, new) until switch_until, then switch_to
    int32_t switch_until = 0;
    MotionLimits switch_to{};
    uint64_t switch_id = kNoProfile;
    bool unknown_motion = false;  // updates came before any record: not judged for kHoldMs (records may be late)
    int32_t unknown_since = 0;
    PlayerRecord held{};        // a record that didn't match Expected
    bool have_held = false;
    bool held_full = false;     // the held record was a full one (taken with restart)
    int32_t held_until = 0;
    uint32_t later = 0;         // deferred problems for Tick
    bool unchecked = false;     // a first look that didn't match: the policy's view may still arrive (upgrade then)
    bool unchecked_spawned = false;  // ... and a spawn that should have changed it came: reported if it didn't
    int32_t unchecked_from = 0;
  };
  PlayerFacts FactsOf(const Slot& s) const;
  MotionLimits LimitsOf(uint64_t id) const;
  void UseLimits(Slot& s, const MotionLimits& m, uint64_t id);
  // `restart`: a full record after a gap: the timeline starts over from it, the limits follow the usual rules.
  void Take(int slot, const PlayerRecord& r, int32_t now_ms, uint32_t* out, bool restart = false);
  void Spawned(int slot, int32_t now_ms, bool round_start);
  void Reevaluate(int slot, int32_t now_ms);
  void BeginSwitch(Slot& s, const MotionLimits& to, uint64_t id, int32_t now_ms);
  void EndSwitch(Slot& s, int32_t now_ms);
  GameLimits game_;
  Policy policy_;
  PlayerFacts facts_view_[64];
  int host_ = -1;
  bool host_set_ = false;
  bool frozen_ = false;
  bool have_policy_ = false;  // the host's policy came (since NewMatch)
  Slot slots_[kSlots];
};

// --- the velocity kernel of the kernel styles -------------------------------------------------------------------
// One movement step's velocity change, written from the published formulas (docs/MOVEMENT_PROFILES.md 4).
// The game's own collision (step slide move) then moves the player; gravity for the move is GravityEnd.
struct KernelState {
  float velocity[3] = {};
  bool on_ground = false;
  bool jump_held = false;     // the jump button was down in the previous step
  uint16_t jump_wait_ms = 0;  // the profile's jump cooldown still to run (kernel styles keep it here)
};
struct KernelInput {
  float wish_dir[3] = {};   // unit length, horizontal (z = 0), or all 0 for no input
  float wish_speed = 0;     // the command's wish speed before the profile's ceiling
  bool jump = false;
  bool crouched = false;
  bool near_edge = false;   // the adapter's edge test (QuakeWorld's edge friction)
  uint16_t msec = 0;
};
struct KernelResult {
  bool jumped = false;
};
// Only for kQuakeWorld, kQuake3 and kSource profiles (others: nothing changes). Inputs are made safe first: a
// non-finite or non-unit direction moves nowhere and only its horizontal part counts, msec is at most kMaxStepMs,
// every velocity component stays within kHardSpeed, so no input can make the velocity NaN, infinite, or a
// teleport-sized step. Jumps (protocol 2): never on a 0 ms step (a flood of empty commands can't stack QuakeWorld's
// added jumps), never while rising faster than kRisingSpeed (Quake's own "not on the ground" rule), and the
// profile's jump cooldown is counted here, the same on every machine.
inline constexpr float kRisingSpeed = 180.0f;
inline constexpr uint16_t kMaxStepMs = 200;
inline constexpr float kHardSpeed = 8000.0f;
KernelResult StepVelocity(const Profile& p, const KernelInput& in, KernelState* state);
float GravityEnd(float velocity_z, float gravity, uint16_t msec);
// Nearest whole unit, halves to even, whatever the rounding mode (Quake III's SnapVector).
float SnapToUnit(float v);

// True when this build computes the kernel exactly as every other build does. A compiler that fuses multiplies
// and adds (clang's -ffp-contract=fast, -ffast-math, MSVC's /fp:fast) changes about 7% of the vectors' results.
// Every adapter calls this once at startup; when it is false the machine announces StockOnly(), so it is never
// given a profile it would move differently from the others (the safe failure: the game's own movement).
bool ArithmeticCheck();

}  // namespace movesync
