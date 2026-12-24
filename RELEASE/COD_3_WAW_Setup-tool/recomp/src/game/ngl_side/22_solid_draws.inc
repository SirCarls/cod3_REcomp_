// ngl_side/22_solid_draws.inc: part 22 of ngl_side.cpp. The scenes' cameras are in scene_cameras.inc.
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// The solids `from` to `to` - 1 of the frame's list made into draws (declared in solid_runs.inc, which calls it).
// Runs on several threads at once, each with its own solids and its own SolidOutput: whatever else is written here is atomic,
// behind a lock, or used only by the logs that SolidRuns::NeedsOneThread names.
void MakeSolids(const SolidFrame& in, const SolidOutput& out, size_t from, size_t to) {
  uint8_t* const base = in.base;
  const uint64_t frame = in.frame;
  const Census& census = *in.census;
  SceneCameras& scene_cameras = *in.cameras;
  const uint32_t world_scene = scene_cameras.world_scene();
  const bool from_game = in.from_game, common_sun = in.common_sun;
  const bool flicker_log = in.flicker_log, trace2_on = in.trace2_on;
  const bool blended_only = in.blended_only, laps_on = in.laps_on;
  [[maybe_unused]] const size_t first = in.first_draw;
  const auto* const caster_places = in.caster_places;
  std::vector<ngl_vk_mesh_draw>& draws = out.draws;
  DrawNotes& notes = out.notes;
  Reasons& left_out = out.left_out;
  SolidPart& part = out.part;
  // rn57k (cod3_debug_ngl_side_common_sun): the sun for a draw whose own node has none
  // [rexglue-native thread2] 2026-12-01 fix A phase 1: with cod3_ngl_model_light "game", its own view's instead
  // (takelight::ViewSun, per draw below): #16 the last node's sun and #17 the common one are not read
  const Sun& frame_other_sun = common_sun ? g_common_sun : part.suns.last();
  const char* const frame_other_sun_name = common_sun ? "the frame's common one" : "the last node's";
  for (size_t at = from; at < to; ++at) {
    const Solid& s = census.solids[at];
    SolidLap lap(laps_on);  // rn73b: step 0, the camera
    TailSpanNote tail_note(s, draws, part.tail_spans);  // oldclasses batch 11: this node's draws, for TailDraws
    primcensus::Note prim_note(base, s, draws);  // [rexglue-native thread2 helper tess] (debug)
    // fix A phase 1: the sun for a draw whose node has none is its own view's (#16, #17), and its model light is
    // made once from its own list (takelight::Take) for both the front light (A2) and the irradiance (side184)
    // [splitscreen] handover condition 2: cod3_debug_ngl_side_common_sun still wins when it is on
    const Sun& other_sun = from_game && !common_sun ? takelight::ViewSun(base, s.scene) : frame_other_sun;
    const char* const other_sun_name = from_game && !common_sun ? "its view's own" : frame_other_sun_name;
    takelight::OwnLight own_light;
    bool water_draw = false;  // [acct2-bro] 2026-11-13 rn86d: this surface is water (in any water mode)
    SceneCameras::Camera* const camera = &scene_cameras.Find(s.scene);
    if (!camera->ok) {
      left_out["its scene has no perspective camera"]++;
      prim_note.Drop("its scene has no perspective camera");
      continue;
    }
    // The third perspective scene (side45: drawn first, no target of its own, near plane 0.43 to 4.6 units, up to 31
    // skinned surfaces): drawn through its own camera it put a soldier's body and a large hand near the bottom of the
    // picture where the game shows none (side76-82). Left out, nothing else visible goes (side83): most likely the
    // pass that draws the soldiers into their shadow texture.
    if (camera->other) {
      left_out["(side83: the third perspective scene)"]++;
      prim_note.Drop("side83: the third perspective scene");
      continue;
    }
    lap.To(1);  // rn73b: the object, surface and mesh
    const uint32_t object = g::ReadU32(base, s.node + kNodeObject);
    const uint32_t surface = g::ReadU32(base, s.node + kNodeSurface);
    const uint32_t pass_node = s.NodeWithPass();  // for every reader of its shader state or its pass
    if (!Pointer(object) || !Pointer(surface)) {
      left_out["no object or surface"]++;
      prim_note.Drop("no object or surface");
      continue;
    }
    // [clock-effects-audit] 2026-12-22: a plain mesh has no model, material maps or light: its draw is made whole here
    if (s.old_class == kOldPlainMesh) {
      ngl_vk_mesh_draw plain{};
      std::string why_not;
      if (!plain_mesh::PlainMesh(base, s.scene, s.node).FillDraw(plain, why_not)) {
        left_out["(plain meshes) " + why_not]++;
        prim_note.Drop("plain mesh: " + why_not);
        if (REXCVAR_GET(cod3_debug_ngl_side)) plain_mesh::Tally::Shared().LeftOut(why_not);
        continue;
      }
      std::memcpy(plain.view_projection, camera->view_projection, sizeof plain.view_projection);
      if (camera->split) {  // kept in its player's part of the screen
        plain.scissor_x = camera->scissor_x;
        plain.scissor_y = camera->scissor_y;
        plain.scissor_width = camera->scissor_width;
        plain.scissor_height = camera->scissor_height;
      }
      if (REXCVAR_GET(cod3_debug_ngl_side)) plain_mesh::Tally::Shared().Drew(plain);
      left_out["(plain meshes drawn: tracers, lights' squares and beams, polygons)"]++;
      NoteDrawPlace(notes, base, draws.size(), surface, plain);
      notes.NoteGameLit(draws.size(), false);
      notes.NotePlant(draws.size(), plain, false);
      draws.push_back(plain);
      if (flicker_log) g_flicker_from.resize(draws.size());
      prim_note.Submitted();
      continue;
    }
    // [rexglue-native thread 3] fl3: a model whose material the game hasn't drawn yet waits (WaitsForFirstBind)
    if (!s.old_class && REXCVAR_GET(cod3_native_wait_first_bind) &&
        WaitsForFirstBind(base, g::ReadU32(base, s.node + kNodeMaterial), frame)) {
      left_out["(fl3: its material has no sampler list yet: drawn once the game has drawn it)"]++;
      prim_note.Drop("fl3: waits for its material's first bind");
      continue;
    }
    // rn43a: its pass's values as the game drew it, for the pass readers below (cod3_debug_ngl_side_drawn_values)
    const DrawnScope drawn_scope(object, frame);
    const DrawSceneScope draw_scene(s.scene);  // [thread2 staleblock] the pass readers' scene
    // fix A phase A2: with "game", the pass readers below read this draw's own values (takepass)
    const takepass::DrawScope pass_scope(from_game, s.scene,
                                         s.old_class ? 0 : g::ReadU32(base, s.node + kNodeShaderState),
                                         s.old_class ? 0 : g::ReadU32(base, s.node + kNodeMaterial), object,
                                         static_cast<size_t>(&s - census.solids.data()), frame, own_light);
    // [acct2-bro] 2026-11-28 pools1128: no skip of every surface once one mesh didn't fit (g_meshes_full): MeshFor
    // leaves out the one that didn't (cached as not drawable until the next forget), the rest draw as before
    std::string why;
    Geometry geo;  // [acct2-bro] 2026-11-13 rn75a: as MeshFor read it (not read a second time)
    // pt1: the game's primitive type and tessellation (technique nodes only: an old class has no technique)
    const primtypes::Shape shape = primtypes::Of(base, s.node, surface, s.old_class == kNotOld);
    uint32_t impact_corners = 0, impact_indices = 0;  // impactmark: this frame's, for the marks only
    const uint32_t mesh = s.old_class == kOldImpact
                              ? ImpactMarkMesh(base, s.scene, object, surface,
                                               REXCVAR_GET(cod3_debug_ngl_side_impact_marks) != 2, why, geo,
                                               impact_corners, impact_indices)
                              // oldclasses batch 5: the tire tracks' strips, this frame's corners (as the marks')
                              : s.old_class == kOldWheelMark
                                  ? oldclasses::WheelMarkMesh(base, object, surface,
                                                              g::ReadU32(base, s.node + kNodeMaterial), why, geo,
                                                              impact_corners, impact_indices)
                              : MeshFor(base, surface, why, false, &geo, &shape);
    if (!mesh) {
      left_out[why]++;
      prim_note.Drop("mesh: " + why);
      if (s.old_class == kOldImpact) ImpactMarkLog::Shared().LeftOut(why);
      continue;
    }
    ngl_vk_mesh_draw d{};
    d.mesh = mesh;
    d.corners = impact_corners;      // impactmark: 0 but for the impact marks
    d.index_count = impact_indices;  // (their marks' triangles of the fixed mesh; 0: the mesh's own)
    const uint32_t material = g::ReadU32(base, s.node + kNodeMaterial);
    // [rexglue-native thread2 helper oldclasses] 2026-12-08: the texture coordinates cdSimpleUVAnim's and cdPropeller's vertex shaders move,
    // in this frame's own corners over the cached mesh's triangles. A zero offset leaves the mesh's own corners (u + 0
    // is u). Left out, with why, when the frame's corner room is full: never drawn unmoved.
    // oldclasses batch 10 (item 1e): each corner also lit by the vertex shader's sum of the exact light upload
    // (oldclasses::SimpleLitCorners); a node that can't be made exactly is left out, counted (never lit otherwise).
    // cdSimple (cod3_native_simple_exact): its vertex shader 0x8200ABB8's light and fog per corner
    // (oldclasses::SimpleFogCorners); a node that can't keeps the earlier way, counted.
    bool simple_exact = false;            // batch 10: lit (and for cdSimple fogged) by the corners, not by ngl_vk
    oldclasses::SimpleFog simple_fog{};   // batch 10: cdSimple's fog registers (its color goes in the draw)
    const bool fullbright = FieldEnd::IsReadable(oldclasses::kFullbright + 3) && g::ReadU32(base, oldclasses::kFullbright) == 1;
    if (s.old_class == kOldUvAnim || s.old_class == kOldPropeller) {
      const bool propeller = s.old_class == kOldPropeller;
      const std::string what = propeller ? "(oldclasses) a cdPropeller node left out: "
                                         : "(oldclasses) a cdSimpleUVAnim node left out: ";
#if defined(NGL_VK_COLOR_TWICE) && defined(NGL_VK_BLENDED_CULL)
      oldclasses::SimpleUpload upload;
      if (fullbright) {
        left_out[what + "\"fullbright\" is 1 (its other pixel shader)"]++;
        continue;
      }
      if (!oldclasses::SimpleUploadOf(base, s.scene, object, upload, why)) {
        left_out[what + why]++;
        continue;
      }
      if (!propeller) {
        float offset[2];
        oldclasses::UvOffset(base, object, offset);
        d.corners = oldclasses::SimpleLitCorners(base, surface, geo, shape, upload, [&offset](float& u, float& v) {
          u += offset[0];  // 0x82005798's microcode, instruction 27: add r1.xy, r4, c16
          v += offset[1];
        }, why);
        if (d.corners && (offset[0] != 0.0f || offset[1] != 0.0f))
          left_out["(oldclasses: of those, cdSimpleUVAnim's with this frame's offset)"]++;
      } else {
        const oldclasses::Turn turn = oldclasses::PropellerTurn(oldclasses::PropellerAngle(base, material, s.scene));
        d.corners = oldclasses::SimpleLitCorners(base, surface, geo, shape, upload,
                                                 [&turn](float& u, float& v) { oldclasses::TurnUv(turn, u, v); }, why);
      }
      if (!d.corners) {
        left_out[what + why]++;
        continue;
      }
      simple_exact = true;
#else
      left_out[what + "this ngl_vk lacks color_twice or blended_cull"]++;
      continue;
#endif
    } else if (s.old_class == kOldSimple && REXCVAR_GET(cod3_native_simple_exact)) {
#if defined(NGL_VK_SIMPLE_FOG) && defined(NGL_VK_DRAW_CUT) && defined(NGL_VK_DRAW_ADDRESS)
      // batch 12 (item 2): both vertex shaders (the node's +24 byte: 0 = 0x8200ABB8, 1 = 0x8200ADD0 vertex-colored)
      // and both pixel shaders ("fullbright"), made exactly; the earlier (rn66a) way is retired here: a node that
      // still can't be made is left out, counted with why
      const char* keep = nullptr;
      oldclasses::SimpleUpload upload;
      const uint32_t shader = Readable(s.node + 24) ? *g::At(base, s.node + 24) : 0xFFu;
      if (shader > 1) {
        keep = "an unknown vertex shader (its node's +24 byte isn't 0 or 1)";
      } else if (!oldclasses::SimpleUploadOf(base, s.scene, object, upload, why) ||
                 !oldclasses::SimpleFogOf(base, s.scene, upload, simple_fog, why)) {
        keep = why.c_str();
      } else {
        d.corners = oldclasses::SimpleFogCorners(base, surface, geo, shape, upload, simple_fog, shader == 1,
                                                 fullbright, why);
        if (d.corners) simple_exact = true;
        else keep = why.c_str();
      }
      if (!simple_exact) {
        left_out[std::string("(oldclasses) a cdSimple node left out: ") + keep]++;
        continue;
      }
      if (shader == 1) left_out["(oldclasses: of those, cdSimple's vertex-colored shader 0x8200ADD0)"]++;
      if (fullbright) left_out["(oldclasses: of those, cdSimple's \"fullbright\" pixel shader 0x8200B0C8)"]++;
#else
      left_out["(oldclasses) a cdSimple node left out: this ngl_vk lacks simple_fog"]++;
      continue;
#endif
    } else if (s.old_class == kOldPrelit || s.old_class == kOldBackground) {
      // oldclasses batch 2: the corners with their own colors (the cached mesh's are white)
      d.corners = oldclasses::ColoredCorners(base, surface, geo, shape, why);
      if (!d.corners) {
        left_out["(oldclasses) a cdSimplePrelit or cdBackground node left out: " + why]++;
        continue;
      }
    } else if (s.old_class == kOldWorldBlend) {
#if defined(NGL_VK_WORLD_BLEND)
      // oldclasses batch 4: its corners with their colors (and the third coordinates when drawn with three textures)
      d.corners = oldclasses::WorldBlendCorners(base, surface, geo, shape,
                                                oldclasses::WorldBlendThird(base, material), why);
      if (!d.corners) {
        left_out["(oldclasses) a cdWorldBlend node left out: " + why]++;
        continue;
      }
#else
      left_out["(oldclasses) a cdWorldBlend node left out: this ngl_vk has no world_blend"]++;
      continue;
#endif
    }
    // oldclasses batch 9: cdSimpleAlpha's and cdAirplaneMetal's corners, each corner lit by its vertex shader's sum
    // of the exact light upload (oldclasses::SimpleUploadOf: 0x82150498 from the draw's own scene's light set);
    // SimpleAlpha's state (color, mode, pre-pass) as its Render makes it (oldclasses::AlphaStateOf). Whatever can't be
    // made exactly leaves the node out, counted with why.
    oldclasses::AlphaState alpha_state{};
    uint32_t alpha_prepass_corners = 0;  // SimpleAlpha's pre-pass corners (0: no pre-pass)
    if (s.old_class == kOldSimpleAlpha || s.old_class == kOldAirplaneMetal) {
      const bool metal = s.old_class == kOldAirplaneMetal;
      const std::string what = metal ? "(oldclasses) a cdAirplaneMetal node left out: "
                                     : "(oldclasses) a cdSimpleAlpha node left out: ";
      oldclasses::SimpleUpload upload;
      if (!oldclasses::SimpleUploadOf(base, s.scene, object, upload, why)) {
        left_out[what + why]++;
        continue;
      }
      if (metal) {
        // batch 10 (item 1): vf2 / vf3 proven TANGENT0 / BINORMAL0 by the vertex shader's element list; the draw's own
        // bound declaration must hold them where geo read them, or the node is left out
        if (!oldclasses::BoundDeclarationAgrees(base, surface, geo, why)) {
          left_out[what + why]++;
          continue;
        }
        float way[3], eye[3];
        if (!oldclasses::MetalWayAndEye(base, s.scene, object, upload, way, eye, why)) {
          left_out[what + why]++;
          continue;
        }
        d.corners = oldclasses::MetalCorners(base, surface, geo, shape, upload, way, eye, why);
      } else {
        if (!oldclasses::AlphaStateOf(base, object, material, alpha_state, why)) {
          left_out[what + why]++;
          continue;
        }
        d.corners = oldclasses::AlphaCorners(base, surface, geo, shape, upload, alpha_state.c14, false, why);
        if (d.corners && alpha_state.prepass) {
          alpha_prepass_corners =
              oldclasses::AlphaCorners(base, surface, geo, shape, upload, alpha_state.c14, true, why);
          if (!alpha_prepass_corners) d.corners = 0;
        }
      }
      if (!d.corners) {
        left_out[what + why]++;
        continue;
      }
    }
    // oldclasses batch 7: cdWater's corners (oldclasses::WaterCorners), with the scroll cod3_native_water_scroll names
    if (s.old_class == kOldWater) {
#if defined(NGL_VK_WORLD_BLEND) && defined(NGL_VK_BLENDED_CULL)
      if (std::string(REXCVAR_GET(cod3_native_water_scroll)) == "console") {
        left_out["(oldclasses) a cdWater node left out: the console's scroll (its leftover c6) isn't knowable here"]++;
        continue;
      }
      float scroll[2];
      if (!oldclasses::WaterIntendedScroll(base, material, s.scene, scroll)) {
        left_out["(oldclasses) a cdWater node left out: its scroll speeds aren't readable or the scroll isn't a "
                 "number"]++;
        continue;
      }
      d.corners = oldclasses::WaterCorners(base, surface, geo, shape, oldclasses::WaterTwoTextures(base, material),
                                           scroll, why);
      if (!d.corners) {
        left_out["(oldclasses) a cdWater node left out: " + why]++;
        continue;
      }
#else
      left_out["(oldclasses) a cdWater node left out: this ngl_vk has no world_blend or blended_cull"]++;
      continue;
#endif
    }
    // oldclasses batch 12: cdFlag's corners, its vertex shader per corner from its Render's own constants
    if (s.old_class == kOldFlag) {
#if defined(NGL_VK_COLOR_TWICE) && defined(NGL_VK_DRAW_CUT) && defined(NGL_VK_DRAW_ADDRESS)  // (cod3mp too: FlagProgram)
      oldclasses::FlagConstants flag;
      if (!oldclasses::FlagConstantsOf(base, s.scene, object, material, surface, flag, why)) {
        left_out["(oldclasses) a cdFlag node left out: " + why]++;
        continue;
      }
      d.corners = oldclasses::FlagCorners(base, surface, geo, shape, flag, why);
      if (!d.corners) {
        left_out["(oldclasses) a cdFlag node left out: " + why]++;
        continue;
      }
      left_out[oldclasses::FlagProgram::kAlwaysVertical ? "(oldclasses: of those, cdFlag's by cod3mp's shader)"
               : flag.to_flag[2][0] == 0.0f             ? "(oldclasses: of those, cdFlag's with Vertical (c14.x) 0)"
                                                        : "(oldclasses: of those, cdFlag's with Vertical (c14.x) not 0)"]++;
#else
      left_out["(oldclasses) a cdFlag node left out: this ngl_vk lacks color_twice or draw_cut"]++;
      continue;
#endif
    }
    d.tint = 0x404040u | (((material * 2654435761u) >> 8) & 0xBFBFBFu);
    lap.To(2);  // rn73b: the geometry and the hunts
    const bool skinned = geo.blend_weights >= 0 && geo.blend_indices >= 0;
    // [acct2-bro] 2026-11-13 rn75b: the logging helpers on picture frames only (g_quiet: a live frame)
    if (!s.old_class && !g_quiet) {  // an old class's node has no shader state and its material no sampler list
      ShowSamplers(base, material, geo.stride, skinned);
      ShowShaderState(base, g::ReadU32(base, s.node + kNodeShaderState));
      HuntFog(base, g::ReadU32(base, s.node + kNodeShaderState));
      HuntLights(base, g::ReadU32(base, s.node + kNodeShaderState));  // side181
    }
    lap.To(3);  // rn73b: the samplers and textures
    const TextureFrame look_frame = FrameFor(base, s.scene, object);
    Samplers samplers = s.old_class ? Samplers{} : MaterialSamplers(base, material, skinned, look_frame.value);
    if (s.old_class) {
      if (s.old_class == kOldWorld) samplers.lightmap = SecondTexture(base, material);
      left_out[s.old_class == kOldWorld   ? "(of those, cdWorld's nodes)"
               : s.old_class == kOldDecal ? "(of those, cdDecal's nodes)"  // rn48e
               : s.old_class == kOldGun   ? "(of those, cdGun's and cdGunSight's nodes)"  // turretmg
               : s.old_class == kOldImpact ? "(of those, cdDynamicDecal's nodes)"  // impactmark
               : s.old_class == kOldUvAnim ? "(of those, cdSimpleUVAnim's nodes)"  // oldclasses
               : s.old_class == kOldPropeller ? "(of those, cdPropeller's nodes)"  // oldclasses
               : s.old_class == kOldPrelit ? "(of those, cdSimplePrelit's nodes)"  // oldclasses batch 2
               : s.old_class == kOldBackground ? "(of those, cdBackground's nodes)"  // oldclasses batch 2
               : s.old_class == kOldWorldBlend ? "(of those, cdWorldBlend's nodes)"  // oldclasses batch 4
               : s.old_class == kOldWheelMark ? "(of those, cdWheelMark's nodes)"  // oldclasses batch 5
               : s.old_class == kOldFlag ? "(of those, cdFlag's nodes)"  // oldclasses batch 12
                                          : "(of those, cdSimple's nodes)"]++;
      static std::atomic<int> old_shown{0};
      if (old_shown < 6) {
        ++old_shown;
        REXLOG_INFO("cod3: ngl side: {} node {:08X}: object {:08X}, surface {:08X}, material {:08X}: {} / {}; color "
                    "map {:08X}, lightmap {:08X}; stride {}",
                    s.old_class == kOldWorld   ? "cdWorld"
                    : s.old_class == kOldDecal ? "cdDecal"
                    : s.old_class == kOldGun   ? "cdGun/cdGunSight"  // turretmg
                    : s.old_class == kOldImpact ? "cdDynamicDecal"  // impactmark
                    : s.old_class == kOldUvAnim ? "cdSimpleUVAnim"  // oldclasses
                    : s.old_class == kOldPropeller ? "cdPropeller"  // oldclasses
                    : s.old_class == kOldPrelit ? "cdSimplePrelit"  // oldclasses batch 2
                    : s.old_class == kOldBackground ? "cdBackground"  // oldclasses batch 2
                    : s.old_class == kOldWorldBlend ? "cdWorldBlend"  // oldclasses batch 4
                    : s.old_class == kOldWheelMark ? "cdWheelMark"  // oldclasses batch 5
                    : s.old_class == kOldFlag ? "cdFlag"  // oldclasses batch 12
                                               : "cdSimple",
                    s.node, object, surface, material, Words(base, material, 8), Words(base, material + 0x20, 8),
                    MaterialTexture(base, material), samplers.lightmap, geo.stride);
      }
    }
    if (samplers.looks) {
      left_out[look_frame.own ? "(of those, a look picked by the object's frame)"
                              : "(of those, a look picked by the scene's frame)"]++;
      static std::atomic<int> looks_shown{0};
      if (looks_shown < 16) {
        ++looks_shown;
        const uint32_t name = g::ReadU32(base, samplers.looks + kTextureName);
        // rn40g: and the picked look's own name
        const uint32_t picked = Readable(samplers.color + kTextureName) ? g::ReadU32(base, samplers.color + kTextureName)
                                                                         : 0;
        REXLOG_INFO("cod3: ngl side: looks {:08X} \"{}\" ({} of them): object {:08X} frame {} ({}) -> {:08X} \"{}\"",
                    samplers.looks, Pointer(name) ? InlineName(base, name + 4) : std::string(),
                    g::ReadU32(base, samplers.looks + kLookCount), object, look_frame.value,
                    look_frame.own ? "its own" : "the scene's", samplers.color,
                    Pointer(picked) && Readable(picked) ? InlineName(base, picked + 4) : std::string("-"));
      }
    }
    if (camera->front) {
      std::lock_guard<std::mutex> lock(g_front_mutex);
      // [rexglue-native-render] 2026-11-11 rn48d (from rexglue-native-mp): when the set is full and a new object
      // comes, drop the objects not drawn in the front scene for kFrontGoneFrames frames (and their kept light).
      // An object drawn in the last few frames (the gun and arms in play) is never dropped; while the set is not
      // full nothing changes.
      if (g_front_objects.size() >= 64 && !g_front_objects.count(object)) {
        for (auto it = g_front_objects.begin(); it != g_front_objects.end();) {
          const auto seen = g_front_seen.find(*it);
          if (seen == g_front_seen.end() || frame > seen->second + kFrontGoneFrames) {
            g_front_lights.erase(*it);
            if (seen != g_front_seen.end()) g_front_seen.erase(seen);
            it = g_front_objects.erase(it);
          } else {
            ++it;
          }
        }
      }
      if (g_front_objects.size() < 64) g_front_objects.insert(object);
      if (g_front_objects.count(object)) g_front_seen[object] = frame;
      g_front_drawn_frame.store(frame, std::memory_order_relaxed);  // rn48f
    }
    if (camera->front && !skinned) {  // side90: does a rigid gun part hang on a bone? (the gun sits off)
      static std::atomic<int> rigid_shown{0};
      const uint32_t bone_count = g::ReadU32(base, object + kObjectBoneCount);
      if (rigid_shown < 8) {
        ++rigid_shown;
        REXLOG_INFO("cod3: ngl side: front rigid surface {:08X} of object {:08X}: {} bones at {:08X}, model {:08X}; "
                    "surface +60: {} / {}; object +30: {}", surface, object, bone_count,
                    g::ReadU32(base, object + kObjectBones), g::ReadU32(base, object + kObjectModel),
                    Words(base, surface + 0x60, 8), Words(base, surface + 0x80, 8), Words(base, object + 0x30, 8));
      }
    }
    // dumpgate: with cod3_debug_ngl_side on a dump frame only. ShowSamplers(..., true) saves every sampler's texture,
    // and this ran on live frames with every switch off: saint_lo's frame 7366 spent 58 s in it (STALL.md).
    if (camera->front && DebugDumps()) {  // the gun's materials, once each: the color map, and the list
      static std::unordered_set<uint32_t> front_materials;
      if (front_materials.size() < 10 && front_materials.insert(material).second) {
        REXLOG_INFO("cod3: ngl side: front scene {:08X} material {:08X} ({}): color map {:08X}", s.scene, material,
                    skinned ? "skinned" : "rigid", samplers.color);
        ShowSamplers(base, material, geo.stride, skinned, true);
      }
    }
    const uint32_t color_map = samplers.color ? samplers.color : MaterialTexture(base, material);
    d.texture = TextureFor(base, color_map);
    if (!d.texture && Pointer(color_map)) {  // [acct2-bro] 2026-11-28 pools1128: named but not made: grey, counted
      const RendererTurn turn;
      ++g_pool_tally.grey_draws;
      if (!REXCVAR_GET(cod3_debug_ngl_side_missing_tint)) d.tint = kMissingGrey;
    }
    d.lightmap = TextureFor(base, samplers.lightmap);
    lap.To(4);  // rn73b: the light, fog and the rest
    d.shading = d.lightmap ? NGL_VK_SHADE_LIGHTMAP : NGL_VK_SHADE_LIGHT;
    // side165: lit as the game's lightmapped shaders do (not the old classes': cdWorld's own draw, side90)
    const bool world_lit = d.lightmap && !s.old_class && REXCVAR_GET(cod3_debug_ngl_side_world_light);
    if (d.lightmap && !samplers.color && samplers.env && samplers.normal) {  // side188: water (the puddles)
      {
        std::lock_guard<std::mutex> lock(g_water_mutex);
        if (g_water_objects.size() < 64) g_water_objects.insert(object);
      }
      water_draw = true;  // [acct2-bro] 2026-11-13 rn86d
      // [acct2-bro] 2026-11-13 rn86a: 2 (the default) draws it as the game's water shader (Cod3Water); without
      // ngl_vk's cod3_water, as 0
      int water_mode = REXCVAR_GET(cod3_debug_ngl_side_water);
#if defined(NGL_VK_COD3_WATER)
      if (water_mode == 2 && !Cod3Water(base, pass_node, s.scene, material, samplers, d)) {
        left_out["water: rn86a found no ripple map or no cube for it"]++;
        continue;
      }
#else
      if (water_mode == 2) water_mode = 0;
#endif
      if (water_mode == 0) {  // side189
        left_out["water (no color map, an environment and a normal map): its shader isn't drawn natively yet"]++;
        continue;
      }
      left_out[water_mode == 2 ? "(of those, rn86a: water drawn as the game's water shader)"
                               : "(of those, water: no color map, an environment and a normal map)"]++;
    }
    const LookSource look(base, pass_node);  // [clock-effects-audit] 2026-12-22: which shader has its look
    FabricPass fabric_pass_read;  // rn31: kept for the light below
    bool fabric_read = false;
    bool detail_read = false;  // rn36: the vehicles' detail-mapped metal, its sun as the pass binds it
    bool vehicle_read = false;  // rn39: the vehicles' bumped parts, the same
    bool helmet_read = false;   // rn40t: the soldiers' helmets, the same
    HelmetPass helmet_pass;     // rn40t
    PlainHeadPass plain_head_pass;  // rn40y
    PlainBodyPass plain_body_pass;  // rn60a
    // [rexglue-native] 2026-11-09 rn34: the guns' metal (CFC45995D1294CCE, ReadMetalPass): an environment cube with a
    // normal and a specular map, in a pass bound as that shader's; drawn bumped with the shader's own look (ngl_vk.h
    // metal_cube) and its literals: the rim at saturate(3.546 x (0.337 - N.V)) toward (0.294 0.316 0.412) (c254.y, z
    // and c255.xyz, rn20)
    // [acct2-bro] 2026-11-12 rn51b: the level's cube kept (LentCubes), and lent to a pass that the game draws
    // with it without its material naming it (the M1 Garand's: ReadMetalPlainPass)
    [[maybe_unused]] bool lent_cube = false;  // [acct2-bro] 2026-11-21 rn104: a cube lent to the pass below
    // [acct2-bro] 2026-11-22 rn112: a *metal_mask* sampler lent as the mask, only to a plain metal shader's pass
    bool lent_mask = false;
    if (!samplers.env && !samplers.env_mask && !d.lightmap && samplers.normal &&
        REXCVAR_GET(cod3_debug_ngl_side_rn112) && REXCVAR_GET(cod3_debug_ngl_side_metal_plain)) {
      const uint32_t mask = MetalMaskSampler(base, material);
      if (mask && MetalPlainNode(look)) {
        samplers.env_mask = mask;
        lent_mask = true;
      }
    }
    if (samplers.reflection_cube) {
      part.cubes.NameLens(samplers.reflection_cube);
    } else if (samplers.env && samplers.normal && IsCubeTexture(base, samplers.env)) {
      part.cubes.NameLevel(samplers.env);
      if (camera->front && tr8::cube::On()) tr8::cube::Offer(samplers.env);  // tr8 C1-cube (proof)
    } else if (!samplers.env && !d.lightmap && samplers.normal && samplers.env_mask &&
               REXCVAR_GET(cod3_debug_ngl_side_metal_plain) && MetalPlainNode(look)) {
      const uint32_t own = part.cubes.BorrowLevel();
      const uint32_t lens = own && IsCubeTexture(base, own) ? 0 : part.cubes.BorrowLens();
      const uint32_t level = tr8::cube::On() ? tr8::cube::Level() : 0;  // tr8 C1-cube (proof): the level's
      if (level && IsCubeTexture(base, level)) {
        samplers.env = level;
      } else if (own && IsCubeTexture(base, own)) {
        samplers.env = own;
      } else if (lens && IsCubeTexture(base, lens)) {
        samplers.env = lens;
      }
      lent_cube = samplers.env != 0;
    }
    MetalPass metal_pass;
    if (samplers.env && !d.lightmap && samplers.normal && samplers.env_mask && REXCVAR_GET(cod3_debug_ngl_side_metal) &&
        IsCubeTexture(base, samplers.env) && (metal_pass = ReadMetalPass(base, look)).ok) {
      d.metal_cube = CubeFor(base, samplers.env);
      d.normal_map = TextureFor(base, samplers.normal);
      d.specular_map = TextureFor(base, samplers.env_mask);
      d.metal_scratch = samplers.scratch ? TextureFor(base, samplers.scratch) : 0;
      // [acct2-bro] 2026-11-12 rn53a: the mask's second texture when no sampler says "scratch" (MetalSecondMask)
      uint32_t second_mask = 0;
      if (!samplers.scratch && (metal_pass.kind == kMetalBound || metal_pass.kind == kMetalCompiledIn) &&
          REXCVAR_GET(cod3_debug_ngl_side_metal_second_mask) &&
          (second_mask = MetalSecondMask(base, material, samplers)) != 0) {
        d.metal_scratch = TextureFor(base, second_mask);
      }
      if (metal_pass.mask_twice && !d.metal_scratch) d.metal_scratch = d.specular_map;  // rn112: 873FA02E's mask
      d.metal_brightness = metal_pass.brightness;
      d.metal_reflection = metal_pass.reflection;
      d.metal_power = metal_pass.power;
      std::memcpy(d.metal_hue, metal_pass.hue, sizeof d.metal_hue);
      std::memcpy(d.metal_rim, metal_pass.rim, sizeof d.metal_rim);  // [rexglue-native-guns] rn49c: the pass's
      d.metal_rim_edge = metal_pass.rim_edge;                          // (was CFC45995's -c254.y, -c254.z, c255)
      d.metal_rim_scale = metal_pass.rim_scale;
      d.metal_cube_bias = metal_pass.cube_bias;
#if defined(NGL_VK_METAL_CUBE_BLUR)  // [rexglue-native-guns] 2026-11-11 rn49c: the game's blur of the reflection
      d.metal_cube_blur = metal_pass.blur * static_cast<float>(REXCVAR_GET(cod3_debug_ngl_side_metal_blur)) / 100.0f;
#endif
#if defined(NGL_VK_METAL_CUBE_GAME_GRADIENTS)  // [acct2-bro] 2026-11-21 rn102: the game's two ways
      // [acct2-bro] 2026-11-21 rn104: 1 but where the pass's cube is lent (its blur drawn as 0 draws it); 2 there too
      const int cube_gradients = REXCVAR_GET(cod3_debug_ngl_side_cube_gradients);
      d.metal_cube_game_gradients = cube_gradients >= 2 || (cube_gradients == 1 && !lent_cube) ? 1u : 0u;
#endif
#if defined(NGL_VK_METAL_MASK_FLOOR)  // [acct2-bro] 2026-11-11 rn50a: 687855C9's mask (0: CFC45995's)
      d.metal_mask_floor = metal_pass.mask_floor;
#endif
#if defined(NGL_VK_METAL_NORMAL_DEPTH)  // [acct2-bro] 2026-11-12 rn51b: the shader's Normal_Map_Depth (0: none)
      d.metal_normal_depth = metal_pass.normal_depth;
#endif
      if (metal_pass.sun_bound) {  // its c28, for the light below as rn31's (the way stays the light block's)
        fabric_read = true;
        fabric_pass_read.sun_bound = true;
        std::memcpy(fabric_pass_read.sun_color, metal_pass.sun_color, sizeof fabric_pass_read.sun_color);
      }
      if (!d.metal_cube || !d.normal_map || !d.specular_map) {  // drawn shiny, as before
        d.metal_cube = d.normal_map = d.specular_map = d.metal_scratch = 0;
        fabric_read = false;
        fabric_pass_read = FabricPass{};
      } else {
        left_out[metal_pass.kind == kMetalPlain        ? "(of those, the guns' metal: the plain sum's)"  // [acct2-bro]
                 : metal_pass.kind == kMetalFloor      ? "(of those, the guns' metal: 687855C9BA600FC3)"  // [acct2-bro]
                 : metal_pass.kind == kMetalAlphaTested ? "(of those, the guns' metal: 5CA91BD2CD3CBA09, alpha-tested)"
                 : metal_pass.kind == kMetalCompiledIn ? "(of those, the guns' metal: its numbers compiled in)"
                 : d.metal_scratch ? "(of those, the guns' metal: CFC45995D1294CCE, with a scratch map)"
                                   : "(of those, the guns' metal: CFC45995D1294CCE)"]++;  // [rexglue-native-guns] rn49c
      }
      if (REXCVAR_GET(cod3_debug_ngl_side)) {
        static std::atomic<int> said[4];  // [rexglue-native-guns] rn49c: 4 of each kind (was 3 in all); zero as statics
        if (said[static_cast<int>(metal_pass.kind) & 3].fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("cod3: ngl side: rn34 gun metal (object {:08X}, kind {}, blur {:.3g}): cube {}, scratch {}, "
                      "brightness {:.4g}, reflection {:.4g}, power {:.4g}, hue {:.4g} {:.4g} {:.4g}, cube bias {:.4g}, "
                      "sun {} {:.3f} {:.3f} {:.3f}", object, static_cast<int>(metal_pass.kind), metal_pass.blur,
                      d.metal_cube, d.metal_scratch, metal_pass.brightness,
                      metal_pass.reflection, metal_pass.power, metal_pass.hue[0], metal_pass.hue[1], metal_pass.hue[2],
                      metal_pass.cube_bias, metal_pass.sun_bound ? "bound" : "not bound", metal_pass.sun_color[0],
                      metal_pass.sun_color[1], metal_pass.sun_color[2]);
          // [acct2-bro] 2026-11-12 rn53a: the material's samplers by name and what each role took
          REXLOG_INFO("cod3: ngl side: rn53a gun metal's material {:08X} (object {:08X}, kind {}): samplers: {}; color "
                      "\"{}\", specular \"{}\", normal \"{}\", scratch \"{}\", second mask \"{}\" ({}); normal depth "
                      "{:.3g}", material, object, static_cast<int>(metal_pass.kind), SamplerNames(base, material),
                      TextureOwnName(base, samplers.color), TextureOwnName(base, samplers.env_mask),
                      TextureOwnName(base, samplers.normal), TextureOwnName(base, samplers.scratch),
                      TextureOwnName(base, second_mask), d.metal_scratch, metal_pass.normal_depth);
          LogPassBinding(base, pass_node, "metal");
          ProbePassShaders(base, pass_node, "metal");  // [rexglue-native-guns] 2026-11-11 rn49b
        }
      }
    }
    if (lent_mask && !d.metal_cube) samplers.env_mask = 0;  // [acct2-bro] 2026-11-22 rn112: not drawn as metal
    LensPass lens_pass;  // rn40 (ReadLensPass)
    // rn40: the glass (FC767C09DBD34C2A: an environment cube, no normal map); rn40e: the eyes (5931940F174EA055: a
    // Reflection_Cube_Map, a normal map the shader doesn't bend the normal with, no specular map)
    const bool glass_like = samplers.env && !samplers.normal && REXCVAR_GET(cod3_debug_ngl_side_lens);
    const bool eyes_like = samplers.reflection_cube && !samplers.env && !samplers.env_mask &&
                           REXCVAR_GET(cod3_debug_ngl_side_eyes);
    const uint32_t lens_map = d.lightmap || !samplers.color ? 0
                              : glass_like                  ? samplers.env
                              : eyes_like                   ? samplers.reflection_cube
                                                            : 0;
    // [acct2-bro] 2026-11-22 SP lane, defect E: a scope's lens (ReadScopeLensPass): a color map and the material's
    // reflection_tint map, no normal map, environment or specular map, reflection cube or lightmap, in a pass with
    // D464FD2E's numbers; drawn as rn40's glass of the tinted kind (ngl_vk.h lens_opaque 2) with the level's cube
    // (else the lenses' own, as rn51b lends it). Its sun and alpha are chosen below, with the others'.
    [[maybe_unused]] ScopeLensPass scope_pass;
    [[maybe_unused]] uint32_t scope_tint = 0, scope_cube = 0;
#if defined(NGL_VK_LENS_TINTED)
    if (!lens_map && !d.metal_cube && samplers.color && !d.lightmap && !samplers.normal && !samplers.env &&
        !samplers.env_mask && !samplers.reflection_cube && REXCVAR_GET(cod3_debug_ngl_side_scope_lens) &&
        (scope_pass = ReadScopeLensPass(base, look)).ok &&
        (scope_tint = ReflectionTintSampler(base, material)) != 0) {
      const uint32_t own = part.cubes.BorrowLevel();
      const uint32_t lens = own && IsCubeTexture(base, own) ? 0 : part.cubes.BorrowLens();
      scope_cube = own && IsCubeTexture(base, own) ? own : lens && IsCubeTexture(base, lens) ? lens : 0;
      if (!scope_cube) left_out["(defect E: a scope's lens drawn plain: no level cube seen yet)"]++;
    }
#endif
    if (d.metal_cube) {
      // rn34: drawn as the guns' metal (above)
    } else if (lens_map && IsCubeTexture(base, lens_map) &&
               (lens_pass = ReadLensPass(base, pass_node, glass_like ? kLensGlass : kLensEyes)).ok) {
      // [rexglue-native] 2026-11-10 rn40: glass with an environment cube (the goggle lenses), as FC767C09DBD34C2A draws
      // it (ngl_vk.h lens_cube), blended by its alpha below, where the draw's alpha is chosen; rn40e: or the eyes, as
      // 5931940F174EA055 draws them (opaque, the sun shadowed as the treads')
      const LensRegisters& registers = *lens_pass.registers;
      d.lens_cube = CubeFor(base, lens_map);
      d.lens_opaque = registers.opaque ? 1 : 0;
      d.lens_reflection = lens_pass.reflection;
      d.lens_power = registers.power;
      d.lens_cube_bias = lens_pass.bias;
      std::memcpy(d.lens_sun_place, lens_pass.sun_place, sizeof d.lens_sun_place);
      std::memcpy(d.lens_sun_color, lens_pass.sun_color, sizeof d.lens_sun_color);
      std::memcpy(d.lens_tint, registers.tint, sizeof d.lens_tint);
      d.lens_shadow_floor = lens_pass.floor;
      d.lens_shadow_fade = lens_pass.fade;
      // rn40m: a check of the eyes' parts (cod3_debug_ngl_side_eyes_show)
      d.lens_show = registers.opaque
                        ? static_cast<uint32_t>(std::clamp(REXCVAR_GET(cod3_debug_ngl_side_eyes_show), 0, 3))
                        : 0u;
      left_out[!d.lens_cube          ? "(of those, a cube that can't be made: drawn lit, opaque)"
               : registers.opaque ? "(of those, the eyes with a cube: 5931940F174EA055)"
                                  : "(of those, glass with a cube: FC767C09DBD34C2A, blended)"]++;
      if (REXCVAR_GET(cod3_debug_ngl_side)) {
        static std::atomic<int> said[2];  // (zero as statics)
        if (said[registers.opaque ? 1 : 0].fetch_add(1, std::memory_order_relaxed) < (registers.opaque ? 12 : 4)) {
          // rn40h: and the light kept for its object (its age in frames; none when the game's draws never kept one)
          std::string kept = "none";
          {
            std::lock_guard<std::mutex> lock(g_model_light_mutex);
            const auto it = g_model_lights.find(object);
            if (it != g_model_lights.end()) {
              kept = std::to_string(static_cast<int64_t>(frame) - static_cast<int64_t>(it->second.frame)) +
                     " frames old, row xx red " +
                     std::to_string(it->second.rows[0][0]);
            }
          }
          REXLOG_INFO("cod3: ngl side: rn40h eyes object {:08X} (frame {}): kept light {}", object, frame, kept);
          float at[3] = {};
          for (int i = 0; i < 3 && Readable(object + 0x38); ++i) at[i] = g::ReadF32(base, object + 0x30 + 4 * i);
          // rn40f: and the color map it is drawn with (and the set of looks it was picked from, when it was)
          const auto own_name = [&](uint32_t texture) { return GameTexture(base, texture).Name("-"); };
          REXLOG_INFO("cod3: ngl side: rn40 {} (object {:08X}): cube {}, reflection {:.4g}, bias {:.4g}, sun at "
                      "{:.1f} {:.1f} {:.1f} (the object at {:.1f} {:.1f} {:.1f}), color {:.3f} {:.3f} {:.3f}, "
                      "shadow floor {:.3g}, fade {:.3g}; color map {:08X} \"{}\" (looks {:08X} \"{}\", frame {})",
                      registers.opaque ? "eyes" : "glass", object, d.lens_cube, lens_pass.reflection,
                      lens_pass.bias, lens_pass.sun_place[0], lens_pass.sun_place[1], lens_pass.sun_place[2], at[0],
                      at[1], at[2], lens_pass.sun_color[0], lens_pass.sun_color[1], lens_pass.sun_color[2],
                      lens_pass.floor, lens_pass.fade, samplers.color, own_name(samplers.color), samplers.looks,
                      samplers.looks ? own_name(samplers.looks) : std::string("-"), look_frame.value);
        }
      }
#if defined(NGL_VK_LENS_TINTED)
    } else if (scope_cube) {  // [acct2-bro] 2026-11-22 SP lane, defect E: a scope's lens, as D464FD2E draws it
      d.lens_cube = CubeFor(base, scope_cube);
      d.lens_opaque = 2;
      d.lens_reflection = scope_pass.reflection;
      d.lens_power = kScopeLensPower;
      d.lens_cube_bias = scope_pass.bias;
      std::memcpy(d.lens_tint, scope_pass.tint, sizeof d.lens_tint);
      d.lens_tint_map = TextureFor(base, scope_tint);
      d.lens_color_scale = scope_pass.color_scale;
      std::memcpy(d.lens_out_scale, scope_pass.out_scale, sizeof d.lens_out_scale);
      left_out[!d.lens_cube        ? "(defect E: a scope's lens drawn plain: its cube not made)"
               : d.lens_tint_map ? "(defect E: a scope's lens as tinted glass: D464FD2ECA69C5E4)"
                                 : "(defect E: a scope's lens as tinted glass without its tint map)"]++;
      if (REXCVAR_GET(cod3_debug_ngl_side)) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("cod3: ngl side: defect E scope lens (object {:08X}, material {:08X}): cube {:08X} -> {}, tint "
                      "map {:08X} \"{}\" -> {}, color x {:.4g}, out x {:.4g} {:.4g} {:.4g}, tint {:.4g} {:.4g} "
                      "{:.4g}, cube x {:.4g}, bias {:.4g}", object, material, scope_cube, d.lens_cube, scope_tint,
                      TextureOwnName(base, scope_tint), d.lens_tint_map, d.lens_color_scale, d.lens_out_scale[0],
                      d.lens_out_scale[1], d.lens_out_scale[2], d.lens_tint[0], d.lens_tint[1], d.lens_tint[2],
                      d.lens_reflection, d.lens_cube_bias);
        }
      }
#endif
    } else if (samplers.env && !d.lightmap) {  // side88: shiny (the guns): the environment map times the specular
                                                // map, added
      d.env_texture = TextureFor(base, samplers.env);
      d.env_mask = samplers.env_mask ? TextureFor(base, samplers.env_mask) : 0;
#if defined(NGL_VK_ENV_STRENGTH)
      // [acct2-bro] 2026-11-22 rn111: the bullets (the .30 cal's belt, the shotgun's shells; x216: far too bright in
      // a dark room): their pixel shader B0D2C2278FE3586C (x216's dump, read whole) ends
      //   color = (light x base + (highlights + c254.z x environment) x c254.w x specular map) x c255.yxz
      // with c254 = (0, 1, 0.2, 1.14) and c255 = (0.6155, 0.659, 0.6122, 1) as its literals, where this path added
      // environment x specular map at full strength with no tint. The strength and tint from the pass's own
      // literals (its highlights are not drawn here).
      if (!samplers.normal && d.env_mask && REXCVAR_GET(cod3_debug_ngl_side_rn111)) {
        uint32_t w[32];
        // The shader is known by its whole literal block (x217's pass probe: c252 and c253 zero, then these), as
        // rn110's shapes are: another shiny shader with numbers in the same places keeps the path it had.
        if (PassPixelLiterals(base, pass_node, w) && w[0] == 0 && w[1] == 0 && w[2] == 0 && w[3] == 0 && w[4] == 0 &&
            w[5] == 0 && w[6] == 0 && w[7] == 0 && w[8] == 0 && w[9] == 0x3F800000u && w[10] == 0x3E4CCCCDu &&
            w[11] == 0x3F91EB85u && w[12] == 0x3F1D907Eu && w[13] == 0x3F28B439u && w[14] == 0x3F1CB9DCu &&
            w[15] == 0x3F800000u) {
          float v[16];  // c252 .. c255
          std::memcpy(v, w, sizeof v);
          const float strength = v[10] * v[11];
          if (strength > 0.0f && strength < 4.0f && v[12] > 0.0f && v[12] < 4.0f && v[13] > 0.0f && v[13] < 4.0f &&
              v[14] > 0.0f && v[14] < 4.0f) {
            d.env_strength = strength;
            d.env_tint[0] = v[13];
            d.env_tint[1] = v[12];
            d.env_tint[2] = v[14];
            left_out["(of those, shiny with the game's strength and tint: B0D2C2278FE3586C)"]++;
          }
        }
      }
#endif
      left_out[d.env_mask ? "(of those, shiny: environment map x specular map)" : "(of those, shiny: environment map)"]++;
      // rn40: glass with a cube that wasn't taken as FC767C09DBD34C2A's, with cod3_debug_ngl_side, to see why
      if (REXCVAR_GET(cod3_debug_ngl_side) && lens_pass.why[0]) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("cod3: ngl side: rn40 a cube without a normal map (object {:08X}) not taken as glass: {}",
                      object, lens_pass.why);
          LogPassBinding(base, pass_node, "not taken as glass");
          ProbePassShaders(base, pass_node, "not taken as glass");  // [acct2-bro] 2026-11-22 rn110a: the bullets' pass
        }
      }
      // rn34: a gun whose pass isn't the metal shader's, once with cod3_debug_ngl_side, to see what binds it
      if (REXCVAR_GET(cod3_debug_ngl_side) && samplers.normal && IsCubeTexture(base, samplers.env)) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 3) {
          REXLOG_INFO("cod3: ngl side: rn34 shiny with a cube (object {:08X}), not taken as the metal shader's: "
                      "specular map {:08X}, scratch {:08X}", object, samplers.env_mask, samplers.scratch);
          LogPassBinding(base, pass_node, "shiny with a cube");
          ProbePassShaders(base, pass_node, "shiny with a cube");  // [rexglue-native-guns] 2026-11-11 rn49b
        }
      }
    } else if (samplers.normal && !d.lightmap && REXCVAR_GET(cod3_debug_ngl_side_bumped)) {  // side117: per-pixel
                                                                                            // lit (CDBAC602): bumped
      lap.To(5);  // [acct2-bro] 2026-11-13 rn76a: the bumped kinds' passes
      // rn40e: an eyes cube that wasn't taken as 5931940F174EA055's, with cod3_debug_ngl_side, to see why
      if (REXCVAR_GET(cod3_debug_ngl_side) && eyes_like && lens_pass.why[0]) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("cod3: ngl side: rn40e a reflection cube (object {:08X}) not taken as the eyes: {}", object,
                      lens_pass.why);
          LogPassBinding(base, pass_node, "not taken as the eyes");
        }
      }
      d.normal_map = TextureFor(base, samplers.normal);
      d.specular_map = samplers.env_mask ? TextureFor(base, samplers.env_mask) : 0;
      left_out[d.specular_map ? "(of those, bumped: normal map, specular map)" : "(of those, bumped: normal map)"]++;
      // rn40x: the helmets' two shaders by their materials' samplers: 1D4725CE's hold neither swatch, ADC02DCE's both
      const bool helmet_samplers = (!samplers.normal_swatch && !samplers.noise_swatch) ||
                                   (samplers.normal_swatch && samplers.noise_swatch);
      // [rexglue-native] 2026-11-09 rn24: the uniforms (the fabric pixel shader 3BA30872B3955C23), with the
      // shader's own literals: the swatch at (uv - 0.5) x 28.717 + 0.5 (c252.y), the diffuse x 0.51 (c254.w) lifted
      // toward pow(diffuse, (0.50694, 0.583088, 0.71)) (c255.x, w, z), highlights of power 30 (c254.z)
      if (d.specular_map && samplers.fabric_mask && samplers.normal_swatch && REXCVAR_GET(cod3_debug_ngl_side_fabric)) {
        constexpr float kFabricSwatchRepeat = 28.717f;
        constexpr float kFabricDiffuseScale = 0.51f;
        constexpr float kFabricSheen[3] = {0.50694f, 0.583088f, 0.71f};
        constexpr float kFabricSpecularPower = 30.0f;
        // rn30: the soldiers' own uniforms are drawn by 21168F53BCF9D156 instead (rn28; the pass's binding tells,
        // ReadFabricPass), its literals read from the register file at its draws (rn29: c253 (28.717 3 2 0), c254
        // (0.655 50 -1 -0.5), c255 (0.5 -1 0 1)): the same swatch and edge, no 0.51, one sheen power 0.655 for all
        // three channels (c254.x), highlights of power 50 (c254.y), and the sun never under COD_SHADOW_GREYLEVEL,
        // eased toward 1 by COD_SHADOW_FARZ x the view depth (their vertex shader 85DA0D7EC65AC77C's o1.w). Some
        // bodies (bangboom's, papajack's) are also drawn by ADC02DCE4FDC9253, bound the same way; taken as these.
        constexpr float kSoldierFabricSheen = 0.655f;
        constexpr float kSoldierFabricSpecularPower = 50.0f;
        fabric_pass_read = ReadFabricPass(look);
        fabric_read = true;
        const FabricPass& fabric_pass = fabric_pass_read;
        d.fabric_mask = TextureFor(base, samplers.fabric_mask);
        d.normal_swatch = TextureFor(base, samplers.normal_swatch);
        d.fabric_swatch_repeat = kFabricSwatchRepeat;
        d.fabric_diffuse_scale = fabric_pass.third_person ? 1.0f : kFabricDiffuseScale;
        std::memcpy(d.fabric_sheen, kFabricSheen, sizeof d.fabric_sheen);
        if (fabric_pass.third_person) {
          for (float& power : d.fabric_sheen) power = kSoldierFabricSheen;
        }
        d.fabric_specular_power = fabric_pass.third_person ? kSoldierFabricSpecularPower : kFabricSpecularPower;
        d.fabric_shadow_floor = fabric_pass.shadow_floor;
        d.fabric_shadow_fade = fabric_pass.shadow_fade;
        if (d.fabric_mask && d.normal_swatch) {
          left_out[fabric_pass.third_person ? "(of those, the soldiers' own fabric: 21168F53BCF9D156)"
                                            : "(of those, the uniforms' fabric: mask and woven swatch)"]++;
        }
        if (fabric_pass.third_person && REXCVAR_GET(cod3_debug_ngl_side)) {  // rn30: the values as read, a few times
          static std::atomic<int> said{0};
          if (said.fetch_add(1, std::memory_order_relaxed) < 3) {
            REXLOG_INFO("cod3: ngl side: rn30 soldier fabric (object {:08X}): shadow floor {:.4g}, fade {:.4g}", object,
                        fabric_pass.shadow_floor, fabric_pass.shadow_fade);
          }
        }
        if (REXCVAR_GET(cod3_debug_ngl_side)) LogPassBinding(base, pass_node, "fabric");  // rn25
      } else if (d.specular_map && !samplers.fabric_mask && !samplers.detail &&
                 helmet_samplers && REXCVAR_GET(cod3_debug_ngl_side_helmets) &&
                 (helmet_pass = ReadHelmetPass(look)).ok) {
        // [rexglue-native] 2026-11-10 rn40t: the soldiers' helmets (ReadHelmetPass), drawn as the skin with
        // 1D4725CEF0551EBB's numbers. That shader has no noise swatch: its specular map stands in the swatch's place
        // with a share of 0, so the highlights' mask is 2.38486 x the specular map alone. Its sun (color and place) is
        // taken as the uniforms' below.
        // rn40u: told by the pass, before the skin's test (a material with a Noise_Swatch was taken by the skin's
        // branch, found not to be the skin's pass, rows from c19, and left as a generic bumped draw). 21168F53 (the
        // uniforms) binds the same registers; its materials have a Fabric_Mask and are taken above.
        // rn40x: and by the material's samplers: with neither swatch 1D4725CE, with both (and no Fabric_Mask)
        // ADC02DCE4FDC9253, drawn the same way with its woven swatch folded in and its noise swatch in the
        // highlights' mask (kWoven...); with one only, neither (as before).
        const bool woven = samplers.normal_swatch && samplers.noise_swatch;
        d.fabric_diffuse_scale = 1.0f;
        d.fabric_specular_power = kHelmetSpecularPower;
        d.skin_edge_lift = kHelmetEdgeLift;
        if (woven) {
          d.noise_swatch = TextureFor(base, samplers.noise_swatch);
          d.fabric_swatch_repeat = kWovenNoiseRepeat;
          d.skin_specular_scale = kWovenSpecularScale;
          d.skin_noise_mix = kWovenNoiseMix;
          d.skin_swatch = TextureFor(base, samplers.normal_swatch);
          d.skin_swatch_repeat = kWovenSwatchRepeat;
        } else {
          d.noise_swatch = d.specular_map;
          d.fabric_swatch_repeat = 1.0f;
          d.skin_specular_scale = kHelmetSpecularScale;
          d.skin_noise_mix = 0.0f;
        }
        d.fabric_shadow_floor = helmet_pass.shadow_floor;
        d.fabric_shadow_fade = helmet_pass.shadow_fade;
        fabric_read = true;
        helmet_read = true;
        fabric_pass_read = FabricPass{};
        fabric_pass_read.sun_bound = true;
        std::memcpy(fabric_pass_read.sun_color, helmet_pass.sun_color, sizeof fabric_pass_read.sun_color);
        fabric_pass_read.sun_placed = helmet_pass.sun_placed;
        std::memcpy(fabric_pass_read.sun_place, helmet_pass.sun_place, sizeof fabric_pass_read.sun_place);
        left_out[woven ? "(of those, woven helmets and bodies: ADC02DCE4FDC9253)"
                       : "(of those, the soldiers' helmets: 1D4725CEF0551EBB)"]++;
        if (REXCVAR_GET(cod3_debug_ngl_side)) {  // once for each material, up to 12: what is taken as a helmet
          static std::mutex mutex;
          static std::vector<uint32_t> logged;
          bool fresh = false;
          {
            std::lock_guard<std::mutex> lock(mutex);
            if (logged.size() < 12 && std::find(logged.begin(), logged.end(), material) == logged.end()) {
              logged.push_back(material);
              fresh = true;
            }
          }
          if (fresh) {
            const std::string name = GameTexture(base, samplers.color).Name("-");
            REXLOG_INFO("cod3: ngl side: rn40t helmet {} (material {:08X}, object {:08X}, color map {}): sun {:.3f} "
                        "{:.3f} {:.3f} from {:.0f} {:.0f} {:.0f}, floor {:.4g}, fade {:.4g}; rn40w samplers: {}; rn40x "
                        "noise {}, woven swatch {}", woven ? "ADC02DCE4FDC9253" : "1D4725CEF0551EBB", material, object,
                        name, helmet_pass.sun_color[0], helmet_pass.sun_color[1], helmet_pass.sun_color[2],
                        helmet_pass.sun_place[0], helmet_pass.sun_place[1], helmet_pass.sun_place[2],
                        helmet_pass.shadow_floor, helmet_pass.shadow_fade, SamplerNames(base, material),
                        d.noise_swatch, d.skin_swatch);
          }
        }
      } else if (d.specular_map && samplers.noise_swatch && !samplers.fabric_mask &&
                 REXCVAR_GET(cod3_debug_ngl_side_skin)) {
        // rn32: the soldiers' heads, when the pass is the game's skin shader 3949D29E09A78AA1 (its rows from c20;
        // the arms' CDBAC6026B525050 has a Noise_Swatch too, rows from c18: rn95a below takes it). Its literals at its
        // draws (rn29): c253 (1.215 0.5 0.38 68.528), c254 (0 1 0.4 68.528), c255 (11.018 0.5 -0.5 -1).
        constexpr float kSkinNoiseRepeat = 11.018f;     // c255.x
        constexpr float kSkinSpecularPower = 68.528f;   // c253.w
        constexpr float kSkinEdgeLift = 1.215f;         // c253.x
        constexpr float kSkinSpecularScale = 0.4f;      // c254.z
        constexpr float kSkinNoiseMix = 0.38f;          // c253.z
        fabric_pass_read = ReadFabricPass(look);
        if (fabric_pass_read.skin) {
          fabric_read = true;
          d.noise_swatch = TextureFor(base, samplers.noise_swatch);
          d.fabric_swatch_repeat = kSkinNoiseRepeat;
          d.fabric_diffuse_scale = 1.0f;
          d.fabric_specular_power = kSkinSpecularPower;
          d.skin_edge_lift = kSkinEdgeLift;
          d.skin_specular_scale = kSkinSpecularScale;
          d.skin_noise_mix = kSkinNoiseMix;
          d.fabric_shadow_floor = fabric_pass_read.shadow_floor;
          d.fabric_shadow_fade = fabric_pass_read.shadow_fade;
          if (d.noise_swatch) left_out["(of those, the soldiers' skin: 3949D29E09A78AA1)"]++;
          if (REXCVAR_GET(cod3_debug_ngl_side)) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 3) {
              REXLOG_INFO("cod3: ngl side: rn32 soldier skin (object {:08X}): shadow floor {:.4g}, fade {:.4g}, sun {} "
                          "{:.3f} {:.3f} {:.3f} from {:.1f} {:.1f} {:.1f}", object, fabric_pass_read.shadow_floor,
                          fabric_pass_read.shadow_fade, fabric_pass_read.sun_bound ? "bound" : "not bound",
                          fabric_pass_read.sun_color[0], fabric_pass_read.sun_color[1], fabric_pass_read.sun_color[2],
                          fabric_pass_read.sun_place[0], fabric_pass_read.sun_place[1], fabric_pass_read.sun_place[2]);
            }
            LogPassBinding(base, pass_node, "skin");
          }
        } else if (REXCVAR_GET(cod3_debug_ngl_side_arm_skin)) {
          // [acct2-bro] 2026-11-15 rn95a: the view model's hands (the arms' CDBAC6026B525050, rows from c18): the
          // skin as above with the numbers compiled into that shader (ReadArmSkinPass), no shadow floor or fade (it
          // reads no COD_SHADOW_FARZ or GREYLEVEL); the sun as its pass binds it (c27, as the sleeves')
          const ArmSkinPass arm = ReadArmSkinPass(look);
          if (arm.ok) {
            fabric_read = true;
            d.noise_swatch = TextureFor(base, samplers.noise_swatch);
            d.fabric_swatch_repeat = arm.noise_repeat;
            d.fabric_diffuse_scale = 1.0f;
            d.fabric_specular_power = arm.power;
            d.skin_edge_lift = arm.edge_lift;
            d.skin_specular_scale = 1.0f;  // the specular map as it is (its instructions 59, 104-109)
            d.skin_noise_mix = arm.noise_mix;
#if defined(NGL_VK_SKIN_TINT)
            std::memcpy(d.skin_tint, arm.tint, sizeof d.skin_tint);
#endif
            d.fabric_shadow_floor = 0.0f;
            d.fabric_shadow_fade = 0.0f;
            if (d.noise_swatch) left_out["(of those, the view model's hands: CDBAC6026B525050)"]++;
          }
        }
      } else if (d.specular_map && samplers.detail && !samplers.fabric_mask && !samplers.noise_swatch &&
                 REXCVAR_GET(cod3_debug_ngl_side_detail)) {
        // [rexglue-native] 2026-11-09 rn36: the vehicles' detail-mapped metal (ReadDetailPass), when the pass is bound
        // as C90DF51FF5AAF4F8's or 8E7F713B9E3C1FAD's; its sun (color and place) taken as the uniforms' below
        const DetailPass detail_pass = ReadDetailPass(base, pass_node);
        if (detail_pass.ok && (d.detail_map = TextureFor(base, samplers.detail)) != 0) {
          d.detail_repeat = detail_pass.repeat;
          d.detail_scale = detail_pass.detail_scale;
          d.detail_normal_scale = detail_pass.normal_scale;
          d.detail_specular_power = detail_pass.power;
          d.fabric_shadow_floor = detail_pass.shadow_floor;
          d.fabric_shadow_fade = detail_pass.shadow_fade;
          fabric_read = true;
          detail_read = true;
          fabric_pass_read = FabricPass{};
          fabric_pass_read.sun_bound = true;
          std::memcpy(fabric_pass_read.sun_color, detail_pass.sun_color, sizeof fabric_pass_read.sun_color);
          fabric_pass_read.sun_placed = true;
          std::memcpy(fabric_pass_read.sun_place, detail_pass.sun_place, sizeof fabric_pass_read.sun_place);
          left_out[detail_pass.shadowed ? "(of those, the vehicles' detail-mapped metal: C90DF51FF5AAF4F8)"
                                        : "(of those, the vehicles' detail-mapped metal: 8E7F713B9E3C1FAD)"]++;
          if (REXCVAR_GET(cod3_debug_ngl_side)) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
              REXLOG_INFO("cod3: ngl side: rn36 detail-mapped metal (object {:08X}, {}): repeat {:.4g}, z scales "
                          "{:.4g} {:.4g}, power {:.4g}, sun {:.3f} {:.3f} {:.3f} from {:.0f} {:.0f} {:.0f}, floor "
                          "{:.4g}, fade {:.4g}", object, detail_pass.shadowed ? "in the shadow range" : "beyond it",
                          detail_pass.repeat, detail_pass.normal_scale, detail_pass.detail_scale, detail_pass.power,
                          detail_pass.sun_color[0], detail_pass.sun_color[1], detail_pass.sun_color[2],
                          detail_pass.sun_place[0], detail_pass.sun_place[1], detail_pass.sun_place[2],
                          detail_pass.shadow_floor, detail_pass.shadow_fade);
            }
          }
        } else {
          d.detail_map = 0;
        }
      } else if (d.specular_map && !samplers.detail && !samplers.fabric_mask && !samplers.noise_swatch &&
                 REXCVAR_GET(cod3_debug_ngl_side_vehicle)) {
        // [rexglue-native] 2026-11-10 rn39: the vehicles' bumped parts (ReadVehiclePass), when the pass is bound as
        // one of their five shaders' (VehicleLayout); its sun (color and place) taken as the uniforms' below
        const VehiclePass vehicle_pass = ReadVehiclePass(base, pass_node, object);
        // [acct2-bro] 2026-11-15 rn99a: or the K98 shader's (ReadK98Pass; its binding has the wheels' shape)
        const K98Pass k98_pass = !vehicle_pass.ok && REXCVAR_GET(cod3_debug_ngl_side_k98) ? ReadK98Pass(base, pass_node)
                                                                                         : K98Pass{};
        if (vehicle_pass.ok) {
          d.vehicle_bumped = 1;
          d.vehicle_normal_scale = vehicle_pass.normal_scale;
          d.vehicle_specular_power = vehicle_pass.power;
          // rn46m: a prop's overlay (the game's c33 is in turns: its angle is 2 pi x frac(c33 + 0.5) - pi)
          if (vehicle_pass.prop && vehicle_pass.overlay_scale > 0.0f && samplers.overlay &&
              (d.overlay_map = TextureFor(base, samplers.overlay)) != 0) {
            constexpr float kPi = 3.14159265358979f;
            const float turns = vehicle_pass.overlay_turn + 0.5f;
            d.overlay_scale = vehicle_pass.overlay_scale;
            d.overlay_angle = 2.0f * kPi * (turns - std::floor(turns)) - kPi;
            std::memcpy(d.overlay_key, vehicle_pass.overlay_key, sizeof d.overlay_key);
          }
          // rn46n (debug): which of the game's shadow maps a prop is drawn against. 85D67F07BA94994B's c24-c27 are
          // the rows that take a world place into the object's shadow map (the game aims five maps a frame, some
          // tightly at a soldier or a group: dev/agents/shadows/NOTES.md), bound to the value block; here as drawn,
          // for 48 props from frame 3000, with the object's place, to count the maps and their widths.
          if (vehicle_pass.prop && REXCVAR_GET(cod3_debug_ngl_side) && frame >= 3000) {
            static std::atomic<int> said_rows{0};
            if (said_rows.fetch_add(1, std::memory_order_relaxed) < 48) {
              const PassBinding vertex_binding = ReadVertexBinding(base, pass_node);
              float rows[4][4] = {};
              bool read = vertex_binding.ok;
              for (uint32_t r = 0; r < 4 && read; ++r) read = ReadBound(base, vertex_binding, 24 + r, rows[r], 4);
              REXLOG_INFO("cod3: ngl side: rn46n prop {:08X} (frame {}) at {:.0f} {:.0f} {:.0f}: shadow rows {}: "
                          "{:.6g} {:.6g} {:.6g} {:.6g} | {:.6g} {:.6g} {:.6g} {:.6g} | {:.6g} {:.6g} {:.6g} {:.6g} | "
                          "{:.6g} {:.6g} {:.6g} {:.6g}; slots {} {} {} {} at +{:X} +{:X} +{:X} +{:X}; sun {:.3f}",
                          object, frame, g::ReadF32(base, object + 0x30), g::ReadF32(base, object + 0x34),
                          g::ReadF32(base, object + 0x38), read ? "read" : "not read",
                          rows[0][0], rows[0][1], rows[0][2], rows[0][3], rows[1][0], rows[1][1], rows[1][2],
                          rows[1][3], rows[2][0], rows[2][1], rows[2][2], rows[2][3], rows[3][0], rows[3][1],
                          rows[3][2], rows[3][3], vertex_binding.slot[24], vertex_binding.slot[25],
                          vertex_binding.slot[26], vertex_binding.slot[27], vertex_binding.offset[24],
                          vertex_binding.offset[25], vertex_binding.offset[26], vertex_binding.offset[27],
                          vehicle_pass.sun_color[0]);
            }
          }
          if (vehicle_pass.prop && REXCVAR_GET(cod3_debug_ngl_side)) {
            static std::atomic<int> said_prop{0};
            if (said_prop.fetch_add(1, std::memory_order_relaxed) < 16) {
              REXLOG_INFO("cod3: ngl side: rn46m prop (object {:08X}, {}): overlay {} scale {:.4g} turn {:.4g} key "
                          "{:.3f} {:.3f} {:.3f}, normal scale {:.4g}, power {:.4g}, sun {:.3f} {:.3f} {:.3f}",
                          object, vehicle_pass.shader, d.overlay_map, vehicle_pass.overlay_scale,
                          vehicle_pass.overlay_turn, vehicle_pass.overlay_key[0], vehicle_pass.overlay_key[1],
                          vehicle_pass.overlay_key[2], vehicle_pass.normal_scale, vehicle_pass.power,
                          vehicle_pass.sun_color[0], vehicle_pass.sun_color[1], vehicle_pass.sun_color[2]);
            }
          }
          d.fabric_shadow_floor = vehicle_pass.shadow_floor;
          d.fabric_shadow_fade = vehicle_pass.shadow_fade;
          fabric_read = true;
          vehicle_read = true;
          fabric_pass_read = FabricPass{};
          fabric_pass_read.sun_bound = true;
          std::memcpy(fabric_pass_read.sun_color, vehicle_pass.sun_color, sizeof fabric_pass_read.sun_color);
          fabric_pass_read.sun_placed = true;
          std::memcpy(fabric_pass_read.sun_place, vehicle_pass.sun_place, sizeof fabric_pass_read.sun_place);
          if (left_out.on()) {
            left_out[std::string("(of those, the vehicles' bumped parts: ") + vehicle_pass.shader + ")"]++;
          }
          {  // [rexglue-native stlo 2026-11-17] patch16 (debug): a watched color map's numbers as read (cod3_debug_ngl_side_watch)
            static std::atomic<int> watched_said{0};
            const std::string watch = frame >= kWatchFrom && watched_said.load(std::memory_order_relaxed) < 4
                                          ? Lower(REXCVAR_GET(cod3_debug_ngl_side_watch))
                                          : std::string();
            if (!watch.empty() && WatchHolds(watch, Lower(TextureOwnName(base, samplers.color))) &&
                watched_said.fetch_add(1, std::memory_order_relaxed) < 4) {
              REXLOG_INFO("cod3: ngl side: stlo watched bumped part \"{}\" (object {:08X}, as {}): normal scale {:.4g}, "
                          "power {:.4g}, sun {:.3f} {:.3f} {:.3f} from {:.0f} {:.0f} {:.0f}, floor {:.4g}, fade {:.4g}; "
                          "the draw's light {:.3f} {:.3f} {:.3f}, ambient {:.3f}, rows {}",
                          TextureOwnName(base, samplers.color), object, vehicle_pass.shader, vehicle_pass.normal_scale,
                          vehicle_pass.power, vehicle_pass.sun_color[0], vehicle_pass.sun_color[1],
                          vehicle_pass.sun_color[2], vehicle_pass.sun_place[0], vehicle_pass.sun_place[1],
                          vehicle_pass.sun_place[2], vehicle_pass.shadow_floor, vehicle_pass.shadow_fade,
                          d.light_color[0], d.light_color[1], d.light_color[2], d.ambient[0], d.irradiance_rows);
            }
          }
          if (REXCVAR_GET(cod3_debug_ngl_side)) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
              REXLOG_INFO("cod3: ngl side: rn39 bumped vehicle part (object {:08X}, {}): normal scale {:.4g}, power "
                          "{:.4g}, sun {:.3f} {:.3f} {:.3f} from {:.0f} {:.0f} {:.0f}, floor {:.4g}, fade {:.4g}", object,
                          vehicle_pass.shader, vehicle_pass.normal_scale, vehicle_pass.power, vehicle_pass.sun_color[0],
                          vehicle_pass.sun_color[1], vehicle_pass.sun_color[2], vehicle_pass.sun_place[0],
                          vehicle_pass.sun_place[1], vehicle_pass.sun_place[2], vehicle_pass.shadow_floor,
                          vehicle_pass.shadow_fade);
            }
          }
        } else if (k98_pass.ok) {  // [acct2-bro] 2026-11-15 rn99a: drawn as a vehicle part with the K98's extras
          d.vehicle_bumped = 1;
          d.vehicle_normal_scale = 1.0f;  // its normal map unscaled
          d.vehicle_specular_power = k98_pass.power;
#if defined(NGL_VK_K98)
          d.k98 = 1;
          std::memcpy(d.k98_tint, k98_pass.tint, sizeof d.k98_tint);
          std::memcpy(d.k98_specular, k98_pass.specular, sizeof d.k98_specular);
          d.k98_light_scale = kK98LightScale;
#endif
          d.fabric_shadow_floor = 0.0f;  // no floor or fade (the K98 reads the game's shadow map as it is)
          d.fabric_shadow_fade = 0.0f;
          fabric_read = true;
          vehicle_read = true;
          fabric_pass_read = FabricPass{};
          fabric_pass_read.sun_bound = true;
          std::memcpy(fabric_pass_read.sun_color, k98_pass.sun_color, sizeof fabric_pass_read.sun_color);
          fabric_pass_read.sun_placed = k98_pass.sun_placed;
          std::memcpy(fabric_pass_read.sun_place, k98_pass.sun_place, sizeof fabric_pass_read.sun_place);
          left_out["(of those, rn99a: the K98 shader's: BDA4BB849BDF0C39)"]++;
          if (REXCVAR_GET(cod3_debug_ngl_side)) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
              REXLOG_INFO("cod3: ngl side: rn99a K98 surface (object {:08X}): power {:.4g}, sun {:.3f} {:.3f} {:.3f} "
                          "{} {:.0f} {:.0f} {:.0f}, tint {:.3f} {:.3f} {:.3f}, specular {:.3f} {:.3f} {:.3f}", object,
                          k98_pass.power, k98_pass.sun_color[0], k98_pass.sun_color[1], k98_pass.sun_color[2],
                          k98_pass.sun_placed ? "from" : "(its place not read)", k98_pass.sun_place[0],
                          k98_pass.sun_place[1], k98_pass.sun_place[2], k98_pass.tint[0], k98_pass.tint[1],
                          k98_pass.tint[2], k98_pass.specular[0], k98_pass.specular[1], k98_pass.specular[2]);
            }
          }
        } else if (REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom && IsTexture(base, samplers.color)) {
          // rn39c: why a watched color map's draw isn't taken (rn39b: some of The Mace's tank objects were, others
          // with the same color maps weren't), once per object, up to 16 lines
          static std::mutex mutex;
          static std::vector<uint32_t> seen;
          const std::string name = GameTexture(base, samplers.color).Name("");
          const std::string watch = Lower(REXCVAR_GET(cod3_debug_ngl_side_watch));
          bool say = false;
          if (!watch.empty() && WatchHolds(watch, Lower(name))) {  // rn63b
            std::lock_guard<std::mutex> lock(mutex);
            if (seen.size() < 16 && std::find(seen.begin(), seen.end(), object) == seen.end()) {
              seen.push_back(object);
              say = true;
            }
          }
          if (say) {
            REXLOG_INFO("cod3: ngl side: rn39c not taken as a vehicle part (frame {}): object {:08X}, \"{}\", node "
                        "{:08X}, rows from c{}, as {}: {}; normal scale {:.4g}, power {:.4g}, sun {:.3f} {:.3f} {:.3f} "
                        "from {:.0f} {:.0f} {:.0f} ({:.0f} off), floor {:.4g}, fade {:.4g}",
                        frame, object, name, s.node,
                        vehicle_pass.rows_at, *vehicle_pass.shader ? vehicle_pass.shader : "-", vehicle_pass.why,
                        vehicle_pass.normal_scale, vehicle_pass.power, vehicle_pass.sun_color[0],
                        vehicle_pass.sun_color[1], vehicle_pass.sun_color[2], vehicle_pass.sun_place[0],
                        vehicle_pass.sun_place[1], vehicle_pass.sun_place[2], vehicle_pass.away,
                        vehicle_pass.shadow_floor, vehicle_pass.shadow_fade);
            LogPassBinding(base, pass_node, ("rn39c " + name).c_str());
          }
        }
      } else if (!d.specular_map && !samplers.fabric_mask && !samplers.detail && !samplers.normal_swatch &&
                 !samplers.noise_swatch && REXCVAR_GET(cod3_debug_ngl_side_plain_heads) &&
                 (plain_head_pass = ReadPlainHeadPass(look)).ok) {
        // [rexglue-native] 2026-11-10 rn40y: the heads drawn without a specular map (ReadPlainHeadPass), as the skin
        // with every extra off: the normal map stands in for the specular map and the noise swatch, with a highlights'
        // scale of 0 (no highlights) and an edge lift of 1; the sun's color, floor and fade from the pass, its way the
        // light's own (the shader's comes from its vertex shader); the soft terminator (ngl_vk.h skin_terminator)
        d.specular_map = d.normal_map;
        d.noise_swatch = d.normal_map;
        d.fabric_swatch_repeat = 1.0f;
        d.fabric_diffuse_scale = 1.0f;
        d.fabric_specular_power = 1.0f;
        d.skin_edge_lift = 1.0f;
        d.skin_specular_scale = 0.0f;
        d.skin_noise_mix = 0.0f;
        d.skin_terminator_bias = kPlainHeadTerminatorBias;
        d.skin_terminator_scale = kPlainHeadTerminatorScale;
        d.fabric_shadow_floor = plain_head_pass.shadow_floor;
        d.fabric_shadow_fade = plain_head_pass.shadow_fade;
        fabric_read = true;
        fabric_pass_read = FabricPass{};
        fabric_pass_read.sun_bound = true;
        std::memcpy(fabric_pass_read.sun_color, plain_head_pass.sun_color, sizeof fabric_pass_read.sun_color);
        left_out["(of those, the heads without a specular map: 2340DF59702A9AD4)"]++;
        if (REXCVAR_GET(cod3_debug_ngl_side)) {
          static std::atomic<int> said{0};
          if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
            REXLOG_INFO("cod3: ngl side: rn40y plain head (material {:08X}, object {:08X}): sun {:.3f} {:.3f} {:.3f}, "
                        "floor {:.4g}, fade {:.4g}; samplers: {}", material, object, plain_head_pass.sun_color[0],
                        plain_head_pass.sun_color[1], plain_head_pass.sun_color[2], plain_head_pass.shadow_floor,
                        plain_head_pass.shadow_fade, SamplerNames(base, material));
          }
        }
      } else if (skinned && !d.specular_map && !samplers.fabric_mask && !samplers.detail &&
                 !samplers.normal_swatch && !samplers.noise_swatch &&
                 REXCVAR_GET(cod3_debug_ngl_side_plain_bodies) &&
                 (plain_body_pass = ReadPlainBodyPass(base, pass_node)).ok) {
        // [acct2-bro] 2026-11-12 rn60a: a soldier's simpler body (ReadPlainBodyPass), as the skin with every extra
        // off: the normal map stands in for the specular map and the noise swatch, with a highlights' scale of 0 and
        // an edge lift of 1, no terminator; the sun's color, place, floor and fade from the pass, as the uniforms'
        // (third_person: the way from position_Light0 to the soldier); the color map times the shader's tint
        d.specular_map = d.normal_map;
        d.noise_swatch = d.normal_map;
        d.fabric_swatch_repeat = 1.0f;
        d.fabric_diffuse_scale = 1.0f;
        d.fabric_specular_power = 1.0f;
        d.skin_edge_lift = 1.0f;
        d.skin_specular_scale = 0.0f;
        d.skin_noise_mix = 0.0f;
        d.fabric_shadow_floor = plain_body_pass.shadow_floor;
        d.fabric_shadow_fade = plain_body_pass.shadow_fade;
#if defined(NGL_VK_SKIN_TINT)
        std::memcpy(d.skin_tint, plain_body_pass.tint, sizeof d.skin_tint);
#endif
        fabric_read = true;
        fabric_pass_read = FabricPass{};
        fabric_pass_read.third_person = true;
        fabric_pass_read.shadow_floor = plain_body_pass.shadow_floor;
        fabric_pass_read.shadow_fade = plain_body_pass.shadow_fade;
        fabric_pass_read.sun_bound = true;
        std::memcpy(fabric_pass_read.sun_color, plain_body_pass.sun_color, sizeof fabric_pass_read.sun_color);
        fabric_pass_read.sun_placed = true;
        std::memcpy(fabric_pass_read.sun_place, plain_body_pass.sun_place, sizeof fabric_pass_read.sun_place);
        left_out[plain_body_pass.shadowed
                     ? "(of those, the soldiers' simpler bodies: D2B5785887F9C326)"
                     : "(of those, the soldiers' simpler bodies without the shadow map: DCC2532F5D60F420)"]++;
        if (REXCVAR_GET(cod3_debug_ngl_side) || REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0) {
          static std::atomic<int> said[2];
          if (said[plain_body_pass.shadowed ? 0 : 1].fetch_add(1, std::memory_order_relaxed) < 6) {
            REXLOG_INFO("cod3: ngl side: rn60a plain body{} (material {:08X}, object {:08X}): tint {:.5f} {:.5f} "
                        "{:.5f}, sun {:.3f} {:.3f} {:.3f} from {:.0f} {:.0f} {:.0f}, floor {:.4g}, fade {:.4g}; "
                        "samplers: {}", plain_body_pass.shadowed ? "" : " without the shadow map (rn60b)", material,
                        object, plain_body_pass.tint[0], plain_body_pass.tint[1],
                        plain_body_pass.tint[2], plain_body_pass.sun_color[0], plain_body_pass.sun_color[1],
                        plain_body_pass.sun_color[2], plain_body_pass.sun_place[0], plain_body_pass.sun_place[1],
                        plain_body_pass.sun_place[2], plain_body_pass.shadow_floor, plain_body_pass.shadow_fade,
                        SamplerNames(base, material));
          }
        }
      } else if (skinned && d.normal_map && !d.specular_map && !samplers.fabric_mask && !samplers.detail &&
                 !samplers.normal_swatch && !samplers.noise_swatch &&
                 REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0) {
        // rn60a (debug): a skinned bumped surface with no specular map that is neither: why not, a few times
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
          uint32_t own[32] = {};
          const bool read = PassPixelLiterals(base, pass_node, own);
          REXLOG_INFO("cod3: ngl side: rn60a not a plain body (material {:08X}, object {:08X}): {}; the plain "
                      "heads' test: {}; its shader's own numbers {}: {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} "
                      "{:08X} {:08X}, {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}", material, object,
                      plain_body_pass.why, plain_head_pass.why, read ? "(words 8 to 15, 24 to 31)" : "(not read)",
                      own[8], own[9], own[10], own[11], own[12], own[13], own[14], own[15], own[24], own[25],
                      own[26], own[27], own[28], own[29], own[30], own[31]);
          LogPassBinding(base, pass_node, "rn60a not a plain body");
        }
      }
    }
    if ((d.metal_cube || d.fabric_mask || d.noise_swatch) && look.ForTwin()) {
      left_out["(of those, a look read from its shadowed shader: drawn without shadows)"]++;
    }
    lap.To(6);  // [acct2-bro] 2026-11-13 rn76a: the sun and the light set
    if (!s.old_class) {
      SurveyMaterial(base, material, object, skinned,
                     d.env_texture ? "shiny" : d.normal_map ? "bumped" : d.lightmap ? "lightmapped" : "plain", frame);
    }
    const char* sun_source = "none";  // rn42y: where the sun handed to ngl_vk came from, for LogLiveLight (debug only)
    {
      Sun sun;
      bool sun_held = false;  // [acct2-bro] 2026-11-13 rn85a: held, not as read (cod3_debug_ngl_side_sun_hold)
      int sun_how = 0;        // [rexglue-native] 2026-11-23 rn117a v4: NodeStateSun's how
      if (!s.old_class && NodeStateSun(base, g::ReadU32(base, s.node + kNodeShaderState), object, world_lit, frame,
                                       sun, &sun_held, &sun_how)) {
        if (sun_held) left_out["(rn85a: the sun its state held, read differently this frame)"]++;
        if (sun_how == 1) left_out["(rn117a: the sun of its state as the game drew it, this frame)"]++;
        if (sun_how == 2) left_out["(rn117a: the sun of its state as the game drew it, an earlier frame)"]++;
        if (world_lit) {  // rn117a (debug only): where a lightmapped draw's sun came from, for the flicker log
          sun_source = sun_how == 1   ? "its state's as drawn (rn117a, this frame)"
                       : sun_how == 2 ? "its state's as drawn (rn117a, an earlier frame)"
                       : sun_held     ? "its state's held (rn85a)"
                                      : "its state's (read now)";
        }
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed)) {
          REXLOG_INFO("cod3: ngl side: the sun travels {:.3f} {:.3f} {:.3f}, color {:.3f} {:.3f} {:.3f}, ambient "
                      "{:.3f} {:.3f} {:.3f}", sun.direction[0], sun.direction[1], sun.direction[2], sun.color[0],
                      sun.color[1], sun.color[2], sun.ambient[0], sun.ambient[1], sun.ambient[2]);
        }
        part.suns.Note(sun, camera->front);
      }
      if (world_lit) {
        WorldLight(base, d, sun.ok ? sun : other_sun, samplers.lightmap, samplers.color);
#if defined(NGL_VK_WORLD_NORMAL_MAP)
        // [acct2-bro] 2026-11-12 rn54a, a test (off by default): the world's normal map in the sun's part of the
        // light. The audit (RENDER-NOTES, 11-12 14:43): 4462 of 4856 lightmapped materials have a normal map and no
        // lightmapped draw took it. ngl_vk's world_normal_map (waw-decomp's, for Call of Duty 2) reads a map laid
        // out as these are (x in alpha, y in green); no specular_lookup is set here, so it needs no world_tables.
        if (d.lightmap_scale > 0.0f && samplers.normal && REXCVAR_GET(cod3_debug_ngl_side_world_normal_map)) {
          d.world_normal_map = TextureFor(base, samplers.normal);
          if (d.world_normal_map) left_out["(of those, rn54a: the world's normal map in the sun's part)"]++;
        }
#endif
#if defined(NGL_VK_WORLD_BUMP)
        // [acct2-bro] 2026-11-12 rn56a, the world's bump, step 1 (a test, off by default): the normal the game's
        // bumped world shaders make (141294CDC7C97127 and kin, read whole: RENDER-NOTES 11-12 14:50-15:40), on a
        // surface whose pass's pixel shader reads a normal map; ngl_vk's world_bump_scale. The census (rn54a): 2741
        // lightmapped materials list a normal map and no lightmapped draw took it.
        if (d.lightmap_scale > 0.0f && samplers.normal && REXCVAR_GET(cod3_debug_ngl_side_world_bump)) {
          const WorldBumpPass bump = ReadWorldBumpPass(base, pass_node);
          if (REXCVAR_GET(cod3_debug_ngl_side)) LogWorldBumpPass(base, pass_node, material, bump);
          const uint32_t map = bump.ok && bump.normal_scale > 0.0f ? TextureFor(base, samplers.normal) : 0;
          if (map) {
            d.world_normal_map = map;
            d.world_tables = 0;
            d.world_bump_scale = bump.normal_scale;
            d.world_bump_frame = static_cast<uint32_t>(REXCVAR_GET(cod3_debug_ngl_side_world_bump_frame)) & 7u;
            left_out["(of those, rn56a: lit by their normal map as the game's shader reads it)"]++;
          } else {
            left_out[std::string("(of those, rn56a: a normal map not taken: ") +
                     (!bump.ok ? bump.why : bump.normal_scale > 0.0f ? "it isn't drawable" : "its scale is 0") +
                     ")"]++;
          }
        }
#endif
        if (!g_quiet) SurveyWorldLights(base, object);  // side182: on the frames saved
        if (d.lightmap_scale > 0.0f && REXCVAR_GET(cod3_debug_ngl_side_world_nearby_lights)) {
          NearbyLights(base, object, d);  // side183
          if (d.point_light_count) left_out["(of those, lit by their nearby lights too)"]++;
        }
        if (d.lightmap_scale > 0.0f) left_out["(of those, the lightmapped world lit as the game's shaders do)"]++;
      }
      if (d.shading == NGL_VK_SHADE_LIGHT) {
        Sun own;
        const bool has_own = ObjectSun(base, object, own, part.suns);
        const int model_light = REXCVAR_GET(cod3_debug_ngl_side_model_light);
        const Sun& scene_sun = sun.ok ? sun : other_sun;  // rn57k
        if (has_own && model_light != 0 && scene_sun.ok) {  // side168: the scene's sun with the set's own lights
          Sun both = own;
          std::memcpy(both.direction, scene_sun.direction, sizeof both.direction);
          std::memcpy(both.color, scene_sun.color, sizeof both.color);
          if (model_light == 1) {  // the set's first light and its others after the sun
            both.more = std::min<uint32_t>(own.more + 1, 3);
            std::memcpy(both.more_direction[0], own.direction, sizeof own.direction);
            std::memcpy(both.more_color[0], own.color, sizeof own.color);
            for (uint32_t k = 1; k < both.more; ++k) {
              std::memcpy(both.more_direction[k], own.more_direction[k - 1], sizeof own.more_direction[k - 1]);
              std::memcpy(both.more_color[k], own.more_color[k - 1], sizeof own.more_color[k - 1]);
            }
          }
          LightWith(d, both);
          d.light_saturate = 0;  // the per-pixel shaders don't hold the light to 1
          left_out["(of those, lit by the scene's sun and their own light set)"]++;
          sun_source = sun.ok ? "its node's" : other_sun_name;  // rn42y, rn57k
        } else if (has_own) {  // side89: its own light set
          LightWith(d, own);
          left_out["(of those, lit by their own light set)"]++;
          sun_source = "its light set's";  // rn42y
        } else {
          LightWith(d, sun.ok ? sun : other_sun);
          if (d.lit) left_out["(of those, lit by the game's sun)"]++;
          sun_source = sun.ok ? "its node's" : other_sun_name;  // rn42y, rn57k
        }
        // rn48a: in cod3mp too (rexglue-native-mp: the gun and arms were near black indoors there; every address
        // this and the keeping below read has its cod3mp value)
        // [rexglue-native-render] 2026-11-11 rn48g (from rexglue-native-mp): not in cod3mp after all. Until rn48d
        // the front sets filled on cod3mp's class page, so this path never reached the gun in play; now it does, and
        // the main light it keeps from cod3mp's light block is near zero (rouen's M1 at frame 2900: 0.011 0.011 0.010
        // where the game's c28 is 0.99 0.93 0.81): the receiver went near black, the gun box from game +2.0 to +7.0
        // (MP-NOTES.md, k-rouen). cod3mp keeps side184's rows and the scene's sun, as before rn48d.
#if defined(COD3_MP)
        constexpr bool kFrontLightFromDraw = false;
#else
        constexpr bool kFrontLightFromDraw = true;
#endif
        if (kFrontLightFromDraw && camera->front) {  // side116: the front scene as its own draw was lit
          FrontLight front;
          bool have = false;
          if (from_game) {  // fix A phase 1 (A2): from its own list's block, not the last one OnDraw kept for it
            have = takelight::Take(base, s.scene, object, surface, frame, own_light) &&
                   takelight::FrontFrom(own_light, front);
          } else {
            std::lock_guard<std::mutex> lock(g_front_mutex);
            const auto it = g_front_lights.find(object);
            if (it != g_front_lights.end()) {
              front = it->second;
              have = true;
            }
          }
          if (have) {
            Sun lit;
            lit.ok = true;
            std::memcpy(lit.ambient, front.ambient, sizeof lit.ambient);
            const float length = std::sqrt(front.way[0] * front.way[0] + front.way[1] * front.way[1] +
                                           front.way[2] * front.way[2]);
            for (int i = 0; i < 3; ++i) {  // no way set (the gun's): the main light reaches nothing, as N.0 = 0
              // the way points to the light (the shadow light's is the sun's place x 10^6); ngl_vk takes where
              // the light travels
              lit.direction[i] = length > 1e-4f ? -front.way[i] / length : 0.0f;
              lit.color[i] = length > 1e-4f ? front.color[i] : 0.0f;
            }
            if (!(length > 1e-4f)) lit.direction[2] = -1.0f;
            LightWith(d, lit);
            left_out["(of those, the front scene's light from its own draw)"]++;
            sun_source = "the front scene's own draw";  // rn42y
          }
        }
        // side106: what light a soldier gets. The game's light grid (0x824224F0, called by 0x82427920 for each
        // soldier) weights the sun by how much of it reaches where the soldier stands, so a soldier's set should be
        // darker under the trees; this shows whether the native side sees that.
        static std::atomic<int> skinned_shown{0};
        static std::atomic<int> front_shown{0};  // side109: the front scene's (the gun, the arms) too
        static std::atomic<int> rigid_shown{0};  // side167: the rigid ones too (Black Burn's tanks, Saint-Lo's props)
        // side124: the counter that let the line through counts it (a front skinned surface, the arms or
        // cod3mp's side-selection soldier, passed as skinned but counted as front, so it was logged every frame)
        const bool front_scene = camera->front;
        std::atomic<int>& shown = front_scene ? front_shown : skinned ? skinned_shown : rigid_shown;
        if (shown < (front_scene ? 16 : skinned ? 48 : 32)) {
          ++shown;
          const Sun& used = has_own ? own : (sun.ok ? sun : other_sun);
          REXLOG_INFO("cod3: ngl side: {} surface {:08X} of object {:08X} ({}, normal map {:08X}): {} light, ambient "
                      "{:.3f} {:.3f} {:.3f}, light color {:.3f} {:.3f} {:.3f} traveling {:.3f} {:.3f} {:.3f}, {} more",
                      front_scene ? (skinned ? "front skinned" : "front") : skinned ? "skinned" : "rigid", surface,
                      object, d.env_texture ? "shiny" : d.normal_map ? "bumped" : "plain", samplers.normal,
                      has_own ? "its own" : "the game's", used.ambient[0], used.ambient[1],
                      used.ambient[2], used.color[0], used.color[1], used.color[2], used.direction[0],
                      used.direction[1], used.direction[2], used.more);
        }
        // rn31: a uniform's sun as its pass binds it (ReadFabricPass): PROJCOLOR its color, and for the soldiers' own
        // (21168F53) the way from position_Light0 to the soldier, as that shader's normalize(c28 - position), taken at
        // the soldier's place (the light is some 2000 units off, so across a soldier it turns by about a degree)
        if (fabric_read && d.lit && fabric_pass_read.sun_bound) {
          const float* color = fabric_pass_read.sun_color;
          if (color[0] >= 0.0f && color[1] >= 0.0f && color[2] >= 0.0f && color[0] <= kSunColorMost &&
              color[1] <= kSunColorMost && color[2] <= kSunColorMost) {  // as StateSun (rn18: not the 0xCD fill)
            std::memcpy(d.light_color, color, sizeof d.light_color);
            left_out["(of those, the sun as their pass binds it)"]++;
            // rn42y; rn43a: whether its pass's values were those the game drew it with (DrawnValue)
            sun_source = from_game                       ? "its pass binding (its own list's, A2)"
                         : t_drawn.used && !t_drawn.late ? "its pass binding (as drawn)"
                         : t_drawn.used               ? "its pass binding (partly as drawn)"
                                                      : "its pass binding (read now)";
          }
          // rn32: the skin too (3949D29E's c33); rn36: and the detail-mapped metal (C90DF51F's c27, 8E7F713B's c31)
          if ((fabric_pass_read.third_person || fabric_pass_read.skin || detail_read || vehicle_read || helmet_read) &&
              fabric_pass_read.sun_placed &&
              Readable(object + 0x38)) {
            float way[3];
            for (int i = 0; i < 3; ++i) {
              way[i] = g::ReadF32(base, object + 0x30 + 4 * i) - fabric_pass_read.sun_place[i];
            }
            const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
            if (std::isfinite(length) && length > 1.0f) {
              for (int i = 0; i < 3; ++i) d.light_direction[i] = way[i] / length;
            }
          }
        }
      }
    }
    lap.To(7);  // [acct2-bro] 2026-11-13 rn76a: the fog and the checks
    if (s.after_fog && REXCVAR_GET(cod3_native_fog_like_game)) {
      left_out["(p47fog: of those, after the game's fog pass: not fogged)"]++;
    } else if (s.old_class == kOldGun) {
      // turretmg: cdGun's and cdGunSight's shaders have no fog (9563384AB67EE6F7; the note at kGunDraw)
      left_out["(turretmg: of those, cdGun's and cdGunSight's: not fogged, as their shaders)"]++;
    } else if (simple_exact && s.old_class == kOldSimple) {
      // oldclasses batch 10: cdSimple fogged by its own pixel shader's mix (ngl_vk.h simple_fog), not FogWith
      left_out["(oldclasses: of those, cdSimple's: fogged by its own shader's mix, its scene's fog registers)"]++;
    } else if (s.old_class == kOldUvAnim || s.old_class == kOldPropeller) {
      // oldclasses: their pixel shaders (0x82005998 and 0x820081F0, both 9563384AB67EE6F7: saturate(map x color)) use
      // no fog; the vertex shaders' fog output (o2) is read by nothing
      left_out["(oldclasses: of those, cdSimpleUVAnim's and cdPropeller's: not fogged, as their shaders)"]++;
    } else if (s.old_class == kOldPrelit || s.old_class == kOldBackground) {
      // oldclasses batch 2: their pixel shaders (0x8200AB18 and 0x82011CB0, the same microcode: saturate(map x
      // color)) read no fog; the vertex shaders' fog output (o2) is read by nothing
      left_out["(oldclasses: of those, cdSimplePrelit's and cdBackground's: not fogged, as their shaders)"]++;
    } else if (s.old_class == kOldWorldBlend) {
      // oldclasses batch 4: its pixel shaders read no fog; Direct3D's link drops the vertex shader's FOG output
      left_out["(oldclasses: of those, cdWorldBlend's: not fogged, as their shaders)"]++;
    } else if (s.old_class == kOldWheelMark) {
      // oldclasses batch 5: its pixel shader reads no fog, and its vertex shader exports none
      left_out["(oldclasses: of those, cdWheelMark's: not fogged, as its shaders)"]++;
    } else if (s.old_class == kOldFlag) {
      // oldclasses batch 12: its vertex shader exports o0 and o1 only, its pixel shader is t x o1
      left_out["(oldclasses: of those, cdFlag's: not fogged, as its shaders)"]++;
    } else {
      FogWith(base, s.scene, d);
    }
    if (d.fog[1] > d.fog[0]) left_out["(of those, fogged)"]++;
    if (t_drawn.used || t_drawn.late) {  // rn43a: its pass's values (cod3_debug_ngl_side_drawn_values)
      left_out[!t_drawn.late  ? "(rn43a: pass values as the game drew them)"
               : t_drawn.used ? "(rn43a: pass values partly as the game drew them)"
                              : "(rn43a: pass values read now: none kept as drawn)"]++;  // (no commas in these)
      if (t_drawn.by_place) left_out["(rn43c: pass values kept by place)"]++;
    }
    // a soldier's DXT5 color map keeps something else in its alpha (side24 drew them whole without the test)
    d.alpha = !skinned && FactsOfTexture(d.texture).cut_out ? NGL_VK_ALPHA_TEST : NGL_VK_ALPHA_OPAQUE;
    // rn40: the game blends the glass by its alpha (blend 07060706); rn40e: not the helmets (00010001)
    if (d.lens_cube && d.lens_opaque != 1) d.alpha = NGL_VK_ALPHA_BLEND;  // [acct2-bro] defect E: and the scopes'
