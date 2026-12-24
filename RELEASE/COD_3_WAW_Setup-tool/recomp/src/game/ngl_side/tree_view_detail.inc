// ngl_side/tree_view_detail.inc: how near each tree is to one player's view, which picks its detail (class
// TreeViewDetail). Not compiled on its own: ngl_side.cpp includes it after 16_surface_corners.inc (the scene's eye and
// ReadVector) and before 18_trees_leaves_grass.inc, which turns the answer into the levels of leaves and branches.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [split-sky] 2026-12-22: the detail number (SpeedTree's LOD: 1 near to 0 far) of the tree instances in ONE view.
// It is worked out from that view's own eye with the game's own formula (0x821A86A8; cod3mp 0x8225DBF8).
// Root cause it removes: the game has one place for this number on each instance ([its SpeedTree object +56] +16) and
// writes it again and again: for every player's view just before it draws that view's trees (cod3mp 0x82407AC0), and as
// a fixed far level while it draws a shadow map (0x82234628; campaign 0x82196A08). The native trees read that place
// later, on another thread. In split screen they found the LAST view's number for all views, so the other players'
// trees had the wrong detail all the time, and whenever the game was already at its next picture they found another
// view's number or the shadow map's: the trees changed shape for single frames.
class TreeViewDetail {
 public:
  // scene: the 3D scene the view is drawn through. Its eye is the place the game measures from.
  TreeViewDetail(uint8_t* base, uint32_t scene)
      : base_(base), eye_known_(oldclasses::ReadVector(base, scene + oldclasses::kSceneEye, eye_)) {}

  // The instance's detail in this view. Not a number where its SpeedTree object doesn't read sanely.
  float Of(uint32_t instance) const {
    constexpr float kUnread = std::numeric_limits<float>::quiet_NaN();
    const uint32_t speed_tree = g::ReadU32(base_, instance);
    if (!eye_known_ || !Readable(speed_tree + kOwnRecord)) return kUnread;
    const uint32_t shared = g::ReadU32(base_, speed_tree);
    const uint32_t own = g::ReadU32(base_, speed_tree + kOwnRecord);
    const uint32_t place = (own ? own : shared) + kPlace;
    if (!Readable(shared + kNear) || !Readable(place + 8)) return kUnread;
    const float near_end = g::ReadF32(base_, shared + kNear), far_end = g::ReadF32(base_, shared + kFar);
    if (!(far_end > near_end)) return kUnread;
    const float detail = 1.0f - (Distance(place) - near_end) / (far_end - near_end);
    return std::isfinite(detail) ? std::clamp(detail, 0.0f, 1.0f) : kUnread;
  }

  // For the log: whether the game's own place holds this same number right now.
  bool SameAsGameHolds(uint32_t instance, float detail) const {
    const uint32_t speed_tree = g::ReadU32(base_, instance);
    if (!Readable(speed_tree + kOwnRecord)) return false;
    const uint32_t own = g::ReadU32(base_, speed_tree + kOwnRecord);
    const uint32_t kept = own ? own + kOwnDetail : g::ReadU32(base_, speed_tree) + kSharedDetail;
    return Readable(kept) && g::ReadF32(base_, kept) == detail;
  }

 private:
  // The SpeedTree object: +0 what all instances of the kind share, +56 the instance's own record. Both keep a place at
  // +4, +8 and +12; the shared part keeps the distances where the detail starts and stops falling.
  static constexpr uint32_t kOwnRecord = 56, kPlace = 4, kOwnDetail = 16, kSharedDetail = 20, kFar = 64, kNear = 68;

  // The game's quick square root: half the bits of the squared length, plus the bias. It is off by up to 6 percent, and
  // the levels are chosen with it, so it is kept as it is.
  float Distance(uint32_t place) const {
    const float x = g::ReadF32(base_, place) - eye_[0];
    const float y = g::ReadF32(base_, place + 4) - eye_[1];
    const float z = g::ReadF32(base_, place + 8) - eye_[2];
    const float squared = x * x + y * y + z * z;
    return std::bit_cast<float>((std::bit_cast<int32_t>(squared) >> 1) + 0x1FC00000);
  }

  uint8_t* base_;
  float eye_[4] = {};
  bool eye_known_;
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
