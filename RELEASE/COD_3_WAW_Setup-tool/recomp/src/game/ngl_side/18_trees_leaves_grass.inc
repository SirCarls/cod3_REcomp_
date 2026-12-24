// ngl_side/18_trees_leaves_grass.inc: part 18 of 33 of ngl_side.cpp, 1692 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [acct2-bro] 2026-11-13 rn78c: given the solid's geometry as MeshFor read it (SolidDraws skips its draws when that
// read fails; read here a second time before)
uint32_t SkinnedCorners(uint8_t* base, uint32_t surface, uint32_t object, uint64_t frame, const Geometry& geo) {
  const HelperLap helper_lap(2);  // rn78b (debug)
  t_skin_made = {};
  const std::string why;  // rn78c: (the read succeeded)
  if (geo.blend_indices < 0 || geo.blend_weights < 0 || geo.vertex_count > kMaxSkinnedCorners) {
    if (t_skin_watch) {  // rn40o
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 4) {
        REXLOG_INFO("cod3: ngl side: rn40o helmet surface {:08X} of object {:08X} isn't skinned: {}; blend indices "
                    "at {}, weights at {}, {} corners", surface, object, why.empty() ? "-" : why, geo.blend_indices,
                    geo.blend_weights, geo.vertex_count);
      }
    }
    return 0;
  }
  static std::atomic<int> probes{0};
  // [acct2-bro] 2026-11-13 rn78d: one buffer for the thread, kept (each skinned surface allocated, cleared and freed
  // its own; ngl_vk_frame_corners copies it)
  thread_local std::vector<float> t_corners;
  std::vector<float>& corners = t_corners;
  corners.assign(static_cast<size_t>(geo.vertex_count) * NGL_VK_CORNER_FLOATS, 0.0f);
  const uint32_t white = 0xFFFFFFFFu;
  const bool normals = REXCVAR_GET(cod3_debug_ngl_side_normals);
  SurfaceSkin skin(base, surface, object);  // side216
  const std::shared_ptr<const SkinSource> source = SkinSourceFor(base, surface, geo, normals);  // side218
  const SkinSource& src = *source;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    const float* r = &src.rest[static_cast<size_t>(i) * kRestFloats];
    const float* p = r;
    const float* n = &r[3];
    const bool has_normal = src.has_normal[i] != 0;
    if (!skin.ok() || !skin.SkinWith(src.slots[i], src.weights[i], p, c, has_normal ? n : nullptr, &c[8])) {
      std::memcpy(c, p, 3 * sizeof(float));
      if (has_normal) std::memcpy(&c[8], n, 3 * sizeof(float));
      ++t_skin_made.fallbacks;  // rn42a
    }
    for (int k = 0; k < 3; ++k) {  // rn42a
      t_skin_made.low[k] = i == 0 ? c[k] : std::min(t_skin_made.low[k], c[k]);
      t_skin_made.high[k] = i == 0 ? c[k] : std::max(t_skin_made.high[k], c[k]);
    }
    if (i == 0 && probes < 4) {
      ++probes;
      float direct[3] = {0, 0, 0};
      const bool ok = SkinPosition(base, surface, object, geo, at, p, false, direct);
      REXLOG_INFO("cod3: ngl side: frame {}: skinned surface {:08X} corner 0 ({:.1f}, {:.1f}, {:.1f}), slots {:08X} "
                  "weights {:08X}, bones {} at {:08X}: through the list ({:.1f}, {:.1f}, {:.1f}), slot as bone "
                  "{}({:.1f}, {:.1f}, {:.1f}); list {}", frame, surface, p[0], p[1], p[2],
                  g::ReadU32(base, at + static_cast<uint32_t>(geo.blend_indices)),
                  g::ReadU32(base, at + static_cast<uint32_t>(geo.blend_weights)),
                  g::ReadU32(base, object + kObjectBoneCount), g::ReadU32(base, object + kObjectBones), c[0], c[1],
                  c[2], ok ? "" : "(none) ", direct[0], direct[1], direct[2],
                  Words(base, surface + kSurfaceBones, 8));
    }
    std::memcpy(&c[3], &r[6], 4 * sizeof(float));  // side218: both texture coordinates, kept
    std::memcpy(&c[7], &white, 4);
  }
  // [rexglue-native] 2026-11-10 rn40o: rn40n drew the helmets taken as 5931940F174EA055 in magenta and none showed:
  // where their corners go. For a helmet (t_skin_watch, set by the caller), the bounds of the rest corners and of the
  // skinned ones, whether its bones were found, and its counts (debug only, 8 lines).
  if (t_skin_watch) {
    static std::atomic<int> shown{0};
    if (shown.fetch_add(1, std::memory_order_relaxed) < 8) {
      float low[2][3], high[2][3];
      for (int k = 0; k < 2; ++k) {
        for (int i = 0; i < 3; ++i) {
          low[k][i] = 1e30f;
          high[k][i] = -1e30f;
        }
      }
      for (uint32_t v = 0; v < geo.vertex_count; ++v) {
        const float* rest = &src.rest[static_cast<size_t>(v) * kRestFloats];
        const float* skinned = &corners[static_cast<size_t>(v) * NGL_VK_CORNER_FLOATS];
        for (int i = 0; i < 3; ++i) {
          low[0][i] = std::min(low[0][i], rest[i]);
          high[0][i] = std::max(high[0][i], rest[i]);
          low[1][i] = std::min(low[1][i], skinned[i]);
          high[1][i] = std::max(high[1][i], skinned[i]);
        }
      }
      REXLOG_INFO("cod3: ngl side: rn40o helmet surface {:08X} of object {:08X} (frame {}): {} corners, {} indices, "
                  "bones found {}; rest from {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}; skinned from {:.1f} {:.1f} "
                  "{:.1f} to {:.1f} {:.1f} {:.1f}",
                  surface, object, frame, geo.vertex_count, geo.index_count, skin.ok() ? 1 : 0, low[0][0], low[0][1],
                  low[0][2], high[0][0], high[0][1], high[0][2], low[1][0], low[1][1], low[1][2], high[1][0],
                  high[1][1], high[1][2]);
    }
  }
  // [acct2-bro] 2026-11-12 rn57c (debug): this pose against the two frames before
  if (REXCVAR_GET(cod3_debug_ngl_side_flicker) > 0) {
    WatchPose(base, surface, object, frame);
    pose_watch::Note(base, object, frame);  // rn59a
    pose_watch::Made(base, object, geo.vertex_count, t_skin_made.fallbacks, t_skin_made.low,  // rn59b
                     t_skin_made.high);
  }
  t_skin_made.ok = skin.ok();  // rn42a
  t_skin_made.corners = geo.vertex_count;
  if (helper_lap.on) g_skinned_corners.fetch_add(geo.vertex_count, std::memory_order_relaxed);  // rn78b (debug)
  return caps::FrameCorners(corners.data(), geo.vertex_count);  // [acct2-bro] 2026-11-29 C12
}

// rn42a (owner 09:03: on St-Bert "that burnt slab ... was the bottom of the car/tank we're in. Also the NPC poses are
// wrong when there are in that same car/tank"): each skinned surface of an object near the eye (its origin under 1000
// units deep in the view), on the frames saved from 1350 to 2400, once a surface each 300 frames, up to 120 lines:
// its color map, the object's place, whether its bones were found, the corners left at rest, the bones posed (and of
// those, how many collapsed to under 0.001 scale or aren't numbers: how a hidden part might be posed), and where the
// skinned corners went in the object's space (debug only)
void LogNearSkinned(uint8_t* base, uint32_t object, uint32_t surface, uint32_t color, const ngl_vk_mesh_draw& d,
                    const float* view_projection, uint64_t frame) {
  if (g_quiet || frame < 1350 || frame > 2400 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  float clip[4] = {};
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 3; ++row) clip[column] += d.world[12 + row] * view_projection[4 * row + column];
    clip[column] += view_projection[12 + column];
  }
  if (!(clip[3] > -200.0f && clip[3] < 1000.0f)) return;
  static std::mutex mutex;
  static std::vector<uint64_t> seen;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const uint64_t key = uint64_t{surface} << 16 | (frame / 300);
    if (seen.size() >= 120 || std::find(seen.begin(), seen.end(), key) != seen.end()) return;
    seen.push_back(key);
  }
  const std::string name = GameTexture(base, color).Name("-");
  const uint32_t posed = g::ReadU32(base, object + kObjectBoneCount), bones = g::ReadU32(base, object + kObjectBones);
  uint32_t flat = 0, odd = 0, first_flat = 0xFFFF;
  if (GameData(bones) && posed <= 512) {  // [rexglue-native-mem] 2026-11-11
    for (uint32_t b = 0; b < posed; ++b) {
      float scale = 0.0f;
      bool finite = true;
      for (uint32_t e = 0; e < 12; ++e) {
        const float v = g::ReadF32(base, bones + b * 64 + 4 * e);
        finite = finite && std::isfinite(v);
        if (e < 3) scale += v * v;
      }
      if (!finite) {
        ++odd;
      } else if (scale < 1e-6f) {
        if (!flat) first_flat = b;
        ++flat;
      }
    }
  }
  REXLOG_INFO("cod3: ngl side: rn42a near skinned surface {:08X} of object {:08X} (frame {}, {:.0f} deep): color map "
              "{}, at {:.1f} {:.1f} {:.1f}; bones {} ({} posed at {:08X}; {} collapsed, first {}, {} not numbers); {} "
              "of {} corners at rest; skinned from {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}; surface bones:{}",
              surface, object, frame, clip[3], name, d.world[12], d.world[13], d.world[14],
              t_skin_made.ok ? "found" : "NOT found", posed, bones, flat, first_flat, odd, t_skin_made.fallbacks,
              t_skin_made.corners, t_skin_made.low[0], t_skin_made.low[1], t_skin_made.low[2], t_skin_made.high[0],
              t_skin_made.high[1], t_skin_made.high[2], Words(base, surface + kSurfaceBones, 8));
}

// [rexglue-native] 2026-11-10 rn44n (debug only; cod3_debug_ngl_side_reach_from, see there): the part of the screen
// looked at, in ngl_vk's -1..1 (x to the right), and the frames
constexpr float kReachLeft = 0.3f, kReachRight = 1.0f, kReachLow = -0.6f, kReachHigh = 0.6f;
bool ReachFrame(uint64_t frame) {
  const int32_t from = REXCVAR_GET(cod3_debug_ngl_side_reach_from);
  return !g_quiet && from > 0 && REXCVAR_GET(cod3_debug_ngl_side) && frame >= static_cast<uint64_t>(from) &&
         frame < static_cast<uint64_t>(from) + 450;
}

// rn44n: a model draw's origin through the camera it is drawn with: how deep in the view (ngl_vk's w), its depth
// (z / w, what the depth test compares) and where on the screen, with its color map's name and how its alpha is
// used; only origins in the looked-at part of the screen and under 3000 deep, up to 200 lines a frame.
void LogModelReach(uint8_t* base, uint32_t object, uint32_t surface, uint32_t color, const ngl_vk_mesh_draw& d,
                   bool skinned, bool front, uint64_t frame) {
  if (!ReachFrame(frame)) return;
  const float* m = d.view_projection;
  float clip[4];
  for (int c = 0; c < 4; ++c) {
    clip[c] = m[c] * d.world[12] + m[4 + c] * d.world[13] + m[8 + c] * d.world[14] + m[12 + c];
  }
  if (!(clip[3] > 1.0f && clip[3] < 3000.0f)) return;
  const float x = clip[0] / clip[3], y = clip[1] / clip[3];
  if (x < kReachLeft || x > kReachRight || y < kReachLow || y > kReachHigh) return;
  {
    static std::mutex mutex;
    static uint64_t counted = 0;
    static uint32_t lines = 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (counted != frame) {
      counted = frame;
      lines = 0;
    }
    if (lines >= 200) return;
    ++lines;
  }
  const std::string name = GameTexture(base, color).Name("-");
  REXLOG_INFO("cod3: ngl side: rn44n model (frame {}): object {:08X} surface {:08X}, {}{}, color map {}, alpha {} "
              "(0 opaque, 1 tested, 2 blended), mesh {}, at {:.1f} {:.1f} {:.1f}: {:.1f} deep, depth {:.6f}, on screen "
              "{:.3f} {:.3f}",
              frame, object, surface, front ? "front " : "", skinned ? "skinned" : "rigid", name,
              static_cast<int>(d.alpha), d.mesh, d.world[12], d.world[13], d.world[14], clip[3], clip[2] / clip[3], x,
              y);
}

// One corner of a draw followed through: the surface's first vertex, in the world and in clip space, to check the
// matrices against the picture.
void Probe(uint8_t* base, uint64_t frame, uint32_t surface, const ngl_vk_mesh_draw& d) {
  Geometry geo;
  std::string why;
  if (!ReadGeometry(base, surface, geo, why)) return;
  const uint32_t at = geo.vertices + geo.vertex_start * geo.stride + static_cast<uint32_t>(geo.position);
  const float p[4] = {VertexFloat(base, at, geo.endian), VertexFloat(base, at + 4, geo.endian),
                      VertexFloat(base, at + 8, geo.endian), 1.0f};
  float world[4], clip[4];
  for (int column = 0; column < 4; ++column) {
    world[column] = 0.0f;
    for (int row = 0; row < 4; ++row) world[column] += p[row] * d.world[4 * row + column];
  }
  for (int column = 0; column < 4; ++column) {
    clip[column] = 0.0f;
    for (int row = 0; row < 4; ++row) clip[column] += world[row] * d.view_projection[4 * row + column];
  }
  const float w = clip[3] != 0.0f ? clip[3] : 1.0f;
  float u0, v0, u1, v1;
  VertexUv(base, at - static_cast<uint32_t>(geo.position), geo, 0, &u0, &v0);
  VertexUv(base, at - static_cast<uint32_t>(geo.position), geo, 1, &u1, &v1);
  REXLOG_INFO("cod3: ngl side: surface {:08X}: stride {}, position at {}, uv0 at {}{} ({:.3f}, {:.3f}), uv1 at {}{} "
              "({:.3f}, {:.3f}), texture {}", surface, geo.stride, geo.position, geo.uv[0],
              geo.uv_half[0] ? " (16-bit)" : "", u0, v0, geo.uv[1], geo.uv_half[1] ? " (16-bit)" : "", u1, v1,
              d.texture);
  REXLOG_INFO("cod3: ngl side: frame {}: surface {:08X}'s first corner ({:.1f}, {:.1f}, {:.1f}): world ({:.1f}, "
              "{:.1f}, {:.1f}), clip ({:.2f}, {:.2f}, {:.2f}, {:.2f}), on screen ({:.3f}, {:.3f}) depth {:.4f}",
              frame, surface, p[0], p[1], p[2], world[0], world[1], world[2], clip[0], clip[1], clip[2], clip[3],
              clip[0] / w, clip[1] / w, clip[2] / w);
}

