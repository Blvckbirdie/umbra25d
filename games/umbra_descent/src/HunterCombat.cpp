#include "descent/HunterCombat.hpp"

#include <algorithm>
#include <cmath>

namespace umbra::descent {

namespace {

inline constexpr float kArenaHalfWidth = 14.5f;
inline constexpr float kGravityUp = -34.0f;
inline constexpr float kGravityUpShortHop = -68.0f;
inline constexpr float kGravityDown = -48.0f;
inline constexpr float kTerminalVelY = -20.0f;
inline constexpr float kJumpImpulse = 13.8f;
inline constexpr float kDoubleJumpImpulse = 12.8f;
inline constexpr float kMaxRunSpeed = 7.4f;
inline constexpr float kGroundAccel = 78.0f;
inline constexpr float kGroundDecel = 96.0f;
inline constexpr float kAirAccel = 52.0f;
inline constexpr float kAirDecel = 30.0f;
inline constexpr float kDodgeSpeedBase = 13.5f;
inline constexpr float kDodgeSpeedAbyssal = 15.5f;
inline constexpr float kSlowmoScale = 0.22f;
inline constexpr std::uint16_t kCoyoteTicks = 12u;
inline constexpr std::uint16_t kJumpBufferTicks = 14u;
inline constexpr std::uint16_t kAttackBufferTicks = 14u;
inline constexpr std::uint16_t kComboChainWindowTicks = 52u;
inline constexpr std::uint16_t kComboDecayTicks = 300u; // 2.5s @ 120 Hz
inline constexpr std::uint16_t kDodgeTicks = 18u;
inline constexpr std::uint16_t kDodgeInvulnTicks = 16u;
inline constexpr std::uint16_t kPerfectDodgeWindowTicks = 14u;
inline constexpr std::uint16_t kDodgeCooldownTicks = 24u;
inline constexpr std::uint16_t kSlowmoDurationTicks = 90u;
inline constexpr std::size_t kMaxAfterimages = 24u;
inline constexpr std::size_t kMaxRibbons = 32u;

[[nodiscard]] constexpr std::uint16_t dec_sat(std::uint16_t v) noexcept {
    return v > 0u ? static_cast<std::uint16_t>(v - 1u) : std::uint16_t{0};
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

[[nodiscard]] constexpr bool has_relic(std::uint32_t mask, RelicBit bit) noexcept {
    return (mask & static_cast<std::uint32_t>(bit)) != 0u;
}

[[nodiscard]] constexpr bool aabb_overlaps(
    float a_min_x, float a_min_y, float a_max_x, float a_max_y,
    float b_min_x, float b_min_y, float b_max_x, float b_max_y) noexcept {
    return a_min_x <= b_max_x && a_max_x >= b_min_x &&
           a_min_y <= b_max_y && a_max_y >= b_min_y;
}

void push_afterimage(
    HunterState& hunter,
    math::Vec2 pos,
    float facing,
    math::Vec3 tint,
    float life_sec,
    std::uint8_t combo_step) {
    if (hunter.afterimages.size() >= kMaxAfterimages) {
        hunter.afterimages.erase(hunter.afterimages.begin());
    }
    AfterimageGhost ghost{};
    ghost.pos = pos;
    ghost.facing = facing;
    ghost.alpha = 0.72f;
    ghost.life_sec = life_sec;
    ghost.max_life_sec = life_sec;
    ghost.tint = tint;
    ghost.combo_step = combo_step;
    hunter.afterimages.push_back(ghost);
}

void push_ribbon(
    HunterState& hunter,
    const ComboStepSpec& move,
    float arc_rad,
    float thickness,
    float life_sec,
    bool is_flurry) {
    if (hunter.ribbons.size() >= kMaxRibbons) {
        hunter.ribbons.erase(hunter.ribbons.begin());
    }
    SlashRibbon ribbon{};
    ribbon.origin = {
        hunter.pos.x + hunter.facing * (move.reach_x * 0.25f),
        hunter.pos.y + 0.12f
    };
    ribbon.facing = hunter.facing;
    ribbon.arc_rad = arc_rad;
    ribbon.radius = move.reach_x;
    ribbon.thickness = thickness;
    ribbon.life_sec = life_sec;
    ribbon.max_life_sec = life_sec;
    ribbon.color = move.ribbon_color;
    ribbon.is_flurry = is_flurry;
    hunter.ribbons.push_back(ribbon);
}

} // namespace

const std::array<ComboStepSpec, 9>& DescentPhaseSession::combo_table() noexcept {
    static constexpr std::array<ComboStepSpec, 9> kTable = {{
        // 0: Estocada Prateada (quick Alucard thrust opener)
        {
            0u,
            "Estocada Prateada",
            3u, 5u, 8u, 8u,
            1u,
            18.0f, 3.2f, 0.0f, 2.8f, 1.6f,
            2u,
            {0.88f, 0.94f, 1.05f}
        },
        // 1: Corte Ascendente (rising vertical slash)
        {
            1u,
            "Corte Ascendente",
            3u, 5u, 9u, 8u,
            1u,
            20.0f, 2.6f, 3.0f, 2.7f, 2.0f,
            2u,
            {0.72f, 0.90f, 1.10f}
        },
        // 2: Cruz Carmesim (twin diagonal cross-cut)
        {
            2u,
            "Cruz Carmesim",
            4u, 6u, 9u, 10u,
            2u,
            15.0f, 3.6f, 0.0f, 3.0f, 1.8f,
            2u,
            {1.20f, 0.24f, 0.38f}
        },
        // 3: Pirueta da Nevoa (advancing spinning mist slash)
        {
            3u,
            "Pirueta da Nevoa",
            4u, 8u, 10u, 12u,
            3u,
            13.0f, 5.5f, 0.8f, 3.1f, 1.9f,
            2u,
            {0.58f, 0.84f, 1.20f}
        },
        // 4: Rajada das Mil Laminas (Crissaegrim-style 10-pulse hyper flurry)
        {
            4u,
            "Rajada das Mil Laminas",
            3u, 18u, 10u, 21u,
            10u,
            7.5f, 2.8f, 0.0f, 3.3f, 2.0f,
            1u,
            {0.96f, 0.98f, 1.35f}
        },
        // 5: Meia-Lua Sombria (wide dark crescent sweep)
        {
            5u,
            "Meia-Lua Sombria",
            5u, 8u, 11u, 13u,
            3u,
            17.0f, 4.2f, 1.2f, 3.4f, 2.2f,
            2u,
            {0.72f, 0.30f, 1.25f}
        },
        // 6: Eclipse Final (5-pulse HDR crimson finisher)
        {
            6u,
            "Eclipse Final",
            6u, 10u, 14u, 16u,
            5u,
            18.0f, 5.0f, 1.5f, 3.8f, 2.4f,
            3u,
            {1.90f, 0.16f, 0.28f}
        },
        // 7: Ciclone Prateado (aerial multi-hit slash with sustained air lift)
        {
            7u,
            "Ciclone Prateado",
            3u, 10u, 7u, 13u,
            4u,
            11.0f, 3.4f, 2.8f, 3.1f, 2.1f,
            1u,
            {0.76f, 0.96f, 1.30f}
        },
        // 8: Furia do Tempo Sombrio (Shadow-Time counter / 14-pulse blade storm)
        {
            8u,
            "Furia do Tempo Sombrio",
            2u, 16u, 7u, 18u,
            14u,
            9.0f, 6.2f, 0.0f, 4.2f, 2.4f,
            1u,
            {2.00f, 0.22f, 0.52f}
        }
    }};
    return kTable;
}

ComboRank DescentPhaseSession::rank_for_hits(std::uint32_t hits) noexcept {
    if (hits >= 250u) {
        return ComboRank::Abyssal;
    }
    if (hits >= 200u) {
        return ComboRank::SSS;
    }
    if (hits >= 170u) {
        return ComboRank::SS;
    }
    if (hits >= 120u) {
        return ComboRank::S;
    }
    if (hits >= 70u) {
        return ComboRank::A;
    }
    if (hits >= 35u) {
        return ComboRank::B;
    }
    if (hits >= 15u) {
        return ComboRank::C;
    }
    if (hits >= 1u) {
        return ComboRank::D;
    }
    return ComboRank::None;
}

std::string_view DescentPhaseSession::rank_label(ComboRank rank) noexcept {
    switch (rank) {
        case ComboRank::D:
            return "D";
        case ComboRank::C:
            return "C";
        case ComboRank::B:
            return "B";
        case ComboRank::A:
            return "A";
        case ComboRank::S:
            return "S";
        case ComboRank::SS:
            return "SS";
        case ComboRank::SSS:
            return "SSS";
        case ComboRank::Abyssal:
            return "ABYSSAL";
        case ComboRank::None:
        default:
            return "-";
    }
}

const DescentEnemy* DescentPhaseSession::active_boss() const noexcept {
    for (const DescentEnemy& enemy : enemies_) {
        if (enemy.is_boss && enemy.alive) {
            return &enemy;
        }
    }
    return nullptr;
}

void DescentPhaseSession::build_arena_geometry() {
    platforms_.clear();
    platforms_.reserve(5u);

    // 0: Main solid arena floor (top surface at y = 0.0)
    platforms_.push_back({-16.0f, -2.0f, 16.0f, 0.0f});

    // 1..3: Mid & elevated 2.5D gothic stone ledges for aerial combos and traversal
    platforms_.push_back({-10.5f, 1.95f, -5.5f, 2.30f});
    platforms_.push_back({-2.8f, 3.05f, 2.8f, 3.40f});
    platforms_.push_back({5.0f, 1.95f, 9.2f, 2.30f});

    // 4: Elevated secret alcove platform reachable via Double Jump
    if (phase_.has_secret_alcove) {
        secret_alcove_pos_ = {10.5f, 4.4f};
        platforms_.push_back({8.8f, 3.20f, 12.6f, 3.55f});
    }
}

void DescentPhaseSession::spawn_boss_for_phase() {
    const BossSpec* spec = find_boss(phase_.boss_id);
    if (spec == nullptr) {
        spec = boss_for_phase(phase_.phase_number);
    }

    DescentEnemy boss{};
    boss.id = next_enemy_id_++;
    boss.alive = true;
    boss.is_boss = true;
    boss.boss_id = (spec != nullptr) ? spec->id : phase_.boss_id;
    boss.current_form = 1u;
    boss.max_forms = (spec != nullptr)
        ? static_cast<std::uint8_t>(std::clamp<std::uint8_t>(spec->form_count, 1u, 2u))
        : std::uint8_t{1};
    boss.facing = -1.0f;
    boss.ai_cooldown_ticks = 34u;

    if (spec != nullptr) {
        const BossFormSpec& f1 = spec->forms[0];
        boss.name = f1.form_name.empty() ? spec->name : f1.form_name;
        boss.max_hp = std::max(f1.max_hp, 200.0f);
        boss.hp = boss.max_hp;
        boss.form2_max_hp = (boss.max_forms >= 2u)
            ? std::max(spec->forms[1].max_hp, boss.max_hp)
            : 0.0f;
        boss.attack_damage = std::max(f1.attack_damage, 10.0f);
        boss.attack_reach = 2.65f * std::max(0.85f, f1.scale * 0.85f);
        boss.move_speed = 3.8f * std::max(0.75f, f1.aggression);
        boss.half_extents = {0.55f * f1.scale, 1.05f * f1.scale};
        boss.body_tint = f1.body_tint;
        boss.rim_tint = f1.rim_tint;
    } else {
        boss.name = "Guardiao do Abismo";
        boss.max_hp = 1200.0f * std::max(1.0f, phase_.enemy_hp_scale);
        boss.hp = boss.max_hp;
        boss.attack_damage = 20.0f;
        boss.attack_reach = 2.8f;
        boss.move_speed = 4.0f;
        boss.half_extents = {0.72f, 1.38f};
        boss.body_tint = {0.28f, 0.14f, 0.24f};
        boss.rim_tint = lighting_.rim_color;
    }

    boss.pos = {6.5f, boss.half_extents.y};
    enemies_.push_back(boss);
}

void DescentPhaseSession::spawn_wave(std::uint32_t wave_index) {
    static constexpr std::array<std::string_view, 3> kArchetypeNames = {
        "Espectro Sombrio",
        "Cavaleiro das Cinzas",
        "Ceifador do Abismo"
    };

    const std::uint32_t safe_waves = std::max<std::uint32_t>(1u, total_waves_);
    const std::uint32_t per_wave = std::clamp<std::uint32_t>(
        (phase_.enemy_budget + safe_waves - 1u) / safe_waves,
        2u,
        8u);

    const float wave_scale = 1.0f + 0.12f * static_cast<float>(wave_index > 0u ? (wave_index - 1u) : 0u);
    const float base_hp = 95.0f * std::max(0.5f, phase_.enemy_hp_scale) * wave_scale;

    for (std::uint32_t i = 0u; i < per_wave; ++i) {
        const std::size_t kind = static_cast<std::size_t>((i + wave_index) % kArchetypeNames.size());
        DescentEnemy enemy{};
        enemy.id = next_enemy_id_++;
        enemy.alive = true;
        enemy.is_boss = false;
        enemy.boss_id = BossId::None;
        enemy.current_form = 1u;
        enemy.max_forms = 1u;
        enemy.name = kArchetypeNames[kind];

        const float kind_hp_mult = (kind == 1u) ? 1.25f : ((kind == 2u) ? 1.10f : 0.90f);
        enemy.max_hp = base_hp * kind_hp_mult;
        enemy.hp = enemy.max_hp;
        enemy.attack_damage = (11.0f + 7.0f * phase_.darkness_intensity) *
                              ((kind == 2u) ? 1.20f : 1.0f);
        enemy.attack_reach = (kind == 2u) ? 2.35f : 1.95f;
        enemy.move_speed = (kind == 0u) ? 4.8f : ((kind == 1u) ? 3.6f : 4.2f);
        enemy.half_extents = (kind == 1u) ? math::Vec2{0.52f, 0.98f} : math::Vec2{0.46f, 0.90f};

        const float spawn_x = math::clamp(
            2.4f + static_cast<float>(i) * 1.85f + ((wave_index & 1u) == 0u ? -0.6f : 0.6f),
            -12.5f,
            13.2f);
        enemy.pos = {spawn_x, enemy.half_extents.y};
        enemy.facing = (spawn_x >= hunter_.pos.x) ? -1.0f : 1.0f;
        enemy.ai_cooldown_ticks = static_cast<std::uint16_t>(22u + i * 12u);

        enemy.body_tint = {
            math::clamp(0.24f + 0.14f * static_cast<float>(kind) - 0.08f * phase_.darkness_intensity, 0.08f, 0.75f),
            math::clamp(0.18f + 0.06f * lighting_.ground_tint.y, 0.06f, 0.60f),
            math::clamp(0.28f + 0.12f * phase_.corruption_glow, 0.10f, 0.80f)
        };
        enemy.rim_tint = (kind == 2u) ? lighting_.accent_light : lighting_.rim_color;
        enemies_.push_back(enemy);
    }
}

void DescentPhaseSession::load_phase(
    std::uint32_t phase_number,
    std::uint32_t unlocked_relics,
    bool boss_rush) {
    const std::uint32_t clamped_phase = std::clamp<std::uint32_t>(phase_number, 1u, kTotalPhases);
    phase_ = build_phase_spec(clamped_phase);
    lighting_ = evaluate_phase_lighting(clamped_phase);
    boss_rush_mode_ = boss_rush;

    next_enemy_id_ = 1u;
    current_wave_ = 1u;
    total_waves_ = std::max<std::uint32_t>(1u, phase_.wave_count);
    ticks_elapsed_ = 0u;
    phase_cleared_ = false;
    hunter_defeated_ = false;
    secret_discovered_ = false;
    total_damage_dealt_ = 0u;
    perfect_dodges_triggered_ = 0u;

    hunter_ = HunterState{};
    hunter_.pos = {-6.5f, hunter_.half_extents.y};
    hunter_.vel = {0.0f, 0.0f};
    hunter_.facing = 1.0f;
    hunter_.grounded = true;
    hunter_.unlocked_relics = unlocked_relics | phase_.granted_relic_mask;
    hunter_.max_jumps = has_relic(hunter_.unlocked_relics, RelicBit::DoubleJump)
        ? std::uint8_t{2}
        : std::uint8_t{1};
    hunter_.jumps_remaining = hunter_.max_jumps;
    hunter_.coyote_ticks = kCoyoteTicks;
    hunter_.world_time_scale = 1.0f;

    build_arena_geometry();
    enemies_.clear();

    if (phase_.boss_id != BossId::None) {
        total_waves_ = 1u;
        spawn_boss_for_phase();
    } else {
        spawn_wave(1u);
    }
}

bool DescentPhaseSession::advance_next_phase() {
    const std::uint32_t relics = hunter_.unlocked_relics | phase_.granted_relic_mask;
    if (boss_rush_mode_) {
        const auto& bosses = all_bosses();
        for (const BossSpec& spec : bosses) {
            if (spec.phase_number > phase_.phase_number) {
                load_phase(spec.phase_number, relics, true);
                return true;
            }
        }
        return false;
    }

    if (phase_.phase_number >= kTotalPhases) {
        return false;
    }
    load_phase(phase_.phase_number + 1u, relics, false);
    return true;
}

void DescentPhaseSession::start_combo_move(std::uint8_t move_idx) {
    const auto& table = combo_table();
    const std::uint8_t safe_idx = static_cast<std::uint8_t>(std::min<std::size_t>(move_idx, table.size() - 1u));
    const ComboStepSpec& move = table[safe_idx];

    hunter_.attacking = true;
    hunter_.active_move_idx = safe_idx;
    hunter_.move_tick = 0u;
    hunter_.pulses_emitted = 0u;
    hunter_.attack_buffer_ticks = 0u;
    hunter_.combo_chain_window_ticks = kComboChainWindowTicks;

    hunter_.vel.x = hunter_.facing * move.lunge_vx;
    if (safe_idx == 7u && move.lift_vy > 0.0f) {
        hunter_.vel.y = std::max(hunter_.vel.y, move.lift_vy);
        hunter_.grounded = false;
    }

    const bool is_flurry = (move.hit_pulses >= 4u);
    const float arc = (safe_idx == 6u || safe_idx == 8u) ? 2.35f : (is_flurry ? 1.85f : 1.35f);
    const float thickness = (safe_idx == 6u || safe_idx == 8u) ? 0.34f : 0.22f;
    const float life = is_flurry ? 0.22f : 0.15f;
    push_ribbon(hunter_, move, arc, thickness, life, is_flurry);

    if (is_flurry || safe_idx == 3u || safe_idx == 6u) {
        push_afterimage(hunter_, hunter_.pos, hunter_.facing, move.ribbon_color, 0.18f, safe_idx);
    }
}

void DescentPhaseSession::apply_hunter_hit_pulse(const ComboStepSpec& move) {
    const float hit_min_x = (hunter_.facing >= 0.0f)
        ? (hunter_.pos.x - 0.40f)
        : (hunter_.pos.x - move.reach_x);
    const float hit_max_x = (hunter_.facing >= 0.0f)
        ? (hunter_.pos.x + move.reach_x)
        : (hunter_.pos.x + 0.40f);
    const float hit_min_y = hunter_.pos.y - move.height_y * 0.55f;
    const float hit_max_y = hunter_.pos.y + move.height_y * 0.65f;

    float damage_mult = 1.0f;
    if (has_relic(hunter_.unlocked_relics, RelicBit::CrimsonResonance)) {
        damage_mult *= 1.12f;
    }
    if ((move.step_index == 4u || move.step_index == 8u) &&
        has_relic(hunter_.unlocked_relics, RelicBit::ThousandEdgeFlurry)) {
        damage_mult *= 1.10f;
    }
    if (hunter_.slowmo_ticks > 0u) {
        damage_mult *= 1.15f;
    }
    const float dmg = move.damage_per_pulse * damage_mult;

    bool hit_any = false;
    for (DescentEnemy& enemy : enemies_) {
        if (!enemy.alive) {
            continue;
        }
        const float e_min_x = enemy.pos.x - enemy.half_extents.x;
        const float e_max_x = enemy.pos.x + enemy.half_extents.x;
        const float e_min_y = enemy.pos.y - enemy.half_extents.y;
        const float e_max_y = enemy.pos.y + enemy.half_extents.y;

        if (!aabb_overlaps(hit_min_x, hit_min_y, hit_max_x, hit_max_y,
                           e_min_x, e_min_y, e_max_x, e_max_y)) {
            continue;
        }

        hit_any = true;
        enemy.hp -= dmg;
        enemy.flash_ticks = 8u;
        total_damage_dealt_ += static_cast<std::uint32_t>(std::max(1L, std::lround(dmg)));

        ++hunter_.hit_counter;
        hunter_.peak_hit_counter = std::max(hunter_.peak_hit_counter, hunter_.hit_counter);
        hunter_.combo_decay_ticks = kComboDecayTicks;
        hunter_.rank = rank_for_hits(hunter_.hit_counter);

        const float focus_gain = (move.hit_pulses >= 5u) ? 1.8f : 4.5f;
        hunter_.focus = std::min(hunter_.max_focus, hunter_.focus + focus_gain);

        if (!enemy.is_boss) {
            enemy.hitstun_ticks = std::max<std::uint16_t>(enemy.hitstun_ticks, 14u);
            enemy.telegraph_ticks = 0u;
            enemy.attack_active_ticks = 0u;
            const float kb_vx = (move.hit_pulses >= 5u) ? 0.9f : 2.2f;
            enemy.vel.x = hunter_.facing * kb_vx;
        } else {
            // Bosses resist knockback so multi-hit flurries stay cleanly connected
            enemy.vel.x += hunter_.facing * 0.25f;
        }

        if (enemy.hp <= 0.0f) {
            if (enemy.is_boss && enemy.current_form == 1u && enemy.max_forms >= 2u) {
                // 2-Form Boss Transformation (Dracula phase 150 / Lucifer phase 151)
                enemy.current_form = 2u;
                enemy.boss_transformed = true;
                enemy.transform_flash_ticks = 45u;
                enemy.telegraph_ticks = 0u;
                enemy.attack_active_ticks = 0u;
                enemy.recovery_ticks = 0u;
                enemy.hitstun_ticks = 0u;
                enemy.ai_cooldown_ticks = 28u;
                enemy.attack_connected = false;
                enemy.vel = {0.0f, 0.0f};

                const float f2_hp = (enemy.form2_max_hp > 0.0f)
                    ? enemy.form2_max_hp
                    : (enemy.max_hp * 1.35f);
                enemy.max_hp = f2_hp;
                enemy.hp = f2_hp;

                if (const BossSpec* spec = find_boss(enemy.boss_id)) {
                    const BossFormSpec& f2 = spec->forms[1];
                    enemy.name = f2.form_name.empty() ? spec->name : f2.form_name;
                    enemy.attack_damage = std::max(f2.attack_damage, enemy.attack_damage * 1.25f);
                    enemy.attack_reach = 2.75f * std::max(0.90f, f2.scale * 0.85f);
                    enemy.move_speed = 4.2f * std::max(0.90f, f2.aggression);
                    enemy.half_extents = {0.55f * f2.scale, 1.05f * f2.scale};
                    enemy.body_tint = f2.body_tint;
                    enemy.rim_tint = f2.rim_tint;
                    enemy.pos.y = enemy.half_extents.y;
                } else {
                    enemy.attack_damage *= 1.35f;
                    enemy.move_speed *= 1.25f;
                    enemy.body_tint = {0.72f, 0.08f, 0.14f};
                    enemy.rim_tint = {1.15f, 0.35f, 0.18f};
                }
            } else {
                enemy.hp = 0.0f;
                enemy.alive = false;
            }
        }
    }

    if (hit_any) {
        if (move.hit_pulses <= 2u || hunter_.pulses_emitted == 1u || hunter_.pulses_emitted == move.hit_pulses) {
            hunter_.hitstop_ticks = std::max(hunter_.hitstop_ticks, move.hitstop_ticks);
        }
        if (move.hit_pulses >= 4u && (hunter_.pulses_emitted & 1u) == 0u) {
            push_ribbon(hunter_, move, 1.95f, 0.24f, 0.18f, true);
        }
    }
}

void DescentPhaseSession::trigger_perfect_dodge() {
    hunter_.slowmo_ticks = kSlowmoDurationTicks;
    hunter_.world_time_scale = kSlowmoScale;
    ++perfect_dodges_triggered_;
    hunter_.focus = std::min(hunter_.max_focus, hunter_.focus + 35.0f);
    hunter_.dodge_cooldown_ticks = 0u;
    hunter_.perfect_dodge_window_ticks = 0u;
    hunter_.invuln_ticks = std::max<std::uint16_t>(hunter_.invuln_ticks, 24u);

    // Emit 3 cyan/crimson Shadow-Time afterimage ghosts
    const std::array<math::Vec3, 3> kTints = {{
        {0.25f, 0.92f, 1.35f},
        {1.35f, 0.20f, 0.45f},
        {0.35f, 0.85f, 1.45f}
    }};
    for (std::size_t i = 0u; i < kTints.size(); ++i) {
        const float offset = -hunter_.facing * (0.35f * static_cast<float>(i + 1u));
        push_afterimage(
            hunter_,
            {hunter_.pos.x + offset, hunter_.pos.y},
            hunter_.facing,
            kTints[i],
            0.30f,
            hunter_.active_move_idx);
    }
}

void DescentPhaseSession::update_enemies(float scaled_dt) {
    const bool slowmo_active = (hunter_.slowmo_ticks > 0u);
    const bool advance_ai_timers = !slowmo_active || ((ticks_elapsed_ & 3u) == 0u);

    bool any_alive = false;
    for (DescentEnemy& enemy : enemies_) {
        if (!enemy.alive) {
            continue;
        }
        any_alive = true;

        enemy.flash_ticks = dec_sat(enemy.flash_ticks);
        if (enemy.transform_flash_ticks > 0u) {
            enemy.transform_flash_ticks = dec_sat(enemy.transform_flash_ticks);
            enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 24.0f * scaled_dt);
            enemy.pos.x = math::clamp(enemy.pos.x + enemy.vel.x * scaled_dt, -kArenaHalfWidth, kArenaHalfWidth);
            enemy.pos.y = enemy.half_extents.y;
            continue;
        }

        if (enemy.hitstun_ticks > 0u) {
            if (advance_ai_timers) {
                enemy.hitstun_ticks = dec_sat(enemy.hitstun_ticks);
            }
            enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 18.0f * scaled_dt);
            enemy.pos.x = math::clamp(enemy.pos.x + enemy.vel.x * scaled_dt, -kArenaHalfWidth, kArenaHalfWidth);
            enemy.pos.y = enemy.half_extents.y;
            continue;
        }

