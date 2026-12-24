// A first-in first-out queue of finished pictures, each shown once, in order, at its own time.
//
// Why: a finished picture is held until its show time so that motion looks even. When the held picture sits in the
// only place a finished picture can go, the next one finished has nowhere to go and is lost. Here every picture has an
// image of its own and waits in line, so holding one never costs another.
//
// Nothing here knows a game, a renderer or a window: an image is a number (0 .. images - 1) whose pixels the caller
// keeps, and times are plain steady-clock nanoseconds the caller gives. One thread draws, one thread shows.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace presenting {

// A finished picture and its times (steady clock, nanoseconds; 0: not known)
struct Picture {
  int image = -1;               // which image holds its pixels
  uint64_t number = 0;          // 1, 2, 3 ... in the order handed over (set by Hand)
  int64_t frame_start_ns = 0;   // the clock its frame was drawn for
  int64_t input_read_ns = 0;    // when the input its frame used was read
  int64_t handed_ns = 0;        // when it was handed over
  int64_t show_at_ns = 0;       // when it is to be shown (0, or already past: as soon as its turn comes)
};

// The order and the bookkeeping, without a thread or a clock of its own. Safe to call from several threads.
class PictureQueue {
 public:
  // What became of the pictures so far
  struct Counts {
    uint64_t handed = 0;
    uint64_t shown = 0;
    uint64_t left_out_full = 0;         // every image was in use while the pictures waited for their times
    uint64_t left_out_slow_window = 0;  // the window takes longer to show a picture than the game to make one
    uint64_t left_out_at_stop = 0;      // still waiting when the queue was stopped
    int most_in_use = 0;                // the most images in use at once
  };

  explicit PictureQueue(int images);

  // The drawing thread: an image nobody uses, to draw the next picture into. Never waits: nullopt when the picture has
  // to be left out (counted). Each image taken is handed over (Hand) or given back (GiveBack).
  std::optional<int> TakeFreeImage(int64_t now_ns);
  void Hand(Picture picture);
  void GiveBack(int image);

  // The showing thread: the picture whose turn it is, when its time has come. Otherwise nullopt, with *wait_until_ns
  // the time to ask again (0: nothing is waiting). The picture's image stays in use until Shown.
  std::optional<Picture> TakeDuePicture(int64_t now_ns, int64_t* wait_until_ns);
  void Shown(const Picture& picture, int64_t start_ns, int64_t end_ns);

  // Lets go of everything waiting and takes nothing more; a picture being shown is finished by its thread.
  void Stop();
  bool Stopped() const;

  Counts GetCounts() const;

 private:
  bool WindowCannotKeepUp(const Picture& front, const Picture& next) const;
  void LeaveOutOldest();

  mutable std::mutex mutex_;
  std::deque<Picture> waiting_;
  std::vector<bool> in_use_;
  Counts counts_;
  uint64_t next_number_ = 1;
  int64_t last_show_took_ns_ = 0;
  bool showing_ = false;
  bool stopped_ = false;
};

// Shows a PictureQueue's pictures on a thread of its own, each at its time.
class PicturePainter {
 public:
  // show(picture): puts the picture on the screen; called on the painting thread. When it returns, the picture's image
  // may be drawn into again.
  PicturePainter(int images, std::function<void(const Picture&)> show);
  ~PicturePainter();
  PicturePainter(const PicturePainter&) = delete;
  PicturePainter& operator=(const PicturePainter&) = delete;

  std::optional<int> TakeFreeImage();
  void Hand(const Picture& picture);
  void GiveBack(int image) { queue_.GiveBack(image); }
  // Drops what waits, lets the picture being shown finish and ends the thread. No picture is shown after it.
  void Stop();

  PictureQueue::Counts GetCounts() const { return queue_.GetCounts(); }
  static int64_t Now();  // the steady clock, nanoseconds

 private:
  void Loop();
  void SleepUntil(int64_t time_ns);

  PictureQueue queue_;
  std::function<void(const Picture&)> show_;
  std::mutex wake_mutex_;
  std::condition_variable wake_;
  bool handed_ = false;
  bool stopping_ = false;
  std::thread thread_;
};

}  // namespace presenting
