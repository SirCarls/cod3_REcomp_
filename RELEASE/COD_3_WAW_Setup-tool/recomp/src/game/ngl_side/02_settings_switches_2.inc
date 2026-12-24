// ngl_side/02_settings_switches_2.inc: part 2 of 33 of ngl_side.cpp, 1167 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.


// [thread2 staleblock b3] rn82a's cod3_debug_ngl_side_leaf_own_ambient (LeavesOwnAmbient) is gone: it put back
// the leaves' k when the shared effect held the fronds' ambient; b2's TreePassLight now makes each pass's own values.

// [rexglue-native] 2026-11-10 rn46b: the trees' branches and fronds by the game's light. The Forest's trunks and ferns
// came out flat natively (a fixed tint 0x5A4632 / 0x3C6432 over the map, one light from above). The game's shaders
// (rn46a's draws; rn40/dump41t): branches, pixel shader EA6B670C8ACDCED1: the bark x (c17 + c16 x the self-shadow map
// x (c18 x N.L0 + c19 x N.L1)), N from a normal map, c17 the scene's ambient (grey 0.2 in the Forest, 0.22 on
// St-Bert and Saint-Lo), c18 the sun's color (the leaves' c58), c19 0; fronds, F38DD169E44123DB: the leaf map x (c17
// + the vertex shader's light x c16 x the self-shadow map), cut out below c18, the vertex shader's light being the
// fronds' material diffuse (tree +0x26C's second four floats: 0.4, 0.75 or 1 by tree) x the sun's color x N.L; c16
// is 1. Here: the ambient and the sun read from what the game handed the tree's effect last (ReadLeafLight: the
// leaves', whose ambient is the scene's plus k x the sun, with ambient.w = 1 + k x sun.w: sub_823EF260's flag, 0.3 in
// the Forest and on St-Bert, 0.24 on Saint-Lo), each corner's own normal, no self-shadow map and no normal map yet.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tree_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the trees' branches and fronds as the game does (the scene's "
                    "ambient plus the sun by each corner's normal); off: a fixed tint, as before 2026-11-10")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// rn46c: the tree's self-shadow map (tree +0x2E8; the branches' tf0, the fronds' tf1) over the sun's part of that
// light, at each corner's own coordinates for it (ngl_vk's NGL_VK_TINT_LIGHT_MAPPED)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tree_shadow, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_tree_light, the sun on the trees' branches and fronds is times the "
                    "tree's self-shadow map, as the game's shaders do; off: without it")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [rexglue-native] 2026-11-10 rn46g: the game's foliage. The Forest's bushes (world objects whose color maps are named
// foliage_masked$...: genericshrub, dense_foliag, hedgerow_nd4, bushtree...) are drawn by the game with pixel shader
// 958A306F47544AEF (the map x the vertex shader's color, cut out below 0.502) and vertex shaders C6FBD58C7DDD5DB1,
// BADE0C6C569478F7 and 60B944B23C72A8FE, whose color is
//   (c24 + c25) + (c27 x c28) x sat(the height of the unit way to c26) + c23 x reach x sat(the height of the way to c21):
// the object's ambient, plus the sun's color x 0.39 by the sun's height alone, as on a surface facing up, plus a
// nearby light the same way (none at the draws read). No normal of the mesh, no shadow map, nothing saturated. At
// every foliage draw of the Forest (rn46f): c24 the object's own ambient (0.226 0.226 0.258 and near it), c25 0, c26
// the sun's way x 1e6, c27 the scene's sun (1.097 0.994 0.780), c28 0.39 0.39 0.39, c23 0. Natively they were lit as
// plain objects: their own normals against the sun, under the sun's shadow map: dark under the trees where the game
// has them yellow-green. Here: the ambient becomes that sum and no directional light is left.
// [rexglue-native] 2026-11-10 rn46k (debug): see LogLitPass
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_pass_probe, false, "cod3/Debug",
                    "Log each lit rigid object's pass once (up to 48): its effect, its color map, where the game "
                    "fills the vertex shader's constants c16 and up and the pixel shader's from (slot and offset, "
                    "with the floats there now), and the light the native side gives it");
// [rexglue-native] 2026-11-10 rn46h (debug): see LogFoliageMaterial
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_foliage_probe, false, "cod3/Debug",
                    "Log the first foliage materials' words, parameters and the floats near the foliage shader's "
                    "diffuse factor (0.39 or 0.3 by level), and where the game's own data holds three such floats in "
                    "a row; a search for where that factor comes from");
// [thread2 f1-wind] 2026-12-01 (helpers/f1-wind/README.md W1): the grass wind's clock. The game's grass vertex shader
// runs its sway on c80.x = speed x the scene's +0x420, which the render job writes (sub_8214F2A0's head) from the
// scene's +0x41C when it draws that scene. The native side read +0x420 at take time, so it got whatever the job
// wrote for that scene object last: one or two frames old, sometimes one and sometimes the other, and 0 on a new
// scene object (a level's first frame, a split-screen view's first frame), where the material's own "time" (another
// clock) stood in: uneven sway steps, as large as the frame's time (worst at low fps), and a phase jump per new view.
// On (the default): the job's rule at take time, +0x41C when set (SceneWindTime). Off: as before (PROOF ONLY,
// removed at landing).
REXCVAR_DEFINE_BOOL(cod3_debug_grass_wind_take_time, true, "cod3/Debug",
                    "With cod3_native_vulkan, the grass wind's time is the scene's own (+0x41C, as the game's render "
                    "job takes it) at take time; off: the render job's last result (+0x420), as before 2026-12-01")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [thread2 f1-wind] 2026-12-01 (README W2): bushes, hedges and model-tree crowns sway as the game's foliage vertex
// shader (45949C0D5F0EB710) moves them: each world axis by c19.y sin(axis x c19.x + c19.z x c20.x), before the
// view-projection. Natively they stood still (mesh.vert had no wind). On (the default): the game's sway, from the
// registers each draw's pass binds (FoliageWind). Off: no sway, as before (the proof switch).
// [thread2 clockalign] 2026-12-07 debug: the trees' and bushes' sway clock against the draw moment (CLOCKALIGN.md P6)
REXCVAR_DEFINE_INT32(cod3_debug_sway_trace, 0, "cod3/Debug",
                     "Debug: for this many foliage draws (-1 every one; at most 3 a list), one 'sw1' line: the draw's "
                     "time c20.x and phase, its scene's time (+0x41C), and the last frame's scene time and draw moment "
                     "(anim_clock)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_foliage_wind, true, "cod3/Native",
                    "With cod3_native_vulkan, bushes, hedges and tree crowns drawn with the game's foliage shader "
                    "sway as the game's vertex shader moves them; off: they stand still, as before 2026-12-01")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [thread2 swayreset] 2026-12-07 (owner: "double check the cod3 clocks for alignment. I see some bushes sway
// resetting"; helpers/swayreset/SWAYRESET.md). The foliage time c20.x is the pass's material time parameter (type
// 0x19), which the game's render job writes into the shader state's shared value block (state +0x1C) only when it
// draws that state: 0x82143F70 calls the parameter writer 0x82141D40 (cod3mp 0x82159AF8) at the state's first draw in
// each scene of a frame, and its case 0x19 stores the current scene's +0x420. FoliageWind read that block at take
// time, so a bush got the job's last write for its state: one or two frames old while the state is drawn every
// frame, and seconds old on the first frame a state comes back (every bush of that material culled, then one in view;
// a LOD level's own state after a LOD change; a split-screen view that alone shows it), where its sway jumps to an
// old pose for a frame and back: the "sway reset". The console never shows it: the job writes the block right before
// its draw. On (the default): a row that the state's own 0x19 entry targets takes the value the job would write for
// this draw, its scene's time at take time (SceneWindTime: +0x41C, which every view's scene copies from the world
// scene through 0x820A8F10), so every view and pass shares the one world time the grass uses. Off: the block as it
// holds it, as before (the proof switch).
REXCVAR_DEFINE_BOOL(cod3_foliage_wind_scene_time, true, "cod3/Native",
                    "With cod3_native_foliage_wind, a swaying bush's or crown's time is its scene's time at take "
                    "time, as the game's render job writes it right before the draw; off: the value the render job "
                    "last wrote for that material, as before 2026-12-07 (old poses when a material comes back into "
                    "view)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_sway_continuity, false, "cod3/Debug",
                    "Debug: check the foliage sway time per view (scene) and per list: an 'sw2' line for each step "
                    "back, each step larger than the frame's own scene-time step + 1 ms, and each draw of a view whose "
                    "time differs from that view's first in the same list; an 'sw3' totals line every 600 lists")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 staleblock] 2026-12-07 (owner: "a lot of other things probably have this issue. Start fixing them";
// helpers/staleblock/STALEBLOCK.md). The game's render job writes a shader state's per-pass values (0x82141D40,
// cod3mp 0x82159AF8: the list at state +0x30) into the state's shared value block (+0x1C) only at the state's first
// draw in each scene of a frame, right before the draw that uploads them. A native reader that reads such a row at
// take time gets the job's last write for that state: a frame or two old, older still (or the heap's 0xCDCDCDCD) when
// the state wasn't drawn lately or only in another view. Each value below is taken instead as the job writes it for
// this draw, from the draw's own scene; off: the block as it holds it, as before (each its own proof switch).
REXCVAR_DEFINE_BOOL(cod3_staleblock_time, true, "cod3/Native",
                    "With cod3_native_vulkan, a pass value of the material-time kind (0x19: water, glow pulses, any "
                    "shader clock read from the shared block) is the draw's scene time; off: the render job's last "
                    "write, as before 2026-12-07")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_staleblock_screen_size, true, "cod3/Native",
                    "With cod3_native_vulkan, a pass value of the target-size kind (0x17) is the draw's scene's own "
                    "target width and height; off: the render job's last write (another view's in split screen), as "
                    "before 2026-12-07")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_staleblock_water_time, true, "cod3/Native",
                    "With cod3_native_vulkan, water whose Time register isn't known runs on its scene's time "
                    "(+0x41C, as the render job sets +0x420 from it); off: the render job's last +0x420, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_staleblock_propeller_scene, true, "cod3/Native",
                    "With cod3_native_vulkan, propellers turn by their own scene's time (the list's, as everything "
                    "else in the picture); off: the world time global as it is when the frame is taken, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 staleblock b2] 2026-12-07: the SpeedTree effect's light (c17 ambient, c45 diffuse, c58 sun color, the sun's
// place) is one set of parameters for every tree: 0x823EF260 writes ambient and diffuse for each tree and pass and
// 0x823F2170 the sun's color for each instance, each right before that draw (0x82141CF0 copies a value into the
// parameter's one place). ReadLeafLight read those places at take time: the last tree, pass or instance the job drew
// (the fronds' ambient under the leaves: rn82a's flicker, patched over until b3), the unwritten heap before the
// first tree. On (the default): the values the game writes for this tree and pass, made from the same inputs
// (GameLeafLight); off: the shared places as they hold them, as before.
REXCVAR_DEFINE_BOOL(cod3_staleblock_leaf_light, true, "cod3/Native",
                    "With cod3_native_vulkan, each tree's leaves, fronds and branches take the light the game sets "
                    "for that tree and pass right before drawing it; off: whatever the game's tree effect held last "
                    "(another tree's or pass's), as before 2026-12-07")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 staleblock b4] 2026-12-07: the trees' second light (c59 color, c61 way: g_vLightColor1 / g_vLightDir1),
