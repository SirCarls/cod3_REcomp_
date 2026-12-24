// The threads that help the drawing thread make a frame's solids.
//
// Run() hands out numbered pieces of work to the helpers and to the calling thread, and returns when all are done.
// Between frames the helpers sleep. They live until the program ends, so a SolidWorkers is never freed.
#pragma once

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif
#if defined(_WIN32)
#include <windows.h>
#endif
#include <xmmintrin.h>

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace cod3::ngl_side {

class SolidWorkers {
 public:
  SolidWorkers() = default;
  SolidWorkers(const SolidWorkers&) = delete;
  SolidWorkers& operator=(const SolidWorkers&) = delete;

  // How many threads, the drawing thread included, suit this PC: all its processors but two, which the game's own
  // thread and its render job keep busy at the same time.
  static int ThreadsForThisPc() {
    return std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 2, 1, kMostThreads);
  }
  static constexpr int kMostThreads = 6;  // beyond this the joining and the renderer's lock take what a thread gives

  // Starts helpers until there are this many beside the calling thread.
  void HaveAtLeast(int helpers) {
    for (; started_ < helpers; ++started_) {
      std::thread([this, number = started_ + 1] { Help(number); }).detach();
    }
  }

  // Calls work(0) to work(pieces - 1), each once, on whichever of `threads` threads is free, this one included. One
  // caller at a time.
  void Run(int threads, size_t pieces, const std::function<void(size_t)>& work) {
    std::unique_lock<std::mutex> lock(mutex_);
    helping_ = threads - 1;
    work_ = &work;
    pieces_ = pieces;
    next_ = 0;
    unfinished_ = pieces;
    rounding_ = _mm_getcsr();
    posted_.notify_all();
    TakePieces(lock);
    finished_.wait(lock, [this] { return unfinished_ == 0; });
  }

 private:
  void Help(int number) {
    NameThisThread("ngl solids " + std::to_string(number));
    MayRunAnywhere();
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
      posted_.wait(lock, [this, number] { return number <= helping_ && next_ < pieces_; });
      _mm_setcsr(rounding_);  // the same rounding as the drawing thread, so the same numbers
      TakePieces(lock);
    }
  }

  void TakePieces(std::unique_lock<std::mutex>& lock) {
    while (next_ < pieces_) {
      const size_t piece = next_++;
      const std::function<void(size_t)>& work = *work_;
      lock.unlock();
      work(piece);
      lock.lock();
      if (--unfinished_ == 0) finished_.notify_one();
    }
  }

  static void NameThisThread(const std::string& name) {
#if defined(__linux__)
    pthread_setname_np(pthread_self(), name.c_str());
#elif defined(_WIN32)
    // Looked up, not imported: Windows before 10 (1607) has no such function.
    using SetDescription = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    if (HMODULE kernel = GetModuleHandleW(L"kernel32.dll")) {
      const auto set = reinterpret_cast<SetDescription>(
          reinterpret_cast<void (*)()>(GetProcAddress(kernel, "SetThreadDescription")));
      if (set) set(GetCurrentThread(), std::wstring(name.begin(), name.end()).c_str());
    }
#else
    (void)name;
#endif
  }

  // On Linux a new thread is held to the processors of the thread that started it, here the drawing thread's few.
  static void MayRunAnywhere() {
#if defined(__linux__)
    cpu_set_t processors;
    CPU_ZERO(&processors);
    const int count = std::min<int>(static_cast<int>(std::thread::hardware_concurrency()), CPU_SETSIZE);
    for (int i = 0; i < count; ++i) CPU_SET(i, &processors);
    pthread_setaffinity_np(pthread_self(), sizeof processors, &processors);  // refused: it stays where it was
#endif
  }

  int started_ = 0;  // the calling thread's own
  std::mutex mutex_;
  std::condition_variable posted_, finished_;
  const std::function<void(size_t)>* work_ = nullptr;
  int helping_ = 0;  // the helpers called on for this work: numbers 1 to this
  size_t pieces_ = 0, next_ = 0, unfinished_ = 0;
  unsigned rounding_ = 0;  // the caller's MXCSR
};

}  // namespace cod3::ngl_side
