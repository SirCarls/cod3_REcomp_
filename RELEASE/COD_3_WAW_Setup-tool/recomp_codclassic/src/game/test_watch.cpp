// codclassic - tests: find who writes a guest word. [codclassic] 2026-12-08
//
// Tests only, off by default, Linux only:
//   codclassic_debug_watch  a guest address in hex ("8A0416C4"). Once the word there is non-zero, the host page
//                           holding it is made read-only; a write anywhere in that page stops in the handler below,
//                           which logs the writing host function when the write lands within 16 bytes of the word,
//                           lets that write through and arms the page again at the next controller read. Every
//                           change of the word's value is logged too, with the time.
// Run r3 (2026-12-08) ended in x360shared.xdl calling the cvar callback the program gave it (ordinal 1, stored at
// 0x8A0416C4 = 0x8207F8C8) after the word had become 0x40101910. Only one instruction in the module stores there,
// so something else overwrites it; this finds the writer instead of guessing.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_STRING(codclassic_debug_watch, "", "codclassic/Debug",
                      "Tests (Linux): a guest address in hex whose writers are logged");

#if defined(__linux__)
#include <dlfcn.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#include "guest_addr.h"  // (same folder: this file is also built into the game modules)

namespace {

constexpr uintptr_t kPage = 4096;
bool g_parsed = false;
uint32_t g_guest = 0;
uint8_t* g_word = nullptr;              // host address of the watched word
std::atomic<uintptr_t> g_page{0};       // host page, or 0 before arming
std::atomic<bool> g_armed{false};
uint32_t g_last = 0;
bool g_installed = false;
struct sigaction g_previous {};
std::chrono::steady_clock::time_point g_start;

uint32_t LoadBE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

void Handler(int sig, siginfo_t* info, void* context) {
  const uintptr_t page = g_page.load(std::memory_order_relaxed);
  const uintptr_t fault = reinterpret_cast<uintptr_t>(info->si_addr);
  if (page != 0 && fault >= page && fault < page + kPage && g_armed.load(std::memory_order_relaxed)) {
    const uintptr_t word = reinterpret_cast<uintptr_t>(g_word);
    if (fault + 16 >= word && fault < word + 20) {
      auto* uc = static_cast<ucontext_t*>(context);
      const auto pc = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
      Dl_info dl{};
      const char* name = "?";
      uintptr_t offset = 0;
      if (dladdr(reinterpret_cast<void*>(pc), &dl) && dl.dli_sname) {
        name = dl.dli_sname;
        offset = pc - reinterpret_cast<uintptr_t>(dl.dli_saddr);
      }
      char line[512];
      const int n = std::snprintf(line, sizeof(line),
                                  "codclassic: watch: write to guest 0x%08X+%d by %s+0x%lx (%s), value before %08X\n",
                                  g_guest, int(fault - word), name, static_cast<unsigned long>(offset),
                                  dl.dli_fname ? dl.dli_fname : "?", LoadBE32(g_word));
      if (n > 0) (void)!write(2, line, size_t(n));
    }
    g_armed.store(false, std::memory_order_relaxed);
    mprotect(reinterpret_cast<void*>(page), kPage, PROT_READ | PROT_WRITE);
    return;
  }
  // Not ours: hand it on as if this handler weren't there.
  if (g_previous.sa_flags & SA_SIGINFO) {
    if (g_previous.sa_sigaction) return g_previous.sa_sigaction(sig, info, context);
  } else if (g_previous.sa_handler != SIG_DFL && g_previous.sa_handler != SIG_IGN) {
    return g_previous.sa_handler(sig);
  }
  signal(sig, SIG_DFL);
  raise(sig);
}

}  // namespace

// Called from the controller read (test_pad.cpp), on the game's main thread, once a frame.
void CodclassicDebugWatchPoll(uint8_t* base) {
  if (!g_parsed) {
    g_parsed = true;
    g_start = std::chrono::steady_clock::now();
    const std::string text = REXCVAR_GET(codclassic_debug_watch);
    if (!text.empty()) {
      g_guest = static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 16));
      g_word = codclassic::guest::At(base, g_guest);
      REXLOG_INFO("codclassic: watch: guest 0x{:08X} (host {})", g_guest, static_cast<void*>(g_word));
    }
  }
  if (g_word == nullptr) return;
  const uint32_t value = LoadBE32(g_word);
  if (value != g_last) {
    const double at = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    REXLOG_INFO("codclassic: watch: guest 0x{:08X} is {:08X} (was {:08X}) at {:.2f} s", g_guest, value, g_last,
                at);
    g_last = value;
  }
  if (value == 0) return;
  if (!g_installed) {
    g_installed = true;
    struct sigaction action {};
    action.sa_sigaction = Handler;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, &g_previous);
    g_page.store(reinterpret_cast<uintptr_t>(g_word) & ~(kPage - 1), std::memory_order_relaxed);
  }
  if (!g_armed.load(std::memory_order_relaxed)) {
    g_armed.store(true, std::memory_order_relaxed);
    mprotect(reinterpret_cast<void*>(g_page.load(std::memory_order_relaxed)), kPage, PROT_READ);
  }
}

#else
void CodclassicDebugWatchPoll(uint8_t*) {}
#endif