        const float dx = hunter_.pos.x - enemy.pos.x;
        const float dy = hunter_.pos.y - enemy.pos.y;
        const float abs_dx = std::abs(dx);

        if (enemy.attack_active_ticks > 0u) {
            if (!enemy.attack_connected && !hunter_defeated_) {
                const float atk_min_x = (enemy.facing >= 0.0f)
                    ? (enemy.pos.x - 0.30f)
                    : (enemy.pos.x - enemy.attack_reach);
                const float atk_max_x = (enemy.facing >= 0.0f)
                    ? (enemy.pos.x + enemy.attack_reach)
                    : (enemy.pos.x + 0.30f);
                const float atk_min_y = enemy.pos.y - enemy.half_extents.y;
                const float atk_max_y = enemy.pos.y + enemy.half_extents.y + 0.45f;

                const float h_min_x = hunter_.pos.x - hunter_.half_extents.x;
                const float h_max_x = hunter_.pos.x + hunter_.half_extents.x;
                const float h_min_y = hunter_.pos.y - hunter_.half_extents.y;
                const float h_max_y = hunter_.pos.y + hunter_.half_extents.y;

                if (aabb_overlaps(atk_min_x, atk_min_y, atk_max_x, atk_max_y,
                                  h_min_x, h_min_y, h_max_x, h_max_y)) {
                    enemy.attack_connected = true;
                    if (hunter_.perfect_dodge_window_ticks > 0u) {
                        trigger_perfect_dodge();
                    } else if (hunter_.invuln_ticks == 0u) {
                        hunter_.hp = std::max(0.0f, hunter_.hp - enemy.attack_damage);
                        hunter_.invuln_ticks = 36u;
                        hunter_.hit_counter = 0u;
                        hunter_.combo_decay_ticks = 0u;
                        hunter_.rank = ComboRank::None;
                        hunter_.vel.x = enemy.facing * 5.2f;
                        hunter_.vel.y = std::max(hunter_.vel.y, 3.2f);
                        hunter_.grounded = false;
                        if (hunter_.hp <= 0.0f) {
                            hunter_defeated_ = true;
                        }
                    }
                }
            }

            enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 16.0f * scaled_dt);
            if (advance_ai_timers) {
                enemy.attack_active_ticks = dec_sat(enemy.attack_active_ticks);
                if (enemy.attack_active_ticks == 0u) {
                    enemy.recovery_ticks = enemy.is_boss
                        ? (enemy.current_form >= 2u ? std::uint16_t{20} : std::uint16_t{30})
                        : std::uint16_t{24};
                }
            }
        } else if (enemy.telegraph_ticks > 0u) {
            enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 32.0f * scaled_dt);
            if (advance_ai_timers) {
                enemy.telegraph_ticks = dec_sat(enemy.telegraph_ticks);
                if (enemy.telegraph_ticks == 0u) {
                    enemy.attack_active_ticks = enemy.is_boss ? std::uint16_t{14} : std::uint16_t{10};
                    enemy.attack_connected = false;
                    const float lunge = enemy.is_boss
                        ? (enemy.current_form >= 2u ? 7.8f : 6.2f)
                        : 4.8f;
                    enemy.vel.x = enemy.facing * lunge;
                }
            }
        } else if (enemy.recovery_ticks > 0u) {
            enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 28.0f * scaled_dt);
            if (advance_ai_timers) {
                enemy.recovery_ticks = dec_sat(enemy.recovery_ticks);
                if (enemy.recovery_ticks == 0u) {
                    enemy.ai_cooldown_ticks = enemy.is_boss
                        ? (enemy.current_form >= 2u ? std::uint16_t{18} : std::uint16_t{32})
                        : std::uint16_t{30};
                }
            }
        } else {
            if (abs_dx > 0.08f) {
                enemy.facing = dx >= 0.0f ? 1.0f : -1.0f;
            }
            if (advance_ai_timers) {
                enemy.ai_cooldown_ticks = dec_sat(enemy.ai_cooldown_ticks);
            }
            if (abs_dx > enemy.attack_reach * 0.72f) {
                enemy.vel.x = move_toward(enemy.vel.x, enemy.facing * enemy.move_speed, 26.0f * scaled_dt);
            } else {
                enemy.vel.x = move_toward(enemy.vel.x, 0.0f, 30.0f * scaled_dt);
            }

            if (abs_dx <= enemy.attack_reach &&
                std::abs(dy) <= 2.6f &&
                enemy.ai_cooldown_ticks == 0u &&
                !hunter_defeated_) {
                enemy.telegraph_ticks = enemy.is_boss
                    ? (enemy.current_form >= 2u ? std::uint16_t{20} : std::uint16_t{30})
                    : std::uint16_t{22};
                enemy.vel.x = 0.0f;
            }
        }

        enemy.pos.x = math::clamp(enemy.pos.x + enemy.vel.x * scaled_dt, -kArenaHalfWidth, kArenaHalfWidth);
        enemy.pos.y = enemy.half_extents.y;
    }

    if (!any_alive && !phase_cleared_) {
        if (current_wave_ < total_waves_) {
            ++current_wave_;
            spawn_wave(current_wave_);
        } else {
            phase_cleared_ = true;
        }
    }
}

