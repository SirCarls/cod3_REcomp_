// Makes textures ready away from the drawing thread. Someone asks for a texture before it is needed; worker threads
// read, unpack and prepare it; the drawing thread picks up what is ready, without ever waiting, and hands it to the
// renderer. HD copies, the game's own textures, gun camos and glove skins share one loader, and so share one upload
// allowance a frame and one limit on prepared pixels. TextureMemory beside it is their one limit on graphics memory.
//
// Knows no game, menu, level or renderer: a caller brings the step that turns its file or bytes into pictures.
// Generalized from the camo loader (CamoReadingThread, PicturePreparer, UploadPacer, CamoStore).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "game/texture_loading/prepared_texture.h"

namespace texture_loading {

// Lets a long step stop early once nobody wants its result any more.
class StopSignal {
 public:
  explicit StopSignal(std::shared_ptr<const std::atomic<bool>> stopped) : stopped_(std::move(stopped)) {}
  bool Stopped() const { return stopped_->load(std::memory_order_relaxed); }

 private:
  std::shared_ptr<const std::atomic<bool>> stopped_;
};

// When it is needed. Within one urgency, the nearer (smaller distance) first, then in the order asked.
enum class Urgency : uint8_t {
  kDrawnNow,   // a surface that shows it is being drawn with a stand-in
  kLevelLoad,  // the level's loading screen waits for it (EverythingReady)
  kSoon,       // an area that has loaded and may come into view; a gun that is carried
  kWhenIdle,
};

struct TextureSizes {
  uint64_t working_bytes = 0;  // the most memory the prepare step needs, its file and its result included
  uint64_t texture_bytes = 0;  // the graphics memory its textures will take
};

// Both steps run on a worker thread, once each. They may read files. They must not touch the game's memory, which
// can be given back at any time: the caller copies the pixels a step needs into it when it asks. What else the caller
// wants to know (a camo's mean color) a step stores in an object of the caller's own, to be read only after TakeReady
// has returned the request.
struct TextureRequest {
  std::string name;  // for the log
  Urgency urgency = Urgency::kSoon;
  float distance = 0.0f;              // the caller's own measure of how near it is
  std::optional<TextureSizes> sizes;  // known already; otherwise `measure` finds them, from a file's header say
  std::function<TextureSizes(const StopSignal&)> measure;
  std::function<PreparedTextures(const StopSignal&)> prepare;
};

using RequestId = uint64_t;  // never 0, never used twice

// One texture of a request. A flip book's come one by one, over several frames, and it can't be drawn before its last.
struct ReadyTexture {
  RequestId id = 0;
  uint32_t number = 0, count = 0;  // 0 to count - 1, in order; count 0: refused, there is no texture
  PreparedTexture texture;
  TextureSizes sizes;   // the whole request's
  std::string refusal;  // why, when count is 0

  bool Last() const { return number + 1 >= count; }  // the whole request has been handed over
};

struct LoaderSettings {
  int workers = 1;                       // see SpareWorkers
  uint64_t most_prepared_bytes = 0;      // memory for steps that run and pixels not taken yet. Something larger runs alone
  uint64_t most_upload_bytes_a_frame = 0;  // see UploadAllowance
  double upload_bytes_per_second = 0.0;
};

// Workers that leave the game its own busy threads: the PC's cores less those, and at least 1.
int SpareWorkers(int busy_game_threads);

// Reads and unpacks textures on helper threads, most urgent first, and hands them over ready to draw.
class TextureLoader {
 public:
  explicit TextureLoader(const LoaderSettings& settings);
  ~TextureLoader();  // cancels everything and joins the workers
  TextureLoader(const TextureLoader&) = delete;
  TextureLoader& operator=(const TextureLoader&) = delete;

  // Any thread. None of these waits for a step.
  RequestId Ask(TextureRequest request);
  void Hurry(RequestId id, Urgency urgency, float distance);
  // Nothing more of it is returned, also when part of it has been taken; a step still running is told to stop.
  void Cancel(RequestId id);
  // The same for every request asked for before this. Safe with work in flight, because a step holds copies of all
  // it reads.
  void CancelEverything();

  // The drawing thread, once a frame.
  void BeginFrame(double seconds_since_last_frame, bool loading_screen);
  // The next ready texture within this frame's allowance; none: carry on drawing. Its pixels are the caller's, to free
  // once handed to the renderer. With `least_urgent`, what is less urgent than that stays where it is. If the renderer
  // refuses it, the caller cancels the request and may ask again, for a smaller size or plain pixels.
  std::optional<ReadyTexture> TakeReady(Urgency least_urgent = Urgency::kWhenIdle);

  // Behind a loading screen: works on requests on this thread, beside the workers, until TakeReady has something to
  // return. False when no request is left. Call it with a frame begun as a loading screen's, or TakeReady may refuse.
  bool HelpUntilReady();

  // No kLevelLoad request is waiting, running, or ready and not yet taken whole.
  bool EverythingReady() const;

  struct Progress {
    uint32_t waiting = 0, running = 0, ready = 0;           // requests now
    uint64_t taken = 0, refused = 0, canceled = 0;          // requests so far
    uint64_t prepared_bytes = 0;                            // running steps' and ready pixels'
  };
  Progress GetProgress() const;

 private:
  class Requests;
  std::unique_ptr<Requests> requests_;
};

}  // namespace texture_loading
