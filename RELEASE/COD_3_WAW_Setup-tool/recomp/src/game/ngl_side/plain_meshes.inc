// ngl_side/plain_meshes.inc: bullet tracers, lights' squares and beams, and polygons (namespace plain_mesh).
// Not compiled on its own: ngl_side.cpp includes it after 16_surface_corners.inc, whose corner readers it uses.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [clock-effects-audit] 2026-12-22: the game's plain meshes (cod3_native_plain_meshes). One small class of the game's
// (Render 0x820D4548, cod3mp 0x820E66A8) draws a strip of corners that the game makes anew for each view: a place, a
// texture coordinate and a color each, the texture times the color added to what is behind, in the strip's own place
// among its scene's blended draws. Drawn with it: the bullets' tracers (0x82435810, cod3mp 0x8244EB38), the polygons
// other code hands the renderer (0x8241F720, cod3mp 0x82437498), and a light's square and beam (0x82459100 and
// 0x824594D0, cod3mp 0x82473E48 and 0x82474220).
//
// Root cause of what was missing: this class was in none of the lists TakeList takes, so nothing drawn with it was
// seen in any view: one player's or each of two, three or four, in the campaign and in multiplayer.
//
// Right in every view and at every frame rate: the game builds each player's view as a scene of its own and makes that
// view's strips there, turned to that view's camera at that frame's time. They are read from that scene and drawn with
// its camera, in its part of the screen and in its order. Nothing here is timed, counted in frames or kept for later.
//
// The shimmer round a bullet: a tracer has a second, wider strip that writes only the picture's alpha, added by its
// alpha times its alpha. The heat haze, drawn last in every view of every frame, lays a wavering copy of the picture
// over it as strongly as that alpha says, so the air trembles round the bullet. ngl_vk keeps this alpha apart, in its
// heat mask, and adds to it in the same way (NGL_VK_BLEND_HEAT_MASK_ADD). The one difference: that mask has half the
// picture's width and height, the game's alpha all of it, so the edge of a shimmer is a pixel softer.
//
// Not drawn, each counted by its reason in the log: three states no caller was found to use, which are another blend,
// a depth bias, and a clamp in one direction only. The texture is filtered ngl_vk's own way, not by the material's
// two filter bits.
bool HeatHazeOn();  // (below, with the shaders' names)
namespace plain_mesh {

// What the game keeps for one strip's look (0x28 bytes in the list's own memory, filled by 0x820D3F28)
class Material {
 public:
  bool Read(uint8_t* base, uint32_t at) {
    if (!Pointer(at) || !Readable(at + kTexture) || !Readable(at + kOnlyAlpha)) return false;
    texture_ = g::ReadU32(base, at + kTexture);
    source_factor_ = g::ReadU32(base, at + kBlend) & 0xFF;
    blend_ = g::ReadU32(base, at + kBlend + 4);
    flags_ = g::ReadU32(base, at + kFlags);
    only_alpha_ = *g::At(base, at + kOnlyAlpha) != 0;
    return true;
  }

  uint32_t Texture() const { return texture_; }
  bool WritesOnlyAlpha() const { return only_alpha_; }
  // Behind + color x alpha: blending on, source factor "source alpha", destination factor "one", the two added
  bool AddsByItsAlpha() const {
    return (blend_ & kBlendOn) && source_factor_ == kSourceAlpha && blend_ >> 24 == kOne && !(blend_ & kOperation);
  }
  bool ClampsBothWays() const { return (flags_ & kClamps) == kClamps; }
  bool ClampsOneWay() const { return (flags_ & kClamps) && !ClampsBothWays(); }

 private:
  static constexpr uint32_t kTexture = 0x10, kBlend = 0x18, kFlags = 0x20, kOnlyAlpha = 0x24;  // offsets
  static constexpr uint32_t kBlendOn = 0x00800000, kOperation = 0x003F0000;  // in the blend's second word
  static constexpr uint32_t kSourceAlpha = 6, kOne = 1;                      // Xenos blend factors
  static constexpr uint32_t kClamps = 0x40 | 0x80;                           // u and v clamped at the edge

