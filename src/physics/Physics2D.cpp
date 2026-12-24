#include "umbra/physics/Physics2D.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace umbra::physics {

namespace {

[[nodiscard]] inline bool is_finite_aabb(const umbra::math::Aabb2D& box) noexcept {
    return std::isfinite(box.min_x) && std::isfinite(box.min_y) &&
           std::isfinite(box.max_x) && std::isfinite(box.max_y) &&
           box.min_x <= box.max_x && box.min_y <= box.max_y;
}

[[nodiscard]] inline bool is_walkable_slope(
    const SlopeCollider2D& slope,
    float min_normal_y) noexcept {
    if (!std::isfinite(slope.a.x) || !std::isfinite(slope.a.y) ||
        !std::isfinite(slope.b.x) || !std::isfinite(slope.b.y)) {
        return false;
    }
    if ((slope.b.x - slope.a.x) <= 1e-4f) {
        return false;
    }
    return slope.normal().y >= min_normal_y;
}

[[nodiscard]] constexpr uint16_t dec_sat(uint16_t v) noexcept {
    return v > 0u ? static_cast<uint16_t>(v - 1u) : uint16_t{0};
}

[[nodiscard]] constexpr float move_toward(float current, float target, float max_delta) noexcept {
    const float diff = target - current;
    if (diff > max_delta) {
        return current + max_delta;
    }
    if (diff < -max_delta) {
        return current - max_delta;
    }
    return target;
}

[[nodiscard]] constexpr umbra::math::Aabb2D expand_aabb(
    const umbra::math::Aabb2D& box,
    float pad) noexcept {
    return {
        box.min_x - pad,
        box.min_y - pad,
        box.max_x + pad,
        box.max_y + pad
    };
}

[[nodiscard]] constexpr umbra::math::Aabb2D swept_bounds(
    const umbra::math::Aabb2D& box,
    umbra::math::Vec2 delta,
    float pad) noexcept {
    return {
        std::min(box.min_x, box.min_x + delta.x) - pad,
        std::min(box.min_y, box.min_y + delta.y) - pad,
        std::max(box.max_x, box.max_x + delta.x) + pad,
        std::max(box.max_y, box.max_y + delta.y) + pad
    };
}

} // namespace

SweptHit2D swept_aabb_2d(
    const umbra::math::Aabb2D& moving,
    umbra::math::Vec2 delta,
    const umbra::math::Aabb2D& target) noexcept {
    if (!is_finite_aabb(moving) || !is_finite_aabb(target) ||
        !std::isfinite(delta.x) || !std::isfinite(delta.y)) {
        return {};
    }

    const umbra::math::Vec2 ext = moving.half_extents();
    const umbra::math::Vec2 p = moving.center();

    const umbra::math::Aabb2D expanded{
        target.min_x - ext.x,
        target.min_y - ext.y,
        target.max_x + ext.x,
        target.max_y + ext.y
    };

    constexpr float kEps = 1e-8f;
    const float inf = std::numeric_limits<float>::infinity();

    float tx_near = -inf;
    float tx_far = inf;
    if (std::abs(delta.x) <= kEps) {
        if (p.x <= expanded.min_x || p.x >= expanded.max_x) {
            return {};
        }
    } else {
        const float inv_dx = 1.0f / delta.x;
        const float t1 = (expanded.min_x - p.x) * inv_dx;
        const float t2 = (expanded.max_x - p.x) * inv_dx;
        tx_near = std::min(t1, t2);
        tx_far = std::max(t1, t2);
    }

    float ty_near = -inf;
    float ty_far = inf;
    if (std::abs(delta.y) <= kEps) {
        if (p.y <= expanded.min_y || p.y >= expanded.max_y) {
            return {};
        }
    } else {
        const float inv_dy = 1.0f / delta.y;
        const float t1 = (expanded.min_y - p.y) * inv_dy;
        const float t2 = (expanded.max_y - p.y) * inv_dy;
        ty_near = std::min(t1, t2);
        ty_far = std::max(t1, t2);
    }

    const float t_entry = std::max(tx_near, ty_near);
    const float t_exit = std::min(tx_far, ty_far);

    if (t_entry > t_exit || t_exit <= 0.0f || t_entry > 1.0f) {
        return {};
    }

    if (t_entry < 0.0f) {
        // Initial overlap: pick minimum penetration axis normal with deterministic tie-breaking
        const float pen_left = std::max(0.0f, p.x - expanded.min_x);
        const float pen_right = std::max(0.0f, expanded.max_x - p.x);
        const float pen_bottom = std::max(0.0f, p.y - expanded.min_y);
        const float pen_top = std::max(0.0f, expanded.max_y - p.y);

        const float min_x_pen = std::min(pen_left, pen_right);
        const float min_y_pen = std::min(pen_bottom, pen_top);

        umbra::math::Vec2 n{0.0f, 1.0f};
        if (min_x_pen < min_y_pen ||
            (min_x_pen == min_y_pen && std::abs(delta.x) >= std::abs(delta.y))) {
            if (pen_left < pen_right) {
                n = {-1.0f, 0.0f};
            } else if (pen_right < pen_left) {
                n = {1.0f, 0.0f};
            } else {
                n = {delta.x >= 0.0f ? -1.0f : 1.0f, 0.0f};
            }
        } else {
            if (pen_bottom < pen_top) {
                n = {0.0f, -1.0f};
            } else if (pen_top < pen_bottom) {
                n = {0.0f, 1.0f};
            } else {
                n = {0.0f, delta.y > 0.0f ? -1.0f : 1.0f};
            }
        }
        return {true, 0.0f, n};
    }

    umbra::math::Vec2 normal{};
    if (tx_near > ty_near) {
        normal = {delta.x > 0.0f ? -1.0f : 1.0f, 0.0f};
    } else if (ty_near > tx_near) {
        normal = {0.0f, delta.y > 0.0f ? -1.0f : 1.0f};
    } else if (std::abs(delta.x) >= std::abs(delta.y)) {
        normal = {delta.x > 0.0f ? -1.0f : 1.0f, 0.0f};
    } else {
        normal = {0.0f, delta.y > 0.0f ? -1.0f : 1.0f};
    }

    return {true, t_entry, normal};
}