// side93: a skinned surface of the front scene (the first-person arms, missing from the native picture): its first
// corner skinned, then through world x view-projection (what ngl_vk is handed) and through the object's own +0x40 (its
// world-view-projection, as the gun's), with the object's position and bone 0's translation, to see which space the
// bones leave a vertex in.
// side95: also once for a skinned surface of the world (a soldier, drawn right), to set its bones beside the arms'.
void ProbeFrontSkinned(uint8_t* base, uint32_t surface, uint32_t object, const ngl_vk_mesh_draw& d, bool front) {
  static std::mutex probed_mutex;
  static std::unordered_set<uint32_t> probed;
  static int world_probed = 0;
  {
    std::lock_guard lock(probed_mutex);
    if (!front && world_probed >= 1) return;
    if (probed.size() >= 6 || !probed.insert(surface).second) return;
    world_probed += !front;
  }
  Geometry geo;
  std::string why;
  if (!ReadGeometry(base, surface, geo, why) || geo.blend_indices < 0 || geo.blend_weights < 0) return;
  const uint32_t at = geo.vertices + geo.vertex_start * geo.stride;
  float p[3], s[3] = {0.0f, 0.0f, 0.0f};
  for (int k = 0; k < 3; ++k) p[k] = VertexFloat(base, at + static_cast<uint32_t>(geo.position) + 4 * k, geo.endian);
  const bool skinned = SkinPosition(base, surface, object, geo, at, p, true, s);
  float wvp[16], own[16];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k) sum += d.world[4 * r + k] * d.view_projection[4 * k + c];
      wvp[4 * r + c] = sum;
      own[4 * r + c] = g::ReadF32(base, object + 0x40 + 4 * static_cast<uint32_t>(4 * r + c));
    }
  }
  auto clip = [&](const float* m, float out[4]) {
    for (int c = 0; c < 4; ++c) out[c] = s[0] * m[c] + s[1] * m[4 + c] + s[2] * m[8 + c] + m[12 + c];
  };
  float a[4], b[4];
  clip(wvp, a);
  clip(own, b);
  const uint32_t bones = g::ReadU32(base, object + kObjectBones);
  float bone0[3] = {0.0f, 0.0f, 0.0f};
  if (GameData(bones)) {  // [rexglue-native-mem] 2026-11-11
    for (int k = 0; k < 3; ++k) bone0[k] = g::ReadF32(base, bones + 48 + 4 * static_cast<uint32_t>(k));
  }
  auto ndc = [](const float v[4], int i) { return v[3] != 0.0f ? v[i] / v[3] : 0.0f; };
  REXLOG_INFO("cod3: ngl side: {} skinned surface {:08X} of object {:08X}: corner 0 ({:.2f}, {:.2f}, {:.2f}) "
              "skinned{} ({:.2f}, {:.2f}, {:.2f}); object at ({:.1f}, {:.1f}, {:.1f}); bone 0 at ({:.2f}, {:.2f}, "
              "{:.2f}); through world x view-projection: w {:.3f}, on screen ({:.3f}, {:.3f}); through +0x40: w "
              "{:.3f}, on screen ({:.3f}, {:.3f})", front ? "front" : "world", surface, object, p[0], p[1], p[2], skinned ? "" : " (failed)", s[0],
              s[1], s[2], d.world[12], d.world[13], d.world[14], bone0[0], bone0[1], bone0[2], a[3], ndc(a, 0),
              ndc(a, 1), b[3], ndc(b, 0), ndc(b, 1));
  // side94: the numbers themselves, to work out the arms' space offline: the object's matrix, bone 0's pose and its
  // inverse bind pose, and the scene's view-projection, row by row
  auto rows = [&](uint32_t at, int count, int stride_words) {
    std::string text;
    char item[24];
    for (int r = 0; r < count; ++r) {
      for (int c = 0; c < 4; ++c) {
        const uint32_t word = static_cast<uint32_t>(stride_words * r + c);
        std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, at + 4 * word));
        text += item;
      }
      text += r + 1 < count ? " |" : "";
    }
    return text;
  };
  std::string vp;
  char item[24];
  for (int k = 0; k < 16; ++k) {
    std::snprintf(item, sizeof item, " %.4g%s", d.view_projection[k], k % 4 == 3 && k < 15 ? " |" : "");
    vp += item;
  }
  const uint32_t model = g::ReadU32(base, object + kObjectModel);
  const uint32_t skeleton = Readable(model) ? g::ReadU32(base, model + kModelSkeleton) : 0;
  const uint32_t records = Readable(skeleton) ? g::ReadU32(base, skeleton + kSkeletonBones) : 0;
  REXLOG_INFO("cod3: ngl side: {} skinned object {:08X}: matrix{}; bone 0 pose{}; bone 0 inverse bind{}; "
              "view-projection{}", front ? "front" : "world", object, rows(object, 4, 4),
              GameData(bones) ? rows(bones, 4, 4) : std::string(" -"),  // [rexglue-native-mem] 2026-11-11
              Readable(records) ? rows(records + kBoneInverseBind, 4, 4) : std::string(" -"), vp);
}

// ---------------------------------------------------------------------------------------------------------------
// SpeedTree (runs side23-24). A tree node's record (node +0x0C) is {kind, ?, ?, the tree}: kind 0x8207B7E0 draws
// the tree's branches (sub_823F5C80), 0x8207B7F8 its fronds (sub_823F5868), 0x8207B810 its leaves (sub_823F5028,
// not drawn yet). Branches and fronds are each one vertex buffer and, by level of detail, an index buffer of 32-bit
// indices drawn as one triangle strip (sub_820C7818, type 6) whose length is a 16-bit number in the lengths list.
// A vertex starts with a float4 position in the tree's own space (z up); the base texture's u, v are at +32
// (strides 0x74 and 0x4C, from the vertex format globals 0x82A1B8F4 and 0x82A1B8E8). The tree's instances are a list
// from tree +0x10 (next at +0x98); each has its position at +0x10, its turn about z in degrees at +0x20 and its
// scale at +0x24 (sent to the vertex shader; the game picks a level of detail per instance, here it's always 0).
#if defined(COD3_MP)
constexpr uint32_t kTreeBranches = 0x8207A748, kTreeFronds = 0x8207A760, kTreeLeaves = 0x8207A778;  // (1 of 1)
#else
constexpr uint32_t kTreeBranches = 0x8207B7E0, kTreeFronds = 0x8207B7F8, kTreeLeaves = 0x8207B810;
#endif
constexpr uint32_t kTreeRecordTree = 0x0C;
constexpr uint32_t kTreeFirstInstance = 0x10;
constexpr uint32_t kInstancePosition = 0x10, kInstanceTurn = 0x20, kInstanceScale = 0x24, kInstanceNext = 0x98;
constexpr uint32_t kMaxTreeInstances = 1024;
constexpr uint32_t kTreeUv = 32;

struct TreePart {
  const char* name;
  uint32_t buffer, index_buffers, lengths, vertices, stride, texture;
  uint32_t normal, shadow_uv;  // rn46b: where a vertex keeps its normal and its self-shadow map coordinates (bytes)
};
// The texture words are a guess to check: branches set tree +0x2B0 and +0x2E8, fronds +0x2CC and +0x2E8.
// rn46b: by the vertex shaders' fetches (96D13BFAAAA67E74: the self-shadow coordinates at word 20 and three unit
// vectors at words 14, 17 and 26; 595E3214CCE87ABB: the coordinates at word 14, the normal at word 16).
// rn46c: the branches' normal is the vector at word 26 (byte 104): the vertex shader hands the pixel shader the light
// against the vectors at 17, 14 and 26 as x, y and z, and the pixel shader's normal map is (0 0 1) where flat. The
// one at word 14 (rn46b took it) runs along the trunk: every trunk corner then faced up (lvl e: 0.007 -0.002 1.000).
const TreePart kBranchPart{"branches", 0x1C8, 0x1CC, 0x1D0, 0x54, 0x74, 0x2B0, 104, 80};
const TreePart kFrondPart{"fronds", 0x1D4, 0x1D8, 0x1DC, 0xAC, 0x4C, 0x2CC, 64, 56};
// Leaves: buffer = the list of vertex buffers by level, lengths = the list of level records (see LeafMesh).
const TreePart kLeafPart{"leaves", 0x1E0, 0, 0xF8, 0, 0x6C, 0x2CC, 0, 0};

// The heap's virtual pages, where the trees keep their D3D buffer headers: followed only where the game's own draw
// follows them.
bool Heap(uint32_t address) { return !(address & 3) && address >= 0x40000000u && address < 0x80000000u; }

std::unordered_map<uint64_t, uint32_t> g_tree_meshes;   // tree << 32 | part's buffer word -> mesh (0: not drawable)
// [native1201] 2026-12-01 H2b: the Direct3D buffers each g_tree_meshes key was read from (its vertex buffer and its
// level's index buffer headers), so a freed buffer finds the tree meshes made from it (FreedApply); a key alone names
// only the tree and the part
struct TreeSources {
  uint32_t vertex_header = 0, index_header = 0;
};
std::unordered_map<uint64_t, TreeSources> g_tree_sources;  // [native1201] 2026-12-01 same keys as g_tree_meshes
std::unordered_map<uint32_t, uint32_t> g_d3d_textures;  // D3D texture -> ngl_vk texture (0: not drawable)

// An ngl_vk texture for a word that is an NGL texture or a bare D3D texture (fetch constant at +0x1C), else 0.
uint32_t AnyTextureFor(uint8_t* base, uint32_t word) {
  if (IsTexture(base, word)) return TextureFor(base, word);
  // [rexglue-native-mem] 2026-11-11: ReadableHere (the heap is let through here, so no refusal to note)
  if (!(ReadableHere(word) || Heap(word)) || (g::ReadU32(base, word + kFetchConstant) & 3) != 2) return 0;
  const auto found = g_d3d_textures.find(word);
  if (found != g_d3d_textures.end()) return found->second;
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0, id = 0;
  std::string why;
  if (Decode(base, word, bgra, width, height, why)) {
    id = ngl_vk_texture(bgra.data(), width, height);
    if (id && HasCutOut(bgra)) g_cut_out.insert(id);
    if (DebugDumps()) {  // dumpgate: every tree's new texture was saved in every native game
      for (size_t i = 0; i + 3 < bgra.size(); i += 4) std::swap(bgra[i], bgra[i + 2]);
      char name[64];
      std::snprintf(name, sizeof name, "ngl-side-d3d-%08X.ppm", word);
      SavePpm(ScreenshotFolder() / name, bgra.data(), width, height);
    }
  }
  REXLOG_INFO("cod3: ngl side: D3D texture {:08X}: {}x{} {}", word, width, height, id ? "made" : why.c_str());
  g_d3d_textures[word] = id;
  return id;
}

