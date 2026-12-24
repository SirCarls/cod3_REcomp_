// ngl_side/04_xenos_texture_decode.inc: part 4 of 33 of ngl_side.cpp, 1090 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)
// ---------------------------------------------------------------------------------------------------------------
// Xenos textures to BGRA8.

struct Format {
  uint32_t block;   // texels across a block (1 or 4)
  uint32_t bytes;   // bytes a block
  uint32_t log2_bytes;
};

bool FormatOf(uint32_t format, Format* f) {
  switch (format) {
    case 2:   // k_8 (side141: one channel a texel, as hostage's smoke's k_8_A: drawn as flat squares without it)
    case 8:   // k_8_A
    case 9:   // k_8_B
      *f = {1, 1, 0};
      return true;
    case 10:  // k_8_8
    case 3:   // k_1_5_5_5 (side198: the 16-bit packed kinds, unpacked in DecodeSurface)
    case 4:   // k_5_6_5
    case 5:   // k_6_5_5
    case 15:  // k_4_4_4_4
      *f = {1, 2, 1};
      return true;
    case 6:   // k_8_8_8_8
    case 50:  // k_8_8_8_8_AS_16_16_16_16 (the same texels, filtered wider)
    case 7:   // k_2_10_10_10 (side198: the 32-bit packed kinds, unpacked in DecodeSurface)
    case 54:  // k_2_10_10_10_AS_16_16_16_16
    case 16:  // k_10_11_11
    case 55:  // k_10_11_11_AS_16_16_16_16
    case 17:  // k_11_11_10
    case 56:  // k_11_11_10_AS_16_16_16_16
      *f = {1, 4, 2};
      return true;
    case 18:  // k_DXT1
    case 51:  // k_DXT1_AS_16_16_16_16
    case 58:  // k_DXT3A (one channel, four bits a texel)
    case 59:  // k_DXT5A (one channel, a BC4 block)
      *f = {4, 8, 3};
      return true;
    case 19:  // k_DXT2_3
    case 20:  // k_DXT4_5
    case 52:  // k_DXT2_3_AS_16_16_16_16
    case 53:  // k_DXT4_5_AS_16_16_16_16
    case 49:  // k_DXN (two channels, two BC4 blocks)
      *f = {4, 16, 4};
      return true;
    default:
      return false;
  }
}

// The Xenos 2D tiling, in blocks: the row's part, then the block's offset (Xenia's TiledOffset2DOuter / Inner).
int32_t TiledRow(int32_t y, int32_t width, uint32_t log2_bytes) {
  const int32_t macro = ((y >> 5) * (width >> 5)) << (log2_bytes + 7);
  const int32_t micro = ((y & 6) << 2) << log2_bytes;
  return macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 8) << (3 + log2_bytes)) + ((y & 1) << 4);
}

int32_t TiledOffset(int32_t x, int32_t y, uint32_t log2_bytes, int32_t row) {
  const int32_t macro = (x >> 5) << (log2_bytes + 7);
  const int32_t micro = (x & 7) << log2_bytes;
  const int32_t offset = row + (macro + ((micro & ~0xF) << 1) + (micro & 0xF));
  return ((offset & ~0x1FF) << 3) + ((offset & 0x1C0) << 2) + (offset & 0x3F) + ((y & 16) << 7) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6);
}

void SwapBlock(uint8_t* b, uint32_t bytes, uint32_t endian) {
  for (uint32_t i = 0; i + 3 < bytes; i += 4) {
    uint8_t* w = b + i;
    switch (endian) {
      case 1:  // 8 in 16
        std::swap(w[0], w[1]);
        std::swap(w[2], w[3]);
        break;
      case 2:  // 8 in 32
        std::swap(w[0], w[3]);
        std::swap(w[1], w[2]);
        break;
      case 3:  // 16 in 32
        std::swap(w[0], w[2]);
        std::swap(w[1], w[3]);
        break;
      default:
        break;
    }
  }
}

void Color565(uint16_t c, uint8_t out[4]) {
  out[0] = static_cast<uint8_t>(((c >> 11) & 31) * 255 / 31);
  out[1] = static_cast<uint8_t>(((c >> 5) & 63) * 255 / 63);
  out[2] = static_cast<uint8_t>((c & 31) * 255 / 31);
  out[3] = 255;
}

// A BC1 color block (little-endian, after the swap) into 16 rgba texels; four colors always when `four` (BC2, BC3).
void DecodeColors(const uint8_t* b, bool four, uint8_t texels[16][4]) {
  const uint16_t c0 = static_cast<uint16_t>(b[0] | b[1] << 8), c1 = static_cast<uint16_t>(b[2] | b[3] << 8);
  uint8_t colors[4][4];
  Color565(c0, colors[0]);
  Color565(c1, colors[1]);
  if (four || c0 > c1) {
    for (int k = 0; k < 4; ++k) {
      colors[2][k] = static_cast<uint8_t>((2 * colors[0][k] + colors[1][k]) / 3);
      colors[3][k] = static_cast<uint8_t>((colors[0][k] + 2 * colors[1][k]) / 3);
    }
  } else {
    for (int k = 0; k < 4; ++k) colors[2][k] = static_cast<uint8_t>((colors[0][k] + colors[1][k]) / 2);
    colors[3][0] = colors[3][1] = colors[3][2] = colors[3][3] = 0;
  }
  const uint32_t bits = static_cast<uint32_t>(b[4] | b[5] << 8 | b[6] << 16) | static_cast<uint32_t>(b[7]) << 24;
  for (int t = 0; t < 16; ++t) std::memcpy(texels[t], colors[(bits >> (2 * t)) & 3], 4);
}

// A BC4 block (eight bytes: two ends, then 3-bit picks) into one channel of 16 texels.
void DecodeChannelBlock(const uint8_t* b, uint8_t texels[16][4], int channel) {
  uint32_t a[8] = {b[0], b[1]};
  if (a[0] > a[1]) {
    for (int k = 1; k < 7; ++k) a[k + 1] = ((7 - k) * a[0] + k * a[1]) / 7;
  } else {
    for (int k = 1; k < 5; ++k) a[k + 1] = ((5 - k) * a[0] + k * a[1]) / 5;
    a[6] = 0;
    a[7] = 255;
  }
  uint64_t bits = 0;
  for (int k = 0; k < 6; ++k) bits |= static_cast<uint64_t>(b[2 + k]) << (8 * k);
  for (int t = 0; t < 16; ++t) texels[t][channel] = static_cast<uint8_t>(a[(bits >> (3 * t)) & 7]);
}

void DecodeBlock(const uint8_t* b, uint32_t format, uint8_t texels[16][4]) {
  if (format == 58 || format == 59 || format == 49) {  // side141: one or two channels; the others 0, 0, 1 as sampled
    for (int t = 0; t < 16; ++t) {
      texels[t][0] = texels[t][1] = texels[t][2] = 0;
      texels[t][3] = 255;
    }
    if (format == 58) {
      for (int t = 0; t < 16; ++t) texels[t][0] = static_cast<uint8_t>(((b[t / 2] >> (4 * (t & 1))) & 15) * 17);
    } else {
      DecodeChannelBlock(b, texels, 0);
      if (format == 49) DecodeChannelBlock(b + 8, texels, 1);
    }
    return;
  }
  if (format == 51) format = 18;  // the AS_16_16_16_16 kinds hold the same blocks
  if (format == 52) format = 19;
  if (format == 53) format = 20;
  if (format == 18) {
    DecodeColors(b, false, texels);
  } else if (format == 19) {
    DecodeColors(b + 8, true, texels);
    for (int t = 0; t < 16; ++t) {
      const uint32_t a = (b[t / 2] >> (4 * (t & 1))) & 15;
      texels[t][3] = static_cast<uint8_t>(a * 17);
    }
  } else {  // 20
    DecodeColors(b + 8, true, texels);
    uint32_t a[8] = {b[0], b[1]};
    if (a[0] > a[1]) {
      for (int k = 1; k < 7; ++k) a[k + 1] = ((7 - k) * a[0] + k * a[1]) / 7;
    } else {
      for (int k = 1; k < 5; ++k) a[k + 1] = ((5 - k) * a[0] + k * a[1]) / 5;
      a[6] = 0;
      a[7] = 255;
    }
    uint64_t bits = 0;
    for (int k = 0; k < 6; ++k) bits |= static_cast<uint64_t>(b[2 + k]) << (8 * k);
    for (int t = 0; t < 16; ++t) texels[t][3] = static_cast<uint8_t>(a[(bits >> (3 * t)) & 7]);
  }
}

