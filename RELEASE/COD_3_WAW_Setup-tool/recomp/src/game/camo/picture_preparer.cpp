#include "game/camo/picture_preparer.h"

#include <algorithm>
#include <utility>

#include "game/camo/block_decoder.h"
#include "game/camo/block_encoder.h"

namespace cod3::camo {
namespace {

// Plain pixels in the renderer's order: red and blue change places.
std::vector<uint8_t> ToBgra(std::vector<uint8_t> rgba) {
  for (size_t at = 0; at + 3 < rgba.size(); at += 4) std::swap(rgba[at], rgba[at + 2]);
  return rgba;
}

}  // namespace

std::vector<uint8_t> PicturePreparer::Halve(const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height,
                                            uint32_t* new_width, uint32_t* new_height) {
  *new_width = std::max(1u, width / 2), *new_height = std::max(1u, height / 2);
  std::vector<uint8_t> half(size_t(*new_width) * *new_height * 4);
  for (uint32_t y = 0; y < *new_height; ++y) {
    const uint32_t upper = std::min(height - 1, y * 2), lower = std::min(height - 1, y * 2 + 1);
    for (uint32_t x = 0; x < *new_width; ++x) {
      const uint32_t left = std::min(width - 1, x * 2), right = std::min(width - 1, x * 2 + 1);
      for (int channel = 0; channel < 4; ++channel) {
        const uint32_t sum = rgba[(size_t(upper) * width + left) * 4 + channel] +
                             rgba[(size_t(upper) * width + right) * 4 + channel] +
                             rgba[(size_t(lower) * width + left) * 4 + channel] +
                             rgba[(size_t(lower) * width + right) * 4 + channel];
        half[(size_t(y) * *new_width + x) * 4 + channel] = uint8_t((sum + 2) / 4);
      }
    }
  }
  return half;
}

// Levels still to be made are packed by BlockEncoder, whose BC1 blocks can't hold see-through pixels.
bool PicturePreparer::CanStayBlocks(const StoredMap& map) const {
  if (!LevelMath::IsBlocks(map.format) || !rules_.block_support.Takes(map.format)) return false;
  const uint32_t stored = uint32_t(map.levels.size());
  if (map.format != PixelFormat::Bc1 || stored == LevelMath::FullChainLength(map.width, map.height)) return true;
  const std::vector<uint8_t> smallest =
      BlockDecoder::ToRgba(map.format, map.levels[stored - 1], LevelMath::SideOfLevel(map.width, stored - 1),
                           LevelMath::SideOfLevel(map.height, stored - 1));
  for (size_t at = 3; at < smallest.size(); at += 4)
    if (smallest[at] != 255) return false;
  return true;
}

// The first stored level no larger than the limit, or the level count when even the smallest is too large.
uint32_t PicturePreparer::FirstLevelThatFits(const StoredMap& map) const {
  if (rules_.largest_side == 0) return 0;
  for (uint32_t level = 0; level < map.levels.size(); ++level)
    if (std::max(LevelMath::SideOfLevel(map.width, level), LevelMath::SideOfLevel(map.height, level)) <=
        rules_.largest_side)
      return level;
  return uint32_t(map.levels.size());
}

// Appends a level made here from plain pixels, stored the way the picture's other levels are.
void PicturePreparer::AddLevel(GpuPicture* picture, const std::vector<uint8_t>& rgba, uint32_t width,
                               uint32_t height) const {
  if (picture->blocks) picture->levels.push_back(BlockEncoder::FromRgba(picture->format, rgba, width, height));
  else picture->levels.push_back(ToBgra(rgba));
}

GpuPicture PicturePreparer::Prepare(const StoredMap& map) const {
  GpuPicture picture;
  picture.kind = map.kind, picture.frame = map.frame;
  if (map.levels.empty()) return picture;
  picture.blocks = CanStayBlocks(map);
  picture.format = picture.blocks ? map.format : PixelFormat::Rgba8;

  const uint32_t stored = uint32_t(map.levels.size());
  const uint32_t first = FirstLevelThatFits(map);
  std::vector<uint8_t> rgba;   // the smallest level so far as plain pixels, when it has been decoded
  uint32_t width = 0, height = 0;

  if (first == stored) {
    // Even the smallest stored level is larger than the GPU can hold: shrink it until it fits.
    width = LevelMath::SideOfLevel(map.width, stored - 1), height = LevelMath::SideOfLevel(map.height, stored - 1);
    rgba = BlockDecoder::ToRgba(map.format, map.levels[stored - 1], width, height);
    while (std::max(width, height) > rules_.largest_side) rgba = Halve(rgba, width, height, &width, &height);
    picture.width = width, picture.height = height;
    AddLevel(&picture, rgba, width, height);
  } else {
    picture.width = LevelMath::SideOfLevel(map.width, first);
    picture.height = LevelMath::SideOfLevel(map.height, first);
    for (uint32_t level = first; level < stored; ++level) {
      width = LevelMath::SideOfLevel(map.width, level), height = LevelMath::SideOfLevel(map.height, level);
      const bool last = level + 1 == stored;
      const bool more_to_make = last && (width > 1 || height > 1);
      if (picture.blocks) {
        picture.levels.emplace_back(map.levels[level].begin(), map.levels[level].end());
        if (more_to_make) rgba = BlockDecoder::ToRgba(map.format, map.levels[level], width, height);
      } else {
        rgba = BlockDecoder::ToRgba(map.format, map.levels[level], width, height);
        picture.levels.push_back(ToBgra(rgba));
      }
    }
  }

  // The levels the file didn't store, each made from the one before.
  while (width > 1 || height > 1) {
    rgba = Halve(rgba, width, height, &width, &height);
    AddLevel(&picture, rgba, width, height);
  }
  return picture;
}

}  // namespace cod3::camo
