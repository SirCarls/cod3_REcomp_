#include "game/ngl_renderer_meshes.h"

#if defined(COD3_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#endif

namespace cod3::ngl_gloves {

#if defined(COD3_NGL_VK)
namespace {

static_assert(sizeof(gloves::DrawnCorner) == NGL_VK_CORNER_FLOATS * sizeof(float),
              "a corner of the arms is laid out as the renderer's mesh corner");

const float* AsNumbers(std::span<const gloves::DrawnCorner> corners) {
  return reinterpret_cast<const float*>(corners.data());
}

}  // namespace

uint32_t RendererMeshes::Make(std::span<const gloves::DrawnCorner> corners, std::span<const uint16_t> triangles) {
  return ngl_vk_mesh(AsNumbers(corners), static_cast<uint32_t>(corners.size()), triangles.data(),
                     static_cast<uint32_t>(triangles.size()));
}

void RendererMeshes::Free(uint32_t mesh) {
#if defined(NGL_VK_MESH_FREE)
  ngl_vk_mesh_free(mesh);
#else
  (void)mesh;   // an older renderer keeps a mesh until the next level
#endif
}

uint32_t RendererMeshes::FrameCorners(std::span<const gloves::DrawnCorner> corners) {
  return ngl_vk_frame_corners(AsNumbers(corners), static_cast<uint32_t>(corners.size()));
}

#else   // a build without the native renderer draws no gloves: nothing can be made

uint32_t RendererMeshes::Make(std::span<const gloves::DrawnCorner>, std::span<const uint16_t>) { return 0; }
void RendererMeshes::Free(uint32_t) {}
uint32_t RendererMeshes::FrameCorners(std::span<const gloves::DrawnCorner>) { return 0; }

#endif

}  // namespace cod3::ngl_gloves
