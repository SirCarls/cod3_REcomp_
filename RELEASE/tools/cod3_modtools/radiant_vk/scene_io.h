// Standalone .c3map + Halo 3 Forge scene parser, CSG/prefab mesh builder & Monitor state for radiant_vk.
#pragma once

#include "viewport_math.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace cod3::radiant {

struct BrushBox {
    int id = 0;
    std::string name;
    std::string material;
    Vec3 bmin{};
    Vec3 bmax{};
};

struct EntityMarker {
    int id = 0;
    std::string classname;
    Vec3 origin{};
};

struct ForgeObjectEntry {
    int id = 0;
    std::string palette_id;
    Vec3 origin{};
    Vec3 angles{};
    std::string physics_mode = "fixed";
    int respawn_time = 30;
};

struct VertexPC {
    float x, y, z;
    float r, g, b;
};

struct SceneDocument {
    std::string map_name = "untitled";
    Camera3D camera;
    std::vector<BrushBox> brushes;
    std::vector<EntityMarker> entities;
    std::vector<ForgeObjectEntry> forge_objects;
};

inline std::vector<float> ExtractNumberArray(const std::string& text, size_t bracket_pos) {
    std::vector<float> nums;
    if (bracket_pos == std::string::npos || text[bracket_pos] != '[') return nums;
    size_t cur = bracket_pos;
    int depth = 0;
    while (cur < text.size()) {
        const char ch = text[cur];
        if (ch == '[') ++depth;
        else if (ch == ']') {
            --depth;
            if (depth <= 0) break;
        } else if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '-' || ch == '+') {
            char* endp = nullptr;
            const float val = std::strtof(text.c_str() + cur, &endp);
            if (endp && endp > text.c_str() + cur) {
                nums.push_back(val);
                cur = static_cast<size_t>(endp - text.c_str());
                continue;
            }
        }
        ++cur;
    }
    return nums;
}

inline void ExtractBoundsFromText(const std::string& text, SceneDocument& doc) {
    size_t pos = 0;
    int next_brush_id = 1;
    while ((pos = text.find("\"bounds\"", pos)) != std::string::npos) {
        size_t lbr = text.find('[', pos);
        if (lbr == std::string::npos) break;
        const auto nums = ExtractNumberArray(text, lbr);
        if (nums.size() == 6) {
            BrushBox box;
            box.id = next_brush_id++;
            box.name = "brush_" + std::to_string(box.id);
            box.bmin = {std::min(nums[0], nums[3]), std::min(nums[1], nums[4]), std::min(nums[2], nums[5])};
            box.bmax = {std::max(nums[0], nums[3]), std::max(nums[1], nums[4]), std::max(nums[2], nums[5])};
            doc.brushes.push_back(box);
        }
        pos = lbr + 1;
    }

    pos = 0;
    int next_ent_id = 1;
    const size_t forge_section = text.find("\"forge_objects\"");
    const size_t ent_end = (forge_section == std::string::npos) ? text.size() : forge_section;
    while ((pos = text.find("\"classname\"", pos)) != std::string::npos && pos < ent_end) {
        size_t q1 = text.find('"', pos + 11);
        size_t q2 = (q1 == std::string::npos) ? std::string::npos : text.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        EntityMarker ent;
        ent.id = next_ent_id++;
        ent.classname = text.substr(q1 + 1, q2 - q1 - 1);
        size_t orig_key = text.find("\"origin\"", q2);
        size_t next_cls = text.find("\"classname\"", q2);
        if (orig_key != std::string::npos && (next_cls == std::string::npos || orig_key < next_cls)) {
            const auto coords = ExtractNumberArray(text, text.find('[', orig_key));
            if (coords.size() == 3) ent.origin = {coords[0], coords[1], coords[2]};
        }
        doc.entities.push_back(ent);
        pos = q2 + 1;
    }

    if (forge_section != std::string::npos) {
        pos = forge_section;
        int next_fid = 1;
        while ((pos = text.find("\"palette_id\"", pos)) != std::string::npos) {
            size_t q1 = text.find('"', pos + 12);
            size_t q2 = (q1 == std::string::npos) ? std::string::npos : text.find('"', q1 + 1);
            if (q2 == std::string::npos) break;
            ForgeObjectEntry fo;
            fo.id = next_fid++;
            fo.palette_id = text.substr(q1 + 1, q2 - q1 - 1);
            size_t orig_key = text.find("\"origin\"", q2);
            size_t next_pid = text.find("\"palette_id\"", q2);
            if (orig_key != std::string::npos && (next_pid == std::string::npos || orig_key < next_pid)) {
                const auto coords = ExtractNumberArray(text, text.find('[', orig_key));
                if (coords.size() == 3) fo.origin = {coords[0], coords[1], coords[2]};
            }
            size_t ang_key = text.find("\"angles\"", q2);
            if (ang_key != std::string::npos && (next_pid == std::string::npos || ang_key < next_pid)) {
                const auto ang = ExtractNumberArray(text, text.find('[', ang_key));
                if (ang.size() == 3) fo.angles = {ang[0], ang[1], ang[2]};
            }
            doc.forge_objects.push_back(fo);
            pos = q2 + 1;
        }
    }
}

