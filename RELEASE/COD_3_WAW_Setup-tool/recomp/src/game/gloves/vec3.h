// A place or a direction in space. Arms are fitted to the game's skeleton once, in double precision and with nothing
// but + - * / and square roots, which every processor rounds the same way.
#pragma once

#include <cmath>

namespace cod3::gloves {

struct Vec3 {
  double x = 0, y = 0, z = 0;

  friend Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
  friend Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
  friend Vec3 operator*(Vec3 a, double size) { return {a.x * size, a.y * size, a.z * size}; }

  double Dot(Vec3 other) const { return x * other.x + y * other.y + z * other.z; }
  Vec3 Cross(Vec3 other) const {
    return {y * other.z - z * other.y, z * other.x - x * other.z, x * other.y - y * other.x};
  }
  double Length() const { return std::sqrt(Dot(*this)); }
  // The same way, one unit long; nothing (0, 0, 0) for a vector too short to point anywhere.
  Vec3 Direction() const {
    const double length = Length();
    return length > kShortest ? *this * (1.0 / length) : Vec3();
  }
  // What is left of it once its part along `direction` (one unit long) is taken away.
  Vec3 Without(Vec3 direction) const { return *this - direction * Dot(direction); }
  bool IsFinite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }

  static constexpr double kShortest = 1e-9;
};

}  // namespace cod3::gloves
