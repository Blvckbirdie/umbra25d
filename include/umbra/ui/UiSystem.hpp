#pragma once

#include "umbra/art/Flipbook.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/ui/Localization.hpp"
#include "umbra/ui/MetaSchemas.hpp"
#include "umbra/ui/Presentation25D.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace umbra::ui {

inline constexpr float kUiBaseWidth = 1920.0f;
inline constexpr float kUiBaseHeight = 1080.0f;
inline constexpr float kUiSafeMarginPx = 48.0f;
inline constexpr float kUiMinTextPx1080p = 20.0f;

struct UiViewport {
    float screen_w = 1920.0f;
    float screen_h = 1080.0f;
    float logical_w = 1920.0f;
    float logical_h = 1080.0f;
    float safe_margin_x = kUiSafeMarginPx;
    float safe_margin_y = kUiSafeMarginPx;
    bool is_portrait = false;

    /// Computes responsive logical canvas preserving 1080p vertical reference on 16:9, ~19.5:9, and portrait.
    [[nodiscard]] static UiViewport compute(std::uint32_t fb_w, std::uint32_t fb_h) noexcept;

    [[nodiscard]] input::LogicalRect safe_bounds() const noexcept {
        return {
            safe_margin_x,
            safe_margin_y,
            std::max(0.0f, logical_w - 2.0f * safe_margin_x),
            std::max(0.0f, logical_h - 2.0f * safe_margin_y)
        };
    }
};

enum class ButtonVisualState : std::uint8_t {
    Normal = 0u,
    Focus = 1u,
    Pressed = 2u,
    Disabled = 3u
};

