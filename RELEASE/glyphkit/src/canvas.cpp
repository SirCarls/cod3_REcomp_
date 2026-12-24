// glyphkit - the Canvas's shapes and the rasterizer that turns them into pixels. [glyph-suite] 2026-12-01
//
// Each shape is a signed distance in design units (negative inside). A pixel's coverage of a shape is
// clamp(0.5 - distance * px, 0, 1), sampled at the pixel's center: the edge is anti-aliased over exactly one output
// pixel at any size, and nothing is drawn at one size and scaled to another. Consecutive shapes of one paint form a
// group whose coverage is the largest of its shapes' (their union); each group is painted once, in order, with
// "over" blending in premultiplied RGBA.

#include "raster.h"

#include <algorithm>
#include <cmath>

namespace glyphkit {

float Canvas::Stroke(float units, float min_px) const { return std::max(units, min_px / ctx_.px); }
float Canvas::ShadowOffset() const { return std::max(0.04f, 1.0f / ctx_.px); }

void Canvas::Add(Shape s) {
  s.brk = break_next_;
  break_next_ = false;
  shapes_.push_back(std::move(s));
}

void Canvas::Circle(float cx, float cy, float r, Paint p) { Add({Op::kCircle, p, false, {cx, cy, r}, {}}); }
void Canvas::Ring(float cx, float cy, float r, float thick, Paint p) {
  Add({Op::kRingCircle, p, false, {cx, cy, r, thick * 0.5f}, {}});
}
void Canvas::Box(float x0, float y0, float x1, float y1, float round, Paint p) {
  Add({Op::kBox, p, false, {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1), round}, {}});
}
void Canvas::BoxRing(float x0, float y0, float x1, float y1, float round, float thick, Paint p) {
  Add({Op::kRingBox, p, false,
       {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1), round, thick}, {}});
}
void Canvas::Line(float ax, float ay, float bx, float by, float thick, Paint p) {
  Add({Op::kCapsule, p, false, {ax, ay, bx, by, thick * 0.5f}, {}});
}
void Canvas::Polygon(const std::vector<float>& xy, Paint p) {
  if (xy.size() < 6) return;
  Add({Op::kPolygon, p, false, {}, xy});
}
void Canvas::PolygonRing(const std::vector<float>& xy, float thick, Paint p) {
  if (xy.size() < 6) return;
  Add({Op::kRingPolygon, p, false, {thick * 0.5f}, xy});
}
void Canvas::Arc(float cx, float cy, float r, float a0, float a1, float thick, Paint p) {
  if (a1 < a0) std::swap(a0, a1);
  Add({Op::kArc, p, false, {cx, cy, r, a0, a1, thick * 0.5f}, {}});
}
void Canvas::Triangle(float ax, float ay, float bx, float by, float cx, float cy, Paint p) {
  Polygon({ax, ay, bx, by, cx, cy}, p);
}

namespace {

constexpr float kTwoPi = 6.28318530717959f;

float Len(float x, float y) { return std::sqrt(x * x + y * y); }

float SdBox(float x, float y, const float* a) {
  const float hx = (a[2] - a[0]) * 0.5f, hy = (a[3] - a[1]) * 0.5f;
  const float r = std::clamp(a[4], 0.0f, std::min(hx, hy));
  const float qx = std::fabs(x - (a[0] + hx)) - (hx - r), qy = std::fabs(y - (a[1] + hy)) - (hy - r);
  return Len(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}

float SdSegment(float x, float y, float ax, float ay, float bx, float by) {
  const float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
  const float dd = dx * dx + dy * dy;
  const float t = dd > 0.0f ? std::clamp((px * dx + py * dy) / dd, 0.0f, 1.0f) : 0.0f;
  return Len(px - dx * t, py - dy * t);
}

// A polygon's signed distance; the inside test counts crossings, so either winding works.
float SdPolygon(float x, float y, const std::vector<float>& v) {
  const size_t n = v.size() / 2;
  float d = 1e30f;
  bool inside = false;
  for (size_t i = 0, j = n - 1; i < n; j = i++) {
    const float xi = v[2 * i], yi = v[2 * i + 1], xj = v[2 * j], yj = v[2 * j + 1];
    d = std::min(d, SdSegment(x, y, xj, yj, xi, yi));
    if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) inside = !inside;
  }
  return inside ? -d : d;
}

float SdArc(float x, float y, const float* a) {
  const float cx = a[0], cy = a[1], r = a[2], half = a[5];
  float span = a[4] - a[3];
  const float dx = x - cx, dy = y - cy;
  if (span >= kTwoPi) return std::fabs(Len(dx, dy) - r) - half;
  float a0 = std::fmod(a[3], kTwoPi);
  if (a0 < 0.0f) a0 += kTwoPi;
  float ang = std::atan2(dy, dx);
  if (ang < 0.0f) ang += kTwoPi;
  float t = ang - a0;
  if (t < 0.0f) t += kTwoPi;
  if (t <= span) return std::fabs(Len(dx, dy) - r) - half;
  const float e0x = cx + r * std::cos(a[3]), e0y = cy + r * std::sin(a[3]);
  const float e1x = cx + r * std::cos(a[4]), e1y = cy + r * std::sin(a[4]);
  return std::min(Len(x - e0x, y - e0y), Len(x - e1x, y - e1y)) - half;
}

float Distance(const Shape& s, float x, float y) {
  const float* a = s.a;
  switch (s.op) {
    case Op::kCircle: return Len(x - a[0], y - a[1]) - a[2];
    case Op::kRingCircle: return std::fabs(Len(x - a[0], y - a[1]) - a[2]) - a[3];
    case Op::kBox: return SdBox(x, y, a);
    case Op::kRingBox: {  // the band between the box's edge and `thick` inside it
      const float half = a[5] * 0.5f;
      return std::fabs(SdBox(x, y, a) + half) - half;
    }
    case Op::kCapsule: return SdSegment(x, y, a[0], a[1], a[2], a[3]) - a[4];
    case Op::kPolygon: return SdPolygon(x, y, s.pts);
    case Op::kRingPolygon: return std::fabs(SdPolygon(x, y, s.pts)) - a[0];
    case Op::kArc: return SdArc(x, y, a);
  }
  return 1e30f;
}

// The shape's bounds in design units (x0, y0, x1, y1), before the one-pixel edge.
void Bounds(const Shape& s, float* b) {
  const float* a = s.a;
  switch (s.op) {
    case Op::kCircle: b[0] = a[0] - a[2], b[1] = a[1] - a[2], b[2] = a[0] + a[2], b[3] = a[1] + a[2]; return;
    case Op::kRingCircle:
      b[0] = a[0] - a[2] - a[3], b[1] = a[1] - a[2] - a[3], b[2] = a[0] + a[2] + a[3], b[3] = a[1] + a[2] + a[3];
      return;
    case Op::kArc:
      b[0] = a[0] - a[2] - a[5], b[1] = a[1] - a[2] - a[5], b[2] = a[0] + a[2] + a[5], b[3] = a[1] + a[2] + a[5];
      return;
    case Op::kBox:
    case Op::kRingBox: b[0] = a[0], b[1] = a[1], b[2] = a[2], b[3] = a[3]; return;
    case Op::kCapsule:
      b[0] = std::min(a[0], a[2]) - a[4], b[1] = std::min(a[1], a[3]) - a[4];
      b[2] = std::max(a[0], a[2]) + a[4], b[3] = std::max(a[1], a[3]) + a[4];
      return;
    case Op::kPolygon:
    case Op::kRingPolygon: {
      const float grow = s.op == Op::kRingPolygon ? a[0] : 0.0f;
      b[0] = b[1] = 1e30f, b[2] = b[3] = -1e30f;
      for (size_t i = 0; i + 1 < s.pts.size(); i += 2) {
        b[0] = std::min(b[0], s.pts[i]), b[2] = std::max(b[2], s.pts[i]);
        b[1] = std::min(b[1], s.pts[i + 1]), b[3] = std::max(b[3], s.pts[i + 1]);
      }
      b[0] -= grow, b[1] -= grow, b[2] += grow, b[3] += grow;
      return;
    }
  }
}

}  // namespace

