// waw - World at War's native renderer: each player's film over that player's view. [split-detail] 2026-12-23
#include "waw_view_films.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/waw_pch.h"
#include "waw_native_layout.h"

#if defined(WAW_NGL_VK)
#include "ngl_vk.h"
#endif

namespace waw::native {
namespace {

// A view's rectangle in the 3D scene: x, y, width, height (0x82403400 copies it from the players' side, and
// 0x82432980 makes it the viewport of the view's scene draws).
constexpr uint32_t kViewSceneViewport = 0x154;

std::string Numbers(const Film& film) {
  if (!film.on) return "off";
  char text[128];
  std::snprintf(text, sizeof(text), "base %.3f %.3f %.3f, delta %.3f %.3f %.3f, bias %.3f %.3f", film.tint_base[0],
                film.tint_base[1], film.tint_base[2], film.tint_delta[0], film.tint_delta[1], film.tint_delta[2],
                film.color_bias[0], film.color_bias[3]);
  return text;
}

}  // namespace

Film Film::OfView(const uint8_t* base, uint32_t view) {
  Film film;
  if (!Readable(view) || !Readable(view + kViewFilmTintDelta + 16u) || Load8(base, view + kViewFilmEnable) == 0)
    return film;
  bool usable = true;
  for (uint32_t k = 0; k < 4; ++k) {
    film.color_bias[k] = LoadF32(base, view + kViewFilmColorBias + 4u * k);
    usable = usable && std::isfinite(film.color_bias[k]);
  }
  for (uint32_t k = 0; k < 3; ++k) {
    film.tint_base[k] = LoadF32(base, view + kViewFilmTintBase + 4u * k);
    film.tint_delta[k] = LoadF32(base, view + kViewFilmTintDelta + 4u * k);
    usable = usable && std::isfinite(film.tint_base[k]) && std::isfinite(film.tint_delta[k]);
  }
  film.on = usable && film.color_bias[3] >= 0.0f;
  return film;
}

ViewFilms& ViewFilms::OfThisThread() {
  static thread_local ViewFilms films;
  return films;
}

void ViewFilms::TakeFrom(const uint8_t* base, uint32_t frame_data) {
  views_.clear();
  // The frame's data is laid out the same for the front end and the back end.
  if (!Readable(frame_data) || !Readable(frame_data + kFrontEndViews + 4u)) return;
  const uint32_t records = Load32(base, frame_data + kFrontEndViews);
  const uint32_t count = Load32(base, frame_data + kFrontEndViewCount);   // one for each view of the frame
  constexpr uint32_t kMostViews = 4;
  if (!Readable(records)) return;
  for (uint32_t i = 0; i < std::min(count, kMostViews); ++i) {
    const uint32_t record = records + kViewBytes * i;
    if (!Readable(record + kViewFilmTintDelta + 16u)) return;
    View view{};
    for (uint32_t k = 0; k < 4; ++k)
      view.scene[k] = static_cast<int32_t>(Load32(base, record + kViewSceneViewport + 4u * k));
    view.film = Film::OfView(base, record);
    views_.push_back(view);
  }
}

const ViewFilms::View* ViewFilms::RecordOf(const split_screen::ViewRect& scene) const {
  for (auto view = views_.rbegin(); view != views_.rend(); ++view)
    if (view->scene == scene) return &*view;
  return nullptr;
}

bool ViewFilms::Draw(const split_screen::ViewPlaces& places) const {
#if defined(WAW_NGL_VK) && defined(NGL_VK_POST_VIEWS)
  if (!places.Split()) return false;
  const std::vector<split_screen::ViewRect> shown = places.Views();
  static int turns = 0, differed = 0;   // the first few of each go to the log
  static bool each_has_its_own = false;
  for (const split_screen::ViewRect& scene : shown) {
    if (RecordOf(scene) != nullptr) continue;
    if (turns < 16 && (each_has_its_own || turns == 0)) {
      ++turns;
      REXLOG_INFO("waw: native side: view films: no record of the view {} {} {}x{} ({} records): one film for all",
                  scene[0], scene[1], scene[2], scene[3], views_.size());
    }
    each_has_its_own = false;
    return false;
  }
  if (!each_has_its_own && turns < 16) {
    ++turns;
    REXLOG_INFO("waw: native side: view films: each of {} views has its own", shown.size());
  }
  each_has_its_own = true;
  int slot = 0;
  for (const split_screen::ViewRect& scene : shown) {
    const Film& film = RecordOf(scene)->film;
    for (const std::array<float, 4>& part : places.SeenFractions(scene)) {
      if (slot >= NGL_VK_POST_VIEWS) break;
      ngl_vk_set_post_view(slot++, part.data());
      if (film.on) ngl_vk_set_film_tweak(film.color_bias, film.tint_base, film.tint_delta, 0.0f);
    }
  }
  ngl_vk_set_post_view(-1, nullptr);
  if (shown.size() > 1 && differed < 24) {
    const Film& first = RecordOf(shown.front())->film;
    const Film& last = RecordOf(shown.back())->film;
    static Film logged_first, logged_last;
    if (!(first == last) && !(first == logged_first && last == logged_last)) {
      ++differed;
      logged_first = first, logged_last = last;
      REXLOG_INFO("waw: native side: view films differ: {} {} {}x{}: {}; {} {} {}x{}: {}", shown.front()[0],
                  shown.front()[1], shown.front()[2], shown.front()[3], Numbers(first), shown.back()[0],
                  shown.back()[1], shown.back()[2], shown.back()[3], Numbers(last));
    }
  }
  return true;
#else
  (void)places;
  return false;
#endif
}

}  // namespace waw::native

// The back end takes over a frame's data (r3).
REX_EXTERN(__imp__sub_82426468);
REX_HOOK_RAW(sub_82426468) {
  waw::native::ViewFilms::OfThisThread().TakeFrom(base, ctx.r3.u32);
  __imp__sub_82426468(ctx, base);
}
