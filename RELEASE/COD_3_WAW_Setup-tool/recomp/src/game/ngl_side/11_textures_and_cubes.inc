// ngl_side/11_textures_and_cubes.inc: part 11 of 33 of ngl_side.cpp, 898 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)
std::filesystem::path ScreenshotFolder() {
  std::error_code error;
#if defined(_WIN32)
  // [rexglue-native] 2026-11-09: the program's path from Windows (no /proc/self/exe there; the working folder may be
  // anywhere)
  std::wstring name(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
  if (length == 0 || length >= name.size()) error = std::make_error_code(std::errc::no_such_file_or_directory);
  name.resize(error ? 0 : length);
  const std::filesystem::path exe(name);
#else
  const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", error);
#endif
  // [acct2-main] 2026-11-14 (owner 12:12 "The censorship with pre-made flags don't show in-game", 12:25 "those
  // errors need fixing as well"): the game folder as cod3_app.cpp's OnConfigurePaths finds it. An AppImage's own
  // folder comes first (APPIMAGE): /proc/self/exe is inside its read-only mount, so from the AppImage the native
  // side read no texture pack at all ("no texture pack in use") and its pictures and dumps went nowhere. Then the
  // program's folder and the one above it (bin/, bin-windows/); the first that has assets/default.xex wins, else
  // the first of them, as there.
  std::vector<std::filesystem::path> roots;
  if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage) {
    roots.push_back(std::filesystem::path(appimage).parent_path());
  }
  if (!error) {
    roots.push_back(exe.parent_path());
    roots.push_back(exe.parent_path().parent_path());
  }
  std::filesystem::path root = roots.empty() ? std::filesystem::current_path() : roots.front();
  for (const std::filesystem::path& candidate : roots) {
    std::error_code missing;
    if (std::filesystem::exists(candidate / "assets" / "default.xex", missing)) {
      root = candidate;
      break;
    }
  }
  // [rexglue-native-io] 2026-11-16: the pictures go where the game keeps its userdata: the game folder, or the
  // player's own folder when that one can't be written (user_root.h, chosen in OnConfigurePaths before this runs).
  if (!cod3::user_root::DataRoot().empty()) root = cod3::user_root::DataRoot();
  std::filesystem::path folder = root / "userdata" / "logs" / "screenshots";
  std::filesystem::create_directories(folder, error);
  return folder;
}

int g_state = 0;  // 0 not started, 1 ready, -1 failed
// side228: an NGL texture's ngl_vk texture and the fetch constant it was made from (a new texture at the same place
// has a different one: cod3_native_forget_level makes it again)
struct CachedTexture {
  uint32_t id = 0;  // 0: not drawable
  bool have_fetch = false;
  uint32_t fetch[6] = {};
  uint64_t retry_at = 0;  // [acct2-bro] 2026-11-28 pools1128: id 0 because ngl_vk refused it: tried again at this frame
};
std::unordered_map<uint32_t, CachedTexture> g_textures;  // NGL texture -> its ngl_vk texture
std::unordered_map<uint32_t, CachedTexture> g_cube_textures;  // rn34: NGL cube texture -> its ngl_vk cube (CubeFor)
uint64_t g_textures_made_again = 0;                       // side228: since the last log line
uint32_t g_forgets = 0;                                   // side228: ngl_vk_forget calls (ColorLookup's statics follow it)
// [rexglue-native] 2026-11-09: what the frame being drawn made new, for LiveFrame's slow-frame line and its totals: the
// textures (MakeTexture: reading the game's picture and its smaller levels, then ngl_vk_texture_levels) and the time
// they took, of it the time in ngl_vk_texture_levels, and the meshes (MeshFor). On LiveFrame's thread.
struct FrameMade {
  uint32_t textures = 0, meshes = 0;
  double texture_ms = 0.0, handed_ms = 0.0;
};
FrameMade g_frame_made;
std::unordered_set<uint32_t> g_cut_out;             // ngl_vk textures with see-through parts (leaves, grass cards)
std::unordered_set<std::string> g_reported;
// [acct2-bro] 2026-11-28 pools1128: which NGL texture holds each ngl_vk number in g_textures (OnTextureReused drops
// it), and what happened to the native pools since the last pool line (LiveFrame, every kDumpEvery frames)
std::unordered_map<uint32_t, uint32_t> g_texture_owner;  // ngl_vk texture -> its key in g_textures
struct PoolTally {
  uint64_t remade = 0;             // textures made again at the same place, their old number given back
  uint64_t reused = 0;             // numbers ngl_vk took back for a new texture (OnTextureReused)
  uint64_t grey_draws = 0;         // draws whose color map couldn't be made (grey, or the debug tint)
  uint64_t meshes_left_out = 0;    // meshes that didn't fit (each left out alone)
  uint64_t frames_2d_clamped = 0;  // frames whose 2D passed ngl_vk's 8192 quads (drawn up to them)
  uint64_t frames_2d_dropped = 0;  // frames drawn without their 2D (its draw failed)
  uint64_t frames_not_drawn = 0;   // frames not drawn at all (the draw without 2D failed too)
};
PoolTally g_pool_tally;

// What the caches here know of an ngl_vk texture by its number.
struct TextureFacts {
  uint32_t owner = 0;    // the NGL texture it was made from (0: none of g_textures')
  bool cut_out = false;  // it has see-through parts
};
TextureFacts FactsOfTexture(uint32_t id) {
  using Answers = SolidAnswers<struct FactsQuestion, uint32_t, TextureFacts>;
  if (const TextureFacts* known = Answers::Find(id)) return *known;
  const RendererTurn turn;
  const auto owner = g_texture_owner.find(id);
  const TextureFacts facts{owner == g_texture_owner.end() ? 0 : owner->second, g_cut_out.count(id) != 0};
  Answers::Keep(id, facts);
  return facts;
}
constexpr uint32_t kMissingGrey = 0x808080u;  // a color map that couldn't be made: a neutral grey
// A texture ngl_vk refused (its table full with this frame's own textures) is tried again this many frames later,
// not kept as not drawable for the rest of the level as a texture that can't be decoded is
constexpr uint64_t kRetryRefusedAfter = 30;
uint64_t g_pool_frame = 0;  // native frames drawn (LiveFrame), for retry_at
// [acct2-bro] 2026-11-28 pools1128 (fix2): a refused texture is tried again only with the reuse on (off, no number
// frees up before a start over, so it stays not drawn as before) and only in a frame in which ngl_vk hasn't refused one
// yet: a frame whose own textures fill the table refuses every retry, each decoded for nothing (run f-ndp, the debug
// pressure at 1750: 99th percentile 178 ms). So a full table costs at most one wasted decode a frame.
uint64_t g_refused_frame = ~0ull;  // the last native frame in which ngl_vk refused a texture for want of room
bool TextureReuseOn() {
#if defined(NGL_VK_TEXTURE_FREE)
  return REXCVAR_GET(cod3_native_texture_reuse);
#else
  return false;
#endif
}
bool RetryRefused(const CachedTexture& c) {
  return !c.id && c.retry_at && g_pool_frame >= c.retry_at && g_refused_frame != g_pool_frame;
}
// A texture ngl_vk just refused (or 0): noted for this frame, and when it is tried again
uint64_t RetryAt(bool refused) {
  if (refused) g_refused_frame = g_pool_frame;
  return refused && TextureReuseOn() ? g_pool_frame + kRetryRefusedAfter : 0;
}
// The first refusal of each kind in a session: one line (from then on they are counted in the pool line)
void FirstRefusal(const char* kind, const std::string& detail) {
  static std::unordered_set<std::string> said;
  if (said.insert(kind).second)
    REXLOG_WARN("cod3: ngl side: first {}: {} (from here on counted in the pool line)", kind, detail);
}
// The caller names an ngl_vk texture in the frame being built: only such textures are reused (ngl_vk_texture_used)
void UsedTexture(uint32_t id) {
  if (!id) return;
  HdPictures::Shared().Used(id);
#if defined(NGL_VK_TEXTURE_FREE)
  ngl_vk_texture_used(id);
#endif
}
// A number no cache here hands out any more: forgotten here and given back to ngl_vk (alive two frames more there)
void GiveTextureBack(uint32_t id) {
  if (!id) return;
  HdPictures::Shared().Gone(id);
  g_cut_out.erase(id);
  g_texture_owner.erase(id);
#if defined(NGL_VK_TEXTURE_FREE)
  ngl_vk_texture_free(id);
#endif
}
// Whether two fetch constants name the same texels (CoD4's SameTexture, recomp_cod4 cod4_native_side.cpp cod4-r14 and
// r16): the address (through the physical mirror), format, endian, size, tiling and pitch, signs, swizzle, levels and
// mip address, not the sampler state (clamps, filters, LOD bias, anisotropy, exponent: read per draw, FetchExponent).
bool SameFetch(const uint32_t* a, const uint32_t* b) {
  constexpr uint32_t kWord0 = 0xFFC003FFu, kWord1 = 0x1FFFFFFFu, kWord3 = 0x00001FFEu, kWord4 = 0x000003FCu,
                     kWord5 = 0x1FFFFE00u;
  return (a[0] & kWord0) == (b[0] & kWord0) && (a[1] & kWord1) == (b[1] & kWord1) && a[2] == b[2] &&
         (a[3] & kWord3) == (b[3] & kWord3) && (a[4] & kWord4) == (b[4] & kWord4) && (a[5] & kWord5) == (b[5] & kWord5);
}

