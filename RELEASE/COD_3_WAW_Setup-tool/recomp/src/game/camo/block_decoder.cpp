#include "game/camo/block_decoder.h"

#include <cstring>
#include <utility>

#include "game/camo/bc7_tables.h"

namespace cod3::camo {
namespace {

// A BC7 block's 128 bits, read from the lowest bit up. Reading past the end gives zeros, so no block can make the
// decoder read outside its 16 bytes.
class Bc7Bits {
 public:
  explicit Bc7Bits(const uint8_t* block) {
    for (int byte = 7; byte >= 0; --byte) {
      low_ = (low_ << 8) | block[byte];
      high_ = (high_ << 8) | block[8 + byte];
    }
  }

  void SkipTo(uint32_t position) { position_ = position; }

  uint32_t Take(uint32_t count) {  // count is at most 8
    uint32_t value = 0;
    if (count && position_ < 128) {
      const uint64_t mask = (uint64_t(1) << count) - 1;
      if (position_ >= 64) value = uint32_t((high_ >> (position_ - 64)) & mask);
      else if (position_ + count <= 64) value = uint32_t((low_ >> position_) & mask);
      else value = uint32_t(((low_ >> position_) | (high_ << (64 - position_))) & mask);
    }
    position_ += count;
    return value;
  }

