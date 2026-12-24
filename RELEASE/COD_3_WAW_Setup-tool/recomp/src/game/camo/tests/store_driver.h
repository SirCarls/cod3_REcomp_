// Drives a CamoStore the way the game does, frame by frame: BeginFrame, then the guns drawn in that frame wear their
// camos. Reading happens on the store's own thread, so a test that waits for a camo gives that thread real time.
#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "counting_texture_maker.h"
#include "game/camo/camo_store.h"

namespace cod3::camo::tests {

class StoreDriver {
 public:
  StoreDriver(CountingTextureMaker* maker, const std::filesystem::path& folder)
      : store_(maker, folder, [this](const std::string& line) { log_.push_back(line); }) {}

  StoreSettings settings;
  double seconds_a_frame = 1.0 / 60.0;

  // One frame in which the guns wear `worn`. Returns the store's camo for each, in order (null: not ready).
  std::vector<const LiveCamo*> Frame(const std::vector<std::string>& worn) {
    store_.BeginFrame(settings, seconds_a_frame);
    ++frames_;
    std::vector<const LiveCamo*> camos;
    for (const std::string& id : worn) camos.push_back(store_.Wear(id));
    return camos;
  }

  // Frames wearing `worn` until `done` says so. False when it never did (a few seconds of real time).
  bool FramesUntil(const std::vector<std::string>& worn, const std::function<bool()>& done) {
    for (int frame = 0; frame < kMostWaitingFrames; ++frame) {
      Frame(worn);
      if (done()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }
  // Frames until every camo of `worn` is ready.
  bool FramesUntilWorn(const std::vector<std::string>& worn) {
    for (int frame = 0; frame < kMostWaitingFrames; ++frame) {
      bool all = true;
      for (const LiveCamo* camo : Frame(worn)) all = all && camo;
      if (all) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }
  // Frames until nothing is being read or made any more.
  bool FramesUntilIdle(const std::vector<std::string>& worn) {
    return FramesUntil(worn, [this] { return store_.counts().waiting == 0; });
  }

  CamoStore& store() { return store_; }
  const std::vector<std::string>& log() const { return log_; }
  int frames() const { return frames_; }

 private:
  static constexpr int kMostWaitingFrames = 5000;
  std::vector<std::string> log_;
  CamoStore store_;
  int frames_ = 0;
};

}  // namespace cod3::camo::tests
