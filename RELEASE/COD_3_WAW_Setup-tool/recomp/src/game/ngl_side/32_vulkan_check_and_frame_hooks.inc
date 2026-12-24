// ngl_side/32_vulkan_check_and_frame_hooks.inc: part 32 of 33 of ngl_side.cpp, 915 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// [rexglue-native-render] 2026-11-11 rn48s: the game's picture of the frame the last dump drew
// (cod3_debug_ngl_side_shot_matched), at the list send after it. First the GPU finishes what the game sent before
// this list send, that frame's Swap included: the write-back block's last completed fence (dev+0x2A10 -> word 0)
// within one segment of the next fence (dev+0x2A1C, 2 a segment; D3DDevice_IsFencePending 0x822F2AD8,
// docs/COD3_D3D.md). Then the picture is asked for, and the game's thread waits until its file is written, so no
// later frame reaches the screen first. At most a second for each.
void TakeMatchedShot(uint8_t* base) {
  if (g_matched_report.empty()) return;
#if defined(COD3_NGL_VK)
  const std::string report = g_matched_report;
  const uint64_t frame = g_matched_frame;
  g_matched_report.clear();
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  const auto waited_ms = [&start] {
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
  };
  bool drained = false;
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (DeviceReadable(device)) {
    const uint32_t write_back = g::ReadU32(base, device + 0x2A10);
    while (DeviceReadable(write_back) && waited_ms() < 1000) {
      const uint32_t next = g::ReadU32(base, device + 0x2A1C), done = g::ReadU32(base, write_back);
      if (next - done <= 2u) {
        drained = true;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }
  const long long drain_ms = waited_ms();
  const std::string shot = cod3::shot::Request(cod3::shot::Kind::kReport, "ngl side", report);
  bool written = false;
  if (!shot.empty()) {
    const std::filesystem::path file = ScreenshotFolder() / shot;
    std::error_code error;
    while (!written && waited_ms() < drain_ms + 1000) {
      written = std::filesystem::exists(file, error);
      if (!written) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  static int said = 0;
  if (said < 40 || !drained || !written) {
    ++said;
    REXLOG_INFO("cod3: ngl side: rn48s frame {}: the game's picture {} ({}; the GPU {} in {} ms, the file {} after "
                "{} ms)", frame, shot.empty() ? report + ".png" : shot, shot.empty() ? "not queued" : "asked for",
                drained ? "done" : "not done", drain_ms, written ? "written" : "not written", waited_ms());
  }
#else
  (void)base;
#endif
}

// [acct2-bro] 2026-11-13 rn80a: the kept lights' and values' maps trimmed here, at the list send, where the worker has
// finished its frame and the next isn't posted yet (OnListSend, after WaitForWorker), instead of in KeepModelLight
// as the game's thread draws, under g_model_light_mutex, while the worker waits for it (t84's q54 on the island: the
// worker waited 3.8 to 4.1 ms a frame, the game's thread held the lock 2.2 to 2.5). The rules are KeepModelLight's
// own: a map at its size has the entries too old to be used (kModelLightFrames) dropped, and all of them if that
// isn't enough; a cell map at its size is cleared. KeepModelLight now clears a map only past kKeptHardFactor times
// its size (a last resort: a frame that keeps more than three sizes' worth).
constexpr size_t kKeptHardFactor = 4;
void TrimKeptLights() {
  const bool timed = REXCVAR_GET(cod3_debug_ngl_side_solid_laps);
  const auto from = std::chrono::steady_clock::now();
  const auto stale = [](uint64_t frame) { return frame + kModelLightFrames < g_frames; };
  bool trimmed = false;
  {
    std::lock_guard<std::mutex> lock(g_model_light_mutex);  // (the worker is idle here: no wait on either side)
    if (g_drawn_values.size() >= kMaxDrawnValues) {
      trimmed = true;
      for (auto it = g_drawn_values.begin(); it != g_drawn_values.end();) {
        it = stale(it->second.frame) ? g_drawn_values.erase(it) : std::next(it);
      }
      if (g_drawn_values.size() >= kMaxDrawnValues) g_drawn_values.clear();
    }
    if (g_drawn_cells.size() >= kMaxDrawnCells) {
      trimmed = true;
      g_drawn_cells.clear();
    }
    if (g_model_lights.size() >= kMaxModelLights) {  // rn42w
      trimmed = true;
      for (auto it = g_model_lights.begin(); it != g_model_lights.end();) {
        it = stale(it->second.frame) ? g_model_lights.erase(it) : std::next(it);
      }
      if (g_model_lights.size() >= kMaxModelLights) g_model_lights.clear();
    }
    if (g_kept_light_cells.size() >= kMaxKeptLightCells) {
      trimmed = true;
      g_kept_light_cells.clear();
    }
  }
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  if (timed && trimmed) {
    const auto ns = std::chrono::steady_clock::now() - from;
    g_trim_ns.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(ns).count()),
                        std::memory_order_relaxed);
    g_trims.fetch_add(1, std::memory_order_relaxed);
  }
#endif
}

}  // namespace

// [acct2-bro] 2026-11-13 rn83a: defined below, beside KeepModelLight (g61's syntax check: undeclared here)
void ApplyPendingKeeps();

// [rexglue-native flicker 2026-11-16] fl1 (cod3_debug_ngl_side_live_matched, debug, off by default): at a list send,
// when the frame the last one posted (g_frames; drawn by now, WaitForWorker) was a live frame saved, the game's picture
// of that frame is asked for here, as a dump's is, and TakeMatchedShot (right after this) takes it. Only beside the
// emulated GPU (compare mode), with the frames drawn as posted (not cod3_native_drawn_list, whose frames are drawn a
// list send later), and never over a dump's own request.
static void LiveMatchedAsk() {
  if (!REXCVAR_GET(cod3_debug_ngl_side_live_matched) || !g_matched_report.empty()) return;
  if (g_native.load(std::memory_order_relaxed) || !cod3::compare::Wanted() || REXCVAR_GET(cod3_native_drawn_list))
    return;
  const uint64_t frame = g_frames;
  if (frame == 0 || g_live_shot_saved.load(std::memory_order_relaxed) != frame) return;
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char stamp[24];
  std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
  char report[48];
  std::snprintf(report, sizeof report, "report-%s-%llu", stamp, static_cast<unsigned long long>(frame));
  g_matched_report = report;
  g_matched_frame = frame;
}

// [rexglue-native thread2] 2026-11-24: the light coronas' depth probes (see ngl_side.h and depthprobe::)
bool AskCoronaDepth(uint64_t key, const float pos[3], const float eye[3]) {
#if defined(COD3_NGL_VK) && defined(NGL_VK_DEPTH_PROBE)
  if (!g_native.load(std::memory_order_relaxed)) return false;
  depthprobe::Ask(key, pos, eye);
  return true;
#else
  (void)key;
  (void)pos;
  (void)eye;
  return false;
#endif
}

bool CoronaDepthAnswer(uint64_t key, double max_age_s, bool* visible) {
  return depthprobe::Answered(key, max_age_s, visible);
}

bool CoronaDepthDetails(uint64_t key, CoronaDepthDetail* out) {  // [rexglue-native thread2] 2026-11-24 (debug)
  return out && depthprobe::Details(key, &out->depth, &out->near_depth, out->ndc, out->occluder, &out->occluder_ok);
}

// [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1): the level-exit fence. The worker reads list N while the
// game goes on (WaitForWorker was called only at the next list send), so a level exit (SV_SpawnServer, SV_Map_f's
// player free, the reboot or the hand-over to the other program, a split-screen leave) could free the level's
// objects, materials and meshes while the worker still walked them: a frame of recycled data or a fault on a released
// page, and caches keyed by the old addresses made again from it. Here, on the game's main thread at the exit, before
// the game frees anything: the worker's frame (posted or running) is finished (WaitForWorker), the list
// cod3_native_drawn_list holds is dropped at its next send, and every native texture and mesh and every cache keyed
// by a guest address is forgotten (ForgetEverything, the forget a level load already makes). With the worker idle and
// the next frame posted only from this thread, nothing else touches those caches now: the same footing OnListSend's
// ApplyPendingKeeps and TrimKeptLights have after their WaitForWorker, and the one LiveFrame has without the worker.
// The level-load forget (ForgetIfNewLevel) still runs at the first frame after the load and drops what the loading
// screens made. With cod3_native_forget_level off, only the wait and the drop (that setting keeps the caches).
void OnLevelExit(const char* why) {
  if (REXCVAR_GET(cod3_debug_level_exit_fence_off)) return;  // [proof build only, removed at landing]
  const uint64_t waited_before = g_worker_wait_ns.load(std::memory_order_relaxed);
  WaitForWorker();
  const uint64_t waited_us = (g_worker_wait_ns.load(std::memory_order_relaxed) - waited_before) / 1000;
  g_drop_held_list.store(true, std::memory_order_relaxed);
  bool forgot = false;
#if defined(COD3_NGL_VK)
  // once per exit: a second exit with no frame between (SV_Map_f, then its SV_SpawnServer) has nothing to forget
  if (REXCVAR_GET(cod3_native_forget_level) && g_frame_since_exit_fence.exchange(false, std::memory_order_relaxed)) {
    ForgetEverything();
    HdPictures::Shared().LevelEnds();
    forgot = true;
  }
#endif
  REXLOG_INFO("cod3: ngl side: level exit ({}): the native worker waited for ({} us){}", why, waited_us,
              forgot ? ", the level's native textures, meshes and caches forgotten" : "");
}

void OnTextureArrived(uint8_t* base, uint32_t texture) {
#if defined(COD3_NGL_VK)
  if (NativeStarted()) HdPictures::Shared().Arrived(base, texture);
#else
  (void)base, (void)texture;
#endif
}
void OnTextureLeaves(uint32_t texture) {
#if defined(COD3_NGL_VK)
  if (NativeStarted()) HdPictures::Shared().Left(texture);
#else
  (void)texture;
#endif
}

// [rexglue-native thread2] 2026-12-01 addmesh-wire (ngl_side.h): WaitForWorker, for callers outside this file.
void WaitForWorkerIdle() { WaitForWorker(); }

// [native1201] 2026-12-07 FPS-CHECK F3 (ngl_side.h): the list sends the sky's and the takes' bookkeeping already count
uint64_t ListSends() { return g_list_sends.load(std::memory_order_relaxed); }

void OnListSend(uint8_t* base) {
  WaitForWorker();  // side212: the last frame is drawn before this one counts as sent
  g_frame_after_job.store(false, std::memory_order_relaxed);  // [clocksweep] batch 2 (the worker idle)
  g_same_list_pending.have = false;
#if defined(COD3_NGL_VK)
  g_job_end_opens_frame.store(false, std::memory_order_relaxed);  // (its render job is done: the hook waited)
  g_at_send.Choose(false);  // [thread2] 2026-12-15
  // [native1201] 2026-12-01 H2b: the worker idle, before this frame is posted: what was freed since the last send is
  // forgotten, and kept (guard) for the held list below (cod3_native_drawn_list), whose entries were taken before
  FreedApply();
  const freed::Guard guard = std::move(freed::g_guard);
  freed::g_guard = freed::Guard{};
#endif
  RefreshModelLightMode();  // fix A phase 1: cod3_ngl_model_light for this list (the worker idle)
  SnapshotMenuBlur(base);  // [rexglue-native thread2] 2026-11-24 N1: the last list's menus' blur by view, now final
  // [rexglue-native thread2] 2026-11-24: the corona probes asked since the last send are this list's: the native
  // frame that draws it is the next frame number (g_frames + 1 below, held or not)
  depthprobe::Seal(g_frames + 1);
  ApplyPendingKeeps();  // [acct2-bro] 2026-11-13 rn83a: the keeps filed since the last send (the worker idle)
  TrimKeptLights();  // [acct2-bro] 2026-11-13 rn80a: (the worker idle)
  LiveMatchedAsk();  // [rexglue-native flicker 2026-11-16] fl1 (debug, off): or the last live frame's, when it was saved
  TakeMatchedShot(base);  // [rexglue-native-render] 2026-11-11 rn48s (debug, off): the last dump's game picture
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  {  // rn47h: the game's draws between the last list send and this one (see g_game_draws_since_send)
    const uint32_t draws = g_game_draws_since_send.exchange(0, std::memory_order_relaxed);
    if (g_effect_order_frames.load(std::memory_order_relaxed) > 0 &&
        g_effect_order_frames.fetch_sub(1, std::memory_order_relaxed) > 0) {
      REXLOG_INFO("cod3: ngl side: rn47h list send {} (frame {}): the game made {} draws since the last one",
                  g_list_sends.load(std::memory_order_relaxed) + 1, g_frames, draws);
    }
  }
#endif
  g_list_sends.fetch_add(1, std::memory_order_relaxed);
  const bool debug = REXCVAR_GET(cod3_debug_ngl_side), live = Live();
  limits::AtListSend(base, live || debug ? g_frames + 1 : g_list_sends.load());  // [rexglue-native-limits] 2026-11-11
  if (!live && (!debug || g_dumps >= DumpCount())) return;
  // side212: the root scene as it is now; the game's nglListSend clears it as soon as this returns
  const uint32_t root = g::ReadU32(base, kRootScene);
  // [acct2-bro] 2026-11-12 rn58a (cod3_native_drawn_list): this list's nodes are taken now, before nglListSend hands
  // them to the render job, and the frame drawn now is the list before, which the game has drawn (the hook waited for
  // its render job: WaitForRenderJobFirst). A list held for more than a quarter of a second is dropped (a level
  // loaded in between: its objects are gone).
  if (live && REXCVAR_GET(cod3_native_drawn_list)) {
    static Taken held;
    static bool have = false;
    static uint64_t held_frame = 0;
    static std::chrono::steady_clock::time_point held_at;
    ++g_frames;
    framekinds::Taken(g_frames);  // [acct2-bro] 2026-11-29 fk1 (cod3_debug_frame_kinds)
    updates::Taken(g_frames);     // [acct2-bro] 2026-11-29 fk2 (cod3_native_light_reach_updates)
    Taken now;
    TakeScene(base, root, 0, now.quads, now.census);
    const auto at = std::chrono::steady_clock::now();
    static int64_t held_input_ns = 0;  // [microstutter]
    static int64_t held_clock = 0;  // [acct2-bro] 2026-11-14 rn92c: the held list's frame's clock
    // stuck0fix (AUDIT32 S1, S5): a level was left since it was taken (OnLevelExit): its objects are gone, not drawn
    if (g_drop_held_list.exchange(false, std::memory_order_relaxed)) have = false;
    if (have && at - held_at < std::chrono::milliseconds(250)) {
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
      g_live_clock_us = held_clock;
      g_live_input_ns = held_input_ns;  // [microstutter]
      FilterHeld(base, held, guard);  // [native1201] 2026-12-01 H2b: only its entries made from freed memory go
#endif
      LiveFrame(base, root, held_frame, &held);
    }
    held = std::move(now);
    have = true;
    held_frame = g_frames;
    held_at = at;
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
    held_clock = FrameClockNow();
    held_input_ns = cod3::native_input::LastReadNs();  // [microstutter]
#endif
    return;
  }
  // rn42m: cod3_debug_ngl_side_shot_burst frames in a row at each moment (1: the moment alone, as before)
  if (++g_frames % DumpEvery() < DumpBurst() && g_frames >= DumpEvery() && debug && g_dumps < DumpCount()) {
    ++g_dumps;
    Dump(base, root, g_frames);
    if (g_dumps == 3 || g_dumps == 6) ReadNextDraws();
    return;
  }
  if (!live) return;
  framekinds::Taken(g_frames);  // [acct2-bro] 2026-11-29 fk1 (cod3_debug_frame_kinds)
  updates::Taken(g_frames);     // [acct2-bro] 2026-11-29 fk2 (cod3_native_light_reach_updates)
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  g_live_input_ns = cod3::native_input::LastReadNs();  // [microstutter] 2026-12-21
  g_live_clock_us = FrameClockNow();  // [acct2-bro] 2026-11-14 rn92c (the worker is idle: WaitForWorker above)
#endif
  // [clocksweep] batch 2: posted by OnListSent, after the game's send and this list's render job
  if (SameListOn()) {
    bool posted = false;
#if defined(COD3_NGL_VK)
    // [rexglue-native thread2] 2026-12-15 solids at the send. Not the frames that start ngl_vk (g_state): they go after
    // the render job as before, so nothing new runs beside the first jobs.
    posted = REXCVAR_GET(cod3_native_solids_at_send) && REXCVAR_GET(cod3_native_worker) && ModelLightFromGame() &&
             g_state == 1;
    g_at_send.Choose(posted);
    // Set before the send queues the job. The compare run holds this thread, so there it waits for the job as before.
    const bool job_beside = posted && REXCVAR_GET(cod3_native_render_job_beside) && WaitForRenderJobFirst() &&
                            !SolidsAtSend::CheckThis(g_frames);
    g_job_end_opens_frame.store(job_beside, std::memory_order_relaxed);
    takepass::NoteSunSeed(base, posted);
    if (posted) PostToWorker(base, root, g_frames);
    if (job_beside) return;  // OnRenderJobEnd does the rest
#endif
    g_same_list_pending = SameListPending{true, root, g_frames, posted};
    return;
  }
  if (REXCVAR_GET(cod3_native_worker)) {
    PostToWorker(base, root, g_frames);
    return;
  }
  LiveFrame(base, root, g_frames);
}

// [rexglue-native thread2 clocksweep] 2026-12-08 batch 2: true when OnListSend left this list's frame for OnListSent.
bool DrawAfterRenderJob() { return g_same_list_pending.have; }

// After nglListSend returned and the caller waited for the list's render job (ngl_census.cpp): the job's late products
// (effect flushes, heat haze, rain, kept lights) are this list's now. The worker is idle (OnListSend waited for it and
// nothing was posted since), so the keeps filed by the job are applied as OnListSend applies the last list's.
void OnListSent(uint8_t* base) {
  if (!g_same_list_pending.have) return;
  const SameListPending p = g_same_list_pending;
  g_same_list_pending.have = false;
#if defined(COD3_NGL_VK)
  if (p.posted) {  // [thread2] 2026-12-15: the worker is in this frame: the keeps wait for the next send
    g_at_send.Open(true);
    if (SolidsAtSend::CheckThis(p.frame)) WaitForWorker();
    return;
  }
#endif
  ApplyPendingKeeps();
  TrimKeptLights();
  g_frame_after_job.store(true, std::memory_order_relaxed);
  if (REXCVAR_GET(cod3_native_worker)) {
    PostToWorker(base, p.root, p.frame);
    return;
  }
  LiveFrame(base, p.root, p.frame);
}

void OnRenderJobEnd() {
#if defined(COD3_NGL_VK)
  if (g_job_end_opens_frame.exchange(false, std::memory_order_relaxed)) g_at_send.Open(true);
#endif
}

void EffectListCounts(uint64_t* same, uint64_t* older, uint64_t* remapped) {
  *same = g_fx_same.load(std::memory_order_relaxed);
  *older = g_fx_older.load(std::memory_order_relaxed);
  *remapped = g_fx_remapped.load(std::memory_order_relaxed);
}

// [rexglue-native thread2] 2026-12-01 native-only (owner 2026-12-01: "emulation is no-longer a goal, we need native
// only"). Before this, each way native Vulkan could fail to start fell back to the emulated Xbox 360 GPU: the setting
// off, the graphics already started or no GPU plugin, Direct3D 12 chosen on Windows, no Vulkan loader, the plugin's
// host backend not loading, a build without ngl_vk. Now there is no other renderer: the start says what is missing
// and the program ends, on both systems.

namespace {

#if defined(COD3_MP)
constexpr const char* kStartTitle = "Call of Duty 3 multiplayer";
constexpr const char* kStartLog = "cod3mp.log";
#else
constexpr const char* kStartTitle = "Call of Duty 3";
constexpr const char* kStartLog = "cod3.log";
#endif

// Says why native Vulkan can't start and ends the program. Before the window opens (OnPreSetup), so nothing of the
// player's is lost: the settings and saves aren't open yet. Windows: the SDK's message box (its title set by
// ui/start_problem.h Install, SDK patch 0183). Linux: the SDK's message goes to stderr only, so SDL's own dialog too
// (SDL_ShowSimpleMessageBox; with no desktop to show it on, stderr and the log still have the text). Exit code 4 (1
// and 3 are ui/start_problem.h's).
[[noreturn]] void StopWithoutNativeVulkan(const std::string& what_is_missing, const std::string& what_to_do) {
  const std::string text = std::string(kStartTitle) + " draws with Vulkan, and Vulkan can't start on this PC:\n\n" +
                           what_is_missing + "\n\n" + what_to_do + "\n\nThe log: userdata/logs/" + kStartLog +
                           " in the game's folder.";
  REXLOG_ERROR("cod3: native Vulkan can't start: {} ({})", what_is_missing, what_to_do);
  rex::FlushLogging();
  rex::ShowSimpleMessageBox(rex::SimpleMessageBoxType::Error, text);
#if defined(_WIN32)
  TerminateProcess(GetCurrentProcess(), 4);  // as EndProcess (cod3_app.cpp): no DLL detach code after this
#else
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kStartTitle, text.c_str(), nullptr);
#endif
  std::_Exit(4);
}

constexpr const char* kUpdateDriver =
    "Install or update the graphics card's driver (on Linux, also the Vulkan loader and your card's Vulkan driver: "
    "Mesa's for AMD and Intel), then start the game again.";

// cod3_test_native_vulkan_missing: the step a test start pretends failed ("" = none).
bool TestMissing(const char* step) { return REXCVAR_GET(cod3_test_native_vulkan_missing) == step; }

#if defined(COD3_NGL_VK)
// What the plugin's host backend asks of Vulkan, checked here first so a PC without it gets a message that names what
// is missing, not the SDK's "Graphics presentation setup failed" in the log alone (rex_app.cpp SetupPresentation has no
// message box for that). The host backend makes its device as the emulated GPU's Vulkan backend does
// (graphics/host/graphics_system.cpp CreateProvider: VulkanProvider::Create(true, with_presentation)), so the same
// needs (ui/vulkan/vulkan_instance.cpp Create, vulkan_device.cpp CreateIfSupported):
//  - an instance (Vulkan 1.0 is enough: the SDK asks for 1.0 when the loader has no vkEnumerateInstanceVersion, and
//    ngl_vk's own instance is 1.0, ngl_vk.c) with VK_KHR_surface and the system's window surface: VK_KHR_win32_surface
//    on Windows, VK_KHR_xcb_surface or VK_KHR_wayland_surface on Linux;
//  - a device with a graphics queue, VK_KHR_swapchain, and the features independentBlend, fragmentStoresAndAtomics and
//    vertexPipelineStoresAndAtomics. ngl_vk on that device asks for nothing more (ngl_vk_init_on_device). A device the
//    SDK's vulkan_device setting names is tried first there, then every one: any device that passes is enough here.
// The loader is the one ngl_vk opens (ngl_vk_loader: libvulkan.so.1, vulkan-1.dll); this takes its
// vkGetInstanceProcAddr and makes a throwaway instance, about the cost of the SDK's own at the start.
namespace vulkan_check {

#if defined(_WIN32)
constexpr const char* kLoaderFile = "vulkan-1.dll";  // the name ngl_vk opens (ngl_vk.c NGL_VK_LOADER_FILE)
#else
constexpr const char* kLoaderFile = "libvulkan.so.1";
#endif

struct Problem {
  std::string missing;  // empty: none
  std::string to_do;
};

std::string VersionText(uint32_t version) {
  return std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version)) + "." +
         std::to_string(VK_API_VERSION_PATCH(version));
}

