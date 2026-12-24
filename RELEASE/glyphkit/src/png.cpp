// glyphkit - gk_write_png: a picture to a PNG file, for previews and proof runs. [glyph-suite] 2026-12-01
// Our own minimal writer (stored deflate blocks, no library): bigger files than zlib's, but nothing to link.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "glyphkit/glyphkit.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // std::min below, not the windows.h macro
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

// [setup-layout] 2026-12-07 (review round 2) `path` is UTF-8. On Windows std::fopen reads it in the ANSI code
// page, so a folder name outside it (Cyrillic on a Western PC, say) failed; there it goes through _wfopen.
FILE* OpenUtf8(const char* path) {
#ifdef _WIN32
  const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
  if (n <= 0) return nullptr;
  std::vector<wchar_t> wide(size_t(n), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide.data(), n) != n) return nullptr;
  return _wfopen(wide.data(), L"wb");
#else
  return std::fopen(path, "wb");
#endif
}

uint32_t Crc(const uint8_t* p, size_t n, uint32_t c) {
  for (size_t i = 0; i < n; ++i) {
    c ^= p[i];
    for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return c;
}

void Be32(std::vector<uint8_t>* v, uint32_t x) {
  for (int s = 24; s >= 0; s -= 8) v->push_back(uint8_t(x >> s));
}

void Chunk(std::vector<uint8_t>* out, const char* type, const std::vector<uint8_t>& data) {
  Be32(out, uint32_t(data.size()));
  const size_t start = out->size();
  out->insert(out->end(), type, type + 4);
  out->insert(out->end(), data.begin(), data.end());
  Be32(out, Crc(out->data() + start, out->size() - start, 0xFFFFFFFFu) ^ 0xFFFFFFFFu);
}

}  // namespace

extern "C" int gk_write_png(const char* path, const uint8_t* rgba, int stride, int width, int height) {
  if (path == nullptr || rgba == nullptr || width <= 0 || height <= 0 || stride < width * 4) return 0;
  // Rows of filter byte 0 and straight (not premultiplied) RGBA, as PNG keeps it.
  std::vector<uint8_t> raw;
  raw.reserve(size_t(height) * (size_t(width) * 4 + 1));
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    const uint8_t* p = rgba + size_t(y) * size_t(stride);
    for (int x = 0; x < width; ++x, p += 4) {
      const int a = p[3];
      for (int c = 0; c < 3; ++c) raw.push_back(a == 0 ? 0 : uint8_t(std::min(255, (p[c] * 255 + a / 2) / a)));
      raw.push_back(uint8_t(a));
    }
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  uint32_t s1 = 1, s2 = 0;
  for (uint8_t c : raw) s1 = (s1 + c) % 65521u, s2 = (s2 + s1) % 65521u;
  for (size_t i = 0; i < raw.size(); i += 65535) {
    const size_t n = std::min<size_t>(65535, raw.size() - i);
    z.push_back(i + n >= raw.size() ? 1 : 0);
    z.push_back(uint8_t(n)), z.push_back(uint8_t(n >> 8));
    z.push_back(uint8_t(~n)), z.push_back(uint8_t(~n >> 8));
    z.insert(z.end(), raw.begin() + long(i), raw.begin() + long(i + n));
  }
  Be32(&z, (s2 << 16) | s1);
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<uint8_t> ihdr;
  Be32(&ihdr, uint32_t(width)), Be32(&ihdr, uint32_t(height));
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8 bits, RGBA
  Chunk(&png, "IHDR", ihdr);
  Chunk(&png, "IDAT", z);
  Chunk(&png, "IEND", {});
  FILE* f = OpenUtf8(path);
  if (f == nullptr) return 0;
  const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  return std::fclose(f) == 0 && ok ? 1 : 0;
}
