#include "game/gloves/arms_reader.h"

#include <cstdint>
#include <utility>
#include <vector>

#include "game/camo/camo_loader.h"
#include "game/gloves/arms_file.h"
#include "game/gloves/arms_limits.h"

namespace cod3::gloves {

ArmsReader::ArmsReader(std::filesystem::path folder)
    : folder_(std::move(folder)), reader_([this](const std::string& id) { return Read(id); }) {}

ArmsReadOutcome ArmsReader::Read(const std::string& id) const {
  ArmsReadOutcome outcome;
  outcome.id = id;
  std::vector<uint8_t> bytes;
  auto arms = std::make_shared<ArmsModel>();
  if (camo::CamoLoader::ReadWholeFile(folder_ / (id + ArmsFile::kEnding), ArmsLimits::kLargestFileBytes, &bytes,
                                      &outcome.refusal) &&
      ArmsFile::Parse(bytes, arms.get(), &outcome.refusal))
    outcome.arms = std::move(arms);
  return outcome;
}

}  // namespace cod3::gloves
