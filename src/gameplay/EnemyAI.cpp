#include "umbra/gameplay/EnemyAI.hpp"

#include <cmath>

namespace umbra::gameplay {

namespace {

inline constexpr std::uint16_t kIdlePatrolPauseTicks = 45u;
inline constexpr float kPatrolMoveScale = 0.45f;
inline constexpr float kAggroHysteresisMult = 1.35f;
inline constexpr float kAttackVerticalTolerance = 2.2f;

[[nodiscard]] constexpr float facing_from_state(const physics::CharacterState2D& self) noexcept {
    return self.facing < 0 ? -1.0f : 1.0f;
}

[[nodiscard]] constexpr std::uint16_t post_recover_cooldown(EnemyArchetype archetype) noexcept {
    return archetype == EnemyArchetype::ArmoredWarden ? 40u : 22u;
}

} // namespace

EnemyAIComponent make_shadow_stalker_ai(float spawn_x) noexcept {
    EnemyAIComponent ai{};
    ai.archetype = EnemyArchetype::ShadowStalker;
    ai.state = AIState::Patrol;
    ai.state_ticks = 0u;
    ai.telegraph_duration = 24u;
    ai.attack_duration = 14u;
    ai.recover_duration = 26u;
    ai.cooldown_ticks = 0u;
    ai.aggro_range = 8.5f;
    ai.attack_range = 2.2f;
    ai.move_speed = 4.4f;
    ai.patrol_origin_x = spawn_x;
    ai.patrol_radius = 2.8f;
    ai.patrol_dir = 1.0f;
    return ai;
}

EnemyAIComponent make_armored_warden_ai(float spawn_x) noexcept {
    EnemyAIComponent ai{};
    ai.archetype = EnemyArchetype::ArmoredWarden;
    ai.state = AIState::Patrol;
    ai.state_ticks = 0u;
    ai.telegraph_duration = 48u;
    ai.attack_duration = 22u;
    ai.recover_duration = 44u;
    ai.cooldown_ticks = 0u;
    ai.aggro_range = 7.5f;
    ai.attack_range = 2.8f;
    ai.move_speed = 2.1f;
    ai.patrol_origin_x = spawn_x;
    ai.patrol_radius = 2.0f;
    ai.patrol_dir = 1.0f;
    return ai;
}

EnemyAIOutput update_enemy_ai(
    EnemyAIComponent& ai,
    const physics::CharacterState2D& self,
    bool alive,
    bool in_hitstun,
    umbra::math::Vec2 target_pos) noexcept {
    const float current_facing = facing_from_state(self);
    EnemyAIOutput out{};
    out.desired_facing = current_facing;

    if (ai.cooldown_ticks > 0u) {
        --ai.cooldown_ticks;
    }

    if (!alive) {
        if (ai.state != AIState::Dead) {
            ai.state = AIState::Dead;
            ai.state_ticks = 0u;
        } else if (ai.state_ticks < 65535u) {
            ++ai.state_ticks;
        }
        return out;
    }

    if (in_hitstun) {
        if (ai.state != AIState::Hitstun) {
            ai.state = AIState::Hitstun;
            ai.state_ticks = 0u;
        } else if (ai.state_ticks < 65535u) {
            ++ai.state_ticks;
        }
        return out;
    }

    const float dx = target_pos.x - self.pos.x;
    const float dy = target_pos.y - self.pos.y;
    const float abs_dx = std::abs(dx);
    const float abs_dy = std::abs(dy);
    const float dist_sq = dx * dx + dy * dy;
    const float aggro_sq = ai.aggro_range * ai.aggro_range;
    const float lose_aggro_range = ai.aggro_range * kAggroHysteresisMult;
    const float lose_aggro_sq = lose_aggro_range * lose_aggro_range;

    const float dir_to_target = dx >= 0.0f ? 1.0f : -1.0f;
    const bool in_aggro = dist_sq <= aggro_sq;
    const bool in_attack = (abs_dx <= ai.attack_range) && (abs_dy <= kAttackVerticalTolerance);

    if (ai.state == AIState::Hitstun || ai.state == AIState::Dead) {
        ai.state = in_aggro ? AIState::Chase : AIState::Patrol;
        ai.state_ticks = 0u;
    }

    switch (ai.state) {
        case AIState::Idle: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            if (in_aggro) {
                ai.state = AIState::Chase;
                ai.state_ticks = 0u;
                out.desired_facing = dir_to_target;
                out.move_x = in_attack ? 0.0f : dir_to_target;
            } else if (ai.state_ticks >= kIdlePatrolPauseTicks) {
                ai.state = AIState::Patrol;
                ai.state_ticks = 0u;
            }
            break;
        }

        case AIState::Patrol: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            if (in_aggro) {
                ai.state = AIState::Chase;
                ai.state_ticks = 0u;
                out.desired_facing = dir_to_target;
                out.move_x = in_attack ? 0.0f : dir_to_target;
                break;
            }

            const float min_x = ai.patrol_origin_x - ai.patrol_radius;
            const float max_x = ai.patrol_origin_x + ai.patrol_radius;
            if (ai.patrol_dir >= 0.0f && self.pos.x >= max_x) {
                ai.patrol_dir = -1.0f;
                ai.state = AIState::Idle;
                ai.state_ticks = 0u;
                out.desired_facing = ai.patrol_dir;
                out.move_x = 0.0f;
            } else if (ai.patrol_dir < 0.0f && self.pos.x <= min_x) {
                ai.patrol_dir = 1.0f;
                ai.state = AIState::Idle;
                ai.state_ticks = 0u;
                out.desired_facing = ai.patrol_dir;
                out.move_x = 0.0f;
            } else {
                const float sign = ai.patrol_dir < 0.0f ? -1.0f : 1.0f;
                out.desired_facing = sign;
                out.move_x = sign * kPatrolMoveScale;
            }
            break;
        }

