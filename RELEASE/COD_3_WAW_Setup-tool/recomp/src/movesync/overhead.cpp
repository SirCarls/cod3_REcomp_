// overhead - see overhead.h and docs/MOVEMENT_PROFILES.md 13. [acct2-decomp] 2026-11-29.

#include "overhead.h"

namespace movesync {
namespace overhead {

const char* Name(Icon icon) {
  switch (icon) {
    case Icon::kNone: return "none";
    case Icon::kConnectionLost: return "connection_lost";
    case Icon::kLagging: return "lagging";
    case Icon::kOutOfSync: return "out_of_sync";
    case Icon::kPacketLoss: return "packet_loss";
    case Icon::kHighPing: return "high_ping";
    case Icon::kLoading: return "loading";
    case Icon::kAway: return "away";
    case Icon::kLowFrameRate: return "low_frame_rate";
    case Icon::kSafeMovement: return "safe_movement";
    case Icon::kOldVersion: return "old_version";
    case Icon::kSuspicious: return "suspicious";
    case Icon::kCount: break;
  }
  return "?";
}

namespace {
constexpr int kN = static_cast<int>(Icon::kCount);
int I(Icon i) { return static_cast<int>(i); }
bool Network(Icon i) {
  return i == Icon::kConnectionLost || i == Icon::kLagging || i == Icon::kOutOfSync || i == Icon::kPacketLoss ||
         i == Icon::kHighPing;
}
}  // namespace

void Board::Set(State& st, Icon icon, bool on, int32_t now_ms) {
  if (st.on[I(icon)] != on) {
    st.on[I(icon)] = on;
    st.since[I(icon)] = now_ms;
  }
}

void Board::Update(int slot, const Signals& s, int32_t now) {
  if (slot < 0 || slot >= kSlots) return;
  State& st = slots_[slot];
  if (!s.present || s.local) {  // nobody there, or one of this machine's own players: no overhead icon
    st = State{};
    return;
  }
  st.present = true;
  st.alive = s.alive;
  const int32_t heard_gap = s.heard ? now - s.last_heard_ms : 0;
  const int32_t since_spawn = now - s.spawned_ms;
  // A living player with no update yet counts from the spawn this machine saw.
  const int32_t update_gap = !s.alive ? 0 : s.any_update ? now - s.last_update_ms : since_spawn > 0 ? since_spawn : 0;

  // Connection lost: nothing heard, or a living player's updates stopped, for kLostMs. Off once both are fresh.
  const bool lost = (s.heard && heard_gap >= kLostMs) || update_gap >= kLostMs;
  if (lost) Set(st, Icon::kConnectionLost, true, now);
  else if (heard_gap < 1000 && update_gap < 1000) Set(st, Icon::kConnectionLost, false, now);

  // Lagging: a gap of 4 intervals (at least 400 ms), or a jittery link. Off after kLagClearMs clean.
  const int32_t interval = s.update_interval_ms > 0 ? s.update_interval_ms : 250;
  const int32_t lag_gap = 4 * interval > kLagGapMinMs ? 4 * interval : kLagGapMinMs;
  const bool lag = (update_gap >= lag_gap && update_gap < kLostMs) || s.jitter_ms >= kLagJitterOn;
  if (lag) {
    Set(st, Icon::kLagging, true, now);
    st.lag_clean = false;
  } else if (update_gap < 2 * interval + 50 && s.jitter_ms < kLagJitterOff) {
    if (!st.lag_clean) {
      st.lag_clean = true;
      st.lag_clear_from = now;
    } else if (now - st.lag_clear_from >= kLagClearMs) {
      Set(st, Icon::kLagging, false, now);
    }
  } else {
    st.lag_clean = false;
  }

  Set(st, Icon::kOutOfSync, s.odd, now);
  if (s.loss >= kLossOn) Set(st, Icon::kPacketLoss, true, now);
  else if (s.loss < kLossOff) Set(st, Icon::kPacketLoss, false, now);  // unknown (< 0) counts as clean
  if (s.rtt_ms >= kPingOn) Set(st, Icon::kHighPing, true, now);
  else if (s.rtt_ms < kPingOff) Set(st, Icon::kHighPing, false, now);

  // The player's own report: fresh ones only, at most one change per kSelfSpacingMs.
  SelfStatus want;
  if (s.self_known && now - s.self_at_ms >= 0 && now - s.self_at_ms <= kSelfStaleMs) want = s.self;
  const bool differs = want.fps_band != st.self_used.fps_band || want.away != st.self_used.away ||
                       want.loading != st.self_used.loading;
  if (differs && (!st.self_any || now - st.self_used_at >= kSelfSpacingMs)) {
    st.self_used = want;
    st.self_used_at = now;
    st.self_any = true;
  }
  Set(st, Icon::kLoading, st.self_used.loading, now);
  Set(st, Icon::kAway, st.self_used.away, now);
  if (st.self_used.fps_band == 1) {
    if (!st.low_fps_pending) {
      st.low_fps_pending = true;
      st.low_fps_from = now;
    } else if (now - st.low_fps_from >= kLowFpsHoldMs) {
      Set(st, Icon::kLowFrameRate, true, now);
    }
  } else {
    st.low_fps_pending = false;
    Set(st, Icon::kLowFrameRate, false, now);
  }

  Set(st, Icon::kSafeMovement, s.safe_movement, now);
  Set(st, Icon::kOldVersion, s.old_version && since_spawn >= 0 && since_spawn < kOldVersionShowMs, now);
  if (s.suspicion >= kSuspicionMark) st.suspicious = true;
  else if (s.suspicion < kSuspicionMark * 0.6f) st.suspicious = false;
  Set(st, Icon::kSuspicious, st.suspicious, now);

  // The top icon (kSuspicious is never a player-visible top: Show adds it for a host's view). A higher one replaces
  // the shown one at once; a cleared one stays until it has been on kMinOnMs.
  Icon best = Icon::kNone;
  for (int k = 1; k < kN; ++k) {
    if (static_cast<Icon>(k) == Icon::kSuspicious) continue;
    if (st.on[k]) {
      best = static_cast<Icon>(k);
      break;
    }
  }
  if (best == st.top) return;
  const bool upgrade = best != Icon::kNone && (st.top == Icon::kNone || I(best) < I(st.top));
  const bool top_gone = st.top == Icon::kNone || !st.on[I(st.top)];
  if (upgrade || (top_gone && now - st.top_since >= kMinOnMs)) {
    if (st.top != Icon::kNone) {
      st.fading = st.top;
      st.fade_from = now;
    }
    st.top = best;
    st.top_since = now;
  }
}

Icon Board::Current(int slot) const {
  return slot >= 0 && slot < kSlots ? slots_[slot].top : Icon::kNone;
}

bool Board::Active(int slot, Icon icon) const {
  return slot >= 0 && slot < kSlots && icon != Icon::kNone && icon != Icon::kCount && slots_[slot].on[I(icon)];
}

Shown Board::Show(int slot, const Viewer& v, int32_t now) const {
  Shown out;
  if (slot < 0 || slot >= kSlots) return out;
  const State& st = slots_[slot];
  if (!st.present || !st.alive || v.mode == 0) return out;
  if (v.mode == 1 && !v.same_team) return out;
  // Never through walls for an enemy: an icon would give away where they are.
  if (v.same_team) {
    if (!v.line_of_sight && !v.teammates_through_walls) return out;
  } else if (!v.line_of_sight || v.distance > kEnemyMaxDistance) {
    return out;
  }
  Icon icon = st.top;
  int32_t since = st.top_since;
  if (icon == Icon::kNone && v.host_view && v.show_suspicion && st.suspicious) {
    bool network = false;
    for (int k = 1; k < kN; ++k) network = network || (st.on[k] && Network(static_cast<Icon>(k)));
    if (!network) {  // lag explains odd movement: suspicion only on a clean link
      icon = Icon::kSuspicious;
      since = st.since[I(Icon::kSuspicious)];
    }
  }
  if (icon != Icon::kNone) {
    const int32_t t = now - since;
    out.icon = icon;
    out.alpha = t >= kFadeInMs ? 1.0f : t <= 0 ? 0.0f : static_cast<float>(t) / static_cast<float>(kFadeInMs);
  } else if (st.fading != Icon::kNone && now - st.fade_from >= 0 && now - st.fade_from < kFadeOutMs) {
    out.icon = st.fading;
    out.alpha = 1.0f - static_cast<float>(now - st.fade_from) / static_cast<float>(kFadeOutMs);
  } else {
    return out;
  }
  const float d = v.distance > 1.0f ? v.distance : 1.0f;
  float scale = 600.0f / d;
  out.scale = scale > 1.0f ? 1.0f : scale < 0.5f ? 0.5f : scale;
  out.pulse = out.icon == Icon::kConnectionLost || out.icon == Icon::kLagging;
  return out;
}

LocalIcon Board::Local(const LocalSignals& s, int32_t now) {
  if (!s.in_match) return LocalIcon::kNone;
  if (!s.is_host && s.heard_host && now - s.last_heard_host_ms >= 1500) return LocalIcon::kConnectionInterrupted;
  if (s.safe_movement) return LocalIcon::kSafeMovement;
  return LocalIcon::kNone;
}

}  // namespace overhead
}  // namespace movesync
