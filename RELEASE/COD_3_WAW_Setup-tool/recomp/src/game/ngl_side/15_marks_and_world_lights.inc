// ngl_side/15_marks_and_world_lights.inc: part 15 of 33 of ngl_side.cpp, 1090 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [rexglue-native thread2 helper oldclasses] 2026-12-08 (helpers/oldclasses/OLDCLASSES.md): what cdSimpleUVAnim's and cdPropeller's
// Renders read beyond cdSimple's, and their vertex shaders' texture coordinates, each from the game's own code.
// Reads guest memory only; nothing is timed or counted here.
namespace oldclasses {
// The instance's parameter block (the object's +0x84, what nglListAddMesh 0x8214D140 was handed): a 64-bit mask, then
// one word a parameter at (id + 2) x 4; the ids are globals the classes' inits number (the Renders read them there).
#if defined(COD3_MP)
constexpr uint32_t kUvOffsetId = 0x82A86B80, kUvClampId = 0x82A86B84;  // cod3mp 0x820E9958's 27520 / 27524(0x82A80000)
constexpr uint32_t kSceneTime = 0x82A869E0;  // the world scene time (cod3mp 0x820E1A70's sum; CLOCKALIGN pair 3)
#else
constexpr uint32_t kUvOffsetId = 0x82909EF0, kUvClampId = 0x82909EF4;  // 0x820D7868: -24848 / -24844(0x82910000)
constexpr uint32_t kSceneTime = 0x82909D50;  // the world scene time (0x820CF548's sum of Com_Frame's seconds)
#endif
constexpr uint32_t kObjectParams = 0x84;
constexpr uint32_t kUvOffsetRow = 0x30;      // the offset parameter is a 4x4 block; the Render loads its row 3 into c16
constexpr uint32_t kPropellerSpeed = 0x18;   // cdPropeller's material: turns a second
constexpr float kTwoPi = 6.2831855f;         // the Render's 0x8207C800 (cod3mp 0x820854CC), 0x40C90FDB
// The literal constants 0x82156D18 (cod3mp 0x8216EC10) writes into c241-c244 before each of these draws, and the
// propeller shader's own c255.x (0, its definition table's value), as their bits
constexpr float kHalf = 0.5f;                                   // c241.y, c242.y
constexpr float kPi = std::bit_cast<float>(0x40490FDBu);        // c242.x
constexpr float kInvTwoPi = std::bit_cast<float>(0x3E22F983u);  // c242.w
constexpr float kCos[4] = {1.0f, -0.5f, std::bit_cast<float>(0x3D2AAAABu), std::bit_cast<float>(0xBAB60B61u)};  // c243
constexpr float kSin[4] = {1.0f, std::bit_cast<float>(0xBE2AAAABu), std::bit_cast<float>(0x3C088889u),
                           std::bit_cast<float>(0xB9500D01u)};  // c244

// The parameter's word, as the Render reads it; with `masked`, 0 unless the mask's bit for the id is set (the
// offset is read that way, the address mode's word without the mask test: 0x820D7868 / 0x820E9958 as they are).
uint32_t Param(uint8_t* base, uint32_t object, uint32_t id_at, bool masked) {
  if (!Pointer(object) || !Readable(object + kObjectParams)) return 0;
  const uint32_t block = g::ReadU32(base, object + kObjectParams);
  const uint32_t id = g::ReadU32(base, id_at);
  if (!Pointer(block) || id > 0x3FFFFFFu) return 0;
  const uint32_t word_at = block + (id + 2u) * 4u;
  if (!Readable(block + 4) || !Readable(word_at)) return 0;
  if (masked) {
    const uint64_t mask = uint64_t{g::ReadU32(base, block)} << 32 | g::ReadU32(base, block + 4);
    if (id >= 64 || ((mask >> id) & 1u) == 0) return 0;  // sld by 64 or more gives 0
  }
  return g::ReadU32(base, word_at);
}
// cdSimpleUVAnim's c16.xy: the offset parameter's row 3 (lvx at +0x30, the address's low four bits dropped), or the
// Render's default, 0x82001F10 (cod3mp 0x82001F70), four zeros. Set by 0x8241CAD0 for the treads (the tank's tread
// distance x 0.0045) and the gears (x -0.00026666667 or 0.001), every frame the tank is drawn.
void UvOffset(uint8_t* base, uint32_t object, float out[2]) {
  out[0] = out[1] = 0.0f;
  const uint32_t slot = Param(base, object, kUvOffsetId, true);
  if (!slot) return;
  const uint32_t row = (slot + kUvOffsetRow) & ~0xFu;
  if (!Readable(row + 4)) return;
  out[0] = g::ReadF32(base, row);
  out[1] = g::ReadF32(base, row + 4);
}
// cdSimpleUVAnim's sampler 0 address (0x820D0E98(0, x): the fetch constant's clamp x and y): 2 (clamp to the edge)
// when the address parameter's word isn't 0, else 0 (wrap). 0x8241CAD0 sets that word to 0 for the treads.
bool UvClamped(uint8_t* base, uint32_t object) { return Param(base, object, kUvClampId, false) != 0; }

// cdPropeller's c12.x: material +0x18 x the world scene time x 2 pi, two single-precision products in that order
// (0x820DC600: fmuls f13 = speed x time, fmuls f0 = f13 x 2 pi). The time is the global the Render reads, at take
// time: the same value as the world scene's +0x41C (SceneWindTime), so every view shares it, as the game's.
// [thread2 staleblock] 2026-12-07: with cod3_staleblock_propeller_scene, the draw's own scene's time (+0x41C, the value
// the global had when this list's RE_BeginFrame wrote it) instead of the global at take time, which a take on the
// worker can read after the next frame's add. (SceneWindTime: declared before staleblock, defined below.)
float PropellerAngle(uint8_t* base, uint32_t material, uint32_t scene) {
  if (!Pointer(material) || !Readable(material + kPropellerSpeed) || !Readable(kSceneTime)) return 0.0f;
  const bool own = REXCVAR_GET(cod3_staleblock_propeller_scene) && Pointer(scene) && GrassReadable(scene + 0x420);
  const float time = own ? SceneWindTime(base, scene) : g::ReadF32(base, kSceneTime);
  const float turns = g::ReadF32(base, material + kPropellerSpeed) * time;
  return turns * kTwoPi;
}
// The propeller vertex shader's texture coordinates (0x82007EA8's microcode, instructions 15-45, in its order):
// th = frac(a x 1/(2 pi) + 0.5) x 2 pi - pi (a wrapped into [-pi, pi)); C and S the cosine and sine polynomials of
// c243 / c244 on (1, th^2, th^4, th^6) and th x (1, th^2, th^4, th^6); u' = S du - C dv + 0.5, v' = C du + S dv + 0.5
// with du, dv = u - 0.5, v - 0.5: the texture turned about its center. Each mad is a product then a sum (one
// statement each, so the host does not fuse them; whether the GPU fuses its mad is not known: the last bit only).
struct Turn {
  float c = 1.0f, s = 0.0f;
};
Turn PropellerTurn(float angle) {
  const float phase = angle * kInvTwoPi + kHalf;
  const float f = phase - std::floor(phase);
  const float scaled = f * kTwoPi;
  const float th = scaled - kPi;
  const float x2 = th * th;
  const float x4 = x2 * x2;
  const float x6 = x2 * x4;
  const float t1 = th, t3 = th * x2, t5 = th * x4, t7 = th * x6;  // instruction 38: r0 = th x (1, x2, x4, x6)
  Turn t;
  float c = 1.0f * kCos[0];  // dp4 (1, x2, x4, x6) . c243: x by x in order
  c += x2 * kCos[1];
  c += x4 * kCos[2];
  c += x6 * kCos[3];
  float s = t1 * kSin[0];  // dp4 th (1, x2, x4, x6) . c244
  s += t3 * kSin[1];
  s += t5 * kSin[2];
  s += t7 * kSin[3];
  t.c = c;
  t.s = s;
  return t;
}
inline void TurnUv(const Turn& t, float& u, float& v) {
  const float du = u - kHalf, dv = v - kHalf;
  float nu = t.s * du;  // dp3 (du, dv, 0) . (S, -C, 0)
  nu += -t.c * dv;
  float nv = t.c * du;  // dp3 (du, dv, 0) . (C, S, 0)
  nv += t.s * dv;
  u = nu + kHalf;
  v = nv + kHalf;
}

// This frame's corners for a draw whose texture coordinates the class's vertex shader moves: MeshFor's own corners
// (FillMeshCorners, then primtypes::Build when the mesh was built through it), so they match the cached mesh's corner
// for corner, with the base texture's u, v moved. The corners go through the frame's room (caps::FrameCorners) and
// are drawn with the mesh's own triangles. One reused vector a thread, no allocation once grown. 0 and why when not.
template <typename Move>
uint32_t MovedUvCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                        Move move, std::string& why) {
  thread_local std::vector<float> corners;
  thread_local std::vector<uint16_t> list;
  const bool normals = REXCVAR_GET(cod3_debug_ngl_side_normals);
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, normals, corners, n1_without, why)) return 0;
  if (shape.honor) {  // MeshFor's pt1 path: the same build, so the same corners in the same order
    list.clear();
    if (!primtypes::Build(base, geo, shape, corners, normals, list, why)) return 0;
  }
  const uint32_t count = static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS);
  for (uint32_t i = 0; i < count; ++i) {
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    move(c[3], c[4]);
  }
  const uint32_t first = caps::FrameCorners(corners.data(), count);
  if (!first) why = "the frame's corner room is full";
  return first;
}
}  // namespace oldclasses

