// ngl_side/odd_light_notes.inc: names the moving lights that hold a value that isn't a finite number (class OddLightNotes).
// Not compiled on its own: ngl_side.cpp includes it before 16_surface_corners.inc, which reports to it.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [world-gaps] 2026-12-22: the console draws an object whatever its lights hold (SimpleUploadOf's note); such a light
// is still worth a line in the log, because it tells where the value came from: the light itself, or the object's own
// scale. Each light and object pair is named once, and at most kNamedMost of them in a run.
class OddLightNotes {
 public:
  static OddLightNotes& Shared() {
    static OddLightNotes notes;
    return notes;
  }

  void Tell(uint8_t* base, uint32_t light_node, uint32_t object, const float (&way)[3], const float (&color)[3]) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (named_.size() >= kNamedMost) return;
    const uint32_t light = g::ReadU32(base, light_node + kLightData);
    if (!named_.insert((static_cast<uint64_t>(light) << 32) | g::ReadU32(base, object + kObjectModel)).second) return;
    const uint32_t scale = g::ReadU32(base, object + kObjectScale);
    REXLOG_INFO("cod3: ngl side: odd light: kind {}, way {} {} {}, color {} {} {}, its data {:08X}: {}; object {:08X} "
                "at {} {} {}, scale block: {}", g::ReadU32(base, light_node + kLightKind), way[0], way[1], way[2],
                color[0], color[1], color[2], light, Pointer(light) ? Words(base, light, 12) : "none", object,
                g::ReadF32(base, object + 0x30), g::ReadF32(base, object + 0x34), g::ReadF32(base, object + 0x38),
                Pointer(scale) ? Words(base, scale, 8) : "none");
  }

 private:
  static constexpr size_t kNamedMost = 32;
  static constexpr uint32_t kLightKind = 0x28, kLightData = 0x2C;    // a light node's kind and data (LightRecord)
  static constexpr uint32_t kObjectModel = 0x80, kObjectScale = 0x88;  // an object's model and scale block

  std::mutex mutex_;
  std::unordered_set<uint64_t> named_;  // light data, model
};

#endif
}  // namespace
}  // namespace cod3::ngl_side