// which every SpeedTree pass's shader adds as it adds the sun (leaves 51732ACF1B6A87C5: c45 x c59 x max(N.c61, 0) x
// the dimming; fronds 595E3214CCE87ABB: c46 x c59, c61; branches EA6B670C8ACDCED1: c19 x N.L1 x the self-shadow
// map). sub_823F2170 (cod3mp sub_8240BBF0) sets it for each instance from the scene's light set; natively it was
// never drawn (TreeSecondLight). On (the default): each instance takes that light, made from its own scene; off: none,
// as before 2026-12-07.
REXCVAR_DEFINE_BOOL(cod3_staleblock_tree_second_light, true, "cod3/Native",
                    "With cod3_native_vulkan, each tree instance also takes the game's second light (a muzzle flash, "
                    "blast or lightning in reach, or the scene's own directional light), as the game's tree shaders "
                    "do; off: the sun alone, as before 2026-12-07")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_staleblock, 0, "cod3/Debug",
                     "Debug: count native reads of the render job's per-pass values (0x82141D40) and of unwritten "
                     "(0xCDCDCDCD) block words, by reader and kind; one 'sb1' line every this many drawn frames (0: "
                     "off). stale = read from the shared block where the draw's own value wasn't made")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_foliage_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the world's foliage objects as the game's foliage shader does (their "
                    "ambient plus the sun by its height alone, no normals, no shadow); off: as plain objects, as "
                    "before 2026-11-10")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-13 rn63c (the owner, 11-12 23:40 and 11-13 00:51: The Mace's trees): the foliage shader's draws
// are told by their pass alone. The Mace's leafy trees ("wood$deciduous_c") and its bare ones ("wood$us_dead_tree2_c",
// "wood$us_dead_tree2a_c") are each two materials: a bumped one, trunk and boughs (the game's C1F972CEED0F963B), and
// a plain one, the crown's leaf cards and the twigs, which the game draws with the foliage shader (958A306F47544AEF;
// t47's host-draw lines: vertex shader 45949C0D5F0EB710 and, without the wind's two registers, 022E6861F1D75173;
// the shader's factor is 1.1 on The Mace). rn46g gave that shader's light only to color maps named
// "foliage_masked$", so these crowns were lit as plain objects, each card's own normal against the sun under the
// sun's shadow map: near black where the game has them olive (m34a, frame 3000: the crown's box 55 58 56 natively,
// 68 71 67 in the game's picture; the tank's hull and the sky the same in both). On: every plain draw whose pass
// binds the foliage shader's registers (FoliageDiffuse) takes its light; off: only the maps named so, as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_foliage_by_pass, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_foliage_light, every object the game draws with its foliage shader takes "
                    "that shader's light, told by its pass; off: only those whose color map is named "
                    "foliage_masked$, as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-13 rn63d (the owner, 11-13 00:51: "the mace trees still look bad"): the foliage shader's sun
// is the one its own pass binds. The shader's light is (c24 + c25) + (c27 x c28) x the sun's height (rn46g); rn46g
// took the sun the native side gives the object for c27, which rn46f had read as the scene's sun at the Forest's
// draws. On The Mace there are two suns: the models' passes bind 0.905 0.868 0.749 (fourth float 2.4; the GPU has
// it at the crowns' own draws: t47's host-draw lines) and the scene's is 0.377 0.362 0.312, the same color 2.4
// times weaker. An object that takes the scene's gets 0.29 + 0.377 x 1.1 x 0.5 = 0.498 of its map where the game's
// draw has 0.29 + 0.905 x 1.1 x 0.5 = 0.788: so m36a's probe has the crown ("wood$deciduous_c", the foliage
// shader's since rn63c) at its first sight, and over frames 2400 to 3400 the crown's box measures 0.76 of the
// game's brightness. (w35a's bush "foliage_masked$bushtree3_c" had 0.788 at frame 2900: its object's sun was the
// models'.) On: c27 as the pass binds it (the register before the factor's: c27, the twin's c25), as the game drew
// the object when that was kept (DrawnValue), else as the value block holds it now, when it reads as a color; off:
// the object's sun, as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_foliage_pass_sun, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_foliage_light, the foliage shader's sun color is the one its own pass "
                    "binds; off: the sun every lit object gets, as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn65a (debug; the owner, 11-13 00:51: The Mace's trees): which part of a tree is which. A
// model tree is two materials under one color map (a bumped one and a plain one that the game draws with its
// foliage shader), and on b33 its crown is still a fifth darker than in the game's picture though each part's
// light reads right in the logs. Bit 1: the foliage shader's draws in flat magenta; bit 2: the bumped draws of the
// color maps cod3_debug_ngl_side_watch names in flat cyan. And from frame 2900 a line for each marked draw's color
// map with the light it had before the mark (the watch's own lines come once a color map, so one material's).
// rn65b: bit 4, the draws cod3_debug_ngl_side_pick finds in flat yellow.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_part_mark, 0, "cod3/Debug",
                     "A check: 1 the foliage shader's draws flat magenta, 2 the watched color maps' bumped draws "
                     "flat cyan, 4 the draws cod3_debug_ngl_side_pick finds flat yellow (added together); with a "
                     "log line for each kind of marked draw from frame 2900")
    .range(0, 7)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn65b (debug; the owner, 11-13 00:51: The Mace's trees): what is drawn at one point of the
// picture. p38a's and p38b's marks left The Mace's big crown unmarked: it is not the foliage shader's, not a
// watched bumped draw and not one of the engine's trees (branches, fronds, leaves). Given "X,Y" (fractions of the
// picture from its top-left corner, as 0.8,0.4): from frame 2900 a line for each solid draw whose surface's sphere
// covers that point (PickSphere), once for each (color map, surface), 160 lines at most: its color map's name, its
// object, effect and kind, an old class's node or not, where its sphere lies in the picture, and its light.
REXCVAR_DEFINE_STRING(cod3_debug_ngl_side_pick, "", "cod3/Debug",
                      "A check: \"X,Y\", a point of the picture in fractions from its top-left corner (0.8,0.4): "
                      "from frame 2900 a log line for each solid draw whose bounding sphere covers it (empty: none)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn66a (the owner, 11-12 23:40 and 11-13 00:51: "the mace trees still look bad. You can see
// one on the right side of the tank"): that tree is an oak of an old material class (cdSimple, color map
// "wood$oak_grn_single": p38c's pick), as Saint-Lo's far oak is (rn57k). The class has a draw of its own (0x820E0AB8)
// with vertex shader C4130C72D4721102 and pixel shader 5530951752B56CCC (p38d's host-draw line; their text from
// falaise's dump):
//   light = saturate(c11 + sum over four lights of max(N . c4..c7, 0) x their colors (c8, c9, c10: the four reds,
//           greens, blues)), in the vertex shader, N the corner's own normal;
//   out   = the fog's color + (saturate(the map x light) - the fog's color) x (1 - the fog's amount), alpha the
//           map's (cut at 128 of 255); no shadow map, no rows, no light of the scene's state.
// The four lights are the first four of the object's light list (0x82150F18 fills it from the object's light set,
// or the scene's at scene +0x36C, the lights of the model's group: kinds 1, 3, 4, 5, 8 and the positional kind 0
// in range), each turned into a way and a color by 0x821502F8: kind 1 its data's +0x00 and +0x10, kinds 3 and 4
// its data's +0x40 and +0x50, kinds 0, 5, 6, 7 through 0x82150108 (a positional light: the way from its place to
// the model's middle, its color times how far inside its reach the middle is), any other none; c11 is the set's
// ambient (+0x60). On The Mace an oak's draw has two lights that travel the same way: the set's own directional
// light, 0.377 0.362 0.312, and the scene's sun, 0.373 0.358 0.309, the list's kind 3 (rn66e: its data lies in the
// program's globals past kImageEnd, which Readable() refuses, so b37 to b41 read one light of the two), over 0.290:
// the sun at 0.750 0.720 0.621. On Saint-Lo the two are 0.595 0.589 0.573 and 0.960 0.941 0.888 (p38e). Natively
// such a node was lit as a plain model: the set's ambient, the
// scene's sun in place of the set's first light (side168) and dimmed by the sun's shadow map (ShadowFor), not
// held to 1: half the game's sun, less where the crown shadows itself. The crown's box at frame 3000 was 54.8
// 58.0 56.4 against the game's 68.8 72.2 67.8. On: its light is read as that draw reads it (SimpleNodeLights) and
// none of it takes the shadow; off: as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_simple_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, an old material class's simple object (cdSimple: some levels' oaks) is "
                    "lit as its own draw lights it: its light set's ambient plus every directional light of its "
                    "list, held to 1, with no sun shadow; off: as a plain model, as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn67a (the owner, 11-13 00:51: "the mace trees still look bad ... super blocky"): the
// same class's draw (0x820E0AB8) sets the cull mode from its material's +0x14: 2 gives none, anything else
// D3DCULL_CW, so the faces that wind clockwise on the screen are not drawn. The oaks' material has 1: a leaf card
// shows its front alone, and behind a card's back the game shows what lies beyond it. ngl_vk culls nothing, so
// natively every card showed both sides, the back lit by a normal that points away from the eye: a denser crown
// with dark patches (its cover 1.03 to 1.18 of the game's, m36a to m40a). 1: such a draw drops the faces the game
// drops (NGL_VK_TINT_ONE_SIDED); 2: the other faces instead (a check of which way the faces wind); 0: both sides,
// as before.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_simple_sides, 1, "cod3/Debug",
                     "With cod3_native_vulkan, an old material class's simple object (cdSimple: some levels' oaks) "
                     "whose material asks for one side is drawn from that side alone, as the game draws it; 2: from "
                     "the other side (a check); 0: from both sides, as before 2026-11-13")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn67b: ngl_vk took a draw's lights into the mesh's own space through the world matrix's
// cofactors, which are its inverse times its determinant. Under a mirroring world matrix (a model placed with one
// scale below 0) the determinant is below 0, so every directional light came out turned around and the model was
// lit from its far side. ngl_vk.c now puts the sign back. On: so; off: this side turns such a draw's lights
// around again, which gives the picture from before (a check). The census counts the lit draws it touches.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_mirror_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, a lit model placed mirrored (one scale below 0) is lit from the side "
                    "its lights are on; off: from the far side, as before 2026-11-13 (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn69a: the faces the game's own state drops. A technique pass sets its cull mode from its
// word at +0x30 (0x82141180: 2 D3DCULL_CW, 6 D3DCULL_CCW, else none), and b43's count found 6 on every pass that
// asks, world and models alike (t63). ngl_vk culled nothing, so back faces showed through cut-out cards and open
// surfaces. On: an opaque technique draw gets its pass's mode (ngl_vk_mesh_draw's cull); off: both sides, as before.
// rn70a: the mode is the one the pass's compiled register writes give the GPU (PassCullMode); b44 took the word at
// +0x30 and drew The Mace inside out, b45 took 0x82141180's and culled nothing (it sets none in every scene).
// rn71b: off by default until the forest is understood (t73, the same programs: 6.88 against the game's picture
// with it, 6.53 without; Black Baron the same, Saint-Lo closer with it). cod3_debug_ngl_side_pass_cull_alternate
// culls on even frames only (whatever this says), so the two frames of a picture burst differ by the culled faces.
// [acct2-bro] 2026-11-13 rn73a: on again. With the alternate check (t75) the forest's culled and unculled frames
// differ by 0.26 to 0.35 and sit as near the game's picture (8.20 and 8.21, culled closer in 7 of 12 pairs); The
// Mace's even frames sit about 0.3 further from the game's whether culled or not (b46's m46a, both culled: 24 of 26
// pairs), a pairing effect. t73's two forest runs differed by themselves (their game pictures by 5.0).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_pass_cull, true, "cod3/Debug",
                    "With cod3_native_vulkan, an opaque object drops the faces the game's GPU drops for it (its pass's "
                    "compiled cull mode); off: every face from both sides, as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-14 rn87b (the owner, 13:00: "with the left handed model it flckers"): the mirrored view
// model's facing taken steady in PassCullMode, not as the pass's block reads at that moment (see there).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_flip_face_steady, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_pass_cull and the left-handed weapon, the gun's facing is the turned one "
                    "whatever its pass's block reads at that moment; off: as read, turned (as before 2026-11-14)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_pass_cull_alternate, false, "cod3/Debug",
                    "A check: cod3_debug_ngl_side_pass_cull on even frames and off on odd ones, so a burst of two "
                    "pictures shows what the culling changes")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn72a: see TexturePage. Off by default until a compare run says it draws closer to the game.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_e_view_page, false, "cod3/Debug",
                    "With cod3_native_vulkan, read a texture or buffer whose header names the guest's 0xE0000000 view "
                    "4 KB further on, as Direct3D does when it binds; off: at the address's low 29 bits, as before "
                    "2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-13 rn73b: see SolidLap
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_solid_laps, false, "cod3/Debug",
                    "With cod3_native_vulkan, time the steps of each solid the native frame draws and log each step's "
                    "milliseconds a frame with the live lines (a check of where the solids' time goes)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn46d (debug): which part of a picture is which tree part. After rn46c the Forest's trunks are the game's, but a
