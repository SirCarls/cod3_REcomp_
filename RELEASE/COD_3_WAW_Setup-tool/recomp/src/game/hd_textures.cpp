// cod3 - HD textures from the setup tool's pack (see hd_textures.h).

#include "game/hd_textures.h"

#include <atomic>
#include <cctype>  // [claude-9b-think] std::tolower
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <system_error>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/multiplayer.h"
#include "util.h"

REXCVAR_DEFINE_BOOL(cod3_hd_textures, true, "cod3/Display",
                    "Use the HD texture pack when it is there: the game's textures upscaled 2x "
                    "with waifu2x, which the setup tool packs into data/cod3/hd_textures. Applies "
                    "after a restart.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(cod3_user_textures, true, "cod3/Display",
                    "Use the user texture pack when it is there: your own replacements for "
                    "chosen textures (for example the insignia), which the setup tool's \"Build "
                    "user texture pack\" makes into data/cod3/user_textures. Applies after a "
                    "restart.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// [claude-9b-think] 2026-11-02 UNTESTED (owner 17:06). Read in one place,
// EffectivePolicy (SetMultiplayerMode / SyncMultiplayerMode).
REXCVAR_DEFINE_STRING(cod3_mp_texture_policy, "all", "cod3/Multiplayer",
                      "Replaced textures during a multiplayer match: all (the HD pack and your "
                      "user pack, as in the campaign), insignia (only the world insignia on a "
                      "fixed list, from your user pack) or off (none). Applies at once")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3 {

namespace {

// The SDK's settings (patch 0016): the pack folders, or empty for none. They
// belong to the GPU plugin, so they exist once that is loaded.
constexpr const char* kSdkSetting = "texture_replacement_path";
constexpr const char* kSdkUserSetting = "texture_replacement_user_path";
// Live: a file of the keys that may be replaced (empty = every key).
constexpr const char* kSdkAllowList = "texture_replacement_allow_list";
// [acct2-main] 2026-11-14 (owner 15:31, a multiplayer safety review; SDK patch 0113): live, every replaced texture's
// image is checked against the game's own alpha, not only the user pack's (the HD pack's folder is on the player's
// disk too, and under cod3_mp_texture_policy all nothing checked it in a match). On for the whole of cod3mp, so no
// texture is made twice when a match starts; in cod3 only during a match (there is none in the campaign).
constexpr const char* kSdkCheckAlpha = "texture_replacement_check_alpha";
#if defined(COD3_MP)
constexpr bool kCheckAlphaOutsideMatch = true;
#else
constexpr bool kCheckAlphaOutsideMatch = false;
#endif

// Sets the SDK's check when this build's SDK has it (0113), unless the command line or environment chose it (a
// test), and only when it changes (each change makes the SDK look every texture up again).
void SetCheckAlpha(bool on);

std::atomic<HdTextures> g_state{HdTextures::kUndecided};
std::atomic<HdTextures> g_user_state{HdTextures::kUndecided};

// The world insignia a user pack may still replace in a multiplayer match:
// flags, banners, aircraft and crate markings, a knife grip, a poster and two
// menu pictures. Never a texture a soldier or a vehicle wears (helmets,
// uniforms, tanks): a bright or see-through copy of those would show where
// the players are. The keys are the textures' hd_keys.tsv keys (XXH64 of the
// original data, so they can't be matched by another texture); the full
// list with what each shows is the setup tool's
// data/insignia_textures.txt (its "mp" column) and docs/TEXTURE_REPLACEMENT.md.
constexpr uint64_t kMultiplayerInsigniaKeys[] = {
    0xe26a0a1331259fd8,  // cloth_masked$of_flag_german: party flag (swastika)
    0x3d71bea5f9c2267d,  // decal$of_germanflag_dirty_c: hanging party banner (swastika)
    0xcc05fcb9517dacb0,  // metal$of_v_fw190: Fw 190 (tail swastika, crosses)
    0x78110e521ebffb27,  // wood$us_gersmallcrate_top_c: eagle ink stamp on a crate
    0x244cd5634547c2be,  // metal$p_ger_knife_c: Hitler Youth knife grip diamond
    0x43e8a8f26b93615f,  // decal$us_german_propaganda_: propaganda poster
    0xfe2665c6dacb3f45,  // sp_bs_veh_main_icon_02: menu picture, Iron Cross
    0x2beac860929168f5,  // sp_bs_wpn_main_icon_02: menu picture, Iron Cross
    // [rexglue-native-settings] 2026-11-11 (coordinator 09:02; owner 07:33 "insignia censoring doesn't work"):
    // the multiplayer maps carry their own copies of the flags above, so none of the keys above was in any
    // cod3mp map (settings/locate-mp.txt). World decor, no player information (CHEAT-GUARD-PLAN.md).
    0xd616f2029e2f1500,  // decal$of_germanflag_dirty_c, mp/mpmaynne zn01-zn04 (cloth$... in the campaign): banner  [rexglue-native-settings]
    0xc29b5537965c10a9,  // cloth_masked$of_flag_german 512x256 DXT3, mp/weapusge: party flag  [rexglue-native-settings]
    0x8d1ca8959ce5b8a9,  // cloth_masked$of_flag_german 256x128 DXT3, mp/weapusge: party flag  [rexglue-native-settings]
};

// The multiplayer policy: the allow list file the SDK reads, and the mode.
std::mutex g_mp_mutex;
std::filesystem::path g_user_pack;       // data/cod3/user_textures, when in use
std::filesystem::path g_mp_allow_list;   // userdata/texture_allow_list_mp.txt
std::atomic<bool> g_mp_mode{false};

// [claude-9b-think] 2026-11-02 UNTESTED: what a match may replace
// (cod3_mp_texture_policy). Each policy that limits replacement has a file of
// its own (insignia: g_mp_allow_list, off: g_mp_allow_list_off), so a change of
// policy during a match always changes texture_replacement_allow_list's value
// and the SDK reads the list again (it reads the file only when the value
// changes).
enum class MatchPolicy { kAll, kInsignia, kOff };
constexpr int kNoMatch = -1;
std::atomic<int> g_mp_policy{kNoMatch};       // the policy applied, kNoMatch outside a match
std::filesystem::path g_mp_allow_list_off;    // userdata/texture_allow_list_mp_off.txt

// The local setting; anything but "insignia" or "off" is "all" (the default).
// [acct2-main] 2026-11-14 (owner 15:31, a multiplayer safety review; F2 test: the console and cod3.toml take any text
// here): a value that is none of the three is said once in the log, as "all" shows every texture in a match, the
// insignia too, so a typo such as "insignias" would turn the censor off without a word. The policy itself is
// unchanged.
MatchPolicy LocalPolicy() {
  std::string value = REXCVAR_GET(cod3_mp_texture_policy);
  for (char& c : value) c = char(std::tolower(static_cast<unsigned char>(c)));
  if (value == "insignia") return MatchPolicy::kInsignia;
  if (value == "off") return MatchPolicy::kOff;
  if (value != "all") {
    static std::mutex warned_mutex;
    static std::string warned;
    std::lock_guard<std::mutex> lock(warned_mutex);
    if (warned != value) {
      warned = value;
      REXLOG_WARN("cod3: cod3_mp_texture_policy \"{}\" is not all, insignia or off; \"all\" is used (every texture "
                  "replaced in a match, the insignia too)",
                  value.substr(0, 40));
    }
  }
  return MatchPolicy::kAll;
}

// The policy for the match.
MatchPolicy EffectivePolicy() {
  // ---- [host policy] (later) ----
  // A policy announced by the match's host (a server toggle) goes here and wins
  // over the local setting, e.g.:
  //   if (const auto announced = mp::HostTexturePolicy()) return *announced;
  // Not built: there is no channel to the other machines yet
  // (game/mp/session.cpp). Until then each machine uses its own setting.
  return LocalPolicy();
}

// Writes an allow list file (a comment line, then one key per line). False
// when it couldn't be written (the SDK then allows nothing: it fails closed).
bool WriteAllowList(const std::filesystem::path& path, const std::string& comment,
                    const std::set<uint64_t>& keys) {
  std::string text = "# " + comment + "\n";
  for (uint64_t key : keys) {
    char line[20];
    std::snprintf(line, sizeof(line), "%016llx\n", static_cast<unsigned long long>(key));
    text += line;
  }
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file << text;
  file.close();
  return static_cast<bool>(file);
}

// The keys in a pack's index.tsv (the first column of each line).
std::set<uint64_t> PackKeys(const std::filesystem::path& pack) {
  std::set<uint64_t> keys;
  std::ifstream index(pack / "index.tsv");
  std::string line;
  // A pack of every texture of the game has some thousands of lines.
  for (size_t lines = 0; lines < 1000000 && std::getline(index, line); ++lines) {
    if (line.size() < 17 || line[16] != '\t' || line[0] == '#') continue;
    try {
      size_t used = 0;
      uint64_t key = std::stoull(line.substr(0, 16), &used, 16);
      if (used == 16) keys.insert(key);
    } catch (const std::exception&) {
    }
  }
  return keys;
}

// The SDK's flag, unless the command line or environment chose it (a test).
bool ChosenByHand(const char* name) {
  const auto* info = rex::cvar::GetFlagInfo(name);
  return info && (info->source == rex::cvar::Source::kCommandLine ||
                  info->source == rex::cvar::Source::kEnvironment);
}

void SetCheckAlpha(bool on) {  // [acct2-main] 2026-11-14
  if (!rex::cvar::GetFlagInfo(kSdkCheckAlpha) || ChosenByHand(kSdkCheckAlpha)) return;
  const char* value = on ? "true" : "false";
  if (rex::cvar::GetFlagByName(kSdkCheckAlpha) == value) return;
  rex::cvar::SetFlagByName(kSdkCheckAlpha, value);
}

// [acct2-main] 2026-11-14 22:30 (run t113-mpoff: the check set off on the command line stays off, as SetCheckAlpha
// means, but the lines below still said every texture is checked): whether the SDK's check is on now, so the log
// says what really happens.
bool CheckAlphaOn() {
  return rex::cvar::GetFlagInfo(kSdkCheckAlpha) && rex::cvar::GetFlagByName(kSdkCheckAlpha) == "true";
}

// [acct2-main] 2026-11-14 22:30: said when the check is off only because the command line or environment chose it.
void WarnCheckAlphaOffByHand(const char* when) {
  REXLOG_WARN("cod3: {}: {} is off (set on the command line or in the environment, which the game leaves alone for "
              "a test), so a pack can make a wall or a bush see-through on this screen",
              when, kSdkCheckAlpha);
}

// [acct2-main] 2026-11-14 (owner 12:12 "The censorship with pre-made flags don't show in-game"): the setup tool's
// built-in insignia censor (c3w/censor_builtin.py) saves its choice in data/cod3/censor_builtin.json and puts its
// pictures in the user pack, so with cod3_user_textures off the choice silently did nothing. Whether that file
// chooses a design for the flags or the insignia (a value other than "off"); the file is small JSON the tool writes
// ("flags": "rainbow", ...), read as text.
bool CensorChosen(const std::filesystem::path& root) {
  std::error_code ec;
  const std::filesystem::path file = root / "data" / "cod3" / "censor_builtin.json";
  if (std::filesystem::file_size(file, ec) > 4096 || ec) return false;
  std::ifstream in(file, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  for (const char* name : {"\"flags\"", "\"insignia\""}) {
    size_t at = text.find(name);
    if (at == std::string::npos) continue;
    at = text.find(':', at);
    const size_t open = at == std::string::npos ? at : text.find('"', at);
    const size_t close = open == std::string::npos ? open : text.find('"', open + 1);
    if (close != std::string::npos && text.compare(open + 1, close - open - 1, "off") != 0) return true;
  }
  return false;
}

// [acct2-main] 2026-11-14 18:00 (owner 17:42 "check for issues with all the censoring settings"): the setup tool's
// Play builds the user pack again when the censor's choice is newer than the pack's last build (c3w/user_textures.py
// pack_out_of_date: data/cod3/censor_builtin.json against data/cod3/.user_textures_built). A game started another way
// (its own shortcut, the command line) takes the older pack without a word; this is the same comparison, for a line
// in the log. False when either file is missing (never built by this version of the tool, or no censor chosen).
bool CensorNewerThanPack(const std::filesystem::path& root) {
  std::error_code choice_ec, built_ec;
  const std::filesystem::path dir = root / "data" / "cod3";
  const auto choice = std::filesystem::last_write_time(dir / "censor_builtin.json", choice_ec);
  const auto built = std::filesystem::last_write_time(dir / ".user_textures_built", built_ec);
  return !choice_ec && !built_ec && choice > built;
}

// [acct2-main] 2026-11-28 (owner 12:22 "Make sure the f2 menu reflects setup-tool changes"): the setup tool's choices
// as the game found them at its start, for F2 (hd_textures.h CensorChosenAtStart ...); set once by ApplyHdTextures.
std::atomic<bool> g_censor_chosen{false};
std::atomic<bool> g_censor_newer{false};
std::atomic<CensoredCampaign> g_censored_campaign{CensoredCampaign::kUnknown};

// Whether a folder of assets/censored/ holds a campaign archive (a .cod file); a few thousand entries looked at, at
// most (it holds 84 archives and 6 level copies).
bool StoreHasArchive(const std::filesystem::path& folder) {
  std::error_code ec;
  if (!std::filesystem::is_directory(folder, ec)) return false;
  std::filesystem::recursive_directory_iterator it(
      folder, std::filesystem::directory_options::skip_permission_denied, ec);
  size_t seen = 0;
  for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (++seen > 4096) break;
    std::error_code file_ec;
    if (!it->is_regular_file(file_ec)) continue;
    std::string ext = it->path().extension().string();
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".cod") return true;
  }
  return false;
}

// c3w/censored.py keeps in assets/censored/german/ or .../uncut/ the version of each archive that isn't in use.
CensoredCampaign ReadCensoredCampaign(const std::filesystem::path& root) {
  const std::filesystem::path store = root / "assets" / "censored";
  std::error_code ec;
  if (!std::filesystem::is_directory(store, ec)) return CensoredCampaign::kNotSetUp;
  const bool german = StoreHasArchive(store / "german");
  const bool uncut = StoreHasArchive(store / "uncut");
  if (german && uncut) return CensoredCampaign::kBoth;
  if (uncut) return CensoredCampaign::kOn;
  if (german) return CensoredCampaign::kOff;
  return CensoredCampaign::kNotSetUp;
}

// Decides the user pack (after the HD pack's decision).
void ApplyUserTextures(const std::filesystem::path& root) {
  const std::filesystem::path pack = root / "data" / "cod3" / "user_textures";
  const std::string where = PathToUtf8(pack);
  if (!rex::cvar::GetFlagInfo(kSdkUserSetting)) {
    g_user_state = HdTextures::kUnsupported;
    REXLOG_INFO("cod3: user textures not used: this build's GPU emulation has no "
                "texture_replacement_user_path (SDK patch 0016)");
    return;
  }
  if (ChosenByHand(kSdkUserSetting)) {
    g_user_state = HdTextures::kCommandLine;
    REXLOG_INFO("cod3: user textures from texture_replacement_user_path on the command line or "
                "environment (cod3_user_textures is not used)");
    return;
  }
  std::error_code ec;
  const bool have_pack = std::filesystem::is_regular_file(pack / "index.tsv", ec);
  std::string value;
  if (!REXCVAR_GET(cod3_user_textures)) {
    g_user_state = HdTextures::kOff;
    if (have_pack) REXLOG_INFO("cod3: user textures off (cod3_user_textures); the pack is in {}", where);
    if (CensorChosen(root)) {  // [acct2-main] 2026-11-14
      REXLOG_WARN("cod3: the setup tool's insignia censor is on, but \"Your own textures\" is off (F2 > Video, "
                  "cod3_user_textures; it applies after a restart), so the flags and insignia look as the game has "
                  "them");
    }
  } else if (!have_pack) {
    g_user_state = HdTextures::kNoPack;
    // [rexglue-native-settings] 2026-11-11 (owner 07:33 "insignia censoring doesn't work"): one line, so a log shows
    // why the insignia (or the player's own pictures) look as the game has them: they need this pack built.
    REXLOG_INFO("cod3: user textures: no pack in {} (the setup tool's Textures page builds it: the insignia "
                "censor and your own pictures need it; Play builds it first when they changed)",
                where);
  } else {
    g_user_state = HdTextures::kOn;
    value = PathToUtf8Generic(pack);
    std::lock_guard<std::mutex> lock(g_mp_mutex);
    g_user_pack = pack;
    REXLOG_INFO("cod3: user textures on: the pack in {} (read after the HD pack, so it wins)",
                where);
    if (CensorNewerThanPack(root)) {  // [acct2-main] 2026-11-14 18:00
      REXLOG_WARN("cod3: the setup tool's insignia censor was changed after the user texture pack was built, so "
                  "the game shows the pack's older pictures; the setup tool's Play (or Build texture pack) builds "
                  "it again");
    }
  }
  // Written in every case, like texture_replacement_path (see below).
  if (!rex::cvar::SetFlagByName(kSdkUserSetting, value) && !value.empty()) {
    g_user_state = HdTextures::kUnsupported;
    REXLOG_WARN("cod3: the GPU emulation refused {} = {}; user textures not used",
                kSdkUserSetting, value);
  }
}

}  // namespace

namespace {

// Decides the HD pack.
void ApplyHdPack(const std::filesystem::path& root, bool gpu) {
  const std::filesystem::path pack = root / "data" / "cod3" / "hd_textures";
  const std::string where = PathToUtf8(pack);

  const auto* info = rex::cvar::GetFlagInfo(kSdkSetting);
  if (!gpu || !info) {
    g_state = HdTextures::kUnsupported;
    const char* why = gpu ? "this build's GPU emulation has no texture replacement "
                            "(texture_replacement_path, SDK patch 0016)"
                          : "no GPU emulation";
    REXLOG_INFO("cod3: HD textures not used: {}", why);
    return;
  }
  // A pack chosen by hand for testing (--texture_replacement_path=...) wins.
  if (info->source == rex::cvar::Source::kCommandLine ||
      info->source == rex::cvar::Source::kEnvironment) {
    g_state = HdTextures::kCommandLine;
    const std::string chosen = rex::cvar::GetFlagByName(kSdkSetting);
    REXLOG_INFO("cod3: HD textures {} (texture_replacement_path from the command line or "
                "environment; cod3_hd_textures is not used)",
                chosen.empty() ? std::string("off") : "on: the pack in " + chosen);
    return;
  }

  std::error_code ec;
  const bool have_pack = std::filesystem::is_regular_file(pack / "index.tsv", ec);
  std::string value;  // empty: no replacement
  if (!REXCVAR_GET(cod3_hd_textures)) {
    g_state = HdTextures::kOff;
    REXLOG_INFO("cod3: HD textures off (cod3_hd_textures, F2 > Video){}",
                have_pack ? "; the pack is in " + where : std::string());
  } else if (!have_pack) {
    g_state = HdTextures::kNoPack;
    REXLOG_INFO("cod3: HD textures not used: no pack in {} (the setup tool makes it when \"Upscale "
                "the extracted textures\" is ticked)",
                where);
  } else {
    g_state = HdTextures::kOn;
    value = PathToUtf8Generic(pack);
    REXLOG_INFO("cod3: HD textures on: the pack in {} (F2 > Video > HD textures turns it off)",
                where);
  }
  // Written in every case: F2's Save stores every changed setting in
  // cod3.toml, so an earlier start's path comes back from there and would
  // keep the pack on after the setting was turned off, or point at the old
  // place after the game folder moved. (So a path typed into cod3.toml by
  // hand is replaced too; the command line is the way to test another pack.)
  if (!rex::cvar::SetFlagByName(kSdkSetting, value) && !value.empty()) {
    g_state = HdTextures::kUnsupported;
    REXLOG_WARN("cod3: the GPU emulation refused texture_replacement_path = {}; HD textures not used",
                value);
  }
}

}  // namespace

void ApplyHdTextures(const std::filesystem::path& root, bool gpu) {
  if (g_state.load() != HdTextures::kUndecided) return;
  ApplyHdPack(root, gpu);
  g_censor_chosen = CensorChosen(root);                  // [acct2-main] 2026-11-28 for F2 (hd_textures.h)
  g_censor_newer = CensorNewerThanPack(root);            // [acct2-main]
  g_censored_campaign = ReadCensoredCampaign(root);      // [acct2-main]
  // The SDK's live switch is only turned off for a moment, by cod3_hd_compare
  // (game/screenshot.h): a value saved in cod3.toml in that moment would
  // keep the pack off at every start.
  if (const auto* info = rex::cvar::GetFlagInfo("texture_replacement_enabled");
      info && info->source == rex::cvar::Source::kConfig) {
    rex::cvar::ResetToDefault("texture_replacement_enabled");
    REXLOG_INFO("cod3: texture_replacement_enabled from cod3.toml ignored (the game switches it)");
  }
  if (!gpu || !rex::cvar::GetFlagInfo(kSdkSetting)) {
    // No GPU emulation, or one without texture replacement (said above).
    g_user_state = HdTextures::kUnsupported;
    return;
  }
  ApplyUserTextures(root);
  {
    std::lock_guard<std::mutex> lock(g_mp_mutex);
    g_mp_allow_list = root / "userdata" / "texture_allow_list_mp.txt";
    g_mp_allow_list_off = root / "userdata" / "texture_allow_list_mp_off.txt";  // [claude-9b-think]
  }
  // A match never runs at the start, so no allow list: one saved in
  // cod3.toml by F2 during a match must not limit single player.
  if (!ChosenByHand(kSdkAllowList) && rex::cvar::GetFlagInfo(kSdkAllowList)) {
    rex::cvar::SetFlagByName(kSdkAllowList, "");
  }
  // [acct2-main] 2026-11-14: the check as this build has it outside a match (a value F2 saved in cod3.toml isn't
  // kept). An SDK without patch 0113 has no such setting: said once, as a match then checks only the user pack.
  if (rex::cvar::GetFlagInfo(kSdkCheckAlpha)) {
    SetCheckAlpha(kCheckAlphaOutsideMatch);
    if (kCheckAlphaOutsideMatch && CheckAlphaOn()) {
      REXLOG_INFO("cod3: multiplayer: every replaced texture is checked against the game's own alpha, so no pack "
                  "makes a wall or a bush see-through ({})",
                  kSdkCheckAlpha);
    } else if (kCheckAlphaOutsideMatch) {
      WarnCheckAlphaOffByHand("multiplayer");  // [acct2-main] 2026-11-14 22:30
    }
  } else {
    REXLOG_INFO("cod3: this build's GPU emulation checks only the user pack's textures against the game's alpha "
                "(no {}, SDK patch 0113)",
                kSdkCheckAlpha);
  }
}

HdTextures GetHdTextures() { return g_state.load(); }

const char* DescribeHdTextures(HdTextures state) {
  switch (state) {
    case HdTextures::kOn:
      return "in use";
    case HdTextures::kOff:
      return "off";
    case HdTextures::kNoPack:
      return "no pack (data/cod3/hd_textures)";
    case HdTextures::kUnsupported:
      return "not supported by this build";
    case HdTextures::kCommandLine:
      return "set on the command line";
    case HdTextures::kUndecided:
      break;
  }
  return "not decided yet";
}

namespace hd {

HdTextures GetUserTextures() { return g_user_state.load(); }

bool CensorChosenAtStart() { return g_censor_chosen.load(); }                      // [acct2-main] 2026-11-28
bool CensorNewerThanPackAtStart() { return g_censor_newer.load(); }                // [acct2-main]
CensoredCampaign CensoredCampaignAtStart() { return g_censored_campaign.load(); }  // [acct2-main]

const uint64_t* MultiplayerInsigniaKeys(size_t& count_out) {
  count_out = std::size(kMultiplayerInsigniaKeys);
  return kMultiplayerInsigniaKeys;
}

void SetMultiplayerMode(bool match_running) {
  std::lock_guard<std::mutex> lock(g_mp_mutex);
  // [claude-9b-think] 2026-11-02 UNTESTED: the policy is part of the state, so
  // a change of cod3_mp_texture_policy during a match applies at once.
  const MatchPolicy policy = EffectivePolicy();
  const int want = match_running ? static_cast<int>(policy) : kNoMatch;
  if (g_mp_mode.load() == match_running && g_mp_policy.load() == want) return;
  const bool started = match_running && !g_mp_mode.load();
  g_mp_mode = match_running;
  g_mp_policy = want;
  if (!rex::cvar::GetFlagInfo(kSdkAllowList)) {
    // No texture replacement in this build: nothing to limit.
    return;
  }
  if (!match_running) {
    rex::cvar::SetFlagByName(kSdkAllowList, "");
    SetCheckAlpha(kCheckAlphaOutsideMatch);  // [acct2-main] 0113, after the list (one look-up less)
    REXLOG_INFO("cod3: multiplayer match over: texture replacement back to normal");
    return;
  }
  const char* when = started ? "multiplayer match" : "multiplayer match, policy changed";
  if (policy == MatchPolicy::kAll) {
    // As in the campaign: every texture in the packs (the user pack's wins).
    rex::cvar::SetFlagByName(kSdkAllowList, "");
    SetCheckAlpha(true);  // [acct2-main] 0113: but none more see-through than the game's own
    // [acct2-main] 2026-11-14 22:30: "each checked" only when the check is on now (a test can set it off by hand).
    REXLOG_INFO("cod3: {}: every replaced texture is used, HD pack and user pack (cod3_mp_texture_policy all){}",
                when, CheckAlphaOn() ? ", each checked against the game's own alpha" : "");
    if (rex::cvar::GetFlagInfo(kSdkCheckAlpha) && !CheckAlphaOn()) WarnCheckAlphaOffByHand(when);
    return;
  }
  if (policy == MatchPolicy::kOff) {
    if (!WriteAllowList(g_mp_allow_list_off,
                        "Written by the game for a multiplayer match (game/hd_textures.cpp, "
                        "cod3_mp_texture_policy off): no texture is replaced.",
                        {})) {
      REXLOG_WARN("cod3: couldn't write {}; the SDK replaces nothing either way",
                  PathToUtf8(g_mp_allow_list_off));
    }
    rex::cvar::SetFlagByName(kSdkAllowList, PathToUtf8Generic(g_mp_allow_list_off));
    SetCheckAlpha(true);  // [acct2-main] 0113 (an allow list checks every image anyway)
    REXLOG_INFO("cod3: {}: no texture is replaced until the match ends (cod3_mp_texture_policy off)",
                when);
    return;
  }
  // kInsignia: the world insignia that the user pack replaces. Nothing else,
  // HD textures included (the SDK takes a key from the user pack when both
  // packs have it, so these come from the user pack). With no user pack (or
  // none of the insignia in it) the list holds only its comment line, and
  // nothing is replaced.
  std::set<uint64_t> user_keys;
  if (!g_user_pack.empty()) user_keys = PackKeys(g_user_pack);
  std::set<uint64_t> allowed;
  for (uint64_t key : kMultiplayerInsigniaKeys) {
    if (user_keys.count(key)) allowed.insert(key);
  }
  if (!WriteAllowList(g_mp_allow_list,
                      "Written by the game for a multiplayer match (game/hd_textures.cpp, "
                      "cod3_mp_texture_policy insignia): the textures that may be replaced.",
                      allowed)) {
    // The SDK allows nothing when it can't read the list, so the match
    // still has no replaced textures.
    REXLOG_WARN("cod3: couldn't write {}; no texture is replaced during the match",
                PathToUtf8(g_mp_allow_list));
  }
  rex::cvar::SetFlagByName(kSdkAllowList, PathToUtf8Generic(g_mp_allow_list));
  SetCheckAlpha(true);  // [acct2-main] 0113 (an allow list checks every image anyway)
  REXLOG_INFO("cod3: {}: texture replacement limited to {} insignia texture(s) from the user pack{}; "
              "HD and other replaced textures are off until the match ends "
              "(cod3_mp_texture_policy insignia)",
              when, allowed.size(), g_user_pack.empty() ? " (no user pack)" : "");
}

bool IsMultiplayerMode() { return g_mp_mode.load(); }

void SyncMultiplayerMode() {
  const bool running = mp::IsMatchRunning();
  // [claude-9b-think] 2026-11-02: during a match the policy is followed too
  // (cod3_mp_texture_policy is live; a host's policy later, EffectivePolicy).
  if (running != g_mp_mode.load() ||
      (running && g_mp_policy.load() != static_cast<int>(EffectivePolicy()))) {
    SetMultiplayerMode(running);
  }
}

}  // namespace hd

}  // namespace cod3
