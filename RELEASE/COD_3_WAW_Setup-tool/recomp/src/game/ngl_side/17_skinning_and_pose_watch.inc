// ngl_side/17_skinning_and_pose_watch.inc: part 17 of 33 of ngl_side.cpp, 613 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [rexglue-native thread2 helper impactmark] 2026-12-07: the im1 line (cod3_debug_ngl_side, every 5 s of real time,
// so the same at every cap and with no picture frame needed): the impact-mark nodes the lists held, how many were
// drawn and how many marks that was, and why any was left out. The WaW thread's 12-07 A/B logged none because their
// reasons only reach the log on picture frames, and the last of those (frame 4800) came before the shots.
namespace impactlog {
uint64_t nodes = 0, drawn = 0, marks = 0, frames = 0, frames_with = 0;
std::map<std::string, uint64_t> left_out;
std::chrono::steady_clock::time_point last{};
bool Frame(uint64_t frame, int nodes_this_frame) {  // true when it wrote its line
  ++frames;
  if (nodes_this_frame > 0) ++frames_with;
  nodes += static_cast<uint64_t>(std::max(0, nodes_this_frame));
  const auto now = std::chrono::steady_clock::now();
  if (last.time_since_epoch().count() == 0) last = now;
  if (now - last < std::chrono::seconds(5)) return false;
  last = now;
  std::string why;
  for (const auto& [reason, n] : left_out) why += (why.empty() ? "" : ", ") + reason + " x" + std::to_string(n);
  REXLOG_INFO("cod3: ngl side: im1 frame {}: impact marks over {} frames: {} cdDynamicDecal nodes in the lists ({} "
              "frames with any), {} drawn natively ({} marks; cod3_native_impact_marks {}), left out: {}",
              frame, frames, nodes, frames_with, drawn, marks, REXCVAR_GET(cod3_native_impact_marks) ? "on" : "off",
              why.empty() ? "none" : why);
  nodes = drawn = marks = frames = frames_with = 0;
  left_out.clear();
  return true;
}
}  // namespace impactlog

// Skinned surfaces (their declaration has BLENDINDICES as UBYTE4 and BLENDWEIGHT as UBYTE4N// Skinned surfaces (their declaration has BLENDINDICES as UBYTE4 and BLENDWEIGHT as UBYTE4N, run side18): each of a
// vertex's four index bytes names a palette slot and the weight byte in the same place its share; slot s is the
// skeleton's bone given by the 16-bit number at surface +0x70 + 2s; the object holds the bones' matrices (+0xA4 their
// count, +0xA8 the 4x4s, row-vector, 64 bytes each: each bone's pose in the object's space, run side19). A vertex is
// in the model's bind space, so it goes through the bone's inverse bind pose first, then its pose. The pose changes
// every frame, so a skinned surface's corners are made for this frame only (ngl_vk_frame_corners), its mesh giving the
// triangles.
constexpr uint32_t kSurfaceBones = 0x70;
constexpr uint32_t kObjectBoneCount = 0xA4;
constexpr uint32_t kObjectBones = 0xA8;
constexpr uint32_t kMaxSkinnedCorners = 65536;
// The skeleton (run side21): object +0x80 is the model, model +0x10 its skeleton {name, bone count, records}. A bone's
// record is 0x90 bytes: its bind pose against its parent's (+0x00), its inverse bind pose, the model's space to the
// bone's (+0x40), its name (+0x80) and its parent's number (+0x84, -1 for the root). Each pose is four rows (x, y, z
// and the translation) of three floats and a padding word. Checked: the inverse of a bone's +0x40 is its +0x00 times
// its parent's bind pose.
constexpr uint32_t kObjectModel = 0x80;
constexpr uint32_t kModelSkeleton = 0x10;
constexpr uint32_t kSkeletonBoneCount = 0x04;
constexpr uint32_t kSkeletonBones = 0x08;
constexpr uint32_t kBoneRecord = 0x90;
constexpr uint32_t kBoneInverseBind = 0x40;
constexpr bool kSkin = true;

uint32_t U16(uint8_t* base, uint32_t at) { return g::ReadU16(base, at); }  // [rexglue-native/win-port] through g::At

// [acct2-bro] 2026-11-14 rn94a: a corner's four weights (out of 255) from its stored word, by the game's rule: the
// first three as stored, the fourth what they leave of 255 (below 0 when they add up to more, as the game's own).
// [acct2-bro] 2026-11-22 x308: the switch back to all four stored weights is gone (RENDER-NOTES, the cleanup).
inline void SkinWeights(uint32_t weights, float w[4]) {
  for (int k = 0; k < 4; ++k) w[k] = static_cast<float>((weights >> (8 * k)) & 255u);
  w[3] = 255.0f - (w[0] + w[1] + w[2]);
}

