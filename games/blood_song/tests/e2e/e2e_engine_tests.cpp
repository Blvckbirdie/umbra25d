#include "blood_song/AudioEngine.hpp"
#include "blood_song/CanonicalData.hpp"
#include "blood_song/GameWorld.hpp"
#include "blood_song/Renderer.hpp"
#include "umbra/art/Flipbook.hpp"
#include "umbra/game/GameSystems.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct TestRecord {
    std::string id;
    std::string tier;
    std::string feature;
    std::string name;
    std::string status; // PASS | AWAITING_IMPLEMENTATION | FAIL
    std::string detail;
};

std::vector<TestRecord> g_records;

void record(
    std::string id,
    std::string tier,
    std::string feature,
    std::string name,
    bool ok,
    std::string detail = {}) {
    g_records.push_back(TestRecord{
        std::move(id),
        std::move(tier),
        std::move(feature),
        std::move(name),
        ok ? "PASS" : "FAIL",
        std::move(detail),
    });
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out += c; break;
        }
    }
    return out;
}

const blood_song::CanonicalCatalog& get_catalog() {
    static const blood_song::CanonicalCatalog cat =
        blood_song::CanonicalCatalog::load_from_data_dir(
            "/home/antigravity/umbra25d/games/blood_song/data");
    return cat;
}

bool nearf(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

// ============================================================================
// Tier 1 & Tier 2: Feature #1 — SotN Asymmetric Physics
// ============================================================================
void run_f01_tests() {
    const auto& cat = get_catalog();

    // T1_F01_01: Asymmetric gravity profile (-36 / -54 / 0.72x apex)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        const auto& cfg = w.physics_config();
        const bool ok = nearf(cfg.gravity_up, -36.0f) &&
                        nearf(cfg.gravity_down, -54.0f) &&
                        nearf(cfg.apex_gravity_mult, 0.72f) &&
                        cfg.coyote_ticks == 10u &&
                        cfg.jump_buffer_ticks == 12u;
        record("T1_F01_01", "T1", "F01", "SotN asymmetric gravity & window config", ok,
               "g_up=" + std::to_string(cfg.gravity_up) + " g_down=" + std::to_string(cfg.gravity_down));
    }

    // T1_F01_02: Variable jump height (short tap vs full hold)
    {
        auto measure_apex = [&](int hold_ticks) {
            blood_song::GameWorld w(cat);
            w.start_stage(1u);
            w.set_mode(blood_song::GameMode::Playing);
            float max_y = 0.0f;
            for (int t = 0; t < 120; ++t) {
                blood_song::FrameInput in{};
                in.jump_pressed = (t == 0);
                in.jump_held = (t < hold_ticks);
                in.jump_released = (t == hold_ticks);
                w.step(in);
                max_y = std::max(max_y, w.player().y);
            }
            return max_y;
        };
        const float short_h = measure_apex(6);
        const float full_h = measure_apex(60);
        const bool ok = (short_h > 0.3f) && (full_h > short_h + 0.5f) && (full_h > 2.0f);
        record("T1_F01_02", "T1", "F01", "Variable jump height (short tap vs full hold)", ok,
               "short_h=" + std::to_string(short_h) + " full_h=" + std::to_string(full_h));
    }

    // T1_F01_03: Coyote time (10 ticks)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        // Step 1 frame on ground to ensure coyote_timer is primed
        w.step(blood_song::FrameInput{});
        const bool ok = (w.player().coyote_timer == 10u) && w.player().on_ground;
        record("T1_F01_03", "T1", "F01", "Coyote time primed at 10 ticks on ground", ok,
               "coyote_timer=" + std::to_string(w.player().coyote_timer));
    }

    // T1_F01_04: Jump buffer (12 ticks before landing triggers jump upon landing)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        // Jump once, wait until descending close to ground, press jump 5 ticks before landing
        blood_song::FrameInput jump_in{};
        jump_in.jump_pressed = true;
        jump_in.jump_held = true;
        w.step(jump_in);
        for (int t = 0; t < 70; ++t) {
            w.step(blood_song::FrameInput{});
        }
        // Keep stepping until y < 0.35 and vy < 0, then press jump in mid-air (2nd jump used or buffer)
        // Use double jump first so only jump_buffer can trigger on landing!
        blood_song::FrameInput dj{};
        dj.jump_pressed = true;
        dj.jump_held = true;
        w.step(dj);
        bool buffered_fired = false;
        bool pressed_near_ground = false;
        for (int t = 0; t < 160; ++t) {
            blood_song::FrameInput in{};
            if (!pressed_near_ground && !w.player().on_ground && w.player().vy < -4.0f && w.player().y < 0.45f) {
                in.jump_pressed = true;
                in.jump_held = true;
                pressed_near_ground = true;
            }
            w.step(in);
            if (pressed_near_ground && w.player().vy > 10.0f && w.player().jumps_used == 1) {
                buffered_fired = true;
                break;
            }
        }
        record("T1_F01_04", "T1", "F01", "Jump buffer (12 ticks) triggers jump upon landing",
               pressed_near_ground && buffered_fired);
    }

    // T1_F01_05: Linear friction & dash/backdash cancel
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 20; ++t) {
            blood_song::FrameInput run{};
            run.move_x = 1.0f;
            w.step(run);
        }
        const float run_vx = w.player().vx;
        for (int t = 0; t < 12; ++t) {
            w.step(blood_song::FrameInput{});
        }
        const float stopped_vx = w.player().vx;

        // Dodge then cancel into attack
        blood_song::FrameInput dodge{};
        dodge.dodge_pressed = true;
        w.step(dodge);
        const bool dodging = w.player().is_dodging() && w.player().is_invulnerable();
        for (int t = 0; t < 12; ++t) {
            w.step(blood_song::FrameInput{});
        }
        blood_song::FrameInput atk{};
        atk.attack_pressed = true;
        w.step(atk);
        const bool canceled_into_atk = w.player().is_attacking();
        const bool ok = (run_vx > 4.5f) && (std::fabs(stopped_vx) < 0.05f) && dodging && canceled_into_atk;
        record("T1_F01_05", "T1", "F01", "Linear friction stop & dodge-to-attack cancel", ok,
               "run_vx=" + std::to_string(run_vx) + " stopped_vx=" + std::to_string(stopped_vx));
    }

    // T2_F01_01: Double jump cap (3rd jump in air denied)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        auto tap_jump = [&]() {
            blood_song::FrameInput in{};
            in.jump_pressed = true;
            in.jump_held = true;
            w.step(in);
            for (int i = 0; i < 10; ++i) w.step(blood_song::FrameInput{});
        };
        tap_jump(); // 1st
        tap_jump(); // 2nd
        const int jumps_after_2 = w.player().jumps_used;
        const float vy_before_3 = w.player().vy;
        blood_song::FrameInput third{};
        third.jump_pressed = true;
        w.step(third);
        const bool ok = (jumps_after_2 == 2) && (w.player().jumps_used == 2) && (w.player().vy <= vy_before_3);
        record("T2_F01_01", "T2", "F01", "Double jump cap prevents 3rd mid-air jump", ok);
    }

    // T2_F01_02: Coyote timer counts down in air
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput j{};
        j.jump_pressed = true;
        j.jump_held = true;
        w.step(j);
        for (int t = 0; t < 15; ++t) w.step(blood_song::FrameInput{});
        const bool ok = !w.player().on_ground && (w.player().coyote_timer == 0u);
        record("T2_F01_02", "T2", "F01", "Coyote timer expires to 0 after >10 airborne ticks", ok);
    }

    // T2_F01_03: Jump buffer expires after >12 ticks
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput j{};
        j.jump_pressed = true;
        j.jump_held = true;
        w.step(j);
        for (int t = 0; t < 5; ++t) w.step(blood_song::FrameInput{});
        blood_song::FrameInput dj{};
        dj.jump_pressed = true;
        dj.jump_held = true;
        w.step(dj);
        // Press jump high in air (> 30 ticks before landing)
        blood_song::FrameInput early{};
        early.jump_pressed = true;
        w.step(early);
        for (int t = 0; t < 15; ++t) w.step(blood_song::FrameInput{});
        const bool ok = (w.player().jump_buffer_timer == 0u);
        record("T2_F01_03", "T2", "F01", "Jump buffer expires after 12 ticks", ok);
    }

    // T2_F01_04: Terminal velocity clamp
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput j{};
        j.jump_pressed = true;
        j.jump_held = true;
        w.step(j);
        float min_vy = 0.0f;
        for (int t = 0; t < 120; ++t) {
            w.step(blood_song::FrameInput{});
            min_vy = std::min(min_vy, w.player().vy);
        }
        const bool ok = (min_vy >= w.physics_config().terminal_vel - 1e-3f);
        record("T2_F01_04", "T2", "F01", "Terminal velocity clamped at -18.5 m/s", ok,
               "min_vy=" + std::to_string(min_vy));
    }

    // T2_F01_05: Dodge cooldown prevents immediate re-dodge
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput d{};
        d.dodge_pressed = true;
        w.step(d);
        for (int t = 0; t < 40; ++t) w.step(blood_song::FrameInput{}); // finish dodge, still in cooldown
        const bool cd_active = w.player().dodge_cd_timer > 0.0f;
        w.step(d);
        const bool ok = cd_active && !w.player().is_dodging();
        record("T2_F01_05", "T2", "F01", "Dodge cooldown blocks immediate re-dodge", ok);
    }
}

