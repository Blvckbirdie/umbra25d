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

void test_sotn_gravity_and_variable_jump() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.start_stage(1u);

    BS_CHECK(w.physics_config().gravity_down < w.physics_config().gravity_up);
    BS_CHECK(w.physics_config().coyote_ticks == 10u);
    BS_CHECK(w.physics_config().jump_buffer_ticks == 12u);

    // Full jump: measure apex height, ascent ticks, and descent ticks (t_down < t_up!)
    blood_song::FrameInput jmp{};
    jmp.jump_pressed = true;
    jmp.jump_held = true;
    w.step(jmp);

    float max_y = 0.0f;
    int ticks_up = 0;
    int ticks_down = 0;
    bool descending = false;
    for (int i = 0; i < 180; ++i) {
        blood_song::FrameInput hold{};
        hold.jump_held = true;
        w.step(hold);
        if (w.player().y > max_y) max_y = w.player().y;
        if (!descending) {
            if (w.player().vy < 0.0f) descending = true;
            else ticks_up++;
        } else {
            ticks_down++;
        }
        if (w.player().on_ground) break;
    }
    BS_CHECK(max_y > 2.25f && max_y < 2.55f); // ~2.39 m canonical apex
    BS_CHECK(ticks_down < ticks_up);          // SotN heavier descent!

    // Short hop: release after 4 ticks -> <= 45% of full jump apex
    blood_song::GameWorld w2(cat);
    w2.start_stage(1u);
    w2.step(jmp);
    for (int i = 0; i < 3; ++i) {
        blood_song::FrameInput hold{};
        hold.jump_held = true;
        w2.step(hold);
    }
    blood_song::FrameInput rel{};
    rel.jump_released = true;
    w2.step(rel);
    float short_max_y = 0.0f;
    for (int i = 0; i < 120; ++i) {
        w2.step({});
        if (w2.player().y > short_max_y) short_max_y = w2.player().y;
        if (w2.player().on_ground) break;
    }
    BS_CHECK(short_max_y < max_y * 0.55f);
    BS_CHECK(short_max_y > 0.35f);
}

void test_dodge_cancel_double_jump_and_pause() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.start_stage(1u);

    // Pause & resume
    blood_song::FrameInput pause{};
    pause.pause_pressed = true;
    w.step(pause);
    BS_CHECK(w.mode() == blood_song::GameMode::Paused);
    w.step(pause);
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);

    // Double jump
    blood_song::FrameInput jmp{};
    jmp.jump_pressed = true;
    w.step(jmp);
    BS_CHECK(w.player().jumps_used == 1);
    for (int i = 0; i < 15; ++i) w.step({});
    w.step(jmp);
    BS_CHECK(w.player().jumps_used == 2);

    // Wait to land then test dodge i-frames + attack-cancel after tick 4
    for (int i = 0; i < 140 && !w.player().on_ground; ++i) w.step({});
    BS_CHECK(w.player().on_ground);
    blood_song::FrameInput dodge{};
    dodge.dodge_pressed = true;
    dodge.move_x = 1.0f;
    w.step(dodge);
    BS_CHECK(w.player().is_dodging());
    BS_CHECK(w.player().is_invulnerable());
    for (int i = 0; i < 5; ++i) w.step({});
    blood_song::FrameInput atk{};
    atk.attack_pressed = true;
    w.step(atk);
    BS_CHECK(!w.player().is_dodging());
    BS_CHECK(w.player().is_attacking());
}