struct UiAtlas {
    art::FlipbookAtlas atlas{};
    art::UvRect uv_white{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_panel{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_button{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_button_normal{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_button_focus{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_button_pressed{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_button_disabled{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_bar_fill{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_bar_frame{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_touch_circle{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_potion_icon{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_portrait{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_slot1{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_slot2{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_slot3{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_slot4{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_lock_icon{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_coin_icon{0.0f, 0.0f, 1.0f, 1.0f};
    art::UvRect uv_rune_icon{0.0f, 0.0f, 1.0f, 1.0f};
    bool has_button_states = false;
    bool has_slot_icons = false;

    [[nodiscard]] std::expected<void, std::string> load_from_files(
        const std::string& png_path,
        const std::string& json_path);

    [[nodiscard]] bool valid() const noexcept { return atlas.valid(); }
    [[nodiscard]] art::UvRect slot_uv(std::size_t idx) const noexcept {
        switch (idx) {
            case 0u: return uv_slot1;
            case 1u: return uv_slot2;
            case 2u: return uv_slot3;
            default: return uv_slot4;
        }
    }
};

struct PanelStyle {
    math::Vec4 tint{1.0f, 1.0f, 1.0f, 0.92f};
    math::Vec4 accent_color{0.90f, 0.18f, 0.24f, 1.0f}; // hero aura accent
    bool draw_border = true;
};

struct SliceHudData {
    float hp = 100.0f;
    float max_hp = 100.0f;
    float aura = 60.0f;
    float max_aura = 100.0f;
    std::uint32_t combo_count = 0u;
    std::uint32_t potions = 3u;
    std::array<float, 4> slot_cooldown_ratio{0.0f, 0.0f, 0.0f, 0.0f}; // 0=ready, 1=full cooldown
    std::array<bool, 4> slot_unlocked{true, true, true, true};
    bool boss_active = false;
    std::string_view boss_name_key = "chefe.guardiao_floresta";
    float boss_hp = 850.0f;
    float boss_max_hp = 850.0f;
    std::uint8_t boss_phase = 1u;
    math::Vec4 hero_aura_color{0.90f, 0.18f, 0.24f, 1.0f};
};

class UiContext {
public:
    UiContext() = default;

    void set_fonts(const FontAtlas* title_font, const FontAtlas* body_font) noexcept {
        title_font_ = title_font;
        body_font_ = body_font;
    }
    void set_ui_atlas(const UiAtlas* ui_atlas) noexcept { ui_atlas_ = ui_atlas; }
    void set_p32_atlas(const struct UiP32Atlas* p32_atlas) noexcept { p32_atlas_ = p32_atlas; }
    void set_p33_atlas(const struct UiP33Atlas* p33_atlas) noexcept { p33_atlas_ = p33_atlas; }
    void set_menu_backdrop(const art::FlipbookAtlas* bg) noexcept { menu_bg_ = bg; }
    void set_localization(LocalizationTable* loc) noexcept { loc_ = loc; }

    void begin_frame(
        rhi::RenderScene25D& scene,
        const UiViewport& viewport,
        const input::SemanticInputState& sem_input,
        bool pointer_present = false,
        float pointer_logical_x = 0.0f,
        float pointer_logical_y = 0.0f,
        bool pointer_pressed = false) noexcept;

    void end_frame() noexcept;

    [[nodiscard]] int focused_index() const noexcept { return focus_index_; }
    void set_focused_index(int idx) noexcept { focus_index_ = idx; }
    [[nodiscard]] int item_count() const noexcept { return current_item_index_; }

    void draw_menu_backdrop(float dim_alpha = 0.34f);
    void panel(const input::LogicalRect& rect, const PanelStyle& style = {}, float z_layer = 8.0f);
    void solid_rect(const input::LogicalRect& rect, const math::Vec4& color, float z_layer = 8.2f);
    void icon(const input::LogicalRect& rect, const art::UvRect& uv, const math::Vec4& tint = {1.0f, 1.0f, 1.0f, 1.0f}, float z_layer = 8.6f);
    void label(
        math::Vec2 pos,
        std::string_view key,
        const TextStyle& style,
        TextAlign align = TextAlign::Left,
        float max_width_px = 0.0f,
        float z_layer = 9.0f);
    void label_raw(
        math::Vec2 pos,
        std::string_view utf8_text,
        const TextStyle& style,
        TextAlign align = TextAlign::Left,
        float max_width_px = 0.0f,
        float z_layer = 9.0f);

    /// Focusable button driven by keyboard/gamepad (MoveUp/MoveDown/Confirm) AND simulated touch/pointer.
    [[nodiscard]] bool button(
        const input::LogicalRect& rect,
        std::string_view label_key,
        const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});

    /// Button with explicit visual state (Normal / Focus / Pressed / Disabled) for art-review & disabled items.
    [[nodiscard]] bool button_ex(
        const input::LogicalRect& rect,
        std::string_view label_key,
        ButtonVisualState state_override,
        const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f},
        bool use_override = false);

    /// High-level slice screens built strictly from the immediate-mode primitives above (APPROVED — untouched).
    [[nodiscard]] int draw_title_menu(const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_pause_menu(const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_options_menu(const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_skill_prep_screen(int selected_slot = 0, const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_shop_screen(std::uint32_t coins = 1250u, const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_death_screen(const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    [[nodiscard]] int draw_victory_screen(const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    bool draw_dialogue_box(
        std::string_view speaker_key,
        std::string_view text_key,
        bool has_portrait = true,
        const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    void draw_landscape_warning();
    void draw_slice_hud(
        const SliceHudData& hud,
        const input::VirtualTouchPad* touch_pad = nullptr,
        bool force_show_touch = false);

    /// Prompt 3.2 — Refined Combat HUD (no center skill icons, realistic blood bar + selectable circular
    /// profile portrait, analog virtual joystick, boxless golden serif combo, stage timer, enemy bars, GO arrow).
    void draw_combat_hud_p32(
        const SliceHudData& hud,
        const input::VirtualTouchPad* touch_pad,
        bool force_show_touch,
        std::uint8_t profile_portrait_id,
        std::uint32_t player_level,
        std::uint32_t stage_number,
        float elapsed_sec,
        std::uint32_t room_idx,
        std::uint32_t room_total,
        bool go_indicator_visible,
        bool boss_cinematic_active,
        const StageBannerState* stage_banner,
        std::span<const std::array<float, 3>> enemy_bars_norm); // {logical_x, logical_y, hp_ratio}

    /// Prompt 3.2 — Structural Visual Screens for the 6 New Author Proposals ([A DETALHAR] test data only).
    void draw_hero_select_screen(HeroId selected_hero);
    void draw_equipment_screen(HeroId hero, const Loadout6& loadout, const WalletState& wallet);
    void draw_mystic_shop_screen(const WalletState& wallet);
    void draw_pvp_arena_screen(HeroId left_hero = HeroId::Alaric, HeroId right_hero = HeroId::Roderick);
    void draw_runes_orbit_screen(const RuneTreeState& tree, const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    void draw_room_threshold_arch(float logical_x, bool go_active, const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});

    /// Prompt 3.3 — 2.5D Depth, Animated FX, Hollow Portrait Ring & 5 Dedicated Hero Portraits.
    void draw_parallax_gothic_stage(
        float camera_x,
        float camera_y,
        float time_sec,
        const ParallaxRig& rig = {},
        const math::Vec4& key_light = {0.86f, 0.22f, 0.28f, 1.0f});
    void draw_hero_actor_25d(
        HeroId hero,
        float feet_x,
        float feet_y,
        float height_above_ground_m,
        float scale_px,
        float time_sec,
        bool draw_slash = false,
        float slash_progress = 0.0f,
        bool draw_dash_trail = false,
        float dash_intensity = 0.0f,
        float facing_dir = 1.0f,
        float z_layer = 4.2f);
    void draw_combat_hud_p33(
        const SliceHudData& hud,
        const input::VirtualTouchPad* touch_pad,
        bool force_show_touch,
        std::uint8_t profile_portrait_id,
        std::uint32_t player_level,
        std::uint32_t stage_number,
        float elapsed_sec,
        std::uint32_t room_idx,
        std::uint32_t room_total,
        bool go_indicator_visible,
        bool boss_cinematic_active,
        const StageBannerState* stage_banner,
        std::span<const std::array<float, 3>> enemy_bars_norm,
        std::span<const FloatingDamageEntry> floating_damages = {},
        std::span<const OffscreenThreatIndicator> offscreen_threats = {},
        std::span<const std::uint8_t> active_buffs = {},
        float time_sec = 0.0f,
        const PresentationTimelineConfig& cfg = {});
    void draw_painted_threshold_arch(
        float logical_x,
        float ground_y,
        float arch_scale,
        bool go_active,
        float time_sec,
        const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f},
        float z_layer = 6.2f);
    void draw_hero_select_p33(
        const HeroSwapTransition& swap,
        float time_sec,
        const ParallaxRig& rig = {});
    void draw_runes_orbit_p33(
        const RuneTreeState& tree,
        float time_sec,
        const math::Vec4& accent = {0.90f, 0.18f, 0.24f, 1.0f});
    void draw_pvp_arena_p33(
        HeroId left_hero,
        HeroId right_hero,
        float time_sec,
        const ParallaxRig& rig = {});

private:
    void emit_ui_quad(
        const input::LogicalRect& rect,
        const art::UvRect& uv,
        const math::Vec4& tint,
        float z_layer);
    void emit_p32_quad(
        const input::LogicalRect& rect,
        const art::UvRect& uv,
        const math::Vec4& tint,
        float z_layer);
    void emit_p33_quad(
        const input::LogicalRect& rect,
        const art::UvRect& uv,
        const math::Vec4& tint,
        float z_layer);
    void draw_wallet_bar(const WalletState& wallet, const input::LogicalRect& anchor_panel);

    [[nodiscard]] const FontAtlas* font_for(FontId id) const noexcept {
        return (id == FontId::TitleGothic && title_font_ != nullptr) ? title_font_ : body_font_;
    }

    rhi::RenderScene25D* scene_ = nullptr;
    const FontAtlas* title_font_ = nullptr;
    const FontAtlas* body_font_ = nullptr;
    const UiAtlas* ui_atlas_ = nullptr;
    const struct UiP32Atlas* p32_atlas_ = nullptr;
    const struct UiP33Atlas* p33_atlas_ = nullptr;
    const art::FlipbookAtlas* menu_bg_ = nullptr;
    LocalizationTable* loc_ = nullptr;
    UiViewport vp_{};
    input::SemanticInputState input_{};
    bool pointer_present_ = false;
    float pointer_x_ = 0.0f;
    float pointer_y_ = 0.0f;
    bool pointer_pressed_ = false;

    int focus_index_ = 0;
    int current_item_index_ = 0;
    int last_frame_item_count_ = 0;
};

struct UiP32Atlas {
    art::FlipbookAtlas atlas{};
    art::UvRect uv_hero_alaric{};
    art::UvRect uv_hero_roderick{};
    art::UvRect uv_portrait_alaric{};
    art::UvRect uv_portrait_roderick{};
    art::UvRect uv_joy_base{};
    art::UvRect uv_joy_knob{};
    art::UvRect uv_go_arrow{};
    art::UvRect uv_bar_blood{};
    std::array<art::UvRect, 6> uv_equip{}; // Helmet, Chest, Boots, Ring, Necklace, Weapon
    art::UvRect uv_white{};

    [[nodiscard]] std::expected<void, std::string> load_from_files(
        const std::string& png_path,
        const std::string& json_path);
    [[nodiscard]] bool valid() const noexcept { return atlas.valid(); }
    [[nodiscard]] art::UvRect portrait_for(std::uint8_t profile_id) const noexcept {
        return (profile_id == 1u) ? uv_portrait_roderick : uv_portrait_alaric;
    }
};

struct UiP33Atlas {
    art::FlipbookAtlas atlas{};
    art::UvRect uv_portrait_morgana{};
    art::UvRect uv_portrait_calenor{};
    art::UvRect uv_portrait_borin{};
    art::UvRect uv_threshold_arch{};
    art::UvRect uv_portrait_ring_hollow{};
    art::UvRect uv_aura_flame{};
    art::UvRect uv_slash_ribbon{};
    art::UvRect uv_ground_shadow{};
    art::UvRect uv_buff_atk{};
    art::UvRect uv_buff_def{};
    art::UvRect uv_buff_spd{};
    art::UvRect uv_threat_arrow{};
    art::UvRect uv_white{};

    [[nodiscard]] std::expected<void, std::string> load_from_files(
        const std::string& png_path,
        const std::string& json_path);
    [[nodiscard]] bool valid() const noexcept { return atlas.valid(); }
    [[nodiscard]] art::UvRect buff_uv(std::uint8_t buff_id) const noexcept {
        switch (buff_id) {
            case 0u: return uv_buff_atk;
            case 1u: return uv_buff_def;
            default: return uv_buff_spd;
        }
    }
    /// Returns dedicated circular portrait UV for all 5 heroes (never reuses Alaric as fallback).
    [[nodiscard]] bool dedicated_portrait_for(
        std::uint8_t hero_idx,
        const UiP32Atlas* p32,
        const art::FlipbookAtlas*& out_atlas,
        art::UvRect& out_uv) const noexcept;
};

} // namespace umbra::ui