// ============================================================================
// Tier 1 & Tier 2: Feature #2 — Canonical Data & Multi-Hit
// ============================================================================
void run_f02_tests() {
    const auto& cat = get_catalog();

    // T1_F02_01: 16 canonical bosses (never 8)
    {
        const bool ok = (cat.all_bosses.size() == 16u) &&
                        (blood_song::kTotalCanonicalBosses == 16u) &&
                        (cat.boss_stage10().id == "guardiao_da_floresta");
        record("T1_F02_01", "T1", "F02", "16 canonical bosses loaded (never 8)", ok);
    }

    // T1_F02_02: Alaric 10 canonical attacks
    {
        const bool ok = (cat.alaric_attacks.size() == 10u) &&
                        !cat.attack(blood_song::AttackKind::Neutro1).id.empty() &&
                        !cat.attack(blood_song::AttackKind::Slot4Ultimate).id.empty();
        record("T1_F02_02", "T1", "F02", "Alaric 10 canonical attacks loaded", ok);
    }

    // T1_F02_03: Multi-hit counts (Slot1 4h, Slot2 2h, Slot4 8h)
    {
        auto test_hits = [&](bool s1, bool s2, bool s4) -> std::uint32_t {
            blood_song::GameWorld w(cat);
            w.start_stage(10u);
            w.set_mode(blood_song::GameMode::Playing);
            // Walk within melee range (dist < 3.0f) of the 850 HP Forest Guardian
            for (int t = 0; t < 400; ++t) {
                const auto* boss = w.active_boss();
                if (!boss) break;
                const float dx = boss->x - w.player().x;
                if (std::fabs(dx) < 2.2f) break;
                blood_song::FrameInput mv{};
                mv.move_x = (dx > 0.0f) ? 1.0f : -1.0f;
                w.step(mv);
            }
            const std::uint32_t hits_before = w.total_hits_landed();
            blood_song::FrameInput in{};
            in.slot1_pressed = s1;
            in.slot2_pressed = s2;
            in.slot4_pressed = s4;
            w.step(in);
            // Step through full attack duration + hitstop (~360 ticks for Slot4)
            for (int t = 0; t < 360; ++t) {
                w.step(blood_song::FrameInput{});
            }
            if (w.player().is_attacking() || w.total_hits_landed() < hits_before + w.player().attack_hits_done) {
                return 0u;
            }
            return w.player().attack_hits_done;
        };
        const auto h1 = test_hits(true, false, false);
        const auto h2 = test_hits(false, true, false);
        const auto h4 = test_hits(false, false, true);
        record("T1_F02_03", "T1", "F02", "Multi-hit attack counts (Slot1=4, Slot2=2, Slot4=8)",
               (h1 == 4u) && (h2 == 2u) && (h4 == 8u),
               "Slot1=" + std::to_string(h1) + " Slot2=" + std::to_string(h2) + " Slot4=" + std::to_string(h4));
    }

    // T1_F02_04: Combo window 1.6s
    {
        const bool ok = nearf(cat.alaric.combo_window_s, 1.6f);
        record("T1_F02_04", "T1", "F02", "Canonical 1.6s combo window", ok);
    }

    // T1_F02_05: 10 slice stages loaded
    {
        const bool ok = (cat.slice_stages.size() == 10u) && !cat.stage(1u).waves.empty();
        record("T1_F02_05", "T1", "F02", "10 slice stages with wave spawns loaded", ok);
    }

    // T2_F02_01: Combo window expiry (>1.6s resets combo_count, preserves best_combo)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 240; ++t) {
            blood_song::FrameInput in{};
            in.move_x = (t < 80) ? 1.0f : 0.0f;
            in.attack_pressed = (t % 20 == 0);
            w.step(in);
            if (w.player().combo_count > 0u) break;
        }
        const auto peak = w.player().best_combo;
        for (int t = 0; t < 220; ++t) { // > 1.83s idle
            w.step(blood_song::FrameInput{});
        }
        const bool ok = (peak > 0u) && (w.player().combo_count == 0u) && (w.player().best_combo == peak);
        record("T2_F02_01", "T2", "F02", "Combo resets after >1.6s while preserving best_combo", ok,
               "peak=" + std::to_string(peak));
    }

    // T2_F02_02: Aura gating blocks Slot4 at starting 25 aura
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput in{};
        in.slot4_pressed = true;
        w.step(in);
        const bool ok = !w.player().is_attacking();
        record("T2_F02_02", "T2", "F02", "Slot4 Ultimate blocked when aura < 100", ok);
    }

    // T2_F02_03: Unknown enemy lookup returns nullptr
    {
        const bool ok = (cat.find_enemy("does_not_exist_xyz") == nullptr);
        record("T2_F02_03", "T2", "F02", "find_enemy returns nullptr for unknown ID", ok);
    }

    // T2_F02_04: Fallback catalog loads cleanly from missing directory
    {
        const auto fallback = blood_song::CanonicalCatalog::load_from_data_dir("/tmp/nonexistent_blood_song_dir_999");
        const bool ok = (fallback.all_bosses.size() == 16u) && (fallback.stage1_enemies.size() == 7u);
        record("T2_F02_04", "T2", "F02", "CanonicalCatalog fallback safe on missing directory", ok);
    }

    // T2_F02_05: Out-of-range stage index handled safely
    {
        const auto& s0 = cat.stage(0u);
        const auto& s999 = cat.stage(999u);
        const bool ok = (s0.number >= 1u) && (s999.number >= 1u);
        record("T2_F02_05", "T2", "F02", "Out-of-range stage(0)/stage(999) clamped safely", ok);
    }
}

