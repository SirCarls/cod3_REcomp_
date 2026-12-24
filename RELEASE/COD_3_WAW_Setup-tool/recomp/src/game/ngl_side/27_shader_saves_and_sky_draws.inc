// ngl_side/27_shader_saves_and_sky_draws.inc: part 27 of 33 of ngl_side.cpp, 1475 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

// The grass (from 2026-11-05 15:40). GrassRenderNode__vfunc_2 (0x823F79B0) runs 0x823F6DF0, which for each patch sets
// its samplers and origin and calls 0x823F1C70: one Direct3D draw of a triangle strip whose count comes from the
// patch and its distance, returning to kGrassDrawReturn. The blades are made by the vertex shader, so for ngl_vk to
// draw them the draws from the kGrassDrawProbed-th on (kGrassDrawsLogged of them) log the device's constants, and the
// first of them also its fetch constants and saves, in the screenshot folder, both shaders and every vertex buffer it
// fetches from (ngl-side-grass-*.bin, as in guest memory). A run with dump_shaders set has the SDK's disassembly of
// the same microcode to match them against.
//
// A shader object (CreateVertexShader 0x822E68D8; the load at 0x822FB4B0, which sends them with IM_LOAD): a header
// (the vertex shader's at +0x368, the pixel shader's at +0x28) with +0x00 flags, +0x04 its own size, +0x08 the
// microcode block's size and +0x18 (+0x20 for the vertex shader's second variant, flag 0x20) the offset, from the
// header, of {microcode offset in the block, microcode size in bytes}; the block's address is at +0x1C (vertex) or
// +0x18 (pixel).
#if defined(COD3_MP)
// [waw-decomp] 2026-11-23: A() gives the build's own address (tools/discmap); USA: the same.
constexpr uint32_t kGrassDrawReturn = A(0x8240B794);  // the same call in 0x8240B6E8 (cod3mp's 0x823F1C70), +0xAC
#else
constexpr uint32_t kGrassDrawReturn = 0x823F1D1C;
#endif
constexpr int kGrassDrawProbed = 300;
constexpr int kGrassDrawsLogged = 4;
constexpr uint32_t kDeviceFetchConstants = 0x0400;  // 32 of 24 bytes (six words: one texture or three vertex)
constexpr int kFetchConstants = 32;
constexpr uint32_t kFetchConstantBytes = 24;
constexpr uint32_t kDevicePixelShader = 0x3080;
constexpr uint32_t kDeviceVertexShader = 0x3084;
constexpr uint32_t kDeviceIndexBuffer = 0x2F84;
constexpr uint32_t kShaderFlags = 0x00, kShaderHeaderBytes = 0x04, kShaderBlockBytes = 0x08;
constexpr uint32_t kShaderMicrocode = 0x18;  // + 8 × variant
constexpr uint32_t kShaderSecondVariant = 0x20;
constexpr uint32_t kMaxShaderBytes = 0x10000;
constexpr uint32_t kMaxVertexBufferBytes = 0x100000;

std::atomic<int> g_grass_draws{0};

// Saves bytes of guest memory at address, as they are, to name in the screenshot folder.
void SaveGuestBytes(uint8_t* base, uint32_t address, uint32_t bytes, const std::string& name) {
  // [acct2-bro] 2026-11-14 rn89b: a diagnostic file, only with cod3_debug_ngl_side (t106: 47 of them were written in
  // a plain run, from the worker, while the level's first frames were drawn)
  if (!REXCVAR_GET(cod3_debug_ngl_side)) return;
#if defined(COD3_NGL_VK)
  NoteDebugDumps();  // [rexglue-native thread2] 2026-12-01 dumpgate
  const std::filesystem::path path = ScreenshotFolder() / name;
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(g::At(base, address)), bytes);  // [rexglue-native/win-port] g::At
  REXLOG_INFO("cod3: ngl side: grass: saved {} bytes at {:08X} to {}", bytes, address,
              cod3::PathToUtf8(path));  // [rexglue-native-platform] 2026-11-16 UTF-8, not path::string()
#else
  (void)base;
  REXLOG_INFO("cod3: ngl side: grass: {} not saved ({} bytes at {:08X}): this build has no ngl_vk", name, bytes,
              address);
#endif
}

// prefix names the saved files (side93: the grass's, and the mesh sections' for the haze): <prefix>-vs/-ps-*.bin.
void SaveShader(uint8_t* base, uint32_t shader, uint32_t header_at, uint32_t block_at, bool vertex,
                const std::string& prefix) {
  const char* kind = vertex ? "vertex" : "pixel";
  if (!DeviceReadable(shader)) {
    REXLOG_INFO("cod3: ngl side: {}: no {} shader ({:08X})", prefix, kind, shader);
    return;
  }
  const uint32_t header = shader + header_at;
  const uint32_t flags = g::ReadU32(base, header + kShaderFlags);
  const uint32_t header_bytes = g::ReadU32(base, header + kShaderHeaderBytes);
  const uint32_t block = g::ReadU32(base, shader + block_at);
  const uint32_t block_bytes = g::ReadU32(base, header + kShaderBlockBytes);
  std::string variants;
  char item[64];
  const int count = vertex && (flags & kShaderSecondVariant) ? 2 : 1;
  for (int v = 0; v < count; ++v) {
    const uint32_t entry = header + g::ReadU32(base, header + kShaderMicrocode + 8 * static_cast<uint32_t>(v));
    std::snprintf(item, sizeof item, "%smicrocode +%X (%u bytes)", v ? ", " : "", g::ReadU32(base, entry),
                  g::ReadU32(base, entry + 4));
    variants += item;
  }
  REXLOG_INFO("cod3: ngl side: {}: {} shader {:08X}: flags {:08X}, header {} bytes, block {:08X} ({} bytes), {}; "
              "object: {}",
              prefix, kind, shader, flags, header_bytes, block, block_bytes, variants, Words(base, shader, 0x10));
  const std::string name = prefix + (vertex ? "-vs" : "-ps");
  if (header_bytes > 0 && header_bytes <= kMaxShaderBytes) {
    SaveGuestBytes(base, header, header_bytes, name + "-header.bin");
  }
  if (Physical(block) && block_bytes > 0 && block_bytes <= kMaxShaderBytes) {
    SaveGuestBytes(base, block, block_bytes, name + "-block.bin");
  }
}

// [acct2-decomp] 2026-11-12 stage 5: Direct3D's own copies of what is bound (the device's fetch constants) are cut to
// the console's 29 bits when the game binds (D3DDevice_SetTexture 0x822EBE40, SetStreamSource 0x822E9208), so for
// data in the moved streaming pool they name another place. The device also keeps the bound objects themselves (the
// textures from +0x2FF0, 4 bytes a sampler; stream 0's vertex buffer at +0x2F9C: docs/COD3_D3D.md, memory-360's
// notes), and their headers hold the address whole.
// DeviceTextureWhole: a sampler's six fetch words as read from the device, with the address words (1 and 5) made
// whole again when the bound texture's header is in the moved pool and cuts to what the device has. DeviceVertexWord:
// the same for stream 0's vertex fetch word (the device's has the stream's offset added). Anything else, and
// everything while the pool isn't moved, stays as the device has it. Counted for the log: how often a bound header
// agreed with the device, how often it was in the pool, and how often none agreed although the device's address
// could be the pool's (the first of those are logged: they would be drawn from the wrong memory).
constexpr uint32_t kDeviceTextures = 0x2FF0, kDeviceStreams = 0x2F9C;
// textures, vertex words: made whole / agreeing with a header elsewhere / no agreeing header, and the device's
// address can't be the pool's / no agreeing header, and it could be (the case that would be drawn wrong)
std::atomic<uint64_t> g_device_names[2][4];

void NoteDeviceName(int kind, int what) {
  g_device_names[kind][what].fetch_add(1, std::memory_order_relaxed);
  static std::atomic<uint64_t> noted{0};
  const uint64_t n = noted.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n == 1000 || n % 200000 == 0) {
    const auto count = [](int k, int i) { return g_device_names[k][i].load(std::memory_order_relaxed); };
    REXLOG_INFO("cod3: ngl side: stage 5: device fetch constants read so far: textures {} made whole from the bound "
                "header (in the moved pool), {} agreeing with it elsewhere, {} with no agreeing header and not the "
                "pool's, {} with none that could be the pool's; vertex words {} / {} / {} / {}",
                count(0, 0), count(0, 1), count(0, 2), count(0, 3), count(1, 0), count(1, 1), count(1, 2),
                count(1, 3));
  }
}

// Whether a physical address as the device has it (cut to 29 bits) is what some address in the moved pool cuts to.
bool CouldBeMovedPool(uint32_t physical, const cod3::native_memory::PoolStats& pool) {
  uint32_t address = (pool.start & 0xE0000000u) | (physical & 0x1FFFFFFFu);
  if (address < pool.start) address += 0x20000000u;
  return address >= pool.start && address < pool.end;
}

void DeviceTextureWhole(uint8_t* base, uint32_t device, uint32_t sampler, uint32_t fetch[6]) {
  const cod3::native_memory::PoolStats pool = cod3::native_memory::Pool();
  if (!pool.moved || (fetch[0] & 3) != 2) return;
  const uint32_t texture = sampler < 26 ? g::ReadU32(base, device + kDeviceTextures + 4 * sampler) : 0;
  uint32_t header[6] = {};
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 without ngl_vk: no ReadFetch
  bool agreed = DeviceReadable(texture) && ReadFetch(base, texture, header), whole = false;
#else
  bool agreed = false, whole = false;
  (void)header;
#endif
  // a header's address as Direct3D makes the device's from it when the game binds (D3DDevice_SetTexture): the low 29
  // bits, and 4 KB more for an address in the 0xE0000000 view
  const auto cut = [](uint32_t word) {
    return ((word & 0x1FFFF000u) + (((word >> 20) + 0x200u) & 0x1000u)) & 0x1FFFF000u;
  };
  for (int word : {1, 5}) {
    if (cut(header[word]) != (fetch[word] & 0x1FFFF000u)) agreed = false;
  }
  if (agreed) {
    for (int word : {1, 5}) {
      if (!cod3::native_memory::InMovedPool(header[word])) continue;
      fetch[word] = (fetch[word] & 0x1FFFFFFFu) | (header[word] & 0xE0000000u);
      whole = true;
    }
    NoteDeviceName(0, whole ? 0 : 1);
    return;
  }
  const bool could = CouldBeMovedPool(fetch[1] & 0x1FFFF000u, pool);
  NoteDeviceName(0, could ? 3 : 2);
  static std::atomic<int> shown{0};
  if (could && shown.fetch_add(1, std::memory_order_relaxed) < 8) {
    REXLOG_INFO("cod3: ngl side: stage 5: sampler {}: the device's fetch words {:08X} {:08X} could name the moved "
                "pool, and its bound texture {:08X}'s {:08X} {:08X} don't agree (left as the device has them)",
                sampler, fetch[1], fetch[5], texture, header[1], header[5]);
  }
}

uint32_t DeviceVertexWord(uint8_t* base, uint32_t device, uint32_t word0) {
  const cod3::native_memory::PoolStats pool = cod3::native_memory::Pool();
  if (!pool.moved || (word0 & 3) != 3) return word0;
  const uint32_t buffer = g::ReadU32(base, device + kDeviceStreams);
  uint32_t header = 0, bytes = 0;
  if (DeviceReadable(buffer)) {
    header = g::ReadU32(base, buffer + kBufferFetch);
    bytes = ((g::ReadU32(base, buffer + kBufferFetch + 4) >> 2) & 0xFFFFFF) * 4;
  }
  // the device's word is the buffer's address plus the stream's offset, cut: the offset is what is left
  const uint32_t offset = ((word0 & 0x1FFFFFFCu) - (header & 0x1FFFFFFCu)) & 0x1FFFFFFCu;
  const bool agreed = (header & 3) == 3 && offset < bytes;
  const bool whole = agreed && cod3::native_memory::InMovedPool(header);
  NoteDeviceName(1, whole ? 0 : agreed ? 1 : CouldBeMovedPool(word0 & 0x1FFFFFFCu, pool) ? 3 : 2);
  return whole ? ((header & ~3u) + offset) | 3u : word0;
}

