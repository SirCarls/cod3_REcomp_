// ngl_side/14_mesh_build.inc: part 14 of 33 of ngl_side.cpp, 645 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// The surface's vertex declaration (surface +0x60: +0x00 the stride, +0x04 the elements, 12 bytes each: stream and
// offset (16 bits each), type, then method, use, use index, a pad byte; ended by stream 0xFF).
void ReadFormat(uint8_t* base, uint32_t surface, Geometry& geo) {
  geo.stride = 0;  // a surface without a format is not drawn
  const uint32_t format = g::ReadU32(base, surface + kSurfaceFormat);
  if (!Pointer(format)) return;
  geo.stride = g::ReadU32(base, format + kFormatStride);
  const uint32_t elements = g::ReadU32(base, format + kFormatElements);
  if (!Pointer(elements)) return;
  for (uint32_t i = 0; i < 16; ++i) {
    const uint32_t e = elements + 12 * i;
    const uint32_t where = g::ReadU32(base, e), type = g::ReadU32(base, e + 4), use = g::ReadU32(base, e + 8);
    const uint32_t stream = where >> 16, offset = where & 0xFFFF;
    if (stream == 0xFF || stream == 0xFFFF) break;
    if (stream != 0) continue;
    const uint32_t usage = (use >> 16) & 0xFF, index = (use >> 8) & 0xFF;
    if (usage == kUsagePosition && index == 0 && type == kDeclFloat3) geo.position = static_cast<int32_t>(offset);
    if (usage == kUsageBlendWeight && index == 0) {
      geo.blend_weights = static_cast<int32_t>(offset);
      geo.blend_weights_type = type;
    }
    if (usage == kUsageBlendIndices && index == 0) {
      geo.blend_indices = static_cast<int32_t>(offset);
      geo.blend_indices_type = type;
    }
    if (usage == kUsageNormal && index == 0) {
      geo.normal = static_cast<int32_t>(offset);
      geo.normal_type = type;
    }
    if (usage == kUsageColor && index == 0) {  // side195
      geo.color = static_cast<int32_t>(offset);
      geo.color_type = type;  // oldclasses batch 12
    }
    if (usage == kUsageTangent && index == 0) {  // oldclasses batch 2
      geo.tangent = static_cast<int32_t>(offset);
      geo.tangent_type = type;
    }
    if (usage == kUsageBinormal && index == 0) {
      geo.binormal = static_cast<int32_t>(offset);
      geo.binormal_type = type;
    }
    if (usage == kUsageTexcoord && index < 3 && (type == kDeclFloat2 || type == kDeclHalf2)) {
      geo.uv[index] = static_cast<int32_t>(offset);
      geo.uv_half[index] = type == kDeclHalf2;
    }
  }
}

// pt1: allow_unindexed (primtypes): a surface with vertices and no index buffer is read as the game draws it, its
// corners in order (index_count = its vertex count)
bool ReadGeometry(uint8_t* base, uint32_t surface, Geometry& geo, std::string& why, bool allow_unindexed = false) {
  for (uint32_t k = 0; k < 2; ++k) {
    const uint32_t at = surface + kSurfaceBuffers + 0x10 * k;
    const uint32_t buffer = g::ReadU32(base, at);
    if (!Pointer(buffer)) continue;
    const uint32_t f0 = g::ReadU32(base, buffer + kBufferFetch), f1 = g::ReadU32(base, buffer + kBufferFetch + 4);
    if ((f0 & 3) == 3) {  // a vertex fetch constant: address, then endianness and size in words
      geo.vertices = GuestAddress(f0 & ~3u);
      geo.endian = f1 & 3;
      geo.vertex_bytes = ((f1 >> 2) & 0xFFFFFF) * 4;
      geo.vertex_start = g::ReadU32(base, at + 4);
      geo.vertex_count = g::ReadU32(base, at + 8);
    } else {
      geo.indices = GuestAddress(f0);
      geo.index_bytes = f1;
      geo.index_start = g::ReadU32(base, at + 4);
      geo.index_count = g::ReadU32(base, at + 8);
      geo.index_size = g::ReadU32(base, at + 12) == 4 ? 4 : 2;
    }
  }
  ReadFormat(base, surface, geo);
  if (allow_unindexed && geo.vertices && !geo.indices) {  // pt1
    geo.unindexed = true;
    geo.index_count = geo.vertex_count;
  }
  if (!geo.vertices || (!geo.indices && !geo.unindexed)) {
    why = "no vertex or index buffer";
  } else if (!Physical(geo.vertices) || (!geo.unindexed && !Physical(geo.indices))) {
    why = "a buffer outside physical memory";
  } else if (geo.stride < 12 || geo.stride > 256 || (geo.stride & 3)) {
    why = "stride not 12..256";
  } else if (geo.position < 0 || static_cast<uint32_t>(geo.position) + 12 > geo.stride) {
    why = "no three-float position";
  } else if (geo.endian != 0 && geo.endian != 2) {
    why = "vertex endianness " + std::to_string(geo.endian);
  } else if (geo.vertex_count == 0 || geo.vertex_count > 65536 || geo.index_count < 3 || geo.index_count > (1u << 22)) {
    why = "counts out of range";
  } else if ((static_cast<uint64_t>(geo.vertex_start) + geo.vertex_count) * geo.stride > geo.vertex_bytes) {
    why = "vertices past their buffer";
  } else if (!geo.unindexed &&
             (static_cast<uint64_t>(geo.index_start) + geo.index_count) * geo.index_size > geo.index_bytes) {
    why = "indices past their buffer";
  } else {
    return true;
  }
  return false;
}

