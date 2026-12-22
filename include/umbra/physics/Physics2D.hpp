#pragma once

#include "umbra/math/Math.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace umbra::physics {

struct SoTNTuning {
    float gravity_up = -36.0f;
    float apex_vel_threshold = 1.2f;
    float apex_gravity_mult = 0.75f;
    float gravity_down = -52.0f;
    float terminal_vel = -18.0f;
    float jump_impulse = 13.7f;
    float jump_cut_mult = 0.45f;
    float max_run_speed = 5.5f;
    float ground_accel = 65.0f;
    float ground_decel = 90.0f;
    float air_accel = 42.0f;
    float air_decel = 28.0f;
    uint16_t coyote_ticks = 10;
    uint16_t jump_buffer_ticks = 12;
    float backdash_speed = 11.5f;
    uint16_t backdash_ticks = 24;
    uint16_t backdash_iframes = 12;
    uint16_t backdash_cooldown = 18;
    uint16_t drop_through_ticks = 14;
    uint16_t hitstop_ticks = 5;
    float skin_width = 0.005f;
    uint16_t backdash_decay_ticks = 6;
    uint16_t attack_ticks = 18;
    float slope_snap_distance = 0.35f;
    float step_up_height = 0.25f;
    float max_slope_degrees = 50.0f;
};

struct CharacterInput {
    float move_x = 0.0f;
    bool jump_held = false;
    bool jump_pressed = false;
    bool jump_released = false;
    bool down_held = false;
    bool backdash_pressed = false;
    bool attack_pressed = false;
};

struct CharacterState2D {
    umbra::math::Vec2 pos{};
    umbra::math::Vec2 prev_pos{};
    umbra::math::Vec2 vel{};
    umbra::math::Vec2 half_extents{0.375f, 0.75f};
    int8_t facing = 1;
    bool grounded = false;
    bool on_slope = false;
    uint16_t coyote_timer = 0;
    uint16_t jump_buffer_timer = 0;
    uint16_t backdash_timer = 0;
    uint16_t iframe_timer = 0;
    uint16_t backdash_cd_timer = 0;
    uint16_t drop_through_timer = 0;
    uint16_t hitstop_timer = 0;
    uint16_t attack_timer = 0;
    bool jump_cut_applied = false;

    [[nodiscard]] constexpr umbra::math::Aabb2D bounds() const noexcept {
        return umbra::math::Aabb2D::from_center_extents(pos, half_extents);
    }

    [[nodiscard]] constexpr bool is_invulnerable() const noexcept {
        return iframe_timer > 0;
    }

    [[nodiscard]] constexpr bool is_backdashing() const noexcept {
        return backdash_timer > 0;
    }
};

struct StaticCollider2D {
    umbra::math::Aabb2D bounds{};
    bool one_way = false;
    uint32_t layer = 1;
};

struct SlopeCollider2D {
    umbra::math::Vec2 a{};
    umbra::math::Vec2 b{};
    uint32_t layer = 1;

    [[nodiscard]] static constexpr SlopeCollider2D make(
        umbra::math::Vec2 p0,
        umbra::math::Vec2 p1,
        uint32_t layer_mask = 1) noexcept {
        if (p0.x <= p1.x) {
            return {p0, p1, layer_mask};
        }
        return {p1, p0, layer_mask};
    }

    [[nodiscard]] constexpr float surface_y_at(float x) const noexcept {
        const float dx = b.x - a.x;
        if (dx <= 1e-6f) {
            return a.y;
        }
        const float t = umbra::math::saturate((x - a.x) / dx);
        return umbra::math::lerp(a.y, b.y, t);
    }

    [[nodiscard]] umbra::math::Vec2 tangent() const noexcept {
        return umbra::math::normalize(b - a);
    }

    [[nodiscard]] umbra::math::Vec2 normal() const noexcept {
        const umbra::math::Vec2 t = tangent();
        return {-t.y, t.x};
    }

    [[nodiscard]] constexpr umbra::math::Aabb2D bounds() const noexcept {
        return {
            a.x < b.x ? a.x : b.x,
            a.y < b.y ? a.y : b.y,
            a.x > b.x ? a.x : b.x,
            a.y > b.y ? a.y : b.y
        };
    }
};

