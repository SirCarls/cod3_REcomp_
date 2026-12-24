// movesync - see movesync.h and docs/MOVEMENT_PROFILES.md. [acct2-decomp] 2026-11-07.
// Build with -ffp-contract=off (GCC, Clang); MSVC's default /fp:precise does not contract.

#include "movesync.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>

// Every machine of a match must get the same bits, so no multiply and add may be fused into one rounding,
// whatever the build's flags (the test shows -ffp-contract=fast with an FMA target changes results).
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error "movesync must not be built with -ffast-math or /fp:fast: its results must match every other build's"
#endif
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

namespace movesync {
namespace {

// --- little-endian helpers -------------------------------------------------------------------------------------
void Put8(Bytes& b, uint8_t v) { b.push_back(v); }
void Put16(Bytes& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v));
  b.push_back(static_cast<uint8_t>(v >> 8));
}
void Put32(Bytes& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void Put64(Bytes& b, uint64_t v) {
  for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void PutF(Bytes& b, float f) {
  if (f == 0.0f) f = 0.0f;  // -0.0 is written as 0.0: equal profiles have equal bytes
  uint32_t u;
  std::memcpy(&u, &f, 4);
  Put32(b, u);
}
uint16_t Get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t Get64(const uint8_t* p) {
  return static_cast<uint64_t>(Get32(p)) | (static_cast<uint64_t>(Get32(p + 4)) << 32);
}
float GetF(const uint8_t* p) {
  const uint32_t u = Get32(p);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

// The profile's twelve numbers, in their byte order.
float* Numbers(Profile& p, int i) {
  float* all[12] = {&p.max_speed,   &p.accelerate, &p.air_accelerate, &p.air_wish_cap,
                    &p.friction,    &p.stop_speed, &p.edge_friction,  &p.gravity,
                    &p.jump_speed,  &p.step_size,  &p.crouch_scale,   &p.max_velocity};
  return all[i];
}
float Number(const Profile& p, int i) { return *Numbers(const_cast<Profile&>(p), i); }

bool KernelStyle(Style s) { return s == Style::kQuakeWorld || s == Style::kQuake3 || s == Style::kSource; }

// Finite by the bits, so the check holds whatever the compiler assumes about NaN.
bool Finite(float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  return (u & 0x7f800000u) != 0x7f800000u;
}
bool In(float v, float lo, float hi) { return Finite(v) && v >= lo && v <= hi; }
bool ZeroOr(float v, float lo, float hi) { return v == 0.0f || In(v, lo, hi); }

}  // namespace

// --- bytes and text armor ------------------------------------------------------------------------------------
uint64_t Fnv1a64(const uint8_t* data, size_t size, uint64_t hash) {
  for (size_t i = 0; i < size; ++i) {
    hash ^= data[i];
    hash *= 0x100000001b3ull;
  }
  return hash;
}

namespace {
constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
int B64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '-') return 62;
  if (c == '_') return 63;
  return -1;
}
}  // namespace

std::string ToBase64Url(const Bytes& b) {
  std::string out;
  size_t i = 0;
  for (; i + 3 <= b.size(); i += 3) {
    const uint32_t v = (b[i] << 16) | (b[i + 1] << 8) | b[i + 2];
    for (int k = 3; k >= 0; --k) out.push_back(kB64[(v >> (6 * k)) & 63]);
  }
  if (b.size() - i == 1) {
    const uint32_t v = b[i] << 16;
    out.push_back(kB64[(v >> 18) & 63]);
    out.push_back(kB64[(v >> 12) & 63]);
  } else if (b.size() - i == 2) {
    const uint32_t v = (b[i] << 16) | (b[i + 1] << 8);
    out.push_back(kB64[(v >> 18) & 63]);
    out.push_back(kB64[(v >> 12) & 63]);
    out.push_back(kB64[(v >> 6) & 63]);
  }
  return out;
}

bool FromBase64Url(std::string_view t, size_t max_bytes, Bytes* out) {
  if (t.size() % 4 == 1 || t.size() / 4 * 3 + 2 > max_bytes + 2) return false;
  Bytes b;
  uint32_t acc = 0;
  int bits = 0;
  for (char c : t) {
    const int v = B64Value(c);
    if (v < 0) return false;
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      b.push_back(static_cast<uint8_t>(acc >> bits));
      acc &= (1u << bits) - 1;
    }
  }
  if (acc != 0 || b.size() > max_bytes) return false;  // leftover bits must be zero
  *out = std::move(b);
  return true;
}

std::string ToHex(const Bytes& b) {
  static const char kHex[] = "0123456789abcdef";
  std::string s;
  for (uint8_t v : b) {
    s.push_back(kHex[v >> 4]);
    s.push_back(kHex[v & 15]);
  }
  return s;
}

// --- profiles ------------------------------------------------------------------------------------------------
const char* Validate(const Profile& p) {
  if (static_cast<unsigned>(p.style) >= kStyleCount) return "unknown style";
  if (p.flags & ~flag::kKnown) return "unknown flag";
  for (int i = 0; i < 12; ++i)
    if (!Finite(Number(p, i))) return "a number is not finite";
  if (!KernelStyle(p.style)) {
    for (int i = 0; i < 12; ++i)
      if (Number(p, i) != 0.0f) return "stock and cod4 take no numbers";
    if (p.move_step_ms != 0 || p.jump_cooldown_ms != kGameJumpCooldown) return "stock and cod4 take no numbers";
    const uint16_t cod4 = flag::kSprint | flag::kCod4Sprint | flag::kCod4Speeds | flag::kCod4Jumps;
    const uint16_t allowed = p.style == Style::kStock ? flag::kSprint : cod4;
    if (p.flags & ~allowed) return "a flag this style doesn't have";
    return nullptr;
  }
  const uint16_t allowed = flag::kAutoBhop | flag::kSnapVelocity | flag::kNoFallDamage | flag::kJumpAdds;
  if (p.flags & ~allowed) return "a flag this style doesn't have";
  if (!In(p.max_speed, 50, 600)) return "maxspeed out of range (50-600)";
  if (!In(p.accelerate, 0, 100)) return "accel out of range (0-100)";
  if (!In(p.air_accelerate, 0, 1000)) return "airaccel out of range (0-1000)";
  if (!ZeroOr(p.air_wish_cap, 1, 1000)) return "aircap out of range (0 or 1-1000)";
  if (!In(p.friction, 0, 20)) return "friction out of range (0-20)";
  if (!In(p.stop_speed, 0, 500)) return "stopspeed out of range (0-500)";
  if (!In(p.edge_friction, 1, 4)) return "edgefriction out of range (1-4)";
  if (!In(p.gravity, 100, 4000)) return "gravity out of range (100-4000)";
  if (!In(p.jump_speed, 0, 600)) return "jumpspeed out of range (0-600)";
  if (!ZeroOr(p.step_size, 1, 32)) return "stepsize out of range (0 or 1-32)";
  if (!(p.crouch_scale == 0.0f || (Finite(p.crouch_scale) && p.crouch_scale > 0.0f && p.crouch_scale <= 1.0f)))
    return "crouchscale out of range (0 or above 0 to 1)";
  if (!In(p.max_velocity, 100, 4000)) return "maxvelocity out of range (100-4000)";
  if (p.move_step_ms > 50) return "stepms out of range (0-50)";
  if (p.jump_cooldown_ms != kGameJumpCooldown && p.jump_cooldown_ms > 2000) return "jumpcooldown out of range (0-2000)";
  return nullptr;
}

Bytes Encode(const Profile& p) {
  Bytes b;
  b.reserve(kProfileBytes);
  Put8(b, 1);  // format
  Put8(b, static_cast<uint8_t>(p.style));
  Put16(b, p.flags);
  for (int i = 0; i < 12; ++i) PutF(b, Number(p, i));
  Put16(b, p.move_step_ms);
  Put16(b, p.jump_cooldown_ms);
  return b;
}

bool Decode(const uint8_t* d, size_t size, Profile* out) {
  if (size != kProfileBytes || d[0] != 1) return false;
  Profile p;
  if (d[1] >= kStyleCount) return false;
  p.style = static_cast<Style>(d[1]);
  p.flags = Get16(d + 2);
  for (int i = 0; i < 12; ++i) *Numbers(p, i) = GetF(d + 4 + 4 * i);
  p.move_step_ms = Get16(d + 52);
  p.jump_cooldown_ms = Get16(d + 54);
  if (Validate(p) != nullptr) return false;
  const Bytes again = Encode(p);
  if (std::memcmp(again.data(), d, kProfileBytes) != 0) return false;  // not canonical (-0.0)
  *out = p;
  return true;
}

