// The block decoder and encoder: single blocks with known answers, and whole levels there and back.
#include <cmath>
#include <cstring>

#include "game/camo/block_decoder.h"
#include "game/camo/block_encoder.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

BlockPixels FlatBlock(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha) {
  BlockPixels pixels;
  for (auto& pixel : pixels) pixel = {red, green, blue, alpha};
  return pixels;
}

// The largest difference in any channel of any pixel.
int WorstDifference(const BlockPixels& a, const BlockPixels& b, int channels) {
  int worst = 0;
  for (int pixel = 0; pixel < 16; ++pixel)
    for (int c = 0; c < channels; ++c) worst = std::max(worst, std::abs(int(a[pixel][c]) - int(b[pixel][c])));
  return worst;
}

double RootMeanSquare(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  double sum = 0;
  for (size_t at = 0; at < a.size(); ++at) sum += double(int(a[at]) - int(b[at])) * (int(a[at]) - int(b[at]));
  return std::sqrt(sum / double(a.size()));
}

// A smooth made-up picture with a soft pattern, the kind of thing a camo's smaller levels hold.
std::vector<uint8_t> SmoothPicture(uint32_t width, uint32_t height) {
  std::vector<uint8_t> rgba(size_t(width) * height * 4);
  for (uint32_t y = 0; y < height; ++y)
    for (uint32_t x = 0; x < width; ++x) {
      uint8_t* pixel = &rgba[(size_t(y) * width + x) * 4];
      pixel[0] = uint8_t(128 + 100 * std::sin(x * 0.11) * std::cos(y * 0.07));
      pixel[1] = uint8_t(128 + 90 * std::sin((x + y) * 0.05));
      pixel[2] = uint8_t(60 + 50 * std::cos(y * 0.13));
      pixel[3] = 255;
    }
  return rgba;
}

}  // namespace

TEST_CASE(Bc1DecodesItsFourColours) {
  // red (31, 0, 0) and blue (0, 0, 31) as 5:6:5, first > second: four colours; pixels take entries 0, 1, 2, 3 in turn
  const uint8_t block[8] = {0x00, 0xF8, 0x1F, 0x00, 0xE4, 0xE4, 0xE4, 0xE4};
  BlockPixels pixels;
  BlockDecoder::DecodeBc1Colour(block, false, &pixels);
  CHECK(run, pixels[0] == (std::array<uint8_t, 4>{255, 0, 0, 255}));
  CHECK(run, pixels[1] == (std::array<uint8_t, 4>{0, 0, 255, 255}));
  CHECK(run, pixels[2] == (std::array<uint8_t, 4>{170, 0, 85, 255}));
  CHECK(run, pixels[3] == (std::array<uint8_t, 4>{85, 0, 170, 255}));
}

TEST_CASE(Bc1ThreeColourModeHasSeeThroughBlack) {
  // first <= second: three colours and see-through black as the fourth entry
  const uint8_t block[8] = {0x1F, 0x00, 0x00, 0xF8, 0xE4, 0xE4, 0xE4, 0xE4};
  BlockPixels pixels;
  BlockDecoder::DecodeBc1Colour(block, false, &pixels);
  CHECK(run, pixels[2] == (std::array<uint8_t, 4>{127, 0, 127, 255}));
  CHECK(run, pixels[3] == (std::array<uint8_t, 4>{0, 0, 0, 0}));
  BlockDecoder::DecodeBc1Colour(block, true, &pixels);   // inside BC2 and BC3 there is no such mode
  CHECK(run, pixels[3][3] == 255);
}

TEST_CASE(Bc7ReservedModeIsSeeThroughBlack) {
  uint8_t block[16] = {};
  BlockPixels pixels = FlatBlock(9, 9, 9, 9);
  BlockDecoder::DecodeBc7(block, &pixels);
  CHECK(run, pixels[0] == (std::array<uint8_t, 4>{0, 0, 0, 0}) && pixels[15] == pixels[0]);
}

TEST_CASE(EncodersKeepAFlatColour) {
  const BlockPixels flat = FlatBlock(200, 100, 50, 255);
  BlockPixels back;
  uint8_t block[16];
  BlockEncoder::EncodeBc1Colour(flat, block);
  BlockDecoder::DecodeBc1Colour(block, false, &back);
  CHECK(run, WorstDifference(flat, back, 3) <= 4);   // 5:6:5 can be off by up to 4 in red and blue
  CHECK(run, back[0][3] == 255);                     // never the see-through entry
  BlockEncoder::EncodeBc7(flat, block);
  BlockDecoder::DecodeBc7(block, &back);
  CHECK(run, WorstDifference(flat, back, 4) <= 1);
}

