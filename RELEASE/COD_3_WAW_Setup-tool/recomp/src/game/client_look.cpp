// cod3 - the client game's looks between the updates of a long frame (client_look.h). Both programs.
//
// The steps are the game's own, in its order: Com_Frame reads the packets (Com_EventLoop), then CL_Frame makes the
// player's usercmd and draws, and CG_DrawActiveFrame moves the client's clock, handles the new snapshot
// (CG_ProcessSnapshots) and predicts the player (CG_PredictPlayerState) before it builds the picture. A look is all of
// that but the picture.

#include "game/client_look.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/game_time.h"
#include "game/program.h"

REXCVAR_DEFINE_BOOL(cod3_client_look, true, "cod3/Game",
                    "In a frame longer than 100 ms, handle the game's sounds, effects and messages between its updates "
                    "too, so none are lost. Off: only at the frame's end, where some are gone already")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_client_look, false, "cod3/Debug",
                    "Log every 5 seconds the longest game time between two looks of the client game, and the effects "
                    "and sounds that were gone before it looked")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__CG_PredictPlayerState);
REX_EXTERN(__imp__G_FreeEntity);

namespace {
namespace g = cod3::guest;

// The game's functions a look calls.
constexpr uint32_t kComEventLoop = COD3_ADDR(0x82535E80, 0x825570F8);
constexpr uint32_t kProcessSnapshots = COD3_ADDR(0x8244F080, 0x8246C5F0);
constexpr uint32_t kPredictPlayerState = COD3_ADDR(0x8244AAE0, 0x82465000);

// Whether the program is in a game, and each local player (0-3, a split screen's) in it.
constexpr uint32_t kProgramState = COD3_ADDR(0x829C3F08, 0x82C2DAC8);
constexpr uint32_t kPlayerState = COD3_ADDR(0x82A98D88, 0x82C7A328);
constexpr uint32_t kPlayerStateSize = COD3_ADDR(0xBC, 0xC88);
constexpr uint32_t kInGame = 2;
constexpr uint32_t kPlayers = 4;

constexpr uint32_t kServerTime = COD3_ADDR(0x829C3A30, 0x82B3FE30);      // at the end of the last update
constexpr uint32_t kClientTime = COD3_ADDR(0x82A95244, 0x82BA13E8);      // the client game's clock, one for all players
constexpr uint32_t kClientOldTime = COD3_ADDR(0x82A95248, 0x82BA13EC);   // where its frame began
constexpr uint32_t kClientFrameTime = COD3_ADDR(0x82A95240, 0x82BA13E4);  // how long its frame is
constexpr uint32_t kNoPrediction = COD3_ADDR(0x82A0F8EC, 0x82BA0C9C);    // CG_DrawActiveFrame predicts only when 0

// Each player's client game.
constexpr uint32_t kClientGame = COD3_ADDR(0x82A98D90, 0x82C7D490);
constexpr uint32_t kClientGameSize = COD3_ADDR(0x16D0, 0x18E0);
constexpr uint32_t kFrameCount = 0x0;
constexpr uint32_t kMessagesDone = 0xC;  // the number of the last server message it carried out
constexpr uint32_t kSnapshot = 0x20;     // 0 until a level's first one

// The player the client code works for, and in multiplayer its controls, which Com_Frame copies in and out for it.
constexpr uint32_t kCurrentPlayer = COD3_ADDR(0x82A2A1C8, 0x82BCBE9C);
#if defined(COD3_MP)
constexpr uint32_t kCurrentControls = 0x82B53E20;
constexpr uint32_t kPlayerControls = 0x82B3FFD0;
#else  // the campaign has one player and copies nothing
constexpr uint32_t kCurrentControls = 0;
constexpr uint32_t kPlayerControls = 0;
#endif
constexpr uint32_t kControlsSize = 0x2B8;

// An entity made for one event: its type byte is the event's number after the ordinary types.
constexpr uint8_t kFirstEventType = 0x13;
constexpr uint32_t kEventSeen = COD3_ADDR(0x3F4, 0x3E4);  // set when the client game has shown it

uint32_t ClientGameOf(uint32_t player) { return kClientGame + player * kClientGameSize; }
bool InGame(uint8_t* base) { return g::ReadU32(base, kProgramState) == kInGame; }

// While it lives, the client code works for one local player.
class PlayerTurn {
 public:
  PlayerTurn(uint8_t* base, uint32_t player) : base_(base), player_(player), before_(g::ReadU32(base, kCurrentPlayer)) {
    g::WriteU32(base_, kCurrentPlayer, player_);
    if (cod3::kMultiplayer) CopyControls(kCurrentControls, OwnControls());
  }
  ~PlayerTurn() {
    if (cod3::kMultiplayer) CopyControls(OwnControls(), kCurrentControls);
    g::WriteU32(base_, kCurrentPlayer, before_);
  }
  PlayerTurn(const PlayerTurn&) = delete;
  PlayerTurn& operator=(const PlayerTurn&) = delete;