#if defined(NGL_VK_LENS_TINTED)
    // [acct2-bro] 2026-11-22 SP lane, defect E: a scope's glass is blended unless its pass draws opaque
    // (RB_BLENDCONTROL0 ONE / ZERO, StloReadPassState); its sun is the draw's own, as its vertex shader's (unshadowed),
    // placed 2000 units from it toward the sun (as FC767C09's c29 is)
    if (d.lens_cube && d.lens_opaque == 2) {
      const StloPassState scope_state = StloReadPassState(base, pass_node);
      if (scope_state.blend_known && scope_state.blend == 0x00010001u) d.alpha = NGL_VK_ALPHA_OPAQUE;
#if defined(NGL_VK_BLEND_PREMULTIPLIED)
      // x320: the scopes' pass blends 07060701, its color ONE / INV_SRC_ALPHA: added as it is over what's behind
      // x (1 - alpha), not times its alpha (NGL_VK_BLEND_ALPHA's)
      if (scope_state.blend_known && (scope_state.blend & 0xFFFFu) == 0x0701u) d.blend = NGL_VK_BLEND_PREMULTIPLIED;
#endif
      const float* way = d.light_direction;
      const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
      for (int i = 0; i < 3; ++i) {
        d.lens_sun_place[i] = length > 1e-4f ? d.world[12 + i] - 2000.0f * way[i] / length : d.world[12 + i];
        d.lens_sun_color[i] = length > 1e-4f ? d.light_color[i] : 0.0f;
      }
      if (REXCVAR_GET(cod3_debug_ngl_side)) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("cod3: ngl side: defect E scope lens (object {:08X}): blend {} {:08X} -> {}, sun {:.3f} {:.3f} "
                      "{:.3f} from {:.3f} {:.3f} {:.3f}", object, scope_state.blend_known ? "read" : "unread",
                      scope_state.blend,
                      d.alpha != NGL_VK_ALPHA_BLEND ? "opaque" : d.blend ? "blended, premultiplied" : "blended",
                      d.lens_sun_color[0],
                      d.lens_sun_color[1], d.lens_sun_color[2], way[0], way[1], way[2]);
        }
      }
    }
