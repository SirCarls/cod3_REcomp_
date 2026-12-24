// cod3 - [acct2-bro] 2026-11-05 NGL census (the campaign and cod3mp): what the game's NGL
// library draws, counted while the GPU emulation keeps drawing it. The first step of CoD3's native renderer at NGL's
// level, built the way Big Red One's is (owner 2026-11-05 09:11: "NGL renderer, BRO's way"; the plan is
// dev/agents/acct2-bro/COD3-NGL-PLAN.md).
//
// Off by default (cod3_debug_ngl_census, a test switch). Every hook calls the game's own function unchanged and writes
// nothing to guest memory. What it logs:
//   - every 10 s: frames (nglListSend calls), and per frame the mesh sections drawn and texture binds; then the
//     sections per frame for each material class (the class is the draw function the call came from);
//   - the first time each vertex layout is drawn (at most 64): the class and the layout's first 64 bytes;
//   - the first 48 textures bound: the NGL texture's first 64 bytes and its Direct3D texture's first 64 bytes;
//   - every 10 s: Direct3D's two draw calls per frame by the call site they came from (the 16 busiest), to find what
//     draws the world (census run 1: nglDrawMeshSection draws only about 14 sections a frame in forest, the sky and
//     effects; the rust-renderer notes count about 890 indexed draws a frame);
//   - the generic surface path (census run 2: 0x82143F70 makes 710-840 of those draws in forest): passes a frame, and
//     the first 40 shader states seen with the semantic codes of their parameters, and each new vertex layout there.
//
// Campaign addresses (dev/bro-decomp/cod3_xcheck/ngl_pairs.tsv and material_draws.txt; rust-renderer's
// NOTES-game-side.md; cod3mp's in mp/config/campaign_map.tsv, nglListSend's 0x82156B28):
//   0x8213DAA0 nglListSend: the frame's list goes to the render job (main thread, once a frame)
//   0x8213C9F8 nglDrawMeshSection(surface), on the render job's thread: vertex buffer +0x40, layout pointer +0x60
//              (its first word is the vertex size), index buffer +0x50
//   0x8213EB90 nglSetTexture(stage, texture), on the render job's thread: animated when texture +0x18 & 4; the
//              Direct3D texture at +0x14
//   0x822F3A28 Direct3D's indexed draw, 0x822F3620 its plain draw (the two nglDrawMeshSection ends with)
//   0x82142F20 (shader state, object, surface): called by the generic surface draw 0x82143F70 once per pass, before
//              its draws; it fills the state's parameters (a list from +0x34: +0x0C next, +0x10 a semantic code,
//              +0x14 where the value goes). 0x82143F70 itself is hooked by viewmodel_flip.cpp.
// The 2D lists aren't counted here: nglListAddQuad (0x8212AC58) and nglListAddString (0x82134F70) carry names in
// config/names.toml and ultrawide.cpp already hooks both; their counts come in step 3 from the scenes' own counters.
//
// [rexglue-native thread2] 2026-12-01 fix A phase 0 (thread2 flicker1130/FIX-A.md section 5), campaign only:
//   0x82142360 (object r3, place r4, block r6): the per-object model light, called by 0x82142F20. With
//              cod3_debug_model_light_parity N > 0, every Nth call is also made by the native port (model_light.cpp) on
//              the same live inputs just before the game's own call, and the two are compared byte for byte over the
//              bytes the game writes. cod3mp's twin (0x8215A118) is left out until it is diffed against the campaign's.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_set>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/addresses.h"  // [acct2-bro] side224: the render job's group
#include "game/post_effects.h"  // [rexglue-native thread2] 2026-12-01 P16 root: the menus' blur arms
#include "game/game_api.h"   // [acct2-bro] side224: WaitJobGroup
#include "game/guest.h"
#include "game/ngl_side.h"
#include "game/program.h"  // [rexglue-native thread2] 2026-12-08: COD3_ADDR for the render lock's depth
// [rexglue-native thread2] 2026-12-01 fix A phase 0: the model light's parity check; phase A2: the pass values'
// parity check, in both programs (pass_values.h has cod3mp's addresses, pinned from 0x8215ACD8: fixa-a2/A2.md)
#include "game/model_light.h"
#include "game/material_values.h"
#include "game/pass_values.h"
#include "game/render_job.h"

REXCVAR_DEFINE_BOOL(cod3_debug_ngl_census, false, "cod3/Debug",
                    "Log what the game's NGL library draws every 10 s (mesh sections per material class, vertex "
                    "layouts, textures); for the native renderer's work")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kSurfaceLayout = 0x60;
constexpr uint32_t kTextureDirect3D = 0x14;
constexpr uint32_t kDumpBytes = 64;

// [rexglue-native thread2] 2026-12-08 clocksweep batch 2, the Wine cod3mp start-up hang's root: the frame's caller
// (cod3mp 0x82417F78, from the core stacks; the campaign has the same lock pair) holds the render lock across
// nglListSend: acquire 0x8213D0C0 (cod3mp 0x82156148: KeWait on the handle at 0x8290F900 / 0x82A8CC44, then a depth
// count at 0x8290F934 / 0x82A8CC78), release 0x8213D120 (cod3mp 0x821561A8) when the count goes back to 0. The render
// job takes the same lock (cod3mp 0x821439B0 -> 0x82156148). The game's own wait for that job comes later in the frame,
// after the release. Batch 2 waited for the job inside the send, with the lock still held: when the main thread's
// help-run took the job it ran inline (the lock is recursive), but when a job worker took it, the worker blocked on the
// lock and the main thread on the job, for ever (thread2 t3-hang core stacks, 2026-12-08: Linux too with a 50 ms delay;
// Wine lost the race more often). So the wait goes where the game's lock is free: at the release that brings the depth
// to 0, or right after the send when the send ran without the lock (depth 0 there).
constexpr uint32_t kRenderLockDepth = COD3_ADDR(0x8290F934, 0x82A8CC78);  // u32: the render lock's depth count
thread_local bool t_same_list_pending = false;  // this thread sent a list whose native draw waits for its job
std::atomic<uint64_t> g_same_list_at_send{0}, g_same_list_at_release{0}, g_same_list_at_next_send{0},
    g_same_list_no_job{0};

void SayOnce(std::atomic<bool>& said, const char* text) {
  if (!said.exchange(true)) REXLOG_INFO("cod3: same list: {}", text);
}

