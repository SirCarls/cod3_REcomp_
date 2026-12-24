#include "game/ngl_renderer_textures.h"

#include <algorithm>
#include <vector>

#if defined(COD3_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#endif

namespace cod3::ngl_camo {

#if defined(COD3_NGL_VK)
namespace {

// ngl_vk's number for a block format (0: one it doesn't take).
uint32_t RendererFormat(camo::PixelFormat format) {
  switch (format) {
#if defined(NGL_VK_BLOCKS_BC1)
    case camo::PixelFormat::Bc1: return NGL_VK_BLOCKS_BC1;
    case camo::PixelFormat::Bc2: return NGL_VK_BLOCKS_BC2;
    case camo::PixelFormat::Bc3: return NGL_VK_BLOCKS_BC3;
#endif
    case camo::PixelFormat::Bc7: return NGL_VK_BLOCKS_BC7;
    default: return 0;
  }
}

}  // namespace

camo::BlockSupport RendererTextures::Blocks() const {
  camo::BlockSupport support;
  if (!ngl_vk_block_textures()) return support;
  support.bc7 = true;
#if defined(NGL_VK_BLOCKS_BC1)
  support.bc1 = support.bc2 = support.bc3 = true;   // a renderer whose block textures also take the older formats
#endif
  return support;
}

// (ngl_vk has no call for textures alone; a drawing target's limit is the same limit or, on some devices, a smaller
// one, so a picture within it always fits.)
uint32_t RendererTextures::LargestSide() const {
  uint32_t width = 0, height = 0;
  if (ngl_vk_max_target_size(&width, &height) != 0) return 0;
  return std::min(width, height);
}

camo::MakeOutcome RendererTextures::Make(const camo::GpuPicture& picture) {
  std::vector<const void*> levels;
  for (const auto& level : picture.levels) levels.push_back(level.data());
  ngl_vk_texture_counts before, after;
  ngl_vk_texture_pool(&before);
  camo::MakeOutcome outcome;
  const uint32_t level_count = static_cast<uint32_t>(levels.size());
  outcome.texture = picture.blocks ? ngl_vk_texture_blocks(RendererFormat(picture.format), levels.data(), level_count,
                                                           picture.width, picture.height)
                                   : ngl_vk_texture_levels(levels.data(), level_count, picture.width, picture.height);
  if (!outcome.texture) {
    ngl_vk_texture_pool(&after);
    outcome.table_full = after.refused_full != before.refused_full;
  }
  return outcome;
}

void RendererTextures::Free(uint32_t texture) { ngl_vk_texture_free(texture); }

#else   // a build without the native renderer draws no camo and no gloves: nothing can be made

camo::BlockSupport RendererTextures::Blocks() const { return camo::BlockSupport::None(); }
uint32_t RendererTextures::LargestSide() const { return 0; }
camo::MakeOutcome RendererTextures::Make(const camo::GpuPicture&) { return {}; }
void RendererTextures::Free(uint32_t) {}

#endif

}  // namespace cod3::ngl_camo
