#include "umbra/art/Baker3Dto25D.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace umbra::art {

namespace {

using math::Mat4;
using math::Vec2;
using math::Vec3;
using math::Vec4;
using math::aces_tonemap;
using math::clamp;
using math::kDegToRad;
using math::linear_to_srgb_u8;
using math::normalize;
using math::saturate;

constexpr uint64_t kMaxBakeDimension = 16384ULL;
constexpr uint64_t kMaxBakePixels = 67108864ULL; // 64M pixels cap for atlas or supersampled buffer

struct OrthoCamera25D {
    Mat4 view = Mat4::identity();
    float half_w = 1.0f;
    float half_h = 1.30f;
    float z_range = 1.625f;
    bool flip_x = false;

    [[nodiscard]] Vec3 world_to_cam_point(Vec3 p) const noexcept {
        Vec3 c = view.transform_point(p);
        if (flip_x) {
            c.x = -c.x;
        }
        return c;
    }

    [[nodiscard]] Vec3 world_to_cam_normal(Vec3 n) const noexcept {
        Vec3 c = view.transform_dir(n);
        if (flip_x) {
            c.x = -c.x;
        }
        return normalize(c);
    }

    [[nodiscard]] Vec2 cam_to_uv(Vec3 c) const noexcept {
        const float u = (c.x / std::max(half_w, 1e-4f)) * 0.5f + 0.5f;
        const float v = 0.5f - (c.y / std::max(half_h, 1e-4f)) * 0.5f;
        return {u, v};
    }

    [[nodiscard]] Vec2 world_to_uv(Vec3 p) const noexcept {
        return cam_to_uv(world_to_cam_point(p));
    }
};

[[nodiscard]] OrthoCamera25D make_ortho_camera(const BakeConfig& cfg) noexcept {
    OrthoCamera25D cam{};
    const uint32_t w = std::max(cfg.frame_width, 1u);
    const uint32_t h = std::max(cfg.frame_height, 1u);
    const float aspect = static_cast<float>(w) / static_cast<float>(h);

    cam.half_h = std::max(cfg.ortho_half_height, 1e-4f);
    cam.half_w = cam.half_h * aspect;
    cam.z_range = cam.half_h * 1.25f;
    cam.flip_x = cfg.flip_x;

    const Mat4 to_center = Mat4::translation({0.0f, -cfg.center_y, 0.0f});
    const Mat4 rot_y = Mat4::rotation_y(cfg.yaw_degrees * kDegToRad);
    const Mat4 rot_x = Mat4::rotation_x(cfg.pitch_degrees * kDegToRad);
    cam.view = Mat4::multiply(rot_x, Mat4::multiply(rot_y, to_center));
    return cam;
}

[[nodiscard]] constexpr float edge_fn(Vec2 a, Vec2 b, Vec2 c) noexcept {
    return (c.x - a.x) * (b.y - a.y) - (c.y - a.y) * (b.x - a.x);
}

[[nodiscard]] inline uint8_t float_to_u8(float v) noexcept {
    return static_cast<uint8_t>(std::lround(saturate(v) * 255.0f));
}

struct SsPixel {
    Vec4 albedo{0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec4 drmo{0.5f, 0.5f, 0.0f, 1.0f}; // R=depth, G=roughness, B=metallic, A=ao
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float cam_z = -std::numeric_limits<float>::infinity();
    bool covered = false;
};

[[nodiscard]] bool write_ppm_p6(
    const std::string& path,
    uint32_t width,
    uint32_t height,
    const std::vector<uint8_t>& rgb_bytes) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    const std::string header =
        "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    ofs.write(header.data(), static_cast<std::streamsize>(header.size()));
    ofs.write(
        reinterpret_cast<const char*>(rgb_bytes.data()),
        static_cast<std::streamsize>(rgb_bytes.size()));
    return ofs.good();
}

} // namespace

