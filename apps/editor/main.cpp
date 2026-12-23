#include "umbra/art/Art25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/editor/EditorDocument.hpp"
#include "umbra/editor/EditorOverlay.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/scene/SceneSerializer.hpp"
#include "umbra/scene/TiledLoader.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
#include <GLFW/glfw3.h>
#endif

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

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
umbra::math::Vec2 screen_to_world_2d(
    double mouse_x,
    double mouse_y,
    uint32_t width,
    uint32_t height,
    umbra::math::Vec2 cam_pos,
    float viewport_world_height) noexcept {
    const float fw = std::max(static_cast<float>(width), 1.0f);
    const float fh = std::max(static_cast<float>(height), 1.0f);
    const float world_h = std::max(viewport_world_height, 0.5f);
    const float world_w = world_h * (fw / fh);
    const float u = static_cast<float>(mouse_x) / fw;
    const float v = static_cast<float>(mouse_y) / fh;
    return {
        cam_pos.x + (u - 0.5f) * world_w,
        cam_pos.y + (0.5f - v) * world_h
    };
}
#endif

int run_interactive_editor(umbra::editor::EditorDocument& doc, const std::string& default_save_path) {
    if (!umbra::platform::has_desktop_display()) {
        std::cout << "[INFO] --interactive requested, but no desktop display is available (headless environment).\n";
        return 0;
    }

    umbra::platform::WindowDesc wdesc{};
    wdesc.width = 1280U;
    wdesc.height = 720U;
    wdesc.title = "Umbra25D Visual Editor 2.5D — " + doc.scene().name;
    wdesc.vsync = true;
    wdesc.resizable = true;

    auto window = umbra::platform::create_window(wdesc, false);
    if (!window || window->is_headless()) {
        std::cout << "[INFO] Interactive desktop window unavailable (backend="
                  << (window ? window->backend_name() : "none") << ").\n";
        return 0;
    }

    umbra::rhi::VulkanWindowRenderer renderer{};
    umbra::rhi::SwapchainConfig scfg{};
    scfg.width = window->framebuffer_width();
    scfg.height = window->framebuffer_height();
    scfg.vsync = true;

    if (!renderer.initialize(*window, scfg)) {
        std::cerr << "[ERROR] VulkanWindowRenderer init failed: " << renderer.last_error() << '\n';
        return 1;
    }

    const umbra::assets::GltfModel hero_model =
        umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48U, 96U);
    const auto stalker_sprite = umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64U, 88U, 0.45f, 0.25f);
    const auto warden_sprite = umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88U, 112U, 0.35f, 0.85f);

    const std::string target_save = default_save_path.empty()
        ? ("build/" + (doc.scene().name.empty() ? std::string{"edited_scene"} : doc.scene().name) + ".uscene")
        : default_save_path;

    umbra::editor::EditorOverlayConfig overlay_cfg{};
    std::vector<uint8_t> overlay_rgba8{};
    umbra::art::EvaluatedPose hero_pose{};

    const auto start_tp = std::chrono::steady_clock::now();

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
    std::array<bool, 12> prev_keys{};
    bool prev_mouse_left = false;
    bool dragging_selection = false;
    auto edge_key = [&](GLFWwindow* gw, int glfw_key, std::size_t slot) -> bool {
        const bool down = (glfwGetKey(gw, glfw_key) == GLFW_PRESS);
        const bool pressed = down && !prev_keys[slot];
        prev_keys[slot] = down;
        return pressed;
    };
