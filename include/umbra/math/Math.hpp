#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace umbra::math {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 2.0f * kPi;
inline constexpr float kDegToRad = kPi / 180.0f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    [[nodiscard]] constexpr Vec2 operator+(Vec2 rhs) const noexcept { return {x + rhs.x, y + rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator-(Vec2 rhs) const noexcept { return {x - rhs.x, y - rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    [[nodiscard]] constexpr Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    constexpr Vec2& operator+=(Vec2 rhs) noexcept { x += rhs.x; y += rhs.y; return *this; }
    constexpr Vec2& operator-=(Vec2 rhs) noexcept { x -= rhs.x; y -= rhs.y; return *this; }
    constexpr Vec2& operator*=(float s) noexcept { x *= s; y *= s; return *this; }
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    [[nodiscard]] constexpr Vec3 operator+(Vec3 rhs) const noexcept { return {x + rhs.x, y + rhs.y, z + rhs.z}; }
    [[nodiscard]] constexpr Vec3 operator-(Vec3 rhs) const noexcept { return {x - rhs.x, y - rhs.y, z - rhs.z}; }
    [[nodiscard]] constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    [[nodiscard]] constexpr Vec3 operator*(Vec3 rhs) const noexcept { return {x * rhs.x, y * rhs.y, z * rhs.z}; }
    constexpr Vec3& operator+=(Vec3 rhs) noexcept { x += rhs.x; y += rhs.y; z += rhs.z; return *this; }
    constexpr Vec3& operator*=(float s) noexcept { x *= s; y *= s; z *= s; return *this; }
};

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    [[nodiscard]] constexpr Vec4 operator+(Vec4 rhs) const noexcept {
        return {x + rhs.x, y + rhs.y, z + rhs.z, w + rhs.w};
    }
    [[nodiscard]] constexpr Vec4 operator*(float s) const noexcept {
        return {x * s, y * s, z * s, w * s};
    }
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    [[nodiscard]] static constexpr Quat identity() noexcept { return {0.0f, 0.0f, 0.0f, 1.0f}; }

    [[nodiscard]] static Quat from_axis_angle(Vec3 axis, float radians) noexcept {
        const float len = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
        if (len <= 1e-6f) {
            return identity();
        }
        const float half = radians * 0.5f;
        const float s = std::sin(half) / len;
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
    }

    [[nodiscard]] static Quat normalize(Quat q) noexcept {
        const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (len <= 1e-6f) {
            return identity();
        }
        const float inv = 1.0f / len;
        return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
    }

    [[nodiscard]] static constexpr Quat multiply(Quat a, Quat b) noexcept {
        return {
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
        };
    }

    [[nodiscard]] static Quat slerp(Quat a, Quat b, float t) noexcept {
        float cos_theta = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        Quat b_adj = b;
        if (cos_theta < 0.0f) {
            cos_theta = -cos_theta;
            b_adj = {-b.x, -b.y, -b.z, -b.w};
        }
        if (cos_theta > 0.9995f) {
            return normalize({
                a.x + (b_adj.x - a.x) * t,
                a.y + (b_adj.y - a.y) * t,
                a.z + (b_adj.z - a.z) * t,
                a.w + (b_adj.w - a.w) * t
            });
        }
        const float theta = std::acos(std::clamp(cos_theta, -1.0f, 1.0f));
        const float sin_theta = std::sin(theta);
        const float w0 = std::sin((1.0f - t) * theta) / sin_theta;
        const float w1 = std::sin(t * theta) / sin_theta;
        return normalize({
            a.x * w0 + b_adj.x * w1,
            a.y * w0 + b_adj.y * w1,
            a.z * w0 + b_adj.z * w1,
            a.w * w0 + b_adj.w * w1
        });
    }
};

struct Mat4 {
    std::array<float, 16> m = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };

    [[nodiscard]] static constexpr Mat4 identity() noexcept { return {}; }

    [[nodiscard]] static constexpr Mat4 translation(Vec3 t) noexcept {
        Mat4 out{};
        out.m[12] = t.x;
        out.m[13] = t.y;
        out.m[14] = t.z;
        return out;
    }

    [[nodiscard]] static constexpr Mat4 scale(Vec3 s) noexcept {
        Mat4 out{};
        out.m[0] = s.x;
        out.m[5] = s.y;
        out.m[10] = s.z;
        return out;
    }

    [[nodiscard]] static Mat4 rotation_x(float radians) noexcept {
        Mat4 out{};
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        out.m[5] = c;
        out.m[6] = s;
        out.m[9] = -s;
        out.m[10] = c;
        return out;
    }

    [[nodiscard]] static Mat4 rotation_y(float radians) noexcept {
        Mat4 out{};
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        out.m[0] = c;
        out.m[2] = -s;
        out.m[8] = s;
        out.m[10] = c;
        return out;
    }

    [[nodiscard]] static Mat4 rotation_z(float radians) noexcept {
        Mat4 out{};
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        out.m[0] = c;
        out.m[1] = s;
        out.m[4] = -s;
        out.m[5] = c;
        return out;
    }

    [[nodiscard]] static Mat4 from_quat(Quat q_in) noexcept {
        const Quat q = Quat::normalize(q_in);
        const float xx = q.x * q.x;
        const float yy = q.y * q.y;
        const float zz = q.z * q.z;
        const float xy = q.x * q.y;
        const float xz = q.x * q.z;
        const float yz = q.y * q.z;
        const float wx = q.w * q.x;
        const float wy = q.w * q.y;
        const float wz = q.w * q.z;

        Mat4 out{};
        out.m[0] = 1.0f - 2.0f * (yy + zz);
        out.m[1] = 2.0f * (xy + wz);
        out.m[2] = 2.0f * (xz - wy);
        out.m[4] = 2.0f * (xy - wz);
        out.m[5] = 1.0f - 2.0f * (xx + zz);
        out.m[6] = 2.0f * (yz + wx);
        out.m[8] = 2.0f * (xz + wy);
        out.m[9] = 2.0f * (yz - wx);
        out.m[10] = 1.0f - 2.0f * (xx + yy);
        return out;
    }

    [[nodiscard]] static Mat4 from_trs(Vec3 t, Quat r, Vec3 s) noexcept {
        Mat4 rot = from_quat(r);
        rot.m[0] *= s.x; rot.m[1] *= s.x; rot.m[2] *= s.x;
        rot.m[4] *= s.y; rot.m[5] *= s.y; rot.m[6] *= s.y;
        rot.m[8] *= s.z; rot.m[9] *= s.z; rot.m[10] *= s.z;
        rot.m[12] = t.x;
        rot.m[13] = t.y;
        rot.m[14] = t.z;
        return rot;
    }

    [[nodiscard]] static constexpr Mat4 orthographic(
        float left, float right, float bottom, float top, float near_z, float far_z) noexcept {
        Mat4 out{};
        const float rl = right - left;
        const float tb = top - bottom;
        const float fn = far_z - near_z;
        out.m[0] = (rl != 0.0f) ? (2.0f / rl) : 1.0f;
        out.m[5] = (tb != 0.0f) ? (2.0f / tb) : 1.0f;
        out.m[10] = (fn != 0.0f) ? (-2.0f / fn) : -1.0f;
        out.m[12] = (rl != 0.0f) ? (-(right + left) / rl) : 0.0f;
        out.m[13] = (tb != 0.0f) ? (-(top + bottom) / tb) : 0.0f;
        out.m[14] = (fn != 0.0f) ? (-(far_z + near_z) / fn) : 0.0f;
        return out;
    }

    [[nodiscard]] static constexpr Mat4 multiply(const Mat4& a, const Mat4& b) noexcept {
        Mat4 out{};
        for (std::size_t col = 0; col < 4; ++col) {
            for (std::size_t row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (std::size_t k = 0; k < 4; ++k) {
                    sum += a.m[k * 4 + row] * b.m[col * 4 + k];
                }
                out.m[col * 4 + row] = sum;
            }
        }
        return out;
    }

    [[nodiscard]] static Mat4 inverse_affine(const Mat4& a) noexcept {
        // Invert upper-left 3x3 via cofactor matrix, then invert translation.
        const float a00 = a.m[0], a01 = a.m[4], a02 = a.m[8];
        const float a10 = a.m[1], a11 = a.m[5], a12 = a.m[9];
        const float a20 = a.m[2], a21 = a.m[6], a22 = a.m[10];

        const float c00 = a11 * a22 - a12 * a21;
        const float c01 = -(a10 * a22 - a12 * a20);
        const float c02 = a10 * a21 - a11 * a20;
        const float det = a00 * c00 + a01 * c01 + a02 * c02;
        if (std::fabs(det) < 1e-8f) {
            return identity();
        }
        const float inv_det = 1.0f / det;

        Mat4 inv{};
        inv.m[0] = c00 * inv_det;
        inv.m[1] = c01 * inv_det;
        inv.m[2] = c02 * inv_det;

        inv.m[4] = -(a01 * a22 - a02 * a21) * inv_det;
        inv.m[5] = (a00 * a22 - a02 * a20) * inv_det;
        inv.m[6] = -(a00 * a21 - a01 * a20) * inv_det;

        inv.m[8] = (a01 * a12 - a02 * a11) * inv_det;
        inv.m[9] = -(a00 * a12 - a02 * a10) * inv_det;
        inv.m[10] = (a00 * a11 - a01 * a10) * inv_det;

        const Vec3 t{a.m[12], a.m[13], a.m[14]};
        const Vec3 nt = inv.transform_dir(t);
        inv.m[12] = -nt.x;
        inv.m[13] = -nt.y;
        inv.m[14] = -nt.z;
        return inv;
    }

    [[nodiscard]] constexpr Vec3 transform_point(Vec3 p) const noexcept {
        return {
            m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
            m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
        };
    }

    [[nodiscard]] constexpr Vec3 transform_dir(Vec3 v) const noexcept {
        return {
            m[0] * v.x + m[4] * v.y + m[8] * v.z,
            m[1] * v.x + m[5] * v.y + m[9] * v.z,
            m[2] * v.x + m[6] * v.y + m[10] * v.z
        };
    }
};

[[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

struct Aabb2D {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;

    [[nodiscard]] static constexpr Aabb2D from_center_extents(Vec2 center, Vec2 half_extents) noexcept {
        return {
            center.x - half_extents.x,
            center.y - half_extents.y,
            center.x + half_extents.x,
            center.y + half_extents.y
        };
    }

    [[nodiscard]] constexpr bool overlaps(const Aabb2D& other) const noexcept {
        return min_x <= other.max_x && max_x >= other.min_x &&
               min_y <= other.max_y && max_y >= other.min_y;
    }

    [[nodiscard]] constexpr Vec2 center() const noexcept {
        return {(min_x + max_x) * 0.5f, (min_y + max_y) * 0.5f};
    }

    [[nodiscard]] constexpr Vec2 half_extents() const noexcept {
        return {(max_x - min_x) * 0.5f, (max_y - min_y) * 0.5f};
    }
};

[[nodiscard]] constexpr float clamp(float v, float lo, float hi) noexcept {
    return std::clamp(v, lo, hi);
}

[[nodiscard]] constexpr float saturate(float v) noexcept {
    return clamp(v, 0.0f, 1.0f);
}

[[nodiscard]] constexpr float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] constexpr Vec2 lerp(Vec2 a, Vec2 b, float t) noexcept {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t)};
}

