// A pair of first-person arms, as an arms file holds it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "game/gloves/arm_joint.h"
#include "game/gloves/arms_limits.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

struct ArmsCorner {
  float place[3], normal[3], uv[2];
  uint8_t joints[ArmsLimits::kMostJointsACorner];
  float shares[ArmsLimits::kMostJointsACorner];   // how strongly each joint moves it; together 1
};

// How a surface is drawn: solid; solid but for the holes in its colour picture; or see-through.
enum class ArmsLook : uint32_t { Solid = 0, CutOut = 1, SeeThrough = 2 };

struct ArmsSurface {
  std::string colour, normal, shine;   // its pictures' file names ("" for one it hasn't)
  ArmsLook look = ArmsLook::Solid;
  bool both_sides = false;             // seen from behind, too
  std::vector<ArmsCorner> corners;
  std::vector<uint16_t> triangles;     // three corners each, counter-clockwise seen from the front
};

struct ArmsModel {
  std::string name;
  std::array<std::optional<Vec3>, ArmJoint::kCount> joints;   // where each joint is at rest; empty: not there
  std::vector<ArmsSurface> surfaces;

  size_t CornerCount() const {
    size_t corners = 0;
    for (const ArmsSurface& surface : surfaces) corners += surface.corners.size();
    return corners;
  }
};

}  // namespace cod3::gloves