#endif

    while (!window->should_close()) {
        window->poll_events();

        if (window->consume_resized()) {
            const uint32_t nw = window->framebuffer_width();
            const uint32_t nh = window->framebuffer_height();
            if (nw > 0U && nh > 0U) {
                (void)renderer.resize(nw, nh);
            }
        }

        const uint32_t fb_w = window->framebuffer_width();
        const uint32_t fb_h = window->framebuffer_height();
        if (fb_w == 0U || fb_h == 0U) {
            continue;
        }

        const float elapsed_sec = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - start_tp).count();

        const auto win_input = window->sample_input();
        if (win_input.quit_requested) {
            window->request_close();
            break;
        }
        if (win_input.toggle_debug_pressed) {
            overlay_cfg.show_grid = !overlay_cfg.show_grid;
        }

        const uint32_t clip_idx = (hero_model.clips.size() > 1U) ? 1U : 0U;
        umbra::art::SkinnedAnimator::evaluate_clip(hero_model, clip_idx, elapsed_sec, true, hero_pose);

        umbra::rhi::RenderScene25D preview_scene = doc.build_preview_scene(
            &hero_model,
            hero_pose.bone_palette,
            pillar_sprite,
            stalker_sprite,
            warden_sprite,
            elapsed_sec);

        auto save_current_scene = [&]() {
            ensure_parent_dir(target_save);
            if (const auto res = umbra::scene::save_scene_file(target_save, doc.scene()); res.has_value()) {
                doc.mark_saved();
                std::cout << "[EDITOR] Saved scene to '" << target_save << "'\n";
            } else {
                std::cerr << "[EDITOR] Save failed: " << res.error() << '\n';
            }
        };

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
        if (auto* gw = static_cast<GLFWwindow*>(window->native_handle())) {
            const bool ctrl_held =
                (glfwGetKey(gw, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS) ||
                (glfwGetKey(gw, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS);

            if (edge_key(gw, GLFW_KEY_Z, 0U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'z'); }
            if (edge_key(gw, GLFW_KEY_Y, 1U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'y'); }
            if (edge_key(gw, GLFW_KEY_G, 2U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'g'); }
            if (edge_key(gw, GLFW_KEY_LEFT_BRACKET, 3U))  { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, '['); }
            if (edge_key(gw, GLFW_KEY_RIGHT_BRACKET, 4U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, ']'); }
            if (edge_key(gw, GLFW_KEY_A, 5U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'a'); }
            if (edge_key(gw, GLFW_KEY_D, 6U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'd'); }
            if (edge_key(gw, GLFW_KEY_W, 7U)) { (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 'w'); }
            if (edge_key(gw, GLFW_KEY_S, 8U)) {
                if (ctrl_held || !doc.selection().valid()) {
                    save_current_scene();
                } else {
                    (void)umbra::editor::EditorOverlay::handle_shortcut(doc, 's');
                }
            }
            if (edge_key(gw, GLFW_KEY_L, 9U)) {
                doc.lookdev().enabled = !doc.lookdev().enabled;
            }
            if (edge_key(gw, GLFW_KEY_DELETE, 10U) || edge_key(gw, GLFW_KEY_BACKSPACE, 11U)) {
                (void)doc.delete_selected();
            }

            // Mouse picking & drag-move in viewport
            const bool mouse_left = (glfwGetMouseButton(gw, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
            double mx = 0.0;
            double my = 0.0;
            glfwGetCursorPos(gw, &mx, &my);
            const umbra::math::Vec2 world_mouse = screen_to_world_2d(
                mx, my, fb_w, fb_h, preview_scene.camera_pos, preview_scene.viewport_world_height);

            if (mouse_left && !prev_mouse_left) {
                const auto picked = doc.pick_at(world_mouse, 0.55f);
                doc.select(picked);
                dragging_selection = picked.valid();
            } else if (mouse_left && dragging_selection) {
                (void)doc.move_selected(world_mouse);
            } else if (!mouse_left) {
                dragging_selection = false;
            }
            prev_mouse_left = mouse_left;
        }
#else
        if (win_input.respawn_pressed) {
            save_current_scene();
        }
#endif

        overlay_cfg.viewport_world_height = preview_scene.viewport_world_height;
        const std::size_t rgba_bytes = static_cast<std::size_t>(fb_w) * static_cast<std::size_t>(fb_h) * 4U;
        if (overlay_rgba8.size() != rgba_bytes) {
            overlay_rgba8.resize(rgba_bytes);
        }
        umbra::editor::EditorOverlay::rasterize_rgba8(
            overlay_rgba8,
            fb_w,
            fb_h,
            doc,
            preview_scene.camera_pos,
            overlay_cfg);

        if (!renderer.render_and_present(preview_scene, nullptr, overlay_rgba8)) {
            std::cerr << "[ERROR] Interactive present failed: " << renderer.last_error() << '\n';
            break;
        }
    }

    renderer.shutdown();
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    bool new_sample = false;
    bool run_validate = false;
    bool enable_overlay = false;
    bool interactive_mode = false;
    std::string scene_in;
    std::string import_tiled_path;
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
        } else if (arg == "--interactive") {
            interactive_mode = true;
        } else if (arg.starts_with("--scene=")) {
            scene_in = std::string(arg.substr(8));
        } else if (arg.starts_with("--import-tiled=")) {
            import_tiled_path = std::string(arg.substr(15));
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
                << "Usage: umbra_editor_cli [--new-sample | --scene=path.uscene | --import-tiled=map.tmj]\n"
                << "                        [--save=build/gothic_cathedral.uscene]\n"
                << "                        [--validate]\n"
                << "                        [--export-json=path.json]\n"
                << "                        [--render-preview=path.ppm]\n"
                << "                        [--overlay]\n"
                << "                        [--interactive]\n"
                << "                        [--backend=auto|vulkan|headless]\n";
            return 0;
        }
    }

    if (!new_sample && scene_in.empty() && import_tiled_path.empty()) {
        new_sample = true;
    }

    umbra::editor::EditorDocument doc;
    bool undo_redo_verified = false;

    if (!import_tiled_path.empty()) {
        const auto imported = umbra::scene::load_tiled_tmj_file(import_tiled_path);
        if (!imported.has_value()) {
            std::cerr << "[ERROR] Failed to import Tiled map '" << import_tiled_path
                      << "': " << imported.error() << '\n';
            return 1;
        }
        doc.reset_scene(*imported);
    } else if (new_sample) {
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

        if (save_path.empty() && !interactive_mode) {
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

    if (interactive_mode) {
        const int rc = run_interactive_editor(doc, save_path);
        if (rc != 0) {
            return rc;
        }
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
    if (!import_tiled_path.empty()) {
        std::cout << "  Imported Tiled : " << import_tiled_path << '\n';
    }
    std::cout << "  Entities       : platforms=" << sc.platforms.size()
              << ", slopes=" << sc.slopes.size()
              << ", pillars=" << sc.pillars.size()
              << ", lights=" << sc.lights.size()
              << ", enemies=" << sc.enemies.size() << '\n';
    if (new_sample && import_tiled_path.empty()) {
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
