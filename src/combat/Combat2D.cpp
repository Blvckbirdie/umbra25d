#include "umbra/combat/Combat2D.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace umbra::combat {

namespace {

inline constexpr float kSimHz = 120.0f;
inline constexpr float kHitFlashDecayPerSec = 6.0f;
inline constexpr uint16_t kPlayerMercyInvulnTicks = 36u; // 300 ms at 120 Hz

inline constexpr std::array<AttackFrameData, 8> kMoveTable = {{
    // None
    {
        AttackMoveId::None,
        0u, 0u, 0u, 0u, 0u,
        0.0f,
        {0.0f, 0.0f},
        {0.0f, 0.0f},
        {0.0f, 0.0f},
        true
    },
    // Light1: crisp opener
    {
        AttackMoveId::Light1,
        8u, 10u, 14u, 14u, 4u,
        14.0f,
        {3.2f, 1.4f},
        {0.95f, 0.10f},
        {0.72f, 0.48f},
        true
    },
    // Light2: fast horizontal follow-up
    {
        AttackMoveId::Light2,
        7u, 10u, 16u, 16u, 5u,
        18.0f,
        {4.2f, 2.0f},
        {1.05f, 0.12f},
        {0.82f, 0.55f},
        true
    },
    // HeavyFinisher: wide cleave with strong knockback and heavy hitstop
    {
        AttackMoveId::HeavyFinisher,
        14u, 12u, 24u, 0u, 8u,
        32.0f,
        {8.8f, 5.2f},
        {1.25f, 0.18f},
        {1.05f, 0.70f},
        true
    },
    // AirSlash: snappy aerial arc (SoTN jump-slash)
    {
        AttackMoveId::AirSlash,
        6u, 12u, 14u, 0u, 5u,
        16.0f,
        {4.0f, 2.6f},
        {0.90f, -0.05f},
        {0.85f, 0.65f},
        true
    },
    // StalkerLunge: enemy lunging slash with readable 200ms telegraph
    {
        AttackMoveId::StalkerLunge,
        24u, 12u, 22u, 0u, 5u,
        18.0f,
        {6.0f, 2.8f},
        {0.95f, 0.05f},
        {0.75f, 0.52f},
        false
    },
    // WardenSlam: heavy overhead slam fired immediately after AI telegraph completes (3-tick crisp release)
    {
        AttackMoveId::WardenSlam,
        3u, 14u, 36u, 0u, 9u,
        34.0f,
        {10.5f, 5.8f},
        {1.35f, -0.10f},
        {1.30f, 0.85f},
        false
    },
    // BossLunge: boss Phase 2 lunge fired immediately after BossState telegraph completes (2-tick release)
    {
        AttackMoveId::BossLunge,
        2u, 12u, 22u, 0u, 5u,
        18.0f,
        {6.0f, 2.8f},
        {0.95f, 0.05f},
        {0.75f, 0.52f},
        false
    }
}};

[[nodiscard]] constexpr uint16_t sub_sat(uint16_t value, uint16_t amount) noexcept {
    return value > amount ? static_cast<uint16_t>(value - amount) : uint16_t{0};
}

[[nodiscard]] constexpr uint16_t add_sat(uint16_t value, uint16_t amount) noexcept {
    const uint32_t sum = static_cast<uint32_t>(value) + static_cast<uint32_t>(amount);
    return sum > 65535u ? uint16_t{65535u} : static_cast<uint16_t>(sum);
}

[[nodiscard]] uint16_t dt_to_ticks(float dt) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return 0u;
    }
    const double scaled = std::min(static_cast<double>(dt) * static_cast<double>(kSimHz), 600.0);
    const long ticks = std::lround(scaled);
    return ticks > 1L ? static_cast<uint16_t>(ticks) : uint16_t{1};
}

constexpr void reset_combat(CombatComponent& combat) noexcept {
    combat.move = AttackMoveId::None;
    combat.move_tick = 0u;
    combat.combo_step = 0u;
    combat.queued_next = false;
    combat.hit_connected = false;
}

