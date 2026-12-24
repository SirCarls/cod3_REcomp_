// The thread that reads camo files. Reading and preparing a full-size camo can take a good part of a second, so it
// never happens on the thread that draws (background_reader.h): the drawing thread asks for a camo by its id and
// picks the finished camo up in a later frame.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "game/camo/background_reader.h"
#include "game/camo/camo_loader.h"

namespace cod3::camo {

// What came of one request: the camo, or why its file can't be used.
struct ReadOutcome {
  std::string id;
  std::optional<PreparedCamo> camo;
  std::string refusal;
};

class CamoReadingThread {
 public:
  // Reads files of `folder`, whose pictures are for `use`.
  CamoReadingThread(std::filesystem::path folder, PictureUse use);

  // Queues <folder>/<id>.c3camo. False when the queue is full: ask again in a later frame.
  bool Ask(const std::string& id, const PrepareRules& rules) { return reader_.Ask({id, rules}); }
  // One finished request, if there is one.
  std::optional<ReadOutcome> TakeFinished() { return reader_.TakeFinished(); }
  // Drops everything queued or finished (the renderer forgot its textures, or the rules changed).
  void DropEverything() { reader_.DropEverything(); }

 private:
  struct Request {
    std::string id;
    PrepareRules rules;
  };
  ReadOutcome Read(const Request& request) const;

  const std::filesystem::path folder_;
  const PictureUse use_;
  BackgroundReader<Request, ReadOutcome> reader_;   // last: its thread uses the two above
};

}  // namespace cod3::camo
