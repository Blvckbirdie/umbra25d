#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <cstdint>

namespace umbra::gameplay {

enum class EnemyArchetype : std::uint8_t {
    ShadowStalker = 0,
    ArmoredWarden = 1
};

enum class AIState : std::uint8_t {
    Idle = 0,
    Patrol,
    Chase,
    Telegraph,
    Attack,
    Recover,
    Hitstun,
    Dead
};

struct EnemyAIComponent {
    EnemyArchetype archetype = EnemyArchetype::ShadowStalker;
    AIState state = AIState::Patrol;
    std::uint16_t state_ticks = 0u;
    std::uint16_t telegraph_duration = 24u;
    std::uint16_t attack_duration = 14u;
    std::uint16_t recover_duration = 26u;
    std::uint16_t cooldown_ticks = 0u;
    float aggro_range = 8.5f;
    float attack_range = 2.2f;
    float move_speed = 4.4f;
    float patrol_origin_x = 0.0f;
    float patrol_radius = 2.8f;
    float patrol_dir = 1.0f;
};

struct EnemyAIOutput {
    float move_x = 0.0f;
    float desired_facing = 1.0f;
    bool trigger_attack = false;
    float telegraph_ratio = 0.0f;
};

[[nodiscard]] EnemyAIComponent make_shadow_stalker_ai(float spawn_x) noexcept;
[[nodiscard]] EnemyAIComponent make_armored_warden_ai(float spawn_x) noexcept;

[[nodiscard]] EnemyAIOutput update_enemy_ai(
    EnemyAIComponent& ai,
    const physics::CharacterState2D& self,
    bool alive,
    bool in_hitstun,
    umbra::math::Vec2 target_pos) noexcept;

} // namespace umbra::gameplay
