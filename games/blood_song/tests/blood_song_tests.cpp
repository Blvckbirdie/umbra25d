#include "blood_song/CanonicalData.hpp"
#include "blood_song/GameWorld.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

int g_checks = 0;
int g_failures = 0;

#define BS_CHECK(expr)                                                   \
    do {                                                                 \
        ++g_checks;                                                      \
        if (!(expr)) {                                                   \
            ++g_failures;                                                \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__        \
                      << " -> " << #expr << "\n";                        \
        }                                                                \
    } while (0)

void test_canonical_catalog() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");

    BS_CHECK(cat.alaric.id == "alaric");
    BS_CHECK(std::fabs(cat.alaric.hp_max - 100.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.alaric.aura_max - 100.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.alaric.combo_window_s - 1.6f) < 1e-3f);
    BS_CHECK(std::fabs(cat.alaric.run_speed_ms - 5.2f) < 1e-3f);

    // 16 canonical bosses (never 8!)
    BS_CHECK(cat.all_bosses.size() == 16u);
    BS_CHECK(cat.boss_stage10().id == "guardiao_da_floresta");
    BS_CHECK(std::fabs(cat.boss_stage10().hp_max - 850.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.boss_stage10().phase_b_threshold - 0.65f) < 1e-3f);
    BS_CHECK(std::fabs(cat.boss_stage10().phase_c_threshold - 0.35f) < 1e-3f);
    BS_CHECK(cat.boss_stage10().summon_max_simultaneous == 2u);
    BS_CHECK(cat.boss_stage10().summon_max_total == 4u);

    // 7 Stage-1 enemies & 10 slice stages
    BS_CHECK(cat.stage1_enemies.size() == 7u);
    BS_CHECK(cat.slice_stages.size() == 10u);
    BS_CHECK(cat.find_enemy("galho_vivo") != nullptr);
    BS_CHECK(cat.find_enemy("cascudo_apodrecido") != nullptr);

    // Canonical slot cooldowns & aura costs
    BS_CHECK(std::fabs(cat.attack(blood_song::AttackKind::Slot1CorteGiratorio).cooldown_s - 6.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.attack(blood_song::AttackKind::Slot2InvestidaAprimorada).cooldown_s - 8.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.attack(blood_song::AttackKind::Slot3ProjetilVermelho).cooldown_s - 10.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.attack(blood_song::AttackKind::Slot3ProjetilVermelho).aura_cost - 15.0f) < 1e-3f);
    BS_CHECK(std::fabs(cat.attack(blood_song::AttackKind::Slot4Ultimate).aura_cost - 100.0f) < 1e-3f);
}

void test_movement_dodge_double_jump() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.start_stage(1u);

    const float x0 = w.player().x;
    blood_song::FrameInput run{};
    run.move_x = 1.0f;
    for (int i = 0; i < 60; ++i) w.step(run);
    BS_CHECK(w.player().x > x0 + 1.5f);

    // Double jump
    blood_song::FrameInput jmp{};
    jmp.jump_pressed = true;
    w.step(jmp);
    BS_CHECK(w.player().jumps_used == 1);
    for (int i = 0; i < 15; ++i) w.step({});
    w.step(jmp);
    BS_CHECK(w.player().jumps_used == 2);

    // Dodge i-frames
    blood_song::FrameInput dodge{};
    dodge.dodge_pressed = true;
    dodge.move_x = 1.0f;
    w.step(dodge);
    BS_CHECK(w.player().is_dodging());
    BS_CHECK(w.player().is_invulnerable());
}

void test_combat_combo_slots_and_boss() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.start_stage(1u);

    // Walk up to first Galho-Vivo and land hits
    for (int i = 0; i < 400; ++i) {
        blood_song::FrameInput in{};
        if (!w.enemies().empty()) {
            const float dx = w.enemies()[0].x - w.player().x;
            if (std::fabs(dx) > 1.7f) in.move_x = dx > 0.0f ? 1.0f : -1.0f;
            else if (i % 24 == 0) in.attack_pressed = true;
        }
        w.step(in);
    }
    BS_CHECK(w.total_hits_landed() > 0u);

    // Boss Stage 10 intro -> combat -> boss active with HP 850
    w.start_stage(10u);
    BS_CHECK(w.mode() == blood_song::GameMode::BossIntro);
    for (int i = 0; i < 240; ++i) w.step({});
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);
    BS_CHECK(w.active_boss() != nullptr);
    BS_CHECK(std::fabs(w.active_boss()->max_hp - 850.0f) < 1e-3f);
    BS_CHECK(w.active_boss()->boss_phase == 1u);

    // Slot 3 fires blood wave projectile
    blood_song::FrameInput s3{};
    s3.slot3_pressed = true;
    w.step(s3);
    BS_CHECK(!w.projectiles().empty());
}

} // namespace

int main() {
    test_canonical_catalog();
    test_movement_dodge_double_jump();
    test_combat_combo_slots_and_boss();

    if (g_failures == 0) {
        std::cout << "[PASS] Blood Song test suite passed (" << g_checks << " checks, 0 failures)\n";
        return 0;
    }
    std::cerr << "[FAIL] Blood Song test suite failed (" << g_failures << " / " << g_checks << " checks)\n";
    return 1;
}
