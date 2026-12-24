// cod3 - [thread2 hudarea] 2026-12-01 DRAFT. The HUD area: where each player's HUD sits in that player's own view,
// chosen by the player (owner 07:57: "the player should be able to choose"; "the safe area can't have hard-coded
// coordinates though."; "same goes for hud elements.").
//
// Paper: <work>/thread2/helpers/hudarea/README.md; the design it follows is
// helpers/widescreen/WIDESCREEN.md sections 9 and 12.
//
// The choice, per player (cod3_hud_area for player 1 and for 2D that belongs to no player's view;
// cod3_hud_area_p2 .. _p4 for split-screen players 2 to 4, empty = player 1's):
//  * "16:9"  the game's own look: on a picture wider than the game's layout the HUD in the largest rectangle of the
//            layout's shape in the middle of the view (the squeeze the port always made); on a narrower one (16:10,
//            4:3) the same box at the view's full width, letterboxed (y scaled by the shapes' ratio about the middle).
//            [rexglue-native thread2] 2026-12-07: the game keeps cg_widescreen 1 at every shape; only with
//            cod3_console_4x3_layout does it lay out for 4:3 itself below the middle of 4:3 and 16:9 (cg_widescreen 0,
//            SyncGameWidescreen in ultrawide.cpp), which also narrows its own cull (WSAUDIT.md section 2).
// Never stretched or squashed, at any shape (coordinator round 3): every item's horizontal scale is its vertical
// scale times the layout's shape over the picture's (Area::size_x / size_y), menus and the movie included
// (MenuFit).
//  * "full"  full width: each HUD item stays at its own edge or corner of the view, as far in from it (as a share
//            of the view) as the game puts it at 16:9; items keep their 16:9 size and shape.
//  * "NN%"   a safe area of NN percent (50-95) of the view, each item at its own edge or corner of it.
//
// Nothing here holds a coordinate. Every rectangle comes from the view being drawn (the game's own layout of the
// split screen, applied to its virtual screen, whose size is read from the game when it can be) and the picture's
// shape; the HUD's margins are the game's own shares (its placement leafs' constants, cited once below) or the
// player's percent. Every item keeps its own size and shape (never stretched): the horizontal and vertical scale
// differ only by the picture's shape against the game's 16:9.
//
// Threads: the map functions run on the game's main thread while it records 2D; the settings functions on any
// thread (F2 and the in-game menus write the settings, RefreshChoices reads them once a frame).

#pragma once

#include <cstdint>
#include <string>