// A texture has see-through parts when at least one texel in 64 has alpha under one half: a color map like that is
// drawn with the alpha test (bushes and grass cards; run side22 drew them as solid cards).
bool HasCutOut(const std::vector<uint8_t>& bgra) {
  size_t clear = 0;
  for (size_t at = 3; at < bgra.size(); at += 4) clear += bgra[at] < 128;
  return clear * 64 >= bgra.size() / 4;
}

// [acct2-bro] 2026-11-07 side160: the world lightmaps' alpha, once each (the first 48, with cod3_debug_ngl_side).
// side158-159 found the native picture too bright at night (falaise) and too dark by day (blkbrn); side165 found why:
// the alpha is how much of the sun reaches there (see cod3_debug_ngl_side_world_light). A world lightmap is a texture
// whose name starts with "lm" (lm0001 ...): its name, or "" when it isn't one.
std::string WorldLightmapName(uint8_t* base, uint32_t texture) {
  const std::string text = GameTexture(base, texture).Name("");
  return Lower(text).rfind("lm", 0) == 0 ? text : "";
}

void LogLightmapAlpha(uint8_t* base, uint32_t texture, const std::vector<uint8_t>& bgra, uint32_t width,
                      uint32_t height) {
  static int shown = 0;
  if (shown >= 48 || !REXCVAR_GET(cod3_debug_ngl_side)) return;
  const std::string text = WorldLightmapName(base, texture);
  if (text.empty()) return;
  const size_t texels = static_cast<size_t>(width) * height;
  if (texels == 0 || bgra.size() < texels * 4) return;
  ++shown;
  double color = 0, alpha = 0, color_by_alpha = 0;
  uint32_t lowest = 255, highest = 0;
  for (size_t i = 0; i < texels; ++i) {
    const uint8_t* t = &bgra[i * 4];
    const double c = (t[0] + t[1] + t[2]) / 3.0;
    color += c;
    alpha += t[3];
    color_by_alpha += c * t[3] / 255.0;
    lowest = std::min<uint32_t>(lowest, t[3]);
    highest = std::max<uint32_t>(highest, t[3]);
  }
  REXLOG_INFO("cod3: ngl side: lightmap {:08X} \"{}\" {}x{}: color mean {:.1f}, alpha mean {:.1f} (lowest {}, "
              "highest {}), color x alpha mean {:.1f}",
              texture, text, width, height, color / texels, alpha / texels, lowest, highest, color_by_alpha / texels);
}

// side165: a texture's fetch exponent (its fetch constant's dword 3, bits 13-18, signed: Xenia's exp_adjust): the GPU
// scales what it fetches by 2^this. The lightmapped world's light is scaled by it (WorldLight), in case a lightmap's
// texture has one; the first 16 asked for (lightmaps and color maps) are logged. (side163-164 read the materials'
// effect parameters, material +0x28: artists' values only (normal_scale, spec_power, detail_repeat ...), no light;
// NOTES 2026-11-07 11:25.)
int FetchExponent(uint8_t* base, uint32_t texture, const char* what) {
  if (!IsTexture(base, texture)) return 0;
  uint32_t fetch[6];
  // [rexglue-native-mem] 2026-11-11: DataU32 for the texture object (game data)
  if (!ReadFetch(base, DataU32(base, texture + kTextureDirect3D), fetch)) return 0;  // [rexglue-native-mem]
  const int raw = static_cast<int>((fetch[3] >> 13) & 0x3F);
  const int exponent = raw >= 32 ? raw - 64 : raw;
  static std::atomic<int> shown{0};
  if (shown.load(std::memory_order_relaxed) < 16 && shown.fetch_add(1, std::memory_order_relaxed) < 16) {
    REXLOG_INFO("cod3: ngl side: {} {:08X}: fetch exponent {} (fetch constant {})", what, texture, exponent,
                Words(base, DataU32(base, texture + kTextureDirect3D) + kFetchConstant, 6));  // [rexglue-native-mem]
  }
  return exponent;
}

// side165: a lightmapped world draw's light (cod3_debug_ngl_side_world_light; ngl_vk.h lightmap_scale): the sun as its
// first light (its color is COD_SHADOW_PROJCOLOR, its way from COD_SHADOW_POSITION, as StateSun reads them), no more
// lights, the up part's share and the lightmap's fetch exponent as a factor. Without a sun known yet, nothing: the
// lightmap doubled, as before.
constexpr float kWorldLightUp = 0.2f;  // the shaders' literal: c255.z in 141294CDC7C97127, c254.x in E72CD0D5E1523920
void WorldLight(uint8_t* base, ngl_vk_mesh_draw& d, const Sun& sun, uint32_t lightmap, uint32_t color_map) {
  if (!sun.ok) return;
  LightWith(d, sun);
  d.extra_light_count = 0;
  d.light_saturate = 0;
  d.lightmap_scale = std::ldexp(1.0f, std::clamp(FetchExponent(base, lightmap, "world lightmap"), -8, 8));
  d.lightmap_up = kWorldLightUp;
  static std::atomic<int> colors_shown{0};  // the color maps' exponents, to see whether those scale too
  if (colors_shown.load(std::memory_order_relaxed) < 8 && colors_shown.fetch_add(1, std::memory_order_relaxed) < 8)
    FetchExponent(base, color_map, "world color map");
}

// side192: whether the texture being made is a sky layer's (SkyDraws), for LogLevelMeans
thread_local bool t_sky_texture = false;