uint64_t IdOf(const Profile& p) {
  const Bytes b = Encode(p);
  const uint64_t h = Fnv1a64(b.data(), b.size());
  return h == kNoProfile ? 1 : h;
}

Profile Stock(bool sprint) {
  Profile p;
  p.style = Style::kStock;
  p.flags = sprint ? flag::kSprint : 0;
  return p;
}

Profile Cod4(bool sprint, bool speeds, bool jumps) {
  Profile p;
  p.style = Style::kCod4;
  p.flags = static_cast<uint16_t>(flag::kSprint | (sprint ? flag::kCod4Sprint : 0) | (speeds ? flag::kCod4Speeds : 0) |
                                  (jumps ? flag::kCod4Jumps : 0));
  return p;
}

Profile QuakeWorld() {
  Profile p;
  p.style = Style::kQuakeWorld;
  p.flags = flag::kJumpAdds | flag::kNoFallDamage;
  p.max_speed = 320;
  p.accelerate = 10;
  p.air_accelerate = 10;
  p.air_wish_cap = 30;
  p.friction = 4;
  p.stop_speed = 100;
  p.edge_friction = 2;
  p.gravity = 800;
  p.jump_speed = 270;
  p.step_size = 18;
  p.max_velocity = 2000;
  p.jump_cooldown_ms = 0;
  return p;
}

Profile Quake3() {
  Profile p;
  p.style = Style::kQuake3;
  p.flags = flag::kSnapVelocity;
  p.max_speed = 320;
  p.accelerate = 10;
  p.air_accelerate = 1;
  p.friction = 6;
  p.stop_speed = 100;
  p.edge_friction = 1;
  p.gravity = 800;
  p.jump_speed = 270;
  p.step_size = 18;
  p.crouch_scale = 0.25f;
  p.max_velocity = 4000;  // Quake III has no ceiling; every profile here must have one (MOVEMENT_PROFILES.md 10)
  p.move_step_ms = 8;  // Quake III's feel is its 125 fps steps (the velocity is rounded after each)
  p.jump_cooldown_ms = 0;
  return p;
}

Profile Source() {
  Profile p;
  p.style = Style::kSource;
  p.max_speed = 320;
  p.accelerate = 5.5f;
  p.air_accelerate = 12;
  p.air_wish_cap = 30;
  p.friction = 5.2f;
  p.stop_speed = 80;
  p.edge_friction = 1;
  p.gravity = 800;
  p.jump_speed = 301.993377f;
  p.step_size = 18;
  p.crouch_scale = 0.34f;
  p.max_velocity = 3500;
  p.jump_cooldown_ms = 0;
  return p;
}

uint64_t StockId() {
  static const uint64_t id = IdOf(Stock(false));
  return id;
}

// --- text form -----------------------------------------------------------------------------------------------
namespace {
struct Key {
  const char* name;
  int number;      // index into Numbers, or -1
  int kind;        // 0 number, 1 whole number, 2 flag
  uint16_t bit;    // kind 2
};
constexpr Key kKeys[] = {
    {"maxspeed", 0, 0, 0},       {"accel", 1, 0, 0},       {"airaccel", 2, 0, 0},      {"aircap", 3, 0, 0},
    {"friction", 4, 0, 0},       {"stopspeed", 5, 0, 0},   {"edgefriction", 6, 0, 0},  {"gravity", 7, 0, 0},
    {"jumpspeed", 8, 0, 0},      {"stepsize", 9, 0, 0},    {"crouchscale", 10, 0, 0},  {"maxvelocity", 11, 0, 0},
    {"stepms", -1, 1, 0},        {"jumpcooldown", -2, 1, 0},
    {"autobhop", -1, 2, flag::kAutoBhop}, {"snap", -1, 2, flag::kSnapVelocity},
    {"nofalldamage", -1, 2, flag::kNoFallDamage}, {"jumpadds", -1, 2, flag::kJumpAdds},
};
constexpr int kKeyCount = static_cast<int>(sizeof(kKeys) / sizeof(kKeys[0]));

bool ParseNumber(std::string_view v, float* out) {
  if (v.empty() || v.size() > 12) return false;
  size_t i = v[0] == '-' ? 1 : 0;
  bool digits = false, dot = false;
  for (size_t k = i; k < v.size(); ++k) {
    if (v[k] >= '0' && v[k] <= '9') {
      digits = true;
    } else if (v[k] == '.' && !dot) {
      dot = true;
    } else {
      return false;
    }
  }
  if (!digits) return false;
  float f = 0;
  const auto r = std::from_chars(v.data(), v.data() + v.size(), f);
  return r.ec == std::errc() && r.ptr == v.data() + v.size() && Finite(f) && (*out = f, true);
}

bool ParseWhole(std::string_view v, uint32_t max, uint32_t* out) {
  if (v.empty() || v.size() > 5) return false;
  uint32_t n = 0;
  for (char c : v) {
    if (c < '0' || c > '9') return false;
    n = n * 10 + static_cast<uint32_t>(c - '0');
  }
  if (n > max) return false;
  *out = n;
  return true;
}

bool ParseName(std::string_view n, Profile* p) {
  auto cod4_digits = [&](std::string_view d) {
    if (d.size() != 4) return false;
    for (char c : d)
      if (c != '0' && c != '1') return false;
    *p = Cod4(d[0] == '1', d[1] == '1', d[3] == '1');  // d[2]: a part taken out in 2026-10 (rules.h)
    return true;
  };
  if (n == "stock" || n == "3") return *p = Stock(false), true;
  if (n == "stock+sprint") return *p = Stock(true), true;
  if (n == "cod4") return *p = Cod4(true, true, true), true;
  if (n.size() == 9 && n.substr(0, 5) == "cod4:") return cod4_digits(n.substr(5));
  if (n.size() == 5 && n[0] == '4') return cod4_digits(n.substr(1));
  if (n == "quakeworld" || n == "qw") return *p = QuakeWorld(), true;
  if (n == "quake3" || n == "q3") return *p = Quake3(), true;
  if (n == "source" || n == "cs") return *p = Source(), true;
  return false;
}

Profile PresetOf(const Profile& p) {
  switch (p.style) {
    case Style::kQuakeWorld: return QuakeWorld();
    case Style::kQuake3: return Quake3();
    case Style::kSource: return Source();
    default: return p;
  }
}

std::string FormatFloat(float f) {
  char buf[32];
  const auto r = std::to_chars(buf, buf + sizeof(buf), f);  // shortest text that reads back the same float
  return std::string(buf, r.ptr);
}
}  // namespace

bool ParseProfile(std::string_view text, Profile* out, std::string* why) {
  auto fail = [&](const char* reason) {
    if (why) *why = reason;
    return false;
  };
  if (text.empty() || text.size() > 200) return fail("empty or longer than 200 characters");
  const size_t comma = text.find(',');
  Profile p;
  if (!ParseName(text.substr(0, comma), &p)) return fail("unknown movement name");
  bool seen[kKeyCount] = {};
  size_t at = comma;
  while (at != std::string_view::npos) {
    if (!KernelStyle(p.style)) return fail("stock and cod4 take no keys");
    const size_t next = text.find(',', at + 1);
    const size_t item_len = next == std::string_view::npos ? std::string_view::npos : next - at - 1;
    const std::string_view item = text.substr(at + 1, item_len);
    const size_t eq = item.find('=');
    if (eq == std::string_view::npos) return fail("a key without a value");
    const std::string_view k = item.substr(0, eq), v = item.substr(eq + 1);
    int found = -1;
    for (int i = 0; i < kKeyCount; ++i)
      if (k == kKeys[i].name) found = i;
    if (found < 0) return fail("unknown key");
    if (seen[found]) return fail("a key given twice");
    seen[found] = true;
    const Key& key = kKeys[found];
    if (key.kind == 0) {
      float f;
      if (!ParseNumber(v, &f)) return fail("not a plain decimal number");
      *Numbers(p, key.number) = f;
    } else if (key.kind == 1) {
      uint32_t n;
      if (key.number == -2 && v == "game") {
        p.jump_cooldown_ms = kGameJumpCooldown;
      } else if (!ParseWhole(v, 60000, &n)) {
        return fail("not a whole number");
      } else if (key.number == -1) {
        p.move_step_ms = static_cast<uint16_t>(n);
      } else {
        p.jump_cooldown_ms = static_cast<uint16_t>(n);
      }
    } else {
      if (v != "0" && v != "1") return fail("a switch takes 0 or 1");
      p.flags = static_cast<uint16_t>(v == "1" ? (p.flags | key.bit) : (p.flags & ~key.bit));
    }
    at = next;
  }
  if (const char* bad = Validate(p)) return fail(bad);
  *out = p;
  return true;
}

