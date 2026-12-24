// ngl_side/world_light_gates.inc: which moving lights reach a surface of the world (class WorldLightGates).
// Not compiled on its own: ngl_side.cpp includes it before 22_solid_draws.inc, which asks it.

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// [clock-effects-audit] 2026-12-22: the gate byte of a world surface's lights of kinds 1, 3 and 4: the byte the
// Renders of cdWorld and WorldBlend find on their stack (oldclasses batch 3's note, at WorldLightsOf). The game's
// render job hands it in as each Render is entered; the frame builder asks for the same surface's in the list drawn
// before (p16::Want), because the native frame is built before the game has drawn its own list.
// Root cause it removes: the 12-08 table was asked by the node's address, but a node (and its object) is a record of
// one list, written into the half of the game's scratch memory the list before did not use, so the address was never
// there: in a 3-player run 38 of 38 world surfaces near the sun's light (a kind 3) went without all of their moving
// lights, muzzle flashes and explosions included. A surface is told here by what stays the same from list to list: its
// mesh part, its object's place and the part of the screen its player's view fills. One that moved since is found
// by its mesh part and view alone.
// Not covered: the byte can differ from one list to the next (it is what earlier Renders left on the stack), so the
// first frame after such a change shows the answer of the list before; and a surface's first list has none (counted).
class WorldLightGates {
 public:
  static constexpr int kNotKept = -1;

  static WorldLightGates& Shared() {
    static WorldLightGates gates;
    return gates;
  }

  // The game's render job, as one of the two Renders is entered: the list being drawn, the Render's node (r3) and the
  // scene render's stack pointer (r1).
  void Keep(uint8_t* base, uint64_t list, uint32_t node, uint32_t stack) {
    if (!Pointer(node) || stack < kGateBelowCaller || !REXCVAR_GET(cod3_native_world_dynamic_lights)) return;
    Surface surface;
    if (!Describe(base, View(base, g::ReadU32(base, kCurrentScene)), g::ReadU32(base, node + kNodeObject),
                  g::ReadU32(base, node + kNodeSurface), surface)) {
      return;
    }
    const uint8_t byte = *g::At(base, stack - kGateBelowCaller);
    std::lock_guard<std::mutex> lock(mutex_);
    Write(list, surface, byte);
    Write(list, surface.Anywhere(), byte);
  }

  // The frame builder: the byte (0-255) that `list` had for a surface of scene's view, or kNotKept.
  int Find(uint8_t* base, uint64_t list, uint32_t scene, uint32_t object, uint32_t mesh_part) {
    Surface surface;
    if (!Describe(base, View(base, scene), object, mesh_part, surface)) return kNotKept;
    std::lock_guard<std::mutex> lock(mutex_);
    const int byte = Read(list, surface);
    return byte != kNotKept ? byte : Read(list, surface.Anywhere());
  }

  // How many bytes found no room in their list's table
  uint64_t WithoutRoom() const { return without_room_.load(std::memory_order_relaxed); }

 private:
  static constexpr uint32_t kGateBelowCaller = 120;     // the light record's byte +0x28 in both Renders' frames
  static constexpr uint32_t kLists = 4, kSlots = 8192;  // (two entries a surface: at its place, and wherever it is)
  static constexpr uint32_t kProbes = 64;               // how far from its slot an entry may lie

  struct Surface {
    uint32_t mesh_part = 0;  // node +0x10
    uint32_t view = 0;       // the view's part of the screen, in eighths (0: the whole screen)
    uint32_t place[3] = {};  // the object's place (+0x30), bit for bit
    bool anywhere = false;   // place not told

    bool operator==(const Surface&) const = default;
    Surface Anywhere() const { return {mesh_part, view, {}, true}; }
    uint32_t Slot() const {
      uint32_t mixed = (mesh_part >> 4) * 2654435761u ^ view * 40503u;
      for (uint32_t word : place) mixed = (mixed ^ word) * 16777619u;
      return (mixed ^ mixed >> 15) % kSlots;
    }
  };
  struct Entry {
    uint64_t list = ~uint64_t{0};  // the list it was written in; an older one's entry is free
    Surface surface;
    uint8_t byte = 0;
  };

  static uint32_t View(uint8_t* base, uint32_t scene) {
    float part[4];
    if (!Pointer(scene) || !Readable(scene + kSceneProjection + 4 * 12) || !SplitPart(base, scene, part)) return 0;
    uint32_t view = 0;
    for (float edge : part) view = view << 4 | static_cast<uint32_t>(std::lround(edge * 8.0f));
    return view;
  }

  static bool Describe(uint8_t* base, uint32_t view, uint32_t object, uint32_t mesh_part, Surface& out) {
    if (!Pointer(object) || !Readable(object + 0x38)) return false;
    out = {mesh_part, view, {}, false};
    for (uint32_t k = 0; k < 3; ++k) out.place[k] = g::ReadU32(base, object + 0x30 + 4 * k);
    return true;
  }

  void Write(uint64_t list, const Surface& surface, uint8_t byte) {
    auto& table = tables_[list % kLists];
    uint32_t at = surface.Slot();
    for (uint32_t probe = 0; probe < kProbes; ++probe, at = (at + 1) % kSlots) {
      if (table[at].list == list && !(table[at].surface == surface)) continue;
      table[at] = {list, surface, byte};
      return;
    }
    without_room_.fetch_add(1, std::memory_order_relaxed);
  }

  int Read(uint64_t list, const Surface& surface) const {
    const auto& table = tables_[list % kLists];
    uint32_t at = surface.Slot();
    for (uint32_t probe = 0; probe < kProbes && table[at].list == list; ++probe, at = (at + 1) % kSlots) {
      if (table[at].surface == surface) return table[at].byte;
    }
    return kNotKept;
  }

  std::mutex mutex_;
  std::array<std::array<Entry, kSlots>, kLists> tables_;
  std::atomic<uint64_t> without_room_{0};
};

namespace p16 {
uint64_t Want(uint64_t frame);  // (24_menu_blur_vulkan_start_post_effects.inc) the list whose records a frame reads
}

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
