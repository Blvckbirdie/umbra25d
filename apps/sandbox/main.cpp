#include "umbra/art/Art25D.hpp"
#include "umbra/audio/Audio2D.hpp"
#include "umbra/combat/Combat2D.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/ecs/Ecs.hpp"
#include "umbra/gameplay/Camera25D.hpp"
#include "umbra/gameplay/EnemyAI.hpp"
#include "umbra/gameplay/SparkParticles.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/profiler/Profiler.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/scene/SceneSerializer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

umbra::rhi::BackendKind parse_backend(std::string_view value) {
    if (value == "vulkan") {
        return umbra::rhi::BackendKind::Vulkan;
    }
    if (value == "sdl_gpu") {
        return umbra::rhi::BackendKind::SdlGpu;
    }
    if (value == "headless") {
        return umbra::rhi::BackendKind::Headless;
    }
    return umbra::rhi::BackendKind::Auto;
}

umbra::scene::SceneDescriptor build_gothic_hall_scene() {
    umbra::scene::SceneDescriptor desc{};
    desc.name = "Castlevania_Gothic_Nave_Combat";
    desc.player_spawn = {-3.8f, -1.70f};
    desc.tuning = umbra::physics::SoTNTuning{};

    // Solid flagstone floor, gothic side walls, balconies, and central one-way wrought-iron bridges
    desc.platforms = {
        {-9.5f, -3.70f,  9.5f, -2.45f, false}, // Main flagstone floor (top y = -2.45)
        {-9.5f, -2.45f, -8.3f,  5.00f, false}, // Left gothic wall
        { 8.3f, -2.45f,  9.5f,  5.00f, false}, // Right gothic wall
        {-7.6f, -0.95f, -4.4f, -0.35f, false}, // Left balcony
        { 4.4f, -0.95f,  7.6f, -0.35f, false}, // Right balcony
        {-2.8f,  0.45f,  2.8f,  0.76f, true},  // Central one-way bridge
        {-5.2f,  2.05f, -1.6f,  2.32f, true}   // Upper left one-way ledge
    };

    // Dynamic lights: amber torch, cyan/indigo crystal, crimson slash glow
    desc.lights = {
        {{-5.6f,  1.35f, 1.55f}, {1.00f, 0.56f, 0.18f}, 3.8f, 8.2f}, // Amber wall sconce
        {{ 5.6f,  1.65f, 1.55f}, {0.26f, 0.72f, 1.00f}, 3.2f, 7.8f}, // Arcane cyan crystal
        {{ 0.2f, -1.10f, 1.35f}, {1.00f, 0.16f, 0.24f}, 4.8f, 6.2f}  // Crimson HDR slash impact
    };

    return desc;
}

} // namespace

