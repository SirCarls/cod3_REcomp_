// ngl_side/24_menu_blur_vulkan_start_post_effects.inc: part 24 of 33 of ngl_side.cpp, 1496 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)
// side125: the game's depth of field and its menus' blur, both mixed in by ngl_vk after the 3D and under the quads
// (ngl_vk_set_depth_of_field); the scenes drawn in front of the world (the gun, the arms, cod3mp's side-selection
// soldier; squeezed into kFrontDepth) stay sharp, as the game draws them after its post effects. From the CoD3
// decompile (campaign; cod3mp's are 0x17EA8 further on):
//  - Depth of field: the end of the scene (0x82426500) draws its pass (0x82149C80) while the player is aimed down
//    the sights (0x8253D290: at least 95% of the way; cod3mp 0x824311E0: while fewer than two players share the
//    screen, 0x82BCC878), and the pass draws while its state is on (post_effects.cpp's addresses): it copies the
//    scene, shrinks and blurs it (0x82147608, 0x82147458) and mixes the blur back by depth, from the near distance to
//    the far one. The player's cod3_depth_of_field (post_effects.cpp's) turns it off.
//  - The menus' blur: the end of the scene's 0x82420DE8 (cod3mp 0x8242F390) queues post effect 10 with an amount
//    that fades in while a menu is up (its state 2 or 3); effect 10 (0x8214A908) shrinks and blurs the scene, blurs
//    it twice more, and mixes it over the whole scene by that amount, depth or not.
#if defined(COD3_MP)
constexpr uint32_t kDofOn = 0x82A8F7D4, kDofNear = 0x825C3410, kDofFar = 0x825C3414;
constexpr uint32_t kLocalPlayers = 0x82BCC878;
constexpr uint32_t kMenuBlurState = 0x82BCC8C0, kMenuBlurAmount = 0x82BCC8B0;  // + 4 x the view's player (0 here)
// [acct2-bro] 2026-11-14 rn91a: each local player's in-match menu system (+ 4 x the player;
// test_autojoin_mp.cpp's), its + 0x1C the open page's id, -1 (0xFFFFFFFF) while none is
constexpr uint32_t kMenuSystems = 0x82C6B2CC, kMenuCurrent = 0x1C;
// [acct2-bro] 2026-11-22 rn47y: cod3mp's two screen buffer textures, the campaign's 0x82911068 and 0x8291103C (rn47n;
// globals_sp_to_mp.tsv). cod3mp's list send swaps 0x82A8FBF0 between them every frame (82140000.c, as the
// campaign's 0x82912CE0) and a concussion's quad takes the one it names (82160000.c), as in the campaign.
constexpr uint32_t kMpScreenTextureA = 0x82A8DF74, kMpScreenTextureB = 0x82A8DF48;
#else
constexpr uint32_t kDofOn = 0x829128C4, kDofNear = 0x825B3070, kDofFar = 0x825B3074;
// [acct2-bro] 2026-11-13 rn64a (debug): the near and far planes the pass builds its c0 from (0x82149C80)
constexpr uint32_t kDofNearPlane = 0x825A29B4, kDofFarPlane = 0x825A307C;
constexpr uint32_t kEntityList = 0x82A2AB40, kEntityClient = 0x210, kSightsFraction = 0x8C;
constexpr float kAimedFraction = 0.95f;
constexpr uint32_t kMenuBlurState = 0x82A2ABE4, kMenuBlurAmount = 0x82A2ABE0;
#endif

// [acct2-bro] 2026-11-13 rn64a: the game's mix shader's own numbers (cod3_debug_ngl_side_dof_bands). kDofBandScale
// is its c255.y, the blur's growth per unit of depth outside the two distances; kDofFrontAmount its c255.x, the blur
// of what is nearer than kDofFrontDistance (10 units: the pass's c0.y). Both read from the GPU's registers at the
// game's own draw (rn64b; r37, The Mace, aiming): c255 = (0, 100, 1, 0), and c0 = (6, 0.400172, -inf, 0.958744)
// with a far distance of 144 units: the same depths the native side has on that frame (a37b: 0.400172, 0.958744).
constexpr float kDofBandScale = 100.0f, kDofFrontAmount = 0.0f, kDofFrontDistance = 10.0f;

// Whether the game draws its depth of field pass this frame (before its own on/off): the campaign while aimed down
// the sights (as post_effects.cpp reads it), cod3mp while one player has the screen.
bool DepthOfFieldPassDrawn(uint8_t* base) {
#if defined(COD3_MP)
  return g::ReadU32(base, kLocalPlayers) < 2;
#else
  const uint32_t player = g::ReadU32(base, cod3::addr::kActiveLocalClient);
  const uint32_t list = g::ReadU32(base, kEntityList);
  if (player > 3 || !Pointer(list)) return false;
  const uint32_t entity = g::ReadU32(base, list + 4 * (player + 1));
  if (!Pointer(entity)) return false;
  const uint32_t client = g::ReadU32(base, entity + kEntityClient);
  if (!Pointer(client)) return false;
  const float aimed = g::ReadF32(base, client + kSightsFraction);
  return std::isfinite(aimed) && aimed >= kAimedFraction;
#endif
}

// side127: the menus' blur as the game draws it: post effect 10's own function (campaign 0x8214A908, cod3mp
// 0x821627B0; hooked at the end of this file) called with its amount since the last frame. The menus' state can't
// say: a menu sets it to its last step (4, amount 1) every frame, and the end of the scene draws the blur and clears
// the state before the native side reads it (side126: state 0 on cod3mp's side selection, which the game blurs).
std::atomic<uint32_t> g_menu_blur_amount{0};  // the float's bits
std::atomic<uint32_t> g_menu_blur_calls{0};
// [rexglue-native thread2] 2026-11-24 N1: each split-screen view's recent post effect 10 calls, by the frame (g_frames)
// they were made in. The game calls effect 10 in its render job of list N, which runs after nglListSend N, while
// g_frames is N; the list-send hook waits for that job before list N + 1 counts as sent (side224 / rn62a,
// cod3_native_effects_whole_list, on by default). So at list send N + 1 every call for N is made and final: OnListSend
// snapshots them then (SnapshotMenuBlur), before the frame is posted, and the frame drawing them reads that snapshot.
// The native frame after a list shows its blur: one frame after the game's own picture (50 ms at 20 fps, 7 ms at 144),
// the same one-list delay native's smoke and fire already have, so the blur sits over the effects of its own list.
struct MenuBlurCall {
  uint64_t frame = ~uint64_t{0};
  float amount = 0.0f;
  float rect[4] = {0.0f, 0.0f, 1.0f, 1.0f};
};
struct MenuBlurView {
  static constexpr int kKept = 8;
  MenuBlurCall calls[kKept];
  int next = 0;
};
std::mutex g_menu_blur_views_mutex;
MenuBlurView g_menu_blur_views[4];
std::atomic<int> g_menu_blur_lines{0};  // the debug lines below (calls and native frames), at most kMenuBlurLines
constexpr int kMenuBlurLines = 600;

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 P16 root (owner-video/P16-SWEEP.md section 9). DRAFT, UNTESTED.
// What the native frame takes from the game's frame, kept by the list it belongs to and the game's own view, so the
// frame builder reads its own list's values and never the game's live words (which the game thread is already
// writing for the next list) nor one slot every view writes in turn:
//   - written by the render job of list L (g_frames is L while it runs: the send waits for it, side224): the views
//     whose scene ended (NoteSceneEnd), each view's post effects (KeepPostEffect: words and effect 7's time), the
//     menus' blur call (KeepMenuBlur), the depth of field pass as the game drew it (KeepDepthOfFieldPass);
//   - written at the send of list L (the game thread, OnListSend): the local players and whether a player's page is
//     open (cod3mp), as the game built L.
// The frame that draws list L looks it up by L (FrameRecordWant: the frame before, or the frame itself with
// cod3_native_drawn_list, as MenuBlurViewsThisFrame). No hold: a list without a call has none.
bool DrawnAfterItsRenderJob();  // (27_shader_saves_and_sky_draws.inc) the frame being drawn has its own list's products
namespace p16 {
constexpr uint32_t kTypes = 12, kWords = 12;  // = kPostEffectTypes, kPostEffectWords (below)
struct ViewRecord {
  bool used = false;   // the slot holds a view of this list
  bool split = false;  // its part is a split-screen view's
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  bool glow = false;   // #16: the glow node's lean as it drew in this view (SkyGlowNode)
  float glow_lean[4] = {};  // amount, fade, toward x, toward y
  bool ended = false;
  uint32_t types = 0;  // bit t: post effect t was asked for in this view
  uint32_t words[kTypes][kWords] = {};
  uint32_t film_time = 0;  // effect 7's time as its call found it
};
struct ListRecord {
  uint64_t list = ~uint64_t{0};
  // the views by their part of the screen (ViewSlot): the scene end's calls and cod3mp's scene callbacks 0x82438908 /
  // 0x824389C0 (types 2 and 0) alike, from the scene being drawn
  ViewRecord views[4];
  bool menu_blur_called = false;
  float menu_blur = 0.0f;
  bool dof = false;
  float dof_near = 0.0f, dof_far = 0.0f;
  bool sent = false;
  uint32_t local_players = 1;
  bool page_open = true;
};
constexpr int kKept = 8;
std::mutex g_mutex;
ListRecord g_lists[kKept];
std::atomic<uint64_t> g_views_differ{0};  // lists whose views asked for one post effect differently (not drawn)
std::atomic<uint64_t> g_not_found{0};     // frames whose list had no record (expected: none once running)

bool Old() { return REXCVAR_GET(cod3_debug_p16_old); }
uint64_t Want(uint64_t frame) { return REXCVAR_GET(cod3_native_drawn_list) ? frame : frame - 1; }
// The record of list (made, or an older one in its slot reset); g_mutex held
ListRecord& At(uint64_t list) {
  ListRecord& r = g_lists[list % kKept];
  if (r.list != list) {
    r = ListRecord{};
    r.list = list;
  }
  return r;
}
// A copy of list's record (false: none)
bool Find(uint64_t list, ListRecord* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const ListRecord& r = g_lists[list % kKept];
  if (r.list != list) return false;
  *out = r;
  return true;
}
// The list whose record this frame's post effects take: the frame's own once its render job is done (all of that list's
// values are in then), else the one before. [split-sky] 2026-12-22: it was always the one before (Want), so every post
// effect came one frame late, a fifth of a second at 5 fps.
uint64_t WantForPostEffects(uint64_t frame) { return DrawnAfterItsRenderJob() ? frame : Want(frame); }
// The frame builder's copy for this frame (one lookup a frame: Dump asks twice with pictures)
const ListRecord* ForFrame(uint64_t frame) {
  static ListRecord copy;
  static uint64_t frame_seen = ~uint64_t{0};
  static bool have = false;
  if (frame != frame_seen) {
    frame_seen = frame;
    have = Find(WantForPostEffects(frame), &copy);
    if (!have) g_not_found.fetch_add(1, std::memory_order_relaxed);
  }
  return have ? &copy : nullptr;
}
// The record's view slot for the scene being drawn (by its part; the first free slot for a new one); g_mutex held
int ViewSlot(ListRecord& r, const float part[4], bool split) {
  for (int v = 0; v < 4; ++v)
    if (r.views[v].used && SamePart(r.views[v].part, part)) return v;
  for (int v = 0; v < 4; ++v) {
    if (r.views[v].used) continue;
    r.views[v].used = true;
    r.views[v].split = split;
    std::memcpy(r.views[v].part, part, sizeof r.views[v].part);
    return v;
  }
  return 3;  // more than four parts can't happen (four players); the last slot then
}
// #11: the view the post-effect consumers draw for (-1: the whole picture), the frame builder's
thread_local int t_post_view = -1;
std::atomic<uint64_t> g_glow_views_differ{0};  // #16: frames whose views' glow lean differed (drawn without a lean)
}  // namespace p16

float MenuBlurThisFrame(uint64_t frame) {
  if (!p16::Old()) {  // [rexglue-native thread2] 2026-12-01 P16 root: the list's own call, no hold (H7 gone)
    const p16::ListRecord* r = p16::ForFrame(frame);
    return r && r->menu_blur_called && std::isfinite(r->menu_blur) ? std::clamp(r->menu_blur, 0.0f, 1.0f) : 0.0f;
  }
  static uint64_t frame_seen = ~uint64_t{0};
  static uint32_t calls_seen = 0;
  static float blur = 0.0f;
  static int missed = 0;
  if (frame != frame_seen) {  // Dump asks twice in a frame with pictures
    frame_seen = frame;
    const uint32_t calls = g_menu_blur_calls.load(std::memory_order_acquire);
    if (calls != calls_seen) {
      const uint32_t bits = g_menu_blur_amount.load(std::memory_order_relaxed);
      float amount;
      std::memcpy(&amount, &bits, sizeof amount);
      blur = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : 0.0f;
      missed = 0;
    } else if (++missed > 2) {  // a frame can slip between the game's call and this one (side128: after a long frame)
      blur = 0.0f;
    }
    calls_seen = calls;
  }
  return blur;
}

