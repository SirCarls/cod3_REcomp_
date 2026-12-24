// cod3 - HD textures: the waifu2x-upscaled texture pack in the playable game.
//
// With "Upscale the extracted textures" ticked, the setup tool upscales the
// ripped textures 2x with waifu2x and packs them into
// <game folder>/data/cod3/hd_textures/: each one in the same compressed GPU
// format as the game's own texture (DXT1/3/5, ATI2 or 32-bit), at twice the
// size with all its mip levels, and index.tsv saying which game texture
// (a hash of its data) each file replaces (c3w/upscale.py, `rip
// cod3-hd-pack`). The SDK's texture replacement (patch 0016) loads the file
// instead of the game's texture whenever the game uses one in the index; it
// is on when its setting texture_replacement_path names the pack folder.
//
// This sets that setting from the game setting cod3_hd_textures (F2 > Video,
// on by default), once, after the GPU plugin is loaded (its settings only
// exist from then on) and before the GPU starts (the pack is read then).
//
// The user texture pack: the player's own replacements for chosen textures
// (for example the insignia: docs/TEXTURE_REPLACEMENT.md), which the setup
// tool's "Build user texture pack" makes from PNGs (`rip cod3-user-pack`)
// into <game folder>/data/cod3/user_textures/, the same layout as the HD
// pack. It is read after the HD pack, so a texture in both comes from it,
// and the SDK checks its images against the original's alpha (an opaque
// texture stays opaque). Used when cod3_user_textures is on (default) and
// the pack is there (SDK setting texture_replacement_user_path).
//
// Multiplayer (hd::SetMultiplayerMode): [claude-9b-think] 2026-11-02 UNTESTED
// (owner 17:06: "allow for all textures to be replaced, but allow for server
// toggle (later on)"). While a match runs, cod3_mp_texture_policy decides:
//   all       (default) every replacement, HD pack and user pack, as in the
//             campaign;
//   insignia  only the world insignia on a fixed list (kMultiplayerInsigniaKeys
//             in hd_textures.cpp: flags, banners, aircraft markings ... never
//             textures a soldier or a vehicle wears), and only from the user
//             pack: the earlier rule (a replaced texture could be made
//             see-through or bright to spot players);
//   off       no replacement.
// A policy the match's host announces would override the local one in
// EffectivePolicy (hd_textures.cpp); not built yet. The SDK applies a change
// live (texture_replacement_allow_list): textures already made are made again
// on their next use.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace cod3 {

enum class HdTextures {
  kUndecided,    // before the GPU starts
  kOn,           // the SDK replaces textures from the pack
  kOff,          // cod3_hd_textures is off
  kNoPack,       // no data/cod3/hd_textures/index.tsv
  kUnsupported,  // no GPU emulation, or an SDK without texture replacement
  kCommandLine,  // texture_replacement_path given on the command line or in the environment
};

// [acct2-main] 2026-11-28 (owner 12:22 "Make sure the f2 menu reflects setup-tool changes"): the setup tool's German
// censored campaign (c3w/censored.py), from what waits in assets/censored/: it keeps there the version of the
// campaign's archives that isn't in use (german/ or uncut/).
enum class CensoredCampaign {
  kUnknown,    // not read yet
  kNotSetUp,   // no assets/censored/ (never used: the disc's own version is in use)
  kOn,         // only the uncut files wait: the German release's textures are in use
  kOff,        // only the German files wait: the uncut textures are in use
  kBoth,       // files of both wait (a switch that stopped half way, or a rebuild put files aside)
};

// Decides once (later calls do nothing) and logs one "cod3: HD textures" line.
// `root` is the game folder (the one holding assets/, data/ and userdata/);
// `gpu` says whether a GPU plugin is loaded.
void ApplyHdTextures(const std::filesystem::path& root, bool gpu);

HdTextures GetHdTextures();

// A few words for the state, for F2 and the diagnostics ("in use", "off" ...).
const char* DescribeHdTextures(HdTextures state);

namespace hd {

// The user texture pack (decided by ApplyHdTextures, with the same states as
// the HD pack's: kOn, kOff = cod3_user_textures off, kNoPack ...).
HdTextures GetUserTextures();

// [acct2-main] 2026-11-28 What the setup tool had chosen when the game started (read by ApplyHdTextures, for F2):
// whether its insignia censor chooses a design (data/cod3/censor_builtin.json), whether that choice is newer than the
// user pack's last build (so the game shows the older pictures until the setup tool's Play builds it again), and the
// German censored campaign.
bool CensorChosenAtStart();
bool CensorNewerThanPackAtStart();
CensoredCampaign CensoredCampaignAtStart();

// The keys (hd_keys.tsv) of the world insignia textures a user pack may
// still replace during a multiplayer match.
const uint64_t* MultiplayerInsigniaKeys(size_t& count_out);

// Turns the multiplayer texture policy on (a match started) or off (it
// ended). Any thread; a call that changes neither the match state nor the
// policy does nothing. The multiplayer code calls it, or SyncMultiplayerMode
// does once per frame.
void SetMultiplayerMode(bool match_running);
bool IsMultiplayerMode();

// Follows cod3::mp::IsMatchRunning() (game/multiplayer.h) and, during a
// match, cod3_mp_texture_policy: cheap, for once per game frame.
void SyncMultiplayerMode();

}  // namespace hd

}  // namespace cod3
