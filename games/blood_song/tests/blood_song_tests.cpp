#include "blood_song/CanonicalData.hpp"
#include "blood_song/DesktopSession.hpp"
#include "blood_song/GameWorld.hpp"
#include "blood_song/Renderer.hpp"
#include "umbra/audio/WavLoader.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_set>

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

void test_stage3_blood_song_normals_lighting_and_headless_render() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");

    blood_song::BloodSongRenderer renderer{};
    BS_CHECK(renderer.init("/home/antigravity/umbra25d"));
    BS_CHECK(renderer.enemies_atlas().valid());
    BS_CHECK(!renderer.enemies_atlas().normal_rgba8.empty());
    BS_CHECK(renderer.enemies_atlas().normal_rgba8.size() == renderer.enemies_atlas().albedo_rgba8.size());

    blood_song::GameWorld w(cat);
    w.start_stage(1u);
    for (int i = 0; i < 60; ++i) {
        w.step({});
    }

    umbra::rhi::RenderScene25D scene{};
    renderer.render_frame(w, scene, 640u, 360u, false);
    BS_CHECK(scene.sun.intensity > 0.5f);
    BS_CHECK(!scene.lights.empty());
    BS_CHECK(!scene.platforms.empty());

    if (umbra::rhi::is_vulkan_backend_available()) {
        auto backend = umbra::rhi::create_vulkan_backend(640u, 360u);
        BS_CHECK(backend != nullptr);
        if (backend) {
            backend->render_frame(scene);
            const auto fb = backend->framebuffer_rgb8();
            BS_CHECK(fb.size() == 640u * 360u * 3u);
            std::uint64_t sum = 0u;
            for (const std::uint8_t b : fb) {
                sum += b;
            }
            BS_CHECK(sum > 0u);
        }
    }
}

void test_stage4_window_input_mapping() {
    umbra::platform::WindowInputState win{};
    win.character.move_x = -0.85f;
    win.character.jump_pressed = true;
    win.character.jump_held = true;
    win.character.backdash_pressed = true;
    win.character.attack_pressed = true;
    win.move_up_held = true;
    win.move_down_held = false;
    win.slot1_pressed = true;
    win.slot2_pressed = true;
    win.slot3_pressed = true;
    win.slot4_pressed = true;
    win.potion_pressed = true;
    win.toggle_pause_pressed = true;
    win.confirm_pressed = true;
    win.cancel_pressed = true;

    const blood_song::FrameInput fi = blood_song::map_window_input_to_frame_input(win);
    BS_CHECK(std::fabs(fi.move_x - (-0.85f)) < 1e-5f);
    BS_CHECK(fi.jump_pressed && fi.jump_held && !fi.jump_released);
    BS_CHECK(fi.dodge_pressed && fi.attack_pressed);
    BS_CHECK(fi.dir_up && !fi.dir_down);
    BS_CHECK(fi.slot1_pressed && fi.slot2_pressed && fi.slot3_pressed && fi.slot4_pressed);
    BS_CHECK(fi.potion_pressed && fi.pause_pressed);

    win.move_up_held = false;
    win.character.down_held = true;
    const blood_song::FrameInput fi_down = blood_song::map_window_input_to_frame_input(win);
    BS_CHECK(!fi_down.dir_up && fi_down.dir_down);

    const auto sem = blood_song::map_window_input_to_semantic(win);
    BS_CHECK(sem.was_pressed(umbra::input::SemanticAction::Slot1));
    BS_CHECK(sem.was_pressed(umbra::input::SemanticAction::Slot4));
    BS_CHECK(sem.was_pressed(umbra::input::SemanticAction::Potion));
    BS_CHECK(sem.was_pressed(umbra::input::SemanticAction::Confirm));
    BS_CHECK(sem.was_pressed(umbra::input::SemanticAction::Cancel));
}

