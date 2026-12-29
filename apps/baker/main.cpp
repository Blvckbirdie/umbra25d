#include "umbra/art/Art25D.hpp"
#include "umbra/art/Baker3Dto25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/assets/GltfModel.hpp"
#include "umbra/assets/PngCodec.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool parse_u32(std::string_view sv, uint32_t& out) {
    if (sv.empty()) {
        return false;
    }
    uint64_t val = 0;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            return false;
        }
        val = val * 10u + static_cast<uint64_t>(c - '0');
        if (val > 0xFFFFFFFFull) {
            return false;
        }
    }
    out = static_cast<uint32_t>(val);
    return true;
}

void ensure_parent_dir(const std::string& file_path) {
    const std::filesystem::path p(file_path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
}

umbra::math::Vec2 project_socket_to_world(
    const umbra::math::Vec3& p,
    const umbra::rhi::SkinnedMeshDrawCmd& cmd) noexcept {
    using namespace umbra::math;
    const Mat4 rot = Mat4::multiply(
        Mat4::rotation_x(cmd.pitch_degrees * kDegToRad),
        Mat4::rotation_y(cmd.yaw_degrees * kDegToRad));
    Vec3 q = rot.transform_point(p);
    if (cmd.flip_x) {
        q.x = -q.x;
    }
    return {
        cmd.world_pos.x + q.x * cmd.world_scale,
        cmd.world_pos.y + q.y * cmd.world_scale
    };
}

} // namespace