// [rexglue-native-world] 2026-11-11 w1: the cut a tree's leaf map is being made for (TreeDraws sets it around its
// AnyTextureFor; 0: none). MakeTexture scales such a map's alpha by 128.5 / the cut at every level (CutLikeTheGame), so
// ngl_vk's cut at one half passes the texels the game's shaders pass (alpha >= the cut, the game's own smaller levels
// as they are), instead of KeepCoverage's.
thread_local int t_tree_cut = 0;
constexpr int kSpeedTreeCut = 84;  // SpeedTree's alpha test value for a level fully in, of 255
// [acct2-bro] 2026-11-22 rn115a: t_tree_cut kTreeMapAsIs: a tree's leaf map kept as the game's at every level (neither
// scaled here nor KeepCoverage's), its draws carrying the game's own cut (ngl_vk_mesh_draw alpha_cut; the scaling
// can't hold a cut above 167, and a fading level's runs up to 255)
constexpr int kTreeMapAsIs = -1;

#if defined(NGL_VK_ALPHA_CUT)
// [rexglue-native thread2] 2026-12-01 drawcut (flicker1130/drawcut/DRAWCUT.md): a draw's own alpha test as the game's
// pixel shaders make it: `add r0.w, alpha, -ref` then `kill_gt 0, r0.w` (SpeedTree's leaves and fronds 6189945E43D7FBC8
// and F38DD169E44123DB with ref c18 and c255.x 0; the foliage's 958A306F47544AEF with ref c255.x and c255.y 0): a pixel
// dies where 0 > alpha - ref, which for floats is alpha < ref, so it is kept where alpha >= ref, exactly (fp32, the
// fetched alpha as it is: Xenos' ALU compares the filtered value, no 8-bit rounding). With NGL_VK_DRAW_CUT that is
// ngl_vk's GEQUAL, whatever the draw's lights; an older ngl_vk takes alpha_cut (alpha above ref - 0.5 / 255, and only
// on a draw with fewer than four lights).
void KeepAlphaAtLeast(ngl_vk_mesh_draw& d, float ref) {
#if defined(NGL_VK_DRAW_CUT)
  d.cut_func = NGL_VK_CUT_GEQUAL;
  d.cut_ref = ref;
  d.cut_flags = 0;  // the texture's alpha, alpha-tested draws only, not rounded (Xenos)
#else
  d.alpha_cut = ref;
#endif
}
#endif
#if defined(NGL_VK_DRAW_CUT)
// [rexglue-native thread2] 2026-12-01 drawcut: the foliage shader 958A306F47544AEF's c255.x, the bits of its literal
// block (flicker1130/weapon-p1/C5-CONSTANT.md: 3F008081, fp32(128 / 255), read from the shader's own 148-byte block):
// a texel of 128 is kept, 127 isn't
constexpr uint32_t kFoliageKillBits = 0x3F008081u;
#endif

void CutLikeTheGame(std::vector<uint8_t>& top, std::vector<std::vector<uint8_t>>& levels, int cut) {
  const double scale = 128.5 / cut;  // 84 -> 129 (passes ngl_vk's > 128), 83 -> 127 (cut)
  auto scaled = [scale](std::vector<uint8_t>& level) {
    for (size_t at = 3; at < level.size(); at += 4) {
      level[at] = static_cast<uint8_t>(std::min(255.0, std::floor(level[at] * scale + 0.5)));
    }
  };
  scaled(top);
  for (std::vector<uint8_t>& level : levels) scaled(level);
}

// What is done to a cut-out texture's alpha for the draw that asks for it.
AlphaRule AlphaRuleOfDraw(bool blended) {
  if (blended || t_tree_cut == kTreeMapAsIs) return AlphaRule{};
  if (t_tree_cut > 0) return AlphaRule{AlphaRule::Kind::kTreeCut, t_tree_cut};
  return AlphaRule{REXCVAR_GET(cod3_debug_ngl_side_keep_coverage) ? AlphaRule::Kind::kKeepCoverage
                                                                  : AlphaRule::Kind::kAsItIs};
}

// side192: each level's mean color against the top level's, for the sky's textures and for any texture whose smaller
// levels average far from its top level (decoded from the wrong place?); a few lines only
void LogLevelMeans(uint32_t label, const std::vector<uint8_t>& top, uint32_t width, uint32_t height,
                   const std::vector<std::vector<uint8_t>>& levels) {
  static std::atomic<int> sky_shown{0}, odd_shown{0};
  // [rexglue-native] 2026-11-09: only with cod3_debug_ngl_side (was: also in native mode, where every new texture's
  // levels were averaged for a few log lines)
  if (!REXCVAR_GET(cod3_debug_ngl_side) || top.empty()) return;
  auto mean = [](const std::vector<uint8_t>& bgra) {
    uint64_t sum = 0;
    for (size_t i = 0; i + 3 < bgra.size(); i += 4) sum += bgra[i] + bgra[i + 1] + bgra[i + 2];
    const size_t n = bgra.size() / 4;
    return n ? static_cast<double>(sum) / (3.0 * static_cast<double>(n)) : 0.0;
  };
  const double top_mean = mean(top);
  std::string text;
  bool odd = false;
  for (const std::vector<uint8_t>& level : levels) {
    const double m = mean(level);
    if (top_mean > 16.0 && std::fabs(m - top_mean) > 0.15 * top_mean) odd = true;
    char item[16];
    std::snprintf(item, sizeof item, " %.0f", m);
    text += item;
  }
  if (t_sky_texture ? sky_shown.fetch_add(1, std::memory_order_relaxed) >= 16
                    : (!odd || odd_shown.fetch_add(1, std::memory_order_relaxed) >= 40)) {
    return;
  }
  REXLOG_INFO("cod3: ngl side: texture {:08X} {}x{}{}: mean brightness, top level {:.0f}, smaller levels:{}", label,
              width, height, t_sky_texture ? " (sky)" : "", top_mean, text.empty() ? std::string(" none") : text);
}