uint32_t Log2Ceil(uint32_t v) {
  uint32_t l = 0;
  while (l < 31 && (1u << l) < v) ++l;
  return l;
}

// side198: a packed texel's channels x, y, z, w (as the GPU numbers them, x in the low bits) as bytes: each field's
// bits, low first; a format with no w field gets 255 there.
struct PackedFields {
  uint8_t bits[4];
};

bool PackedFormat(uint32_t format, PackedFields* fields) {
  switch (format) {
    case 3: *fields = {{5, 5, 5, 1}}; return true;    // k_1_5_5_5
    case 4: *fields = {{5, 6, 5, 0}}; return true;    // k_5_6_5
    case 5: *fields = {{6, 5, 5, 0}}; return true;    // k_6_5_5
    case 15: *fields = {{4, 4, 4, 4}}; return true;   // k_4_4_4_4
    case 7:
    case 54: *fields = {{10, 10, 10, 2}}; return true;  // k_2_10_10_10
    case 16:
    case 55: *fields = {{10, 11, 11, 0}}; return true;  // k_10_11_11
    case 17:
    case 56: *fields = {{11, 11, 10, 0}}; return true;  // k_11_11_10
    default: return false;
  }
}

void UnpackTexel(uint32_t word, const PackedFields& fields, uint8_t texel[4]) {
  uint32_t shift = 0;
  for (int k = 0; k < 4; ++k) {
    const uint32_t n = fields.bits[k];
    if (n == 0) {
      texel[k] = 255;
      continue;
    }
    const uint32_t value = (word >> shift) & ((1u << n) - 1);
    texel[k] = static_cast<uint8_t>((value * 255 + ((1u << n) - 1) / 2) / ((1u << n) - 1));
    shift += n;
  }
}

// One surface's texels as BGRA8 rows: width x height texels in blocks of format f from `source` (`bytes` long), tiled
// or not with pitch_blocks blocks a row, the first block at (offset_x, offset_y) in blocks (a level inside a packed
// surface); each texel's channels picked by the fetch constant's swizzle.
// [acct2-bro] 2026-11-14 rn89a: block rows by_first to by_end - 1 of such a surface into bgra (width x height x 4
// bytes, made by the caller), with buffers of its own, so that bands of one surface can be decoded on several threads.
void DecodeSurfaceRows(const uint8_t* source, size_t bytes, const Format& f, uint32_t format, uint32_t endian,
                       uint32_t swizzle, bool tiled, uint32_t pitch_blocks, uint32_t offset_x, uint32_t offset_y,
                       uint32_t width, uint32_t height, uint32_t by_first, uint32_t by_end, uint8_t* bgra) {
  const uint32_t blocks_x = (width + f.block - 1) / f.block;
  uint8_t block[16];
  uint8_t texels[16][4];
  PackedFields packed{};
  const bool is_packed = PackedFormat(format, &packed);  // side198
  for (uint32_t by = by_first; by < by_end; ++by) {
    const int32_t sy = static_cast<int32_t>(by + offset_y);
    const int32_t row = tiled ? TiledRow(sy, static_cast<int32_t>(pitch_blocks), f.log2_bytes) : 0;
    for (uint32_t bx = 0; bx < blocks_x; ++bx) {
      const int32_t sx = static_cast<int32_t>(bx + offset_x);
      const uint32_t index = tiled ? static_cast<uint32_t>(TiledOffset(sx, sy, f.log2_bytes, row)) >> f.log2_bytes
                                   : static_cast<uint32_t>(sy) * pitch_blocks + static_cast<uint32_t>(sx);
      if (static_cast<size_t>(index) * f.bytes + f.bytes > bytes) continue;
      if (f.bytes < 4) {  // side141: one or two bytes a texel: each byte found through the 32-bit word swap
        const size_t at = static_cast<size_t>(index) * f.bytes;
        const size_t flip = endian == 1 ? 1u : endian == 2 ? 3u : endian == 3 ? 2u : 0u;  // 8in16, 8in32, 16in32
        uint8_t v[2] = {0, 0};
        for (uint32_t k = 0; k < f.bytes; ++k) {
          const size_t from = (at + k) ^ flip;
          v[k] = from < bytes ? source[from] : uint8_t{0};
        }
        if (is_packed) {  // side198: the 16-bit word, x in its low bits
          UnpackTexel(uint32_t{v[0]} | uint32_t{v[1]} << 8, packed, texels[0]);
        } else {
          texels[0][0] = v[0];
          texels[0][1] = f.bytes > 1 ? v[1] : 0;
          texels[0][2] = 0;
          texels[0][3] = 255;
        }
      } else if (f.block == 1) {
        std::memcpy(block, source + static_cast<size_t>(index) * f.bytes, f.bytes);
        SwapBlock(block, f.bytes, endian);
        if (is_packed) {  // side198: the 32-bit word as the GPU reads it (after the swap, low byte first)
          UnpackTexel(uint32_t{block[0]} | uint32_t{block[1]} << 8 | uint32_t{block[2]} << 16 |
                          uint32_t{block[3]} << 24,
                      packed, texels[0]);
        } else {
          std::memcpy(texels[0], block, 4);
        }
      } else {
        std::memcpy(block, source + static_cast<size_t>(index) * f.bytes, f.bytes);
        SwapBlock(block, f.bytes, endian);
        DecodeBlock(block, format, texels);
      }
      for (uint32_t ty = 0; ty < f.block; ++ty) {
        for (uint32_t tx = 0; tx < f.block; ++tx) {
          const uint32_t x = bx * f.block + tx, y = by * f.block + ty;
          if (x >= width || y >= height) continue;
          const uint8_t* t = texels[ty * f.block + tx];
          // the fetch constant's swizzle picks each channel: 0-3 a channel, 4 zero, 5 one
          uint8_t c[4];
          for (int k = 0; k < 4; ++k) {
            const uint32_t s = (swizzle >> (3 * k)) & 7;
            c[k] = s < 4 ? t[s] : s == 5 ? 255 : 0;
          }
          uint8_t* out = &bgra[(static_cast<size_t>(y) * width + x) * 4];
          out[0] = c[2];
          out[1] = c[1];
          out[2] = c[0];
          out[3] = c[3];
        }
      }
    }
  }
}

