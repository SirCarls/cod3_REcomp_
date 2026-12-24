// [f2-menus] Big Red One's cvars on the F2 window's pages (see bro_dvars.h and dev/agents/f2-menus/bro/DVARS.md).
//
// The names, defaults and flags were read from the campaign program (default.xbe) with
// dev/agents/f2-menus/tools/bro_cvars.py: CG_RegisterCvars' table (0x008D9D60, 137 records), G_RegisterCvars'
// (0x008DA8E8, 57) and the calls to Cvar_Get. Labels say only what the name and the game's own use make plain; where a
// cvar's effect isn't known yet, the label is its name.

#include "bro_dvars.h"

#include <cctype>
#include <cstring>
#include <initializer_list>
#include <iterator>

namespace bro_f2 {
namespace {

// [acct2-main] 2026-11-28 each row's page is "PAGE/Subtab" in the shared layout (recomp/src/f2/f2_layout.h; owner 09:01
// "Consider Cod3 the "MASTER""): the field of view, gun and view bob are GAME's (as Call of Duty 3's View and Weapon),
// the HUD INTERFACE > On screen, PERFORMANCE's rows VIDEO > Frame rate and Quality. The sections within keep their names.
const DvarRow kRows[] = {
    // [menus-native] 2026-12-07 f2cheat: only the game's own player options, none of them a cheat (Call of Duty 3's
    // rule; dev/agents/menus-native/f2study/F2-STUDY.md). Cheat, gameplay and tuning cvars have no row.
    // ---------------------------------------------------------------------------------------------------- VIDEO
    // [waw-decomp/bro1] 2026-12-08 f2live: no cg_widescreen row, as Call of Duty 3 has none (its waw_dvars.cpp: the
    // picture's shape is the port's). cg_widescreen only picks the game's own 4:3 or 16:9 world aspect and HUD
    // layout (R_RenderView 0x00247350, HudManager_Update 0x00319DF0); with display.widescreen the port sets it itself
    // for the picture (ngl_present.c hor_plus_layout), so the row was overwritten, and without it, it squeezed a 16:9
    // world into the 4:3 picture. VIDEO > Resolution's Widescreen / Aspect ratio rows (display.widescreen,
    // display.aspect) are the widescreen setting.
    {"VIDEO/Resolution", "The game's own picture", "cg_viewsize", "Picture size", Kind::kInt, 30, 100,
     "How much of the screen the game's 3D picture fills, in percent. 100 fills it."},
    // [waw-decomp/bro1] 2026-11-25 1 to 16: G_TrimCorpseQueue (0x0024FE60) keeps the count to 1-16 itself
    {"VIDEO/Quality", "Effects", "ai_corpseCount", "Bodies left on the ground", Kind::kInt, 1, 16,
     "How many fallen soldiers stay before the oldest are removed. Fewer can help a slow PC."},
    // ----------------------------------------------------------------------------------------------------- GAME
    {"GAME/Options", "The game", "cg_blood", "Blood", Kind::kCheck, 0, 1, "Shows blood when soldiers are hit."},
    {"GAME/Options", "The game", "cg_shellshockblur", "Blur when shell-shocked", Kind::kCheck, 0, 1,
     "Blurs the picture for a moment after an explosion close by."},
    {"GAME/Options", "The game", "cg_altTankCam", "Other tank camera", Kind::kCheck, 0, 1,
     "Uses the game's second camera position while you drive a tank."},
    // ------------------------------------------------------------------------------------------------- CONTROLS
    // [waw-decomp/bro1] 2026-12-08 f2live: no cl_freelook row: only the game's own mouse path reads it and the port
    // never feeds that path (bro_pad.c writes the view itself or moves the right stick); Call of Duty 3's F2 has no
    // free-look row either. m_yaw / m_pitch are the port's input.m_yaw / input.m_pitch (CONTROLS > Mouse > Advanced).
    {"CONTROLS/Controller", "The game's own controller settings", "sensitivityX", "Look speed, side to side",
     Kind::kFloat, 0.1, 5, "The game's own stick look speed. 1 is the game's default."},
    {"CONTROLS/Controller", "The game's own controller settings", "sensitivityY", "Look speed, up and down",
     Kind::kFloat, 0.1, 5, "The game's own stick look speed. 1 is the game's default."},
    {"CONTROLS/Controller", "The game's own controller settings", "cl_yawspeed", "Turn speed at full stick, side to side",
     Kind::kFloat, 0, 400, "Degrees a second. 140 is the game's default."},
    {"CONTROLS/Controller", "The game's own controller settings", "cl_pitchspeed", "Turn speed at full stick, up and down",
     Kind::kFloat, 0, 400, "Degrees a second. 140 is the game's default."},
    {"CONTROLS/Controller", "The game's own controller settings", "cl_analogStickLean", "Lean with the stick",
     Kind::kCheck, 0, 1, "Lean by pushing the stick instead of with a button."},
    {"CONTROLS/Controller", "The game's own controller settings", "cg_weaponCycleDelay", "Weapon switch delay",
     Kind::kInt, 0, 1000, "Milliseconds between weapon changes while the button is held. 0 is the game's default."},
    // Milliseconds of the game's level time (the check at 0x002509AE, multiplayer 0x001BCAFE). The same words and the
    // same second at most as Call of Duty 3's "Hold or press".
    {"CONTROLS/Controller", "Hold or press", "g_useholdtime", "Use button", Kind::kInt, 0, 1000,
     "How long Use is held to take a weapon or man a gun, in milliseconds. The game's own is 10, which is a press."},
    // ------------------------------------------------------------------------------------------------ INTERFACE
    {"INTERFACE/On screen", "The game's own HUD", "cg_draw2D", "Show the HUD", Kind::kCheck, 0, 1,
     "Turn it off to hide everything drawn over the picture, for screenshots."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_subtitles", "Subtitles", Kind::kCheck, 0, 1,
     "Shows what is said in the game's scenes and radio messages."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_drawStatus", "Health and ammunition", Kind::kCheck, 0, 1,
     "Shows the health and ammunition counters."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_hudAlpha", "HUD opacity", Kind::kFloat, 0, 1,
     "How solid the HUD is drawn. 1 is the game's default."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_hudCompassSize", "Compass size", Kind::kFloat, 0.25, 2,
     "1 is the game's default."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_hudCompassSpringyPointers", "Springy compass pointers", Kind::kCheck,
     0, 1, "The compass pointers swing into place instead of jumping."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_hudDamageIconInScope", "Damage arrows while using a scope",
     Kind::kCheck, 0, 1, "Shows where hits come from while you look through a scope."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_cursorHints", "Use hints", Kind::kInt, 0, 4,
     "How the \"press to use\" hints are drawn. 0 hides them; 3 is the game's default."},
    {"INTERFACE/On screen", "The game's own HUD", "cg_drawpaused", "Show \"Paused\"", Kind::kCheck, 0, 1,
     "Shows the word while the game is paused."},
    {"INTERFACE/On screen", "The game's crosshair", "cg_drawCrosshair", "Crosshair", Kind::kCheck, 0, 1,
     "Shows the game's own crosshair."},
    {"INTERFACE/On screen", "The game's crosshair", "cg_crosshairDynamic", "Crosshair spreads", Kind::kCheck, 0, 1,
     "The crosshair opens up as you move and fire."},
    {"INTERFACE/On screen", "The game's crosshair", "cg_crosshairAlpha", "Crosshair opacity", Kind::kFloat, 0, 1,
     "How solid the crosshair is drawn. 1 is the game's default."},
};

// The DVARS page's groups. A cvar goes into the first whose rule takes it (see GroupOf).
const char* const kGroups[] = {
    "View and gun", "HUD", "Shell shock", "Effects", "Movement", "Controls", "AI and difficulty",
    "Game", "Language", "System", "Debug and network", "Other",
};
enum Group { kView, kHud, kShock, kEffects, kMovement, kControls, kAi, kGame, kLanguage, kSystem, kDebug, kOther };

bool StartsWith(const char* name, const char* prefix) {
  for (; *prefix; ++prefix, ++name)
    if (std::tolower(static_cast<unsigned char>(*name)) != std::tolower(static_cast<unsigned char>(*prefix)))
      return false;
  return true;
}

bool Contains(const char* name, const char* part) {
  for (; *name; ++name)
    if (StartsWith(name, part)) return true;
  return false;
}

bool AnyPrefix(const char* name, std::initializer_list<const char*> prefixes) {
  for (const char* p : prefixes)
    if (StartsWith(name, p)) return true;
  return false;
}

bool Is(const char* name, std::initializer_list<const char*> names) {
  for (const char* n : names)
    if (StartsWith(name, n) && std::strlen(name) == std::strlen(n)) return true;
  return false;
}

}  // namespace

const DvarRow* DvarRows(size_t* count) {
  *count = std::size(kRows);
  return kRows;
}

const DvarRow* FindDvarRow(const char* name) {
  for (const DvarRow& r : kRows)
    if (StartsWith(name, r.name) && std::strlen(name) == std::strlen(r.name)) return &r;
  return nullptr;
}

const char* const* DvarGroups(size_t* count) {
  *count = std::size(kGroups);
  return kGroups;
}

size_t GroupOf(const char* name) {
  if (Contains(name, "debug") || AnyPrefix(name, {"show", "cl_show", "net"}) ||
      Is(name, {"cl_avidemo", "cl_forceavidemo", "cl_freeze", "cl_frameadvance", "cl_testAnimWeight", "cl_nodelta",
                "com_speeds", "com_statmon", "com_animCheck", "viewlog", "renderheaps", "renderpaks", "progressbar",
                "cg_norender", "cg_nopredict", "cg_drawPosition", "cl_xmodelcheck", "exception",
                "ai_NoCriticalSections"}))
    return kDebug;
  if (AnyPrefix(name, {"cl_language", "loc_"})) return kLanguage;
  if (AnyPrefix(name, {"cg_gun", "cg_bob", "cg_viewKick", "cg_thirdPerson"}) ||
      Is(name, {"cg_fov", "cg_drawGun", "cg_viewsize", "cg_letterbox", "cg_widescreen", "cg_skybox", "cg_errordecay",
                "letterbox_enabled", "bg_stickyAimRender"}))
    return kView;
  if (AnyPrefix(name, {"cg_shock", "cg_shellshock"}) || Is(name, {"cg_camerashake"})) return kShock;
  if (AnyPrefix(name, {"cg_draw", "cg_hud", "cg_crosshair", "cg_deadscreen", "cg_victoryscreen"}) ||
      Is(name, {"cg_cursorHints", "cg_hintFadeTime", "cg_centertime", "cg_subtitles", "statusbar"}))
    return kHud;
  if (AnyPrefix(name, {"fx_", "cg_tracer"}) || Is(name, {"cg_blood"})) return kEffects;
  if (AnyPrefix(name, {"bg_", "pmove_", "g_bounds", "cm_"}) || Is(name, {"g_speed", "g_gravity", "g_knockback"}))
    return kMovement;
  if (AnyPrefix(name, {"ai_", "g_player", "g_accuracy", "g_friendlyfire"}) ||
      Is(name, {"g_gameskill", "conical_spread", "disable_ai", "enemy_radar", "g_spawnai"}))
    return kAi;
  if (Is(name, {"cl_running", "cl_paused", "sv_running", "cl_conXOffset", "cl_noprint"})) return kSystem;
  if (AnyPrefix(name, {"cl_", "m_", "sensitivity", "in_", "joy_"}) ||
      Is(name, {"g_vehControlMode", "cg_controllerconfig", "cg_weaponCycleDelay", "g_useholdtime"}))
    return kControls;
  if (AnyPrefix(name, {"fs_", "com_", "developer", "sv_", "journal", "sys_", "r_"}) ||
      Is(name, {"timescale", "fixedtime", "logfile", "arch", "num_banks", "gamename", "gamedate", "name",
                "mapname", "nextmap", "g_reloading", "cg_configversion"}))
    return kSystem;
  if (AnyPrefix(name, {"g_", "ui_", "cg_"}) || Is(name, {"checkpoint", "introScreen", "nextdemo"})) return kGame;
  return kOther;
}

}  // namespace bro_f2