void DescentPhaseSession::step_tick(const HunterInput& input, float dt_sec) {
    if (!std::isfinite(dt_sec) || dt_sec <= 0.0f) {
        return;
    }
    const float safe_dt = std::min(dt_sec, 0.05f);
    const float move_x = std::isfinite(input.move_x) ? math::clamp(input.move_x, -1.0f, 1.0f) : 0.0f;

    ++ticks_elapsed_;

    // Update visual trails (afterimages & slash ribbons) in real time
    for (AfterimageGhost& ghost : hunter_.afterimages) {
        ghost.life_sec -= safe_dt;
        if (ghost.max_life_sec > 1e-5f) {
            ghost.alpha = 0.72f * math::saturate(ghost.life_sec / ghost.max_life_sec);
        }
    }
    hunter_.afterimages.erase(
        std::remove_if(hunter_.afterimages.begin(), hunter_.afterimages.end(),
                       [](const AfterimageGhost& g) { return g.life_sec <= 0.0f; }),
        hunter_.afterimages.end());

    for (SlashRibbon& ribbon : hunter_.ribbons) {
        ribbon.life_sec -= safe_dt;
    }
    hunter_.ribbons.erase(
        std::remove_if(hunter_.ribbons.begin(), hunter_.ribbons.end(),
                       [](const SlashRibbon& r) { return r.life_sec <= 0.0f; }),
        hunter_.ribbons.end());

    // Preserve attack/jump buffers during hitstop freeze frames
    if (hunter_.hitstop_ticks > 0u) {
        hunter_.hitstop_ticks = dec_sat(hunter_.hitstop_ticks);
        if (input.jump_pressed) {
            hunter_.jump_buffer_ticks = kJumpBufferTicks;
        }
        if (input.attack_pressed) {
            hunter_.attack_buffer_ticks = kAttackBufferTicks;
        }
        return;
    }

    if (hunter_defeated_) {
        return;
    }

    // Tick down hunter timers
    hunter_.coyote_ticks = dec_sat(hunter_.coyote_ticks);
    hunter_.jump_buffer_ticks = dec_sat(hunter_.jump_buffer_ticks);
    hunter_.attack_buffer_ticks = dec_sat(hunter_.attack_buffer_ticks);
    hunter_.combo_chain_window_ticks = dec_sat(hunter_.combo_chain_window_ticks);
    hunter_.dodge_cooldown_ticks = dec_sat(hunter_.dodge_cooldown_ticks);
    hunter_.perfect_dodge_window_ticks = dec_sat(hunter_.perfect_dodge_window_ticks);
    hunter_.invuln_ticks = dec_sat(hunter_.invuln_ticks);
    hunter_.afterimage_emit_cd = dec_sat(hunter_.afterimage_emit_cd);

    if (hunter_.combo_chain_window_ticks == 0u && !hunter_.attacking) {
        hunter_.next_ground_step = 0u;
    }

    // Slow-motion (Shadow-Time) clock & combo decay pause
    if (hunter_.slowmo_ticks > 0u) {
        hunter_.slowmo_ticks = dec_sat(hunter_.slowmo_ticks);
        hunter_.world_time_scale = (hunter_.slowmo_ticks > 0u) ? kSlowmoScale : 1.0f;
    } else {
        hunter_.world_time_scale = 1.0f;
        if (hunter_.combo_decay_ticks > 0u) {
            hunter_.combo_decay_ticks = dec_sat(hunter_.combo_decay_ticks);
            if (hunter_.combo_decay_ticks == 0u) {
                hunter_.hit_counter = 0u;
                hunter_.rank = ComboRank::None;
            }
        }
    }

    if (hunter_.grounded) {
        hunter_.coyote_ticks = kCoyoteTicks;
        hunter_.jumps_remaining = hunter_.max_jumps;
    }

    if (input.jump_pressed) {
        hunter_.jump_buffer_ticks = kJumpBufferTicks;
    }
    if (input.attack_pressed) {
        hunter_.attack_buffer_ticks = kAttackBufferTicks;
    }

    if (hunter_.dodge_ticks == 0u && !hunter_.attacking && std::abs(move_x) > 0.08f) {
        hunter_.facing = move_x > 0.0f ? 1.0f : -1.0f;
    }

    // Dodge trigger (also cancels attack cleanly like SoTN backdash)
    if (input.dodge_pressed && hunter_.dodge_ticks == 0u && hunter_.dodge_cooldown_ticks == 0u) {
        hunter_.attacking = false;
        hunter_.move_tick = 0u;
        hunter_.pulses_emitted = 0u;

        hunter_.dodge_ticks = kDodgeTicks;
        hunter_.invuln_ticks = std::max(hunter_.invuln_ticks, kDodgeInvulnTicks);
        hunter_.perfect_dodge_window_ticks = kPerfectDodgeWindowTicks;
        hunter_.dodge_cooldown_ticks = kDodgeCooldownTicks;

        const float dash_dir = (std::abs(move_x) > 0.10f)
            ? (move_x > 0.0f ? 1.0f : -1.0f)
            : -hunter_.facing;
        const float dash_speed = has_relic(hunter_.unlocked_relics, RelicBit::AbyssalStep)
            ? kDodgeSpeedAbyssal
            : kDodgeSpeedBase;
        hunter_.vel.x = dash_dir * dash_speed;
        push_afterimage(hunter_, hunter_.pos, hunter_.facing, {0.42f, 0.78f, 1.15f}, 0.22f, hunter_.active_move_idx);
    }

    // Jump & Double Jump execution
    if (hunter_.jump_buffer_ticks > 0u) {
        const bool can_ground_jump = hunter_.grounded || hunter_.coyote_ticks > 0u;
        const bool can_air_jump = !can_ground_jump && hunter_.jumps_remaining > 0u;
        if (can_ground_jump || can_air_jump) {
            hunter_.vel.y = can_ground_jump ? kJumpImpulse : kDoubleJumpImpulse;
            hunter_.grounded = false;
            hunter_.coyote_ticks = 0u;
            hunter_.jump_buffer_ticks = 0u;
            if (can_ground_jump) {
                hunter_.jumps_remaining = hunter_.max_jumps > 0u
                    ? static_cast<std::uint8_t>(hunter_.max_jumps - 1u)
                    : std::uint8_t{0};
            } else {
                hunter_.jumps_remaining = static_cast<std::uint8_t>(hunter_.jumps_remaining - 1u);
                push_afterimage(hunter_, hunter_.pos, hunter_.facing, {0.55f, 0.85f, 1.25f}, 0.20f, 7u);
            }
            if (hunter_.dodge_ticks > 0u) {
                hunter_.dodge_ticks = 0u;
            }
        }
    }

    // Combat move triggers & chaining (7-hit ground + Air Slash + Shadow-Time Flurry)
    const auto& table = combo_table();
    const bool can_cancel = !hunter_.attacking ||
                            (hunter_.move_tick >= table[hunter_.active_move_idx].cancel_from_tick);

    if (hunter_.dodge_ticks == 0u) {
        if (input.flurry_special_pressed && hunter_.focus >= 25.0f &&
            (!hunter_.attacking || hunter_.active_move_idx != 8u || can_cancel)) {
            if (std::abs(move_x) > 0.08f) {
                hunter_.facing = move_x > 0.0f ? 1.0f : -1.0f;
            }
            hunter_.focus = std::max(0.0f, hunter_.focus - 25.0f);
            start_combo_move(8u);
        } else if (hunter_.attack_buffer_ticks > 0u && can_cancel) {
            if (std::abs(move_x) > 0.08f) {
                hunter_.facing = move_x > 0.0f ? 1.0f : -1.0f;
            }
            if (hunter_.slowmo_ticks > 0u && hunter_.active_move_idx != 8u) {
                start_combo_move(8u);
            } else if (!hunter_.grounded) {
                start_combo_move(7u);
            } else {
                const std::uint8_t step = hunter_.next_ground_step;
                hunter_.next_ground_step = static_cast<std::uint8_t>((step + 1u) % 7u);
                start_combo_move(step);
            }
        }
    }

    // Advance active attack & emit multi-hit pulses
    if (hunter_.attacking) {
        const ComboStepSpec& move = table[hunter_.active_move_idx];
        const std::uint16_t active_start = move.startup_ticks;
        const std::uint16_t active_len = std::max<std::uint16_t>(1u, move.active_ticks);
        const std::uint16_t active_end = static_cast<std::uint16_t>(active_start + active_len);
        const std::uint16_t total_ticks = static_cast<std::uint16_t>(active_end + move.recovery_ticks);

        if (hunter_.move_tick >= active_start && hunter_.move_tick < active_end) {
            const std::uint32_t elapsed_active = static_cast<std::uint32_t>(hunter_.move_tick - active_start + 1u);
            const std::uint32_t desired_pulses =
                (elapsed_active * static_cast<std::uint32_t>(move.hit_pulses) +
                 static_cast<std::uint32_t>(active_len) - 1u) /
                static_cast<std::uint32_t>(active_len);
            const std::uint8_t target_pulses = static_cast<std::uint8_t>(
                std::min<std::uint32_t>(move.hit_pulses, desired_pulses));

            while (hunter_.pulses_emitted < target_pulses) {
                ++hunter_.pulses_emitted;
                apply_hunter_hit_pulse(move);
            }
        }

        hunter_.move_tick = static_cast<std::uint16_t>(hunter_.move_tick + 1u);
        if (hunter_.move_tick >= total_ticks) {
            hunter_.attacking = false;
            hunter_.move_tick = 0u;
            hunter_.pulses_emitted = 0u;
        }
    }

    // Horizontal & vertical kinematics
    if (hunter_.dodge_ticks > 0u) {
        hunter_.dodge_ticks = dec_sat(hunter_.dodge_ticks);
        if (hunter_.dodge_ticks <= 5u) {
            hunter_.vel.x *= 0.82f;
        }
        if (hunter_.afterimage_emit_cd == 0u) {
            hunter_.afterimage_emit_cd = 4u;
            push_afterimage(hunter_, hunter_.pos, hunter_.facing, {0.35f, 0.72f, 1.10f}, 0.20f, hunter_.active_move_idx);
        }
    } else if (hunter_.attacking) {
        const float drag = hunter_.grounded ? 26.0f : 12.0f;
        const float target_vx = move_x * (hunter_.grounded ? 1.8f : 3.6f);
        hunter_.vel.x = move_toward(hunter_.vel.x, target_vx, drag * safe_dt);
        if (hunter_.slowmo_ticks > 0u && hunter_.afterimage_emit_cd == 0u) {
            hunter_.afterimage_emit_cd = 5u;
            push_afterimage(hunter_, hunter_.pos, hunter_.facing, {1.15f, 0.28f, 0.55f}, 0.22f, hunter_.active_move_idx);
        }
    } else {
        const float target_vx = move_x * kMaxRunSpeed;
        const bool reversing = (hunter_.vel.x * target_vx) < 0.0f;
        const float rate = hunter_.grounded
            ? ((std::abs(target_vx) > 1e-4f && !reversing) ? kGroundAccel : kGroundDecel)
            : ((std::abs(target_vx) > 1e-4f && !reversing) ? kAirAccel : kAirDecel);
        hunter_.vel.x = move_toward(hunter_.vel.x, target_vx, rate * safe_dt);
    }

    // Asymmetric gravity with variable short-hop cut when jump_held is released
    float gravity = kGravityDown;
    if (hunter_.vel.y > 0.0f) {
        gravity = (!input.jump_held && !hunter_.attacking) ? kGravityUpShortHop : kGravityUp;
    } else if (hunter_.attacking && hunter_.active_move_idx == 7u) {
        // Aerial Cyclone gently cushions descent for extended air combos
        gravity = kGravityUp * 0.45f;
    }
    hunter_.vel.y = std::max(hunter_.vel.y + gravity * safe_dt, kTerminalVelY);

    const float prev_foot_y = hunter_.pos.y - hunter_.half_extents.y;
    hunter_.pos.x = math::clamp(hunter_.pos.x + hunter_.vel.x * safe_dt, -kArenaHalfWidth, kArenaHalfWidth);
    hunter_.pos.y += hunter_.vel.y * safe_dt;
    hunter_.grounded = false;

    const float new_foot_y = hunter_.pos.y - hunter_.half_extents.y;

    // One-way landing on elevated 2.5D platforms (indices 1..N-1)
    if (hunter_.vel.y <= 0.0f) {
        for (std::size_t p = 1u; p < platforms_.size(); ++p) {
            const auto& plat = platforms_[p];
            if ((hunter_.pos.x + hunter_.half_extents.x) > plat.min_x &&
                (hunter_.pos.x - hunter_.half_extents.x) < plat.max_x &&
                prev_foot_y >= (plat.max_y - 0.14f) &&
                new_foot_y <= plat.max_y) {
                hunter_.pos.y = plat.max_y + hunter_.half_extents.y;
                hunter_.vel.y = 0.0f;
                hunter_.grounded = true;
                break;
            }
        }
    }

    // Solid main arena floor at y = 0.0
    if ((hunter_.pos.y - hunter_.half_extents.y) <= 0.0f) {
        hunter_.pos.y = hunter_.half_extents.y;
        hunter_.vel.y = 0.0f;
        hunter_.grounded = true;
    }

    if (hunter_.grounded) {
        hunter_.coyote_ticks = kCoyoteTicks;
        hunter_.jumps_remaining = hunter_.max_jumps;
    }

    // Secret alcove discovery via Double Jump
    if (phase_.has_secret_alcove && !secret_discovered_) {
        const float dist_to_secret = math::length(hunter_.pos - secret_alcove_pos_);
        if (dist_to_secret <= 1.85f) {
            secret_discovered_ = true;
            hunter_.focus = std::min(hunter_.max_focus, hunter_.focus + 25.0f);
            hunter_.hp = std::min(hunter_.max_hp, hunter_.hp + 20.0f);
            push_afterimage(hunter_, hunter_.pos, hunter_.facing, {1.25f, 0.95f, 0.35f}, 0.32f, 0u);
        }
    }

    // Passive focus regeneration
    hunter_.focus = std::min(hunter_.max_focus, hunter_.focus + 2.5f * safe_dt);

    // Step enemies/bosses under Shadow-Time scaled dt
    const float scaled_dt = safe_dt * hunter_.world_time_scale;
    update_enemies(scaled_dt);
}

} // namespace umbra::descent
