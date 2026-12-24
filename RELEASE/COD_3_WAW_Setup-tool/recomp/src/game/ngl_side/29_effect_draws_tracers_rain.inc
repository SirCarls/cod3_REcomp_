// ngl_side/29_effect_draws_tracers_rain.inc: part 29 of 33 of ngl_side.cpp, 679 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

std::atomic<uint64_t> g_effect_fog_no_view{0};  // P16 #7: flushes fogged from another view's world (none of their own)
std::vector<ngl_vk_mesh_draw> EffectDraws(uint8_t* base, uint64_t frame, const ngl_vk_mesh_draw* fog_from,
                                          const std::vector<const ngl_vk_mesh_draw*>& fog_by_view) {
  std::vector<EffectDraw> effects;
  const uint64_t now = KeptListNow();  // [clocksweep] batch 2: this list's own when drawn after its render job
  // side223: the world camera the last frame was drawn with, which is the one these flushes were made with
  const WorldCamera before = g_world_camera_before;
  g_world_camera_before = g_world_camera;
  const bool current_camera = REXCVAR_GET(cod3_native_effects_current_camera) && g_world_camera.ok && before.ok;
  // [rexglue-native thread2 ssview] 2026-12-08 (cod3_native_split_view_state): and each split-screen player's, by the
  // player's part (a copy of four fixed records: no allocation)
  const SplitCameras views_before = g_split_cameras_before;
  g_split_cameras_before = g_split_cameras;
  const bool split_views = REXCVAR_GET(cod3_native_split_view_state) && g_split_cameras.count > 0;
  const bool split_current_camera = split_views && REXCVAR_GET(cod3_native_effects_current_camera);
  uint32_t moved = 0;
  uint32_t newer = 0, older = 0;  // rn42j: the kept flushes not drawn: of the list sent now or later, of earlier ones
  {
    std::lock_guard<std::mutex> lock(g_effect_mutex);
    for (const EffectDraw& e : g_effects) {
      if (e.list + 1 == now)
        effects.push_back(e);
      else if (e.list >= now)
        ++newer;
      else
        ++older;
    }
  }
  {  // [clocksweep] batch 2 dm4: this frame's flushes are its own list's only when it was drawn after its render job
    const bool own = g_frame_after_job.load(std::memory_order_relaxed);
    g_fx_same.store(own ? effects.size() : 0, std::memory_order_relaxed);
    g_fx_older.store(own ? 0 : effects.size(), std::memory_order_relaxed);
  }
  std::vector<ngl_vk_mesh_draw> draws;
  if (REXCVAR_GET(cod3_debug_ngl_side)) {
    // [acct2-bro] 2026-11-12 rn62a: how many frames are drawn without their list's effects while the game has some
    // (kept with the list sent now or later: they came after this list was counted). One thread draws a frame.
    static uint32_t frames = 0, with = 0, late = 0, none = 0, late_in_a_row = 0, longest = 0;
    ++frames;
    if (!effects.empty()) {
      ++with;
      late_in_a_row = 0;
    } else if (newer) {
      ++late;
      longest = std::max(longest, ++late_in_a_row);
    } else {
      ++none;
      late_in_a_row = 0;
    }
    if (frames == 600) {
      REXLOG_INFO("cod3: ngl side: rn62a effects over 600 frames (to frame {}): {} drawn with their list's, {} with "
                  "none though later ones were kept (the longest row {}), {} with none kept at all; "
                  "cod3_native_effects_whole_list {}", frame, with, late, longest, none,
                  REXCVAR_GET(cod3_native_effects_whole_list) ? "on" : "off");
      frames = with = late = none = late_in_a_row = longest = 0;
    }
  }
  if (effects.empty()) {
    if (g_live_shot)  // rn42j: a live frame saved with no effects of the last list
      REXLOG_INFO("cod3: ngl side: frame {}: effects: none of list {} kept ({} of the list sent now or later, {} "
                  "older)", frame, now - 1, newer, older);
    return draws;
  }
  if (!g_effect_mesh) {
    std::vector<float> corners(static_cast<size_t>(4 * kEffectMaxQuads) * NGL_VK_CORNER_FLOATS, 0.0f);
    std::vector<uint16_t> indices(6 * kEffectMaxQuads);
    for (uint32_t q = 0; q < kEffectMaxQuads; ++q) {
      for (uint32_t k = 0; k < 6; ++k) indices[6 * q + k] = static_cast<uint16_t>(4 * q + g_effect_pattern[k]);
    }
    g_effect_mesh = ngl_vk_mesh(corners.data(), 4 * kEffectMaxQuads, indices.data(), 6 * kEffectMaxQuads);
    if (!g_effect_mesh) {
      REXLOG_INFO("cod3: ngl side: no room in ngl_vk for the effects' quad mesh");
      return draws;
    }
  }
  uint32_t quads = 0, added = 0, untextured = 0, own_fogs = 0, plain = 0;
  // rn42j: cod3_debug_ngl_side_effect_soft (see there); corner_quads counts the soft quads given their corners' depth,
  // tilted those whose corners' distances along the view differ by more than 5%
  const int32_t soft_mode = REXCVAR_GET(cod3_debug_ngl_side_effect_soft_ab) ? ((frame & 1) ? 1 : 2)  // rn42m
                                                                             : REXCVAR_GET(cod3_debug_ngl_side_effect_soft);
  uint32_t corner_quads = 0, tilted = 0;
  std::vector<float> corner_depths;
  // rn44v (a check, debug only): cod3_debug_ngl_side_effect_depth_sweep's factor for this frame
  constexpr float kDepthSweep[5] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
  const float depth_factor =
      REXCVAR_GET(cod3_debug_ngl_side_effect_depth_sweep) ? kDepthSweep[(frame / 150) % 5] : 1.0f;
  const bool reversed_depth = ReversedDepth();  // [rexglue-native thread2] 2026-11-24 rz: this frame's convention
  // rn44f (debug only): the first drawn flush's camera as the game gave it and its first corner, for the log line
  // below that sets them beside the world's camera (whether an effect's depth and the world's can be compared)
  bool probed = false;
  float probe_camera[16] = {}, probe_corner[3] = {};
  std::map<uint32_t, uint32_t> texture_counts;  // rn42m: the drawn flushes by texture, on the live frames saved
  g_solid_runs.SideBySide(effects.size(), [&](size_t number) { effects[number].corners->Made(); });
  for (const EffectDraw& e : effects) {
    const std::vector<float>& made = e.corners->Made();
    const uint64_t texture_key = uint64_t{TexturePage(e.texture[1])} << 32 | e.texture[2];
    auto texture = g_effect_textures.find(texture_key);
    if (texture == g_effect_textures.end()) {
      std::string why;
      const uint32_t id = MakeTexture(base, e.texture, TexturePage(e.texture[1]), why, true);  // rn10: blended
      if (!id) REXLOG_INFO("cod3: ngl side: effect texture {:08X} not drawn: {}", TexturePage(e.texture[1]), why);
      SaveEffectTexture(base, e, id);  // rn42c (debug only)
      texture = g_effect_textures.emplace(texture_key, id).first;
    }
    if (!texture->second) {
      ++untextured;
      continue;
    }
    UsedTexture(texture->second);  // [acct2-bro] 2026-11-28 pools1128
    ngl_vk_mesh_draw d{};
    d.mesh = g_effect_mesh;
    d.index_count = 6 * e.quads;
    d.texture = texture->second;
    d.shading = NGL_VK_SHADE_VERTEX_COLOR;
    d.light_once = 1;  // the corners' colors as they are (the pixel shader's texture x color)
    d.alpha = NGL_VK_ALPHA_BLEND;
    // side112: faded near what's behind it, as the game's soft pixel shader does (rn10: only the soft pair's)
    d.soft_depth = e.soft && soft_mode != 0 ? 1 : 0;
    d.effect_layer = REXCVAR_GET(cod3_native_effect_layer) ? 1 : 0;  // rn44b: into the half-size layer, as the game's
    plain += !e.soft;
    // Xenos blend factors: 1 one, 6 source alpha, 7 one minus source alpha; a destination of one adds
    const uint32_t destination = (e.blend_control >> 8) & 0x1F;
    d.blend = destination == 1 ? NGL_VK_BLEND_ADD : NGL_VK_BLEND_ALPHA;
    added += destination == 1;
#if defined(NGL_VK_BLEND_HEAT_MASK)
    // [rexglue-native-fx] 2026-11-11 fx1: the heat haze's mask into ngl_vk's heat mask (the effect layer's pass), never
    // the picture; without the layer, or with cod3_native_heat_haze turned off since it was kept, left out as before
    if (e.heat) {
      if (!d.effect_layer || !HeatHazeOn()) continue;
      d.blend = NGL_VK_BLEND_HEAT_MASK;
      g_heat_mask_flushes.fetch_add(1, std::memory_order_relaxed);
    }
#endif
    d.world[0] = d.world[5] = d.world[10] = d.world[15] = 1.0f;
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) d.view_projection[4 * row + column] = e.columns[4 * column + row];
    }
    // [thread2 ssview] 2026-12-08 drawdist: a flush of a world view's scene gets that scene's native far plane, the
    // same depth column SceneCamera makes of it for the world's draws (applied to the game's own matrix, before the
    // turnover below, as SceneCamera does), so the flush meets the world's depth and S5's SameCamera holds at any
    // cod3_native_draw_distance. "100", or not a world view (the gun's scene, far 128): nothing changes.
    if (e.scene_projection) {
      if (const drawdist::Remap remap = drawdist::For(base, e.projection); remap.on) {
        drawdist::Apply(remap, d.view_projection);
      }
    }
    for (int row = 0; row < 4; ++row) {
      // side115: a backward depth turned over (w - z), as SceneCamera does for the world's draws
      if (reversed_depth) {
        // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth, as SceneCamera then: a backward depth
        // passes through (divided by the sweep's factor, as below), a forward one is turned over, both scaled into
        // the world's share (so SameCamera below still matches the world's camera)
        const float z = d.view_projection[4 * row + 2], w = d.view_projection[4 * row + 3];
        d.view_projection[4 * row + 2] = WorldShare() * (e.reversed ? z / depth_factor : w - z);
      } else if (e.reversed) {
        // (rn44v, cod3_debug_ngl_side_effect_depth_sweep: the quad's backward depth divided by the factor, which is
        // the scene's multiplied by it; 1 unless the check is on)
        d.view_projection[4 * row + 2] =
            d.view_projection[4 * row + 3] - d.view_projection[4 * row + 2] / depth_factor;
      }
    }
    {  // rn44j (debug only): this flush's constants as read, on the frames around each host draw trace
      const int32_t from = REXCVAR_GET(cod3_debug_host_draws_trace_from);
      const int64_t past = static_cast<int64_t>(frame) + 1 - from;  // 0: the frame before a trace's first
      if (REXCVAR_GET(cod3_debug_host_draws) && from > 0 && past >= 0 && past < 450 && past % 150 < 4 &&
          made.size() >= 3) {
        REXLOG_INFO("cod3: ngl side: rn44j native flush (frame {}, list {}): {} quads, {}, blend {:08X}; read c12.x "
                    "{:.6g}, c14 {:.6g} {:.6g}, c16 {:.4g} {:.4g} {:.4g} {:.4g}; first corner {:.1f} {:.1f} {:.1f}",
                    frame, e.list, e.quads, e.soft ? "soft" : "plain", e.blend_control, e.read_push, e.read_fade[0],
                    e.read_fade[1], e.read_tint[0], e.read_tint[1], e.read_tint[2], e.read_tint[3], made[0],
                    made[1], made[2]);
      }
    }
    if (!probed && made.size() >= 3) {  // rn44f
      probed = true;
      std::memcpy(probe_camera, d.view_projection, sizeof probe_camera);
      std::memcpy(probe_corner, made.data(), sizeof probe_corner);
    }
    // [rexglue-native thread2 ssview] 2026-12-08: a split-screen player's flush: that player's part and cameras (none
    // for a single screen's flush, or a part not drawn this frame: as before)
    const SplitCamera* view_now = split_views && e.split ? SplitCameraOf(g_split_cameras, e.part) : nullptr;
    if (view_now) {
      PartScissor(e.part, d);  // kept inside the player's part, as the world's draws (SplitScissor)
      // side223 per player: made with that player's camera of the last frame, so drawn with its camera of this one
      const SplitCamera* view_before = SplitCameraOf(views_before, e.part);
      if (split_current_camera && view_before && SameCamera(d.view_projection, view_before->view_projection)) {
        std::memcpy(d.view_projection, view_now->view_projection, sizeof d.view_projection);
        ++moved;
      }
    } else if (current_camera && SameCamera(d.view_projection, before.view_projection)) {
      // side223: made with last frame's world camera, so drawn with this frame's
      std::memcpy(d.view_projection, g_world_camera.view_projection, sizeof d.view_projection);
      ++moved;
    }
    // rn44n (debug only; cod3_debug_ngl_side_reach_from): this flush's quads through the camera they are drawn with:
    // how deep the nearest and farthest corners are, and of the quads whose middle is in the looked-at part of the
    // screen, how many, how deep and at what depth (to set beside the models' lines, LogModelReach)
    if (ReachFrame(frame)) {
      static uint64_t counted = 0;  // (one thread draws a frame)
      static uint32_t lines = 0;
      if (counted != frame) {
        counted = frame;
        lines = 0;
      }
      const float* m = d.view_projection;
      float nearest = 1e30f, farthest = -1e30f, in_nearest = 1e30f, in_farthest = -1e30f;
      float in_depth[2] = {1e30f, -1e30f}, in_alpha[2] = {255.0f, 0.0f};
      uint32_t inside = 0;
      for (uint32_t q = 0; q < e.quads; ++q) {
        float middle[4] = {}, quad_near = 1e30f, quad_far = -1e30f;
        // rn44o: its box on the screen, in the camera's -1..1 (top the smallest y, bottom the largest)
        float left = 1e30f, right = -1e30f, top = 1e30f, bottom = -1e30f;
        uint32_t alpha_low = 255, alpha_high = 0;
        for (uint32_t k = 0; k < 4; ++k) {
          const float* c = &made[static_cast<size_t>(4 * q + k) * NGL_VK_CORNER_FLOATS];
          float clip[4];
          for (int i = 0; i < 4; ++i) clip[i] = m[i] * c[0] + m[4 + i] * c[1] + m[8 + i] * c[2] + m[12 + i];
          for (int i = 0; i < 4; ++i) middle[i] += 0.25f * clip[i];
          quad_near = std::min(quad_near, clip[3]);
          quad_far = std::max(quad_far, clip[3]);
          if (clip[3] > 1.0f) {
            left = std::min(left, clip[0] / clip[3]);
            right = std::max(right, clip[0] / clip[3]);
            top = std::min(top, clip[1] / clip[3]);
            bottom = std::max(bottom, clip[1] / clip[3]);
          }
          uint32_t packed = 0;
          std::memcpy(&packed, &c[7], 4);
          alpha_low = std::min(alpha_low, packed >> 24);
          alpha_high = std::max(alpha_high, packed >> 24);
        }
        if (!(quad_far > -1e29f)) continue;  // (not numbers)
        nearest = std::min(nearest, quad_near);
        farthest = std::max(farthest, quad_far);
        // rn44o (rn44n: the wreck, sherman_d1, is 305 deep at its origin, and dust flushes fill the view from 65 to 300
        // deep on that side of the screen, so which of them lie over it?): the quads over three places of rn44m's
        // pictures at 2560 x 1440, T (2240, 680), B (1990, 660), W (2290, 480) (their box on the screen holds it;
        // every corner ahead of the eye): T the wrecked tank's hull, B the barn's door beside it (the game shows both
        // clear of dust, the native picture doesn't), W the house wall above (dust in both). One line a quad: how deep
        // its middle is and at what depth, its corners' alpha, its fade's scale
        // (kNotFadedScaleRz: not faded by the scene's depth)
        if (quad_near > 1.0f && middle[3] > 1.0f) {
          constexpr struct {
            char name;
            float x, y;
          } kPlaces[3] = {{'P', -0.297f, 0.306f}, {'R', -0.078f, 0.222f}, {'S', -0.53f, 0.72f}};  // (y up, as the game's)
          // rn44u: (they were T 0.75 0.056, B 0.555 0.083, W 0.789 0.333.) rn44t's calm compare run, standing by the
          // wreck from frame 2850 on: the native picture has a grey haze over the middle distance that the game's
          // lacks (veil.py: native = 0.56-0.75 x game + 28-44 in the middle boxes). Which quads make it? Three places
          // of those pictures at 1280 x 720: P (450, 250) on the telegraph pole and R (590, 280) on the tree trunk
          // right of it, both hazed natively and clear in the game's; S (300, 100) in the sky, alike in both.
          static uint64_t place_frame = 0;
          static uint32_t place_lines = 0;
          if (place_frame != frame) {
            place_frame = frame;
            place_lines = 0;
          }
          const float* first = &made[static_cast<size_t>(4 * q) * NGL_VK_CORNER_FLOATS];
          for (const auto& place : kPlaces) {
            if (place.x < left || place.x > right || place.y < top || place.y > bottom || place_lines >= 900) continue;
            ++place_lines;
            uint32_t first_color = 0;  // rn44u: the first corner's color as it is drawn (after the tint and the fade)
            std::memcpy(&first_color, &first[7], 4);
            REXLOG_INFO("cod3: ngl side: rn44o place {} (frame {}): {:.1f} deep, depth {:.6f}, alpha {} to {}, {}, "
                        "texture {:08X}, blend {:08X}, push {:.4g}, scale {:.5g}, corners {:.1f} to {:.1f} deep, on "
                        "screen {:.3f} {:.3f} to {:.3f} {:.3f}; flush {} quad {}; color {:08X}, uv {:.3f} {:.3f}, fade "
                        "c14 {:.4g} {:.4g}, fog c0 {:.3f} {:.3f} {:.3f} {:.3f}",
                        place.name, frame, middle[3], middle[2] / middle[3], alpha_low, alpha_high,
                        e.soft ? "soft" : "plain", TexturePage(e.texture[1]), e.blend_control, e.read_push, first[5],
                        quad_near, quad_far, left, top, right, bottom, draws.size(), q, first_color, first[3],
                        first[4], e.read_fade[0], e.read_fade[1], e.pixel_c0[0], e.pixel_c0[1], e.pixel_c0[2],
                        e.pixel_c0[3]);
          }
        }
        if (!(middle[3] > 1.0f)) continue;
        const float x = middle[0] / middle[3], y = middle[1] / middle[3];
        if (x < kReachLeft || x > kReachRight || y < kReachLow || y > kReachHigh) continue;
        ++inside;
        in_nearest = std::min(in_nearest, middle[3]);
        in_farthest = std::max(in_farthest, middle[3]);
        in_depth[0] = std::min(in_depth[0], middle[2] / middle[3]);
        in_depth[1] = std::max(in_depth[1], middle[2] / middle[3]);
        in_alpha[0] = std::min(in_alpha[0], static_cast<float>(alpha_low));
        in_alpha[1] = std::max(in_alpha[1], static_cast<float>(alpha_high));
      }
      if (inside && lines < 260) {
        ++lines;
        REXLOG_INFO("cod3: ngl side: rn44n flush (frame {}, {} of the list): {} quads, {}, blend {:08X}, texture "
                    "{:08X}, c12.x {:.4g}, fade c14 {:.4g} {:.4g}; corners {:.1f} to {:.1f} deep; in the window {} "
                    "quads, their middles {:.1f} to {:.1f} deep, depth {:.6f} to {:.6f}, corner alpha {:.0f} to {:.0f}",
                    frame, draws.size(), e.quads, e.soft ? "soft" : "plain", e.blend_control,
                    TexturePage(e.texture[1]), e.read_push, e.read_fade[0], e.read_fade[1], nearest, farthest, inside,
                    in_nearest, in_farthest, in_depth[0], in_depth[1], in_alpha[0], in_alpha[1]);
      }
    }
    // rn42j: the soft pair's own depth blended from the corners (cod3_debug_ngl_side_effect_soft 2): each corner's
    // depth through the camera it is drawn with (ngl_vk's z / w, turned over as above) in the lightmap v, and the
    // fade's scale made negative to say so (mesh.frag's SOFT). A quad with a corner behind the eye or one not faded
    // (kNotFadedScaleRz) keeps the pixel's depth, as before.
    // [rexglue-native thread2] 2026-11-24 rz: with cod3_native_reversed_depth nothing changes here: the depth is taken
    // through the matrix the quad is drawn with (already reversed and in the world's share), and the scale was made
    // positive for that convention as it was kept, so the negative still only says "own depth in v" (ngl_vk.h)
    const float* corners = made.data();
    if (d.soft_depth && soft_mode == 2) {
      corner_depths.assign(made.begin(), made.end());
      const float* m = d.view_projection;
      for (uint32_t q = 0; q < e.quads; ++q) {
        float depth[4], distance[4];
        bool fits = true;
        for (uint32_t k = 0; k < 4 && fits; ++k) {
          const float* out = &corner_depths[static_cast<size_t>(4 * q + k) * NGL_VK_CORNER_FLOATS];
          const float z = m[2] * out[0] + m[6] * out[1] + m[10] * out[2] + m[14];
          const float w = m[3] * out[0] + m[7] * out[1] + m[11] * out[2] + m[15];
          depth[k] = z / w;
          distance[k] = w;
          // fb1: the limit at this frame's share (SoftScale)
          fits = w > 1e-6f && std::isfinite(depth[k]) && out[5] > 0.0f && out[5] < SoftScale(kOwnDepthScaleLimitRz);
        }
        if (!fits) continue;
        for (uint32_t k = 0; k < 4; ++k) {
          float* out = &corner_depths[static_cast<size_t>(4 * q + k) * NGL_VK_CORNER_FLOATS];
          out[5] = -out[5] * depth_factor;  // (rn44v: the fade's scale with it, so the fade is the game's formula)
          out[6] = depth[k];
        }
        ++corner_quads;
        const float nearest = std::min(std::min(distance[0], distance[1]), std::min(distance[2], distance[3]));
        const float farthest = std::max(std::max(distance[0], distance[1]), std::max(distance[2], distance[3]));
        tilted += farthest - nearest > 0.05f * farthest;
      }
      corners = corner_depths.data();
    }
    // [acct2-bro] 2026-11-28 proven1128 (5): in the world's depth band the depths a soft fade compares are
    // K + (1 - K) d, their differences (1 - K) as large: the fade's scale (the lightmap u's place) over (1 - K), and a
    // corner's own depth (rn42j's, with the scale made negative) moved into the band as the scene's is
    if (d.soft_depth && worldband::K() > 0.0f) {
      const float k = worldband::K();
      if (corners != corner_depths.data()) corner_depths.assign(made.begin(), made.end());
      for (uint32_t c = 0; c < 4 * e.quads; ++c) {
        float* out = &corner_depths[static_cast<size_t>(c) * NGL_VK_CORNER_FLOATS];
        if (out[5] < 0.0f) out[6] = worldband::Map(out[6]);
        out[5] /= 1.0f - k;
      }
      corners = corner_depths.data();
    }
    d.corners = caps::FrameCorners(corners, 4 * e.quads);  // [acct2-bro] 2026-11-29 C12
    if (!d.corners) break;  // the frame's room is used up
    // side114: the flush's fog as the game's pixel shader does it, color x c0.w + c0.xyz: ngl_vk's fog
    // mix(color, rgb, amount) with a constant amount (an end before every corner, so the end's amount) of 1 - c0.w and
    // rgb c0.xyz / amount. A c0 that can't be put so (c0.w outside 0..1, or rgb past 1) keeps the world's fog.
    const float* c0 = e.pixel_c0;
    const float amount = 1.0f - c0[3];
    bool own_fog = std::isfinite(c0[0]) && std::isfinite(c0[1]) && std::isfinite(c0[2]) && amount >= 0.0f &&
                   amount <= 1.0f;
    float rgb[3] = {0.0f, 0.0f, 0.0f};
    for (int k = 0; own_fog && k < 3; ++k) {
      rgb[k] = amount > 1e-4f ? c0[k] / amount : 0.0f;
      own_fog = rgb[k] >= -1e-3f && rgb[k] <= 1.001f && (amount > 1e-4f || std::fabs(c0[k]) < 1e-3f);
    }
    if (own_fog) {
      // [rexglue-native-render] 2026-11-11 rn48p: start 0, end 1e-4 (were -2 and -1): the linear form's constant amount
      // past the end as before, no longer ngl_vk's exponential form for a start below 0 (waw-decomp's 2026-11-10 fog:
      // amount x (1 - 2^(-2 x distance)), short of the amount near the eye; its 11-11 start would move it again)
      d.fog[0] = 0.0f;
      d.fog[1] = 1.0e-4f;
      d.fog[2] = amount;
      d.fog_color = UnitByte(rgb[0]) | UnitByte(rgb[1]) << 8 | UnitByte(rgb[2]) << 16 | UnitByte(amount) << 24;
      ++own_fogs;
    } else if (view_now) {
      // [thread2 ssview] 2026-12-08: a split-screen player's flush: the fog of the scene it was drawn in, kept with it
      // (KeepEffectDraw), not a world draw found by camera (one list old, its camera matched none while the player
      // turned, and the flush took player 1's fog); a scene without fog leaves the flush unfogged, as the game
      if (e.scene_fog) {
        std::memcpy(d.fog, e.fog, sizeof d.fog);
        d.fog_color = e.fog_color;
      }
    } else if (fog_from) {
      // [rexglue-native thread2] 2026-12-01 P16 #7: the fog of a world draw through the flush's own camera (its view),
      // not the first fogged draw of the whole frame (view 1's)
      const ngl_vk_mesh_draw* own = p16::Old() ? fog_from : nullptr;
      for (const ngl_vk_mesh_draw* c : fog_by_view)
        if (!own && SameCamera(d.view_projection, c->view_projection)) own = c;
      if (!own) {
        own = fog_from;
        if (!p16::Old() && fog_by_view.size() > 1) g_effect_fog_no_view.fetch_add(1, std::memory_order_relaxed);
      }
      std::memcpy(d.fog, own->fog, sizeof d.fog);
      d.fog_color = own->fog_color;
    }
    {  // rn11: cod3_debug_ngl_side_effect_mark, a flat magenta in place of the texture (as the sky's flat layers)
      const int32_t mark = REXCVAR_GET(cod3_debug_ngl_side_effect_mark);
      if (mark != 0 && static_cast<uint32_t>(mark) == TexturePage(e.texture[1])) {
        d.texture = 0;
        d.tint = 0xFF00FFu;
      }
    }
    quads += e.quads;
    draws.push_back(d);
    if (g_live_shot) ++texture_counts[TexturePage(e.texture[1])];  // rn42m
  }
  if (g_live_shot) {  // rn42m: beside the GPU's own (CountEffectFrame)
    std::string list;
    for (const auto& [address, count] : texture_counts) {
      char item[24];
      std::snprintf(item, sizeof item, " %08X x%u", address, count);
      list += item;
    }
    REXLOG_INFO("cod3: ngl side: rn42m native effects (frame {}): {} draws, {} quads;{}", frame, draws.size(), quads,
                list);
  }
  if (!g_quiet || g_live_shot)
    REXLOG_INFO("cod3: ngl side: frame {}: effects: {} of {} flushes drawn ({} added, {} without a texture, {} with "
                "their own fog, {} moved to this frame's camera, {} plain), {} quads; rn42j: {} soft quads faded by "
                "their corners' depth ({} tilted; soft mode {}); list {}, {} kept of the list sent now or later, {} "
                "older", frame, draws.size(), effects.size(), added, untextured, own_fogs, moved, plain, quads,
                corner_quads, tilted, soft_mode, now - 1, newer, older);
  if ((!g_quiet || g_live_shot) && probed) {  // rn44f (debug only)
    // a camera's depth and distance rows (ngl_vk's z and w of a place) and the corner's depth and distance through it
    const auto rows = [&](const float* m) {
      const float z = m[2] * probe_corner[0] + m[6] * probe_corner[1] + m[10] * probe_corner[2] + m[14];
      const float w = m[3] * probe_corner[0] + m[7] * probe_corner[1] + m[11] * probe_corner[2] + m[15];
      char text[224];
      std::snprintf(text, sizeof text, "depth row %.6f %.6f %.6f %.6f, distance row %.6f %.6f %.6f %.6f; the corner "
                    "at depth %.6f, distance %.2f", m[2], m[6], m[10], m[14], m[3], m[7], m[11], m[15],
                    w > 1e-6f ? z / w : -1.0f, w);
      return std::string(text);
    };
    REXLOG_INFO("cod3: ngl side: rn44f frame {}: the first flush's first corner ({:.1f} {:.1f} {:.1f}) through its "
                "own camera: {} | through the world's camera of this frame: {} | of the frame before: {}", frame,
                probe_corner[0], probe_corner[1], probe_corner[2], rows(probe_camera),
                g_world_camera.ok ? rows(g_world_camera.view_projection) : std::string("(none)"),
                before.ok ? rows(before.view_projection) : std::string("(none)"));
  }
  g_fx_remapped.store(moved, std::memory_order_relaxed);  // [clocksweep] batch 2 dm4
  {  // [clocksweep] fx4 (cod3_debug_effect_list): the frame's effects against its world's list, both programs
    static int32_t asked = 0, left = 0;
    const int32_t want = REXCVAR_GET(cod3_debug_effect_list);
    if (want != asked) left = asked = want;
    if (left > 0) {
      --left;
      REXLOG_INFO("cod3: fx4 {} own {} flushes {} remapped {} views {}", frame,
                  g_frame_after_job.load(std::memory_order_relaxed) ? 1 : 0, effects.size(), moved,
                  split_views ? g_split_cameras.count : 1);
    }
  }
  return draws;
}