#if defined(COD3_MP)
// [rexglue-native thread2] 2026-11-24 N1: each view's menus' blur this frame (as MenuBlurThisFrame, per view): a view
// called since the last frame has its amount and rectangle; one not called for more than 2 frames has none.
struct ViewBlur {
  int player;
  float amount;
  float rect[4];
};
// A list's calls as they were at the next list send (SnapshotMenuBlur), a few kept for the frames that draw them
struct MenuBlurSnapshot {
  uint64_t calls_frame = ~uint64_t{0};
  int count = 0;
  ViewBlur views[4];
};
MenuBlurSnapshot g_menu_blur_snapshots[8];
int g_menu_blur_snapshot_next = 0;

int MenuBlurViewsThisFrame(uint64_t frame, ViewBlur out[4]) {
  // the list this frame draws had its calls made in it: frame - 1 for a frame posted at list send (the worker, the
  // game's thread, a picture), the held frame itself with cod3_native_drawn_list (drawn at the next list send)
  const uint64_t want = REXCVAR_GET(cod3_native_drawn_list) ? frame : frame - 1;
  std::lock_guard<std::mutex> lock(g_menu_blur_views_mutex);
  for (const MenuBlurSnapshot& snap : g_menu_blur_snapshots) {
    if (snap.calls_frame != want) continue;
    for (int i = 0; i < snap.count; ++i) out[i] = snap.views[i];
    return snap.count;
  }
  if (REXCVAR_GET(cod3_debug_ngl_side) && g_menu_blur_lines.load(std::memory_order_relaxed) > 0 &&
      g_menu_blur_lines.fetch_add(1, std::memory_order_relaxed) < kMenuBlurLines)
    REXLOG_INFO("cod3: ngl side: N1 no snapshot of list {} for frame {}", want, frame);
  return 0;
}
#endif  // COD3_MP

// OnListSend, after the wait for the last list's render job: that list's (g_frames') effect 10 calls, kept for the frame
// that draws it
void SnapshotMenuBlur(uint8_t* base) {
#if defined(COD3_MP)
  {  // [rexglue-native thread2] 2026-12-01 P16 root: the list being sent (g_frames + 1) as the game built it
    const uint32_t menus = g::ReadU32(base, kMenuSystems);
    std::lock_guard<std::mutex> lock(p16::g_mutex);
    p16::ListRecord& r = p16::At(g_frames + 1);
    r.sent = true;
    r.local_players = g::ReadU32(base, kLocalPlayers);
    r.page_open = !Pointer(menus) || g::ReadU32(base, menus + kMenuCurrent) != 0xFFFFFFFFu;
  }
  const uint64_t list = g_frames;
  std::lock_guard<std::mutex> lock(g_menu_blur_views_mutex);
  MenuBlurSnapshot& snap = g_menu_blur_snapshots[g_menu_blur_snapshot_next];
  g_menu_blur_snapshot_next = (g_menu_blur_snapshot_next + 1) % 8;
  snap.calls_frame = list;
  snap.count = 0;
  for (int i = 0; i < 4; ++i) {
    for (const MenuBlurCall& c : g_menu_blur_views[i].calls) {
      if (c.frame != list || !(c.amount > 0.0f)) continue;
      snap.views[snap.count++] = ViewBlur{i, c.amount, {c.rect[0], c.rect[1], c.rect[2], c.rect[3]}};
      break;
    }
  }
  if (REXCVAR_GET(cod3_debug_ngl_side) && g_menu_blur_lines.load(std::memory_order_relaxed) > 0 &&
      g_menu_blur_lines.fetch_add(1, std::memory_order_relaxed) < kMenuBlurLines)
    REXLOG_INFO("cod3: ngl side: N1 snapshot of list {}: {} view(s) (slot {})", list, snap.count,
                (g_menu_blur_snapshot_next + 7) % 8);
#else
  (void)base;
#endif
}

}  // namespace

// From the hook on post effect 10's function: the amount it was drawn with.
void KeepMenuBlur(float amount) {
  uint32_t bits;
  std::memcpy(&bits, &amount, sizeof bits);
  g_menu_blur_amount.store(bits, std::memory_order_relaxed);
  g_menu_blur_calls.fetch_add(1, std::memory_order_release);
  std::lock_guard<std::mutex> lock(p16::g_mutex);  // P16 root: kept by the list this job draws
  p16::ListRecord& r = p16::At(g_frames);
  r.menu_blur_called = true;
  r.menu_blur = amount;
}

// [rexglue-native thread2] 2026-12-01 P16 root (post_effects.cpp, the render job's thread): a view's scene ended in
// this list; the depth of field pass drawn with these distances
void NoteSceneEnd(uint8_t* base, int view) {
  (void)view;  // the game's player; the record keys views by their part of the screen (the same identity, H9)
  float part[4];
  const bool split = CurrentScenePart(base, part);
  std::lock_guard<std::mutex> lock(p16::g_mutex);
  p16::ListRecord& r = p16::At(g_frames);
  r.views[p16::ViewSlot(r, part, split)].ended = true;
}
void KeepDepthOfFieldPass(float near_distance, float far_distance) {
  std::lock_guard<std::mutex> lock(p16::g_mutex);
  p16::ListRecord& r = p16::At(g_frames);
  r.dof = true;
  r.dof_near = near_distance;
  r.dof_far = far_distance;
}

// [rexglue-native thread2] 2026-11-24 N1 (drafts/SPLIT-MENU-BLUR.md): in split screen the game calls post effect 10 once
// per view, each call blurring only that view's rectangle (cod3mp FUN_821627b0: x0 y0 x1 y1 at [0x82A8C134] + 0x380 in
// clip space, mapped to (v + 1) / 2 and used as pixels from the top-left). Matched pictures (fps1/wk-n1pic2, frame 1920,
// 4 players on the side selection): every quarter blurred and darkened behind the menu, native sharp. Each call is kept
// by the player whose scene is ending (post_effects.cpp SceneView), with its rectangle and amount.
void KeepMenuBlurView(uint8_t* base, float amount) {
#if defined(COD3_MP)
  const int view = cod3::post_effects::SceneView();
  if (view < 0 || view >= 4 || !std::isfinite(amount)) return;
  constexpr uint32_t kPostViewRectPointer = 0x82A8C134, kPostViewRect = 0x380;
  const uint32_t at = g::ReadU32(base, kPostViewRectPointer);
  if (!Pointer(at) || !Readable(at + kPostViewRect + 12)) return;
  float rect[4];
  for (uint32_t i = 0; i < 4; ++i) rect[i] = (g::ReadF32(base, at + kPostViewRect + 4 * i) + 1.0f) * 0.5f;
  const uint64_t frame = g_frames;  // the list being drawn: its render job runs before the next list send (side224)
  {
    std::lock_guard<std::mutex> lock(g_menu_blur_views_mutex);
    MenuBlurView& v = g_menu_blur_views[view];
    MenuBlurCall& c = v.calls[v.next];
    v.next = (v.next + 1) % MenuBlurView::kKept;
    c.frame = frame;
    c.amount = std::clamp(amount, 0.0f, 1.0f);
    std::memcpy(c.rect, rect, sizeof rect);
  }
  if (REXCVAR_GET(cod3_debug_ngl_side) && amount > 0.0f &&
      g_menu_blur_lines.fetch_add(1, std::memory_order_relaxed) < kMenuBlurLines)
    REXLOG_INFO("cod3: ngl side: N1 call frame {} view {} amount {:.2f}", frame, view + 1, amount);
#else
  (void)base;
  (void)amount;
#endif
}