// The list's render job done (none queued: nothing to wait for), then its native frame.
void DrawSameList(PPCContext& ctx, uint8_t* base) {
  t_same_list_pending = false;
  const uint32_t render_job_group = g::ReadU32(base, cod3::addr::live_video::kRenderJobGroup);
  if (render_job_group) {
    cod3::game::WaitJobGroup(ctx, base, render_job_group);
  } else {
    g_same_list_no_job.fetch_add(1, std::memory_order_relaxed);
    static std::atomic<bool> said{false};
    SayOnce(said, "a list was sent with no render job queued (counted; drawn without waiting)");
  }
  cod3::ngl_side::OnListSent(base);
  // The counts go to the log at 1, 2, 4 ... 1024 lists and then every 3600 (about a minute at 60 a second), so a
  // run's log shows where the draws happened without a line every frame.
  static std::atomic<uint64_t> drawn{0};
  const uint64_t n = drawn.fetch_add(1, std::memory_order_relaxed) + 1;
  if ((n <= 1024 && (n & (n - 1)) == 0) || n % 3600 == 0) {
    REXLOG_INFO("cod3: same list: {} drawn: {} at send, {} at release, {} at next send, {} with no job", n,
                g_same_list_at_send.load(std::memory_order_relaxed),
                g_same_list_at_release.load(std::memory_order_relaxed),
                g_same_list_at_next_send.load(std::memory_order_relaxed),
                g_same_list_no_job.load(std::memory_order_relaxed));
  }
}
constexpr double kReportSeconds = 10.0;
constexpr size_t kMaxLayouts = 64;
constexpr size_t kMaxTextures = 48;
constexpr size_t kMaxSites = 256;         // call sites of Direct3D's draws counted
constexpr size_t kSitesReported = 16;
constexpr size_t kMaxStates = 40;         // generic shader states described
constexpr int kMaxParameters = 48;        // parameters listed per state
constexpr uint32_t kStateParameters = 0x34;
constexpr uint32_t kParameterNext = 0x0C;
constexpr uint32_t kParameterSemantic = 0x10;

// Each material class's draw function, and its GetName, which follows the draw (so the draw ends there).
struct MaterialDraw {
  uint32_t draw;
  uint32_t end;
  const char* name;
};
#if defined(COD3_MP)
// cod3mp's: the pairs in dev/waw-decomp/cod3/cod3_relatives.tsv; the six it lacks (cdFlag's, cdGunSight's, cdGun's,
// cdPrelit's and cdBackground's draws, cdSky's end) by the order in the image and the class name each GetName gives.
constexpr MaterialDraw kDraws[] = {
    {0x820E3D18, 0x820E4CC8, "cdSimpleInstance"},   {0x820E7118, 0x820E74C8, "cdWheelMark"},
    {0x820E7DE0, 0x820E8390, "cdSimpleAlpha"},      {0x820E8A08, 0x820E92D8, "cdDynamicDecal"},
    {0x820E9958, 0x820E9BB8, "cdSimpleUVAnim"},     {0x820EA470, 0x820EAAD8, "cdFlag"},
    {0x820EAF18, 0x820EB1B0, "cdDebug"},            {0x820EB7E8, 0x820EB9D0, "cdGunSightSpecular"},
    {0x820EBFE0, 0x820EC1A8, "cdGunSight"},         {0x820EC7B8, 0x820EC980, "cdGun"},
    {0x820ED090, 0x820EDF38, "cdGlass"},            {0x820EE698, 0x820EE878, "cdPropeller"},
    {0x820EEE90, 0x820EF0A8, "cdDecal"},            {0x820EF6C8, 0x820EF8F0, "cdCharSpecular"},
    {0x820EFEE8, 0x820F00F0, "cdChar"},             {0x820F0688, 0x820F0890, "cdPrelit"},
    {0x820F0F60, 0x820F12C8, "cdAirplaneMetal"},    {0x820F1A28, 0x820F1C10, "cdSimpleSpecular"},
    {0x820F21F8, 0x820F2390, "cdSimplePrelit"},     {0x820F2B50, 0x820F2D58, "cdSimple"},
    {0x820F45F8, 0x820F4868, "cdWater"},            {0x820F5110, 0x820F5768, "cdWorldBlendPointLit"},
    {0x820F5E80, 0x820F64C0, "cdWorldPointLit"},    {0x820F6BC0, 0x820F7218, "cdWorldBlend"},
    {0x820F7820, 0x820F79A8, "cdWorldVertexLit"},   {0x820F80B0, 0x820F8688, "cdWorld"},
    {0x820F8C98, 0x820F8E30, "cdBackground"},       {0x820F93C0, 0x820F97C0, "cdSky"},
};
#else
constexpr MaterialDraw kDraws[] = {
    {0x820D1A10, 0x820D2978, "cdSimpleInstance"},   {0x820D4F70, 0x820D5320, "cdWheelMark"},
    {0x820D5CB8, 0x820D62B0, "cdSimpleAlpha"},      {0x820D6928, 0x820D71E8, "cdDynamicDecal"},
    {0x820D7868, 0x820D7AC8, "cdSimpleUVAnim"},     {0x820D8380, 0x820D8A38, "cdFlag"},
    {0x820D8E78, 0x820D9110, "cdDebug"},            {0x820D9748, 0x820D9930, "cdGunSightSpecular"},
    {0x820D9F40, 0x820DA108, "cdGunSight"},         {0x820DA718, 0x820DA8E0, "cdGun"},
    {0x820DB008, 0x820DBEA0, "cdGlass"},            {0x820DC600, 0x820DC7E0, "cdPropeller"},
    {0x820DCDF8, 0x820DD010, "cdDecal"},            {0x820DD678, 0x820DD8A0, "cdCharSpecular"},
    {0x820DDE98, 0x820DE0A0, "cdChar"},             {0x820DE638, 0x820DE840, "cdPrelit"},
    {0x820DEEC8, 0x820DF230, "cdAirplaneMetal"},    {0x820DF990, 0x820DFB78, "cdSimpleSpecular"},
    {0x820E0160, 0x820E02F8, "cdSimplePrelit"},     {0x820E0AB8, 0x820E0CC0, "cdSimple"},
    {0x820E25B8, 0x820E2828, "cdWater"},            {0x820E30D0, 0x820E3728, "cdWorldBlendPointLit"},
    {0x820E3E40, 0x820E4480, "cdWorldPointLit"},    {0x820E4B80, 0x820E51D8, "cdWorldBlend"},
    {0x820E57E0, 0x820E5968, "cdWorldVertexLit"},   {0x820E6070, 0x820E6648, "cdWorld"},
    {0x820E6C58, 0x820E6DF0, "cdBackground"},       {0x820E7380, 0x820E7790, "cdSky"},
};
#endif
constexpr int kClasses = static_cast<int>(std::size(kDraws));
constexpr int kOther = kClasses;  // called from elsewhere (effects nodes, ...)