SpatialHashGrid::SpatialHashGrid(
    float cell_size,
    uint32_t table_size,
    uint32_t initial_body_capacity)
    : cell_size_((std::isfinite(cell_size) && cell_size > 1e-4f) ? cell_size : 2.0f),
      inv_cell_size_(1.0f / cell_size_),
      table_size_(std::bit_ceil(std::max<uint32_t>(table_size, 16u))),
      mask_(table_size_ - 1u),
      cell_counts_(table_size_, 0u),
      cell_offsets_(table_size_ + 1u, 0u),
      write_cursors_(table_size_, 0u) {
    const std::size_t cap = std::max<uint32_t>(initial_body_capacity, 16u);
    entries_.reserve(cap * 4u);
    min_x_.reserve(cap);
    min_y_.reserve(cap);
    max_x_.reserve(cap);
    max_y_.reserve(cap);
}

int32_t SpatialHashGrid::world_to_cell(float coord) const noexcept {
    if (!std::isfinite(coord)) {
        return 0;
    }
    const double scaled = std::floor(static_cast<double>(coord) * static_cast<double>(inv_cell_size_));
    constexpr double kMinCell = -1000000.0;
    constexpr double kMaxCell = 1000000.0;
    const double clamped = std::clamp(scaled, kMinCell, kMaxCell);
    return static_cast<int32_t>(clamped);
}

void SpatialHashGrid::clear_and_build(std::span<const umbra::math::Aabb2D> bodies) {
    std::fill(cell_counts_.begin(), cell_counts_.end(), 0u);

    const std::size_t count = bodies.size();
    body_count_ = static_cast<uint32_t>(count);

    min_x_.resize(count);
    min_y_.resize(count);
    max_x_.resize(count);
    max_y_.resize(count);

    constexpr int32_t kMaxSpanPerAxis = 256;
    std::size_t total_entries = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& b = bodies[i];
        if (!is_finite_aabb(b)) {
            min_x_[i] = 1.0f;
            min_y_[i] = 1.0f;
            max_x_[i] = -1.0f;
            max_y_[i] = -1.0f;
            continue;
        }
        min_x_[i] = b.min_x;
        min_y_[i] = b.min_y;
        max_x_[i] = b.max_x;
        max_y_[i] = b.max_y;

        const int32_t cx0 = world_to_cell(b.min_x);
        const int32_t cx1 = std::min(world_to_cell(b.max_x), cx0 + kMaxSpanPerAxis);
        const int32_t cy0 = world_to_cell(b.min_y);
        const int32_t cy1 = std::min(world_to_cell(b.max_y), cy0 + kMaxSpanPerAxis);

        for (int32_t cy = cy0; cy <= cy1; ++cy) {
            for (int32_t cx = cx0; cx <= cx1; ++cx) {
                ++cell_counts_[hash_cell(cx, cy)];
                ++total_entries;
            }
        }
    }

    uint32_t running = 0u;
    for (uint32_t b = 0u; b < table_size_; ++b) {
        cell_offsets_[b] = running;
        write_cursors_[b] = running;
        running += cell_counts_[b];
    }
    cell_offsets_[table_size_] = running;

    entries_.resize(total_entries);

    for (std::size_t i = 0; i < count; ++i) {
        if (min_x_[i] > max_x_[i] || min_y_[i] > max_y_[i]) {
            continue;
        }
        const uint32_t body_idx = static_cast<uint32_t>(i);
        const int32_t cx0 = world_to_cell(min_x_[i]);
        const int32_t cx1 = std::min(world_to_cell(max_x_[i]), cx0 + kMaxSpanPerAxis);
        const int32_t cy0 = world_to_cell(min_y_[i]);
        const int32_t cy1 = std::min(world_to_cell(max_y_[i]), cy0 + kMaxSpanPerAxis);

        for (int32_t cy = cy0; cy <= cy1; ++cy) {
            for (int32_t cx = cx0; cx <= cx1; ++cx) {
                const uint32_t bucket = hash_cell(cx, cy);
                entries_[write_cursors_[bucket]++] = body_idx;
            }
        }
    }
}

