// ngl_side/09_debug_show_nodes.inc: part 9 of 33 of ngl_side.cpp, 471 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// The material's first texture, looking in its first 0x60 bytes and one pointer deep; 0 for none.
uint32_t MaterialTexture(uint8_t* base, uint32_t material) {
  if (!Pointer(material)) return 0;
  for (uint32_t at = 0; at < 0x60; at += 4) {
    const uint32_t word = g::ReadU32(base, material + at);
    if (IsTexture(base, word)) return word;
  }
  for (uint32_t at = 0; at < 0x60; at += 4) {
    const uint32_t inner = g::ReadU32(base, material + at);
    if (!GameData(inner) || (inner & 3) || inner == material) continue;  // [rexglue-native-mem] 2026-11-11
    for (uint32_t k = 0; k < 0x40; k += 4) {
      const uint32_t word = g::ReadU32(base, inner + k);
      if (IsTexture(base, word)) return word;
    }
  }
  return 0;
}

// side90: the second texture a material holds in its first 0x60 bytes (a cdWorld's lightmap), 0 for none.
uint32_t SecondTexture(uint8_t* base, uint32_t material) {
  if (!Pointer(material)) return 0;
  uint32_t first = 0;
  for (uint32_t at = 0; at < 0x60; at += 4) {
    const uint32_t word = g::ReadU32(base, material + at);
    if (!IsTexture(base, word)) continue;
    if (!first) {
      first = word;
    } else if (word != first) {
      return word;
    }
  }
  return 0;
}

#if defined(COD3_NGL_VK)
std::filesystem::path ScreenshotFolder();
void SavePpm(const std::filesystem::path& path, const uint8_t* rgba, uint32_t width, uint32_t height);
#endif

// A texture saved as a picture (userdata/logs/screenshots/ngl-side-texture-<address>.ppm), to see what it holds.
void SaveTexture(uint8_t* base, uint32_t texture) {
#if defined(COD3_NGL_VK)
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!IsTexture(base, texture) ||
      !Decode(base, g::ReadU32(base, texture + kTextureDirect3D), bgra, width, height, why)) {
    return;
  }
  for (size_t i = 0; i + 3 < bgra.size(); i += 4) std::swap(bgra[i], bgra[i + 2]);
  char name[64];
  std::snprintf(name, sizeof name, "ngl-side-texture-%08X.ppm", texture);
  SavePpm(ScreenshotFolder() / name, bgra.data(), width, height);
#else
  (void)base;
  (void)texture;
#endif
}

// [rexglue-native] 2026-11-11 rn47m (debug): what a texture holds, in a line: its mean red, green, blue and alpha (0 to
// 255) over the whole picture, over its middle quarter and over its top left sixteenth, and how many of its texels
// have alpha 0. For the whole-screen 2D quads (rn47e): a hurt screen's picture that is clear in the middle and red at
// the edges is drawn right by plain alpha blending; one that is opaque everywhere is not.
std::string TextureStats(uint8_t* base, uint32_t texture) {
#if defined(COD3_NGL_VK)
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!IsTexture(base, texture) ||
      !Decode(base, g::ReadU32(base, texture + kTextureDirect3D), bgra, width, height, why) || !width || !height) {
    return "not decoded" + (why.empty() ? std::string() : " (" + why + ")");
  }
  auto mean = [&](uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    uint64_t sum[4] = {0, 0, 0, 0}, count = 0;
    for (uint32_t y = y0; y < y1; ++y) {
      for (uint32_t x = x0; x < x1; ++x) {
        const uint8_t* p = &bgra[(static_cast<size_t>(y) * width + x) * 4];
        sum[0] += p[2];
        sum[1] += p[1];
        sum[2] += p[0];
        sum[3] += p[3];
        ++count;
      }
    }
    char text[64];
    if (!count) count = 1;
    std::snprintf(text, sizeof text, "%u %u %u %u", static_cast<unsigned>(sum[0] / count),
                  static_cast<unsigned>(sum[1] / count), static_cast<unsigned>(sum[2] / count),
                  static_cast<unsigned>(sum[3] / count));
    return std::string(text);
  };
  size_t clear = 0;
  for (size_t i = 3; i < bgra.size(); i += 4) clear += bgra[i] == 0;
  return "whole " + mean(0, 0, width, height) + ", middle " +
         mean(width * 3 / 8, height * 3 / 8, width * 5 / 8, height * 5 / 8) + ", top left " +
         mean(0, 0, width / 4, height / 4) + "; " + std::to_string(clear) + " of " +
         std::to_string(static_cast<size_t>(width) * height) + " texels clear";