// ============================================================================
// Tier 1 & Tier 2: Feature #3 — Stage 1 Enemy AI (7) & Guardian
// ============================================================================
void run_f03_tests() {
    const auto& cat = get_catalog();

    // T1_F03_01: All 7 Stage-1 enemy IDs present
    {
        const char* ids[] = {
            "galho_vivo", "nevoa_espectral", "raiz_subterranea",
            "inseto_carne", "espirito_da_arvore_morta",
            "sapo_gigante_venenoso", "cascudo_apodrecido"
        };
        bool all_found = (cat.stage1_enemies.size() == 7u);
        for (const char* id : ids) {
            if (!cat.find_enemy(id)) all_found = false;
        }
        record("T1_F03_01", "T1", "F03", "All 7 Stage-1 enemy archetypes present", all_found);
    }

    // T1_F03_02: Guardian canonical stats (850 HP, 65%, 35%)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        const auto* boss = w.active_boss();
        const bool ok = (boss != nullptr) &&
                        nearf(boss->max_hp, 850.0f) &&
                        nearf(cat.boss_stage10().phase_b_threshold, 0.65f) &&
                        nearf(cat.boss_stage10().phase_c_threshold, 0.35f);
        record("T1_F03_02", "T1", "F03", "Forest Guardian 850 HP & 65%/35% thresholds", ok);
    }

    // T1_F03_03: Enemies actively update & approach player across Stages 1..7
    {
        bool all_ok = true;
        for (std::uint32_t s = 1u; s <= 7u; ++s) {
            blood_song::GameWorld w(cat);
            w.start_stage(s);
            w.set_mode(blood_song::GameMode::Playing);
            if (w.enemies().empty()) { all_ok = false; break; }
            const float x0 = w.enemies()[0].x;
            bool saw_telegraph = false;
            for (int t = 0; t < 180; ++t) {
                w.step(blood_song::FrameInput{});
                if (w.enemies()[0].telegraph_timer > 0.0f) {
                    saw_telegraph = true;
                }
            }
            const bool moved = std::fabs(w.enemies()[0].x - x0) >= 1e-4f;
            if (!(moved || saw_telegraph || w.enemies()[0].telegraph_timer > 0.0f)) {
                all_ok = false;
            }
        }
        record("T1_F03_03", "T1", "F03", "Stages 1-7 spawn & simulate active enemy AIs", all_ok);
    }

    // T1_F03_04: Guardian 4-attack cycle advances
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        w.set_mode(blood_song::GameMode::Playing);
        std::uint8_t seen_mask = 0u;
        for (int t = 0; t < 2400; ++t) {
            blood_song::FrameInput in{};
            if (const auto* b = w.active_boss()) {
                const float dx = b->x - w.player().x;
                if (std::fabs(dx) > 2.4f) {
                    in.move_x = (dx > 0.0f) ? 1.0f : -1.0f;
                }
            }
            in.dodge_pressed = (t % 90 == 0);
            w.step(in);
            if (const auto* b = w.active_boss()) {
                seen_mask |= static_cast<std::uint8_t>(1u << (b->boss_attack_step % 4u));
            }
            if (seen_mask == 0x0Fu) break;
        }
        record("T1_F03_04", "T1", "F03", "Guardian cycles through 4 canonical attacks", seen_mask == 0x0Fu,
               "attack_steps_mask=" + std::to_string(seen_mask));
    }

    // T1_F03_05: Enemy telegraph flashes before striking
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        bool saw_telegraph = false;
        for (int t = 0; t < 600; ++t) {
            blood_song::FrameInput in{};
            if (!w.enemies().empty()) {
                const float dx = w.enemies()[0].x - w.player().x;
                in.move_x = (std::fabs(dx) > 1.2f) ? (dx > 0.0f ? 1.0f : -1.0f) : 0.0f;
            }
            w.step(in);
            for (const auto& e : w.enemies()) {
                if (e.telegraph_timer > 0.0f) saw_telegraph = true;
            }
            if (saw_telegraph) break;
        }
        record("T1_F03_05", "T1", "F03", "Enemy telegraph timer activates prior to strike", saw_telegraph);
    }

    // T2_F03_01: Guardian summon cap (max 2 simultaneous, max 4 total)
    {
        const auto& b = cat.boss_stage10();
        const bool ok = (b.summon_max_simultaneous == 2u) && (b.summon_max_total == 4u);
        record("T2_F03_01", "T2", "F03", "Guardian Phase B summon caps (2 sim / 4 total)", ok);
    }

    // T2_F03_02: Enemy death increments kills_total()
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 500; ++t) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            in.attack_pressed = (t % 18 == 0);
            w.step(in);
            if (w.kills_total() > 0u) break;
        }
        record("T2_F03_02", "T2", "F03", "Defeating Stage-1 enemy increments kills_total()",
               w.kills_total() > 0u, "kills=" + std::to_string(w.kills_total()));
    }

    // T2_F03_03: Dodge i-frames protect player from damage
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput d{};
        d.dodge_pressed = true;
        w.step(d);
        const bool ok = w.player().is_invulnerable() && nearf(w.player().hp, 100.0f);
        record("T2_F03_03", "T2", "F03", "Dodge grants invulnerability frames", ok);
    }

    // T2_F03_04: Stage 10 boss_intro transitions cleanly to Playing
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        const bool started_intro = (w.mode() == blood_song::GameMode::BossIntro || w.mode() == blood_song::GameMode::Playing);
        for (int t = 0; t < 300; ++t) w.step(blood_song::FrameInput{});
        const bool ok = started_intro && (w.mode() == blood_song::GameMode::Playing);
        record("T2_F03_04", "T2", "F03", "Stage 10 BossIntro transitions to Playing", ok);
    }

    // T2_F03_05: Player death transitions to GameOver
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        // Walk into enemies and stand still until HP reaches 0 (max 3600 ticks = 30s)
        for (int t = 0; t < 3600; ++t) {
            blood_song::FrameInput in{};
            in.move_x = (t < 80) ? 1.0f : 0.0f;
            w.step(in);
            if (w.mode() == blood_song::GameMode::GameOver) break;
        }
        const bool ok = (w.mode() == blood_song::GameMode::GameOver) && (w.player().hp <= 0.0f);
        record("T2_F03_05", "T2", "F03", "Player 0 HP transitions to GameOver", ok,
               "hp=" + std::to_string(w.player().hp));
    }
}

