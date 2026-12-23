#include "umbra/art/Art25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/editor/EditorDocument.hpp"
#include "umbra/editor/EditorOverlay.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/scene/SceneSerializer.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

void ensure_parent_dir(const std::string& file_path) {
    const std::filesystem::path p(file_path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
}

umbra::rhi::BackendKind parse_backend(std::string_view sv) {
    if (sv == "vulkan") {
        return umbra::rhi::BackendKind::Vulkan;
    }
    if (sv == "headless") {
        return umbra::rhi::BackendKind::Headless;
    }
    if (sv == "sdl_gpu") {
        return umbra::rhi::BackendKind::SdlGpu;
    }
    return umbra::rhi::BackendKind::Auto;
}

bool write_ppm_rgb8(
    const std::string& path,
    std::span<const uint8_t> rgb8,
    uint32_t width,
    uint32_t height) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    const std::string header =
        "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    out.write(
        reinterpret_cast<const char*>(rgb8.data()),
        static_cast<std::streamsize>(rgb8.size()));
    return out.good();
}

} // namespace

int main(int argc, char** argv) {
    bool new_sample = false;
    bool run_validate = false;
    bool enable_overlay = false;
    std::string scene_in;
    std::string save_path;
    std::string export_json_path;
    std::string render_preview_path;
    umbra::rhi::BackendKind backend_kind = umbra::rhi::BackendKind::Auto;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--new-sample") {
            new_sample = true;
        } else if (arg == "--validate") {
            run_validate = true;
        } else if (arg == "--overlay") {
            enable_overlay = true;
        } else if (arg.starts_with("--scene=")) {
            scene_in = std::string(arg.substr(8));
        } else if (arg.starts_with("--save=")) {
            save_path = std::string(arg.substr(7));
        } else if (arg.starts_with("--export-json=")) {
            export_json_path = std::string(arg.substr(14));
        } else if (arg.starts_with("--render-preview=")) {
            render_preview_path = std::string(arg.substr(17));
        } else if (arg.starts_with("--backend=")) {
            backend_kind = parse_backend(arg.substr(10));
        } else if (arg == "--help" || arg == "-h") {
            std::cout
                << "Usage: umbra_editor_cli [--new-sample | --scene=path.uscene]\n"
                << "                        [--save=build/gothic_cathedral.uscene]\n"
                << "                        [--validate]\n"
                << "                        [--export-json=path.json]\n"
                << "                        [--render-preview=path.ppm]\n"
                << "                        [--overlay]\n"
                << "                        [--backend=auto|vulkan|headless]\n";
            return 0;
        }
    }

    if (!new_sample && scene_in.empty()) {
        new_sample = true;
    }

    umbra::editor::EditorDocument doc;
    bool undo_redo_verified = false;

    if (new_sample) {
        doc = umbra::editor::EditorDocument::make_gothic_cathedral_sample();

        // Exercise a sample edit + Undo/Redo round-trip to verify editor history integrity
        const std::size_t orig_lights = doc.scene().lights.size();
        const std::size_t added_idx = doc.add_light({
            {0.0f, 3.25f, 1.85f},
            {0.85f, 0.25f, 1.00f},
            3.4f,
            7.2f
        });
        const bool after_add_ok = (doc.scene().lights.size() == orig_lights + 1u);
        const bool undo_ok = doc.undo() && (doc.scene().lights.size() == orig_lights);
        const bool redo_ok = doc.redo() && (doc.scene().lights.size() == orig_lights + 1u);
        // Undo once more or keep the chandelier light: remove via delete_light so sample stays canonical, then undo
        const bool undo_clean = doc.undo() && (doc.scene().lights.size() == orig_lights);
        (void)added_idx;
        undo_redo_verified = after_add_ok && undo_ok && redo_ok && undo_clean;
        if (!undo_redo_verified) {
            std::cerr << "[ERROR] EditorDocument Undo/Redo verification failed.\n";
            return 1;
        }

        // Activate orbital LookDevRig for dramatic preview lighting
        doc.lookdev().enabled = true;
        doc.lookdev().azimuth_deg = 32.0f;
        doc.lookdev().elevation_z = 1.65f;
        doc.lookdev().orbit_radius = 2.8f;

        if (save_path.empty()) {
            save_path = "build/gothic_cathedral.uscene";
        }
    } else {
        const auto loaded = umbra::scene::load_scene_file(scene_in);
        if (!loaded.has_value()) {
            std::cerr << "[ERROR] Failed to load scene '" << scene_in << "': " << loaded.error() << '\n';
            return 1;
        }
        doc.reset_scene(*loaded);
    }

    if (!save_path.empty()) {
        ensure_parent_dir(save_path);
        const auto saved = umbra::scene::save_scene_file(save_path, doc.scene());
        if (!saved.has_value()) {
            std::cerr << "[ERROR] Failed to save scene '" << save_path << "': " << saved.error() << '\n';
            return 1;
        }
        doc.mark_saved();
    }

    // Optional validation pass
    umbra::editor::SceneValidationReport val_report{};
    if (run_validate) {
        val_report = doc.validate();
        for (const std::string& w : val_report.warnings) {
            std::cout << "  [WARN]  " << w << '\n';
        }
        for (const std::string& e : val_report.errors) {
            std::cerr << "  [ERROR] " << e << '\n';
        }
        if (!val_report.ok) {
            std::cerr << "[FAIL] Scene validation failed with " << val_report.errors.size() << " error(s).\n";
            return 2;
        }
    }

    // Optional JSON export
    std::size_t json_bytes = 0u;
    if (!export_json_path.empty()) {
        ensure_parent_dir(export_json_path);
        const std::string json = umbra::scene::serialize_scene_json(doc.scene());
        std::ofstream ofs(export_json_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            std::cerr << "[ERROR] Cannot open JSON output: " << export_json_path << '\n';
            return 1;
        }
        ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
        if (!ofs.good()) {
            std::cerr << "[ERROR] Failed writing JSON output: " << export_json_path << '\n';
            return 1;
        }
        json_bytes = json.size();
    }

    // Optional 960x540 2.5D/3D hybrid preview render
    std::string backend_desc = "none";
    umbra::rhi::RenderStats rstats{};
    if (!render_preview_path.empty()) {
        ensure_parent_dir(render_preview_path);

        const umbra::assets::GltfModel hero_model =
            umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
        umbra::art::EvaluatedPose hero_pose{};
        umbra::art::SkinnedAnimator::evaluate_clip(hero_model, 1u, 0.30f, true, hero_pose);

        const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
        const auto stalker_sprite = umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.45f, 0.25f);
        const auto warden_sprite = umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.35f, 0.85f);

        const umbra::rhi::RenderScene25D preview_scene = doc.build_preview_scene(
            &hero_model,
            hero_pose.bone_palette,
            pillar_sprite,
            stalker_sprite,
            warden_sprite,
            0.30f);

        auto backend = umbra::rhi::create_backend(backend_kind, 960u, 540u);
        if (!backend) {
            std::cerr << "[ERROR] Failed to initialize render backend.\n";
            return 1;
        }
        backend_desc = std::string(backend->backend_name());
        backend->render_frame(preview_scene);
        if (enable_overlay) {
            const std::span<const uint8_t> fb = backend->framebuffer_rgb8();
            if (!fb.empty()) {
                std::vector<uint8_t> composited(fb.begin(), fb.end());
                umbra::editor::EditorOverlayConfig overlay_cfg{};
                overlay_cfg.viewport_world_height = preview_scene.viewport_world_height;
                umbra::editor::EditorOverlay::composite_rgb8(
                    composited,
                    backend->width(),
                    backend->height(),
                    doc,
                    preview_scene.camera_pos,
                    overlay_cfg);
                if (!write_ppm_rgb8(render_preview_path, composited, backend->width(), backend->height())) {
                    std::cerr << "[ERROR] Failed to write overlaid preview PPM: " << render_preview_path << '\n';
                    return 1;
                }
            } else if (!backend->save_ppm(render_preview_path)) {
                std::cerr << "[ERROR] Failed to write preview PPM: " << render_preview_path << '\n';
                return 1;
            }
        } else if (!backend->save_ppm(render_preview_path)) {
            std::cerr << "[ERROR] Failed to write preview PPM: " << render_preview_path << '\n';
            return 1;
        }
        rstats = backend->stats();
    }

    const auto& sc = doc.scene();
    std::cout << "========================================================================\n";
    std::cout << "Umbra25D Editor CLI (Isolated umbra_editor)\n";
    std::cout << "  Scene          : " << sc.name << '\n';
    std::cout << "  Entities       : platforms=" << sc.platforms.size()
              << ", slopes=" << sc.slopes.size()
              << ", pillars=" << sc.pillars.size()
              << ", lights=" << sc.lights.size()
              << ", enemies=" << sc.enemies.size() << '\n';
    if (new_sample) {
        std::cout << "  Undo/Redo Check: " << (undo_redo_verified ? "PASS" : "FAIL")
                  << " | LookDevRig=" << (doc.lookdev().enabled ? "ON" : "OFF") << '\n';
    }
    if (!save_path.empty()) {
        std::cout << "  Scene Saved    : " << save_path << '\n';
    }
    if (run_validate) {
        std::cout << "  Validation     : PASS (warnings=" << val_report.warnings.size()
                  << ", errors=" << val_report.errors.size() << ")\n";
    }
    if (!export_json_path.empty()) {
        std::cout << "  JSON Export    : " << export_json_path << " (" << json_bytes << " bytes)\n";
    }
    if (!render_preview_path.empty()) {
        std::cout << "  Preview Backend: " << backend_desc
                  << (enable_overlay ? " + EditorOverlay" : "") << '\n';
        std::cout << "  Preview PPM    : " << render_preview_path << " (960x540)\n";
        std::cout << "  Render Stats   : draw_calls=" << rstats.draw_calls
                  << ", sprites=" << rstats.sprites_drawn
                  << ", lights=" << rstats.lights_evaluated
                  << ", render_ms=" << std::fixed << std::setprecision(2) << rstats.render_ms << " ms\n";
    }
    std::cout << "========================================================================\n";

    return 0;
}