// An ngl_vk texture for the picture a fetch constant names: the game's own (or a pack's in its place) with its
// smaller levels. label names it in the log (the NGL texture, or the texture's address for a draw's fetch constant).
// blended: the texture is only ever drawn blended (the effects' quads, the sky's layers), never with the alpha test.
// When a pack's picture isn't ready yet it is the game's own, and the pack's takes its place a moment later
// (hd_pictures/hd_pictures.inc).
uint32_t MakeTexture(uint8_t* base, const uint32_t* fetch, uint32_t label, std::string& why, bool blended = false) {
  struct Timed {  // [rexglue-native] 2026-11-09: counted in g_frame_made, however it returns
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ~Timed() {
      ++g_frame_made.textures;
      g_frame_made.texture_ms +=
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
  } timed;
  HdPictures& hd_pictures = HdPictures::Shared();
  const std::optional<PictureWanted> hd_wanted = hd_pictures.WantedFor(base, fetch, AlphaRuleOfDraw(blended));
  if (hd_wanted) {
    if (const HdPictures::Texture ready = hd_pictures.TakeLoadedAhead(*hd_wanted); ready.id) {
      if (!blended && ready.cut_out) g_cut_out.insert(ready.id);
      return ready.id;
    }
  }
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  if (!DecodeFetch(base, fetch, bgra, width, height, why)) return 0;
  LogLightmapAlpha(base, label, bgra, width, height);  // side160
  // [rexglue-native] 2026-11-09 rn10: a texture drawn blended keeps the game's own smaller levels as they are.
  // KeepCoverage (for the alpha test) raised a smoke flipbook's far levels' alpha until each frame of it was a solid
  // square: a far dust cloud became a heap of white-edged squares (owner 14:03: "smoke effects are boxes").
  const bool cut_out = !blended && HasCutOut(bgra);  // from the game's own picture
  {  // side173: the small textures' mean color as decoded (Black Burn's 16 x 16 sky base comes out black natively)
    static int small_shown = 0;
    if (Watching() && width * height <= 256 && small_shown < 24 && !bgra.empty()) {
      ++small_shown;
      uint64_t sum[4] = {};
      for (size_t i = 0; i + 3 < bgra.size(); i += 4)
        for (int k = 0; k < 4; ++k) sum[k] += bgra[i + k];
      const uint64_t n = bgra.size() / 4;
      REXLOG_INFO("cod3: ngl side: small texture {:08X} {}x{} format {} endian {} packed {} tiled {}: mean blue {} "
                  "green {} red {} alpha {}{}",
                  label, width, height, fetch[1] & 0x3F, (fetch[1] >> 6) & 3, (fetch[5] >> 11) & 1, fetch[0] >> 31,
                  sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n, cut_out ? ", cut out" : "");
    }
  }
  static int keys_shown = 0;  // every texture's pack key, to check against the ripper's (hd_keys.tsv, and the
                              // insignia keys in docs/TEXTURE_REPLACEMENT.md)
  uint64_t key;
  uint32_t format;
  // [rexglue-native] 2026-11-09: only with cod3_debug_ngl_side (was: in native mode too, a second read and hash of
  // every new texture for a log line)
  if (REXCVAR_GET(cod3_debug_ngl_side) && keys_shown < 4000 && TextureKeyFetch(base, fetch, key, format)) {
    ++keys_shown;
    REXLOG_INFO("cod3: ngl side: texture {:08X} key {:016x} ({}x{} format {})", label, key, width, height, format);
  }
  OriginalAlpha own_alpha;  // which the pack's picture has to respect
  if (hd_wanted) {
    own_alpha = OriginalAlpha(bgra, width, height);
    if (hd_pictures.IsWaitedFor(*hd_wanted)) {
      if (const uint32_t made = hd_pictures.MakeNow(*hd_wanted, own_alpha)) {
        if (cut_out) g_cut_out.insert(made);
        return made;
      }
    }
  }
  // the smaller levels: the game's own (owner: far textures shimmered with the top level alone); rn63a: a cut-out's
  // are the game's own too (they kept the top level's coverage before)
  std::vector<std::vector<uint8_t>> levels;
  DecodeLevelsFetch(base, fetch, levels);
  LogLevelMeans(label, bgra, width, height, levels);  // side192
  const int32_t level_mode = REXCVAR_GET(cod3_debug_ngl_side_texture_levels);
  if (level_mode == 1) {
    BoxLevels(bgra, width, height, levels);
  } else if (level_mode == 2) {
    levels.clear();
  }
  if (cut_out) AlphaRuleOfDraw(blended).Apply(bgra, levels);
  std::vector<const void*> pictures{bgra.data()};
  for (const std::vector<uint8_t>& level : levels) pictures.push_back(level.data());
  const auto handed_at = std::chrono::steady_clock::now();  // [rexglue-native] 2026-11-09
  const uint32_t id =
      ngl_vk_texture_levels(pictures.data(), static_cast<uint32_t>(pictures.size()), width, height);
  g_frame_made.handed_ms +=
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - handed_at).count();
  static int levels_shown = 0;  // diagnostics: the first textures' level counts
  if (levels_shown < 12) {
    ++levels_shown;
    REXLOG_INFO("cod3: ngl side: texture {:08X} {}x{}: {} levels", label, width, height, pictures.size());
  }
  if (!id) why = "ngl_vk_texture failed";
#if defined(NGL_VK_TEXTURE_FREE)
  if (!id) {  // [acct2-bro] 2026-11-28 pools1128: the first of each kind, once
    static uint64_t full_seen = 0;
    ngl_vk_texture_counts counts{};
    ngl_vk_texture_pool(&counts);
    const std::string detail = std::to_string(width) + "x" + std::to_string(height) + "; ngl_vk holds " +
                               std::to_string(counts.made) + " of " + std::to_string(counts.room) + " textures";
    if (counts.refused_full > full_seen) {
      full_seen = counts.refused_full;
      FirstRefusal("refusal: the native texture table is full", detail);
    } else {
      FirstRefusal("refusal: a native texture couldn't be made", detail);
    }
  }
#endif
  if (id && cut_out) g_cut_out.insert(id);
  if (id && hd_wanted) hd_pictures.AskFor(*hd_wanted, std::move(own_alpha), id);
  return id;
}

uint32_t CachedTextureFor(uint8_t* base, uint32_t texture) {
  if (g::ReadU32(base, texture + kTextureFlags) & kTextureAnimated) {
    const uint32_t frames = g::ReadU32(base, texture + kTextureFrames);
    if (Pointer(frames) && Pointer(g::ReadU32(base, frames))) texture = g::ReadU32(base, frames);
  }
  uint32_t fetch[6];
  // [acct2-bro] 2026-11-28 pools1128: the fetch constant is read and compared every time (was: only with
  // cod3_native_forget_level; POPIN.md D16 confirmed a stale texture here): a texture whose texels changed at a cached
  // texture's place is made again and its old number given back (alive two frames more in ngl_vk); sampler-only
  // changes keep it (SameFetch). Every number handed out is named for ngl_vk's reuse (UsedTexture).
  const bool have_fetch = ReadFetch(base, g::ReadU32(base, texture + kTextureDirect3D), fetch);
  const auto found = g_textures.find(texture);
  if (found != g_textures.end()) {
    // side228: the same place, the same fetch constant: the same picture
    const CachedTexture& c = found->second;
    const bool retry = RetryRefused(c);  // refused before: room now? (fix2: at most one wasted try a frame)
    if (!retry && c.have_fetch == have_fetch && (!have_fetch || SameFetch(c.fetch, fetch))) {
      UsedTexture(c.id);
      return c.id;
    }
    if (!retry) {
      ++g_textures_made_again;
      ++g_pool_tally.remade;
    }
    GiveTextureBack(c.id);
    g_textures.erase(found);
  }
  std::string why = "no Direct3D texture";
  const uint32_t id = have_fetch ? MakeTexture(base, fetch, texture, why) : 0;
  if (!id && g_reported.insert(why).second) {
    REXLOG_INFO("cod3: ngl side: texture {:08X} not drawn: {} (others like it aren't named again)", texture, why);
  }
  CachedTexture& c = g_textures[texture];
  c.id = id;
  c.have_fetch = have_fetch;
  if (have_fetch) std::memcpy(c.fetch, fetch, sizeof fetch);
  c.retry_at = RetryAt(!id && why == "ngl_vk_texture failed");  // [acct2-bro] 2026-11-28 (fix2)
  if (id) {  // [acct2-bro] 2026-11-28 pools1128
    g_texture_owner[id] = texture;
    UsedTexture(id);
  }
  return id;
}

uint32_t TextureFor(uint8_t* base, uint32_t texture) {
  if (!Pointer(texture)) return 0;
  using Answers = SolidAnswers<struct TextureQuestion, uint32_t, uint32_t>;
  if (const uint32_t* id = Answers::Find(texture)) return *id;
  const RendererTurn turn;
  if (const uint32_t* id = Answers::Find(texture)) return *id;  // another thread was given it in the meantime
  const uint32_t id = CachedTextureFor(base, texture);
  Answers::Keep(texture, id);
  return id;
}

// [rexglue-native] 2026-11-09 rn34: cube textures (the guns' environment, CFC45995D1294CCE's tf2). A fetch constant's
// dword 5 bits 9-10 are its dimension (xtex.py's header: 1 2D; 3 a cube).
constexpr uint32_t kDimensionCube = 3;
bool CubeFetch(const uint32_t* fetch) { return ((fetch[5] >> 9) & 3) == kDimensionCube; }

