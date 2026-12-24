// [native-layout] 2026-12-15 iw::layout::GuestView: bounded, bit-exact big-endian reads of one guest range.
//
// The only place converters touch guest bytes. Every read is a byte swap of the stored bits (floats too: the bits
// are moved, never computed with), so a conversion cannot change a value and no rounding mode enters. Reads outside
// [lo, hi) fail instead of reading the neighbour, and the view remembers the first failure so a converter can refuse
// the whole asset (the guest copy then stays the only copy).
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace iw::layout {

class GuestView {
 public:
  // host = host address of guest address `lo`; [lo, hi) is the range this view may read.
  GuestView(const uint8_t* host, uint32_t lo, uint32_t hi) : host_(host), lo_(lo), hi_(hi) {}

  bool Contains(uint32_t addr, uint32_t size) const {
    return addr >= lo_ && size <= hi_ - lo_ && addr - lo_ <= (hi_ - lo_) - size;
  }
  bool ok() const { return ok_; }
  uint32_t failed_at() const { return failed_at_; }
  uint32_t lo() const { return lo_; }
  uint32_t hi() const { return hi_; }

  uint8_t U8(uint32_t a) { uint8_t v = 0; Copy(a, &v, 1); return v; }
  uint16_t U16(uint32_t a) { uint16_t v = 0; Copy(a, &v, 2); return __builtin_bswap16(v); }
  uint32_t U32(uint32_t a) { uint32_t v = 0; Copy(a, &v, 4); return __builtin_bswap32(v); }
  int32_t S32(uint32_t a) { return static_cast<int32_t>(U32(a)); }
  float F32(uint32_t a) {
    uint32_t bits = U32(a);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
  }
  // Raw bytes in guest order (vertex and index data stay as the GPU path wants them; never swapped here).
  bool Bytes(uint32_t a, void* out, uint32_t n) { return Copy(a, out, n); }

 private:
  bool Copy(uint32_t a, void* out, uint32_t n) {
    if (!Contains(a, n)) {
      if (ok_) failed_at_ = a;
      ok_ = false;
      return false;
    }
    std::memcpy(out, host_ + (a - lo_), n);
    return true;
  }
  const uint8_t* host_;
  uint32_t lo_, hi_;
  bool ok_ = true;
  uint32_t failed_at_ = 0;
};

// The other direction, for the round-trip check: native value -> the guest's big-endian bytes.
class GuestImage {
 public:
  explicit GuestImage(uint32_t lo, uint32_t size) : lo_(lo), bytes_(size, 0), mask_(size, 0) {}
  void U8(uint32_t a, uint8_t v) { Put(a, &v, 1); }
  void U16(uint32_t a, uint16_t v) { v = __builtin_bswap16(v); Put(a, &v, 2); }
  void U32(uint32_t a, uint32_t v) { v = __builtin_bswap32(v); Put(a, &v, 4); }
  void F32(uint32_t a, float f) { uint32_t b; std::memcpy(&b, &f, 4); U32(a, b); }
  void Bytes(uint32_t a, const void* p, uint32_t n) { Put(a, p, n); }
  // Bytes a converter claimed, compared against the guest's: returns the first differing guest address or 0.
  uint32_t FirstDifference(const uint8_t* guest_host) const {
    for (size_t i = 0; i < bytes_.size(); ++i)
      if (mask_[i] && bytes_[i] != guest_host[i]) return lo_ + static_cast<uint32_t>(i);
    return 0;
  }
  size_t covered() const { size_t n = 0; for (auto m : mask_) n += m; return n; }

 private:
  void Put(uint32_t a, const void* p, uint32_t n) {
    if (a < lo_ || a - lo_ + n > bytes_.size()) { overflow_ = true; return; }
    std::memcpy(&bytes_[a - lo_], p, n);
    std::memset(&mask_[a - lo_], 1, n);
  }
  uint32_t lo_;
  std::vector<uint8_t> bytes_, mask_;
  bool overflow_ = false;
 public:
  bool overflow() const { return overflow_; }
};

}  // namespace iw::layout
