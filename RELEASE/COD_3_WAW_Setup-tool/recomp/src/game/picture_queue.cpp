#include "game/picture_queue.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace presenting {

PictureQueue::PictureQueue(int images) : in_use_(static_cast<size_t>(std::max(images, 1)), false) {}

std::optional<int> PictureQueue::TakeFreeImage(int64_t now_ns) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (stopped_) return std::nullopt;
  auto free = std::find(in_use_.begin(), in_use_.end(), false);
  if (free == in_use_.end()) {
    // Every image is in use. A picture that is late while another is still being shown can't reach the screen in time
    // any more: the window is the slow part, and the newer picture is the one worth showing. Pictures that only wait
    // for their times are all kept, and the new one is left out.
    if (!showing_ || waiting_.empty() || waiting_.front().show_at_ns > now_ns) {
      ++counts_.left_out_full;
      return std::nullopt;
    }
    LeaveOutOldest();
    free = std::find(in_use_.begin(), in_use_.end(), false);
  }
  *free = true;
  const int used = static_cast<int>(std::count(in_use_.begin(), in_use_.end(), true));
  counts_.most_in_use = std::max(counts_.most_in_use, used);
  return static_cast<int>(free - in_use_.begin());
}

void PictureQueue::Hand(Picture picture) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (stopped_) {
    in_use_[static_cast<size_t>(picture.image)] = false;
    ++counts_.left_out_at_stop;
    return;
  }
  picture.number = next_number_++;
  ++counts_.handed;
  waiting_.push_back(picture);
}

void PictureQueue::GiveBack(int image) {
  std::lock_guard<std::mutex> lock(mutex_);
  in_use_[static_cast<size_t>(image)] = false;
}

std::optional<Picture> PictureQueue::TakeDuePicture(int64_t now_ns, int64_t* wait_until_ns) {
  std::lock_guard<std::mutex> lock(mutex_);
  *wait_until_ns = 0;
  while (waiting_.size() > 1 && waiting_[1].show_at_ns <= now_ns && WindowCannotKeepUp(waiting_[0], waiting_[1]))
    LeaveOutOldest();
  if (waiting_.empty()) return std::nullopt;
  if (waiting_.front().show_at_ns > now_ns) {
    *wait_until_ns = waiting_.front().show_at_ns;
    return std::nullopt;
  }
  const Picture picture = waiting_.front();
  waiting_.pop_front();
  showing_ = true;
  return picture;
}

void PictureQueue::Shown(const Picture& picture, int64_t start_ns, int64_t end_ns) {
  std::lock_guard<std::mutex> lock(mutex_);
  in_use_[static_cast<size_t>(picture.image)] = false;
  last_show_took_ns_ = end_ns - start_ns;
  showing_ = false;
  ++counts_.shown;
}

void PictureQueue::Stop() {
  std::lock_guard<std::mutex> lock(mutex_);
  stopped_ = true;
  for (const Picture& picture : waiting_) in_use_[static_cast<size_t>(picture.image)] = false;
  counts_.left_out_at_stop += waiting_.size();
  waiting_.clear();
}

bool PictureQueue::Stopped() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return stopped_;
}

PictureQueue::Counts PictureQueue::GetCounts() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return counts_;
}

// Both pictures are due. Showing the front one takes about as long as the last one took; when that is longer than the
// time between the two, the line would only grow and every picture would be shown later and later. When it is shorter,
// both are shown and the line catches up by itself.
bool PictureQueue::WindowCannotKeepUp(const Picture& front, const Picture& next) const {
  return last_show_took_ns_ > next.show_at_ns - front.show_at_ns;
}

void PictureQueue::LeaveOutOldest() {
  in_use_[static_cast<size_t>(waiting_.front().image)] = false;
  waiting_.pop_front();
  ++counts_.left_out_slow_window;
}

PicturePainter::PicturePainter(int images, std::function<void(const Picture&)> show)
    : queue_(images), show_(std::move(show)), thread_([this] { Loop(); }) {}

PicturePainter::~PicturePainter() { Stop(); }

std::optional<int> PicturePainter::TakeFreeImage() { return queue_.TakeFreeImage(Now()); }

void PicturePainter::Hand(const Picture& picture) {
  queue_.Hand(picture);
  {
    std::lock_guard<std::mutex> lock(wake_mutex_);
    handed_ = true;
  }
  wake_.notify_one();
}

void PicturePainter::Stop() {
  queue_.Stop();
  {
    std::lock_guard<std::mutex> lock(wake_mutex_);
    stopping_ = true;
  }
  wake_.notify_one();
  if (thread_.joinable()) thread_.join();
}

int64_t PicturePainter::Now() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void PicturePainter::Loop() {
  for (;;) {
    int64_t wait_until_ns = 0;
    const std::optional<Picture> picture = queue_.TakeDuePicture(Now(), &wait_until_ns);
    if (picture) {
      const int64_t start_ns = Now();
      show_(*picture);
      queue_.Shown(*picture, start_ns, Now());
    } else if (wait_until_ns) {
      SleepUntil(wait_until_ns);
    } else {
      std::unique_lock<std::mutex> lock(wake_mutex_);
      wake_.wait(lock, [this] { return handed_ || stopping_; });
      if (stopping_) return;
      handed_ = false;
    }
  }
}

// The front picture's time never moves and later pictures never pass it, so only a stop ends the wait early. The
// system's timers wake a little late: the last millisecond is waited out awake.
void PicturePainter::SleepUntil(int64_t time_ns) {
  constexpr int64_t kAwakeNs = 1'000'000;
  if (const int64_t left_ns = time_ns - Now(); left_ns > kAwakeNs) {
    std::unique_lock<std::mutex> lock(wake_mutex_);
    if (wake_.wait_for(lock, std::chrono::nanoseconds(left_ns - kAwakeNs), [this] { return stopping_; })) return;
  }
  while (Now() < time_ns && !queue_.Stopped()) std::this_thread::yield();
}

}  // namespace presenting
