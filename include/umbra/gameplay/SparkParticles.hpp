#pragma once

#include "umbra/core/EngineLoop.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace umbra::gameplay {

class SparkParticlePool {
public:
    static constexpr std::uint32_t kMaxSparksPerBurst = 40u;

    explicit SparkParticlePool(std::uint32_t capacity = 512u);

    void emit_burst(
        umbra::math::Vec2 origin,
        umbra::math::Vec2 normal_dir,
        std::uint32_t count,
        umbra::math::Vec3 hdr_color,
        core::Pcg32& rng,
        float speed_min = 3.5f,
        float speed_max = 10.5f) noexcept;

    void emit_dodge_ring(
        umbra::math::Vec2 center,
        std::uint32_t count,
        umbra::math::Vec3 hdr_color) noexcept;

    void update(float dt, float gravity = -24.0f, float floor_y = 0.0f) noexcept;

    void clear() noexcept { active_count_ = 0u; }

    [[nodiscard]] std::uint32_t active_count() const noexcept { return active_count_; }
    [[nodiscard]] std::uint32_t capacity() const noexcept { return capacity_; }

    // Direct contiguous SoA views over [0, active_count())
    [[nodiscard]] std::span<const float> pos_x() const noexcept { return {pos_x_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> pos_y() const noexcept { return {pos_y_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> prev_x() const noexcept { return {prev_x_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> prev_y() const noexcept { return {prev_y_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> vel_x() const noexcept { return {vel_x_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> vel_y() const noexcept { return {vel_y_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> life() const noexcept { return {life_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> max_life() const noexcept { return {max_life_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> color_r() const noexcept { return {color_r_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> color_g() const noexcept { return {color_g_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> color_b() const noexcept { return {color_b_.data(), active_count_}; }
    [[nodiscard]] std::span<const float> radius() const noexcept { return {radius_.data(), active_count_}; }

private:
    void swap_and_pop(std::uint32_t index) noexcept;

    std::uint32_t capacity_ = 0u;
    std::uint32_t active_count_ = 0u;

    std::vector<float> pos_x_;
    std::vector<float> pos_y_;
    std::vector<float> prev_x_;
    std::vector<float> prev_y_;
    std::vector<float> vel_x_;
    std::vector<float> vel_y_;
    std::vector<float> life_;
    std::vector<float> max_life_;
    std::vector<float> color_r_;
    std::vector<float> color_g_;
    std::vector<float> color_b_;
    std::vector<float> radius_;
};

} // namespace umbra::gameplay
