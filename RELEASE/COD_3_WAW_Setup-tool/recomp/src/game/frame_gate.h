// The gate between the game's thread and the native renderer's worker, in the middle of one frame.
//
// The worker starts a frame at the game's list send. Most of it (the scene walk and the solids) needs only the list
// itself, but the sky, effects, heat haze and rain are made by the game's render job, which runs at the same time. The
// worker waits here for that job; the game's thread opens the gate when it is done.
//
// One frame at a time: Arm (the worker idle), then one Wait on the worker and at least one Open on the game's thread.
// The first Open counts. A thread about to wait for the worker must Open(false) first, or the two would wait for each
// other for ever; the worker then goes on with what the render job before made.
#pragma once

#include <condition_variable>
#include <mutex>

namespace cod3 {

class FrameGate {
 public:
  // The game's thread, the worker idle, before it is given the frame.
  void Arm() {
    std::lock_guard<std::mutex> lock(mutex_);
    open_ = false;
    job_done_ = false;
  }

  // job_done: the list's own render job has finished. Does nothing when the gate is open already.
  void Open(bool job_done) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (open_) return;
      open_ = true;
      job_done_ = job_done;
    }
    opened_.notify_all();
  }

  // The worker: returns once the gate is open, with that Open's job_done.
  bool Wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    opened_.wait(lock, [this] { return open_; });
    return job_done_;
  }

 private:
  std::mutex mutex_;
  std::condition_variable opened_;
  bool open_ = true;
  bool job_done_ = false;
};

}  // namespace cod3