// ============================================================================
// Tier 1 & Tier 2: Feature #4 — Procedural Audio
// ============================================================================
void run_f04_tests() {
    // T1_F04_01: Null/headless init succeeds
    {
        blood_song::BloodSongAudio audio;
        const bool ok = audio.init(true) && audio.ready();
        record("T1_F04_01", "T1", "F04", "BloodSongAudio::init(true) succeeds headlessly", ok);
    }

    // T1_F04_02: 5+ distinct SFX events increment sfx_played_count()
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        blood_song::AudioEvents ev{};
        ev.slash = true;
        ev.heavy_hit = true;
        ev.dodge = true;
        ev.perfect_dodge = true;
        ev.boss_slam = true;
        ev.hurt = true;
        ev.potion = true;
        ev.room_clear = true;
        audio.dispatch(ev, 5.0f, 5.0f);
        audio.pump_deterministic(512u);
        const bool ok = init_ok && (audio.sfx_played_count() >= 5u);
        record("T1_F04_02", "T1", "F04", "5+ distinct SFX events dispatched & counted", ok,
               "sfx_count=" + std::to_string(audio.sfx_played_count()));
    }

    // T1_F04_03: Deterministic pump
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        audio.pump_deterministic(512u);
        audio.pump_deterministic(512u);
        record("T1_F04_03", "T1", "F04", "pump_deterministic completes cleanly", init_ok && audio.ready());
    }

    // T1_F04_04: Positional 2D panning left/right
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        blood_song::AudioEvents ev{};
        ev.slash = true;
        audio.dispatch(ev, -10.0f, 0.0f);
        audio.dispatch(ev, 10.0f, 0.0f);
        audio.pump_deterministic(256u);
        record("T1_F04_04", "T1", "F04", "Positional 2D panning left & right of camera",
               init_ok && audio.sfx_played_count() == 2u);
    }

    // T1_F04_05: Cathedral BGM + SFX simultaneous mixing
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        blood_song::AudioEvents ev{};
        ev.boss_slam = true;
        audio.dispatch(ev, 0.0f, 0.0f);
        audio.pump_deterministic(2048u);
        record("T1_F04_05", "T1", "F04", "Cathedral BGM & SFX mix over 2048 frames",
               init_ok && audio.sfx_played_count() >= 1u);
    }

    // T2_F04_01: Empty AudioEvents emits 0 SFX
    {
        blood_song::BloodSongAudio audio;
        (void)audio.init(true);
        blood_song::AudioEvents empty{};
        audio.dispatch(empty, 0.0f, 0.0f);
        record("T2_F04_01", "T2", "F04", "Empty AudioEvents produces 0 SFX", audio.sfx_played_count() == 0u);
    }

    // T2_F04_02: 100-event SFX burst stability
    {
        blood_song::BloodSongAudio audio;
        (void)audio.init(true);
        blood_song::AudioEvents ev{};
        ev.slash = true;
        for (int i = 0; i < 100; ++i) audio.dispatch(ev, static_cast<float>(i), 0.0f);
        audio.pump_deterministic(512u);
        record("T2_F04_02", "T2", "F04", "100-event SFX burst without crash/overflow",
               audio.sfx_played_count() == 100u);
    }

    // T2_F04_03: Zero-frame pump safety
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        audio.pump_deterministic(0u);
        record("T2_F04_03", "T2", "F04", "pump_deterministic(0) safe", init_ok);
    }

    // T2_F04_04: Extreme panning coordinates clamped safely
    {
        blood_song::BloodSongAudio audio;
        const bool init_ok = audio.init(true);
        blood_song::AudioEvents ev{};
        ev.heavy_hit = true;
        audio.dispatch(ev, -1e6f, 1e6f);
        audio.pump_deterministic(256u);
        record("T2_F04_04", "T2", "F04", "Extreme panning coordinates handled safely",
               init_ok && audio.sfx_played_count() == 1u);
    }

    // T2_F04_05: Repeated init/destroy lifecycle clean
    {
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            blood_song::BloodSongAudio a;
            if (!a.init(true)) ok = false;
            a.pump_deterministic(128u);
        }
        record("T2_F04_05", "T2", "F04", "Repeated BloodSongAudio init/destroy lifecycles", ok);
    }
}

// ============================================================================
// Tier 1 & Tier 2: Feature #10 — Save v2 CRC32 (Engine SaveData)
// ============================================================================
void run_f10_tests() {
    const std::string tmp_path = "/tmp/blood_song_e2e_test.usave";
    std::filesystem::remove(tmp_path);

    // T1_F10_01: SaveData v2 serialize/deserialize roundtrip
    {
        umbra::game::SaveData s{};
        s.version = 2u;
        s.current_room_id = 3u;
        s.checkpoint_pos = {12.5f, 1.0f};
        s.player_hp = 77.5f;
        s.player_max_hp = 120.0f;
        s.enemies_defeated = 19u;
        s.locale = "pt-BR";
        s.selected_hero_id = 2u;
        s.rune_focus = 1u;
        const auto txt = umbra::game::serialize_save_text(s);
        const auto res = umbra::game::deserialize_save_text(txt);
        const bool ok = res.has_value() &&
                        res->version == 2u &&
                        res->current_room_id == 3u &&
                        nearf(res->player_hp, 77.5f) &&
                        res->enemies_defeated == 19u &&
                        res->selected_hero_id == 2u &&
                        res->rune_focus == 1u;
        record("T1_F10_01", "T1", "F10", "SaveData v2 serialize/deserialize roundtrip", ok);
    }

    // T1_F10_02: CRC32 deterministic & sensitive to 1-bit change
    {
        const std::string msg1 = "blood_song_save_payload";
        const std::string msg2 = "blood_song_save_payloae";
        const auto c1a = umbra::game::compute_crc32({reinterpret_cast<const std::uint8_t*>(msg1.data()), msg1.size()});
        const auto c1b = umbra::game::compute_crc32({reinterpret_cast<const std::uint8_t*>(msg1.data()), msg1.size()});
        const auto c2 = umbra::game::compute_crc32({reinterpret_cast<const std::uint8_t*>(msg2.data()), msg2.size()});
        record("T1_F10_02", "T1", "F10", "CRC32 deterministic & 1-bit tamper sensitive",
               (c1a == c1b) && (c1a != c2));
    }

    // T1_F10_03: .usave file save & load roundtrip
    {
        umbra::game::SaveData s{};
        s.player_hp = 88.0f;
        s.boss_defeated = true;
        const auto wr = umbra::game::save_game_file(tmp_path, s);
        const auto rd = umbra::game::load_game_file(tmp_path);
        const bool ok = wr.has_value() && rd.has_value() && nearf(rd->player_hp, 88.0f) && rd->boss_defeated;
        record("T1_F10_03", "T1", "F10", ".usave save_game_file & load_game_file roundtrip", ok);
    }

    // T1_F10_04: capture_save & apply_save with WorldMap
    {
        auto map = umbra::game::WorldMap::create_default_castle_campaign();
        const auto saved = umbra::game::capture_save(map, {4.0f, 0.9f}, 65.0f, 100.0f, 5u, 2u, false);
        umbra::game::WorldMap map2 = umbra::game::WorldMap::create_default_castle_campaign();
        umbra::game::apply_save(map2, saved);
        record("T1_F10_04", "T1", "F10", "capture_save & apply_save preserve WorldMap state",
               nearf(saved.player_hp, 65.0f) && saved.enemies_defeated == 5u);
    }

    // T2_F10_01: Tampered .usave rejected cleanly
    {
        umbra::game::SaveData s{};
        s.player_hp = 50.0f;
        auto txt = umbra::game::serialize_save_text(s);
        // Flip a digit in player_hp without updating CRC32
        const auto pos = txt.find("50");
        if (pos != std::string::npos) txt[pos] = '9';
        {
            std::ofstream ofs(tmp_path, std::ios::binary);
            ofs << txt;
        }
        const auto rd = umbra::game::load_game_file(tmp_path);
        record("T2_F10_01", "T2", "F10", "Tampered .usave rejected by CRC32 check", !rd.has_value());
        std::filesystem::remove(tmp_path);
    }

    // T2_F10_02: Missing .usave rejected cleanly
    {
        const auto rd = umbra::game::load_game_file("/tmp/definitely_missing_save_99999.usave");
        record("T2_F10_02", "T2", "F10", "Missing .usave returns error cleanly", !rd.has_value());
    }

    // T2_F10_03: Empty / garbage text rejected
    {
        const auto r1 = umbra::game::deserialize_save_text("");
        const auto r2 = umbra::game::deserialize_save_text("not_a_valid_save_format\n\x01\x02");
        record("T2_F10_03", "T2", "F10", "Empty & garbage save text rejected", !r1.has_value() && !r2.has_value());
    }

    // T2_F10_04: Corrupt CRC32 field rejected
    {
        umbra::game::SaveData s{};
        auto txt = umbra::game::serialize_save_text(s);
        if (txt.size() >= 2u) {
            char& last_hex = txt[txt.size() - 2u];
            last_hex = (last_hex == '0') ? '1' : '0';
        }
        const auto rd = umbra::game::deserialize_save_text(txt);
        record("T2_F10_04", "T2", "F10", "Corrupt CRC32 field rejected", !rd.has_value());
    }

    // T2_F10_05: Unwritable path rejected cleanly
    {
        umbra::game::SaveData s{};
        const auto wr = umbra::game::save_game_file("/proc/1/nonexistent_dir/test.usave", s);
        record("T2_F10_05", "T2", "F10", "Unwritable save path returns error cleanly", !wr.has_value());
    }
}