 private:
  uint64_t low_ = 0, high_ = 0;
  uint32_t position_ = 0;
};

// `bits` bits (1 to 8) stretched to a full byte, the way the format says.
uint32_t StretchToByte(uint32_t value, uint32_t bits) {
  value = (value << (8 - bits)) & 0xFF;
  return value | (value >> bits);
}

const uint8_t* WeightsFor(uint32_t index_bits) {
  return index_bits == 2 ? bc7::kWeights2 : index_bits == 3 ? bc7::kWeights3 : bc7::kWeights4;
}

void Colour565(uint16_t packed, uint8_t* rgb) {
  rgb[0] = uint8_t(((packed >> 11) & 31) * 255 / 31);
  rgb[1] = uint8_t(((packed >> 5) & 63) * 255 / 63);
  rgb[2] = uint8_t((packed & 31) * 255 / 31);
}

}  // namespace

void BlockDecoder::DecodeBc1Colour(const uint8_t* block, bool four_colours_always, BlockPixels* pixels) {
  const uint16_t first = uint16_t(block[0] | block[1] << 8), second = uint16_t(block[2] | block[3] << 8);
  uint8_t palette[4][4] = {};
  Colour565(first, palette[0]);
  Colour565(second, palette[1]);
  palette[0][3] = palette[1][3] = palette[2][3] = palette[3][3] = 255;
  const bool four_colours = four_colours_always || first > second;
  for (int channel = 0; channel < 3; ++channel) {
    if (four_colours) {
      palette[2][channel] = uint8_t((2 * palette[0][channel] + palette[1][channel]) / 3);
      palette[3][channel] = uint8_t((palette[0][channel] + 2 * palette[1][channel]) / 3);
    } else {
      palette[2][channel] = uint8_t((palette[0][channel] + palette[1][channel]) / 2);
      palette[3][channel] = 0;
    }
  }
  if (!four_colours) palette[3][3] = 0;  // BC1's see-through black
  const uint32_t choices = uint32_t(block[4]) | uint32_t(block[5]) << 8 | uint32_t(block[6]) << 16 |
                           uint32_t(block[7]) << 24;
  for (int pixel = 0; pixel < 16; ++pixel)
    std::memcpy((*pixels)[pixel].data(), palette[(choices >> (2 * pixel)) & 3], 4);
}

void BlockDecoder::DecodeBc2Alpha(const uint8_t* block, BlockPixels* pixels) {
  for (int pixel = 0; pixel < 16; ++pixel)
    (*pixels)[pixel][3] = uint8_t(((block[pixel / 2] >> (4 * (pixel & 1))) & 15) * 17);
}

void BlockDecoder::DecodeBc3Alpha(const uint8_t* block, BlockPixels* pixels) {
  uint8_t alphas[8] = {block[0], block[1]};
  if (alphas[0] > alphas[1]) {
    for (int step = 1; step < 7; ++step) alphas[step + 1] = uint8_t(((7 - step) * alphas[0] + step * alphas[1]) / 7);
  } else {
    for (int step = 1; step < 5; ++step) alphas[step + 1] = uint8_t(((5 - step) * alphas[0] + step * alphas[1]) / 5);
    alphas[6] = 0, alphas[7] = 255;
  }
  uint64_t choices = 0;
  for (int byte = 0; byte < 6; ++byte) choices |= uint64_t(block[2 + byte]) << (8 * byte);
  for (int pixel = 0; pixel < 16; ++pixel) (*pixels)[pixel][3] = alphas[(choices >> (3 * pixel)) & 7];
}

// Every field is read with its own bit count from the block's own 128 bits and every table index is masked to the
// table's size. The reserved mode (a first byte of 0) gives see-through black, as the format asks.
void BlockDecoder::DecodeBc7(const uint8_t* block, BlockPixels* pixels) {
  const uint32_t first_byte = block[0];
  if (first_byte == 0) {
    for (auto& pixel : *pixels) pixel = {0, 0, 0, 0};
    return;
  }
  uint32_t mode_number = 0;
  while (!((first_byte >> mode_number) & 1)) ++mode_number;
  const bc7::Mode& mode = bc7::kModes[mode_number & 7];
  Bc7Bits bits(block);
  bits.SkipTo(mode_number + 1);
  const uint32_t partition = bits.Take(mode.partition_bits) & 63, rotation = bits.Take(mode.rotation_bits) & 3;
  const uint32_t index_selection = bits.Take(mode.index_selection_bits) & 1;

  // the end colours: two per subset
  const uint32_t endpoint_count = 2u * mode.subsets;
  uint32_t endpoints[6][4] = {};
  for (uint32_t channel = 0; channel < 3; ++channel)
    for (uint32_t endpoint = 0; endpoint < endpoint_count; ++endpoint)
      endpoints[endpoint][channel] = bits.Take(mode.colour_bits);
  for (uint32_t endpoint = 0; endpoint < endpoint_count; ++endpoint)
    endpoints[endpoint][3] = mode.alpha_bits ? bits.Take(mode.alpha_bits) : 255;
  uint32_t colour_bits = mode.colour_bits, alpha_bits = mode.alpha_bits;
  if (mode.endpoint_p_bits) {
    for (uint32_t endpoint = 0; endpoint < endpoint_count; ++endpoint) {
      const uint32_t low_bit = bits.Take(1);
      for (uint32_t channel = 0; channel < (mode.alpha_bits ? 4u : 3u); ++channel)
        endpoints[endpoint][channel] = (endpoints[endpoint][channel] << 1) | low_bit;
    }
    ++colour_bits;
    if (mode.alpha_bits) ++alpha_bits;
  } else if (mode.shared_p_bits) {
    for (uint32_t subset = 0; subset < mode.subsets; ++subset) {
      const uint32_t low_bit = bits.Take(1);
      for (uint32_t endpoint = 2 * subset; endpoint < 2 * subset + 2; ++endpoint)
        for (uint32_t channel = 0; channel < 3; ++channel)
          endpoints[endpoint][channel] = (endpoints[endpoint][channel] << 1) | low_bit;
    }
    ++colour_bits;
  }
  for (uint32_t endpoint = 0; endpoint < endpoint_count; ++endpoint) {
    for (uint32_t channel = 0; channel < 3; ++channel)
      endpoints[endpoint][channel] = StretchToByte(endpoints[endpoint][channel], colour_bits);
    endpoints[endpoint][3] = mode.alpha_bits ? StretchToByte(endpoints[endpoint][3], alpha_bits) : 255;
  }

  // which subset each pixel is in, and the pixels whose index is stored one bit short (the anchors)
  uint32_t subset_of[16] = {};
  uint32_t second_anchor = 16, third_anchor = 16;  // 16: none
  if (mode.subsets == 2) {
    for (uint32_t pixel = 0; pixel < 16; ++pixel) subset_of[pixel] = (bc7::kPart2[partition] >> pixel) & 1;
    second_anchor = bc7::kAnchor2[partition] & 15;
  } else if (mode.subsets == 3) {
    for (uint32_t pixel = 0; pixel < 16; ++pixel) subset_of[pixel] = uint32_t(bc7::kPart3[partition][pixel] - '0') % 3;
    second_anchor = bc7::kAnchor3a[partition] & 15, third_anchor = bc7::kAnchor3b[partition] & 15;
  }
  uint32_t indices[16], second_indices[16] = {};
  for (uint32_t pixel = 0; pixel < 16; ++pixel) {
    const bool anchor = pixel == 0 || pixel == second_anchor || pixel == third_anchor;
    indices[pixel] = bits.Take(anchor ? mode.index_bits - 1u : mode.index_bits) & ((1u << mode.index_bits) - 1);
  }
  if (mode.second_index_bits)
    for (uint32_t pixel = 0; pixel < 16; ++pixel)
      second_indices[pixel] = bits.Take(pixel == 0 ? mode.second_index_bits - 1u : mode.second_index_bits) &
                              ((1u << mode.second_index_bits) - 1);

  const uint8_t* weights = WeightsFor(mode.index_bits);
  const uint8_t* second_weights = WeightsFor(mode.second_index_bits ? mode.second_index_bits : 2);
  for (uint32_t pixel = 0; pixel < 16; ++pixel) {
    const uint32_t subset = subset_of[pixel] % mode.subsets;
    const uint32_t* from = endpoints[2 * subset];
    const uint32_t* to = endpoints[2 * subset + 1];
    uint32_t colour_weight, alpha_weight;
    if (!mode.second_index_bits) {
      colour_weight = alpha_weight = weights[indices[pixel]];
    } else if (index_selection) {  // mode 4 with its selection bit: the two index sets change roles
      colour_weight = second_weights[second_indices[pixel]], alpha_weight = weights[indices[pixel]];
    } else {
      colour_weight = weights[indices[pixel]], alpha_weight = second_weights[second_indices[pixel]];
    }
    std::array<uint8_t, 4> made;
    for (uint32_t channel = 0; channel < 3; ++channel)
      made[channel] = uint8_t(((64 - colour_weight) * from[channel] + colour_weight * to[channel] + 32) >> 6);
    made[3] = uint8_t(((64 - alpha_weight) * from[3] + alpha_weight * to[3] + 32) >> 6);
    if (rotation) std::swap(made[3], made[rotation - 1]);
    (*pixels)[pixel] = made;
  }
}

std::vector<uint8_t> BlockDecoder::ToRgba(PixelFormat format, std::span<const uint8_t> level, uint32_t width,
                                          uint32_t height) {
  std::vector<uint8_t> rgba(size_t(width) * height * 4);
  if (format == PixelFormat::Rgba8) {
    std::memcpy(rgba.data(), level.data(), std::min(rgba.size(), level.size()));
    return rgba;
  }
  const uint32_t blocks_wide = (width + 3) / 4, blocks_high = (height + 3) / 4;
  const uint32_t block_bytes = LevelMath::BlockBytes(format);
  if (level.size() < size_t(blocks_wide) * blocks_high * block_bytes) return rgba;  // never: the caller checked
  BlockPixels pixels;
  for (uint32_t block_y = 0; block_y < blocks_high; ++block_y) {
    for (uint32_t block_x = 0; block_x < blocks_wide; ++block_x) {
      const uint8_t* block = level.data() + (size_t(block_y) * blocks_wide + block_x) * block_bytes;
      switch (format) {
        case PixelFormat::Bc1: DecodeBc1Colour(block, false, &pixels); break;
        case PixelFormat::Bc2: DecodeBc1Colour(block + 8, true, &pixels); DecodeBc2Alpha(block, &pixels); break;
        case PixelFormat::Bc3: DecodeBc1Colour(block + 8, true, &pixels); DecodeBc3Alpha(block, &pixels); break;
        default: DecodeBc7(block, &pixels); break;
      }
      for (uint32_t pixel = 0; pixel < 16; ++pixel) {
        const uint32_t x = block_x * 4 + (pixel & 3), y = block_y * 4 + (pixel >> 2);
        if (x < width && y < height) std::memcpy(&rgba[(size_t(y) * width + x) * 4], pixels[pixel].data(), 4);
      }
    }
  }
  return rgba;
}

}  // namespace cod3::camo