#else
  (void)base;
  (void)texture;
  return std::string();
#endif
}

// A generic surface in full, for the first few: the surface's buffers, its format, its first vertex bytes and
// indices, so the guesses at the top can be checked.
void ShowSurface(uint8_t* base, uint32_t node, int& shown) {
  if (shown >= kShownSurfaces) return;
  ++shown;
  const uint32_t surface = g::ReadU32(base, node + kNodeSurface);
  if (!Pointer(surface)) return;
  REXLOG_INFO("cod3: ngl side: surface {:08X} (node {:08X}, object {:08X}, material {:08X})", surface, node,
              g::ReadU32(base, node + kNodeObject), g::ReadU32(base, node + kNodeMaterial));
  for (uint32_t row = 0; row < 0x80; row += 0x20) {
    REXLOG_INFO("cod3: ngl side: surface {:08X} +{:02X}: {}", surface, row, Words(base, surface + row, 8));
  }
  for (uint32_t k = 0; k < 2; ++k) {
    const uint32_t buffer = g::ReadU32(base, surface + kSurfaceBuffers + 0x10 * k);
    if (!Pointer(buffer)) continue;
    REXLOG_INFO("cod3: ngl side: surface {:08X} buffer {}: {:08X}: {}", surface, k, buffer, Words(base, buffer, 8));
    const uint32_t f0 = g::ReadU32(base, buffer + kBufferFetch);
    const uint32_t data = GuestAddress((f0 & 3) == 3 ? f0 & ~3u : f0);
    if (Physical(data)) {
      for (uint32_t row = 0; row < 0x60; row += 0x20) {
        REXLOG_INFO("cod3: ngl side: surface {:08X} buffer {} data {:08X} +{:02X}: {}", surface, k, data, row,
                    Words(base, data + row, 8));
      }
    }
  }
  const uint32_t material = g::ReadU32(base, node + kNodeMaterial);
  const uint32_t texture = MaterialTexture(base, material);
  REXLOG_INFO("cod3: ngl side: surface {:08X} material {:08X}: texture {:08X} ({}x{}); all: {}", surface, material,
              texture, Pointer(texture) ? g::ReadU32(base, texture + kTextureWidth) : 0,
              Pointer(texture) ? g::ReadU32(base, texture + kTextureHeight) : 0,
              Pointer(material) ? MaterialTextures(base, material) : std::string("-"));
  if (Pointer(material)) {
    for (uint32_t at : {0x28u, 0x30u, 0x54u}) {
      const uint32_t inner = g::ReadU32(base, material + at);
      if (!GameData(inner) || (inner & 3)) continue;  // [rexglue-native-mem] 2026-11-11
      for (uint32_t row = 0; row < 0x60; row += 0x20) {
        REXLOG_INFO("cod3: ngl side: material {:08X} +{:02X} -> {:08X} +{:02X}: {}", material, at, inner, row,
                    Words(base, inner + row, 8));
      }
    }
  }
  const Samplers samplers = MaterialSamplers(base, material, false);  // (the listing: as for a solid)
  // dumpgate: the pictures only with cod3_debug_ngl_side. ShowSurface runs from TakeScene, at the list send on the
  // game's thread in every native game, for the first surfaces after a load.
  if (DebugDumps()) {
    SaveTexture(base, texture);
    SaveTexture(base, samplers.color);
    SaveTexture(base, samplers.lightmap);
  }
  REXLOG_INFO("cod3: ngl side: surface {:08X}: color map {:08X}, lightmap {:08X}", surface, samplers.color,
              samplers.lightmap);
  for (const TextureSlot& slot : TextureList(base, material)) {
    const uint32_t parameter = slot.parameter;
    if (!GameData(parameter) || (parameter & 3)) break;  // [rexglue-native-mem] 2026-11-11
    std::string name;
    for (uint32_t at = 0; at < 0x20 && name.empty(); at += 4) {  // a name the parameter points to, if any
      const uint32_t text = g::ReadU32(base, parameter + at);
      if (!Physical(text) && !(text >= 0x82000000u && text < kImageEnd)) continue;
      const char* c = reinterpret_cast<const char*>(g::At(base, text));  // [rexglue-native/win-port] g::At
      size_t n = 0;
      while (n < 32 && c[n] >= 32 && c[n] < 127) ++n;
      if (n >= 4 && c[n] == 0) name.assign(c, n);
    }
    REXLOG_INFO("cod3: ngl side: sampler {} parameter {:08X} \"{}\": {}", slot.number, parameter, name,
                Words(base, parameter, 8));
  }
  const uint32_t object = g::ReadU32(base, node + kNodeObject);
  if (Pointer(object)) {
    REXLOG_INFO("cod3: ngl side: object {:08X} textures: {}", object, MaterialTextures(base, object, 0xC0));
  }
  const uint32_t format = g::ReadU32(base, surface + kSurfaceFormat);
  if (Pointer(format)) {
    REXLOG_INFO("cod3: ngl side: surface {:08X} format {:08X}: {} / {}", surface, format, Words(base, format, 8),
                Words(base, format + 0x20, 8));
    const uint32_t elements = g::ReadU32(base, format + kFormatElements);
    REXLOG_INFO("cod3: ngl side: surface {:08X} vertex elements {:08X}: {} / {}", surface, elements,
                Words(base, elements, 8), Words(base, elements + 0x20, 8));
  }
}