#if !defined(COD3_MP)
// [rexglue-native thread2 clocksweep b3] 2026-12-08 (cod3_draw_tracers_at_frame; helpers/clocksweep/b3/B3.md): the
// bullet tracers of the list this frame draws, as game/tracer_native.cpp worked them out at the frame's R: 0x82435810's
// section 0, eight corners a tracer (a strip, as six triangles of one made-once mesh), uv (0,0) (0,1) (0.5,0) (0.5,1)
// (0.5,0) (0.5,1) (1,0) (1,1), white; the game's tracer texture; the pixel shader 0x820045F8's
// saturate(texture x color) added onto what's behind (0x82153538's state 0x601C00000: blend SRCALPHA, ONE), depth
// tested, not fogged (the shader reads no fog); the world's camera of this frame. Section 1 (the target's alpha only:
// the shimmer round the bullet) isn't drawn here. With this setting off the game's own strips are drawn, both of them
// and in every player's view (plain_mesh). The list:
// tracer_native keeps each with ListSends() at the game's CG_AddLocalEntities, before that list's send; the frame
// drawing that list runs after the send (ListSends() one more), or one send later still with cod3_native_drawn_list
// (the held list).
constexpr uint32_t kTracerCorners = cod3::tracer_native::kCornersPerTracer;
constexpr uint32_t kTracerMax = cod3::tracer_native::kMaxTracers;
constexpr uint16_t kTracerTriangles[18] = {0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5, 4, 5, 6, 6, 5, 7};
constexpr float kTracerUv[kTracerCorners][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {0.5f, 0.0f}, {0.5f, 1.0f},
                                                {0.5f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}};