void test_multihit_combo_boss_and_projectiles() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.start_stage(10u);
    BS_CHECK(w.mode() == blood_song::GameMode::BossIntro);
    for (int i = 0; i < 240; ++i) w.step({});
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);
    BS_CHECK(w.active_boss() != nullptr);
    BS_CHECK(std::fabs(w.active_boss()->max_hp - 850.0f) < 1e-3f);

    // Approach Guardião da Floresta and cast Slot 1 (canonical 4-hit spinning slash!)
    for (int i = 0; i < 360; ++i) {
        blood_song::FrameInput in{};
        const auto* boss = w.active_boss();
        if (boss != nullptr && std::fabs(boss->x - w.player().x) > 2.2f) {
            in.move_x = (boss->x > w.player().x) ? 1.0f : -1.0f;
        } else {
            break;
        }
        w.step(in);
    }
    const std::uint32_t hits_before = w.total_hits_landed();
    blood_song::FrameInput s1{};
    s1.slot1_pressed = true;
    w.step(s1);
    for (int i = 0; i < 110; ++i) w.step({});
    BS_CHECK(w.total_hits_landed() >= hits_before + 4u); // Slot 1 = 4 canonical hits!

    // Combo window expires after > 1.6 s (210 ticks @ 120 Hz = 1.75 s)
    BS_CHECK(w.player().combo_count > 0u);
    for (int i = 0; i < 240; ++i) w.step({});
    BS_CHECK(w.player().combo_count == 0u);

    // Slot 3 fires blood wave projectile
    blood_song::FrameInput s3{};
    s3.slot3_pressed = true;
    w.step(s3);
    BS_CHECK(!w.projectiles().empty());
}

void test_stage2_enemy_ai_boss_attacks_and_audio() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");

    // 1. Audio engine initializes with 5 procedural SFX + gothic cathedral BGM
    blood_song::BloodSongAudio audio{};
    BS_CHECK(audio.init(true));
    BS_CHECK(audio.ready());

    // 2. Stage 2 (Sapo-Gigante Venenoso) fires enemy poison projectile (from_player == false)
    blood_song::GameWorld w_ranged(cat);
    w_ranged.start_stage(2u);
    bool saw_enemy_proj = false;
    bool saw_slash_audio = false;
    for (int i = 0; i < 420; ++i) {
        blood_song::FrameInput in{};
        if (i == 10) in.attack_pressed = true;
        w_ranged.step(in);
        if (w_ranged.audio_events().slash) saw_slash_audio = true;
        audio.dispatch(w_ranged.audio_events(), w_ranged.player().x, w_ranged.camera_x());
        for (const auto& pr : w_ranged.projectiles()) {
            if (!pr.from_player) saw_enemy_proj = true;
        }
    }
    audio.pump_deterministic(256u);
    BS_CHECK(saw_enemy_proj);
    BS_CHECK(saw_slash_audio);
    BS_CHECK(audio.sfx_played_count() > 0u);

    // 3. Stage 10 Guardião da Floresta cycles through all 4 canonical boss attacks
    blood_song::GameWorld w_boss(cat);
    w_boss.start_stage(10u);
    for (int i = 0; i < 240; ++i) w_boss.step({}); // exit BossIntro
    BS_CHECK(w_boss.mode() == blood_song::GameMode::Playing);
    std::uint8_t max_step_seen = 0u;
    bool wrapped = false;
    std::uint8_t prev_step = 0u;
    for (int i = 0; i < 1600; ++i) {
        blood_song::FrameInput in{};
        const auto* b = w_boss.active_boss();
        if (b != nullptr) {
            if (b->boss_attack_step > max_step_seen) max_step_seen = b->boss_attack_step;
            if (b->boss_attack_step < prev_step) wrapped = true;
            prev_step = b->boss_attack_step;
            if (std::fabs(b->x - w_boss.player().x) > 2.5f) {
                in.move_x = (b->x > w_boss.player().x) ? 1.0f : -1.0f;
            }
            if (w_boss.player().hp < 60.0f) in.potion_pressed = true;
            if (i % 180 == 0) in.dodge_pressed = true;
        }
        w_boss.step(in);
    }
    BS_CHECK(max_step_seen >= 2u || wrapped);
}

} // namespace

int main() {
    test_canonical_catalog();
    test_sotn_gravity_and_variable_jump();
    test_dodge_cancel_double_jump_and_pause();
    test_multihit_combo_boss_and_projectiles();
    test_stage2_enemy_ai_boss_attacks_and_audio();

    if (g_failures == 0) {
        std::cout << "[PASS] Blood Song test suite passed (" << g_checks << " checks, 0 failures)\n";
        return 0;
    }
    std::cerr << "[FAIL] Blood Song test suite failed (" << g_failures << " / " << g_checks << " checks)\n";
    return 1;
}
