#include "game/camo/block_encoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/camo/bc7_tables.h"

namespace cod3::camo {
namespace {

// The two pixels of a block that lie furthest apart along the main direction of its colours. `channels` is 3 for
// colour alone or 4 with alpha. The main direction is the strongest direction of the colours' spread (found by
// multiplying a start direction by the spread a few times, which turns it toward the strongest one).
class ColourLine {
 public:
  ColourLine(const BlockPixels& pixels, int channels) {
    float mean[4] = {};
    for (const auto& pixel : pixels)
      for (int c = 0; c < channels; ++c) mean[c] += pixel[c];
    for (int c = 0; c < channels; ++c) mean[c] /= 16.0f;

    float spread[4][4] = {};
    for (const auto& pixel : pixels)
      for (int a = 0; a < channels; ++a)
        for (int b = 0; b < channels; ++b) spread[a][b] += (pixel[a] - mean[a]) * (pixel[b] - mean[b]);

    float direction[4] = {};
    for (int c = 0; c < channels; ++c) direction[c] = spread[c][c];  // start: each channel's own spread
    for (int turn = 0; turn < kTurns; ++turn) {
      float next[4] = {};
      float longest = 0.0f;
      for (int a = 0; a < channels; ++a) {
        for (int b = 0; b < channels; ++b) next[a] += spread[a][b] * direction[b];
        longest = std::max(longest, std::fabs(next[a]));
      }
      if (longest <= 0.0f) break;  // every pixel the same colour: any direction will do
      for (int c = 0; c < channels; ++c) direction[c] = next[c] / longest;
    }

    float least = 0.0f, most = 0.0f;
    for (int pixel = 0; pixel < 16; ++pixel) {
      float along = 0.0f;
      for (int c = 0; c < channels; ++c) along += (pixels[pixel][c] - mean[c]) * direction[c];
      if (pixel == 0 || along < least) least = along, low_pixel_ = pixel;
      if (pixel == 0 || along > most) most = along, high_pixel_ = pixel;
    }
  }

  int low_pixel() const { return low_pixel_; }
  int high_pixel() const { return high_pixel_; }

 private:
  static constexpr int kTurns = 6;  // the direction settles in a few turns; more changes nothing visible
  int low_pixel_ = 0, high_pixel_ = 0;
};

uint16_t To565(const uint8_t* rgb) {
  const uint32_t red = (rgb[0] * 31 + 127) / 255, green = (rgb[1] * 63 + 127) / 255, blue = (rgb[2] * 31 + 127) / 255;
  return uint16_t(red << 11 | green << 5 | blue);
}

void From565(uint16_t packed, uint8_t* rgb) {
  rgb[0] = uint8_t(((packed >> 11) & 31) * 255 / 31);
  rgb[1] = uint8_t(((packed >> 5) & 63) * 255 / 63);
  rgb[2] = uint8_t((packed & 31) * 255 / 31);
}

// Writes `count` bits of `value` into a block, lowest bit first, starting at bit `*position`.
void PutBits(uint8_t* block, uint32_t* position, uint32_t value, uint32_t count) {
  for (uint32_t bit = 0; bit < count; ++bit, ++*position)
    if ((value >> bit) & 1) block[*position / 8] |= uint8_t(1u << (*position % 8));
}

// The two end colours that fit a block best once each pixel's share of the second end is known (least squares).
// The first fit of a block takes its two most different pixels as ends; refitting the ends to the shares that
// follow brings the block's colours, and with them its mean colour, closer to the pixels'.
class EndColourFit {
 public:
  // shares[pixel]: how much of the second end that pixel takes, 0 to 1.
  EndColourFit(const BlockPixels& pixels, const float* shares, int channels) {
    float first_first = 0, first_second = 0, second_second = 0;   // sums over the pixels of the shares' products
    float first_colour[4] = {}, second_colour[4] = {};
    for (int pixel = 0; pixel < 16; ++pixel) {
      const float second = shares[pixel], first = 1.0f - second;
      first_first += first * first, first_second += first * second, second_second += second * second;
      for (int c = 0; c < channels; ++c) {
        first_colour[c] += first * pixels[pixel][c];
        second_colour[c] += second * pixels[pixel][c];
      }
    }
    const float determinant = first_first * second_second - first_second * first_second;
    found_ = determinant > kSmallestDeterminant;   // (every pixel with the same share: nothing to solve)
    if (!found_) return;
    for (int c = 0; c < channels; ++c) {
      first_[c] = Rounded((first_colour[c] * second_second - second_colour[c] * first_second) / determinant);
      second_[c] = Rounded((second_colour[c] * first_first - first_colour[c] * first_second) / determinant);
    }
    for (int c = channels; c < 4; ++c) first_[c] = second_[c] = 255;
  }