PFN_vkGetInstanceProcAddr LoaderEntry(const char* loader_file) {
#if defined(_WIN32)
  HMODULE module = LoadLibraryA(loader_file);  // already loaded by ngl_vk: this only counts it once more
  return module ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(
                      reinterpret_cast<void*>(GetProcAddress(module, "vkGetInstanceProcAddr")))
                : nullptr;
#else
  void* module = dlopen(loader_file, RTLD_NOW | RTLD_LOCAL);
  return module ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(module, "vkGetInstanceProcAddr")) : nullptr;
#endif
}

Problem Check() {
  const char* loader = ngl_vk_loader();
  if (!loader || TestMissing("loader"))
    return {std::string("No Vulkan loader (") + kLoaderFile + ") was found.", kUpdateDriver};
  const PFN_vkGetInstanceProcAddr get = LoaderEntry(loader);
  if (!get) return {std::string("The Vulkan loader ") + loader + " has no vkGetInstanceProcAddr.", kUpdateDriver};
  const auto enumerate_extensions = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
      get(nullptr, "vkEnumerateInstanceExtensionProperties"));
  const auto create_instance = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
  const auto instance_version =
      reinterpret_cast<PFN_vkEnumerateInstanceVersion>(get(nullptr, "vkEnumerateInstanceVersion"));
  if (!enumerate_extensions || !create_instance)
    return {std::string("The Vulkan loader ") + loader + " is incomplete (no vkCreateInstance).", kUpdateDriver};
  uint32_t loader_version = VK_API_VERSION_1_0;
  if (instance_version) instance_version(&loader_version);

  // The window surface's instance extensions.
  uint32_t count = 0;
  std::vector<VkExtensionProperties> extensions;
  if (enumerate_extensions(nullptr, &count, nullptr) == VK_SUCCESS && count) {
    extensions.resize(count);
    if (enumerate_extensions(nullptr, &count, extensions.data()) != VK_SUCCESS) count = 0;
    extensions.resize(count);
  }
  auto has_instance = [&](const char* name) {
    for (const VkExtensionProperties& e : extensions)
      if (std::strcmp(e.extensionName, name) == 0) return true;
    return false;
  };
  std::vector<const char*> wanted = {"VK_KHR_surface"};