float HalfFloat(uint32_t h) {
  const uint32_t sign = (h >> 15) & 1, exponent = (h >> 10) & 31, mantissa = h & 1023;
  float value = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
                              : std::ldexp(static_cast<float>(mantissa | 1024), static_cast<int>(exponent) - 25);
  if (exponent == 31) value = 0.0f;  // infinities and NaNs: none in texture coordinates
  return sign ? -value : value;
}

// Texture coordinates k of the vertex at `at` into u, v (0, 0 when the format has none).
void VertexUv(uint8_t* base, uint32_t at, const Geometry& geo, int k, float* u, float* v) {
  *u = *v = 0.0f;
  if (geo.uv[k] < 0 || static_cast<uint32_t>(geo.uv[k]) + (geo.uv_half[k] ? 4u : 8u) > geo.stride) return;
  const uint32_t where = at + static_cast<uint32_t>(geo.uv[k]);
  if (geo.uv_half[k]) {
    uint32_t word = GpuU32(base, where);
    if (geo.endian == 0) word = __builtin_bswap32(word);
    *u = HalfFloat(word >> 16);  // the first of the two in the word's high half (8-in-32 order)
    *v = HalfFloat(word & 0xFFFF);
  } else {
    *u = VertexFloat(base, where, geo.endian);
    *v = VertexFloat(base, where + 4, geo.endian);
  }
}

// side134: the vertex at `at`'s normal into out (false, and 0, 0, 0, when the format has none or one not read here).
// The arms' vertex shader (shader_C425E144C8047506) fetches theirs as FMT_2_10_10_10, signed: x in the low ten bits.
bool VertexNormal(uint8_t* base, uint32_t at, const Geometry& geo, float out[3]) {
  out[0] = out[1] = out[2] = 0.0f;
  if (geo.normal < 0) return false;
  const uint32_t where = at + static_cast<uint32_t>(geo.normal);
  const uint32_t format = geo.normal_type & 0x3F;
  if (format == kFormat32_32_32Float && static_cast<uint32_t>(geo.normal) + 12 <= geo.stride) {
    for (int k = 0; k < 3; ++k) out[k] = VertexFloat(base, where + 4 * k, geo.endian);
  } else if (format == kFormat2_10_10_10 && static_cast<uint32_t>(geo.normal) + 4 <= geo.stride) {
    uint32_t word = GpuU32(base, where);
    if (geo.endian == 0) word = __builtin_bswap32(word);
    const bool whole = (geo.normal_type & kTypeWhole) != 0;
    for (int k = 0; k < 3; ++k) {
      const uint32_t bits = (word >> (10 * k)) & 0x3FF;
      if (geo.normal_type & kTypeSigned) {
        const float value = static_cast<float>(static_cast<int32_t>(bits << 22) >> 22);
        out[k] = whole ? value : std::max(value / 511.0f, -1.0f);
      } else {
        out[k] = whole ? static_cast<float>(bits) : static_cast<float>(bits) / 1023.0f;
      }
    }
  } else {
    static std::mutex mutex;
    static std::vector<uint32_t> said;
    std::lock_guard<std::mutex> lock(mutex);
    if (said.size() < 8 && std::find(said.begin(), said.end(), geo.normal_type) == said.end()) {
      said.push_back(geo.normal_type);
      REXLOG_INFO("cod3: ngl side: a normal of type {:06X} (stride {}, at +{}) isn't read; the triangle's is used",
                  geo.normal_type, geo.stride, geo.normal);
    }
    return false;
  }
  const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
  if (!std::isfinite(length) || length < 0.1f || length > 2.0f) {
    out[0] = out[1] = out[2] = 0.0f;
    return false;
  }
  return true;
}

