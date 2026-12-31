#pragma once

#include "blood_song/GameWorld.hpp"
#include "umbra/art/Art25D.hpp"
#include "umbra/gameplay/SparkParticles.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/navigation/RecastBridge.hpp"
#include "umbra/physics/JoltBridge.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/ui/Localization.hpp"
#include "umbra/ui/Presentation25D.hpp"
#include "umbra/ui/UiSystem.hpp"
#include "umbra/vfx/EffekseerBridge.hpp"

#include <array>
#include <string>
#include <string_view>
#include <unordered_map>

namespace blood_song {

class BloodSongRenderer {
public:
    static constexpr std::uint32_t kMaxSparksPerHit = 40u;

    BloodSongRenderer() = default;

    [[nodiscard]] bool init(const std::string& repo_root);

    void render_frame(
        const GameWorld& world,
        umbra::rhi::RenderScene25D& scene,
        std::uint32_t fb_w,
        std::uint32_t fb_h,
        bool show_touch_controls = true,
        const umbra::input::SemanticInputState& sem = {});

    [[nodiscard]] bool ready() const noexcept { return initialized_; }
    [[nodiscard]] bool has_enemy_atlas() const noexcept { return enemies_atlas_.valid(); }
    [[nodiscard]] const umbra::art::FlipbookAtlas& enemies_atlas() const noexcept { return enemies_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookAtlas& heroes_party_atlas() const noexcept { return heroes_party_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookAtlas& alaric_locomotion_atlas() const noexcept { return alaric_locomotion_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookAtlas& alaric_combat_atlas() const noexcept { return alaric_combat_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookClip* alaric_clip(std::string_view movement) const noexcept;
    [[nodiscard]] const umbra::art::FlipbookPlayer& alaric_player() const noexcept { return alaric_player_; }
    [[nodiscard]] bool has_forest_swamp_parallax() const noexcept { return forest_swamp_layers_[0].valid(); }
    [[nodiscard]] bool has_title_keyart() const noexcept { return title_keyart_.valid(); }
    [[nodiscard]] bool has_crypt_arena() const noexcept { return crypt_arena_.valid(); }
    [[nodiscard]] bool has_forest_arena() const noexcept { return forest_arena_.valid(); }
    [[nodiscard]] bool has_vfx_sheet() const noexcept { return vfx_sheet_.valid(); }
    [[nodiscard]] bool has_alaric_painted_atlas() const noexcept { return alaric_painted_atlas_.valid(); }
    [[nodiscard]] const umbra::art::FlipbookAtlas& alaric_painted_atlas() const noexcept { return alaric_painted_atlas_; }
    [[nodiscard]] const umbra::physics::JoltPropsWorld& debris_world() const noexcept { return debris_world_; }
    [[nodiscard]] const umbra::navigation::RecastArenaNav& arena_nav() const noexcept { return arena_nav_; }
    [[nodiscard]] const umbra::vfx::EffekseerVfxBridge& effekseer_vfx() const noexcept { return effekseer_vfx_; }

private:
    bool initialized_ = false;
    umbra::ui::FontAtlas title_font_{};
    umbra::ui::FontAtlas body_font_{};
    umbra::ui::UiAtlas ui_atlas_{};
    umbra::ui::UiP32Atlas p32_atlas_{};
    umbra::ui::UiP33Atlas p33_atlas_{};
    umbra::art::FlipbookAtlas enemies_atlas_{};
    umbra::art::UvRect uv_galho_{};
    umbra::art::UvRect uv_sapo_{};
    umbra::art::UvRect uv_guardiao_{};
    umbra::art::UvRect uv_nevoa_{};
    umbra::art::UvRect uv_raiz_{};
    umbra::art::UvRect uv_inseto_{};
    umbra::art::UvRect uv_espirito_{};
    umbra::art::UvRect uv_cascudo_{};
    umbra::art::FlipbookAtlas heroes_party_atlas_{};
    std::array<umbra::art::UvRect, 4> uv_party_heroes_{}; // roderick, borin, morgana (no hat), calenor
    umbra::art::FlipbookAtlas alaric_painted_atlas_{};
    umbra::art::UvRect uv_alaric_idle_{};
    umbra::art::UvRect uv_alaric_run_{};
    umbra::art::UvRect uv_alaric_dash_{};
    umbra::art::UvRect uv_alaric_jump_{};
    umbra::art::UvRect uv_alaric_attack_{};
    umbra::art::UvRect uv_alaric_slash_up_{};
    umbra::art::UvRect uv_alaric_slam_{};
    umbra::art::UvRect uv_alaric_hurt_{};
    std::array<umbra::art::FlipbookAtlas, 6> forest_swamp_layers_{};
    umbra::art::FlipbookAtlas title_keyart_{};
    umbra::art::FlipbookAtlas crypt_arena_{};
    umbra::art::FlipbookAtlas forest_arena_{};
    umbra::art::FlipbookAtlas vfx_sheet_{};
    umbra::art::UvRect uv_vfx_slash_{0.0f, 0.0f, 0.5f, 0.5f};
    umbra::art::UvRect uv_vfx_impact_{0.5f, 0.0f, 0.5f, 0.5f};
    umbra::art::UvRect uv_vfx_rune_{0.0f, 0.5f, 0.5f, 0.5f};
    umbra::art::UvRect uv_vfx_spore_{0.5f, 0.5f, 0.5f, 0.5f};
    umbra::art::SlashRibbonTrail slash_ribbon_{};
    umbra::gameplay::SparkParticlePool spark_pool_{256u};
    umbra::physics::JoltPropsWorld debris_world_{};
    umbra::navigation::RecastArenaNav arena_nav_{};
    umbra::vfx::EffekseerVfxBridge effekseer_vfx_{};
    std::uint32_t last_debris_room_ = 0u;
    std::uint32_t last_debris_stage_ = 0u;
    std::uint32_t last_kills_seen_ = 0u;
    umbra::art::FlipbookAtlas alaric_locomotion_atlas_{};
    umbra::art::FlipbookAtlas alaric_combat_atlas_{};
    std::unordered_map<std::string, umbra::art::FlipbookClip> alaric_clips_{};
    umbra::art::FlipbookPlayer alaric_player_{};
    std::string active_alaric_clip_name_{};
    std::uint64_t last_alaric_nonce_ = 0u;
    std::uint64_t last_alaric_sim_tick_ = 0u;
    std::uint32_t last_hits_seen_ = 0u;
    umbra::art::FlipbookAtlas menu_bg_{};
    umbra::ui::LocalizationTable loc_{};
    umbra::ui::UiContext ui_{};
    umbra::ui::ParallaxRig rig_{};
    umbra::ui::PresentationTimelineConfig cfg_{};
    umbra::input::VirtualTouchPad touch_pad_{};
};

} // namespace blood_song