// bush the game lights yellow-green stays dark natively, with or without the self-shadow map (lvl f / lvl g): is it a
// tree's fronds, its leaves, or no tree at all?
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_tree_mark, 0, "cod3/Debug",
                     "With cod3_native_vulkan: draw tree parts in one plain color instead of their maps, to see what "
                     "they are in a picture: 1 the branches red, 2 the fronds blue, 4 the leaves yellow (added "
                     "together; 0: none)")
    .range(0, 7)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [rexglue-native-world] 2026-11-11 w1: the trees' leaves as the game draws them (the sweep's item 1: the native crowns
// sparser and lighter, their leaf clusters laid out differently; Black Baron, Mayenne, Fuel Plant, St-Bert, Saint-Lo).
// (1) The game's leaf and frond pixel shaders (6189945E43D7FBC8, F38DD169E44123DB) drop a pixel whose leaf-map alpha is
// under the level's fade, 84 of 255 while a level is fully in (sub_823F5028 / sub_823F5868 hand it as c18 from
// SpeedTree's level values; St-Bert's c18 0.329412); ngl_vk cuts at one half. (2) The game's leaf vertex shader
// (51732ACF1B6A87C5) turns each leaf card to face the camera (SpeedTree's g_mLeafUnitSquare c84-c86, the camera's
// azimuth and pitch c52), the card moved off its center by the leaf's pivot; natively each leaf was two fixed crossed
// upright cards, seen thin from the side and from below.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tree_cut, true, "cod3/Debug",
                    "With cod3_native_vulkan, the trees' leaf maps (leaves and fronds) are cut where the game's "
                    "shaders cut them (alpha under 84 of 255, at every level of the map); off: at one half, the "
                    "smaller levels keeping the top level's share, as before 2026-11-11")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_leaf_cards, true, "cod3/Debug",
                    "With cod3_native_vulkan, each tree leaf is one card turned to face the camera and moved by its "
                    "pivot, as the game's leaf shader places it; off: two fixed crossed cards, as before 2026-11-11")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-22 rn115a: the leaves' level and fade, the game's (the owner, 08:43 and 08:44: "tree leaves need
// to be improved", "density, lighting"; x262-x264b: natively every instance drew its tree's nearest level, 1.44x the
// game's leaves for the same trees, where the game draws each instance's own level and cross-fades two)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_leaf_lod, true, "cod3/Debug",
                    "With cod3_native_vulkan and cod3_debug_ngl_side_tree_cut, each tree instance's leaves are drawn "
                    "at the level (or the two fading levels) the game draws them at, each cut by the game's own alpha "
                    "test, and the leaf maps are kept as the game's; off: every instance at its tree's nearest level, "
                    "as before 2026-11-22")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-22 rn115b: the trees' instances as the game draws them (after rn115a's leaves): the game tests
// each instance's sphere against the view before it draws any part of it
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tree_cull, true, "cod3/Debug",
                    "With cod3_native_vulkan, a tree instance is drawn only where the game draws it: its sphere inside "
                    "the view, or inside the sun's shadow map (to keep its shadow); off: every instance, as before "
                    "2026-11-22")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 draw1129 th: a tree instance outside the view kept for its shadow by the shadow scenes of
// the last few frames too (HoldTreeShadows: an out-of-view tree's shadow blinking for one frame)
REXCVAR_DEFINE_INT32(cod3_native_tree_shadow_hold, 2, "cod3/Display",
                     "With cod3_debug_ngl_side_tree_cull, a tree instance outside the view stays drawn for the sun's "
                     "shadow map while a shadow map of this frame or the last this many frames takes it in (0: only "
                     "this frame's, as before 2026-11-29)")
    .range(0, 60)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 B3a (helpers/frame-audit/VERIFY.md; interim until ST and A6 retire the hold):
// the hold above counts calls, so it is 400 ms at 5 fps and 14 ms at 144 (any-FPS rule). This holds a shadow set
// while it was read within the last N milliseconds, and always through the next call. Proof switch for tr7 only:
// -1 = the call count above (as before); removed at landing, where the millisecond hold replaces it.
REXCVAR_DEFINE_INT32(cod3_native_tree_shadow_hold_ms, 50, "cod3/Display",
                     "With cod3_debug_ngl_side_tree_cull, a tree instance outside the view stays drawn for the sun's "
                     "shadow map while a shadow map read within this many milliseconds takes it in (-1: the frame "
                     "count of cod3_native_tree_shadow_hold, as before 2026-12-01)")
    .range(-1, 1000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-22 rn115c: the branches' and fronds' level, the game's (after rn115a's leaves: natively every
// instance drew its tree's nearest level; x314: the game draws each instance's own level's strip)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tree_lod, true, "cod3/Debug",
                    "With cod3_native_vulkan, each tree instance's branches and fronds are drawn at the level the game "
                    "draws them at (that level's strip); off: every instance at its tree's nearest level, as before "
                    "2026-11-22")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-22 SP lane, defect E: the multiplayer scopes' lens glass (the Springfield's and the scoped
// Kar98k's: natively an empty ring, the color map's clear middle cut away) as the game's D464FD2ECA69C5E4 draws it
// (ngl_vk.h lens_tint_map; ReadScopeLensPass)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_scope_lens, true, "cod3/Debug",
                    "With cod3_native_vulkan, a scope's lens takes the game's tinted glass (its color map and tint "
                    "map, the level's reflection cube and the highlights, blended by its alpha as the game blends "
                    "it); off: drawn plain, as before 2026-11-22")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42g: the effect flushes the game draws with only the frame's alpha written (RB_COLOR_MASK
// 0x8). The tank barrel's smoke (owner 09:13: "square") is two such effects with the 16 x 16 framed texture 0D84C000:
// the GPU draws the same quads with the same texture, but into the full-size frame's alpha alone (its other effects go
// to a quarter-size target with all four channels), so they never show in the game's colors. Natively they were drawn
// in color as white-framed squares. The mask is the device's copy of register 0x2104 (+0x285C).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_effect_mask, true, "cod3/Debug",
                    "With cod3_native_vulkan, leave out the effect quads the game draws with no color channel "
                    "written (only the frame's alpha; the tank smoke's white-framed squares); off: drawn in color")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-fx] 2026-11-11 fx1: the game's heat haze (its script command "cdheathaze"; made by 0x820DAD60, drawn
// every frame by 0x820DB008, decomp 820D0000.c; cod3mp 0x820ECDE8 / 0x820ED090). The effect flushes drawn with only the
// frame's alpha written (rn42g: the tank smoke's framed squares 0D84C000, The Mace's 10444000) are its mask. After its
// effects the game copies the frame (the texture at 0x82911020) and draws the copy back through one strip of 2176
// corners: a 33 x 33 grid at (i / 34, j / 34), i and j 1 to 33 (the outer 1/34 of the screen is left alone), each
// corner moved by one of 16 offsets (its own number 0 to 15, rand() at load) and reading the copy where it was. Offset
// k is 0.005 x (sin p, cos p) of the screen's half-size with p = 3 x the render time (0x82909D50, seconds) x (-1)^k x
// k^1.1 (its table at 0x8290A360, pow at load; the sine is 0x820DB2C8's polynomial), so up to 3.2 pixels across 1280,
// each corner turning at its own speed. Its vertex shader 9F3B80D28ED167A9: (x, y) x c16.xy + c[number].xy, the copy
// read at (u, v) x c16.xy + c16.zw; its pixel shader DFE83B062BA63F7F: the copy as it is; blend source alpha, one less
// source alpha: the copy's alpha, the mask, says how much shows. So the picture shimmers where those quads lie (over
// fires, the tank's exhaust and gun). Natively the mask quads go into ngl_vk's heat mask (NGL_VK_BLEND_HEAT_MASK) and
// the game's own strip with its own constants, read when its draw returns, into ngl_vk_set_screen_warp. The bullet
// tracers add to the same mask (NGL_VK_BLEND_HEAT_MASK_ADD; namespace plain_mesh). Off: the mask quads left out
// (cod3_debug_ngl_side_effect_mask) and no shimmer, as before.
REXCVAR_DEFINE_BOOL(cod3_native_heat_haze, true, "cod3/Display",
                    "With cod3_native_vulkan and cod3_native_effect_layer, draw the game's heat haze (the shimmer over "
                    "fires, engines and gun barrels) as the game does; off: no shimmer")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42j: how the soft effects (smoke, dust) fade where the scene is just behind them. The
// game's soft vertex shader (AACFBC52742E4628) hands the pixel shader (8356D96B00DE9DED) the corner's own depth z / w
// (its o0.z) beside the fade's scale (o0.w), and the pixel shader fades by saturate((the scene's depth - that) x the
// scale): the quad's depth is blended from its corners, not the pixel's own. Across a quad that isn't square to the
// view the two differ (the blend leans toward the near corners), and natively such smoke and dust lying along the
// ground faded out where the game's stays (St-Bert's street haze). 2: the corners' blend, as the game; 1: each
// pixel's depth (as before rn42j); 0: not faded.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_effect_soft, 2, "cod3/Debug",
                     "With cod3_native_vulkan, how smoke and dust fade near what's behind them: 2 by the depth blended "
                     "from each quad's corners, as the game's shaders do; 1 by each pixel's own depth; 0 not at all")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn44h: the frame the host draw traces start at (rn42i, rn44a: three traces, 150 frames
// apart, each from the first effect draw into the quarter-size target), to trace a frame with the tank in the dust
REXCVAR_DEFINE_INT32(cod3_debug_host_draws_trace_from, 1800, "cod3/Debug",
                     "With cod3_debug_host_draws and cod3_debug_ngl_side: the frame the first of the three effect-pass "
                     "traces starts at (the others 150 and 300 frames later)");
// [rexglue-native] 2026-11-10 rn44n: how far along the view the models and the effects' quads are, on the saved
// pictures' frames. rn44m: with whole lists the game still shows the dark tank by St-Bert's barn clear in front of the
// dust, and the native picture has the dust over it, with the effect layer and without. The same flushes, the same
// cameras: is the dust nearer than the tank's hull, or behind it and drawn all the same? From this frame for 450
// frames, in the part of the screen the tank is in (x 0.3 to 1, y -0.6 to 0.6 of ngl_vk's -1..1): each model draw's
// origin (LogModelReach) and each effect flush's quads (EffectDraws), with their distances and depths. 0: none.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_reach_from, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side: from this frame for 450 frames, the saved pictures' frames log how far "
                     "along the view the models and the effects' quads at the right of the screen are (0: none; a check)");
