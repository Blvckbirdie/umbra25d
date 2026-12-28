#pragma once

#include "blood_song/GameWorld.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/ui/Localization.hpp"
#include "umbra/ui/Presentation25D.hpp"
#include "umbra/ui/UiSystem.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

namespace blood_song {

class BloodSongRenderer {
public:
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
    [[nodiscard]] const umbra::art::FlipbookAtlas& alaric_locomotion_atlas() const noexcept { return alaric_locomotion_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookAtlas& alaric_combat_atlas() const noexcept { return alaric_combat_atlas_; }
    [[nodiscard]] const umbra::art::FlipbookClip* alaric_clip(std::string_view movement) const noexcept;
    [[nodiscard]] const umbra::art::FlipbookPlayer& alaric_player() const noexcept { return alaric_player_; }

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
    umbra::art::FlipbookAtlas alaric_locomotion_atlas_{};
    umbra::art::FlipbookAtlas alaric_combat_atlas_{};
    std::unordered_map<std::string, umbra::art::FlipbookClip> alaric_clips_{};
    umbra::art::FlipbookPlayer alaric_player_{};
    std::string active_alaric_clip_name_{};
    std::uint64_t last_alaric_nonce_ = 0u;
    std::uint64_t last_alaric_sim_tick_ = 0u;
    umbra::art::FlipbookAtlas menu_bg_{};
    umbra::ui::LocalizationTable loc_{};
    umbra::ui::UiContext ui_{};
    umbra::ui::ParallaxRig rig_{};
    umbra::ui::PresentationTimelineConfig cfg_{};
    umbra::input::VirtualTouchPad touch_pad_{};
};

} // namespace blood_song