int ClassOf(uint32_t return_address) {
  for (int i = 0; i < kClasses; ++i) {
    if (return_address >= kDraws[i].draw && return_address < kDraws[i].end) return i;
  }
  return kOther;
}

const char* ClassName(int c) { return c < kClasses ? kDraws[c].name : "other"; }

bool On() { return REXCVAR_GET(cod3_debug_ngl_census); }
bool Pointer(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

std::string Words(uint8_t* base, uint32_t addr, uint32_t bytes) {
  std::string s;
  char word[12];
  for (uint32_t i = 0; i < bytes; i += 4) {
    std::snprintf(word, sizeof word, "%08X ", g::ReadU32(base, addr + i));
    s += word;
  }
  return s;
}

std::atomic<uint64_t> g_frames{0}, g_sections{0}, g_binds{0}, g_passes{0};
std::array<std::atomic<uint64_t>, kClasses + 1> g_class_sections{};

std::mutex g_seen_mutex;  // the render job's thread and the main thread both note new layouts and textures
std::unordered_set<uint32_t> g_layouts;
std::unordered_set<uint32_t> g_textures;
std::unordered_set<uint32_t> g_other_callers;
std::unordered_set<uint32_t> g_states;

// A vertex layout's elements as usage[index]@offset:type, from its D3DVERTEXELEMENT9s (12 bytes each, from +0x0C,
// ending with stream 0xFF).
std::string LayoutText(uint8_t* base, uint32_t layout) {
  static const char* const kUsages[] = {"position", "blendweight", "blendindices", "normal", "psize", "texcoord",
                                        "tangent", "binormal", "tessfactor", "positiont", "color", "fog", "depth",
                                        "sample"};
  std::string s;
  char item[64];
  for (uint32_t e = layout + 0x0C, n = 0; n < 16; e += 12, ++n) {
    const uint32_t stream_offset = g::ReadU32(base, e);
    if ((stream_offset >> 16) == 0xFF) break;
    const uint32_t type = g::ReadU32(base, e + 4);
    const uint32_t usage = g::ReadU8(base, e + 9), index = g::ReadU8(base, e + 10);
    std::snprintf(item, sizeof item, "%s%u@%u:%06X ", usage < std::size(kUsages) ? kUsages[usage] : "usage?", index,
                  stream_offset & 0xFFFF, type);
    s += item;
  }
  return s;
}

// Direct3D draws by call site (the return address), both draw calls together; sites past the first kMaxSites aren't
// counted.
struct Site {
  uint32_t site;
  uint64_t indexed, plain;
};
std::mutex g_site_mutex;
Site g_sites[kMaxSites];
size_t g_site_count = 0;

void NoteDraw(uint32_t site, bool indexed) {
  std::lock_guard<std::mutex> lock(g_site_mutex);
  Site* s = nullptr;
  for (size_t i = 0; i < g_site_count; ++i) {
    if (g_sites[i].site == site) {
      s = &g_sites[i];
      break;
    }
  }
  if (!s) {
    if (g_site_count == kMaxSites) return;
    s = &g_sites[g_site_count++];
    *s = {site, 0, 0};
  }
  (indexed ? s->indexed : s->plain)++;
}

std::string TakeSites(double per) {
  std::lock_guard<std::mutex> lock(g_site_mutex);
  std::string out;
  char item[64];
  for (size_t n = 0; n < kSitesReported; ++n) {
    size_t best = kMaxSites;
    for (size_t i = 0; i < g_site_count; ++i) {
      const uint64_t total = g_sites[i].indexed + g_sites[i].plain;
      if (total && (best == kMaxSites || total > g_sites[best].indexed + g_sites[best].plain)) best = i;
    }
    if (best == kMaxSites) break;
    std::snprintf(item, sizeof item, "%08X %.1f+%.1f, ", g_sites[best].site,
                  static_cast<double>(g_sites[best].indexed) * per, static_cast<double>(g_sites[best].plain) * per);
    out += item;
    g_sites[best].indexed = g_sites[best].plain = 0;
  }
  for (size_t i = 0; i < g_site_count; ++i) g_sites[i].indexed = g_sites[i].plain = 0;
  return out;
}

Clock::time_point g_last_report{};

void Report() {
  const auto now = Clock::now();
  if (g_last_report == Clock::time_point{}) {
    g_last_report = now;
    return;
  }
  const double seconds = std::chrono::duration<double>(now - g_last_report).count();
  if (seconds < kReportSeconds) return;
  g_last_report = now;

  const uint64_t frames = g_frames.exchange(0, std::memory_order_relaxed);
  const double per = frames ? 1.0 / static_cast<double>(frames) : 0.0;
  const double sections = static_cast<double>(g_sections.exchange(0, std::memory_order_relaxed)) * per;
  const double binds = static_cast<double>(g_binds.exchange(0, std::memory_order_relaxed)) * per;
  const double passes = static_cast<double>(g_passes.exchange(0, std::memory_order_relaxed)) * per;
  REXLOG_INFO("cod3: ngl census over {:.1f} s: {} frames ({:.1f} a second); a frame: {:.1f} mesh sections, {:.1f} "
              "generic surface passes, {:.1f} texture binds",
              seconds, frames, static_cast<double>(frames) / seconds, sections, passes, binds);

  std::string by_class;
  char item[64];
  for (int c = 0; c <= kClasses; ++c) {
    const uint64_t n = g_class_sections[c].exchange(0, std::memory_order_relaxed);
    if (n == 0) continue;
    std::snprintf(item, sizeof item, "%s %.1f, ", ClassName(c), static_cast<double>(n) * per);
    by_class += item;
  }
  if (!by_class.empty()) REXLOG_INFO("cod3: ngl census sections a frame by class: {}", by_class);
  const std::string sites = TakeSites(per);
  if (!sites.empty()) REXLOG_INFO("cod3: ngl census Direct3D draws a frame by call site (indexed+plain): {}", sites);
}

void NoteSection(uint8_t* base, uint32_t surface, uint32_t return_address) {
  g_sections.fetch_add(1, std::memory_order_relaxed);
  const int c = ClassOf(return_address);
  g_class_sections[c].fetch_add(1, std::memory_order_relaxed);
  if (!Pointer(surface)) return;
  const uint32_t layout = g::ReadU32(base, surface + kSurfaceLayout);
  std::lock_guard<std::mutex> lock(g_seen_mutex);
  if (c == kOther && g_other_callers.size() < 16 && g_other_callers.insert(return_address).second) {
    REXLOG_INFO("cod3: ngl census: a mesh section drawn from {:08X} (not a material class's draw)", return_address);
  }
  if (!Pointer(layout) || g_layouts.size() >= kMaxLayouts || !g_layouts.insert(layout).second) return;
  REXLOG_INFO("cod3: ngl census: vertex layout {:08X} ({}, surface {:08X}), stride {}: {}", layout, ClassName(c),
              surface, g::ReadU32(base, layout), LayoutText(base, layout));
  REXLOG_INFO("cod3: ngl census:   its surface: {}", Words(base, surface + 0x40, 0x28));
}

// One pass of the generic surface draw: its shader state's parameters (once per state) and its surface's layout (once
// per layout).
void NotePass(uint8_t* base, uint32_t state, uint32_t surface) {
  g_passes.fetch_add(1, std::memory_order_relaxed);
  if (!Pointer(state)) return;
  std::lock_guard<std::mutex> lock(g_seen_mutex);
  if (g_states.size() < kMaxStates && g_states.insert(state).second) {
    std::string semantics;
    char item[16];
    uint32_t p = g::ReadU32(base, state + kStateParameters);
    for (int n = 0; Pointer(p) && n < kMaxParameters; ++n, p = g::ReadU32(base, p + kParameterNext)) {
      std::snprintf(item, sizeof item, "%X ", g::ReadU32(base, p + kParameterSemantic));
      semantics += item;
    }
    REXLOG_INFO("cod3: ngl census: generic shader state {:08X}: {}; parameter semantics: {}", state,
                Words(base, state, kDumpBytes), semantics);
  }
  if (!Pointer(surface)) return;
  const uint32_t layout = g::ReadU32(base, surface + kSurfaceLayout);
  if (!Pointer(layout) || g_layouts.size() >= kMaxLayouts || !g_layouts.insert(layout).second) return;
  REXLOG_INFO("cod3: ngl census: vertex layout {:08X} (generic, surface {:08X}), stride {}: {}", layout, surface,
              g::ReadU32(base, layout), LayoutText(base, layout));
  REXLOG_INFO("cod3: ngl census:   its surface: {}", Words(base, surface + 0x40, 0x28));
}

void NoteTexture(uint8_t* base, uint32_t stage, uint32_t texture) {
  g_binds.fetch_add(1, std::memory_order_relaxed);
  if (!Pointer(texture)) return;
  std::lock_guard<std::mutex> lock(g_seen_mutex);
  if (g_textures.size() >= kMaxTextures || !g_textures.insert(texture).second) return;
  const uint32_t direct3d = g::ReadU32(base, texture + kTextureDirect3D);
  REXLOG_INFO("cod3: ngl census: texture {:08X} (stage {}): {}", texture, stage, Words(base, texture, kDumpBytes));
  if (Pointer(direct3d)) {
    REXLOG_INFO("cod3: ngl census:   its Direct3D texture {:08X}: {}", direct3d, Words(base, direct3d, kDumpBytes));
  }
}

}  // namespace

