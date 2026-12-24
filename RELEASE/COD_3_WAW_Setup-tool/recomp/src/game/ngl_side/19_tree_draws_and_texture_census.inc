// ngl_side/19_tree_draws_and_texture_census.inc: part 19 of 33 of ngl_side.cpp, 807 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// TreeDraws' call count (the frame's builder: the worker, or the game's thread with the worker idle). [thread2
// staleblock b3] rn82a's LeavesOwnAmbient and its kept k per tree, which used to share this, are gone: b2's
// TreePassLight makes each tree pass's own light from the game's globals, so no pass can hold another's.
uint64_t g_tree_draws_calls = 0;

// [acct2-bro] 2026-11-29 draw1129 th (cod3_native_tree_shadow_hold): rn115b keeps a tree instance outside the view
// for its shadow when a shadow scene of this call's census takes it in, but the census doesn't have every shadow
// scene every call: draw1129 (FOV 130, 4 runs) found the still-camera one-frame draws mostly one oak behind the
// camera (~1900 units, 4 parts) going from "drawn for the sun's shadow map" to "not drawn" for one frame and back
// (still1 116 of 164 draws, 27 of 29 frames exact swaps; still2 88 of 159, 22 of 22): its shadow blinked. The
// planes of the shadow scenes read in the last `held` calls are used too (each set of planes once, to the bit; a set
// not read again in that time is dropped), so an instance a shadow scene took in stays drawn while it does. Inside
// the view nothing changes; a still camera's sets come back to the bit, so with every set seen within `held` calls
// the decision is the same each frame. TreeDraws' alone, as g_tree_draws_calls.
struct HeldShadow {
  Planes planes;
  uint64_t call = 0;  // g_tree_draws_calls when last read
  int64_t read_ms = 0;  // [thread2] B3a: the steady clock when last read
};
std::vector<HeldShadow> g_tree_shadows;  // at most 8 x (held + 1)
// held_ms >= 0 (B3a): kept while read within held_ms milliseconds, and always through the next call; else `held`
// calls (the frame count, as before).
void HoldTreeShadows(std::vector<Planes>& planes, uint64_t held, int32_t held_ms) {
  const uint64_t now = g_tree_draws_calls;
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch()).count();
  for (const Planes& own : planes) {
    bool kept = false;
    for (HeldShadow& known : g_tree_shadows) {
      if (std::memcmp(&known.planes, &own, sizeof own) == 0) {
        known.call = now;
        known.read_ms = now_ms;
        kept = true;
      }
    }
    if (!kept) g_tree_shadows.push_back(HeldShadow{own, now, now_ms});
  }
  size_t n = 0;
  for (size_t i = 0; i < g_tree_shadows.size(); ++i) {
    const HeldShadow known = g_tree_shadows[i];
    const bool expired = held_ms >= 0 ? known.call + 1 < now && now_ms - known.read_ms > held_ms
                                      : known.call + held < now;  // not read in the last `held` calls
    if (expired) continue;  // dropped
    g_tree_shadows[n++] = known;
    if (known.call != now) planes.push_back(known.planes);
  }
  g_tree_shadows.resize(n);
}