// [acct2-bro] 2026-11-22 rn115c: level, the level whose strip is drawn (0, the nearest, as before; the others for the
// game's own level of each instance, see GameTreeLevel). The game makes the tables once at load (0x823EF820): a level's
// entry in index_buffers is an index buffer holding the level's first strip (0 where the level has none), its u16 in
// lengths that strip's length; every level draws from the part's one vertex buffer. A level's mesh keeps only the
// vertices its strip uses (level 0 keeps its key and all its vertices, as before).
constexpr uint32_t kTreeLevels = 8;
uint32_t TreeMesh(uint8_t* base, uint32_t tree, const TreePart& part, std::string& why, uint32_t level = 0) {
  if (level >= kTreeLevels) {
    why = "no such level";
    return 0;
  }
  const uint64_t key = static_cast<uint64_t>(tree) << 32 | level << 16 | part.buffer;
  const auto found = g_tree_meshes.find(key);
  if (found != g_tree_meshes.end()) {
    if (!found->second) why = "left out before";
    return found->second;
  }
  uint32_t& mesh = g_tree_meshes[key];
  const uint32_t buffer = g::ReadU32(base, tree + part.buffer);
  const uint32_t index_buffers = g::ReadU32(base, tree + part.index_buffers);
  const uint32_t lengths = g::ReadU32(base, tree + part.lengths);
  const uint32_t count = g::ReadU32(base, tree + part.vertices);
  if (!Heap(buffer) || !Readable(index_buffers) || !Readable(lengths) || count < 3 || count > 65535) {
    why = "no buffers";
    return 0;
  }
  // rn115c: this level's entries (the u16 read inside its aligned word: Readable() takes words)
  if (level && (!Readable(index_buffers + 4 * level) || !Readable(lengths + 4 * (level / 2)))) {
    why = "rn115c no tables for the level";
    return 0;
  }
  const uint32_t vertices = GuestAddress(g::ReadU32(base, buffer + kBufferFetch) & ~3u);
  const uint32_t first = g::ReadU32(base, index_buffers + 4 * level);
  if (level && !first) {
    why = "rn115c a level without a strip";
    return 0;
  }
  if (!Physical(vertices) || !Heap(first)) {
    why = "buffers outside memory";
    return 0;
  }
  const uint32_t indices = GuestAddress(g::ReadU32(base, first + 0x18));
  g_tree_sources[key] = TreeSources{buffer, first};  // [native1201] 2026-12-01 H2b (made or left out, the same)
  const uint32_t index_bytes = g::ReadU32(base, first + 0x1C);
  const uint32_t length = U16(base, lengths + 2 * level);
  if (!Physical(indices) || length < 3 || length * 4 > index_bytes) {
    why = "a strip longer than its index buffer";
    return 0;
  }
  // [acct2-bro] 2026-11-22 rn115d: a level whose strip is level 0's own (the same length and the same indices word for
  // word: x316 saw some trees' levels 1-5 so) draws level 0's mesh, made before (the part's mesh), not a copy of it.
  // Looked up with find(), so the map gets nothing new here and mesh above stays a good reference. The meshes are only
  // ever freed together (ngl_vk_forget, then g_tree_meshes.clear()), so two keys may name one mesh.
  if (level) {
    const auto zero = g_tree_meshes.find(static_cast<uint64_t>(tree) << 32 | part.buffer);
    const uint32_t first0 = g::ReadU32(base, index_buffers);
    if (zero != g_tree_meshes.end() && zero->second && Heap(first0)) {
      const uint32_t indices0 = GuestAddress(g::ReadU32(base, first0 + 0x18));
      const uint32_t index_bytes0 = g::ReadU32(base, first0 + 0x1C);
      bool same = U16(base, lengths) == length && Physical(indices0) && length * 4 <= index_bytes0;
      for (uint32_t k = 0; same && indices0 != indices && k < length; ++k) {
        same = GpuU32(base, indices0 + 4 * k) == GpuU32(base, indices + 4 * k);
      }
      if (same) {
        mesh = zero->second;
        static int shown_same = 0;  // the first eight
        if (shown_same < 8) {
          ++shown_same;
          REXLOG_INFO("cod3: ngl side: rn115d tree {:08X} {} level {}: its strip ({}) is level 0's: level 0's mesh {}",
                      tree, part.name, level, length, mesh);
        }
        return mesh;
      }
    }
  }
  std::vector<float> corners(static_cast<size_t>(count) * NGL_VK_CORNER_FLOATS, 0.0f);
  const uint32_t white = 0xFFFFFFFFu;
  uint32_t with_normal = 0;  // rn46b
  float first_normal[3] = {};
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = vertices + i * part.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    for (int k = 0; k < 3; ++k) c[k] = VertexFloat(base, at + 4 * k, 2);  // big-endian floats (side138: GPU data)
    c[3] = VertexFloat(base, at + kTreeUv, 2);
    c[4] = VertexFloat(base, at + kTreeUv + 4, 2);
    if (!std::isfinite(c[0]) || !std::isfinite(c[1]) || !std::isfinite(c[2])) {
      why = "positions not numbers";
      return 0;
    }
    std::memcpy(&c[7], &white, 4);
    // rn46b: the corner's own normal (kept when it is one: about a unit long), and its self-shadow map coordinates
    // in the lightmap's place (not read by a shader yet)
    if (part.normal && part.normal + 12 <= part.stride) {
      float n[3];
      for (int k = 0; k < 3; ++k) n[k] = VertexFloat(base, at + part.normal + 4 * k, 2);
      const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      if (std::isfinite(length) && length > 0.5f && length < 1.5f) {
        for (int k = 0; k < 3; ++k) c[8 + k] = n[k] / length;
        if (!with_normal) std::memcpy(first_normal, n, sizeof first_normal);
        ++with_normal;
      }
    }
    if (part.shadow_uv && part.shadow_uv + 8 <= part.stride) {
      const float su = VertexFloat(base, at + part.shadow_uv, 2), sv = VertexFloat(base, at + part.shadow_uv + 4, 2);
      if (std::isfinite(su) && std::isfinite(sv)) {
        c[5] = su;
        c[6] = sv;
      }
    }
  }
  std::vector<uint16_t> list;  // the strip as a triangle list, its joining (degenerate) triangles left out
  list.reserve(static_cast<size_t>(length) * 3);
  for (uint32_t k = 0; k + 2 < length; ++k) {
    uint32_t a = GpuU32(base, indices + 4 * k), b = GpuU32(base, indices + 4 * k + 4);
    const uint32_t c = GpuU32(base, indices + 4 * k + 8);
    if (a >= count || b >= count || c >= count) {
      why = "indices past the vertices";
      return 0;
    }
    if (a == b || b == c || a == c) continue;
    if (k & 1) std::swap(a, b);
    list.push_back(static_cast<uint16_t>(a));
    list.push_back(static_cast<uint16_t>(b));
    list.push_back(static_cast<uint16_t>(c));
  }
  if (level) {  // rn115c: a far level's mesh, the vertices its strip uses (renumbered in the order first used)
    if (list.empty()) {
      why = "rn115c a level's strip of no triangles";
      return 0;
    }
    std::vector<int32_t> number(count, -1);
    std::vector<float> used;
    uint32_t kept = 0;
    for (uint16_t& i : list) {
      if (number[i] < 0) {
        number[i] = static_cast<int32_t>(kept++);
        const auto from = corners.begin() + static_cast<std::ptrdiff_t>(i) * NGL_VK_CORNER_FLOATS;
        used.insert(used.end(), from, from + NGL_VK_CORNER_FLOATS);
      }
      i = static_cast<uint16_t>(number[i]);
    }
    mesh = ngl_vk_mesh(used.data(), kept, list.data(), static_cast<uint32_t>(list.size()));
    if (!mesh) why = "ngl_vk has no room";
    static int shown_levels = 0;  // the first eight
    if (shown_levels < 8) {
      ++shown_levels;
      REXLOG_INFO("cod3: ngl side: rn115c tree {:08X} {} level {}: strip of {} -> {} triangles on {} of {} vertices, "
                  "mesh {}", tree, part.name, level, length, list.size() / 3, kept, count, mesh);
    }
    return mesh;
  }
  mesh = ngl_vk_mesh(corners.data(), count, list.data(), static_cast<uint32_t>(list.size()));
  if (!mesh) why = "ngl_vk has no room";
  static int shown = 0, shown_fronds = 0;  // rn46c: the first six, and the first four fronds apart
  int& shown_here = part.stride == kFrondPart.stride ? shown_fronds : shown;
  if (shown_here < (part.stride == kFrondPart.stride ? 4 : 6)) {
    ++shown_here;
    const size_t middle = static_cast<size_t>(count / 2) * NGL_VK_CORNER_FLOATS;
    REXLOG_INFO("cod3: ngl side: tree {:08X} {}: {} vertices, strip of {} -> {} triangles, mesh {}; rn46b: {} with a "
                "normal (the first {:.3f} {:.3f} {:.3f}, the middle corner's {:.3f} {:.3f} {:.3f}), the first "
                "self-shadow coordinates {:.3f} {:.3f}, the middle corner's {:.3f} {:.3f} beside its map's {:.3f} "
                "{:.3f}", tree, part.name, count, length, list.size() / 3, mesh, with_normal, first_normal[0],
                first_normal[1], first_normal[2], corners[middle + 8], corners[middle + 9], corners[middle + 10],
                corners[5], corners[6], corners[middle + 5], corners[middle + 6], corners[middle + 3],
                corners[middle + 4]);
  }
  return mesh;
}

// A tree's leaves (side27). The game draws a level's leaves (a 72-byte record in the list at tree +0xF8: +4 its
// vertex buffer's number in the list at tree +0x1E0, +8 its leaf count) as six vertices a leaf (sub_820C78D0,
// a triangle list), turned to face the camera in the vertex shader. A leaf vertex (stride 0x6C) holds the leaf's
// center (float4 at 0, the tree's space), the atlas u, v and the corner's number 0-3 (at +32), and the leaf's width
// and height (at +48). Corner 0 is the top right, 1 top left, 2 bottom left, 3 bottom right. Here each leaf is two
// fixed crossed cards (in the x-z and y-z planes, both faces), so one mesh serves every instance and every camera.
// [acct2-bro] 2026-11-22 rn115a: level, the level record's number (0, the nearest, as before; the others for the game's
// own level of each instance, see GameLeafLevels), its mesh kept apart (level 0 keeps its key)
uint32_t LeafMesh(uint8_t* base, uint32_t tree, std::string& why, uint32_t level = 0) {
  if (level >= 8) {  // rn115a (GameLeafLevels gives under 8)
    why = "no such leaf level";
    return 0;
  }
  const uint64_t key = static_cast<uint64_t>(tree) << 32 | (level ? 0x80000000u | level << 16 : 0u) | kLeafPart.buffer;
  const auto found = g_tree_meshes.find(key);
  if (found != g_tree_meshes.end()) {
    if (!found->second) why = "left out before";
    return found->second;
  }
  uint32_t& mesh = g_tree_meshes[key];
  const uint32_t levels = g::ReadU32(base, tree + kLeafPart.lengths);
  const uint32_t buffers = g::ReadU32(base, tree + kLeafPart.buffer);
  if (!Readable(levels) || !Readable(levels + 72 * level + 8) || !Readable(buffers)) {  // rn115a: this level's record
    why = "no leaf levels";
    return 0;
  }
  const uint32_t record = levels + 72 * level;  // rn115a
  const uint32_t number = g::ReadU32(base, record + 4), leaves = g::ReadU32(base, record + 8);
  const uint32_t buffer = number < 8 ? g::ReadU32(base, buffers + 4 * number) : 0;
  if (!Heap(buffer) || leaves == 0 || leaves > 4096) {
    why = "no leaf buffer";
    return 0;
  }
  g_tree_sources[key] = TreeSources{buffer, 0};  // [native1201] 2026-12-01 H2b (a leaf mesh: one vertex buffer)
  const uint32_t vertices = GuestAddress(g::ReadU32(base, buffer + kBufferFetch) & ~3u);
  if (!Physical(vertices)) {
    why = "leaf buffer outside memory";
    return 0;
  }
  static const float kCorner[4][2] = {{0.5f, 0.5f}, {-0.5f, 0.5f}, {-0.5f, -0.5f}, {0.5f, -0.5f}};
  std::vector<float> corners;
  std::vector<uint16_t> list;
  corners.reserve(static_cast<size_t>(leaves) * 8 * NGL_VK_CORNER_FLOATS);
  const uint32_t white = 0xFFFFFFFFu;
  const bool leaf_light = REXCVAR_GET(cod3_debug_ngl_side_leaf_light);  // rn41x
#if defined(NGL_VK_BILLBOARD)
  const bool cards = REXCVAR_GET(cod3_debug_ngl_side_leaf_cards);  // [rexglue-native-world] 2026-11-11 w1
#else
  const bool cards = false;  // [rexglue-native-world] 2026-11-11 w1: this ngl_vk can't turn cards
#endif
  for (uint32_t leaf = 0; leaf < leaves && leaf < 65536 / 8; ++leaf) {
    float u[4] = {0, 0, 0, 0}, v[4] = {0, 0, 0, 0}, center[3] = {0, 0, 0}, size[2] = {0, 0};
    // rn41x: the leaf's normal (the float3 at +96) and dimming (the float at +76: the w of the float4 at +64, which
    // 51732ACF1B6A87C5 multiplies its lights by), the same in its six vertices
    float normal[3] = {0, 0, 0}, dim = 1.0f;
    float corner_normal[4][3] = {}, pivot[2] = {0, 0};  // [rexglue-native-world] 2026-11-11 w1
    bool seen[4] = {false, false, false, false};
    for (uint32_t k = 0; k < 6; ++k) {
      const uint32_t at = vertices + (leaf * 6 + k) * kLeafPart.stride;
      const int corner = static_cast<int>(g::ReadF32(base, at + 40));
      if (corner < 0 || corner > 3) continue;
      seen[corner] = true;
      u[corner] = g::ReadF32(base, at + 32);
      v[corner] = g::ReadF32(base, at + 36);
      // [rexglue-native-world] 2026-11-11 w1: each corner's own normal (the game's leaves are rounded: the four
      // corners' normals differ), and the leaf's pivot (+56, +60)
      for (int c = 0; c < 3; ++c) corner_normal[corner][c] = g::ReadF32(base, at + 96 + 4 * c);
      if (k == 0) {
        pivot[0] = g::ReadF32(base, at + 56);
        pivot[1] = g::ReadF32(base, at + 60);
        for (int c = 0; c < 3; ++c) center[c] = g::ReadF32(base, at + 4 * c);
        size[0] = g::ReadF32(base, at + 48);
        size[1] = g::ReadF32(base, at + 52);
        if (leaf_light) {
          for (int c = 0; c < 3; ++c) normal[c] = g::ReadF32(base, at + 96 + 4 * c);
          dim = g::ReadF32(base, at + 76);
        }
      }
    }
    uint32_t color = white;  // rn41x: the dimming in red, green and blue (mesh.frag reads the red), opaque
    if (leaf_light) {
      const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
      if (std::isfinite(length) && length > 1e-4f) {
        for (float& n : normal) n /= length;
      } else {
        normal[0] = normal[1] = 0.0f;
        normal[2] = 1.0f;  // none read: up
      }
      const uint32_t byte = UnitByte(std::isfinite(dim) ? dim : 1.0f);
      color = 0xFF000000u | byte << 16 | byte << 8 | byte;
      static int sampled = 0;
      if (sampled < 12 && leaf < 3) {
        ++sampled;
        REXLOG_INFO("cod3: ngl side: rn41x tree {:08X} leaf {}: normal ({:.3f} {:.3f} {:.3f}), dimming {:.4f}", tree,
                    leaf, normal[0], normal[1], normal[2], dim);
      }
    }
    if (!(seen[0] && seen[1] && seen[2] && seen[3]) || !std::isfinite(center[0] + center[1] + center[2]) ||
        !(size[0] > 0.0f && size[0] < 10000.0f && size[1] > 0.0f && size[1] < 10000.0f)) {
      continue;
    }
    // [rexglue-native-world] 2026-11-11 w1: one card a leaf, turned by ngl_vk to face the view (the draw's billboard):
    // each corner at the leaf's center, its offset across and up the card in the lightmap's place. As the game's leaf
    // vertex shader (51732ACF1B6A87C5, instructions 80-88): across = (the unit square's y, +-0.5, + the pivot at +56)
    // x the size at +52, up = (its z, +-0.5, + the pivot at +60) x the size at +48 (the leaves read are square: 96 x
    // 96 and 132 x 132 units on Black Baron). Not drawn: the leaf's own small turns (+64, +68) and the wind's rock
    // and rustle.
    if (cards) {
      if (!std::isfinite(pivot[0]) || std::fabs(pivot[0]) > 2.0f) pivot[0] = 0.0f;
      if (!std::isfinite(pivot[1]) || std::fabs(pivot[1]) > 2.0f) pivot[1] = 0.0f;
      const uint16_t first = static_cast<uint16_t>(corners.size() / NGL_VK_CORNER_FLOATS);
      for (int corner = 0; corner < 4; ++corner) {
        float c[NGL_VK_CORNER_FLOATS] = {};
        for (int k = 0; k < 3; ++k) c[k] = center[k];
        c[3] = u[corner];
        c[4] = v[corner];
        c[5] = (kCorner[corner][0] + pivot[0]) * size[1];
        c[6] = (kCorner[corner][1] + pivot[1]) * size[0];
        std::memcpy(&c[7], &color, 4);
        if (leaf_light) {
          const float* n = corner_normal[corner];
          const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
          for (int k = 0; k < 3; ++k) {
            c[8 + k] = std::isfinite(length) && length > 1e-4f ? n[k] / length : normal[k];
          }
        }
        corners.insert(corners.end(), c, c + NGL_VK_CORNER_FLOATS);
      }
      static const uint16_t kCard[6] = {0, 1, 2, 0, 2, 3};  // one face (ngl_vk culls nothing)
      for (const uint16_t f : kCard) list.push_back(static_cast<uint16_t>(first + f));
      continue;
    }
    for (int plane = 0; plane < 2; ++plane) {  // the x-z card, then the y-z card
      const uint16_t first = static_cast<uint16_t>(corners.size() / NGL_VK_CORNER_FLOATS);
      for (int corner = 0; corner < 4; ++corner) {
        float c[NGL_VK_CORNER_FLOATS] = {};
        const float across = kCorner[corner][0] * size[0], up = kCorner[corner][1] * size[1];
        c[0] = center[0] + (plane == 0 ? across : 0.0f);
        c[1] = center[1] + (plane == 1 ? across : 0.0f);
        c[2] = center[2] + up;
        c[3] = u[corner];
        c[4] = v[corner];
        std::memcpy(&c[7], &color, 4);
        if (leaf_light) {  // rn41x: the leaf's own normal on both cards and both faces, as the game's (camera-facing)
          for (int k = 0; k < 3; ++k) c[8 + k] = normal[k];
        }
        corners.insert(corners.end(), c, c + NGL_VK_CORNER_FLOATS);
      }
      static const uint16_t kFaces[12] = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};  // both faces
      for (const uint16_t f : kFaces) list.push_back(static_cast<uint16_t>(first + f));
    }
  }
  const uint32_t count = static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS);
  if (count == 0) {
    why = "no leaves read";
    return 0;
  }
  mesh = ngl_vk_mesh(corners.data(), count, list.data(), static_cast<uint32_t>(list.size()));
  if (!mesh) why = "ngl_vk has no room";
  static int shown = 0;
  if (shown < 4) {
    ++shown;
    REXLOG_INFO("cod3: ngl side: tree {:08X} leaves: level {} buffer {} with {} leaves -> {} cards, mesh {}{}", tree,
                level, number, leaves, count / 4, mesh, cards ? " (w1: one card a leaf, facing the camera)" : "");
  }
  return mesh;
}

