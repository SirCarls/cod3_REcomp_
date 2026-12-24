// ngl_side/26_frame_dump.inc: part 26 of 33 of ngl_side.cpp, 934 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

void Dump(uint8_t* base, uint32_t root, uint64_t frame, bool pictures = true, Taken* taken = nullptr) {
  auto part_at = std::chrono::steady_clock::now();
  const auto lap = [&](double& part) {  // side212: adds the time since the last lap to part, on live frames
    if (pictures) return;
    const auto now = std::chrono::steady_clock::now();
    part += std::chrono::duration<double, std::milli>(now - part_at).count();
    part_at = now;
  };
  std::vector<Quad> quads;
  Census census;
  if (taken) {  // [acct2-bro] 2026-11-12 rn58a
    quads = std::move(taken->quads);
    census = std::move(taken->census);
  } else {
    TakeScene(base, root, 0, quads, census);
  }
  lap(g_parts.scene);
  const std::string name = "ngl-side-" + std::to_string(frame);
  g_quiet = !pictures;
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
  rebase::t_cameras.clear();  // [acct2-bro] 2026-11-14 rn90a: this frame's cameras are noted anew
#endif
  g_live_shot = !pictures && LiveShotFrame(frame);  // rn42j
  if (pictures)
    REXLOG_INFO("cod3: ngl side: frame {}: {} scenes ({} drawn off screen), {} quads, {} strings ({} glyphs), {} other "
                "nodes ({})",
                frame, census.scenes, census.offscreen_scenes, census.quads, census.strings, census.glyphs,
                census.other_nodes, OthersText(base, census));
  // the first dump, and the first with a dozen quads
  if (pictures && (g_dumps == 1 || (!g_listed && census.quads >= 12))) {
    g_listed = g_listed || census.quads >= 12;
    List(base, frame, quads, census);
  }
#if defined(COD3_NGL_VK)
  if (g_state == 0) {
    g_state = StartNglVk() == 0 ? 1 : -1;
    REXLOG_INFO("cod3: ngl side: ngl_vk {} ({})", g_state == 1 ? "started" : "failed to start", ngl_vk_device_name());
  }
  if (g_state != 1) return;
#if defined(NGL_VK_SET_TARGET_SIZE)
  FollowWindowPicture();  // [rexglue-native thread2] 2026-11-24: before this frame draws anything
#endif
#if defined(NGL_VK_REVERSED_DEPTH)
  {  // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth, latched for the whole frame before any
     // camera is made (SceneCamera and everything after it read ReversedDepth()); ngl_vk is told only on a change
     // (ngl_vk_set_reversed_depth takes effect at its next draw, rebuilding its depth pipelines then)
    const bool want = REXCVAR_GET(cod3_native_reversed_depth);
    if (want != g_reversed_told) {  // (off from the start: never called, as before)
      ngl_vk_set_reversed_depth(want ? 1 : 0);
      g_reversed_told = want;
      REXLOG_INFO("cod3: ngl side: frame {}: depth {} (cod3_native_reversed_depth)", frame,
                  want ? "reversed: near 1, far 0" : "standard: near 0, far 1");
    }
    // the convention ngl_vk will draw in: if its pipelines couldn't be rebuilt it stays standard (stderr says so;
    // rz/NGLVK-REVERSED.md open question 5), and the matrices follow it from the next frame on
    g_reversed_depth.store(want && ngl_vk_reversed_depth() != 0, std::memory_order_relaxed);
    // [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1 proof (removed at landing): the shares for this
    // frame, before any camera is made
    g_shares.store(&AskedShares(), std::memory_order_relaxed);
#if defined(NGL_VK_WEAPON_P1_PROOF)
    // [rexglue-native thread2] 2026-12-01 weapon-p1 proof switches (removed at landing): the vertex shaders' loose
    // build (applied at the next draw, as the depth convention)
    ngl_vk_debug_loose_positions(REXCVAR_GET(cod3_debug_weapon_loose_positions) ? 1 : 0);
    ngl_vk_debug_shadow_addressing(REXCVAR_GET(cod3_debug_weapon_shadow_addressing) ? 1 : 0);
#endif
#if defined(NGL_VK_GRASS_PLAIN_MULTIPLY)
    // [rexglue-native thread2] 2026-12-01 tr8 proof (removed at landing): applied at the next draw, as the positions
    ngl_vk_debug_grass_plain_multiply(REXCVAR_GET(cod3_debug_grass_plain_multiply) ? 1 : 0);
#endif
#if defined(NGL_VK_ANISOTROPY_FLOOR)
    // [rexglue-native thread2] 2026-12-01 weapon-p1: the Anisotropic filtering setting, followed live: the floor
    // under each texture's own (never fewer samples than the game asks; "Game default" and "off": the game's own).
    // One string read a frame (the setting is the SDK's anisotropic_override)
    ngl_vk_set_anisotropy_floor(AnisotropyAsked());
#endif
#if defined(NGL_VK_ANISOTROPY_LIVE)
    // [rexglue-native thread2] 2026-12-01 aniso-live: and the global anisotropic sampler (the textures the game's
    // sampler text doesn't tell: lightmaps and the like), remade by ngl_vk at its next frame's start once the GPU is
    // done with the frame before; the same value again costs nothing. One setting for the whole screen: every view of
    // a split screen reads the same textures through the same sets (no _p2.._p4)
    if (!REXCVAR_GET(cod3_debug_aniso_live_old)) ngl_vk_set_anisotropy_live(AnisotropyAsked());
#endif
#if defined(NGL_VK_ZPROBE)
    zprobe::Frame(frame);  // [rexglue-native thread2] 2026-12-01 weapon-p1 (debug, off by default)
#endif
    split_screen::ViewOwners::Shared().Latch(base);  // whose view each quarter is: cameras, camos and gloves ask
    drawdist::Latch();  // drawdist: the frame's far plane scales (part 2: each player's), before any camera
#if defined(NGL_VK_EFFECT_DEPTH_SHARE)
    // [acct2-bro] 2026-11-28 tents1128 eb: cod3_native_effect_share: the world's share for the effect layer's blend
    // back (ngl_vk_set_effect_depth_share; 1: the depths as drawn, as rz)
    ngl_vk_set_effect_depth_share(REXCVAR_GET(cod3_native_effect_share) && ReversedDepth() ? WorldShare() : 1.0f);
#endif
  }
#endif
  // side210: on the presenter's device the target goes to the window on the GPU, so it is copied out to the CPU only
  // for the pictures saved on dump frames
  ngl_vk_set_readback(!g_shared_device || pictures || g_live_shot);  // rn42j: and the live frames saved
#if defined(COD3_NGL_VK)
  // before anything of a level's first picture asks for a texture
  if (!pictures && !census.solids.empty()) HdPictures::Shared().FinishLevelLoad();
#endif
  g_draw_notes.Clear();
  const bool at_send = !pictures && g_at_send.On();  // [thread2] 2026-12-15: the sky is made after the solids
  const takepass::SunCarry sun_before_solids;
  static std::vector<ngl_vk_mesh_draw> draws;  // (one thread builds the frames; its room is kept)
  draws.clear();
  if (at_send)
    SolidsAtSend::HoldSky(draws);
  else
    draws = SkyDraws(base, frame);  // the sky first, under everything (side85)
  lap(g_parts.sky);
  const size_t first_solid = draws.size();
#if defined(NGL_VK_CAMO)
  cod3::ngl_camo::BeginFrame();  // [acct2-bro] 2026-11-22 Camo lane: the frame's camo choices, one texture made
  cod3::ngl_gloves::BeginFrame();  // [camo converter] 2026-12-22 the frame's choice of arms (after the camos)
#endif
  SolidDraws(base, frame, census, draws);  // side213: appended, not copied
  lap(g_parts.solids);
  if (!pictures) {  // side229
    g_parts.scene_solids += census.solids.size();
    g_parts.solid_draws += draws.size() - first_solid;
  }
  size_t empty_places = 0;
  if (at_send) {  // from here on the frame needs its list's render job
    TookJobsProducts(g_at_send.WaitForJob());
    lap(g_parts.job_wait);
    ++g_parts.at_send;
    if (SolidsAtSend::CheckThis(frame)) g_at_send.Check(base, frame, census, draws, sun_before_solids);
    empty_places = SolidsAtSend::PlaceSky(draws, SkyDraws(base, frame));
    lap(g_parts.sky);
  }
  if (pictures) {  // side182
    REXLOG_INFO("cod3: ngl side: frame {}: lightmapped world objects with a light set: {}, of those with lights that "
                "aren't directional: {}", frame, g_world_sets.exchange(0), g_world_point_sets.exchange(0));
  }
  {  // side104: the effects last, fogged as the first fogged world draw
    const ngl_vk_mesh_draw* fog_from = nullptr;
    for (size_t i = first_solid; i < draws.size(); ++i) {
      if (draws[i].fog[1] > draws[i].fog[0]) {
        fog_from = &draws[i];
        break;
      }
    }
    // [rexglue-native thread2] 2026-12-01 P16 #7: and the first fogged world draw of each camera (each view's world)
    std::vector<const ngl_vk_mesh_draw*> fog_by_view;
    for (size_t i = first_solid; i < draws.size() && fog_by_view.size() < 8; ++i) {
      if (!(draws[i].fog[1] > draws[i].fog[0])) continue;
      bool known = false;
      for (const ngl_vk_mesh_draw* c : fog_by_view) known = known || SameCamera(c->view_projection, draws[i].view_projection);
      if (!known) fog_by_view.push_back(&draws[i]);
    }
    const std::vector<ngl_vk_mesh_draw> effects = EffectDraws(base, frame, fog_from, fog_by_view);
    draws.insert(draws.end(), effects.begin(), effects.end());
    // [rexglue-native] 2026-11-09 rn16: the rain over them
    const std::vector<ngl_vk_mesh_draw> rain = RainDraws(base, frame);
    draws.insert(draws.end(), rain.begin(), rain.end());
#if !defined(COD3_MP)
    // [rexglue-native thread2 clocksweep b3] 2026-12-08: the bullet tracers, each at this frame's R (tracer_native.cpp)
    TracerDraws(base, census.world_scene, draws);
#endif
  }
  lap(g_parts.effects);
  if (!pictures) g_parts.all_draws += draws.size() - empty_places;  // side229
  const SunShadow shadow = ShadowFor(draws, frame);  // side108
  for (ngl_vk_mesh_draw& d : draws) {  // [rexglue-native thread2 helper fuelplnt] 2026-12-08: no mark reaches ngl_vk
    if (d.shadow_caster == kNotGameCaster) d.shadow_caster = 0;
  }
  const std::vector<GrassFrame>& grass = GrassFor(base, census);  // thread2 split: one a view (tr8: kept, not copied)
  lap(g_parts.shadow_and_grass);
  // ngl_vk draws the 3D first and the quads over it, so quads of the scenes drawn before the first scene with 3D
  // (the frame's clearing quad, say) are left out when there is 3D: in the game they are under it.
  int first_3d = 1 << 30;
  // [rexglue-native] 2026-11-09 rn6: split screen: each player's 3D comes right after that player's own clearing quad
  // (rn4's 4-player mp_merv: an opaque black 320x240 quad in the scene before each player's 3D). Only the first
  // player's was left out (before the first 3D), so the other three covered their players' views: black quarters
  // under the HUD. A quad whose middle lies in the part of a split view drawn after it is under that view's 3D too.
  struct SplitArea {
    int order;
    float part[4];  // SplitPart's
  };
  std::vector<SplitArea> split_areas;
  uint32_t last_scene = 0;
  for (const Solid& s : census.solids) {
    const auto order = census.scene_order.find(s.scene);
    if (order != census.scene_order.end()) first_3d = std::min(first_3d, order->second);
    if (s.scene == last_scene || order == census.scene_order.end()) continue;
    last_scene = s.scene;
    SplitArea area;
    area.order = order->second;
    bool known = false;
    for (const SplitArea& a : split_areas) known = known || a.order == area.order;
    if (!known && SplitPart(base, s.scene, area.part)) split_areas.push_back(area);
  }
#if !defined(COD3_MP)
  if (Watching()) {  // rn47k: this frame's scenes and its quads by scene order, for ProbeEffectScene
    std::map<int, int> by_order;
    for (const Quad& q : quads) {
      const auto order = census.scene_order.find(q.scene);
      ++by_order[order != census.scene_order.end() ? order->second : -1];
    }
    std::string text;
    char item[32];
    for (const auto& [order, count] : by_order) {
      std::snprintf(item, sizeof item, " %d: %d,", order, count);
      text += item;
    }
    std::map<int, int> solids_by_order;  // rn47l: and its 3D, to see where the gun's scene is
    for (const Solid& s : census.solids) {
      const auto order = census.scene_order.find(s.scene);
      ++solids_by_order[order != census.scene_order.end() ? order->second : -1];
    }
    text += " its 3D by scene order:";
    for (const auto& [order, count] : solids_by_order) {
      std::snprintf(item, sizeof item, " %d: %d,", order, count);
      text += item;
    }
    std::lock_guard<std::mutex> lock(g_scene_orders_mutex);
    g_scene_orders.assign(census.scene_order.begin(), census.scene_order.end());
    g_quad_orders = text;
    g_scene_orders_frame = frame;
  }
#endif
  // rn47l: the order of the scene that asks for the post effects (none: no 2D goes under them), and how many of the
  // vertices made below belong to the scenes before it (they come first: the quads are in the scenes' order)
  int effects_order = -1;
  size_t under_effects = 0;
  bool over_effects_seen = false;
  bool last_frame_asked = false, last_frame_held = false;  // rn47n
#if !defined(COD3_MP)
  {  // rn47q (a probe): in a frame with the screen drawn back over itself, the quads of that quad's scene in the
     // order taken, with each one's list and sort key: where the game's own order puts the echo among them
    static std::atomic<int> said_scene{0};
    uint32_t echo_scene = 0;
    for (const Quad& q : quads) {
      if (q.texture == kScreenTextureA || q.texture == kScreenTextureB) echo_scene = q.scene;
    }
    if (echo_scene && Watching() && said_scene.fetch_add(1, std::memory_order_relaxed) < 2) {
      int at = 0;
      for (const Quad& q : quads) {
        if (q.scene != echo_scene) continue;
        float z;
        std::memcpy(&z, &q.extra[0], sizeof z);
        REXLOG_INFO("cod3: ngl side: rn47q frame {}: the echo's scene {:08X}, quad {}: list {}, key {:.4g}, z {:.4g}, "
                    "({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), color {:08X}, +54 {:08X} {:08X} {:08X}, texture {}",
                    frame, echo_scene, at++, q.list, q.key, z, q.x[0], q.y[0], q.x[3], q.y[3], q.color[0], q.extra[1],
                    q.extra[2], q.extra[3], TextureText(base, q.texture));
      }
    }
  }
#endif
#if !defined(COD3_MP)
  for (const auto& [scene, order] : census.scene_order) {
    if (Pointer(scene) && Readable(scene + kSceneBeforeLists + 4) &&
        g::ReadU32(base, scene + kSceneBeforeLists) == kPostEffectsCallback) {
      effects_order = effects_order < 0 ? order : std::min(effects_order, order);
    }
  }
#endif
#if defined(COD3_MP)
  // [rexglue-native-split] 2026-11-11 split screen: each list's 2D kept inside its viewport (CutToViewports)
  if (const uint32_t local_players = g::ReadU32(base, kLocalPlayers); local_players >= 2) {
    SplitScreenEcho::ToScreenEdgesBeforeTheCut(quads, local_players, frame);  // [clock-effects-audit] 2026-12-22
    CutToViewports(base, quads, census, frame, pictures);
  }
#endif
  std::vector<ngl_vk_vertex> vertices;
  quadcenter::t_tags.clear();  // [rexglue-native stlo 2026-11-17] patch20
  vertices.reserve(quads.size() * 6);
  int textured = 0, under = 0, backdrops = 0;
  for (const Quad& q : quads) {
    const auto order = census.scene_order.find(q.scene);
    bool under_split = false;  // rn6
    if (!draws.empty() && order != census.scene_order.end() && !split_areas.empty()) {
      const float mx = 0.25f * (q.x[0] + q.x[1] + q.x[2] + q.x[3]) / kScreenWidth;
      const float my = 0.25f * (q.y[0] + q.y[1] + q.y[2] + q.y[3]) / 480.0f;  // the 640x480 screen
      for (const SplitArea& a : split_areas) {
        under_split = under_split || (a.order > order->second && mx >= a.part[0] && mx <= a.part[2] &&
                                      my >= a.part[1] && my <= a.part[3]);
      }
    }
    if (!draws.empty() && order != census.scene_order.end() && (order->second < first_3d || under_split)) {
      if (pictures && under < 6) {  // side145 (diagnostics): which
        REXLOG_INFO("cod3: ngl side: frame {}: quad under the 3D left out: ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), color "
                    "{:08X}, scene {:08X} (order {}, the 3D from {}), texture {}",
                    frame, q.x[0], q.y[0], q.x[3], q.y[3], q.color[0], q.scene, order->second, first_3d,
                    TextureText(base, q.texture));
      }
      ++under;
      continue;
    }
    // side118: an untextured, opaque black quad over the whole screen is a backdrop the game's depth test keeps
    // behind the 3D; ngl_vk draws the 2D over the 3D without depth, so with 3D it is left out.
    // [rexglue-native] 2026-11-11 rn47t: only the one in a scene's OPAQUE list. rn47s's probe (lvl ap, The Mace from
    // frame 1028) found two kinds. The backdrop: in every frame of play, the only quad of one of the 3D's scenes
    // (order 5), in its opaque list, z 0, (-2,-2) to (642,482), no blend. And a cover: at a level's start, in the
    // HUD's scene (order 13), in its blended list with key and z -9630 (so the game's sort draws it last, over the
    // HUD), (-4,-3) to (644,483), blend 6, alpha FF until it fades. side118 left both out, so the native picture
    // showed the world while the game's was still black (frame 1200 of every level: native 74, the game 1).
    const bool whole_screen = std::min(q.x[0], q.x[2]) <= 0.0f && std::max(q.x[1], q.x[3]) >= kScreenWidth &&
                              std::min(q.y[0], q.y[1]) <= 0.0f && std::max(q.y[2], q.y[3]) >= 480.0f;  // 640x480
    if (!draws.empty() && whole_screen && !q.texture && q.list == 0 &&
        (q.color[0] | q.color[1] | q.color[2] | q.color[3]) == 0xFF000000u &&
        (q.color[0] & q.color[1] & q.color[2] & q.color[3]) == 0xFF000000u) {
      ++backdrops;
      continue;
    }
    if (REXCVAR_GET(cod3_debug_ngl_side_screen_quads)) {  // rn47e
      const float left = std::min(q.x[0], q.x[2]), right = std::max(q.x[1], q.x[3]);
      const float top = std::min(q.y[0], q.y[1]), bottom = std::max(q.y[2], q.y[3]);
      const float area = std::max(0.0f, std::min(right, kScreenWidth) - std::max(left, 0.0f)) *
                         std::max(0.0f, std::min(bottom, 480.0f) - std::max(top, 0.0f));  // the 640x480 screen
      if (area >= 0.6f * kScreenWidth * 480.0f) {
        static std::mutex said_mutex;
        static std::unordered_set<uint64_t> said;
        // a kind: the texture, the flags and blend words, and the color without its lowest bits (a fade's alpha
        // changes every frame: sixteen steps of it are enough)
        const uint64_t kind = (uint64_t{q.texture} << 32) ^ (uint64_t{q.extra[1]} << 20) ^ (uint64_t{q.extra[2]} << 8) ^
                              uint64_t{q.color[0] & 0xF0F0F0F0u};
        bool say = false;
        {
          std::lock_guard<std::mutex> lock(said_mutex);
          say = said.size() < 64 && said.insert(kind).second;
        }
        if (say) {
          REXLOG_INFO("cod3: ngl side: rn47e frame {}: a screen quad ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), colors "
                      "{:08X} {:08X} {:08X} {:08X}, +50 {:08X} {:08X} {:08X} {:08X}, scene {:08X} (order {}, the 3D "
                      "from {}), texture {}",
                      frame, left, top, right, bottom, q.color[0], q.color[1], q.color[2], q.color[3], q.extra[0],
                      q.extra[1], q.extra[2], q.extra[3], q.scene,
                      order != census.scene_order.end() ? order->second : -1, first_3d,
                      TextureText(base, q.texture));
          if (Pointer(q.scene) && Readable(q.scene + kSceneDepthTarget + 4)) {  // [rexglue-native-render] rn48k
            REXLOG_INFO("cod3: ngl side: rn48k frame {}: that quad's scene {:08X}: color target {:08X}, depth target "
                        "{:08X}", frame, q.scene, g::ReadU32(base, q.scene + kSceneColorTarget),
                        g::ReadU32(base, q.scene + kSceneDepthTarget));
          }
          if (q.texture) {  // rn47m: and what its picture holds (saved too: ngl-side-texture-<address>.ppm)
            REXLOG_INFO("cod3: ngl side: rn47m frame {}: that quad's picture {:08X}: {}", frame, q.texture,
                        TextureStats(base, q.texture));
            SaveTexture(base, q.texture);
          }
        }
      }
    }
    if (ScreenEchoOption::LeavesOut(q)) {  // [forced-blur] Motion blur off: no screen trail
      over_effects_seen = true;  // as a quad left out for want of a kept frame (below)
      continue;
    }
    uint32_t texture = 0;
    bool last_frame_quad = false;  // rn47n: a quad of the game's last screen picture (cod3_debug_ngl_side_screen_echo)
#if !defined(COD3_MP)
    last_frame_quad = REXCVAR_GET(cod3_debug_ngl_side_screen_echo) &&
                      (q.texture == kScreenTextureA || q.texture == kScreenTextureB);
#else
    // [acct2-bro] 2026-11-22 rn47y: cod3mp's echo too. [clock-effects-audit] 2026-12-22: in a split screen's views as
    // well (SplitScreenEcho: the whole screen's picture is the right one, each view shows its own part of it)
    last_frame_quad = SplitScreenEcho::IsEcho(q) && SplitScreenEcho::TakesLastFrame(g::ReadU32(base, kLocalPlayers));
#endif
    const bool echo_of_last = last_frame_quad && !REXCVAR_GET(cod3_debug_ngl_side_screen_echo_this);
    if (last_frame_quad) {
      if (!echo_of_last) {
        last_frame_held = true;  // rn47o's trial: this frame's picture so far, which needs nothing kept
      } else if (!last_frame_asked) {
        last_frame_held = ngl_vk_keep_last_frame() != 0;  // and this frame is kept for the next
        last_frame_asked = true;
      }
      static std::atomic<int> said_echo{0};
      if (Watching() && said_echo.fetch_add(1, std::memory_order_relaxed) < 8) {
        REXLOG_INFO("cod3: ngl side: rn47n frame {}: the screen drawn back over itself ({:.1f}, {:.1f}) to ({:.1f}, "
                    "{:.1f}), its picture from ({:.4f}, {:.4f}) to ({:.4f}, {:.4f}), color {:08X}, +50 {:08X} {:08X} "
                    "{:08X} {:08X}: {}",
                    frame, q.x[0], q.y[0], q.x[3], q.y[3], q.u[0], q.v[0], q.u[3], q.v[3], q.color[0], q.extra[0],
                    q.extra[1], q.extra[2], q.extra[3],
                    !echo_of_last ? "rn47o this frame's picture so far"
                                  : last_frame_held ? "the last finished frame"
                                                    : "left out (the frame before was not kept)");
      }
      if (!last_frame_held) {
        over_effects_seen = true;
        continue;
      }
      texture = echo_of_last ? NGL_VK_LAST_FRAME : NGL_VK_THIS_FRAME;
    } else {
      texture = TextureFor(base, q.texture);
    }
    textured += texture != 0;
    const Quad drawn = echo_of_last ? ScreenEchoRate::ForThisFrame(q) : q;  // [forced-blur] by time, not by frames
    if (last_frame_quad && REXCVAR_GET(cod3_native_echo_edges)) {  // [acct2-bro] 2026-11-22 rn47y: to the edges
      Quad echo = drawn;
      const bool moved = EchoToEdges(echo);
      static std::atomic<int> said_edges{0};
      if (said_edges.fetch_add(1, std::memory_order_relaxed) < 4) {
        REXLOG_INFO("cod3: ngl side: rn47y frame {}: the echo ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), picture ({:.4f}, "
                    "{:.4f}) to ({:.4f}, {:.4f}): {} ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), picture ({:.4f}, {:.4f}) "
                    "to ({:.4f}, {:.4f})",
                    frame, q.x[0], q.y[0], q.x[3], q.y[3], q.u[0], q.v[0], q.u[3], q.v[3],
                    moved ? "drawn" : "left as it is", echo.x[0], echo.y[0], echo.x[3], echo.y[3], echo.u[0],
                    echo.v[0], echo.u[3], echo.v[3]);
      }
      AddQuad(vertices, echo, texture);
    } else {
      AddQuad(vertices, drawn, texture);
    }
    quadcenter::t_tags.resize(vertices.size(), static_cast<uint8_t>((q.list == -1 ? 1 : 0) | (last_frame_quad ? 2 : 0)));  // [rexglue-native stlo 2026-11-17] patch20
    if (last_frame_quad) {  // the picture is opaque: its alpha is the quad's own
      for (size_t k = vertices.size() - 6; k < vertices.size(); ++k) vertices[k].textured = 1.0f;
    }
    if (order != census.scene_order.end() && order->second < effects_order && !over_effects_seen) {  // rn47l
      under_effects = vertices.size();
      static std::atomic<int> said_under{0};
      if (Watching() && said_under.fetch_add(1, std::memory_order_relaxed) < 12) {
        REXLOG_INFO("cod3: ngl side: rn47l frame {}: a quad under the post effects (scene order {}, the effects' {}): "
                    "({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), color {:08X}, +50 {:08X} {:08X} {:08X} {:08X}, texture {}",
                    frame, order->second, effects_order, q.x[0], q.y[0], q.x[3], q.y[3], q.color[0], q.extra[0],
                    q.extra[1], q.extra[2], q.extra[3], TextureText(base, q.texture));
      }
    } else {
      over_effects_seen = true;
    }
  }
  if (under_effects && REXCVAR_GET(cod3_debug_ngl_side_effects_over_hud)) {
    ngl_vk_set_quads_under_effects(static_cast<uint32_t>(under_effects));
  }
  if (under && pictures) REXLOG_INFO("cod3: ngl side: frame {}: {} quads under the 3D left out", frame, under);
  if (backdrops && pictures)
    REXLOG_INFO("cod3: ngl side: frame {}: {} black backdrop quads behind the 3D left out", frame, backdrops);
  {  // side176: the color the 3D starts from (cod3_debug_ngl_side_clear)
    const int32_t clear = REXCVAR_GET(cod3_debug_ngl_side_clear);
    const uint32_t scene = census.world_scene;
    float rgb[3] = {0.0f, 0.0f, 0.0f};
    if (clear && Pointer(scene) && Readable(scene + kSceneFogColor + 12)) {
      const uint32_t from = clear == 2 ? (scene + kSceneFogColor) & ~0xFu : scene + kSceneClearColor;
      for (uint32_t i = 0; i < 3; ++i) {
        rgb[i] = g::ReadF32(base, from + 4 * i);
        if (!std::isfinite(rgb[i])) rgb[i] = 0.0f;
      }
    }
    ngl_vk_set_clear_color(rgb);
    if (pictures) LogClears(base, frame, census);
    if (pictures && clear)
      REXLOG_INFO("cod3: ngl side: frame {}: the 3D starts from {:.3f} {:.3f} {:.3f} (scene {:08X}'s {})", frame, rgb[0],
                  rgb[1], rgb[2], scene, clear == 2 ? "fog color" : "clear color");
  }
  lap(g_parts.quads);
  if (!draws.empty() && pictures) {  // the 3D alone first, then under the 2D
    static bool listed = false;
    if (!listed) {
      listed = true;
      List(base, frame, quads, census);
    }
    if (REXCVAR_GET(cod3_debug_ngl_side_shot_3d)) {  // rn47p: only when asked for (it disturbs the frame saved)
      const ngl_vk_vertex none{};
      ngl_vk_set_meshes(draws.data(), static_cast<uint32_t>(draws.size()));
      ngl_vk_set_sun_shadows(shadow.count, shadow.light, shadow.camera);  // thread2 split: one map a view
      SetGrass(grass);
      DepthOfField(base, frame, false);
      uint32_t width = 0, height = 0;
      const uint8_t* pixels = nullptr;
      if (ngl_vk_draw_quads(&none, 0, kScreenWidth, g_screen_height, nullptr, 0, 0, 0) == 0 &&
          (pixels = ngl_vk_target_pixels(&width, &height)) != nullptr) {
        SaveShownPpm(base, ScreenshotFolder(), name + "-3d", pixels, width, height);  // side92: as shown
      }
    }
  }
  if (REXCVAR_GET(cod3_debug_ngl_side_moving_lights)) {  // rn47w: the moving point lights, to the draws
    MovingLight lights[kMaxMovingLights];
    size_t count = 0;
    // [rexglue-native] 2026-11-11 rn47x: this frame's own lights, read where the game's lighting reads them: each
    // scene's light set (scene +0x36C; 0x82150050 walks its list at +0x18) holds the frame's point lights (kinds 0
    // and 5; data +0x00 the place, +0x10 the color, +0x24 the range), which 0x82142360 then sorts for an object by
    // its squared distance over the range, the two smallest into the block's +0x30 and +0x60. rn47w took the lights
    // from the block as the game drew the frame BEFORE (the game draws a frame after the native side has built it):
    // a flash came a frame or two late and stayed as long after its end (lvl av, The Mace frame 3000: native lit,
    // the game not, 28.1). The lights kept at the game's draws are still used when no scene's set can be read.
    bool sets_read = false;
    flash6::BeginFrame();  // [rexglue-native flicker 2026-11-17] fl6 (debug, off)
    for (const auto& scene_and_order : census.scene_order) {
      const uint32_t scene = scene_and_order.first;
      if (!Pointer(scene) || !Readable(scene + 0x36C + 4)) continue;
      const uint32_t set = g::ReadU32(base, scene + 0x36C);
      if (!Pointer(set) || !Readable(set + 0x1C)) continue;
      sets_read = true;
      uint32_t light = g::ReadU32(base, set + 0x18);
      for (uint32_t n = 0; light != set && Pointer(light) && Readable(light + kLightData + 4) && n < 64;
           light = g::ReadU32(base, light + 0x18), ++n) {
        const uint32_t kind = g::ReadU32(base, light + kLightKind);
        if (kind != 0 && kind != 5) continue;
        const uint32_t data = g::ReadU32(base, light + kLightData);
        if (!Pointer(data) || !Readable(data + 0x28)) continue;
        MovingLight m;
        for (uint32_t i = 0; i < 3; ++i) {
          m.light[i] = g::ReadF32(base, data + 4 * i);
          m.light[4 + i] = g::ReadF32(base, data + 0x10 + 4 * i);
        }
        const float range = g::ReadF32(base, data + 0x24);
        bool numbers = std::isfinite(range) && range > 0.0f;
        for (uint32_t i = 0; i < 3; ++i) {
          numbers = numbers && std::isfinite(m.light[i]) && std::fabs(m.light[i]) < 1.0e7f &&
                    std::isfinite(m.light[4 + i]) && m.light[4 + i] >= 0.0f && m.light[4 + i] < 1.0e4f;
        }
        if (!numbers || !(m.light[4] + m.light[5] + m.light[6] > 0.0f)) continue;
        m.light[3] = 1.0f / range;
        bool have = false;
        for (size_t k = 0; k < count; ++k) {
          have = have || (std::fabs(lights[k].light[0] - m.light[0]) < 0.5f &&
                          std::fabs(lights[k].light[1] - m.light[1]) < 0.5f &&
                          std::fabs(lights[k].light[2] - m.light[2]) < 0.5f && lights[k].light[3] == m.light[3]);
        }
        flash6::NoteSetLight(scene, kind, m.light);  // [rexglue-native flicker 2026-11-17] fl6 (debug, off)
        if (!have && count < kMaxMovingLights) lights[count++] = m;
      }
    }
    const size_t from_sets = count;
    size_t kept_now = 0;
    {
      const uint64_t now = g_frames;
      std::lock_guard<std::mutex> lock(g_moving_light_mutex);
      // fix A phase 1 (#25): with cod3_ngl_model_light "game" no light kept from the game's draws is used (none is
      // kept: OnDraw), only this list's sets
      for (const MovingLight& m : g_moving_lights) {
        if (m.seen + kMovingLightFrames < now || ModelLightFromGame()) continue;
        ++kept_now;
        if (!sets_read && count < kMaxMovingLights) lights[count++] = m;
      }
    }
    if (limits::On()) limits::NoteMovingLights(count);  // [rexglue-native-limits] 2026-11-11
    // the strongest first (for the log's sake; the choice below goes by reach)
    std::sort(lights, lights + count, [](const MovingLight& a, const MovingLight& b) {
      return a.light[4] + a.light[5] + a.light[6] > b.light[4] + b.light[5] + b.light[6];
    });
    // rn47z: to each lightmapped world draw and each lit model, as the game chooses (see the setting's comment)
    int world_given = 0, models_given = 0, lightning_world = 0, lightning_models = 0, world_draws = 0, model_draws = 0;
    int places_read = 0;
    int plants_left = 0;  // [acct2-bro] 2026-11-13 rn84a: the plants' draws a light reached that took none
    const auto lightning = [](const float* l) { return l[3] < 1.0e-5f; };  // a light that does not fall off
    for (size_t at = 0; at < draws.size() && count; ++at) {
      ngl_vk_mesh_draw& d = draws[at];
      const bool world = d.lightmap && d.lightmap_scale > 0.0f;
      const bool model = d.lit && !d.lightmap;
      if (!world && !model) continue;
      // fix A phase 1: a model lit from its own list already has the point light the game chooses for it
      // (0x82142360's nearest by distance over range, after 0x82150F18's reach test), not rn47z's estimate
      if (model && g_draw_notes.GameLit(at)) continue;
      if (g_draw_notes.IsPlant(at, d)) {  // [acct2-bro] 2026-11-13 rn84a: a plant's draw takes none (see the setting)
        ++plants_left;
        continue;
      }
      float place[3] = {d.world[12], d.world[13], d.world[14]};
      if (const float* noted = g_draw_notes.PlaceOf(at)) {
        std::copy_n(noted, 3, place);
        ++places_read;
      }
      const auto squared_to = [&place](const float* l) {
        const float x = l[0] - place[0], y = l[1] - place[1], z = l[2] - place[2];
        return x * x + y * y + z * z;
      };
      struct Candidate {
        float light[8];
        float measure;  // the squared distance over the range: the game's order
        bool moving;
      };
      Candidate candidates[kMaxMovingLights + 2];
      size_t candidate_count = 0, moving_count = 0;
      for (size_t k = 0; k < count; ++k) {  // this frame's lights that reach it
        const float* l = lights[k].light;
        const float squared = squared_to(l), range = 1.0f / l[3];
        if (squared > (range + 500.0f) * (range + 500.0f)) continue;
        Candidate& c = candidates[candidate_count++];
        std::memcpy(c.light, l, sizeof c.light);
        c.light[7] = 0.0f;
        c.measure = squared * l[3];
        c.moving = true;
        ++moving_count;
      }
      if (!moving_count) continue;  // none reaches it: as it was
      for (uint32_t k = 0; k < d.point_light_count && k < 2; ++k) {  // its own, unless it is one of those
        const float* own = d.point_light[k];
        bool same = false;
        for (size_t c = 0; c < moving_count; ++c) {
          same = same || (std::fabs(candidates[c].light[0] - own[0]) < 0.5f &&
                          std::fabs(candidates[c].light[1] - own[1]) < 0.5f &&
                          std::fabs(candidates[c].light[2] - own[2]) < 0.5f);
        }
        if (same || !(own[3] > 0.0f)) continue;
        Candidate& c = candidates[candidate_count++];
        std::memcpy(c.light, own, sizeof c.light);
        c.measure = squared_to(own) * own[3];
        c.moving = false;
      }
      std::stable_sort(candidates, candidates + candidate_count,
                       [](const Candidate& a, const Candidate& b) { return a.measure < b.measure; });
      const uint32_t slots = world ? 2u : 1u;
      if (limits::On() && candidate_count > slots)  // [rexglue-native-limits] 2026-11-11: past the game's slots
        limits::NoteLightsCut(static_cast<uint32_t>(candidate_count - slots));  // [rexglue-native-limits] 2026-11-11
      d.point_light_count = 0;
      bool has_lightning = false;
      for (size_t c = 0; c < candidate_count && d.point_light_count < slots; ++c) {
        std::memcpy(d.point_light[d.point_light_count++], candidates[c].light, sizeof candidates[c].light);
        if (candidates[c].moving) ++(world ? world_given : models_given);
        has_lightning = has_lightning || lightning(candidates[c].light);
      }
      ++(world ? world_draws : model_draws);
      if (has_lightning) ++(world ? lightning_world : lightning_models);
    }
    // [rexglue-native flicker 2026-11-17] fl7: the lights that ended leave the draws that kept them (default on),
    // then fl6's lines
    // fix A phase 1 (#25): with cod3_ngl_model_light "game" no draw holds a light kept from an earlier frame, so
    // there is nothing for fl7 to take off (its tracks are frame-counted: kKeepFrames)
    if (sets_read && !ModelLightFromGame()) flash7::AfterFrame(frame, draws, lights, from_sets);
    // [rexglue-native flicker 2026-11-17] fl6 (debug, off)
    flash6::NoteNative(frame, lights, count, from_sets, sets_read, draws);
    {  // rn47z (a probe): in a frame with the lightning after the level's start: how many draws it reached
      static std::atomic<int> said_lightning{0};
      bool any = false;
      for (size_t k = 0; k < count; ++k) any = any || (lightning(lights[k].light) && lights[k].light[4] > 5.0f);
      if (any && frame > 1500 && Watching() && said_lightning.fetch_add(1, std::memory_order_relaxed) < 3) {
        int trees = 0;
        for (const ngl_vk_mesh_draw& d : draws) trees += d.lit && d.lightmap && !(d.lightmap_scale > 0.0f) ? 1 : 0;
        REXLOG_INFO("cod3: ngl side: rn47z frame {}: {} draws in a lightning frame; reached by a light of this frame: "
                    "{} lightmapped world draws ({} with the lightning) and {} lit models ({} with the lightning); "
                    "places read for {} of them; {} lit draws with a lightmap of their own (trees) left as they were",
                    frame, draws.size(), world_draws, lightning_world, model_draws, lightning_models, places_read,
                    trees);
      }
    }
    static std::atomic<int> said_moving{0};
    if ((world_given || models_given) && Watching() && said_moving.fetch_add(1, std::memory_order_relaxed) < 12) {
      REXLOG_INFO("cod3: ngl side: rn47z frame {}: {} moving point light(s) ({} from the scenes' light sets, sets "
                  "read {}; {} kept from the game's last draws), the strongest at {:.0f} {:.0f} {:.0f}, 1 / radius "
                  "{:.6f}, color {:.2f} {:.2f} {:.2f}: {} slots of lightmapped world draws and {} lit models take "
                  "one of them; rn84a: {} plants' draws left without",
                  frame, count, from_sets, sets_read ? 1 : 0, kept_now, lights[0].light[0], lights[0].light[1],
                  lights[0].light[2], lights[0].light[3], lights[0].light[4], lights[0].light[5], lights[0].light[6],
                  world_given, models_given, plants_left);  // rn84a
    }
  }
#if defined(NGL_VK_LOD_DITHER)
  fadewire::Lights(draws);  // [rexglue-native thread2 vmalign] 2026-12-07 part B (2): once the point lights are given
#endif
#if defined(NGL_VK_PROVEN1128)
  uint32_t proven_marks[2] = {0, 0};
  proven::Mark(draws, proven_marks);  // [acct2-bro] 2026-11-28 proven1128 (2), (5): before any matrix moves
#endif
  rebase::Apply(draws, frame);  // [acct2-bro] 2026-11-14 rn90a: about the camera's place while ngl_vk copies them
  ztie::Apply(draws, frame);  // [rexglue-native flicker 2026-11-16] fl2: the depth-tie probe (debug, off by default)
  pixelcenter::Apply(draws);  // [rexglue-native stlo 2026-11-17] patch16: the game's pixel centers
  decaldepth::Apply(draws);  // [rexglue-native stlo 2026-11-17] patch17: the decal list's pull as the game's
  farclamp::Apply(draws, frame);  // [rexglue-native thread2 2026-11-24] cod3_native_far_clamp (off by default)
#if defined(NGL_VK_PROVEN1128)
  proven::AfterFarClamp(draws);  // [acct2-bro] 2026-11-28 proven1128 (2)
#endif
  depthorder::Count(draws, frame);  // [acct2-bro] 2026-11-28 tents1128 rz: cod3_debug_depth_order (debug, off)
  caps::NoteDraws(draws.size(), frame);  // [acct2-bro] 2026-11-29 C12
#if defined(COD3_MP)
  caps::CornerUse().CloseFrame(frame, g::ReadU32(base, kLocalPlayers), pictures);  // [clock-effects-audit] 2026-12-22
  MultiplayerRainWatch::Note(base, frame);  // [clock-effects-audit] 2026-12-22
#endif
#if defined(NGL_VK_C12_SLOTS)
  {  // [bo1-render] 2026-11-30 C12: the slots' limit for this frame (0: all; negative: all)
    const int32_t slots = REXCVAR_GET(cod3_debug_draw_light_slots);
    ngl_vk_set_draw_light_limit(slots > 0 ? static_cast<uint32_t>(slots) : 0u);
  }
#endif
  ngl_vk_set_meshes(draws.data(), static_cast<uint32_t>(draws.size()));
  farclamp::Restore(draws);  // [rexglue-native thread2 2026-11-24]
  decaldepth::Restore(draws);  // [rexglue-native stlo 2026-11-17] patch17
  pixelcenter::Restore(draws);  // [rexglue-native stlo 2026-11-17] patch16
  ztie::Restore(draws);  // [rexglue-native flicker 2026-11-16] fl2
  rebase::Restore(draws);  // rn90a: as they were, for what reads them next
  limits::NoteDraws(draws, frame);  // [rexglue-native-limits] 2026-11-11
  flicker::Note(base, draws, frame);  // [acct2-bro] 2026-11-12 rn57a (debug, off by default)
  tr8::aba::Frame(draws, grass, frame);  // [rexglue-native thread2] 2026-12-01 tr8: the A-B-A detector (debug, off)
#if defined(NGL_VK_PROVEN1128)
  // [acct2-bro] 2026-11-28 proven1128: this frame's choices (each 0 when its setting is off: as before)
  ngl_vk_set_sun_shadow_fade(REXCVAR_GET(cod3_native_shadow_edge_fade) ? kShadowEdgeShare : 0.0f);  // (1)
#endif
  ngl_vk_set_sun_shadows(shadow.count, shadow.light, shadow.camera);  // thread2 split: one map a view
#if defined(NGL_VK_PROVEN1128)
  ngl_vk_set_far_fade(farfade::On() ? farfade::t_far : 0.0f, farfade::kBandShare * farfade::t_far);  // (2)
#if defined(NGL_VK_FAR_FADE_MODELS)
  // drawdist: the lit models' own fade, ending at the native far plane (0: as before, every draw by the line above).
  // [rexglue-native thread2] 2026-12-08 drawdist part 2: a split frame's by quarter of the picture, each its view's
  // player's (the same table drawdist::For gives each view's camera); the whole picture's then 0. One player: player
  // 1's for the whole picture, as part 1, and no quarters.
  {
    const bool by_quarter = drawdist::Split();
    const float whole = by_quarter ? 1.0f : drawdist::Scale();
    ngl_vk_set_far_fade_models(farfade::On() && whole > 1.0f ? whole * farfade::t_far : 0.0f);
#if defined(NGL_VK_FAR_FADE_QUARTERS)
    float quarters[NGL_VK_FAR_FADE_QUARTERS] = {};
    for (int q = 0; by_quarter && q < NGL_VK_FAR_FADE_QUARTERS; ++q) {
      const float scale = drawdist::QuarterScale(q);
      quarters[q] = farfade::On() && scale > 1.0f ? scale * farfade::t_far : 0.0f;
    }
    ngl_vk_set_far_fade_models_quarters(quarters);
#endif
  }
#endif
  ngl_vk_set_msaa_layers(REXCVAR_GET(cod3_native_msaa_layers) ? 1 : 0);  // (3)
  ngl_vk_set_world_depth_floor(worldband::K());  // (5)
  if (REXCVAR_GET(cod3_debug_ngl_side_proven) && (frame % 600 == 0 || frame == 3000) &&
      proven::g_lines.fetch_add(1, std::memory_order_relaxed) < 400) {
    // (not `far`: Windows' headers define it away)
    const float far_plane = farfade::t_far, band = farfade::kBandShare * far_plane;
    // (2): the share of a 4 x 4 pattern's pixels kept at a view depth, as mesh.frag keeps them
    const auto kept = [far_plane, band](float depth) {
      const float left = band > 0.0f ? std::clamp((far_plane - depth) / band, 0.0f, 1.0f) : 1.0f;
      int n = 0;
      for (int step = 0; step < 16; ++step) n += left > (static_cast<float>(step) + 0.5f) / 16.0f;
      return n;
    };
    uint32_t layers = 0;
    for (const ngl_vk_mesh_draw& d : draws) {
      layers += d.alpha == NGL_VK_ALPHA_BLEND && d.corner_alpha == 1 && d.blend == NGL_VK_BLEND_ALPHA;
    }
    float width = 0.0f, height = 0.0f;
    pixelcenter::Size(&width, &height);
    const cod3::RenderPlan plan = cod3::GetRenderPlan();
    REXLOG_INFO("cod3: ngl side: proven1128 frame {}: (2) far plane {:.1f}, band {:.1f} ({}): {} of {} draws faded; "
                "of 16 pixels kept at view depth 0.80 / 0.85 / 0.90 / 0.925 / 0.95 / 1.00 x far: {} / {} / {} / {} / "
                "{} / {}; (3) {} second layers this frame, {} drawn in the multisampled half last frame (MSAA x{}, "
                "{}); (4) the game's picture {}x{}, the 2D screen 640 x {:.1f}: the 3D moved x + w / {:.2f}, "
                "y - w / {:.2f} ({}); (5) depth floor {:.4f} ({}): {} of {} draws in the band",
                frame, far_plane, band, farfade::On() ? "on" : "off", proven_marks[0], draws.size(),
                kept(0.80f * far_plane), kept(0.85f * far_plane), kept(0.90f * far_plane), kept(0.925f * far_plane),
                kept(0.95f * far_plane), kept(far_plane), layers,
                ngl_vk_msaa_layer_count(), ngl_vk_msaa(), REXCVAR_GET(cod3_native_msaa_layers) ? "on" : "off",
                plan.game_width, plan.game_height, g_screen_height, width, height,
                REXCVAR_GET(cod3_native_pixel_center_game_size) ? "the game's pixel" : "1280x720's, as before",
                worldband::K(), worldband::t_forward ? "native depth forward" : "native depth not forward",
                proven_marks[1], draws.size());
  }
#endif
  SetGrass(grass);
  DepthOfField(base, frame, pictures);  // side125
  // side120: a frame without quads still draws (ngl_vk refuses a null list; side119's first live frame, the menu's,
  // had none and turned the native side off)
  const ngl_vk_vertex no_quads{};
  // side123: a movie playing: its latest frame over the whole screen, under the quads (texture 0: the picture given)
  static std::vector<uint8_t> movie;
  uint32_t movie_width = 0, movie_height = 0;
  const bool movie_shown = MovieFrameNow(movie, movie_width, movie_height);
  if (movie_shown) {
    const auto corner = [](float x, float y, float u, float v) {
      ngl_vk_vertex c{};
      c.x = x;
      c.y = y;
      c.u = u;
      c.v = v;
      c.color = 0xFFFFFFFFu;
      c.textured = 1.0f;
      c.texture = 0;
      return c;
    };
    // [rexglue-native thread2] 2026-11-24: on a picture wider than 16:9 the movie keeps its 16:9 in the middle, with
    // black at the sides (the target is cleared), as game/ultrawide.cpp places the game's own movies; on 16:9 or
    // narrower it fills the picture, as before
    // [thread2 hudarea, land] 2026-12-01: the menus' rectangle (hud_area::MenuFit: the layout's shape in the
    // middle), so a film is never squashed: bars at the sides on a wider picture, above and below at 16:10
    float fit_x = 1.0f, fit_y = 1.0f;
    cod3::hud_area::MenuFit(kScreenWidth / g_screen_height, &fit_x, &fit_y);
    const float movie_width_units = kScreenWidth * fit_x, movie_height_units = g_screen_height * fit_y;
    const float mx0 = 0.5f * (kScreenWidth - movie_width_units), mx1 = mx0 + movie_width_units;
    const float my0 = 0.5f * (g_screen_height - movie_height_units), my1 = my0 + movie_height_units;
    const ngl_vk_vertex screen[6] = {corner(mx0, my0, 0, 0), corner(mx1, my0, 1, 0),
                                     corner(mx0, my1, 0, 1), corner(mx1, my0, 1, 0),
                                     corner(mx1, my1, 1, 1), corner(mx0, my1, 0, 1)};
    vertices.insert(vertices.begin(), screen, screen + 6);
    quadcenter::t_tags.insert(quadcenter::t_tags.begin(), 6, uint8_t{0});  // [rexglue-native stlo 2026-11-17] patch20
    if (pictures)
      REXLOG_INFO("cod3: ngl side: frame {}: a movie frame ({}x{}) under the quads", frame, movie_width,
                  movie_height);
  }
  // [rexglue-native stlo 2026-11-17] patch17 (debug, cod3_debug_ngl_side_quad_pixel_center 1): the quads half a game pixel right and down
  const float quad_shift_x = REXCVAR_GET(cod3_debug_ngl_side_quad_pixel_center) == 1
                                 ? 0.5f * kScreenWidth / pixelcenter::kGameWidth : 0.0f;
  const float quad_shift_y = quad_shift_x != 0.0f ? 0.5f * g_screen_height / pixelcenter::kGameHeight : 0.0f;
  const auto shift_quads = [&vertices, quad_shift_x, quad_shift_y](float sign) {
    if (quad_shift_x == 0.0f) return;
    for (ngl_vk_vertex& v : vertices) {
      v.x += sign * quad_shift_x;
      v.y += sign * quad_shift_y;
    }
  };
  // [rexglue-native stlo 2026-11-17] patch20: cod3_native_quad_pixel_center_kinds (not with the debug setting's all-quads move)
  const uint32_t quad_kinds =
      quad_shift_x != 0.0f ? 0u : static_cast<uint32_t>(REXCVAR_GET(cod3_native_quad_pixel_center_kinds));
  depthprobe::Send(frame);  // [rexglue-native thread2] 2026-11-24: the corona probes, for this draw
  quadcenter::Shift(vertices, quad_kinds, 1.0f);
  shift_quads(1.0f);
  // [acct2-bro] 2026-11-28 pools1128 (as CoD4's cod4-r8b): ngl_vk_draw_quads takes at most 8192 quads (it refused
  // more, and this frame's -1 stopped the native picture for the session): the 2D is drawn up to them, the rest left
  // out (the movie quad is first); a 2D draw that still fails is dropped for that frame and the 3D drawn alone; a
  // frame that can't be drawn at all is skipped. Only kMostFailedFrames in a row stop the native check beside the
  // emulated GPU (a device gone); in native mode nothing stops it (v4, below).
  constexpr size_t kMost2DCorners = 8192u * 6u;
  constexpr int kMostFailedFrames = 300;
  static int failed_in_a_row = 0;
  const int32_t overflow = REXCVAR_GET(cod3_debug_ngl_side_2d_overflow);  // (debug) quads with no area or color
  if (overflow > 0 && vertices.size() < kMost2DCorners + 600) vertices.resize(kMost2DCorners + 600, ngl_vk_vertex{});
  const size_t most_corners = overflow == 2 ? vertices.size() : kMost2DCorners;
  if (vertices.size() > kMost2DCorners) {
    ++g_pool_tally.frames_2d_clamped;
    FirstRefusal("2D past ngl_vk's 8192 quads", std::to_string(vertices.size() / 6) + " quads in frame " +
                 std::to_string(frame) + ", drawn up to 8192");
  }
  int quads_drawn = ngl_vk_draw_quads(vertices.empty() ? &no_quads : vertices.data(),
                                      static_cast<uint32_t>(std::min(vertices.size(), most_corners)), kScreenWidth,
                                      g_screen_height, movie_shown ? movie.data() : nullptr, movie_width,
                                      movie_height, movie_width * 4);
  shift_quads(-1.0f);
  quadcenter::Shift(vertices, quad_kinds, -1.0f);  // [rexglue-native stlo 2026-11-17] patch20
  if (quads_drawn && !vertices.empty()) {
    ++g_pool_tally.frames_2d_dropped;
    FirstRefusal("2D draw failure", "frame " + std::to_string(frame) + ", " + std::to_string(vertices.size() / 6) +
                 " quads: drawn without its 2D");
    quads_drawn = ngl_vk_draw_quads(&no_quads, 0, kScreenWidth, g_screen_height, nullptr, 0, 0, 0);
  }
  if (quads_drawn) {
    ++g_pool_tally.frames_not_drawn;
    // [acct2-bro] 2026-11-28 pools1128 v4: with cod3_native_vulkan the GPU plugin is the host backend, which draws
    // nothing (StartNativeVulkan: "the GPU emulation is off; ngl_vk draws every frame into the window"), so there is
    // no other picture to fall back on: a frame that can't be drawn even without its 2D is skipped and the next one
    // tried, and native drawing never stops. Beside the emulated GPU (the native side as a check) the 300 failed
    // frames in a row stop the check, as before, and the emulated picture goes on: one line says which and why.
    ++failed_in_a_row;
    if (g_native.load(std::memory_order_relaxed)) {
      if (failed_in_a_row == 1 || failed_in_a_row % 600 == 0)
        REXLOG_WARN("cod3: ngl side: frame {} not drawn even without its 2D (ngl_vk_draw_quads {}; {} in a row; not "
                    "a full table: ngl_vk refused the frame itself): skipped, the next frame is tried; there is no "
                    "emulated picture to fall back on, so native drawing never stops",
                    frame, quads_drawn, failed_in_a_row);
      return;
    }
    if (failed_in_a_row < kMostFailedFrames) {
      FirstRefusal("frame draw failure", "frame " + std::to_string(frame) + " not drawn; the next ones are tried");
      return;
    }
    REXLOG_WARN("cod3: ngl side: the native check stops at frame {}: {} frames in a row couldn't be drawn even without "
                "their 2D (ngl_vk_draw_quads {}; not a full table: a lost device or no video memory); the emulated "
                "GPU's picture, the game's, goes on", frame, failed_in_a_row, quads_drawn);
    g_state = -1;
    return;
  }
  failed_in_a_row = 0;
  lap(g_parts.drawing);
  g_quiet = false;
  uint32_t width = 0, height = 0;
  const uint8_t* pixels = ngl_vk_target_pixels(&width, &height);  // nullptr when not copied out (side210)
  // [rexglue-native thread2] 2026-11-24 (SDK 0322): the native picture is never scaled by the window; the emulated one
  // is, as before
  PresentExact(g_native.load(std::memory_order_relaxed) && REXCVAR_GET(cod3_native_present_exact));
  if (g_native.load(std::memory_order_relaxed)) {  // side120: in the window, before the game's own screenshot below
    if (g_shared_device)
      HandPictureOnGpu(base);  // side210
    else if (pixels)
      HandPictureFromCpu(base, pixels, width, height);
  } else if (pixels && cod3::compare::Wanted()) {
    // [rexglue-native] 2026-11-09 rn33: beside the emulated GPU, to the window's live compare (render/native_compare.h),
    // through the game's gamma table as Show does it
    cod3::compare::Hand(pixels, width, height, ShownColorsNow(base).table);
  }
  lap(g_parts.hand_over);
  if (g_live_shot && pixels) {  // rn42j: cod3_debug_ngl_side_live_shots (debug only)
    SaveShownPpm(base, ScreenshotFolder(), "ngl-side-live-" + std::to_string(frame) + "-vk", pixels, width, height);
    REXLOG_INFO("cod3: ngl side: rn42j live frame {} saved ({}x{})", frame, width, height);
    g_live_shot_saved.store(frame, std::memory_order_relaxed);  // [rexglue-native flicker 2026-11-16] fl1
  }
  if (!pictures || !pixels) return;
  const std::filesystem::path path = ScreenshotFolder() / (name + "-vk.ppm");
  SaveShownPpm(base, ScreenshotFolder(), name + "-vk", pixels, width, height);  // side92: as shown
  // [rexglue-native] 2026-11-10 rn42y: the game's picture named for its frame (report-<date>-<time>-<frame>, a name
  // cod3::shot::Request keeps as given). Named by the time alone, two pictures asked for in the same second could get
  // one name: in rn42r's bursts frames 150/151 and 1350/1351 wrote one file twice, as the screenshot thread takes a
  // job off its queue before its file is written. (The picture is still taken when that thread gets to it.)
  char report[48];
  {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[24];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
    std::snprintf(report, sizeof report, "report-%s-%llu", stamp, static_cast<unsigned long long>(frame));
  }
  // [rexglue-native-render] 2026-11-11 rn48s: with cod3_debug_ngl_side_shot_matched, asked for at the next list
  // send, once the game has drawn this frame (TakeMatchedShot)
  const bool matched = REXCVAR_GET(cod3_debug_ngl_side_shot_matched);
  if (matched) {
    g_matched_report = report;
    g_matched_frame = frame;
  }
  const std::string shot = matched ? std::string(report) + ".png, at the next list send"
                                   : cod3::shot::Request(cod3::shot::Kind::kReport, "ngl side", report);
  REXLOG_INFO("cod3: ngl side: frame {}: {} quads and glyphs drawn ({} textured) to {}; the game's own: {}", frame,
              quads.size(), textured, cod3::PathToUtf8(path),  // [rexglue-native-platform] 2026-11-16 UTF-8
              shot.empty() ? std::string("not taken") : shot);
#if defined(NGL_VK_BLEND_DECAL)
  // [rexglue-native stlo 2026-11-17] (debug, cod3_debug_ngl_side_decal_shot) the saved frame drawn once more without the decal
  // list's draws, as it was drawn (its quads; not with a movie), saved as -nodecal; after the saved frame (before it, its
  // second draw disturbed the saved frame's afterimage and echo: s21's logo at frame 200)
  if (REXCVAR_GET(cod3_debug_ngl_side_decal_shot) && !movie_shown) {
    std::vector<ngl_vk_mesh_draw> without;
    without.reserve(draws.size());
    for (const ngl_vk_mesh_draw& d : draws) {
#if defined(NGL_VK_BLEND_DECAL_ALPHA)
      if (d.blend == NGL_VK_BLEND_DECAL_ALPHA) continue;
#endif
#if defined(NGL_VK_BLEND_DECAL_DEPTH)
      if (d.blend == NGL_VK_BLEND_DECAL_DEPTH) continue;  // [rexglue-native stlo 2026-11-17]
#endif
      if (d.blend != NGL_VK_BLEND_DECAL) without.push_back(d);
    }
    rebase::Apply(without, frame);
    pixelcenter::Apply(without);  // [rexglue-native stlo 2026-11-17] patch16
    ngl_vk_set_meshes(without.data(), static_cast<uint32_t>(without.size()));
    pixelcenter::Restore(without);  // [rexglue-native stlo 2026-11-17] patch16
    rebase::Restore(without);
    ngl_vk_set_sun_shadows(shadow.count, shadow.light, shadow.camera);  // thread2 split: one map a view
    SetGrass(grass);
    DepthOfField(base, frame, false);
    uint32_t nodecal_width = 0, nodecal_height = 0;
    const uint8_t* nodecal_pixels = nullptr;
    shift_quads(1.0f);  // [rexglue-native stlo 2026-11-17] patch17 (debug)
    quadcenter::Shift(vertices, quad_kinds, 1.0f);  // [rexglue-native stlo 2026-11-17] patch20
    const int nodecal_drawn =  // [acct2-bro] 2026-11-28 pools1128: up to 8192 quads, as the frame's
        ngl_vk_draw_quads(vertices.empty() ? &no_quads : vertices.data(),
                          static_cast<uint32_t>(std::min(vertices.size(), kMost2DCorners)), kScreenWidth,
                          g_screen_height, nullptr, 0, 0, 0);
    shift_quads(-1.0f);  // [rexglue-native stlo 2026-11-17] patch17 (debug)
    quadcenter::Shift(vertices, quad_kinds, -1.0f);  // [rexglue-native stlo 2026-11-17] patch20
    if (nodecal_drawn == 0 && (nodecal_pixels = ngl_vk_target_pixels(&nodecal_width, &nodecal_height)) != nullptr) {
      SaveShownPpm(base, ScreenshotFolder(), name + "-nodecal", nodecal_pixels, nodecal_width, nodecal_height);
      REXLOG_INFO("cod3: ngl side: frame {}: drawn again without the decal list's {} draws (-nodecal)", frame,
                  draws.size() - without.size());
    }
  }
#endif
#else
  (void)name;
  if (g_dumps == 1) REXLOG_INFO("cod3: ngl side: this build has no ngl_vk (Vulkan or glslc missing): counts only");
#endif
}

}  // namespace
}  // namespace cod3::ngl_side