// The whole surface (DecodeSurfaceRows over all its block rows).
// [acct2-bro] 2026-11-14 rn89a (owner 14:53, frame pacing): a new texture is decoded in the frame that first draws
// it; t106 (mace2, uncapped) had a 28-35 ms frame each time a few came at once (2-11 ms a texture). A surface of
// kBandTexels texels or more is decoded in up to kDecodeBands bands of block rows at once (at most half the CPUs, at
// least kMinBandRows rows a band), the last band on this thread. The pixels are the same as one pass's.
constexpr size_t kBandTexels = 256 * 256;
constexpr uint32_t kDecodeBands = 8, kMinBandRows = 8;
void DecodeSurface(const uint8_t* source, size_t bytes, const Format& f, uint32_t format, uint32_t endian,
                   uint32_t swizzle, bool tiled, uint32_t pitch_blocks, uint32_t offset_x, uint32_t offset_y,
                   uint32_t width, uint32_t height, std::vector<uint8_t>& bgra) {
  const uint32_t blocks_y = (height + f.block - 1) / f.block;
  bgra.assign(static_cast<size_t>(width) * height * 4, 0);
  uint32_t bands = 1;
  if (static_cast<size_t>(width) * height >= kBandTexels) {
    static const uint32_t cpus = std::max(1u, std::thread::hardware_concurrency());
    bands = std::min({kDecodeBands, std::max(1u, cpus / 2), std::max(1u, blocks_y / kMinBandRows)});
  }
  const uint32_t step = (blocks_y + bands - 1) / bands;
  std::vector<std::thread> helpers;
  uint32_t first = 0;
  for (uint32_t b = 0; b + 1 < bands && first < blocks_y; ++b, first += step) {
    const uint32_t end = std::min(blocks_y, first + step);
    try {
      helpers.emplace_back(DecodeSurfaceRows, source, bytes, f, format, endian, swizzle, tiled, pitch_blocks,
                           offset_x, offset_y, width, height, first, end, bgra.data());
    } catch (const std::system_error&) {  // no thread to be had: this band here
      DecodeSurfaceRows(source, bytes, f, format, endian, swizzle, tiled, pitch_blocks, offset_x, offset_y, width,
                        height, first, end, bgra.data());
    }
  }
  if (first < blocks_y) {
    DecodeSurfaceRows(source, bytes, f, format, endian, swizzle, tiled, pitch_blocks, offset_x, offset_y, width,
                      height, first, blocks_y, bgra.data());
  }
  for (std::thread& helper : helpers) helper.join();
}

// A Direct3D texture's top level as BGRA8 rows; false (and the reason) when it can't be read.
// A Direct3D texture's fetch constant: the six words the GPU takes it by (+0x1C in the texture object, or a fetch
// constant of the device's for a draw's textures, side85).
bool ReadFetch(uint8_t* base, uint32_t d3d, uint32_t fetch[6]) {
  if (!Pointer(d3d)) return false;
  for (int i = 0; i < 6; ++i) fetch[i] = g::ReadU32(base, d3d + kFetchConstant + 4 * i);
  return true;
}