// =====================================================================================================================
// [rexglue-native thread2 helper frontband-nets] 2026-12-01 pt1: the game's primitive types (helpers/tess/TESS.md
// sections 3, 4, 13; helpers/frontband-nets/README.md part 2). The native take drew every surface's index list as a
// triangle list and left out every surface without an index buffer ("no vertex or index buffer"). The game draws a
// surface as its +0x64 says (xenos::PrimitiveType, 0x82141108 / 0x821410A0 pass it to the draw), with no index buffer
// when +0x58 (the second buffer slot's count) is 0, and, in a technique node whose one pass has +0x7C != -1 (the
// e_nano / e_nano_alpha nets and cloth, SP only), tessellated: each triangle a patch cut into factor^2 triangles,
// factor = the pass's +0x80 + 1, whose points its vertex shader 896D6676A06E3233 curves (instructions 18-54, below).
// Here each becomes a triangle list at mesh time (the shape is static: TESS.md section 4), so every frame and view
// draws it through the usual path. Types with no triangles (points, lines) and the rectangle / quad strip types are
// left out by name (counted), never drawn as wrong triangles; a value that isn't a known type keeps the old list.
namespace primtypes {
constexpr uint32_t kSurfacePrimitive = 0x64;
constexpr uint32_t kNodeTechnique = 0x1C, kTechniquePassCount = 0x08, kTechniquePasses = 0x0C;
constexpr uint32_t kPassTessellationMode = 0x7C, kPassTessellationLevel = 0x80;
constexpr uint32_t kTriangleList = 4, kTriangleFan = 5, kTriangleStrip = 6, kQuadList = 13, kTrianglePatch = 17;
constexpr uint32_t kMostSegments = 15;  // D3DTM_DISCRETE: level <= 14 (CoD2 360's own Direct3D strings, TESS.md 2)

struct Shape {
  bool honor = false;      // cod3_debug_ngl_side_prim_types
  uint32_t type = kTriangleList;
  bool tessellated = false;
  uint32_t mode = 0;       // the pass's +0x7C: 0 discrete, 1 continuous, 2 per edge
  float level = 0.0f;      // the pass's +0x80
  uint64_t Variant() const {  // what a mesh made from the same buffers depends on
    if (!honor) return 0;
    uint32_t level_bits;
    std::memcpy(&level_bits, &level, sizeof level_bits);
    return 1ull | uint64_t{type & 0xFF} << 1 | uint64_t{tessellated} << 9 | uint64_t{mode & 3} << 10 |
           uint64_t{level_bits} << 12;
  }
};

bool Honor() { return REXCVAR_GET(cod3_debug_ngl_side_prim_types); }

// A solid's shape: the surface's type and, for a technique node with one pass, that pass's tessellation
Shape Of(uint8_t* base, uint32_t node, uint32_t surface, bool technique_node) {
  Shape shape;
  shape.honor = Honor();
  if (!shape.honor) return shape;
  // an old class's node (cdWorld, cdDecal, cdSimple) is drawn by other game code: +0x64 is proven only for technique
  // nodes (0x82143F70 -> 0x82141108 / 0x821410A0), so an old class keeps its list (an unindexed one is still read)
  if (!technique_node) return shape;
  if (Pointer(surface) && Readable(surface + kSurfacePrimitive))
    shape.type = g::ReadU32(base, surface + kSurfacePrimitive);
  const uint32_t technique = g::ReadU32(base, node + kNodeTechnique);
  if (!Pointer(technique) || !Readable(technique + kTechniquePasses)) return shape;
  const uint32_t pass = g::ReadU32(base, technique + kTechniquePasses);
  if (g::ReadU32(base, technique + kTechniquePassCount) != 1 || !Pointer(pass) ||
      !Readable(pass + kPassTessellationLevel))
    return shape;
  const uint32_t mode = g::ReadU32(base, pass + kPassTessellationMode);
  if (mode == 0xFFFFFFFFu) return shape;  // 0x82143F70: -1, not tessellated
  shape.tessellated = true;
  shape.mode = mode;
  shape.level = g::ReadF32(base, pass + kPassTessellationLevel);
  return shape;
}

// The game's index list (or 0..n-1 without one), in the byte order that keeps every index inside the corners; a
// strip or fan may also hold the all-ones restart index. False: no order fits.
bool RawIndices(uint8_t* base, const Geometry& geo, bool restart_allowed, std::vector<uint32_t>& out) {
  out.resize(geo.index_count);
  if (geo.unindexed) {
    for (uint32_t i = 0; i < geo.index_count; ++i) out[i] = i;
    return true;
  }
  const uint32_t restart = geo.index_size == 4 ? 0xFFFFFFFFu : 0xFFFFu;
  for (int order = 0; order < 2; ++order) {
    bool fits = true;
    for (uint32_t i = 0; i < geo.index_count && fits; ++i) {
      const uint8_t* p = GpuPointer(base, geo.indices + (geo.index_start + i) * geo.index_size);
      uint32_t value;
      if (geo.index_size == 4) {
        value = order == 0 ? (uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3])
                           : (uint32_t{p[3]} << 24 | uint32_t{p[2]} << 16 | uint32_t{p[1]} << 8 | p[0]);
      } else {
        value = order == 0 ? (uint32_t{p[0]} << 8 | p[1]) : (uint32_t{p[1]} << 8 | p[0]);
      }
      fits = value < geo.vertex_count || (restart_allowed && value == restart);
      out[i] = value;
    }
    if (fits) return true;
  }
  return false;
}