#if defined(_WIN32)
  const char* const kWindowSurfaces[] = {"VK_KHR_win32_surface"};
#else
  const char* const kWindowSurfaces[] = {"VK_KHR_xcb_surface", "VK_KHR_wayland_surface"};
#endif
  const char* window_surface = nullptr;
  for (const char* name : kWindowSurfaces)
    if (!window_surface && has_instance(name)) window_surface = name;
  if (!has_instance("VK_KHR_surface") || !window_surface || TestMissing("surface")) {
    std::string surfaces;
    for (const char* name : kWindowSurfaces) surfaces += std::string(surfaces.empty() ? "" : " or ") + name;
    return {"The Vulkan driver can't draw into a window: it lacks the instance extension " +
                std::string(has_instance("VK_KHR_surface") ? surfaces : "VK_KHR_surface") + " (the loader has Vulkan " +
                VersionText(loader_version) + ").",
            kUpdateDriver};
  }
  wanted.push_back(window_surface);

  VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = kStartTitle;
  app.apiVersion = VK_API_VERSION_1_0;  // what the SDK and ngl_vk need at least
  VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = static_cast<uint32_t>(wanted.size());
  info.ppEnabledExtensionNames = wanted.data();
  VkInstance instance = VK_NULL_HANDLE;
  const VkResult made = TestMissing("instance") ? VK_ERROR_INCOMPATIBLE_DRIVER : create_instance(&info, nullptr, &instance);
  if (made != VK_SUCCESS) {
    if (made == VK_ERROR_INCOMPATIBLE_DRIVER)
      return {"No Vulkan driver here offers Vulkan 1.0 or later (vkCreateInstance: VK_ERROR_INCOMPATIBLE_DRIVER; the "
              "loader has Vulkan " + VersionText(loader_version) + "). The card may have no Vulkan driver installed.",
              kUpdateDriver};
    return {"Vulkan couldn't start (vkCreateInstance error " + std::to_string(static_cast<int>(made)) + ").",
            kUpdateDriver};
  }
  const auto destroy_instance = reinterpret_cast<PFN_vkDestroyInstance>(get(instance, "vkDestroyInstance"));
  const auto enumerate_devices =
      reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(get(instance, "vkEnumeratePhysicalDevices"));
  const auto device_properties =
      reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(get(instance, "vkGetPhysicalDeviceProperties"));
  const auto device_features =
      reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(get(instance, "vkGetPhysicalDeviceFeatures"));
  const auto device_queues = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
      get(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
  const auto device_extensions = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
      get(instance, "vkEnumerateDeviceExtensionProperties"));
  Problem problem;
  if (!destroy_instance || !enumerate_devices || !device_properties || !device_features || !device_queues ||
      !device_extensions) {
    problem = {"The Vulkan driver is incomplete (an instance function is missing).", kUpdateDriver};
  } else {
    std::vector<VkPhysicalDevice> devices;
    count = 0;
    if (enumerate_devices(instance, &count, nullptr) == VK_SUCCESS && count) {
      devices.resize(count);
      if (enumerate_devices(instance, &count, devices.data()) != VK_SUCCESS) count = 0;
      devices.resize(count);
    }
    if (devices.empty() || TestMissing("device")) {
      problem = {"Vulkan found no graphics card (no Vulkan device).",
                 "Check that the graphics card's driver is installed and in use (on a laptop, that the game runs on "
                 "the card that has one). " + std::string(kUpdateDriver)};
    } else {
      std::string lacking;  // each device and what it lacks
      bool any = false;
      for (VkPhysicalDevice device : devices) {
        VkPhysicalDeviceProperties properties = {};
        device_properties(device, &properties);
        VkPhysicalDeviceFeatures features = {};
        device_features(device, &features);
        uint32_t families = 0;
        device_queues(device, &families, nullptr);
        std::vector<VkQueueFamilyProperties> queue(families);
        if (families) device_queues(device, &families, queue.data());
        bool graphics = false;
        for (const VkQueueFamilyProperties& q : queue) graphics |= (q.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        uint32_t n = 0;
        std::vector<VkExtensionProperties> device_ext;
        if (device_extensions(device, nullptr, &n, nullptr) == VK_SUCCESS && n) {
          device_ext.resize(n);
          if (device_extensions(device, nullptr, &n, device_ext.data()) != VK_SUCCESS) n = 0;
          device_ext.resize(n);
        }
        bool swapchain = false;
        for (const VkExtensionProperties& e : device_ext)
          swapchain |= std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
        std::vector<std::string> missing;
        if (!graphics) missing.emplace_back("a graphics queue");
        if (!swapchain) missing.emplace_back("the extension " VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if (!features.independentBlend) missing.emplace_back("the feature independentBlend");
        if (!features.fragmentStoresAndAtomics) missing.emplace_back("the feature fragmentStoresAndAtomics");
        if (!features.vertexPipelineStoresAndAtomics) missing.emplace_back("the feature vertexPipelineStoresAndAtomics");
        if (TestMissing("features")) missing.emplace_back("the feature independentBlend (test)");
        if (missing.empty()) {
          any = true;
          REXLOG_INFO("cod3: native Vulkan: {} (Vulkan {}) has what the game needs", properties.deviceName,
                      VersionText(properties.apiVersion));
          break;
        }
        std::string list;
        for (size_t i = 0; i < missing.size(); ++i) list += (i ? ", " : "") + missing[i];
        lacking += std::string("\n  ") + properties.deviceName + " (Vulkan " + VersionText(properties.apiVersion) +
                   "): no " + list;
      }
      if (!any)
        problem = {"No graphics card here has what the game's Vulkan renderer needs:" + lacking,
                   "Update the graphics card's driver; if it still lacks these, the card is too old for the game."};
    }
    destroy_instance(instance, nullptr);
  }
  return problem;
}

}  // namespace vulkan_check
#endif  // COD3_NGL_VK

}  // namespace