// [acct2-bro] 2026-11-22 rn115a: the levels the game draws a tree instance's leaves at and each one's cut, as its leaf
// draw (sub_823F5028; cod3mp 0x8240F3A8) has them from SpeedTree's GetGeometry (0x82196DD0 and its fade 0x82196D40;
// cod3mp 0x82238930). The instance's SpeedTree object is at its +0; the LOD (1 near to 0 far) is the drawn view's own
// (class TreeViewDetail; read from the object it could be another view's); and the object has
// +200 the leaf levels, +28 the LOD's mode (1: levels by distance, fading), +72 the alpha test of a level fully in
// (84 of 255), +36 the fades' power, +32 x 2 the near end's share and +44 a fade's start in its width, +204 that
// width, +208 and +216 where a level starts fading and how long a level lasts (+212 and +220 with SpeedTree's drop to
// nothing at the far end, the byte at kLeafDropOut, 0 on the maps seen). Up to two levels in the game's order, each
// with its cut (of 1: the game's c18, alpha / 255). x264b: the same levels and cuts as the game's own draws for 257
// of 257 forest instances. Returns how many (0: none, dropped out), or -1 where the object doesn't read sanely (the
// caller then draws the nearest level, as before).
#if defined(COD3_MP)
constexpr uint32_t kLeafDropOut = 0x82A995D8;  // cod3mp: the byte its 0x82238930 reads (lis -32086, addi -27176)
#else
constexpr uint32_t kLeafDropOut = 0x8291AFE8;  // the byte 0x82196DD0 reads (lbz -20504 off 0x82920000)
#endif
struct LeafLevel {
  int level;
  float cut;  // of 1
};
int GameLeafLevels(uint8_t* base, uint32_t instance, float lod, LeafLevel out[2]) {
  const uint32_t rt = g::ReadU32(base, instance);
  if (!Readable(rt) || !Readable(rt + 220) || !Readable(kLeafDropOut)) return -1;
  auto at = [base, rt](uint32_t offset) { return g::ReadF32(base, rt + offset); };
  const int32_t levels = static_cast<int32_t>(g::ReadU32(base, rt + 200));
  const int32_t mode = static_cast<int32_t>(g::ReadU32(base, rt + 28));
  const float alpha_in = at(72), power = at(36), width = at(204), fade_start = at(44);
  const bool drop_out = (g::ReadU32(base, kLeafDropOut) >> 24) != 0;
  const float start = at(drop_out ? 212 : 208), span = at(drop_out ? 220 : 216);
  if (!std::isfinite(lod) || levels < 1 || levels > 8 || !(alpha_in >= 0.0f && alpha_in <= 255.0f) ||
      !std::isfinite(power + width + fade_start + start + span + at(32))) {
    return -1;
  }
  constexpr float kOut = 255.0f;  // a level faded out (the game's 255.0 at 0x8202D4D4)
  int count = 0;
  auto keep = [&](int level, float alpha) {  // the game draws a level >= 0 (and under the levels, for safety here)
    if (level >= 0 && level < levels && count < 2) out[count++] = LeafLevel{level, alpha / 255.0f};
  };
  auto fade = [power](float a, float b, float s, bool first) {  // 0x82196D40
    return first ? (a - b) * std::pow(1.0f - s, power) + b : (b - a) * std::pow(s, power) + a;
  };
  const float near_share = at(32) * 2.0f, fade_share = 1.0f - fade_start, drop_end = near_share * fade_share;
  if (!(lod > 0.0f)) {
    if (!drop_out) keep(levels - 1, alpha_in);
    return count;
  }
  if (!(lod < 1.0f)) {
    keep(0, alpha_in);
    return count;
  }
  if (mode != 1) {  // no fades: the level by the LOD alone (mode 3: the nearest)
    keep(mode == 3 ? 0 : static_cast<int>(static_cast<float>(levels) * (1.0f - lod)), alpha_in);
    return count;
  }
  if (!(span > 0.0f) || !(width > 0.0f) || !(fade_share > 0.0f)) return -1;
  if (drop_out && lod < drop_end) {  // the farthest level fading to nothing
    const float a = fade(kOut, alpha_in, lod / drop_end, true);
    if (a != kOut) keep(levels - 1, a);
    return count;
  }
  const float x = drop_out ? lod - width : lod;
  const int k = static_cast<int>(x / span);  // toward 0 (fctiwz)
  int level = levels - k - 1;
  if (level <= 0) level = 0;
  const float rest = x - static_cast<float>(k) * span;
  if (rest < start) {
    keep(level, alpha_in);
    return count;
  }
  const float t = (rest - start) / width;  // through the fade, the nearer level coming in and this one going out
  keep(level - 1, t < fade_share ? fade(kOut, alpha_in, t / fade_share, true) : alpha_in);
  keep(level, t > fade_start ? fade(alpha_in, kOut, (t - fade_start) / fade_share, false) : alpha_in);
  return count;
}
bool LeafLod() {  // rn115a: cod3_debug_ngl_side_leaf_lod, where this ngl_vk can cut each draw
#if defined(NGL_VK_ALPHA_CUT)
  return REXCVAR_GET(cod3_debug_ngl_side_leaf_lod);
#else
  return false;
#endif
}
// [acct2-bro] 2026-11-22 rn115c: the level the game draws a tree instance's branches or fronds at (the frond draw
// 0x823F5868, like the branch draw, takes it from GetGeometry): the instance's SpeedTree object (its +0) has +192 the
// branch levels and +196 the frond levels, and the LOD (1 near to 0 far, the drawn view's own as in GameLeafLevels)
// picks levels x (1 - LOD), toward 0; 1 or more: level 0, 0 or less: the last. x314: the game's own level and strip
// length for all 257 branch and 199 frond draws of forest's frames 2400 and 3000. -1 where the object doesn't read
// sanely (the caller then draws the nearest level, as before).
int GameTreeLevel(uint8_t* base, uint32_t instance, float lod, const TreePart& part) {
  const uint32_t rt = g::ReadU32(base, instance);
  if (!Readable(rt) || !Readable(rt + 220)) return -1;
  const int levels = static_cast<int>(g::ReadU32(base, rt + (part.buffer == kBranchPart.buffer ? 192 : 196)));
  if (!std::isfinite(lod) || levels < 1 || levels > static_cast<int>(kTreeLevels)) return -1;
  if (!(lod > 0.0f)) return levels - 1;
  if (!(lod < 1.0f)) return 0;
  return std::min(static_cast<int>(static_cast<float>(levels) * (1.0f - lod)), levels - 1);
}
// rn115c: whether a tree part's level has no strip (0x823EF820 makes no index buffer for it: the game draws nothing)
bool TreeLevelEmpty(uint8_t* base, uint32_t tree, const TreePart& part, uint32_t level) {
  const uint32_t index_buffers = g::ReadU32(base, tree + part.index_buffers);
  return level && level < kTreeLevels && Readable(index_buffers + 4 * level) &&
         !g::ReadU32(base, index_buffers + 4 * level);
}
// rn115c: the frame's counts of the levels drawn (branches, fronds)
const char* const kTreeLevelLabels[2][kTreeLevels] = {
    {"(trees: rn115c branches at level 0)", "(trees: rn115c branches at level 1)",
     "(trees: rn115c branches at level 2)", "(trees: rn115c branches at level 3)",
     "(trees: rn115c branches at level 4)", "(trees: rn115c branches at level 5)",
     "(trees: rn115c branches at level 6)", "(trees: rn115c branches at level 7)"},
    {"(trees: rn115c fronds at level 0)", "(trees: rn115c fronds at level 1)", "(trees: rn115c fronds at level 2)",
     "(trees: rn115c fronds at level 3)", "(trees: rn115c fronds at level 4)", "(trees: rn115c fronds at level 5)",
     "(trees: rn115c fronds at level 6)", "(trees: rn115c fronds at level 7)"}};

// [acct2-bro] 2026-11-22 rn115b: the game's test before it draws an instance of a tree part (its branch, frond and leaf
// draws 0x823F5C80, 0x823F5868 and 0x823F5028; cod3mp's 0x8240E760, 0x8240EF98 and 0x8240F3A8; x301: the same
// instances as the game's in the forest and on mp_merv): the instance's sphere (its place, +0x4C its radius) against
// the six planes of the pass (the render context's +656: outward, unit; 0x820C1A18 / 0x820D2080: inside when the
// radius less each plane's distance is at least 0 for all six). Its main pass draws by that alone (its shadow pass
// adds the instances near the camera, at their farthest levels). Here the view's planes come from the scene's own
// view-projection (each split-screen player's), and an instance outside the view is still drawn where a shadow map's
// scene takes it in, since every lit draw also casts the native sun's shadow (the game casts it in its own pass).
constexpr uint32_t kInstanceRadius = 0x4C;
struct Planes {
  float p[6][4];
};
// The planes of a view-projection (row vectors: column j is m[j], m[4 + j], m[8 + j], m[12 + j]), outward and unit as
// the game keeps its own: x and y in -w..w, z in 0..w (either way round). False when one can't be made.
bool PlanesOf(const float m[16], Planes& out) {
  for (int i = 0; i < 4; ++i) {
    const float c0 = m[4 * i], c1 = m[4 * i + 1], c2 = m[4 * i + 2], c3 = m[4 * i + 3];
    const float inside[6] = {c3 + c0, c3 - c0, c3 + c1, c3 - c1, c2, c3 - c2};
    for (int k = 0; k < 6; ++k) out.p[k][i] = inside[k];
  }
  for (auto& plane : out.p) {
    const float n = std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    if (!std::isfinite(n) || !(n > 1e-12f)) return false;
    for (float& v : plane) v = -v / n;
  }
  return true;
}
bool SphereIn(const Planes& planes, float x, float y, float z, float radius) {
  for (const auto& plane : planes.p) {
    if (!(radius - (plane[0] * x + plane[1] * y + plane[2] * z + plane[3]) >= 0.0f)) return false;
  }
  return true;
}

