// Shared by every Xbox 360 title's port - [native-convert] 2026-12-15: CoD3 native1201's native_sys/guest_mem.h, unchanged
// except the namespace (iw::gm, with cod3::gm kept as an alias). The CoD3 lane owns the content until it lands.
// [native1201] 2026-12-15 Central guest-memory layer: one place for the +0x1000 host offset at the E0 physical view,
// big-endian loads/stores and typed guest pointers. Header-only, no SDK dependency (host-testable).
// Rule: apply the offset ONCE. Host() adds it; everything here goes through Host(). Never add it by hand on top.
#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#ifndef REX_PHYS_HOST_OFFSET
// The SDK's value: the E0 view (0xE0000000 and up) is shifted by 4 KB on Windows (x64 and arm64) and on arm64 macOS;
// 0 elsewhere. A build that passes -DREX_PHYS_HOST_OFFSET=n (the SDK's own define) wins over this default.
#if defined(_WIN32) || (defined(__APPLE__) && defined(__aarch64__))
#define REX_PHYS_HOST_OFFSET 0x1000u
#else
#define REX_PHYS_HOST_OFFSET 0u
#endif
#endif

namespace iw::gm {

inline constexpr uint32_t kHighViewBase = 0xE0000000u;
inline constexpr uint32_t kHighViewOffset = static_cast<uint32_t>(REX_PHYS_HOST_OFFSET);

// Guest address -> host address. `base` is the host address of guest address 0.
inline constexpr uint32_t HostOffset(uint32_t addr) { return addr >= kHighViewBase ? kHighViewOffset : 0u; }
inline uint8_t* Host(uint8_t* base, uint32_t addr) { return base + addr + HostOffset(addr); }
inline const uint8_t* Host(const uint8_t* base, uint32_t addr) { return base + addr + HostOffset(addr); }

// Big-endian <-> host (the guest is big-endian; the host is little-endian on every target here).
static_assert(std::endian::native == std::endian::little, "guest_mem.h assumes a little-endian host");
inline uint16_t Swap(uint16_t v) { return __builtin_bswap16(v); }
inline uint32_t Swap(uint32_t v) { return __builtin_bswap32(v); }
inline uint64_t Swap(uint64_t v) { return __builtin_bswap64(v); }

template <class T> inline T LoadRaw(const uint8_t* p) { T v; std::memcpy(&v, p, sizeof v); return v; }
template <class T> inline void StoreRaw(uint8_t* p, T v) { std::memcpy(p, &v, sizeof v); }

inline uint8_t LdU8(const uint8_t* b, uint32_t a) { return *Host(b, a); }
inline uint16_t LdU16(const uint8_t* b, uint32_t a) { return Swap(LoadRaw<uint16_t>(Host(b, a))); }
inline uint32_t LdU32(const uint8_t* b, uint32_t a) { return Swap(LoadRaw<uint32_t>(Host(b, a))); }
inline uint64_t LdU64(const uint8_t* b, uint32_t a) { return Swap(LoadRaw<uint64_t>(Host(b, a))); }
inline float LdF32(const uint8_t* b, uint32_t a) { return std::bit_cast<float>(LdU32(b, a)); }
inline double LdF64(const uint8_t* b, uint32_t a) { return std::bit_cast<double>(LdU64(b, a)); }
inline void StU8(uint8_t* b, uint32_t a, uint8_t v) { *Host(b, a) = v; }
inline void StU16(uint8_t* b, uint32_t a, uint16_t v) { StoreRaw(Host(b, a), Swap(v)); }
inline void StU32(uint8_t* b, uint32_t a, uint32_t v) { StoreRaw(Host(b, a), Swap(v)); }
inline void StU64(uint8_t* b, uint32_t a, uint64_t v) { StoreRaw(Host(b, a), Swap(v)); }
inline void StF32(uint8_t* b, uint32_t a, float v) { StU32(b, a, std::bit_cast<uint32_t>(v)); }
inline void StF64(uint8_t* b, uint32_t a, double v) { StU64(b, a, std::bit_cast<uint64_t>(v)); }

// vec128: the 16 bytes exactly as in guest memory (lane 0 first, each 32-bit lane big-endian). Lane accessors swap.
struct Vec128 {
  uint8_t bytes[16];
  uint32_t U32(int lane) const { return Swap(LoadRaw<uint32_t>(bytes + 4 * lane)); }
  float F32(int lane) const { return std::bit_cast<float>(U32(lane)); }
  void SetU32(int lane, uint32_t v) { StoreRaw(bytes + 4 * lane, Swap(v)); }
  void SetF32(int lane, float v) { SetU32(lane, std::bit_cast<uint32_t>(v)); }
};
inline Vec128 LdVec128(const uint8_t* b, uint32_t a) { Vec128 v; std::memcpy(v.bytes, Host(b, a), 16); return v; }
inline void StVec128(uint8_t* b, uint32_t a, const Vec128& v) { std::memcpy(Host(b, a), v.bytes, 16); }

// Bulk copies and C strings through the same Host().
inline void ReadBytes(const uint8_t* b, uint32_t a, void* out, size_t n) { std::memcpy(out, Host(b, a), n); }
inline void WriteBytes(uint8_t* b, uint32_t a, const void* in, size_t n) { std::memcpy(Host(b, a), in, n); }

// A typed guest pointer: a 32-bit guest address plus the memory base. T is a trivially copyable scalar (u8..u64, f32,
// f64) or Vec128; loads and stores are big-endian. Pointer arithmetic is in units of sizeof(T) of the guest type.
template <class T> struct GuestPtr {
  uint8_t* base = nullptr;
  uint32_t addr = 0;
  constexpr GuestPtr() = default;
  constexpr GuestPtr(uint8_t* b, uint32_t a) : base(b), addr(a) {}
  explicit operator bool() const { return addr != 0; }
  uint8_t* host() const { return Host(base, addr); }
  GuestPtr operator+(int32_t n) const { return {base, static_cast<uint32_t>(addr + n * sizeof(T))}; }
  GuestPtr operator-(int32_t n) const { return *this + (-n); }
  GuestPtr& operator+=(int32_t n) { addr += n * sizeof(T); return *this; }
  GuestPtr& operator++() { addr += sizeof(T); return *this; }
  T operator[](int32_t i) const { return (*this + i).load(); }
  T load() const {
    if constexpr (sizeof(T) == 1) return static_cast<T>(LdU8(base, addr));
    else if constexpr (std::is_same_v<T, float>) return LdF32(base, addr);
    else if constexpr (std::is_same_v<T, double>) return LdF64(base, addr);
    else if constexpr (std::is_same_v<T, Vec128>) return LdVec128(base, addr);
    else if constexpr (sizeof(T) == 2) return static_cast<T>(LdU16(base, addr));
    else if constexpr (sizeof(T) == 4) return static_cast<T>(LdU32(base, addr));
    else return static_cast<T>(LdU64(base, addr));
  }
  void store(T v) const {
    if constexpr (sizeof(T) == 1) StU8(base, addr, static_cast<uint8_t>(v));
    else if constexpr (std::is_same_v<T, float>) StF32(base, addr, v);
    else if constexpr (std::is_same_v<T, double>) StF64(base, addr, v);
    else if constexpr (std::is_same_v<T, Vec128>) StVec128(base, addr, v);
    else if constexpr (sizeof(T) == 2) StU16(base, addr, static_cast<uint16_t>(v));
    else if constexpr (sizeof(T) == 4) StU32(base, addr, static_cast<uint32_t>(v));
    else StU64(base, addr, static_cast<uint64_t>(v));
  }
};

}  // namespace iw::gm

// CoD3's drafts keep their spelling.
namespace cod3 { namespace gm = ::iw::gm; }