// [acct2-bro] 2026-11-14 rn89c (debug): what post effect 10 is called with besides its amount, and the four players'
// menus' blur states then (m107: in cod3mp the native picture took an amount of 1.00 for about 2 s after the spawn,
// while the game's own picture shows no blur). With cod3_debug_ngl_side: the first 40 calls with an amount.
void NoteMenuBlurCall(uint8_t* base, uint32_t r3, uint32_t r4, uint32_t r5, float amount) {
  static std::atomic<int> said{0};
  if (!(amount > 0.0f) || !REXCVAR_GET(cod3_debug_ngl_side) || said.fetch_add(1, std::memory_order_relaxed) >= 40) {
    return;
  }
  // [rexglue-native thread2] 2026-11-24 N1 (drafts/SPLIT-MENU-BLUR.md): post effect 10 blurs only the rectangle of the
  // view being drawn: four floats at [0x82A8C134] + 0x380 (x0, y0, x1, y1 in clip space), each mapped to (v + 1) / 2
  // and used as the resolve's source point in pixels (cod3mp FUN_821627b0), so fractions from the top-left. cod3mp's
  // address; the campaign has one view.
  float rect[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
#if defined(COD3_MP)
  constexpr uint32_t kPostViewRectPointer = 0x82A8C134, kPostViewRect = 0x380;
  const uint32_t view = g::ReadU32(base, kPostViewRectPointer);
  if (Pointer(view) && Readable(view + kPostViewRect + 12))
    for (uint32_t i = 0; i < 4; ++i) rect[i] = (g::ReadF32(base, view + kPostViewRect + 4 * i) + 1.0f) * 0.5f;
#endif
  REXLOG_INFO("cod3: ngl side: rn89c post effect 10: amount {:.3f}, r3 {:08X} r4 {:08X} r5 {:08X}; the menus' blur "
              "states {} {} {} {} (frame {}); its rectangle {:.3f} {:.3f} {:.3f} {:.3f}",
              amount, r3, r4, r5, g::ReadU32(base, kMenuBlurState), g::ReadU32(base, kMenuBlurState + 4),
              g::ReadU32(base, kMenuBlurState + 8), g::ReadU32(base, kMenuBlurState + 12), g_frames, rect[0], rect[1],
              rect[2], rect[3]);
}

namespace {
// side130: every post effect the game asks for, from its dispatcher (campaign 0x8214B0B0, cod3mp 0x82162F58; hooked at
// the end of this file): r3 the type, r4 its 0x30 bytes of parameters (the first word 1: on). For now only counted and
// logged with the pictures, to see which ones each level uses (0 glow, 1 tint, 3 color grading, 4 motion blur, 7 film,
// 10 the menus' blur; side127's switches).
constexpr uint32_t kPostEffectTypes = 12, kPostEffectWords = 12;
struct PostEffectSeen {
  std::atomic<uint32_t> calls{0};
  uint32_t words[kPostEffectWords] = {};
};
PostEffectSeen g_post_effects[kPostEffectTypes];

void LogPostEffects(uint8_t* base, uint64_t frame) {
  (void)base;
  static uint32_t logged[kPostEffectTypes] = {};
  std::string text;
  for (uint32_t type = 0; type < kPostEffectTypes; ++type) {
    const uint32_t calls = g_post_effects[type].calls.load(std::memory_order_acquire);
    if (calls == logged[type]) continue;
    char item[160];
    const uint32_t* w = g_post_effects[type].words;
    float f[6];
    std::memcpy(f, w + 1, sizeof f);
    std::snprintf(item, sizeof item, "%s%u x%u (%08X; %.3g %.3g %.3g %.3g %.3g %.3g)", text.empty() ? "" : ", ", type,
                  calls - logged[type], w[0], f[0], f[1], f[2], f[3], f[4], f[5]);
    text += item;
    logged[type] = calls;
  }
  REXLOG_INFO("cod3: ngl side: frame {}: the game's post effects since the last picture: {}", frame,
              text.empty() ? "none" : text);
}
}  // namespace

// side170: the apsColorUVANode draws (see cod3_debug_skip_color_uv_nodes), on the render job's threads: counted, and
// the first few nodes of each kind of mesh logged. Their layout, from 0x820FCD70 and its 0x820FD788: +0x10..+0x4F a
// matrix (the Render's 0x8210FFE8 takes it when the mesh's +0x6C is 0), +0x50 the instance's position, +0x60 the color (the mesh's color, times the instance's), +0x70 / +0x74 / +0x78 the instance's own vertex
// data (start, count, size), +0x7C flags (bit 3: past the fog), +0xB0 the mesh (its +0x30 / +0x34 the blend,
// +0x60 / +0x64 the texture coordinates' motion, +0x80..+0x8C four values passed to the shader).
std::atomic<uint32_t> g_color_uv_draws{0};

// side179: whether the game draws a node of the kind with this bit of cod3_debug_skip_game_draws
bool KeepGameDraw(uint32_t bit) {
  return (static_cast<uint32_t>(REXCVAR_GET(cod3_debug_skip_game_draws)) & bit) == 0;
}

bool KeepColorUvNode(uint8_t* base, uint32_t node) {
  g_color_uv_draws.fetch_add(1, std::memory_order_relaxed);
  if (Watching() && Pointer(node)) {
    static std::mutex lock;
    static std::unordered_set<uint32_t> shown;
    const uint32_t mesh = g::ReadU32(base, node + 0xB0);
    std::lock_guard<std::mutex> hold(lock);
    if (shown.size() < 8 && shown.insert(mesh).second) {
      std::string words;
      for (uint32_t i = 0; i < 0xA0 && Pointer(mesh); i += 4) {
        char item[12];
        std::snprintf(item, sizeof item, "%s%08X", i % 0x10 ? " " : (i ? " | " : ""), g::ReadU32(base, mesh + i));
        words += item;
      }
      REXLOG_INFO("cod3: ngl side: an apsColorUVANode {:08X}: at ({:.1f} {:.1f} {:.1f}), its matrix's last row ({:.1f} "
                  "{:.1f} {:.1f}), color ({:.3f} {:.3f} {:.3f} {:.3f}), flags {:08X}, own vertices {:08X} x{} of {} "
                  "bytes; its mesh {:08X}: {}",
                  node, g::ReadF32(base, node + 0x50), g::ReadF32(base, node + 0x54), g::ReadF32(base, node + 0x58),
                  g::ReadF32(base, node + 0x40), g::ReadF32(base, node + 0x44), g::ReadF32(base, node + 0x48),
                  g::ReadF32(base, node + 0x60), g::ReadF32(base, node + 0x64), g::ReadF32(base, node + 0x68),
                  g::ReadF32(base, node + 0x6C), g::ReadU32(base, node + 0x7C), g::ReadU32(base, node + 0x70),
                  g::ReadU32(base, node + 0x74), g::ReadU32(base, node + 0x78), mesh, words);
    }
  }
  return !REXCVAR_GET(cod3_debug_skip_color_uv_nodes);
}

// [rexglue-native] 2026-11-09 rn13: the game's draws counted by call site (the return address of Direct3D's draw),
// with cod3_debug_ngl_side, and listed with each picture, to find the draws the native side has no counterpart for
// (The Mace's rain: not its effect flushes, apsColorUVANode draws or the two node kinds of side179).
// cod3_debug_skip_game_call_site leaves one call site's draws out of the game's own picture.
// rn43e: the counter is built without ngl_vk too (OnDraw counts in every build; only the listing needs ngl_vk).
#endif  // COD3_NGL_VK
std::mutex g_draw_sites_lock;
std::unordered_map<uint32_t, uint32_t> g_draw_sites;

void CountDrawSite(uint32_t call_site) {
  std::lock_guard<std::mutex> hold(g_draw_sites_lock);
  if (g_draw_sites.size() < 4096 || g_draw_sites.count(call_site)) ++g_draw_sites[call_site];
}
#if defined(COD3_NGL_VK)  // rn43e

// The call sites since the last call, in address order: " <site> x<draws>" each
std::string TakeDrawSites() {
  std::vector<std::pair<uint32_t, uint32_t>> sites;
  {
    std::lock_guard<std::mutex> hold(g_draw_sites_lock);
    sites.assign(g_draw_sites.begin(), g_draw_sites.end());
    g_draw_sites.clear();
  }
  std::sort(sites.begin(), sites.end());
  std::string text;
  for (const auto& site : sites) {
    char item[32];
    std::snprintf(item, sizeof item, " %08X x%u", site.first, site.second);
    text += item;
  }
  return text;
}

bool SkipGamePostEffect(uint32_t type) {  // side200
  return type < 31 && ((static_cast<uint32_t>(REXCVAR_GET(cod3_debug_skip_game_post_effects)) >> type) & 1) != 0;
}

namespace {
void SaveShader(uint8_t* base, uint32_t shader, uint32_t header_at, uint32_t block_at, bool vertex,
                const std::string& prefix);

// [rexglue-native] 2026-11-10 rn41b: post effect 7's time, stepped 1/30 at each of its calls by the dispatcher's branch
// for it (campaign 0x8214B0B0; cod3mp's 0x82162F58 has the same branch, globals_sp_to_mp.tsv), kept as its last call
// found it (the float's bits) for Film
#if defined(COD3_MP)
constexpr uint32_t kPostEffect7Time = 0x82A8FA08;
#else
constexpr uint32_t kPostEffect7Time = 0x82912AF8;
#endif
std::atomic<uint32_t> g_film_time{0};

// [rexglue-native] 2026-11-11 rn47h (debug, while watching): where in the game's frame its post effects are drawn. The
// game's own draws are counted from each list send (OnDraw, OnListSend); KeepPostEffect says how many had been made
// when an effect was asked for, and the next list send how many the whole frame had. If the two are the same, the
// effects come after everything the list holds (the gun and the HUD too); if draws follow, those are drawn over them.
std::atomic<uint32_t> g_game_draws_since_send{0};
std::atomic<int> g_effect_order_said{0}, g_effect_order_frames{0};

// [rexglue-native] 2026-11-11 rn47k (debug, while watching): which scene the game is drawing when it asks for post
// effects 4 and 7. rn47h's count only saw the mesh draws; the 2D is drawn by other calls. A scene's render
// (0x8214F770) draws its children first, then calls up to four callbacks of its own around its lists (scene +0x318
// at its start, +0x300 before its lists, +0x308 after the opaque ones, +0x310 after all), and the function that asks
// for the effects (0x82426500) has no caller in the decompile: it is one of those callbacks. The scene being drawn is
// the game's global at kSceneBeingDrawn; its place among the frame's scenes (the order the native side keeps, children
// first) says which 2D lies under the effects and which over them.
#if !defined(COD3_MP)
constexpr uint32_t kSceneBeingDrawn = 0x8290E9AC;
// rn47l: the scene callback called before a scene's own lists, and the campaign's function that asks for the post
// effects (0x82426500: 1, 3, 4, the menus' blur, 7)
constexpr uint32_t kSceneBeforeLists = 0x300, kPostEffectsCallback = 0x82426500;
// rn47n: the game's two screen buffer textures (NGL textures; the list send, 0x82130000's, takes them in turns)
constexpr uint32_t kScreenTextureA = 0x82911068, kScreenTextureB = 0x8291103C;
std::mutex g_scene_orders_mutex;
std::vector<std::pair<uint32_t, int>> g_scene_orders;  // the last frame taken: its scenes and their order
std::string g_quad_orders;                             // and how many quads each order holds
uint64_t g_scene_orders_frame = 0;

void ProbeEffectScene(uint8_t* base, uint32_t type) {
  static std::atomic<int> said{0};
  if (said.fetch_add(1, std::memory_order_relaxed) >= 16) return;
  const uint32_t scene = g::ReadU32(base, kSceneBeingDrawn);
  int order = -1, count = 0;
  uint64_t taken = 0;
  std::string quads;
  {
    std::lock_guard<std::mutex> lock(g_scene_orders_mutex);
    for (const auto& [s, o] : g_scene_orders)
      if (s == scene) order = o;
    count = static_cast<int>(g_scene_orders.size());
    quads = g_quad_orders;
    taken = g_scene_orders_frame;
  }
  REXLOG_INFO("cod3: ngl side: rn47k post effect {} asked for at frame {} while scene {:08X} is drawn: order {} of {} "
              "(the scenes of frame {}); its callbacks +300 {:08X}, +308 {:08X}, +310 {:08X}, +318 {:08X}; that "
              "frame's quads by scene order:{}",
              type, g_frames, scene, order, count, taken,
              Pointer(scene) ? g::ReadU32(base, scene + 0x300) : 0, Pointer(scene) ? g::ReadU32(base, scene + 0x308) : 0,
              Pointer(scene) ? g::ReadU32(base, scene + 0x310) : 0, Pointer(scene) ? g::ReadU32(base, scene + 0x318) : 0,
              quads);
}
#endif

#if !defined(COD3_MP)
// side201: post effect 3, as the dispatcher's branch for it draws it (campaign 0x8214B0B0): texture stage 1 is one of
// the game's screen copies, *(kScreenCopies + 4 x *kScreenCopyIndex) (0x822EBE40), then the full-screen pass 0x8214AC90
// with the shader object *kPostEffect3Shader and no constants. Its parameters (0, 1280, 720, 0, 1.0, a pointer on
// Island) aren't read. Brightness (type 2) is the same pass with *kPostEffect2Shader and two constants.
constexpr uint32_t kPostEffect3Shader = 0x829125D0, kPostEffect2Shader = 0x829125D8;
constexpr uint32_t kScreenCopies = 0x82912AE8, kScreenCopyIndex = 0x829128D4;

// Once, while watching: both shaders saved for ps_names.py (ngl-side-postfx3-ps-*.bin, ngl-side-postfx2-ps-*.bin) and
// the screen copy's texture object logged, to name post effect 3's shader and see what it reads.
void ProbePostEffect3(uint8_t* base) {
  static std::atomic<bool> probed{false};
  if (!Watching() || probed.exchange(true)) return;
  SaveShader(base, g::ReadU32(base, kPostEffect3Shader), 0x28, 0x18, false, "ngl-side-postfx3");
  SaveShader(base, g::ReadU32(base, kPostEffect2Shader), 0x28, 0x18, false, "ngl-side-postfx2");
  const uint32_t index = g::ReadU32(base, kScreenCopyIndex);
  const uint32_t texture = index < 16 ? g::ReadU32(base, kScreenCopies + 4 * index) : 0;
  REXLOG_INFO("cod3: ngl side: post effect 3: stage 1 is screen copy {} ({:08X}): {}", index, texture,
              Pointer(texture) ? Words(base, texture, 0x10) : std::string("not a pointer"));
}

// [rexglue-native] 2026-11-10 rn41b: post effect 7, as the dispatcher's branch for it draws it (decomp 0x8214B0B0):
// two full-screen passes from the screen copy (0x8214AEA0, stage 0 clamped, stage 1 wrapped). First the shader object
// *kPostEffect7First with c0 = (words 4, 5, 6, a time stepped 1/30 at each call, kPostEffect7Time), c1 = words 7-10,
// c2 = (word 11 three times, 1); then *kPostEffect7Second with c0 = 1 - word 1 (all four), c1 = word 1, c2 = (words 2,
// 3, 0, 0). rn9's dump of The Mace has a second shader that fits (D7B45AAE96CFCD55: out = tf0(uv) x c0 + tf1(uv +
// c2.xy) x c1, a copy of the picture moved by words 2 and 3 mixed in by word 1) and a first one that may
// (470878A4FB9D8A6F: taps of the picture around each pixel at random places c0.x apart, a grain mixed in by c0.y, then
// mixed by c0.z toward the gray of (color x c2) times c1). Seen with the pictures (side130): about 215 calls in 600
// frames, words 1-6 (0.5, two small offsets, 0.003, 0, 0.44); in a shellshock word 5 0.108. A check before drawing it
// natively (debug only): both shaders saved once (ngl-side-postfx7a/b) and all its words with the frames it comes on:
// the first 16 calls from frame 2990, and up to 12 calls whose word 5 isn't 0.
constexpr uint32_t kPostEffect7First = 0x829125B8, kPostEffect7Second = 0x829125BC;

void ProbePostEffect7(uint8_t* base, uint32_t parameters) {
  if (!REXCVAR_GET(cod3_debug_ngl_side) || !Watching()) return;
  static std::atomic<bool> saved{false};
  if (!saved.exchange(true)) {
    SaveShader(base, g::ReadU32(base, kPostEffect7First), 0x28, 0x18, false, "ngl-side-postfx7a");
    SaveShader(base, g::ReadU32(base, kPostEffect7Second), 0x28, 0x18, false, "ngl-side-postfx7b");
  }
  static std::atomic<int> early{0}, strong{0};
  const bool grain = g::ReadF32(base, parameters + 20) != 0.0f;
  std::atomic<int>& count = grain ? strong : early;
  if ((!grain && g_frames < 2990) || count.fetch_add(1, std::memory_order_relaxed) >= (grain ? 12 : 16)) return;
  std::string words;
  char item[24];
  for (uint32_t i = 1; i < 12; ++i) {
    std::snprintf(item, sizeof item, " %.4g", g::ReadF32(base, parameters + 4 * i));
    words += item;
  }
  REXLOG_INFO("cod3: ngl side: rn41b post effect 7 at frame {} (word 0 {:08X}): words 1-11:{}; its time {:.4f}",
              g_frames, g::ReadU32(base, parameters), words, g::ReadF32(base, kPostEffect7Time));
}

// [rexglue-native] 2026-11-11 rn47f: post effect 4, the afterimage the game runs while the player is hurt or a shell
// bursts close by (The Mace 3300 and 4500, St-Bert 2400: every pair whose native picture is too dark or too flat has
// it; the native side does not draw it yet). The dispatcher's branch (decomp 0x8214B0B0, type 4): s = word 1 (0.37
// to 0.49 seen), d = word 2 (0.0185 to 0.0247, stored at 0x825A2854); pixel constants c0 = (1 - s, 1 - s, 1 - s, 1),
// c1 = (s, s, s, 0); then 0x82149950 with the state at 0x82910FB4 and the shader object *kPostEffect4Shader:
//  - the picture so far is copied into the screen copy *0x82911020 (texture 0); texture 1 is the state's own
//    picture (state +0x14), the one this effect keeps from frame to frame;
//  - first the shader is drawn INTO that kept picture with the corners' coordinates drawn in by d on every side
//    (0x821472C8: (d, d), (1 - d, d), (d, 1 - d)), so the kept picture grows outward a little every frame;
//  - then the same shader with the same constants is drawn over the screen with plain coordinates (0x821473A8).
// Once, while watching: its two words, the kept picture's and the screen copy's texture objects, and the shader
// saved (ngl-side-postfx4-ps-*.bin) so its microcode can be read (what it does with c0, c1 and the two textures).
constexpr uint32_t kPostEffect4Shader = 0x829125E4, kPostEffect4State = 0x82910FB4, kPostEffect4Copy = 0x82911020;
void ProbePostEffect4(uint8_t* base, uint32_t parameters) {
  static std::atomic<int> said{0};
  if (!Watching()) return;
  const int k = said.fetch_add(1, std::memory_order_relaxed);
  if (k == 0) SaveShader(base, g::ReadU32(base, kPostEffect4Shader), 0x28, 0x18, false, "ngl-side-postfx4");
  if (k >= 6) return;
  const uint32_t kept = g::ReadU32(base, kPostEffect4State + 0x14), copy = g::ReadU32(base, kPostEffect4Copy);
  REXLOG_INFO("cod3: ngl side: rn47f post effect 4 at frame {} (word 0 {:08X}): s {:.4f}, d {:.4f}; the kept picture "
              "{}; the screen copy {}",
              g_frames, g::ReadU32(base, parameters), g::ReadF32(base, parameters + 4),
              g::ReadF32(base, parameters + 8), TextureText(base, kept), TextureText(base, copy));
  // rn47g: both are Direct3D texture objects, not NGL's (TextureText reads them wrongly): their six format words at
  // +0x1C (the third holds width - 1 in its low 13 bits and height - 1 in the next 13), to see the kept picture's size
  if (k == 0 && Pointer(kept) && Pointer(copy))
    REXLOG_INFO("cod3: ngl side: rn47g post effect 4's pictures: the kept one's format words {}; the screen copy's {}",
                Words(base, kept + 0x1C, 6), Words(base, copy + 0x1C, 6));
}
#endif
}  // namespace

void KeepPostEffect(uint8_t* base, uint32_t type, uint32_t parameters) {
  if (type >= kPostEffectTypes || !Pointer(parameters)) return;
  PostEffectSeen& seen = g_post_effects[type];
  {  // [rexglue-native thread2] 2026-12-01 P16 root: kept by (list, the game's view), not in one slot for every view
    static_assert(p16::kTypes == kPostEffectTypes && p16::kWords == kPostEffectWords);
    float part[4];
    const bool split = CurrentScenePart(base, part);  // the scene end's and the scene callbacks' view alike
    std::lock_guard<std::mutex> lock(p16::g_mutex);
    p16::ListRecord& record = p16::At(g_frames);
    const int view = p16::ViewSlot(record, part, split);
    p16::ViewRecord& v = record.views[view];
    v.types |= 1u << type;
    for (uint32_t i = 0; i < kPostEffectWords; ++i) v.words[type][i] = g::ReadU32(base, parameters + 4 * i);
    if (type == 7) v.film_time = g::ReadU32(base, kPostEffect7Time);
    cod3::slot_trace::Write(cod3::slot_trace::kPostEffectWords, view, static_cast<int64_t>(g_frames));
  }
  for (uint32_t i = 0; i < kPostEffectWords; ++i) seen.words[i] = g::ReadU32(base, parameters + 4 * i);
  seen.calls.fetch_add(1, std::memory_order_release);
  if (type == 7) g_film_time.store(g::ReadU32(base, kPostEffect7Time), std::memory_order_relaxed);  // rn41b
#if !defined(COD3_MP)
  if (type == 3) ProbePostEffect3(base);
  if (type == 7) ProbePostEffect7(base, parameters);  // rn41b
  if (type == 4) ProbePostEffect4(base, parameters);  // rn47f
  if ((type == 4 || type == 7) && Watching()) ProbeEffectScene(base, type);  // rn47k
#endif
  if (Watching() && (type == 4 || type == 7 || g_frames % 600 == 450) &&
      g_effect_order_said.fetch_add(1, std::memory_order_relaxed) < 40) {  // rn47h
    g_effect_order_frames.store(2, std::memory_order_relaxed);
    REXLOG_INFO("cod3: ngl side: rn47h post effect {} asked for at frame {} after {} of the game's draws since the "
                "list was sent",
                type, g_frames, g_game_draws_since_send.load(std::memory_order_relaxed));
  }
  static std::atomic<int> calls_seen{0};  // side202: the order the game asks for its post effects in, once mid-level
  if (Watching()) {
    const int k = calls_seen.fetch_add(1, std::memory_order_relaxed);
    if (k >= 3000 && k < 3012) REXLOG_INFO("cod3: ngl side: post effect call {}: type {}", k, type);
  }
}

namespace {

// P16 root: a list whose views asked for one post effect differently (counted; drawn by none until ngl_vk has
// per-view rectangles for it)
void ViewsDifferNote(uint32_t type) {
  const uint64_t n = p16::g_views_differ.fetch_add(1, std::memory_order_relaxed);
  if (n < 8 || n % 3600 == 0)
    REXLOG_INFO("cod3: ngl side: P16 post effect {}: the split-screen views asked for it differently in one list "
                "({} such lists); not drawn over the whole picture", type, n + 1);
}
// P16 root: effect 7's time as the chosen view's call found it (0 when none)
uint32_t FilmTimeThisFrame(uint64_t frame) {
  const p16::ListRecord* r = p16::ForFrame(frame);
  if (!r) return 0;
  if (p16::t_post_view >= 0) return r->views[p16::t_post_view].film_time;  // #11
  for (const p16::ViewRecord& v : r->views)
    if (v.types & (1u << 7)) return v.film_time;
  return 0;
}

// side132: post effect `type` as the game asked for it this frame (the dispatcher's hook): its parameters' words, or
// null when it wasn't (held through two missed frames, as the menus' blur: a call can slip past a frame)
const uint32_t* PostEffectThisFrame(uint32_t type, uint64_t frame) {
  if (!p16::Old()) {
    // [rexglue-native thread2] 2026-12-01 P16 root: the list's own words. Drawn over the whole picture only when every
    // view whose scene ended in the list asked for it with the same words (one view: always); views that differ need
    // per-view rectangles in ngl_vk (P16-SWEEP.md row 11) and are counted, not drawn with one view's values. No hold.
    static thread_local uint32_t words[p16::kTypes][p16::kWords];
    if (type >= p16::kTypes) return nullptr;
    const p16::ListRecord* r = p16::ForFrame(frame);
    if (!r) return nullptr;
    if (p16::t_post_view >= 0) {  // #11: drawing one view's own (ngl_vk_set_post_view)
      const p16::ViewRecord& view = r->views[p16::t_post_view];
      if (!(view.types & (1u << type))) return nullptr;
      std::memcpy(words[type], view.words[type], sizeof words[type]);
      return words[type][0] != 0 ? words[type] : nullptr;
    }
    int first = -1, asked = 0;
    bool missing = false, differ = false;
    for (int v = 0; v < 4; ++v) {
      const p16::ViewRecord& view = r->views[v];
      const bool has = (view.types & (1u << type)) != 0;
      if (!view.ended && !has) continue;  // not a view of this list
      if (!has) {
        missing = true;
        continue;
      }
      ++asked;
      if (first < 0) {
        first = v;
      } else if (std::memcmp(view.words[type], r->views[first].words[type], sizeof view.words[type]) != 0) {
        differ = true;
      }
    }
    if (!asked) return nullptr;
    if (missing || differ) {
      ViewsDifferNote(type);
      return nullptr;
    }
    if (first < 0) return nullptr;
    std::memcpy(words[type], r->views[first].words[type], sizeof words[type]);
    return words[type][0] != 0 ? words[type] : nullptr;
  }
  struct Seen {
    uint64_t frame = ~uint64_t{0};
    uint32_t calls = 0;
    int missed = 3;
    uint32_t words[kPostEffectWords] = {};
  };
  static Seen seen[kPostEffectTypes];
  if (type >= kPostEffectTypes) return nullptr;
  Seen& s = seen[type];
  if (frame != s.frame) {
    s.frame = frame;
    const uint32_t calls = g_post_effects[type].calls.load(std::memory_order_acquire);
    if (calls != s.calls) {
      std::memcpy(s.words, g_post_effects[type].words, sizeof s.words);
      s.missed = 0;
    } else if (s.missed <= 2) {
      ++s.missed;
    }
    s.calls = calls;
  }
  return s.missed <= 2 && s.words[0] != 0 ? s.words : nullptr;
}

// side132: post effect 1, the tint the campaign draws every frame (the forest: 25% toward gray 0.78). Its pixel shader
// (corpus shader_85F6DFC029EC912F; constants c0 "index" the amount, c1 "orange" the color, c2 "exposure", and the literal
// c255 (0.11, 0.30, 0.59), dotted with blue, red, green): out = mix(c, dot(c x exposure, (0.30, 0.59, 0.11)) x color,
// amount). Its parameters: on, amount, exposure, color red, green, blue (the dispatcher, campaign 0x8214B0B0).
void Tint(uint64_t frame) {
  const uint32_t* words = PostEffectThisFrame(1, frame);
  if (!words) return;
  float f[5];  // amount, exposure, red, green, blue
  std::memcpy(f, words + 1, sizeof f);
  for (const float v : f)
    if (!std::isfinite(v)) return;
  const float amount = std::clamp(f[0], 0.0f, 1.0f);
  if (amount <= 0.0f) return;
  const float weights[3] = {0.30f * f[1], 0.59f * f[1], 0.11f * f[1]};
  const float color[3] = {f[2], f[3], f[4]};
  ngl_vk_set_tint(amount, weights, color, TintKeepDepth());
}

// side135: post effect 2, a brightness the campaign ramps as a level starts (the forest: 72 frames, to 0.969). Its
// pixel shader (shader_377AC015A488B262, the one the dispatcher hands from 0x829125D8): out = (c x c0.y) ^ c0.x, alpha
// kept, with c0 = its first two parameters (the power, then the brightness).
// [rexglue-native-render] 2026-11-11 rn48f: and the darkening of the menus' blur (cod3_debug_ngl_side_menu_blur_game), folded in as a factor on the
// result: (c x brightness x dim^(1 / power)) ^ power = (c x brightness) ^ power x dim.
constexpr float kMenuBlurGain = 0.8834f;  // the game's two 15-tap passes, (9.4237 / 10.0265) ^ 2
void Brightness(uint64_t frame, float menu_blur) {
  float power = 1.0f, brightness = 1.0f;
  if (const uint32_t* words = PostEffectThisFrame(2, frame)) {
    float f[2];  // the power, the brightness
    std::memcpy(f, words + 1, sizeof f);
    if (std::isfinite(f[0]) && std::isfinite(f[1])) {
      power = std::clamp(f[0], 0.1f, 10.0f);
      brightness = std::clamp(f[1], 0.0f, 4.0f);
    }
  }
  const float dim = menu_blur > 0.0f && REXCVAR_GET(cod3_debug_ngl_side_menu_blur_game)
                        ? 1.0f - std::clamp(menu_blur, 0.0f, 1.0f) * (1.0f - kMenuBlurGain)
                        : 1.0f;
  if (power == 1.0f && brightness == 1.0f && dim == 1.0f) return;
  ngl_vk_set_brightness(brightness * std::pow(dim, 1.0f / power), power, TintKeepDepth());
  static int shown = 0;
  if (shown < 6 && (frame % 8 == 0 || shown == 0)) {
    ++shown;
    REXLOG_INFO("cod3: ngl side: frame {}: the brightness {:.3f}, to the power {:.3f}", frame, brightness, power);
  }
}

// Post effect 4, a motion blur (shader_1A3598F9A2CE3A59: this frame x (1 - a) + the last frame x a, a = its first
// word; the game keeps the last frame's picture in its own target): ngl_vk blends the last frame it drew.
// [rexglue-native] 2026-11-11 rn47g: that blend was not the game's (ProbePostEffect4 has what the game does, read from
// decomp 0x82149950 and the shader's microcode: out = fac1 x Diffuse_Map + fac2 x Diffuse2_Map, fac1 = 1 - a, fac2 =
// a). The game's "last frame" is a picture this effect alone keeps: each call first writes kept = (1 - a) x the
// picture so far + a x kept, both read word 2 (d, 0.018 to 0.025) in from every edge, and then shows (1 - a) x the
// picture so far + a x kept. The picture so far is the one before post effect 7, so the concussion's gray is not
// taken again each frame: the native blend with the last finished frame (post effect 7 and HUD included) went near
// black in a concussion (The Mace 3300: 14 against the game's 25) where the game's is a grey smear. ngl_vk draws the
// game's two passes now (ngl_vk_set_afterimage); cod3_debug_ngl_side_afterimage off: the old blend.
void MotionBlur(uint64_t frame) {
  // [forced-blur] 2026-12-23 (owner: "look for forced motion blur"): the player's Motion blur setting. It only skipped
  // the emulated pass (post_effects.cpp), so with the native renderer the trail showed with the setting off.
  if (!cod3::post_effects::MotionBlurOn()) return;
  const uint32_t* words = PostEffectThisFrame(4, frame);
  if (!words) return;
  float amount;
  std::memcpy(&amount, words + 1, sizeof amount);
  if (!std::isfinite(amount) || amount <= 0.0f) return;
  // [thread2 clockalign] 2026-12-07 (S4): with the limit put on the game's amount before the rate scaling
  // (post_effects.cpp ScaleQueuedEffect), only keep it under 1 here; else 0.95, as before
  const bool limited_first = REXCVAR_GET(cod3_fix_blur_clamp_order) && REXCVAR_GET(cod3_fix_motion_blur_rate);
  amount = std::min(amount, limited_first ? 0.999f : 0.95f);
  if (REXCVAR_GET(cod3_debug_ngl_side_afterimage)) {
    float inset;
    std::memcpy(&inset, words + 2, sizeof inset);
    if (!std::isfinite(inset)) inset = 0.0f;
    inset = std::clamp(inset, 0.0f, 0.25f);
#if defined(COD3_MP)
    // [forced-blur] 2026-12-23: cod3mp draws both passes of this effect with plain corners in the view's own
    // rectangle (0x82161758 calls 0x8215F000 twice and never the drawn-in quad, 0x8215F0D0): the inset it is given goes
    // unused. So its afterimage doesn't stream outward, and in split screen never reads another view's picture.
    if (REXCVAR_GET(cod3_fix_mp_afterimage_inset)) inset = 0.0f;
#endif
    ngl_vk_set_afterimage_small(REXCVAR_GET(cod3_debug_ngl_side_afterimage_small) ? 1 : 0);  // [rexglue-native] 2026-11-11 rn48b
    ngl_vk_set_afterimage(amount, inset, TintKeepDepth());
    static int shown_after = 0;
    if (shown_after < 6 && (frame % 8 == 0 || shown_after == 0)) {
      ++shown_after;
      REXLOG_INFO("cod3: ngl side: frame {}: rn47g the afterimage keeps {:.3f} of its kept picture, read {:.4f} in",
                  frame, amount, inset);
    }
    return;
  }
  ngl_vk_set_motion_blur(amount, TintKeepDepth());
  static int shown = 0;
  if (shown < 6 && (frame % 8 == 0 || shown == 0)) {
    ++shown;
    REXLOG_INFO("cod3: ngl side: frame {}: the motion blur keeps {:.3f} of the last frame", frame, amount);
  }
}

// [rexglue-native] 2026-11-10 rn41b: post effect 7 (ProbePostEffect7 has its two passes; rn41b's probe of The Mace: it
// starts at an explosion nearby, words 4-6 and 11 rising over five calls to 0.01, 0.27, 1 and 4.36, then fading over
// seconds; words 7-9 0.515 0.54 0.535 throughout): the taps' spread (word 4), the grain (5), how far toward the gray
// (6), the gray's color (7-9) and the scale before it (11), with its time; then the picture moved by words 2 and 3 and
// mixed in by word 1 (0.5). Drawn by ngl_vk after the motion blur (as the game, after post effect 4), over the whole
// 3D: in the game's picture a concussion blurs and doubles the gun too (rn41d), while its crosshair stays sharp (rn41g).
void Film(uint64_t frame) {
  if (!REXCVAR_GET(cod3_debug_ngl_side_film)) return;
  const uint32_t* words = PostEffectThisFrame(7, frame);
  if (!words) return;
  float w[kPostEffectWords];
  std::memcpy(w, words, sizeof w);  // (word 0 is the on switch, not a float)
  for (uint32_t i = 1; i < kPostEffectWords; ++i)
    if (!std::isfinite(w[i])) return;
  float time = 0.0f;
  const uint32_t time_bits = p16::Old() ? g_film_time.load(std::memory_order_relaxed) : FilmTimeThisFrame(frame);
  std::memcpy(&time, &time_bits, sizeof time);
  if (!std::isfinite(time)) time = 0.0f;
  const float first[4] = {std::clamp(w[4], 0.0f, 0.1f), std::clamp(w[5], 0.0f, 1.0f), std::clamp(w[6], 0.0f, 1.0f),
                          time};
  const float gray[3] = {w[7], w[8], w[9]};
  const float move[2] = {std::clamp(w[2], -1.0f, 1.0f), std::clamp(w[3], -1.0f, 1.0f)};
  ngl_vk_set_film(first, gray, std::clamp(w[11], 0.0f, 16.0f), move, std::clamp(w[1], 0.0f, 1.0f), TintKeepDepth());
  static int shown = 0;
  if (shown < 6 && (frame % 8 == 0 || shown == 0)) {
    ++shown;
    REXLOG_INFO("cod3: ngl side: frame {}: rn41b post effect 7 natively: spread {:.4f}, grain {:.3f}, toward the gray "
                "{:.3f} (scale {:.3f}), moved {:.4f} {:.4f} by {:.2f}, time {:.3f}",
                frame, first[0], first[1], first[2], w[11], move[0], move[1], w[1], time);
  }
}

#if !defined(COD3_MP)
// side202: post effect 3 natively. Its pixel shader (shader_8B289D78B550EBBD, named in side201) takes red and green
// from the table on texture stage 1 at (red, green), blue from it at (blue, red), alpha kept. The table is the screen
// copy the dispatcher puts on stage 1 (kScreenCopies, a 64 x 64 8888 texture on Island), decoded here and made an
// ngl_vk texture again whenever its picture changes (at most kLookupTables of them: they are never freed).
constexpr int kLookupTables = 64;

void ColorLookup(uint8_t* base, uint64_t frame) {
  if (!PostEffectThisFrame(3, frame) || (!REXCVAR_GET(cod3_debug_ngl_side_color_lookup) && !Watching())) return;
  static uint64_t last_sum = 0;
  static uint32_t last_id = 0;
  static int made = 0, failed = 0;
  static uint32_t forgets_seen = 0;  // side228: after ngl_vk_forget the table is made again
  if (forgets_seen != g_forgets) {
    forgets_seen = g_forgets;
    last_sum = 0;
    last_id = 0;
    made = 0;
  }
  const uint32_t index = g::ReadU32(base, kScreenCopyIndex);
  const uint32_t texture = index < 16 ? g::ReadU32(base, kScreenCopies + 4 * index) : 0;
  uint32_t fetch[6];
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why = "no texture object";
  if (!Pointer(texture) || !ReadFetch(base, texture, fetch)) {
    if (failed++ < 4) REXLOG_INFO("cod3: ngl side: frame {}: post effect 3's table {:08X} not read: {}", frame, texture, why);
    return;
  }
  // side204: side203's table (fetch E5245086: in the 0xE0000000 view) came out with its rows turned by 16, one page:
  // that view sits 4 KB into physical memory (the SDK's GetPhysicalAddress adds 0x1000 for it), so the game's own
  // writes through it are a page further on than the fetch constant's address.
  const bool e_view = (fetch[1] >> 29) == 7u;
  const int32_t pages = std::clamp(REXCVAR_GET(cod3_debug_ngl_side_lookup_pages), 0, 4);
  if (e_view) fetch[1] += static_cast<uint32_t>(pages) * 0x1000u;
  if (!DecodeFetch(base, fetch, bgra, width, height, why)) {
    if (failed++ < 4) REXLOG_INFO("cod3: ngl side: frame {}: post effect 3's table {:08X} not read: {}", frame, texture, why);
    return;
  }
  if (!width || !height || bgra.size() < 4ull * width * height) return;
  const uint64_t sum = Xxh64(bgra.data(), bgra.size());
  if (sum != last_sum && made < kLookupTables) {
    last_sum = sum;
    last_id = ngl_vk_texture(bgra.data(), width, height);
    ++made;
    // side203: the table as decoded, for reading its channels on the PC. dumpgate: with cod3_debug_ngl_side only
    // (Watching() is true in every native game)
    if (DebugDumps() && made <= 2) {
      NoteDebugDumps();
      const std::filesystem::path path = ScreenshotFolder() / ("ngl-side-lookup-" + std::to_string(made) + ".bgra");
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
      REXLOG_INFO("cod3: ngl side: post effect 3's table saved to {} ({}x{} bgra); fetch {:08X} {:08X} {:08X} {:08X} "
                  "{:08X} {:08X}", cod3::PathToUtf8(path),  // [rexglue-native-platform] 2026-11-16 not path::string()
                  width, height, fetch[0], fetch[1], fetch[2], fetch[3], fetch[4],
                  fetch[5]);
    }
    uint64_t mean[4] = {};
    for (size_t i = 0; i + 3 < bgra.size(); i += 4)
      for (int k = 0; k < 4; ++k) mean[k] += bgra[i + k];
    const uint64_t n = std::max<uint64_t>(1, bgra.size() / 4);
    const auto texel = [&bgra](uint32_t i) {
      uint32_t v = 0;
      std::memcpy(&v, bgra.data() + 4 * static_cast<size_t>(i), sizeof v);
      return v;
    };
    REXLOG_INFO("cod3: ngl side: frame {}: post effect 3's table {:08X} ({}x{}, format {}) is new (#{}): mean blue {} "
                "green {} red {} alpha {}; corners (bgra) {:08X} {:08X} {:08X} {:08X}",
                frame, texture, width, height, fetch[1] & 0x3F, made, mean[0] / n, mean[1] / n, mean[2] / n,
                mean[3] / n, texel(0), texel(width - 1), texel(width * (height - 1)),
                texel(width * height - 1));
    // side204: green down the first column (an identity table goes 0 at the top to 255 at the bottom)
    const auto green = [&](uint32_t row) { return bgra[4 * static_cast<size_t>(std::min(row, height - 1)) * width + 1]; };
    REXLOG_INFO("cod3: ngl side: post effect 3's table #{}: {} page(s) on ({} view); green at x 0, rows 0/15/16/47/48/63: "
                "{} {} {} {} {} {}", made, e_view ? pages : 0, e_view ? "0xE0000000" : "other", green(0), green(15),
                green(16), green(47), green(48), green(63));
  }
  if (last_id && REXCVAR_GET(cod3_debug_ngl_side_color_lookup)) ngl_vk_set_color_lookup(last_id, TintKeepDepth());
}
#endif

// [rexglue-native] 2026-11-10 rn45d: the sky's glow, as the game's own function draws it every frame (campaign
// 0x820D1A10, decomp 820D0000.c; read from its draws in rn45a-c): when its switch (kSkyGlow, an int) and its number of
// blurs (+0x10, an int) are not 0, the picture's sky (depth 0) goes into a 256 x 256 target (gain 1), then each blur k
// = 1..blurs takes four taps k x tap (+8, in that target's pixels) from the pixel times gain (+0xC) / 4, and the last
// is added over the picture times a strength the game hands as a byte: min(int(strength (+4) x 128), 255) / 255,
// doubled by its pixel shader. The three move: a level starts at 1, 0.7 and 0.825 and goes to its own over some
// seconds (Saint-Lo: 0.4, 0.95, 1). By level at frame 1800, from the draws' own numbers (the byte and the taps):
// Saint-Lo byte 51 and tap 0.95, the Forest 48 and 0, St-Bert 60 and about 0.3 (it moves), The Mace 105 and 0.68,
// Chambois 128 and 0.55; four blurs, gain 1.
// The lean: each blur's taps are mixed, by (the amount at kSkyGlowLean)^4 x a fade (+0xC, which the game's own
// function moves), between the plain plus and four places along the line from the pixel toward a point of the screen
// (+0x1C across, +0x20 down, 0..1, each kept within +-10): 0, 1, 4 and 8 taps of the way there. That is the shafts of
// light when the view turns to the sun (Saint-Lo's opening film has it from frame 2012: amount 1, toward 0.46 -0.64).
// [rexglue-native] 2026-11-11 rn48a: cod3mp's twins (found by rexglue-native-mp): globals_sp_to_mp.tsv maps
// 825A0888 -> 825B0A58 and 82909E64 -> 82A86AF4, and cod3mp's glow (0x820E3D18, the twin of 0x820D1A10) reads the
// switch, the count (+0x10), the strength (+4), the tap (+8) and the gain (+0xC) at the same offsets. Before, the
// glow was off in cod3mp: an open sky was dark grey natively (mp_merv, 28 darker than the game where it faced it).
#if defined(COD3_MP)
constexpr uint32_t kSkyGlow = 0x825B0A58;
constexpr uint32_t kSkyGlowLean = 0x82A86AF4;
#else
constexpr uint32_t kSkyGlow = 0x825A0888;
constexpr uint32_t kSkyGlowLean = 0x82909E64;
#endif

void Glow(uint8_t* base, uint64_t frame) {
  if (!kSkyGlow || !REXCVAR_GET(cod3_native_glow)) return;
  const int32_t blurs = static_cast<int32_t>(g::ReadU32(base, kSkyGlow + 0x10));
  if (g::ReadU32(base, kSkyGlow) == 0 || blurs == 0) return;
  const float strength = g::ReadF32(base, kSkyGlow + 4), tap = g::ReadF32(base, kSkyGlow + 8);
  const float gain = g::ReadF32(base, kSkyGlow + 0xC);
  if (!std::isfinite(strength) || !std::isfinite(tap) || !std::isfinite(gain)) return;
  const int byte = std::clamp(static_cast<int>(std::clamp(strength, 0.0f, 4.0f) * 128.0f), 0, 255);
  if (byte == 0) return;
  const float added = 2.0f * static_cast<float>(byte) / 255.0f;
  float amount = g::ReadF32(base, kSkyGlowLean), fade = g::ReadF32(base, kSkyGlowLean + 0xC);
  float toward[2] = {g::ReadF32(base, kSkyGlowLean + 0x1C), g::ReadF32(base, kSkyGlowLean + 0x20)};
  // [rexglue-native thread2 ssview] 2026-12-08 (cod3_native_split_view_state): the split-screen players' own leans,
  // when they differ (filled below; none for a single screen)
  uint32_t glow_views = 0;
  float glow_view_rects[4][4], glow_view_leans[4], glow_view_towards[4][2];
  bool split_frame = false;  // a split-screen frame drawn view by view (then only views with the node have a glow)
  if (!p16::Old()) {
    // [rexglue-native thread2] 2026-12-01 P16 #16: the lean the game's glow node drew with in this list (SkyGlowNode),
    // not the live words (the next list's, and the last view's: the scene setup writes them per view). ngl_vk's glow
    // is one for the picture: views whose leans differ get none (counted) until it takes views too.
    const p16::ListRecord* r = p16::ForFrame(frame);
    int seen = 0;
    bool differ = false;
    for (int v = 0; r && v < 4; ++v) {
      if (!r->views[v].glow) continue;
      if (seen++ == 0) {
        amount = r->views[v].glow_lean[0];
        fade = r->views[v].glow_lean[1];
        toward[0] = r->views[v].glow_lean[2];
        toward[1] = r->views[v].glow_lean[3];
      } else if (std::memcmp(r->views[v].glow_lean, r->views[0].glow_lean, sizeof r->views[v].glow_lean) != 0) {
        differ = true;
      }
    }
    if (!seen || differ) amount = 0.0f;  // no lean: the glow alone
    if (differ) p16::g_glow_views_differ.fetch_add(1, std::memory_order_relaxed);
    // [thread2 ssview] 2026-12-08: in split screen each player's view has its own glow, as the game draws it: cod3mp's
    // scene build (0x824483C0) adds the glow node (0x820E2880) to each view's scene with that view's lean words, and
    // the node's draw (0x820E3D18) shrinks only that view's rectangle of the picture into the whole 256 x 256 target
    // (0x820E3958 with r5 1: the source corners from the scene's +0x380..+0x38C), blurs the whole target (r5 0) with
    // that view's lean, and adds it back over that view's rectangle alone. So no view's glow reads or leans into
    // another's; ngl_vk_set_glow_views draws exactly that, view by view. The lean's point is that view's own words,
    // in the target's 0..1, which is that view's rectangle. A view without the node this frame has no glow.
    if (r && REXCVAR_GET(cod3_native_split_view_state)) {
      for (int v = 0; v < 4 && glow_views < 4; ++v) {
        const p16::ViewRecord& view = r->views[v];
        split_frame = split_frame || view.split;
        if (!view.glow || !view.split) continue;
        const float a = view.glow_lean[0];
        float view_lean = a * a * a * a * view.glow_lean[1];  // as the picture's lean below
        float view_toward[2] = {view.glow_lean[2], view.glow_lean[3]};
        if (!std::isfinite(view_lean) || !std::isfinite(view_toward[0]) || !std::isfinite(view_toward[1]))
          view_lean = 0.0f;
        glow_view_leans[glow_views] = std::clamp(view_lean, 0.0f, 16.0f);
        for (int k = 0; k < 2; ++k)
          glow_view_towards[glow_views][k] =
              std::isfinite(view_toward[k]) ? std::clamp(view_toward[k], -10.0f, 10.0f) : 0.0f;
        std::memcpy(glow_view_rects[glow_views], view.part, sizeof view.part);
        ++glow_views;
      }
    }
  }
  float lean = amount * amount * amount * amount * fade;
  if (!std::isfinite(lean) || !std::isfinite(toward[0]) || !std::isfinite(toward[1])) lean = 0.0f;
  lean = std::clamp(lean, 0.0f, 16.0f);  // (the game's own has no bound; 0..1 in what was read)
  for (float& v : toward) v = std::isfinite(v) ? std::clamp(v, -10.0f, 10.0f) : 0.0f;
#if defined(NGL_VK_GLOW_VIEWS)
  // a split-screen frame whose views have no glow node draws none (the game adds a glow only through a view's node)
  ngl_vk_set_glow(tap, gain, static_cast<uint32_t>(std::max(blurs, 0)), split_frame && !glow_views ? 0.0f : added,
                  lean, toward);
  if (glow_views) ngl_vk_set_glow_views(glow_views, glow_view_rects, glow_view_leans, glow_view_towards);
#else
  ngl_vk_set_glow(tap, gain, static_cast<uint32_t>(std::max(blurs, 0)), added, lean, toward);
  (void)glow_view_rects, (void)glow_view_leans, (void)glow_view_towards, (void)split_frame;
#endif
  // (debug) the numbers every 300 frames, 60 lines at most
  static int lines = 0;
  if (REXCVAR_GET(cod3_debug_ngl_side) && lines < 60 && frame % 300 == 0) {
    ++lines;
    REXLOG_INFO("cod3: ngl side: frame {}: the sky's glow: strength {:.4g} (added times {:.4g}), {} blurs of {:.4g} "
                "pixels of 256, gain {:.4g}; lean {:.4g} (amount {:.4g}, fade {:.4g}) toward {:.4g} {:.4g}",
                frame, strength, added, blurs, tap, gain, lean, amount, fade, toward[0], toward[1]);
  }
}

void DepthOfField(uint8_t* base, uint64_t frame, bool pictures) {
  // [rexglue-native-render] 2026-11-11 rn48f: the menus' blur's amount first: Brightness darkens by it
#if defined(COD3_MP)
  // [rexglue-native] 2026-11-09 rn6: with two or more players sharing the screen the game still calls post effect 10
  // (rn4's 4-player mp_merv: amount 1.00 from about frame 3000), yet its picture shows no blur in any player's part;
  // ngl_vk's blanket would cover the whole picture, so it is left out then
  const p16::ListRecord* list_record = p16::Old() ? nullptr : p16::ForFrame(frame);  // P16 root
  const bool shared_screen = list_record && list_record->sent ? list_record->local_players >= 2
                                                              : g::ReadU32(base, kLocalPlayers) >= 2;
#else
  const bool shared_screen = false;
#endif
#if defined(COD3_MP)
  // [acct2-bro] 2026-11-14 rn91a: and only while the view's player has an in-match page open. After the class page
  // closes the game goes on calling post effect 10 with 1.00 for about 7 s (m109: frames 860-1300, the page -1, the
  // menus' blur states 0 4 4 4), and its picture shows no blur; the native one was blurred all over (the gun sharp).
  // A menu system not there yet keeps the blur as asked.
  const uint32_t menus = g::ReadU32(base, kMenuSystems);
  const bool page_open = list_record && list_record->sent  // P16 root: as the list was built
                             ? list_record->page_open
                             : !Pointer(menus) || g::ReadU32(base, menus + kMenuCurrent) != 0xFFFFFFFFu;
#else
  const bool page_open = true;
#endif
  const float asked = shared_screen || !page_open ? 0.0f : MenuBlurThisFrame(frame);
  // [rexglue-native thread2] 2026-12-01 P16 #11: split screen, each view's own post effects in its part (ngl_vk's
  // post views); one view (or the proof switch): the whole picture as before
  int split_views = 0;
#if defined(NGL_VK_POST_VIEWS)
  const p16::ListRecord* post_record = p16::Old() ? nullptr : p16::ForFrame(frame);
  for (int v = 0; post_record && v < 4; ++v) split_views += post_record->views[v].used && post_record->views[v].split;
  if (split_views >= 2) {
    for (int v = 0; v < 4; ++v) {
      const p16::ViewRecord& view = post_record->views[v];
      if (!view.used || !view.split) continue;
      ngl_vk_set_post_view(v, view.part);
      p16::t_post_view = v;
      Tint(frame);
      Brightness(frame, asked);
      MotionBlur(frame);
      Film(frame);
    }
    ngl_vk_set_post_view(-1, nullptr);
    p16::t_post_view = -1;
  }
#endif
  if (split_views < 2) Tint(frame);  // side132: drawn after the depth of field, as the end of the game's scene does
  if (split_views < 2) Brightness(frame, asked);
  Glow(base, frame);  // rn45d: after the tint's draw (ngl_vk orders it)
  HeatHaze(frame);    // [rexglue-native-fx] 2026-11-11 fx1: (ngl_vk draws it right after the effect layer)
#if !defined(COD3_MP)
  ColorLookup(base, frame);  // side202: in the tint's pass, after the brightness
#endif
  if (split_views < 2) MotionBlur(frame);
  if (split_views < 2) Film(frame);  // rn41b: in the tint's pass, after the motion blur
  // [rexglue-native thread2] 2026-12-01 P16 root: the pass as the game drew it in this list (post_effects.cpp's hook),
  // not the game's live words and aim (the next list's)
  const p16::ListRecord* dof_record = p16::Old() ? nullptr : p16::ForFrame(frame);
  const bool on = p16::Old() ? g::ReadU32(base, kDofOn) != 0 && DepthOfFieldPassDrawn(base) : dof_record && dof_record->dof;
  const float near_distance = dof_record ? dof_record->dof_near : g::ReadF32(base, kDofNear);
  const float far_distance = dof_record ? dof_record->dof_far : g::ReadF32(base, kDofFar);
  // side208: the player's switch, looked up by name at most once every 60 frames instead of every frame
  static bool wanted = true;
  static uint64_t looked = UINT64_MAX;
  if (looked == UINT64_MAX || frame < looked || frame - looked >= 60) {
    looked = frame;
    wanted = !rex::cvar::GetFlagInfo("cod3_depth_of_field") ||
             rex::cvar::GetFlagByName("cod3_depth_of_field") != "false";
  }
  const bool dof = on && wanted && g_world_depth.ok && std::isfinite(near_distance) && std::isfinite(far_distance) &&
                   far_distance > 0.0f;
  const uint32_t menu_state = g::ReadU32(base, kMenuBlurState);
  const float blanket = std::max(asked, 0.01f * static_cast<float>(REXCVAR_GET(cod3_debug_ngl_side_blur)));
  float near_depth = 2.0f, far_depth = 2.0f;  // above 1: no depth of field (the blanket alone)
  // [acct2-bro] 2026-11-13 rn64a: the game's own mix (cod3_debug_ngl_side_dof_bands): the blur's growth per unit of
  // depth outside the two depths (0: side125's ramp between them), and the depth under which front_amount is taken
  float band_scale = 0.0f, front_depth = 0.0f, front_amount = 0.0f;
  // [rexglue-native thread2] 2026-11-24 rz: cod3_native_reversed_depth. ngl_vk's tests turn over with it (near_depth
  // > far_depth, the front band and the keep above their depths): no depth of field is both depths below 0, no
  // front band a front depth above 1, and every depth is the world's as SceneCamera draws it, WorldShare() x the game's
  // (forward below)
  const bool reversed_depth = ReversedDepth();
  if (reversed_depth) {
    near_depth = far_depth = -1.0f;
    front_depth = 2.0f;
  }
  if (dof) {
    auto forward = [reversed_depth](float d) {
      if (reversed_depth) return WorldShare() * (g_world_depth.reversed ? d : 1.0f - d);
      return g_world_depth.reversed ? 1.0f - d : d;
    };
    near_depth = std::clamp(forward(DepthAt(g_world_depth, std::max(near_distance, 0.001f))), 0.0f, 1.0f);
    far_depth = std::clamp(forward(DepthAt(g_world_depth, std::max(far_distance, near_distance + 1.0f))), 0.0f,
                           1.0f);
    // [acct2-bro] 2026-11-28 proven1128 (5): where the world's banded viewport put those depths (as the pass reads)
    near_depth = worldband::Map(near_depth);
    far_depth = worldband::Map(far_depth);
#if defined(NGL_VK_DOF_BANDS)
    if (REXCVAR_GET(cod3_debug_ngl_side_dof_bands)) {
      // [acct2-bro] 2026-11-28 tents1128 rz: per unit of the game's depth (reversed: ngl_vk's is WorldShare() x it)
      // [acct2-bro] 2026-11-28 rz-on-popv: and standard Z in proven1128 (5)'s band (K > 0): its depths'
      // differences are (1 - K) of the game's, as the soft fades divide by; K is 0 reversed and with the band off
      band_scale = kDofBandScale / (reversed_depth ? WorldShare() : 1.0f - worldband::K());
      front_amount = kDofFrontAmount;
      const std::string tried = REXCVAR_GET(cod3_debug_ngl_side_dof_try);  // (a check)
      float tried_scale = 0.0f, tried_front = 0.0f;
      if (!tried.empty() && std::sscanf(tried.c_str(), "%f,%f", &tried_scale, &tried_front) == 2 &&
          std::isfinite(tried_scale) && std::isfinite(tried_front) && tried_scale > 0.0f) {
        // [acct2-bro] 2026-11-28 tents1128 rz: as kDofBandScale above
        band_scale = tried_scale / (reversed_depth ? WorldShare() : 1.0f - worldband::K());  // (as above)
        front_amount = std::clamp(tried_front, 0.0f, 1.0f);
      }
      front_depth = worldband::Map(std::clamp(forward(DepthAt(g_world_depth, kDofFrontDistance)), 0.0f, 1.0f));
    }
#endif
  }
  // rn48f: with no scene in front drawn this frame (no gun: the death screen, the pause menu), every pixel is blurred
  const bool front_drawn = g_front_drawn_frame.load(std::memory_order_relaxed) == frame;
  // [rexglue-native thread2] 2026-11-24 rz: reversed, kept above FrontStart() (the gun's band), nothing kept: 2
  const float keep_depth = front_drawn || !REXCVAR_GET(cod3_debug_ngl_side_menu_blur_game)
                               ? (reversed_depth ? FrontStart() : kFrontDepth)
                               : (reversed_depth ? 2.0f : -1.0f);
  // [rexglue-native thread2] 2026-11-24 N1: in split screen each view's own menus' blur, exactly the views the game called
  // effect 10 for in the list this frame draws (the decomp: each call blurs its view in that frame, so no page check
  // here; rn91a's page check stays for one player, below)
  int view_blurs = 0;
  float view_rects[4][4], view_amounts[4], view_dims[4];
#if defined(COD3_MP) && defined(NGL_VK_BLANKET_RECTS)
  int view_players[4];
  if (shared_screen) {
    ViewBlur views[4];
    const int n = MenuBlurViewsThisFrame(frame, views);
    for (int i = 0; i < n; ++i) {
      std::memcpy(view_rects[view_blurs], views[i].rect, sizeof views[i].rect);
      view_amounts[view_blurs] = views[i].amount;
      view_players[view_blurs] = views[i].player;
      view_dims[view_blurs] = REXCVAR_GET(cod3_debug_ngl_side_menu_blur_game)
                                  ? 1.0f - views[i].amount * (1.0f - kMenuBlurGain)
                                  : 1.0f;
      ++view_blurs;
    }
  }
#endif
  static cod3::MenuBlurWatch watch;
  cod3::MenuBlurWatch::Players blurred{};
  blurred[0] = asked > 0.0f;
#if defined(COD3_MP) && defined(NGL_VK_BLANKET_RECTS)
  for (int i = 0; i < view_blurs; ++i) blurred[view_players[i]] = true;
#endif
  watch.Frame(frame, blurred);
#if defined(NGL_VK_DOF_BANDS)
  if (band_scale > 0.0f) {  // rn64a
    ngl_vk_set_depth_of_field_bands(near_depth, far_depth, keep_depth, blanket, band_scale, front_depth,
                                    front_amount);
  } else if (dof || blanket > 0.0f || view_blurs > 0) {
    ngl_vk_set_depth_of_field(near_depth, far_depth, keep_depth, blanket);
  }
#else
  if (dof || blanket > 0.0f || view_blurs > 0) ngl_vk_set_depth_of_field(near_depth, far_depth, keep_depth, blanket);
#endif
#if defined(NGL_VK_BLANKET_RECTS)
  if (view_blurs > 0) ngl_vk_set_blanket_rects(static_cast<uint32_t>(view_blurs), view_rects, view_amounts, view_dims);
#endif
#if defined(COD3_MP)
  if (shared_screen && REXCVAR_GET(cod3_debug_ngl_side)) {  // [rexglue-native thread2] N1 (debug): each frame near calls
    static uint64_t last_blurred = 0;
    if (view_blurs > 0 || (last_blurred && frame <= last_blurred + 3)) {
      if (view_blurs > 0) last_blurred = frame;
      if (g_menu_blur_lines.fetch_add(1, std::memory_order_relaxed) < kMenuBlurLines) {
        std::string list;
        for (int i = 0; i < view_blurs; ++i)
          list += fmt::format(" {:.2f},{:.2f}", view_rects[i][0], view_rects[i][1]);
        REXLOG_INFO("cod3: ngl side: N1 native frame {}{}: {} view(s) blurred{}", frame, pictures ? " (picture)" : "",
                    view_blurs, list);
      }
    }
  }
#endif
  if (view_blurs > 0 && Watching()) {  // [rexglue-native thread2] N1: a line now and then
    static uint64_t said_views = 0;
    if (frame >= said_views + 120 || frame < said_views) {
      said_views = frame;
      REXLOG_INFO("cod3: ngl side: frame {}: the menus' blur by view: {} view(s), the first {:.3f} {:.3f} {:.3f} {:.3f} "
                  "at {:.2f} (darkened to {:.4f})",
                  frame, view_blurs, view_rects[0][0], view_rects[0][1], view_rects[0][2], view_rects[0][3],
                  view_amounts[0], view_dims[0]);
    }
  }
  if (asked > 0.0f && Watching()) {  // rn48f: a line now and then while the menus' blur is up
    static uint64_t said_blur = 0;
    if (frame >= said_blur + 120 || frame < said_blur) {
      said_blur = frame;
      REXLOG_INFO("cod3: ngl side: frame {}: rn48f the menus' blur {:.2f}: darkened to {:.4f}, keep depth {:.2f} ({})",
                  frame, asked, REXCVAR_GET(cod3_debug_ngl_side_menu_blur_game) ? 1.0f - asked * (1.0f - kMenuBlurGain)
                                                                              : 1.0f,
                  keep_depth, front_drawn ? "a scene in front drawn" : "none in front");
    }
  }
  static int said = -1;  // the last state logged: a line when it changes, and at each dump
  const int state = (dof ? 1 : 0) | (blanket > 0.0f ? 2 : 0);
  if (pictures || said != state) {
    said = state;
    REXLOG_INFO("cod3: ngl side: frame {}: depth of field {} (the game's {}, near {:.1f} far {:.1f}{}{}); the menus' "
                "blur {:.2f} (the game's {:.2f}; its state {}, {:.2f})", frame, dof ? "drawn" : "not drawn",
                on ? "on" : "off", near_distance, far_distance, wanted ? "" : ", cod3_depth_of_field off",
                g_world_depth.ok ? "" : ", no world camera", blanket, asked, menu_state,
                g::ReadF32(base, kMenuBlurAmount));
    if (dof && pictures)
      REXLOG_INFO("cod3: ngl side: frame {}: depth of field depths {:.5f} to {:.5f}, kept {} {:.3f}", frame,
                  near_depth, far_depth, reversed_depth ? "above" : "under",
                  reversed_depth ? FrontStart() : kFrontDepth);
    if (dof) {  // [acct2-bro] 2026-11-13 rn64a: the mix, and (the campaign) the c0 the game's pass builds
      REXLOG_INFO("cod3: ngl side: frame {}: rn64a depth of field {}: depths {:.6f} to {:.6f}, growth {:.4g} per unit "
                  "of depth, {:.2f} under depth {:.6f} (10 units)", frame, band_scale > 0.0f ? "bands" : "ramp",
                  near_depth, far_depth, band_scale, front_amount, front_depth);
#if !defined(COD3_MP)
      const float plane_near = g::ReadF32(base, kDofNearPlane), plane_far = g::ReadF32(base, kDofFarPlane);
      const float k = plane_far / (plane_far - plane_near);
      REXLOG_INFO("cod3: ngl side: frame {}: rn64a the game's c0 would be {:.6g} {:.6f} {:.6f} {:.6f} (its planes "
                  "{:.6g} and {:.6g})", frame, plane_near, (10.0f - plane_near) * k * 0.1f,
                  (near_distance - plane_near) / near_distance * k, (far_distance - plane_near) / far_distance * k,
                  plane_near, plane_far);
#endif
    }
#if defined(COD3_MP)
    // side127: the other post effects' switches the end of cod3mp's scene reads (0x824311E0), for what the
    // side-selection blur is: depth of field on, local players, tint, color grading (3), motion blur, film
    if (pictures)
      REXLOG_INFO("cod3: ngl side: frame {}: effects: depth of field {} (players {}), tint {:.2f}, grading {:.2f}, "
                  "motion blur {:.2f}, film {}; menus' blur states {} {} {} {}", frame, g::ReadU32(base, kDofOn),
                  g::ReadU32(base, kLocalPlayers), g::ReadF32(base, 0x82BCC918), g::ReadF32(base, 0x82BCC8E0),
                  g::ReadF32(base, 0x82BCC928), g::ReadU32(base, 0x82BCC8E8), g::ReadU32(base, kMenuBlurState),
                  g::ReadU32(base, kMenuBlurState + 4), g::ReadU32(base, kMenuBlurState + 8),
                  g::ReadU32(base, kMenuBlurState + 12));
#endif
  }
  if (pictures) {
    LogPostEffects(base, frame);
    static uint32_t logged = 0;
    const uint32_t draws = g_color_uv_draws.load(std::memory_order_relaxed);
    REXLOG_INFO("cod3: ngl side: frame {}: {} apsColorUVANode draws by the game since the last picture{}", frame,
                draws - logged, REXCVAR_GET(cod3_debug_skip_color_uv_nodes) ? " (left out of its picture)" : "");
    logged = draws;
    // rn13
    REXLOG_INFO("cod3: ngl side: frame {}: the game's draws by call site since the last picture:{}", frame,
                TakeDrawSites());
  }
}
#endif

// side212: where the live frames' time goes, in ms summed since the last live line. Only the thread drawing the live
// frames touches it (the game's main thread, or the worker with cod3_native_worker).
struct FrameParts {
  double scene = 0.0, sky = 0.0, solids = 0.0, effects = 0.0, shadow_and_grass = 0.0, quads = 0.0, drawing = 0.0,
         hand_over = 0.0;
  double job_wait = 0.0;     // [thread2] 2026-12-15 solids at the send: the worker's wait for the game's render job
  uint64_t at_send = 0;      // and the frames started at the send
  // side229 [acct2-bro] 2026-11-08: what the frames held, summed between lines (the scene's solids, the solid draws
  // made from them, every draw with the sky and the effects)
  uint64_t scene_solids = 0, solid_draws = 0, all_draws = 0;
};
FrameParts g_parts;

#if defined(COD3_NGL_VK) && defined(COD3_MP)
// [rexglue-native-split] 2026-11-11 (owner 12:42: "menu is [broken]": cod3mp with 4 players on one screen, each player's
// Side Selection darker the earlier its player, the top left almost black; with cod3_native_vulkan only). The game
// draws a split view's 2D in whole-screen 640x480 coordinates and its viewport keeps that 2D inside the view:
// nglSetViewport (cod3mp 0x82144F30, called by 0x8244EA10 with the view's rectangle) keeps the part at a list's
// +0x370..+0x37C as whole pixels of its target (x0, y0, x1, y1, the top left first; 640x480 for the screen), and the
// lists made after it copy it (claude-9b-think's FINDINGS-SPLITSCREEN-VIEW.md, "Viewport"). ngl_vk draws every quad
// over the whole picture, so a quad the game's viewport cuts away natively landed in another player's part. With 2 to 4
// players sharing the screen each quad is now cut to its list's viewport here, as the game's draw is (its texture
// corners and colors with it), and one wholly outside it is left out. One player's screen, the front end and the
// campaign are not touched (no list there has a viewport smaller than the screen read); nothing is added to the GPU.
constexpr uint32_t kSceneViewport = 0x370;  // [rexglue-native-split] s32 x0, y0, x1, y1, the target's pixels

// [rexglue-native-split] a list's viewport as a part of the 640x480 screen (left, top, right, bottom); false when it is
// the whole screen or not a part of it
bool ViewportPart(uint8_t* base, uint32_t scene, float part[4]) {
  if (!Pointer(scene) || !Readable(scene + kSceneViewport + 12)) return false;
  int32_t v[4];
  for (uint32_t i = 0; i < 4; ++i) v[i] = static_cast<int32_t>(g::ReadU32(base, scene + kSceneViewport + 4 * i));
  if (v[0] < 0 || v[1] < 0 || v[2] > 640 || v[3] > 480 || v[2] <= v[0] || v[3] <= v[1]) return false;
  if (v[0] == 0 && v[1] == 0 && v[2] == 640 && v[3] == 480) return false;
  for (int i = 0; i < 4; ++i) part[i] = static_cast<float>(v[i]);
  return true;
}

// [rexglue-native-split] q cut to part; false when nothing of it is inside. A turned quad partly inside stays whole.
// [online-tests] 2026-12-22: in either order of its corners (UprightPicture). The panels' order was taken for a turned
// quad's, so no menu or scoreboard panel was cut and the scoreboard's bar ran on into the next player's view.
bool CutToPart(Quad& q, const float part[4]) {
  const float lo_x = std::min({q.x[0], q.x[1], q.x[2], q.x[3]}), hi_x = std::max({q.x[0], q.x[1], q.x[2], q.x[3]});
  const float lo_y = std::min({q.y[0], q.y[1], q.y[2], q.y[3]}), hi_y = std::max({q.y[0], q.y[1], q.y[2], q.y[3]});
  if (!(hi_x > part[0] && lo_x < part[2] && hi_y > part[1] && lo_y < part[3])) return false;
  if (lo_x >= part[0] && hi_x <= part[2] && lo_y >= part[1] && hi_y <= part[3]) return true;
  const std::optional<cod3::split_screen::UprightPicture> upright = cod3::split_screen::UprightPicture::From(q.x, q.y);
  if (!upright) return true;
  const Quad in = q;
  for (int i = 0; i < 4; ++i) {
    const float x = std::clamp(in.x[i], part[0], part[2]), y = std::clamp(in.y[i], part[1], part[3]);
    const std::array<float, 4> k = upright->SharesAt(x, y);
    q.x[i] = x;
    q.y[i] = y;
    q.u[i] = k[0] * in.u[0] + k[1] * in.u[1] + k[2] * in.u[2] + k[3] * in.u[3];
    q.v[i] = k[0] * in.v[0] + k[1] * in.v[1] + k[2] * in.v[2] + k[3] * in.v[3];
    uint32_t color = 0;
    for (int shift = 0; shift < 32; shift += 8) {
      float sum = 0.0f;
      for (int c = 0; c < 4; ++c) sum += k[c] * static_cast<float>((in.color[c] >> shift) & 0xFFu);
      color |= static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(sum)), 0, 255)) << shift;
    }
    q.color[i] = color;
  }
  return true;
}

