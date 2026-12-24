// ngl_side/16_surface_corners.inc: part 16 of 33 of ngl_side.cpp, 968 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)
namespace oldclasses {

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9 (OLDCLASSES.md, Batch 9 item 1): the exact CPU copy of
// the game's light upload for the old lit classes, from the draw's own scene's light set (STALEBLOCK section 1: never
// the global [0x82912CC4] at take time, never another draw's value). Campaign and cod3mp are the same code (only the
// globals' addresses differ: 0x82150498 / 0x821683B0, 0x821502F8 / 0x82168210, 0x82150108 / 0x82168020, 0x820D6F98
// / 0x820E9088, 0x820D6ED8 / 0x820E8FC8, 0x82150420 / 0x82168338); their literal constants were read from both
// images and are the same: 1e-6 (0x358637BD: campaign 0x820164B0, cod3mp 0x820161A0), the way (0, 1, 0, 0)
// (0x8201CCC0 / 0x8201E010), 1.0 and 0.0. The arithmetic is the recompiled program's (the game runs it): vmaddfp and
// vnmsubfp -(a x b - c) rounded once, vrefp the console's estimate (game/console_math.h), vmsum3fp128 the xyz dot, all in
// flush-to-zero mode (denormal inputs read as 0, denormal results written as 0: the recomp's
// enableFlushModeUnconditional; its scalar float ops are host SSE too, so the same mode). One statement per rounding,
// so the host compiler can't fuse a multiply and an add.
#if defined(COD3_MP)
constexpr uint32_t kAlphaParamId = 0x82A86B6C;  // cod3mp 0x820E7DE0: lis -32088, lwz 27500 (0x820E7FA4)
#else
constexpr uint32_t kAlphaParamId = 0x82909EDC;  // 0x820D5C38 / 0x820D5E8C: lwz -24868(0x82910000)
#endif
constexpr float kNearLight = std::bit_cast<float>(0x358637BDu);  // 0x82150128's lfs: below it, no way of its own
constexpr uint32_t kLightNodesMost = 16;  // takelight keeps the first 16 active nodes (model_light.h kRecordedKinds)
constexpr uint32_t kSceneEye = 0x270;     // 0x820DF0AC: [the current scene] +624, the eye (cdAirplaneMetal's c5)

inline float Ftz(float x) { return std::fpclassify(x) == FP_SUBNORMAL ? std::copysign(0.0f, x) : x; }
inline float VMul(float a, float b) { return Ftz(Ftz(a) * Ftz(b)); }
inline float VAdd(float a, float b) { return Ftz(Ftz(a) + Ftz(b)); }
inline float VSub(float a, float b) { return Ftz(Ftz(a) - Ftz(b)); }
inline float VMadd(float a, float b, float c) { return cod3::ConsoleLane::MultiplyAdd(a, b, c); }  // vmaddfp
inline float VDiv(float a, float b) { return Ftz(Ftz(a) / Ftz(b)); }

// lvx: the 16 bytes at the address with its low four bits dropped
bool ReadVector(uint8_t* base, uint32_t at, float out[4]) {
  at &= ~0xFu;
  if (!Pointer(at) || !FieldEnd::IsReadable(at + 15)) return false;
  for (uint32_t k = 0; k < 4; ++k) out[k] = g::ReadF32(base, at + 4 * k);
  return true;
}

// 0x821502F8 [0x82168210] with 0x82150108 [0x82168020] for one active node and the point (r5): the record's way
// (+0..+8) and color (+16..+24) as 0x82150498 reads them. 1: a record; 0: none (kinds 2, 8 and above 8: r3 0);
// -1: its data can't be read (the game would read through it).
//   kind 1: the record is the node's data itself (+0x2C): way lvx data, color lfs data +16, +20, +24.
//   kinds 3, 4: a stack copy of data +64 (way) and data +80 (color), each lvx.
//   kinds 0, 5, 6, 7: a point light, L = lvx data, its color lvx data +16, near lfs +32, far lfs +36: d = P - L,
//     s = d.d; s < 1e-6 (or not a number: fcmpu / bge): way (0, 1, 0), color as it is; else k = 1 / fsqrts(s),
//     t = 1 - (s x k - near) / (far - near) held to [0, 1] (below 0 or not a number: 0), color x t, way d x k. The
//     call's own return (r3 0 when t was below 0) is dropped: 0x82150358's caller returns the record (mr r3, r6).
int LightRecord(uint8_t* base, uint32_t node, const float point[3], float way[3], float color[3]) {
  if (!SetLightMemory::IsReadable(node + 0x28, 8)) return -1;  // its kind and its data pointer
  const uint32_t kind = g::ReadU32(base, node + 0x28);
  const uint32_t data = g::ReadU32(base, node + 0x2C);
  if (kind > 8 || kind == 2 || kind == 8) return 0;  // 0x8215032C's table: 0x821503B8 (li r3, 0)
  if (!Pointer(data)) return -1;
  float v[4], c[4];
  if (kind == 1) {
    if (!SetLightMemory::ReadVector(base, data, v) || !SetLightMemory::IsReadable(data + 16, 12)) return -1;
    for (int k = 0; k < 3; ++k) {
      way[k] = v[k];
      color[k] = g::ReadF32(base, data + 16 + 4 * static_cast<uint32_t>(k));
    }
    return 1;
  }
  if (kind == 3 || kind == 4) {
    if (!SetLightMemory::ReadVector(base, data + 64, v) || !SetLightMemory::ReadVector(base, data + 80, c)) return -1;
    for (int k = 0; k < 3; ++k) {
      way[k] = v[k];
      color[k] = c[k];
    }
    return 1;
  }
  if (!SetLightMemory::ReadVector(base, data, v) || !SetLightMemory::ReadVector(base, data + 16, c) ||
      !SetLightMemory::IsReadable(data + 32, 8)) {
    return -1;
  }
  float d[3];
  for (int k = 0; k < 3; ++k) d[k] = VSub(point[k], v[k]);  // vsubfp v12, v13 (P), v0 (L)
  const float s = cod3::ConsoleVector::Dot3(d, d);  // vmsum3fp128
  if (!(s >= kNearLight)) {
    way[0] = 0.0f, way[1] = 1.0f, way[2] = 0.0f;  // 0x8201CCC0 [0x8201E010]
    for (int k = 0; k < 3; ++k) color[k] = c[k];
    return 1;
  }
  const float near_end = g::ReadF32(base, data + 32), far_end = g::ReadF32(base, data + 36);
  const float root = Ftz(std::sqrt(Ftz(s)));    // fsqrts
  const float k_inv = VDiv(1.0f, root);         // fdivs f11, f0 (1.0), f11
  const float reach = VMul(s, k_inv);           // fmuls f12, f12, f11
  const float past = VSub(reach, near_end);     // fsubs f12, f12, f13
  const float span = VSub(far_end, near_end);   // fsubs f13, f10, f13
  const float part = VDiv(past, span);          // fdivs f13, f12, f13
  float t = VSub(1.0f, part);                   // fsubs f13, f0, f13
  if (!(t >= 0.0f)) t = 0.0f;                   // fcmpu / bge: below 0 or unordered
  else if (t > 1.0f) t = 1.0f;
  for (int k = 0; k < 3; ++k) {
    color[k] = VMul(c[k], t);   // vmulfp128 v0, v11 (color), splat t
    way[k] = VMul(d[k], k_inv);  // vmulfp128 v13, v12 (d), splat k
  }
  return 1;
}

// 0x820D6F98 [0x820E9088] with 0x820D6ED8 [0x820E8FC8]: the object's rows (object +0x00..+0x3F) divided by their
// scale when [object +0x88]'s first word has bit 1 (1 / s by vrefp, one Newton step 2 - r x s (vnmsubfp with
// 0x82001E60's 2.0), x r; s = lvx that block +16), transposed (vmrghw / vmrglw / vperm 0x82001E80, 90, A0):
// m[c] = (R0'[c], R1'[c], R2'[c]); m[3] = -(t.x m[0] + t.y m[1] + t.z m[2]) with t the unscaled row 3 (vmulfp, two
// vmaddfp, vxor 0x82001E40). False when a word it reads can't be.
bool ObjectInverse(uint8_t* base, uint32_t object, float m[4][3]) {
  float row[4][4];
  for (uint32_t r = 0; r < 4; ++r) {
    if (!ReadVector(base, object + 16 * r, row[r])) return false;
  }
  if (!FieldEnd::IsReadable(object + 0x8B)) return false;
  const uint32_t scale_block = g::ReadU32(base, object + 0x88);
  if (!Pointer(scale_block) || !FieldEnd::IsReadable(scale_block + 3)) return false;
  if ((g::ReadU32(base, scale_block) >> 1) & 1u) {
    float s[4];
    if (!ReadVector(base, scale_block + 16, s)) return false;
    for (int r = 0; r < 3; ++r) {
      const float est = cod3::ConsoleLane::ReciprocalEstimate(s[r]);  // vrefp
      const float step = cod3::ConsoleLane::NegativeMultiplySubtract(est, s[r], 2.0f);  // vnmsubfp v0, v12, v13, v0 (2.0)
      const float inv = VMul(step, est);                // vmulfp128 v0, v0, v12
      for (int c = 0; c < 4; ++c) row[r][c] = VMul(row[r][c], inv);
    }
  }
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r) m[c][r] = row[r][c];
  for (int c = 0; c < 3; ++c) {
    float sum = VMul(row[3][0], m[0][c]);
    sum = VMadd(row[3][1], m[1][c], sum);
    sum = VMadd(row[3][2], m[2][c], sum);
    m[3][c] = -sum;
  }
  return true;
}

