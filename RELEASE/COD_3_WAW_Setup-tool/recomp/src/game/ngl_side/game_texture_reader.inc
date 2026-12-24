// ngl_side/game_texture_reader.inc: copies one of the game's textures out of the console's memory, as it is stored.
// Not compiled on its own: ngl_side.cpp includes it after 04_xenos_texture_decode.inc, whose tiling helpers it uses.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

// Where one level of a texture lies in StoredTexture::bytes. Several small levels can share a surface.
struct StoredLevel {
  size_t surface_at;              // the first byte of the surface that holds it
  size_t surface_bytes;           // how much of that surface there is
  uint32_t pitch_blocks;          // blocks in a row of the surface
  uint32_t first_x, first_y;      // the level's first block in the surface
  uint32_t width, height;         // texels
};

// A texture's own copy of its bytes, with what is needed to read them. Nothing in it points into the game's memory, so
// any thread can work on it.
struct StoredTexture {
  uint32_t format = 0;            // the console's number: 18 DXT1, 19 DXT3, 20 DXT5 (51 to 53 are the same blocks)
  uint32_t byte_order = 0;        // the fetch constant's: 0 as it is, 1 8 in 16, 2 8 in 32, 3 16 in 32
  bool tiled = false;
  std::vector<StoredLevel> levels;  // the largest first
  std::vector<uint8_t> bytes;
};

// Finds the levels of a DXT texture from its fetch constant and copies them. The places are those of DecodeFetch (the
// top level) and DecodeLevelsFetch (the smaller ones), which say how they were found.
class GameTextureReader {
 public:
  GameTextureReader(uint8_t* base, const uint32_t* fetch)
      : base_(base),
        tiled_((fetch[0] >> 31) != 0),
        pitch_(((fetch[0] >> 22) & 0x1FF) * 32),
        format_(fetch[1] & 0x3F),
        byte_order_((fetch[1] >> 6) & 3),
        top_address_(TexturePage(fetch[1])),
        width_((fetch[2] & 0x1FFF) + 1),
        height_(((fetch[2] >> 13) & 0x1FFF) + 1),
        channel_order_((fetch[3] >> 1) & 0xFFF),
        last_level_((fetch[4] >> 6) & 0xF),
        is_flat_(((fetch[5] >> 9) & 3) == kFlat),
        small_levels_share_(((fetch[5] >> 11) & 1) != 0),
        smaller_address_(TexturePage(fetch[5])),
        log2_width_(Log2Ceil(width_)),
        log2_height_(Log2Ceil(height_)),
        blocks_(BlocksOf(format_)) {}

  // Whether a PC's GPU reads the stored blocks as the console does: DXT1, DXT3 or DXT5, each channel in its own place.
  bool HasPlainBlocks() const {
    const bool is_dxt = (format_ >= 18 && format_ <= 20) || (format_ >= 51 && format_ <= 53);
    return is_dxt && is_flat_ && channel_order_ == kChannelsInPlace;
  }

  // Whether its blocks are DXT1, DXT3 or DXT5 of a flat texture, whatever the order of its channels.
  bool HasDxtBlocks() const { return format_ >= 18 && format_ <= 20 && is_flat_; }

  uint32_t channel_order() const { return channel_order_; }
  uint32_t top_address() const { return top_address_; }

  // The top level alone; false when it can't be read.
  bool ReadTop(StoredTexture& texture) const {
    texture = StoredTexture{};
    texture.format = format_;
    texture.byte_order = byte_order_;
    texture.tiled = tiled_;
    return blocks_.block && ReadTopLevel(texture);
  }

  // False when the top level can't be read. Smaller levels that can't be are left out, as DecodeLevelsFetch does.
  bool Read(StoredTexture& texture) const {
    if (!ReadTop(texture)) return false;
    const size_t top_bytes = texture.bytes.size();
    if (!ReadSmallerLevels(texture)) {
      texture.levels.resize(1);
      texture.bytes.resize(top_bytes);
    }
    return true;
  }

 private:
  static constexpr uint32_t kFlat = 1;                 // the fetch constant's dimension of a 2D texture
  static constexpr uint32_t kChannelsInPlace = 0x688;  // x, y, z, w (0, 1, 2, 3), three bits each

  struct Place {
    uint32_t x, y;
  };

  static Format BlocksOf(uint32_t format) {
    Format blocks{};
    FormatOf(format, &blocks);
    return blocks;
  }
  static uint32_t RoundTo32(uint32_t blocks) { return (blocks + 31) & ~31u; }
  uint32_t BlocksAcross(uint32_t texels) const { return (texels + blocks_.block - 1) / blocks_.block; }

