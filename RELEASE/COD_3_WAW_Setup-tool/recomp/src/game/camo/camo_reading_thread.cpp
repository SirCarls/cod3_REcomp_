#include "game/camo/camo_reading_thread.h"

#include <utility>

namespace cod3::camo {

CamoReadingThread::CamoReadingThread(std::filesystem::path folder)
    : folder_(std::move(folder)), reader_([this](const Request& request) { return Read(request); }) {}

ReadOutcome CamoReadingThread::Read(const Request& request) const {
  ReadOutcome outcome;
  outcome.id = request.id;
  PreparedCamo camo;
  if (CamoLoader(request.rules).LoadFile(folder_ / (request.id + ".c3camo"), &camo, &outcome.refusal))
    outcome.camo = std::move(camo);
  else if (outcome.refusal.empty())
    outcome.refusal = "no maps";
  return outcome;
}

}  // namespace cod3::camo