// 0x82150498 [0x821683B0]: cdSimple's family's light registers (SimpleAlpha's c6-c13, AirplaneMetal's c7-c14 by
// 0x82157580 [0x8216F478] at start 7). dir[i] (w 0) = -(record i's way) through the object's inverse rotation
// (vxor 0x8201CC70, vmulfp, vmaddfp x2, vperm 0x8201CD20 with 0x8201CC80's zero); color[0][i] / [1][i] / [2][i] =
// record i's +16 / +20 / +24 (transposed: the reds, greens and blues of the four); ambient = the set's +0x60. Unused
// slots: dir 0, colors 0.0 (0x820014D4). The point the records are made for: the model's middle ([object +0x80] +0x20)
// through the rows, x row0 + row3, then + y row1, then + z row2 (vmaddfp each).
//
// [world-gaps] 2026-12-22: a light's values go up as they are, also when one isn't a finite number. Until now the whole
// object was left out then (10 objects of the map ederdam, in every picture of a run). The console doesn't check: its
// vertex shaders take such a value through mul (0 x anything is 0), max (a value that isn't a number gives the other
// one, 0) and a saturate (the same), so the light adds nothing or the corner turns black, and the object is drawn.
// SimpleLightSum and the corners' XenosSat follow those rules, so every corner color is a number in [0, 1].
struct SimpleUpload {
  float dir[4][3] = {};
  float color[3][4] = {};
  float ambient[3] = {};
  float inverse[4][3] = {};  // 0x820D6F98's rows (AirplaneMetal reuses them for its c4 and c5)
  uint32_t first_node = 0;   // the set's first active node, 0 when none (0x82150420's)
  float point_object[3] = {};
  int lights = 0;
};
bool SimpleUploadOf(uint8_t* base, uint32_t scene, uint32_t object, SimpleUpload& up, std::string& why) {
  up = SimpleUpload{};
  const uint32_t model = FieldEnd::IsReadable(object + 0x83) ? g::ReadU32(base, object + 0x80) : 0;
  float middle[4], row[4][4];
  if (!Pointer(model) || !ReadVector(base, model + 0x20, middle)) {
    why = "no model to place its lights from";
    return false;
  }
  for (uint32_t r = 0; r < 4; ++r) {
    if (!ReadVector(base, object + 16 * r, row[r])) {
      why = "its object's rows can't be read";
      return false;
    }
  }
  float point[3];
  for (int c = 0; c < 3; ++c) {
    float p = VMadd(middle[0], row[0][c], row[3][c]);
    p = VMadd(middle[1], row[1][c], p);
    point[c] = VMadd(middle[2], row[2][c], p);
  }
  uint32_t nodes[kLightNodesMost] = {};
  uint32_t set = 0;
  const uint32_t count =
      takelight::ActiveLightNodes(base, scene, object, model + 0x20, nodes, kLightNodesMost, &set);
  float amb[4];
  if (!Pointer(set) || !SetLightMemory::ReadVector(base, set + 0x60, amb)) {
    why = "its view's light set can't be read";
    return false;
  }
  for (int c = 0; c < 3; ++c) up.ambient[c] = amb[c];
  if (!ObjectInverse(base, object, up.inverse)) {
    why = "its object's scale block can't be read";
    return false;
  }
  up.first_node = count > 0 && nodes[0] != set ? nodes[0] : 0;
  for (uint32_t i = 0; i < count && up.lights < 4; ++i) {
    if (nodes[i] == set) break;  // 0x8215053C: the chain ends at the set
    float way[3], color[3];
    const int got = LightRecord(base, nodes[i], point, way, color);
    if (got < 0) {
      why = "an active light whose data can't be read";
      return false;
    }
    if (got == 0) continue;
    const int at = up.lights++;
    for (int c = 0; c < 3; ++c) {
      float dir = VMul(-way[0], up.inverse[0][c]);
      dir = VMadd(-way[1], up.inverse[1][c], dir);
      up.dir[at][c] = VMadd(-way[2], up.inverse[2][c], dir);
      up.color[c][at] = color[c];
    }
    bool odd = false;
    for (int c = 0; c < 3; ++c) odd |= !std::isfinite(up.dir[at][c]) || !std::isfinite(up.color[c][at]);
    if (odd) OddLightNotes::Shared().Tell(base, nodes[i], object, way, color);
  }
  if (up.lights < 4 && count >= kLightNodesMost) {
    why = "more active lights than the 16 kept";
    return false;
  }
  return true;
}

// The four-light sum of cdSimple's family's vertex shaders at one corner, in their order (SimpleAlpha's 0x82004B30
// instructions 19-27 with c6-c13; AirplaneMetal's 0x82009B00 22-30 with c7-c14): r0 = max((n.dir0, n.dir1, n.dir2,
// n.dir3), 0) (dp3 each: x, then + y, then + z; Xenos' mul: 0 x anything is 0), r1.c = r0 . color[c] (dp4), then
// + the ambient. The caller applies its shader's last step.
void SimpleLightSum(const SimpleUpload& up, const float n[3], float out[3]) {
  float r0[4];
  for (int i = 0; i < 4; ++i) {
    float d = XenosMul(n[0], up.dir[i][0]);
    d = XenosMul(n[1], up.dir[i][1]) + d;
    d = XenosMul(n[2], up.dir[i][2]) + d;
    r0[i] = XenosMax(d, 0.0f);  // max r0, r0, c241.xxxx
  }
  for (int c = 0; c < 3; ++c) {
    float s = XenosMul(r0[0], up.color[c][0]);
    s = XenosMul(r0[1], up.color[c][1]) + s;
    s = XenosMul(r0[2], up.color[c][2]) + s;
    s = XenosMul(r0[3], up.color[c][3]) + s;
    out[c] = s + up.ambient[c];  // add r0.xyz, r1, c13 (add_sat r8.xyz, r1, c14)
  }
}

