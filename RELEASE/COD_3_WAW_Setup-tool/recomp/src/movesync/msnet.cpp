// msnet - see msnet.h and docs/MOVEMENT_PROFILES.md 14. [acct2-decomp] 2026-11-29.

#include "msnet.h"

#include <cstring>

namespace movesync {
namespace net {
namespace {

void Put8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void Put16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v));
  b.push_back(static_cast<uint8_t>(v >> 8));
}
void Put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void Put64(std::vector<uint8_t>& b, uint64_t v) {
  for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
uint16_t Get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t Get64(const uint8_t* p) {
  return static_cast<uint64_t>(Get32(p)) | (static_cast<uint64_t>(Get32(p + 4)) << 32);
}
bool Newer(uint16_t a, uint16_t b) { return static_cast<int16_t>(static_cast<uint16_t>(a - b)) > 0; }
int Ahead(uint16_t a, uint16_t b) { return static_cast<int16_t>(static_cast<uint16_t>(a - b)); }

// A 256-bit window: bit `back` is the id `back` before the newest.
bool GetBit(const uint8_t* bits, int back) {
  return back >= 0 && back < 256 && ((bits[back >> 3] >> (back & 7)) & 1);
}
void SetBit(uint8_t* bits, int back) {
  if (back >= 0 && back < 256) bits[back >> 3] = static_cast<uint8_t>(bits[back >> 3] | (1u << (back & 7)));
}
void Shift(uint8_t* bits, int by) {  // the newest id moved `by` ahead: every bit moves `by` further back
  uint8_t out[32] = {};
  for (int back = 0; back + by < 256; ++back)
    if (GetBit(bits, back)) SetBit(out, back + by);
  std::memcpy(bits, out, 32);
}
void Restart(uint8_t* bits) {
  std::memset(bits, 0, 32);
  SetBit(bits, 0);
}
float Smooth(float old, float sample, float gain) { return old + (sample - old) * gain; }
}  // namespace

Node::Node(const Config& config, const GameLimits& game) : cfg_(config), game_(game), view_(game) {
  if (cfg_.mtu < kMinMtu) cfg_.mtu = kMinMtu;
  if (cfg_.resend_ms < 50) cfg_.resend_ms = 50;
  if (cfg_.heartbeat_ms < cfg_.resend_ms) cfg_.heartbeat_ms = cfg_.resend_ms;
}

// --- the session layer -----------------------------------------------------------------------------------------
void Node::StartMatch(int host_peer, uint8_t match, int32_t now_ms) {
  host_ = host_peer;
  match_ = match;
  in_match_ = true;
  now_ = now_ms;
  view_.NewMatch(host_peer);
  agree_ = Agreement();
  agree_.Joined(now_ms);
  was_failed_ = false;
  beat_any_ = false;
  summary_item_ = Item{};
  for (int s = 0; s < PeerView::kSlots; ++s) {
    own_[s].timeline.Clear();
    own_[s].moving = StockId();
    own_[s].pending = false;
    record_items_[s] = Item{};
    pos_any_[s] = false;
    spawned_ms_[s] = now_ms;
  }
  for (Peer& p : peers_) {
    p.any_summary = false;
    p.link.failed = false;
    for (Reassembly& r : p.re) r = Reassembly{};
  }
  if (host_ == cfg_.self) {
    view_.SetPolicy(policy_, cfg_.self, now_ms);
    PublishPolicy();
    for (int s = 0; s < PeerView::kSlots; ++s)
      if (assign_items_[s].used) Announce(assign_items_[s], assign_items_[s].body, assign_items_[s].version);
  } else {
    policy_item_ = Item{};
    for (Item& it : assign_items_) it = Item{};
  }
}

void Node::PeerJoined(int peer, int32_t now_ms) {
  if (peer < 0 || peer >= kMaxPeers || peer == cfg_.self) return;
  peers_[peer] = Peer{};
  peers_[peer].joined = true;
  peers_[peer].tokens = cfg_.inbound_burst;
  peers_[peer].tokens_at = now_ms;
  const uint32_t keep = ~(1u << peer);  // everything this machine announces goes to the newcomer again
  policy_item_.acked &= keep;
  summary_item_.acked &= keep;
  for (int s = 0; s < PeerView::kSlots; ++s) {
    assign_items_[s].acked &= keep;
    facts_items_[s].acked &= keep;
    record_items_[s].acked &= keep;
  }
}

void Node::PeerLeft(int peer) {
  if (peer < 0 || peer >= kMaxPeers) return;
  peers_[peer] = Peer{};
  agree_.Forget(peer);
}

