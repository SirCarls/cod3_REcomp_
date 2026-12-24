// ngl_side/solid_threads/suns_seen.inc: class SunsSeen, the suns the solids' nodes had.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// While the solids are made, their suns are noted here. HandOver then gives them to the frame: the last one a node had
// (g_sun), how many nodes had each (g_sun_counts, for PickCommonSun) and the last way a light set's sun travels
// (g_sun_way). Parts of the list handed over in the list's order leave what one walk through it leaves.
class SunsSeen {
 public:
  explicit SunsSeen(const Sun& last = Sun()) : last_(last) {}

  // front: the gun has its own light, so its suns don't count for the common one (rn57k).
  void Note(const Sun& sun, bool front) {
    last_ = sun;
    seen_ = true;
    if (!front) CountSun(sun, counts_);
  }
  void NoteWay(const float (&way)[3]) {
    std::memcpy(way_, way, sizeof way_);
    way_known_ = true;
  }
  const Sun& last() const { return last_; }

  void HandOver() const {
    if (seen_) g_sun = last_;
    for (const auto& [key, seen] : counts_) {
      SunCount& one = g_sun_counts[key];
      if (one.count == 0) one.sun = seen.sun;
      one.count += seen.count;
    }
    if (way_known_) {
      std::memcpy(g_sun_way, way_, sizeof g_sun_way);
      g_sun_way_known = true;
    }
  }

 private:
  Sun last_;
  bool seen_ = false;
  std::unordered_map<uint64_t, SunCount> counts_;
  float way_[3] = {};
  bool way_known_ = false;
};

}  // namespace
}  // namespace cod3::ngl_side
