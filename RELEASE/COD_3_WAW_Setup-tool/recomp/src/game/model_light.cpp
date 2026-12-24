// cod3 - [rexglue-native thread2] 2026-12-01 fix A phase 0: the game's per-object model light as a pure function
// (model_light.h; design thread2 flicker1130/FIX-A.md). DRAFT, UNTESTED.
//
// Read from the generated code of 0x82142360, 0x82150F18 and 0x82150210 (cod3-lightid/src/fn_*.txt), not from a
// decompile; each step below names the instructions it follows. Three places where the generated code says
// something other than FIX-A.md section 2, followed here as the code says (FIX-A.md is a summary, the code is the
// reference; the parity check will show who is right):
//   1. The promoted kind 1 clamp: `fcmpu s,F3; bge` then `fcmpu s,F6; ble`, so a NaN s stays NaN (not F3).
//   2. The point lights' keys: `fcmpu key,best; bge` (no take on "not less"), so a NaN key is dropped, not taken.
//   3. The ambient table: quadword k gets table entry {0, 2, 1, 5, 4, 3, 6, 8, 7}[k], not entry k.
//
// Why it is bit-exact (FIX-A.md section 2, "exact steps"):
//   - vectors live in the generated code's host layout (lane 3 is the guest's element 0) and every vector operation
//     is the same call as in the generated code, so NaN results and the console's way of adding a dot product
//     (rex::ppc::XenonDotProduct) come out the same;
//   - vector operations run with flush-to-zero and denormals-are-zero on, scalar ones with both off, switched where
//     the generated code switches (ctx.fpscr.enableFlushMode / disableFlushMode);
//   - scalar operations are double-then-float, as the generated code writes fadds/fmuls/fdivs;
//   - a float the game moves through a floating-point register (lfs then stfs) is quieted the way x86's
//     float-to-double conversion quiets a signaling NaN, explicitly, so the compiler can't fold the copy away;
//   - vector loads clear the address's low 4 bits (lvx), scalar loads don't;
//   - compares are written as the branch the generated code takes, so NaN goes where fcmpu sends it.
// Build with -ffp-contract=off (and clang's -ffp-model=strict, GCC's -frounding-math) so nothing is fused and no
// float operation moves across a change of the host's float mode (recomp/CMakeLists.txt does it for this file).

#include "game/model_light.h"

#include <atomic>
#include <cstring>

#include <simde/x86/sse4.1.h>

#include "game/console_math.h"

#if !(defined(__x86_64__) || defined(_M_X64))
#error "model_light.cpp matches the generated code's x86 float mode (MXCSR); an ARM64 host needs its FPCR twin"
#endif

namespace cod3::modellight {
namespace {

using Vec = simde__m128;

// MXCSR's flush-to-zero and denormals-are-zero bits, the SDK's FPSCRPlatform::FlushMask on x86.
constexpr uint32_t kFlushBits = 0x8000u | 0x0040u;

// The host's float mode for the duration of one Compute: vector steps with flushing, scalar steps without, as the
// generated code runs them; the caller's mode (including its rounding) comes back at the end.
class FloatMode {
 public:
  FloatMode() : saved_(simde_mm_getcsr()), current_(saved_) {}
  ~FloatMode() { Set(saved_); }
  FloatMode(const FloatMode&) = delete;
  FloatMode& operator=(const FloatMode&) = delete;

  void Vector() {
    if ((current_ & kFlushBits) != kFlushBits) Set(current_ | kFlushBits);
  }
  void Scalar() {
    if (current_ & kFlushBits) Set(current_ & ~kFlushBits);
  }

