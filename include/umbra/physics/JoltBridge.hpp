#pragma once

#include "umbra/math/Math.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace umbra::physics {

struct DebrisBodyState {
    uint32_t id = 0u;
    math::Vec2 pos{};
    math::Vec2 vel{};
    float half_extent = 0.12f;
    float rotation_rad = 0.0f;
    float angular_vel = 0.0f;
    float life_sec = 0.0f;
    float max_life_sec = 2.0f;
    uint8_t kind = 0u; // 0 = stone/crypt shard, 1 = wood/branch splinter, 2 = bone/ember
};

/// Optional 3D/2.5D secondary rigid-body debris & shockwave world.
/// Keeps Blood Song's deterministic 120 Hz SotN character controller untouched while
/// routing destructible props, slam debris, and boss-phase shards through Jolt Physics
/// when built with -DUMBRA_ENABLE_JOLT=ON (with a lightweight kinematic fallback otherwise).
class JoltPropsWorld {
public:
    JoltPropsWorld();
    ~JoltPropsWorld();

    JoltPropsWorld(const JoltPropsWorld&) = delete;
    JoltPropsWorld& operator=(const JoltPropsWorld&) = delete;
    JoltPropsWorld(JoltPropsWorld&&) noexcept;
    JoltPropsWorld& operator=(JoltPropsWorld&&) noexcept;

    [[nodiscard]] bool init(float floor_y, float room_min_x, float room_max_x);
    void shutdown();
    void reset(float floor_y, float room_min_x, float room_max_x);

    void spawn_debris(
        math::Vec2 pos,
        math::Vec2 vel,
        float half_extent = 0.12f,
        float max_life_sec = 2.2f,
        uint8_t kind = 0u);

    void apply_shockwave(math::Vec2 origin, float radius, float impulse);
    void step(float dt_sec);

    [[nodiscard]] const std::vector<DebrisBodyState>& debris() const noexcept { return debris_; }
    [[nodiscard]] bool using_jolt() const noexcept;
    [[nodiscard]] std::string_view backend_name() const noexcept;
    [[nodiscard]] uint32_t max_bodies() const noexcept { return kMaxBodies; }

    static constexpr uint32_t kMaxBodies = 64u;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::vector<DebrisBodyState> debris_{};
    float floor_y_ = 0.0f;
    float room_min_x_ = 0.0f;
    float room_max_x_ = 18.0f;
    uint32_t next_id_ = 1u;
};

} // namespace umbra::physics