void TreeDraws(uint8_t* base, const Census& census, std::vector<ngl_vk_mesh_draw>& draws, Reasons& left_out) {
  // [acct2-bro] 2026-11-13 rn84a: the trees' parts take no moving point light (bit 2)
  const bool trees_unflashed = (REXCVAR_GET(cod3_debug_ngl_side_moving_lights_skip) & 2) != 0;
  ++g_tree_draws_calls;  // [acct2-bro] 2026-11-13 rn82a
  // a tree's part is drawn once a frame, all its instances; [rexglue-native] 2026-11-09: once in each split-screen
  // player's view, so each gets its trees (it was once a frame in all: only the first view had them); every
  // whole-screen scene shares view 0, so one player and the campaign stay as they were
  std::unordered_map<uint32_t, std::unordered_set<uint64_t>> done;
  std::unordered_map<uint32_t, std::pair<bool, std::array<float, 16>>> cameras;
  // [acct2-bro] 2026-11-22 rn115b: the shadow maps' scenes that hold trees this frame (their cameras aren't
  // perspective ones), whose planes keep an instance outside the view for its shadow
  const bool cull = REXCVAR_GET(cod3_debug_ngl_side_tree_cull);
  std::vector<Planes> shadow_planes;
  if (cull) {
    std::unordered_set<uint32_t> seen;
    for (const Solid& t : census.trees) {
      if (!seen.insert(t.scene).second || shadow_planes.size() >= 8) continue;
      float vp[16];
      bool reversed = false;
      if (SceneCamera(base, t.scene, vp, &reversed)) continue;  // a perspective camera: a view
      float raw[16];
      bool sane = true;
      for (uint32_t k = 0; k < 16; ++k) {
        raw[k] = g::ReadF32(base, t.scene + kSceneViewProjection + 4 * k);
        sane = sane && std::isfinite(raw[k]);
      }
      Planes planes;
      if (sane && PlanesOf(raw, planes)) shadow_planes.push_back(planes);
    }
  }
  // [acct2-bro] 2026-11-29 draw1129 th: and the shadow scenes read in the last calls (HoldTreeShadows)
  const int32_t held_calls = REXCVAR_GET(cod3_native_tree_shadow_hold);
  const int32_t held_ms = REXCVAR_GET(cod3_native_tree_shadow_hold_ms);  // [thread2] B3a
  if (cull && (held_ms > 0 || (held_ms < 0 && held_calls > 0)))
    HoldTreeShadows(shadow_planes, static_cast<uint64_t>(held_calls > 0 ? held_calls : 0), held_ms);
  for (const Solid& t : census.trees) {
    const uint32_t record = g::ReadU32(base, t.node + 0x0C);
    if (!Readable(record)) continue;
    const uint32_t kind = g::ReadU32(base, record);
    const TreePart* part = kind == kTreeBranches ? &kBranchPart
                           : kind == kTreeFronds ? &kFrondPart
                           : kind == kTreeLeaves ? &kLeafPart
                                                 : nullptr;
    if (!part) {  // others, by kind
      if (left_out.on()) {
        char label[64];
        std::snprintf(label, sizeof label, "(tree nodes of kind %08X not drawn yet)", kind);
        left_out[label]++;
      }
      continue;
    }
    const uint32_t tree = g::ReadU32(base, record + kTreeRecordTree);
    ngl_vk_mesh_draw split_part{};
    const uint32_t view = SplitScissor(base, t.scene, split_part) ? t.scene : 0;
    if (!Readable(tree) || done[view].count(static_cast<uint64_t>(tree) << 32 | part->buffer)) continue;
    auto camera = cameras.find(t.scene);
    if (camera == cameras.end()) {
      std::array<float, 16> vp{};
      bool reversed = false;
      const bool ok = SceneCamera(base, t.scene, vp.data(), &reversed);
      camera = cameras.emplace(t.scene, std::make_pair(ok, vp)).first;
    }
    if (!camera->second.first) {  // the shadow map's scene (side25: every tree part is in one first)
      left_out["(trees: in a scene without a perspective camera)"]++;
      continue;
    }
    done[view].insert(static_cast<uint64_t>(tree) << 32 | part->buffer);
    std::string why;
    const uint32_t mesh = kind == kTreeLeaves ? LeafMesh(base, tree, why) : TreeMesh(base, tree, *part, why);
    if (!mesh) {
      left_out["(trees: " + why + ")"]++;
      continue;
    }
    ngl_vk_mesh_draw d{};
    d.mesh = mesh;
    // [rexglue-native-world] 2026-11-11 w1: the leaf map (leaves and fronds share it) made with the game's cut;
    // [acct2-bro] 2026-11-22 rn115a: with the game's leaf levels, as it is (each draw carries its cut)
    const bool tree_cut = kind != kTreeBranches && REXCVAR_GET(cod3_debug_ngl_side_tree_cut);
    const bool by_level = tree_cut && LeafLod();
    t_tree_cut = tree_cut ? (by_level ? kTreeMapAsIs : kSpeedTreeCut) : 0;
    d.texture = AnyTextureFor(base, g::ReadU32(base, tree + part->texture));
    t_tree_cut = 0;
#if defined(NGL_VK_BILLBOARD)
    d.billboard = kind == kTreeLeaves && REXCVAR_GET(cod3_debug_ngl_side_leaf_cards) ? 1u : 0u;  // w1
#endif
    d.tint = kind == kTreeBranches ? 0x5A4632u : 0x3C6432u;
    if (kind == kTreeLeaves && d.texture) g_cut_out.insert(d.texture);  // the leaf atlas is always cut out
    // rn46a (debug): the Forest's trunks and ferns come out flat and grey natively (a fixed tint, no light of the
    // game's). The game draws branches (sub_823F5C80) with three maps (tree +0x2E8, +0x2B0, +0x2B8) and a material at
    // tree +0x1E4, fronds (sub_823F5868) with a material at tree +0x228 (leaves: +0x26C), each through sub_823EF260.
    // To read what its shaders are handed: the part's map is kept for the host-draw log (LogTreeDraws), and each
    // tree's three materials (17 floats each) are logged once.
    if (REXCVAR_GET(cod3_debug_ngl_side)) {
      if (kind != kTreeLeaves) {
        const uint32_t word = g::ReadU32(base, tree + part->texture);
        uint32_t fetch[6];
        if (ReadFetch(base, IsTexture(base, word) ? g::ReadU32(base, word + kTextureDirect3D) : word, fetch)) {
          KeepTreeMap(TexturePage(fetch[1]));
        }
      }
      static std::unordered_set<uint32_t> shown;
      if (shown.size() < 12 && Readable(tree + 0x2EC) && shown.insert(tree).second) {
        std::string text;
        char item[32];
        for (const uint32_t at : {0x1E4u, 0x228u, 0x26Cu}) {
          text += at == 0x1E4 ? " branches" : at == 0x228 ? "; fronds" : "; leaves";
          for (uint32_t i = 0; i < 17; ++i) {
            std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, tree + at + 4 * i));
            text += item;
          }
        }
        REXLOG_INFO("cod3: ngl side: rn46a tree {:08X} materials:{}; maps +0x2B0 {:08X} +0x2B8 {:08X} "
                    "+0x2CC {:08X} +0x2E8 {:08X}", tree, text, g::ReadU32(base, tree + 0x2B0),
                    g::ReadU32(base, tree + 0x2B8), g::ReadU32(base, tree + 0x2CC), g::ReadU32(base, tree + 0x2E8));
      }
    }
    d.shading = NGL_VK_SHADE_LIGHT;
    // rn41x: the leaves by the game's light (cod3_debug_ngl_side_leaf_light): the scene's ambient plus the sun alone,
    // times each leaf's dimming (its corners' red), unshadowed and not saturated before the map (6189945E43D7FBC8:
    // saturate(map x (light + ambient)))
    // rn41y: with the game's own leaf light where its parameters read (ReadLeafLight): the ambient c17, the sun c45 x
    // c58, and each instance's way from the sun's place (tree +0x340), as sub_823F2170; else the native sun as rn41x.
    // The second light (c59, a point light nearby; 0 on St-Bert): [thread2 staleblock b4] each instance's own, below
    // (TreeSecondLight), times the pass's diffuse as the shaders take it (leaves c45, fronds c46: the material's;
    // branches c19 as it is)
    LeafLight leaf;
    bool leaf_sun_place = false;
    bool second_light = false;
    float second_diffuse[3] = {1.0f, 1.0f, 1.0f};
    // [rexglue-native thread2] 2026-12-01 fix A phase 1 (#16): with cod3_ngl_model_light "game", the tree's own
    // view's sun, not the last node's (g_sun: which one depended on the draw order across every view)
    // [splitscreen] handover condition 2: the common sun still wins when it is on
    const bool tree_common_sun = REXCVAR_GET(cod3_debug_ngl_side_common_sun) && g_common_sun.ok;
    const Sun& tree_sun = ModelLightFromGame() && !tree_common_sun ? takelight::ViewSun(base, t.scene) : g_sun;
    if (kind == kTreeLeaves && d.texture && REXCVAR_GET(cod3_debug_ngl_side_leaf_light)) {
      const bool read = TreePassLight(base, tree, leafgame::kLeaves, leaf);  // [thread2 staleblock b2]
      if (read || tree_sun.ok) {
        LightWith(d, tree_sun);  // the way, and the colors when the game's aren't read
        d.lit = 1;
        d.extra_light_count = 0;
        d.light_saturate = 0;
        d.tint = NGL_VK_TINT_LIGHT_DIMMED;
        if (read) {
          for (int i = 0; i < 3; ++i) {
            d.ambient[i] = leaf.ambient[i];
            d.light_color[i] = leaf.diffuse[i] * leaf.color0[i];
            second_diffuse[i] = leaf.diffuse[i];  // [thread2 staleblock b4]
          }
          second_light = true;
          leaf_sun_place = leaf.place;
        }
      }
      LogLeafLight(t.scene, tree, read, leaf);
      // rn42y: how many trees' leaves took the game's leaf light and how many the last node's sun (g_sun), counted on
      // the frames that log the census (the live frames saved among them)
      left_out[read ? "(trees: rn42y leaves by the game's leaf light)" : "(trees: rn42y leaves by the last sun)"]++;
    }
    // rn46b: the branches and fronds by the game's light (cod3_debug_ngl_side_tree_light; see the setting)
    if (kind != kTreeLeaves && d.texture && REXCVAR_GET(cod3_debug_ngl_side_tree_light)) {
      LeafLight light;
      // [thread2 staleblock b2] this pass's own light (branches or fronds): ambient w 1, so k below is 0
      if (TreePassLight(base, tree, kind == kTreeFronds ? leafgame::kFronds : leafgame::kBranches, light) &&
          light.color0[3] > 1e-3f) {
        const float k = std::clamp((light.ambient[3] - 1.0f) / light.color0[3], 0.0f, 2.0f);
        float diffuse[3] = {1.0f, 1.0f, 1.0f};
        if (kind == kTreeFronds) {  // the fronds' material diffuse
          for (int i = 0; i < 3; ++i) {
            const float v = g::ReadF32(base, tree + 0x26C + 16 + 4 * i);
            if (std::isfinite(v) && v >= 0.0f && v <= 4.0f) diffuse[i] = v;
          }
        }
        d.lit = 1;
        d.extra_light_count = 0;
        d.light_saturate = 0;
        d.sun_shadowed = 0;  // neither shader reads the sun's shadow map
        d.tint = 0;
        if (REXCVAR_GET(cod3_debug_ngl_side_tree_shadow)) {  // rn46c: the self-shadow map over the sun
          d.lightmap = AnyTextureFor(base, g::ReadU32(base, tree + 0x2E8));
          if (d.lightmap) d.tint = NGL_VK_TINT_LIGHT_MAPPED;
        }
        for (int i = 0; i < 3; ++i) {
          d.ambient[i] = std::clamp(light.ambient[i] - k * light.color0[i], 0.0f, 4.0f);
          d.light_color[i] = std::clamp(diffuse[i] * light.color0[i], 0.0f, 4.0f);
        }
        if (tree_sun.ok) std::memcpy(d.light_direction, tree_sun.direction, sizeof d.light_direction);
        if (kind == kTreeFronds) std::memcpy(second_diffuse, diffuse, sizeof second_diffuse);  // [staleblock b4]
        second_light = true;
        leaf = light;
        leaf_sun_place = light.place;
        static int shown = 0;
        if (shown < 8 && !g_quiet) {
          ++shown;
          REXLOG_INFO("cod3: ngl side: rn46b tree {:08X} {}: ambient {:.4f} {:.4f} {:.4f} (the leaves' {:.4f} {:.4f} "
                      "{:.4f} {:.4f}, k {:.4f}), sun {:.4f} {:.4f} {:.4f} {:.4f} x diffuse {:.3f} {:.3f} {:.3f}, the "
                      "sun's place {}, self-shadow map {}", tree, part->name, d.ambient[0], d.ambient[1], d.ambient[2],
                      light.ambient[0], light.ambient[1], light.ambient[2], light.ambient[3], k, light.color0[0],
                      light.color0[1], light.color0[2], light.color0[3], diffuse[0], diffuse[1], diffuse[2],
                      light.place ? "read" : "not read", d.lightmap);
        }
      }
      left_out[d.lit ? "(trees: rn46b branches and fronds by the game's light)"
                     : "(trees: rn46b branches and fronds by the fixed tint)"]++;
    }
    // rn46d (debug): the part in one plain color (cod3_debug_ngl_side_tree_mark)
    if (REXCVAR_GET(cod3_debug_ngl_side_tree_mark) &
        (kind == kTreeBranches ? 1 : kind == kTreeFronds ? 2 : 4)) {
      d.texture = 0;
      d.lightmap = 0;
      d.lit = 0;
      d.shading = NGL_VK_SHADE_UNLIT;
      d.tint = kind == kTreeBranches ? 0xFF0000u : kind == kTreeFronds ? 0x0000FFu : 0xFFFF00u;
    }
    // [acct2-bro] 2026-11-12 rn57b (debug): this part's light against the frame before
    if (REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0) WatchTreeLight(tree, *part, d, leaf);
    d.alpha = g_cut_out.count(d.texture) ? NGL_VK_ALPHA_TEST : NGL_VK_ALPHA_OPAQUE;
