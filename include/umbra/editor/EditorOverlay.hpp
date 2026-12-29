#pragma once

#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/editor/EditorDocument.hpp"
#include "umbra/math/Math.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace umbra::editor {

struct EditorOverlayConfig {
    bool show_grid = true;
    bool show_gizmos = true;
    bool show_inspector = true;
    bool show_patrol_ranges = true;
    float viewport_world_height = 10.0f;
};

/// Estado editável dos painéis de Animation Timeline e Audio Mixer/Reverb no Editor ImGui.
struct EditorToolPanelsState {
    // Timeline de animação 2D
    std::string clip_name{"idle"};
    bool anim_playing = false;
    bool anim_loop = true;
    float anim_fps = 24.0f;
    float anim_duration_sec = 1.2f;
    float anim_playhead_sec = 0.0f;
    std::vector<float> keyframe_times{0.0f, 0.25f, 0.50f, 0.85f, 1.10f};
    int32_t selected_keyframe = 0;

    // Mixer de áudio & Reverb (espelha umbra::audio::AudioMixerGraph)
    std::array<float, 6> bus_gain{1.0f, 0.80f, 1.0f, 0.70f, 0.85f, 1.0f};
    std::array<float, 6> bus_reverb_send{0.0f, 0.10f, 0.25f, 0.35f, 0.0f, 0.15f};
    std::array<bool, 6> bus_mute{false, false, false, false, false, false};
    std::array<bool, 6> bus_solo{false, false, false, false, false, false};
    std::array<float, 6> bus_peak{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int32_t reverb_preset_idx = static_cast<int32_t>(audio::ReverbPreset::Cathedral);
    audio::ReverbParams reverb_params = audio::ReverbParams::from_preset(audio::ReverbPreset::Cathedral);

    void sync_from_mixer(const audio::AudioMixerGraph& mixer) noexcept;
    void apply_to_mixer(audio::AudioMixerGraph& mixer) const noexcept;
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
    /// Inclui DockSpace, Toolbar, Hierarchy, Inspector, LookDev Rig, Animation Timeline e Audio Mixer/Reverb.
    static void draw_imgui_panels(
        EditorDocument& doc,
        EditorOverlayConfig& cfg,
        EditorToolPanelsState* panels = nullptr);
#endif
};

} // namespace umbra::editor
