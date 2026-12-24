// x360_native/gpu/xenos_texture.cpp - Shared Xbox 360 Xenos texture fetch-constant decoder.

#include "stored_level.h"
#include "xenos_texture.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace iw::x360::gpu {

namespace {

struct FormatLayout {
  uint32_t block;       // texels across a block (1 or 4)
  uint32_t bytes;       // bytes per block
  uint32_t log2_bytes;  // log2(bytes)
};

bool LookupFormat(uint32_t format, FormatLayout* f) {
  switch (format) {
    case 2:   // k_8
    case 8:   // k_8_A
    case 9:   // k_8_B
      *f = {1, 1, 0};
      return true;
    case 10:  // k_8_8
    case 3:   // k_1_5_5_5
    case 4:   // k_5_6_5
    case 5:   // k_6_5_5
    case 15:  // k_4_4_4_4
      *f = {1, 2, 1};
      return true;
    case 6:   // k_8_8_8_8
    case 50:  // k_8_8_8_8_AS_16_16_16_16
    case 7:   // k_2_10_10_10
    case 54:  // k_2_10_10_10_AS_16_16_16_16
    case 16:  // k_10_11_11
    case 55:  // k_10_11_11_AS_16_16_16_16
    case 17:  // k_11_11_10
    case 56:  // k_11_11_10_AS_16_16_16_16
      *f = {1, 4, 2};
      return true;
    case 18:  // k_DXT1
    case 51:  // k_DXT1_AS_16_16_16_16
    case 58:  // k_DXT3A
    case 59:  // k_DXT5A
      *f = {4, 8, 3};
      return true;
    case 19:  // k_DXT2_3
    case 20:  // k_DXT4_5
    case 52:  // k_DXT2_3_AS_16_16_16_16
    case 53:  // k_DXT4_5_AS_16_16_16_16
    case 49:  // k_DXN
      *f = {4, 16, 4};
      return true;
    default:
      return false;
  }
}

void Color565(uint16_t c, uint8_t out[4]) {
  out[0] = static_cast<uint8_t>(((c >> 11) & 31) * 255 / 31);
  out[1] = static_cast<uint8_t>(((c >> 5) & 63) * 255 / 63);
  out[2] = static_cast<uint8_t>((c & 31) * 255 / 31);
  out[3] = 255;
}

void DecodeBc1Colors(const uint8_t* b, bool four_color, uint8_t texels[16][4]) {
  const uint16_t c0 = static_cast<uint16_t>(b[0] | (b[1] << 8));
  const uint16_t c1 = static_cast<uint16_t>(b[2] | (b[3] << 8));
  uint8_t colors[4][4];
  Color565(c0, colors[0]);
  Color565(c1, colors[1]);
  if (four_color || c0 > c1) {
    for (int k = 0; k < 4; ++k) {
      colors[2][k] = static_cast<uint8_t>((2 * colors[0][k] + colors[1][k]) / 3);
      colors[3][k] = static_cast<uint8_t>((colors[0][k] + 2 * colors[1][k]) / 3);
    }
  } else {
    for (int k = 0; k < 4; ++k) {
      colors[2][k] = static_cast<uint8_t>((colors[0][k] + colors[1][k]) / 2);
    }
    colors[3][0] = colors[3][1] = colors[3][2] = colors[3][3] = 0;
  }
  const uint32_t bits = static_cast<uint32_t>(b[4] | (b[5] << 8) | (b[6] << 16)) |
                        (static_cast<uint32_t>(b[7]) << 24);
  for (int t = 0; t < 16; ++t) {
    std::memcpy(texels[t], colors[(bits >> (2 * t)) & 3u], 4);
  }
}

void DecodeBc4Channel(const uint8_t* b, uint8_t texels[16][4], int channel) {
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
  for (int t = 0; t < 16; ++t) {
    texels[t][channel] = static_cast<uint8_t>(a[(bits >> (3 * t)) & 7u]);
  }
}

void DecodeCompressedBlock(const uint8_t* b, uint32_t format, uint8_t texels[16][4]) {
  if (format == 58 || format == 59 || format == 49) {
    for (int t = 0; t < 16; ++t) {
      texels[t][0] = texels[t][1] = texels[t][2] = 0;
      texels[t][3] = 255;
    }
    if (format == 58) {
      for (int t = 0; t < 16; ++t) {
        texels[t][0] = static_cast<uint8_t>(((b[t / 2] >> (4 * (t & 1))) & 15) * 17);
      }
    } else {
      DecodeBc4Channel(b, texels, 0);
      if (format == 49) DecodeBc4Channel(b + 8, texels, 1);
    }
    return;
  }
  if (format == 51) format = 18;
  if (format == 52) format = 19;
  if (format == 53) format = 20;
  if (format == 18) {
    DecodeBc1Colors(b, false, texels);
  } else if (format == 19) {
    DecodeBc1Colors(b + 8, true, texels);
    for (int t = 0; t < 16; ++t) {
      texels[t][3] = static_cast<uint8_t>(((b[t / 2] >> (4 * (t & 1))) & 15) * 17);
    }
  } else {
    DecodeBc1Colors(b + 8, true, texels);
    DecodeBc4Channel(b, texels, 3);
  }
}

uint32_t Log2Ceil(uint32_t v) {
  uint32_t l = 0;
  while (l < 31 && (1u << l) < v) ++l;
  return l;
}

struct PackedFields {
  uint8_t bits[4];
};

bool LookupPacked(uint32_t format, PackedFields* fields) {
  switch (format) {
    case 3:  *fields = {{5, 5, 5, 1}}; return true;
    case 4:  *fields = {{5, 6, 5, 0}}; return true;
    case 5:  *fields = {{6, 5, 5, 0}}; return true;
    case 15: *fields = {{4, 4, 4, 4}}; return true;
    case 7:
    case 54: *fields = {{10, 10, 10, 2}}; return true;
    case 16:
    case 55: *fields = {{10, 11, 11, 0}}; return true;
    case 17:
    case 56: *fields = {{11, 11, 10, 0}}; return true;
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
    const uint32_t mask = (1u << n) - 1u;
    const uint32_t value = (word >> shift) & mask;
    texel[k] = static_cast<uint8_t>((value * 255u + mask / 2u) / mask);
    shift += n;
  }
}

void DecodeSurface(const uint8_t* source, size_t bytes, const FormatLayout& f, uint32_t format,
                   uint32_t endian, uint32_t swizzle, bool tiled, uint32_t pitch_blocks,
                   uint32_t offset_x, uint32_t offset_y, uint32_t width, uint32_t height,
                   std::vector<uint8_t>& bgra) {
  const uint32_t blocks_x = (width + f.block - 1u) / f.block;
  const uint32_t blocks_y = (height + f.block - 1u) / f.block;
  bgra.assign(static_cast<size_t>(width) * height * 4u, 0u);
  uint8_t block[16];
  uint8_t texels[16][4];
  PackedFields packed{};
  const bool is_packed = LookupPacked(format, &packed);

  for (uint32_t by = 0; by < blocks_y; ++by) {
    const int32_t sy = static_cast<int32_t>(by + offset_y);
    const int32_t row = tiled ? XenosTexture::TiledRow(sy, static_cast<int32_t>(pitch_blocks), f.log2_bytes) : 0;
    for (uint32_t bx = 0; bx < blocks_x; ++bx) {
      const int32_t sx = static_cast<int32_t>(bx + offset_x);
      const uint32_t index = tiled
                                 ? static_cast<uint32_t>(XenosTexture::TiledOffset(sx, sy, f.log2_bytes, row)) >>
                                       f.log2_bytes
                                 : static_cast<uint32_t>(sy) * pitch_blocks + static_cast<uint32_t>(sx);
      if (static_cast<size_t>(index) * f.bytes + f.bytes > bytes) continue;

      if (f.bytes < 4u) {
        const size_t at = static_cast<size_t>(index) * f.bytes;
        const size_t flip = endian == 1u ? 1u : endian == 2u ? 3u : endian == 3u ? 2u : 0u;
        uint8_t v[2] = {0, 0};
        for (uint32_t k = 0; k < f.bytes; ++k) {
          const size_t from = (at + k) ^ flip;
          v[k] = from < bytes ? source[from] : uint8_t{0};
        }
        if (is_packed) {
          UnpackTexel(uint32_t{v[0]} | (uint32_t{v[1]} << 8), packed, texels[0]);
        } else {
          texels[0][0] = v[0];
          texels[0][1] = f.bytes > 1u ? v[1] : 0u;
          texels[0][2] = 0u;
          texels[0][3] = 255u;
        }
      } else if (f.block == 1u) {
        std::memcpy(block, source + static_cast<size_t>(index) * f.bytes, f.bytes);
        XenosTexture::SwapBlock(block, f.bytes, endian);
        if (is_packed) {
          UnpackTexel(uint32_t{block[0]} | (uint32_t{block[1]} << 8) |
                          (uint32_t{block[2]} << 16) | (uint32_t{block[3]} << 24),
                      packed, texels[0]);
        } else {
          std::memcpy(texels[0], block, 4);
        }
      } else {
        std::memcpy(block, source + static_cast<size_t>(index) * f.bytes, f.bytes);
        XenosTexture::SwapBlock(block, f.bytes, endian);
        DecodeCompressedBlock(block, format, texels);
      }

      for (uint32_t ty = 0; ty < f.block; ++ty) {
        for (uint32_t tx = 0; tx < f.block; ++tx) {
          const uint32_t x = bx * f.block + tx;
          const uint32_t y = by * f.block + ty;
          if (x >= width || y >= height) continue;
          const uint8_t* t = texels[ty * f.block + tx];
          uint8_t c[4];
          for (int k = 0; k < 4; ++k) {
            const uint32_t s = (swizzle >> (3 * k)) & 7u;
            c[k] = s < 4u ? t[s] : s == 5u ? 255u : 0u;
          }
          uint8_t* out = &bgra[(static_cast<size_t>(y) * width + x) * 4u];
          out[0] = c[2];
          out[1] = c[1];
          out[2] = c[0];
          out[3] = c[3];
        }
      }
    }
  }
}

}  // namespace