  uint32_t texture_ = 0, source_factor_ = 0, blend_ = 0, flags_ = 0;
  bool only_alpha_ = false;
};

// One strip's triangles, three corners each, in the form ngl_vk takes corners in
class Triangles {
 public:
  // False (why) when the strip can't be read as the game draws it
  bool Read(uint8_t* base, uint32_t section, std::string& why) {
    Geometry strip;
    if (!FindCorners(base, section, strip, why) || !FindOrder(base, section, strip, why)) return false;
    const uint32_t type = g::ReadU32(base, section + primtypes::kSurfacePrimitive);
    if (type != primtypes::kTriangleList && type != primtypes::kTriangleFan && type != primtypes::kTriangleStrip &&
        type != primtypes::kQuadList) {
      why = "primitive type " + std::to_string(type);
      return false;
    }
    if (!primtypes::RawIndices(base, strip, true, order_)) {
      why = "an index past its corners";
      return false;
    }
    primtypes::ToList(type, order_, strip.index_size == 4 ? 0xFFFFFFFFu : 0xFFFFu, triangles_);
    corners_.resize(triangles_.size() * NGL_VK_CORNER_FLOATS);
    for (size_t k = 0; k < triangles_.size(); ++k) {
      if (ReadCorner(base, strip, triangles_[k], &corners_[k * NGL_VK_CORNER_FLOATS])) continue;
      why = "a corner whose place isn't a number";
      return false;
    }
    return true;
  }

  const float* Corners() const { return corners_.data(); }
  uint32_t CornerCount() const { return static_cast<uint32_t>(triangles_.size()); }

 private:
  // Offsets in the section (made by 0x8214D270, drawn by 0x8213C9F8). Where a strip starts in the two shared buffers
  // is kept in bytes.
  static constexpr uint32_t kCornerBuffer = 0x40, kFirstCornerByte = 0x44, kCornerCount = 0x48, kCornerBytes = 0x4C;
  static constexpr uint32_t kIndexBuffer = 0x50, kFirstIndexByte = 0x54, kIndexCount = 0x58, kIndexBytes = 0x5C;
  static constexpr uint32_t kMostCorners = 65536;
  static constexpr float kFarthestPlace = 1.0e6f;  // far outside every level: such a corner was read wrong

  static bool FindCorners(uint8_t* base, uint32_t section, Geometry& strip, std::string& why) {
    const uint32_t buffer = g::ReadU32(base, section + kCornerBuffer);
    if (!Direct3DBufferHeader::IsReadable(buffer)) {
      why = "its corner buffer can't be read";
      return false;
    }
    const uint32_t place = g::ReadU32(base, buffer + kBufferFetch);  // a vertex fetch constant: 3 in the low two bits
    const uint32_t size = g::ReadU32(base, buffer + kBufferFetch + 4);
    const uint32_t first_byte = g::ReadU32(base, section + kFirstCornerByte);
    strip.vertices = GuestAddress(place & ~3u) + first_byte;
    strip.vertex_count = g::ReadU32(base, section + kCornerCount);
    strip.endian = size & 3;
    ReadFormat(base, section, strip);
    if ((place & 3) != 3 || !Physical(strip.vertices) || (strip.endian != 0 && strip.endian != 2)) {
      why = "its corners aren't in a buffer the GPU reads";
    } else if (strip.stride != g::ReadU32(base, section + kCornerBytes) || strip.stride < 12 || strip.stride > 256 ||
               (strip.stride & 3) || strip.position < 0 ||
               static_cast<uint32_t>(strip.position) + 12 > strip.stride) {
      why = "a corner format without a place of three floats";
    } else if (strip.vertex_count < 3 || strip.vertex_count > kMostCorners ||
               uint64_t{first_byte} + uint64_t{strip.vertex_count} * strip.stride >
                   uint64_t{(size >> 2) & 0xFFFFFF} * 4) {
      why = "its corners don't fit their buffer";
    } else {
      return true;
    }
    return false;
  }