// nglListSend(): the end of the frame's list, on the main thread.
REX_EXTERN(__imp__sub_8213DAA0);
REX_HOOK_RAW(sub_8213DAA0) {
  // [rexglue-native thread2] 2026-12-08 B2 root: the last send's native draw if the render lock never went back to 0
  // since (so its release never drew it): drawn now, before this send, as the game's own send waits for that job here.
  if (t_same_list_pending) {
    g_same_list_at_next_send.fetch_add(1, std::memory_order_relaxed);
    static std::atomic<bool> said{false};
    SayOnce(said, "a list's draw waited for the next send (the render lock was held from send to send; counted)");
    DrawSameList(ctx, base);
  }
  if (On()) {
    g_frames.fetch_add(1, std::memory_order_relaxed);
    Report();
  }
  // [acct2-bro] side224: the last list's render job done first, so its effect flushes count with it (the game's
  // nglListSend waits for the same group before queuing the next job).
  // side225: kRenderJobGroup is the variable that holds the group, so pass the group it holds, as the game does
  // (it reads kRenderJobGroup before the wait); side224 passed the variable's address, which never finished.
  // [rexglue-native thread2] 2026-12-01 P16 root: and whenever a menu's blur arm is held (post_effects.h): the last
  // list's render job must be done before the arm goes back, so only this list's job sees it (the game's own send
  // waits for the same job right after, so this moves the wait, it adds none)
  if (cod3::ngl_side::WaitForRenderJobFirst() || cod3::post_effects::MenuBlurArmsHeld()) {
    cod3::RenderJob::Shared().WaitUntilDone(ctx, base);
  }
  cod3::post_effects::ReleaseMenuBlurArms(base);  // P16 root: before this list's render job is queued
  cod3::ngl_side::OnListSend(base);  // [acct2-bro] the 2D side-by-side check (ngl_side.cpp), off by default
  __imp__sub_8213DAA0(ctx, base);
  // [rexglue-native thread2 clocksweep] 2026-12-08 batch 2 (cod3_native_effects_same_list): the list just queued is
  // drawn natively once its own render job is done, so its effect flushes, heat haze, rain and kept lights are drawn
  // with it. The group is read after the send, as the wait above reads it before the next one (the game's own wait for
  // this same job, at its next send, then finds it done: the wait is moved, not added).
  // [split-speed] 2026-12-22: only where the job's own end doesn't tell the native frame (render_job.h).
  cod3::RenderJob::Shared().ListSent(base);
  if (cod3::ngl_side::DrawAfterRenderJob()) {
    // B2 root: never wait while this thread holds the render lock (the job needs it). Depth 0: the send ran without
    // the lock, so wait now; else at the release that brings it to 0 (below).
    if (g::ReadU32(base, kRenderLockDepth) == 0) {
      g_same_list_at_send.fetch_add(1, std::memory_order_relaxed);
      DrawSameList(ctx, base);
    } else {
      g_same_list_at_release.fetch_add(1, std::memory_order_relaxed);
      t_same_list_pending = true;
    }
  }
}

