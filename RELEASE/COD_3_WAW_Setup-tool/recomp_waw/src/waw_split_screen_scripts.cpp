// waw - World at War's level scripts leave nothing out in split screen. [split-detail] 2026-12-22
//
// The scripts ask whether the screen is split for many reasons. The functions listed below ask it only to show less:
// thicker fog and a short draw distance, a quarter of the background soldiers, no fog areas, no haze that lights up
// with the lightning. They are told "no"; every other function, such as the ones that place texts or decide who may be
// revived, is told the truth. The branches that the listed ones then take are the ones that online co-op runs with up
// to four players. The server's scripts ask IsSplitScreen (821E7820). The players' scripts have no such question: they
// count the players that getlocalplayers (822FB900) gives them.
//
// Not done: the players' nazi_zombie_factory_teleporter::setup_teleport_aftereffects leaves out one of its seven
// effects, the view that opens from 30 to 65 degrees after a teleport. It sets cg_fov, which is one for the whole
// screen, so everyone's view would open. It needs a field of view for each player first.

#include <array>
#include <cstdint>

#include <rex/hook.h>

#include "game/guest.h"
#include "generated/default/waw_pch.h"
#include "guest_memory/guest_words.h"
#include "split_screen/named_scripts.h"
#include "waw_level_scripts.h"
#include "waw_split_screen.h"

namespace waw::split_detail {
namespace {

using guest_memory::GuestWords;
using split_screen::ScriptName;

constexpr std::array kServerDetail{
    ScriptName{"maps/_utility", "set_splitscreen_fog"},
    ScriptName{"maps/createart/*_art", "fog_settings"},
    ScriptName{"maps/*_fx", "fog_settings"},
    ScriptName{"maps/*_amb", "event1"},
    ScriptName{"maps/_load", "trigger_fog"},   // needs waw_split_screen_fog.cpp: it gives each player their own fog
    ScriptName{"maps/_drones", "init"},
    ScriptName{"maps/nazi_zombie_factory_teleporter", "teleporter_init"},
};
constexpr std::array kPlayersDetail{
    ScriptName{"clientscripts/*_fx", "lightning_normal_func"},   // ber2
    ScriptName{"clientscripts/*_fx", "lightning_flash_func"},
};

// playfx(0, ...) and getentarray(0, ...): waw_split_screen_effects.cpp does the same for every player. Not here:
// clientscripts/ber3_fx's ambient_fakefire, which goes through all players itself.
constexpr std::array kPlayersForFirstPlayer{
    ScriptName{"clientscripts/_mortar", "explosion_boom"},                 // pel1a, pel2
    ScriptName{"clientscripts/_mortar", "explosion_activate"},             // the dust around a blast
    ScriptName{"clientscripts/pel1", "evet1_side_smoke_begin"},            // the script's own spelling
    ScriptName{"clientscripts/pel1", "ambient_fakefire"},                  // muzzle flashes far away
    ScriptName{"clientscripts/pel1", "aaa_flak"},
    ScriptName{"clientscripts/pel1", "event1_ambient_aaa_fx_think"},       // the anti-aircraft guns' tracers
    ScriptName{"clientscripts/pel1", "kill_ambient_trees_left"},           // trees that burn and fall
    ScriptName{"clientscripts/pel1", "kill_ambient_trees_right"},
    ScriptName{"clientscripts/see2", "event1_ambient_aaa_fx_think"},
    ScriptName{"clientscripts/ber2_fx", "ambient_fakefire"},
    ScriptName{"clientscripts/ber3b_fx", "ambient_fakefire"},
};

LevelScripts& ServerScripts() {
  static LevelScripts scripts(0, "waw", kServerDetail, {});
  return scripts;
}

LevelScripts& ScriptsOf(uint32_t program) { return program == 0 ? ServerScripts() : PlayersScripts(); }

// getlocalplayers' answer with only the first player in it, made with the game's own steps for one player.
class ListOfFirstPlayer {
 public:
  ListOfFirstPlayer(PPCContext& ctx, uint8_t* base) : call_(ctx, base), words_(base) {}

  void Give(uint32_t program) {
    constexpr uint32_t kMakeArray = 0x823269A8, kAddEntity = 0x823266C0, kAddArray = 0x82326A30;
    call_.Invoke(kMakeArray, {program});
    call_.Invoke(kAddEntity, {FirstPlayersEntity(), 0, program, 0});
    call_.Invoke(kAddArray, {program});
  }

 private:
  // The first player's record says which entity they are. Players come first among the entities, so theirs is always
  // in the list of those that the server knows.
  uint32_t FirstPlayersEntity() const {
    constexpr uint32_t kPlayers = 0x844C5AD0, kEntityOfPlayer = 0xAAD80;
    constexpr uint32_t kEntities = 0x844C8258, kEntityBytes = 0x2C8, kEntityNumber = 0xC4;
    const uint32_t entity = words_.Word(words_.Word(kPlayers) + kEntityOfPlayer);
    return words_.Word(words_.Word(kEntities) + entity * kEntityBytes + kEntityNumber);
  }

  cod3::guest::Call call_;
  GuestWords words_;
};

}  // namespace

LevelScripts& PlayersScripts() {
  static LevelScripts scripts(1, "waw players' scripts", kPlayersDetail, kPlayersForFirstPlayer);
  return scripts;
}

}  // namespace waw::split_detail

// Scr_BeginLoadScripts
REX_EXTERN(__imp__sub_82317860);
REX_HOOK_RAW(sub_82317860) {
  waw::split_detail::ScriptsOf(ctx.r3.u32).LoadingBegins();
  __imp__sub_82317860(ctx, base);
}

// EmitThreadInternal: writes one function's code.
REX_EXTERN(__imp__sub_82313650);
REX_HOOK_RAW(sub_82313650) {
  waw::split_detail::ScriptsOf(ctx.r3.u32).CompilerWrites(ctx, base, ctx.r4.u32);
  __imp__sub_82313650(ctx, base);
}

// Scr_EndLoadScripts
REX_EXTERN(__imp__sub_82317578);
REX_HOOK_RAW(sub_82317578) {
  waw::split_detail::ScriptsOf(ctx.r3.u32).LoadingEnds(ctx, base);
  __imp__sub_82317578(ctx, base);
}

// The server scripts' IsSplitScreen: gives the running script a number, through Scr_AddInt.
REX_HOOK_RAW(sub_821E7820) {
  constexpr uint32_t kScrAddInt = 0x82326418;
  auto& scripts = waw::split_detail::ServerScripts();
  const bool split = scripts.SplitScreenForScript(guest_memory::GuestWords(base));
  cod3::guest::Call(ctx, base).Invoke(kScrAddInt, {uint64_t(split), scripts.Program()});
}

// The players' scripts' getlocalplayers: a list with the entity of each player at this screen.
REX_EXTERN(__imp__sub_822FB900);
REX_HOOK_RAW(sub_822FB900) {
  auto& scripts = waw::split_detail::PlayersScripts();
  const guest_memory::GuestWords words(base);
  if (waw::split_detail::Players(words) > 1 && !scripts.SplitScreenForScript(words)) {
    waw::split_detail::ListOfFirstPlayer(ctx, base).Give(scripts.Program());
  } else {
    __imp__sub_822FB900(ctx, base);
  }
}
