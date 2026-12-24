// cod3 - checks that all views of one picture show the same moment of the game (debug only).
//
// Told of each view as it is drawn, it compares the views of a picture with the picture's first one and writes a line
// to the log every ten seconds of the game.
#pragma once

#include <cstdint>
#include <optional>

#include "game/view_time.h"

namespace cod3::split_screen {

// Checks that all views of one picture show the same moment of the game, for the log.
class ViewClockWatch {
 public:
  void SawView(int player, const ViewTime& time);

 private:
  void EndPicture();
  void LogEveryTenSeconds(const ViewTime& time);

  // The picture being drawn. Its views come in the players' order, so a lower number starts a new picture.
  std::optional<ViewTime> first_view_;  // the moment its first view shows; nothing before the first picture
  int last_player_ = 0;
  int views_ = 0;
  bool uneven_ = false;  // a view showed another moment than the first

  // Since the last line in the log.
  uint32_t pictures_ = 0;
  uint32_t uneven_pictures_ = 0;
  int most_views_ = 0;
  uint32_t line_ms_ = 0;  // the game's time of that line
};

}  // namespace cod3::split_screen
