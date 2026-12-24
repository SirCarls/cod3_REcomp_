// cod3 - checks that all views of one picture show the same moment (see view_clock_watch.h).

#include "game/split_screen/view_clock_watch.h"

#include <algorithm>

#include <rex/logging.h>

namespace cod3::split_screen {
namespace {
constexpr uint32_t kLineEveryMs = 10'000;
}  // namespace

void ViewClockWatch::SawView(int player, const ViewTime& time) {
  if (first_view_ && player <= last_player_) EndPicture();
  if (!first_view_) first_view_ = time;
  if (time != *first_view_) uneven_ = true;
  last_player_ = player;
  ++views_;
  LogEveryTenSeconds(time);
}

void ViewClockWatch::EndPicture() {
  ++pictures_;
  if (uneven_) ++uneven_pictures_;
  most_views_ = std::max(most_views_, views_);
  first_view_.reset();
  views_ = 0;
  uneven_ = false;
}

void ViewClockWatch::LogEveryTenSeconds(const ViewTime& time) {
  if (time.GameMs() - line_ms_ < kLineEveryMs) return;
  line_ms_ = time.GameMs();
  REXLOG_INFO("cod3: split screen clocks: {} pictures of up to {} views; in {} of them a view showed another moment",
              pictures_, most_views_, uneven_pictures_);
  pictures_ = uneven_pictures_ = 0;
  most_views_ = 0;
}

}  // namespace cod3::split_screen
