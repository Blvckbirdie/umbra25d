#include "blood_song/Renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace blood_song {

namespace {

void emit_logical_sprite(
    umbra::rhi::RenderScene25D& scene,
    const umbra::ui::UiViewport& vp,
    const umbra::art::FlipbookAtlas* atlas,
    float cx,
    float cy,
    float w,
    float h,
    const umbra::art::UvRect& uv,
    const umbra::math::Vec4& tint,
    float z_layer,
    bool flip_x = false) {
    if (atlas == nullptr || !atlas->valid() || w <= 0.0f || h <= 0.0f) return;
    const float world_h = std::max(scene.viewport_world_height, 0.5f);
    const float world_w = world_h * (vp.logical_w / vp.logical_h);
    umbra::rhi::SpriteDrawCmd cmd{};
    cmd.atlas = atlas;
    cmd.uv_rect = uv;
    cmd.world_pos = {
        scene.camera_pos.x + (cx / vp.logical_w - 0.5f) * world_w,
        scene.camera_pos.y + (0.5f - cy / vp.logical_h) * world_h
    };
    cmd.world_size = {(w / vp.logical_w) * world_w, (h / vp.logical_h) * world_h};
    cmd.pivot = {0.5f, 0.5f};
    cmd.z_layer = z_layer;
    cmd.flip_x = flip_x;
    cmd.alpha = tint.w;
    cmd.tint = tint;
    scene.sprites.push_back(cmd);
}

} // namespace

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
    if (auto e_atlas = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/enemies_atlas.png",
            repo_root + "/games/blood_song/assets/enemies_atlas_normal.png"); e_atlas) {
        enemies_atlas_ = std::move(*e_atlas);
        // Exact packed rects inside 1024x512 enemies_atlas.png
        uv_galho_    = {  8.0f / 1024.0f,  24.0f / 512.0f, 290.0f / 1024.0f, 480.0f / 512.0f};
        uv_sapo_     = {310.0f / 1024.0f, 184.0f / 512.0f, 310.0f / 1024.0f, 320.0f / 512.0f};
        uv_guardiao_ = {626.0f / 1024.0f,   8.0f / 512.0f, 390.0f / 1024.0f, 496.0f / 512.0f};
    }
    if (auto bg = umbra::art::load_flipbook_atlas_png(repo_root + "/assets/ui/menu_bg_gothic.png"); bg) {
        menu_bg_ = std::move(*bg);
    }

    // Load Alaric 12-frame Locomotion & Combat Flipbook Atlases + Normal Maps + 19 Sidecar JSONs
    if (auto loco = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/alaric_locomotion.png",
            repo_root + "/games/blood_song/assets/alaric_locomotion_normal.png"); loco) {
        alaric_locomotion_atlas_ = std::move(*loco);
    } else {
        return false;
    }
    if (auto combat = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/alaric_combat.png",
            repo_root + "/games/blood_song/assets/alaric_combat_normal.png"); combat) {
        alaric_combat_atlas_ = std::move(*combat);
    } else {
        return false;
    }

    static constexpr std::array<std::string_view, 9> kLocomotionMovements{{
        "idle", "run", "jump", "double_jump", "fall", "dash", "dodge", "hurt", "death"
    }};
    static constexpr std::array<std::string_view, 10> kCombatMovements{{
        "n1", "n2", "n3", "atk_forward", "atk_up", "atk_down", "slot1", "slot2", "slot3", "slot4"
    }};
    alaric_clips_.clear();
    for (std::string_view mv : kLocomotionMovements) {
        auto clip = umbra::art::load_flipbook_sidecar_file(
            repo_root + "/games/blood_song/assets/alaric_" + std::string(mv) + ".json",
            alaric_locomotion_atlas_.width,
            alaric_locomotion_atlas_.height);
        if (!clip) return false;
        alaric_clips_.emplace(std::string(mv), std::move(*clip));
    }
    for (std::string_view mv : kCombatMovements) {
        auto clip = umbra::art::load_flipbook_sidecar_file(
            repo_root + "/games/blood_song/assets/alaric_" + std::string(mv) + ".json",
            alaric_combat_atlas_.width,
            alaric_combat_atlas_.height);
        if (!clip) return false;
        alaric_clips_.emplace(std::string(mv), std::move(*clip));
    }
    if (const auto* idle_clip = alaric_clip("idle")) {
        alaric_player_.play(*idle_clip, true);
        active_alaric_clip_name_ = "idle";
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

const umbra::art::FlipbookClip* BloodSongRenderer::alaric_clip(std::string_view movement) const noexcept {
    for (const auto& kv : alaric_clips_) {
        if (kv.first == movement) {
            return &kv.second;
        }
    }
    return nullptr;
}

void BloodSongRenderer::render_frame(
    const GameWorld& world,
    umbra::rhi::RenderScene25D& scene,
    std::uint32_t fb_w,
    std::uint32_t fb_h,
    bool show_touch_controls,
    const umbra::input::SemanticInputState& sem) {
    if (!initialized_) return;

    scene.viewport_world_height = 10.0f;
    const auto vp = umbra::ui::UiViewport::compute(fb_w, fb_h);
    touch_pad_.rebuild_layout(vp.logical_w, vp.logical_h);

    ui_.begin_frame(scene, vp, sem);

    const float time_s = world.elapsed_time_s();
    const float shake_x = (world.screen_shake() > 0.01f) ? (std::sin(time_s * 65.0f) * 14.0f * world.screen_shake()) : 0.0f;
    const float shake_y = (world.screen_shake() > 0.01f) ? (std::cos(time_s * 57.0f) * 10.0f * world.screen_shake()) : 0.0f;

    if (world.mode() == GameMode::TitleMenu) {
        (void)ui_.draw_title_menu();
        ui_.end_frame();
        return;
    }

    if (world.mode() == GameMode::StageSelect) {
        ui_.draw_menu_backdrop(0.32f);
        const umbra::input::LogicalRect safe = vp.safe_bounds();
        const float panel_w = std::min(820.0f, safe.w);
        const float panel_h = std::min(740.0f, safe.h);
        const umbra::input::LogicalRect panel_rect{
            safe.x + (safe.w - panel_w) * 0.5f,
            safe.y + (safe.h - panel_h) * 0.5f,
            panel_w,
            panel_h
        };
        umbra::ui::PanelStyle pstyle{};
        pstyle.tint = {0.09f, 0.08f, 0.13f, 0.96f};
        pstyle.accent_color = {0.90f, 0.18f, 0.24f, 1.0f};
        pstyle.draw_border = true;
        ui_.panel(panel_rect, pstyle, 8.0f);

        umbra::ui::TextStyle title_style{};
        title_style.font = umbra::ui::FontId::TitleGothic;
        title_style.size_px = 48.0f;
        title_style.color = {1.28f, 1.18f, 1.05f, 1.0f};
        title_style.outline_color = {0.02f, 0.01f, 0.03f, 1.0f};
        title_style.outline_px = 2.0f;
        ui_.label(
            {panel_rect.x + panel_rect.w * 0.5f, panel_rect.y + 32.0f},
            "menu.principal.selecionar",
            title_style,
            umbra::ui::TextAlign::Center,
            std::max(0.0f, panel_rect.w - 48.0f),
            9.0f);

        const auto& stages = world.catalog().slice_stages;
        const std::uint32_t unlocked = world.unlocked_stages_mask() | 1u;
        const std::uint32_t cursor = world.stage_select_cursor();
        const float row_h = 52.0f;
        const float row_gap = 6.0f;
        const float start_y = panel_rect.y + 112.0f;
        for (std::size_t i = 0; i < stages.size(); ++i) {
            const std::uint32_t st_num = stages[i].number;
            const bool is_unlocked = (unlocked & (1u << (st_num - 1u))) != 0u;
            const bool is_selected = (st_num == cursor);
            const umbra::input::LogicalRect row_rect{
                panel_rect.x + 48.0f,
                start_y + static_cast<float>(i) * (row_h + row_gap),
                panel_w - 96.0f,
                row_h
            };
            const auto state = !is_unlocked
                ? umbra::ui::ButtonVisualState::Disabled
                : (is_selected ? umbra::ui::ButtonVisualState::Focus : umbra::ui::ButtonVisualState::Normal);
            const std::string row_label = std::to_string(st_num) + ". " + stages[i].display_name;
            (void)ui_.button_ex(row_rect, row_label, state, {0.90f, 0.18f, 0.24f, 1.0f}, true);
        }
        ui_.end_frame();
        return;
    }

    const bool is_boss_intro = (world.mode() == GameMode::BossIntro);
    const umbra::math::Vec4 hero_aura{0.90f, 0.18f, 0.24f, 1.0f};
    const umbra::math::Vec4 biome_light = (world.current_stage_number() >= 10u)
        ? umbra::math::Vec4{0.18f, 0.78f, 0.34f, 1.0f} // Guardião emerald forest glow
        : (world.current_stage_number() >= 4u)
            ? umbra::math::Vec4{0.46f, 0.24f, 0.68f, 1.0f} // Swamp violet mist
            : umbra::math::Vec4{0.26f, 0.56f, 0.38f, 1.0f}; // Forest eerie green

    // 1. 5-Plane Parallax Gothic Forest/Swamp Stage
    const float cam_px = world.camera_x() * 88.0f + shake_x;
    ui_.draw_parallax_gothic_stage(cam_px, shake_y, time_s, rig_, is_boss_intro ? biome_light : biome_light);

    const float ground_y = vp.logical_h * 0.80f;
    const float px_per_m = 98.0f;
    auto world_to_screen_x = [&](float wx) {
        return vp.logical_w * 0.5f + (wx - world.camera_x()) * px_per_m + shake_x;
    };
    const float world_w = scene.viewport_world_height * (vp.logical_w / vp.logical_h);
    const float ground_world_y = scene.camera_pos.y + (0.5f - ground_y / vp.logical_h) * scene.viewport_world_height;

    // 1b. Populate 2.5D Scene Lighting (Directional Moonlight + Point Lights + Ground Platform)
    scene.time_sec = time_s;
    scene.sun.dir = umbra::math::normalize(umbra::math::Vec3{-0.42f, -0.74f, -0.52f});
    scene.sun.color = {biome_light.x * 0.45f + 0.45f, biome_light.y * 0.45f + 0.50f, biome_light.z * 0.45f + 0.62f};
    scene.sun.intensity = is_boss_intro ? 1.35f : 1.15f;

    scene.platforms.clear();
    umbra::rhi::PlatformDrawCmd floor_plat{};
    floor_plat.bounds = {
        scene.camera_pos.x - world_w * 0.65f,
        ground_world_y - 0.85f,
        scene.camera_pos.x + world_w * 0.65f,
        ground_world_y
    };
    floor_plat.one_way = false;
    scene.platforms.push_back(floor_plat);

    scene.lights.clear();
    const auto& player_ref = world.player();
    const float hero_wx = scene.camera_pos.x + ((world_to_screen_x(player_ref.x) / vp.logical_w) - 0.5f) * world_w;
    scene.lights.push_back(umbra::rhi::PointLight25D{
        {hero_wx, ground_world_y + player_ref.y + 1.2f, 2.5f},
        {hero_aura.x, hero_aura.y, hero_aura.z},
        1.75f,
        5.5f
    });
    scene.lights.push_back(umbra::rhi::PointLight25D{
        {scene.camera_pos.x, ground_world_y + 2.6f, 3.0f},
        {biome_light.x, biome_light.y, biome_light.z},
        1.25f,
        9.0f
    });
    for (const auto& e : world.enemies()) {
        if (!e.alive || scene.lights.size() >= 8u) break;
        if (!e.is_boss && e.telegraph_timer <= 0.0f) continue;
        const float ex = scene.camera_pos.x + ((world_to_screen_x(e.x) / vp.logical_w) - 0.5f) * world_w;
        const umbra::math::Vec3 lcol = e.is_boss
            ? ((e.boss_phase >= 3u) ? umbra::math::Vec3{0.96f, 0.25f, 0.20f} : umbra::math::Vec3{0.22f, 0.92f, 0.45f})
            : umbra::math::Vec3{0.95f, 0.35f, 0.28f};
        scene.lights.push_back(umbra::rhi::PointLight25D{
            {ex, ground_world_y + e.y + 1.4f, 2.5f},
            lcol,
            e.is_boss ? 2.10f : 1.40f,
            e.is_boss ? 6.5f : 4.2f
        });
    }

    // 2. Active Enemies & Guardião da Floresta (REAL DEDICATED SPRITES from enemies_atlas.png!)
    std::vector<std::array<float, 3>> enemy_bars;
    for (const auto& e : world.enemies()) {
        if (!e.alive) continue;
        const float sx = world_to_screen_x(e.x);
        if (sx < -260.0f || sx > vp.logical_w + 260.0f) continue;

        const bool has_dedicated = enemies_atlas_.valid() &&
            (e.spec_id == "galho_vivo" || e.spec_id == "sapo_gigante_venenoso" || e.spec_id == "guardiao_da_floresta");

        const float draw_h = e.is_boss ? 480.0f : (e.spec_id == "sapo_gigante_venenoso" ? 195.0f : (e.archetype == EnemyArchetype::Tank ? 290.0f : 265.0f));
        const float draw_w = e.is_boss ? 380.0f : (e.spec_id == "sapo_gigante_venenoso" ? 190.0f : draw_h * 0.62f);

        if (has_dedicated) {
            const umbra::art::UvRect uv = e.is_boss ? uv_guardiao_
                : (e.spec_id == "sapo_gigante_venenoso" ? uv_sapo_ : uv_galho_);
            const float lift = e.y * 92.0f;
            const float breath = std::sin(time_s * 3.1f + static_cast<float>(e.uid)) * 4.5f;
            const float sh_sc = std::max(0.32f, 1.0f / (1.0f + e.y * 0.42f));

            // Dynamic grounded contact shadow
            emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                sx, ground_y + 4.0f, draw_w * 0.85f * sh_sc, 42.0f * sh_sc,
                                p33_atlas_.uv_ground_shadow, {1.0f, 1.0f, 1.0f, 0.80f * sh_sc}, 7.36f);

            // Boss emerald rune aura behind Guardião da Floresta
            if (e.is_boss) {
                const umbra::math::Vec4 ba = (e.boss_phase >= 3u)
                    ? umbra::math::Vec4{0.92f, 0.24f, 0.18f, 0.72f}
                    : umbra::math::Vec4{0.18f, 0.88f, 0.42f, 0.62f};
                emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                    sx, ground_y - draw_h * 0.50f, draw_w * 1.35f, draw_h * 1.25f,
                                    p33_atlas_.uv_aura_flame, ba, 7.42f);
            }

            // Sprite tint: crisp white normally, crimson flash on telegraph, bright warm flash on hurt
            const umbra::math::Vec4 tint = (e.hurt_timer > 0.0f)
                ? umbra::math::Vec4{1.65f, 1.45f, 1.35f, 1.0f}
                : (e.telegraph_timer > 0.0f)
                    ? umbra::math::Vec4{1.45f, 0.52f, 0.48f, 1.0f}
                    : umbra::math::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
            // Art faces LEFT natively, so flip when facing right
            emit_logical_sprite(scene, vp, &enemies_atlas_,
                                sx, ground_y - draw_h * 0.5f - lift + breath,
                                draw_w, draw_h, uv, tint, e.is_boss ? 7.62f : 7.48f, e.facing > 0.0f);
        } else {
            const umbra::ui::HeroId proxy = (e.archetype == EnemyArchetype::Fast) ? umbra::ui::HeroId::Morgana
                : (e.archetype == EnemyArchetype::Tank ? umbra::ui::HeroId::Borin : umbra::ui::HeroId::Roderick);
            ui_.draw_hero_actor_25d(proxy, sx, ground_y, e.y, 250.0f, time_s + static_cast<float>(e.uid) * 0.7f,
                                    e.telegraph_timer > 0.0f, 0.45f, false, 0.0f, e.facing, 7.48f);
        }

        if (!e.is_boss) {
            const float head_y = ground_y - e.y * 92.0f - draw_h * 0.98f;
            enemy_bars.push_back({sx, head_y, std::clamp(e.hp / std::max(1.0f, e.max_hp), 0.0f, 1.0f)});
        }
    }

    // 3. Player Hero (Alaric von Kreiger) via 12-Frame Flipbook + 2.5D Normal Map + Elliptical Contact Shadow
    const auto& p = world.player();
    const float hero_sx = world_to_screen_x(p.x);
    const std::string_view desired_clip_name = world.desired_alaric_clip();
    const umbra::art::FlipbookClip* desired_clip = alaric_clip(desired_clip_name);
    if (desired_clip == nullptr) {
        desired_clip = alaric_clip("idle");
    }

    if (desired_clip != nullptr) {
        const std::uint64_t nonce = world.alaric_action_nonce();
        const std::uint64_t sim_tick = world.sim_tick_count();
        if (desired_clip_name != active_alaric_clip_name_ || nonce != last_alaric_nonce_ || alaric_player_.clip() == nullptr) {
            alaric_player_.play(*desired_clip, true);
            active_alaric_clip_name_ = std::string(desired_clip_name);
            last_alaric_nonce_ = nonce;
            last_alaric_sim_tick_ = sim_tick;
        } else {
            if (sim_tick < last_alaric_sim_tick_) {
                last_alaric_sim_tick_ = sim_tick;
            }
            const std::uint64_t delta_ticks = std::min<std::uint64_t>(sim_tick - last_alaric_sim_tick_, 1200u);
            for (std::uint64_t t = 0u; t < delta_ticks; ++t) {
                alaric_player_.tick();
            }
            last_alaric_sim_tick_ = sim_tick;
        }

        const bool is_locomotion =
            desired_clip_name == "idle" || desired_clip_name == "run" || desired_clip_name == "jump" ||
            desired_clip_name == "double_jump" || desired_clip_name == "fall" || desired_clip_name == "dash" ||
            desired_clip_name == "dodge" || desired_clip_name == "hurt" || desired_clip_name == "death";
        const umbra::art::FlipbookAtlas* active_atlas = is_locomotion
            ? &alaric_locomotion_atlas_
            : &alaric_combat_atlas_;

        const float draw_h = 365.0f;
        const float draw_w = draw_h * (static_cast<float>(desired_clip->canvas_width) /
                                       static_cast<float>(std::max<std::uint32_t>(1u, desired_clip->canvas_height)));
        const float world_h = std::max(scene.viewport_world_height, 0.5f);
        const float lift_world = (p.y * 92.0f / vp.logical_h) * world_h;
        const umbra::math::Vec2 hero_world_size{(draw_w / vp.logical_w) * world_w, (draw_h / vp.logical_h) * world_h};
        const umbra::art::UvRect frame_uv = alaric_player_.current_frame().uv;

        // Dash / Dodge crimson afterimages using active FlipbookFrame UV
        if (p.is_dodging()) {
            for (int g = 1; g <= 2; ++g) {
                umbra::rhi::SpriteDrawCmd ghost{};
                ghost.atlas = active_atlas;
                ghost.uv_rect = frame_uv;
                ghost.world_pos = {hero_wx - p.facing * (0.35f * static_cast<float>(g)), ground_world_y + lift_world};
                ghost.world_size = hero_world_size;
                ghost.pivot = desired_clip->pivot;
                ghost.z_layer = 1.95f - 0.02f * static_cast<float>(g);
                ghost.flip_x = (p.facing < 0.0f);
                ghost.is_ghost = true;
                ghost.ghost_tint = {0.90f, 0.18f, 0.24f};
                ghost.alpha = (g == 1) ? 0.45f : 0.24f;
                ghost.tint = {1.0f, 0.35f, 0.40f, ghost.alpha};
                scene.sprites.push_back(ghost);
            }
        }

        // Main Alaric SpriteDrawCmd (z_layer = 2.0f < 7.0f -> Pass 2b vk_sprite25d normal-mapped lighting + rim light + contact shadow)
        umbra::rhi::SpriteDrawCmd hero_cmd{};
        hero_cmd.atlas = active_atlas;
        hero_cmd.uv_rect = frame_uv;
        hero_cmd.world_pos = {hero_wx, ground_world_y + lift_world};
        hero_cmd.world_size = hero_world_size;
        hero_cmd.pivot = desired_clip->pivot;
        hero_cmd.z_layer = 2.0f;
        hero_cmd.flip_x = (p.facing < 0.0f);
        hero_cmd.alpha = 1.0f;
        hero_cmd.tint = {1.0f, 1.0f, 1.0f, 1.0f};
        hero_cmd.material = umbra::art::Material25D::shadow_hunter_default();
        hero_cmd.material.hit_flash = (p.hurt_flash_ticks > 0u) ? 0.65f : 0.0f;
        hero_cmd.material.rim_intensity = 1.15f;
        hero_cmd.material.normal_strength = 1.0f;
        scene.sprites.push_back(hero_cmd);
    }

    if (!world.slashes().empty()) {
        const float slash_p = std::clamp(world.slashes().back().age_s / std::max(0.001f, world.slashes().back().duration_s), 0.0f, 1.0f);
        const float sa = (1.0f - slash_p) * 0.90f;
        emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                            hero_sx + p.facing * 92.0f,
                            ground_y - p.y * 92.0f - 175.0f,
                            185.0f, 130.0f,
                            p33_atlas_.uv_slash_ribbon,
                            {1.35f, 0.28f, 0.34f, sa},
                            2.15f,
                            p.facing < 0.0f);
    }

    // 4. Painted Projectiles (Player blood wave = crimson; Enemy poison/root = toxic emerald-violet!)
    for (const auto& proj : world.projectiles()) {
        const float px = world_to_screen_x(proj.x);
        const float py = ground_y - proj.y * 92.0f;
        const umbra::math::Vec4 p_tint = proj.from_player
            ? umbra::math::Vec4{1.25f, 0.28f, 0.30f, 0.96f}
            : umbra::math::Vec4{0.42f, 1.28f, 0.38f, 0.96f};
        emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                            px, py, proj.from_player ? 148.0f : 96.0f, proj.from_player ? 112.0f : 72.0f,
                            p33_atlas_.uv_slash_ribbon, p_tint, 7.68f, proj.vx < 0.0f);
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
        (world.stage_banner_timer() > 0.0f && world.mode() == GameMode::Playing && world.current_stage_number() == 1u) ? &banner : nullptr,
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
