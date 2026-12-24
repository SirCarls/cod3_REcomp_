// Says in the log, once, that a player's gun wears a camo. With the store's "loaded" line it tells a player (and a
// test run) that a choice reached the screen: which gun, as the game names it, and which camo.
#pragma once

#include <functional>
#include <set>
#include <string>
#include <string_view>

namespace cod3::camo {

class WearLog {
 public:
  using Log = std::function<void(const std::string&)>;
  explicit WearLog(Log log) : log_(std::move(log)) {}

  // The drawing thread: `player`'s gun `weapon` is drawn with the camo `camo_id` in this frame.
  void Note(int player, std::string_view weapon, std::string_view camo_id);

 private:
  // A session's lines end here, so a script that keeps changing choices can't fill the log or the memory.
  static constexpr size_t kMostLines = 1024;

  Log log_;
  std::set<std::string> said_;   // "player weapon camo" of each line already written
  std::string key_;              // kept between calls: a wear already said costs no memory
};

}  // namespace cod3::camo
