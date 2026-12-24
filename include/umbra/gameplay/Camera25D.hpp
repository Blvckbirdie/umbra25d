#pragma once

#include "umbra/core/EngineLoop.hpp"
#include "umbra/math/Math.hpp"

namespace umbra::gameplay {

struct CameraConfig25D {
    float follow_stiffness = 9.0f;
    float look_ahead_x = 1.45f;
    float look_ahead_stiffness = 5.5f;
    float vertical_offset = 1.35f;
    float min_x = -8.0f;
    float max_x = 8.0f;
    float min_y = 1.8f;
    float max_y = 6.0f;
    float max_shake_offset = 0.35f;
    float trauma_decay = 2.8f;
};

class Camera25D {
public:
    explicit Camera25D(const CameraConfig25D& config = {}) noexcept;

    void reset(umbra::math::Vec2 pos) noexcept;
    void add_trauma(float amount, umbra::math::Vec2 dir_bias = {}) noexcept;

    void update(
        umbra::math::Vec2 target_pos,
        float facing,
        umbra::math::Vec2 target_vel,
        float dt,
        core::Pcg32& rng) noexcept;

    [[nodiscard]] umbra::math::Vec2 position() const noexcept { return final_pos_; }
    [[nodiscard]] umbra::math::Vec2 base_position() const noexcept { return base_pos_; }
    [[nodiscard]] float trauma() const noexcept { return trauma_; }
    [[nodiscard]] const CameraConfig25D& config() const noexcept { return config_; }
    void set_config(const CameraConfig25D& config) noexcept { config_ = config; }

private:
    CameraConfig25D config_{};
    umbra::math::Vec2 base_pos_{};
    umbra::math::Vec2 final_pos_{};
    umbra::math::Vec2 shake_offset_{};
    umbra::math::Vec2 dir_bias_{};
    float current_look_ahead_ = 0.0f;
    float trauma_ = 0.0f;
};

} // namespace umbra::gameplay