// The skinned position of the vertex at `at` (its own position p), or false when none of its bones is usable.
// `remap`: the slot names a bone through the surface's list (else the slot is the bone itself). side134: with n and
// n_out, its normal n turned by the same bones (their rotations only), as Big Red One's skinning does
// (bro/src/ngl/ngl_mesh.c, ngl_mesh_skinned_corners) and the arms' vertex shader (c[17+a0]..c[19+a0], dp3).
bool SkinPosition(uint8_t* base, uint32_t surface, uint32_t object, const Geometry& geo, uint32_t at, const float p[3],
                  bool remap, float out[3], const float* n = nullptr, float* n_out = nullptr) {
  const uint32_t posed = g::ReadU32(base, object + kObjectBoneCount), bones = g::ReadU32(base, object + kObjectBones);
  if (!GameData(bones) || posed == 0 || posed > 512) return false;  // [rexglue-native-mem] 2026-11-11: the AnimHeap
  const uint32_t model = g::ReadU32(base, object + kObjectModel);
  const uint32_t skeleton = Readable(model) ? g::ReadU32(base, model + kModelSkeleton) : 0;
  if (!Readable(skeleton)) return false;
  // side150: the bones both the object poses and the skeleton describes. The soldiers of mayenne and chambois pose 96
  // and their skeleton describes 92 (their vertices use up to 91); all of them were left in their bind pose, which
  // lost the torso of the soldier nearest the camera.
  const uint32_t count = std::min(posed, g::ReadU32(base, skeleton + kSkeletonBoneCount));
  if (count == 0) return false;
  const uint32_t records = g::ReadU32(base, skeleton + kSkeletonBones);
  if (!Readable(records)) return false;
  const uint32_t slots = GpuU32(base, at + static_cast<uint32_t>(geo.blend_indices));
  const uint32_t weights = GpuU32(base, at + static_cast<uint32_t>(geo.blend_weights));
  float sum[3] = {0.0f, 0.0f, 0.0f}, turned[3] = {0.0f, 0.0f, 0.0f}, total = 0.0f, by_rule[4];
  SkinWeights(weights, by_rule);  // rn94a
  for (int k = 0; k < 4; ++k) {
    const float weight = by_rule[k];
    if (weight == 0.0f) continue;
    const uint32_t slot = (slots >> (8 * k)) & 255u;
    const uint32_t bone = remap ? U16(base, surface + kSurfaceBones + 2 * slot) : slot;
    if (bone >= count) continue;
    const uint32_t inverse = records + bone * kBoneRecord + kBoneInverseBind;
    float v[3], w[3] = {0.0f, 0.0f, 0.0f};  // the vertex and its normal in the bone's space
    for (int c = 0; c < 3; ++c) {
      const float r0 = g::ReadF32(base, inverse + 4 * c), r1 = g::ReadF32(base, inverse + 16 + 4 * c),
                  r2 = g::ReadF32(base, inverse + 32 + 4 * c);
      v[c] = p[0] * r0 + p[1] * r1 + p[2] * r2 + g::ReadF32(base, inverse + 48 + 4 * c);
      if (n) w[c] = n[0] * r0 + n[1] * r1 + n[2] * r2;
    }
    float m[16];
    for (uint32_t e = 0; e < 16; ++e) m[e] = g::ReadF32(base, bones + bone * 64 + 4 * e);
    for (int c = 0; c < 3; ++c) {
      sum[c] += weight * (v[0] * m[c] + v[1] * m[4 + c] + v[2] * m[8 + c] + m[12 + c]);
      turned[c] += weight * (w[0] * m[c] + w[1] * m[4 + c] + w[2] * m[8 + c]);
    }
    total += weight;
  }
  if (total <= 0.0f) return false;
  for (int c = 0; c < 3; ++c) out[c] = sum[c] / total;
  if (n && n_out) {  // ngl_vk's shader normalizes it; a bad one leaves 0, 0, 0 (the triangle's normal)
    const bool finite = std::isfinite(turned[0]) && std::isfinite(turned[1]) && std::isfinite(turned[2]);
    for (int c = 0; c < 3; ++c) n_out[c] = finite ? turned[c] / total : 0.0f;
  }
  return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

// side216 [acct2-bro] 2026-11-07: SkinPosition for every corner of one surface, with each bone's two matrices (its
// inverse bind and the object's pose) read from guest memory and multiplied once per surface instead of once per
// corner and weight (28 big-endian reads each: SkinPosition was 13% of the worker at 330 fps). The result is the
// same up to float rounding: out = p x (inverse bind x pose), the two steps folded into one.
class SurfaceSkin {
 public:
  SurfaceSkin(uint8_t* base, uint32_t surface, uint32_t object) : base_(base), surface_(surface) {
    slot_bones_.fill(kSlotUnread);  // [acct2-bro] 2026-11-13 rn79b
    const uint32_t posed = g::ReadU32(base, object + kObjectBoneCount), bones = g::ReadU32(base, object + kObjectBones);
    if (!GameData(bones) || posed == 0 || posed > 512) return;  // [rexglue-native-mem] 2026-11-11: the AnimHeap
    const uint32_t model = g::ReadU32(base, object + kObjectModel);
    const uint32_t skeleton = Readable(model) ? g::ReadU32(base, model + kModelSkeleton) : 0;
    if (!Readable(skeleton)) return;
    count_ = std::min(posed, g::ReadU32(base, skeleton + kSkeletonBoneCount));  // side150, as SkinPosition
    records_ = g::ReadU32(base, skeleton + kSkeletonBones);
    if (count_ == 0 || !Readable(records_)) {
      count_ = 0;
      return;
    }
    bones_ = bones;
    matrices_.resize(count_);
    ready_.assign(count_, 0);
  }

  bool ok() const { return count_ != 0; }

  // SkinPosition(..., remap true, ...) for one corner.
  bool Skin(const Geometry& geo, uint32_t at, const float p[3], float out[3], const float* n, float* n_out) {
    return SkinWith(GpuU32(base_, at + static_cast<uint32_t>(geo.blend_indices)),
                    GpuU32(base_, at + static_cast<uint32_t>(geo.blend_weights)), p, out, n, n_out);
  }

  // The same with the corner's bone slots and weights (the two words as GpuU32 reads them) already read.
  bool SkinWith(uint32_t slots, uint32_t weights, const float p[3], float out[3], const float* n, float* n_out) {
    float sum[3] = {0.0f, 0.0f, 0.0f}, turned[3] = {0.0f, 0.0f, 0.0f}, total = 0.0f, by_rule[4];
    SkinWeights(weights, by_rule);  // [acct2-bro] 2026-11-14 rn94a
    for (int k = 0; k < 4; ++k) {
      const float weight = by_rule[k];
      if (weight == 0.0f) continue;
      const uint32_t slot = (slots >> (8 * k)) & 255u;
      const uint32_t bone = BoneOfSlot(slot);  // [acct2-bro] 2026-11-13 rn79b (was read here every time)
      if (bone >= count_) continue;
      const Matrix& m = MatrixOf(bone);
      for (int c = 0; c < 3; ++c) {
        sum[c] += weight * (p[0] * m.a[0][c] + p[1] * m.a[1][c] + p[2] * m.a[2][c] + m.b[c]);
        if (n) turned[c] += weight * (n[0] * m.a[0][c] + n[1] * m.a[1][c] + n[2] * m.a[2][c]);
      }
      total += weight;
    }
    if (total <= 0.0f) return false;
    for (int c = 0; c < 3; ++c) out[c] = sum[c] / total;
    if (n && n_out) {
      const bool finite = std::isfinite(turned[0]) && std::isfinite(turned[1]) && std::isfinite(turned[2]);
      for (int c = 0; c < 3; ++c) n_out[c] = finite ? turned[c] / total : 0.0f;
    }
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
  }

 private:
  struct Matrix {
    float a[3][3];  // a point's row j to the result's column c
    float b[3];     // the translation
  };

  // The inverse bind (rows r_j at +16 j, its translation t at +48) then the pose m (4 x 4, rows of 4): a[j][c] =
  // sum over k of r_j[k] m[4k + c], b[c] = sum over k of t[k] m[4k + c] + m[12 + c].
  const Matrix& MatrixOf(uint32_t bone) {
    Matrix& out = matrices_[bone];
    if (ready_[bone]) return out;
    const uint32_t inverse = records_ + bone * kBoneRecord + kBoneInverseBind;
    float r[4][3], m[16];
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 3; ++k) r[j][k] = g::ReadF32(base_, inverse + 16 * j + 4 * k);
    for (uint32_t e = 0; e < 16; ++e) m[e] = g::ReadF32(base_, bones_ + bone * 64 + 4 * e);
    for (int c = 0; c < 3; ++c) {
      for (int j = 0; j < 3; ++j) out.a[j][c] = r[j][0] * m[c] + r[j][1] * m[4 + c] + r[j][2] * m[8 + c];
      out.b[c] = r[3][0] * m[c] + r[3][1] * m[4 + c] + r[3][2] * m[8 + c] + m[12 + c];
    }
    ready_[bone] = 1;
    return out;
  }

  // [acct2-bro] 2026-11-13 rn79b: the bone a corner's slot names, from the surface's table (+kSurfaceBones, 16 bits
  // a slot), read the first time the slot is asked for (it was read for every corner's every bone: about 45,000
  // corners a frame on The Mace)
  uint32_t BoneOfSlot(uint32_t slot) {
    uint16_t& bone = slot_bones_[slot & 255u];
    if (bone == kSlotUnread) bone = static_cast<uint16_t>(U16(base_, surface_ + kSurfaceBones + 2 * slot));
    return bone;
  }
  static constexpr uint16_t kSlotUnread = 0xFFFF;  // (a slot that reads 0xFFFF is read again: past count_ anyway)

  uint8_t* base_;
  uint32_t surface_;
  uint32_t bones_ = 0, records_ = 0, count_ = 0;
  std::vector<Matrix> matrices_;
  std::vector<uint8_t> ready_;
  std::array<uint16_t, 256> slot_bones_;  // rn79b
};

