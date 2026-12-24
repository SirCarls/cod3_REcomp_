#include "made_up_arms.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "game/camo/checksum.h"

namespace cod3::gloves::tests {
namespace {

class ByteWriter {
 public:
  void U32(uint32_t number) {
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(uint8_t(number >> shift));
  }
  void U16(uint16_t number) { bytes.push_back(uint8_t(number)), bytes.push_back(uint8_t(number >> 8)); }
  void F32(float number) {
    uint32_t bits;
    std::memcpy(&bits, &number, 4);
    U32(bits);
  }
  void Text(const std::string& text, size_t field_bytes) {
    for (size_t k = 0; k < field_bytes; ++k) bytes.push_back(k < text.size() ? uint8_t(text[k]) : 0);
  }
  std::vector<uint8_t> bytes;
};

}  // namespace

ArmsModel MadeUpArms::Of(const MadeUpHand& hand) {
  ArmsModel arms;
  arms.name = "made up";
  ArmsSurface surface;
  surface.colour = "made_up_c", surface.normal = "made_up_n", surface.shine = "made_up_s";
  for (int side = 0; side < 2; ++side) {
    const MadeUpHand::Arm arm = hand.Build(side);
    const int first = side * ArmJoint::kASide;
    const auto add_joint = [&](int joint, Vec3 place, Vec3 end) {
      arms.joints[size_t(joint)] = place;
      AddRing(place, end, joint, &surface);
    };
    add_joint(first + ArmJoint::kShoulder, arm.shoulder, arm.elbow);
    add_joint(first + ArmJoint::kElbow, arm.elbow, arm.wrist);
    add_joint(first + ArmJoint::kWrist, arm.wrist, arm.fingers[2][0]);
    for (int finger = 0; finger < ArmJoint::kFingers; ++finger)
      for (int joint = 0; joint < ArmJoint::kJointsAFinger; ++joint) {
        const auto& places = arm.fingers[size_t(finger)];
        add_joint(ArmJoint::OfFinger(side, finger, joint), places[size_t(joint)], places[size_t(joint) + 1]);
      }
  }
  arms.surfaces.push_back(std::move(surface));
  return arms;
}

// Four corners around the middle of a bone and four near its end, joined to a square tube.
void MadeUpArms::AddRing(Vec3 from, Vec3 to, int joint, ArmsSurface* surface) {
  const Vec3 along = (to - from).Direction();
  const Vec3 up = Vec3{0, 0, 1}.Without(along).Direction(), aside = up.Cross(along);
  const double thick = 0.15 * (to - from).Length();
  const uint16_t first = uint16_t(surface->corners.size());
  for (double part : {0.4, 0.9})
    for (Vec3 out : {up, aside, up * -1.0, aside * -1.0}) {
      const Vec3 place = from + (to - from) * part + out * thick;
      ArmsCorner corner{{float(place.x), float(place.y), float(place.z)}, {float(out.x), float(out.y), float(out.z)},
                        {float(part), 0.5f}, {uint8_t(joint), 0, 0, 0}, {1, 0, 0, 0}};
      surface->corners.push_back(corner);
    }
  for (uint16_t k = 0; k < 4; ++k) {
    const uint16_t next = uint16_t((k + 1) % 4);
    const uint16_t near_one = uint16_t(first + k), near_two = uint16_t(first + next);
    for (uint16_t corner : {near_one, near_two, uint16_t(near_two + 4), near_one, uint16_t(near_two + 4), uint16_t(near_one + 4)})
      surface->triangles.push_back(corner);
  }
}

std::vector<uint8_t> MadeUpArms::FileOf(const ArmsModel& arms, void (*body_changed)(std::vector<uint8_t>* body)) {
  ByteWriter body;
  for (const auto& joint : arms.joints) {
    const Vec3 place = joint.value_or(Vec3());
    body.U32(joint ? 1 : 0), body.F32(float(place.x)), body.F32(float(place.y)), body.F32(float(place.z));
  }
  uint32_t triangle_corners = 0;
  for (const ArmsSurface& surface : arms.surfaces) {
    for (const std::string* name : {&surface.colour, &surface.normal, &surface.shine}) body.Text(*name, 64);
    body.U32(uint32_t(surface.look)), body.U32(surface.both_sides);
    body.U32(uint32_t(surface.corners.size())), body.U32(uint32_t(surface.triangles.size() / 3));
    for (const ArmsCorner& corner : surface.corners) {
      for (float number : corner.place) body.F32(number);
      for (float number : corner.normal) body.F32(number);
      for (float number : corner.uv) body.F32(number);
      for (uint8_t joint : corner.joints) body.bytes.push_back(joint);
      for (float share : corner.shares) body.F32(share);
    }
    for (uint16_t corner : surface.triangles) body.U16(corner);
    triangle_corners += uint32_t(surface.triangles.size());
  }
  if (body_changed) body_changed(&body.bytes);

  ByteWriter file;
  file.Text("C3ARMS2", 8);
  file.U32(uint32_t(arms.surfaces.size())), file.U32(uint32_t(arms.CornerCount())), file.U32(triangle_corners);
  file.U32(uint32_t(body.bytes.size())), file.U32(camo::Checksum::Crc32(body.bytes.data(), body.bytes.size()));
  file.Text(arms.name.substr(0, 35), 36);
  file.bytes.insert(file.bytes.end(), body.bytes.begin(), body.bytes.end());
  return file.bytes;
}

}  // namespace cod3::gloves::tests
