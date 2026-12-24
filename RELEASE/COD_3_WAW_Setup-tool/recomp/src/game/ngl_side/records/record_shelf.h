// The game's records that a drawing thread has already read while it makes one frame's solids.
//
// The console keeps its records in the opposite byte order. A record class (texture_list.inc is the first) reads one
// kind of them in one place and gives plain values; the drawing code never swaps a byte or adds an offset itself. Four
// views show the same records hundreds of times a frame, so each is read once and shared from this shelf.
#pragma once

#include <cstdint>
#include <memory>
#include <utility>

#include "../solid_threads/frame_answers.h"

namespace cod3::ngl_side {

template <typename Record>
class RecordShelf {
 public:
  // The record at a place in the game's memory. `read` makes it when this thread hasn't read it for this frame yet.
  // Whoever holds the pointer keeps the record; outside the making of the solids every call reads anew.
  template <typename Read>
  static std::shared_ptr<const Record> At(uint32_t address, Read&& read) {
    if (const std::shared_ptr<const Record>* known = ThisThreads().Find(address)) return *known;
    auto record = std::make_shared<const Record>(std::forward<Read>(read)());
    ThisThreads().Keep(address, record);
    return record;
  }

 private:
  static FrameAnswers<uint32_t, std::shared_ptr<const Record>>& ThisThreads() {
    static thread_local FrameAnswers<uint32_t, std::shared_ptr<const Record>> shelf;
    return shelf;
  }
};

}  // namespace cod3::ngl_side