// side218 [acct2-bro] 2026-11-07: what a skinned surface's corners hold that the bones don't change (the bind-pose
// position and normal, both texture coordinates, the bone slots and weights), decoded from guest memory once and
// kept, so a frame only blends the bones. Kept by surface; decoded again when the surface's vertex range changes or a
// sample of its bytes does (16 bytes of every 8th corner: the game rewrites some vertex buffers between frames).
struct SkinSource {
  uint32_t vertices = 0, start = 0, count = 0, stride = 0;
  uint64_t check = 0;
  bool normals = false;
  std::vector<float> rest;  // 10 a corner: position 3, normal 3, the two texture coordinates 2 + 2
  std::vector<uint8_t> has_normal;
  std::vector<uint32_t> slots, weights;
};
// By surface. A source is never changed: one that no longer fits is replaced, and whoever still reads the old one
// keeps it alive.
std::mutex g_skin_source_mutex;
std::unordered_map<uint32_t, std::shared_ptr<const SkinSource>> g_skin_sources;
constexpr size_t kRestFloats = 10;

uint64_t SkinCheck(uint8_t* base, const Geometry& geo) {
  uint64_t h = 1469598103934665603ull;  // FNV-1a over the sampled words
  for (uint32_t i = 0; i < geo.vertex_count; i += 8) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    for (uint32_t k = 0; k + 4 <= 16 && k + 4 <= geo.stride; k += 4) {
      h ^= GpuU32(base, at + k);
      h *= 1099511628211ull;
    }
  }
  return h;
}

