// cod3 - every sound starts in the frame that asks for it. Both programs.
//
// The sound library has one update a frame, and a new sound takes one step in each:
//   1. it is given a voice; FMOD makes a loaded sound ready, or begins to open a stream (speech, music)
//   2. a loaded sound starts; a stream that is open by now is made ready
//   3. the stream starts
// The game runs that update in the middle of its frame, before the effects and events that ask for most sounds, and in
// the campaign it is even a job that waits for the next frame. So a sound starts one to three frames after its scene
// asked for it. That is up to 0.1 s at the console's 30 frames a second, but 0.6 s at 5.
//
// Here the update runs at the end of the frame, after everything that can ask for a sound, and takes all the steps at
// once. What is left is the time a stream's file takes to open. The frame waits for it a little (WaitLimitNs); if it
// takes longer than that, the stream starts in the next frame.
//
// A hitch between the request and the start would leave the sound late for its scene to its end, because the clock
// makes the hitch up for the scene. A long stream then starts as far in as it is late.
//
// The library also gives up a sound that has found no free voice in 11 updates. Here that is the third of a second it
// was on the console.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/thread.h>

#include "game/addresses.h"
#include "game/frame_rate.h"
#include "game/game_time.h"
#include "game/guest.h"
#include "game/program.h"
#include "game/scene_time.h"
#include "game/sound_library.h"
#include "game/sound_sync_log.h"

REXCVAR_DEFINE_BOOL(cod3_sound_starts_at_once, true, "cod3/Game",
                    "Every sound starts in the frame that asks for it, at any frame rate. Off: one to three frames "
                    "later, as the game's sound library does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_sound_sync, false, "cod3/Debug",
                    "Log how long after its scene asked for it each sound starts, and for each sound of 3 seconds or "
                    "more how far the scene moved against it by its end")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_sound_late_ms, 0, "cod3/Debug",
                     "Tests only: start every sound as if its scene had asked for it this much earlier")
    .range(0, 5000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_821151B8);
REX_EXTERN(__imp__sub_824899A8);
REX_EXTERN(__imp__sub_82116248);
REX_EXTERN(__imp__sub_8211A250);
REX_EXTERN(__imp__sub_82117710);
REX_EXTERN(__imp__sub_8253D110);

namespace {
using cod3::GameTime;
using cod3::SceneTime;
using cod3::sounds::Channel;
using cod3::sounds::Sound;
using cod3::sounds::Voice;

constexpr int64_t kMs = timing::kNanosecondsPerMs;

// Starts every sound in the frame that asks for it: it runs the sound library's update at the end of the frame, as
// often as the frame's new sounds need, where the original takes one step a frame.
class SoundStart {
 public:
  // The game wants a sound to be heard. Any thread.
  void Asked(uint8_t* base, uint32_t handle) {
    const std::optional<Sound> sound = Sound::Find(base, handle);
    if (!sound || !sound->IsToPlay() || sound->GetState() >= Sound::State::kPlaying) return;
    const SceneTime scene = SceneTime::Now(base);
    std::lock_guard lock(new_requests_mutex_);
    new_requests_.push_back({handle, scene.level_ms, scene.frame, scene.read_ns});
  }

  // The game's own update of all it wants to hear. It calls or queues the library's update. The client's frame does
  // this half way through; a loading screen, for one, does it on its own.
  void BeginGameUpdate(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kReturnToClientFrame = COD3_ADDR(0x82511DD0, 0x8252E5D0);
    EndFrame(ctx, base);  // in case the last frame was given up before its end
    put_off_ = uint32_t(ctx.lr) == kReturnToClientFrame && REXCVAR_GET(cod3_sound_starts_at_once);
    scene_ = SceneTime::Now(base);
    const timing::FrameTime frame = GameTime().Frame();
    recent_frames_ns_[frame.number % recent_frames_ns_.size()] = frame.real_ns;
    if constexpr (!cod3::kMultiplayer) ++queued_updates_;  // the first thing that the campaign's does
  }
  void EndGameUpdate(PPCContext& ctx, uint8_t* base) {
    if (put_off_) return;
    if (REXCVAR_GET(cod3_sound_starts_at_once)) RunQueuedUpdate(ctx, base);
    scene_.reset();
  }