bool IsCubeTexture(uint8_t* base, uint32_t texture) {
  uint32_t fetch[6];
  return Pointer(texture) && IsTexture(base, texture) &&
         ReadFetch(base, g::ReadU32(base, texture + kTextureDirect3D), fetch) && CubeFetch(fetch);
}

// A cube's six faces (Direct3D's order: +x, -x, +y, -y, +z, -z), each its top level as BGRA8 rows. The faces are the
// texture's six slices, one after another, each laid out as a 2D texture's top level (DecodeFetch: tiled, pitch and
// rows rounded up to 32 blocks) and starting on a 4 KB boundary (the GPU's subresource alignment, as Xenia lays slices
// out). Not for a cube small enough that its top level sits in a packed tail (16 texels or less).
bool DecodeCubeFaces(uint8_t* base, const uint32_t* fetch, std::vector<uint8_t> (&faces)[6], uint32_t& size,
                     std::string& why) {
  const bool tiled = (fetch[0] >> 31) != 0;
  const uint32_t pitch = ((fetch[0] >> 22) & 0x1FF) * 32;
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t physical = TexturePage(fetch[1]);
  const uint32_t width = (fetch[2] & 0x1FFF) + 1, height = ((fetch[2] >> 13) & 0x1FFF) + 1;
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  const bool packed = ((fetch[5] >> 11) & 1) != 0;
  Format f;
  if (width != height) {
    why = "a cube whose faces aren't square";
    return false;
  }
  if (packed && width <= 16) {
    why = "a cube small enough to be in a packed tail";
    return false;
  }
  if (!FormatOf(format, &f)) {
    why = "cube format " + std::to_string(format);
    return false;
  }
  const uint32_t blocks = (width + f.block - 1) / f.block;
  uint32_t pitch_blocks = std::max(pitch / f.block, blocks);
  if (tiled) pitch_blocks = (pitch_blocks + 31) & ~31u;
  const uint32_t rows = tiled ? (blocks + 31) & ~31u : blocks;
  const size_t face_bytes = static_cast<size_t>(pitch_blocks) * rows * f.bytes;
  const size_t stride = (face_bytes + 4095) & ~size_t{4095};
  if (stride * 6 > kMaxTextureBytes || physical == 0) {
    why = "cube size or address out of range";
    return false;
  }
  for (uint32_t face = 0; face < 6; ++face) {
    const uint32_t at = physical + static_cast<uint32_t>(stride * face);
    DecodeSurface(GpuPointer(base, GuestAddress(at)), std::min(face_bytes, PhysicalRoom(at)), f, format, endian,
                  swizzle, tiled, pitch_blocks, 0, 0, width, height, faces[face]);
  }
  size = width;
  return true;
}

// [acct2-bro] 2026-11-21 rn104: a cube's own smaller levels, 1 to its fetch constant's last, BGRA8 rows each, from
// where the GPU keeps them as the emulator lays them out (its texture util's GetGuestTextureLayout, read): from the
// mip address, a level's six faces one after another, each a tiled surface of the level's side (blocks a row and
// rows rounded up to 32) starting on a 4 KB boundary, then the next level; with packed mips the first level whose
// side is 16 texels or less and every smaller one share one such surface a face, each at GetPackedMipOffset's place
// (DecodeLevelsFetch's, square). False, `levels` empty, when there are none to read this way: no mip address or
// last level, not tiled, a side not a power of two, an unknown format.
bool DecodeCubeLevels(uint8_t* base, const uint32_t* fetch, uint32_t size,
                      std::vector<std::vector<uint8_t>> (&levels)[6]) {
  for (auto& face : levels) face.clear();
  const uint32_t format = fetch[1] & 0x3F, endian = (fetch[1] >> 6) & 3;
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFF;
  const uint32_t log2_size = Log2Ceil(size);
  const uint32_t last = std::min((fetch[4] >> 6) & 0xF, log2_size);
  const uint32_t mip_address = TexturePage(fetch[5]);
  const bool tiled = (fetch[0] >> 31) != 0, packed = ((fetch[5] >> 11) & 1) != 0;
  Format f;
  if (!tiled || !last || !mip_address || !size || (size & (size - 1)) || !FormatOf(format, &f)) return false;
  const uint32_t packed_level = packed ? (log2_size > 4 ? log2_size - 4 : 0) : 32;
  if (packed_level == 0) return false;  // the top level in the packed surface (DecodeCubeFaces refuses it too)
  size_t level_at = 0;                  // the level's surfaces from the mip address
  for (uint32_t level = 1; level <= last; ++level) {
    const uint32_t stored = std::min(level, packed_level);  // the level whose surface it is in
    const uint32_t blocks = (std::max(1u, size >> stored) + f.block - 1) / f.block;
    const uint32_t pitch = (blocks + 31) & ~31u;
    const size_t slice = (static_cast<size_t>(pitch) * pitch * f.bytes + 4095) & ~size_t{4095};
    uint32_t x = 0, y = 0;  // texels into the shared surface
    if (level >= packed_level) {
      const uint32_t step = level - packed_level;
      if (step < 3) {
        x = 16u >> step;
      } else {
        y = (1u << (log2_size - packed_level)) >> (step - 2);
      }
    }
    const uint32_t side = std::max(1u, size >> level);
    for (uint32_t face = 0; face < 6; ++face) {
      const size_t from = level_at + slice * face;
      const size_t at = static_cast<size_t>(mip_address) + from;
      if (from > kMaxTextureBytes || PhysicalRoom(at) < slice) {
        for (auto& each : levels) each.clear();
        return false;
      }
      levels[face].emplace_back();
      DecodeSurface(GpuPointer(base, GuestAddress(static_cast<uint32_t>(at))), slice, f, format, endian, swizzle,
                    true, pitch, x / f.block, y / f.block, side, side, levels[face].back());
    }
    if (level < packed_level) level_at += slice * 6;  // a packed surface holds every level after it
  }
  return true;
}

// [acct2-bro] 2026-11-21 rn104 (with cod3_debug_ngl_side): the first 12 cubes made, once each: the fetch constant's
// levels, LOD bias and filters, and level by level the game's own levels' mean (B, G and R) beside the made ones'
// and their mean difference (lines "rn104 cube")
void CubeLevelsReport(uint32_t texture, const uint32_t* fetch, uint32_t size, bool own,
                      const std::vector<std::vector<uint8_t>> (&levels)[6],
                      const std::vector<std::vector<uint8_t>> (&made)[6]) {
  static std::atomic<int> reported{0};
  if (reported.fetch_add(1) >= 12) return;
  std::string text;
  for (size_t level = 0; level < made[0].size(); ++level) {
    double own_sum = 0.0, made_sum = 0.0, apart = 0.0;
    size_t n = 0, n_own = 0;
    for (uint32_t face = 0; face < 6; ++face) {
      if (level >= made[face].size()) continue;
      const std::vector<uint8_t>& m = made[face][level];
      const std::vector<uint8_t>* o = own && level < levels[face].size() ? &levels[face][level] : nullptr;
      for (size_t i = 0; i + 3 < m.size(); i += 4) {
        for (size_t c = 0; c < 3; ++c) {
          made_sum += m[i + c];
          ++n;
          if (o && i + c < o->size()) {
            own_sum += (*o)[i + c];
            apart += std::abs(static_cast<int>((*o)[i + c]) - static_cast<int>(m[i + c]));
            ++n_own;
          }
        }
      }
    }
    char item[80];
    std::snprintf(item, sizeof item, " %zu: %.1f/%.1f |%.1f|", level + 1, n_own ? own_sum / n_own : -1.0,
                  n ? made_sum / n : -1.0, n_own ? apart / n_own : -1.0);
    text += item;
  }
  const int32_t bias = static_cast<int32_t>(fetch[4] << 10) >> 22;  // bits 12-21, signed, in 32nds
  REXLOG_INFO("cod3: ngl side: rn104 cube {:08X}: {}x{}, format {}, packed {}, mip address {:08X}, levels {} to {}, "
              "LOD bias {:.3g}, filter {}{}{}{} (mag min mip aniso); {} of the game's levels read; level: the game's "
              "mean/made's |apart|:{}",
              texture, size, size, fetch[1] & 0x3F, (fetch[5] >> 11) & 1, TexturePage(fetch[5]), (fetch[4] >> 2) & 0xF,
              (fetch[4] >> 6) & 0xF, bias / 32.0, (fetch[3] >> 19) & 3, (fetch[3] >> 21) & 3, (fetch[3] >> 23) & 3,
              (fetch[3] >> 25) & 7, own ? levels[0].size() : 0, text);
}