std::string Describe(const Profile& p) {
  switch (p.style) {
    case Style::kStock: return (p.flags & flag::kSprint) ? "stock+sprint" : "stock";
    case Style::kCod4: {
      std::string s = "cod4:";
      s += (p.flags & flag::kCod4Sprint) ? '1' : '0';
      s += (p.flags & flag::kCod4Speeds) ? '1' : '0';
      s += '0';
      s += (p.flags & flag::kCod4Jumps) ? '1' : '0';
      return s;
    }
    default: break;
  }
  const Profile base = PresetOf(p);
  std::string s = p.style == Style::kQuakeWorld ? "quakeworld" : p.style == Style::kQuake3 ? "quake3" : "source";
  for (const Key& key : kKeys) {
    if (key.kind == 0) {
      const float a = Number(p, key.number), b = Number(base, key.number);
      if (a != b) s += std::string(",") + key.name + "=" + FormatFloat(a);
    } else if (key.kind == 1) {
      const uint16_t a = key.number == -1 ? p.move_step_ms : p.jump_cooldown_ms;
      const uint16_t b = key.number == -1 ? base.move_step_ms : base.jump_cooldown_ms;
      const bool game = a == kGameJumpCooldown && key.number == -2;
      if (a != b) s += std::string(",") + key.name + "=" + (game ? "game" : std::to_string(a));
    } else if ((p.flags & key.bit) != (base.flags & key.bit)) {
      s += std::string(",") + key.name + "=" + ((p.flags & key.bit) ? "1" : "0");
    }
  }
  return s;
}

// --- capabilities ------------------------------------------------------------------------------------------------
Capabilities StockOnly() { return Capabilities{}; }

Bytes Encode(const Capabilities& c) {
  Bytes b;
  Put16(b, c.protocol);
  Put16(b, c.styles);
  return b;
}

bool Decode(const uint8_t* d, size_t size, Capabilities* out) {
  if (size != 4) return false;
  Capabilities c;
  c.protocol = Get16(d);
  c.styles = Get16(d + 2);
  if (c.styles & ~((1u << kStyleCount) - 1)) return false;
  if (!(c.styles & StyleBit(Style::kStock))) return false;  // everyone runs the game's own movement
  *out = c;
  return true;
}

// --- policy ------------------------------------------------------------------------------------------------------
Policy StockPolicy() { return Policy{}; }

void Canonicalize(Policy* p) {
  std::sort(p->table.begin(), p->table.end(), [](const Profile& a, const Profile& b) { return IdOf(a) < IdOf(b); });
  p->table.erase(std::unique(p->table.begin(), p->table.end(),
                             [](const Profile& a, const Profile& b) { return IdOf(a) == IdOf(b); }),
                 p->table.end());
  std::sort(p->allowed.begin(), p->allowed.end());
  p->allowed.erase(std::unique(p->allowed.begin(), p->allowed.end()), p->allowed.end());
}

const Profile* Find(const Policy& p, uint64_t id) {
  for (const Profile& prof : p.table)
    if (IdOf(prof) == id) return &prof;
  if (id == StockId()) {
    static const Profile stock = Stock(false);
    return &stock;
  }
  return nullptr;
}

const char* Validate(const Policy& p) {
  if (static_cast<unsigned>(p.mode) > 4) return "unknown mode";
  if (static_cast<unsigned>(p.timing) > 1) return "unknown timing";
  if (p.table.size() > kMaxProfiles || p.allowed.size() > kMaxProfiles) return "too many profiles";
  uint64_t prev = 0;
  for (size_t i = 0; i < p.table.size(); ++i) {
    if (Validate(p.table[i]) != nullptr) return "a profile in the table is invalid";
    const uint64_t id = IdOf(p.table[i]);
    if (i > 0 && id <= prev) return "the table is not sorted and unique";
    prev = id;
  }
  auto known = [&](uint64_t id) { return id == kNoProfile || Find(p, id) != nullptr; };
  if (!known(p.fallback)) return "the fallback is not in the table";
  for (uint64_t t : p.team)
    if (!known(t)) return "a team's profile is not in the table";
  for (size_t i = 0; i < p.allowed.size(); ++i) {
    if (p.allowed[i] == kNoProfile || !known(p.allowed[i])) return "an allowed profile is not in the table";
    if (i > 0 && p.allowed[i] <= p.allowed[i - 1]) return "the allowed list is not sorted and unique";
  }
  return nullptr;
}

Bytes Encode(const Policy& p) {
  Bytes b;
  Put8(b, 1);  // format
  Put8(b, static_cast<uint8_t>(p.mode));
  Put8(b, static_cast<uint8_t>(p.timing));
  Put8(b, static_cast<uint8_t>(p.table.size()));
  Put8(b, static_cast<uint8_t>(p.allowed.size()));
  Put8(b, 0);
  Put8(b, 0);
  Put8(b, 0);
  Put64(b, p.fallback);
  for (uint64_t t : p.team) Put64(b, t);
  for (uint64_t a : p.allowed) Put64(b, a);
  for (const Profile& prof : p.table) {
    const Bytes pb = Encode(prof);
    b.insert(b.end(), pb.begin(), pb.end());
  }
  return b;
}

bool Decode(const uint8_t* d, size_t size, Policy* out) {
  if (size < 48 || d[0] != 1 || d[5] || d[6] || d[7]) return false;
  const size_t tables = d[3], allowed = d[4];
  if (tables > kMaxProfiles || allowed > kMaxProfiles) return false;
  if (size != 48 + 8 * allowed + kProfileBytes * tables) return false;
  if (d[1] > 4 || d[2] > 1) return false;
  Policy p;
  p.mode = static_cast<Mode>(d[1]);
  p.timing = static_cast<Timing>(d[2]);
  p.fallback = Get64(d + 8);
  for (int t = 0; t < kMaxTeams; ++t) p.team[t] = Get64(d + 16 + 8 * t);
  for (size_t i = 0; i < allowed; ++i) p.allowed.push_back(Get64(d + 48 + 8 * i));
  const uint8_t* tp = d + 48 + 8 * allowed;
  for (size_t i = 0; i < tables; ++i) {
    Profile prof;
    if (!Decode(tp + kProfileBytes * i, kProfileBytes, &prof)) return false;
    p.table.push_back(prof);
  }
  if (Validate(p) != nullptr) return false;
  *out = std::move(p);
  return true;
}

uint64_t Resolve(const Policy& policy, const PlayerFacts& player) {
  if (Validate(policy) != nullptr) return StockId();
  auto runs = [&](uint64_t id) {
    if (id == StockId()) return true;  // every machine runs the game's own movement
    const Profile* prof = Find(policy, id);
    return prof != nullptr && player.caps.protocol == kProtocol && (player.caps.styles & StyleBit(prof->style)) != 0;
  };
  auto in_table = [&](uint64_t id) { return id != kNoProfile && Find(policy, id) != nullptr; };
  const uint64_t fallback = policy.fallback == kNoProfile ? StockId() : policy.fallback;
  uint64_t want = StockId();
  switch (policy.mode) {
    case Mode::kEveryoneStock: want = StockId(); break;
    case Mode::kEveryoneSame: want = fallback; break;
    case Mode::kPlayersChoose:
      want = std::binary_search(policy.allowed.begin(), policy.allowed.end(), player.requested) ? player.requested
                                                                                                 : fallback;
      break;
    case Mode::kPerTeam:
      want = (player.team < kMaxTeams && policy.team[player.team] != kNoProfile) ? policy.team[player.team] : fallback;
      break;
    case Mode::kAssigned: want = in_table(player.assigned) ? player.assigned : fallback; break;
  }
  if (runs(want)) return want;
  if (runs(fallback)) return fallback;
  return StockId();
}

// --- timeline ------------------------------------------------------------------------------------------------------
void Timeline::Push(const EpochEntry& e) {
  if (count_ == kKeep) {
    for (int i = 1; i < kKeep; ++i) entries_[i - 1] = entries_[i];
    --count_;
  }
  entries_[count_++] = e;
}

void Timeline::Reset(uint8_t epoch, uint64_t id, int32_t from_ms) {
  count_ = 0;
  Push({epoch, id, from_ms});
}

bool Timeline::Apply(uint8_t epoch, uint64_t id, int32_t from_ms, bool* gap) {
  if (gap) *gap = false;
  if (count_ == 0) {
    Reset(epoch, id, from_ms);
    return true;
  }
  const EpochEntry& last = entries_[count_ - 1];
  const uint8_t ahead = static_cast<uint8_t>(epoch - last.epoch);
  if (ahead == 1) {
    Push({epoch, id, from_ms});
    return true;
  }
  // Same epoch with another profile, or epochs skipped: this copy can't be trusted any more. 128 or more "behind"
  // but begun after the newest kept epoch: the 8-bit number wrapped while this copy missed many epochs.
  if ((ahead == 0 && id != last.id) || (ahead > 1 && ahead < 128) || (ahead >= 128 && from_ms > last.from_ms)) {
    if (gap) *gap = true;
  }
  return false;  // a duplicate or a stale (older) record
}