// The frame's trees (branches, fronds and leaves) as ngl_vk draws: every instance of each tree drawn.
// The grass (side59), drawn by ngl_vk's translation of the game's own grass shaders (ngl_vk/shaders/grass.vert,
// grass.frag; NOTES 2026-11-05 16:02). The strip of blades is made once from the grass manager's vertex and index
// buffers (Direct3D's: the vertex buffer's fetch constant at +0x18/+0x1C, the index buffer's data at +0x18, its size at
// +0x1C; big-endian, turned around here). A frame's constants: c12..c15 the meshes' view-projection (as Direct3D's
// columns), c16..c51 what NGL's pass sends (its compiled list at +0x80: one {base, offset} a vector; the list at
// +0x140 goes with another vertex shader, one without c44..c47), c80..c82 and b0 what 0x823F6DF0 sets from the
// manager's parameters; a patch's c84/c85 and its count of indices as 0x823F6DF0 and 0x823F1C70 work them out
// (cod3mp's 0x824101C8 and 0x8240B6E8).
constexpr uint32_t kGrassVertexBuffer = 0x04, kGrassVertexCount = 0x24, kGrassIndexBuffer = 0x28;
constexpr uint32_t kGrassIndexMost = 0x2C, kGrassIndexStep = 0x30, kGrassLodScale = 0x34;
constexpr uint32_t kGrassSpacing = 0x4C;  // +0x08 a cell's size (1000), +0x0C a patch's (100)
constexpr uint32_t kGrassHalfPatch = 0x194, kGrassHalfCell = 0x198, kGrassPatchesARow = 0x19C;
constexpr uint32_t kGrassBend = 0xC0;
// 0x8290E9AC is NGL's scene being drawn (set only while the render job draws it, so 0 here): the grass's own
// scene stands for it (+0x420 the time the wind runs on).
#if defined(COD3_MP)
constexpr uint32_t kGrassFade = 0x8268362C;     // c82.x's numerator (40 of 41)
#else
constexpr uint32_t kGrassFade = 0x825CE628;     // c82.x's numerator
#endif
constexpr uint32_t kGrassVertexBytes = NGL_VK_GRASS_VERTEX_BYTES;
constexpr size_t kGrassPatches = 1024;
// [rexglue-native thread2] 2026-12-01 tr8 (steady Long grass, console_budgets.cpp): with NGL_VK_GRASS_SIZED a view's
// most patches is the level's own patch count, set with ngl_vk's arrays when a level's grass is loaded (GrassFor), so
// no view can lose a patch the game kept (Long keeps every patch in view). Without it, kGrassPatches as before.
#if defined(NGL_VK_GRASS_SIZED)
size_t g_grass_patches_a_view = 0;  // (GrassFor's thread)
size_t GrassPatchesAView() { return g_grass_patches_a_view; }
#else
size_t GrassPatchesAView() { return kGrassPatches; }
#endif

// Diagnostics: a texture as decoded here, its channels (red, green, blue, alpha: means, lows, highs) and its middle
// texel, to check the grass's inputs against what its shader expects.
std::string TexelStats(uint8_t* base, uint32_t texture) {
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!Pointer(texture) || !Decode(base, g::ReadU32(base, texture + kTextureDirect3D), bgra, width, height, why)) {
    return "not decoded (" + why + ")";
  }
  double sum[4] = {};
  int low[4] = {255, 255, 255, 255}, high[4] = {};
  const size_t texels = static_cast<size_t>(width) * height;
  for (size_t i = 0; i < texels; ++i) {
    const uint8_t* p = &bgra[i * 4];
    const int rgba[4] = {p[2], p[1], p[0], p[3]};
    for (int k = 0; k < 4; ++k) {
      sum[k] += rgba[k];
      low[k] = std::min(low[k], rgba[k]);
      high[k] = std::max(high[k], rgba[k]);
    }
  }
  const uint8_t* m = &bgra[(static_cast<size_t>(height / 2) * width + width / 2) * 4];
  char text[240];
  std::snprintf(text, sizeof text,
                "%ux%u, means %.0f %.0f %.0f %.0f, lows %d %d %d %d, highs %d %d %d %d, middle %d %d %d %d", width,
                height, sum[0] / texels, sum[1] / texels, sum[2] / texels, sum[3] / texels, low[0], low[1], low[2],
                low[3], high[0], high[1], high[2], high[3], m[2], m[1], m[0], m[3]);
  return text;
}

// Diagnostics: a texture as an 8x8 grid of mean brightness (0-255, rows top to bottom), to see its picture's shape.
std::string TexelGrid(uint8_t* base, uint32_t texture) {
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!Pointer(texture) || !Decode(base, g::ReadU32(base, texture + kTextureDirect3D), bgra, width, height, why)) {
    return "not decoded (" + why + ")";
  }
  double sum[64] = {};
  int count[64] = {};
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t* p = &bgra[(static_cast<size_t>(y) * width + x) * 4];
      const int cell = static_cast<int>(y * 8 / height) * 8 + static_cast<int>(x * 8 / width);
      sum[cell] += 0.3 * p[2] + 0.59 * p[1] + 0.11 * p[0];
      ++count[cell];
    }
  }
  std::string text;
  char item[8];
  for (int cell = 0; cell < 64; ++cell) {
    std::snprintf(item, sizeof item, "%s%.0f", cell % 8 ? " " : " | ", count[cell] ? sum[cell] / count[cell] : 0.0);
    text += item;
  }
  return text;
}

struct GrassFrame {
  std::vector<float> constants;  // c0..c95
  uint32_t bend = 0, blade = 0;
  std::vector<ngl_vk_grass_patch> patches;
  // [rexglue-native] 2026-11-09: split screen: the part of the picture the grass's scene has (SplitScissor; 0 x 0: the
  // whole picture). rn6's 4-player mp_merv: one player's nearest blades covered the next player's quarter.
  ngl_vk_mesh_draw part{};
};

void ShowGrassInputs(uint8_t* base, const GrassFrame& frame, uint32_t scene) {
  REXLOG_INFO("cod3: ngl side: grass inputs: scene {:08X} time {} (current scene {:08X}); ours:{}", scene,
              g::ReadF32(base, scene + 0x420), g::ReadU32(base, kCurrentScene),
              RegistersText(frame.constants.data(), 12, 4) + RegistersText(frame.constants.data(), 80, 3));
  if (frame.patches.empty()) return;
  const ngl_vk_grass_patch& p = frame.patches.front();
  REXLOG_INFO("cod3: ngl side: grass inputs: first patch c84 ({} {} {} {}) c85 ({} {} {} {}), {} indices", p.place[0],
              p.place[1], p.place[2], p.place[3], p.place[4], p.place[5], p.place[6], p.place[7], p.index_count);
}

// A manager parameter's first float (its value at +0x14).
float GrassParameter(uint8_t* base, uint32_t manager, uint32_t at) {
  const uint32_t parameter = g::ReadU32(base, manager + at);
  if (!GrassReadable(parameter)) return 0.0f;
  const uint32_t value = g::ReadU32(base, parameter + 0x14);
  return GrassReadable(value) ? g::ReadF32(base, value) : 0.0f;
}

int g_grass_mesh = 0;  // 0 not tried, 1 made, -1 couldn't be

// Diagnostics (side72): bytes this side made, saved beside the screenshots, to set beside the game's own
// (ngl-side-grass-vb95.bin) on the PC: side71's blades came out 5-10 times wider than grass.vert's math on the game's
// buffers says.
void SaveHostBytes(const void* data, size_t bytes, const std::string& name) {
  // [acct2-bro] 2026-11-14 rn89b: a diagnostic file, only with cod3_debug_ngl_side (t106: 47 of them were written in
  // a plain run, from the worker, while the level's first frames were drawn)
  if (!REXCVAR_GET(cod3_debug_ngl_side)) return;
  NoteDebugDumps();  // [rexglue-native thread2] 2026-12-01 dumpgate
  const std::filesystem::path path = ScreenshotFolder() / name;
  std::ofstream out(path, std::ios::binary);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
  REXLOG_INFO("cod3: ngl side: grass: saved {} bytes to {}", bytes,
              cod3::PathToUtf8(path));  // [rexglue-native-platform] 2026-11-16 UTF-8, not path::string()
}

// The picture a grass texture is decoded to here (width, height, then BGRA), for the same comparison.
void SaveGrassPicture(uint8_t* base, uint32_t texture, const std::string& name) {
  // [acct2-bro] 2026-11-14 rn89b: a diagnostic file, only with cod3_debug_ngl_side (t106: 47 of them were written in
  // a plain run, from the worker, while the level's first frames were drawn)
  if (!REXCVAR_GET(cod3_debug_ngl_side)) return;
  std::vector<uint8_t> bgra;
  uint32_t size[2] = {0, 0};
  std::string why;
  if (!Pointer(texture) || !Decode(base, g::ReadU32(base, texture + kTextureDirect3D), bgra, size[0], size[1], why)) {
    REXLOG_INFO("cod3: ngl side: grass: {} not saved ({})", name, why);
    return;
  }
  std::vector<uint8_t> file(sizeof size + bgra.size());
  std::memcpy(file.data(), size, sizeof size);
  std::memcpy(file.data() + sizeof size, bgra.data(), bgra.size());
  SaveHostBytes(file.data(), file.size(), name);
}

void MakeGrassMesh(uint8_t* base, uint32_t manager) {
  if (g_grass_mesh) return;
  const uint64_t drawn = g_grass_fetch.load(std::memory_order_relaxed);
  if (!drawn) return;  // the game hasn't drawn its grass yet: tried again next frame
  g_grass_mesh = -1;
  const uint32_t vertex_buffer = g::ReadU32(base, manager + kGrassVertexBuffer);
  const uint32_t index_buffer = g::ReadU32(base, manager + kGrassIndexBuffer);
  const uint32_t vertices = g::ReadU32(base, manager + kGrassVertexCount);
  const uint32_t indices = g::ReadU32(base, manager + kGrassIndexMost);
  if (!GrassReadable(vertex_buffer) || !GrassReadable(index_buffer) || !vertices || vertices > 65535 || !indices ||
      indices > (1u << 20)) {
    REXLOG_INFO("cod3: ngl side: grass: no blades ({:08X}, {:08X}, {} vertices, {} indices)", vertex_buffer,
                index_buffer, vertices, indices);
    return;
  }
  const uint32_t fetch = static_cast<uint32_t>(drawn >> 32), size = static_cast<uint32_t>(drawn);
  const uint32_t vertex_data = GuestAddress(BufferData(fetch));
  const uint32_t index_data = GuestAddress(g::ReadU32(base, index_buffer + 0x18));
  REXLOG_INFO("cod3: ngl side: grass: vertices at {:08X}, as the game's draw fetches them; the manager's vertex buffer "
              "object {:08X}: {}",
              vertex_data, vertex_buffer, Words(base, vertex_buffer, 12));
  // The drawn address is kept nowhere a native-only path could read it so far: not within two pointers of the
  // manager, not in the heap pages of the game's own grass buffer objects, not in the image (side79-81,
  // acct2-bro/NOTES.md 18:47). So it is taken from the game's grass draw.
  if ((fetch & 3) != 3 || ((size >> 2) & 0xFFFFFF) * 4 < vertices * kGrassVertexBytes || !Physical(vertex_data) ||
      (g::ReadU32(base, index_buffer) & 0x80000000u) || g::ReadU32(base, index_buffer + 0x1C) < indices * 2 ||
      !Physical(index_data)) {
    REXLOG_INFO("cod3: ngl side: grass: blades not read (vertex fetch {:08X} {:08X}, index buffer {})", fetch, size,
                Words(base, index_buffer, 8));
    return;
  }
  std::vector<uint8_t> blades(static_cast<size_t>(vertices) * kGrassVertexBytes);
  for (uint32_t i = 0; i < vertices; ++i) {
    const uint32_t at = vertex_data + kGrassVertexBytes * i;
    const uint32_t root = GpuU32(base, at), shape = GpuU32(base, at + 4), variety = GpuU32(base, at + 8);
    uint8_t* out = blades.data() + static_cast<size_t>(kGrassVertexBytes) * i;
    for (int k = 0; k < 4; ++k) {  // 16_16: x in the low half; 8_8_8_8: x in the low byte
      out[k] = static_cast<uint8_t>(root >> (8 * k));
      out[4 + k] = static_cast<uint8_t>(shape >> (8 * k));
      out[8 + k] = static_cast<uint8_t>(variety >> (8 * k));
    }
  }
  std::vector<uint16_t> strip(indices);
  for (uint32_t i = 0; i < indices; ++i) strip[i] = GpuU16(base, index_data + 2 * i);
  SaveHostBytes(blades.data(), blades.size(), "ngl-side-grass-ours-vb.bin");  // diagnostics (side72)
  SaveHostBytes(strip.data(), strip.size() * sizeof strip[0], "ngl-side-grass-ours-ib.bin");
  if (ngl_vk_grass_mesh(blades.data(), vertices, strip.data(), indices) != 0) {
    REXLOG_INFO("cod3: ngl side: grass: ngl_vk took no blades (no grass pipeline?)");
    return;
  }
  g_grass_mesh = 1;
  REXLOG_INFO("cod3: ngl side: grass: {} vertices and {} indices made", vertices, indices);
}

