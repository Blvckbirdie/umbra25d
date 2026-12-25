#include "umbra/ui/Presentation25D.hpp"

#include <numbers>

namespace umbra::ui {

math::Vec2 ParallaxRig::offset_for(std::size_t plane_idx, float camera_x, float camera_y) const noexcept {
    if (plane_idx >= planes.size()) {
        return {0.0f, 0.0f};
    }
    const auto& p = planes[plane_idx];
    return {-camera_x * p.factor_x, -camera_y * p.factor_y};
}

bool ParallaxRig::is_strictly_ordered() const noexcept {
    for (std::size_t i = 1; i < planes.size(); ++i) {
        if (planes[i].factor_x <= planes[i - 1].factor_x) {
            return false;
        }
        if (planes[i].z_layer <= planes[i - 1].z_layer) {
            return false;
        }
    }
    return true;
}

GroundShadowState GroundShadowState::compute(
    float height_above_ground_m,
    float base_width_px,
    float base_height_px,
    float base_alpha) noexcept {
    const float h = std::max(0.0f, height_above_ground_m);
    const float scale = 1.0f / (1.0f + h * 0.42f);
    const float a_scale = std::clamp(1.0f - h * 0.24f, 0.18f, 1.0f);
    return GroundShadowState{
        base_width_px * std::max(0.32f, scale),
        base_height_px * std::max(0.35f, scale),
        std::clamp(base_alpha * a_scale, 0.10f, 1.0f),
    };
}

math::Vec2 FloatingDamageEntry::screen_pos() const noexcept {
    const float p = progress();
    const float ease_out = 1.0f - (1.0f - p) * (1.0f - p);
    const float rise = is_crit ? 118.0f : 78.0f;
    const float drift_x = is_crit ? (std::sin(p * std::numbers::pi_v<float> * 2.0f) * 8.0f) : 0.0f;
    return {origin_x + drift_x, origin_y - rise * ease_out};
}

float FloatingDamageEntry::scale() const noexcept {
    const float p = progress();
    const float base = is_crit ? 1.55f : 1.00f;
    // Snappy pop-in during the first 18% of lifetime
    if (p < 0.18f) {
        const float u = p / 0.18f;
        return base * (0.65f + 0.65f * std::sin(u * std::numbers::pi_v<float> * 0.5f));
    }
    return base * (1.30f - 0.30f * std::min(1.0f, (p - 0.18f) / 0.25f));
}

float FloatingDamageEntry::alpha() const noexcept {
    const float p = progress();
    if (p < 0.60f) {
        return 1.0f;
    }
    return std::clamp(1.0f - (p - 0.60f) / 0.40f, 0.0f, 1.0f);
}

float OffscreenThreatIndicator::pulse_scale(float time_sec, float pulse_hz) const noexcept {
    const float s = 0.5f + 0.5f * std::sin(time_sec * pulse_hz * 2.0f * std::numbers::pi_v<float>);
    return 0.90f + (0.24f + 0.12f * std::clamp(urgency, 0.0f, 1.0f)) * s;
}

float OffscreenThreatIndicator::pulse_alpha(float time_sec, float pulse_hz) const noexcept {
    const float s = 0.5f + 0.5f * std::sin(time_sec * pulse_hz * 2.0f * std::numbers::pi_v<float>);
    return std::clamp(0.55f + 0.45f * s, 0.0f, 1.0f);
}

void HeroSwapTransition::trigger(HeroId next_hero, float dur_sec) noexcept {
    if (next_hero == to_hero && !active()) {
        return;
    }
    from_hero = to_hero;
    to_hero = next_hero;
    duration_sec = std::max(0.05f, dur_sec);
    elapsed_sec = 0.0f;
}

void HeroSwapTransition::tick(float dt_sec) noexcept {
    if (elapsed_sec < duration_sec) {
        elapsed_sec = std::min(duration_sec, elapsed_sec + std::max(0.0f, dt_sec));
    }
}

float HeroSwapTransition::eased_t() const noexcept {
    const float u = t();
    return 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
}

float HeroSwapTransition::aura_bloom() const noexcept {
    const float u = t();
    return std::sin(u * std::numbers::pi_v<float>);
}

std::array<DashTrailSample, 3> DashTrailState::compute_samples(
    float hero_x,
    float hero_y,
    float dash_intensity) const noexcept {
    const float d = std::clamp(dash_intensity, 0.0f, 1.0f);
    std::array<DashTrailSample, 3> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const float frac = static_cast<float>(i + 1) / static_cast<float>(out.size());
        out[i] = DashTrailSample{
            hero_x - facing_dir * trail_length_px * frac * d,
            hero_y,
            (0.46f - 0.12f * static_cast<float>(i)) * d,
            1.0f - 0.04f * static_cast<float>(i),
        };
    }
    return out;
}

float combo_milestone_pulse(
    std::uint32_t combo_count,
    float time_sec,
    float pulse_speed) noexcept {
    if (combo_count == 0u) {
        return 1.0f;
    }
    float milestone_boost = 0.06f;
    if (combo_count >= 100u) {
        milestone_boost = 0.24f;
    } else if (combo_count >= 50u) {
        milestone_boost = 0.18f;
    } else if (combo_count >= 25u) {
        milestone_boost = 0.13f;
    } else if (combo_count >= 10u) {
        milestone_boost = 0.10f;
    }
    const float s = 0.5f + 0.5f * std::sin(time_sec * pulse_speed * 2.0f * std::numbers::pi_v<float>);
    return 1.0f + milestone_boost * s;
}

} // namespace umbra::ui