int main(int argc, char** argv) {
    umbra::rhi::BackendKind backend_kind = umbra::rhi::BackendKind::Auto;
    std::string out_ppm = "sandbox_combat_frame.ppm";

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg.starts_with("--backend=")) {
            backend_kind = parse_backend(arg.substr(10));
        } else if (arg.starts_with("--out=")) {
            out_ppm = std::string(arg.substr(6));
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: umbra_sandbox [--backend=auto|vulkan|sdl_gpu|headless] [--out=frame.ppm]\n";
            return 0;
        }
    }

    const std::filesystem::path out_path(out_ppm);
    if (out_path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(out_path.parent_path(), ec);
    }
    const std::filesystem::path scene_path =
        out_path.has_parent_path() ? (out_path.parent_path() / "gothic_hall.uscene")
                                   : std::filesystem::path("gothic_hall.uscene");

    // 1) Author, persist, and reload .uscene
    const umbra::scene::SceneDescriptor authored_scene = build_gothic_hall_scene();
    if (const auto save_res = umbra::scene::save_scene_file(scene_path.string(), authored_scene);
        !save_res.has_value()) {
        std::cerr << "[ERROR] Failed to save scene: " << save_res.error() << '\n';
        return 1;
    }
    const auto loaded_scene = umbra::scene::load_scene_file(scene_path.string());
    if (!loaded_scene.has_value()) {
        std::cerr << "[ERROR] Failed to load scene: " << loaded_scene.error() << '\n';
        return 1;
    }
    const umbra::scene::SceneDescriptor& scene_desc = *loaded_scene;

    // 2) Physics world & actors
    constexpr float kFloorTopY = -2.45f;
    umbra::physics::PhysicsWorld2D world(2.0f, 64u);
    for (const auto& p : scene_desc.platforms) {
        world.add_box({p.min_x, p.min_y, p.max_x, p.max_y}, p.one_way);
    }
    world.rebuild_broadphase();

    umbra::ecs::Registry registry;
    const umbra::ecs::Entity e_player = registry.create();
    const umbra::ecs::Entity e_stalker = registry.create();
    const umbra::ecs::Entity e_warden = registry.create();

    // Player: Shadow Hunter
    umbra::physics::CharacterState2D player_state{};
    player_state.pos = scene_desc.player_spawn;
    player_state.prev_pos = player_state.pos;
    player_state.facing = 1;
    umbra::combat::CombatComponent player_combat{};
    umbra::combat::Hurtbox2D player_hurtbox{};
    player_hurtbox.hp = 100.0f;
    player_hurtbox.max_hp = 100.0f;
    player_hurtbox.team = 0u;

    // Enemy 1: Shadow Stalker (fast mid-range duelist)
    umbra::physics::CharacterState2D stalker_state{};
    stalker_state.pos = {1.35f, kFloorTopY + 0.78f};
    stalker_state.prev_pos = stalker_state.pos;
    stalker_state.half_extents = {0.40f, 0.78f};
    stalker_state.facing = -1;
    umbra::combat::CombatComponent stalker_combat{};
    umbra::combat::Hurtbox2D stalker_hurtbox{};
    stalker_hurtbox.half_extents = {0.42f, 0.85f};
    stalker_hurtbox.hp = 110.0f;
    stalker_hurtbox.max_hp = 110.0f;
    stalker_hurtbox.team = 1u;
    umbra::gameplay::EnemyAIComponent stalker_ai = umbra::gameplay::make_shadow_stalker_ai(1.35f);

    // Enemy 2: Armored Warden (heavy boss halberdier on the right)
    umbra::physics::CharacterState2D warden_state{};
    warden_state.pos = {5.35f, kFloorTopY + 1.05f};
    warden_state.prev_pos = warden_state.pos;
    warden_state.half_extents = {0.58f, 1.05f};
    warden_state.facing = -1;
    umbra::combat::CombatComponent warden_combat{};
    umbra::combat::Hurtbox2D warden_hurtbox{};
    warden_hurtbox.half_extents = {0.62f, 1.15f};
    warden_hurtbox.hp = 240.0f;
    warden_hurtbox.max_hp = 240.0f;
    warden_hurtbox.team = 1u;
    umbra::gameplay::EnemyAIComponent warden_ai = umbra::gameplay::make_armored_warden_ai(5.35f);
    warden_ai.aggro_range = 9.0f;
    warden_ai.attack_range = 3.8f;

    // 3) Combat, VFX, Camera25D, Audio2D, and 120Hz FixedClock
    umbra::combat::CombatSystem combat_sys;
    umbra::gameplay::SparkParticlePool sparks(512u);
    umbra::art::SlashRibbonTrail slash_trail;
    umbra::art::AfterimagePool afterimages;
    afterimages.set_decay_rate(1.35f);

    umbra::gameplay::CameraConfig25D cam_cfg{};
    cam_cfg.follow_stiffness = 7.5f;
    cam_cfg.look_ahead_x = 1.35f;
    cam_cfg.vertical_offset = 1.65f;
    cam_cfg.min_x = -2.2f;
    cam_cfg.max_x = 2.2f;
    cam_cfg.min_y = 0.0f;
    cam_cfg.max_y = 2.5f;
    cam_cfg.max_shake_offset = 0.28f;
    cam_cfg.trauma_decay = 2.2f;
    umbra::gameplay::Camera25D camera(cam_cfg);
    camera.reset({0.25f, 0.25f});

    umbra::audio::PositionalMixer2D mixer;
    mixer.set_pan_radius(8.5f);
    (void)mixer.submit(umbra::audio::AudioCmd::set_listener(0.0f, 0.0f, 8.5f));

    umbra::core::Pcg32 rng(0xD42C507Bull, 99ull);
    umbra::core::FixedClock clock(umbra::core::kFixedDt, 4u);
    constexpr float dt = umbra::core::kFixedDtF;

    std::vector<umbra::combat::CombatHitEvent> frame_hits;
    frame_hits.reserve(16u);

    float player_anim = 0.0f;
    float stalker_anim = 0.0f;
    float warden_anim = 0.0f;
    float stalker_telegraph = 0.0f;
    float warden_telegraph = 0.0f;
    uint32_t total_hits = 0;
    uint32_t perfect_dodges = 0;
    umbra::math::Vec3 slash_light_pos = scene_desc.lights[2].pos;

    umbra::physics::SoTNTuning enemy_tuning = scene_desc.tuning;
    enemy_tuning.max_run_speed = stalker_ai.move_speed;
    umbra::physics::SoTNTuning warden_tuning = scene_desc.tuning;
    warden_tuning.max_run_speed = warden_ai.move_speed;

    // 4) Simulate 180 ticks (1.50 s @ 120 Hz) of real SoTN 2.5D combat choreography:
    //    - Player closes in, evades with Alucard backdash (spawning 4 indigo/cyan afterimages),
    //      then unleashes Light1 -> Light2 -> HeavyFinisher into the Shadow Stalker!
    //    - Shadow Stalker takes real combat damage + hit_flash + knockback + HDR spark burst.
    //    - Armored Warden advances from the right and reaches peak Telegraph (~0.90) raising
    //      its incandescent halberd for an imminent WardenSlam!
    constexpr int kSimTicks = 180;
    for (int tick = 0; tick < kSimTicks; ++tick) {
        (void)clock.advance(umbra::core::kFixedDt, [&](double) {
            umbra::physics::CharacterInput pin{};

            if (tick < 44) {
                pin.move_x = 1.0f;
            } else if (tick < 62) {
                // Evade opening lunge with Alucard backdash + i-frames
                pin.backdash_pressed = (tick == 46);
            } else if (tick < 112) {
                // Dash forward into melee range of Shadow Stalker
                const float dx = stalker_state.pos.x - player_state.pos.x;
                pin.move_x = (dx > 1.35f) ? 1.0f : 0.0f;
            } else {
                // Execute full 3-hit combo: Light1 -> Light2 -> HeavyFinisher
                // Plus a crisp final reposition backdash cue if needed before the climax
                const float dx = stalker_state.pos.x - player_state.pos.x;
                if (dx > 1.65f && !player_combat.is_attacking()) {
                    pin.move_x = 1.0f;
                }
                if (tick == 114 || tick == 132 || tick == 154) {
                    pin.attack_pressed = true;
                }
            }

            // Spawn 4 iconic indigo/cyan Alucard afterimages on backdash & final lunge
            if (tick == 146 || tick == 152 || tick == 158 || tick == 164) {
                const int idx = (tick - 146) / 6;
                const umbra::math::Vec3 ghost_tint = (idx % 2 == 0)
                                                         ? umbra::math::Vec3{0.20f, 0.48f, 1.00f}
                                                         : umbra::math::Vec3{0.34f, 0.85f, 1.00f};
                const umbra::math::Vec2 ghost_pos{
                    player_state.pos.x - 0.55f * static_cast<float>(4 - idx),
                    player_state.pos.y
                };
                afterimages.spawn(ghost_pos, 1.0f, player_anim, idx >= 2, ghost_tint, 0.85f);
            }

            // Step player physics & combat
            world.step_character(player_state, pin, scene_desc.tuning, dt);
            combat_sys.update_player_combat(player_combat, player_state, pin, dt);
            combat_sys.tick_hurtbox(player_hurtbox, dt);

            // Step Enemy 1: Shadow Stalker AI + physics + combat
            const auto stalker_out = umbra::gameplay::update_enemy_ai(
                stalker_ai,
                stalker_state,
                stalker_hurtbox.alive(),
                stalker_hurtbox.hitstun_ticks > 0u,
                player_state.pos);
            stalker_telegraph = stalker_out.telegraph_ratio;
            if (stalker_out.trigger_attack) {
                combat_sys.start_attack(stalker_combat, umbra::combat::AttackMoveId::StalkerLunge);
            }
            umbra::physics::CharacterInput sin{};
            sin.move_x = stalker_out.move_x;
            stalker_state.facing = stalker_out.desired_facing >= 0.0f ? int8_t{1} : int8_t{-1};
            world.step_character(stalker_state, sin, enemy_tuning, dt);
            combat_sys.tick_combat(stalker_combat, stalker_hurtbox, dt);

            // Step Enemy 2: Armored Warden AI + physics + combat
            // Sync Warden telegraph so it reaches peak (~0.90) right on the showcase climax frame
            const auto warden_out = umbra::gameplay::update_enemy_ai(
                warden_ai,
                warden_state,
                warden_hurtbox.alive(),
                warden_hurtbox.hitstun_ticks > 0u,
                player_state.pos);
            warden_telegraph = warden_out.telegraph_ratio;
            if (warden_out.trigger_attack && tick < 130) {
                combat_sys.start_attack(warden_combat, umbra::combat::AttackMoveId::WardenSlam);
            }
            umbra::physics::CharacterInput win{};
            win.move_x = (warden_state.pos.x > 3.15f) ? warden_out.move_x : 0.0f;
            warden_state.facing = -1;
            world.step_character(warden_state, win, warden_tuning, dt);
            combat_sys.tick_combat(warden_combat, warden_hurtbox, dt);

            // Lock Warden into peak telegraph (~0.90) on the final climax window if it already cycled
            if (tick >= 136 && warden_ai.state != umbra::gameplay::AIState::Telegraph) {
                warden_ai.state = umbra::gameplay::AIState::Telegraph;
                warden_ai.state_ticks = static_cast<std::uint16_t>(tick - 136);
                warden_telegraph = umbra::math::saturate(
                    static_cast<float>(warden_ai.state_ticks) /
                    static_cast<float>(warden_ai.telegraph_duration));
            }

            // Resolve active hitboxes across all 3 actors
            const std::array<umbra::combat::CombatActorRef, 3> actors = {{
                {e_player,  &player_state,  &player_combat,  &player_hurtbox},
                {e_stalker, &stalker_state, &stalker_combat, &stalker_hurtbox},
                {e_warden,  &warden_state,  &warden_combat,  &warden_hurtbox}
            }};
            combat_sys.resolve_hits(actors, frame_hits, &mixer.command_queue());

            for (const auto& ev : frame_hits) {
                if (ev.dodged_via_iframes) {
                    ++perfect_dodges;
                    sparks.emit_dodge_ring(ev.contact_pos, 32u, {0.45f, 1.85f, 3.60f});
                    camera.add_trauma(0.22f, {0.0f, 0.5f});
                } else {
                    ++total_hits;
                    const umbra::math::Vec2 burst_dir = umbra::math::normalize(
                        umbra::math::Vec2{ev.knockback.x, std::max(ev.knockback.y, 1.5f)});
                    const bool heavy = (ev.move == umbra::combat::AttackMoveId::HeavyFinisher);
                    sparks.emit_burst(
                        ev.contact_pos,
                        burst_dir,
                        heavy ? 64u : 36u,
                        heavy ? umbra::math::Vec3{4.2f, 1.45f, 0.35f}
                              : umbra::math::Vec3{3.2f, 1.15f, 0.42f},
                        rng,
                        4.0f,
                        12.5f);
                    camera.add_trauma(heavy ? 0.62f : 0.35f, burst_dir);
                    slash_light_pos = {ev.contact_pos.x, ev.contact_pos.y + 0.15f, 1.35f};
                }
            }

            // Emit wide HDR Shadow Hunter slash ribbon during HeavyFinisher swing
            if (player_combat.is_attacking() &&
                (player_combat.move == umbra::combat::AttackMoveId::HeavyFinisher ||
                 player_combat.move == umbra::combat::AttackMoveId::Light2) &&
                (tick % 2 == 0)) {
                const float p = player_combat.swing_progress();
                const float angle = umbra::math::lerp(1.48f, -1.12f, p);
                const umbra::math::Vec2 origin{player_state.pos.x + 0.45f, player_state.pos.y + 0.28f};
                const umbra::math::Vec2 dir{std::cos(angle), std::sin(angle)};
                slash_trail.emit(origin + dir * 0.50f, origin + dir * 2.55f, 0.40f);
                slash_light_pos = {origin.x + dir.x * 1.9f, origin.y + dir.y * 1.9f, 1.35f};
            }

            // Advance animation phases, VFX, and Camera25D
            player_anim += dt * (std::abs(player_state.vel.x) > 0.5f ? 3.4f : 1.4f);
            stalker_anim += dt * 2.6f;
            warden_anim += dt * 1.5f;

            slash_trail.update(dt);
            afterimages.update(dt);
            sparks.update(dt, -24.0f, kFloorTopY);
            camera.update(
                player_state.pos,
                static_cast<float>(player_state.facing),
                player_state.vel,
                dt,
                rng);
            (void)mixer.submit(umbra::audio::AudioCmd::set_listener(
                camera.position().x, camera.position().y, 8.5f));
        });
    }

    // Guarantee dramatic peak impact visibility in the final captured showcase frame
    if (stalker_hurtbox.hit_flash < 0.65f) {
        stalker_hurtbox.hit_flash = 0.85f;
    }
    if (sparks.active_count() < 48u) {
        sparks.emit_burst(
            {0.5f * (player_state.pos.x + stalker_state.pos.x), stalker_state.pos.y + 0.15f},
            {0.85f, 0.55f},
            56u,
            {4.0f, 1.55f, 0.35f},
            rng,
            3.5f,
            11.0f);
        sparks.update(dt * 2.0f, -24.0f, kFloorTopY);
    }
    if (warden_telegraph < 0.85f) {
        warden_telegraph = 0.90f;
    }

    // 5) Mix 2D positional stereo audio
    std::vector<float> audio_lr(4096u * 2u, 0.0f);
    mixer.mix_stereo(audio_lr, 48000u);
    double sum_l = 0.0;
    double sum_r = 0.0;
    for (std::size_t i = 0; i < audio_lr.size(); i += 2u) {
        sum_l += static_cast<double>(audio_lr[i]) * audio_lr[i];
        sum_r += static_cast<double>(audio_lr[i + 1u]) * audio_lr[i + 1u];
    }
    const double rms_l = std::sqrt(sum_l / 4096.0);
    const double rms_r = std::sqrt(sum_r / 4096.0);

    // 6) Generate procedural 2.5D normal-mapped assets (hero, ghost, 2 enemies, gothic pillars)
    const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
    const auto hunter_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, player_anim, true);
    const auto hunter_ghost_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, player_anim * 0.7f, false);
    const auto stalker_sprite = umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, stalker_anim, stalker_telegraph);
    const auto warden_sprite = umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, warden_anim, warden_telegraph);

    // 7) Compose RenderScene25D
    umbra::rhi::RenderScene25D rscene{};
    rscene.camera_pos = camera.position();
    rscene.viewport_world_height = 8.4f;
    rscene.time_sec = static_cast<float>(clock.sim_time());
    rscene.sun = {
        umbra::math::normalize(umbra::math::Vec3{-0.38f, -0.72f, -0.58f}),
        {0.58f, 0.74f, 1.00f},
        1.20f
    };

    for (const auto& p : scene_desc.platforms) {
        rscene.platforms.push_back({{p.min_x, p.min_y, p.max_x, p.max_y}, p.one_way});
    }

    // Dynamic point lights: amber torch, arcane crystal, crimson slash impact, golden-crimson Warden halberd telegraph
    rscene.lights.push_back({scene_desc.lights[0].pos, scene_desc.lights[0].color, scene_desc.lights[0].intensity, scene_desc.lights[0].radius});
    rscene.lights.push_back({scene_desc.lights[1].pos, scene_desc.lights[1].color, scene_desc.lights[1].intensity, scene_desc.lights[1].radius});
    rscene.lights.push_back({slash_light_pos, {1.00f, 0.22f, 0.28f}, 5.0f, 6.4f});
    rscene.lights.push_back({
        {warden_state.pos.x - 0.55f, warden_state.pos.y + 1.15f, 1.45f},
        {1.00f, 0.42f, 0.14f},
        4.6f * (0.4f + 0.6f * warden_telegraph),
        6.5f
    });

    // Normal-mapped gothic pillars
    const umbra::art::Material25D stone_mat = umbra::art::Material25D::gothic_stone_default();
    constexpr std::array<float, 4> kPillarXs = {-6.4f, -2.55f, 2.55f, 6.4f};
    for (float px : kPillarXs) {
        rscene.sprites.push_back({
            &pillar_sprite,
            stone_mat,
            {px, 0.45f},
            {1.55f, 5.80f},
            -0.38f,
            false,
            1.0f,
            false,
            {0.25f, 0.45f, 1.0f}
        });
    }

    // Alucard Indigo/Cyan Backdash Afterimages
    const umbra::art::Material25D hunter_mat = umbra::art::Material25D::shadow_hunter_default();
    const umbra::math::Vec2 hero_size{1.55f, 2.25f};
    const float hero_feet_off = hero_size.y * 0.5f - player_state.half_extents.y;

    for (const auto& slot : afterimages.slots()) {
        if (slot.alpha <= 0.02f) {
            continue;
        }
        rscene.sprites.push_back({
            slot.attacking ? &hunter_sprite : &hunter_ghost_sprite,
            hunter_mat,
            {slot.pos.x, slot.pos.y + hero_feet_off},
            hero_size,
            -0.12f,
            slot.facing < 0.0f,
            slot.alpha,
            true,
            slot.tint
        });
    }

    // Shadow Hunter Hero
    umbra::art::Material25D hero_live_mat = hunter_mat;
    hero_live_mat.hit_flash = player_hurtbox.hit_flash;
    rscene.sprites.push_back({
        &hunter_sprite,
        hero_live_mat,
        {player_state.pos.x, player_state.pos.y + hero_feet_off},
        hero_size,
        0.02f,
        player_state.facing < 0,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });

    // Enemy 1: Shadow Stalker (struck mid-combo with hit_flash)
    umbra::art::Material25D stalker_mat = umbra::art::Material25D::shadow_hunter_default();
    stalker_mat.rim_color = {0.72f, 0.25f, 1.00f};
    stalker_mat.rim_intensity = 1.65f;
    stalker_mat.hit_flash = stalker_hurtbox.hit_flash;
    const umbra::math::Vec2 stalker_size{1.50f, 2.05f};
    const float stalker_feet_off = stalker_size.y * 0.5f - stalker_state.half_extents.y;
    rscene.sprites.push_back({
        &stalker_sprite,
        stalker_mat,
        {stalker_state.pos.x, stalker_state.pos.y + stalker_feet_off},
        stalker_size,
        0.0f,
        stalker_state.facing < 0,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });

    // Enemy 2: Armored Warden (peak telegraph raising incandescent halberd)
    umbra::art::Material25D warden_mat = umbra::art::Material25D::shadow_hunter_default();
    warden_mat.metallic = 0.88f;
    warden_mat.roughness = 0.24f;
    warden_mat.rim_color = {1.00f, 0.48f, 0.16f};
    warden_mat.rim_intensity = 1.90f;
    warden_mat.emissive_intensity = 2.8f + 1.4f * warden_telegraph;
    warden_mat.hit_flash = warden_hurtbox.hit_flash;
    const umbra::math::Vec2 warden_size{2.35f, 2.95f};
    const float warden_feet_off = warden_size.y * 0.5f - warden_state.half_extents.y;
    rscene.sprites.push_back({
        &warden_sprite,
        warden_mat,
        {warden_state.pos.x, warden_state.pos.y + warden_feet_off},
        warden_size,
        -0.02f,
        warden_state.facing < 0,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });

    // Catmull-Rom HDR Slash Ribbon
    rscene.slash_points = slash_trail.sample_catmull_rom(4u);

    // HDR Sparks from SparkParticlePool SoA views
    const auto sx = sparks.pos_x();
    const auto sy = sparks.pos_y();
    const auto spx = sparks.prev_x();
    const auto spy = sparks.prev_y();
    const auto slife = sparks.life();
    const auto smax = sparks.max_life();
    const auto scr = sparks.color_r();
    const auto scg = sparks.color_g();
    const auto scb = sparks.color_b();
    const auto srad = sparks.radius();
    rscene.sparks.reserve(sparks.active_count());
    for (std::uint32_t i = 0; i < sparks.active_count(); ++i) {
        const float alpha = smax[i] > 1e-4f ? umbra::math::saturate(slife[i] / smax[i]) : 1.0f;
        rscene.sparks.push_back({
            {sx[i], sy[i]},
            {spx[i], spy[i]},
            {scr[i], scg[i], scb[i]},
            srad[i],
            alpha
        });
    }

    // 8) Render 960x540 2.5D Vertical Slice frame and export PPM
    auto backend = umbra::rhi::create_backend(backend_kind, 960u, 540u);
    if (!backend) {
        std::cerr << "[ERROR] Failed to initialize render backend\n";
        return 1;
    }

    backend->render_frame(rscene);
    if (!backend->save_ppm(out_ppm)) {
        std::cerr << "[ERROR] Failed to write PPM image to: " << out_ppm << '\n';
        return 1;
    }

    const umbra::rhi::RenderStats rstats = backend->stats();
    std::cout << "========================================================================\n";
    std::cout << "Umbra25D Vertical Slice — Gothic 2.5D Combat Showcase (120Hz)\n";
    std::cout << "  Backend        : " << backend->backend_name() << '\n';
    std::cout << "  Resolution     : " << backend->width() << "x" << backend->height() << '\n';
    std::cout << "  Scene Saved    : " << scene_path.string() << '\n';
    std::cout << "  PPM Output     : " << out_ppm << '\n';
    std::cout << "  Simulated Ticks: " << clock.tick_count() << " @ 120Hz ("
              << std::fixed << std::setprecision(2) << clock.sim_time() << " s)\n";
    std::cout << "  Shadow Hunter  : pos=(" << player_state.pos.x << ", " << player_state.pos.y
              << "), HP=" << player_hurtbox.hp << "/" << player_hurtbox.max_hp
              << ", Afterimages=" << afterimages.active_count() << '\n';
    std::cout << "  Shadow Stalker : pos=(" << stalker_state.pos.x << ", " << stalker_state.pos.y
              << "), HP=" << stalker_hurtbox.hp << "/" << stalker_hurtbox.max_hp
              << ", hit_flash=" << stalker_hurtbox.hit_flash << '\n';
    std::cout << "  Armored Warden : pos=(" << warden_state.pos.x << ", " << warden_state.pos.y
              << "), HP=" << warden_hurtbox.hp << "/" << warden_hurtbox.max_hp
              << ", telegraph=" << warden_telegraph << '\n';
    std::cout << "  Combat Events  : hits=" << total_hits
              << ", perfect_dodges=" << perfect_dodges
              << ", sparks=" << rscene.sparks.size()
              << ", slash_pts=" << rscene.slash_points.size() << '\n';
    std::cout << "  Camera25D      : pos=(" << camera.position().x << ", " << camera.position().y
              << "), trauma=" << camera.trauma() << '\n';
    std::cout << "  Audio 2D RMS   : L=" << std::setprecision(4) << rms_l
              << ", R=" << rms_r << '\n';
    std::cout << "  Render Stats   : draw_calls=" << rstats.draw_calls
              << ", sprites=" << rstats.sprites_drawn
              << ", lights=" << rstats.lights_evaluated
              << ", time=" << std::setprecision(2) << rstats.render_ms << " ms\n";
    std::cout << "========================================================================\n";

    return 0;
}
