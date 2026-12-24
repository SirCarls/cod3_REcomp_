// Shared by every Xbox 360 title's port (CoD3, CoD2, CoD4, World at War, Black Ops, Classic) - [native-convert] 2026-12-15
// One class for what each of CoD3's native1201 group files repeats by hand (trivial_native.cpp, small_native.cpp, ...):
// the staged switch, the SDK fallback, the per-import counters and the report line.
//
// A group is a set of imports that become native together. Life of a group, the same in every title:
//   stage 0  drafted, switch <title>_native_<group> default OFF  -> every call runs the SDK's body, counted
//   stage 1  switch default ON after the proof rows pass          -> every call runs the native body, counted
//   stage 2  delete diff: IW_NATIVE_GROUP_FINAL defined           -> no switch, no SDK fallback; the emulated import is gone
// The title name comes from the build (-DIW_TITLE=waw); nothing in a group file names a game.
//
// Usage (one .cpp per group, in recomp/src/x360_native/):
//   IW_NATIVE_GROUP(trivial, "Constant-returning kernel imports as native code", "KeLockL2", "KeUnlockL2");
//   REX_IMPORT_OVERRIDE_RAW(KeLockL2) { IW_NATIVE_OR_SDK(0); ctx.r3.u64 = 0; }
//   REX_IMPORT_OVERRIDE_RAW(KeUnlockL2) { IW_NATIVE_OR_SDK(1); }
// The index is the import's position in the IW_NATIVE_GROUP list.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/import_override.h>
#include <rex/logging.h>

#ifndef IW_TITLE
#error "IW_TITLE is not set: add target_compile_definitions(<target> PRIVATE IW_TITLE=<title>) (cod3, cod3mp, waw, ...)"
#endif
#define IW_CAT2_(a, b) a##b
#define IW_CAT2(a, b) IW_CAT2_(a, b)
#define IW_STR_(x) #x
#define IW_STR(x) IW_STR_(x)
#define IW_TITLE_STR IW_STR(IW_TITLE)

namespace iw::x360 {

// Reports run at exit in a list made at the first native-group call, so it is destroyed before the logger.
inline void ReportAtExit(std::function<void()> f) {
  struct List {
    std::mutex m;
    std::vector<std::function<void()>> v;
    ~List() { for (auto& f : v) f(); }
  };
  static List list;
  std::lock_guard lock(list.m);
  list.v.push_back(std::move(f));
}

template <size_t N> class NativeGroup {
 public:
  constexpr NativeGroup(const char* group, std::array<const char*, N> names) : group_(group), names_(names) {}

  // True: answer the call natively. False: the caller must run Sdk(i, ...). Counted either way.
  bool Enter(size_t i, bool switch_on) {
    Init(switch_on);
#ifdef IW_NATIVE_GROUP_FINAL
    native_[i].fetch_add(1, std::memory_order_relaxed);
    return true;
#else
    (on_ ? native_ : sdk_)[i].fetch_add(1, std::memory_order_relaxed);
    return on_;
#endif
  }
  void Sdk(size_t i, PPCContext& ctx, uint8_t* base) { original_[i](ctx, base); }

  // An input the native body does not cover (an id, a flag, a size). Counted, logged once per import; the caller then
  // answers with the SDK's own status for that case. A group with any miss in its proof rows does not move a stage.
  void Miss(size_t i, uint32_t what) {
    if (miss_[i].fetch_add(1, std::memory_order_relaxed) == 0)
      REXLOG_ERROR("{}_native_{}: {} got an input the native body does not cover ({:#x}) [native-convert]",
                   IW_TITLE_STR, group_, names_[i], what);
  }
  void Report(const char* when) const {
    uint64_t n = 0, s = 0, m = 0;
    for (size_t i = 0; i < N; ++i) { n += native_[i].load(); s += sdk_[i].load(); m += miss_[i].load(); }
    REXLOG_INFO("{}_native_{} report ({}): native {} SDK {} uncovered {} calls [native-convert]", IW_TITLE_STR, group_,
                when, n, s, m);
    for (size_t i = 0; i < N; ++i)
      if (native_[i].load() | sdk_[i].load() | miss_[i].load())
        REXLOG_INFO("  {}: native {} SDK {} uncovered {}", names_[i], native_[i].load(), sdk_[i].load(),
                    miss_[i].load());
  }
  uint64_t native_calls(size_t i) const { return native_[i].load(); }
  uint64_t sdk_calls(size_t i) const { return sdk_[i].load(); }
  uint64_t misses(size_t i) const { return miss_[i].load(); }

 private:
  void Init(bool switch_on) {
    // Read once, at the first call (after the logger and the cvars exist): restart-only by construction.
    std::call_once(once_, [&] {
      on_ = switch_on;
#ifndef IW_NATIVE_GROUP_FINAL
      for (size_t i = 0; i < N; ++i) original_[i] = rex::ppc::GetImportOriginal(names_[i]);
#endif
      REXLOG_INFO("{}_native_{}: {} imports run as {} code [native-convert]", IW_TITLE_STR, group_, N,
                  on_ ? "native" : "the SDK's");
      ReportAtExit([this] { Report("at exit"); });
    });
  }
  std::once_flag once_;
  const char* group_;
  std::array<const char*, N> names_;
  std::array<PPCFunc*, N> original_{};
  bool on_ = false;
  std::array<std::atomic<uint64_t>, N> native_{}, sdk_{}, miss_{};
};
template <size_t N> NativeGroup(const char*, std::array<const char*, N>) -> NativeGroup<N>;

}  // namespace iw::x360

// One more macro level so the SDK's cvar macros see the pasted name, not the paste expression.
#define IW_REXCVAR_BOOL(name, def, cat, help) REXCVAR_DEFINE_BOOL(name, def, cat, help)
#define IW_REXCVAR_GET(name) REXCVAR_GET(name)
// Defines the group's switch (<title>_native_<group>, restart-only, default OFF until stage 1) and its one object.
#ifdef IW_NATIVE_GROUP_FINAL
#define IW_NATIVE_GROUP(group, help, ...)                                                    \
  namespace {                                                                                \
  iw::x360::NativeGroup g_native_group{#group, std::to_array<const char*>({__VA_ARGS__})};   \
  [[maybe_unused]] inline bool NativeGroupSwitch() { return true; }                          \
  }
#define IW_NATIVE_OR_SDK(i) (void)ctx, (void)base, (void)g_native_group.Enter((i), true)
#else
#ifndef IW_NATIVE_GROUP_DEFAULT
#define IW_NATIVE_GROUP_DEFAULT false
#endif
#define IW_NATIVE_GROUP(group, help, ...)                                                               \
  IW_REXCVAR_BOOL(IW_CAT2(IW_TITLE, _native_##group), IW_NATIVE_GROUP_DEFAULT, IW_TITLE_STR "/Native", help) \
      .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);                                               \
  namespace {                                                                                           \
  iw::x360::NativeGroup g_native_group{#group, std::to_array<const char*>({__VA_ARGS__})};              \
  inline bool NativeGroupSwitch() { return IW_REXCVAR_GET(IW_CAT2(IW_TITLE, _native_##group)); }           \
  }
#define IW_NATIVE_OR_SDK(i)                                         \
  (void)ctx, (void)base;                                            \
  if (!g_native_group.Enter((i), NativeGroupSwitch())) return g_native_group.Sdk((i), ctx, base)
#endif
#define IW_NATIVE_MISS(i, what) g_native_group.Miss((i), static_cast<uint32_t>(what))