 private:
  void Set(uint32_t csr) {
    // The fences keep the compiler from moving loads and stores of float values across the mode change; the
    // strict float flags on this file keep the arithmetic itself in place.
    std::atomic_signal_fence(std::memory_order_seq_cst);
    simde_mm_setcsr(csr);
    current_ = csr;
    std::atomic_signal_fence(std::memory_order_seq_cst);
  }
  uint32_t saved_;
  uint32_t current_;
};

// ---------------------------------------------------------------------------------------------------------------
// Bits and lanes
// ---------------------------------------------------------------------------------------------------------------

float FromBits(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
uint32_t ToBits(float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  return bits;
}

// lfs then stfs: x86's float-to-double conversion sets a signaling NaN's quiet bit; every other value is unchanged.
uint32_t QuietBits(uint32_t bits) {
  const bool nan = (bits & 0x7F800000u) == 0x7F800000u && (bits & 0x007FFFFFu) != 0;
  return nan ? (bits | 0x00400000u) : bits;
}
float Quiet(float f) { return FromBits(QuietBits(ToBits(f))); }

// A guest quadword as lvx128 loads it: the 16 bytes reversed, so the guest's element 0 is host lane 3.
// [rexglue-native thread2] 2026-12-15 solids: the 16 bytes back to front in one shuffle (was a loop over the bytes)
simde__m128i Reversed(simde__m128i v) {
  return simde_mm_shuffle_epi8(v, simde_mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15));
}
Vec FromGuest(const uint8_t* guest16) {
  return simde_mm_castsi128_ps(Reversed(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(guest16))));
}
void ToGuest(Vec v, uint8_t* guest16) {
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(guest16), Reversed(simde_mm_castps_si128(v)));
}
// [thread2 widescreen] 2026-12-07: through GuestView::At, so a host object's rows (host_nodes.h) are read too
Vec LoadVec(const GuestView& g, uint32_t address) { return FromGuest(g.At(address & ~0xFu)); }
Vec QuadVec(const GuestQuad& q) { return FromGuest(q.bytes); }
float LoadF32(const GuestView& g, uint32_t address) { return FromBits(g.U32(address)); }

// A guest element (0 = x) of a vector, as stvx then lfs reads it back.
float Element(Vec v, int element) {
  alignas(16) float host[4];
  simde_mm_store_ps(host, v);
  return host[3 - element];
}
// A vector from guest elements x, y, z, w (as the game builds one with stfs on its stack, then lvx).
Vec Elements(float x, float y, float z, float w) {
  alignas(16) uint32_t host[4] = {ToBits(w), ToBits(z), ToBits(y), ToBits(x)};
  return simde_mm_load_ps(reinterpret_cast<const float*>(host));
}

// vspltw: the generated code's simde_mm_shuffle_epi32 immediates for guest elements 0, 1 and 2.
Vec SplatX(Vec v) { return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0xFF)); }
Vec SplatY(Vec v) { return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0xAA)); }
Vec SplatZ(Vec v) { return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0x55)); }
// stfs, lvsl, lvx, vperm, vspltw: one float in every lane, its bits unchanged.
Vec Splat(float f) { return simde_mm_set1_ps(f); }

// vperm by its definition: output byte i is byte (control[i] & 0x1F) of the 32 bytes a then b, in guest order.
Vec Permute(Vec a, Vec b, const GuestQuad& control) {
  const simde__m128i pick = simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(control.bytes));
  const simde__m128i in_b = simde_mm_set1_epi8(0x10);
  const simde__m128i index = simde_mm_and_si128(pick, simde_mm_set1_epi8(0x0F));
  const simde__m128i from_a = simde_mm_shuffle_epi8(Reversed(simde_mm_castps_si128(a)), index);
  const simde__m128i from_b = simde_mm_shuffle_epi8(Reversed(simde_mm_castps_si128(b)), index);
  const simde__m128i use_b = simde_mm_cmpeq_epi8(simde_mm_and_si128(pick, in_b), in_b);
  return simde_mm_castsi128_ps(Reversed(simde_mm_blendv_epi8(from_a, from_b, use_b)));
}

// The vector operations, exactly as the generated code calls them (vector mode only).
Vec Mul(Vec a, Vec b) { return rex::ppc::VmxFloat::Multiply(a, b); }
Vec Add(Vec a, Vec b) { return rex::ppc::VmxFloat::Add(a, b); }
Vec Sub(Vec a, Vec b) { return rex::ppc::VmxFloat::Subtract(a, b); }
Vec Dot3(Vec a, Vec b) { return rex::ppc::XenonDotProduct::Dot3(a, b); }  // vmsum3fp128