// A Direct3D resource the game is destroying (D3D_DestroyResource 0x822F0DA0, cod3mp 0x822BFAC0), before its memory
// goes: its header, and the data it frees (that function's own cases): 1 vertex buffer, data at +0x18 & ~3 and the
// size in words in +0x1C bits 2-25 (as ReadGeometry reads it); 2 index buffer, data +0x18, bytes +0x1C; 3 texture,
// the base page (fetch word 1, +0x20) and the mip page (fetch word 5, +0x30). Any thread.
void NoteFreedResource(uint8_t* base, uint32_t resource) {
#if defined(COD3_NGL_VK)
  if (!g_native.load(std::memory_order_relaxed) || !Pointer(resource)) return;
  const uint32_t common = g::ReadU32(base, resource);
  freed::Range range;
  uint32_t pages[2] = {};
  switch (common & 0xF) {
    case 1: {
      const uint32_t f0 = g::ReadU32(base, resource + kBufferFetch), f1 = g::ReadU32(base, resource + kBufferFetch + 4);
      range.lo = freed::Physical(GuestAddress(f0 & ~3u));
      range.hi = range.lo + ((f1 >> 2) & 0xFFFFFFu) * 4;
      // the sky reads its vertex address through BufferData (SkyMesh's key); the same place unless the E-view check
      // (cod3_debug_ngl_side_e_view_page) moves it, then that place is noted too
      const uint32_t sky_lo = freed::Physical(GuestAddress(BufferData(f0)));
      if (sky_lo != range.lo) {
        std::lock_guard<std::mutex> lock(freed::g_mutex);
        freed::g_buffers.push_back(freed::Range{sky_lo, sky_lo + (range.hi - range.lo)});
      }
      break;
    }
    case 2:
      range.lo = freed::Physical(GuestAddress(g::ReadU32(base, resource + kBufferFetch)));
      range.hi = range.lo + g::ReadU32(base, resource + kBufferFetch + 4);
      break;
    case 3:
      pages[0] = g::ReadU32(base, resource + kFetchConstant + 4) ? TexturePage(g::ReadU32(base, resource + 0x20)) : 0;
      pages[1] = g::ReadU32(base, resource + 0x30) ? TexturePage(g::ReadU32(base, resource + 0x30)) : 0;
      break;
    default:
      break;
  }
  std::lock_guard<std::mutex> lock(freed::g_mutex);
  freed::g_headers.push_back(resource);
  if (range.hi > range.lo) freed::g_buffers.push_back(range);
  for (const uint32_t page : pages)
    if (page) freed::g_pages.push_back(page);
#else
  (void)base;
  (void)resource;
#endif
}