// cdSimpleAlpha's Render 0x820D5CB8 [0x820E7DE0] up to its draws: the color (c14), the blend mode, the depth-only
// pre-pass and its alpha reference (OLDCLASSES.md, Batch 6 item 2, re-read instruction by instruction in batch 9).
//   color = (1, 1, 1, material +0x2C) (0x82001D58's 1.0); when 0x820D5C38 says the color is animated (material +0x1C
//   bit 1, the object parameter [kAlphaParamId] present and not 1.0) the Render takes 0x820D5928's color instead:
//   not reproduced here, such a node is left out (counted).
//   The parameter v (present: its mask bit set): v == 1: mode 0 and the pre-pass; else the pre-pass when mode is 0;
//   and (not animated) alpha = v. Material +0x1C bit 0 asks for the pre-pass too.
//   Material +0x1C bit 2, or alpha == 1 with mode 0: alpha 1, no pre-pass, mode 3.
//   The pre-pass's alpha reference: fctiwz(material +0x30 x 255.0 (0x82001D50)). c14 = color x 0.5 (0x820014D8).
struct AlphaState {
  float c14[4] = {};
  int mode = 0;
  bool prepass = false;
  int32_t ref = 0;
};
bool AlphaStateOf(uint8_t* base, uint32_t object, uint32_t material, AlphaState& st, std::string& why) {
  st = AlphaState{};
  if (!Pointer(material) || !FieldEnd::IsReadable(material + 0x47)) {
    why = "its material can't be read";
    return false;
  }
  const uint32_t flags = g::ReadU32(base, material + 0x1C);
  int32_t mode = static_cast<int32_t>(g::ReadU32(base, material + 0x18));
  // the parameter as 0x820D5C38 / 0x820D5E8C read it: the mask's bit (sld by the id), then the word at (id + 2) x 4
  bool param = false;
  float value = 0.0f;
  {
    const uint32_t block = FieldEnd::IsReadable(object + kObjectParams + 3) ? g::ReadU32(base, object + kObjectParams) : 0;
    const uint32_t id = FieldEnd::IsReadable(kAlphaParamId + 3) ? g::ReadU32(base, kAlphaParamId) : 0xFFFFFFFFu;
    if (!Pointer(block) || !FieldEnd::IsReadable(block + 7)) {
      why = "its object's parameter block can't be read";
      return false;
    }
    const uint64_t mask = uint64_t{g::ReadU32(base, block)} << 32 | g::ReadU32(base, block + 4);
    const uint32_t shift = id & 127u;  // sld: the shift's low seven bits, 64 and above give 0
    if (shift < 64 && ((mask >> shift) & 1u)) {
      const uint32_t at = block + (id + 2u) * 4u;
      if (!FieldEnd::IsReadable(at + 3)) {
        why = "its object's parameter can't be read";
        return false;
      }
      param = true;
      value = g::ReadF32(base, at);
    }
  }
  if ((flags & 2u) && param && value != 1.0f) {
    why = "an animated color (0x820D5928) isn't reproduced";
    return false;
  }
  float alpha = g::ReadF32(base, material + 0x2C);
  bool prepass = (flags & 1u) != 0;
  if (param) {
    if (value == 1.0f) {
      mode = 0;
      prepass = true;
    } else if (mode == 0) {
      prepass = true;
    }
    alpha = value;  // not animated (checked above)
  }
  if ((flags & 4u) || (alpha == 1.0f && mode == 0)) {
    alpha = 1.0f;
    prepass = false;
    mode = 3;
  }
  const float scaled = g::ReadF32(base, material + 0x30) * 255.0f;  // fmuls f0, f13 (+0x30), f0 (255.0)
  st.ref = std::isnan(scaled) ? INT32_MIN
           : scaled >= 2147483648.0f ? INT32_MAX
           : scaled <= -2147483648.0f ? INT32_MIN
                                     : static_cast<int32_t>(scaled);  // fctiwz: toward zero, saturating
  st.mode = mode;
  st.prepass = prepass;
  const float color[4] = {1.0f, 1.0f, 1.0f, alpha};
  for (int k = 0; k < 4; ++k) st.c14[k] = VMul(color[k], 0.5f);  // vmulfp128 v0, v13, splat 0x820014D8
  return true;
}

