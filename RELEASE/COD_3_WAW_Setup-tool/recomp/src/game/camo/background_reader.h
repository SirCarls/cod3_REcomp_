// A thread for slow work such as reading and preparing files, so that it never happens on the thread that draws: the
// drawing thread asks for a piece of work, carries on, and picks the result up in a later frame.
//
// The thread works one piece ahead and no more: it starts the next only once the finished one has been taken. So
// however much is asked for, at most two results are in memory here at a time.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace cod3::camo {

template <typename Request, typename Outcome>
class BackgroundReader {
 public:
  // What to do for one request. It runs on the reader's own thread.
  using Work = std::function<Outcome(const Request&)>;

  explicit BackgroundReader(Work work) : work_(std::move(work)) {}
  // Tells the thread to stop and waits for it.
  ~BackgroundReader() {
    {
      std::lock_guard<std::mutex> lock(guard_);
      stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
  }
  BackgroundReader(const BackgroundReader&) = delete;
  BackgroundReader& operator=(const BackgroundReader&) = delete;

  // Queues a request. False when the queue is full: ask again in a later frame.
  bool Ask(Request request) {
    {
      std::lock_guard<std::mutex> lock(guard_);
      if (queue_.size() >= kLongestQueue) return false;
      queue_.push_back({std::move(request), generation_});
      if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
    }
    wake_.notify_one();
    return true;
  }

  // One finished request's result, if there is one.
  std::optional<Outcome> TakeFinished() {
    std::optional<Outcome> outcome;
    {
      std::lock_guard<std::mutex> lock(guard_);
      if (finished_.empty()) return std::nullopt;
      outcome = std::move(finished_.front());
      finished_.pop_front();
    }
    wake_.notify_one();   // the thread may start on the next request now
    return outcome;
  }

  // Drops everything queued or finished. A request being worked on right now is not handed over either.
  void DropEverything() {
    {
      std::lock_guard<std::mutex> lock(guard_);
      queue_.clear();
      finished_.clear();
      ++generation_;
    }
    wake_.notify_one();
  }

 private:
  struct Queued {
    Request request;
    uint64_t generation;
  };

  void Run() {
    for (;;) {
      std::optional<Queued> next;
      {
        std::unique_lock<std::mutex> lock(guard_);
        wake_.wait(lock, [this] { return stopping_ || (!queue_.empty() && finished_.empty()); });
        if (stopping_) return;
        next = std::move(queue_.front());
        queue_.pop_front();
      }
      Outcome outcome = work_(next->request);
      std::lock_guard<std::mutex> lock(guard_);
      if (next->generation == generation_) finished_.push_back(std::move(outcome));
    }
  }

  static constexpr size_t kLongestQueue = 64;
  const Work work_;
  std::mutex guard_;
  std::condition_variable wake_;
  std::deque<Queued> queue_;
  std::deque<Outcome> finished_;
  uint64_t generation_ = 0;   // goes up at DropEverything, so work begun before it is not handed over
  bool stopping_ = false;
  std::thread thread_;        // started with the first request
};

}  // namespace cod3::camo
