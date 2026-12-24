#pragma once

#include "umbra/editor/EditorDocument.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <span>

namespace umbra::editor {

struct EditorOverlayConfig {
    bool show_grid = true;
    bool show_gizmos = true;
    bool show_inspector = true;
    bool show_patrol_ranges = true;
    float viewport_world_height = 10.0f;
};

/// Overlay visual isolado do Editor 2.5D do Umbra25D (zero dependências externas).
/// Compõe grade espacial, gizmos interativos, barra superior e painel Inspector
/// diretamente sobre o framebuffer RGB8 (Vulkan 1.3 ou SoftwareRefBackend).
class EditorOverlay {
public:
    /// Desenha o HUD e os gizmos do editor diretamente sobre o framebuffer RGB8 (row-major, 3 bytes/pixel).
    static void composite_rgb8(
        std::span<uint8_t> rgb8,
        uint32_t width,
        uint32_t height,
        const EditorDocument& doc,
        umbra::math::Vec2 camera_pos,
        const EditorOverlayConfig& cfg = {},
        float time_sec = 0.0f);

    /// Rasteriza o HUD e os gizmos do editor em um buffer RGBA8 transparente (alpha=0 onde não há UI/gizmo),
    /// pronto para upload direto como custom_rgba8_overlay no Passe 5 vk_hud do VulkanWindowRenderer.
    static void rasterize_rgba8(
        std::span<uint8_t> rgba8,
        uint32_t width,
        uint32_t height,
        const EditorDocument& doc,
        umbra::math::Vec2 camera_pos,
        const EditorOverlayConfig& cfg = {},
        float time_sec = 0.0f);

    /// Processa atalhos de teclado ASCII do editor:
    ///   'z' = Undo, 'y' = Redo, 'g' = Toggle grid snap,
    ///   '[' / ']' = Ciclar seleção, 'a'/'d'/'w'/'s' = Mover seleção com snap.
    /// Retorna true se o atalho foi reconhecido e aplicado ao documento.
    [[nodiscard]] static bool handle_shortcut(EditorDocument& doc, char key_ascii);

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
    /// Gancho de integração direta com Dear ImGui Docking quando compilado com UMBRA_HAS_IMGUI=1.
    /// Permite acoplar DockSpace, Viewport offscreen, Hierarchy, Inspector ECS/SoTN e LookDev Rig
    /// sem vazar dependências de UI para o runtime final (UMBRA_WITH_EDITOR=OFF).
    static void draw_imgui_panels(EditorDocument& doc, EditorOverlayConfig& cfg);
#endif
};

} // namespace umbra::editor
