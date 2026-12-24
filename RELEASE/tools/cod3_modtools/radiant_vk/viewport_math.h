// Portable C++23 3D camera, Z-up projection, ray-AABB picking & snapping helpers for radiant_vk.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace cod3::radiant {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

inline float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline Vec3 Normalize(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    if (len < 1e-6f) return {0.0f, 0.0f, 1.0f};
    return {v.x / len, v.y / len, v.z / len};
}

inline float SnapToGrid(float value, int grid_size) {
    if (grid_size <= 1) return value;
    const float g = static_cast<float>(grid_size);
    return std::round(value / g) * g;
}

struct Mat4 {
    std::array<float, 16> m{};
};

struct Camera3D {
    Vec3 position{-420.0f, -420.0f, 260.0f};
    float yaw_deg = 45.0f;
    float pitch_deg = -22.0f;
    float fov_deg = 70.0f;

    void Basis(Vec3& fwd, Vec3& right, Vec3& up) const {
        constexpr float kPi = 3.14159265358979323846f;
        const float yaw = yaw_deg * (kPi / 180.0f);
        const float pitch = pitch_deg * (kPi / 180.0f);
        const float cp = std::cos(pitch), sp = std::sin(pitch);
        const float cy = std::cos(yaw), sy = std::sin(yaw);
        fwd = Normalize({cp * cy, cp * sy, sp});
        right = Normalize({sy, -cy, 0.0f});
        up = Cross(right, fwd);
    }

    void MoveLocal(float forward, float strafe, float climb) {
        Vec3 f, r, u;
        Basis(f, r, u);
        position = position + f * forward + r * strafe;
        position.z += climb;
    }

    Mat4 BuildViewProjection(float aspect, float near_plane = 4.0f, float far_plane = 16384.0f) const {
        constexpr float kPi = 3.14159265358979323846f;
        Vec3 f, r, u;
        Basis(f, r, u);
        const float t = std::tan(fov_deg * (kPi / 360.0f));
        const float fy = 1.0f / t;
        const float fx = fy / std::max(aspect, 0.1f);
        const float a = far_plane / (far_plane - near_plane);
        const float b = (-near_plane * far_plane) / (far_plane - near_plane);

        // Column-major Vulkan clip matrix (Z in [0, 1], Y flipped for Vulkan NDC)
        Mat4 out{};
        out.m[0] = r.x * fx;  out.m[4] = r.y * fx;  out.m[8]  = r.z * fx;  out.m[12] = -Dot(r, position) * fx;
        out.m[1] = -u.x * fy; out.m[5] = -u.y * fy; out.m[9]  = -u.z * fy; out.m[13] = Dot(u, position) * fy;
        out.m[2] = f.x * a;   out.m[6] = f.y * a;   out.m[10] = f.z * a;   out.m[14] = -Dot(f, position) * a + b;
        out.m[3] = f.x;       out.m[7] = f.y;       out.m[11] = f.z;       out.m[15] = -Dot(f, position);
        return out;
    }
};

struct Ray {
    Vec3 origin;
    Vec3 dir;
};

inline std::optional<float> IntersectRayAABB(const Ray& ray, const Vec3& bmin, const Vec3& bmax) {
    float tmin = 0.0f;
    float tmax = 1e9f;
    const float o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float d[3] = {ray.dir.x, ray.dir.y, ray.dir.z};
    const float lo[3] = {bmin.x, bmin.y, bmin.z};
    const float hi[3] = {bmax.x, bmax.y, bmax.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-6f) {
            if (o[i] < lo[i] || o[i] > hi[i]) return std::nullopt;
        } else {
            const float inv = 1.0f / d[i];
            float t1 = (lo[i] - o[i]) * inv;
            float t2 = (hi[i] - o[i]) * inv;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return std::nullopt;
        }
    }
    return tmin;
}

}  // namespace cod3::radiant