bool Timeline::Promote(uint64_t wanted, int32_t now_ms) {
  if (count_ > 0 && entries_[count_ - 1].id == wanted) return false;
  const uint8_t epoch = count_ > 0 ? static_cast<uint8_t>(entries_[count_ - 1].epoch + 1) : 0;
  Push({epoch, wanted, now_ms});
  return true;
}

uint64_t Timeline::Current() const { return count_ > 0 ? entries_[count_ - 1].id : kNoProfile; }
uint8_t Timeline::Epoch() const { return count_ > 0 ? entries_[count_ - 1].epoch : 0; }

uint64_t Timeline::At(int32_t time_ms) const {
  for (int i = count_ - 1; i >= 0; --i)
    if (entries_[i].from_ms <= time_ms) return entries_[i].id;
  return kNoProfile;
}

uint64_t Timeline::ByEpoch(uint8_t epoch) const {
  for (int i = count_ - 1; i >= 0; --i)
    if (entries_[i].epoch == epoch) return entries_[i].id;
  return kNoProfile;
}

// --- records and agreement -----------------------------------------------------------------------------------------
Bytes Encode(const PlayerRecord& r) {
  Bytes b;
  Put8(b, r.slot);
  Put8(b, r.team);
  Put8(b, r.epoch);
  Put64(b, r.requested);
  Put64(b, r.effective);
  Put32(b, static_cast<uint32_t>(r.from_ms));
  return b;
}

bool Decode(const uint8_t* d, size_t size, PlayerRecord* out) {
  if (size != kRecordBytes || d[0] >= 64 || d[1] >= kMaxTeams) return false;
  PlayerRecord r;
  r.slot = d[0];
  r.team = d[1];
  r.epoch = d[2];
  r.requested = Get64(d + 3);
  r.effective = Get64(d + 11);
  r.from_ms = static_cast<int32_t>(Get32(d + 19));
  if (r.effective == kNoProfile) return false;
  *out = r;
  return true;
}

namespace {
uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
}  // namespace

Digest32 Sha256(const uint8_t* data, size_t size) {
  static const uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  Bytes m(data, data + size);
  const uint64_t bits = static_cast<uint64_t>(size) * 8;
  m.push_back(0x80);
  while (m.size() % 64 != 56) m.push_back(0);
  for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>(bits >> (8 * i)));
  for (size_t at = 0; at < m.size(); at += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
      w[i] = (static_cast<uint32_t>(m[at + 4 * i]) << 24) | (static_cast<uint32_t>(m[at + 4 * i + 1]) << 16) |
             (static_cast<uint32_t>(m[at + 4 * i + 2]) << 8) | m[at + 4 * i + 3];
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
      const uint32_t t1 = hh + (Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
      const uint32_t t2 = (Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
  }
  Digest32 out;
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 4; ++j) out[4 * i + j] = static_cast<uint8_t>(h[i] >> (24 - 8 * j));
  return out;
}

Digest32 Digest(const Policy& policy, std::vector<PlayerRecord> records) {
  std::sort(records.begin(), records.end(), [](const PlayerRecord& a, const PlayerRecord& b) {
    if (a.slot != b.slot) return a.slot < b.slot;
    if (a.epoch != b.epoch) return a.epoch < b.epoch;
    return a.effective < b.effective;
  });
  Bytes b = {'M', 'S', 'D', '2'};
  const Bytes pb = Encode(policy);
  b.insert(b.end(), pb.begin(), pb.end());
  for (size_t i = 0; i < records.size(); ++i) {
    const PlayerRecord& r = records[i];
    if (i + 1 < records.size() && records[i + 1].slot == r.slot) continue;  // the greatest of a slot's copies counts
    Put8(b, r.slot);
    Put8(b, r.team);
    Put8(b, r.epoch);
    Put64(b, r.effective);
  }
  return Sha256(b.data(), b.size());
}

Summary Summarize(const Policy& policy, std::vector<PlayerRecord> records) {
  std::sort(records.begin(), records.end(), [](const PlayerRecord& a, const PlayerRecord& b) {
    if (a.slot != b.slot) return a.slot < b.slot;
    if (a.epoch != b.epoch) return a.epoch < b.epoch;
    return a.effective < b.effective;
  });
  Summary s;
  const Bytes pb = Encode(policy);
  s.policy = Sha256(pb.data(), pb.size());
  for (size_t i = 0; i < records.size(); ++i) {
    const PlayerRecord& r = records[i];
    if (i + 1 < records.size() && records[i + 1].slot == r.slot) continue;
    s.players.push_back(Summary::Player{r.slot, r.team, r.epoch, static_cast<uint32_t>(r.effective)});
  }
  return s;
}

Bytes Encode(const Summary& s) {
  Bytes b(s.policy.begin(), s.policy.end());
  Put8(b, static_cast<uint8_t>(s.players.size()));
  for (const Summary::Player& p : s.players) {
    Put8(b, p.slot);
    Put8(b, p.team);
    Put8(b, p.epoch);
    Put32(b, p.effective);
  }
  return b;
}

bool Decode(const uint8_t* d, size_t size, Summary* out) {
  if (size < 33) return false;
  const size_t n = d[32];
  if (n > 64 || size != 33 + kSummaryPlayerBytes * n) return false;
  Summary s;
  std::memcpy(s.policy.data(), d, 32);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t* x = d + 33 + kSummaryPlayerBytes * i;
    Summary::Player p;
    p.slot = x[0];
    p.team = x[1];
    p.epoch = x[2];
    p.effective = static_cast<uint32_t>(x[3]) | (static_cast<uint32_t>(x[4]) << 8) |
                  (static_cast<uint32_t>(x[5]) << 16) | (static_cast<uint32_t>(x[6]) << 24);
    if (p.slot >= 64 || p.team >= kMaxTeams || (!s.players.empty() && p.slot <= s.players.back().slot)) return false;
    s.players.push_back(p);
  }
  *out = std::move(s);
  return true;
}

void Agreement::Report(int peer, const Summary& summary, int32_t now_ms) {
  if (peer < 0 || peer >= kMaxPeers) return;
  Peer& p = peers_[peer];
  if (!p.known) p.first_ms = now_ms;
  p.known = true;
  p.summary = summary;
  p.seen_ms = now_ms;
  p.reported_ms = now_ms;
}

void Agreement::Forget(int peer) {
  if (peer >= 0 && peer < kMaxPeers) {
    peers_[peer] = Peer{};
    odd_ &= ~(1u << peer);
  }
}

bool Agreement::Check(const Summary& own, int32_t now_ms, const int* slot_owner, int self) {
  int odd_count = 0;
  bool host_odd = false;
  unsettled_ = 0;
  for (int i = 0; i < kMaxPeers; ++i) {
    Peer& p = peers_[i];
    if (p.known && now_ms - p.seen_ms > stale_ms_) p = Peer{};  // left without a goodbye
    if (!p.known) {
      odd_ &= ~(1u << i);
      continue;
    }
    // Which parts differ now: the policy, and each player's entry (on one side only counts as differing).
    const bool pol = p.summary.policy != own.policy;
    uint64_t now_differs = 0;
    size_t a = 0, b = 0;
    const std::vector<Summary::Player>& mine = own.players;
    const std::vector<Summary::Player>& theirs = p.summary.players;
    while (a < mine.size() || b < theirs.size()) {
      if (b == theirs.size() || (a < mine.size() && mine[a].slot < theirs[b].slot)) {
        now_differs |= 1ull << (mine[a++].slot & 63);
      } else if (a == mine.size() || theirs[b].slot < mine[a].slot) {
        now_differs |= 1ull << (theirs[b++].slot & 63);
      } else {
        if (!(mine[a] == theirs[b])) now_differs |= 1ull << (mine[a].slot & 63);
        ++a;
        ++b;
      }
    }
    if (slot_owner) {  // only this machine's players and the peer's own count against the peer
      for (int s = 0; s < 64; ++s) {
        const int o = slot_owner[s];
        if (o >= 0 && o != i && o != self) now_differs &= ~(1ull << s);
      }
    }
    // Each difference has its own start: it ends only when that part is equal again.
    int32_t longest = 0;
    if (pol && !p.policy_differs) p.policy_since = now_ms;
    p.policy_differs = pol;
    if (pol) longest = now_ms - p.policy_since;
    for (int s = 0; s < 64; ++s) {
      const uint64_t bit = 1ull << s;
      if (!(now_differs & bit)) continue;
      if (!(p.differs & bit)) p.since[s] = now_ms;
      if (now_ms - p.since[s] > longest) longest = now_ms - p.since[s];
    }
    p.differs = now_differs;
    if (longest > unsettled_) unsettled_ = longest;
    if (!pol && now_differs == 0) {
      odd_ &= ~(1u << i);
      continue;
    }
    const int32_t join_grace = 3 * grace_ms_;
    if (now_ms - p.first_ms < join_grace || (joined_ && now_ms - joined_ms_ < join_grace)) continue;
    if (longest > grace_ms_) {
      odd_ |= 1u << i;
      ++odd_count;
      if (i == host_) host_odd = true;
    }
  }
  // Disagreeing with the host, or with two or more others (who is right can't be told): move stock.
  if (host_odd || odd_count >= 2) failed_ = true;
  return !failed_;
}