#endif
#if defined(NGL_VK_COD3_WATER)
    if (d.cod3_water) d.alpha = NGL_VK_ALPHA_BLEND;  // [acct2-bro] 2026-11-13 rn86a: the water too (07060706)
#endif
    left_out[d.texture ? (d.lightmap ? "(drawn with color map and lightmap)" : "(drawn with a color map)")
                       : "(drawn untextured)"]++;
    if (d.alpha == NGL_VK_ALPHA_TEST) left_out["(of those, alpha-tested)"]++;
    if (skinned) left_out["(of those, skinned)"]++;
    static std::atomic<int> untextured_shown{0};
    if (!d.texture && untextured_shown < 6) {
      ++untextured_shown;
      const TextureList textures(base, material);
      const uint32_t list = textures.Address();
      REXLOG_INFO("cod3: ngl side: untextured surface {:08X}: material {:08X} ({}), samplers {:08X}: {} / {}",
                  surface, material, Words(base, material, 8), list,
                  Readable(list) ? Words(base, list, 8) : std::string("-"),
                  Readable(list) ? Words(base, list + 0x20, 8) : std::string("-"));
      // side49: a soldier's uniform (material AD584300) names a Diffuse_Texture sampler whose texture (AB4920E8) isn't
      // an NGL texture, so it was drawn in its tint: what it points at, and one pointer deeper.
      for (const TextureSlot& slot : textures) {
        const uint32_t texture = slot.texture;
        if (slot.holds_texture || !Readable(texture)) continue;
        REXLOG_INFO("cod3: ngl side: untextured surface {:08X} sampler {} <{}>: {:08X}: {} / {}", surface, slot.number,
                    SamplerParameter(base, slot.parameter).TextureName(), texture, Words(base, texture, 8),
                    Words(base, texture + 0x20, 8));
        for (uint32_t at = 0; at < 0x40; at += 4) {
          const uint32_t inner = g::ReadU32(base, texture + at);
          if (!Pointer(inner) || !Readable(inner) || inner == texture) continue;
          REXLOG_INFO("cod3: ngl side: untextured surface {:08X} sampler {} +{:02X} -> {:08X}{}: {}", surface,
                      slot.number, at,
                      inner, IsTexture(base, inner) ? " (an NGL texture)" : "", Words(base, inner, 8));
        }
      }
    }
    bool sane = true;
    for (uint32_t k = 0; k < 16; ++k) {
      d.world[k] = g::ReadF32(base, object + 4 * k);
      sane = sane && std::isfinite(d.world[k]);
    }
    if (!sane) {
      left_out["its world matrix isn't sane"]++;
      continue;
    }
    d.world[3] = d.world[7] = d.world[11] = 0.0f;
    d.world[15] = 1.0f;
    lap.To(8);  // [acct2-bro] 2026-11-13 rn76a: the game's model light
    const char* light_source = "the light set's (not asked)";  // rn42t: for LogLiveLight (debug only)
    uint64_t light_kept = 0;
    bool game_lit_draw = false;  // fix A phase 1: its light made here from its own list (DrawNotes::NoteGameLit)
    float block_sun[3] = {-1.0f, -1.0f, -1.0f};  // rn42y: the light block's main light taken, -1 for none (debug)
    {  // side184: the light the game handed this model's own draws (cod3_debug_ngl_side_model_irradiance)
      const int irradiance = REXCVAR_GET(cod3_debug_ngl_side_model_irradiance);
      bool by_place = false, own_none = false;  // rn40j
      const bool wants_game_light = d.shading == NGL_VK_SHADE_LIGHT && d.lit && irradiance != 0 &&
                                    (irradiance == 1 || d.normal_map || d.env_texture);
      GameModelLight taken;  // rn42w
      // [rexglue-native thread2] 2026-12-01 fix A phase 1: with cod3_ngl_model_light "game", made now from this list
      // for this object in this view (takelight::Take), replacing the lookup of a light kept from the render job
      // (GameLightFor: band-aids #1-#10). The tracer tells the two by light_source.
      bool game_light = false;
      if (wants_game_light && from_game) {
        game_light = takelight::Take(base, s.scene, object, surface, frame, own_light) &&
                     ApplyModelLight(own_light.light, d);
        if (game_light) {
          taken = own_light.light;
          light_kept = frame;
          game_lit_draw = true;
        }
        light_source = game_light ? "its own list's (fix A)" : "the light set's (fix A: unported)";
      } else if (wants_game_light) {
        game_light = GameLightFor(base, object, frame, d, &by_place, &own_none, &light_kept, &taken);
        light_source = game_light ? (by_place ? (own_none ? "by place (none of its own)" : "by place (its own too old)")
                                              : "its own")
                                  : (own_none ? "the light set's (none kept)" : "the light set's (its own too old)");
      }
      if (game_light && taken.main) std::memcpy(block_sun, taken.main_color, sizeof block_sun);  // rn42y
      // [rexglue-native thread2] 2026-12-01 tr8 dual (debug, off): the other path's light for the same draw at the
      // same take, counted where it differs; nothing drawn changes (a scratch copy takes GameLightFor's writes)
      if (wants_game_light && tr8::dual::On()) {
        GameModelLight other_light;
        bool other_ok = false;
        if (from_game) {
          ngl_vk_mesh_draw scratch = d;
          bool other_by_place = false, other_none = false;
          other_ok = GameLightFor(base, object, frame, scratch, &other_by_place, &other_none, nullptr, &other_light);
        } else {
          takelight::OwnLight dual_own;
          other_ok = takelight::Take(base, s.scene, object, surface, frame, dual_own);
          if (other_ok) other_light = dual_own.light;
        }
        const uint32_t model = Readable(object + 0x84) ? g::ReadU32(base, object + 0x80) : 0;
        tr8::dual::Note(frame,
                        tr8::ViewOf(camera->scissor_x, camera->scissor_y, camera->scissor_width,
                                    camera->scissor_height),
                        model, surface, &d.world[12], d.corners != 0, from_game, game_light ? &taken : nullptr,
                        other_ok ? &other_light : nullptr);
      }
      if (tr8::n1::On()) tr8::n1::NoteDraw(base, s.node, d, frame);  // tr8 n1 (debug, off)
      // [rexglue-native] 2026-11-10 rn42w: the sun the game handed the model (cod3_debug_ngl_side_model_sun). Without
      // it a lit model's sun was its node's state sun, else g_sun (the last node's: rn42u, Saint-Lo's mesh 3 at 8224
      // 9926 took 0.960, 1.148, 0.960, 1.148 on frames in a row) or its light set's (The Mace's group at -900 -5200
      // went 0.773 to 0.373 within a burst): lit, dark, lit (owner 10:29). The game's own sun for the draw is its
      // light block's main light (0x82142360 fills it for each object; COD_SHADOW_PROJCOLOR = block +0x00, rn22), kept
      // with the rows. Not for the front scene (its own FrontLight).
      // rn42z: the draws whose pass binds their sun (fabric_read: the uniforms, skin, helmets, metal, vehicles) too,
      // with cod3_debug_ngl_side_model_sun_pass: the color only (their way stays the pass's position_Light0 when it
      // binds one). rn42z's The Mace: their pass-bound sun read 0.905 for most draws and 0.773, 0.764 or 0.373 for some
      // on some frames (the tank's group went 0.773, 0.773, 0.773, 0.905, 0.905, 0.905), while their light block's
      // main light was 0.905 on every frame (one object 0.875 against its pass's steady 0.905): the value block is
      // read after the game has written it again for other passes. A check only (off by default): at St-Bert the
      // block's main light of soldiers in shade is 0.509 to 0, where their shaders take the scene's 0.614.
      const bool pass_sun = fabric_read;
      // rn43i: a model part on its first frame has no pass values kept as drawn yet (the native side builds a frame
      // before the game has drawn it: rn43h's The Mace, mesh 370 at 1803, read 0.773 from its state's block as another
      // object left it, then 0.905 as drawn from 1804 on, while the light block found for it by place, its soldier's
      // other part's, said 0.905 on all of them). So when none of its pass's values came as drawn, the sun is its
      // light block's main light for that frame (cod3_debug_ngl_side_late_sun_block). Not exact where a pass's sun
      // differs from the block's (about 1 in 20 of rn43f's as-drawn lines), but right more often than a late read.
      // fix A phase A2: with "game" no pass value comes late (takepass), so #12 never applies
      const bool late_sun = !from_game && pass_sun && fabric_pass_read.sun_bound && t_drawn.late &&
                            !t_drawn.used && REXCVAR_GET(cod3_debug_ngl_side_late_sun_block);
      if (game_light && taken.main && !camera->front && REXCVAR_GET(cod3_debug_ngl_side_model_sun) &&
          (!pass_sun || late_sun || REXCVAR_GET(cod3_debug_ngl_side_model_sun_pass))) {
        const float length = std::sqrt(taken.main_way[0] * taken.main_way[0] + taken.main_way[1] * taken.main_way[1] +
                                       taken.main_way[2] * taken.main_way[2]);
        const bool keep_way = pass_sun && fabric_pass_read.sun_placed;
        for (int i = 0; i < 3; ++i) {
          d.light_color[i] = taken.main_color[i];
          // the way points to the light; ngl_vk takes its travel
          if (!keep_way) d.light_direction[i] = -taken.main_way[i] / length;
        }
        left_out[late_sun   ? "(of those: rn43i: the light block's sun for a pass read late)"
                 : pass_sun ? "(of those, rn42z: the sun the game handed them in place of their pass's)"
                            : "(of those, rn42w: the sun the game handed them, its light block's main light)"]++;
        sun_source = late_sun   ? "its light block's main light (its pass's values came late)"
                     : pass_sun ? "its light block's main light (its pass binds one)"
                                : "its light block's main light";  // rn42y
      }
      if (wants_game_light && !game_light) {  // rn40j: why not (the light set's light is used)
        left_out[from_game  ? "(lit models without the game's light: fix A, unported or not numbers)"
                 : own_none ? "(lit models without the game's light: none kept for its object)"
                            : "(lit models without the game's light: its object's too old)"]++;
        // [rexglue-native] 2026-11-10 rn40z: which models those are (rn40y's census: about 40 a frame, drawn with the
        // light set's sun), once for each color map from kWatchFrom, up to 24 lines (debug only). rn40z3: and where
        // the model's origin falls in the picture (as rn35's: 0 to 1 across and down, -1 behind the eye), counted
        // each frame: whether the game left them out of its own view (culled) or drew them without our keeping it
        float across = -1.0f, down = -1.0f;
        if (REXCVAR_GET(cod3_debug_ngl_side)) {
          const float* vp = camera->view_projection;
          float clip[4] = {};
          for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 3; ++row) clip[column] += d.world[12 + row] * vp[4 * row + column];
            clip[column] += vp[12 + column];
          }
          across = clip[3] > 0.0f ? 0.5f + 0.5f * clip[0] / clip[3] : -1.0f;
          down = clip[3] > 0.0f ? 0.5f - 0.5f * clip[1] / clip[3] : -1.0f;
          const bool inside = across >= 0.0f && across <= 1.0f && down >= 0.0f && down <= 1.0f;
          left_out[inside ? "(lit models without the game's light: rn40z3 their origin in the picture)"
                          : "(lit models without the game's light: rn40z3 their origin outside it)"]++;
        }
        if (REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom) {
          static std::mutex mutex;
          static std::vector<uint32_t> seen;
          bool fresh = false;
          {
            std::lock_guard<std::mutex> lock(mutex);
            if (seen.size() < 24 && std::find(seen.begin(), seen.end(), samplers.color) == seen.end()) {
              seen.push_back(samplers.color);
              fresh = true;
            }
          }
          if (fresh) {
            const std::string name = GameTexture(base, samplers.color).Name("-");
            REXLOG_INFO("cod3: ngl side: rn40z lit model without the game's light ({}): color map {}, object {:08X} "
                        "at {:.0f} {:.0f} {:.0f} (in the picture at {:.3f} {:.3f}, frame {}), material {:08X}, {}, {}, "
                        "normal map {}, samplers: {}",
                        own_none ? "none kept for its object" : "its object's too old", name, object, d.world[12],
                        d.world[13], d.world[14], across, down, frame, material, skinned ? "skinned" : "rigid",
                        camera->front ? "front scene" : "world", d.normal_map, SamplerNames(base, material));
            // rn40z2: and its pass's binding: whether the game's shader for it reads the light block (slot 4) at all
            LogPassBinding(base, pass_node, ("rn40z " + name).c_str());
          }
        }
      }
      if (game_light) {
        left_out["(of those, lit by the light the game handed them)"]++;
        if (by_place) {
          left_out[own_none ? "(of those, the light kept for a model where it stands: none kept for its object)"
                            : "(of those, the light kept for a model where it stands: its object's too old)"]++;
        }
        if (d.point_light_count) left_out["(of those, with its nearest point light)"]++;
        // [rexglue-native] 2026-11-09 rn25b: what the native fabric draws are lit by, from frame 2900, new values only
        // (rn25: many soldiers' GPU LIGHT_COLOR1 is 8-12, a fire; the native soldier at 3000 is far darker).
        // rn25c: with the kept rows as the game handed them (the world's xx yy zz, red, as the GPU's c18-c20) and how
        // many lit draws so far came in passes that didn't refill the block
        // rn27: one line per diffuse texture (where the GPU reads it, as the GPU side's fabric lines print tf5) and
        // per 300 frames, with the look set and frame it came from, to pair each soldier with the GPU's draw of it
        if (d.fabric_mask && REXCVAR_GET(cod3_debug_ngl_side) && frame >= 2900) {
          static std::vector<int64_t> seen;
          uint32_t diffuse_at = 0;
          {
            uint32_t fetch[6];
            if (samplers.color && ReadFetch(base, g::ReadU32(base, samplers.color + kTextureDirect3D), fetch)) {
              diffuse_at = fetch[1] & ~0xFFFu;
            }
          }
          KeepFabricDiffuse(TexturePage(diffuse_at));  // rn28
          const int64_t signature = int64_t{diffuse_at} * 1000003 + static_cast<int64_t>(frame / 300);
          if (seen.size() < 32 && std::find(seen.begin(), seen.end(), signature) == seen.end()) {
            seen.push_back(signature);
            float kept[3] = {};
            {
              std::lock_guard<std::mutex> lock(g_model_light_mutex);
              const auto it = g_model_lights.find(object);
              if (it != g_model_lights.end()) {
                for (int r = 0; r < 3; ++r) kept[r] = it->second.rows[r][0];
              }
            }
            REXLOG_INFO("cod3: ngl side: rn27 native fabric draw of {:08X} (frame {}): diffuse {:08X} (look set {:08X}, "
                        "frame {} {}); world at {:.1f} {:.1f} {:.1f}; "
                        "{} point light(s): at {:.1f} {:.1f} {:.1f}, 1 / range {:.6f}, color {:.3f} {:.3f} {:.3f}; row "
                        "xx red {:.4f} (the world's xx yy zz red {:.4f} {:.4f} {:.4f}); the sun {:.3f} {:.3f} {:.3f} "
                        "traveling {:.3f} {:.3f} {:.3f} ({}); {} lit draws so far in passes that didn't refill the "
                        "light block",
                        object, frame, diffuse_at, samplers.looks, look_frame.value,
                        look_frame.own ? "its own" : "the scene's", d.world[12], d.world[13], d.world[14],
                        d.point_light_count,
                        d.point_light[0][0], d.point_light[0][1], d.point_light[0][2], d.point_light[0][3],
                        d.point_light[0][4], d.point_light[0][5], d.point_light[0][6], d.irradiance[0][0], kept[0],
                        kept[1], kept[2], d.light_color[0], d.light_color[1], d.light_color[2],
                        d.light_direction[0], d.light_direction[1], d.light_direction[2],
                        fabric_read && fabric_pass_read.sun_bound ? "rn31: as its pass binds it" : "not bound",
                        g_light_block_stale_draws.load(std::memory_order_relaxed));
          }
        }
      }
    }
    lap.To(9);  // [acct2-bro] 2026-11-13 rn76a: decals, split screen, probes and skinning
    std::memcpy(d.view_projection, camera->view_projection, sizeof d.view_projection);
    // [rexglue-native-render] 2026-11-11 rn48e (from rexglue-native-mp): cdDecal (campaign 0x820DCDF8, cod3mp
    // 0x820EEE90) as the game draws it: its own texture (material +0x10), blended by its alpha over the wall it lies on
    // (Xenos SRCALPHA / INVSRCALPHA, depth test 4, no depth writes), and pulled toward the eye: the game lowers clip
    // z's constant (the third row's w of the object's +0x40 rows) by material +0x14 x 10000 / its depth, the depth
    // being 0x820D4810's: the surface's sphere center (the surface's first float4, 16-aligned; its w the radius)
    // through the object's matrix and the scene's view (scene +0x170), its z, plus the radius, at least 3. Lowering
    // the view-projection's [3][2] is the same, the world's last column being (0 0 0 1). Not known: whether the game
    // lights a decal (its own vertex and pixel shaders); here it is lit as a cdSimple is.
    if (s.old_class == kOldDecal) {
      const uint32_t own = g::ReadU32(base, material + kDecalTexture);
      if (IsTexture(base, own)) d.texture = TextureFor(base, own);
      d.alpha = NGL_VK_ALPHA_BLEND;
      d.blend = NGL_VK_BLEND_ALPHA;
      const uint32_t sphere = surface & ~0xFu;
      const uint32_t view = s.scene + kSceneView;
      float center[3] = {};
      for (int c = 0; c < 3; ++c) {
        center[c] = d.world[12 + c];
        for (int r = 0; r < 3; ++r) center[c] += g::ReadF32(base, sphere + 4 * r) * d.world[4 * r + c];
      }
      float depth = g::ReadF32(base, view + 4 * 14);
      for (int r = 0; r < 3; ++r) depth += center[r] * g::ReadF32(base, view + 4 * (4 * r + 2));
      depth += g::ReadF32(base, sphere + 0x0C);
      const float pull = g::ReadF32(base, material + kDecalPull);
      if (std::isfinite(pull) && std::isfinite(depth)) {
        // [rexglue-native thread2] 2026-11-24 rz: reversed (cod3_native_reversed_depth), toward the eye is up, and the
        // world's depth is WorldShare() of the range: the same pull in the game's depth
        if (ReversedDepth()) {
          d.view_projection[14] += WorldShare() * (pull / std::max(depth, 3.0f) * 10000.0f);
        } else {
          d.view_projection[14] -= pull / std::max(depth, 3.0f) * 10000.0f;
        }
      }
      left_out["(of those, cdDecal's: blended over their wall and pulled toward the eye)"]++;
    }
    // [rexglue-native thread2 helper impactmark] 2026-12-07: the impact marks (cdDynamicDecal) as its Render
    // 0x820D6928 draws them (cod3mp 0x820E8A08): its texture at material +0x10 (0x8213EB90, stage 0); material +0x18
    // not 0 (0x82416D08 sets 1 in every bucket it makes, the material being the bucket's +0x40): blended by alpha, the
    // state word 0x6_07C00000 through 0x82153538 (source 6 SRC_ALPHA, destination 7 INV_SRC_ALPHA); +0x18 0 (never
    // made) would be drawn unblended and is left out, counted; alpha test GREATER 0 (0x822E7208 4, 0x822E71A0 0: a
    // texel of alpha 0, which blended adds nothing, isn't drawn); depth writes off (0x822E7398 0), red, green and blue
    // only (0x822E7928 7), DEPTHBIAS and SLOPESCALEDEPTHBIAS -0.0 (0x822E7830 / 0x822E7768 with 0x8207C664: polygon
    // offset off), culling off (0x822E6CD8 0): NGL_VK_BLEND_MARK, that state. No pull toward the eye: the game has none
    // here, and the marks lie on their wall as the submit makes them (0x82423368: P +- R +- U, no normal push; the fill
    // 0x82422DA8 copies the bullet's hit point as P). Drawn where the game draws them: after the scene's opaque list,
    // before its decal and blended lists (TakeScene moves the late list's marks there). The light: 0x82422DA8 bakes
    // the world's light at the mark (0x82422030: the ambient plus three lights against the wall's normal, clamped)
    // times the 0.5 grey Bullet_Fire_Extended hands it into the corners' color when the mark is made; the vertex shader (7C1946144F8BCC18) adds the four
    // nearby point lights of this frame (a muzzle flash), which ImpactMarkMesh sums into the corners the same way, and
    // the pixel shader (721A4B5D85B3DA91) is the texture times that color once, then the fog: so
    // NGL_VK_SHADE_VERTEX_COLOR with light_once (not doubled) and the color in floats (float_color), fogged. The fade
    // is the corners' alpha, the game's own (0x82416BB8 ages each mark by the frame's time in seconds; 0x82423368
    // multiplies the fade in), so nothing here is timed or counted in frames. Each view's scene holds its own node
    // (the submit runs in each view's scene build, culled against that view), so split screen is per player as the
    // game's. Nothing is written to guest memory.
    if (s.old_class == kOldImpact) {
      const int impact_mode = REXCVAR_GET(cod3_debug_ngl_side_impact_marks);
      const uint32_t own = g::ReadU32(base, material + kDecalTexture);
      if (IsTexture(base, own)) d.texture = TextureFor(base, own);
      d.lightmap = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_VERTEX_COLOR;
      d.light_once = 1;  // the pixel shader's texture x color, once (mode 2 leaves out the point lights instead)
      if (impact_mode == 3) {  // a check: where they land
        d.texture = 0;
        d.tint = 0xFF00FFu;
        d.shading = NGL_VK_SHADE_UNLIT;
      }
      const bool blended = Readable(material + 0x18) && *g::At(base, material + 0x18) != 0;  // g::At: Windows-safe
      if (!blended) {  // never made (see above): not drawn as something it isn't
        left_out["(impact marks) an unblended mark material (material +0x18 0)"]++;
        ImpactMarkLog::Shared().LeftOut("an unblended mark material");
        prim_note.Drop("impactmark: an unblended mark material");
        continue;
      }
      d.alpha = NGL_VK_ALPHA_BLEND;
      d.blend = impact_mode == 1 ? NGL_VK_BLEND_ALPHA : NGL_VK_BLEND_MARK;  // 1: plainly blended (a check)
      d.float_color = 1;  // the corners' red, green and blue as the vertex shader's floats (ImpactMarkMesh)
      ImpactMarkLog::Shared().Drawn(impact_indices / 6);
      left_out["(of those, impactmark: impact marks drawn from this frame's corners)"]++;
    }
    if (camera->split) {  // [rexglue-native] 2026-11-09: kept in its player's part of the screen
      d.scissor_x = camera->scissor_x;
      d.scissor_y = camera->scissor_y;
      d.scissor_width = camera->scissor_width;
      d.scissor_height = camera->scissor_height;
    }
    LogModelReach(base, object, surface, samplers.color, d, skinned, camera->front, frame);  // rn44n (debug)
    if (REXCVAR_GET(cod3_debug_corona_trace) && !camera->front) {  // [rexglue-native thread2] (debug)
      LogVehicleSphere(base, surface, samplers.color, d, skinned, frame);
    }
    if (!g_quiet && draws.size() - first < 2) Probe(base, frame, surface, d);  // not in live mode (every frame)
    // [rexglue-native] 2026-11-09 rn6: and each split view's first surface, to see where its corners land
    if (!g_quiet && camera->split && !camera->probed) {
      camera->probed = true;
      REXLOG_INFO("cod3: ngl side: frame {}: split view {:08X}'s first surface, draw {} of the frame:", frame, s.scene,
                  draws.size());
      Probe(base, frame, surface, d);
    }
    {  // side90: the object's second matrix (+0x40) beside world x the scene's view-projection, to see whether the
       // gun (drawn wider than the game's) has its own projection there
      static std::atomic<int> front_matrices{0}, world_matrices{0};
      std::atomic<int>& shown = camera->front ? front_matrices : world_matrices;
      if (shown < 2) {
        ++shown;
        std::string own, product;
        char item[24];
        for (int r = 0; r < 4; ++r) {
          for (int c = 0; c < 4; ++c) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += d.world[4 * r + k] * d.view_projection[4 * k + c];
            std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, object + 0x40 + 4 * (4 * r + c)));
            own += item;
            std::snprintf(item, sizeof item, " %.4g", sum);
            product += item;
          }
          own += r < 3 ? " |" : "";
          product += r < 3 ? " |" : "";
        }
        REXLOG_INFO("cod3: ngl side: {} object {:08X}: +40:{}; world x view-projection:{}",
                    camera->front ? "front" : "world", object, own, product);
      }
    }
    // rn40o: (rn40p: only the watched ones from frame 2900, rn40o's lines went to the ulans' small cube-lit part)
    t_skin_watch = d.lens_cube && d.lens_opaque == 1 && REXCVAR_GET(cod3_debug_ngl_side) && frame >= 2900 &&
                   WatchedTextureName(base, samplers.color);
    // [acct2-bro] 2026-11-13 rn78c: with the geometry read above; a rigid solid's corners aren't posed (SkinnedCorners
    // returned 0 for it), so it is asked only for a skinned one, or a watched helmet (its rn40o line says why not)
    if (kSkin && (skinned || t_skin_watch)) {
      d.corners = SkinnedCorners(base, surface, object, frame, geo);
    } else if (kSkin) {
      t_skin_made = {};  // as SkinnedCorners left it for a rigid solid
    }
    if (kSkin && skinned && !g_quiet) {  // rn42a (debug only)
      LogNearSkinned(base, object, surface, samplers.color, d, camera->view_projection, frame);
    }
    if (t_skin_watch) {  // rn40o: and what the draw ends with (its mesh, its corners, where it is)
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
        REXLOG_INFO("cod3: ngl side: rn40o helmet draw of object {:08X} (frame {}): mesh {}, corners {}, skinned {}, "
                    "world at {:.1f} {:.1f} {:.1f}",
                    object, frame, d.mesh, d.corners, skinned ? 1 : 0, d.world[12], d.world[13], d.world[14]);
      }
    }
    t_skin_watch = false;
    if (skinned) ProbeFrontSkinned(base, surface, object, d, camera->front);  // side93/95: the arms
    if (skinned && camera->front && REXCVAR_GET(cod3_debug_ngl_side_arms) > 0) {  // side96-97: the arms
      const int how = REXCVAR_GET(cod3_debug_ngl_side_arms);
      if (how != 2) {
        d.texture = d.lightmap = d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
        d.fabric_mask = d.normal_swatch = 0;  // [rexglue-native] rn24
        d.noise_swatch = d.metal_cube = d.metal_scratch = d.detail_map = 0;  // rn32, rn34, rn36
        d.vehicle_bumped = 0;                                                // rn39
      }
      if (how != 3) d.shading = NGL_VK_SHADE_UNLIT;
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 2) {
        REXLOG_INFO("cod3: ngl side: arms surface {:08X} drawn for the check ({}): texture {}, shading {}, alpha {}, "
                    "lit {}", surface, how, d.texture, d.shading, d.alpha, d.lit);
      }
    }
    // [acct2-bro] 2026-11-12 rn57f (with the flicker log on): a generic node that carries another technique
    // than its material names: the node maker's second choice, "NoShadows_N" beside "standard_N", for an object
    // flagged 0x100 (gs1: 28 to 182 of a frame's draws, Saint-Lo's ground and the Sherman's wheels): counted, and
    // said once for each material
    if (flicker_log && !s.old_class) {
      const uint32_t own_technique = MaterialTechnique(base, pass_node);
      if (own_technique != 0 && own_technique != g::ReadU32(base, s.node + 0x1C)) {
        left_out[kOtherTechnique]++;
        LogOtherTechnique(base, pass_node, object, material, samplers.color, frame);
      }
    }
    // [acct2-bro] 2026-11-12 rn57k: an old class's node (cdSimple's, cdWorld's, cdDecal's) has no state (+0x18) or
    // technique (+0x1C) of its own, and what is read there is not its own either: for Saint-Lo's far oak a
    // standard_10 on the frames built in one of the game's two frame memories (its objects at A970.... then, at
    // A8B0.... on the others), so it was drawn as a lantern's flame on those. Such a node is asked for no
    // technique (Solid::NodeWithPass): not for an unlit effect, nor for the shadow rows or the foliage values its pass
    // would bind.
    lap.To(10);  // [acct2-bro] 2026-11-13 rn76a: the unlit effects, the shadow and the foliage
    const bool no_technique = pass_node == 0;
    if (no_technique) left_out["(rn57k: old-class nodes asked for no technique)"]++;
    // [rexglue-native] 2026-11-10 rn41q: the game's unlit effects (cod3_debug_ngl_side_unlit_effects; rn41i-p, The
    // Mace's lanterns). The glass's effect standard_7_1 draws both its passes with 5DD7AA099EE15C4F: the color map x
    // the corners' colors, its alpha the map's, no light, no fog, blended by that alpha (07060706), no depth written,
    // CullMode CW then CCW (one draw of both sides here). The flames' standard_10 draws one pass of 1DF1E9465C1429B4:
    // the same from the map's 8-frame strip at 24 frames a second (its literals c255 = (24, 0.5, 0.125)): frame
    // floor(c16.x x 24 + 0.5) mod 8, c16 bound to the value block's +0x310, the scene's time (+0x420, the same value
    // in rn41l/p); CullMode None. Both ride in the tint (ngl_vk.h NGL_VK_TINT_*).
    if (REXCVAR_GET(cod3_debug_ngl_side_unlit_effects) && d.texture && !d.lightmap && !d.normal_map &&
        !d.env_texture && !d.lens_cube && !d.metal_cube && !d.fabric_mask && !d.blend_texture) {
      // [clock-effects-audit] 2026-12-22: by the material's own shader: in split screen, and far away with one player,
      // the game draws the lanterns with "NoShadows_7_1" and "NoShadows_10", which were lit as plain solid surfaces
      const std::string effect = no_technique ? std::string() : look.Effect();  // rn57k
      // rn57j (cod3_debug_ngl_side_unlit_blended_only; see the setting): and only a technique of the blended
      // list, its flags' bit 0: the props' and guns' effect has a standard_10 of its own, flags 0
      const uint32_t technique_at = no_technique ? 0 : g::ReadU32(base, s.node + 0x1C);
      const bool blended_technique =
          !blended_only ||
          (Pointer(technique_at) && Readable(technique_at) && (DataU32(base, technique_at) & 1) != 0);
      const bool glass = blended_technique && effect == "standard_7_1";
      const bool flames = blended_technique && effect == "standard_10";
      if (glass || flames) {
        constexpr float kStripRate = 24.0f;  // 1DF1E9465C1429B4's c255.x
        constexpr uint32_t kStripFrames = 8;  // 1 / its c255.z
        d.shading = NGL_VK_SHADE_UNLIT;
        d.lit = 0;
        d.alpha = NGL_VK_ALPHA_BLEND;
        d.blend = NGL_VK_BLEND_ALPHA;
        uint32_t tint = NGL_VK_TINT_EFFECT | NGL_VK_TINT_MAP_ALPHA;
        if (flames) {
          float time[4] = {};
          const PassBinding binding = ReadPassBinding(base, pass_node);
          if (!ReadBound(base, binding, 16, time, 1)) {  // its c16, else the scene's time (the same in rn41l/p)
            // [thread2 clockalign] 2026-12-07 (FPS-PATTERNS S7): the scene's own time at take time (SceneWindTime,
            // +0x41C), as the grass's since f1-wind W1, not the render job's last +0x420 (1-2 frames old, 0 on a new
            // scene object). The draw's scene when it has one, else NGL's current, as before.
            const uint32_t scene = Pointer(s.scene) ? s.scene : g::ReadU32(base, kCurrentScene);
            time[0] = Pointer(scene) ? SceneWindTime(base, scene) : 0.0f;
          }
          const double count = std::floor(double{time[0]} * kStripRate + 0.5);
          const uint32_t shown =
              std::isfinite(count) && count >= 0.0 ? static_cast<uint32_t>(std::fmod(count, kStripFrames)) : 0u;
          tint |= kStripFrames | shown << 4;
        }
        d.tint = tint;
        left_out[glass ? "(of those, unlit effects: the lanterns' glass, standard_7_1)"
                       : "(of those, unlit effects: the lanterns' flames, standard_10)"]++;
      }
    }
    // [acct2-bro] 2026-11-12 rn57g: what was, and what was not, taken for a flame or glass (debug only)
    if (flicker_log && !s.old_class) {
      LogUnlitEffect(base, pass_node, object, material, samplers.color, d, frame,
                     static_cast<uint32_t>(look_frame.value));  // rn57h: and its texture frame
    }
    // rn46g: the game's foliage shader (cod3_debug_ngl_side_foliage_light; see the setting)
    // rn46q: this object's shadow rows as the game drew it, for ShadowFor (cod3_debug_ngl_side_shadow_game)
    if (REXCVAR_GET(cod3_debug_ngl_side_shadow_game) && d.lit && d.shading == NGL_VK_SHADE_LIGHT &&
        !camera->front) {
      float shadow_rows[4][4] = {};
      const int rows_kind = no_technique ? kShadowRowsNone : ShadowRowsOf(base, pass_node, shadow_rows);  // rn57k
      if (rows_kind == kShadowRowsScene) {
        KeepShadowRows(frame, shadow_rows);
      } else if (rows_kind == kShadowRowsOwn) {
        // rn46z: a soldier: it reads a map of its own in the game; here the scene's map stands in for it (it
        // stays shadowed, as before the trial)
        float place[3] = {};
        const bool placed = t_drawn.object && ObjectPlace(base, t_drawn.object, place);
        KeepOwnRows(frame, shadow_rows, placed ? place : nullptr);
      } else {
        d.sun_shadowed = kNoShadowRows;  // rn46r: until ShadowFor
        if (t_game_shadow.frame == frame) ++t_game_shadow.unread;
        if (REXCVAR_GET(cod3_debug_ngl_side_pass_probe) && frame >= 3000) {  // rn46t
          LogPassWithoutRows(base, pass_node, samplers.color, skinned, frame);
        }
      }
    }
    // [acct2-bro] 2026-11-13 rn63c: foliage_named is rn46g's test (the color map's own name); with
    // cod3_debug_ngl_side_foliage_by_pass the pass alone decides (FoliageDiffuse), whatever the map is called
    const bool foliage_kind =
        REXCVAR_GET(cod3_debug_ngl_side_foliage_light) && d.texture && d.lit && d.shading == NGL_VK_SHADE_LIGHT &&
        !skinned && !d.lightmap && !d.normal_map && !d.env_texture && !d.lens_cube && !d.metal_cube &&
        !d.fabric_mask && !d.blend_texture;
    const bool foliage_named = foliage_kind && FoliageMap(base, samplers.color);
    const bool foliage_map =
        foliage_named || (foliage_kind && REXCVAR_GET(cod3_debug_ngl_side_foliage_by_pass));
    // The vertex shader's c28: 0.39 at every foliage draw of the Forest and St-Bert, 0.3 at Saint-Lo's (rn46f);
    // rn46i: read as the object's pass binds it. rn46j: a foliage map under another shader's pass (St-Bert's
    // "hedgerows_di") is left as it was, lit as a plain object (counted).
    float diffuse[3] = {0.39f, 0.39f, 0.39f};
    FoliageSun pass_sun;  // [acct2-bro] 2026-11-13 rn63d
    const bool foliage = foliage_map && !no_technique && FoliageDiffuse(base, pass_node, diffuse, &pass_sun);  // rn57k
    if (foliage_named && REXCVAR_GET(cod3_debug_ngl_side_foliage_probe)) {
      LogFoliageMaterial(base, pass_node, object, material);
    }
    if (foliage_named && !foliage) {
      left_out["(of those, a foliage map under another shader's pass: lit as a plain object)"]++;
    }
    if (foliage && !foliage_named) {  // rn63c
      left_out["(of those, rn63c foliage by its pass: its map isn't named foliage_masked$)"]++;
    }
    // [thread2 f1-wind] W2: the game's sway for this draw (its pass's c19, c20), when its shader is the wind build
    if (foliage && REXCVAR_GET(cod3_native_foliage_wind)) {
      const bool swayed = FoliageWind(base, pass_node, s.scene, d.wind);
      if (swayed && REXCVAR_GET(cod3_debug_sway_continuity)) SwayContinuity(s.scene, t_foliage_time);
      // [thread2 clockalign] 2026-12-07 debug (cod3_debug_sway_trace): this draw's sway clock against the draw moment
      static std::atomic<int32_t> sway_left{0}, sway_asked{0};
      static uint64_t sway_list = ~0ull;  // this and the next only while the trace is on: one thread then
      static int sway_in_list = 0;
      const int32_t asked = REXCVAR_GET(cod3_debug_sway_trace);
      if (asked != sway_asked) {
        sway_asked = asked;
        sway_left = asked;
      }
      const auto m = asked ? cod3::anim_clock::LastSceneMoment() : decltype(cod3::anim_clock::LastSceneMoment()){};
      if (asked && m.frame != sway_list) {
        sway_list = m.frame;
        sway_in_list = 0;
      }
      if (asked && swayed && sway_left != 0 && sway_in_list < 3) {
        ++sway_in_list;
        if (sway_left > 0) --sway_left;
        REXLOG_INFO("cod3: sw1 {} {:08X} {:.6f} {:.6f} {:.6f} {:.3f} {:.6f} {:08X} {:.6f} {}", m.frame, s.node,
                    t_foliage_time, d.wind[2], Pointer(s.scene) ? SceneWindTime(base, s.scene) : -1.0f, m.moment_ms,
                    m.scene_s, s.scene, t_foliage_block_time, t_foliage_from_scene ? 1 : 0);  // [swayreset] +3
      }
    }
    if (foliage) {
      const float up = std::clamp(-d.light_direction[2], 0.0f, 1.0f);  // the height of the way toward the sun
      // [acct2-bro] 2026-11-13 rn63d: the sun's color as the pass itself binds it
      // (cod3_debug_ngl_side_foliage_pass_sun). The height stays the object's sun's; the height of the pass's own
      // place for the sun is logged beside it (-2: not read).
      const bool own_sun = pass_sun.color_read && REXCVAR_GET(cod3_debug_ngl_side_foliage_pass_sun);
      const float* sun_color = own_sun ? pass_sun.color : d.light_color;
      const float place_length = std::sqrt(pass_sun.place[0] * pass_sun.place[0] +
                                           pass_sun.place[1] * pass_sun.place[1] +
                                           pass_sun.place[2] * pass_sun.place[2]);
      const float place_up = pass_sun.place_read && place_length > 1.0f ? pass_sun.place[2] / place_length : -2.0f;
      bool another_sun = false;  // the pass's color is not the object's sun's (2% of the larger, or more)
      for (int i = 0; own_sun && i < 3; ++i) {
        const float larger = std::max(std::fabs(sun_color[i]), std::fabs(d.light_color[i]));
        another_sun = another_sun || std::fabs(sun_color[i] - d.light_color[i]) > 0.02f * larger;
      }
      if (another_sun) left_out["(of those, rn63d the pass's sun color is not the object's sun's)"]++;
      // The object's own ambient (the game's c24): with the light set's nine rows (against xx yy zz xy yz zx x y z of
      // the normal, in the mesh's own space) it is taken for a normal straight up, the zz row plus the z row, as the
      // shader treats the sun; c24 differs a little from object to object, below the common 0.226 0.226 0.258 too,
      // as rows do. To check against the game's draws: the first twelve objects' ambient and rows are logged.
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 12) {
        REXLOG_INFO("cod3: ngl side: rn46g foliage object {:08X} (effect \"{}\"): ambient {:.4f} {:.4f} {:.4f}, rows {} "
                    "(xx {:.4f} {:.4f} {:.4f}, yy {:.4f} {:.4f} {:.4f}, zz {:.4f} {:.4f} {:.4f}, z {:.4f} {:.4f} "
                    "{:.4f}), sun {:.4f} {:.4f} {:.4f} traveling {:.3f} {:.3f} {:.3f}, more lights {}, nearby lights {}",
                    object, PassEffect(base, pass_node), d.ambient[0], d.ambient[1], d.ambient[2], d.irradiance_rows,
                    d.irradiance[0][0], d.irradiance[0][1], d.irradiance[0][2], d.irradiance[1][0],
                    d.irradiance[1][1], d.irradiance[1][2], d.irradiance[2][0], d.irradiance[2][1],
                    d.irradiance[2][2], d.irradiance[8][0], d.irradiance[8][1], d.irradiance[8][2], d.light_color[0],
                    d.light_color[1], d.light_color[2], d.light_direction[0], d.light_direction[1],
                    d.light_direction[2], d.extra_light_count, d.point_light_count);
        REXLOG_INFO("cod3: ngl side: rn63d foliage object {:08X}: the pass's sun {:.4f} {:.4f} {:.4f} ({}), factor "
                    "{:.4f} {:.4f} {:.4f}, the sun's height {:.3f} (by the pass's place for it {:.3f})",
                    object, pass_sun.color[0], pass_sun.color[1], pass_sun.color[2],
                    own_sun ? "taken" : pass_sun.color_read ? "read, not taken" : "not read", diffuse[0], diffuse[1],
                    diffuse[2], up, place_up);
      }
      for (int i = 0; i < 3; ++i) {
        const float own = d.irradiance_rows == 9 ? std::max(d.irradiance[2][i] + d.irradiance[8][i], 0.0f)
                                                 : d.ambient[i];
        d.ambient[i] = own + sun_color[i] * diffuse[i] * up;  // rn63d: sun_color (it was d.light_color)
        d.light_color[i] = 0.0f;
      }
      d.irradiance_rows = 0;
      d.extra_light_count = 0;
      d.point_light_count = 0;
      d.light_saturate = 0;
      d.sun_shadowed = 0;
      left_out["(of those, rn46g foliage by the sun's height)"]++;
    }
    // [acct2-bro] 2026-11-13 rn66a: an old class's simple node lit as its own draw lights it
    // (cod3_debug_ngl_side_simple_light; see the setting). Not the front scene's (the gun has its own light).
    // oldclasses batch 10: not a node lit exactly by its corners (simple_exact)
    if (SimpleLike(s.old_class) && !simple_exact && d.lit && d.shading == NGL_VK_SHADE_LIGHT && !skinned &&
        !foliage && !camera->front && REXCVAR_GET(cod3_debug_ngl_side_simple_light)) {
      SimpleLights simple;
      const bool describe = REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom && frame < kWatchFrom + 8;
      if (SimpleNodeLights(base, s.scene, object, d.world, simple, describe)) {
        if (REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom) LogSimpleNode(object, simple, d, frame);
        LightSimpleNode(d, simple);
        left_out["(of those, rn66a: an old class's simple nodes lit as their own draw lights them)"]++;
        if (simple.positional) left_out["(of those, rn66b: with a positional light among their lights)"]++;
      } else {
        left_out["(of those, rn66a: an old class's simple node whose light set isn't read)"]++;
      }
    }
    // [acct2-bro] 2026-11-13 rn67a: and seen from one side, where its material asks for that
    // (cod3_debug_ngl_side_simple_sides; see the setting). The flag rides in a textured lit draw's tint, whose
    // color is not used; a lightmapped or untextured node of the class keeps both sides (none seen yet).
    // oldclasses batch 3: not cdSimpleUVAnim's or cdPropeller's, whose Renders' own cull is set with their state below
    if (SimpleLike(s.old_class) && !simple_exact && s.old_class != kOldUvAnim && s.old_class != kOldPropeller &&
        Pointer(material) &&
        Readable(material + kSimpleCull) && g::ReadU32(base, material + kSimpleCull) != 2 &&
        REXCVAR_GET(cod3_debug_ngl_side_simple_sides) > 0) {
      if (d.texture && d.shading == NGL_VK_SHADE_LIGHT) {
        d.tint = NGL_VK_TINT_ONE_SIDED |
                 (REXCVAR_GET(cod3_debug_ngl_side_simple_sides) == 2 ? NGL_VK_TINT_OTHER_SIDE : 0u);
        left_out["(of those, rn67a: an old class's simple nodes seen from one side)"]++;
      } else {
        left_out["(of those, rn67a: an old class's one-sided simple node that keeps both sides)"]++;
      }
    }
    // [acct2-bro] 2026-11-13 rn68a (a count): the cull mode the draw's pass asks for (PassCullMode), by the draw's
    // kind, and its effect's name once per mode from frame 2900. Nothing is culled natively yet.
    lap.To(11);  // [acct2-bro] 2026-11-13 rn76a: the cull, mirroring, marks and watches
    const bool log_cull = REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom;
    if (!s.old_class && !no_technique && (left_out.on() || log_cull)) {
      const uint32_t cull = PassCullMode(base, pass_node);
      const char* kind = skinned                                  ? "skinned"
                         : foliage                                ? "the foliage shader's"
                         : d.shading == NGL_VK_SHADE_LIGHTMAP     ? "lightmapped"
                         : d.shading == NGL_VK_SHADE_UNLIT        ? "unlit"
                         : d.shading == NGL_VK_SHADE_VERTEX_COLOR ? "vertex colors"
                                                                  : "lit";
      if (left_out.on()) {
        char key[112];
        std::snprintf(key, sizeof key, "(of those, rn68a: a pass asks for cull %s: %s%s)",
                      cull == 2 ? "2, CW" : cull == 6 ? "6, CCW" : cull == kCullUnread ? "unread" : "none", kind,
                      d.alpha == NGL_VK_ALPHA_TEST ? ", alpha-tested" : "");
        left_out[key]++;
      }
      if (log_cull && (cull == 2 || cull == 6)) {
        LogPassCull(PassEffect(base, pass_node), cull, kind, d.alpha == NGL_VK_ALPHA_TEST, frame);
      }
    }
    // [acct2-bro] 2026-11-13 rn69a: and the faces the pass drops, dropped (cod3_debug_ngl_side_pass_cull; see it)
    const bool cull_now = REXCVAR_GET(cod3_debug_ngl_side_pass_cull_alternate)  // rn71b
                              ? frame % 2 == 0
                              : REXCVAR_GET(cod3_debug_ngl_side_pass_cull);
    if (!s.old_class && !no_technique && d.alpha != NGL_VK_ALPHA_BLEND && cull_now) {
      const uint32_t cull = PassCullMode(base, pass_node, s.scene);  // rn70a: as the GPU gets it in this scene
      d.cull = VkCull(cull);
      if (left_out.on()) {  // rn70a: the modes counted
        char key[80];
        std::snprintf(key, sizeof key, "(of those, rn70a: compiled cull mode %s)",
                      cull <= 7 ? std::to_string(cull).c_str() : "unread");
        left_out[key]++;
      }
      if (log_cull) {
        LogCompiledCull(PassEffect(base, pass_node), PassCullMode(base, pass_node), cull,
                        d.alpha == NGL_VK_ALPHA_TEST ? "an alpha-tested" : "an opaque", frame);
      }
      if (d.cull && left_out.on()) {
        left_out[d.cull == NGL_VK_CULL_CCW ? "(of those, rn69a: back faces culled as the pass asks)"
                                           : "(of those, rn69a: front faces culled as the pass asks)"]++;
        if (Mirroring(d.world)) left_out["(of those, rn69a: culled under a mirroring world matrix)"]++;
      }
    }
    // [acct2-bro] 2026-11-13 rn67b: a lit draw under a mirroring world matrix (cod3_debug_ngl_side_mirror_light)
    if (d.lit && d.shading == NGL_VK_SHADE_LIGHT && Mirroring(d.world)) {
      left_out["(of those, rn67b: lit draws under a mirroring world matrix)"]++;
      if (SimpleLike(s.old_class)) left_out["(of those, rn67b: an old class's simple nodes among them)"]++;
      if (!REXCVAR_GET(cod3_debug_ngl_side_mirror_light)) {  // as before: every light turned around
        for (float& way : d.light_direction) way = -way;
        for (auto& extra : d.extra_light_direction) {
          for (float& way : extra) way = -way;
        }
      }
    }
    bool pick_marked = false;  // [acct2-bro] 2026-11-13 rn65b (debug): cod3_debug_ngl_side_pick
    float pick_point[2];
    if (REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom && PickPoint(frame, pick_point)) {
      const PickedDraw picked = PickSphere(base, surface, d, pick_point);
      if (picked.covered) {
        const char* pick_kind = "plain, not lit";
        if (skinned) {
          pick_kind = "skinned";
        } else if (foliage) {
          pick_kind = "the foliage shader's";
        } else if (d.shading == NGL_VK_SHADE_LIGHTMAP) {
          pick_kind = "lightmapped";
        } else if (d.normal_map) {
          pick_kind = "bumped";
        } else if (d.lit && d.shading == NGL_VK_SHADE_LIGHT) {
          pick_kind = "plain, lit";
        }
        // an old class's node has no sampler list: its color map is its material's first texture
        LogPickedDraw(base, s.node, object, surface,
                      samplers.color ? samplers.color : MaterialTexture(base, material), d, picked, pick_kind,
                      s.old_class != kNotOld, frame);
        left_out["(rn65b: draws whose sphere covers the picked point)"]++;
        pick_marked = (REXCVAR_GET(cod3_debug_ngl_side_part_mark) & 4) != 0 && picked.radius < kPickMarkRadius;
      }
    }
    if (pick_marked) {  // flat yellow
      if (d.lit && d.shading == NGL_VK_SHADE_LIGHT) {  // as rn65a's marks, the map's cut kept
        const float yellow[3] = {8.0f, 8.0f, 0.0f};
        for (int i = 0; i < 3; ++i) {
          d.ambient[i] = yellow[i];
          d.light_color[i] = 0.0f;
          for (int row = 0; row < 9; ++row) d.irradiance[row][i] = row < 3 ? yellow[i] : 0.0f;
        }
        d.irradiance_rows = d.normal_map ? 9 : 0;
        d.extra_light_count = 0;
        d.point_light_count = 0;
        d.light_saturate = 0;
        d.sun_shadowed = 0;
      } else {  // as rn46d's: no map, its tint alone
        d.texture = d.lightmap = d.normal_map = d.specular_map = 0;
        d.lit = 0;
        d.shading = NGL_VK_SHADE_UNLIT;
        d.tint = 0xFFFF00u;
        if (d.alpha == NGL_VK_ALPHA_TEST) d.alpha = NGL_VK_ALPHA_OPAQUE;
      }
      left_out["(rn65b: picked draws marked yellow)"]++;
    }
    if (!pick_marked) {  // [acct2-bro] 2026-11-13 rn65a (debug): cod3_debug_ngl_side_part_mark
      const int part_mark = REXCVAR_GET(cod3_debug_ngl_side_part_mark);
      const bool mark_foliage = (part_mark & 1) != 0 && foliage;
      const bool mark_bumped = (part_mark & 2) != 0 && !foliage && d.lit && d.normal_map &&
                               WatchedTextureName(base, samplers.color);
      if (mark_foliage || mark_bumped) {
        if (frame >= kWatchFrom) {  // its light before the mark, once for each (color map, kind), 24 lines at most
          static std::mutex mutex;
          static std::vector<std::pair<uint32_t, bool>> logged;
          const std::pair<uint32_t, bool> key{samplers.color, mark_foliage};
          bool fresh = false;
          {
            std::lock_guard<std::mutex> lock(mutex);
            if (logged.size() < 24 && std::find(logged.begin(), logged.end(), key) == logged.end()) {
              logged.push_back(key);
              fresh = true;
            }
          }
          if (fresh) {
            const std::string name = GameTexture(base, samplers.color).Name("-");
            REXLOG_INFO("cod3: ngl side: rn65a marked {} draw (frame {}) of \"{}\", object {:08X}, effect \"{}\": "
                        "ambient {:.3f} {:.3f} {:.3f}, sun {:.3f} {:.3f} {:.3f}, rows {} (zz {:.3f} {:.3f} {:.3f}), "
                        "sun shadowed {}, fog {:.0f} to {:.0f} ({:.3f})",
                        mark_foliage ? "foliage" : "bumped", frame, name, object, PassEffect(base, pass_node),
                        d.ambient[0], d.ambient[1], d.ambient[2], d.light_color[0], d.light_color[1],
                        d.light_color[2], static_cast<int>(d.irradiance_rows), d.irradiance[2][0], d.irradiance[2][1],
                        d.irradiance[2][2], static_cast<int>(d.sun_shadowed), d.fog[0], d.fog[1], d.fog[2]);
          }
        }
        // flat: no sun, no other light, the color as a constant in the rows' squares (x^2 + y^2 + z^2 = 1) and as
        // the ambient, eight times over so any texture comes out as the pure color
        const float color[3] = {mark_foliage ? 8.0f : 0.0f, mark_foliage ? 0.0f : 8.0f, 8.0f};
        for (int i = 0; i < 3; ++i) {
          d.ambient[i] = color[i];
          d.light_color[i] = 0.0f;
          for (int row = 0; row < 9; ++row) d.irradiance[row][i] = row < 3 ? color[i] : 0.0f;
        }
        d.irradiance_rows = mark_foliage ? 0 : 9;
        d.extra_light_count = 0;
        d.point_light_count = 0;
        d.light_saturate = 0;
        d.sun_shadowed = 0;
        left_out[mark_foliage ? "(rn65a: foliage draws marked magenta)"
                              : "(rn65a: watched bumped draws marked cyan)"]++;
      }
    }
    if (REXCVAR_GET(cod3_debug_ngl_side_pass_probe) && d.lit && d.shading == NGL_VK_SHADE_LIGHT && !skinned) {  // rn46k
      char light[224];
      std::snprintf(light, sizeof light,
                    "ambient %.3f %.3f %.3f, sun %.3f %.3f %.3f, rows %d, lightmap %u, normal map %u, specular map %u, "
                    "more lights %d, sun shadowed %d",
                    d.ambient[0], d.ambient[1], d.ambient[2], d.light_color[0], d.light_color[1], d.light_color[2],
                    static_cast<int>(d.irradiance_rows), static_cast<unsigned>(d.lightmap),
                    static_cast<unsigned>(d.normal_map), static_cast<unsigned>(d.specular_map),
                    static_cast<int>(d.extra_light_count), static_cast<int>(d.sun_shadowed));
      LogLitPass(base, pass_node, samplers.color, foliage ? "foliage" : d.normal_map ? "bumped" : "plain", light);
    }
    // [acct2-bro] 2026-11-13 rn65c: an old class's node has no sampler list; it is watched by its material's first
    // texture (The Mace's oaks, "wood$oak_grn_single", are cdSimple's: p38c)
    const bool watch_old = s.old_class != kNotOld && !samplers.color;
    const uint32_t watch_color = watch_old ? MaterialTexture(base, material) : samplers.color;
    if (REXCVAR_GET(cod3_debug_ngl_side) && frame >= kWatchFrom && (watch_color || samplers.normal)) {  // rn35
      // rn40d: or by its normal map's name, for a color map with none (the Polish infantry's helmets)
      WatchDraw(base, s.node, object, material, watch_color, samplers.normal, skinned, camera->front, d,
                frame, watch_old);
    }
    // [rexglue-native] 2026-11-10 rn40r: a check (cod3_debug_ngl_side_eyes_show 4): the watched maps' generic bumped
    // draws with a specular map (rn40q: the likely helmet, mesh 421 of the soldier whose eyes are mesh 414) drawn flat
    // and unlit (white), to see their shape and place in the picture (it was the helmet; since rn40t they are taken as
    // 1D4725CEF0551EBB's, with cod3_debug_ngl_side_helmets off they show here again)
    const bool generic_bumped_watched = REXCVAR_GET(cod3_debug_ngl_side) && d.normal_map && !d.fabric_mask &&
                                        !d.noise_swatch && !d.lens_cube && !d.metal_cube && !d.env_texture &&
                                        !d.detail_map && !d.vehicle_bumped && frame >= kWatchFrom &&
                                        WatchedTextureName(base, samplers.color);
    if (generic_bumped_watched) {  // rn40s: their passes' bindings (which of the game's shaders draws them), once each
      static std::mutex mutex;
      static std::vector<uint32_t> logged;
      bool fresh = false;
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (logged.size() < 8 && std::find(logged.begin(), logged.end(), material) == logged.end()) {
          logged.push_back(material);
          fresh = true;
        }
      }
      if (fresh) {
        // rn40u: and why it wasn't taken as a helmet (rn40t: the near soldier's helmet, material ADEA4440, stayed
        // generic though its pass is bound as 1D4725CEF0551EBB's): ReadHelmetPass's why, or the samplers that keep
        // the draw from reaching it
        REXLOG_INFO("cod3: ngl side: rn40s generic bumped watched draw: material {:08X}, object {:08X}, mesh {}, "
                    "specular map {}; rn40u not a helmet: {} (noise swatch {:08X}, detail {:08X}, fabric mask "
                    "{:08X}, normal swatch {:08X})", material, object, d.mesh, d.specular_map,
                    helmet_pass.why[0] ? helmet_pass.why : "its pass not read", samplers.noise_swatch,
                    samplers.detail, samplers.fabric_mask, samplers.normal_swatch);
        LogPassBinding(base, pass_node, "rn40s generic bumped watched");
      }
    }
    if (REXCVAR_GET(cod3_debug_ngl_side_eyes_show) == 4 && generic_bumped_watched && d.specular_map) {
      d.texture = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
    }
    if (g_live_shot && d.lit) {  // rn42t (debug only)
      LogLiveLight(frame, object, d, camera->view_projection, camera->front, light_source, light_kept,
                   sun_source, skinned, block_sun);
    }