// The fetch constants in use, and the vertex buffers they point at (type 3: the address in dwords in bits 2-31 of the
// first word, the size in dwords in bits 2-25 of the second).
void SaveFetches(uint8_t* base, uint32_t device) {
  int saved = 0;
  for (int f = 0; f < kFetchConstants; ++f) {
    const uint32_t at = device + kDeviceFetchConstants + kFetchConstantBytes * static_cast<uint32_t>(f);
    uint32_t any = 0;
    for (uint32_t w = 0; w < kFetchConstantBytes; w += 4) any |= g::ReadU32(base, at + w);
    if (!any) continue;
    REXLOG_INFO("cod3: ngl side: grass: fetch constant {}: {}", f, Words(base, at, kFetchConstantBytes / 4));
    if ((g::ReadU32(base, at) & 3) == 2) continue;  // a texture's six words
    for (uint32_t v = 0; v < 3; ++v) {
      const uint32_t word0 = g::ReadU32(base, at + 8 * v), word1 = g::ReadU32(base, at + 8 * v + 4);
      const uint32_t bytes = ((word1 >> 2) & 0xFFFFFF) * 4;
      if ((word0 & 3) != 3 || bytes == 0 || bytes > kMaxVertexBufferBytes || saved >= 4) continue;
      const uint32_t address = GuestAddress(BufferData(word0));
      SaveGuestBytes(base, address, bytes, "ngl-side-grass-vb" + std::to_string(3 * f + static_cast<int>(v)) + ".bin");
      ++saved;
    }
  }
}

// The index buffer (Direct3D's indexed draw, 0x822F3A28, reads it from the device): flags (bit 31: 32-bit indices),
// its data's address at +0x18 and size in bytes at +0x1C.
void SaveIndices(uint8_t* base, uint32_t device) {
  const uint32_t buffer = g::ReadU32(base, device + kDeviceIndexBuffer);
  if (!DeviceReadable(buffer)) {
    REXLOG_INFO("cod3: ngl side: grass: no index buffer ({:08X})", buffer);
    return;
  }
  const uint32_t address = GuestAddress(g::ReadU32(base, buffer + 0x18)), bytes = g::ReadU32(base, buffer + 0x1C);
  REXLOG_INFO("cod3: ngl side: grass: index buffer {:08X}: {}", buffer, Words(base, buffer, 8));
  if (Physical(address) && bytes > 0 && bytes <= kMaxVertexBufferBytes) {
    SaveGuestBytes(base, address, bytes, "ngl-side-grass-ib.bin");
  }
}

