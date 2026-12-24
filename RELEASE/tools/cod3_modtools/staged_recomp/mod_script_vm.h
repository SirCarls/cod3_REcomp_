#pragma once

#include "mod_manifest.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace cod3::mods {

struct ScriptHostCallbacks {
    std::function<void(uint32_t player_index, const std::string& message)> hud_print;
    std::function<void(const std::string& key, const std::string& val)> set_cvar;
    std::function<void(const std::string& sound_name, uint32_t player_index)> play_sound;
    std::function<void(uint32_t player_index, float speed, float pitch_deg, float yaw_deg)> launch_player;
    std::function<void(uint32_t player_index, uint32_t damage)> damage_player;
};

struct SplitScreenPlayerModState {
    uint32_t player_index = 0;
    std::string last_hud_notice;
    std::string last_sound_played;
    uint32_t spawns = 0;
};

// Fixed 60 Hz FPS-independent interpreter for compiled `.c3sir` mod scripts.
class ModScriptVm {
public:
    static constexpr double kFixedStepSec = 1.0 / 60.0;
    static constexpr double kMaxFrameDtSec = 0.25;

    explicit ModScriptVm(ScriptHostCallbacks callbacks = {});

    bool LoadIrJson(const std::string& json_text, std::string& error);
    void EmitEvent(const std::string& event_name,
                   const std::map<std::string, std::string>& env);

    // Accumulate real elapsed frame dt and execute fixed 60 Hz `tick(dt_sec)` steps.
    uint32_t StepRealTime(double dt_sec);

    uint64_t FixedTicksExecuted() const { return ticks_executed_; }
    const SplitScreenPlayerModState& PlayerState(uint32_t idx) const {
        return players_[idx < kMaxLocalPlayers ? idx : 0];
    }

private:
    struct Stmt {
        std::string op;
        std::string fn;
        std::vector<std::string> args_raw;
        bool arg_is_var[4]{};
        std::string lhs_var;
        std::string cmp;
        std::string rhs_lit;
        std::vector<Stmt> body;
    };

    struct Hook {
        std::string event;
        std::vector<std::string> params;
        std::vector<Stmt> body;
    };

    void ExecuteBlock(const std::vector<Stmt>& block,
                      const std::map<std::string, std::string>& env);

    ScriptHostCallbacks cb_;
    std::vector<Hook> hooks_;
    std::array<SplitScreenPlayerModState, kMaxLocalPlayers> players_{};
    double accum_sec_ = 0.0;
    uint64_t ticks_executed_ = 0;
};

}  // namespace cod3::mods