// [rexglue-native thread2 helper impactmark] 2026-12-07: the impact marks' surface (cod3_native_impact_marks).
// 0x82423368 builds it anew every frame in the frame's scratch buffers (0x8214D270: primitive 6, a strip; its start at
// +0x44 in bytes, as nglDrawMeshSection 0x8213C9F8 divides it by the stride), so it is neither cached (MeshFor keys
// its meshes by the buffers' addresses, which the next frame reuses for other things) nor read through the strip:
// each mark is four corners in a row, (P - R - U, u0, 0), (P - R + U, u0, 1), (P + R - U, u1, 0), (P + R + U, u1, 1)
// (P the mark's +0x00, R its +0x10, U its +0x20, u0 / u1 its +0x30 / +0x34), with a D3DCOLOR of its color +0x38..+0x40
// x 255 and its alpha +0x44 times its fade +0x48; the strip joins marks with two repeated indices (0x82423368), so
// two triangles a mark, (0 1 2) and (2 1 3), are the strip's own. Those corners go through the frame's corner room
// and one fixed mesh of two triangles a mark (g_impact_mesh) gives the triangles: index_count 6 a mark. The world
// matrix is the node's object's, as the game's (0x8214D140 copies the identity the submit hands it). Returns the
// mesh (0 and why when not drawable). Reads guest memory only.
//
// The light: the marks' vertex shader (7C1946144F8BCC18; IMPACTMARK.md section 5) gives each corner
//   rgb = saturate(color.rgb + sum over 4 lights of att_i x light_i.rgb), a = saturate(color.a),
//   att_i = min(max(c25_i - d_i x c26_i, 0), 1), d_i = the corner's distance to c17+i (d^2 x rsqc(d^2), its form),
// and its pixel shader (721A4B5D85B3DA91) multiplies the texture by that once (then the fog). The Render 0x820D6928
// fills c17-c26 from the first four nodes of the active list 0x82150F18 makes for the node's object, each through
// 0x82150210 (by the node's kind +0x28, data +0x2C: 0, 5, 6, 7 the data itself; 1 the mesh center less the data's
// way x 1e12, near = far = 1e24; 3, 4 data +0x30, near +0x08, far +0x0C, color +0x50; 2, 8 and above none), the place
// through the object's inverse (0x820D7070), c26 = 1 / (far - near), c25 = c26 x far; a slot without a light gets color
// 0, c25 0, c26 1. The same sum is made here per corner, in the shader's own float order and rules (Xenos mul: 0 x
// anything is 0; max / min pick by >= / <, so a NaN gives the constant), and goes to ngl_vk as floats (float_color:
// red, green, blue in the corner's lightmap u, v and normal x; the D3DCOLOR keeps the alpha), as the shader's output
// goes to its pixel shader, unrounded; mesh.frag then multiplies the texture by it once (light_once) and fogs it.
struct ImpactLight {
  float place[3] = {0.0f, 0.0f, 0.0f};  // c17+i: in the object's space
  float color[3] = {0.0f, 0.0f, 0.0f};  // c21..c23's lane i
  float c25 = 0.0f, c26 = 1.0f;         // the Render's f31 (0x820014D4, 0.0) and f30 (0x820014D0, 1.0): an empty slot
};
constexpr int kImpactLights = 4;                       // the Render's cmpwi r26, 4
constexpr float kImpactDirectionReach = 999999995904.0f;  // 0x8201CD64 (1e12): a kind 1's place, that far back
constexpr float kImpactDirectionRange = 1.0000000138484279e24f;  // 0x8201CD60 (1e24): its near and far
inline float XenosMul(float a, float b) { return a == 0.0f || b == 0.0f ? 0.0f : a * b; }
inline float XenosMax(float a, float b) { return a >= b ? a : b; }
inline float XenosMin(float a, float b) { return a < b ? a : b; }

// The four slots for the node's object in its scene, as the Render fills them. Returns the lights found (0: the
// corners' color as it is, which is also the shader's result with four empty slots).
int ImpactLightsOf(uint8_t* base, uint32_t scene, uint32_t object, ImpactLight (&lights)[kImpactLights]) {
  for (ImpactLight& l : lights) l = ImpactLight{};
  const uint32_t model = g::ReadU32(base, object + 0x80);
  if (!FieldEnd::IsReadable(object + 0x3F) || !Pointer(model) || !FieldEnd::IsReadable(model + 0x2F)) return 0;
  uint32_t nodes[kImpactLights] = {};
  const uint32_t count = takelight::ActiveLightNodes(base, scene, object, model + 0x20, nodes, kImpactLights);
  if (count == 0) return 0;
  float m[16];  // the object's rows (row 3 the move): place' = x row0 + y row1 + z row2 + row3
  for (int k = 0; k < 16; ++k) m[k] = g::ReadF32(base, object + 4 * static_cast<uint32_t>(k));
  // 0x820D7070's inverse of that affine matrix (the submit hands the identity, whose inverse is exact either way)
  const double a00 = m[0], a01 = m[1], a02 = m[2], a10 = m[4], a11 = m[5], a12 = m[6], a20 = m[8], a21 = m[9],
               a22 = m[10];
  const double det = a00 * (a11 * a22 - a12 * a21) - a01 * (a10 * a22 - a12 * a20) + a02 * (a10 * a21 - a11 * a20);
  if (!(std::fabs(det) > 0.0) || !std::isfinite(det)) return 0;
  const double r[9] = {(a11 * a22 - a12 * a21) / det, (a02 * a21 - a01 * a22) / det, (a01 * a12 - a02 * a11) / det,
                       (a12 * a20 - a10 * a22) / det, (a00 * a22 - a02 * a20) / det, (a02 * a10 - a00 * a12) / det,
                       (a10 * a21 - a11 * a20) / det, (a01 * a20 - a00 * a21) / det, (a00 * a11 - a01 * a10) / det};
  float inv[16] = {};
  for (int row = 0; row < 3; ++row) {
    for (int c = 0; c < 3; ++c) inv[4 * row + c] = static_cast<float>(r[3 * row + c]);
  }
  for (int c = 0; c < 3; ++c) {
    inv[12 + c] = static_cast<float>(-(m[12] * r[c] + m[13] * r[3 + c] + m[14] * r[6 + c]));
  }
  // the mesh center (0x820D2CF8: the model's +0x20, four lanes) through the rows, x then y then z then w
  float center_in[4];
  for (int k = 0; k < 4; ++k) center_in[k] = g::ReadF32(base, model + 0x20 + 4 * static_cast<uint32_t>(k));
  float center[3];
  for (int c = 0; c < 3; ++c) {
    center[c] = center_in[0] * m[c];
    center[c] = center_in[1] * m[4 + c] + center[c];
    center[c] = center_in[2] * m[8 + c] + center[c];
    center[c] = center_in[3] * m[12 + c] + center[c];
  }
  int found = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t node = nodes[i];
    if (!SetLightMemory::IsReadable(node + 0x28, 8)) continue;  // its kind and its data pointer
    const uint32_t kind = g::ReadU32(base, node + 0x28);
    const uint32_t data = g::ReadU32(base, node + 0x2C);
    if (!Pointer(data)) continue;  // kinds 0, 5, 6, 7 return it (0: an empty slot); 1, 3, 4 would read through it
    float place[3];
    float near_end = 0.0f, far_end = 0.0f;
    uint32_t color_at = 0;
    switch (kind) {
      case 0:
      case 5:
      case 6:
      case 7:
        if (!SetLightMemory::IsReadable(data, 0x28)) continue;
        for (int c = 0; c < 3; ++c) place[c] = g::ReadF32(base, data + 4 * static_cast<uint32_t>(c));
        color_at = data + 0x10;
        near_end = g::ReadF32(base, data + 0x20);
        far_end = g::ReadF32(base, data + 0x24);
        break;
      case 1:  // vmulfp128 (way x 1e12), then vsubfp (center - that)
        if (!SetLightMemory::IsReadable(data, 0x1C)) continue;
        for (int c = 0; c < 3; ++c) {
          place[c] = center[c] - g::ReadF32(base, data + 4 * static_cast<uint32_t>(c)) * kImpactDirectionReach;
        }
        color_at = data + 0x10;
        near_end = far_end = kImpactDirectionRange;
        break;
      case 3:
      case 4:
        if (!SetLightMemory::IsReadable(data, 0x5C)) continue;
        for (int c = 0; c < 3; ++c) place[c] = g::ReadF32(base, data + 0x30 + 4 * static_cast<uint32_t>(c));
        color_at = data + 0x50;
        near_end = g::ReadF32(base, data + 0x08);
        far_end = g::ReadF32(base, data + 0x0C);
        break;
      default:  // 2, 8 and above: 0x82150210 returns 0, an empty slot
        continue;
    }
    ImpactLight& l = lights[i];
    for (int c = 0; c < 3; ++c) {  // the Render's vmaddcfp128 / vmaddfp128 order: x row0 + row3, + y row1, + z row2
      float v = cod3::ConsoleLane::MultiplyAdd(place[0], inv[c], inv[12 + c]);
      v = cod3::ConsoleLane::MultiplyAdd(place[1], inv[4 + c], v);
      l.place[c] = cod3::ConsoleLane::MultiplyAdd(place[2], inv[8 + c], v);
      l.color[c] = g::ReadF32(base, color_at + 4 * static_cast<uint32_t>(c));
    }
    l.c26 = 1.0f / (far_end - near_end);  // fsubs, fdivs (IEEE: near = far gives inf, as the game's)
    l.c25 = l.c26 * far_end;              // fmuls
    ++found;
  }
  return found;
}

