#include "game/gloves/arms_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "game/camo/checksum.h"

namespace cod3::gloves {
namespace {

// Walks through a file's bytes. Reading past the end gives zeros and is remembered.
class ByteWalk {
 public:
  explicit ByteWalk(std::span<const uint8_t> bytes) : bytes_(bytes) {}

  uint32_t U32() {
    uint8_t b[4];
    Take(b, 4);
    return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
  }
  uint16_t U16() {
    uint8_t b[2];
    Take(b, 2);
    return uint16_t(b[0] | b[1] << 8);
  }
  float F32() {
    const uint32_t bits = U32();
    float number;
    std::memcpy(&number, &bits, 4);
    return number;
  }
  void Take(uint8_t* to, size_t count) {
    if (count > bytes_.size() - at_) {
      std::memset(to, 0, count);
      ran_out_ = true;
      return;
    }
    std::memcpy(to, bytes_.data() + at_, count);
    at_ += count;
  }
  size_t left() const { return bytes_.size() - at_; }
  bool ran_out() const { return ran_out_; }

 private:
  std::span<const uint8_t> bytes_;
  size_t at_ = 0;
  bool ran_out_ = false;
};

// One file being read. Each step says in `why_` what is wrong; the first thing wrong ends the reading.
class ArmsFileReading {
 public:
  explicit ArmsFileReading(std::span<const uint8_t> file) : file_(file), walk_(file) {}

  bool Read(ArmsModel* arms) {
    if (!ReadHeader(arms)) return false;
    for (int joint = 0; joint < ArmJoint::kCount; ++joint)
      if (!ReadJoint(&arms->joints[joint])) return false;
    arms->surfaces.resize(surfaces_);
    for (ArmsSurface& surface : arms->surfaces)
      if (!ReadSurface(arms->joints, &surface)) return false;
    size_t triangle_corners = 0;
    for (const ArmsSurface& surface : arms->surfaces) triangle_corners += surface.triangles.size();
    const bool all_read = !walk_.ran_out() && walk_.left() == 0;
    if (!all_read || arms->CornerCount() != corners_ || triangle_corners != triangle_corners_)
      return Refuse("its totals are wrong");
    return true;
  }
  const std::string& why() const { return why_; }

 private:
  static constexpr size_t kHeaderBytes = 64, kNameBytes = 36, kPictureNameBytes = 64;
  static constexpr size_t kCornerBytes = 52, kTriangleBytes = 6;

  bool Refuse(const char* why) {
    why_ = why;
    return false;
  }

  bool ReadHeader(ArmsModel* arms) {
    if (file_.size() > ArmsLimits::kLargestFileBytes) return Refuse("it is larger than an arms file may be");
    uint8_t magic[8];
    walk_.Take(magic, 8);
    if (std::memcmp(magic, "C3ARMS1", 8) == 0)
      return Refuse("an older version of the setup tool wrote it; import the arms again");
    if (file_.size() < kHeaderBytes || std::memcmp(magic, "C3ARMS2", 8) != 0) return Refuse("it is not an arms file");
    surfaces_ = walk_.U32(), corners_ = walk_.U32(), triangle_corners_ = walk_.U32();
    const uint32_t body_bytes = walk_.U32(), checksum = walk_.U32();
    if (!ReadName(kNameBytes, &arms->name)) return Refuse("its name is not one");
    const std::span<const uint8_t> body = file_.subspan(kHeaderBytes);
    if (body.size() != body_bytes) return Refuse("it is cut short or has something behind it");
    if (camo::Checksum::Crc32(body.data(), body.size()) != checksum) return Refuse("its data checksum is wrong");
    if (surfaces_ == 0 || surfaces_ > ArmsLimits::kMostSurfaces) return Refuse("it has too many or too few surfaces");
    return true;
  }

  // Printable letters up to a 0 within the field.
  bool ReadName(size_t field_bytes, std::string* name) {
    std::vector<uint8_t> field(field_bytes);
    walk_.Take(field.data(), field.size());
    const auto end = std::find(field.begin(), field.end(), uint8_t(0));
    if (end == field.end()) return false;
    name->assign(field.begin(), end);
    return std::all_of(field.begin(), end, [](uint8_t letter) { return letter >= 0x20 && letter <= 0x7E; });
  }