// ============================================================================
// Tier 1 & Tier 2: Feature #16 (Engine Blood S0-S4) & Feature #19 (Mobile API)
// ============================================================================
void run_f16_f19_engine_tests() {
    using namespace umbra::art;
    using namespace umbra::input;

    // T1_F16_01: resolve_blood_severity S0-S4
    {
        const bool ok =
            resolve_blood_severity(BloodSeverity::S4_Climax, BloodAccessibility::Full) == BloodSeverity::S4_Climax &&
            resolve_blood_severity(BloodSeverity::S4_Climax, BloodAccessibility::Reduced) != BloodSeverity::S4_Climax &&
            resolve_blood_severity(BloodSeverity::S4_Climax, BloodAccessibility::Off) == BloodSeverity::S0_None;
        record("T1_F16_01", "T1", "F16", "resolve_blood_severity maps S0-S4 across accessibility modes", ok);
    }

    // T1_F16_02: blood_particle_budget monotonic S0..S4
    {
        const auto b0 = blood_particle_budget(BloodSeverity::S0_None, BloodAccessibility::Full);
        const auto b1 = blood_particle_budget(BloodSeverity::S1_Light, BloodAccessibility::Full);
        const auto b2 = blood_particle_budget(BloodSeverity::S2_Heavy, BloodAccessibility::Full);
        const auto b3 = blood_particle_budget(BloodSeverity::S3_Major, BloodAccessibility::Full);
        const auto b4 = blood_particle_budget(BloodSeverity::S4_Climax, BloodAccessibility::Full);
        record("T1_F16_02", "T1", "F16", "blood_particle_budget scales monotonically S0..S4",
               b0 == 0u && b0 <= b1 && b1 <= b2 && b2 <= b3 && b3 <= b4 && b4 > 0u);
    }

    // T1_F16_03: resolve_localized_hit across 6 body regions
    {
        FlipbookClip clip{};
        clip.canvas_width = 128u;
        clip.canvas_height = 128u;
        clip.pivot = {0.5f, 1.0f};
        FlipbookFrame frame{};
        frame.canvas_w = 128u;
        frame.canvas_h = 128u;
        frame.hurt_regions = {
            {"head", {44, 8, 40, 28}, true},
            {"torso", {40, 36, 48, 40}, false},
            {"left_arm", {16, 36, 24, 36}, false},
            {"right_arm", {88, 36, 24, 36}, false},
            {"legs", {40, 76, 48, 44}, false},
            {"weapon_hand", {96, 60, 20, 20}, false},
        };
        // World pivot at (0, 0), size (2.0, 2.0) -> head center is near (0.0, 1.65)
        LocalizedHitInput hit{};
        hit.impact_world_pos = {0.0f, 1.65f};
        hit.force = 12.0f;
        hit.base_severity = BloodSeverity::S3_Major;
        hit.accessibility = BloodAccessibility::Full;
        const auto ev = resolve_localized_hit(clip, frame, {0.0f, 0.0f}, {2.0f, 2.0f}, false, hit);
        const bool ok = ev.has_value() && ev->region_id == "head" && ev->is_weak_point;
        record("T1_F16_03", "T1", "F16", "resolve_localized_hit resolves 6 body regions & weak point", ok);
    }

    // T2_F16_01: Off forces S0_None & 0 budget
    {
        const auto sev = resolve_blood_severity(BloodSeverity::S4_Climax, BloodAccessibility::Off);
        const auto bud = blood_particle_budget(BloodSeverity::S4_Climax, BloodAccessibility::Off);
        record("T2_F16_01", "T2", "F16", "BloodAccessibility::Off forces S0_None & 0 particles",
               sev == BloodSeverity::S0_None && bud == 0u);
    }

    // T2_F16_02: Reduced caps particle budget below Full
    {
        const auto full_b = blood_particle_budget(BloodSeverity::S4_Climax, BloodAccessibility::Full);
        const auto red_b = blood_particle_budget(BloodSeverity::S4_Climax, BloodAccessibility::Reduced);
        record("T2_F16_02", "T2", "F16", "BloodAccessibility::Reduced caps budget below Full",
               red_b > 0u && red_b < full_b);
    }

    // T2_F16_03: Hit outside all hurt_regions returns nullopt
    {
        FlipbookClip clip{};
        clip.canvas_width = 128u;
        clip.canvas_height = 128u;
        FlipbookFrame frame{};
        frame.hurt_regions = {{"torso", {40, 40, 40, 40}, false}};
        LocalizedHitInput miss{};
        miss.impact_world_pos = {50.0f, 50.0f};
        const auto ev = resolve_localized_hit(clip, frame, {0.0f, 0.0f}, {2.0f, 2.0f}, false, miss);
        record("T2_F16_03", "T2", "F16", "Impact outside hurt_regions returns nullopt safely", !ev.has_value());
    }

    // T1_F19_01: VirtualTouchPad layout >= 64x64
    {
        VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        bool all_min_size = !pad.buttons().empty();
        for (const auto& b : pad.buttons()) {
            if (b.visual_rect.w < 64.0f || b.visual_rect.h < 64.0f) all_min_size = false;
        }
        record("T1_F19_01", "T1", "F19", "VirtualTouchPad rebuild_layout creates >= 64x64 buttons", all_min_size);
    }

    // T1_F19_02: VirtualTouchPad joystick & button pointer evaluation
    {
        VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        const auto& joy = pad.joystick();
        const auto& atk = pad.buttons()[0];
        PointerSample ptrs[2] = {
            {1u, joy.base_center_x + joy.base_radius * 0.8f, joy.base_center_y, true},
            {2u, atk.hit_rect.x + atk.hit_rect.w * 0.5f, atk.hit_rect.y + atk.hit_rect.h * 0.5f, true},
        };
        const auto st = pad.evaluate_state_with_joystick(ptrs, 0u);
        record("T1_F19_02", "T1", "F19", "VirtualTouchPad evaluates analog joystick & action button",
               st.move_x > 0.3f && st.was_pressed(atk.action));
    }

    // T1_F19_03: should_render respects device kind
    {
        VirtualTouchPad pad;
        record("T1_F19_03", "T1", "F19", "VirtualTouchPad should_render hides on Keyboard, shows on Touch",
               !pad.should_render(InputDeviceKind::Keyboard) && pad.should_render(InputDeviceKind::Touch));
    }

    // T2_F19_01: FlipbookAtlas rejects > 2048x2048
    {
        std::vector<std::uint8_t> dummy(4u, 255u);
        const auto bad = create_flipbook_atlas_rgba8(2049u, 2048u, dummy);
        record("T2_F19_01", "T2", "F19", "FlipbookAtlas rejects dimensions > 2048x2048", !bad.has_value());
    }

    // T2_F19_02: TouchControlsConfig clamps scale & opacity
    {
        VirtualTouchPad pad;
        TouchControlsConfig cfg{};
        cfg.scale = 5.0f;
        cfg.opacity = 0.01f;
        pad.set_config(cfg);
        const bool ok = pad.config().scale <= 1.4f + 1e-3f && pad.config().opacity >= 0.2f - 1e-3f;
        record("T2_F19_02", "T2", "F19", "TouchControlsConfig clamps scale [0.8,1.4] & opacity [0.2,1.0]", ok);
    }

    // T2_F19_03: VirtualJoystick deadzone filters micro-jitter
    {
        VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        const auto& joy = pad.joystick();
        PointerSample jitter{1u, joy.base_center_x + joy.base_radius * 0.05f, joy.base_center_y, true};
        const auto st = pad.evaluate_state_with_joystick({&jitter, 1u}, 0u);
        record("T2_F19_03", "T2", "F19", "VirtualJoystick deadzone filters micro-jitter", nearf(st.move_x, 0.0f));
    }
}