// An NGL texture the game releases (kReleaseTexture 0x8213F8A0, cod3mp 0x82157680), before it is freed: the texture
// itself, and its two Direct3D textures (+0x14, +0x1C, the ones that function releases) with their base and mip pages.
// Those pages are noted here too because a texture whose memory the game owns (its +0x18 bit 3: kept in a loaded
// pack) is never given to D3D_DestroyResource, yet its texels go with the pack. Any thread.
// A pack (a loaded .cod chunk) the game unloads (0x82128F20, cod3mp 0x82140C80), before its items' unload callbacks
// and the free of its data areas: every area's place and size (the chunk's +8 area count, +0xC its 0x18-byte area
// records: +0x10 size, +0x14 place, as 0x82129148 and 0x82128C30 read them; docs/formats/cod3.md "Data area
// descriptors"). Meshes keep their vertex and index data in the pack's "physical" area, and their Direct3D buffer
// headers in its "image" area, and their unload (AssetUnload_MESH_2 -> 0x8214C240) releases none of them: they go
// with the areas. Any thread.
void NoteFreedChunk(uint8_t* base, uint32_t chunk) {
#if defined(COD3_NGL_VK)
  if (!g_native.load(std::memory_order_relaxed) || !Pointer(chunk)) return;
  const uint32_t areas = g::ReadU32(base, chunk + 8), table = g::ReadU32(base, chunk + 0xC);
  if (areas == 0 || areas > 8 || !Pointer(table)) return;
  std::lock_guard<std::mutex> lock(freed::g_mutex);
  for (uint32_t i = 0; i < areas; ++i) {
    const uint32_t size = g::ReadU32(base, table + 0x18 * i + 0x10), at = g::ReadU32(base, table + 0x18 * i + 0x14);
    if (!Pointer(at) || size == 0) continue;
    const uint32_t lo = freed::Physical(at);
    freed::g_buffers.push_back(freed::Range{lo, lo + size});
  }
#else
  (void)base;
  (void)chunk;
#endif
}