  // A picture's name is a file's name in the arms' own folder: small letters, digits and "_", so never a path.
  bool ReadPictureName(std::string* name) {
    return ReadName(kPictureNameBytes, name) && std::all_of(name->begin(), name->end(), [](char letter) {
             return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
           });
  }

  bool ReadJoint(std::optional<Vec3>* joint) {
    const uint32_t is_there = walk_.U32();
    float place[3];
    if (!ReadNumbers(place, 3, ArmsLimits::kLargestPlace) || is_there > 1) return Refuse("a joint is out of place");
    if (is_there) *joint = Vec3{place[0], place[1], place[2]};
    return true;
  }

  bool ReadSurface(const std::array<std::optional<Vec3>, ArmJoint::kCount>& joints, ArmsSurface* surface) {
    if (!ReadPictureName(&surface->colour) || !ReadPictureName(&surface->normal) || !ReadPictureName(&surface->shine))
      return Refuse("a picture's name is not one");
    const uint32_t look = walk_.U32(), both_sides = walk_.U32(), corners = walk_.U32(), triangles = walk_.U32();
    if (look > uint32_t(ArmsLook::SeeThrough) || both_sides > 1) return Refuse("a surface is drawn in no known way");
    if (corners == 0 || corners > ArmsLimits::kMostCornersASurface || triangles == 0 ||
        triangles > ArmsLimits::kMostTrianglesASurface ||
        walk_.left() < corners * kCornerBytes + triangles * kTriangleBytes)
      return Refuse("a surface has too many or too few corners or triangles");
    surface->look = ArmsLook(look);
    surface->both_sides = both_sides != 0;
    surface->corners.resize(corners);
    for (ArmsCorner& corner : surface->corners)
      if (!ReadCorner(joints, &corner)) return false;
    surface->triangles.resize(size_t(triangles) * 3);
    for (uint16_t& corner : surface->triangles) {
      corner = walk_.U16();
      if (corner >= corners) return Refuse("a triangle has a corner that is not there");
    }
    return true;
  }

  bool ReadCorner(const std::array<std::optional<Vec3>, ArmJoint::kCount>& joints, ArmsCorner* corner) {
    if (!ReadNumbers(corner->place, 3, ArmsLimits::kLargestPlace) ||
        !ReadNumbers(corner->normal, 3, ArmsLimits::kLargestNormal) ||
        !ReadNumbers(corner->uv, 2, ArmsLimits::kLargestUv))
      return Refuse("a corner is out of place");
    walk_.Take(corner->joints, ArmsLimits::kMostJointsACorner);
    if (!ReadNumbers(corner->shares, ArmsLimits::kMostJointsACorner, ArmsLimits::kLargestShare))
      return Refuse("a corner's shares are wrong");
    float together = 0;
    for (uint32_t k = 0; k < ArmsLimits::kMostJointsACorner; ++k) {
      const float share = corner->shares[k];
      if (share < 0) return Refuse("a corner's shares are wrong");
      if (share > 0 && (corner->joints[k] >= ArmJoint::kCount || !joints[corner->joints[k]]))
        return Refuse("a corner hangs on a joint that is not there");
      together += share;
    }
    if (std::fabs(together - 1.0f) > ArmsLimits::kMostSharesOff) return Refuse("a corner's shares are wrong");
    return true;
  }

  // Numbers no larger than `largest` either way. False for one that is larger, endless or not a number.
  bool ReadNumbers(float* numbers, size_t count, float largest) {
    bool all_fine = true;
    for (size_t k = 0; k < count; ++k) {
      numbers[k] = walk_.F32();
      all_fine = all_fine && std::fabs(numbers[k]) <= largest;
    }
    return all_fine;
  }

  std::span<const uint8_t> file_;
  ByteWalk walk_;
  uint32_t surfaces_ = 0, corners_ = 0, triangle_corners_ = 0;
  std::string why_;
};

}  // namespace

bool ArmsFile::Parse(std::span<const uint8_t> file, ArmsModel* arms, std::string* why) {
  ArmsModel read;
  ArmsFileReading reading(file);
  const bool fine = reading.Read(&read);
  *arms = fine ? std::move(read) : ArmsModel();
  if (!fine) *why = reading.why();
  return fine;
}

}  // namespace cod3::gloves