void ProbeGrass(uint8_t* base, int index) {
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  REXLOG_INFO("cod3: ngl side: grass draw {} (device {:08X}): vertex constants:{}", index, device,
              ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  REXLOG_INFO("cod3: ngl side: grass draw {}:   pixel constants:{}", index,
              ConstantsText(base, device + kDevicePixelConstants, nullptr));
  // the registers the grass shader reads (c12..c15 the view-projection, c16..c51 NGL's, c80..c85 the grass's own),
  // to set beside the native path's ("grass inputs")
  std::vector<float> c(96 * 4);
  for (size_t i = 0; i < c.size(); ++i) c[i] = g::ReadF32(base, device + kDeviceVertexConstants + 4 * i);
  const uint32_t scene = g::ReadU32(base, kCurrentScene);
  REXLOG_INFO("cod3: ngl side: grass draw {}: scene {:08X} time {};{}", index, scene,
              Pointer(scene) ? g::ReadF32(base, scene + 0x420) : 0.0f,
              RegistersText(c.data(), 12, 4) + RegistersText(c.data(), 80, 6));
  if (index != kGrassDrawProbed) return;
  REXLOG_INFO("cod3: ngl side: grass draw {}:{}", index, RegistersText(c.data(), 16, 36));
  SaveShader(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, 0x1C, true, "ngl-side-grass");
  SaveShader(base, g::ReadU32(base, device + kDevicePixelShader), 0x28, 0x18, false, "ngl-side-grass");
  SaveFetches(base, device);
  SaveIndices(base, device);
}

// side84: the old material classes' draws. nglDrawMeshSection (0x8213C9F8; COD3-NGL-MAP.md: cdSky's five draws a
// frame in the forest, cdDynamicDecal's one) draws through Direct3D itself, so the native side never meets those meshes
// in the scene lists, and the sky is missing from its picture. A draw whose return address is in its body is logged
// with what the GPU is handed (the fetch constants in use and the first words of each vertex buffer, the index buffer,
// the vertex constants: the sky's matrix); side85 draws the sky natively from them (KeepSkyDraw, SkyDraws).
#if defined(COD3_MP)
// cod3mp's nglDrawMeshSection (cod3_relatives.tsv), its 204 bytes as the campaign's
constexpr uint32_t kMeshSectionStart = 0x82155A80, kMeshSectionEnd = 0x82155A80 + 0xCC;
#else
constexpr uint32_t kMeshSectionStart = 0x8213C9F8, kMeshSectionEnd = 0x8213CC00;  // the end: a guess past its draws
#endif
constexpr int kMeshSectionProbed = 3000;  // about frame 600, in play
constexpr int kMeshSectionsLogged = 8;
constexpr size_t kSectionPairsSaved = 16;  // side180: shader pairs saved (was 4)
std::atomic<int> g_mesh_section_draws{0};

void ProbeMeshSection(uint8_t* base, uint32_t call_site, int index) {
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  REXLOG_INFO("cod3: ngl side: mesh section draw {} from {:08X}: vertex constants:{}", index, call_site,
              ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  for (int f = 0; f < kFetchConstants; ++f) {
    const uint32_t at = device + kDeviceFetchConstants + kFetchConstantBytes * static_cast<uint32_t>(f);
    uint32_t any = 0;
    for (uint32_t w = 0; w < kFetchConstantBytes; w += 4) any |= g::ReadU32(base, at + w);
    if (!any) continue;
    std::string buffers;
    if ((g::ReadU32(base, at) & 3) != 2) {  // vertex fetches (type 3), three to a constant: each buffer's first words
      for (uint32_t v = 0; v < 3; ++v) {
        const uint32_t word0 = g::ReadU32(base, at + 8 * v);
        const uint32_t address = GuestAddress(BufferData(word0));
        if ((word0 & 3) == 3 && Physical(address)) {
          buffers += " | buffer " + std::to_string(3 * f + static_cast<int>(v)) + ": " + Words(base, address, 12);
        }
      }
    }
    REXLOG_INFO("cod3: ngl side: mesh section draw {}: fetch constant {}: {}{}", index, f,
                Words(base, at, kFetchConstantBytes / 4), buffers);
  }
  const uint32_t buffer = g::ReadU32(base, device + kDeviceIndexBuffer);
  REXLOG_INFO("cod3: ngl side: mesh section draw {}: index buffer {:08X}: {}", index, buffer,
              DeviceReadable(buffer) ? Words(base, buffer, 8) : std::string("not readable"));
  // side93: the haze. A world surface's draw hands the fog as vertex constants (c12: the amount before the start, the
  // start, 1 / (end - start), the amount's rise; c13: the eye in the object's space; c16: the color), linear by the
  // distance from the eye as ngl_vk does, yet the game's distance looks hazier. Each new pair of shaders is saved
  // (ngl-side-section<N>-vs/-ps-*.bin) with the pixel constants, to read what the pixel shader does with it.
  static std::mutex saved_mutex;
  static std::unordered_set<uint64_t> saved;
  const uint32_t vertex_shader = g::ReadU32(base, device + kDeviceVertexShader);
  const uint32_t pixel_shader = g::ReadU32(base, device + kDevicePixelShader);
  {
    std::lock_guard lock(saved_mutex);
    if (saved.size() >= kSectionPairsSaved) return;
    if (!saved.insert(uint64_t{vertex_shader} << 32 | pixel_shader).second) return;
  }
  // side180: with the vertex constants too (the world's nearby lights, LIGHT_POSITION1/2 and LIGHT_COLOR1/2, are
  // vertex constants), for more pairs
  REXLOG_INFO("cod3: ngl side: mesh section draw {}: vertex constants:{}", index,
              ConstantsText(base, device + kDeviceVertexConstants, nullptr));
  REXLOG_INFO("cod3: ngl side: mesh section draw {}: pixel constants:{}", index,
              ConstantsText(base, device + kDevicePixelConstants, nullptr));
  const std::string prefix = "ngl-side-section" + std::to_string(index);
  SaveShader(base, vertex_shader, 0x368, 0x1C, true, prefix);
  SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
}

// side85: the sky, drawn natively from what nglDrawMeshSection hands Direct3D. side84 found, at the sky's draws: in
// texture fetch constant 0 the layer's picture (a DXT5 256 x 256 and a 128 x 128 in the forest); in vertex fetch
// constant 95 the dome (65 corners of six words: position x, y, z, u, v and a D3DCOLOR); the index buffer (a triangle
// list, 336 16-bit indices); and in c0..c3 the camera's view-projection without its position (Direct3D's columns;
// c12..c15 are the same with it), so the dome stays centered on the eye. Each such draw is kept (KeepSkyDraw), and the
// next native picture draws the ones from the last list sends first: at the far plane (z = w, as Big Red One's
// ngl_present.c does for its sky), the first layer opaque and the others blended over it by their alpha, in the order
// the game drew them. A draw whose c0..c3 has a position (cdDynamicDecal's, the other user of nglDrawMeshSection) is
// left out. The layers' blend states (side98) and drift (side102) are the draws' own.
struct SkyDraw {
  uint32_t texture[6] = {};  // the texture fetch constant
  uint32_t vertices = 0, vertex_words = 0, vertex_endian = 0;
  uint32_t indices = 0, index_bytes = 0;
  float columns[16] = {};  // c0..c3
  uint64_t list = 0;       // the list send it was last seen after
  // side98: how the layer goes onto the ones under it, RB_BLENDCONTROL0 as the draw sends it (bits 0-4 the source
  // factor, 5-7 the operation, 8-12 the destination factor), and the pixel shader's first two constants (a tint?)
  uint32_t blend_control = 0;
  float pixel[8] = {};
  // side102: the layer's drift, c4's x and y, which its vertex shader (shader_24CFBA2A030227A9) adds to the texture
  // coordinates (the game moves it with the clock: the clouds' scroll)
  float drift[2] = {};
  // [rexglue-native thread2] 2026-12-01 P16 #8: the view it was drawn for (its scene's part; whole: not split)
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  bool split = false;
};
std::atomic<uint64_t> g_sky_kept_apart{0};  // P16 #8: draws kept beside another view's same dome (were merged)
constexpr uint32_t kDeviceBlendControl0 = 0x28B8;  // register 0x2201 (+0x28B4 holds 0x2200-0x220B)
constexpr uint32_t kSkyVertexFetch = 95;  // the stream the game's shaders read (fetch constant 31's third)
constexpr uint32_t kSkyVertexWords = 6;
constexpr uint32_t kSkyMaxCorners = 4096;
constexpr uint32_t kSkyMaxIndexBytes = 0x20000;
// [split-sky] 2026-12-22: room for the sky layers of every player's view. It was 16 for all views together: a map with
// five layers has 20 with four players, so each new layer pushed out one still to be drawn, and layers went missing.
constexpr size_t kSkyViews = 4, kSkyLayersAView = 16;
constexpr size_t kSkyMaxDraws = kSkyViews * kSkyLayersAView;
#if defined(COD3_NGL_VK)
static_assert(SolidsAtSend::kPlaces == kSkyMaxDraws);
#endif
constexpr uint64_t kSkyRecent = 3;  // list sends a sky draw is still drawn for
std::atomic<uint64_t> g_list_sends{0};
// [rexglue-native thread2 clocksweep] 2026-12-08 batch 2: the frame being drawn was posted after its list's render job
// (OnListSent): the kept render-job products wanted are this list's (KeptListNow = sends + 1, so the "list + 1 == now"
// tests below pick it); else the list before's, as before.
std::atomic<bool> g_frame_after_job{false};
bool DrawnAfterItsRenderJob() { return g_frame_after_job.load(std::memory_order_relaxed); }
uint64_t KeptListNow() {
  return g_list_sends.load(std::memory_order_relaxed) + (g_frame_after_job.load(std::memory_order_relaxed) ? 1 : 0);
}
#if defined(COD3_NGL_VK)
// [thread2] 2026-12-15 solids at the send: told by the worker once the job is done (false: the list before's are drawn)
void TookJobsProducts(bool own_list) { g_frame_after_job.store(own_list, std::memory_order_relaxed); }
#endif
// dm4 (server_step.cpp, cod3_debug_draw_moment): the last drawn frame's effect flushes of its own list, of an older one,
// and how many were moved to another camera (side223's remap: 0 when they are this frame's own)
std::atomic<uint64_t> g_fx_same{0}, g_fx_older{0}, g_fx_remapped{0};
// OnListSend's frame left for OnListSent (main thread only)
struct SameListPending {
  bool have = false;
  uint32_t root = 0;
  uint64_t frame = 0;
  bool posted = false;  // [thread2] 2026-12-15: the worker has it already (cod3_native_solids_at_send)
};
SameListPending g_same_list_pending;
std::atomic<bool> g_job_end_opens_frame{false};  // the frame posted at the send goes on when its render job ends
bool SameListOn() {
  // as WaitForRenderJobFirst: native mode; not with cod3_native_drawn_list (it draws the list before, already drawn)
  return g_native.load(std::memory_order_relaxed) && REXCVAR_GET(cod3_native_effects_same_list) &&
         !REXCVAR_GET(cod3_native_drawn_list);
}
std::mutex g_sky_mutex;
std::vector<SkyDraw> g_sky;  // in the order the game first drew them

// side191: the place of each sky draw among its list's sky draws (for cod3_debug_skip_game_sky_layers), and whether
// this thread's draw is to be left out of the game's picture (taken by SkipGameDraw)
thread_local bool t_skip_game_draw = false;
std::mutex g_sky_order_mutex;
uint64_t g_sky_order_list = ~uint64_t{0};
uint32_t g_sky_order_next = 0;

void KeepSkyDraw(uint8_t* base) {
  static std::atomic<int> shown{0}, refused{0};
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  SkyDraw s;
  for (uint32_t i = 0; i < 6; ++i) s.texture[i] = g::ReadU32(base, device + kDeviceFetchConstants + 4 * i);
  DeviceTextureWhole(base, device, 0, s.texture);  // [acct2-decomp] stage 5
  const uint32_t vertex_at = device + kDeviceFetchConstants + 8 * kSkyVertexFetch;
  const uint32_t word0 = DeviceVertexWord(base, device, g::ReadU32(base, vertex_at));  // [acct2-decomp] stage 5
  const uint32_t word1 = g::ReadU32(base, vertex_at + 4);
  s.vertices = GuestAddress(BufferData(word0));
  s.vertex_words = (word1 >> 2) & 0xFFFFFF;
  s.vertex_endian = word1 & 3;
  const uint32_t buffer = g::ReadU32(base, device + kDeviceIndexBuffer);
  if (DeviceReadable(buffer)) {
    s.indices = GuestAddress(g::ReadU32(base, buffer + kBufferFetch));
    s.index_bytes = g::ReadU32(base, buffer + kBufferFetch + 4);
  }
  for (uint32_t i = 0; i < 16; ++i) s.columns[i] = g::ReadF32(base, device + kDeviceVertexConstants + 4 * i);
  for (uint32_t i = 0; i < 2; ++i) {
    s.drift[i] = g::ReadF32(base, device + kDeviceVertexConstants + 4 * (16 + i));
    if (!std::isfinite(s.drift[i])) s.drift[i] = 0.0f;
  }
  s.blend_control = g::ReadU32(base, device + kDeviceBlendControl0);
  for (uint32_t i = 0; i < 8; ++i) s.pixel[i] = g::ReadF32(base, device + kDevicePixelConstants + 4 * i);
  const float position = std::fabs(s.columns[3]) + std::fabs(s.columns[7]) + std::fabs(s.columns[15]);
  const char* why = nullptr;
  bool positioned_view = false;  // side190
  if ((s.texture[0] & 3) != 2) {
    why = "no texture in fetch constant 0";
  } else if ((word0 & 3) != 3 || !Physical(s.vertices) || !s.vertex_words || s.vertex_words % kSkyVertexWords ||
             s.vertex_words / kSkyVertexWords > kSkyMaxCorners) {
    why = "no dome in vertex fetch constant 95";
  } else if (!Physical(s.indices) || s.index_bytes < 6 || s.index_bytes > kSkyMaxIndexBytes) {
    why = "no index buffer";
  } else if (!(position < 1.0f)) {
    why = "its view-projection has a position (not the sky)";
    positioned_view = true;
  } else if ((s.texture[1] & 0x3F) == 22 || (s.texture[1] & 0x3F) == 23) {
    // side148: mayenne's draws of the depth (k_24_8, k_24_8_FLOAT; 52-corner strips, not domes) filled the 16 kept
    // draws and pushed its 5 sky layers out, leaving the sky black
    why = "it reads the depth (not the sky)";
  }
  if (why) {
    if (refused.fetch_add(1, std::memory_order_relaxed) < 4) {
      REXLOG_INFO("cod3: ngl side: mesh section draw left out of the sky: {}", why);
    }
    // side190: the mesh section draws with a positioned view-projection (left out of the sky, and drawn by nothing
    // else natively): Island's 82001CE4 nodes (Render 0x820D4548) draw mesh sections, maybe the rain, and Black Burn
    // and Saint-Lo have 2-3 such draws a frame too. What they are, once in play: texture, blend, corners, the
    // view-projection's position, and their shaders (ngl-side-positioned<N>, up to 4 pixel shaders).
    static std::atomic<int> positioned{0};
    static std::mutex positioned_mutex;
    static std::vector<uint32_t> positioned_shaders;
    if (positioned_view && REXCVAR_GET(cod3_debug_ngl_side) && g_frames >= 1700) {
      if (positioned.fetch_add(1, std::memory_order_relaxed) < 12) {
        REXLOG_INFO("cod3: ngl side: positioned section draw (frame {}): texture {}x{} format {} at {:08X}, blend "
                    "{:08X}, {} corners at {:08X} (byte order {}), {} index bytes; view-projection row 3 ({:.3g} "
                    "{:.3g} {:.3g} {:.3g}); pixel c0 ({:.3f} {:.3f} {:.3f} {:.3f}) c1 ({:.3f} {:.3f} {:.3f} {:.3f})",
                    g_frames, (s.texture[2] & 0x1FFF) + 1, ((s.texture[2] >> 13) & 0x1FFF) + 1, s.texture[1] & 0x3F,
                    TexturePage(s.texture[1]), s.blend_control, s.vertex_words / kSkyVertexWords, s.vertices,
                    s.vertex_endian, s.index_bytes, s.columns[3], s.columns[7], s.columns[11], s.columns[15],
                    s.pixel[0], s.pixel[1], s.pixel[2], s.pixel[3], s.pixel[4], s.pixel[5], s.pixel[6], s.pixel[7]);
      }
      const uint32_t pixel_shader = g::ReadU32(base, device + kDevicePixelShader);
      int save_as = -1;
      {
        std::lock_guard<std::mutex> lock(positioned_mutex);
        if (positioned_shaders.size() < 4 &&
            std::find(positioned_shaders.begin(), positioned_shaders.end(), pixel_shader) ==
                positioned_shaders.end()) {
          save_as = static_cast<int>(positioned_shaders.size());
          positioned_shaders.push_back(pixel_shader);
        }
      }
      if (save_as >= 0) {
        const std::string prefix = "ngl-side-positioned" + std::to_string(save_as);
        REXLOG_INFO("cod3: ngl side: {}: vertex constants:{}", prefix,
                    ConstantsText(base, device + kDeviceVertexConstants, nullptr));
        SaveShader(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, 0x1C, true, prefix);
        SaveShader(base, pixel_shader, 0x28, 0x18, false, prefix);
      }
    }
    return;
  }
  s.list = g_list_sends.load(std::memory_order_relaxed);
  if (const uint32_t skipped = static_cast<uint32_t>(REXCVAR_GET(cod3_debug_skip_game_sky_layers))) {  // side191
    uint32_t place = 0;
    {
      std::lock_guard<std::mutex> lock(g_sky_order_mutex);
      if (g_sky_order_list != s.list) {
        g_sky_order_list = s.list;
        g_sky_order_next = 0;
      }
      place = g_sky_order_next++;
    }
    t_skip_game_draw = place < 32 && ((skipped >> place) & 1u) != 0;
  }
  {  // side187: every sky draw of a few lists once in play, before they are merged by dome and texture below (whether
     // the game draws a layer twice a frame, which the merge would keep once)
    static std::atomic<int> listed{0};
    if (g_frames >= 1700 && listed.fetch_add(1, std::memory_order_relaxed) < 32) {
      REXLOG_INFO("cod3: ngl side: sky draw of list {} (frame {}): corners {:08X} x{}, indices {:08X}, texture "
                  "{:08X} format {}, blend {:08X}, uv drift {:.4f} {:.4f}",
                  s.list, g_frames, s.vertices, s.vertex_words / kSkyVertexWords, s.indices,
                  TexturePage(s.texture[1]), s.texture[1] & 0x3F, s.blend_control, s.drift[0], s.drift[1]);
    }
  }
  s.split = CurrentScenePart(base, s.part);  // P16 #8
  std::lock_guard<std::mutex> lock(g_sky_mutex);
  for (SkyDraw& kept : g_sky) {
    if (kept.vertices == s.vertices && kept.indices == s.indices && kept.texture[1] == s.texture[1]) {
      // [rexglue-native thread2] 2026-12-01 P16 #8: the same dome and layer of another view stays its own (they were
      // merged, so every view's sky came with the last view's camera)
      if (!p16::Old() && !SamePart(kept.part, s.part)) {
        g_sky_kept_apart.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
      kept = s;
      return;
    }
  }
  if (g_sky.size() >= kSkyMaxDraws) {  // room for a new one: the one seen longest ago goes
    g_sky.erase(std::min_element(g_sky.begin(), g_sky.end(),
                                 [](const SkyDraw& a, const SkyDraw& b) { return a.list < b.list; }));
  }
  g_sky.push_back(s);
  if (shown.fetch_add(1, std::memory_order_relaxed) < 8) {
    REXLOG_INFO("cod3: ngl side: sky layer {}: texture {}x{} format {} at {:08X} (fetch signs {:02X}, exponent "
                "field {}); {} corners at {:08X} (byte order {}); {} index bytes at {:08X}; near {:.3f}; blend {:08X}; "
                "pixel c0 ({:.3f} {:.3f} {:.3f} {:.3f}) c1 ({:.3f} {:.3f} {:.3f} {:.3f})",
                g_sky.size(), (s.texture[2] & 0x1FFF) + 1, ((s.texture[2] >> 13) & 0x1FFF) + 1, s.texture[1] & 0x3F,
                TexturePage(s.texture[1]), (s.texture[0] >> 2) & 0xFF, (s.texture[3] >> 13) & 0x3F,
                s.vertex_words / kSkyVertexWords, s.vertices, s.vertex_endian, s.index_bytes, s.indices,
                s.columns[11], s.blend_control, s.pixel[0], s.pixel[1], s.pixel[2], s.pixel[3], s.pixel[4],
                s.pixel[5], s.pixel[6], s.pixel[7]);
    // side171: what the layer brings: its first, middle and last corners' colors (word 5, 0xAARRGGBB as stored) and
    // the first 16 bytes of its texture (two blocks of a DXT texture), to tell a black layer from a blank one
    const uint32_t corners = s.vertex_words / kSkyVertexWords;
    const uint32_t texture = GuestAddress(TexturePage(s.texture[1]));  // [acct2-decomp] stage 5
    if (corners > 0) {
      auto color = [&](uint32_t i) { return GpuU32(base, s.vertices + 4 * kSkyVertexWords * i + 20); };
      REXLOG_INFO("cod3: ngl side: sky layer {}: corner colors {:08X} {:08X} {:08X} (byte order {}); texture "
                  "starts {:08X} {:08X} {:08X} {:08X}",
                  g_sky.size(), color(0), color(corners / 2), color(corners - 1), s.vertex_endian,
                  GpuU32(base, texture), GpuU32(base, texture + 4), GpuU32(base, texture + 8),
                  GpuU32(base, texture + 12));
    }
    // side177: the layer's shaders (ngl-side-sky<N>-ps/-vs-header.bin and -block.bin), for tools/ps_names.py to name
    // against a dump_shaders folder: what the game's pixel shader does with the layer's texture and corner colors
    const std::string prefix = "ngl-side-sky" + std::to_string(g_sky.size());
    SaveShader(base, g::ReadU32(base, device + kDevicePixelShader), 0x28, 0x18, false, prefix);
    SaveShader(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, 0x1C, true, prefix);
  }
}

// side104: the effects' quads (smoke, dust, sparks, muzzle flashes), drawn natively. The game's effects go through one
// quad batcher (0x820FAED0; its vertex shader shader_AACFBC52742E4628): four corners of 12 words a quad (a position
// in the world, a D3DCOLOR at word 3, the texture coordinates at words 7-8), six indices a quad, flushed with
// DrawIndexedVertices from 0x820FAF80. On the frame before a dump KeepEffectDraw copies each flush's quads (the
// batcher's quad count at 0x8290B5AC, its first index at 0x8290B5B4; the corners from vertex fetch constant 95, as the
// sky's), the texture in fetch constant 0, the blend state and the view-projection (c0..c3). The native picture draws
// them blended after the world, in their corners' colors and the scene's fog. side111 adds the tint in c16 and the
// near fade (c14); side112 the soft edge where a quad meets the scene (its pixel shader, shader_8356D96B00DE9DED,
// fades alpha by the depth difference; ngl_vk's soft_depth). side110: cod3mp's batcher is 0x8210CDF8
// (cod3_relatives.tsv), the same 256 bytes with its globals moved: the quad count at 0x82A8843C, the first index at
// 0x82A88444, the flush returning at 0x8210CEA8 (the same +0xB0).
#if defined(COD3_NGL_VK)  // the effects' quads are kept only for ngl_vk to draw
#if defined(COD3_MP)
constexpr uint32_t kEffectDrawReturn = 0x8210CEA8;
constexpr uint32_t kEffectQuadCount = 0x82A8843C;
constexpr uint32_t kEffectFirstIndex = 0x82A88444;
#else
constexpr uint32_t kEffectDrawReturn = 0x820FAF80;
constexpr uint32_t kEffectQuadCount = 0x8290B5AC;
constexpr uint32_t kEffectFirstIndex = 0x8290B5B4;
#endif
#endif
// side107: what the game's lighting (0x82142360, called with 0x829112A0) hands a model's shaders. At 0x829112A0: the
// main light's color (+0x00) and way (+0x10; with a kind 3 light, the sun's way and the first kind 1's color), the
// nearest point light (+0x30 color, +0x40 place, +0x50 1 / radius) and the next (+0x60, +0x70, +0x80); at 0x82911390
// nine four-float rows, a quadratic form in the normal (xx, yy, zz, then the cross terms, then x, y, z), the set's
// ambient added into xx, yy and zz. The models' draw returns at 0x82144364.
// side194: cod3mp's: the same computed call inside 0x8215BD78 (the twin of 0x82143F70 in cod3_relatives.tsv; its
// computed calls sit 0x60-0x64 earlier than the campaign's, the second one, to 0x82158E58 = 0x821410A0's twin, at
// 0x8215C104); the block 0x82A8E1B0 (mp/globals_sp_to_mp.tsv, 6 of 6 uses) and its rows at 0x82A8E2A0, written as
// the campaign's 0x82911390 (mp/decomp/82150000.c)
#if defined(COD3_MP)
constexpr uint32_t kModelDrawReturn = 0x8215C108;
constexpr uint32_t kModelLights = 0x82A8E1B0;
constexpr uint32_t kModelLightRows = 0x82A8E2A0;
#else
constexpr uint32_t kModelDrawReturn = 0x82144364;
constexpr uint32_t kModelLights = 0x829112A0;
constexpr uint32_t kModelLightRows = 0x82911390;
#endif
#if defined(COD3_NGL_VK)  // (the effects' quads, kept for EffectDraws)
constexpr uint32_t kEffectCornerWords = EffectCornerReader::kWords;
constexpr uint32_t kEffectMaxQuads = 4096;
// [rexglue-native] 2026-11-10 rn42n: g_effects holds the flushes of two lists (the one drawn and the one being made),
// and was capped at 256 in all. St-Bert's busy moments flush 120-240 a list, so the list being made lost what didn't
// fit, and the next frame drew only the rest: 138 then 118, 172 then 84, 237 then 19 on alternate frames (rn42l,
// rn42m: every pair adds up to 256). That was the native smoke and dust flickering "really fast" (owner 09:12).
constexpr size_t kEffectMaxDraws = 2048;

struct EffectDraw {
  uint32_t texture[6] = {};  // the texture fetch constant
  uint32_t blend_control = 0;
  float columns[16] = {};    // c0..c3
  float pixel_c0[4] = {};    // side114: the pixel shader's c0: color x c0.w + c0.xyz (its fog)
  bool reversed = false;     // side115: c0..c3's depth runs backward (near 1, far 0), as the scenes' cameras do
  bool soft = false;         // rn10: drawn with the soft pair of shaders (ShaderNames), faded near what's behind it
  // [rexglue-native-fx] 2026-11-11 fx1: it writes the frame's alpha alone: the heat haze's mask
  bool heat = false;
  uint32_t quads = 0;
  uint64_t list = 0;
  std::shared_ptr<EffectCorners> corners;
  // rn44j (debug only): the vertex shader's constants as KeepEffectDraw read them from Direct3D's copy, for the log
  // line that sets them beside the ones the GPU got with the same draw (the host draw trace): c12.x (how far the
  // soft edge's second point is pushed), c14.xy (the fade by distance), c16 (the tint)
  float read_push = 0.0f, read_fade[2] = {}, read_tint[4] = {};
  // [rexglue-native thread2 ssview] 2026-12-08: the player's part of the picture the flush was drawn for (the scene
  // being drawn, CurrentScenePart, as P16 #8 keeps the sky's): split false for a single screen's (the whole picture)
  bool split = false;
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  // and that scene's own fog as R_SetupFog set it for that player (FogWith; scene_fog false: the scene has none)
  bool scene_fog = false;
  float fog[3] = {};
  uint32_t fog_color = 0;
  // [thread2 ssview] 2026-12-08 drawdist: that scene's own projection (scene_projection false: not read), so the
  // flush's camera takes the native far plane exactly as SceneCamera gives it to the same scene's world draws
  bool scene_projection = false;
  float projection[16] = {};
};
std::mutex g_effect_mutex;
std::vector<EffectDraw> g_effects;
uint32_t g_effect_pattern[6] = {0, 1, 2, 0, 2, 3};  // a quad's six indices, as the game's index buffer has them
std::atomic<bool> g_effect_pattern_read{false};

// [rexglue-native] 2026-11-09 rn10: whether a shader's constant table (in its header, where tools/ps_names.py reads
// the names) names `name`. The batcher draws with two pairs of shaders (rn8, rn9's shader dump of The Mace): a plain
// one (vertex shader shader_6AB7A24B1D031539: LOCAL_TO_SCREEN, ALPHAFADE, BLENDCOLOR, UVSCALE, NAN_VALUE; pixel shader
// C9AB02172C3C1C0F: texture x color, its alpha too) and a soft one (vertex shader AACFBC52742E4628 adds LOCAL_TO_VIEW,
// VIEW_TO_SCREEN and Z_FEATHER_RANGE; pixel shader 8356D96B00DE9DED fades the alpha by the scene's depth, read through
// DepthSampler). Only the soft one fades; with the plain one c4..c12 are whatever the last soft flush left there.
bool ShaderNames(uint8_t* base, uint32_t shader, uint32_t header_at, const char* name) {
  if (!DeviceReadable(shader)) return false;
  const uint32_t header = shader + header_at;
  const uint32_t bytes = g::ReadU32(base, header + kShaderHeaderBytes);
  if (bytes == 0 || bytes > kMaxShaderBytes) return false;
  const uint8_t* from = g::At(base, header);  // [rexglue-native/win-port] g::At
  const uint8_t* to = from + bytes;
  return std::search(from, to, name, name + std::strlen(name)) != to;
}

// [rexglue-native] 2026-11-10 rn44s (debug only): the names in a shader's header (where ShaderNames looks): every run
// of four or more letters, digits and underscores that starts with a capital, up to 700 characters in all.
std::string ShaderNameList(uint8_t* base, uint32_t shader, uint32_t header_at) {
  std::string list;
  if (!DeviceReadable(shader)) return list;
  const uint32_t header = shader + header_at;
  const uint32_t bytes = g::ReadU32(base, header + kShaderHeaderBytes);
  if (bytes == 0 || bytes > kMaxShaderBytes) return list;
  const uint8_t* from = g::At(base, header);
  std::string run;
  for (uint32_t i = 0; i <= bytes && list.size() < 700; ++i) {
    const char c = i < bytes ? static_cast<char>(from[i]) : '\0';
    const bool name_part = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    if (name_part) {
      run += c;
      continue;
    }
    if (c == '\0' && run.size() >= 4 && run[0] >= 'A' && run[0] <= 'Z') list += " " + run;
    run.clear();
  }
  return list;
}

// [rexglue-native-fx] 2026-11-11 fx1: whether the heat haze is drawn natively (cod3_native_heat_haze; its mask lives in
// the effect layer's pass, and ngl_vk.h has it)
bool HeatHazeOn() {
#if defined(NGL_VK_BLEND_HEAT_MASK)
  return REXCVAR_GET(cod3_native_heat_haze) && REXCVAR_GET(cod3_native_effect_layer);
#else
  return false;
#endif
}

// [acct2-bro] 2026-11-11 rn50a: a pass's pixel shader's own numbers. A node's first pass keeps its pixel shader's
// object at +0xB4 (rn49b below found it there in every gun pass: the Springfield's, the MG42's, the Thompson's), the
// object its literal block at +0x18: the vectors the shader was compiled with, the last one c255, zero vectors in
// front (4 or 8 in all), the microcode right after. Its first 32 words tell the shader and carry the material the
// game compiled into it. False when a step is not readable or the object is not a shader.
// Kept by the shader object: a gun is some 36 draws a frame, and looking through the object's header for its maker's
// name at each would be paid in every frame. A kept one stands while the object still points at the same block and
// the block's last vector is as it was (another level's shader in the same place differs in one of them).
// [acct2-bro] 2026-11-12 rn51b: 256 places, each shader object in its own by its address (was 16 searched in turn):
// every bumped draw without a cube asks now (MetalPlainNode), and two objects sharing a place just read again.
// [clock-effects-audit] 2026-12-22: by the technique (TechniqueLiterals), for LookSource; PassPixelLiterals hands it the
// one the node is drawn with.
bool PassPixelLiterals(uint8_t* base, uint32_t node, uint32_t words[32]) {
  return TechniqueLiterals(base, DrawnTechnique(base, node), words);
}
bool TechniqueLiterals(uint8_t* base, uint32_t technique, uint32_t words[32]) {
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass) || !GrassReadable(pass + 0xDC)) return false;
  const uint32_t shader = g::ReadU32(base, pass + 0xB4);
  if (!DeviceReadable(shader)) return false;
  const uint32_t block = g::ReadU32(base, shader + 0x18);
  if (!DeviceReadable(block) || !DeviceReadable(block + 4 * 31)) return false;
  struct Kept {
    uint32_t shader = 0, block = 0;
    bool is_shader = false;
    uint32_t words[32] = {};
  };
  static thread_local FrameAnswers<uint32_t, Kept> answers;
  if (const Kept* known = answers.Find(shader)) {
    if (known->is_shader) std::memcpy(words, known->words, sizeof known->words);
    return known->is_shader;
  }
  static std::mutex mutex;
  static Kept kept[256];
  std::lock_guard<std::mutex> lock(mutex);
  Kept* slot = &kept[((shader >> 4) * 0x9E3779B1u) >> 24];
  if (slot->shader != shader || slot->block != block || g::ReadU32(base, block + 4 * 28) != slot->words[28] ||
      g::ReadU32(base, block + 4 * 31) != slot->words[31]) {  // new here, or no longer what was kept: read again
    slot->shader = shader;
    slot->block = block;
    slot->is_shader = ShaderNames(base, shader, 0x28, "Microsoft");
    for (uint32_t i = 0; i < 32; ++i) slot->words[i] = g::ReadU32(base, block + 4 * i);
  }
  answers.Keep(shader, *slot);
  if (slot->is_shader) std::memcpy(words, slot->words, sizeof slot->words);
  return slot->is_shader;
}

// [acct2-bro] 2026-11-12 rn56a: a shader's constant table. Direct3D keeps each constant and sampler a shader reads
// by its name in the shader's header (the place ShaderNames searches; results/acct2-bro-tools/ps_names.py reads the
// same table from saved headers): a 0x1C-byte head (its size, creator, version, how many entries, where they start,
// counted from the head), then 20 bytes an entry: where its name starts, its register set (0 bool, 1 int, 2 float,
// 3 sampler), its first register and how many. The head is looked for at every word of the header and the table
// with the most sound entries is taken, as that tool does.
struct ShaderConstant {
  std::string name;
  char set = '?';  // 'b', 'i', 'c' (a float constant) or 's' (a sampler)
  uint32_t index = 0, count = 0;
};
std::vector<ShaderConstant> ShaderConstantTable(uint8_t* base, uint32_t shader, uint32_t header_at) {
  std::vector<ShaderConstant> best;
  if (!DeviceReadable(shader)) return best;
  const uint32_t header = shader + header_at;
  const uint32_t bytes = g::ReadU32(base, header + kShaderHeaderBytes);
  if (bytes == 0 || bytes > kMaxShaderBytes) return best;
  for (uint32_t start = 0; start + 0x1C <= bytes; start += 4) {
    const uint32_t table = header + start;
    if (g::ReadU32(base, table) != 0x1C) continue;
    const uint32_t count = g::ReadU32(base, table + 12), entries = g::ReadU32(base, table + 16);
    if (count == 0 || count > 64 || entries > bytes || start + entries + 20 * count > bytes) continue;
    std::vector<ShaderConstant> found;
    for (uint32_t k = 0; k < count; ++k) {
      const uint32_t entry = table + entries + 20 * k;
      const uint32_t name_at = g::ReadU32(base, entry), word = g::ReadU32(base, entry + 4);
      const uint32_t set = word >> 16;
      ShaderConstant c;
      c.index = word & 0xFFFFu;
      c.count = g::ReadU32(base, entry + 8) >> 16;
      bool sound = set <= 3 && c.count != 0 && c.count <= 256 && c.index <= 511 && name_at < bytes;
      for (uint32_t i = 0; sound && i < 96; ++i) {
        if (start + name_at + i >= bytes) {
          sound = false;
          break;
        }
        const uint8_t letter = *g::At(base, table + name_at + i);
        if (letter == 0) break;
        sound = letter >= 32 && letter < 127;
        c.name += static_cast<char>(letter);
      }
      if (!sound || c.name.empty()) {
        found.clear();
        break;
      }
      c.set = "bics"[set];
      found.push_back(std::move(c));
    }
    if (found.size() > best.size()) best = std::move(found);
  }
  return best;
}

// rn56a: the lightmapped world's bump as its pass has it (WorldBumpPass). The registers the pass's pixel shader
// names are kept by the shader object (256 places, as PassPixelLiterals'), and read again when the object's literal
// block or its header's size is no longer what was kept.
WorldBumpPass ReadWorldBumpPass(uint8_t* base, uint32_t node) {
  WorldBumpPass out;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass) || !GrassReadable(pass + 0xDC)) {
    out.why = "its pass can't be read";
    return out;
  }
  const uint32_t shader = g::ReadU32(base, pass + 0xB4);
  if (!DeviceReadable(shader)) {
    out.why = "its pass has no pixel shader object";
    return out;
  }
  out.shader = shader;
  struct Kept {
    uint32_t shader = 0, block = 0, bytes = 0;
    bool normal_map = false, detail = false;
    uint32_t normal_scale = 0, detail_scale = 0, power = 0;  // the registers (0: not named)
  };
  static thread_local FrameAnswers<uint32_t, Kept> answers;
  static std::mutex mutex;
  static Kept kept[256];
  Kept k;
  if (const Kept* known = answers.Find(shader)) {
    k = *known;
  } else {
    std::lock_guard<std::mutex> lock(mutex);
    Kept* slot = &kept[((shader >> 4) * 0x9E3779B1u) >> 24];
    const uint32_t block = g::ReadU32(base, shader + 0x18);
    const uint32_t bytes = g::ReadU32(base, shader + 0x28 + kShaderHeaderBytes);
    if (slot->shader != shader || slot->block != block || slot->bytes != bytes) {
      *slot = Kept{};
      slot->shader = shader;
      slot->block = block;
      slot->bytes = bytes;
      for (const ShaderConstant& c : ShaderConstantTable(base, shader, 0x28)) {
        if (c.set == 's' && c.name == "NormalMap_Sampler") slot->normal_map = true;
        if (c.set == 's' && c.name == "DetailMap_Sampler") slot->detail = true;
        if (c.set == 'c' && c.name == "Normal_Scale") slot->normal_scale = c.index;
        if (c.set == 'c' && c.name == "Detail_Scale") slot->detail_scale = c.index;
        if (c.set == 'c' && c.name == "Spec_Power") slot->power = c.index;
      }
    }
    k = *slot;
    answers.Keep(shader, k);
  }
  if (!k.normal_map) {
    out.why = "its shader names no NormalMap_Sampler";
    return out;
  }
  if (!k.normal_scale) {
    out.why = "its shader names no Normal_Scale";
    return out;
  }
  const PassBinding binding = ReadPassBinding(base, node);
  float scale = 0.0f;
  if (!binding.ok || !ReadBound(base, binding, k.normal_scale, &scale, 1) || FillValue(scale) ||
      !(scale >= 0.0f && scale <= 16.0f)) {  // (the vehicles' z scales' range: ReadDetailPass)
    out.why = "its Normal_Scale isn't bound to the value block, or is out of range";
    return out;
  }
  out.normal_scale = scale;
  out.detail = k.detail;
  float value = 0.0f;
  if (k.detail_scale && ReadBound(base, binding, k.detail_scale, &value, 1) && !FillValue(value) && value >= 0.0f &&
      value <= 16.0f) {
    out.detail_scale = value;
  }
  if (k.power && ReadBound(base, binding, k.power, &value, 1) && !FillValue(value) && value > 0.0f &&
      value < 1000.0f) {
    out.power = value;
  }
  out.ok = true;
  return out;
}