[[nodiscard]] constexpr Vec3 lerp(Vec3 a, Vec3 b, float t) noexcept {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}

[[nodiscard]] constexpr float smoothstep(float edge0, float edge1, float x) noexcept {
    const float denom = edge1 - edge0;
    if (denom == 0.0f) {
        return x < edge0 ? 0.0f : 1.0f;
    }
    const float t = saturate((x - edge0) / denom);
    return t * t * (3.0f - 2.0f * t);
}

[[nodiscard]] constexpr float dot(Vec2 a, Vec2 b) noexcept { return a.x * b.x + a.y * b.y; }
[[nodiscard]] constexpr float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

[[nodiscard]] inline float length(Vec2 v) noexcept { return std::sqrt(dot(v, v)); }
[[nodiscard]] inline float length(Vec3 v) noexcept { return std::sqrt(dot(v, v)); }

[[nodiscard]] inline Vec2 normalize(Vec2 v) noexcept {
    const float len = length(v);
    return len > 1e-6f ? Vec2{v.x / len, v.y / len} : Vec2{0.0f, 0.0f};
}

[[nodiscard]] inline Vec3 normalize(Vec3 v) noexcept {
    const float len = length(v);
    return len > 1e-6f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{0.0f, 0.0f, 1.0f};
}

[[nodiscard]] constexpr Vec3 reflect(Vec3 i, Vec3 n) noexcept {
    return i - n * (2.0f * dot(i, n));
}

[[nodiscard]] inline Vec3 aces_tonemap(Vec3 x) noexcept {
    constexpr float a = 2.51f;
    constexpr float b = 0.03f;
    constexpr float c = 2.43f;
    constexpr float d = 0.59f;
    constexpr float e = 0.14f;
    auto map = [=](float v) noexcept {
        const float num = v * (a * v + b);
        const float den = v * (c * v + d) + e;
        return saturate(num / den);
    };
    return {map(x.x), map(x.y), map(x.z)};
}

[[nodiscard]] inline uint8_t linear_to_srgb_u8(float linear) noexcept {
    const float c = saturate(linear);
    const float srgb = c <= 0.0031308f ? (12.92f * c) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
    return static_cast<uint8_t>(std::lround(saturate(srgb) * 255.0f));
}

} // namespace umbra::math
