// ngl_side/records/game_texture.inc: class GameTexture, one of the game's texture objects in the PC's byte order.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

std::string InlineName(uint8_t* base, uint32_t at);

// An NGL texture: its Direct3D texture (+0x14) carries a texture fetch constant (type 2 in its low two bits).
// Only pointers into the physical views (where the heap and textures are, mapped whole) are followed, as a word that
// isn't a pointer could point anywhere.
bool IsTexture(uint8_t* base, uint32_t texture) {
  if (!Readable(texture)) return false;
  // [rexglue-native-mem] 2026-11-11: DataU32 for the texture objects (game data), not GpuU32
  const uint32_t d3d = DataU32(base, texture + kTextureDirect3D);  // side164 ([rexglue-native-mem] DataU32)
  return Readable(d3d) && (DataU32(base, d3d + kFetchConstant) & 3) == 2;  // [rexglue-native-mem]
}

// What the logs and the checks by name say about a texture. An address that holds no texture gives an empty one.
class GameTexture {
 public:
  GameTexture(uint8_t* base, uint32_t texture) : base_(base), address_(texture), exists_(IsTexture(base, texture)) {
    if (!exists_) return;
    width_ = DataU32(base, texture + kTextureWidth);
    height_ = DataU32(base, texture + kTextureHeight);
    flags_ = DataU32(base, texture + kTextureFlags);
    data_and_format_ = DataU32(base, DataU32(base, texture + kTextureDirect3D) + kFetchConstant + 4);
  }

  bool Exists() const { return exists_; }
  uint32_t Width() const { return width_; }
  uint32_t Height() const { return height_; }
  uint32_t Flags() const { return flags_; }
  uint32_t Format() const { return data_and_format_ & 0x3F; }
  uint32_t Page() const { return TexturePage(data_and_format_); }

  // Its own name in the level's data ("lm0001", "c_polinf_head1_c"), else `unnamed`
  std::string Name(const char* unnamed) const {
    const uint32_t name = exists_ ? g::ReadU32(base_, address_ + kTextureName) : 0;
    return Pointer(name) && Readable(name) ? InlineName(base_, name + 4) : std::string(unnamed);
  }

 private:
  uint8_t* const base_;
  const uint32_t address_;
  const bool exists_;
  uint32_t width_ = 0, height_ = 0, flags_ = 0, data_and_format_ = 0;
};

}  // namespace
}  // namespace cod3::ngl_side