namespace cod3::hud_area {

inline constexpr int kPlayers = 4;
inline constexpr int kMinPercent = 50;  // a safe area of half the view
inline constexpr int kMaxPercent = 95;  // UNVERIFIED limit: art past the layout's edge (the compass, 27 units in mv22)

enum class Mode : uint8_t {
  kSixteenByNine,  // "16:9": the game's own, in the view's middle
  kFullWidth,      // "full": at the view's own edges, the game's 16:9 margins
  kCustom,         // "NN%": at the edges of a safe area of NN percent
};

struct Choice {
  Mode mode = Mode::kSixteenByNine;
  int percent = 0;  // kCustom only: kMinPercent .. kMaxPercent
  bool operator==(const Choice& o) const { return mode == o.mode && (mode != Mode::kCustom || percent == o.percent); }
  bool operator!=(const Choice& o) const { return !(*this == o); }
};

// "16:9", "full", "NN" or "NN%" (any case, spaces ignored). False for anything else.
bool ParseChoice(const std::string& text, Choice* out);
// The setting's text for a choice ("16:9", "full", "80%").
std::string ChoiceSetting(const Choice& c);
// How F2 and the menus name a choice ("16:9 centered", "Full width", "Safe area 80%").
std::string ChoiceName(const Choice& c);

// The choice in use for player 0-3 (players 2-4 without their own: player 1's). Any thread.
Choice PlayerChoice(int player);
// Whether player 1-3 (2-4 shown) has a choice of their own. Any thread.
bool PlayerHasOwn(int player);
// Sets player 0-3's choice; for players 1-3, own == false hands it back to player 1's. Any thread.
bool SetPlayerChoice(int player, const Choice& c, bool own = true);
// The setting's name for player 0-3 ("cod3_hud_area", "cod3_hud_area_p2" ..), for F2's reset list and the menus.
const char* SettingName(int player);

// The game's main thread, once a frame (RE_BeginFrame): the settings as the 2D hooks will use them this frame.
void RefreshChoices();

// --- the game's own shape: cg_widescreen ----------------------------------------------------------------------------
// The console's display setting decided the game's layout: cg_widescreen 1 on a widescreen TV (16:9 view, 16:9 HUD
// layout), 0 on a 4:3 one (Sys_Main 0x82400098 / cod3mp 0x82417F78 from the video mode; the HUD's widgets and menus
// lay themselves out again when it changes: IGOFrontEnd vfunc_4 0x824D9758, FrontEndMenuSystem vfunc_11
// 0x824EF788). The port gives the game the console's setting for the picture's shape.
// The value the game should have for this picture shape: 1 (the game's own 16:9 layout and fov_x, the picture
// fitted by the 2D map only) unless cod3_console_4x3_layout is on; then the layout that leaves fewer empty pixels
// unstretched, 4:3 below P^2 = 64/27 (1.54:1: 4:3, 3:2), 16:9 from there (16:10 and wider). On always with cod3_debug_hud_area_old (the port's
// way before: the SDK reports a widescreen display at every shape, ultrawide.h ShapeRatio).
bool WantGameWidescreen(float picture_aspect);
// What the game has now (ultrawide.cpp reads its integer once a frame).
void NoteGameWidescreen(bool on);
bool GameWidescreen();
// The shape the game lays a whole-screen view out for: 16:9 with cg_widescreen, 4:3 without.
float GameWholeShape();
// Menus, the movie and loading screens (rigid panels, not item by item): the largest rectangle of the game's layout
// shape in the middle of the screen. sx, sy: their scale about the screen's middle (1, 1 = drawn as the game draws
// them). Wider than the layout: sx = layout / picture (bars at the sides); narrower (16:10 with the 16:9 layout):
// sy = picture / layout (bars above and below: a rigid 16:9 panel can't fill 16:10 unsquashed). The old path
// (cod3_debug_hud_area_old): the 16:9 squeeze on a wider picture only; cod3_ultrawide_hud off: 1, 1 (stretched, for
// comparison). Any thread. The pointer's inverse uses the same (pc_menu.cpp ToMenuSpace, cod3_menukit.cpp).
void MenuFit(float picture_aspect, float* sx, float* sy);

// --- geometry -----------------------------------------------------------------------------------------------------

struct Rect {
  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
  float w() const { return x1 - x0; }
  float h() const { return y1 - y0; }
  float cx() const { return 0.5f * (x0 + x1); }
  float cy() const { return 0.5f * (y0 + y1); }
  bool valid() const { return w() > 0.0f && h() > 0.0f; }
};

// The game's virtual screen (its 2D space on the back buffer), width and height. Read from the game's own whole-screen
// view (NoteWholeView) once one has been drawn; until then the size the game's cgame is built for (glconfig
// vidWidth / vidHeight, addresses.h "Picture shape").
struct Size {
  float w = 0.0f, h = 0.0f;
};
Size VirtualScreen();
// A view the game draws over its whole screen (the campaign's, cod3mp's layout 0): its refdef width and height.
void NoteWholeView(float w, float h);

// The game's one-player HUD layout: the share of the virtual screen its layout box spans (x 0.84375, y 0.8333),
// from its own split-screen placement leafs (cod3mp 0x8244A7C8 x 0.421875 = half of it; 0x8244A710 y 0.41666666 =
// half of it; mp/decomp/82440000.c:6363-6428). The box is centered: its margins are (1 - share) / 2.
float GameShareX();
float GameShareY();

// The game's split-screen layouts (cod3mp: 0 the whole screen, 3 / 4 the top / bottom half, 5-8 the quarters top
// left, top right, bottom left, bottom right; FINDINGS-SPLITSCREEN-VIEW, CG_Draw2D 0x82460620, the HUD's x 0x82448ED8)
// as rectangles of the virtual screen.
Rect LayoutRect(uint32_t layout);
inline bool IsQuarterLayout(uint32_t layout) { return layout >= 5 && layout <= 8; }
inline bool IsHalfLayout(uint32_t layout) { return layout == 3 || layout == 4; }

// Which edge an item keeps: its start (left / top), the middle, or its end (right / bottom). From the item's own
// extent lo..hi against the box it was laid out in (box0..box1): the side with the clearly smaller margin, the
// middle when both margins are within a third of the box of each other (centered text, the crosshair, a wide
// centered panel). The same grouping the game's own item flags give its split-screen views (0x8244A7C8 r5: 0x1 / 0x2
// the left and right groups).
enum class Anchor : uint8_t { kStart, kMiddle, kEnd };
Anchor AnchorOf(float lo, float hi, float box0, float box1);

// One view's HUD area for this frame: what the 2D hooks map with.
struct Area {
  bool identity = true;  // nothing moves: draw as the game does
  int player = 0;        // whose choice
  Choice choice;
  Rect view;             // the view, in virtual-screen units
  float shape_ratio = 1.0f;  // the picture's shape over the game's 16:9 (the same for every view of a split screen)
  // Where the HUD came in: the box the game (or the split-screen placement) laid it out in, and where it goes.
  Rect in_box, box;
  // An item's own size: virtual-screen units per unit it came in with. size_x = 1 / shape_ratio, size_y = 1, except
  // "16:9" on a narrower picture: size_x = 1, size_y = shape_ratio (letterboxed). Either way the item's width over
  // height on the picture is exactly the layout's (check_math.py; WSAUDIT.md fitcheck.py).
  float size_x = 1.0f, size_y = 1.0f;
  // A point placed on the world (a name tag, a marker): its horizontal scale about the view's middle. cgame places
  // those with its fov_x, which stays the game's (made for the layout's shape G); on a picture of shape A = r G the
  // point is 1 / r as far from the middle as cgame put it ([rexglue-native thread2] 2026-12-07: every HUD area; the
  // "16:9" squeeze on a wider picture gave the same before).
  float world_x = 1.0f;

