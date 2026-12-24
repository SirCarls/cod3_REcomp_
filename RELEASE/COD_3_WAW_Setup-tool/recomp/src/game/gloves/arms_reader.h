// Reads arms files on a thread of its own, so that the thread that draws never waits for a disk.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "game/camo/background_reader.h"
#include "game/gloves/arms_model.h"

namespace cod3::gloves {

// What came of one file: the arms, or why it can't be used.
struct ArmsReadOutcome {
  std::string id;
  std::shared_ptr<const ArmsModel> arms;
  std::string refusal;
};

class ArmsReader {
 public:
  explicit ArmsReader(std::filesystem::path folder);

  // Queues <folder>/<id>.c3arms. False when the queue is full: ask again in a later frame.
  bool Ask(const std::string& id) { return reader_.Ask(id); }
  // One finished file, if there is one.
  std::optional<ArmsReadOutcome> TakeFinished() { return reader_.TakeFinished(); }

 private:
  ArmsReadOutcome Read(const std::string& id) const;

  const std::filesystem::path folder_;
  camo::BackgroundReader<std::string, ArmsReadOutcome> reader_;   // last: its thread uses the folder above
};

}  // namespace cod3::gloves