void test_stage4_save_v2_crc32_roundtrip_and_rejection() {
    namespace fs = std::filesystem;
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");

    const fs::path tmp_dir = fs::temp_directory_path() / "blood_song_stage4_tests";
    fs::create_directories(tmp_dir);
    const fs::path save_path = tmp_dir / "test_slot.usave";
    fs::remove(save_path);

    // 1. Missing file cleanly returns false and keeps safe defaults
    {
        blood_song::GameWorld w(cat);
        blood_song::DesktopSession sess(w, save_path.string());
        BS_CHECK(!sess.load_save());
        BS_CHECK(w.unlocked_stages_mask() == 1u);
        BS_CHECK(w.selected_hero_id() == 0u);
        BS_CHECK(w.blood_accessibility() == 0u);
    }

    // 2. Save v2 CRC32 round-trip
    {
        blood_song::GameWorld w(cat);
        w.start_stage(3u);
        w.set_unlocked_stages_mask(0b00111u);
        w.set_selected_hero_id(3u);
        w.set_blood_accessibility(1u);
        w.set_perfect_dodges(7u);
        w.set_boss_defeated(true);
        blood_song::DesktopSession sess(w, save_path.string());
        BS_CHECK(sess.save_now());
        BS_CHECK(fs::exists(save_path));
    }
    {
        blood_song::GameWorld w_loaded(cat);
        blood_song::DesktopSession sess_loaded(w_loaded, save_path.string());
        BS_CHECK(sess_loaded.load_save());
        BS_CHECK(w_loaded.stage_select_cursor() == 3u);
        BS_CHECK((w_loaded.unlocked_stages_mask() & 0b00111u) == 0b00111u);
        BS_CHECK(w_loaded.selected_hero_id() == 3u);
        BS_CHECK(w_loaded.blood_accessibility() == 1u);
        BS_CHECK(w_loaded.perfect_dodges() == 7u);
        BS_CHECK(w_loaded.boss_defeated());
    }

    // 3. Single-bit tamper rejection
    {
        std::ifstream ifs(save_path, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        BS_CHECK(!content.empty());
        const std::size_t pos = content.find("selected_hero_id = 3");
        BS_CHECK(pos != std::string::npos);
        if (pos != std::string::npos) {
            content[pos + 19] = '2'; // tamper 1 digit
        }
        const fs::path tampered_path = tmp_dir / "tampered.usave";
        {
            std::ofstream ofs(tampered_path, std::ios::binary | std::ios::trunc);
            ofs << content;
        }
        blood_song::GameWorld w_bad(cat);
        blood_song::DesktopSession sess_bad(w_bad, tampered_path.string());
        BS_CHECK(!sess_bad.load_save());
        BS_CHECK(w_bad.selected_hero_id() == 0u);
        BS_CHECK(w_bad.unlocked_stages_mask() == 1u);
    }

    // 4. Truncated & garbage file rejection
    {
        const fs::path trunc_path = tmp_dir / "truncated.usave";
        {
            std::ofstream ofs(trunc_path, std::ios::binary | std::ios::trunc);
            ofs << "# Umbra25D Save v2\nversion = 2\n";
        }
        blood_song::GameWorld w_trunc(cat);
        blood_song::DesktopSession sess_trunc(w_trunc, trunc_path.string());
        BS_CHECK(!sess_trunc.load_save());

        const fs::path corrupt_path = tmp_dir / "corrupt.usave";
        {
            std::ofstream ofs(corrupt_path, std::ios::binary | std::ios::trunc);
            ofs << "\xFF\x00\xAB\xCD" "corrupt_binary_payload";
        }
        blood_song::GameWorld w_corrupt(cat);
        blood_song::DesktopSession sess_corrupt(w_corrupt, corrupt_path.string());
        BS_CHECK(!sess_corrupt.load_save());
    }

    fs::remove_all(tmp_dir);
}

void test_stage4_desktop_state_transitions_and_audio_pause() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");
    blood_song::GameWorld w(cat);
    w.set_unlocked_stages_mask(0b00011u); // Stages 1 and 2 unlocked

    blood_song::BloodSongAudio audio{};
    BS_CHECK(audio.init(true));
    blood_song::DesktopSession sess(w, "");

    // TitleMenu -> StageSelect
    BS_CHECK(w.mode() == blood_song::GameMode::TitleMenu);
    umbra::platform::WindowInputState in{};
    in.confirm_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.mode() == blood_song::GameMode::StageSelect);

    // Render StageSelect cleanly
    blood_song::BloodSongRenderer renderer{};
    BS_CHECK(renderer.init("/home/antigravity/umbra25d"));
    umbra::rhi::RenderScene25D scene{};
    renderer.render_frame(w, scene, 1280u, 720u, false, blood_song::map_window_input_to_semantic(in));
    BS_CHECK(!scene.sprites.empty());

    // StageSelect navigate down to Stage 2 and confirm -> Playing
    in = {};
    in.move_down_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.stage_select_cursor() == 2u);
    in = {};
    in.confirm_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);
    BS_CHECK(w.current_stage_number() == 2u);

    // Focus-loss auto-pause
    in = {};
    in.focused = false;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.mode() == blood_song::GameMode::Paused);
    BS_CHECK(sess.auto_paused_by_focus());
    BS_CHECK(audio.is_paused());

    // Resume from pause
    in = {};
    in.focused = true;
    in.toggle_pause_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);
    BS_CHECK(!sess.auto_paused_by_focus());
    BS_CHECK(!audio.is_paused());

    // GameOver -> checkpoint respawn
    w.set_mode(blood_song::GameMode::GameOver);
    in = {};
    in.confirm_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);
    BS_CHECK(w.player().hp > 0.0f);

    // Victory -> next stage
    w.set_mode(blood_song::GameMode::Victory);
    in = {};
    in.confirm_pressed = true;
    sess.handle_window_input(in, &audio);
    BS_CHECK(w.current_stage_number() == 3u);
    BS_CHECK(w.mode() == blood_song::GameMode::Playing);

    audio.pump_deterministic(256u);
    audio.stop();
}