// [rexglue-native-split] every quad of a list whose viewport is a part of the screen, cut to it (Dump, split screen).
// With cod3_debug_ngl_side, the first three pictures' lists with quads are logged: order, viewport, quads cut and left
// out.
void CutToViewports(uint8_t* base, std::vector<Quad>& quads, const Census& census, uint64_t frame, bool pictures) {
  struct Seen {
    uint32_t scene;
    bool part;
    int quads, cut, out;
  };
  std::vector<Seen> seen;
  float part[4] = {};
  size_t kept = 0;
  int cut = 0, out = 0;
  for (size_t i = 0; i < quads.size(); ++i) {
    Quad q = quads[i];
    if (seen.empty() || seen.back().scene != q.scene)
      seen.push_back({q.scene, ViewportPart(base, q.scene, part), 0, 0, 0});
    Seen& s = seen.back();
    ++s.quads;
    if (s.part) {
      const float x0 = q.x[0], y0 = q.y[0], x3 = q.x[3], y3 = q.y[3];
      if (!CutToPart(q, part)) {
        ++s.out;
        ++out;
        continue;
      }
      if (q.x[0] != x0 || q.y[0] != y0 || q.x[3] != x3 || q.y[3] != y3) {
        ++s.cut;
        ++cut;
      }
    }
    quads[kept++] = q;
  }
  quads.resize(kept);
  static std::atomic<bool> said{false};
  if ((cut || out) && !said.exchange(true))
    REXLOG_INFO("cod3: ngl side: split screen: each view's 2D kept inside its viewport, as the game's (frame {}: {} "
                "quads cut, {} outside left out)", frame, cut, out);
  static std::atomic<int> listed{0};
  if (!pictures || !REXCVAR_GET(cod3_debug_ngl_side) || listed.fetch_add(1, std::memory_order_relaxed) >= 3) return;
  for (const Seen& s : seen) {
    const auto order = census.scene_order.find(s.scene);
    int32_t v[4] = {};
    if (Pointer(s.scene) && Readable(s.scene + kSceneViewport + 12))
      for (uint32_t i = 0; i < 4; ++i) v[i] = static_cast<int32_t>(g::ReadU32(base, s.scene + kSceneViewport + 4 * i));
    REXLOG_INFO("cod3: ngl side: frame {}: split screen: list {:08X} (order {}): viewport {},{} to {},{}{}: {} quads, "
                "{} cut, {} left out", frame, s.scene, order != census.scene_order.end() ? order->second : -1, v[0],
                v[1], v[2], v[3], s.part ? "" : " (the whole screen)", s.quads, s.cut, s.out);
  }
}

