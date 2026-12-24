// ngl_side/scene_cameras.inc: which 3D scene is the world, and the camera each scene is drawn through.
// Taken out of SolidDraws (22_solid_draws.inc) on 2026-12-21; the calculations are unchanged.
// Included by ngl_side.cpp just before 22_solid_draws.inc.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// One frame's scenes. Make one per frame, then ask Find() for the camera of each surface's scene.
//
// The scene with the most generic surfaces is the world. The first-person gun and arms have a scene of their own
// whose camera's near plane is far closer (0.05 units, its far 128, against the world's 6 and 6500). The game keeps
// them in front of the world, but ngl_vk has one depth buffer for everything, so such a scene's depth is squeezed
// into the nearest 2%. Drawing order doesn't tell which it is: side45 found the arms in a scene drawn first.
class SceneCameras {
 public:
  struct Camera {
    bool ok;        // the scene has a perspective camera
    bool reversed;  // its depth runs backward
    bool front;     // the gun and arms: drawn in front of the world
    bool other;     // neither the world nor the gun's: left out (side83)
    float view_projection[16];
    bool split;  // a split-screen player's view, kept in its part of the screen (SplitScissor)
    int32_t scissor_x, scissor_y;
    uint32_t scissor_width, scissor_height;
    bool probed;  // its first surface has been followed through (Probe), with the pictures
  };

  SceneCameras(uint8_t* base, uint64_t frame, const std::vector<Solid>& solids, Reasons& left_out)
      : base_(base), frame_(frame), left_out_(left_out) {
    ChooseWorldScene(solids);
    if (!world_scene_) return;
    world_near_ = NearPlane(base_, world_scene_);
    world_target_ = g::ReadU32(base_, world_scene_ + kSceneColorTarget);
  }

  uint32_t world_scene() const { return world_scene_; }

  // The scene's camera, read from the game the first time a surface of that scene comes up in the frame.
  Camera& Find(uint32_t scene) {
    const auto known = cameras_.find(scene);
    if (known != cameras_.end()) return known->second;
    return cameras_.emplace(scene, ReadCamera(scene)).first->second;
  }

  // Reads the cameras of all these solids' scenes, in the order they come up. From then on Find only looks them up, so
  // several threads may ask.
  void ReadAll(const std::vector<Solid>& solids) {
    uint32_t last = 0;
    for (const Solid& solid : solids) {
      if (solid.scene != last || cameras_.empty()) Find(solid.scene);
      last = solid.scene;
    }
  }

 private:
  // rn43b (cod3_debug_ngl_side_front_target): a scene drawn into no target (+0x328 0: side83's third scene, the
  // vehicles' treads and soldiers seen from the light) is the world only when no scene has a target, because it is
  // never shown, however many surfaces it has.
  void ChooseWorldScene(const std::vector<Solid>& solids) {
    std::unordered_map<uint32_t, int> surfaces_per_scene;
    for (const Solid& solid : solids) surfaces_per_scene[solid.scene]++;
    const bool target_needed = REXCVAR_GET(cod3_debug_ngl_side_front_target);
    int most_surfaces = 0;
    for (int pass = 0; pass < 2 && !world_scene_; ++pass) {
      for (const auto& [scene, surfaces] : surfaces_per_scene) {
        if (pass == 0 && target_needed && !g::ReadU32(base_, scene + kSceneColorTarget)) continue;
        if (surfaces > most_surfaces) {
          most_surfaces = surfaces;
          world_scene_ = scene;
        }
      }
    }
  }

  Camera ReadCamera(uint32_t scene) {
    Camera camera{};
    camera.ok = SceneCamera(base_, scene, camera.view_projection, &camera.reversed);
    const float near_plane = NearPlane(base_, scene);
    ReadSplitScreenPart(scene, camera);
    PlaceAgainstWorld(scene, near_plane, camera);
    if (rebase::Mode() >= 2 && camera.ok && !camera.front) {  // rn90a: every scene's
      rebase::Note(base_, scene, camera.view_projection, camera.reversed, false);
    }
    if (camera.ok && !camera.front && !camera.other) NoteWorldView(scene, camera);
    LogSplitView(scene, near_plane, camera);
    LogNewScene(scene, camera);
    return camera;
  }

  void ReadSplitScreenPart(uint32_t scene, Camera& camera) {
    ngl_vk_mesh_draw part{};
    camera.split = camera.ok && SplitScissor(base_, scene, part);
    camera.scissor_x = part.scissor_x;
    camera.scissor_y = part.scissor_y;
    camera.scissor_width = part.scissor_width;
    camera.scissor_height = part.scissor_height;
  }