#if defined(NGL_VK_DRAW_ADDRESS)
    d.address = texaddr::ForDraw(base, material, samplers.looks, d);  // [acct2-bro] 2026-11-29 audit C11
#endif
#if defined(NGL_VK_DRAW_SAMPLING)
    texfilter::ForDraw(base, material, samplers.looks, d);  // [rexglue-native thread2] 2026-12-01 weapon-p1
#endif
#if defined(NGL_VK_ALPHA_CUT) && !defined(NGL_VK_DRAW_CUT)
    // [rexglue-native thread2] 2026-12-01 weapon-p1 (F4b): the foliage shader's own kill (foliagekill above). tr8:
    // with NGL_VK_DRAW_CUT drawcut's GEQUAL kill below carries it instead, under the same switch
    if (foliage && d.alpha == NGL_VK_ALPHA_TEST && d.alpha_cut == 0.0f &&
        REXCVAR_GET(cod3_debug_weapon_foliage_kill)) {
      d.alpha_cut = foliagekill::Cut();
    }
#endif
#if defined(NGL_VK_DRAW_CUT)
    // [rexglue-native thread2] 2026-12-01 drawcut: the foliage shader's own kill (KeepAlphaAtLeast), not ngl_vk's
    // default (alpha above 128 / 255, which drops a texel of 128 that the game keeps). On the draws whose map has
    // see-through parts (alpha-tested here); a map with none loses nothing to the kill.
    // [rexglue-native thread2] 2026-12-01 drawcut (tr8): the fixed-function test the draw's pass gives the GPU
    // (gamealpha; a proof switch) and the foliage shader's own kill, two tests as the game makes them
    {
      const bool game_alpha = REXCVAR_GET(cod3_debug_ngl_side_game_alpha_test);
      const bool alpha_census = REXCVAR_GET(cod3_debug_ngl_side_alpha_census);
      if (game_alpha || alpha_census) {
        const gamealpha::Test test = gamealpha::Of(StloReadPassState(base, pass_node));
        if (alpha_census) gamealpha::Census(base, pass_node, material, test, d.alpha == NGL_VK_ALPHA_TEST, d, frame);
        if (game_alpha && test.on && test.ref_known) {
          gamealpha::Apply(test, d);
          left_out["(drawcut: the game's alpha test, from the pass's writes)"]++;
        } else if (game_alpha && test.on) {
          left_out["(drawcut: the game's alpha test on, its reference not in the pass's writes: as before)"]++;
        }
      }
    }
    // tr8 merge: weapon-p1 C5's proof switch (cod3_debug_weapon_foliage_kill) gates drawcut's form of the same kill;
    // off: ngl_vk's default test, as before both
    if (foliage && d.alpha == NGL_VK_ALPHA_TEST && REXCVAR_GET(cod3_debug_weapon_foliage_kill)) {
      KeepAlphaAtLeast(d, std::bit_cast<float>(kFoliageKillBits));
    }
    // (debug, counted on the frames that log the census) the alpha-tested draws with four lights: before drawcut their
    // own test rode in the fourth light's place and was dropped on them (the flicker as a fourth light came in range)
    if (d.alpha == NGL_VK_ALPHA_TEST && d.lit && d.extra_light_count >= 3) {
      left_out[d.cut_func != NGL_VK_CUT_NONE ? "(drawcut: alpha-tested with four lights, a test of its own)"
                                             : "(drawcut: alpha-tested with four lights, the default test)"]++;
    }
