// cod3 - see render_job.h.

#include "game/render_job.h"

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/addresses.h"
#include "game/game_api.h"
#include "game/guest.h"
#include "game/ngl_side.h"

namespace cod3 {
namespace {

uint64_t NanosecondsSince(std::chrono::steady_clock::time_point start) {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
}

uint32_t JobGroup(uint8_t* base) { return guest::ReadU32(base, addr::live_video::kRenderJobGroup); }

}  // namespace

RenderJob& RenderJob::Shared() {
  static RenderJob job;
  return job;
}

void RenderJob::Run(PPCContext& ctx, uint8_t* base, Function& game_function) {
  const Busy busy;
  const auto start = Clock::now();
  game_function(ctx, base);
  ngl_side::OnRenderJobEnd();
  run_ns_.fetch_add(NanosecondsSince(start), std::memory_order_relaxed);
  if (OnSender()) helped_.fetch_add(1, std::memory_order_relaxed);
  jobs_.fetch_add(1, std::memory_order_relaxed);
}

void RenderJob::ListSent(uint8_t* base) {
  sender_.store(std::this_thread::get_id(), std::memory_order_relaxed);
  if (!JobGroup(base)) ngl_side::OnRenderJobEnd();  // no job was queued: the native frame has nothing to wait for
}

void RenderJob::WaitUntilDone(PPCContext& ctx, uint8_t* base) {
  if (!RenderLock::HeldHere()) Wait(ctx, base);
}

void RenderJob::WaitBeforeSend(PPCContext& ctx, uint8_t* base) { Wait(ctx, base); }

void RenderJob::Wait(PPCContext& ctx, uint8_t* base) {
  const uint32_t group = JobGroup(base);
  if (!group || Busy::Here()) return;
  const Busy busy;
  const auto start = Clock::now();
  game::WaitJobGroup(ctx, base, group);
  waited_ns_.fetch_add(NanosecondsSince(start), std::memory_order_relaxed);
  if (jobs_.load(std::memory_order_relaxed) >= kJobsPerReport) Report();
}

void RenderJob::BeforeRenderLock(PPCContext& ctx, uint8_t* base) {
  if (OnSender()) WaitUntilDone(ctx, base);
}

void RenderJob::Report() {
  const uint32_t jobs = jobs_.exchange(0, std::memory_order_relaxed);
  const double each = 1e-6 / jobs;
  REXLOG_INFO("cod3: render job: {} jobs of {:.2f} ms, {} of them run by the game's main thread, which waited {:.2f} ms "
              "a frame for them",
              jobs, each * static_cast<double>(run_ns_.exchange(0, std::memory_order_relaxed)),
              helped_.exchange(0, std::memory_order_relaxed),
              each * static_cast<double>(waited_ns_.exchange(0, std::memory_order_relaxed)));
}

}  // namespace cod3

#if defined(COD3_MP)
// The job. The campaign's is hooked in render_job_timing.cpp, which measures it for the thread profiler too.
REX_EXTERN(__imp__sub_821439B0);
REX_HOOK_RAW(sub_821439B0) { cod3::RenderJob::Shared().Run(ctx, base, __imp__sub_821439B0); }

// The render lock taken. (Given back: ngl_census.cpp, sub_8213D120.)
REX_EXTERN(__imp__sub_82156148);
REX_HOOK_RAW(sub_82156148) {
  cod3::RenderJob::Shared().BeforeRenderLock(ctx, base);
  __imp__sub_82156148(ctx, base);
  cod3::RenderLock::Taken();
}
#else
REX_EXTERN(__imp__sub_8213D0C0);
REX_HOOK_RAW(sub_8213D0C0) {
  cod3::RenderJob::Shared().BeforeRenderLock(ctx, base);
  __imp__sub_8213D0C0(ctx, base);
  cod3::RenderLock::Taken();
}
#endif