  // Without indices the strip's corners are drawn one after another
  static bool FindOrder(uint8_t* base, uint32_t section, Geometry& strip, std::string& why) {
    strip.index_count = g::ReadU32(base, section + kIndexCount);
    if (strip.index_count == 0) {
      strip.unindexed = true;
      strip.index_count = strip.vertex_count;
      return true;
    }
    const uint32_t buffer = g::ReadU32(base, section + kIndexBuffer);
    if (!Direct3DBufferHeader::IsReadable(buffer)) {
      why = "its index buffer can't be read";
      return false;
    }
    const uint32_t first_byte = g::ReadU32(base, section + kFirstIndexByte);
    strip.indices = GuestAddress(g::ReadU32(base, buffer + kBufferFetch)) + first_byte;
    strip.index_bytes = g::ReadU32(base, buffer + kBufferFetch + 4);
    strip.index_size = g::ReadU32(base, section + kIndexBytes);
    if (!Physical(strip.indices) || (strip.index_size != 2 && strip.index_size != 4) ||
        strip.index_count > kMostCorners ||
        uint64_t{first_byte} + uint64_t{strip.index_count} * strip.index_size > strip.index_bytes) {
      why = "its indices don't fit their buffer";
      return false;
    }
    return true;
  }

  static bool ReadCorner(uint8_t* base, const Geometry& strip, uint32_t number, float* corner) {
    const uint32_t at = strip.vertices + number * strip.stride;
    std::fill(corner, corner + NGL_VK_CORNER_FLOATS, 0.0f);
    for (uint32_t axis = 0; axis < 3; ++axis) {
      corner[axis] = VertexFloat(base, at + static_cast<uint32_t>(strip.position) + 4 * axis, strip.endian);
      if (!(std::fabs(corner[axis]) <= kFarthestPlace)) return false;  // also when it isn't a number
    }
    VertexUv(base, at, strip, 0, &corner[3], &corner[4]);
    const uint32_t color = oldclasses::CornerColor(base, at, strip);
    std::memcpy(&corner[7], &color, sizeof color);
    return true;
  }

  // Kept between strips so that drawing them allocates nothing once the longest has been seen
  std::vector<uint32_t> order_;
  std::vector<uint16_t> triangles_;
  std::vector<float> corners_;
};

// ngl_vk draws a mesh's corner numbers over corners made for one frame. The strips come as whole triangles, so one
// mesh whose numbers are 0, 1, 2, 3, ... draws every one of them; it is made once a level.
class CornersInOrder {
 public:
  static constexpr uint32_t kMost = 6144;  // 2,048 triangles in one strip (a tracer has 6)

  static CornersInOrder& Shared() {
    static CornersInOrder mesh;
    return mesh;
  }
  uint32_t Mesh() {  // 0 when ngl_vk has no room for it
    const RendererTurn turn;  // several threads make a frame's solids; the first that asks makes the mesh
    if (mesh_ || refused_) return mesh_;
    const std::vector<float> corners(size_t{kMost} * NGL_VK_CORNER_FLOATS, 0.0f);
    std::vector<uint16_t> numbers(kMost);
    for (uint32_t k = 0; k < kMost; ++k) numbers[k] = static_cast<uint16_t>(k);
    mesh_ = ngl_vk_mesh(corners.data(), kMost, numbers.data(), kMost);
    refused_ = mesh_ == 0;
    return mesh_;
  }
  void Forget() {  // ngl_vk forgot its meshes (a new level)
    const RendererTurn turn;
    mesh_ = 0;
    refused_ = false;
  }