[[nodiscard]] constexpr audio::AudioCmd make_hit_sfx(
    AttackMoveId move,
    umbra::math::Vec2 pos) noexcept {
    switch (move) {
        case AttackMoveId::HeavyFinisher:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 0.95f, 135.0f, 0.18f, audio::SynthWaveform::Sawtooth, 2.5f, 24.0f);
        case AttackMoveId::WardenSlam:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 1.0f, 95.0f, 0.24f, audio::SynthWaveform::Sawtooth, 3.5f, 28.0f);
        case AttackMoveId::Light2:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 0.80f, 340.0f, 0.11f, audio::SynthWaveform::Triangle, 2.0f, 20.0f);
        case AttackMoveId::AirSlash:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 0.78f, 390.0f, 0.10f, audio::SynthWaveform::Triangle, 2.0f, 20.0f);
        case AttackMoveId::StalkerLunge:
        case AttackMoveId::BossLunge:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 0.85f, 210.0f, 0.14f, audio::SynthWaveform::Sawtooth, 2.2f, 22.0f);
        case AttackMoveId::Light1:
        case AttackMoveId::None:
        default:
            return audio::AudioCmd::play_sfx(
                pos.x, pos.y, 0.75f, 290.0f, 0.10f, audio::SynthWaveform::Triangle, 2.0f, 20.0f);
    }
}

} // namespace

const AttackFrameData& get_move_data(AttackMoveId id) noexcept {
    const auto idx = static_cast<std::size_t>(id);
    if (idx < kMoveTable.size()) {
        return kMoveTable[idx];
    }
    return kMoveTable[0];
}

bool CombatComponent::active_hitbox() const noexcept {
    if (move == AttackMoveId::None) {
        return false;
    }
    const AttackFrameData& data = get_move_data(move);
    const uint16_t active_end = static_cast<uint16_t>(data.startup_ticks + data.active_ticks);
    return move_tick >= data.startup_ticks && move_tick < active_end;
}

float CombatComponent::swing_progress() const noexcept {
    if (move == AttackMoveId::None) {
        return 0.0f;
    }
    const uint16_t total = get_move_data(move).total_ticks();
    if (total == 0u) {
        return 0.0f;
    }
    return umbra::math::saturate(static_cast<float>(move_tick) / static_cast<float>(total));
}

void CombatSystem::start_attack(
    CombatComponent& combat,
    AttackMoveId move,
    uint16_t initial_move_tick) noexcept {
    if (move == AttackMoveId::None) {
        reset_combat(combat);
        return;
    }

    const uint16_t total = get_move_data(move).total_ticks();
    combat.move = move;
    combat.move_tick = total > 0u ? std::min(initial_move_tick, total) : uint16_t{0};
    combat.attack_instance_id = next_attack_instance_id_++;
    if (next_attack_instance_id_ == 0u) {
        next_attack_instance_id_ = 1u;
    }
    combat.queued_next = false;
    combat.hit_connected = false;

    switch (move) {
        case AttackMoveId::Light1:
            combat.combo_step = 1u;
            break;
        case AttackMoveId::Light2:
            combat.combo_step = 2u;
            break;
        case AttackMoveId::HeavyFinisher:
            combat.combo_step = 3u;
            break;
        default:
            combat.combo_step = 0u;
            break;
    }
}