// side185: how the GPU reads a texture beyond its format, which DecodeFetch doesn't apply: each channel's sign (the
// fetch constant's dword 0 bits 2-9, two bits a channel: 0 unsigned, 1 signed, 2 unsigned biased, 3 gamma, read as
// gamma-encoded and turned linear) and the fetch exponent (dword 3 bits 13-18, signed: what it fetches times
// 2^this). To see whether the sky (natively about a third darker on every level) is read another way: a count by
// kind, and the first textures that aren't plain, logged.
void NoteFetchKind(const uint32_t* fetch, uint32_t width, uint32_t height) {
  static std::atomic<int> plain{0}, gamma{0}, other{0}, shown{0};
  const uint32_t signs = (fetch[0] >> 2) & 0xFF;
  const int raw = static_cast<int>((fetch[3] >> 13) & 0x3F);
  const int exponent = raw >= 32 ? raw - 64 : raw;
  if (signs == 0 && exponent == 0) {
    plain.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  ((signs & 3) == 3 ? gamma : other).fetch_add(1, std::memory_order_relaxed);
  if (shown.fetch_add(1, std::memory_order_relaxed) < 12) {
    REXLOG_INFO("cod3: ngl side: texture {}x{} format {} at {:08X}: fetch signs x {} y {} z {} w {}, exponent {} (so "
                "far {} plain, {} gamma, {} other)",
                width, height, fetch[1] & 0x3F, TexturePage(fetch[1]), signs & 3, (signs >> 2) & 3, (signs >> 4) & 3,
                signs >> 6, exponent, plain.load(), gamma.load(), other.load());
  }
}

bool DecodeFetch(uint8_t* base, const uint32_t* fetch, std::vector<uint8_t>& bgra, uint32_t& width,
                 uint32_t& height, std::string& why) {
  const bool tiled = (fetch[0] >> 31) != 0;
  const uint32_t pitch = ((fetch[0] >> 22) & 0x1FF) * 32;
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t physical = TexturePage(fetch[1]);
  width = (fetch[2] & 0x1FFF) + 1;
  height = ((fetch[2] >> 13) & 0x1FFF) + 1;
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  const bool packed = ((fetch[5] >> 11) & 1) != 0;
  NoteFetchKind(fetch, width, height);  // side185
  Format f;
  if (!FormatOf(format, &f)) {
    why = "format " + std::to_string(format);
    return false;
  }
  const uint32_t blocks_x = (width + f.block - 1) / f.block, blocks_y = (height + f.block - 1) / f.block;
  // a small texture's top level in its packed mip tile (Xenia's GetPackedMipOffset, level 0)
  uint32_t offset_x = 0, offset_y = 0;
  if (packed && std::min(Log2Ceil(width), Log2Ceil(height)) <= 4) {
    if (Log2Ceil(width) > Log2Ceil(height)) {
      offset_y = 16 / f.block;
    } else {
      offset_x = 16 / f.block;
    }
  }
  uint32_t pitch_blocks = std::max(pitch / f.block, blocks_x + offset_x);
  if (tiled) pitch_blocks = (pitch_blocks + 31) & ~31u;
  const uint32_t rows = tiled ? (blocks_y + offset_y + 31) & ~31u : blocks_y + offset_y;
  const size_t bytes = static_cast<size_t>(pitch_blocks) * rows * f.bytes;
  if (bytes > kMaxTextureBytes || physical == 0) {
    why = "size or address out of range";
    return false;
  }
  DecodeSurface(GpuPointer(base, GuestAddress(physical)), std::min(bytes, PhysicalRoom(physical)), f, format, endian,
                swizzle, tiled, pitch_blocks, offset_x, offset_y, width, height, bgra);
  return true;
}

// [rexglue-native] 2026-11-09 rn12: a texture's memory read as a width x height picture from a given place (in blocks),
// with its fetch constant's format, tiling and pitch: a diagnostic, to see a small packed texture's whole packed tile
// (rn11: the 16x16 DXT1 effect texture 10444000 decodes as a framed square, the white-edged squares in The Mace).
bool DecodeFetchAt(uint8_t* base, const uint32_t* fetch, uint32_t offset_x, uint32_t offset_y, uint32_t width,
                   uint32_t height, std::vector<uint8_t>& bgra) {
  const bool tiled = (fetch[0] >> 31) != 0;
  const uint32_t pitch = ((fetch[0] >> 22) & 0x1FF) * 32;
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t physical = TexturePage(fetch[1]);
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  Format f;
  if (!FormatOf(format, &f) || physical == 0) return false;
  const uint32_t blocks_x = (width + f.block - 1) / f.block, blocks_y = (height + f.block - 1) / f.block;
  uint32_t pitch_blocks = std::max(pitch / f.block, blocks_x + offset_x);
  if (tiled) pitch_blocks = (pitch_blocks + 31) & ~31u;
  const uint32_t rows = tiled ? (blocks_y + offset_y + 31) & ~31u : blocks_y + offset_y;
  const size_t bytes = static_cast<size_t>(pitch_blocks) * rows * f.bytes;
  if (bytes > kMaxTextureBytes) return false;
  DecodeSurface(GpuPointer(base, GuestAddress(physical)), std::min(bytes, PhysicalRoom(physical)), f, format, endian,
                swizzle, tiled, pitch_blocks, offset_x, offset_y, width, height, bgra);
  return true;
}

bool Decode(uint8_t* base, uint32_t d3d, std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height,
            std::string& why) {
  uint32_t fetch[6];
  if (!ReadFetch(base, d3d, fetch)) {
    why = "no Direct3D texture";
    return false;
  }
  return DecodeFetch(base, fetch, bgra, width, height, why);
}

// The game's own smaller levels of a Direct3D texture (1 to its last), BGRA8 rows each, from where the GPU keeps them
// (acct2-decomp's for-acct2-bro/TEXTURE-LEVELS.md and tools/cod_convert/xtex.py layout(), checked on 7,169 of the
// game's textures and in the game): after the top level each level is a tiled surface of its own, pitch and rows
// rounded up to 32 blocks, until the first level whose shorter side is 16 texels or less; in a packed texture that
// level and every smaller one share one surface, each at GetPackedMipOffset's place. Levels 1 on start at the fetch
// constant's mip address when it has one (side75: soldiers' far levels came out grey when they were taken from right
// after the top level), else right after the top level. Only tiled 2D textures whose sides are powers of two; for
// others `levels` stays empty (the top level alone, as before).
void DecodeLevelsFetch(uint8_t* base, const uint32_t* fetch, std::vector<std::vector<uint8_t>>& levels) {
  levels.clear();
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t physical = TexturePage(fetch[1]);
  const uint32_t width = (fetch[2] & 0x1FFF) + 1, height = ((fetch[2] >> 13) & 0x1FFF) + 1;
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  const uint32_t last = (fetch[4] >> 6) & 0xF;
  const uint32_t mip_address = TexturePage(fetch[5]);
  const bool tiled = (fetch[0] >> 31) != 0, packed = ((fetch[5] >> 11) & 1) != 0;
  Format f;
  if (!tiled || !last || !physical || !FormatOf(format, &f) || (width & (width - 1)) || (height & (height - 1))) return;
  const uint32_t log2_w = Log2Ceil(width), log2_h = Log2Ceil(height);
  const uint32_t first_packed = std::min(log2_w, log2_h) > 4 ? std::min(log2_w, log2_h) - 4 : 0;
  auto round32 = [](uint32_t v) { return (v + 31) & ~31u; };
  size_t next = 0, shared_at = 0, top_bytes = 0;  // top_bytes: the top level's own surface (0 when it is shared)
  uint32_t shared_pitch = 0, shared_rows = 0;
  bool shared = false;
  for (uint32_t level = 0; level <= last; ++level) {
    const uint32_t w = std::max(1u, width >> level), h = std::max(1u, height >> level);
    const uint32_t blocks_x = (w + f.block - 1) / f.block, blocks_y = (h + f.block - 1) / f.block;
    size_t at;
    uint32_t pitch, rows, x = 0, y = 0;  // x, y: the level's place in a shared surface, in texels
    if (packed && level >= first_packed) {
      if (!shared) {
        shared = true;
        shared_at = next;
        shared_pitch = round32(blocks_x);
        shared_rows = round32(blocks_y);
        next += static_cast<size_t>(shared_pitch) * shared_rows * f.bytes;
      }
      const uint32_t step = level - first_packed;
      if (step < 3) {
        (log2_w > log2_h ? y : x) = 16u >> step;
      } else {
        (log2_w > log2_h ? x : y) = (1u << ((log2_w > log2_h ? log2_w : log2_h) - first_packed)) >> (step - 2);
      }
      at = shared_at;
      pitch = shared_pitch;
      rows = shared_rows;
    } else {
      at = next;
      pitch = round32(blocks_x);
      rows = round32(blocks_y);
      next += static_cast<size_t>(pitch) * rows * f.bytes;
      if (level == 0) top_bytes = next;
    }
    if (level == 0) continue;  // the top level is Decode's
    const size_t bytes = static_cast<size_t>(pitch) * rows * f.bytes;
    // a surface shared with the top level is at the base; every other is counted from where levels 1 on start
    const uint32_t start = (shared && first_packed == 0) ? physical
                           : mip_address ? mip_address : physical + static_cast<uint32_t>(top_bytes);
    const size_t from = (shared && first_packed == 0) ? at : at - top_bytes;
    if (from + bytes > kMaxTextureBytes || !PhysicalRoom(static_cast<size_t>(start) + from)) {
      levels.clear();
      return;
    }
    static int starts_shown = 0;  // diagnostics: where levels 1 on are, beside right after the top level
    if (level == 1 && starts_shown < 16) {
      ++starts_shown;
      REXLOG_INFO("cod3: ngl side: texture levels: base {:08X}, {}x{} format {}, {} levels, mip address {:08X}, top "
                  "level's end {:08X}",
                  physical, width, height, format, last + 1, mip_address, physical + static_cast<uint32_t>(top_bytes));
    }
    levels.emplace_back();
    DecodeSurface(GpuPointer(base, GuestAddress(start)) + from,
                  std::min(bytes, PhysicalRoom(static_cast<size_t>(start) + from)), f, format, endian, swizzle, true, pitch,
                  x / f.block, y / f.block, w, h, levels.back());
  }
}

// Smaller levels for a picture that has none of the game's (from an HD or user pack): each the level above averaged
// 2 x 2, down to 1 x 1. Sides that are powers of two only; otherwise none.
void BoxLevels(const std::vector<uint8_t>& top, uint32_t width, uint32_t height,
               std::vector<std::vector<uint8_t>>& levels) {
  levels.clear();
  if ((width & (width - 1)) || (height & (height - 1))) return;
  const std::vector<uint8_t>* above = &top;
  uint32_t w = width, h = height;
  while (w > 1 || h > 1) {
    const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    std::vector<uint8_t> level(static_cast<size_t>(nw) * nh * 4);
    for (uint32_t y = 0; y < nh; ++y) {
      for (uint32_t x = 0; x < nw; ++x) {
        for (int c = 0; c < 4; ++c) {
          uint32_t sum = 0;
          for (uint32_t dy = 0; dy < 2; ++dy) {
            for (uint32_t dx = 0; dx < 2; ++dx) {
              const uint32_t sx = std::min(w - 1, 2 * x + dx), sy = std::min(h - 1, 2 * y + dy);
              sum += (*above)[(static_cast<size_t>(sy) * w + sx) * 4 + c];
            }
          }
          level[(static_cast<size_t>(y) * nw + x) * 4 + c] = static_cast<uint8_t>((sum + 2) / 4);
        }
      }
    }
    levels.push_back(std::move(level));
    above = &levels.back();
    w = nw;
    h = nh;
  }
}

// A cut-out's smaller levels keep the top level's share of texels at alpha 128 or over (as xtex.py import's
// --alpha auto): each level's alpha is scaled so that the same share passes the cut. The game's own levels thin like
// a box filter (acct2-decomp 17:06: Saint-Lô's net goes from 28 % to 0 by 16 x 16), so far away a cut-out would
// fade out.
void KeepCoverage(const std::vector<uint8_t>& top, std::vector<std::vector<uint8_t>>& levels) {
  size_t passing = 0;
  for (size_t at = 3; at < top.size(); at += 4) passing += top[at] >= 128;
  const double share = top.empty() ? 0.0 : static_cast<double>(passing) / static_cast<double>(top.size() / 4);
  if (share <= 0.0) return;
  for (std::vector<uint8_t>& level : levels) {
    std::vector<uint8_t> alpha;
    for (size_t at = 3; at < level.size(); at += 4) alpha.push_back(level[at]);
    if (alpha.empty()) continue;
    const size_t keep = std::max<size_t>(1, static_cast<size_t>(share * static_cast<double>(alpha.size()) + 0.5));
    std::nth_element(alpha.begin(), alpha.begin() + static_cast<std::ptrdiff_t>(keep - 1), alpha.end(),
                     std::greater<uint8_t>());
    const uint8_t cut = alpha[keep - 1];  // the keep-th largest alpha
    if (cut == 0) continue;
    const double scale = 128.0 / cut;
    for (size_t at = 3; at < level.size(); at += 4) {
      level[at] = static_cast<uint8_t>(std::min(255.0, std::floor(level[at] * scale + 0.5)));
    }
  }
}

// ---------------------------------------------------------------------------------------------------------------
// The HD and user texture packs on the native path (owner 15:11: "make sure you know about the cod3 hd textures and
// the originals"). The setup tool rips every texture (data/cod3/textures/, hd_keys.tsv), upscales the color maps
// into data/cod3/hd_textures/ and builds the player's own pictures into data/cod3/user_textures/
// (docs/TEXTURE_REPLACEMENT.md, game/hd_textures.h). The GPU emulation swaps them in (patch 0016); ngl_vk is handed
// the game's own texture here, so the same lookup is made: the same key (patch 0016's ComputeKey), the same index
// lines, the user pack over the HD pack, the original's alpha kept. Only DXT1/3/5 for now (the color maps); a
// multiplayer match takes no replacements on this path yet.

std::filesystem::path ScreenshotFolder();  // below: <game folder>/userdata/logs/screenshots

// XXH64 with seed 0, the packs' hash (checked against the published vectors: "" EF46DB3751D8E999, "abc"
// 44BC2CF5AD770999).
uint64_t Xxh64(const uint8_t* p, size_t n) {
  constexpr uint64_t k1 = 11400714785074694791ull, k2 = 14029467366897019727ull, k3 = 1609587929392839161ull,
                     k4 = 9650029242287828579ull, k5 = 2870177450012600261ull;
  auto rotl = [](uint64_t x, int r) { return (x << r) | (x >> (64 - r)); };
  auto read64 = [](const uint8_t* q) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | q[i];
    return v;
  };
  auto step = [&](uint64_t acc, uint64_t v) { return rotl(acc + v * k2, 31) * k1; };
  size_t i = 0;
  uint64_t h;
  if (n >= 32) {
    uint64_t v[4] = {k1 + k2, k2, 0, 0ull - k1};
    for (; i + 32 <= n; i += 32) {
      for (int lane = 0; lane < 4; ++lane) v[lane] = step(v[lane], read64(p + i + 8 * lane));
    }
    h = rotl(v[0], 1) + rotl(v[1], 7) + rotl(v[2], 12) + rotl(v[3], 18);
    for (const uint64_t lane : v) h = (h ^ step(0, lane)) * k1 + k4;
  } else {
    h = k5;
  }
  h += n;
  for (; i + 8 <= n; i += 8) h = rotl(h ^ step(0, read64(p + i)), 27) * k1 + k4;
  if (i + 4 <= n) {
    const uint64_t word =
        uint64_t(p[i]) | uint64_t(p[i + 1]) << 8 | uint64_t(p[i + 2]) << 16 | uint64_t(p[i + 3]) << 24;
    h = rotl(h ^ (word * k1), 23) * k2 + k3;
    i += 4;
  }
  for (; i < n; ++i) h = rotl(h ^ (p[i] * k5), 11) * k1;
  h ^= h >> 33;
  h *= k2;
  h ^= h >> 29;
  h *= k3;
  return h ^ (h >> 32);
}