// [rexglue-native thread2 helper] 2026-11-25 byname: PassConstantRegister and PassRegistersByName (declared above
// ReadFabricPass, which says why). A constant's name made comparable: lower case, without the compiler's number in
// front ("__45_", "_8_", the irradiance rows' "_cmn_34_") and the common parameters' "_cmn" behind. False when it
// doesn't fit (then it is never matched: a longer name is no constant a reader asks for).
constexpr size_t kConstantNameRoom = 48;
bool PlainConstantName(const char* name, char out[kConstantNameRoom]) {
  const char* at = name;
  if (std::strncmp(at, "_cmn_", 5) == 0) at += 4;  // "_cmn_34_IrradianceCoeffs_0": keep "_34_..." for the next step
  if (at[0] == '_') {  // "__45_" or "_8_": underscores, digits, an underscore
    const char* p = at;
    while (*p == '_') ++p;
    const char* digits = p;
    while (*p >= '0' && *p <= '9') ++p;
    if (p != digits && *p == '_') at = p + 1;
  }
  size_t n = std::strlen(at);
  if (n >= 4 && std::strcmp(at + n - 4, "_cmn") == 0) n -= 4;
  if (n == 0 || n >= kConstantNameRoom) return false;
  for (size_t i = 0; i < n; ++i) out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(at[i])));
  out[n] = 0;
  return true;
}
struct KeptConstantNames {
  static constexpr int kMost = 48;  // float constants kept a shader (the water's 99861CE2 has 15)
  uint32_t shader = 0, block = 0, bytes = 0;
  bool read = false;  // the table was read (else every lookup is -1 and the readers keep their fixed registers)
  int count = 0;
  char name[kMost][kConstantNameRoom] = {};
  uint16_t index[kMost] = {};
};
// The kept tables, 256 places for each thread that asks: nobody waits while another looks a name up.
class ConstantNamePlaces {
 public:
  static KeptConstantNames& For(uint32_t shader) {
    static thread_local ConstantNamePlaces mine;
    if (const uint32_t round = round_.load(std::memory_order_acquire); round != mine.filled_in_round_) {
      mine.filled_in_round_ = round;
      mine.places_.assign(256, KeptConstantNames{});
    }
    return mine.places_[((shader >> 4) * 0x9E3779B1u) >> 24];
  }
  // Every thread's tables are empty the next time it asks.
  static void ForgetAll() { round_.fetch_add(1, std::memory_order_release); }

