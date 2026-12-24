// cod3 - see surface_passes.h.

#include "game/surface_passes.h"

#include "game/console_places.h"
#include "game/guest.h"
#include "game/ngl_side.h"

namespace cod3 {
namespace {

// A node of a render list: one surface of one object.
constexpr uint32_t kNodeKind = 0x00;
constexpr uint32_t kNodeNext = 0x04;
constexpr uint32_t kNodeMaterial = 0x14;
constexpr uint32_t kNodeShader = 0x18;
constexpr uint32_t kNodeTechnique = 0x1C;

constexpr uint32_t kMaterialShader = 0x1C;          // the shader it was last made ready for
constexpr uint32_t kMaterialMovingTextures = 0x2C;

constexpr uint32_t kShaderScene = 0x24;             // the scene its values were last filled for
constexpr uint32_t kShaderLightFeatures = 0x2C;
constexpr uint32_t kShaderPatches = 0x40;

constexpr uint32_t kTechniquePassCount = 0x08;
constexpr uint32_t kTechniquePasses = 0x0C;
constexpr uint32_t kPassReady = 0xDC;               // its settings in the form the graphics chip takes, 0 until made

}  // namespace

bool SurfacePasses::CanLeaveOut(uint8_t* base, uint32_t node) {
  if (!ngl_side::GameSurfacesUnseen()) return false;
  const uint32_t material = guest::ReadU32(base, node + kNodeMaterial);
  const uint32_t shader = guest::ReadU32(base, node + kNodeShader);
  return !StartsOrEndsRun(base, node) && !SetsUpShader(base, shader, material) && !HasMovingTextures(base, material) &&
         !DrawnAsPatches(base, shader) && HasOneReadyPass(base, guest::ReadU32(base, node + kNodeTechnique));
}

// The first surface after another kind of node sets Direct3D up for surfaces, and the last one puts it back.
bool SurfacePasses::StartsOrEndsRun(uint8_t* base, uint32_t node) {
  const uint32_t kind = guest::ReadU32(base, node + kNodeKind);
  const uint32_t previous = guest::ReadU32(base, ConsolePlaces::kPreviousNode);
  const uint32_t next = guest::ReadU32(base, node + kNodeNext);
  return !previous || guest::ReadU32(base, previous + kNodeKind) != kind ||  //
         !next || guest::ReadU32(base, next + kNodeKind) != kind;
}

// A shader's first surface in a scene fills the values that all its surfaces there share. A material's first draw with
// a shader makes its list of values, which the native side reads.
bool SurfacePasses::SetsUpShader(uint8_t* base, uint32_t shader, uint32_t material) {
  return guest::ReadU32(base, shader + kShaderScene) != guest::ReadU32(base, ConsolePlaces::kScene) ||
         guest::ReadU32(base, shader + kShaderLightFeatures) != guest::ReadU32(base, ConsolePlaces::kLightFeatures) ||
         guest::ReadU32(base, material + kMaterialShader) != shader;
}

bool SurfacePasses::HasMovingTextures(uint8_t* base, uint32_t material) {
  return guest::ReadU32(base, material + kMaterialMovingTextures) != ConsolePlaces::kNoMovingTextures;
}

bool SurfacePasses::DrawnAsPatches(uint8_t* base, uint32_t shader) {
  return guest::ReadU8(base, ConsolePlaces::kPatchesOn) != 0 && guest::ReadU32(base, shader + kShaderPatches) != 0;
}

// The surfaces with more passes go through the function that also draws the sky, whose draws the native side keeps.
bool SurfacePasses::HasOneReadyPass(uint8_t* base, uint32_t technique) {
  if (guest::ReadU32(base, technique + kTechniquePassCount) != 1) return false;
  return guest::ReadU32(base, guest::ReadU32(base, technique + kTechniquePasses) + kPassReady) != 0;
}

}  // namespace cod3
