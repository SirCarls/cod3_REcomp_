// ngl_side/look_source.inc: which of a material's two shaders says how a model looks (class LookSource).
// Not compiled on its own: ngl_side.cpp includes it before 07_material_pass_readers.inc, whose readers ask it.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)
// The numbers compiled into the pixel shader of a technique's first pass (with PassPixelLiterals, which says how)
bool TechniqueLiterals(uint8_t* base, uint32_t technique, uint32_t words[32]);
#else
inline bool TechniqueLiterals(uint8_t*, uint32_t, uint32_t[32]) { return false; }
#endif
bool FillValue(float value);  // (07_material_pass_readers.inc)

// [clock-effects-audit] 2026-12-22: CoD3 has its lit shaders twice: "standard_12" reads the sun's shadow map,
// "NoShadows_12" is the same shader without it. The game's node maker (0x82145088) takes the second for an object
// flagged 0x100. In split screen, where the game makes no shadow map, that is every object; with one player it is the
// ones beyond the shadow map's reach.
//
// Root cause this removes: the readers of a look (the guns' metal, the hands, uniforms, skin, helmets, scopes and
// lanterns) know a shader by the numbers compiled into it, by its registers or by its name. The compiler puts those of
// the twin without shadows in other places, so the readers didn't know it and the model was drawn plain: in runs with
// 3 and with 4 players no gun had its metal and no hand its skin in any picture, where the same run with one player
// had both in every picture.
//
// A twin looks as its material's own shader does, so the look is read from that one. The node's state lists both, and
// both take their numbers from the state's one block of values, which the game fills whole for every draw
// (0x82142F20). The light stays the twin's: the sun as its own pass binds it, and no shadow. The material's own shader
// is loaded with the level but may never be drawn: pass_constant_table.inc reads its registers all the same.
//
// Not covered: the soldiers' eyes (ReadLensPass) need the place the sun shines from, which a twin may not name.
class LookSource {
 public:
  // node: Solid::NodeWithPass(), 0 for a record of the old material classes, which has no technique and no state. Such a
  // look has no shader: it is nobody's twin and none of its values can be read.
  LookSource(uint8_t* base, uint32_t node) : base_(base), node_(node), drawn_(DrawnTechnique(base, node)) {}

  uint32_t node() const { return node_; }

  // Whether the game draws the node with the twin without shadows
  bool ForTwin() const { return Technique() != drawn_; }

  // The shader that says the look: how its pass binds its constants (read once, several readers ask), the numbers
  // compiled into it, its registers by their names (as PassRegistersByName), and its effect's name ("standard_7_1")
  const PassBinding& Binding() const {
    if (!binding_) binding_ = TechniqueBinding(base_, node_, Technique());
    return *binding_;
  }
  bool Literals(uint32_t words[32]) const { return TechniqueLiterals(base_, Technique(), words); }
  void Registers(const char* reader, const PassRegisterWant* want, int count, uint32_t* into) const {
    TechniqueRegistersByName(base_, node_, Technique(), reader, want, count, into);
  }
  std::string Effect() const { return TechniqueEffect(base_, Technique()); }

  // The sun, for a look whose shader has it at a register of `look` (its Binding()): its color, the place it shines
  // from, and the two numbers of its shadow (how it fades with the distance, how much of the sun it leaves). For a
  // twin the color and the place are what its own pass binds by the same names, and with no shadow the numbers are 0.
  // False when a value isn't there.
  bool SunColor(const PassBinding& look, uint32_t at, float color[3]) const {
    return ForTwin() ? TwinSun("COD_SHADOW_PROJCOLOR", color) : ReadBound(base_, look, at, color, 3);
  }
  bool SunPlace(const PassBinding& look, uint32_t at, float place[3]) const {
    return ForTwin() ? TwinSun("position_Light0", place) : ReadBound(base_, look, at, place, 3);
  }
  bool ShadowNumber(const PassBinding& look, uint32_t at, float* number) const {
    if (!ForTwin()) return ReadBound(base_, look, at, number, 1);
    *number = 0.0f;
    return true;
  }

 private:
  // The material's own technique when the node is drawn with that one's twin, else the one it is drawn with
  uint32_t Technique() const {
    if (!technique_) technique_ = FindTechnique();
    return *technique_;
  }

  uint32_t FindTechnique() const {
    constexpr const char kWithShadows[] = "standard_", kWithout[] = "NoShadows_";
    const std::string twin = TechniqueEffect(base_, drawn_);
    if (twin.compare(0, sizeof kWithout - 1, kWithout) != 0) return drawn_;
    const uint32_t own = MaterialTechnique(base_, node_);
    const bool same_shader = own && TechniqueEffect(base_, own) == kWithShadows + twin.substr(sizeof kWithout - 1);
    return same_shader ? own : drawn_;
  }

  // One of the sun's values by the name the twin's own shader gives it
  bool TwinSun(const char* name, float into[3]) const {
    const int at = PassConstantRegister(base_, node_, name);
    return at > 0 && ReadBound(base_, ReadPassBinding(base_, node_), static_cast<uint32_t>(at), into, 3) &&
           !FillValue(into[0]) && !FillValue(into[1]) && !FillValue(into[2]);
  }

  uint8_t* base_;
  uint32_t node_;
  uint32_t drawn_;  // the technique the game draws the node with
  mutable std::optional<uint32_t> technique_;  // the one that says the look, once asked for
  mutable std::optional<PassBinding> binding_;  // and how its pass binds its constants
};

}  // namespace
}  // namespace cod3::ngl_side
