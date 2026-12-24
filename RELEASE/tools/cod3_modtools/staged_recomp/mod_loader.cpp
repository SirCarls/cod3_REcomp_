#include "mod_loader.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace cod3::mods {

namespace {

bool CaseInsensitiveEq(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::optional<std::string> ExtractObjField(const std::string& obj, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    size_t vpos = pos + 1;
    while (vpos < obj.size() && std::isspace(static_cast<unsigned char>(obj[vpos]))) ++vpos;
    if (vpos >= obj.size() || obj[vpos] != '"') return std::nullopt;
    size_t q2 = obj.find('"', vpos + 1);
    if (q2 == std::string::npos) return std::nullopt;
    return obj.substr(vpos + 1, q2 - vpos - 1);
}

bool IsSingleSafeId(const std::string& raw) {
    return IsSafeRelativePath(raw) && raw.find('/') == std::string::npos && raw.find('\\') == std::string::npos;
}

std::optional<std::filesystem::path> FindReadOnlyBaseCod(
    const std::filesystem::path& assets_root,
    const std::string& base_map) {
    if (assets_root.empty() || base_map.empty() || !IsSingleSafeId(base_map)) return std::nullopt;
    std::error_code ec;
    const std::filesystem::path candidates[] = {
        assets_root / "mp" / base_map / (base_map + ".cod"),
        assets_root / "mp" / (base_map + ".cod"),
        assets_root / "sp" / base_map / (base_map + ".cod"),
        assets_root / "sp" / (base_map + ".cod"),
        assets_root / "assets" / "mp" / base_map / (base_map + ".cod"),
        assets_root / "assets" / "mp" / (base_map + ".cod"),
        assets_root / "assets" / "sp" / base_map / (base_map + ".cod"),
        assets_root / "assets" / "sp" / (base_map + ".cod"),
    };
    for (const auto& cand : candidates) {
        if (std::filesystem::is_regular_file(cand, ec)) return cand;
    }
    return std::nullopt;
}

std::vector<SpCustomLevelRow> ParseSpLevelsJson(const std::string& text, const std::string& mod_id) {
    std::vector<SpCustomLevelRow> rows;
    size_t pos = text.find("\"levels\"");
    if (pos == std::string::npos) return rows;
    size_t lb = text.find('[', pos);
    if (lb == std::string::npos) return rows;
    size_t rb = text.find(']', lb);
    if (rb == std::string::npos) return rows;
    size_t cur = lb + 1;
    while (cur < rb) {
        size_t o1 = text.find('{', cur);
        if (o1 == std::string::npos || o1 >= rb) break;
        size_t o2 = text.find('}', o1 + 1);
        if (o2 == std::string::npos || o2 > rb) break;
        const std::string obj = text.substr(o1, o2 - o1 + 1);
        auto lid = ExtractObjField(obj, "id");
        if (lid && IsSingleSafeId(*lid)) {
            SpCustomLevelRow row;
            row.mod_id = mod_id;
            row.level_id = *lid;
            row.display_name = ExtractObjField(obj, "display_name").value_or(*lid);
            row.base_map = ExtractObjField(obj, "base_map").value_or("");
            row.archive_rel = ExtractObjField(obj, "archive").value_or("");
            row.ents_override_rel = ExtractObjField(obj, "ents_override").value_or("");
            row.c3world_rel = ExtractObjField(obj, "c3world").value_or("");
            rows.push_back(std::move(row));
        }
        cur = o2 + 1;
    }
    return rows;
}

std::vector<CustomMapRow> ParseDlmapsLines(const std::string& text) {
    std::vector<CustomMapRow> rows;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> cols;
        size_t start = 0;
        while (cols.size() < 7) {
            size_t tab = line.find('\t', start);
            if (tab == std::string::npos) {
                cols.push_back(line.substr(start));
                break;
            }
            cols.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }
        if (cols.size() == 7 && !cols[0].empty() && !cols[1].empty()) {
            rows.push_back(CustomMapRow{
                std::move(cols[0]), std::move(cols[1]), std::move(cols[2]),
                std::move(cols[3]), std::move(cols[4]), std::move(cols[5]),
                std::move(cols[6]),
            });
        }
    }
    return rows;
}

}  // namespace

ModLoader::ModLoader(std::filesystem::path addons_root) : addons_root_(std::move(addons_root)) {}

bool ModLoader::ScanInstalledMods() {
    mods_.clear();
    std::error_code ec;
    if (!std::filesystem::is_directory(addons_root_, ec)) return false;

    uint32_t order = 0;
    for (const auto& entry : std::filesystem::directory_iterator(addons_root_, ec)) {
        if (!entry.is_directory(ec)) continue;
        const auto mpath = entry.path() / "mod.json";
        if (!std::filesystem::is_regular_file(mpath, ec)) continue;
        ModManifest m;
        std::string err;
        if (LoadModManifestFile(mpath, m, err)) {
            mods_.push_back(InstalledMod{std::move(m), entry.path(), false, order++});
        }
    }
    std::sort(mods_.begin(), mods_.end(), [](const InstalledMod& a, const InstalledMod& b) {
        return a.manifest.id < b.manifest.id;
    });
    for (size_t i = 0; i < mods_.size(); ++i) {
        mods_[i].load_order = static_cast<uint32_t>(i);
    }
    return true;
}