  // The game calls the library's update, the campaign with the next of its queued jobs. Until the frame's end that is
  // too early, and after it the job is one too many.
  void UpdateLibrary(PPCContext& ctx, uint8_t* base) {
    if (queued_updates_ > 0) --queued_updates_;
    const bool done_already = queued_updates_done_ > 0;
    if (done_already) --queued_updates_done_;
    if (put_off_ || done_already) return;
    __imp__sub_82117710(ctx, base);
    library_updated_ = true;
  }

  // The client's frame has done all that can ask for a sound.
  void EndFrame(PPCContext& ctx, uint8_t* base) {
    if (!put_off_) return;
    put_off_ = library_updated_ = false;
    RunQueuedUpdate(ctx, base);
    if (!library_updated_) {
      cod3::guest::Call own_registers(ctx, base);
      __imp__sub_82117710(own_registers.ctx(), base);
    }
    queued_updates_done_ = queued_updates_;
    scene_.reset();
  }

  // The library is about to go over its sounds. It adds one to a sound's voice searches when it finds no free voice.
  void CountVoiceSearchesInTime(uint8_t* base) {
    constexpr int64_t kConsoleFrameNs = 1'000'000'000 / 30;
    constexpr int kMostSearches = 10;  // one more, and the library gives the sound up
    const int64_t console_frame = GameTime().NowNanoseconds() / kConsoleFrameNs;
    const int passed = int(std::min<int64_t>(console_frame - last_console_frame_, kMostSearches));
    last_console_frame_ = console_frame;
    if (passed == 1 || !REXCVAR_GET(cod3_sound_starts_at_once)) return;
    Sound::ForEach(base, [&](Sound sound) {
      if (!sound.HasVoice() && sound.VoiceSearches() > 0)
        sound.SetVoiceSearches(std::clamp(sound.VoiceSearches() + passed - 1, 0, kMostSearches));
    });
  }

  // The library's look at its voices: it carries out what they were told and moves new ones on by one step.
  void UpdateVoices(PPCContext& ctx, uint8_t* base) {
    TakeNewRequests();
    const bool at_once = REXCVAR_GET(cod3_sound_starts_at_once);
    const int64_t wait_until_ns = at_once && scene_ ? GameTime().NowNanoseconds() + WaitLimitNs() : 0;
    do {
      if (at_once) StartReadyVoices(ctx, base);
      __imp__sub_8211A250(ctx, base);
    } while (at_once && (HasVoiceToStart(base) || WaitedForStream(base, wait_until_ns)));
    NoteStarts(base);
    if (REXCVAR_GET(cod3_debug_sound_sync))
      cod3::SoundSyncLog::Get().Update(ctx, base, scene_ ? *scene_ : SceneTime::Now(base));
  }

 private:
  struct Request {
    uint32_t handle;
    int32_t level_ms;  // the scene's moment that asked
    uint64_t frame;
    int64_t asked_ns;
    uint32_t skipped_ms = 0;  // it started this far in
  };

  // The campaign's game update has queued the library's update as a job that only the game's own thread takes. The
  // thread would come to it in the next frame, at its next wait for such jobs. With others in the queue it stays there.
  static void RunQueuedUpdate(PPCContext& ctx, uint8_t* base) {
    if constexpr (cod3::kMultiplayer) return;  // it calls the update directly
    constexpr uint32_t kWaitForJobs = COD3_ADDR(0x8212A110, 0x82141E50);  // (group)
    constexpr uint32_t kOwnThreadGroup = 0;
    constexpr uint32_t kGroups = cod3::addr::jobs::kQueue + 8;  // pointer; each begins with its unfinished jobs
    const uint32_t groups = cod3::guest::ReadU32(base, kGroups);
    const bool only_this_job = groups && cod3::guest::ReadU32(base, groups) == 1;
    if (only_this_job) cod3::guest::Call(ctx, base).Invoke(kWaitForJobs, {kOwnThreadGroup});
  }

