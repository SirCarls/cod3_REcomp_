// The game's render job: the work the game does for a frame's list after sending it (campaign 0x82130980, cod3mp
// 0x821439B0). It makes the smoke, fire, dust, tracers, rain and heat haze, and draws every node of the list.
//
// On the console it runs on a processor core of its own while the game's main thread goes on with the next frame. Since
// 2026-12-08 the main thread here waited for it right after each send, because the native frame needs its effects. A
// thread that waits for the game's jobs helps with them, so the main thread ran the whole job itself and the job worker
// slept: with four players on one screen that was the longest part of the main thread's frame. Now the job's own end
// tells the native frame that its effects are there (ngl_side::OnRenderJobEnd), and the main thread waits only when it
// takes the render lock for its next frame. The job holds that lock while it runs, so there it had to wait anyway.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

struct PPCContext;

namespace cod3 {

// Runs the job's end notice, waits for the job safely, and measures both.
class RenderJob {
 public:
  using Function = void(PPCContext&, uint8_t*);

  static RenderJob& Shared();

  // The game's own function for the job, then the notice that its effects are there. On whichever thread took the job.
  void Run(PPCContext& ctx, uint8_t* base, Function& game_function);

  // The game's main thread sent a list (its job is queued, or none is).
  void ListSent(uint8_t* base);

  // Returns once the job of the last list sent is done; at once when there is none, when this thread is running or
  // awaiting it already, or when it holds the render lock (the job needs that lock, so the wait would never end).
  void WaitUntilDone(PPCContext& ctx, uint8_t* base);

  // The main thread is about to send the next list. As WaitUntilDone, but with the render lock held too: the game's own
  // send begins with this same wait whether it holds the lock or not. Now and then the main thread keeps the lock from one
  // send to the next; without this wait the last job then ran inside the next send, after everything here had already
  // moved on to the next list, and its effects and blurs were counted to the wrong frame.
  void WaitBeforeSend(PPCContext& ctx, uint8_t* base);

  // This thread is about to take the render lock. The one that sends the lists waits for the last job first: with the
  // lock in hand it could reach its next send, which waits for that job, while a job worker that has just begun the
  // job waits for the lock.
  void BeforeRenderLock(PPCContext& ctx, uint8_t* base);

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr uint32_t kJobsPerReport = 600;

  // While one lives, this thread runs the job or waits for it.
  class Busy {
   public:
    Busy() : before_(Here()) { Here() = true; }
    ~Busy() { Here() = before_; }
    Busy(const Busy&) = delete;
    Busy& operator=(const Busy&) = delete;
    static bool& Here() {
      thread_local bool busy = false;
      return busy;
    }

   private:
    const bool before_;
  };

  void Wait(PPCContext& ctx, uint8_t* base);
  bool OnSender() const { return std::this_thread::get_id() == sender_.load(std::memory_order_relaxed); }
  void Report();

  std::atomic<std::thread::id> sender_{};      // the thread that sends the lists
  std::atomic<uint64_t> run_ns_{0};            // since the last report: how long the jobs took,
  std::atomic<uint64_t> waited_ns_{0};         // how long the sender waited for them,
  std::atomic<uint32_t> jobs_{0}, helped_{0};  // how many there were and how many the sender ran itself
};

// How often this thread has taken the game's render lock and not given it back (campaign 0x8213D0C0 and 0x8213D120,
// cod3mp 0x82156148 and 0x821561A8). The job takes the same lock.
class RenderLock {
 public:
  static void Taken() { ++Depth(); }
  static void GivenBack() {
    if (Depth() > 0) --Depth();
  }
  static bool HeldHere() { return Depth() > 0; }

 private:
  static int& Depth() {
    thread_local int depth = 0;
    return depth;
  }
};

}  // namespace cod3
