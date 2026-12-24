// cod3 - [native1201] 2026-12-01 captures of real calls for the native rewrites (see native_capture.h).

#include "game/native_capture.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>

#include "game/diagnostics.h"

REXCVAR_DEFINE_STRING(cod3_native_capture, "", "cod3/Performance",
                      "Testing: \"<function>:<N>:<K>\" saves every N-th call of a native rewrite (qsort, grass, "
                      "addmesh, blend, cofactor), at most K, with every byte it reads, to "
                      "userdata/logs/native-capture-<function>-<program>.bin for the off-line replay (empty: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::native_capture {
namespace {

constexpr const char* kName[kFuncCount] = {"qsort", "grass", "addmesh", "blend", "cofactor"};
#if defined(COD3_MP)
constexpr uint32_t kProgram = 1;
constexpr const char* kProgramName = "cod3mp";
#else
constexpr uint32_t kProgram = 0;
constexpr const char* kProgramName = "cod3";
#endif
#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && defined(REX_ARCH_ARM64))
constexpr uint32_t kHighViewOffset = 0x1000;
#else
constexpr uint32_t kHighViewOffset = 0;
#endif

struct Setting {
  std::string text;  // the cvar as last parsed
  int func = -1;
  uint64_t every = 0, cap = 0;
};

std::mutex g_lock;  // the setting, the counters, the files
Setting g_setting;
std::atomic<int> g_func{-1};  // the function being captured (-1: off), read lock-free by Want()
uint64_t g_calls = 0, g_saved = 0;
std::FILE* g_file = nullptr;

void Parse() {
  const std::string text = REXCVAR_GET(cod3_native_capture);
  if (text == g_setting.text) return;
  g_setting = Setting{text};
  g_calls = g_saved = 0;
  if (g_file) {
    std::fclose(g_file);
    g_file = nullptr;
  }
  const size_t c1 = text.find(':'), c2 = c1 == std::string::npos ? c1 : text.find(':', c1 + 1);
  if (c2 != std::string::npos) {
    const std::string name = text.substr(0, c1);
    for (int f = 0; f < kFuncCount; ++f)
      if (name == kName[f]) g_setting.func = f;
    g_setting.every = std::strtoull(text.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 10);
    g_setting.cap = std::strtoull(text.substr(c2 + 1).c_str(), nullptr, 10);
  }
  if (g_setting.func < 0 || g_setting.every == 0 || g_setting.cap == 0) {
    if (!text.empty()) REXLOG_WARN("cod3: cod3_native_capture \"{}\" not understood (\"<function>:<N>:<K>\")", text);
    g_setting.func = -1;
  }
  g_func.store(g_setting.func, std::memory_order_relaxed);
}

void Put32(std::vector<uint8_t>& out, uint32_t v) {
  const uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};  // little-endian file
  out.insert(out.end(), b, b + 4);
}

}  // namespace

bool Want(Func f) {
  // The cvar is re-read once per call of a captured function only; off costs this load and a compare. A change
  // of the cvar is noticed at the next call of the function that was set (or of any, once it is set).
  static std::atomic<uint64_t> poll{0};
  const int now = g_func.load(std::memory_order_relaxed);
  if (now != int(f) && (poll.fetch_add(1, std::memory_order_relaxed) & 0xFFFF) != 0) return false;
  std::lock_guard<std::mutex> lock(g_lock);
  Parse();
  if (g_setting.func != int(f) || g_saved >= g_setting.cap) return false;
  if (g_calls++ % g_setting.every != 0) return false;
  ++g_saved;
  return true;
}

struct Record::Impl {
  Func func;
  uint8_t* base;
  std::vector<uint8_t> bytes;
  uint32_t segments = 0;
};

Record::Record(Func f, const PPCContext& ctx, uint8_t* base) : impl_(new Impl{f, base, {}}) {
  auto& b = impl_->bytes;
  b.insert(b.end(), {'C', '3', 'N', 'C'});
  Put32(b, 1);
  Put32(b, f);
  Put32(b, kProgram);
  for (const uint32_t r : {ctx.r1.u32, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32}) Put32(b, r);
  uint64_t f1;
  std::memcpy(&f1, &ctx.f1.f64, 8);
  Put32(b, uint32_t(f1));
  Put32(b, uint32_t(f1 >> 32));
  Put32(b, (const_cast<PPCContext&>(ctx).fpscr.getcsr() & PPCFPSCRRegister::FlushMask) ? 1u : 0u);
  Put32(b, 0);  // segments, filled in when written
}

void Record::Add(uint32_t addr, uint32_t len) {
  if (len == 0 || uint64_t(addr) + len > 0x100000000ull) return;
  auto& b = impl_->bytes;
  Put32(b, addr);
  Put32(b, len);
  const uint8_t* p = impl_->base + addr + (addr >= 0xE0000000u ? kHighViewOffset : 0u);
  b.insert(b.end(), p, p + len);
  ++impl_->segments;
}

Record::~Record() {
  auto& b = impl_->bytes;
  const uint32_t n = impl_->segments;
  const size_t at = 4 + 4 * 3 + 4 * 6 + 8 + 4;
  for (int k = 0; k < 4; ++k) b[at + k] = uint8_t(n >> (8 * k));
  {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!g_file) {
      const std::filesystem::path path = cod3::diag::LogsDir() / (std::string("native-capture-") +
                                                                  kName[impl_->func] + "-" + kProgramName + ".bin");
      g_file = std::fopen(path.string().c_str(), "wb");
      if (g_file) REXLOG_INFO("cod3: native captures go to {}", path.string());
    }
    if (g_file) {
      std::fwrite(b.data(), 1, b.size(), g_file);
      std::fflush(g_file);
    }
  }
  delete impl_;
}

}  // namespace cod3::native_capture