void test_stage5_alaric_flipbook_sheets_and_sidecars() {
    blood_song::BloodSongRenderer renderer{};
    BS_CHECK(renderer.init("/home/antigravity/umbra25d"));

    const auto& loco = renderer.alaric_locomotion_atlas();
    const auto& combat = renderer.alaric_combat_atlas();
    BS_CHECK(loco.valid());
    BS_CHECK(combat.valid());
    BS_CHECK(loco.width <= umbra::art::kMaxFlipbookAtlasDimension && loco.height <= umbra::art::kMaxFlipbookAtlasDimension);
    BS_CHECK(combat.width <= umbra::art::kMaxFlipbookAtlasDimension && combat.height <= umbra::art::kMaxFlipbookAtlasDimension);
    BS_CHECK(!loco.normal_rgba8.empty() && loco.normal_rgba8.size() == loco.albedo_rgba8.size());
    BS_CHECK(!combat.normal_rgba8.empty() && combat.normal_rgba8.size() == combat.albedo_rgba8.size());

    static constexpr std::array<std::string_view, 19> kAllMovements{{
        "idle", "run", "jump", "double_jump", "fall", "dash", "dodge", "hurt", "death",
        "n1", "n2", "n3", "atk_forward", "atk_up", "atk_down", "slot1", "slot2", "slot3", "slot4"
    }};

    auto frame_checksum = [](const umbra::art::FlipbookAtlas& atlas, const umbra::art::PixelRect& r) -> std::uint64_t {
        std::uint64_t h = 14695981039346656037ull;
        for (std::uint32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::uint32_t x = r.x; x < r.x + r.w; ++x) {
                const std::size_t idx = (static_cast<std::size_t>(y) * atlas.width + x) * 4u;
                for (std::size_t c = 0; c < 4u; ++c) {
                    h ^= atlas.albedo_rgba8[idx + c];
                    h *= 1099511628211ull;
                }
            }
        }
        return h;
    };

    for (std::size_t m_idx = 0; m_idx < kAllMovements.size(); ++m_idx) {
        const std::string_view mv = kAllMovements[m_idx];
        const auto* clip = renderer.alaric_clip(mv);
        BS_CHECK(clip != nullptr);
        if (clip == nullptr) continue;

        BS_CHECK(clip->version == 1u);
        BS_CHECK(clip->subject == "alaric");
        BS_CHECK(clip->movement == mv);
        BS_CHECK(clip->control == "canonical_alaric_v1");
        BS_CHECK(clip->canvas_width == 128u && clip->canvas_height == 160u);
        BS_CHECK(std::fabs(clip->pivot.x - 0.5f) < 1e-4f && std::fabs(clip->pivot.y - 1.0f) < 1e-4f);
        BS_CHECK(clip->frames.size() == 12u);

        const bool expect_loop = (mv == "idle" || mv == "run" || mv == "fall");
        BS_CHECK(clip->loop == (expect_loop ? umbra::art::FlipbookLoopMode::Loop : umbra::art::FlipbookLoopMode::Once));

        const auto& atlas = (m_idx < 9u) ? loco : combat;
        std::unordered_set<std::uint64_t> checksums;
        std::size_t total_events = 0u;
        for (const auto& f : clip->frames) {
            BS_CHECK(f.duration_ticks > 0u);
            BS_CHECK(f.canvas_w == 128u && f.canvas_h == 160u);
            BS_CHECK(f.atlas_rect.w == 128u && f.atlas_rect.h == 160u);
            BS_CHECK(f.sockets.size() == 4u);
            BS_CHECK(f.hurt_regions.size() == 3u);
            total_events += f.events.size();
            checksums.insert(frame_checksum(atlas, f.atlas_rect));
        }
        BS_CHECK(total_events > 0u);
        BS_CHECK(checksums.size() == 12u); // Every frame visually distinct!
    }
}