struct SweptHit2D {
    bool hit = false;
    float toi = 1.0f;
    umbra::math::Vec2 normal{};
};

[[nodiscard]] SweptHit2D swept_aabb_2d(
    const umbra::math::Aabb2D& moving,
    umbra::math::Vec2 delta,
    const umbra::math::Aabb2D& target) noexcept;

class SpatialHashGrid {
public:
    explicit SpatialHashGrid(
        float cell_size = 2.0f,
        uint32_t table_size = 1024,
        uint32_t initial_body_capacity = 256);

    void clear_and_build(std::span<const umbra::math::Aabb2D> bodies);

    void query_aabb(
        const umbra::math::Aabb2D& query,
        std::vector<uint32_t>& out_indices) const;

    [[nodiscard]] std::size_t query_aabb(
        const umbra::math::Aabb2D& query,
        std::span<uint32_t> out_buffer) const noexcept;

    [[nodiscard]] float cell_size() const noexcept { return cell_size_; }
    [[nodiscard]] uint32_t table_size() const noexcept { return table_size_; }
    [[nodiscard]] uint32_t body_count() const noexcept { return body_count_; }

private:
    [[nodiscard]] constexpr uint32_t hash_cell(int32_t cx, int32_t cy) const noexcept {
        const uint32_t ux = static_cast<uint32_t>(cx) * 73856093u;
        const uint32_t uy = static_cast<uint32_t>(cy) * 19349663u;
        return (ux ^ uy) & mask_;
    }

    [[nodiscard]] int32_t world_to_cell(float coord) const noexcept;
    void advance_epoch() const noexcept;

    float cell_size_ = 2.0f;
    float inv_cell_size_ = 0.5f;
    uint32_t table_size_ = 1024;
    uint32_t mask_ = 1023;
    uint32_t body_count_ = 0;

    std::vector<uint32_t> cell_counts_;
    std::vector<uint32_t> cell_offsets_;
    std::vector<uint32_t> write_cursors_;
    std::vector<uint32_t> entries_;

    // Structure-of-Arrays cache for exact overlap filtering after hash lookup
    std::vector<float> min_x_;
    std::vector<float> min_y_;
    std::vector<float> max_x_;
    std::vector<float> max_y_;

    mutable std::vector<uint32_t> seen_epoch_;
    mutable uint32_t query_epoch_ = 0;
};

class PhysicsWorld2D {
public:
    explicit PhysicsWorld2D(float grid_cell_size = 2.0f, uint32_t initial_capacity = 256);

    uint32_t add_box(
        const umbra::math::Aabb2D& bounds,
        bool one_way = false,
        uint32_t layer = 1);

    uint32_t add_static_collider(const StaticCollider2D& collider);

    uint32_t add_slope(
        umbra::math::Vec2 a,
        umbra::math::Vec2 b,
        uint32_t layer = 1);

    uint32_t add_slope(const SlopeCollider2D& slope);

    void clear();
    void rebuild_broadphase();

    void trigger_hitstop(CharacterState2D& state, uint16_t ticks) const noexcept;

    void step_character(
        CharacterState2D& state,
        const CharacterInput& input,
        const SoTNTuning& tuning,
        float dt);

    [[nodiscard]] std::span<const StaticCollider2D> boxes() const noexcept { return boxes_; }
    [[nodiscard]] std::span<const SlopeCollider2D> slopes() const noexcept { return slopes_; }
    [[nodiscard]] const SpatialHashGrid& broadphase() const noexcept { return grid_; }

private:
    [[nodiscard]] bool is_standing_on_one_way(
        const CharacterState2D& state,
        const SoTNTuning& tuning) const noexcept;

    [[nodiscard]] const SlopeCollider2D* find_supporting_slope(
        const CharacterState2D& state,
        float tolerance) const noexcept;

    std::vector<StaticCollider2D> boxes_;
    std::vector<umbra::math::Aabb2D> box_bounds_;
    std::vector<SlopeCollider2D> slopes_;
    SpatialHashGrid grid_;
    bool grid_dirty_ = true;

    mutable std::vector<uint32_t> query_scratch_;
};

} // namespace umbra::physics
