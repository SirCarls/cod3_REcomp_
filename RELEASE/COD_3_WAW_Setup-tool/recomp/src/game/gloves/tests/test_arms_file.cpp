// The .c3arms reader: what the setup tool writes comes back whole, and nothing damaged gets through.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "game/camo/checksum.h"
#include "game/gloves/arms_file.h"
#include "made_up_arms.h"
#include "test_kit.h"

namespace cod3::gloves::tests {
namespace {

using camo::tests::TestNumbers;

// Where things are behind the header of a made-up pair with one surface (the table in docs/formats/camos_and_arms.md).
constexpr size_t kHeader = 64, kJoints = 0, kJointBytes = 16, kSurface = 36 * kJointBytes, kNames = kSurface;
constexpr size_t kLook = kSurface + 192, kBothSides = kLook + 4, kCorners = kLook + 8, kTriangles = kLook + 12;
constexpr size_t kFirstCorner = kLook + 16, kCornerNormal = kFirstCorner + 12, kCornerUv = kFirstCorner + 24;
constexpr size_t kCornerJoints = kFirstCorner + 32, kCornerShares = kFirstCorner + 36;

void PutU32(std::vector<uint8_t>* bytes, size_t at, uint32_t number) {
  for (size_t k = 0; k < 4; ++k) (*bytes)[at + k] = uint8_t(number >> (8 * k));
}
void PutF32(std::vector<uint8_t>* bytes, size_t at, float number) {
  uint32_t bits;
  std::memcpy(&bits, &number, 4);
  PutU32(bytes, at, bits);
}

// "" when the file is read, else why it was refused.
std::string RefusalOf(const std::vector<uint8_t>& file) {
  ArmsModel arms;
  std::string why;
  if (ArmsFile::Parse(file, &arms, &why)) return "";
  return !arms.surfaces.empty() ? "refused, but something was handed over" : why.empty() ? "refused without a word" : why;
}
std::string RefusalWith(void (*body_changed)(std::vector<uint8_t>* body)) {
  return RefusalOf(MadeUpArms::FileOf(MadeUpArms::Of({}), body_changed));
}

bool Same(const ArmsSurface& one, const ArmsSurface& other) {
  return one.colour == other.colour && one.normal == other.normal && one.shine == other.shine && one.look == other.look &&
         one.both_sides == other.both_sides && one.triangles == other.triangles && one.corners.size() == other.corners.size() &&
         std::memcmp(one.corners.data(), other.corners.data(), one.corners.size() * sizeof(ArmsCorner)) == 0;
}

}  // namespace

TEST_CASE(a_whole_arms_file_comes_back_as_it_was) {
  ArmsModel made = MadeUpArms::Of({});
  made.surfaces.push_back(made.surfaces[0]);
  made.surfaces[1].colour = "", made.surfaces[1].normal = "", made.surfaces[1].shine = "";
  made.surfaces[1].look = ArmsLook::SeeThrough, made.surfaces[1].both_sides = true;
  made.surfaces[0].look = ArmsLook::CutOut;
  const int little_finger = ArmJoint::OfFinger(0, 4, 2);
  made.joints[size_t(little_finger)].reset();   // a joint that is not there, and nothing that hangs on it
  for (ArmsSurface& surface : made.surfaces)
    for (ArmsCorner& corner : surface.corners)
      if (corner.joints[0] == little_finger) corner.joints[0] = uint8_t(little_finger - 1);

  ArmsModel read;
  std::string why;
  CHECK(run, ArmsFile::Parse(MadeUpArms::FileOf(made), &read, &why));
  CHECK(run, why.empty() && read.name == "made up" && read.surfaces.size() == 2);
  CHECK(run, read.surfaces.size() == 2 && Same(read.surfaces[0], made.surfaces[0]) && Same(read.surfaces[1], made.surfaces[1]));
  CHECK(run, read.CornerCount() == made.CornerCount());
  for (size_t joint = 0; joint < read.joints.size(); ++joint) {
    CHECK(run, read.joints[joint].has_value() == made.joints[joint].has_value());
    if (read.joints[joint] && made.joints[joint])
      CHECK(run, (*read.joints[joint] - *made.joints[joint]).Length() < 1e-5);
  }
}

TEST_CASE(a_file_that_is_cut_or_not_one_is_refused) {
  const std::vector<uint8_t> whole = MadeUpArms::FileOf(MadeUpArms::Of({}));
  CHECK(run, RefusalOf(whole).empty());
  for (size_t length = 0; length < whole.size(); length += length < 700 ? 1 : 97) {
    const std::string why = RefusalOf({whole.begin(), whole.begin() + long(length)});
    CHECK(run, why == (length < kHeader ? "it is not an arms file" : "it is cut short or has something behind it"));
  }
  std::vector<uint8_t> longer = whole;
  longer.push_back(0);
  CHECK(run, RefusalOf(longer) == "it is cut short or has something behind it");
  std::vector<uint8_t> older = whole;
  older[6] = '1';
  CHECK(run, RefusalOf(older) == "an older version of the setup tool wrote it; import the arms again");
  older[6] = '3';
  CHECK(run, RefusalOf(older) == "it is not an arms file");
  std::vector<uint8_t> unnamed = whole;
  std::fill_n(unnamed.begin() + 28, 36, uint8_t('a'));   // no end within the field
  CHECK(run, RefusalOf(unnamed) == "its name is not one");
}

TEST_CASE(any_changed_byte_is_noticed) {
  const std::vector<uint8_t> whole = MadeUpArms::FileOf(MadeUpArms::Of({}));
  constexpr size_t kName = 28;   // the shown name is behind no checksum; it is checked for letters only
  for (size_t at = 0; at < whole.size(); at += at < 1200 ? 1 : 61) {
    if (at >= kName && at < kHeader) continue;
    std::vector<uint8_t> changed = whole;
    changed[at] ^= 0x20;
    CHECK(run, !RefusalOf(changed).empty());
    if (at >= kHeader) CHECK(run, RefusalOf(changed) == "its data checksum is wrong");
  }
}

// Files whose checksum is right but whose contents are not, as a broken or hostile program would write them.
TEST_CASE(what_makes_no_sense_is_refused_by_its_reason) {
  const std::string place = "a joint is out of place", corner = "a corner is out of place";
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kJoints, 2); }) == place);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kJoints + 4, 10001.0f); }) == place);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kJoints + 8, std::numeric_limits<float>::quiet_NaN()); }) == place);
  const std::string name = "a picture's name is not one";
  CHECK(run, RefusalWith([](auto* body) { std::memcpy(&(*body)[kNames], "../up", 6); }) == name);
  CHECK(run, RefusalWith([](auto* body) { std::memcpy(&(*body)[kNames + 64], "a/b", 4); }) == name);
  CHECK(run, RefusalWith([](auto* body) { std::memcpy(&(*body)[kNames + 128], "Big", 4); }) == name);
  CHECK(run, RefusalWith([](auto* body) { std::memset(&(*body)[kNames], 'a', 64); }) == name);
  const std::string way = "a surface is drawn in no known way";
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kLook, 3); }) == way);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kBothSides, 2); }) == way);
  const std::string many = "a surface has too many or too few corners or triangles";
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kCorners, 0); }) == many);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kCorners, 0xFFFFFFFF); }) == many);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kTriangles, 0); }) == many);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kTriangles, 0x55555556); }) == many);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kTriangles, 196605); }) == many);   // allowed, but not there
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kFirstCorner, -20000.0f); }) == corner);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerNormal, 3.0f); }) == corner);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerUv, std::numeric_limits<float>::infinity()); }) == corner);
  const std::string nowhere = "a corner hangs on a joint that is not there";
  CHECK(run, RefusalWith([](auto* body) { (*body)[kCornerJoints] = 36; }) == nowhere);
  CHECK(run, RefusalWith([](auto* body) { (*body)[kCornerJoints] = 255; }) == nowhere);
  CHECK(run, RefusalWith([](auto* body) { PutU32(body, kJoints, 0); }) == nowhere);   // the first corner's joint is gone
  const std::string shares = "a corner's shares are wrong";
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerShares, 0.9f); }) == shares);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerShares, 1.5f); }) == shares);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerShares + 4, -0.1f); }) == shares);
  CHECK(run, RefusalWith([](auto* body) { PutF32(body, kCornerShares, std::numeric_limits<float>::quiet_NaN()); }) == shares);
  CHECK(run, RefusalWith([](auto* body) { (*body)[body->size() - 1] = 0xFF; }) == "a triangle has a corner that is not there");
  CHECK(run, RefusalWith([](auto* body) { body->resize(body->size() + 6); }) == "its totals are wrong");

  // A joint that nobody uses may hold any number of a corner's four places with no share.
  CHECK(run, RefusalWith([](auto* body) { (*body)[kCornerJoints + 3] = 200; }).empty());
}