MultiLayerSprite25D Baker3Dto25D::bake_single_frame(
    const assets::GltfModel& model,
    const EvaluatedPose& pose,
    const BakeConfig& cfg) {
    MultiLayerSprite25D out{};
    if (cfg.frame_width == 0 || cfg.frame_height == 0) {
        return out;
    }

    const uint32_t out_w = cfg.frame_width;
    const uint32_t out_h = cfg.frame_height;
    const uint32_t ss = std::clamp(cfg.supersample, 1u, 4u);
    const uint64_t ss_w_u64 = static_cast<uint64_t>(out_w) * static_cast<uint64_t>(ss);
    const uint64_t ss_h_u64 = static_cast<uint64_t>(out_h) * static_cast<uint64_t>(ss);
    if (static_cast<uint64_t>(out_w) > kMaxBakeDimension ||
        static_cast<uint64_t>(out_h) > kMaxBakeDimension ||
        ss_w_u64 == 0ULL || ss_h_u64 == 0ULL ||
        ss_w_u64 > kMaxBakeDimension || ss_h_u64 > kMaxBakeDimension ||
        ss_w_u64 * ss_h_u64 > kMaxBakePixels) {
        return out;
    }
    const uint32_t ss_w = static_cast<uint32_t>(ss_w_u64);
    const uint32_t ss_h = static_cast<uint32_t>(ss_h_u64);
    const float ss_wf = static_cast<float>(ss_w);
    const float ss_hf = static_cast<float>(ss_h);

    const OrthoCamera25D cam = make_ortho_camera(cfg);
    std::vector<SsPixel> ss_buf(static_cast<std::size_t>(ss_w_u64 * ss_h_u64));

    std::vector<Vec3> skinned_pos;
    std::vector<Vec3> skinned_nrm;

    const std::span<const Mat4> palette(pose.bone_palette.data(), pose.bone_palette.size());

    for (const assets::MeshPrimitive& prim : model.primitives) {
        if (prim.vertices.empty() || prim.indices.size() < 3) {
            continue;
        }

        skinned_pos.resize(prim.vertices.size());
        skinned_nrm.resize(prim.vertices.size());
        skin_vertices_lbs(prim, palette, skinned_pos, skinned_nrm);

        assets::PbrMaterial mat{};
        if (prim.material_index >= 0 &&
            static_cast<std::size_t>(prim.material_index) < model.materials.size()) {
            mat = model.materials[static_cast<std::size_t>(prim.material_index)];
        }

        const float mat_roughness = clamp(mat.roughness, 0.04f, 1.0f);
        const float mat_metallic = saturate(mat.metallic);
        const std::size_t tri_count = prim.indices.size() / 3u;

        for (std::size_t t = 0; t < tri_count; ++t) {
            const uint32_t i0 = prim.indices[t * 3u + 0u];
            const uint32_t i1 = prim.indices[t * 3u + 1u];
            const uint32_t i2 = prim.indices[t * 3u + 2u];
            if (i0 >= prim.vertices.size() || i1 >= prim.vertices.size() || i2 >= prim.vertices.size()) {
                continue;
            }

            const Vec3 c0 = cam.world_to_cam_point(skinned_pos[i0]);
            const Vec3 c1 = cam.world_to_cam_point(skinned_pos[i1]);
            const Vec3 c2 = cam.world_to_cam_point(skinned_pos[i2]);

            const Vec2 uv0 = cam.cam_to_uv(c0);
            const Vec2 uv1 = cam.cam_to_uv(c1);
            const Vec2 uv2 = cam.cam_to_uv(c2);

            const Vec2 s0{uv0.x * ss_wf, uv0.y * ss_hf};
            const Vec2 s1{uv1.x * ss_wf, uv1.y * ss_hf};
            const Vec2 s2{uv2.x * ss_wf, uv2.y * ss_hf};

            if (!std::isfinite(s0.x) || !std::isfinite(s0.y) ||
                !std::isfinite(s1.x) || !std::isfinite(s1.y) ||
                !std::isfinite(s2.x) || !std::isfinite(s2.y) ||
                !std::isfinite(c0.z) || !std::isfinite(c1.z) || !std::isfinite(c2.z)) {
                continue;
            }

            const float area = edge_fn(s0, s1, s2);
            if (!std::isfinite(area) || std::fabs(area) < 1e-5f) {
                continue;
            }
            const float inv_area = 1.0f / area;

            const float min_xf = std::floor(std::min({s0.x, s1.x, s2.x}));
            const float max_xf = std::ceil(std::max({s0.x, s1.x, s2.x}));
            const float min_yf = std::floor(std::min({s0.y, s1.y, s2.y}));
            const float max_yf = std::ceil(std::max({s0.y, s1.y, s2.y}));

            if (max_xf < 0.0f || max_yf < 0.0f || min_xf >= ss_wf || min_yf >= ss_hf) {
                continue;
            }

            const uint32_t min_x = static_cast<uint32_t>(std::max(0.0f, min_xf));
            const uint32_t max_x = static_cast<uint32_t>(std::min(ss_wf - 1.0f, max_xf));
            const uint32_t min_y = static_cast<uint32_t>(std::max(0.0f, min_yf));
            const uint32_t max_y = static_cast<uint32_t>(std::min(ss_hf - 1.0f, max_yf));

            const Vec3 n0 = cam.world_to_cam_normal(skinned_nrm[i0]);
            const Vec3 n1 = cam.world_to_cam_normal(skinned_nrm[i1]);
            const Vec3 n2 = cam.world_to_cam_normal(skinned_nrm[i2]);

            const Vec4 col0 = prim.vertices[i0].color;
            const Vec4 col1 = prim.vertices[i1].color;
            const Vec4 col2 = prim.vertices[i2].color;

            for (uint32_t py = min_y; py <= max_y; ++py) {
                const float sample_y = static_cast<float>(py) + 0.5f;
                for (uint32_t px = min_x; px <= max_x; ++px) {
                    const Vec2 p{static_cast<float>(px) + 0.5f, sample_y};
                    const float e0 = edge_fn(s1, s2, p);
                    const float e1 = edge_fn(s2, s0, p);
                    const float e2 = edge_fn(s0, s1, p);

                    const float b0 = e0 * inv_area;
                    const float b1 = e1 * inv_area;
                    const float b2 = e2 * inv_area;

                    if (b0 < -1e-4f || b1 < -1e-4f || b2 < -1e-4f) {
                        continue;
                    }

                    const float z = b0 * c0.z + b1 * c1.z + b2 * c2.z;
                    const std::size_t idx =
                        static_cast<std::size_t>(py) * static_cast<std::size_t>(ss_w) +
                        static_cast<std::size_t>(px);

                    SsPixel& dst = ss_buf[idx];
                    if (z <= dst.cam_z) {
                        continue;
                    }

                    const Vec4 vcol = col0 * b0 + col1 * b1 + col2 * b2;
                    const float alpha = saturate(mat.base_color.w * vcol.w);
                    if (alpha < 0.05f) {
                        continue;
                    }

                    Vec3 n = normalize(n0 * b0 + n1 * b1 + n2 * b2);
                    // Double-sided thin geometry safety: keep shading normal camera-facing
                    if (n.z < -0.05f) {
                        n = n * -1.0f;
                    }

                    const float depth_norm = saturate(0.5f + z / (2.0f * cam.z_range));
                    const float ao_base =
                        clamp(0.54f + 0.30f * saturate(n.z) + 0.16f * depth_norm, 0.35f, 1.0f);

                    dst.cam_z = z;
                    dst.covered = true;
                    dst.albedo = {
                        mat.base_color.x * vcol.x,
                        mat.base_color.y * vcol.y,
                        mat.base_color.z * vcol.z,
                        alpha
                    };
                    dst.normal = n;
                    dst.drmo = {depth_norm, mat_roughness, mat_metallic, ao_base};
                    dst.emissive = mat.emissive;
                }
            }
        }
    }

    // Subtle screen-space depth cavity AO pass to accentuate 3D armor/joint crevices
    const int32_t tap_step = static_cast<int32_t>(ss);
    const float cavity_scale = 1.0f / std::max(cam.z_range * 0.22f, 1e-4f);
    for (uint32_t py = 0; py < ss_h; ++py) {
        for (uint32_t px = 0; px < ss_w; ++px) {
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(ss_w) + static_cast<std::size_t>(px);
            if (!ss_buf[idx].covered) {
                continue;
            }
            const float center_z = ss_buf[idx].cam_z;
            float occ = 0.0f;
            const int32_t offsets[4][2] = {{-tap_step, 0}, {tap_step, 0}, {0, -tap_step}, {0, tap_step}};
            for (const auto& off : offsets) {
                const int32_t nx = static_cast<int32_t>(px) + off[0];
                const int32_t ny = static_cast<int32_t>(py) + off[1];
                if (nx < 0 || ny < 0 || nx >= static_cast<int32_t>(ss_w) || ny >= static_cast<int32_t>(ss_h)) {
                    continue;
                }
                const SsPixel& nb = ss_buf[static_cast<std::size_t>(ny) * static_cast<std::size_t>(ss_w) +
                                           static_cast<std::size_t>(nx)];
                if (nb.covered) {
                    const float dz = nb.cam_z - center_z;
                    if (dz > 0.015f && dz < cam.z_range * 0.65f) {
                        occ += saturate(dz * cavity_scale);
                    }
                }
            }
            const float cavity = 1.0f - 0.11f * occ;
            ss_buf[idx].drmo.w = clamp(ss_buf[idx].drmo.w * cavity, 0.25f, 1.0f);
        }
    }

    // Resolve supersampling (ss x ss -> 1) with alpha-coverage weighted averaging & normal renormalization
    out.resize(out_w, out_h);
    const float inv_samples = 1.0f / static_cast<float>(ss * ss);

    for (uint32_t oy = 0; oy < out_h; ++oy) {
        for (uint32_t ox = 0; ox < out_w; ++ox) {
            float sum_a = 0.0f;
            Vec3 sum_albedo{};
            Vec3 sum_normal{};
            Vec4 sum_drmo{0.0f, 0.0f, 0.0f, 0.0f};
            Vec3 sum_emissive{};

            for (uint32_t sy = 0; sy < ss; ++sy) {
                const std::size_t row_base =
                    static_cast<std::size_t>(oy * ss + sy) * static_cast<std::size_t>(ss_w) +
                    static_cast<std::size_t>(ox * ss);
                for (uint32_t sx = 0; sx < ss; ++sx) {
                    const SsPixel& p = ss_buf[row_base + sx];
                    if (!p.covered || p.albedo.w <= 1e-5f) {
                        continue;
                    }
                    const float a = p.albedo.w;
                    sum_a += a;
                    sum_albedo += Vec3{p.albedo.x, p.albedo.y, p.albedo.z} * a;
                    sum_normal += p.normal * a;
                    sum_drmo = sum_drmo + p.drmo * a;
                    sum_emissive += p.emissive * a;
                }
            }

            const std::size_t out_idx =
                static_cast<std::size_t>(oy) * static_cast<std::size_t>(out_w) + static_cast<std::size_t>(ox);
            if (sum_a > 1e-5f) {
                const float inv_a = 1.0f / sum_a;
                const float resolved_alpha = saturate(sum_a * inv_samples);
                out.albedo_rgba[out_idx] = {
                    sum_albedo.x * inv_a,
                    sum_albedo.y * inv_a,
                    sum_albedo.z * inv_a,
                    resolved_alpha
                };
                out.normal_xyz[out_idx] = normalize(sum_normal);
                out.drmo[out_idx] = sum_drmo * inv_a;
                out.emissive_rgb[out_idx] = sum_emissive * inv_a;
            } else {
                out.albedo_rgba[out_idx] = {0.0f, 0.0f, 0.0f, 0.0f};
                out.normal_xyz[out_idx] = {0.0f, 0.0f, 1.0f};
                out.drmo[out_idx] = {0.5f, 0.5f, 0.0f, 1.0f};
                out.emissive_rgb[out_idx] = {0.0f, 0.0f, 0.0f};
            }
        }
    }

    return out;
}