// An NGL cube texture's ngl_vk cube (ngl_vk_texture_cube): its six faces and their smaller levels averaged from them
// (BoxLevels; [acct2-bro] rn104: by default the game's own, DecodeCubeLevels). With cod3_debug_ngl_side, the first
// two cubes are also saved as a strip of their faces (userdata/logs/screenshots/ngl-side-cube-<address>.ppm), to
// check the faces' order and layout by eye.
uint32_t CachedCubeFor(uint8_t* base, uint32_t texture) {
  uint32_t fetch[6];
  const bool have_fetch = ReadFetch(base, g::ReadU32(base, texture + kTextureDirect3D), fetch);
  const auto found = g_cube_textures.find(texture);
  if (found != g_cube_textures.end()) {
    const CachedTexture& c = found->second;
    // [acct2-bro] 2026-11-28 pools1128: SameFetch, the hand-out named, a changed cube's old number given back, a
    // refused cube tried again
    const bool retry = RetryRefused(c);  // fix2
    if (!retry && c.have_fetch == have_fetch && (!have_fetch || SameFetch(c.fetch, fetch))) {
      UsedTexture(c.id);
      return c.id;
    }
    GiveTextureBack(c.id);
    g_cube_textures.erase(found);
  }
  std::string why = "no Direct3D texture";
  std::vector<uint8_t> faces[6];
  uint32_t size = 0, id = 0;
  if (have_fetch && !CubeFetch(fetch)) why = "not a cube";
  if (have_fetch && CubeFetch(fetch) && DecodeCubeFaces(base, fetch, faces, size, why)) {
    std::vector<std::vector<uint8_t>> levels[6], made[6];
    // [acct2-bro] 2026-11-21 rn104: the game's own smaller levels (cod3_debug_ngl_side_cube_levels): as many as
    // its fetch constant has, none when it has no mip address or last level (the emulator reads the top alone)
    bool own = false;
    if (REXCVAR_GET(cod3_debug_ngl_side_cube_levels) > 0) {
      own = DecodeCubeLevels(base, fetch, size, levels);
      if (!own && (TexturePage(fetch[5]) == 0 || ((fetch[4] >> 6) & 0xF) == 0)) own = true;  // the top alone
    }
    // [acct2-bro] 2026-11-21 rn104: the made levels only where they are drawn or reported
    const bool report = REXCVAR_GET(cod3_debug_ngl_side);
    if (!own || report) {
      for (uint32_t face = 0; face < 6; ++face) BoxLevels(faces[face], size, size, made[face]);
    }
    if (report) CubeLevelsReport(texture, fetch, size, own, levels, made);
    if (!own) {
      for (uint32_t face = 0; face < 6; ++face) levels[face] = std::move(made[face]);
    }
    const size_t level_count = 1 + levels[0].size();
    std::vector<const void*> pictures;
    for (size_t level = 0; level < level_count; ++level) {
      for (uint32_t face = 0; face < 6; ++face) {
        pictures.push_back(level == 0 ? faces[face].data()
                           : level - 1 < levels[face].size() ? levels[face][level - 1].data() : nullptr);
      }
    }
    id = ngl_vk_texture_cube(pictures.data(), static_cast<uint32_t>(level_count), size);
    if (!id) why = "ngl_vk_texture_cube failed";
    static int saved = 0;
    if (REXCVAR_GET(cod3_debug_ngl_side) && saved < 2) {
      ++saved;
      std::vector<uint8_t> strip(static_cast<size_t>(size) * 6 * size * 4);
      for (uint32_t face = 0; face < 6; ++face) {
        for (uint32_t y = 0; y < size; ++y) {
          for (uint32_t x = 0; x < size; ++x) {
            const uint8_t* from = &faces[face][(static_cast<size_t>(y) * size + x) * 4];
            uint8_t* to = &strip[(static_cast<size_t>(y) * size * 6 + face * size + x) * 4];
            to[0] = from[2];  // BGRA to RGBA
            to[1] = from[1];
            to[2] = from[0];
            to[3] = from[3];
          }
        }
      }
      char name[64];
      std::snprintf(name, sizeof name, "ngl-side-cube-%08X.ppm", texture);
      SavePpm(ScreenshotFolder() / name, strip.data(), size * 6, size);
      REXLOG_INFO("cod3: ngl side: rn34 cube {:08X}: {}x{} faces, format {}, tiled {}, fetch {}, saved as {}", texture,
                  size, size, fetch[1] & 0x3F, fetch[0] >> 31, Words(base, g::ReadU32(base, texture + kTextureDirect3D)
                  + kFetchConstant, 6), name);
    }
  }
  if (!id && g_reported.insert(why).second) {
    REXLOG_INFO("cod3: ngl side: cube {:08X} not drawn: {} (others like it aren't named again)", texture, why);
  }
  CachedTexture& c = g_cube_textures[texture];
  c.id = id;
  c.have_fetch = have_fetch;
  if (have_fetch) std::memcpy(c.fetch, fetch, sizeof fetch);
  c.retry_at = RetryAt(!id && why == "ngl_vk_texture_cube failed");  // [acct2-bro] 2026-11-28 (fix2)
  UsedTexture(id);  // [acct2-bro] 2026-11-28 pools1128
  return id;
}

uint32_t CubeFor(uint8_t* base, uint32_t texture) {
  if (!Pointer(texture)) return 0;
  using Answers = SolidAnswers<struct CubeQuestion, uint32_t, uint32_t>;
  if (const uint32_t* id = Answers::Find(texture)) return *id;
  const RendererTurn turn;
  if (const uint32_t* id = Answers::Find(texture)) return *id;  // another thread was given it in the meantime
  const uint32_t id = CachedCubeFor(base, texture);
  Answers::Keep(texture, id);
  return id;
}

// [rexglue-native-render] 2026-11-11 rn48l: what the game's quad render (Render 0x82153EA0 -> 0x82153BA0 with the
// quad at node +0x10; its states from 0x82153538, decomp 82150000.c) makes of the quad's +0x58 and +0x5C, read as one
// 64-bit word (+0x58 the high half). Blending is on when bit 0x800000 is set: the source factor is +0x58's low byte,
// the destination factor +0x5C's top byte, the operation (+0x5C >> 16) & 0x3F, and the blend constant +0x5C's low byte
// (set when a factor is 0x0C-0x0F). Bit 0x400000: the alpha test, passing above +0x5C's low byte / 255 (function 4,
// GREATER). The device setters (0x822E6E98, 0x822E6F28, 0x822E6E08) put them in RB_BLENDCONTROL's fields as they are,
// so they are Xenos factors: 1 one, 6 source alpha, 7 one less source alpha, 0x0E constant alpha, 0x0F one less it.
// Seen (runs l-chambois, lvl an): 6 / 7 with the test (07C00000: the HUD, the hurt screen's red), 6 / 1 (01C00000: the
// compass's glow, BE068AD0, at The Mace's start), 0x0E / 0x0F (0F8000B2: the concussion's echo, its color's alpha the
// constant's), blending off (0: the opaque list's quads).
enum QuadBlend { kQuadAlpha, kQuadAdd, kQuadOpaque, kQuadOther };