void Node::SlotJoined(int slot, int owner_peer, int32_t now_ms) {
  if (slot < 0 || slot >= PeerView::kSlots) return;
  view_.SetOwner(slot, owner_peer);
  own_[slot] = Own{};
  facts_items_[slot] = Item{};
  record_items_[slot] = Item{};
  assign_items_[slot] = Item{};
  pos_any_[slot] = false;
  spawned_ms_[slot] = now_ms;
  for (Peer& p : peers_) {  // a new player in the slot: whatever was numbered for it before no longer counts
    p.any_facts[slot] = false;
    p.any_assign[slot] = false;
  }
  if (owner_peer != cfg_.self) return;
  own_[slot].used = true;
  own_[slot].facts.caps = cfg_.caps;
  own_[slot].unsent = true;  // the first facts go out (and apply here) at the next Tick
}

void Node::SlotLeft(int slot) {
  if (slot < 0 || slot >= PeerView::kSlots) return;
  view_.Leave(slot);
  own_[slot] = Own{};
  facts_items_[slot] = Item{};
  record_items_[slot] = Item{};
  assign_items_[slot] = Item{};
  pos_any_[slot] = false;
}

void Node::SetTeam(int slot, uint8_t team, int32_t now_ms) { view_.SetTeam(slot, team, now_ms); }

void Node::HostChanged(int new_host, int32_t now_ms) {
  host_ = new_host;
  view_.SetHost(new_host);  // the policy freezes: the old host's rules until StartMatch
  (void)now_ms;
  if (new_host != cfg_.self) {
    policy_item_ = Item{};
    for (Item& it : assign_items_) it = Item{};
    return;
  }
  // Passed on as it is, for anyone who joins before the match ends.
  policy_ = view_.CurrentPolicy();
  PublishPolicy();
  for (int s = 0; s < PeerView::kSlots; ++s)
    if (view_.Owner(s) >= 0 && view_.Assigned(s) != kNoProfile) PublishAssign(s, view_.Assigned(s));
}

// --- the host ------------------------------------------------------------------------------------------------
bool Node::SetPolicy(const Policy& policy, int32_t now_ms) {
  if (host_ != cfg_.self || view_.PolicyFrozen() || Validate(policy) != nullptr) return false;
  if (view_.SetPolicy(policy, cfg_.self, now_ms) != 0) return false;
  policy_ = policy;
  PublishPolicy();
  return true;
}

bool Node::SetAssignment(int slot, uint64_t id, int32_t now_ms) {
  if (host_ != cfg_.self || slot < 0 || slot >= PeerView::kSlots) return false;
  if (view_.SetAssigned(slot, id, cfg_.self, now_ms) != 0) return false;
  PublishAssign(slot, id);
  return true;
}

void Node::PublishPolicy() {
  ++policy_version_;
  std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kPolicy)};
  Put16(body, policy_version_);
  const Bytes pb = Encode(policy_);
  body.insert(body.end(), pb.begin(), pb.end());
  Announce(policy_item_, std::move(body), policy_version_);
}

void Node::PublishAssign(int slot, uint64_t id) {
  ++assign_version_;
  std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kAssign), static_cast<uint8_t>(slot)};
  Put16(body, assign_version_);
  Put64(body, id);
  Announce(assign_items_[slot], std::move(body), assign_version_);
}

// --- own players ---------------------------------------------------------------------------------------------
void Node::SetRequest(int slot, uint64_t requested, int32_t now_ms) {
  if (slot < 0 || slot >= PeerView::kSlots || !own_[slot].used) return;
  Own& o = own_[slot];
  if (o.unsent) {  // nobody has seen the first facts yet: no spacing
    o.facts.requested = requested;
    return;
  }
  if (requested == o.facts.requested) {
    o.have_waiting = false;
    return;
  }
  PlayerFacts f = o.facts;
  f.requested = requested;
  if (o.have_waiting || (now_ms - o.facts_at >= 0 && now_ms - o.facts_at < PeerView::kFactsGapMs)) {
    o.waiting = f;  // the same spacing every receiver applies, so both sides change together
    o.have_waiting = true;
    return;
  }
  o.facts = f;
  o.facts_at = now_ms;
  view_.SetFacts(slot, f, cfg_.self, now_ms);
  PublishFacts(slot);
}

void Node::LocalSpawn(int slot, int32_t now_ms, bool round_start) {
  if (slot < 0 || slot >= PeerView::kSlots || !own_[slot].used) return;
  Own& o = own_[slot];
  if (!was_failed_ && o.timeline.Known() && !round_start && view_.CurrentPolicy().timing == Timing::kAtRoundStart)
    return;  // the policy changes profiles at round starts only
  // Not before the first facts are out: the receivers couldn't check the profile yet.
  const uint64_t wanted = was_failed_ || o.unsent ? StockId() : view_.Expected(slot);
  PromoteOwn(slot, wanted, now_ms);
}