bool ModLoader::EnableMod(const std::string& mod_id, bool enabled) {
    for (auto& m : mods_) {
        if (CaseInsensitiveEq(m.manifest.id, mod_id)) {
            m.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool ModLoader::MoveOrder(const std::string& mod_id, int delta) {
    auto it = std::find_if(mods_.begin(), mods_.end(), [&](const InstalledMod& m) {
        return CaseInsensitiveEq(m.manifest.id, mod_id);
    });
    if (it == mods_.end()) return false;
    const ptrdiff_t idx = std::distance(mods_.begin(), it);
    const ptrdiff_t target = idx + delta;
    if (target < 0 || target >= static_cast<ptrdiff_t>(mods_.size())) return false;
    std::swap(mods_[static_cast<size_t>(idx)], mods_[static_cast<size_t>(target)]);
    for (size_t i = 0; i < mods_.size(); ++i) {
        mods_[i].load_order = static_cast<uint32_t>(i);
    }
    return true;
}

bool ModLoader::SaveRegistry(const std::filesystem::path& userdata_root) const {
    std::error_code ec;
    std::filesystem::create_directories(userdata_root, ec);
    const auto p = userdata_root / "mods_active.json";
    std::ofstream ofs(p);
    if (!ofs.is_open()) return false;
    ofs << "{\n  \"active_mods\": [\n";
    bool first = true;
    for (const auto& m : mods_) {
        if (!m.enabled) continue;
        if (!first) ofs << ",\n";
        first = false;
        ofs << "    {\"id\": \"" << m.manifest.id << "\", \"digest\": \"" << m.manifest.mp_compat_sha256 << "\"}";
    }
    ofs << "\n  ]\n}\n";
    return ofs.good();
}

bool ModLoader::LoadRegistry(const std::filesystem::path& userdata_root) {
    const auto p = userdata_root / "mods_active.json";
    std::ifstream ifs(p);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string text = oss.str();

    std::vector<std::string> ordered_ids;
    size_t pos = 0;
    while ((pos = text.find("\"id\"", pos)) != std::string::npos) {
        size_t q1 = text.find('"', pos + 4);
        size_t q2 = (q1 == std::string::npos) ? std::string::npos : text.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        ordered_ids.push_back(text.substr(q1 + 1, q2 - q1 - 1));
        pos = q2 + 1;
    }

    for (auto& m : mods_) m.enabled = false;
    uint32_t rank = 0;
    for (const auto& oid : ordered_ids) {
        for (auto& m : mods_) {
            if (CaseInsensitiveEq(m.manifest.id, oid)) {
                m.enabled = true;
                m.load_order = rank++;
            }
        }
    }
    std::sort(mods_.begin(), mods_.end(), [](const InstalledMod& a, const InstalledMod& b) {
        if (a.enabled != b.enabled) return a.enabled > b.enabled;
        return a.load_order < b.load_order;
    });
    return true;
}

std::vector<InstalledMod> ModLoader::EnabledMods() const {
    std::vector<InstalledMod> out;
    for (const auto& m : mods_) {
        if (m.enabled) out.push_back(m);
    }
    return out;
}

std::optional<std::filesystem::path> ModLoader::ResolveOverlayFile(const std::string& rel_asset) const {
    if (!IsSafeRelativePath(rel_asset)) return std::nullopt;
    for (auto it = mods_.rbegin(); it != mods_.rend(); ++it) {
        if (!it->enabled) continue;
        auto cand = ResolveSafeSubpath(it->folder, rel_asset);
        std::error_code ec;
        if (cand && std::filesystem::is_regular_file(*cand, ec)) {
            return cand;
        }
    }
    return std::nullopt;
}

std::vector<CustomMapRow> ModLoader::CollectCustomMaps() const {
    std::vector<CustomMapRow> rows;
    for (const auto& m : mods_) {
        if (!m.enabled || m.manifest.dlmaps.empty()) continue;
        auto dp = ResolveSafeSubpath(m.folder, m.manifest.dlmaps);
        if (!dp) continue;
        std::ifstream ifs(*dp);
        if (!ifs.is_open()) continue;
        std::ostringstream oss;
        oss << ifs.rdbuf();
        auto parsed = ParseDlmapsLines(oss.str());
        for (auto& r : parsed) rows.push_back(std::move(r));
    }
    return rows;
}

std::vector<SpCustomLevelRow> ModLoader::CollectSpCustomLevels() const {
    std::vector<SpCustomLevelRow> rows;
    for (const auto& m : mods_) {
        if (!m.enabled || m.manifest.sp_levels.empty()) continue;
        auto sp_path = ResolveSafeSubpath(m.folder, m.manifest.sp_levels);
        if (!sp_path) continue;
        std::ifstream ifs(*sp_path);
        if (!ifs.is_open()) continue;
        std::ostringstream oss;
        oss << ifs.rdbuf();
        auto parsed = ParseSpLevelsJson(oss.str(), m.manifest.id);
        for (auto& r : parsed) rows.push_back(std::move(r));
    }
    return rows;
}

std::optional<PlayableMapDescriptor> ModLoader::FindPlayableMapVariant(
    const std::string& map_id,
    const std::filesystem::path& game_assets_root) const {
    if (!IsSingleSafeId(map_id)) return std::nullopt;
    std::error_code ec;

    auto fill_common = [&](const InstalledMod& m, PlayableMapDescriptor& desc) {
        desc.mod_id = m.manifest.id;
        desc.mod_folder = m.folder;
        if (desc.base_map.empty()) desc.base_map = m.manifest.base_map;
        if (!m.manifest.archive.empty()) {
            auto cp = ResolveSafeSubpath(m.folder, m.manifest.archive);
            if (cp && std::filesystem::is_regular_file(*cp, ec)) desc.overlay_cod_path = cp;
        }
        auto ep = ResolveSafeSubpath(m.folder, "overrides/" + desc.map_id + ".ents");
        if (ep && std::filesystem::is_regular_file(*ep, ec)) desc.overlay_ents_path = ep;
        auto wp = ResolveSafeSubpath(m.folder, desc.map_id + ".c3world");
        if (wp && std::filesystem::is_regular_file(*wp, ec)) desc.overlay_world_path = wp;
        auto fp = ResolveSafeSubpath(m.folder, "forge_layout.json");
        if (fp && std::filesystem::is_regular_file(*fp, ec)) desc.overlay_forge_layout_path = fp;
        desc.base_cod_path = FindReadOnlyBaseCod(game_assets_root, desc.base_map);
    };

    for (auto it = mods_.rbegin(); it != mods_.rend(); ++it) {
        if (!it->enabled) continue;
        if (!it->manifest.dlmaps.empty()) {
            if (auto dp = ResolveSafeSubpath(it->folder, it->manifest.dlmaps)) {
                std::ifstream ifs(*dp);
                if (ifs.is_open()) {
                    std::ostringstream oss;
                    oss << ifs.rdbuf();
                    for (const auto& r : ParseDlmapsLines(oss.str())) {
                        if (CaseInsensitiveEq(r.map_id, map_id)) {
                            PlayableMapDescriptor desc;
                            desc.map_id = r.map_id;
                            desc.display_name = r.display_name;
                            desc.map_mode = "mp";
                            fill_common(*it, desc);
                            return desc;
                        }
                    }
                }
            }
        }
        if (!it->manifest.sp_levels.empty()) {
            if (auto sp = ResolveSafeSubpath(it->folder, it->manifest.sp_levels)) {
                std::ifstream ifs(*sp);
                if (ifs.is_open()) {
                    std::ostringstream oss;
                    oss << ifs.rdbuf();
                    for (const auto& r : ParseSpLevelsJson(oss.str(), it->manifest.id)) {
                        if (CaseInsensitiveEq(r.level_id, map_id)) {
                            PlayableMapDescriptor desc;
                            desc.map_id = r.level_id;
                            desc.display_name = r.display_name;
                            desc.base_map = r.base_map;
                            desc.map_mode = "sp";
                            fill_common(*it, desc);
                            return desc;
                        }
                    }
                }
            }
        }
        if (!it->manifest.playable_map_id.empty() && CaseInsensitiveEq(it->manifest.playable_map_id, map_id)) {
            PlayableMapDescriptor desc;
            desc.map_id = it->manifest.playable_map_id;
            desc.display_name = it->manifest.display_name;
            desc.map_mode = it->manifest.map_mode;
            fill_common(*it, desc);
            return desc;
        }
    }
    return std::nullopt;
}

std::string ModLoader::BuildMergedDlmapsText() const {
    const auto rows = CollectCustomMaps();
    std::ostringstream oss;
    for (const auto& r : rows) {
        oss << r.pack_id << '\t' << r.map_id << '\t' << r.display_name << '\t'
            << r.pak_name << '\t' << r.title << '\t' << r.location << '\t'
            << r.language << '\n';
    }
    return oss.str();
}

std::string ModLoader::BuildLobbyHandshakeDigest(bool multiplayer) const {
    std::ostringstream canonical;
    for (const auto& m : mods_) {
        if (!m.enabled) continue;
        if (multiplayer && !m.manifest.supports_mp) continue;
        if (!multiplayer && !m.manifest.supports_sp) continue;
        canonical << m.manifest.id << ':' << m.manifest.version << ':'
                  << m.manifest.mp_compat_sha256 << ';';
    }
    return ComputeSha256Hex(canonical.str());
}

}  // namespace cod3::mods