void NoteFreedTexture(uint8_t* base, uint32_t texture) {
#if defined(COD3_NGL_VK)
  if (!g_native.load(std::memory_order_relaxed) || !Pointer(texture)) return;
  uint32_t headers[2] = {}, pages[4] = {};
  for (int k = 0; k < 2; ++k) {
    const uint32_t d3d = g::ReadU32(base, texture + (k ? 0x1Cu : kTextureDirect3D));
    if (!Pointer(d3d) || (g::ReadU32(base, d3d) & 0xF) != 3) continue;
    headers[k] = d3d;
    const uint32_t word1 = g::ReadU32(base, d3d + 0x20), word5 = g::ReadU32(base, d3d + 0x30);
    pages[2 * k] = word1 ? TexturePage(word1) : 0;
    pages[2 * k + 1] = word5 ? TexturePage(word5) : 0;
  }
  std::lock_guard<std::mutex> lock(freed::g_mutex);
  freed::g_ngl_textures.push_back(texture);
  for (const uint32_t h : headers)
    if (h) freed::g_headers.push_back(h);
  for (const uint32_t page : pages)
    if (page) freed::g_pages.push_back(page);
#else
  (void)base;
  (void)texture;
#endif
}

// The game's "unbind and idle" before it frees a texture or a mesh's buffers it drew in the last two frames (its own
// test: the asset's last frame + 1 >= the frame counter). The native worker's frame (the only one that can still be
// reading that memory: the list before it was drawn before this one was posted) finishes; what the free then takes is
// forgotten at the next FreedApply. With cod3_native_targeted_free off, S1's whole drop instead. The main thread.
void OnUnloadFence(const char* why) {
#if defined(COD3_NGL_VK)
  if (!g_native.load(std::memory_order_relaxed)) return;
  if (!REXCVAR_GET(cod3_native_targeted_free)) {
    OnLevelExit(why);  // S1 (thread2 stuck0fix)
    return;
  }
  WaitForWorker();
  FreedApply();  // what was noted before this fence
  ++freed::g_fences;
  freed::g_fence_why = why;
#else
  (void)why;
#endif
}

