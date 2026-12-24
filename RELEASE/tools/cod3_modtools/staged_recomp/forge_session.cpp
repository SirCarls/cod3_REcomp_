#include "forge_session.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace cod3::mods {

namespace {

std::optional<std::string> ExtractFieldString(const std::string& obj, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    size_t vp = pos + 1;
    while (vp < obj.size() && std::isspace(static_cast<unsigned char>(obj[vp]))) ++vp;
    if (vp >= obj.size() || obj[vp] != '"') return std::nullopt;
    size_t q2 = obj.find('"', vp + 1);
    if (q2 == std::string::npos) return std::nullopt;
    return obj.substr(vp + 1, q2 - vp - 1);
}

std::optional<uint32_t> ExtractFieldUInt(const std::string& obj, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    size_t vp = pos + 1;
    while (vp < obj.size() && std::isspace(static_cast<unsigned char>(obj[vp]))) ++vp;
    if (vp >= obj.size() || !std::isdigit(static_cast<unsigned char>(obj[vp]))) return std::nullopt;
    return static_cast<uint32_t>(std::strtoul(obj.c_str() + vp, nullptr, 10));
}

std::optional<ForgeVec3> ExtractFieldVec3(const std::string& obj, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    size_t lb = obj.find('[', pos + needle.size());
    size_t rb = (lb == std::string::npos) ? std::string::npos : obj.find(']', lb + 1);
    if (rb == std::string::npos) return std::nullopt;
    std::string inner = obj.substr(lb + 1, rb - lb - 1);
    for (char& ch : inner) {
        if (ch == ',') ch = ' ';
    }
    std::istringstream iss(inner);
    ForgeVec3 v{};
    if (!(iss >> v.x >> v.y >> v.z)) return std::nullopt;
    return v;
}

const char* PhysicsModeToStr(ForgePhysicsMode m) {
    switch (m) {
        case ForgePhysicsMode::Normal: return "normal";
        case ForgePhysicsMode::Phased: return "phased";
        default: return "fixed";
    }
}

ForgePhysicsMode PhysicsModeFromStr(const std::string& s) {
    if (s == "normal") return ForgePhysicsMode::Normal;
    if (s == "phased") return ForgePhysicsMode::Phased;
    return ForgePhysicsMode::Fixed;
}

}  // namespace

ForgeSession::ForgeSession() {
    for (uint32_t i = 0; i < kMaxLocalPlayers; ++i) {
        players_[i].player_index = i;
    }
}

ForgeVec3 ForgeSession::MonitorForward(const ForgeMonitorPlayer& mp) const {
    constexpr float kPi = 3.14159265358979323846f;
    const float yaw = mp.yaw_deg * (kPi / 180.0f);
    const float pitch = mp.pitch_deg * (kPi / 180.0f);
    const float cp = std::cos(pitch);
    return {cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
}

bool ForgeSession::ToggleMonitorMode(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers) return false;
    auto& p = players_[player_index];
    p.in_monitor_mode = !p.in_monitor_mode;
    if (!p.in_monitor_mode) p.held_object_id.reset();
    return p.in_monitor_mode;
}

bool ForgeSession::SetMonitorLook(uint32_t player_index, float yaw_deg, float pitch_deg) {
    if (player_index >= kMaxLocalPlayers) return false;
    players_[player_index].yaw_deg = std::fmod(yaw_deg + 360.0f, 360.0f);
    players_[player_index].pitch_deg = std::clamp(pitch_deg, -85.0f, 85.0f);
    return true;
}

bool ForgeSession::SetMonitorMoveInput(uint32_t player_index, float fwd, float strafe, float climb) {
    if (player_index >= kMaxLocalPlayers) return false;
    pending_move_[player_index] = {
        std::clamp(fwd, -1.0f, 1.0f),
        std::clamp(strafe, -1.0f, 1.0f),
        std::clamp(climb, -1.0f, 1.0f),
    };
    return true;
}

bool ForgeSession::TogglePrecision(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers) return false;
    players_[player_index].precision_mode = !players_[player_index].precision_mode;
    return players_[player_index].precision_mode;
}

bool ForgeSession::CyclePhysicsMode(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers) return false;
    auto& p = players_[player_index];
    const uint8_t next = (static_cast<uint8_t>(p.placement_physics) + 1) % 3;
    p.placement_physics = static_cast<ForgePhysicsMode>(next);
    if (p.held_object_id) {
        for (auto& obj : objects_) {
            if (obj.id == *p.held_object_id) {
                obj.physics = p.placement_physics;
                break;
            }
        }
    }
    return true;
}