// The scalar operations: fadds, fsubs, fmuls, fdivs (scalar mode only). The operands are floats held in doubles.
double RoundToFloat(double d) { return double(float(d)); }
double AddS(double a, double b) { return RoundToFloat(a + b); }
double SubS(double a, double b) { return RoundToFloat(a - b); }
double MulS(double a, double b) { return RoundToFloat(a * b); }
double DivS(double a, double b) { return RoundToFloat(a / b); }

// sld then and: a 64-bit mask's bit, with sld's "shift of 64 or more gives 0".
bool MaskBit(uint64_t mask, uint32_t bit) {
  if (bit & 0x40) return false;
  return (mask >> (bit & 0x3F)) & 1;
}

// The 4-byte slot of entry `index` past a parameter block's two mask words (rlwinm r, index+2, 2, 0, 29).
uint32_t ParameterSlot(uint32_t parameters, uint32_t index) { return parameters + ((index + 2) << 2); }

// P set to 0 for this object: its mask bit set and the top byte of its word 0 (soldiers, GAME-LIGHT-STATE round 2).
bool ParameterIsZero(const GuestView& g, uint32_t object, uint32_t index) {
  const uint32_t parameters = g.U32(object + 0x84);
  if (!MaskBit(g.U64(parameters), index)) return false;
  return g.U8(ParameterSlot(parameters, index)) == 0;
}

// ---------------------------------------------------------------------------------------------------------------
// The block image
// ---------------------------------------------------------------------------------------------------------------

void MarkWritten(Block* b, uint32_t offset, uint32_t bytes) {
  if (bytes == 16 && (offset & 7) == 0) {  // [thread2] 2026-12-15 solids: a whole quadword, the usual case
    b->written[offset >> 3] = b->written[(offset >> 3) + 1] = 0xFF;
    return;
  }
  for (uint32_t i = offset; i < offset + bytes; ++i) b->written[i >> 3] |= uint8_t(1u << (i & 7));
}
void StoreVec(Block* b, uint32_t offset, Vec v) {
  ToGuest(v, b->image + offset);
  MarkWritten(b, offset, 16);
}
void StoreF32(Block* b, uint32_t offset, float f) {
  const uint32_t bits = ToBits(f);
  b->image[offset + 0] = uint8_t(bits >> 24);
  b->image[offset + 1] = uint8_t(bits >> 16);
  b->image[offset + 2] = uint8_t(bits >> 8);
  b->image[offset + 3] = uint8_t(bits);
  MarkWritten(b, offset, 4);
}
float ImageF32(const Block* b, uint32_t offset) {
  const uint8_t* p = b->image + offset;
  return FromBits((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]));
}
// lvx then stvx inside the block (rows 1 to 2): a plain copy of 16 bytes.
void CopyQuad(Block* b, uint32_t from, uint32_t to) {
  std::memcpy(b->image + to, b->image + from, 16);
  MarkWritten(b, to, 16);
}

// Block offsets: rows 0-4 are 48 bytes each (+0x00 color, +0x10 place, +0x20 a scalar).
constexpr uint32_t kRowStride = 0x30;
constexpr uint32_t kMainColor = 0x00;
constexpr uint32_t kMainPlace = 0x10;
constexpr uint32_t kPoint1Color = 0x30;
constexpr uint32_t kPoint1Place = 0x40;
constexpr uint32_t kPoint1Reach = 0x50;  // 1/range
constexpr uint32_t kPoint2Color = 0x60;
constexpr uint32_t kPoint2Place = 0x70;
constexpr uint32_t kPoint2Reach = 0x80;

// Light set and node layout (FIX-A.md section 1, step 5).
constexpr uint32_t kSetAmbient = 0x60;
constexpr uint32_t kNodeKind = 0x28;
constexpr uint32_t kNodeData = 0x2C;
constexpr uint32_t kModelGroupByte = 0x04;
constexpr uint32_t kModelCenter = 0x20;
constexpr uint32_t kModelReach = 0x2C;
constexpr uint32_t kSceneLightPlace = 0x120;