 private:
  uint32_t mesh_ = 0;
  bool refused_ = false;
};

// One plain mesh node of a scene's list
class PlainMesh {
 public:
  PlainMesh(uint8_t* base, uint32_t scene, uint32_t node)
      : base_(base), scene_(scene), object_(g::ReadU32(base, node + kNodeObject)),
        section_(g::ReadU32(base, node + kNodeSurface)), material_(g::ReadU32(base, node + kNodeMaterial)) {}

  // The whole draw but its camera and its part of the screen, which are the scene's. False (why): not drawn.
  bool FillDraw(ngl_vk_mesh_draw& draw, std::string& why) const {
    Material material;
    if (!material.Read(base_, material_)) {
      why = "its material can't be read";
    } else if (material.WritesOnlyAlpha() && !ShimmerShows(why)) {
      // (why says it)
    } else if (!material.AddsByItsAlpha()) {
      why = "a blend other than adding by its alpha";
    } else if (material.ClampsOneWay()) {
      why = "a texture clamped in one direction only";
    } else if (oldclasses::Param(base_, object_, kDepthBiasParameter, true) != 0) {
      why = "a depth bias";
    } else if (!FillPlace(draw)) {
      why = "its world matrix isn't sane";
    } else {
      return FillLook(material, draw, why) && FillTriangles(draw, why);
    }
    return false;
  }

 private:
#if defined(COD3_MP)
  static constexpr uint32_t kDepthBiasParameter = 0x82A8C1BC;  // the number the Render's depth bias goes by
  static constexpr uint32_t kDepthOfField = 0x82A8F7D4;
#else
  static constexpr uint32_t kDepthBiasParameter = 0x8290F2A8;
  static constexpr uint32_t kDepthOfField = 0x829128C4;
#endif

  // Whether a strip that writes only the picture's alpha has a use now. False (why): nothing would read that alpha.
  bool ShimmerShows(std::string& why) const {
    if (g::ReadU32(base_, kDepthOfField) != 0) {
      why = "a shimmer strip, which the game skips while depth of field is on";
    } else if (!HeatHazeOn()) {
      why = "a shimmer strip, and the heat haze is off";
    } else {
#if !defined(NGL_VK_BLEND_HEAT_MASK_ADD)
      why = "a shimmer strip, and this ngl_vk can't add to its heat mask";
#endif
    }
    return why.empty();
  }

  bool FillPlace(ngl_vk_mesh_draw& draw) const {
    for (uint32_t k = 0; k < 16; ++k) {
      draw.world[k] = g::ReadF32(base_, object_ + 4 * k);
      if (!std::isfinite(draw.world[k])) return false;
    }
    draw.world[3] = draw.world[7] = draw.world[11] = 0.0f;
    draw.world[15] = 1.0f;
    return true;
  }

  // The texture times the corners' color, once, added by its alpha; tested against depth but not written to it, seen
  // from both sides, not fogged (the draw's fog stays 0, as the game's two shaders read none)
  bool FillLook(const Material& material, ngl_vk_mesh_draw& draw, std::string& why) const {
    draw.texture = TextureNow(material.Texture());
    if (!draw.texture) {
      why = "its texture isn't drawable";
      return false;
    }
    draw.shading = NGL_VK_SHADE_VERTEX_COLOR;
    draw.light_once = 1;
    draw.alpha = NGL_VK_ALPHA_BLEND;
    draw.blend = NGL_VK_BLEND_ADD;
#if defined(NGL_VK_BLEND_HEAT_MASK_ADD)
    if (material.WritesOnlyAlpha()) {
      draw.blend = NGL_VK_BLEND_HEAT_MASK_ADD;
      draw.effect_layer = 1;  // (the heat mask is drawn with that layer)
    }
#endif
    draw.cull = NGL_VK_CULL_NONE;
#if defined(NGL_VK_DRAW_ADDRESS)
    draw.address = NGL_VK_ADDRESS_TAG | (material.ClampsBothWays() ? NGL_VK_ADDRESS_CLAMP : NGL_VK_ADDRESS_WRAP)
                                            << NGL_VK_ADDRESS_AT_TEXTURE;
#endif
    return true;
  }