void Agreement::RoundStart() {
  failed_ = false;
  odd_ = 0;
  for (Peer& p : peers_) {  // differences are judged afresh from the round start
    p.policy_differs = false;
    p.differs = 0;
  }
}

// --- motion checks -------------------------------------------------------------------------------------------------
MotionLimits LimitsFor(const Profile& p, const GameLimits& game) {
  MotionLimits m;
  m.climb_speed = game.climb_speed > 0.0f ? game.climb_speed : game.base_speed;
  const float sprint = game.sprint_scale > 1.0f ? game.sprint_scale : 1.0f;
  switch (p.style) {
    case Style::kStock:
      m.max_horizontal = game.base_speed * sprint;
      m.max_rise = game.jump_speed;
      m.gravity = game.gravity;
      break;
    case Style::kCod4:
      m.max_horizontal = game.base_speed * (sprint > 1.5f ? sprint : 1.5f);
      m.max_rise = game.jump_speed;
      m.gravity = game.gravity;
      break;
    default:
      m.max_horizontal = p.max_velocity;
      m.max_rise = (p.flags & flag::kJumpAdds) ? p.jump_speed * 2.0f : p.jump_speed;
      m.gravity = p.gravity;
      break;
  }
  return m;
}

namespace {
constexpr float kUnbounded = 1e30f;
bool SampleOk(const MotionSample& s) {
  for (int i = 0; i < 3; ++i) {
    if (!Finite(s.origin[i]) || !Finite(s.velocity[i])) return false;
    if (s.origin[i] > MotionChecker::kWorldExtent || s.origin[i] < -MotionChecker::kWorldExtent) return false;
    if (s.velocity[i] > 1e6f || s.velocity[i] < -1e6f) return false;
  }
  return true;
}
float Horizontal(float dx, float dy) { return std::sqrt(dx * dx + dy * dy); }
}  // namespace

bool MotionChecker::Allow(int32_t now_ms) {
  if (ever_excused_ && now_ms - last_excuse_ >= 0 && now_ms - last_excuse_ < kExcuseGapMs) {
    flood_ = true;
    return false;
  }
  ever_excused_ = true;
  last_excuse_ = now_ms;
  return true;
}

bool MotionChecker::Excuse(int32_t now_ms) {
  if (!Allow(now_ms)) return false;
  excuse_at_ = now_ms;
  excuse_extra_ = kUnbounded;
  // A late excuse: the update just before it was flagged for the jump this event explains. Take that back.
  if (flagged_ && now_ms - flagged_at_ >= 0 && now_ms - flagged_at_ <= kLateExcuseMs) {
    score_ = score_ - flagged_score_;
    if (score_ < 0.0f) score_ = 0.0f;
    flagged_ = false;
    Restart(newest_);
    // Still open for the next update: which of the two the event explains can't be told, and both are real
    // events this machine saw (never more than one a second).
  }
  return true;
}

bool MotionChecker::ExcuseUpTo(int32_t now_ms, float extra_units) {
  if (!Finite(extra_units) || extra_units < 0.0f) extra_units = 0.0f;
  if (extra_units > 4096.0f) extra_units = 4096.0f;
  if (!Allow(now_ms)) return false;
  excuse_at_ = now_ms;
  excuse_extra_ = extra_units;
  return true;
}

void MotionChecker::Reset() {
  const MotionLimits keep = limits_;
  *this = MotionChecker(keep);
}

void MotionChecker::Restart(const MotionSample& s) {
  newest_ = s;
  ring_[0] = s;
  head_ = 0;
  count_ = 1;
}

uint32_t MotionChecker::Feed(const MotionSample& s) {
  uint32_t v = 0;
  if (flood_) {
    v |= violation::kExcuseFlood;
    flood_ = false;
  }
  if (!SampleOk(s)) {  // never recorded: the next good one is checked against the last good one
    v |= violation::kInvalid;
    for (uint32_t bit = v; bit; bit &= bit - 1) score_ = score_ + 1.0f;
    return v;
  }
  const int32_t gap = count_ > 0 ? s.time_ms - newest_.time_ms : 0;
  const bool open = excuse_extra_ >= 0.0f && s.time_ms - excuse_at_ >= 0 && s.time_ms - excuse_at_ <= kExcuseOpenMs;
  const float extra = open ? excuse_extra_ : 0.0f;
  if (excuse_extra_ >= 0.0f && (open || s.time_ms - excuse_at_ > kExcuseOpenMs)) excuse_extra_ = -1.0f;  // used up
  if (count_ == 0 || gap < -kClockResetMs || extra >= kUnbounded) {
    // The first update, a new clock, or a spawn this machine saw: start again here.
    Restart(s);
    flagged_ = false;
    if (v) score_ = score_ + 1.0f;
    return v;
  }
  if (gap < 0) return v;  // out of order (older): ignored, the next one is checked against newest_
  const float dt = static_cast<float>(gap) / 1000.0f;
  score_ = score_ - 0.5f * dt;
  if (score_ < 0.0f) score_ = 0.0f;
  // Arrival times stretch and bunch (a stall, then a burst): every distance bound allows the link's jitter.
  const float jt = static_cast<float>(jitter_ms_) / 1000.0f;
  const float hs = Horizontal(s.velocity[0], s.velocity[1]);
  if (hs > limits_.max_horizontal * 1.15f + 8.0f) v |= violation::kSpeed;
  if (s.velocity[2] > limits_.max_rise * 1.15f + 8.0f) v |= violation::kRise;
  // Every gap is checked over its whole length, a long silence too: going quiet buys no teleport.
  const float dist = Horizontal(s.origin[0] - newest_.origin[0], s.origin[1] - newest_.origin[1]);
  if (dist > limits_.max_horizontal * 1.25f * (dt + jt) + 16.0f + extra) v |= violation::kDistance;
  const float climb = s.origin[2] - newest_.origin[2];
  // A jump's rise, or climbing (ladders, stairs as steep as the distance covered), plus 18 of step and rounding.
  const float rise_bound = limits_.max_rise * (dt + jt);
  const float climb_bound = limits_.climb_speed * (dt + jt) + dist;
  if (climb > (rise_bound > climb_bound ? rise_bound : climb_bound) + 34.0f + extra) v |= violation::kClimb;
  newest_ = s;
  const MotionSample& last_kept = ring_[(head_ + count_ - 1) % kRing];
  if (extra > 0.0f) {
    Restart(s);  // a bounded excuse used: the 2 s windows start after the jump it explained
  } else if (s.time_ms - last_kept.time_ms >= kHistoryStepMs) {
    // The history: at most one sample per kHistoryStepMs, so 64 samples span 6.4 s at any update rate.
    if (count_ < kRing) {
      ring_[(head_ + count_) % kRing] = s;
      ++count_;
    } else {
      ring_[head_] = s;
      head_ = (head_ + 1) % kRing;
    }
  }
  // The sustained checks, against the newest history sample at least kWindowMs back and against the oldest one
  // (up to 6.4 s): the longer the span, the less the jitter at its two ends counts, so a hack 10 to 20 % over the
  // ceiling shows over the long span even on a jittery link.
  const MotionSample* spans[2] = {nullptr, nullptr};
  for (int k = count_ - 1; k >= 0; --k) {
    const MotionSample& old = ring_[(head_ + k) % kRing];
    if (s.time_ms - old.time_ms >= kWindowMs) {
      spans[0] = &old;
      break;
    }
  }
  if (spans[0] && &ring_[head_] != spans[0]) spans[1] = &ring_[head_];
  const float g = limits_.gravity > 1.0f ? limits_.gravity : 1.0f;
  const float apex = (limits_.max_rise * limits_.max_rise) / (2.0f * g);
  for (const MotionSample* old : spans) {
    if (!old) continue;
    const float t = static_cast<float>(s.time_ms - old->time_ms) / 1000.0f;
    const float wdist = Horizontal(s.origin[0] - old->origin[0], s.origin[1] - old->origin[1]);
    if (wdist > limits_.max_horizontal * (1.10f * t + jt) + 24.0f) v |= violation::kSustained;
    // Height over the span: one jump's apex at most, plus climbing (a ladder's speed, or stairs and ramps: over 2 s
    // and more no map climbs steeper than kSustainedSlope on average) and steps. Not the climbing and the distance
    // added up: that let a fly hack rise at 300 units a second while running.
    const float wclimb = s.origin[2] - old->origin[2];
    const float ladder = limits_.climb_speed * (1.10f * t + jt), stairs = kSustainedSlope * wdist;
    if (wclimb > apex + (ladder > stairs ? ladder : stairs) + 48.0f) v |= violation::kSustainedClimb;
  }
  // Each kind adds at most 1 per kHistoryStepMs, so the score means the same at 4 updates a second and at 120.
  float added = 0.0f;
  for (int k = 0; k < 8; ++k) {
    if (!(v & (1u << k))) continue;
    if (bit_seen_ & (1u << k) && s.time_ms - bit_at_[k] >= 0 && s.time_ms - bit_at_[k] < kHistoryStepMs) continue;
    bit_seen_ |= 1u << k;
    bit_at_[k] = s.time_ms;
    added = added + 1.0f;
  }
  score_ = score_ + added;
  if (v & (violation::kDistance | violation::kClimb)) {
    flagged_ = true;
    flagged_at_ = s.time_ms;
    flagged_score_ = added;
  } else {
    flagged_ = false;
  }
  return v;
}

