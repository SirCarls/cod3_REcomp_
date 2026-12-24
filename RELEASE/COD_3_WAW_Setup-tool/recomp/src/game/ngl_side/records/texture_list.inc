// ngl_side/records/texture_list.inc: class TextureList, the textures of one of the game's materials.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// One texture of a material, in the PC's byte order.
struct TextureSlot {
  uint32_t number = 0;            // its place in the list
  uint32_t parameter = 0;         // the shader parameter it is bound to
  uint32_t texture = 0;           // the texture (GameTexture); or a set of looks, or a global, when !holds_texture
  std::array<uint32_t, 6> fetch{};  // how the game's shader samples it (the console's fetch constant)
  uint16_t kinds = 0;             // what the parameter's name says the texture is for (NameKind bits)
  bool under_lightmap = false;    // the parameter is the one that all lightmaps share
  bool holds_texture = false;

  uint32_t Format() const { return fetch[1] & 0x3F; }
};

// A material's texture list (material +0x30), made by the game's 0x82156170 (multiplayer 0x8216E068): the number of
// textures, the number of the material's other values, then the textures, 0x20 bytes each: the effect parameter, the NGL
// texture, then the texture's fetch constant (6 words) as the sampler uses it. The other values follow right after the
// last texture, so only the first word tells where the textures end. Seen (side12): for a rock 4 entries,
// a DXT5 normal map, the lightmap (parameter 0x829114E0; a global texture when the surface has none), a DXT3 color
// map, a DXT1; for the terrain the lightmap first (the whole map in one texture), again under 0x829114E0, then a
// DXT1 color map.
//
//   for (const TextureSlot& slot : TextureList(base, material)) ...
class TextureList {
 public:
  TextureList(uint8_t* base, uint32_t material)
      : record_(RecordShelf<Record>::At(material, [&] { return Record(base, material); })) {}

  const TextureSlot* begin() const { return record_->slots.data(); }
  const TextureSlot* end() const { return record_->slots.data() + record_->count; }

  bool Bound() const { return record_->readable; }       // false before the game has bound the material's textures
  uint32_t Address() const { return record_->address; }  // for the logs

  // The first slot that holds a texture, nullptr when none does
  const TextureSlot* Holding(uint32_t texture) const {
    const TextureSlot* slot = std::find_if(begin(), end(), [&](const TextureSlot& s) { return s.texture == texture; });
    return texture && slot != end() ? slot : nullptr;
  }

  // The first texture whose parameter's name holds `part` (in lower case), 0 when none does
  uint32_t Named(uint8_t* base, const char* part) const {
    for (const TextureSlot& slot : *this) {
      if (slot.under_lightmap || !slot.holds_texture) continue;
      if (Lower(SamplerParameter(base, slot.parameter).TextureName()).find(part) != std::string::npos)
        return slot.texture;
    }
    return 0;
  }

 private:
  static constexpr uint32_t kMostSlots = 8;

  // The only place where the list's bytes are read
  struct Record {
    static constexpr uint32_t kListInMaterial = 0x30, kFirstSlot = 0x08, kSlotBytes = 0x20;
    static constexpr uint32_t kTexture = 0x04, kFetch = 0x08;  // in a slot, after its parameter

    Record(uint8_t* base, uint32_t material) {
      if (!Pointer(material) || !Readable(material + kListInMaterial)) return;
      address = g::ReadU32(base, material + kListInMaterial);
      readable = Readable(address);
      if (!readable) return;
      const uint32_t textures = std::min(g::ReadU32(base, address), kMostSlots);
      iw::layout::GuestView list(g::At(base, address), address, address + kFirstSlot + textures * kSlotBytes);
      while (count < textures) {
        const uint32_t at = address + kFirstSlot + kSlotBytes * count;
        TextureSlot& slot = slots[count];
        slot.number = count;
        slot.parameter = list.U32(at);
        if (!Pointer(slot.parameter)) break;  // not bound yet: the game fills in all parameters at once
        slot.texture = list.U32(at + kTexture);
        for (uint32_t k = 0; k < slot.fetch.size(); ++k) slot.fetch[k] = list.U32(at + kFetch + 4 * k);
        const SamplerParameter parameter(base, slot.parameter);
        slot.kinds = parameter.Kinds();
        slot.under_lightmap = parameter.IsLightmap();
        slot.holds_texture = IsTexture(base, slot.texture);
        ++count;
      }
    }

    uint32_t address = 0;
    bool readable = false;
    uint32_t count = 0;
    std::array<TextureSlot, kMostSlots> slots{};
  };

  const std::shared_ptr<const Record> record_;
};

}  // namespace
}  // namespace cod3::ngl_side