// The ambient table entry each nine-quadword row gets (0x82142360 at 0x82142C20: the loads from the table pointer
// +0x00, +0x20, +0x10, +0x50, +0x40, +0x30, +0x60, +0x80, +0x70 feed the stores to rows 0..8 in that order).
constexpr uint32_t kAmbientTableEntry[kQuadwordCount] = {0, 2, 1, 5, 4, 3, 6, 8, 7};

void SetError(Block* b, Error e) { b->errors |= 1u << e; }

}  // namespace

bool LoadConstants(const GuestView& view, const Addresses& a, Constants* out) {
  if (!view.base || !out) return false;
  *out = {};
  std::memcpy(out->clear_vector.bytes, view.base + (a.clear_vector & ~0xFu), 16);
  std::memcpy(out->w_source.bytes, view.base + (a.w_source & ~0xFu), 16);
  std::memcpy(out->place_permute.bytes, view.base + (a.place_permute & ~0xFu), 16);
  out->row_scalar = view.U32(a.row_scalar);
  out->far_key = view.U32(a.far_key);
  out->one = view.U32(a.one);
  out->zero = view.U32(a.zero);
  out->scale = view.U32(a.scale);
  out->quad_scale = view.U32(a.quad_scale);
  out->quad_bias = view.U32(a.quad_bias);

  bool shape = true;
  out->permute_reads_first_w = 0;
  for (int i = 0; i < 16; ++i) {
    const uint8_t pick = out->place_permute.bytes[i] & 0x1F;
    if (i < 12 ? pick != i : pick < 16) shape = false;
    if (pick >= 12 && pick < 16) out->permute_reads_first_w |= uint16_t(1u << i);
  }
  out->permute_shape_ok = shape;
  return true;
}

void LoadGlobals(const GuestView& view, const Addresses& a, Globals* out) {
  *out = {};
  out->set_bit_index = view.U32(a.set_bit_index);
  out->shadow_view_parameter = view.U32(a.shadow_view_parameter);
  out->mode_word = view.U32(a.mode_word);
  out->scene_light_flag = view.U32(a.scene_light_flag);
  out->ambient_table_flag = view.U32(a.ambient_table_flag);
  out->ambient_table = view.U32(a.ambient_table);
  out->color_scale = view.U32(a.color_scale);
  out->ambient_tint = view.U32(a.ambient_tint);
  out->table_scale = view.U32(a.table_scale);
  out->scene_light_range = view.U32(a.scene_light_range);
  std::memcpy(out->scene_light_color.bytes, view.base + (a.scene_light_color & ~0xFu), 16);
}