#if defined(NGL_VK_ALPHA_CUT)
    if (by_level) KeepAlphaAtLeast(d, kSpeedTreeCut / 255.0f);  // rn115a: the fronds' cut (drawcut: as the game's)
#endif
    FogWith(base, t.scene, d);
    std::memcpy(d.view_projection, camera->second.second.data(), sizeof d.view_projection);
    SplitScissor(base, t.scene, d);  // [rexglue-native] 2026-11-09: kept in its player's part of the screen
    // [acct2-bro] 2026-11-22 rn115b: the view's planes for the game's test
    Planes view_planes;
    const bool culled = cull && PlanesOf(camera->second.second.data(), view_planes);
    // [acct2-bro] 2026-11-22 rn115c: each instance's branches or fronds at the game's level, a mesh a level (level 0:
    // the part's mesh; the others looked up the first time an instance needs them this frame)
    const bool tree_lod = kind != kTreeLeaves && REXCVAR_GET(cod3_debug_ngl_side_tree_lod);
    uint32_t level_meshes[kTreeLevels] = {mesh};
    bool level_tried[kTreeLevels] = {true};
    const TreeViewDetail view_detail(base, t.scene);  // [split-sky] 2026-12-22: each view's own, not the last view's
    uint32_t instance = g::ReadU32(base, tree + kTreeFirstInstance);
    // [rexglue-native-mem] 2026-11-11: GameData (the instances are the game's own data)
    for (uint32_t n = 0; GameData(instance) && n < kMaxTreeInstances && draws.size() < kMaxDraws; ++n) {
      const uint32_t here = instance;  // [acct2-bro] 2026-11-22 rn115a
      const float x = g::ReadF32(base, instance + kInstancePosition);
      const float y = g::ReadF32(base, instance + kInstancePosition + 4);
      const float z = g::ReadF32(base, instance + kInstancePosition + 8);
      const float turn = g::ReadF32(base, instance + kInstanceTurn) * 3.14159265f / 180.0f;
      const float scale = g::ReadF32(base, instance + kInstanceScale);
      instance = g::ReadU32(base, instance + kInstanceNext);
      if (!std::isfinite(x + y + z + turn + scale) || scale <= 0.0f || scale > 100.0f) {
        left_out["(trees: an instance not sane)"]++;
        continue;
      }
      if (culled) {  // [acct2-bro] 2026-11-22 rn115b: the game's test (see SphereIn)
        const float radius = g::ReadF32(base, here + kInstanceRadius);
        if (std::isfinite(radius) && radius >= 0.0f && !SphereIn(view_planes, x, y, z, radius)) {
          bool shadowed = false;
          for (const Planes& planes : shadow_planes) shadowed = shadowed || SphereIn(planes, x, y, z, radius);
          if (!shadowed) {
            left_out["(trees: rn115b instances outside the view, not drawn, as the game)"]++;
            continue;
          }
          left_out["(trees: rn115b instances outside the view, drawn for the sun's shadow map)"]++;
        }
      }
      const float c = std::cos(turn) * scale, s = std::sin(turn) * scale;
      const float world[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, scale, 0, x, y, z, 1};
      std::memcpy(d.world, world, sizeof world);
      if (leaf_sun_place) {  // rn41y: the sun's light travels from its place to this instance (sub_823F2170)
        const float way[3] = {x - leaf.sun_place[0], y - leaf.sun_place[1], z - leaf.sun_place[2]};
        const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
        if (length > 1e-3f) {
          for (int i = 0; i < 3; ++i) d.light_direction[i] = way[i] / length;
        }
      }
      // [thread2 staleblock b4] the instance's second light from its own scene, as sub_823F2170 sets c59 / c61
      if (second_light && d.lit) {
        float second_way[3], second_color[4];
        d.extra_light_count = 0;
        if (REXCVAR_GET(cod3_staleblock_tree_second_light) &&
            TreeSecondLight(base, t.scene, x, y, z, second_way, second_color)) {
          d.extra_light_count = 1;
          for (int i = 0; i < 3; ++i) {
            d.extra_light_direction[0][i] = second_way[i];
            d.extra_light_color[0][i] = second_diffuse[i] * second_color[i];
          }
          left_out["(trees: staleblock b4 instances lit by the game's second light)"]++;
        }
      }
      const float detail = view_detail.Of(here);
      if (left_out.on()) {
        left_out[view_detail.SameAsGameHolds(here, detail) ? "(trees: the game holds this view's detail)"
                                                           : "(trees: the game holds another view's detail)"]++;
      }
#if defined(NGL_VK_ALPHA_CUT)
      if (by_level && kind == kTreeLeaves) {  // [acct2-bro] 2026-11-22 rn115a: the game's level or levels and cuts
        LeafLevel chosen[2];
        const int count = GameLeafLevels(base, here, detail, chosen);
        if (count < 0) {  // its SpeedTree object unread: the nearest level, cut as a level fully in (as before)
          chosen[0] = LeafLevel{0, kSpeedTreeCut / 255.0f};
          left_out["(trees: rn115a leaves at the nearest level, the instance's SpeedTree object unread)"]++;
        } else if (count == 0) {
          left_out["(trees: rn115a leaves dropped out at the far end)"]++;
        }
        for (int k = 0; k < (count < 0 ? 1 : count) && draws.size() < kMaxDraws; ++k) {
          std::string level_why;
          const uint32_t level_mesh = chosen[k].level == 0 ? mesh : LeafMesh(base, tree, level_why, chosen[k].level);
          if (!level_mesh) {
            left_out["(trees: rn115a a leaf level not drawn: " + level_why + ")"]++;
            continue;
          }
          d.mesh = level_mesh;
          KeepAlphaAtLeast(d, chosen[k].cut);  // drawcut: the level's c18, as the game's kill
          g_draw_notes.NotePlant(draws.size(), d, trees_unflashed);
          draws.push_back(d);
          left_out["(trees: leaves drawn)"]++;
        }
        continue;
      }
#endif
      if (tree_lod) {  // [acct2-bro] 2026-11-22 rn115c: the game's level of this instance's branches or fronds
        const int level = GameTreeLevel(base, here, detail, *part);
        if (level < 0) {  // its SpeedTree object unread: the nearest level (as before)
          d.mesh = mesh;
          left_out["(trees: rn115c branches and fronds at the nearest level, the SpeedTree object unread)"]++;
        } else {
          if (!level_tried[level]) {  // once a frame each level of this part
            level_tried[level] = true;
            if (TreeLevelEmpty(base, tree, *part, static_cast<uint32_t>(level))) {
              level_meshes[level] = 0;  // the game makes no strip for it and draws nothing
            } else {
              std::string level_why;
              level_meshes[level] = TreeMesh(base, tree, *part, level_why, static_cast<uint32_t>(level));
              if (!level_meshes[level]) {  // the nearest level instead (as before)
                left_out["(trees: rn115c a level drawn at the nearest: " + level_why + ")"]++;
                level_meshes[level] = mesh;
              }
            }
          }
          if (!level_meshes[level]) {
            left_out["(trees: rn115c instances at a level without a strip, not drawn, as the game)"]++;
            continue;
          }
          d.mesh = level_meshes[level];
          left_out[kTreeLevelLabels[kind == kTreeBranches ? 0 : 1][level]]++;
        }
      }
      g_draw_notes.NotePlant(draws.size(), d, trees_unflashed);  // [acct2-bro] 2026-11-13 rn84a
      draws.push_back(d);
      left_out[kind == kTreeBranches ? "(trees: branches drawn)"
               : kind == kTreeFronds ? "(trees: fronds drawn)"
                                     : "(trees: leaves drawn)"]++;
    }
  }
}

