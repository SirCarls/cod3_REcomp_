#include "game/gloves/gloves_system.h"

#include <utility>

namespace cod3::gloves {

GlovesSystem::GlovesSystem(camo::TextureMaker* textures, MeshMaker* meshes, std::filesystem::path folder, Log log)
    : folder_(std::move(folder)),
      index_(ArmsChoices::IsArmsId),
      log_(log),
      wear_log_(log),
      meshes_(meshes),
      arms_(meshes, folder_, log),
      pictures_(textures, folder_, std::move(log)) {}

void GlovesSystem::BeginFrame(const GlovesSettings& settings, double seconds_since_last_frame) {
  on_ = settings.on;
  if (settings.choices_text != choices_text_) {
    choices_text_ = settings.choices_text;
    choices_ = ArmsChoices(choices_text_);
  }
  if (read_again_.exchange(false)) arms_.ReadAgain();
  drawn_as_ours_.clear();
  arms_.BeginFrame();
  arms_refused_ = arms_.refused_count();
  pictures_.BeginFrame(settings.pictures, seconds_since_last_frame);
}

Instead GlovesSystem::Draw(int player, std::string_view gun, const GameSurface& surface, const GameArms& game,
                           size_t room, std::vector<WornSurface>* surfaces) {
  if (!AnyoneWearsArms() || player < 1 || player > kMostPlayers) return Instead::GamesOwn;
  // (asked before anything else, so that every surface that names the arms counts)
  const bool are_arms = known_arms_.Are(surface.model, surface.colour_map);
  // One answer for all surfaces of an object: the game's arms and ours are never drawn both, not even in part.
  if (const auto answer = drawn_as_ours_.find(surface.object); answer != drawn_as_ours_.end())
    return answer->second ? Instead::Nothing : Instead::GamesOwn;
  LiveArms* arms = are_arms ? ArmsToShow(player, gun) : nullptr;
  const bool ours = arms && HandOut(arms, game, room, surfaces);
  drawn_as_ours_[surface.object] = ours;
  if (!ours) return Instead::GamesOwn;
  wear_log_.Note(player, gun.empty() ? "(no gun)" : gun, shown_[size_t(player - 1)]);
  return Instead::Ours;
}

// The arms chosen for this player and gun. While a new choice is still loading, the arms shown before stay on.
LiveArms* GlovesSystem::ArmsToShow(int player, std::string_view gun) {
  std::string& shown = shown_[size_t(player - 1)];
  const std::string wanted = choices_.IdFor(player, gun);
  if (wanted.empty() || arms_.IsRefused(wanted)) {
    shown.clear();
    return nullptr;
  }
  if (LiveArms* arms = IfReady(wanted)) {
    shown = wanted;
    return arms;
  }
  return shown.empty() ? nullptr : IfReady(shown);
}

// The arms with this id once they and all their pictures are in memory. A picture whose file can't be used is done
// without, so one damaged file doesn't take the whole pair away.
LiveArms* GlovesSystem::IfReady(const std::string& id) {
  LiveArms* arms = arms_.Wear(id);
  if (!arms) return nullptr;
  bool all_there = true;   // (every picture is asked for, so that they load beside each other)
  for (const LiveArms::Pictures& pictures : arms->pictures)
    for (const std::string* picture : {&pictures.colour, &pictures.normal, &pictures.shine})
      if (!picture->empty() && !pictures_.Wear(*picture) && !pictures_.IsRefused(*picture)) all_there = false;
  return all_there ? arms : nullptr;
}

bool GlovesSystem::HandOut(LiveArms* arms, const GameArms& game, size_t room, std::vector<WornSurface>* surfaces) {
  const std::vector<ArmsSurface>& worn = arms->model->surfaces;
  if (worn.size() > room) return false;
  std::string why_not;
  const ArmsMover* mover = arms->fitted.On(game, &why_not);
  if (!why_not.empty()) log_(arms->id + " can't be worn on these arms of the game's: " + why_not);
  if (!mover || !game.ReadSkin(&skin_) || !mover->Move(skin_, &corners_)) return false;

  std::vector<WornSurface> ready;   // handed out only when every surface could be made: arms are never half there
  size_t first_corner = 0;
  for (size_t number = 0; number < worn.size(); ++number) {
    const LiveArms::Pictures& pictures = arms->pictures[number];
    const std::span<DrawnCorner> corners(&corners_[first_corner], worn[number].corners.size());
    first_corner += corners.size();
    WornSurface surface;
    if (const camo::LiveCamo* colour = PictureOf(pictures.colour)) {
      surface.picture = colour->LayerNow();
      SlideUnder(corners, surface.picture.pattern);
      surface.picture.pattern = {};         // (the corners have it now)
      surface.picture.is_paint = false;     // this picture is the arms' own look, nothing shows through it
    }
    surface.mesh = arms->meshes[number];
    surface.corners = meshes_->FrameCorners(corners);
    if (!surface.corners) return false;
    if (const camo::LiveCamo* normal = PictureOf(pictures.normal)) surface.normal = normal->ColourNow();
    if (const camo::LiveCamo* shine = PictureOf(pictures.shine)) surface.shine = shine->ColourNow();
    surface.look = worn[number].look;
    surface.both_sides = worn[number].both_sides;
    ready.push_back(surface);
  }
  surfaces->insert(surfaces->end(), ready.begin(), ready.end());
  return true;
}

const camo::LiveCamo* GlovesSystem::PictureOf(const std::string& picture) {
  return picture.empty() ? nullptr : pictures_.Wear(picture);
}

// A moving picture slides over the arms by its corners' places on it: where a corner was to the right, it now shows
// what was to the left of it. The bumps, the shine and the glow slide along.
void GlovesSystem::SlideUnder(std::span<DrawnCorner> corners, const camo::SlidSoFar& slid) {
  if (slid.right == 0 && slid.down == 0) return;
  for (DrawnCorner& corner : corners) corner.uv[0] -= slid.right, corner.uv[1] -= slid.down;
}

void GlovesSystem::Forget() {
  arms_.Forget();
  pictures_.Forget();
  known_arms_.Forget();
}

// The list and every file are read again: the player may just have imported again, and a pair whose pictures changed
// keeps its name.
void GlovesSystem::Rescan() {
  index_.Reread(folder_);
  read_again_ = true;
  pictures_.ReadAgain();
}

GlovesCounts GlovesSystem::counts() {
  const camo::StoreCounts pictures = pictures_.counts();
  GlovesCounts counts;
  counts.refused = arms_refused_ + pictures.refused;
  counts.waiting = pictures.waiting;
  counts.picture_bytes = pictures.live_bytes;
  return counts;
}

}  // namespace cod3::gloves