// A strip, fan or quad list as a triangle list, as the GPU assembles them (Direct3D's order: a strip's odd triangles
// turned back, i i+2 i+1; a fan around its first corner; a quad 0 1 2, 0 2 3); a restart index starts a new strip or
// fan; triangles with a repeated corner (a strip's joins) are left out, as the GPU draws nothing for them.
void ToList(uint32_t type, const std::vector<uint32_t>& raw, uint32_t restart, std::vector<uint16_t>& list) {
  list.clear();
  auto add = [&list](uint32_t a, uint32_t b, uint32_t c) {
    if (a == b || b == c || a == c) return;
    list.push_back(static_cast<uint16_t>(a));
    list.push_back(static_cast<uint16_t>(b));
    list.push_back(static_cast<uint16_t>(c));
  };
  if (type == kQuadList) {
    for (size_t q = 0; q + 3 < raw.size(); q += 4) {
      add(raw[q], raw[q + 1], raw[q + 2]);
      add(raw[q], raw[q + 2], raw[q + 3]);
    }
    return;
  }
  if (type != kTriangleStrip && type != kTriangleFan) {  // a list (and a patch list: three corners a patch)
    for (size_t t = 0; t + 2 < raw.size(); t += 3) add(raw[t], raw[t + 1], raw[t + 2]);
    return;
  }
  size_t first = 0;  // the current strip's or fan's first index
  for (size_t i = 0; i <= raw.size(); ++i) {
    if (i < raw.size() && raw[i] != restart) continue;
    for (size_t k = first; k + 2 < i; ++k) {
      const size_t n = k - first;
      if (type == kTriangleFan) {
        add(raw[first], raw[k + 1], raw[k + 2]);
      } else if (n % 2 == 0) {
        add(raw[k], raw[k + 1], raw[k + 2]);
      } else {
        add(raw[k], raw[k + 2], raw[k + 1]);
      }
    }
    first = i + 1;
  }
}

// One point of the e_nano patch, as 896D6676A06E3233's instructions 18-54 and 68-69, 82-83 compute it (object space,
// before its c16-c18 placement): the corners' positions p, normals n and coordinates; the barycentrics b with b.z on
// corner 0 (r1.x), b.y on corner 1 (r1.y), b.x on corner 2 (r1.z), as the shader pairs them.
//   flat = the corners mixed by b; normal = normalize(the normals mixed by b);
//   q_k = flat + normal (normal . (p_k - flat)): flat moved along the normal to corner k's height;
//   a_k = q_k + normal ((p_k - q_k) . n_k / (1 + normal . n_k));
//   point = sum of a_k x b_k^2 / |b|^2; the point's normal is `normal` (its o2); its coordinates mixed by b (o5).
// The same operations in the shader's order, in floats (the GPU's precision; Xenos rsq of |x|, rcp).
struct Corner {
  float p[3], n[3], uv[2][2];
};
bool CurvedPoint(const Corner c[3], const float b3[3], float out[NGL_VK_CORNER_FLOATS], bool normals) {
  const float bz = b3[0], by = b3[1], bx = b3[2];  // corner 0, 1, 2
  float flat[3], mixed[3];
  for (int k = 0; k < 3; ++k) {
    flat[k] = c[2].p[k] * bx + (c[0].p[k] * bz + c[1].p[k] * by);
    mixed[k] = c[2].n[k] * bx + (c[0].n[k] * bz + c[1].n[k] * by);
  }
  auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const float inverse_length = 1.0f / std::sqrt(std::fabs(dot(mixed, mixed)));
  float normal[3];
  for (int k = 0; k < 3; ++k) normal[k] = mixed[k] * inverse_length;
  const float b_squared = bz * bz + bx * bx + by * by;  // dp3 r0.zxy (instruction 18)
  const float inverse_b = 1.0f / b_squared;
  const float weight[3] = {bz * bz * inverse_b, by * by * inverse_b, bx * bx * inverse_b};
  float a[3][3];
  for (int corner = 0; corner < 3; ++corner) {
    float away[3];
    for (int k = 0; k < 3; ++k) away[k] = c[corner].p[k] - flat[k];
    const float height = dot(normal, away);
    float q[3], to_corner[3];
    for (int k = 0; k < 3; ++k) {
      q[k] = normal[k] * height + flat[k];
      to_corner[k] = c[corner].p[k] - q[k];
    }
    const float lift = dot(to_corner, c[corner].n) * (1.0f / (1.0f + dot(normal, c[corner].n)));
    for (int k = 0; k < 3; ++k) a[corner][k] = lift * normal[k] + q[k];
  }
  for (int k = 0; k < 3; ++k) {
    out[k] = (weight[0] * a[0][k] + weight[1] * a[1][k]) + weight[2] * a[2][k];
    if (!std::isfinite(out[k])) return false;
  }
  for (int set = 0; set < 2; ++set) {
    for (int k = 0; k < 2; ++k)
      out[3 + 2 * set + k] = c[2].uv[set][k] * bx + c[1].uv[set][k] * by + c[0].uv[set][k] * bz;
  }
  const uint32_t white = 0xFFFFFFFFu;
  std::memcpy(&out[7], &white, 4);
  for (int k = 0; k < 3; ++k) out[8 + k] = normals ? normal[k] : 0.0f;  // side134's rule: 0 0 0 without normals
  return true;
}

