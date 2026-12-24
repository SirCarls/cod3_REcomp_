// ngl_side/solid_threads/draw_notes.inc: class DrawNotes, what is remembered about a frame's draws by their number.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// Notes that ngl_vk's draw has no room for, each kept under the draw's number in the frame's list. A part of the list
// made on its own keeps its own notes, numbered from 0, and Join puts them behind the ones before. The room is kept
// from frame to frame.
class DrawNotes {
 public:
  // rn47z: where the game's lighting takes an object to be (0x82142360: the object's matrix times the first three
  // floats of its surface, the surface's middle in its own space). [3] is 1 when it was read.
  using Place = std::array<float, 4>;

  void NotePlace(size_t draw, const Place& place) { At(places_, draw) = place; }
  const float* PlaceOf(size_t draw) const {  // null: not read
    return draw < places_.size() && places_[draw][3] > 0.0f ? places_[draw].data() : nullptr;
  }

  // rn84a: a draw that takes no moving point light (cod3_debug_ngl_side_moving_lights_skip: the foliage shader's, the
  // trees' parts). Kept with its mesh and color map: a draw with others under that number is not the one noted.
  void NotePlant(size_t draw, const ngl_vk_mesh_draw& d, bool plant) {
    if (!plant && draw >= plants_.size()) return;  // (past the end: not a plant anyway)
    At(plants_, draw) = Plant{d.mesh, d.texture, plant};
  }
  bool IsPlant(size_t draw, const ngl_vk_mesh_draw& d) const {
    if (draw >= plants_.size()) return false;
    const Plant& p = plants_[draw];
    return p.plant && p.mesh == d.mesh && p.texture == d.texture;
  }

  // A draw whose light was made from its own list (takelight): the frame's moving point lights leave it as it is,
  // because its point light is the one the game chooses.
  void NoteGameLit(size_t draw, bool lit) {
    if (lit) At(game_lit_, draw) = 1;
  }
  bool GameLit(size_t draw) const { return draw < game_lit_.size() && game_lit_[draw] != 0; }

  // Forgets the draws from this number on: the next draws take their numbers.
  void ForgetFrom(size_t draw) {
    places_.resize(std::min(places_.size(), draw));
    plants_.resize(std::min(plants_.size(), draw));
    game_lit_.resize(std::min(game_lit_.size(), draw));
  }
  void Clear() { ForgetFrom(0); }

  // Takes over the notes of a part's first `draws` draws, which got the numbers from `first` on.
  void Join(const DrawNotes& part, size_t first, size_t draws) {
    Append(places_, part.places_, first, draws);
    Append(plants_, part.plants_, first, draws);
    Append(game_lit_, part.game_lit_, first, draws);
  }
  bool operator==(const DrawNotes&) const = default;

 private:
  struct Plant {
    uint32_t mesh = 0, texture = 0;
    bool plant = false;
    bool operator==(const Plant&) const = default;
  };

  template <typename Note>
  static Note& At(std::vector<Note>& notes, size_t draw) {
    if (notes.size() <= draw) notes.resize(draw + 1);
    return notes[draw];
  }
  template <typename Note>
  static void Append(std::vector<Note>& notes, const std::vector<Note>& part, size_t first, size_t draws) {
    const size_t count = std::min(part.size(), draws);
    if (!count) return;
    notes.resize(first);
    notes.insert(notes.end(), part.begin(), part.begin() + static_cast<std::ptrdiff_t>(count));
  }

  std::vector<Place> places_;
  std::vector<Plant> plants_;
  std::vector<uint8_t> game_lit_;
};
DrawNotes g_draw_notes;  // the frame's being built, on the one thread that builds it

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
