// waw - World at War's native renderer: the meshes of the far sea. They are part of the level and never move, so each
// is made once and kept until the renderer forgets its meshes.

#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "waw_draw_data.h"
#include "waw_native_textures.h"

extern "C" {
#include "ngl_vk.h"
}

namespace waw::native {

// Where in the GPU's memory a sheet's draw has its corners (the world's 44-byte ones) and indices.
struct SeaSheetPlace {
  uint32_t corners = 0;
  uint32_t first_index = 0, index_count = 0;
  bool wide = false;  // 32-bit indices
};

// The renderer's meshes of the far sea, each made once.
class SeaSheets {
 public:
  static constexpr uint32_t kCornerBytes = 44;

  // The renderer has forgotten every mesh.
  void Forget() { meshes_.clear(); }

  // The renderer's mesh of a sheet; 0 when it couldn't be made.
  uint32_t MeshFor(const uint8_t* base, const SeaSheetPlace& place) {
    const auto [found, is_new] =
        meshes_.try_emplace(std::tuple{place.corners, place.first_index, place.index_count}, 0u);
    if (is_new) found->second = Make(base, place);
    return found->second;
  }

 private:
  static uint32_t Make(const uint8_t* base, const SeaSheetPlace& place) {
    std::vector<ngl_vk_sea_sheet_corner> corners;
    std::vector<uint16_t> indices;
    std::unordered_map<uint32_t, uint16_t> made;  // the mesh's corner for one of the level's
    indices.reserve(place.index_count);
    for (uint32_t i = 0; i < place.index_count; ++i) {
      const uint32_t corner = place.wide ? GpuU32(base, place.first_index + 4u * i)
                                         : GpuU16(base, place.first_index + 2u * i);
      const auto [found, is_new] = made.try_emplace(corner, static_cast<uint16_t>(corners.size()));
      if (is_new) {
        if (corners.size() >= UINT16_MAX) return 0;
        corners.push_back(CornerAt(base, place.corners + corner * kCornerBytes));
      }
      indices.push_back(found->second);
    }
    static_assert(sizeof(ngl_vk_sea_sheet_corner) == NGL_VK_CORNER_FLOATS * sizeof(float));
    std::vector<float> numbers(corners.size() * NGL_VK_CORNER_FLOATS);
    std::memcpy(numbers.data(), corners.data(), numbers.size() * sizeof(float));
    return ngl_vk_mesh(numbers.data(), static_cast<uint32_t>(corners.size()), indices.data(),
                       static_cast<uint32_t>(indices.size()));
  }

  // One of the world's corners (its layout: MeshFor in waw_native_side.cpp).
  static ngl_vk_sea_sheet_corner CornerAt(const uint8_t* base, uint32_t address) {
    ngl_vk_sea_sheet_corner corner{};
    for (uint32_t k = 0; k < 3; ++k) corner.place[k] = GpuF32(base, address + 4u * k);
    corner.color = GpuU32(base, address + 0x10u);
    UnpackNormal(GpuU32(base, address + 0x24u), corner.normal);
    UnpackNormal(GpuU32(base, address + 0x28u), corner.tangent);
    return corner;
  }

  std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t> meshes_;
};

}  // namespace waw::native
