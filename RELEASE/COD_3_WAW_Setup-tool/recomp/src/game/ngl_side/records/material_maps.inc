// ngl_side/records/material_maps.inc: class MaterialMaps, which of a material's textures is which map.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// The color map is the texture whose sampler names it so (side33; a set's look by the surface's frame, side49 and
// side86), else the first DXT1 or DXT3 texture that isn't the lightmap (the DXT5 ones seen are normal maps), else the
// first texture.
class MaterialMaps {
 public:
  MaterialMaps(uint8_t* base, uint32_t material, bool skinned, uint32_t frame)
      : base_(base), textures_(base, material), skinned_(skinned), frame_(frame) {
    PickByName();
    if (maps_.color) return;
    PickByFormat();
    if (skinned_ && maps_.lightmap && LightmapIsBoundAgain()) {
      maps_.color = maps_.lightmap;
      maps_.lightmap = 0;
      maps_.looks = 0;
    }
  }

  const Samplers& maps() const { return maps_; }

 private:
  void PickByName() {
    for (const TextureSlot& slot : textures_) {
      if (slot.under_lightmap) {
        const bool lightmap = skinned_ ? slot.holds_texture && GameData(slot.texture)
                                       : LightmapTexture(base_, slot.texture);
        if (lightmap) maps_.lightmap = slot.texture;
        continue;
      }
      if (slot.holds_texture && TakeNamedMap(slot)) continue;
      if (maps_.color || !(slot.kinds & kNameColor)) continue;
      if (slot.holds_texture) {
        maps_.color = slot.texture;
      } else if ((maps_.color = LookFor(base_, slot.texture, frame_)) != 0) {
        maps_.looks = slot.texture;
      }
    }
  }

  // Gives the texture the places its name says. True: it is told, and never the color map.
  bool TakeNamedMap(const TextureSlot& slot) {
    if (TakeFirst(slot, kNameEnv, &maps_.env)) return true;
    if (TakeFirst(slot, kNameScratch, &maps_.scratch)) return true;  // rn34: not the specular map, though it says spec
    TakeFirst(slot, kNameSpecular, &maps_.env_mask);
    TakeFirst(slot, kNameNormal, &maps_.normal);
    TakeFirst(slot, kNameFabricMask, &maps_.fabric_mask);
    TakeFirst(slot, kNameNormalSwatch, &maps_.normal_swatch);
    TakeFirst(slot, kNameNoiseSwatch, &maps_.noise_swatch);
    TakeFirst(slot, kNameDetail, &maps_.detail);
    if (TakeFirst(slot, kNameReflectionCube, &maps_.reflection_cube)) return true;
    if (slot.kinds & kNameOverlay) {  // rn46m: a second one isn't the color map either
      TakeFirst(slot, kNameOverlay, &maps_.overlay);
      return true;
    }
    if (slot.kinds & kNameSecondColor) {  // side195
      TakeFirst(slot, kNameSecondColor, &maps_.color_b);
      return true;
    }
    return false;
  }
  static bool TakeFirst(const TextureSlot& slot, NameKind kind, uint32_t* place) {
    if (*place || !(slot.kinds & kind)) return false;
    *place = slot.texture;
    return true;
  }

  // No name told the color map: by the textures' formats
  void PickByFormat() {
    constexpr uint32_t kDxt1 = 18, kDxt3 = 19;
    maps_.lightmap = 0;
    uint32_t first = 0;
    for (const TextureSlot& slot : textures_) {
      if (!slot.holds_texture) continue;
      if (slot.under_lightmap) {
        // one in the image is a global (a default or a render target); side156: a detail normal map isn't one (a
        // soldier's color map under it is kept as before, for LightmapIsBoundAgain)
        if (skinned_ ? GameData(slot.texture) : LightmapTexture(base_, slot.texture)) maps_.lightmap = slot.texture;
        continue;
      }
      if (slot.kinds & kNameOther) continue;
      if (!first) first = slot.texture;
      if (!maps_.color && (slot.Format() == kDxt1 || slot.Format() == kDxt3)) maps_.color = slot.texture;
    }
    if (!maps_.color) maps_.color = first;
  }

  // A soldier's list (side24) has its own DXT5 texture under the lightmap's parameter and again as the next entry, then
  // shared ones: there that texture is the color map, not a lightmap. (The terrain's lists also name their lightmap
  // twice, so this is for skinned surfaces only; side25 turned the whole ground into its lightmap.)
  bool LightmapIsBoundAgain() const {
    return std::any_of(textures_.begin(), textures_.end(), [&](const TextureSlot& slot) {
      return !slot.under_lightmap && slot.texture == maps_.lightmap;
    });
  }

  uint8_t* const base_;
  const TextureList textures_;
  const bool skinned_;
  const uint32_t frame_;  // the object's texture frame: which look of a set it shows
  Samplers maps_;
};

// The same, picked once a frame for each material and look: the four views show the same materials
Samplers MaterialSamplers(uint8_t* base, uint32_t material, bool skinned, uint32_t frame = 0) {
  static thread_local FrameAnswers<uint64_t, Samplers> solid_answers, skinned_answers;
  FrameAnswers<uint64_t, Samplers>& answers = skinned ? skinned_answers : solid_answers;
  const uint64_t material_and_frame = uint64_t{frame} << 32 | material;
  if (const Samplers* known = answers.Find(material_and_frame)) return *known;
  const Samplers samplers = MaterialMaps(base, material, skinned, frame).maps();
  answers.Keep(material_and_frame, samplers);
  return samplers;
}

}  // namespace
}  // namespace cod3::ngl_side
