#include "umbra/editor/EditorApp.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
#include <imgui.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool write_ppm(const std::string& path, const std::vector<uint8_t>& rgb8, uint32_t w, uint32_t h) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "P6\n" << w << ' ' << h << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb8.data()), static_cast<std::streamsize>(rgb8.size()));
    return out.good();
}

} // namespace

int main(int argc, char** argv) {
    std::string scene_path = "assets/scenes/gothic_cathedral.uscene";
    std::string out_path;
    bool headless = false;
    bool imgui_panels = false;
    uint32_t width = 1280u;
    uint32_t height = 720u;
    int frames = 1;
    auto backend_kind = umbra::rhi::BackendKind::Auto;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg.starts_with("--scene=")) {
            scene_path = std::string{arg.substr(8)};
        } else if (arg.starts_with("--out=")) {
            out_path = std::string{arg.substr(6)};
        } else if (arg == "--headless") {
            headless = true;
        } else if (arg == "--imgui-panels") {
            imgui_panels = true;
        } else if (arg.starts_with("--frames=")) {
            frames = std::max(1, std::stoi(std::string{arg.substr(9)}));
        } else if (arg == "--backend=headless") {
            backend_kind = umbra::rhi::BackendKind::Headless;
        } else if (arg == "--backend=vulkan") {
            backend_kind = umbra::rhi::BackendKind::Vulkan;
        } else if (arg == "--help" || arg == "-h") {
            std::puts("umbra_editor_gui [--scene=PATH] [--headless] [--imgui-panels] [--frames=N] [--out=FILE.ppm] [--backend=vulkan|headless]");
            return 0;
        }
    }

    umbra::editor::EditorApp app{umbra::editor::EditorDocument::make_gothic_cathedral_sample(), scene_path};
    (void)app.document().load_from_file(scene_path);

    auto backend = umbra::rhi::create_backend(backend_kind, width, height);
    if (!backend) {
        std::fputs("umbra_editor_gui: failed to initialize render backend\n", stderr);
        return 1;
    }

    std::vector<uint8_t> fb(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u, 0u);

    if (headless || !umbra::platform::has_desktop_display()) {
        int imgui_vtx = 0;
#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
        if (imgui_panels) {
            ImGuiContext* ctx = ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
            io.DeltaTime = 1.0f / 60.0f;
#ifdef IMGUI_HAS_DOCK
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif
            unsigned char* tex_px = nullptr;
            int tw = 0, th = 0;
            io.Fonts->GetTexDataAsRGBA32(&tex_px, &tw, &th);
#if defined(IMGUI_VERSION_NUM) && IMGUI_VERSION_NUM >= 19190
            io.Fonts->SetTexID(static_cast<ImTextureID>(1u));
#else
            io.Fonts->SetTexID(reinterpret_cast<ImTextureID>(uintptr_t{1}));
#endif
            umbra::editor::EditorToolPanelsState panels{};
            umbra::audio::AudioMixerGraph mixer{};
            panels.sync_from_mixer(mixer);
            for (int f = 0; f < std::max(frames, 2); ++f) {
                ImGui::NewFrame();
                umbra::editor::EditorOverlay::draw_imgui_panels(app.document(), app.overlay_config(), &panels);
                ImGui::Render();
            }
            panels.apply_to_mixer(mixer);
            imgui_vtx = ImGui::GetDrawData()->TotalVtxCount;
            ImGui::DestroyContext(ctx);
        }
#else
        (void)imgui_panels;
#endif
        for (int f = 0; f < frames; ++f) {
            app.render_to_rgb8(*backend, fb, width, height, static_cast<float>(f) / 60.0f);
        }
        if (!out_path.empty()) {
            if (!write_ppm(out_path, fb, width, height)) {
                std::fprintf(stderr, "umbra_editor_gui: failed to write %s\n", out_path.c_str());
                return 1;
            }
        }
        std::printf("umbra_editor_gui headless OK (%ux%u, backend=%.*s, frames=%d, imgui_vtx=%d)\n",
                    width, height,
                    static_cast<int>(backend->backend_name().size()), backend->backend_name().data(),
                    frames, imgui_vtx);
        return 0;
    }

    umbra::platform::WindowDesc desc{};
    desc.width = width;
    desc.height = height;
    desc.title = "Umbra25D Visual Editor";
    auto win = umbra::platform::create_window(desc, false);
    bool prev_left = false;
    int f = 0;
    while (win && !win->should_close()) {
        win->poll_events();
        const auto inp = win->sample_input();
        if (inp.quit_requested) break;
        if (inp.save_pressed) (void)app.execute_action(umbra::editor::EditorActionId::SaveScene);
        if (inp.toggle_pause_pressed) (void)app.execute_action(umbra::editor::EditorActionId::TogglePlay);
        if (inp.mouse_left_pressed) {
            (void)app.on_pointer_down(inp.mouse_x, inp.mouse_y, 0, width, height);
        } else if (inp.mouse_left_held && prev_left) {
            (void)app.on_pointer_move(inp.mouse_x, inp.mouse_y, width, height);
        } else if (!inp.mouse_left_held && prev_left) {
            (void)app.on_pointer_up(0);
        }
        prev_left = inp.mouse_left_held;
        app.step_simulation(1.0f / 60.0f, inp.character);
        app.render_to_rgb8(*backend, fb, width, height, static_cast<float>(f++) / 60.0f);
        if (!out_path.empty() && f == 1) {
            (void)write_ppm(out_path, fb, width, height);
        }
        if (frames > 0 && f >= frames && !out_path.empty()) break;
    }
    return 0;
}