uint32_t ForgeSession::UsedBudget() const {
    uint32_t sum = 0;
    for (const auto& obj : objects_) sum += obj.cost;
    return sum;
}

std::optional<uint32_t> ForgeSession::SpawnObject(
    uint32_t player_index,
    const std::string& palette_id,
    const std::string& classname,
    uint32_t cost,
    uint32_t respawn_sec) {
    if (player_index >= kMaxLocalPlayers) return std::nullopt;
    if (objects_.size() >= kMaxEntities) return std::nullopt;
    if (UsedBudget() + cost > budget_limit_) return std::nullopt;

    auto& mp = players_[player_index];
    const ForgeVec3 fwd = MonitorForward(mp);
    ForgeRuntimeObject obj;
    obj.id = next_id_++;
    obj.palette_id = palette_id;
    obj.classname = classname;
    obj.cost = cost;
    obj.respawn_sec = respawn_sec;
    obj.physics = mp.placement_physics;
    obj.origin = {
        mp.position.x + fwd.x * mp.carry_distance,
        mp.position.y + fwd.y * mp.carry_distance,
        mp.position.z + fwd.z * mp.carry_distance,
    };
    obj.angles = {0.0f, mp.yaw_deg, 0.0f};
    objects_.push_back(obj);
    mp.held_object_id = obj.id;
    return obj.id;
}

bool ForgeSession::GrabNearest(uint32_t player_index, float max_range) {
    if (player_index >= kMaxLocalPlayers) return false;
    auto& mp = players_[player_index];
    const ForgeVec3 fwd = MonitorForward(mp);
    float best_score = max_range;
    std::optional<uint32_t> best_id;
    for (const auto& obj : objects_) {
        const float dx = obj.origin.x - mp.position.x;
        const float dy = obj.origin.y - mp.position.y;
        const float dz = obj.origin.z - mp.position.z;
        const float proj = dx * fwd.x + dy * fwd.y + dz * fwd.z;
        if (proj <= 0.0f || proj > max_range) continue;
        const float px = mp.position.x + fwd.x * proj - obj.origin.x;
        const float py = mp.position.y + fwd.y * proj - obj.origin.y;
        const float pz = mp.position.z + fwd.z * proj - obj.origin.z;
        const float perp = std::sqrt(px * px + py * py + pz * pz);
        if (perp <= 64.0f && proj < best_score) {
            best_score = proj;
            best_id = obj.id;
        }
    }
    if (!best_id) return false;
    mp.held_object_id = best_id;
    mp.carry_distance = std::clamp(best_score, 48.0f, 960.0f);
    return true;
}

bool ForgeSession::AdjustCarryDistance(uint32_t player_index, float delta) {
    if (player_index >= kMaxLocalPlayers) return false;
    auto& mp = players_[player_index];
    const float scale = mp.precision_mode ? 0.2f : 1.0f;
    mp.carry_distance = std::clamp(mp.carry_distance + delta * scale, 48.0f, 960.0f);
    return true;
}

bool ForgeSession::ResetSelectedUpright(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers || !players_[player_index].held_object_id) return false;
    const auto& mp = players_[player_index];
    const uint32_t oid = *mp.held_object_id;
    for (auto& obj : objects_) {
        if (obj.id == oid) {
            obj.angles.x = 0.0f;
            obj.angles.z = 0.0f;
            if (mp.angle_snap_deg > 0.0f) {
                obj.angles.y = std::fmod(
                    std::round(obj.angles.y / mp.angle_snap_deg) * mp.angle_snap_deg + 360.0f,
                    360.0f);
            }
            return true;
        }
    }
    return false;
}

bool ForgeSession::RotateHeld(uint32_t player_index, float dyaw_deg) {
    if (player_index >= kMaxLocalPlayers || !players_[player_index].held_object_id) return false;
    const uint32_t oid = *players_[player_index].held_object_id;
    const float scale = players_[player_index].precision_mode ? 0.2f : 1.0f;
    for (auto& obj : objects_) {
        if (obj.id == oid) {
            obj.angles.y = std::fmod(obj.angles.y + dyaw_deg * scale + 360.0f, 360.0f);
            return true;
        }
    }
    return false;
}

bool ForgeSession::DropHeld(uint32_t player_index, float floor_z) {
    if (player_index >= kMaxLocalPlayers || !players_[player_index].held_object_id) return false;
    const uint32_t oid = *players_[player_index].held_object_id;
    for (auto& obj : objects_) {
        if (obj.id == oid) {
            if (obj.physics == ForgePhysicsMode::Normal && obj.origin.z > floor_z) {
                obj.origin.z = floor_z;
            }
            break;
        }
    }
    players_[player_index].held_object_id.reset();
    return true;
}