// A texture's pack key: its top level's blocks gathered into rows without padding (from inside its packed mip tile
// when the smaller side is 16 or less), byte-swapped as the GPU reads them, hashed. As patch 0016's ComputeKey: the
// pitch is at least the width, and a tiled pitch is aligned to 32 blocks.
bool TextureKeyFetch(uint8_t* base, const uint32_t* fetch, uint64_t& key, uint32_t& format_out) {
  const bool tiled = (fetch[0] >> 31) != 0;
  const uint32_t pitch = ((fetch[0] >> 22) & 0x1FF) * 32;
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t physical = TexturePage(fetch[1]);
  const uint32_t width = (fetch[2] & 0x1FFF) + 1, height = ((fetch[2] >> 13) & 0x1FFF) + 1;
  const bool packed = ((fetch[5] >> 11) & 1) != 0;
  Format f;
  if (!FormatOf(format, &f) || physical == 0) return false;
  const uint32_t blocks_x = (width + f.block - 1) / f.block, blocks_y = (height + f.block - 1) / f.block;
  uint32_t offset_x = 0, offset_y = 0;
  if (packed && std::min(Log2Ceil(width), Log2Ceil(height)) <= 4) {
    (Log2Ceil(width) > Log2Ceil(height) ? offset_y : offset_x) = 16 / f.block;
  }
  uint32_t pitch_blocks = std::max(pitch / f.block, blocks_x);
  if (tiled) pitch_blocks = (pitch_blocks + 31) & ~31u;
  const size_t span = std::min(static_cast<size_t>(pitch_blocks) * (((blocks_y + offset_y) + 31) & ~31u) * f.bytes,
                               PhysicalRoom(physical));
  if (span > kMaxTextureBytes) return false;
  const uint8_t* source = GpuPointer(base, GuestAddress(physical));
  std::vector<uint8_t> gathered(static_cast<size_t>(blocks_x) * blocks_y * f.bytes);
  uint8_t* out = gathered.data();
  for (uint32_t by = 0; by < blocks_y; ++by) {
    const int32_t sy = static_cast<int32_t>(by + offset_y);
    const int32_t row = tiled ? TiledRow(sy, static_cast<int32_t>(pitch_blocks), f.log2_bytes) : 0;
    for (uint32_t bx = 0; bx < blocks_x; ++bx, out += f.bytes) {
      const int32_t sx = static_cast<int32_t>(bx + offset_x);
      const size_t at = tiled ? static_cast<size_t>(TiledOffset(sx, sy, f.log2_bytes, row))
                              : (static_cast<size_t>(sy) * pitch_blocks + static_cast<size_t>(sx)) * f.bytes;
      if (at + f.bytes > span) return false;
      std::memcpy(out, source + at, f.bytes);
      SwapBlock(out, f.bytes, endian);
    }
  }
  key = Xxh64(gathered.data(), gathered.size());
  format_out = format;
  return true;
}

bool TextureKey(uint8_t* base, uint32_t d3d, uint64_t& key, uint32_t& format_out) {
  uint32_t fetch[6];
  return ReadFetch(base, d3d, fetch) && TextureKeyFetch(base, fetch, key, format_out);
}

struct PackEntry {
  std::filesystem::path file;
  uint32_t width, height, format;
  bool user;
};
std::unordered_map<uint64_t, PackEntry> g_pack;
bool g_pack_read = false;
size_t g_pack_bytes = 0;                               // BGRA bytes handed to ngl_vk from the packs
constexpr size_t kPackBudget = size_t(1536) << 20;     // beyond it, the game's own textures
constexpr uint32_t kPackSide = 2048;                    // the largest side taken (a smaller mip of a larger file)

// A pack's file name is plain: relative, no "..", no backslash, drive letter or control character (as the SDK's
// IsPlainPackFile).
bool PlainPackFile(const std::string& name) {
  if (name.empty() || name.size() > 255 || name[0] == '/') return false;
  for (const char c : name) {
    if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':') return false;
  }
  return name.find("..") == std::string::npos;
}

