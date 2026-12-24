// One .c3camo file, checked. The setup tool writes these files from the player's own camos; the game reads only
// these. Layout (little-endian), documented for people in docs/formats/camos_and_arms.md:
//
//   header, 64 bytes:  "C3CAMO1\0", version, 64, row count, 0, crawl u, crawl v, scale, frames a second,
//                      data bytes, data checksum, frame count, mean red and green, mean blue, header checksum
//   table, 32 bytes a row:  kind, format, width, height, levels, offset, bytes, frame number
//   data:  each row's levels, largest first
//
// Version 1 holds RGBA8, BC1, BC2 and BC3 maps; version 2 adds BC7; version 3 adds flip books (several colour maps,
// one per frame), larger pictures and the colour map's mean. Fields a version does not have are zero.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "game/camo/pixel_format.h"

namespace cod3::camo {

// One map as the file stores it. Its levels are views into the file's bytes, so the bytes must outlive it.
struct StoredMap {
  MapKind kind = MapKind::Colour;
  PixelFormat format = PixelFormat::Rgba8;
  uint32_t width = 0, height = 0;
  uint32_t frame = 0;                              // which flip-book frame a colour map is (0 without a flip book)
  std::vector<std::span<const uint8_t>> levels;    // largest first
};

struct MeanColour {
  float red = 0.5f, green = 0.5f, blue = 0.5f;
  float Brightest() const { return red > green ? (red > blue ? red : blue) : (green > blue ? green : blue); }
};

class CamoFile {
 public:
  // Checks every rule of the format. False, with one short sentence in `why`, when the bytes are not a camo file
  // this game can use. `file` must stay alive for as long as maps() is used.
  bool Parse(std::span<const uint8_t> file, std::string* why);

  uint32_t version() const { return version_; }
  const std::vector<StoredMap>& maps() const { return maps_; }
  float crawl_u() const { return crawl_u_; }          // pattern widths a second
  float crawl_v() const { return crawl_v_; }
  float scale() const { return scale_; }              // pattern repeats per unit of the gun's texture coordinates
  uint32_t frame_count() const { return frame_count_; }   // 0: not a flip book
  float frames_per_second() const { return frames_per_second_; }
  // The colour map's mean, when the file carries it (version 3). Otherwise the game works it out from the pixels.
  const std::optional<MeanColour>& stored_mean() const { return stored_mean_; }

 private:
  bool ParseHeader(std::span<const uint8_t> file, std::string* why);
  bool ParseRows(std::span<const uint8_t> file, std::string* why);
  bool CheckFrames(std::string* why) const;

  uint32_t version_ = 0, row_count_ = 0, data_bytes_ = 0, data_checksum_ = 0, frame_count_ = 0;
  float crawl_u_ = 0, crawl_v_ = 0, scale_ = 1, frames_per_second_ = 0;
  std::optional<MeanColour> stored_mean_;
  std::vector<StoredMap> maps_;
};

}  // namespace cod3::camo