void SpatialHashGrid::query_aabb(
    const umbra::math::Aabb2D& query,
    std::vector<uint32_t>& out_indices) const {
    out_indices.clear();
    if (body_count_ == 0u || !is_finite_aabb(query)) {
        return;
    }

    constexpr std::size_t kStackBits = 2048u;
    std::array<uint64_t, kStackBits / 64u> seen_bits{};

    constexpr int32_t kMaxQuerySpan = 256;
    const int32_t cx0 = world_to_cell(query.min_x);
    const int32_t cx1 = std::min(world_to_cell(query.max_x), cx0 + kMaxQuerySpan);
    const int32_t cy0 = world_to_cell(query.min_y);
    const int32_t cy1 = std::min(world_to_cell(query.max_y), cy0 + kMaxQuerySpan);

    for (int32_t cy = cy0; cy <= cy1; ++cy) {
        for (int32_t cx = cx0; cx <= cx1; ++cx) {
            const uint32_t bucket = hash_cell(cx, cy);
            const uint32_t begin = cell_offsets_[bucket];
            const uint32_t end = cell_offsets_[bucket + 1u];

            for (uint32_t k = begin; k < end; ++k) {
                const uint32_t idx = entries_[k];
                if (idx < kStackBits) {
                    const uint64_t mask = uint64_t{1} << (idx & 63u);
                    if ((seen_bits[idx >> 6u] & mask) != 0u) {
                        continue;
                    }
                    seen_bits[idx >> 6u] |= mask;
                }

                if (min_x_[idx] <= query.max_x && max_x_[idx] >= query.min_x &&
                    min_y_[idx] <= query.max_y && max_y_[idx] >= query.min_y) {
                    if (idx >= kStackBits &&
                        std::find(out_indices.begin(), out_indices.end(), idx) != out_indices.end()) {
                        continue;
                    }
                    out_indices.push_back(idx);
                }
            }
        }
    }
}

std::size_t SpatialHashGrid::query_aabb(
    const umbra::math::Aabb2D& query,
    std::span<uint32_t> out_buffer) const noexcept {
    if (body_count_ == 0u || out_buffer.empty() || !is_finite_aabb(query)) {
        return 0;
    }

    constexpr std::size_t kStackBits = 2048u;
    std::array<uint64_t, kStackBits / 64u> seen_bits{};

    constexpr int32_t kMaxQuerySpan = 256;
    const int32_t cx0 = world_to_cell(query.min_x);
    const int32_t cx1 = std::min(world_to_cell(query.max_x), cx0 + kMaxQuerySpan);
    const int32_t cy0 = world_to_cell(query.min_y);
    const int32_t cy1 = std::min(world_to_cell(query.max_y), cy0 + kMaxQuerySpan);

    std::size_t written = 0;
    const std::size_t max_out = out_buffer.size();

    for (int32_t cy = cy0; cy <= cy1; ++cy) {
        for (int32_t cx = cx0; cx <= cx1; ++cx) {
            const uint32_t bucket = hash_cell(cx, cy);
            const uint32_t begin = cell_offsets_[bucket];
            const uint32_t end = cell_offsets_[bucket + 1u];

            for (uint32_t k = begin; k < end; ++k) {
                const uint32_t idx = entries_[k];
                if (idx < kStackBits) {
                    const uint64_t mask = uint64_t{1} << (idx & 63u);
                    if ((seen_bits[idx >> 6u] & mask) != 0u) {
                        continue;
                    }
                    seen_bits[idx >> 6u] |= mask;
                }

                if (min_x_[idx] <= query.max_x && max_x_[idx] >= query.min_x &&
                    min_y_[idx] <= query.max_y && max_y_[idx] >= query.min_y) {
                    if (idx >= kStackBits) {
                        bool dup = false;
                        for (std::size_t w = 0; w < written; ++w) {
                            if (out_buffer[w] == idx) {
                                dup = true;
                                break;
                            }
                        }
                        if (dup) {
                            continue;
                        }
                    }
                    out_buffer[written++] = idx;
                    if (written == max_out) {
                        return written;
                    }
                }
            }
        }
    }

    return written;
}