 private:
  uint32_t OwnControls() const { return kPlayerControls + player_ * kControlsSize; }
  void CopyControls(uint32_t to, uint32_t from) const {
    std::memcpy(g::Ptr(base_, to), g::Ptr(base_, from), kControlsSize);
  }

  uint8_t* const base_;
  const uint32_t player_, before_;
};

// Sets a flag while it lives, also when a game error leaves the game's code early.
class FlagWhile {
 public:
  explicit FlagWhile(bool& flag) : flag_(flag) { flag_ = true; }
  ~FlagWhile() { flag_ = false; }
  FlagWhile(const FlagWhile&) = delete;
  FlagWhile& operator=(const FlagWhile&) = delete;

 private:
  bool& flag_;
};

// The client game's frame, from `start_ms` on its clock to now. A clock that went back (a new level) makes it 0 long, as
// CG_DrawActiveFrame does.
void SetClientFrame(uint8_t* base, int32_t start_ms) {
  const int32_t now_ms = g::ReadS32(base, kClientTime);
  start_ms = std::min(start_ms, now_ms);
  g::WriteU32(base, kClientOldTime, uint32_t(start_ms));
  g::WriteU32(base, kClientFrameTime, uint32_t(now_ms - start_ms));
}

// How well the client game keeps up with the game (cod3_debug_client_look).
class KeepUpReport {
 public:
  void Looked(uint8_t* base, bool for_a_picture) {
    if (!REXCVAR_GET(cod3_debug_client_look)) return;
    const uint32_t player = g::ReadU32(base, kCurrentPlayer);
    if (player >= kPlayers) return;
    LastLook& last = last_[player];
    const int32_t now_ms = g::ReadS32(base, kClientTime);
    const int32_t messages_done = g::ReadS32(base, ClientGameOf(player) + kMessagesDone);
    const int32_t gap_ms = now_ms - last.time_ms;
    if (last.known && gap_ms >= 0 && gap_ms < kNewLevelMs) {  // otherwise a new level began
      longest_gap_ms_ = std::max(longest_gap_ms_, gap_ms);
      most_messages_ = std::max(most_messages_, messages_done - last.messages_done);
    }
    last = {true, now_ms, messages_done};
    ++(for_a_picture ? pictures_ : looks_);
    PrintWhenDue();
  }

  void EventEntityFreed(bool seen) {
    ++event_entities_;
    if (!seen) ++unseen_;
  }

 private:
  static constexpr int32_t kNewLevelMs = 10'000;
  struct LastLook {
    bool known = false;
    int32_t time_ms = 0, messages_done = 0;
  };

  void PrintWhenDue() {
    const int64_t now_ns = cod3::GameTime().NowNanoseconds();
    if (now_ns < next_report_ns_) return;
    next_report_ns_ = now_ns + 5'000 * timing::kNanosecondsPerMs;
    REXLOG_INFO("cod3: client look: {} pictures, {} looks between updates; at most {} ms of game and {} server messages "
                "from one look to the next; {} effects and sounds came and went, {} of them never looked at",
                pictures_, looks_, longest_gap_ms_, most_messages_, event_entities_, unseen_);
    pictures_ = looks_ = 0;
    longest_gap_ms_ = most_messages_ = 0;
  }

