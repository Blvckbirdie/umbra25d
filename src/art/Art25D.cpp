#include "umbra/art/Art25D.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace umbra::art {

namespace {

using umbra::math::Vec2;
using umbra::math::Vec3;
using umbra::math::Vec4;
using umbra::math::clamp;
using umbra::math::dot;
using umbra::math::length;
using umbra::math::lerp;
using umbra::math::normalize;
using umbra::math::saturate;
using umbra::math::smoothstep;

struct PixelSurface {
    Vec3 albedo{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    float depth = 0.5f;
    float roughness = 0.5f;
    float metallic = 0.0f;
    float ao = 1.0f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
};

[[nodiscard]] float hash21(float x, float y) noexcept {
    const float h = std::sin(x * 127.1f + y * 311.7f) * 43758.5453123f;
    return h - std::floor(h);
}

[[nodiscard]] float value_noise_2d(float x, float y) noexcept {
    const float ix = std::floor(x);
    const float iy = std::floor(y);
    const float fx = x - ix;
    const float fy = y - iy;
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);

    const float a = hash21(ix, iy);
    const float b = hash21(ix + 1.0f, iy);
    const float c = hash21(ix, iy + 1.0f);
    const float d = hash21(ix + 1.0f, iy + 1.0f);

    return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
}

[[nodiscard]] float fbm_2d(float x, float y) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    for (int i = 0; i < 3; ++i) {
        sum += amp * value_noise_2d(x * freq, y * freq);
        freq *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

[[nodiscard]] Vec2 rotate_2d(Vec2 p, float radians) noexcept {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

struct CapsuleHit {
    bool hit = false;
    float t = 0.0f;         // Parameter along segment [0, 1]
    float radial = 0.0f;    // Signed lateral offset normalized to [-1, 1]
    float nz = 0.0f;        // Hemisphere/cylinder surface z in [0, 1]
    Vec2 normal_xy{};       // 2D outward normal direction scaled by radial
};

[[nodiscard]] CapsuleHit eval_capsule(Vec2 p, Vec2 a, Vec2 b, float radius) noexcept {
    CapsuleHit out{};
    if (radius <= 1e-6f) {
        return out;
    }
    const Vec2 ab = b - a;
    const float ab_len_sq = dot(ab, ab);
    const float t = ab_len_sq > 1e-8f ? saturate(dot(p - a, ab) / ab_len_sq) : 0.0f;
    const Vec2 closest = a + ab * t;
    const Vec2 diff = p - closest;
    const float dist = length(diff);
    if (dist > radius) {
        return out;
    }
    const float r_norm = dist / radius;
    const float nz = std::sqrt(std::max(0.0f, 1.0f - r_norm * r_norm));
    const Vec2 dir = normalize(ab);
    const Vec2 perp{-dir.y, dir.x};
    const float signed_side = dot(diff, perp) / radius;

    out.hit = true;
    out.t = t;
    out.radial = clamp(signed_side, -1.0f, 1.0f);
    out.nz = nz;
    out.normal_xy = diff / radius;
    return out;
}

[[nodiscard]] Vec2 catmull_rom_vec2(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    const Vec2 c0 = p1 * 2.0f;
    const Vec2 c1 = (p2 - p0) * t;
    const Vec2 c2 = (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2;
    const Vec2 c3 = (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3;
    return (c0 + c1 + c2 + c3) * 0.5f;
}

[[nodiscard]] float catmull_rom_scalar(float p0, float p1, float p2, float p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

void plot_surface(
    MultiLayerSprite25D& sprite,
    std::vector<float>& zbuf,
    std::size_t idx,
    const PixelSurface& surf) noexcept {
    const float d = saturate(surf.depth);
    if (d < zbuf[idx]) {
        return;
    }
    zbuf[idx] = d;
    sprite.albedo_rgba[idx] = {surf.albedo.x, surf.albedo.y, surf.albedo.z, 1.0f};
    sprite.normal_xyz[idx] = normalize(surf.normal);
    sprite.drmo[idx] = {d, clamp(surf.roughness, 0.04f, 1.0f), saturate(surf.metallic), saturate(surf.ao)};
    sprite.emissive_rgb[idx] = surf.emissive;
}

} // namespace

void MultiLayerSprite25D::resize(uint32_t w, uint32_t h) {
    width = w;
    height = h;
    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    albedo_rgba.assign(total, Vec4{0.0f, 0.0f, 0.0f, 0.0f});
    normal_xyz.assign(total, Vec3{0.0f, 0.0f, 1.0f});
    drmo.assign(total, Vec4{0.5f, 0.5f, 0.0f, 1.0f});
    emissive_rgb.assign(total, Vec3{0.0f, 0.0f, 0.0f});
}

bool MultiLayerSprite25D::valid() const noexcept {
    const std::size_t total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    return width > 0 && height > 0 &&
           albedo_rgba.size() == total &&
           normal_xyz.size() == total &&
           drmo.size() == total &&
           emissive_rgb.size() == total;
}

SpriteSample25D MultiLayerSprite25D::sample_nearest(float u, float v) const noexcept {
    SpriteSample25D out{};
    sample_nearest(u, v, out.albedo_rgba, out.normal_xyz, out.drmo, out.emissive_rgb);
    return out;
}

void MultiLayerSprite25D::sample_nearest(
    float u,
    float v,
    Vec4& out_albedo,
    Vec3& out_normal,
    Vec4& out_drmo,
    Vec3& out_emissive) const noexcept {
    if (!valid()) {
        out_albedo = {0.0f, 0.0f, 0.0f, 0.0f};
        out_normal = {0.0f, 0.0f, 1.0f};
        out_drmo = {0.5f, 0.5f, 0.0f, 1.0f};
        out_emissive = {0.0f, 0.0f, 0.0f};
        return;
    }

    const float cu = std::isfinite(u) ? saturate(u) : 0.0f;
    const float cv = std::isfinite(v) ? saturate(v) : 0.0f;
    const float max_x = static_cast<float>(width - 1u);
    const float max_y = static_cast<float>(height - 1u);
    const long long rx = std::llround(cu * max_x);
    const long long ry = std::llround(cv * max_y);
    const uint32_t px = static_cast<uint32_t>(
        std::clamp<long long>(rx, 0LL, static_cast<long long>(width - 1u)));
    const uint32_t py = static_cast<uint32_t>(
        std::clamp<long long>(ry, 0LL, static_cast<long long>(height - 1u)));
    const std::size_t idx =
        static_cast<std::size_t>(py) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px);

    out_albedo = albedo_rgba[idx];
    out_normal = normal_xyz[idx];
    out_drmo = drmo[idx];
    out_emissive = emissive_rgb[idx];
}

MultiLayerSprite25D ProceduralArtFactory::create_shadow_hunter_sprite(
    uint32_t w,
    uint32_t h,
    float anim_phase,
    bool attacking) {
    MultiLayerSprite25D sprite{};
    if (w == 0 || h == 0) {
        return sprite;
    }
    sprite.resize(w, h);
    std::vector<float> zbuf(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1.0f);

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const float phase = anim_phase;
    const float stride = attacking ? 0.45f : std::sin(phase);
    const float bob = attacking ? -0.015f : std::abs(std::cos(phase)) * 0.018f;
    const float cloak_sway = std::sin(phase * 1.35f) * 0.032f + (attacking ? -0.055f : 0.0f);

    // Coordinate space: x in [-0.5 * aspect, +0.5 * aspect], y in [0, 1] (0=feet, 1=top)
    const Vec2 torso_c{0.00f + (attacking ? 0.03f : 0.0f), 0.56f + bob};
    const Vec2 head_c{torso_c.x + (attacking ? 0.03f : 0.01f), 0.80f + bob};
    const Vec2 shoulder_l{torso_c.x - 0.125f, 0.68f + bob};
    const Vec2 shoulder_r{torso_c.x + 0.120f, 0.67f + bob};

    // Legs kinematics
    const Vec2 hip_l{torso_c.x - 0.055f, 0.41f + bob};
    const Vec2 hip_r{torso_c.x + 0.055f, 0.41f + bob};
    const Vec2 knee_l{hip_l.x - 0.04f - stride * 0.065f, 0.23f + bob * 0.5f};
    const Vec2 knee_r{hip_r.x + 0.04f + stride * 0.070f, 0.23f + bob * 0.5f};
    const Vec2 foot_l{knee_l.x - 0.02f - stride * 0.055f, 0.055f};
    const Vec2 foot_r{knee_r.x + 0.03f + stride * 0.055f, 0.055f};

    // Weapon hand & greatsword geometry
    const Vec2 hand_l{shoulder_l.x - 0.07f, 0.50f + bob - stride * 0.03f};
    const Vec2 hand_r = attacking
                            ? Vec2{torso_c.x + 0.19f, 0.62f + bob}
                            : Vec2{torso_c.x + 0.145f, 0.50f + bob + std::sin(phase) * 0.025f};
    const float sword_angle = attacking
                                  ? (-0.28f + std::sin(phase * 2.0f) * 0.12f)
                                  : (0.78f + std::sin(phase) * 0.08f);
    const Vec2 sword_dir{std::cos(sword_angle), std::sin(sword_angle)};
    const Vec2 sword_perp{-sword_dir.y, sword_dir.x};
    const Vec2 pommel = hand_r - sword_dir * 0.11f;
    const Vec2 guard_c = hand_r + sword_dir * 0.045f;
    const Vec2 blade_tip = guard_c + sword_dir * (attacking ? 0.56f : 0.48f);

    for (uint32_t py = 0; py < h; ++py) {
        const float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(h);
        const float y = 1.0f - v;
        for (uint32_t px = 0; px < w; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(w);
            const float x = (u - 0.5f) * aspect;
            const Vec2 p{x, y};
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px);

            const float micro_grain = fbm_2d(u * 18.0f, v * 26.0f);

            // 1. Tattered dark cloak behind body (analytical wavy folds + frayed hem)
            if (y <= 0.72f + bob && y >= 0.06f) {
                const float t_y = saturate((0.72f + bob - y) / 0.64f);
                const float wind_shift = -t_y * t_y * (0.14f - cloak_sway) +
                                         std::sin(t_y * 7.5f - phase * 2.2f) * 0.022f * t_y;
                const float center_x = torso_c.x - 0.03f + wind_shift;
                const float half_w = lerp(0.115f, 0.245f, t_y);
                const float local_x = x - center_x;
                const float fray = 0.045f * std::sin(local_x * 58.0f + 1.1f) +
                                   0.030f * std::cos(local_x * 97.0f - 0.7f);
                const float min_hem_y = 0.085f + std::max(0.0f, fray);

                if (std::abs(local_x) <= half_w && y >= min_hem_y) {
                    const float nx_ratio = local_x / std::max(half_w, 1e-4f);
                    const float fold_arg = nx_ratio * 9.5f + std::sin(y * 9.0f - phase * 2.0f) * 0.85f;
                    const float fold = std::sin(fold_arg);
                    const float fold_dx = std::cos(fold_arg) * 0.55f;
                    const float edge_fade = smoothstep(1.0f, 0.75f, std::abs(nx_ratio));

                    PixelSurface s{};
                    s.depth = 0.28f + 0.08f * (1.0f - t_y) + 0.045f * fold * edge_fade;
                    s.normal = normalize(Vec3{nx_ratio * 0.45f + fold_dx, 0.14f - t_y * 0.18f, 0.88f});
                    const float cloth_shade = 0.78f + 0.22f * fold + 0.08f * micro_grain;
                    s.albedo = Vec3{0.055f, 0.058f, 0.092f} * cloth_shade;
                    // Subtle crimson inner lining peek near bottom edge
                    if (y < min_hem_y + 0.035f) {
                        s.albedo = lerp(s.albedo, Vec3{0.18f, 0.03f, 0.05f}, 0.55f);
                    }
                    s.roughness = 0.84f + 0.08f * micro_grain;
                    s.metallic = 0.06f;
                    s.ao = 0.62f + 0.35f * (0.5f + 0.5f * fold);
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 2. Back leg & front leg with armored greaves
            auto draw_leg = [&](Vec2 hip, Vec2 knee, Vec2 foot, float depth_bias) {
                const CapsuleHit thigh = eval_capsule(p, hip, knee, 0.050f);
                if (thigh.hit) {
                    PixelSurface s{};
                    s.depth = depth_bias + thigh.nz * 0.09f;
                    s.normal = normalize(Vec3{thigh.normal_xy.x * 0.85f, thigh.normal_xy.y * 0.35f, thigh.nz});
                    s.albedo = Vec3{0.085f, 0.090f, 0.125f} * (0.85f + 0.15f * micro_grain);
                    s.roughness = 0.62f;
                    s.metallic = 0.32f;
                    s.ao = 0.72f + 0.28f * thigh.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }

                const CapsuleHit shin = eval_capsule(p, knee, foot, 0.044f);
                if (shin.hit) {
                    const float plate_ridge = smoothstep(0.35f, 0.0f, std::abs(shin.radial));
                    PixelSurface s{};
                    s.depth = depth_bias + 0.02f + shin.nz * 0.10f + plate_ridge * 0.015f;
                    s.normal = normalize(Vec3{shin.normal_xy.x * 0.92f, shin.normal_xy.y * 0.25f + 0.1f, shin.nz});
                    s.albedo = lerp(Vec3{0.12f, 0.135f, 0.175f}, Vec3{0.25f, 0.28f, 0.34f}, plate_ridge * 0.65f);
                    s.roughness = lerp(0.34f, 0.18f, plate_ridge);
                    s.metallic = 0.88f;
                    s.ao = 0.75f + 0.25f * shin.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }

                // Knee guard dome
                const Vec2 kd = (p - knee) / 0.048f;
                const float kr2 = dot(kd, kd);
                if (kr2 <= 1.0f) {
                    const float kz = std::sqrt(std::max(0.0f, 1.0f - kr2));
                    PixelSurface s{};
                    s.depth = depth_bias + 0.04f + kz * 0.11f;
                    s.normal = normalize(Vec3{kd.x * 0.9f, kd.y * 0.9f, kz});
                    s.albedo = Vec3{0.22f, 0.24f, 0.30f};
                    s.roughness = 0.22f;
                    s.metallic = 0.93f;
                    s.ao = 0.80f + 0.20f * kz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_leg(hip_l, knee_l, foot_l, 0.43f);
            draw_leg(hip_r, knee_r, foot_r, 0.49f);

            // 3. Back arm
            const CapsuleHit back_arm = eval_capsule(p, shoulder_l, hand_l, 0.040f);
            if (back_arm.hit) {
                PixelSurface s{};
                s.depth = 0.47f + back_arm.nz * 0.09f;
                s.normal = normalize(Vec3{back_arm.normal_xy.x * 0.85f, back_arm.normal_xy.y * 0.55f, back_arm.nz});
                s.albedo = Vec3{0.11f, 0.12f, 0.16f};
                s.roughness = 0.38f;
                s.metallic = 0.78f;
                s.ao = 0.74f + 0.26f * back_arm.nz;
                plot_surface(sprite, zbuf, idx, s);
            }

            // 4. Sculpted Gothic Cuirass (Chestplate) with analytical 3D ellipsoid + chevron ribs
            {
                const Vec2 td{(p.x - torso_c.x) / 0.128f, (p.y - torso_c.y) / 0.165f};
                // Taper waist slightly toward lower torso
                const float waist_taper = lerp(0.76f, 1.08f, saturate((td.y + 1.0f) * 0.5f));
                const Vec2 td_shaped{td.x / waist_taper, td.y};
                const float tr2 = dot(td_shaped, td_shaped);
                if (tr2 <= 1.0f) {
                    const float tz = std::sqrt(std::max(0.0f, 1.0f - tr2));
                    const float sternum = smoothstep(0.24f, 0.0f, std::abs(td_shaped.x));
                    const float chevron = std::sin((td.y * 10.5f - std::abs(td_shaped.x) * 4.5f));
                    const float rib_bump = 0.5f + 0.5f * chevron;
                    const bool is_belt = (p.y > torso_c.y - 0.145f && p.y < torso_c.y - 0.095f);

                    PixelSurface s{};
                    s.depth = 0.55f + tz * 0.16f + sternum * 0.025f;
                    const float bevel_x = (td_shaped.x >= 0.0f ? 0.22f : -0.22f) * sternum;
                    s.normal = normalize(Vec3{
                        td_shaped.x * 0.82f + bevel_x,
                        td_shaped.y * 0.55f + chevron * 0.12f,
                        tz});
                    if (is_belt) {
                        const bool buckle = std::abs(td_shaped.x) < 0.26f;
                        s.albedo = buckle ? Vec3{0.34f, 0.31f, 0.24f} : Vec3{0.09f, 0.07f, 0.08f};
                        s.metallic = buckle ? 0.94f : 0.35f;
                        s.roughness = buckle ? 0.22f : 0.65f;
                    } else {
                        const Vec3 base_steel = Vec3{0.13f, 0.145f, 0.195f};
                        const Vec3 edge_steel = Vec3{0.27f, 0.30f, 0.37f};
                        s.albedo = lerp(base_steel, edge_steel, sternum * 0.55f + rib_bump * 0.20f);
                        s.metallic = 0.90f;
                        s.roughness = clamp(0.28f - sternum * 0.08f + micro_grain * 0.07f, 0.14f, 0.45f);
                    }
                    s.ao = 0.68f + 0.32f * tz;
                    // Subtle arcane chest core ember
                    const float core_d = length(Vec2{td_shaped.x * 1.6f, (td.y - 0.22f) * 2.2f});
                    if (core_d < 0.28f) {
                        const float glow = smoothstep(0.28f, 0.0f, core_d);
                        s.emissive = Vec3{1.8f, 0.22f, 0.16f} * (glow * glow);
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 5. Layered Spiked Pauldrons (3D spherical curvature + metallic trim)
            auto draw_pauldron = [&](Vec2 center, float dir_x, float base_depth) {
                const Vec2 q = rotate_2d(p - center, -dir_x * 0.22f);
                const Vec2 e{q.x / 0.095f, q.y / 0.072f};
                const float r2 = dot(e, e);
                const bool spike = (q.x * dir_x > 0.02f) && (q.x * dir_x < 0.135f) &&
                                   (std::abs(q.y - 0.025f - (q.x * dir_x) * 0.28f) < (0.042f * (1.0f - (q.x * dir_x) / 0.14f)));
                if (r2 <= 1.0f || spike) {
                    const float z_sphere = r2 <= 1.0f ? std::sqrt(std::max(0.0f, 1.0f - r2)) : 0.45f;
                    const float rim_trim = r2 <= 1.0f ? smoothstep(0.62f, 0.96f, r2) : 0.85f;
                    PixelSurface s{};
                    s.depth = base_depth + z_sphere * 0.15f;
                    s.normal = normalize(Vec3{
                        r2 <= 1.0f ? e.x * 0.95f : dir_x * 0.72f,
                        r2 <= 1.0f ? e.y * 0.85f + 0.22f : 0.55f,
                        std::max(0.25f, z_sphere)});
                    s.albedo = lerp(Vec3{0.14f, 0.155f, 0.21f}, Vec3{0.34f, 0.37f, 0.45f}, rim_trim);
                    s.metallic = 0.95f;
                    s.roughness = lerp(0.26f, 0.14f, rim_trim);
                    s.ao = 0.75f + 0.25f * z_sphere;
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_pauldron(shoulder_l, -1.0f, 0.60f);
            draw_pauldron(shoulder_r, 1.0f, 0.65f);

            // 6. Gothic Helmet (spherical dome + crest + HDR glowing crimson visor)
            {
                const Vec2 hd{(p.x - head_c.x) / 0.088f, (p.y - head_c.y) / 0.105f};
                const float hr2 = dot(hd, hd);
                // Helmet crest fin on top
                const bool crest = (std::abs(p.x - head_c.x + 0.01f) < 0.018f) &&
                                   (p.y >= head_c.y + 0.055f && p.y <= head_c.y + 0.148f);
                // Swept dark horns on helmet sides
                const bool horn_l =
                    eval_capsule(p, head_c + Vec2{-0.055f, 0.055f}, head_c + Vec2{-0.115f, 0.145f}, 0.018f).hit;
                const bool horn_r =
                    eval_capsule(p, head_c + Vec2{0.055f, 0.055f}, head_c + Vec2{0.108f, 0.138f}, 0.017f).hit;

                if (crest || horn_l || horn_r) {
                    PixelSurface s{};
                    s.depth = 0.68f;
                    const float side = horn_l ? -0.65f : (horn_r ? 0.65f : 0.0f);
                    s.normal = normalize(Vec3{side, 0.55f, 0.72f});
                    s.albedo = crest ? Vec3{0.30f, 0.33f, 0.40f} : Vec3{0.12f, 0.11f, 0.15f};
                    s.metallic = crest ? 0.95f : 0.65f;
                    s.roughness = crest ? 0.18f : 0.35f;
                    s.ao = 0.85f;
                    plot_surface(sprite, zbuf, idx, s);
                }

                if (hr2 <= 1.0f) {
                    const float hz = std::sqrt(std::max(0.0f, 1.0f - hr2));
                    const float center_ridge = smoothstep(0.22f, 0.0f, std::abs(hd.x - 0.14f));

                    // Visor V-slit slightly angled toward facing direction (+X)
                    const float visor_x = hd.x - 0.16f;
                    const float visor_y = hd.y + 0.04f - std::abs(visor_x) * 0.20f;
                    const float visor_dist = std::max(std::abs(visor_x) - 0.42f, std::abs(visor_y) * 3.8f - 0.36f);
                    const bool in_visor_slit = (visor_x > -0.45f && visor_x < 0.52f && std::abs(visor_y) < 0.11f);
                    const float visor_glow = smoothstep(0.32f, 0.0f, std::max(0.0f, visor_dist));

                    PixelSurface s{};
                    s.depth = 0.67f + hz * 0.16f + center_ridge * 0.018f;
                    s.normal = normalize(Vec3{
                        hd.x * 0.95f + (hd.x > 0.14f ? 0.15f : -0.15f) * center_ridge,
                        hd.y * 0.88f,
                        hz});

                    if (in_visor_slit) {
                        s.albedo = Vec3{0.04f, 0.01f, 0.01f};
                        s.metallic = 0.1f;
                        s.roughness = 0.25f;
                        s.ao = 0.35f;
                        const float eye_core = smoothstep(0.11f, 0.0f, std::abs(visor_y)) *
                                               smoothstep(0.55f, 0.08f, std::abs(visor_x - 0.06f));
                        // HDR crimson visor emissive
                        s.emissive = Vec3{4.6f, 0.28f, 0.16f} * (0.55f + 0.95f * eye_core);
                    } else {
                        s.albedo = lerp(Vec3{0.14f, 0.155f, 0.205f}, Vec3{0.31f, 0.34f, 0.42f}, center_ridge * 0.6f);
                        s.metallic = 0.94f;
                        s.roughness = clamp(0.22f - center_ridge * 0.07f + micro_grain * 0.06f, 0.12f, 0.36f);
                        s.ao = 0.72f + 0.28f * hz;
                        // Subtle red glow spill around the visor rim
                        if (visor_glow > 0.01f) {
                            s.emissive = Vec3{1.15f, 0.09f, 0.06f} * (visor_glow * visor_glow * 0.45f);
                        }
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 7. Front arm & gauntlet
            const CapsuleHit front_arm = eval_capsule(p, shoulder_r, hand_r, 0.042f);
            if (front_arm.hit) {
                const bool is_gauntlet = front_arm.t > 0.55f;
                PixelSurface s{};
                s.depth = 0.70f + front_arm.nz * 0.11f;
                s.normal = normalize(Vec3{front_arm.normal_xy.x * 0.90f, front_arm.normal_xy.y * 0.55f, front_arm.nz});
                s.albedo = is_gauntlet ? Vec3{0.22f, 0.24f, 0.30f} : Vec3{0.13f, 0.14f, 0.18f};
                s.metallic = is_gauntlet ? 0.94f : 0.72f;
                s.roughness = is_gauntlet ? 0.20f : 0.36f;
                s.ao = 0.78f + 0.22f * front_arm.nz;
                plot_surface(sprite, zbuf, idx, s);
            }

            // 8. Dark-Fantasy Greatsword (faceted bevel normal + HDR glowing edge & runes)
            {
                // Grip & pommel
                const CapsuleHit grip = eval_capsule(p, pommel, guard_c, 0.016f);
                if (grip.hit) {
                    PixelSurface s{};
                    s.depth = 0.79f + grip.nz * 0.06f;
                    s.normal = normalize(Vec3{grip.normal_xy.x, grip.normal_xy.y, grip.nz});
                    s.albedo = Vec3{0.16f, 0.10f, 0.10f};
                    s.metallic = 0.45f;
                    s.roughness = 0.55f;
                    s.ao = 0.85f;
                    plot_surface(sprite, zbuf, idx, s);
                }

                // Gothic crossguard
                const Vec2 guard_a = guard_c - sword_perp * 0.072f;
                const Vec2 guard_b = guard_c + sword_perp * 0.072f;
                const CapsuleHit guard = eval_capsule(p, guard_a, guard_b, 0.018f);
                if (guard.hit) {
                    PixelSurface s{};
                    s.depth = 0.83f + guard.nz * 0.08f;
                    s.normal = normalize(Vec3{guard.normal_xy.x * 0.85f, guard.normal_xy.y * 0.85f, guard.nz});
                    s.albedo = Vec3{0.34f, 0.31f, 0.24f};
                    s.metallic = 0.95f;
                    s.roughness = 0.20f;
                    s.ao = 0.88f;
                    plot_surface(sprite, zbuf, idx, s);
                }

                // Long beveled blade
                const Vec2 rel = p - guard_c;
                const float along = dot(rel, sword_dir);
                const float across = dot(rel, sword_perp);
                const float blade_len = length(blade_tip - guard_c);
                if (along >= 0.0f && along <= blade_len) {
                    const float u_len = along / std::max(blade_len, 1e-4f);
                    const float half_w = lerp(0.036f, 0.028f, smoothstep(0.0f, 0.76f, u_len)) *
                                         smoothstep(1.0f, 0.78f, u_len);
                    if (std::abs(across) <= half_w && half_w > 1e-4f) {
                        const float side_norm = across / half_w; // [-1, 1]
                        const float ridge = 1.0f - std::abs(side_norm);
                        const float sign_s = side_norm >= 0.0f ? 1.0f : -1.0f;

                        // Analytical diamond-bevel normal for crisp specular glint
                        const Vec2 bevel_xy = sword_perp * (sign_s * 0.58f) + sword_dir * (u_len > 0.78f ? 0.35f : 0.05f);
                        PixelSurface s{};
                        s.depth = 0.84f + ridge * 0.11f;
                        s.normal = normalize(Vec3{bevel_xy.x, bevel_xy.y, 0.78f});
                        s.albedo = lerp(Vec3{0.46f, 0.50f, 0.58f}, Vec3{0.20f, 0.23f, 0.30f}, ridge * 0.75f);
                        s.metallic = 0.98f;
                        s.roughness = lerp(0.11f, 0.20f, ridge);
                        s.ao = 0.90f + 0.10f * ridge;

                        // Bright HDR edge glow + pulsing rune fuller along blade core
                        const float edge_mask = smoothstep(0.62f, 0.98f, std::abs(side_norm));
                        const float rune_pulse =
                            smoothstep(0.24f, 0.0f, std::abs(side_norm)) *
                            smoothstep(0.12f, 0.22f, u_len) * smoothstep(0.75f, 0.62f, u_len) *
                            (0.55f + 0.45f * std::sin(u_len * 36.0f - phase * 4.0f));
                        const float attack_boost = attacking ? 2.2f : 1.0f;
                        const Vec3 edge_col = attacking ? Vec3{3.6f, 0.65f, 0.38f} : Vec3{1.45f, 0.48f, 0.35f};
                        const Vec3 rune_col = Vec3{2.4f, 0.32f, 0.22f};
                        s.emissive = edge_col * (edge_mask * attack_boost) + rune_col * (rune_pulse * attack_boost);
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }
            }
        }
    }

    return sprite;
}

MultiLayerSprite25D ProceduralArtFactory::create_gothic_pillar_sprite(uint32_t w, uint32_t h) {
    MultiLayerSprite25D sprite{};
    if (w == 0 || h == 0) {
        return sprite;
    }
    sprite.resize(w, h);
    std::vector<float> zbuf(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1.0f);

    for (uint32_t py = 0; py < h; ++py) {
        const float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(h);
        const float y = 1.0f - v; // 0 = base, 1 = capital top
        for (uint32_t px = 0; px < w; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(w);
            const float sx = (u - 0.5f) * 2.0f; // [-1, 1]
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px);

            // Profile width of gothic stone pillar: stepped plinth, fluted shaft, ornate capital
            float half_w = 0.62f;
            bool is_shaft = false;
            bool is_molding = false;

            if (y < 0.07f) {
                half_w = 0.94f;
                is_molding = true;
            } else if (y < 0.13f) {
                half_w = 0.80f;
                is_molding = true;
            } else if (y < 0.16f) {
                half_w = 0.70f;
                is_molding = true;
            } else if (y > 0.92f) {
                half_w = 0.96f;
                is_molding = true;
            } else if (y > 0.84f) {
                const float t = (y - 0.84f) / 0.08f;
                half_w = lerp(0.65f, 0.90f, t);
                is_molding = true;
            } else {
                half_w = 0.62f;
                is_shaft = true;
            }

            if (std::abs(sx) > half_w) {
                continue;
            }

            const float cx = clamp(sx / half_w, -1.0f, 1.0f);
            const float cz = std::sqrt(std::max(0.0f, 1.0f - cx * cx));

            // Procedural stone micro-relief & cracks
            const float n1 = fbm_2d(u * 14.0f + 3.1f, v * 28.0f + 1.7f);
            const float n2 = fbm_2d(u * 29.0f + 7.3f, v * 54.0f + 5.2f);
            const float mortar_y = std::abs(std::fmod(y * 7.0f, 1.0f) - 0.5f);
            const float block_seam = smoothstep(0.46f, 0.50f, mortar_y);

            float nx = cx;
            float ny = (n2 - 0.5f) * 0.22f;
            float nz = cz;
            float depth = 0.38f + cz * 0.42f;
            float ao = 0.58f + 0.42f * cz;

            if (is_shaft) {
                // Cylindrical vertical gothic fluting (5 flutes across visible face)
                const float theta = std::asin(cx);
                const float flute_phase = theta * 8.0f;
                const float flute_val = std::cos(flute_phase);
                const float flute_slope = -std::sin(flute_phase) * 0.48f;
                nx = cx + flute_slope * cz;
                depth += flute_val * 0.045f;
                ao *= (0.78f + 0.22f * (0.5f + 0.5f * flute_val));

                // Shadow under capital & above plinth
                ao *= lerp(0.62f, 1.0f, smoothstep(0.84f, 0.77f, y));
                ao *= lerp(0.75f, 1.0f, smoothstep(0.16f, 0.22f, y));
            } else if (is_molding) {
                // Carved horizontal bevels & gothic pointed arch motif on capital
                const float bevel = std::sin(y * 78.0f);
                ny += bevel * 0.42f;
                depth += 0.06f + bevel * 0.025f;
                if (y > 0.84f && y <= 0.92f) {
                    const float arch_x = std::abs(std::fmod((cx + 1.0f) * 2.0f, 1.0f) - 0.5f);
                    const float arch_ridge = smoothstep(0.18f, 0.04f, std::abs(arch_x - (0.92f - y) * 3.5f));
                    depth += arch_ridge * 0.03f;
                    ao *= (0.85f + 0.15f * arch_ridge);
                }
            }

            // Stone block horizontal seams
            ny += (mortar_y > 0.47f ? -0.35f : 0.0f) * block_seam;
            ao *= (1.0f - 0.32f * block_seam);

            // Subtle glowing arcane runes carved along the central shaft
            Vec3 emissive{0.0f, 0.0f, 0.0f};
            if (is_shaft && std::abs(cx) < 0.28f && y > 0.28f && y < 0.72f) {
                const float band = std::fmod((y - 0.28f) * 7.5f, 1.0f);
                const float rx = cx * 3.6f; // [-1, 1]
                const float ry = (band - 0.5f) * 2.0f;
                const float diamond = std::abs(std::abs(rx) + std::abs(ry) - 0.58f);
                const float stem = std::abs(rx);
                const float glyph = std::min(diamond, std::max(stem, std::abs(ry) - 0.62f));
                const float rune_mask = smoothstep(0.14f, 0.03f, glyph) * smoothstep(0.45f, 0.15f, std::abs(ry));
                if (rune_mask > 0.01f) {
                    emissive = Vec3{0.32f, 0.58f, 1.55f} * (rune_mask * rune_mask);
                    ao *= (1.0f - 0.25f * rune_mask);
                }
            }

            const Vec3 stone_dark{0.095f, 0.100f, 0.125f};
            const Vec3 stone_light{0.215f, 0.220f, 0.255f};
            const float weather = saturate(n1 * 0.75f + n2 * 0.25f);

            PixelSurface s{};
            s.depth = depth;
            s.normal = normalize(Vec3{nx + (n2 - 0.5f) * 0.24f, ny, std::max(0.18f, nz)});
            s.albedo = lerp(stone_dark, stone_light, weather) * (is_molding ? 1.08f : 1.0f);
            s.roughness = clamp(0.72f + 0.20f * weather, 0.58f, 0.95f);
            s.metallic = 0.07f;
            s.ao = ao;
            s.emissive = emissive;
            plot_surface(sprite, zbuf, idx, s);
        }
    }

    return sprite;
}

MultiLayerSprite25D ProceduralArtFactory::create_shadow_stalker_sprite(
    uint32_t w,
    uint32_t h,
    float anim_phase,
    float telegraph) {
    MultiLayerSprite25D sprite{};
    if (w == 0 || h == 0) {
        return sprite;
    }
    sprite.resize(w, h);
    std::vector<float> zbuf(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1.0f);

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const float phase = anim_phase;
    const float tele = saturate(telegraph);
    const float crouch = 0.045f * tele;
    const float stride = std::sin(phase) * (1.0f - 0.55f * tele);
    const float bob = std::abs(std::cos(phase)) * 0.022f * (1.0f - 0.5f * tele) - crouch;

    // Hunched predatory assassin posture leaning forward (+X)
    const Vec2 torso_c{0.025f + 0.035f * tele, 0.485f + bob};
    const Vec2 head_c{torso_c.x + 0.088f + 0.025f * tele, 0.675f + bob - 0.015f * tele};
    const Vec2 shoulder_back{torso_c.x - 0.095f, 0.575f + bob};
    const Vec2 shoulder_front{torso_c.x + 0.090f, 0.565f + bob};

    // Agile digitigrade-like bent legs
    const Vec2 hip_l{torso_c.x - 0.055f, 0.365f + bob};
    const Vec2 hip_r{torso_c.x + 0.045f, 0.365f + bob};
    const Vec2 knee_l{hip_l.x - 0.045f - stride * 0.075f, 0.225f + bob * 0.5f};
    const Vec2 knee_r{hip_r.x + 0.070f + stride * 0.070f, 0.235f + bob * 0.5f};
    const Vec2 foot_l{knee_l.x - 0.045f - stride * 0.055f, 0.050f};
    const Vec2 foot_r{knee_r.x + 0.015f + stride * 0.055f, 0.050f};

    // Dual clawed hands: coil back then spring forward during telegraph
    const Vec2 elbow_back{shoulder_back.x - 0.065f - 0.025f * tele, 0.455f + bob + 0.055f * tele};
    const Vec2 hand_back{elbow_back.x + 0.060f + 0.065f * tele, 0.420f + bob + 0.135f * tele};
    const Vec2 elbow_front{shoulder_front.x + 0.055f - 0.030f * tele, 0.445f + bob + 0.040f * tele};
    const Vec2 hand_front{elbow_front.x + 0.085f + 0.035f * tele, 0.390f + bob + 0.095f * tele};

    const Vec3 claw_idle_emissive{0.52f, 0.92f, 2.05f};
    const Vec3 claw_tele_emissive{5.60f, 1.45f, 0.32f};
    const Vec3 claw_emissive_col = lerp(claw_idle_emissive, claw_tele_emissive, tele);
    const float claw_glow_power = 0.50f + 1.35f * tele * tele;

    const Vec3 eye_base_col = lerp(Vec3{1.55f, 2.65f, 4.65f}, Vec3{3.95f, 1.15f, 4.90f}, tele);

    auto draw_curved_claw_set = [&](
                                    Vec2 p,
                                    std::size_t idx,
                                    Vec2 origin,
                                    float base_angle,
                                    float base_depth,
                                    float scale,
                                    float grain) {
        // 3 twin metallic scythe-like claws fanning from the gauntlet
        for (int c = 0; c < 3; ++c) {
            const float cf = static_cast<float>(c) - 1.0f;
            const float angle = base_angle + cf * 0.24f;
            const float arc_radius = (0.125f + (c == 1 ? 0.022f : 0.0f)) * scale;
            const Vec2 local = rotate_2d(p - origin, -angle);
            // Center of circular arc offset downward so claw curves aggressively forward/down
            const Vec2 arc_c{arc_radius * 0.58f, -arc_radius * 0.62f};
            const Vec2 rel = local - arc_c;
            const float r = length(rel);
            const float ang = std::atan2(rel.y, rel.x); // Upper-left to right-front arc

            // Angular span of curved blade
            const float a_start = 2.38f;
            const float a_end = 0.42f;
            if (ang <= a_start && ang >= a_end) {
                const float t_arc = saturate((a_start - ang) / (a_start - a_end));
                const float half_thick = lerp(0.017f, 0.0025f, t_arc * t_arc) * scale;
                const float radial_err = r - arc_radius;
                if (std::abs(radial_err) <= half_thick && half_thick > 1e-4f) {
                    const float side = radial_err / half_thick; // [-1, 1], +1 = outer cutting edge
                    const float ridge = 1.0f - std::abs(side);
                    const Vec2 radial_dir = normalize(rel);
                    const Vec2 world_rad = rotate_2d(radial_dir, angle);
                    const float bevel_sign = side >= 0.0f ? 1.0f : -1.0f;

                    PixelSurface s{};
                    s.depth = base_depth + ridge * 0.09f + (1.0f - std::abs(cf) * 0.2f) * 0.02f;
                    s.normal = normalize(Vec3{
                        world_rad.x * bevel_sign * 0.68f,
                        world_rad.y * bevel_sign * 0.68f,
                        0.72f + ridge * 0.15f});
                    s.albedo = lerp(Vec3{0.46f, 0.50f, 0.62f}, Vec3{0.18f, 0.20f, 0.28f}, ridge * 0.70f) *
                               (0.92f + 0.08f * grain);
                    s.metallic = 0.96f;
                    s.roughness = lerp(0.12f, 0.22f, ridge);
                    s.ao = 0.88f + 0.12f * ridge;

                    // Outer razor edge and tapered tip ignite crimson/amber with telegraph
                    const float edge_glow = smoothstep(0.25f, 0.96f, side) * (0.45f + 0.55f * t_arc);
                    const float tip_glow = smoothstep(0.55f, 1.0f, t_arc);
                    s.emissive = claw_emissive_col * ((edge_glow + tip_glow * 0.75f) * claw_glow_power);
                    plot_surface(sprite, zbuf, idx, s);
                }
            }
        }
    };

    for (uint32_t py = 0; py < h; ++py) {
        const float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(h);
        const float y = 1.0f - v;
        for (uint32_t px = 0; px < w; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(w);
            const float x = (u - 0.5f) * aspect;
            const Vec2 p{x, y};
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px);
            const float grain = fbm_2d(u * 20.0f + 1.3f, v * 28.0f + 4.2f);

            // 1. Billowing tattered shadow shroud / trailing scarf tails animated by anim_phase
            if (x < torso_c.x + 0.06f && y >= 0.08f && y <= 0.76f + bob) {
                const float tail_dist = saturate((torso_c.x + 0.05f - x) / 0.42f);
                const float wave = std::sin(tail_dist * 10.5f - phase * 2.8f) * 0.042f * tail_dist;
                const float upper_y = lerp(0.68f + bob, 0.56f + bob + wave, tail_dist);
                const float lower_y = lerp(0.32f + bob, 0.14f + wave * 1.4f, tail_dist);
                if (y <= upper_y && y >= lower_y) {
                    const float ny_rel = (y - lower_y) / std::max(upper_y - lower_y, 1e-4f);
                    // Carve jagged trailing ribbon slits toward the back edge
                    const float strip_wave = std::sin(ny_rel * 19.0f + tail_dist * 4.5f - phase * 1.6f);
                    const float tatters_cut = lerp(-1.2f, 0.35f, tail_dist * tail_dist);
                    if (strip_wave > tatters_cut) {
                        const float fold = std::sin(tail_dist * 14.0f - phase * 2.8f + ny_rel * 5.0f);
                        const float fold_dx = std::cos(tail_dist * 14.0f - phase * 2.8f + ny_rel * 5.0f) * 0.55f;
                        PixelSurface s{};
                        s.depth = 0.25f + 0.14f * (1.0f - tail_dist) + 0.04f * fold;
                        s.normal = normalize(Vec3{-0.35f + fold_dx, (ny_rel - 0.5f) * 0.55f, 0.85f});
                        const Vec3 cloth_col = lerp(Vec3{0.045f, 0.038f, 0.078f}, Vec3{0.105f, 0.068f, 0.155f}, grain * 0.5f);
                        s.albedo = cloth_col * (0.72f + 0.28f * (0.5f + 0.5f * fold));
                        s.roughness = 0.84f + 0.08f * grain;
                        s.metallic = 0.08f;
                        s.ao = 0.62f + 0.35f * (0.5f + 0.5f * fold);
                        // Faint spectral violet edge wisps on trailing cloak tips
                        const float wisp = smoothstep(0.65f, 1.0f, tail_dist) * smoothstep(0.30f, 0.90f, strip_wave);
                        s.emissive = lerp(Vec3{0.28f, 0.12f, 0.65f}, Vec3{0.95f, 0.20f, 0.18f}, tele) * (wisp * 0.38f);
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }
            }

            // 2. Agile dark-armored legs
            auto draw_stalker_leg = [&](Vec2 hip, Vec2 knee, Vec2 foot, float depth_bias) {
                const CapsuleHit thigh = eval_capsule(p, hip, knee, 0.038f);
                if (thigh.hit) {
                    PixelSurface s{};
                    s.depth = depth_bias + thigh.nz * 0.08f;
                    s.normal = normalize(Vec3{thigh.normal_xy.x * 0.85f, thigh.normal_xy.y * 0.45f, thigh.nz});
                    s.albedo = Vec3{0.065f, 0.060f, 0.095f} * (0.85f + 0.15f * grain);
                    s.roughness = 0.64f;
                    s.metallic = 0.30f;
                    s.ao = 0.72f + 0.28f * thigh.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                const CapsuleHit shin = eval_capsule(p, knee, foot, 0.031f);
                if (shin.hit) {
                    const float wrap_band = 0.5f + 0.5f * std::sin(shin.t * 24.0f);
                    PixelSurface s{};
                    s.depth = depth_bias + 0.02f + shin.nz * 0.09f;
                    s.normal = normalize(Vec3{shin.normal_xy.x * 0.90f, shin.normal_xy.y * 0.35f + (wrap_band - 0.5f) * 0.22f, shin.nz});
                    s.albedo = lerp(Vec3{0.08f, 0.085f, 0.125f}, Vec3{0.18f, 0.19f, 0.25f}, wrap_band * 0.45f);
                    s.roughness = lerp(0.55f, 0.26f, wrap_band);
                    s.metallic = lerp(0.35f, 0.82f, wrap_band);
                    s.ao = 0.74f + 0.26f * shin.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_stalker_leg(hip_l, knee_l, foot_l, 0.41f);
            draw_stalker_leg(hip_r, knee_r, foot_r, 0.47f);

            // 3. Back arm & rear curved claws
            {
                const CapsuleHit upper = eval_capsule(p, shoulder_back, elbow_back, 0.031f);
                const CapsuleHit lower = eval_capsule(p, elbow_back, hand_back, 0.028f);
                if (upper.hit || lower.hit) {
                    const CapsuleHit& hit = lower.hit ? lower : upper;
                    PixelSurface s{};
                    s.depth = 0.48f + hit.nz * 0.08f;
                    s.normal = normalize(Vec3{hit.normal_xy.x * 0.85f, hit.normal_xy.y * 0.55f, hit.nz});
                    s.albedo = Vec3{0.09f, 0.085f, 0.13f};
                    s.roughness = 0.40f;
                    s.metallic = 0.72f;
                    s.ao = 0.74f + 0.26f * hit.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                draw_curved_claw_set(p, idx, hand_back, 0.28f + 0.45f * tele, 0.62f, 0.92f, grain);
            }

            // 4. Lean hunched torso with dark chitinous/metallic assassin cuirass & sash
            {
                const Vec2 q = rotate_2d(p - torso_c, -0.34f - 0.12f * tele);
                const Vec2 td{q.x / 0.105f, q.y / 0.145f};
                const float tr2 = dot(td, td);
                if (tr2 <= 1.0f) {
                    const float tz = std::sqrt(std::max(0.0f, 1.0f - tr2));
                    const float rib_plate = 0.5f + 0.5f * std::sin(td.y * 14.0f - std::abs(td.x) * 3.5f);
                    const float spine_ridge = smoothstep(0.30f, 0.0f, std::abs(td.x));

                    PixelSurface s{};
                    s.depth = 0.54f + tz * 0.15f + rib_plate * 0.015f;
                    s.normal = normalize(Vec3{td.x * 0.86f, td.y * 0.55f + (rib_plate - 0.5f) * 0.22f, tz});
                    s.albedo = lerp(Vec3{0.075f, 0.072f, 0.115f}, Vec3{0.19f, 0.18f, 0.26f}, rib_plate * 0.55f + spine_ridge * 0.25f);
                    s.metallic = 0.78f;
                    s.roughness = clamp(0.34f - rib_plate * 0.10f + grain * 0.08f, 0.18f, 0.52f);
                    s.ao = 0.68f + 0.32f * tz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 5. Sleek pointed shoulder blades / assassin pauldrons
            auto draw_blade_shoulder = [&](Vec2 center, float dir_x, float base_depth) {
                const Vec2 q = rotate_2d(p - center, -dir_x * 0.38f);
                const Vec2 e{q.x / 0.072f, q.y / 0.048f};
                const float r2 = dot(e, e);
                if (r2 <= 1.0f) {
                    const float sz = std::sqrt(std::max(0.0f, 1.0f - r2));
                    const float trim = smoothstep(0.58f, 0.95f, r2);
                    PixelSurface s{};
                    s.depth = base_depth + sz * 0.12f;
                    s.normal = normalize(Vec3{e.x * 0.92f, e.y * 0.78f + 0.20f, sz});
                    s.albedo = lerp(Vec3{0.11f, 0.11f, 0.165f}, Vec3{0.28f, 0.29f, 0.38f}, trim);
                    s.metallic = 0.90f;
                    s.roughness = lerp(0.28f, 0.16f, trim);
                    s.ao = 0.76f + 0.24f * sz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_blade_shoulder(shoulder_back, -1.0f, 0.58f);
            draw_blade_shoulder(shoulder_front, 1.0f, 0.65f);

            // 6. Sharp pointed hood, angular metallic mask, and HDR violet/cyan eyes
            {
                const Vec2 q = p - head_c;
                // Pointed hood tail sweeping back-upward
                const CapsuleHit hood_tip = eval_capsule(
                    p, head_c + Vec2{-0.015f, 0.030f}, head_c + Vec2{-0.135f, 0.075f}, 0.042f);
                const Vec2 hd{q.x / 0.088f, q.y / 0.095f};
                const float hr2 = dot(hd, hd);

                if (hood_tip.hit) {
                    const float taper = 1.0f - hood_tip.t * 0.72f;
                    if (std::abs(hood_tip.radial) <= taper) {
                        PixelSurface s{};
                        s.depth = 0.61f + hood_tip.nz * 0.11f * taper;
                        s.normal = normalize(Vec3{hood_tip.normal_xy.x * 0.75f - 0.25f, hood_tip.normal_xy.y * 0.85f + 0.15f, hood_tip.nz});
                        s.albedo = Vec3{0.055f, 0.048f, 0.090f} * (0.85f + 0.20f * grain);
                        s.roughness = 0.78f;
                        s.metallic = 0.14f;
                        s.ao = 0.68f + 0.32f * hood_tip.nz;
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }

                if (hr2 <= 1.0f) {
                    const float hz = std::sqrt(std::max(0.0f, 1.0f - hr2));
                    // Dark shadowed hood cavity on the forward-facing side (+X)
                    const bool in_face_opening = (hd.x > -0.10f && hd.x < 0.86f && hd.y > -0.62f && hd.y < 0.42f);
                    // Sharp angular lower assassin face mask (chin/jaw guard)
                    const bool in_lower_mask = in_face_opening && (hd.y < -0.05f - std::abs(hd.x - 0.35f) * 0.28f);

                    // Glowing slanted violet/cyan eyes in upper face shadow
                    const Vec2 eye1{(hd.x - 0.24f) / 0.19f, (hd.y - 0.10f - (hd.x - 0.24f) * 0.35f) / 0.095f};
                    const Vec2 eye2{(hd.x - 0.56f) / 0.16f, (hd.y - 0.09f - (hd.x - 0.56f) * 0.35f) / 0.085f};
                    const float e1 = dot(eye1, eye1);
                    const float e2 = dot(eye2, eye2);
                    const float eye_core = std::max(smoothstep(1.0f, 0.05f, e1), smoothstep(1.0f, 0.05f, e2));
                    const float eye_halo = std::max(smoothstep(2.6f, 0.4f, e1), smoothstep(2.6f, 0.4f, e2));

                    PixelSurface s{};
                    s.depth = 0.66f + hz * 0.17f;
                    if (in_lower_mask) {
                        const float mask_ridge = smoothstep(0.25f, 0.0f, std::abs(hd.x - 0.38f));
                        s.depth += 0.025f;
                        s.normal = normalize(Vec3{
                            (hd.x - 0.38f) * 1.15f + (hd.x > 0.38f ? 0.20f : -0.20f),
                            hd.y * 0.65f - 0.15f,
                            std::max(0.25f, hz)});
                        s.albedo = lerp(Vec3{0.16f, 0.17f, 0.23f}, Vec3{0.34f, 0.36f, 0.44f}, mask_ridge);
                        s.metallic = 0.90f;
                        s.roughness = 0.22f;
                        s.ao = 0.78f + 0.22f * hz;
                    } else if (in_face_opening) {
                        // Deep abyssal shadow inside hood framing the glowing eyes
                        s.depth -= 0.03f;
                        s.normal = normalize(Vec3{hd.x * 0.55f, hd.y * 0.55f, std::max(0.45f, hz)});
                        s.albedo = Vec3{0.022f, 0.020f, 0.035f};
                        s.metallic = 0.08f;
                        s.roughness = 0.72f;
                        s.ao = 0.40f;
                        if (eye_core > 0.01f || eye_halo > 0.01f) {
                            s.emissive = eye_base_col * (eye_core * 1.35f + eye_halo * 0.35f);
                        }
                    } else {
                        // Outer sculpted hood cowl with sharp brow rim
                        const float hood_fold = smoothstep(0.18f, 0.0f, std::abs(hd.x + 0.08f));
                        s.normal = normalize(Vec3{hd.x * 0.92f + hood_fold * 0.18f, hd.y * 0.88f + 0.12f, hz});
                        s.albedo = lerp(Vec3{0.060f, 0.052f, 0.098f}, Vec3{0.15f, 0.13f, 0.22f}, hood_fold * 0.65f);
                        s.metallic = 0.22f;
                        s.roughness = 0.74f - hood_fold * 0.18f;
                        s.ao = 0.70f + 0.30f * hz;
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 7. Front arm & foreground twin curved metallic claws
            {
                const CapsuleHit upper = eval_capsule(p, shoulder_front, elbow_front, 0.033f);
                const CapsuleHit lower = eval_capsule(p, elbow_front, hand_front, 0.030f);
                if (upper.hit || lower.hit) {
                    const CapsuleHit& hit = lower.hit ? lower : upper;
                    PixelSurface s{};
                    s.depth = 0.69f + hit.nz * 0.10f;
                    s.normal = normalize(Vec3{hit.normal_xy.x * 0.88f, hit.normal_xy.y * 0.55f, hit.nz});
                    s.albedo = lower.hit ? Vec3{0.19f, 0.20f, 0.27f} : Vec3{0.10f, 0.10f, 0.15f};
                    s.roughness = lower.hit ? 0.22f : 0.40f;
                    s.metallic = lower.hit ? 0.92f : 0.70f;
                    s.ao = 0.78f + 0.22f * hit.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                draw_curved_claw_set(p, idx, hand_front, -0.32f + 0.62f * tele, 0.81f, 1.05f, grain);
            }
        }
    }

    return sprite;
}

MultiLayerSprite25D ProceduralArtFactory::create_armored_warden_sprite(
    uint32_t w,
    uint32_t h,
    float anim_phase,
    float telegraph) {
    MultiLayerSprite25D sprite{};
    if (w == 0 || h == 0) {
        return sprite;
    }
    sprite.resize(w, h);
    std::vector<float> zbuf(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1.0f);

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const float phase = anim_phase;
    const float tele = saturate(telegraph);
    const float stride = std::sin(phase) * (1.0f - 0.75f * tele) * 0.55f;
    const float bob = std::abs(std::cos(phase)) * 0.012f * (1.0f - tele) - 0.015f * tele;

    // Imposing mini-boss proportions
    const Vec2 torso_c{-0.015f - 0.025f * tele, 0.545f + bob};
    const Vec2 head_c{torso_c.x + 0.012f, 0.785f + bob};
    const Vec2 shoulder_l{torso_c.x - 0.185f, 0.675f + bob + 0.015f * tele};
    const Vec2 shoulder_r{torso_c.x + 0.180f, 0.670f + bob + 0.025f * tele};

    // Heavy armored pillar-like legs
    const Vec2 hip_l{torso_c.x - 0.088f, 0.375f + bob};
    const Vec2 hip_r{torso_c.x + 0.088f, 0.375f + bob};
    const Vec2 knee_l{hip_l.x - 0.030f - stride * 0.055f, 0.215f};
    const Vec2 knee_r{hip_r.x + 0.035f + stride * 0.055f, 0.215f};
    const Vec2 foot_l{knee_l.x - 0.020f - stride * 0.045f, 0.055f};
    const Vec2 foot_r{knee_r.x + 0.025f + stride * 0.045f, 0.055f};

    // Colossal halberd/battleaxe geometry: raises overhead as telegraph climbs to 1.0
    const Vec2 hand_l{torso_c.x - 0.120f + 0.045f * tele, 0.480f + bob + 0.140f * tele};
    const Vec2 hand_r{torso_c.x + 0.165f - 0.035f * tele, 0.530f + bob + 0.165f * tele};
    const float axe_angle = lerp(0.62f, 1.38f, tele) + std::sin(phase) * 0.04f * (1.0f - tele);
    const Vec2 axe_dir{std::cos(axe_angle), std::sin(axe_angle)};
    const Vec2 axe_perp{-axe_dir.y, axe_dir.x};
    const Vec2 haft_base = hand_r - axe_dir * 0.44f;
    const Vec2 haft_head = hand_r + axe_dir * 0.36f;
    const Vec2 spear_tip = haft_head + axe_dir * 0.14f;

    // HDR fiery amber/crimson weapon & rune telegraph ramp (> 4.0 at high telegraph)
    const float tele2 = tele * tele;
    const Vec3 fire_amber{1.0f, 0.36f, 0.06f};
    const Vec3 fire_white_hot{1.0f, 0.62f, 0.22f};
    const Vec3 weapon_glow_col = lerp(fire_amber * 1.15f, fire_white_hot * 7.8f, tele);

    for (uint32_t py = 0; py < h; ++py) {
        const float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(h);
        const float y = 1.0f - v;
        for (uint32_t px = 0; px < w; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(w);
            const float x = (u - 0.5f) * aspect;
            const Vec2 p{x, y};
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px);
            const float grain = fbm_2d(u * 22.0f + 2.1f, v * 28.0f + 0.8f);

            // 1. Heavy war-mantle behind legs & back
            if (y >= 0.10f && y <= 0.68f + bob) {
                const float ty = saturate((0.68f + bob - y) / 0.58f);
                const float sway = std::sin(phase * 0.9f - ty * 3.5f) * 0.018f * ty;
                const float half_w = lerp(0.18f, 0.25f, ty);
                const float lx = x - (torso_c.x - 0.02f + sway);
                if (std::abs(lx) <= half_w) {
                    const float nx_r = lx / half_w;
                    const float fold = std::sin(nx_r * 7.0f + sway * 12.0f);
                    PixelSurface s{};
                    s.depth = 0.27f + 0.08f * (1.0f - ty) + 0.03f * fold;
                    s.normal = normalize(Vec3{nx_r * 0.42f + std::cos(nx_r * 7.0f) * 0.32f, -0.10f, 0.90f});
                    s.albedo = Vec3{0.075f, 0.042f, 0.048f} * (0.80f + 0.20f * fold);
                    s.roughness = 0.85f;
                    s.metallic = 0.08f;
                    s.ao = 0.60f + 0.35f * (0.5f + 0.5f * fold);
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 2. Massive plate-armored legs & sabatons
            auto draw_heavy_leg = [&](Vec2 hip, Vec2 knee, Vec2 foot, float depth_bias) {
                const CapsuleHit thigh = eval_capsule(p, hip, knee, 0.066f);
                if (thigh.hit) {
                    PixelSurface s{};
                    s.depth = depth_bias + thigh.nz * 0.11f;
                    s.normal = normalize(Vec3{thigh.normal_xy.x * 0.90f, thigh.normal_xy.y * 0.35f, thigh.nz});
                    s.albedo = Vec3{0.13f, 0.135f, 0.165f} * (0.90f + 0.10f * grain);
                    s.metallic = 0.90f;
                    s.roughness = 0.28f;
                    s.ao = 0.72f + 0.28f * thigh.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                const CapsuleHit greave = eval_capsule(p, knee, foot, 0.062f);
                if (greave.hit) {
                    const float ridge = smoothstep(0.32f, 0.0f, std::abs(greave.radial));
                    PixelSurface s{};
                    s.depth = depth_bias + 0.03f + greave.nz * 0.12f + ridge * 0.015f;
                    s.normal = normalize(Vec3{greave.normal_xy.x * 0.95f, greave.normal_xy.y * 0.25f + 0.08f, greave.nz});
                    s.albedo = lerp(Vec3{0.15f, 0.155f, 0.19f}, Vec3{0.34f, 0.33f, 0.37f}, ridge * 0.60f);
                    s.metallic = 0.94f;
                    s.roughness = lerp(0.26f, 0.16f, ridge);
                    s.ao = 0.75f + 0.25f * greave.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                // Heavy bolted poleyn (knee armor)
                const Vec2 kd = (p - knee) / 0.068f;
                const float kr2 = dot(kd, kd);
                if (kr2 <= 1.0f) {
                    const float kz = std::sqrt(std::max(0.0f, 1.0f - kr2));
                    PixelSurface s{};
                    s.depth = depth_bias + 0.055f + kz * 0.13f;
                    s.normal = normalize(Vec3{kd.x * 0.92f, kd.y * 0.92f, kz});
                    s.albedo = Vec3{0.26f, 0.26f, 0.30f};
                    s.metallic = 0.95f;
                    s.roughness = 0.20f;
                    s.ao = 0.80f + 0.20f * kz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_heavy_leg(hip_l, knee_l, foot_l, 0.42f);
            draw_heavy_leg(hip_r, knee_r, foot_r, 0.46f);

            // 3. Heavy Runic Cuirass (Broad Armored Chestplate + Tassets + Glowing Chest Rune)
            {
                const Vec2 td{(p.x - torso_c.x) / 0.192f, (p.y - torso_c.y) / 0.195f};
                const float taper = lerp(0.82f, 1.08f, saturate((td.y + 1.0f) * 0.5f));
                const Vec2 tds{td.x / taper, td.y};
                const float tr2 = dot(tds, tds);
                if (tr2 <= 1.0f) {
                    const float tz = std::sqrt(std::max(0.0f, 1.0f - tr2));
                    const float plate_seam = std::sin(td.y * 12.0f - std::abs(tds.x) * 3.0f);
                    const float trim_v = smoothstep(0.18f, 0.0f, std::abs(std::abs(tds.x) - 0.55f + td.y * 0.18f));
                    const bool is_belt = (td.y < -0.58f && td.y > -0.86f);

                    PixelSurface s{};
                    s.depth = 0.57f + tz * 0.19f + trim_v * 0.015f;
                    s.normal = normalize(Vec3{
                        tds.x * 0.88f,
                        tds.y * 0.62f + plate_seam * 0.14f,
                        tz});
                    if (is_belt) {
                        s.albedo = Vec3{0.28f, 0.23f, 0.16f};
                        s.metallic = 0.92f;
                        s.roughness = 0.26f;
                    } else {
                        const Vec3 dark_iron{0.13f, 0.135f, 0.165f};
                        const Vec3 gilded_trim{0.36f, 0.30f, 0.22f};
                        s.albedo = lerp(dark_iron, gilded_trim, trim_v * 0.65f) * (0.90f + 0.12f * grain);
                        s.metallic = 0.94f;
                        s.roughness = clamp(0.24f - trim_v * 0.06f + grain * 0.06f, 0.14f, 0.36f);
                    }
                    s.ao = 0.68f + 0.32f * tz;

                    // Carved glowing gothic chest rune (diamond + vertical sigil + crossbar)
                    const Vec2 rp{tds.x * 2.2f, (td.y - 0.12f) * 2.1f};
                    const float diamond = std::abs(std::abs(rp.x) + std::abs(rp.y) - 0.52f);
                    const float stem = std::max(std::abs(rp.x), std::abs(rp.y) - 0.68f);
                    const float bar = std::max(std::abs(rp.y - 0.14f), std::abs(rp.x) - 0.42f);
                    const float glyph_d = std::min(diamond, std::min(stem, bar));
                    const float rune_mask = smoothstep(0.11f, 0.02f, glyph_d);
                    if (rune_mask > 0.01f) {
                        const float rune_power = 1.45f + 4.20f * tele2;
                        s.emissive = lerp(fire_amber, fire_white_hot, tele * 0.7f) * (rune_mask * rune_power);
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 4. Massive Spherical Pauldrons (High-Specular Metallic: metallic=0.96, roughness=0.18)
            auto draw_massive_pauldron = [&](Vec2 center, float dir_x, float base_depth) {
                const Vec2 q = p - center;
                const Vec2 e{q.x / 0.132f, q.y / 0.122f};
                const float r2 = dot(e, e);
                // Top ridge crest fin on each pauldron
                const bool ridge_fin = (std::abs(q.x - dir_x * 0.02f) < 0.024f) &&
                                       (q.y > 0.06f && q.y < 0.165f);
                if (r2 <= 1.0f || ridge_fin) {
                    const float sz = r2 <= 1.0f ? std::sqrt(std::max(0.0f, 1.0f - r2)) : 0.55f;
                    const float rim_band = r2 <= 1.0f ? smoothstep(0.66f, 0.96f, r2) : 0.85f;
                    const float center_band = r2 <= 1.0f ? smoothstep(0.22f, 0.0f, std::abs(e.x)) : 0.0f;
                    const float rivet = r2 <= 1.0f
                                            ? smoothstep(0.10f, 0.02f, length(Vec2{std::abs(e.x) - 0.52f, e.y + 0.30f}))
                                            : 0.0f;

                    PixelSurface s{};
                    s.depth = base_depth + sz * 0.19f + center_band * 0.018f + rivet * 0.012f;
                    s.normal = normalize(Vec3{
                        r2 <= 1.0f ? e.x * 0.96f : dir_x * 0.45f,
                        r2 <= 1.0f ? e.y * 0.94f + 0.08f : 0.72f,
                        std::max(0.22f, sz)});
                    const Vec3 steel_col{0.21f, 0.225f, 0.275f};
                    const Vec3 brass_trim{0.44f, 0.36f, 0.24f};
                    s.albedo = lerp(steel_col, brass_trim, std::max(rim_band * 0.65f, center_band * 0.45f)) *
                               (0.94f + 0.08f * grain);
                    // High metallic specular finish requested for massive spherical pauldrons
                    s.metallic = 0.96f;
                    s.roughness = 0.18f;
                    s.ao = 0.76f + 0.24f * sz;
                    // Subtle ember reflection / trim pulse during telegraph
                    if (center_band > 0.35f && tele > 0.15f) {
                        s.emissive = fire_amber * (center_band * tele2 * 1.45f);
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            };
            draw_massive_pauldron(shoulder_l, -1.0f, 0.67f);
            draw_massive_pauldron(shoulder_r, 1.0f, 0.70f);

            // 5. Heavy Horned Greathelm + Fiery Amber Visor
            {
                // Wide sweeping bull-like heavy horns (2 curved capsules per side)
                auto draw_horn = [&](float dir_x) {
                    const Vec2 h0 = head_c + Vec2{dir_x * 0.085f, 0.042f};
                    const Vec2 h1 = head_c + Vec2{dir_x * 0.195f, 0.095f};
                    const Vec2 h2 = head_c + Vec2{dir_x * 0.235f, 0.195f};
                    const CapsuleHit seg1 = eval_capsule(p, h0, h1, 0.034f);
                    const CapsuleHit seg2 = eval_capsule(p, h1, h2, 0.026f);
                    if (seg1.hit || seg2.hit) {
                        const bool is_tip = seg2.hit;
                        const CapsuleHit& hit = is_tip ? seg2 : seg1;
                        const float taper = is_tip ? (1.0f - hit.t * 0.78f) : (1.0f - hit.t * 0.22f);
                        if (std::abs(hit.radial) <= taper) {
                            const float horn_ring = (!is_tip && hit.t < 0.24f) ? 1.0f : 0.0f;
                            PixelSurface s{};
                            s.depth = 0.66f + hit.nz * 0.12f;
                            s.normal = normalize(Vec3{hit.normal_xy.x * 0.90f, hit.normal_xy.y * 0.90f, hit.nz});
                            s.albedo = horn_ring > 0.5f ? Vec3{0.42f, 0.35f, 0.22f}
                                                        : lerp(Vec3{0.18f, 0.16f, 0.17f}, Vec3{0.34f, 0.30f, 0.26f}, is_tip ? hit.t : 0.2f);
                            s.metallic = horn_ring > 0.5f ? 0.95f : 0.45f;
                            s.roughness = horn_ring > 0.5f ? 0.20f : 0.42f;
                            s.ao = 0.76f + 0.24f * hit.nz;
                            plot_surface(sprite, zbuf, idx, s);
                        }
                    }
                };
                draw_horn(-1.0f);
                draw_horn(1.0f);

                // Heavy Greathelm dome & jaw guard
                const Vec2 hd{(p.x - head_c.x) / 0.106f, (p.y - head_c.y) / 0.118f};
                const float hr2 = dot(hd, hd);
                if (hr2 <= 1.0f) {
                    const float hz = std::sqrt(std::max(0.0f, 1.0f - hr2));
                    const float brow_ridge = smoothstep(0.18f, 0.0f, std::abs(hd.y - 0.18f));
                    const float crown_ridge = smoothstep(0.20f, 0.0f, std::abs(hd.x - 0.08f));

                    // Fiery T-visor slit
                    const float vx = hd.x - 0.10f;
                    const float vy = hd.y + 0.02f;
                    const bool horiz_slit = (std::abs(vx) < 0.54f && std::abs(vy) < 0.11f);
                    const bool vert_slit = (std::abs(vx) < 0.11f && vy < 0.05f && vy > -0.46f);
                    const bool in_visor = horiz_slit || vert_slit;

                    PixelSurface s{};
                    s.depth = 0.70f + hz * 0.18f + brow_ridge * 0.015f;
                    s.normal = normalize(Vec3{
                        hd.x * 0.94f + (hd.x > 0.08f ? 0.12f : -0.12f) * crown_ridge,
                        hd.y * 0.88f + brow_ridge * 0.22f,
                        hz});

                    if (in_visor) {
                        const float core = horiz_slit ? smoothstep(0.11f, 0.0f, std::abs(vy))
                                                      : smoothstep(0.11f, 0.0f, std::abs(vx));
                        s.albedo = Vec3{0.05f, 0.02f, 0.01f};
                        s.metallic = 0.10f;
                        s.roughness = 0.25f;
                        s.ao = 0.35f;
                        const float visor_power = 3.8f + 3.2f * tele;
                        s.emissive = lerp(Vec3{1.0f, 0.42f, 0.08f}, Vec3{1.0f, 0.68f, 0.22f}, core * 0.65f) *
                                     (visor_power * (0.55f + 0.65f * core));
                    } else {
                        s.albedo = lerp(Vec3{0.16f, 0.17f, 0.21f}, Vec3{0.38f, 0.34f, 0.26f}, std::max(brow_ridge, crown_ridge) * 0.55f);
                        s.metallic = 0.94f;
                        s.roughness = 0.20f;
                        s.ao = 0.72f + 0.28f * hz;
                    }
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 6. Heavy Armored Arms & Gauntlets
            {
                const CapsuleHit arm_l = eval_capsule(p, shoulder_l, hand_l, 0.052f);
                if (arm_l.hit) {
                    PixelSurface s{};
                    s.depth = 0.66f + arm_l.nz * 0.10f;
                    s.normal = normalize(Vec3{arm_l.normal_xy.x * 0.88f, arm_l.normal_xy.y * 0.55f, arm_l.nz});
                    s.albedo = Vec3{0.16f, 0.165f, 0.20f};
                    s.metallic = 0.92f;
                    s.roughness = 0.24f;
                    s.ao = 0.76f + 0.24f * arm_l.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
                const CapsuleHit arm_r = eval_capsule(p, shoulder_r, hand_r, 0.054f);
                if (arm_r.hit) {
                    PixelSurface s{};
                    s.depth = 0.74f + arm_r.nz * 0.11f;
                    s.normal = normalize(Vec3{arm_r.normal_xy.x * 0.90f, arm_r.normal_xy.y * 0.55f, arm_r.nz});
                    s.albedo = Vec3{0.20f, 0.21f, 0.26f};
                    s.metallic = 0.94f;
                    s.roughness = 0.21f;
                    s.ao = 0.78f + 0.22f * arm_r.nz;
                    plot_surface(sprite, zbuf, idx, s);
                }
            }

            // 7. Colossal Halberd / Battleaxe with Telegraph-Incandescent Edge & Runes (HDR > 4.0)
            {
                // Long iron shaft
                const CapsuleHit haft = eval_capsule(p, haft_base, haft_head, 0.020f);
                if (haft.hit) {
                    const float grip_ring = smoothstep(0.08f, 0.0f, std::abs(std::fmod(haft.t * 6.0f, 1.0f) - 0.5f));
                    PixelSurface s{};
                    s.depth = 0.78f + haft.nz * 0.08f;
                    s.normal = normalize(Vec3{haft.normal_xy.x * 0.92f, haft.normal_xy.y * 0.92f, haft.nz});
                    s.albedo = lerp(Vec3{0.11f, 0.10f, 0.12f}, Vec3{0.34f, 0.29f, 0.21f}, grip_ring * 0.7f);
                    s.metallic = lerp(0.75f, 0.94f, grip_ring);
                    s.roughness = lerp(0.42f, 0.22f, grip_ring);
                    s.ao = 0.85f;
                    plot_surface(sprite, zbuf, idx, s);
                }

                // Halberd top spear point
                const Vec2 rel_head = p - haft_head;
                const float along_tip = dot(rel_head, axe_dir);
                const float across_tip = dot(rel_head, axe_perp);
                if (along_tip >= 0.0f && along_tip <= length(spear_tip - haft_head)) {
                    const float u_tip = along_tip / std::max(length(spear_tip - haft_head), 1e-4f);
                    const float half_w = 0.036f * (1.0f - u_tip);
                    if (std::abs(across_tip) <= half_w && half_w > 1e-4f) {
                        const float side = across_tip / half_w;
                        const float ridge = 1.0f - std::abs(side);
                        const Vec2 bevel = axe_perp * ((side >= 0.0f ? 1.0f : -1.0f) * 0.62f) + axe_dir * 0.25f;
                        PixelSurface s{};
                        s.depth = 0.83f + ridge * 0.10f;
                        s.normal = normalize(Vec3{bevel.x, bevel.y, 0.75f});
                        s.albedo = lerp(Vec3{0.44f, 0.46f, 0.54f}, Vec3{0.20f, 0.21f, 0.26f}, ridge * 0.65f);
                        s.metallic = 0.96f;
                        s.roughness = 0.16f;
                        s.ao = 0.90f;
                        const float edge_m = smoothstep(0.50f, 0.98f, std::abs(side));
                        s.emissive = weapon_glow_col * (edge_m * (0.35f + 0.85f * tele));
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }

                // Colossal Crescent Axe Blade (front) + Counterweight Spike (rear)
                // Coordinates in axe frame: ax along shaft, ay perpendicular (negative = forward cutting face)
                const float ax = dot(rel_head, axe_dir);
                const float ay = dot(rel_head, axe_perp);
                const float cut_side = -ay; // Forward-facing side of halberd head

                // Massive forward crescent axe blade
                if (cut_side >= 0.012f && cut_side <= 0.245f && std::abs(ax) <= 0.235f) {
                    const float r_outer = length(Vec2{ax * 0.86f, cut_side - 0.035f});
                    const float r_inner = length(Vec2{ax * 1.15f, cut_side + 0.065f});
                    const float max_span_x = lerp(0.055f, 0.225f, smoothstep(0.02f, 0.19f, cut_side));
                    if (r_outer <= 0.215f && r_inner >= 0.088f && std::abs(ax) <= max_span_x) {
                        // Edge proximity (0 = inner body, 1 = razor outer arc)
                        const float edge_factor = smoothstep(0.145f, 0.215f, r_outer);
                        const float bevel_z = 1.0f - edge_factor * 0.65f;
                        const Vec2 out_dir = normalize(Vec2{ax * 0.86f, cut_side - 0.035f});
                        const Vec2 world_out = axe_dir * out_dir.x - axe_perp * out_dir.y;

                        PixelSurface s{};
                        s.depth = 0.85f + bevel_z * 0.11f;
                        s.normal = normalize(Vec3{
                            world_out.x * (0.28f + 0.58f * edge_factor),
                            world_out.y * (0.28f + 0.58f * edge_factor),
                            0.74f + (1.0f - edge_factor) * 0.20f});
                        s.albedo = lerp(Vec3{0.18f, 0.19f, 0.24f}, Vec3{0.52f, 0.54f, 0.60f}, edge_factor) *
                                   (0.92f + 0.08f * grain);
                        s.metallic = 0.97f;
                        s.roughness = lerp(0.22f, 0.11f, edge_factor);
                        s.ao = 0.82f + 0.18f * bevel_z;

                        // Carved glowing runes inside the axe cheek + incandescent cutting edge
                        const float rune_arc = smoothstep(0.022f, 0.004f, std::abs(r_outer - 0.128f)) *
                                               smoothstep(0.14f, 0.06f, std::abs(ax));
                        const float rune_ticks =
                            smoothstep(0.014f, 0.003f, std::abs(std::fmod(ax * 22.0f + 4.5f, 1.0f) - 0.5f) * 0.045f) *
                            smoothstep(0.155f, 0.100f, r_outer) * smoothstep(0.092f, 0.115f, r_outer);
                        const float rune_glow = std::max(rune_arc, rune_ticks);
                        const float razor_glow = smoothstep(0.52f, 0.98f, edge_factor);

                        // Peak HDR emissive exceeds 6.0-8.0 when telegraph approaches 1.0
                        const float hot_core = smoothstep(0.82f, 1.0f, edge_factor) * tele2;
                        s.emissive = weapon_glow_col * (razor_glow * (0.45f + 0.95f * tele) + rune_glow * (0.55f + 0.90f * tele)) +
                                     Vec3{2.4f, 1.6f, 0.7f} * hot_core;
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }

                // Rear halberd armor-piercing spike
                if (ay >= 0.012f && ay <= 0.135f) {
                    const float spike_w = 0.038f * (1.0f - ay / 0.138f);
                    if (std::abs(ax - 0.01f) <= spike_w && spike_w > 1e-4f) {
                        const float side = (ax - 0.01f) / spike_w;
                        const float ridge = 1.0f - std::abs(side);
                        PixelSurface s{};
                        s.depth = 0.84f + ridge * 0.09f;
                        s.normal = normalize(Vec3{axe_dir.x * side * 0.6f + axe_perp.x * 0.35f,
                                                  axe_dir.y * side * 0.6f + axe_perp.y * 0.35f,
                                                  0.75f});
                        s.albedo = Vec3{0.30f, 0.31f, 0.37f};
                        s.metallic = 0.95f;
                        s.roughness = 0.18f;
                        s.ao = 0.88f;
                        if (tele > 0.2f) {
                            s.emissive = weapon_glow_col * (smoothstep(0.45f, 1.0f, ay / 0.135f) * tele * 0.55f);
                        }
                        plot_surface(sprite, zbuf, idx, s);
                    }
                }
            }
        }
    }

    return sprite;
}

void SlashRibbonTrail::clear() noexcept {
    head_ = 0;
    count_ = 0;
}

void SlashRibbonTrail::emit(Vec2 base, Vec2 tip, float lifetime) noexcept {
    const float safe_life = std::max(lifetime, 1e-4f);
    if (count_ < kMaxPoints) {
        const std::size_t write_idx = (head_ + count_) % kMaxPoints;
        buffer_[write_idx] = SlashRibbonPoint{base, tip, 0.0f, safe_life};
        ++count_;
    } else {
        // Overwrite oldest entry when ring buffer is full
        buffer_[head_] = SlashRibbonPoint{base, tip, 0.0f, safe_life};
        head_ = (head_ + 1u) % kMaxPoints;
    }
}

void SlashRibbonTrail::update(float dt) noexcept {
    if (dt <= 0.0f || count_ == 0) {
        return;
    }

    for (std::size_t i = 0; i < count_; ++i) {
        const std::size_t idx = (head_ + i) % kMaxPoints;
        buffer_[idx].age += dt;
    }

    // Pop expired oldest entries from head
    while (count_ > 0 && buffer_[head_].age >= buffer_[head_].lifetime) {
        head_ = (head_ + 1u) % kMaxPoints;
        --count_;
    }

    // Compact any remaining expired points if lifetimes were heterogeneous
    if (count_ > 0) {
        std::array<SlashRibbonPoint, kMaxPoints> compacted{};
        std::size_t new_count = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            const SlashRibbonPoint& pt = buffer_[(head_ + i) % kMaxPoints];
            if (pt.age < pt.lifetime) {
                compacted[new_count++] = pt;
            }
        }
        buffer_ = compacted;
        head_ = 0;
        count_ = new_count;
    }
}

std::vector<SlashRibbonPoint> SlashRibbonTrail::active_points() const {
    std::vector<SlashRibbonPoint> out;
    out.reserve(count_);
    for (std::size_t i = 0; i < count_; ++i) {
        out.push_back(buffer_[(head_ + i) % kMaxPoints]);
    }
    return out;
}

std::vector<SlashRibbonPoint> SlashRibbonTrail::sample_catmull_rom(uint32_t subdivisions_per_segment) const {
    const std::vector<SlashRibbonPoint> pts = active_points();
    if (pts.size() < 2 || subdivisions_per_segment <= 1) {
        return pts;
    }

    const std::size_t seg_count = pts.size() - 1u;
    std::vector<SlashRibbonPoint> out;
    out.reserve(seg_count * static_cast<std::size_t>(subdivisions_per_segment) + 1u);

    for (std::size_t i = 0; i < seg_count; ++i) {
        const SlashRibbonPoint& p0 = pts[i > 0 ? i - 1u : 0u];
        const SlashRibbonPoint& p1 = pts[i];
        const SlashRibbonPoint& p2 = pts[i + 1u];
        const SlashRibbonPoint& p3 = pts[(i + 2u < pts.size()) ? (i + 2u) : (pts.size() - 1u)];

        for (uint32_t step = 0; step < subdivisions_per_segment; ++step) {
            const float t = static_cast<float>(step) / static_cast<float>(subdivisions_per_segment);
            SlashRibbonPoint sample{};
            sample.base = catmull_rom_vec2(p0.base, p1.base, p2.base, p3.base, t);
            sample.tip = catmull_rom_vec2(p0.tip, p1.tip, p2.tip, p3.tip, t);
            sample.age = std::max(0.0f, catmull_rom_scalar(p0.age, p1.age, p2.age, p3.age, t));
            sample.lifetime = std::max(1e-4f, lerp(p1.lifetime, p2.lifetime, t));
            out.push_back(sample);
        }
    }
    out.push_back(pts.back());
    return out;
}

void AfterimagePool::clear() noexcept {
    for (AfterimageSlot& slot : slots_) {
        slot = AfterimageSlot{};
    }
    next_slot_ = 0;
}

void AfterimagePool::set_decay_rate(float rate) noexcept {
    decay_rate_ = std::max(0.05f, rate);
}

void AfterimagePool::spawn(
    Vec2 pos,
    float facing,
    float anim_phase,
    bool attacking,
    Vec3 tint,
    float initial_alpha) noexcept {
    // Prefer an inactive slot first, else recycle oldest ring index
    std::size_t chosen = next_slot_;
    for (std::size_t i = 0; i < kMaxSlots; ++i) {
        const std::size_t idx = (next_slot_ + i) % kMaxSlots;
        if (slots_[idx].alpha <= 0.001f) {
            chosen = idx;
            break;
        }
    }

    AfterimageSlot& slot = slots_[chosen];
    slot.pos = pos;
    slot.facing = facing >= 0.0f ? 1.0f : -1.0f;
    slot.alpha = saturate(initial_alpha);
    slot.anim_phase = anim_phase;
    slot.tint = tint;
    slot.attacking = attacking;

    next_slot_ = (chosen + 1u) % kMaxSlots;
}

void AfterimagePool::update(float dt) noexcept {
    if (dt <= 0.0f) {
        return;
    }
    const float factor = std::exp(-decay_rate_ * dt);
    for (AfterimageSlot& slot : slots_) {
        if (slot.alpha > 0.0f) {
            slot.alpha *= factor;
            if (slot.alpha < 0.01f) {
                slot.alpha = 0.0f;
            }
        }
    }
}

std::size_t AfterimagePool::active_count() const noexcept {
    std::size_t count = 0;
    for (const AfterimageSlot& slot : slots_) {
        if (slot.alpha > 0.0f) {
            ++count;
        }
    }
    return count;
}

} // namespace umbra::art
