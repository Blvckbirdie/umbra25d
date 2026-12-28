#pragma once

#include "umbra/editor/EditorDocument.hpp"
#include "umbra/editor/EditorOverlay.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::editor {

enum class EditorTool : uint8_t {
    SelectMove = 0,
    AddPlatform = 1,
    AddOneWay = 2,
    AddLight = 3,
    AddEnemy = 4,
    Pan = 5
};

enum class EditorActionId : uint8_t {
    None = 0,
    NewScene,
    SaveScene,
    LoadScene,
    Undo,
    Redo,
    ToggleSnap,
    ToggleGrid,
    TogglePlay,
    AddPlatform,
    AddOneWay,
    AddLight,
    AddEnemy,
    Duplicate,
    Delete,
    ZoomIn,
    ZoomOut,
    ResetCamera
};

struct EditorButtonRect {
    EditorActionId action = EditorActionId::None;
    int32_t x0 = 0;
    int32_t y0 = 0;
    int32_t x1 = 0;
    int32_t y1 = 0;
    const char* label = "";
};

struct HierarchyRow {
    Selection selection{};
    int32_t y0 = 0;
    int32_t y1 = 0;
    std::string label{};
};

/// Sessão interativa do Editor Visual Umbra25D (zero dependências externas).
/// Fornece: Toolbar clicável, painel Hierarchy (esquerda), Viewport 2.5D com
/// picking/drag gizmo em transação única de Undo, painel Inspector (direita via
/// EditorOverlay), zoom/pan de câmera, Play-in-Editor 120 Hz e Save/Load .uscene.
class EditorApp {
public:
    static constexpr int32_t kToolbarHeight = 28;
    static constexpr int32_t kHierarchyWidth = 196;
    static constexpr int32_t kInspectorWidth = 236;
    static constexpr int32_t kStatusBarHeight = 22;

    explicit EditorApp(
        EditorDocument doc = EditorDocument::make_gothic_cathedral_sample(),
        std::string scene_path = "assets/scenes/gothic_cathedral.uscene");

    // --- Acesso ---
    [[nodiscard]] EditorDocument& document() noexcept { return doc_; }
    [[nodiscard]] const EditorDocument& document() const noexcept { return doc_; }
    [[nodiscard]] EditorOverlayConfig& overlay_config() noexcept { return overlay_cfg_; }
    [[nodiscard]] const EditorOverlayConfig& overlay_config() const noexcept { return overlay_cfg_; }
    [[nodiscard]] const std::string& scene_path() const noexcept { return scene_path_; }
    void set_scene_path(std::string path) { scene_path_ = std::move(path); }

    [[nodiscard]] math::Vec2 camera_pos() const noexcept { return camera_pos_; }
    void set_camera_pos(math::Vec2 pos) noexcept { camera_pos_ = pos; }
    [[nodiscard]] float viewport_world_height() const noexcept { return overlay_cfg_.viewport_world_height; }
    void set_viewport_world_height(float h) noexcept;

    [[nodiscard]] EditorTool tool() const noexcept { return tool_; }
    void set_tool(EditorTool t) noexcept { tool_ = t; }
    [[nodiscard]] bool is_playing() const noexcept { return playing_; }
    [[nodiscard]] bool is_dragging_gizmo() const noexcept { return dragging_gizmo_; }
    [[nodiscard]] std::string_view status_message() const noexcept { return status_message_; }

    [[nodiscard]] const physics::CharacterState2D& play_hero_state() const noexcept { return play_hero_; }

    // --- Projeção Viewport <-> Mundo (coincide com EditorOverlay) ---
    [[nodiscard]] math::Vec2 screen_to_world(
        float px,
        float py,
        uint32_t width,
        uint32_t height) const noexcept;

    [[nodiscard]] math::Vec2 world_to_screen(
        math::Vec2 wp,
        uint32_t width,
        uint32_t height) const noexcept;

    // --- Layout clicável ---
    [[nodiscard]] std::vector<EditorButtonRect> layout_toolbar(uint32_t width) const;
    [[nodiscard]] std::vector<HierarchyRow> layout_hierarchy(uint32_t height) const;

    // --- Ações ---
    bool execute_action(EditorActionId action);
    void set_playing(bool play);

    // --- Eventos de entrada unificados (GLFW ou headless script/tests) ---
    bool on_pointer_down(float px, float py, int button, uint32_t width, uint32_t height);
    bool on_pointer_move(float px, float py, uint32_t width, uint32_t height);
    bool on_pointer_up(int button);
    void on_wheel(float delta_y);
    bool on_key(char key_ascii, bool ctrl_held = false);
    void cancel_active_drag();

    // --- Simulação (Play-in-Editor 120 Hz) ---
    void step_simulation(float dt, const physics::CharacterInput& input = {});

    // --- Renderização composta RGB8 (renderiza cena + overlay + toolbar + hierarchy + statusbar) ---
    void render_to_rgb8(
        rhi::IRenderBackend& backend,
        std::span<uint8_t> out_rgb8,
        uint32_t width,
        uint32_t height,
        float time_sec = 0.0f);

    /// Desenha somente os painéis chrome do editor (toolbar, hierarchy, statusbar, cursor Play)
    /// sobre um buffer RGB8 já renderizado com EditorOverlay.
    void composite_chrome_rgb8(
        std::span<uint8_t> rgb8,
        uint32_t width,
        uint32_t height) const;

private:
    [[nodiscard]] bool is_in_viewport(float px, float py, uint32_t width, uint32_t height) const noexcept;

    EditorDocument doc_{};
    EditorOverlayConfig overlay_cfg_{};
    std::string scene_path_{};
    std::string status_message_{"Ready"};

    math::Vec2 camera_pos_{0.0f, -0.3f};
    EditorTool tool_ = EditorTool::SelectMove;

    bool dragging_gizmo_ = false;
    bool panning_ = false;
    math::Vec2 drag_last_px_{};
    math::Vec2 drag_start_cam_{};
    math::Vec2 drag_offset_world_{};

    // Play-in-Editor (não muta a cena autorada)
    bool playing_ = false;
    physics::PhysicsWorld2D play_world_{};
    physics::CharacterState2D play_hero_{};
    float sim_accum_ = 0.0f;

    // Cache leve de sprites placeholder 2.5D para preview sem assets externos
    art::MultiLayerSprite25D placeholder_pillar_{};
    art::MultiLayerSprite25D placeholder_stalker_{};
    art::MultiLayerSprite25D placeholder_warden_{};
};

} // namespace umbra::editor
