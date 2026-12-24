// ngl_side/hd_pictures/hd_picture_recipe.inc: turns a pack's file into the picture the renderer is handed.
// Not compiled on its own: ngl_side.cpp includes it after texture_pack.inc.
//
// Everything here works on its own data and on files, never on the game's memory, so it runs on the loader's worker
// threads (game/texture_loading/).

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

bool HasCutOut(const std::vector<uint8_t>& bgra);  // 11_textures_and_cubes.inc
void CutLikeTheGame(std::vector<uint8_t>& top, std::vector<std::vector<uint8_t>>& levels, int cut);

// What is done to the alpha of a cut-out picture (leaves, nets, grass cards). It depends on how the texture is drawn.
struct AlphaRule {
  enum class Kind : uint8_t {
    kAsItIs,        // drawn blended, or with the game's own cut
    kKeepCoverage,  // drawn with the alpha test: the smaller levels keep the top level's share of solid texels
    kTreeCut,       // a tree's leaf map: scaled so that our cut passes the texels the game's passes
  };
  Kind kind = Kind::kAsItIs;
  int tree_cut = 0;

  bool operator==(const AlphaRule&) const = default;

  void Apply(std::vector<uint8_t>& top, std::vector<std::vector<uint8_t>>& levels) const {
    if (kind == Kind::kKeepCoverage) KeepCoverage(top, levels);
    if (kind == Kind::kTreeCut) CutLikeTheGame(top, levels, tree_cut);
  }
};

// Which HD picture: the texture it replaces, the order of its channels, and its alpha.
struct PictureName {
  uint64_t key = 0;
  uint32_t channel_order = 0;  // the fetch constant's swizzle
  AlphaRule alpha;

  bool operator==(const PictureName&) const = default;
};

// The alpha of the game's own picture, which its HD copy has to respect: a pack must not make a wall or a soldier
// see-through.
class OriginalAlpha {
 public:
  OriginalAlpha() = default;
  OriginalAlpha(const std::vector<uint8_t>& bgra, uint32_t width, uint32_t height)
      : width_(width), height_(height), cut_out_(HasCutOut(bgra)) {
    bool opaque = true;
    for (size_t at = 3; at < bgra.size() && opaque; at += 4) opaque = bgra[at] == 255;
    if (opaque) return;
    alpha_.reserve(bgra.size() / 4);
    for (size_t at = 3; at < bgra.size(); at += 4) alpha_.push_back(bgra[at]);
  }

  // It has see-through parts (HasCutOut).
  bool cut_out() const { return cut_out_; }

  // An opaque original's copy is opaque; otherwise each texel keeps at least the original's alpha.
  void Limit(std::vector<uint8_t>& bgra, uint32_t width, uint32_t height) const {
    for (uint32_t y = 0; y < height; ++y) {
      const size_t row = static_cast<size_t>(y) * height_ / height * width_;
      for (uint32_t x = 0; x < width; ++x) {
        uint8_t& alpha = bgra[(static_cast<size_t>(y) * width + x) * 4 + 3];
        alpha = alpha_.empty() ? 255 : std::max(alpha, alpha_[row + static_cast<size_t>(x) * width_ / width]);
      }
    }
  }

  uint64_t Bytes() const { return alpha_.size(); }

 private:
  uint32_t width_ = 0, height_ = 0;
  bool cut_out_ = false;
  std::vector<uint8_t> alpha_;  // empty: all of it opaque
};

// A pack's DDS file: its header checked, and the largest level that isn't too large for us found.
class PackPictureFile {
 public:
  // Throws std::runtime_error, with the reason, when the file can't be used.
  explicit PackPictureFile(const PackEntry& entry) : file_(entry.file, std::ios::binary), format_(entry.format) {
    static constexpr const char* kFourCc[3] = {"DXT1", "DXT3", "DXT5"};
    if (format_ < 18 || format_ > 20) throw std::runtime_error("format " + std::to_string(format_) + " not taken yet");
    if (!file_.read(reinterpret_cast<char*>(header_), sizeof header_)) throw std::runtime_error("can't read");
    if (std::memcmp(header_, "DDS ", 4) || Word(4) != 124 || Word(76) != 32 ||
        std::memcmp(header_ + 84, kFourCc[format_ - 18], 4))
      throw std::runtime_error("not a plain DDS of the original's format");
    FormatOf(format_, &blocks_);
    FindLevel();
  }

  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  uint64_t BlockBytes() const { return LevelBytes(width_, height_); }