// Every patch (three corners of the list) cut into segments^2 triangles on the even lattice of a discrete factor
// (every edge and the inside the same factor: the points are b = (i, j, segments - i - j) / segments), each point
// curved by CurvedPoint. The triangles keep the patch's turn. False (why) when a corner has no usable normal, a point
// isn't a number, or the result passes ngl_vk's 65,536 corners.
bool Tessellate(uint8_t* base, const Geometry& geo, const std::vector<uint32_t>& patches, uint32_t segments,
                bool normals, std::vector<float>& corners, std::vector<uint16_t>& list, std::string& why) {
  const uint32_t per_patch = (segments + 1) * (segments + 2) / 2;
  const uint64_t total = static_cast<uint64_t>(patches.size() / 3) * per_patch;
  if (total == 0 || total > 65536) {
    why = "pt1: tessellated mesh of " + std::to_string(total) + " corners (ngl_vk takes 1 to 65,536)";
    return false;
  }
  corners.assign(static_cast<size_t>(total) * NGL_VK_CORNER_FLOATS, 0.0f);
  list.clear();
  list.reserve(static_cast<size_t>(patches.size() / 3) * segments * segments * 3);
  uint32_t next = 0;
  std::vector<uint32_t> at((segments + 1) * (segments + 1));
  for (size_t patch = 0; patch + 2 < patches.size(); patch += 3) {
    Corner c[3];
    for (int k = 0; k < 3; ++k) {
      const uint32_t v = geo.vertices + (geo.vertex_start + patches[patch + k]) * geo.stride;
      for (int e = 0; e < 3; ++e)
        c[k].p[e] = VertexFloat(base, v + static_cast<uint32_t>(geo.position) + 4 * e, geo.endian);
      if (!VertexNormal(base, v, geo, c[k].n)) {
        why = "pt1: a tessellated patch's corner without a readable normal";
        return false;
      }
      VertexUv(base, v, geo, 0, &c[k].uv[0][0], &c[k].uv[0][1]);
      VertexUv(base, v, geo, 1, &c[k].uv[1][0], &c[k].uv[1][1]);
    }
    for (uint32_t i = 0; i <= segments; ++i) {      // corner 0's share i / segments
      for (uint32_t j = 0; i + j <= segments; ++j) {  // corner 1's share j / segments
        const float s = static_cast<float>(segments);
        const float b3[3] = {static_cast<float>(i) / s, static_cast<float>(j) / s,
                             static_cast<float>(segments - i - j) / s};
        if (!CurvedPoint(c, b3, &corners[static_cast<size_t>(next) * NGL_VK_CORNER_FLOATS], normals)) {
          why = "pt1: a tessellated point isn't a number";
          return false;
        }
        at[i * (segments + 1) + j] = next++;
      }
    }
    // (i, j) -> corner 0 x i + corner 1 x j + corner 2 x the rest: (1, 0), (0, 1), (0, 0) is the patch's own turn
    for (uint32_t i = 0; i < segments; ++i) {
      for (uint32_t j = 0; i + j < segments; ++j) {
        const auto V = [&](uint32_t a, uint32_t b) { return static_cast<uint16_t>(at[a * (segments + 1) + b]); };
        list.insert(list.end(), {V(i + 1, j), V(i, j + 1), V(i, j)});
        if (i + j + 1 < segments) list.insert(list.end(), {V(i + 1, j), V(i + 1, j + 1), V(i, j + 1)});
      }
    }
  }
  return true;
}