PhysicsWorld2D::PhysicsWorld2D(float grid_cell_size, uint32_t initial_capacity)
    : grid_(grid_cell_size, 1024u, initial_capacity) {
    boxes_.reserve(initial_capacity);
    box_bounds_.reserve(initial_capacity);
    slopes_.reserve(32u);
    query_scratch_.resize(std::max<uint32_t>(initial_capacity, 128u), 0u);
}

uint32_t PhysicsWorld2D::add_box(
    const umbra::math::Aabb2D& bounds,
    bool one_way,
    uint32_t layer) {
    return add_static_collider(StaticCollider2D{bounds, one_way, layer});
}

uint32_t PhysicsWorld2D::add_static_collider(const StaticCollider2D& collider) {
    const uint32_t id = static_cast<uint32_t>(boxes_.size());
    boxes_.push_back(collider);
    box_bounds_.push_back(collider.bounds);
    grid_dirty_ = true;
    return id;
}

uint32_t PhysicsWorld2D::add_slope(
    umbra::math::Vec2 a,
    umbra::math::Vec2 b,
    uint32_t layer) {
    return add_slope(SlopeCollider2D::make(a, b, layer));
}

uint32_t PhysicsWorld2D::add_slope(const SlopeCollider2D& slope) {
    SlopeCollider2D normalized = SlopeCollider2D::make(slope.a, slope.b, slope.layer);
    const uint32_t id = static_cast<uint32_t>(slopes_.size());
    slopes_.push_back(normalized);
    return id;
}

void PhysicsWorld2D::clear() {
    boxes_.clear();
    box_bounds_.clear();
    slopes_.clear();
    grid_dirty_ = true;
}

void PhysicsWorld2D::rebuild_broadphase() {
    grid_.clear_and_build(box_bounds_);
    if (query_scratch_.size() < boxes_.size()) {
        query_scratch_.resize(boxes_.size(), 0u);
    }
    grid_dirty_ = false;
}

void PhysicsWorld2D::trigger_hitstop(CharacterState2D& state, uint16_t ticks) const noexcept {
    state.hitstop_timer = std::max(state.hitstop_timer, ticks);
}

bool PhysicsWorld2D::is_standing_on_one_way(
    const CharacterState2D& state,
    const SoTNTuning& tuning) const noexcept {
    const float foot_y = state.pos.y - state.half_extents.y;
    const float eps = tuning.skin_width * 4.0f + 0.01f;
    const umbra::math::Aabb2D foot_probe{
        state.pos.x - state.half_extents.x + tuning.skin_width,
        foot_y - eps,
        state.pos.x + state.half_extents.x - tuning.skin_width,
        foot_y + eps
    };

    std::array<uint32_t, 256u> local_scratch{};
    const std::size_t n = grid_.query_aabb(foot_probe, std::span<uint32_t>{local_scratch});
    bool on_one_way = false;
    for (std::size_t i = 0; i < n; ++i) {
        const StaticCollider2D& box = boxes_[local_scratch[i]];
        const bool touching_top = std::abs(foot_y - box.bounds.max_y) <= eps;
        if (!touching_top) {
            continue;
        }
        if (!box.one_way) {
            return false;
        }
        on_one_way = true;
    }
    return on_one_way;
}

const SlopeCollider2D* PhysicsWorld2D::find_supporting_slope(
    const CharacterState2D& state,
    float tolerance,
    float min_normal_y) const noexcept {
    const float foot_y = state.pos.y - state.half_extents.y;
    const SlopeCollider2D* best = nullptr;
    float best_dist = tolerance + 1.0f;

    for (const SlopeCollider2D& slope : slopes_) {
        if (!is_walkable_slope(slope, min_normal_y)) {
            continue;
        }
        if (state.pos.x < slope.a.x || state.pos.x > slope.b.x) {
            continue;
        }
        const float sy = slope.surface_y_at(state.pos.x);
        const float dist = std::abs(foot_y - sy);
        if (dist <= tolerance && dist < best_dist) {
            best_dist = dist;
            best = &slope;
        }
    }
    return best;
}

