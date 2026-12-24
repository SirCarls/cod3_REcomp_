// ngl_side/effect_corners.inc: part of ngl_side.cpp, which includes it before the effects' own part.
// Turns the corners of the game's smoke, dust and flash draws into ngl_vk's, as the game's vertex shaders do.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// What the game's effect shaders were told with one draw: their constants, as KeepEffectDraw read them.
struct EffectShading {
  float screen[16] = {};    // c0..c3: a corner's place on the screen
  float soft_rows[7][4] = {};  // c4..c7 (the view), c10 and c11 (its depth), c12 (x: how far the soft edge reaches)
  float fade[2] = {};       // c14.xy: the fade near the eye
  float tint[4] = {};       // c16
  float frame_size[2] = {1.0f, 1.0f};  // c17.xy of a flipbook: the size of one of its frames in the texture
  bool soft = false;        // drawn with the soft pair of shaders: fades near what is behind it
  bool reversed = false;    // its depth runs backward (near 1, far 0)
  bool lit = false;         // the lit pair of shaders: the light below reaches it
  float light_way[4] = {};  // c18
  float light_rows[3][4] = {};  // c20..c22: from the corner's normal to the light's space
  float light_color[3] = {};    // c24 x c19: red, green, blue
};

// Gives a thread another one's rounding for as long as it lives, so that both get the same numbers.
class SameRounding {
 public:
  explicit SameRounding(unsigned rounding) : before_(_mm_getcsr()) { _mm_setcsr(rounding); }
  ~SameRounding() { _mm_setcsr(before_); }
  SameRounding(const SameRounding&) = delete;
  SameRounding& operator=(const SameRounding&) = delete;

 private:
  const unsigned before_;
};

// The corners of one effect draw. The game's thread only copies the game's bytes here; the math is left to the
// drawing threads, which have the time for it.
class EffectCorners {
 public:
  EffectCorners(const uint8_t* corners, uint32_t quads, bool swapped, const EffectShading& shading)
      : quads_(quads), swapped_(swapped), shading_(shading), rounding_(_mm_getcsr()),
        bytes_(corners, corners + size_t{4 * EffectCornerReader::kBytes} * quads) {}

  // NGL_VK_CORNER_FLOATS a corner, four corners a quad; worked out at the first call. One thread at a time.
  const std::vector<float>& Made() {
    if (made_.empty()) Make();
    return made_;
  }

 private:
  static constexpr uint32_t kNormalWord = 4, kTextureWord = 7;  // of a corner; its place comes first

  void Make() {
    const SameRounding rounding(rounding_);
    made_.assign(static_cast<size_t>(4 * quads_) * NGL_VK_CORNER_FLOATS, 0.0f);
    EffectCornerReader corner(bytes_.data(), swapped_);
    for (uint32_t q = 0; q < quads_; ++q) {
      bool numbers = true;
      for (uint32_t c = 4 * q; c < 4 * q + 4; ++c) {
        corner.Read(c);
        float* out = &made_[static_cast<size_t>(c) * NGL_VK_CORNER_FLOATS];
        MakeCorner(corner, out);
        for (uint32_t k = 0; k < 5; ++k) numbers = numbers && std::isfinite(out[k]);
      }
      if (!numbers) {  // a quad with a corner that isn't a number: left as a point at the origin, drawing nothing
        const auto quad = made_.begin() + static_cast<std::ptrdiff_t>(4 * q) * NGL_VK_CORNER_FLOATS;
        std::fill(quad, quad + 4 * NGL_VK_CORNER_FLOATS, 0.0f);
      }
    }
  }

  void MakeCorner(const EffectCornerReader& corner, float* out) const {
    for (uint32_t k = 0; k < 3; ++k) out[k] = corner.Number(k);
    out[3] = corner.Number(kTextureWord) * shading_.frame_size[0];
    out[4] = out[6] = corner.Number(kTextureWord + 1) * shading_.frame_size[1];
    out[5] = shading_.soft ? SoftEdgeScale(out) : SoftScale(kNotFadedScaleRz);
    const uint32_t color = Color(corner, out);
    std::memcpy(&out[7], &color, 4);
  }