void Node::RoundStart(int32_t now_ms) {
  agree_.RoundStart();
  was_failed_ = false;
  view_.OnRoundStart(now_ms);
  for (int s = 0; s < PeerView::kSlots; ++s) {
    spawned_ms_[s] = now_ms;
    pos_any_[s] = false;
  }
}

uint64_t Node::OwnProfile(int slot) const {
  if (slot < 0 || slot >= PeerView::kSlots || !own_[slot].used) return StockId();
  return own_[slot].moving;
}

MotionLimits Node::LimitsOfId(uint64_t id) const {
  const Profile* p = Find(view_.CurrentPolicy(), id);
  return LimitsFor(p ? *p : Stock(false), game_);
}

void Node::PromoteOwn(int slot, uint64_t id, int32_t now_ms) {
  Own& o = own_[slot];
  if (!o.timeline.Promote(id, now_ms)) return;
  o.epoch_from = now_ms;
  PublishRecord(slot, false);
  if (AllowsMore(LimitsOfId(o.moving), LimitsOfId(id))) {
    o.pending = true;
    o.pending_since = now_ms;
  } else {
    o.moving = id;  // allows no more than before: nobody's check can trip over it
    o.pending = false;
  }
}

void Node::PublishFacts(int slot) {
  Own& o = own_[slot];
  ++o.facts_version;
  std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kFacts), static_cast<uint8_t>(slot)};
  Put16(body, o.facts_version);
  Put64(body, o.facts.requested);
  const Bytes cb = Encode(o.facts.caps);
  body.insert(body.end(), cb.begin(), cb.end());
  Announce(facts_items_[slot], std::move(body), o.facts_version);
}

void Node::PublishRecord(int slot, bool full) {
  const Own& o = own_[slot];
  if (!o.timeline.Known()) return;
  PlayerRecord r;
  r.slot = static_cast<uint8_t>(slot);
  r.team = view_.Team(slot);
  r.epoch = o.timeline.Epoch();
  r.requested = o.facts.requested;
  r.effective = o.timeline.Current();
  r.from_ms = o.epoch_from;
  std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kRecord), static_cast<uint8_t>(full ? 1 : 0)};
  const Bytes rb = Encode(r);
  body.insert(body.end(), rb.begin(), rb.end());
  Announce(record_items_[slot], std::move(body), r.epoch);
}

void Node::Announce(Item& item, std::vector<uint8_t> body, uint16_t version) {
  item.used = true;
  item.key = next_key_++;
  item.version = version;
  item.body = std::move(body);
  item.acked = 0;
  item.ever_sent = false;
}

// --- sending ---------------------------------------------------------------------------------------------------
void Node::Send(std::vector<Packet>* out, const std::vector<uint8_t>& body, uint16_t key) {
  const size_t room = cfg_.mtu - kHeaderBytes;
  const size_t count = (body.size() + room - 1) / room;
  if (count == 0 || count > 16) return;  // larger than 16 fragments: never made (Validate keeps policies small)
  for (size_t i = 0; i < count; ++i) {
    Packet p;
    p.bytes = {kMagic0, kMagic1, static_cast<uint8_t>(kProtocol), body[0], match_};
    Put16(p.bytes, next_id_++);
    Put16(p.bytes, key);
    Put8(p.bytes, static_cast<uint8_t>((i << 4) | (count - 1)));
    const size_t from = i * room, to = from + room < body.size() ? from + room : body.size();
    p.bytes.insert(p.bytes.end(), body.begin() + static_cast<long>(from), body.begin() + static_cast<long>(to));
    out->push_back(std::move(p));
  }
}

void Node::Ack(Kind kind, int to_peer, uint8_t slot, uint16_t version) {
  std::vector<uint8_t> e = {static_cast<uint8_t>(to_peer), static_cast<uint8_t>(kind), slot};
  Put16(e, version);
  acks_.push_back(std::move(e));
}