std::shared_ptr<const SkinSource> SkinSourceFor(uint8_t* base, uint32_t surface, const Geometry& geo, bool normals) {
  const uint64_t check = SkinCheck(base, geo);
  {
    const std::lock_guard<std::mutex> lock(g_skin_source_mutex);
    const auto found = g_skin_sources.find(surface);
    if (found != g_skin_sources.end()) {
      const SkinSource& kept = *found->second;
      if (kept.vertices == geo.vertices && kept.start == geo.vertex_start && kept.count == geo.vertex_count &&
          kept.stride == geo.stride && kept.check == check && kept.normals == normals && !kept.rest.empty())
        return found->second;
    }
  }
  const auto made = std::make_shared<SkinSource>();
  SkinSource& src = *made;
  src.vertices = geo.vertices;
  src.start = geo.vertex_start;
  src.count = geo.vertex_count;
  src.stride = geo.stride;
  src.check = check;
  src.normals = normals;
  src.rest.assign(static_cast<size_t>(geo.vertex_count) * kRestFloats, 0.0f);
  src.has_normal.assign(geo.vertex_count, 0);
  src.slots.resize(geo.vertex_count);
  src.weights.resize(geo.vertex_count);
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* r = &src.rest[static_cast<size_t>(i) * kRestFloats];
    for (int k = 0; k < 3; ++k) r[k] = VertexFloat(base, at + static_cast<uint32_t>(geo.position) + 4 * k, geo.endian);
    src.has_normal[i] = normals && VertexNormal(base, at, geo, &r[3]);  // side134
    VertexUv(base, at, geo, 0, &r[6], &r[7]);
    VertexUv(base, at, geo, 1, &r[8], &r[9]);
    src.slots[i] = GpuU32(base, at + static_cast<uint32_t>(geo.blend_indices));
    src.weights[i] = GpuU32(base, at + static_cast<uint32_t>(geo.blend_weights));
  }
  const std::lock_guard<std::mutex> lock(g_skin_source_mutex);
  g_skin_sources[surface] = made;
  return made;
}

// This frame's corners of a skinned surface (0 when it isn't skinned or can't be): positions skinned, texture
// coordinates as the mesh's.
thread_local bool t_skin_watch = false;  // rn40o: the caller's draw is a watched helmet (debug only)