void ReadPack(const std::filesystem::path& folder, bool user) {
  std::error_code error;
  if (std::filesystem::file_size(folder / "index.tsv", error) > (size_t(64) << 20) || error) {
    // [acct2-main] 2026-11-14: said, not silent (a pack in use whose index can't be read is a fault)
    // [rexglue-native-platform] 2026-11-16: paths go into the log as UTF-8 (cod3::PathToUtf8). path::string() is the
    // ANSI code page on Windows and throws filesystem_error for a character outside it (a pack under a user folder
    // named outside the code page ended the game as the native renderer read its packs).
    REXLOG_WARN("cod3: ngl side: {} pack not read: {} ({})", user ? "user" : "HD",
                cod3::PathToUtf8(folder / "index.tsv"),  // [rexglue-native-platform] 2026-11-16
                error ? error.message() : std::string("larger than 64 MB"));
    return;
  }
  std::ifstream index(folder / "index.tsv");
  std::string line;
  int taken = 0;
  while (std::getline(index, line)) {
    // [acct2-bro] 2026-11-14 (acct2-main's platform review, 21:58): an index written on Windows ends its lines CR
    // LF; the CR stayed in the fifth field, PlainPackFile refused it and every line was skipped on Linux.
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> field;
    size_t from = 0;
    for (size_t tab; (tab = line.find('\t', from)) != std::string::npos; from = tab + 1) {
      field.push_back(line.substr(from, tab - from));
    }
    field.push_back(line.substr(from));
    if (field.size() < 5 || field[0].size() != 16 || !PlainPackFile(field[4])) continue;
    char* end = nullptr;
    const uint64_t key = std::strtoull(field[0].c_str(), &end, 16);
    if (*end) continue;
    PackEntry entry{folder / field[4], static_cast<uint32_t>(std::strtoul(field[1].c_str(), nullptr, 10)),
                    static_cast<uint32_t>(std::strtoul(field[2].c_str(), nullptr, 10)),
                    static_cast<uint32_t>(std::strtoul(field[3].c_str(), nullptr, 10)), user};
    g_pack[key] = entry;  // the user pack is read second, so its file wins
    ++taken;
  }
  REXLOG_INFO("cod3: ngl side: {} pack: {} textures ({})", user ? "user" : "HD", taken,
              cod3::PathToUtf8(folder));  // [rexglue-native-platform] 2026-11-16 UTF-8, not path::string()
}

// [rexglue-native-render] 2026-11-11 rn48h (from rexglue-native-settings): a pack chosen on the command line or in the environment
// (--texture_replacement_path, --texture_replacement_user_path; hd_textures.cpp's state kCommandLine, where the SDK
// takes it) is read from where it was chosen; the native side read only the game folder's packs.
void ReadChosenPack(const char* setting, bool user) {
  const std::string chosen = rex::cvar::GetFlagByName(setting);
  if (!chosen.empty()) ReadPack(cod3::Utf8ToPath(chosen), user);
}

// rn48h: the user pack's state in words, with its own folder (DescribeHdTextures names the HD pack's folder)
const char* DescribeUserTextures(HdTextures state) {
  return state == HdTextures::kNoPack ? "no pack (data/cod3/user_textures)" : DescribeHdTextures(state);
}

void ReadPacks() {
  if (g_pack_read) return;
  g_pack_read = true;
  // [acct2-main] 2026-11-14: a pack in use is read where hd_textures.cpp found it. It sets the SDK's
  // texture_replacement_path / texture_replacement_user_path to that folder (state kOn), as the command line does
  // for a test (kCommandLine, rn48h), so the native side and the GPU emulation always take the same packs (this
  // read data/cod3/... beside the folder ScreenshotFolder guessed, which from the AppImage wasn't the game's).
  const HdTextures hd_state = GetHdTextures(), user_state = hd::GetUserTextures();
  if (hd_state == HdTextures::kOn || hd_state == HdTextures::kCommandLine) {
    ReadChosenPack("texture_replacement_path", false);
  }
  if (user_state == HdTextures::kOn || user_state == HdTextures::kCommandLine) {
    ReadChosenPack("texture_replacement_user_path", true);
  }
  if (g_pack.empty()) {
    REXLOG_INFO("cod3: ngl side: no texture pack in use (HD textures: {}; user textures: {})",
                DescribeHdTextures(GetHdTextures()), DescribeUserTextures(hd::GetUserTextures()));
  }
}

// rn48h: during a multiplayer match, whether a pack's texture may replace the game's, by cod3_mp_texture_policy as
// the emulated path applies it (hd_textures.cpp, SetMultiplayerMode and LocalPolicy): "off" none; "insignia" only the
// world insignia on its fixed list (hd::MultiplayerInsigniaKeys) and only from the user pack; anything else is "all",
// every replacement as in the campaign. The native side took no pack at all in a match, so the insignia censor did
// not reach cod3mp's native picture. A texture made before the policy changes keeps its picture (the SDK makes its
// textures again on their next use).
bool PackAllowedInMatch(uint64_t key, bool user) {
  std::string policy = rex::cvar::GetFlagByName("cod3_mp_texture_policy");
  for (char& c : policy) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (policy == "off") return false;
  if (policy != "insignia") return true;
  if (!user) return false;
  size_t count = 0;
  const uint64_t* keys = hd::MultiplayerInsigniaKeys(count);
  return std::find(keys, keys + count, key) != keys + count;
}

// A pack's DDS file as BGRA rows, its largest level no larger than kPackSide a side, the guest's swizzle applied as
// Decode does; false (and the reason) when it can't be used. Every header value is checked before use.
bool DecodePackFile(const PackEntry& entry, uint32_t swizzle, std::vector<uint8_t>& bgra, uint32_t& width,
                    uint32_t& height, std::string& why) {
  static const char* kFourCc[3] = {"DXT1", "DXT3", "DXT5"};  // formats 18, 19, 20
  if (entry.format < 18 || entry.format > 20) {
    why = "format " + std::to_string(entry.format) + " not taken natively yet";
    return false;
  }
  std::ifstream file(entry.file, std::ios::binary);
  uint8_t header[128];
  if (!file.read(reinterpret_cast<char*>(header), sizeof header)) {
    why = "can't read";
    return false;
  }
  auto u32 = [&](int at) {
    return uint32_t(header[at]) | uint32_t(header[at + 1]) << 8 | uint32_t(header[at + 2]) << 16 |
           uint32_t(header[at + 3]) << 24;
  };
  const char* four_cc = kFourCc[entry.format - 18];
  if (std::memcmp(header, "DDS ", 4) || u32(4) != 124 || u32(76) != 32 || std::memcmp(header + 84, four_cc, 4)) {
    why = "not a plain DDS of the original's format";
    return false;
  }
  uint32_t w = u32(16), h = u32(12);
  const uint32_t levels = std::max(1u, u32(28));
  if (!w || !h || w > 16384 || h > 16384 || levels > 15) {
    why = "size out of range";
    return false;
  }
  Format f;
  FormatOf(entry.format, &f);
  auto level_bytes = [&](uint32_t lw, uint32_t lh) { return size_t((lw + 3) / 4) * ((lh + 3) / 4) * f.bytes; };
  size_t skip = 0;
  uint32_t level = 0;
  while (std::max(w, h) > kPackSide && level + 1 < levels) {
    skip += level_bytes(w, h);
    w = std::max(1u, w / 2);
    h = std::max(1u, h / 2);
    ++level;
  }
  if (std::max(w, h) > kPackSide) {
    why = "larger than " + std::to_string(kPackSide) + " without a smaller level";
    return false;
  }
  std::vector<uint8_t> blocks(level_bytes(w, h));
  if (!file.seekg(static_cast<std::streamoff>(sizeof header + skip)) ||
      !file.read(reinterpret_cast<char*>(blocks.data()), static_cast<std::streamsize>(blocks.size()))) {
    why = "shorter than its levels";
    return false;
  }
  width = w;
  height = h;
  bgra.assign(static_cast<size_t>(w) * h * 4, 0);
  uint8_t texels[16][4];
  const uint32_t blocks_x = (w + 3) / 4, blocks_y = (h + 3) / 4;
  for (uint32_t by = 0; by < blocks_y; ++by) {
    for (uint32_t bx = 0; bx < blocks_x; ++bx) {
      DecodeBlock(&blocks[(static_cast<size_t>(by) * blocks_x + bx) * f.bytes], entry.format, texels);
      for (uint32_t ty = 0; ty < 4; ++ty) {
        for (uint32_t tx = 0; tx < 4; ++tx) {
          const uint32_t x = bx * 4 + tx, y = by * 4 + ty;
          if (x >= w || y >= h) continue;
          const uint8_t* t = texels[ty * 4 + tx];
          uint8_t c[4];
          for (int k = 0; k < 4; ++k) {
            const uint32_t s = (swizzle >> (3 * k)) & 7;
            c[k] = s < 4 ? t[s] : s == 5 ? 255 : 0;
          }
          uint8_t* out = &bgra[(static_cast<size_t>(y) * w + x) * 4];
          out[0] = c[2];
          out[1] = c[1];
          out[2] = c[0];
          out[3] = c[3];
        }
      }
    }
  }
  return true;
}