int CommandClock::Allow(int asked_ms, int32_t now_ms) {
  if (asked_ms < 0) asked_ms = 0;
  if (!started_) {
    started_ = true;
    last_ = now_ms;
    credit_ = kBurstMs;
  }
  int32_t passed = now_ms - last_;
  if (passed < 0) passed = 0;
  last_ = now_ms;
  int64_t credit = static_cast<int64_t>(credit_) + passed;
  if (credit > kBurstMs) credit = kBurstMs;  // no saving up: a client can't idle and then move in one burst
  const int granted = asked_ms < credit ? asked_ms : static_cast<int>(credit);
  credit_ = static_cast<int32_t>(credit - granted);
  refused_ += asked_ms - granted;
  return granted;
}

namespace {
MotionLimits Stricter(const MotionLimits& a, const MotionLimits& b) {
  MotionLimits m = b;
  if (a.max_horizontal < m.max_horizontal) m.max_horizontal = a.max_horizontal;
  if (a.max_rise < m.max_rise) m.max_rise = a.max_rise;
  if (a.climb_speed < m.climb_speed) m.climb_speed = a.climb_speed;
  return m;
}
}  // namespace

MotionLimits Looser(const MotionLimits& a, const MotionLimits& b) {
  MotionLimits m = a;
  if (b.max_horizontal > m.max_horizontal) m.max_horizontal = b.max_horizontal;
  if (b.max_rise > m.max_rise) m.max_rise = b.max_rise;
  if (b.climb_speed > m.climb_speed) m.climb_speed = b.climb_speed;
  if (b.gravity < m.gravity) m.gravity = b.gravity;
  return m;
}

bool AllowsMore(const MotionLimits& from, const MotionLimits& to) {
  return to.max_horizontal > from.max_horizontal || to.max_rise > from.max_rise ||
         to.climb_speed > from.climb_speed || to.gravity < from.gravity;
}

PeerView::PeerView(const GameLimits& game) : game_(game), policy_(StockPolicy()) {
  for (Slot& s : slots_) UseLimits(s, LimitsOf(StockId()), StockId());
}

MotionLimits PeerView::LimitsOf(uint64_t id) const {
  const Profile* p = Find(policy_, id);
  return LimitsFor(p ? *p : Stock(false), game_);
}

void PeerView::UseLimits(Slot& s, const MotionLimits& m, uint64_t id) {
  const MotionLimits& cur = s.checker.Limits();
  if (m.max_horizontal != cur.max_horizontal || m.max_rise != cur.max_rise || m.gravity != cur.gravity ||
      m.climb_speed != cur.climb_speed)
    s.checker.SetLimits(m);
  s.limits_id = id;
}

void PeerView::SetHost(int peer) {
  if (host_set_ && peer != host_) frozen_ = true;  // a migration: the old host's rules until NewMatch
  host_ = peer;
  host_set_ = true;
}

void PeerView::SetOwner(int slot, int peer) {
  if (slot < 0 || slot >= kSlots) return;
  slots_[slot] = Slot{};  // a join: always afresh, also for a peer that left and came back
  slots_[slot].owner = peer;
  UseLimits(slots_[slot], LimitsOf(StockId()), StockId());
}

void PeerView::Leave(int slot) {
  if (slot < 0 || slot >= kSlots) return;
  slots_[slot] = Slot{};
  UseLimits(slots_[slot], LimitsOf(StockId()), StockId());
}

void PeerView::NewMatch(int host_peer) {
  host_ = host_peer;
  host_set_ = true;
  frozen_ = false;
  have_policy_ = false;
  for (Slot& s : slots_) {
    s.timeline.Clear();
    s.unknown_motion = false;
    s.switching = false;
    s.unchecked = false;
    s.have_held = false;
    s.await_spawn = false;
    s.spawn_seen = false;
    s.later = 0;
    s.checker.Reset();
    UseLimits(s, LimitsOf(StockId()), StockId());
  }
}

PlayerFacts PeerView::FactsOf(const Slot& s) const {
  PlayerFacts f = s.facts;
  f.team = s.team;
  f.assigned = s.assigned;
  return f;
}

uint32_t PeerView::SetPolicy(const Policy& p, int from_peer, int32_t now_ms) {
  if (from_peer != host_) return problem::kNotHost;
  if (frozen_) return problem::kHostMigrated;
  if (Validate(p) != nullptr) return problem::kInvalidPolicy;
  policy_ = p;
  have_policy_ = true;
  for (int i = 0; i < kSlots; ++i)
    if (slots_[i].owner >= 0) Reevaluate(i, now_ms);
  return 0;
}

uint32_t PeerView::SetFacts(int slot, const PlayerFacts& f, int from_peer, int32_t now_ms) {
  if (slot < 0 || slot >= kSlots) return problem::kBadSlot;
  Slot& s = slots_[slot];
  if (s.owner < 0 || from_peer != s.owner) return problem::kNotOwner;
  PlayerFacts mine;
  mine.requested = f.requested;
  mine.caps = f.caps;
  if (s.have_facts && now_ms - s.facts_at >= 0 && now_ms - s.facts_at < kFactsGapMs) {
    const bool same = mine.requested == s.facts.requested && mine.caps.protocol == s.facts.caps.protocol &&
                      mine.caps.styles == s.facts.caps.styles;
    s.waiting = mine;  // applied by Tick once the gap has passed: never dropped (the same facts again: nothing)
    s.have_waiting = !same;
    return problem::kTooSoon;
  }
  s.facts = mine;
  s.have_facts = true;
  s.have_waiting = false;
  s.facts_at = now_ms;
  Reevaluate(slot, now_ms);
  return 0;
}

void PeerView::SetTeam(int slot, uint8_t team, int32_t now_ms) {
  if (slot < 0 || slot >= kSlots || slots_[slot].team == team) return;
  slots_[slot].team = team;
  Reevaluate(slot, now_ms);
}

uint32_t PeerView::SetAssigned(int slot, uint64_t id, int from_peer, int32_t now_ms) {
  if (slot < 0 || slot >= kSlots) return problem::kBadSlot;
  if (from_peer != host_) return problem::kNotHost;
  if (frozen_) return problem::kHostMigrated;
  slots_[slot].assigned = id;
  Reevaluate(slot, now_ms);
  return 0;
}

uint32_t PeerView::OnFullRecord(int from_peer, const PlayerRecord& r, int32_t now_ms) {
  if (r.slot >= kSlots) return problem::kBadSlot;
  Slot& s = slots_[r.slot];
  if (s.owner < 0 || from_peer != s.owner) return problem::kNotOwner;
  if (!s.timeline.Known()) return OnRecord(from_peer, r, now_ms);  // a first look
  if (s.timeline.ByEpoch(r.epoch) == r.effective) return 0;        // already known: a refresh
  uint32_t out = 0;
  if (r.effective == Expected(r.slot) || r.effective == StockId()) {
    s.have_held = false;
    Take(r.slot, r, now_ms, &out, true);
    return out;
  }
  if (!s.have_held || s.held.epoch != r.epoch || s.held.effective != r.effective || !s.held_full) {
    s.held = r;
    s.have_held = true;
    s.held_full = true;
    s.held_until = now_ms + kHoldMs;
  }
  return out;
}