// [thread2 f1-wind] 2026-12-01 (README W1): the time a scene's wind runs on, at take time, by the rule the game's
// render job uses when it draws the scene (sub_8214F2A0's head, generated cod3_recomp.14.cpp 4347-4385): +0x420 =
// +0x41C when that isn't 0.0 (the game compares with its 0.0 constant 0x820014D4), else a clock of its own (the
// counter 0x8290F294 x sub_82130DD0's period x 0.001). +0x41C is the world scene time (sub_820CF548's sum of
// Com_Frame's msec / 1000, FOLIAGE.md section 6), set on the game thread for list N before the take, so it is this
// frame's and the same in every view's scene; +0x420 is the job's last result for this scene object (a frame or two
// old). When +0x41C is 0 the job's own +0x420 stands in (the game's fallback clock is the job's too; read, not
// re-derived, so cod3mp needs no addresses of its own). cod3_debug_grass_wind_take_time off: +0x420, as before.
float SceneWindTime(uint8_t* base, uint32_t scene) {
  if (!GrassReadable(scene) || !GrassReadable(scene + 0x420)) return 0.0f;
  if (REXCVAR_GET(cod3_debug_grass_wind_take_time)) {
    const float own = g::ReadF32(base, scene + 0x41C);
    if (own != 0.0f) return own;
  }
  return g::ReadF32(base, scene + 0x420);
}

void GrassForNode(uint8_t* base, const Solid& node, GrassFrame& frame) {
  const uint32_t object = g::ReadU32(base, node.node + 0x0C), set = g::ReadU32(base, node.node + 0x10);
  const uint32_t manager = GrassReadable(object) ? g::ReadU32(base, object) : 0;
  const uint32_t ngl = GrassReadable(manager) ? g::ReadU32(base, manager) : 0;
  const uint32_t globals = node.scene;
  float view_projection[16];
  bool reversed = false;
  const bool camera = SceneCamera(base, node.scene, view_projection, &reversed);
  if (!GrassReadable(ngl) || !GrassReadable(set) || !GrassReadable(globals) || !camera) {
    static bool told = false;
    if (!told) {
      told = true;
      REXLOG_INFO("cod3: ngl side: grass: not drawn (material {:08X}, NGL material {:08X}, patch set {:08X}, scene "
                  "{:08X} {})",
                  manager, ngl, set, globals, camera ? "with a camera" : "without a perspective camera");
    }
    return;
  }
  MakeGrassMesh(base, manager);
  if (g_grass_mesh != 1) return;
  SplitScissor(base, node.scene, frame.part);  // [rexglue-native] 2026-11-09: kept to its player's part
  frame.constants.assign(NGL_VK_GRASS_CONSTANTS * 4, 0.0f);  // (tr8: in place, no new array a frame)
  float* c = frame.constants.data();
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) c[(12 + column) * 4 + row] = view_projection[4 * row + column];
  }
  // c16..c51 as NGL's pass sends them (0x82155EC0)
  static int grass_frames = 0;  // diagnostics: on the second frame drawn here, these registers and where each came from
  const bool show_list = ++grass_frames == 2;
  std::string list_text;
  const uint32_t holder = g::ReadU32(base, ngl + 0x0C);
  const uint32_t pass = GrassReadable(holder) ? g::ReadU32(base, holder + 0x0C) : 0;
  const uint32_t compiled = GrassReadable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
  if (GrassReadable(compiled)) {
    const uint32_t list = compiled + 0x80;
    const uint32_t bases[8] = {0, g::ReadU32(base, ngl + 0x1C), globals, kPassBase3, kPassBase4, 0, kPassBase6,
                               g::ReadU32(base, kPassBase7Pointer)};
    const uint32_t count = g::ReadU32(base, list + 0x08), rows = g::ReadU32(base, list + 0x20);
    const uint32_t first = (g::ReadU32(base, list + 0x1C) & 0x7FF) / 4;
    if (show_list) {
      char item[96];
      std::snprintf(item, sizeof item, " list %08X: %u rows from c%u, header %08X %08X;", list, count, first,
                    g::ReadU32(base, list + 0x18), g::ReadU32(base, list + 0x1C));
      list_text += item;
    }
    for (uint32_t k = 0; k < count && first + k < NGL_VK_GRASS_CONSTANTS && GrassReadable(rows); ++k) {
      const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
      const uint32_t value = ((slot < 8 ? bases[slot] : 0) + offset) & ~15u;
      if (show_list) {
        char item[64];
        std::snprintf(item, sizeof item, " c%u slot %u+%X (%08X)", first + k, slot, offset, value);
        list_text += item;
      }
      if (!GrassReadable(value)) continue;
      for (uint32_t j = 0; j < 4; ++j) c[(first + k) * 4 + j] = g::ReadF32(base, value + 4 * j);
      // [thread2 staleblock] a row of the grass state's value block that the job's per-pass list writes
      if (slot == 1) staleblock::Apply(base, ngl, globals, value, 4, &c[(first + k) * 4], staleblock::kGrass);
      // [thread2 f1-wind] W1: a register the pass fills from the scene's +0x420 (slot 2) is its wind time
      if (slot == 2 && offset == 0x420) c[(first + k) * 4] = SceneWindTime(base, globals);
    }
  }
  if (show_list) {
    REXLOG_INFO("cod3: ngl side: grass constants from NGL's pass {:08X}:{}", pass, list_text);
    REXLOG_INFO("cod3: ngl side: grass constants, ours:{}{}{}{}{}", RegistersText(c, 24, 6), RegistersText(c, 34, 5),
                RegistersText(c, 40, 1), RegistersText(c, 42, 6), RegistersText(c, 50, 1));
  }
  // c80..c82 and b0 (0x823F6DF0)
  auto parameter = [&](uint32_t at) { return GrassParameter(base, manager, at); };
  const float c80[4] = {parameter(0x8C) * SceneWindTime(base, globals), parameter(0x84) - parameter(0x80),
                        parameter(0x98) - 1.0f, parameter(0xA4) - 1.0f};
  const float c81[4] = {parameter(0x70) * 0.5f, parameter(0x74) * 0.5f, parameter(0x90) * 0.5f,
                        parameter(0x94) * 0.5f};
  const float range = parameter(0x90) - parameter(0x94);
  const float c82[4] = {range != 0.0f ? g::ReadF32(base, kGrassFade) / range : 0.0f, 0.7f, 0.0f, 0.0f};
  std::memcpy(c + 80 * 4, c80, sizeof c80);
  std::memcpy(c + 81 * 4, c81, sizeof c81);
  std::memcpy(c + 82 * 4, c82, sizeof c82);
  frame.bend = parameter(kGrassBend) != 0.0f;
  // the blade texture: the material's "grass_bladetexture"; and its "time", which the wind runs on when the scene
  // here has none (the game's c80.x is the time of the scene being drawn, a copy this side never sees)
  float time = -1.0f;
  int listed = 0;
  for (uint32_t p = g::ReadU32(base, ngl + 0x30); GrassReadable(p) && listed < 64; p = g::ReadU32(base, p + 0x0C)) {
    ++listed;
    const uint32_t name = g::ReadU32(base, p + 0x04), value = g::ReadU32(base, p + 0x14);
    if (!GrassReadable(name) || !GrassReadable(value)) continue;
    const char* text = reinterpret_cast<const char*>(g::At(base, name + 4));  // [rexglue-native/win-port] g::At
    if (std::string(text, strnlen(text, 32)) == "time") time = g::ReadF32(base, value);
    if (std::string(text, strnlen(text, 32)) == "grass_bladetexture") {
      const uint32_t blade = g::ReadU32(base, value);
      frame.blade = TextureFor(base, blade);
      static bool blade_shown = false;  // diagnostics: the blade's picture as decoded here
      if (!blade_shown) {
        blade_shown = true;
        REXLOG_INFO("cod3: ngl side: grass blade texture {}: {}; brightness{}", TextureText(base, blade),
                    TexelStats(base, blade), TexelGrid(base, blade));
      }
    }
  }
  if (c80[0] == 0.0f && time > 0.0f) c[80 * 4] = parameter(0x8C) * time;
  // the patches
  const uint32_t spacing = g::ReadU32(base, manager + kGrassSpacing);
  const int per_row = static_cast<int>(g::ReadU32(base, manager + kGrassPatchesARow));
  if (!GrassReadable(spacing) || per_row <= 0) return;
  const float cell_size = g::ReadF32(base, spacing + 8), patch_size = g::ReadF32(base, spacing + 0x0C);
  const float half_patch = g::ReadF32(base, manager + kGrassHalfPatch);
  const float half_cell = g::ReadF32(base, manager + kGrassHalfCell);
  const uint32_t step = g::ReadU32(base, manager + kGrassIndexStep), most = g::ReadU32(base, manager + kGrassIndexMost);
  const float lod_scale = g::ReadF32(base, manager + kGrassLodScale);
  const uint32_t cells = g::ReadU32(base, set), list = g::ReadU32(base, set + 4);
  const uint32_t count = g::ReadU32(base, set + 0x0C) & 0xFFFF;
  uint32_t first_color = 0, first_heights = 0;  // diagnostics (side72): the first patch's two textures
  for (uint32_t k = 0; k < count && frame.patches.size() < GrassPatchesAView() && GrassReadable(list); ++k) {
    const uint32_t patch = g::ReadU32(base, list + 4 * k);
    if (!GrassReadable(patch)) continue;
    const uint32_t cell = cells + 8 * (g::ReadU32(base, patch + 0x0C) >> 16);
    const uint32_t kind = g::ReadU32(base, cell), data = g::ReadU32(base, cell + 4);
    const uint32_t descriptor = GrassReadable(kind) ? g::ReadU32(base, kind) : 0;
    if (!GrassReadable(descriptor) || !GrassReadable(data)) continue;
    const uint32_t color = g::ReadU32(base, data + 0x0C), heights = g::ReadU32(base, data + 0x08);
    if (!color || !heights) continue;
    const int cells_a_row = static_cast<int>(g::ReadU32(base, descriptor + 0x1C));
    const uint32_t cell_at = g::ReadU32(base, data), patch_at = g::ReadU32(base, patch);
    if (cells_a_row <= 0 || !GrassReadable(cell_at) || !GrassReadable(patch_at)) continue;
    const int cell_index = static_cast<int>(g::ReadU32(base, cell_at));
    const int patch_index = static_cast<int>(g::ReadU32(base, patch_at));
    const float cell_y = static_cast<float>(cell_index / cells_a_row) * cell_size + g::ReadF32(base, descriptor + 8);
    const float cell_x = static_cast<float>(cell_index % cells_a_row) * cell_size + g::ReadF32(base, descriptor + 4);
    const float y = static_cast<float>(patch_index / per_row) * patch_size + cell_y + half_patch;
    const float x = static_cast<float>(patch_index % per_row) * patch_size + cell_x + half_patch;
    ngl_vk_grass_patch out{};
    out.color_texture = TextureFor(base, color);
    out.cell_texture = TextureFor(base, heights);
    static int textures_shown = 0;  // diagnostics: the first two cells' textures as decoded here
    static uint32_t last_shown = 0;
    if (textures_shown < 2 && data != last_shown) {
      ++textures_shown;
      last_shown = data;
      REXLOG_INFO("cod3: ngl side: grass cell {:08X}: color texture {}: {}", data, TextureText(base, color),
                  TexelStats(base, color));
      REXLOG_INFO("cod3: ngl side: grass cell {:08X}: cell texture {}: {}", data, TextureText(base, heights),
                  TexelStats(base, heights));
    }
    out.place[0] = ((x - cell_x) - half_cell) * 0.001f + 0.5f;
    out.place[1] = -(((y - cell_y) - half_cell) * 0.001f - 0.5f);
    out.place[2] = x;
    out.place[3] = y;
    const float low = g::ReadF32(base, descriptor + 0x0C);
    out.place[4] = low;
    out.place[5] = g::ReadF32(base, descriptor + 0x18) - low;
    const uint32_t wanted = step * static_cast<uint32_t>(std::max(0.0f, lod_scale * g::ReadF32(base, patch + 4)));
    out.index_count = wanted < step ? step : wanted > most ? most : wanted;
    if (frame.patches.empty()) {
      first_color = color;
      first_heights = heights;
    }
    frame.patches.push_back(out);
  }
  static bool told = false;
  if (!told) {
    told = true;
    REXLOG_INFO("cod3: ngl side: grass: {} of {} patches, blade texture {}, c80 ({} {} {} {}), c82.x {}, b0 {}",
                frame.patches.size(), count, frame.blade, c80[0], c80[1], c80[2], c80[3], c82[0], frame.bend);
    ShowGrassInputs(base, frame, globals);
    // diagnostics (side72): what ngl_vk is handed, to emulate grass.vert on exactly it on the PC; and the patches'
    // places, to set beside the game's own draws' c84 and c85 (the "grass draw" lines)
    std::vector<float> handed(frame.constants);
    for (size_t p = 0; p < frame.patches.size() && p < 16; ++p) {
      handed.insert(handed.end(), frame.patches[p].place, frame.patches[p].place + 8);
    }
    SaveHostBytes(handed.data(), handed.size() * sizeof(float), "ngl-side-grass-ours-constants.bin");
    SaveGrassPicture(base, first_color, "ngl-side-grass-color0.bgra");
    SaveGrassPicture(base, first_heights, "ngl-side-grass-cell0.bgra");
    std::string places;
    for (size_t p = 0; p < frame.patches.size() && p < 12; ++p) {
      const float* q = frame.patches[p].place;
      char item[96];
      std::snprintf(item, sizeof item, " (%g %g %g %g / %g %g)", q[0], q[1], q[2], q[3], q[4], q[5]);
      places += item;
    }
    REXLOG_INFO("cod3: ngl side: grass: first patches' c84 / c85:{}", places);
  }
  return;
}