  bool found() const { return found_; }
  const uint8_t* first() const { return first_; }
  const uint8_t* second() const { return second_; }

 private:
  static constexpr float kSmallestDeterminant = 1e-3f;
  static uint8_t Rounded(float value) { return uint8_t(std::clamp(std::lround(value), 0L, 255L)); }
  bool found_ = false;
  uint8_t first_[4] = {}, second_[4] = {};
};

// A BC1 colour block being built: two end colours of 5, 6 and 5 bits, the two colours between them, and the entry
// each pixel takes. The first end is kept larger than the second, which tells a BC1 reader "four colours".
class Bc1ColourBlock {
 public:
  Bc1ColourBlock(const uint8_t* one_end, const uint8_t* other_end, const BlockPixels& pixels) {
    first_ = To565(one_end), second_ = To565(other_end);
    if (first_ < second_) std::swap(first_, second_);
    uint8_t entries[4][3];
    From565(first_, entries[0]);
    From565(second_, entries[1]);
    for (int c = 0; c < 3; ++c) {
      entries[2][c] = uint8_t((2 * entries[0][c] + entries[1][c]) / 3);
      entries[3][c] = uint8_t((entries[0][c] + 2 * entries[1][c]) / 3);
    }
    for (int pixel = 0; pixel < 16; ++pixel) {
      int best = 0, best_distance = -1;
      // equal ends: every pixel takes the first entry, which is the colour itself
      for (int entry = 0; entry < (first_ == second_ ? 1 : 4); ++entry) {
        int distance = 0;
        for (int c = 0; c < 3; ++c) {
          const int difference = int(pixels[pixel][c]) - int(entries[entry][c]);
          distance += difference * difference;
        }
        if (best_distance < 0 || distance < best_distance) best = entry, best_distance = distance;
      }
      choices_ |= uint32_t(best) << (2 * pixel);
      error_ += best_distance;
    }
  }

  int error() const { return error_; }
  // How much of the second end each pixel takes: the entries are the first end, the second, and a third and two
  // thirds of the way from the first to the second.
  void Shares(float* shares) const {
    static constexpr float kShareOfEntry[4] = {0.0f, 1.0f, 1.0f / 3.0f, 2.0f / 3.0f};
    for (int pixel = 0; pixel < 16; ++pixel) shares[pixel] = kShareOfEntry[(choices_ >> (2 * pixel)) & 3];
  }
  void Write(uint8_t* block) const {
    block[0] = uint8_t(first_), block[1] = uint8_t(first_ >> 8);
    block[2] = uint8_t(second_), block[3] = uint8_t(second_ >> 8);
    for (int byte = 0; byte < 4; ++byte) block[4 + byte] = uint8_t(choices_ >> (8 * byte));
  }

 private:
  uint16_t first_ = 0, second_ = 0;
  uint32_t choices_ = 0;
  int error_ = 0;
};

// One end colour of a BC7 mode 6 block: four channels of 7 bits that share one extra low bit.
struct Mode6End {
  uint32_t high_bits[4] = {};  // 7 bits a channel
  uint32_t low_bit = 0;
  uint32_t Channel(int c) const { return high_bits[c] << 1 | low_bit; }

