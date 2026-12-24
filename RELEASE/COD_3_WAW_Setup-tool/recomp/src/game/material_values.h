// A material's own shader constants (a vehicle's normal scale and specular power, a bush's wind), for one draw.
//
// Every draw of a shader state shares one value block (state +0x1C). When the render job (0x82143F70, cod3mp's twin)
// comes to another material it copies that material's constants over the block (0x821560A0, cod3mp 0x8216DF98). So the
// block holds the constants of the material drawn last: read from anywhere but the job itself, at the right moment, it
// is some other object's. This reads them where the job takes them from, the material's own table, which doesn't change
// once made: the same values whenever they are read.
//
// The game's layout, the same in both programs:
//   material +0x24 the number of parameters, +0x28 the parameters (0x24 bytes each: +0x00 the name, 8 words compared;
//            +0x0C the state's parameter it was last matched with; +0x10 the type; +0x14 its value),
//            +0x30 the table (0 until the job first draws the material): the number of textures and of values; 0x20
//            bytes for each texture; 12 for each value (+0x08 its number of 16-byte rows); then, aligned, the rows
//   state    +0x10 the number of parameters, +0x14 the parameters (as above; +0x14 is where in the block)
// A row is stored whole, to its aligned place; of two values for one place the later one stays.
#pragma once

#include <cstdint>

namespace cod3 {

// View: U32(address), big-endian guest memory (cod3::modellight::GuestView)
template <typename View>
class MaterialValues {
 public:
  static constexpr uint32_t kMostRows = 96;

  MaterialValues(const View& view, uint32_t material, uint32_t state) {
    const uint32_t count = view.U32(material + 0x24), parameters = view.U32(material + 0x28);
    const uint32_t state_count = view.U32(state + 0x10), state_parameters = view.U32(state + 0x14);
    if (count > kMostParameters || state_count > kMostParameters || !parameters || !state_parameters) return;
    const uint32_t table = view.U32(material + 0x30);
    uint32_t info = 0, rows = 0;
    if (table) {
      info = table + 8 + 0x20 * view.U32(table);
      rows = (info + 12 * view.U32(table + 4) + 15) & ~15u;
    }
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t parameter = parameters + kStride * i, type = view.U32(parameter + 0x10);
      if (type == kTexture) continue;
      uint32_t from = view.U32(parameter + 0x14) & ~15u, size = type == kMatrix ? 4 : 1;  // what the table is made of
      if (table) {
        size = view.U32(info + 8);
        from = rows;
        rows += 16 * size;
        info += 12;
      }
      const uint32_t match = Match(view, parameter, type, state_parameters, state_count);
      if (!match) continue;
      const uint32_t to = view.U32(match + 0x14);
      for (uint32_t r = 0; r < size && rows_ < kMostRows; ++r) row_[rows_++] = {(to + 16 * r) & ~15u, from + 16 * r};
    }
  }

  // Where the material's own word for this word of the block is; 0 when the material has none
  uint32_t Source(uint32_t address) const {
    for (uint32_t r = rows_; r-- > 0;) {
      if (row_[r].to == (address & ~15u)) return row_[r].from + (address & 12u);
    }
    return 0;
  }

  template <typename Visit>  // visit(the block's row, the material's)
  void ForEachRow(Visit&& visit) const {
    for (uint32_t r = 0; r < rows_; ++r) {
      if (Source(row_[r].to) == row_[r].from) visit(row_[r].to, row_[r].from);
    }
  }

 private:
  static constexpr uint32_t kStride = 0x24, kTexture = 0x0B, kMatrix = 5, kMostParameters = 256, kNameWords = 8;
  struct Row {
    uint32_t to, from;
  };

  // The state's parameter of this name and type. The material keeps the one the job last matched; when that is of
  // another state (a material drawn with two, or the job at work on it right now) it is looked up, as the job does.
  static uint32_t Match(const View& view, uint32_t parameter, uint32_t type, uint32_t first, uint32_t count) {
    const uint32_t kept = view.U32(parameter + 0x0C), offset = kept - first;
    if (offset < kStride * count && offset % kStride == 0) return kept;
    const uint32_t name = view.U32(parameter);
    if (!name) return 0;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t other = first + kStride * i, other_name = view.U32(other);
      if (!other_name || view.U32(other + 0x10) != type) continue;
      uint32_t w = 0;
      while (w < kNameWords && view.U32(name + 4 * w) == view.U32(other_name + 4 * w)) ++w;
      if (w == kNameWords) return other;
    }
    return 0;
  }

  uint32_t rows_ = 0;
  Row row_[kMostRows];
};

}  // namespace cod3
