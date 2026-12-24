// msnet - movesync's own netcode: what machines send each other so every player's movement stays agreed.
// [acct2-decomp] 2026-11-29, owner: "it might be a good idea to start netcode work along side this." The design is
// docs/MOVEMENT_PROFILES.md 14.
//
// Transport-agnostic and game-agnostic: Tick hands out packets for "every other machine of the match" and Receive
// takes what came from a peer; the adapter carries the bytes (cod3mp: the session's port-only peer notice, as
// base64url text where it must be printable; a PC port: its own netchan or a config string). Nothing here trusts
// a peer: the session layer says who owns which slot and who hosts; everything else is checked by movesync.
//
// What it does:
//  - state, not streams: the policy and the host's assignments, each own player's facts and epoch record are
//    versioned items; every peer acks the version it holds; an item is sent again every resend_ms until every known
//    peer acked it, and refreshed every refresh_ms anyway, so a late joiner or a lost ack heals by itself;
//  - every packet carries the session's match number: nothing from an earlier map is ever applied in a later one;
//  - every packet is broadcast and numbered by its sender, so each receiver measures loss exactly; a 256-id replay
//    window drops duplicates and replays; a sender that restarted (ids far behind) starts a new window;
//  - messages larger than the transport's mtu go in up to 16 fragments; every resend of one item version carries the
//    same message key, so a receiver puts it together from the fragments of all attempts (a 10-fragment policy at
//    20 % loss needs about 3 attempts, not 9); one partial message per kind and peer, the newest key wins;
//  - the agreement summary is an item too (a new version at most every 200 ms when it changes): every peer must have
//    each change within the grace time, and a summary of several fragments sent once is lost more often than a
//    packet (one in two at 20 % loss in three fragments: the simulator found machines falsely odd that way);
//  - a heartbeat (the machine's own status) every heartbeat_ms carries send times and echoes for the round trip,
//    and the send times give the arrival jitter (RFC 3550's), which the motion checker and the overhead icons use;
//  - each peer has an inbound budget (a token bucket): a flood costs the flooder its own messages, nobody else's;
//  - the owner's side of movesync: promotes at a spawn, moves with a profile that allows more only once every peer
//    has its record, applies its own request changes with the same 5 s spacing every receiver uses, answers a gap
//    with a full record, and falls back to stock (a new epoch every machine takes at once) when its agreement with
//    the host fails.

#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "movesync.h"
#include "overhead.h"

namespace movesync {
namespace net {

inline constexpr uint8_t kMagic0 = 'M';
inline constexpr uint8_t kMagic1 = 'S';
// magic (2), protocol, kind, match, id (u16, per packet), key (u16, per message), fragment (index << 4 | count-1)
inline constexpr size_t kHeaderBytes = 10;
inline constexpr size_t kMinMtu = 56;  // the largest message (a heartbeat of 64 players, 708 bytes) in 16 fragments
inline constexpr int kMaxPeers = 32;
inline constexpr int32_t kOutageMs = 3000;  // nothing heard this long: an outage (overhead::Board::kLostMs)

enum class Kind : uint8_t {
  kPolicy = 1,     // host: version u16, the policy's bytes
  kFacts = 2,      // owner: slot, version u16, requested u64, capabilities (4)
  kRecord = 3,     // owner: full flag, PlayerRecord (23)
  kNeedFull = 4,   // anyone: owner peer, slot: "send that player's full record"
  kHeartbeat = 5,  // everyone: failed, status (3), send time u32, count, echoes (peer, time u32, hold u16)
  kAck = 6,        // everyone: entries of (sender peer, kind, slot, version u16)
  kAssign = 7,     // host: slot, version u16, id u64 (kAssigned mode)
  kSummary = 8,    // everyone: version u16, the agreement summary (movesync's Encode(Summary))
};
inline constexpr int kKinds = 9;

struct Packet {
  std::vector<uint8_t> bytes;  // to every other machine of the match
};

struct LinkStats {
  bool heard = false;
  int32_t last_heard_ms = 0;
  float rtt_ms = -1.0f;   // < 0: not measured yet
  float loss = -1.0f;     // of the last 128 numbered packets; < 0 before 16 arrived
  float jitter_ms = 0.0f; // RFC 3550 interarrival jitter of the heartbeats
  uint32_t received = 0, duplicates = 0, flooded = 0, malformed = 0, other_match = 0;
  uint32_t refused = 0;   // well-formed but not theirs to say: another owner's player, a policy while not the host
  bool failed = false;    // the peer says it moves its players stock this round
  overhead::SelfStatus self;
  bool self_known = false;
  int32_t self_at_ms = 0;
};

struct Config {
  int self = 0;                 // this machine's peer number (session layer), 0..kMaxPeers-1
  size_t mtu = 64;              // the transport's largest payload in bytes (cod3mp's notice: 64 -> 86 characters)
  // Twice a second: liveness (3 s of nothing is an outage: six lost in a row, 1 in 15,000 at 20 % loss) and
  // enough numbered packets to measure loss within seconds.
  int32_t heartbeat_ms = 500;
  int32_t resend_ms = 250;
  int32_t refresh_ms = 5000;
  // Each peer's budget. A peer's own traffic stays well under it: at most about 140 messages a second with 64
  // players and 32 machines (heartbeats in 16 fragments, a policy's resends, its items and acks).
  float inbound_per_s = 250.0f;
  float inbound_burst = 500.0f;
  Capabilities caps = StockOnly();  // this build's; ArithmeticCheck() false -> StockOnly()
};

class Node {
 public:
  Node(const Config& config, const GameLimits& game);