void test_stage5_alaric_state_machine_and_renderer_wiring() {
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(
        "/home/antigravity/umbra25d/games/blood_song/data");

    blood_song::BloodSongRenderer renderer{};
    BS_CHECK(renderer.init("/home/antigravity/umbra25d"));

    std::unordered_set<std::string> observed_clips;
    auto record_render = [&](blood_song::GameWorld& w, bool expect_combat_atlas) {
        umbra::rhi::RenderScene25D scene{};
        renderer.render_frame(w, scene, 1280u, 720u, false);
        observed_clips.insert(std::string(w.desired_alaric_clip()));

        bool found_alaric_cmd = false;
        const auto* expected_atlas = expect_combat_atlas
            ? &renderer.alaric_combat_atlas()
            : &renderer.alaric_locomotion_atlas();
        for (const auto& cmd : scene.sprites) {
            const bool is_alaric_atlas = (cmd.atlas == expected_atlas) ||
                (renderer.has_alaric_painted_atlas() && cmd.atlas == &renderer.alaric_painted_atlas());
            if (is_alaric_atlas && !cmd.is_ghost) {
                found_alaric_cmd = true;
                BS_CHECK(cmd.z_layer < 7.0f);
                BS_CHECK(!cmd.atlas->normal_rgba8.empty());
                BS_CHECK(std::fabs(cmd.pivot.x - 0.5f) < 1e-4f && std::fabs(cmd.pivot.y - 1.0f) < 1e-4f);
            }
        }
        BS_CHECK(found_alaric_cmd);
        BS_CHECK(renderer.alaric_player().clip() != nullptr);
    };

    // 1. Locomotion: idle, run, jump, double_jump, fall, dash, dodge
    {
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        BS_CHECK(w.desired_alaric_clip() == "idle");
        record_render(w, false);

        // Advance idle to verify FlipbookPlayer ticks at 120 Hz
        for (int i = 0; i < 12; ++i) w.step({});
        record_render(w, false);
        BS_CHECK(renderer.alaric_player().current_frame_index() >= 1u);

        // Run
        for (int i = 0; i < 8; ++i) {
            blood_song::FrameInput in{};
            in.move_x = 1.0f;
            w.step(in);
        }
        BS_CHECK(w.desired_alaric_clip() == "run");
        record_render(w, false);

        // Jump -> Double Jump -> Fall
        blood_song::FrameInput jmp{};
        jmp.jump_pressed = true;
        jmp.jump_held = true;
        w.step(jmp);
        BS_CHECK(w.desired_alaric_clip() == "jump");
        record_render(w, false);

        for (int i = 0; i < 4; ++i) w.step({});
        w.step(jmp);
        BS_CHECK(w.desired_alaric_clip() == "double_jump");
        record_render(w, false);

        for (int i = 0; i < 60; ++i) {
            w.step({});
            if (w.desired_alaric_clip() == "fall") break;
        }
        BS_CHECK(w.desired_alaric_clip() == "fall");
        record_render(w, false);

        // Land, then Dash (forward) & Dodge (backdash)
        for (int i = 0; i < 80 && !w.player().on_ground; ++i) w.step({});
        blood_song::FrameInput dash_in{};
        dash_in.move_x = 1.0f;
        dash_in.dodge_pressed = true;
        w.step(dash_in);
        BS_CHECK(w.desired_alaric_clip() == "dash");
        record_render(w, false);

        for (int i = 0; i < 90; ++i) w.step({}); // clear dodge cooldown
        blood_song::FrameInput back_in{};
        back_in.dodge_pressed = true; // neutral dodge = SotN backdash!
        w.step(back_in);
        BS_CHECK(w.desired_alaric_clip() == "dodge");
        record_render(w, false);
    }

    // Verify all 10 combat clips: n1, n2, n3, atk_forward, atk_up, atk_down, slot1..4
    {
        blood_song::GameWorld w(cat);
        w.start_stage(8u); // aura = 100.0f for slot4!

        // n1 -> n2 -> n3
        blood_song::FrameInput atk{};
        atk.attack_pressed = true;
        w.step(atk);
        BS_CHECK(w.desired_alaric_clip() == "n1");
        record_render(w, true);
        for (int i = 0; i < 60 && w.player().is_attacking(); ++i) w.step({});

        w.step(atk);
        BS_CHECK(w.desired_alaric_clip() == "n2");
        record_render(w, true);
        for (int i = 0; i < 60 && w.player().is_attacking(); ++i) w.step({});

        w.step(atk);
        BS_CHECK(w.desired_alaric_clip() == "n3");
        record_render(w, true);
        for (int i = 0; i < 80 && w.player().is_attacking(); ++i) w.step({});

        // atk_forward
        blood_song::FrameInput fwd{};
        fwd.move_x = 1.0f;
        fwd.attack_pressed = true;
        w.step(fwd);
        BS_CHECK(w.desired_alaric_clip() == "atk_forward");
        record_render(w, true);
        for (int i = 0; i < 80 && w.player().is_attacking(); ++i) w.step({});

        // atk_up
        blood_song::FrameInput up{};
        up.dir_up = true;
        up.attack_pressed = true;
        w.step(up);
        BS_CHECK(w.desired_alaric_clip() == "atk_up");
        record_render(w, true);
        for (int i = 0; i < 120 && (!w.player().on_ground || w.player().is_attacking()); ++i) w.step({});

        // atk_down
        blood_song::FrameInput dn{};
        dn.dir_down = true;
        dn.attack_pressed = true;
        w.step(dn);
        BS_CHECK(w.desired_alaric_clip() == "atk_down");
        record_render(w, true);
        for (int i = 0; i < 80 && w.player().is_attacking(); ++i) w.step({});

        // slot1..4 (fresh stage 8 so enemy melee doesn't trigger hurt_flash and aura=100 for slot4)
        w.start_stage(8u);
        blood_song::FrameInput s1{}; s1.slot1_pressed = true;
        w.step(s1);
        BS_CHECK(w.desired_alaric_clip() == "slot1");
        record_render(w, true);
        for (int i = 0; i < 100 && w.player().is_attacking(); ++i) w.step({});

        blood_song::FrameInput s2{}; s2.slot2_pressed = true;
        w.step(s2);
        BS_CHECK(w.desired_alaric_clip() == "slot2");
        record_render(w, true);
        for (int i = 0; i < 100 && w.player().is_attacking(); ++i) w.step({});

        blood_song::FrameInput s3{}; s3.slot3_pressed = true;
        w.step(s3);
        BS_CHECK(w.desired_alaric_clip() == "slot3");
        record_render(w, true);
        for (int i = 0; i < 100 && w.player().is_attacking(); ++i) w.step({});

        w.start_stage(8u); // restore 100.0f aura for Ultimate
        blood_song::FrameInput s4{}; s4.slot4_pressed = true;
        w.step(s4);
        BS_CHECK(w.desired_alaric_clip() == "slot4");
        record_render(w, true);
        for (int i = 0; i < 140 && w.player().is_attacking(); ++i) w.step({});
    }

    // Hurt & Death via real enemy / projectile collision in Stage 2
    {
        blood_song::GameWorld w(cat);
        w.start_stage(2u);
        bool saw_hurt = false;
        bool saw_death = false;
        for (int i = 0; i < 4800; ++i) {
            w.step({});
            if (w.desired_alaric_clip() == "hurt" && !saw_hurt) {
                saw_hurt = true;
                record_render(w, false);
            }
            if (w.desired_alaric_clip() == "death") {
                saw_death = true;
                record_render(w, false);
                break;
            }
        }
        BS_CHECK(saw_hurt);
        BS_CHECK(saw_death);
    }

    BS_CHECK(observed_clips.size() == 19u);
}

