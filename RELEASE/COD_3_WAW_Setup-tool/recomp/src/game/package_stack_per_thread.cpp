// cod3 and cod3mp - each thread keeps its own stack of current asset packages.
//
// The game's assets (textures, shaders, animations, models) lie in packages, each with a directory of names. While a
// thread loads or looks for an asset, the package on top of its stack is the one it works in; with an empty stack it
// searches every package. The package manager has six such stacks, and 0x82454678 (cod3mp 0x8246F0F8) gives the calling
// thread its own: the one marked with the thread's number, or else the first empty one, which it marks.
//
// An empty stack is not a free one: its owner may be about to use it again. The loader's stack is empty between two
// assets. When a job's thread takes that stack at the moment the loader puts its package on it, two things go wrong:
//   - the loader finds its number gone and gets another, empty stack. The asset it loads then belongs to no package,
//     and its name is never entered in a directory. Whoever looks for it later gets the game's stand-in or nothing.
//   - the job's thread keeps the loader's package on its stack, and never finds what lies in another package.
// Nothing guards the marks either (no lock), and a seventh thread would get memory in front of the first stack. The
// console has the same mistake, but its threads run on fixed cores and seldom meet there.
//
// The fix: a stack belongs to one thread for good, and there are as many as threads that ask. Everything else about
// them stays the game's: the layout, putting packages on and taking them off.

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_package_stack_per_thread, true, "cod3/Game",
                    "Each thread keeps its own stack of current asset packages, so no asset gets lost while a level "
                    "loads. Off: as on the console, where two threads can take the same one")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_package_stack_pause_ms, 0, "cod3",
                     "Testing, with cod3_package_stack_per_thread off: a thread that takes another's empty stack marks "
                     "it once that one uses it again, or after this many milliseconds; the log tells of every one taken")
    .range(0, 1000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace guest = cod3::guest;

// One stack as the game's code uses it: packages from +0, how many are on it at +0x200.
struct PackageStack {
  static constexpr uint32_t kCount = 0x200;
  static constexpr uint32_t kSize = 0x204;

  static uint32_t Count(uint8_t* base, uint32_t stack) { return guest::ReadU32(base, stack + kCount); }
};

// The stacks of the fix: one for each thread that has asked a package manager for one. They stay until the program
// ends, because nothing tells when a thread has no more use for its stack.
class StacksByThread {
 public:
  // 0: there is no memory for a new one.
  uint32_t Of(uint8_t* base, uint32_t manager, uint32_t thread) {
    const std::lock_guard<std::mutex> lock(mutex_);
    uint32_t& stack = stacks_[{manager, thread}];
    if (stack == 0) stack = MakeEmpty(base);
    return stack;
  }

 private:
  static uint32_t MakeEmpty(uint8_t* base) {
    const uint32_t stack = rex::system::kernel_state()->memory()->SystemHeapAlloc(PackageStack::kSize);
    if (stack != 0) guest::WriteU32(base, stack + PackageStack::kCount, 0);
    return stack;
  }

  std::mutex mutex_;
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> stacks_;
};

// For tests: the game's own six stacks, given out as the game does, but with the moment between "it is empty" and "it
// is mine" drawn out until the owner uses the stack again; and telling of every stack taken.
class SlowGameStacks {
 public:
  SlowGameStacks(uint8_t* base, uint32_t manager) : base_(base), manager_(manager) {}

  // 0: all six are in use by other threads.
  uint32_t Of(uint32_t thread, int longest_ms) const {
    int empty = kNone;
    for (int i = 0; i < kStacks; ++i) {
      if (guest::ReadU32(base_, Mark(i)) == thread) return Stack(i);
      if (empty == kNone && PackageStack::Count(base_, Stack(i)) == 0) empty = i;
    }
    if (empty == kNone) return 0;
    const uint32_t owner = guest::ReadU32(base_, Mark(empty));
    if (owner != 0) WaitForUse(empty, longest_ms);
    const uint32_t count = PackageStack::Count(base_, Stack(empty));
    REXLOG_INFO("cod3: package stacks: thread {:#x} takes stack {}, marked {:#x}, {} packages on it (the last: {})",
                thread, empty, owner, count, count != 0 ? guest::ReadS32(base_, Stack(empty) + 4 * (count - 1)) : -1);
    guest::WriteU32(base_, Mark(empty), thread);
    return Stack(empty);
  }

 private:
  static constexpr int kStacks = 6;
  static constexpr int kNone = -1;
#if defined(COD3_MP)
  static constexpr uint32_t kFirstMark = 0x4380;
#else
  static constexpr uint32_t kFirstMark = 0x4388;
#endif
  static constexpr uint32_t kDistance = 0x208;  // a mark (the thread's number), then the stack

  void WaitForUse(int i, int longest_ms) const {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(longest_ms);
    while (PackageStack::Count(base_, Stack(i)) == 0 && std::chrono::steady_clock::now() < until) {
      std::this_thread::yield();
    }
  }

  uint32_t Mark(int i) const { return manager_ + kFirstMark + kDistance * static_cast<uint32_t>(i); }
  uint32_t Stack(int i) const { return Mark(i) + 4; }

  uint8_t* base_;  // the game's memory
  uint32_t manager_;
};

// The stack for this thread. 0: the game's own code is to give it one.
uint32_t StackFor(uint8_t* base, uint32_t manager, uint32_t thread) {
  static StacksByThread stacks;
  if (REXCVAR_GET(cod3_package_stack_per_thread)) return stacks.Of(base, manager, thread);
  const int longest_ms = REXCVAR_GET(cod3_test_package_stack_pause_ms);
  return longest_ms == 0 ? 0 : SlowGameStacks(base, manager).Of(thread, longest_ms);
}

}  // namespace

// 0x82454678 (cod3mp 0x8246F0F8)(package manager): the calling thread's stack of current packages.
// 0x823438C8 (cod3mp 0x823129D0): the calling thread's number.
#if defined(COD3_MP)
#define THREAD_NUMBER __imp__sub_823129D0
#define GAMES_OWN __imp__sub_8246F0F8
REX_EXTERN(__imp__sub_823129D0);
REX_EXTERN(__imp__sub_8246F0F8);
REX_HOOK_RAW(sub_8246F0F8) {
#else
#define THREAD_NUMBER __imp__sub_823438C8
#define GAMES_OWN __imp__sub_82454678
REX_EXTERN(__imp__sub_823438C8);
REX_EXTERN(__imp__sub_82454678);
REX_HOOK_RAW(sub_82454678) {
#endif
  const uint32_t manager = ctx.r3.u32;
  THREAD_NUMBER(ctx, base);
  const uint32_t stack = StackFor(base, manager, ctx.r3.u32);
  if (stack != 0) {
    ctx.r3.u64 = stack;
    return;
  }
  ctx.r3.u64 = manager;
  GAMES_OWN(ctx, base);
}
