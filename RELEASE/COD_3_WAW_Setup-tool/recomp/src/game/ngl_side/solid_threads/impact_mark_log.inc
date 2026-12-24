// ngl_side/solid_threads/impact_mark_log.inc: class ImpactMarkLog, the log's line about the impact marks.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// The "im1" line (cod3_debug_ngl_side, every 5 s of real time, so the same at every frame limit and with no picture
// frame needed): the impact-mark nodes the lists held, how many were drawn and how many marks that was, and why any was
// left out. (Added 2026-12-07: the reasons had reached the log only on picture frames, before any shot.)
//
// The drawing thread says before a frame's solids whether the line is written. While it is, the solids are made on one
// thread (SolidRuns::NeedsOneThread), so plain numbers and a plain map will do. While it isn't, nothing is counted:
// several threads would write the same map at once.
class ImpactMarkLog {
 public:
  static ImpactMarkLog& Shared() {
    static ImpactMarkLog log;
    return log;
  }

  void CountFromNow(bool on) { counting_ = on; }
  void LeftOut(const std::string& why) {
    if (counting_) ++left_out_[why];
  }
  void Drawn(uint64_t marks) {
    if (!counting_) return;
    ++drawn_;
    marks_ += marks;
  }

  // The drawing thread, after a frame's solids. True when it wrote its line.
  bool Frame(uint64_t frame, int nodes_this_frame) {
    if (!counting_) return false;
    ++frames_;
    if (nodes_this_frame > 0) ++frames_with_;
    nodes_ += static_cast<uint64_t>(std::max(0, nodes_this_frame));
    const auto now = std::chrono::steady_clock::now();
    if (last_.time_since_epoch().count() == 0) last_ = now;
    if (now - last_ < std::chrono::seconds(5)) return false;
    last_ = now;
    std::string why;
    for (const auto& [reason, n] : left_out_) why += (why.empty() ? "" : ", ") + reason + " x" + std::to_string(n);
    REXLOG_INFO("cod3: ngl side: im1 frame {}: impact marks over {} frames: {} cdDynamicDecal nodes in the lists ({} "
                "frames with any), {} drawn natively ({} marks; cod3_native_impact_marks {}), left out: {}",
                frame, frames_, nodes_, frames_with_, drawn_, marks_,
                REXCVAR_GET(cod3_native_impact_marks) ? "on" : "off", why.empty() ? "none" : why);
    nodes_ = drawn_ = marks_ = frames_ = frames_with_ = 0;
    left_out_.clear();
    return true;
  }

 private:
  bool counting_ = false;
  uint64_t nodes_ = 0, drawn_ = 0, marks_ = 0, frames_ = 0, frames_with_ = 0;
  std::map<std::string, uint64_t> left_out_;
  std::chrono::steady_clock::time_point last_{};
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
