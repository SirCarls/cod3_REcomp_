// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07: the arithmetic of the game's world view volume and
// its cell and portal walk, ported operation for operation, for the native world pass (world_pass.cpp).
//
// What each part is (campaign address; cod3mp's twin in brackets, the same instructions and constant values):
//   SinCos4     0x820A44C8 [0x820B3920]  four-lane sine and cosine (VMX): lanes 0 and 2 get +3*pi/2, 1 and 3 get +0;
//                                        x' = -|x| / (2 pi), t = ceil(x') - x', p = |t - 1/2| - 1/4, then an odd
//                                        polynomial in p (coefficients 2pi, -41.34, 81.60, -76.57, 39.71). So lane 0
//                                        is sin(a) and lane 1 is cos(a) for the same a.
//   SideNormals 0x82426858 [0x8243DFC8]  R_SetupFrustum: a = fov_x * pi/360 (the constant 0.0087266462), (s, c) =
//                                        SinCos4(a); plane 0 = fma(left, c, fwd*s), plane 1 = fma(-c, left, fwd*s);
//                                        the same with fov_y and up for planes 2 and 3; d = fma(o.x, n.x, fma(n.z,
//                                        o.z, n.y*o.y)).
//   WalkPlanes  0x8241C478 [cod3mp: called by 0x824394F0] the walk's copy: 32-byte entries, d - 0.005, and the box-corner
//                                        bytes (0x0C / 0 from the sign of n.x's bits, 0x10 / 4 for y, 0x14 / 8 for z).
//   Dot3        vmsum3fp128 as the console adds it (game/console_math.h).
//   PortalOut   0x82419F50 [0x82431EC8]  a portal is out when, for some plane, no corner has dot(v, n) > d.
//   ClipByPlane 0x82419D58 [called by 0x824398D8]Sutherland-Hodgman with +/-0.005 on-plane band; the cut point is
//                                        fma(next - this, f, this) per axis, f = dist / (dist - next_dist); the
//                                        output stops at the 32nd vertex only right after a cut point (as the game).
//   PortalPlanes 0x8241C208 [called by 0x824398D8]per edge n = (v[i+1] - o) x (v[i] - o), scaled by the game's fast
//                                        inverse square root (0x5F3759DF, one Newton step: FastInvSqrt), kept if n.n >= 1e-6,
//                                        d = dot(n, o) - 0.005.
//   ClipPortal  0x82421890 [0x824398D8]  clip the portal's corners by the portal it was entered through, then: when
//                                        portal.d - dot(o, portal.n) < 1 the parent's planes as they are; otherwise
//                                        by the far plane (when set) and each parent plane, and new planes from what
//                                        is left.
//
// Rounding: every step rounds to float where the console's code does (fmuls, fsubs, vmulfp, vaddfp), and fmadds /
// fnmsubs are one fused operation rounded once, as the recompiled code computes them
// (game/console_math.h). This file needs contraction off (below) so the compiler adds no fusing of its own. Denormals: the console's
// vector unit flushes them; the values here are world coordinates and unit normals, so none occur.
//
// Nothing here reads or writes guest memory: the callers pass plain host values. COD3_WORLD_PASS_HOST_TEST builds it
// alone (the host test, worldpass_test.cpp).

#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "game/console_math.h"

#if defined(__clang__)
#pragma clang fp contract(off)
#endif

