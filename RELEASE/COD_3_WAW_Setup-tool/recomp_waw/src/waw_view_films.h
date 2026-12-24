// waw - World at War's native renderer: each player's film over that player's view. [split-detail] 2026-12-23
//
// The film is the game's color grade, and the hurt and downed looks are films too. Each view has its own: 0x82403400
// hands each view's record to 0x82402978, which leaves that view's three constants in it, and the post effect runs
// while that view is drawn, inside its rectangle. Drawing one view's film over the whole picture turned every view (and
// the black around them) red when one player was hurt.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "split_screen/view_places.h"

namespace waw::native {

// A film as the game's post effect postfx_color takes it.
struct Film {
  bool on = false;
  float color_bias[4] = {}, tint_base[3] = {}, tint_delta[3] = {};

  // From the game's record of one view. Off: the view's switch is off, or the numbers can't be used.
  static Film OfView(const uint8_t* base, uint32_t view);
  bool operator==(const Film&) const = default;
};

// The films of the views of the frame that is being drawn. The back end takes a frame's data over (0x82426468), draws its
// views and then swaps, on one thread; by the swap it has let go of the data (its pointer, 0x84E4B370, is 0), and the
// front end's pointer (0x84C5CA00) is at the next frame, which may have one view of two so far.
class ViewFilms {
 public:
  // The one of the thread that draws.
  static ViewFilms& OfThisThread();

  // Reads every view's rectangle and film from the frame's data, which the front end has finished.
  void TakeFrom(const uint8_t* base, uint32_t frame_data);

  // Gives the renderer each view's film, only where that view is seen. False when the picture is one view, or when a
  // view of the picture has no record: then the caller's one film for the whole picture stands.
  bool Draw(const split_screen::ViewPlaces& places) const;

 private:
  // One view's rectangle and film, as the game's record of the view has them.
  struct View {
    split_screen::ViewRect scene;   // its rectangle in the 3D scene, as its world draws have it
    Film film;
  };
  // The record that was read last of those with this rectangle, or null.
  const View* RecordOf(const split_screen::ViewRect& scene) const;

  std::vector<View> views_;
};

}  // namespace waw::native