// [clock-effects-audit] 2026-12-22 (cod3_native_split_screen_echo): a concussion's echo with two to four players on
// one screen. The echo is the quad that draws the game's last screen picture back over a view; this class says which
// quads those are, whether they take the native last frame at this player count, and carries them to the screen's
// edges before their view's cut. It keeps nothing between frames.
class SplitScreenEcho {
 public:
  // True for a quad whose picture is one of the game's two screen textures (the one named holds the last frame).
  static bool IsEcho(const Quad& q) { return q.texture == kMpScreenTextureA || q.texture == kMpScreenTextureB; }

  // True when an echo takes the native last frame with this many local players: one player since rn47y, two to four
  // with cod3_native_split_screen_echo.
  static bool TakesLastFrame(uint32_t local_players) {
    return REXCVAR_GET(cod3_debug_ngl_side_screen_echo) && REXCVAR_GET(cod3_native_echo_edges) &&
           (local_players < 2 || REXCVAR_GET(cod3_native_split_screen_echo));
  }

  // Before CutToViewports: every echo carried to the screen's edges (EchoToEdges, which only knows a whole-screen
  // quad), so a view that touches the screen's top or left edge has no bare strip there. The first eight are logged
  // with cod3_debug_ngl_side: where the game put the quad and which part of its picture it asked for.
  static void ToScreenEdgesBeforeTheCut(std::vector<Quad>& quads, uint32_t local_players, uint64_t frame) {
    if (!TakesLastFrame(local_players)) return;
    for (Quad& q : quads) {
      if (!IsEcho(q)) continue;
      const Quad asked = q;
      const bool moved = EchoToEdges(q);
      static std::atomic<int> said{0};
      if (Watching() && said.fetch_add(1, std::memory_order_relaxed) < 8) {
        REXLOG_INFO("cod3: ngl side: split screen echo: frame {}, {} players, list {:08X}: the game's quad ({:.1f}, "
                    "{:.1f}) to ({:.1f}, {:.1f}), picture ({:.4f}, {:.4f}) to ({:.4f}, {:.4f}), color {:08X}; {} "
                    "before its view's cut", frame, local_players, asked.scene, asked.x[0], asked.y[0], asked.x[3],
                    asked.y[3], asked.u[0], asked.v[0], asked.u[3], asked.v[3], asked.color[0],
                    moved ? "carried to the screen's edges" : "left as it is");
      }
    }
  }
};