  // The nearest end colour to `wanted` that the block can store: the better of the two choices of the shared bit.
  // In a block with no see-through pixel the shared bit is always 1: only then is the stored alpha exactly 255, so
  // an opaque picture stays opaque (its colours are then at most one step of 255 off).
  static Mode6End Nearest(const uint8_t* wanted, bool block_is_opaque) {
    Mode6End best;
    int best_error = -1;
    for (uint32_t low_bit = block_is_opaque ? 1 : 0; low_bit < 2; ++low_bit) {
      Mode6End tried;
      tried.low_bit = low_bit;
      int error = 0;
      for (int c = 0; c < 4; ++c) {
        const int high = std::clamp((int(wanted[c]) - int(low_bit) + 1) / 2, 0, 127);
        tried.high_bits[c] = uint32_t(high);
        const int difference = int(tried.Channel(c)) - int(wanted[c]);
        error += difference * difference;
      }
      if (best_error < 0 || error < best_error) best = tried, best_error = error;
    }
    return best;
  }
};

// A BC7 mode 6 block being built: one pair of end colours for the whole block and a 4-bit step for every pixel.
class Mode6Block {
 public:
  Mode6Block(const uint8_t* from, const uint8_t* to, const BlockPixels& pixels) {
    const bool opaque = std::all_of(pixels.begin(), pixels.end(), [](const auto& pixel) { return pixel[3] == 255; });
    from_ = Mode6End::Nearest(from, opaque), to_ = Mode6End::Nearest(to, opaque);
    uint8_t entries[16][4];
    for (int entry = 0; entry < 16; ++entry) {
      const uint32_t weight = bc7::kWeights4[entry];
      for (int c = 0; c < 4; ++c)
        entries[entry][c] = uint8_t(((64 - weight) * from_.Channel(c) + weight * to_.Channel(c) + 32) >> 6);
    }
    for (int pixel = 0; pixel < 16; ++pixel) {
      int best = 0, best_distance = -1;
      for (int entry = 0; entry < 16; ++entry) {
        int distance = 0;
        for (int c = 0; c < 4; ++c) {
          const int difference = int(pixels[pixel][c]) - int(entries[entry][c]);
          distance += difference * difference;
        }
        if (best_distance < 0 || distance < best_distance) best = entry, best_distance = distance;
      }
      steps_[pixel] = uint32_t(best);
      error_ += best_distance;
    }
  }

  int error() const { return error_; }
  void Shares(float* shares) const {
    for (int pixel = 0; pixel < 16; ++pixel) shares[pixel] = float(bc7::kWeights4[steps_[pixel]]) / 64.0f;
  }
  // The first pixel's step is stored one bit short, so its top bit must be 0: when it is not, the two ends change
  // places and every step is counted from the other end.
  void Write(uint8_t* block) const {
    Mode6End from = from_, to = to_;
    uint32_t steps[16];
    for (int pixel = 0; pixel < 16; ++pixel) steps[pixel] = steps_[pixel];
    if (steps[0] >= 8) {
      std::swap(from, to);
      for (uint32_t& step : steps) step = 15 - step;
    }
    std::memset(block, 0, 16);
    uint32_t position = 0;
    PutBits(block, &position, 1u << 6, 7);  // six zero bits, then a one: mode 6
    for (int c = 0; c < 4; ++c) {
      PutBits(block, &position, from.high_bits[c], 7);
      PutBits(block, &position, to.high_bits[c], 7);
    }
    PutBits(block, &position, from.low_bit, 1);
    PutBits(block, &position, to.low_bit, 1);
    PutBits(block, &position, steps[0], 3);
    for (int pixel = 1; pixel < 16; ++pixel) PutBits(block, &position, steps[pixel], 4);
  }