namespace cod3::worldpass {

struct Vec4 {
  float x = 0, y = 0, z = 0, w = 0;
};

// The walk's plane: 0x8241C478's and 0x8241C208's 32-byte entry (normal, distance already less 0.005, and the three
// box-corner byte offsets, kept for completeness: the walk itself reads only the normal and the distance).
struct Plane {
  float n[3] = {0, 0, 0};
  float d = 0;
  uint8_t corner[3] = {0, 0, 0};
};

constexpr float kOnPlane = 0.005f;         // 0x8207C76C (cod3mp the same value); -0.005 at 0x8207C7BC
constexpr float kKeepNormal = 9.99999997e-07f;  // 0x826A1EF4: 1e-6
constexpr float kHalf = 0.5f;              // 0x82062720
constexpr float kThreeHalves = 1.5f;       // 0x826A250C
constexpr float kNearPortal = 1.0f;        // 0x82421890's "closer than 1 unit": the parent's planes as they are
constexpr float kDegreesToHalfRadians = 0.008726646192371845f;  // 0x8207C7B0: pi / 360
constexpr int kMaxClipped = 32;            // 0x82419D58 stops after its 32nd vertex (right after a cut point)
constexpr int kMaxCorners = 35;            // its stack arrays: 36 distances and sides (one wraps); more never comes

inline float Fmadds(float a, float b, float c) {  // fmadds a*b + c
  return ConsoleSingle::MultiplyAdd(a, b, c);
}
inline float Fnmsubs(float a, float b, float c) {  // fnmsubs -(a*b - c)
  return ConsoleSingle::NegativeMultiplySubtract(a, b, c);
}
constexpr uint32_t Bits(float f) { return std::bit_cast<uint32_t>(f); }
constexpr float Float(uint32_t b) { return std::bit_cast<float>(b); }

// vmsum3fp128. The console's adder never rounds in between (rex::ppc::XenonDotProduct).
inline float Dot3(const float* a, const float* b) { return ConsoleVector::Dot3(a, b); }
inline float Dot3(const Vec4& a, const float* n) {
  const float v[3] = {a.x, a.y, a.z};
  return Dot3(v, n);
}

// 0x820A44C8: lanes (a + 3pi/2, a, a + 3pi/2, a) through the game's periodic polynomial; out[0] = sin a, out[1] =
// cos a. Each step is one VMX operation on all four lanes; only lanes 0 and 1 are used.
inline void SinCos(float a, float& sin_a, float& cos_a) {
  constexpr float kOffset0 = 4.71238804f;  // 0x8207CAB0 (cod3mp 0x8208577C): 3pi/2
  constexpr float kInvTwoPi = Float(0x3E22F983u), kHalfTurn = 0.5f, kQuarter = 0.25f;
  constexpr float k1 = Float(0x40C90FDAu), k3 = Float(0xC2255DE0u), k5 = Float(0x42A33457u),
                  k7 = Float(0xC2992661u), k9 = Float(0x421ED7B7u);
  float out[2];
  const float lane_in[2] = {a + kOffset0, a + 0.0f};
  for (int i = 0; i < 2; ++i) {
    const float minus_abs = Float(Bits(lane_in[i]) | 0x80000000u);  // vandc then vxor with the sign mask
    const float turns = minus_abs * kInvTwoPi;                        // vmulfp
    const float up = std::ceil(turns);                                // vrfip
    const float frac = up - turns;                                    // vsubfp
    const float centered = frac - kHalfTurn;                          // vsubfp
    const float p = Float(Bits(centered) & 0x7FFFFFFFu) - kQuarter;   // vandc (|.|), vsubfp
    const float p2 = p * p, p4 = p2 * p2, p3 = p * p2, p5 = p * p4, p7 = p3 * p4, p9 = p5 * p4;
    const float t9 = p9 * k9;
    const float t7 = ConsoleLane::MultiplyAdd(p7, k7, t9);  // vmaddfp
    const float t5 = ConsoleLane::MultiplyAdd(p5, k5, t7);
    const float t3 = ConsoleLane::MultiplyAdd(p3, k3, t5);
    out[i] = ConsoleLane::MultiplyAdd(p, k1, t3);
  }
  sin_a = out[0];
  cos_a = out[1];
}

// The camera as R_SetupFrustum reads it from tr: origin (+0x10), forward / left / up (+0x1C, +0x28, +0x34).
struct Camera {
  float origin[3];
  float axis[3][3];  // 0 forward, 1 left, 2 up
};

// 0x82426858 then 0x8241C478: the four side planes the walk starts with, for fov_x / fov_y in degrees.
inline std::array<Plane, 4> SidePlanes(const Camera& c, float fov_x, float fov_y) {
  std::array<Plane, 4> p{};
  const float* f = c.axis[0];
  for (int pair = 0; pair < 2; ++pair) {
    const float* side = c.axis[1 + pair];
    float s, co;
    SinCos((pair == 0 ? fov_x : fov_y) * kDegreesToHalfRadians, s, co);
    const float fs[3] = {f[0] * s, f[1] * s, f[2] * s};  // fmuls
    for (int k = 0; k < 3; ++k) {
      p[2 * pair].n[k] = Fmadds(side[k], co, fs[k]);
      p[2 * pair + 1].n[k] = Fmadds(-co, side[k], fs[k]);
    }
  }
  for (Plane& q : p) {
    const float* o = c.origin;
    const float d = Fmadds(o[0], q.n[0], Fmadds(q.n[2], o[2], q.n[1] * o[1]));
    q.d = d - kOnPlane;  // 0x8241C478
    q.corner[0] = static_cast<int32_t>(Bits(q.n[0])) < 1 ? 0x00 : 0x0C;
    q.corner[1] = static_cast<int32_t>(Bits(q.n[1])) < 1 ? 0x04 : 0x10;
    q.corner[2] = static_cast<int32_t>(Bits(q.n[2])) < 1 ? 0x08 : 0x14;
  }
  return p;
}

// 0x82419F50
inline bool PortalOut(const Vec4* corners, int count, const Plane* planes, int plane_count) {
  for (int k = 0; k < plane_count; ++k) {
    bool any_inside = false;
    for (int i = 0; i < count && !any_inside; ++i) any_inside = planes[k].d < Dot3(corners[i], planes[k].n);
    if (!any_inside) return true;
  }
  return false;
}

// A polygon of the walk: at most kMaxClipped vertices plus the cut points the game can still add past it.
struct Polygon {
  std::array<Vec4, 2 * kMaxCorners + 2> v{};
  int count = 0;
};

// 0x82419D58: clip `in` by (n, d); false when nothing is in front (the game's count 0).
inline bool ClipByPlane(const Polygon& in, const float n[3], float d, Polygon& out) {
  const int count = in.count;
  if (count <= 0 || count > kMaxCorners) return false;
  float dist[kMaxCorners + 1];
  int side[kMaxCorners + 1];
  int front = 0, back = 0;
  for (int i = 0; i < count; ++i) {
    dist[i] = Dot3(in.v[i], n) - d;  // fsubs
    side[i] = 2;
    if (dist[i] < -kOnPlane) {
      side[i] = 1, ++back;
    } else if (kOnPlane < dist[i]) {
      side[i] = 0, ++front;
    }
  }
  if (front == 0) return false;
  if (back == 0) {
    out = in;
    return true;
  }
  dist[count] = dist[0];
  side[count] = side[0];
  int made = 0;
  for (int i = 0; i < count; ++i) {
    const Vec4& p = in.v[i];
    if (side[i] == 2) {
      out.v[made++] = p;
      continue;
    }
    if (side[i] == 0) out.v[made++] = p;
    if (side[i + 1] == 2 || side[i + 1] == side[i]) continue;
    const Vec4& q = in.v[(i + 1) % count];
    const float f = dist[i] / (dist[i] - dist[i + 1]);  // fsubs, fdivs
    Vec4 cut = p;
    cut.x = Fmadds(q.x - p.x, f, p.x);
    cut.y = Fmadds(q.y - p.y, f, p.y);
    cut.z = Fmadds(q.z - p.z, f, p.z);
    out.v[made++] = cut;
    if (made == kMaxClipped) break;
  }
  out.count = made;
  return true;
}

// The game's reciprocal square root in 0x8241C208: one Newton step from the integer guess.
inline float FastInvSqrt(float x) {
  const int32_t bits = static_cast<int32_t>(Bits(x));
  const float y = Float(static_cast<uint32_t>(0x5F3759DF - (bits >> 1)));  // lis 24375, ori 23007
  const float half = x * kHalf;      // fmuls
  const float y2 = y * y;            // fmuls
  const float t = Fnmsubs(y2, half, kThreeHalves);
  return t * y;                      // fmuls
}

// 0x8241C208: the planes through the camera and each edge of the clipped portal.
inline int PortalPlanes(const Polygon& poly, const float o[3], Plane* out) {
  const int count = poly.count;
  int made = 0;
  for (int i = 0; i < count; ++i) {
    const Vec4& a4 = poly.v[(i + 1) % count];
    const Vec4& b4 = poly.v[i];
    const float a[3] = {a4.x - o[0], a4.y - o[1], a4.z - o[2]};  // vsubfp
    const float b[3] = {b4.x - o[0], b4.y - o[1], b4.z - o[2]};
    // vpermwi 99 is (y, z, x): diff = a * yzx(b) - yzx(a) * b, then yzx(diff), which is a x b
    const float diff[3] = {a[0] * b[1] - a[1] * b[0], a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2]};
    float n[3] = {diff[1], diff[2], diff[0]};
    const float scale = FastInvSqrt(Dot3(n, n));
    for (float& c : n) c = c * scale;  // vmulfp
    if (!(kKeepNormal <= Dot3(n, n))) continue;
    Plane& p = out[made++];
    for (int k = 0; k < 3; ++k) p.n[k] = n[k];
    p.d = Dot3(n, o) - kOnPlane;
    p.corner[0] = static_cast<int32_t>(Bits(n[0])) < 1 ? 0x00 : 0x0C;
    p.corner[1] = static_cast<int32_t>(Bits(n[1])) < 1 ? 0x04 : 0x10;
    p.corner[2] = static_cast<int32_t>(Bits(n[2])) < 1 ? 0x08 : 0x14;
  }
  return made;
}

// 0x82421890: the planes the walk goes on with through `portal_corners`, entered through `entry` (n, d), inside
// the parent's planes; 0 planes means the portal is not seen. `far` may be null (no far plane this view).
inline int ClipPortal(const Polygon& portal_corners, const float portal_n[3], float portal_d, const Plane& entry,
                      const Plane* far, const Plane* parent, int parent_count, const float o[3], Plane* out) {
  Polygon a, b;
  if (!ClipByPlane(portal_corners, entry.n, entry.d, a) || a.count == 0) return 0;
  if (portal_d - Dot3(o, portal_n) < kNearPortal) {
    for (int k = 0; k < parent_count; ++k) out[k] = parent[k];
    return parent_count;
  }
  Polygon* cur = &a;
  Polygon* next = &b;
  if (far) {
    if (!ClipByPlane(*cur, far->n, far->d, *next) || next->count == 0) return 0;
    std::swap(cur, next);
  }
  for (int k = 0; k < parent_count; ++k) {
    if (!ClipByPlane(*cur, parent[k].n, parent[k].d, *next) || next->count == 0) return 0;
    std::swap(cur, next);
  }
  return PortalPlanes(*cur, o, out);
}

}  // namespace cod3::worldpass
