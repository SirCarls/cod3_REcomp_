// ngl_side/records/sampler_parameter.inc: class SamplerParameter, a shader parameter that names a texture.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// What a sampler parameter's texture variable name says about its texture (side208)
enum NameKind : uint16_t {
  kNameEnv = 1,
  kNameSpecular = 2,
  kNameNormal = 4,
  kNameSecondColor = 8,
  kNameColor = 16,
  kNameOther = 32,
  kNameFabricMask = 64,
  kNameNormalSwatch = 128,
  kNameNoiseSwatch = 256,
  kNameScratch = 512,
  kNameDetail = 1024,
  kNameReflectionCube = 2048,
  kNameOverlay = 4096,
};

// side33: a sampler parameter's +0x28 points at its sampler state as the effect's own text ("Texture=<Normal_Map_
// Texture>; AddressU = Wrap; ..."), so the texture variable's name tells the maps apart.
class SamplerParameter {
 public:
  SamplerParameter(uint8_t* base, uint32_t address)
      : base_(base), address_(address), text_(Readable(address) ? g::ReadU32(base, address + kText) : 0) {}

  bool IsLightmap() const { return address_ == ConsolePlaces::kLightmapParameter; }

  // The texture variable's name, "" when there is none
  std::string TextureName() const {
    constexpr uint32_t kMost = 160;
    std::string start;
    for (uint32_t k = 0; HasText() && k < kMost && Readable((text_ + k) & ~3u); ++k) {  // Readable: a word's address
      const uint8_t c = *g::At(base_, text_ + k);  // [rexglue-native/win-port] g::At
      if (c < 0x20 || c > 0x7E) break;
      start += static_cast<char>(c);
    }
    size_t from, to;
    if (!FindTexture(start, &from, &to)) return "";
    return start.substr(from + kTextureKey.size(), to - from - kTextureKey.size());
  }
  // The same for the logs, where the lightmap's parameter has no name of its own
  std::string LogName() const { return IsLightmap() ? "(lightmap)" : TextureName(); }

  // The state text without the texture's name ("AddressU = Wrap; MinFilter = Linear; ..."), "" when there is none
  std::string StateText() const {
    constexpr uint32_t kMost = 240;
    std::string state;
    for (uint32_t k = 0; HasText() && k < kMost && Readable((text_ + k) & ~3u); ++k) {
      const uint8_t c = *g::At(base_, text_ + k);
      if (c == 0) break;
      const char shown = c < 0x20 || c > 0x7E ? ' ' : static_cast<char>(c);
      if (shown == ' ' && (state.empty() || state.back() == ' ')) continue;  // one space for a run of blanks
      state += shown;
    }
    size_t from, to;
    if (FindTexture(state, &from, &to)) state.erase(from, to - from + 1);
    return state;
  }

  // What the texture variable's name says (NameKind bits)
  uint16_t Kinds() const {
    static thread_local TextAnswers<uint16_t> answers;
    return Told(answers, [this] { return KindsOf(TextureName()); });
  }

  // Something the text says, worked out once for each parameter and text
  template <typename Answer, typename WorkOut>
  Answer Told(TextAnswers<Answer>& answers, WorkOut&& work_out) const {
    return answers.Of(base_, address_, text_, std::forward<WorkOut>(work_out));
  }

 private:
  static constexpr uint32_t kText = 0x28;
  static constexpr std::string_view kTextureKey = "Texture=<";

  bool HasText() const { return Pointer(text_) && Readable(text_); }
  static bool FindTexture(const std::string& text, size_t* from, size_t* to) {
    *from = text.find(kTextureKey);
    *to = *from == std::string::npos ? *from : text.find('>', *from);
    return *to != std::string::npos;
  }
  static uint16_t KindsOf(const std::string& name) {
    return (EnvMapName(name) ? kNameEnv : 0) | (SpecularMapName(name) ? kNameSpecular : 0) |
           (NormalMapName(name) ? kNameNormal : 0) | (SecondColorMapName(name) ? kNameSecondColor : 0) |
           (ColorMapName(name) ? kNameColor : 0) | (OtherMapName(name) ? kNameOther : 0) |
           (FabricMaskName(name) ? kNameFabricMask : 0) | (NormalSwatchName(name) ? kNameNormalSwatch : 0) |
           (NoiseSwatchName(name) ? kNameNoiseSwatch : 0) | (ScratchName(name) ? kNameScratch : 0) |
           (DetailName(name) ? kNameDetail : 0) | (ReflectionCubeName(name) ? kNameReflectionCube : 0) |
           (OverlayName(name) ? kNameOverlay : 0);
  }

  uint8_t* const base_;
  const uint32_t address_, text_;
};

}  // namespace
}  // namespace cod3::ngl_side