uint64_t PeerView::Expected(int slot) const {
  if (slot < 0 || slot >= kSlots || !slots_[slot].have_facts) return StockId();
  return Resolve(policy_, FactsOf(slots_[slot]));
}

uint64_t PeerView::Current(int slot) const {
  if (slot < 0 || slot >= kSlots || !slots_[slot].timeline.Known()) return StockId();
  return slots_[slot].timeline.Current();
}

// A record whose profile is now the expected one (or stock, always fine) goes into the timeline.
void PeerView::Take(int slot, const PlayerRecord& r, int32_t now_ms, uint32_t* out, bool restart) {
  Slot& s = slots_[slot];
  const bool first = !s.timeline.Known();
  bool gap = false;
  bool taken = true;
  if (restart && !first) {
    s.timeline.Reset(r.epoch, r.effective, r.from_ms);
  } else {
    taken = s.timeline.Apply(r.epoch, r.effective, r.from_ms, &gap);
  }
  if (gap) *out |= problem::kEpochGap;
  if (!taken) return;
  const MotionLimits now_l = s.checker.Limits();
  const MotionLimits new_l = LimitsOf(r.effective);
  const bool spawn_near = s.spawn_seen && now_ms - s.last_spawn >= 0 && now_ms - s.last_spawn <= kSpawnBeforeMs;
  s.await_spawn = false;
  s.unchecked = false;
  s.switching = false;
  if (first && r.effective != Expected(slot) && r.effective != StockId()) {
    // A first look that can't be checked: the stricter of what it says and what the policy gives now.
    UseLimits(s, Stricter(new_l, LimitsOf(Expected(slot))), kNoProfile);
    s.unchecked = true;
    s.unchecked_spawned = false;
  } else if (first) {
    UseLimits(s, new_l, r.effective);  // a first look that matches the policy: a late joiner sees a player mid-life
  } else if (spawn_near || !AllowsMore(now_l, new_l) || r.effective == StockId()) {
    // One that follows a spawn this machine saw, a stricter one, or the stock fallback (which every machine takes
    // at once): the looser of both while the updates in flight and the owner's own switch catch up.
    BeginSwitch(s, new_l, r.effective, now_ms);
  } else {
    // Looser without a spawn seen yet: the old limits stay, and a spawn within the grace starts the switch.
    s.await_spawn = true;
    s.await_until = now_ms + kSpawnGraceMs;
  }
  s.spawn_seen = false;
}

void PeerView::BeginSwitch(Slot& s, const MotionLimits& to, uint64_t id, int32_t now_ms) {
  UseLimits(s, Looser(s.checker.Limits(), to), kNoProfile);
  s.switching = true;
  s.switch_until = now_ms + kSwitchMs;
  s.switch_to = to;
  s.switch_id = id;
}

void PeerView::EndSwitch(Slot& s, int32_t now_ms) {
  if (!s.switching || now_ms - s.switch_until < 0) return;
  s.switching = false;
  UseLimits(s, s.switch_to, s.switch_id);
}

uint32_t PeerView::OnRecord(int from_peer, const PlayerRecord& r, int32_t now_ms) {
  if (r.slot >= kSlots) return problem::kBadSlot;
  Slot& s = slots_[r.slot];
  if (s.owner < 0 || from_peer != s.owner) return problem::kNotOwner;
  uint32_t out = 0;
  const bool first = !s.timeline.Known();
  if (first || r.effective == Expected(r.slot) || r.effective == StockId()) {
    if (s.have_held && s.held.epoch == r.epoch) s.have_held = false;
    Take(r.slot, r, now_ms, &out);
    return out;
  }
  // A duplicate of the epoch already taken is fine even when the policy moved on (the owner promotes at a spawn).
  if (s.timeline.ByEpoch(r.epoch) == r.effective) return 0;
  // Doesn't match (yet): held until the facts or policy it follows arrive, reported after kHoldMs.
  if (!s.have_held || s.held.epoch != r.epoch || s.held.effective != r.effective) {
    s.held = r;
    s.have_held = true;
    s.held_full = false;
    s.held_until = now_ms + kHoldMs;
  }
  return out;
}

void PeerView::Reevaluate(int slot, int32_t now_ms) {
  Slot& s = slots_[slot];
  facts_view_[slot] = FactsOf(s);
  if (s.have_held && s.held.effective == Expected(slot)) {
    s.have_held = false;
    Take(slot, s.held, now_ms, &s.later, s.held_full);
  }
  // A first look that the policy now explains (its facts came after the record): the epoch's own limits.
  if (s.unchecked && s.timeline.Known() && s.timeline.Current() == Expected(slot)) {
    s.unchecked = false;
    UseLimits(s, LimitsOf(s.timeline.Current()), s.timeline.Current());
  }
}

void PeerView::OnSpawn(int slot, int32_t now_ms) { Spawned(slot, now_ms, false); }

void PeerView::Spawned(int slot, int32_t now_ms, bool round_start) {
  if (slot < 0 || slot >= kSlots) return;
  Slot& s = slots_[slot];
  // An unexplained first look: the owner had to promote what the policy gives at this spawn.
  if (s.unchecked && !s.unchecked_spawned && (round_start || policy_.timing == Timing::kAtSpawn)) {
    s.unchecked_spawned = true;
    s.unchecked_from = now_ms;
  }
  s.spawn_seen = true;
  s.last_spawn = now_ms;
  if (s.await_spawn && now_ms - s.await_until <= 0) {  // the spawn came just after the record
    s.await_spawn = false;
    BeginSwitch(s, LimitsOf(s.timeline.Current()), s.timeline.Current(), now_ms);
    s.spawn_seen = false;
  }
  s.checker.Excuse(now_ms);
}

void PeerView::OnRoundStart(int32_t now_ms) {
  for (int i = 0; i < kSlots; ++i)
    if (slots_[i].owner >= 0) Spawned(i, now_ms, true);
}

bool PeerView::Excuse(int slot, int32_t now_ms) {
  return slot >= 0 && slot < kSlots && slots_[slot].checker.Excuse(now_ms);
}

bool PeerView::ExcuseUpTo(int slot, int32_t now_ms, float extra_units) {
  return slot >= 0 && slot < kSlots && slots_[slot].checker.ExcuseUpTo(now_ms, extra_units);
}

void PeerView::SetJitterMs(int slot, int32_t ms) {
  if (slot >= 0 && slot < kSlots) slots_[slot].checker.SetJitterMs(ms);
}

uint32_t PeerView::OnMotion(int slot, const MotionSample& sample) {
  if (slot < 0 || slot >= kSlots || slots_[slot].owner < 0) return 0;
  Slot& s = slots_[slot];
  if (!s.timeline.Known() || s.unchecked) {
    if (!s.unknown_motion) {
      s.unknown_motion = true;
      s.unknown_since = sample.time_ms;
    }
    if (sample.time_ms - s.unknown_since < kHoldMs) return 0;  // not yet: the record may be in flight
  } else {
    s.unknown_motion = false;
  }
  EndSwitch(s, sample.time_ms);
  return s.checker.Feed(sample);
}

int PeerView::Tick(int32_t now_ms, uint32_t* out) {
  int n = 0;
  for (int i = 0; i < kSlots; ++i) {
    Slot& s = slots_[i];
    if (s.have_waiting && now_ms - s.facts_at >= kFactsGapMs) {
      s.facts = s.waiting;
      s.have_waiting = false;
      s.facts_at = now_ms;
      Reevaluate(i, now_ms);
    }
    // A held record waits while facts are waiting too: they may be what explains it (they arrived within 5 s of the
    // last ones here, so they apply later here than at the owner).
    if (s.have_held && !s.have_waiting && now_ms - s.held_until >= 0) {
      s.have_held = false;
      s.later |= problem::kWrongProfile;  // never applied; the limits stay those of the player's epoch
    }
    if (s.await_spawn && now_ms - s.await_until > 0) {
      s.await_spawn = false;
      s.later |= problem::kChangeWithoutSpawn;  // the stricter of both until the next epoch
      UseLimits(s, Stricter(s.checker.Limits(), LimitsOf(s.timeline.Current())), kNoProfile);
    }
    if (s.unchecked && s.unchecked_spawned && s.have_facts && have_policy_ && !s.have_waiting &&
        now_ms - s.unchecked_from >= kHoldMs) {
      s.unchecked = false;  // still unexplained: reported once, the stricter limits stay
      s.later |= problem::kWrongProfile;
    }
    EndSwitch(s, now_ms);
    out[i] = s.later;
    s.later = 0;
    if (out[i]) ++n;
  }
  return n;
}