// One corner through the shader's light sum: p its place (r4), color its D3DCOLOR 0xAARRGGBB (r6 = r, g, b, a); rgb
// gets the output's red, green and blue (o1.xyz; its alpha is the D3DCOLOR's, saturate of a byte / 255 as it is).
void LitImpactCorner(const ImpactLight (&lights)[kImpactLights], const float* p, uint32_t color, float* rgb) {
  float att[kImpactLights];
  for (int i = 0; i < kImpactLights; ++i) {
    const ImpactLight& l = lights[i];
    const float dx = l.place[0] - p[0], dy = l.place[1] - p[1], dz = l.place[2] - p[2];  // add r, -r4, c17+i
    const float d2 = dx * dx + dy * dy + dz * dz;                                         // dp3
    // rsqc: the clamped reciprocal square root (|x|; 0 gives the largest float, inf gives 0)
    const float rsq = d2 == 0.0f ? std::numeric_limits<float>::max() : std::isinf(d2) ? 0.0f : 1.0f / std::sqrt(d2);
    const float d = XenosMul(d2, rsq);
    att[i] = XenosMin(XenosMax(l.c25 - XenosMul(d, l.c26), 0.0f), 1.0f);  // mul, add -r0 c25, max c241.x, min c241.z
  }
  for (int ch = 0; ch < 3; ++ch) {
    const int shift = 16 - 8 * ch;  // r, g, b
    float sum = 0.0f;
    for (int i = 0; i < kImpactLights; ++i) sum = sum + XenosMul(att[i], lights[i].color[ch]);  // dp4 r0, c21+ch
    rgb[ch] = XenosMin(XenosMax(sum + static_cast<float>((color >> shift) & 0xFFu) / 255.0f, 0.0f), 1.0f);  // add_sat
  }
}

constexpr uint32_t kImpactMaxMarks = 256;  // a bucket holds 150 (0x82416D08: +0x04 = 0x96, 0x3840 bytes of 0x60 each)
constexpr uint16_t kImpactPattern[6] = {0, 1, 2, 2, 1, 3};
uint32_t g_impact_mesh = 0;  // made once; ForgetEverything forgets it with every mesh
uint32_t ImpactMarkMesh(uint8_t* base, uint32_t scene, uint32_t object, uint32_t surface, bool point_lights,
                        std::string& why, Geometry& geo, uint32_t& corners_out, uint32_t& index_count_out) {
  corners_out = index_count_out = 0;
  // Not ReadGeometry: it takes +0x44 for a count of corners and checks the buffers' ends with it, where this surface
  // has bytes. The vertex buffer's fetch constant as ReadGeometry reads it; the stride and the elements from the
  // format (+0x60, 0x8290A310).
  geo = Geometry{};
  const uint32_t buffer = g::ReadU32(base, surface + kSurfaceBuffers);
  if (!Direct3DBufferHeader::IsReadable(buffer)) {  // [clock-effects-audit] 2026-12-22: was Readable() (the class)
    why = "(impact marks) no vertex buffer";
    return 0;
  }
  const uint32_t f0 = g::ReadU32(base, buffer + kBufferFetch), f1 = g::ReadU32(base, buffer + kBufferFetch + 4);
  if ((f0 & 3) != 3) {
    why = "(impact marks) no vertex fetch constant";
    return 0;
  }
  geo.vertices = GuestAddress(f0 & ~3u);
  geo.endian = f1 & 3;
  geo.vertex_bytes = ((f1 >> 2) & 0xFFFFFF) * 4;
  geo.vertex_count = g::ReadU32(base, surface + kSurfaceBuffers + 8);
  ReadFormat(base, surface, geo);
  const uint32_t first_byte = g::ReadU32(base, surface + kSurfaceBuffers + 4);
  if (!Physical(geo.vertices)) {
    why = "(impact marks) a buffer outside physical memory";
    return 0;
  }
  if (geo.stride < 12 || geo.stride > 256 || (geo.stride & 3) || geo.position < 0 ||
      static_cast<uint32_t>(geo.position) + 12 > geo.stride || (geo.endian != 0 && geo.endian != 2)) {
    why = "(impact marks) a vertex format not read";
    return 0;
  }
  const uint32_t marks = geo.vertex_count / 4;
  if (marks == 0 || geo.vertex_count % 4 != 0 || marks > kImpactMaxMarks) {
    why = "(impact marks) corners not four a mark";
    return 0;
  }
  if (first_byte % geo.stride != 0 ||
      static_cast<uint64_t>(first_byte) + static_cast<uint64_t>(geo.vertex_count) * geo.stride > geo.vertex_bytes) {
    why = "(impact marks) corners past their buffer";
    return 0;
  }
  if (const RendererTurn turn; !g_impact_mesh) {
    std::vector<float> zero(static_cast<size_t>(4 * kImpactMaxMarks) * NGL_VK_CORNER_FLOATS, 0.0f);
    std::vector<uint16_t> indices(6 * kImpactMaxMarks);
    for (uint32_t q = 0; q < kImpactMaxMarks; ++q) {
      for (uint32_t k = 0; k < 6; ++k) indices[6 * q + k] = static_cast<uint16_t>(4 * q + kImpactPattern[k]);
    }
    g_impact_mesh = ngl_vk_mesh(zero.data(), 4 * kImpactMaxMarks, indices.data(), 6 * kImpactMaxMarks);
    if (!g_impact_mesh) {
      why = "(impact marks) ngl_vk has no room for their mesh";
      return 0;
    }
  }
  ImpactLight lights[kImpactLights];  // empty slots (color 0, c25 0, c26 1) unless filled
  if (point_lights) ImpactLightsOf(base, scene, object, lights);
  thread_local std::vector<float> corners;  // per frame; no allocation once grown (the render loop's rule)
  corners.assign(static_cast<size_t>(geo.vertex_count) * NGL_VK_CORNER_FLOATS, 0.0f);
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + first_byte + i * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    for (int k = 0; k < 3; ++k) {
      c[k] = VertexFloat(base, at + static_cast<uint32_t>(geo.position) + 4 * k, geo.endian);
      if (!std::isfinite(c[k]) || std::fabs(c[k]) > 1.0e6f) {
        why = "(impact marks) a corner not a place";
        return 0;
      }
    }
    VertexUv(base, at, geo, 0, &c[3], &c[4]);
    // the D3DCOLOR as the GPU reads it (SecondLayerWeight's way): 0xAARRGGBB in the eighth float's place
    uint32_t color = 0xFFFFFFFFu;
    if (geo.color >= 0 && static_cast<uint32_t>(geo.color) + 4 <= geo.stride) {
      color = GpuU32(base, at + static_cast<uint32_t>(geo.color));
      if (geo.endian == 0) color = __builtin_bswap32(color);
    }
    std::memcpy(&c[7], &color, 4);
    // the vertex shader's output color, as floats (float_color): its four point lights added (none found, or mode 2:
    // four empty slots, which add 0: the corner's own color)
    float rgb[3];
    LitImpactCorner(lights, c, color, rgb);
    c[5] = rgb[0];
    c[6] = rgb[1];
    c[8] = rgb[2];
  }
  corners_out = caps::FrameCorners(corners.data(), geo.vertex_count);  // as the skinned ones (C12)
  if (!corners_out) {
    why = "(impact marks) the frame's corner room used up";
    return 0;
  }
  index_count_out = 6 * marks;
  return g_impact_mesh;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 2 (helpers/oldclasses/OLDCLASSES.md): what cdSimplePrelit's,