// [rexglue-native thread2] 2026-12-08 B2 root: the render lock's release (0x8213D120; cod3mp 0x821561A8), on any
// thread that took it. The game's own first, so the lock is free; then, on the thread that sent a list still waiting
// for its native draw, and only when the depth is back to 0 (the lock really released), its job and its draw.
REX_EXTERN(__imp__sub_8213D120);
REX_HOOK_RAW(sub_8213D120) {
  cod3::RenderLock::GivenBack();
  __imp__sub_8213D120(ctx, base);
  if (t_same_list_pending && g::ReadU32(base, kRenderLockDepth) == 0) DrawSameList(ctx, base);
}

// nglDrawMeshSection(surface), on the render job's thread.
REX_EXTERN(__imp__sub_8213C9F8);
REX_HOOK_RAW(sub_8213C9F8) {
  if (On()) NoteSection(base, ctx.r3.u32, uint32_t(ctx.lr));
  __imp__sub_8213C9F8(ctx, base);
}

// nglSetTexture(stage, texture), on the render job's thread.
REX_EXTERN(__imp__sub_8213EB90);
REX_HOOK_RAW(sub_8213EB90) {
  if (On()) NoteTexture(base, ctx.r3.u32, ctx.r4.u32);
  __imp__sub_8213EB90(ctx, base);
}

// Direct3D's indexed draw and its plain draw, on the render job's threads: counted by call site. ngl_side reads the
// device's constants at them for a few frames after some of its dumps.
REX_EXTERN(__imp__sub_822F3A28);
REX_HOOK_RAW(sub_822F3A28) {
  if (On()) NoteDraw(uint32_t(ctx.lr), true);
  cod3::ngl_side::OnDraw(base, uint32_t(ctx.lr));
  if (cod3::ngl_side::SkipGameDraw()) return;  // [acct2-bro] side191: a check (cod3_debug_skip_game_sky_layers)
  __imp__sub_822F3A28(ctx, base);
}

REX_EXTERN(__imp__sub_822F3620);
REX_HOOK_RAW(sub_822F3620) {
  if (On()) NoteDraw(uint32_t(ctx.lr), false);
  cod3::ngl_side::OnDraw(base, uint32_t(ctx.lr));
  if (cod3::ngl_side::SkipGameDraw()) return;  // [acct2-bro] side191: a check (cod3_debug_skip_game_sky_layers)
  __imp__sub_822F3620(ctx, base);
}

// The generic surface draw's per-pass parameter fill (shader state, object, surface).
REX_EXTERN(__imp__sub_82142F20);
namespace {
// [rexglue-native thread2] 2026-12-01 fix A phase A2 (below): whether this call is checked, and the check itself,
// which makes the game's own call between the port and the compare
bool PassParityDue();
void CheckPassValues(PPCContext& ctx, uint8_t* base);
}  // namespace
REX_HOOK_RAW(sub_82142F20) {
  if (On()) NotePass(base, ctx.r3.u32, ctx.r5.u32);
  // [acct2-bro] side91: the gun's draws probed (ngl_side.cpp); [rexglue-native] 2026-11-10 rn43a: and the shader
  // state, whose value block this fill writes for the object
  cod3::ngl_side::OnPass(base, ctx.r4.u32, ctx.r3.u32);
  if (PassParityDue()) {
    CheckPassValues(ctx, base);  // (calls the game's fill itself)
    return;
  }
  __imp__sub_82142F20(ctx, base);
}