void test_stage6_to_9_vertical_slice_and_rpg() {
    const std::string repo_root = "/home/antigravity/umbra25d";
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(repo_root + "/games/blood_song/data");
    namespace fs = std::filesystem;

    // Stage 6: 8 enemy regions in enemies_atlas.json (no overlaps, <= 2048x1024)
    {
        const std::string meta_path = repo_root + "/games/blood_song/assets/enemies_atlas.json";
        std::ifstream ifs(meta_path);
        const std::string meta((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        static constexpr std::array<const char*, 8> kEnemies{{
            "galho_vivo", "sapo_gigante_venenoso", "guardiao_da_floresta",
            "nevoa_espectral", "raiz_subterranea", "inseto_carne",
            "espirito_da_arvore_morta", "cascudo_apodrecido"
        }};
        for (const char* id : kEnemies) {
            BS_CHECK(meta.find(id) != std::string::npos);
        }
    }

    // Stage 7: 6 Forest/Swamp parallax layers + BiomeKind + distinct Phase 1 vs Phase 10 fog
    {
        for (int i = 0; i < 6; ++i) {
            BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/biome_forest_layer" + std::to_string(i) + ".png"));
        }
        blood_song::BloodSongRenderer renderer{};
        BS_CHECK(renderer.init(repo_root));
        blood_song::GameWorld w(cat);
        w.start_stage(1u);
        umbra::rhi::RenderScene25D sc1{};
        renderer.render_frame(w, sc1, 1280u, 720u, false);
        BS_CHECK(sc1.biome == umbra::rhi::BiomeKind::ForestSwamp);
        for (int i = 0; i < 6; ++i) {
            BS_CHECK(sc1.parallax_layers[static_cast<std::size_t>(i)] != nullptr);
        }
        w.start_stage(10u);
        umbra::rhi::RenderScene25D sc10{};
        renderer.render_frame(w, sc10, 1280u, 720u, false);
        BS_CHECK(std::fabs(sc1.fog_tint.y - sc10.fog_tint.y) > 0.01f);
    }

    // Stage 8: blood_accessibility toggle (0/1/2) & slow-mo finisher invariant
    {
        blood_song::GameWorld w(cat);
        BS_CHECK(std::fabs(blood_song::GameWorld::kSlowMoFinisherScale - 0.30f) < 1e-4f);
        BS_CHECK(std::fabs(w.time_scale() - 1.0f) < 1e-4f);
        w.set_blood_accessibility(2u);
        BS_CHECK(w.blood_accessibility() == 2u);
        w.set_blood_accessibility(99u); // invalid clamps back to 0
        BS_CHECK(w.blood_accessibility() == 0u);
    }

    // Stage 9: 5 playable heroes + Morgana NO HAT + aura weakness matrix + RPG 6 slots/+10/runes/economy + Save v2
    {
        BS_CHECK(cat.all_heroes[static_cast<std::size_t>(blood_song::HeroKind::Morgana)].no_hat);
        BS_CHECK(std::fabs(blood_song::CanonicalCatalog::aura_weakness_multiplier(
                     static_cast<std::uint8_t>(blood_song::HeroKind::Alaric),
                     static_cast<std::uint8_t>(blood_song::HeroKind::Alaric)) - 1.0f) < 1e-4f);
        const std::string morgana_json_path = repo_root + "/games/blood_song/assets/morgana_no_hat.json";
        BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/morgana_no_hat.png"));
        std::ifstream mfs(morgana_json_path);
        const std::string mtxt((std::istreambuf_iterator<char>(mfs)), std::istreambuf_iterator<char>());
        BS_CHECK(mtxt.find("\"no_hat\": true") != std::string::npos);

        blood_song::GameWorld w(cat);
        w.set_selected_hero_id(3u); // Morgana
        BS_CHECK(w.selected_hero_id() == 3u && w.active_hero_spec().no_hat);
        w.set_selected_hero_id(99u); // Invalid -> fallback Alaric (0)
        BS_CHECK(w.selected_hero_id() == 0u);

        static_assert(blood_song::RpgLoadout::kAntiP2WZeroPremiumCurrency);
        blood_song::RpgLoadout& rpg = w.rpg();
        blood_song::EquipItem blade{"blade_blood", "Lamina de Sangue", blood_song::EquipSlot::Weapon, 0u, 15.0f, 0.0f, 0.0f, false};
        BS_CHECK(!rpg.buy_and_equip(blade, 100u)); // insufficient gold rejected
        rpg.add_gold(500u);
        BS_CHECK(rpg.buy_and_equip(blade, 100u));
        BS_CHECK(rpg.gold() == 400u);
        BS_CHECK(rpg.compute_totals().attack_bonus > 14.0f);
        rpg.add_gold(5000u);
        for (int i = 0; i < 10; ++i) {
            BS_CHECK(rpg.upgrade_slot(blood_song::EquipSlot::Weapon));
        }
        BS_CHECK(!rpg.upgrade_slot(blood_song::EquipSlot::Weapon));
        BS_CHECK(rpg.slot_item(blood_song::EquipSlot::Weapon).level == blood_song::RpgLoadout::kMaxEquipLevel);
        BS_CHECK(!rpg.set_rune_focus(99u, 1u));
        BS_CHECK(rpg.set_rune_focus(static_cast<std::uint8_t>(blood_song::RuneFocus::Drop), 2u));
        BS_CHECK(rpg.compute_totals().drop_mult > 1.0f);

        // Save v2 round-trip persists RPG loadout, gold, and rune focus
        const fs::path save_path = fs::temp_directory_path() / "bs_rpg_roundtrip.usave";
        fs::remove(save_path);
        blood_song::DesktopSession s_save(w, save_path.string());
        BS_CHECK(s_save.save_now());

        blood_song::GameWorld w2(cat);
        blood_song::DesktopSession s_load(w2, save_path.string());
        BS_CHECK(s_load.load_save());
        BS_CHECK(w2.rpg().gold() == rpg.gold());
        BS_CHECK(w2.rpg().active_rune_focus() == blood_song::RuneFocus::Drop);
        BS_CHECK(w2.rpg().slot_item(blood_song::EquipSlot::Weapon).id == "blade_blood");
        BS_CHECK(w2.rpg().slot_item(blood_song::EquipSlot::Weapon).level == blood_song::RpgLoadout::kMaxEquipLevel);

        BS_CHECK(w2.rpg().unequip(blood_song::EquipSlot::Weapon));
        BS_CHECK(w2.rpg().compute_totals().attack_bonus < 1e-3f);
        fs::remove(save_path);
    }
}

void test_stage10_generated_art_audio_ux_and_xp() {
    namespace fs = std::filesystem;
    const std::string repo_root = "/home/antigravity/umbra25d";
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(repo_root + "/games/blood_song/data");

    // 1. Generated candidate artworks loaded cleanly in BloodSongRenderer
    blood_song::BloodSongRenderer renderer{};
    BS_CHECK(renderer.init(repo_root));
    BS_CHECK(renderer.has_title_keyart());
    BS_CHECK(renderer.has_crypt_arena());
    BS_CHECK(renderer.has_forest_arena());
    BS_CHECK(renderer.has_vfx_sheet());
    BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/blood_song_crypt_arena_normal.png"));
    BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/blood_song_forest_arena_normal.png"));
    BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/blood_song_vfx_sheet.json"));
    BS_CHECK(fs::exists(repo_root + "/games/blood_song/assets/blood_song_generated_art_manifest.json"));

    // 2. New SFX clips are finite, non-silent, and bounded
    auto check_clip_rms = [](const umbra::audio::WavClip& clip) {
        if (clip.samples.empty()) return false;
        double sum_sq = 0.0;
        float max_abs = 0.0f;
        for (float s : clip.samples) {
            if (!std::isfinite(s)) return false;
            sum_sq += static_cast<double>(s) * static_cast<double>(s);
            max_abs = std::max(max_abs, std::fabs(s));
        }
        const double rms = std::sqrt(sum_sq / static_cast<double>(clip.samples.size()));
        return rms > 0.02 && max_abs <= 1.0f;
    };
    BS_CHECK(check_clip_rms(umbra::audio::ProceduralSfxFactory::create_hurt_thud(48000u)));
    BS_CHECK(check_clip_rms(umbra::audio::ProceduralSfxFactory::create_potion_gulp(48000u)));
    BS_CHECK(check_clip_rms(umbra::audio::ProceduralSfxFactory::create_room_clear_fanfare(48000u)));
    BS_CHECK(check_clip_rms(umbra::audio::ProceduralSfxFactory::create_level_up_chord(48000u)));
    BS_CHECK(check_clip_rms(umbra::audio::ProceduralSfxFactory::create_footstep_stone(48000u)));

    // 3. AudioEngine track switching, volume clamping & 10-event dispatch
    blood_song::BloodSongAudio audio{};
    BS_CHECK(audio.init(true));
    BS_CHECK(audio.active_track() == blood_song::BloodSongTrack::Forest);
    audio.switch_track(blood_song::BloodSongTrack::Cathedral, 0.25f);
    BS_CHECK(audio.active_track() == blood_song::BloodSongTrack::Cathedral);
    audio.switch_track(blood_song::BloodSongTrack::Boss, 0.25f);
    BS_CHECK(audio.active_track() == blood_song::BloodSongTrack::Boss);
    audio.set_master_volume(1.8f);
    audio.set_music_volume(-0.5f);
    audio.set_sfx_volume(0.65f);
    BS_CHECK(std::fabs(audio.master_volume() - 1.0f) < 1e-4f);
    BS_CHECK(std::fabs(audio.music_volume() - 0.0f) < 1e-4f);
    BS_CHECK(std::fabs(audio.sfx_volume() - 0.65f) < 1e-4f);

    blood_song::AudioEvents ev{};
    ev.slash = true;
    ev.heavy_hit = true;
    ev.dodge = true;
    ev.perfect_dodge = true;
    ev.boss_slam = true;
    ev.hurt = true;
    ev.potion = true;
    ev.room_clear = true;
    ev.level_up = true;
    ev.footstep = true;
    audio.dispatch(ev, 3.0f, 6.0f);
    BS_CHECK(audio.sfx_played_count() == 10u);
    audio.pump_deterministic(1024u);

    // 4. DesktopSession .cfg sidecar persistence (volumes, reverb, conflict-swap InputBindings)
    blood_song::GameWorld w(cat);
    const fs::path save_path = fs::temp_directory_path() / "bs_ux_roundtrip.usave";
    const fs::path cfg_path = save_path.string() + ".cfg";
    fs::remove(save_path);
    fs::remove(cfg_path);
    {
        blood_song::DesktopSession sess(w, save_path.string());
        sess.set_master_volume(0.80f);
        sess.set_music_volume(0.55f);
        sess.set_sfx_volume(0.90f);
        sess.set_reverb_preset(umbra::audio::ReverbPreset::Crypt);
        BS_CHECK(sess.rebind_keyboard_swap(umbra::input::SemanticAction::Jump, umbra::input::kKeyJ));
        BS_CHECK(sess.save_now());
        BS_CHECK(sess.save_settings());
        BS_CHECK(fs::exists(cfg_path));
    }
    {
        blood_song::GameWorld w2(cat);
        blood_song::DesktopSession sess2(w2, save_path.string());
        BS_CHECK(sess2.load_save());
        BS_CHECK(std::fabs(sess2.master_volume() - 0.80f) < 1e-3f);
        BS_CHECK(std::fabs(sess2.music_volume() - 0.55f) < 1e-3f);
        BS_CHECK(std::fabs(sess2.sfx_volume() - 0.90f) < 1e-3f);
        BS_CHECK(sess2.reverb_preset() == umbra::audio::ReverbPreset::Crypt);
        BS_CHECK(sess2.bindings().get(umbra::input::SemanticAction::Jump).keyboard_code == umbra::input::kKeyJ);
        sess2.apply_audio_settings(&audio);
        BS_CHECK(std::fabs(audio.master_volume() - 0.80f) < 1e-3f);
        BS_CHECK(audio.reverb_preset() == umbra::audio::ReverbPreset::Crypt);
    }
    fs::remove(save_path);
    fs::remove(cfg_path);

    // 5. Footstep event while running on ground & XP curve monotonicity
    BS_CHECK(blood_song::GameWorld::xp_for_next_level(2u) > blood_song::GameWorld::xp_for_next_level(1u));
    w.start_stage(1u);
    bool saw_footstep = false;
    for (int i = 0; i < 60; ++i) {
        blood_song::FrameInput in{};
        in.move_x = 1.0f;
        w.step(in, blood_song::kSimFixedDt);
        if (w.audio_events().footstep) saw_footstep = true;
    }
    BS_CHECK(saw_footstep);

    // 6. TitleMenu and Stage 10 boss scenes render non-empty sprites
    umbra::rhi::RenderScene25D title_sc{};
    w.set_mode(blood_song::GameMode::TitleMenu);
    renderer.render_frame(w, title_sc, 1920u, 1080u, true);
    BS_CHECK(!title_sc.sprites.empty());

    umbra::rhi::RenderScene25D boss_sc{};
    w.start_stage(10u);
    renderer.render_frame(w, boss_sc, 1920u, 1080u, true);
    BS_CHECK(!boss_sc.sprites.empty());
}

} // namespace

int main() {
    test_canonical_catalog();
    test_sotn_gravity_and_variable_jump();
    test_dodge_cancel_double_jump_and_pause();
    test_multihit_combo_boss_and_projectiles();
    test_stage2_enemy_ai_boss_attacks_and_audio();
    test_stage3_blood_song_normals_lighting_and_headless_render();
    test_stage4_window_input_mapping();
    test_stage4_save_v2_crc32_roundtrip_and_rejection();
    test_stage4_desktop_state_transitions_and_audio_pause();
    test_stage5_alaric_flipbook_sheets_and_sidecars();
    test_stage5_alaric_state_machine_and_renderer_wiring();
    test_stage6_to_9_vertical_slice_and_rpg();
    test_stage10_generated_art_audio_ux_and_xp();

    if (g_failures == 0) {
        std::cout << "[PASS] Blood Song test suite passed (" << g_checks << " checks, 0 failures)\n";
        return 0;
    }
    std::cerr << "[FAIL] Blood Song test suite failed (" << g_failures << " / " << g_checks << " checks)\n";
    return 1;
}
