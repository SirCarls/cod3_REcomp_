// ngl_side/sky_glow_node.inc: the sky's glow of one player's view, kept as the game draws it (class SkyGlowNode).
// Not compiled on its own: ngl_side.cpp includes it after 24_menu_blur_vulkan_start_post_effects.inc, which holds the
// records of each list's views and the function Glow that draws what is kept here. The hook is in ngl_side.cpp.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [split-sky] 2026-12-22: the sky glow's node of one view. Its one job: right after the game's render job has drawn the
// node, it files the glow's lean (how far, and toward which point, the light is drawn out) under the list and the view.
// Root cause it removes: in cod3mp the lean was noted when the node was ADDED to a view's scene (0x820E2880, on the
// game's main thread, while it builds the next list), but filed under the view the render job was DRAWING at that
// moment. Which one that was is chance. A view whose glow was filed under another player's view, or under the whole
// screen, was drawn without its glow in that frame, so its sky went darker for single frames: the sky flickered in
// every split screen, and never with one player. A glow filed under the whole screen also took one of the four places
// of the list's views, so with four players one view could lose its tint, brightness, film grain and motion blur.
// Read here, the scene being drawn is the node's own, so its view is the right one.
// Not covered: the lean's fade is one for all views, as in the game itself.
class SkyGlowNode {
 public:
  // node_data: what the game calls the node's draw with (r3): the node's own copy of the lean in cod3mp, 0 in the
  // campaign, whose draw reads the lean words themselves.
  SkyGlowNode(uint8_t* base, uint32_t node_data) : base_(base), node_data_(node_data) {}

  void KeepForItsView() const {
    float part[4];
    const bool split = CurrentScenePart(base_, part);
    std::lock_guard<std::mutex> lock(p16::g_mutex);
    p16::ListRecord& list = p16::At(g_frames);
    p16::ViewRecord& view = list.views[p16::ViewSlot(list, part, split)];
    view.glow = true;
    view.glow_lean[0] = Amount();
    view.glow_lean[1] = g::ReadF32(base_, kSkyGlowLean + kFade);
    view.glow_lean[2] = g::ReadF32(base_, Toward());
    view.glow_lean[3] = g::ReadF32(base_, Toward() + 4);
  }

 private:
  static constexpr uint32_t kFade = 0xC, kToward = 0x1C;  // from the lean words' start (the amount)
  static constexpr uint32_t kNodeToward = 0, kNodeAmount = 0x10;  // in cod3mp's node: 0x820E2880 copies both there

  bool HasOwnLean() const { return Pointer(node_data_) && Readable(node_data_ + kNodeAmount); }
  float Amount() const { return g::ReadF32(base_, HasOwnLean() ? node_data_ + kNodeAmount : kSkyGlowLean); }
  uint32_t Toward() const { return HasOwnLean() ? node_data_ + kNodeToward : kSkyGlowLean + kToward; }

  uint8_t* base_;
  uint32_t node_data_;
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