// side155: which maps each material has and which way the native draw takes it (side154: the jeeps came out white and
// the ground lacks its second diffuse map), each material once from frame 1500 on, up to kMaterialsSurveyed: each
// sampler's name, its texture's own name, and the texture's base and format (to find the material's pixel shader among
// the shader census's, which lists the textures bound)
constexpr int kMaterialsSurveyed = 160;

void SurveyMaterial(uint8_t* base, uint32_t material, uint32_t object, bool skinned, const char* path, uint64_t frame) {
  static std::mutex survey_mutex;
  static std::unordered_set<uint32_t> seen;
  if (frame < 1500 || !REXCVAR_GET(cod3_debug_ngl_side) || !Pointer(material)) return;
  {
    std::lock_guard lock(survey_mutex);
    if (seen.size() >= kMaterialsSurveyed || !seen.insert(material).second) return;
  }
  const TextureList textures(base, material);
  if (!textures.Bound()) return;
  std::string text;
  for (const TextureSlot& slot : textures) {
    const uint32_t word1 = slot.fetch[1];  // base and format
    // [rexglue-native] 2026-11-09 rn21: and how the sampler reads it (side185's fields, NoteFetchKind): dword 0's
    // signs (bits 2-9, 2 bits a channel, 3 gamma) and dword 3's exponent (bits 13-18, signed: what it fetches times
    // 2^this). The soldiers' fabric shader (3BA30872B3955C23) multiplies its diffuse by 0.51; is the diffuse map
    // fetched doubled to make up for it?
    const uint32_t word0 = slot.fetch[0], word3 = slot.fetch[3];
    const int exponent_field = static_cast<int>((word3 >> 13) & 0x3F);
    const int exponent = exponent_field >= 32 ? exponent_field - 64 : exponent_field;
    const std::string own = GameTexture(base, slot.texture).Name("-");
    const std::string variable = SamplerParameter(base, slot.parameter).LogName();
    char item[256];
    std::snprintf(item, sizeof item, "%s%u %s \"%s\" %08X/%u signs %02X exp %d", text.empty() ? "" : ", ", slot.number,
                  variable.c_str(), own.c_str(), word1 & ~0xFFFu, word1 & 0x3F, (word0 >> 2) & 0xFF, exponent);
    text += item;
  }
  REXLOG_INFO("cod3: ngl side: survey frame {}: material {:08X} of object {:08X} ({}, {}): {}", frame, material, object,
              skinned ? "skinned" : "rigid", path, text);
}

