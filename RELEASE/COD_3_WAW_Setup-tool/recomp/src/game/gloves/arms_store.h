// The pairs of arms that are in memory right now, on the drawing thread. A pair is loaded when a player's arms are
// drawn with it, not when it is chosen; its pictures are loaded beside it (GlovesSystem).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "game/gloves/arms_model.h"
#include "game/gloves/arms_reader.h"
#include "game/gloves/fitted_arms.h"
#include "game/gloves/mesh_maker.h"

namespace cod3::gloves {

struct LiveArms {
  LiveArms(std::string its_id, std::shared_ptr<const ArmsModel> arms);

  std::string id;
  std::shared_ptr<const ArmsModel> model;
  std::vector<uint32_t> meshes;     // the renderer's numbers, one for each surface
  // The pictures of each surface by their ids in the picture store, "<arms>/<picture>" ("" for one it has not).
  struct Pictures {
    std::string colour, normal, shine;
  };
  std::vector<Pictures> pictures;
  FittedArms fitted;
  uint64_t last_worn_frame = 0;
};

class ArmsStore {
 public:
  using Log = std::function<void(const std::string&)>;

  ArmsStore(MeshMaker* maker, const std::filesystem::path& folder, Log log);

  // Once a frame, before any arms are drawn: takes in what was read and gives back pairs long unworn.
  void BeginFrame();
  // The arms with this id, if they are ready. Asking marks them as worn this frame and starts reading them when they
  // are not. The pointer holds until the next BeginFrame.
  LiveArms* Wear(const std::string& id);
  // Whether these arms' file was refused: they won't come, however often they are worn.
  bool IsRefused(const std::string& id) const { return refused_.count(id) != 0; }
  uint32_t refused_count() const { return uint32_t(refused_.size()); }
  // The renderer forgot every shape and the game its skeletons (a new level): everything is loaded again when worn.
  void Forget() { live_.clear(); }
  // Every file is read again when next worn, refused ones too: the player may have imported again.
  void ReadAgain();

 private:
  static constexpr size_t kMostUnworn = 8;   // pairs kept for switching back; one takes about a megabyte

  void TakeIn(ArmsReadOutcome outcome);
  void Refuse(const std::string& id, const std::string& why);
  bool MakeMeshes(LiveArms* arms);
  void GiveBack(const LiveArms& arms);
  void GiveBackLongUnworn();

  MeshMaker* maker_;
  Log log_;
  ArmsReader reader_;
  std::unordered_map<std::string, LiveArms> live_;
  std::set<std::string> asked_;     // handed to the reading thread, not finished
  std::set<std::string> refused_;
  uint64_t frame_ = 0;
};

}  // namespace cod3::gloves