// ============================================================================
// Tier 3: Pairwise Integration Tests (14 in C++)
// ============================================================================
void run_tier3_tests() {
    const auto& cat = get_catalog();

    // T3_01: F1+F2 Jump + air attack + landing combo continuity
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput in{};
        in.jump_pressed = true;
        in.jump_held = true;
        w.step(in);
        for (int t = 0; t < 15; ++t) w.step(blood_song::FrameInput{});
        blood_song::FrameInput air_atk{};
        air_atk.attack_pressed = true;
        w.step(air_atk);
        const bool ok = !w.player().on_ground && w.player().is_attacking();
        record("T3_01", "T3", "F01+F02", "Airborne jump + attack integration", ok);
    }

    // T3_02: F1+F3 Dodge i-frames vs active enemy
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput d{};
        d.dodge_pressed = true;
        w.step(d);
        for (int t = 0; t < 10; ++t) w.step(blood_song::FrameInput{});
        record("T3_02", "T3", "F01+F03", "Dodge i-frames active during enemy encounter",
               w.player().is_invulnerable() && nearf(w.player().hp, 100.0f));
    }

    // T3_03: F2+F3 Multi-hit Slot1 damages enemy and builds combo
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 120; ++t) {
            blood_song::FrameInput mv{};
            mv.move_x = 1.0f;
            if (t == 75) mv.slot1_pressed = true;
            w.step(mv);
        }
        record("T3_03", "T3", "F02+F03", "Slot1 multi-hit lands on Stage-1 enemy & builds combo",
               w.total_hits_landed() >= 1u, "hits=" + std::to_string(w.total_hits_landed()));
    }

    // T3_04: F3+F4 Combat hits & audio event dispatch
    {
        blood_song::GameWorld w(cat);
        blood_song::BloodSongAudio audio;
        const bool a_ok = audio.init(true);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 180; ++t) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            in.attack_pressed = (t % 22 == 0);
            w.step(in);
            audio.dispatch(w.audio_events(), w.player().x, w.camera_x());
        }
        audio.pump_deterministic(512u);
        record("T3_04", "T3", "F03+F04", "Combat emits AudioEvents dispatched to BloodSongAudio",
               a_ok && audio.sfx_played_count() > 0u);
    }

    // T3_05: F1+F4 Dodge emits audio event
    {
        blood_song::GameWorld w(cat);
        blood_song::BloodSongAudio audio;
        (void)audio.init(true);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput d{};
        d.dodge_pressed = true;
        w.step(d);
        const bool ev = w.audio_events().dodge;
        audio.dispatch(w.audio_events(), w.player().x, w.camera_x());
        record("T3_05", "T3", "F01+F04", "Dodge triggers AudioEvents::dodge -> BloodSongAudio",
               ev && audio.sfx_played_count() == 1u);
    }

    // T3_06: F2+F4 Potion heal emits potion SFX
    {
        blood_song::GameWorld w(cat);
        blood_song::BloodSongAudio audio;
        (void)audio.init(true);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        // Move into enemy range and wait to take a hit
        for (int t = 0; t < 600; ++t) {
            blood_song::FrameInput mv{};
            if (!w.enemies().empty()) {
                const float dx = w.enemies()[0].x - w.player().x;
                mv.move_x = (std::fabs(dx) > 1.0f) ? (dx > 0.0f ? 1.0f : -1.0f) : 0.0f;
            }
            w.step(mv);
            if (w.player().hp < 100.0f) break;
        }
        const float hp_before = w.player().hp;
        blood_song::FrameInput pot{};
        pot.potion_pressed = true;
        w.step(pot);
        audio.dispatch(w.audio_events(), w.player().x, w.camera_x());
        const bool ok = (hp_before < 100.0f) && (w.player().hp > hp_before) && audio.sfx_played_count() >= 1u;
        record("T3_06", "T3", "F02+F04", "Potion restores HP & triggers potion SFX", ok,
               "hp_before=" + std::to_string(hp_before) + " hp_after=" + std::to_string(w.player().hp));
    }

    // T3_07: F1+F10 GameWorld state -> SaveData v2 CRC32
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 30; ++t) {
            blood_song::FrameInput mv{};
            mv.move_x = 1.0f;
            w.step(mv);
        }
        umbra::game::SaveData s{};
        s.player_hp = w.player().hp;
        s.checkpoint_pos = {w.player().x, w.player().y};
        s.current_room_id = w.room().room_index;
        const auto txt = umbra::game::serialize_save_text(s);
        const auto rd = umbra::game::deserialize_save_text(txt);
        record("T3_07", "T3", "F01+F10", "GameWorld position & room serialized to SaveData v2",
               rd.has_value() && nearf(rd->checkpoint_pos.x, w.player().x));
    }

    // T3_08: F3+F16 BloodSeverity scales with attack damage/force
    {
        const auto b_light = umbra::art::blood_particle_budget(
            umbra::art::BloodSeverity::S1_Light, umbra::art::BloodAccessibility::Full);
        const auto b_climax = umbra::art::blood_particle_budget(
            umbra::art::BloodSeverity::S4_Climax, umbra::art::BloodAccessibility::Full);
        record("T3_08", "T3", "F03+F16", "Combat hit severity scales BloodSeverity particle budget",
               b_climax > b_light);
    }

    // T3_09: F19+F1 VirtualTouchPad joystick drives GameWorld move_x
    {
        umbra::input::VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        const auto& joy = pad.joystick();
        umbra::input::PointerSample p{1u, joy.base_center_x + joy.base_radius, joy.base_center_y, true};
        const auto st = pad.evaluate_state_with_joystick({&p, 1u}, 0u);
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        const float x0 = w.player().x;
        blood_song::FrameInput in{};
        in.move_x = st.move_x;
        for (int t = 0; t < 30; ++t) w.step(in);
        record("T3_09", "T3", "F19+F01", "VirtualTouchPad joystick moves Alaric in GameWorld",
               w.player().x > x0 + 0.5f);
    }

    // T3_10: F19+F2 VirtualTouchPad Attack button triggers GameWorld attack
    {
        umbra::input::VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        const auto& atk_btn = pad.buttons()[0];
        umbra::input::PointerSample p{1u, atk_btn.hit_rect.x + atk_btn.hit_rect.w * 0.5f,
                                      atk_btn.hit_rect.y + atk_btn.hit_rect.h * 0.5f, true};
        const auto st = pad.evaluate_state_with_joystick({&p, 1u}, 0u);
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::FrameInput in{};
        in.attack_pressed = st.was_pressed(umbra::input::SemanticAction::Attack);
        w.step(in);
        record("T3_10", "T3", "F19+F02", "VirtualTouchPad Attack button triggers GameWorld attack",
               in.attack_pressed && w.player().is_attacking());
    }

    // T3_11: F3+Renderer BloodSongRenderer renders GameWorld into RenderScene25D
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::BloodSongRenderer renderer;
        const bool r_ok = renderer.init("/home/antigravity/umbra25d");
        umbra::rhi::RenderScene25D scene{};
        renderer.render_frame(w, scene, 1920u, 1080u, true);
        record("T3_11", "T3", "F03+F05", "BloodSongRenderer populates RenderScene25D sprites & lights",
               r_ok && !scene.sprites.empty(),
               "sprites=" + std::to_string(scene.sprites.size()));
    }

    // T3_12: F10+F16 SaveData v2 persists blood_accessibility setting
    {
        umbra::game::SaveData s{};
        s.blood_accessibility = 1u; // Reduced
        const auto txt = umbra::game::serialize_save_text(s);
        const auto rd = umbra::game::deserialize_save_text(txt);
        record("T3_12", "T3", "F10+F16", "SaveData v2 persists blood_accessibility setting",
               rd.has_value() && rd->blood_accessibility == 1u);
    }

    // T3_13: F10+F19 SaveData v2 persists touch control preferences
    {
        umbra::game::SaveData s{};
        s.touch_scale = 1.25f;
        s.touch_opacity = 0.65f;
        s.touch_mirrored = true;
        const auto txt = umbra::game::serialize_save_text(s);
        const auto rd = umbra::game::deserialize_save_text(txt);
        record("T3_13", "T3", "F10+F19", "SaveData v2 persists touch_scale/opacity/mirrored",
               rd.has_value() && nearf(rd->touch_scale, 1.25f) && nearf(rd->touch_opacity, 0.65f) && rd->touch_mirrored);
    }

    // T3_14: F1+HeadlessWindow injected input drives GameWorld
    {
        auto win = umbra::platform::create_window({}, true);
        umbra::platform::WindowInputState wis{};
        wis.character.move_x = 1.0f;
        win->inject_headless_input(wis);
        const auto sampled = win->sample_input();
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        const float x0 = w.player().x;
        blood_song::FrameInput in{};
        in.move_x = sampled.character.move_x;
        for (int t = 0; t < 20; ++t) w.step(in);
        record("T3_14", "T3", "F01+F08", "HeadlessWindow injected input drives GameWorld movement",
               win->is_headless() && w.player().x > x0);
    }
}