// [rexglue-native] 2026-11-10 rn40w: a material's samplers in their order, each as its texture variable's name (as
// SurveyMaterial lists them, names only; debug logs). rn40v: the helmets' pass binding (1D4725CEF0551EBB's) is also
// ADC02DCE4FDC9253's (papajack's and bangboom's bodies), a different shader (a woven swatch folded into the normal):
// what the materials hold may tell them apart.
std::string SamplerNames(uint8_t* base, uint32_t material) {
  const TextureList textures(base, material);
  if (!textures.Bound()) return "-";
  std::string text;
  for (const TextureSlot& slot : textures) {
    if (!text.empty()) text += " ";
    text += SamplerParameter(base, slot.parameter).LogName();
  }
  return text;
}

// [acct2-bro] 2026-11-12 rn53a: a texture's own name, as SurveyMaterial prints it ("-" for none; debug logs)
std::string TextureOwnName(uint8_t* base, uint32_t texture) { return GameTexture(base, texture).Name("-"); }

// [acct2-bro] 2026-11-12 rn53a: the second texture of a gun metal's mask. CFC45995D1294CCE and its kin with the
// material compiled in (D680A2FF7F96DC2E, 565BDF8642BC64BC; the latter's listing read whole) put the mask together
// as tf5 + tf6 + the base turned toward the rim: two of the material's textures, added. The native side found the
// second only by its sampler's name (the Springfield's "Scratch05_SPEC"), so a gun that names it otherwise (nightd's
// Sten) had a mask without it and came out darker than the game's. Those shaders read five of the material's
// textures (the cube, the normal map, the color map and the two), so when the first four are told, the one 2D
// texture left over is the other. 0 when none is left, or more than one (then it isn't told).
uint32_t MetalSecondMask(uint8_t* base, uint32_t material, const Samplers& samplers) {
  uint32_t found = 0;
  for (const TextureSlot& slot : TextureList(base, material)) {
    const uint32_t texture = slot.texture;
    if (slot.under_lightmap || !slot.holds_texture || IsCubeTexture(base, texture)) continue;
    if (texture == samplers.env || texture == samplers.env_mask || texture == samplers.normal ||
        texture == samplers.color || texture == found) {
      continue;
    }
    if (found) return 0;
    found = texture;
  }
  return found;
}