// This frame's corners for cdSimpleAlpha: MeshFor's own, each with the main vertex shader's o1 (0x82004B30,
// instructions 27-28: rgb = saturate((sum + c13) x c14.rgb), a = saturate(c14.w)) in floats for ngl_vk.h
// color_twice (red, green in the lightmap's u, v; blue, alpha in the normal's x, y). prepass: o1 = 0.5 every way, so
// color_twice gives saturate(t x 0.5 x 2) = saturate(t), the pre-pass pixel shader 0x82004D38 (its alpha tested).
uint32_t AlphaCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                      const SimpleUpload& up, const float c14[4], bool prepass, std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.normal < 0) {
    why = "no normal in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  const float alpha = XenosSat(c14[3]);  // maxs_sat r0.w, c14.ww
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    float o[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    if (!prepass) {
      const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
      float n[3], sum[3];
      if (!VertexVector(base, at, geo, geo.normal, geo.normal_type, n)) {
        why = "a normal format not read here";
        return 0;
      }
      SimpleLightSum(up, n, sum);
      for (int k = 0; k < 3; ++k) o[k] = XenosSat(XenosMul(sum[k], c14[k]));  // mul_sat r0.xyz, r0, c14
      o[3] = alpha;
    }
    for (float v : o) {
      if (!std::isfinite(v)) {
        why = "a corner whose light isn't a finite number";
        return 0;
      }
    }
    c[5] = o[0];
    c[6] = o[1];
    c[8] = o[2];
    c[9] = o[3];
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// cdAirplaneMetal's c4 and c5 (its Render 0x820DEEC8 [0x820F0F60], 0x820DEFC4-0x820DF118): c4 = the first active
// light's way (0x82150420 [0x82168338]: the set's first node's record for the point object +0x30, or (0, 1, 0) when
// there is no node or no record) through the inverse rotation, w 0 (vmulfp, vmaddfp x2, vperm 0x82003290 with
// 0x82003260's zero), not negated; c5 = the eye (the draw's own scene's +0x270: [0x8290E9AC] +624 at the console's
// draw, the scene being drawn) x m[0] + m[3], + y m[1], + z m[2] (vmaddfp each), w 1. False with why when unreadable.
bool MetalWayAndEye(uint8_t* base, uint32_t scene, uint32_t object, const SimpleUpload& up, float c4[3], float c5[3],
                    std::string& why) {
  float way[3] = {0.0f, 1.0f, 0.0f}, color[3];
  if (up.first_node) {
    float place[4];
    if (!ReadVector(base, object + 0x30, place)) {
      why = "its object's place can't be read";
      return false;
    }
    const int got = LightRecord(base, up.first_node, place, way, color);
    if (got < 0) {
      why = "its first active light's data can't be read";
      return false;
    }
    if (got == 0) way[0] = 0.0f, way[1] = 1.0f, way[2] = 0.0f;  // 0x82150460: 0x8201CCC0's way
  }
  float eye[4];
  if (!Pointer(scene) || !ReadVector(base, scene + kSceneEye, eye)) {
    why = "its scene's eye can't be read";
    return false;
  }
  for (int c = 0; c < 3; ++c) {
    float w = VMul(way[0], up.inverse[0][c]);
    w = VMadd(way[1], up.inverse[1][c], w);
    c4[c] = VMadd(way[2], up.inverse[2][c], w);
    float e = VMadd(eye[0], up.inverse[0][c], up.inverse[3][c]);
    e = VMadd(eye[1], up.inverse[1][c], e);
    c5[c] = VMadd(eye[2], up.inverse[2][c], e);
    if (!std::isfinite(c4[c]) || !std::isfinite(c5[c])) {
      why = "its light way or eye isn't a finite number";
      return false;
    }
  }
  return true;
}

// This frame's corners for cdAirplaneMetal: its vertex shader 0x82009B00 per corner, in its order (p the place vf0,
// n vf1, t vf2, b vf3, the texture coordinates vf4):
//   o2 = (saturate(sum + c14), 1) (instructions 22-30, SimpleLightSum);  o3 = sge_sat(n . -c4, 0) (31-32);
//   h = normalize(normalize(c5 - p) - c4) (33-40, rsqc of |len^2|);  o1 = (0.5 + 0.5 h.t, 0.5 + 0.5 h.b) (41-43).
// For ngl_vk.h metal_sum: o1 in the lightmap's u, v, o2's red, green, blue in the normal, o3 (0 or 1) in the D3DCOLOR
// (0x00000000 or 0xFFFFFFFF: exactly 0 or 1 in every channel). The fog interpolant (o4) is read by neither pixel shader.
uint32_t MetalCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                      const SimpleUpload& up, const float c4[3], const float c5[3], std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.normal < 0 || geo.tangent < 0 || geo.binormal < 0) {
    why = "no normal, tangent or binormal in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    float n[3], t[3], b[3];
    if (!VertexVector(base, at, geo, geo.normal, geo.normal_type, n) ||
        !VertexVector(base, at, geo, geo.tangent, geo.tangent_type, t) ||
        !VertexVector(base, at, geo, geo.binormal, geo.binormal_type, b)) {
      why = "a normal, tangent or binormal format not read here";
      return 0;
    }
    float sum[3], lit[3];
    SimpleLightSum(up, n, sum);
    for (int k = 0; k < 3; ++k) lit[k] = XenosSat(sum[k]);  // add_sat r8.xyz, r1, c14 (the sum has the + c14)
    float facing = XenosMul(n[0], -c4[0]);                  // dp3 r0, r3, -c4
    facing = XenosMul(n[1], -c4[1]) + facing;
    facing = XenosMul(n[2], -c4[2]) + facing;
    const bool lit_side = facing >= 0.0f;                   // sge_sat o3, r0, c241.xxxx
    float to[3];
    for (int k = 0; k < 3; ++k) to[k] = -c[k] + c5[k];      // add r0.xyz, -r2, c5
    float len = XenosMul(to[0], to[0]);                     // dp3 r1.w, r0.xyzz, r0.xyzz
    len = XenosMul(to[1], to[1]) + len;
    len = XenosMul(to[2], to[2]) + len;
    float inv = XenosRsqc(len);                             // rsqc r1.w, |r1.w|
    float h[3];
    for (int k = 0; k < 3; ++k) h[k] = XenosMul(to[k], inv) + -c4[k];  // mul r0.xyz, r0, r1.w; add r0.xyz, r0, -c4
    len = XenosMul(h[0], h[0]);
    len = XenosMul(h[1], h[1]) + len;
    len = XenosMul(h[2], h[2]) + len;
    inv = XenosRsqc(len);
    for (float& v : h) v = XenosMul(v, inv);                // mul r0.xyz, r0, r1.w
    float across = XenosMul(h[0], t[0]);                    // dp3 r1.x, r0, r4
    across = XenosMul(h[1], t[1]) + across;
    across = XenosMul(h[2], t[2]) + across;
    float up_way = XenosMul(h[0], b[0]);                    // dp3 r1.y, r0, r5
    up_way = XenosMul(h[1], b[1]) + up_way;
    up_way = XenosMul(h[2], b[2]) + up_way;
    const float u = XenosMul(across, 0.5f) + 0.5f;          // mad r0.xy, r1, c241.yy, c241.yy
    const float v = XenosMul(up_way, 0.5f) + 0.5f;
    if (!std::isfinite(u) || !std::isfinite(v) || !std::isfinite(lit[0]) || !std::isfinite(lit[1]) ||
        !std::isfinite(lit[2])) {
      why = "a corner whose light or lookup isn't a finite number";
      return 0;
    }
    c[5] = u;
    c[6] = v;
    const uint32_t mask = lit_side ? 0xFFFFFFFFu : 0u;
    std::memcpy(&c[7], &mask, 4);
    c[8] = lit[0];
    c[9] = lit[1];
    c[10] = lit[2];
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10: the declaration cdAirplaneMetal's draw really binds
// agrees with the format list ReadFormat read (OLDCLASSES.md, Batch 10 item 1). The Render draws through
// nglDrawMeshSection 0x8213C9F8 [cod3mp 0x82155A80], whose 0x820C7760 [0x820D7820] sets the vertex declaration
// [surface +0x60] +8 (0x822E6630 [0x822B53F8]: device +11536) and stream 0 = surface +0x40 with the stride [+0x60] +0.
// That declaration is CreateVertexDeclaration 0x822E6650 [0x822B5418] of an element list: it
// counts the 12-byte elements up to stream 0xFF (+24 the count) and copies them to its +52 as they are. The vertex
// shader 0x82009B00 (byte-identical in cod3mp at 0x82009AD8) lists its fetches by use (its container's element words
// 0x00100006, 0x00003007, 0x00006008, 0x00007009, 0x0020500A: fetch instruction 6 POSITION, 7 NORMAL, 8 TANGENT, 9
// BINORMAL, 10 TEXCOORD, all index 0), and Direct3D binds each fetch to the declaration's element of that use and
// index: vf2 is TANGENT0 and vf3 BINORMAL0. So the inputs are proven when the bound declaration's stream-0 NORMAL0,
// TANGENT0 and BINORMAL0 are exactly one each at the offsets and types geo has; anything else (an unreadable
// declaration, a use on another stream or twice, another offset or type) is false with why: such a node is left out.
bool BoundDeclarationAgrees(uint8_t* base, uint32_t surface, const Geometry& geo, std::string& why) {
  const uint32_t format = FieldEnd::IsReadable(surface + kSurfaceFormat + 3) ? g::ReadU32(base, surface + kSurfaceFormat) : 0;
  const uint32_t declaration = Pointer(format) && FieldEnd::IsReadable(format + 11) ? g::ReadU32(base, format + 8) : 0;
  if (!Pointer(declaration) || !FieldEnd::IsReadable(declaration + 55)) {
    why = "its bound vertex declaration can't be read";
    return false;
  }
  const uint32_t count = g::ReadU32(base, declaration + 24);
  if (count == 0 || count > 64 || !FieldEnd::IsReadable(declaration + 52 + 12 * count - 1)) {
    why = "its bound vertex declaration can't be read";
    return false;
  }
  const uint32_t wants[3] = {kUsageNormal, kUsageTangent, kUsageBinormal};
  const int32_t offsets[3] = {geo.normal, geo.tangent, geo.binormal};
  const uint32_t types[3] = {geo.normal_type, geo.tangent_type, geo.binormal_type};
  int found[3] = {0, 0, 0};
  bool agree[3] = {false, false, false};
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t e = declaration + 52 + 12 * i;
    const uint32_t where = g::ReadU32(base, e), type = g::ReadU32(base, e + 4), use = g::ReadU32(base, e + 8);
    const uint32_t usage = (use >> 16) & 0xFF, index = (use >> 8) & 0xFF;
    for (int k = 0; k < 3; ++k) {
      if (usage != wants[k] || index != 0) continue;
      ++found[k];
      agree[k] = (where >> 16) == 0 && static_cast<int32_t>(where & 0xFFFF) == offsets[k] && type == types[k];
    }
  }
  for (int k = 0; k < 3; ++k) {
    if (found[k] != 1 || !agree[k]) {
      why = "its bound vertex declaration's normal, tangent or binormal isn't the format list's";
      return false;
    }
  }
  return true;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10 (item 1e): this frame's corners for cdSimpleUVAnim
// and cdPropeller lit by the exact light upload. Their Renders (0x820D7868 [0x820E9958], 0x820DC600 [0x820EE698]) call
// 0x82150F18(object) and 0x82150498(object, dirs, colors) themselves and upload c0-c3, the four ways (c4-c7), the
// reds, greens, blues and the ambient (c8-c11): SimpleUploadOf's registers at 4. Their vertex shaders (0x82005798
// instructions 14-26, 0x82007EA8 21-29; vf1 NORMAL0 by their containers' element words 0x00003006 / 0x00003007) make
// o1 = (saturate(sum + c11), 1) (SimpleLightSum then add_sat), and their pixel shader (0x82005998 and 0x820081F0, the
// same microcode) is saturate(t x o1). For ngl_vk.h color_twice (saturate((t x c) x 2)) each corner carries
// c = o1 x 0.5, exactly: halving and doubling are exact in binary floats, so (t x (o1 x 0.5)) x 2 rounds as t x o1
// (the corners are in [0, 1]; a value that small enough to lose a bit is flushed on the console anyway). The texture
// coordinates move as before (move: UVAnim's + c16, Propeller's turn). A primitive type remade by primtypes, a
// normal format not read here, or a value that isn't a number: 0 and why.
template <typename Move>
uint32_t SimpleLitCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                          const SimpleUpload& up, Move move, std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.normal < 0) {
    why = "no normal in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float n[3], sum[3], o[3];
    if (!VertexVector(base, at, geo, geo.normal, geo.normal_type, n)) {
      why = "a normal format not read here";
      return 0;
    }
    SimpleLightSum(up, n, sum);
    for (int k = 0; k < 3; ++k) o[k] = XenosSat(sum[k]);  // add_sat r0.xyz, r1, c11 (the sum has the + c11)
    move(c[3], c[4]);
    if (!std::isfinite(c[3]) || !std::isfinite(c[4])) {
      why = "a corner whose texture coordinates aren't a number";
      return 0;
    }
    c[5] = o[0] * 0.5f;
    c[6] = o[1] * 0.5f;
    c[8] = o[2] * 0.5f;
    c[9] = 0.5f;  // maxs_sat r0.w, c241.zz: 1, halved
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10 (item 1e): cdSimple's fog registers, 0x82157470
// [cod3mp 0x8216F368, the same code] as its Render 0x820E0AB8 [0x820F2B50] calls it (r3 = 12, the object, f1-f4 =
// [the current scene] +984, +988, +992, +996; natively the draw's own scene, STALEBLOCK):
//   c12 = (f3, f1, 1 / (f2 - f1), f4 - f3)   (fsubs, fdivs of 0x820014D0's 1.0, fsubs)
//   c13 = the eye ([scene] +0x120) x m[0] + m[3], + y m[1], + z m[2] (vmaddfp each; m = 0x820D6F98's rows), w 1
// (vperm 0x8201EC80 with 0x8201EC20's ones; the vertex shader reads c13.xyz only). And c16 = the scene's +0x3F0
// (0x820E0C80-0x820E0C9C: the device's vertex constant 16, 0x822E5F30's (c + 112) x 16 = 2048), of which the vertex
// shader keeps saturate(c16).xyz (max_sat r5.xyz, c16, c16). Scalar float steps flush as the vector ones (the
// recomp's flush mode is the whole host unit's). False with why when unreadable or not numbers.
struct SimpleFog {
  float c12[4] = {};
  float eye[3] = {};
  float color[3] = {};
};
constexpr uint32_t kSceneFogEye = 0x120;  // 0x82157514: [the current scene] +288
bool SimpleFogOf(uint8_t* base, uint32_t scene, const SimpleUpload& up, SimpleFog& fog, std::string& why) {
  float eye[4];
  if (!Pointer(scene) || !FieldEnd::IsReadable(scene + 0x3FB) || !ReadVector(base, scene + kSceneFogEye, eye)) {
    why = "its scene's fog or eye can't be read";
    return false;
  }
  const float f1 = g::ReadF32(base, scene + 0x3D8), f2 = g::ReadF32(base, scene + 0x3DC);
  const float f3 = g::ReadF32(base, scene + 0x3E0), f4 = g::ReadF32(base, scene + 0x3E4);
  fog.c12[0] = f3;
  fog.c12[1] = f1;
  fog.c12[2] = VDiv(1.0f, VSub(f2, f1));  // fsubs f13, f2, f1; fdivs f0, 1.0, f13
  fog.c12[3] = VSub(f4, f3);              // fsubs f0, f4, f3
  for (int c = 0; c < 3; ++c) {
    float e = VMadd(eye[0], up.inverse[0][c], up.inverse[3][c]);
    e = VMadd(eye[1], up.inverse[1][c], e);
    fog.eye[c] = VMadd(eye[2], up.inverse[2][c], e);
    fog.color[c] = XenosSat(g::ReadF32(base, scene + 0x3F0 + 4 * c));  // max_sat r5.xyz, c16, c16
  }
  for (float v : fog.c12) {
    if (!std::isfinite(v)) {
      why = "its scene's fog isn't a number";
      return false;
    }
  }
  for (int c = 0; c < 3; ++c) {
    if (!std::isfinite(fog.eye[c])) {
      why = "its scene's eye isn't a number";
      return false;
    }
  }
  return true;
}

// This frame's corners for cdSimple (batch 10, item 1e): its vertex shader 0x8200ABB8 (the node's +24 byte 0; vf1
// NORMAL0 by its element word 0x00003006) per corner, in its order:
//   o1 = (saturate(sum + c11), 1) (instructions 20-28, SimpleLightSum then add_sat);
//   r0 = p - c13; d = r0 . r0 (dp3: x, then + y, then + z); r0 = d x rsqc(d) - c12.y; r0 = r0 x c12.z;
//   r0 = r0 x c12.w + c12.x; o2.w = saturate(1 - r0) (instructions 12-18; each mad a multiply then an add)
// For ngl_vk.h simple_fog: o1's red, green, blue in the lightmap's u, v and the normal's x, the weight in the
// normal's y (the fog color is the draw's).
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12 (item 2): colored, the node's +24 byte 1: vertex shader 0x8200ADD0, the same
// program with vf1 = COLOR0 (element word 0x0000A006; NORMAL0 is vf2, 0x00003007): o1.xyz = saturate((sum + c11) x
// color.rgb) (instructions 29-30: add, then mul_sat), o1.w = 1, the fog as before. The color is the corner's D3DCOLOR
// (only that declared type is taken) as the fetch reads it, each byte / 255 (the format's value, correctly rounded;
// the GPU's converter is not documented past that: a last-bits limit, as rsqc's). fullbright ("fullbright" 1): the
// pixel shader 0x8200B0C8 reads o2 alone (its inputs TEXCOORD0, COLOR1: words 0x0000F050, 0x0000F1A1) and is
// 0x8200B000 with o1 = 1 (saturate(t x 1) is saturate(t)), so o1 is (1, 1, 1) here.
uint32_t SimpleFogCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                          const SimpleUpload& up, const SimpleFog& fog, bool colored, bool fullbright,
                          std::string& why) {
  if (colored && (geo.color < 0 || geo.color_type != kDeclD3dColor ||
                  static_cast<uint32_t>(geo.color) + 4 > geo.stride)) {
    why = "its vertex-colored shader 0x8200ADD0 with no D3DCOLOR color in its format";
    return 0;
  }
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.normal < 0) {
    why = "no normal in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float n[3], sum[3], o[3];
    if (!VertexVector(base, at, geo, geo.normal, geo.normal_type, n)) {
      why = "a normal format not read here";
      return 0;
    }
    SimpleLightSum(up, n, sum);
    if (fullbright) {
      o[0] = o[1] = o[2] = 1.0f;  // batch 12: 0x8200B0C8 reads no o1
    } else if (colored) {          // batch 12: 0x8200ADD0's add r0.xyz, r1, c11; mul_sat r0.xyz, r0, r2
      const uint32_t color = CornerColor(base, at, geo);
      for (int k = 0; k < 3; ++k)
        o[k] = XenosSat(XenosMul(sum[k], static_cast<float>((color >> (16 - 8 * k)) & 0xFFu) / 255.0f));
    } else {
      for (int k = 0; k < 3; ++k) o[k] = XenosSat(sum[k]);  // add_sat r0.xyz, r1, c11
    }
    float to[3];
    for (int k = 0; k < 3; ++k) to[k] = c[k] + -fog.eye[k];  // add r0.xyz, r1, -c13
    float d = XenosMul(to[0], to[0]);                        // dp3 r0.x, r0, r0
    d = XenosMul(to[1], to[1]) + d;
    d = XenosMul(to[2], to[2]) + d;
    const float inv = XenosRsqc(d);                          // rsqc r1.x, |r0.x|
    float r = XenosMul(d, inv) + -fog.c12[1];                // mad r0.x, r0.x, r1.x, -c12.y
    r = XenosMul(r, fog.c12[2]);                             // mul r0.x, r0, c12.z
    r = XenosMul(r, fog.c12[3]) + fog.c12[0];                // mad r0.x, r0, c12.w, c12.x
    const float weight = XenosSat(-r + 1.0f);                // add_sat r5.w, -r0.x, c241.z (1)
    if (!std::isfinite(o[0]) || !std::isfinite(o[1]) || !std::isfinite(o[2])) {
      why = "a corner whose light isn't a number";
      return 0;
    }
    c[5] = o[0];
    c[6] = o[1];
    c[8] = o[2];
    c[9] = weight;
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12 (OLDCLASSES.md, Batch 12 item 1): cdFlag (Render
// 0x820D8380), the flags on their poles. Everything below is read from the game's own code: the Render's asm (saved in
// helpers/oldclasses/b11/flag/ and b12/flag/, traced op by op by b12/flag/trace.py), its frame function 0x820D8080
// and its vertex shader 0x82005AC8 (the SDK's listing; its constant table names c0 FlopAdjust, c1 ShadeScale, c2
// Time, c3 FlopTime, c4 Ripple, c5 FlopScale, c6 SpeedTop, c7 SpeedBottom, c8-c11 FlagToScreen, c12-c13 LocalToFlag,
// c14 Vertical; its literals c252-c255 from the container's definition block, words 0x270-0x2AF).
// The Render, in order: cull 2 when material +0x14 is 1, else 0 (0x820D83A4-0x820D83B4: (x - 1) cntlzw, bit 1);
// ALPHABLENDENABLE 0, ALPHATESTENABLE 1, ALPHAFUNC 6 (GEQUAL), ALPHAREF 128; stage 0 = material +0x10 (0x8213EB90),
// wrapped (0x820D0E98(0, 0)); 0x820D8080(frame, surface, 5.0) (below); then 15 vertex constants from c0
// (0x822E5F30(dev, 0, r1 + 256, 15)):
//   c0 = (-2.0106194, 0.50265485, 0, 0) (0x8200205C, 0x82002058), c1 = (1, 0.6, 0.3, 0) (0x820014D0, 0x82001928,
//   0x82001924), c4 = 0.2 (0x8200192C), c5 = 0.35 (0x82002064), c6 = 2 pi (0x8207C800), c7 = 4 pi (0x82002060), all
//   four lanes alike;
//   c2 = T x material +0x1C (fmuls), c3 = c2 x pi / 2 (0x8207C948, fmuls), T = the world time (0x82909D50: natively
//   the draw's own scene's +0x41C, STALEBLOCK section 1) plus, when the object's parameter [0x82909F08] is set (the
//   mask bit), (its word & 0xFFF) x (1 / 4095) (0x8207CE38) x 100 (0x82002068) (fcfid, fmuls, fmadds);
//   c8-c11 = the object's +0x40 rows times the frame (row i: F0 . Mi, F1 . Mi, F2 . Mi, F3 . Mi + Mi.w): that is
//   LocalToScreen x the frame, so here the corners are put back through the frame into the mesh's own space and drawn
//   with d.world and the view's own camera, as every old class (the product's last bits only);
//   c12, c13, c14 = the frame's inverse rows: cross(F1, F2), cross(F2, F0), cross(F0, F1) over the determinant, w =
//   -(F3 . the row). The shader names only two rows LocalToFlag and reads c14.x as Vertical, so the game's Vertical
//   is the third inverse row's x: reproduced as it is.
// Natively the values come from the draw's own scene (its time) and the game's own data at take time (the mesh's
// sphere, the material, the object's parameter: none of them is in a shared material block).
// cod3mp's twin 0x820EA470 uploads only 14 constants, without the material's speed, for its own shader 0x82005B08
// (no Vertical, its literals in another order): class FlagProgram, below.
#if defined(COD3_MP)
constexpr uint32_t kFlagPhaseId = 0x82A86B98;  // cod3mp 0x820EA470's lwz 27544(0x82A80000)
#else
constexpr uint32_t kFlagPhaseId = 0x82909F08;  // 0x820D8380's lwz -24824(0x82910000)
#endif

// [clock-effects-audit] 2026-12-22: the two flag programs. cod3mp's flags were left out in every view (127 nodes over
// 31 picture frames with 3 players: results/clock-effects-audit-1221/proof/marks/peek-wine/TALLY.txt) because its
// Render and shader had not been read. Read now, from the game's own code (results/clock-effects-audit-1221/mpflag:
// the 12-08 tracer on the Render's asm, both shader containers' words, both frame functions' decompiles):
//   the Render 0x820EA470 sets the same device state (cull from material +0x14, alpha test GEQUAL 128, stage 0 =
//   material +0x10 wrapped), calls a frame function 0x820EA170 that is the campaign's 0x820D8080 word for word with
//   the same 5.0, adds the object's phase the same way (1 / 4095 at 0x82085B20, 100 at 0x820020C4) and uploads c0-c13
//   with the campaign's values, but for c2 = T itself (the campaign's is T x material +0x1C) and c3 = c2 x pi / 2;
//   its vertex shader 0x82005B08 (46 instructions; literals c253 = (0.5, 0, 1, 2 pi), c254 = (-0.5, 0.25, 1.5, -pi),
//   c255 = (1 / 2 pi, 2 / pi, 0x3EFFFFFC, 0x3FFFFFFC) at container +0x264) is, product by product and sum by sum,
//   the campaign shader's branch for Vertical (c14.x) = 0, with no test of c14 (it is not uploaded); its sges for the
//   place's w reads |across / 2 + up| where the campaign's reads |flop|: both give 1 for every number, and a corner
//   that is not a number is refused either way;
//   its pixel shader is the campaign's (the texture x o1).
// So one code draws both; this class holds the two differences.
class FlagProgram {
 public:
#if defined(COD3_MP)
  static constexpr bool kTimeTimesMaterialSpeed = false;  // 0x820EA470: c2 = T
  static constexpr bool kAlwaysVertical = true;           // 0x82005B08: no c14, the Vertical branch always
#else
  static constexpr bool kTimeTimesMaterialSpeed = true;   // 0x820D8380: c2 = T x material +0x1C (fmuls)
  static constexpr bool kAlwaysVertical = false;          // 0x82005AC8: setp_eq r0._, c14.x picks the branch
#endif
};
constexpr uint32_t kFlagSpeed = 0x1C;                                    // material +0x1C: c2 = T x it
constexpr float kFlagThickness = 5.0f;                                   // 0x8200206C: 0x820D8080's f1
constexpr float kFlagPhaseStep = std::bit_cast<float>(0x39800801u);      // 0x8207CE38: 1 / 4095
constexpr float kFlagPhaseScale = 100.0f;                                // 0x82002068
constexpr float kFlagHalfPi = std::bit_cast<float>(0x3FC90FDBu);        // 0x8207C948
constexpr float kFlopAdjust[2] = {std::bit_cast<float>(0xC000ADFDu), std::bit_cast<float>(0x3F00ADFDu)};  // c0.xy
constexpr float kShadeScale[3] = {1.0f, std::bit_cast<float>(0x3F19999Au), std::bit_cast<float>(0x3E99999Au)};  // c1
constexpr float kRipple = std::bit_cast<float>(0x3E4CCCCDu);             // c4.x
constexpr float kFlopScale = std::bit_cast<float>(0x3EB33333u);          // c5.x
constexpr float kSpeedTop = std::bit_cast<float>(0x40C90FDBu);           // c6.x
constexpr float kSpeedBottom = std::bit_cast<float>(0x41490FDBu);        // c7.x
// The shader's literals (container 0x82005AC8 +0x270): c252, c253, c254, c255
constexpr float kL252[2] = {0.5f, std::bit_cast<float>(0x40C90FDBu)};
constexpr float kL253[4] = {0.0f, std::bit_cast<float>(0xC0490FDBu), 1.5f, 1.0f};
constexpr float kL254[4] = {0.25f, -0.5f, std::bit_cast<float>(0x3E22F983u), std::bit_cast<float>(0x3F22F983u)};
constexpr float kL255[4] = {std::bit_cast<float>(0x3EFFFFFCu), std::bit_cast<float>(0x3FFFFFFCu),
                            std::bit_cast<float>(0xC1623D71u), std::bit_cast<float>(0x3F34FDF4u)};

struct FlagConstants {
  float frame[4][3] = {};   // 0x820D8080's four vectors' x, y, z: F0 across, F1 up, F2 out (x 5), F3 the origin
  float to_flag[3][4] = {}; // c12, c13, c14
  float time = 0.0f;        // c2.x
  float flop_time = 0.0f;   // c3.x
};

// 0x820D8080: the flag's frame from its mesh's sphere S (surface +0x00 by lvx; its radius r = surface +0x0C by lfs):
// a ray from (0, 0, 0) along (0, 0, 1) (0x820014D4's 0.0, 0x820014D0's 1.0) meets the sphere at its near side, the
// flag's foot on the pole; F0 = 2 (S - foot - way h) (across to the far edge), F1 = way x 2h (up the pole), F2 =
// cross(F1, F0) normalized x 5, F3 = the foot, h = sqrt(r^2 - |way x (S - start)|^2). Each step as the recompiled
// program makes it: vector steps in single precision with denormals flushed (VMul, VAdd, VSub), vmsum3fp128 as the
// console adds it, scalar steps (fmsubs, fsqrts, fsubs, fmuls, fdivs) in double, rounded once to single.
bool FlagFrameOf(uint8_t* base, uint32_t surface, float f[4][3]) {
  float s[4];
  if (!Pointer(surface) || !ReadVector(base, surface, s) || !FieldEnd::IsReadable(surface + 15)) return false;
  const float radius = g::ReadF32(base, surface + 12);
  constexpr float start[3] = {0.0f, 0.0f, 0.0f}, way[3] = {0.0f, 0.0f, 1.0f};
  const auto dot3 = &cod3::ConsoleVector::Dot3;
  float d[3], cross[3], turned[3];
  for (int k = 0; k < 3; ++k) d[k] = VSub(s[k], start[k]);  // vsubfp v13, v11, v12
  const float along = dot3(d, way);                          // vmsum3fp128 v13, v13, v0
  for (int k = 0; k < 3; ++k)  // vmulfp v10 = way.yzx x d; vmulfp v13 = way x d.yzx; vsubfp; vpermwi 99
    cross[k] = VSub(VMul(way[k], d[(k + 1) % 3]), VMul(way[(k + 1) % 3], d[k]));
  for (int k = 0; k < 3; ++k) turned[k] = cross[(k + 1) % 3];
  const float off = dot3(turned, turned);  // vmsum3fp128 v13, v13, v13
  float h = cod3::ConsoleSingle::MultiplySubtract(radius, radius, off);  // fmsubs f0, f0, f0, f11
  h = static_cast<float>(std::sqrt(double{h}));                                         // fsqrts f0, f0
  const float t = static_cast<float>(double{along} - double{h});                        // fsubs f12, f12, f0
  const float two_h = static_cast<float>(double{h} * 2.0);                              // fmuls f0, f0, (2.0)
  float foot[3];
  for (int k = 0; k < 3; ++k) {
    foot[k] = VAdd(start[k], VMul(way[k], t));                        // vmulfp v13, v0, t; vaddfp v12, v12, v13
    f[1][k] = VMul(way[k], two_h);                                    // vmulfp v0, v0, 2h
    f[0][k] = VMul(VSub(VSub(s[k], foot[k]), VMul(way[k], h)), 2.0f);  // vsubfp v13; vsubfp v13, v9; vmulfp x 2
    f[3][k] = foot[k];
  }
  float n[3], m[3];
  for (int k = 0; k < 3; ++k)  // vmulfp v11 = F1.yzx x F0; vmulfp v10 = F1 x F0.yzx; vsubfp v11, v10, v11; vpermwi 99
    n[k] = VSub(VMul(f[1][k], f[0][(k + 1) % 3]), VMul(f[1][(k + 1) % 3], f[0][k]));
  for (int k = 0; k < 3; ++k) m[k] = n[(k + 1) % 3];
  const float length = static_cast<float>(std::sqrt(double{dot3(m, m)}));  // vmsum3fp128; fsqrts f12, f0
  const float inverse = static_cast<float>(1.0 / double{length});           // fdivs f0, f13 (1.0), f12
  for (int k = 0; k < 3; ++k) f[2][k] = VMul(VMul(m[k], inverse), kFlagThickness);
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 3; ++k)
      if (!std::isfinite(f[r][k])) return false;
  return true;
}

// The Render's c2, c3 and c12-c14 for the draw (c0, c1, c4-c7 are the constants above; c8-c11: see the note). False
// with why when its data can't be read or isn't numbers (the node is then left out).
bool FlagConstantsOf(uint8_t* base, uint32_t scene, uint32_t object, uint32_t material, uint32_t surface,
                     FlagConstants& k, std::string& why) {
  k = FlagConstants{};
  if (!FlagFrameOf(base, surface, k.frame)) {
    why = "its mesh's sphere can't be read or gives no frame";
    return false;
  }
  const bool speed_readable = !FlagProgram::kTimeTimesMaterialSpeed || FieldEnd::IsReadable(material + kFlagSpeed + 3);
  if (!Pointer(material) || !speed_readable || !Pointer(scene) || !GrassReadable(scene + 0x420)) {
    why = "its material or scene can't be read";
    return false;
  }
  // T: the world time (the draw's own scene's), plus the object's phase when its parameter is set
  float time = SceneWindTime(base, scene);
  // the parameter's word when the mask's bit for [kFlagPhaseId] is set (ld, sld, and), & 0xFFF (rldicr's mask); a
  // word of 0 adds 0 x 100 (fmadds: the time as it is), so only a set phase is worked
  if (const uint32_t phase = Param(base, object, kFlagPhaseId, true) & 0xFFFu) {
    const float whole = static_cast<float>(phase);                                             // fcfid, frsp
    const float part = static_cast<float>(double{whole} * double{kFlagPhaseStep});             // fmuls
    time = cod3::ConsoleSingle::MultiplyAdd(part, kFlagPhaseScale, time);  // fmadds
  }
  k.time = FlagProgram::kTimeTimesMaterialSpeed
               ? static_cast<float>(double{g::ReadF32(base, material + kFlagSpeed)} * double{time})  // fmuls f13, f12, f13
               : time;                                                                             // cod3mp: T itself
  k.flop_time = static_cast<float>(double{k.time} * double{kFlagHalfPi});                      // fmuls f12, f13, f12
  // c12-c14: the cross products (vmulfp, vmulfp, vsubfp), the determinant F0.x c12.x + F1.x c13.x + F2.x c14.x
  // (vmsum4fp128; its fourth product is 0), its reciprocal (fdivs 1.0), each row x it, w = -(F3 . the row) (vmulfp,
  // vmaddfp twice, vxor with the sign mask)
  const auto& f = k.frame;
  const int pairs[3][2] = {{1, 2}, {2, 0}, {0, 1}};
  float rows[3][3];
  for (int r = 0; r < 3; ++r) {
    const float* a = f[pairs[r][0]];
    const float* b = f[pairs[r][1]];
    for (int c = 0; c < 3; ++c)
      rows[r][c] = VSub(VMul(a[(c + 1) % 3], b[(c + 2) % 3]), VMul(b[(c + 1) % 3], a[(c + 2) % 3]));
  }
  const float frame_x[4] = {f[0][0], f[1][0], f[2][0], 0.0f}, rows_x[4] = {rows[0][0], rows[1][0], rows[2][0], 0.0f};
  const float det = cod3::ConsoleVector::Dot4(frame_x, rows_x);
  const float inverse = static_cast<float>(1.0 / double{det});
  for (int r = 0; r < 3; ++r) {
    float* row = k.to_flag[r];
    for (int c = 0; c < 3; ++c) row[c] = VMul(rows[r][c], inverse);
    row[3] = -VMadd(f[3][2], row[2], VMadd(f[3][1], row[1], VMul(f[3][0], row[0])));
    for (int c = 0; c < 4; ++c) {
      if (!std::isfinite(row[c])) {
        why = "its frame has no inverse";
        return false;
      }
    }
  }
  if (!std::isfinite(k.time) || !std::isfinite(k.flop_time)) {
    why = "its time isn't a number";
    return false;
  }
  return true;
}

inline float XenosFrc(float x) { return x - std::floor(x); }
// Xenos' sin on the angle the shader has already brought into [-pi, pi): the host's sinf (the console's last bits
// aren't documented: a last-bits limit, as rsqc's)
inline float XenosSin(float x) { return std::sin(x); }
inline float XenosMad(float a, float b, float c) { return XenosMul(a, b) + c; }

// This frame's corners for cdFlag: its vertex shader 0x82005AC8 per corner, instruction by instruction (each mad a
// product then a sum; frc x - floor(x); register pairs read before they write), its oPos's place put back into the
// mesh's space through the frame (local = F0 y + F1 x + F2 z + F3 w of the bent place), o0 = TEXCOORD0 as it is and
// o1 = (shade, shade, shade, 1) halved for ngl_vk.h color_twice (the pixel shader 0x82005FF8: t x o1, which is
// (t x (o1 / 2)) x 2 exactly). The corners line up with the cached mesh's: primtypes only builds an old class's index
// list (its Of gives no tessellation for an old class), so FillMeshCorners' corners are the mesh's. 0 and why when
// not drawable.
uint32_t FlagCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                     const FlagConstants& k, std::string& why) {
  if (shape.tessellated) {
    why = "a tessellated shape (its corners are made, not the game's)";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  const bool vertical = FlagProgram::kAlwaysVertical || k.to_flag[2][0] == 0.0f;  // setp_eq r0._, c14.x
  const auto dp4 = [](const float c[4], float x, float y, float z) {  // dp4 r, c.zxyw, r2.zxyw (w 1)
    float sum = XenosMul(c[2], z) + XenosMul(c[0], x);
    sum = sum + XenosMul(c[1], y);
    return sum + XenosMul(c[3], 1.0f);
  };
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    const float r1x = dp4(k.to_flag[1], c[0], c[1], c[2]);                 // 8: c13
    const float r1y = dp4(k.to_flag[0], c[0], c[1], c[2]);                 // 9: c12
    const float r0w = XenosMad(r1y, kShadeScale[1], kShadeScale[2]);       // 10
    float r0y = XenosMad(r1x, kL252[0], r1y);                              // 11
    float r0z = r1y + -k.time;                                             // 12
    float r0x = XenosMul(r1x, kFlopAdjust[1]) + XenosMul(r1y, kFlopAdjust[0]);  // 13 dp2add r1.xy, c0.yx, c3.x
    r0x = r0x + k.flop_time;
    r0y = r0y + -k.time;                                                   // 14
    float r1z = r1y + kL254[0], r1w = r1x + kL254[1];                      // 15 add r1.zw, r1.yyyx, c254.xxxy
    float r2y = XenosMul(kSpeedTop, r0z);                                  //    + mulsc r2.y, c6.x, r0.z
    r0z = XenosMad(-r1w, r1w, r1z);                                        // 16
    r1z = XenosMad(r0x, kL254[2], kL252[0]);                               // 17
    r1w = XenosMad(r0x, kL254[3], kL252[0]);
    {
      const float z = XenosFrc(r1w), w = XenosFrc(r1z);                    // 18 frc r1.zw, r1.wwwz
      r1z = z;
      r1w = w;
    }
    float r2x = XenosMul(kSpeedBottom, r0y);                               //    + mulsc r2.x, c7.x, r0.y
    float r2[4] = {XenosMad(r2x, kL254[2], kL252[0]), XenosMad(r2x, kL254[3], kL252[0]),  // 19 r2.xxyy, c254.zwzw
                   XenosMad(r2y, kL254[2], kL252[0]), XenosMad(r2y, kL254[3], kL252[0])};
    r0x = XenosMad(r1z, kL252[1], kL253[1]);                               // 20
    r0y = XenosMad(r1w, kL252[1], kL253[1]);
    const float r4z = XenosSin(r0x);                                       // 21
    const float r5[4] = {XenosFrc(r2[1]), XenosFrc(r2[0]), XenosFrc(r2[3]), XenosFrc(r2[2])};  // 22 frc r5, r2.yxwz
    r2[0] = XenosSin(r0y);                                                 //    + sin r2.x, r0.y
    const float a5[4] = {XenosMad(r5[2], kL252[1], kL253[1]), XenosMad(r5[3], kL252[1], kL253[1]),  // 23 r5.zwxy
                         XenosMad(r5[0], kL252[1], kL253[1]), XenosMad(r5[1], kL252[1], kL253[1])};
    const float r4x = XenosSin(a5[2]);                                     // 24
    const float r4y = XenosSin(a5[0]);                                     // 25
    r2[1] = XenosSin(a5[3]);                                               // 26
    r2[2] = XenosSin(a5[1]);                                               // 27
    r2[0] = XenosMad(r4z, kRipple, r2[0]);                                 // 28 r4.zxy x c4.x + r2.xyz
    r2[1] = XenosMad(r4x, kRipple, r2[1]);
    r2[2] = XenosMad(r4y, kRipple, r2[2]);
    r0y = r2[2] - r2[1];                                                   // 29 subs r0.y, r2.zy
    r0x = XenosMad(r2[0], kFlopScale, kFlopScale);                         // 30
    r0y = XenosMad(r0y, r1x, r2[1]);                                       // 31
    {
      const float z = XenosMul(r0y, r0z), y = kL253[3] - r0x;              // 32 mul r0.z + subsc r0.y, c253.w, r0.x
      r0z = z;
      r0y = y;
    }
    r1z = XenosMul(r0z, r0y);                                              // 33
    r0y = XenosMad(-r1z, kShadeScale[0], kL253[2]);                        // 34
    const float shade = XenosSat(XenosMul(r0y, r0w));                      // 35 mul_sat
    float t[3];
    if (vertical) {                                                        // 36-42, (p0)
      const float a = XenosMad(r1y, kL255[0], kL252[0]), b = XenosMad(r1y, kL255[1], kL252[0]);  // 36
      const float fz = XenosFrc(b), fw = XenosFrc(a);                      // 37 frc r0.zw, r0.wwwz
      const float wz = XenosMad(fz, kL252[1], kL253[1]), ww = XenosMad(fw, kL252[1], kL253[1]);  // 38
      t[1] = r1x + -r1y;                                                   // 39 add r2.y, r1.x, -r1.y
      const float s1 = XenosSin(wz);                                       //    + sin r0.w, r2.z
      t[0] = -std::fabs(r0x) > kL253[0] ? 1.0f : 0.0f;                     // 40 sgt r2.x, -|r0.x|, c253.x
      const float s2 = XenosSin(ww);                                       //    + sin r0.z, r2.w
      const float m = XenosMad(s1, kRipple, s2);                           // 41
      t[2] = m + m;                                                        // 42 adds r2.z, r0.zz
    } else {                                                               // 43, (!p0)
      t[0] = XenosMul(r1y, kL255[3]);
      t[2] = XenosMul(r1y, kL255[2]);
      t[1] = XenosMax(r1x, r1x);
    }
    t[0] = -r1y + t[0];                                                    // 44 add r2.xyz, -r1.yxz, r2.xyz
    t[1] = -r1x + t[1];
    t[2] = -r1z + t[2];
    const float w = std::fabs(r0x) >= 0.0f ? 1.0f : 0.0f;                  //    + sges r2.w, |r0.x|
    const float x = XenosMad(t[1], r0x, r1x);                              // 45 r2.yxz x r0.x + r1.xyz
    const float y = XenosMad(t[0], r0x, r1y);
    const float z = XenosMad(t[2], r0x, r1z);
    // 46-49: oPos = FlagToScreen (c8.zxyw ...) . (z, y, x, w): the frame's F2 z + F0 y + F1 x + F3 w, then the
    // object's LocalToScreen, which ngl_vk applies (d.world and the view's camera)
    for (int a = 0; a < 3; ++a) {
      c[a] = k.frame[2][a] * z + k.frame[0][a] * y + k.frame[1][a] * x + k.frame[3][a] * w;
      if (!std::isfinite(c[a])) {
        why = "a corner whose place isn't a number";
        return 0;
      }
    }
    if (!std::isfinite(shade)) {
      why = "a corner whose shade isn't a number";
      return 0;
    }
    c[5] = shade * 0.5f;  // 51 max o1.xyz1, r0.yyyy: halved for color_twice
    c[6] = shade * 0.5f;
    c[8] = shade * 0.5f;
    c[9] = 0.5f;
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}
}  // namespace oldclasses

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
