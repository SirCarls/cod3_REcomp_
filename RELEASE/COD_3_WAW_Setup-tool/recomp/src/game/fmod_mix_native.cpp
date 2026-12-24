// cod3 - [native-fmod-mix] FMOD's channel mixer runs as native code. fmod_mix.h says what its functions do.
//
// A call runs natively when Prepare takes it and its version has passed the comparison with the game's own code
// (native_check.h). All other calls run that code. cod3_native_fmod_mix switches the native versions off at any time,
// cod3_native_fmod_mix_report writes the counts to the log.

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/fmod_mix.h"
#include "game/fmod_mix_check.h"
#include "game/native_check.h"

REXCVAR_DEFINE_BOOL(cod3_native_fmod_mix, true, "cod3/Performance",
                    "FMOD's mix kernels (every playing sound added into the mix with its volume "
                    "and pan) run as native code where that does exactly what the game's own code "
                    "does (checked at start and on its first calls; off: the translated Xbox 360 code)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::fmod_mix {
namespace {

using native::Host;

constexpr const char* kGroup = "FMOD mix kernels";
native::NativeVersion g_versions[kKernelCount] = {
    {kGroup, "mono into stereo"}, {kGroup, "stereo into stereo"}, {kGroup, "mono into 6 channels"},
    {kGroup, "6 channels into 6"}, {kGroup, "ramped mix"}, {kGroup, "ramp setup"},
    {kGroup, "connection mix"}};
constexpr const char* kWhyName[kWhyCount] = {"version off", "frames or channels", "alignment", "memory",
                                             "overlap",     "nan or infinity",    "ramping"};

// ---------------------------------------------------------------------------------------------------------------------
// The counts for the log
// ---------------------------------------------------------------------------------------------------------------------

std::atomic<uint64_t> g_game_calls[kWhyCount];  // calls left to the game's code, by reason
std::atomic<uint64_t> g_paths[kPathCount];      // the connection mix's native calls
std::atomic<uint64_t> g_kernel_ns{0}, g_kernel_frames{0};
native::ReportTimer g_report_timer;

void Report() {
  uint64_t game_calls = 0;
  for (const auto& count : g_game_calls) game_calls += count.load(std::memory_order_relaxed);
  std::string why = native::CountsByName(kWhyName, g_game_calls);
  if (!why.empty()) why = " (" + why + ")";
  std::string paths = native::CountsByName(kPathName, g_paths);
  if (!paths.empty()) paths = "; connection mixes run natively by path: " + paths;
  const uint64_t frames = g_kernel_frames.load(std::memory_order_relaxed);
  REXLOG_INFO("cod3: native FMOD mix kernels so far: calls run natively: {}; {} by the game's code{}{}; the kernels "
              "{:.2f} ns a frame",
              native::CallCounts(g_versions), game_calls, why, paths,
              frames ? double(g_kernel_ns.load(std::memory_order_relaxed)) / double(frames) : 0.0);
}

void ReportCommand(std::string_view) { Report(); }

// ---------------------------------------------------------------------------------------------------------------------
// Which calls run natively
// ---------------------------------------------------------------------------------------------------------------------

void CompareAtStart(PPCContext& ctx, uint8_t* base, uint32_t scratch) {
  const int64_t started = native::NowNs();
  native::Random random(0xD1B54A32D192ED03ull);
  MixComparison comparison(ctx, base, scratch);
  for (int k = 0; k < kKernelCount; ++k) {
    const int calls = k == kConnection ? 400 : 200;  // the connection mix has the most paths
    int compared = 0;
    std::string difference;
    for (int n = 0; n < calls && difference.empty(); ++n) {
      if (!comparison.MakeUp(Kernel(k), random)) continue;
      const native::Comparison result = comparison.Run(Kernel(k), random.OneIn(2));
      compared += result.ran ? 1 : 0;
      difference = result.difference;
    }
    g_versions[k].FinishStartUp(compared, difference);
  }
  native::LogStartUp(g_versions, "cod3_native_fmod_mix", started);
}

native::StartUpCheck g_start_up_check(CompareAtStart);

bool Available(PPCContext& ctx, uint8_t* base) {
  return REXCVAR_GET(cod3_native_fmod_mix) && !native::ComparingOnThisThread() &&
         native::StartUpCheck::AllDone(ctx, base);
}

template <class Call>
void CompareInPlay(Kernel k, const Call& call, PPCContext& ctx, uint8_t* base) {
  const native::ScratchBlock scratch(base);
  if (!scratch) return;
  const native::KeepFloatState keep(ctx);
  MixComparison comparison(ctx, base, scratch.address());
  if (comparison.Copy(call)) g_versions[k].CompareResult(comparison.Run(k, native::FlushIsOn(ctx.fpscr)));
}

// Whether a call that Prepare gave this answer for runs natively. Some calls are compared first, on a copy.
template <class Call>
bool Takes(Kernel k, Why why, const Call& call, PPCContext& ctx, uint8_t* base) {
  if (why == kOk && g_versions[k].CompareThisCall()) CompareInPlay(k, call, ctx, base);
  if (why == kOk && g_versions[k].Runs()) {
    g_versions[k].CountNativeCall();
    if (g_report_timer.Due()) Report();
    return true;
  }
  g_game_calls[why].fetch_add(1, std::memory_order_relaxed);
  return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// The calls. Each returns false to leave the call to the game's code.
// ---------------------------------------------------------------------------------------------------------------------

bool RunKernel(Kernel k, PPCContext& ctx, uint8_t* base) {
  KernelCall call;
  if (!Takes(k, PrepareKernel(base, ctx, k, &call), call, ctx, base)) return false;
  uint8_t* out = Host(base, call.out);
  const int64_t started = native::NowNs();
  ComputeKernel(ctx.fpscr, call, Host(base, call.in), out, out);
  g_kernel_ns.fetch_add(uint64_t(native::NowNs() - started), std::memory_order_relaxed);
  g_kernel_frames.fetch_add(call.frames, std::memory_order_relaxed);
  return true;
}

bool RunRamp(PPCContext& ctx, uint8_t* base) {
  RampCall call;
  if (!Takes(kRamp, PrepareRamp(base, ctx, &call), call, ctx, base)) return false;
  uint8_t* levels[kRows];
  const uint8_t* steps[kRows];
  for (int row = 0; row < kRows; ++row) {
    levels[row] = Host(base, call.levels[row]);
    steps[row] = Host(base, call.steps[row]);
  }
  ComputeRamp(ctx.fpscr, call, Host(base, call.in), Host(base, call.out), levels, steps);
  uint8_t* frames_left = Host(base, call.connection + kFramesLeft);
  native::StoreWord(frames_left, native::LoadWord(frames_left) - call.frames);
  ctx.r3.u64 = 0;
  return true;
}

bool RunRampSetup(PPCContext& ctx, uint8_t* base) {
  SetupCall call;
  if (!Takes(kRampSetup, PrepareSetup(base, ctx, &call), call, ctx, base)) return false;
  const uint8_t *targets[kRows], *levels[kRows];
  uint8_t* steps[kRows];
  for (int row = 0; row < kRows; ++row) {
    targets[row] = Host(base, call.targets[row]);
    levels[row] = Host(base, call.levels[row]);
    steps[row] = Host(base, call.steps[row]);
  }
  if (ComputeSetup(ctx.fpscr, call, targets, levels, steps)) {
    native::StoreWord(Host(base, call.connection + kFramesLeft), kChangeFrames);
  }
  ctx.r3.u64 = 0;
  return true;
}

bool RunConnection(PPCContext& ctx, uint8_t* base) {
  ConnectionCall call;
  if (!Takes(kConnection, PrepareConnection(base, ctx, &call), call, ctx, base)) return false;
  const uint8_t* rows[kRows];
  for (int row = 0; row < kRows; ++row) rows[row] = Host(base, call.rows[row]);
  ComputeConnection(ctx.fpscr, call, Host(base, call.in), Host(base, call.out), rows);
  ctx.r3.u64 = 0;
  g_paths[call.path].fetch_add(1, std::memory_order_relaxed);
  return true;
}

void Run(Kernel k, PPCContext& ctx, uint8_t* base) {
  bool done = false;
  if (Available(ctx, base)) {
    switch (k) {
      case kRamp: done = RunRamp(ctx, base); break;
      case kRampSetup: done = RunRampSetup(ctx, base); break;
      case kConnection: done = RunConnection(ctx, base); break;
      default: done = RunKernel(k, ctx, base); break;
    }
  }
  if (!done) RunGameCode(k, ctx, base);
}

}  // namespace
}  // namespace cod3::fmod_mix

REXCVAR_DEFINE_COMMAND_ARGS(cod3_native_fmod_mix_report, cod3::fmod_mix::ReportCommand, "cod3/Performance",
                            "cod3_native_fmod_mix_report: how many of FMOD's mix kernel calls ran "
                            "as native code, by kernel, written to the log");

REX_HOOK_RAW(sub_823BD5D8) { cod3::fmod_mix::Run(cod3::fmod_mix::kMonoStereo, ctx, base); }
REX_HOOK_RAW(sub_823BD6C0) { cod3::fmod_mix::Run(cod3::fmod_mix::kStereoStereo, ctx, base); }
REX_HOOK_RAW(sub_823BD7C0) { cod3::fmod_mix::Run(cod3::fmod_mix::kMonoSix, ctx, base); }
REX_HOOK_RAW(sub_823BD998) { cod3::fmod_mix::Run(cod3::fmod_mix::kSixSix, ctx, base); }
REX_HOOK_RAW(sub_823AF9E0) { cod3::fmod_mix::Run(cod3::fmod_mix::kRamp, ctx, base); }
REX_HOOK_RAW(sub_823AFB68) { cod3::fmod_mix::Run(cod3::fmod_mix::kRampSetup, ctx, base); }
REX_HOOK_RAW(sub_823B07C8) { cod3::fmod_mix::Run(cod3::fmod_mix::kConnection, ctx, base); }
