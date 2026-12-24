// glyphkit - inside the library: colors per paint, the rasterizer, the palette and building a glyph.
// [glyph-suite] 2026-12-01
#pragma once

#include <cstdint>
#include <vector>

#include "canvas.h"

namespace glyphkit {

struct Rgba {
  float r = 0, g = 0, b = 0, a = 0;  // straight (not premultiplied), 0..1
};

struct PaintColors {
  Rgba of[int(Paint::kCount)];
};

// Paints `shapes` (design units, height 1.0, `design_width` wide) into a width x height premultiplied RGBA8 picture.
void Rasterize(const std::vector<Shape>& shapes, float design_width, const PaintColors& colors, int width,
               int height, uint8_t* rgba, int stride);

// The colors for one glyph (palette.cpp). `family` is the one that draws the button (gk_family_for_button).
// rainbow_step: the rainbow's step of the caller's clock (RainbowStep), ignored by the other modes.
PaintColors PaletteFor(const gk_style& style, gk_family family, gk_button button, int64_t rainbow_step);
// The rainbow's step at time_ms: kRainbowSteps steps each kRainbowPeriodMs.
constexpr int64_t kRainbowPeriodMs = 6000;
constexpr int64_t kRainbowSteps = 72;
int64_t RainbowStep(int64_t time_ms);

// Builds the glyph's shapes at `px` pixels a design unit; returns its design width (glyphkit.cpp).
float Build(const gk_style& style, gk_family family, gk_button button, const char* label, float px,
            std::vector<Shape>* shapes);

}  // namespace glyphkit