int main(int argc, char** argv) {
    std::string input_path;
    bool generate_sample = false;
    uint32_t clip_index = 1u; // "HeavySlash" on sample Shadow Hunter
    uint32_t num_frames = 6u;
    uint32_t frame_width = 112u;
    uint32_t frame_height = 144u;
    uint32_t supersample = 2u;
    umbra::rhi::BackendKind backend_kind = umbra::rhi::BackendKind::Auto;
    std::string out_prefix = "build/baked_hunter";
    std::string png_prefix;
    std::string showcase_out = "build/hybrid_3d_vs_baked.ppm";
    std::string procedural_shape;
    std::string procedural_material = "ashlar";
    std::string procedural_mood = "night";

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--generate-sample") {
            generate_sample = true;
        } else if (arg.starts_with("--procedural=")) {
            procedural_shape = std::string(arg.substr(13));
        } else if (arg.starts_with("--material=")) {
            procedural_material = std::string(arg.substr(11));
        } else if (arg.starts_with("--mood=")) {
            procedural_mood = std::string(arg.substr(7));
        } else if (arg.starts_with("--input=")) {
            input_path = std::string(arg.substr(8));
        } else if (arg.starts_with("--clip=")) {
            (void)parse_u32(arg.substr(7), clip_index);
        } else if (arg.starts_with("--frames=")) {
            (void)parse_u32(arg.substr(9), num_frames);
        } else if (arg.starts_with("--width=")) {
            (void)parse_u32(arg.substr(8), frame_width);
        } else if (arg.starts_with("--height=")) {
            (void)parse_u32(arg.substr(9), frame_height);
        } else if (arg.starts_with("--supersample=")) {
            (void)parse_u32(arg.substr(14), supersample);
        } else if (arg.starts_with("--out-prefix=")) {
            out_prefix = std::string(arg.substr(13));
        } else if (arg.starts_with("--png-prefix=")) {
            png_prefix = std::string(arg.substr(13));
        } else if (arg.starts_with("--showcase-out=")) {
            showcase_out = std::string(arg.substr(15));
        } else if (arg.starts_with("--backend=")) {
            const std::string_view bv = arg.substr(10);
            if (bv == "vulkan") {
                backend_kind = umbra::rhi::BackendKind::Vulkan;
            } else if (bv == "headless") {
                backend_kind = umbra::rhi::BackendKind::Headless;
            } else {
                backend_kind = umbra::rhi::BackendKind::Auto;
            }
        } else if (arg == "--help" || arg == "-h") {
            std::cout
                << "Usage: umbra_baker [--input=model.glb|.gltf | --generate-sample | --procedural=arch|pillar|rock|terrain]\n"
                << "                   [--material=ashlar|moss|iron] [--mood=night|forest|eclipse]\n"
                << "                   [--clip=1] [--frames=6] [--width=112] [--height=144]\n"
                << "                   [--supersample=2] [--backend=auto|vulkan|headless]\n"
                << "                   [--out-prefix=build/baked_hunter]\n"
                << "                   [--png-prefix=build/baked_hunter_png]\n"
                << "                   [--showcase-out=build/hybrid_3d_vs_baked.ppm]\n";
            return 0;
        }
    }

    if (!procedural_shape.empty()) {
        umbra::art::ProceduralMesh25D mesh;
        if (procedural_shape == "pillar") mesh = umbra::art::generate_twisted_pillar();
        else if (procedural_shape == "rock") mesh = umbra::art::generate_rock_boulder();
        else if (procedural_shape == "terrain") mesh = umbra::art::generate_terrain_strip();
        else mesh = umbra::art::generate_gothic_arch();

        umbra::art::PbrTextureSet pbr;
        if (procedural_material == "moss") pbr = umbra::art::bake_wet_moss_stone_pbr(128u);
        else if (procedural_material == "iron") pbr = umbra::art::bake_forged_iron_pbr(128u);
        else pbr = umbra::art::bake_gothic_ashlar_pbr(128u);

        umbra::art::HdriMood mood = umbra::art::HdriMood::GothicNight;
        if (procedural_mood == "forest") mood = umbra::art::HdriMood::ForestSwamp;
        else if (procedural_mood == "eclipse") mood = umbra::art::HdriMood::BloodEclipse;
        const auto hdri = umbra::art::generate_hdri_sky_equirect(128u, 64u, {-0.42f, -0.74f, -0.52f}, mood);

        const uint32_t out_w = std::max(frame_width, 160u);
        const uint32_t out_h = std::max(frame_height, 160u);
        const auto baked = umbra::art::Baker3Dto25D::bake_procedural_mesh(mesh, pbr, hdri, out_w, out_h);
        const std::string prefix = png_prefix.empty() ? out_prefix : png_prefix;
        ensure_parent_dir(prefix + "_albedo.png");
        if (const auto pres = umbra::assets::save_multilayer_sprite_png(baked, prefix); !pres.has_value()) {
            std::cerr << "[ERROR] Failed to export procedural baked PNG channels: " << pres.error() << '\n';
            return 1;
        }
        std::cout << "Umbra25D Procedural Baker OK: shape=" << procedural_shape
                  << " material=" << procedural_material
                  << " mood=" << procedural_mood
                  << " verts=" << mesh.vertices.size()
                  << " tris=" << mesh.triangle_count()
                  << " out=" << prefix << "_{albedo,normal,drmo,emissive}.png\n";
        return 0;
    }

    if (input_path.empty() && !generate_sample) {
        generate_sample = true;
    }

    num_frames = std::max(num_frames, 1u);
    frame_width = std::max(frame_width, 16u);
    frame_height = std::max(frame_height, 16u);
    supersample = (supersample <= 1u) ? 1u : 2u;

    // 1) Generate sample GLB if requested, persist to disk, and reload via real glTF 2.0 loader
    const std::string sample_glb_path = "build/shadow_hunter.glb";
    if (generate_sample) {
        ensure_parent_dir(sample_glb_path);
        const umbra::assets::GltfModel procedural =
            umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
        if (const auto save_res = umbra::assets::save_glb_file(sample_glb_path, procedural);
            !save_res.has_value()) {
            std::cerr << "[ERROR] Failed to write sample GLB: " << save_res.error() << '\n';
            return 1;
        }
        input_path = sample_glb_path;
    }

    const auto loaded = umbra::assets::load_gltf_file(input_path);
    if (!loaded.has_value()) {
        std::cerr << "[ERROR] Failed to load glTF/GLB '" << input_path << "': " << loaded.error() << '\n';
        return 1;
    }
    const umbra::assets::GltfModel& model = *loaded;
    if (model.clips.empty()) {
        std::cerr << "[ERROR] Model has no animation clips.\n";
        return 1;
    }
    if (clip_index >= model.clips.size()) {
        clip_index = 0u;
    }

    // 2) Bake 3D animation clip into multi-layer 2.5D sprite sheet (Albedo/Normal/DRMO/Emissive + sockets)
    umbra::art::BakeConfig bake_cfg{};
    bake_cfg.frame_width = frame_width;
    bake_cfg.frame_height = frame_height;
    bake_cfg.supersample = supersample;
    bake_cfg.yaw_degrees = 20.0f;
    bake_cfg.pitch_degrees = -6.0f;
    bake_cfg.ortho_half_height = 1.30f;
    bake_cfg.center_y = 0.95f;
    bake_cfg.flip_x = false;

    const auto bake_t0 = std::chrono::steady_clock::now();
    const umbra::art::BakedSpriteSheet25D sheet =
        umbra::art::Baker3Dto25D::bake_animation_strip(model, clip_index, num_frames, bake_cfg);
    const auto bake_t1 = std::chrono::steady_clock::now();
    const double bake_ms = std::chrono::duration<double, std::milli>(bake_t1 - bake_t0).count();

    ensure_parent_dir(out_prefix + "_albedo.ppm");
    if (!umbra::art::Baker3Dto25D::export_sheet_channels_ppm(sheet, out_prefix)) {
        std::cerr << "[ERROR] Failed to export baked sprite sheet channels with prefix: " << out_prefix << '\n';
        return 1;
    }
    if (!png_prefix.empty()) {
        ensure_parent_dir(png_prefix + "_albedo.png");
        if (const auto pres = umbra::assets::save_multilayer_sprite_png(sheet.atlas, png_prefix);
            !pres.has_value()) {
            std::cerr << "[ERROR] Failed to export baked PNG channels: " << pres.error() << '\n';
            return 1;
        }
    }

    // 3) Side-by-side 960x540 Gothic Showcase: Live 3D glTF Skinned (left) vs Baked 2.5D Sprite (right)
    const uint32_t climax_frame = (sheet.frame_count > 2u) ? (sheet.frame_count / 2u) : 0u;
    const float climax_time = sheet.frames[climax_frame].time_sec;
    const umbra::art::MultiLayerSprite25D baked_frame =
        umbra::art::Baker3Dto25D::extract_frame(sheet, climax_frame);

    constexpr float kFloorTopY = -2.35f;
    constexpr float kHeroScale = 1.45f;

    umbra::art::EvaluatedPose live_pose{};
    umbra::art::SkinnedAnimator::evaluate_clip(model, clip_index, climax_time, true, live_pose);

    umbra::rhi::SkinnedMeshDrawCmd live_3d_cmd{};
    live_3d_cmd.model = &model;
    live_3d_cmd.bone_palette = live_pose.bone_palette;
    live_3d_cmd.material = umbra::art::Material25D::shadow_hunter_default();
    live_3d_cmd.world_pos = {-2.0f, kFloorTopY};
    live_3d_cmd.world_scale = kHeroScale;
    live_3d_cmd.yaw_degrees = bake_cfg.yaw_degrees;
    live_3d_cmd.pitch_degrees = bake_cfg.pitch_degrees;
    live_3d_cmd.z_layer = 0.0f;
    live_3d_cmd.flip_x = false;

    // Emit HDR SlashRibbonTrail from real 3D animated weapon sockets leading into climax_time
    umbra::art::SlashRibbonTrail slash_trail;
    const float clip_dur = std::max(model.clips[clip_index].duration, 0.1f);
    const float trail_span = std::min(0.24f, clip_dur * 0.45f);
    umbra::art::EvaluatedPose trail_pose{};
    constexpr int kTrailSteps = 14;
    umbra::math::Vec2 last_tip_world{-1.0f, kFloorTopY + 1.5f};

    for (int s = 0; s <= kTrailSteps; ++s) {
        const float frac = static_cast<float>(s) / static_cast<float>(kTrailSteps);
        float sample_t = climax_time - trail_span * (1.0f - frac);
        if (sample_t < 0.0f) {
            sample_t += clip_dur;
        }
        umbra::art::SkinnedAnimator::evaluate_clip(model, clip_index, sample_t, true, trail_pose);
        if (trail_pose.has_weapon_sockets) {
            const umbra::math::Vec2 base_w = project_socket_to_world(trail_pose.weapon_base_world, live_3d_cmd);
            const umbra::math::Vec2 tip_w = project_socket_to_world(trail_pose.weapon_tip_world, live_3d_cmd);
            slash_trail.emit(base_w, tip_w, 0.30f);
            last_tip_world = tip_w;
        }
        slash_trail.update(0.014f);
    }

    // Gothic hall backdrop, pillars, matching 3 dynamic lights + moonlight
    const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
    const umbra::art::Material25D stone_mat = umbra::art::Material25D::gothic_stone_default();

    umbra::rhi::RenderScene25D rscene{};
    rscene.camera_pos = {0.0f, 0.15f};
    rscene.viewport_world_height = 7.6f;
    rscene.time_sec = climax_time;
    rscene.sun = {
        umbra::math::normalize(umbra::math::Vec3{-0.35f, -0.72f, -0.58f}),
        {0.60f, 0.76f, 1.00f},
        1.20f
    };

    rscene.platforms = {
        {{-9.5f, -3.60f,  9.5f, kFloorTopY}, false},
        {{-9.5f, kFloorTopY, -7.8f, 4.80f},  false},
        {{ 7.8f, kFloorTopY,  9.5f, 4.80f},  false},
        {{-2.6f,  1.65f,  2.6f, 1.92f},      true}
    };

    // 3 identical dynamic lights illuminating both Live 3D (left) and Baked 2.5D (right)
    rscene.lights = {
        {{-4.8f,  1.25f, 1.65f}, {1.00f, 0.56f, 0.18f}, 4.2f, 8.8f}, // Amber torch (left)
        {{ 4.8f,  1.25f, 1.65f}, {0.26f, 0.72f, 1.00f}, 4.2f, 8.8f}, // Arcane cyan crystal (right)
        {{ 0.0f, -0.35f, 1.75f}, {1.00f, 0.18f, 0.28f}, 4.8f, 7.8f}  // Crimson central battle light
    };

    constexpr std::array<float, 4> kPillarXs = {-5.8f, -3.7f, 3.7f, 5.8f};
    for (float px : kPillarXs) {
        rscene.sprites.push_back({
            &pillar_sprite,
            stone_mat,
            {px, 0.55f},
            {1.45f, 5.80f},
            -0.38f,
            false,
            1.0f,
            false,
            {0.25f, 0.45f, 1.0f}
        });
    }

    // LEFT (x = -2.0): Live 3D glTF Skinned Mesh
    rscene.skinned_meshes.push_back(live_3d_cmd);

    // RIGHT (x = +2.0): Baked 2.5D Multi-Layer Sprite matched in scale & floor contact
    const float baked_world_h = 2.0f * bake_cfg.ortho_half_height * kHeroScale;
    const float baked_world_w =
        baked_world_h * (static_cast<float>(bake_cfg.frame_width) / static_cast<float>(bake_cfg.frame_height));
    rscene.sprites.push_back({
        &baked_frame,
        umbra::art::Material25D::shadow_hunter_default(),
        {2.0f, kFloorTopY + bake_cfg.center_y * kHeroScale},
        {baked_world_w, baked_world_h},
        0.0f,
        true,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });

    rscene.slash_points = slash_trail.sample_catmull_rom(4u);

    // Subtle HDR sparks near the 3D sword tip
    for (int i = 0; i < 16; ++i) {
        const float a = static_cast<float>(i) * (umbra::math::kTwoPi / 16.0f);
        const umbra::math::Vec2 dir{std::cos(a), std::sin(a)};
        const float dist = 0.18f + 0.32f * static_cast<float>(i % 4) / 3.0f;
        rscene.sparks.push_back({
            last_tip_world + dir * dist,
            last_tip_world + dir * (dist * 0.55f),
            {4.0f, 1.45f, 0.40f},
            0.038f,
            0.90f
        });
    }

    ensure_parent_dir(showcase_out);
    auto backend = umbra::rhi::create_backend(backend_kind, 960u, 540u);
    if (!backend) {
        std::cerr << "[ERROR] Failed to initialize render backend\n";
        return 1;
    }
    backend->render_frame(rscene);
    if (!backend->save_ppm(showcase_out)) {
        std::cerr << "[ERROR] Failed to write showcase PPM to: " << showcase_out << '\n';
        return 1;
    }

    const umbra::rhi::RenderStats rstats = backend->stats();
    std::cout << "========================================================================\n";
    std::cout << "Umbra25D 3D->2.5D Baker & Hybrid Showcase\n";
    std::cout << "  Backend        : " << backend->backend_name() << '\n';
    std::cout << "  Model Source   : " << input_path << " (" << model.name << ")\n";
    std::cout << "  Geometry       : " << model.total_vertex_count() << " verts, "
              << model.total_triangle_count() << " tris, "
              << model.joints.size() << " joints, "
              << model.clips.size() << " clips\n";
    std::cout << "  Baked Clip     : [" << clip_index << "] \"" << model.clips[clip_index].name
              << "\" (" << sheet.frame_count << " frames @ " << sheet.frame_width << "x" << sheet.frame_height
              << ", SS=" << supersample << "x, time=" << std::fixed << std::setprecision(2) << bake_ms << " ms)\n";
    std::cout << "  Sheet Outputs  : " << out_prefix << "_{albedo,normal,drmo,emissive}.ppm + _sockets.json\n";
    if (!png_prefix.empty()) {
        std::cout << "  PNG Outputs    : " << png_prefix << "_{albedo,normal,drmo,emissive}.png\n";
    }
    std::cout << "  Showcase PPM   : " << showcase_out << " (960x540, frame=" << climax_frame
              << ", t=" << std::setprecision(3) << climax_time << "s)\n";
    std::cout << "  Render Stats   : draw_calls=" << rstats.draw_calls
              << ", sprites=" << rstats.sprites_drawn
              << ", lights=" << rstats.lights_evaluated
              << ", render_ms=" << std::setprecision(2) << rstats.render_ms << " ms\n";
    std::cout << "========================================================================\n";

    return 0;
}