  // --- the session layer (never from a message) ---
  // A match or a new map: clocks and epochs start again. `match` is the session's own number for it, the same on
  // every machine (cod3mp: the id the host sends with each map); packets of any other number are dropped.
  void StartMatch(int host_peer, uint8_t match, int32_t now_ms);
  void PeerJoined(int peer, int32_t now_ms);
  void PeerLeft(int peer);
  void SlotJoined(int slot, int owner_peer, int32_t now_ms);
  void SlotLeft(int slot);
  void SetTeam(int slot, uint8_t team, int32_t now_ms);  // the game's own team, this machine's view
  void HostChanged(int new_host, int32_t now_ms);        // a migration: the policy stays until StartMatch

  // --- this machine as the host ---
  bool SetPolicy(const Policy& policy, int32_t now_ms);  // false when this machine isn't the host, or invalid
  bool SetAssignment(int slot, uint64_t id, int32_t now_ms);  // kAssigned mode's choice for one player

  // --- this machine's own players ---
  void SetRequest(int slot, uint64_t requested, int32_t now_ms);
  // Promotes the profile the policy gives at this spawn (with Timing::kAtRoundStart only at a round start's spawn,
  // or a player's first).
  void LocalSpawn(int slot, int32_t now_ms, bool round_start = false);
  void RoundStart(int32_t now_ms);            // also a remote round start: every player respawns
  void SetSelfStatus(const overhead::SelfStatus& status) { self_status_ = status; }
  // What this machine moves its player with now: the current epoch, except that one allowing more than the last
  // waits until every peer acked its record (or PeerView::kApplyMs), so nobody checks it against the old limits.
  uint64_t OwnProfile(int slot) const;

  // --- every machine ---
  void Receive(int from_peer, const uint8_t* data, size_t size, int32_t now_ms);
  void Tick(int32_t now_ms, std::vector<Packet>* out);
  // A remote player's position update (the game's own message, not msnet's): the motion checker, with the link's
  // jitter; the time the overhead icons use. Returns violation:: flags.
  uint32_t OnPosition(int slot, const MotionSample& s);
  void OnRemoteSpawn(int slot, int32_t now_ms);  // this machine saw a remote player spawn

  // --- what the adapter reads ---
  const LinkStats& Link(int peer) const;
  const PeerView& View() const { return view_; }
  const Agreement& Agree() const { return agree_; }
  Summary OwnSummary() const;
  uint32_t TakeProblems(int slot);  // problem:: bits found since the last call (messages and Tick)
  bool IsHost() const { return host_ == cfg_.self; }
  bool Failed() const { return was_failed_; }
  int Host() const { return host_; }
  // One player's overhead signals, filled from everything above (the adapter adds alive and the update interval).
  overhead::Signals SignalsFor(int slot) const;
  // This machine's own corner icon's signals.
  overhead::LocalSignals LocalSignalsNow() const;