  void TakeNewRequests() {
    std::lock_guard lock(new_requests_mutex_);
    for (const Request& request : new_requests_)
      if (FindRequest(request.handle) == requests_.end()) requests_.push_back(request);
    new_requests_.clear();
  }
  std::vector<Request>::iterator FindRequest(uint32_t handle) {
    return std::ranges::find(requests_, handle, &Request::handle);
  }

  // Whether the voice is made and the library has yet to start it.
  static bool IsToStart(Voice voice, Sound sound) {
    const bool waits = sound.GetState() == Sound::State::kAskedFor || sound.GetState() == Sound::State::kReady;
    return waits && voice.GetState() == Voice::State::kReady && !voice.IsTold(Voice::kStop) && sound.IsToPlay() &&
           !sound.IsToPause();
  }
  static bool HasVoiceToStart(uint8_t* base) {
    bool found = false;
    Voice::ForEach(base, [&](Voice voice) {
      const std::optional<Sound> sound = Sound::Find(base, voice.SoundHandle());
      found |= sound && IsToStart(voice, *sound);
    });
    return found;
  }

  // The library does the same for each sound in its next update. A sound that is only prepared is ready at once too:
  // a script plays it only if it is.
  void StartReadyVoices(PPCContext& ctx, uint8_t* base) {
    Voice::ForEach(base, [&](Voice voice) {
      std::optional<Sound> sound = Sound::Find(base, voice.SoundHandle());
      if (!sound || voice.GetState() != Voice::State::kReady) return;
      if (sound->GetState() == Sound::State::kAskedFor) sound->SetState(Sound::State::kReady);
      if (IsToStart(voice, *sound)) {
        sound->SetState(Sound::State::kPlaying);
        voice.Tell(Voice::kStart);
      }
      if (voice.IsTold(Voice::kStart)) SkipWhatIsLate(ctx, base, voice, *sound);
    });
  }

  // Only a long stream loses its beginning: the hitch is a small part of it, and it would be late for a long time.
  void SkipWhatIsLate(PPCContext& ctx, uint8_t* base, Voice voice, Sound sound) {
    constexpr double kShortestSkipMs = 100.0;
    constexpr double kLongestSkipPart = 1.0 / 20;
    const auto request = FindRequest(voice.SoundHandle());
    if (request == requests_.end() || !voice.IsStream() || voice.Loops() || !voice.CanStartPartWay()) return;
    const double late_ms = LateMs(*request);
    if (late_ms < std::max(kShortestSkipMs, UsualFrameMs()) || late_ms > sound.LengthMs() * kLongestSkipPart) return;
    if (!Channel(ctx, base, voice.ChannelHandle()).SetPositionMs(uint32_t(late_ms * voice.Pitch()))) return;
    request->skipped_ms = uint32_t(late_ms);
    REXLOG_INFO("cod3: a sound of {} ms starts {:.0f} ms in, to be in step with its scene after a hitch",
                sound.LengthMs(), late_ms);
  }

  // How long ago the picture showed the moment that asked. A picture is a frame late itself.
  double LateMs(const Request& request) const {
    if (!scene_ || scene_->time_scale != 1.0) return 0.0;  // slow motion doesn't slow the sound
    constexpr double kAnotherLevelMs = 5000.0;
    const double late_ms = scene_->At(GameTime().NowNanoseconds()) - request.level_ms - UsualFrameMs();
    return late_ms < kAnotherLevelMs ? late_ms + REXCVAR_GET(cod3_debug_sound_late_ms) : 0.0;
  }

  // The shortest of the last few frames, so that a hitch isn't one.
  double UsualFrameMs() const { return double(*std::ranges::min_element(recent_frames_ns_)) / double(kMs); }