// [clock-effects-audit] 2026-12-22: cod3mp's rain. The campaign's rain (The Mace's storm) is drawn natively by
// RainDraws; the multiplayer program has the same rain code (its switch 0x82A86A00, read by 0x82433898 each frame,
// drawn by 0x820E2928 through the plain draw 0x820D7990) but no native path for it, and it needs none: nothing in
// cod3mp ever turns that switch on. Should a changed level do it, this says so: three lines at most a run, and one
// guest read a frame. It draws nothing and keeps nothing else.
class MultiplayerRainWatch {
 public:
  static void Note(uint8_t* base, uint64_t frame) {
    static constexpr uint32_t kRainSwitch = 0x82A86A00;
    if (g::ReadU32(base, kRainSwitch) == 0) return;
    static std::atomic<int> said{0};
    if (said.load(std::memory_order_relaxed) >= 3) return;
    said.fetch_add(1, std::memory_order_relaxed);
    REXLOG_WARN("cod3: ngl side: rain: this multiplayer map asks for rain (frame {}, switch {:08X}); the native side "
                "has no multiplayer rain yet, so none is drawn", frame, g::ReadU32(base, kRainSwitch));
  }
};
#endif

#if defined(COD3_NGL_VK)
// [forced-blur] 2026-12-23: the other screen trail, a concussion's echo (hit, fall, explosion). The game draws its last
// screen picture back over the view each frame, so every frame carries the ones before it. It follows the player's
// Motion blur setting: off, the quad is not drawn at all (without the last picture it would only dim the screen).
class ScreenEchoOption {
 public:
  static bool LeavesOut(const Quad& q) { return DrawsTheLastScreen(q) && !cod3::post_effects::MotionBlurOn(); }