  // The level found, as BGRA rows, with the texture's own order of channels.
  std::vector<uint8_t> Unpack(uint32_t channel_order) {
    std::vector<uint8_t> packed(BlockBytes());
    if (!file_.seekg(level_at_) ||
        !file_.read(reinterpret_cast<char*>(packed.data()), static_cast<std::streamsize>(packed.size())))
      throw std::runtime_error("shorter than its levels");
    std::vector<uint8_t> bgra(static_cast<size_t>(width_) * height_ * 4);
    const uint32_t across = (width_ + 3) / 4, down = (height_ + 3) / 4;
    DecodeSurfaceRows(packed.data(), packed.size(), blocks_, format_, 0, channel_order, false, across, 0, 0, width_,
                      height_, 0, down, bgra.data());
    return bgra;
  }

 private:
  static constexpr uint32_t kLargestSide = 2048;  // of a larger file a smaller level is taken

  uint32_t Word(int at) const {
    return uint32_t(header_[at]) | uint32_t(header_[at + 1]) << 8 | uint32_t(header_[at + 2]) << 16 |
           uint32_t(header_[at + 3]) << 24;
  }
  uint64_t LevelBytes(uint32_t width, uint32_t height) const {
    return static_cast<uint64_t>((width + 3) / 4) * ((height + 3) / 4) * blocks_.bytes;
  }

  void FindLevel() {
    width_ = Word(16);
    height_ = Word(12);
    const uint32_t levels = std::max(1u, Word(28));
    if (!width_ || !height_ || width_ > 16384 || height_ > 16384 || levels > 15)
      throw std::runtime_error("size out of range");
    level_at_ = sizeof header_;
    for (uint32_t level = 1; std::max(width_, height_) > kLargestSide && level < levels; ++level) {
      level_at_ += static_cast<std::streamoff>(LevelBytes(width_, height_));
      width_ = std::max(1u, width_ / 2);
      height_ = std::max(1u, height_ / 2);
    }
    if (std::max(width_, height_) > kLargestSide)
      throw std::runtime_error("larger than " + std::to_string(kLargestSide) + " without a smaller level");
  }

  std::ifstream file_;
  uint8_t header_[128];
  const uint32_t format_;
  Format blocks_{};
  uint32_t width_ = 0, height_ = 0;
  std::streamoff level_at_ = 0;
};

// All that is needed to make one HD picture. Its steps throw std::runtime_error when the pack's file can't be used.
struct HdPictureRecipe {
  const PackEntry* entry = nullptr;  // the pack's own, which stays
  PictureName name;
  OriginalAlpha original;

  texture_loading::TextureSizes Sizes() const {
    const PackPictureFile file(*entry);
    const uint64_t top = static_cast<uint64_t>(file.width()) * file.height() * 4;
    const uint64_t all_levels = top + top / 3;
    return {file.BlockBytes() + original.Bytes() + all_levels, all_levels};
  }

  // The smaller levels are made from the pack's picture, not taken from the file: its alpha has been changed by then.
  texture_loading::PreparedTexture Make(const texture_loading::StopSignal& stop) const {
    texture_loading::PreparedTexture picture;
    PackPictureFile file(*entry);
    picture.width = file.width();
    picture.height = file.height();
    std::vector<uint8_t> top = file.Unpack(name.channel_order);
    if (stop.Stopped()) throw std::runtime_error("no longer wanted");
    original.Limit(top, picture.width, picture.height);
    std::vector<std::vector<uint8_t>> smaller;
    BoxLevels(top, picture.width, picture.height, smaller);
    if (stop.Stopped()) throw std::runtime_error("no longer wanted");
    if (original.cut_out()) name.alpha.Apply(top, smaller);
    picture.levels.push_back(std::move(top));
    for (std::vector<uint8_t>& level : smaller) picture.levels.push_back(std::move(level));
    return picture;
  }
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