 private:
  Mode6End from_, to_;
  uint32_t steps_[16] = {};
  int error_ = 0;
};

}  // namespace

void BlockEncoder::EncodeBc1Colour(const BlockPixels& pixels, uint8_t* block) {
  const ColourLine line(pixels, 3);
  Bc1ColourBlock best(pixels[line.high_pixel()].data(), pixels[line.low_pixel()].data(), pixels);
  float shares[16];
  best.Shares(shares);
  const EndColourFit fit(pixels, shares, 3);
  if (fit.found()) {
    const Bc1ColourBlock refitted(fit.first(), fit.second(), pixels);
    if (refitted.error() < best.error()) best = refitted;
  }
  best.Write(block);
}

void BlockEncoder::EncodeBc2Alpha(const BlockPixels& pixels, uint8_t* block) {
  std::memset(block, 0, 8);
  for (int pixel = 0; pixel < 16; ++pixel) {
    const uint32_t four_bits = (pixels[pixel][3] * 15u + 127u) / 255u;
    block[pixel / 2] |= uint8_t(four_bits << (4 * (pixel & 1)));
  }
}

void BlockEncoder::EncodeBc3Alpha(const BlockPixels& pixels, uint8_t* block) {
  uint8_t most = 0, least = 255;
  for (const auto& pixel : pixels) most = std::max(most, pixel[3]), least = std::min(least, pixel[3]);
  uint8_t steps[8] = {most, least};  // most > least means "eight steps" to a BC3 reader
  for (int step = 1; step < 7; ++step) steps[step + 1] = uint8_t(((7 - step) * most + step * least) / 7);
  uint64_t choices = 0;
  if (most != least) {  // equal ends: every pixel takes the first
    for (int pixel = 0; pixel < 16; ++pixel) {
      int best = 0, best_distance = 256;
      for (int entry = 0; entry < 8; ++entry) {
        const int distance = std::abs(int(pixels[pixel][3]) - int(steps[entry]));
        if (distance < best_distance) best = entry, best_distance = distance;
      }
      choices |= uint64_t(best) << (3 * pixel);
    }
  }
  block[0] = most, block[1] = least;
  for (int byte = 0; byte < 6; ++byte) block[2 + byte] = uint8_t(choices >> (8 * byte));
}

void BlockEncoder::EncodeBc7(const BlockPixels& pixels, uint8_t* block) {
  const ColourLine line(pixels, 4);
  Mode6Block best(pixels[line.low_pixel()].data(), pixels[line.high_pixel()].data(), pixels);
  float shares[16];
  best.Shares(shares);
  const EndColourFit fit(pixels, shares, 4);
  if (fit.found()) {
    const Mode6Block refitted(fit.first(), fit.second(), pixels);
    if (refitted.error() < best.error()) best = refitted;
  }
  best.Write(block);
}

std::vector<uint8_t> BlockEncoder::FromRgba(PixelFormat format, std::span<const uint8_t> rgba, uint32_t width,
                                            uint32_t height) {
  const uint32_t blocks_wide = (width + 3) / 4, blocks_high = (height + 3) / 4;
  const uint32_t block_bytes = LevelMath::BlockBytes(format);
  std::vector<uint8_t> blocks(size_t(blocks_wide) * blocks_high * block_bytes);
  if (!block_bytes || rgba.size() < size_t(width) * height * 4) return blocks;  // never: the caller checked
  BlockPixels pixels;
  for (uint32_t block_y = 0; block_y < blocks_high; ++block_y) {
    for (uint32_t block_x = 0; block_x < blocks_wide; ++block_x) {
      for (uint32_t pixel = 0; pixel < 16; ++pixel) {
        const uint32_t x = std::min(width - 1, block_x * 4 + (pixel & 3));
        const uint32_t y = std::min(height - 1, block_y * 4 + (pixel >> 2));
        std::memcpy(pixels[pixel].data(), &rgba[(size_t(y) * width + x) * 4], 4);
      }
      uint8_t* block = blocks.data() + (size_t(block_y) * blocks_wide + block_x) * block_bytes;
      switch (format) {
        case PixelFormat::Bc1: EncodeBc1Colour(pixels, block); break;
        case PixelFormat::Bc2: EncodeBc2Alpha(pixels, block); EncodeBc1Colour(pixels, block + 8); break;
        case PixelFormat::Bc3: EncodeBc3Alpha(pixels, block); EncodeBc1Colour(pixels, block + 8); break;
        default: EncodeBc7(pixels, block); break;
      }
    }
  }
  return blocks;
}

}  // namespace cod3::camo