bool PeerView::Settled(int slot, uint8_t epoch, uint64_t effective) const {
  if (slot < 0 || slot >= kSlots) return false;
  const Slot& s = slots_[slot];
  return s.timeline.Known() && s.timeline.Epoch() == epoch && s.timeline.Current() == effective && !s.unchecked &&
         !s.await_spawn;
}

const MotionChecker* PeerView::Checker(int slot) const {
  return slot >= 0 && slot < kSlots ? &slots_[slot].checker : nullptr;
}

const Timeline* PeerView::TimelineOf(int slot) const {
  return slot >= 0 && slot < kSlots ? &slots_[slot].timeline : nullptr;
}

// --- velocity kernel -------------------------------------------------------------------------------------------------
namespace {
float Dot(const float v[3], const float d[3]) { return (v[0] * d[0] + v[1] * d[1]) + v[2] * d[2]; }
void AddScaled(float v[3], const float d[3], float s) {
  v[0] = v[0] + s * d[0];
  v[1] = v[1] + s * d[1];
  v[2] = v[2] + s * d[2];
}
}  // namespace

KernelResult StepVelocity(const Profile& p, const KernelInput& input, KernelState* st) {
  KernelResult r;
  if (!KernelStyle(p.style)) return r;
  float* v = st->velocity;
  for (int i = 0; i < 3; ++i) {
    if (!Finite(v[i])) v[i] = 0.0f;
    if (v[i] > kHardSpeed) v[i] = kHardSpeed;
    if (v[i] < -kHardSpeed) v[i] = -kHardSpeed;
  }
  KernelInput in = input;
  in.wish_dir[2] = 0.0f;  // only the horizontal part: a tilted input never lifts the player
  bool dir_ok = Finite(in.wish_dir[0]) && Finite(in.wish_dir[1]);
  if (!dir_ok || Dot(in.wish_dir, in.wish_dir) > 1.01f) in.wish_dir[0] = in.wish_dir[1] = in.wish_dir[2] = 0.0f;
  if (in.msec > kMaxStepMs) in.msec = kMaxStepMs;
  const float dt = static_cast<float>(in.msec) / 1000.0f;
  float wish = Finite(in.wish_speed) ? in.wish_speed : 0.0f;
  if (wish > p.max_speed) wish = p.max_speed;
  if (wish < 0.0f) wish = 0.0f;
  if (in.crouched && p.crouch_scale > 0.0f) wish = wish * p.crouch_scale;

  // The cooldown runs down with real step time, so a flood of short commands doesn't shorten it.
  st->jump_wait_ms = st->jump_wait_ms > in.msec ? static_cast<uint16_t>(st->jump_wait_ms - in.msec) : 0;
  // Jump first: a jump on the landing step leaves the ground before friction (Quake's bunny hop). Not on a 0 ms
  // step, not while already rising fast, not during the cooldown.
  if (st->on_ground && in.jump && (!st->jump_held || (p.flags & flag::kAutoBhop)) && in.msec > 0 &&
      v[2] <= kRisingSpeed && st->jump_wait_ms == 0) {
    v[2] = (p.flags & flag::kJumpAdds) ? v[2] + p.jump_speed : p.jump_speed;
    st->on_ground = false;
    r.jumped = true;
    if (p.jump_cooldown_ms != kGameJumpCooldown) st->jump_wait_ms = p.jump_cooldown_ms;
  }
  st->jump_held = in.jump;

  if (st->on_ground) {
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1]);
    if (speed < 1.0f) {
      v[0] = 0.0f;
      v[1] = 0.0f;
    } else {
      const float control = speed < p.stop_speed ? p.stop_speed : speed;
      float drop = (control * p.friction) * dt;
      if (in.near_edge) drop = drop * p.edge_friction;
      float kept = speed - drop;
      if (kept < 0.0f) kept = 0.0f;
      const float scale = kept / speed;
      v[0] = v[0] * scale;
      v[1] = v[1] * scale;
      v[2] = v[2] * scale;
    }
    const float add = wish - Dot(v, in.wish_dir);
    if (add > 0.0f) {
      float accel = (p.accelerate * dt) * wish;
      if (accel > add) accel = add;
      AddScaled(v, in.wish_dir, accel);
    }
  } else {
    float capped = wish;
    if (p.air_wish_cap > 0.0f && capped > p.air_wish_cap) capped = p.air_wish_cap;
    const float add = capped - Dot(v, in.wish_dir);
    if (add > 0.0f) {
      float accel = (p.air_accelerate * dt) * wish;  // the full wish speed: air strafing's gain
      if (accel > add) accel = add;
      AddScaled(v, in.wish_dir, accel);
    }
  }

  if (p.max_velocity > 0.0f) {
    const float hs = std::sqrt(v[0] * v[0] + v[1] * v[1]);
    if (hs > p.max_velocity) {
      const float scale = p.max_velocity / hs;
      v[0] = v[0] * scale;
      v[1] = v[1] * scale;
    }
  }
  if (v[2] > kHardSpeed) v[2] = kHardSpeed;
  if (v[2] < -kHardSpeed) v[2] = -kHardSpeed;
  return r;
}

float GravityEnd(float velocity_z, float gravity, uint16_t msec) {
  return velocity_z - gravity * (static_cast<float>(msec) / 1000.0f);
}

float SnapToUnit(float v) {
  if (!(std::fabs(v) < 8388608.0f)) return v;  // 2^23 and up are whole already (and NaN stays NaN)
  const float f = std::floor(v);
  const float diff = v - f;  // exact below 2^23
  if (diff > 0.5f) return f + 1.0f;
  if (diff < 0.5f) return f;
  return std::fmod(f, 2.0f) == 0.0f ? f : f + 1.0f;  // halves to even
}

namespace {
// Six QuakeWorld steps and two gravity steps from the test vectors whose results a fused build gets wrong
// (found by building the test with clang -ffp-contract=fast; floats as their bits).
struct CheckCase {
  uint32_t s[3];
  bool ground, held;
  uint32_t dir[2], wish;
  bool jump, crouch;
  uint16_t msec;
  uint32_t out[3];
};
constexpr CheckCase kCheckCases[] = {
    {{0x44574754, 0x43c14f30, 0}, true, true, {0xbe5c5399, 0xbf7a0108}, 0x43826582, true, false, 37,
     {0x44323a19, 0x436b2a6c, 0}},
    {{0xc28b3020, 0xc397d1b8, 0}, false, false, {0x3f5fbe28, 0x3ef8cc64}, 0x432dbe5d, false, false, 37,
     {0xc1568ba0, 0xc3883336, 0}},
    {{0xc43b86ba, 0x4411f5ec, 0}, true, false, {0x3f5ea2e1, 0x3efcbce4}, 0x4303a362, false, false, 23,
     {0xc423b0ee, 0x440844c5, 0}},
    {{0x443036b4, 0xc12e3dc0, 0xc3d3bde2}, true, true, {0xbf1abe33, 0x3f4bf011}, 0x428db7c6, false, true, 46,
     {0x440add5e, 0x4188a3d8, 0xc3acc800}},
    {{0xc389c1ac, 0x4453647e, 0x41a93020}, false, false, {0x3ed790d2, 0xbf683450}, 0x43a474cf, false, false, 41,
     {0xc35c463c, 0x4435a430, 0x41a93020}},
    {{0xc37050a8, 0xc3dfdc49, 0}, true, false, {0x3f4de896, 0xbf181c58}, 0x43895da2, false, false, 28,
     {0xc31786de, 0xc3dda44e, 0}},
};
float AsFloat(uint32_t u) {
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
uint32_t AsBits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
}  // namespace

bool ArithmeticCheck() {
  const Profile qw = QuakeWorld();
  for (const CheckCase& c : kCheckCases) {
    KernelState st;
    for (int i = 0; i < 3; ++i) st.velocity[i] = AsFloat(c.s[i]);
    st.on_ground = c.ground;
    st.jump_held = c.held;
    KernelInput in;
    in.wish_dir[0] = AsFloat(c.dir[0]);
    in.wish_dir[1] = AsFloat(c.dir[1]);
    in.wish_speed = AsFloat(c.wish);
    in.jump = c.jump;
    in.crouched = c.crouch;
    in.msec = c.msec;
    StepVelocity(qw, in, &st);
    for (int i = 0; i < 3; ++i)
      if (AsBits(st.velocity[i]) != c.out[i]) return false;
  }
  return AsBits(GravityEnd(AsFloat(0xc03fffff), 800.0f, 15)) == 0xc1700000 &&
         AsBits(GravityEnd(AsFloat(0xbf800000), 800.0f, 19)) == 0xc181999a;
}

}  // namespace movesync