BakedSpriteSheet25D Baker3Dto25D::bake_animation_strip(
    const assets::GltfModel& model,
    uint32_t clip_index,
    uint32_t num_frames,
    const BakeConfig& cfg) {
    BakedSpriteSheet25D sheet{};
    if (num_frames == 0 || cfg.frame_width == 0 || cfg.frame_height == 0) {
        return sheet;
    }

    const uint32_t fw = cfg.frame_width;
    const uint32_t fh = cfg.frame_height;
    const uint64_t atlas_w_u64 = static_cast<uint64_t>(fw) * static_cast<uint64_t>(num_frames);
    if (static_cast<uint64_t>(fw) > kMaxBakeDimension ||
        static_cast<uint64_t>(fh) > kMaxBakeDimension ||
        atlas_w_u64 == 0ULL || atlas_w_u64 > kMaxBakeDimension ||
        atlas_w_u64 * static_cast<uint64_t>(fh) > kMaxBakePixels) {
        return sheet;
    }
    const uint32_t atlas_w = static_cast<uint32_t>(atlas_w_u64);

    sheet.frame_width = fw;
    sheet.frame_height = fh;
    sheet.frame_count = num_frames;
    sheet.atlas.resize(atlas_w, fh);
    sheet.frames.reserve(num_frames);

    const bool has_clip = clip_index < model.clips.size();
    const float duration = has_clip ? model.clips[clip_index].duration : 0.0f;
    const OrthoCamera25D cam = make_ortho_camera(cfg);

    EvaluatedPose pose{};
    for (uint32_t f = 0; f < num_frames; ++f) {
        const float time_sec =
            (has_clip && duration > 1e-6f && num_frames > 1u)
                ? (duration * static_cast<float>(f) / static_cast<float>(num_frames))
                : 0.0f;

        if (has_clip) {
            SkinnedAnimator::evaluate_clip(model, clip_index, time_sec, true, pose);
        } else {
            SkinnedAnimator::evaluate_bind_pose(model, pose);
        }

        const MultiLayerSprite25D frame = bake_single_frame(model, pose, cfg);
        if (!frame.valid() || frame.width != fw || frame.height != fh) {
            return BakedSpriteSheet25D{};
        }
        const std::size_t x_off = static_cast<std::size_t>(f) * static_cast<std::size_t>(fw);
        for (uint32_t y = 0; y < fh; ++y) {
            const std::size_t src_row = static_cast<std::size_t>(y) * static_cast<std::size_t>(fw);
            const std::size_t dst_row =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(atlas_w) + x_off;
            for (uint32_t x = 0; x < fw; ++x) {
                sheet.atlas.albedo_rgba[dst_row + x] = frame.albedo_rgba[src_row + x];
                sheet.atlas.normal_xyz[dst_row + x] = frame.normal_xyz[src_row + x];
                sheet.atlas.drmo[dst_row + x] = frame.drmo[src_row + x];
                sheet.atlas.emissive_rgb[dst_row + x] = frame.emissive_rgb[src_row + x];
            }
        }

        BakedFrameMeta meta{};
        meta.frame_index = f;
        meta.time_sec = time_sec;
        if (pose.has_weapon_sockets) {
            meta.weapon_base_uv = cam.world_to_uv(pose.weapon_base_world);
            meta.weapon_tip_uv = cam.world_to_uv(pose.weapon_tip_world);
        }
        sheet.frames.push_back(meta);
    }

    return sheet;
}

