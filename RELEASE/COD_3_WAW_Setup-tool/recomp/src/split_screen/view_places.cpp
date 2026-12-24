// Shared by the native renderers of the Xbox 360 games' ports - [split-detail] 2026-12-22: view_places.h tells what
// this is.

#include "split_screen/view_places.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace split_screen {
namespace {

// Adds what is left of `part` without `hole`: up to four rectangles, above, below, left and right of the hole.
void AddWithout(const PicturePart& part, const PicturePart& hole, std::vector<PicturePart>& left_over) {
  const PicturePart shared{std::max(part.left, hole.left), std::max(part.top, hole.top),
                           std::min(part.right, hole.right), std::min(part.bottom, hole.bottom)};
  if (shared.Empty()) {
    left_over.push_back(part);
    return;
  }
  const PicturePart around[] = {{part.left, part.top, part.right, shared.top},
                                {part.left, shared.bottom, part.right, part.bottom},
                                {part.left, shared.top, shared.left, shared.bottom},
                                {shared.right, shared.top, part.right, shared.bottom}};
  for (const PicturePart& one : around)
    if (!one.Empty()) left_over.push_back(one);
}

// An edge of a view, in the picture's pixels. Two views that share an edge in the scene share it here too.
int32_t EdgeInPicture(int32_t edge, int32_t scene, int32_t picture) {
  const double place = std::floor(double(edge) * picture / scene + 0.5);
  return static_cast<int32_t>(std::clamp(place, 0.0, double(picture)));
}

}  // namespace

void ViewPlaces::Add(const ViewRect& view) {
  if (!InScene(view) || Find(view)) return;
  const PicturePart part = PartOf(view);
  for (Place& earlier : places_) {
    std::vector<PicturePart> still_seen;
    for (const PicturePart& one : earlier.seen) AddWithout(one, part, still_seen);
    earlier.seen = std::move(still_seen);
  }
  Place place{view, {}};
  if (!part.Empty()) place.seen.push_back(part);
  places_.push_back(std::move(place));
}

bool ViewPlaces::Split() const { return places_.size() > 1 || (places_.size() == 1 && IsPart(places_.front().view)); }

std::optional<ViewRect> ViewPlaces::OnlyPart() const {
  if (places_.size() != 1 || !IsPart(places_.front().view)) return std::nullopt;
  return places_.front().view;
}

std::vector<ViewRect> ViewPlaces::Views() const {
  std::vector<ViewRect> views;
  for (const Place& place : places_) views.push_back(place.view);
  return views;
}

void ViewPlaces::MoveInto(const ViewRect& view, float view_projection[16]) const {
  if (!IsPart(view)) return;
  const auto [left, top, right, bottom] = Fractions(view);
  const float wide = right - left, middle_x = left + right - 1.0f;
  const float high = bottom - top, middle_y = 1.0f - top - bottom;   // clip space's y goes up, the picture's down
  for (int row = 0; row < 4; ++row) {
    float* const clip = view_projection + 4 * row;   // what this row adds to clip x, y, z and w
    clip[0] = wide * clip[0] + middle_x * clip[3];
    clip[1] = high * clip[1] + middle_y * clip[3];
  }
}

const ViewPlaces::Place* ViewPlaces::Find(const ViewRect& view) const {
  const auto place = std::find_if(places_.begin(), places_.end(), [&](const Place& one) { return one.view == view; });
  return place == places_.end() ? nullptr : &*place;
}

std::array<float, 4> ViewPlaces::Fractions(const ViewRect& view) const {
  const float width = float(scene_.width), height = float(scene_.height);
  return {float(view[0]) / width, float(view[1]) / height, float(view[0] + view[2]) / width,
          float(view[1] + view[3]) / height};
}

std::vector<std::array<float, 4>> ViewPlaces::SeenFractions(const ViewRect& view) const {
  std::vector<std::array<float, 4>> parts;
  const Place* const place = Find(view);
  if (place == nullptr) return parts;
  const float width = float(picture_.width), height = float(picture_.height);
  for (const PicturePart& seen : place->seen) {
    parts.push_back({float(seen.left) / width, float(seen.top) / height, float(seen.right) / width,
                     float(seen.bottom) / height});
  }
  return parts;
}

std::vector<std::array<float, 4>> ViewPlaces::BarFractions() const {
  if (!Split()) return {};
  std::vector<PicturePart> bare{WholePicture()};
  for (const Place& place : places_) {
    std::vector<PicturePart> still_bare;
    for (const PicturePart& one : bare) AddWithout(one, PartOf(place.view), still_bare);
    bare = std::move(still_bare);
  }
  std::vector<std::array<float, 4>> parts;
  const float width = float(picture_.width), height = float(picture_.height);
  for (const PicturePart& one : bare) {
    parts.push_back({float(one.left) / width, float(one.top) / height, float(one.right) / width,
                     float(one.bottom) / height});
  }
  return parts;
}

std::string ViewPlaces::Text() const {
  std::vector<ViewRect> views = Views();
  std::sort(views.begin(), views.end());
  std::string text;
  for (const ViewRect& v : views) {
    text += std::to_string(v[0]) + " " + std::to_string(v[1]) + " " + std::to_string(v[2]) + "x" +
            std::to_string(v[3]) + ", ";
  }
  return (text.empty() ? "no view, " : text) + "in a scene of " + std::to_string(scene_.width) + "x" +
         std::to_string(scene_.height);
}

bool ViewPlaces::InScene(const ViewRect& view) const {
  return view[2] > 0 && view[3] > 0 && view[0] < scene_.width && view[1] < scene_.height &&
         int64_t(view[0]) + view[2] > 0 && int64_t(view[1]) + view[3] > 0;
}

bool ViewPlaces::FillsScene(const ViewRect& view) const {
  return view[0] <= 0 && view[1] <= 0 && int64_t(view[0]) + view[2] >= scene_.width &&
         int64_t(view[1]) + view[3] >= scene_.height;
}

PicturePart ViewPlaces::PartOf(const ViewRect& view) const {
  if (!InScene(view)) return WholePicture();
  return {EdgeInPicture(view[0], scene_.width, picture_.width), EdgeInPicture(view[1], scene_.height, picture_.height),
          EdgeInPicture(view[0] + view[2], scene_.width, picture_.width),
          EdgeInPicture(view[1] + view[3], scene_.height, picture_.height)};
}

float ShapeOf(const float view_projection[16]) {
  const auto length = [&](int column) {
    const float x = view_projection[column], y = view_projection[4 + column], z = view_projection[8 + column];
    return std::sqrt(x * x + y * y + z * z);
  };
  const float across = length(0), up = length(1);   // the less it shows, the longer
  return across > 0.0f ? up / across : 0.0f;
}

}  // namespace split_screen