  // How long the frame may wait for a stream's file: a tenth of its length, or half of what the frame rate limit would
  // wait at its end anyway.
  int64_t WaitLimitNs() const {
    constexpr int64_t kLongestWaitNs = 100 * kMs;
    const auto a_tenth = int64_t(UsualFrameMs() * double(kMs) / 10);
    return std::min(std::max(a_tenth, int64_t(cod3::FrameRate::Get().TimeLeft().count()) / 2), kLongestWaitNs);
  }
  static bool WaitedForStream(uint8_t* base, int64_t wait_until_ns) {
    if (GameTime().NowNanoseconds() + kMs > wait_until_ns) return false;
    bool opening = false;
    Voice::ForEach(base, [&](Voice voice) {
      if (voice.GetState() != Voice::State::kOpening) return;
      const std::optional<Sound> sound = Sound::Find(base, voice.SoundHandle());
      opening |= sound && sound->IsToPlay();
    });
    if (opening) rex::thread::Sleep(std::chrono::milliseconds(1));
    return opening;
  }

  void NoteStarts(uint8_t* base) {
    Voice::ForEach(base, [&](Voice voice) {
      const auto request = FindRequest(voice.SoundHandle());
      if (request == requests_.end() || voice.GetState() != Voice::State::kPlaying) return;
      if (REXCVAR_GET(cod3_debug_sound_sync)) LogStart(base, voice, *request);
      requests_.erase(request);
    });
    std::erase_if(requests_, [&](const Request& request) { return !Sound::Find(base, request.handle); });
  }
  static void LogStart(uint8_t* base, Voice voice, const Request& request) {
    const std::optional<Sound> sound = Sound::Find(base, request.handle);
    REXLOG_INFO("cod3: sound start: {:08X}, a {} of {} ms, asked for at scene time {} ms, started {} frames and "
                "{:.1f} ms later, {} ms in",
                request.handle, voice.IsStream() ? "stream" : "loaded sound", sound ? sound->LengthMs() : 0,
                request.level_ms, GameTime().Frame().number - request.frame,
                double(GameTime().NowNanoseconds() - request.asked_ns) / double(kMs), request.skipped_ms);
  }

  std::mutex new_requests_mutex_;
  std::vector<Request> new_requests_;

  std::atomic<bool> put_off_ = false;  // the library's update waits for the end of the client's frame

  // The rest belongs to the thread that runs the library's update: the game's own.
  bool library_updated_ = false;    // since the frame's end began
  int queued_updates_ = 0;          // the campaign's jobs that are still to come
  int queued_updates_done_ = 0;     // how many of them have nothing left to do
  std::vector<Request> requests_;  // not started yet
  std::optional<SceneTime> scene_;  // from the game's update to the library's
  std::array<int64_t, 8> recent_frames_ns_{};
  int64_t last_console_frame_ = 0;
};
SoundStart sound_start;

}  // namespace

// void (sound): the sound is to play
REX_HOOK_RAW(sub_821151B8) {
  const uint32_t handle = ctx.r3.u32;
  __imp__sub_821151B8(ctx, base);
  sound_start.Asked(base, handle);
}

// void (float dt, sound manager): the game's update of its sounds, once a frame
REX_HOOK_RAW(sub_824899A8) {
  sound_start.BeginGameUpdate(ctx, base);
  __imp__sub_824899A8(ctx, base);
  sound_start.EndGameUpdate(ctx, base);
}

// void (): the sound library's update
REX_HOOK_RAW(sub_82117710) { sound_start.UpdateLibrary(ctx, base); }

// void (list): closes the gaps in a list of the game's. It is the last thing the client's frame does; with a split
// screen, the last player's.
REX_HOOK_RAW(sub_8253D110) {
  __imp__sub_8253D110(ctx, base);
  sound_start.EndFrame(ctx, base);
}

// void (): a part of the library's update, over all sounds
REX_HOOK_RAW(sub_82116248) {
  sound_start.CountVoiceSearchesInTime(base);
  __imp__sub_82116248(ctx, base);
}

// void (): a part of the library's update, over all voices (nslFmodUpdate)
REX_HOOK_RAW(sub_8211A250) { sound_start.UpdateVoices(ctx, base); }
