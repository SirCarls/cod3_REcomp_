// cod3 - [native-resampler] FMOD's resampler runs as native code. fmod_resampler.h says what it does.
//
// A call runs natively when Prepare takes it and its version has passed the comparison with the game's own code
// (native_check.h). All other calls run that code. cod3_native_resampler switches the native versions off at any time,
// cod3_native_resampler_report writes the counts to the log.

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/fmod_resampler.h"
#include "game/fmod_resampler_check.h"
#include "game/native_check.h"
#include "game/native_guest_access.h"

REXCVAR_DEFINE_BOOL(cod3_native_resampler, true, "cod3/Performance",
                    "FMOD's resampler (every playing sound's pitch and rate change in the mixer) "
                    "runs as native code where that does exactly what the game's own code does "
                    "(checked at start and on its first calls; off: the translated Xbox 360 code)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_823BA518);  // FMOD's linear resampler (cod3mp sub_82389BA0)

namespace cod3::fmod_resampler {
namespace {

using native::Host;

constexpr const char* kGroup = "FMOD resampler";
native::NativeVersion g_versions[kVersionCount] = {
    {kGroup, "mono 8-bit"},   {kGroup, "stereo 8-bit"},         {kGroup, "multichannel 8-bit"},
    {kGroup, "mono 16-bit"},  {kGroup, "stereo 16-bit"},        {kGroup, "multichannel 16-bit"},
    {kGroup, "mono 24-bit"},  {kGroup, "24-bit (2+ channels)"}, {kGroup, "mono 32-bit"},
    {kGroup, "32-bit (2+ channels)"}, {kGroup, "mono float"},   {kGroup, "stereo float"},
    {kGroup, "multichannel float"}};
constexpr const char* kWhyName[kWhyCount] = {"version off", "speed",   "shape",          "alignment",
                                             "memory",      "overlap", "nan or infinity"};

std::atomic<uint64_t> g_game_calls[kWhyCount];  // calls left to the game's code, by reason
std::atomic<uint64_t> g_native_ns{0}, g_native_frames{0};
native::ReportTimer g_report_timer;

void Report() {
  uint64_t game_calls = 0;
  for (const auto& count : g_game_calls) game_calls += count.load(std::memory_order_relaxed);
  std::string why = native::CountsByName(kWhyName, g_game_calls);
  if (!why.empty()) why = " (" + why + ")";
  const uint64_t frames = g_native_frames.load(std::memory_order_relaxed);
  REXLOG_INFO("cod3: native FMOD resampler so far: calls run natively by version: {}; {} by the game's code{}; native "
              "{:.1f} ns a frame",
              native::CallCounts(g_versions), game_calls, why,
              frames ? double(g_native_ns.load(std::memory_order_relaxed)) / double(frames) : 0.0);
}

void ReportCommand(std::string_view) { Report(); }

void CompareAtStart(PPCContext& ctx, uint8_t* base, uint32_t scratch) {
  constexpr int kCalls = 160;
  const int64_t started = native::NowNs();
  native::Random random(0x9E3779B97F4A7C15ull);
  ResampleComparison comparison(ctx, base, scratch);
  for (int version = 0; version < kVersionCount; ++version) {
    int compared = 0;
    std::string difference;
    for (int n = 0; n < kCalls && difference.empty(); ++n) {
      if (!comparison.MakeUp(Version(version), random)) continue;
      const native::Comparison result = comparison.Run(random.OneIn(2));
      compared += result.ran ? 1 : 0;
      difference = result.difference;
    }
    g_versions[version].FinishStartUp(compared, difference);
  }
  native::LogStartUp(g_versions, "cod3_native_resampler", started);
}

native::StartUpCheck g_start_up_check(CompareAtStart);

void CompareInPlay(const ResampleCall& call, PPCContext& ctx, uint8_t* base) {
  const native::ScratchBlock scratch(base);
  if (!scratch) return;
  const native::KeepFloatState keep(ctx);
  ResampleComparison comparison(ctx, base, scratch.address());
  if (comparison.Copy(call)) g_versions[call.version].CompareResult(comparison.Run(native::FlushIsOn(ctx.fpscr)));
}

// False to leave the call to the game's code.
bool RunNative(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(cod3_native_resampler) || native::ComparingOnThisThread()) return false;
  if (!native::StartUpCheck::AllDone(ctx, base)) return false;
  ResampleCall call;
  const Why why = Prepare(base, ctx, &call);
  native::NativeVersion& version = g_versions[call.version];
  if (why == kOk && version.CompareThisCall()) CompareInPlay(call, ctx, base);
  if (why != kOk || !version.Runs()) {
    g_game_calls[why].fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const int64_t started = native::NowNs();
  Compute(ctx.fpscr, call, Host(base, uint32_t(call.ReadBegin())), Host(base, call.out));
  native::StoreDoubleword(Host(base, call.position_address), call.position_end);
  g_native_ns.fetch_add(uint64_t(native::NowNs() - started), std::memory_order_relaxed);
  g_native_frames.fetch_add(uint64_t(call.frames), std::memory_order_relaxed);
  version.CountNativeCall();
  if (g_report_timer.Due()) Report();
  return true;
}

}  // namespace
}  // namespace cod3::fmod_resampler

REXCVAR_DEFINE_COMMAND_ARGS(cod3_native_resampler_report, cod3::fmod_resampler::ReportCommand, "cod3/Performance",
                            "cod3_native_resampler_report: how many of FMOD's resampler calls ran "
                            "as native code, by version, written to the log");

REX_HOOK_RAW(sub_823BA518) {
  if (!cod3::fmod_resampler::RunNative(ctx, base)) __imp__sub_823BA518(ctx, base);
}