void Node::Heartbeat(int32_t now_ms, std::vector<Packet>* out) {
  beat_any_ = true;
  last_beat_ = now_ms;
  std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kHeartbeat)};
  Put8(body, was_failed_ ? 1 : 0);
  Put8(body, self_status_.fps_band > 3 ? 0 : self_status_.fps_band);
  Put8(body, static_cast<uint8_t>((self_status_.away ? 1 : 0) | (self_status_.loading ? 2 : 0)));
  Put8(body, 0);
  Put32(body, static_cast<uint32_t>(now_ms));
  std::vector<uint8_t> echoes;
  uint8_t n = 0;
  for (int p = 0; p < kMaxPeers; ++p) {
    const Peer& peer = peers_[p];
    if (!peer.joined || !peer.have_their_time) continue;
    const int32_t hold = now_ms - peer.their_time_at;
    if (hold < 0 || hold > 60000) continue;
    Put8(echoes, static_cast<uint8_t>(p));
    Put32(echoes, peer.their_time);
    Put16(echoes, static_cast<uint16_t>(hold));
    ++n;
  }
  Put8(body, n);
  body.insert(body.end(), echoes.begin(), echoes.end());
  Send(out, body, next_key_++);
}

void Node::Tick(int32_t now_ms, std::vector<Packet>* out) {
  now_ = now_ms;
  if (!in_match_) return;
  // Own facts: the first ones, and changes that waited for the 5 s spacing.
  for (int s = 0; s < PeerView::kSlots; ++s) {
    Own& o = own_[s];
    if (!o.used) continue;
    if (o.unsent || (o.have_waiting && now_ms - o.facts_at >= PeerView::kFactsGapMs)) {
      if (o.have_waiting) o.facts = o.waiting;
      o.unsent = false;
      o.have_waiting = false;
      o.facts_at = now_ms;
      view_.SetFacts(s, o.facts, cfg_.self, now_ms);
      PublishFacts(s);
    }
  }
  uint32_t later[PeerView::kSlots];
  if (view_.Tick(now_ms, later) > 0)
    for (int s = 0; s < PeerView::kSlots; ++s) Problems(s, later[s]);
  // Agreement: a failure moves this machine's own players stock at once, as a new epoch everyone takes.
  agree_.SetHost(host_ == cfg_.self ? -1 : host_);
  Summary summary = OwnSummary();
  int owners[PeerView::kSlots];
  for (int s = 0; s < PeerView::kSlots; ++s) owners[s] = view_.Owner(s);
  const bool ok = agree_.Check(summary, now_ms, owners, cfg_.self);
  if (!ok && !was_failed_) {
    for (int s = 0; s < PeerView::kSlots; ++s)
      if (own_[s].used && own_[s].timeline.Known()) PromoteOwn(s, StockId(), now_ms);
    summary = OwnSummary();
  }
  was_failed_ = !ok;

  uint32_t everyone = 0;
  for (int p = 0; p < kMaxPeers; ++p)
    if (peers_[p].joined) everyone |= 1u << p;
  // Own players' switch to a profile that allows more: once every peer has the record.
  for (int s = 0; s < PeerView::kSlots; ++s) {
    Own& o = own_[s];
    if (!o.used || !o.pending) continue;
    const bool all = (everyone & ~record_items_[s].acked) == 0;
    if (all || now_ms - o.pending_since >= PeerView::kApplyMs || now_ms - o.pending_since < 0) {
      o.moving = o.timeline.Current();
      o.pending = false;
    }
  }
  // Acks, several to a message, at most every kAckEveryMs (a full message at once): a tick runs 120 times a second,
  // and one ack message a tick would be more than every other message together, and more than a peer's budget.
  const size_t per = (cfg_.mtu - kHeaderBytes - 1) / 5;
  if (acks_.size() >= per || (!acks_.empty() && (now_ms - acks_at_ >= kAckEveryMs || now_ms - acks_at_ < 0))) {
    // The same ack twice in one message says nothing more.
    std::vector<std::vector<uint8_t>> unique;
    for (std::vector<uint8_t>& a : acks_) {
      bool seen = false;
      for (const std::vector<uint8_t>& u : unique) seen = seen || u == a;
      if (!seen) unique.push_back(std::move(a));
    }
    for (size_t i = 0; i < unique.size(); i += per) {
      std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kAck)};
      for (size_t k = i; k < unique.size() && k < i + per; ++k)
        body.insert(body.end(), unique[k].begin(), unique[k].end());
      Send(out, body, next_key_++);
    }
    acks_.clear();
    acks_at_ = now_ms;
  }
  for (size_t i = 0; i < need_full_.size(); ++i) {
    bool again = false;
    for (size_t k = 0; k < i; ++k) again = again || need_full_[k] == need_full_[i];
    if (again) continue;
    const std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kNeedFull),
                                       static_cast<uint8_t>(need_full_[i].first), need_full_[i].second};
    Send(out, body, next_key_++);
  }
  need_full_.clear();
  // Items: again every resend_ms while anyone lacks them, and every refresh_ms anyway.
  auto drive = [&](Item& it) {
    if (!it.used) return;
    const bool missing = (everyone & ~it.acked) != 0;
    const int32_t since = now_ms - it.sent_ms;
    if (!it.ever_sent || (missing && since >= cfg_.resend_ms) || since >= cfg_.refresh_ms || since < 0) {
      Send(out, it.body, it.key);
      it.sent_ms = now_ms;
      it.ever_sent = true;
    }
  };
  // The summary: a new version when it changed (at most every kSummaryEveryMs), resent like every item.
  if (!summary_item_.used || (summary != summary_sent_ && (now_ms - summary_at_ >= kSummaryEveryMs ||
                                                           now_ms - summary_at_ < 0))) {
    ++summary_version_;
    summary_sent_ = summary;
    summary_at_ = now_ms;
    std::vector<uint8_t> body = {static_cast<uint8_t>(Kind::kSummary)};
    Put16(body, summary_version_);
    const Bytes sb = Encode(summary);
    body.insert(body.end(), sb.begin(), sb.end());
    Announce(summary_item_, std::move(body), summary_version_);
  }
  drive(summary_item_);
  if (host_ == cfg_.self) {
    drive(policy_item_);
    for (Item& it : assign_items_) drive(it);
  }
  for (int s = 0; s < PeerView::kSlots; ++s) {
    if (!own_[s].used) continue;
    drive(facts_items_[s]);
    drive(record_items_[s]);
  }
  const int32_t since = now_ms - last_beat_;
  if (!beat_any_ || since >= cfg_.heartbeat_ms || since < 0) Heartbeat(now_ms, out);
}

