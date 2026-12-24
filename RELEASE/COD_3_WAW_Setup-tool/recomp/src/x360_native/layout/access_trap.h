// [native-layout] 2026-12-15 DRAFT, Linux x86-64 analysis builds only (never shipped, never on by default).
//
// iw::layout::AccessTrap: the dynamic half of the accessor census. After a type's assets are loaded and converted,
// its guest pages are protected; every guest access then faults once, the handler records the host instruction
// address (mapped to the generated guest function by the caller's table), opens the page, single-steps the one
// instruction (x86 trap flag) and closes the page again. A function the static scan missed shows up here, so no
// guest copy is ever dropped on the static scan alone. Cost is a fault per access: analysis runs only, one level.
//
// Limits stated plainly: pages are 4 KB, so neighbours sharing a page are trapped too (the record keeps the fault
// address; the report filters by the asset ranges). While one thread has a page open for its single step, another
// thread's access to that page is not seen, so counts are a lower bound: a function is listed if any of its accesses
// faulted. Run the analysis long enough (a whole level) and treat the static scan as the primary list. Not async-signal-safe beyond what is used here (mprotect,
// atomics). Linux only (ucontext REG_RIP/REG_EFL); Wine and Windows use the static scan plus the difftest.
#pragma once

#if defined(__linux__) && defined(__x86_64__)
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstring>

namespace iw::layout {

class AccessTrap {
 public:
  struct Hit { uintptr_t rip; uintptr_t addr; };
  static constexpr size_t kMaxRanges = 64, kRing = 1 << 16;

  static AccessTrap& Get() { static AccessTrap t; return t; }

  // Protects [p, p+n) rounded out to pages. prot_reads=false traps writes only.
  bool Add(void* p, size_t n, bool prot_reads) {
    size_t i = count_.load();
    if (i >= kMaxRanges) return false;
    uintptr_t pg = PageSize();
    uintptr_t lo = reinterpret_cast<uintptr_t>(p) & ~(pg - 1);
    uintptr_t hi = (reinterpret_cast<uintptr_t>(p) + n + pg - 1) & ~(pg - 1);
    ranges_[i] = {lo, hi, prot_reads ? PROT_NONE : PROT_READ};
    count_.store(i + 1);
    Install();
    return mprotect(reinterpret_cast<void*>(lo), hi - lo, ranges_[i].prot) == 0;
  }
  void Clear() {
    size_t n = count_.exchange(0);
    for (size_t i = 0; i < n; ++i)
      mprotect(reinterpret_cast<void*>(ranges_[i].lo), ranges_[i].hi - ranges_[i].lo, PROT_READ | PROT_WRITE);
  }
  size_t hits() const { return head_.load(); }
  Hit hit(size_t i) const { return ring_[i % kRing]; }

 private:
  struct Range { uintptr_t lo, hi; int prot; };
  static uintptr_t PageSize() { static uintptr_t p = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE)); return p; }

  void Install() {
    bool expected = false;
    if (!installed_.compare_exchange_strong(expected, true)) return;
    struct sigaction sa;
    std::memset(&sa, 0, sizeof sa);
    sa.sa_flags = SA_SIGINFO;
    sa.sa_sigaction = &AccessTrap::OnSegv;
    sigaction(SIGSEGV, &sa, &old_segv_);
    sa.sa_sigaction = &AccessTrap::OnTrap;
    sigaction(SIGTRAP, &sa, &old_trap_);
  }
  const Range* Find(uintptr_t a) const {
    size_t n = count_.load();
    for (size_t i = 0; i < n; ++i)
      if (a >= ranges_[i].lo && a < ranges_[i].hi) return &ranges_[i];
    return nullptr;
  }
  static void OnSegv(int sig, siginfo_t* si, void* ctx) {
    AccessTrap& t = Get();
    uintptr_t a = reinterpret_cast<uintptr_t>(si->si_addr);
    const Range* r = t.Find(a);
    if (!r) { Chain(t.old_segv_, sig, si, ctx); return; }
    auto* uc = static_cast<ucontext_t*>(ctx);
    size_t k = t.head_.fetch_add(1);
    t.ring_[k % kRing] = {static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]), a};
    uintptr_t pg = a & ~(PageSize() - 1);
    pending_page_ = pg;
    pending_prot_ = r->prot;
    mprotect(reinterpret_cast<void*>(pg), PageSize(), PROT_READ | PROT_WRITE);
    uc->uc_mcontext.gregs[REG_EFL] |= 0x100;  // trap flag: one instruction, then OnTrap
  }
  static void OnTrap(int sig, siginfo_t* si, void* ctx) {
    if (!pending_page_) { Chain(Get().old_trap_, sig, si, ctx); return; }
    auto* uc = static_cast<ucontext_t*>(ctx);
    mprotect(reinterpret_cast<void*>(pending_page_), PageSize(), pending_prot_);
    pending_page_ = 0;
    uc->uc_mcontext.gregs[REG_EFL] &= ~0x100LL;
  }
  static void Chain(const struct sigaction& o, int sig, siginfo_t* si, void* ctx) {
    if (o.sa_flags & SA_SIGINFO) { if (o.sa_sigaction) o.sa_sigaction(sig, si, ctx); return; }
    if (o.sa_handler == SIG_IGN) return;
    if (o.sa_handler == SIG_DFL) { signal(sig, SIG_DFL); raise(sig); return; }
    o.sa_handler(sig);
  }

  Range ranges_[kMaxRanges] = {};
  std::atomic<size_t> count_{0};
  Hit ring_[kRing] = {};
  std::atomic<size_t> head_{0};
  std::atomic<bool> installed_{false};
  struct sigaction old_segv_ {}, old_trap_ {};
  static inline thread_local uintptr_t pending_page_ = 0;
  static inline thread_local int pending_prot_ = 0;
};

}  // namespace iw::layout
#endif
