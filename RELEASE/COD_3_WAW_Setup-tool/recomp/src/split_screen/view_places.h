// Shared by the native renderers of the Xbox 360 games' ports - [split-detail] 2026-12-22: where each player's view of
// a split screen goes in the picture.
//
// The game draws its 3D scene at a size of its own (f2::DrawSizesNow) and gives each view a rectangle in it. The
// renderer draws all views into one picture of another size. So a view's place in the picture is its rectangle as a
// fraction of the scene, whatever the two sizes and the layout are.
//
// The console clears a view's rectangle before it draws the view, so a view hides what an earlier one drew there: World
// at War's views grow over each other when they merge. The renderer has one depth buffer for the whole picture and
// draws the views' surfaces together, so here an earlier view keeps only the parts that no later one covers.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace split_screen {

// A view's rectangle in the scene: x, y, width, height.
using ViewRect = std::array<int32_t, 4>;

// A width and height in pixels.
struct PictureSize {
  int32_t width = 0, height = 0;
};

// A rectangle of the picture's pixels, from its left and top edge up to, not including, its right and bottom one.
struct PicturePart {
  int32_t left = 0, top = 0, right = 0, bottom = 0;
  bool Empty() const { return left >= right || top >= bottom; }
  bool operator==(const PicturePart&) const = default;
};

// Where each player's view is in the picture, from its rectangle in the scene.
class ViewPlaces {
 public:
  ViewPlaces(PictureSize scene, PictureSize picture) : scene_(scene), picture_(picture) {}

  // A player's view in this frame. The views come in the order in which the game draws them; one that was added before
  // changes nothing.
  void Add(const ViewRect& view);

  // Whether a view has only a part of the screen, so that others can stand beside it.
  bool IsPart(const ViewRect& view) const { return InScene(view) && !FillsScene(view); }

  // Whether the picture holds anything else than one view over all of it.
  bool Split() const;

  // The frame's one view, when it is only a part of the screen.
  std::optional<ViewRect> OnlyPart() const;

  // The views, in the order in which the game draws them.
  std::vector<ViewRect> Views() const;

  // Moves what a view-projection shows (row vectors, clip space with y up) from the whole picture into the view's
  // place. Depth stays as it is.
  void MoveInto(const ViewRect& view, float view_projection[16]) const;

  // Adds a draw of this view to the list, once for each part of the picture where the view is seen, cut to that part:
  // not at all when later views cover it. A draw in a rectangle that isn't a player's view is cut to that rectangle.
  // One that is seen in the whole picture is added as it is: with one view nothing changes.
  template <class Draw>
  void AddDraw(const ViewRect& view, Draw draw, std::vector<Draw>& draws) const {
    const auto add = [&](const PicturePart& part) {
      if (part == WholePicture()) {
        draws.push_back(draw);
        return;
      }
      draw.scissor_x = part.left;
      draw.scissor_y = part.top;
      draw.scissor_width = static_cast<uint32_t>(part.right - part.left);
      draw.scissor_height = static_cast<uint32_t>(part.bottom - part.top);
      draws.push_back(draw);
    };
    if (const Place* place = Find(view)) {
      for (const PicturePart& part : place->seen) add(part);
    } else {
      add(PartOf(view));
    }
  }

  // The view's left, top, right and bottom edge as fractions of the picture.
  std::array<float, 4> Fractions(const ViewRect& view) const;

  // The parts of the picture where the view is seen, each as left, top, right and bottom in fractions of the picture:
  // what a post effect of this view may cover. None for a rectangle that isn't a player's view, or a covered one.
  std::vector<std::array<float, 4>> SeenFractions(const ViewRect& view) const;

  // The parts of the picture that no view shows, each as left, top, right and bottom in fractions of the picture: the
  // consoles leave these black. None when the frame is one view over all of it.
  std::vector<std::array<float, 4>> BarFractions() const;

  // For the log: every view's rectangle and the scene's size, the same text whatever order the views came in.
  std::string Text() const;

 private:
  // A view's rectangle and the parts of the picture where it shows.
  struct Place {
    ViewRect view;
    std::vector<PicturePart> seen;
  };

  const Place* Find(const ViewRect& view) const;
  bool InScene(const ViewRect& view) const;
  bool FillsScene(const ViewRect& view) const;
  PicturePart WholePicture() const { return {0, 0, picture_.width, picture_.height}; }
  PicturePart PartOf(const ViewRect& view) const;   // all of the picture for a rectangle that isn't in the scene

  const PictureSize scene_, picture_;
  std::vector<Place> places_;   // in the order in which the game draws them
};

// The width of the view that a view-projection was made for, divided by its height.
float ShapeOf(const float view_projection[16]);

}  // namespace split_screen