// [acct2-bro] 2026-11-12 rn54a: the texture census (debug only: cod3_debug_ngl_side_texture_census). The owner,
// 11-12 14:39 and 14:50: "look for a pattern for these missing textures". The native side gives a material's
// textures their roles by their samplers' names and each kind of draw takes some roles and not others, so a texture
// can be left out without a word (the Sten's second mask, the lightmapped world's normal maps). For each material
// and way it is drawn, once, a line "rn54a census" lists every sampler of the material that holds a texture: its
// variable's name, the texture's own name and format, the role the names gave it, which of the draw's maps it
// became (or UNBOUND), and the sampler's state as the effect's own text says it.

// The ngl_vk number a texture has been given already (0: none yet, or not drawable). Nothing is made here.
uint32_t MadeTextureNumber(uint8_t* base, uint32_t texture) {
  if (!Pointer(texture)) return 0;
  if (g::ReadU32(base, texture + kTextureFlags) & kTextureAnimated) {  // its first frame, as TextureFor takes it
    const uint32_t frames = g::ReadU32(base, texture + kTextureFrames);
    if (Pointer(frames) && Pointer(g::ReadU32(base, frames))) texture = g::ReadU32(base, frames);
  }
  const auto flat = g_textures.find(texture);
  if (flat != g_textures.end() && flat->second.id) return flat->second.id;
  const auto cube = g_cube_textures.find(texture);
  return cube != g_cube_textures.end() ? cube->second.id : 0;
}

void TextureCensus(uint8_t* base, uint64_t frame, uint32_t material, uint32_t object, const char* scene, bool skinned,
                   const Samplers& samplers, const ngl_vk_mesh_draw& d) {
  struct Field {
    const char* name;
    uint32_t id;
  };
  const Field fields[] = {
      {"texture", d.texture},           {"lightmap", d.lightmap},           {"blend_texture", d.blend_texture},
      {"blend_light", d.blend_light},   {"env_texture", d.env_texture},     {"env_mask", d.env_mask},
      {"normal_map", d.normal_map},     {"specular_map", d.specular_map},   {"fabric_mask", d.fabric_mask},
      {"normal_swatch", d.normal_swatch}, {"noise_swatch", d.noise_swatch}, {"skin_swatch", d.skin_swatch},
      {"metal_cube", d.metal_cube},     {"metal_scratch", d.metal_scratch}, {"detail_map", d.detail_map},
      {"lens_cube", d.lens_cube},       {"water_cube", d.water_cube},       {"specular_lookup", d.specular_lookup},
      {"grid_cube", d.grid_cube},       {"detail_add_map", d.detail_add_map},
      {"world_normal_map", d.world_normal_map}, {"world_tables", d.world_tables}, {"overlay_map", d.overlay_map}};
  uint64_t way = d.shading & 0xF;  // the way it is drawn: its shading and which of its maps are set
  std::string maps;
  for (size_t k = 0; k < std::size(fields); ++k) {
    if (!fields[k].id) continue;
    way |= uint64_t{1} << (k + 4);
    maps += (maps.empty() ? "" : " ") + std::string(fields[k].name);
  }
  static std::mutex mutex;
  static std::unordered_set<uint64_t> seen;
  {
    std::lock_guard lock(mutex);
    if (seen.size() >= 30000 || !seen.insert((static_cast<uint64_t>(material) << 28) ^ way).second) return;
  }
  const TextureList textures(base, material);
  if (!textures.Bound()) return;
  std::string text;
  int count = 0, unbound = 0;
  for (const TextureSlot& slot : textures) {
    if (!slot.holds_texture) continue;  // a global (a render target, a default) or a set of looks
    const uint32_t texture = slot.texture;
    const uint32_t made = MadeTextureNumber(base, texture);
    const char* field = nullptr;
    for (const Field& f : fields) {
      if (made && f.id == made && !field) field = f.name;
    }
    const char* role = texture == samplers.color             ? "color"
                       : texture == samplers.lightmap        ? "lightmap"
                       : texture == samplers.color_b         ? "color_b"
                       : texture == samplers.env             ? "env"
                       : texture == samplers.scratch         ? "scratch"
                       : texture == samplers.env_mask        ? "specular"
                       : texture == samplers.normal          ? "normal"
                       : texture == samplers.fabric_mask     ? "fabric_mask"
                       : texture == samplers.normal_swatch   ? "normal_swatch"
                       : texture == samplers.noise_swatch    ? "noise_swatch"
                       : texture == samplers.detail          ? "detail"
                       : texture == samplers.reflection_cube ? "reflection_cube"
                       : texture == samplers.overlay         ? "overlay"
                                                             : "none";
    const SamplerParameter parameter(base, slot.parameter);
    const std::string variable = parameter.LogName();
    ++count;
    if (!field) ++unbound;
    char item[640];
    // [acct2-bro] 2026-11-12 rn55a: "at", the texture's address as the GPU gets it (the host draws' kinds name the
    // textures in their slots by it)
    std::snprintf(item, sizeof item, "%s[%u %s \"%s\" format %u at %08X role %s -> %s |%s]",
                  text.empty() ? "" : " ", slot.number, variable.c_str(), TextureOwnName(base, texture).c_str(),
                  slot.Format(), TexturePage(slot.fetch[1]), role,
                  field ? field : made ? "UNBOUND (made, not on this draw)" : "UNBOUND (never made)",
                  parameter.StateText().c_str());
    text += item;
  }
  REXLOG_INFO("cod3: ngl side: rn54a census: frame {} material {:08X} object {:08X} ({}, {}, shading {}; the draw's "
              "maps: {}): {} textures, {} unbound: {}", frame, material, object, skinned ? "skinned" : "rigid", scene,
              d.shading, maps.empty() ? "none" : maps, count, unbound, text);
}