  // An animated texture's picture is the one its own render parameter or its scene's texture frame names
  uint32_t TextureNow(uint32_t texture) const {
    if (!IsTexture(base_, texture)) return 0;
    if (g::ReadU32(base_, texture + kTextureFlags) & kTextureAnimated) {
      texture = LookFor(base_, texture, FrameFor(base_, scene_, object_).value);
    }
    return texture ? TextureFor(base_, texture) : 0;
  }

  bool FillTriangles(ngl_vk_mesh_draw& draw, std::string& why) const {
    thread_local Triangles triangles;
    if (!Readable(section_ + primtypes::kSurfacePrimitive)) {
      why = "its section can't be read";
      return false;
    }
    if (!triangles.Read(base_, section_, why)) return false;
    const uint32_t count = triangles.CornerCount();
    if (count == 0 || count > CornersInOrder::kMost) {
      why = count ? "more triangles than one strip may have" : "no triangle with three corners apart";
      return false;
    }
    draw.mesh = CornersInOrder::Shared().Mesh();
    draw.corners = draw.mesh ? caps::FrameCorners(triangles.Corners(), count) : 0;
    draw.index_count = count;
    if (!draw.corners) why = "no room for its corners";
    return draw.corners != 0;
  }

  uint8_t* base_;
  uint32_t scene_, object_, section_, material_;
};

// What became of the plain meshes, for the log (cod3_debug_ngl_side): the drawn ones by the player's part of the
// screen they were drawn in, so that a view without them shows, and the others by their reason. Several threads that
// make a frame's solids report to it.
class Tally {
 public:
  static Tally& Shared() {
    static Tally tally;
    return tally;
  }
  void Drew(const ngl_vk_mesh_draw& draw) {
    std::lock_guard<std::mutex> lock(mutex_);
    Part& part = parts_[{draw.scissor_y, draw.scissor_x}];
    ++part.nodes;
    part.triangles += draw.index_count / 3;
#if defined(NGL_VK_BLEND_HEAT_MASK_ADD)
    part.shimmers += draw.blend == NGL_VK_BLEND_HEAT_MASK_ADD;
#endif
  }
  void LeftOut(const std::string& why) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++left_out_[why];
  }
  void Write(uint64_t frame) {  // one line, then starts over
    std::lock_guard<std::mutex> lock(mutex_);
    std::string drawn, others;
    for (const auto& [place, part] : parts_) {
      drawn += (drawn.empty() ? "" : ", ") + std::string("at x ") + std::to_string(place.second) + " y " +
               std::to_string(place.first) + ": " + std::to_string(part.nodes) + " (" +
               std::to_string(part.triangles) + " triangles; " + std::to_string(part.shimmers) + " are shimmers)";
    }
    for (const auto& [why, count] : left_out_) {
      others += (others.empty() ? "" : ", ") + why + " x" + std::to_string(count);
    }
    REXLOG_INFO("cod3: ngl side: pm1 frame {}: plain meshes (tracers, lights' squares and beams, polygons) drawn {}; "
                "left out: {}", frame, drawn.empty() ? "none" : drawn, others.empty() ? "none" : others);
    parts_.clear();
    left_out_.clear();
  }

 private:
  struct Part {
    uint64_t nodes = 0, triangles = 0, shimmers = 0;  // shimmers: those of the nodes that go into the heat mask
  };
  std::mutex mutex_;
  std::map<std::pair<int32_t, int32_t>, Part> parts_;  // by the part's top and left
  std::map<std::string, uint64_t> left_out_;
};
}  // namespace plain_mesh

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