void ShowSurface(uint8_t* base, uint32_t node) {
  static int shown = 0;
  ShowSurface(base, node, shown);
}

// Step 4's first look: the first node of each other kind (the 3D ones), once: its vtable's first eight entries (Render
// is +8), its first 0x60 bytes, and its scene's +0x100..+0x1FF (where Big Red One keeps the projection and view).
// A tree or grass node in depth, for the first few (step 4's next part): the node, then every block its words point to
// (0x40 bytes), and one level further for the Direct3D buffers among them (common word 0x00200001 vertex,
// 0x20200002 index), to find where SpeedTree keeps its geometry.
// The grass node, once (side55-57): +0x0C the grass object G, +0x10 the patch set. G's first word is the grass
// manager M that 0x823F6DF0 works with: M+0x00 the NGL material N, +0x04 and +0x28 the shared vertex and index
// buffers (+0x24 7000 vertices, +0x2C 8000 indices), +0x4C the spacing, +0x50 and +0x54 the samplers, +0x58 to +0xC4
// N's other parameters (kind at +0x10: 3 a float, 4 four, 0xB a sampler; value at +0x14), +0x194..+0x19C. N: +0x30
// NGL's parameter list (+0x04 name, +0x0C next, +0x10 kind, +0x14 value), +0x1C its value block, +0x0C's +0x0C its
// pass, whose compiled constant uploads (+0xDC) are lists at +0x80, +0xC0, +0x100 and +0x140 of {slot, offset, a
// SET_CONSTANT packet's 32 bytes} (0x82154DC0: the value is at the slot's base + offset; slot 1 is N+0x1C's block,
// slot 2 NGL's globals at 0x8290E9AC). The set: +0x04 the list of patches (count at +0x0E), each naming its cell
// (+0x0C, an index into the set's +0x00 list of {kind, data} pairs).
void ShowGrass(uint8_t* base, uint32_t node) {
  static bool shown = false;
  if (shown) return;
  shown = true;
  auto readable = [](uint32_t a) {  // [rexglue-native-mem] 2026-11-11: ReadableHere (the heap is let through here)
    return ReadableHere(a) || (!(a & 3) && a >= 0x40000000u && a < 0x80000000u && MemoryIsThere(a));
  };
  auto floats = [base](uint32_t at, int count) {
    std::string text;
    char item[24];
    for (int k = 0; k < count; ++k) {
      std::snprintf(item, sizeof item, "%s%.4g", k ? " " : "", g::ReadF32(base, at + 4u * static_cast<uint32_t>(k)));
      text += item;
    }
    return text;
  };
  const uint32_t object = g::ReadU32(base, node + 0x0C), set = g::ReadU32(base, node + 0x10);
  const uint32_t material = readable(object) ? g::ReadU32(base, object) : 0;
  REXLOG_INFO("cod3: ngl side: grass node {:08X}: {}; object {:08X}, material {:08X}, patch set {:08X}", node,
              Words(base, node, 8), object, material, set);
  if (readable(material)) {
    for (uint32_t row = 0; row < 0x1C0; row += 0x20) {
      REXLOG_INFO("cod3: ngl side: grass material +{:03X}: {}", row, Words(base, material + row, 8));
    }
    for (uint32_t at = 0x50; at <= 0xC4; at += 4) {
      const uint32_t parameter = g::ReadU32(base, material + at);
      if (!readable(parameter)) continue;
      const uint32_t value = g::ReadU32(base, parameter + 0x14);
      REXLOG_INFO("cod3: ngl side: grass material +{:03X} -> parameter {:08X}: {}; value {:08X}: {} ({})", at,
                  parameter, Words(base, parameter, 8), value, readable(value) ? Words(base, value, 4) : "-",
                  readable(value) ? floats(value, 4) : "-");
    }
    const uint32_t spacing = g::ReadU32(base, material + 0x4C);
    if (readable(spacing)) REXLOG_INFO("cod3: ngl side: grass spacing {:08X}: {}", spacing, floats(spacing, 8));
    REXLOG_INFO("cod3: ngl side: grass material +190: {}", floats(material + 0x190, 4));
    const uint32_t ngl = g::ReadU32(base, material);
    if (!readable(ngl)) return;
    REXLOG_INFO("cod3: ngl side: grass NGL material {:08X}: {} / {}", ngl, Words(base, ngl, 8),
                Words(base, ngl + 0x20, 8));
    int listed = 0;
    for (uint32_t p = g::ReadU32(base, ngl + 0x30); readable(p) && listed < 40;
         p = g::ReadU32(base, p + 0x0C), ++listed) {
      const uint32_t name = g::ReadU32(base, p + 0x04), value = g::ReadU32(base, p + 0x14);
      const char* text =  // [rexglue-native/win-port] g::At
          readable(name) ? reinterpret_cast<const char*>(g::At(base, name + 4)) : "";
      REXLOG_INFO("cod3: ngl side: grass parameter {:08X} \"{}\": kind {:X}; {}; value {:08X}: {}", p,
                  std::string(text, strnlen(text, 48)), g::ReadU32(base, p + 0x10), Words(base, p, 8), value,
                  readable(value) ? floats(value, 4) : "-");
    }
    const uint32_t holder = g::ReadU32(base, ngl + 0x0C);
    const uint32_t pass = readable(holder) ? g::ReadU32(base, holder + 0x0C) : 0;
    const uint32_t compiled = readable(pass) ? g::ReadU32(base, pass + 0xDC) : 0;
    REXLOG_INFO("cod3: ngl side: grass pass {:08X} (+0xD0 {:X}, +0x18 {:X}, +0xA4 {:X}), compiled {:08X}", pass,
                readable(pass) ? g::ReadU32(base, pass + 0xD0) : 0, readable(pass) ? g::ReadU32(base, pass + 0x18) : 0,
                readable(pass) ? g::ReadU32(base, pass + 0xA4) : 0, compiled);
    if (readable(compiled)) {
      for (uint32_t row = 0; row < 0x180; row += 0x20) {
        REXLOG_INFO("cod3: ngl side: grass compiled +{:03X}: {}", row, Words(base, compiled + row, 8));
      }
    }
    const uint32_t bases[8] = {0, g::ReadU32(base, ngl + 0x1C), g::ReadU32(base, kCurrentScene), kPassBase3,
                               kPassBase4, 0, kPassBase6, g::ReadU32(base, kPassBase7Pointer)};
    for (uint32_t list = 0x80; readable(compiled) && list <= 0x140; list += 0x40) {
      const uint32_t at = compiled + list;
      const uint32_t vectors = g::ReadU32(base, at + 0x34), entries = g::ReadU32(base, at + 0x38);
      REXLOG_INFO("cod3: ngl side: grass constants +{:03X}: {} / {} ({} vectors)", list, Words(base, at, 8),
                  Words(base, at + 0x20, 8), vectors);
      // The float constants (0x82155EC0): a SET_CONSTANT packet's header at +0x10 (its first register x 4 at +0x1C),
      // then one {byte offset into the bases, offset} pair a vector at +0x20 (+0x08 the number of vectors).
      const uint32_t count = g::ReadU32(base, at + 0x08), rows = g::ReadU32(base, at + 0x20);
      const uint32_t first = (g::ReadU32(base, at + 0x1C) & 0x7FF) / 4;
      for (uint32_t k = 0; k < count && k < 96 && readable(rows); ++k) {
        const uint32_t slot = g::ReadU32(base, rows + 8 * k) / 4, offset = g::ReadU32(base, rows + 8 * k + 4);
        const uint32_t value = ((slot < 8 ? bases[slot] : 0) + offset) & ~15u;
        REXLOG_INFO("cod3: ngl side: grass c{}: slot {} +{:X} -> {:08X}: {}", first + k, slot, offset, value,
                    readable(value) ? floats(value, 4) : "-");
      }
      for (uint32_t k = 0; k < vectors && k < 48 && readable(entries); ++k) {
        const uint32_t e = entries + 48 * k, slot = g::ReadU32(base, e), offset = g::ReadU32(base, e + 4);
        const uint32_t value = (slot < 8 ? bases[slot] : 0) + offset;
        REXLOG_INFO("cod3: ngl side: grass constant {}: slot {} +{:X}; packet {} / {}; value {:08X}: {}", k, slot,
                    offset, Words(base, e + 16, 4), Words(base, e + 32, 4), value,
                    readable(value & ~15u) ? floats(value & ~15u, 8) : "-");
      }
    }
  }
  if (!readable(set)) return;
  REXLOG_INFO("cod3: ngl side: grass patch set: {}", Words(base, set, 8));
  const uint32_t cells = g::ReadU32(base, set), list = g::ReadU32(base, set + 4);
  const uint32_t count = g::ReadU32(base, set + 0x0C) & 0xFFFF;
  for (uint32_t k = 0; k < count && k < 4 && readable(list); ++k) {
    const uint32_t patch = g::ReadU32(base, list + 4 * k);
    if (!readable(patch)) continue;
    const uint32_t cell = cells + 8 * (g::ReadU32(base, patch + 0x0C) >> 16);
    const uint32_t kind = g::ReadU32(base, cell), data = g::ReadU32(base, cell + 4);
    const uint32_t descriptor = readable(kind) ? g::ReadU32(base, kind) : 0;
    const uint32_t first = g::ReadU32(base, patch);
    REXLOG_INFO("cod3: ngl side: grass patch {} of {} ({:08X}): {} ({}), +0 -> {}; cell kind {:08X} -> {:08X}: {} "
                "({}); data {:08X}: {}",
                k, count, patch, Words(base, patch, 4), floats(patch, 4), readable(first) ? Words(base, first, 2) : "-",
                kind, descriptor, readable(descriptor) ? Words(base, descriptor, 8) : "-",
                readable(descriptor) ? floats(descriptor, 8) : "-", data, readable(data) ? Words(base, data, 8) : "-");
  }
}