// The mesh's corners and triangle list for a shape (corners: the surface's own, read by MeshFor). False and why for a
// shape left out by name.
bool Build(uint8_t* base, const Geometry& geo, const Shape& shape, std::vector<float>& corners, bool normals,
           std::vector<uint16_t>& list, std::string& why) {
  if (shape.tessellated) {
    if (geo.blend_weights >= 0 || geo.blend_indices >= 0) {  // its corners would be moved per frame by count
      why = "pt1: a tessellated skinned surface (the game's e_nano is rigid)";
      return false;
    }
    if (shape.type != kTriangleList && shape.type != kTrianglePatch) {
      why = "pt1: tessellated primitive type " + std::to_string(shape.type) + " (the game: triangles only)";
      return false;
    }
    // discrete: the factor is the level + 1 (VGT_HOS_MAX_TESS_LEVEL); continuous at a whole level is the same lattice
    const float factor = shape.level + 1.0f;
    if (!(factor >= 1.0f && factor <= static_cast<float>(kMostSegments)) ||
        (shape.mode != 0 && factor != std::floor(factor)) || shape.mode > 1) {
      why = fmt::format("pt1: tessellation mode {} level {:g} not built", shape.mode, shape.level);
      return false;
    }
    std::vector<uint32_t> patches;
    if (!RawIndices(base, geo, false, patches)) {
      why = "indices past the vertices";
      return false;
    }
    return Tessellate(base, geo, patches, static_cast<uint32_t>(std::floor(factor)), normals, corners, list, why);
  }
  switch (shape.type) {
    case kTriangleList: case kTriangleFan: case kTriangleStrip: case kQuadList: break;
    case 1: case 2: case 3: case 8: case 12: case 14: case 17: case 18:
      why = "pt1: primitive type " + std::to_string(shape.type) + " (no triangles of its own natively)";
      return false;
    default: {  // not a type value: the field isn't proven for this surface; the old list, said once per value
      static std::mutex mutex;
      static std::vector<uint32_t> said;
      std::lock_guard<std::mutex> lock(mutex);
      if (said.size() < 8 && std::find(said.begin(), said.end(), shape.type) == said.end()) {
        said.push_back(shape.type);
        REXLOG_INFO("cod3: ngl side: pt1: surface +0x64 reads {:08X}, not a primitive type: drawn as a list",
                    shape.type);
      }
      if (geo.unindexed) {
        why = "no vertex or index buffer";
        return false;
      }
      Shape list_shape = shape;
      list_shape.type = kTriangleList;
      return Build(base, geo, list_shape, corners, normals, list, why);
    }
  }
  const bool joined = shape.type == kTriangleStrip || shape.type == kTriangleFan;
  std::vector<uint32_t> raw;
  if (!RawIndices(base, geo, joined, raw)) {
    why = "indices past the vertices";
    return false;
  }
  ToList(shape.type, raw, geo.index_size == 4 ? 0xFFFFFFFFu : 0xFFFFu, list);
  if (list.empty()) {
    why = "pt1: no triangles in its " + std::to_string(raw.size()) + " indices";
    return false;
  }
  return true;
}
}  // namespace primtypes

// side228: a surface's ngl_vk mesh and the counts it was made with (a new surface at the same place has others)
struct CachedMesh {
  uint32_t id = 0;  // 0: not drawable
  uint32_t vertex_count = 0, index_count = 0, stride = 0;
  uint64_t bytes_hash = 0;  // [rexglue-native thread2 2026-11-24] cod3_debug_ngl_side_mesh_stale: the vertices' hash when made
};
// [rexglue-native thread2 2026-11-24] cod3_debug_ngl_side_mesh_stale: FNV-1a of the first 16 KB of a surface's vertices
uint64_t VertexBytesHash(uint8_t* base, uint32_t at, uint32_t bytes) {
  uint64_t h = 1469598103934665603ull;
  const uint32_t n = std::min<uint32_t>(bytes, 16384u) & ~3u;
  for (uint32_t k = 0; k < n; k += 4) h = (h ^ GpuU32(base, at + k)) * 1099511628211ull;
  return h;
}
std::unordered_map<uint64_t, CachedMesh> g_meshes;  // (vertices, indices) -> ngl_vk mesh
std::unordered_map<uint64_t, CachedMesh> g_second_meshes;  // side195: the same for the terrain's second layer
// [native1201] 2026-12-01 H2b (review N9): the numbers of meshes made again at the same place (MeshFor, on the
// worker): given back at the next FreedApply (the main thread, the worker idle), not here mid-frame (ngl_vk.h: a mesh
// given back before its frame is drawn is left out of it)
std::mutex g_made_again_mutex;
std::vector<uint32_t> g_made_again_numbers;
uint64_t g_meshes_made_again = 0;  // side228: since the last log line
bool g_meshes_full = false;

// side195: a corner's weight for the terrain's second layer, the alpha of its color (FMT_8_8_8_8's w, the word's top
// byte as the GPU reads it), as a corner color (white, that alpha).
uint32_t SecondLayerWeight(uint8_t* base, uint32_t at, const Geometry& geo) {
  if (geo.color < 0 || static_cast<uint32_t>(geo.color) + 4 > geo.stride) return 0x00FFFFFFu;
  uint32_t word = GpuU32(base, at + static_cast<uint32_t>(geo.color));
  if (geo.endian == 0) word = __builtin_bswap32(word);
  return (word & 0xFF000000u) | 0x00FFFFFFu;
}