 private:
  static bool DrawsTheLastScreen(const Quad& q) {
#if !defined(COD3_MP)
    return q.texture == kScreenTextureA || q.texture == kScreenTextureB;
#else
    return SplitScreenEcho::IsEcho(q);
#endif
  }
};

// [forced-blur] 2026-12-23 (cod3_fix_screen_echo_rate): the screen echo for the time one frame lasts. The game draws its
// last screen picture back once a frame, so how much of it stays and how far it moves are per frame: the ghosts lasted
// three times as long at 20 fps as at 60, and were gone sooner above. The game's quad is the 60 fps one, as the motion
// blur's numbers are (post_effects.cpp). For a frame worth r sixtieths of a second the last picture keeps k^r of itself
// (k: the quad's alpha times its color, the game's share at 60), a picture that stands still settles at the brightness
// it has in the game, and each corner takes its picture r times as far from the place it covers. The game's echo color
// is a gray; another color would fade by its own channels and settle at their mean.
class ScreenEchoRate {
 public:
  static Quad ForThisFrame(Quad q) {
    if (!REXCVAR_GET(cod3_fix_screen_echo_rate)) return q;
    const double sixtieths = Sixtieths();
    for (int corner = 0; corner < 4; ++corner) {
      q.color[corner] = ColorFor(q.color[corner], sixtieths);
      q.u[corner] = Stretched(q.u[corner], q.x[corner] / kScreenWidth, sixtieths);
      q.v[corner] = Stretched(q.v[corner], q.y[corner] / kQuadScreenHeight, sixtieths);
    }
    return q;
  }