void ShowTree(uint8_t* base, uint32_t node) {
  static int shown = 0;
  if (shown >= 3) return;
  ++shown;
  // the node's record (+0x0C: kind, two words, the tree) and the tree in depth
  const uint32_t record = g::ReadU32(base, node + 0x0C);
  const uint32_t tree = Readable(record) ? g::ReadU32(base, record + 0x0C) : 0;
  if (Readable(tree)) {
    for (uint32_t row = 0; row < 0x100; row += 0x20) {
      REXLOG_INFO("cod3: ngl side: tree {:08X} +{:02X}: {}", tree, row, Words(base, tree + row, 8));
    }
    int followed = 0;
    for (uint32_t at = 0; at < 0x100 && followed < 12; at += 4) {
      const uint32_t inner = g::ReadU32(base, tree + at);
      if (!Readable(inner) || inner == tree) continue;
      ++followed;
      REXLOG_INFO("cod3: ngl side: tree {:08X} +{:02X} -> {:08X}: {} / {}", tree, at, inner, Words(base, inner, 8),
                  Words(base, inner + 0x20, 8));
    }
    for (uint32_t row = 0x100; row < 0x400; row += 0x20) {
      REXLOG_INFO("cod3: ngl side: tree {:08X} +{:03X}: {}", tree, row, Words(base, tree + row, 8));
    }
    // What the branch and frond draws use (sub_823F5C80, sub_823F5868 draw through sub_820C7818): a vertex buffer,
    // index buffers and strip lengths by level of detail, the vertex count, and a vertex format kept in a global
    // ({0x74, 0x4C or 0x6C, ?, declaration}; side23). The buffers, their D3D headers and the declarations sit in the
    // heap's virtual pages (0x4xxxxxxx), followed here only where the game's draw follows them.
    struct Part {
      const char* name;
      uint32_t buffer, index_buffers, lengths, vertices, format;
    };
    const Part parts[] = {{"branches", 0x1C8, 0x1CC, 0x1D0, 0x54, kBranchFormat},
                          {"fronds", 0x1D4, 0x1D8, 0x1DC, 0xAC, kFrondFormat},
                          {"leaves' format", 0, 0, 0, 0, kLeafFormat}};
    auto heap = [](uint32_t a) { return !(a & 3) && a >= 0x40000000u && a < 0x80000000u; };
    for (const Part& part : parts) {
      const uint32_t declaration = g::ReadU32(base, part.format + 8);
      REXLOG_INFO("cod3: ngl side: tree {:08X} {}: format {} -> {} / {} / {} / {}", tree, part.name,
                  Words(base, part.format, 3), heap(declaration) ? Words(base, declaration, 8) : std::string("-"),
                  heap(declaration) ? Words(base, declaration + 0x20, 8) : std::string("-"),
                  heap(declaration) ? Words(base, declaration + 0x40, 8) : std::string("-"),
                  heap(declaration) ? Words(base, declaration + 0x60, 8) : std::string("-"));
      if (!part.buffer) continue;
      const uint32_t buffer = g::ReadU32(base, tree + part.buffer);
      const uint32_t index_buffers = g::ReadU32(base, tree + part.index_buffers);
      REXLOG_INFO("cod3: ngl side: tree {:08X} {}: buffer {:08X}: {}", tree, part.name, buffer,
                  heap(buffer) ? Words(base, buffer, 12) : std::string("-"));
      if (heap(buffer)) {
        const uint32_t data = GuestAddress(g::ReadU32(base, buffer + kBufferFetch) & ~3u);
        if (Physical(data)) {
          REXLOG_INFO("cod3: ngl side: tree {:08X} {} first vertices: {} / {} / {} / {}", tree, part.name,
                      Words(base, data, 8), Words(base, data + 0x20, 8), Words(base, data + 0x40, 8),
                      Words(base, data + 0x60, 8));
        }
      }
      const uint32_t first = Readable(index_buffers) ? g::ReadU32(base, index_buffers) : 0;
      if (heap(first)) {
        const uint32_t data = GuestAddress(g::ReadU32(base, first + 0x18));
        REXLOG_INFO("cod3: ngl side: tree {:08X} {} index buffer 0 {:08X}: {}; first indices {} / {}", tree,
                    part.name, first, Words(base, first, 12), Physical(data) ? Words(base, data, 8) : std::string("-"),
                    Physical(data) ? Words(base, data + 0x20, 8) : std::string("-"));
      }
    }
    for (const uint32_t at : {0x2B0u, 0x2B8u, 0x2CCu, 0x2E8u}) {  // the textures the draws set
      const uint32_t texture = g::ReadU32(base, tree + at);
      // [rexglue-native-mem] 2026-11-11: ReadableHere (the heap is let through here, so no refusal to note)
      REXLOG_INFO("cod3: ngl side: tree {:08X} +{:03X} texture {:08X}: {}", tree, at, texture,
                  ReadableHere(texture) || heap(texture) ? Words(base, texture, 12) : std::string("-"));
    }
    // The leaves (sub_823F5028): a level's record (72 bytes, a list at tree +0xF8: +4 its vertex buffer's number in
    // the list at tree +0x1E0, +8 its leaf count) drawn as a triangle list of six vertices a leaf (sub_820C78D0),
    // format 0x82A1B8DC (stride 0x6C).
    const uint32_t levels = g::ReadU32(base, tree + 0xF8), buffers = g::ReadU32(base, tree + 0x1E0);
    for (uint32_t level = 0; level < 2 && Readable(levels); ++level) {
      const uint32_t record = levels + 72 * level;
      REXLOG_INFO("cod3: ngl side: tree {:08X} leaves level {}: {} / {} / {}", tree, level, Words(base, record, 8),
                  Words(base, record + 0x20, 8), Words(base, record + 0x40, 2));
    }
    const uint32_t buffer = Readable(buffers) ? g::ReadU32(base, buffers) : 0;
    REXLOG_INFO("cod3: ngl side: tree {:08X} leaves: buffers {:08X} ({}), buffer 0 {:08X} ({})", tree, buffers,
                Readable(buffers) ? Words(base, buffers, 4) : std::string("-"), buffer,
                heap(buffer) ? Words(base, buffer, 8) : std::string("-"));
    if (heap(buffer)) {
      const uint32_t data = GuestAddress(g::ReadU32(base, buffer + kBufferFetch) & ~3u);
      for (uint32_t v = 0; v < 6 && Physical(data); ++v) {  // the first leaf's six vertices
        REXLOG_INFO("cod3: ngl side: tree {:08X} leaf vertex {}: {} / {} / {} / {}", tree, v,
                    Words(base, data + 0x6C * v, 8), Words(base, data + 0x6C * v + 0x20, 8),
                    Words(base, data + 0x6C * v + 0x40, 8), Words(base, data + 0x6C * v + 0x60, 3));
      }
    }
  }
  for (uint32_t row = 0; row < 0x80; row += 0x20) {
    REXLOG_INFO("cod3: ngl side: tree node {:08X} +{:02X}: {}", node, row, Words(base, node + row, 8));
  }
  for (uint32_t at = 4; at < 0x80; at += 4) {
    const uint32_t block = g::ReadU32(base, node + at);
    if (!Readable(block) || block == node) continue;
    REXLOG_INFO("cod3: ngl side: tree node {:08X} +{:02X} -> {:08X}: {} / {}", node, at, block, Words(base, block, 8),
                Words(base, block + 0x20, 8));
    for (uint32_t k = 0; k < 0x40; k += 4) {
      const uint32_t inner = g::ReadU32(base, block + k);
      if (!Readable(inner)) continue;
      const uint32_t common = g::ReadU32(base, inner);
      if (common == 0x00200001u || common == 0x20200002u) {
        REXLOG_INFO("cod3: ngl side: tree node {:08X} +{:02X} -> +{:02X}: {} buffer {:08X}: {}", node, at, k,
                    common == 0x00200001u ? "vertex" : "index", inner, Words(base, inner, 8));
      }
    }
  }
}