TextureFetchInfo XenosTexture::ParseFetch(const std::array<uint32_t, 6>& fetch) {
  TextureFetchInfo info;
  info.valid = (fetch[0] & 3u) == 2u;
  if (!info.valid) return info;
  info.tiled = (fetch[0] >> 31) != 0u;
  info.pitch_texels = ((fetch[0] >> 22) & 0x1FFu) * 32u;
  info.format = fetch[1] & 0x3Fu;
  info.endian = (fetch[1] >> 6) & 3u;
  info.physical_address = fetch[1] & 0x1FFFF000u;
  info.width = (fetch[2] & 0x1FFFu) + 1u;
  info.height = ((fetch[2] >> 13) & 0x1FFFu) + 1u;
  info.swizzle = (fetch[3] >> 1) & 0xFFFu;
  info.max_mip_level = (fetch[4] >> 6) & 0xFu;
  info.packed_mips = ((fetch[5] >> 11) & 1u) != 0u;
  info.mip_address = fetch[5] & 0x1FFFF000u;
  return info;
}

int32_t XenosTexture::TiledRow(int32_t y, int32_t pitch_blocks, uint32_t log2_block_bytes) {
  const int32_t macro = ((y >> 5) * (pitch_blocks >> 5)) << (log2_block_bytes + 7);
  const int32_t micro = ((y & 6) << 2) << log2_block_bytes;
  return macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 8) << (3 + log2_block_bytes)) +
         ((y & 1) << 4);
}

