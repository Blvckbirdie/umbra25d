#include "blood_song/GameWorld.hpp"

#include <algorithm>
#include <cmath>

namespace blood_song {

namespace {
constexpr float kGroundFloorY = 0.0f;

[[nodiscard]] float move_toward(float cur, float target, float max_delta) noexcept {
    if (cur < target) return std::min(target, cur + max_delta);
    if (cur > target) return std::max(target, cur - max_delta);
    return target;
}

[[nodiscard]] std::uint8_t canonical_hit_count(AttackKind kind) noexcept {
    switch (kind) {
        case AttackKind::Slot1CorteGiratorio:     return 4u; // ataques.json: hits_contados=4
        case AttackKind::Slot2InvestidaAprimorada: return 2u; // ataques.json: hits_contados=2
        case AttackKind::Slot4Ultimate:            return 8u; // ataques.json: hits_contados=8
        default:                                   return 1u;
    }
}

[[nodiscard]] float compute_sotn_gravity(float vy, float g_up, float g_down, float apex_thresh, float apex_mult) noexcept {
    if (std::fabs(vy) <= apex_thresh) {
        return g_up * apex_mult;
    }
    return (vy > 0.0f) ? g_up : g_down;
}

} // namespace

GameWorld::GameWorld(CanonicalCatalog catalog)
    : catalog_(std::move(catalog)) {}

void GameWorld::set_selected_hero_id(std::uint8_t hero_id) noexcept {
    selected_hero_id_ = (hero_id < 5u) ? hero_id : 0u;
    // Reset active attack/cooldowns cleanly on hero switch
    player_.attack_timer = 0.0f;
    player_.attack_hits_done = 0u;
    player_.slot_cd.fill(0.0f);
    const auto& spec = catalog_.hero(selected_hero_id_);
    const auto totals = rpg_.compute_totals();
    player_.max_hp = spec.hp_max + totals.hp_bonus;
    player_.hp = std::min(player_.hp, player_.max_hp);
    ++alaric_action_nonce_;
}

std::uint32_t GameWorld::next_rng() noexcept {
    rng_state_ = rng_state_ * 1664525u + 1013904223u;
    return rng_state_;
}

void GameWorld::start_stage(std::uint32_t stage_number) {
    stage_number_ = std::clamp(stage_number, 1u, static_cast<std::uint32_t>(catalog_.slice_stages.size()));
    const StageSpec& st = catalog_.stage(stage_number_);

    enemies_.clear();
    projectiles_.clear();
    slashes_.clear();
    floating_damages_.clear();
    offscreen_threats_.clear();

    player_ = PlayerState{};
    player_.max_hp = catalog_.alaric.hp_max;
    player_.hp = player_.max_hp;
    player_.max_aura = catalog_.alaric.aura_max;
    player_.aura = (stage_number_ >= 8u) ? 100.0f : 35.0f;
    player_.potions = 3u;
    player_.level = stage_number_;
    player_.xp = 0u;
    player_.xp_to_next = xp_for_next_level(player_.level);
    player_.x = 2.6f;
    player_.y = 0.0f;
    player_.on_ground = true;
    player_.coyote_timer = phys_.coyote_ticks;

    elapsed_s_ = 0.0f;
    hitstop_timer_ = 0.0f;
    screen_shake_ = 0.0f;
    stage_banner_timer_ = 2.1f;
    boss_intro_timer_ = 0.0f;
    camera_x_ = 6.5f;
    kills_total_ = 0u;
    hits_landed_ = 0u;
    sim_tick_count_ = 0u;
    footstep_tick_accum_ = 0u;
    ++alaric_action_nonce_;

    if (!st.boss_id.empty()) {
        room_ = RoomState{1u, 1u, 0.0f, 18.0f, false, false};
        mode_ = GameMode::BossIntro;
        boss_intro_timer_ = 1.6f;
        spawn_boss_stage10();
    } else {
        std::uint32_t max_order = 1u;
        for (const auto& w : st.waves) {
            max_order = std::max(max_order, w.order);
        }
        room_ = RoomState{1u, std::max(1u, max_order), 0.0f, 18.0f, false, false};
        mode_ = GameMode::Playing;
        spawn_room_wave(1u);
    }
}

void GameWorld::respawn_at_checkpoint(float checkpoint_x, float checkpoint_y, float hp) {
    if (enemies_.empty() && !room_.room_cleared) {
        if (!catalog_.stage(stage_number_).boss_id.empty()) {
            spawn_boss_stage10();
        } else {
            spawn_room_wave(room_.room_index);
        }
    }
    projectiles_.clear();
    slashes_.clear();
    floating_damages_.clear();

    player_.x = std::clamp(checkpoint_x, room_.room_min_x + 0.8f, room_.room_max_x - 0.8f);
    player_.y = std::max(0.0f, checkpoint_y);
    player_.vx = 0.0f;
    player_.vy = 0.0f;
    player_.on_ground = (player_.y <= kGroundFloorY);
    player_.jumps_used = 0;
    player_.coyote_timer = phys_.coyote_ticks;
    player_.jump_buffer_timer = 0u;
    player_.jump_cut_applied = false;
    player_.pending_jump_release = false;
    player_.hp = (hp > 0.0f) ? std::min(hp, player_.max_hp) : player_.max_hp;
    player_.potions = std::max(player_.potions, 1u);
    player_.dodge_timer = 0.0f;
    player_.dodge_invuln_timer = 0.0f;
    player_.attack_timer = 0.0f;
    player_.snare_timer = 0.0f;
    player_.hurt_flash_ticks = 0u;
    camera_x_ = std::clamp(player_.x + 1.4f, 6.0f, room_.room_max_x - 6.0f);
    mode_ = GameMode::Playing;
    ++alaric_action_nonce_;
}

void GameWorld::spawn_enemy(const std::string& enemy_id, float x, float hp_override) {
    const EnemySpec* spec = catalog_.find_enemy(enemy_id);
    if (spec == nullptr) return;
    EnemyEntity e{};
    e.uid = next_uid_++;
    e.spec_id = spec->id;
    e.display_name = spec->display_name;
    e.archetype = spec->archetype;
    e.is_boss = false;
    e.x = x;
    e.y = 0.0f;
    e.facing = -1.0f;
    e.max_hp = (hp_override > 0.0f) ? hp_override : spec->hp_max;
    e.hp = e.max_hp;
    e.speed = spec->speed_ms;
    e.attack_cd = spec->attack_cooldown_s;
    e.attack_timer = 0.65f + static_cast<float>(next_rng() % 100u) * 0.008f;
    e.aura_reward = spec->aura_reward;
    enemies_.push_back(std::move(e));
}

void GameWorld::spawn_room_wave(std::uint32_t room_idx) {
    const StageSpec& st = catalog_.stage(stage_number_);
    float spawn_x = 11.2f;
    for (const auto& w : st.waves) {
        if (w.order != room_idx) continue;
        for (std::uint32_t i = 0; i < w.count; ++i) {
            spawn_enemy(w.enemy_id, std::min(room_.room_max_x - 1.2f, spawn_x), w.hp_override);
            spawn_x += 1.65f;
        }
    }
    if (enemies_.empty()) {
        spawn_enemy("galho_vivo", 11.5f);
    }
    room_.room_cleared = false;
    room_.go_visible = false;
}

void GameWorld::spawn_boss_stage10() {
    const BossSpec& b = catalog_.boss_stage10();
    EnemyEntity boss{};
    boss.uid = next_uid_++;
    boss.spec_id = b.id;
    boss.display_name = b.display_name;
    boss.archetype = EnemyArchetype::Tank;
    boss.is_boss = true;
    boss.x = 13.8f;
    boss.y = 0.0f;
    boss.facing = -1.0f;
    boss.max_hp = b.hp_max;
    boss.hp = b.hp_max;
    boss.speed = 2.6f;
    boss.attack_cd = 2.2f;
    boss.attack_timer = 1.4f;
    boss.aura_reward = 0.0f;
    boss.boss_phase = 1u;
    enemies_.push_back(std::move(boss));
}

void GameWorld::emit_damage_number(float world_x, float world_y, std::int32_t dmg, bool is_crit) {
    const float sx = 960.0f + (world_x - camera_x_) * 98.0f;
    const float sy = 800.0f - world_y * 92.0f - 120.0f;
    floating_damages_.push_back(umbra::ui::FloatingDamageEntry{dmg, is_crit, sx, sy, 0.0f, 0.85f});
}

void GameWorld::try_start_attack(const FrameInput& input) {
    if (player_.is_attacking()) {
        return;
    }
    // Allow SotN dash/dodge attack-cancel after tick 4 (~33 ms)
    if (player_.is_dodging() && player_.dodge_elapsed < (4.0f * kSimFixedDt)) {
        return;
    }

    auto launch_attack = [&](AttackKind kind, float cd_slot_idx = -1.0f) {
        const AttackSpec& atk = catalog_.attack(kind);
        if (player_.aura < atk.aura_cost) {
            return false;
        }
        if (cd_slot_idx >= 0.0f) {
            const auto si = static_cast<std::size_t>(cd_slot_idx);
            if (player_.slot_cd[si] > 0.0f) return false;
            player_.slot_cd[si] = atk.cooldown_s;
        }
        player_.dodge_timer = 0.0f; // cancel dodge cleanly
        player_.aura = std::max(0.0f, player_.aura - atk.aura_cost);
        player_.active_attack = kind;
        player_.attack_duration = atk.duration_s;
        player_.attack_timer = atk.duration_s;
        player_.attack_hits_total = canonical_hit_count(kind);
        player_.attack_hits_done = 0u;
        audio_events_.slash = true;
        ++alaric_action_nonce_;

        // Forward lunge / launcher / slam momentum (Blood Song 120 Hz combat feel)
        if (kind == AttackKind::FrenteInvestida) {
            player_.vx = player_.facing * 9.8f;
        } else if (kind == AttackKind::Slot2InvestidaAprimorada) {
            player_.vx = player_.facing * 14.5f;
        } else if (kind == AttackKind::CimaLancador) {
            player_.vy = std::max(player_.vy, 12.4f); // synced with enemy launcher vy=12.8f
            player_.on_ground = false;
        } else if (kind == AttackKind::BaixoEsmagamento && player_.y > 0.1f) {
            player_.vy = phys_.terminal_vel; // -18.5 m/s immediate slam
        } else if (kind == AttackKind::Slot3ProjetilVermelho) {
            projectiles_.push_back(BloodProjectile{
                player_.x + player_.facing * 1.1f,
                player_.y + 0.9f,
                player_.facing * 15.5f,
                atk.damage,
                1.1f,
                true,
                true,
            });
        } else if (kind == AttackKind::Slot4Ultimate) {
            screen_shake_ = 1.0f;
            projectiles_.push_back(BloodProjectile{
                player_.x + player_.facing * 1.2f,
                0.9f,
                player_.facing * 18.0f,
                atk.damage * 0.25f,
                0.9f,
                true,
                true,
            });
        }

        slashes_.push_back(SlashArcVfx{
            player_.x + player_.facing * 1.15f,
            player_.y + 0.95f,
            player_.facing,
            0.0f,
            std::min(0.32f, atk.duration_s),
            (kind == AttackKind::Slot4Ultimate) ? 1.85f : ((kind >= AttackKind::Slot1CorteGiratorio) ? 1.35f : 1.0f),
        });
        return true;
    };

    if (input.slot4_pressed && launch_attack(AttackKind::Slot4Ultimate, 3.0f)) return;
    if (input.slot3_pressed && launch_attack(AttackKind::Slot3ProjetilVermelho, 2.0f)) return;
    if (input.slot2_pressed && launch_attack(AttackKind::Slot2InvestidaAprimorada, 1.0f)) return;
    if (input.slot1_pressed && launch_attack(AttackKind::Slot1CorteGiratorio, 0.0f)) return;

    if (input.attack_pressed) {
        if (input.dir_up) {
            (void)launch_attack(AttackKind::CimaLancador);
        } else if (input.dir_down) {
            (void)launch_attack(AttackKind::BaixoEsmagamento);
        } else if (std::fabs(input.move_x) > 0.35f && player_.neutral_chain_step == 0u) {
            (void)launch_attack(AttackKind::FrenteInvestida);
        } else {
            const AttackKind chain[3] = {AttackKind::Neutro1, AttackKind::Neutro2, AttackKind::Neutro3};
            (void)launch_attack(chain[player_.neutral_chain_step % 3u]);
            player_.neutral_chain_step = static_cast<std::uint8_t>((player_.neutral_chain_step + 1u) % 3u);
        }
    }
}

void GameWorld::resolve_player_attack_hits() {
    if (!player_.is_attacking() || player_.attack_hits_done >= player_.attack_hits_total) {
        return;
    }
    const float elapsed = player_.attack_duration - player_.attack_timer;
    const float start_frac = 0.14f;
    const float span_frac = 0.72f;
    const float next_frac = start_frac + span_frac * (static_cast<float>(player_.attack_hits_done) / static_cast<float>(std::max<std::uint8_t>(1u, player_.attack_hits_total)));
    if (elapsed < player_.attack_duration * next_frac) {
        return;
    }

    player_.attack_hits_done++;
    const AttackSpec& atk = catalog_.attack(player_.active_attack);
    const float per_hit_damage = atk.damage / static_cast<float>(std::max<std::uint8_t>(1u, player_.attack_hits_total));
    bool hit_any = false;

    for (auto& e : enemies_) {
        if (!e.alive) continue;
        const float dx = e.x - player_.x;
        const bool in_front = (player_.active_attack == AttackKind::Slot1CorteGiratorio ||
                               player_.active_attack == AttackKind::Slot4Ultimate ||
                               dx * player_.facing >= -0.6f);
        if (!in_front || std::fabs(dx) > atk.range_m || std::fabs(e.y - player_.y) > 2.8f) {
            continue;
        }
        const bool is_crit = (next_rng() % 100u) < ((atk.kind == AttackKind::Neutro3 || atk.kind >= AttackKind::Slot1CorteGiratorio) ? 35u : 18u);
        const RpgStatTotals totals = rpg_.compute_totals();
        const float dmg = (per_hit_damage + totals.attack_bonus * 0.25f) * totals.attack_mult * (is_crit ? 1.65f : 1.0f);
        e.hp -= dmg;
        e.hurt_timer = 0.20f;
        e.telegraph_timer = 0.0f;

        if (e.is_boss && e.max_hp > 0.0f) {
            const float hp_ratio = e.hp / e.max_hp;
            if (hp_ratio <= catalog_.boss_stage10().phase_b_threshold) e.wound_65_visible = true;
            if (hp_ratio <= catalog_.boss_stage10().phase_c_threshold) e.wound_35_visible = true;
        }

        // Air juggle & SotN knockback physics with gravity scaling (prevents infinite lock)
        const float kb_dir = (dx >= 0.0f) ? 1.0f : -1.0f;
        e.vx = kb_dir * (e.is_boss ? 1.4f : 4.8f);
        if (atk.kind == AttackKind::CimaLancador && !e.is_boss) {
            e.vy = 12.8f;
            e.juggle_hits = 1u;
        } else if (atk.kind == AttackKind::BaixoEsmagamento && !e.is_boss) {
            e.vy = -12.0f;
        } else if (e.y > 0.1f && !e.is_boss) {
            const float juggle_floor = std::max(0.0f, 6.2f - 0.85f * static_cast<float>(std::min<std::uint8_t>(e.juggle_hits, 5u)));
            e.vy = std::max(e.vy, juggle_floor);
            e.juggle_hits = static_cast<std::uint8_t>(std::min<int>(e.juggle_hits + 1, 10));
        }

        emit_damage_number(e.x, e.y + 0.6f, static_cast<std::int32_t>(std::max(1.0f, std::round(dmg))), is_crit);
        player_.combo_count++;
        player_.best_combo = std::max(player_.best_combo, player_.combo_count);
        player_.combo_timer = catalog_.alaric.combo_window_s;
        hits_landed_++;
        hit_any = true;

        const bool is_basic = (atk.kind <= AttackKind::Neutro3);
        const float gain = (is_basic ? catalog_.alaric.aura_on_basic_hit : catalog_.alaric.aura_on_dir_hit) /
                           static_cast<float>(std::max<std::uint8_t>(1u, player_.attack_hits_total));
        player_.aura = std::min(player_.max_aura, player_.aura + gain);

        if (e.hp <= 0.0f) {
            e.hp = 0.0f;
            e.alive = false;
            kills_total_++;
            player_.aura = std::min(player_.max_aura, player_.aura + e.aura_reward);
            const std::uint64_t gold_gain = static_cast<std::uint64_t>((e.is_boss ? 250.0f : 18.0f) * totals.drop_mult);
            rpg_.add_gold(gold_gain);
            grant_xp(e.is_boss ? 180u : 28u);
            // 0.30x slow-mo finisher on boss kill or heavy combo kill (restores 1.0x after timer)
            if (e.is_boss || atk.kind == AttackKind::Slot4Ultimate) {
                slow_mo_timer_ = 0.55f;
            }
        }
    }

    if (hit_any) {
        // Micro-lift when landing aerial hits (Blood Song aerial combat feel)
        if (!player_.on_ground && player_.vy < 3.8f) {
            player_.vy = 3.8f;
        }
        hitstop_timer_ = std::max(hitstop_timer_, atk.hitstop_s * 0.65f);
        screen_shake_ = std::max(screen_shake_, (atk.kind >= AttackKind::Slot1CorteGiratorio) ? 0.55f : 0.22f);
    }
}

void GameWorld::grant_xp(std::uint32_t amount) noexcept {
    if (amount == 0u) return;
    player_.xp += amount;
    while (player_.xp >= player_.xp_to_next && player_.level < 99u) {
        player_.xp -= player_.xp_to_next;
        player_.level++;
        player_.xp_to_next = xp_for_next_level(player_.level);
        player_.max_hp += 8.0f;
        player_.hp = std::min(player_.max_hp, player_.hp + 15.0f);
        audio_events_.level_up = true;
    }
}

void GameWorld::update_enemies(float dt) {
    int alive_minions = 0;
    for (const auto& e : enemies_) {
        if (e.alive && !e.is_boss) alive_minions++;
    }

    for (auto& e : enemies_) {
        if (!e.alive) continue;
        e.hurt_timer = std::max(0.0f, e.hurt_timer - dt);

        // Crisp linear friction (ground 26 m/s², air 8 m/s²)
        const float decel = (e.y <= kGroundFloorY) ? 26.0f : 8.0f;
        e.vx = move_toward(e.vx, 0.0f, decel * dt);
        e.x = std::clamp(e.x + e.vx * dt, room_.room_min_x + 0.8f, room_.room_max_x - 0.8f);

        if (e.y > kGroundFloorY || e.vy > 0.0f) {
            const float g = compute_sotn_gravity(e.vy, phys_.enemy_gravity_up, phys_.enemy_gravity_down, phys_.apex_vel_threshold, phys_.apex_gravity_mult);
            e.vy = std::max(phys_.terminal_vel, e.vy + g * dt);
            e.y += e.vy * dt;
            if (e.y <= kGroundFloorY) {
                e.y = kGroundFloorY;
                e.vy = 0.0f;
                e.juggle_hits = 0u;
            }
        }

        // Boss phase transitions (Guardião da Floresta: 65% / 35%, summons galho_vivo max 2 sim / 4 total in phase B)
        if (e.is_boss) {
            const float ratio = (e.max_hp > 0.0f) ? (e.hp / e.max_hp) : 0.0f;
            if (ratio <= catalog_.boss_stage10().phase_b_threshold) {
                e.wound_65_visible = true;
            }
            if (ratio < catalog_.boss_stage10().phase_c_threshold) {
                e.boss_phase = 3u;
                e.wound_35_visible = true;
            } else if (ratio < catalog_.boss_stage10().phase_b_threshold) {
                e.boss_phase = 2u;
                e.summon_cd -= dt;
                if (e.summon_cd <= 0.0f &&
                    e.summons_total < catalog_.boss_stage10().summon_max_total &&
                    static_cast<std::uint32_t>(alive_minions) < catalog_.boss_stage10().summon_max_simultaneous) {
                    spawn_enemy(catalog_.boss_stage10().summon_enemy_id, std::max(room_.room_min_x + 2.0f, e.x - 2.6f));
                    e.summons_total++;
                    alive_minions++;
                    e.summon_cd = catalog_.boss_stage10().post_summon_window_s + 2.5f;
                }
            }
        }

        const float dx = player_.x - e.x;
        e.facing = (dx >= 0.0f) ? 1.0f : -1.0f;
        const float dist = std::fabs(dx);

        if (e.hurt_timer > 0.0f) continue;

        if (e.telegraph_timer > 0.0f) {
            e.telegraph_timer -= dt;
            if (e.telegraph_timer <= 0.0f) {
                if (e.is_boss) {
                    // Cycle through all 4 canonical Guardião da Floresta attacks
                    const std::uint8_t step = e.boss_attack_step % 4u;
                    e.boss_attack_step = static_cast<std::uint8_t>((e.boss_attack_step + 1u) % 4u);
                    const float p_dmg = (e.boss_phase == 3u) ? 18.0f : 12.0f;

                    if (step == 0u) {
                        // 1. Pancada de Galho (wide melee sweep)
                        if (dist <= 3.6f && std::fabs(player_.y - e.y) <= 1.8f && !player_.is_invulnerable()) {
                            player_.hp = std::max(0.0f, player_.hp - p_dmg);
                            player_.aura = std::min(player_.max_aura, player_.aura + catalog_.alaric.aura_on_hurt);
                            player_.vx = -player_.facing * 5.2f;
                            player_.vy = 5.4f;
                            player_.on_ground = false;
                            audio_events_.hurt = true;
                        } else if (dist <= 3.6f && player_.is_invulnerable()) {
                            audio_events_.perfect_dodge = true;
                        }
                    } else if (step == 1u) {
                        // 2. Erupção de Raízes (ground root wave projectile)
                        projectiles_.push_back(BloodProjectile{e.x + e.facing * 1.2f, 0.35f, e.facing * 10.5f, p_dmg, 1.8f, false, true});
                        audio_events_.boss_slam = true;
                    } else if (step == 2u) {
                        // 3. Pisada (heavy ground slam shockwave — jump/double-jump dodges!)
                        audio_events_.boss_slam = true;
                        screen_shake_ = std::max(screen_shake_, 0.65f);
                        if (player_.on_ground && dist <= 5.5f && !player_.is_invulnerable()) {
                            player_.hp = std::max(0.0f, player_.hp - (p_dmg + 4.0f));
                            player_.vy = 7.2f;
                            player_.on_ground = false;
                            audio_events_.hurt = true;
                        }
                    } else {
                        // 4. Investida de Cipós (boss lunge rush)
                        e.vx = e.facing * ((e.boss_phase == 3u) ? 14.0f : 11.0f);
                        if (dist <= 4.2f && std::fabs(player_.y - e.y) <= 1.6f && !player_.is_invulnerable()) {
                            player_.hp = std::max(0.0f, player_.hp - p_dmg);
                            player_.vx = e.facing * 6.5f;
                            audio_events_.hurt = true;
                        }
                    }
                    if (player_.hp <= 0.0f) mode_ = GameMode::GameOver;
                } else if (e.archetype == EnemyArchetype::Ranged) {
                    // Sapo-Gigante Venenoso: fires poison spit projectile (dodgeable with i-frames)
                    projectiles_.push_back(BloodProjectile{e.x + e.facing * 0.8f, 0.7f, e.facing * 9.5f, 9.0f, 1.6f, false, true});
                } else if (e.archetype == EnemyArchetype::Grabber) {
                    // Raiz-Subterrânea: lunging snare/root slowing player
                    if (dist <= 2.9f && std::fabs(player_.y - e.y) <= 1.4f && !player_.is_invulnerable()) {
                        player_.hp = std::max(0.0f, player_.hp - 7.0f);
                        player_.snare_timer = 0.90f;
                        audio_events_.hurt = true;
                    }
                } else if (e.archetype == EnemyArchetype::Swarm) {
                    // Inseto-Carne: fast bite applying mild slow
                    if (dist <= 2.0f && std::fabs(player_.y - e.y) <= 1.5f && !player_.is_invulnerable()) {
                        player_.hp = std::max(0.0f, player_.hp - 6.0f);
                        player_.snare_timer = std::max(player_.snare_timer, 0.45f);
                        audio_events_.hurt = true;
                    }
                } else if (e.archetype == EnemyArchetype::Tank) {
                    // Cascudo Apodrecido: heavy armored slam with shockwave knockback
                    audio_events_.boss_slam = true;
                    if (dist <= 2.5f && std::fabs(player_.y - e.y) <= 1.5f && !player_.is_invulnerable()) {
                        player_.hp = std::max(0.0f, player_.hp - 14.0f);
                        player_.vx = e.facing * 7.8f;
                        player_.vy = 6.2f;
                        player_.on_ground = false;
                        audio_events_.hurt = true;
                    }
                } else {
                    // Galho-Vivo (Melee) & Névoa-Espectral (Fast dart)
                    if (e.archetype == EnemyArchetype::Fast) e.vx = e.facing * 9.2f;
                    if (dist <= 2.0f && std::fabs(player_.y - e.y) <= 1.6f && !player_.is_invulnerable()) {
                        player_.hp = std::max(0.0f, player_.hp - 8.0f);
                        player_.aura = std::min(player_.max_aura, player_.aura + catalog_.alaric.aura_on_hurt);
                        player_.hurt_flash_ticks = 18u;
                        ++alaric_action_nonce_;
                        player_.vx = -player_.facing * 4.8f;
                        player_.vy = 5.4f;
                        player_.on_ground = false;
                        screen_shake_ = std::max(screen_shake_, 0.45f);
                        audio_events_.hurt = true;
                    } else if (dist <= 2.0f && player_.is_invulnerable()) {
                        audio_events_.perfect_dodge = true;
                    }
                }
                if (player_.hp <= 0.0f) {
                    mode_ = GameMode::GameOver;
                }
                e.attack_timer = (e.is_boss && e.boss_phase == 3u) ? (e.attack_cd * 0.72f) : e.attack_cd;
            }
        } else {
            // Espírito da Árvore Morta (Support): periodically heals injured nearby ally
            if (e.archetype == EnemyArchetype::Support) {
                e.support_heal_cd -= dt;
                if (e.support_heal_cd <= 0.0f) {
                    for (auto& ally : enemies_) {
                        if (ally.alive && !ally.is_boss && ally.uid != e.uid && ally.hp < ally.max_hp) {
                            ally.hp = std::min(ally.max_hp, ally.hp + 14.0f);
                            emit_damage_number(ally.x, ally.y + 0.8f, 14, false);
                            e.support_heal_cd = 3.8f;
                            break;
                        }
                    }
                }
            }
            const float desired_range = (e.archetype == EnemyArchetype::Ranged) ? 5.6f : (e.is_boss ? 2.8f : 1.65f);
            if (dist > desired_range) {
                e.x += e.facing * e.speed * dt;
            } else {
                e.attack_timer -= dt;
                if (e.attack_timer <= 0.0f) {
                    e.telegraph_timer = e.is_boss ? 0.55f : 0.38f;
                }
            }
        }
    }
}

void GameWorld::update_projectiles(float dt) {
    for (auto& p : projectiles_) {
        if (!p.alive) continue;
        p.x += p.vx * dt;
        p.life_s -= dt;
        if (p.life_s <= 0.0f || p.x < room_.room_min_x - 2.0f || p.x > room_.room_max_x + 2.0f) {
            p.alive = false;
            continue;
        }
        if (p.from_player) {
            for (auto& e : enemies_) {
                if (!e.alive) continue;
                if (std::fabs(e.x - p.x) < 1.15f && std::fabs(e.y - p.y) < 1.6f) {
                    e.hp -= p.damage;
                    e.hurt_timer = 0.16f;
                    emit_damage_number(e.x, e.y + 0.6f, static_cast<std::int32_t>(std::round(p.damage)), true);
                    player_.combo_count++;
                    player_.best_combo = std::max(player_.best_combo, player_.combo_count);
                    player_.combo_timer = catalog_.alaric.combo_window_s;
                    hits_landed_++;
                    audio_events_.heavy_hit = true;
                    if (e.hp <= 0.0f) {
                        e.hp = 0.0f;
                        e.alive = false;
                        kills_total_++;
                        player_.aura = std::min(player_.max_aura, player_.aura + e.aura_reward);
                        const RpgStatTotals totals = rpg_.compute_totals();
                        rpg_.add_gold(static_cast<std::uint64_t>((e.is_boss ? 250.0f : 18.0f) * totals.drop_mult));
                        grant_xp(e.is_boss ? 180u : 28u);
                    }
                    p.alive = false;
                    break;
                }
            }
        } else {
            // Enemy projectile (Sapo poison spit / Guardião root wave) — dodgeable with i-frames!
            if (std::fabs(player_.x - p.x) < 0.85f && std::fabs(player_.y - p.y) < 1.4f) {
                if (player_.is_invulnerable()) {
                    audio_events_.perfect_dodge = true;
                    perfect_dodges_++;
                } else {
                    player_.hp = std::max(0.0f, player_.hp - p.damage);
                    player_.hurt_flash_ticks = 14u;
                    ++alaric_action_nonce_;
                    audio_events_.hurt = true;
                    if (player_.hp <= 0.0f) mode_ = GameMode::GameOver;
                    p.alive = false;
                }
            }
        }
    }
    std::erase_if(projectiles_, [](const BloodProjectile& p) { return !p.alive; });
}

void GameWorld::update_vfx(float dt) {
    for (auto& s : slashes_) s.age_s += dt;
    std::erase_if(slashes_, [](const SlashArcVfx& s) { return s.age_s >= s.duration_s; });

    for (auto& fd : floating_damages_) fd.age_sec += dt;
    std::erase_if(floating_damages_, [](const umbra::ui::FloatingDamageEntry& fd) { return !fd.alive(); });

    offscreen_threats_.clear();
    for (const auto& e : enemies_) {
        if (!e.alive) continue;
        const float dx = e.x - camera_x_;
        if (dx > 8.6f) {
            offscreen_threats_.push_back({true, 0.54f, 1.0f});
        } else if (dx < -8.6f) {
            offscreen_threats_.push_back({false, 0.54f, 1.0f});
        }
    }
}

void GameWorld::advance_to_next_room() {
    if (room_.room_index < room_.room_total) {
        const float preserved_vx = player_.vx;
        const float preserved_vy = player_.vy;
        const float preserved_combo_t = player_.combo_timer;
        room_.room_index++;
        room_.room_cleared = false;
        room_.go_visible = false;
        room_.adjacent_preloaded = true;
        // Seal previous room behind player (no backtrack into cleared room), keep continuous momentum & combo_timer!
        room_.room_min_x = 0.0f;
        player_.x = 2.0f;
        player_.vx = preserved_vx;
        player_.vy = preserved_vy;
        player_.combo_timer = preserved_combo_t;
        camera_x_ = 6.5f;
        spawn_room_wave(room_.room_index);
    } else {
        mode_ = GameMode::Victory;
    }
}

void GameWorld::step(const FrameInput& input, float dt_sec) {
    audio_events_.clear();
    if (input.pause_pressed && (mode_ == GameMode::Playing || mode_ == GameMode::Paused)) {
        mode_ = (mode_ == GameMode::Playing) ? GameMode::Paused : GameMode::Playing;
        return;
    }
    if (mode_ == GameMode::BossIntro) {
        elapsed_s_ += dt_sec;
        ++sim_tick_count_;
        boss_intro_timer_ -= dt_sec;
        if (boss_intro_timer_ <= 0.0f) {
            mode_ = GameMode::Playing;
        }
        return;
    }
    if (mode_ != GameMode::Playing) {
        return;
    }
    ++sim_tick_count_;

    // 0.30x slow-mo finisher decay (restores 1.0x cleanly once timer reaches 0)
    if (slow_mo_timer_ > 0.0f) {
        slow_mo_timer_ = std::max(0.0f, slow_mo_timer_ - dt_sec);
        dt_sec *= kSlowMoFinisherScale;
    }

    // Preserve jump_pressed & jump_released even during hit-stop!
    if (input.jump_pressed) {
        player_.jump_buffer_timer = phys_.jump_buffer_ticks;
    }
    if (input.jump_released) {
        player_.pending_jump_release = true;
    }

    elapsed_s_ += dt_sec;
    stage_banner_timer_ = std::max(0.0f, stage_banner_timer_ - dt_sec);
    screen_shake_ = std::max(0.0f, screen_shake_ - dt_sec * 3.5f);

    if (hitstop_timer_ > 0.0f) {
        hitstop_timer_ = std::max(0.0f, hitstop_timer_ - dt_sec);
        update_vfx(dt_sec * 0.25f);
        return;
    }

    // Cooldowns & timers
    for (float& cd : player_.slot_cd) cd = std::max(0.0f, cd - dt_sec);
    player_.dodge_cd_timer = std::max(0.0f, player_.dodge_cd_timer - dt_sec);
    player_.dodge_invuln_timer = std::max(0.0f, player_.dodge_invuln_timer - dt_sec);
    player_.snare_timer = std::max(0.0f, player_.snare_timer - dt_sec);
    if (player_.hurt_flash_ticks > 0u) player_.hurt_flash_ticks--;
    if (player_.coyote_timer > 0u) player_.coyote_timer--;
    if (player_.jump_buffer_timer > 0u) player_.jump_buffer_timer--;

    if (player_.combo_timer > 0.0f) {
        player_.combo_timer -= dt_sec;
        if (player_.combo_timer <= 0.0f) {
            player_.combo_count = 0u;
            player_.neutral_chain_step = 0u;
        }
    }

    // Potion
    if (input.potion_pressed && player_.potions > 0u && player_.hp < player_.max_hp) {
        player_.potions--;
        player_.hp = std::min(player_.max_hp, player_.hp + std::max(catalog_.alaric.potion_minor_hp, player_.max_hp * catalog_.alaric.potion_minor_pct));
        audio_events_.potion = true;
    }

    // Dodge / dash with i-frames (cancels attack cleanly)
    if (input.dodge_pressed && player_.dodge_cd_timer <= 0.0f && !player_.is_dodging()) {
        player_.dodge_timer = catalog_.alaric.dodge_duration_s;
        player_.dodge_elapsed = 0.0f;
        player_.dodge_invuln_timer = catalog_.alaric.dodge_invuln_s;
        player_.dodge_cd_timer = catalog_.alaric.dodge_cooldown_s;
        const bool has_dir = (std::fabs(input.move_x) > 0.1f);
        const float dir = has_dir ? (input.move_x > 0.0f ? 1.0f : -1.0f) : -player_.facing;
        if (has_dir) {
            player_.facing = dir;
        }
        player_.vx = dir * (catalog_.alaric.dodge_distance_m / catalog_.alaric.dodge_duration_s);
        player_.attack_timer = 0.0f;
        audio_events_.dodge = true;
        ++alaric_action_nonce_;
    }

    // Movement & SotN crisp linear accel/decel (snare applies 0.45x slow)
    const float speed_mult = (player_.snare_timer > 0.0f) ? 0.45f : 1.0f;
    if (player_.is_dodging()) {
        player_.dodge_timer -= dt_sec;
        player_.dodge_elapsed += dt_sec;
        try_start_attack(input); // attack-cancel out of dodge after tick 4
    } else if (player_.is_attacking()) {
        player_.attack_timer -= dt_sec;
        player_.vx = move_toward(player_.vx, 0.0f, (player_.on_ground ? phys_.ground_decel * 0.55f : phys_.air_decel) * dt_sec);
        resolve_player_attack_hits();
    } else {
        const float accel = player_.on_ground ? phys_.ground_accel : phys_.air_accel;
        const float decel = player_.on_ground ? phys_.ground_decel : phys_.air_decel;
        if (std::fabs(input.move_x) > 0.08f) {
            player_.facing = (input.move_x > 0.0f) ? 1.0f : -1.0f;
            player_.vx = move_toward(player_.vx, input.move_x * catalog_.alaric.run_speed_ms * speed_mult, accel * dt_sec);
        } else {
            player_.vx = move_toward(player_.vx, 0.0f, decel * dt_sec);
        }
        try_start_attack(input);
    }

    // SotN jump with coyote time, jump buffer, jump-cancel out of dodge/attack, and double jump
    if (player_.jump_buffer_timer > 0u) {
        if (player_.on_ground || player_.coyote_timer > 0u) {
            player_.vy = phys_.jump_impulse;
            player_.on_ground = false;
            player_.coyote_timer = 0u;
            player_.jump_buffer_timer = 0u;
            player_.jumps_used = 1;
            player_.jump_cut_applied = false;
            player_.dodge_timer = 0.0f; // dash-jump keeps momentum!
            player_.attack_timer = 0.0f;
            ++alaric_action_nonce_;
        } else if (player_.jumps_used < 2) {
            player_.vy = phys_.double_jump_impulse;
            player_.jump_buffer_timer = 0u;
            player_.jumps_used = 2;
            player_.jump_cut_applied = false;
            player_.dodge_timer = 0.0f;
            player_.attack_timer = 0.0f;
            ++alaric_action_nonce_;
        }
    }

    // Variable jump height cut (release jump early -> short hop!)
    if (player_.pending_jump_release) {
        player_.pending_jump_release = false;
        if (!player_.on_ground && player_.vy > 0.0f && !player_.jump_cut_applied) {
            player_.vy *= phys_.jump_cut_mult;
            player_.jump_cut_applied = true;
        }
    }

    // Integrate X & asymmetric SotN gravity on Y
    player_.x = std::clamp(player_.x + player_.vx * dt_sec, room_.room_min_x + 0.8f, room_.room_max_x - 0.8f);
    if (!player_.on_ground || player_.vy > 0.0f) {
        const float g = compute_sotn_gravity(player_.vy, phys_.gravity_up, phys_.gravity_down, phys_.apex_vel_threshold, phys_.apex_gravity_mult);
        player_.vy = std::max(phys_.terminal_vel, player_.vy + g * dt_sec);
        player_.y += player_.vy * dt_sec;
        if (player_.y <= kGroundFloorY) {
            player_.y = kGroundFloorY;
            player_.vy = 0.0f;
            player_.on_ground = true;
            player_.jumps_used = 0;
            player_.coyote_timer = phys_.coyote_ticks;
            player_.jump_cut_applied = false;
        }
    } else {
        player_.coyote_timer = phys_.coyote_ticks;
        if (std::fabs(player_.vx) > 2.0f && !player_.is_dodging()) {
            footstep_tick_accum_++;
            if (footstep_tick_accum_ >= 34u) {
                footstep_tick_accum_ = 0u;
                audio_events_.footstep = true;
            }
        } else {
            footstep_tick_accum_ = 28u;
        }
    }

    // Smooth camera follow clamped inside room
    const float target_cam = std::clamp(player_.x + player_.facing * 1.4f, 6.0f, room_.room_max_x - 6.0f);
    camera_x_ += (target_cam - camera_x_) * std::min(1.0f, dt_sec * 6.5f);

    update_enemies(dt_sec);
    update_projectiles(dt_sec);
    update_vfx(dt_sec);

    // Check room clear -> GO arrow -> cross threshold arch
    const bool any_alive = std::any_of(enemies_.begin(), enemies_.end(), [](const EnemyEntity& e) { return e.alive; });
    if (!any_alive) {
        if (!room_.room_cleared) {
            audio_events_.room_clear = true;
        }
        room_.room_cleared = true;
        if (room_.room_index < room_.room_total) {
            room_.go_visible = true;
            if (player_.x >= room_.room_max_x - 2.1f) {
                advance_to_next_room();
            }
        } else {
            mode_ = GameMode::Victory;
            if (!catalog_.stage(stage_number_).boss_id.empty()) {
                boss_defeated_ = true;
            }
            const std::uint32_t max_stage = static_cast<std::uint32_t>(catalog_.slice_stages.size());
            if (stage_number_ < max_stage) {
                unlocked_stages_mask_ |= (1u << stage_number_);
            }
        }
    }
}

const EnemyEntity* GameWorld::active_boss() const noexcept {
    for (const auto& e : enemies_) {
        if (e.is_boss && e.alive) return &e;
    }
    return nullptr;
}

std::array<float, 4> GameWorld::slot_cooldown_ratios() const noexcept {
    std::array<float, 4> out{};
    const AttackKind kinds[4] = {
        AttackKind::Slot1CorteGiratorio,
        AttackKind::Slot2InvestidaAprimorada,
        AttackKind::Slot3ProjetilVermelho,
        AttackKind::Slot4Ultimate,
    };
    for (std::size_t i = 0; i < 4u; ++i) {
        const float max_cd = std::max(0.001f, catalog_.attack(kinds[i]).cooldown_s);
        out[i] = (kinds[i] == AttackKind::Slot4Ultimate)
            ? std::clamp(1.0f - (player_.aura / player_.max_aura), 0.0f, 1.0f)
            : std::clamp(player_.slot_cd[i] / max_cd, 0.0f, 1.0f);
    }
    return out;
}

std::string_view GameWorld::desired_alaric_clip() const noexcept {
    if (player_.hp <= 0.0f || mode_ == GameMode::GameOver) {
        return "death";
    }
    if (player_.hurt_flash_ticks > 0u) {
        return "hurt";
    }
    if (player_.is_dodging()) {
        return (player_.vx * player_.facing >= 0.0f) ? "dash" : "dodge";
    }
    if (player_.is_attacking()) {
        switch (player_.active_attack) {
            case AttackKind::Neutro1:                 return "n1";
            case AttackKind::Neutro2:                 return "n2";
            case AttackKind::Neutro3:                 return "n3";
            case AttackKind::FrenteInvestida:         return "atk_forward";
            case AttackKind::CimaLancador:            return "atk_up";
            case AttackKind::BaixoEsmagamento:        return "atk_down";
            case AttackKind::Slot1CorteGiratorio:     return "slot1";
            case AttackKind::Slot2InvestidaAprimorada:return "slot2";
            case AttackKind::Slot3ProjetilVermelho:   return "slot3";
            case AttackKind::Slot4Ultimate:           return "slot4";
        }
    }
    if (!player_.on_ground) {
        if (player_.vy > 0.0f) {
            return (player_.jumps_used >= 2) ? "double_jump" : "jump";
        }
        return "fall";
    }
    if (std::fabs(player_.vx) > 0.25f) {
        return "run";
    }
    return "idle";
}

} // namespace blood_song