 private:
  static constexpr float kQuadScreenHeight = 480.0f;  // the game's 2D quads lie on a 640 x 480 screen

  // This frame's time in sixtieths of a second, from the game's clock; 0.1 s at most, as the motion blur's.
  static double Sixtieths() {
    const double seconds = double(cod3::GameTime().Frame().real_ns) / 1e9;
    return seconds > 0.0 ? 60.0 * std::min(seconds, 0.1) : 1.0;
  }

  // The corner's place in the last picture, `sixtieths` times as far from its own place on the screen.
  static float Stretched(float picture, float place, double sixtieths) {
    return static_cast<float>(place + sixtieths * (picture - place));
  }

  static double ColorShare(uint32_t color, int shift) { return ((color >> shift) & 0xFFu) / 255.0; }
  static uint32_t Byte(double value) { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0)); }

  // The quad's color (alpha in the top byte): new = alpha x color x last + (1 - alpha) x this frame's own.
  static uint32_t ColorFor(uint32_t color, double sixtieths) {
    const double alpha = ColorShare(color, 24);
    const double kept = alpha * (ColorShare(color, 0) + ColorShare(color, 8) + ColorShare(color, 16)) / 3.0;
    if (!(alpha > 0.0 && kept > 0.0 && kept < 1.0)) return color;
    const double settles = (1.0 - alpha) / (1.0 - kept);  // a still picture's brightness, against its own
    const double new_alpha = 1.0 - settles * (1.0 - std::pow(kept, sixtieths));
    uint32_t result = Byte(new_alpha) << 24;
    for (const int shift : {0, 8, 16}) {
      result |= Byte(std::pow(alpha * ColorShare(color, shift), sixtieths) / new_alpha) << shift;
    }
    return result;
  }
};
#endif

}  // namespace
}  // namespace cod3::ngl_side