int32_t XenosTexture::TiledOffset(int32_t x, int32_t y, uint32_t log2_block_bytes, int32_t row) {
  const int32_t macro = (x >> 5) << (log2_block_bytes + 7);
  const int32_t micro = (x & 7) << log2_block_bytes;
  const int32_t offset = row + (macro + ((micro & ~0xF) << 1) + (micro & 0xF));
  return ((offset & ~0x1FF) << 3) + ((offset & 0x1C0) << 2) + (offset & 0x3F) + ((y & 16) << 7) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6);
}

int32_t XenosTexture::TiledOffset3D(int32_t x, int32_t y, int32_t z, uint32_t pitch, uint32_t height,
                                    uint32_t log2_block_bytes) {
  pitch = (pitch + 31u) & ~31u;
  height = (height + 31u) & ~31u;
  const int32_t macro_outer =
      ((y >> 4) + (z >> 2) * static_cast<int32_t>(height >> 4)) * static_cast<int32_t>(pitch >> 5);
  const int32_t macro = ((((x >> 5) + macro_outer) << (log2_block_bytes + 6)) & 0xFFFFFFF) << 1;
  const int32_t micro = (((x & 7) + ((y & 6) << 2)) << (log2_block_bytes + 6)) >> 6;
  const int32_t offset_outer = ((y >> 3) + (z >> 2)) & 1;
  const int32_t offset1 = offset_outer + ((((x >> 3) + (offset_outer << 1)) & 3) << 1);
  const int32_t offset2 =
      ((macro + (micro & ~15)) << 1) + (micro & 15) + ((z & 3) << (log2_block_bytes + 6)) + ((y & 1) << 4);
  int32_t address = (offset1 & 1) << 3;
  address += (offset2 >> 6) & 7;
  address <<= 3;
  address += offset1 & ~1;
  address <<= 2;
  address += offset2 & ~511;
  address <<= 3;
  address += offset2 & 63;
  return address;
}

