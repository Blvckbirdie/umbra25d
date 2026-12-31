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
        // Exact packed rects inside 2048x1024 enemies_atlas.png (top row: 3 original, bottom row: 5 bespoke Stage-6)
        constexpr float kAw = 2048.0f;
        constexpr float kAh = 1024.0f;
        uv_galho_    = {   8.0f / kAw,  24.0f / kAh, 290.0f / kAw, 480.0f / kAh};
        uv_sapo_     = { 310.0f / kAw, 184.0f / kAh, 310.0f / kAw, 320.0f / kAh};
        uv_guardiao_ = { 626.0f / kAw,   8.0f / kAh, 390.0f / kAw, 496.0f / kAh};
        uv_nevoa_    = {  35.0f / kAw, 643.0f / kAh, 338.0f / kAw, 373.0f / kAh};
        uv_raiz_     = { 440.0f / kAw, 624.0f / kAh, 346.0f / kAw, 392.0f / kAh};
        uv_inseto_   = { 844.0f / kAw, 686.0f / kAh, 357.0f / kAw, 330.0f / kAh};
        uv_espirito_ = {1299.0f / kAw, 626.0f / kAh, 265.0f / kAw, 390.0f / kAh};
        uv_cascudo_  = {1648.0f / kAw, 668.0f / kAh, 385.0f / kAw, 348.0f / kAh};
    }
    if (auto h_atlas = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/heroes_party_atlas.png",
            repo_root + "/games/blood_song/assets/heroes_party_atlas_normal.png"); h_atlas) {
        heroes_party_atlas_ = std::move(*h_atlas);
        constexpr float kHw = 1024.0f;
        constexpr float kHh = 512.0f;
        uv_party_heroes_[0] = {  8.0f / kHw,  20.0f / kHh, 240.0f / kHw, 484.0f / kHh}; // roderick
        uv_party_heroes_[1] = {264.0f / kHw, 191.0f / kHh, 240.0f / kHw, 313.0f / kHh}; // borin
        uv_party_heroes_[2] = {520.0f / kHw,  27.0f / kHh, 240.0f / kHw, 477.0f / kHh}; // morgana (no hat)
        uv_party_heroes_[3] = {776.0f / kHw,  65.0f / kHh, 240.0f / kHw, 439.0f / kHh}; // calenor
    }
    for (std::size_t i = 0u; i < forest_swamp_layers_.size(); ++i) {
        const std::string p = repo_root + "/games/blood_song/assets/biome_forest_layer" + std::to_string(i) + ".png";
        if (auto lay = umbra::art::load_flipbook_atlas_png(p); lay) {
            forest_swamp_layers_[i] = std::move(*lay);
        }
    }
    if (auto bg = umbra::art::load_flipbook_atlas_png(repo_root + "/assets/ui/menu_bg_gothic.png"); bg) {
        menu_bg_ = std::move(*bg);
    }
    if (auto tk = umbra::art::load_flipbook_atlas_png(repo_root + "/games/blood_song/assets/blood_song_title_keyart.png"); tk) {
        title_keyart_ = std::move(*tk);
    }
    if (auto ca = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/blood_song_crypt_arena.png",
            repo_root + "/games/blood_song/assets/blood_song_crypt_arena_normal.png"); ca) {
        crypt_arena_ = std::move(*ca);
    }
    if (auto fa = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/blood_song_forest_arena.png",
            repo_root + "/games/blood_song/assets/blood_song_forest_arena_normal.png"); fa) {
        forest_arena_ = std::move(*fa);
    }
    if (auto vx = umbra::art::load_flipbook_atlas_png(repo_root + "/games/blood_song/assets/blood_song_vfx_sheet.png"); vx) {
        vfx_sheet_ = std::move(*vx);
    }
    if (auto ap = umbra::art::load_flipbook_atlas_png(
            repo_root + "/games/blood_song/assets/alaric_painted_atlas.png",
            repo_root + "/games/blood_song/assets/alaric_painted_atlas_normal.png"); ap) {
        alaric_painted_atlas_ = std::move(*ap);
        constexpr float kPw = 2048.0f;
        constexpr float kPh = 1024.0f;
        // Row 0: bare cold steel (idle, run, dash) + reserved skill_jump
        uv_alaric_idle_     = {  43.0f / kPw,  14.0f / kPh, 425.0f / kPw, 492.0f / kPh};
        uv_alaric_run_      = { 551.0f / kPw,  14.0f / kPh, 433.0f / kPw, 492.0f / kPh};
        uv_alaric_dash_     = {1036.0f / kPw, 117.0f / kPh, 488.0f / kPw, 389.0f / kPh};
        uv_alaric_jump_     = {1592.0f / kPw,  14.0f / kPh, 399.0f / kPw, 492.0f / kPh}; // skill_jump
        // Row 1: blazing fiery sword (ONLY used during Slot1-Slot4 active skills!)
        uv_alaric_attack_   = {  12.0f / kPw, 641.0f / kPh, 488.0f / kPw, 377.0f / kPh}; // skill_attack
        uv_alaric_slash_up_ = { 524.0f / kPw, 527.0f / kPh, 488.0f / kPw, 491.0f / kPh}; // skill_slash_up
        uv_alaric_slam_     = {1036.0f / kPw, 627.0f / kPh, 488.0f / kPw, 391.0f / kPh}; // skill_slam
        uv_alaric_hurt_     = {1548.0f / kPw, 629.0f / kPh, 488.0f / kPw, 389.0f / kPh}; // skill_dash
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
    (void)debris_world_.init(0.0f, 0.0f, 18.0f);
    (void)arena_nav_.bake_arena(0.0f, 18.0f, 2.5f);
    (void)effekseer_vfx_.init(2048);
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
        if (title_keyart_.valid()) {
            ui_.set_menu_backdrop(&title_keyart_);
        }
        (void)ui_.draw_title_menu();
        if (menu_bg_.valid()) {
            ui_.set_menu_backdrop(&menu_bg_);
        }
        ui_.end_frame();
        return;
    }
    if (menu_bg_.valid()) {
        ui_.set_menu_backdrop(&menu_bg_);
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
    const auto& hero_spec = world.active_hero_spec();
    const umbra::math::Vec4 hero_aura{
        hero_spec.aura_rgba[0], hero_spec.aura_rgba[1], hero_spec.aura_rgba[2], hero_spec.aura_rgba[3]
    };
    const bool is_boss_stage = (world.current_stage_number() >= 10u);
    const umbra::math::Vec4 biome_light = is_boss_stage
        ? umbra::math::Vec4{0.18f, 0.78f, 0.34f, 1.0f} // Guardião emerald forest glow
        : (world.current_stage_number() >= 4u)
            ? umbra::math::Vec4{0.46f, 0.24f, 0.68f, 1.0f} // Swamp violet mist
            : umbra::math::Vec4{0.26f, 0.56f, 0.38f, 1.0f}; // Forest eerie green

    // 1. Forest/Swamp 6-Layer Seamless Parallax Stage (Phase 1-9 mist vs Phase 10 emerald boss fog)
    scene.biome = umbra::rhi::BiomeKind::ForestSwamp;
    scene.fog_tint = is_boss_stage
        ? umbra::math::Vec3{0.06f, 0.16f, 0.09f}
        : umbra::math::Vec3{0.07f, 0.11f, 0.14f};
    // Configure integrated 18-feature PBR / atmosphere / reflection / motion-blur / grading pipeline
    scene.effects.gpu_particles_enabled = true;
    scene.effects.ambient_particles_enabled = true;
    scene.effects.atmosphere_density = is_boss_stage ? 1.20f : 0.95f;
    scene.effects.volumetric_fog_density = is_boss_stage ? 1.05f : 0.80f;
    scene.effects.volumetric_light_intensity = is_boss_intro ? 1.35f : 0.90f;
    scene.effects.light_scattering_strength = 0.85f;
    scene.effects.hdri_intensity = 1.05f;
    scene.effects.soft_shadow_radius = 1.15f;
    scene.effects.planar_reflection_strength = is_boss_stage ? 0.24f : 0.20f;
    scene.effects.reflection_line_v = 0.81f;
    const float dash_blur = world.player().is_dodging() ? 0.28f : 0.0f;
    scene.effects.motion_velocity = {world.player().facing * (world.player().is_dodging() ? 0.016f : 0.002f), 0.0f};
    scene.effects.motion_blur_strength = std::max(dash_blur, (world.screen_shake() > 0.25f) ? 0.16f : 0.0f);
    scene.effects.exposure = 1.08f;
    scene.effects.bloom_strength = is_boss_stage ? 0.78f : 0.68f;
    scene.effects.contrast = is_boss_stage ? 1.09f : 1.05f;
    scene.effects.saturation = is_boss_stage ? 1.12f : 1.04f;
    scene.effects.temperature = is_boss_stage ? -0.10f : -0.04f;
    scene.effects.vignette_strength = is_boss_intro ? 0.48f : 0.34f;
    scene.effects.screen_scatter = 0.35f;
    scene.effects.chromatic_aberration = (world.screen_shake() > 0.35f) ? 0.20f : 0.04f;
    for (std::size_t i = 0u; i < forest_swamp_layers_.size(); ++i) {
        scene.parallax_layers[i] = forest_swamp_layers_[i].valid() ? &forest_swamp_layers_[i] : nullptr;
    }
    const bool has_painted_arena = (is_boss_stage && crypt_arena_.valid()) || (!is_boss_stage && forest_arena_.valid());
    if (!has_painted_arena) {
        const std::size_t stage_sprites_begin = scene.sprites.size();
        const float cam_px = world.camera_x() * 88.0f + shake_x;
        ui_.draw_parallax_gothic_stage(cam_px, shake_y, time_s, rig_, biome_light);
        // Keep stage backdrop behind lit hero sprites (PASS 3 z_layer < 7.0f) while preserving layer order.
        for (std::size_t i = stage_sprites_begin; i < scene.sprites.size(); ++i) {
            if (scene.sprites[i].z_layer >= 7.0f && scene.sprites[i].z_layer < 7.30f) {
                scene.sprites[i].z_layer -= 7.0f;
                scene.sprites[i].material.normal_strength = 0.0f;
            }
        }
    } else if (is_boss_stage && crypt_arena_.valid()) {
        const EnemyEntity* b_ref = world.active_boss();
        const bool enraged = (b_ref != nullptr && b_ref->boss_phase >= 3u);
        const umbra::math::Vec4 arena_tint = enraged
            ? umbra::math::Vec4{1.05f, 0.80f, 0.82f, 1.0f}
            : umbra::math::Vec4{0.94f, 0.98f, 0.95f, 1.0f};
        const float pan_x = std::clamp((world.camera_x() - 9.0f) * -14.0f, -96.0f, 96.0f) + shake_x * 0.35f;
        emit_logical_sprite(scene, vp, &crypt_arena_,
                            vp.logical_w * 0.5f + pan_x,
                            vp.logical_h * 0.5f + shake_y * 0.25f,
                            vp.logical_w * 1.14f,
                            vp.logical_h * 1.06f,
                            {0.0f, 0.0f, 1.0f, 1.0f},
                            arena_tint,
                            0.35f);
    } else if (forest_arena_.valid()) {
        const bool is_swamp = (world.current_stage_number() >= 4u);
        const umbra::math::Vec4 arena_tint = is_swamp
            ? umbra::math::Vec4{0.86f, 0.78f, 1.02f, 1.0f}
            : umbra::math::Vec4{0.96f, 1.00f, 0.97f, 1.0f};
        const float pan_x = std::clamp((world.camera_x() - 9.0f) * -16.0f, -104.0f, 104.0f) + shake_x * 0.35f;
        emit_logical_sprite(scene, vp, &forest_arena_,
                            vp.logical_w * 0.5f + pan_x,
                            vp.logical_h * 0.5f + shake_y * 0.25f,
                            vp.logical_w * 1.16f,
                            vp.logical_h * 1.06f,
                            {0.0f, 0.0f, 1.0f, 1.0f},
                            arena_tint,
                            0.35f);
    }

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
    const bool hero_skill_fire = player_ref.is_attacking() && (
        player_ref.active_attack == AttackKind::Slot1CorteGiratorio ||
        player_ref.active_attack == AttackKind::Slot2InvestidaAprimorada ||
        player_ref.active_attack == AttackKind::Slot3ProjetilVermelho ||
        player_ref.active_attack == AttackKind::Slot4Ultimate);
    const float hero_wx = scene.camera_pos.x + ((world_to_screen_x(player_ref.x) / vp.logical_w) - 0.5f) * world_w;
    scene.lights.push_back(umbra::rhi::PointLight25D{
        {hero_wx, ground_world_y + player_ref.y + 1.2f, 2.5f},
        hero_skill_fire
            ? umbra::math::Vec3{1.0f, 0.36f, 0.16f}
            : (world.selected_hero_id() == 0u
                ? umbra::math::Vec3{0.70f, 0.78f, 0.96f}
                : umbra::math::Vec3{hero_aura.x, hero_aura.y, hero_aura.z}),
        hero_skill_fire ? 2.15f : 0.95f,
        hero_skill_fire ? 6.2f : 4.8f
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

    // 1c. Wire SlashRibbonTrail & SparkParticlePool (cap <= 40 sparks/hit) into RenderScene25D
    if (!world.slashes().empty()) {
        const auto& sl = world.slashes().back();
        const float bx = hero_wx + sl.facing * 0.45f;
        const float by = ground_world_y + sl.y * 0.55f;
        slash_ribbon_.emit({bx, by - 0.35f}, {bx + sl.facing * 1.1f * sl.scale, by + 0.55f}, 0.18f);
    }
    slash_ribbon_.update(1.0f / 60.0f);
    scene.slash_points = slash_ribbon_.active_points();

    if (world.total_hits_landed() > last_hits_seen_) {
        const std::uint32_t new_hits = std::min<std::uint32_t>(world.total_hits_landed() - last_hits_seen_, 2u);
        umbra::core::Pcg32 rng{static_cast<uint64_t>(world.sim_tick_count() + 1337u)};
        const std::uint32_t burst = std::min<std::uint32_t>(kMaxSparksPerHit, 18u * new_hits);
        spark_pool_.emit_burst({hero_wx + player_ref.facing * 1.1f, ground_world_y + player_ref.y + 0.9f},
                               {player_ref.facing, 0.3f}, burst, {3.0f, 1.3f, 0.4f}, rng);
        last_hits_seen_ = world.total_hits_landed();
    } else if (world.total_hits_landed() < last_hits_seen_) {
        last_hits_seen_ = world.total_hits_landed();
    }
    spark_pool_.update(1.0f / 60.0f, -18.0f, ground_world_y);
    scene.sparks.clear();
    const auto px_s = spark_pool_.pos_x();
    const auto py_s = spark_pool_.pos_y();
    const auto pvx_s = spark_pool_.prev_x();
    const auto pvy_s = spark_pool_.prev_y();
    const auto cr_s = spark_pool_.color_r();
    const auto cg_s = spark_pool_.color_g();
    const auto cb_s = spark_pool_.color_b();
    const auto rad_s = spark_pool_.radius();
    for (std::uint32_t i = 0u; i < spark_pool_.active_count(); ++i) {
        scene.sparks.push_back({{px_s[i], py_s[i]}, {pvx_s[i], pvy_s[i]}, {cr_s[i], cg_s[i], cb_s[i]}, rad_s[i], 0.95f});
    }

    // 1d. Secondary physics debris (Jolt Physics when enabled), arena NavMesh (Recast/Detour), & Effekseer skill hook
    if (last_debris_stage_ != world.current_stage_number() || last_debris_room_ != world.room().room_index) {
        (void)debris_world_.reset(0.0f, world.room().room_min_x, world.room().room_max_x);
        (void)arena_nav_.bake_arena(world.room().room_min_x, world.room().room_max_x, 2.5f);
        last_debris_stage_ = world.current_stage_number();
        last_debris_room_ = world.room().room_index;
        last_kills_seen_ = world.kills_total();
    }
    if (world.kills_total() > last_kills_seen_) {
        const float origin_x = player_ref.x + player_ref.facing * 1.4f;
        for (int k = 0; k < 6; ++k) {
            const float ang_vx = (static_cast<float>(k) - 2.5f) * 2.1f + player_ref.facing * 1.4f;
            const float vy = 4.5f + static_cast<float>(k % 3) * 1.8f;
            debris_world_.spawn_debris(
                {origin_x, 0.7f + 0.15f * static_cast<float>(k % 2)},
                {ang_vx, vy},
                0.08f + 0.02f * static_cast<float>(k % 3),
                1.8f,
                static_cast<std::uint8_t>(k % 3));
        }
        debris_world_.apply_shockwave({origin_x, 0.25f}, 3.6f, 6.0f);
        last_kills_seen_ = world.kills_total();
    } else if (world.kills_total() < last_kills_seen_) {
        last_kills_seen_ = world.kills_total();
    }
    if (hero_skill_fire) {
        (void)effekseer_vfx_.notify_skill_trigger(static_cast<std::uint8_t>(player_ref.active_attack), {player_ref.x, player_ref.y});
        debris_world_.apply_shockwave({player_ref.x + player_ref.facing * 0.8f, 0.15f}, 4.2f, 5.2f);
    }
    debris_world_.step(1.0f / 60.0f);
    effekseer_vfx_.step(1.0f / 60.0f);

    if (p33_atlas_.atlas.valid()) {
        for (const auto& d : debris_world_.debris()) {
            const float fade = std::clamp(1.0f - d.life_sec / std::max(0.05f, d.max_life_sec), 0.0f, 1.0f);
            const float dsx = world_to_screen_x(d.pos.x);
            const float dsy = ground_y - d.pos.y * 92.0f;
            const float sz = d.half_extent * 185.0f;
            const umbra::math::Vec4 dcol = (d.kind == 0u)
                ? umbra::math::Vec4{0.62f, 0.64f, 0.72f, 0.90f * fade}
                : ((d.kind == 1u)
                    ? umbra::math::Vec4{0.48f, 0.34f, 0.22f, 0.90f * fade}
                    : umbra::math::Vec4{1.25f, 0.62f, 0.28f, 0.95f * fade});
            umbra::rhi::SpriteDrawCmd dcmd{};
            dcmd.atlas = &p33_atlas_.atlas;
            dcmd.uv_rect = p33_atlas_.uv_slash_ribbon;
            dcmd.world_pos = {
                scene.camera_pos.x + (dsx / vp.logical_w - 0.5f) * world_w,
                scene.camera_pos.y + (0.5f - dsy / vp.logical_h) * scene.viewport_world_height
            };
            dcmd.world_size = {(sz / vp.logical_w) * world_w, (sz * 0.62f / vp.logical_h) * scene.viewport_world_height};
            dcmd.pivot = {0.5f, 0.5f};
            dcmd.rotation_rad = d.rotation_rad;
            dcmd.z_layer = 2.08f;
            dcmd.alpha = dcol.w;
            dcmd.tint = dcol;
            scene.sprites.push_back(dcmd);
        }
    }

    // 2. ALL 7 Stage-1 Enemies + Guardião da Floresta (100% bespoke dedicated UVs, zero proxy fallback!)
    const bool blood_hidden = (world.blood_accessibility() == 2u); // 2 = Desligado
    std::vector<std::array<float, 3>> enemy_bars;
    for (const auto& e : world.enemies()) {
        if (!e.alive) continue;
        const float sx = world_to_screen_x(e.x);
        if (sx < -260.0f || sx > vp.logical_w + 260.0f) continue;

        auto pick_enemy_uv = [&]() noexcept -> umbra::art::UvRect {
            if (e.is_boss || e.spec_id == "guardiao_da_floresta") return uv_guardiao_;
            if (e.spec_id == "sapo_gigante_venenoso") return uv_sapo_;
            if (e.spec_id == "nevoa_espectral") return uv_nevoa_;
            if (e.spec_id == "raiz_subterranea") return uv_raiz_;
            if (e.spec_id == "inseto_carne") return uv_inseto_;
            if (e.spec_id == "espirito_da_arvore_morta") return uv_espirito_;
            if (e.spec_id == "cascudo_apodrecido") return uv_cascudo_;
            return uv_galho_;
        };

        const float draw_h = e.is_boss ? 480.0f : (e.spec_id == "sapo_gigante_venenoso" ? 195.0f : (e.archetype == EnemyArchetype::Tank ? 290.0f : 265.0f));
        const float draw_w = e.is_boss ? 380.0f : (e.spec_id == "sapo_gigante_venenoso" ? 190.0f : draw_h * 0.72f);

        if (enemies_atlas_.valid()) {
            const umbra::art::UvRect uv = pick_enemy_uv();
            const float lift = e.y * 92.0f;
            const float breath = std::sin(time_s * 3.1f + static_cast<float>(e.uid)) * 4.5f;
            const float sh_sc = std::max(0.32f, 1.0f / (1.0f + e.y * 0.42f));

            emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                sx, ground_y + 4.0f, draw_w * 0.85f * sh_sc, 42.0f * sh_sc,
                                p33_atlas_.uv_ground_shadow, {1.0f, 1.0f, 1.0f, 0.80f * sh_sc}, 7.36f);

            if (e.is_boss) {
                const umbra::math::Vec4 ba = (e.boss_phase >= 3u)
                    ? umbra::math::Vec4{0.92f, 0.24f, 0.18f, 0.72f}
                    : umbra::math::Vec4{0.18f, 0.88f, 0.42f, 0.62f};
                if (vfx_sheet_.valid()) {
                    const float pulse = 0.92f + 0.08f * std::sin(time_s * 4.5f);
                    emit_logical_sprite(scene, vp, &vfx_sheet_,
                                        sx, ground_y - 10.0f, draw_w * 1.40f * pulse, 125.0f * pulse,
                                        uv_vfx_rune_, ba, 7.43f);
                }
                emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                    sx, ground_y - draw_h * 0.50f, draw_w * 1.35f, draw_h * 1.25f,
                                    p33_atlas_.uv_aura_flame, ba, 7.42f);
            }

            const umbra::math::Vec4 tint = (e.hurt_timer > 0.0f)
                ? umbra::math::Vec4{1.65f, 1.45f, 1.35f, 1.0f}
                : (e.telegraph_timer > 0.0f)
                    ? umbra::math::Vec4{1.45f, 0.52f, 0.48f, 1.0f}
                    : umbra::math::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
            emit_logical_sprite(scene, vp, &enemies_atlas_,
                                sx, ground_y - draw_h * 0.5f - lift + breath,
                                draw_w, draw_h, uv, tint, e.is_boss ? 7.62f : 7.48f, e.facing > 0.0f);

            // Boss 65%/35% permanent wound overlays (<= 12% visual coverage cap, hidden in Desligado mode!)
            if (e.is_boss && !blood_hidden) {
                const float wound_alpha = (world.blood_accessibility() == 1u) ? 0.42f : 0.78f; // Reduzido vs Completo
                if (e.wound_65_visible) {
                    emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                        sx - 34.0f, ground_y - draw_h * 0.56f, draw_w * 0.22f, draw_h * 0.14f,
                                        p33_atlas_.uv_slash_ribbon, {0.65f, 0.06f, 0.08f, wound_alpha}, 7.66f);
                }
                if (e.wound_35_visible) {
                    emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                        sx + 28.0f, ground_y - draw_h * 0.42f, draw_w * 0.24f, draw_h * 0.16f,
                                        p33_atlas_.uv_slash_ribbon, {0.72f, 0.04f, 0.06f, wound_alpha}, 7.67f);
                }
            }
        }

        if (!e.is_boss) {
            const float head_y = ground_y - e.y * 92.0f - draw_h * 0.98f;
            enemy_bars.push_back({sx, head_y, std::clamp(e.hp / std::max(1.0f, e.max_hp), 0.0f, 1.0f)});
        }
    }

    // 3. Player Hero (Alaric von Kreiger) via 12-Frame FlipbookPlayer + 2.5D Normal Map + Elliptical Contact Shadow
    // Accessible blood level controlled via world.blood_accessibility() (0=Completo, 1=Reduzido, 2=Desligado)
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

        const bool use_painted_alaric = (world.selected_hero_id() == 0u && alaric_painted_atlas_.valid());
        const bool use_party_hero = (world.selected_hero_id() >= 1u && world.selected_hero_id() <= 4u && heroes_party_atlas_.valid());
        const bool use_any_painted_hero = use_painted_alaric || use_party_hero;
        const bool is_skill_cast = p.is_attacking() && (
            p.active_attack == AttackKind::Slot1CorteGiratorio ||
            p.active_attack == AttackKind::Slot2InvestidaAprimorada ||
            p.active_attack == AttackKind::Slot3ProjetilVermelho ||
            p.active_attack == AttackKind::Slot4Ultimate);
        umbra::art::UvRect painted_uv = uv_alaric_idle_;
        float painted_h = 395.0f;
        float hero_rot_rad = 0.0f;
        float breath_sy = 1.0f + 0.016f * std::sin(time_s * 3.8f);
        float breath_sx = 1.0f - 0.010f * std::sin(time_s * 3.8f);
        if (use_painted_alaric) {
            if (p.hurt_flash_ticks > 0u) {
                // Bare steel recoil lean (zero flame)
                painted_uv = uv_alaric_idle_;
                painted_h = 395.0f;
                hero_rot_rad = 0.10f * p.facing;
                breath_sy = 0.97f;
                breath_sx = 1.03f;
            } else if (p.is_dodging()) {
                // Bare steel dash
                painted_uv = uv_alaric_dash_;
                painted_h = 340.0f;
                hero_rot_rad = -0.04f * p.facing;
                breath_sy = 0.95f;
                breath_sx = 1.06f;
            } else if (is_skill_cast) {
                // Blazing fiery sword poses reserved strictly for active skills Slot1-Slot4!
                if (p.active_attack == AttackKind::Slot4Ultimate) {
                    painted_uv = uv_alaric_slash_up_;
                    painted_h = 415.0f;
                } else if (p.active_attack == AttackKind::Slot2InvestidaAprimorada) {
                    painted_uv = uv_alaric_hurt_; // atlas slot 7 = skill_dash
                    painted_h = 340.0f;
                } else if (p.active_attack == AttackKind::Slot1CorteGiratorio) {
                    painted_uv = uv_alaric_slam_;
                    painted_h = 332.0f;
                } else {
                    painted_uv = uv_alaric_attack_;
                    painted_h = 330.0f;
                }
                breath_sy = 1.0f;
                breath_sx = 1.0f;
            } else if (p.is_attacking()) {
                // Basic attacks: bare cold steel lunge + crisp swing tilt (zero flame!)
                painted_uv = uv_alaric_dash_;
                painted_h = 345.0f;
                if (p.active_attack == AttackKind::CimaLancador) {
                    hero_rot_rad = 0.18f * p.facing;
                } else if (p.active_attack == AttackKind::BaixoEsmagamento) {
                    hero_rot_rad = -0.22f * p.facing;
                } else if (p.active_attack == AttackKind::FrenteInvestida) {
                    hero_rot_rad = -0.10f * p.facing;
                } else if (p.active_attack == AttackKind::Neutro2) {
                    hero_rot_rad = 0.06f * p.facing;
                } else if (p.active_attack == AttackKind::Neutro3) {
                    hero_rot_rad = -0.14f * p.facing;
                } else {
                    hero_rot_rad = -0.08f * p.facing;
                }
                breath_sy = 0.98f;
                breath_sx = 1.03f;
            } else if (!p.on_ground) {
                // Airborne: bare steel dash pose tilted by vertical velocity (zero flame!)
                painted_uv = uv_alaric_dash_;
                painted_h = 350.0f;
                hero_rot_rad = ((p.vy > 1.5f) ? 0.14f : -0.06f) * p.facing;
                breath_sy = (p.vy > 1.5f) ? 1.04f : 0.98f;
                breath_sx = (p.vy > 1.5f) ? 0.96f : 1.02f;
            } else if (std::fabs(p.vx) > 0.25f) {
                painted_uv = uv_alaric_run_;
                painted_h = 395.0f;
                breath_sy = 1.0f + 0.024f * std::fabs(std::sin(time_s * 9.5f));
                breath_sx = 1.0f - 0.015f * std::fabs(std::sin(time_s * 9.5f));
            }
        } else if (use_party_hero) {
            static constexpr std::array<float, 4> kPartyHeights{{395.0f, 305.0f, 385.0f, 405.0f}}; // roderick, borin, morgana, calenor
            const std::size_t idx = static_cast<std::size_t>(world.selected_hero_id() - 1u);
            painted_uv = uv_party_heroes_[idx];
            painted_h = kPartyHeights[idx];
            if (p.hurt_flash_ticks > 0u) {
                hero_rot_rad = 0.10f * p.facing;
                breath_sy = 0.97f;
                breath_sx = 1.03f;
            } else if (p.is_dodging()) {
                hero_rot_rad = -0.11f * p.facing;
                breath_sy = 0.96f;
                breath_sx = 1.05f;
            } else if (p.is_attacking()) {
                hero_rot_rad = ((p.active_attack == AttackKind::CimaLancador) ? 0.14f : -0.10f) * p.facing;
                breath_sy = 0.98f;
                breath_sx = 1.03f;
            } else if (!p.on_ground) {
                hero_rot_rad = ((p.vy > 1.5f) ? 0.10f : -0.05f) * p.facing;
                breath_sy = (p.vy > 1.5f) ? 1.03f : 0.98f;
                breath_sx = (p.vy > 1.5f) ? 0.97f : 1.02f;
            } else if (std::fabs(p.vx) > 0.25f) {
                hero_rot_rad = -0.06f * p.facing;
                breath_sy = 1.0f + 0.024f * std::fabs(std::sin(time_s * 9.5f));
                breath_sx = 1.0f - 0.015f * std::fabs(std::sin(time_s * 9.5f));
            }
        }
        const umbra::art::FlipbookAtlas* hero_active_atlas = use_party_hero
            ? &heroes_party_atlas_
            : (use_painted_alaric ? &alaric_painted_atlas_ : active_atlas);
        const umbra::art::UvRect hero_active_uv = use_any_painted_hero ? painted_uv : alaric_player_.current_frame().uv;

        const float draw_h = use_any_painted_hero ? (painted_h * breath_sy) : 365.0f;
        const float draw_aspect = use_any_painted_hero
            ? ((hero_active_uv.w * static_cast<float>(hero_active_atlas->width)) /
               std::max(1.0f, hero_active_uv.h * static_cast<float>(hero_active_atlas->height)))
            : (static_cast<float>(desired_clip->canvas_width) /
               static_cast<float>(std::max<std::uint32_t>(1u, desired_clip->canvas_height)));
        const float draw_w = (use_any_painted_hero ? (painted_h * breath_sx) : draw_h) * draw_aspect;
        const float world_h = std::max(scene.viewport_world_height, 0.5f);
        const float lift_world = (p.y * 92.0f / vp.logical_h) * world_h;
        const umbra::math::Vec2 hero_world_size{(draw_w / vp.logical_w) * world_w, (draw_h / vp.logical_h) * world_h};

        // Ground contact shadow beneath hero (in PASS 3 between backdrop 0.35f and hero 2.0f)
        const float hero_sh_sc = std::max(0.32f, 1.0f / (1.0f + p.y * 0.42f));
        emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                            hero_sx, ground_y + 4.0f, 175.0f * hero_sh_sc, 42.0f * hero_sh_sc,
                            p33_atlas_.uv_ground_shadow, {1.0f, 1.0f, 1.0f, 0.80f * hero_sh_sc}, 1.80f);

        // Dash / Dodge afterimages (cool silver normally; crimson during blazing skill!)
        if (p.is_dodging()) {
            for (int g = 1; g <= 2; ++g) {
                umbra::rhi::SpriteDrawCmd ghost{};
                ghost.atlas = hero_active_atlas;
                ghost.uv_rect = hero_active_uv;
                ghost.world_pos = {hero_wx - p.facing * (0.35f * static_cast<float>(g)), ground_world_y + lift_world};
                ghost.world_size = hero_world_size;
                ghost.pivot = use_any_painted_hero ? umbra::math::Vec2{0.5f, 1.0f} : desired_clip->pivot;
                ghost.rotation_rad = hero_rot_rad;
                ghost.z_layer = 1.95f - 0.02f * static_cast<float>(g);
                ghost.flip_x = (p.facing < 0.0f);
                ghost.is_ghost = true;
                ghost.ghost_tint = is_skill_cast ? umbra::math::Vec3{0.94f, 0.24f, 0.16f}
                                                 : (use_party_hero ? umbra::math::Vec3{hero_aura.x, hero_aura.y, hero_aura.z}
                                                                   : umbra::math::Vec3{0.68f, 0.78f, 0.94f});
                ghost.alpha = (g == 1) ? 0.38f : 0.20f;
                ghost.tint = is_skill_cast ? umbra::math::Vec4{1.0f, 0.38f, 0.32f, ghost.alpha}
                                           : (use_party_hero ? umbra::math::Vec4{hero_aura.x, hero_aura.y, hero_aura.z, ghost.alpha}
                                                             : umbra::math::Vec4{0.78f, 0.86f, 1.0f, ghost.alpha});
                scene.sprites.push_back(ghost);
            }
        }

        // Main Hero SpriteDrawCmd (Painted Alaric OR Roderick/Borin/Morgana [no hat]/Calenor from heroes_party_atlas)
        umbra::rhi::SpriteDrawCmd hero_cmd{};
        hero_cmd.atlas = hero_active_atlas;
        hero_cmd.uv_rect = hero_active_uv;
        hero_cmd.pivot = use_any_painted_hero ? umbra::math::Vec2{0.5f, 1.0f} : desired_clip->pivot;
        hero_cmd.rotation_rad = hero_rot_rad;
        hero_cmd.world_pos = {hero_wx, ground_world_y + lift_world};
        hero_cmd.world_size = hero_world_size;
        hero_cmd.z_layer = 2.0f;
        hero_cmd.flip_x = (p.facing < 0.0f);
        hero_cmd.alpha = 1.0f;
        hero_cmd.tint = {1.0f, 1.0f, 1.0f, 1.0f};
        hero_cmd.material = umbra::art::Material25D::shadow_hunter_default();
        hero_cmd.material.hit_flash = (p.hurt_flash_ticks > 0u) ? 0.65f : 0.0f;
        hero_cmd.material.rim_intensity = use_any_painted_hero ? (is_skill_cast ? 1.05f : 0.55f) : 1.15f;
        hero_cmd.material.normal_strength = use_any_painted_hero ? 0.65f : 1.0f;
        scene.sprites.push_back(hero_cmd);
    }

    if (!world.slashes().empty()) {
        const float slash_p = std::clamp(world.slashes().back().age_s / std::max(0.001f, world.slashes().back().duration_s), 0.0f, 1.0f);
        const float sa = (1.0f - slash_p) * 0.90f;
        const bool use_fire_slash = hero_skill_fire && vfx_sheet_.valid();
        const auto* slash_atlas = use_fire_slash ? &vfx_sheet_ : &p33_atlas_.atlas;
        const auto slash_uv = use_fire_slash ? uv_vfx_slash_ : p33_atlas_.uv_slash_ribbon;
        emit_logical_sprite(scene, vp, slash_atlas,
                            hero_sx + p.facing * 92.0f,
                            ground_y - p.y * 92.0f - 175.0f,
                            use_fire_slash ? 235.0f : 195.0f,
                            use_fire_slash ? 175.0f : 118.0f,
                            slash_uv,
                            use_fire_slash ? umbra::math::Vec4{1.32f, 0.96f, 0.88f, sa} : umbra::math::Vec4{0.92f, 0.97f, 1.15f, sa * 0.88f},
                            2.15f,
                            p.facing < 0.0f);
        if (use_fire_slash && world.hitstop_remaining() > 0.0f) {
            emit_logical_sprite(scene, vp, &vfx_sheet_,
                                hero_sx + p.facing * 126.0f,
                                ground_y - p.y * 92.0f - 172.0f,
                                180.0f, 180.0f,
                                uv_vfx_impact_,
                                {1.35f, 1.15f, 0.95f, 0.92f},
                                2.18f,
                                false);
        }
    }

    // 4. Painted Projectiles (Player blood wave = crimson slash; Enemy poison/root = emerald spore orb!)
    for (const auto& proj : world.projectiles()) {
        const float px = world_to_screen_x(proj.x);
        const float py = ground_y - proj.y * 92.0f;
        if (vfx_sheet_.valid()) {
            const umbra::art::UvRect p_uv = proj.from_player ? uv_vfx_slash_ : uv_vfx_spore_;
            const umbra::math::Vec4 p_tint = proj.from_player
                ? umbra::math::Vec4{1.30f, 0.95f, 0.95f, 0.96f}
                : umbra::math::Vec4{1.15f, 1.32f, 1.05f, 0.96f};
            emit_logical_sprite(scene, vp, &vfx_sheet_,
                                px, py, proj.from_player ? 168.0f : 112.0f, proj.from_player ? 128.0f : 112.0f,
                                p_uv, p_tint, 7.68f, proj.vx < 0.0f);
        } else {
            const umbra::math::Vec4 p_tint = proj.from_player
                ? umbra::math::Vec4{1.25f, 0.28f, 0.30f, 0.96f}
                : umbra::math::Vec4{0.42f, 1.28f, 0.38f, 0.96f};
            emit_logical_sprite(scene, vp, &p33_atlas_.atlas,
                                px, py, proj.from_player ? 148.0f : 96.0f, proj.from_player ? 112.0f : 72.0f,
                                p33_atlas_.uv_slash_ribbon, p_tint, 7.68f, proj.vx < 0.0f);
        }
    }

    // 5. Painted Gothic Threshold Arch & Flaming "GO" Arrow at Room Exit
    const float arch_sx = world_to_screen_x(world.room().room_max_x - 0.8f);
    if (arch_sx > -260.0f && arch_sx < vp.logical_w + 320.0f) {
        ui_.draw_painted_threshold_arch(arch_sx, ground_y, 1.05f, world.room().go_visible, time_s, hero_aura, 7.75f);
    }
    if (world.room().go_visible) {
        const float pulse = 0.85f + 0.15f * std::sin(time_s * 9.0f);
        umbra::ui::TextStyle go_st{};
        go_st.font = umbra::ui::FontId::TitleGothic;
        go_st.size_px = 52.0f * pulse;
        go_st.color = {1.55f, 0.58f, 0.16f, 1.0f};
        go_st.outline_color = {0.08f, 0.02f, 0.02f, 1.0f};
        go_st.outline_px = 3.0f;
        // Flaming GO arrow label using localized key (assets/localization/strings.csv: hud.go_seta)
        ui_.label({vp.logical_w - 190.0f, vp.logical_h * 0.42f}, "hud.go_seta", go_st, umbra::ui::TextAlign::Center, 220.0f, 9.2f);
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
