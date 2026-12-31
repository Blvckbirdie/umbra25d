#pragma once

#include "umbra/math/Math.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace umbra::navigation {

struct NavObstacle2D {
    float min_x = 0.0f;
    float max_x = 0.0f;
    float min_z = -2.0f;
    float max_z = 2.0f;
    float height = 2.5f;
};

struct NavPathResult {
    bool found = false;
    std::vector<math::Vec2> waypoints_xz{};
};

/// Arena navigation mesh baker and path query bridge.
/// Uses Recast & Detour (third_party/recastnavigation) when compiled with -DUMBRA_ENABLE_RECAST=ON,
/// and falls back deterministically to GridPathfinder2D otherwise.
class RecastArenaNav {
public:
    RecastArenaNav();
    ~RecastArenaNav();

    RecastArenaNav(const RecastArenaNav&) = delete;
    RecastArenaNav& operator=(const RecastArenaNav&) = delete;
    RecastArenaNav(RecastArenaNav&&) noexcept;
    RecastArenaNav& operator=(RecastArenaNav&&) noexcept;

    [[nodiscard]] bool bake_arena(
        float min_x,
        float max_x,
        float half_depth_z,
        const std::vector<NavObstacle2D>& obstacles = {},
        float agent_radius = 0.35f);

    [[nodiscard]] NavPathResult find_path(math::Vec2 start_xz, math::Vec2 goal_xz) const;
    [[nodiscard]] bool using_recast() const noexcept;
    [[nodiscard]] std::string_view backend_name() const noexcept;
    [[nodiscard]] bool is_baked() const noexcept { return baked_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    bool baked_ = false;
    float min_x_ = 0.0f;
    float max_x_ = 18.0f;
    float half_depth_z_ = 3.0f;
};

} // namespace umbra::navigation