void XenosTexture::SwapBlock(uint8_t* block, uint32_t bytes, uint32_t endian) {
  for (uint32_t i = 0; i + 3u < bytes; i += 4u) {
    uint8_t* w = block + i;
    switch (endian) {
      case 1:
        std::swap(w[0], w[1]);
        std::swap(w[2], w[3]);
        break;
      case 2:
        std::swap(w[0], w[3]);
        std::swap(w[1], w[2]);
        break;
      case 3:
        std::swap(w[0], w[2]);
        std::swap(w[1], w[3]);
        break;
      default:
        break;
    }
  }
}

bool XenosTexture::DecodeTopLevel(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                                  std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height,
                                  std::string& why) {
  const TextureFetchInfo info = ParseFetch(fetch);
  if (!info.valid) {
    why = "not a texture fetch constant";
    return false;
  }
  width = info.width;
  height = info.height;
  FormatLayout f{};
  if (!LookupFormat(info.format, &f)) {
    why = "format " + std::to_string(info.format);
    return false;
  }
  const uint32_t blocks_x = (width + f.block - 1u) / f.block;
  const uint32_t blocks_y = (height + f.block - 1u) / f.block;
  uint32_t offset_x = 0, offset_y = 0;
  if (info.packed_mips && std::min(Log2Ceil(width), Log2Ceil(height)) <= 4u) {
    if (Log2Ceil(width) > Log2Ceil(height)) {
      offset_y = 16u / f.block;
    } else {
      offset_x = 16u / f.block;
    }
  }
  uint32_t pitch_blocks = std::max(info.pitch_texels / f.block, blocks_x + offset_x);
  if (info.tiled) pitch_blocks = (pitch_blocks + 31u) & ~31u;
  const uint32_t rows = info.tiled ? ((blocks_y + offset_y + 31u) & ~31u) : (blocks_y + offset_y);
  const size_t bytes = StoredLevel(pitch_blocks, rows, f.bytes, info.tiled).Bytes();
  if (bytes > kMaxTextureBytes || info.physical_address == 0u || phys.Room(info.physical_address) == 0u) {
    why = "size or address out of range";
    return false;
  }
  DecodeSurface(phys.At(info.physical_address), std::min(bytes, phys.Room(info.physical_address)),
                f, info.format, info.endian, info.swizzle, info.tiled, pitch_blocks,
                offset_x, offset_y, width, height, bgra);
  return true;
}

uint32_t XenosTexture::CubeFaceBytes(const std::array<uint32_t, 6>& fetch) {
  FormatLayout f{};
  if (!LookupFormat(fetch[1] & 0x3Fu, &f)) return 0u;
  const bool tiled = (fetch[0] >> 31) != 0u;
  const uint32_t width = (fetch[2] & 0x1FFFu) + 1u;
  const uint32_t height = ((fetch[2] >> 13) & 0x1FFFu) + 1u;
  const uint32_t blocks_x = (width + f.block - 1u) / f.block;
  const uint32_t blocks_y = (height + f.block - 1u) / f.block;
  uint32_t pitch_blocks = std::max(((fetch[0] >> 22) & 0x1FFu) * 32u / f.block, blocks_x);
  uint32_t rows = blocks_y;
  if (tiled) {
    pitch_blocks = (pitch_blocks + 31u) & ~31u;
    rows = (rows + 31u) & ~31u;
  }
  // Faces are rounded up to 4 KB even when the texture isn't tiled.
  return static_cast<uint32_t>(StoredLevel(pitch_blocks, rows, f.bytes, true).Bytes());
}