// The pack's picture for a texture whose own top level is `original` (width x height), or false. Never more
// see-through than the original: an opaque original stays opaque, else each texel keeps at least its alpha.
bool PackPicture(uint8_t* base, const uint32_t* fetch, const std::vector<uint8_t>& original,
                 uint32_t original_width, uint32_t original_height, std::vector<uint8_t>& bgra, uint32_t& width,
                 uint32_t& height) {
  ReadPacks();
  if (g_pack.empty() || g_pack_bytes >= kPackBudget) return false;
  uint64_t key;
  uint32_t format;
  if (!TextureKeyFetch(base, fetch, key, format)) return false;
  const auto found = g_pack.find(key);
  if (found == g_pack.end()) return false;
  // rn48h: in a multiplayer match, by cod3_mp_texture_policy (it was no pack at all)
  if (hd::IsMultiplayerMode() && !PackAllowedInMatch(key, found->second.user)) return false;
  static int shown = 0;
  std::string why;
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  if (found->second.format != format || !DecodePackFile(found->second, swizzle, bgra, width, height, why)) {
    if (why.empty()) why = "the index names another format";
    REXLOG_INFO("cod3: ngl side: {:016x}: can't use {}: {}", key, found->second.file.filename().string(), why);
    return false;
  }
  bool opaque = true;
  for (size_t at = 3; at < original.size() && opaque; at += 4) opaque = original[at] == 255;
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      uint8_t& alpha = bgra[(static_cast<size_t>(y) * width + x) * 4 + 3];
      if (opaque) {
        alpha = 255;
      } else {
        const size_t ox = static_cast<size_t>(x) * original_width / width;
        const size_t oy = static_cast<size_t>(y) * original_height / height;
        alpha = std::max(alpha, original[(oy * original_width + ox) * 4 + 3]);
      }
    }
  }
  g_pack_bytes += bgra.size();
  if (shown++ < 8) {
    REXLOG_INFO("cod3: ngl side: {:016x} {}x{} replaced with {} ({}x{}, {} pack)", key, original_width,
                original_height, found->second.file.filename().string(), width, height,
                found->second.user ? "user" : "HD");
  }
  return true;
}

#endif  // COD3_NGL_VK

// ---------------------------------------------------------------------------------------------------------------
// The frame's quads and strings.

struct Quad {
  float x[4], y[4], u[4], v[4];
  uint32_t color[4];
  uint32_t texture;     // the NGL texture
  uint32_t scene = 0;   // for the listing: the scene, the quad's +0x50..+0x5C (z, flags, blend, its argument)
  uint32_t extra[4] = {};
  float key = 0.0f;     // rn47q, for the listing: its node's sort key, and which of the scene's lists it came from
  int list = -1;        // (0 the opaque list, 1 the blended one, 2 the third; -1 a string's glyph)
};

struct Text {  // a string node, for the listing
  uint32_t node, font, color;
  float x, y, scale_x, scale_y;
  int glyphs;
  std::string text;
};

struct Solid {  // a generic surface node (or an old material class's, side90) and its scene
  uint32_t scene, node;
  int old_class = kNotOld;
  bool decal = false;  // [rexglue-native stlo 2026-11-16] from the scene's decal list (+0x34C)
  bool after_fog = false;  // [rexglue-native thread2 2026-11-24] p47fog: from the blended list (+0x338), drawn after the fog pass
  // [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: in a scene with a cdWater node (TakeScene's water
  // sort): -1 a node of the opaque list keyed before the first water node; 1 the first water node, every node keyed
  // after it and the scene's late (third) list, which the game draws right after the opaque list (cdWheelMark,
  // cdDecal and the impact marks, blended and drawn after everything of the list anyway: 0); 0 any other scene
  int water_order = 0;

  // The node, for whoever reads its shader state (+0x18) or its technique (+0x1C) and the pass behind it; 0, "it has
  // none", for an old class's node. Only the generic surface's node (made at 0x82145088 [cod3mp 0x8215CE50]) has these
  // two fields. An old class's is mostly 0x18 or 0x1C bytes long, and nobody writes a technique at its +0x1C: what
  // stands there is what an earlier frame left in the list memory. Such a leftover is often a number, and as a float
  // from 2.0 up it looks like an address (0x40000000 and up): read as a technique, it crashed most multiplayer matches
  // on two Windows laptops (2026-12-22; dev/agents/nglvk-oop/MULTIPLAYER-CRASH.md).
  uint32_t NodeWithPass() const { return old_class == kNotOld ? node : 0; }
};

struct Census {
  int scenes = 0, offscreen_scenes = 0, quads = 0, strings = 0, glyphs = 0, other_nodes = 0;
  int untargeted_scenes = 0;  // [rexglue-native-render] 2026-11-11 rn48k: left out, the game draws none of them
  std::unordered_map<uint32_t, int> others;  // the other nodes by vtable
  std::vector<Text> texts;
  std::vector<Solid> solids;
  std::vector<Solid> trees;                       // SpeedTree nodes (kTreeNode) and their scenes
  std::vector<Solid> grass;                       // grass nodes (kGrassNode) and their scenes
  int far_solids = 0, far_trees = 0;              // of those, from the scenes' third (far) lists; far trees left out
  int decal_solids = 0;                           // [rexglue-native stlo 2026-11-16] of those, from the scenes' decal lists (+0x34C)
  int old_nodes = 0;                              // of the solids, old material classes' nodes (side90)
  int impact_nodes = 0;  // impactmark: cdDynamicDecal's nodes in the lists read (the switch on or off)
  // oldclasses batch 8: nodes the game draws after a cdWater node of their scene's opaque list whose own draws are
  // opaque natively (drawn in ngl_vk's opaque part, before the water: where one lies under the water it shows through)
  int after_water_opaque = 0;
  std::unordered_map<uint32_t, int> scene_order;  // the order scenes are drawn in (children first)
  uint32_t world_scene = 0;                       // side176: the first scene drawn with 3D (solids) in it
};

// [acct2-bro] 2026-11-12 rn58a: a list's nodes as TakeScene found them at its own list send (cod3_native_drawn_list)
struct Taken {
  std::vector<Quad> quads;
  Census census;
};

