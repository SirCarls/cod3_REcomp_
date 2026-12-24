// ngl_side/records/texture_list_log.inc: the log of a material's textures (debug settings only).
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// The first materials' sampler lists in full, every texture saved (ngl-side-texture-<address>.ppm), to learn which
// entry is which map: "material M (stride S): 0 T WxH format F, 1 ..." (SaveTexture is below).
void SaveTexture(uint8_t* base, uint32_t texture);

// A name for an effect parameter, if one of its first eight words points to a short printable string ("-" if not).
std::string ParameterName(uint8_t* base, uint32_t parameter) {
  if (!Readable(parameter)) return "-";
  for (uint32_t at = 0; at < 0x20; at += 4) {
    const uint32_t text = g::ReadU32(base, parameter + at);
    // [rexglue-native-mem] 2026-11-11: as before, not the move's memory (a name is effect data, never moved; a hash
    // word that falls there is no name)
    if (!Readable(text & ~3u) || text < 0x82000000u) continue;
    std::string name;
    for (uint32_t k = 0; k < 40; ++k) {
      const uint8_t c = *g::At(base, text + k);  // [rexglue-native/win-port] g::At
      if (c == 0) break;
      if (c < 0x20 || c > 0x7E) {
        name.clear();
        break;
      }
      name += static_cast<char>(c);
    }
    if (name.size() >= 3) return "\"" + name + "\" at +" + std::to_string(at);
  }
  return "-";
}

std::string DeepName(uint8_t* base, uint32_t at);

// side31: the stride-52 lists shown were terrain pieces, not soldiers, so the skinned ones are picked by their vertices
// now: past the first 24 materials, 8 more skinned ones.
void ShowSamplers(uint8_t* base, uint32_t material, uint32_t stride, bool skinned, bool always = false) {
  static std::unordered_set<uint32_t> shown;
  static int skinned_shown = 0;
  if (!Pointer(material) || (shown.count(material) && !always)) return;
  if (!always && shown.size() >= 24 && !(skinned && skinned_shown++ < 8)) return;
  shown.insert(material);
  const TextureList textures(base, material);
  if (!textures.Bound()) return;
  std::string text;
  for (const TextureSlot& slot : textures) {
    const uint32_t parameter = slot.parameter;
    char item[320];
    const std::string texture_name = SamplerParameter(base, parameter).TextureName();
    std::string name = texture_name.empty() ? DeepName(base, parameter) : "<" + texture_name + ">";
    // side32: a soldier's parameter holds the sampler itself (+0 its texture, then the fetch constant), with +0x20 and
    // +0x28 pointers and +0x24 a small number (6): the name is looked for behind those, and the number shown
    for (uint32_t at : {0x20u, 0x28u}) {
      const uint32_t inner = Readable(parameter) ? g::ReadU32(base, parameter + at) : 0;
      if (name == "-" && Pointer(inner) && Readable(inner)) {
        name = DeepName(base, inner);
        if (name != "-") name = "+" + std::to_string(at) + " -> " + name;
      }
    }
    if (Readable(parameter)) name += " #" + std::to_string(g::ReadU32(base, parameter + 0x24));
    if (slot.holds_texture) {
      const GameTexture texture(base, slot.texture);
      std::snprintf(item, sizeof item, "%s%u %08X %ux%u format %u (parameter %08X %s)", text.empty() ? "" : ", ",
                    slot.number, slot.texture, texture.Width(), texture.Height(), slot.Format(), parameter,
                    name.c_str());
      if (GameData(slot.texture)) SaveTexture(base, slot.texture);  // [rexglue-native-mem] 2026-11-11
    } else {
      std::snprintf(item, sizeof item, "%s%u (%08X, not a texture; parameter %08X %s)", text.empty() ? "" : ", ",
                    slot.number, slot.texture, parameter, name.c_str());
    }
    text += item;
  }
  REXLOG_INFO("cod3: ngl side: material {:08X} (stride {}{}): {}", material, stride, skinned ? ", skinned" : "",
              text);
  if (skinned && textures.begin() != textures.end() && Readable(textures.begin()->parameter)) {
    const uint32_t parameter = textures.begin()->parameter;  // a soldier's first parameter in full
    REXLOG_INFO("cod3: ngl side: material {:08X} parameter {:08X}: {} / {}", material, parameter,
                Words(base, parameter, 8), Words(base, parameter + 0x20, 8));
    for (uint32_t at : {0x20u, 0x28u}) {  // and what its two pointers point at
      const uint32_t inner = g::ReadU32(base, parameter + at);
      if (Pointer(inner) && Readable(inner))
        REXLOG_INFO("cod3: ngl side: material {:08X} parameter {:08X} +{:02X} -> {:08X}: {} / {}", material, parameter,
                    at, inner, Words(base, inner, 8), Words(base, inner + 0x20, 8));
    }
  }
}

}  // namespace
}  // namespace cod3::ngl_side