#endif
    if (REXCVAR_GET(cod3_debug_ngl_side_texture_census)) {  // [acct2-bro] 2026-11-12 rn54a (debug only)
      TextureCensus(base, frame, material, object, s.scene == world_scene ? "the world's scene" : "another scene",
                    skinned, samplers, d);
    }
    // [rexglue-native thread2 helper oldclasses] 2026-12-08: the Renders' own state, set last so that nothing above (the texture-name
    // heuristics, the pass readers, which an old class's node has nothing of) changes it.
    //   cdSimpleUVAnim (0x820D7868): ALPHATESTENABLE 1, ALPHAFUNC 4 (Xenos GREATER), ALPHAREF 0x80 (0x822E71A0:
    //     128 x 0x3B808081 = 0.5019608), blending off, the cull of cdSimple (material +0x14: 2 both sides, else CW);
    //     the final alpha is the map's alpha x the vertex alpha c241.z = 1. Sampler 0's address: clamp to the edge
    //     with the address parameter set, else wrap.
    //   cdPropeller (0x820DC600): ALPHABLENDENABLE 1, SRCBLEND 6 / DESTBLEND 7 (Xenos SRC_ALPHA / ONE_MINUS_SRC_ALPHA),
    //     ALPHATESTENABLE 0, sampler 0 clamped to the edge (0x820D0E98(0, 2)), the same cull; it is in the blended list
    //     (AddNode 0x820DC4F8: scene +0x338, keyed by its depth), where the scene render 0x8214F770 turns depth writes
    //     off first (0x822E7398(0)).
    if (s.old_class == kOldUvAnim || s.old_class == kOldPropeller) {
      const bool propeller = s.old_class == kOldPropeller;
#if defined(NGL_VK_DRAW_CUT)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = propeller ? NGL_VK_CUT_NONE : NGL_VK_CUT_GREATER;
      d.alpha_test_ref = propeller ? 0.0f : 128.0f * std::bit_cast<float>(0x3B808081u);
      d.alpha_test_flags = 0;
      d.alpha = propeller ? NGL_VK_ALPHA_BLEND : NGL_VK_ALPHA_TEST;
#else
      d.alpha = propeller ? NGL_VK_ALPHA_BLEND : NGL_VK_ALPHA_TEST;  // ngl_vk's default test: alpha above 128 / 255
#endif
      if (propeller) d.blend = NGL_VK_BLEND_ALPHA;
#if defined(NGL_VK_DRAW_ADDRESS)
      const uint32_t code = propeller || oldclasses::UvClamped(base, object) ? NGL_VK_ADDRESS_CLAMP : NGL_VK_ADDRESS_WRAP;
      d.address = NGL_VK_ADDRESS_TAG | (d.address & ~(NGL_VK_ADDRESS_TAG | (3u << NGL_VK_ADDRESS_AT_TEXTURE))) |
                  code << NGL_VK_ADDRESS_AT_TEXTURE;
#endif
      // oldclasses batch 3 (item 1): the Render's own cull (OldClassCullMode: material +0x14, the mirrored scene's
      // turn), always, as Prelit's; no debug switch. cdSimpleUVAnim is alpha-tested: ngl_vk's cull pipelines. cdPropeller
      // is blended, which ngl_vk's pipelines never cull (ngl_vk.h cull), so mesh.frag's one-sided discard drops the
      // same faces' pixels (NGL_VK_TINT_ONE_SIDED, read on textured NGL_VK_SHADE_LIGHT draws: the faces winding
      // clockwise, the game's CW; with NGL_VK_TINT_OTHER_SIDE the others, CCW). A blended draw writes no depth (the
      // scene render turns depth writes off for the blended list), so a dropped face's pixels are all it changes.
      const uint32_t vk_cull = VkCull(OldClassCullMode(base, s.scene, material, true));
      d.tint &= ~static_cast<uint32_t>(NGL_VK_TINT_ONE_SIDED | NGL_VK_TINT_OTHER_SIDE);
#if defined(NGL_VK_COLOR_TWICE) && defined(NGL_VK_BLENDED_CULL)
      // oldclasses batch 10 (item 1e): the corners carry the exact light (SimpleLitCorners), so ngl_vk shades nothing:
      // the pixel shader saturate(t x o1) through color_twice (o1 halved in the corners), stage 0 = material +0x10
      // (0x8213EB90 with [material] +16), unfogged as before; a blended propeller keeps its cull on the blended draw
      // (blended_cull), as cdSimpleAlpha's and the water's. A texture ngl_vk can't draw leaves the node out.
      if (simple_exact) {
        const uint32_t own = FieldEnd::IsReadable(material + 0x13) ? g::ReadU32(base, material + 0x10) : 0;
        d.texture = IsTexture(base, own) ? TextureFor(base, own) : 0;
        if (!d.texture) {
          left_out[propeller ? "(oldclasses) a cdPropeller node left out: its texture isn't drawable"
                             : "(oldclasses) a cdSimpleUVAnim node left out: its texture isn't drawable"]++;
          continue;
        }
        d.blend_texture = 0;
        d.blend_light = 0;
        d.blend_by_alpha = 0;
        d.lightmap = 0;
        d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
        d.lit = 0;
        d.shading = NGL_VK_SHADE_UNLIT;
        d.light_once = 1;
        d.float_color = 0;
        d.pair_sum = 0;
        d.world_blend = 0;
        d.wheel_mark = 0;
        d.metal_sum = 0;
        CornerLitDraw(d).TakeBackOwnLights();  // [split-sky] 2026-12-22
        d.color_twice = 1;
        d.cull = vk_cull;
        d.blended_cull = propeller ? 1u : 0u;
        left_out[propeller ? "(oldclasses: cdPropeller drawn, the exact light upload)"
                           : "(oldclasses: cdSimpleUVAnim drawn, the exact light upload)"]++;
      } else
#endif
      if (!propeller) {
        d.cull = vk_cull;
      } else {
        d.cull = NGL_VK_CULL_NONE;
        if (vk_cull != NGL_VK_CULL_NONE && d.texture && d.shading == NGL_VK_SHADE_LIGHT) {
          d.tint |= NGL_VK_TINT_ONE_SIDED | (vk_cull == NGL_VK_CULL_CCW ? NGL_VK_TINT_OTHER_SIDE : 0u);
        } else if (vk_cull != NGL_VK_CULL_NONE) {
          left_out["(oldclasses) a one-sided cdPropeller that isn't a textured lit draw: drawn from both sides"]++;
        }
      }
      if (vk_cull != NGL_VK_CULL_NONE) {
        left_out[vk_cull == NGL_VK_CULL_CW ? "(oldclasses: cdSimpleUVAnim / cdPropeller seen from one side, CW)"
                                           : "(oldclasses: cdSimpleUVAnim / cdPropeller seen from one side, CCW)"]++;
      }
    }