 private:
  struct Item {  // one versioned thing this machine announces
    bool used = false;
    uint16_t version = 0;
    std::vector<uint8_t> body;  // kind and payload (before the header)
    uint32_t acked = 0;         // bit p: peer p acked this version
    int32_t sent_ms = 0;
    bool ever_sent = false;
    uint16_t key = 0;           // the message key every resend of this version carries
  };
  struct Reassembly {  // one per kind and peer
    bool used = false;
    uint16_t key = 0;
    uint8_t count = 0;
    uint16_t have = 0;
    std::vector<uint8_t> parts[16];
    int32_t started_ms = 0;
  };
  struct Peer {
    bool joined = false;
    LinkStats link;
    uint16_t top_id = 0;
    bool any_id = false;
    uint8_t window[32] = {};      // replay bits: bit b is id top_id - b
    uint16_t loss_top = 0;
    uint8_t loss_bits[32] = {};   // arrival bits by id, for the loss over the last 128
    int loss_count = 0;           // ids the loss window spans (at most 128)
    float tokens = 0.0f;
    int32_t tokens_at = 0;
    uint32_t their_time = 0;      // their last heartbeat's send time, for the echo
    int32_t their_time_at = 0;
    bool have_their_time = false;
    int32_t last_beat_ms = 0;     // when their last heartbeat arrived, and its send time (jitter)
    uint32_t last_beat_sent = 0;
    bool any_beat = false;
    uint16_t summary_version = 0;
    bool any_summary = false;
    Reassembly re[kKinds];        // by kind
    uint16_t policy_version = 0;
    bool any_policy = false;
    uint16_t facts_version[PeerView::kSlots] = {};
    bool any_facts[PeerView::kSlots] = {};
    uint16_t assign_version[PeerView::kSlots] = {};
    bool any_assign[PeerView::kSlots] = {};
  };
  struct Own {  // one of this machine's players
    bool used = false;
    PlayerFacts facts;         // requested + caps, as applied (spaced like every receiver)
    PlayerFacts waiting;
    bool have_waiting = false;
    int32_t facts_at = 0;
    bool unsent = false;       // the first facts haven't gone out yet (they may still change freely)
    uint16_t facts_version = 0;
    Timeline timeline;
    int32_t epoch_from = 0;    // when the current epoch began (this machine's clock)
    // What the player moves with. A change that allows more waits until every peer has the record (or
    // PeerView::kApplyMs): until then the others still check against the old epoch.
    uint64_t moving = StockId();
    bool pending = false;
    int32_t pending_since = 0;
  };

  void Send(std::vector<Packet>* out, const std::vector<uint8_t>& body, uint16_t key);
  void Dispatch(int from, const uint8_t* body, size_t size, int32_t now_ms);
  bool Accept(Peer& p, uint16_t id);
  void CountArrival(Peer& p, uint16_t id);
  void Ack(Kind kind, int to_peer, uint8_t slot, uint16_t version);
  void Announce(Item& item, std::vector<uint8_t> body, uint16_t version);
  void PublishPolicy();
  void PublishAssign(int slot, uint64_t id);
  void PublishFacts(int slot);
  void PublishRecord(int slot, bool full);
  void PromoteOwn(int slot, uint64_t id, int32_t now_ms);
  void Problems(int slot, uint32_t bits);
  MotionLimits LimitsOfId(uint64_t id) const;
  void Heartbeat(int32_t now_ms, std::vector<Packet>* out);

  Config cfg_;
  GameLimits game_;
  PeerView view_;
  Agreement agree_;
  int host_ = -1;
  uint8_t match_ = 0;
  bool in_match_ = false;
  Policy policy_ = StockPolicy();  // this machine's own (when it hosts)
  uint16_t policy_version_ = 0;
  uint16_t next_id_ = 0;
  uint16_t next_key_ = 0;
  Peer peers_[kMaxPeers];
  Own own_[PeerView::kSlots];
  Item policy_item_;
  Item assign_items_[PeerView::kSlots];
  uint16_t assign_version_ = 0;
  Item facts_items_[PeerView::kSlots];
  Item record_items_[PeerView::kSlots];
  std::vector<std::vector<uint8_t>> acks_;          // queued, sent every kAckEveryMs
  int32_t acks_at_ = 0;
  static constexpr int32_t kAckEveryMs = 50;
  std::vector<std::pair<int, uint8_t>> need_full_;  // (owner, slot) to ask for
  uint32_t problems_[PeerView::kSlots] = {};
  bool was_failed_ = false;
  int32_t last_beat_ = 0;
  bool beat_any_ = false;
  Item summary_item_;
  Summary summary_sent_;  // the summary in summary_item_
  uint16_t summary_version_ = 0;
  int32_t summary_at_ = 0;
  static constexpr int32_t kSummaryEveryMs = 200;  // a new summary version at most this often
  int32_t now_ = 0;
  overhead::SelfStatus self_status_;
  int32_t pos_at_[PeerView::kSlots] = {};
  bool pos_any_[PeerView::kSlots] = {};
  int32_t spawned_ms_[PeerView::kSlots] = {};
};

}  // namespace net
}  // namespace movesync