void XenosTexture::DecodeMipLevels(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                                   std::vector<std::vector<uint8_t>>& levels) {
  levels.clear();
  const TextureFetchInfo info = ParseFetch(fetch);
  FormatLayout f{};
  if (!info.valid || !info.tiled || info.max_mip_level == 0u || info.physical_address == 0u ||
      !LookupFormat(info.format, &f) ||
      (info.width & (info.width - 1u)) != 0u || (info.height & (info.height - 1u)) != 0u) {
    return;
  }
  const uint32_t log2_w = Log2Ceil(info.width);
  const uint32_t log2_h = Log2Ceil(info.height);
  const uint32_t shorter = std::min(log2_w, log2_h);
  const uint32_t first_packed = shorter > 4u ? shorter - 4u : 0u;
  auto round32 = [](uint32_t v) { return (v + 31u) & ~31u; };

  size_t next = 0, shared_at = 0, top_bytes = 0;
  uint32_t shared_pitch = 0, shared_rows = 0;
  bool shared = false;
  for (uint32_t level = 0; level <= info.max_mip_level; ++level) {
    const uint32_t w = std::max(1u, info.width >> level);
    const uint32_t h = std::max(1u, info.height >> level);
    const uint32_t blocks_x = (w + f.block - 1u) / f.block;
    const uint32_t blocks_y = (h + f.block - 1u) / f.block;
    size_t at = 0;
    uint32_t pitch = 0, rows = 0, x = 0, y = 0;
    if (info.packed_mips && level >= first_packed) {
      if (!shared) {
        shared = true;
        shared_at = next;
        shared_pitch = round32(blocks_x);
        shared_rows = round32(blocks_y);
        next += StoredLevel(shared_pitch, shared_rows, f.bytes, true).Bytes();
      }
      const uint32_t step = level - first_packed;
      const bool wider = log2_w > log2_h;
      if (step < 3u) {
        (wider ? y : x) = 16u >> step;
      } else {
        (wider ? x : y) = (1u << ((wider ? log2_w : log2_h) - first_packed)) >> (step - 2u);
      }
      at = shared_at;
      pitch = shared_pitch;
      rows = shared_rows;
    } else {
      at = next;
      pitch = round32(blocks_x);
      rows = round32(blocks_y);
      next += StoredLevel(pitch, rows, f.bytes, true).Bytes();
      if (level == 0u) top_bytes = next;
    }
    if (level == 0u) continue;
    const size_t bytes = StoredLevel(pitch, rows, f.bytes, true).Bytes();
    const bool with_top = shared && first_packed == 0u;
    const uint32_t start = with_top ? info.physical_address
                                    : (info.mip_address ? info.mip_address
                                                        : info.physical_address + static_cast<uint32_t>(top_bytes));
    const size_t from = with_top ? at : (at - top_bytes);
    const size_t phys_pos = static_cast<size_t>(start) + from;
    if (from + bytes > kMaxTextureBytes || phys.Room(phys_pos) == 0u) {
      levels.clear();
      return;
    }
    levels.emplace_back();
    DecodeSurface(phys.At(phys_pos), std::min(bytes, phys.Room(phys_pos)), f, info.format,
                  info.endian, info.swizzle, true, pitch, x / f.block, y / f.block, w, h,
                  levels.back());
  }
}

bool XenosTexture::ReadBytePlane(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                                 std::vector<uint8_t>& bytes, uint32_t& width, uint32_t& height,
                                 uint32_t& stride) {
  const TextureFetchInfo info = ParseFetch(fetch);
  if (!info.valid || info.format != 2u) return false;
  width = info.width;
  height = info.height;
  stride = (width + 7u) & ~7u;
  if (info.physical_address == 0u || std::min(width, height) <= 16u) return false;
  const uint32_t pitch = (std::max(info.pitch_texels, width) + 31u) & ~31u;
  if (!info.tiled && pitch != info.pitch_texels) return false;
  const size_t room = phys.Room(info.physical_address);
  if (room == 0u) return false;
  const uint8_t* source = phys.At(info.physical_address);
  bytes.assign(static_cast<size_t>(stride) * height, 0u);
  for (uint32_t y = 0; y < height; ++y) {
    const int32_t row = TiledRow(static_cast<int32_t>(y), static_cast<int32_t>(pitch), 0u);
    uint8_t* out = bytes.data() + static_cast<size_t>(y) * stride;
    for (uint32_t x = 0; x < stride; x += 8u) {
      const size_t at = info.tiled
                            ? static_cast<uint32_t>(TiledOffset(static_cast<int32_t>(x), static_cast<int32_t>(y), 0u, row))
                            : static_cast<size_t>(y) * pitch + x;
      if (at + 8u > room) continue;
      uint64_t v = 0;
      std::memcpy(&v, source + at, 8u);
      if (info.endian == 1u || info.endian == 2u) {
        v = ((v & 0x00FF00FF00FF00FFull) << 8) | ((v >> 8) & 0x00FF00FF00FF00FFull);
      }
      if (info.endian == 2u || info.endian == 3u) {
        v = ((v & 0x0000FFFF0000FFFFull) << 16) | ((v >> 16) & 0x0000FFFF0000FFFFull);
      }
      std::memcpy(out + x, &v, 8u);
    }
  }
  return true;
}

}  // namespace iw::x360::gpu