uint32_t g_tracer_mesh = 0;  // made once; ForgetEverything forgets it with every mesh
void TracerDraws(uint8_t* base, uint32_t world_scene, std::vector<ngl_vk_mesh_draw>& draws) {
  static cod3::tracer_native::ListTracers taken;  // one thread draws a frame: fixed records, no allocation
  static float corners[kTracerMax * kTracerCorners * NGL_VK_CORNER_FLOATS];
  const uint64_t sends = g_list_sends.load(std::memory_order_relaxed);
  const uint64_t behind = REXCVAR_GET(cod3_native_drawn_list) ? 2 : 1;
  if (sends < behind || !cod3::tracer_native::TakeForList(sends - behind, &taken) || !g_world_camera.ok) {
    cod3::tracer_native::NoteDrawnNatively(0);
    return;
  }
  if (!g_tracer_mesh) {
    static float zero[kTracerMax * kTracerCorners * NGL_VK_CORNER_FLOATS];
    static uint16_t indices[kTracerMax * 18];
    for (uint32_t t = 0; t < kTracerMax; ++t) {
      for (uint32_t k = 0; k < 18; ++k) indices[18 * t + k] = static_cast<uint16_t>(kTracerCorners * t + kTracerTriangles[k]);
    }
    g_tracer_mesh = ngl_vk_mesh(zero, kTracerMax * kTracerCorners, indices, 18 * kTracerMax);
    if (!g_tracer_mesh) {
      static bool told = false;
      if (!told) REXLOG_INFO("cod3: ngl side: no room in ngl_vk for the tracers' mesh");
      told = true;
      cod3::tracer_native::NoteDrawnNatively(0);
      return;
    }
  }
  // [clocksweep 5b] the frame the console draws: 0x820D4548 sets 0x8290F484 from the object's render parameters, else
  // the scene's own frame (scene +0x424); the tracer's mesh goes in with no parameters (nglListAddMesh 0x8214D140's
  // fourth argument 0), so it is the world scene's frame, and 0x8213EB90 binds frames[F mod count] (LookFor) when the
  // texture is flagged animated (+0x18 & 4). Not animated: the texture itself, as before.
  uint32_t look = taken.texture;
  if (taken.animated && world_scene && Readable(world_scene + kSceneTextureFrame)) {
    if (const uint32_t frame_look = LookFor(base, taken.texture, g::ReadU32(base, world_scene + kSceneTextureFrame))) {
      look = frame_look;
    }
  }
  const uint32_t texture = TextureFor(base, look);
  if (!texture) {
    cod3::tracer_native::NoteDrawnNatively(0);
    return;
  }
  const uint32_t white = 0xFFFFFFFFu;  // every section 0 corner's D3DCOLOR
  for (uint32_t t = 0; t < taken.count; ++t) {
    for (uint32_t k = 0; k < kTracerCorners; ++k) {
      float* c = &corners[static_cast<size_t>(kTracerCorners * t + k) * NGL_VK_CORNER_FLOATS];
      std::memset(c, 0, NGL_VK_CORNER_FLOATS * sizeof(float));
      c[0] = taken.corners[t][k][0];
      c[1] = taken.corners[t][k][1];
      c[2] = taken.corners[t][k][2];
      c[3] = kTracerUv[k][0];
      c[4] = kTracerUv[k][1];
      std::memcpy(&c[7], &white, 4);
    }
  }
  ngl_vk_mesh_draw d{};
  d.corners = caps::FrameCorners(corners, kTracerCorners * taken.count);
  if (!d.corners) {  // the frame's room is used up
    cod3::tracer_native::NoteDrawnNatively(0);
    return;
  }
  d.mesh = g_tracer_mesh;
  d.index_count = 18 * taken.count;
  d.texture = texture;
  d.shading = NGL_VK_SHADE_VERTEX_COLOR;
  d.light_once = 1;  // the texture x the corners' color, once (the pixel shader's saturate(t x color))
  d.alpha = NGL_VK_ALPHA_BLEND;
  d.blend = NGL_VK_BLEND_ADD;  // behind + rgb x alpha: SRCALPHA, ONE
  d.world[0] = d.world[5] = d.world[10] = d.world[15] = 1.0f;  // 0x82435810 hands the mesh an identity matrix
  std::memcpy(d.view_projection, g_world_camera.view_projection, sizeof d.view_projection);
  // fog: start and end 0, no fog (d{})
  draws.push_back(d);
  cod3::tracer_native::NoteDrawnNatively(taken.count);
}
#endif