// cdBackground's and cdWorld's dynamic-light draws read, as their Renders and shaders read it.
namespace oldclasses {
// A corner's D3DCOLOR as the GPU reads it (FMT_8_8_8_8, the impact marks' way): 0xAARRGGBB in the eighth float's place;
// white when the format has no color (the fetch then reads the default 1, 1, 1, 1).
inline uint32_t CornerColor(uint8_t* base, uint32_t at, const Geometry& geo) {
  if (geo.color < 0 || static_cast<uint32_t>(geo.color) + 4 > geo.stride) return 0xFFFFFFFFu;
  uint32_t word = GpuU32(base, at + static_cast<uint32_t>(geo.color));
  if (geo.endian == 0) word = __builtin_bswap32(word);
  return word;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12 (OLDCLASSES.md, Batch 12 item 2): whether this frame's corners
// (FillMeshCorners') are the cached mesh's, corner for corner. cod3_debug_ngl_side_prim_types is on by default, so
// every old class's node had shape.honor and every corner function below refused it ("a primitive type remade by
// primtypes"). For an old class primtypes::Of stops before reading a type or a tessellation (no technique: the triangle
// list, not tessellated), and primtypes::Build then makes only the index list from the same geo, never a corner: the
// corners are FillMeshCorners' own, in the same order (MovedUvCorners' reasoning). Only a tessellated shape makes
// corners of its own; that one stays refused.
inline bool CornersAreMeshCorners(const primtypes::Shape& shape, std::string& why) {
  if (!shape.tessellated) return true;
  why = "a tessellated shape (its corners are made by primtypes, not the game's)";
  return false;
}

// This frame's corners for cdSimplePrelit and cdBackground: MeshFor's own (FillMeshCorners), each with its own
// color, which their vertex shader (0x8200A990 / 0x82011B28, the same microcode: o1 = saturate(the color)) hands the
// pixel shader. A mesh built through primtypes (honored) is not taken: its made corners have no color of their own.
// One reused vector a thread; 0 and why when not drawable.
uint32_t ColoredCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                        std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    const uint32_t color = CornerColor(base, at, geo);
    std::memcpy(&corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS + 7], &color, 4);
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// cdWorld's dynamic lights (0x820E6070; cod3mp 0x820F80B0). The Render walks the object's active light list
// (0x82150F18, then the set's +0x20 chain: each view's own list) and takes a node's light when 0x82150210 returns a
// record whose byte +0x28 is 0, until it has four: c13+i = (the record's x, y, z, its +0x24), the place as the record
// holds it (no change of space) and the radius in w (vperm 0x82003A00 keeps x, y, z; the stfs then writes w).
// 0x82150210 returns the node's data itself for kinds 0, 5, 6 and 7, so the byte is the light's own. For kinds 1, 3
// and 4 it fills a buffer on the Render's stack and returns that, writing +0x00..+0x27 but never +0x28: the game then
// tests whatever an earlier call left on its stack. Kinds 2 and 8 and above return 0 and are passed over, as the game.
// oldclasses batch 3 (item 3): that byte traced. The buffer is cdWorld's r1 + 416 (frame 576) and +0x28 is r1 + 456,
// which is the caller's stack pointer - 120; WorldBlend's (0x820E4B80 [0x820F6BC0], frame 544) is r1 + 384, + 0x28 the
// same caller's sp - 120. Neither Render writes that word before its light loop: its own stores are r1 + 80..+ 415
// (0x820D2CC8/0x820D2CF8 write r1 + 400 / + 80, 16 bytes), the register save (0x8234F280 [0x8231E6E0], r22-r31) is at
// sp - 88..- 16, and every call it makes before the loop has its frame below r1 (0x82150F18 uses r1 - 16 only). Each
// Render writes it later: 0x820D6F98 [same code] puts the object's inverse rotation at r1 + 416 / + 384, so its
// element [2][2] (the third row's z, the object's matrix +0x28 over its scale) lands there, and the next cdWorld or
// WorldBlend drawn from the same list (the scene render 0x8214F770 calls each Render from one stack pointer, with no
// call in between) reads its top byte: 0x3F for an unrotated object (1.0), so the light is not taken; 0 only when
// that element was +0 or below 2^-125. What the word holds for the first such node of a list depends on every
// earlier Render at that depth, so the game draws kinds 1, 3 and 4 sometimes: it is neither dead nor fixed. Exact:
// the hooks on these two Renders (WorldLightGates::Keep, the end of this file) read the byte at the caller's sp - 120
// as the Render is entered, kept by list and surface; the native draw takes or passes over such a light by it, and
// builds its record as 0x82150210 does (kind 1: the object's middle, as the Render placed it, minus 1e12 x the
// light's direction, radius 1e24: 0x8201CD64 / 0x8201CD60 [0x8201E0B4 / 0x8201E0B0]; kinds 3 and 4: data +0x30
// and its +0x0C). A node whose byte wasn't kept (the game hasn't drawn it in that list) is left out, counted.
#if defined(COD3_MP)
constexpr uint32_t kDynamicLightTexture = 0x82A870A4;  // cod3mp 0x820F80B0's lookup of "dynamiclight" (0x82077590)
#else
constexpr uint32_t kDynamicLightTexture = 0x8290A414;  // 0x820E6070's lookup of "dynamiclight" (0x82077B94)
#endif
constexpr int kWorldLightsMost = 4;         // the Render's cmpwi r26, 4
constexpr uint32_t kLightRadius = 0x24, kLightOff = 0x28;
constexpr float kDiscScale = 0.5f;          // c0.x: 0x820014D8 (cod3mp 0x82001578), 0.5; c0.y 2.0, c0.z / w 0
struct WorldLight {
  float place[3] = {0.0f, 0.0f, 0.0f};
  float radius = 0.0f;
};
// The world-light passes left out because a value wasn't finite (the NaN guard): never expected; the fixed line
// "world dynamic lights: N non-finite skipped" (WorldLightsLog) carries the count, and a real run's is to be 0.
std::atomic<uint64_t> g_world_non_finite{0};
constexpr float kDirectionalAway = 999999995904.0f;  // 0x8201CD64 [0x8201E0B4], 0x5368D4A5: 1e12
constexpr float kDirectionalRadius = 1.0000000138484279e+24f;  // 0x8201CD60 [0x8201E0B0], 0x6753C21C: 1e24
constexpr uint32_t kKind34Place = 0x30, kKind34Radius = 0x0C;
// The point the Render hands 0x82150210 (r5): the model's middle (model +0x20, 4 floats, w its radius) through the
// object's rows (object +0x00..+0x3F), each step a vmaddfp (vmulfp for the first). cdWorld
// (0x820E6070): x row0 + y row1 + z row2 + w row3, its w the middle's own (vperm 0x82003A00); WorldBlend (0x820E4B80):
// x row0 + row3 + y row1 + z row2. Only x, y and z reach a record.
bool LightPoint(uint8_t* base, uint32_t object, bool world_blend, float out[3]) {
  const uint32_t model = FieldEnd::IsReadable(object + 0x83) ? g::ReadU32(base, object + 0x80) : 0;
  if (!Pointer(model) || !FieldEnd::IsReadable(model + 0x2F) || !FieldEnd::IsReadable(object + 0x3F)) return false;
  float middle[4], row[4][3];
  for (int k = 0; k < 4; ++k) middle[k] = g::ReadF32(base, model + 0x20 + 4 * static_cast<uint32_t>(k));
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 3; ++c) row[r][c] = g::ReadF32(base, object + 16 * static_cast<uint32_t>(r) + 4 * c);
  for (int c = 0; c < 3; ++c) {
    float sum;
    if (world_blend) {
      sum = cod3::ConsoleLane::MultiplyAdd(middle[0], row[0][c], row[3][c]);
      sum = cod3::ConsoleLane::MultiplyAdd(middle[1], row[1][c], sum);
      sum = cod3::ConsoleLane::MultiplyAdd(middle[2], row[2][c], sum);
    } else {
      sum = middle[0] * row[0][c];
      sum = cod3::ConsoleLane::MultiplyAdd(middle[1], row[1][c], sum);
      sum = cod3::ConsoleLane::MultiplyAdd(middle[2], row[2][c], sum);
      sum = cod3::ConsoleLane::MultiplyAdd(middle[3], row[3][c], sum);
    }
    out[c] = sum;
  }
  return true;
}
// The lights in the game's order; -1 and why when the game's choice can't be known (above), else how many (0..4).
// stack_byte: the byte the Render's stack held at the caller's sp - 120 as it was entered (WorldLightGates), -1
// when not kept; world_blend: WorldBlend's Render (its point, LightPoint).
int WorldLightsOf(uint8_t* base, uint32_t scene, uint32_t object, WorldLight (&lights)[kWorldLightsMost],
                  std::string& why, int stack_byte, bool world_blend) {
  for (WorldLight& l : lights) l = WorldLight{};
  const uint32_t model = FieldEnd::IsReadable(object + 0x83) ? g::ReadU32(base, object + 0x80) : 0;
  if (!Pointer(model) || !FieldEnd::IsReadable(model + 0x2F)) {
    why = "no model to walk the lights for";
    return -1;
  }
  constexpr uint32_t kNodesMost = 16;  // takelight keeps the first 16 (model_light.h kRecordedKinds)
  uint32_t nodes[kNodesMost] = {};
  const uint32_t count = takelight::ActiveLightNodes(base, scene, object, model + 0x20, nodes, kNodesMost);
  int found = 0;
  for (uint32_t i = 0; i < count && found < kWorldLightsMost; ++i) {
    const uint32_t node = nodes[i];
    if (!SetLightMemory::IsReadable(node + 0x28, 8)) continue;  // its kind and its data pointer
    const uint32_t kind = g::ReadU32(base, node + 0x28);
    const uint32_t data = g::ReadU32(base, node + 0x2C);
    if (kind == 1 || kind == 3 || kind == 4) {  // batch 3: the stack record (above)
      if (stack_byte < 0) {
        why = "a light of kind " + std::to_string(kind) + " whose gate byte (the Render's stack) wasn't kept";
        return -1;
      }
      if (stack_byte != 0) continue;  // lbz r11, 40(r3) of the stack record; bne: not taken
      if (!SetLightMemory::IsReadable(data, kind == 1 ? 0x20u : kKind34Place + 0x0Cu)) {
        why = "a light of kind " + std::to_string(kind) + " whose data can't be read";
        return -1;
      }
      WorldLight& l = lights[found++];
      if (kind == 1) {  // 0x82150264..: lvx the point (r5); v0 = data x 1e12 (vmulfp); vsubfp point - v0
        float point[3];
        if (!LightPoint(base, object, world_blend, point)) {
          why = "a directional light, and no model to place it from";
          return -1;
        }
        for (int c = 0; c < 3; ++c) {
          const float away = g::ReadF32(base, data + 4 * static_cast<uint32_t>(c)) * kDirectionalAway;
          l.place[c] = point[c] - away;
        }
        l.radius = kDirectionalRadius;  // stfs f0, 36(r3)
      } else {  // 0x821502BC..: lvx data +0x30; lfs data +0x0C into +0x24
        for (int c = 0; c < 3; ++c) l.place[c] = g::ReadF32(base, data + kKind34Place + 4 * static_cast<uint32_t>(c));
        l.radius = g::ReadF32(base, data + kKind34Radius);
      }
    } else {
      if (!(kind == 0 || kind >= 5) || kind >= 8) continue;  // 2 and 8 and above: 0x82150210 returns 0
      if (!SetLightMemory::IsReadable(data, kLightOff + 1)) continue;  // returns its data: 0 is no light
      if (*g::At(base, data + kLightOff) != 0) continue;            // lbz r11, 40(r3); bne: not taken
      WorldLight& l = lights[found++];
      for (int c = 0; c < 3; ++c) l.place[c] = g::ReadF32(base, data + 4 * static_cast<uint32_t>(c));
      l.radius = g::ReadF32(base, data + kLightRadius);
    }
    const WorldLight& l = lights[found - 1];
    // blendclamp (NaN guard): a taken light whose place or radius isn't a finite number would put a NaN or an
    // infinity into the passes' corners; the game would draw with it, what its GPU makes of that isn't known here, so
    // the object's passes are left out (counted) rather than fed it. (The r5/r6 dumps' "-nan" under kind 1 lights are
    // the dump reading past the record: 0x82150210 reads a kind 1's data +0x00..+0x1F only, the dump +0x40/+0x50.)
    if (!std::isfinite(l.place[0]) || !std::isfinite(l.place[1]) || !std::isfinite(l.place[2]) ||
        !std::isfinite(l.radius)) {
      why = "a light whose place or radius isn't a finite number";
      g_world_non_finite.fetch_add(1, std::memory_order_relaxed);
      return -1;
    }
  }
  if (found < kWorldLightsMost && count >= kNodesMost) {
    why = "more active lights than the 16 kept";
    return -1;
  }
  return found;
}

