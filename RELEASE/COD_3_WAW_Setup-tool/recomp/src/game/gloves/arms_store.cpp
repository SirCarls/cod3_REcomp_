#include "game/gloves/arms_store.h"

#include <algorithm>
#include <utility>

#include "game/gloves/arms_file.h"

namespace cod3::gloves {

LiveArms::LiveArms(std::string its_id, std::shared_ptr<const ArmsModel> arms)
    : id(std::move(its_id)), model(std::move(arms)), fitted(model) {
  const auto picture = [this](const std::string& name) { return name.empty() ? name : id + "/" + name; };
  for (const ArmsSurface& surface : model->surfaces)
    pictures.push_back({picture(surface.colour), picture(surface.normal), picture(surface.shine)});
}

ArmsStore::ArmsStore(MeshMaker* maker, const std::filesystem::path& folder, Log log)
    : maker_(maker), log_(std::move(log)), reader_(folder) {}

void ArmsStore::BeginFrame() {
  ++frame_;
  while (auto outcome = reader_.TakeFinished()) TakeIn(std::move(*outcome));
  GiveBackLongUnworn();
}

LiveArms* ArmsStore::Wear(const std::string& id) {
  if (const auto found = live_.find(id); found != live_.end()) {
    found->second.last_worn_frame = frame_;
    return &found->second;
  }
  if (!refused_.count(id) && !asked_.count(id) && reader_.Ask(id)) asked_.insert(id);
  return nullptr;
}

void ArmsStore::TakeIn(ArmsReadOutcome outcome) {
  asked_.erase(outcome.id);
  if (!outcome.arms) return Refuse(outcome.id, outcome.refusal);
  LiveArms arms(outcome.id, std::move(outcome.arms));
  arms.last_worn_frame = frame_;
  if (!MakeMeshes(&arms)) return Refuse(outcome.id, "the renderer has no room for its shape");
  log_(outcome.id + " loaded: " + std::to_string(arms.model->surfaces.size()) + " surfaces, " +
       std::to_string(arms.model->CornerCount()) + " corners");
  live_.insert_or_assign(outcome.id, std::move(arms));
}

void ArmsStore::Refuse(const std::string& id, const std::string& why) {
  refused_.insert(id);
  log_(id + ArmsFile::kEnding + " is not used: " + why);
}

bool ArmsStore::MakeMeshes(LiveArms* arms) {
  for (const ArmsSurface& surface : arms->model->surfaces) {
    std::vector<DrawnCorner> at_rest(surface.corners.size());
    for (size_t number = 0; number < at_rest.size(); ++number) {
      const ArmsCorner& corner = surface.corners[number];
      std::copy_n(corner.place, 3, at_rest[number].place);
      std::copy_n(corner.uv, 2, at_rest[number].uv);
      std::copy_n(corner.normal, 3, at_rest[number].normal);
    }
    const uint32_t mesh = maker_->Make(at_rest, surface.triangles);
    if (!mesh) return GiveBack(*arms), false;
    arms->meshes.push_back(mesh);
  }
  return true;
}

void ArmsStore::ReadAgain() {
  for (const auto& [id, arms] : live_) GiveBack(arms);
  live_.clear();
  refused_.clear();
}

void ArmsStore::GiveBack(const LiveArms& arms) {
  for (uint32_t mesh : arms.meshes) maker_->Free(mesh);
}

void ArmsStore::GiveBackLongUnworn() {
  for (;;) {
    size_t unworn = 0;
    auto longest = live_.end();
    for (auto arms = live_.begin(); arms != live_.end(); ++arms) {
      if (arms->second.last_worn_frame + 1 >= frame_) continue;   // worn in the frame before this one
      ++unworn;
      if (longest == live_.end() || arms->second.last_worn_frame < longest->second.last_worn_frame) longest = arms;
    }
    if (unworn <= kMostUnworn) return;
    GiveBack(longest->second);
    live_.erase(longest);
  }
}

}  // namespace cod3::gloves
