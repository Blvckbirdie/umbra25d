#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/ui/MetaSchemas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace umbra::ui {

/// Editable presentation/animation timing parameters (does not alter combat math).
struct PresentationTimelineConfig {
    float combo_window_sec = 1.6f;     // Canon combo window (never broken by visual polish)
    float hit_stop_sec = 0.10f;        // Impact freeze duration for visual punch
    float aura_pulse_hz = 1.85f;       // Hero flame aura oscillation speed
    float combo_pulse_sec = 0.28f;     // Duration of combo milestone scale pulse
    float threat_pulse_hz = 2.6f;      // Off-screen enemy edge chevron pulse
    float go_pulse_hz = 2.2f;          // GO threshold indicator pulse
    float hero_swap_sec = 0.42f;       // Animated transition when switching hero
    float screen_fade_sec = 0.30f;     // Screen entrance/exit transition
    float floating_dmg_sec = 0.85f;    // Floating damage lifetime
    float slash_ribbon_sec = 0.24f;    // Weapon slash ribbon decay
    float dash_trail_sec = 0.32f;      // Afterimage ghost decay
    float breath_hz = 0.55f;           // Subtle camera/idle breathing speed
    float boss_intro_sec = 1.80f;      // Boss entrance cinematic duration
};

/// Single parallax plane specification inside the 2.5D presentation rig.
struct ParallaxLayerSpec {
    const char* name = "";
    float factor_x = 1.0f;     // Horizontal camera scroll multiplier
    float factor_y = 1.0f;     // Vertical camera/breathing drift multiplier
    float z_layer = 0.0f;      // Draw order (lower = farther behind)
    float haze_alpha = 0.0f;   // Atmospheric perspective wash
    math::Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
};

/// 5-plane 2.5D depth rig (far sky -> mid arches -> near pillars -> playfield -> foreground arch/fog).
struct ParallaxRig {
    std::array<ParallaxLayerSpec, 5> planes{{
        {"far_sky_moon",    0.15f, 0.08f, 0.2f, 0.42f, {0.70f, 0.68f, 0.82f, 1.0f}},
        {"mid_cathedral",   0.42f, 0.22f, 1.0f, 0.28f, {0.62f, 0.56f, 0.68f, 1.0f}},
        {"near_pillars",    0.72f, 0.45f, 2.2f, 0.14f, {0.78f, 0.72f, 0.78f, 1.0f}},
        {"playfield",       1.00f, 1.00f, 3.5f, 0.00f, {1.00f, 1.00f, 1.00f, 1.0f}},
        {"foreground_arch", 1.38f, 1.15f, 6.2f, 0.06f, {0.26f, 0.22f, 0.28f, 0.92f}},
    }};

    /// Returns screen-space horizontal/vertical offset for the given plane index.
    [[nodiscard]] math::Vec2 offset_for(std::size_t plane_idx, float camera_x, float camera_y) const noexcept;

    /// Validates strictly increasing parallax factors and z_layer ordering across all 5 planes.
    [[nodiscard]] bool is_strictly_ordered() const noexcept;
};

/// Projected ground shadow state that tracks jump/dash height beneath characters.
struct GroundShadowState {
    float width_px = 180.0f;
    float height_px = 38.0f;
    float alpha = 0.78f;

    [[nodiscard]] static GroundShadowState compute(
        float height_above_ground_m,
        float base_width_px = 180.0f,
        float base_height_px = 38.0f,
        float base_alpha = 0.78f) noexcept;
};

/// Floating damage number (normal vs Crit) emitted during impacts.
struct FloatingDamageEntry {
    std::int32_t amount = 0;
    bool is_crit = false;
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    float age_sec = 0.0f;
    float duration_sec = 0.85f;

    [[nodiscard]] bool alive() const noexcept { return age_sec >= 0.0f && age_sec < duration_sec; }
    [[nodiscard]] float progress() const noexcept {
        return std::clamp(duration_sec > 0.0f ? (age_sec / duration_sec) : 1.0f, 0.0f, 1.0f);
    }
    [[nodiscard]] math::Vec2 screen_pos() const noexcept;
    [[nodiscard]] float scale() const noexcept;
    [[nodiscard]] float alpha() const noexcept;
};

/// Pulsing off-screen enemy indicator anchored to the left or right viewport edge.
struct OffscreenThreatIndicator {
    bool on_right_edge = true;
    float norm_y = 0.56f;  // 0..1 vertical height
    float urgency = 1.0f;  // 0..1 closeness/priority

    [[nodiscard]] float pulse_scale(float time_sec, float pulse_hz = 2.6f) const noexcept;
    [[nodiscard]] float pulse_alpha(float time_sec, float pulse_hz = 2.6f) const noexcept;
};

/// Animated transition state when switching selected heroes.
struct HeroSwapTransition {
    HeroId from_hero = HeroId::Alaric;
    HeroId to_hero = HeroId::Alaric;
    float elapsed_sec = 0.42f;
    float duration_sec = 0.42f;

    void trigger(HeroId next_hero, float dur_sec = 0.42f) noexcept;
    void tick(float dt_sec) noexcept;
    [[nodiscard]] float t() const noexcept {
        return std::clamp(duration_sec > 0.0f ? (elapsed_sec / duration_sec) : 1.0f, 0.0f, 1.0f);
    }
    [[nodiscard]] float eased_t() const noexcept;
    [[nodiscard]] float aura_bloom() const noexcept;
    [[nodiscard]] bool active() const noexcept { return elapsed_sec < duration_sec; }
};

/// Dash afterimage ghost state (alpha + horizontal offset along dash vector).
struct DashTrailSample {
    float x = 0.0f;
    float y = 0.0f;
    float alpha = 0.45f;
    float scale = 1.0f;
};

struct DashTrailState {
    float facing_dir = 1.0f;
    float trail_length_px = 140.0f;
    std::uint8_t ghost_count = 3u;

    [[nodiscard]] std::array<DashTrailSample, 3> compute_samples(
        float hero_x,
        float hero_y,
        float dash_intensity) const noexcept;
};

/// Helper returning pulsing scale multiplier for combo milestones (10/25/50/100).
[[nodiscard]] float combo_milestone_pulse(
    std::uint32_t combo_count,
    float time_sec,
    float pulse_speed = 4.2f) noexcept;

} // namespace umbra::ui
