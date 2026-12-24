// Writes a small set of made-up camos for a proof run in the real game: the largest sizes and every form a camo
// file can take, each with a pattern fine enough that a shrunk copy would look different from the full-size one.
//
//   make_proof_camos <folder>      writes <folder>/<id>.c3camo for each camo, and <folder>/index.tsv
//
// The game's log then says what the renderer was given for each ("<id> loaded: 4096 x 4096 as BC7 blocks, ...").
// Nothing here comes from a game: the pictures are stripes and dots worked out from a formula.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "camo_file_builder.h"
#include "game/camo/camo_file.h"
#include "game/camo/picture_preparer.h"
#include "game/camo/pixel_format.h"

namespace cod3::camo::tests {
namespace {

// Slanted stripes of two colours with a one-pixel grid over them. The stripes are a few pixels wide at any size, so
// halving the picture blurs them: a full-size copy and a shrunk one can be told apart on the gun.
class ProofPattern {
 public:
  struct Colour {
    uint8_t red, green, blue;
  };

  static std::vector<uint8_t> Stripes(uint32_t width, uint32_t height, Colour first, Colour second) {
    std::vector<uint8_t> rgba(size_t(width) * height * 4);
    for (uint32_t y = 0; y < height; ++y)
      for (uint32_t x = 0; x < width; ++x) {
        const bool on_grid = x % kGridStep == 0 || y % kGridStep == 0;
        const bool first_stripe = ((x + y) / kStripeWidth) % 2 == 0;
        const Colour colour = on_grid ? Colour{255, 255, 255} : first_stripe ? first : second;
        uint8_t* pixel = &rgba[(size_t(y) * width + x) * 4];
        pixel[0] = colour.red, pixel[1] = colour.green, pixel[2] = colour.blue, pixel[3] = 255;
      }
    return rgba;
  }

 private:
  static constexpr uint32_t kStripeWidth = 8, kGridStep = 64;
};

class ProofCamoSet {
 public:
  explicit ProofCamoSet(std::filesystem::path folder) : folder_(std::move(folder)) {}

  // False when a file could not be written.
  bool WriteAll() {
    std::filesystem::create_directories(folder_);
    bool written = true;
    written &= Write("camo_4096000000b7", "Proof 4096 BC7, one stored level", LargeBlocks(4096, PixelFormat::Bc7, 1));
    written &= Write("camo_4096000000aa", "Proof 4096 plain pixels", LargePlainPixels(4096));
    written &= Write("camo_8192000000b1", "Proof 8192 BC1, every level stored", LargeBlocks(8192, PixelFormat::Bc1, 14));
    written &= Write("camo_2048000000b3", "Proof 2048 BC3, one stored level", LargeBlocks(2048, PixelFormat::Bc3, 1));
    written &= Write("camo_1024f11b0006", "Proof flip book, 6 frames, crawling", CrawlingFlipBook());
    written &= Write("camo_0512c4a41000", "Proof 512 BC1, crawling", CrawlingSmall());
    return written && WriteIndex();
  }

 private:
  static CamoFileBuilder LargeBlocks(uint32_t side, PixelFormat format, uint32_t stored_levels) {
    CamoFileBuilder builder;
    builder.version = 3;
    builder.maps.push_back(TestPictures::MapOf(
        MapKind::Colour, format, ProofPattern::Stripes(side, side, {200, 60, 30}, {40, 150, 70}), side, side,
        stored_levels));
    return builder;
  }

  static CamoFileBuilder LargePlainPixels(uint32_t side) {
    CamoFileBuilder builder;
    builder.version = 3;
    builder.maps.push_back(TestPictures::MapOf(
        MapKind::Colour, PixelFormat::Rgba8, ProofPattern::Stripes(side, side, {60, 60, 220}, {210, 190, 60}), side,
        side, 1));
    return builder;
  }

  // Six frames, each a different pair of colours, four a second, sliding a third of its width a second.
  static CamoFileBuilder CrawlingFlipBook() {
    CamoFileBuilder builder;
    builder.version = 3;
    builder.frame_count = 6, builder.frames_per_second = 4.0f;
    builder.crawl_u = 0.3f, builder.crawl_v = 0.1f;
    for (uint32_t frame = 0; frame < builder.frame_count; ++frame) {
      const uint8_t shade = uint8_t(40 * frame + 30);
      TestMap map = TestPictures::MapOf(
          MapKind::Colour, PixelFormat::Bc7,
          ProofPattern::Stripes(1024, 1024, {shade, 90, uint8_t(255 - shade)}, {uint8_t(255 - shade), 200, shade}),
          1024, 1024, 11);
      map.frame = frame;
      builder.maps.push_back(std::move(map));
    }
    return builder;
  }

  static CamoFileBuilder CrawlingSmall() {
    CamoFileBuilder builder;
    builder.version = 1;
    builder.crawl_u = -0.2f, builder.crawl_v = 0.05f;
    builder.scale = 2.0f;
    builder.maps.push_back(TestPictures::MapOf(
        MapKind::Colour, PixelFormat::Bc1, ProofPattern::Stripes(512, 512, {230, 120, 20}, {30, 30, 30}), 512, 512, 10));
    return builder;
  }

  // A version 3 file carries its colour map's mean colour and the game believes it, so a proof camo must carry the
  // true one: the game's own function works it out from the pixels just made, over every frame.
  static bool CarryTrueMean(CamoFileBuilder* builder, std::string* why) {
    if (builder->version < 3) return true;
    const std::vector<uint8_t> bytes = builder->Bytes();
    CamoFile file;
    if (!file.Parse(bytes, why)) return false;
    double red = 0, green = 0, blue = 0;
    uint32_t frames = 0;
    for (const StoredMap& map : file.maps()) {
      if (map.kind != MapKind::Colour) continue;
      const MeanColour mean = PicturePreparer::MeanOf(map);
      red += mean.red, green += mean.green, blue += mean.blue;
      ++frames;
    }
    if (frames) builder->mean = {float(red / frames), float(green / frames), float(blue / frames)};
    return true;
  }

  bool Write(const std::string& id, const std::string& name, CamoFileBuilder builder) {
    std::string why;
    if (!CarryTrueMean(&builder, &why)) {
      std::fprintf(stderr, "%s would be refused by the game: %s\n", id.c_str(), why.c_str());
      return false;
    }
    const std::vector<uint8_t> bytes = builder.Bytes();
    // The file is read back the way the game reads it: a file the game would refuse is no proof of anything.
    CamoFile check;
    if (!check.Parse(bytes, &why)) {
      std::fprintf(stderr, "%s would be refused by the game: %s\n", id.c_str(), why.c_str());
      return false;
    }
    std::ofstream file(folder_ / (id + ".c3camo"), std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    index_ += id + "\t" + name + "\n";
    std::printf("%s  %.1f MB  %s\n", id.c_str(), double(bytes.size()) / (1024.0 * 1024.0), name.c_str());
    return bool(file);
  }

  bool WriteIndex() const {
    std::ofstream file(folder_ / "index.tsv", std::ios::binary);
    file << index_;
    return bool(file);
  }

  std::filesystem::path folder_;
  std::string index_;
};

}  // namespace
}  // namespace cod3::camo::tests

int main(int argument_count, char** arguments) {
  if (argument_count != 2) {
    std::fprintf(stderr, "use: make_proof_camos <folder to write the camo files into>\n");
    return 2;
  }
  return cod3::camo::tests::ProofCamoSet(arguments[1]).WriteAll() ? 0 : 1;
}