 private:
  static inline std::atomic<uint32_t> round_{1};
  std::vector<KeptConstantNames> places_;
  uint32_t filled_in_round_ = 0;
};
// the kept table of a technique's first pass's pixel shader (refilled when the object, its block or its header's size
// is no longer what was kept, as ReadWorldBumpPass's); null when the pass or its shader can't be read.
const KeptConstantNames* ConstantNamesOf(uint8_t* base, uint32_t technique, uint32_t* shader_out) {
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass) || !GrassReadable(pass + 0xDC)) return nullptr;
  const uint32_t shader = g::ReadU32(base, pass + 0xB4);
  *shader_out = shader;
  if (!DeviceReadable(shader)) return nullptr;
  KeptConstantNames* slot = &ConstantNamePlaces::For(shader);
  const uint32_t block = g::ReadU32(base, shader + 0x18);
  const uint32_t bytes = g::ReadU32(base, shader + 0x28 + kShaderHeaderBytes);
  if (slot->shader != shader || slot->block != block || slot->bytes != bytes) {
    slot->shader = shader;
    slot->block = block;
    slot->bytes = bytes;
    slot->count = 0;
    const std::vector<ShaderConstant> table = ShaderConstantTable(base, shader, 0x28);  // (only here: a new shader)
    slot->read = !table.empty();
    for (const ShaderConstant& c : table) {
      if (c.set != 'c' || slot->count >= KeptConstantNames::kMost) continue;
      if (!PlainConstantName(c.name.c_str(), slot->name[slot->count])) continue;
      slot->index[slot->count++] = static_cast<uint16_t>(c.index);
    }
  }
  return slot;
}
int FindConstant(const KeptConstantNames& kept, const char* plain) {
  for (int i = 0; i < kept.count; ++i) {
    if (std::strcmp(kept.name[i], plain) == 0) return kept.index[i];
  }
  return -1;
}
int PassConstantRegister(uint8_t* base, uint32_t node, const char* name) {
  char plain[kConstantNameRoom];
  if (!PlainConstantName(name, plain)) return -1;
  uint32_t shader = 0;
  const KeptConstantNames* kept = ConstantNamesOf(base, DrawnTechnique(base, node), &shader);
  return kept && kept->read ? FindConstant(*kept, plain) : -1;
}
void PassRegistersByName(uint8_t* base, uint32_t node, const char* reader, const PassRegisterWant* want, int count,
                         uint32_t* into) {
  TechniqueRegistersByName(base, node, DrawnTechnique(base, node), reader, want, count, into);
}
void TechniqueRegistersByName(uint8_t* base, uint32_t node, uint32_t technique, const char* reader,
                              const PassRegisterWant* want, int count, uint32_t* into) {
  constexpr int kMostWants = 16;
  int named[kMostWants];
  bool read = false, agrees = true, missing = false;
  uint32_t shader = 0;
  {
    const KeptConstantNames* kept = ConstantNamesOf(base, technique, &shader);
    read = kept && kept->read;
    for (int i = 0; i < count && i < kMostWants; ++i) {
      char plain[kConstantNameRoom];
      named[i] = -1;
      if (read && want[i].fixed && PlainConstantName(want[i].name, plain)) named[i] = FindConstant(*kept, plain);
    }
  }
  for (int i = 0; i < count; ++i) {
    if (i >= kMostWants || !want[i].fixed) continue;
    if (named[i] < 0) missing = missing || read;
    else if (static_cast<uint32_t>(named[i]) != want[i].fixed) agrees = false;
  }
  for (int i = 0; i < count; ++i) {
    if (i >= kMostWants) into[i] = want[i].fixed;  // (no reader asks for more: kept as it was)
    else if (!want[i].fixed) into[i] = 0;
    else if (named[i] >= 0) into[i] = static_cast<uint32_t>(named[i]);
    else into[i] = !read || agrees ? want[i].fixed : 0;
  }
  if (!read || (agrees && !missing)) return;  // the fixed registers, as always: nothing to say
  static std::mutex mutex;
  static std::pair<uint32_t, const char*> seen[32] = {};  // once a shader and reader (a reader's name is a literal)
  static int said = 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const std::pair<uint32_t, const char*> key{shader, reader};
    if (said >= 32 || std::find(seen, seen + said, key) != seen + said) return;
    seen[said++] = key;
  }
  std::string names;
  char item[96];
  for (int i = 0; i < count && i < kMostWants; ++i) {
    if (!want[i].fixed) continue;
    if (named[i] >= 0) {
      std::snprintf(item, sizeof item, " %s c%d (fixed c%u)", want[i].name, named[i], want[i].fixed);
    } else {
      std::snprintf(item, sizeof item, " %s not named: %s", want[i].name,
                    into[i] ? "the fixed register kept" : "not read (the layout isn't the fixed one)");
    }
    names += item;
  }
  REXLOG_INFO("cod3: ngl side: byname {} (node {:08X}, pixel shader object {:08X}): {}:{}", reader, node, shader,
              agrees ? "a name missing" : "the registers differ from the fixed ones", names);
}
void ForgetPassConstantNames() { ConstantNamePlaces::ForgetAll(); }