  // The first block of a level in the surface the small levels share; step 0 is the first level in it.
  Place PlaceInShared(uint32_t step) const {
    const bool wide = log2_width_ > log2_height_;
    const uint32_t longer = std::max(log2_width_, log2_height_);
    uint32_t texels;
    bool across;
    if (step < 3) {
      texels = 16u >> step;
      across = !wide;
    } else {
      texels = (1u << (longer - FirstShared())) >> (step - 2);
      across = wide;
    }
    const uint32_t blocks = texels / blocks_.block;
    return across ? Place{blocks, 0} : Place{0, blocks};
  }

  // The first level whose shorter side is 16 texels or less.
  uint32_t FirstShared() const {
    const uint32_t shorter = std::min(log2_width_, log2_height_);
    return shorter > 4 ? shorter - 4 : 0;
  }

  bool TopIsShared() const { return small_levels_share_ && FirstShared() == 0; }

  // Copies a surface to the end of the texture's bytes; how many bytes of it there were.
  size_t CopySurface(StoredTexture& texture, uint32_t start, size_t from, size_t bytes) const {
    const size_t there = std::min(bytes, PhysicalRoom(static_cast<size_t>(start) + from));
    const uint8_t* source = GpuPointer(base_, GuestAddress(start)) + from;
    texture.bytes.insert(texture.bytes.end(), source, source + there);
    return there;
  }

  bool ReadTopLevel(StoredTexture& texture) const {
    const Place first = TopIsShared() ? PlaceInShared(0) : Place{0, 0};
    uint32_t pitch = std::max(pitch_ / blocks_.block, BlocksAcross(width_) + first.x);
    uint32_t rows = BlocksAcross(height_) + first.y;
    if (tiled_) {
      pitch = RoundTo32(pitch);
      rows = RoundTo32(rows);
    }
    const size_t bytes = static_cast<size_t>(pitch) * rows * blocks_.bytes;
    if (bytes > kMaxTextureBytes || top_address_ == 0) return false;
    const size_t there = CopySurface(texture, top_address_, 0, bytes);
    texture.levels.push_back({0, there, pitch, first.x, first.y, width_, height_});
    return true;
  }

  uint32_t SmallerLevelsStart() const {
    if (TopIsShared()) return top_address_;
    if (smaller_address_) return smaller_address_;
    return top_address_ + static_cast<uint32_t>(TiledBytes(0));
  }

  bool ReadSmallerLevels(StoredTexture& texture) const {
    if (!tiled_ || (width_ & (width_ - 1)) || (height_ & (height_ - 1))) return false;
    const uint32_t start = SmallerLevelsStart();
    size_t from = 0;                      // the next surface, counted from `start`
    StoredLevel surface{};                // the last one copied
    uint32_t surface_level = UINT32_MAX;  // and the first level in it
    for (uint32_t level = 1; level <= last_level_; ++level) {
      const bool shares = small_levels_share_ && level >= FirstShared();
      const uint32_t first_level = shares ? FirstShared() : level;
      if (first_level != surface_level) {
        const size_t bytes = TiledBytes(first_level);
        if (from + bytes > kMaxTextureBytes || !PhysicalRoom(static_cast<size_t>(start) + from)) return false;
        surface.surface_at = texture.bytes.size();
        surface.surface_bytes = CopySurface(texture, start, from, bytes);
        surface.pitch_blocks = RoundTo32(BlocksAcross(SideOf(width_, first_level)));
        surface_level = first_level;
        from += bytes;
      }
      const Place first = shares ? PlaceInShared(level - first_level) : Place{0, 0};
      texture.levels.push_back({surface.surface_at, surface.surface_bytes, surface.pitch_blocks, first.x, first.y,
                                SideOf(width_, level), SideOf(height_, level)});
    }
    return true;
  }

  static uint32_t SideOf(uint32_t side, uint32_t level) { return std::max(1u, side >> level); }

  // The bytes of a level's own tiled surface.
  size_t TiledBytes(uint32_t level) const {
    return static_cast<size_t>(RoundTo32(BlocksAcross(SideOf(width_, level)))) *
           RoundTo32(BlocksAcross(SideOf(height_, level))) * blocks_.bytes;
  }

  uint8_t* const base_;
  const bool tiled_;
  const uint32_t pitch_;  // texels
  const uint32_t format_;
  const uint32_t byte_order_;
  const uint32_t top_address_;
  const uint32_t width_, height_;
  const uint32_t channel_order_;
  const uint32_t last_level_;
  const bool is_flat_;
  const bool small_levels_share_;
  const uint32_t smaller_address_;  // of levels 1 and on; 0: right after the top level
  const uint32_t log2_width_, log2_height_;
  const Format blocks_;  // all 0: a format the decoder doesn't know
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