// The game's passes for n lights (0x820E6070, after the base draw), re-read instruction by instruction (blendclamp,
// 2026-12-08): 0x820E6580 cmpwi r26 (n), 2; 0x820E6590 ble to 0x820E65E0. n > 2: 0x820E6594-0x820E65D8 a first pass
// with r28 = (n - 3) x 4, vertex shader [0x8290A76C + r28] (0x820E65A0), pixel shader [0x8290A744 + r28]
// (0x820E65B8), drawn (0x8213C9F8); 0x820E65DC r26 = n - 2. Then (0x820E65E0, every n) a last pass with r28 = r26 x 4,
// vertex shader [0x8290A76C + r28 - 4] (0x820E65E8), pixel shader [0x8290A744 + r28 - 4] (0x820E6608), drawn. Table
// index: n = 1: 0; n = 2: 1; n = 3: 0 and 0; n = 4: 1 and 1. The tables hold two entries each, filled at load by
// 0x820E59E8 (0x8290A76C = vertex shader 0x82010B60, 0x8290A770 = 0x82010D38, from 0x825A0C50) and 0x820E5A78
// (0x8290A744 = pixel shader 0x82011948, 0x8290A748 = 0x820119E8, from 0x825A0C78): index 0 the one-light pair (c13),
// index 1 the two-light pair (c13 and c14). The constants are uploaded once, before the base draw (0x822E5F30: c0-c16
// from the stack, c13 + i the i-th light taken), and nothing between the passes changes them. So n = 1: one pass,
// light index 0; n = 2: one pass, indices 0 and 1; n = 3: two passes, each index 0; n = 4: two passes, each indices 0
// and 1; indices 2 and 3 (c15, c16) are never read by any pass. The game's own result (Big Red One's cdWorld_Draw
// does the same), kept as it is. Every stage the passes sample (0 and 1; the game sets 0-3) is clamped to the edge in
// u, v and w (0x820E5138(stage, 2): fetch constant bits 10-12, 13-15 and 16-18 = 2, Xenos' clamp to the last texel).
inline int WorldLightPasses(int n) { return n > 2 ? 2 : n > 0 ? 1 : 0; }
inline int WorldLightsAPass(int n) { return 2 - (n & 1); }

// A vector element of a vertex (the normal's formats, VertexNormal's decoding), as the GPU's fetch gives it: not
// normalized nor checked for length (the shaders use it as fetched). False for a format not read here.
bool VertexVector(uint8_t* base, uint32_t at, const Geometry& geo, int32_t offset, uint32_t type, float out[3]) {
  out[0] = out[1] = out[2] = 0.0f;
  if (offset < 0) return false;
  const uint32_t where = at + static_cast<uint32_t>(offset);
  const uint32_t format = type & 0x3F;
  if (format == kFormat32_32_32Float && static_cast<uint32_t>(offset) + 12 <= geo.stride) {
    for (int k = 0; k < 3; ++k) out[k] = VertexFloat(base, where + 4 * static_cast<uint32_t>(k), geo.endian);
    return true;
  }
  if (format == kFormat2_10_10_10 && static_cast<uint32_t>(offset) + 4 <= geo.stride) {
    uint32_t word = GpuU32(base, where);
    if (geo.endian == 0) word = __builtin_bswap32(word);
    const bool whole = (type & kTypeWhole) != 0;
    for (int k = 0; k < 3; ++k) {
      const uint32_t bits = (word >> (10 * k)) & 0x3FF;
      if (type & kTypeSigned) {
        const float value = static_cast<float>(static_cast<int32_t>(bits << 22) >> 22);
        out[k] = whole ? value : std::max(value / 511.0f, -1.0f);
      } else {
        out[k] = whole ? static_cast<float>(bits) : static_cast<float>(bits) / 1023.0f;
      }
    }
    return true;
  }
  return false;
}

// Xenos' clamped reciprocal and reciprocal square root (rcpc, rsqc): 0 gives the largest float, infinity 0
inline float XenosRcpc(float x) {
  return x == 0.0f ? std::numeric_limits<float>::max() : std::isinf(x) ? 0.0f : 1.0f / x;
}
inline float XenosRsqc(float x) {
  const float a = std::fabs(x);
  return a == 0.0f ? std::numeric_limits<float>::max() : std::isinf(a) ? 0.0f : 1.0f / std::sqrt(a);
}
inline float XenosSat(float x) { return x >= 0.0f ? (x < 1.0f ? x : 1.0f) : 0.0f; }  // NaN gives 0

// One light at one corner: the one-light vertex shader 0x82010B60, instructions 8-21 (the two-light 0x82010D38 is
// the same twice, c13 then c14), in its order. p the place (vf0), n the normal (vf3), t and b the tangent and
// binormal (vf4, vf5), the vertex declaration's elements of those uses. Gives the falloff texture's u, v (o0 / o1)
// and the light's weight (o1 / o2 and o3: saturate of the clamped falloff).
// oldclasses batch 4: in_front false for cdWorldBlend's two-light vertex shader's second light (0x8200F710: its
// c13 term has no sge and no mul by it, instructions 31-34: mad, min, max, max_sat o3), the game's own shader as it is.
void WorldLightCorner(const WorldLight& l, const float* p, const float* n, const float* t, const float* b, float& u,
                      float& v, float& weight, bool in_front_test = true) {
  const float to[3] = {l.place[0] - p[0], l.place[1] - p[1], l.place[2] - p[2]};  // add r0.xyz, -r6, c13
  const float inv_radius = XenosRcpc(l.radius);                                  // rcpc r1.w, c13.w
  float d = XenosMul(to[0], n[0]);                                               // dp3 r0.x, r0, r3
  d = XenosMul(to[1], n[1]) + d;
  d = XenosMul(to[2], n[2]) + d;
  const float radius2 = XenosMul(l.radius, l.radius);                            // muls r2.x, c13.ww
  float w[3];
  for (int c = 0; c < 3; ++c) {
    const float q = XenosMul(-d, n[c]) + l.place[c];                             // mad r3.xyz, -r0.x, r3, c13
    w[c] = -q + p[c];                                                            // add r3.xyz, -r3, r6
  }
  const float d2 = XenosMul(d, d);                                               // muls r2.y, r0.xx
  float across = XenosMul(w[0], t[0]);                                           // dp3 r4.x, r3, r4
  across = XenosMul(w[1], t[1]) + across;
  across = XenosMul(w[2], t[2]) + across;
  const float left = radius2 - d2;                                               // subs r2.x, r2.xy
  float up = XenosMul(w[0], b[0]);                                               // dp3 r4.y, r3, r5
  up = XenosMul(w[1], b[1]) + up;
  up = XenosMul(w[2], b[2]) + up;
  const float scale = XenosRsqc(left);                                           // rsqc r2.x, |r2.x|
  u = XenosMul(XenosMul(across, scale), kDiscScale) + kDiscScale;                // mul r2.xy; mad r3.xy, c0.x, c0.x
  v = XenosMul(XenosMul(up, scale), kDiscScale) + kDiscScale;
  const float in_front = d >= 0.0f ? 1.0f : 0.0f;                                // sge r2.x, r0, c241.x (0)
  float fall = XenosMul(inv_radius, -d) + 1.0f;                                  // mad r0.x, r1.w, -r0, c241.z
  if (in_front_test) fall = XenosMul(in_front, fall);                            // mul r0.x, r2, r0
  fall = XenosMin(fall, 1.0f);                                                   // min r0.x, r0, c241.z
  fall = XenosMax(fall, 0.0f);                                                   // max r0.x, r0, c241.x
  weight = XenosSat(fall);                                                       // max_sat o1, r0.xxxx
}