QuadBlend QuadBlendOf(const Quad& q) {
  const uint32_t high = q.extra[2], low = q.extra[3];
  if (!(low & 0x800000u)) return (low & 0x400000u) ? kQuadAlpha : kQuadOpaque;  // tested, not blended: a cutout
  const uint32_t source = high & 0xFF, destination = low >> 24, operation = (low >> 16) & 0x3F;
  if (operation != 0) return kQuadOther;
  if (source == 6 && destination == 7) return kQuadAlpha;
  if (source == 6 && destination == 1) return kQuadAdd;
  if (source == 0x0E && destination == 0x0F) return kQuadAlpha;  // the echo (rn47n: its color's alpha is the constant)
  return kQuadOther;
}

void AddQuad(std::vector<ngl_vk_vertex>& v, const Quad& q, uint32_t texture) {
  static const int kCorners[6] = {0, 1, 2, 2, 1, 3};
  float mode = texture ? 2.0f : 0.0f;
  uint32_t opaque = 0;  // rn48l: ORed into the colors when the game's blending is off
#if defined(NGL_VK_QUAD_ADD)
  if (REXCVAR_GET(cod3_debug_ngl_side_quad_blend) && q.list >= 0) {  // the game's quads (a glyph's list is -1)
    const QuadBlend blend = QuadBlendOf(q);
    if (blend == kQuadAdd) {
      mode += NGL_VK_QUAD_ADD;
    } else if (blend == kQuadOpaque) {
      opaque = 0xFF000000u;
      mode = texture ? 1.0f : 0.0f;
    } else if (blend == kQuadOther) {
      static std::atomic<int> said{0};
      if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
        REXLOG_INFO("cod3: ngl side: rn48l a quad blended in a way not drawn natively (+58 {:08X} +5C {:08X}): "
                    "drawn alpha-blended", q.extra[2], q.extra[3]);
      }
    }
  }
#endif
  for (const int c : kCorners) {
    ngl_vk_vertex out;
    out.x = q.x[c];
    out.y = q.y[c] * ScreenSqueeze();
    out.u = q.u[c];
    out.v = q.v[c];
    out.color = q.color[c] | opaque;
    out.textured = mode;
    out.texture = texture;
    v.push_back(out);
  }
}

// [acct2-bro] 2026-11-22 rn47y (cod3_native_echo_edges): a whole-screen picture quad's sides that stop short of the
// 640x480 screen's edges (by under 16 units) moved 2 units past them (as cod3_edge_fill's), its picture's corners
// moved with them at the quad's own scale, so what was drawn stays where it was and the new strip reads on past the
// picture's edge (clamped there by ngl_vk's sampler). Only an upright rectangle with an upright picture (corners 0
// top left, 1 top right, 2 bottom left, 3 bottom right, as AddQuad's) at least 608 x 448 units; true when moved.
bool EchoToEdges(Quad& q) {
  constexpr float kShort = 16.0f, kPast = 2.0f, kHeight = 480.0f;
  if (q.x[0] != q.x[2] || q.x[1] != q.x[3] || q.y[0] != q.y[1] || q.y[2] != q.y[3] || q.u[0] != q.u[2] ||
      q.u[1] != q.u[3] || q.v[0] != q.v[1] || q.v[2] != q.v[3])
    return false;
  const float x0 = q.x[0], x1 = q.x[1], y0 = q.y[0], y1 = q.y[2];
  if (!(x1 - x0 >= kScreenWidth - 2.0f * kShort && y1 - y0 >= kHeight - 2.0f * kShort)) return false;
  const float du = (q.u[1] - q.u[0]) / (x1 - x0), dv = (q.v[2] - q.v[0]) / (y1 - y0);  // per unit
  bool moved = false;
  if (x0 > -kPast && x0 < kShort) {  // left
    q.u[0] = q.u[2] = q.u[0] + (-kPast - x0) * du;
    q.x[0] = q.x[2] = -kPast;
    moved = true;
  }
  if (x1 < kScreenWidth + kPast && x1 > kScreenWidth - kShort) {  // right
    q.u[1] = q.u[3] = q.u[1] + (kScreenWidth + kPast - x1) * du;
    q.x[1] = q.x[3] = kScreenWidth + kPast;
    moved = true;
  }
  if (y0 > -kPast && y0 < kShort) {  // top
    q.v[0] = q.v[1] = q.v[0] + (-kPast - y0) * dv;
    q.y[0] = q.y[1] = -kPast;
    moved = true;
  }
  if (y1 < kHeight + kPast && y1 > kHeight - kShort) {  // bottom
    q.v[2] = q.v[3] = q.v[2] + (kHeight + kPast - y1) * dv;
    q.y[2] = q.y[3] = kHeight + kPast;
    moved = true;
  }
  return moved;
}

void SavePpm(const std::filesystem::path& path, const uint8_t* rgba, uint32_t width, uint32_t height) {
  // [acct2-bro] 2026-11-14 (acct2-main's platform review, 21:58): opened by the path itself. path.string() is
  // Windows' ANSI code page there, so a folder name outside it could not be opened (debug pictures only).
  NoteDebugDumps();  // [rexglue-native thread2] 2026-12-01 dumpgate
  std::ofstream file(path, std::ios::binary);
  if (!file) return;
  char head[48];
  const int head_size = std::snprintf(head, sizeof head, "P6\n%u %u\n255\n", width, height);
  file.write(head, head_size);
  std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) std::memcpy(&row[x * 3], rgba + (static_cast<size_t>(y) * width + x) * 4, 3);
    file.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
  }
}

// ---------------------------------------------------------------------------------------------------------------
// Step 4's 3D (see the top).

