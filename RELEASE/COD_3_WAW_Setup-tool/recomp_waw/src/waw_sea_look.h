// waw - World at War's native renderer: how the sea looks at one draw: where it is, its material's numbers, the light
// and the fog, read from the device's registers at that very draw.
//
// Every one of them can change from one draw to the next (the view, a tile's place and step, the clock), so none is
// kept for a material or for a frame. What is kept is which register holds which number: the pass's arguments say so,
// and they are gone through once a frame for each pass.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>

#include "waw_draw_data.h"

extern "C" {
#include "ngl_vk.h"
}

namespace waw::native {

using TextureFetch = std::array<uint32_t, 6>;  // a texture's fetch constant; first word 0: none

// How the sea looks at one draw: its place, its material's numbers, the light and the fog, read at that draw.
class SeaLook {
 public:
  // The passes' arguments are gone through anew from here on (a level's memory is used again by the next one).
  void ForgetPasses() { passes_.clear(); }

  // Reads one draw's look. Returns nullptr, or the name of what this draw's pass doesn't have or what isn't a number;
  // the draw can't be drawn then.
  const char* Read(const uint8_t* base, uint32_t device, uint32_t pass, ngl_vk_sea_water_draw& draw,
                   TextureFetch& ripple_map, TextureFetch& foam_map) {
    const Registers& registers = RegistersOf(base, pass);
    if (registers.missing != nullptr) return registers.missing;
    MatrixFrom(base, device + kDeviceVertexConstants + 16u * registers.world, draw.world);
    MatrixFrom(base, device + kDeviceVertexConstants + 16u * registers.view_projection, draw.view_projection);
    for (int i = 0; i < 16; ++i)
      if (!std::isfinite(draw.world[i]) || !std::isfinite(draw.view_projection[i])) return "a matrix of numbers";
    for (size_t i = 0; i < kNumbers.size(); ++i)
      if (!ReadNumber(base, device, kNumbers[i], registers.numbers[i], draw)) return kNumbers[i].name;
    if (!DeviceTexture(base, device, registers.ripple_map, ripple_map)) return "the ripples' texture";
    if (!DeviceTexture(base, device, registers.foam_map, foam_map)) return "the foam's texture";
    return nullptr;
  }

 private:
  // One of the shaders' constants, and where some of its four parts go in the renderer's draw.
  struct Number {
    uint32_t argument;  // kArgCodeVertexConst, kArgCodePixelConst: `id` is a code constant's number;
    uint32_t id;        // kArgMaterialPixelConst: the hash of a material constant's name
    const char* name;
    uint32_t first_part, parts;
    size_t field;       // in ngl_vk_sea_water_draw
  };
  // The names are the game's own; the hashes and the code constants' numbers were read in the passes' arguments of
  // the level mak and matched to its shaders' constant tables (waw-water/FACTS.md).
  static constexpr std::array<Number, 19> kNumbers{{
      {kArgCodeVertexConst, 0x3Du, "waterParms", 1, 1, offsetof(ngl_vk_sea_water_draw, step_share)},
      {kArgCodeVertexConst, 0x3Du, "waterParms", 2, 1, offsetof(ngl_vk_sea_water_draw, height)},
      {kArgCodeVertexConst, 0x3Du, "waterParms", 3, 1, offsetof(ngl_vk_sea_water_draw, tiles_end)},
      {kArgCodePixelConst, kCodeFogColor, "fogColor", 0, 3, offsetof(ngl_vk_sea_water_draw, fog_color)},
      {kArgCodePixelConst, kCodeFogConsts, "fogConsts", 0, 4, offsetof(ngl_vk_sea_water_draw, fog)},
      {kArgCodePixelConst, 0x12u, "gameTime", 3, 1, offsetof(ngl_vk_sea_water_draw, seconds)},
      {kArgCodePixelConst, 0x60u, "waterScroll", 0, 2, offsetof(ngl_vk_sea_water_draw, drift)},
      {kArgCodePixelConst, kCodeSunPosition, "sunPosition", 0, 3, offsetof(ngl_vk_sea_water_draw, sun_direction)},
      {kArgCodePixelConst, kCodeSunDiffuse, "sunDiffuse", 0, 3, offsetof(ngl_vk_sea_water_draw, sun_color)},
      {kArgMaterialPixelConst, 0x4855487Du, "oceanShoreValues", 0, 3, offsetof(ngl_vk_sea_water_draw, shore)},
      {kArgMaterialPixelConst, 0x2D1A2BF4u, "oceanBumpValues", 0, 2, offsetof(ngl_vk_sea_water_draw, bump)},
      {kArgMaterialPixelConst, 0x3388E5BBu, "oceanFoamValues", 0, 3, offsetof(ngl_vk_sea_water_draw, foam)},
      {kArgMaterialPixelConst, 0x3D9994DCu, "envMapParms", 0, 3, offsetof(ngl_vk_sea_water_draw, mirror)},
      {kArgMaterialPixelConst, 0x9A158C49u, "waterParams", 0, 2, offsetof(ngl_vk_sea_water_draw, ripple)},
      {kArgMaterialPixelConst, 0x9453E628u, "waterScroll0", 0, 2, offsetof(ngl_vk_sea_water_draw, ripple_drift)},
      {kArgMaterialPixelConst, 0x9453E629u, "waterScroll1", 0, 2,
       offsetof(ngl_vk_sea_water_draw, ripple_drift) + 2 * sizeof(float)},
      {kArgMaterialPixelConst, 0x9453E62Au, "waterScroll2", 0, 2,
       offsetof(ngl_vk_sea_water_draw, ripple_drift) + 4 * sizeof(float)},
      {kArgMaterialPixelConst, 0x7A6EEAE9u, "waterSkyColor", 0, 3, offsetof(ngl_vk_sea_water_draw, sky_color)},
      {kArgMaterialPixelConst, 0xC03B17A5u, "waterSunValues", 0, 2, offsetof(ngl_vk_sea_water_draw, glint)},
  }};
  static constexpr uint32_t kHashNormalMap = 0x59D30D0Fu;
  static constexpr uint32_t kNoRegister = UINT32_MAX;
  static constexpr uint32_t kMostRegisters = 256, kMostSamplers = 16;
  // "No tiles" is the largest float there is; times a distance it would be infinite in the shader.
  static constexpr float kMostTilesEnd = 1e30f;