// [rexglue-native] 2026-11-09 rn16: the last list's rain (KeepRainDraw), as the game's shaders draw it (see RainDraw):
// the cylinder once for each of the pixel shader's four looks at the rain texture, each with its own texture
// coordinates (its set of the vertex shader's two, times its scale, plus the fall), white, its alpha the vertex
// shader's 2 Color x (1 - z), blended by alpha after the world and the effects, depth-tested and faded by the scene's
// depth (soft_depth), not fogged (the game's
// rain has no fog). One mesh for each corner count (the strip as a triangle list), its corners given each frame.
std::unordered_map<uint32_t, uint32_t> g_rain_meshes;    // corner count -> mesh (0: none)
std::unordered_map<uint64_t, uint32_t> g_rain_textures;  // texture address << 32 | size word -> texture (0: none)

std::vector<ngl_vk_mesh_draw> RainDraws(uint8_t* base, uint64_t frame) {
  std::vector<ngl_vk_mesh_draw> draws;
  if (!REXCVAR_GET(cod3_native_rain)) return draws;
  std::vector<RainDraw> rain;
  {
    // the last list's, as the effects; when a list's draw was counted with the next list (side224's race), the newest
    // kept from the two lists before, so the rain doesn't blink out for a frame (it falls every frame in the game)
    const uint64_t now = KeptListNow();  // [clocksweep] batch 2
    std::lock_guard<std::mutex> lock(g_rain_mutex);
    uint64_t pick = 0;
    bool found = false;
    for (const RainDraw& r : g_rain) {
      if (r.list + 1 == now) {
        pick = r.list;
        found = true;
        break;
      }
      if (r.list <= now && r.list + 2 >= now && (!found || r.list > pick)) {
        pick = r.list;
        found = true;
      }
    }
    for (const RainDraw& r : g_rain) {
      if (found && r.list == pick) rain.push_back(r);
    }
  }
  // the pixel shader's four looks: which set of coordinates (0: the first, w Thickness + z CrossHatch; 1: the second,
  // w Thickness - z CrossHatch) and its scale
  struct Look {
    int set;
    float scale;
  };
  static constexpr Look kLooks[4] = {{1, 9.0f}, {0, 8.0f}, {0, 2.0f}, {1, 3.0f}};
  for (const RainDraw& r : rain) {
    const uint32_t count = static_cast<uint32_t>(r.corners.size() / 4);
    uint32_t& mesh = g_rain_meshes[count];
    if (!mesh) {
      std::vector<float> corners(static_cast<size_t>(count) * NGL_VK_CORNER_FLOATS, 0.0f);
      std::vector<uint16_t> indices;
      for (uint32_t i = 0; i + 2 < count; ++i) {  // a strip's triangles (ngl_vk doesn't cull, so their turn is free)
        indices.push_back(static_cast<uint16_t>(i));
        indices.push_back(static_cast<uint16_t>(i + 1));
        indices.push_back(static_cast<uint16_t>(i + 2));
      }
      mesh = ngl_vk_mesh(corners.data(), count, indices.data(), static_cast<uint32_t>(indices.size()));
      static std::atomic<int> no_room{0};
      if (!mesh) {
        if (no_room.fetch_add(1, std::memory_order_relaxed) < 2) {
          REXLOG_INFO("cod3: ngl side: no room in ngl_vk for the rain's mesh ({} corners)", count);
        }
        continue;
      }
    }
    const uint64_t texture_key = uint64_t{TexturePage(r.texture[1])} << 32 | r.texture[2];
    auto texture = g_rain_textures.find(texture_key);
    if (texture == g_rain_textures.end()) {
      std::string why;
      const uint32_t id = MakeTexture(base, r.texture, TexturePage(r.texture[1]), why, true);  // blended
      if (!id) REXLOG_INFO("cod3: ngl side: rain texture {:08X} not drawn: {}", TexturePage(r.texture[1]), why);
      texture = g_rain_textures.emplace(texture_key, id).first;
    }
    if (!texture->second) continue;
    UsedTexture(texture->second);  // [acct2-bro] 2026-11-28 pools1128
    static std::atomic<int> density_shown{0};
    if (r.density != 0.0f && density_shown.fetch_add(1, std::memory_order_relaxed) < 2) {
      REXLOG_INFO("cod3: ngl side: rain with density {:.4g}, which isn't drawn natively", r.density);
    }
    const float fall = r.offset - std::floor(r.offset);  // the texture repeats every 1 in v
    // rn16d: the game's fade by the scene's depth, as ngl_vk's soft depth (see RainDraw); only with a backward depth
    // (turned over here) and a fade that grows toward the far
    // rn17: and the rain's own depth (ngl_vk's: 0 near to 1 far) where the game's fade, by the scene's depth alone,
    // and ngl_vk's, by how far the scene is behind the rain, are the same: 1 + DepthRange.y / DepthRange.x
    // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth: the world's depth is WorldShare() x the
    // game's, ngl_vk fades by (own - the scene's) x scale, so the own depth is WorldShare() x (-DepthRange.y /
    // DepthRange.x) (the game's 0.042, not turned over), and the scale -DepthRange.x / WorldShare() (soft_scale): the
    // fade is again saturate(the scene's game depth x DepthRange.x + DepthRange.y)
    const bool reversed_depth = ReversedDepth();
    const float own_depth = reversed_depth
                                ? (r.depth_range < 0.0f ? WorldShare() * (-r.depth_offset / r.depth_range) : 0.0f)
                                : (r.depth_range < 0.0f ? 1.0f + r.depth_offset / r.depth_range : 0.0f);
    const bool soft = r.reversed && std::isfinite(r.depth_range) && r.depth_range < 0.0f &&
                      std::isfinite(own_depth) && own_depth > 0.0f &&
                      own_depth < (reversed_depth ? WorldShare() : 1.0f);
    const float soft_scale = reversed_depth ? -r.depth_range / WorldShare() : -r.depth_range;
    std::vector<float> corners(static_cast<size_t>(count) * NGL_VK_CORNER_FLOATS, 0.0f);
    for (const Look& look : kLooks) {
      for (uint32_t c = 0; c < count; ++c) {
        const float* in = &r.corners[static_cast<size_t>(4) * c];
        float* out = &corners[static_cast<size_t>(c) * NGL_VK_CORNER_FLOATS];
        out[0] = kRainRadius * in[0];
        out[1] = kRainRadius * in[1];
        out[2] = kRainHeight * (in[2] - 0.5f);
        const float around = in[3] * r.thickness, slant = in[2] * r.cross;
        out[3] = look.scale * (look.set == 0 ? around + slant : around - slant);
        out[4] = look.scale * in[2] * r.stretch + fall;
        out[5] = soft ? soft_scale : out[3];  // rn16d: the soft depth's scale, in the lightmap u's place
        if (soft) out[5] /= 1.0f - worldband::K();  // [acct2-bro] 2026-11-28 proven1128 (5): as the effects'
        // [acct2-bro] 2026-11-28 rz-on-popv: reversed, K() is 0 and this is rz's soft_scale; standard, soft_scale is
        // -DepthRange.x and this is proven1128's: either way the scale over the world band's width
        out[6] = out[4];
        const float alpha = std::min(std::max(2.0f * r.color * (1.0f - in[2]), 0.0f), 1.0f);
        const uint32_t color = 0x00FFFFFFu | static_cast<uint32_t>(alpha * 255.0f + 0.5f) << 24;  // white
        std::memcpy(&out[7], &color, 4);
      }
      ngl_vk_mesh_draw d{};
      d.mesh = mesh;
      d.corners = caps::FrameCorners(corners.data(), count);  // [acct2-bro] 2026-11-29 C12
      if (!d.corners) break;  // the frame's room is used up
      d.texture = texture->second;
      d.shading = NGL_VK_SHADE_VERTEX_COLOR;
      d.light_once = 1;
      d.alpha = NGL_VK_ALPHA_BLEND;
      d.blend = NGL_VK_BLEND_ALPHA;
      d.soft_depth = soft ? 1 : 0;
      d.world[0] = d.world[5] = d.world[10] = d.world[15] = 1.0f;
      for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) d.view_projection[4 * row + column] = r.columns[4 * column + row];
        if (reversed_depth) {  // [rexglue-native thread2] 2026-11-24 rz: reversed, as EffectDraws does then
          const float z = d.view_projection[4 * row + 2], w = d.view_projection[4 * row + 3];
          d.view_projection[4 * row + 2] = WorldShare() * (r.reversed ? z : w - z);
        } else if (r.reversed) {  // a backward depth turned over (w - z), as EffectDraws does
          d.view_projection[4 * row + 2] = d.view_projection[4 * row + 3] - d.view_projection[4 * row + 2];
        }
        if (soft) d.view_projection[4 * row + 2] = own_depth * d.view_projection[4 * row + 3];  // rn17: z = own w
      }
      draws.push_back(d);
    }
  }
  if (!g_quiet && !rain.empty()) {
    REXLOG_INFO("cod3: ngl side: frame {}: rain: {} draws of {} kept", frame, draws.size(), rain.size());
  }
  return draws;
}
#endif

}  // namespace
}  // namespace cod3::ngl_side
