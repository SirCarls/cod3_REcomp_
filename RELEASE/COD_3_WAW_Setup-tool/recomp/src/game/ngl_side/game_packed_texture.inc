// ngl_side/game_packed_texture.inc: a game texture as the DXT blocks a PC's GPU reads itself, not unpacked.
// Not compiled on its own: ngl_side.cpp includes it after game_texture_reader.inc.
//
// Unpacked, a texture takes 4 bytes a texel: eight times DXT1's size, four times DXT3's and DXT5's. The processor had
// to unpack it, and the GPU had to read that much more for every pixel drawn.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK) && defined(NGL_VK_BLOCKS_BC1)

// Puts a stored texture's blocks in reading order and in the PC's byte order. Works on the copy it is given alone, so
// it can run on any thread; handing the levels to ngl_vk is the caller's.
class GamePackedTexture {
 public:
  // The memory the finished levels will take.
  static size_t BytesFor(const StoredTexture& stored) {
    size_t bytes = 0;
    for (const StoredLevel& level : stored.levels) bytes += LevelBytes(level, BlockBytes(stored.format));
    return bytes;
  }

  // False when the format isn't one of the DXT kinds or a block lies outside the copied bytes.
  bool Make(const StoredTexture& stored) {
    levels_.clear();
    clear_texels_ = 0;
    kind_ = KindOf(stored.format);
    if (!kind_ || stored.levels.empty()) return false;
    width_ = stored.levels[0].width;
    height_ = stored.levels[0].height;
    for (const StoredLevel& level : stored.levels) {
      levels_.emplace_back(LevelBytes(level, BlockBytes(stored.format)));
      if (!Untile(stored, level, levels_.back())) return false;
    }
    CountClearTexels();
    return true;
  }

  uint32_t kind() const { return kind_; }  // NGL_VK_BLOCKS_*
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  const std::vector<std::vector<uint8_t>>& levels() const { return levels_; }

  // HasCutOut's rule: at least one texel in 64 of the top level has alpha under one half.
  bool HasCutOut() const { return clear_texels_ * 64 >= static_cast<size_t>(width_) * height_; }

 private:
  static constexpr uint32_t kBlockSide = 4;  // texels

  static uint32_t KindOf(uint32_t format) {
    switch (format) {
      case 18:  // k_DXT1
      case 51:  // k_DXT1_AS_16_16_16_16
        return NGL_VK_BLOCKS_BC1;
      case 19:  // k_DXT2_3
      case 52:  // k_DXT2_3_AS_16_16_16_16
        return NGL_VK_BLOCKS_BC2;
      case 20:  // k_DXT4_5
      case 53:  // k_DXT4_5_AS_16_16_16_16
        return NGL_VK_BLOCKS_BC3;
      default:
        return 0;
    }
  }

  static uint32_t BlockBytes(uint32_t format) { return KindOf(format) == NGL_VK_BLOCKS_BC1 ? 8 : 16; }
  static uint32_t BlocksAcross(uint32_t texels) { return (texels + kBlockSide - 1) / kBlockSide; }
  static size_t LevelBytes(const StoredLevel& level, uint32_t block_bytes) {
    return static_cast<size_t>(BlocksAcross(level.width)) * BlocksAcross(level.height) * block_bytes;
  }

  static bool Untile(const StoredTexture& stored, const StoredLevel& level, std::vector<uint8_t>& blocks) {
    const uint32_t block_bytes = BlockBytes(stored.format);
    const uint32_t log2_bytes = Log2Ceil(block_bytes);
    const uint8_t* const surface = stored.bytes.data() + level.surface_at;
    uint8_t* out = blocks.data();
    for (uint32_t row = 0; row < BlocksAcross(level.height); ++row) {
      const int32_t y = static_cast<int32_t>(level.first_y + row);
      const int32_t tiled_row = stored.tiled ? TiledRow(y, static_cast<int32_t>(level.pitch_blocks), log2_bytes) : 0;
      for (uint32_t column = 0; column < BlocksAcross(level.width); ++column, out += block_bytes) {
        const int32_t x = static_cast<int32_t>(level.first_x + column);
        const size_t block = stored.tiled ? static_cast<size_t>(TiledOffset(x, y, log2_bytes, tiled_row)) >> log2_bytes
                                          : static_cast<size_t>(y) * level.pitch_blocks + static_cast<size_t>(x);
        if ((block + 1) * block_bytes > level.surface_bytes) return false;
        std::memcpy(out, surface + block * block_bytes, block_bytes);
        SwapBlock(out, block_bytes, stored.byte_order);
      }
    }
    return true;
  }

  // The top level's texels with alpha under one half.
  void CountClearTexels() {
    const uint32_t block_bytes = kind_ == NGL_VK_BLOCKS_BC1 ? 8 : 16;
    const uint8_t* block = levels_[0].data();
    for (uint32_t y = 0; y < height_; y += kBlockSide) {
      for (uint32_t x = 0; x < width_; x += kBlockSide, block += block_bytes) {
        clear_texels_ += ClearTexelsIn(block, std::min(kBlockSide, width_ - x), std::min(kBlockSide, height_ - y));
      }
    }
  }

  // Of the block's first `columns` x `rows` texels: a texture's right and bottom blocks can reach past its edge.
  uint32_t ClearTexelsIn(const uint8_t* block, uint32_t columns, uint32_t rows) const {
    if (kind_ == NGL_VK_BLOCKS_BC1 && !HasClearColor(block)) return 0;
    uint8_t texels[16][4];
    if (kind_ == NGL_VK_BLOCKS_BC3) DecodeChannelBlock(block, texels, 3);
    uint32_t clear = 0;
    for (uint32_t y = 0; y < rows; ++y) {
      for (uint32_t x = 0; x < columns; ++x) {
        const uint32_t texel = y * kBlockSide + x;
        if (kind_ == NGL_VK_BLOCKS_BC1) {
          clear += ((block[4 + y] >> (2 * x)) & 3) == 3;  // the clear color is the fourth
        } else if (kind_ == NGL_VK_BLOCKS_BC2) {
          clear += ((block[texel / 2] >> (4 * (texel & 1))) & 15) < 8;  // four bits of alpha
        } else {
          clear += texels[texel][3] < 128;
        }
      }
    }
    return clear;
  }

  // A DXT1 block whose first color isn't above its second has three colors and a clear one.
  static bool HasClearColor(const uint8_t* block) {
    return (block[0] | block[1] << 8) <= (block[2] | block[3] << 8);
  }

  uint32_t kind_ = 0;
  uint32_t width_ = 0, height_ = 0;  // the top level's, in texels
  std::vector<std::vector<uint8_t>> levels_;
  size_t clear_texels_ = 0;
};

#endif  // COD3_NGL_VK && NGL_VK_BLOCKS_BC1

}  // namespace
}  // namespace cod3::ngl_side