// [rexglue-native] 2026-11-10 rn44b: the game's half-size effect target. It draws its smoke, dust and fire (every
// effect flush but the alpha-only ones) into a 640 x 360 target (surface 0A000280) whose depth it fills from the
// picture's depth at every second pixel (PS 2BE9B766ED8C769E, one fetch), resolves that to 055D2000 and blends it back
// over the picture with PS 8E6F505DEE7CDF9E (rn42i, rn44a's traces). ngl_vk does the same for draws marked
// effect_layer (ngl_vk.h); off: straight into the picture at full size, as before (crisper than the game's).
REXCVAR_DEFINE_BOOL(cod3_native_effect_layer, true, "cod3/Display",
                    "With cod3_native_vulkan, smoke, dust and fire are drawn at half size and blended back with the "
                    "game's own filter, as the game draws them; off: at full size (sharper than the game's)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn44t: the lit smoke (KeepEffectDraw's "the LIT flushes"): the game's third effect vertex
// shader adds the sun on each corner's normal to the corner's color; off: that smoke in its own dark color, as before.
REXCVAR_DEFINE_BOOL(cod3_native_effect_light, true, "cod3/Display",
                    "With cod3_native_vulkan, the smoke the game lights by the sun (the burning tanks' and houses') "
                    "takes that light, as the game draws it; off: unlit (darker than the game's)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn45d: the sky's glow (Glow, ngl_vk_set_glow): each frame after its tint the game shrinks
// the picture's sky to 256 x 256, blurs it and adds it over the picture, so the sky bleeds light over the roofs and
// trees before it; off: no glow, as before (Saint-Lo's sky a fifth darker than the game's).
REXCVAR_DEFINE_BOOL(cod3_native_glow, true, "cod3/Display",
                    "With cod3_native_vulkan, the sky glows over what stands before it, as the game draws it; off: "
                    "no glow (the sky darker than the game's)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-render] 2026-11-11 rn48e (from rexglue-native-mp): the walls' decals (cdDecal nodes: signs, posters,
// stains; cod3mp's rouen has 4), drawn over their walls as the game draws them; off: left out, as before.
REXCVAR_DEFINE_BOOL(cod3_native_decals, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the walls' decals (signs, posters, stains) over their walls, as "
                    "the game does; off: left out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper impactmark] 2026-12-07 (IMPACTMARK.md; first drafted 2026-11-25 by thread2's
// impacts helper, rebased by the WaW thread's helper 12-01): the bullet impact marks (cdDynamicDecal). The game keeps
// them in a manager (0x82A2ACFC) of buckets, one per mark texture; Bullet_Fire_Extended (0x82565400) adds one with
// 0x82428F70 / 0x82422DA8 (150 marks of 0x60 bytes a bucket, the world's light at the mark baked into its color when
// made), 0x82416BB8 ages them each frame in seconds (Com_ModifyMsec x 0.001: 60 s, 120 s for the long kind, then 0.1
// a second off the fade until gone; 0 while paused), and each view's scene build (0x82430210 -> 0x82429198) calls the
// submit 0x82423368 per bucket: it culls the marks against the view, builds a scratch mesh of this frame (0x820D2A00,
// 0x8214D270: a strip of four corners a mark: position, u, v, D3DCOLOR) and hands it to nglListAddMesh (0x8214D140)
// with the bucket's cdDynamicDecal material. That class's AddNode (campaign 0x820D68A0: node vtable 0x82001EF8, Render
// 0x820D6928) puts the node in the scene's +0x344 list (count +0x348), which TakeList reads; OldClassOf didn't know
// the Render, so the nodes were counted and never drawn. On: drawn from this frame's corners; off: left out, as before
// (the A/B switch).
// [clock-effects-audit] 2026-12-22: on by default. The switch had stayed off because the helper's proof rows were
// never run, so no bullet left a mark in the campaign or in multiplayer (found by the split screen audit: the lists
// held up to 217 mark nodes in 217 frames, none drawn). Proof rows: results/clock-effects-audit-1221/proof/looks and
// proof/looks-campaign (1 to 4 players on one screen and the campaign, at 5, 10, 20, 30, 60, 144 fps and uncapped,
// Linux and Windows).
REXCVAR_DEFINE_BOOL(cod3_native_impact_marks, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the bullet impact marks (cdDynamicDecal) over the walls they hit, "
                    "as the game does; off: left out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 (helpers/oldclasses/OLDCLASSES.md): two old material classes the native side
// never drew, because OldClassOf didn't know their Renders (NoteUntakenKind named them). One switch each, for the
// A/B; default off until proven at every cap on Linux and Windows. One setting for the whole screen (not per player):
// it says whether a class is drawn at all, and each player's view draws its own scene's nodes with its own camera.
//   cdSimpleUVAnim (the tanks' treads and drive gears, 96 materials in 11 levels): cdSimple's draw with the
//     texture coordinates moved by the object's own offset (the game's per-frame tread scroll), no fog, the game's
//     alpha test and its sampler address mode.
//   cdPropeller (the planes' propeller discs, 14 materials in 9 levels): cdSimple's lights, the texture turned about
//     its center by the material's speed x the world scene time, blended by alpha in the blended list, no fog.
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10: both default ON now: lit by the exact light upload
// (oldclasses::SimpleLitCorners: 0x82150498 from the draw's own scene's light set, the vertex shader's sum per corner
// in its order, the pixel shader saturate(t x o1) through ngl_vk.h color_twice), no longer by rn66a's approximation.
// What can't be made exactly ("fullbright" 1, a primitive type remade by primtypes, unreadable light data, an ngl_vk
// without color_twice) is left out and counted, never drawn another way.
REXCVAR_DEFINE_BOOL(cod3_native_uv_anim, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the tanks' treads and gears (cdSimpleUVAnim) moving and lit as the "
                    "game does; off: left out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_propellers, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the planes' spinning propeller discs (cdPropeller) lit as the game "
                    "does; off: left out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10 (OLDCLASSES.md, Batch 10 item 1e): cdSimple (Render
// 0x820E0AB8; cod3mp 0x820F2B50) as its Render draws it: lit by the exact light upload (c4-c11), fogged by its own
// fog registers (0x82157470's c12 / c13 and c16 = the scene's fog color, from the draw's own scene) through ngl_vk.h
// simple_fog (its pixel shader 0x8200B000), its alpha test (GREATER 128) and its cull (material +0x14). One setting for
// the whole screen: every player's view draws its own scene's nodes with its own lights, eye and fog. A node whose
// draw can't be made exactly (the vertex-colored shader 0x8200ADD0 (node +24 byte 1: the console's unorm fetch of the
// color isn't reproduced bit for bit), "fullbright" 1, a primitive type remade by primtypes, unreadable light or fog)
// keeps the earlier way (rn66a), counted. Off: every cdSimple node the earlier way (for comparison).
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12 (OLDCLASSES.md, Batch 12 item 2): the vertex-colored shader 0x8200ADD0 (its
// D3DCOLOR read as byte / 255), "fullbright" 1 (its pixel shader 0x8200B0C8 is 0x8200B000 with o1 = 1) and the
// primtypes shapes (an old class's corners are the mesh's) are made exactly too, so the earlier way is retired for
// cdSimple: with this on, a node that still can't be made (unreadable light, fog or corners, an unknown shader byte, a
// color that isn't a D3DCOLOR) is left out, counted, never drawn the approximate way. Off: as before.
// [clock-effects-audit] 2026-12-22: the old material classes' readers can read their fields (class FieldEnd, below).
// Off: as before this date, every one of those reads is refused, so the simple models, the world's moving lights, the
// flags, the water's second texture, the tire tracks and the bullet marks' lights are left out (the A/B switch).
REXCVAR_DEFINE_BOOL(cod3_native_field_ends, true, "cod3/Display",
                    "With cod3_native_vulkan, draw what the old material classes read field by field: the simple "
                    "models, the world's moving lights, flags, the water's second layer, tire tracks and the bullet "
                    "marks' lights; off: left out, as before (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_simple_exact, true, "cod3/Display",
                    "With cod3_native_vulkan, light and fog the simple models (cdSimple) exactly as the game's shaders "
                    "do; off: the earlier approximate lighting (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 2 (helpers/oldclasses/OLDCLASSES.md): three more of the game's own draws, one
// switch each for the A/B, default off until proven at every cap on Linux and Windows. One setting for the whole
// screen: each player's view draws its own scene's nodes with its own camera, and the dynamic lights are each view's
// own light list (the game's 0x82150F18 for that view's scene), so split screen is per player as the game's.
//   cod3_native_world_dynamic_lights: cdWorld's dynamic-light passes (0x820E6070; cod3mp 0x820F80B0): up to four
//     lights near a world surface (muzzle flashes, explosions) added over it with the "dynamiclight" falloff texture,
//     two lights a pass, as the game's vertex and pixel shaders compute them (ngl_vk's pair_sum).
//   cod3_native_prelit: cdSimplePrelit (0x820E0160; cod3mp 0x820F21F8): the texture times the corners' own color,
//     alpha-tested, unfogged.
//   cod3_native_backgrounds: cdBackground (0x820E6C58; cod3mp 0x820F8C98): the same shaders, its own test and no cull.
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: re-checked (OLDCLASSES.md, Batch 8 item 3) and
// default ON: drawn as the game draws it, with only the limits every native class has (the sampler's filter, the
// world x view-projection product's last bits) and, for blended passes taken from the opaque list, a surface the game
// draws after it lying exactly on it. Off stays for comparison.
REXCVAR_DEFINE_BOOL(cod3_native_world_dynamic_lights, true, "cod3/Display",
                    "With cod3_native_vulkan, add the dynamic lights (muzzle flashes, explosions) onto the world's "
                    "surfaces as the game does (cdWorld's light passes); off: left out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: re-checked (OLDCLASSES.md, Batch 8 item 3) and
// default ON: drawn as the game draws it, with only the limits every native class has (the sampler's filter, the
// world x view-projection product's last bits) and, for blended passes taken from the opaque list, a surface the game
// draws after it lying exactly on it. Off stays for comparison.
REXCVAR_DEFINE_BOOL(cod3_native_prelit, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the prelit models (cdSimplePrelit) as the game does; off: left "
                    "out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: re-checked (OLDCLASSES.md, Batch 8 item 3) and
// default ON: drawn as the game draws it, with only the limits every native class has (the sampler's filter, the
// world x view-projection product's last bits) and, for blended passes taken from the opaque list, a surface the game
// draws after it lying exactly on it. Off stays for comparison.
REXCVAR_DEFINE_BOOL(cod3_native_backgrounds, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the background models (cdBackground) as the game does; off: left "
                    "out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4 (helpers/oldclasses/OLDCLASSES.md): cdWorldBlend
// (0x820E4B80; cod3mp 0x820F6BC0), the world's blended surfaces: two textures mixed by the corners' alpha, times
// their color, times a third (when the material has one and "fullbright" is off), unfogged; and its dynamic-light
// passes when cod3_native_world_dynamic_lights is on too. One setting for the whole screen: each player's view draws
// its own scene's nodes with its own camera and its own light list, as the game.
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: re-checked (OLDCLASSES.md, Batch 8 item 3) and
// default ON: drawn as the game draws it, with only the limits every native class has (the sampler's filter, the
// world x view-projection product's last bits) and, for blended passes taken from the opaque list, a surface the game
// draws after it lying exactly on it. Off stays for comparison.
REXCVAR_DEFINE_BOOL(cod3_native_world_blend, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the world's blended surfaces (cdWorldBlend) as the game does; off: "
                    "left out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5 (helpers/oldclasses/OLDCLASSES.md): cdWheelMark
// (0x820D4F70; cod3mp 0x820E7118), the vehicles' tire tracks: a ring of corners drawn as one strip, or two where the
// ring wraps, multiplying what's behind (ZERO / SRC_COLOR), faded along the ring, unfogged. One setting for the
// whole screen: each player's view's scene holds its own node, drawn with that view's own camera, as the game.
// Batch 6: on by default (native rendering is the product); its draw order is the game's (TakeScene); off: left out,
// for comparison only.
REXCVAR_DEFINE_BOOL(cod3_native_wheel_marks, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the tire tracks (cdWheelMark) as the game does; off: left out (for "
                    "comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7 (helpers/oldclasses/OLDCLASSES.md, Batch 7): cdWater
// (0x820E25B8; cod3mp 0x820F45F8), the lakes, rivers and puddles: one or two textures (t0 x t1), blended by alpha,
// alpha test GREATER 0, cull 2, unfogged. One setting for the whole screen; each view's scene draws its own nodes
// with its own camera and its own scene's time. Off: left out (for comparison).
REXCVAR_DEFINE_BOOL(cod3_native_water, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the water surfaces (cdWater); off: left out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11 (OLDCLASSES.md, Batch 11): in a scene with a
// cdWater node, the water and every node the game draws after it go after the first half's other draws, in the game's
// order (ngl_vk.h tail_draw), so what lies under the water is hidden by it as on the console. One setting for the
// whole screen (each view's scene decides for itself). Off: as batch 8 (those nodes come before the water, counted).
REXCVAR_DEFINE_BOOL(cod3_native_water_tail, true, "cod3/Display",
                    "With cod3_native_water, draw what the game draws after the water after it, so the water hides "
                    "what lies under it as in the game; off: as before (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 12 (OLDCLASSES.md, Batch 12 item 1): cdFlag (Render 0x820D8380), the flags on
// their poles, waving as the game's vertex shader 0x82005AC8 bends them (per corner on the CPU, from the Render's own
// constants: oldclasses::FlagConstantsOf, FlagCorners), shaded by its shade term, alpha-tested GEQUAL 128, the
// material's cull, unfogged. One setting for the whole screen: every player's view draws its own scene's flags with
// its own scene's time and camera. Data that can't be read leaves a flag out, counted, never drawn another way.
// cod3mp's flags are drawn by the same code since 2026-12-22 ([clock-effects-audit]: oldclasses::FlagProgram). Off:
// left out, as before (for comparison).
REXCVAR_DEFINE_BOOL(cod3_native_flags, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the flags (cdFlag) waving as the game does; off: left out (for "
                    "comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [clock-effects-audit] 2026-12-22: bullet tracers, lit polygons, and lights' squares and beams (namespace plain_mesh
// says how they are drawn and why they were missing), in every player's view. Off: left out, as before.
REXCVAR_DEFINE_BOOL(cod3_native_plain_meshes, true, "cod3/Display",
                    "With cod3_native_vulkan, draw bullet tracers, light beams and the game's lit polygons; off: left "
                    "out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9 (OLDCLASSES.md, Batch 9): cdSimpleAlpha (Render
// 0x820D5CB8; cod3mp 0x820E7DE0) and cdAirplaneMetal (Render 0x820DEEC8; cod3mp 0x820F0F60), lit by the exact CPU
// copy of the game's light upload (0x82150498 and what it calls) from the draw's own scene's light set, each corner's
// vertex shader sum made in the shader's order. One setting each for the whole screen: every player's view draws its
// own scene's nodes with its own lights, camera and eye. What can't be made exactly (an animated SimpleAlpha color,
// "fullbright" 1, a list drawn untested, more than 16 active lights) is left out and counted, never drawn otherwise.
// Off: left out (for comparison).
REXCVAR_DEFINE_BOOL(cod3_native_simple_alpha, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the alpha models (cdSimpleAlpha) as the game does; off: left out "
                    "(for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_airplane_metal, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the aircraft metal (cdAirplaneMetal) as the game does; off: left "
                    "out (for comparison)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// Batch 7: how cdWater's first texture scrolls. Its vertex shader adds c6.xy, which its Render never writes (it puts
// its own scroll in c4, then the fog upload overwrites c4): on the console the scroll is whatever c6 the draw before
// it left, which jumps with what the scene holds and the draw order. "intended" (the default): the Render's own c4
// scroll, (frac(material +0x18 x t), frac(material +0x1C x t)), t the draw's scene time (SceneWindTime), each view
// its own. "console": the console's leftover c6, which native can't know at the draw: water left out and counted.
REXCVAR_DEFINE_STRING(cod3_native_water_scroll, "intended", "cod3/Display",
                      "cdWater's scroll: intended (the scroll its Render computes, the default) or console (the "
                      "register the console's shader reads, left over from another draw: not knowable natively, so "
                      "the water is left out)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper impactmark] 2026-12-07 (debug): how the impact marks are drawn: 0 as the game (the
// texture times the corners' color plus the vertex shader's four nearby point lights, blended by alpha, red, green
// and blue only); 1 plainly blended (NGL_VK_BLEND_ALPHA, all four channels); 2 without the four point lights (the
// corners' baked color alone, an A/B of the lights); 3 a flat magenta, to find them
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_impact_marks, 0, "cod3/Debug",
                     "With cod3_native_impact_marks, how the marks are drawn: 0 as the game, 1 plainly blended, 2 "
                     "without their four point lights, 3 flat magenta (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-16] Saint-Lo's missing objects (owner 11-14 13:57 and 11-15 19:12: the papers on the crate by the
// car, the barbed wire on the hedges and fences). The game's scene render (0x8214F770) draws a fourth list of each
// scene, +0x34C (its count +0x350), after the opaque and far lists and before the blended one, with a depth bias
// (DepthBias / SlopeScaleDepthBias, in effect at its draws: PA_SU_SC_MODE_CNTL's polygon offset on, scale 8, offset
// 0.0001) and red, green and blue only; the generic node maker (0x82145088) puts there every surface whose material has
// flag 1 at +0x10 (lies on another surface). Its ZWriteEnable 0 is not what the GPU gets: each pass's compiled register
// writes come after it (host draws, s21/s22: depth control 0x766, z write on, with ONE / ZERO for the opaque ones; 0x762
// with SRC_ALPHA / 1-SRC_ALPHA for the blended ones). The native walk read only +0x334, +0x338 and +0x344. On: that
// list's surfaces drawn natively after the opaque ones, pulled toward the eye, each blended and writing depth as its
// pass does (ngl_vk's NGL_VK_BLEND_DECAL, _ALPHA and _DEPTH); off: left out, as before.
REXCVAR_DEFINE_BOOL(cod3_native_decal_list, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the surfaces the game keeps in each scene's decal list (Saint-Lo's "
                    "papers and barbed wire, ...) after the opaque ones, pulled toward the eye, blended and writing "
                    "depth as each one's pass does in the game; off: left out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 2026-11-24] p47fog: the game's scene render (0x8214F770) runs its fog pass (callback +0x308,
// a full-screen pass over the depth, pixel shader 1EDE11881875F2A7) after the opaque, far and decal lists and before
// the blended list (+0x338), so the blended list's surfaces are never fogged: Saint-Lo's P-47s in the fly-over
// (frames 1260-1380) are drawn dark by the game, and their shaders (E470EE60FDF3D47D, 705528190F584F97,
// A0DACE8D1D762B5E, FC767C09DBD34C2A) hold no fog constants. Native fogged each one per draw and made them pale.
REXCVAR_DEFINE_BOOL(cod3_native_fog_like_game, true, "cod3/Display",
                    "With cod3_native_vulkan, leave the scene fog off the surfaces of each scene's blended list, as "
                    "the game draws that list after its fog pass; off: every surface fogged, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-16] (debug, off by default) the decal list's look against the game's (the hedge-top coils and the fence strands
// came out darker than the game's, 23:05): 0 as the surface's own path draws it; 1 lightmapped without the world's
// light (the lightmap doubled); 2 unlit (the color map alone)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_decal_light, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_native_decal_list, how the decal list's surfaces are lit: 0 as "
                     "the world's for the cut-out ones (default), 1 the lightmap without the world's light, 2 unlit, 3 "
                     "as their own path (before 2026-11-17), 4 the world's light for the blended ones too, 5 the "
                     "blended ones by the lightmap alone, 6 the cut-out ones left in the opaque pass")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] (debug, 0 off) the decal list's world-lit surfaces' light scaled by N percent (the coils' brightness against
// the game's, for the look only)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_decal_bright, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_native_decal_list, the decal list's world-lit surfaces' light "
                     "times N percent (0: off; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] (debug) the decal list's depth bias: 0 the game's (DepthBias 0x825B30BC, SlopeScaleDepthBias 0x825B30B8),
// turned for native's depth (near 0); 1 the fixed -1 / 0 of before (s12d); 2 the game's as read (a check)
// [rexglue-native stlo 2026-11-17] patch17: 0 now as the game's picture has it (decaldepth: the constant part a share of the depth, by the
// projection); 3 the constant part as one fixed step of native's depth, as landed at 09:12 (a check)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_decal_bias, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_native_decal_list, the decal list's depth bias: 0 the game's, "
                     "turned for native's depth (default); 1 the fixed -1 and 0 of before; 2 the game's as read; 3 the "
                     "game's constant part as a fixed step of native's depth (as on 2026-11-17 09:12)")
    .range(0, 3)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] (debug) the decal list's own pixels in each saved frame
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_decal_shot, false, "cod3/Debug",
                    "With cod3_debug_ngl_side_shots, each saved frame is drawn once more after it without the scenes' "
                    "decal lists (ngl-side-<frame>-nodecal.ppm): the pixels that differ are theirs (the extra draw "
                    "disturbs the afterimage and the echo of the -nodecal frame and the next frame)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] (debug) the decal list's maps watched in the host-draw log
// [rexglue-native stlo 2026-11-17] patch16: the game's pixel centers. The game rasterizes with Direct3D 9's rule, a pixel's center at
// whole coordinates; Vulkan's is half a pixel in, so on the same clip coordinates native's picture lay about half a game
// pixel up and to the left of the game's (s23, phase correlation of whole frames: The Mace -0.51 -0.51, Saint-Lo -0.31
// -0.16 pixels), and a line one pixel wide, as The Mace's telephone wires (the decal list's blackish_c), fell a row off
// the game's. Each mesh draw's clip space is moved half a game pixel (of its 1280 x 720) right and down as ngl_vk gets it.
// 0: so (default); 1: as before (a check).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_pixel_center, 0, "cod3/Debug",
                     "With cod3_native_vulkan, the mesh draws' pixel centers: 0 the game's (half a pixel right and down "
                     "of Vulkan's, default); 1 as before (a check)")
    .range(0, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 2026-11-24] The game may draw its world with clipping disabled (PA_CL_CLIP_CNTL bit 16), and
// the SDK then clamps a corner past the far plane to the far plane instead of cutting it off (its Vulkan pipelines'
// depthClampEnable). Native clips at the far plane (ngl_vk has no depth clamp), so models wholly past it, such as
// Saint-Lo's P-47s about 9,000 units out against r_zfar 8192, are not seen. On: a lit model (no lightmap, not the gun's
// scene, not the decal list) whose origin lies past its camera's far plane is drawn at the far plane (z = w), as the
// sky is; off: clipped, as before. Off until a host-draw log shows the game's world draws carry CLIP_DISABLE.
REXCVAR_DEFINE_BOOL(cod3_native_far_clamp, false, "cod3/Display",
                    "With cod3_native_vulkan, models wholly past the far plane are drawn at the far plane (as the "
                    "game's picture keeps them when it draws without clipping); off: cut off, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 audit C11 (texaddr below): the mesh draws' textures read past their edges as the game's own
// sampler states say; read every frame. On by default: the state text is what the game's GPU is given (c11 g1: the
// clamp fields of its fetch constants at its draws agree for every texture the census names), Direct3D's WRAP, CLAMP
// and BORDER are Vulkan's REPEAT, CLAMP_TO_EDGE and CLAMP_TO_BORDER (transparent black) texel for texel, and c11's
// A/B and 14-level sweep (on) ran rc 0 with 0 crash lines and no error lines but the test PC's missing sound device,
// the same as off (PROOF-C11.md). Off: as before.
// [rexglue-native thread2] 2026-12-01 weapon-p1 (helpers/weapon/WEAPON.md): the gun's flicker and blur. The first
// three are PROOF switches for same-moment A/B pairs, removed at landing with the code they keep (weapon-p1/README.md
// gives the landing diff without them); the probe is a debug tool.
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_loose_positions, false, "cod3/Debug",
                    "Proof (weapon-p1): with cod3_native_vulkan, the meshes, grass and camo drawn by vertex shaders "
                    "without invariant positions, as before weapon-p1 (a second pass over the same corners may then "
                    "get other depth bits); off (the default): invariant")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 tr8 PROOF (flicker1130/PATTERNS.md P13b F1-F3, H6; removed at landing):
// grass.vert's three multiplies after an IEEE rsq/rcp as the game's Xenos multiply (zero times anything is zero) or
// as before
// [rexglue-native thread2] 2026-12-01 tr8 debug lanes (namespace tr8 below; all off by default)
REXCVAR_DEFINE_INT32(cod3_debug_aba, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_debug_ngl_side_flicker (its line budget): the A-B-A detector "
                     "(every draw and grass patch by a stable identity and its view's rectangle; one-frame changes of "
                     "presence, light, LOD, look and coverage, with the frame's updates and time on screen); its whole "
                     "log's counts every this many judged frames (0, the default: off)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_dual_light, false, "cod3/Debug",
                    "With cod3_native_vulkan: each lit model's light also made the other way (cod3_ngl_model_light's "
                    "other path) at the same take, and the draws whose light differs counted (static, moving, entering "
                    "the view, by view) every 1800 frames; nothing drawn changes (debug, off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 P16 (owner-video/P16-SWEEP.md section 9): the shared slots' debug lane
// (slot_trace.h) and the root change's proof switch
REXCVAR_DEFINE_BOOL(cod3_debug_shared_slots, false, "cod3/Debug",
                    "Log once a second, for each slot one value used to serve every split-screen view or list in (the "
                    "scene view, the menus' blur arm, the post effects' words, the film time, the heat haze strip, the "
                    "motion blur inset, a lent dvar), per view: writes, reads, reads with nothing written for the view, "
                    "of another list, on another thread (debug, off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_p16_old, false, "cod3/Debug",
                    "Proof switch for the same-moment A/B of the P16 root change: true = as before (the menus' blur arm "
                    "taken by whichever render job comes first, one post-effect record for every view, the native "
                    "frame reading the game's live words, the 2-frame holds); false = each list's own values")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_n1_census, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_debug_ngl_side_normals: the N1 census (lit draws whose "
                     "corners have no normal: no NORMAL element, a type not read, or left out by the length check; "
                     "their vertex shader; draws without perspective's eye way), totals every this many frames (0, "
                     "the default: off; meshes made while it is on are counted, so set it at start)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 tr8 PROOF (C1-cube, WEAPON.md #19; removed at landing with whichever form wins)
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_level_cube, false, "cod3/Debug",
                    "Proof (tr8, C1-cube): with cod3_native_vulkan, a gun pass whose material names no cube (the M1 "
                    "Garand's) takes the level's gun cube (the first a gun part named since the level loaded, the "
                    "same for the whole level); off (the default): the last cube another draw named, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_grass_plain_multiply, false, "cod3/Debug",
                    "Proof (tr8, P13b F1-F3): with cod3_native_vulkan, the grass's shader multiplies by its inverse "
                    "square roots and reciprocal as plain IEEE products, as before tr8 (0 times infinity is NaN); off "
                    "(the default): as the Xbox 360's shader does (zero times anything is zero)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_camo_bias, false, "cod3/Debug",
                    "Proof (weapon-p1): with cod3_native_vulkan, the camo pass pulled one depth step toward the eye, "
                    "as before weapon-p1; off (the default): at its gun's own depth")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_foliage_kill, true, "cod3/Debug",
                    "Proof (weapon-p1, FOLIAGE.md F4b): with cod3_native_vulkan, the foliage shader's cut-outs kept "
                    "where the texture's alpha is 128/255 or more, as its kill (alpha - 0.501961 < 0) keeps them, in "
                    "the picture and the sun's shadow; off: above 128/255, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_shadow_addressing, true, "cod3/Debug",
                    "Proof (weapon-p1, FOLIAGE.md F4c): with cod3_native_vulkan, the sun's shadow casters read their "
                    "texture with its own address mode and filter, as the picture does; off: always wrapped")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_weapon_game_filters, true, "cod3/Debug",
                    "Proof (weapon-p1): with cod3_native_vulkan, each model's and the world's textures filtered as "
                    "the game's own sampler states say (MipFilter Point: the nearest level; MinFilter Anisotropic: "
                    "its MaxAnisotropy, raised to the Anisotropic filtering setting, followed live); off: every "
                    "texture trilinear with the setting read at the start, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// Debug: the one-pixel depth probe (WEAPON.md 1.3). Every mesh, MSAA and camo fragment at one target pixel, with its
// depth bits, logged for this many frames ("weapon zprobe" lines, a summary per frame and one for the run); 0: off.
REXCVAR_DEFINE_INT32(cod3_debug_weapon_zprobe, 0, "cod3/Debug",
                     "With cod3_native_vulkan: log every fragment at one target pixel (cod3_debug_weapon_zprobe_x, "
                     "_y) for this many frames, each pass's depth bits, to measure the gun's depth gaps and "
                     "cross-pass differences; 0: off")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_weapon_zprobe_x, -1, "cod3/Debug",
                     "The depth probe's pixel, x in target pixels; -1: 62% across (the gun's receiver in 1P)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_weapon_zprobe_y, -1, "cod3/Debug",
                     "The depth probe's pixel, y in target pixels; -1: 78% down (the gun's receiver in 1P)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_texture_address, true, "cod3/Display",
                    "With cod3_native_vulkan, each model's and the world's textures are read past their edges as the "
                    "game's own sampler states say: a repeating texture's edge blended with its other side, and the "
                    "textures the game clamps or borders (the vehicles' wheels, the P-47's propeller) held at or cut "
                    "at their edge; off: clamped at the edge and repeated past it, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 proven1128: five native-only corrections, each with its proof in
// proven1128's PROOF.md (this chat's work notes) and each exactly as before when off. None reads a clock or counts
// frames: what each draws depends only on where the camera is and what it looks at, so it is the same at any rate.
// (1) The sun's shadow map (one native map, kShadowWidth wide) ended at full strength at its edge, and sat 1200 units
// ahead of the camera, so turning the camera added and took away shadows 340 to 2740 units out. On: faded to nothing
// over the map's outer 10% (by the map's own coordinates) and centered kShadowAheadFaded (358.4) ahead, so every
// place within 1024 units of the camera (the game's own widest cascade) is shadowed whichever way it looks.
REXCVAR_DEFINE_BOOL(cod3_native_shadow_edge_fade, true, "cod3/Display",
                    "With cod3_native_vulkan, the sun's shadow fades out at the edge of its map, and the map is "
                    "centered near the camera; off: it ends sharply 1200 units ahead, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// (2) Everything is cut at the far plane (r_zfar, 8192 or the level's), where The Mace's fog is only 41%: things past
// it vanish at 59% of their contrast as the camera moves. On: the world's draws dissolve over the last 15% of the view
// depth before it, by a fixed 4 x 4 pattern of the screen's pixels, so nothing is left at the far plane itself.
REXCVAR_DEFINE_BOOL(cod3_native_far_fade, true, "cod3/Display",
                    "With cod3_native_vulkan, the world dissolves over the last 15% of the view distance instead of "
                    "being cut off at the far plane; off: cut off, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-08 drawdist (owner 12-08 00:13: "allow for the user to increase the draw
// distance. Make sure this doesn't cause any script triggers or mal-formed memory"; work notes: thread2
// helpers/drawdist/DRAWDIST.md). Native drawing only: the native camera's far plane (the depth column SceneCamera,
// rebase::Note and WorldDepthOf make of the game's projection) is moved from the game's far plane F (r_zfar, set by
// the level scripts) out to scale x F, and the lit models (soldiers, vehicles, aircraft, props: not the lightmapped
// world) dissolve before that far plane instead of before F. Nothing the game reads changes: no dvar, no cull plane,
// no list. What the game hands over is the same list of draws at every setting (the game's own cull, which marks
// what it draws for its animation detail and on-screen checks, still runs at F), so no list or pool holds more; the
// lit models the game already sends past F (P-47s, far vehicles and players) are drawn out to scale x F instead of
// being cut at F. The world itself still ends at F (the game sends no world past it), and keeps its far fade there
// exactly as before. The level's fog is the game's at every setting. "100": exactly as before.
// [rexglue-native thread2] 2026-12-08 drawdist part 2 (owner decision, DECISIONS-2026-12-08.md line 25: "Per player:
// everyone picks their own"): this is player 1's, and the whole screen's when one player has it; cod3mp's
// split-screen players 2 to 4 have their own below (as cod3_fov_p2 .. _p4). Each view's camera, model fade and
// effects take its own player's (drawdist::For, by the view's part of the picture; ngl_vk's model fade by quarter).
REXCVAR_DEFINE_STRING(cod3_native_draw_distance, "100", "cod3/Display",
                      "With cod3_native_vulkan, how far soldiers, vehicles and other models are drawn, in percent "
                      "of the level's own distance: 100 = the game's (default), 150, 200, 300 or 400. The world and "
                      "the fog stay the game's; the game itself is not changed. Split screen: player 1's, and "
                      "players 2 to 4's unless they have their own")
    .allowed({"100", "150", "200", "300", "400"})
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#if defined(COD3_MP)
// [rexglue-native thread2] 2026-12-08 drawdist part 2: split-screen players 2 to 4's own (empty, the default: player
// 1's cod3_native_draw_distance, as cod3_fov_p2 .. _p4's -1 and cod3_glyph_style_p2 .. _p4's empty). Read once a frame
// with it (drawdist::Latch).
#define COD3_DRAW_DISTANCE_OF_PLAYER(n)                                                                           \
  REXCVAR_DEFINE_STRING(cod3_native_draw_distance_p##n, "", "cod3/Display",                                       \
                        "Split screen: player " #n "'s own draw distance (100, 150, 200, 300 or 400, as "        \
                        "cod3_native_draw_distance); empty = player 1's")                                        \
      .allowed({"", "100", "150", "200", "300", "400"})                                                           \
      .lifecycle(rex::cvar::Lifecycle::kHotReload)
COD3_DRAW_DISTANCE_OF_PLAYER(2);
COD3_DRAW_DISTANCE_OF_PLAYER(3);
COD3_DRAW_DISTANCE_OF_PLAYER(4);
#undef COD3_DRAW_DISTANCE_OF_PLAYER
#endif
// [rexglue-native thread2] 2026-12-08 drawdist part 2 (proof switch, debug): a line each time a view's native far
// plane changes (its player, layout, scale, the game's far plane and the native one), at most kMostViewLines a run.
REXCVAR_DEFINE_BOOL(cod3_debug_draw_distance, false, "cod3/Debug",
                    "Log each split-screen view's native far plane (player, layout, scale) when it changes")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// (3) With MSAA the terrain's second layer (its corners' blend of a second texture) was tested against one sample of
// the first layer's depth at the pixel's center, so it showed or not by the slope of the ground. On: drawn inside the
// multisampled first half right after the first layer, so each sample meets its own first layer's depth.
REXCVAR_DEFINE_BOOL(cod3_native_msaa_layers, true, "cod3/Display",
                    "With cod3_native_vulkan and MSAA, the terrain's blended second layer is drawn sample by sample "
                    "with its first; off: after the multisampled half, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// (4) The 3D's half-pixel move (cod3_debug_ngl_side_pixel_center 0) took a 1280x720 game picture at every size, so at
// 1080p the 3D sat a quarter of a game pixel right and down of the game's, at 1440p half of one; the grass had none.
// On: half of the game's own pixel (the render plan's, as the 2D takes it: quadcenter::GamePixel), the grass too.
REXCVAR_DEFINE_BOOL(cod3_native_pixel_center_game_size, true, "cod3/Display",
                    "With cod3_native_vulkan, the 3D's half-pixel move is half of the game's own pixel at its picture "
                    "size, and the grass takes it too; off: half of a 1280x720 pixel, the grass none, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// (5) The gun's scene keeps the depth range [0, 0.02]; the world kept all of [0, 1], so world pixels nearer than
// 6.12 units shared the gun's range (drawn over the gun, and kept sharp and untinted as the gun is). On: the world's
// draws go through a viewport whose depth starts at 0.02 (ngl_vk_set_world_depth_floor), the clip planes unchanged.
REXCVAR_DEFINE_BOOL(cod3_native_world_band, true, "cod3/Display",
                    "With cod3_native_vulkan, the world's depth starts where the gun's ends, so nothing of the world "
                    "shares the gun's depth; off: as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_proven, false, "cod3/Debug",
                    "With cod3_native_vulkan: proven1128's numbers (shadow edge, far fade, MSAA layers, half pixel, "
                    "world band) once at the start and every 600 frames")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-11-24 rz: the native 3D scene's depth as the game keeps it (reversed: 1 at the near
// plane, 0 at the far; ngl_vk_set_reversed_depth, rz/NGLVK-REVERSED.md). On a 32-bit float depth that is far finer
// away from the eye than the standard 0 near to 1 far (about 128 times at 8,000 units, drafts/DEPTH-AUDIT.md section
// 1). With it on the game's own depth row passes through instead of being turned over (w - z), the world gets
// [0, 1 - kFrontDepth] and the gun's scene [1 - kFrontDepth, 1] (bands that never overlap), and every depth this file
// hands ngl_vk or reads back from it follows (rz2side/PORT.md lists each). Latched once a frame (Dump); a change
// rebuilds ngl_vk's depth pipelines at the next draw (a short hitch). Off: as before, value for value.
// [acct2-bro] 2026-11-28 final4: on by default (rz: off). Proven: tents1128/PROOF.md 1-4 (bounds, every depth
// use, the counter: native 0 wrong at 1/64 and up) and rz-on-popv/PROOF-ADDENDUM.md G (A/B at each cap, 0 errors)
// [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1: proof switch (removed at landing; see WorldShare)
REXCVAR_DEFINE_BOOL(cod3_debug_front_band_old, false, "cod3/Debug",
                    "With cod3_native_reversed_depth, the world's and the gun's depth bands as rz final4 drew them "
                    "(a check); off: fb1's exact bands (the gun's depth far finer)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [world-gaps] 2026-12-22: see kGunInFrontShares
REXCVAR_DEFINE_BOOL(cod3_native_gun_over_near_world, true, "cod3/Display",
                    "With cod3_native_reversed_depth, the first-person gun is in front of everything in the "
                    "world, however near it is; off: what is nearer than 6 units is drawn over the gun")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_reversed_depth, true, "cod3/Display",
                    "With cod3_native_vulkan, the 3D scene's depth as the game keeps it: near 1, far 0, finer at a "
                    "distance; off: as before (near 0, far 1)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 tents1128 lk: cod3_native_light_key (namespace lightkey, before FindKeptLightNow; PROOF.md
// section 5). A model's light is kept by its object's address, and the objects are made anew each frame at addresses
// that come round again, so the light at an address (or the nearest kept within kKeptLightNear, by place) can be
// another model's. On: a kept light is taken only when it was kept for the same model (object +0x80) at exactly the
// same place (+0x30), found in an index by those two that nothing evicts but age; else none, and the draw takes its
// own light set's light (its render parameters', read from the object itself), as when none is kept. Off: as before,
// value for value.
// [acct2-bro] 2026-11-29 fv5 (lk6: the key with _moved and _still below, FOV 130, off and on side by side in two
// lanes under the same load, 11-12 windows of 300 frames each): one-frame lighting changes 466 -> 128 looking
// straight and 527 -> 218 on the slant; with the camera still 1.41/s -> 0.36/s and 2.64/s -> 1.55/s; 0 errors either
// way, the same frame times. Of the lights asked, 78% exact, 18% the same model moved (_moved), 0.1% exact but older
// (_still: 97% of those 16 frames or more), 4% none (where the old rule took another model's light or none at all).
// On by default since then (owner 01:27, the tents' flicker "more when extending FOV or looking at a slight slant").
REXCVAR_DEFINE_BOOL(cod3_native_light_key, true, "cod3/Display",
                    "With cod3_native_vulkan, a model takes a kept light only when it was kept for the same model at "
                    "exactly its place, else its own light set's; off: as before (by address, within 48 units)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 fv3 (FOV 130, cod3_debug_light_key every 300 frames, 7 windows): of ~120,000 lights asked
// a window, the key found exactly ~88,000; of the rest the old rule took the same model's light, moved a little, for
// 9,600-35,600 ("lost"), and another model's for only 1,900-6,700. With the key those moved ones fell to the light
// set's light, which flickers far off: still-camera one-frame lighting changes 0.18/s -> 1.64/s, 45 of the 48 past
// 1500 units (fv3 cntkey130). cod3_native_light_key_moved (on): with the key, a model with no exact light takes the
// one the old rule found when it was kept for the same model within kKeptLightNear, so only another model's light is
// refused, the mix-up the key is for (cod3_debug_light_key counts it: "moved").
REXCVAR_DEFINE_BOOL(cod3_native_light_key_moved, true, "cod3/Display",
                    "With cod3_native_light_key, a model with no light kept at exactly its place takes the one kept "
                    "for the same model where it stood a moment before (within 48 units); off: its light set's")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 fv4 (lk5: the key with _moved, FOV 130 straight and slant, 13 windows of 300 frames each):
// the key's "none" fell from 21% of the lights asked to 4% and "lost" to 0, and one-frame lighting changes overall
// 226 -> 102 and 239 -> 179, but with the camera still they rose (1.00/s -> 1.68/s, 0.18/s -> 1.18/s), all past 1500
// units, each "its own (or by place) -> the light set's (its own too old)": a far model standing still whose last
// light, kept for it at exactly its place, is more than kModelLightFrames old (the game hadn't lit it again yet), so
// the key had none for that frame and the draw took its light set's. The game's own draw keeps a model's light in
// its block until it lights it again. cod3_native_light_key_still (on): with the key, a model at exactly the place
// a light was last kept for it (same model, same place to the bit: the index's newest) takes that light up to
// kExactKeepFrames old, before _moved's; off: only up to kModelLightFrames.
REXCVAR_DEFINE_BOOL(cod3_native_light_key_still, true, "cod3/Display",
                    "With cod3_native_light_key, a model standing exactly where its light was last kept takes that "
                    "light until the game lights it again (up to 300 frames); off: only up to 4 frames old")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 fk2 (the owner's 05:51 ask: the game must draw the same at any frame rate; look for draws
// that change only with it). fk1 (cod3_debug_frame_kinds), Saint-Lo, 100 s a run: the draws lit differently for one
// frame were 664 in frames with two game updates since the list before and 33 in frames with one at a 45 cap (a third
// of its frames have two), 168 and 15 at a 60 cap under load (55-57 fps). A model the game moves fast (the P-47s,
// soldiers on the move) went twice as far between the two lists, past kKeptLightNear (48 units) from where its light
// was kept, so for that frame it took its light set's (a soldier's head 4.2 -> 1.5). The game moves things only in
// its updates, and 48 is the reach of one list to the next at one update a frame. On: a light kept U updates and F
// frames before may lie 48 x (1 + U - F) away when U > F (one more update's reach for each update beyond one a
// frame, at most kMostExtra more), else 48 as before. At one update a frame (U = F: a steady 60, or cod3_server_hz 0)
// nothing changes; below 60 the reach follows the game's time. fk2, off and on at the same moment: lit differently
// for one frame in frames with two or more updates 509 -> 20 at 45, 100 -> 20 at 60, 219 -> 10 at 144 and 150 -> 40
// with no cap (that PC was loaded, so 144 and no cap had them too); the draws gone or new for one frame the same off
// and on. fk4, this file at its defaults: 31 at 45, 0 at 60. FLICKER-FPS-2026-11-29.md. cod3mp counts its host's
// updates the same way (server_step_mp.cpp).
REXCVAR_DEFINE_BOOL(cod3_native_light_reach_updates, true, "cod3/Display",
                    "With cod3_native_light_key, a moving model finds its light kept a list before as far off as the "
                    "game moved it since (by the game's updates, at any frame rate); off: 48 units, one list's reach "
                    "at one update a frame")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 tents1128 lk: (debug, off) the kept lights answered, counted by eye distance (lightkey)
REXCVAR_DEFINE_INT32(cod3_debug_light_key, 0, "cod3/Debug",
                     "With cod3_native_vulkan, every this many frames (0: never) the log counts the kept lights "
                     "answered, by eye distance: whose each was (the same model where it stands, moved, another "
                     "model) and what cod3_native_light_key gives")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 tents1128 eb: cod3_native_effect_share. With cod3_native_reversed_depth the world is drawn
// into [0, WorldShare()] (WorldShare() of the game's own depth, fb1) and the gun's scene above it; the effect
// layer's blend back
// (ngl_vk's effect_back.frag) compares depths as shares of each other (6%): exact between two world depths, 2% off
// between the world and the gun's scene. On: ngl_vk is given the world's share (ngl_vk_set_effect_depth_share) and
// takes the world's depths back to the game's own, so every comparison is the game's. Off: as rz.
// [acct2-bro] 2026-11-28 final4: on by default with reversed depth (A/B'd and counted together). Proven:
// tents1128/PROOF.md 6 (effect_back's exact thresholds) and rz-on-popv/PROOF-ADDENDUM.md G
REXCVAR_DEFINE_BOOL(cod3_native_effect_share, true, "cod3/Display",
                    "With cod3_native_reversed_depth, the effect layer's blend back reads the world's depths as the "
                    "game's own (divided by the world's share of the depth range); off: as they are drawn")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 tents1128 rz: the depth-order count (debug, off; namespace depthorder, before SceneCamera)
REXCVAR_DEFINE_INT32(cod3_debug_depth_order, 0, "cod3/Debug",
                     "With cod3_native_vulkan, every this many frames (0: never) the log counts point pairs 1/1024 "
                     "to 4 units apart along the view (terrain and the nearest model) that the native depth puts in "
                     "the wrong order, by distance, beside the game's own float math and D24FS8 depth")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_decal_watch, false, "cod3/Debug",
                    "With cod3_debug_host_draws: the scenes' decal list color maps (from cod3_debug_ngl_side_watch_from "
                    "on) join the host-draw log's watched textures: the GPU's registers at the game's draws of them")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 drawcut (tr8 proof switch): the scene draws' own alpha test as the game's pass
// gives it to the GPU (RB_COLORCONTROL's function and enable, RB_ALPHA_REF; gamealpha below). Off: as before (a draw
// is cut out by its texture alone, alpha above 128 / 255).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_game_alpha_test, true, "cod3/Debug",
                    "With cod3_native_vulkan, each scene draw takes the alpha test its pass gives the GPU (the "
                    "function and reference in its compiled register writes); off: as before 2026-12-01 (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 drawcut (debug, off by default): a census of the scene draws' alpha test
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_alpha_census, false, "cod3/Debug",
                    "With cod3_native_vulkan, log each new effect, material and alpha-test state of the scene draws "
                    "once (the first 256) and the totals every 1800 frames: test on or off, its function and "
                    "reference, whether the reference was in the pass's writes, cut out by the texture or not")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] (debug) the decal list's blending and depth writes as before (a check)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_decal_state, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_native_decal_list, the decal list's blending and depth writes: 0 "
                     "each pass's own, as its compiled register writes give the GPU (default); 1 as before (a check)")
    .range(0, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-16] (debug, off by default) log the first N draws made from the scenes' decal lists
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_decal_trace, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_native_decal_list, log the first N draws made from the scenes' "
                     "decal lists: where, how lit, blended or cut out, texture and lightmap (0: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] patch17 (debug, off by default): the game's draws' raster registers by kind, a few frames from
// cod3_debug_ngl_side_watch_from + 10 (with cod3_debug_host_draws): whether its HUD draws take Direct3D 9's pixel centers as
// its world draws do (patch16)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_raster_census, false, "cod3/Debug",
                    "With cod3_debug_host_draws: log the game's draws by kind (shaders, PA_SU_VTX_CNTL, PA_CL_VTE_CNTL, "
                    "viewport, window offset, target) over a few frames from cod3_debug_ngl_side_watch_from + 10, each "
                    "with its first draw's textures and vertex constants c0-c7");
// [rexglue-native stlo 2026-11-17] patch20, patch21: the game draws its 2D quads by Direct3D 9's pixel centers as it draws its world
// (chain27's census: PA_SU_VTX_CNTL 4, PIX_CENTER 0, at its 2D shader 0A6D1DD7 / 2E372EA2 in screen space, VTE 0x300),
// half a game pixel off Vulkan's. The kinds of quad (bit k) drawn half a game pixel right and down to match it: 1 a
// full-screen picture (a movie), 2 a full-screen texture, 3 a full-screen color, 4 a textured quad of at least a
// twentieth of the screen, 5 a smaller one blended by its alpha (the HUD's icons), 6 a smaller opaque or added one, 7 a
// color not over the whole screen, 8 a string's glyph, 9 the screen echo (the game's last picture drawn back over
// itself, rn47n); kind 7's edges are put on the game's pixel edges instead (patch23, Shift). 190 = kinds 1-5 and 7:
// on the same frames each came out nearer the game's picture moved, or no
// different (chain31, |native - game| on the pixels a kind changes: icons 15.6 -> 3.1, large pictures 13.9 -> 2.4,
// colors 30.6 -> 0.0, movie and menu frames 2.8 -> 0.5); text not (its glyphs came out further from the game's moved,
// 4.1 -> 27.2), 6 and 9 not measured. 0: none, as before.
REXCVAR_DEFINE_INT32(cod3_native_quad_pixel_center_kinds, 190, "cod3/Display",
                     "With cod3_native_vulkan, the kinds of 2D quad drawn at the game's pixel centers, half a game "
                     "pixel right and down (bits: 1 a full-screen picture or movie, 2 a full-screen texture, 3 a "
                     "full-screen color, 4 a large textured quad, 5 a small blended one, 6 a small opaque or added "
                     "one, 7 a color, 8 text, 9 the screen echo; 190 = 1-5 and 7, as the game draws them; 0: none, "
                     "as before)")
    .range(0, 1023)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native stlo 2026-11-17] patch17 (debug, 0 off): a check for the HUD's leftover offset (-0.30 / -0.35 px on The Mace after
// patch16): the 2D quads (HUD, text, menus) moved half a game pixel right and down, as patch16 moved the mesh draws
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_quad_pixel_center, 0, "cod3/Debug",
                     "With cod3_native_vulkan, a check: 1 moves the 2D quads (HUD, text, menus) half a game pixel right "
                     "and down, as the mesh draws are for the game's pixel centers (0: as before)")
    .range(0, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn42m: an A/B of the above in one run (rn42j's frame 1800 came out hazier near the barn than the game's, and runs
// don't repeat): with it on, odd frames fade by the pixel's depth (1), even frames by the corners' (2); with
// cod3_debug_ngl_side_shot_burst 2, each compare picture's next frame is taken too, so the two sit a frame apart.
// [rexglue-native] 2026-11-10 rn44v (a check, debug only): what if the scene's depth, as the game's effect pass sees
// it, isn't the scene's? rn44u: over the telegraph pole (about 250 units off) lie ten haze quads between 86 and 220
// units deep, alpha 5-12% each; by the game's shaders and states (all read, all the same natively) they haze the pole,
// as the native picture shows, and the emulated GPU's picture has the pole clear while its far background is hazed
// alike. That is what a scene standing NEARER to the effects than it is would give (in the half-size layer's depth,
// which the game fills through a pixel shader's depth output and reads back as a texture). With this on, the effects
// are drawn as if the scene's backward depth were k times what it is, k by the frame: 1, 2, 4, 8, 16 for frame / 150
// = 0..4 (and round again), so one compare run's pictures show which k, if any, gives the emulated GPU's picture.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_effect_depth_sweep, false, "cod3/Debug",
                    "A check: the effects are tested and faded against a scene 1, 2, 4, 8 or 16 times nearer in "
                    "depth, by the frame (frame / 150)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_effect_soft_ab, false, "cod3/Debug",
                    "A check: odd frames fade the soft effects by the pixel's depth, even frames by the corners' "
                    "(cod3_debug_ngl_side_effect_soft 1 and 2)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side184: the per-pixel lit models (the gun and arms, soldiers, vehicles: pixel shaders CDBAC6026B525050,
// 7D4E7CAD9503762D and kin) light by IrradianceCoeffs_0..8, nine rows the game's lighting (0x82142360) fills for each
// of their draws from the object's light set (its ambient and other lights folded in), plus the sun and the nearest
// point light. 0: off (the set's ambient and lights, as before); 1: every lit model the game handed rows; 2: only the
// bumped and shiny ones (the vertex-lit models' shaders, C4130C72D4721102 and kin, don't read the rows). side194:
// cod3mp too (its own addresses: kModelDrawReturn, kModelLights, kModelLightRows).
// side189: the puddles and other water on the lightmapped world (materials with no color map but an environment map
// and a normal map; island's "island_env" and "water_ripple01_n"). The game draws them with their own shader
// (99861CE203379D5B: two scrolling ripple normal maps, the environment by a Fresnel term (eta), Diffuse_Color,
// Opacity, the depth buffer to soften the edges) blended over the ground (SRC_ALPHA / INV_SRC_ALPHA); natively the
// material's first texture became an opaque color (bright cyan patches). 0: left out until that shader is done
// natively (the ground shows); 1: drawn as before.
// [acct2-bro] 2026-11-13 rn86a: 2, the default now, draws them as the game's water shader does (Cod3Water; ngl_vk.h
// cod3_water). The owner, 17:51: "Water will not spawn in on the Island mission. Please check for other levels too."
// wt2 (the logs of the 11-12 and 11-13 runs): water left out on 8 levels, the most surfaces in one frame the island's
// 13, Saint-Lo's 4, Hostage's and Laison's 3, The Mace's 2, Crossroads', Night Drop's and St-Bert's 1.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_water, 2, "cod3/Debug",
                     "With cod3_native_vulkan, the lightmapped world's water and puddles: 0 left out (the ground under "
                     "them shows), 1 drawn as before (opaque, their first texture as the color), 2 drawn as the game's "
                     "water shader draws them (ripples, the sky's reflection, blended)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn86a: what the water's draws read, logged once a material (Cod3Water)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_water_log, true, "cod3/Debug",
                    "With cod3_native_vulkan, log once a material what the water's draws read (its pass's registers "
                    "c16 and c20 to c29 and its parameters)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn86b: the water appended after every other solid draw (SolidDraws), as the game draws it
// after the terrain's layers; off: in its place in the list (a later terrain's second layer can paint over it)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_water_late, true, "cod3/Debug",
                    "With cod3_native_vulkan, draw the water after the frame's other solid draws (as the game does), "
                    "not in its place among them")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn86e: the water's alpha: 0 the game's 1 - (1 - opacity) x f (nearly opaque looking down),
// 1 rn86a's opacity + (1 - opacity) x f (the opacity looking down)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_water_alpha, 0, "cod3/Debug",
                     "With cod3_native_vulkan, the water's alpha: 0 the game's 1 - (1 - opacity) x Fresnel, 1 the "
                     "earlier opacity + (1 - opacity) x Fresnel")
    .range(0, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_model_irradiance, 1, "cod3/Debug",
                     "With cod3_native_vulkan, light the per-pixel lit models by the light the game hands their draws "
                     "(its nine irradiance rows and nearest point light): 0 off, 1 every lit model, 2 bumped and "
                     "shiny ones only")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_skip_color_uv_nodes, false, "cod3/Debug",
                    "Leave the game's apsColorUVANode draws (campaign Render 0x8210FD10) out of its own picture, to see "
                    "what they are (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-limits] 2026-11-11: the game's fixed Xbox 360 limits made visible (namespace limits, before Dump)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_limits, false, "cod3/Debug",
                    "Log the game's fixed Xbox 360 limits that can cut the picture: once a level their sizes, then a "
                    "line when the particles, effects pools, impact marks, shadow slots, grass patches, streaming "
                    "banks or render list memory reach their limit or come within 5% of it, and (with "
                    "cod3_native_vulkan) draws reached by more point lights than the game's slots and lit models past "
                    "the far plane or their fog; reads only, nothing the game does changes")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);  // [rexglue-native-limits] 2026-11-11
REXCVAR_DECLARE(bool, cod3_debug_corona_trace);
REXCVAR_DECLARE(bool, cod3_fix_motion_blur_rate);  // [thread2 clockalign] 2026-12-07: game/post_effects.cpp
REXCVAR_DECLARE(bool, cod3_fix_blur_clamp_order);  // [thread2 clockalign] 2026-12-07: game/post_effects.cpp  // [rexglue-native thread2] 2026-11-24: game/coronas.cpp (debug)
REXCVAR_DECLARE(int32_t, cod3_debug_pass_values_parity);  // [rexglue-native thread2] 2026-12-01 A2: ngl_census.cpp
#if defined(_WIN32)
REXCVAR_DECLARE(std::string, cod3_graphics_api);  // [rexglue-native] 2026-11-09: ui/hud_overlay.cpp (StartNativeVulkan)
#endif

#if !defined(COD3_MP)
namespace cod3::server_step {
// [acct2-bro] 2026-11-14 rn92c: game/server_step.cpp: when this frame's clock was read (SubMsFrame), the moment its
// moving things and camera are drawn for, steady-clock microseconds (0 before the first frame)
int64_t FrameClockMicroseconds();
// [acct2-bro] 2026-11-29 fk1 (debug): the game updates the current frame ran (cod3_debug_frame_kinds)
int FrameUpdates();
// [acct2-bro] 2026-11-29 fk2: the game updates run so far (cod3_native_light_reach_updates)
uint64_t UpdatesTotal();
}  // namespace cod3::server_step
#else
namespace cod3::server_step {
// [acct2-bro] 2026-11-29 fk3: game/mp/server_step_mp.cpp: the host's game updates run so far
// (cod3_native_light_reach_updates)
uint64_t UpdatesTotal();
}  // namespace cod3::server_step
#endif

namespace cod3::ngl_side {

// side230 [acct2-bro] 2026-11-08: how many levels have finished loading (OnLevelLoaded, on the game's main thread).
// LiveFrame compares it with the count it saw last, on its own thread (ForgetIfNewLevel).
static std::atomic<uint32_t> g_native_level_loads{0};
void OnLevelLoaded() { g_native_level_loads.fetch_add(1, std::memory_order_relaxed); }
// [acct2-bro] 2026-11-28 pools1128: and its name (diag::LevelLoadEnd's map), for ForgetIfNewLevel's key and line
static std::mutex g_level_name_mutex;
static std::string g_level_name;
void OnLevelLoaded(const std::string& map) {
  {
    std::lock_guard<std::mutex> lock(g_level_name_mutex);
    g_level_name = map;
  }
  OnLevelLoaded();
}

}  // namespace cod3::ngl_side