bool Compute(const GuestView& g, const Inputs& in, const ViewLights& lights, const Constants& k,
             const Globals& globals, Block* out) {
  std::memset(out, 0, sizeof *out);
  out->mode_word = globals.mode_word;  // 0x82142360's copy to 0x82912540
  if (!k.permute_shape_ok) SetError(out, kErrorPermuteShape);

  FloatMode mode;
  const uint32_t object = in.object;

  // ---- 0x82150F18: pick the set, then filter its group into the active list ------------------------------------
  // The set: the object's own when its mask bit is set, else the scene's default.
  const uint32_t parameters = g.U32(object + 0x84);
  const uint32_t set = MaskBit(g.U64(parameters), globals.set_bit_index)
                           ? g.U32(ParameterSlot(parameters, globals.set_bit_index))
                           : lights.default_set;
  out->set = set;
  if (set == 0) {
    SetError(out, kErrorNoSet);
    return false;
  }

  // The group: 0x82142360 ORs 0x07000000 into model+4 before the filter reads its top byte, so the port applies the
  // OR itself (the value is the same before or after the game's own store).
  const uint32_t model = g.U32(object + 0x80);
  const uint32_t group = uint32_t(g.U8(model + kModelGroupByte) | 0x07) - 1;
  out->group = group;
  if (group != 6) SetError(out, kErrorUnusualGroup);
  const uint32_t link = (group << 2) & 0xFFFFFFFCu;  // rlwinm r6, r11, 2, 0, 29

  // The object matrix rows (lvx128 of r3, r3+16, r3+32, r3+48).
  const Vec row0 = LoadVec(g, object + 0x00);
  const Vec row1 = LoadVec(g, object + 0x10);
  const Vec row2 = LoadVec(g, object + 0x20);
  const Vec row3 = LoadVec(g, object + 0x30);

  // The filter center: the model's center through the matrix, x then y then z, each a vmaddfp.
  mode.Vector();
  const Vec model_center = LoadVec(g, model + kModelCenter);
  Vec filter_center = ConsoleVector::MultiplyAdd(SplatX(model_center), row0, row3);
  filter_center = ConsoleVector::MultiplyAdd(SplatY(model_center), row1, filter_center);
  filter_center = ConsoleVector::MultiplyAdd(SplatZ(model_center), row2, filter_center);

  // The group walk. The game pushes each kept node to the front of the set's active chain, so its active order is
  // the walk order reversed; the port keeps them in walk order and reads the array backward.
  uint32_t kept_nodes[kMaxKeptNodes];
  uint32_t kept_kinds[kMaxKeptNodes];
  uint32_t kept = 0;
  uint32_t steps = 0;
  for (uint32_t node = g.U32(set + link); node != set; node = g.U32(node + link)) {
    if (++steps > kMaxWalkSteps) {
      SetError(out, kErrorWalkTooLong);
      return false;
    }
    const uint32_t kind = g.U32(node + kNodeKind);
    bool keep = false;
    switch (kind) {
      case 0: {
        // A point light: kept unless its center is out of reach of the model's center plus the model's reach.
        const uint32_t data = g.U32(node + kNodeData);
        if (data == 0) break;
        mode.Vector();
        const Vec offset = Sub(LoadVec(g, data), filter_center);  // vsubfp v0, v0, v13
        mode.Scalar();
        const double reach = AddS(double(LoadF32(g, data + 0x24)), double(LoadF32(g, model + kModelReach)));
        mode.Vector();
        const Vec squared = Dot3(offset, offset);
        mode.Scalar();
        const double reach_squared = MulS(reach, reach);
        const double distance_squared = double(Element(squared, 0));
        keep = !(distance_squared > reach_squared);  // fcmpu; bgt skips (a NaN keeps the node)
        break;
      }
      case 1:
      case 3:
      case 4:
      case 5:
      case 8:
        keep = true;
        break;
      default:  // 2, 6, 7 and anything above 8
        break;
    }
    if (!keep) continue;
    if (kept == kMaxKeptNodes) {
      SetError(out, kErrorTooManyNodes);
      return false;
    }
    kept_nodes[kept] = node;
    kept_kinds[kept] = kind;
    ++kept;
  }
  out->kept = kept;
  for (uint32_t i = 0; i < kept && i < kRecordedKinds; ++i) out->active_kinds[i] = uint8_t(kept_kinds[kept - 1 - i]);
  for (uint32_t i = 0; i < kept && i < kRecordedKinds; ++i) out->active_nodes[i] = kept_nodes[kept - 1 - i];  // impactmark

  // ---- 0x82142360 --------------------------------------------------------------------------------------------
  const Vec clear = QuadVec(k.clear_vector);
  const double one = double(FromBits(k.one));  // f6
  const double zero = double(FromBits(k.zero));  // f3
  const double scale = double(FromBits(k.scale));  // f7

  // The light center: the place through the same matrix, in the same order (v1).
  mode.Vector();
  const Vec place = LoadVec(g, in.place);
  Vec light_center = ConsoleVector::MultiplyAdd(SplatX(place), row0, row3);
  light_center = ConsoleVector::MultiplyAdd(SplatY(place), row1, light_center);
  light_center = ConsoleVector::MultiplyAdd(SplatZ(place), row2, light_center);

  // Clear rows 0-4: +0x00 and +0x10 the clear vector, +0x20 the row scalar (+0x24..+0x2F not written).
  for (uint32_t row = 0; row < 5; ++row) {
    StoreVec(out, row * kRowStride + 0x00, clear);
    StoreVec(out, row * kRowStride + 0x10, clear);
    StoreF32(out, row * kRowStride + 0x20, FromBits(QuietBits(k.row_scalar)));
  }
  double best_key = double(FromBits(k.far_key));  // f30
  double second_key = best_key;                   // f31

  // The sun: the first kind 3 in active order. 0x82150210's kind 3 branch returns {data+0x30 at +0x00, data+0x50
  // at +0x10}; row 0's color becomes data+0x50 and its place data+0x30 with WSRC's w.
  bool sun_mode = false;  // r4
  for (uint32_t i = kept; i-- > 0;) {
    if (kept_kinds[i] != 3) continue;
    const uint32_t data = g.U32(kept_nodes[i] + kNodeData);
    if (data == 0) SetError(out, kErrorNullData);
    StoreVec(out, kMainColor, LoadVec(g, data + 0x50));
    StoreVec(out, kMainPlace, Permute(LoadVec(g, data + 0x30), QuadVec(k.w_source), k.place_permute));
    out->sun_data = data;
    out->flags |= kSunFound;
    sun_mode = true;
    break;
  }

  // The main loop over the active list.
  Vec ambient = LoadVec(g, set + kSetAmbient);  // v12
  Vec rows[kQuadwordCount];                      // the nine quadwords (0x82911390..)
  bool rows_written = false;                     // r24
  bool first = true;                             // r30: no kind 1 has been promoted yet
  const float color_scale = FromBits(QuietBits(globals.color_scale));  // K1 as stfs'd for its splat
  const bool parameter_zero = ParameterIsZero(g, object, globals.shadow_view_parameter);

  for (uint32_t i = kept; i-- > 0;) {
    const uint32_t node = kept_nodes[i];
    const uint32_t kind = kept_kinds[i];

    if (kind == 8) {
      // The set's own nine rows (a later kind 8 replaces earlier rows, kind 1 terms included).
      const uint32_t data = g.U32(node + kNodeData);
      if (data == 0) SetError(out, kErrorNullData);
      for (uint32_t r = 0; r < kQuadwordCount; ++r) rows[r] = LoadVec(g, data + 16 * r);
      rows_written = true;
      out->flags |= kRowsFromSet;
      continue;
    }

    if (kind == 1) {
      // A direction light. Promoted (row 0's color, and the ambient's tint) when the sun asked for it, or when it's
      // the first and the object's P isn't set to 0; otherwise added to the nine rows.
      const uint32_t data = g.U32(node + kNodeData);
      if (data == 0) SetError(out, kErrorNullData);
      const bool promoted = sun_mode || (first && !parameter_zero);
      mode.Vector();
      const Vec scaled_color = Mul(LoadVec(g, data + 0x10), Splat(color_scale));  // vmulfp128 v0, v11, v0

      if (promoted) {
        StoreVec(out, kMainColor, scaled_color);
        out->flags |= kPromotedDirection;
        if (!parameter_zero) {
          // The tint: s = ((b + g) + r) * F7, clamped to [F3, F6] the way the branches do it, then the ambient
          // gains (K2, K2, K2, F3) * K1 * (F6 - s).
          mode.Scalar();
          double s = AddS(double(LoadF32(g, data + 0x18)), double(LoadF32(g, data + 0x14)));
          s = AddS(s, double(LoadF32(g, data + 0x10)));
          s = MulS(s, scale);
          if (s < zero) {
            s = zero;
          } else if (s > one) {
            s = one;
          }  // a NaN s passes both branches unchanged
          const double remaining = SubS(one, s);
          const double tint_weight = MulS(remaining, double(FromBits(globals.color_scale)));
          const float tint = FromBits(QuietBits(globals.ambient_tint));
          const Vec tint_vector = Elements(tint, tint, tint, FromBits(QuietBits(k.zero)));
          const float weight = float(tint_weight);
          mode.Vector();
          ambient = Add(ambient, Mul(tint_vector, Splat(weight)));  // vmulfp128 v0, v10, v0; vaddfp v12, v12, v0
        }
        sun_mode = false;
        first = false;
        continue;
      }

      if (!rows_written) {
        for (Vec& r : rows) r = clear;
        rows_written = true;
      }
      // n = (-x, -x, -x, stale): the game stores the same register three times (fn_82142360.txt:617+); the fourth
      // lane is stale stack and only ever reaches lanes nothing reads (vmsum3fp128 skips it).
      mode.Scalar();
      const double negative_x = -double(LoadF32(g, data + 0x00));  // lfs; fneg
      const float stored_negative_x = FromBits(QuietBits(ToBits(LoadF32(g, data + 0x00))) ^ 0x80000000u);
      const Vec direction = Elements(stored_negative_x, stored_negative_x, stored_negative_x, 0.0f);
      const float quad_scale = FromBits(QuietBits(k.quad_scale));
      mode.Vector();
      const Vec a = Mul(direction, Splat(quad_scale));  // vmulfp128 v11, v10, v11
      const Vec a_dot_n = Dot3(a, direction);           // vmsum3fp128 v11, v11, v10
      mode.Scalar();
      const double ax = double(Element(a, 0)), ay = double(Element(a, 1)), az = double(Element(a, 2));
      const double q0 = MulS(MulS(ax, negative_x), scale);
      const double q1 = MulS(MulS(ay, negative_x), scale);
      const double q2 = MulS(MulS(az, negative_x), scale);
      const double s = AddS(double(Element(a_dot_n, 0)), double(FromBits(k.quad_bias)));
      // Each row gains perm(color * t, CLR, PERM): rows 0-2 with s, 3-5 with q0-q2, 6-8 with a's x, y, z.
      const float weights[kQuadwordCount] = {
          float(s), float(s), float(s), float(q0), float(q1), float(q2),
          Quiet(float(ax)), Quiet(float(ay)), Quiet(float(az))};
      mode.Vector();
      for (uint32_t r = 0; r < kQuadwordCount; ++r) {
        const Vec term = Permute(Mul(scaled_color, Splat(weights[r])), clear, k.place_permute);
        rows[r] = Add(rows[r], term);  // vaddfp row, row, term
      }
      continue;
    }

    if (kind == 0 || kind == 5) {
      // A point light: the nearest goes to row 1, the second nearest to row 2. key = |light center - place|^2 /
      // range. Ties keep the earlier node; a NaN key is dropped (fcmpu; bge).
      const uint32_t data = g.U32(node + kNodeData);
      if (data == 0) SetError(out, kErrorNullData);
      mode.Vector();
      const Vec offset = Sub(light_center, LoadVec(g, data));  // vsubfp v0, v1, v0
      mode.Scalar();
      const double range = double(LoadF32(g, data + 0x24));
      mode.Vector();
      const Vec squared = Dot3(offset, offset);
      mode.Scalar();
      const double key = DivS(double(Element(squared, 0)), range);
      if (key < best_key) {
        second_key = best_key;
        best_key = key;
        CopyQuad(out, kPoint1Color, kPoint2Color);
        CopyQuad(out, kPoint1Place, kPoint2Place);
        StoreF32(out, kPoint2Reach, Quiet(ImageF32(out, kPoint1Reach)));  // lfs; stfs
        StoreVec(out, kPoint1Color, LoadVec(g, data + 0x10));
        StoreVec(out, kPoint1Place, Permute(LoadVec(g, data), QuadVec(k.w_source), k.place_permute));
        StoreF32(out, kPoint1Reach, float(DivS(one, range)));
        out->flags |= kPoint1;
      } else if (key < second_key) {
        second_key = key;
        StoreVec(out, kPoint2Color, LoadVec(g, data + 0x10));
        StoreVec(out, kPoint2Place, Permute(LoadVec(g, data), QuadVec(k.w_source), k.place_permute));
        StoreF32(out, kPoint2Reach, float(DivS(one, range)));
        out->flags |= kPoint2;
      }
      continue;
    }
    // Kinds 3 (the sun, done above) and 4 add nothing here.
  }

  // The scene light replaces row 2 (the keys are left as they are). Its place goes through the permute twice, with
  // its x, y, z copied through floating-point registers in between; the second permute's first operand has a stale
  // w lane, so any byte the permute takes from there is not compared.
  if (globals.scene_light_flag != 0) {
    mode.Vector();
    StoreVec(out, kPoint2Color, QuadVec(globals.scene_light_color));
    const Vec first_pass = Permute(LoadVec(g, lights.scene + kSceneLightPlace), QuadVec(k.w_source), k.place_permute);
    const Vec copied = Elements(Quiet(Element(first_pass, 0)), Quiet(Element(first_pass, 1)),
                                Quiet(Element(first_pass, 2)), 0.0f);
    StoreVec(out, kPoint2Place, Permute(copied, QuadVec(k.w_source), k.place_permute));
    for (uint32_t i = 0; i < 16; ++i) {
      if (k.permute_reads_first_w & (1u << i)) {
        out->written[(kPoint2Place + i) >> 3] &= uint8_t(~(1u << ((kPoint2Place + i) & 7)));
      }
    }
    mode.Scalar();
    StoreF32(out, kPoint2Reach, float(DivS(one, double(FromBits(globals.scene_light_range)))));
    out->flags |= kSceneLight;
  }

  if (!rows_written) {
    for (Vec& r : rows) r = clear;
  }

  // Ambient: through the table when it's on and P is set to 0, else added to rows 0-2.
  mode.Vector();
  if (globals.ambient_table_flag != 0 && parameter_zero) {
    const float table_scale = FromBits(QuietBits(globals.table_scale));
    const Vec scale_vector = Splat(table_scale);
    for (uint32_t r = 0; r < kQuadwordCount; ++r) {
      const Vec entry = LoadVec(g, globals.ambient_table + 16 * kAmbientTableEntry[r]);
      rows[r] = Add(rows[r], Mul(ambient, Mul(entry, scale_vector)));  // T*K3, then A*that, then row + that
    }
    out->flags |= kAmbientFromTable;
  } else {
    for (uint32_t r = 0; r < 3; ++r) rows[r] = Add(rows[r], ambient);  // vaddfp row, row, v12
  }
  for (uint32_t r = 0; r < kQuadwordCount; ++r) StoreVec(out, kQuadwordsOffset + 16 * r, rows[r]);
  return true;
}

