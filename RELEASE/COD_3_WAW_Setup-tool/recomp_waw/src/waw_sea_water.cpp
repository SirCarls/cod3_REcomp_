#if defined(WAW_NGL_VK)  // (a build without the renderer has no sea to draw)

#include "waw_sea_water.h"

#include <algorithm>

#include <rex/logging.h>

#include "waw_native_layout.h"
#include "waw_stencil_use.h"

namespace waw::native {

SeaWater::Stream SeaWater::StreamOf(const uint8_t* base, uint32_t state, uint32_t number) {
  const uint32_t at = state + kStatePrim + kPrimStreams + kPrimStreamBytes * number;
  const uint32_t buffer = Load32(base, at + 4u);
  Stream stream;
  stream.stride = Load32(base, at);
  if (!Readable(buffer)) return stream;
  const uint32_t fetch = Load32(base, buffer + kVertexBufferFetch);
  if ((fetch & 3u) == 3u) stream.address = (fetch & 0x1FFFFFFCu) + Load32(base, at + 8u);  // (3: a vertex buffer's)
  return stream;
}

void SeaWater::Keep(const uint8_t* base, uint32_t state, uint32_t arguments) {
  const uint32_t device = Load32(base, state + kStatePrim + kPrimDevice), pass = Load32(base, state + kStatePass);
  KeptDraw kept;
  const char* reason = "a state that can't be read";
  if (Readable(device) && Readable(pass) && Readable(arguments))
    reason = look_.Read(base, device, pass, kept.draw, kept.ripple_map, kept.foam_map);
  if (reason == nullptr) reason = KeepCorners(base, state, arguments, kept);
  if (reason != nullptr) {
    LeaveOut(reason, NameOf(base, Load32(base, state + kStateTechnique)));
    return;
  }
  for (uint32_t k = 0; k < 4; ++k)
    kept.viewport[k] = static_cast<int32_t>(Load32(base, state + kStateViewport + 4u * k));
  kept.draw.spares_cut_outs = StencilUse(Load32(base, state + kStateBits + 4u)).SparesMarked();
  kept_.push_back(kept);
  LogFirstOfItsKind(kept.draw);
}

const char* SeaWater::KeepCorners(const uint8_t* base, uint32_t state, uint32_t arguments, KeptDraw& kept) {
  const uint32_t index_buffer = Load32(base, state + kStatePrim + kPrimIndexBuffer);
  const uint32_t corner_count = Load32(base, arguments), triangles = Load32(base, arguments + 4u);
  const uint32_t first_index = Load32(base, arguments + 8u);
  const Stream first = StreamOf(base, state, 0), second = StreamOf(base, state, 1);
  if (!Readable(index_buffer) || first.address == 0) return "no corners or indices";
  if (triangles == 0 || triangles > kMostTriangles) return "a number of triangles that can't be";
  const bool wide = (Load32(base, index_buffer) >> 31) != 0;
  const uint32_t indices = FirstIndexAddress(Load32(base, index_buffer + kIndexBufferAddress), wide, first_index);

  if (first.stride == SeaSheets::kCornerBytes) {
    if (PhysicalRoom(indices) < size_t{triangles} * 3 * (wide ? 4 : 2)) return "indices outside the memory";
    kept.draw.kind = NGL_VK_SEA_SHEET;
    kept.sheet = {first.address, indices, triangles * 3, wide};
    return nullptr;
  }
  if (first.stride != SeaTiles::kCornerBytes || second.stride != SeaTiles::kCornerBytes || second.address == 0 || wide)
    return "corners of another kind";
  if (corner_count > UINT16_MAX) return "a number of corners that can't be";
  const SeaTilePlace place{first.address, second.address, corner_count, indices, triangles * 3};
  return tiles_.Add(base, place, kept.draw) ? nullptr : "a tile outside the memory";
}

// The view's part of the screen. (One that can't be read: all of it, as the rest of the native side takes it.)
void SeaWater::PlaceView(const KeptDraw& kept, const Lender& lender, ngl_vk_sea_water_draw& draw) {
  const auto [x, y, width, height] = kept.viewport;
  draw.view_left = draw.view_top = 0.0f;
  draw.view_width = draw.view_height = 1.0f;
  if (x < 0 || y < 0 || width <= 0 || height <= 0 || lender.screen_width <= 0.0f || lender.screen_height <= 0.0f)
    return;
  draw.view_left = std::min(static_cast<float>(x) / lender.screen_width, 1.0f);
  draw.view_top = std::min(static_cast<float>(y) / lender.screen_height, 1.0f);
  draw.view_width = std::min(static_cast<float>(width) / lender.screen_width, 1.0f - draw.view_left);
  draw.view_height = std::min(static_cast<float>(height) / lender.screen_height, 1.0f - draw.view_top);
}

bool SeaWater::Show(const uint8_t* base, const Lender& lender) {
  std::vector<ngl_vk_sea_water_draw> draws;
  bool has_room = true;
  draws.reserve(kept_.size());
  if (!kept_.empty()) step_.Read(base);
  for (const KeptDraw& kept : kept_) {
    ngl_vk_sea_water_draw draw = kept.draw;
    draw.ripple_map = lender.texture(kept.ripple_map);
    draw.foam_map = lender.texture(kept.foam_map);
    if (draw.ripple_map == 0 || draw.foam_map == 0) {
      LeaveOut("a texture that can't be made", "");
      continue;
    }
    if (draw.kind == NGL_VK_SEA_SHEET && (draw.mesh = sheets_.MeshFor(base, kept.sheet)) == 0) {
      LeaveOut("a mesh that can't be made", "");
      has_room = false;
      continue;
    }
    lender.use_depth(draw.view_projection);
    PlaceView(kept, lender, draw);
    draws.push_back(draw);
  }
  if (!draws.empty() || shown_before_) {  // (a level without a sea never calls the renderer for it)
    ngl_vk_sea_water_frame frame{};
    frame.draws = draws.data();
    frame.draw_count = static_cast<uint32_t>(draws.size());
    frame.tile_corners = tiles_.corners().data();
    frame.tile_corner_count = static_cast<uint32_t>(tiles_.corners().size());
    frame.tile_indices = tiles_.indices().data();
    frame.tile_index_count = static_cast<uint32_t>(tiles_.indices().size());
    ngl_vk_set_sea_water(&frame);
    shown_before_ = !draws.empty();
  }
  shown_ = static_cast<uint32_t>(draws.size());
  handed_over_ += shown_;
  LogNowAndThen();
  return has_room;
}

std::string SeaWater::Summary() const {
  return std::to_string(shown_) + " of the sea (" + std::to_string(frame_left_out_) + " more left out, water step " +
         std::to_string(step_.count()) + ")";
}

void SeaWater::Clear() {
  shown_ = frame_left_out_ = 0;
  kept_.clear();
  tiles_.Clear();
  look_.ForgetPasses();
}

void SeaWater::LeaveOut(const char* reason, const std::string& technique) {
  ++left_out_[reason];
  ++frame_left_out_;
  if (named_.insert(reason + technique).second)
    REXLOG_WARN("waw: native side: sea: a draw can't be drawn ({}; technique \"{}\")", reason, technique);
}

void SeaWater::LogFirstOfItsKind(const ngl_vk_sea_water_draw& draw) {
  if (logged_kinds_[draw.kind]) return;
  logged_kinds_[draw.kind] = true;
  REXLOG_INFO("waw: native side: sea: the first {}: at {:.1f} {:.1f} {:.1f} from the eye, water height {:.2f}, step "
              "share {:.3f}, tiles end {:.6g}, clock {:.3f}, near distance {:.3f}; shore {} {} {}, bump {} {}, foam {} {} {}, "
              "mirror {} {} {}, sky {:.4f} {:.4f} {:.4f}, sun color {:.3f} {:.3f} {:.3f}, fog {} {} {} {}",
              draw.kind == NGL_VK_SEA_TILE ? "tile" : "sheet", draw.world[12], draw.world[13], draw.world[14],
              draw.height, draw.step_share, draw.tiles_end, draw.seconds, draw.view_projection[14], draw.shore[0],
              draw.shore[1], draw.shore[2], draw.bump[0], draw.bump[1], draw.foam[0], draw.foam[1], draw.foam[2],
              draw.mirror[0], draw.mirror[1], draw.mirror[2], draw.sky_color[0], draw.sky_color[1], draw.sky_color[2],
              draw.sun_color[0], draw.sun_color[1], draw.sun_color[2], draw.fog[0], draw.fog[1], draw.fog[2],
              draw.fog[3]);
}

// How many draws went in and what became of them: a line for every kFramesInALogLine frames that had some sea. (The
// line counts frames only to keep the log short; nothing that is drawn depends on it.)
void SeaWater::LogNowAndThen() {
  if (kept_.empty() && left_out_.empty()) {  // a frame without any sea
    lights_draws_ = 0;
    return;
  }
  if (++frames_with_sea_ < kFramesInALogLine) return;
  ngl_vk_sea_water_counts drawn{};
  ngl_vk_take_sea_water_counts(&drawn);
  std::string reasons;
  for (const auto& [reason, count] : left_out_) reasons += "; " + std::to_string(count) + " x " + reason;
  REXLOG_INFO("waw: native side: sea: over {} frames {} draws handed over; the renderer drew {} sheets and {} tiles, "
              "kept them out of {} cut-outs and left out {}; not handed over: {}{}; "
              "{} draws of the effects' lights, which it doesn't mirror",
              frames_with_sea_, handed_over_, drawn.sheets, drawn.tiles, drawn.cut_outs, drawn.left_out,
              left_out_.empty() ? "none" : "", reasons, lights_draws_);
  left_out_.clear();
  handed_over_ = lights_draws_ = 0;
  frames_with_sea_ = 0;
}

}  // namespace waw::native

#endif  // WAW_NGL_VK