bool ForgeSession::DeleteHeldOrSelected(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers || !players_[player_index].held_object_id) return false;
    const uint32_t oid = *players_[player_index].held_object_id;
    const auto old_n = objects_.size();
    objects_.erase(
        std::remove_if(objects_.begin(), objects_.end(), [oid](const ForgeRuntimeObject& o) { return o.id == oid; }),
        objects_.end());
    players_[player_index].held_object_id.reset();
    return objects_.size() < old_n;
}

std::optional<uint32_t> ForgeSession::CloneHeld(uint32_t player_index) {
    if (player_index >= kMaxLocalPlayers || !players_[player_index].held_object_id) return std::nullopt;
    const uint32_t src_id = *players_[player_index].held_object_id;
    for (const auto& src : objects_) {
        if (src.id == src_id) {
            if (objects_.size() >= kMaxEntities || UsedBudget() + src.cost > budget_limit_) {
                return std::nullopt;
            }
            ForgeRuntimeObject dup = src;
            dup.id = next_id_++;
            dup.origin.x += 48.0f;
            objects_.push_back(dup);
            players_[player_index].held_object_id = dup.id;
            return dup.id;
        }
    }
    return std::nullopt;
}

bool ForgeSession::ConsumePickup(uint32_t object_id) {
    for (auto& obj : objects_) {
        if (obj.id == object_id && obj.active_in_world) {
            obj.active_in_world = false;
            obj.respawn_timer_sec = static_cast<float>(obj.respawn_sec);
            return true;
        }
    }
    return false;
}

void ForgeSession::ApplyFixedStep() {
    ++fixed_ticks_;
    constexpr float dt = static_cast<float>(kFixedStepSec);

    for (uint32_t p = 0; p < kMaxLocalPlayers; ++p) {
        auto& mp = players_[p];
        if (!mp.in_monitor_mode) continue;
        const float speed = (mp.precision_mode ? 120.0f : 540.0f) * dt;
        const ForgeVec3 fwd = MonitorForward(mp);
        const float yr = mp.yaw_deg * (3.14159265358979323846f / 180.0f);
        const ForgeVec3 right{std::sin(yr), -std::cos(yr), 0.0f};
        const auto& inp = pending_move_[p];
        mp.position.x += (fwd.x * inp.x + right.x * inp.y) * speed;
        mp.position.y += (fwd.y * inp.x + right.y * inp.y) * speed;
        mp.position.z += (fwd.z * inp.x + inp.z) * speed;

        if (mp.held_object_id) {
            for (auto& obj : objects_) {
                if (obj.id == *mp.held_object_id) {
                    obj.origin = {
                        mp.position.x + fwd.x * mp.carry_distance,
                        mp.position.y + fwd.y * mp.carry_distance,
                        mp.position.z + fwd.z * mp.carry_distance,
                    };
                    break;
                }
            }
        }
    }

    for (auto& obj : objects_) {
        if (!obj.active_in_world && obj.respawn_sec > 0) {
            obj.respawn_timer_sec -= dt;
            if (obj.respawn_timer_sec <= 0.0f) {
                obj.respawn_timer_sec = 0.0f;
                obj.active_in_world = true;
            }
        }
    }
}

uint32_t ForgeSession::StepRealTime(double dt_sec) {
    const double clamped = std::clamp(dt_sec, 0.0, 0.25);
    accum_sec_ += clamped;
    uint32_t steps = 0;
    while (accum_sec_ + 1e-9 >= kFixedStepSec) {
        accum_sec_ -= kFixedStepSec;
        if (accum_sec_ < 0.0) accum_sec_ = 0.0;
        ApplyFixedStep();
        ++steps;
    }
    return steps;
}

std::string ForgeSession::ExportEntsJson(const std::string& map_name) const {
    std::ostringstream oss;
    oss << "{\n  \"format\": \"cod3_ents_v1\",\n  \"map\": \"" << map_name
        << "\",\n  \"entities\": [\n";
    for (size_t i = 0; i < objects_.size(); ++i) {
        const auto& o = objects_[i];
        if (i) oss << ",\n";
        oss << "    {\"classname\": \"" << o.classname << "\", \"origin\": ["
            << o.origin.x << ", " << o.origin.y << ", " << o.origin.z << "], \"angles\": ["
            << o.angles.x << ", " << o.angles.y << ", " << o.angles.z << "], \"kv\": {\"palette_id\": \""
            << o.palette_id << "\", \"respawn_time\": \"" << o.respawn_sec << "\", \"team\": \"" << o.team << "\"}}";
    }
    oss << "\n  ]\n}\n";
    return oss.str();
}