// A scene's camera for ngl_vk: its view-projection, depth turned over when it runs backward. False when it isn't a
// perspective camera (a shadow's, say) or its numbers aren't sane.
constexpr float kFrontDepth = 0.02f;  // the share of the depth range a scene drawn in front of the world gets
// [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth. ngl_vk's convention for this frame's draws (Dump
// latches the setting once a frame, before anything is made, and hands it to ngl_vk_set_reversed_depth); read on the
// drawing thread, and by the effects kept on the game's thread (the last frame's). Off: near 0, far 1, as before.
std::atomic<bool> g_reversed_depth{false};
bool ReversedDepth() { return g_reversed_depth.load(std::memory_order_relaxed); }
#if defined(NGL_VK_REVERSED_DEPTH)
bool g_reversed_told = false;  // what ngl_vk was last asked for (its default: standard), on the drawing thread
#endif
// ... and with it on, the world's share: every scene not in front of the world is drawn into [0, WorldShare()] (z' =
// WorldShare() z), the scene in front into [FrontStart(), 1], so the two never meet (DEPTH-AUDIT.md section 1,
// "Exclusive
// range": today a world surface nearer than 6.12 units falls into the gun's [0, 0.02]). FrontStart() is also the
// threshold every consumer compares against (the probe, the depth of field's and the tint's keep): above it, the gun.
// [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1: where the two shares meet. rz final4 put it at 0.98:
// the gun's scene then sat in [0.98, 1], where a 32-bit float's step is a fixed 2^-24, so the gun's own depth
// (z_game ~ 0.05 / distance) kept 2^-24 / 0.02 of it: 6e-5 x d^2 units (0.006 at 10 units, 0.054 at 30), and parts of
// a gun a few hundredths apart took turns in front (helpers/weapon/WEAPON.md section 2; the owner's 11-14 crops). A
// float keeps its relative precision only near 0, so the meeting point goes near 0 and is a power of two:
//  - the world: z' = 2^-4 z_game, an exponent shift: every world depth keeps its bits but the exponent (exact, where
//    0.98 x z rounded each row), and its relative precision is what it was;
//  - the gun: z' = 2^-4 + (1 - 2^-4) z_game in [2^-4, 1]: a gun part beyond 0.6 units carries z' in [2^-4, 2^-3),
//    whose step is 2^-27 (7.5e-9): 1.6e-5 units at d 10 and 1.4e-4 at 30, 375x finer than [0.98, 1]
//    (helpers/frontband-nets/checks/precision.py). The soft fades' fixed scales follow the share (SoftScale below),
//    and every depth reader is listed in helpers/frontband-nets/README.md; a smaller share would be finer still, but
//    2^-4 is what that audit was done for.
// [world-gaps] 2026-12-22: they did meet. z_game is 1 at the game's near plane, 6 units from the eye, and above 1
// nearer than that; the GPU cuts only at z' = 1, so with a share of 2^-4 it draws the world down to 6 / 16 units, and all
// of it between there and 6 units got a z' above 2^-4: a teammate's helmet or a leaf covered the gun. The game cuts the
// world at 6 units and clears the depth before it draws the gun. That cut is right at its own field of view only: at a
// wider one it opens the wall a player stands against. So the world is still drawn that near, and its share is smaller
// than where the gun's begins: world z' = 2^-10 z_game reaches the gun's 2^-4 only 6 / 64 of a unit from the eye. Still
// an exponent shift, so the world's depths keep their bits, and the gun's are untouched.
// Every reader that tells the two apart does so by FrontStart(), and every reader that scales the world back (effect
// share, depth of field, soft fades, pulls) by WorldShare(). Off (cod3_native_gun_over_near_world): the one number for
// both, as before. Proof switch cod3_debug_front_band_old (removed at landing): true draws rz final4's 0.98 band.
// Latched once a frame with the depth convention (Dump), so one frame's draws and readers all take one pair.
struct DepthShares {
  float world;           // the world's scenes, from the game's near plane on: [0, world]
  float front_start;     // where the depths of the scene in front (the gun) begin: [front_start, 1]
  float front;           // how many it has: 1 - front_start
  float front_of_world;  // front / world: the front squeeze from a row SceneCamera already scaled by world
};
constexpr DepthShares SharesOf(float world, float front_start) {
  return {world, front_start, 1.0f - front_start, (1.0f - front_start) / world};
}
constexpr DepthShares kRzFinal4Shares{1.0f - kFrontDepth, 1.0f - kFrontDepth, kFrontDepth,
                                      kFrontDepth / (1.0f - kFrontDepth)};
constexpr DepthShares kExactShares = SharesOf(0x1p-4f, 0x1p-4f);
constexpr DepthShares kGunInFrontShares = SharesOf(0x1p-10f, 0x1p-4f);
static_assert(kExactShares.front == 0.9375f && kExactShares.front_of_world == 15.0f &&
                  kGunInFrontShares.front == 0.9375f && kGunInFrontShares.front_of_world == 960.0f,
              "the exact shares are exact");
const DepthShares& AskedShares() {  // by the settings
  if (REXCVAR_GET(cod3_debug_front_band_old)) return kRzFinal4Shares;
  return REXCVAR_GET(cod3_native_gun_over_near_world) ? kGunInFrontShares : kExactShares;
}
std::atomic<const DepthShares*> g_shares{&kGunInFrontShares};  // AskedShares() as latched (Dump)
const DepthShares& Shares() { return *g_shares.load(std::memory_order_relaxed); }
float WorldShare() { return Shares().world; }
float FrontStart() { return Shares().front_start; }
float FrontShare() { return Shares().front; }
float FrontOfWorld() { return Shares().front_of_world; }
// A front scene's depth row element from SceneCamera's (already x WorldShare()) and the w row's: start w + front z.
// One function for SceneCamera's front squeeze and rebase::Note's check, so both round alike (Note compares bits).
float FrontRow(float scaled_z, float w) { return FrontStart() * w + FrontOfWorld() * scaled_z; }
// The soft fades' two fixed scales, set when the band was rz final4's: rn10's "not faded" (a plain pair's flushes, a
// scale nothing reaches) and rn42j's limit for a corner's own depth. A soft fade's scale is 1 / (a depth gap in
// ngl_vk's units), so the same fade at another world share is the scale x (0.98 / the share); standard depth has no
// share and keeps them. Every soft-fade scale limit in this file goes through SoftScale (none is written out).
constexpr float kNotFadedScaleRz = 1e8f;
constexpr float kOwnDepthScaleLimitRz = 1e7f;
float SoftScale(float rz_final4_scale) {
  return ReversedDepth() ? rz_final4_scale * (kRzFinal4Shares.world / WorldShare()) : rz_final4_scale;
}
// rn47j: the depth under which the tint pass leaves a pixel alone (the scenes in front); -1 in the trial: none
// [rexglue-native thread2] 2026-11-24 rz: reversed (ngl_vk keeps a pixel whose depth is above it): FrontStart(), and
// 2 (above every depth) for none
float TintKeepDepth() {
  if (ReversedDepth()) return REXCVAR_GET(cod3_debug_ngl_side_tint_front) ? 2.0f : FrontStart();
  return REXCVAR_GET(cod3_debug_ngl_side_tint_front) ? -1.0f : kFrontDepth;
}
constexpr float kFrontNear = 0.1f;    // ... a scene whose near plane is closer than this share of the world's

// The distance to a scene's near plane, from its projection (row vectors: depth = (a z + b) / (c z + d), d being 0
// for a perspective): where depth is 1 when it runs backward, 0 when forward; the smaller positive one is the near
// plane either way (the other is the far). 0 when it can't be told.
float NearPlane(uint8_t* base, uint32_t scene) {
  const float a = g::ReadF32(base, scene + kSceneProjection + 4 * 10);
  const float b = g::ReadF32(base, scene + kSceneProjection + 4 * 14);
  const float c = g::ReadF32(base, scene + kSceneProjection + 4 * 11);
  float best = 0.0f;
  for (const float z : {c != a ? b / (c - a) : 0.0f, a != 0.0f ? -b / a : 0.0f}) {
    if (std::isfinite(z) && z > 0.0f && (best == 0.0f || z < best)) best = z;
  }
  return best;
}

// [acct2-bro] 2026-11-28 proven1128 (2): the distance to a scene's far plane, from its projection as NearPlane reads
// it: the larger positive of the two places where its depth is 0 or 1 (NearPlane takes the smaller); 0 when it can't
// be told. The game's own matrix, so the same whichever way native's depth runs.
float FarPlane(uint8_t* base, uint32_t scene) {
  const float a = g::ReadF32(base, scene + kSceneProjection + 4 * 10);
  const float b = g::ReadF32(base, scene + kSceneProjection + 4 * 14);
  const float c = g::ReadF32(base, scene + kSceneProjection + 4 * 11);
  float best = 0.0f;
  for (const float z : {c != a ? b / (c - a) : 0.0f, a != 0.0f ? -b / a : 0.0f}) {
    if (std::isfinite(z) && z > 0.0f && z > best) best = z;
  }
  return best;
}

#endif  // defined(COD3_NGL_VK)
}  // namespace
}  // namespace cod3::ngl_side
