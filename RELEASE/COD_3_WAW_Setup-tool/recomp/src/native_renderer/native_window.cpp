// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see native_window.h. From
// World at War's waw_native_window.cpp ([waw-decomp-waw] 2026-11-11 round 5), ported from Call of Duty 2's
// native_window.cpp (waw-decomp's step 4z61) and through it from Call of Duty 3's ngl_side.cpp (StartNativeVulkan,
// Show, ShowOnGpu, HoldQueue), which rexglue-native and acct2-bro wrote and measured.

#include "native_renderer/native_window.h"

#include <utility>

#include <rex/logging.h>
#include <rex/system/gpu_plugin.h>

#include "native_renderer/hand_over_log.h"
#include "native_renderer/window_size.h"

#if defined(NATIVE_RENDERER_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#include <rex/system/interfaces/graphics.h>
#include <rex/system/kernel_state.h>

#include "native_renderer/cpu_upload.h"
#include "native_renderer/window_device.h"
#include "native_renderer/window_painter.h"
#endif

namespace native_renderer {

class NativeWindow::Parts {
 public:
  explicit Parts(const char* game) : game(game), log(game) {}

  std::string game;
  bool native = false;  // set once, before the game starts (Start)
  WindowSize size;
  HandOverLog log;
#if defined(NATIVE_RENDERER_NGL_VK)
  bool on_gpu = false;  // ngl_vk draws on the window's device
  bool failed = false;  // the window can't be given pictures: nothing more is tried
  int gpu_failures = 0;  // hand-overs on the GPU that failed in a row
  uint32_t width = 0, height = 0;  // ngl_vk's picture
  WindowDevice device;
  CpuUpload upload;
  // Never destroyed: its thread may still be painting when the program ends
  WindowPainter* const painter = new WindowPainter;
#endif
};

NativeWindow::NativeWindow(const char* game) : parts_(std::make_unique<Parts>(game)) {}
NativeWindow::~NativeWindow() = default;

bool NativeWindow::On() const { return parts_->native; }
void NativeWindow::Watch(rex::ui::Window* window) { parts_->size.Watch(window); }
void NativeWindow::Unwatch(rex::ui::Window* window) { parts_->size.Unwatch(window); }
bool NativeWindow::WindowPixels(uint32_t& width, uint32_t& height) const { return parts_->size.Pixels(width, height); }

bool NativeWindow::Start(rex::RuntimeConfig& config, const std::string& graphics_api,
                         const RexHostRenderer* renderer) {
  Parts& p = *parts_;
#if defined(NATIVE_RENDERER_NGL_VK)
  if (config.graphics || config.gpu_plugin.empty()) {
    REXLOG_WARN("{}: native Vulkan: {}; the emulated GPU draws", p.game,
                config.graphics ? "the graphics already started" : "no GPU plugin");
    return false;
  }
#if defined(_WIN32)
  // The native picture is drawn with Vulkan (the host backend's window is always Vulkan's, and ngl_vk draws on its
  // device), so with Direct3D 12 chosen it stays off and the game keeps the API it was given.
  if (graphics_api == "d3d12") {
    REXLOG_WARN("{}: native Vulkan: needs the Vulkan graphics API, and the game is set to d3d12; the emulated GPU "
                "draws, with Direct3D 12", p.game);
    return false;
  }
#else
  (void)graphics_api;
#endif
  // ngl_vk opens the system's Vulkan loader itself; without one the native picture stays off
  if (!ngl_vk_loader()) {
    REXLOG_WARN("{}: native Vulkan: no Vulkan loader on this PC (ngl_vk can't start); the emulated GPU draws", p.game);
    return false;
  }
  // The host backend reads and answers the game's GPU commands as the emulated GPU does, but draws nothing and hands
  // nothing to the window: the picture is the native side's.
  config.graphics = rex::system::LoadGpuPlugin(config.gpu_plugin, "host", renderer);
  if (!config.graphics) {
    REXLOG_ERROR("{}: native Vulkan: the GPU plugin's host backend didn't load; the emulated GPU draws", p.game);
    return false;
  }
  p.native = true;
  REXLOG_INFO("{}: native Vulkan: the GPU emulation is off; the native renderer draws every frame into the window",
              p.game);
  return true;
#else
  (void)config;
  (void)graphics_api;
  (void)renderer;
  // [waw-decomp] 2026-12-08 native-gaps a0: an error, not a warning (the run counts it): asked for native and drawn
  // by the emulated GPU must never pass silently (HANDOFF-WAW rule 40)
  REXLOG_ERROR("{}: native Vulkan: this build has no ngl_vk (Vulkan headers or glslc missing); the emulated GPU "
               "draws", p.game);
  return false;
#endif
}

#if defined(NATIVE_RENDERER_NGL_VK)

int NativeWindow::StartNglVk(uint32_t width, uint32_t height) {
  Parts& p = *parts_;
  p.width = width;
  p.height = height;
  if (p.device.StartNglVk(width, height)) {
    p.on_gpu = true;
    REXLOG_INFO("{}: native Vulkan: ngl_vk draws on the window's own Vulkan device; pictures go to it on the GPU",
                p.game);
    return 0;
  }
  REXLOG_WARN("{}: native Vulkan: ngl_vk can't draw on the window's Vulkan device ({}); it uses one of its own, and "
              "each picture goes to the window through the CPU", p.game,
              p.device.Device() ? "ngl_vk_init_on_device failed" : "the window isn't drawn by Vulkan");
  return ngl_vk_init(width, height);
}

bool NativeWindow::PictureOnGpu() const { return parts_->on_gpu; }

void NativeWindow::SetPictureSize(uint32_t width, uint32_t height) {
  parts_->width = width;
  parts_->height = height;
}

void NativeWindow::ShowOnGpu(const uint8_t table[3][256]) {
  Parts& p = *parts_;
  if (p.failed) return;
  if (p.painter->Busy()) {  // the last picture is still being painted
    p.log.Dropped();
    return;
  }
  using VulkanPresenter = rex::ui::vulkan::VulkanPresenter;
  rex::ui::Presenter* presenter = p.device.Presenter();
  if (!presenter || !p.device.Device()) {
    p.failed = true;
    REXLOG_WARN("{}: native Vulkan: the native picture can't be shown in the window ({})", p.game,
                !presenter ? "no presenter" : "the presenter isn't Vulkan's");
    return;
  }
  uint32_t words[256];  // red in the low byte, as ngl_vk_output takes it
  for (uint32_t i = 0; i < 256; ++i) {
    words[i] = uint32_t{table[0][i]} | uint32_t{table[1][i]} << 8 | uint32_t{table[2][i]} << 16 | 0xFF000000u;
  }
  bool called = false, drawn = false;
  const bool refreshed = presenter->RefreshGuestOutput(
      p.width, p.height, 16, 9, [&](rex::ui::Presenter::GuestOutputRefreshContext& context) -> bool {
        auto& vulkan_context = static_cast<VulkanPresenter::VulkanGuestOutputRefreshContext&>(context);
        called = true;
        context.SetIs8bpc(true);
        const uint32_t after = vulkan_context.image_ever_written_previously()
                                   ? uint32_t{VulkanPresenter::kGuestOutputInternalStageMask}
                                   : 0u;  // never used: nothing to wait for
        drawn = ngl_vk_output(WindowDevice::HandleBits(vulkan_context.image()),
                              WindowDevice::HandleBits(vulkan_context.image_view()),
                              VulkanPresenter::kGuestOutputFormat, p.width, p.height, after,
                              VulkanPresenter::kGuestOutputInternalLayout,
                              VulkanPresenter::kGuestOutputInternalStageMask,
                              VulkanPresenter::kGuestOutputInternalAccessMask, words) == 0;
        return drawn;
      },
      [&p](rex::ui::Presenter::GuestOutputRefreshTail tail) { p.painter->Run(std::move(tail)); });
  if (called && !drawn && ++p.gpu_failures == 3) {
    p.failed = true;
    REXLOG_WARN("{}: native Vulkan: handing the picture to the window on the GPU failed 3 times; nothing more is shown",
                p.game);
  } else if (drawn) {
    p.gpu_failures = 0;
  }
  p.log.Handed(refreshed, "handed over on the GPU", p.width, p.height);
}

void NativeWindow::ShowPixels(const uint8_t* rgba, uint32_t width, uint32_t height, const uint8_t table[3][256]) {
  Parts& p = *parts_;
  if (p.failed || !rgba || !width || !height) return;
  if (p.painter->Busy()) {  // the last picture is still being painted
    p.log.Dropped();
    return;
  }
  rex::ui::Presenter* presenter = p.device.Presenter();
  const rex::ui::vulkan::VulkanDevice* device = p.device.Device();
  const VkDeviceSize bytes = VkDeviceSize{width} * height * 4;
  if (!presenter || !device || !p.upload.Ready(device, bytes)) {
    p.failed = true;
    REXLOG_WARN("{}: native Vulkan: the native picture can't be shown in the window ({})", p.game,
                !presenter ? "no presenter" : !device ? "the presenter isn't Vulkan's" : "no upload buffer");
    return;
  }
  const bool refreshed = p.upload.Hand(*presenter, rgba, width, height, table, *p.painter);
  p.log.Handed(refreshed, "copied up through the CPU", p.width, p.height);
}

#else

int NativeWindow::StartNglVk(uint32_t, uint32_t) { return -1; }
bool NativeWindow::PictureOnGpu() const { return false; }
void NativeWindow::SetPictureSize(uint32_t, uint32_t) {}
void NativeWindow::ShowOnGpu(const uint8_t[3][256]) {}
void NativeWindow::ShowPixels(const uint8_t*, uint32_t, uint32_t, const uint8_t[3][256]) {}

#endif  // NATIVE_RENDERER_NGL_VK

}  // namespace native_renderer
