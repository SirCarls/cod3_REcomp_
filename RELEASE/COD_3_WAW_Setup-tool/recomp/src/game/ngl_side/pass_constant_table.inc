// ngl_side/pass_constant_table.inc: which value each constant register of a shader takes, for a pass the game has not
// drawn yet (class PassConstantTable).
// Not compiled on its own: ngl_side.cpp includes it after 05_material_pass_binding.inc, whose TechniqueBinding asks it.

namespace cod3::ngl_side {
namespace {

// [clock-effects-audit] 2026-12-22: a level file gives each shader of a pass a table of runs of registers, such as
// "registers 18 to 26 take the light block from +0xF0 on". When the game draws a pass for the first time, it makes a
// list with one line a register from it, which is what the GPU gets (0x82140080: when there is no list at pass +0xDC,
// 0x82155A90 makes it, with 0x821552E8 for each shader).
//
// Root cause this removes: the readers of a look read that list only, so a pass that was never drawn told them
// nothing. In split screen that is every material's own shader: the game draws its twin without shadows and never the
// shader itself (see look_source.inc). So the guns' metal and the hands stayed plain with 3 players although the
// right shader was asked ("its rows don't start at c18", proof/all/wine/split-wine-3p-60-whole).
//
// The class makes the same list from the table, as 0x821552E8 does. The table and the shader are there from the
// moment the level is loaded (AssetLoad_FX_2, 0x821445F8). Test: split/test/pass_constant_table_test.cpp compares it
// with that function, word for word, on made-up tables.
class PassConstantTable {
 public:
  static constexpr uint32_t kOfPixelShader = 0xB0;  // where a pass has its pixel shader's table

  PassConstantTable(uint8_t* base, uint32_t table) : base_(base) {
    if (!GrassReadable(table) || !GrassReadable(table + kRuns)) return;
    const uint32_t count = g::ReadU32(base, table + kRunCount), runs = g::ReadU32(base, table + kRuns);
    if (count > kMostRuns || (count && (!GrassReadable(runs) || !GrassReadable(runs + kRunBytes * count - 4)))) return;
    runs_ = runs;
    run_count_ = count;
    readable_ = true;
  }

  // Puts the source of every listed register into `into`; false when the table can't be read
  bool List(PassBinding* into) const {
    if (!readable_) return false;
    const Listed listed = ListedRegisters();
    for (uint32_t at = listed.first; at < listed.end; ++at) Put(into, at, {kNothing, 0});
    for (uint32_t k = run_count_; k-- > 0;) {  // the last run first: where two name a register, the game takes the first
      const Run run = RunAt(k);
      if (run.kind != kFloats) continue;
      const uint32_t end = std::min(run.first + run.registers, listed.end);
      for (uint32_t at = std::max(run.first, listed.first); at < end; ++at) {
        Put(into, at, {run.slot, run.offset + kVectorBytes * (at - run.first)});
      }
    }
    for (uint32_t at = listed.first; at < listed.end; ++at) {
      if (into->slot[at] == kLightBlock && into->offset[at] == kIrradianceRows) into->rows_at = at;
    }
    return true;
  }

 private:
  static constexpr uint32_t kRunCount = 0x08, kRuns = 0x0C;  // in the table
  static constexpr uint32_t kRunBytes = 0x18, kMostRuns = 128;
  static constexpr uint32_t kFloats = 0;         // a run's kind: float constants (2: booleans, 3: textures)
  static constexpr uint32_t kFirstListed = 16;   // a run that starts below doesn't widen the list
  static constexpr uint32_t kMostListed = 32;    // as many as TechniqueBinding reads of the game's list
  static constexpr uint32_t kVectorBytes = 16;
  static constexpr uint32_t kNothing = 6;        // the slot of a register no run names (0x821552E8's 0x18)
  static constexpr uint32_t kLightBlock = 4, kIrradianceRows = 0xF0;

  struct Run {
    uint32_t first, kind, slot, offset, registers;
  };
  struct Source {
    uint32_t slot, offset;
  };
  struct Listed {  // the registers the game's list holds: first to end - 1
    uint32_t first = 0, end = 0;
  };

  Run RunAt(uint32_t k) const {
    const uint32_t at = runs_ + kRunBytes * k;
    return {g::ReadU32(base_, at + 0x04), g::ReadU32(base_, at + 0x08), g::ReadU32(base_, at + 0x0C),
            g::ReadU32(base_, at + 0x10), g::ReadU32(base_, at + 0x14)};
  }

  // From the first register a run names to the last, both to whole fours, as the GPU takes them
  Listed ListedRegisters() const {
    Listed listed{~0u, 0};
    for (uint32_t k = 0; k < run_count_; ++k) {
      const Run run = RunAt(k);
      if (run.kind != kFloats || run.first < kFirstListed || run.first + run.registers > kMostRegisters) continue;
      listed.first = std::min(listed.first, run.first);
      listed.end = std::max(listed.end, run.first + run.registers);
    }
    if (!listed.end) return {};
    listed.first &= ~3u;
    listed.end = std::min({(listed.end + 3) & ~3u, listed.first + kMostListed, PassBinding::kMaxRegisters});
    return listed;
  }

  static void Put(PassBinding* into, uint32_t at, Source source) {
    into->slot[at] = source.slot;
    into->offset[at] = source.offset;
  }

  static constexpr uint32_t kMostRegisters = 256;  // a shader has this many
  uint8_t* base_;
  uint32_t runs_ = 0, run_count_ = 0;
  bool readable_ = false;
};

bool ListFromPassTable(uint8_t* base, uint32_t pass, PassBinding* into) {
  return PassConstantTable(base, pass + PassConstantTable::kOfPixelShader).List(into);
}

}  // namespace
}  // namespace cod3::ngl_side