// rn56a (debug only): the first 24 different pixel shaders of the lightmapped world's passes that list a normal map:
// what ReadWorldBumpPass made of each, its constant table by name, and the tables of the pass's other shader objects
// (pass +0x80..+0xDF, as ProbePassShaders looks: the vertex shader, whose Detail_Repeat the next step needs).
void LogWorldBumpPass(uint8_t* base, uint32_t node, uint32_t material, const WorldBumpPass& bump) {
  if (!bump.shader) return;
  static std::mutex mutex;
  static std::vector<uint32_t> seen;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 24 || std::find(seen.begin(), seen.end(), bump.shader) != seen.end()) return;
    seen.push_back(bump.shader);
  }
  auto listed = [base](uint32_t shader) {
    std::string names;
    for (const ShaderConstant& c : ShaderConstantTable(base, shader, 0x28)) {
      names += " " + c.name + " " + std::string(1, c.set) + std::to_string(c.index);
    }
    return names.empty() ? std::string(" no constant table") : names;
  };
  std::string others;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  for (uint32_t off = 0x80; GrassReadable(pass) && GrassReadable(pass + 0xDC) && off < 0xE0; off += 4) {
    const uint32_t word = g::ReadU32(base, pass + off);
    if (word == bump.shader || !DeviceReadable(word) || !ShaderNames(base, word, 0x28, "Microsoft")) continue;
    char at[24];
    std::snprintf(at, sizeof at, " | +%X %08X:", off, word);
    others += at + listed(word);
  }
  REXLOG_INFO("cod3: ngl side: rn56a world pass (material {:08X}, pixel shader object {:08X}): {}; Normal_Scale "
              "{:.4g}, Detail_Scale {:.4g}, Spec_Power {:.4g}, a detail map {}; names:{}; the pass's other shaders:{}",
              material, bump.shader, bump.ok ? "taken" : bump.why, bump.normal_scale, bump.detail_scale, bump.power,
              bump.detail ? "named" : "not named", listed(bump.shader), others.empty() ? " none found" : others);
}

// [rexglue-native-guns] 2026-11-11 rn49b (debug, with the rn34 lines): where a node's first pass keeps its shaders.
// 0x82155A90 builds a pass's compiled uploads from its four tables at +0x90/+0xA0/+0xB0/+0xC0 (0x821552E8); a gun
// pass's words +0x80..+0xDF are logged, and every word there (and the first two words it points to) that is a shader
// object (its header at +0x28 names "Microsoft", the constant table's creator) with its names and its literal
// block's first 32 words (the object's +0x18, as SaveShader saves a pixel shader's). Up to 12 passes.
void ProbePassShaders(uint8_t* base, uint32_t node, const char* what) {
  static std::mutex mutex;
  static std::vector<uint32_t> seen;
  const uint32_t technique = GrassReadable(node) ? g::ReadU32(base, node + 0x1C) : 0;
  const uint32_t pass = GrassReadable(technique) ? g::ReadU32(base, technique + 0x0C) : 0;
  if (!GrassReadable(pass) || !GrassReadable(pass + 0xDC)) return;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (seen.size() >= 12 || std::find(seen.begin(), seen.end(), pass) != seen.end()) return;
    seen.push_back(pass);
  }
  REXLOG_INFO("cod3: ngl side: rn49b {} pass {:08X} +80: {}", what, pass, Words(base, pass + 0x80, 24));
  for (uint32_t off = 0x80; off < 0xE0; off += 4) {
    const uint32_t word = g::ReadU32(base, pass + off);
    uint32_t candidates[3] = {word, 0, 0};
    if (DeviceReadable(word) && GrassReadable(word + 4)) {
      candidates[1] = g::ReadU32(base, word);
      candidates[2] = g::ReadU32(base, word + 4);
    }
    for (int k = 0; k < 3; ++k) {
      const uint32_t shader = candidates[k];
      if (!DeviceReadable(shader) || !ShaderNames(base, shader, 0x28, "Microsoft")) continue;
      const uint32_t block = g::ReadU32(base, shader + 0x18);
      REXLOG_INFO("cod3: ngl side: rn49b {} pass {:08X} +{:X}{}: shader {:08X} (object {}); names:{}; block {:08X}: {}",
                  what, pass, off, k ? (k == 1 ? " [0]" : " [1]") : "", shader, Words(base, shader, 8),
                  ShaderNameList(base, shader, 0x28), block,
                  DeviceReadable(block) ? Words(base, block, 32) : std::string("-"));
    }
  }
}