#if defined(NGL_VK_SIMPLE_FOG) && defined(NGL_VK_DRAW_CUT) && defined(NGL_VK_DRAW_ADDRESS)
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10 (item 1e): cdSimple as its Render 0x820E0AB8
    // [0x820F2B50] sets the device, for a node whose corners carry its vertex shader's light and fog (simple_exact):
    // the cull 0 when material +0x14 is 2, else 2 (0x820E0AD4-0x820E0AE8, the mirrored scene's turn as the others),
    // ALPHABLENDENABLE 0, ALPHATESTENABLE 1, ALPHAFUNC 4 (GREATER), ALPHAREF 128 (x 0x3B808081), stage 0 = material
    // +0x10 wrapped (0x8213EB90, 0x820D0E98(0, 0)), the pixel shader 0x8200B000 (fullbright 0) through ngl_vk.h
    // simple_fog with f = saturate(c16) (SimpleFogOf). Its AddNode puts it in the opaque list, drawn as before.
    // Batch 12: fullbright 1's 0x8200B0C8 is the same mix with o1 = 1 (SimpleFogCorners), drawn the same way.
    if (simple_exact && s.old_class == kOldSimple) {
      const uint32_t own = FieldEnd::IsReadable(material + 0x13) ? g::ReadU32(base, material + 0x10) : 0;
      d.texture = IsTexture(base, own) ? TextureFor(base, own) : 0;
      if (!d.texture) {
        left_out["(oldclasses) a cdSimple node left out: its texture isn't drawable"]++;
        continue;
      }
      d.blend_texture = 0;
      d.blend_light = 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.float_color = 0;
      d.pair_sum = 0;
      d.world_blend = 0;
      d.wheel_mark = 0;
      d.metal_sum = 0;
      d.color_twice = 0;
      CornerLitDraw(d).TakeBackOwnLights();  // [split-sky] 2026-12-22: the fog color takes their place in the slot
      d.simple_fog = 1;
      for (int c = 0; c < 3; ++c) d.simple_fog_color[c] = simple_fog.color[c];
      d.tint &= ~static_cast<uint32_t>(NGL_VK_TINT_ONE_SIDED | NGL_VK_TINT_OTHER_SIDE);
      d.cull = VkCull(OldClassCullMode(base, s.scene, material, true));
      d.alpha = NGL_VK_ALPHA_TEST;
      d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_GREATER;
      d.alpha_test_ref = 128.0f * std::bit_cast<float>(0x3B808081u);
      d.alpha_test_flags = 0;
      d.address = NGL_VK_ADDRESS_TAG | (d.address & ~(NGL_VK_ADDRESS_TAG | (3u << NGL_VK_ADDRESS_AT_TEXTURE))) |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE;
      left_out["(oldclasses: cdSimple drawn, the exact light upload and its own fog)"]++;
    }
#endif
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 2: cdSimplePrelit (0x820E0160) and cdBackground (0x820E6C58), as their
    // Renders set the device: their texture is material +0x10 on stage 0 (0x8213EB90), wrapped (0x820D0E98(0, 0));
    // blending off (0x822E6D78 0); ALPHATESTENABLE 1, ALPHAREF 0x80 (128 x 0x3B808081 = 0.5019608), ALPHAFUNC 4
    // (GREATER) for Prelit, 6 (GEQUAL) for Background; the cull (0x822E6CD8, PA_SU_SC_MODE_CNTL's low three bits):
    // Prelit 0 when material +0x14 is 2, else 2; Background 0. The shaders: saturate(map x the corners' color), the
    // alpha the map's x the corners' (0x8200AB18 / 0x82011CB0: mul, max_sat); ngl_vk's unlit draw is the same
    // (light = the corners' color, alpha x the corners' alpha, the result at most 1). The normal shader pair only:
    // the "fullbright" console command (0x820CF390 1) swaps Background's pixel shader: such nodes are left out (batch 8).
    // Both AddNodes put the node in the opaque list (scene +0x334), where it is drawn here.
    if (s.old_class == kOldPrelit || s.old_class == kOldBackground) {
      const bool background = s.old_class == kOldBackground;
      const uint32_t own = FieldEnd::IsReadable(material + 0x13) ? g::ReadU32(base, material + kDecalTexture) : 0;
      d.texture = IsTexture(base, own) ? TextureFor(base, own) : 0;
      d.lightmap = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
#if defined(NGL_VK_DRAW_CUT)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = background ? NGL_VK_CUT_GEQUAL : NGL_VK_CUT_GREATER;
      d.alpha_test_ref = 128.0f * std::bit_cast<float>(0x3B808081u);
      d.alpha_test_flags = 0;
#endif
      d.alpha = NGL_VK_ALPHA_TEST;
#if defined(NGL_VK_DRAW_ADDRESS)
      d.address = NGL_VK_ADDRESS_TAG | (d.address & ~(NGL_VK_ADDRESS_TAG | (3u << NGL_VK_ADDRESS_AT_TEXTURE))) |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE;
#endif
      // oldclasses batch 3: the mirrored scene's turn followed too (OldClassCullMode), so no front-scene exception
      d.cull = VkCull(OldClassCullMode(base, s.scene, material, !background));
      // Batch 8: a node whose texture ngl_vk can't draw is left out (it was counted and drawn untextured); and
      // cdBackground's Render swaps its pixel shader when "fullbright" (0x820CF390 [cod3mp 0x820E18B8]: kFullbright)
      // is 1 (0x820E6D60): that shader isn't reproduced, so with fullbright 1 its nodes are left out and counted.
      // cdSimplePrelit's Render (0x820E0160) reads no fullbright word.
      if (!d.texture) {
        left_out["(oldclasses) a cdSimplePrelit or cdBackground node without its texture"]++;
        continue;
      }
      if (background && FieldEnd::IsReadable(oldclasses::kFullbright + 3) && g::ReadU32(base, oldclasses::kFullbright) == 1) {
        left_out["(oldclasses) a cdBackground node left out: \"fullbright\" is 1 (its other pixel shader)"]++;
        continue;
      }
    }
#if defined(NGL_VK_WORLD_BLEND)
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4: cdWorldBlend's base draw as its Render sets the
    // device (oldclasses::WorldBlendThird's note): opaque, no alpha test, no cull, unfogged; t0 and t1 wrapped, t2
    // clamped; ngl_vk.h world_blend does the pixel shaders' arithmetic. A texture the material names but ngl_vk
    // can't draw leaves the node out (counted): never drawn with a texture missing.
    if (s.old_class == kOldWorldBlend) {
      const bool third = oldclasses::WorldBlendThird(base, material);
      const auto texture_at = [&](uint32_t offset) -> uint32_t {
        const uint32_t own = FieldEnd::IsReadable(material + offset + 3) ? g::ReadU32(base, material + offset) : 0;
        return IsTexture(base, own) ? TextureFor(base, own) : 0;
      };
      d.texture = texture_at(oldclasses::kBlendTexture0);
      d.blend_texture = texture_at(oldclasses::kBlendTexture1);
      d.blend_light = third ? texture_at(oldclasses::kBlendTexture2) : 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.alpha = NGL_VK_ALPHA_OPAQUE;
      d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
#if defined(NGL_VK_DRAW_CUT)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_NONE;
      d.alpha_test_ref = 0.0f;
      d.alpha_test_flags = 0;
#endif
#if defined(NGL_VK_DRAW_ADDRESS)
      d.address = NGL_VK_ADDRESS_TAG | NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_BLEND_TEXTURE |
                  NGL_VK_ADDRESS_CLAMP << NGL_VK_ADDRESS_AT_BLEND_LIGHT;
#else
      if (third) {
        left_out["(oldclasses) a cdWorldBlend node left out: this ngl_vk can't clamp its third texture"]++;
        continue;
      }
#endif
      d.cull = NGL_VK_CULL_NONE;  // 0x822E6CD8 0
      d.world_blend = 1;
      if (!d.texture || !d.blend_texture || (third && !d.blend_light)) {
        left_out["(oldclasses) a cdWorldBlend node left out: a texture it names isn't drawable"]++;
        continue;
      }
      left_out[third ? "(oldclasses: cdWorldBlend drawn with three textures, 0x8200FC08)"
                     : "(oldclasses: cdWorldBlend drawn with two textures, 0x8200F9A0)"]++;
    }
#endif
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: cdSimpleAlpha and cdAirplaneMetal as their
    // Renders set the device (OLDCLASSES.md, Batch 9). Both: stage 0 = material +0x10 wrapped (0x8213EB90,
    // 0x820D0E98(0, 0)), unfogged (neither pixel shader reads the fog interpolant), unlit by ngl_vk (the light is the
    // corners'). The depth state each inherits is its list's, read from the draw's own scene: 0x8214F2A0's test
    // (+0x3D5: ZFUNC 6, the meshes' nearer-or-level; 0 is ZENABLE 0 or ALWAYS: no native pipeline draws untested, so
    // left out); before the opaque list ZWRITEENABLE = +0x3D4 (0x8214F954); before the blended list (+0x338)
    // ZWRITEENABLE 0 and COLORWRITEENABLE = the scene's word +0x3D0 (0x8214FAE0-0x8214FB18).