// [acct2-bro] 2026-11-13 rn63b (debug only): cod3_debug_ngl_side_watch may hold several texts with commas between
// them ("dead_tree,deciduous,bushtree"), so one run watches a level's kinds of trees together. watch: the setting in
// lower case; lowered: a texture's name in lower case. True when the name holds one of the texts.
bool WatchHolds(const std::string& watch, const std::string& lowered) {
  size_t from = 0;
  while (from <= watch.size()) {
    const size_t comma = watch.find(',', from);
    const std::string part = watch.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
    if (!part.empty() && lowered.find(part) != std::string::npos) return true;
    if (comma == std::string::npos) break;
    from = comma + 1;
  }
  return false;
}

// rn40p: whether a texture's own name holds cod3_debug_ngl_side_watch (as WatchDraw matches; debug only)
bool WatchedTextureName(uint8_t* base, uint32_t texture) {
  const std::string watch = Lower(REXCVAR_GET(cod3_debug_ngl_side_watch));
  if (watch.empty()) return false;
  const std::string name = GameTexture(base, texture).Name("");
  return !name.empty() && WatchHolds(watch, Lower(name));  // rn63b
}

// rn42a: what the last SkinnedCorners call made (debug only, read by LogNearSkinned): whether the object's bones were
// found, how many corners fell back to their rest place, and the skinned corners' bounds
thread_local struct {
  bool ok = false;
  uint32_t corners = 0, fallbacks = 0;
  float low[3] = {}, high[3] = {};
} t_skin_made;

