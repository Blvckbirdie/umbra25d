#pragma once

#include "blood_song/GameWorld.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/ui/Localization.hpp"
#include "umbra/ui/Presentation25D.hpp"
#include "umbra/ui/UiSystem.hpp"

#include <string>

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
        bool show_touch_controls = true);

    [[nodiscard]] bool ready() const noexcept { return initialized_; }
    [[nodiscard]] bool has_enemy_atlas() const noexcept { return enemies_atlas_.valid(); }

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
    umbra::art::FlipbookAtlas menu_bg_{};
    umbra::ui::LocalizationTable loc_{};
    umbra::ui::UiContext ui_{};
    umbra::ui::ParallaxRig rig_{};
    umbra::ui::PresentationTimelineConfig cfg_{};
    umbra::input::VirtualTouchPad touch_pad_{};
};

} // namespace blood_song
