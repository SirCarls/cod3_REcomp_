// A map from one space into another, as the game keeps its bones' poses: it can turn, stretch and move.
//
// A place p goes to  origin + p.x * x + p.y * y + p.z * z  (rows, as in the game's matrices).
#pragma once

#include "game/gloves/vec3.h"

namespace cod3::gloves {

struct SpaceMap {
  Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
  Vec3 origin;

  Vec3 Direction(Vec3 d) const { return x * d.x + y * d.y + z * d.z; }
  Vec3 Place(Vec3 p) const { return Direction(p) + origin; }

  // This map first, then `next`.
  SpaceMap Then(const SpaceMap& next) const {
    return {next.Direction(x), next.Direction(y), next.Direction(z), next.Place(origin)};
  }

  // How much a volume grows; below 0 the map turns things inside out, 0 flattens them.
  double Growth() const { return x.Dot(y.Cross(z)); }

  // The way back. Only for a map that flattens nothing (Growth is not 0).
  SpaceMap Back() const {
    const double shrink = 1.0 / Growth();
    const Vec3 a = y.Cross(z) * shrink, b = z.Cross(x) * shrink, c = x.Cross(y) * shrink;   // the inverse's columns
    SpaceMap back{{a.x, b.x, c.x}, {a.y, b.y, c.y}, {a.z, b.z, c.z}, {}};
    back.origin = back.Direction(origin) * -1.0;
    return back;
  }

  // How the normals of a surface go through this map: under a stretch a normal leans the other way than the surface
  // does. A map that only turns, moves and resizes evenly keeps normals one unit long; one that flattens everything
  // leaves none.
  SpaceMap ForNormals() const {
    const Vec3 a = y.Cross(z), b = z.Cross(x), c = x.Cross(y);
    const double size = std::sqrt((a.Dot(a) + b.Dot(b) + c.Dot(c)) / 3.0);
    const double scale = size > 0 ? (Growth() < 0 ? -1.0 : 1.0) / size : 0.0;
    return {a * scale, b * scale, c * scale, {}};
  }

  bool IsFinite() const { return x.IsFinite() && y.IsFinite() && z.IsFinite() && origin.IsFinite(); }
};

}  // namespace cod3::gloves
