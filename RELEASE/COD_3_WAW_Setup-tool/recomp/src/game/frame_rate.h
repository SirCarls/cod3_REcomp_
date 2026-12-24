// cod3 - frame rate limit (com_maxfps) and the frame rate counter (cg_drawFPS).
//
// com_maxfps is a limit, not a target: the game runs as fast as it can and
// never faster than com_maxfps (0 = no limit). CoD3's own Com_Frame enforces
// it in whole milliseconds with a busy loop, so 144 gave 166 fps and one CPU
// core spun while waiting. A mid-asm hook at the top of Com_Frame (see
// config/default.toml) paces frames on the host clock instead: it sleeps
// most of the wait, keeps exact rates such as 144, and reads com_maxfps
// every frame so a change from the console or the settings applies at once.
//
// Films, the loading screen and some level start pictures are drawn outside
// Com_Frame, in loops and a thread of their own that relied on the console's
// 60 Hz screen to slow them down. Here they ran at about 1000 pictures a
// second whatever the limit said. So the limit also holds where every picture
// passes: PictureSent, called after each one, waits unless the picture belongs
// to a game frame, which BeginFrame has paced already.
//
// The guest's vblank interrupts would otherwise be a second, hidden limit
// (frames wait for the next vblank and drop from 60 straight to 30), so
// Cod3App runs them at 1000 Hz; the video mode the game sees stays 60 Hz.
//
// Windows: Sleep() wakes on the system timer's tick, 15.6 ms unless a program
// asks for 1 ms (timeBeginPeriod), and Windows 11 drops that request while it
// thinks the window is hidden. SetUpHostTiming asks for 1 ms and opts out of
// that (power throttling), and the limiter waits with a high-resolution
// waitable timer, which wakes within a fraction of a millisecond either way.
// The same deadlines as on Linux, so the pacing and the limit don't change.

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

namespace rex::ui {
class Window;
}

namespace cod3 {

// Once at start (Cod3App::OnPreSetup). Windows: 1 ms timer resolution, kept
// when Windows thinks the window is hidden. Linux and macOS: nothing to do,
// their sleeps are precise.
void SetUpHostTiming();

// UI thread, every frame of the overlay: once the game has run for a moment,
// logs one line on how frames are paced and shown (the frame rate limit,
// V-Sync and the present mode, the display's refresh rate, the timer), so a
// player's log says why the frame rate is where it is.
void LogFramePacingOnce(rex::ui::Window* window);

// What the frame rate counter shows: the figures of the last period.
struct FrameStats {
  float fps = 0.0f;       // frames per second over the last update period
  float frame_ms = 0.0f;  // average frame time
  float min_ms = 0.0f;    // fastest frame in the period
  float max_ms = 0.0f;    // slowest frame in the period
  float busy_ms = 0.0f;   // average time the game's main thread worked per frame
                          // (frame_ms minus the wait for com_maxfps)
  int limit = 0;          // com_maxfps (0 = no limit)
  bool valid = false;     // false until the game has run a full period
};

// Holds the frame rate limit and measures the frames.
class FrameRate {
 public:
  static FrameRate& Get();

  // Guest main thread, once per Com_Frame: waits until the next frame may
  // start under `max_fps` (0 or less = no limit), then records the frame.
  void BeginFrame(int max_fps);
  // Guest main thread: how much longer the frame in the making may take before
  // BeginFrame has nothing left to wait for. 0 without a limit.
  std::chrono::nanoseconds TimeLeft() const;

  // Any guest thread, after a picture went to the renderer and with no lock of
  // the game held. The first picture of a game frame passes at once; any other
  // waits until the limit allows the next one.
  void PictureSent();
  // Any guest thread: would a picture sent now pass without a wait? The level
  // loader leaves out the ones that would not, so a low limit can't slow a load.
  bool PictureIsDue();

  // Any thread.
  FrameStats Stats();
  int limit() const { return std::max(0, limit_.load(std::memory_order_relaxed)); }

 private:
  using Clock = std::chrono::steady_clock;
  FrameRate() = default;
  static void WaitUntil(Clock::time_point deadline);
  void Record(Clock::time_point now, double busy_s);
  int PictureLimit() const;
  void LogPictures(Clock::time_point now);  // picture_mutex_ held

  // Pacing (guest main thread only).
  Clock::time_point next_frame_{};
  int paced_fps_ = 0;
  Clock::time_point wait_end_{};  // when the previous frame's wait ended

  // Pictures outside the game's frames (any guest thread).
  std::mutex picture_mutex_;
  Clock::time_point next_picture_{};
  bool game_frame_began_ = false;  // its first picture is still to come
  Clock::time_point pictures_since_{};
  int pictures_ = 0;

  // Counting (guest main thread writes, anyone reads the published stats).
  Clock::time_point last_frame_{};
  Clock::time_point period_start_{};
  int period_frames_ = 0;
  double period_min_s_ = 0.0;
  double period_max_s_ = 0.0;
  double period_busy_s_ = 0.0;

  std::atomic<int> limit_{-1};  // -1 until the first game frame
  std::mutex mutex_;
  FrameStats published_;
};

}  // namespace cod3