void KeepEffectDraw(uint8_t* base) {
  static std::atomic<int> refused{0}, shown{0};
  if (!Live() && g_frames % DumpEvery() != DumpEvery() - 1) return;  // the frame a dump draws
  const uint32_t device = g::ReadU32(base, kDevicePointer);
  if (!DeviceReadable(device)) return;
  const uint32_t quads = g::ReadU32(base, kEffectQuadCount) & 0x7FFFFFFF;
  const uint32_t first_index = g::ReadU32(base, kEffectFirstIndex) & 0x7FFFFFFF;
  const uint32_t first_corner = first_index / 6 * 4;
  const uint32_t vertex_at = device + kDeviceFetchConstants + 8 * kSkyVertexFetch;
  const uint32_t word0 = DeviceVertexWord(base, device, g::ReadU32(base, vertex_at));  // [acct2-decomp] stage 5
  const uint32_t word1 = g::ReadU32(base, vertex_at + 4);
  const uint32_t vertices = GuestAddress(BufferData(word0));
  const uint32_t words = (word1 >> 2) & 0xFFFFFF, endian = word1 & 3;
  const char* why = nullptr;
  if (!quads || quads > kEffectMaxQuads) {
    why = "no quads, or too many";
  } else if ((word0 & 3) != 3 || !Physical(vertices)) {
    why = "no corners in vertex fetch constant 95";
  } else if (uint64_t{first_corner + 4 * quads} * kEffectCornerWords > words) {
    why = "its quads run past the corners";
  } else if ((g::ReadU32(base, device + kDeviceFetchConstants) & 3) != 2) {
    why = "no texture in fetch constant 0";
  }
  if (why) {
    if (refused.fetch_add(1, std::memory_order_relaxed) < 4) {
      REXLOG_INFO("cod3: ngl side: effect flush left out: {} ({} quads from index {})", why, quads, first_index);
    }
    return;
  }
  if (!g_effect_pattern_read.exchange(true)) {  // the game's corner order, from its index buffer, once
    const uint32_t buffer = g::ReadU32(base, device + kDeviceIndexBuffer);
    const uint32_t indices = DeviceReadable(buffer) ? GuestAddress(g::ReadU32(base, buffer + kBufferFetch)) : 0;
    for (int order = 0; order < 2 && Physical(indices); ++order) {
      uint32_t pattern[6];
      bool fits = true;
      for (uint32_t k = 0; k < 6 && fits; ++k) {
        const uint8_t* p = g::At(base, indices + 2 * (first_index + k));  // [rexglue-native/win-port] g::At
        const uint32_t value = order == 0 ? (uint32_t{p[0]} << 8 | p[1]) : (uint32_t{p[1]} << 8 | p[0]);
        fits = value >= first_corner && value < first_corner + 4;
        pattern[k] = value - first_corner;
      }
      if (fits) {
        std::memcpy(g_effect_pattern, pattern, sizeof pattern);
        REXLOG_INFO("cod3: ngl side: an effect quad's indices: {} {} {} {} {} {}", pattern[0], pattern[1], pattern[2],
                    pattern[3], pattern[4], pattern[5]);
        break;
      }
    }
  }
  EffectDraw e;
  // rn42g: the channels the flush writes: RB_COLOR_MASK (register 0x2104) in the device's copy of 0x2100-0x2114 (+0x284C)
  const uint32_t color_mask = g::ReadU32(base, device + kDeviceColorMask) & 0xF;
  // rn10: which pair of shaders the flush is drawn with (ShaderNames): only the soft pair fades near the scene
  e.soft = ShaderNames(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, "Z_FEATHER_RANGE") &&
           ShaderNames(base, g::ReadU32(base, device + kDevicePixelShader), 0x28, "DepthSampler");
  {  // rn44s (debug only): which vertex shaders the batcher's flushes are drawn with. Once per shader object (8 at
     // most): the names in its header, the pixel shader's, c18..c24 as Direct3D's copy has them (the lit shaders'
     // light, LogLitEffectDraws) and the first corner's color and words 4-6; and every 2000th flush the count by shader.
    static std::mutex mutex;  // (the game's render threads flush)
    static std::vector<std::pair<uint32_t, uint32_t>> seen;  // the shader object, its flushes
    const uint32_t vertex_shader = g::ReadU32(base, device + kDeviceVertexShader);
    if (REXCVAR_GET(cod3_debug_ngl_side) && g_frames >= 600) {
      std::lock_guard<std::mutex> lock(mutex);
      auto found = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == vertex_shader; });
      if (found == seen.end() && seen.size() < 8) {
        seen.emplace_back(vertex_shader, 0);
        found = seen.end() - 1;
        std::string light;
        for (uint32_t c = 18; c <= 24; ++c) {
          char item[96];
          const uint32_t at = device + kDeviceVertexConstants + 16 * c;
          std::snprintf(item, sizeof item, " c%u (%.5g %.5g %.5g %.5g)", c, g::ReadF32(base, at),
                        g::ReadF32(base, at + 4), g::ReadF32(base, at + 8), g::ReadF32(base, at + 12));
          light += item;
        }
        const uint32_t corner = vertices + 4 * kEffectCornerWords * first_corner;
        uint32_t color = g::ReadU32(base, corner + 12);
        if (endian == 0) color = __builtin_bswap32(color);
        REXLOG_INFO("cod3: ngl side: rn44s flush shader {:08X} (frame {}, {} quads, {}): names{}; pixel shader's{}; "
                    "read{}; first corner color {:08X} words 4-6 ({:.4g} {:.4g} {:.4g})",
                    vertex_shader, g_frames, quads, e.soft ? "soft" : "plain",
                    ShaderNameList(base, vertex_shader, 0x368),
                    ShaderNameList(base, g::ReadU32(base, device + kDevicePixelShader), 0x28), light, color,
                    VertexFloat(base, corner + 16, endian), VertexFloat(base, corner + 20, endian),
                    VertexFloat(base, corner + 24, endian));
      }
      if (found != seen.end()) ++found->second;
      static uint32_t flushes = 0;
      if (++flushes % 2000 == 0) {
        std::string counts;
        for (const auto& [shader, count] : seen) {
          char item[40];
          std::snprintf(item, sizeof item, " %08X x%u", shader, count);
          counts += item;
        }
        REXLOG_INFO("cod3: ngl side: rn44s flushes by vertex shader after {} (frame {}):{}", flushes, g_frames, counts);
      }
    }
  }
  for (uint32_t i = 0; i < 6; ++i) e.texture[i] = g::ReadU32(base, device + kDeviceFetchConstants + 4 * i);
  DeviceTextureWhole(base, device, 0, e.texture);  // [acct2-decomp] stage 5
  e.blend_control = g::ReadU32(base, device + kDeviceBlendControl0);
  for (uint32_t i = 0; i < 16; ++i) e.columns[i] = g::ReadF32(base, device + kDeviceVertexConstants + 4 * i);
  // side114: the pixel shader (8356D96B) writes texture x color x c0.w + c0.xyz, the alpha untouched: the flush's own
  // fog, set by the game for the batch, in place of the per-pixel distance fog the world takes.
  for (uint32_t i = 0; i < 4; ++i) e.pixel_c0[i] = g::ReadF32(base, device + kDevicePixelConstants + 4 * i);
  e.quads = quads;
  // side105: the vertex shader's c17.xy scales the texture coordinates (a flipbook's frame in a grid of frames: a
  // corner's coordinates count frames), c16 tints the color and c14 fades the near quads. Direct3D's copy is read
  // here and c17 used when it is a whole-number grid (1/n for x and y); the others are logged to see if they're live.
  EffectShading shading;
  float c14[4], c16[4], c17[4];
  // side112: the soft edge. The vertex shader takes the corner's view position (c4..c7), pushes it c12.x farther
  // along the view, and hands the pixel shader 1 / (that point's depth - the corner's), through the projection's z
  // and w rows (c10, c11); the pixel shader fades the alpha by saturate((the scene's depth - its own) x that).
  auto& soft = shading.soft_rows;  // c4, c5, c6, c7, c10, c11, c12
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t registers[7] = {4, 5, 6, 7, 10, 11, 12};
    for (uint32_t r = 0; r < 7; ++r) {
      soft[r][i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * registers[r] + 4 * i);
    }
    c14[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 14 + 4 * i);
    c16[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 16 + 4 * i);
    c17[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 17 + 4 * i);
  }
  const auto grid = [](float f) {
    if (!(f > 0.0f && f <= 1.0f)) return false;
    const float frames = 1.0f / f;
    return std::fabs(frames - std::round(frames)) < 1e-3f;
  };
  const bool flipbook = grid(c17[0]) && grid(c17[1]);
  // [rexglue-native] 2026-11-10 rn44t: the LIT flushes. The batcher also draws with a third vertex shader
  // (3976B444FEDFEA07; its header names DIR_TO_LIGHT, LIGHT_COLOR, DIFFUSE_COEFF and LOCAL_TO_WORLD; rn44s: 11434 of
  // 816000 flushes on St-Bert, the burning tanks' and the houses' rising smoke) with the plain pixel shader. Read from
  // its microcode (rn9/effect-vs.txt): the plain one's work, and each corner's color takes a light:
  //   rgb = color x c16 + c24.xyz x c19.xyz x saturate(N . c18)
  // with N = the corner's words 4-6 (a normal: x, y, z) through c20, c21, c22 (N = x c20 + y c21 + z c22, all four
  // parts, and the dot takes all four), c18 the way to the light (St-Bert: 0.633 0.112 0.766 0, the sun), c19 the
  // light's color (0.351 0.342 0.257) and c24 the smoke's own (1 1 1). Direct3D's copy has them as the GPU gets them
  // (rn44s: the same numbers at the flush and at the GPU's draw). Without it this smoke was drawn in its corners'
  // color x c16 alone, about 0.15 where the game's sunlit side is 0.46: the native "black smoke".
  shading.lit = REXCVAR_GET(cod3_native_effect_light) &&
                ShaderNames(base, g::ReadU32(base, device + kDeviceVertexShader), 0x368, "DIR_TO_LIGHT");
  if (shading.lit) {
    float c19[4], c24[4];
    for (uint32_t i = 0; i < 4; ++i) {
      shading.light_way[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 18 + 4 * i);
      c19[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 19 + 4 * i);
      c24[i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * 24 + 4 * i);
      for (uint32_t r = 0; r < 3; ++r) {
        shading.light_rows[r][i] = g::ReadF32(base, device + kDeviceVertexConstants + 16 * (20 + r) + 4 * i);
      }
    }
    for (uint32_t k = 0; k < 3; ++k) shading.light_color[k] = c24[k] * c19[k];  // red, green, blue
  }
  e.read_push = soft[6][0];  // rn44j
  e.read_fade[0] = c14[0];
  e.read_fade[1] = c14[1];
  std::memcpy(e.read_tint, c16, sizeof e.read_tint);
  // side115: c10 and c11 are the projection's z and w rows (the view looks down +z); a depth that falls with the
  // distance is the backward depth SceneCamera turns over for the world. The effects were drawn with it unturned,
  // so ngl_vk's depth test passed them in front of everything (cod3mp's mist through walls and hills).
  {
    const auto view_depth = [&soft](float z) {
      const float w = soft[5][2] * z + soft[5][3];
      return (soft[4][2] * z + soft[4][3]) / (w != 0.0f ? w : 1.0f);
    };
    const bool reversed_view = view_depth(1000.0f) < view_depth(10.0f);
    // rn10: c10 and c11 are the soft pair's alone; the plain pair's flushes find there whatever was set last. Theirs
    // is read from c0..c3 (which both pairs take): two points along the view (where c3's w is 10 and 1000, on the
    // line through c3.xyz) and their depths z / w.
    const float* z_row = &e.columns[8];
    const float* w_row = &e.columns[12];
    const float along = w_row[0] * w_row[0] + w_row[1] * w_row[1] + w_row[2] * w_row[2];
    const float z_along = z_row[0] * w_row[0] + z_row[1] * w_row[1] + z_row[2] * w_row[2];
    const auto screen_depth = [&](float w) { return ((w - w_row[3]) / along * z_along + z_row[3]) / w; };
    const bool reversed_screen =
        std::isfinite(along) && along > 0.0f && screen_depth(1000.0f) < screen_depth(10.0f);
    e.reversed = e.soft ? reversed_view : reversed_screen;
    static std::atomic<int> differ{0};
    if (e.soft && reversed_view != reversed_screen && Watching() && differ.fetch_add(1) < 8) {
      REXLOG_INFO("cod3: ngl side: effect flush (soft): c0..c3 say depth {} but c10/c11 say {}",
                  reversed_screen ? "backward" : "forward", reversed_view ? "backward" : "forward");
    }
  }
  shading.soft = e.soft;
  shading.reversed = e.reversed;
  std::memcpy(shading.screen, e.columns, sizeof shading.screen);
  std::memcpy(shading.fade, c14, sizeof shading.fade);
  std::memcpy(shading.tint, c16, sizeof shading.tint);
  if (flipbook) std::memcpy(shading.frame_size, c17, sizeof shading.frame_size);
  e.corners = std::make_shared<EffectCorners>(
      GpuPointer(base, vertices + EffectCornerReader::kBytes * first_corner), quads, endian != 0, shading);
  e.list = g_list_sends.load(std::memory_order_relaxed);
  // [rexglue-native] 2026-11-10 rn42f: the native side's flushes beside the GPU's (LogEffectFlushes): those kept with
  // 0D84C000 or with the square flush's fade (c14.x -0.0005882), once per (texture, quad count, kind), up to 60 lines
  // from frame 600, with the frame, the first index, c14, the first corner (place, and color after c16 and the fade)
  // and NGL's own record of stage 0's texture (0x82910D68, FUN_8213EB90's cache), to see which texture the batcher
  // meant (debug only). rn42g: and the color mask, with any flush that writes no color, and the first 8 other textures'
  // flushes from frame 1800 (once per texture), to check that the mask reads F for them.
  if (REXCVAR_GET(cod3_debug_ngl_side) && g_frames >= 600 && quads) {
    const uint32_t texture_at = TexturePage(e.texture[1]);
    const bool square_kind = std::fabs(c14[0] + 0.0005882f) < 0.00002f;
    static std::mutex rn42f_lock;
    static std::vector<uint64_t> rn42f_seen;
    static std::vector<uint32_t> rn42g_others;
    bool other = false;
    if (texture_at != 0x0D84C000u && !square_kind && (color_mask & 7u) != 0 && g_frames >= 1800) {
      std::lock_guard<std::mutex> hold(rn42f_lock);
      other = rn42g_others.size() < 8 &&
              std::find(rn42g_others.begin(), rn42g_others.end(), texture_at) == rn42g_others.end();
      if (other) rn42g_others.push_back(texture_at);
    }
    if (texture_at == 0x0D84C000u || square_kind || (color_mask & 7u) == 0 || other) {
      const uint64_t key = (uint64_t{texture_at} << 32) ^ (uint64_t{quads} << 4) ^ (square_kind ? 1u : 0u) ^
                           (other ? 2u : 0u);
      std::lock_guard<std::mutex> hold(rn42f_lock);
      if (rn42f_seen.size() < 60 && std::find(rn42f_seen.begin(), rn42f_seen.end(), key) == rn42f_seen.end()) {
        rn42f_seen.push_back(key);
        const float* first = e.corners->Made().data();
        uint32_t color;
        std::memcpy(&color, &first[7], 4);
        // rn43d: NGL's record of stage 0's texture, the campaign's address (cod3mp's isn't found: logged as 0)
#if defined(COD3_MP)
        constexpr uint32_t kStageZeroRecord = 0;
#else
        constexpr uint32_t kStageZeroRecord = 0x82910D68;
#endif
        const uint32_t stage_zero = kStageZeroRecord ? g::ReadU32(base, kStageZeroRecord) : 0u;
        REXLOG_INFO("cod3: ngl side: rn42f native flush (frame {}): texture {:08X}, {} quads from index {}, {}, c14 "
                    "({:.4g} {:.4g}), first corner ({:.1f} {:.1f} {:.1f}) color {:08X}; stage 0 by NGL {:08X}; color "
                    "mask {:X}{}",
                    g_frames, texture_at, quads, first_index, e.soft ? "soft" : "plain", c14[0], c14[1], first[0],
                    first[1], first[2], color, stage_zero, color_mask,
                    (color_mask & 7u) == 0 && (color_mask & 8u) && HeatHazeOn()   // [rexglue-native-fx] 2026-11-11 fx1
                        ? " (the heat haze's mask)"                                  // [rexglue-native-fx]
                        : (color_mask & 7u) == 0 && REXCVAR_GET(cod3_debug_ngl_side_effect_mask) ? " (left out)" : "");
      }
    }
  }
  // [rexglue-native] 2026-11-09 rn8: which shaders each flush is drawn with. The native side draws every flush as the
  // pixel shader 8356D96B does (texture x color, the texture's alpha), but rn5's mace2 had a dust cloud drawn as
  // white-edged boxes and its rain missing (owner 14:03: "smoke effects are boxes"). Each pair of shaders with each
  // texture once (the first 64), with the dump frames' flushes; the first 16 pairs' shaders saved as
  // ngl-side-effect<N>-vs/-ps-*.bin (tools/ps_names.py names their constants).
  if (Watching()) {
    static std::mutex pairs_lock;
    static std::unordered_map<uint64_t, int> pairs;  // vertex shader << 32 | pixel shader -> its number
    static std::unordered_set<uint64_t> seen;        // pair number << 32 | texture
    const uint32_t vs = g::ReadU32(base, device + kDeviceVertexShader);
    const uint32_t ps = g::ReadU32(base, device + kDevicePixelShader);
    const uint32_t texture_at = TexturePage(e.texture[1]);
    std::lock_guard<std::mutex> hold(pairs_lock);
    const auto pair = pairs.emplace(uint64_t{vs} << 32 | ps, static_cast<int>(pairs.size()));
    if (pair.second && pair.first->second < 16) {
      const std::string prefix = "ngl-side-effect" + std::to_string(pair.first->second);
      SaveShader(base, vs, 0x368, 0x1C, true, prefix);
      SaveShader(base, ps, 0x28, 0x18, false, prefix);
    }
    if (seen.size() < 64 && seen.insert(uint64_t(pair.first->second) << 32 | texture_at).second) {
      const std::vector<float>& corners = e.corners->Made();
      uint32_t color0 = 0;
      std::memcpy(&color0, &corners[7], 4);
      REXLOG_INFO("cod3: ngl side: effect shaders {} (vertex {:08X}, pixel {:08X}): texture {:08X} {}x{} format {} "
                  "swizzle {:03X}, blend {:08X}, {} quads; c14 ({:.4g} {:.4g}) c16 ({:.4g} {:.4g} {:.4g} {:.4g}) c17 "
                  "({:.4g} {:.4g}){}; soft c12.x {:.4g}; pixel c0 ({:.4g} {:.4g} {:.4g} {:.4g}); first corner ({:.1f} "
                  "{:.1f} {:.1f}) uv ({:.3f} {:.3f}) color {:08X}; corners {}",
                  pair.first->second, vs, ps, texture_at, (e.texture[2] & 0x1FFF) + 1,
                  ((e.texture[2] >> 13) & 0x1FFF) + 1, e.texture[1] & 0x3F, (e.texture[3] >> 1) & 0xFFF,
                  e.blend_control, quads, c14[0], c14[1], c16[0], c16[1], c16[2], c16[3], c17[0], c17[1],
                  flipbook ? " (a flipbook)" : "", soft[6][0], e.pixel_c0[0], e.pixel_c0[1], e.pixel_c0[2],
                  e.pixel_c0[3], corners[0], corners[1], corners[2], corners[3], corners[4], color0,
                  Words(base, vertices + 4 * kEffectCornerWords * first_corner, kEffectCornerWords));
      // [rexglue-native] 2026-11-09 rn11: rn10b still had white-edged dark squares natively (The Mace, frame 3000).
      // The first quad's four corners (place, texture coordinates after c17, alpha), the texture fetch constant's six
      // words (its address modes and filters), and the texture's top level saved as ngl-side-fxtex-<address>.ppm with
      // its alpha as ngl-side-fxtex-<address>-alpha.ppm.
      std::string corners_text;
      for (uint32_t c = 0; c < 4; ++c) {
        const float* k = &corners[static_cast<size_t>(c) * NGL_VK_CORNER_FLOATS];
        uint32_t color = 0;
        std::memcpy(&color, &k[7], 4);
        char item[96];
        std::snprintf(item, sizeof item, "%s(%.1f %.1f %.1f uv %.3f %.3f a %u)", c ? " " : "", k[0], k[1], k[2], k[3],
                      k[4], color >> 24);
        corners_text += item;
      }
      REXLOG_INFO("cod3: ngl side: effect texture {:08X}: fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}; first quad {}",
                  texture_at, e.texture[0], e.texture[1], e.texture[2], e.texture[3], e.texture[4], e.texture[5],
                  corners_text);
      const auto save = [texture_at](const std::vector<uint8_t>& bgra, uint32_t width, uint32_t height,
                                     const char* suffix) {
        std::vector<uint8_t> rgba(bgra.size()), alpha(bgra.size());
        for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
          rgba[i] = bgra[i + 2];
          rgba[i + 1] = bgra[i + 1];
          rgba[i + 2] = bgra[i];
          alpha[i] = alpha[i + 1] = alpha[i + 2] = bgra[i + 3];
        }
        char name[64];
        std::snprintf(name, sizeof name, "ngl-side-fxtex-%08X%s.ppm", texture_at, suffix);
        SavePpm(ScreenshotFolder() / name, rgba.data(), width, height);
        std::snprintf(name, sizeof name, "ngl-side-fxtex-%08X%s-alpha.ppm", texture_at, suffix);
        SavePpm(ScreenshotFolder() / name, alpha.data(), width, height);
      };
      std::vector<uint8_t> bgra;
      uint32_t width = 0, height = 0;
      std::string why;
      // dumpgate: the pictures only with cod3_debug_ngl_side. Watching() is true in every native game, so up to 64
      // effect textures were decoded and saved twice each on the game's thread, at their first effect draw.
      const bool dumps = DebugDumps();
      if (dumps && DecodeFetch(base, e.texture, bgra, width, height, why)) save(bgra, width, height, "");
      // rn12: a small packed texture's whole packed tile (the fetch constant's pitch, square), to see where its top
      // level really is
      const bool packed = ((e.texture[5] >> 11) & 1) != 0;
      const uint32_t tile = std::min<uint32_t>(256, std::max<uint32_t>(32, ((e.texture[0] >> 22) & 0x1FF) * 32));
      if (dumps && packed && width <= 16 && height <= 16 &&
          DecodeFetchAt(base, e.texture, 0, 0, tile, tile, bgra)) {
        save(bgra, tile, tile, "-tile");
      }
    }
  }
  if (shown.fetch_add(1, std::memory_order_relaxed) < 6) {
    const std::vector<float>& corners = e.corners->Made();
    REXLOG_INFO("cod3: ngl side: effect flush: {} quads from index {} (corners at {:08X}, byte order {}), texture {}x{} "
                "format {}, blend {:08X}; first corner ({:.1f} {:.1f} {:.1f}) uv ({:.3f} {:.3f}); c14 ({:.4g} {:.4g} "
                "{:.4g} {:.4g}) c16 ({:.4g} {:.4g} {:.4g} {:.4g}) c17 ({:.4g} {:.4g} {:.4g} {:.4g}){}; "
                "soft distance c12.x {:.4g}, the first corner's scale {:.4g}; pixel c0 ({:.4g} {:.4g} {:.4g} {:.4g}){}",
                quads, first_index, vertices, endian, (e.texture[2] & 0x1FFF) + 1, ((e.texture[2] >> 13) & 0x1FFF) + 1,
                e.texture[1] & 0x3F, e.blend_control, corners[0], corners[1], corners[2], corners[3],
                corners[4], c14[0], c14[1], c14[2], c14[3], c16[0], c16[1], c16[2], c16[3], c17[0], c17[1], c17[2],
                c17[3], flipbook ? ", a flipbook" : "", soft[6][0], corners[5], e.pixel_c0[0], e.pixel_c0[1],
                e.pixel_c0[2], e.pixel_c0[3], e.reversed ? "; depth backward" : "");
  }
  // rn42g: a flush that writes none of the frame's colors (RB_COLOR_MASK without its red, green and blue bits; the
  // tank smoke's two effects write the frame's alpha alone) shows nothing in the game's colors: not kept.
  // [rexglue-native-fx] 2026-11-11 fx1: unless it is the heat haze's mask (it writes the alpha), drawn into ngl_vk's
  // heat mask
  if ((color_mask & 7u) == 0 && (color_mask & 8u) != 0 && HeatHazeOn()) e.heat = true;  // [rexglue-native-fx]
  if (!e.heat && REXCVAR_GET(cod3_debug_ngl_side_effect_mask) && (color_mask & 7u) == 0) return;  // [rexglue-native-fx]
  e.split = CurrentScenePart(base, e.part);  // [thread2 ssview] 2026-12-08: the player it was drawn for
  float scene_fog[7];  // and that player's fog, from the scene the flush was drawn in (read while it is this list's)
  const uint32_t flush_scene = g::ReadU32(base, kCurrentScene);
  if (e.split && Pointer(flush_scene) && ReadSceneFog(base, flush_scene, scene_fog) && scene_fog[1] > scene_fog[0]) {
    e.scene_fog = true;  // as FogWith gives a draw
    e.fog[0] = scene_fog[0];
    e.fog[1] = scene_fog[1];
    e.fog[2] = scene_fog[3];
    e.fog_color = UnitByte(scene_fog[4]) | UnitByte(scene_fog[5]) << 8 | UnitByte(scene_fog[6]) << 16 |
                  UnitByte(scene_fog[2]) << 24;
  }
  if (Pointer(flush_scene) && Readable(flush_scene + kSceneProjection + 4 * 15)) {
    e.scene_projection = true;
    for (uint32_t k = 0; k < 16; ++k) {
      e.projection[k] = g::ReadF32(base, flush_scene + kSceneProjection + 4 * k);
      e.scene_projection = e.scene_projection && std::isfinite(e.projection[k]);
    }
  }
  std::lock_guard<std::mutex> lock(g_effect_mutex);
  const uint64_t list = e.list;
  g_effects.erase(std::remove_if(g_effects.begin(), g_effects.end(),
                                 [list](const EffectDraw& kept) { return kept.list + 1 < list; }),
                  g_effects.end());
  if (g_effects.size() < kEffectMaxDraws) {
    g_effects.push_back(std::move(e));
  } else {  // rn42n: said once, so a level that still fills it shows in the log
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
      REXLOG_WARN("cod3: ngl side: more than {} effect flushes in two lists; the rest of list {} isn't drawn",
                  kEffectMaxDraws, list);
  }
}
#endif

}  // namespace
}  // namespace cod3::ngl_side