// This frame's corners for one light pass (one or two lights): MeshFor's own corners, with the first light's u, v in
// the texture's place and the second's in the lightmap's, and their weights in the normal's x and y, for ngl_vk's
// pair_sum (mesh.frag: saturate(texture(uv) x weight 1 + second texture(lightmap uv) x weight 2), the two-light pixel
// shader 0x820119E8: mul, mad, max_sat; the one-light 0x82011948 is the first term alone, the second weight 0 here).
// 0 and why when not drawable (a format without the tangent frame, or one not read here; a primtypes mesh).
// oldclasses batch 4: world_blend, cdWorldBlend's passes (vertex shaders 0x8200F538 / 0x8200F710, pixel shaders
// 0x8200FEA0 / 0x8200FF40): the same microcode as cdWorld's but for the constants (c12, c13 for c13, c14) and the
// second light's missing in-front test; the same inputs by use (position, normal, tangent, binormal: their input
// lists 0x00003005 / 0x00006006 / 0x00207007 name the same uses), and the pixel shaders are cdWorld's word for word.
uint32_t WorldLightCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                           const WorldLight* lights, int count, std::string& why, bool world_blend = false) {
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
    float u[2] = {0.0f, 0.0f}, v[2] = {0.0f, 0.0f}, weight[2] = {0.0f, 0.0f};
    for (int k = 0; k < count && k < 2; ++k)
      WorldLightCorner(lights[k], c, n, t, b, u[k], v[k], weight[k], !(world_blend && k == 1));
    // blendclamp (NaN guard): from finite inputs the weight is always finite (max_sat) and u, v can only overflow to
    // +-infinity (rsqc of 0 is the largest float, at the disc's rim); such a corner, or one whose vertex data isn't a
    // number, would feed the draw a value Vulkan leaves undefined, so the object's passes are left out (counted).
    for (int k = 0; k < 2; ++k) {
      if (!std::isfinite(u[k]) || !std::isfinite(v[k]) || !std::isfinite(weight[k])) {
        why = "a corner whose light coordinates or weight aren't finite";
        g_world_non_finite.fetch_add(1, std::memory_order_relaxed);
        return 0;
      }
    }
    c[3] = u[0];
    c[4] = v[0];
    c[5] = u[1];
    c[6] = v[1];
    c[8] = weight[0];
    c[9] = weight[1];
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4: cdWorldBlend (0x820E4B80 [0x820F6BC0]).
// Its Render sets, before its base draw: ALPHATESTENABLE 0 (0x822E6D38), ALPHAREF 0, ALPHAFUNC 6 (unused, the test
// off), blending off (0x822E6D78 0), cull 0 (0x822E6CD8: none); stage 0 = material +0x10 and stage 1 = +0x14, both
// wrapped (0x820D0E98(stage, 0)); stage 2 = +0x18 when not 0, clamped (0x820D0E98(2, 2)), and then r22 = 1 unless
// "fullbright" (0x820CF390, the word at kFullbright) is 1. Vertex shader [0x8290A71C] = 0x8200F0E0; pixel shader
// [0x8290A704 + 8 x r22] = 0x8200F9A0 (two textures) or 0x8200FC08 (three).
// The interpolants: the vertex shader writes o0 TEXCOORD0, o1 TEXCOORD1, o2 TEXCOORD2, o3 COLOR0 (saturate of the
// corner's D3DCOLOR) and o4 FOG (its output list, words 0x0000f050 0x0001f151 0x0002f252 0x0003f3a0 0x000414b0:
// register, mask, use). 0x8200FC08 reads r0 TEXCOORD0, r1 TEXCOORD1, r2 TEXCOORD2, r3 COLOR0; 0x8200F9A0 r0
// TEXCOORD0, r1 TEXCOORD1, r2 COLOR0 (their input lists). Direct3D's link 0x822FB000 (from 0x822FB150) walks both
// lists by use: a vertex output the pixel shader doesn't read is removed (0x822FAE78) and one it reads in another
// register is moved to it (0x822FAF48). So with 0x8200F9A0, o3 (COLOR0) becomes o2 and TEXCOORD2 and FOG are
// dropped: r2 is the color, and its w (the weight) the corner's alpha. Seen in the SDK's own dump of the patched pair
// (rn9 / rn40 dump41t: shader_B2E8B889E2249B6F with 0x8200FC08): the fog export rewritten to nothing, o0-o3 kept.
// The SDK then hands export n to pixel register n (spirv_translator.cpp, the interpolators copied to r0..rN-1).
#if defined(COD3_MP)
constexpr uint32_t kWorldBlendLightTexture = 0x82A87094;  // cod3mp 0x820F6BC0's lookup of "dynamiclight" (0x82077590)
constexpr uint32_t kFullbright = 0x82A869E4;              // cod3mp 0x820E18B8's word
#else
constexpr uint32_t kWorldBlendLightTexture = 0x8290A404;  // 0x820E4B80's lookup of "dynamiclight" (0x82077B94)
constexpr uint32_t kFullbright = 0x82909D54;              // 0x820CF390's word
#endif
constexpr uint32_t kBlendTexture0 = 0x10, kBlendTexture1 = 0x14, kBlendTexture2 = 0x18;

// Whether the Render draws with the three-texture pixel shader (r22 1): a third texture, and "fullbright" not 1.
bool WorldBlendThird(uint8_t* base, uint32_t material) {
  if (!FieldEnd::IsReadable(material + kBlendTexture2 + 3) || g::ReadU32(base, material + kBlendTexture2) == 0) return false;
  return !(FieldEnd::IsReadable(kFullbright + 3) && g::ReadU32(base, kFullbright) == 1);
}

// This frame's corners for a cdWorldBlend draw: MeshFor's own (TEXCOORD0 in the texture's place, TEXCOORD1 in the
// lightmap's), each with its own color (CornerColor) and, for the three-texture shader, TEXCOORD2 in the normal's x
// and y (ngl_vk.h world_blend). Left out (0, why) when the vertex format lacks one of those, or for a primtypes mesh.
uint32_t WorldBlendCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape,
                           bool third, std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.uv[0] < 0 || geo.uv[1] < 0 || geo.color < 0 || (third && geo.uv[2] < 0)) {
    why = "no TEXCOORD0, TEXCOORD1, COLOR0 or (three textures) TEXCOORD2 in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    const uint32_t color = CornerColor(base, at, geo);
    std::memcpy(&c[7], &color, 4);
    if (third) VertexUv(base, at, geo, 2, &c[8], &c[9]);
    c[10] = 0.0f;
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7: cdWater (0x820E25B8 [cod3mp 0x820F45F8]).
// Its Render, in order: cull 2 (0x822E6CD8), ALPHATESTENABLE 1, ALPHAFUNC 4 (GREATER), ALPHAREF 0, blending on, BLENDOP
// 0 (ADD), SRCBLEND 6 (SRC_ALPHA), DESTBLEND 7 (INV_SRC_ALPHA); constants 0x822E5F30(dev, 0, .., 5): c0-c3 the
// object's matrix, c4 = (frac(material +0x18 x t), frac(material +0x1C x t), 0, 0) (fmuls; fctiwz, toward zero; fcfid,
// frsp; fsubs) with t the global 0x82909D50; stage 0 = material +0x10 wrapped (0x820D0E98(0, 0)), stage 1 = +0x14
// clamped (0x820D0E98(1, 2)); vertex shader [0x8290A690] = container 0x8200CB00; pixel shader [0x8290A688] =
// 0x8200CC90 (rgb = t0 x t1, alpha t0's, saturated) when +0x14 isn't 0 and "fullbright" (kFullbright) isn't 1, else
// [0x8290A680] = 0x8200CD48 (saturate(t0)); then 0x82157470(4, ..): the fog constants at c4 and c5, over the scroll.
// The vertex shader: oPos = c0-c3 x place; o0 = TEXCOORD0 + c6.xy (instruction 13 `add r4.xy, r4, c6`), z, w 0;
// o1 = TEXCOORD1; o2.x the fog (c4, c5), which neither pixel shader reads (the link drops it: unfogged). The c6 it
// adds is never written by this Render (OLDCLASSES.md, Batch 6 item 4 and Batch 7): cod3_native_water_scroll.
constexpr uint32_t kWaterTexture0 = 0x10, kWaterTexture1 = 0x14, kWaterSpeedU = 0x18, kWaterSpeedV = 0x1C;
// Batch 8: the depth state the water inherits from its list (its Render sets neither). The scene's render 0x8214F770
// [cod3mp's twin reads the same offsets] sets ZWRITEENABLE from the scene's byte +0x3D4 (980) right before it draws
// the opaque list (+0x334); 0x8214F2A0 [cod3mp 0x82167208], called just before, sets ZENABLE 0 when +0x3D4 and +0x3D5
// (981) are both 0, else ZENABLE 1 and ZFUNC 6 (GREATEREQUAL, the console's depth runs 1 near to 0 far: the meshes'
// own test natively, whichever convention ngl_vk is in) when +0x3D5 is set, else ZFUNC 7 (ALWAYS). (0x820CFBC8 puts
// ZFUNC back from +0x3D5 the same way after its own draw; 0x820D0CD8 turns a requested test round, LESS <-> GREATER
// and LESSEQUAL <-> GREATEREQUAL: the console's depth is reversed.) The water's Render touches neither. Both bytes are the
// scene's own (set by the game thread's scene setup, 0x8212ADA8 / 0x8212ADB8 / 0x8212C5xx [cod3mp 0x82143E18 /
// 0x82143E28 / 0x821456B0]), read for the draw's own scene.
constexpr uint32_t kSceneDepthWrite = 0x3D4, kSceneDepthTest = 0x3D5;

// The PowerPC's fctiwz then fcfid / frsp then fsubs: x less its integer part toward zero (saturating at the 32-bit
// limits, NaN to 0x80000000, as fctiwz does), all in single precision as the Render's fmuls / fsubs.
inline float XenonFraction(float x) {
  int32_t whole;
  if (std::isnan(x)) whole = INT32_MIN;
  else if (x >= 2147483648.0f) whole = INT32_MAX;
  else if (x <= -2147483648.0f) whole = INT32_MIN;
  else whole = static_cast<int32_t>(x);
  const float back = static_cast<float>(whole);
  return x - back;
}

// The scroll the Render computes (its c4.xy) with t the draw's own scene time (SceneWindTime: the STALEBLOCK rule;
// never 0x82909D50). false when the material's speeds aren't readable.
bool WaterIntendedScroll(uint8_t* base, uint32_t material, uint32_t scene, float (&scroll)[2]) {
  if (!FieldEnd::IsReadable(material + kWaterSpeedV + 3)) return false;
  const float t = SceneWindTime(base, scene);
  const float u = g::ReadF32(base, material + kWaterSpeedU) * t;  // fmuls f13, f13, f0
  const float v = g::ReadF32(base, material + kWaterSpeedV) * t;  // fmuls f0, f12, f0
  scroll[0] = XenonFraction(u);
  scroll[1] = XenonFraction(v);
  return std::isfinite(scroll[0]) && std::isfinite(scroll[1]);
}

// Whether the Render draws with the two-texture pixel shader (0x8200CC90): a second texture, "fullbright" not 1.
bool WaterTwoTextures(uint8_t* base, uint32_t material) {
  if (!FieldEnd::IsReadable(material + kWaterTexture1 + 3) || g::ReadU32(base, material + kWaterTexture1) == 0) return false;
  return !(FieldEnd::IsReadable(kFullbright + 3) && g::ReadU32(base, kFullbright) == 1);
}

// This frame's corners for a cdWater draw, for ngl_vk.h world_blend: TEXCOORD0 + the scroll in the texture's place
// (one add each, as instruction 13); TEXCOORD1 in the normal's x and y (the third texture's place: the second
// texture, clamped); the color white with alpha 0, so world_blend's mix keeps t0 alone (t0 + (t0 - t0) x 0 = t0) and
// its multiply by the color is by 1: rgb = saturate(t1 x t0) (or saturate(t0) with one texture), alpha = saturate(t0's),
// the pixel shaders' own results. Left out (0, why) without TEXCOORD0 (or TEXCOORD1 for two textures), for a primtypes
// mesh, or with a corner that isn't a number.
uint32_t WaterCorners(uint8_t* base, uint32_t surface, const Geometry& geo, const primtypes::Shape& shape, bool two,
                      const float (&scroll)[2], std::string& why) {
  if (!CornersAreMeshCorners(shape, why)) return 0;  // batch 12
  if (geo.uv[0] < 0 || (two && geo.uv[1] < 0)) {
    why = "no TEXCOORD0 or (two textures) TEXCOORD1 in the vertex format";
    return 0;
  }
  thread_local std::vector<float> corners;
  uint32_t n1_without = 0;
  if (!FillMeshCorners(base, surface, geo, false, false, corners, n1_without, why)) return 0;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    c[3] = c[3] + scroll[0];  // add r4.xy, r4, c6 (here the intended scroll)
    c[4] = c[4] + scroll[1];
    const uint32_t white_clear = 0x00FFFFFFu;  // 0xAARRGGBB (CornerColor's way): rgb 1, alpha 0
    std::memcpy(&c[7], &white_clear, 4);
    c[8] = c[9] = 0.0f;
    if (two) VertexUv(base, at, geo, 1, &c[8], &c[9]);
    c[10] = 0.0f;
    if (!std::isfinite(c[3]) || !std::isfinite(c[4]) || !std::isfinite(c[8]) || !std::isfinite(c[9])) {
      why = "a corner whose texture coordinates aren't numbers";
      return 0;
    }
  }
  const uint32_t first = caps::FrameCorners(corners.data(), geo.vertex_count);
  if (!first) why = "the frame's corner room is full";
  return first;
}

// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: cdWheelMark (0x820D4F70 [cod3mp 0x820E7118]), the
// tire tracks. Its Render, in order: ZWRITEENABLE 0 (0x822E7398), ALPHATESTENABLE 1, ALPHAFUNC 4 (GREATER), ALPHAREF
// 0, cull 0 (0x822E6CD8: none), blending on, SRCBLEND 0 (ZERO), DESTBLEND 4 (SRC_COLOR), BLENDFACTOR 0, BLENDOP 0
// (ADD); stage 0 = material +0x10 (0x8213EB90(0, it, 1, 3)), wrapped (0x820D0E98(0, 0)); vertex shader [0x8290A468]
// = container 0x82004698, pixel shader [0x8290A460] = 0x82004870 (0x820D4E70 fills both from 0x825A0A44 / 48;
// cod3mp [0x82A870F8] / [0x82A870F0] from 0x825B0C18 / 1C = 0x820046D8 / 0x820048B0, the same bytes).
// Its constants (0x822E5F30(.., 0, .., 6), its constant table's names): c0-c3 mLocalToScreen = the object's +0x40
// (its world x the view's view-projection: here d.world and the view's own camera, as every old class); c4
// cFadeScale = (1, shift, 0, 0); c5 cUVScale = (height x 255 / width of the stage-0 texture, 16, 0, 0) (fmuls, then
// fdivs; 0x82001D40 = 16, 0x8207C64C = 255).
// Its ring (the object's parameter [0x82909ED0] [cod3mp 0x82A86B60], masked, as cdSimpleUVAnim's: a pointer to
// {start, count}; not set: start 0, count = the surface's +0x48, the ring's size): over = start + count - size; past
// 0, wrap = over and count -= over. Then a strip of `count` corners from `start` when count > 2 (unsigned), shift =
// (wrap + count + start) / size - 1, and one of `wrap` corners from 0 when wrap > 2, shift = wrap / size - 1 (fcfid,
// frsp, fdivs, fsubs: single precision). Each is drawn by 0x820C78D0: the surface's +0x40 buffer from byte
// start x stride (the format +0x60's +0), its declaration the format's +8, DrawVertices of the surface's +0x64 type.
// The vertex shader (container 0x82004698): inputs POSITION0 (fetch 3, r1.xyz1) and TEXCOORD0 (fetch 4, r0: four
// values, declared as four bytes: class FourBytesNormalized, below); oPos = mLocalToScreen x (x, y, z, 1); o0.z =
// (r0.z - c4.y) x r0.w (add, mul); o0.xy = r0.xy x c5.xy.
// Its one export o0 (mask xyz, TEXCOORD0) is what the pixel shader reads in r0 (its list: TEXCOORD0, xyz): Direct3D's
// link (0x822FB000) has nothing to drop or move. The pixel shader: ngl_vk.h wheel_mark.
// Here: this frame's corners (place; u, v = TEXCOORD0's x x c5.x and y x 16 in the texture's place; the fade o0.z
// in the normal's x) over one fixed mesh of triangles (k, k + 1, k + 2), the strips' triangles as the GPU makes them
// (a strip's turn of winding doesn't matter: cull none). Two strips are joined by two repeated corners (the first's
// last, the second's first), whose four triangles have two equal corners: no area, so nothing is drawn there.
// Everything is read from the game's own data at take time: the object's parameter and the ring's corners (game
// logic writes them, not the render job: no shared material block is read, STALEBLOCK's rule has nothing here).
#if defined(COD3_MP)
constexpr uint32_t kWheelRangeId = 0x82A86B60;  // cod3mp 0x820E7118's lwz 27488(0x82A80000)
#else
constexpr uint32_t kWheelRangeId = 0x82909ED0;  // 0x820D4F70's lwz -24880(0x82910000)
#endif
constexpr uint32_t kWheelTexture = 0x10;       // material +0x10, stage 0
constexpr uint32_t kSurfacePrimitive = 0x64;   // 0x820C78D0's r3, the draw's primitive type
constexpr uint32_t kPrimitiveStrip = 6;        // the Xbox 360's D3DPT_TRIANGLESTRIP (0x82062218's row 6: count - 2)
// [clock-effects-audit] 2026-12-22: a vertex element declared D3DDECLTYPE_UBYTE4N, as the vertex fetch hands it to
// the shader. The type word 0x1A2086 says (its fields as FLOAT2/3/4's and D3DCOLOR's words spell them): bits 0-5
// format 6 (FMT_8_8_8_8), bits 6-7 the 8-in-32 byte order, bit 8 unsigned, bit 9 normalized (a byte / 255), bits 10-21
// x, y, z, w as they come (D3DCOLOR's 0x182886 differs only there: z, y, x, w). So x is the word's low byte as the
// GPU reads it and w its top byte (CornerColor's and SecondLayerWeight's reading of the same format).
// Root cause it removes: cdWheelMark's format is declared by 0x820D4E18 [cod3mp: the function at 820E0000.c line
// 4532]: stride 16, elements 0x825A0958 [0x825B0B28] = POSITION three floats at +0, TEXCOORD0 0x1A2086 at +12. The
// 12-08 reader took TEXCOORD0 for four floats (from the shader's fetch reading x, y, z, w) and so refused every
// node as "a vertex format not read" (1,440 nodes in one 3-player run; the tracks were never drawn on any build).
// The game's own c5.x = height x 255 / width undoes the / 255 for u. Evidence: wheel/probe3.txt in this lane.
// Not covered: the fetch's byte / 255 is taken as the correctly rounded quotient; no console check of that step.
class FourBytesNormalized {
 public:
  static constexpr uint32_t kDeclaredType = 0x1A2086;  // D3DDECLTYPE_UBYTE4N
  static constexpr uint32_t kBytes = 4;

  static void Read(uint8_t* base, uint32_t at, uint32_t endian, float out[4]) {
    uint32_t word = GpuU32(base, at);  // as the GPU reads it with 8-in-32 swapping
    if (endian == 0) word = __builtin_bswap32(word);
    for (uint32_t k = 0; k < 4; ++k) out[k] = static_cast<float>((word >> (8 * k)) & 0xFFu) / 255.0f;
  }
};
constexpr uint32_t kWheelMaxCorners = 4096;    // the strips' corners a node, without the two of a join
constexpr float kWheelOne = 1.0f;              // 0x820014D0 (cod3mp 0x82001570): c4.x and the shift's 1
constexpr float kWheelVScale = 16.0f;          // 0x82001D40 (cod3mp 0x82001DAC): c5.y
constexpr float kWheelByteScale = 255.0f;      // 0x8207C64C (cod3mp 0x820852BC)
uint32_t g_wheel_mesh = 0;  // made once; ForgetEverything forgets it with every mesh

struct WheelStrip {
  uint32_t first = 0, count = 0;  // the ring's corners
  float shift = 0.0f;             // c4.y
};

