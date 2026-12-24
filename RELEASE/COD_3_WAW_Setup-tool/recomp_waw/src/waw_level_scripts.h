// waw - one program of World at War's level scripts, and which of its functions show less in split screen.
// [split-detail] 2026-12-22
//
// The game runs two programs at once: the server's (.gsc, number 0) and the players' (.csc, number 1). Both are
// compiled and run by the same code, which keeps its records for each side by side.
//
// Who asks: the script machine (82327060) keeps the place in the code before it calls anything,
//     *(ushort **)*puVar34 = puVar25 + 1;      puVar34: 84A3D9A4 + program * 0x4320, the function that is running
// always the running function's own place, also in one that was started as a thread or from another file. Which
// function that is, ScriptFunctions knows from the compiler: EmitThread (82315938) gives each its place and writes it,
//     uVar5 = TempMalloc(0);  *puVar4 = uVar5;  EmitThreadInternal(uVar2, param_2, ...);
// The names are looked up when the level's scripts are done (Scr_EndLoadScripts, 82317578), just before it clears them.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include <rex/hook.h>

#include "guest_memory/guest_words.h"
#include "split_screen/named_scripts.h"
#include "split_screen/script_functions.h"
#include "split_screen/script_question_log.h"

namespace waw::split_detail {

// One side's level scripts of World at War: which of its functions is running.
class LevelScripts {
 public:
  using Names = std::span<const split_screen::ScriptName>;

  // `for_detail`: the program's functions that ask whether the screen is split only to show less.
  // `for_first_player`: those that show something to the first player alone.
  LevelScripts(uint32_t program, std::string_view log_name, Names for_detail, Names for_first_player)
      : program_(program), detail_(for_detail, functions_), first_player_(for_first_player, functions_),
        log_(log_name) {}

  uint32_t Program() const { return program_; }

  void LoadingBegins() { functions_.Forget(); }

  // `function` is what the compiler knows of the function whose code it is about to write.
  void CompilerWrites(PPCContext& ctx, uint8_t* base, uint32_t function);

  // The scripts are compiled; the game still knows their names.
  void LoadingEnds(PPCContext& ctx, uint8_t* base);

  // Whether the screen is split, as the running script is to hear it.
  bool SplitScreenForScript(const guest_memory::GuestWords& words);

  // Whether the running script shows something to the first player alone.
  bool ShowsToFirstPlayerAlone(const guest_memory::GuestWords& words);

 private:
  uint32_t RunningPlace(const guest_memory::GuestWords& words) const;

  const uint32_t program_;
  split_screen::ScriptFunctions functions_;
  split_screen::NamedScripts detail_, first_player_;
  split_screen::ScriptQuestionLog log_;
};

// The players' scripts of the level that is loaded (waw_split_screen_scripts.cpp).
LevelScripts& PlayersScripts();

}  // namespace waw::split_detail
