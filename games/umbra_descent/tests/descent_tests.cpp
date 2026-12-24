#include "descent/CampaignData.hpp"
#include "descent/DarkCartoonRenderer.hpp"
#include "descent/HunterCombat.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void report_failure(const char* file, int line, const char* expr) {
    ++g_failures;
    std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << '\n';
}

#define DESCENT_CHECK(expr)                              \
    do {                                                 \
        ++g_checks;                                      \
        if (!(expr)) {                                   \
            report_failure(__FILE__, __LINE__, #expr);   \
        }                                                \
    } while (false)

#define DESCENT_CHECK_NEAR(a, b, eps)                                             \
    do {                                                                          \
        ++g_checks;                                                               \
        const double va = static_cast<double>(a);                                 \
        const double vb = static_cast<double>(b);                                 \
        if (!std::isfinite(va) || !std::isfinite(vb) ||                           \
            std::fabs(va - vb) > static_cast<double>(eps)) {                      \
            report_failure(__FILE__, __LINE__, #a " ~= " #b);                     \
            std::cerr << "       got " << va << " vs expected " << vb << '\n';    \
        }                                                                         \
    } while (false)

[[nodiscard]] float rgb_luminance(const umbra::math::Vec3& c) noexcept {
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

[[nodiscard]] bool vec2_finite(const umbra::math::Vec2& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y);
}

[[nodiscard]] bool vec3_finite(const umbra::math::Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void test_campaign_data() {
    using namespace umbra::descent;

    DESCENT_CHECK(kTotalPhases == 151u);
    DESCENT_CHECK(kStageCount == 5u);
    DESCENT_CHECK(kBiomeCount == 10u);

    // Validate all 10 biomes
    const auto& biomes = all_biomes();
    DESCENT_CHECK(biomes.size() == kBiomeCount);
    for (std::size_t i = 0u; i < biomes.size(); ++i) {
        const BiomeVisualProfile& b = biomes[i];
        DESCENT_CHECK(static_cast<std::size_t>(b.id) == i);
        DESCENT_CHECK(!b.name.empty());
        DESCENT_CHECK(!b.motif.empty());
        DESCENT_CHECK(vec3_finite(b.sky_top) && vec3_finite(b.sky_horizon));
        DESCENT_CHECK(vec3_finite(b.ground_tint) && vec3_finite(b.fog_color));
        DESCENT_CHECK(vec3_finite(b.rim_color) && vec3_finite(b.ink_outline_color));
        DESCENT_CHECK(vec3_finite(b.accent_light) && vec3_finite(b.ambient_particle_color));
        DESCENT_CHECK(std::isfinite(b.fog_density) && b.fog_density >= 0.0f);
        DESCENT_CHECK(std::isfinite(b.rim_intensity) && b.rim_intensity > 0.0f);
        DESCENT_CHECK(std::isfinite(b.ink_thickness) && b.ink_thickness > 0.0f);
        DESCENT_CHECK(!biome_name(b.id).empty());
        DESCENT_CHECK(biome_profile(b.id).id == b.id);
    }

    // Validate stage & phase kind labels
    const std::array<StageId, 5> stages = {
        StageId::ForestAndSwamp,
        StageId::MirageAndDesert,
        StageId::DesertCastle,
        StageId::Underworld,
        StageId::UnderworldCore
    };
    for (StageId s : stages) {
        DESCENT_CHECK(!stage_name(s).empty());
    }
    const std::array<PhaseKind, 5> kinds = {
        PhaseKind::LinearTraversal,
        PhaseKind::MetroidvaniaSecret,
        PhaseKind::WaveArena,
        PhaseKind::RelicSanctum,
        PhaseKind::BossSanctum
    };
    for (PhaseKind k : kinds) {
        DESCENT_CHECK(!phase_kind_name(k).empty());
    }

    // Validate all 151 phases: stages 1..5, all 10 biomes covered, strictly increasing darkness 0.0 -> 1.0
    std::array<bool, kBiomeCount> biome_covered{};
    float prev_darkness = -1.0f;

    for (std::uint32_t ph = 1u; ph <= kTotalPhases; ++ph) {
        const PhaseSpec spec = build_phase_spec(ph);
        DESCENT_CHECK(spec.phase_number == ph);

        StageId expected_stage = StageId::ForestAndSwamp;
        if (ph <= 30u) {
            expected_stage = StageId::ForestAndSwamp;
        } else if (ph <= 60u) {
            expected_stage = StageId::MirageAndDesert;
        } else if (ph <= 90u) {
            expected_stage = StageId::DesertCastle;
        } else if (ph <= 120u) {
            expected_stage = StageId::Underworld;
        } else {
            expected_stage = StageId::UnderworldCore;
        }
        DESCENT_CHECK(spec.stage == expected_stage);

        const auto biome_idx = static_cast<std::size_t>(spec.biome);
        DESCENT_CHECK(biome_idx < kBiomeCount);
        if (biome_idx < kBiomeCount) {
            biome_covered[biome_idx] = true;
        }

        DESCENT_CHECK(std::isfinite(spec.darkness_intensity));
        DESCENT_CHECK(spec.darkness_intensity >= 0.0f && spec.darkness_intensity <= 1.0f);
        if (ph == 1u) {
            DESCENT_CHECK_NEAR(spec.darkness_intensity, 0.0f, 1e-4f);
        } else {
            DESCENT_CHECK(spec.darkness_intensity > prev_darkness);
        }
        if (ph == kTotalPhases) {
            DESCENT_CHECK_NEAR(spec.darkness_intensity, 1.0f, 1e-4f);
        }
        prev_darkness = spec.darkness_intensity;

        DESCENT_CHECK(spec.wave_count >= 1u);
        DESCENT_CHECK(std::isfinite(spec.enemy_hp_scale) && spec.enemy_hp_scale > 0.0f);
        DESCENT_CHECK(!spec.stage_name.empty());
        DESCENT_CHECK(!spec.biome_name.empty());
    }

    for (std::size_t i = 0u; i < kBiomeCount; ++i) {
        DESCENT_CHECK(biome_covered[i]);
    }

    // Lighting progression: phase 151 darker sky and more intense atmosphere than phase 1
    const BiomeVisualProfile light1 = evaluate_phase_lighting(1u);
    const BiomeVisualProfile light151 = evaluate_phase_lighting(kTotalPhases);
    const float sky_lum1 = rgb_luminance(light1.sky_top) + rgb_luminance(light1.sky_horizon);
    const float sky_lum151 = rgb_luminance(light151.sky_top) + rgb_luminance(light151.sky_horizon);
    DESCENT_CHECK(sky_lum151 < sky_lum1);
    DESCENT_CHECK(light151.rim_intensity > light1.rim_intensity ||
                  light151.fog_density > light1.fog_density ||
                  light151.ink_thickness > light1.ink_thickness);

    // Validate all 8 named bosses at exact phases
    struct ExpectedBoss {
        std::uint32_t phase;
        BossId id;
        std::uint8_t forms;
    };
    const std::array<ExpectedBoss, 16> expected_bosses = {{
        {10u,  BossId::BriarStalker,     1u},
        {20u,  BossId::SwampHydra,       1u},
        {30u,  BossId::ForestLord,       1u},
        {40u,  BossId::MirageWraith,     1u},
        {50u,  BossId::SandColossus,     1u},
        {60u,  BossId::SandSultan,       1u},
        {70u,  BossId::AlphaGargoyle,    1u},
        {80u,  BossId::TorchExecutioner, 1u},
        {90u,  BossId::CastleLord,       1u},
        {100u, BossId::MagmaDemon,       1u},
        {110u, BossId::AshKnight,        1u},
        {120u, BossId::UnderworldLord,   1u},
        {130u, BossId::FallenAngel,      1u},
        {140u, BossId::PrimordialBeast,  1u},
        {150u, BossId::Dracula,          2u},
        {151u, BossId::Lucifer,          2u}
    }};

    const auto& bosses = all_bosses();
    DESCENT_CHECK(bosses.size() == kBossCount);
    DESCENT_CHECK(bosses.size() == expected_bosses.size());

    for (const ExpectedBoss& eb : expected_bosses) {
        const BossSpec* by_phase = boss_for_phase(eb.phase);
        const BossSpec* by_id = find_boss(eb.id);
        DESCENT_CHECK(by_phase != nullptr);
        DESCENT_CHECK(by_id != nullptr);
        if (by_phase != nullptr && by_id != nullptr) {
            DESCENT_CHECK(by_phase->id == eb.id);
            DESCENT_CHECK(by_id->id == eb.id);
            DESCENT_CHECK(by_phase->phase_number == eb.phase);
            DESCENT_CHECK(!by_phase->name.empty());
            DESCENT_CHECK(!by_phase->title.empty());
            DESCENT_CHECK(by_phase->form_count == eb.forms);
            for (std::uint8_t f = 0u; f < by_phase->form_count; ++f) {
                const BossFormSpec& fs = by_phase->forms[f];
                DESCENT_CHECK(!fs.form_name.empty());
                DESCENT_CHECK(fs.max_hp > 0.0f);
                DESCENT_CHECK(fs.scale > 0.0f);
                DESCENT_CHECK(fs.attack_damage > 0.0f);
                DESCENT_CHECK(!fs.signature_move.empty());
            }
        }
        const PhaseSpec pspec = build_phase_spec(eb.phase);
        DESCENT_CHECK(pspec.boss_id == eb.id);
        DESCENT_CHECK(pspec.kind == PhaseKind::BossSanctum);
    }

    // Spot-check non-boss phases
    DESCENT_CHECK(boss_for_phase(1u) == nullptr);
    DESCENT_CHECK(boss_for_phase(59u) == nullptr);
    DESCENT_CHECK(boss_for_phase(149u) == nullptr);
}

void test_ground_seven_hit_combo() {
    using namespace umbra::descent;

    const auto& table = DescentPhaseSession::combo_table();
    DESCENT_CHECK(table.size() == 9u);
    for (std::size_t i = 0u; i < table.size(); ++i) {
        DESCENT_CHECK(table[i].step_index == static_cast<std::uint8_t>(i));
        DESCENT_CHECK(!table[i].name.empty());
        DESCENT_CHECK(table[i].active_ticks > 0u);
        DESCENT_CHECK(table[i].hit_pulses >= 1u);
        DESCENT_CHECK(table[i].damage_per_pulse > 0.0f);
    }

    DescentPhaseSession session;
    session.load_phase(1u, static_cast<std::uint32_t>(RelicBit::All), false);

    // Move enemies far away so we validate the clean uninterrupted 7-step ground combo chain
    for (DescentEnemy& e : session.enemies_mut()) {
        e.pos.x = 40.0f;
    }

    // Settle on ground
    for (int t = 0; t < 10; ++t) {
        session.step_tick(HunterInput{});
    }
    DESCENT_CHECK(session.hunter().grounded);

    std::array<bool, 7> seen_steps{};
    std::uint8_t target_step = 0u;

    for (int tick = 0; tick < 600 && target_step < 7u; ++tick) {
        HunterInput in{};
        const HunterState& h = session.hunter();

        if (!h.attacking) {
            in.attack_pressed = true;
        } else if (h.active_move_idx < 7u) {
            seen_steps[h.active_move_idx] = true;
            if (h.active_move_idx == target_step) {
                const ComboStepSpec& spec = table[h.active_move_idx];
                if (h.move_tick >= spec.cancel_from_tick) {
                    in.attack_pressed = true;
                }
            } else if (h.active_move_idx > target_step) {
                target_step = h.active_move_idx;
            }
        }

        session.step_tick(in);

        const HunterState& after = session.hunter();
        if (after.attacking && after.active_move_idx < 7u) {
            seen_steps[after.active_move_idx] = true;
            if (after.active_move_idx > target_step) {
                target_step = after.active_move_idx;
            }
            if (target_step == 6u && seen_steps[6u]) {
                break;
            }
        }
    }

    for (std::size_t step = 0u; step < 7u; ++step) {
        DESCENT_CHECK(seen_steps[step]);
    }
}

void test_double_jump_and_air_slash() {
    using namespace umbra::descent;

    DescentPhaseSession session;
    session.load_phase(1u, static_cast<std::uint32_t>(RelicBit::All), false);
    for (DescentEnemy& e : session.enemies_mut()) {
        e.pos.x = 40.0f;
    }

    for (int t = 0; t < 10; ++t) {
        session.step_tick(HunterInput{});
    }
    DESCENT_CHECK(session.hunter().grounded);
    DESCENT_CHECK(session.hunter().jumps_remaining == 2u);

    // Jump 1 from ground
    HunterInput jump1{};
    jump1.jump_pressed = true;
    jump1.jump_held = true;
    session.step_tick(jump1);
    DESCENT_CHECK(session.hunter().jumps_remaining == 1u);
    DESCENT_CHECK(session.hunter().vel.y > 0.0f);

    // Ascend briefly in air with jump_pressed released
    for (int t = 0; t < 10; ++t) {
        HunterInput mid{};
        mid.jump_held = true;
        session.step_tick(mid);
    }
    DESCENT_CHECK(!session.hunter().grounded);

    // Jump 2 (Double Jump) in mid-air
    HunterInput jump2{};
    jump2.jump_pressed = true;
    jump2.jump_held = true;
    session.step_tick(jump2);
    DESCENT_CHECK(!session.hunter().grounded);
    DESCENT_CHECK(session.hunter().jumps_remaining == 0u);
    DESCENT_CHECK(session.hunter().vel.y > 0.0f);

    // Air Slash (step 7) while airborne
    HunterInput air_atk{};
    air_atk.attack_pressed = true;
    session.step_tick(air_atk);
    DESCENT_CHECK(!session.hunter().grounded);
    DESCENT_CHECK(session.hunter().attacking);
    DESCENT_CHECK(session.hunter().active_move_idx == 7u);
}

void test_combo_200_plus_hits_and_sss_rank() {
    using namespace umbra::descent;

    // Pick a high-stage WaveArena or Boss arena with high HP pool for real multi-hit combo scaling
    std::uint32_t arena_phase = 151u;
    for (std::uint32_t ph = 121u; ph <= 149u; ++ph) {
        const PhaseSpec ps = build_phase_spec(ph);
        if (ps.kind == PhaseKind::WaveArena && ps.enemy_budget >= 6u) {
            arena_phase = ph;
            break;
        }
    }

    DescentPhaseSession session;
    session.load_phase(arena_phase, static_cast<std::uint32_t>(RelicBit::All), false);

    // Ensure enemies are clustered in front of the hunter in the arena and tanky enough to sustain 200+ hits
    const float anchor_x = session.hunter().pos.x + 1.4f;
    for (std::size_t idx = 0u; idx < session.enemies_mut().size(); ++idx) {
        DescentEnemy& e = session.enemies_mut()[idx];
        e.pos.x = anchor_x + 0.12f * static_cast<float>(idx % 4u);
        e.max_hp = std::max(e.max_hp, 6000.0f);
        e.hp = e.max_hp;
    }

    const auto& table = DescentPhaseSession::combo_table();
    bool reached_target = false;
    ComboRank peak_rank = ComboRank::None;

    for (int tick = 0; tick < 3600; ++tick) {
        // Keep hunter healthy during combo endurance test without fabricating any hits
        if (session.hunter().hp < session.hunter().max_hp * 0.5f) {
            session.hunter_mut().hp = session.hunter().max_hp;
        }

        // Find nearest alive enemy to stay engaged
        const DescentEnemy* nearest = nullptr;
        float best_dist = std::numeric_limits<float>::max();
        for (const DescentEnemy& e : session.enemies()) {
            if (!e.alive) {
                continue;
            }
            const float d = std::fabs(e.pos.x - session.hunter().pos.x);
            if (d < best_dist) {
                best_dist = d;
                nearest = &e;
            }
        }
        if (nearest == nullptr) {
            break;
        }

        HunterInput in{};
        const HunterState& h = session.hunter();
        const float dx = nearest->pos.x - h.pos.x;
        if (std::fabs(dx) > 1.35f) {
            in.move_x = dx > 0.0f ? 1.0f : -1.0f;
        } else {
            // Face the target
            if ((dx > 0.05f && h.facing < 0.0f) || (dx < -0.05f && h.facing > 0.0f)) {
                in.move_x = dx > 0.0f ? 1.0f : -1.0f;
            }

            // Trigger Shadow-Time Flurry special when focus/slowmo permits, otherwise chain 7-hit ground combo
            if (!h.attacking) {
                if (h.focus >= 35.0f && (tick % 3 == 0)) {
                    in.flurry_special_pressed = true;
                } else {
                    in.attack_pressed = true;
                }
            } else if (h.active_move_idx < table.size()) {
                const ComboStepSpec& spec = table[h.active_move_idx];
                if (h.move_tick >= spec.cancel_from_tick) {
                    if (h.focus >= 50.0f && h.active_move_idx != 8u && h.active_move_idx != 4u) {
                        in.flurry_special_pressed = true;
                    } else {
                        in.attack_pressed = true;
                    }
                }
            }
        }

        session.step_tick(in);

        const HunterState& after = session.hunter();
        if (static_cast<std::uint8_t>(after.rank) > static_cast<std::uint8_t>(peak_rank)) {
            peak_rank = after.rank;
        }
        if (after.peak_hit_counter >= 200u &&
            static_cast<std::uint8_t>(after.rank) >= static_cast<std::uint8_t>(ComboRank::SSS)) {
            reached_target = true;
            break;
        }
    }

    DESCENT_CHECK(reached_target);
    DESCENT_CHECK(session.hunter().peak_hit_counter >= 200u);
    DESCENT_CHECK(static_cast<std::uint8_t>(peak_rank) >= static_cast<std::uint8_t>(ComboRank::SSS));
    DESCENT_CHECK(static_cast<std::uint8_t>(DescentPhaseSession::rank_for_hits(200u)) >=
                  static_cast<std::uint8_t>(ComboRank::SSS));
    DESCENT_CHECK(!DescentPhaseSession::rank_label(peak_rank).empty());
}

void test_perfect_dodge_slow_motion() {
    using namespace umbra::descent;

    DescentPhaseSession session;
    session.load_phase(30u, static_cast<std::uint32_t>(RelicBit::All), false);
    DESCENT_CHECK(!session.enemies().empty());

    // Position the hunter right in front of the enemy/boss so its attack threatens immediately
    if (!session.enemies_mut().empty()) {
        DescentEnemy& attacker = session.enemies_mut()[0];
        attacker.pos.x = session.hunter().pos.x + 1.15f;
        attacker.pos.y = session.hunter().pos.y;
        attacker.facing = -1.0f;
        attacker.ai_cooldown_ticks = 0u;
    }

    bool observed_slowmo = false;
    float min_time_scale = 1.0f;
    std::uint16_t max_slowmo_ticks = 0u;

    for (int tick = 0; tick < 480; ++tick) {
        HunterInput in{};
        if (!session.enemies().empty()) {
            const DescentEnemy& attacker = session.enemies()[0];
            const bool enemy_striking_soon =
                (attacker.telegraph_ticks > 0u && attacker.telegraph_ticks <= 2u) ||
                (attacker.attack_active_ticks > 0u && !attacker.attack_connected);

            if (enemy_striking_soon &&
                session.hunter().dodge_ticks == 0u &&
                session.hunter().dodge_cooldown_ticks == 0u) {
                in.dodge_pressed = true;
            }
        }

        session.step_tick(in);

        const HunterState& h = session.hunter();
        if (h.slowmo_ticks > max_slowmo_ticks) {
            max_slowmo_ticks = h.slowmo_ticks;
        }
        if (h.world_time_scale < min_time_scale) {
            min_time_scale = h.world_time_scale;
        }
        if (session.perfect_dodges_triggered() >= 1u &&
            h.slowmo_ticks > 0u &&
            h.world_time_scale < 0.5f) {
            observed_slowmo = true;
            break;
        }
    }

    DESCENT_CHECK(observed_slowmo);
    DESCENT_CHECK(session.perfect_dodges_triggered() >= 1u);
    DESCENT_CHECK(max_slowmo_ticks > 0u);
    DESCENT_CHECK(min_time_scale < 0.5f);
}

void verify_two_form_boss(std::uint32_t phase_num, umbra::descent::BossId expected_boss) {
    using namespace umbra::descent;

    DescentPhaseSession session;
    session.load_phase(phase_num, static_cast<std::uint32_t>(RelicBit::All), false);

    const DescentEnemy* boss_ro = session.active_boss();
    DESCENT_CHECK(boss_ro != nullptr);
    if (boss_ro == nullptr) {
        return;
    }
    DESCENT_CHECK(boss_ro->is_boss);
    DESCENT_CHECK(boss_ro->boss_id == expected_boss);
    DESCENT_CHECK(boss_ro->current_form == 1u);
    DESCENT_CHECK(boss_ro->max_forms == 2u);
    DESCENT_CHECK(boss_ro->form2_max_hp > 0.0f);
    DESCENT_CHECK(!session.phase_cleared());

    auto find_boss_mut = [&]() -> DescentEnemy* {
        for (DescentEnemy& e : session.enemies_mut()) {
            if (e.is_boss && e.boss_id == expected_boss) {
                return &e;
            }
        }
        return nullptr;
    };

    // Deal lethal blow to Form 1 -> must transition to Form 2 without clearing the phase
    DescentEnemy* boss = find_boss_mut();
    DESCENT_CHECK(boss != nullptr);
    if (boss == nullptr) {
        return;
    }
    boss->hp = 1.0f;
    session.hunter_mut().pos.x = boss->pos.x - 1.2f;
    session.hunter_mut().pos.y = boss->pos.y;
    session.hunter_mut().facing = 1.0f;

    bool transitioned = false;
    for (int tick = 0; tick < 180; ++tick) {
        HunterInput in{};
        if (!session.hunter().attacking) {
            in.attack_pressed = true;
        }
        session.step_tick(in);
        const DescentEnemy* cur = session.active_boss();
        if (cur != nullptr && cur->current_form == 2u) {
            transitioned = true;
            break;
        }
    }

    DESCENT_CHECK(transitioned);
    DESCENT_CHECK(!session.phase_cleared());
    const DescentEnemy* form2_boss = session.active_boss();
    DESCENT_CHECK(form2_boss != nullptr);
    if (form2_boss != nullptr) {
        DESCENT_CHECK(form2_boss->current_form == 2u);
        DESCENT_CHECK(form2_boss->boss_transformed);
        DESCENT_CHECK(form2_boss->alive);
        DESCENT_CHECK(form2_boss->hp > 0.0f);
    }

    // Deal lethal blow to Form 2 -> must clear the phase
    boss = find_boss_mut();
    DESCENT_CHECK(boss != nullptr);
    if (boss == nullptr) {
        return;
    }
    boss->hp = 1.0f;
    session.hunter_mut().pos.x = boss->pos.x - 1.2f;
    session.hunter_mut().pos.y = boss->pos.y;
    session.hunter_mut().facing = 1.0f;

    for (int tick = 0; tick < 180 && !session.phase_cleared(); ++tick) {
        HunterInput in{};
        if (!session.hunter().attacking) {
            in.attack_pressed = true;
        }
        session.step_tick(in);
    }

    DESCENT_CHECK(session.phase_cleared());
}

void test_boss_rush_progression() {
    using namespace umbra::descent;

    struct RushStop {
        std::uint32_t phase;
        BossId boss;
    };
    const std::array<RushStop, 16> route = {{
        {10u,  BossId::BriarStalker},
        {20u,  BossId::SwampHydra},
        {30u,  BossId::ForestLord},
        {40u,  BossId::MirageWraith},
        {50u,  BossId::SandColossus},
        {60u,  BossId::SandSultan},
        {70u,  BossId::AlphaGargoyle},
        {80u,  BossId::TorchExecutioner},
        {90u,  BossId::CastleLord},
        {100u, BossId::MagmaDemon},
        {110u, BossId::AshKnight},
        {120u, BossId::UnderworldLord},
        {130u, BossId::FallenAngel},
        {140u, BossId::PrimordialBeast},
        {150u, BossId::Dracula},
        {151u, BossId::Lucifer}
    }};

    DescentPhaseSession session;
    session.load_phase(10u, static_cast<std::uint32_t>(RelicBit::All), true);
    DESCENT_CHECK(session.boss_rush_mode());

    for (std::size_t i = 0u; i < route.size(); ++i) {
        if (i > 0u) {
            DESCENT_CHECK(session.advance_next_phase());
        }
        DESCENT_CHECK(session.phase().phase_number == route[i].phase);
        const DescentEnemy* boss = session.active_boss();
        DESCENT_CHECK(boss != nullptr);
        if (boss != nullptr) {
            DESCENT_CHECK(boss->boss_id == route[i].boss);
        }
    }

    DESCENT_CHECK(!session.advance_next_phase());
}

void test_nan_inf_sanitization() {
    using namespace umbra::descent;

    const float nan_f = std::numeric_limits<float>::quiet_NaN();
    const float inf_f = std::numeric_limits<float>::infinity();

    DescentPhaseSession session;
    session.load_phase(1u, static_cast<std::uint32_t>(RelicBit::All), false);

    HunterInput bad1{};
    bad1.move_x = inf_f;
    bad1.jump_pressed = true;
    bad1.attack_pressed = true;
    session.step_tick(bad1, nan_f);

    HunterInput bad2{};
    bad2.move_x = nan_f;
    bad2.dodge_pressed = true;
    session.step_tick(bad2, inf_f);

    HunterInput bad3{};
    bad3.move_x = -inf_f;
    bad3.flurry_special_pressed = true;
    session.step_tick(bad3, -inf_f);

    // Confirm recovery on subsequent valid ticks
    for (int t = 0; t < 5; ++t) {
        session.step_tick(HunterInput{});
    }

    const HunterState& h = session.hunter();
    DESCENT_CHECK(vec2_finite(h.pos));
    DESCENT_CHECK(vec2_finite(h.vel));
    DESCENT_CHECK(std::isfinite(h.hp));
    DESCENT_CHECK(std::isfinite(h.focus));
    DESCENT_CHECK(std::isfinite(h.world_time_scale) && h.world_time_scale > 0.0f);

    for (const DescentEnemy& e : session.enemies()) {
        DESCENT_CHECK(vec2_finite(e.pos));
        DESCENT_CHECK(vec2_finite(e.vel));
        DESCENT_CHECK(std::isfinite(e.hp));
    }
}

void test_dark_cartoon_renderer() {
    using namespace umbra::descent;

    DarkCartoonRenderer renderer;
    bool init_ok = renderer.initialize("vulkan");
    if (!init_ok) {
        init_ok = renderer.initialize("cpu");
    }
    DESCENT_CHECK(init_ok);
    DESCENT_CHECK(!renderer.active_backend_name().empty());
    if (!init_ok) {
        return;
    }

    constexpr std::uint32_t kWidth = 320u;
    constexpr std::uint32_t kHeight = 180u;
    constexpr std::size_t kExpectedBytes =
        static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kHeight) * 3u;

    auto render_phase = [&](std::uint32_t phase_num) -> std::vector<std::uint8_t> {
        DescentPhaseSession session;
        session.load_phase(phase_num, static_cast<std::uint32_t>(RelicBit::All), false);
        HunterInput atk{};
        atk.attack_pressed = true;
        session.step_tick(atk);
        for (int t = 0; t < 4; ++t) {
            session.step_tick(HunterInput{});
        }

        std::vector<std::uint8_t> rgb;
        renderer.render_session_to_rgb8(session, kWidth, kHeight, rgb);
        DESCENT_CHECK(rgb.size() == kExpectedBytes);

        std::uint64_t sum = 0u;
        std::size_t non_zero = 0u;
        std::uint8_t min_ch = 255u;
        std::uint8_t max_ch = 0u;
        for (std::uint8_t px : rgb) {
            sum += px;
            if (px != 0u) {
                ++non_zero;
            }
            min_ch = std::min(min_ch, px);
            max_ch = std::max(max_ch, px);
        }
        DESCENT_CHECK(sum > 0u);
        DESCENT_CHECK(non_zero > (kExpectedBytes / 10u));
        DESCENT_CHECK(max_ch > min_ch);
        return rgb;
    };

    const std::vector<std::uint8_t> frame_forest = render_phase(1u);
    const std::vector<std::uint8_t> frame_desert = render_phase(60u);
    const std::vector<std::uint8_t> frame_abyss = render_phase(151u);

    auto check_visibly_distinct = [](const std::vector<std::uint8_t>& a,
                                     const std::vector<std::uint8_t>& b) {
        DESCENT_CHECK(a.size() == b.size() && !a.empty());
        if (a.size() != b.size() || a.empty()) {
            return;
        }
        std::uint64_t abs_diff_sum = 0u;
        std::size_t diff_pixels = 0u;
        const std::size_t num_pixels = a.size() / 3u;
        for (std::size_t p = 0u; p < num_pixels; ++p) {
            const std::size_t idx = p * 3u;
            const int dr = std::abs(static_cast<int>(a[idx + 0u]) - static_cast<int>(b[idx + 0u]));
            const int dg = std::abs(static_cast<int>(a[idx + 1u]) - static_cast<int>(b[idx + 1u]));
            const int db = std::abs(static_cast<int>(a[idx + 2u]) - static_cast<int>(b[idx + 2u]));
            abs_diff_sum += static_cast<std::uint64_t>(dr + dg + db);
            if (dr + dg + db >= 12) {
                ++diff_pixels;
            }
        }
        const double mean_abs_diff =
            static_cast<double>(abs_diff_sum) / static_cast<double>(a.size());
        const double diff_ratio =
            static_cast<double>(diff_pixels) / static_cast<double>(num_pixels);
        DESCENT_CHECK(mean_abs_diff > 4.0);
        DESCENT_CHECK(diff_ratio > 0.15);
    };

    check_visibly_distinct(frame_forest, frame_desert);
    check_visibly_distinct(frame_desert, frame_abyss);
    check_visibly_distinct(frame_forest, frame_abyss);
}

} // namespace

int main() {
    test_campaign_data();
    test_ground_seven_hit_combo();
    test_double_jump_and_air_slash();
    test_combo_200_plus_hits_and_sss_rank();
    test_perfect_dodge_slow_motion();
    verify_two_form_boss(150u, umbra::descent::BossId::Dracula);
    verify_two_form_boss(151u, umbra::descent::BossId::Lucifer);
    test_boss_rush_progression();
    test_nan_inf_sanitization();
    test_dark_cartoon_renderer();

    if (g_failures == 0) {
        std::cout << "[PASS] Umbra: Descida ao Abismo test suite passed ("
                  << g_checks << " checks, 0 failures)\n";
        return 0;
    }

    std::cerr << "[FAIL] Umbra: Descida ao Abismo test suite failed ("
              << g_failures << " / " << g_checks << " checks)\n";
    return 1;
}
