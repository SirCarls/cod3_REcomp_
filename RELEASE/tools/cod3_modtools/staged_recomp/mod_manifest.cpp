#include "mod_manifest.h"

#include <array>
#include <cctype>
#include <fstream>
#include <sstream>

namespace cod3::mods {

namespace {

std::optional<std::string> ExtractJsonString(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    size_t val_pos = pos + 1;
    while (val_pos < json.size() && std::isspace(static_cast<unsigned char>(json[val_pos]))) ++val_pos;
    if (val_pos >= json.size() || json[val_pos] != '"') return std::nullopt;
    size_t q1 = val_pos;
    if (q1 == std::string::npos) return std::nullopt;
    std::string val;
    for (size_t i = q1 + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && i + 1 < json.size()) {
            val.push_back(json[++i]);
        } else if (c == '"') {
            return val;
        } else {
            val.push_back(c);
        }
    }
    return std::nullopt;
}

std::optional<bool> ExtractJsonBool(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    while (pos + 1 < json.size() && std::isspace(static_cast<unsigned char>(json[pos + 1]))) ++pos;
    if (json.compare(pos + 1, 4, "true") == 0) return true;
    if (json.compare(pos + 1, 5, "false") == 0) return false;
    return std::nullopt;
}

std::optional<uint32_t> ExtractJsonUInt(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    while (pos + 1 < json.size() && std::isspace(static_cast<unsigned char>(json[pos + 1]))) ++pos;
    uint32_t v = 0;
    bool any = false;
    for (size_t i = pos + 1; i < json.size() && std::isdigit(static_cast<unsigned char>(json[i])); ++i) {
        v = v * 10u + static_cast<uint32_t>(json[i] - '0');
        any = true;
    }
    return any ? std::optional<uint32_t>(v) : std::nullopt;
}

std::vector<std::string> ExtractJsonStringArray(const std::string& json, const std::string& key) {
    std::vector<std::string> out;
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return out;
    size_t lb = json.find('[', pos + needle.size());
    if (lb == std::string::npos) return out;
    size_t rb = json.find(']', lb + 1);
    if (rb == std::string::npos) return out;
    size_t cur = lb + 1;
    while (cur < rb) {
        size_t q1 = json.find('"', cur);
        if (q1 == std::string::npos || q1 >= rb) break;
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 > rb) break;
        out.push_back(json.substr(q1 + 1, q2 - q1 - 1));
        cur = q2 + 1;
    }
    return out;
}

constexpr std::array<uint32_t, 64> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

uint32_t Rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

}  // namespace

bool IsSafeRelativePath(const std::string& raw_path) {
    if (raw_path.empty() || raw_path.find('\0') != std::string::npos) return false;
    std::string norm = raw_path;
    for (char& ch : norm) {
        if (ch == '\\') ch = '/';
    }
    if (norm.front() == '/') return false;
    if (norm.size() >= 2 && norm[1] == ':') return false;

    size_t i = 0;
    bool has_part = false;
    while (i < norm.size()) {
        size_t slash = norm.find('/', i);
        const std::string seg = (slash == std::string::npos) ? norm.substr(i) : norm.substr(i, slash - i);
        if (seg == "..") return false;
        if (!seg.empty() && seg != ".") {
            has_part = true;
            if (seg.back() == ':') return false;
        }
        if (slash == std::string::npos) break;
        i = slash + 1;
    }
    return has_part;
}

std::optional<std::filesystem::path> ResolveSafeSubpath(
    const std::filesystem::path& root,
    const std::string& raw_rel) {
    if (!IsSafeRelativePath(raw_rel)) return std::nullopt;
    std::string norm = raw_rel;
    for (char& ch : norm) {
        if (ch == '\\') ch = '/';
    }
    std::error_code ec;
    const auto base = std::filesystem::weakly_canonical(root, ec);
    if (ec) return std::nullopt;
    const auto cand = std::filesystem::weakly_canonical(base / std::filesystem::path(norm), ec);
    if (ec) return std::nullopt;
    const auto rel = cand.lexically_relative(base);
    if (rel.empty()) return std::nullopt;
    for (const auto& part : rel) {
        if (part == "..") return std::nullopt;
    }
    return cand;
}

