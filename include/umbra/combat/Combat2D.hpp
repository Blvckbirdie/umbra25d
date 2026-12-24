#pragma once

#include "umbra/audio/Audio2D.hpp"
#include "umbra/ecs/Ecs.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace umbra::combat {

enum class AttackMoveId : uint8_t {
    None = 0,
    Light1,
    Light2,
    HeavyFinisher,
    AirSlash,
    StalkerLunge,
    WardenSlam,
    BossLunge
};

struct AttackFrameData {
    AttackMoveId id = AttackMoveId::None;
    uint16_t startup_ticks = 0;
    uint16_t active_ticks = 0;
    uint16_t recovery_ticks = 0;
    uint16_t combo_window_ticks = 0;
    uint16_t hitstop_ticks = 0;
    float damage = 0.0f;
    umbra::math::Vec2 knockback{};
    umbra::math::Vec2 hitbox_offset{};
    umbra::math::Vec2 hitbox_half_extents{};
    bool cancelable_by_dash = true;

    [[nodiscard]] constexpr uint16_t total_ticks() const noexcept {
        return static_cast<uint16_t>(startup_ticks + active_ticks + recovery_ticks);
    }
};

[[nodiscard]] const AttackFrameData& get_move_data(AttackMoveId id) noexcept;

struct Hurtbox2D {
    static constexpr std::size_t kRecentHitCapacity = 4u;

    umbra::math::Vec2 half_extents{0.38f, 0.88f};
    float hp = 100.0f;
    float max_hp = 100.0f;
    uint16_t invuln_ticks = 0;
    uint16_t hitstun_ticks = 0;
    float hit_flash = 0.0f;
    std::array<uint32_t, kRecentHitCapacity> recent_hit_instances{};
    uint8_t recent_hit_cursor = 0;
    uint8_t team = 0; // 0 = player, 1 = enemy

    [[nodiscard]] constexpr bool alive() const noexcept {
        return hp > 0.0f;
    }

    [[nodiscard]] constexpr bool has_recent_hit(uint32_t instance_id) const noexcept {
        if (instance_id == 0u) {
            return false;
        }
        for (uint32_t id : recent_hit_instances) {
            if (id == instance_id) {
                return true;
            }
        }
        return false;
    }

    constexpr void record_hit_instance(uint32_t instance_id) noexcept {
        if (instance_id == 0u) {
            return;
        }
        recent_hit_instances[recent_hit_cursor % kRecentHitCapacity] = instance_id;
        recent_hit_cursor = static_cast<uint8_t>((recent_hit_cursor + 1u) % kRecentHitCapacity);
    }

    [[nodiscard]] constexpr umbra::math::Aabb2D bounds(umbra::math::Vec2 pos) const noexcept {
        return umbra::math::Aabb2D::from_center_extents(pos, half_extents);
    }
};

struct CombatComponent {
    AttackMoveId move = AttackMoveId::None;
    uint16_t move_tick = 0;
    uint32_t attack_instance_id = 0;
    uint8_t combo_step = 0;
    bool queued_next = false;
    bool hit_connected = false;

    [[nodiscard]] bool active_hitbox() const noexcept;

    [[nodiscard]] constexpr bool is_attacking() const noexcept {
        return move != AttackMoveId::None;
    }

    [[nodiscard]] float swing_progress() const noexcept;
};

struct CombatHitEvent {
    umbra::ecs::Entity attacker = umbra::ecs::kNullEntity;
    umbra::ecs::Entity defender = umbra::ecs::kNullEntity;
    AttackMoveId move = AttackMoveId::None;
    umbra::math::Vec2 contact_pos{};
    umbra::math::Vec2 knockback{};
    float damage = 0.0f;
    uint16_t hitstop_ticks = 0;
    bool dodged_via_iframes = false;
};

struct CombatActorRef {
    umbra::ecs::Entity entity = umbra::ecs::kNullEntity;
    physics::CharacterState2D* state = nullptr;
    CombatComponent* combat = nullptr;
    Hurtbox2D* hurtbox = nullptr;
};

class CombatSystem {
public:
    CombatSystem() noexcept = default;

    void start_attack(
        CombatComponent& combat,
        AttackMoveId move,
        uint16_t initial_move_tick = 0u) noexcept;

    void update_player_combat(
        CombatComponent& combat,
        physics::CharacterState2D& state,
        const physics::CharacterInput& input,
        float dt) noexcept;

    void tick_hurtbox(Hurtbox2D& hurtbox, float dt) const noexcept;

    void tick_combat(
        CombatComponent& combat,
        Hurtbox2D& hurtbox,
        float dt) noexcept;

    [[nodiscard]] umbra::math::Aabb2D compute_active_hitbox(
        const CombatComponent& combat,
        const physics::CharacterState2D& state) const noexcept;

    void resolve_hits(
        std::span<const CombatActorRef> actors,
        std::vector<CombatHitEvent>& out_events,
        audio::AudioCommandQueue<256>* audio_queue = nullptr);

private:
    uint32_t next_attack_instance_id_ = 1u;
};

} // namespace umbra::combat
