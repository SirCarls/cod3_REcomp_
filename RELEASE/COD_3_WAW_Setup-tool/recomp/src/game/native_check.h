// cod3 - proving a native version of a game function against the game's own code.
//
// A native version may run only while it gives exactly what the translated console code gives. The two are compared
// when the game starts, on random calls, and again on some of the calls in play: the first 16 of each version, then
// one in 2048. A version that ever differs stays off for the rest of the run and says so in the log.
//
// Both kinds of comparison run on a scratch block, never on the game's own memory. In play the block holds a copy of
// what the call reads. That matters: the game sets volumes on one thread while the mixer reads them on another, so two
// runs over the live memory can read different volumes and look like a difference that isn't there.

#pragma once

#include <atomic>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <rex/ppc.h>

namespace cod3::native {

// Whether this thread is comparing. Hooked functions then run the game's own code, so that a function under test is
// compared with translated code all the way down.
bool ComparingOnThisThread();

// The scratch block, while the object lives. Nobody waits for it: with another thread's comparison under way, or no
// guest memory to be had, it is empty.
class ScratchBlock {
 public:
  static constexpr uint32_t kSize = 256 * 1024;

  explicit ScratchBlock(uint8_t* base);
  ~ScratchBlock();
  ScratchBlock(const ScratchBlock&) = delete;
  ScratchBlock& operator=(const ScratchBlock&) = delete;

  explicit operator bool() const { return address_ != 0; }
  uint32_t address() const { return address_; }  // guest address, at the start of a page

 private:
  uint32_t address_ = 0;
};

// What one comparison found.
struct Comparison {
  bool ran = false;        // false: not a call the native version takes, nothing compared
  std::string difference;  // the first difference; empty when both gave the same
};

// One native version: whether it may run, and which of its calls are compared.
class NativeVersion {
 public:
  constexpr NativeVersion(const char* group, const char* name) : group_(group), name_(name) {}

  // The start-up comparisons' result. It runs from here on if at least one call was compared and none differed.
  void FinishStartUp(int calls_compared, const std::string& difference);
  bool Runs() const { return runs_.load(std::memory_order_relaxed); }

  // For each call in play: whether to compare it first.
  bool CompareThisCall();
  void CompareResult(const Comparison& comparison);

  void CountNativeCall() { native_calls_.fetch_add(1, std::memory_order_relaxed); }
  bool Used() const { return native_calls_.load() != 0 || compared_.load() != 0; }
  const char* group() const { return group_; }
  std::string Counts() const;   // for the log: "connection mix 1200 (17 compared)"
  std::string StartUp() const;  // for the log: "connection mix same (212)"

 private:
  const char* group_;
  const char* name_;
  std::atomic<bool> runs_{false};
  int start_up_calls_ = 0;
  std::atomic<uint64_t> calls_{0};
  std::atomic<uint64_t> compared_{0};
  std::atomic<uint64_t> native_calls_{0};
};

// For the log, when a file's versions have been compared at start: what came out, and how long it took.
void LogStartUp(std::span<const NativeVersion> versions, const char* setting, int64_t started_ns);

// For the log: the calls of every version that was used, "none" without any.
std::string CallCounts(std::span<const NativeVersion> versions);

// For the log: "frames or channels 3, overlap 1", leaving out what never happened.
std::string CountsByName(std::span<const char* const> names, std::span<const std::atomic<uint64_t>> counts);

// One file's start-up comparisons. All of them run together, at the first call of any function that has a native
// version: FMOD makes its first calls while it starts, before there is a sound to interrupt.
class StartUpCheck {
 public:
  using Run = void (*)(PPCContext& ctx, uint8_t* base, uint32_t scratch);
  explicit StartUpCheck(Run run);

  // Whether they are done; the first caller runs them, and calls on other threads meanwhile get false.
  static bool AllDone(PPCContext& ctx, uint8_t* base);

 private:
  Run run_;
  StartUpCheck* next_;
};

// The rounding and flush state a comparison starts from, put back when it ends.
class KeepFloatState {
 public:
  explicit KeepFloatState(PPCContext& ctx) : ctx_(ctx), state_(ctx.fpscr.csr) {}
  ~KeepFloatState() { ctx_.fpscr.restoreGuestBits(state_); }
  KeepFloatState(const KeepFloatState&) = delete;
  KeepFloatState& operator=(const KeepFloatState&) = delete;

 private:
  PPCContext& ctx_;
  uint32_t state_;
};

// The vector unit's denormal flush, which a function may leave on or off.
bool FlushIsOn(const rex::ppc::FPSCRRegister& state);
void SetFlush(rex::ppc::FPSCRRegister& state, bool on);  // whatever the copy in state says

// Random numbers for made-up calls, the same ones in every run.
class Random {
 public:
  explicit Random(uint64_t seed) : state_(seed) {}
  uint64_t Next();
  uint32_t Below(uint32_t limit) { return limit ? uint32_t(Next() % limit) : 0; }
  bool OneIn(uint32_t n) { return Below(n) == 0; }
  // A float's bits: zeros, denormals, the largest numbers and everyday ones; no NaN or infinity.
  uint32_t FloatBits();

 private:
  uint64_t state_;
};

// The first of the big-endian words that differs, in words for the log; empty when they are all the same.
std::string FirstDifference(const char* what, const uint8_t* game, const uint8_t* native, uint32_t bytes);

// The flush mode both left; empty when it is the same.
std::string FlushDifference(const rex::ppc::FPSCRRegister& game, const rex::ppc::FPSCRRegister& native);

// The native version's own copy of an output on the scratch block, taken before either version runs. A margin on each
// side is compared too, so a write next to the output shows.
class NativeOutput {
 public:
  static constexpr uint32_t kMargin = 64;
  // Fills an output and its margins with a pattern, before the output's own contents go there.
  static void FillMargins(uint8_t* output, uint32_t bytes);

  NativeOutput(const uint8_t* game_output, uint32_t bytes);
  uint8_t* data() { return copy_.data() + kMargin; }
  std::string Difference() const;

 private:
  const uint8_t* game_;
  std::vector<uint8_t> copy_;
};

// Says when a report is due: a minute after the first call, then every ten minutes.
class ReportTimer {
 public:
  bool Due();

 private:
  std::atomic<int64_t> next_ns_{0};
};

int64_t NowNs();  // for timing native code

}  // namespace cod3::native