// [rexglue-native thread2] 2026-12-01 fix A phase A2: the kept sun record's next value (model_light.h). The same set
// choice, group and walk as Compute's 0x82150F18 part, keeping only the kind 3 lights' data.
bool SunRecordFound(const GuestView& g, const Inputs& in, const ViewLights& lights, const Globals& globals,
                    uint32_t* data, uint32_t* walked) {
  if (walked) *walked = kWalkUnported;
  const uint32_t parameters = g.U32(in.object + 0x84);
  const uint32_t set = MaskBit(g.U64(parameters), globals.set_bit_index)
                           ? g.U32(ParameterSlot(parameters, globals.set_bit_index))
                           : lights.default_set;
  if (set == 0) return false;  // Compute: unported (kErrorNoSet)
  const uint32_t model = g.U32(in.object + 0x80);
  const uint32_t group = uint32_t(g.U8(model + kModelGroupByte) | 0x07) - 1;
  const uint32_t link = (group << 2) & 0xFFFFFFFCu;
  bool found = false;
  uint32_t steps = 0;
  for (uint32_t node = g.U32(set + link); node != set; node = g.U32(node + link)) {
    if (++steps > kMaxWalkSteps) return false;  // Compute: unported (kErrorWalkTooLong)
    if (g.U32(node + kNodeKind) != 3) continue;
    *data = g.U32(node + kNodeData);  // the last in walk order is the first in active order
    found = true;
  }
  if (walked) *walked = steps;
  return found;
}

}  // namespace cod3::modellight