  // Decides whether the scene is the gun's, another split-screen player's view, or one that is never shown.
  void PlaceAgainstWorld(uint32_t scene, float near_plane, Camera& camera) {
    const bool near_as_front = camera.ok && scene != world_scene_ && world_near_ > 0.0f && near_plane > 0.0f &&
                               near_plane < kFrontNear * world_near_;
    // rn42v: and drawn into the world's target (the third scene, without one, isn't the gun's)
    const bool target_as_front = !REXCVAR_GET(cod3_debug_ngl_side_front_target) ||
                                 g::ReadU32(base_, scene + kSceneColorTarget) == world_target_;
    if (near_as_front && !target_as_front) left_out_["(rn42v: a near scene not drawn into the world's target)"]++;
    if (near_as_front && target_as_front) {
      MoveInFrontOfWorld(scene, camera);
    } else if (camera.ok && scene != world_scene_ && camera.split &&
               std::fabs(near_plane - world_near_) <= 0.05f * world_near_) {
      // Another split-screen player's view of the world (the world's near plane, its own part of the screen): drawn
      // through its own camera. rn2's 4-player mp_merv left these out as side83's third scene, so only one player's
      // view was drawn; side83's scene (near plane 0.43 to 4.6, the whole screen) still is.
      left_out_["(split screen: another player's view)"]++;
    } else if (camera.ok && scene != world_scene_) {
      camera.other = true;
    }
  }

  void MoveInFrontOfWorld(uint32_t scene, Camera& camera) {
    if (ReversedDepth()) {
      // cod3_native_reversed_depth: SceneCamera gave WorldShare() z_game; the gun's scene goes to
      // z' = FrontStart() w + FrontShare() z_game, depth in [FrontStart(), 1], above the world's [0, WorldShare()].
      // rebase::Note repeats this step with the same FrontRow.
      for (int row = 0; row < 4; ++row) {
        camera.view_projection[4 * row + 2] =
            FrontRow(camera.view_projection[4 * row + 2], camera.view_projection[4 * row + 3]);
      }
    } else {
      for (int row = 0; row < 4; ++row) camera.view_projection[4 * row + 2] *= kFrontDepth;
    }
    camera.front = true;
    worldband::NoteFront(camera.view_projection);  // proven1128 (5): left out of the band
    if (rebase::Mode() >= 1) rebase::Note(base_, scene, camera.view_projection, camera.reversed, true);  // rn90a
    left_out_["(scenes in front of the world)"]++;
  }

  // Tells the corona probes, the far fade and the LOD fades about a view of the world.
  void NoteWorldView(uint32_t scene, const Camera& camera) {
    float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    if (camera.split) SplitPart(base_, scene, part);
    depthprobe::NoteView(camera.view_projection, part);
    farfade::NoteView(camera.view_projection);
    if (camera.split) NoteSplitCamera(part, camera.view_projection);
#if defined(NGL_VK_LOD_DITHER)
    // A cut in this view resets its fades. The part is the split view's scissor, none for one view.
    if (camera.split) {
      fadewire::NoteCamera(camera.view_projection, camera.scissor_x, camera.scissor_y, camera.scissor_width,
                           camera.scissor_height);
    } else {
      fadewire::NoteCamera(camera.view_projection, 0, 0, 0, 0);
    }
#endif
  }

  void LogSplitView(uint32_t scene, float near_plane, const Camera& camera) {
    static int lines_logged = 0;
    if (g_quiet || !camera.split || lines_logged >= 64) return;
    ++lines_logged;
    REXLOG_INFO("cod3: ngl side: frame {}: split view: scene {:08X}{}{}, its part x {} y {} {}x{} of the {}x{} "
                "picture, near {:.2f}", frame_, scene, scene == world_scene_ ? " (the world's)" : "",
                camera.front ? " (in front)" : camera.other ? " (left out)" : "", camera.scissor_x, camera.scissor_y,
                camera.scissor_width, camera.scissor_height, g_target_width, g_target_height, near_plane);
  }

  // The first few scenes ever seen, once each, with the words their camera is read from.
  void LogNewScene(uint32_t scene, const Camera& camera) {
    static std::unordered_set<uint32_t> scenes_shown;
    if (scenes_shown.size() >= kShownScenes || !scenes_shown.insert(scene).second) return;
    const uint32_t target = g::ReadU32(base_, scene + kSceneColorTarget);
    REXLOG_INFO("cod3: ngl side: 3D scene {:08X}: target {:08X} flags {:X}, {} camera{}", scene, target,
                Pointer(target) ? g::ReadU32(base_, target + kTargetFlags) : 0,
                camera.ok ? "a perspective" : "not a perspective",
                camera.ok && camera.reversed ? ", depth backward" : "");
    for (uint32_t row = 0x100; row < 0x200; row += 0x20) {
      REXLOG_INFO("cod3: ngl side: 3D scene {:08X} +{:03X}: {}", scene, row, Words(base_, scene + row, 8));
    }
  }

  uint8_t* const base_;
  const uint64_t frame_;
  Reasons& left_out_;
  uint32_t world_scene_ = 0;
  float world_near_ = 0.0f;
  uint32_t world_target_ = 0;  // a scene drawn in front of the world must share it (cod3_debug_ngl_side_front_target)
  std::unordered_map<uint32_t, Camera> cameras_;
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
