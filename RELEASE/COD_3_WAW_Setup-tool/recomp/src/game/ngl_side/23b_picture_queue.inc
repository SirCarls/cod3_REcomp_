// [microstutter] 2026-12-21 The native picture's way into the window: every finished picture waits for its show time
// in an image of its own (game/window_pictures.h, game/picture_queue.h). Before, it waited in the only hand-over
// place, and the next picture was thrown away while it did (97 % of the lost pictures, microstutter-1221/TRACE.md).
#if defined(COD3_NGL_VK)
namespace cod3::ngl_side {
namespace {

// Never destroyed: the drawing thread may still use it while the program ends (StopPictureQueue lets go of the window)
std::atomic<presenting::WindowPictures*> g_window_pictures{nullptr};
std::atomic<bool> g_window_pictures_stopped{false};

// The time the drawing thread spends in ngl_vk_output, most of it waiting for the last one to finish on the GPU
struct OutputTimes {
  double total_ms = 0.0, longest_ms = 0.0;
  uint64_t count = 0;
  void Add(double ms) {
    total_ms += ms;
    longest_ms = std::max(longest_ms, ms);
    ++count;
  }
};
OutputTimes g_output_times;

// One picture being shown, one waiting for its time and one being drawn. With two, some are still left out at high
// frame rates (microstutter-1221/FIX.md); a fourth is never used.
constexpr int kPictures = 3;

// cod3_debug_ngl_side_present_trace: one line a picture that reached the screen, all times steady-clock microseconds
void TraceShown(const presenting::WindowPictures::Shown& shown) {
  const presenting::Picture& p = shown.picture;
  if (p.number > static_cast<uint64_t>(std::max(0, REXCVAR_GET(cod3_debug_ngl_side_present_trace)))) return;
  REXLOG_INFO("cod3: ngl side: rn92a present {} hand {} paint {} {} clock {} due {} input {}{}", p.number,
              p.handed_ns / 1000, shown.start_ns / 1000, shown.end_ns / 1000, p.frame_start_ns / 1000,
              p.show_at_ns / 1000, p.input_read_ns / 1000, shown.by_window_thread ? " window" : "");
}

void TraceLeftOut() {
  static int32_t said = 0;
  if (said >= REXCVAR_GET(cod3_debug_ngl_side_present_trace)) return;
  ++said;
  REXLOG_INFO("cod3: ngl side: rn92a present dropped at {}", SteadyUs(std::chrono::steady_clock::now()));
}

// The queue, made at the first picture. nullptr: the window can't take pictures this way (said once).
presenting::WindowPictures* Pictures() {
  if (auto* pictures = g_window_pictures.load(std::memory_order_acquire)) return pictures;
  if (g_window_pictures_stopped.load(std::memory_order_acquire)) return nullptr;
  const rex::ui::vulkan::VulkanDevice* device = nullptr;
  rex::ui::Presenter* presenter = WindowPresenter(device);
  std::unique_ptr<presenting::WindowPictures> made;
  if (presenter && device) {
    const bool trace = REXCVAR_GET(cod3_debug_ngl_side_present_trace) > 0;
    made = presenting::WindowPictures::Create(presenter, device, kPictures,
                                              trace ? TraceShown : presenting::WindowPictures::ShownObserver());
  }
  if (!made) {
    g_feed.failed = true;
    REXLOG_WARN("cod3: ngl side: the native picture can't be shown in the window ({})",
                !presenter ? "no presenter" : !device ? "the presenter isn't Vulkan's" : "no room for its images");
    return nullptr;
  }
  REXLOG_INFO("cod3: ngl side: finished pictures wait for their show times in {} images", kPictures);
  g_window_pictures.store(made.get(), std::memory_order_release);
  return made.release();
}

// The picture's times: its frame's clock, its input, and when it is to be shown (PaceTarget; never held longer than
// the 20 ms it always was)
presenting::WindowPictures::Times TimesNow() {
  constexpr int64_t kLongestHoldNs = 20'000'000;
  presenting::WindowPictures::Times times;
  times.frame_start_ns = g_live_clock_us * 1000;
  times.input_read_ns = g_live_input_ns;
  if (const int64_t target_us = PaceTarget())
    times.show_at_ns = std::min(target_us * 1000, presenting::PicturePainter::Now() + kLongestHoldNs);
  return times;
}

// What became of a hand-over, counted; false when Vulkan refused it
bool CountHandOver(presenting::WindowPictures::HandOver result, const char* way) {
  using HandOver = presenting::WindowPictures::HandOver;
  if (result == HandOver::kLeftOut) {
    ++g_feed.dropped;
    TraceLeftOut();
    return true;
  }
  if (result == HandOver::kFailed) return false;
  ++g_feed.handed;
  if (++g_feed.shown == 1)
    REXLOG_INFO("cod3: ngl side: the native picture goes to the window {} ({}x{}, through the game's gamma table)",
                way, g_shown_width, g_shown_height);
  return true;
}

// On the drawing thread, right after the draw: ngl_vk_output copies the target into the picture's image, so the next
// draw can start while this picture waits.
void HandPictureOnGpu(uint8_t* base) {
  using Clock = std::chrono::steady_clock;
  using presenting::WindowPictures;
  WindowPictures* const pictures = Pictures();
  if (!pictures) return;
  const Clock::time_point start = Clock::now();
  const ShownColors shown = ShownColorsNow(base);
  uint32_t table[256];  // red in the low byte, as ngl_vk_output takes it
  for (uint32_t i = 0; i < 256; ++i) {
    table[i] = uint32_t{shown.table[0][i]} | uint32_t{shown.table[1][i]} << 8 | uint32_t{shown.table[2][i]} << 16 |
               0xFF000000u;
  }
  const WindowPictures::Size size{g_output_width, g_output_height, g_output_shape_x, g_output_shape_y};
  const WindowPictures::HandOver result = pictures->HandDrawn(
      size, TimesNow(), [&](VkImage image, VkImageView view, VkPipelineStageFlags after_stages) {
        const Clock::time_point output_start = Clock::now();
        const bool drawn =
            ngl_vk_output(HandleBits(image), HandleBits(view), WindowPictures::kFormat, size.width, size.height,
                          after_stages, WindowPictures::kReadyLayout, WindowPictures::kReadyStages,
                          WindowPictures::kReadyAccess, table) == 0;
        g_output_times.Add(std::chrono::duration<double, std::milli>(Clock::now() - output_start).count());
        return drawn;
      });
  if (!CountHandOver(result, "on the GPU") && ++g_gpu_hand_over_failures == 3) {
    g_shared_device = false;  // through the CPU from the next frame on
    REXLOG_WARN("cod3: ngl side: the hand-over on the GPU failed 3 times; pictures go through the CPU again");
  }
  g_feed.show_ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// The same for a picture read back from ngl_vk's own device: rgba bytes, through the game's gamma table into the
// presenter's 10-bit words
void HandPictureFromCpu(uint8_t* base, const uint8_t* rgba, uint32_t width, uint32_t height) {
  using Clock = std::chrono::steady_clock;
  presenting::WindowPictures* const pictures = Pictures();
  if (!pictures) return;
  const Clock::time_point start = Clock::now();
  const ShownColors shown = ShownColorsNow(base);
  uint32_t words[3][256];
  for (uint32_t channel = 0; channel < 3; ++channel) {
    for (uint32_t i = 0; i < 256; ++i) {
      const uint32_t v = shown.table[channel][i];
      words[channel][i] = (v << 2 | v >> 6) << (10 * channel);
    }
  }
  const presenting::WindowPictures::Size size{width, height, g_shape_x, g_shape_y};
  const auto result = pictures->HandPixels(size, TimesNow(), [&](uint32_t* pixels) {
    constexpr uint32_t kOpaque = 3u << 30;
    const size_t count = size_t{width} * height;
    for (size_t i = 0; i < count; ++i) {
      const uint8_t* p = rgba + 4 * i;
      pixels[i] = words[0][p[0]] | words[1][p[1]] | words[2][p[2]] | kOpaque;
    }
  });
  static int failures = 0;
  if (!CountHandOver(result, "through the CPU") && ++failures == 3) {
    g_feed.failed = true;
    REXLOG_WARN("cod3: ngl side: the native picture can't be shown in the window (3 hand-overs failed)");
  }
  g_feed.show_ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// With the live lines: what became of the pictures since the start
void LogPictureQueue() {
  auto* pictures = g_window_pictures.load(std::memory_order_acquire);
  if (!pictures) return;
  const presenting::PictureQueue::Counts c = pictures->GetCounts();
  static presenting::PictureQueue::Counts said;
  if (c.left_out_full != said.left_out_full)
    REXLOG_INFO("cod3: ngl side: live: picture queue full: {} new pictures left out (all {} images were waiting)",
                c.left_out_full - said.left_out_full, kPictures);
  if (c.left_out_slow_window != said.left_out_slow_window)
    REXLOG_INFO("cod3: ngl side: live: window slower than the game: {} late pictures left out",
                c.left_out_slow_window - said.left_out_slow_window);
  said = c;
  REXLOG_INFO("cod3: ngl side: live: picture queue: {} handed over, {} shown; left out {} full, {} slow window; "
              "at most {} images in use; {} refused by the window; ngl_vk_output {:.3f} ms on average, {:.3f} at most",
              c.handed, c.shown, c.left_out_full, c.left_out_slow_window, c.most_in_use,
              pictures->RefusedByPresenter(), g_output_times.count ? g_output_times.total_ms / g_output_times.count : 0.0,
              g_output_times.longest_ms);
  g_output_times = OutputTimes{};
}

}  // namespace

void StopPictureQueue() {
  g_window_pictures_stopped.store(true, std::memory_order_release);
  if (auto* pictures = g_window_pictures.load(std::memory_order_acquire)) pictures->Stop();
}

}  // namespace cod3::ngl_side
#else
namespace cod3::ngl_side {
void StopPictureQueue() {}
}  // namespace cod3::ngl_side
#endif  // COD3_NGL_VK