        case AIState::Chase: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            out.desired_facing = dir_to_target;

            if (dist_sq > lose_aggro_sq) {
                ai.state = AIState::Patrol;
                ai.state_ticks = 0u;
                out.move_x = 0.0f;
            } else if (in_attack && ai.cooldown_ticks == 0u) {
                ai.state = AIState::Telegraph;
                ai.state_ticks = 0u;
                out.move_x = 0.0f;
                out.telegraph_ratio = 0.0f;
            } else if (in_attack) {
                out.move_x = 0.0f;
            } else {
                out.move_x = dir_to_target;
            }
            break;
        }

        case AIState::Telegraph: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            // Track target during first half of telegraph, then commit facing so player can dodge behind.
            const std::uint16_t track_cutoff = static_cast<std::uint16_t>(ai.telegraph_duration / 2u);
            out.desired_facing = (ai.state_ticks <= track_cutoff) ? dir_to_target : current_facing;
            out.move_x = 0.0f;

            const float denom = ai.telegraph_duration > 0u ? static_cast<float>(ai.telegraph_duration) : 1.0f;
            out.telegraph_ratio = umbra::math::saturate(static_cast<float>(ai.state_ticks) / denom);

            if (ai.state_ticks >= ai.telegraph_duration) {
                ai.state = AIState::Attack;
                ai.state_ticks = 0u;
                out.trigger_attack = true;
                out.telegraph_ratio = 1.0f;
            }
            break;
        }

        case AIState::Attack: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            out.desired_facing = current_facing;
            out.move_x = 0.0f;
            if (ai.state_ticks >= ai.attack_duration) {
                ai.state = AIState::Recover;
                ai.state_ticks = 0u;
            }
            break;
        }

        case AIState::Recover: {
            if (ai.state_ticks < 65535u) {
                ++ai.state_ticks;
            }
            out.desired_facing = current_facing;
            out.move_x = 0.0f;
            if (ai.state_ticks >= ai.recover_duration) {
                ai.cooldown_ticks = post_recover_cooldown(ai.archetype);
                ai.state = in_aggro ? AIState::Chase : AIState::Patrol;
                ai.state_ticks = 0u;
            }
            break;
        }

        case AIState::Hitstun:
        case AIState::Dead:
            break;
    }

    return out;
}

} // namespace umbra::gameplay