void PhysicsWorld2D::step_character(
    CharacterState2D& state,
    const CharacterInput& input,
    const SoTNTuning& tuning,
    float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }

    if (grid_dirty_) {
        rebuild_broadphase();
    }

    state.prev_pos = state.pos;

    // Hitstop freezes character integration while preserving buffered jump input
    if (state.hitstop_timer > 0u) {
        state.hitstop_timer = dec_sat(state.hitstop_timer);
        if (input.jump_pressed) {
            state.jump_buffer_timer = tuning.jump_buffer_ticks;
        }
        return;
    }

    // Tick down deterministic integer timers
    state.coyote_timer = dec_sat(state.coyote_timer);
    state.jump_buffer_timer = dec_sat(state.jump_buffer_timer);
    state.iframe_timer = dec_sat(state.iframe_timer);
    state.backdash_cd_timer = dec_sat(state.backdash_cd_timer);
    state.drop_through_timer = dec_sat(state.drop_through_timer);
    state.attack_timer = dec_sat(state.attack_timer);

    if (state.grounded) {
        state.coyote_timer = tuning.coyote_ticks;
    }

    if (input.jump_pressed) {
        state.jump_buffer_timer = tuning.jump_buffer_ticks;
    }

    if (state.backdash_timer == 0u && std::abs(input.move_x) > 0.05f) {
        state.facing = input.move_x > 0.0f ? int8_t{1} : int8_t{-1};
    }

    // Attack input (also enables classic SoTN backdash cancel)
    if (input.attack_pressed && state.attack_timer == 0u) {
        state.attack_timer = tuning.attack_ticks;
        if (state.backdash_timer > 0u) {
            state.backdash_timer = 0u;
            state.backdash_cd_timer = tuning.backdash_cooldown;
        }
    }

    // Backdash trigger (grounded burst opposite facing with i-frames)
    if (input.backdash_pressed && state.grounded &&
        state.backdash_timer == 0u && state.backdash_cd_timer == 0u) {
        state.backdash_timer = tuning.backdash_ticks;
        state.iframe_timer = tuning.backdash_iframes;
        state.vel.x = -static_cast<float>(state.facing) * tuning.backdash_speed;
    }

    // Drop-through one-way platform (Down + Jump)
    if (input.down_held && input.jump_pressed && state.grounded && !state.on_slope) {
        if (is_standing_on_one_way(state, tuning)) {
            state.drop_through_timer = tuning.drop_through_ticks;
            state.grounded = false;
            state.coyote_timer = 0u;
            state.jump_buffer_timer = 0u;
            state.pos.y -= tuning.skin_width * 2.0f;
            state.vel.y = std::min(state.vel.y, -1.5f);
        }
    }

    // Execute jump using coyote time + jump buffer
    if (state.jump_buffer_timer > 0u && (state.grounded || state.coyote_timer > 0u)) {
        state.vel.y = tuning.jump_impulse;
        state.grounded = false;
        state.on_slope = false;
        state.coyote_timer = 0u;
        state.jump_buffer_timer = 0u;
        state.jump_cut_applied = false;
        if (state.backdash_timer > 0u) {
            state.backdash_timer = 0u;
            state.backdash_cd_timer = tuning.backdash_cooldown;
        }
    }

    // Variable jump height cut on button release while ascending
    if (input.jump_released && !state.jump_cut_applied && state.vel.y > 0.0f && !state.grounded) {
        state.vel.y *= tuning.jump_cut_mult;
        state.jump_cut_applied = true;
    }

    // Horizontal kinematics: backdash curve vs responsive SoTN run/air control
    if (state.backdash_timer > 0u) {
        float speed = tuning.backdash_speed;
        if (tuning.backdash_decay_ticks > 0u && state.backdash_timer <= tuning.backdash_decay_ticks) {
            const float t = static_cast<float>(state.backdash_timer) /
                            static_cast<float>(tuning.backdash_decay_ticks);
            speed *= (t * t);
        }
        state.vel.x = -static_cast<float>(state.facing) * speed;
        state.backdash_timer = dec_sat(state.backdash_timer);
        if (state.backdash_timer == 0u) {
            state.backdash_cd_timer = tuning.backdash_cooldown;
        }
    } else {
        const float target_vx = umbra::math::clamp(input.move_x, -1.0f, 1.0f) * tuning.max_run_speed;
        float rate = 0.0f;
        if (std::abs(target_vx) > 1e-4f) {
            const bool reversing = (state.vel.x * target_vx) < 0.0f;
            if (state.grounded) {
                rate = reversing ? tuning.ground_decel : tuning.ground_accel;
            } else {
                rate = reversing ? tuning.air_decel : tuning.air_accel;
            }
        } else {
            rate = state.grounded ? tuning.ground_decel : tuning.air_decel;
        }
        state.vel.x = move_toward(state.vel.x, target_vx, rate * dt);
    }

    // Asymmetric SoTN gravity with apex hang-time and terminal velocity clamp
    float gravity = state.vel.y > 0.0f ? tuning.gravity_up : tuning.gravity_down;
    if (!state.grounded && std::abs(state.vel.y) < tuning.apex_vel_threshold) {
        gravity = tuning.gravity_up * tuning.apex_gravity_mult;
    }
    state.vel.y = std::max(state.vel.y + gravity * dt, tuning.terminal_vel);

    const bool was_grounded = state.grounded;
    const bool was_on_slope = state.on_slope;
    const float prev_bottom = state.pos.y - state.half_extents.y;

    float dx = state.vel.x * dt;
    const float dy = state.vel.y * dt;

    const float min_slope_normal_y = std::cos(tuning.max_slope_degrees * umbra::math::kDegToRad);

    // Keep constant travel speed along walkable slopes
    if (was_on_slope && state.vel.y <= 0.0f) {
        if (const SlopeCollider2D* active_slope =
                find_supporting_slope(state, tuning.slope_snap_distance, min_slope_normal_y)) {
            const umbra::math::Vec2 tangent = active_slope->tangent();
            if (tangent.x > 1e-4f) {
                dx *= tangent.x;
            }
        }
    }

    // --- Axis 1: Horizontal swept collision (solid boxes + ceiling/sweep-validated step-up) ---
    if (std::abs(dx) > 1e-7f) {
        const umbra::math::Aabb2D start_box = state.bounds();
        const umbra::math::Aabb2D query_box = swept_bounds(start_box, {dx, 0.0f}, tuning.skin_width * 2.0f);
        const std::size_t cand_count = grid_.query_aabb(query_box, std::span<uint32_t>{query_scratch_});

        float best_toi = 1.0f;
        uint32_t hit_idx = std::numeric_limits<uint32_t>::max();
        umbra::math::Vec2 hit_normal{};

        for (std::size_t i = 0; i < cand_count; ++i) {
            const uint32_t idx = query_scratch_[i];
            const StaticCollider2D& box = boxes_[idx];
            if (box.one_way) {
                continue;
            }
            // Ignore floors/ceilings barely touching vertically
            if (box.bounds.max_y <= start_box.min_y + tuning.skin_width ||
                box.bounds.min_y >= start_box.max_y - tuning.skin_width) {
                continue;
            }

            const SweptHit2D hit = swept_aabb_2d(start_box, {dx, 0.0f}, box.bounds);
            if (!hit.hit) {
                continue;
            }
            // Allow escaping shallow initial overlap when moving away from the blocking normal
            if (hit.toi == 0.0f && (hit.normal.x * dx) > 0.0f) {
                continue;
            }
            if (hit.toi < best_toi) {
                best_toi = hit.toi;
                hit_idx = idx;
                hit_normal = hit.normal;
            }
        }

        bool stepped_up = false;
        if (hit_idx != std::numeric_limits<uint32_t>::max() && was_grounded) {
            const StaticCollider2D& hit_box = boxes_[hit_idx];
            const float step_height = hit_box.bounds.max_y - start_box.min_y;
            if (step_height > 0.0f && step_height <= tuning.step_up_height) {
                const float lifted_y = hit_box.bounds.max_y + state.half_extents.y + tuning.skin_width;
                const float lift_dy = lifted_y - state.pos.y;
                const umbra::math::Aabb2D lifted_start =
                    umbra::math::Aabb2D::from_center_extents({state.pos.x, lifted_y}, state.half_extents);
                const umbra::math::Vec2 elevated_pos{state.pos.x + dx, lifted_y};
                const umbra::math::Aabb2D elevated_box =
                    umbra::math::Aabb2D::from_center_extents(elevated_pos, state.half_extents);
                const umbra::math::Aabb2D check_box = expand_aabb(elevated_box, -tuning.skin_width * 0.5f);

                bool blocked = false;

                // 1) Verify ceiling clearance during vertical rise
                if (lift_dy > 1e-6f) {
                    const umbra::math::Aabb2D rise_query =
                        swept_bounds(start_box, {0.0f, lift_dy}, tuning.skin_width * 2.0f);
                    const std::size_t rise_n = grid_.query_aabb(rise_query, std::span<uint32_t>{query_scratch_});
                    for (std::size_t j = 0; j < rise_n; ++j) {
                        const StaticCollider2D& other = boxes_[query_scratch_[j]];
                        if (other.one_way) {
                            continue;
                        }
                        if (other.bounds.max_x <= start_box.min_x + tuning.skin_width ||
                            other.bounds.min_x >= start_box.max_x - tuning.skin_width) {
                            continue;
                        }
                        const SweptHit2D ceil_hit = swept_aabb_2d(start_box, {0.0f, lift_dy}, other.bounds);
                        if (ceil_hit.hit && ceil_hit.toi < 1.0f && ceil_hit.normal.y < -0.5f) {
                            blocked = true;
                            break;
                        }
                    }
                }

                // 2) Sweep horizontally at the elevated height to prevent tunneling through thin walls
                if (!blocked) {
                    const umbra::math::Aabb2D step_sweep_query =
                        swept_bounds(lifted_start, {dx, 0.0f}, tuning.skin_width * 2.0f);
                    const std::size_t sweep_n =
                        grid_.query_aabb(step_sweep_query, std::span<uint32_t>{query_scratch_});
                    for (std::size_t j = 0; j < sweep_n; ++j) {
                        const StaticCollider2D& other = boxes_[query_scratch_[j]];
                        if (other.one_way) {
                            continue;
                        }
                        if (check_box.overlaps(other.bounds)) {
                            blocked = true;
                            break;
                        }
                        if (other.bounds.max_y <= lifted_start.min_y + tuning.skin_width ||
                            other.bounds.min_y >= lifted_start.max_y - tuning.skin_width) {
                            continue;
                        }
                        const SweptHit2D horiz_hit = swept_aabb_2d(lifted_start, {dx, 0.0f}, other.bounds);
                        if (horiz_hit.hit && horiz_hit.toi < 1.0f) {
                            blocked = true;
                            break;
                        }
                    }
                }

                if (!blocked) {
                    state.pos = elevated_pos;
                    stepped_up = true;
                }
            }
        }

        if (!stepped_up) {
            if (hit_idx != std::numeric_limits<uint32_t>::max()) {
                const StaticCollider2D& hit_box = boxes_[hit_idx];
                if (dx > 0.0f && hit_normal.x < -0.5f) {
                    state.pos.x = std::min(
                        state.pos.x + dx,
                        hit_box.bounds.min_x - state.half_extents.x - tuning.skin_width);
                } else if (dx < 0.0f && hit_normal.x > 0.5f) {
                    state.pos.x = std::max(
                        state.pos.x + dx,
                        hit_box.bounds.max_x + state.half_extents.x + tuning.skin_width);
                } else {
                    state.pos.x += dx * best_toi;
                }
                state.vel.x = 0.0f;
            } else {
                state.pos.x += dx;
            }
        }
    }

    // --- Axis 2: Vertical swept collision (solid + one-way platforms) ---
    state.grounded = false;
    state.on_slope = false;

    {
        const umbra::math::Aabb2D start_box = state.bounds();
        const umbra::math::Aabb2D query_box = swept_bounds(start_box, {0.0f, dy}, tuning.skin_width * 2.0f);
        const std::size_t cand_count = grid_.query_aabb(query_box, std::span<uint32_t>{query_scratch_});

        float best_toi = 1.0f;
        uint32_t hit_idx = std::numeric_limits<uint32_t>::max();
        umbra::math::Vec2 hit_normal{};

        for (std::size_t i = 0; i < cand_count; ++i) {
            const uint32_t idx = query_scratch_[i];
            const StaticCollider2D& box = boxes_[idx];

            // Ignore walls barely touching horizontally
            if (box.bounds.max_x <= start_box.min_x + tuning.skin_width ||
                box.bounds.min_x >= start_box.max_x - tuning.skin_width) {
                continue;
            }

            if (box.one_way) {
                if (state.drop_through_timer > 0u || dy > 0.0f) {
                    continue;
                }
                if (prev_bottom < box.bounds.max_y - (tuning.skin_width * 2.0f + 1e-3f)) {
                    continue;
                }
            }

            const SweptHit2D hit = swept_aabb_2d(start_box, {0.0f, dy}, box.bounds);
            if (!hit.hit) {
                continue;
            }
            if (hit.toi == 0.0f && (hit.normal.y * dy) > 0.0f) {
                continue;
            }
            if (hit.toi < best_toi) {
                best_toi = hit.toi;
                hit_idx = idx;
                hit_normal = hit.normal;
            }
        }

        if (hit_idx != std::numeric_limits<uint32_t>::max()) {
            const StaticCollider2D& hit_box = boxes_[hit_idx];
            if (dy <= 0.0f && hit_normal.y > 0.5f) {
                state.pos.y = hit_box.bounds.max_y + state.half_extents.y;
                state.vel.y = 0.0f;
                state.grounded = true;
                state.jump_cut_applied = false;
            } else if (dy > 0.0f && hit_normal.y < -0.5f) {
                state.pos.y = hit_box.bounds.min_y - state.half_extents.y - tuning.skin_width;
                state.vel.y = std::min(state.vel.y, 0.0f);
            } else {
                state.pos.y += dy * best_toi;
            }
        } else {
            state.pos.y += dy;
        }
    }

    // --- Axis 3: Walkable slopes + downward ground-snapping (best slope + ceiling clearance) ---
    if (state.vel.y <= 0.0f && !slopes_.empty()) {
        const float foot_y = state.pos.y - state.half_extents.y;
        const float vertical_reach = tuning.slope_snap_distance + std::abs(dy) + 0.15f;

        bool found_slope = false;
        float best_sy = 0.0f;
        float best_dist = std::numeric_limits<float>::infinity();

        for (const SlopeCollider2D& slope : slopes_) {
            if (!is_walkable_slope(slope, min_slope_normal_y)) {
                continue;
            }
            if (state.pos.x < slope.a.x || state.pos.x > slope.b.x) {
                continue;
            }

            const float sy = slope.surface_y_at(state.pos.x);

            // Landing on or climbing up the slope without warping from underneath
            const bool penetrating =
                (foot_y <= sy + tuning.skin_width) &&
                (prev_bottom >= sy - vertical_reach);

            // Ground-snapping while descending so character stays glued to stairs/ramps
            const bool descending_snap =
                was_grounded && !state.grounded &&
                (foot_y > sy) &&
                ((foot_y - sy) <= tuning.slope_snap_distance);

            if (penetrating || descending_snap) {
                const float dist = std::abs(foot_y - sy);
                if (!found_slope || dist < best_dist) {
                    found_slope = true;
                    best_dist = dist;
                    best_sy = sy;
                }
            }
        }

        if (found_slope) {
            float target_y = best_sy + state.half_extents.y;
            bool ceiling_blocked = false;

            // Clamp upward slope snap against low solid ceilings so character never clips overhead
            if (target_y > state.pos.y) {
                const umbra::math::Aabb2D cur_box = state.bounds();
                const float rise_dy = target_y - state.pos.y;
                const umbra::math::Aabb2D ceil_query =
                    swept_bounds(cur_box, {0.0f, rise_dy}, tuning.skin_width * 2.0f);
                const std::size_t ceil_n = grid_.query_aabb(ceil_query, std::span<uint32_t>{query_scratch_});

                float min_ceil_y = target_y;
                for (std::size_t i = 0; i < ceil_n; ++i) {
                    const StaticCollider2D& box = boxes_[query_scratch_[i]];
                    if (box.one_way) {
                        continue;
                    }
                    if (box.bounds.max_x <= cur_box.min_x + tuning.skin_width ||
                        box.bounds.min_x >= cur_box.max_x - tuning.skin_width) {
                        continue;
                    }
                    const SweptHit2D ceil_hit = swept_aabb_2d(cur_box, {0.0f, rise_dy}, box.bounds);
                    if (ceil_hit.hit && ceil_hit.toi < 1.0f && ceil_hit.normal.y < -0.5f) {
                        const float max_allowed_y = box.bounds.min_y - state.half_extents.y - tuning.skin_width;
                        if (max_allowed_y < min_ceil_y) {
                            min_ceil_y = max_allowed_y;
                            ceiling_blocked = true;
                        }
                    }
                }

                if (ceiling_blocked) {
                    if (min_ceil_y < best_sy + state.half_extents.y - tuning.skin_width) {
                        // Pinch point under low ceiling: revert horizontal advance onto the tighter ramp spot
                        state.pos.x = state.prev_pos.x;
                        state.vel.x = 0.0f;
                    }
                    target_y = std::max(state.pos.y, min_ceil_y);
                }
            }

            state.pos.y = target_y;
            state.vel.y = 0.0f;
            state.grounded = true;
            state.on_slope = true;
            state.jump_cut_applied = false;
        }
    }

    // Smooth exit from descending slope onto flat ground within snap distance
    if (was_on_slope && !state.grounded && state.vel.y <= 0.0f) {
        const umbra::math::Aabb2D snap_box = state.bounds();
        const float snap_dy = -tuning.slope_snap_distance;
        const umbra::math::Aabb2D query_box = swept_bounds(snap_box, {0.0f, snap_dy}, tuning.skin_width);
        const std::size_t cand_count = grid_.query_aabb(query_box, std::span<uint32_t>{query_scratch_});

        float best_toi = 1.0f;
        uint32_t hit_idx = std::numeric_limits<uint32_t>::max();
        for (std::size_t i = 0; i < cand_count; ++i) {
            const uint32_t idx = query_scratch_[i];
            const StaticCollider2D& box = boxes_[idx];
            if (box.one_way && state.drop_through_timer > 0u) {
                continue;
            }
            if (box.bounds.max_x <= snap_box.min_x + tuning.skin_width ||
                box.bounds.min_x >= snap_box.max_x - tuning.skin_width) {
                continue;
            }
            const SweptHit2D hit = swept_aabb_2d(snap_box, {0.0f, snap_dy}, box.bounds);
            if (hit.hit && hit.normal.y > 0.5f && hit.toi < best_toi) {
                best_toi = hit.toi;
                hit_idx = idx;
            }
        }
        if (hit_idx != std::numeric_limits<uint32_t>::max()) {
            state.pos.y = boxes_[hit_idx].bounds.max_y + state.half_extents.y;
            state.vel.y = 0.0f;
            state.grounded = true;
            state.jump_cut_applied = false;
        }
    }

    if (state.grounded) {
        state.coyote_timer = tuning.coyote_ticks;
    }
}

} // namespace umbra::physics