// The surface's mesh, made once; 0 (and why) when it can't be. side195: second_layer, the same corners with the
// terrain's second layer's coordinates in the base texture's place and its weight in the color's alpha.
// [acct2-bro] 2026-11-13 rn75a: geo_out, when given, gets the Geometry read here (SolidDraws read it a second time)
// pt1: shape (primtypes::Of), when given and honored: the mesh as the game's primitive type draws it
// [rexglue-native thread2 helper oldclasses] 2026-12-08: MeshFor's corners of a surface, split out of it unchanged, so that a draw
// that moves its texture coordinates every frame (oldclasses) starts from the very corners its cached mesh was made
// from. corners is resized here (a caller's reused vector keeps its room). False and why when not drawable.
bool FillMeshCorners(uint8_t* base, uint32_t surface, const Geometry& geo, bool second_layer, bool normals,
                     std::vector<float>& corners, uint32_t& n1_without, std::string& why) {
  float low[3], high[3];
  for (int k = 0; k < 3; ++k) {
    low[k] = g::ReadF32(base, surface + kSurfaceBoxLow + 4 * k);
    high[k] = g::ReadF32(base, surface + kSurfaceBoxHigh + 4 * k);
  }
  const float pad = 1.0f + 0.05f * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
  corners.assign(static_cast<size_t>(geo.vertex_count) * NGL_VK_CORNER_FLOATS, 0.0f);
  const uint32_t white = 0xFFFFFFFFu;
  for (uint32_t i = 0; i < geo.vertex_count; ++i) {
    const uint32_t at = geo.vertices + (geo.vertex_start + i) * geo.stride;
    float* c = &corners[static_cast<size_t>(i) * NGL_VK_CORNER_FLOATS];
    VertexUv(base, at, geo, second_layer ? 2 : 0, &c[3], &c[4]);
    VertexUv(base, at, geo, 1, &c[5], &c[6]);
    if (normals && !VertexNormal(base, at, geo, &c[8])) ++n1_without;  // side134 (0, 0, 0: the triangle's is used)
    for (int k = 0; k < 3; ++k) {
      c[k] = VertexFloat(base, at + static_cast<uint32_t>(geo.position) + 4 * k, geo.endian);
      if (!std::isfinite(c[k]) || (i < 16 && (c[k] < low[k] - pad || c[k] > high[k] + pad))) {
        why = "positions outside the box";
        return false;
      }
    }
    const uint32_t color = second_layer ? SecondLayerWeight(base, at, geo) : white;
    std::memcpy(&c[7], &color, 4);
  }
  return true;
}

