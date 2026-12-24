// waw - waw_level_scripts.h tells what this is. [split-detail] 2026-12-22

#include "waw_level_scripts.h"

#include <string>
#include <vector>

#include <rex/cvar.h>

#include "game/guest.h"
#include "generated/default/waw_pch.h"
#include "waw_split_screen.h"

REXCVAR_DECLARE(bool, waw_debug_split_detail);

namespace waw::split_detail {
namespace {

using cod3::guest::Call;
using guest_memory::GuestWords;

std::string LevelName(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kDvarGetString = 0x822756F0, kMapname = 0x8200F40C;   // the text "mapname" in the program
  return cod3::guest::ReadString(base, uint32_t(Call(ctx, base).Invoke(kDvarGetString, {kMapname})));
}

}  // namespace

void LevelScripts::CompilerWrites(PPCContext& ctx, uint8_t* base, uint32_t function) {
  constexpr uint32_t kTempMalloc = 0x8231D158, kNames = 0x8456B400, kNameBytes = 12;
  const GuestWords words(base);
  const uint32_t name = words.Word(kNames + program_ * 4) + words.Word(function + 4) * kNameBytes + 4;   // 8231BAC8
  const auto place = uint32_t(Call(ctx, base).Invoke(kTempMalloc, {0}));   // the next free byte
  functions_.Learn(place, cod3::guest::ReadString(base, name));
}

void LevelScripts::LoadingEnds(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kGetFunctionHandle = 0x82316F78, kFirstByte = 0x84A0D948, kFirstByteStep = 0x18048;
  const std::string level = LevelName(ctx, base);
  const uint32_t first_byte = GuestWords(base).Word(kFirstByte + program_ * kFirstByteStep);
  const auto place_of = [&](const std::string& file, const std::string& function) -> uint32_t {
    Call call(ctx, base);
    const uint32_t file_text = call.PushString(file), function_text = call.PushString(function);
    const auto place = uint32_t(call.Invoke(kGetFunctionHandle, {program_, file_text, function_text}));
    return place ? first_byte + place : 0;
  };
  detail_.LevelLoaded(level, place_of);
  first_player_.LevelLoaded(level, place_of);
  if (!REXCVAR_GET(waw_debug_split_detail)) return;
  std::vector<std::string> found = detail_.Found();
  found.insert(found.end(), first_player_.Found().begin(), first_player_.Found().end());
  log_.LevelLoaded(level, functions_.Count(), found);
}

uint32_t LevelScripts::RunningPlace(const GuestWords& words) const {
  constexpr uint32_t kRunningFunction = 0x84A3D9A4, kRunningFunctionStep = 0x4320;
  return words.Word(words.Word(kRunningFunction + program_ * kRunningFunctionStep));
}

bool LevelScripts::SplitScreenForScript(const GuestWords& words) {
  const bool split = Players(words) > 1;
  const uint32_t position = RunningPlace(words);
  const bool answer = detail_.Has(position) ? Detail().SplitScreenForDetail(split) : split;
  if (REXCVAR_GET(waw_debug_split_detail)) log_.Asked(position, functions_.At(position), split, answer);
  return answer;
}

bool LevelScripts::ShowsToFirstPlayerAlone(const GuestWords& words) {
  const uint32_t position = RunningPlace(words);
  if (!first_player_.Has(position)) return false;
  if (REXCVAR_GET(waw_debug_split_detail)) log_.DoneForEveryPlayer(position, functions_.At(position));
  return true;
}

}  // namespace waw::split_detail