// --- receiving -------------------------------------------------------------------------------------------------
bool Node::Accept(Peer& p, uint16_t id) {
  if (!p.any_id) {
    p.any_id = true;
    p.top_id = id;
    Restart(p.window);
    return true;
  }
  const int d = Ahead(id, p.top_id);
  if (d > 0) {
    Shift(p.window, d);
    p.top_id = id;
    SetBit(p.window, 0);
    return true;
  }
  const int back = -d;
  if (back >= 1024) {  // far behind: the peer restarted its numbering (a new process); a new window
    p.top_id = id;
    Restart(p.window);
    return true;
  }
  if (back >= 256 || GetBit(p.window, back)) return false;  // too old to tell, or a duplicate or replay
  SetBit(p.window, back);
  return true;
}

void Node::CountArrival(Peer& p, uint16_t id) {
  const int d = p.loss_count == 0 ? 0 : Ahead(id, p.loss_top);
  if (p.loss_count == 0 || d >= 1024 || d <= -1024) {
    p.loss_top = id;
    p.loss_count = 1;
    Restart(p.loss_bits);
  } else if (d > 0) {
    Shift(p.loss_bits, d);
    p.loss_top = id;
    SetBit(p.loss_bits, 0);
    p.loss_count = p.loss_count + d > 128 ? 128 : p.loss_count + d;
  } else if (-d < p.loss_count) {
    SetBit(p.loss_bits, -d);
  }
  if (p.loss_count >= 16) {
    int seen = 0;
    for (int b = 0; b < p.loss_count; ++b) seen += GetBit(p.loss_bits, b) ? 1 : 0;
    p.link.loss = 1.0f - static_cast<float>(seen) / static_cast<float>(p.loss_count);
  }
}

