// ngl_side/hd_pictures/texture_pack.inc: which file of the HD pack or the player's own pack replaces which texture.
// Not compiled on its own: ngl_side.cpp includes it after 04_xenos_texture_decode.inc.
//
// The setup tool rips every texture, upscales the color maps into data/cod3/hd_textures/ and builds the player's own
// pictures into data/cod3/user_textures/ (docs/TEXTURE_REPLACEMENT.md, game/hd_textures.h). A texture is known by a hash
// of its largest level's blocks (TextureKeyFetch), as in the packs' index.tsv. The GPU emulation takes the same packs
// (SDK patch 0016).

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

// One line of a pack's index: the file that takes a texture's place.
struct PackEntry {
  std::filesystem::path file;
  uint32_t width, height, format;  // the game's own texture; the file has the same format and may be larger
  bool user;                       // from the player's own pack
};

// Which of the packs' pictures may be used now. In the campaign all of them; in a multiplayer match what
// cod3_mp_texture_policy says: "off" none, "insignia" only the world insignia on a fixed list and only from the
// player's own pack, anything else all. A texture made before the policy changes keeps its picture.
class PackRules {
 public:
  static PackRules Now() {
    if (!hd::IsMultiplayerMode()) return PackRules(Allowed::kAll);
    std::string policy = rex::cvar::GetFlagByName("cod3_mp_texture_policy");
    for (char& c : policy) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return PackRules(policy == "off" ? Allowed::kNone : policy == "insignia" ? Allowed::kInsignia : Allowed::kAll);
  }

  bool Allow(uint64_t key, const PackEntry& entry) const {
    if (allowed_ != Allowed::kInsignia) return allowed_ == Allowed::kAll;
    if (!entry.user) return false;
    size_t count = 0;
    const uint64_t* keys = hd::MultiplayerInsigniaKeys(count);
    return std::find(keys, keys + count, key) != keys + count;
  }

 private:
  enum class Allowed { kAll, kInsignia, kNone };
  explicit PackRules(Allowed allowed) : allowed_(allowed) {}
  Allowed allowed_;
};

// The HD pack and the player's own pack, read once and never changed, so any thread may ask.
class TexturePack {
 public:
  static const TexturePack& InUse() {
    static const TexturePack* const pack = new TexturePack;  // never destroyed: the loader's threads read it to the end
    return *pack;
  }

  bool empty() const { return entries_.empty(); }

  const PackEntry* Find(uint64_t key) const {
    const auto found = entries_.find(key);
    return found == entries_.end() ? nullptr : &found->second;
  }

 private:
  static constexpr uintmax_t kLargestIndex = uintmax_t{64} << 20;

  // A pack in use is read where hd_textures.cpp found it: it sets the SDK's settings to that folder, as the command
  // line does for a test, so the native renderer and the GPU emulation always take the same packs.
  TexturePack() {
    const HdTextures hd_state = GetHdTextures(), user_state = hd::GetUserTextures();
    if (IsInUse(hd_state)) ReadChosen("texture_replacement_path", false);
    if (IsInUse(user_state)) ReadChosen("texture_replacement_user_path", true);  // the second, so its files win
    if (empty()) {
      REXLOG_INFO("cod3: ngl side: no texture pack in use (HD textures: {}; user textures: {})",
                  DescribeHdTextures(hd_state),
                  user_state == HdTextures::kNoPack ? "no pack (data/cod3/user_textures)"
                                                    : DescribeHdTextures(user_state));
    }
  }

  static bool IsInUse(HdTextures state) { return state == HdTextures::kOn || state == HdTextures::kCommandLine; }

  void ReadChosen(const char* setting, bool user) {
    const std::string chosen = rex::cvar::GetFlagByName(setting);
    if (!chosen.empty()) Read(cod3::Utf8ToPath(chosen), user);
  }

  void Read(const std::filesystem::path& folder, bool user) {
    const std::filesystem::path index = folder / "index.tsv";
    std::error_code error;
    if (std::filesystem::file_size(index, error) > kLargestIndex || error) {
      REXLOG_WARN("cod3: ngl side: {} pack not read: {} ({})", user ? "user" : "HD", cod3::PathToUtf8(index),
                  error ? error.message() : std::string("larger than 64 MB"));
      return;
    }
    std::ifstream lines(index);
    std::string line;
    int taken = 0;
    while (std::getline(lines, line)) taken += TakeLine(line, folder, user);
    REXLOG_INFO("cod3: ngl side: {} pack: {} textures ({})", user ? "user" : "HD", taken, cod3::PathToUtf8(folder));
  }

  // key, width, height, format, file, with a tab between them
  bool TakeLine(std::string& line, const std::filesystem::path& folder, bool user) {
    if (!line.empty() && line.back() == '\r') line.pop_back();  // an index written on Windows
    if (line.empty() || line[0] == '#') return false;
    std::vector<std::string> field;
    size_t from = 0;
    for (size_t tab; (tab = line.find('\t', from)) != std::string::npos; from = tab + 1)
      field.push_back(line.substr(from, tab - from));
    field.push_back(line.substr(from));
    if (field.size() < 5 || field[0].size() != 16 || !IsPlainFileName(field[4])) return false;
    char* end = nullptr;
    const uint64_t key = std::strtoull(field[0].c_str(), &end, 16);
    if (*end) return false;
    const auto number = [&](size_t n) { return static_cast<uint32_t>(std::strtoul(field[n].c_str(), nullptr, 10)); };
    entries_[key] = PackEntry{folder / field[4], number(1), number(2), number(3), user};
    return true;
  }

  // Relative, no "..", no backslash, drive letter or control character (as the SDK's IsPlainPackFile).
  static bool IsPlainFileName(const std::string& name) {
    if (name.empty() || name.size() > 255 || name[0] == '/') return false;
    for (const char c : name) {
      if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':') return false;
    }
    return name.find("..") == std::string::npos;
  }

  std::unordered_map<uint64_t, PackEntry> entries_;
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
