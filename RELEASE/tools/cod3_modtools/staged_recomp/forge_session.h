#pragma once

#include "mod_manifest.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cod3::mods {

enum class ForgePhysicsMode : uint8_t {
    Normal = 0,
    Fixed = 1,
    Phased = 2,
};

struct ForgeVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct ForgeRuntimeObject {
    uint32_t id = 0;
    std::string palette_id;
    std::string classname;
    ForgeVec3 origin{};
    ForgeVec3 angles{};
    ForgePhysicsMode physics = ForgePhysicsMode::Fixed;
    uint32_t cost = 15;
    uint32_t respawn_sec = 30;
    float respawn_timer_sec = 0.0f;
    bool active_in_world = true;
    uint32_t channel = 1;
    std::string team = "neutral";
};

struct ForgeMonitorPlayer {
    uint32_t player_index = 0;
    bool in_monitor_mode = false;
    bool precision_mode = false;
    bool magnet_snap = true;
    float angle_snap_deg = 45.0f;
    ForgePhysicsMode placement_physics = ForgePhysicsMode::Normal;
    ForgeVec3 position{0.0f, 0.0f, 128.0f};
    float yaw_deg = 0.0f;
    float pitch_deg = 0.0f;
    std::optional<uint32_t> held_object_id;
    float carry_distance = 180.0f;
};

// Halo 3-style live in-game Forge Mode runtime manager (SP & MP, 1-4 split-screen players,
// fixed 60 Hz FPS-independent Monitor flight and object respawn/teleport logic).
class ForgeSession {
public:
    static constexpr double kFixedStepSec = 1.0 / 60.0;
    static constexpr uint32_t kDefaultBudgetMax = 2500;
    static constexpr uint32_t kMaxEntities = 512;

    ForgeSession();

    bool ToggleMonitorMode(uint32_t player_index);
    bool SetMonitorLook(uint32_t player_index, float yaw_deg, float pitch_deg);
    bool SetMonitorMoveInput(uint32_t player_index, float fwd, float strafe, float climb);
    bool TogglePrecision(uint32_t player_index);
    bool CyclePhysicsMode(uint32_t player_index);

    std::optional<uint32_t> SpawnObject(
        uint32_t player_index,
        const std::string& palette_id,
        const std::string& classname,
        uint32_t cost,
        uint32_t respawn_sec = 30);

    bool GrabNearest(uint32_t player_index, float max_range = 512.0f);
    bool AdjustCarryDistance(uint32_t player_index, float delta);
    bool ResetSelectedUpright(uint32_t player_index);
    bool RotateHeld(uint32_t player_index, float dyaw_deg);
    bool DropHeld(uint32_t player_index, float floor_z = 0.0f);
    bool DeleteHeldOrSelected(uint32_t player_index);
    std::optional<uint32_t> CloneHeld(uint32_t player_index);

    bool ConsumePickup(uint32_t object_id);

    // Fixed 60 Hz FPS-independent update for Monitor flight, carry beam & respawn timers.
    uint32_t StepRealTime(double dt_sec);

    uint32_t UsedBudget() const;
    uint32_t BudgetLimit() const { return budget_limit_; }
    uint64_t FixedTicks() const { return fixed_ticks_; }
    const ForgeMonitorPlayer& Player(uint32_t idx) const {
        return players_[idx < kMaxLocalPlayers ? idx : 0];
    }
    const std::vector<ForgeRuntimeObject>& Objects() const { return objects_; }

    bool LoadFromLayoutJson(const std::string& json_text);
    bool LoadFromVariantDir(const std::filesystem::path& addon_dir);
    std::string ExportLayoutJson(const std::string& map_name, const std::string& base_map = "") const;
    std::string ExportEntsJson(const std::string& map_name) const;
    bool SaveSnapshot(const std::filesystem::path& out_path, const std::string& map_name) const;
    bool SaveVariantPackage(
        const std::filesystem::path& addon_dir,
        const std::string& map_name,
        const std::string& base_map = "") const;

private:
    ForgeVec3 MonitorForward(const ForgeMonitorPlayer& mp) const;
    void ApplyFixedStep();

    std::array<ForgeMonitorPlayer, kMaxLocalPlayers> players_{};
    std::array<ForgeVec3, kMaxLocalPlayers> pending_move_{};
    std::vector<ForgeRuntimeObject> objects_;
    uint32_t budget_limit_ = kDefaultBudgetMax;
    uint32_t next_id_ = 1;
    double accum_sec_ = 0.0;
    uint64_t fixed_ticks_ = 0;
};

}  // namespace cod3::mods
