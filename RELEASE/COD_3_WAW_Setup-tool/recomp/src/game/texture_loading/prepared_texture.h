// A texture made ready for the renderer away from the drawing thread, and what a request's step gives back.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace texture_loading {

enum class PixelLayout : uint8_t { kBgra8, kBc1, kBc2, kBc3, kBc7 };

// Every size the renderer needs, largest first.
struct PreparedTexture {
  PixelLayout layout = PixelLayout::kBgra8;
  uint32_t width = 0, height = 0;
  std::vector<std::vector<uint8_t>> levels;

  uint64_t Bytes() const {
    uint64_t bytes = 0;
    for (const auto& level : levels) bytes += level.size();
    return bytes;
  }
};

// One texture, or several that belong together (a flip book's frames, in order). None, with one short sentence in
// `refusal`, when the source can't be used.
struct PreparedTextures {
  std::vector<PreparedTexture> textures;
  std::string refusal;
};

}  // namespace texture_loading
