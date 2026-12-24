// ngl_side/solid_threads/draw_list_check.inc: class DrawListCheck, a frame's draws made twice and compared.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// Compares two makings of the same frame's draws word for word, for the debug settings that make them twice. The
// first differences get a line each; Report sums up every 10 seconds.
class DrawListCheck {
 public:
  // name starts each line; one and other say which making is which.
  DrawListCheck(const char* name, const char* one, const char* other) : name_(name), one_(one), other_(other) {}

  // same_start: how many draws at the front of both lists were not made twice.
  void Compare(uint64_t frame, const std::vector<ngl_vk_mesh_draw>& one, const std::vector<ngl_vk_mesh_draw>& other,
               size_t same_start) {
    ++checked_;
    if (one.size() != other.size()) {
      ++other_count_;
      if (said_++ < kLinesInFull)
        REXLOG_INFO("cod3: {}: frame {}: {} draws {}, {} {}", name_, frame, one.size() - same_start, one_,
                    other.size() - same_start, other_);
      return;
    }
    for (size_t i = same_start; i < one.size(); ++i) CompareDraw(frame, i - same_start, one[i], other[i]);
  }

  // Whether it was time for the summary.
  bool Report() {
    const auto now = std::chrono::steady_clock::now();
    if (now - reported_ < std::chrono::seconds(10)) return false;
    reported_ = now;
    std::string words;
    for (size_t w = 0; w < kWords; ++w) {
      if (by_word_[w]) words += " +" + std::to_string(4 * w) + ":" + std::to_string(by_word_[w]);
    }
    REXLOG_INFO("cod3: {}: {} frames, {} with another number of draws; {} draws compared, {} differ; by byte:{}", name_,
                checked_, other_count_, draws_, differ_, words.empty() ? " none" : words);
    return true;
  }

 private:
  static constexpr size_t kWords = sizeof(ngl_vk_mesh_draw) / 4;
  static constexpr uint64_t kLinesInFull = 12;

  void CompareDraw(uint64_t frame, size_t number, const ngl_vk_mesh_draw& one, const ngl_vk_mesh_draw& other) {
    ngl_vk_mesh_draw mine = one, theirs = other;
    if (mine.corners && theirs.corners) mine.corners = theirs.corners = 1;  // each making takes new room for corners
    uint32_t a[kWords], b[kWords];
    std::memcpy(a, &mine, 4 * kWords);
    std::memcpy(b, &theirs, 4 * kWords);
    ++draws_;
    bool same = true;
    for (size_t w = 0; w < kWords; ++w) {
      if (a[w] == b[w]) continue;
      ++by_word_[w];
      if (same && said_++ < kLinesInFull)
        REXLOG_INFO("cod3: {}: frame {} draw {} (mesh {}, texture {}): byte {}: {:08X} {}, {:08X} {}", name_, frame,
                    number, one.mesh, one.texture, 4 * w, a[w], one_, b[w], other_);
      same = false;
    }
    differ_ += !same;
  }

  const char* const name_;
  const char* const one_;
  const char* const other_;
  uint64_t checked_ = 0, other_count_ = 0, draws_ = 0, differ_ = 0, said_ = 0;
  std::array<uint64_t, kWords> by_word_{};
  std::chrono::steady_clock::time_point reported_{};
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