bool ForgeSession::SaveSnapshot(const std::filesystem::path& out_path, const std::string& map_name) const {
    std::error_code ec;
    std::filesystem::create_directories(out_path.parent_path(), ec);
    std::ofstream ofs(out_path);
    if (!ofs.is_open()) return false;
    ofs << ExportEntsJson(map_name);
    return ofs.good();
}

std::string ForgeSession::ExportLayoutJson(const std::string& map_name, const std::string& base_map) const {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"format\": \"cod3_forge_layout_v1\",\n"
        << "  \"map_id\": \"" << map_name << "\",\n"
        << "  \"base_map\": \"" << base_map << "\",\n"
        << "  \"objects\": [\n";
    for (size_t i = 0; i < objects_.size(); ++i) {
        const auto& o = objects_[i];
        if (i) oss << ",\n";
        oss << "    {\"id\": " << o.id
            << ", \"palette_id\": \"" << o.palette_id << "\""
            << ", \"classname\": \"" << o.classname << "\""
            << ", \"origin\": [" << o.origin.x << ", " << o.origin.y << ", " << o.origin.z << "]"
            << ", \"angles\": [" << o.angles.x << ", " << o.angles.y << ", " << o.angles.z << "]"
            << ", \"physics_mode\": \"" << PhysicsModeToStr(o.physics) << "\""
            << ", \"cost\": " << o.cost
            << ", \"respawn_time\": " << o.respawn_sec
            << ", \"channel\": " << o.channel
            << ", \"team\": \"" << o.team << "\"}";
    }
    oss << "\n  ]\n}\n";
    return oss.str();
}

bool ForgeSession::LoadFromLayoutJson(const std::string& json_text) {
    size_t pos = json_text.find("\"objects\"");
    if (pos == std::string::npos) return false;
    size_t lb = json_text.find('[', pos);
    size_t rb = (lb == std::string::npos) ? std::string::npos : json_text.rfind(']');
    if (rb == std::string::npos || rb <= lb) return false;

    objects_.clear();
    next_id_ = 1;
    size_t cur = lb + 1;
    while (cur < rb) {
        size_t o1 = json_text.find('{', cur);
        if (o1 == std::string::npos || o1 >= rb) break;
        size_t o2 = json_text.find('}', o1 + 1);
        if (o2 == std::string::npos || o2 > rb) break;
        const std::string obj_str = json_text.substr(o1, o2 - o1 + 1);
        auto pid = ExtractFieldString(obj_str, "palette_id");
        if (pid) {
            ForgeRuntimeObject obj;
            obj.id = ExtractFieldUInt(obj_str, "id").value_or(next_id_);
            obj.palette_id = *pid;
            obj.classname = ExtractFieldString(obj_str, "classname").value_or("forge_object");
            obj.origin = ExtractFieldVec3(obj_str, "origin").value_or(ForgeVec3{});
            obj.angles = ExtractFieldVec3(obj_str, "angles").value_or(ForgeVec3{});
            obj.physics = PhysicsModeFromStr(ExtractFieldString(obj_str, "physics_mode").value_or("fixed"));
            obj.cost = ExtractFieldUInt(obj_str, "cost").value_or(15);
            obj.respawn_sec = ExtractFieldUInt(obj_str, "respawn_time").value_or(30);
            obj.channel = ExtractFieldUInt(obj_str, "channel").value_or(1);
            obj.team = ExtractFieldString(obj_str, "team").value_or("neutral");
            objects_.push_back(obj);
            if (obj.id >= next_id_) next_id_ = obj.id + 1;
        }
        cur = o2 + 1;
    }
    return true;
}

bool ForgeSession::LoadFromVariantDir(const std::filesystem::path& addon_dir) {
    std::ifstream ifs(addon_dir / "forge_layout.json");
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return LoadFromLayoutJson(oss.str());
}

bool ForgeSession::SaveVariantPackage(
    const std::filesystem::path& addon_dir,
    const std::string& map_name,
    const std::string& base_map) const {
    if (!SaveSnapshot(addon_dir / "overrides" / (map_name + ".ents"), map_name)) return false;
    std::error_code ec;
    std::filesystem::create_directories(addon_dir, ec);
    std::ofstream ofs(addon_dir / "forge_layout.json");
    if (!ofs.is_open()) return false;
    ofs << ExportLayoutJson(map_name, base_map);
    return ofs.good();
}

}  // namespace cod3::mods
