#pragma once

#include <cstdint>
#include <vector>

namespace umbra::navigation {

struct GridCoord {
    int32_t x = 0;
    int32_t y = 0;

    [[nodiscard]] constexpr bool operator==(const GridCoord& other) const noexcept = default;
};

struct PathfindingOptions {
    bool allow_diagonals = true;
    bool forbid_corner_cutting = true;
    uint32_t max_expansions = 16384u;
};

struct PathResult {
    bool found = false;
    uint32_t nodes_expanded = 0u;
    float total_cost = 0.0f;
    std::vector<GridCoord> path{};
};

/// Deterministic 2D grid A* pathfinder with obstacles, per-cell movement cost,
/// 4/8-directional expansion, and corner-cutting prevention.
class GridPathfinder2D {
public:
    static constexpr uint8_t kBlockedCost = 0u;

    GridPathfinder2D() = default;
    GridPathfinder2D(int32_t width, int32_t height, uint8_t default_cost = 1u);

    void reset(int32_t width, int32_t height, uint8_t default_cost = 1u);
    void set_cost(int32_t x, int32_t y, uint8_t cost) noexcept;
    void set_blocked(int32_t x, int32_t y, bool blocked) noexcept {
        set_cost(x, y, blocked ? kBlockedCost : 1u);
    }

    [[nodiscard]] int32_t width() const noexcept { return width_; }
    [[nodiscard]] int32_t height() const noexcept { return height_; }
    [[nodiscard]] bool in_bounds(int32_t x, int32_t y) const noexcept;
    [[nodiscard]] uint8_t cost_at(int32_t x, int32_t y) const noexcept;
    [[nodiscard]] bool is_walkable(int32_t x, int32_t y) const noexcept {
        return cost_at(x, y) != kBlockedCost;
    }

    [[nodiscard]] PathResult find_path(
        GridCoord start,
        GridCoord goal,
        const PathfindingOptions& opts = {}) const;

private:
    int32_t width_ = 0;
    int32_t height_ = 0;
    std::vector<uint8_t> costs_{};
};

} // namespace umbra::navigation
