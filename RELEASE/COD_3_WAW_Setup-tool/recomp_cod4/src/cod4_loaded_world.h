// The level that Call of Duty 4 has loaded (the engine calls it the world), read the way the game's own code reads it.
//
// [nglvk-oop] 2026-12-22: every place below comes from the game's code, so nothing in the record is guessed or searched
// for. Until then the lightmap pages were looked for by taking each word of the record's first 0x800 bytes for an
// address. One of those words is the sun's direction: 290.0 in killhouse is 0x43910000, 240.0 in mp_crash 0x43700000.
// Real Windows ends the program when memory that the game never asked for is read; Linux and Wine give zeros. The
// surfaces were walked for 32,768 entries, however many the level has. Cause and proof:
// dev/agents/nglvk-oop/COD4-CRASH.md.
//
// Where the places were read (campaign; the multiplayer program has the same record, its loader is 0x8215C308):
//   - 0x821305A8 makes the lightmap arrays when a level starts: for each lightmap (their number is at +0x16C) the
//     Direct3D texture of its first picture goes into the array at +0x1AC, that of its second one into that at +0x1B0.
//     0x8210CA68 hands both arrays to the world's draw loop 0x8210C618, which binds the first to sampler 2 and the
//     second to sampler 3.
//   - 0x82129058 and 0x82129118 walk the surfaces of the array at +0x2F4, 0x48 bytes each, as many as brush model 0
//     says at its +0x30: brush model 0 is the level itself. 0x8212A078 takes the surfaces of any brush model, from the
//     number at its +0x34 on. 0x821393B0 finds a brush model: 56 bytes each in the array at +0x1B8.
#pragma once

#include <cstdint>

class LoadedWorld {
 public:
  using LoadWord = uint32_t (*)(const uint8_t* base, uint32_t address);

  LoadedWorld(const uint8_t* base, uint32_t address, LoadWord load_word)
      : base_(base), address_(address), load_word_(load_word) {}

  // The place of the word that names the Direct3D texture of a lightmap's second picture, the one the lit shaders
  // read at sampler 3. 0 when the level has no lightmap of that number.
  uint32_t LightmapPage(uint32_t lightmap) const {
    if (lightmap >= Word(kLightmapCount)) return 0;
    const uint32_t pages = Word(kLightmapSecondPages);
    return pages != 0 ? pages + 4u * lightmap : 0;
  }

  // The surface that a draw starts with: the one with the draw's first index and with its place in the vertices. When
  // no surface has both, the first one with that first index. -1 when there is none.
  int FindSurface(uint32_t first_index, uint32_t vertex_offset) const {
    int by_index = -1;
    const uint32_t surfaces = Word(kSurfaces), models = Word(kBrushModels);
    if (surfaces == 0 || models == 0) return by_index;
    const uint32_t model_count = Word(kBrushModelCount);
    for (uint32_t model = 0; model < model_count; ++model) {
      const uint32_t record = models + kBrushModelBytes * model;
      const uint32_t first = load_word_(base_, record + kModelFirstSurface);
      const uint32_t end = first + load_word_(base_, record + kModelSurfaceCount);
      for (uint32_t number = first; number < end; ++number) {
        const uint32_t surface = surfaces + kSurfaceBytes * number;
        if (load_word_(base_, surface + kSurfaceFirstIndex) != first_index) continue;
        if (load_word_(base_, surface + kSurfaceFirstVertex) * kVertexBytes == vertex_offset)
          return static_cast<int>(number);
        if (by_index < 0) by_index = static_cast<int>(number);
      }
    }
    return by_index;
  }

  uint32_t SurfaceAddress(int number) const {
    return Word(kSurfaces) + kSurfaceBytes * static_cast<uint32_t>(number);
  }

  uint32_t lightmap_count() const { return Word(kLightmapCount); }
  uint32_t brush_model_count() const { return Word(kBrushModelCount); }

  // How many surfaces the brush models have together. (A model without surfaces has -1 for its first one.)
  uint32_t surface_count() const {
    uint32_t surfaces = 0;
    for (uint32_t model = 0; model < brush_model_count(); ++model)
      surfaces += load_word_(base_, Word(kBrushModels) + kBrushModelBytes * model + kModelSurfaceCount);
    return surfaces;
  }

  static constexpr uint32_t kSurfaceLightmap = 0x2Cu;         // a byte: the lightmap's number, 0x1F for none
  static constexpr uint32_t kSurfaceReflectionProbe = 0x2Du;  // a byte: the reflection probe's number

 private:
  // the world's record
  static constexpr uint32_t kLightmapCount = 0x16Cu, kLightmapSecondPages = 0x1B0u;
  static constexpr uint32_t kBrushModelCount = 0x1B4u, kBrushModels = 0x1B8u, kSurfaces = 0x2F4u;
  // a brush model's record
  static constexpr uint32_t kBrushModelBytes = 56u, kModelSurfaceCount = 0x30u, kModelFirstSurface = 0x34u;
  // a surface's record, and one vertex of the world
  static constexpr uint32_t kSurfaceBytes = 0x48u, kSurfaceFirstVertex = 0x04u, kSurfaceFirstIndex = 0x0Cu;
  static constexpr uint32_t kVertexBytes = 44u;

  uint32_t Word(uint32_t offset) const { return load_word_(base_, address_ + offset); }

  const uint8_t* base_;
  uint32_t address_;
  LoadWord load_word_;
};
