// ngl_side/front_scene_arms.inc: an object of the scene in front of the camera, as the gloves ask for it.
// Included by ngl_side.cpp just before 22_solid_draws.inc.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK) && defined(NGL_VK_CAMO)

// The glove classes (game/gloves, through game/ngl_gloves.h) never read the game's memory; this class does it for them.
// An object shows a model, the model has a skeleton, each bone of it has a parent and an inverse bind pose, and the
// object holds this picture's poses (17_skinning_and_pose_watch.inc says where all of that is). No bone's name can be
// read at run time (run c518), so the glove classes tell the bones by the skeleton's shape.
class FrontSceneArms : public cod3::gloves::GameArms {
 public:
  FrontSceneArms(uint8_t* base, uint32_t object) : base_(base), object_(object) {
    model_ = Readable(object + kObjectModel) ? g::ReadU32(base, object + kObjectModel) : 0;
    const uint32_t skeleton = Readable(model_) ? g::ReadU32(base, model_ + kModelSkeleton) : 0;
    if (!Readable(skeleton) || !Readable(skeleton + kSkeletonBones)) return;
    const uint32_t bones = g::ReadU32(base, skeleton + kSkeletonBoneCount);
    records_ = g::ReadU32(base, skeleton + kSkeletonBones);
    if (bones > 0 && bones <= kMostBones && Readable(records_) && Readable(records_ + bones * kBoneRecord - 4))
      bones_ = bones;
  }

  // One of the object's surfaces, by the game's own name of its colour picture.
  cod3::gloves::GameSurface Surface(std::string colour_map) const { return {object_, model_, std::move(colour_map)}; }

  // A number made of the bones themselves, not the skeleton's address: the game may put another one there later.
  uint32_t Skeleton() const override {
    uint64_t sum = 14695981039346656037ull;   // FNV-1a over 32-bit words
    const auto add = [&sum](uint32_t word) { sum = (sum ^ word) * 1099511628211ull; };
    for (uint32_t bone = 0; bone < bones_; ++bone) {
      add(g::ReadU32(base_, Record(bone) + kBoneParent));
      for (uint32_t word = 0; word < 16; ++word)   // (every fourth is padding)
        if (word % 4 != 3) add(g::ReadU32(base_, Record(bone) + kBoneInverseBind + 4 * word));
    }
    return bones_ ? static_cast<uint32_t>(sum ^ (sum >> 32)) : 0;
  }

  bool ReadBones(std::vector<cod3::gloves::GameBone>* bones) const override {
    bones->clear();
    for (uint32_t bone = 0; bone < bones_; ++bone)
      bones->push_back({static_cast<int32_t>(g::ReadU32(base_, Record(bone) + kBoneParent)), InverseBind(bone)});
    return bones_ > 0;
  }

  bool ReadSkin(std::vector<cod3::gloves::SpaceMap>* skin) const override {
    const uint32_t posed = g::ReadU32(base_, object_ + kObjectBoneCount);
    const uint32_t poses = g::ReadU32(base_, object_ + kObjectBones);
    if (bones_ == 0 || posed < bones_ || !GameData(poses) || !Readable(poses + bones_ * kPoseBytes - 4)) return false;
    skin->clear();
    for (uint32_t bone = 0; bone < bones_; ++bone)
      skin->push_back(InverseBind(bone).Then(ReadMap(poses + bone * kPoseBytes)));
    return true;
  }

 private:
  static constexpr uint32_t kMostBones = 128;    // the campaign's arms have 55, a multiplayer soldier 64
  static constexpr uint32_t kPoseBytes = 64, kBoneParent = 0x84;

  uint32_t Record(uint32_t bone) const { return records_ + bone * kBoneRecord; }
  cod3::gloves::SpaceMap InverseBind(uint32_t bone) const { return ReadMap(Record(bone) + kBoneInverseBind); }
  // Four rows of three numbers and a padding word each: the axes x, y and z, then the place.
  cod3::gloves::SpaceMap ReadMap(uint32_t at) const {
    const auto row = [&](uint32_t number) {
      return cod3::gloves::Vec3{g::ReadF32(base_, at + 16 * number), g::ReadF32(base_, at + 16 * number + 4),
                                g::ReadF32(base_, at + 16 * number + 8)};
    };
    return {row(0), row(1), row(2), row(3)};
  }

  uint8_t* const base_;
  const uint32_t object_;
  uint32_t model_ = 0;
  uint32_t records_ = 0;   // where the bones' records are
  uint32_t bones_ = 0;     // 0: the skeleton can't be read
};

#endif  // COD3_NGL_VK && NGL_VK_CAMO
}  // namespace
}  // namespace cod3::ngl_side