void ShowNode(uint8_t* base, uint32_t scene, uint32_t node, uint32_t vtable) {
  static std::unordered_set<uint32_t> shown;
  static bool scene_shown = false;
  if (shown.size() >= 8 || !shown.insert(vtable).second) return;
  auto words = [base](uint32_t at, uint32_t count) {
    std::string text;
    char item[12];
    for (uint32_t k = 0; k < count; ++k) {
      std::snprintf(item, sizeof item, "%s%08X", k ? " " : "", g::ReadU32(base, at + 4 * k));
      text += item;
    }
    return text;
  };
  REXLOG_INFO("cod3: ngl side: node kind {:08X}: vtable {}", vtable, Pointer(vtable) ? words(vtable, 8) : "?");
  for (uint32_t row = 0; row < 0x60; row += 0x20) {
    REXLOG_INFO("cod3: ngl side: node {:08X} (kind {:08X}) +{:02X}: {}", node, vtable, row, words(node + row, 8));
  }
  if (!scene_shown && Pointer(scene)) {
    scene_shown = true;
    for (uint32_t row = 0x100; row < 0x200; row += 0x20) {
      REXLOG_INFO("cod3: ngl side: scene {:08X} +{:03X}: {}", scene, row, words(scene + row, 8));
    }
  }
  // the generic surface node (Render 0x82143F70): its object, surface and material, and the globals its pass setup
  // (0x821563A8) hands the effect system (0x829118E0, 0x829112A0), to find the transforms and the camera
  if (vtable == kGenericNode) {
    const uint32_t object = g::ReadU32(base, node + 0x0C), surface = g::ReadU32(base, node + 0x10);
    const uint32_t material = g::ReadU32(base, node + 0x14);
    const struct {
      const char* what;
      uint32_t at, bytes;
    } blocks[] = {{"object", object, 0xC0},     {"surface", surface, 0x80},    {"material", material, 0x60},
                  {"pass base 3", kPassBase3, 0x140}, {"pass base 4", kPassBase4, 0x40}};
    for (const auto& b : blocks) {
      if (!Pointer(b.at)) continue;
      for (uint32_t row = 0; row < b.bytes; row += 0x20) {
        REXLOG_INFO("cod3: ngl side: {} {:08X} +{:03X}: {}", b.what, b.at, row, words(b.at + row, 8));
      }
    }
  }
}

// [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2, debug, off): what the second tracer reads on the
// game's thread at each list send, before the frame is taken (limits::AtListSend calls AtListSend below), kept by the
// frame number the list is drawn as, for flicker::Note on the thread that draws it (helpers/tracer2/DESIGN.md A, D, E,
// 3e). Every read goes through ReadableHere (the physical views, the image, the moved memory): a block the game keeps
// elsewhere reads as 0 and the summary says how many records it found. Nothing here writes game memory.
namespace trace2 {
bool On() { return REXCVAR_GET(cod3_debug_flicker_trace2) > 0; }

}  // namespace trace2
}  // namespace
}  // namespace cod3::ngl_side