inline bool LoadC3MapScene(const std::string& path, SceneDocument& doc) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    doc = SceneDocument{};
    doc.map_name = path;
    ExtractBoundsFromText(oss.str(), doc);
    return true;
}

inline void AppendColoredBoxTriangles(
    std::vector<VertexPC>& verts,
    const Vec3& lo,
    const Vec3& hi,
    float r_base,
    float g_base,
    float b_base) {
    auto push_quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, float shade) {
        const float r = r_base * shade;
        const float g = g_base * shade;
        const float bl = b_base * shade;
        verts.push_back({a.x, a.y, a.z, r, g, bl});
        verts.push_back({b.x, b.y, b.z, r, g, bl});
        verts.push_back({c.x, c.y, c.z, r, g, bl});
        verts.push_back({a.x, a.y, a.z, r, g, bl});
        verts.push_back({c.x, c.y, c.z, r, g, bl});
        verts.push_back({d.x, d.y, d.z, r, g, bl});
    };
    const Vec3 p000{lo.x, lo.y, lo.z}, p100{hi.x, lo.y, lo.z}, p110{hi.x, hi.y, lo.z}, p010{lo.x, hi.y, lo.z};
    const Vec3 p001{lo.x, lo.y, hi.z}, p101{hi.x, lo.y, hi.z}, p111{hi.x, hi.y, hi.z}, p011{lo.x, hi.y, hi.z};
    push_quad(p001, p101, p111, p011, 1.00f);
    push_quad(p000, p010, p110, p100, 0.40f);
    push_quad(p000, p100, p101, p001, 0.72f);
    push_quad(p010, p011, p111, p110, 0.85f);
    push_quad(p100, p110, p111, p101, 0.90f);
    push_quad(p000, p001, p011, p010, 0.58f);
}

inline std::vector<VertexPC> BuildSceneTriangles(const SceneDocument& doc, int held_forge_id = -1) {
    std::vector<VertexPC> verts;
    for (const auto& br : doc.brushes) {
        AppendColoredBoxTriangles(verts, br.bmin, br.bmax, 0.30f, 0.44f, 0.60f);
    }
    for (const auto& fo : doc.forge_objects) {
        const bool is_held = (fo.id == held_forge_id);
        Vec3 h{20.0f, 20.0f, 20.0f};
        float r = 0.35f, g = 0.85f, b = 0.78f;
        if (fo.palette_id == "block_1x1") { h = {64.f, 64.f, 32.f}; r = 0.45f; g = 0.56f; b = 0.64f; }
        else if (fo.palette_id == "wall_single") { h = {96.f, 16.f, 64.f}; r = 0.48f; g = 0.58f; b = 0.64f; }
        else if (fo.palette_id == "bridge_span") { h = {160.f, 64.f, 16.f}; r = 0.55f; g = 0.60f; b = 0.62f; }
        else if (fo.palette_id.rfind("gad_tele", 0) == 0) { h = {28.f, 28.f, 40.f}; r = 0.72f; g = 0.16f; b = 0.85f; }
        else if (fo.palette_id.rfind("gad_", 0) == 0) { h = {28.f, 28.f, 16.f}; r = 0.08f; g = 0.88f; b = 0.64f; }
        else if (fo.palette_id.rfind("wep_", 0) == 0) { h = {18.f, 18.f, 12.f}; r = 0.90f; g = 0.62f; b = 0.24f; }
        else if (fo.palette_id.rfind("veh_", 0) == 0) { h = {48.f, 84.f, 32.f}; r = 0.32f; g = 0.72f; b = 0.54f; }
        if (is_held) { r = 1.0f; g = 0.62f; b = 0.12f; }
        AppendColoredBoxTriangles(verts, fo.origin - h, fo.origin + h, r, g, b);
    }
    for (const auto& e : doc.entities) {
        if (e.classname == "worldspawn") continue;
        const Vec3 h{12.f, 12.f, 24.f};
        const bool is_light = e.classname.rfind("light", 0) == 0;
        AppendColoredBoxTriangles(
            verts, e.origin - h, e.origin + h,
            is_light ? 0.95f : 0.35f,
            is_light ? 0.82f : 0.75f,
            is_light ? 0.35f : 0.74f);
    }
    return verts;
}

}  // namespace cod3::radiant