void Rasterize(const std::vector<Shape>& shapes, float design_width, const PaintColors& colors, int width,
               int height, uint8_t* rgba, int stride) {
  const float px = float(height);  // pixels per design unit
  // The glyph is centered across the image (its width in pixels was rounded).
  const float off_x = (float(width) - design_width * px) * 0.5f;
  std::vector<float> img(size_t(width) * size_t(height) * 4, 0.0f);  // premultiplied
  std::vector<float> cov(size_t(width) * size_t(height), 0.0f);
  size_t i = 0;
  while (i < shapes.size()) {
    // One group: this shape and the following ones of the same paint (unless one asks for a break).
    size_t end = i + 1;
    while (end < shapes.size() && shapes[end].paint == shapes[i].paint && !shapes[end].brk) ++end;
    const Rgba col = colors.of[int(shapes[i].paint)];
    if (col.a <= 0.0f) {
      i = end;
      continue;
    }
    int gx0 = width, gy0 = height, gx1 = 0, gy1 = 0;
    for (size_t k = i; k < end; ++k) {
      float b[4];
      Bounds(shapes[k], b);
      const int x0 = std::max(0, int(std::floor(b[0] * px + off_x)) - 1);
      const int y0 = std::max(0, int(std::floor(b[1] * px)) - 1);
      const int x1 = std::min(width, int(std::ceil(b[2] * px + off_x)) + 1);
      const int y1 = std::min(height, int(std::ceil(b[3] * px)) + 1);
      for (int y = y0; y < y1; ++y) {
        const float dy = (float(y) + 0.5f) / px;
        for (int x = x0; x < x1; ++x) {
          const float dx = (float(x) + 0.5f - off_x) / px;
          const float c = std::clamp(0.5f - Distance(shapes[k], dx, dy) * px, 0.0f, 1.0f);
          float& cell = cov[size_t(y) * size_t(width) + size_t(x)];
          cell = std::max(cell, c);
        }
      }
      gx0 = std::min(gx0, x0), gy0 = std::min(gy0, y0), gx1 = std::max(gx1, x1), gy1 = std::max(gy1, y1);
    }
    for (int y = gy0; y < gy1; ++y) {
      for (int x = gx0; x < gx1; ++x) {
        float& cell = cov[size_t(y) * size_t(width) + size_t(x)];
        if (cell <= 0.0f) continue;
        const float a = col.a * cell;
        float* d = &img[(size_t(y) * size_t(width) + size_t(x)) * 4];
        d[0] = col.r * a + d[0] * (1.0f - a);
        d[1] = col.g * a + d[1] * (1.0f - a);
        d[2] = col.b * a + d[2] * (1.0f - a);
        d[3] = a + d[3] * (1.0f - a);
        cell = 0.0f;
      }
    }
    i = end;
  }
  for (int y = 0; y < height; ++y) {
    uint8_t* row = rgba + size_t(y) * size_t(stride);
    const float* src = &img[size_t(y) * size_t(width) * 4];
    for (int k = 0; k < width * 4; ++k) row[k] = uint8_t(std::lround(std::clamp(src[k], 0.0f, 1.0f) * 255.0f));
  }
}

}  // namespace glyphkit