void CombatSystem::update_player_combat(
    CombatComponent& combat,
    physics::CharacterState2D& state,
    const physics::CharacterInput& input,
    float dt) noexcept {
    // Preserve attack input buffer even during hitstop freeze frames
    if (state.hitstop_timer > 0u) {
        if (input.attack_pressed && combat.is_attacking() &&
            get_move_data(combat.move).combo_window_ticks > 0u) {
            combat.queued_next = true;
        }
        return;
    }

    // Classic SoTN immediate backdash cancel out of cancelable attacks
    if (combat.is_attacking()) {
        const AttackFrameData& current = get_move_data(combat.move);
        const bool dash_triggered =
            state.is_backdashing() ||
            (input.backdash_pressed && state.grounded && state.backdash_cd_timer == 0u);
        if (dash_triggered && current.cancelable_by_dash) {
            reset_combat(combat);
            state.attack_timer = 0u;
            return;
        }
    }

    // Start new attack from neutral
    if (!combat.is_attacking()) {
        if (input.attack_pressed) {
            if (std::abs(input.move_x) > 0.05f) {
                state.facing = input.move_x > 0.0f ? int8_t{1} : int8_t{-1};
            }
            const AttackMoveId next_move = state.grounded ? AttackMoveId::Light1 : AttackMoveId::AirSlash;
            start_attack(combat, next_move);
            state.attack_timer = get_move_data(next_move).total_ticks();
        }
        return;
    }

    const AttackFrameData& data = get_move_data(combat.move);

    // Buffer combo follow-up during active/combo window
    if (input.attack_pressed && data.combo_window_ticks > 0u) {
        combat.queued_next = true;
    }

    const uint16_t step_ticks = dt_to_ticks(dt);
    if (step_ticks == 0u) {
        return;
    }

    combat.move_tick = add_sat(combat.move_tick, step_ticks);

    const uint16_t total = data.total_ticks();
    const uint16_t active_end = static_cast<uint16_t>(data.startup_ticks + data.active_ticks);

    // Execute buffered 3-hit combo transition (Light1 -> Light2 -> HeavyFinisher)
    if (combat.queued_next && data.combo_window_ticks > 0u) {
        const uint16_t window_start = total > data.combo_window_ticks
            ? static_cast<uint16_t>(total - data.combo_window_ticks)
            : active_end;
        const uint16_t transition_tick = std::min(active_end, window_start);

        if (combat.move_tick >= transition_tick) {
            AttackMoveId followup = AttackMoveId::None;
            if (combat.move == AttackMoveId::Light1) {
                followup = AttackMoveId::Light2;
            } else if (combat.move == AttackMoveId::Light2) {
                followup = AttackMoveId::HeavyFinisher;
            }

            if (followup != AttackMoveId::None) {
                if (std::abs(input.move_x) > 0.05f) {
                    state.facing = input.move_x > 0.0f ? int8_t{1} : int8_t{-1};
                }
                start_attack(combat, followup);
                state.attack_timer = get_move_data(followup).total_ticks();
                return;
            }
        }
    }

    // Classic SoTN AirSlash landing cancel once active frames finish
    if (combat.move == AttackMoveId::AirSlash && state.grounded && combat.move_tick >= active_end) {
        reset_combat(combat);
        state.attack_timer = 0u;
        return;
    }

    if (combat.move_tick >= total) {
        reset_combat(combat);
        state.attack_timer = 0u;
    } else {
        state.attack_timer = static_cast<uint16_t>(total - combat.move_tick);
    }
}

void CombatSystem::tick_hurtbox(Hurtbox2D& hurtbox, float dt) const noexcept {
    const uint16_t step_ticks = dt_to_ticks(dt);
    if (step_ticks == 0u) {
        return;
    }

    hurtbox.invuln_ticks = sub_sat(hurtbox.invuln_ticks, step_ticks);
    hurtbox.hitstun_ticks = sub_sat(hurtbox.hitstun_ticks, step_ticks);
    const float safe_dt = std::min(dt, 5.0f);
    hurtbox.hit_flash = std::max(0.0f, hurtbox.hit_flash - safe_dt * kHitFlashDecayPerSec);
}

void CombatSystem::tick_combat(
    CombatComponent& combat,
    Hurtbox2D& hurtbox,
    float dt) noexcept {
    const uint16_t step_ticks = dt_to_ticks(dt);
    if (step_ticks == 0u) {
        return;
    }

    tick_hurtbox(hurtbox, dt);

    if (combat.is_attacking()) {
        combat.move_tick = add_sat(combat.move_tick, step_ticks);
        if (combat.move_tick >= get_move_data(combat.move).total_ticks()) {
            reset_combat(combat);
        }
    }
}

umbra::math::Aabb2D CombatSystem::compute_active_hitbox(
    const CombatComponent& combat,
    const physics::CharacterState2D& state) const noexcept {
    if (!combat.active_hitbox()) {
        return {};
    }

    const AttackFrameData& data = get_move_data(combat.move);
    const float dir = state.facing >= 0 ? 1.0f : -1.0f;
    const umbra::math::Vec2 center{
        state.pos.x + data.hitbox_offset.x * dir,
        state.pos.y + data.hitbox_offset.y
    };
    return umbra::math::Aabb2D::from_center_extents(center, data.hitbox_half_extents);
}