void Node::Receive(int from, const uint8_t* data, size_t size, int32_t now_ms) {
  now_ = now_ms;
  if (from < 0 || from >= kMaxPeers || from == cfg_.self || !peers_[from].joined) return;
  Peer& p = peers_[from];
  // The peer's budget: a flood costs the flooder its own messages.
  float tokens = p.tokens;
  if (now_ms - p.tokens_at > 0) tokens += static_cast<float>(now_ms - p.tokens_at) * cfg_.inbound_per_s / 1000.0f;
  p.tokens_at = now_ms;
  if (tokens > cfg_.inbound_burst) tokens = cfg_.inbound_burst;
  if (tokens < 1.0f) {
    p.tokens = tokens;
    ++p.link.flooded;
    return;
  }
  p.tokens = tokens - 1.0f;
  if (!data || size <= kHeaderBytes || data[0] != kMagic0 || data[1] != kMagic1 || data[2] != kProtocol) {
    ++p.link.malformed;
    return;
  }
  const uint16_t id = Get16(data + 5), key = Get16(data + 7);
  const uint8_t count = static_cast<uint8_t>((data[9] & 15) + 1), index = static_cast<uint8_t>(data[9] >> 4);
  const uint8_t kind = data[3];
  if (index >= count || kind == 0 || kind >= kKinds) {
    ++p.link.malformed;
    return;
  }
  // Anything numbered from them: they are there, and it counts for the loss (whatever match it belongs to). After
  // an outage (nothing for 3 s: the connection-lost icon's) the loss starts over: an outage isn't packet loss, and
  // its missing ids would keep the loss icon up for the next 128 packets.
  if (p.link.heard && now_ms - p.link.last_heard_ms >= kOutageMs) {
    p.loss_count = 0;
    p.link.loss = -1.0f;
  }
  p.link.heard = true;
  p.link.last_heard_ms = now_ms;
  ++p.link.received;
  CountArrival(p, id);
  if (!in_match_ || data[4] != match_) {
    ++p.link.other_match;
    return;
  }
  if (!Accept(p, id)) {  // every packet once: duplicates and replays end here
    ++p.link.duplicates;
    return;
  }
  agree_.Seen(from, now_ms);  // alive: its last summary still stands
  if (count == 1) {
    Dispatch(from, data + kHeaderBytes, size - kHeaderBytes, now_ms);
    return;
  }
  // Fragments: one partial message per kind; fragments of every attempt with the same key go together, a newer key
  // replaces an older partial, an older one is dropped.
  Reassembly& r = p.re[kind];
  if (r.used && now_ms - r.started_ms > 5000) r = Reassembly{};
  if (r.used && r.key != key) {
    if (!Newer(key, r.key)) return;
    r = Reassembly{};
  }
  if (!r.used) {
    r.used = true;
    r.key = key;
    r.count = count;
    r.started_ms = now_ms;
  }
  if (r.count != count) {
    ++p.link.malformed;
    r = Reassembly{};
    return;
  }
  if (r.have & (1u << index)) return;  // that part came with an earlier attempt
  r.parts[index].assign(data + kHeaderBytes, data + size);
  r.have = static_cast<uint16_t>(r.have | (1u << index));
  if (r.have != (1u << count) - 1) return;
  std::vector<uint8_t> whole;
  for (int i = 0; i < count; ++i) whole.insert(whole.end(), r.parts[i].begin(), r.parts[i].end());
  r = Reassembly{};
  if (whole.empty() || whole[0] != kind) {
    ++p.link.malformed;
    return;
  }
  Dispatch(from, whole.data(), whole.size(), now_ms);
}