// [rexglue-native thread2] 2026-12-01 tr8: in both programs (cod3mp's twin 0x8215A118 through mp_aliases.h, its
// addresses model_light.h kMultiplayer and A2.md section 5's table)
// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 fix A phase 0: the model light's parity check. DRAFT, UNTESTED.
//
// What it proves: that modellight::Compute makes, bit for bit, the block 0x82142360 writes, from the same inputs.
// It runs on the render job's thread inside the game's own call, so the inputs are the game's at that moment (the
// "math" check of FIX-A.md section 5; the "drift" check against take time comes with the SolidDraws hook later).
// The port runs first, then the game; the port never reads anything the game's call writes (it applies the
// model+4 OR itself and never reads the sets' active chains), so the order doesn't change its inputs.
//
// Its log: once a second while it's on, the totals (calls checked, calls and bytes that differ, the 16-byte row of
// the image where most differ, unported results, errors by kind), and the first kParityDetails differing calls in
// full. 0 differing bytes is a pass.
// ---------------------------------------------------------------------------------------------------------------
REXCVAR_DEFINE_INT32(cod3_debug_model_light_parity, 0, "cod3/Debug",
                     "Check every Nth call of the game's model light (0x82142360) against the native port "
                     "(model_light.cpp) byte for byte and log the result once a second; 0 = off (fix A phase 0, "
                     "campaign and cod3mp)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_82142360);  // the game's own model light, called by the parity check below

namespace {
namespace ml = cod3::modellight;

#if defined(COD3_MP)
// cod3mp's twin 0x8215A118 (fixa-a2/A2.md section 5: pass light_quadwords, sun_record, mode_copy, each voted twice)
constexpr uint32_t kGameQuadwords = 0x82A8E2A0;  // the light block 0x82A8E1B0 + 0xF0
constexpr uint32_t kGameSunData = 0x82A8E148;
constexpr uint32_t kGameModeCopy = 0x82A8F450;
const ml::Addresses& kParityAddresses = ml::kMultiplayer;
#else
constexpr uint32_t kGameQuadwords = 0x82911390;  // where 0x82142360 keeps the nine quadwords (0x829112A0 + 0xF0)
constexpr uint32_t kGameSunData = 0x82911238;    // the sun's data pointer, written when a kind 3 light is found
constexpr uint32_t kGameModeCopy = 0x82912540;   // 0x82142360's copy of the mode word
const ml::Addresses& kParityAddresses = ml::kCampaign;
#endif
constexpr uint32_t kSceneDefaultSet = 0x36C;     // a scene's default light set
constexpr int kParityDetails = 16;               // differing calls logged in full
constexpr double kParityReportSeconds = 1.0;
constexpr uint32_t kImageRows = ml::kBlockBytes / 16;  // 24 rows of 16 bytes

struct ParityCounters {
  std::atomic<uint64_t> checked{0};          // calls compared
  std::atomic<uint64_t> differing_calls{0};  // calls with at least one differing byte
  std::atomic<uint64_t> differing_bytes{0};  // M: differing bytes over the bytes the game writes
  std::atomic<uint64_t> unported{0};         // U: Compute returned false (see ml::Error)
  std::atomic<uint64_t> unaligned_block{0};  // r6 not 16-byte aligned: not compared
  std::atomic<uint64_t> sun_differs{0};      // [0x82911238] differs while the port found a sun
  std::atomic<uint64_t> mode_differs{0};     // [0x82912540] differs
  std::array<std::atomic<uint64_t>, kImageRows> by_row{};
  std::array<std::atomic<uint64_t>, ml::kErrorKinds> errors{};
};
ParityCounters g_parity;
std::atomic<uint64_t> g_parity_calls{0};
std::atomic<int> g_parity_details{0};

std::once_flag g_parity_constants_once;
ml::Constants g_parity_constants;
bool g_parity_constants_ok = false;

std::mutex g_parity_report_mutex;
Clock::time_point g_parity_last_report{};

const char* const kErrorNames[ml::kErrorKinds] = {"no_set", "unusual_group", "too_many_nodes",
                                                   "walk_too_long", "null_data", "permute_shape"};

// One 16-byte row of an image as hex, into a fixed buffer (no allocation on the render job's thread).
void RowHex(const uint8_t* bytes, char (&text)[48]) {
  static const char kDigits[] = "0123456789ABCDEF";
  int n = 0;
  for (int i = 0; i < 16; ++i) {
    text[n++] = kDigits[bytes[i] >> 4];
    text[n++] = kDigits[bytes[i] & 15];
    if ((i & 3) == 3 && i != 15) text[n++] = ' ';
  }
  text[n] = 0;
}

void ParityReport() {
  std::unique_lock<std::mutex> lock(g_parity_report_mutex, std::try_to_lock);
  if (!lock.owns_lock()) return;
  const auto now = Clock::now();
  if (g_parity_last_report == Clock::time_point{}) {
    g_parity_last_report = now;
    return;
  }
  if (std::chrono::duration<double>(now - g_parity_last_report).count() < kParityReportSeconds) return;
  g_parity_last_report = now;

  uint32_t worst_row = 0;
  uint64_t worst = 0;
  for (uint32_t r = 0; r < kImageRows; ++r) {
    const uint64_t n = g_parity.by_row[r].load(std::memory_order_relaxed);
    if (n > worst) worst = n, worst_row = r;
  }
  char errors[160];
  int used = 0;
  errors[0] = 0;
  for (int e = 0; e < ml::kErrorKinds && used < int(sizeof errors) - 40; ++e) {
    const uint64_t n = g_parity.errors[e].load(std::memory_order_relaxed);
    if (n) used += std::snprintf(errors + used, sizeof errors - used, "%s %llu ", kErrorNames[e],
                                 static_cast<unsigned long long>(n));
  }
  REXLOG_INFO("cod3: model light parity: compared {}, differing calls {}, differing bytes M={} (most at image +0x{:03X}: "
              "{}), sun differs {}, mode copy differs {}, unported U={}, unaligned blocks {}, errors E: {}",
              g_parity.checked.load(), g_parity.differing_calls.load(), g_parity.differing_bytes.load(),
              worst_row * 16, worst, g_parity.sun_differs.load(), g_parity.mode_differs.load(),
              g_parity.unported.load(), g_parity.unaligned_block.load(), used ? errors : "none");
}

// The game's byte at image offset i: rows 0-4 at its block, the nine quadwords at their fixed home.
uint8_t GameImageByte(uint8_t* base, uint32_t block, uint32_t offset) {
  return offset < ml::kRowBytes ? g::ReadU8(base, block + offset)
                                : g::ReadU8(base, kGameQuadwords + (offset - ml::kRowBytes));
}

void LogDetail(uint8_t* base, uint32_t object, uint32_t place, uint32_t block, const ml::Block& ours,
               uint32_t first_offset, uint32_t differing) {
  if (g_parity_details.fetch_add(1, std::memory_order_relaxed) >= kParityDetails) return;
  char kinds[2 * ml::kRecordedKinds + 1];
  int n = 0;
  for (uint32_t i = 0; i < ours.kept && i < ml::kRecordedKinds; ++i) {
    kinds[n++] = char('0' + (ours.active_kinds[i] % 10));
    kinds[n++] = ' ';
  }
  kinds[n] = 0;
  REXLOG_INFO("cod3: model light parity: differs: object {:08X} place {:08X} block {:08X} set {:08X} group {} kept {} "
              "(active kinds {}) flags {:02X} errors {:02X}: {} bytes, first at image +0x{:03X}",
              object, place, block, ours.set, ours.group, ours.kept, kinds, ours.flags, ours.errors, differing,
              first_offset);
  const uint32_t row = first_offset & ~15u;
  uint8_t game[16];
  for (uint32_t i = 0; i < 16; ++i) game[i] = GameImageByte(base, block, row + i);
  char ours_text[48], game_text[48], mask_text[17];
  RowHex(ours.image + row, ours_text);
  RowHex(game, game_text);
  for (uint32_t i = 0; i < 16; ++i) mask_text[i] = ours.Written(row + i) ? 'w' : '.';
  mask_text[16] = 0;
  REXLOG_INFO("cod3: model light parity:   image +0x{:03X} port {} / game {} (written {})", row, ours_text, game_text,
              mask_text);
}

void CheckModelLight(PPCContext& ctx, uint8_t* base) {
  const uint32_t object = ctx.r3.u32, place = ctx.r4.u32, block = ctx.r6.u32;
  const ml::GuestView view{base};
  std::call_once(g_parity_constants_once, [&] {
    g_parity_constants_ok = ml::LoadConstants(view, kParityAddresses, &g_parity_constants);
  });
  ml::Globals globals;
  ml::LoadGlobals(view, kParityAddresses, &globals);
  ml::ViewLights lights;
  lights.scene = g::ReadU32(base, kParityAddresses.current_scene);  // the game reads its current scene too
  lights.default_set = lights.scene ? g::ReadU32(base, lights.scene + kSceneDefaultSet) : 0;
  ml::Block ours{};  // zeroed: when the constants couldn't be read, Compute never runs and no error bit is set
  const bool taken = g_parity_constants_ok &&
                     ml::Compute(view, {object, place}, lights, g_parity_constants, globals, &ours);

  __imp__sub_82142360(ctx, base);

  for (int e = 0; e < ml::kErrorKinds; ++e) {
    if (ours.errors & (1u << e)) g_parity.errors[e].fetch_add(1, std::memory_order_relaxed);
  }
  if (!taken) {
    g_parity.unported.fetch_add(1, std::memory_order_relaxed);
  } else if (block & 15) {
    g_parity.unaligned_block.fetch_add(1, std::memory_order_relaxed);
  } else {
    g_parity.checked.fetch_add(1, std::memory_order_relaxed);
    uint32_t differing = 0, first_offset = 0;
    for (uint32_t i = 0; i < ml::kBlockBytes; ++i) {
      if (!ours.Written(i) || ours.image[i] == GameImageByte(base, block, i)) continue;
      if (differing++ == 0) first_offset = i;
      g_parity.by_row[i >> 4].fetch_add(1, std::memory_order_relaxed);
    }
    if ((ours.flags & ml::kSunFound) && g::ReadU32(base, kGameSunData) != ours.sun_data) {
      g_parity.sun_differs.fetch_add(1, std::memory_order_relaxed);
    }
    if (g::ReadU32(base, kGameModeCopy) != ours.mode_word) {
      g_parity.mode_differs.fetch_add(1, std::memory_order_relaxed);
    }
    if (differing) {
      g_parity.differing_calls.fetch_add(1, std::memory_order_relaxed);
      g_parity.differing_bytes.fetch_add(differing, std::memory_order_relaxed);
      LogDetail(base, object, place, block, ours, first_offset, differing);
    }
  }
  ParityReport();
}

}  // namespace

// The per-object model light (object, place, block), on the render job's thread.
REX_HOOK_RAW(sub_82142360) {
  const int every = REXCVAR_GET(cod3_debug_model_light_parity);
  if (every <= 0 || g_parity_calls.fetch_add(1, std::memory_order_relaxed) % uint64_t(every) != 0) {
    __imp__sub_82142360(ctx, base);
    return;
  }
  CheckModelLight(ctx, base);
}

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 fix A phase A2: the pass values' parity check. DRAFT, UNTESTED.
//
// What it proves, in both programs (cod3mp's fill is its own transcription, pass_fill.inc):
//   - the math: passvalues::Compute (the generated fill run on the port's memory, with modellight::Compute's Block
//     for the model light) leaves, byte for byte, what the game's own call leaves: every byte the port's call wrote
//     outside its own stack (the value block's entries, the light block, the kept sun record, the mode copy, the
//     own-set ambient 0x82911290) is compared with guest memory after the game's call (M);
//   - the walk: the kept sun record the game has just before this call is the one the native take's walk of the
//     game's draw order gave this (object, state) (ngl_side::CheckPassSunBefore; counted in ngl_side's take line).
// The port runs on the inputs the game's call will read (its current scene and its kept sun record, read here just
// before the call), then the game's call, then the compare. Once a second while on: calls, bytes compared, differing
// bytes M (by the parameter code that wrote them), the sun record, unported U, errors E; the first 16 differing
// bytes in full.
// ---------------------------------------------------------------------------------------------------------------
REXCVAR_DEFINE_INT32(cod3_debug_pass_values_parity, 0, "cod3/Debug",
                     "Check every Nth call of the game's per-pass parameter fill (0x82142F20) against the native "
                     "port (pass_values.cpp) byte for byte, and the native take's kept sun record for it, and log the "
                     "result once a second; 0 = off (fix A phase A2, campaign and cod3mp)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {
namespace ml2 = cod3::modellight;
namespace pv = cod3::passvalues;

#if defined(COD3_MP)
const ml2::Addresses& kPassLightAddresses = ml2::kMultiplayer;
#else
const ml2::Addresses& kPassLightAddresses = ml2::kCampaign;
#endif
constexpr uint32_t kPassSceneDefaultSet = 0x36C;  // a scene's default light set (as phase 0's kSceneDefaultSet)
constexpr uint32_t kPassSceneColorTarget = 0x328;
constexpr uint32_t kPassEntryCode = 0x10;
constexpr int kPassDetails = 16;
constexpr double kPassReportSeconds = 1.0;
constexpr uint32_t kPassCodes = 128;  // the fill's codes are below 0x6B

struct PassParityCounters {
  std::atomic<uint64_t> calls{0};             // calls checked
  std::atomic<uint64_t> unported{0};          // pv::Compute returned false
  std::atomic<uint64_t> compared{0};          // bytes compared
  std::atomic<uint64_t> differing_calls{0};
  std::atomic<uint64_t> differing_bytes{0};   // M
  std::atomic<uint64_t> material_rows{0};     // rows of the block compared with the material's own (material_values.h)
  std::atomic<uint64_t> material_differs{0};
  std::atomic<uint64_t> sun_differs{0};       // the kept sun record the game left is not the port's sun_after
  std::array<std::atomic<uint64_t>, kPassCodes> by_code{};  // differing bytes by the code that wrote them
  std::array<std::atomic<uint64_t>, pv::kErrorKinds> errors{};
};
PassParityCounters g_pass_parity;
std::atomic<uint64_t> g_pass_parity_calls{0};
std::atomic<int> g_pass_details{0};
std::once_flag g_pass_constants_once;
ml2::Constants g_pass_light_constants;
bool g_pass_constants_ok = false;
std::mutex g_pass_report_mutex;
Clock::time_point g_pass_last_report{};

const char* const kPassErrorNames[pv::kErrorKinds] = {"light_unported", "light_inputs", "stale_stack",
                                                      "memory_full"};

bool PassParityDue() {
  const int every = REXCVAR_GET(cod3_debug_pass_values_parity);
  return every > 0 && g_pass_parity_calls.fetch_add(1, std::memory_order_relaxed) % uint64_t(every) == 0;
}

void PassParityReport() {
  std::unique_lock<std::mutex> lock(g_pass_report_mutex, std::try_to_lock);
  if (!lock.owns_lock()) return;
  const auto now = Clock::now();
  if (g_pass_last_report == Clock::time_point{}) {
    g_pass_last_report = now;
    return;
  }
  if (std::chrono::duration<double>(now - g_pass_last_report).count() < kPassReportSeconds) return;
  g_pass_last_report = now;
  uint32_t worst_code = 0;
  uint64_t worst = 0;
  for (uint32_t c = 0; c < kPassCodes; ++c) {
    const uint64_t n = g_pass_parity.by_code[c].load(std::memory_order_relaxed);
    if (n > worst) worst = n, worst_code = c;
  }
  char errors[160];
  int used = 0;
  errors[0] = 0;
  for (int e = 0; e < pv::kErrorKinds && used < int(sizeof errors) - 40; ++e) {
    const uint64_t n = g_pass_parity.errors[e].load(std::memory_order_relaxed);
    if (n) used += std::snprintf(errors + used, sizeof errors - used, "%s %llu ", kPassErrorNames[e],
                                 static_cast<unsigned long long>(n));
  }
  REXLOG_INFO("cod3: pass values parity ({} fill): calls {}, bytes compared {}, differing calls {}, differing bytes "
              "M={} (most in code 0x{:02X}: {}), sun record differs {}, unported U={}, errors E: {}; "
              "material rows {}, differing {}",
              pv::FillUnpinned() ? "UNPINNED" : "pinned",
              g_pass_parity.calls.load(), g_pass_parity.compared.load(), g_pass_parity.differing_calls.load(),
              g_pass_parity.differing_bytes.load(), worst_code, worst, g_pass_parity.sun_differs.load(),
              g_pass_parity.unported.load(), used ? errors : "none",
              g_pass_parity.material_rows.load(), g_pass_parity.material_differs.load());
}

// The parameter code of a list entry the port's memory names (0x7F for none: a write outside the loop)
uint32_t PassCodeOf(uint8_t* base, uint32_t state, uint32_t entry) {
  for (uint32_t e = g::ReadU32(base, state + 0x34), n = 0; e && n < 4096; e = g::ReadU32(base, e + 0x0C), ++n) {
    if (e == entry) return g::ReadU32(base, e + kPassEntryCode) & (kPassCodes - 1);
  }
  return kPassCodes - 1;
}

// [rexglue-native thread2] 2026-12-15: the block as the game left it for this draw, against the constants of the
// material it last copied in (state +0x20), as the native draws take them. Rows the fill writes are the fill's.
void CheckMaterialValues(const ml2::GuestView& view, uint32_t state, const pv::Values& fill) {
  const uint32_t material = view.U32(state + 0x20);
  if (!material) return;
  const cod3::MaterialValues<ml2::GuestView> own(view, material, state);
  own.ForEachRow([&](uint32_t to, uint32_t from) {
    uint8_t bytes[16];
    if (pv::Read(fill, to, 16, bytes) != pv::kAnswerNone) return;
    g_pass_parity.material_rows.fetch_add(1, std::memory_order_relaxed);
    if (std::memcmp(view.At(to), view.At(from), 16) == 0) return;
    if (g_pass_parity.material_differs.fetch_add(1, std::memory_order_relaxed) < kPassDetails) {
      REXLOG_INFO("cod3: pass values parity: a material's row differs: material {:08X} state {:08X} at {:08X}: own "
                  "{:08X} {:08X} {:08X} {:08X}, block {:08X} {:08X} {:08X} {:08X}", material, state, to,
                  view.U32(from), view.U32(from + 4), view.U32(from + 8), view.U32(from + 12), view.U32(to),
                  view.U32(to + 4), view.U32(to + 8), view.U32(to + 12));
    }
  });
}

void CheckPassValues(PPCContext& ctx, uint8_t* base) {
  const uint32_t state = ctx.r3.u32, object = ctx.r4.u32, surface = ctx.r5.u32;
  const ml2::GuestView view{base};
  std::call_once(g_pass_constants_once, [&] {
    g_pass_constants_ok = ml2::LoadConstants(view, kPassLightAddresses, &g_pass_light_constants);
  });
  // The inputs as the game's call will read them: its current scene, its kept sun record, the light's globals
  const uint32_t scene = g::ReadU32(base, pv::kProgram.current_scene);
  const uint32_t sun_before = g::ReadU32(base, pv::kProgram.sun_record);
  cod3::ngl_side::CheckPassSunBefore(object, state, sun_before);  // the take's walk, against the game's record
  ml2::Block block{};
  bool have_block = false;
  if (g_pass_constants_ok && scene && g::ReadU32(base, scene + kPassSceneColorTarget) != 0) {
    ml2::Globals light_globals;
    ml2::LoadGlobals(view, kPassLightAddresses, &light_globals);
    ml2::ViewLights lights;
    lights.scene = scene;
    lights.default_set = g::ReadU32(base, scene + kPassSceneDefaultSet);
    have_block = ml2::Compute(view, {object, surface}, lights, g_pass_light_constants, light_globals, &block);
  }
  static thread_local pv::Values ours;  // ~30 KB: off the render job's stack, made once per thread
  const bool taken = pv::Compute(view, pv::kProgram, {state, object, surface, scene},
                                 {have_block ? &block : nullptr, sun_before}, &ours);

  __imp__sub_82142F20(ctx, base);

  g_pass_parity.calls.fetch_add(1, std::memory_order_relaxed);
  for (int e = 0; e < pv::kErrorKinds; ++e) {
    if (ours.errors & (1u << e)) g_pass_parity.errors[e].fetch_add(1, std::memory_order_relaxed);
  }
  if (!taken) {
    g_pass_parity.unported.fetch_add(1, std::memory_order_relaxed);
    PassParityReport();
    return;
  }
  CheckMaterialValues(view, state, ours);
  if (g::ReadU32(base, pv::kProgram.sun_record) != ours.sun_after) {
    g_pass_parity.sun_differs.fetch_add(1, std::memory_order_relaxed);
  }
  uint64_t compared = 0, differing = 0;
  ours.memory.ForEachOutput([&](uint32_t address, uint8_t byte, uint32_t entry) {
    ++compared;
    const uint8_t game = g::ReadU8(base, address);
    if (game == byte) return;
    ++differing;
    const uint32_t code = PassCodeOf(base, state, entry);
    g_pass_parity.by_code[code].fetch_add(1, std::memory_order_relaxed);
    if (g_pass_details.fetch_add(1, std::memory_order_relaxed) < kPassDetails) {
      REXLOG_INFO("cod3: pass values parity: differs: state {:08X} object {:08X} surface {:08X} scene {:08X} code "
                  "0x{:02X} at {:08X}: port {:02X}, game {:02X} (flags {:X}, sun record {:08X})",
                  state, object, surface, scene, code, address, byte, game, ours.flags, ours.sun_after);
    }
  });
  g_pass_parity.compared.fetch_add(compared, std::memory_order_relaxed);
  if (differing) {
    g_pass_parity.differing_calls.fetch_add(1, std::memory_order_relaxed);
    g_pass_parity.differing_bytes.fetch_add(differing, std::memory_order_relaxed);
  }
  PassParityReport();
}

}  // namespace

// [rexglue-native thread2] 2026-12-01 fix A phase A2: the shadows' shutdown clears the kept sun record (0x82911238;
// cod3mp's twin 0x8242F208 clears 0x82A8E148, mp_aliases.h): the native take's walk starts again from the record.
// (Its set-up's clear, 0x82419098, is reported by shadows.cpp's hook, which already owns that function.)
REX_EXTERN(__imp__sub_824171A0);
REX_HOOK_RAW(sub_824171A0) {
  __imp__sub_824171A0(ctx, base);
  cod3::ngl_side::OnSunRecordReset();
}
