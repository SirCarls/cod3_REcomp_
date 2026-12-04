// f2 - "Take a screenshot" (see f2_screenshot.h). [menus-native]
// Call of Duty 3's recomp/src/game/screenshot.cpp, the player's screenshot only (no debug, report or HD compare ones).

#include "f2/f2_screenshot.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>
#include <rex/logging.h>
#include <rex/ui/presenter.h>

#include "f2/f2_console.h"

namespace f2::shot {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kMaxSide = 16384;  // larger captures are taken as broken

std::mutex g_mutex;  // everything below
std::condition_variable g_cv;
std::deque<std::string> g_jobs;  // file names to write
std::filesystem::path g_folder;
CaptureFn g_capture;
std::thread g_worker;
bool g_running = false;
bool g_stop = false;
Clock::time_point g_last_asked{};

std::string Utf8(const std::filesystem::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string Stamp() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[32];
  if (!std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tm)) return "00000000-000000";
  return buf;
}

// Caller holds g_mutex: a name not on disk and not queued.
std::string UniqueName(const std::string& stem) {
  for (int n = 1; n < 1000; ++n) {
    const std::string name = n == 1 ? stem + ".png" : stem + "-" + std::to_string(n) + ".png";
    std::error_code ec;
    if (std::filesystem::exists(g_folder / name, ec)) continue;
    bool queued = false;
    for (const auto& j : g_jobs) queued |= j == name;
    if (!queued) return name;
  }
  return {};
}

bool Valid(const rex::ui::RawImage& image) {
  if (!image.width || !image.height || image.width > kMaxSide || image.height > kMaxSide) return false;
  if (image.stride < size_t(image.width) * 4) return false;
  return image.data.size() >= image.stride * (image.height - 1) + size_t(image.width) * 4;
}

// To <file>.part first, then renamed, so a half-written file never has the real name.
bool WritePng(const rex::ui::RawImage& image, const std::filesystem::path& file, std::string& error) {
  std::vector<uint8_t> rgba(size_t(image.width) * image.height * 4);  // R, G, B from the capture, opaque alpha
  for (uint32_t y = 0; y < image.height; ++y) {
    const uint8_t* src = image.data.data() + size_t(y) * image.stride;
    uint8_t* dst = rgba.data() + size_t(y) * image.width * 4;
    for (uint32_t x = 0; x < image.width; ++x) {
      dst[x * 4 + 0] = src[x * 4 + 0];
      dst[x * 4 + 1] = src[x * 4 + 1];
      dst[x * 4 + 2] = src[x * 4 + 2];
      dst[x * 4 + 3] = 0xFF;
    }
  }
  SDL_Surface* surface =
      SDL_CreateSurfaceFrom(int(image.width), int(image.height), SDL_PIXELFORMAT_RGBA32, rgba.data(), int(image.width * 4));
  if (!surface) {
    error = SDL_GetError();
    return false;
  }
  std::filesystem::path part = file;
  part += ".part";
  const bool ok = SDL_SavePNG(surface, Utf8(part).c_str());
  if (!ok) error = SDL_GetError();
  SDL_DestroySurface(surface);
  std::error_code ec;
  if (!ok) {
    std::filesystem::remove(part, ec);
    return false;
  }
  std::filesystem::rename(part, file, ec);
  if (ec) {
    error = ec.message();
    std::filesystem::remove(part, ec);
    return false;
  }
  return true;
}

void Worker() {
  std::unique_lock<std::mutex> lock(g_mutex);
  for (;;) {
    g_cv.wait(lock, [] { return g_stop || !g_jobs.empty(); });
    if (g_stop) return;
    const std::string file = g_jobs.front();
    const std::filesystem::path folder = g_folder;
    const CaptureFn capture = g_capture;
    lock.unlock();
    rex::ui::RawImage image;
    std::string error;
    const bool got = capture && capture(image) && Valid(image);
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (!got)
      REXLOG_WARN("f2: screenshot {}: no picture from the game yet", file);
    else if (WritePng(image, folder / file, error))
      REXLOG_INFO("f2: screenshot userdata/logs/screenshots/{} ({}x{})", file, image.width, image.height);
    else
      REXLOG_WARN("f2: screenshot {} not saved: {}", file, error);
    lock.lock();
    g_jobs.pop_front();  // only now, so UniqueName still sees it while it is written
  }
}

}  // namespace

void Start(const std::filesystem::path& folder, CaptureFn capture) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_running) return;
    g_folder = folder;
    g_capture = std::move(capture);
    g_stop = false;
    g_running = true;
    g_worker = std::thread(Worker);
  }
  f2::SetScreenshotHandler([] { return Request(); });
}

void Stop() {
  f2::SetScreenshotHandler(nullptr);
  std::thread worker;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_running) return;
    g_stop = true;
    g_running = false;
    worker = std::move(g_worker);
  }
  g_cv.notify_all();
  if (worker.joinable()) worker.join();  // a capture under way finishes first
  std::lock_guard<std::mutex> lock(g_mutex);
  g_jobs.clear();
  g_capture = nullptr;
}

std::string Request() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_running) return {};
  const auto now = Clock::now();
  if (g_last_asked != Clock::time_point{} && now - g_last_asked < std::chrono::milliseconds(500)) return {};
  std::string name = UniqueName("shot-" + Stamp());
  if (name.empty()) return {};
  g_last_asked = now;
  g_jobs.push_back(name);
  g_cv.notify_one();
  return name;
}

}  // namespace f2::shot