// [rexglue-native thread2 2026-11-24] split: each view's grass. The game culls the patches once a view (0x823F2DB0
// in that view's render, 0x82430210: the nearest 88 through 0x823F10A8), copies the ones it kept into a block of the
// frame's and puts a GrassRenderNode pointing at that block in the view's scene (dev/agents/acct2-bro/NOTES.md). So
// every view's node has its own list; only the first view's was drawn, kept to that view's part, and the other
// players had no grass. Now each view's node (one a scene, up to NGL_VK_GRASS_VIEWS) is read on its own, with its
// own camera and part, in scene order. A single screen has one, as before.
// [rexglue-native thread2] 2026-12-01 tr8: the views' frames are kept between frames (a view's patch array keeps its
// room: never an allocation a frame); views not used this frame are left empty, which SetGrass skips, so the views
// drawn are the same as before. With NGL_VK_GRASS_SIZED the native arrays (ngl_vk's and these) are sized for the
// views in use only, each to the level's own patch count: again at a level load (console_budgets' generation) and
// when the local players change (cod3mp 0x82BCC878, the count ultrawide.cpp, shadows.cpp and the depth of field read;
// the campaign has one view). A view seen with grass beyond that (the count lagging a join) grows them at once; they
// shrink only when the player count drops, so a view looking away from the grass never makes them flap.
#if defined(NGL_VK_GRASS_SIZED)
#if defined(COD3_MP)
constexpr uint32_t kGrassLocalPlayers = 0x82BCC878;  // u32: local players in the match (1, split screen 2-4)
#endif
uint32_t GrassLocalPlayers(uint8_t* base) {
#if defined(COD3_MP)
  return std::clamp<uint32_t>(g::ReadU32(base, kGrassLocalPlayers), 1u, NGL_VK_GRASS_VIEWS);
#else
  (void)base;
  return 1;
#endif
}
#endif

const std::vector<GrassFrame>& GrassFor(uint8_t* base, const Census& census) {
  static thread_local std::vector<GrassFrame> frames(NGL_VK_GRASS_VIEWS);
  static thread_local std::vector<const Solid*> nodes;
  nodes.clear();
  for (const Solid& node : census.grass) {  // each view's node: a scene's first, at most NGL_VK_GRASS_VIEWS
    if (nodes.size() == NGL_VK_GRASS_VIEWS) break;
    if (std::find_if(nodes.begin(), nodes.end(), [&](const Solid* n) { return n->scene == node.scene; }) !=
        nodes.end())
      continue;
    nodes.push_back(&node);
  }
#if defined(NGL_VK_GRASS_SIZED)
  static thread_local uint32_t sized_generation = ~0u, sized_views = 0, last_players = 0;
  static thread_local bool usable = false;  // the last sizing worked (a failure is logged once, not retried a frame)
  const uint32_t generation = cod3::budgets::LevelGrassGeneration();
  const uint32_t players = GrassLocalPlayers(base);
  uint32_t views = sized_views;
  if (players != last_players || generation != sized_generation) views = players;  // a join, a leave, a level
  views = std::max<uint32_t>(views, static_cast<uint32_t>(nodes.size()));
  if (generation != sized_generation || views != sized_views) {  // the safe point: ngl_vk waits for the last frame
    const uint32_t patches = cod3::budgets::LevelGrassPatches();
    const bool sized = ngl_vk_set_grass_capacity(patches, views) != 0;
    if (!sized)
      REXLOG_ERROR("cod3: ngl side: grass: no memory for {} patches in {} views ({} KB); no grass is drawn", patches,
                   views, 2 * views * patches * sizeof(ngl_vk_grass_patch) / 1024);
    g_grass_patches_a_view = sized ? patches : 0;
    for (uint32_t v = 0; v < frames.size(); ++v) {
      std::vector<ngl_vk_grass_patch>().swap(frames[v].patches);
      if (sized && v < views) frames[v].patches.reserve(patches);
    }
    if (sized)
      REXLOG_INFO("cod3: ngl side: grass: {} patches a view (the level's own count) for {} view(s), {} KB", patches,
                  views, 2 * views * patches * sizeof(ngl_vk_grass_patch) / 1024);
    sized_generation = generation;
    sized_views = views;
    usable = sized;
    last_players = players;
  }
#endif
  for (GrassFrame& view : frames) {
    view.constants.clear();
    view.patches.clear();
    view.bend = view.blade = 0;
    view.part = {};
  }
  for (size_t v = 0; v < nodes.size(); ++v) {
#if defined(NGL_VK_GRASS_SIZED)
    if (!usable || v >= sized_views) break;  // (only when the arrays couldn't be made: then no grass)
#endif
    GrassForNode(base, *nodes[v], frames[v]);
  }
  return frames;
}

void SetGrass(const std::vector<GrassFrame>& views) {
  bool first = true;
  // [acct2-bro] 2026-11-28 proven1128 (4): with cod3_native_pixel_center_game_size, the grass's view-projection (c12
  // to c15, Direct3D's columns) moved half of the game's pixel right and down as the meshes' are (pixelcenter):
  // c12 += c15 / width, c13 -= c15 / height. Off (or cod3_debug_ngl_side_pixel_center 1): as before, not moved.
  const bool moved = REXCVAR_GET(cod3_native_pixel_center_game_size) &&
                     REXCVAR_GET(cod3_debug_ngl_side_pixel_center) == 0;
  float width = 0.0f, height = 0.0f;
  if (moved) pixelcenter::Size(&width, &height);
  std::vector<float> shifted;
  for (const GrassFrame& grass : views) {
    if (grass.constants.empty() || grass.patches.empty()) continue;
    const float* constants = grass.constants.data();
    if (moved && grass.constants.size() >= 16 * 4) {
      shifted = grass.constants;
      for (int row = 0; row < 4; ++row) {
        shifted[12 * 4 + row] += shifted[15 * 4 + row] / width;
        shifted[13 * 4 + row] -= shifted[15 * 4 + row] / height;
      }
      constants = shifted.data();
    }
    const ngl_vk_mesh_draw& part = grass.part;  // [rexglue-native] 2026-11-09: its player's part (0 x 0: all)
    if (first) {  // the frame's first: as before (ngl_vk_set_grass and its scissor)
      ngl_vk_set_grass_scissor(part.scissor_x, part.scissor_y, part.scissor_width, part.scissor_height);
      ngl_vk_set_grass(constants, grass.bend, grass.blade, grass.patches.data(),
                       static_cast<uint32_t>(grass.patches.size()));
      first = false;
    } else if (part.scissor_width) {  // thread2 split: the other views' (only split views: one screen stays as it was)
      ngl_vk_add_grass(constants, grass.bend, grass.blade, grass.patches.data(),
                       static_cast<uint32_t>(grass.patches.size()), part.scissor_x, part.scissor_y,
                       part.scissor_width, part.scissor_height);
    }
  }
}

// side208: why draws are left out (and what the drawn ones are), counted only on the frames that log it (g_quiet is
// false on the dump frames). Every other frame skips the string work: the main thread's profile (side199) had
// ngl_side at 28-37% of its time, much of it a label printed and hashed for each draw every frame.
class Reasons {
 public:
  explicit Reasons(bool on) : on_(on) {}
  bool on() const { return on_; }
  int& operator[](const char* why) { return on_ ? counts_[why] : sink_; }
  int& operator[](const std::string& why) { return on_ ? counts_[why] : sink_; }
  const std::unordered_map<std::string, int>& counts() const { return counts_; }

 private:
  bool on_;
  int sink_ = 0;  // what the quiet frames count into, never read
  std::unordered_map<std::string, int> counts_;
};

// rn41y: the light the game hands a tree's leaves, read from the leaf effect's own parameters as the game last set
// them (dev/waw-decomp/cod3/decomp). sub_823F0128 keeps the parameters' handles on the tree: +0x360
// g_vMaterialAmbient (c17), +0x364 g_vMaterialDiffuse (c45), +0x36C g_vLightDir0 (c60), +0x370 g_vLightDir1 (c61),
// +0x374 g_vLightColor0 (c58), +0x378 g_vLightColor1 (c59). In the lit pass ([0x8290E9AC]+0x328 set) sub_823F5028
// calls sub_823EF260, which sets the ambient and diffuse from the scene's sun (sub_8213FE78's globals, 0x825A25B0 on;
// tree +0x340 the sun's place, +0x350 its color), and for each instance sub_823F2170: the way toward tree +0x340 (in the
// tree's turned space), tree +0x350 scaled as the sun, and the nearest point light (sub_82150050's list) as the
// second. A vector parameter's value is the float4 at [handle +0x14] (sub_82141CF0). rn41w on St-Bert: c17 (0.479875
// 0.451 0.364375), c45 1, c58 (0.86625 0.77 0.48125), c59 0; natively the sun was (0.584 0.568 0.428), ambient 0.39.
struct LeafLight {
  float ambient[4] = {}, diffuse[4] = {}, color0[4] = {}, color1[4] = {}, sun_place[4] = {};
  bool place = false;  // the sun's place (tree +0x340) read
};

bool LeafParameter(uint8_t* base, uint32_t tree, uint32_t handle_at, float out[4]) {
  const uint32_t handle = g::ReadU32(base, tree + handle_at);
  if (!(ReadableHere(handle) || Heap(handle))) return false;  // [rexglue-native-mem] 2026-11-11
  const uint32_t value = g::ReadU32(base, handle + 0x14) & ~0xFu;
  if (!(ReadableHere(value) || Heap(value))) return false;  // [rexglue-native-mem]
  for (int i = 0; i < 4; ++i) {
    out[i] = g::ReadF32(base, value + 4 * i);
    if (!std::isfinite(out[i]) || std::fabs(out[i]) > 1000.0f) return false;
  }
  return true;
}

// [rexglue-native-render] 2026-11-11 rn48d (from rexglue-native-mp): cod3mp's tree keeps these 0x70 further on.
// Its twin of sub_823F0128, sub_82409D38 (mp/decomp/82400000.c), keeps the same handles in the same order at +0x3D0,
// +0x3D4, +0x3DC, +0x3E0, +0x3E4, +0x3E8, and sub_82408E80 (sub_823EF260's twin) writes the sun's place at +0x3B0;
// up to +0x2EC its tree is the campaign's. With the campaign's offsets cod3mp's trees read no leaf light and came out
// 9 to 18 brighter than the game's (MP-NOTES.md 2026-11-11 07:28-07:40, part 3).
#if defined(COD3_MP)
constexpr uint32_t kTreeLightAt = 0x70;
#else
constexpr uint32_t kTreeLightAt = 0;
#endif

bool ReadLeafLight(uint8_t* base, uint32_t tree, LeafLight& light) {
  if (!LeafParameter(base, tree, kTreeLightAt + 0x360, light.ambient) ||
      !LeafParameter(base, tree, kTreeLightAt + 0x364, light.diffuse) ||
      !LeafParameter(base, tree, kTreeLightAt + 0x374, light.color0) ||
      !LeafParameter(base, tree, kTreeLightAt + 0x378, light.color1)) {
    return false;
  }
  for (int i = 0; i < 4; ++i) light.sun_place[i] = g::ReadF32(base, tree + kTreeLightAt + 0x340 + 4 * i);
  light.place = std::isfinite(light.sun_place[0] + light.sun_place[1] + light.sun_place[2]) &&
                std::fabs(light.sun_place[0]) + std::fabs(light.sun_place[1]) + std::fabs(light.sun_place[2]) > 0.0f;
  return true;
}

// [thread2 staleblock b2] 2026-12-07: the tree effect's light as the game sets it for this tree and pass, from the
// same inputs, in the same single-precision steps (generated sub_823EF260 / sub_823F2170; cod3mp sub_82408E80 /
// sub_8240BBF0, whose tree keeps the handles 0x70 on, kTreeLightAt):
//   S       = ((sun color 0x825A25D0.xyz, 1) x a 0x825A2330) x b 0x825A233C) x c 0x825CC5A4   (tree +0x350)
//   ambient = (0x825A25C0.xyz, 1), plus S x k 0x82062C0C for the leaves' pass                 (c17, handle +0x360)
//   diffuse = (the pass material's +0x10, +0x14, +0x18, 1): leaves tree +0x228, fronds +0x26C, branches +0x1E4 (c45)
//   color0  = S x c, for every instance alike                                                  (c58, handle +0x374)
//   the sun's place = 0x825A25B0.xyz                                                           (tree +0x340)
// (the getter 0x8213FE78 / cod3mp 0x82157C30 copies those globals; the 1.0 is 0x82064200 / 0x8206178C.) The second
// light (c59, per instance) is made by TreeSecondLight (staleblock b4); color1 here stays as the effect holds it.
// False when a value isn't a number (the old read then stands in).
namespace leafgame {
#if defined(COD3_MP)
constexpr uint32_t kAmbient = 0x825B2960, kSunColor = 0x825B2970, kSunPlace = 0x825B2950;
constexpr uint32_t kScaleA = 0x825B26D0, kScaleB = 0x825B26DC, kScaleC = 0x825D5448, kLeafShare = 0x82681E64;
constexpr uint32_t kOne = 0x8206178C;
#else
constexpr uint32_t kAmbient = 0x825A25C0, kSunColor = 0x825A25D0, kSunPlace = 0x825A25B0;
constexpr uint32_t kScaleA = 0x825A2330, kScaleB = 0x825A233C, kScaleC = 0x825CC5A4, kLeafShare = 0x82062C0C;
constexpr uint32_t kOne = 0x82064200;
#endif
enum Pass : int { kBranches, kFronds, kLeaves };
constexpr uint32_t kPassMaterial[3] = {0x1E4, 0x26C, 0x228};  // the third argument 0x823F5C80 / 0x823F5868 / 0x823F5028 hand
}  // namespace leafgame
bool GameLeafLight(uint8_t* base, uint32_t tree, int pass, LeafLight& light) {
  namespace lg = leafgame;
  if (pass < lg::kBranches || pass > lg::kLeaves || !Readable(tree + lg::kPassMaterial[pass] + 0x1C)) return false;
  const float one = g::ReadF32(base, lg::kOne);
  const float a = g::ReadF32(base, lg::kScaleA), b = g::ReadF32(base, lg::kScaleB), c = g::ReadF32(base, lg::kScaleC);
  float sun[4];
  for (int i = 0; i < 4; ++i) {
    const float color = i < 3 ? g::ReadF32(base, lg::kSunColor + 4 * i) : one;
    sun[i] = ((color * a) * b) * c;  // three vmulfp128, in this order
  }
  const uint32_t material = tree + lg::kPassMaterial[pass];
  const float share = g::ReadF32(base, lg::kLeafShare);
  bool finite = true;
  for (int i = 0; i < 4; ++i) {
    const float ambient = i < 3 ? g::ReadF32(base, lg::kAmbient + 4 * i) : one;
    light.ambient[i] = pass == lg::kLeaves ? ambient + sun[i] * share : ambient;  // vmulfp128 then vaddfp
    light.diffuse[i] = i < 3 ? g::ReadF32(base, material + 0x10 + 4 * i) : one;
    light.color0[i] = sun[i] * c;
    light.sun_place[i] = i < 3 ? g::ReadF32(base, lg::kSunPlace + 4 * i) : 0.0f;
    finite = finite && std::isfinite(light.ambient[i]) && std::isfinite(light.diffuse[i]) &&
             std::isfinite(light.color0[i]) && std::isfinite(light.sun_place[i]);
  }
  if (!finite) return false;
  light.place = std::fabs(light.sun_place[0]) + std::fabs(light.sun_place[1]) + std::fabs(light.sun_place[2]) > 0.0f;
  return true;
}
// The tree's light for this pass: the game's (GameLeafLight) with cod3_staleblock_leaf_light, the shared parameters
// as before otherwise (or when the game's can't be made); with cod3_debug_staleblock, a shared read that differs from
// the game's counts as stale (reader "leaf"). color1 (the second light) is always the shared read's.
bool TreePassLight(uint8_t* base, uint32_t tree, int pass, LeafLight& light) {
  LeafLight shared;
  const bool shared_read = ReadLeafLight(base, tree, shared);
  LeafLight game;
  const bool made = GameLeafLight(base, tree, pass, game);
  if (made && REXCVAR_GET(cod3_debug_staleblock) > 0) {
    bool same = shared_read;
    for (int i = 0; i < 3 && same; ++i) {
      same = shared.ambient[i] == game.ambient[i] && shared.diffuse[i] == game.diffuse[i] &&
             shared.color0[i] == game.color0[i];
    }
    staleblock::Count(same ? staleblock::g_fixed[staleblock::kLeaf][staleblock::kKindTreeLight]
                           : staleblock::g_stale[staleblock::kLeaf][staleblock::kKindTreeLight]);
  }
  if (!made || !REXCVAR_GET(cod3_staleblock_leaf_light)) {
    light = shared;
    return shared_read;
  }
  light = game;
  if (shared_read) std::memcpy(light.color1, shared.color1, sizeof light.color1);
  return true;
}

