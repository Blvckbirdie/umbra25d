#include "blood_song/Renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace blood_song {

bool BloodSongRenderer::init(const std::string& repo_root) {
    if (!title_font_.load_from_files(repo_root + "/assets/fonts/title_gothic.png", repo_root + "/assets/fonts/title_gothic.json") ||
        !body_font_.load_from_files(repo_root + "/assets/fonts/body_ui.png", repo_root + "/assets/fonts/body_ui.json")) {
        return false;
    }
    if (!ui_atlas_.load_from_files(repo_root + "/assets/ui/ui_atlas.png", repo_root + "/assets/ui/ui_atlas.json") ||
        !p32_atlas_.load_from_files(repo_root + "/assets/ui/ui_p32_atlas.png", repo_root + "/assets/ui/ui_p32_atlas.json") ||
        !p33_atlas_.load_from_files(repo_root + "/assets/ui/ui_p33_atlas.png", repo_root + "/assets/ui/ui_p33_atlas.json")) {
        return false;
    }
    if (auto bg = umbra::art::load_flipbook_atlas_png(repo_root + "/assets/ui/menu_bg_gothic.png"); bg) {
        menu_bg_ = std::move(*bg);
    }
    if (!loc_.load_csv_file(repo_root + "/assets/localization/strings.csv", "pt-BR")) {
        return false;
    }

    ui_.set_fonts(&title_font_, &body_font_);
    ui_.set_ui_atlas(&ui_atlas_);
    ui_.set_p32_atlas(&p32_atlas_);
    ui_.set_p33_atlas(&p33_atlas_);
    if (menu_bg_.valid()) {
        ui_.set_menu_backdrop(&menu_bg_);
    }
    ui_.set_localization(&loc_);
    initialized_ = true;
    return true;
}