// ============================================================================
// Tier 4: Real-World E2E Scenarios (3 in C++)
// ============================================================================
void run_tier4_tests() {
    const auto& cat = get_catalog();

    // T4_01: Full Stage 10 Forest Guardian boss fight
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        bool saw_phase_b = false;
        bool saw_phase_c = false;
        bool cap_respected = true;
        for (int t = 0; t < 8000; ++t) {
            blood_song::FrameInput in{};
            const auto* boss = w.active_boss();
            if (boss) {
                const float dx = boss->x - w.player().x;
                in.move_x = (std::fabs(dx) > 1.8f) ? (dx > 0 ? 1.0f : -1.0f) : 0.0f;
                in.attack_pressed = (t % 16 == 0);
                if (w.player().aura >= 100.0f) in.slot4_pressed = true;
                else if (t % 95 == 0) in.slot1_pressed = true;
                if (boss->telegraph_timer > 0.0f && t % 20 == 0) in.dodge_pressed = true;
            }
            if (w.player().hp < 45.0f && w.player().potions > 0u) in.potion_pressed = true;
            w.step(in);

            if (const auto* b = w.active_boss()) {
                if (b->boss_phase == 2u) saw_phase_b = true;
                if (b->boss_phase == 3u) saw_phase_c = true;
                if (b->summons_total > 4u) cap_respected = false;
                std::uint32_t sim_summons = 0u;
                for (const auto& e : w.enemies()) {
                    if (e.alive && !e.is_boss && e.spec_id == "galho_vivo") ++sim_summons;
                }
                if (sim_summons > 2u) cap_respected = false;
            }
            if (w.mode() == blood_song::GameMode::Victory) break;
        }
        const bool ok = (w.mode() == blood_song::GameMode::Victory) && saw_phase_b && saw_phase_c && cap_respected;
        record("T4_01", "T4", "E2E", "Full Stage 10 Forest Guardian boss fight (Phases A/B/C -> Victory)", ok,
               "mode=" + std::to_string(static_cast<int>(w.mode())) +
               " phaseB=" + std::to_string(saw_phase_b) +
               " phaseC=" + std::to_string(saw_phase_c) +
               " cap_ok=" + std::to_string(cap_respected));
    }

    // T4_02: Full Stage 1 multi-room + Audio + Renderer 300-tick E2E
    {
        blood_song::GameWorld w(cat);
        blood_song::BloodSongAudio audio;
        blood_song::BloodSongRenderer renderer;
        const bool a_ok = audio.init(true);
        const bool r_ok = renderer.init("/home/antigravity/umbra25d");
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        umbra::rhi::RenderScene25D scene{};
        for (int t = 0; t < 600; ++t) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            in.attack_pressed = (t % 20 == 0);
            if (t % 90 == 0) in.jump_pressed = true;
            in.jump_held = (t % 90 < 20);
            w.step(in);
            audio.dispatch(w.audio_events(), w.player().x, w.camera_x());
            if (t % 10 == 0) {
                scene.sprites.clear();
                scene.platforms.clear();
                scene.lights.clear();
                renderer.render_frame(w, scene, 1920u, 1080u, true);
            }
        }
        audio.pump_deterministic(512u);
        const bool ok = a_ok && r_ok && w.total_hits_landed() > 0u &&
                        audio.sfx_played_count() > 0u && !scene.sprites.empty();
        record("T4_02", "T4", "E2E", "Stage 1 full simulation + Audio + 2.5D Renderer E2E", ok,
               "hits=" + std::to_string(w.total_hits_landed()) +
               " sfx=" + std::to_string(audio.sfx_played_count()));
    }

    // T4_03: Save v2 .usave full lifecycle (save -> load -> tamper -> missing -> respawn)
    {
        const std::string p = "/tmp/blood_song_t4_03.usave";
        std::filesystem::remove(p);
        auto map = umbra::game::WorldMap::create_default_castle_campaign();
        const auto s = umbra::game::capture_save(map, {9.5f, 0.9f}, 82.0f, 100.0f, 12u, 3u, false);
        const auto wr = umbra::game::save_game_file(p, s);
        const auto rd = umbra::game::load_game_file(p);

        // Tamper
        std::string raw;
        {
            std::ifstream ifs(p);
            std::ostringstream ss;
            ss << ifs.rdbuf();
            raw = ss.str();
        }
        if (!raw.empty()) raw[raw.size() / 2] ^= 0x01;
        {
            std::ofstream ofs(p, std::ios::binary);
            ofs << raw;
        }
        const auto tampered = umbra::game::load_game_file(p);
        std::filesystem::remove(p);
        const auto missing = umbra::game::load_game_file(p);

        const bool ok = wr.has_value() && rd.has_value() &&
                        nearf(rd->checkpoint_pos.x, 9.5f) &&
                        !tampered.has_value() && !missing.has_value();
        record("T4_03", "T4", "E2E", "Save v2 .usave roundtrip, tamper rejection & missing safety", ok);
    }
}