// The Render's strips (above): how many (0-2), or -1 and why when they don't lie inside the ring.
int WheelStrips(uint8_t* base, uint32_t object, uint32_t size, WheelStrip (&strips)[2], std::string& why) {
  uint32_t start = 0, count = size, wrap = 0;  // r28, r30, r27
  const uint32_t entry = Param(base, object, kWheelRangeId, true);
  if (entry) {
    if (!FieldEnd::IsReadable(entry + 7)) {
      why = "(wheel marks) its range isn't readable";
      return -1;
    }
    start = g::ReadU32(base, entry);
    count = g::ReadU32(base, entry + 4);
    const uint32_t over = count - size + start;  // subf, add (32-bit), then cmpwi: signed
    if (static_cast<int32_t>(over) > 0) {
      wrap = over;
      count -= over;
    }
  }
  const float whole = static_cast<float>(static_cast<int32_t>(size));
  int n = 0;
  if (count > 2) {  // cmplwi r30, 2: unsigned
    const float end = static_cast<float>(static_cast<int32_t>(wrap + count + start));
    strips[n++] = {start, count, end / whole - kWheelOne};
  }
  if (wrap > 2) strips[n++] = {0, wrap, static_cast<float>(static_cast<int32_t>(wrap)) / whole - kWheelOne};
  for (int i = 0; i < n; ++i) {
    if (uint64_t{strips[i].first} + strips[i].count > size || !std::isfinite(strips[i].shift)) {
      why = "(wheel marks) a strip past its ring (the game would read past it)";
      return -1;
    }
  }
  return n;
}

// TEXCOORD0's offset in the format (surface +0x60, its element list at +4, as ReadFormat reads it) when it is
// declared as the game declares it (four normalized bytes; the vertex shader's fetch 4 reads x, y, z, w); -1 otherwise.
int32_t WheelTexcoord(uint8_t* base, uint32_t surface) {
  const uint32_t format = g::ReadU32(base, surface + kSurfaceFormat);
  if (!Pointer(format) || !FieldEnd::IsReadable(format + 7)) return -1;
  const uint32_t elements = g::ReadU32(base, format + 4);
  if (!Pointer(elements)) return -1;
  for (uint32_t i = 0; i < 16; ++i) {
    const uint32_t e = elements + 12 * i;
    if (!FieldEnd::IsReadable(e + 11)) return -1;
    const uint32_t where = g::ReadU32(base, e), type = g::ReadU32(base, e + 4), use = g::ReadU32(base, e + 8);
    const uint32_t stream = where >> 16;
    if (stream == 0xFF || stream == 0xFFFF) break;
    if (stream != 0) continue;
    if (((use >> 16) & 0xFF) == kUsageTexcoord && ((use >> 8) & 0xFF) == 0) {
      return type == FourBytesNormalized::kDeclaredType ? static_cast<int32_t>(where & 0xFFFF) : -1;
    }
  }
  return -1;
}

// This frame's corners and triangle count for a cdWheelMark node over g_wheel_mesh (0 and why when not drawable).
uint32_t WheelMarkMesh(uint8_t* base, uint32_t object, uint32_t surface, uint32_t material, std::string& why,
                       Geometry& geo, uint32_t& corners_out, uint32_t& index_count_out) {
  corners_out = index_count_out = 0;
  geo = Geometry{};
  const uint32_t buffer = g::ReadU32(base, surface + kSurfaceBuffers);
  if (!Direct3DBufferHeader::IsReadable(buffer)) {  // [clock-effects-audit] 2026-12-22: was Readable() (the class)
    why = "(wheel marks) no vertex buffer";
    return 0;
  }
  const uint32_t f0 = g::ReadU32(base, buffer + kBufferFetch), f1 = g::ReadU32(base, buffer + kBufferFetch + 4);
  if ((f0 & 3) != 3) {
    why = "(wheel marks) no vertex fetch constant";
    return 0;
  }
  geo.vertices = GuestAddress(f0 & ~3u);
  geo.endian = f1 & 3;
  geo.vertex_bytes = ((f1 >> 2) & 0xFFFFFF) * 4;
  const uint32_t size = g::ReadU32(base, surface + kSurfaceBuffers + 8);  // +0x48, the Render's r9
  ReadFormat(base, surface, geo);  // the stride (format +0) and POSITION (three floats: fetch 3's xyz, w 1)
  const int32_t texcoord = WheelTexcoord(base, surface);
  if (!Physical(geo.vertices)) {
    why = "(wheel marks) a buffer outside physical memory";
    return 0;
  }
  if (geo.stride < 12 || geo.stride > 256 || (geo.stride & 3) || geo.position < 0 || texcoord < 0 ||
      static_cast<uint32_t>(geo.position) + 12 > geo.stride ||
      static_cast<uint32_t>(texcoord) + FourBytesNormalized::kBytes > geo.stride ||
      (geo.endian != 0 && geo.endian != 2)) {
    why = "(wheel marks) a vertex format not read (POSITION three floats and TEXCOORD0 four normalized bytes)";
    return 0;
  }
  if (g::ReadU32(base, surface + kSurfacePrimitive) != kPrimitiveStrip) {
    why = "(wheel marks) a primitive type other than a strip";
    return 0;
  }
  if (size == 0 || size > kWheelMaxCorners || uint64_t{size} * geo.stride > geo.vertex_bytes) {
    why = "(wheel marks) a ring past its buffer or past the room here";
    return 0;
  }
  const uint32_t texture = FieldEnd::IsReadable(material + kWheelTexture + 3) ? g::ReadU32(base, material + kWheelTexture) : 0;
  if (!IsTexture(base, texture) || !FieldEnd::IsReadable(texture + kTextureFlags + 3)) {
    why = "(wheel marks) its texture isn't drawable";
    return 0;
  }
  if (g::ReadU32(base, texture + kTextureFlags) & kTextureAnimated) {  // 0x8213EB90 picks a frame by the frame count
    why = "(wheel marks) an animated texture (its frame isn't the draw's own here)";
    return 0;
  }
  const float u_scale = static_cast<float>(static_cast<int32_t>(g::ReadU32(base, texture + kTextureHeight))) *
                        kWheelByteScale / static_cast<float>(static_cast<int32_t>(g::ReadU32(base, texture + kTextureWidth)));
  if (!std::isfinite(u_scale)) {
    why = "(wheel marks) its texture's size gives no scale";
    return 0;
  }
  WheelStrip strips[2];
  const int n = WheelStrips(base, object, size, strips, why);
  if (n < 0) return 0;
  if (n == 0) {
    why = "(wheel marks) no strip of more than two corners (the game draws none)";
    return 0;
  }
  if (const RendererTurn turn; !g_wheel_mesh) {
    std::vector<float> zero(static_cast<size_t>(kWheelMaxCorners + 2) * NGL_VK_CORNER_FLOATS, 0.0f);
    std::vector<uint16_t> indices(3 * kWheelMaxCorners);
    for (uint32_t k = 0; k < kWheelMaxCorners; ++k) {
      for (uint32_t j = 0; j < 3; ++j) indices[3 * k + j] = static_cast<uint16_t>(k + j);
    }
    g_wheel_mesh = ngl_vk_mesh(zero.data(), kWheelMaxCorners + 2, indices.data(), 3 * kWheelMaxCorners);
    if (!g_wheel_mesh) {
      why = "(wheel marks) ngl_vk has no room for their mesh";
      return 0;
    }
  }
  thread_local std::vector<float> corners;  // per frame; no allocation once grown (the render loop's rule)
  corners.clear();
  for (int s = 0; s < n; ++s) {
    for (uint32_t i = 0; i < strips[s].count; ++i) {
      const uint32_t at = geo.vertices + (strips[s].first + i) * geo.stride;
      float t[4], c[NGL_VK_CORNER_FLOATS] = {};
      for (int k = 0; k < 3; ++k) {
        c[k] = VertexFloat(base, at + static_cast<uint32_t>(geo.position) + 4 * k, geo.endian);
      }
      FourBytesNormalized::Read(base, at + static_cast<uint32_t>(texcoord), geo.endian, t);
      c[3] = XenosMul(t[0], u_scale);                    // mul o0.x, r0.x, c5.x
      c[4] = XenosMul(t[1], kWheelVScale);               // mul o0.y, r0.y, c5.y
      const float lifted = t[2] - strips[s].shift;       // add r1.x, r0.z, -c4.y
      c[8] = XenosMul(lifted, t[3]);                     // mul o0.z, r1.x, r0.w
      const uint32_t white = 0xFFFFFFFFu;                // (no color: the shaders read none)
      std::memcpy(&c[7], &white, 4);
      for (int k = 0; k < NGL_VK_CORNER_FLOATS; ++k) {
        if (k != 7 && !std::isfinite(c[k])) {
          why = "(wheel marks) a corner value that isn't a number";
          return 0;
        }
      }
      if (s > 0 && i == 0) {  // the join: the strip before's last corner, then this one, once more each
        const std::vector<float> last(corners.end() - NGL_VK_CORNER_FLOATS, corners.end());
        corners.insert(corners.end(), last.begin(), last.end());
        corners.insert(corners.end(), c, c + NGL_VK_CORNER_FLOATS);
      }
      corners.insert(corners.end(), c, c + NGL_VK_CORNER_FLOATS);
    }
  }
  const uint32_t count = static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS);
  if (count < 3 || count > kWheelMaxCorners + 2) {
    why = "(wheel marks) more corners than the room here";
    return 0;
  }
  corners_out = caps::FrameCorners(corners.data(), count);
  if (!corners_out) {
    why = "(wheel marks) the frame's corner room used up";
    return 0;
  }
  index_count_out = 3 * (count - 2);
  return g_wheel_mesh;
}

}  // namespace oldclasses
#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
