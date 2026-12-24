// sound_output_stall_test: holding up the sound thread must not change how fast the output takes sound.
//
// The fault this guards against (SDK patch 0372): PipeWire asks a stream for sound once for every cycle, also for the
// cycles its thread missed while it was held up. SDL ran out of free buffers answering those, took that for a dead
// device and dropped it for good: nothing was heard any more, and the game was asked for a whole buffer in every
// cycle, up to 8 times too fast. SDL drops a device on the main thread, when the program handles its events, so the
// test handles events as a game does (without that the fault doesn't show).
//
// Opens an output as the game does, and a low-latency one in a second process, which makes PipeWire's cycles short for
// every program (Wine games and voice chat do that too). Measures how fast the first output takes sound, holds its
// thread for a while, and measures again. The last line says PASSED or FAILED (exit code 0 or 1).
//
//   clang++ -std=c++20 -Wall -Wextra -I <sdk>/thirdparty/sdl3/include 0372-sound-output-stall-test.cpp
//       <sdk>/out/linux-amd64/Release/libSDL3.a -lm -ldl -lpthread -o sound_output_stall_test
//   ./sound_output_stall_test

#include <SDL3/SDL.h>

#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kFrequency = 48000;
constexpr int kChannels = 6;
constexpr const char* kLowLatencyOption = "--low-latency-program";

// Lets the time pass as a game's main thread does: it keeps handling SDL's events.
void PassTime(int milliseconds) {
  const uint64_t end = SDL_GetTicks() + static_cast<uint64_t>(milliseconds);
  while (SDL_GetTicks() < end) {
    SDL_PumpEvents();
    SDL_Delay(1);
  }
}

// A sound output that plays silence and counts the sound it is asked for.
class SilentOutput {
 public:
  // samples_per_buffer 0: SDL's own choice, as in the game.
  explicit SilentOutput(int samples_per_buffer) {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "pipewire");
    if (samples_per_buffer) SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(samples_per_buffer).c_str());
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec format = {SDL_AUDIO_F32LE, kChannels, kFrequency};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, OnSoundNeeded, this);
    if (stream_) SDL_ResumeAudioStreamDevice(stream_);
  }
  ~SilentOutput() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  SilentOutput(const SilentOutput&) = delete;
  SilentOutput& operator=(const SilentOutput&) = delete;

  bool IsOpen() const { return stream_ != nullptr; }

  // How fast the output takes sound during the next `milliseconds`: 1.0 is real time.
  double MeasureSpeed(int milliseconds) {
    const int64_t samples_before = samples_taken_.load();
    const uint64_t start_ns = SDL_GetTicksNS();
    PassTime(milliseconds);
    const double seconds = static_cast<double>(SDL_GetTicksNS() - start_ns) * 1e-9;
    return static_cast<double>(samples_taken_.load() - samples_before) / (seconds * kFrequency);
  }

  // Holds the sound thread the next time it asks for sound, and returns when the hold is over.
  void HoldSoundThread(int milliseconds) {
    hold_ms_.store(milliseconds);
    while (hold_ms_.load() != 0) PassTime(1);
  }

 private:
  static void SDLCALL OnSoundNeeded(void* self, SDL_AudioStream* stream, int needed_bytes, int /*total_bytes*/) {
    auto* output = static_cast<SilentOutput*>(self);
    if (const int hold = output->hold_ms_.load()) {
      SDL_Delay(static_cast<Uint32>(hold));
      output->hold_ms_.store(0);
    }
    if (needed_bytes <= 0) return;
    const std::vector<uint8_t> silence(static_cast<size_t>(needed_bytes));
    SDL_PutAudioStreamData(stream, silence.data(), needed_bytes);
    output->samples_taken_ += needed_bytes / static_cast<int>(sizeof(float) * kChannels);
  }

  SDL_AudioStream* stream_ = nullptr;
  std::atomic<int64_t> samples_taken_{0};
  std::atomic<int> hold_ms_{0};
};

// Another program with a low-latency output of 128 samples, for as long as this object lives.
class LowLatencyProgram {
 public:
  explicit LowLatencyProgram(const char* this_program) : process_(fork()) {
    if (process_ != 0) return;
    execl(this_program, this_program, kLowLatencyOption, static_cast<char*>(nullptr));
    _exit(127);
  }
  ~LowLatencyProgram() {
    if (process_ <= 0) return;
    kill(process_, SIGTERM);
    waitpid(process_, nullptr, 0);
  }
  LowLatencyProgram(const LowLatencyProgram&) = delete;
  LowLatencyProgram& operator=(const LowLatencyProgram&) = delete;

  static int Run() {
    prctl(PR_SET_PDEATHSIG, SIGTERM);  // never outlives the test
    const SilentOutput output(128);
    if (!output.IsOpen()) return 1;
    pause();
    return 0;
  }

 private:
  const pid_t process_;
};

bool IsRealTime(double speed) { return std::fabs(speed - 1.0) < 0.03; }

int RunTest(const char* this_program) {
  constexpr int kMeasureMs = 3000;
  constexpr int kSettleMs = 1000;  // the buffers that ran empty during a hold are filled again
  const LowLatencyProgram low_latency_program(this_program);
  SilentOutput output(0);
  if (!output.IsOpen()) {
    std::printf("no PipeWire output: %s\nFAILED\n", SDL_GetError());
    return 1;
  }
  PassTime(kSettleMs);
  const double speed_before = output.MeasureSpeed(kMeasureMs);
  std::printf("before any hold: sound is taken at %.3f times real time\n", speed_before);
  bool passed = IsRealTime(speed_before);
  for (const int hold_ms : {10, 30, 100, 350, 1000}) {
    output.HoldSoundThread(hold_ms);
    PassTime(kSettleMs);
    const double speed = output.MeasureSpeed(kMeasureMs);
    std::printf("after a hold of %d ms: %.3f times real time%s\n", hold_ms, speed, IsRealTime(speed) ? "" : "  WRONG");
    std::fflush(stdout);
    passed = passed && IsRealTime(speed);
  }
  std::printf(passed ? "PASSED\n" : "FAILED\n");
  return passed ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], kLowLatencyOption) == 0) return LowLatencyProgram::Run();
  return RunTest(argv[0]);
}