  LastLook last_[kPlayers];
  int64_t next_report_ns_ = 0;
  int pictures_ = 0, looks_ = 0;                          // since the last line, as the longest gap
  int32_t longest_gap_ms_ = 0, most_messages_ = 0;
  int64_t event_entities_ = 0, unseen_ = 0;               // since the program started
};
KeepUpReport g_report;

}  // namespace

namespace cod3 {

ClientLook& ClientLook::Get() {
  static ClientLook look;
  return look;
}

void ClientLook::BeginFrame() {
  since_look_ms_ = 0;  // the last picture looked at the last update
  planned_ = taking_ = looked_ = false;
}

bool ClientLook::PlanAfter(int update_ms, int next_update_ms) {
  since_look_ms_ += update_ms;
  planned_ = REXCVAR_GET(cod3_client_look) && since_look_ms_ + next_update_ms > kLongestGapMs;
  if (planned_) since_look_ms_ = 0;
  return planned_;
}

void ClientLook::ReceiveSnapshot(PPCContext& ctx, uint8_t* base) {
  if (!InGame(base)) return;
  g::Call call(ctx, base);
  call.Invoke(kComEventLoop);
}

void ClientLook::Take(PPCContext& ctx, uint8_t* base, bool player_moved) {
  planned_ = false;
  if (!InGame(base)) return;
  const FlagWhile taking(taking_);
  bool clock_moved = false;
  for (uint32_t player = 0; player < kPlayers; ++player) {
    if (g::ReadU32(base, kPlayerState + player * kPlayerStateSize) != kInGame) continue;
    const uint32_t client_game = ClientGameOf(player);
    if (g::ReadU32(base, client_game + kSnapshot) == 0) continue;  // a level's first snapshot is for its first picture
    if (!clock_moved) MoveClientClock(base);
    clock_moved = true;
    const PlayerTurn turn(base, player);
    g::Call call(ctx, base);
    call.Invoke(kProcessSnapshots);
    g_report.Looked(base, false);
    if (!player_moved || g::ReadU32(base, kNoPrediction) != 0) continue;
    g::WriteU32(base, client_game + kFrameCount, g::ReadU32(base, client_game + kFrameCount) + 1);
    call.Invoke(kPredictPlayerState);  // through the hook below
  }
}

void ClientLook::MoveClientClock(uint8_t* base) {
  const int32_t before_ms = g::ReadS32(base, kClientTime);
  if (!looked_) last_picture_ms_ = last_prediction_ms_ = before_ms;
  looked_ = true;
  g::WriteU32(base, kClientTime, g::ReadU32(base, kServerTime));
  SetClientFrame(base, before_ms);
}

// A frame with looks has several client frames in it. The prediction wants the time since it last ran; everything that
// is drawn wants the time since the last picture. Every player of a split screen gets the same.
void ClientLook::PredictPlayer(PPCContext& ctx, uint8_t* base) {
  if (!taking_) g_report.Looked(base, true);
  if (looked_) SetClientFrame(base, last_prediction_ms_);
  __imp__CG_PredictPlayerState(ctx, base);
  if (taking_) {
    last_prediction_ms_ = g::ReadS32(base, kClientTime);
  } else if (looked_) {
    SetClientFrame(base, last_picture_ms_);
  }
}

}  // namespace cod3

// void CG_PredictPlayerState(void)
REX_HOOK_RAW(CG_PredictPlayerState) { cod3::ClientLook::Get().PredictPlayer(ctx, base); }

// void G_FreeEntity(entity)
REX_HOOK_RAW(G_FreeEntity) {
  const uint32_t entity = ctx.r3.u32;
  if (REXCVAR_GET(cod3_debug_client_look) && g::ReadU8(base, entity) >= kFirstEventType)
    g_report.EventEntityFreed(g::ReadU32(base, entity + kEventSeen) != 0);
  __imp__G_FreeEntity(ctx, base);
}