// [thread2 staleblock b4] 2026-12-07: a tree instance's second light as the game makes it, from the instance's own
// scene (generated sub_823F2170 with sub_82150050, sub_821502F8 and sub_82150108; cod3mp sub_8240BBF0 with
// sub_82167F68, sub_82168210 and sub_82168020, the same instructions):
//   - sub_82150050(P, the instance's place) takes the light set of the scene being drawn ([0x8290E9AC] +0x36C; cod3mp
//     [0x82A8C134] +0x36C), walks its list (first set +0x18, next light +0x18, until the set) and puts in front of a
//     second list (+0x20) each light of kind 1, each of kind 5, and each of kind 0 whose squared distance from P is
//     not over (its data +0x24 + 0x820120E8 (cod3mp 0x820120B0))^2;
//   - sub_823F2170 takes the first light of kind 0 or 1 on that second list: as each is put in front, the last such
//     light the walk took. Through sub_821502F8: kind 1, the way at its data +0x00 and the color at +0x10; kind 0,
//     sub_82150108: d = P - the light's place (data +0x00); closer than sqrt(0x820164B0) (cod3mp 0x820161A0), the way
//     at 0x8201CCC0 (0x8201E010) and the full color; else the way d / |d| and the color (data +0x10) x
//     (1 - (|d| - data +0x20) / (data +0x24 - data +0x20)), held to 0..1 by 0x820014D4 and 0x820014D0 (cod3mp
//     0x82001574, 0x82001570), not a number taken as 0. c61 is the way turned around (toward the light), c59 that
//     color.
//   - none: c59 = four of 0x82062C54 (cod3mp 0x820641A0), c61 left as it was (rn41w read c59 0 and c61 0 on St-Bert).
// The game builds the list from the global scene; here it is the tree draw's own scene (split screen: each view its
// own set), and the game's list (+0x20) isn't read, only the set's own (+0x18), which the game doesn't change at the
// draw. False when no such light reaches P or the set can't be read (no second light, as before). way: the way the
// light travels (ngl_vk's direction), color: its color.
namespace secondlight {
#if defined(COD3_MP)
constexpr uint32_t kReachAdded = 0x820120B0, kNear = 0x820161A0, kStraight = 0x8201E010;
constexpr uint32_t kOne = 0x82001570, kZero = 0x82001574;
#else
constexpr uint32_t kReachAdded = 0x820120E8, kNear = 0x820164B0, kStraight = 0x8201CCC0;
constexpr uint32_t kOne = 0x820014D0, kZero = 0x820014D4;
#endif
constexpr uint32_t kSceneSet = 0x36C;    // the scene's light set (both programs: 0x82150050 / 0x82167F68)
constexpr uint32_t kSetList = 0x18;      // the set's list and each light's next
constexpr uint32_t kMaxListed = 256;     // a walk that runs longer is a list being rebuilt: no light
}  // namespace secondlight
bool SetLightReadable(uint32_t address);  // (below, rn66d)
bool TreeSecondLight(uint8_t* base, uint32_t scene, float x, float y, float z, float way[3], float color[4]) {
  namespace sl = secondlight;
  if (!Pointer(scene) || !Readable(scene + sl::kSceneSet)) return false;
  const uint32_t set = g::ReadU32(base, scene + sl::kSceneSet);
  if (!Pointer(set) || !SetLightReadable(set + sl::kSetList)) return false;
  const float reach_added = g::ReadF32(base, sl::kReachAdded);
  const float place[3] = {x, y, z};
  uint32_t chosen = 0, chosen_kind = 0;
  uint32_t light = g::ReadU32(base, set + sl::kSetList);
  for (uint32_t n = 0; light != set; light = g::ReadU32(base, light + sl::kSetList), ++n) {
    if (n >= sl::kMaxListed || !Pointer(light) || !SetLightReadable(light + kLightData)) return false;
    const uint32_t kind = g::ReadU32(base, light + kLightKind);
    if (kind == kLightDirectional) {
      chosen = light;
      chosen_kind = kind;
    } else if (kind == 0) {
      const uint32_t data = g::ReadU32(base, light + kLightData);
      if (!Pointer(data) || !SetLightReadable(data) || !SetLightReadable(data + 0x24)) continue;
      float squared = 0.0f;
      for (int i = 0; i < 3; ++i) {
        const float apart = g::ReadF32(base, data + 4 * i) - place[i];  // vsubfp (the light's less P)
        squared += apart * apart;
      }
      const float reach = g::ReadF32(base, data + 0x24) + reach_added;
      if (!(squared > reach * reach)) {  // bgt leaves it out (not a number: in)
        chosen = light;
        chosen_kind = kind;
      }
    }
  }
  if (!chosen) return false;
  const uint32_t data = g::ReadU32(base, chosen + kLightData);
  if (!Pointer(data) || !SetLightReadable(data) || !SetLightReadable(data + 0x1C)) return false;
  if (chosen_kind == kLightDirectional) {
    for (int i = 0; i < 3; ++i) way[i] = g::ReadF32(base, data + 4 * i);
    for (int i = 0; i < 4; ++i) color[i] = g::ReadF32(base, data + 0x10 + 4 * i);
  } else {
    if (!SetLightReadable(data + 0x24)) return false;
    float d[3], squared = 0.0f;
    for (int i = 0; i < 3; ++i) {
      d[i] = place[i] - g::ReadF32(base, data + 4 * i);  // P - the light's place
      squared += d[i] * d[i];
    }
    if (squared < g::ReadF32(base, sl::kNear)) {
      for (int i = 0; i < 3; ++i) way[i] = g::ReadF32(base, sl::kStraight + 4 * i);
      for (int i = 0; i < 4; ++i) color[i] = g::ReadF32(base, data + 0x10 + 4 * i);
    } else {
      const float one = g::ReadF32(base, sl::kOne), zero = g::ReadF32(base, sl::kZero);
      const float inverse = one / std::sqrt(squared);  // fsqrts, fdivs
      const float distance = squared * inverse;
      const float start = g::ReadF32(base, data + 0x20), end = g::ReadF32(base, data + 0x24);
      float share = one - (distance - start) / (end - start);
      if (!(share >= zero)) {
        share = zero;
      } else if (share > one) {
        share = one;
      }
      for (int i = 0; i < 3; ++i) way[i] = d[i] * inverse;
      for (int i = 0; i < 4; ++i) color[i] = g::ReadF32(base, data + 0x10 + 4 * i) * share;
    }
  }
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(way[i]) || !std::isfinite(color[i]) || color[i] < 0.0f) return false;
  }
  return true;
}

// rn41x / rn41y: a check on the leaves' light, on the frames saved (a few in all): the game's leaf parameters beside
// the native sun (g_sun)
void LogLeafLight(uint32_t scene, uint32_t tree, bool read, const LeafLight& l) {
  static int logged = 0;
  if (g_quiet || logged >= 6) return;
  ++logged;
  REXLOG_INFO("cod3: ngl side: rn41y leaves of tree {:08X} (scene {:08X}): game's {}: ambient ({:.5f} {:.5f} {:.5f} "
              "{:.5f}) diffuse ({:.4f} {:.4f} {:.4f}) sun ({:.5f} {:.5f} {:.5f}) second ({:.4f} {:.4f} {:.4f}) sun's "
              "place ({:.1f} {:.1f} {:.1f}); native sun ok {} color ({:.5f} {:.5f} {:.5f}) ambient ({:.5f} {:.5f} "
              "{:.5f}) way ({:.4f} {:.4f} {:.4f})",
              tree, scene, read ? "read" : "NOT read", l.ambient[0], l.ambient[1], l.ambient[2], l.ambient[3],
              l.diffuse[0], l.diffuse[1], l.diffuse[2], l.color0[0], l.color0[1], l.color0[2], l.color1[0],
              l.color1[1], l.color1[2], l.sun_place[0], l.sun_place[1], l.sun_place[2], g_sun.ok, g_sun.color[0],
              g_sun.color[1], g_sun.color[2], g_sun.ambient[0], g_sun.ambient[1], g_sun.ambient[2],
              g_sun.direction[0], g_sun.direction[1], g_sun.direction[2]);
}

// [acct2-bro] 2026-11-12 rn57b (debug, cod3_debug_ngl_side_flicker): a tree part's light as it is drawn against the
// frame before, with what the game's leaf effect held when it was read (ReadLeafLight). Island, frames 2004 and 2805:
// a clump of reeds bright for one frame natively while the game's stays dark. The game sets the sun's way and
// color (c60, c58: tree +0x350 times the float at 0x825CC5A4) and the nearest point light (c61, c59) for each
// instance (sub_823F2170), the ambient and diffuse (c17, c45) for each tree and pass (sub_823EF260); a parameter's
// value is copied into its own place (sub_82141CF0), so what is read here is the last instance's or pass's.
void WatchTreeLight(uint32_t tree, const TreePart& part, const ngl_vk_mesh_draw& d, const LeafLight& leaf) {
  static std::unordered_map<uint64_t, std::array<float, 8>> last;  // ambient, light color, lit, self-shadow map
  static int lines = 0;
  const std::array<float, 8> now = {d.ambient[0], d.ambient[1], d.ambient[2], d.light_color[0], d.light_color[1],
                                    d.light_color[2], static_cast<float>(d.lit), static_cast<float>(d.lightmap)};
  const auto [found, fresh] = last.try_emplace(static_cast<uint64_t>(tree) << 32 | part.buffer, now);
  if (fresh) return;
  const std::array<float, 8> was = found->second;
  found->second = now;
  float change = 0.0f;
  for (int i = 0; i < 6; ++i) change = std::max(change, std::fabs(now[i] - was[i]));
  if (change < 0.08f && now[6] == was[6] && now[7] == was[7]) return;
  if (lines >= REXCVAR_GET(cod3_debug_ngl_side_flicker)) return;
  ++lines;
  REXLOG_INFO("cod3: ngl side: rn57b after frame {}: tree {:08X} {}: ambient {:.3f} {:.3f} {:.3f} -> {:.3f} {:.3f} "
              "{:.3f}, light {:.3f} {:.3f} {:.3f} -> {:.3f} {:.3f} {:.3f}, lit {:.0f} -> {:.0f}, self-shadow map "
              "{:.0f} -> {:.0f}, texture {}; the leaf effect now: ambient {:.3f} {:.3f} {:.3f} {:.3f}, diffuse {:.3f} "
              "{:.3f} {:.3f}, sun {:.3f} {:.3f} {:.3f} {:.3f}, second light {:.3f} {:.3f} {:.3f} {:.3f}",
              g_flicker_frame, tree, part.name, was[0], was[1], was[2], now[0], now[1], now[2], was[3], was[4],
              was[5], now[3], now[4], now[5], was[6], now[6], was[7], now[7], d.texture, leaf.ambient[0],
              leaf.ambient[1], leaf.ambient[2], leaf.ambient[3], leaf.diffuse[0], leaf.diffuse[1], leaf.diffuse[2],
              leaf.color0[0], leaf.color0[1], leaf.color0[2], leaf.color0[3], leaf.color1[0], leaf.color1[1],
              leaf.color1[2], leaf.color1[3]);
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
