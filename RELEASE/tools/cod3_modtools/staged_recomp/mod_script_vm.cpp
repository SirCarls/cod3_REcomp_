#include "mod_script_vm.h"

#include <algorithm>
#include <cstdlib>

namespace cod3::mods {

namespace {

bool ParseQuotedString(const std::string& src, size_t& pos, std::string& out) {
    if (pos >= src.size() || src[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < src.size()) {
        char c = src[pos++];
        if (c == '\\' && pos < src.size()) {
            out.push_back(src[pos++]);
        } else if (c == '"') {
            return true;
        } else {
            out.push_back(c);
        }
    }
    return false;
}

void SkipWs(const std::string& src, size_t& pos) {
    while (pos < src.size() &&
           (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r' ||
            src[pos] == ',' || src[pos] == ':')) {
        ++pos;
    }
}

size_t FindMatching(const std::string& src, size_t open_pos, char open_ch, char close_ch) {
    int depth = 0;
    bool in_str = false;
    for (size_t i = open_pos; i < src.size(); ++i) {
        char c = src[i];
        if (c == '\\' && in_str) {
            ++i;
            continue;
        }
        if (c == '"') {
            in_str = !in_str;
            continue;
        }
        if (in_str) continue;
        if (c == open_ch) ++depth;
        else if (c == close_ch) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string::npos;
}

std::string FindFieldString(const std::string& obj, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t p = obj.find(needle);
    if (p == std::string::npos) return "";
    size_t c = obj.find(':', p + needle.size());
    if (c == std::string::npos) return "";
    size_t q = obj.find('"', c + 1);
    if (q == std::string::npos) return "";
    std::string out;
    ParseQuotedString(obj, q, out);
    return out;
}

}  // namespace

ModScriptVm::ModScriptVm(ScriptHostCallbacks callbacks) : cb_(std::move(callbacks)) {
    for (uint32_t i = 0; i < kMaxLocalPlayers; ++i) {
        players_[i].player_index = i;
    }
}

bool ModScriptVm::LoadIrJson(const std::string& json_text, std::string& error) {
    hooks_.clear();
    if (json_text.find("cod3_c3sir_v1") == std::string::npos) {
        error = "invalid .c3sir format marker";
        return false;
    }
    size_t hooks_key = json_text.find("\"hooks\"");
    if (hooks_key == std::string::npos) {
        error = "missing hooks array";
        return false;
    }
    size_t arr_start = json_text.find('[', hooks_key);
    size_t arr_end = (arr_start == std::string::npos) ? std::string::npos : FindMatching(json_text, arr_start, '[', ']');
    if (arr_end == std::string::npos) {
        error = "malformed hooks array";
        return false;
    }

    size_t cur = arr_start + 1;
    while (cur < arr_end) {
        size_t obj_start = json_text.find('{', cur);
        if (obj_start == std::string::npos || obj_start >= arr_end) break;
        size_t obj_end = FindMatching(json_text, obj_start, '{', '}');
        if (obj_end == std::string::npos || obj_end > arr_end) break;
        const std::string obj = json_text.substr(obj_start, obj_end - obj_start + 1);

        Hook h;
        h.event = FindFieldString(obj, "event");

        size_t body_key = obj.find("\"body\"");
        size_t b_start = (body_key == std::string::npos) ? std::string::npos : obj.find('[', body_key);
        size_t b_end = (b_start == std::string::npos) ? std::string::npos : FindMatching(obj, b_start, '[', ']');
        if (b_start != std::string::npos && b_end != std::string::npos) {
            size_t sc = b_start + 1;
            while (sc < b_end) {
                size_t so = obj.find('{', sc);
                if (so == std::string::npos || so >= b_end) break;
                size_t se = FindMatching(obj, so, '{', '}');
                if (se == std::string::npos || se > b_end) break;
                const std::string sobj = obj.substr(so, se - so + 1);

                Stmt st;
                st.op = FindFieldString(sobj, "op");
                if (st.op == "call") {
                    st.fn = FindFieldString(sobj, "fn");
                    size_t ak = sobj.find("\"args\"");
                    size_t ab = (ak == std::string::npos) ? std::string::npos : sobj.find('[', ak);
                    size_t ae = (ab == std::string::npos) ? std::string::npos : FindMatching(sobj, ab, '[', ']');
                    if (ab != std::string::npos && ae != std::string::npos) {
                        size_t ac = ab + 1;
                        while (ac < ae && st.args_raw.size() < 4) {
                            size_t ao = sobj.find('{', ac);
                            if (ao == std::string::npos || ao >= ae) break;
                            size_t aoe = FindMatching(sobj, ao, '{', '}');
                            if (aoe == std::string::npos || aoe > ae) break;
                            const std::string aobj = sobj.substr(ao, aoe - ao + 1);
                            const size_t idx = st.args_raw.size();
                            if (aobj.find("\"var\"") != std::string::npos) {
                                st.arg_is_var[idx] = true;
                                st.args_raw.push_back(FindFieldString(aobj, "var"));
                            } else {
                                st.arg_is_var[idx] = false;
                                std::string v = FindFieldString(aobj, "lit");
                                if (v.empty()) {
                                    // Unquoted numeric lit fallback
                                    size_t lp = aobj.find("\"lit\"");
                                    size_t col = aobj.find(':', lp + 5);
                                    if (col != std::string::npos) {
                                        size_t s = col + 1;
                                        while (s < aobj.size() && (aobj[s] == ' ')) ++s;
                                        size_t e = s;
                                        while (e < aobj.size() && (std::isdigit(static_cast<unsigned char>(aobj[e])) || aobj[e] == '-' || aobj[e] == '.')) ++e;
                                        v = aobj.substr(s, e - s);
                                    }
                                }
                                st.args_raw.push_back(std::move(v));
                            }
                            ac = aoe + 1;
                        }
                    }
                }
                h.body.push_back(std::move(st));
                sc = se + 1;
            }
        }
        hooks_.push_back(std::move(h));
        cur = obj_end + 1;
    }
    return true;
}

void ModScriptVm::ExecuteBlock(const std::vector<Stmt>& block, const std::map<std::string, std::string>& env) {
    auto resolve_arg = [&](const Stmt& s, size_t idx) -> std::string {
        if (idx >= s.args_raw.size()) return "";
        if (!s.arg_is_var[idx]) return s.args_raw[idx];
        auto it = env.find(s.args_raw[idx]);
        return (it != env.end()) ? it->second : "";
    };

    for (const auto& st : block) {
        if (st.op != "call") continue;
        if (st.fn == "hud_print") {
            const uint32_t pidx = static_cast<uint32_t>(std::max(0, std::atoi(resolve_arg(st, 0).c_str()))) % kMaxLocalPlayers;
            const std::string msg = resolve_arg(st, 1);
            players_[pidx].last_hud_notice = msg;
            if (cb_.hud_print) cb_.hud_print(pidx, msg);
        } else if (st.fn == "set_cvar") {
            if (cb_.set_cvar) cb_.set_cvar(resolve_arg(st, 0), resolve_arg(st, 1));
        } else if (st.fn == "play_sound") {
            const std::string snd = resolve_arg(st, 0);
            const uint32_t pidx = static_cast<uint32_t>(std::max(0, std::atoi(resolve_arg(st, 1).c_str()))) % kMaxLocalPlayers;
            players_[pidx].last_sound_played = snd;
            if (cb_.play_sound) cb_.play_sound(snd, pidx);
        } else if (st.fn == "launch_player") {
            const uint32_t pidx = static_cast<uint32_t>(std::max(0, std::atoi(resolve_arg(st, 0).c_str()))) % kMaxLocalPlayers;
            const float spd = static_cast<float>(std::atof(resolve_arg(st, 1).c_str()));
            const float pitch = static_cast<float>(std::atof(resolve_arg(st, 2).c_str()));
            const float yaw = static_cast<float>(std::atof(resolve_arg(st, 3).c_str()));
            if (cb_.launch_player) cb_.launch_player(pidx, spd, pitch, yaw);
        } else if (st.fn == "damage_player") {
            const uint32_t pidx = static_cast<uint32_t>(std::max(0, std::atoi(resolve_arg(st, 0).c_str()))) % kMaxLocalPlayers;
            const uint32_t dmg = static_cast<uint32_t>(std::max(0, std::atoi(resolve_arg(st, 1).c_str())));
            if (cb_.damage_player) cb_.damage_player(pidx, dmg);
        }
    }
}

void ModScriptVm::EmitEvent(const std::string& event_name, const std::map<std::string, std::string>& env) {
    if (event_name == "player_spawn") {
        auto it = env.find("player_index");
        const uint32_t pidx = (it == env.end() ? 0u : static_cast<uint32_t>(std::max(0, std::atoi(it->second.c_str())))) % kMaxLocalPlayers;
        players_[pidx].spawns += 1;
    }
    for (const auto& h : hooks_) {
        if (h.event == event_name) {
            ExecuteBlock(h.body, env);
        }
    }
}

uint32_t ModScriptVm::StepRealTime(double dt_sec) {
    const double clamped = std::clamp(dt_sec, 0.0, kMaxFrameDtSec);
    accum_sec_ += clamped;
    uint32_t steps = 0;
    while (accum_sec_ + 1e-9 >= kFixedStepSec) {
        accum_sec_ -= kFixedStepSec;
        if (accum_sec_ < 0.0) accum_sec_ = 0.0;
        ++ticks_executed_;
        ++steps;
        EmitEvent("tick", {{"dt_sec", "0.0166667"}});
    }
    return steps;
}

}  // namespace cod3::mods