// side91: the first-person gun's objects (the front scene's), for OnPass and OnDraw to probe one of its draws: what
// the GPU is handed there, against what the native side draws it with (the gun comes out wider than the game's,
// though the object's own world-view-projection, +0x40, is what the native side computes).
std::mutex g_front_mutex;
std::unordered_set<uint32_t> g_front_objects;
// [rexglue-native-render] 2026-11-11 rn48d (from rexglue-native-mp): the native frame each front object was last
// drawn in (g_front_mutex; only objects in g_front_objects), so a full set can make room by dropping the ones gone
// for a while: cod3mp's class page draws its soldier as front objects made anew every frame, which filled the 64
// places before the spawn, and the gun and arms in play were never marked (MP-NOTES.md 2026-11-11 07:28-07:40, 2).
std::unordered_map<uint32_t, uint64_t> g_front_seen;
// [rexglue-native-render] 2026-11-11 rn48f: the last native frame SolidDraws handed a front scene's draw in (the gun, the arms)
std::atomic<uint64_t> g_front_drawn_frame{~uint64_t{0}};
constexpr uint64_t kFrontGoneFrames = 8;  // a front object not drawn for this many frames may be dropped when full
// side116: the light the game hands a front object's draw (the campaign's model light block, 0x829112A0, read at the
// draw OnPass marks): its main light's color and way, and the ambient its quadratic rows hold (the mean of xx, yy, zz).
// side109 found the gun's main light 0.42 0.38 0.30 with no way set and an ambient of 0.35, where the native side lit
// it by its light set's sun (0.63) and ambient (0.23): darker than the game's on every side the sun doesn't reach.
struct FrontLight {
  float color[3] = {};
  float way[3] = {};
  float ambient[3] = {};
};
std::unordered_map<uint32_t, FrontLight> g_front_lights;  // object -> its last draw's light (g_front_mutex)
// side184: the light the game hands every lit model's draws (the same block, read at each of its draws), kept by
// object for its native draw: the nine irradiance rows (red, green and blue against xx, yy, zz, xy, yz, zx, x, y and
// z of the world normal, in the order IrradianceCoeffs_0..8 take them) and the nearest point light (its place,
// 1 / its radius, its color; all 0 for none)
struct GameModelLight {
  float rows[9][3] = {};
  float point[7] = {};
  uint64_t frame = 0;  // g_frames when it was read
  // rn40j: where the model stood (its world matrix's translation, object +0x30) and its light set (0 for none)
  float at[3] = {};
  bool placed = false;
  uint32_t set = 0;
  // [rexglue-native] 2026-11-10 rn42w: the block's main light (+0x00 its color, the shaders' COD_SHADOW_PROJCOLOR;
  // +0x10 its way, toward the light: for the sun's shadow light the sun's place x 10^6), as the front scene's
  // FrontLight reads it; main is false when there is none (no way, or not numbers)
  float main_color[3] = {};
  float main_way[3] = {};
  bool main = false;
  uint32_t object = 0;  // rn43a: the object it was kept for (its drawn values are kept by it)
  uint32_t model = 0;  // [acct2-bro] 2026-11-28 tents1128 lk: its object's model (+0x80; 0 unknown): lightkey's key
};
// rn42w: objects kept; when full, those too old to be used are dropped (rn42u: all were dropped at once every few
// frames, as the objects are made anew at new addresses each frame)
constexpr size_t kMaxModelLights = 4096;
constexpr uint64_t kModelLightFrames = 4;    // how old a light may be for the native draw
std::mutex g_model_light_mutex;
std::unordered_map<uint32_t, GameModelLight> g_model_lights;  // object -> its last lit draw's light
// [rexglue-native] 2026-11-11 rn47w: the point lights seen in the game's light block at its draws
// (cod3_debug_ngl_side_moving_lights): place, 1 / radius, color as ngl_vk's point_light takes them, and the game
// frame each was last seen in (g_moving_light_mutex)
struct MovingLight {
  float light[8] = {};
  uint64_t seen = 0;
};
constexpr size_t kMaxMovingLights = 16;
constexpr uint64_t kMovingLightFrames = 1;  // how many game frames back a light may have been seen last
std::mutex g_moving_light_mutex;
std::vector<MovingLight> g_moving_lights;
// [rexglue-native-render] 2026-11-11 rn48u: the last frame's set lights (rn48q: the block is a frame behind)
// [rexglue-native] 2026-11-10 rn40j: the same lights kept by where their models stood (cod3_debug_ngl_side_light_by_place):
// a grid of kKeptLightCell game units, each cell the last kKeptLightsPerCell models' lights (g_model_light_mutex)
constexpr float kKeptLightCell = 64.0f;
constexpr float kKeptLightNear = 48.0f;  // how far from a model a light kept for another may be taken
constexpr int kKeptLightsPerCell = 4;
constexpr size_t kMaxKeptLightCells = 4096;  // cells kept (all dropped when full)
struct KeptLightCell {
  uint32_t objects[kKeptLightsPerCell] = {};
  GameModelLight lights[kKeptLightsPerCell];
};
std::unordered_map<uint64_t, KeptLightCell> g_kept_light_cells;
uint64_t KeptLightCellKey(int64_t x, int64_t y, int64_t z) {
  return (static_cast<uint64_t>(x) & 0x1FFFFF) << 42 | (static_cast<uint64_t>(y) & 0x1FFFFF) << 21 |
         (static_cast<uint64_t>(z) & 0x1FFFFF);
}
int64_t KeptLightCellOf(float v) { return static_cast<int64_t>(std::floor(v / kKeptLightCell)); }
// [acct2-bro] 2026-11-13 rn77a: how far v lies outside the cell's span on one axis (0 inside it)
float KeptLightAxisGap(float v, int64_t cell) {
  const float low = static_cast<float>(cell) * kKeptLightCell, high = low + kKeptLightCell;
  return v < low ? low - v : v > high ? v - high : 0.0f;
}
// [acct2-bro] 2026-11-29 fk2 (cod3_native_light_reach_updates): each taken list's count of the game's updates so far
// (server_step's UpdatesTotal at the list send, after the frame's updates), by its frame number (g_frames), in a ring
// of 256: one atomic word a frame, the frame's low 32 bits above the count's. Written on the game's main thread at the
// list send, read where the frame is drawn (the worker, or the main thread).
namespace updates {
constexpr uint64_t kRing = 256;
constexpr uint64_t kMostExtra = 5;  // at most 6 updates' reach (server_step's kMaxTicksPerFrame: 6 a frame)
std::atomic<uint64_t> g_ring[kRing];
void Taken(uint64_t frame) {
  const uint64_t total = cod3::server_step::UpdatesTotal();  // fk3: cod3mp's too (server_step_mp.cpp)
  g_ring[frame % kRing].store((frame & 0xFFFFFFFFull) << 32 | (total & 0xFFFFFFFFull), std::memory_order_release);
}
bool Total(uint64_t frame, uint32_t* total) {
  const uint64_t word = g_ring[frame % kRing].load(std::memory_order_acquire);
  if (word >> 32 != (frame & 0xFFFFFFFFull)) return false;
  *total = static_cast<uint32_t>(word);
  return true;
}
// How many times kKeptLightNear a light kept for list `kept` may lie from where its model is in list `frame`: 1 and
// one more for each game update between the two beyond one a frame (1 when off or not known)
float Reach(uint64_t kept, uint64_t frame) {
  if (kept >= frame || !REXCVAR_GET(cod3_native_light_reach_updates)) return 1.0f;
  uint32_t a = 0, b = 0;
  if (!Total(kept, &a) || !Total(frame, &b)) return 1.0f;
  const uint64_t moved = static_cast<uint32_t>(b - a), frames = frame - kept;
  return moved > frames ? 1.0f + static_cast<float>(std::min(moved - frames, kMostExtra)) : 1.0f;
}
// The widest of those for a light young enough to be taken (kModelLightFrames): how far to look
float Widest(uint64_t frame) {
  float widest = 1.0f;
  for (uint64_t back = 1; back <= kModelLightFrames && back <= frame; ++back)
    widest = std::max(widest, Reach(frame - back, frame));
  return widest;
}
}  // namespace updates

}  // namespace
}  // namespace cod3::ngl_side