bool StartNativeVulkan(rex::RuntimeConfig& config) {
  // The retired settings that chose the emulated GPU: a saved value is dropped, once, so the settings file the game
  // writes no longer has it (console_budgets.cpp MigrateGrassSetting does the same for its own).
  for (const char* retired : {"cod3_native_vulkan", "cod3_graphics_api"}) {
    const rex::cvar::Source source = rex::cvar::GetFlagSource(retired);
    if (source == rex::cvar::Source::kDefault) continue;
    REXLOG_INFO("cod3: native Vulkan: {} = {} is retired (the game always draws natively, with Vulkan); dropped",
                retired, rex::cvar::GetFlagByName(retired));
    rex::cvar::ResetToDefault(retired);
  }
  if (config.gpu_plugin.empty()) {  // cod3_no_gpu (cod3_app.cpp): no GPU at all, not another renderer
    REXLOG_WARN("cod3: native Vulkan: not started: no GPU plugin (cod3_no_gpu); nothing draws");
    return false;
  }
  if (config.graphics)  // nothing in the port starts graphics before this; a change that did would be a fallback
    StopWithoutNativeVulkan("Another renderer was started before the native one (a program error).",
                            "Please report this with the log.");
#if defined(COD3_NGL_VK)
  if (const vulkan_check::Problem problem = vulkan_check::Check(); !problem.missing.empty())
    StopWithoutNativeVulkan(problem.missing, problem.to_do);
  // The host backend reads and answers the game's GPU commands (registers, fences, interrupts, swaps) as the
  // emulated GPU does, but draws nothing and hands the draws to no one: the picture is ngl_vk's (Dump, Show).
  // side215: cod3_debug_host_draws hands the backend a table that only counts the game's draws (host_draws).
  if (!TestMissing("plugin"))
    config.graphics = rex::system::LoadGpuPlugin(config.gpu_plugin, "host",
                                                 REXCVAR_GET(cod3_debug_host_draws) ? host_draws::Table() : nullptr);
  if (!config.graphics)
    StopWithoutNativeVulkan("The game's GPU library (the GPU plugin '" + config.gpu_plugin + "', " +
#if defined(_WIN32)
                                "rexgpu-" + config.gpu_plugin + ".dll" +
#else
                                "librexgpu-" + config.gpu_plugin + ".so" +
#endif
                                ", next to the game's program) didn't load or has no host backend.",
                            "Build the game again with the setup tool, so the library comes with it.");
  g_native = true;
  // The coronas' depth test and the aim's focus read the emulated GPU's depth back on the CPU. Without it there is
  // no depth to read, so they trace the world instead (claude-9b's cod3_corona_trace, game/coronas.cpp).
  rex::cvar::SetFlagByName("cod3_corona_trace", "true");
  REXLOG_INFO("cod3: native Vulkan: the GPU emulation is off; ngl_vk draws every frame into the window (the coronas "
              "trace the world: cod3_corona_trace)");
  return true;
#else
  StopWithoutNativeVulkan("This copy of the game was built without its native renderer (ngl_vk: Vulkan's headers or "
                          "glslc were missing when it was built), and it has no other.",
                          "Build the game again with the setup tool (it checks for what ngl_vk needs).");
#endif
}

bool NativeStarted() { return g_native.load(std::memory_order_relaxed); }

// Diagnostics: which shader pairs the grass's draws use (draws kGrassDrawProbed to kGrassCensusEnd), to see whether
// the grass is drawn with more than the one vertex shader translated in grass.vert.
constexpr int kGrassCensusEnd = kGrassDrawProbed + 2000;
std::mutex g_grass_census_mutex;
std::map<std::pair<uint32_t, uint32_t>, int> g_grass_census;

void CountGrassShaders(uint8_t* base, int index) {
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t vs = g::ReadU32(base, device + kDeviceVertexShader), ps = g::ReadU32(base, device + kDevicePixelShader);
  const uint32_t vs_block = GrassReadable(vs) ? g::ReadU32(base, vs + 0x1C) : 0;
  const uint32_t ps_block = GrassReadable(ps) ? g::ReadU32(base, ps + 0x18) : 0;
  std::lock_guard<std::mutex> lock(g_grass_census_mutex);
  ++g_grass_census[{vs_block, ps_block}];
  if (index != kGrassCensusEnd - 1) return;
  std::string text;
  for (const auto& [pair, count] : g_grass_census) {
    char item[64];
    std::snprintf(item, sizeof item, " vs %08X ps %08X: %d;", pair.first, pair.second, count);
    text += item;
  }
  REXLOG_INFO("cod3: ngl side: grass draws {} to {} by shader block:{} pixel c255 ({} {} {} {})", kGrassDrawProbed,
              kGrassCensusEnd - 1, text, g::ReadF32(base, device + kDevicePixelConstants + 255 * 16),
              g::ReadF32(base, device + kDevicePixelConstants + 255 * 16 + 4),
              g::ReadF32(base, device + kDevicePixelConstants + 255 * 16 + 8),
              g::ReadF32(base, device + kDevicePixelConstants + 255 * 16 + 12));
}

thread_local uint32_t t_pass_object = 0;  // side91: the object whose pass is being drawn (a gun's), else 0
thread_local uint32_t t_front_object = 0;  // side116: the same, kept for all of the pass's draws (until the next pass)
thread_local uint32_t t_lit_object = 0;  // side184: every pass's object, kept for its draws (until the next pass)
// [rexglue-native] 2026-11-09 rn25c: whether this pass's light block (kModelLights, kModelLightRows) is its object's.
// 0x82142F20, the pass's parameters, refills the block (0x82142360) only while the scene being drawn has its +0x328
// set ([0x8290E9AC]+0x328, the scene's render target; dev/waw-decomp/cod3/decomp/82140000.c line 2549). rn25c: by
// frame 2900 of The Mace 360,000 lit draws came in passes of scenes whose +0x328 is 0 (A8AC7000, A8AC7550; from
// 0x82144364), with whatever block the last refill left (row xx 0.58, no point light), and each overwrote its
// object's kept light. Now only passes that refill it. (rn25b's "the soldier's rows don't match" was wrong: those GPU
// fabric draws were the view model's sleeves, c16 the eye; the soldier's kept rows, 0.198, were the same before and
// after this change.)
thread_local bool t_light_block_filled = false;

// side103: the shaders the rest of the world is drawn with. Once in play (the mesh section probe's draw count), each
// new pixel shader at any draw, up to kShadersCensused, is saved with its vertex shader (ngl-side-draw<N>-vs/-ps-*.bin;
// results/acct2-bro-tools/match_shader.py names them) and logged with its pixel constants: the lightmapped surfaces'
// scale and added light (c16, c17 in shader_F38DD169E44123DB) among them.
constexpr int kShadersCensused = 64;  // side155: 64 (24 were filled before the vehicles and the ground's blend)

