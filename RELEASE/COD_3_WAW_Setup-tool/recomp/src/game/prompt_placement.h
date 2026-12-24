// cod3 - where a button prompt's key cap or picture goes on the screen.
//
// The game lays a prompt out in its own menu units; the port's 2D map then moves and scales each string to suit the
// picture's shape and the player's HUD area (ultrawide.cpp, hud_area.h). A cap must follow the string that keeps its
// room, sideways and up and down. StringPlacement remembers what the map did to one string and does the same to
// anything laid out with it, so nothing here knows a screen size, an aspect ratio or a coordinate.

#pragma once

#include <cmath>

namespace cod3::prompts {

// A box in menu units: x0, y0 its top left corner, x1, y1 its bottom right one.
struct PromptBox {
  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
};

// A string as the draw call has it: its place and its glyphs' scale.
struct StringSpot {
  float x = 0.0f, y = 0.0f;
  float x_scale = 1.0f, y_scale = 1.0f;
};

class StringPlacement {
 public:
  StringPlacement() = default;
  StringPlacement(const StringSpot& laid_out, const StringSpot& drawn) : laid_out_(laid_out), drawn_(drawn) {}

  const StringSpot& laid_out() const { return laid_out_; }
  const StringSpot& drawn() const { return drawn_; }

  // Where a box laid out in the same units as the string ends up once the string is drawn.
  PromptBox Place(const PromptBox& box) const {
    return {PlaceX(box.x0), PlaceY(box.y0), PlaceX(box.x1), PlaceY(box.y1)};
  }

 private:
  // How much larger the string was drawn than laid out; 1 when that can't be told.
  static float Growth(float before, float after) {
    return std::isfinite(before) && std::isfinite(after) && before != 0.0f ? after / before : 1.0f;
  }
  float PlaceX(float x) const { return drawn_.x + (x - laid_out_.x) * Growth(laid_out_.x_scale, drawn_.x_scale); }
  float PlaceY(float y) const { return drawn_.y + (y - laid_out_.y) * Growth(laid_out_.y_scale, drawn_.y_scale); }

  StringSpot laid_out_, drawn_;
};

}  // namespace cod3::prompts
