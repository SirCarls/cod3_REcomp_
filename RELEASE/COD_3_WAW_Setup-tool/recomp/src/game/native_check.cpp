// cod3 - native_check.h's code.

#include "game/native_check.h"

#include <chrono>
#include <cstdio>
#include <cstring>

#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/native_guest_access.h"

namespace cod3::native {
namespace {

constexpr uint64_t kFirstCalls = 16;       // compared, of each version
constexpr uint64_t kThenOneIn = 2048;
constexpr uint32_t kPage = 0x1000;

thread_local bool t_comparing = false;

std::atomic<bool> g_block_taken{false};
uint32_t g_block = 0;       // allocated once and kept; only its holder looks at it
bool g_block_failed = false;

enum StartUpState : int { kNotRun, kRunning, kDone };
std::atomic<int> g_start_up{kNotRun};
StartUpCheck* g_first_check = nullptr;  // the files' checks, a list built before main()

uint32_t AllocateBlock(uint8_t* base) {
  auto* kernel = rex::system::kernel_state();
  auto* memory = kernel ? kernel->memory() : nullptr;
  if (!memory || memory->virtual_membase() != base) return 0;
  const uint32_t allocation = memory->SystemHeapAlloc(ScratchBlock::kSize + kPage);
  if (!allocation) return 0;
  const uint32_t block = (allocation + kPage - 1) & ~(kPage - 1);
  if (Plain(base, Range{block, uint64_t(block) + ScratchBlock::kSize})) return block;
  memory->SystemHeapFree(allocation);
  return 0;
}

}  // namespace

bool ComparingOnThisThread() { return t_comparing; }

ScratchBlock::ScratchBlock(uint8_t* base) {
  if (t_comparing || g_block_taken.exchange(true, std::memory_order_acquire)) return;
  if (!g_block && !g_block_failed) {
    g_block = AllocateBlock(base);
    g_block_failed = g_block == 0;
  }
  if (!g_block) {
    g_block_taken.store(false, std::memory_order_release);
    return;
  }
  address_ = g_block;
  t_comparing = true;
}

ScratchBlock::~ScratchBlock() {
  if (!address_) return;
  t_comparing = false;
  g_block_taken.store(false, std::memory_order_release);
}

void NativeVersion::FinishStartUp(int calls_compared, const std::string& difference) {
  start_up_calls_ = calls_compared;
  runs_.store(calls_compared > 0 && difference.empty(), std::memory_order_relaxed);
  if (difference.empty()) return;
  REXLOG_ERROR("cod3: native {}: {} differs from the game's own code ({}); it stays on the game's code", group_, name_,
               difference);
}

bool NativeVersion::CompareThisCall() {
  const uint64_t call = calls_.fetch_add(1, std::memory_order_relaxed);
  return Runs() && (compared_.load(std::memory_order_relaxed) < kFirstCalls || call % kThenOneIn == 0);
}

void NativeVersion::CompareResult(const Comparison& comparison) {
  if (!comparison.ran) return;
  const uint64_t compared = compared_.fetch_add(1, std::memory_order_relaxed) + 1;
  if (!comparison.difference.empty()) {
    if (runs_.exchange(false, std::memory_order_relaxed)) {
      REXLOG_ERROR("cod3: native {}: {} differs from the game's code in a call ({}); it runs the game's code from now "
                   "on",
                   group_, name_, comparison.difference);
    }
  } else if (compared == kFirstCalls) {
    REXLOG_INFO("cod3: native {} ({}): {} calls the same as the game's code", group_, name_, kFirstCalls);
  }
}

std::string NativeVersion::Counts() const {
  return std::string(name_) + " " + std::to_string(native_calls_.load()) + " (" + std::to_string(compared_.load()) +
         " compared)" + (Runs() ? "" : " OFF");
}

std::string NativeVersion::StartUp() const {
  return std::string(name_) + (Runs() ? " same (" : " OFF (") + std::to_string(start_up_calls_) + ")";
}

void LogStartUp(std::span<const NativeVersion> versions, const char* setting, int64_t started_ns) {
  std::string all;
  int running = 0;
  for (const NativeVersion& version : versions) {
    all += (all.empty() ? "" : ", ") + version.StartUp();
    running += version.Runs() ? 1 : 0;
  }
  REXLOG_INFO("cod3: native {} self-check ({:.1f} ms; versions and calls compared): {}; {} of {} now run as native "
              "code ({})",
              versions.front().group(), double(NowNs() - started_ns) / 1e6, all, running, versions.size(), setting);
}

std::string CallCounts(std::span<const NativeVersion> versions) {
  std::string all;
  for (const NativeVersion& version : versions) {
    if (version.Used()) all += (all.empty() ? "" : ", ") + version.Counts();
  }
  return all.empty() ? "none" : all;
}

std::string CountsByName(std::span<const char* const> names, std::span<const std::atomic<uint64_t>> counts) {
  std::string all;
  for (size_t i = 0; i < names.size(); ++i) {
    const uint64_t count = counts[i].load(std::memory_order_relaxed);
    if (count) all += std::string(all.empty() ? "" : ", ") + names[i] + " " + std::to_string(count);
  }
  return all;
}

StartUpCheck::StartUpCheck(Run run) : run_(run), next_(g_first_check) { g_first_check = this; }

bool StartUpCheck::AllDone(PPCContext& ctx, uint8_t* base) {
  if (g_start_up.load(std::memory_order_acquire) == kDone) return true;
  int not_run = kNotRun;
  if (!g_start_up.compare_exchange_strong(not_run, kRunning, std::memory_order_acq_rel)) return not_run == kDone;
  {
    const ScratchBlock scratch(base);
    if (scratch) {
      const KeepFloatState keep(ctx);
      for (StartUpCheck* check = g_first_check; check; check = check->next_) check->run_(ctx, base, scratch.address());
    } else {
      REXLOG_WARN("cod3: FMOD's native versions stay off: no guest memory to compare them with the game's code on");
    }
  }
  g_start_up.store(kDone, std::memory_order_release);
  return true;
}

bool FlushIsOn(const rex::ppc::FPSCRRegister& state) {
  constexpr uint32_t kFlush = uint32_t(rex::ppc::FPSCRRegister::FlushMask);
  return (state.csr & kFlush) == kFlush;
}

void SetFlush(rex::ppc::FPSCRRegister& state, bool on) {
  // The mode is only switched when the copy says it differs, so the copy must be true first.
  state.loadFromHost();
  if (on) state.enableFlushMode();
  else state.disableFlushMode();
}

uint64_t Random::Next() {
  state_ ^= state_ << 13;
  state_ ^= state_ >> 7;
  state_ ^= state_ << 17;
  return state_;
}

uint32_t Random::FloatBits() {
  const uint32_t sign = OneIn(2) ? 0x80000000u : 0u;
  switch (Below(10)) {
    case 0: return sign;                                                        // zero
    case 1: return sign | (Below(0x7FFFFF) + 1);                                // a denormal
    case 2: return sign | ((1u + Below(0xFE)) << 23) | Below(0x800000);         // any size
    case 3: return sign | (0x7F000000u + Below(0x7FFFFF));                      // near the largest
    default: return BitsOf(float(int32_t(Below(2000001)) - 1000000) / 1.0e6f);  // from -1 to 1
  }
}

std::string FirstDifference(const char* what, const uint8_t* game, const uint8_t* native, uint32_t bytes) {
  if (std::memcmp(game, native, bytes) == 0) return {};
  uint32_t at = 0;
  while (at + 4 < bytes && LoadWord(game + at) == LoadWord(native + at)) at += 4;
  char text[160];
  std::snprintf(text, sizeof(text), "%s, word %u: the game's code 0x%08X, native 0x%08X", what, at / 4,
                LoadWord(game + at), LoadWord(native + at));
  return text;
}

std::string FlushDifference(const rex::ppc::FPSCRRegister& game, const rex::ppc::FPSCRRegister& native) {
  return FlushIsOn(game) == FlushIsOn(native) ? "" : "the flush left on or off";
}

void NativeOutput::FillMargins(uint8_t* output, uint32_t bytes) {
  uint8_t* area = output - kMargin;
  for (uint32_t i = 0; i < bytes + 2 * kMargin; ++i) area[i] = uint8_t(0xA5 ^ i);
}

NativeOutput::NativeOutput(const uint8_t* game_output, uint32_t bytes)
    : game_(game_output - kMargin), copy_(game_, game_ + bytes + 2 * kMargin) {}

std::string NativeOutput::Difference() const {
  return FirstDifference("the output from 16 words before it", game_, copy_.data(), uint32_t(copy_.size()));
}

bool ReportTimer::Due() {
  constexpr int64_t kSecond = 1'000'000'000;
  const int64_t now = NowNs();
  int64_t next = next_ns_.load(std::memory_order_relaxed);
  if (now < next) return false;
  const int64_t wait = next == 0 ? 60 * kSecond : 600 * kSecond;
  return next_ns_.compare_exchange_strong(next, now + wait, std::memory_order_relaxed) && next != 0;
}

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace cod3::native
