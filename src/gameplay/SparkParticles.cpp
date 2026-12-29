#include "umbra/gameplay/SparkParticles.hpp"

#include <cmath>

namespace umbra::gameplay {

namespace {

inline constexpr float kAirDragRate = 2.2f;
inline constexpr float kFloorRestitution = 0.45f;
inline constexpr float kFloorFriction = 0.78f;

} // namespace

SparkParticlePool::SparkParticlePool(std::uint32_t capacity)
    : capacity_(capacity),
      active_count_(0u),
      pos_x_(capacity, 0.0f),
      pos_y_(capacity, 0.0f),
      prev_x_(capacity, 0.0f),
      prev_y_(capacity, 0.0f),
      vel_x_(capacity, 0.0f),
      vel_y_(capacity, 0.0f),
      life_(capacity, 0.0f),
      max_life_(capacity, 1.0f),
      color_r_(capacity, 0.0f),
      color_g_(capacity, 0.0f),
      color_b_(capacity, 0.0f),
      radius_(capacity, 0.04f) {}

void SparkParticlePool::emit_burst(
    umbra::math::Vec2 origin,
    umbra::math::Vec2 normal_dir,
    std::uint32_t count,
    umbra::math::Vec3 hdr_color,
    core::Pcg32& rng,
    float speed_min,
    float speed_max) noexcept {
    if (count == 0u || active_count_ >= capacity_) {
        return;
    }
    count = std::min(count, kMaxSparksPerBurst);

    const bool has_normal = umbra::math::dot(normal_dir, normal_dir) > 1e-6f;
    const float base_angle = has_normal ? std::atan2(normal_dir.y, normal_dir.x) : 0.0f;
    const float spread_half = has_normal ? 0.95f : umbra::math::kPi;
    const float lo_speed = speed_min <= speed_max ? speed_min : speed_max;
    const float hi_speed = speed_min <= speed_max ? speed_max : speed_min;

    for (std::uint32_t n = 0u; n < count && active_count_ < capacity_; ++n) {
        const std::uint32_t idx = active_count_++;
        const float angle = base_angle + rng.range(-spread_half, spread_half);
        const float speed = rng.range(lo_speed, hi_speed);
        const float lifetime = rng.range(0.18f, 0.48f);
        const float intensity = rng.range(0.85f, 1.25f);

        pos_x_[idx] = origin.x;
        pos_y_[idx] = origin.y;
        prev_x_[idx] = origin.x;
        prev_y_[idx] = origin.y;
        vel_x_[idx] = std::cos(angle) * speed;
        vel_y_[idx] = std::sin(angle) * speed + rng.range(0.5f, 2.2f);
        life_[idx] = lifetime;
        max_life_[idx] = lifetime;
        color_r_[idx] = hdr_color.x * intensity;
        color_g_[idx] = hdr_color.y * intensity;
        color_b_[idx] = hdr_color.z * intensity;
        radius_[idx] = rng.range(0.025f, 0.065f);
    }
}

void SparkParticlePool::emit_dodge_ring(
    umbra::math::Vec2 center,
    std::uint32_t count,
    umbra::math::Vec3 hdr_color) noexcept {
    if (count == 0u || active_count_ >= capacity_) {
        return;
    }

    const float angle_step = umbra::math::kTwoPi / static_cast<float>(count);
    for (std::uint32_t n = 0u; n < count && active_count_ < capacity_; ++n) {
        const std::uint32_t idx = active_count_++;
        const float angle = angle_step * static_cast<float>(n);
        const float ca = std::cos(angle);
        const float sa = std::sin(angle);

        const float ox = center.x + ca * 0.25f;
        const float oy = center.y + sa * 0.35f;

        pos_x_[idx] = ox;
        pos_y_[idx] = oy;
        prev_x_[idx] = ox;
        prev_y_[idx] = oy;
        vel_x_[idx] = ca * 4.5f;
        vel_y_[idx] = sa * 2.8f + 1.2f;
        life_[idx] = 0.26f;
        max_life_[idx] = 0.26f;
        color_r_[idx] = hdr_color.x;
        color_g_[idx] = hdr_color.y;
        color_b_[idx] = hdr_color.z;
        radius_[idx] = 0.045f;
    }
}

void SparkParticlePool::update(float dt, float gravity, float floor_y) noexcept {
    if (dt <= 0.0f || active_count_ == 0u) {
        return;
    }

    const float drag = std::exp(-kAirDragRate * dt);
    const float grav_dt = gravity * dt;

    std::uint32_t i = 0u;
    while (i < active_count_) {
        life_[i] -= dt;
        if (life_[i] <= 0.0f) {
            swap_and_pop(i);
            continue;
        }

        prev_x_[i] = pos_x_[i];
        prev_y_[i] = pos_y_[i];

        vel_y_[i] += grav_dt;
        vel_x_[i] *= drag;
        vel_y_[i] *= drag;

        pos_x_[i] += vel_x_[i] * dt;
        pos_y_[i] += vel_y_[i] * dt;

        if (pos_y_[i] < floor_y) {
            pos_y_[i] = floor_y;
            if (vel_y_[i] < 0.0f) {
                vel_y_[i] = -vel_y_[i] * kFloorRestitution;
                vel_x_[i] *= kFloorFriction;
            }
        }

        ++i;
    }
}

void SparkParticlePool::swap_and_pop(std::uint32_t index) noexcept {
    const std::uint32_t last = active_count_ - 1u;
    if (index != last) {
        pos_x_[index] = pos_x_[last];
        pos_y_[index] = pos_y_[last];
        prev_x_[index] = prev_x_[last];
        prev_y_[index] = prev_y_[last];
        vel_x_[index] = vel_x_[last];
        vel_y_[index] = vel_y_[last];
        life_[index] = life_[last];
        max_life_[index] = max_life_[last];
        color_r_[index] = color_r_[last];
        color_g_[index] = color_g_[last];
        color_b_[index] = color_b_[last];
        radius_[index] = radius_[last];
    }
    --active_count_;
}

} // namespace umbra::gameplay