// [acct2-bro] 2026-11-12 rn59a (debug, cod3_debug_ngl_side_flicker): is a skinned object's pose already there when
// its corners are made? The native side reads a frame at its list send, before the game draws it. At a hitch the
// two soldiers in Saint-Lo's camp come as their other model set for one frame (the game's own choice: its lists
// hold it), and natively that set stands in another pose (the first account's "one-frame soldier pose glitch").
// Kept for each skinned object of a frame: where its bones are (object +0xA8), how many (+0xA4), a check of those
// matrices as read and its first bone's place. At the next frame's first skinned surface the same memory is read
// again: a pose that differs by then was written after the read (or the memory was taken for something else: the
// lines give the address). Each pose as found then is remembered by its address for eight frames, so a read that
// equals one of them was an earlier frame's pose still lying there. A model no object had the frame before gets a
// line of its own; every 300 frames a line sums up.
namespace pose_watch {
struct Read {
  uint32_t object = 0, model = 0, bones = 0, posed = 0;
  uint64_t check = 0;    // of the posed matrices as read
  float first[3] = {};   // the first bone's place as read
  int age = -1;          // the read equals the pose found at this address `age` frames before; -1: none known
  bool fresh = false;    // rn59c: no object had its model the frame before
};
struct Found {
  uint64_t check = 0, frame = 0;
};
struct Totals {
  uint64_t from = 0, reads = 0, written_after = 0, gone = 0, earlier[4] = {}, fresh = 0, fresh_written_after = 0;
};
static std::vector<Read> g_reads;                         // this frame's skinned objects
static std::vector<uint32_t> g_models_before;             // the models the frame before's objects had
static std::unordered_map<uint32_t, Found> g_found;       // by the bones' address
static uint64_t g_frame = 0;
static Totals g_totals;
static int g_lines = 0;

// rn59b: what was made of each skinned object of a frame: its model and skeleton, where the object stands and its
// size, nine of its bones' places (in the object's space) and the bounds of all its skinned corners. Said for an
// object whose model no object had the frame before, for the objects standing there the frame before and for those
// standing there the frame after: ls1 showed the pose is there when it is read, yet the soldier stands upright on
// that frame natively and sits in the game's own picture (tn1, frame 3605).
constexpr uint32_t kShapeBones[9] = {0, 4, 8, 16, 24, 32, 48, 64, 80};
struct Shape {
  uint32_t object = 0, model = 0, skeleton = 0, skeleton_bones = 0, posed = 0, bones = 0;
  uint32_t surfaces = 0, corners = 0, at_rest = 0;
  float place[3] = {}, size[3] = {}, low[3] = {}, high[3] = {};
  float bone[9][3] = {};
};
static std::vector<Shape> g_shapes, g_shapes_before;   // this frame's objects, the frame before's
static std::vector<std::array<float, 3>> g_after;      // where a new model stood: the frame after is still to say
static int g_shape_lines = 0;
constexpr int kShapeLines = 900;
constexpr size_t kShapeNewMost = 4;  // a frame with more new models than this (a level's first) says nothing

std::string Text(const Shape& shape) {
  char text[640];
  int at = std::snprintf(text, sizeof text, "object %08X model %08X (skeleton %08X, %u bones), %u posed at %08X; at "
                         "%.1f %.1f %.1f size %.3f %.3f %.3f; %u surfaces, %u corners, %u left at rest; skinned from "
                         "%.1f %.1f %.1f to %.1f %.1f %.1f; bones", shape.object, shape.model, shape.skeleton,
                         shape.skeleton_bones, shape.posed, shape.bones, shape.place[0], shape.place[1],
                         shape.place[2], shape.size[0], shape.size[1], shape.size[2], shape.surfaces, shape.corners,
                         shape.at_rest, shape.low[0], shape.low[1], shape.low[2], shape.high[0], shape.high[1],
                         shape.high[2]);
  for (int k = 0; k < 9 && at > 0 && at < static_cast<int>(sizeof text) - 40; ++k) {
    if (kShapeBones[k] >= shape.posed) break;
    at += std::snprintf(text + at, sizeof text - static_cast<size_t>(at), " %u (%.1f %.1f %.1f)", kShapeBones[k],
                        shape.bone[k][0], shape.bone[k][1], shape.bone[k][2]);
  }
  return text;
}

bool Near(const float a[3], const float b[3]) {
  return std::fabs(a[0] - b[0]) < 60.0f && std::fabs(a[1] - b[1]) < 60.0f && std::fabs(a[2] - b[2]) < 60.0f;
}

// One skinned surface's corners as SkinnedCorners made them, added to its object's shape
void Made(uint8_t* base, uint32_t object, uint32_t corners, uint32_t at_rest, const float low[3],
          const float high[3]) {
  Shape* shape = nullptr;
  for (Shape& one : g_shapes) {
    if (one.object == object) shape = &one;
  }
  if (!shape) {
    g_shapes.emplace_back();
    shape = &g_shapes.back();
    shape->object = object;
    shape->model = g::ReadU32(base, object + kObjectModel);
    shape->skeleton = Readable(shape->model) ? g::ReadU32(base, shape->model + kModelSkeleton) : 0;
    shape->skeleton_bones = Readable(shape->skeleton) ? g::ReadU32(base, shape->skeleton + kSkeletonBoneCount) : 0;
    shape->posed = g::ReadU32(base, object + kObjectBoneCount);
    shape->bones = g::ReadU32(base, object + kObjectBones);
    for (int row = 0; row < 3; ++row) {
      float sum = 0.0f;
      for (int c = 0; c < 3; ++c) {
        const float value = g::ReadF32(base, object + 16 * static_cast<uint32_t>(row) + 4 * static_cast<uint32_t>(c));
        sum += value * value;
      }
      shape->size[row] = std::sqrt(sum);
      shape->place[row] = g::ReadF32(base, object + 48 + 4 * static_cast<uint32_t>(row));
    }
    const bool readable = shape->posed != 0 && shape->posed <= 512 && GameData(shape->bones) &&
                          GameData(shape->bones + shape->posed * 64 - 4);
    for (int k = 0; k < 9 && readable; ++k) {
      if (kShapeBones[k] >= shape->posed) break;
      for (int c = 0; c < 3; ++c) {
        shape->bone[k][c] = g::ReadF32(base, shape->bones + kShapeBones[k] * 64 + 48 + 4 * static_cast<uint32_t>(c));
      }
    }
    std::memcpy(shape->low, low, sizeof shape->low);
    std::memcpy(shape->high, high, sizeof shape->high);
  }
  for (int c = 0; c < 3; ++c) {
    shape->low[c] = std::min(shape->low[c], low[c]);
    shape->high[c] = std::max(shape->high[c], high[c]);
  }
  ++shape->surfaces;
  shape->corners += corners;
  shape->at_rest += at_rest;
}

// At a frame's end (Finish): the lines for the objects named in `fresh`, and for the places noted the frame before
void SayShapes(const std::vector<uint32_t>& fresh) {
  if (g_shape_lines < kShapeLines) {
    for (const auto& place : g_after) {
      for (const Shape& shape : g_shapes) {
        if (!Near(shape.place, place.data())) continue;
        ++g_shape_lines;
        REXLOG_INFO("cod3: ngl side: rn59b frame {} (the frame after a new model's): {}", g_frame, Text(shape));
      }
    }
  }
  g_after.clear();
  for (uint32_t object : fresh) {
    if (g_shape_lines >= kShapeLines || fresh.size() > kShapeNewMost) break;
    for (const Shape& shape : g_shapes) {
      if (shape.object != object) continue;
      ++g_shape_lines;
      REXLOG_INFO("cod3: ngl side: rn59b frame {}: a model no object had the frame before: {}", g_frame, Text(shape));
      for (const Shape& before : g_shapes_before) {
        if (!Near(before.place, shape.place)) continue;
        ++g_shape_lines;
        REXLOG_INFO("cod3: ngl side: rn59b frame {} (the frame before it): {}", g_frame - 1, Text(before));
      }
      g_after.push_back({shape.place[0], shape.place[1], shape.place[2]});
    }
  }
  g_shapes_before = std::move(g_shapes);
  g_shapes.clear();
}

// A check of `posed` matrices at `bones` and the first one's place; false when they can't be read
bool Check(uint8_t* base, uint32_t bones, uint32_t posed, uint64_t& check, float first[3]) {
  if (posed == 0 || posed > 512 || !GameData(bones) || !GameData(bones + posed * 64 - 4)) return false;
  uint64_t sum = 1469598103934665603ull;  // FNV-1a over the words
  for (uint32_t at = 0; at < posed * 64; at += 4) sum = (sum ^ g::ReadU32(base, bones + at)) * 1099511628211ull;
  check = sum;
  for (int c = 0; c < 3; ++c) first[c] = g::ReadF32(base, bones + 48 + 4 * c);
  return true;
}

// The frame before's reads against the same memory now
void Finish(uint8_t* base, uint64_t frame) {
  uint32_t written_after = 0, gone = 0, fresh = 0;
  std::string names;
  std::vector<uint32_t> models, fresh_objects;  // rn59b: fresh_objects
  for (const Read& read : g_reads) {
    uint64_t now = 0;
    float first[3] = {};
    const bool there = Check(base, read.bones, read.posed, now, first);
    const bool moved = there && now != read.check;
    const bool known = std::find(g_models_before.begin(), g_models_before.end(), read.model) != g_models_before.end();
    const bool is_fresh = !g_models_before.empty() && !known;
    if (!there) {
      ++gone;
    } else {
      if (moved) ++written_after;
      g_found[read.bones] = Found{now, g_frame};
    }
    ++g_totals.earlier[read.age < 0 ? 0 : read.age >= 3 ? 3 : read.age];
    if (is_fresh) {
      ++fresh;
      fresh_objects.push_back(read.object);
      if (moved) ++g_totals.fresh_written_after;
      if (names.size() < 900) {
        char item[320];
        std::snprintf(item, sizeof item, "%sobject %08X model %08X, %u bones at %08X: %s; what was read %s; its first "
                      "bone at %.1f %.1f %.1f when read, %.1f %.1f %.1f now", names.empty() ? "" : " | ", read.object,
                      read.model, read.posed, read.bones,
                      !there ? "gone by now" : moved ? "written after it was read" : "as it was read",
                      read.age < 0    ? "equals no pose found there before"
                      : read.age == 1 ? "equals the pose found there 1 frame before"
                      : read.age == 2 ? "equals the pose found there 2 frames before"
                                      : "equals a pose found there 3 or more frames before",
                      read.first[0], read.first[1], read.first[2], first[0], first[1], first[2]);
        names += item;
      }
    }
    if (std::find(models.begin(), models.end(), read.model) == models.end()) models.push_back(read.model);
  }
  g_totals.reads += g_reads.size();
  g_totals.written_after += written_after;
  g_totals.gone += gone;
  g_totals.fresh += fresh;
  if (fresh && g_lines < 300) {
    ++g_lines;
    REXLOG_INFO("cod3: ngl side: rn59a frame {}: {} skinned objects, the pose of {} written after it was read, {} gone "
                "by the next frame; {} with a model no object had the frame before: {}", g_frame, g_reads.size(),
                written_after, gone, fresh, names);
  }
  if (frame >= g_totals.from + 300) {
    if (g_totals.reads) {
      REXLOG_INFO("cod3: ngl side: rn59a frames {} to {}: {} poses read; {} written after the read, {} gone by the "
                  "next frame; the read equals the pose found at its address 1 frame before {}, 2 frames {}, 3 or "
                  "more {}, none {}; {} of models new in their frame, {} of those written after the read",
                  g_totals.from, g_frame, g_totals.reads, g_totals.written_after, g_totals.gone, g_totals.earlier[1],
                  g_totals.earlier[2], g_totals.earlier[3], g_totals.earlier[0], g_totals.fresh,
                  g_totals.fresh_written_after);
    }
    g_totals = Totals{};
    g_totals.from = frame;
  }
  for (auto it = g_found.begin(); it != g_found.end();) {
    if (it->second.frame + 8 < frame) {
      it = g_found.erase(it);
    } else {
      ++it;
    }
  }
  g_models_before = std::move(models);
  g_reads.clear();
  SayShapes(fresh_objects);  // rn59b
}

// Called for each skinned surface as its corners are made
void Note(uint8_t* base, uint32_t object, uint64_t frame) {
  if (frame != g_frame) {
    Finish(base, frame);
    g_frame = frame;
  }
  for (const Read& read : g_reads) {
    if (read.object == object) return;
  }
  Read read;
  read.object = object;
  read.model = g::ReadU32(base, object + kObjectModel);
  read.posed = g::ReadU32(base, object + kObjectBoneCount);
  read.bones = g::ReadU32(base, object + kObjectBones);
  read.fresh = !g_models_before.empty() &&  // rn59c
               std::find(g_models_before.begin(), g_models_before.end(), read.model) == g_models_before.end();
  if (!Check(base, read.bones, read.posed, read.check, read.first)) return;
  const auto found = g_found.find(read.bones);
  if (found != g_found.end() && found->second.check == read.check && frame > found->second.frame) {
    read.age = static_cast<int>(std::min<uint64_t>(frame - found->second.frame, 1000));
  }
  g_reads.push_back(read);
}

// rn59c: whether this frame's skinned object has a model no object had the frame before (after its Note)
bool Fresh(uint32_t object) {
  for (const Read& read : g_reads) {
    if (read.object == object) return read.fresh;
  }
  return false;
}
}  // namespace pose_watch