TEST_CASE(the_headers_counts_are_checked) {
  const std::vector<uint8_t> whole = MadeUpArms::FileOf(MadeUpArms::Of({}));
  const auto with = [&](size_t at, uint32_t number) {
    std::vector<uint8_t> file = whole;
    PutU32(&file, at, number);
    return RefusalOf(file);
  };
  CHECK(run, with(8, 0) == "it has too many or too few surfaces" && with(8, 17) == "it has too many or too few surfaces");
  CHECK(run, with(8, 2) != "" && with(12, 1) == "its totals are wrong" && with(16, 3) == "its totals are wrong");
}

// Random damage with a right checksum. The address checker watches this one; without it, whatever is let through
// must still keep to the limits.
TEST_CASE(random_damage_never_leads_astray) {
  const std::vector<uint8_t> whole = MadeUpArms::FileOf(MadeUpArms::Of({}));
  TestNumbers numbers(11);
  int read_anyway = 0;
  for (int k = 0; k < 4000; ++k) {
    std::vector<uint8_t> file = whole;
    const uint32_t changes = 1 + numbers.Next() % 4;
    for (uint32_t change = 0; change < changes; ++change) {
      // Half of the changes hit the head of the surface, where the counts are.
      const size_t at = numbers.Next() % 2 ? kHeader + kSurface + numbers.Next() % 260
                                           : kHeader + numbers.Next() % (file.size() - kHeader);
      file[at] = numbers.Byte();
    }
    if (numbers.Next() % 8 == 0) file.resize(kHeader + numbers.Next() % (file.size() - kHeader));
    PutU32(&file, 20, uint32_t(file.size() - kHeader));
    PutU32(&file, 24, camo::Checksum::Crc32(file.data() + kHeader, file.size() - kHeader));
    ArmsModel arms;
    std::string why;
    if (!ArmsFile::Parse(file, &arms, &why)) {
      CHECK(run, !why.empty());
      continue;
    }
    ++read_anyway;
    for (const ArmsSurface& surface : arms.surfaces) {
      bool sound = surface.triangles.size() % 3 == 0;
      for (uint16_t corner : surface.triangles) sound = sound && corner < surface.corners.size();
      for (const ArmsCorner& corner : surface.corners) {
        for (float number : corner.place) sound = sound && std::fabs(number) <= ArmsLimits::kLargestPlace;
        for (size_t j = 0; j < ArmsLimits::kMostJointsACorner; ++j)
          sound = sound && (corner.shares[j] == 0 || (corner.joints[j] < ArmJoint::kCount && arms.joints[corner.joints[j]]));
      }
      for (const std::string* name : {&surface.colour, &surface.normal, &surface.shine})
        sound = sound && name->find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
      CHECK(run, sound);
    }
  }
  CHECK(run, read_anyway > 100);   // small changes to places and pictures' places are no damage
}

}  // namespace cod3::gloves::tests