#if defined(NGL_VK_COLOR_TWICE) && defined(NGL_VK_METAL_SUM) && defined(NGL_VK_BLEND_OPAQUE_DEPTH) && \
    defined(NGL_VK_DRAW_CUT) && defined(NGL_VK_BLENDED_CULL) && defined(NGL_VK_DRAW_ADDRESS)
    if (s.old_class == kOldSimpleAlpha || s.old_class == kOldAirplaneMetal) {
      const bool metal = s.old_class == kOldAirplaneMetal;
      const std::string what = metal ? "(oldclasses) a cdAirplaneMetal node left out: "
                                     : "(oldclasses) a cdSimpleAlpha node left out: ";
      const auto texture_at = [&](uint32_t offset) -> uint32_t {
        const uint32_t own = FieldEnd::IsReadable(material + offset + 3) ? g::ReadU32(base, material + offset) : 0;
        return IsTexture(base, own) ? TextureFor(base, own) : 0;
      };
      d.texture = texture_at(0x10);
      d.blend_texture = metal ? texture_at(0x14) : 0;  // AirplaneMetal's stage 1, 0x820D0E98(1, 0): wrapped
      d.blend_light = 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.float_color = 0;
      d.pair_sum = 0;
      d.world_blend = 0;
      d.wheel_mark = 0;
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_NONE;  // ALPHATESTENABLE 0 (0x820D6154 / 0x820DEEE4) unless said below
      d.alpha_test_ref = 0.0f;
      d.alpha_test_flags = 0;
      d.address = NGL_VK_ADDRESS_TAG | NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_BLEND_TEXTURE;
      if (!d.texture || (metal && !d.blend_texture)) {
        left_out[what + "a texture it names isn't drawable"]++;
        continue;
      }
      const bool scene_bytes = Pointer(s.scene) && FieldEnd::IsReadable(s.scene + oldclasses::kSceneDepthTest);
      if (!scene_bytes || *g::At(base, s.scene + oldclasses::kSceneDepthTest) == 0) {
        left_out[what + "its scene draws its list untested (+0x3D5 is 0) or can't be read"]++;
        continue;
      }
      constexpr float kByteStep = std::bit_cast<float>(0x3B808081u);  // 1 / 255, as the other alpha tests here
      if (metal) {
        // 0x820DEEC8: ALPHATESTENABLE 0, ALPHABLENDENABLE 0 (0x822E6D78), cull 0 (0x822E6CD8), pixel shader
        // 0x82009DF0 always (its second, 0x82009EC0 = saturate(c0), isn't this Render's). Its AddNode puts it in the
        // opaque list, drawn with the list's depth write (+0x3D4): native's opaque part writes depth, so a scene
        // drawing that list without depth write is left out (never drawn writing depth the game doesn't).
        if (s.after_fog || s.decal || *g::At(base, s.scene + oldclasses::kSceneDepthWrite) == 0) {
          left_out[what + "not in an opaque list drawn with depth write"]++;
          continue;
        }
        d.alpha = NGL_VK_ALPHA_OPAQUE;
        d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
        d.cull = NGL_VK_CULL_NONE;
        d.metal_sum = 1;
        left_out["(oldclasses: cdAirplaneMetal drawn, 0x82009DF0, the exact light upload)"]++;
      } else {
        if (FieldEnd::IsReadable(oldclasses::kFullbright + 3) && g::ReadU32(base, oldclasses::kFullbright) == 1) {
          left_out[what + "\"fullbright\" is 1 (its other pixel shaders)"]++;
          continue;
        }
        if (s.decal) {
          left_out[what + "found in a decal list (its AddNode never puts it there)"]++;
          continue;
        }
        d.cull = VkCull(OldClassCullMode(base, s.scene, material, true));  // 0x820D5FE4-0x820D5FF8
        d.color_twice = 1;
        if (!s.after_fog) {
          // the opaque list: its AddNode 0x820D5B30 puts a node there only with material +0x1C bit 2, which makes
          // mode 3 (no blend, ZWRITEENABLE 1, alpha test GREATER 128: 0x820D61A8-0x820D61C8)
          if (alpha_state.mode != 3) {
            left_out[what + "in the opaque list without mode 3"]++;
            continue;
          }
          d.alpha = NGL_VK_ALPHA_TEST;
          d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
          d.alpha_test_func = NGL_VK_CUT_GREATER;
          d.alpha_test_ref = 128.0f * kByteStep;
          left_out["(oldclasses: cdSimpleAlpha drawn from the opaque list, mode 3)"]++;
        } else {
          // the blended list (0x820D5BEC: +0x338, keyed by distance): ZWRITEENABLE 0 and the scene's color mask.
          // No native pipeline blends by the target's alpha, so a mask with red, green and blue draws the same with
          // or without alpha; any other mask is left out. (Corrected 2026-12-22, clock-effects-audit: the game's heat
          // haze pass does read that alpha. Natively it reads ngl_vk's heat mask, which this draw doesn't write.)
          const uint32_t mask = FieldEnd::IsReadable(s.scene + 0x3D3) ? g::ReadU32(base, s.scene + 0x3D0) : 0;
          if ((mask & 7u) != 7u) {
            left_out[what + "its scene's color mask isn't red, green and blue"]++;
            continue;
          }
          d.alpha = NGL_VK_ALPHA_BLEND;
          d.blended_cull = 1;
          const bool pre = alpha_prepass_corners != 0;
          switch (alpha_state.mode) {
            case 3:  // no blend, ZWRITEENABLE 1, alpha test GREATER 128 (no pre-pass with mode 3)
              d.blend = NGL_VK_BLEND_OPAQUE_DEPTH;
              d.alpha_test_func = NGL_VK_CUT_GREATER;
              d.alpha_test_ref = 128.0f * kByteStep;
              break;
            case 1:  // 0x822E6E08 0 (ADD), 0x822E6E98 6 (SRCALPHA), 0x822E6F28 1 (ONE)
              d.blend = pre ? NGL_VK_BLEND_ADD_BEHIND : NGL_VK_BLEND_ADD;
              break;
            case 2:  // 0x822E6E08 4 (REVSUBTRACT), SRCALPHA, ONE
              d.blend = pre ? NGL_VK_BLEND_SUBTRACT_BEHIND : NGL_VK_BLEND_SUBTRACT;
              break;
            default:  // 0 and any other number: ADD, SRCALPHA, INVSRCALPHA (0x820D618C-0x820D61A0)
              d.blend = pre ? NGL_VK_BLEND_ALPHA_BEHIND : NGL_VK_BLEND_ALPHA;
              break;
          }
          if (pre && (alpha_state.ref < 0 || alpha_state.ref > 255)) {
            left_out[what + "its pre-pass's alpha reference is outside 0-255"]++;
            continue;
          }
          left_out[pre ? "(oldclasses: cdSimpleAlpha drawn from the blended list, with its depth-only pre-pass)"
                       : "(oldclasses: cdSimpleAlpha drawn from the blended list)"]++;
        }
      }
    }
#else
    if (s.old_class == kOldSimpleAlpha || s.old_class == kOldAirplaneMetal) {
      left_out["(oldclasses) a cdSimpleAlpha or cdAirplaneMetal node left out: this ngl_vk lacks batch 9's modes"]++;
      continue;
    }
#endif
#if defined(NGL_VK_WORLD_BLEND) && defined(NGL_VK_BLENDED_CULL)
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7: cdWater as its Render sets the device
    // (oldclasses::WaterCorners' note): blended SRC_ALPHA / INV_SRC_ALPHA, alpha test GREATER 0, cull 2 (turned to 6
    // in the mirrored ViewModels scene, as viewmodel_flip.cpp does every cull) kept on the blended draw (ngl_vk.h
    // blended_cull), t0 wrapped, t1 clamped, unfogged; the arithmetic through ngl_vk.h world_blend (t1 as its third
    // texture, at the normal's x and y; the color white with alpha 0). A texture it names that ngl_vk can't draw
    // leaves the node out (counted).
    if (s.old_class == kOldWater) {
      const bool two = oldclasses::WaterTwoTextures(base, material);
      const auto texture_at = [&](uint32_t offset) -> uint32_t {
        const uint32_t own = FieldEnd::IsReadable(material + offset + 3) ? g::ReadU32(base, material + offset) : 0;
        return IsTexture(base, own) ? TextureFor(base, own) : 0;
      };
      d.texture = texture_at(oldclasses::kWaterTexture0);
      d.blend_texture = d.texture;  // mixed by the corners' alpha 0: t0 kept as it is
      d.blend_light = two ? texture_at(oldclasses::kWaterTexture1) : 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.float_color = 0;
      d.pair_sum = 0;
      d.alpha = NGL_VK_ALPHA_BLEND;
      d.blend = NGL_VK_BLEND_ALPHA;  // 0x822E6E08 0, 0x822E6E98 6, 0x822E6F28 7
      // Batch 8: the list's depth state (oldclasses::kSceneDepthWrite's note), from the draw's own scene. Depth
      // write on (+0x3D4) with the test (+0x3D5): blended and writing depth (NGL_VK_BLEND_ALPHA_DEPTH), so the
      // blended draws after it under its surface (world light passes keyed after it, wheel marks, decals, impact
      // marks, the blended list) are hidden as in the game. Test without write: as batch 7 (NGL_VK_BLEND_ALPHA).
      // No test (ZENABLE 0, or ZFUNC ALWAYS): no native pipeline draws untested; left out and counted.
      {
        const bool scene_bytes = Pointer(s.scene) && FieldEnd::IsReadable(s.scene + oldclasses::kSceneDepthTest);
        const bool depth_test = scene_bytes && *g::At(base, s.scene + oldclasses::kSceneDepthTest) != 0;
        const bool depth_write = scene_bytes && *g::At(base, s.scene + oldclasses::kSceneDepthWrite) != 0;
        if (!depth_test) {
          left_out[scene_bytes ? "(oldclasses) a cdWater node left out: its scene draws the list untested (ZENABLE 0 "
                                 "or ZFUNC ALWAYS: +0x3D5 is 0)"
                               : "(oldclasses) a cdWater node left out: its scene's depth bytes aren't readable"]++;
          continue;
        }
        if (depth_write) {
#if defined(NGL_VK_BLEND_ALPHA_DEPTH)
          d.blend = NGL_VK_BLEND_ALPHA_DEPTH;  // ZWRITEENABLE 1 (0x8214F954), ZFUNC 6 (0x8214F3B0)
#else
          left_out["(oldclasses) a cdWater node left out: this ngl_vk can't write depth from a blended draw"]++;
          continue;
#endif
        }
      }
#if defined(NGL_VK_DRAW_CUT)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_GREATER;  // 0x822E7208 4, ALPHAREF 0 (0x822E71A0)
      d.alpha_test_ref = 0.0f;
      d.alpha_test_flags = 0;
#endif
#if defined(NGL_VK_DRAW_ADDRESS)
      d.address = NGL_VK_ADDRESS_TAG | NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_BLEND_TEXTURE |
                  NGL_VK_ADDRESS_CLAMP << NGL_VK_ADDRESS_AT_BLEND_LIGHT;
#else
      if (two) {
        left_out["(oldclasses) a cdWater node left out: this ngl_vk can't clamp its second texture"]++;
        continue;
      }
#endif
      const bool turned = Pointer(s.scene) && GrassReadable(s.scene + kSceneNameWord) &&
                          g::ReadU32(base, s.scene + kSceneNameWord) == kMirroredViewModels;
      d.cull = VkCull(turned ? 6u : 2u);  // 0x822E6CD8 2 (viewmodel_flip.cpp's turn in the mirrored scene)
      d.blended_cull = 1;
      d.world_blend = 1;
      if (!d.texture || (two && !d.blend_light)) {
        left_out["(oldclasses) a cdWater node left out: a texture it names isn't drawable"]++;
        continue;
      }
      left_out[two ? "(oldclasses: cdWater drawn with two textures, 0x8200CC90, the intended scroll)"
                   : "(oldclasses: cdWater drawn with one texture, 0x8200CD48, the intended scroll)"]++;
#if defined(NGL_VK_BLEND_ALPHA_DEPTH)
      if (d.blend == NGL_VK_BLEND_ALPHA_DEPTH) left_out["(oldclasses: of those, writing depth as its list does)"]++;
#endif
    }
#else
    if (s.old_class == kOldWater) {
      left_out["(oldclasses) a cdWater node left out: this ngl_vk has no world_blend or blended_cull"]++;
      continue;
    }
#endif
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12: cdFlag as its Render 0x820D8380 sets the device (oldclasses::FlagConstantsOf's
    // note): ALPHABLENDENABLE 0, ALPHATESTENABLE 1, ALPHAFUNC 6 (GEQUAL), ALPHAREF 128 (x 0x3B808081), the cull 2 when
    // material +0x14 is 1, else 0 (FlagCullMode), stage 0 = material +0x10 wrapped (0x8213EB90, 0x820D0E98(0, 0)), the
    // pixel shader 0x82005FF8 (t x o1) through color_twice, unfogged, unlit by ngl_vk (the shade is the corners').
    // Its AddNode puts it in the opaque list: drawn there with the list's depth state, so a scene drawing that list
    // without a depth test or depth write is left out (counted), as cdAirplaneMetal. cod3mp's Render 0x820EA470 sets
    // the same state ([clock-effects-audit] 2026-12-22: oldclasses::FlagProgram's note).
#if defined(NGL_VK_COLOR_TWICE) && defined(NGL_VK_DRAW_CUT) && defined(NGL_VK_DRAW_ADDRESS)
    if (s.old_class == kOldFlag) {
      const uint32_t own = FieldEnd::IsReadable(material + 0x13) ? g::ReadU32(base, material + 0x10) : 0;
      d.texture = IsTexture(base, own) ? TextureFor(base, own) : 0;
      if (!d.texture) {
        left_out["(oldclasses) a cdFlag node left out: its texture isn't drawable"]++;
        continue;
      }
      const bool scene_bytes = Pointer(s.scene) && FieldEnd::IsReadable(s.scene + oldclasses::kSceneDepthTest);
      if (!scene_bytes || *g::At(base, s.scene + oldclasses::kSceneDepthTest) == 0 || s.after_fog || s.decal ||
          *g::At(base, s.scene + oldclasses::kSceneDepthWrite) == 0) {
        left_out["(oldclasses) a cdFlag node left out: not in an opaque list drawn with depth test and write"]++;
        continue;
      }
      d.blend_texture = 0;
      d.blend_light = 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.float_color = 0;
      d.pair_sum = 0;
      d.world_blend = 0;
      d.wheel_mark = 0;
      d.metal_sum = 0;
      d.simple_fog = 0;
      d.color_twice = 1;
      d.blended_cull = 0;
      d.tint &= ~static_cast<uint32_t>(NGL_VK_TINT_ONE_SIDED | NGL_VK_TINT_OTHER_SIDE);
      d.cull = VkCull(FlagCullMode(base, s.scene, material));
      d.alpha = NGL_VK_ALPHA_TEST;
      d.blend = NGL_VK_BLEND_ALPHA;  // (unused: not blended)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_GEQUAL;
      d.alpha_test_ref = 128.0f * std::bit_cast<float>(0x3B808081u);
      d.alpha_test_flags = 0;
      d.address = NGL_VK_ADDRESS_TAG | (d.address & ~(NGL_VK_ADDRESS_TAG | (3u << NGL_VK_ADDRESS_AT_TEXTURE))) |
                  NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE;
      left_out["(oldclasses: cdFlag drawn, its vertex shader per corner)"]++;
    }
#endif
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: cdWheelMark as its Render sets the device
    // (oldclasses::WheelMarkMesh's note): blended as behind x color (NGL_VK_BLEND_PRODUCT), no depth written, cull
    // none, alpha test GREATER 0 (its alpha is always 1: always kept), stage 0 wrapped, unfogged; ngl_vk.h wheel_mark
    // does the pixel shader's arithmetic. Drawn in ngl_vk's blended part, after the opaque draws, in the game's own
    // order among the blended draws (batch 6: TakeScene moves the scene's marks and cdDecals to the end of its
    // opaque nodes, by the game's key). The game draws it at the end of the scene's opaque list (+0x334); the depth
    // test gives the same picture for every opaque surface drawn after it there unless the mark lies on that surface
    // (OLDCLASSES.md, Batch 6, item 1).
#if defined(NGL_VK_WHEEL_MARK)
    if (s.old_class == kOldWheelMark) {
      const uint32_t own = FieldEnd::IsReadable(material + oldclasses::kWheelTexture + 3)
                               ? g::ReadU32(base, material + oldclasses::kWheelTexture)
                               : 0;
      d.texture = IsTexture(base, own) ? TextureFor(base, own) : 0;
      d.blend_texture = d.blend_light = 0;
      d.blend_by_alpha = 0;
      d.lightmap = 0;
      d.env_texture = d.env_mask = d.normal_map = d.specular_map = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.light_once = 1;
      d.float_color = 0;
      d.pair_sum = 0;
      d.world_blend = 0;
      d.alpha = NGL_VK_ALPHA_BLEND;
      d.blend = NGL_VK_BLEND_PRODUCT;
#if defined(NGL_VK_DRAW_CUT)
      d.cut_func = NGL_VK_CUT_NONE;
      d.cut_ref = 0.0f;
      d.cut_flags = 0;
      d.alpha_test_func = NGL_VK_CUT_GREATER;  // 0x822E7208 4, ALPHAREF 0 (0x822E71A0)
      d.alpha_test_ref = 0.0f;
      d.alpha_test_flags = 0;
#endif
#if defined(NGL_VK_DRAW_ADDRESS)
      d.address = NGL_VK_ADDRESS_TAG | NGL_VK_ADDRESS_WRAP << NGL_VK_ADDRESS_AT_TEXTURE;
#endif
      d.cull = NGL_VK_CULL_NONE;  // 0x822E6CD8 0
      d.wheel_mark = 1;
      if (!d.texture) {
        left_out["(oldclasses) a cdWheelMark node left out: its texture isn't drawable"]++;
        continue;
      }
      left_out["(oldclasses: cdWheelMark drawn, its ring's strips multiplying what's behind)"]++;
    }
#else
    if (s.old_class == kOldWheelMark) {
      left_out["(oldclasses) a cdWheelMark node left out: this ngl_vk has no wheel_mark"]++;
      continue;
    }
#endif
    NoteDrawPlace(notes, base, draws.size(), surface, d);  // rn47z
    notes.NoteGameLit(draws.size(), game_lit_draw);  // fix A phase 1: its point light is the game's choice
    // [acct2-bro] 2026-11-13 rn84a: the foliage shader's draws take no moving point light (bit 1)
    notes.NotePlant(draws.size(), d, foliage && (REXCVAR_GET(cod3_debug_ngl_side_moving_lights_skip) & 1) != 0);
    // [acct2-bro] 2026-11-12 rn59c (debug: the flicker log with cod3_debug_ngl_side_watch): a skinned draw whose
    // color map is watched and whose model no object had the frame before (a soldier's other model set, which the
    // game takes for single frames at a hitch): how the native side draws it, its material's maps by name and its
    // pass (LogPassBinding, ProbePassShaders), once for each material. b26's run: that set has the bones, the place
    // and the skinned bounds of the usual one, yet it is darker for its frame, and no "soldiers' own fabric" draw
    // is counted on it; the game's own picture of such a frame shows no change (tn1, 3605).
    if (flicker_log && skinned && pose_watch::Fresh(object) && WatchedTextureName(base, samplers.color)) {
      static std::mutex mutex;
      static std::vector<uint32_t> said;
      bool first_time = false;
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (said.size() < 24 && std::find(said.begin(), said.end(), material) == said.end()) {
          said.push_back(material);
          first_time = true;
        }
      }
      if (first_time) {
        const auto own_name = [&](uint32_t texture) { return GameTexture(base, texture).Name("-"); };
        const char* kind = d.metal_cube     ? "metal"
                           : d.lens_cube    ? (d.lens_opaque == 1   ? "5931940F (eyes)"
                                               : d.lens_opaque == 2 ? "D464FD2E (scope)"  // [acct2-bro] defect E
                                                                    : "glass with a cube")
                           : d.env_texture  ? "shiny"
                           : d.fabric_mask  ? "fabric"
                           : d.noise_swatch ? "skin"
                           : d.normal_map   ? (d.specular_map ? "bumped with a specular map" : "bumped")
                           : d.lightmap     ? "lightmapped"
                                            : "plain";
        std::string maps;
        for (const TextureSlot& slot : TextureList(base, material)) {
          maps += (slot.number ? ", " : "") + SamplerParameter(base, slot.parameter).LogName() + " \"" +
                  own_name(slot.texture) + "\"";
        }
        const uint32_t model = Readable(object + 0x84) ? g::ReadU32(base, object + kObjectModel) : 0;
        const uint32_t technique = s.old_class ? 0 : g::ReadU32(base, s.node + 0x1C);
        char label[40];
        std::snprintf(label, sizeof label, "rn59c model %08X", model);
        REXLOG_INFO("cod3: ngl side: rn59c frame {}: object {:08X} model {:08X} surface {:08X} material {:08X} "
                    "technique {:08X} ({}), color map \"{}\": drawn as {}; normal map {}, specular map {}, fabric mask "
                    "{}, noise swatch {}, lit {}, shading {}, rows {}; light {:.3f} {:.3f} {:.3f}, ambient {:.3f} "
                    "{:.3f} {:.3f}; light: {}, sun: {}; maps: {}", frame, object, model, surface, material, technique,
                    technique ? TechniqueEffect(base, technique) : std::string(), own_name(samplers.color), kind,
                    static_cast<unsigned>(d.normal_map), static_cast<unsigned>(d.specular_map),
                    static_cast<unsigned>(d.fabric_mask), static_cast<unsigned>(d.noise_swatch),
                    static_cast<int>(d.lit), static_cast<int>(d.shading), static_cast<int>(d.irradiance_rows),
                    d.light_color[0], d.light_color[1], d.light_color[2], d.ambient[0], d.ambient[1], d.ambient[2],
                    light_source, sun_source, maps.empty() ? std::string("none read") : maps);
        LogPassBinding(base, pass_node, label);
        ProbePassShaders(base, pass_node, label);
      }
    }
    if (flicker_log) {  // [acct2-bro] 2026-11-12 rn57e: where this draw came from
      g_flicker_from.resize(draws.size());
      g_flicker_from.push_back({object, surface, s.node, Readable(object + 0x84) ? g::ReadU32(base, object + 0x80) : 0,
                                s.old_class ? 0 : g::ReadU32(base, s.node + 0x1C), light_source, sun_source,
                                s.old_class != kNotOld});
      g_flicker_from.back().front = camera->front;  // tr8 aba: the weapon lane's draws
      if (REXCVAR_GET(cod3_debug_flicker_trace) > 0) {  // flicker1130: the game's own set, read as native draws
        g_flicker_from.back().game_set = ObjectLightSet(base, object);
        g_flicker_from.back().set_digest = SetDigest(base, g_flicker_from.back().game_set);
      }
      if (trace2_on) {  // [rexglue-native thread2] 2026-12-01 tr2: the draw's view, depth, edge, LOD and soldier
        const auto order = census.scene_order.find(s.scene);
        trace2::From(base, order != census.scene_order.end() ? order->second : -1, s.scene, object, surface, d,
                     g_flicker_from.back());
      }
    }
    lap.To(12);  // [acct2-bro] 2026-11-13 rn76a: the push and after
#if defined(NGL_VK_COD3_WATER)
    // [acct2-bro] 2026-11-13 rn86b: the water is appended after the loop (cod3_debug_ngl_side_water_late). The notes
    // made above at this index are forgotten (the flicker log's are taken by the next draw appended here) and made
    // again for the water when it is appended.
    if (water_draw && REXCVAR_GET(cod3_debug_ngl_side_water_late)) {  // rn86d: any water mode
      part.late_water.push_back(
          LateWater{d, surface, flicker_log && !g_flicker_from.empty() ? g_flicker_from.back() : FlickerFrom{}});
      left_out["(of those, rn86b: water held to be drawn after the other solids)"]++;
      prim_note.Submitted();
      notes.ForgetFrom(draws.size());
      continue;
    }
#endif
#if defined(NGL_VK_BLEND_DECAL)
    // [rexglue-native stlo 2026-11-16] a surface of the scene's decal list, drawn as the game's scene render draws that list: after
    // the opaque surfaces (ngl_vk's blended part, in the order given), pulled toward the eye, red, green and blue only;
    // cut out or not as it would be (decal_alpha); blended and writing depth as its pass does (below).
    if (s.decal) {
      const int decal_light = REXCVAR_GET(cod3_debug_ngl_side_decal_light);  // [rexglue-native stlo 2026-11-16] debug, off by default
      const bool decal_trace_on = !g_quiet && REXCVAR_GET(cod3_debug_ngl_side_decal_trace) > 0;  // [rexglue-native stlo 2026-11-17]
      // [rexglue-native stlo 2026-11-17] lit as the world's lightmapped surfaces are (s11a/s11c): a cut-out one that no sun reached (lit 0) gets
      // the world's light from the frame's sun; a blended one with a world-light scale but no light (it vanished) the
      // lightmap alone. decal_light 3: as its own path left it (before 2026-11-17); 4: the world's light for both.
      if (d.shading == NGL_VK_SHADE_LIGHTMAP && !d.lit && (decal_light == 0 || decal_light == 4)) {
        if ((d.alpha != NGL_VK_ALPHA_BLEND || decal_light == 4) && other_sun.ok) {
          WorldLight(base, d, other_sun, samplers.lightmap, samplers.color);
          left_out["(of those, from the scenes' decal lists, given the world's light)"]++;
        }
      }
      // [rexglue-native stlo 2026-11-17] a blended one by its own path again (s12d's papers' look); 5: the lightmap alone (patch6's)
      if (decal_light == 5 && d.alpha == NGL_VK_ALPHA_BLEND && !d.lit) d.lightmap_scale = 0.0f;
      const int decal_bright = REXCVAR_GET(cod3_debug_ngl_side_decal_bright);  // [rexglue-native stlo 2026-11-17] debug, 0 off
      if (decal_bright > 0 && d.lit && d.lightmap_scale > 0.0f)
        d.lightmap_scale *= static_cast<float>(decal_bright) / 100.0f;
      // [rexglue-native stlo 2026-11-17] the game's depth bias for this list (0x8214F770 sets DepthBias = *0x825B30BC and SlopeScaleDepthBias =
      // *0x825B30B8 around it; nothing else reads or writes them; s13a: 0.0001 and 0.5). Native depth is near 0 (LESS_OR_EQUAL,
      // cleared to 1) and the game's positive bias pulls its decals toward the eye (s13: drawn on native's depth as read,
      // the papers went behind the crate top), so it goes in turned: -bias in depth units (x 2^24, D32_SFLOAT's step at
      // depths 0.5 to 1, where the scene lies) and -slope, through ngl_vk's decal pipelines (no change to the projection)
      {
#if defined(COD3_MP)
        // [acct2-bro] 2026-11-22: cod3mp keeps these globals elsewhere (0x825B30BC/B8 are the campaign's; read there,
        // tests/test_multiplayer_build fails and MP would read another variable): the values the campaign's hold
        // (s13a), as MP's engine sets the same list up, until MP's own addresses are looked up (COD3_ADDR then)
        const float bias = 0.0001f, slope = 0.5f;
#else
        const float bias = g::ReadF32(base, 0x825B30BC), slope = g::ReadF32(base, 0x825B30B8);
#endif
        static std::atomic<bool> bias_said{false};
        if (!bias_said.exchange(true, std::memory_order_relaxed))
          REXLOG_INFO("cod3: ngl side: the decal list's depth bias {} (slope {})", bias, slope);
        const int decal_bias = REXCVAR_GET(cod3_debug_ngl_side_decal_bias);
        const bool usable = std::isfinite(bias) && std::fabs(bias) < 0.01f && std::isfinite(slope) && std::fabs(slope) < 64.0f;
        // [rexglue-native thread2] 2026-11-24 rz: reversed (cod3_native_reversed_depth), native depth runs as the
        // game's (toward the eye is up), so the game's bias goes in unturned, and the fixed step is +1. Mode 3's
        // bias x 2^24 is then what the SDK's own backend sets for this list on its float depth (stlo patch17's
        // note), up to the world's WorldShare()
        const bool reversed_depth = ReversedDepth();
        const float turn = decal_bias == 2 || reversed_depth ? 1.0f : -1.0f;
#if defined(NGL_VK_DECAL_DEPTH_BIAS)
        const RendererTurn turn_to_set;
        if (decal_bias == 1 || !usable)
          ngl_vk_set_decal_depth_bias(reversed_depth ? 1.0f : -1.0f, 0.0f);
        else if (decal_bias == 0)  // [rexglue-native stlo 2026-11-17] patch17: the constant part by the projection (decaldepth)
          ngl_vk_set_decal_depth_bias(0.0f, turn * slope);
        else
          ngl_vk_set_decal_depth_bias(turn * bias * 16777216.0f, turn * slope);
#endif
        if (decal_bias == 0 && usable) {  // [rexglue-native stlo 2026-11-17] patch17
          part.decal_pull = std::sqrt(2.0f) * bias;
          if (!camera->reversed) part.decal_forward.push_back(draws.size());
          static std::atomic<bool> pull_said{false};
          if (!pull_said.exchange(true, std::memory_order_relaxed))
            REXLOG_INFO("cod3: ngl side: stlo patch17: the decal list pulled toward the eye by {} of the game's depth "
                        "(sqrt 2 x DepthBias {}), slope {}", part.decal_pull, bias, turn * slope);
        }
      }
      if (decal_light == 1) d.lightmap_scale = 0.0f;
      if (decal_light == 2) d.shading = NGL_VK_SHADE_UNLIT;
      // [rexglue-native stlo 2026-11-17] drawn as its pass's compiled state has the GPU draw it (decal_state 0): blended
      // by its alpha (SRC_ALPHA / 1-SRC_ALPHA: NGL_VK_BLEND_DECAL_ALPHA), or opaque (ONE / ZERO), cut out as before
      // (a natively blended one at one half, as the game's pixel shaders kill), writing depth when it does
      // (NGL_VK_BLEND_DECAL_DEPTH); a pass whose state isn't read, as before
      const StloPassState game_state =
          REXCVAR_GET(cod3_debug_ngl_side_decal_state) == 0 ? StloReadPassState(base, pass_node) : StloPassState{};
      const bool game_alpha_blend = game_state.blend_known && (game_state.blend & 0x1FFF) == 0x0706;
      const bool game_opaque = game_state.blend_known && (game_state.blend & 0x1FFF) == 0x0001;
      const bool game_z_write = game_state.depth_known && (game_state.depth & 4) != 0;
      const uint32_t native_alpha = d.alpha;
      bool routed = false;
      if (decal_light != 6 && game_alpha_blend) {
        d.decal_alpha = d.alpha == NGL_VK_ALPHA_BLEND ? static_cast<uint32_t>(NGL_VK_ALPHA_OPAQUE) : d.alpha;
        d.alpha = NGL_VK_ALPHA_BLEND;
        d.blend = NGL_VK_BLEND_DECAL_ALPHA;
        routed = true;
        left_out["(of those, from the scenes' decal lists, blended as their pass blends them)"]++;
      } else if (decal_light != 6 && game_opaque) {
        d.decal_alpha = d.alpha == NGL_VK_ALPHA_BLEND ? static_cast<uint32_t>(NGL_VK_ALPHA_TEST) : d.alpha;
        d.alpha = NGL_VK_ALPHA_BLEND;
#if defined(NGL_VK_BLEND_DECAL_DEPTH)
        d.blend = game_z_write ? NGL_VK_BLEND_DECAL_DEPTH : NGL_VK_BLEND_DECAL;
#else
        d.blend = NGL_VK_BLEND_DECAL;
#endif
        routed = true;
        left_out[game_z_write ? "(of those, from the scenes' decal lists, opaque and writing depth as their pass)"
                              : "(of those, from the scenes' decal lists, opaque as their pass)"]++;
      }
      if (decal_trace_on && game_state.read) {  // [rexglue-native stlo 2026-11-17] (debug) once per material
        static std::unordered_set<uint32_t> states_said;  // (the frame's builder only)
        if (states_said.size() < 40 && states_said.insert(material).second) {
          std::string words;
          char item[16];
          for (uint32_t i = 12; i < 32; ++i) {
            std::snprintf(item, sizeof item, " %08X", game_state.words[i]);
            words += item;
          }
          REXLOG_INFO("cod3: ngl side: stlo decal state, material {:08X} \"{}\": pass {:08X} compiled {:08X}: depth "
                      "control {} {:08X}, blend {} {:08X}, color control {} {:08X}, mode {} {:08X} (polygon offset "
                      "front {} back {}); native alpha {} -> blend {} decal_alpha {}{}; compiled +30:{}",
                      material, TextureOwnName(base, samplers.color), game_state.pass, game_state.compiled,
                      game_state.depth_known ? "read" : "not read", game_state.depth,
                      game_state.blend_known ? "read" : "not read", game_state.blend,
                      game_state.color_known ? "read" : "not read", game_state.color,
                      game_state.mode_known ? "read" : "not read", game_state.mode, (game_state.mode >> 11) & 1,
                      (game_state.mode >> 12) & 1, native_alpha, static_cast<unsigned>(d.blend),
                      static_cast<unsigned>(d.decal_alpha), routed ? "" : " (as before)", words);  // [rexglue-native stlo 2026-11-17]
        }
      }
      if (!routed && d.alpha != NGL_VK_ALPHA_BLEND && decal_light != 6) {  // [rexglue-native stlo 2026-11-17] 6: left in the opaque pass (a probe)
        d.decal_alpha = d.alpha;
        d.alpha = NGL_VK_ALPHA_BLEND;
        d.blend = NGL_VK_BLEND_DECAL;
        left_out["(of those, from the scenes' decal lists, drawn after the opaque ones)"]++;
#if defined(NGL_VK_BLEND_DECAL_ALPHA)
      } else if (!routed && d.blend == NGL_VK_BLEND_ALPHA) {  // [rexglue-native stlo 2026-11-16] blended ones pulled toward the eye too
        d.blend = NGL_VK_BLEND_DECAL_ALPHA;
        left_out["(of those, from the scenes' decal lists, blended, pulled toward the eye)"]++;
#endif
      }
      static std::atomic<int> decal_traced{0};  // [rexglue-native stlo 2026-11-16] cod3_debug_ngl_side_decal_trace
      const int decal_trace = REXCVAR_GET(cod3_debug_ngl_side_decal_trace);
      if (!g_quiet && (decal_trace > 0 || REXCVAR_GET(cod3_debug_ngl_side_decal_shot))) {  // [rexglue-native stlo 2026-11-17] (debug)
        StloNote& note = t_stlo_notes[TextureOwnName(base, samplers.color)];
        ++note.count;
        note.material = material;
        note.blend = d.blend;
        note.alpha = d.decal_alpha;
        note.lit = d.lit;
        if (note.count <= 6 && Pointer(surface) && Readable(surface + 12)) {  // [rexglue-native stlo 2026-11-17] patch17: where on screen
          const float middle[3] = {g::ReadF32(base, surface), g::ReadF32(base, surface + 4), g::ReadF32(base, surface + 8)};
          float place[4] = {0.0f, 0.0f, 0.0f, 1.0f}, clip[4] = {};
          for (int i = 0; i < 3; ++i)
            place[i] = middle[0] * d.world[i] + middle[1] * d.world[4 + i] + middle[2] * d.world[8 + i] + d.world[12 + i];
          for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) clip[c] += place[r] * d.view_projection[4 * r + c];
          if (clip[3] > 0.01f && std::isfinite(clip[0] + clip[1])) {
            char at[48];
            std::snprintf(at, sizeof at, " %.0f,%.0f", (clip[0] / clip[3] + 1.0f) * 640.0f,
                          (1.0f - clip[1] / clip[3]) * 360.0f);
            note.places += at;
          }
        }
      }
      if (REXCVAR_GET(cod3_debug_ngl_side_decal_watch) && frame >= kWatchFrom && IsTexture(base, samplers.color)) {
        uint32_t fetch[6];  // [rexglue-native stlo 2026-11-17] (debug) the host-draw log watches this color map too
        if (ReadFetch(base, g::ReadU32(base, samplers.color + kTextureDirect3D), fetch) &&
            KeepWatchedDiffuse(TexturePage(fetch[1]))) {
          REXLOG_INFO("cod3: ngl side: stlo decal watch: texture page {:08X} is \"{}\" (material {:08X}, frame {})",
                      TexturePage(fetch[1]), TextureOwnName(base, samplers.color), material, frame);
        }
      }
      if (decal_trace > 0 && decal_traced.load(std::memory_order_relaxed) < decal_trace &&
          decal_traced.fetch_add(1, std::memory_order_relaxed) < decal_trace)
        REXLOG_INFO("cod3: ngl side: decal list draw: surface {:08X} material {:08X} at {:.1f} {:.1f} {:.1f}; shading {}, "
                    "lit {}, alpha {} (decal_alpha {}), blend {}, texture {}, lightmap {} (scale {:.3f}, up {:.2f}), "
                    "tint {:08X}, light {:.2f} {:.2f} {:.2f}, ambient {:.2f} {:.2f} {:.2f}", surface, material, d.world[12], d.world[13],
                    d.world[14], static_cast<unsigned>(d.shading), static_cast<unsigned>(d.lit),
                    static_cast<unsigned>(d.alpha), static_cast<unsigned>(d.decal_alpha),
                    static_cast<unsigned>(d.blend), static_cast<unsigned>(d.texture),
                    static_cast<unsigned>(d.lightmap), d.lightmap_scale, d.lightmap_up, static_cast<unsigned>(d.tint),
                    d.light_color[0], d.light_color[1], d.light_color[2], d.ambient[0], d.ambient[1], d.ambient[2]);
      if (decal_trace > 0) {  // [rexglue-native stlo 2026-11-17] the decal materials' samplers (names, textures, formats), their textures saved
        static std::unordered_set<uint32_t> decal_materials_shown;
        if (decal_materials_shown.size() < static_cast<size_t>(std::min(decal_trace, 24)) &&
            decal_materials_shown.insert(material).second) {
          ShowSamplers(base, material, 0, false, true);
          REXLOG_INFO("cod3: ngl side: decal list material {:08X}: color map {:08X} \"{}\", lightmap {:08X}",  // [rexglue-native stlo 2026-11-17]
                      material, samplers.color, TextureOwnName(base, samplers.color), samplers.lightmap);
          LogPassBinding(base, pass_node, "stlo decal");  // [rexglue-native stlo 2026-11-17] the game's pass for it
        }
      }
    }