// [acct2-bro] 2026-11-12 rn57c (debug, cod3_debug_ngl_side_flicker): a skinned surface's pose against the two frames
// before. The live frames of tn5 and tn6 show a soldier in another pose for one frame, then back (the owner's
// "one-frame soldier pose glitch"), and once a crumpled shape by the fence. Kept for each surface and object: where
// the object's bones were (object +0xA8), the skinned corners' bounds (in the object's space, so walking does not
// move them) and how many corners fell back to their rest place. A middle frame whose bounds are far from both
// neighbors', which agree, is logged.
void WatchPose(uint8_t* base, uint32_t surface, uint32_t object, uint64_t frame) {
  struct Seen {
    uint64_t frame = 0;
    uint32_t bones = 0, count = 0, fallbacks = 0;
    float low[3] = {}, high[3] = {};
  };
  static std::unordered_map<uint64_t, std::array<Seen, 2>> seen;  // surface and object -> the two frames before
  static int lines = 0;
  Seen now;
  now.frame = frame;
  now.bones = g::ReadU32(base, object + kObjectBones);
  now.count = g::ReadU32(base, object + kObjectBoneCount);
  now.fallbacks = t_skin_made.fallbacks;
  std::memcpy(now.low, t_skin_made.low, sizeof now.low);
  std::memcpy(now.high, t_skin_made.high, sizeof now.high);
  std::array<Seen, 2>& two = seen[static_cast<uint64_t>(surface) << 32 | object];
  const Seen before = two[0], middle = two[1];
  two[0] = middle;
  two[1] = now;
  if (before.frame + 2 != frame || middle.frame + 1 != frame) return;
  float jump = 0.0f, drift = 0.0f, size = 1.0f;
  for (int k = 0; k < 3; ++k) {
    jump = std::max({jump, std::fabs(middle.low[k] - before.low[k]), std::fabs(middle.high[k] - before.high[k])});
    drift = std::max({drift, std::fabs(now.low[k] - before.low[k]), std::fabs(now.high[k] - before.high[k])});
    size = std::max(size, before.high[k] - before.low[k]);
  }
  const bool jumped = jump > 0.08f * size && drift < 0.5f * jump;
  const bool fell = middle.fallbacks != before.fallbacks && now.fallbacks == before.fallbacks;
  if (!jumped && !fell) return;
  if (lines >= REXCVAR_GET(cod3_debug_ngl_side_flicker)) return;
  ++lines;
  REXLOG_INFO("cod3: ngl side: rn57c frame {} alone: skinned surface {:08X} of object {:08X}: its bounds moved {:.1f} "
              "(the surface is {:.1f} wide) and came back within {:.1f}; its bones at {:08X} x{} (the frame before "
              "{:08X} x{}, the frame after {:08X} x{}); corners left at rest {} (before {}, after {}); low {:.1f} "
              "{:.1f} {:.1f}, then {:.1f} {:.1f} {:.1f}, then {:.1f} {:.1f} {:.1f}",
              frame - 1, surface, object, jump, size, drift, middle.bones, middle.count, before.bones, before.count,
              now.bones, now.count, middle.fallbacks, before.fallbacks, now.fallbacks, before.low[0], before.low[1],
              before.low[2], middle.low[0], middle.low[1], middle.low[2], now.low[0], now.low[1], now.low[2]);
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