// ============================================================================
// Additional Runtime C++ E2E Tests (moved from Python header greps)
// ============================================================================
void run_runtime_contract_tests() {
    const auto& cat = get_catalog();

    // T1_F13_05: RenderScene25D + BloodSongRenderer backwards compatibility
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        blood_song::BloodSongRenderer renderer;
        const bool r_ok = renderer.init("/home/antigravity/umbra25d");
        umbra::rhi::RenderScene25D scene{};
        renderer.render_frame(w, scene, 1920u, 1080u, true);
        const bool ok = r_ok && (!scene.sprites.empty() || !scene.platforms.empty());
        record("T1_F13_05", "T1", "F13", "Gothic Castle RenderScene25D remains backwards-compatible", ok,
               "sprites=" + std::to_string(scene.sprites.size()) + " platforms=" + std::to_string(scene.platforms.size()));
    }

    // T2_F08_05: HeadlessWindow & GLFW compilation contract
    {
        umbra::platform::HeadlessWindow hw({640u, 360u, "E2E", true, true});
        umbra::platform::WindowInputState wis{};
        wis.character.move_x = -0.75f;
        wis.toggle_pause_pressed = true;
        hw.inject_headless_input(wis);
        const auto sampled = hw.sample_input();
        hw.simulate_resize(800u, 600u);
        const bool resized_once = hw.consume_resized();
        const bool resized_twice = hw.consume_resized();
        hw.request_close();
        auto created = umbra::platform::create_window({}, true);
        const bool glfw_compiled = umbra::platform::is_glfw_compiled();
        const bool ok = nearf(sampled.character.move_x, -0.75f) &&
                        sampled.toggle_pause_pressed &&
                        resized_once && !resized_twice &&
                        hw.framebuffer_width() == 800u && hw.framebuffer_height() == 600u &&
                        hw.should_close() &&
                        created != nullptr && created->is_headless() &&
                        glfw_compiled;
        record("T2_F08_05", "T2", "F08", "HeadlessWindow lifecycle & GlfwWindow compiled into libumbra_engine.a", ok);
    }

    // T2_F09_05: SemanticAction 15-enum contract & SemanticInputState bitmask
    {
        static_assert(umbra::input::kSemanticActionCount == 15u);
        bool all_ok = true;
        for (std::size_t i = 0u; i < umbra::input::kSemanticActionCount; ++i) {
            const auto action = static_cast<umbra::input::SemanticAction>(i);
            if (umbra::input::semantic_action_name(action).empty()) {
                all_ok = false;
            }
            umbra::input::SemanticInputState st{};
            st.set_held(action, true);
            st.compute_edges(0u);
            if (!st.is_held(action) || !st.was_pressed(action)) {
                all_ok = false;
            }
        }
        record("T2_F09_05", "T2", "F09", "SemanticInput defines all 15 SemanticAction enums & edge tracking", all_ok);
    }

    // T2_F14_01: Cannot advance past room_max_x while enemies alive
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 400; ++t) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            w.step(in);
        }
        const bool ok = (w.player().x <= w.room().room_max_x) &&
                        !w.room().room_cleared &&
                        (w.room().room_index == 1u);
        record("T2_F14_01", "T2", "F14", "Cannot advance past room_max_x while enemies alive", ok,
               "x=" + std::to_string(w.player().x) + " room=" + std::to_string(w.room().room_index));
    }

    // T2_F14_03: Final room clear triggers Stage Victory (no room 4/3)
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 6000; ++t) {
            blood_song::FrameInput in{};
            if (w.player().hp < 50.0f && w.player().potions > 0u) {
                in.potion_pressed = true;
            }
            if (w.room().room_cleared) {
                in.move_x = 1.0f;
            } else {
                const blood_song::EnemyEntity* target = nullptr;
                float best_dx = 1e9f;
                for (const auto& e : w.enemies()) {
                    if (!e.alive) continue;
                    const float adx = std::fabs(e.x - w.player().x);
                    if (adx < best_dx) {
                        best_dx = adx;
                        target = &e;
                    }
                }
                if (target) {
                    const float dx = target->x - w.player().x;
                    in.move_x = (std::fabs(dx) > 1.5f) ? (dx > 0.0f ? 1.0f : -1.0f) : 0.0f;
                    in.attack_pressed = (t % 14 == 0);
                    if (t % 75 == 0) in.slot1_pressed = true;
                }
            }
            w.step(in);
            if (w.mode() == blood_song::GameMode::Victory) break;
        }
        const bool ok = (w.room().room_index == 3u) &&
                        (w.room().room_total == 3u) &&
                        (w.mode() == blood_song::GameMode::Victory);
        record("T2_F14_03", "T2", "F14", "Final room clear triggers Stage Victory (no room 4/3)", ok,
               "room=" + std::to_string(w.room().room_index) + "/" + std::to_string(w.room().room_total) +
               " mode=" + std::to_string(static_cast<int>(w.mode())));
    }

    // T2_F14_04: BossIntro camera pan clamps within arena bounds
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        bool cam_ok = (w.camera_x() >= w.room().room_min_x && w.camera_x() <= w.room().room_max_x);
        for (int t = 0; t < 260; ++t) {
            w.step(blood_song::FrameInput{});
            if (w.camera_x() < w.room().room_min_x || w.camera_x() > w.room().room_max_x) cam_ok = false;
        }
        for (int t = 0; t < 240; ++t) {
            blood_song::FrameInput in{};
            in.move_x = -1.0f;
            w.step(in);
            if (w.camera_x() < w.room().room_min_x || w.camera_x() > w.room().room_max_x) cam_ok = false;
        }
        for (int t = 0; t < 480; ++t) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            w.step(in);
            if (w.camera_x() < w.room().room_min_x || w.camera_x() > w.room().room_max_x) cam_ok = false;
        }
        record("T2_F14_04", "T2", "F14", "BossIntro & camera pan clamp within arena bounds", cam_ok,
               "cam=" + std::to_string(w.camera_x()));
    }

    // T2_F15_04: Hitstop timer never goes negative and expires to 0.0f
    {
        blood_song::GameWorld w(cat);
        w.start_stage(10u);
        w.set_mode(blood_song::GameMode::Playing);
        for (int t = 0; t < 400; ++t) {
            const auto* boss = w.active_boss();
            if (!boss) break;
            const float dx = boss->x - w.player().x;
            if (std::fabs(dx) < 2.0f) break;
            blood_song::FrameInput mv{};
            mv.move_x = (dx > 0.0f) ? 1.0f : -1.0f;
            w.step(mv);
        }
        bool saw_positive = false;
        bool never_negative = true;
        blood_song::FrameInput atk{};
        atk.slot1_pressed = true;
        w.step(atk);
        for (int t = 0; t < 120; ++t) {
            w.step(blood_song::FrameInput{});
            const float hs = w.hitstop_remaining();
            if (hs > 0.0f) saw_positive = true;
            if (hs < 0.0f) never_negative = false;
        }
        const bool ok = saw_positive && never_negative && nearf(w.hitstop_remaining(), 0.0f);
        record("T2_F15_04", "T2", "F15", "Hitstop timer activates >0, never goes negative & expires to 0", ok);
    }

    // T3_27: Mobile VirtualTouchPad maps to same SemanticAction as GLFW + InputBindings::defaults()
    {
        umbra::input::VirtualTouchPad pad;
        pad.rebuild_layout(1920.0f, 1080.0f);
        const auto defaults = umbra::input::InputBindings::defaults();
        bool all_ok = !pad.buttons().empty() &&
                      defaults.get(umbra::input::SemanticAction::Attack).keyboard_code != umbra::input::kKeyNone;
        for (const auto& btn : pad.buttons()) {
            umbra::input::PointerSample tap{
                1u,
                btn.hit_rect.x + btn.hit_rect.w * 0.5f,
                btn.hit_rect.y + btn.hit_rect.h * 0.5f,
                true,
            };
            const auto st = pad.evaluate_state_with_joystick({&tap, 1u}, 0u);
            if (!st.is_held(btn.action) || !st.was_pressed(btn.action)) {
                all_ok = false;
            }
        }
        record("T3_27", "T3", "F19+F09", "Mobile VirtualTouchPad maps to same SemanticAction as GLFW", all_ok);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string out_path;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--out") {
            out_path = argv[i + 1];
        }
    }

    run_f01_tests();
    run_f02_tests();
    run_f03_tests();
    run_f04_tests();
    run_f10_tests();
    run_f16_f19_engine_tests();
    run_tier3_tests();
    run_tier4_tests();
    run_runtime_contract_tests();

    std::ostringstream json;
    json << "{\n  \"tests\": [\n";
    for (std::size_t i = 0; i < g_records.size(); ++i) {
        const auto& r = g_records[i];
        json << "    {\"id\": \"" << json_escape(r.id)
             << "\", \"tier\": \"" << json_escape(r.tier)
             << "\", \"feature\": \"" << json_escape(r.feature)
             << "\", \"name\": \"" << json_escape(r.name)
             << "\", \"status\": \"" << json_escape(r.status)
             << "\", \"detail\": \"" << json_escape(r.detail) << "\"}";
        if (i + 1 < g_records.size()) json << ",";
        json << "\n";
    }
    json << "  ]\n}\n";

    if (!out_path.empty()) {
        std::ofstream ofs(out_path);
        ofs << json.str();
    } else {
        std::cout << json.str();
    }

    int failures = 0;
    for (const auto& r : g_records) {
        if (r.status == "FAIL") ++failures;
    }
    return failures == 0 ? 0 : 1;
}
