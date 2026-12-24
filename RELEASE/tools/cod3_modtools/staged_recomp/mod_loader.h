#pragma once

#include "mod_manifest.h"

#include <filesystem>
#include <string>
#include <vector>

namespace cod3::mods {

struct InstalledMod {
    ModManifest manifest;
    std::filesystem::path folder;
    bool enabled = false;
    uint32_t load_order = 0;
};

struct CustomMapRow {
    std::string pack_id;
    std::string map_id;
    std::string display_name;
    std::string pak_name;
    std::string title;
    std::string location;
    std::string language;
};

struct SpCustomLevelRow {
    std::string mod_id;
    std::string level_id;
    std::string display_name;
    std::string base_map;
    std::string archive_rel;
    std::string ents_override_rel;
    std::string c3world_rel;
    uint32_t max_local_players = 4;
};

struct PlayableMapDescriptor {
    std::string map_id;
    std::string display_name;
    std::string mod_id;
    std::string base_map;       // empty for blank/standalone, else stock base ID (e.g. "mp_merv", "ederdam")
    std::string map_mode = "mp";
    std::filesystem::path mod_folder;
    std::optional<std::filesystem::path> overlay_cod_path;
    std::optional<std::filesystem::path> overlay_ents_path;
    std::optional<std::filesystem::path> overlay_world_path;
    std::optional<std::filesystem::path> overlay_forge_layout_path;
    std::optional<std::filesystem::path> base_cod_path;  // read-only stock .cod under game/assets/
};

// Manages discovery, safe overlay path resolution, load order, and MP compatibility hashes.
class ModLoader {
public:
    explicit ModLoader(std::filesystem::path addons_root);

    bool ScanInstalledMods();
    bool EnableMod(const std::string& mod_id, bool enabled);
    bool MoveOrder(const std::string& mod_id, int delta);
    bool SaveRegistry(const std::filesystem::path& userdata_root) const;
    bool LoadRegistry(const std::filesystem::path& userdata_root);

    // Resolve an asset override (e.g., "overrides/mp_arena.ents" or "sounds/bank.wbk")
    // across enabled mods in reverse load order (last enabled wins).
    std::optional<std::filesystem::path> ResolveOverlayFile(const std::string& rel_asset) const;

    // Collect merged custom MP map rows (7-column CoD3 dlmaps.txt records) across enabled mods.
    std::vector<CustomMapRow> CollectCustomMaps() const;

    // Collect custom SP level entries from enabled `sp/custom_levels.json` manifests.
    std::vector<SpCustomLevelRow> CollectSpCustomLevels() const;

    // Resolve a separate playable map (Blank Forge map or variant of stock base map like mp_merv/ederdam).
    std::optional<PlayableMapDescriptor> FindPlayableMapVariant(
        const std::string& map_id,
        const std::filesystem::path& game_assets_root = {}) const;

    // Format merged `mp/dlmaps.txt` content for injection before FUN_82397430 reads it.
    std::string BuildMergedDlmapsText() const;

    // Deterministic SHA-256 across enabled MP mods & their load order for lobby parity check.
    std::string BuildLobbyHandshakeDigest(bool multiplayer) const;

    const std::vector<InstalledMod>& Mods() const { return mods_; }
    std::vector<InstalledMod> EnabledMods() const;

private:
    std::filesystem::path addons_root_;
    std::vector<InstalledMod> mods_;
};

}  // namespace cod3::mods