void CombatSystem::resolve_hits(
    std::span<const CombatActorRef> actors,
    std::vector<CombatHitEvent>& out_events,
    audio::AudioCommandQueue<256>* audio_queue) {
    out_events.clear();

    for (const CombatActorRef& attacker : actors) {
        if (attacker.state == nullptr || attacker.combat == nullptr || attacker.hurtbox == nullptr) {
            continue;
        }
        if (!attacker.hurtbox->alive() || !attacker.combat->active_hitbox()) {
            continue;
        }

        const umbra::math::Aabb2D hitbox = compute_active_hitbox(*attacker.combat, *attacker.state);
        const AttackFrameData& move_data = get_move_data(attacker.combat->move);
        const uint32_t instance_id = attacker.combat->attack_instance_id;
        const float dir = attacker.state->facing >= 0 ? 1.0f : -1.0f;

        for (const CombatActorRef& defender : actors) {
            if (defender.entity == attacker.entity) {
                continue;
            }
            if (defender.state == nullptr || defender.hurtbox == nullptr) {
                continue;
            }
            if (!defender.hurtbox->alive()) {
                continue;
            }
            if (defender.hurtbox->team == attacker.hurtbox->team) {
                continue;
            }
            if (defender.hurtbox->has_recent_hit(instance_id)) {
                continue;
            }

            const umbra::math::Aabb2D hurtbox = defender.hurtbox->bounds(defender.state->pos);
            if (!hitbox.overlaps(hurtbox)) {
                continue;
            }

            const umbra::math::Vec2 contact_pos{
                0.5f * (std::max(hitbox.min_x, hurtbox.min_x) + std::min(hitbox.max_x, hurtbox.max_x)),
                0.5f * (std::max(hitbox.min_y, hurtbox.min_y) + std::min(hitbox.max_y, hurtbox.max_y))
            };

            // Mark swing instance in fixed ring buffer so simultaneous attackers never reset deduplication
            defender.hurtbox->record_hit_instance(instance_id);

            const bool invuln_iframes = defender.state->is_invulnerable();
            const bool invuln_mercy = defender.hurtbox->invuln_ticks > 0u;
            if (invuln_iframes || invuln_mercy) {
                const bool perfect_dodge = invuln_iframes && !invuln_mercy;
                out_events.push_back(CombatHitEvent{
                    attacker.entity,
                    defender.entity,
                    attacker.combat->move,
                    contact_pos,
                    {0.0f, 0.0f},
                    0.0f,
                    0u,
                    perfect_dodge
                });

                if (perfect_dodge && audio_queue != nullptr) {
                    [[maybe_unused]] const bool pushed = audio_queue->push(
                        audio::AudioCmd::play_sfx(
                            contact_pos.x,
                            contact_pos.y,
                            0.75f,
                            880.0f,
                            0.12f,
                            audio::SynthWaveform::Triangle,
                            2.5f,
                            22.0f));
                }
                continue;
            }

            attacker.combat->hit_connected = true;

            const umbra::math::Vec2 kb{move_data.knockback.x * dir, move_data.knockback.y};
            defender.hurtbox->hp = std::max(0.0f, defender.hurtbox->hp - move_data.damage);
            defender.state->vel.x = kb.x;
            defender.state->vel.y = std::max(defender.state->vel.y, kb.y);
            if (kb.y > 0.5f) {
                defender.state->grounded = false;
                defender.state->on_slope = false;
            }

            const uint16_t hitstun = std::max<uint16_t>(
                10u,
                static_cast<uint16_t>(move_data.hitstop_ticks * 3u));
            defender.hurtbox->hitstun_ticks = std::max(defender.hurtbox->hitstun_ticks, hitstun);
            defender.hurtbox->hit_flash = 1.0f;

            // Player gets post-hit mercy i-frames; enemies stay combo-able across distinct swings
            if (defender.hurtbox->team == 0u) {
                defender.hurtbox->invuln_ticks = std::max(
                    defender.hurtbox->invuln_ticks,
                    kPlayerMercyInvulnTicks);
            }

            attacker.state->hitstop_timer = std::max(
                attacker.state->hitstop_timer,
                move_data.hitstop_ticks);
            defender.state->hitstop_timer = std::max(
                defender.state->hitstop_timer,
                move_data.hitstop_ticks);

            out_events.push_back(CombatHitEvent{
                attacker.entity,
                defender.entity,
                attacker.combat->move,
                contact_pos,
                kb,
                move_data.damage,
                move_data.hitstop_ticks,
                false
            });

            if (audio_queue != nullptr) {
                [[maybe_unused]] const bool pushed = audio_queue->push(
                    make_hit_sfx(attacker.combat->move, contact_pos));
            }
        }
    }
}

} // namespace umbra::combat
