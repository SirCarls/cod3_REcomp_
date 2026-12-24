// The guns drawn in first person this session, for the F2 menu's per-gun rows. The drawing thread notes each gun it
// draws; the menu's thread asks for the names.
#pragma once

#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cod3::camo {

class SeenGuns {
 public:
  // The drawing thread: a gun was drawn. Names that could not be a gun's are ignored. True the first time a name
  // is noted.
  bool Note(std::string_view weapon);
  // Any thread: the names noted so far, in alphabetical order.
  std::vector<std::string> Names();

 private:
  static constexpr size_t kMostGuns = 128;
  std::set<std::string, std::less<>> noted_here_;   // the drawing thread's own copy: a gun already noted costs no lock
  std::mutex guard_;
  std::set<std::string> names_;
};

}  // namespace cod3::camo