TEST_CASE(EncodersKeepBlackAndWhiteExactly) {
  for (int white_first = 0; white_first < 2; ++white_first) {   // both orders: BC7's first-pixel rule is used once
    BlockPixels two;
    for (int pixel = 0; pixel < 16; ++pixel) {
      const uint8_t shade = ((pixel < 8) == (white_first == 1)) ? 255 : 0;
      two[pixel] = {shade, shade, shade, 255};
    }
    BlockPixels back;
    uint8_t block[16];
    BlockEncoder::EncodeBc1Colour(two, block);
    BlockDecoder::DecodeBc1Colour(block, false, &back);
    CHECK(run, WorstDifference(two, back, 4) == 0);
    BlockEncoder::EncodeBc7(two, block);
    BlockDecoder::DecodeBc7(block, &back);
    // An end colour's four channels share their lowest bit. An opaque block keeps its alpha exact (255 needs the
    // bit set), so its colours can be one step of 255 off: black is stored as 1, 1, 1.
    CHECK(run, WorstDifference(two, back, 3) <= 1);
    for (const auto& pixel : back) CHECK(run, pixel[3] == 255);
    CHECK(run, (block[0] & 0x7F) == 0x40);            // six zero bits, then a one: mode 6
  }
}

TEST_CASE(AlphaBlocksKeepARamp) {
  BlockPixels ramp;
  for (int pixel = 0; pixel < 16; ++pixel) ramp[pixel] = {10, 20, 30, uint8_t(pixel * 17)};
  BlockPixels back = ramp;
  uint8_t block[8];
  BlockEncoder::EncodeBc3Alpha(ramp, block);
  BlockDecoder::DecodeBc3Alpha(block, &back);
  int worst = 0;
  for (int pixel = 0; pixel < 16; ++pixel) worst = std::max(worst, std::abs(int(ramp[pixel][3]) - int(back[pixel][3])));
  CHECK(run, worst <= 19);   // eight steps over 255: at most half a step (18.2) and rounding
  BlockEncoder::EncodeBc2Alpha(ramp, block);
  BlockDecoder::DecodeBc2Alpha(block, &back);
  for (int pixel = 0; pixel < 16; ++pixel) CHECK(run, back[pixel][3] == ramp[pixel][3]);   // multiples of 17
}

TEST_CASE(WholeLevelsGoThereAndBackClosely) {
  struct Case { PixelFormat format; double most_error; };
  // Measured on this picture: 3.2 for BC1 to BC3 and 2.5 for BC7, of 255 (38 and 40 dB). The bounds leave a little
  // room so a harmless change to the fit doesn't fail the test, and still catch a broken coder (tens of units).
  const Case cases[] = {{PixelFormat::Bc1, 4.0}, {PixelFormat::Bc2, 4.0}, {PixelFormat::Bc3, 4.0},
                        {PixelFormat::Bc7, 3.5}};
  for (const Case& one : cases) {
    const uint32_t width = 64, height = 32;
    const std::vector<uint8_t> picture = SmoothPicture(width, height);
    const std::vector<uint8_t> blocks = BlockEncoder::FromRgba(one.format, picture, width, height);
    CHECK(run, blocks.size() == LevelMath::BytesOfLevel(one.format, width, height));
    const std::vector<uint8_t> back = BlockDecoder::ToRgba(one.format, blocks, width, height);
    CHECK(run, back.size() == picture.size());
    CHECK(run, RootMeanSquare(picture, back) <= one.most_error);
  }
}

TEST_CASE(OddSizesKeepTheirEdges) {
  const uint32_t sizes[][2] = {{1, 1}, {2, 2}, {5, 3}, {7, 9}, {4, 1}};
  for (const auto& size : sizes) {
    for (PixelFormat format : {PixelFormat::Bc1, PixelFormat::Bc3, PixelFormat::Bc7}) {
      std::vector<uint8_t> flat(size_t(size[0]) * size[1] * 4);
      for (size_t at = 0; at < flat.size(); at += 4) flat[at] = 80, flat[at + 1] = 160, flat[at + 2] = 240, flat[at + 3] = 255;
      const std::vector<uint8_t> blocks = BlockEncoder::FromRgba(format, flat, size[0], size[1]);
      CHECK(run, blocks.size() == LevelMath::BytesOfLevel(format, size[0], size[1]));
      const std::vector<uint8_t> back = BlockDecoder::ToRgba(format, blocks, size[0], size[1]);
      CHECK(run, back.size() == flat.size() && RootMeanSquare(flat, back) <= 3.0);
    }
  }
}

TEST_CASE(NoisyBlocksNeverBreakTheCoders) {
  TestNumbers numbers(2026);
  for (int round = 0; round < 2000; ++round) {
    uint8_t block[16];
    for (uint8_t& byte : block) byte = numbers.Byte();
    BlockPixels pixels;
    BlockDecoder::DecodeBc7(block, &pixels);          // any 16 bytes decode to something
    uint8_t again[16];
    BlockEncoder::EncodeBc7(pixels, again);
    BlockPixels back;
    BlockDecoder::DecodeBc7(again, &back);
    CHECK(run, (again[0] & 0x7F) == 0x40);
    (void)back;
  }
}

}  // namespace cod3::camo::tests