  static float Dot3(const float* row, const float* place) {
    return row[0] * place[0] + row[1] * place[1] + row[2] * place[2] + row[3];
  }
  static float Dot4(const float* row, const float* place) {
    return row[0] * place[0] + row[1] * place[1] + row[2] * place[2] + row[3] * place[3];
  }

  // side112: the soft edge's scale, in the lightmap u's place (ngl_vk's soft_depth): 1 / (the depth of the point c12.x
  // farther along the view - the corner's own).
  float SoftEdgeScale(const float* place) const {
    const auto& rows = shading_.soft_rows;
    const float view[4] = {Dot3(rows[0], place), Dot3(rows[1], place), Dot3(rows[2], place) + rows[6][0],
                           Dot3(rows[3], place)};
    const float own = Dot3(&shading_.screen[8], place) / Dot3(&shading_.screen[12], place);
    const float farther = Dot4(rows[4], view) / Dot4(rows[5], view);
    // side115: in the game's backward depth the farther point has the smaller depth, so the game's scale is negative;
    // turned over for ngl_vk (1 - depth) it changes sign.
    float scale = 1.0f / (farther - own);
    if (shading_.reversed) scale = -scale;
    // rz: with ngl_vk's own backward depth the effect's depth is WorldShare() x the game's (backward) or x (1 - the
    // game's) (forward), as EffectDraws draws it.
    if (ReversedDepth()) scale = 1.0f / (WorldShare() * (shading_.reversed ? own - farther : farther - own));
    // A scale that isn't positive (or a 1 / 0) isn't faded, rather than hidden.
    return std::isfinite(scale) && scale > 0.0f ? scale : SoftScale(kNotFadedScaleRz);
  }

  // side111: the corner's color (0xAARRGGBB) times c16, its alpha faded near the eye by saturate(w x c14.x + c14.y),
  // w its distance along the view; and for the lit pair (rn44t) the light on it.
  uint32_t Color(const EffectCornerReader& corner, const float* place) const {
    const float w = Dot3(&shading_.screen[12], place);
    float fade = w * shading_.fade[0] + shading_.fade[1];
    fade = std::isfinite(fade) ? std::min(std::max(fade, 0.0f), 1.0f) : 1.0f;
    const float* tint = shading_.tint;
    const float scale[4] = {tint[2], tint[1], tint[0], tint[3] * fade};  // blue, green, red, alpha (low byte first)
    float light[4] = {};  // blue, green, red; none for alpha
    if (shading_.lit) AddLight(corner, light);
    const uint32_t color = corner.Color();
    uint32_t tinted = 0;
    for (uint32_t k = 0; k < 4; ++k) {
      const float v =
          static_cast<float>((color >> (8 * k)) & 255u) * (std::isfinite(scale[k]) ? scale[k] : 1.0f) + light[k];
      tinted |= static_cast<uint32_t>(std::min(std::max(v, 0.0f), 255.0f) + 0.5f) << (8 * k);
    }
    return tinted;
  }

  void AddLight(const EffectCornerReader& corner, float* light) const {
    const float n[3] = {corner.Number(kNormalWord), corner.Number(kNormalWord + 1), corner.Number(kNormalWord + 2)};
    const auto& rows = shading_.light_rows;
    float facing = 0.0f;
    for (uint32_t i = 0; i < 4; ++i) {
      facing += (n[0] * rows[0][i] + n[1] * rows[1][i] + n[2] * rows[2][i]) * shading_.light_way[i];
    }
    facing = std::isfinite(facing) ? std::min(std::max(facing, 0.0f), 1.0f) : 0.0f;
    for (uint32_t k = 0; k < 3; ++k) {
      const float add = 255.0f * shading_.light_color[2 - k] * facing;
      light[k] = std::isfinite(add) ? add : 0.0f;
    }
  }

  const uint32_t quads_;
  const bool swapped_;
  const EffectShading shading_;
  const unsigned rounding_;  // the game's thread's MXCSR
  const std::vector<uint8_t> bytes_;  // as the game wrote them
  std::vector<float> made_;
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