void BloodSongRenderer::render_frame(
    const GameWorld& world,
    umbra::rhi::RenderScene25D& scene,
    std::uint32_t fb_w,
    std::uint32_t fb_h,
    bool show_touch_controls) {
    if (!initialized_) return;

    scene.viewport_world_height = 10.0f;
    const auto vp = umbra::ui::UiViewport::compute(fb_w, fb_h);
    touch_pad_.rebuild_layout(vp.logical_w, vp.logical_h);
    umbra::input::SemanticInputState sem{};

    ui_.begin_frame(scene, vp, sem);

    const float time_s = world.elapsed_time_s();
    const float shake_x = (world.screen_shake() > 0.01f) ? (std::sin(time_s * 65.0f) * 14.0f * world.screen_shake()) : 0.0f;
    const float shake_y = (world.screen_shake() > 0.01f) ? (std::cos(time_s * 57.0f) * 10.0f * world.screen_shake()) : 0.0f;

    if (world.mode() == GameMode::TitleMenu) {
        (void)ui_.draw_title_menu();
        ui_.end_frame();
        return;
    }

    const bool is_boss_intro = (world.mode() == GameMode::BossIntro);
    const umbra::math::Vec4 hero_aura{0.90f, 0.18f, 0.24f, 1.0f};
    const umbra::math::Vec4 boss_aura{0.24f, 0.72f, 0.34f, 1.0f}; // Forest Guardian emerald tint

    // 1. 5-Plane Parallax Gothic Cathedral/Forest Stage
    const float cam_px = world.camera_x() * 88.0f + shake_x;
    ui_.draw_parallax_gothic_stage(cam_px, shake_y, time_s, rig_, is_boss_intro ? boss_aura : hero_aura);

    const float ground_y = vp.logical_h * 0.80f;
    const float px_per_m = 98.0f;
    auto world_to_screen_x = [&](float wx) {
        return vp.logical_w * 0.5f + (wx - world.camera_x()) * px_per_m + shake_x;
    };

    // 2. Active Enemies (Stage-1 archetypes + Guardião da Floresta)
    std::vector<std::array<float, 3>> enemy_bars;
    for (const auto& e : world.enemies()) {
        if (!e.alive) continue;
        const float sx = world_to_screen_x(e.x);
        if (sx < -220.0f || sx > vp.logical_w + 220.0f) continue;

        const float scale = e.is_boss ? 540.0f : (e.archetype == EnemyArchetype::Tank ? 310.0f : 250.0f);
        const umbra::ui::HeroId proxy = e.is_boss ? umbra::ui::HeroId::Calenor
            : (e.archetype == EnemyArchetype::Fast ? umbra::ui::HeroId::Morgana
            : (e.archetype == EnemyArchetype::Tank ? umbra::ui::HeroId::Borin : umbra::ui::HeroId::Roderick));
        ui_.draw_hero_actor_25d(proxy, sx, ground_y, e.y, scale, time_s + static_cast<float>(e.uid) * 0.7f,
                                e.telegraph_timer > 0.0f, 0.45f, false, 0.0f, e.facing, e.is_boss ? 7.62f : 7.48f);

        if (!e.is_boss) {
            const float head_y = ground_y - e.y * 92.0f - scale * 0.96f;
            enemy_bars.push_back({sx, head_y, std::clamp(e.hp / std::max(1.0f, e.max_hp), 0.0f, 1.0f)});
        }
    }

    // 3. Player Hero (Alaric von Kreiger) with ground shadow, flame aura, dash ghosts & weapon slash arc
    const auto& p = world.player();
    const float hero_sx = world_to_screen_x(p.x);
    const bool draw_slash = !world.slashes().empty();
    const float slash_p = draw_slash ? std::clamp(world.slashes().back().age_s / std::max(0.001f, world.slashes().back().duration_s), 0.0f, 1.0f) : 0.0f;
    ui_.draw_hero_actor_25d(
        umbra::ui::HeroId::Alaric,
        hero_sx,
        ground_y,
        p.y,
        365.0f,
        time_s,
        draw_slash,
        slash_p,
        p.is_dodging(),
        p.is_dodging() ? 0.92f : 0.0f,
        p.facing,
        7.55f);

    // 4. Painted Blood Wave Projectiles (Slot 3 / Ultimate)
    for (const auto& proj : world.projectiles()) {
        const float px = world_to_screen_x(proj.x);
        const float py = ground_y - proj.y * 92.0f;
        if (p33_atlas_.valid()) {
            umbra::rhi::SpriteDrawCmd cmd{};
            cmd.atlas = &p33_atlas_.atlas;
            cmd.uv_rect = p33_atlas_.uv_slash_ribbon;
            const float world_h = scene.viewport_world_height;
            const float world_w = world_h * (vp.logical_w / vp.logical_h);
            cmd.world_pos = {
                scene.camera_pos.x + (px / vp.logical_w - 0.5f) * world_w,
                scene.camera_pos.y + (0.5f - py / vp.logical_h) * world_h
            };
            cmd.world_size = {(140.0f / vp.logical_w) * world_w, (110.0f / vp.logical_h) * world_h};
            cmd.z_layer = 7.68f;
            cmd.flip_x = (proj.vx < 0.0f);
            cmd.alpha = 0.95f;
            cmd.tint = {1.0f, 0.25f, 0.28f, 0.95f};
            scene.sprites.push_back(cmd);
        }
    }

    // 5. Painted Gothic Threshold Arch at Room Exit
    const float arch_sx = world_to_screen_x(world.room().room_max_x - 0.8f);
    if (arch_sx > -260.0f && arch_sx < vp.logical_w + 320.0f) {
        ui_.draw_painted_threshold_arch(arch_sx, ground_y, 1.05f, world.room().go_visible, time_s, hero_aura, 7.75f);
    }

    // 6. Combat HUD (hidden cleanly during BossIntro cinematic!)
    const EnemyEntity* boss = world.active_boss();
    umbra::ui::SliceHudData hud{};
    hud.hp = p.hp;
    hud.max_hp = p.max_hp;
    hud.aura = p.aura;
    hud.max_aura = p.max_aura;
    hud.combo_count = p.combo_count;
    hud.potions = p.potions;
    hud.slot_cooldown_ratio = world.slot_cooldown_ratios();
    hud.boss_active = (boss != nullptr && !is_boss_intro);
    hud.boss_name_key = "chefe.guardiao_floresta";
    hud.boss_hp = boss ? boss->hp : 0.0f;
    hud.boss_max_hp = boss ? boss->max_hp : 850.0f;
    hud.boss_phase = boss ? boss->boss_phase : 1u;
    hud.hero_aura_color = hero_aura;

    umbra::ui::StageBannerState banner{};
    banner.stage_key = "fase.titulo_1";
    banner.elapsed_sec = 2.1f - world.stage_banner_timer();

    const std::array<std::uint8_t, 3> buffs{{0u, 1u, 2u}};
    ui_.draw_combat_hud_p33(
        hud,
        &touch_pad_,
        show_touch_controls,
        0u,
        p.level,
        world.current_stage_number(),
        world.elapsed_time_s(),
        world.room().room_index,
        world.room().room_total,
        world.room().go_visible,
        is_boss_intro,
        (world.stage_banner_timer() > 0.0f && world.mode() == GameMode::Playing) ? &banner : nullptr,
        enemy_bars,
        world.floating_damages(),
        world.offscreen_threats(),
        buffs,
        time_s,
        cfg_);

    if (world.mode() == GameMode::Paused) {
        (void)ui_.draw_pause_menu(hero_aura);
    } else if (world.mode() == GameMode::Victory) {
        (void)ui_.draw_victory_screen(hero_aura);
    } else if (world.mode() == GameMode::GameOver) {
        (void)ui_.draw_death_screen(hero_aura);
    }

    ui_.end_frame();
}

} // namespace blood_song