// [acct2-bro] 2026-11-29 audit C11 (cod3_native_texture_address): each mesh draw's textures read past their edges
// as the game's own sampler states say. tx1 (the rn54a census on 14 campaign levels, nat1129/res-tx1.txt): of the
// samplers the native draws bind, 20,631 say AddressU = AddressV = Wrap, 632 Clamp (the environment maps and cubes,
// the P-47's propeller, the GMC truck's glass), 74 Border (every vehicle's wheels, "Diffuse_clamped (w/ Alpha)", border
// color 0) and 7,042 have no state text (the lightmaps). Natively each was clamped at its edge by the sampler and
// repeated past it by mesh.frag: a repeating texture's edge texels weren't blended with its other side's, as
// Direct3D's WRAP blends them, and a clamped or bordered one was repeated where the game holds its edge or cuts it
// away. ForDraw gives the draw's ngl_vk address field (ngl_vk.h NGL_VK_ADDRESS_*) for each texture field.
#if defined(NGL_VK_DRAW_ADDRESS)
namespace texaddr {
// A state text's addressing: WRAP when AddressU and AddressV are both Wrap (a key the text leaves out is Direct3D's
// default, Wrap), CLAMP or BORDER when both are that, else AS_BEFORE (Mirror, a mix, or no text at all).
uint32_t Code(const std::string& text) {
  if (text.empty()) return NGL_VK_ADDRESS_AS_BEFORE;
  const std::string low = Lower(text);
  const auto value = [&](const char* key) -> std::string {
    const size_t at = low.find(key);
    if (at == std::string::npos) return "wrap";
    size_t from = low.find('=', at);
    if (from == std::string::npos) return "";
    ++from;
    while (from < low.size() && low[from] == ' ') ++from;
    size_t to = from;
    while (to < low.size() && std::isalpha(static_cast<unsigned char>(low[to]))) ++to;
    return low.substr(from, to - from);
  };
  const std::string u = value("addressu"), v = value("addressv");
  if (u != v) return NGL_VK_ADDRESS_AS_BEFORE;
  return u == "wrap" ? NGL_VK_ADDRESS_WRAP
         : u == "clamp" ? NGL_VK_ADDRESS_CLAMP
         : u == "border" ? NGL_VK_ADDRESS_BORDER
                         : NGL_VK_ADDRESS_AS_BEFORE;
}
// The material's code for NGL texture `texture`: the first slot holding it; AS_BEFORE when none does
uint32_t OfTexture(uint8_t* base, const TextureList& textures, uint32_t texture) {
  const TextureSlot* slot = textures.Holding(texture);
  if (!slot) return NGL_VK_ADDRESS_AS_BEFORE;
  static thread_local TextAnswers<uint32_t> answers;
  const SamplerParameter parameter(base, slot->parameter);
  return parameter.Told(answers, [&] { return Code(parameter.StateText()); });
}
// The draw's address field: each texture field's ngl_vk texture taken back to its NGL texture (g_texture_owner) and
// looked up in the material (the color map's set of looks, side49, stands for a look taken from it). The lightmap and
// the third texture are left as before (the lightmaps have no state text). 0 when off.
uint32_t ForDraw(uint8_t* base, uint32_t material, uint32_t looks, const ngl_vk_mesh_draw& d) {
  if (!REXCVAR_GET(cod3_native_texture_address)) return 0;
  const TextureList textures(base, material);
  const auto code = [&](uint32_t id) -> uint32_t {
    if (!id) return NGL_VK_ADDRESS_AS_BEFORE;
    const uint32_t owner = FactsOfTexture(id).owner;
    if (!owner) return NGL_VK_ADDRESS_AS_BEFORE;
    uint32_t c = OfTexture(base, textures, owner);
    if (c == NGL_VK_ADDRESS_AS_BEFORE && looks && id == d.texture) c = OfTexture(base, textures, looks);
    return c;
  };
  return NGL_VK_ADDRESS_TAG | code(d.texture) << NGL_VK_ADDRESS_AT_TEXTURE |
         code(d.blend_texture) << NGL_VK_ADDRESS_AT_BLEND_TEXTURE |
         code(d.env_texture) << NGL_VK_ADDRESS_AT_ENV_TEXTURE | code(d.normal_map) << NGL_VK_ADDRESS_AT_NORMAL_MAP |
         code(d.env_mask) << NGL_VK_ADDRESS_AT_ENV_MASK | code(d.specular_map) << NGL_VK_ADDRESS_AT_SPECULAR_MAP;
}
}  // namespace texaddr
#endif

