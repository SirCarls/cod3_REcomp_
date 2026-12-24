// ngl_side/03_guest_memory_reads.inc: part 3 of 33 of ngl_side.cpp, 660 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {

namespace {

// side123: movies with the GPU emulation off. The game's movie player (XMEDIA's XMV player, campaign only; see
// docs/COD3_LIBRARIES.md, "The movie player and its decoders") decodes on threads of its own and draws and presents its
// frames through Direct3D itself, so nothing of a movie is in NGL's lists. Its WMV plug-in's GetOutput (0x8220D4E8,
// dev/x360-family/libs/codec_NOTES.md; the decompile's FUN_8220d4e8) has the decoder write each frame, planar 4:2:0,
// into the buffer it is given (r4): Y, width x height bytes, then U and V, width/2 x height/2 each. The decoder's
// state, *(r3 + 0x20), holds the width (+0x20) and the height (+0x24); when a frame came out its size is written to
// *r6 (0: none). The hook below keeps the latest frame as BGRX (BT.601, studio range, as the player's own shader
// converts it: 1.164, 1.596, 0.813, ...), and the native side draws it over the whole screen, under its quads, while
// frames keep coming (kMovieShownFor after the last one).
struct MovieFrames {
  std::mutex mutex;
  std::vector<uint8_t> frame;  // BGRX, the latest frame
  uint32_t width = 0, height = 0;
  uint64_t sequence = 0;
  std::chrono::steady_clock::time_point when{};
};
MovieFrames g_movie;
constexpr auto kMovieShownFor = std::chrono::milliseconds(250);

// [native1201] 2026-12-01: the YUV keeper fed by the translated player's GetOutput (0x8220D4E8) is gone with that
// player; the PC's film player (game/native_movies.cpp, SDK 0336) hands its RGBA pictures to KeepFilmPicture below.

// The latest movie frame while a movie plays (copied into picture when it changed), or false.
[[maybe_unused]] bool MovieFrameNow(std::vector<uint8_t>& picture, uint32_t& width, uint32_t& height) {
  static uint64_t taken = 0;
  std::lock_guard<std::mutex> lock(g_movie.mutex);
  if (!g_movie.sequence || std::chrono::steady_clock::now() - g_movie.when > kMovieShownFor) return false;
  if (taken != g_movie.sequence || picture.size() != g_movie.frame.size()) {
    picture = g_movie.frame;
    taken = g_movie.sequence;
  }
  width = g_movie.width;
  height = g_movie.height;
  return true;
}

// [rexglue-native/win-port] 2026-11-10: this file's own readers of guest memory, for the Windows game. The guest's
// 0xE0000000 view of physical memory starts 4 KB into it (as on the console). Linux maps the view at that 4 KB file
// offset, so base + address is the guest's byte there; Windows maps views in 64 KB steps (and macOS on ARM in 16 KB
// steps), so the SDK maps the view 4 KB short and adds 0x1000 to every guest access at 0xE0000000 and above
// (rex::memory::detail::PhysicalHostOffset, Memory::TranslateVirtual). guest.h's ReadU32 is base + addr without it,
// so under Wine every read up there returned the data 4 KB before: the trees' vertices (0xE663B000) came back as
// their index buffer (0xE663A000) and Forest was covered by huge white triangles (dev/agents/rexglue-native/
// WIN-PORT.md). g::At is the host's pointer to a guest address; the readers below go through it, and so does every
// base + address in this file. PhysicalBase checks the offset against the SDK's once.
constexpr uint32_t kEView = 0xE0000000u;  // [rexglue-native/win-port]
#if defined(_WIN32) || (defined(__APPLE__) && defined(__aarch64__))  // [rexglue-native/win-port] the SDK's rule
constexpr uint32_t kEViewHostOffset = 0x1000u;  // [rexglue-native/win-port]
#else  // [rexglue-native/win-port]
constexpr uint32_t kEViewHostOffset = 0u;  // [rexglue-native/win-port]
#endif  // [rexglue-native/win-port]
namespace g {  // [rexglue-native/win-port] (was an alias of cod3::guest; the rest of it is still reached through g)
using namespace cod3::guest;  // [rexglue-native/win-port]
inline uint8_t* At(uint8_t* base, uint32_t address) {  // [rexglue-native/win-port]
  // [thread2 widescreen] 2026-12-07: a host node's or object's address (host_nodes.h) reads its host image; every
  // reader in this file comes here (ReadU32 / ReadU16 / ReadF32 below and every g::At), so the native side reads a
  // host node exactly as it reads one of the game's. Never set while the world pass is off.
  if (uint8_t* host = cod3::hostnodes::Route(address)) return host;  // [thread2 widescreen]
  return base + address + (address >= kEView ? kEViewHostOffset : 0u);  // [rexglue-native/win-port]
}  // [rexglue-native/win-port]
inline uint32_t ReadU32(uint8_t* base, uint32_t address) {  // [rexglue-native/win-port]
  uint32_t v;  // [rexglue-native/win-port]
  std::memcpy(&v, At(base, address), 4);  // [rexglue-native/win-port]
  return __builtin_bswap32(v);  // [rexglue-native/win-port] guest memory is big-endian
}  // [rexglue-native/win-port]
inline uint16_t ReadU16(uint8_t* base, uint32_t address) {  // [rexglue-native/win-port]
  uint16_t v;  // [rexglue-native/win-port]
  std::memcpy(&v, At(base, address), 2);  // [rexglue-native/win-port]
  return __builtin_bswap16(v);  // [rexglue-native/win-port]
}  // [rexglue-native/win-port]
inline float ReadF32(uint8_t* base, uint32_t address) {  // [rexglue-native/win-port]
  const uint32_t bits = ReadU32(base, address);  // [rexglue-native/win-port]
  float f;  // [rexglue-native/win-port]
  std::memcpy(&f, &bits, 4);  // [rexglue-native/win-port]
  return f;  // [rexglue-native/win-port]
}  // [rexglue-native/win-port]
}  // namespace g  [rexglue-native/win-port]

// cod3mp's twins of the campaign's addresses below are from dev/waw-decomp/cod3/mp/globals_sp_to_mp.tsv (the votes
// in brackets) and cod3_relatives.tsv (side87); nothing else differs between the two programs here.
#if defined(COD3_MP)
constexpr uint32_t kRootScene = 0x82A8C130;       // (5 of 5)
constexpr uint32_t kListEndPointer = 0x825B2570;  // u32: the lists' end marker (12 of 12)
constexpr uint32_t kCurrentScene = 0x82A8C134;    // NGL's scene being drawn (133 of 133)
constexpr uint32_t kImageEnd = 0x82C00000;        // past the globals Readable follows (cod3mp's run to 0x82DD6000)
#else
constexpr uint32_t kRootScene = 0x8290E9A8;
constexpr uint32_t kListEndPointer = 0x825A1B34;  // u32: the lists' end marker
constexpr uint32_t kCurrentScene = 0x8290E9AC;    // NGL's scene being drawn
constexpr uint32_t kImageEnd = 0x82A00000;
#endif
// The blocks a compiled shader pass's constant lists index (bases 3, 4 and 6; base 7 through a pointer), and the
// tree parts' vertex formats (ShowTree).
#if defined(COD3_MP)
constexpr uint32_t kPassBase3 = 0x82A8E7F0, kPassBase4 = 0x82A8E1B0, kPassBase6 = 0x82A8F3F0;  // (14, 6, 5 of all)
constexpr uint32_t kPassBase7Pointer = 0x82A8E0C0;                                                // (6 of 6)
constexpr uint32_t kBranchFormat = 0x82BAD550, kFrondFormat = 0x82BAD544, kLeafFormat = 0x82BAD538;
#else
constexpr uint32_t kPassBase3 = 0x829118E0, kPassBase4 = 0x829112A0, kPassBase6 = 0x829124E0;
constexpr uint32_t kPassBase7Pointer = 0x829111B0;
constexpr uint32_t kBranchFormat = 0x82A1B8F4, kFrondFormat = 0x82A1B8E8, kLeafFormat = 0x82A1B8DC;
#endif
constexpr uint32_t kSceneNextSibling = 0x2F4;
constexpr uint32_t kSceneFirstChild = 0x2F8;
constexpr uint32_t kSceneColorTarget = 0x328;
constexpr uint32_t kSceneDepthTarget = 0x32C;  // [rexglue-native-render] 2026-11-11 rn48k (0x8214F770 reads both)
constexpr uint32_t kSceneOpaque = 0x334;
constexpr uint32_t kSceneBlended = 0x338;
constexpr uint32_t kSceneLate = 0x344;  // a third list (count +0x348): the grass (GrassRenderNode, 0x823F2DB0)
constexpr uint32_t kSceneDecals = 0x34C, kSceneDecalCount = 0x350;  // [rexglue-native stlo 2026-11-16] the decal list (cod3_native_decal_list)
// side176: how a scene clears its target before it is drawn: +0x3B8 the clear's flags, +0x3BC its depth, +0x3C0
// (16-byte aligned) its color, red, green, blue and alpha from 0 to 1 (the 360's D3D packs a float color for the
// target's format, D3D_PackClearColor 0x822EFAE8)
constexpr uint32_t kSceneClearFlags = 0x3B8;
constexpr uint32_t kSceneClearDepth = 0x3BC;
constexpr uint32_t kSceneClearColor = 0x3C0;
constexpr uint32_t kTargetFlags = 0x18;
constexpr uint32_t kTargetVirtualScreen = 0x2000;
constexpr uint32_t kNodeNext = 0x04;
constexpr uint32_t kNodeKey = 0x08;
constexpr uint32_t kNodePayload = 0x10;
#if defined(COD3_MP)
constexpr uint32_t kQuadNode = 0x820193E0;     // (1 of 1, each of these vtables)
constexpr uint32_t kStringNode = 0x82019DF0;
constexpr uint32_t kGenericNode = 0x8201D75C;
constexpr uint32_t kTreeNode = 0x8207A7A0;
constexpr uint32_t kGrassNode = 0x8207A700;
#else
constexpr uint32_t kQuadNode = 0x82018020;
constexpr uint32_t kStringNode = 0x82018A20;
constexpr uint32_t kGenericNode = 0x8201C3FC;  // the generic surface node (Render 0x82143F70)
constexpr uint32_t kTreeNode = 0x8207B838;     // SpeedTree and grass (Render 0x820C84F0)
constexpr uint32_t kGrassNode = 0x8207B798;    // GrassRenderNode (Render 0x823F79B0; see kGrassDrawReturn)
#endif
// side90: the old material classes' render nodes. For a mesh whose material is one of the old classes (cdSimple,
// cdWorld, ...: ngl_census.cpp's kDraws), nglListAddMesh makes a render node whose Render (its vtable's third entry)
// is that class's draw, laid out as the generic node is: +0x0C the object (its matrix first), +0x10 the surface, +0x14
// the material. side90mp found them on cod3mp's mp_merv (cdSimple's x7, cdWorld's x2: the crates' planks); the forest
// has none. Their materials have no sampler list: the color map is the first texture the material holds, and a
// cdWorld's lightmap the second.
// [rexglue-native-render] 2026-11-11 rn48e (from rexglue-native-mp): cdDecal's Render (cod3mp 0x820EEE90, campaign
// 0x820DCDF8; the same body) is a third such class: the node laid out as cdSimple's, its material +0x10 the decal's
// texture, +0x14 how far the game pulls it toward the eye, +0x18 two-sided when 2.
#if defined(COD3_MP)
constexpr uint32_t kSimpleDraw = 0x820F2B50, kWorldDraw = 0x820F80B0;
constexpr uint32_t kDecalDraw = 0x820EEE90;
constexpr uint32_t kImpactDraw = 0x820E8A08;  // impactmark: cdDynamicDecal's Render (Scr 0x820E8480; one body)
#else
constexpr uint32_t kSimpleDraw = 0x820E0AB8, kWorldDraw = 0x820E6070;
constexpr uint32_t kDecalDraw = 0x820DCDF8;
constexpr uint32_t kImpactDraw = 0x820D6928;  // impactmark: cdDynamicDecal's Render (Scr 0x820D63A0, AddNode 0x820D68A0)
#endif
// [rexglue-native thread2 helper turretmg] 2026-12-07 (owner: "if there's a mounted browning MG within the campaign
// mission it's just missing from the native rendering. In Chambois there's one near the beginning of the level"):
// cdGun and cdGunSight, the old classes the game draws the mounted machine guns with. Nothing here took their nodes:
// TakeList counted them with the other node kinds and left them out (run tm1, the Chambois start: the game's census
// 5.8 to 6.0 cdGunSight sections a frame, node kind 82002F18 with Render 0x820D9F40; helpers/turretmg/TURRETMG.md).
// Their Renders (campaign cdGun 0x820DA718, cdGunSight 0x820D9F40; dev/waw-decomp/cod3/decomp/820D0000.c) are one
// body with one set of shaders (the image's containers at 0x82007078 / 0x82006D48 hold the same microcode), and that
// body is cdSimple's (0x820E0AB8) with two differences:
//   - the same node (+0x0C the object, +0x10 the surface, +0x14 the material), the color map at material +0x10
//     (0x8213EB90, stage 0), the cull from material +0x14 (2 both sides, else D3DCULL_CW), the same light list
//     (0x82150F18, 0x82150498: c4-c11) and world rows (object +0x40, +0x60);
//   - no fog: the pixel shader 9563384AB67EE6F7 is out = saturate(map x the vertex's lit color), alpha their product,
//     with no fog term (cdSimple's 5530951752B56CCC mixes toward the fog color by the fog amount), and the vertex
//     shader is cdSimple's 420-byte one (0x8200ABB8) less its fog instructions and its fog interpolant (396 bytes),
//     and the Render writes no fog color constant (cdSimple's copies scene +0x3F0 into the device's constants);
//   - one vertex shader (cdSimple picks one of two by node +0x18 byte, 0x8290A614[]; cdGun has only 0x8290A510).
//     The native simple path reads no shader choice of cdSimple's either (SimpleNodeLights takes the light list both
//     shaders read), so there is nothing of it to carry.
//   (Its other pixel shader, DFE83B062BA63F7F = saturate(map), is for the "fullbright" console command (0x820CF390
//   == 1, Cmd_Fullbright_f 0x825397E0), as cdSimple's second one is: not used in play, not drawn natively for
//   either.)
// So they are drawn as cdSimple's nodes are (kOldGun: SimpleLike), except that FogWith is not applied to them.
// cod3mp's two Renders are ngl_census.cpp's kDraws (cdGun 0x820EC7B8, cdGunSight 0x820EBFE0; found there from the
// order in the image and the class name each GetName gives). cdGunSightSpecular (campaign 0x820D9748, cod3mp
// 0x820EB7E8) has its own vertex shader (892 bytes, with the material's specular values at +0x18 and +0x1C and
// 0x820DF7F0's eye place) and keeps its cull at material +0x20: not taken as one of these (cod3_debug_ngl_side_kinds
// names it when a level has it).
#if defined(COD3_MP)
constexpr uint32_t kGunDraw = 0x820EC7B8, kGunSightDraw = 0x820EBFE0;
#else
constexpr uint32_t kGunDraw = 0x820DA718, kGunSightDraw = 0x820D9F40;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08: cdSimpleUVAnim's and cdPropeller's Renders (ngl_census.cpp's kDraws; their
// node vtables campaign 0x82001F58 / 0x8200311C, cod3mp 0x82001FB8 / 0x8200315C, whose third word each is). The rest
// of what they read is in namespace oldclasses (after MeshFor).
#if defined(COD3_MP)
constexpr uint32_t kUvAnimDraw = 0x820E9958, kPropellerDraw = 0x820EE698;
#else
constexpr uint32_t kUvAnimDraw = 0x820D7868, kPropellerDraw = 0x820DC600;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 2: cdSimplePrelit's and cdBackground's Renders (cod3mp's found as the
// campaign's relatives, names.tsv; their shaders' microcode is the campaign's, word for word)
#if defined(COD3_MP)
constexpr uint32_t kPrelitDraw = 0x820F21F8, kBackgroundDraw = 0x820F8C98;
#else
constexpr uint32_t kPrelitDraw = 0x820E0160, kBackgroundDraw = 0x820E6C58;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4: cdWorldBlend's Render (cod3mp's the campaign's twin,
// instruction for instruction; neither has a name in names.toml, symbols.toml or names_mp.toml)
#if defined(COD3_MP)
constexpr uint32_t kWorldBlendDraw = 0x820F6BC0;
#else
constexpr uint32_t kWorldBlendDraw = 0x820E4B80;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: cdWheelMark's Render (cod3mp's the campaign's twin,
// instruction for instruction; neither has a name in names.toml, symbols.toml, names_mp.toml, codmp.toml or
// codmp_campaign.toml; both are already hooked, read-only, by side179's KeepGameDraw(1), which this doesn't change)
#if defined(COD3_MP)
constexpr uint32_t kWheelMarkDraw = 0x820E7118;
#else
constexpr uint32_t kWheelMarkDraw = 0x820D4F70;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7: cdWater's Render (ngl_census.cpp's kDraws; cod3mp's
// the same code, only the globals' addresses differ; neither named in names.toml, symbols.toml, names_mp.toml,
// codmp.toml or codmp_campaign.toml, neither hooked)
#if defined(COD3_MP)
constexpr uint32_t kWaterDraw = 0x820F45F8;
#else
constexpr uint32_t kWaterDraw = 0x820E25B8;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12: cdFlag's Render (ngl_census.cpp's kDraws; its AddNode 0x820D8300 [cod3mp
// 0x820EA3F0] puts it in the opaque list, scene +0x334). cod3mp's 0x820EA470 uploads 14 constants for its own
// shader (oldclasses::FlagProgram says what differs). Neither is in names.toml, symbols.toml, names_mp.toml, codmp.toml
// or codmp_campaign.toml; neither is hooked.
#if defined(COD3_MP)
constexpr uint32_t kFlagDraw = 0x820EA470;
#else
constexpr uint32_t kFlagDraw = 0x820D8380;
#endif
// [clock-effects-audit] 2026-12-22: the plain meshes' Render (namespace plain_mesh; the third word of their nodes'
// vtable, campaign 0x82001CE4, cod3mp 0x82001D50; cod3mp's is the same code, only the globals' addresses differ)
#if defined(COD3_MP)
constexpr uint32_t kPlainMeshDraw = 0x820E66A8;
#else
constexpr uint32_t kPlainMeshDraw = 0x820D4548;
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: cdSimpleAlpha's and cdAirplaneMetal's Renders
// (cod3mp's the campaign's twins: only the globals' addresses differ; none of the four is in names.toml,
// symbols.toml, names_mp.toml, codmp.toml or codmp_campaign.toml, none hooked)
#if defined(COD3_MP)
constexpr uint32_t kSimpleAlphaDraw = 0x820E7DE0, kAirplaneMetalDraw = 0x820F0F60;
#else
constexpr uint32_t kSimpleAlphaDraw = 0x820D5CB8, kAirplaneMetalDraw = 0x820DEEC8;
#endif
constexpr uint32_t kVtableRender = 0x08;
enum OldClass { kNotOld, kOldSimple, kOldWorld, kOldDecal, kOldGun, kOldImpact,  // impactmark
                kOldUvAnim, kOldPropeller,  // oldclasses
                kOldPrelit, kOldBackground,  // oldclasses batch 2
                kOldWorldBlend,  // oldclasses batch 4
                kOldWheelMark,  // oldclasses batch 5
                kOldWater,  // oldclasses batch 7
                kOldSimpleAlpha, kOldAirplaneMetal,  // oldclasses batch 9
                kOldFlag,  // oldclasses batch 12
                kOldPlainMesh };  // clock-effects-audit: tracers and the like
// turretmg: the classes drawn through cdSimple's native path (cdSimple; cdGun and cdGunSight). oldclasses: and
// cdSimpleUVAnim and cdPropeller, whose Renders light the mesh with cdSimple's light list (0x82150F18, 0x82150498 into
// c4-c11) and whose vertex shaders light it with cdSimple's sum (four directions, clamped, plus the ambient)
constexpr bool SimpleLike(int old_class) {
  return old_class == kOldSimple || old_class == kOldGun || old_class == kOldUvAnim || old_class == kOldPropeller;
}
constexpr uint32_t kDecalTexture = 0x10, kDecalPull = 0x14;  // in cdDecal's material (rn48e)
constexpr uint32_t kSceneView = 0x170;  // the scene's view matrix (Direct3D's, row-vector; the top of this file)
constexpr uint32_t kQuadVertexBytes = 0x14;
constexpr uint32_t kQuadTexture = 0x60;
constexpr uint32_t kStringText = 0x0C;
constexpr uint32_t kStringFont = 0x10;
constexpr uint32_t kStringX = 0x14;
constexpr uint32_t kStringY = 0x18;
constexpr uint32_t kStringScaleX = 0x20;
constexpr uint32_t kStringScaleY = 0x24;
constexpr uint32_t kStringColor = 0x28;
// CoD3's font as the game holds it (run acct2-bro-side3; the on-disc FONT asset is in acct2-ocr's FONTS.md): +0x00
// its name, +0x04 the atlas (an NGL texture), +0x08 the glyph records, +0x10 / +0x14 its quads' blend (6, 0x07C00000),
// +0x18 0x102, +0x1C the line height, +0x20 the ascent, +0x24 the first code (0x20), +0x28 the glyph count (224),
// +0x2C the UV table (atlas pixels), then the records themselves at +0x38.
constexpr uint32_t kFontTexture = 0x04;
constexpr uint32_t kFontGlyphs = 0x08;
constexpr uint32_t kFontCellHeight = 0x1C;
constexpr uint32_t kFontFirst = 0x24;
constexpr uint32_t kFontCount = 0x28;
constexpr uint32_t kGlyphBytes = 0x1C;
constexpr uint32_t kTextureWidth = 0x00;
constexpr uint32_t kTextureHeight = 0x04;
constexpr uint32_t kTextureName = 0x10;  // a string object, its characters at +4 (0x8213F8A0)
constexpr uint32_t kTextureDirect3D = 0x14;
constexpr uint32_t kTextureFlags = 0x18;
constexpr uint32_t kTextureAnimated = 4;
constexpr uint32_t kTextureFrames = 0x28;
constexpr uint32_t kFetchConstant = 0x1C;
constexpr float kScreenWidth = 640.0f;
// [rexglue-native thread2] 2026-11-24: the game's 640x480 screen squeezed to the picture's shape (640 x 640*H/W: 360 at
// 16:9, 270 at 2560x1080, 480 at 4:3), the units ngl_vk_draw_quads fits to the whole target, so the 2D fills the picture
// as in the game at any shape (the 2D is placed in the 640x480 screen for that shape by game/ultrawide.cpp). Was a
// fixed 360 (kScreenHeight), which on a picture of another shape drew the 3D and the 2D in a 16:9 part of it. Set with
// the target's size (ChooseTargetSize, FollowWindowPicture), on the thread that draws the native frames.
float g_screen_height = 360.0f;
float ScreenSqueeze() { return g_screen_height / 480.0f; }
// [rexglue-native] 2026-11-09: the native picture's size, chosen when ngl_vk starts (ChooseTargetSize, before any
// frame is drawn) and, since 2026-11-24 (thread2), again between frames when the window's picture changes
// (FollowWindowPicture). Was a fixed 1280x720, which stays the size when nothing better is known.
// 2026-12-23: the 3D world's own size: the shown picture's times the Resolution scale (cod3_render_percent,
// SceneScale). Everything given to ngl_vk in the world's pixels (a player's part of the screen, the probes) uses it.
uint32_t g_target_width = 1280;
uint32_t g_target_height = 720;
// [win-builds] 2026-11-30 res-fix: ngl_vk has started (StartNglVk), so its limit and the drawn size are known
// (cod3::NativeDrawnSize); set on the drawing thread, read on the UI thread
std::atomic<bool> g_target_chosen{false};
// [acct2-bro] 2026-11-12 rn61a: the size the picture is shown at (what goes to the window), and how many times larger
// each way the target is drawn (cod3_native_antialiasing; 1: the same size, as before).
uint32_t g_shown_width = 1280;
uint32_t g_shown_height = 720;
// [rexglue-native thread2] 2026-11-24: the shown picture's shape as Presenter::RefreshGuestOutput takes it (was a fixed
// 16:9, so another shape was squeezed or barred by the presenter); set with the size (SetShownPicture)
uint32_t g_shape_x = 16, g_shape_y = 9;
// [win-builds] 2026-12-01 res-fix rev 3.3 (owner 00:29, a 4:3 size stretched): the image the picture is copied into on
// the GPU (ngl_vk_output, the presenter's guest output) and its shape: the whole window or screen when a chosen size
// is scaled into it by ngl_vk (cod3_display_scaling: ngl_vk_set_window_fit), so the presenter shows it one to one;
// else the picture's own size and shape (g_shown_*, g_shape_*), as before
uint32_t g_output_width = 1280, g_output_height = 720;
uint32_t g_output_shape_x = 16, g_output_shape_y = 9;
int g_window_fit = -1;  // the fit last given to ngl_vk (-1: none yet)
uint32_t g_target_scale = 1;
constexpr uint64_t kDumpEvery = 600;  // frames (rn41s: the live timing line's; the dumps' is DumpEvery)
// rn41s: the dumps' spacing and count (cod3_debug_ngl_side_shot_every, _shots)
uint64_t DumpEvery() { return static_cast<uint64_t>(std::max(60, REXCVAR_GET(cod3_debug_ngl_side_shot_every))); }
int DumpCount() { return std::clamp(REXCVAR_GET(cod3_debug_ngl_side_shots), 1, 200); }
// [rexglue-native-render] 2026-11-11 rn48r: up to 16 frames in a row (was 4), for the flicker checks (owner 14:50)
uint64_t DumpBurst() { return static_cast<uint64_t>(std::clamp(REXCVAR_GET(cod3_debug_ngl_side_shot_burst), 1, 16)); }
// rn42j: whether a live frame is one cod3_debug_ngl_side_live_shots saves: from cod3_debug_ngl_side_live_shot_at, that
// many in a row, again every DumpEvery() frames, three times
bool LiveShotFrame(uint64_t frame) {
  const int32_t count = REXCVAR_GET(cod3_debug_ngl_side_live_shots);
  const uint64_t at = static_cast<uint64_t>(std::max(1, REXCVAR_GET(cod3_debug_ngl_side_live_shot_at)));
  if (count <= 0 || frame < at) return false;
  const uint64_t since = frame - at, every = DumpEvery();
  return since / every < 3 && since % every < static_cast<uint64_t>(count);
}
// side119: the frames drawn every frame (cod3_ngl_side_live) between the dumps leave out the dumps' log lines
bool g_quiet = false;
// rn42j: the live frame being drawn is saved (LiveShotFrame): its effects' line is logged too
bool g_live_shot = false;
// [rexglue-native flicker 2026-11-16] fl1: the last live frame saved (written by the worker, read at the list send
// after WaitForWorker: LiveMatchedAsk)
std::atomic<uint64_t> g_live_shot_saved{0};
// side124: the GPU emulation is off and the native picture is the one in the window (StartNativeVulkan)
std::atomic<bool> g_native{false};
// Every frame is drawn natively: in the window (cod3_native_vulkan) or beside the emulated GPU (cod3_ngl_side_live;
// [rexglue-native] 2026-11-09 rn33: or for the live compare, render/native_compare.h)
bool Live() {
  return g_native.load(std::memory_order_relaxed) || REXCVAR_GET(cod3_ngl_side_live) || cod3::compare::Wanted();
}
// The game's draws are watched (the sky's, the effects', the gun's light) for the dumps or for the live picture
bool Watching() { return REXCVAR_GET(cod3_debug_ngl_side) || Live(); }
// [rexglue-native thread2] 2026-12-01 dumpgate: the debug texture dumps (a texture decoded on the CPU and written as a
// .ppm of up to 3 MB) only where a debug dump is wanted: a dump frame (not a live one, g_quiet) with
// cod3_debug_ngl_side. Some of them ran in every native game with every debug switch off (the front scene's
// materials, ShowSurface's, the trees' Direct3D textures, the effect textures, the color table), right after a level
// load and on the render job's path. Under host load one saint_lo frame took 58 s that way while the game's
// nglListSend waited for it (helpers/saintlo-stall/STALL.md). Watching() is not enough: it is true in every native
// game. (Some callers run on the game's thread, where g_quiet is the worker's last value; the switch still decides.)
bool DebugDumps() { return !g_quiet && REXCVAR_GET(cod3_debug_ngl_side); }
#if defined(COD3_NGL_VK)
std::filesystem::path ScreenshotFolder();  // below: <game folder>/userdata/logs/screenshots
#endif
// dumpgate: once, at the first debug file written (whichever debug switch asked for it), so that a slow run can be
// told apart from one that writes dumps
void NoteDebugDumps() {
  static std::atomic<bool> told{false};
  if (told.exchange(true, std::memory_order_relaxed)) return;
#if defined(COD3_NGL_VK)
  REXLOG_WARN("cod3: ngl side: debug texture dumps are on (cod3_debug_ngl_side): files go to {}; this slows frames",
              cod3::PathToUtf8(ScreenshotFolder()));
#else
  REXLOG_WARN("cod3: ngl side: debug texture dumps are on (cod3_debug_ngl_side); this slows frames");
#endif
}
constexpr uint32_t kMaxScenes = 256;
constexpr size_t kMaxNodes = 20000;
constexpr size_t kMaxTextureBytes = 32u << 20;
// side153: the end of the GPU's memory (512 MB). A texture's surface counted with its padding (pitch and rows rounded up
// to 32 blocks) can run past it when the texture sits at its very end: mace2 ended twice reading 0x20029000 and
// 0x20038000 past it. Every texture read stops there.
constexpr size_t kPhysicalBytes = 0x20000000u;
size_t PhysicalRoom(size_t physical) {
  if (physical < kPhysicalBytes) return kPhysicalBytes - physical;
  // [acct2-decomp] stage 5: a name in the moved streaming pool (TexturePage, below) reads up to the pool's end
  return physical <= 0xFFFFFFFFu ? cod3::native_memory::GpuRoom(static_cast<uint32_t>(physical)) : 0;
}
constexpr size_t kMaxText = 1024;
constexpr int kListedQuads = 48;  // quads and strings listed by the first big dump
// the generic surface node and what it points to (see the top)
constexpr uint32_t kNodeObject = 0x0C;
constexpr uint32_t kNodeSurface = 0x10;
constexpr uint32_t kNodeMaterial = 0x14;
constexpr uint32_t kSurfaceBoxLow = 0x10;
constexpr uint32_t kSurfaceBoxHigh = 0x20;
constexpr uint32_t kSurfaceBuffers = 0x40;  // two of {Direct3D buffer, start, count, index size}, 0x10 bytes apart
constexpr uint32_t kSurfaceFormat = 0x60;  // the address of its format record; the surface itself ends at +0x70
// The format record: a vertex's bytes, then the address of its elements. Read it only through kSurfaceFormat. In most
// surfaces it follows the surface at once, so its words also stand at the surface's +0x70 and +0x74; a posed surface
// has the list of its bones there, 16-bit numbers (2026-12-22: bones 3 and 4 read as the address 0x00030004 ended the
// levels mayenne and crssrds on Windows; dev/agents/nglvk-oop/MULTIPLAYER-CRASH.md).
constexpr uint32_t kFormatStride = 0x00;
constexpr uint32_t kFormatElements = 0x04;
constexpr uint32_t kBufferFetch = 0x18;
constexpr uint32_t kSceneProjection = 0x130;
constexpr uint32_t kSceneViewProjection = 0x1B0;
constexpr int kShownSurfaces = 6;   // generic surfaces shown in full, once
constexpr size_t kShownScenes = 6;  // 3D scenes shown (their cameras), once each
#if defined(NGL_VK_GROWING_DRAWS)
// [rexglue-native thread2] 2026-12-01 drawcut: ngl_vk's list grows to the frame, so the frame's draws aren't capped
// here either: the only bound left is ngl_vk_set_meshes' count, a uint32_t (caps::NoteDraws below never fires)
constexpr uint32_t kMaxDraws = std::numeric_limits<uint32_t>::max();
#else
constexpr uint32_t kMaxDraws = 16384;  // ngl_vk's MAX_MESH_DRAWS
#endif

// [acct2-bro] 2026-11-29 the 11-28 audit's C12 (caps that were silent): the first time a frame's list of draws reaches
// kMaxDraws (draws past it are left out that frame) and the first time ngl_vk refuses a frame's own corners (its
// FRAME_CORNERS room: a posed, moved or effect model is then drawn without them that frame), a log line each with the
// frame, then again at the 10th, 100th, ... time with the count, so a 4-player split screen or a long session that
// reaches one shows it. What is drawn doesn't change.
#if defined(COD3_NGL_VK)
namespace caps {
std::atomic<uint64_t> g_full_frames{0}, g_refused_corners{0};
bool Tenth(uint64_t n) {  // 1, 10, 100, ...
  while (n >= 10 && n % 10 == 0) n /= 10;
  return n == 1;
}
void NoteDraws(size_t count, uint64_t frame) {
  if (count < kMaxDraws) return;
  const uint64_t n = g_full_frames.fetch_add(1, std::memory_order_relaxed) + 1;
  if (Tenth(n))
    REXLOG_WARN("cod3: ngl side: [caps] frame {}: the frame's draws reached kMaxDraws ({}), draws past it left out "
                "that frame ({} such frames so far)", frame, kMaxDraws, n);
}
#if defined(COD3_MP)
// [clock-effects-audit] 2026-12-22: how near a frame comes to ngl_vk's room for the frame's own corners. Every view
// of a split screen takes its posed and moved models and its effect quads from that one room, the effects last, so
// four views ask for up to four times one view's and the C12 lines above only speak once it is full. Counted where
// corners are asked for and closed once a frame, where the frame's draws are handed over; a picture frame
// (cod3_debug_ngl_side) logs the frame's count and the most any frame has asked for. Nothing drawn changes.
class FrameCornerUse {
 public:
  void Asked(uint32_t count, bool given) {
    asked_.fetch_add(count, std::memory_order_relaxed);
    if (!given) refused_.fetch_add(count, std::memory_order_relaxed);
  }

  void CloseFrame(uint64_t frame, uint32_t local_players, bool picture_frame) {
    const uint64_t asked = asked_.exchange(0, std::memory_order_relaxed);
    const uint64_t refused = refused_.exchange(0, std::memory_order_relaxed);
    uint64_t most = most_.load(std::memory_order_relaxed);
    while (asked > most && !most_.compare_exchange_weak(most, asked, std::memory_order_relaxed)) {
    }
    if (picture_frame && REXCVAR_GET(cod3_debug_ngl_side))
      REXLOG_INFO("cod3: ngl side: frame {}: the frame's own corners: {} asked for ({} of them refused), {} the most "
                  "a frame has asked for; {} local players", frame, asked, refused, std::max(most, asked),
                  local_players);
  }

 private:
  std::atomic<uint64_t> asked_{0}, refused_{0}, most_{0};
};
FrameCornerUse& CornerUse() {
  static FrameCornerUse use;
  return use;
}
#endif
uint32_t FrameCorners(const float* corners, uint32_t count) {
  const uint32_t first = [&] {
    const RendererTurn turn;
    return ngl_vk_frame_corners(corners, count);
  }();
#if defined(COD3_MP)
  if (corners && count) CornerUse().Asked(count, first != 0);  // [clock-effects-audit] 2026-12-22
#endif
  if (first || !corners || !count) return first;
  const uint64_t n = g_refused_corners.fetch_add(1, std::memory_order_relaxed) + 1;
  if (Tenth(n))
    REXLOG_WARN("cod3: ngl side: [caps] ngl_vk refused {} of a frame's own corners (its room for the frame's posed and "
                "moved models is full), that model drawn without them ({} refusals so far)", count, n);
  return first;
}
}  // namespace caps
#endif

bool Pointer(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// A physical address (as fetch constants hold them) as the guest sees it; others are already guest addresses.
uint32_t GuestAddress(uint32_t address) { return address < 0x20000000u ? (0xA0000000u | address) : address; }

// [acct2-decomp] 2026-11-12, memory-360's stage 5 (cod3_native_memory_move_pool, off by default, native renderer
// only): the game's streaming pool, the level's textures and meshes (240 MB), in guest virtual memory outside the
// console's 512 MB. A resource header of the game's holds its data's CPU address whole (a texture's fetch words 1
// and 5, a buffer's word at +0x18); this file cut that to the console's 29 bits, which for data in the moved pool
// names another place: the world's surfaces were refused ("a buffer outside physical memory") and textures were read
// from the wrong memory (forest 11-12 19:13: a fifth of the picture differed).
// TexturePage / BufferData: the name this file keeps for such data (its keys, its logs, GuestAddress, PhysicalRoom):
// the physical address as before, or, in the moved pool, the address as it is (0x50000000 and up: no physical address
// is that high, so the two kinds never meet). While the pool isn't moved InMovedPool is false and these are the masks
// they replace.
// [acct2-bro] 2026-11-13 rn72a: a header word in the guest's 0xE0000000 view (memory with 4 KB pages) names physical
// memory 4 KB further on than its low 29 bits. Direct3D adds ((address >> 20) + 0x200) & 0x1000 when the game binds
// (D3DDevice_SetTexture: stage 5's README saw texture header E5FC3097 against the device's 05FC4097), and the
// console's kernel maps that view so (MmIsAddressValid in xkrnl-decomp: physical = address - 0xE0000000 + 0x1000).
// The device's own fetch words have it added already (their top bits are 0, so EViewExtra is 0 for them); the game's
// headers don't, so before rn72a this file read such data 4 KB early from a header, and kept it under another key
// than the device's. cod3_debug_ngl_side_e_view_page adds it as Direct3D does. With cod3_debug_ngl_side on, the
// distinct words seen in that view are counted and logged (the first 16, then at each power of two), so a run says how
// many textures and buffers the view holds.
uint32_t EViewExtra(uint32_t word) { return ((word >> 20) + 0x200u) & 0x1000u; }

void NoteEViewWord(uint32_t word, bool buffer) {
  if (!REXCVAR_GET(cod3_debug_ngl_side)) return;
  const uint32_t page = word & 0xFFFFF000u;
  thread_local uint32_t last = 0;  // the same texture asked for again and again: no lock
  if (page == last) return;
  last = page;
  static std::mutex lock;
  static std::unordered_set<uint32_t> seen;
  static uint32_t textures = 0, buffers = 0;
  std::lock_guard<std::mutex> hold(lock);
  if (seen.size() >= 4096 || !seen.insert(page | (buffer ? 1u : 0u)).second) return;
  const uint32_t n = buffer ? ++buffers : ++textures;
  const size_t all = seen.size();
  if (all <= 16 || (all & (all - 1)) == 0) {
    REXLOG_INFO("cod3: ngl side: rn72a: header words in the 0xE0000000 view so far: {} textures, {} buffers (newest a "
                "{} {:08X}: physical {:08X} by Direct3D's rule, {:08X} by the low 29 bits; e_view_page {}; {} of "
                "its kind)",
                textures, buffers, buffer ? "buffer" : "texture", word, ((word & 0x1FFFF000u) + 0x1000u) & 0x1FFFF000u,
                word & 0x1FFFF000u, REXCVAR_GET(cod3_debug_ngl_side_e_view_page) ? "on" : "off", n);
  }
}

uint32_t TexturePage(uint32_t word) {  // [acct2-decomp] stage 5
  if (cod3::native_memory::InMovedPool(word)) return word & 0xFFFFF000u;
  const uint32_t extra = EViewExtra(word);  // rn72a
  if (extra != 0) {
    NoteEViewWord(word, false);
    if (REXCVAR_GET(cod3_debug_ngl_side_e_view_page)) return ((word & 0x1FFFF000u) + extra) & 0x1FFFF000u;
  }
  return word & 0x1FFFF000u;
}
uint32_t BufferData(uint32_t word) {  // [acct2-decomp] stage 5
  if (cod3::native_memory::InMovedPool(word)) return word & 0xFFFFFFFCu;
  const uint32_t extra = EViewExtra(word);  // rn72a
  if (extra != 0) {
    NoteEViewWord(word, true);
    if (REXCVAR_GET(cod3_debug_ngl_side_e_view_page)) return ((word & 0x1FFFFFFCu) + extra) & 0x1FFFFFFCu;
  }
  return word & 0x1FFFFFFCu;
}

// Inside the guest's views of physical memory (0xA0000000 and up), which are mapped whole, so reading is safe;
// [acct2-decomp] stage 5: or in the moved streaming pool (one block of the move's memory, mapped whole too). The
// checks still made with this guard GPU data (the game's own data went to GameData and Readable, 11-11).
bool Physical(uint32_t address) {
  return (address >= 0xA0000000u && address < 0xFFF00000u) || cod3::native_memory::InMovedPool(address);
}

// [rexglue-native-mem] 2026-11-11: memory-360's stage 3 (cod3_native_memory_move, off by default, native renderer
// only) moves some of the game's CPU-only blocks (Sys_Main's list buffers, the particle pools, the sound banks; with
// cod3_native_memory_move_animheap the AnimHeap's bone matrices too) into guest virtual memory
// (0x50000000-0x70000000), outside the console's 512 MB. This file read game data only where Readable() /
// Physical() allowed (the 0xA0000000 views and the image), so it skipped those blocks without a word: soldiers drawn
// unposed, the objects' own light sets, the moving point lights, the scene's fog and looks gone (memory-360,
// 14:14-14:22). Moved(): an address in the move's memory, committed and readable as the guest sees it (false while
// nothing moved, so with the move off nothing here changes). Readable() and GameData() (Physical() where it guards
// the game's own data, not the GPU's) accept it, and game data there is read as the guest sees it (g::At; DataU32 /
// DataPointer below), never through GpuPointer, whose CheckGpuRead (memory-360's) reports a read of moved memory as
// the GPU's. GPU data (vertices, indices, texture data, fetch constants) keeps Physical() and GpuPointer: their
// addresses mean what they meant.
bool Moved(uint32_t address) { return cod3::native_memory::InMovedMemory(address); }  // [rexglue-native-mem]

// [rexglue-native-mem] 2026-11-11: a read of game data refused here although its address is mapped, readable guest
// memory, which is how the move's blocks were skipped without a word: logged at debug level (cod3_log_detail debug),
// once per line of this file that asked and 256 MB area of the address (a word that isn't a pointer, as a scan of a
// material's words asks about, then can't hide a real one elsewhere). Only refused reads come here, so a read let
// through costs nothing more; a line is looked at for its first 8 refusals and then every 1024th.
constexpr uint32_t kRefusedLines = 1u << 15;                    // [rexglue-native-mem] more than this file's lines
std::array<std::atomic<uint16_t>, kRefusedLines> g_refused{};  // [rexglue-native-mem] per line: refusals seen
std::array<std::atomic<uint16_t>, kRefusedLines> g_refused_logged{};  // [rexglue-native-mem] per line: areas logged

bool MappedGuest(uint32_t address) {  // [rexglue-native-mem] committed and readable, as the guest's page table says
#if defined(COD3_NGL_VK)
  auto* kernel = REX_KERNEL_STATE();
  auto* heap = kernel && kernel->memory() ? kernel->memory()->LookupHeap(address) : nullptr;
  uint32_t protect = 0;
  return heap && heap->QueryProtect(address, &protect) && (protect & rex::memory::kMemoryProtectRead);
#else
  (void)address;
  return false;
#endif
}

// [clock-effects-audit] 2026-12-22: a Direct3D buffer's 32-byte header (the vertex or index buffer object a surface
// points at; its fetch constant is at +0x18). Direct3D takes the header from the process heap, in the guest's virtual
// memory: CreateVertexBuffer (0x822F1410, cod3mp 0x822C0130) asks XMemAlloc (0x824BF8A0, cod3mp 0x82314F40) for 0x20
// bytes with attributes 0x64800000, whose top bit (physical) is clear; only the buffer's data comes from physical
// memory. Readable() accepts physical memory and the program's image only, so the bullet marks and the tire tracks,
// which asked it for the header, left out every node as "no vertex buffer" (results/clock-effects-audit-1221/proof/fx,
// row split-linux-3p-60-fx: 16,251 mark nodes handed over, none drawn). The header is readable where the guest's own
// page table says its first and last words are.
class Direct3DBufferHeader {
 public:
  static bool IsReadable(uint32_t buffer) {
    return Pointer(buffer) && MappedGuest(buffer) && MappedGuest(buffer + kBufferFetch + 4);
  }
};

[[gnu::cold, gnu::noinline]] void NoteRefused(uint32_t address, uint32_t line, const char* check) {
  // [rexglue-native-mem] 2026-11-11: not a pointer (the null pages, not a word's address), the physical views' last
  // MB, or the image's globals that GameData leaves out on purpose (a texture there is a global, not a level's)
  if (address < 0x10000u || (address & 3) || address >= 0xA0000000u) return;
  if (address >= 0x82000000u && address < kImageEnd) return;
  const uint16_t area = static_cast<uint16_t>(1u << (address >> 28));  // 0x0xxxxxxx to 0x9xxxxxxx
  const uint32_t at = line & (kRefusedLines - 1);
  if (g_refused_logged[at].load(std::memory_order_relaxed) & area) return;
  const uint16_t n = g_refused[at].fetch_add(1, std::memory_order_relaxed);
  if (n >= 8 && (n & 1023) != 0) return;
  if (!MappedGuest(address) || (g_refused_logged[at].fetch_or(area, std::memory_order_relaxed) & area)) return;
  REXLOG_DEBUG("cod3: ngl side: {} refused game data at {:08X} (ngl_side.cpp line {}), though that guest memory is "
               "mapped and readable: if the word is a pointer, what it points to is skipped (logged once a line and "
               "area)",
               check, address, line);
}

// Physical memory or the program's own image (code and data, 0x82000000 to the globals past 0x82900000), where some
// materials keep their sampler lists; [rexglue-native-mem] 2026-11-11: or the move's memory (Moved). ReadableHere
// says so and nothing else; Readable notes a refusal (NoteRefused, by the caller's line).
bool ReadableHere(uint32_t address) {  // [rexglue-native-mem] (Readable's body was this, without Moved)
  return !(address & 3) && (Physical(address) || (address >= 0x82000000u && address < kImageEnd) || Moved(address));
}
bool Readable(uint32_t address, uint32_t line = std::source_location::current().line()) {  // [rexglue-native-mem]
  if (ReadableHere(address)) return true;  // [rexglue-native-mem]
  NoteRefused(address, line, "Readable");  // [rexglue-native-mem] 2026-11-11
  return false;                            // [rexglue-native-mem]
}

// [clock-effects-audit] 2026-12-22: a field of the game's data that a reader is about to read, named by its LAST byte
// (object + 0x83 for the word at +0x80; at + 15 for a 16-byte vector). The old material classes' readers (the 12-07
// and 12-08 helpers: oldclasses, impactmark) asked Readable() about that byte. Readable() answers for a word's
// address and refuses any that is not a multiple of four, so all 61 of those checks failed every time and what they
// guard was never read: every cdSimple model was left out ("no model to place its lights from"), and so were cdWorld's
// moving lights ("no model to walk the lights for"), the flags' constants, the water's second texture and scroll, the
// tire tracks' texture, the bullet marks' point lights and the old classes' draw order key. Seen in play:
// results/clock-effects-audit-1221/proof/fx/peek-linux/TALLY.txt (every such node, with 2, 3 and 4 players). None of
// those helpers' proof rows had been run (helpers/oldclasses/OLDCLASSES.md: "all PENDING").
// A field's end is readable when the word that holds its last byte is. cod3_native_field_ends off answers as before
// (never), for comparison.
class FieldEnd {
 public:
  static bool IsReadable(uint32_t last_byte, uint32_t line = std::source_location::current().line()) {
    return REXCVAR_GET(cod3_native_field_ends) && Readable(last_byte & ~3u, line);
  }
};

// [rexglue-native-mem] 2026-11-11: Physical() where it guards a read of the game's own data (bone matrices, NGL
// texture objects, materials' inner blocks and parameters, tree instances; never the GPU's: vertices, indices,
// texture data): the physical views or the move's memory. The image stays out, as with Physical() (a texture there
// is a global, a render target or a default, not a level's).
bool GameData(uint32_t address, uint32_t line = std::source_location::current().line()) {  // [rexglue-native-mem]
  if (Physical(address) || Moved(address)) return true;  // [rexglue-native-mem]
  NoteRefused(address, line, "GameData");                // [rexglue-native-mem]
  return false;                                          // [rexglue-native-mem]
}

// side138: the GPU's data (what a fetch constant's physical address names, seen here at 0xA0000000 and up) is read
// through the host's whole mapping of physical memory, as the GPU emulation reads it. The guest's 0xA0000000 view of a
// page can be unmapped when the game allocated it through another view: saint_lo's and fuelplnt's grass blades (read at
// A539C000) ended the game in side137.
[[maybe_unused]] uint8_t* PhysicalBase() {
#if defined(COD3_NGL_VK)
  static std::atomic<uint8_t*> physical{nullptr};
  uint8_t* p = physical.load(std::memory_order_acquire);
  if (!p) {
    auto* kernel = REX_KERNEL_STATE();
    p = kernel && kernel->memory() ? kernel->memory()->physical_membase() : nullptr;
    physical.store(p, std::memory_order_release);
    static std::atomic<bool> checked{false};  // [rexglue-native/win-port] g::At's offset against the SDK's, once
    if (p && !checked.exchange(true)) {  // [rexglue-native/win-port]
      const uint8_t* sdk = kernel->memory()->TranslateVirtual<uint8_t*>(kEView);  // [rexglue-native/win-port]
      const uint8_t* ours = g::At(kernel->memory()->virtual_membase(), kEView);  // [rexglue-native/win-port]
      if (sdk == ours) {  // [rexglue-native/win-port]
        REXLOG_INFO("cod3: ngl side: guest memory at 0xE0000000 and above is read {} bytes further on in the host, "
                    "as the SDK does", kEViewHostOffset);  // [rexglue-native/win-port]
      } else {  // [rexglue-native/win-port]
        REXLOG_ERROR("cod3: ngl side: guest memory at 0xE0000000: the SDK reads it {} bytes from where this file "
                     "does (kEViewHostOffset {}); what the native renderer reads there is wrong",
                     static_cast<long long>(sdk - ours), kEViewHostOffset);  // [rexglue-native/win-port]
      }  // [rexglue-native/win-port]
    }  // [rexglue-native/win-port]
  }
  return p;
#else
  return nullptr;
#endif
}

// A pointer to the GPU data at a 0xA0000000-view address (others as the guest sees them).
[[maybe_unused]] uint8_t* GpuPointer(uint8_t* base, uint32_t address) {
  // [memory-360] 2026-11-11 10:56 (its line, taken by [rexglue-native-render] 2026-11-11 rn48n): every guest read of
  // the native renderer checked by memory-360's shadow and move; nothing unless cod3_native_memory_shadow or _move
  cod3::native_memory::CheckGpuRead(address);
  uint8_t* physical = address >= 0xA0000000u && address < 0xC0000000u ? PhysicalBase() : nullptr;
  return physical ? physical + (address & 0x1FFFFFFFu) : g::At(base, address);  // [rexglue-native/win-port] g::At
}

[[maybe_unused]] uint32_t GpuU32(uint8_t* base, uint32_t address) {
  uint32_t word;
  std::memcpy(&word, GpuPointer(base, address), 4);
  return __builtin_bswap32(word);  // guest memory is big-endian
}

[[maybe_unused]] uint16_t GpuU16(uint8_t* base, uint32_t address) {
  uint16_t half;
  std::memcpy(&half, GpuPointer(base, address), 2);
  return __builtin_bswap16(half);
}

// [rexglue-native-mem] 2026-11-11: the game's own data (materials, NGL and Direct3D texture objects, passes, names)
// that this file reads through the GPU view (GpuU32 / GpuPointer, side164) is read as the guest sees it when it is in
// the move's memory (Moved): that isn't the GPU's read, so it isn't handed to CheckGpuRead. Anywhere else as before.
[[maybe_unused]] uint8_t* DataPointer(uint8_t* base, uint32_t address) {  // [rexglue-native-mem]
  return address < 0x80000000u && Moved(address) ? g::At(base, address) : GpuPointer(base, address);
}
[[maybe_unused]] uint32_t DataU32(uint8_t* base, uint32_t address) {  // [rexglue-native-mem]
  return address < 0x80000000u && Moved(address) ? g::ReadU32(base, address) : GpuU32(base, address);
}

// Whether the game has memory at this address. The look of a number doesn't tell: 3.88 as a float is 0x407851EC, two
// bone numbers side by side are 0x00030004. Reading where the game has no memory gives zeros on Linux and ends the
// program on Windows. It asks the memory's page table, so it is for listings, not for every surface of a frame.
bool MemoryIsThere(uint32_t address) { return Physical(address) || MappedGuest(address); }

// `count` words of the game's memory for a line in the log.
// (side164: through GpuU32, as a 0xA0000000-view page can be unmapped in the guest's view; see PhysicalBase)
// [rexglue-native-mem] 2026-11-11: DataU32 (the move's memory as the guest sees it, not as a GPU read)
std::string Words(uint8_t* base, uint32_t at, uint32_t count) {
  // the listings show words whose meaning isn't known yet, and follow those that look like an address
  if (!MemoryIsThere(at) || !MemoryIsThere(at + 4 * count - 1)) return "no memory there";
  std::string text;
  char item[12];
  for (uint32_t k = 0; k < count; ++k) {
    std::snprintf(item, sizeof item, "%s%08X", k ? " " : "", DataU32(base, at + 4 * k));  // [rexglue-native-mem]
    text += item;
  }
  return text;
}

}  // namespace
}  // namespace cod3::ngl_side