MultiLayerSprite25D Baker3Dto25D::extract_frame(
    const BakedSpriteSheet25D& sheet,
    uint32_t frame_index) {
    MultiLayerSprite25D out{};
    if (!sheet.atlas.valid() ||
        sheet.frame_width == 0 ||
        sheet.frame_height == 0 ||
        frame_index >= sheet.frame_count) {
        return out;
    }

    const uint32_t fw = sheet.frame_width;
    const uint32_t fh = sheet.frame_height;
    const uint64_t x_off_u64 = static_cast<uint64_t>(frame_index) * static_cast<uint64_t>(fw);
    if (x_off_u64 + static_cast<uint64_t>(fw) > static_cast<uint64_t>(sheet.atlas.width) ||
        fh > sheet.atlas.height) {
        return out;
    }
    const std::size_t x_off = static_cast<std::size_t>(x_off_u64);

    out.resize(fw, fh);
    for (uint32_t y = 0; y < fh; ++y) {
        const std::size_t src_row =
            static_cast<std::size_t>(y) * static_cast<std::size_t>(sheet.atlas.width) + x_off;
        const std::size_t dst_row = static_cast<std::size_t>(y) * static_cast<std::size_t>(fw);
        for (uint32_t x = 0; x < fw; ++x) {
            out.albedo_rgba[dst_row + x] = sheet.atlas.albedo_rgba[src_row + x];
            out.normal_xyz[dst_row + x] = sheet.atlas.normal_xyz[src_row + x];
            out.drmo[dst_row + x] = sheet.atlas.drmo[src_row + x];
            out.emissive_rgb[dst_row + x] = sheet.atlas.emissive_rgb[src_row + x];
        }
    }
    return out;
}