// [rexglue-native thread2] 2026-12-01 weapon-p1 (WEAPON.md section 5, fix order 1-2): each texture's own filter, as
// the material's sampler state text says, the same text C11's texaddr reads (the effect's states, which the game's
// Direct3D effect writes into the fetch constant's filter fields). The census (acct2-bro/nat1129/res-tx1.txt, 14
// campaign levels) has MipFilter Linear or Point, MinFilter and MagFilter Linear or Anisotropic together, and
// MaxAnisotropy 2, 4 or 8; on every level the Anisotropic count equals the MaxAnisotropy 2 count (blkbrn 382 and 382,
// chambois 542/547 and 543), and the fetch-constant census (results/acct2-bro-1111/gp/kinds.txt) has aniso 2:1 and
// 4:1 only, never the 8:1 that the many "Linear, MaxAnisotropy 8" samplers (every gun's, e.g. the Garand's) would
// give: so MaxAnisotropy counts only under an Anisotropic filter, as in Direct3D 9. A key the text leaves out: that
// field is not told (the state NGL's own bind left, 0x8213F0B8's mode, isn't read here). The lightmaps have no text.
#if defined(NGL_VK_ALPHA_CUT) && !defined(NGL_VK_DRAW_CUT)  // tr8: drawcut's kill replaces this encoding
// [rexglue-native thread2] 2026-12-01 weapon-p1 (FOLIAGE.md F4b): the foliage pixel shader 958A306F47544AEF cuts
// with `add r0.w, r1.w, -c255.x; kill_gt c255.y, r0.w` (results/acct2-bro-1112/x237/dump-al4), c255 = (0.501961,
// 0, ...): a pixel dies where 0 > alpha - 0.501961, so alpha 128/255 is kept. mesh.frag's default (no cut of the
// draw's own) drops alpha <= 128/255, the oak's hardware GREATER test. ngl_vk's own cut keeps alpha above
// cut - 0.5/255 (alpha <= that is discarded), so the cut handed over is the float whose difference with 0.5/255,
// rounded as the GPU rounds a subtraction (correctly, the Vulkan rule for OpFSub), is the float just below the
// game's literal: then "alpha <= that" is exactly "alpha < literal". The literal's bits: 128/255 (0x3F008081) is
// taken; the dump prints six digits, so 0x3F008083 (the nearest float to 0.501961 written out) is still possible;
// one read of the shader's literal block settles it (weapon-p1/README.md, open 3). Exact for draws with fewer than
// four lights (the cut rides in the fourth's place); with four, the default.
namespace foliagekill {
constexpr uint32_t kLiteralBits = 0x3F008081u;
float Cut() {
  static const float cut = [] {
    float literal, below, half_step = 0.5f / 255.0f;
    std::memcpy(&literal, &kLiteralBits, sizeof literal);
    below = std::nextafter(literal, 0.0f);
    float pick = below + half_step;  // then the neighbors, until pick - half_step rounds to `below`
    for (int k = 0; k < 8 && pick - half_step != below; ++k) {
      pick = pick - half_step < below ? std::nextafter(pick, 1.0f) : std::nextafter(pick, 0.0f);
    }
    return pick - half_step == below ? pick : literal;
  }();
  return cut;
}
}  // namespace foliagekill
#endif
#if defined(NGL_VK_DRAW_SAMPLING)
namespace texfilter {
// A state text's sampling byte (ngl_vk.h NGL_VK_SAMPLING_*); 0 (not told) without a MipFilter of Linear or Point
uint8_t Code(const std::string& text) {
  if (text.empty()) return 0;
  const std::string low = Lower(text);
  const auto value = [&](const char* key) -> std::string {
    const size_t at = low.find(key);
    if (at == std::string::npos) return "";
    size_t from = low.find('=', at);
    if (from == std::string::npos) return "";
    ++from;
    while (from < low.size() && low[from] == ' ') ++from;
    size_t to = from;
    while (to < low.size() && std::isalnum(static_cast<unsigned char>(low[to]))) ++to;
    return low.substr(from, to - from);
  };
  const std::string mip = value("mipfilter"), min = value("minfilter"), mag = value("magfilter");
  if (mip != "linear" && mip != "point") return 0;
  uint8_t code = NGL_VK_SAMPLING_TOLD;
  if (mip == "point") code |= NGL_VK_SAMPLING_MIP_NEAREST;
  if (min == "point" && mag == "point") code |= NGL_VK_SAMPLING_NEAREST;
  if (min == "anisotropic" || mag == "anisotropic") {
    const int most = std::atoi(value("maxanisotropy").c_str());
    const uint32_t step = most >= 16 ? NGL_VK_ANISO_16 : most >= 8 ? NGL_VK_ANISO_8 : most >= 4 ? NGL_VK_ANISO_4
                          : most >= 2 ? NGL_VK_ANISO_2 : NGL_VK_ANISO_NONE;
    code |= static_cast<uint8_t>(step << NGL_VK_SAMPLING_ANISO_SHIFT);
  }
  return code;
}
// The material's byte for NGL texture `texture`: the first slot holding it; 0 when none does
uint8_t OfTexture(uint8_t* base, const TextureList& textures, uint32_t texture) {
  const TextureSlot* slot = textures.Holding(texture);
  if (!slot) return 0;
  static thread_local TextAnswers<uint8_t> answers;
  const SamplerParameter parameter(base, slot->parameter);
  return parameter.Told(answers, [&] { return Code(parameter.StateText()); });
}
// The draw's sampling fields: each texture field's ngl_vk texture taken back to its NGL texture (g_texture_owner) and
// looked up in the material, the color map's set of looks standing for a look taken from it (as texaddr::ForDraw).
// Untagged (as before) when cod3_debug_weapon_game_filters is off.
void ForDraw(uint8_t* base, uint32_t material, uint32_t looks, ngl_vk_mesh_draw& d) {
  d.sampling_tag = 0;
  std::memset(d.sampling, 0, sizeof d.sampling);
  if (!REXCVAR_GET(cod3_debug_weapon_game_filters)) return;
  const TextureList textures(base, material);
  const auto code = [&](uint32_t id) -> uint8_t {
    if (!id) return 0;
    const uint32_t owner = FactsOfTexture(id).owner;
    if (!owner) return 0;
    uint8_t c = OfTexture(base, textures, owner);
    if (!c && looks && id == d.texture) c = OfTexture(base, textures, looks);
    return c;
  };
  d.sampling[NGL_VK_SAMPLING_AT_TEXTURE] = code(d.texture);
  d.sampling[NGL_VK_SAMPLING_AT_BLEND_TEXTURE] = code(d.blend_texture);
  d.sampling[NGL_VK_SAMPLING_AT_LIGHTMAP] = code(d.lightmap);
  d.sampling[NGL_VK_SAMPLING_AT_BLEND_LIGHT] = code(d.blend_light);
  d.sampling[NGL_VK_SAMPLING_AT_ENV_TEXTURE] = code(d.env_texture);
  d.sampling[NGL_VK_SAMPLING_AT_ENV_MASK] = code(d.env_mask);
  d.sampling[NGL_VK_SAMPLING_AT_NORMAL_MAP] = code(d.normal_map);
  d.sampling[NGL_VK_SAMPLING_AT_SPECULAR_MAP] = code(d.specular_map);
  d.sampling_tag = NGL_VK_SAMPLING_TAG;
}
}  // namespace texfilter
#endif

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
