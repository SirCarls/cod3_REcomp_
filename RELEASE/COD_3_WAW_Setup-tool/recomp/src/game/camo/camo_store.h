// The camos that are textures right now, on the drawing thread.
//
// A camo is loaded when a gun that wears it is drawn, not when it is chosen: so memory follows what is on screen,
// and any number of camos can be chosen at full size. A camo no gun has worn since the frame before stays loaded
// while all such camos together fit the cache size (so switching back is instant); past that, the one unworn
// longest is given back to the renderer first.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/camo/camo_layer.h"
#include "game/camo/camo_maps.h"
#include "game/camo/camo_motion.h"
#include "game/camo/camo_reading_thread.h"
#include "game/camo/texture_maker.h"
#include "game/camo/upload_pacer.h"

namespace cod3::camo {

// One camo as textures.
struct LiveCamo {
  CamoMaps<uint32_t> maps;               // the renderer's texture numbers; 0 for a map the camo has not
  float scale = 1.0f;
  CamoMotion motion;
  uint64_t bytes = 0;
  uint64_t last_worn_frame = 0;

  // The colour map to draw with now: the only one, or the flip book's current frame.
  uint32_t ColourNow() const {
    return maps.colour_frames.empty() ? 0 : maps.colour_frames[motion.frame() % maps.colour_frames.size()];
  }
  // The camo as it is drawn now, at full strength.
  CamoLayer LayerNow() const;
};

struct StoreSettings {
  double speed_scale = 1.0;            // the player's speed setting for moving camos (0: still)
  uint32_t largest_side = 0;           // the player's cap on a camo's side, in pixels (0: full size)
  uint64_t cache_bytes = 0;            // how much memory unworn camos may keep
  bool decode_blocks_on_cpu = false;   // a debug switch: never hand blocks to the GPU
  bool log_motion = false;             // a debug switch: once a second, a log line for each worn moving camo
};

struct StoreCounts {
  uint32_t refused = 0;      // files refused this session
  uint32_t made = 0;         // camos turned into textures this session
  uint32_t waiting = 0;      // being read, or waiting for their turn to become textures
  uint32_t given_back = 0;   // camos given back to the renderer this session
  uint64_t live_bytes = 0;   // memory of the camos that are textures now
};

class CamoStore {
 public:
  using Log = std::function<void(const std::string&)>;

  CamoStore(TextureMaker* maker, const std::filesystem::path& folder, Log log);

  // Once a frame, before any gun is drawn: moves the moving camos on, asks for the camos worn last frame, makes
  // the next textures and gives back what no longer fits the cache.
  void BeginFrame(const StoreSettings& settings, double seconds_since_last_frame);
  // The camo with this id, if it is ready. Asking marks it as worn this frame and starts loading it when it is not.
  const LiveCamo* Wear(const std::string& id);
  // Whether this camo's file was refused: it won't come, however often it is worn.
  bool IsRefused(const std::string& id) const { return refused_.count(id) != 0; }
  // The renderer forgot every texture (a new level): everything is loaded again when worn.
  void Forget();
  // Files refused so far are tried again when next worn (the player imported again). Any thread.
  void RetryRefused() { retry_refused_ = true; }
  // Everything is read again when next worn: files may have changed under their old names. Any thread.
  void ReadAgain() { read_again_ = true; }
  // The counts as they stood at the end of the last BeginFrame. Any thread.
  StoreCounts counts();

 private:
  struct Upload {            // the camo being turned into textures, a few pictures a frame
    Upload() : next_map(0) {}  // "size_t next_map = 0;" can't be used inside CamoStore by std::optional (clang)
    size_t next_map;           // the place of the next picture in both sets of maps
    std::string id;
    std::string description;   // what the renderer is given, for the log line when it is done
    PreparedCamo prepared;
    LiveCamo made;
  };
  enum class UploadFailure { TableFull, BlocksRefused, PictureRefused };

  PrepareRules RulesNow(const StoreSettings& settings) const;
  void AskForWorn(const PrepareRules& rules);
  void StartNextUpload(uint64_t cache_bytes);
  void ContinueUpload();
  void FinishUpload();
  UploadFailure WhyItFailed(const MakeOutcome& outcome, const GpuPicture& picture);
  void AbandonUpload(UploadFailure failure, uint32_t failed_side);
  PrepareRules RulesFor(const std::string& id, const PrepareRules& rules) const;
  void GiveBackUnwornPastCache(uint64_t cache_bytes);
  // Whether the renderer makes a block texture of this format at all, tried with one block. It tells a GPU that
  // refuses blocks of any size from one that only lacked the memory for a large picture.
  bool BlocksCanBeMade(PixelFormat format);
  void BlocksWereRefused();
  void GiveBack(const LiveCamo& camo);
  void GiveBackEverything();
  void LogMotion(double speed_scale);
  void Publish();
  uint64_t UnwornBytes() const;
  bool WornLately(const LiveCamo& camo) const { return camo.last_worn_frame + 1 >= frame_; }

  TextureMaker* maker_;
  Log log_;
  CamoReadingThread reader_;
  UploadPacer pacer_;
  std::unordered_map<std::string, LiveCamo> live_;
  std::optional<Upload> upload_;
  std::set<std::string> worn_;            // worn since the last BeginFrame and not live yet
  std::set<std::string> worn_last_frame_; // the same for the frame before: what to load now
  std::set<std::string> asked_;           // handed to the reading thread, not finished
  std::set<std::string> refused_;         // can't be used this session: never read again
  std::set<std::string> no_room_;         // the texture table was full: tried again once something is given back
  std::unordered_map<std::string, uint32_t> smaller_side_;   // the renderer couldn't make it: the side to try next
  std::optional<PrepareRules> rules_;     // the rules the live camos were prepared by
  std::atomic<bool> retry_refused_{false}, read_again_{false};
  StoreCounts counts_;
  std::mutex published_guard_;
  StoreCounts published_counts_;          // a copy other threads may read
  uint64_t frame_ = 0;
  bool blocks_refused_ = false;           // the GPU refused a block texture: plain pixels from then on
  double seconds_since_motion_lines_ = 0; // real time since the debug motion log last wrote
  static constexpr double kSecondsBetweenMotionLines = 1.0;
  bool said_no_room_ = false;
};

}  // namespace cod3::camo