void Node::Dispatch(int from, const uint8_t* b, size_t n, int32_t now_ms) {
  Peer& p = peers_[from];
  const Kind kind = static_cast<Kind>(b[0]);
  const uint8_t* d = b + 1;
  const size_t len = n - 1;
  switch (kind) {
    case Kind::kPolicy: {
      if (len < 2) break;
      if (from != host_) {  // only the host's policy: never used, never acked
        ++p.link.refused;
        return;
      }
      const uint16_t version = Get16(d);
      if (p.any_policy && !Newer(version, p.policy_version)) {
        Ack(kind, from, 0xFF, version);
        return;
      }
      Policy pol;
      if (!Decode(d + 2, len - 2, &pol)) break;
      const uint32_t got = view_.SetPolicy(pol, from, now_ms);
      if (got == problem::kNotHost) {
        ++p.link.refused;
        return;
      }
      if (got == problem::kInvalidPolicy) ++p.link.refused;  // the host's mistake: acked, never used
      p.any_policy = true;
      p.policy_version = version;
      Ack(kind, from, 0xFF, version);
      return;
    }
    case Kind::kAssign: {
      if (len != 1 + 2 + 8 || d[0] >= PeerView::kSlots) break;
      if (from != host_) {
        ++p.link.refused;
        return;
      }
      const uint8_t slot = d[0];
      const uint16_t version = Get16(d + 1);
      if (!p.any_assign[slot] || Newer(version, p.assign_version[slot])) {
        if (view_.SetAssigned(slot, Get64(d + 3), from, now_ms) == problem::kNotHost) {
          ++p.link.refused;
          return;
        }
        p.any_assign[slot] = true;
        p.assign_version[slot] = version;
      }
      Ack(kind, from, slot, version);
      return;
    }
    case Kind::kFacts: {
      if (len != 1 + 2 + 8 + 4 || d[0] >= PeerView::kSlots) break;
      const uint8_t slot = d[0];
      const uint16_t version = Get16(d + 1);
      if (view_.Owner(slot) != from) {  // not theirs (or not joined here yet): never acked, a resend heals a race
        ++p.link.refused;
        return;
      }
      if (p.any_facts[slot] && !Newer(version, p.facts_version[slot])) {
        Ack(kind, from, slot, version);
        return;
      }
      PlayerFacts f;
      f.requested = Get64(d + 3);
      if (!Decode(d + 11, 4, &f.caps)) break;
      Problems(slot, view_.SetFacts(slot, f, from, now_ms) & ~problem::kTooSoon);
      p.any_facts[slot] = true;
      p.facts_version[slot] = version;
      Ack(kind, from, slot, version);
      return;
    }
    case Kind::kRecord: {
      if (len != 1 + kRecordBytes || d[0] > 1) break;
      PlayerRecord r;
      if (!Decode(d + 1, kRecordBytes, &r) || r.slot >= PeerView::kSlots) break;
      if (view_.Owner(r.slot) != from) {
        ++p.link.refused;
        return;
      }
      const uint32_t got = d[0] ? view_.OnFullRecord(from, r, now_ms) : view_.OnRecord(from, r, now_ms);
      // Acked only once this machine checks the player against it: the owner moves with a profile that allows
      // more only after that (or PeerView::kApplyMs). A gap asks for the full record; until then no ack either.
      if (got & problem::kEpochGap) need_full_.emplace_back(from, r.slot);
      if (view_.Settled(r.slot, r.epoch, r.effective)) Ack(kind, from, r.slot, r.epoch);
      Problems(r.slot, got & ~problem::kEpochGap);
      return;
    }
    case Kind::kNeedFull: {
      if (len != 2) break;
      const uint8_t slot = d[1];
      if (d[0] != cfg_.self || slot >= PeerView::kSlots || !own_[slot].used) return;
      Item& it = record_items_[slot];
      if (it.used && it.body.size() > 1 && it.body[1] == 1) {
        it.acked &= ~(1u << from);  // already full: just again to the one who asked
      } else {
        PublishRecord(slot, true);
      }
      return;
    }
    case Kind::kSummary: {
      if (len < 2) break;
      const uint16_t version = Get16(d);
      if (!p.any_summary || Newer(version, p.summary_version)) {
        Summary summary;
        if (!Decode(d + 2, len - 2, &summary)) break;
        agree_.Report(from, summary, now_ms);
        p.any_summary = true;
        p.summary_version = version;
      }
      Ack(kind, from, 0xFF, version);
      return;
    }
    case Kind::kHeartbeat: {
      if (len < 9) break;
      const size_t echoes = d[8];
      if (len != 9 + 7 * echoes) break;
      p.link.failed = d[0] != 0;
      p.link.self.fps_band = d[1] <= 3 ? d[1] : 0;
      p.link.self.away = (d[2] & 1) != 0;
      p.link.self.loading = (d[2] & 2) != 0;
      p.link.self_known = true;
      p.link.self_at_ms = now_ms;
      const uint32_t sent = Get32(d + 4);
      for (size_t e = 0; e < echoes; ++e) {
        const uint8_t* x = d + 9 + 7 * e;
        if (x[0] != cfg_.self) continue;
        // In 32-bit wrapping arithmetic: the echoed time is the peer's word, any value at all.
        const int32_t rtt = static_cast<int32_t>(static_cast<uint32_t>(now_ms) - Get32(x + 1) - Get16(x + 5));
        if (rtt >= 0 && rtt < 10000) {
          const float ms = static_cast<float>(rtt);
          p.link.rtt_ms = p.link.rtt_ms < 0 ? ms : Smooth(p.link.rtt_ms, ms, 0.125f);
        }
      }
      // RFC 3550's interarrival jitter: the change in transit time between heartbeats, whatever their spacing.
      if (p.any_beat) {
        int64_t dev = static_cast<int64_t>(now_ms) - p.last_beat_ms -
                      static_cast<int64_t>(static_cast<int32_t>(sent - p.last_beat_sent));
        if (dev < 0) dev = -dev;
        if (dev > 2000) dev = 2000;
        p.link.jitter_ms = Smooth(p.link.jitter_ms, static_cast<float>(dev), 1.0f / 16.0f);
      }
      p.any_beat = true;
      p.last_beat_ms = now_ms;
      p.last_beat_sent = sent;
      p.their_time = sent;
      p.their_time_at = now_ms;
      p.have_their_time = true;
      return;
    }
    case Kind::kAck: {
      if (len == 0 || len % 5 != 0) break;
      for (size_t e = 0; e < len; e += 5) {
        const uint8_t* x = d + e;
        if (x[0] != cfg_.self) continue;
        const Kind k = static_cast<Kind>(x[1]);
        const uint16_t version = Get16(x + 3);
        Item* it = nullptr;
        if (k == Kind::kPolicy) {
          it = &policy_item_;
        } else if (k == Kind::kSummary) {
          it = &summary_item_;
        } else if (x[2] < PeerView::kSlots) {
          if (k == Kind::kFacts) it = &facts_items_[x[2]];
          if (k == Kind::kRecord) it = &record_items_[x[2]];
          if (k == Kind::kAssign) it = &assign_items_[x[2]];
        }
        if (it && it->used && it->version == version) it->acked |= 1u << from;
      }
      return;
    }
  }
  ++p.link.malformed;  // an unknown kind, a wrong length, or bytes that don't decode
}