std::string ComputeSha256Hex(const uint8_t* data, size_t len) {
    std::array<uint32_t, 8> h = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    const uint64_t bit_len = static_cast<uint64_t>(len) * 8ULL;
    std::vector<uint8_t> msg(data, data + len);
    msg.push_back(0x80u);
    while ((msg.size() % 64) != 56) msg.push_back(0x00u);
    for (int s = 56; s >= 0; s -= 8) msg.push_back(static_cast<uint8_t>((bit_len >> s) & 0xFFu));

    std::array<uint32_t, 64> w{};
    for (size_t off = 0; off < msg.size(); off += 64) {
        for (size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(msg[off + i * 4 + 3]);
        }
        for (size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (size_t i = 0; i < 64; ++i) {
            const uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = hh + S1 + ch + kSha256K[i] + w[i];
            const uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;
            hh = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < 8; ++i) {
        for (int b = 7; b >= 0; --b) {
            out[i * 8 + static_cast<size_t>(7 - b)] = kHex[(h[i] >> (b * 4)) & 0xFu];
        }
    }
    return out;
}

std::string ComputeSha256Hex(const std::string& text) {
    return ComputeSha256Hex(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

bool ParseModManifestJson(const std::string& json_text, ModManifest& out, std::string& error) {
    out = ModManifest{};
    auto id = ExtractJsonString(json_text, "id");
    if (!id || !IsSafeRelativePath(*id)) {
        error = "mod.json missing valid safe 'id'";
        return false;
    }
    out.id = *id;
    out.kind = ExtractJsonString(json_text, "kind").value_or("mod");
    out.mod_type = ExtractJsonString(json_text, "mod_type").value_or("mod");
    out.display_name = ExtractJsonString(json_text, "display_name").value_or(out.id);
    out.author = ExtractJsonString(json_text, "author").value_or("Modder");
    out.version = ExtractJsonString(json_text, "version").value_or("1.0.0");
    out.archive = ExtractJsonString(json_text, "archive").value_or("");
    out.playable_map_id = ExtractJsonString(json_text, "playable_map_id").value_or("");
    out.base_map = ExtractJsonString(json_text, "base_map").value_or("");
    out.is_map_variant = ExtractJsonBool(json_text, "is_map_variant").value_or(!out.base_map.empty());
    out.map_mode = ExtractJsonString(json_text, "map_mode").value_or("mp");
    out.dlmaps = ExtractJsonString(json_text, "dlmaps").value_or("");
    out.sp_levels = ExtractJsonString(json_text, "sp_levels").value_or("");
    out.mp_compat_sha256 = ExtractJsonString(json_text, "mp_compat_sha256").value_or("");
    out.forge_objects_count = ExtractJsonUInt(json_text, "forge_objects_count").value_or(0);
    out.scripts = ExtractJsonStringArray(json_text, "scripts");
    out.sound_banks = ExtractJsonStringArray(json_text, "sound_banks");
    out.gametypes = ExtractJsonStringArray(json_text, "gametypes");
    out.supports_sp = ExtractJsonBool(json_text, "supports_sp").value_or(true);
    out.supports_mp = ExtractJsonBool(json_text, "supports_mp").value_or(true);
    out.fps_independent = ExtractJsonBool(json_text, "fps_independent").value_or(true);
    out.max_local_players = ExtractJsonUInt(json_text, "max_local_players").value_or(4);
    if (out.max_local_players < 1 || out.max_local_players > kMaxLocalPlayers) {
        error = "max_local_players must be 1..4";
        return false;
    }
    if (!out.playable_map_id.empty() && !IsSafeRelativePath(out.playable_map_id)) {
        error = "unsafe playable_map_id in mod.json";
        return false;
    }
    if (!out.base_map.empty() && !IsSafeRelativePath(out.base_map)) {
        error = "unsafe base_map in mod.json";
        return false;
    }
    if (!out.archive.empty() && !IsSafeRelativePath(out.archive)) {
        error = "unsafe archive path in mod.json";
        return false;
    }
    if (!out.dlmaps.empty() && !IsSafeRelativePath(out.dlmaps)) {
        error = "unsafe dlmaps path in mod.json";
        return false;
    }
    if (!out.sp_levels.empty() && !IsSafeRelativePath(out.sp_levels)) {
        error = "unsafe sp_levels path in mod.json";
        return false;
    }
    for (const auto& s : out.scripts) {
        if (!IsSafeRelativePath(s)) {
            error = "unsafe script path in mod.json";
            return false;
        }
    }
    for (const auto& w : out.sound_banks) {
        if (!IsSafeRelativePath(w)) {
            error = "unsafe sound_bank path in mod.json";
            return false;
        }
    }
    return true;
}

bool LoadModManifestFile(const std::filesystem::path& path, ModManifest& out, std::string& error) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        error = "unable to open mod.json";
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return ParseModManifestJson(oss.str(), out, error);
}

}  // namespace cod3::mods
