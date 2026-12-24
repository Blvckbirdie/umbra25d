#include "umbra/gameplay/Camera25D.hpp"

#include <algorithm>
#include <cmath>

namespace umbra::gameplay {

namespace {

[[nodiscard]] float exp_damp_alpha(float stiffness, float dt) noexcept {
    if (stiffness <= 0.0f || dt <= 0.0f) {
        return 0.0f;
    }
    return umbra::math::saturate(1.0f - std::exp(-stiffness * dt));
}

} // namespace

Camera25D::Camera25D(const CameraConfig25D& config) noexcept
    : config_(config) {
    reset({0.0f, 0.0f});
}

void Camera25D::reset(umbra::math::Vec2 pos) noexcept {
    base_pos_.x = umbra::math::clamp(pos.x, config_.min_x, config_.max_x);
    base_pos_.y = umbra::math::clamp(pos.y + config_.vertical_offset, config_.min_y, config_.max_y);
    final_pos_ = base_pos_;
    shake_offset_ = {};
    dir_bias_ = {};
    current_look_ahead_ = 0.0f;
    trauma_ = 0.0f;
}

void Camera25D::add_trauma(float amount, umbra::math::Vec2 dir_bias) noexcept {
    if (amount <= 0.0f) {
        return;
    }
    trauma_ = umbra::math::saturate(trauma_ + amount);
    if (umbra::math::dot(dir_bias, dir_bias) > 1e-6f) {
        dir_bias_ = umbra::math::normalize(dir_bias);
    }
}

void Camera25D::update(
    umbra::math::Vec2 target_pos,
    float facing,
    umbra::math::Vec2 target_vel,
    float dt,
    core::Pcg32& rng) noexcept {
    if (dt <= 0.0f) {
        return;
    }

    const float follow_alpha = exp_damp_alpha(config_.follow_stiffness, dt);
    const float look_alpha = exp_damp_alpha(config_.look_ahead_stiffness, dt);

    const float face_sign = facing < 0.0f ? -1.0f : 1.0f;
    const float vel_bias = umbra::math::clamp(target_vel.x * 0.12f, -0.5f, 0.5f);
    const float desired_look_ahead = face_sign * config_.look_ahead_x + vel_bias;
    current_look_ahead_ = umbra::math::lerp(current_look_ahead_, desired_look_ahead, look_alpha);

    const float desired_x = umbra::math::clamp(target_pos.x + current_look_ahead_, config_.min_x, config_.max_x);
    const float desired_y = umbra::math::clamp(target_pos.y + config_.vertical_offset, config_.min_y, config_.max_y);

    base_pos_.x = umbra::math::clamp(
        umbra::math::lerp(base_pos_.x, desired_x, follow_alpha),
        config_.min_x,
        config_.max_x);
    base_pos_.y = umbra::math::clamp(
        umbra::math::lerp(base_pos_.y, desired_y, follow_alpha),
        config_.min_y,
        config_.max_y);

    if (trauma_ > 0.0f) {
        const float shake_mag = trauma_ * trauma_ * config_.max_shake_offset;
        const float rx = rng.range(-1.0f, 1.0f);
        const float ry = rng.range(-1.0f, 1.0f);

        shake_offset_.x = (rx * 0.65f + dir_bias_.x * 0.35f) * shake_mag;
        shake_offset_.y = (ry * 0.65f + dir_bias_.y * 0.35f) * shake_mag;

        trauma_ = std::max(0.0f, trauma_ - config_.trauma_decay * dt);
        if (trauma_ <= 0.0f) {
            dir_bias_ = {};
        }
    } else {
        shake_offset_ = {};
    }

    final_pos_ = base_pos_ + shake_offset_;
}

} // namespace umbra::gameplay