  float MapX(float x, Anchor a) const;
  float MapY(float y, Anchor a) const;
  // A world-placed item's point `x` whose own middle is `mid`: its middle where the world is, its size as any item.
  float MapWorldX(float x, float mid) const;
  float MapWorldY(float y, float mid) const;
};

// The area of a view with the choice of `player`. `in_share_x` / `in_share_y`: the share of the view the HUD came in
// laid out over (the game's own one-player share, or the split-screen placement's: ultrawide.cpp's leaf hooks).
// `picture_aspect`: the picture's shape (DisplayAspect). The legacy and test paths are the caller's (OldPath).
Area AreaFor(const Rect& view, int player, float picture_aspect, float in_share_x, float in_share_y);

// The proof switch (cod3_debug_hud_area_old): every HUD placed the way it was before this setting, for A/B shots.
bool OldPath();
// Test option for runs H3 / H6 (cod3_debug_hud_area_scores_menu): while a cod3mp player's scoreboard is up, that
// view's 2D is treated as a menu (16:9 in the middle, nothing anchored to the sides).
bool ScoresAsMenu();
// cod3_debug_hud_area: log each view's area when it changes and each distinct item's anchor once (at most 400).
bool Debug();
void LogArea(const char* where, const Area& a);
void LogItem(const Area& a, char kind, float lo, float hi, float top, float bottom, Anchor ax, Anchor ay, float new_lo,
             float new_hi);

// For cgame_view_shape.cpp (V11 A): the shape cgame's fov_x is made for in local client `client`'s view: the
// game's own, always ([rexglue-native thread2] 2026-12-07: fov_x is also the world's cull, which feeds gameplay; the
// world points are moved on the picture by Area::world_x instead). Only the old path (cod3_debug_hud_area_old)
// answers otherwise. squeezed_old: the old path's answer (ultrawide's squeeze on).
double WorldShape(uint32_t client, double game_shape, double drawn_shape, bool squeezed_old);

// For the F2 overlay (ui/hud_overlay.cpp CurrentHudArea): player 1's HUD area on the picture, in the picture's own
// units (pixels): the rectangle whose corners the game's HUD frame would have, i.e. where a corner item's frame goes.
// `px, py, pw, ph`: the picture on the window. Kept inside the picture.
void PictureHudRect(float px, float py, float pw, float ph, float picture_aspect, float* x, float* y, float* w,
                    float* h);

// While a cgame function that places items on the world runs (its hooks: cgame_view_shape / ultrawide), the items it
// draws are world-placed (Area::MapWorldX). The game's main thread; nests.
class WorldScope {
 public:
  WorldScope();
  ~WorldScope();
  WorldScope(const WorldScope&) = delete;
  WorldScope& operator=(const WorldScope&) = delete;
};
bool InWorldScope();

// While a text made of several strings is drawn (a prompt's words with a button between them, the lines of a wrapped
// hint): the box around all of it, in the units the game laid it out in. Every string of the text is then anchored
// and moved as that one box, so the words, the buttons and the lines keep their places among each other at every
// picture shape. Scopes nest; the outermost box counts. The game's main thread.
class TextItemScope {
 public:
  explicit TextItemScope(const Rect& extent);
  ~TextItemScope();
  TextItemScope(const TextItemScope&) = delete;
  TextItemScope& operator=(const TextItemScope&) = delete;

 private:
  Rect extent_;
  bool in_use_ = false;
};
// The box of the text being drawn, or `own` (a string's own box) outside of one.
Rect TextItemOr(const Rect& own);

}  // namespace cod3::hud_area