  // Where a pass has its numbers.
  struct Registers {
    const char* missing = nullptr;  // the first one that it doesn't have
    uint32_t world = kNoRegister, view_projection = kNoRegister;
    uint32_t ripple_map = kNoRegister, foam_map = kNoRegister;
    std::array<uint32_t, kNumbers.size()> numbers{};
  };

  const Registers& RegistersOf(const uint8_t* base, uint32_t pass) {
    const auto [found, is_new] = passes_.try_emplace(pass);
    if (is_new) FindRegisters(base, pass, found->second);
    return found->second;
  }

  static void FindRegisters(const uint8_t* base, uint32_t pass, Registers& registers) {
    registers.numbers.fill(kNoRegister);
    ForEachArgument(base, pass, [&](uint32_t argument, uint32_t destination, uint32_t word) {
      if (argument == kArgMaterialSampler) {
        if (destination >= kMostSamplers) return;
        if (word == kHashNormalMap) registers.ripple_map = destination;
        if (word == kHashColorMap) registers.foam_map = destination;
        return;
      }
      if (destination >= kMostRegisters) return;
      const uint32_t id = argument == kArgMaterialPixelConst ? word : word >> 16;
      if (argument == kArgCodeVertexConst && id == kCodeWorldMatrix) registers.world = destination;
      if (argument == kArgCodeVertexConst && id == kCodeViewProjection) registers.view_projection = destination;
      for (size_t i = 0; i < kNumbers.size(); ++i)
        if (kNumbers[i].argument == argument && kNumbers[i].id == id) registers.numbers[i] = destination;
    });
    if (registers.world == kNoRegister) registers.missing = "its placement";
    else if (registers.view_projection == kNoRegister) registers.missing = "the view";
    else if (registers.ripple_map == kNoRegister) registers.missing = "the ripples' texture";
    else if (registers.foam_map == kNoRegister) registers.missing = "the foam's texture";
    for (size_t i = 0; i < kNumbers.size() && registers.missing == nullptr; ++i)
      if (registers.numbers[i] == kNoRegister) registers.missing = kNumbers[i].name;
  }

  // false: it isn't a number.
  static bool ReadNumber(const uint8_t* base, uint32_t device, const Number& number, uint32_t in_register,
                         ngl_vk_sea_water_draw& draw) {
    const uint32_t registers = number.argument == kArgCodeVertexConst ? kDeviceVertexConstants : kDevicePixelConstants;
    float* out = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(&draw) + number.field);
    for (uint32_t k = 0; k < number.parts; ++k) {
      out[k] = LoadF32(base, device + registers + 16u * in_register + 4u * (number.first_part + k));
      if (!std::isfinite(out[k])) return false;
    }
    if (number.field == offsetof(ngl_vk_sea_water_draw, tiles_end)) out[0] = std::min(out[0], kMostTilesEnd);
    return true;
  }

  std::map<uint32_t, Registers> passes_;
};

}  // namespace waw::native