// --- what the adapter reads ------------------------------------------------------------------------------------
uint32_t Node::OnPosition(int slot, const MotionSample& s) {
  if (slot < 0 || slot >= PeerView::kSlots) return 0;
  const int owner = view_.Owner(slot);
  if (owner < 0 || owner == cfg_.self || owner >= kMaxPeers) return 0;
  pos_at_[slot] = s.time_ms;
  pos_any_[slot] = true;
  // The link's measured jitter widens the bounds, but only to 500 ms: a lag switch can't buy a second of slack.
  int32_t jitter = static_cast<int32_t>(peers_[owner].link.jitter_ms * 2.0f) + 100;
  if (jitter < MotionChecker::kJitterMs) jitter = MotionChecker::kJitterMs;
  if (jitter > 500) jitter = 500;
  view_.SetJitterMs(slot, jitter);
  return view_.OnMotion(slot, s);
}

void Node::OnRemoteSpawn(int slot, int32_t now_ms) {
  if (slot < 0 || slot >= PeerView::kSlots) return;
  view_.OnSpawn(slot, now_ms);
  spawned_ms_[slot] = now_ms;
  pos_any_[slot] = false;
}

const LinkStats& Node::Link(int peer) const {
  static const LinkStats none;
  return peer >= 0 && peer < kMaxPeers ? peers_[peer].link : none;
}

Summary Node::OwnSummary() const {
  std::vector<PlayerRecord> recs;
  for (int s = 0; s < PeerView::kSlots; ++s) {
    const int owner = view_.Owner(s);
    if (owner < 0) continue;
    const Timeline* t = owner == cfg_.self ? &own_[s].timeline : view_.TimelineOf(s);
    if (!t || !t->Known()) continue;
    PlayerRecord r;
    r.slot = static_cast<uint8_t>(s);
    r.team = view_.Team(s);
    r.epoch = t->Epoch();
    r.effective = t->Current();
    recs.push_back(r);
  }
  return Summarize(view_.CurrentPolicy(), recs);
}

uint32_t Node::TakeProblems(int slot) {
  if (slot < 0 || slot >= PeerView::kSlots) return 0;
  const uint32_t b = problems_[slot];
  problems_[slot] = 0;
  return b;
}

void Node::Problems(int slot, uint32_t bits) {
  if (slot >= 0 && slot < PeerView::kSlots) problems_[slot] |= bits;
}

overhead::Signals Node::SignalsFor(int slot) const {
  overhead::Signals s;
  const int owner = view_.Owner(slot);
  if (owner < 0) return s;
  s.present = true;
  s.local = owner == cfg_.self;
  if (s.local || owner >= kMaxPeers) return s;
  const LinkStats& l = peers_[owner].link;
  s.any_update = pos_any_[slot];
  s.last_update_ms = pos_at_[slot];
  s.heard = l.heard;
  s.last_heard_ms = l.last_heard_ms;
  s.rtt_ms = l.rtt_ms;
  s.loss = l.loss;
  s.jitter_ms = l.jitter_ms;
  s.odd = ((agree_.OddPeers() >> owner) & 1) != 0;
  s.safe_movement = l.failed;
  // Old version: the player's own build is what keeps them from the profile the policy would give them.
  if (const PlayerFacts* f = view_.Facts(slot)) {
    PlayerFacts able = *f;
    able.caps.protocol = kProtocol;
    able.caps.styles = 0xFFFF;
    s.old_version = Resolve(view_.CurrentPolicy(), able) != Resolve(view_.CurrentPolicy(), *f);
  }
  s.spawned_ms = spawned_ms_[slot];
  const MotionChecker* c = view_.Checker(slot);
  s.suspicion = c ? c->Score() : 0.0f;
  s.self = l.self;
  s.self_known = l.self_known;
  s.self_at_ms = l.self_at_ms;
  return s;
}

overhead::LocalSignals Node::LocalSignalsNow() const {
  overhead::LocalSignals s;
  s.in_match = in_match_;
  s.is_host = host_ == cfg_.self;
  if (!s.is_host && host_ >= 0 && host_ < kMaxPeers) {
    s.heard_host = peers_[host_].link.heard;
    s.last_heard_host_ms = peers_[host_].link.last_heard_ms;
  }
  s.safe_movement = was_failed_;
  return s;
}

}  // namespace net
}  // namespace movesync