// side155: the textures bound at a draw (each texture fetch constant's slot, base and format), to tell which material
// a censused pixel shader draws (SurveyMaterial lists each material's textures the same way)
std::string BoundTextures(uint8_t* base, uint32_t device) {
  std::string text;
  for (int f = 0; f < kFetchConstants; ++f) {
    const uint32_t at = device + kDeviceFetchConstants + kFetchConstantBytes * static_cast<uint32_t>(f);
    const uint32_t word0 = g::ReadU32(base, at), word1 = g::ReadU32(base, at + 4);
    if ((word0 & 3) != 2 || !word1) continue;
    char item[48];
    std::snprintf(item, sizeof item, " tf%d %08X/%u", f, word1 & ~0xFFFu, word1 & 0x3F);
    text += item;
  }
  return text.empty() ? " none" : text;
}

void CensusShader(uint8_t* base, uint32_t call_site) {
  static std::atomic<bool> done{false};
  static std::mutex census_mutex;
  static std::unordered_set<uint32_t> seen;
  static int saved = 0;
  if (done.load(std::memory_order_relaxed)) return;
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t vertex_shader = g::ReadU32(base, device + kDeviceVertexShader);
  const uint32_t pixel_shader = g::ReadU32(base, device + kDevicePixelShader);
  int index;
  {
    std::lock_guard lock(census_mutex);
    if (saved >= kShadersCensused) {
      done.store(true, std::memory_order_relaxed);
      return;
    }
    if (!seen.insert(pixel_shader).second) return;
    index = saved++;
  }
  REXLOG_INFO("cod3: ngl side: shader census {} (a draw from {:08X}): vertex shader {:08X}, pixel shader {:08X}; pixel "
              "constants:{}",
              index, call_site, vertex_shader, pixel_shader,
              ConstantsText(base, device + kDevicePixelConstants, nullptr));
  REXLOG_INFO("cod3: ngl side: shader census {} (frame {}): textures bound:{}", index, g_frames,
              BoundTextures(base, device));
  const std::string prefix = "ngl-side-draw" + std::to_string(index);
  SaveShader(base, vertex_shader, 0x368, 0x1C, true, prefix);
  SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
}

#if defined(COD3_NGL_VK) && !defined(COD3_MP)
// [rexglue-native] 2026-11-09 rn20: the per-pixel lit models' shaders as the game draws them. The Mace's near soldier
// is far darker natively than in the game with the same sun and irradiance rows on both sides (rn18), and neither the
// native sun shadow, the light set's own lights nor the rows change that (rn19). So: each new pixel shader at a lit
// model's draw whose constant table names IrradianceCoeffs_0, up to kModelShadersProbed, is saved with its vertex
// shader (ngl-side-model<N>-vs/-ps) and logged with its object, its pixel and vertex constants and its textures, to
// compare with what the native mesh shader does. Debug only (cod3_debug_ngl_side).
constexpr size_t kModelShadersProbed = 6;
void ProbeModelShader(uint8_t* base, uint32_t call_site, uint32_t object) {
  static std::mutex mutex;
  static std::vector<uint32_t> probed;
  static std::unordered_set<uint32_t> other;  // shaders already found not to name the rows
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t pixel_shader = g::ReadU32(base, device + kDevicePixelShader);
  int index = -1;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (probed.size() >= kModelShadersProbed || other.count(pixel_shader) ||
        std::find(probed.begin(), probed.end(), pixel_shader) != probed.end()) {
      return;
    }
    if (!ShaderNames(base, pixel_shader, 0x28, "IrradianceCoeffs_0")) {
      if (other.size() < 1024) other.insert(pixel_shader);
      return;
    }
    index = static_cast<int>(probed.size());
    probed.push_back(pixel_shader);
  }
  const std::string prefix = "ngl-side-model" + std::to_string(index);
  const uint32_t vertex_shader = g::ReadU32(base, device + kDeviceVertexShader);
  REXLOG_INFO("cod3: ngl side: {} (object {:08X}, a draw from {:08X}, frame {}): vertex shader {:08X}, pixel shader "
              "{:08X}; textures bound:{}",
              prefix, object, call_site, g_frames, vertex_shader, pixel_shader, BoundTextures(base, device));
  REXLOG_INFO("cod3: ngl side: {}: pixel constants:{}", prefix,
              ConstantsText(base, device + kDevicePixelConstants, nullptr));
  REXLOG_INFO("cod3: ngl side: {}: vertex constants:{}", prefix,
              ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  SaveShader(base, vertex_shader, 0x368, 0x1C, true, prefix);
  SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
}
#endif

// [rexglue-native] 2026-11-11 rn47w: the light block's two point lights, at a draw whose pass refilled the block
// (cod3_debug_ngl_side_moving_lights). A light already kept (the same place and radius) takes the new color and frame.
void KeepMovingLights(uint8_t* base) {
  for (const uint32_t slot : {0x30u, 0x60u}) {
    float light[8] = {};
    for (uint32_t i = 0; i < 3; ++i) {
      light[i] = g::ReadF32(base, kModelLights + slot + 0x10 + 4 * i);
      light[4 + i] = g::ReadF32(base, kModelLights + slot + 4 * i);
    }
    light[3] = g::ReadF32(base, kModelLights + slot + 0x20);
    bool numbers = true;
    for (const float v : light) numbers = numbers && std::isfinite(v) && std::fabs(v) < 1.0e7f;
    if (!numbers || !(light[3] > 0.0f) || !(light[4] + light[5] + light[6] > 0.0f) || light[4] < 0.0f ||
        light[5] < 0.0f || light[6] < 0.0f) {
      continue;
    }
    const uint64_t now = g_frames;
    std::lock_guard<std::mutex> lock(g_moving_light_mutex);
    bool kept = false;
    for (MovingLight& m : g_moving_lights) {
      if (std::fabs(m.light[0] - light[0]) < 0.5f && std::fabs(m.light[1] - light[1]) < 0.5f &&
          std::fabs(m.light[2] - light[2]) < 0.5f && m.light[3] == light[3]) {
        std::memcpy(m.light, light, sizeof light);
        m.seen = now;
        kept = true;
        break;
      }
    }
    if (kept) continue;
    // one seen too long ago makes room
    for (size_t k = 0; k < g_moving_lights.size();) {
      if (g_moving_lights[k].seen + 8 < now) {
        g_moving_lights.erase(g_moving_lights.begin() + static_cast<std::ptrdiff_t>(k));
      } else {
        ++k;
      }
    }
    if (g_moving_lights.size() >= kMaxMovingLights) continue;
    MovingLight m;
    std::memcpy(m.light, light, sizeof light);
    m.seen = now;
    g_moving_lights.push_back(m);
  }
}

}  // namespace cod3::ngl_side
