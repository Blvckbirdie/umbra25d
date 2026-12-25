#include "umbra/rhi/Rhi.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::rhi {
namespace {

using umbra::math::Aabb2D;
using umbra::math::Mat4;
using umbra::math::Vec2;
using umbra::math::Vec3;
using umbra::math::Vec4;
using umbra::math::aces_tonemap;
using umbra::math::clamp;
using umbra::math::dot;
using umbra::math::kDegToRad;
using umbra::math::kPi;
using umbra::math::length;
using umbra::math::lerp;
using umbra::math::linear_to_srgb_u8;
using umbra::math::normalize;
using umbra::math::saturate;
using umbra::math::smoothstep;

constexpr uint8_t kMaskSky = 0;
constexpr uint8_t kMaskPlatform = 1;
constexpr uint8_t kMaskSprite = 2;

[[nodiscard]] inline float fract(float x) noexcept {
    return x - std::floor(x);
}

[[nodiscard]] inline float hash11(float p) noexcept {
    p = fract(p * 0.1031f);
    p *= p + 33.33f;
    p *= p + p;
    return fract(p);
}

[[nodiscard]] inline float hash21(float x, float y) noexcept {
    float p3x = fract(x * 0.1031f);
    float p3y = fract(y * 0.1031f);
    float p3z = fract(x * 0.1031f);
    const float d = p3x * (p3y + 33.33f) + p3y * (p3z + 33.33f) + p3z * (p3x + 33.33f);
    p3x += d;
    p3y += d;
    p3z += d;
    return fract((p3x + p3y) * p3z);
}

[[nodiscard]] inline float value_noise_2d(float x, float y) noexcept {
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

[[nodiscard]] inline float fbm2(float x, float y) noexcept {
    float sum = 0.0f;
    float amp = 0.55f;
    float freq = 1.0f;
    for (int octave = 0; octave < 3; ++octave) {
        sum += amp * value_noise_2d(x * freq, y * freq);
        freq *= 2.07f;
        amp *= 0.48f;
    }
    return sum;
}

[[nodiscard]] inline float fbm2_fast(float x, float y) noexcept {
    return 0.65f * value_noise_2d(x, y) + 0.35f * value_noise_2d(x * 2.13f + 1.7f, y * 2.13f - 0.9f);
}

[[nodiscard]] inline uint8_t linear_to_srgb_lut(float linear) noexcept {
    static const auto kLut = []() {
        std::array<uint8_t, 4096> lut{};
        for (std::size_t i = 0; i < lut.size(); ++i) {
            const float x = static_cast<float>(i) / static_cast<float>(lut.size() - 1U);
            lut[i] = linear_to_srgb_u8(x);
        }
        return lut;
    }();
    if (!std::isfinite(linear) || linear <= 0.0f) {
        return 0U;
    }
    if (linear >= 1.0f) {
        return 255U;
    }
    const std::size_t max_idx = kLut.size() - 1U;
    const std::size_t idx = std::min(
        static_cast<std::size_t>(linear * static_cast<float>(max_idx) + 0.5f),
        max_idx);
    return kLut[idx];
}

[[nodiscard]] inline float srgb_u8_to_linear_lut(uint8_t srgb) noexcept {
    static const auto kLut = []() {
        std::array<float, 256> lut{};
        for (std::size_t i = 0; i < lut.size(); ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            lut[i] = c <= 0.04045f ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return lut;
    }();
    return kLut[static_cast<std::size_t>(srgb)];
}

[[nodiscard]] inline Vec4 sample_flipbook_atlas_bilinear(
    const umbra::art::FlipbookAtlas& atlas,
    const umbra::art::UvRect& uv_rect,
    float local_u,
    float local_v) noexcept {
    const float fw = static_cast<float>(atlas.width);
    const float fh = static_cast<float>(atlas.height);
    const float u_min = clamp(uv_rect.u, 0.0f, 1.0f);
    const float u_max = clamp(uv_rect.u + uv_rect.w, u_min, 1.0f);
    const float v_min = clamp(uv_rect.v, 0.0f, 1.0f);
    const float v_max = clamp(uv_rect.v + uv_rect.h, v_min, 1.0f);

    const uint32_t rect_x0 = std::min(static_cast<uint32_t>(std::floor(u_min * fw)), atlas.width - 1U);
    const uint32_t rect_y0 = std::min(static_cast<uint32_t>(std::floor(v_min * fh)), atlas.height - 1U);
    const uint32_t rect_x1 = std::max(
        rect_x0,
        std::min(static_cast<uint32_t>(std::ceil(u_max * fw)) > 0U
                     ? static_cast<uint32_t>(std::ceil(u_max * fw)) - 1U
                     : 0U,
                 atlas.width - 1U));
    const uint32_t rect_y1 = std::max(
        rect_y0,
        std::min(static_cast<uint32_t>(std::ceil(v_max * fh)) > 0U
                     ? static_cast<uint32_t>(std::ceil(v_max * fh)) - 1U
                     : 0U,
                 atlas.height - 1U));

    const float fx0 = static_cast<float>(rect_x0);
    const float fy0 = static_cast<float>(rect_y0);
    const float fx1 = static_cast<float>(rect_x1);
    const float fy1 = static_cast<float>(rect_y1);

    const float sx = lerp(fx0, fx1, clamp(local_u, 0.0f, 1.0f));
    const float sy = lerp(fy0, fy1, clamp(local_v, 0.0f, 1.0f));

    const uint32_t x0 = std::clamp(static_cast<uint32_t>(std::floor(sx)), rect_x0, rect_x1);
    const uint32_t y0 = std::clamp(static_cast<uint32_t>(std::floor(sy)), rect_y0, rect_y1);
    const uint32_t x1 = std::min(x0 + 1U, rect_x1);
    const uint32_t y1 = std::min(y0 + 1U, rect_y1);

    const float tx = sx - static_cast<float>(x0);
    const float ty = sy - static_cast<float>(y0);

    const float w00 = (1.0f - tx) * (1.0f - ty);
    const float w10 = tx * (1.0f - ty);
    const float w01 = (1.0f - tx) * ty;
    const float w11 = tx * ty;

    const std::size_t stride = static_cast<std::size_t>(atlas.width);
    const uint8_t* data = atlas.albedo_rgba8.data();

    auto fetch = [&](uint32_t x, uint32_t y) noexcept -> Vec4 {
        const std::size_t off = (static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x)) * 4U;
        return {
            srgb_u8_to_linear_lut(data[off + 0U]),
            srgb_u8_to_linear_lut(data[off + 1U]),
            srgb_u8_to_linear_lut(data[off + 2U]),
            static_cast<float>(data[off + 3U]) * (1.0f / 255.0f)
        };
    };

    const Vec4 c00 = fetch(x0, y0);
    const Vec4 c10 = fetch(x1, y0);
    const Vec4 c01 = fetch(x0, y1);
    const Vec4 c11 = fetch(x1, y1);

    const float a00 = c00.w * w00;
    const float a10 = c10.w * w10;
    const float a01 = c01.w * w01;
    const float a11 = c11.w * w11;
    const float a_sum = a00 + a10 + a01 + a11;

    if (a_sum > 1e-4f) {
        const float inv_a = 1.0f / a_sum;
        return {
            (c00.x * a00 + c10.x * a10 + c01.x * a01 + c11.x * a11) * inv_a,
            (c00.y * a00 + c10.y * a10 + c01.y * a01 + c11.y * a11) * inv_a,
            (c00.z * a00 + c10.z * a10 + c01.z * a01 + c11.z * a11) * inv_a,
            a_sum
        };
    }
    return {0.0f, 0.0f, 0.0f, a_sum};
}

[[nodiscard]] inline Vec3 max_vec3(Vec3 a, Vec3 b) noexcept {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

[[nodiscard]] inline float luminance(Vec3 c) noexcept {
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

[[nodiscard]] inline bool is_sprite_valid(const umbra::art::MultiLayerSprite25D* sprite) noexcept {
    if (sprite == nullptr || sprite->width == 0 || sprite->height == 0) {
        return false;
    }
    const std::size_t expected =
        static_cast<std::size_t>(sprite->width) * static_cast<std::size_t>(sprite->height);
    return sprite->albedo_rgba.size() == expected &&
           sprite->normal_xyz.size() == expected &&
           sprite->drmo.size() == expected &&
           sprite->emissive_rgb.size() == expected;
}

struct SampledSpriteTexel {
    Vec4 albedo{0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec4 drmo{0.5f, 0.5f, 0.0f, 1.0f};
    Vec3 emissive{0.0f, 0.0f, 0.0f};
};

[[nodiscard]] inline SampledSpriteTexel sample_sprite_bilinear(
    const umbra::art::MultiLayerSprite25D& sprite,
    float u,
    float v) noexcept {
    const float fw = static_cast<float>(sprite.width);
    const float fh = static_cast<float>(sprite.height);
    const float sx = clamp(u, 0.0f, 1.0f) * (fw - 1.0f);
    const float sy = clamp(v, 0.0f, 1.0f) * (fh - 1.0f);

    const uint32_t x0 = static_cast<uint32_t>(std::floor(sx));
    const uint32_t y0 = static_cast<uint32_t>(std::floor(sy));
    const uint32_t x1 = std::min(x0 + 1U, sprite.width - 1U);
    const uint32_t y1 = std::min(y0 + 1U, sprite.height - 1U);

    const float tx = sx - static_cast<float>(x0);
    const float ty = sy - static_cast<float>(y0);

    const std::size_t w = static_cast<std::size_t>(sprite.width);
    const std::size_t i00 = static_cast<std::size_t>(y0) * w + static_cast<std::size_t>(x0);
    const std::size_t i10 = static_cast<std::size_t>(y0) * w + static_cast<std::size_t>(x1);
    const std::size_t i01 = static_cast<std::size_t>(y1) * w + static_cast<std::size_t>(x0);
    const std::size_t i11 = static_cast<std::size_t>(y1) * w + static_cast<std::size_t>(x1);

    const float w00 = (1.0f - tx) * (1.0f - ty);
    const float w10 = tx * (1.0f - ty);
    const float w01 = (1.0f - tx) * ty;
    const float w11 = tx * ty;

    SampledSpriteTexel out{};

    // Weight albedo RGB, normal & material attributes by alpha to avoid dark bleeding at edges.
    const float a00 = sprite.albedo_rgba[i00].w * w00;
    const float a10 = sprite.albedo_rgba[i10].w * w10;
    const float a01 = sprite.albedo_rgba[i01].w * w01;
    const float a11 = sprite.albedo_rgba[i11].w * w11;
    const float a_sum = a00 + a10 + a01 + a11;

    if (a_sum > 1e-4f) {
        const float inv_a = 1.0f / a_sum;
        out.albedo = {
            (sprite.albedo_rgba[i00].x * a00 + sprite.albedo_rgba[i10].x * a10 +
             sprite.albedo_rgba[i01].x * a01 + sprite.albedo_rgba[i11].x * a11) * inv_a,
            (sprite.albedo_rgba[i00].y * a00 + sprite.albedo_rgba[i10].y * a10 +
             sprite.albedo_rgba[i01].y * a01 + sprite.albedo_rgba[i11].y * a11) * inv_a,
            (sprite.albedo_rgba[i00].z * a00 + sprite.albedo_rgba[i10].z * a10 +
             sprite.albedo_rgba[i01].z * a01 + sprite.albedo_rgba[i11].z * a11) * inv_a,
            a_sum
        };
        const Vec3 n_sum = sprite.normal_xyz[i00] * a00 + sprite.normal_xyz[i10] * a10 +
                           sprite.normal_xyz[i01] * a01 + sprite.normal_xyz[i11] * a11;
        out.normal = normalize(n_sum * inv_a);
        out.drmo = (sprite.drmo[i00] * a00 + sprite.drmo[i10] * a10 +
                    sprite.drmo[i01] * a01 + sprite.drmo[i11] * a11) * inv_a;
        out.emissive = (sprite.emissive_rgb[i00] * a00 + sprite.emissive_rgb[i10] * a10 +
                        sprite.emissive_rgb[i01] * a01 + sprite.emissive_rgb[i11] * a11) * inv_a;
    } else {
        out.albedo = {0.0f, 0.0f, 0.0f, a_sum};
        out.normal = {0.0f, 0.0f, 1.0f};
        out.drmo = {0.5f, 0.5f, 0.0f, 1.0f};
        out.emissive = {0.0f, 0.0f, 0.0f};
    }
    return out;
}

[[nodiscard]] inline float sample_sprite_alpha_nearest(
    const umbra::art::MultiLayerSprite25D& sprite,
    float u,
    float v) noexcept {
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
        return 0.0f;
    }
    const uint32_t x = std::min(
        static_cast<uint32_t>(u * static_cast<float>(sprite.width)),
        sprite.width - 1U);
    const uint32_t y = std::min(
        static_cast<uint32_t>(v * static_cast<float>(sprite.height)),
        sprite.height - 1U);
    return sprite.albedo_rgba[static_cast<std::size_t>(y) * sprite.width + x].w;
}

[[nodiscard]] inline Vec3 eval_pbr_light(
    Vec3 albedo,
    Vec3 n,
    Vec3 v,
    Vec3 l,
    Vec3 radiance,
    float roughness,
    float metallic) noexcept {
    const float ndotl = saturate(dot(n, l));
    if (ndotl <= 0.0f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float ndotv = std::max(dot(n, v), 0.001f);
    const Vec3 h = normalize(v + l);
    const float ndoth = saturate(dot(n, h));
    const float hdotv = saturate(dot(h, v));

    const float r = clamp(roughness, 0.05f, 1.0f);
    const float alpha = r * r;
    const float alpha2 = alpha * alpha;

    // GGX Normal Distribution Function
    const float denom_d = ndoth * ndoth * (alpha2 - 1.0f) + 1.0f;
    const float d_ggx = alpha2 / std::max(kPi * denom_d * denom_d, 1e-5f);

    // Schlick-GGX Geometry Term
    const float k = (r + 1.0f) * (r + 1.0f) * 0.125f;
    const float g_v = ndotv / (ndotv * (1.0f - k) + k);
    const float g_l = ndotl / (ndotl * (1.0f - k) + k);
    const float g_term = g_v * g_l;

    // Fresnel-Schlick
    const Vec3 f0 = lerp(Vec3{0.04f, 0.04f, 0.04f}, albedo, metallic);
    const float one_minus_hv = 1.0f - hdotv;
    const float pow5 = one_minus_hv * one_minus_hv * one_minus_hv * one_minus_hv * one_minus_hv;
    const Vec3 fresnel = f0 + (Vec3{1.0f, 1.0f, 1.0f} - f0) * pow5;

    const Vec3 spec = fresnel * (d_ggx * g_term / std::max(4.0f * ndotv * ndotl, 1e-4f));
    const Vec3 k_d = (Vec3{1.0f, 1.0f, 1.0f} - fresnel) * (1.0f - metallic);
    const Vec3 diffuse = albedo * k_d * (1.0f / kPi);

    return (diffuse + spec) * radiance * ndotl;
}

struct CameraView {
    Vec2 cam_pos{};
    float world_w = 16.0f;
    float world_h = 10.0f;
    float inv_w = 1.0f;
    float inv_h = 1.0f;
    float fw = 1.0f;
    float fh = 1.0f;
    Aabb2D world_bounds{};

    [[nodiscard]] Vec2 screen_to_world(uint32_t px, uint32_t py) const noexcept {
        const float u = (static_cast<float>(px) + 0.5f) * inv_w;
        const float v = (static_cast<float>(py) + 0.5f) * inv_h;
        return {
            cam_pos.x + (u - 0.5f) * world_w,
            cam_pos.y + (0.5f - v) * world_h
        };
    }

    [[nodiscard]] Vec2 world_to_screen(Vec2 wp) const noexcept {
        return {
            ((wp.x - cam_pos.x) / world_w + 0.5f) * fw,
            (0.5f - (wp.y - cam_pos.y) / world_h) * fh
        };
    }
};

struct CulledPointLight {
    PointLight25D light{};
    uint32_t min_px = 0;
    uint32_t max_px = 0;
    uint32_t min_py = 0;
    uint32_t max_py = 0;
};

struct ParallaxColumnCache {
    float u = 0.0f;
    float layer1_y = 1.0f;
    float layer2_roof_y = 1.0f;
    float layer2_local = 0.0f;
    float layer2_h_rand = 0.0f;
    float layer2_sector = 0.0f;
    bool layer2_in_tower = false;
    float layer3_pillar_dist = 1.0f;
    float layer3_arch_apex = 1.0f;
};

struct TransformedSkinnedVertex {
    Vec2 screen{};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float depth_z = 0.0f;
};

class SoftwareRefBackend final : public IRenderBackend {
public:
    SoftwareRefBackend(uint32_t width, uint32_t height)
        : width_(std::max(width, 1U)),
          height_(std::max(height, 1U)),
          bloom_w_(std::max(width_ / 2U, 1U)),
          bloom_h_(std::max(height_ / 2U, 1U)) {
        const std::size_t pixel_count =
            static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
        const std::size_t bloom_count =
            static_cast<std::size_t>(bloom_w_) * static_cast<std::size_t>(bloom_h_);

        hdr_color_.resize(pixel_count);
        gb_albedo_.resize(pixel_count);
        gb_normal_.resize(pixel_count);
        gb_drmo_.resize(pixel_count);
        gb_emissive_.resize(pixel_count);
        gb_rim_.resize(pixel_count);
        gb_depth_.resize(pixel_count);
        gb_mask_.resize(pixel_count);

        bloom_a_.resize(bloom_count);
        bloom_b_.resize(bloom_count);
        srgb_rgb8_.resize(pixel_count * 3U);
        parallax_cols_.resize(width_);

        sorted_sprites_.reserve(256);
        culled_lights_.reserve(64);
        skinned_verts_.reserve(2048);
    }

    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "SoftwareRefBackend (C++23 2.5D Deferred RenderGraph)";
    }

    void render_frame(const RenderScene25D& scene) override {
        const auto start_tp = std::chrono::steady_clock::now();
        stats_ = RenderStats{};

        const CameraView cam = build_camera(scene);

        // 6-pass 2.5D Render Graph:
        pass_1_parallax_gothic(scene, cam);
        pass_2_gbuffer(scene, cam);
        pass_3_deferred_lighting_and_rim(scene, cam);
        pass_4_volumetric_fog_afterimages_and_slash(scene, cam);
        pass_5_separable_bloom();
        pass_6_aces_tonemap_and_srgb();

        const auto end_tp = std::chrono::steady_clock::now();
        stats_.render_ms =
            std::chrono::duration<double, std::milli>(end_tp - start_tp).count();
    }

    [[nodiscard]] bool save_ppm(const std::string& path) const override {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        const std::string header =
            "P6\n" + std::to_string(width_) + " " + std::to_string(height_) + "\n255\n";
        out.write(header.data(), static_cast<std::streamsize>(header.size()));
        out.write(
            reinterpret_cast<const char*>(srgb_rgb8_.data()),
            static_cast<std::streamsize>(srgb_rgb8_.size()));
        return out.good();
    }

    [[nodiscard]] uint32_t width() const noexcept override { return width_; }
    [[nodiscard]] uint32_t height() const noexcept override { return height_; }
    [[nodiscard]] RenderStats stats() const noexcept override { return stats_; }

    [[nodiscard]] std::span<const uint8_t> framebuffer_rgb8() const noexcept override {
        return srgb_rgb8_;
    }

private:
    [[nodiscard]] CameraView build_camera(const RenderScene25D& scene) const noexcept {
        CameraView cam{};
        cam.cam_pos = scene.camera_pos;
        cam.fw = static_cast<float>(width_);
        cam.fh = static_cast<float>(height_);
        cam.inv_w = 1.0f / cam.fw;
        cam.inv_h = 1.0f / cam.fh;
        cam.world_h = std::max(scene.viewport_world_height, 0.5f);
        cam.world_w = cam.world_h * (cam.fw * cam.inv_h);
        cam.world_bounds = Aabb2D::from_center_extents(
            cam.cam_pos,
            {cam.world_w * 0.5f, cam.world_h * 0.5f});
        return cam;
    }

    // -------------------------------------------------------------------------
    // PASS 1: Parallax Gótico (céu noturno, lua com halo, 3 camadas + neblina)
    // -------------------------------------------------------------------------
    void pass_1_parallax_gothic(const RenderScene25D& scene, const CameraView& cam) noexcept {
        const float aspect = cam.fw * cam.inv_h;
        const Vec2 moon_uv{0.76f - cam.cam_pos.x * 0.003f, 0.21f};
        constexpr float moon_radius = 0.072f;

        // Precompute column-invariant silhouettes for all 3 parallax layers
        for (uint32_t px = 0; px < width_; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) * cam.inv_w;
            ParallaxColumnCache& col_c = parallax_cols_[px];
            col_c.u = u;

            // Layer 1 (Far, parallax 0.10): Jagged Mountains & Cathedral Spires
            const float p1_x = (u - 0.5f) * cam.world_w + cam.cam_pos.x * 0.10f;
            const float ridge =
                0.50f -
                0.12f * std::sin(p1_x * 0.23f) -
                0.065f * std::sin(p1_x * 0.61f + 1.4f) -
                0.035f * std::abs(std::sin(p1_x * 1.15f));
            const float spire_cell = std::floor(p1_x * 0.18f);
            const float spire_local = fract(p1_x * 0.18f) - 0.5f;
            const float has_spire = hash11(spire_cell + 17.3f) > 0.52f ? 1.0f : 0.0f;
            const float spire_shape =
                std::max(0.0f, 1.0f - std::abs(spire_local) * 14.0f) * 0.19f * has_spire;
            col_c.layer1_y = ridge - spire_shape;

            // Layer 2 (Mid, parallax 0.24): Gothic Castle Towers & Battlements
            const float p2_x = (u - 0.5f) * cam.world_w + cam.cam_pos.x * 0.24f;
            const float sector = std::floor(p2_x * 0.28f);
            const float local2 = fract(p2_x * 0.28f);
            const float h_rand = hash11(sector * 3.17f + 5.1f);
            float roof_y = 0.64f - 0.05f * std::sin(p2_x * 0.35f);
            bool in_tower = false;
            if (local2 > 0.18f && local2 < 0.46f) {
                in_tower = true;
                const float tower_center = std::abs(local2 - 0.32f) / 0.14f;
                const float tower_top = 0.34f + h_rand * 0.12f;
                const float spire = tower_top - (1.0f - tower_center) * 0.11f;
                roof_y = std::min(roof_y, spire);
            } else if (local2 > 0.62f && local2 < 0.86f) {
                const float crenel = std::sin(local2 * 55.0f) > 0.0f ? 0.014f : 0.0f;
                roof_y = std::min(roof_y, 0.50f + h_rand * 0.06f - crenel);
            }
            col_c.layer2_roof_y = roof_y;
            col_c.layer2_local = local2;
            col_c.layer2_h_rand = h_rand;
            col_c.layer2_sector = sector;
            col_c.layer2_in_tower = in_tower;

            // Layer 3 (Near, parallax 0.45): Pointed Gothic Arches & Pillars
            const float p3_x = (u - 0.5f) * cam.world_w + cam.cam_pos.x * 0.45f;
            const float local3 = fract(p3_x / 4.2f);
            col_c.layer3_pillar_dist = std::min(local3, 1.0f - local3);
            const float arch_cx = local3 - 0.5f;
            col_c.layer3_arch_apex = 0.25f + 0.32f * std::pow(std::abs(arch_cx) * 2.0f, 1.55f);
        }

        for (uint32_t py = 0; py < height_; ++py) {
            const float v = (static_cast<float>(py) + 0.5f) * cam.inv_h; // 0 top .. 1 bottom
            const float sky_t = saturate(v * 1.18f);

            // Nocturnal dark-fantasy indigo sky gradient
            const Vec3 zenith_col{0.014f, 0.018f, 0.052f};
            const Vec3 mid_sky_col{0.036f, 0.050f, 0.115f};
            const Vec3 horizon_col{0.072f, 0.088f, 0.165f};
            const Vec3 base_sky = sky_t < 0.6f
                                      ? lerp(zenith_col, mid_sky_col, sky_t / 0.6f)
                                      : lerp(mid_sky_col, horizon_col, (sky_t - 0.6f) / 0.4f);

            const float star_cell_y = std::floor(v * 110.0f);
            const float cloud_fade = smoothstep(0.66f, 0.22f, v);
            const float cloud_y = v * 6.5f;
            const float depth_mist_l2 = saturate((v - 0.45f) * 1.4f);
            const float mist_l3 = smoothstep(0.55f, 1.0f, v);
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (uint32_t px = 0; px < width_; ++px) {
                const ParallaxColumnCache& col_c = parallax_cols_[px];
                const float u = col_c.u;
                const std::size_t idx = row_off + px;

                // Reset G-Buffer slots
                gb_mask_[idx] = kMaskSky;
                gb_depth_[idx] = -1.0e5f;
                gb_emissive_[idx] = {0.0f, 0.0f, 0.0f};
                gb_rim_[idx] = {0.0f, 0.0f, 0.0f, 1.0f};

                // Layer 3 early out (closest parallax occludes everything behind it)
                bool solid_arch = false;
                float edge_glow = 0.0f;
                if (col_c.layer3_pillar_dist < 0.085f && v > 0.18f) {
                    solid_arch = true;
                    if (col_c.layer3_pillar_dist > 0.068f) {
                        edge_glow = 1.0f;
                    }
                } else if (v > 0.16f && v < 0.42f && v < col_c.layer3_arch_apex) {
                    solid_arch = true;
                    if (col_c.layer3_arch_apex - v < 0.016f) {
                        edge_glow = 1.0f;
                    }
                } else if (v > 0.85f) {
                    solid_arch = true;
                }

                if (solid_arch) {
                    Vec3 arch_col = lerp(
                        Vec3{0.013f, 0.016f, 0.032f},
                        Vec3{0.038f, 0.048f, 0.088f},
                        mist_l3 * 0.72f);
                    if (edge_glow > 0.0f) {
                        arch_col += Vec3{0.055f, 0.075f, 0.135f};
                    }
                    hdr_color_[idx] = arch_col;
                    continue;
                }

                // Layer 2 (Mid castle) occludes Layer 1 and Sky
                if (v > col_c.layer2_roof_y) {
                    Vec3 mid_col = lerp(
                        Vec3{0.024f, 0.031f, 0.065f},
                        Vec3{0.054f, 0.070f, 0.128f},
                        depth_mist_l2 * 0.6f);

                    if (v - col_c.layer2_roof_y < 0.012f) {
                        mid_col += Vec3{0.08f, 0.11f, 0.20f};
                    }

                    if (col_c.layer2_in_tower && col_c.layer2_h_rand > 0.32f) {
                        const float win_x = std::abs(col_c.layer2_local - 0.32f);
                        const float win_y = v - (0.43f + col_c.layer2_h_rand * 0.09f);
                        if (win_x < 0.018f && win_y > 0.0f && win_y < 0.058f) {
                            const bool arch_top =
                                win_y > 0.014f || (win_x < 0.018f * (win_y / 0.014f));
                            if (arch_top) {
                                const float flicker =
                                    0.85f + 0.15f * std::sin(scene.time_sec * 5.0f + col_c.layer2_sector * 7.0f);
                                mid_col = Vec3{1.15f, 0.48f, 0.18f} * flicker;
                            }
                        }
                    }
                    hdr_color_[idx] = mid_col;
                    continue;
                }

                // Layer 1 (Far mountains & spires) occludes Sky
                if (v > col_c.layer1_y) {
                    const float fog_t = saturate((v - col_c.layer1_y) * 2.5f);
                    hdr_color_[idx] = lerp(
                        Vec3{0.038f, 0.052f, 0.105f},
                        Vec3{0.068f, 0.088f, 0.155f},
                        fog_t * 0.65f);
                    continue;
                }

                // Visible nocturnal sky + stars + full moon + backlit clouds
                Vec3 col = base_sky;

                if (v < 0.52f) {
                    const float star_cell_x = std::floor((u * 180.0f) + cam.cam_pos.x * 0.15f);
                    const float star_h = hash21(star_cell_x, star_cell_y);
                    if (star_h > 0.9935f) {
                        const float twinkle =
                            0.65f + 0.35f * std::sin(scene.time_sec * 2.4f + star_h * 90.0f);
                        const float fade = (1.0f - v / 0.52f) * twinkle;
                        col += Vec3{0.55f, 0.68f, 1.0f} * (fade * 0.55f);
                    }
                }

                const float dx_m = (u - moon_uv.x) * aspect;
                const float dy_m = v - moon_uv.y;
                const float dist_m = std::sqrt(dx_m * dx_m + dy_m * dy_m);

                const float halo_wide = std::exp(-dist_m * 3.8f) * 0.24f;
                const float halo_tight = std::exp(-dist_m * 14.0f) * 0.55f;
                col += Vec3{0.34f, 0.48f, 0.85f} * halo_wide +
                       Vec3{0.72f, 0.84f, 1.0f} * halo_tight;

                if (dist_m < moon_radius * 1.05f) {
                    const float disc = smoothstep(moon_radius * 1.03f, moon_radius * 0.94f, dist_m);
                    const float maria = fbm2(dx_m * 28.0f + 4.1f, dy_m * 28.0f + 1.7f);
                    const float crater_shade = lerp(0.74f, 1.06f, maria);
                    const Vec3 moon_core = Vec3{1.42f, 1.52f, 1.75f} * crater_shade;
                    col = lerp(col, moon_core, disc);
                }

                if (cloud_fade > 0.001f) {
                    const float cloud_x = u * 4.5f + cam.cam_pos.x * 0.018f + scene.time_sec * 0.014f;
                    const float c_noise = fbm2_fast(cloud_x, cloud_y);
                    const float cloud_mask = smoothstep(0.52f, 0.78f, c_noise) * cloud_fade;
                    if (cloud_mask > 0.001f) {
                        const float moon_backlit = std::exp(-dist_m * 4.5f);
                        const Vec3 cloud_col = lerp(
                            Vec3{0.032f, 0.040f, 0.078f},
                            Vec3{0.28f, 0.38f, 0.62f},
                            moon_backlit);
                        col = lerp(col, cloud_col, cloud_mask * 0.52f);
                    }
                }

                hdr_color_[idx] = col;
            }
        }

        stats_.draw_calls += 1;
    }

    // -------------------------------------------------------------------------
    // PASS 2: G-Buffer 2D + 2.5D (plataformas de pedra + sombras de contato + sprites)
    // -------------------------------------------------------------------------
    void pass_2_gbuffer(const RenderScene25D& scene, const CameraView& cam) noexcept {
        // 2A. Rasterize Gothic Stone Platforms
        for (const PlatformDrawCmd& plat : scene.platforms) {
            if (!plat.bounds.overlaps(cam.world_bounds)) {
                continue;
            }
            rasterize_platform(plat, cam);
            stats_.draw_calls += 1;
        }

        // 2B. Soft Contact Shadows cast by foreground sprites and 3D skinned meshes
        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.is_ghost || cmd.alpha <= 0.05f) {
                continue;
            }
            if (cmd.atlas != nullptr && cmd.atlas->valid()) {
                const Vec2 center = umbra::art::flipbook_world_center(
                    cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
                const Vec2 feet_pos{center.x, center.y - cmd.world_size.y * 0.5f};
                apply_contact_shadow_at(feet_pos, cmd.world_size.x * 0.42f, scene.platforms, cam);
            } else if (cmd.atlas == nullptr && is_sprite_valid(cmd.sprite)) {
                const Vec2 feet_pos{cmd.world_pos.x, cmd.world_pos.y - cmd.world_size.y * 0.5f};
                apply_contact_shadow_at(feet_pos, cmd.world_size.x * 0.42f, scene.platforms, cam);
            }
        }
        for (const SkinnedMeshDrawCmd& cmd : scene.skinned_meshes) {
            if (cmd.model == nullptr || cmd.model->primitives.empty() || cmd.world_scale <= 1e-4f) {
                continue;
            }
            apply_contact_shadow_at(cmd.world_pos, 0.62f * cmd.world_scale, scene.platforms, cam);
        }

        // 2C. Stable sort legacy non-ghost sprites back-to-front by z_layer
        sorted_sprites_.clear();
        for (std::size_t i = 0; i < scene.sprites.size(); ++i) {
            const SpriteDrawCmd& cmd = scene.sprites[i];
            if (cmd.atlas != nullptr || cmd.is_ghost || !is_sprite_valid(cmd.sprite) || cmd.alpha <= 0.01f) {
                continue;
            }
            const Aabb2D sprite_aabb = Aabb2D::from_center_extents(
                cmd.world_pos,
                {cmd.world_size.x * 0.55f, cmd.world_size.y * 0.55f});
            if (!sprite_aabb.overlaps(cam.world_bounds)) {
                continue;
            }
            sorted_sprites_.push_back(i);
        }

        std::stable_sort(
            sorted_sprites_.begin(),
            sorted_sprites_.end(),
            [&](std::size_t a, std::size_t b) noexcept {
                return scene.sprites[a].z_layer < scene.sprites[b].z_layer;
            });

        // 2D. Rasterize Multi-Layer 2.5D Sprites into G-Buffer
        for (const std::size_t idx : sorted_sprites_) {
            rasterize_sprite_gbuffer(scene.sprites[idx], cam);
            stats_.draw_calls += 1;
            stats_.sprites_drawn += 1;
        }

        // 2E. Rasterize 3D Skinned Meshes (glTF 2.0) into the same unified G-Buffer
        for (const SkinnedMeshDrawCmd& cmd : scene.skinned_meshes) {
            if (cmd.model == nullptr || cmd.model->primitives.empty() || cmd.world_scale <= 1e-4f) {
                continue;
            }
            rasterize_skinned_mesh_gbuffer(cmd, cam);
        }
    }

    void rasterize_platform(const PlatformDrawCmd& plat, const CameraView& cam) noexcept {
        const Vec2 tl = cam.world_to_screen({plat.bounds.min_x, plat.bounds.max_y});
        const Vec2 br = cam.world_to_screen({plat.bounds.max_x, plat.bounds.min_y});

        const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(tl.x)));
        const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(tl.y)));
        const int32_t x1 = std::min(static_cast<int32_t>(width_) - 1, static_cast<int32_t>(std::ceil(br.x)));
        const int32_t y1 = std::min(static_cast<int32_t>(height_) - 1, static_cast<int32_t>(std::ceil(br.y)));

        if (x0 > x1 || y0 > y1) {
            return;
        }

        const float plat_z = plat.one_way ? -0.05f : -0.10f;
        const float bevel_world = plat.one_way ? 0.08f : 0.14f;

        for (int32_t py = y0; py <= y1; ++py) {
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;
            for (int32_t px = x0; px <= x1; ++px) {
                const Vec2 wp = cam.screen_to_world(
                    static_cast<uint32_t>(px),
                    static_cast<uint32_t>(py));

                if (wp.x < plat.bounds.min_x || wp.x > plat.bounds.max_x ||
                    wp.y < plat.bounds.min_y || wp.y > plat.bounds.max_y) {
                    continue;
                }

                const std::size_t idx = row_off + static_cast<std::size_t>(px);
                if (plat_z < gb_depth_[idx]) {
                    continue;
                }

                const float dist_top = plat.bounds.max_y - wp.y;
                const float dist_bot = wp.y - plat.bounds.min_y;
                const float dist_left = wp.x - plat.bounds.min_x;
                const float dist_right = plat.bounds.max_x - wp.x;

                // World-space gothic stone ashlar masonry pattern
                const float brick_h = 0.55f;
                const float brick_w = 1.15f;
                const float row_idx = std::floor(wp.y / brick_h);
                const float bx = fract((wp.x + std::fmod(std::abs(row_idx), 2.0f) * 0.5f * brick_w) / brick_w);
                const float by = fract(wp.y / brick_h);

                const float mortar_x = smoothstep(0.0f, 0.045f, bx) * smoothstep(0.0f, 0.045f, 1.0f - bx);
                const float mortar_y = smoothstep(0.0f, 0.07f, by) * smoothstep(0.0f, 0.07f, 1.0f - by);
                const float mortar = mortar_x * mortar_y;

                const float grain = fbm2(wp.x * 5.2f, wp.y * 5.2f);
                const float brick_id = hash21(std::floor(wp.x / brick_w), row_idx);

                Vec3 albedo{};
                float roughness = 0.78f;
                float metallic = 0.08f;
                float ao = lerp(0.32f, 1.0f, mortar);

                if (plat.one_way) {
                    // Ornate dark wrought-iron & carved stone bridge ledge
                    const bool trim_band = dist_top < 0.09f || dist_bot < 0.07f;
                    albedo = trim_band
                                 ? Vec3{0.18f, 0.20f, 0.26f} * lerp(0.85f, 1.15f, grain)
                                 : Vec3{0.11f, 0.12f, 0.16f} * lerp(0.80f, 1.10f, grain);
                    roughness = trim_band ? 0.34f : 0.62f;
                    metallic = trim_band ? 0.65f : 0.25f;
                } else {
                    // Carved dark gothic flagstone & weathered masonry
                    const Vec3 stone_base = lerp(
                        Vec3{0.10f, 0.11f, 0.15f},
                        Vec3{0.18f, 0.19f, 0.24f},
                        0.45f * brick_id + 0.55f * grain);
                    // Subtle top cornice highlight
                    const float top_slab = smoothstep(0.24f, 0.04f, dist_top);
                    albedo = lerp(stone_base, Vec3{0.21f, 0.23f, 0.29f}, top_slab * 0.45f);
                    albedo *= lerp(0.42f, 1.0f, mortar);
                    roughness = lerp(0.88f, 0.64f, top_slab * 0.5f + grain * 0.3f);
                    metallic = 0.08f;
                }

                // Procedural bevel + brick seam normal map
                Vec3 n{0.0f, 0.0f, 1.0f};
                if (dist_top < bevel_world) {
                    n.y += (1.0f - dist_top / bevel_world) * 1.15f;
                }
                if (dist_bot < bevel_world) {
                    n.y -= (1.0f - dist_bot / bevel_world) * 0.85f;
                }
                if (dist_left < bevel_world) {
                    n.x -= (1.0f - dist_left / bevel_world) * 0.90f;
                }
                if (dist_right < bevel_world) {
                    n.x += (1.0f - dist_right / bevel_world) * 0.90f;
                }

                // Subtle brick relief normal perturbation
                if (bx < 0.08f) {
                    n.x -= 0.35f;
                } else if (bx > 0.92f) {
                    n.x += 0.35f;
                }
                if (by < 0.10f) {
                    n.y -= 0.35f;
                } else if (by > 0.90f) {
                    n.y += 0.35f;
                }
                n.x += (grain - 0.5f) * 0.22f;
                n.y += (value_noise_2d(wp.x * 9.0f + 3.1f, wp.y * 9.0f) - 0.5f) * 0.22f;
                n = normalize(n);

                gb_albedo_[idx] = albedo;
                gb_normal_[idx] = n;
                gb_drmo_[idx] = {0.5f, roughness, metallic, ao};
                gb_emissive_[idx] = {0.0f, 0.0f, 0.0f};
                gb_rim_[idx] = {0.22f, 0.34f, 0.58f, 3.8f};
                gb_depth_[idx] = plat_z;
                gb_mask_[idx] = kMaskPlatform;
            }
        }
    }

    void apply_contact_shadow_at(
        Vec2 feet_pos,
        float half_w,
        const std::vector<PlatformDrawCmd>& platforms,
        const CameraView& cam) noexcept {
        float best_gap = 2.6f;
        const PlatformDrawCmd* ground = nullptr;
        for (const PlatformDrawCmd& plat : platforms) {
            if (feet_pos.x + half_w < plat.bounds.min_x ||
                feet_pos.x - half_w > plat.bounds.max_x) {
                continue;
            }
            const float gap = feet_pos.y - plat.bounds.max_y;
            if (gap >= -0.35f && gap < best_gap) {
                best_gap = gap;
                ground = &plat;
            }
        }
        if (ground == nullptr) {
            return;
        }

        const float height_fade = 1.0f - saturate(std::max(best_gap, 0.0f) / 2.6f);
        const float rx = std::max(half_w * lerp(0.55f, 1.05f, height_fade), 0.15f);
        const float ry = 0.24f;
        const Vec2 center{feet_pos.x, ground->bounds.max_y - 0.04f};

        const Vec2 tl = cam.world_to_screen({center.x - rx, center.y + ry});
        const Vec2 br = cam.world_to_screen({center.x + rx, center.y - ry});

        const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(tl.x)));
        const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(tl.y)));
        const int32_t x1 = std::min(static_cast<int32_t>(width_) - 1, static_cast<int32_t>(std::ceil(br.x)));
        const int32_t y1 = std::min(static_cast<int32_t>(height_) - 1, static_cast<int32_t>(std::ceil(br.y)));

        for (int32_t py = y0; py <= y1; ++py) {
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;
            for (int32_t px = x0; px <= x1; ++px) {
                const std::size_t idx = row_off + static_cast<std::size_t>(px);
                if (gb_mask_[idx] != kMaskPlatform) {
                    continue;
                }
                const Vec2 wp = cam.screen_to_world(
                    static_cast<uint32_t>(px),
                    static_cast<uint32_t>(py));
                const float nx = (wp.x - center.x) / rx;
                const float ny = (wp.y - center.y) / ry;
                const float d2 = nx * nx + ny * ny;
                if (d2 < 1.0f) {
                    const float shadow = (1.0f - d2) * (1.0f - d2) * 0.72f * height_fade;
                    gb_drmo_[idx].w *= (1.0f - shadow);
                    gb_albedo_[idx] *= (1.0f - shadow * 0.55f);
                }
            }
        }
    }

    void rasterize_sprite_gbuffer(const SpriteDrawCmd& cmd, const CameraView& cam) noexcept {
        const umbra::art::MultiLayerSprite25D& sprite = *cmd.sprite;
        const umbra::art::Material25D& mat = cmd.material;

        const Vec2 half_sz{cmd.world_size.x * 0.5f, cmd.world_size.y * 0.5f};
        const Vec2 tl = cam.world_to_screen({cmd.world_pos.x - half_sz.x, cmd.world_pos.y + half_sz.y});
        const Vec2 br = cam.world_to_screen({cmd.world_pos.x + half_sz.x, cmd.world_pos.y - half_sz.y});

        const float span_x = br.x - tl.x;
        const float span_y = br.y - tl.y;
        if (span_x < 0.5f || span_y < 0.5f) {
            return;
        }

        const int32_t outline_pad =
            mat.outline_width > 0.0f ? static_cast<int32_t>(std::ceil(mat.outline_width)) + 1 : 0;

        const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(tl.x)) - outline_pad);
        const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(tl.y)) - outline_pad);
        const int32_t x1 = std::min(
            static_cast<int32_t>(width_) - 1,
            static_cast<int32_t>(std::ceil(br.x)) + outline_pad);
        const int32_t y1 = std::min(
            static_cast<int32_t>(height_) - 1,
            static_cast<int32_t>(std::ceil(br.y)) + outline_pad);

        const float inv_span_x = 1.0f / span_x;
        const float inv_span_y = 1.0f / span_y;
        const float du_outline = mat.outline_width * inv_span_x;
        const float dv_outline = mat.outline_width * inv_span_y;

        for (int32_t py = y0; py <= y1; ++py) {
            const float raw_v = (static_cast<float>(py) + 0.5f - tl.y) * inv_span_y;
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (int32_t px = x0; px <= x1; ++px) {
                float raw_u = (static_cast<float>(px) + 0.5f - tl.x) * inv_span_x;
                if (cmd.flip_x) {
                    raw_u = 1.0f - raw_u;
                }

                const bool inside = (raw_u >= 0.0f && raw_u <= 1.0f && raw_v >= 0.0f && raw_v <= 1.0f);
                const std::size_t idx = row_off + static_cast<std::size_t>(px);

                if (inside) {
                    const SampledSpriteTexel tex = sample_sprite_bilinear(sprite, raw_u, raw_v);
                    const float eff_alpha = tex.albedo.w * mat.albedo_tint.w * cmd.alpha;

                    if (eff_alpha >= 0.35f) {
                        const float pixel_z = cmd.z_layer + tex.drmo.x * 0.45f;
                        if (pixel_z >= gb_depth_[idx]) {
                            Vec3 albedo{
                                tex.albedo.x * mat.albedo_tint.x,
                                tex.albedo.y * mat.albedo_tint.y,
                                tex.albedo.z * mat.albedo_tint.z
                            };

                            // Normal map with exact flip_x X-inversion and material strength
                            Vec3 n = tex.normal;
                            if (cmd.flip_x) {
                                n.x = -n.x;
                            }
                            n = normalize(lerp(Vec3{0.0f, 0.0f, 1.0f}, n, mat.normal_strength));

                            const float roughness =
                                clamp(lerp(tex.drmo.y, mat.roughness, 0.35f), 0.05f, 0.98f);
                            const float metallic =
                                saturate(tex.drmo.z * (0.45f + 0.55f * mat.metallic));
                            const float ao = clamp(tex.drmo.w, 0.1f, 1.0f);

                            // Preserve authored emissive hue when saturated; tint neutral masks by material
                            const float e_max = std::max({tex.emissive.x, tex.emissive.y, tex.emissive.z});
                            const float e_min = std::min({tex.emissive.x, tex.emissive.y, tex.emissive.z});
                            const float e_sat = e_max > 1e-4f ? (e_max - e_min) / e_max : 0.0f;
                            Vec3 emissive =
                                lerp(tex.emissive * mat.emissive_color, tex.emissive, e_sat) *
                                mat.emissive_intensity;

                            if (mat.hit_flash > 0.001f) {
                                const float flash = saturate(mat.hit_flash);
                                albedo = lerp(albedo, Vec3{1.0f, 0.94f, 0.85f}, flash * 0.85f);
                                emissive += Vec3{1.8f, 1.5f, 1.15f} * flash;
                            }

                            gb_albedo_[idx] = albedo;
                            gb_normal_[idx] = n;
                            gb_drmo_[idx] = {tex.drmo.x, roughness, metallic, ao};
                            gb_emissive_[idx] = emissive;
                            gb_rim_[idx] = {
                                mat.rim_color.x * mat.rim_intensity,
                                mat.rim_color.y * mat.rim_intensity,
                                mat.rim_color.z * mat.rim_intensity,
                                std::max(mat.rim_power, 0.5f)
                            };
                            gb_depth_[idx] = pixel_z;
                            gb_mask_[idx] = kMaskSprite;
                        }
                        continue;
                    }
                }

                // Subtle silhouette outline outside opaque alpha boundary
                if (mat.outline_width > 0.0f) {
                    const float outline_z = cmd.z_layer - 0.015f;
                    if (outline_z >= gb_depth_[idx]) {
                        const float a_l = sample_sprite_alpha_nearest(sprite, raw_u - du_outline, raw_v);
                        const float a_r = sample_sprite_alpha_nearest(sprite, raw_u + du_outline, raw_v);
                        const float a_u = sample_sprite_alpha_nearest(sprite, raw_u, raw_v - dv_outline);
                        const float a_d = sample_sprite_alpha_nearest(sprite, raw_u, raw_v + dv_outline);
                        const float neighbor_max = std::max({a_l, a_r, a_u, a_d});

                        if (neighbor_max >= 0.45f) {
                            gb_albedo_[idx] = mat.outline_color;
                            // Outward edge normal for crisp subtle rim catch on silhouettes
                            const Vec3 edge_n = normalize(Vec3{
                                (cmd.flip_x ? 1.0f : -1.0f) * (a_r - a_l),
                                a_d - a_u,
                                0.35f
                            });
                            gb_normal_[idx] = edge_n;
                            gb_drmo_[idx] = {0.1f, 0.75f, 0.05f, 0.7f};
                            gb_emissive_[idx] = {0.0f, 0.0f, 0.0f};
                            gb_rim_[idx] = {
                                mat.rim_color.x * mat.rim_intensity * 0.55f,
                                mat.rim_color.y * mat.rim_intensity * 0.55f,
                                mat.rim_color.z * mat.rim_intensity * 0.55f,
                                std::max(mat.rim_power * 0.85f, 0.5f)
                            };
                            gb_depth_[idx] = outline_z;
                            gb_mask_[idx] = kMaskSprite;
                        }
                    }
                }
            }
        }
    }

    void rasterize_skinned_mesh_gbuffer(
        const SkinnedMeshDrawCmd& cmd,
        const CameraView& cam) noexcept {
        const assets::GltfModel& model = *cmd.model;
        const art::Material25D& mat25d = cmd.material;
        const Mat4 rot = Mat4::multiply(
            Mat4::rotation_x(cmd.pitch_degrees * kDegToRad),
            Mat4::rotation_y(cmd.yaw_degrees * kDegToRad));

        const float flash = saturate(mat25d.hit_flash);
        const bool apply_normal_strength = std::abs(mat25d.normal_strength - 1.0f) > 1e-3f;
        bool drew_any_primitive = false;

        for (const assets::MeshPrimitive& prim : model.primitives) {
            if (prim.vertices.empty() || prim.indices.size() < 3U) {
                continue;
            }

            assets::PbrMaterial pbr_mat{};
            if (prim.material_index >= 0 &&
                static_cast<std::size_t>(prim.material_index) < model.materials.size()) {
                pbr_mat = model.materials[static_cast<std::size_t>(prim.material_index)];
            }

            const float mat_alpha = pbr_mat.base_color.w * mat25d.albedo_tint.w;
            if (mat_alpha < 0.2f) {
                continue;
            }

            const Vec3 mat_albedo{
                pbr_mat.base_color.x * mat25d.albedo_tint.x,
                pbr_mat.base_color.y * mat25d.albedo_tint.y,
                pbr_mat.base_color.z * mat25d.albedo_tint.z
            };
            const float roughness = clamp(pbr_mat.roughness, 0.04f, 0.98f);
            const float metallic = saturate(pbr_mat.metallic);

            Vec3 emissive = pbr_mat.emissive * std::max(mat25d.emissive_intensity, 0.0f);
            if (flash > 0.001f) {
                emissive += Vec3{1.8f, 1.5f, 1.15f} * flash;
            }

            const float rim_scale = saturate(pbr_mat.rim_mask) * mat25d.rim_intensity;
            const Vec4 rim_vec{
                mat25d.rim_color.x * rim_scale,
                mat25d.rim_color.y * rim_scale,
                mat25d.rim_color.z * rim_scale,
                std::max(mat25d.rim_power, 0.5f)
            };

            // Stage 1: LBS 4-bone skinning + orientation + optional X-mirror + 2.5D projection
            skinned_verts_.resize(prim.vertices.size());
            const bool has_bones = !cmd.bone_palette.empty();

            for (std::size_t vi = 0; vi < prim.vertices.size(); ++vi) {
                const assets::SkinnedVertex& sv = prim.vertices[vi];
                Vec3 local_pos = sv.position;
                Vec3 local_nrm = sv.normal;

                if (has_bones) {
                    const std::array<float, 4> ws = {
                        sv.weights.x, sv.weights.y, sv.weights.z, sv.weights.w
                    };
                    Vec3 p_acc{0.0f, 0.0f, 0.0f};
                    Vec3 n_acc{0.0f, 0.0f, 0.0f};
                    float w_sum = 0.0f;

                    for (std::size_t b = 0; b < 4U; ++b) {
                        const float wb = ws[b];
                        if (wb <= 1e-6f) {
                            continue;
                        }
                        const std::size_t j = static_cast<std::size_t>(sv.joints[b]);
                        if (j < cmd.bone_palette.size()) {
                            p_acc += cmd.bone_palette[j].transform_point(sv.position) * wb;
                            n_acc += cmd.bone_palette[j].transform_dir(sv.normal) * wb;
                        } else {
                            p_acc += sv.position * wb;
                            n_acc += sv.normal * wb;
                        }
                        w_sum += wb;
                    }

                    if (w_sum > 1e-6f) {
                        const float inv_w = 1.0f / w_sum;
                        local_pos = p_acc * inv_w;
                        local_nrm = n_acc * inv_w;
                    }
                }

                Vec3 posed_pos = rot.transform_point(local_pos);
                Vec3 posed_nrm = normalize(rot.transform_dir(local_nrm));

                if (cmd.flip_x) {
                    posed_pos.x = -posed_pos.x;
                    posed_nrm.x = -posed_nrm.x;
                }

                const Vec2 wp{
                    cmd.world_pos.x + posed_pos.x * cmd.world_scale,
                    cmd.world_pos.y + posed_pos.y * cmd.world_scale
                };
                // Keep 3D character depth slice cleanly in front of -0.10f platforms while
                // preserving exact monotonic 3D self-occlusion and z_layer ordering.
                const float depth_z = cmd.z_layer + 0.20f + posed_pos.z * cmd.world_scale * 0.25f;

                skinned_verts_[vi] = TransformedSkinnedVertex{
                    cam.world_to_screen(wp),
                    posed_nrm,
                    sv.color,
                    depth_z
                };
            }

            // Stage 2: Triangle rasterization into unified G-Buffer with backface culling
            const std::size_t vert_count = skinned_verts_.size();
            for (std::size_t ti = 0; ti + 2U < prim.indices.size(); ti += 3U) {
                const uint32_t idx0 = prim.indices[ti + 0U];
                uint32_t idx1 = prim.indices[ti + 1U];
                uint32_t idx2 = prim.indices[ti + 2U];

                if (idx0 >= vert_count || idx1 >= vert_count || idx2 >= vert_count) {
                    continue;
                }
                if (cmd.flip_x) {
                    std::swap(idx1, idx2);
                }

                const TransformedSkinnedVertex& v0 = skinned_verts_[idx0];
                const TransformedSkinnedVertex& v1 = skinned_verts_[idx1];
                const TransformedSkinnedVertex& v2 = skinned_verts_[idx2];

                const Vec2& s0 = v0.screen;
                const Vec2& s1 = v1.screen;
                const Vec2& s2 = v2.screen;

                // World-space CCW front-facing triangles have negative signed area in Y-down screen space.
                const float area = (s1.x - s0.x) * (s2.y - s0.y) - (s2.x - s0.x) * (s1.y - s0.y);
                if (area >= -1e-5f) {
                    continue;
                }
                const float inv_area = 1.0f / area;

                const int32_t min_x = std::max(
                    0,
                    static_cast<int32_t>(std::floor(std::min({s0.x, s1.x, s2.x}))));
                const int32_t max_x = std::min(
                    static_cast<int32_t>(width_) - 1,
                    static_cast<int32_t>(std::ceil(std::max({s0.x, s1.x, s2.x}))));
                const int32_t min_y = std::max(
                    0,
                    static_cast<int32_t>(std::floor(std::min({s0.y, s1.y, s2.y}))));
                const int32_t max_y = std::min(
                    static_cast<int32_t>(height_) - 1,
                    static_cast<int32_t>(std::ceil(std::max({s0.y, s1.y, s2.y}))));

                if (min_x > max_x || min_y > max_y) {
                    continue;
                }

                for (int32_t py = min_y; py <= max_y; ++py) {
                    const float fy = static_cast<float>(py) + 0.5f;
                    const std::size_t row_off = static_cast<std::size_t>(py) * width_;

                    for (int32_t px = min_x; px <= max_x; ++px) {
                        const float fx = static_cast<float>(px) + 0.5f;

                        const float w0 =
                            ((s1.x - fx) * (s2.y - fy) - (s2.x - fx) * (s1.y - fy)) * inv_area;
                        const float w1 =
                            ((s2.x - fx) * (s0.y - fy) - (s0.x - fx) * (s2.y - fy)) * inv_area;
                        const float w2 = 1.0f - w0 - w1;

                        if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) {
                            continue;
                        }

                        const std::size_t dst = row_off + static_cast<std::size_t>(px);
                        const float z = v0.depth_z * w0 + v1.depth_z * w1 + v2.depth_z * w2;
                        if (z < gb_depth_[dst]) {
                            continue;
                        }

                        Vec3 n = normalize(v0.normal * w0 + v1.normal * w1 + v2.normal * w2);
                        if (apply_normal_strength) {
                            n = normalize(lerp(Vec3{0.0f, 0.0f, 1.0f}, n, mat25d.normal_strength));
                        }

                        const Vec4 vc = v0.color * w0 + v1.color * w1 + v2.color * w2;
                        Vec3 albedo{
                            mat_albedo.x * vc.x,
                            mat_albedo.y * vc.y,
                            mat_albedo.z * vc.z
                        };
                        if (flash > 0.001f) {
                            albedo = lerp(albedo, Vec3{1.0f, 0.94f, 0.85f}, flash * 0.85f);
                        }

                        const float ao = clamp(0.72f + 0.28f * (n.y * 0.5f + 0.5f), 0.55f, 1.0f);

                        gb_albedo_[dst] = albedo;
                        gb_normal_[dst] = n;
                        gb_drmo_[dst] = {
                            saturate(0.5f + (z - cmd.z_layer) * 0.5f),
                            roughness,
                            metallic,
                            ao
                        };
                        gb_emissive_[dst] = emissive;
                        gb_rim_[dst] = rim_vec;
                        gb_depth_[dst] = z;
                        gb_mask_[dst] = kMaskSprite;
                    }
                }
            }

            stats_.draw_calls += 1;
            drew_any_primitive = true;
        }

        if (drew_any_primitive) {
            stats_.sprites_drawn += 1;
        }
    }

    // -------------------------------------------------------------------------
    // PASS 3: Deferred Lighting (Directional + Point Lights GGX + Fresnel Rim)
    // -------------------------------------------------------------------------
    void pass_3_deferred_lighting_and_rim(
        const RenderScene25D& scene,
        const CameraView& cam) noexcept {
        // Precompute screen-space bounding boxes for point light culling
        culled_lights_.clear();
        for (const PointLight25D& light : scene.lights) {
            if (light.intensity <= 0.001f || light.radius <= 0.01f) {
                continue;
            }
            const Aabb2D l_aabb = Aabb2D::from_center_extents(
                {light.pos.x, light.pos.y},
                {light.radius, light.radius});
            if (!l_aabb.overlaps(cam.world_bounds)) {
                continue;
            }
            const Vec2 tl = cam.world_to_screen({l_aabb.min_x, l_aabb.max_y});
            const Vec2 br = cam.world_to_screen({l_aabb.max_x, l_aabb.min_y});

            const int32_t max_w_i = static_cast<int32_t>(width_) - 1;
            const int32_t max_h_i = static_cast<int32_t>(height_) - 1;
            const int32_t min_px_i = static_cast<int32_t>(
                std::clamp(std::floor(tl.x), 0.0f, static_cast<float>(max_w_i)));
            const int32_t min_py_i = static_cast<int32_t>(
                std::clamp(std::floor(tl.y), 0.0f, static_cast<float>(max_h_i)));
            const int32_t max_px_i = static_cast<int32_t>(
                std::clamp(std::ceil(br.x), -1.0f, static_cast<float>(max_w_i)));
            const int32_t max_py_i = static_cast<int32_t>(
                std::clamp(std::ceil(br.y), -1.0f, static_cast<float>(max_h_i)));
            if (max_px_i < min_px_i || max_py_i < min_py_i) {
                continue;
            }

            CulledPointLight cl{};
            cl.light = light;
            cl.min_px = static_cast<uint32_t>(min_px_i);
            cl.min_py = static_cast<uint32_t>(min_py_i);
            cl.max_px = static_cast<uint32_t>(max_px_i);
            cl.max_py = static_cast<uint32_t>(max_py_i);
            culled_lights_.push_back(cl);
        }

        const Vec3 sun_l = normalize(Vec3{-scene.sun.dir.x, -scene.sun.dir.y, -scene.sun.dir.z});
        const Vec3 sun_rad = scene.sun.color * scene.sun.intensity;

        uint32_t lights_eval_count = 0;

        for (uint32_t py = 0; py < height_; ++py) {
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;
            for (uint32_t px = 0; px < width_; ++px) {
                const std::size_t idx = row_off + px;
                const uint8_t mask = gb_mask_[idx];
                if (mask == kMaskSky) {
                    continue;
                }

                const Vec2 wp = cam.screen_to_world(px, py);
                const Vec3 pos{wp.x, wp.y, gb_depth_[idx]};
                const Vec3 albedo = gb_albedo_[idx];
                const Vec3 n = gb_normal_[idx];
                const Vec4 drmo = gb_drmo_[idx];
                const float roughness = drmo.y;
                const float metallic = drmo.z;
                const float ao = drmo.w;

                // Shallow perspective view vector for subtle 2.5D specular parallax
                const Vec3 v = normalize(Vec3{
                    (cam.cam_pos.x - pos.x) * 0.14f,
                    (cam.cam_pos.y - pos.y) * 0.14f,
                    1.0f
                });

                // Nocturnal hemisphere ambient + subtle sky specular bounce for steel armors
                const float hemi_t = saturate(n.y * 0.5f + 0.5f);
                const Vec3 ambient_col = lerp(
                    Vec3{0.032f, 0.030f, 0.052f},
                    Vec3{0.085f, 0.115f, 0.195f},
                    hemi_t);
                Vec3 color = albedo * ambient_col * (ao * (1.0f - metallic * 0.55f));

                if (metallic > 0.15f) {
                    const Vec3 refl = umbra::math::reflect(Vec3{-v.x, -v.y, -v.z}, n);
                    const float env_up = saturate(refl.y * 0.5f + 0.5f);
                    const Vec3 env_col = lerp(
                        Vec3{0.03f, 0.04f, 0.07f},
                        Vec3{0.26f, 0.36f, 0.62f},
                        env_up);
                    color += albedo * env_col * (metallic * (1.0f - roughness * 0.72f) * ao * 0.55f);
                }

                // Directional moonlight
                color += eval_pbr_light(albedo, n, v, sun_l, sun_rad, roughness, metallic) * ao;

                // Point lights (culled by screen-space AABB)
                float rim_light_boost = saturate(dot(n, sun_l) * 0.5f + 0.5f) * 0.75f;
                Vec3 rim_tint_accum = {
                    gb_rim_[idx].x * (0.65f + 0.35f * scene.sun.color.x),
                    gb_rim_[idx].y * (0.65f + 0.35f * scene.sun.color.y),
                    gb_rim_[idx].z * (0.65f + 0.35f * scene.sun.color.z)
                };

                for (const CulledPointLight& cl : culled_lights_) {
                    if (px < cl.min_px || px > cl.max_px || py < cl.min_py || py > cl.max_py) {
                        continue;
                    }
                    const Vec3 to_light = cl.light.pos - pos;
                    const float dist = length(to_light);
                    if (dist >= cl.light.radius) {
                        continue;
                    }
                    lights_eval_count += 1;

                    const Vec3 l = to_light * (1.0f / std::max(dist, 1e-4f));
                    const float norm_d = dist / cl.light.radius;
                    const float window = saturate(1.0f - norm_d * norm_d);
                    const float att = (window * window) / (1.0f + 0.28f * dist * dist);
                    const Vec3 rad = cl.light.color * (cl.light.intensity * att);

                    color += eval_pbr_light(albedo, n, v, l, rad, roughness, metallic);

                    // Nearby lights also energize and tint the silhouette rim
                    const float side_wrap = saturate(dot(n, l) * 0.55f + 0.45f);
                    rim_light_boost += att * side_wrap * 0.85f;
                    rim_tint_accum += cl.light.color * (att * side_wrap * 0.65f);
                }

                // Dramatic Fresnel Rim Lighting (Shadow Hunter: Lost World signature)
                const float ndotv = saturate(dot(n, v));
                const float rim_power = gb_rim_[idx].w;
                const float fresnel = std::pow(1.0f - ndotv, rim_power);

                if (mask == kMaskSprite) {
                    const float rim_factor = fresnel * (0.48f + 0.85f * saturate(rim_light_boost));
                    color += rim_tint_accum * rim_factor;
                } else {
                    // Subtle top-ledge moonlight rim on gothic stone platforms
                    const float top_mask = smoothstep(0.22f, 0.75f, n.y);
                    color += Vec3{gb_rim_[idx].x, gb_rim_[idx].y, gb_rim_[idx].z} *
                             (fresnel * top_mask * 0.65f);
                }

                // HDR Emissive (glowing eyes, arcane runes, hit flash)
                color += gb_emissive_[idx];

                hdr_color_[idx] = color;
            }
        }

        stats_.lights_evaluated = lights_eval_count;
        stats_.draw_calls += 1;
    }

    // -------------------------------------------------------------------------
    // PASS 4: Neblina Volumétrica + Afterimages (SoTN) + Slash Ribbon HDR
    // -------------------------------------------------------------------------
    void pass_4_volumetric_fog_afterimages_and_slash(
        const RenderScene25D& scene,
        const CameraView& cam) noexcept {
        // 4A. Animated Volumetric Ground Mist + Point-Light Atmospheric Scatter
        for (uint32_t py = 0; py < height_; ++py) {
            const float v = (static_cast<float>(py) + 0.5f) * cam.inv_h;
            const float ground_band = smoothstep(0.42f, 0.98f, v);
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (uint32_t px = 0; px < width_; ++px) {
                const std::size_t idx = row_off + px;
                const Vec2 wp = cam.screen_to_world(px, py);

                if (ground_band > 0.001f) {
                    const float wisps = fbm2_fast(wp.x * 0.36f + scene.time_sec * 0.16f, wp.y * 0.52f);

                    // Keep character silhouettes crisp (less fog over foreground sprites)
                    const uint8_t mask = gb_mask_[idx];
                    const float depth_scale =
                        mask == kMaskSky ? 0.42f : (mask == kMaskPlatform ? 0.24f : 0.12f);
                    const float fog_alpha = saturate(ground_band * wisps * depth_scale);
                    const Vec3 fog_color{0.10f, 0.14f, 0.24f};

                    hdr_color_[idx] = lerp(hdr_color_[idx], fog_color, fog_alpha);
                }

                // Soft volumetric scatter halo around dynamic point lights
                for (const CulledPointLight& cl : culled_lights_) {
                    if (px < cl.min_px || px > cl.max_px || py < cl.min_py || py > cl.max_py) {
                        continue;
                    }
                    const float dx = wp.x - cl.light.pos.x;
                    const float dy = wp.y - cl.light.pos.y;
                    const float d2 = dx * dx + dy * dy;
                    const float r2 = cl.light.radius * cl.light.radius;
                    if (d2 < r2) {
                        const float t = 1.0f - std::sqrt(d2 / r2);
                        const float scatter = t * t * t * 0.09f * cl.light.intensity;
                        hdr_color_[idx] += cl.light.color * scatter;
                    }
                }
            }
        }
        stats_.draw_calls += 1;

        // 4A2. Direct RGBA8 Flipbook 2D Sprites (normal & ghost, grouped by atlas_id)
        sorted_flipbooks_.clear();
        for (std::size_t i = 0; i < scene.sprites.size(); ++i) {
            const SpriteDrawCmd& cmd = scene.sprites[i];
            if (cmd.atlas == nullptr || !cmd.atlas->valid() || cmd.alpha <= 0.01f) {
                continue;
            }
            const Vec2 center = umbra::art::flipbook_world_center(
                cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
            const Aabb2D sprite_aabb = Aabb2D::from_center_extents(
                center,
                {cmd.world_size.x * 0.55f, cmd.world_size.y * 0.55f});
            if (!sprite_aabb.overlaps(cam.world_bounds)) {
                continue;
            }
            sorted_flipbooks_.push_back(i);
        }
        std::stable_sort(
            sorted_flipbooks_.begin(),
            sorted_flipbooks_.end(),
            [&](std::size_t a, std::size_t b) noexcept {
                const SpriteDrawCmd& ca = scene.sprites[a];
                const SpriteDrawCmd& cb = scene.sprites[b];
                if (ca.atlas->atlas_id != cb.atlas->atlas_id) {
                    return ca.atlas->atlas_id < cb.atlas->atlas_id;
                }
                return ca.z_layer < cb.z_layer;
            });

        bool has_last_atlas = false;
        uint64_t last_atlas_id = 0U;
        for (const std::size_t idx : sorted_flipbooks_) {
            const SpriteDrawCmd& cmd = scene.sprites[idx];
            if (!has_last_atlas || last_atlas_id != cmd.atlas->atlas_id) {
                stats_.atlas_binds += 1U;
                last_atlas_id = cmd.atlas->atlas_id;
                has_last_atlas = true;
            }
            rasterize_flipbook_sprite(cmd, cam);
            stats_.flipbook_sprites_drawn += 1U;
            stats_.flipbook_vertices += 6U;
            stats_.sprites_drawn += 1U;
            stats_.draw_calls += 1U;
        }

        // 4B. Symphony of the Night Afterimages (legacy sprite path: atlas == nullptr, is_ghost == true)
        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.atlas != nullptr || !cmd.is_ghost || !is_sprite_valid(cmd.sprite) || cmd.alpha <= 0.01f) {
                continue;
            }
            const Aabb2D sprite_aabb = Aabb2D::from_center_extents(
                cmd.world_pos,
                {cmd.world_size.x * 0.5f, cmd.world_size.y * 0.5f});
            if (!sprite_aabb.overlaps(cam.world_bounds)) {
                continue;
            }
            rasterize_ghost_afterimage(cmd, cam);
            stats_.draw_calls += 1;
            stats_.sprites_drawn += 1;
        }

        // 4C. HDR Luminous Slash Ribbon Trail
        if (scene.slash_points.size() >= 2U) {
            rasterize_slash_ribbon(scene.slash_points, cam);
            stats_.draw_calls += 1;
        }

        // 4D. HDR Motion-Streaked Combat Sparks (feeding Pass 5 Bloom)
        if (!scene.sparks.empty()) {
            rasterize_sparks(scene.sparks, cam);
            stats_.draw_calls += 1;
        }
    }

    void rasterize_flipbook_sprite(const SpriteDrawCmd& cmd, const CameraView& cam) noexcept {
        const umbra::art::FlipbookAtlas& atlas = *cmd.atlas;
        const Vec2 center = umbra::art::flipbook_world_center(
            cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
        const Vec2 half_sz{cmd.world_size.x * 0.5f, cmd.world_size.y * 0.5f};
        const Vec2 tl = cam.world_to_screen({center.x - half_sz.x, center.y + half_sz.y});
        const Vec2 br = cam.world_to_screen({center.x + half_sz.x, center.y - half_sz.y});

        const float span_x = br.x - tl.x;
        const float span_y = br.y - tl.y;
        if (span_x < 0.5f || span_y < 0.5f) {
            return;
        }

        const int32_t max_w_i = static_cast<int32_t>(width_) - 1;
        const int32_t max_h_i = static_cast<int32_t>(height_) - 1;
        const int32_t x0 = static_cast<int32_t>(std::clamp(std::floor(tl.x), 0.0f, static_cast<float>(max_w_i)));
        const int32_t y0 = static_cast<int32_t>(std::clamp(std::floor(tl.y), 0.0f, static_cast<float>(max_h_i)));
        const int32_t x1 = static_cast<int32_t>(std::clamp(std::ceil(br.x), -1.0f, static_cast<float>(max_w_i)));
        const int32_t y1 = static_cast<int32_t>(std::clamp(std::ceil(br.y), -1.0f, static_cast<float>(max_h_i)));
        if (x0 > x1 || y0 > y1) {
            return;
        }

        const float inv_span_x = 1.0f / span_x;
        const float inv_span_y = 1.0f / span_y;
        const float flash = saturate(cmd.material.hit_flash);
        const Vec3 rgb_tint{
            cmd.tint.x * cmd.material.albedo_tint.x,
            cmd.tint.y * cmd.material.albedo_tint.y,
            cmd.tint.z * cmd.material.albedo_tint.z
        };
        const float base_alpha = cmd.is_ghost
            ? saturate(cmd.tint.w * cmd.alpha)
            : saturate(cmd.tint.w * cmd.material.albedo_tint.w * cmd.alpha);

        for (int32_t py = y0; py <= y1; ++py) {
            const float local_v = (static_cast<float>(py) + 0.5f - tl.y) * inv_span_y;
            if (local_v < 0.0f || local_v > 1.0f) {
                continue;
            }
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (int32_t px = x0; px <= x1; ++px) {
                float local_u = (static_cast<float>(px) + 0.5f - tl.x) * inv_span_x;
                if (local_u < 0.0f || local_u > 1.0f) {
                    continue;
                }
                if (cmd.flip_x) {
                    local_u = 1.0f - local_u;
                }

                const std::size_t idx = row_off + static_cast<std::size_t>(px);
                if (cmd.is_ghost) {
                    if (gb_mask_[idx] == kMaskSprite && cmd.z_layer < gb_depth_[idx] - 0.05f) {
                        continue;
                    }
                } else {
                    if (cmd.z_layer < gb_depth_[idx]) {
                        continue;
                    }
                }

                const Vec4 tex = sample_flipbook_atlas_bilinear(atlas, cmd.uv_rect, local_u, local_v);
                const float eff_a = saturate(tex.w * base_alpha);
                if (eff_a < 0.02f) {
                    continue;
                }

                Vec3 color{tex.x, tex.y, tex.z};
                if (cmd.is_ghost) {
                    const float luma = luminance(color);
                    color = cmd.ghost_tint * (0.55f + 1.15f * luma);
                } else {
                    color = color * rgb_tint;
                    if (cmd.material.rim_intensity > 0.01f) {
                        const float edge_lift = saturate(1.0f - tex.w);
                        color += rgb_tint * (edge_lift * cmd.material.rim_intensity * 0.35f);
                    }
                    if (flash > 0.001f) {
                        color = lerp(color, Vec3{1.0f, 0.94f, 0.85f}, flash * 0.85f);
                        color += Vec3{1.8f, 1.5f, 1.15f} * flash;
                    }
                }

                hdr_color_[idx] = lerp(hdr_color_[idx], color, eff_a);
                if (!cmd.is_ghost && eff_a >= 0.5f) {
                    gb_depth_[idx] = cmd.z_layer;
                    gb_mask_[idx] = kMaskSprite;
                }
            }
        }
    }

    void rasterize_ghost_afterimage(const SpriteDrawCmd& cmd, const CameraView& cam) noexcept {
        const umbra::art::MultiLayerSprite25D& sprite = *cmd.sprite;
        const Vec2 half_sz{cmd.world_size.x * 0.5f, cmd.world_size.y * 0.5f};
        const Vec2 tl = cam.world_to_screen({cmd.world_pos.x - half_sz.x, cmd.world_pos.y + half_sz.y});
        const Vec2 br = cam.world_to_screen({cmd.world_pos.x + half_sz.x, cmd.world_pos.y - half_sz.y});

        const float span_x = br.x - tl.x;
        const float span_y = br.y - tl.y;
        if (span_x < 0.5f || span_y < 0.5f) {
            return;
        }

        const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(tl.x)));
        const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(tl.y)));
        const int32_t x1 = std::min(static_cast<int32_t>(width_) - 1, static_cast<int32_t>(std::ceil(br.x)));
        const int32_t y1 = std::min(static_cast<int32_t>(height_) - 1, static_cast<int32_t>(std::ceil(br.y)));

        const float inv_span_x = 1.0f / span_x;
        const float inv_span_y = 1.0f / span_y;

        for (int32_t py = y0; py <= y1; ++py) {
            const float raw_v = (static_cast<float>(py) + 0.5f - tl.y) * inv_span_y;
            if (raw_v < 0.0f || raw_v > 1.0f) {
                continue;
            }
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (int32_t px = x0; px <= x1; ++px) {
                float raw_u = (static_cast<float>(px) + 0.5f - tl.x) * inv_span_x;
                if (raw_u < 0.0f || raw_u > 1.0f) {
                    continue;
                }
                if (cmd.flip_x) {
                    raw_u = 1.0f - raw_u;
                }

                const std::size_t idx = row_off + static_cast<std::size_t>(px);
                // Render behind solid foreground sprites if depth is behind them
                if (gb_mask_[idx] == kMaskSprite && cmd.z_layer < gb_depth_[idx] - 0.05f) {
                    continue;
                }

                const SampledSpriteTexel tex = sample_sprite_bilinear(sprite, raw_u, raw_v);
                const float a = tex.albedo.w * cmd.alpha;
                if (a <= 0.02f) {
                    continue;
                }

                // Spectral edge-accentuated SoTN afterimage glow
                const float edge = std::pow(1.0f - saturate(std::abs(tex.normal.z)), 1.6f);
                const Vec3 ghost_col = cmd.ghost_tint * (0.65f + 1.85f * edge);
                hdr_color_[idx] = lerp(hdr_color_[idx], ghost_col, a * 0.42f) +
                                  ghost_col * (a * (0.35f + 0.65f * edge));
            }
        }
    }

    void rasterize_slash_ribbon(
        const std::vector<umbra::art::SlashRibbonPoint>& pts,
        const CameraView& cam) noexcept {
        auto rasterize_tri = [&](Vec2 s0, Vec2 uv0, Vec2 s1, Vec2 uv1, Vec2 s2, Vec2 uv2) noexcept {
            const float area = (s1.x - s0.x) * (s2.y - s0.y) - (s2.x - s0.x) * (s1.y - s0.y);
            if (std::abs(area) < 1e-4f) {
                return;
            }
            const float inv_area = 1.0f / area;

            const int32_t min_x = std::max(
                0,
                static_cast<int32_t>(std::floor(std::min({s0.x, s1.x, s2.x}))));
            const int32_t max_x = std::min(
                static_cast<int32_t>(width_) - 1,
                static_cast<int32_t>(std::ceil(std::max({s0.x, s1.x, s2.x}))));
            const int32_t min_y = std::max(
                0,
                static_cast<int32_t>(std::floor(std::min({s0.y, s1.y, s2.y}))));
            const int32_t max_y = std::min(
                static_cast<int32_t>(height_) - 1,
                static_cast<int32_t>(std::ceil(std::max({s0.y, s1.y, s2.y}))));

            for (int32_t py = min_y; py <= max_y; ++py) {
                const float fy = static_cast<float>(py) + 0.5f;
                const std::size_t row_off = static_cast<std::size_t>(py) * width_;
                for (int32_t px = min_x; px <= max_x; ++px) {
                    const float fx = static_cast<float>(px) + 0.5f;

                    const float w0 = ((s1.x - fx) * (s2.y - fy) - (s2.x - fx) * (s1.y - fy)) * inv_area;
                    const float w1 = ((s2.x - fx) * (s0.y - fy) - (s0.x - fx) * (s2.y - fy)) * inv_area;
                    const float w2 = 1.0f - w0 - w1;

                    if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) {
                        continue;
                    }

                    // uv.x = blade span (0=base hilt .. 1=outer tip)
                    // uv.y = life remaining (1=fresh cutting edge .. 0=faded tail)
                    const float u_blade = saturate(uv0.x * w0 + uv1.x * w1 + uv2.x * w2);
                    const float v_life = saturate(uv0.y * w0 + uv1.y * w1 + uv2.y * w2);

                    // Razor-bright outer crescent + soft trailing energy fade
                    const float outer_arc = smoothstep(0.08f, 0.88f, u_blade) *
                                            smoothstep(1.0f, 0.92f, u_blade);
                    const float core_razor = smoothstep(0.70f, 0.92f, u_blade) *
                                             smoothstep(1.0f, 0.94f, u_blade);
                    const float life_curve = v_life * v_life;

                    // Dark-fantasy crimson-violet plasma transitioning to incandescent white-gold core
                    const Vec3 trail_col = lerp(
                        Vec3{0.55f, 0.14f, 0.95f},
                        Vec3{1.55f, 0.28f, 0.22f},
                        smoothstep(0.15f, 0.78f, u_blade));
                    const Vec3 hot_core{4.2f, 3.6f, 3.2f};

                    const Vec3 hdr_slash =
                        trail_col * (outer_arc * life_curve * 2.1f) +
                        hot_core * (core_razor * life_curve * 1.15f);

                    hdr_color_[row_off + static_cast<std::size_t>(px)] += hdr_slash;
                }
            }
        };

        for (std::size_t i = 0; i + 1U < pts.size(); ++i) {
            const auto& p0 = pts[i];
            const auto& p1 = pts[i + 1U];

            const float life0 = p0.lifetime > 1e-4f ? saturate(1.0f - p0.age / p0.lifetime) : 0.0f;
            const float life1 = p1.lifetime > 1e-4f ? saturate(1.0f - p1.age / p1.lifetime) : 0.0f;
            if (life0 <= 0.01f && life1 <= 0.01f) {
                continue;
            }

            const Vec2 s0_b = cam.world_to_screen(p0.base);
            const Vec2 s0_t = cam.world_to_screen(p0.tip);
            const Vec2 s1_b = cam.world_to_screen(p1.base);
            const Vec2 s1_t = cam.world_to_screen(p1.tip);

            rasterize_tri(s0_b, {0.0f, life0}, s0_t, {1.0f, life0}, s1_t, {1.0f, life1});
            rasterize_tri(s0_b, {0.0f, life0}, s1_t, {1.0f, life1}, s1_b, {0.0f, life1});
        }
    }

    void rasterize_sparks(
        const std::vector<SparkDrawCmd>& sparks,
        const CameraView& cam) noexcept {
        const float px_per_world = cam.fh / cam.world_h;

        for (const SparkDrawCmd& spark : sparks) {
            const float alpha = saturate(spark.alpha);
            if (alpha <= 0.005f || spark.radius <= 1e-5f) {
                continue;
            }

            const Vec2 s0 = cam.world_to_screen(spark.prev_world_pos);
            const Vec2 s1 = cam.world_to_screen(spark.world_pos);
            const float px_radius = std::max(spark.radius * px_per_world, 1.0f);
            const float halo_radius = px_radius * 2.4f;

            const int32_t min_x = std::max(
                0,
                static_cast<int32_t>(std::floor(std::min(s0.x, s1.x) - halo_radius)));
            const int32_t max_x = std::min(
                static_cast<int32_t>(width_) - 1,
                static_cast<int32_t>(std::ceil(std::max(s0.x, s1.x) + halo_radius)));
            const int32_t min_y = std::max(
                0,
                static_cast<int32_t>(std::floor(std::min(s0.y, s1.y) - halo_radius)));
            const int32_t max_y = std::min(
                static_cast<int32_t>(height_) - 1,
                static_cast<int32_t>(std::ceil(std::max(s0.y, s1.y) + halo_radius)));

            if (min_x > max_x || min_y > max_y) {
                continue;
            }

            const Vec2 ab = s1 - s0;
            const float ab_len2 = dot(ab, ab);
            const float inv_ab_len2 = ab_len2 > 1e-5f ? (1.0f / ab_len2) : 0.0f;

            const float peak = std::max({spark.hdr_color.x, spark.hdr_color.y, spark.hdr_color.z, 1.0f});
            const Vec3 hot_core = Vec3{1.0f, 0.96f, 0.88f} * (peak * 1.35f);

            for (int32_t py = min_y; py <= max_y; ++py) {
                const float fy = static_cast<float>(py) + 0.5f;
                const std::size_t row_off = static_cast<std::size_t>(py) * width_;

                for (int32_t px = min_x; px <= max_x; ++px) {
                    const float fx = static_cast<float>(px) + 0.5f;
                    const Vec2 ap{fx - s0.x, fy - s0.y};

                    // t=0 at trailing tail (prev_world_pos), t=1 at leading head (world_pos)
                    const float t = ab_len2 > 1e-5f ? saturate(dot(ap, ab) * inv_ab_len2) : 1.0f;
                    const Vec2 closest = s0 + ab * t;
                    const float dx = fx - closest.x;
                    const float dy = fy - closest.y;
                    const float d2 = dx * dx + dy * dy;

                    const float local_r = px_radius * lerp(0.42f, 1.0f, t);
                    const float local_halo = local_r * 2.4f;
                    if (d2 >= local_halo * local_halo) {
                        continue;
                    }

                    const float d = std::sqrt(d2);
                    const float tail_fade = lerp(0.28f, 1.0f, t);
                    const float halo_w = smoothstep(local_halo, 0.0f, d);
                    const float core_w = smoothstep(local_r * 0.95f, 0.0f, d);

                    const Vec3 hdr_spark =
                        (spark.hdr_color * (halo_w * halo_w * 0.85f) +
                         hot_core * (core_w * core_w * 0.95f)) *
                        (tail_fade * alpha);

                    hdr_color_[row_off + static_cast<std::size_t>(px)] += hdr_spark;
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // PASS 5: Separable Bloom (Bright-Pass > 0.85 + H/V Gaussian + Additive)
    // -------------------------------------------------------------------------
    void pass_5_separable_bloom() noexcept {
        constexpr float kThreshold = 0.85f;
        constexpr float kKnee = 0.35f;

        // 5A. 2x2 Downsample + Soft-Knee Bright-Pass Extraction
        for (uint32_t by = 0; by < bloom_h_; ++by) {
            const uint32_t sy0 = std::min(by * 2U, height_ - 1U);
            const uint32_t sy1 = std::min(sy0 + 1U, height_ - 1U);
            const std::size_t b_row = static_cast<std::size_t>(by) * bloom_w_;

            for (uint32_t bx = 0; bx < bloom_w_; ++bx) {
                const uint32_t sx0 = std::min(bx * 2U, width_ - 1U);
                const uint32_t sx1 = std::min(sx0 + 1U, width_ - 1U);

                const Vec3 avg =
                    (hdr_color_[static_cast<std::size_t>(sy0) * width_ + sx0] +
                     hdr_color_[static_cast<std::size_t>(sy0) * width_ + sx1] +
                     hdr_color_[static_cast<std::size_t>(sy1) * width_ + sx0] +
                     hdr_color_[static_cast<std::size_t>(sy1) * width_ + sx1]) *
                    0.25f;

                const float br = std::max({avg.x, avg.y, avg.z});
                float contrib = 0.0f;
                if (br > kThreshold - kKnee) {
                    const float soft = clamp(br - kThreshold + kKnee, 0.0f, 2.0f * kKnee);
                    const float soft_term = (soft * soft) / (4.0f * kKnee + 1e-5f);
                    contrib = std::max(soft_term, br - kThreshold) / std::max(br, 1e-5f);
                }

                bloom_a_[b_row + bx] = avg * contrib;
            }
        }

        // 5B. Two iterations of 9-tap separable Gaussian blur (wide smooth glow)
        static constexpr std::array<float, 5> kWeights = {
            0.22702703f, 0.19459459f, 0.12162162f, 0.05405405f, 0.01621622f
        };

        const int32_t bw_i = static_cast<int32_t>(bloom_w_);
        const int32_t bh_i = static_cast<int32_t>(bloom_h_);

        for (int iter = 0; iter < 2; ++iter) {
            // Horizontal: bloom_a_ -> bloom_b_
            for (int32_t y = 0; y < bh_i; ++y) {
                const std::size_t row = static_cast<std::size_t>(y) * bloom_w_;
                for (int32_t x = 0; x < bw_i; ++x) {
                    Vec3 acc = bloom_a_[row + static_cast<std::size_t>(x)] * kWeights[0];
                    for (int32_t k = 1; k <= 4; ++k) {
                        const int32_t xl = std::max(0, x - k);
                        const int32_t xr = std::min(bw_i - 1, x + k);
                        acc += (bloom_a_[row + static_cast<std::size_t>(xl)] +
                                bloom_a_[row + static_cast<std::size_t>(xr)]) *
                               kWeights[static_cast<std::size_t>(k)];
                    }
                    bloom_b_[row + static_cast<std::size_t>(x)] = acc;
                }
            }

            // Vertical: bloom_b_ -> bloom_a_
            for (int32_t y = 0; y < bh_i; ++y) {
                const std::size_t row = static_cast<std::size_t>(y) * bloom_w_;
                for (int32_t x = 0; x < bw_i; ++x) {
                    const std::size_t ux = static_cast<std::size_t>(x);
                    Vec3 acc = bloom_b_[row + ux] * kWeights[0];
                    for (int32_t k = 1; k <= 4; ++k) {
                        const int32_t yu = std::max(0, y - k);
                        const int32_t yd = std::min(bh_i - 1, y + k);
                        acc += (bloom_b_[static_cast<std::size_t>(yu) * bloom_w_ + ux] +
                                bloom_b_[static_cast<std::size_t>(yd) * bloom_w_ + ux]) *
                               kWeights[static_cast<std::size_t>(k)];
                    }
                    bloom_a_[row + ux] = acc;
                }
            }
        }

        // 5C. Bilinear Upsample + Additive Composition into HDR Color
        const float scale_x = static_cast<float>(bloom_w_) / static_cast<float>(width_);
        const float scale_y = static_cast<float>(bloom_h_) / static_cast<float>(height_);
        constexpr float kBloomStrength = 0.68f;

        for (uint32_t py = 0; py < height_; ++py) {
            const float by_f = std::max((static_cast<float>(py) + 0.5f) * scale_y - 0.5f, 0.0f);
            const uint32_t by0 = std::min(static_cast<uint32_t>(std::floor(by_f)), bloom_h_ - 1U);
            const uint32_t by1 = std::min(by0 + 1U, bloom_h_ - 1U);
            const float ty = by_f - static_cast<float>(by0);
            const std::size_t row_out = static_cast<std::size_t>(py) * width_;
            const std::size_t b_row0 = static_cast<std::size_t>(by0) * bloom_w_;
            const std::size_t b_row1 = static_cast<std::size_t>(by1) * bloom_w_;

            for (uint32_t px = 0; px < width_; ++px) {
                const float bx_f = std::max((static_cast<float>(px) + 0.5f) * scale_x - 0.5f, 0.0f);
                const uint32_t bx0 = std::min(static_cast<uint32_t>(std::floor(bx_f)), bloom_w_ - 1U);
                const uint32_t bx1 = std::min(bx0 + 1U, bloom_w_ - 1U);
                const float tx = bx_f - static_cast<float>(bx0);

                const Vec3 c0 = lerp(bloom_a_[b_row0 + bx0], bloom_a_[b_row0 + bx1], tx);
                const Vec3 c1 = lerp(bloom_a_[b_row1 + bx0], bloom_a_[b_row1 + bx1], tx);
                const Vec3 bloom = lerp(c0, c1, ty);

                hdr_color_[row_out + px] += bloom * kBloomStrength;
            }
        }

        stats_.draw_calls += 1;
    }

    // -------------------------------------------------------------------------
    // PASS 6: ACES Filmic Tonemapping + Gothic Vignette + sRGB Conversion
    // -------------------------------------------------------------------------
    void pass_6_aces_tonemap_and_srgb() noexcept {
        constexpr float kExposure = 1.08f;
        const float inv_w = 1.0f / static_cast<float>(width_);
        const float inv_h = 1.0f / static_cast<float>(height_);

        for (uint32_t py = 0; py < height_; ++py) {
            const float ny = (static_cast<float>(py) + 0.5f) * inv_h * 2.0f - 1.0f;
            const std::size_t row_off = static_cast<std::size_t>(py) * width_;

            for (uint32_t px = 0; px < width_; ++px) {
                const float nx = (static_cast<float>(px) + 0.5f) * inv_w * 2.0f - 1.0f;
                const std::size_t idx = row_off + px;

                Vec3 hdr = max_vec3(hdr_color_[idx], Vec3{0.0f, 0.0f, 0.0f}) * kExposure;

                // Subtle dark-fantasy grading (cool shadow depth, preserved warm highlights)
                const float luma = luminance(hdr);
                const float shadow_weight = 1.0f - smoothstep(0.05f, 0.55f, luma);
                hdr = hdr * lerp(Vec3{1.0f, 1.0f, 1.0f}, Vec3{0.94f, 0.98f, 1.08f}, shadow_weight);

                // ACES Filmic Tonemapping
                Vec3 mapped = aces_tonemap(hdr);

                // Gothic radial vignette
                const float r2 = nx * nx * 0.82f + ny * ny;
                const float vignette = 1.0f - 0.36f * smoothstep(0.42f, 1.38f, r2);
                mapped *= vignette;

                const std::size_t out_off = idx * 3U;
                srgb_rgb8_[out_off + 0U] = linear_to_srgb_lut(mapped.x);
                srgb_rgb8_[out_off + 1U] = linear_to_srgb_lut(mapped.y);
                srgb_rgb8_[out_off + 2U] = linear_to_srgb_lut(mapped.z);
            }
        }

        stats_.draw_calls += 1;
    }

    uint32_t width_ = 1;
    uint32_t height_ = 1;
    uint32_t bloom_w_ = 1;
    uint32_t bloom_h_ = 1;

    std::vector<Vec3> hdr_color_;
    std::vector<Vec3> gb_albedo_;
    std::vector<Vec3> gb_normal_;
    std::vector<Vec4> gb_drmo_;
    std::vector<Vec3> gb_emissive_;
    std::vector<Vec4> gb_rim_;
    std::vector<float> gb_depth_;
    std::vector<uint8_t> gb_mask_;

    std::vector<Vec3> bloom_a_;
    std::vector<Vec3> bloom_b_;
    std::vector<uint8_t> srgb_rgb8_;
    std::vector<ParallaxColumnCache> parallax_cols_;

    std::vector<std::size_t> sorted_sprites_;
    std::vector<std::size_t> sorted_flipbooks_;
    std::vector<CulledPointLight> culled_lights_;
    std::vector<TransformedSkinnedVertex> skinned_verts_;
    RenderStats stats_{};
};

} // namespace

std::unique_ptr<IRenderBackend> create_software_ref_backend(uint32_t width, uint32_t height) {
    return std::make_unique<SoftwareRefBackend>(width, height);
}

std::unique_ptr<IRenderBackend> create_backend(
    BackendKind kind,
    uint32_t width,
    uint32_t height) {
    switch (kind) {
        case BackendKind::Vulkan:
            if (is_vulkan_backend_available()) {
                if (auto vk = create_vulkan_backend(width, height); vk != nullptr) {
                    return vk;
                }
            }
            return create_software_ref_backend(width, height);

        case BackendKind::SdlGpu:
            if (is_sdl_gpu_backend_available()) {
                if (auto sdl = create_sdl_gpu_backend(width, height); sdl != nullptr) {
                    return sdl;
                }
            }
            return create_software_ref_backend(width, height);

        case BackendKind::Auto:
            if (is_vulkan_backend_available()) {
                if (auto vk = create_vulkan_backend(width, height); vk != nullptr) {
                    return vk;
                }
            }
            if (is_sdl_gpu_backend_available()) {
                if (auto sdl = create_sdl_gpu_backend(width, height); sdl != nullptr) {
                    return sdl;
                }
            }
            return create_software_ref_backend(width, height);

        case BackendKind::Headless:
            return create_software_ref_backend(width, height);
    }
    return create_software_ref_backend(width, height);
}

} // namespace umbra::rhi
