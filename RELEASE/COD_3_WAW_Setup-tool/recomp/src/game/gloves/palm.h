// How a palm lies: where the wrist is, which way the hand points, and which way its fingers stand side by side.
#pragma once

#include <vector>

#include "game/gloves/turn.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

struct Palm {
  // `knuckles`: a place on each finger but the thumb, the finger next to the thumb first (two or more).
  static Palm Of(Vec3 wrist, const std::vector<Vec3>& knuckles) {
    Vec3 middle;
    for (Vec3 knuckle : knuckles) middle = middle + knuckle * (1.0 / double(knuckles.size()));
    Palm palm;
    palm.wrist = wrist;
    palm.axes.x = (middle - wrist).Direction();
    palm.axes.y = (knuckles.back() - knuckles.front()).Without(palm.axes.x).Direction();
    palm.axes.z = palm.axes.x.Cross(palm.axes.y);
    return palm;
  }
  bool IsUsable() const { return axes.x.Length() > 0.5 && axes.y.Length() > 0.5; }

  double Along(Vec3 place) const { return (place - wrist).Dot(axes.x); }    // how far down the hand a place lies
  double Across(Vec3 place) const { return (place - wrist).Dot(axes.y); }   // how far to the little finger's side

  Vec3 wrist;
  // Down the hand, across it, and out of it. Out of a left hand is its back where out of a right hand is its palm, so
  // this tells the two apart.
  Turn::Frame axes;
};

}  // namespace cod3::gloves