uint32_t MeshFor(uint8_t* base, uint32_t surface, std::string& why, bool second_layer = false,
                 Geometry* geo_out = nullptr, const primtypes::Shape* shape = nullptr) {
  Geometry geo;
  const bool honor = shape && shape->honor && !second_layer;  // pt1 (the terrain's second layer: its lists as before)
  const bool read = ReadGeometry(base, surface, geo, why, honor);
  if (geo_out) *geo_out = geo;  // rn75a
  if (!read) return 0;
  if (second_layer && (geo.uv[2] < 0 || geo.color < 0)) {
    why = "no third texture coordinates or color for its second layer";
    return 0;
  }
  uint64_t key = static_cast<uint64_t>(geo.vertices + geo.vertex_start * geo.stride) << 32 |
                 (geo.indices + geo.index_start * geo.index_size);
  if (honor) key ^= (shape->Variant() ^ geo.vertex_count) * 0x9E3779B97F4A7C15ull;  // pt1: its own mesh per shape
  // the numbers given for the solids being made, each good while the surface has the same counts
  using FirstAnswers = SolidAnswers<struct MeshQuestion, uint64_t, CachedMesh>;
  using SecondAnswers = SolidAnswers<struct SecondMeshQuestion, uint64_t, CachedMesh>;
  const auto known_mesh = [&]() -> const CachedMesh* {
    const CachedMesh* known = second_layer ? SecondAnswers::Find(key) : FirstAnswers::Find(key);
    const bool same = known && known->vertex_count == geo.vertex_count && known->index_count == geo.index_count &&
                      known->stride == geo.stride;
    return same ? known : nullptr;
  };
  const auto keep_mesh = [&](const CachedMesh& mesh) {
    second_layer ? SecondAnswers::Keep(key, mesh) : FirstAnswers::Keep(key, mesh);
  };
  if (const CachedMesh* known = known_mesh()) return known->id;
  const RendererTurn turn;
  auto& meshes = second_layer ? g_second_meshes : g_meshes;
  const auto found = meshes.find(key);
  if (found != meshes.end()) {
    const CachedMesh& c = found->second;
    if (const int every = REXCVAR_GET(cod3_debug_ngl_side_mesh_stale); every > 0 && c.id && c.bytes_hash) {
      static std::atomic<uint64_t> uses{0}, changed{0};  // [rexglue-native thread2 2026-11-24]
      if (uses.fetch_add(1, std::memory_order_relaxed) % static_cast<uint64_t>(every) == 0) {
        const uint32_t at = geo.vertices + geo.vertex_start * geo.stride;
        if (VertexBytesHash(base, at, geo.vertex_count * geo.stride) != c.bytes_hash) {
          const uint64_t n = changed.fetch_add(1, std::memory_order_relaxed);
          if (n < 16 || n % 600 == 0)
            REXLOG_INFO("cod3: ngl side: thread2 mesh stale: surface {:08X} vertices {:08X} ({} x {}) changed since "
                        "made (mesh {}; {} so far)", surface, at, geo.vertex_count, geo.stride, c.id, n + 1);
        }
      }
    }
    // side228: the same counts, the same surface (without cod3_native_forget_level, always)
    if (!REXCVAR_GET(cod3_native_forget_level) ||
        (c.vertex_count == geo.vertex_count && c.index_count == geo.index_count && c.stride == geo.stride)) {
      if (!c.id) why = "left out before";
      if (c.id && REXCVAR_GET(cod3_debug_ngl_side_mesh_stale) <= 0) keep_mesh(c);
      return c.id;
    }
    ++g_meshes_made_again;  // the old ngl_vk mesh stays until the next ngl_vk_forget
    if (c.id) {  // [native1201] 2026-12-01 H2b (N9): its number given back at the next FreedApply
      std::lock_guard<std::mutex> lock(g_made_again_mutex);
      g_made_again_numbers.push_back(c.id);
    }
  }
  CachedMesh& cached = meshes[key];
  cached = CachedMesh{0, geo.vertex_count, geo.index_count, geo.stride};
  if (REXCVAR_GET(cod3_debug_ngl_side_mesh_stale) > 0)  // [rexglue-native thread2 2026-11-24]
    cached.bytes_hash = VertexBytesHash(base, geo.vertices + geo.vertex_start * geo.stride, geo.vertex_count * geo.stride);
  uint32_t& mesh = cached.id;
  std::vector<float> corners;
  const bool normals = REXCVAR_GET(cod3_debug_ngl_side_normals);
  uint32_t n1_without = 0;  // [rexglue-native thread2] 2026-12-01 tr8 n1: corners VertexNormal gave no normal
  if (!FillMeshCorners(base, surface, geo, second_layer, normals, corners, n1_without, why)) return 0;  // oldclasses
  if (honor) {  // pt1: the game's primitive type (and tessellation)
    std::vector<uint16_t> list;
    if (!primtypes::Build(base, geo, *shape, corners, normals, list, why)) return 0;
    const uint32_t corner_count = static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS);
    mesh = ngl_vk_mesh(corners.data(), corner_count, list.data(), static_cast<uint32_t>(list.size()));
    ++g_frame_made.meshes;
    if (!mesh) {
      why = "ngl_vk has no room";
      g_meshes_full = true;
      ++g_pool_tally.meshes_left_out;
    } else if (shape->tessellated || shape->type != primtypes::kTriangleList || geo.unindexed) {
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 32)
        REXLOG_INFO("cod3: ngl side: pt1: surface {:08X}: type {}{}{}: {} corners, {} indices -> {} corners, {} "
                    "triangles, mesh {}", surface, shape->type, geo.unindexed ? ", no index buffer" : "",
                    shape->tessellated ? fmt::format(", tessellated mode {} level {:g}", shape->mode, shape->level)
                                       : std::string(),
                    geo.vertex_count, geo.index_count, corner_count, list.size() / 3, mesh);
    }
    return mesh;
  }
  // the indices, in the byte order that keeps them all inside the vertices
  std::vector<uint16_t> indices(geo.index_count);
  for (int order = 0; order < 2; ++order) {
    bool fits = true;
    for (uint32_t i = 0; i < geo.index_count && fits; ++i) {
      const uint8_t* p = GpuPointer(base, geo.indices + (geo.index_start + i) * geo.index_size);
      uint32_t value;
      if (geo.index_size == 4) {
        value = order == 0 ? (uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3])
                           : (uint32_t{p[3]} << 24 | uint32_t{p[2]} << 16 | uint32_t{p[1]} << 8 | p[0]);
      } else {
        value = order == 0 ? (uint32_t{p[0]} << 8 | p[1]) : (uint32_t{p[1]} << 8 | p[0]);
      }
      fits = value < geo.vertex_count;
      indices[i] = static_cast<uint16_t>(value);
    }
    if (fits) {
      const uint32_t triangles = geo.index_count / 3 * 3;
      mesh = ngl_vk_mesh(corners.data(), geo.vertex_count, indices.data(), triangles);
      if (normals && tr8::n1::On()) {  // [rexglue-native thread2] 2026-12-01 tr8 n1: why its corners have none
        const uint32_t format = geo.normal_type & 0x3F;
        const bool no_element = geo.normal < 0;
        const bool unread = !no_element && format != kFormat32_32_32Float && format != kFormat2_10_10_10;
        tr8::n1::NoteMesh(mesh, geo.vertex_count, no_element ? n1_without : 0, unread ? n1_without : 0,
                          no_element || unread ? 0 : n1_without, geo.normal_type);
      }
      ++g_frame_made.meshes;  // [rexglue-native] 2026-11-09
      if (!mesh) {
        why = "ngl_vk has no room";
        g_meshes_full = true;
        // [acct2-bro] 2026-11-28 pools1128: only this mesh is left out (SolidDraws no longer skips every surface
        // while g_meshes_full; ForgetIfFull starts over); counted, the first one logged
        ++g_pool_tally.meshes_left_out;
        uint32_t used = 0, room = 0;
        ngl_vk_room(nullptr, nullptr, &used, &room);
        FirstRefusal("refusal: a native mesh didn't fit", std::to_string(geo.vertex_count) + " corners, " +
                     std::to_string(used) + " of " + std::to_string(room) + " in use");
      }
      return mesh;
    }
  }
  why = "indices past the vertices";
  return 0;
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