bool Baker3Dto25D::export_sheet_channels_ppm(
    const BakedSpriteSheet25D& sheet,
    const std::string& out_prefix) {
    if (!sheet.atlas.valid()) {
        return false;
    }

    const uint32_t w = sheet.atlas.width;
    const uint32_t h = sheet.atlas.height;
    const std::size_t pixel_count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);

    std::vector<uint8_t> albedo_rgb(pixel_count * 3u);
    std::vector<uint8_t> normal_rgb(pixel_count * 3u);
    std::vector<uint8_t> drmo_rgb(pixel_count * 3u);
    std::vector<uint8_t> emissive_rgb(pixel_count * 3u);

    for (std::size_t i = 0; i < pixel_count; ++i) {
        const Vec4& a = sheet.atlas.albedo_rgba[i];
        const Vec3& n = sheet.atlas.normal_xyz[i];
        const Vec4& d = sheet.atlas.drmo[i];
        const Vec3& e = sheet.atlas.emissive_rgb[i];

        const float alpha = saturate(a.w);
        const std::size_t o = i * 3u;

        // Albedo (sRGB premultiplied for clean dark backdrop visualization)
        albedo_rgb[o + 0u] = linear_to_srgb_u8(a.x * alpha);
        albedo_rgb[o + 1u] = linear_to_srgb_u8(a.y * alpha);
        albedo_rgb[o + 2u] = linear_to_srgb_u8(a.z * alpha);

        // Normal Map (tangent/camera space [0..255], neutral flat-Z outside silhouette)
        if (alpha > 0.01f) {
            const Vec3 nn = normalize(n);
            normal_rgb[o + 0u] = float_to_u8(nn.x * 0.5f + 0.5f);
            normal_rgb[o + 1u] = float_to_u8(nn.y * 0.5f + 0.5f);
            normal_rgb[o + 2u] = float_to_u8(nn.z * 0.5f + 0.5f);
        } else {
            normal_rgb[o + 0u] = 128u;
            normal_rgb[o + 1u] = 128u;
            normal_rgb[o + 2u] = 255u;
        }

        // DRMO: R=depth, G=roughness, B=metallic
        if (alpha > 0.01f) {
            drmo_rgb[o + 0u] = float_to_u8(d.x);
            drmo_rgb[o + 1u] = float_to_u8(d.y);
            drmo_rgb[o + 2u] = float_to_u8(d.z);
        } else {
            drmo_rgb[o + 0u] = 0u;
            drmo_rgb[o + 1u] = 0u;
            drmo_rgb[o + 2u] = 0u;
        }

        // Emissive HDR preview via ACES filmic tonemap -> sRGB
        const Vec3 em_mapped = aces_tonemap(e * alpha);
        emissive_rgb[o + 0u] = linear_to_srgb_u8(em_mapped.x);
        emissive_rgb[o + 1u] = linear_to_srgb_u8(em_mapped.y);
        emissive_rgb[o + 2u] = linear_to_srgb_u8(em_mapped.z);
    }

    const bool ok_albedo = write_ppm_p6(out_prefix + "_albedo.ppm", w, h, albedo_rgb);
    const bool ok_normal = write_ppm_p6(out_prefix + "_normal.ppm", w, h, normal_rgb);
    const bool ok_drmo = write_ppm_p6(out_prefix + "_drmo.ppm", w, h, drmo_rgb);
    const bool ok_emissive = write_ppm_p6(out_prefix + "_emissive.ppm", w, h, emissive_rgb);

    std::ofstream json_out(out_prefix + "_sockets.json", std::ios::trunc);
    if (!json_out.is_open()) {
        return false;
    }

    json_out << std::fixed << std::setprecision(6);
    json_out << "{\n";
    json_out << "  \"frame_width\": " << sheet.frame_width << ",\n";
    json_out << "  \"frame_height\": " << sheet.frame_height << ",\n";
    json_out << "  \"frame_count\": " << sheet.frame_count << ",\n";
    json_out << "  \"frames\": [\n";
    for (std::size_t i = 0; i < sheet.frames.size(); ++i) {
        const BakedFrameMeta& fm = sheet.frames[i];
        json_out << "    {\n";
        json_out << "      \"frame_index\": " << fm.frame_index << ",\n";
        json_out << "      \"time_sec\": " << fm.time_sec << ",\n";
        json_out << "      \"weapon_base_uv\": [" << fm.weapon_base_uv.x << ", " << fm.weapon_base_uv.y << "],\n";
        json_out << "      \"weapon_tip_uv\": [" << fm.weapon_tip_uv.x << ", " << fm.weapon_tip_uv.y << "]\n";
        json_out << "    }" << (i + 1u < sheet.frames.size() ? "," : "") << "\n";
    }
    json_out << "  ]\n";
    json_out << "}\n";

    return ok_albedo && ok_normal && ok_drmo && ok_emissive && json_out.good();
}

} // namespace umbra::art
