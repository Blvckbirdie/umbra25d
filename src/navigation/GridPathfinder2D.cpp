#include "umbra/navigation/GridPathfinder2D.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace umbra::navigation {

namespace {

struct OpenNode {
    int32_t index = -1;
    float f = 0.0f;
    float g = 0.0f;

    bool operator>(const OpenNode& other) const noexcept {
        if (f != other.f) return f > other.f;
        return index > other.index; // deterministic tie-breaker
    }
};

[[nodiscard]] float heuristic(GridCoord a, GridCoord b, bool diagonals) noexcept {
    const float dx = static_cast<float>(std::abs(a.x - b.x));
    const float dy = static_cast<float>(std::abs(a.y - b.y));
    if (!diagonals) {
        return dx + dy;
    }
    // Octile distance (admissible for 8-direction unit-cost grids)
    constexpr float kSqrt2Minus1 = 0.41421356f;
    return std::max(dx, dy) + kSqrt2Minus1 * std::min(dx, dy);
}

} // namespace

GridPathfinder2D::GridPathfinder2D(int32_t width, int32_t height, uint8_t default_cost) {
    reset(width, height, default_cost);
}

void GridPathfinder2D::reset(int32_t width, int32_t height, uint8_t default_cost) {
    width_ = std::max(0, width);
    height_ = std::max(0, height);
    const std::size_t n = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
    costs_.assign(n, default_cost);
}

bool GridPathfinder2D::in_bounds(int32_t x, int32_t y) const noexcept {
    return x >= 0 && y >= 0 && x < width_ && y < height_;
}

uint8_t GridPathfinder2D::cost_at(int32_t x, int32_t y) const noexcept {
    if (!in_bounds(x, y)) return kBlockedCost;
    return costs_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
}

void GridPathfinder2D::set_cost(int32_t x, int32_t y, uint8_t cost) noexcept {
    if (!in_bounds(x, y)) return;
    costs_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)] = cost;
}

PathResult GridPathfinder2D::find_path(
    GridCoord start,
    GridCoord goal,
    const PathfindingOptions& opts) const {
    PathResult out{};
    if (!is_walkable(start.x, start.y) || !is_walkable(goal.x, goal.y)) {
        return out;
    }
    if (start == goal) {
        out.found = true;
        out.path.push_back(start);
        return out;
    }

    const std::size_t total = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
    constexpr float kInf = std::numeric_limits<float>::infinity();
    std::vector<float> g_score(total, kInf);
    std::vector<int32_t> came_from(total, -1);
    std::vector<uint8_t> closed(total, 0u);

    auto idx_of = [&](int32_t x, int32_t y) noexcept -> int32_t {
        return y * width_ + x;
    };

    const int32_t s_idx = idx_of(start.x, start.y);
    const int32_t g_idx = idx_of(goal.x, goal.y);
    g_score[static_cast<std::size_t>(s_idx)] = 0.0f;

    std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;
    open.push(OpenNode{s_idx, heuristic(start, goal, opts.allow_diagonals), 0.0f});

    static constexpr int32_t kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static constexpr int32_t kDy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    static constexpr float kStep[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.41421356f, 1.41421356f, 1.41421356f, 1.41421356f};
    const int dir_count = opts.allow_diagonals ? 8 : 4;

    while (!open.empty()) {
        const OpenNode cur = open.top();
        open.pop();

        if (closed[static_cast<std::size_t>(cur.index)] != 0u) continue;
        closed[static_cast<std::size_t>(cur.index)] = 1u;
        ++out.nodes_expanded;

        if (cur.index == g_idx) {
            out.found = true;
            out.total_cost = g_score[static_cast<std::size_t>(g_idx)];
            int32_t trace = g_idx;
            while (trace != -1) {
                out.path.push_back(GridCoord{trace % width_, trace / width_});
                trace = came_from[static_cast<std::size_t>(trace)];
            }
            std::reverse(out.path.begin(), out.path.end());
            return out;
        }

        if (out.nodes_expanded >= opts.max_expansions) {
            break;
        }

        const int32_t cx = cur.index % width_;
        const int32_t cy = cur.index / width_;
        for (int d = 0; d < dir_count; ++d) {
            const int32_t nx = cx + kDx[d];
            const int32_t ny = cy + kDy[d];
            if (!is_walkable(nx, ny)) continue;

            if (d >= 4 && opts.forbid_corner_cutting) {
                if (!is_walkable(cx + kDx[d], cy) || !is_walkable(cx, cy + kDy[d])) {
                    continue;
                }
            }

            const int32_t n_idx = idx_of(nx, ny);
            if (closed[static_cast<std::size_t>(n_idx)] != 0u) continue;

            const float cell_cost = static_cast<float>(cost_at(nx, ny));
            const float tentative_g = cur.g + kStep[d] * cell_cost;
            if (tentative_g < g_score[static_cast<std::size_t>(n_idx)]) {
                g_score[static_cast<std::size_t>(n_idx)] = tentative_g;
                came_from[static_cast<std::size_t>(n_idx)] = cur.index;
                const float f = tentative_g + heuristic(GridCoord{nx, ny}, goal, opts.allow_diagonals);
                open.push(OpenNode{n_idx, f, tentative_g});
            }
        }
    }
    return out;
}

} // namespace umbra::navigation