#endif
#if defined(NGL_VK_GAME_BUMP_FRAME)
    // [acct2-bro] 2026-11-21 rn101: the game's own normal map frame (ngl_vk.h game_bump_frame) for every per-pixel
    // model (a normal map and the nine rows). CDBAC6026B525050 and its kin (the arms, heads and skin, 3949D29E09A78AA1
    // too, the helmets, the bodies, the props, the Thompson) build exactly it; the guns' metal and the K98 the same
    // from the corners' tangent; the uniforms (3BA30872B3955C23, 21168F53BCF9D156, by the exact inverse), the
    // vehicles' parts and the detail metal (frames from the corners) bend the green the same way: x182's bs182,
    // Saint-Lo's whole picture, d 4.64 as before, 4.44 with the first group alone, 4.17 with all.
    d.game_bump_frame =
        REXCVAR_GET(cod3_debug_ngl_side_bump_frame) && d.normal_map && d.irradiance_rows == 9 ? 1u : 0u;
#endif
#if defined(NGL_VK_CAMO)
    // [acct2-bro] 2026-11-22 Camo lane: the first-person gun's own surfaces (the front scene's rigid ones; the arms
    // and sleeves are skinned) take the camo chosen for that player and the gun in hand (ngl_camo.h); opaque ones
    // only (ngl_vk.h camo_texture). Nothing chosen (the default) or anything unreadable: the draw as before.
    if (camera->front && !skinned && d.alpha == NGL_VK_ALPHA_OPAQUE)
      CamoLayer(base, s.scene, frame, samplers.color, d);  // the color map names the gun (CamoGunKey)
    // [camo converter] 2026-12-22 The gloves: the first-person arms (front scene, skinned) make way for the arms this
    // player chose in F2 for the gun in hand (ngl_gloves.h). Nobody chose any (the default) or they aren't ready: the
    // game's draw as before.
    if (camera->front && skinned && cod3::ngl_gloves::AnyoneWearsArms()) {
      const RendererTurn turn;  // it makes the arms' textures and corners
      const FrontSceneArms arms(base, object);
      const size_t room = kMaxDraws > draws.size() ? kMaxDraws - draws.size() : 0;
      if (cod3::ngl_gloves::DrawInstead(CamoPlayer(base, s.scene), arms.Surface(TextureOwnName(base, samplers.color)),
                                        arms, d, room, &draws)) {
        prim_note.Submitted();
        continue;
      }
    }
#endif
    // [rexglue-native thread2 useglow] 2026-12-07: the p_objective pulse (ObjectiveGlow), on whichever look took the draw
    if (ObjectiveGlow(base, pass_node, s.scene, d)) left_out["(of those, useglow: the objective models' pulse: 612A0228)"]++;
    if (REXCVAR_GET(cod3_debug_ngl_side_fallback_log) && !fabric_read && !d.metal_cube && !d.vehicle_bumped &&
        !d.cod3_water && !d.lens_cube && !d.water_cube && !d.world_tables)
      LogPlainFallback(base, pass_node, material, d);
    // [rexglue-native thread2 helper fuelplnt] 2026-12-08: a lit surface whose object the game's shadow scenes don't
    // take in this frame casts no sun shadow, as in the game (a static map prop: the lamp post on mp_fuel)
    if (caster_places && d.shading == NGL_VK_SHADE_LIGHT) {
      CasterPlace place;
      if (!CasterPlaceOf(base, s.node, place) || !caster_places->count(place)) d.shadow_caster = kNotGameCaster;
    }
#if defined(NGL_VK_LOD_DITHER)
    // [rexglue-native thread2 vmalign] 2026-12-07 part B (1), (3), (4): the draw's crossfade and eased model light,
    // and a tessellated net's second level (appended right after it, with its notes)
    ngl_vk_mesh_draw tess_partner;
    bool tess_two = false;
    if (fadewire::Any()) {
      fadewire::AtDraw(base, object, surface, skinned, camera->front, s.decal, water_draw, game_lit_draw, d,
                       draws.size());
      tess_two = fadewire::Tess(base, surface, shape, d, &tess_partner);
    }
#endif
    draws.push_back(d);
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: cdSimpleAlpha's Render draws twice when its
    // pre-pass is on (0x820D612C, then 0x820D627C): the draw just added becomes the depth-only pre-pass (ZWRITEENABLE
    // 1, COLORWRITEENABLE 0, alpha test GREATER its reference, its pixel shader saturate(t): the 0.5 corners), and the
    // main pass follows it. No room for the second: neither is drawn.
#if defined(NGL_VK_BLEND_DEPTH_ONLY) && defined(NGL_VK_DRAW_CUT)
    if (s.old_class == kOldSimpleAlpha && alpha_prepass_corners) {
      if (draws.size() >= kMaxDraws) {
        draws.pop_back();
        left_out["(oldclasses) a cdSimpleAlpha node left out: no room for its two passes"]++;
        continue;
      }
      const ngl_vk_mesh_draw main_pass = draws.back();
      ngl_vk_mesh_draw& pre_pass = draws.back();
      pre_pass.corners = alpha_prepass_corners;
      pre_pass.blend = NGL_VK_BLEND_DEPTH_ONLY;
      pre_pass.alpha_test_func = NGL_VK_CUT_GREATER;  // 0x820D6008: ALPHAFUNC 4; 0x820D6014: ALPHAREF
      pre_pass.alpha_test_ref = static_cast<float>(alpha_state.ref) * std::bit_cast<float>(0x3B808081u);
      NoteDrawPlace(notes, base, draws.size(), surface, main_pass);
      notes.NoteGameLit(draws.size(), false);
      draws.push_back(main_pass);
    }
#endif
#if defined(NGL_VK_LOD_DITHER)
    if (tess_two && draws.size() < kMaxDraws) {
      NoteDrawPlace(notes, base, draws.size(), surface, tess_partner);
      notes.NoteGameLit(draws.size(), game_lit_draw);
      draws.push_back(tess_partner);
    }
#endif
    if (left_out.on()) {
      char in_scene[96];  // which scenes the draws come from, in what order, to which target
      const auto order = census.scene_order.find(s.scene);
      std::snprintf(in_scene, sizeof in_scene, "(drawn in scene %08X: order %d target %08X near %.2f%s%s)", s.scene,
                    order != census.scene_order.end() ? order->second : -1,
                    g::ReadU32(base, s.scene + kSceneColorTarget), NearPlane(base, s.scene),
                    s.scene == world_scene ? " world" : "", skinned ? " skinned" : "");
      left_out[in_scene]++;
    }
    if (world_lit && samplers.color_b && d.alpha == NGL_VK_ALPHA_OPAQUE && d.lightmap_scale > 0.0f &&
        REXCVAR_GET(cod3_debug_ngl_side_world_second_layer) && draws.size() < kMaxDraws) {
      // side195: the terrain's second layer, drawn again over the first by its corners' weight
      std::string why_b;
      const uint32_t mesh_b = MeshFor(base, surface, why_b, true);
      const uint32_t texture_b = mesh_b ? TextureFor(base, samplers.color_b) : 0;
      if (mesh_b && texture_b) {
        ngl_vk_mesh_draw b = d;
        b.mesh = mesh_b;
        b.texture = texture_b;
#if defined(NGL_VK_WORLD_NORMAL_MAP)
        b.world_normal_map = 0;  // [acct2-bro] 2026-11-12 rn56a: layer A's normal map is not layer B's (its own: later)
#endif
#if defined(NGL_VK_WORLD_BUMP)
        b.world_bump_scale = 0.0f;  // [acct2-bro] 2026-11-12 rn56a
#endif
        b.alpha = NGL_VK_ALPHA_BLEND;
        b.blend = NGL_VK_BLEND_ALPHA;
        b.corner_alpha = 1;
        NoteDrawPlace(notes, base, draws.size(), surface, b);  // rn47z
        draws.push_back(b);
        left_out["(of those, with their second layer mixed in by their corners' weight)"]++;
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 6) {
          Geometry geo_b;
          std::string unused_b;
          ReadGeometry(base, surface, geo_b, unused_b);
          float u[3] = {}, v[3] = {};
          const uint32_t at = geo_b.vertices + geo_b.vertex_start * geo_b.stride;
          for (int k = 0; k < 3; ++k) VertexUv(base, at, geo_b, k, &u[k], &v[k]);
          REXLOG_INFO("cod3: ngl side: second layer of surface {:08X} (material {:08X}): stride {}, coordinates at "
                      "{} / {} / {}, color at {}; first corner ({:.3f}, {:.3f}) / ({:.3f}, {:.3f}) / ({:.3f}, "
                      "{:.3f}), weight {}", surface, material, geo_b.stride, geo_b.uv[0], geo_b.uv[1], geo_b.uv[2],
                      geo_b.color, u[0], v[0], u[1], v[1], u[2], v[2], SecondLayerWeight(base, at, geo_b) >> 24);
        }
      } else {
        left_out["second layer left out: " + (mesh_b ? std::string("its texture isn't drawable") : why_b)]++;
      }
    }
    // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 2: cdWorld's dynamic-light passes (0x820E6070; cod3mp 0x820F80B0), drawn
    // right after the node's own draw as the game draws them: ALPHATESTENABLE 1, ALPHAFUNC 4 (GREATER), ALPHAREF 0;
    // blending on, BLENDOP add, SRCBLEND 6 (SRC_ALPHA), DESTBLEND 1 (ONE): NGL_VK_BLEND_ADD; the "dynamiclight"
    // texture on stages 0-3, each clamped to the edge in u, v and w (0x820E5138(stage, 2)); the cull left as the
    // node's draw set it (0x822E6CD8 0: none); the depth state the scene's. No fog (the pixel shaders read none). The
    // pixel shaders fetch the texture as 3D at w = 0, clamped: slice 0, so a 2D texture is the same; any other
    // dimension is left out (counted). The lights are this view's own (WorldLightsOf), read at take time.
    // blendclamp: the second light's fetch (the blend texture) is clamped only where ngl_vk honors CLAMP there
    // (NGL_VK_ADDRESS_BLEND_CLAMP); an ngl_vk without it would repeat it, so the passes are then not drawn.
#if defined(NGL_VK_ADDRESS_BLEND_CLAMP)
    constexpr bool kBlendClampHonored = true;
#else
    constexpr bool kBlendClampHonored = false;
#endif
    // oldclasses batch 4: cdWorldBlend's passes (0x820E4B80 [0x820F6BC0], after its base draw) are the same: the
    // same light loop and gate (its stack byte at the caller's sp - 120 too), the same states (ALPHATESTENABLE 1,
    // ALPHAFUNC 4, ALPHAREF 0, blend on, add, SRC_ALPHA, ONE; stages 0-3 clamped), the same pass plan (its tables
    // 0x8290A714 / 0x8290A6FC, indexed n - 1 for one pass, n - 3 twice for two), its own "dynamiclight" pointer, and
    // its two-light vertex shader's second light without the in-front test (WorldLightCorner)
    const bool world_blend_lights = s.old_class == kOldWorldBlend;
    if ((s.old_class == kOldWorld || world_blend_lights) && REXCVAR_GET(cod3_native_world_dynamic_lights) &&
        !kBlendClampHonored) {
      left_out["(oldclasses) cdWorld's dynamic lights left out: this ngl_vk doesn't clamp the second texture"]++;
    }
    if ((s.old_class == kOldWorld || world_blend_lights) && REXCVAR_GET(cod3_native_world_dynamic_lights) &&
        kBlendClampHonored && draws.size() < kMaxDraws) {
      oldclasses::WorldLight lights[oldclasses::kWorldLightsMost];
      std::string why_l;
      const int gate = WorldLightGates::Shared().Find(base, p16::Want(frame), s.scene, object, surface);
      const int n = oldclasses::WorldLightsOf(base, s.scene, object, lights, why_l, gate, world_blend_lights);
      uint32_t light_texture = 0;
      if (n > 0) {
        const uint32_t pointer =
            world_blend_lights ? oldclasses::kWorldBlendLightTexture : oldclasses::kDynamicLightTexture;
        const uint32_t texture = FieldEnd::IsReadable(pointer + 3) ? g::ReadU32(base, pointer) : 0;
        uint32_t fetch[6];
        if (!IsTexture(base, texture)) {
          why_l = "the game hasn't looked up its \"dynamiclight\" texture yet";
        } else if (!ReadFetch(base, g::ReadU32(base, texture + kTextureDirect3D), fetch) ||
                   ((fetch[5] >> 9) & 3) != 1) {
          why_l = "its \"dynamiclight\" texture isn't a 2D texture";
        } else {
          light_texture = TextureFor(base, texture);
          if (!light_texture) why_l = "its \"dynamiclight\" texture isn't drawable";
        }
      }
      const uint32_t light_corners =
          light_texture ? oldclasses::WorldLightCorners(base, surface, geo, shape, lights,
                                                        oldclasses::WorldLightsAPass(n), why_l, world_blend_lights)
                        : 0;
      if (n < 0 || (n > 0 && !light_corners)) {
        left_out[(world_blend_lights ? "(oldclasses) cdWorldBlend's dynamic lights left out: "
                                     : "(oldclasses) cdWorld's dynamic lights left out: ") + why_l]++;
      } else if (n > 0) {
        for (int pass = 0; pass < oldclasses::WorldLightPasses(n) && draws.size() < kMaxDraws; ++pass) {
          ngl_vk_mesh_draw l{};
          l.mesh = d.mesh;
          l.corners = light_corners;
          l.index_count = d.index_count;
          std::memcpy(l.world, d.world, sizeof l.world);
          std::memcpy(l.view_projection, d.view_projection, sizeof l.view_projection);
          l.scissor_x = d.scissor_x;
          l.scissor_y = d.scissor_y;
          l.scissor_width = d.scissor_width;
          l.scissor_height = d.scissor_height;
          l.tint = d.tint;
          l.texture = light_texture;
          l.blend_texture = light_texture;  // the second light's, at the lightmap coordinates
          l.shading = NGL_VK_SHADE_UNLIT;
          l.alpha = NGL_VK_ALPHA_BLEND;
          l.blend = NGL_VK_BLEND_ADD;
          l.cull = NGL_VK_CULL_NONE;
          l.pair_sum = 1;
          l.shadow_caster = kNotGameCaster;
#if defined(NGL_VK_DRAW_CUT)
          l.alpha_test_func = NGL_VK_CUT_GREATER;
          l.alpha_test_ref = 0.0f;
#endif
#if defined(NGL_VK_DRAW_ADDRESS)
          l.address = NGL_VK_ADDRESS_TAG | NGL_VK_ADDRESS_CLAMP << NGL_VK_ADDRESS_AT_TEXTURE |
                      NGL_VK_ADDRESS_CLAMP << NGL_VK_ADDRESS_AT_BLEND_TEXTURE;
#endif
#if defined(NGL_VK_LOD_DITHER)
          l.lod_dither = d.lod_dither;  // the node's crossfade, if it has one, on its light too
          l.lod_alpha = d.lod_alpha;
#endif
          NoteDrawPlace(notes, base, draws.size(), surface, l);
          draws.push_back(l);
        }
        left_out[world_blend_lights
                     ? (n > 2 ? "(oldclasses: cdWorldBlend nodes with three or four dynamic lights: two passes)"
                              : "(oldclasses: cdWorldBlend nodes with one or two dynamic lights: one pass)")
                     : (n > 2 ? "(oldclasses: cdWorld nodes with three or four dynamic lights: two passes)"
                              : "(oldclasses: cdWorld nodes with one or two dynamic lights: one pass)")]++;
      }
    }
    if (draws.size() >= kMaxDraws) break;
  }
}

void SolidDraws(uint8_t* base, uint64_t frame, const Census& census, std::vector<ngl_vk_mesh_draw>& draws) {
  staleblock::Line(frame);  // [thread2 staleblock] debug
  const size_t first = draws.size();
#if defined(NGL_VK_ADD_COLOR)
  // [rexglue-native thread2 useglow] 2026-12-07: ngl_vk reads add_color only when told (every draw here starts zeroed or
  // as a copy of one that did, and ObjectiveGlow is the only writer)
  ngl_vk_set_add_color_on(REXCVAR_GET(cod3_native_objective_glow) ? 1 : 0);
#endif
  decaldepth::t_pull = 0.0f;  // [rexglue-native stlo 2026-11-17] patch17: set by the solids' decal list
  decaldepth::t_forward.clear();
  draws.reserve(first + census.solids.size() + census.trees.size());
  depthprobe::BeginViews();  // [rexglue-native thread2] 2026-11-24: this frame's world views, for the corona probes
  g_split_cameras.count = 0;  // [thread2 ssview] 2026-12-08: and each split-screen player's camera (none: one view)
  farfade::Begin();  // [acct2-bro] 2026-11-28 proven1128 (2): and for the far fade
#if defined(NGL_VK_LOD_DITHER)
  fadewire::BeginFrame(frame);  // [rexglue-native thread2 vmalign] 2026-12-07 part B: settings, render instant
#endif
  worldband::Begin();  // [acct2-bro] 2026-11-28 proven1128 (5): the front scenes, the world's depth's way
  // [acct2-bro] 2026-11-12 rn57d: and with the flicker log on, for its lines (the frame's own line stays as it was)
  const bool flicker_log = REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0;
  Reasons left_out(!g_quiet || g_live_shot || flicker_log);  // rn42t: and the live frames saved (debug only)
  if (flicker_log) g_flicker_from.assign(draws.size(), FlickerFrom{});  // rn57e: none for the draws before these
  // [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2): the frame's views, LOD tables and soldiers
  const bool trace2_on = flicker_log && trace2::On();
  if (trace2_on) trace2::BeginFrame(base, census);
  const bool blended_only = REXCVAR_GET(cod3_debug_ngl_side_unlit_blended_only);  // rn57j
  const bool from_game = ModelLightFromGame();
  const bool common_sun = REXCVAR_GET(cod3_debug_ngl_side_common_sun) && g_common_sun.ok;
  SceneCameras scene_cameras(base, frame, census.solids, left_out);
  const uint32_t world_scene = scene_cameras.world_scene();
  // [rexglue-native thread2 helper fuelplnt] 2026-12-08: the game's own sun shadow casters (kNotGameCaster)
  const bool game_casters = REXCVAR_GET(cod3_native_game_casters);
  const std::unordered_set<CasterPlace, CasterPlaceHash>* caster_places =
      game_casters ? &GameCasterPlaces(base, census, world_scene) : nullptr;
  LogCount::CountFromNow(flicker_log);  // the take lines' totals
  // cod3_debug_ngl_side is read once: what is counted for its lines and the number of solid threads go together
  const bool debug_log = REXCVAR_GET(cod3_debug_ngl_side);
  ImpactMarkLog::Shared().CountFromNow(debug_log);
  // fix A phase 1: the views' inputs, filled as they come; tr8 dual: also beside "old" (the port's inputs)
  takelight::BeginTake(base, world_scene, from_game || tr8::dual::On());
  // fix A phase A2: the kept sun record before each solid's fill (the game's draw order) and the fill's surfaces
  if (from_game) takepass::BeginTake(base, census.solids, g_list_sends.load(std::memory_order_relaxed));
  farfade::t_far = world_scene ? FarPlane(base, world_scene) : 0.0f;  // [acct2-bro] 2026-11-28 proven1128 (2)
  {  // side223
    bool reversed = false;
    g_world_camera.ok = world_scene && SceneCamera(base, world_scene, g_world_camera.view_projection, &reversed);
  }
  worldband::NoteWorld(g_world_camera.ok ? g_world_camera.view_projection : nullptr);  // proven1128 (5)
  g_world_depth = WorldDepthOf(base, world_scene);  // side125: for the depth of field's distances
  if (g_world_depth.ok) g_world_depth.reversed = DepthAt(g_world_depth, 1000.0f) < DepthAt(g_world_depth, 10.0f);
  const bool laps_on = REXCVAR_GET(cod3_debug_ngl_side_solid_laps);  // rn73b
  g_tail_spans.clear();  // oldclasses batch 11
  scene_cameras.ReadAll(census.solids);
  if (from_game) takelight::ReadViews(base, census.solids);
  SolidFrame solid_frame;
  solid_frame.base = base;
  solid_frame.frame = frame;
  solid_frame.census = &census;
  solid_frame.cameras = &scene_cameras;
  solid_frame.first_draw = first;
  solid_frame.from_game = from_game;
  solid_frame.common_sun = common_sun;
  solid_frame.flicker_log = flicker_log;
  solid_frame.debug_log = debug_log;
  solid_frame.trace2_on = trace2_on;
  solid_frame.blended_only = blended_only;
  solid_frame.laps_on = laps_on;
  solid_frame.caster_places = caster_places;
  g_solid_runs.Make(solid_frame, draws, g_draw_notes, left_out);
  if (!t_stlo_notes.empty()) {  // [rexglue-native stlo 2026-11-17] (debug) the saved frame's decal list
    std::string text;
    int all = 0;
    char item[160];
    for (const auto& [name, note] : t_stlo_notes) {
      all += note.count;
      std::snprintf(item, sizeof item, " | %s x%d (material %08X, blend %u, alpha %u, lit %u)", name.c_str(), note.count,
                    note.material, note.blend, note.alpha, note.lit);
      text += item;
      if (!note.places.empty()) text += " at" + note.places;  // [rexglue-native stlo 2026-11-17] patch17
    }
    REXLOG_INFO("cod3: ngl side: stlo decal list at frame {}: {} draws{}", frame, all, text);
    t_stlo_notes.clear();
  }
#if defined(NGL_VK_COD3_WATER)
  // [acct2-bro] 2026-11-13 rn86b: the held water, after the other solids
  for (const LateWater& w : g_solid_runs.held_water()) {
    if (draws.size() >= kMaxDraws) break;
    NoteDrawPlace(g_draw_notes, base, draws.size(), w.surface, w.draw);
    g_draw_notes.NotePlant(draws.size(), w.draw, false);
    if (flicker_log) {
      g_flicker_from.resize(draws.size());
      g_flicker_from.push_back(w.from);
    }
    draws.push_back(w.draw);
  }
#endif
#if defined(NGL_VK_LOD_DITHER)
  // [rexglue-native thread2 vmalign] 2026-12-07 part B (1): the fading things' outgoing levels, with their notes
  fadewire::Outgoing(draws, [&](size_t index, uint32_t surface, bool game_lit, const ngl_vk_mesh_draw& out) {
    NoteDrawPlace(g_draw_notes, base, index, surface, out);
    g_draw_notes.NoteGameLit(index, game_lit);
    if (flicker_log) g_flicker_from.resize(index + 1);
  });
#endif
  primcensus::EndFrame(frame);  // [rexglue-native thread2 helper tess] (debug)
  TreeDraws(base, census, draws, left_out);
  PickCommonSun();  // rn57k: for the next frame's draws
  if (census.far_solids) left_out["(of the surfaces, from the far lists)"] = census.far_solids;
  if (ImpactMarkLog::Shared().Frame(frame, census.impact_nodes)) {  // impactmark: im1
    plain_mesh::Tally::Shared().Write(frame);  // and the plain meshes' line, over the same frames
  }
  // oldclasses batch 3: the world dynamic lights' non-finite count, every 5 s of real time while they are on (0 too,
  // so a proof summary can require the line and its 0); and the kept gate bytes' table overflow
  if (REXCVAR_GET(cod3_native_world_dynamic_lights)) {
    static std::chrono::steady_clock::time_point said{};
    const auto now = std::chrono::steady_clock::now();
    if (said.time_since_epoch().count() == 0 || now - said >= std::chrono::seconds(5)) {
      said = now;
      REXLOG_INFO("cod3: ngl side: world dynamic lights: {} non-finite skipped (frame {}; gate bytes not kept, table "
                  "full: {})",
                  oldclasses::g_world_non_finite.load(std::memory_order_relaxed), frame,
                  WorldLightGates::Shared().WithoutRoom());
    }
  }
  if (census.decal_solids) left_out["(of the surfaces, from the decal lists)"] = census.decal_solids;  // [rexglue-native stlo 2026-11-16]
  {  // oldclasses batch 8 (TakeScene's note); batch 11: only the scenes TailDraws left as before
    int tail_handled = 0;
    const int after_water = TailDraws(draws, left_out, &tail_handled);
    if (after_water) {
      left_out["(oldclasses: nodes keyed after a cdWater node, drawn before it natively: under it they show through)"] =
          after_water;
    }
    if (tail_handled) {
      left_out["(oldclasses: nodes keyed after a cdWater node, drawn after it in the first half's tail)"] = tail_handled;
    }
  }
  if (census.far_trees) left_out["(far trees, left out)"] = census.far_trees;
  if (flicker_log) {  // rn57d
    g_flicker_reasons = left_out.counts();
    g_flicker_surfaces = static_cast<uint32_t>(census.solids.size());
    if (frame % 300 == 0) {  // rn57f: how many draws carry that other technique (a line each 300 frames)
      const auto other = g_flicker_reasons.find(kOtherTechnique);
      REXLOG_INFO("cod3: ngl side: rn57f frame {}: {} of the {} draws so far carry another technique than their "
                  "material names", frame, other == g_flicker_reasons.end() ? 0 : other->second, draws.size());
    }
  }
  if (!g_quiet || g_live_shot) {
    std::string reasons;
    for (const auto& [why, n] : left_out.counts())
      reasons += (reasons.empty() ? "" : ", ") + why + " x" + std::to_string(n);
    REXLOG_INFO("cod3: ngl side: frame {}: 3D: {} generic surfaces, {} drawn ({} meshes made so far); left out: {}",
                frame, census.solids.size(), draws.size() - first, g_meshes.size(), reasons.empty() ? "none" : reasons);
  }
}
#endif

}  // namespace
}  // namespace cod3::ngl_side
