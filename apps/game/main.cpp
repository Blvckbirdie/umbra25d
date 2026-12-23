#include "umbra/art/Art25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/audio/Audio2D.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/WavLoader.hpp"
#include "umbra/combat/Combat2D.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/ecs/Ecs.hpp"
#include "umbra/gameplay/Camera25D.hpp"
#include "umbra/gameplay/EnemyAI.hpp"
#include "umbra/gameplay/SparkParticles.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/scene/SceneSerializer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr uint16_t kSfxSwordSlash = 0u;
constexpr uint16_t kSfxHeavyImpact = 1u;
constexpr uint16_t kSfxPerfectDodge = 2u;
constexpr uint16_t kSfxBackdash = 3u;
constexpr uint16_t kSfxWardenSlam = 4u;

bool parse_u32(std::string_view sv, uint32_t& out) {
    if (sv.empty()) {
        return false;
    }
    uint64_t val = 0u;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            return false;
        }
        val = val * 10u + static_cast<uint64_t>(c - '0');
        if (val > 0xFFFFFFFFull) {
            return false;
        }
    }
    out = static_cast<uint32_t>(val);
    return true;
}

void ensure_parent_dir(const std::string& file_path) {
    const std::filesystem::path p(file_path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
}

umbra::rhi::BackendKind parse_backend(std::string_view sv) {
    if (sv == "vulkan") {
        return umbra::rhi::BackendKind::Vulkan;
    }
    if (sv == "headless") {
        return umbra::rhi::BackendKind::Headless;
    }
    if (sv == "sdl_gpu") {
        return umbra::rhi::BackendKind::SdlGpu;
    }
    return umbra::rhi::BackendKind::Auto;
}

umbra::scene::SceneDescriptor make_fallback_gothic_scene() {
    umbra::scene::SceneDescriptor sc{};
    sc.name = "Fallback_Gothic_Nave";
    sc.player_spawn = {-5.0f, -1.70f};
    sc.tuning = umbra::physics::SoTNTuning{};
    sc.platforms = {
        {-9.5f, -3.70f,  9.5f, -2.45f, false},
        {-7.5f, -0.85f, -4.25f, -0.55f, true},
        {-2.5f,  0.55f,  2.5f,  0.85f, true},
        { 4.25f, -0.85f, 7.5f, -0.55f, true}
    };
    sc.slopes = {
        {{-4.25f, -2.45f}, {-1.25f, -0.95f}}
    };
    sc.pillars = {
        {-6.4f, -0.35f},
        {-2.4f, -0.38f},
        { 2.4f, -0.38f},
        { 6.4f, -0.35f}
    };
    sc.lights = {
        {{-5.6f, 1.35f, 1.55f}, {1.00f, 0.56f, 0.18f}, 3.6f, 8.2f},
        {{ 5.6f, 1.65f, 1.55f}, {0.26f, 0.72f, 1.00f}, 3.2f, 7.8f},
        {{ 0.2f, -0.90f, 1.35f}, {1.00f, 0.18f, 0.26f}, 4.2f, 6.4f}
    };
    sc.enemies = {
        {"shadow_stalker", {1.75f, -1.67f}, 2.4f},
        {"armored_warden", {5.50f, -1.40f}, 2.0f}
    };
    return sc;
}

struct EnemyActor {
    umbra::ecs::Entity entity = umbra::ecs::kNullEntity;
    umbra::gameplay::EnemyArchetype archetype = umbra::gameplay::EnemyArchetype::ShadowStalker;
    umbra::physics::CharacterState2D state{};
    umbra::combat::CombatComponent combat{};
    umbra::combat::Hurtbox2D hurtbox{};
    umbra::gameplay::EnemyAIComponent ai{};
    float anim_phase = 0.0f;
    float telegraph_ratio = 0.0f;
};

umbra::math::Vec2 project_socket_to_world(
    const umbra::math::Vec3& p,
    const umbra::rhi::SkinnedMeshDrawCmd& cmd) noexcept {
    using namespace umbra::math;
    const Mat4 rot = Mat4::multiply(
        Mat4::rotation_x(cmd.pitch_degrees * kDegToRad),
        Mat4::rotation_y(cmd.yaw_degrees * kDegToRad));
    Vec3 q = rot.transform_point(p);
    if (cmd.flip_x) {
        q.x = -q.x;
    }
    return {
        cmd.world_pos.x + q.x * cmd.world_scale,
        cmd.world_pos.y + q.y * cmd.world_scale
    };
}

} // namespace

int main(int argc, char** argv) {
    bool force_headless = false;
    uint32_t target_frames = 120u;
    bool vsync = true;
    std::string scene_path = "assets/scenes/gothic_cathedral.uscene";
    std::string out_frame_path;
    std::string out_wav_path;
    umbra::rhi::BackendKind backend_kind = umbra::rhi::BackendKind::Auto;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--headless") {
            force_headless = true;
        } else if (arg.starts_with("--frames=")) {
            (void)parse_u32(arg.substr(9), target_frames);
        } else if (arg.starts_with("--scene=")) {
            scene_path = std::string(arg.substr(8));
        } else if (arg.starts_with("--vsync=")) {
            vsync = (arg.substr(8) != "off");
        } else if (arg.starts_with("--backend=")) {
            backend_kind = parse_backend(arg.substr(10));
        } else if (arg.starts_with("--out-frame=")) {
            out_frame_path = std::string(arg.substr(12));
        } else if (arg.starts_with("--out-wav=")) {
            out_wav_path = std::string(arg.substr(10));
        } else if (arg == "--help" || arg == "-h") {
            std::cout
                << "Usage: umbra_game [--headless] [--frames=120] [--scene=path.uscene]\n"
                << "                  [--vsync=on|off] [--backend=auto|vulkan|headless]\n"
                << "                  [--out-frame=frame.ppm] [--out-wav=audio.wav]\n";
            return 0;
        }
    }

    target_frames = std::max(target_frames, 1u);

    // 1) Load .uscene with clean fallback to built-in Gothic Cathedral
    umbra::scene::SceneDescriptor scene_desc{};
    bool loaded_from_disk = false;
    if (!scene_path.empty()) {
        if (const auto res = umbra::scene::load_scene_file(scene_path); res.has_value()) {
            scene_desc = *res;
            loaded_from_disk = true;
        }
    }
    if (!loaded_from_disk) {
        scene_desc = make_fallback_gothic_scene();
    }

    // 2) Create window (GLFW desktop or Headless)
    umbra::platform::WindowDesc win_desc{};
    win_desc.width = force_headless ? 960u : 1280u;
    win_desc.height = force_headless ? 540u : 720u;
    win_desc.title = "Umbra25D — " + scene_desc.name;
    win_desc.vsync = vsync;
    auto window = umbra::platform::create_window(win_desc, force_headless);
    if (!window) {
        std::cerr << "[ERROR] Failed to create platform window.\n";
        return 1;
    }

    // 3) Initialize renderer (Vulkan 1.3 Swapchain for live window, or offscreen IRenderBackend)
    umbra::rhi::VulkanWindowRenderer swapchain_renderer;
    bool using_swapchain = false;
    std::unique_ptr<umbra::rhi::IRenderBackend> offscreen_backend;

    if (!window->is_headless()) {
        umbra::rhi::SwapchainConfig sc_cfg{};
        sc_cfg.width = window->framebuffer_width();
        sc_cfg.height = window->framebuffer_height();
        sc_cfg.vsync = vsync;
        if (swapchain_renderer.initialize(*window, sc_cfg)) {
            using_swapchain = true;
        }
    }
    if (!using_swapchain) {
        offscreen_backend = umbra::rhi::create_backend(backend_kind, 960u, 540u);
        if (!offscreen_backend) {
            std::cerr << "[ERROR] Failed to initialize offscreen render backend.\n";
            return 1;
        }
    }

    // 4) Initialize Audio Mixer, 5 procedural PCM SFX clips, and AudioDevice
    constexpr uint32_t kSampleRate = 48000u;
    umbra::audio::PositionalMixer2D mixer;
    mixer.set_pan_radius(8.5f);

    const std::array<umbra::audio::WavClip, 5> sfx_clips = {{
        umbra::audio::ProceduralSfxFactory::create_sword_slash(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_heavy_impact(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_perfect_dodge_chime(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_backdash_whoosh(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_warden_slam(kSampleRate)
    }};
    for (uint16_t id = 0u; id < 5u; ++id) {
        (void)mixer.register_pcm_clip(id, sfx_clips[id].samples);
    }

    umbra::audio::AudioDeviceConfig audio_cfg{};
    audio_cfg.sample_rate = kSampleRate;
    audio_cfg.frames_per_buffer = 256u;
    audio_cfg.prefer_null_device = window->is_headless() || !using_swapchain;
    umbra::audio::AudioDevice audio_device(mixer, audio_cfg);
    if (!window->is_headless() && using_swapchain) {
        (void)audio_device.start();
    }

    // 5) Load procedural 3D Shadow Hunter & 2.5D sprites
    const umbra::assets::GltfModel hero_model =
        umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    umbra::art::EvaluatedPose hero_pose{};
    umbra::art::SkinnedAnimator::evaluate_bind_pose(hero_model, hero_pose);

    const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
    const auto hero_ghost_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.35f, false);
    const auto hero_ghost_atk_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.55f, true);

    // 6) Populate PhysicsWorld2D from SceneDescriptor
    umbra::physics::PhysicsWorld2D phys_world(2.0f, 64u);
    float floor_top_y = -2.45f;
    for (const auto& p : scene_desc.platforms) {
        phys_world.add_box({p.min_x, p.min_y, p.max_x, p.max_y}, p.one_way);
        if (!p.one_way && p.max_y > floor_top_y - 0.5f && p.max_y < 0.0f) {
            floor_top_y = p.max_y;
        }
    }
    for (const auto& sl : scene_desc.slopes) {
        phys_world.add_slope(sl.a, sl.b);
    }
    phys_world.rebuild_broadphase();

    // 7) Spawn ECS actors (player + scene enemies)
    umbra::ecs::Registry registry;
    const umbra::ecs::Entity e_player = registry.create();

    umbra::physics::CharacterState2D player_state{};
    umbra::combat::CombatComponent player_combat{};
    umbra::combat::Hurtbox2D player_hurtbox{};

    std::vector<EnemyActor> enemies;
    auto reset_actors = [&]() {
        player_state = {};
        player_state.pos = scene_desc.player_spawn;
        player_state.prev_pos = player_state.pos;
        player_state.facing = 1;
        player_combat = {};
        player_hurtbox = {};
        player_hurtbox.hp = 100.0f;
        player_hurtbox.max_hp = 100.0f;
        player_hurtbox.team = 0u;

        enemies.clear();
        for (const auto& ed : scene_desc.enemies) {
            EnemyActor ea{};
            ea.entity = registry.create();
            const bool is_warden = (ed.archetype == "armored_warden");
            ea.archetype = is_warden ? umbra::gameplay::EnemyArchetype::ArmoredWarden
                                     : umbra::gameplay::EnemyArchetype::ShadowStalker;
            ea.state.pos = ed.pos;
            ea.state.prev_pos = ed.pos;
            ea.state.facing = -1;
            ea.state.half_extents = is_warden ? umbra::math::Vec2{0.58f, 1.05f}
                                              : umbra::math::Vec2{0.40f, 0.78f};
            ea.hurtbox.half_extents = is_warden ? umbra::math::Vec2{0.62f, 1.15f}
                                                : umbra::math::Vec2{0.42f, 0.85f};
            ea.hurtbox.hp = is_warden ? 240.0f : 110.0f;
            ea.hurtbox.max_hp = ea.hurtbox.hp;
            ea.hurtbox.team = 1u;
            ea.ai = is_warden ? umbra::gameplay::make_armored_warden_ai(ed.pos.x)
                              : umbra::gameplay::make_shadow_stalker_ai(ed.pos.x);
            ea.ai.patrol_radius = ed.patrol_radius;
            enemies.push_back(ea);
        }
    };
    reset_actors();

    // 8) Gameplay subsystems
    umbra::combat::CombatSystem combat_sys;
    umbra::gameplay::SparkParticlePool sparks(512u);
    umbra::art::SlashRibbonTrail slash_trail;
    umbra::art::AfterimagePool afterimages;
    afterimages.set_decay_rate(1.6f);

    umbra::gameplay::CameraConfig25D cam_cfg{};
    cam_cfg.follow_stiffness = 7.5f;
    cam_cfg.look_ahead_x = 1.40f;
    cam_cfg.vertical_offset = 1.55f;
    cam_cfg.min_x = -3.0f;
    cam_cfg.max_x = 3.0f;
    cam_cfg.min_y = -0.25f;
    cam_cfg.max_y = 2.60f;
    cam_cfg.max_shake_offset = 0.28f;
    umbra::gameplay::Camera25D camera(cam_cfg);
    camera.reset({0.0f, 0.0f});

    umbra::core::Pcg32 rng(0xBADC0FFEull, 2026ull);
    umbra::core::FixedClock clock(umbra::core::kFixedDt, 4u);
    constexpr float dt = umbra::core::kFixedDtF;
    constexpr float kHeroScale = 1.40f;

    std::vector<umbra::combat::CombatHitEvent> hit_events;
    hit_events.reserve(16u);
    std::vector<umbra::combat::CombatActorRef> actor_refs;
    actor_refs.reserve(enemies.size() + 1u);
    std::vector<float> captured_audio_lr;
    if (!out_wav_path.empty()) {
        captured_audio_lr.reserve(static_cast<std::size_t>(target_frames) * 800u * 2u);
    }

    float idle_anim_time = 0.0f;
    float slash_anim_time = 0.0f;
    float attack_blend = 0.0f;
    bool paused = false;
    uint32_t total_hits = 0u;
    uint32_t total_perfect_dodges = 0u;
    uint32_t frames_executed = 0u;
    bool prev_backdashing = false;
    umbra::combat::AttackMoveId prev_player_move = umbra::combat::AttackMoveId::None;

    auto build_render_scene = [&]() -> umbra::rhi::RenderScene25D {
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
        for (const auto& l : scene_desc.lights) {
            rscene.lights.push_back({l.pos, l.color, l.intensity, l.radius});
        }
        for (const auto& pil : scene_desc.pillars) {
            rscene.sprites.push_back({
                &pillar_sprite,
                umbra::art::Material25D::gothic_stone_default(),
                {pil.x, 0.45f},
                {1.50f, 5.80f},
                pil.z_layer,
                false,
                1.0f,
                false,
                {0.25f, 0.45f, 1.0f}
            });
        }

        // Indigo/cyan Alucard afterimages
        const umbra::art::Material25D hero_mat = umbra::art::Material25D::shadow_hunter_default();
        const umbra::math::Vec2 ghost_size{1.55f, 2.25f};
        const float ghost_feet_off = ghost_size.y * 0.5f - player_state.half_extents.y;
        for (const auto& slot : afterimages.slots()) {
            if (slot.alpha <= 0.02f) {
                continue;
            }
            rscene.sprites.push_back({
                slot.attacking ? &hero_ghost_atk_sprite : &hero_ghost_sprite,
                hero_mat,
                {slot.pos.x, slot.pos.y + ghost_feet_off},
                ghost_size,
                -0.12f,
                slot.facing < 0.0f,
                slot.alpha,
                true,
                slot.tint
            });
        }

        // Articulated 3D Shadow Hunter with smooth Idle <-> HeavySlash blending
        umbra::art::SkinnedAnimator::evaluate_blended(
            hero_model, 0u, idle_anim_time, 1u, slash_anim_time, attack_blend, true, hero_pose);

        umbra::art::Material25D live_hero_mat = hero_mat;
        live_hero_mat.hit_flash = player_hurtbox.hit_flash;
        rscene.skinned_meshes.push_back({
            &hero_model,
            hero_pose.bone_palette,
            live_hero_mat,
            {player_state.pos.x, player_state.pos.y - player_state.half_extents.y},
            kHeroScale,
            20.0f,
            -6.0f,
            0.04f,
            player_state.facing < 0
        });

        rscene.slash_points = slash_trail.sample_catmull_rom(4u);

        // HDR sparks from SoA pool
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
        for (uint32_t i = 0u; i < sparks.active_count(); ++i) {
            const float a = smax[i] > 1e-4f ? umbra::math::saturate(slife[i] / smax[i]) : 1.0f;
            rscene.sparks.push_back({
                {sx[i], sy[i]}, {spx[i], spy[i]}, {scr[i], scg[i], scb[i]}, srad[i], a
            });
        }

        return rscene;
    };

    // Keep enemy procedural sprites alive across render_frame()
    std::vector<umbra::art::MultiLayerSprite25D> enemy_sprites;
    enemy_sprites.resize(enemies.size());

    auto append_enemies_to_scene = [&](umbra::rhi::RenderScene25D& rscene) {
        enemy_sprites.resize(enemies.size());
        for (std::size_t i = 0; i < enemies.size(); ++i) {
            const auto& ea = enemies[i];
            if (!ea.hurtbox.alive()) {
                continue;
            }
            const bool is_warden = (ea.archetype == umbra::gameplay::EnemyArchetype::ArmoredWarden);
            enemy_sprites[i] = is_warden
                ? umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, ea.anim_phase, ea.telegraph_ratio)
                : umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, ea.anim_phase, ea.telegraph_ratio);

            umbra::art::Material25D emat = umbra::art::Material25D::shadow_hunter_default();
            emat.hit_flash = ea.hurtbox.hit_flash;
            if (is_warden) {
                emat.rim_color = {1.00f, 0.48f, 0.16f};
                emat.rim_intensity = 1.85f;
                emat.emissive_intensity = 2.6f + 1.4f * ea.telegraph_ratio;
            } else {
                emat.rim_color = {0.72f, 0.25f, 1.00f};
                emat.rim_intensity = 1.60f;
            }
            const umbra::math::Vec2 sz = is_warden ? umbra::math::Vec2{2.30f, 2.90f}
                                                   : umbra::math::Vec2{1.50f, 2.05f};
            const float feet_off = sz.y * 0.5f - ea.state.half_extents.y;
            rscene.sprites.push_back({
                &enemy_sprites[i],
                emat,
                {ea.state.pos.x, ea.state.pos.y + feet_off},
                sz,
                is_warden ? -0.02f : 0.0f,
                ea.state.facing < 0,
                1.0f,
                false,
                {0.25f, 0.45f, 1.0f}
            });
        }
    };

    // 9) Main game loop
    using Clock = std::chrono::steady_clock;
    auto prev_tp = Clock::now();
    umbra::rhi::RenderStats last_render_stats{};

    while (!window->should_close()) {
        if (window->is_headless() && frames_executed >= target_frames) {
            break;
        }

        // Deterministic combat choreography in headless mode via inject_headless_input
        if (window->is_headless()) {
            umbra::platform::WindowInputState h_in{};
            const uint32_t f = frames_executed;
            if (f < 26u) {
                h_in.character.move_x = 1.0f;
            } else if (f < 48u) {
                h_in.character.move_x = 1.0f;
                h_in.character.jump_held = (f >= 26u && f < 38u);
                h_in.character.attack_pressed = (f == 32u);
            } else if (f < 98u) {
                if (!enemies.empty()) {
                    const float dx = enemies[0].state.pos.x - player_state.pos.x;
                    if (dx > 1.35f) {
                        h_in.character.move_x = 1.0f;
                    } else if (dx < -1.35f) {
                        h_in.character.move_x = -1.0f;
                    }
                }
                if (f == 58u || f == 68u || f == 79u || f == 90u) {
                    h_in.character.attack_pressed = true;
                }
            } else {
                h_in.character.backdash_pressed = (f == 100u);
            }
            window->inject_headless_input(h_in);
        }

        window->poll_events();
        if (window->consume_resized() && using_swapchain) {
            (void)swapchain_renderer.resize(window->framebuffer_width(), window->framebuffer_height());
        }

        const umbra::platform::WindowInputState input = window->sample_input();
        if (input.quit_requested) {
            window->request_close();
            break;
        }
        if (input.toggle_pause_pressed) {
            paused = !paused;
        }
        if (input.respawn_pressed) {
            reset_actors();
        }

        double frame_dt = 1.0 / 60.0;
        if (!window->is_headless()) {
            const auto now_tp = Clock::now();
            frame_dt = std::clamp(std::chrono::duration<double>(now_tp - prev_tp).count(), 0.0, 0.05);
            prev_tp = now_tp;
        }

        if (!paused) {
            bool consumed_one_shots = false;
            (void)clock.advance(frame_dt, [&](double) {
                umbra::physics::CharacterInput pin = input.character;
                if (consumed_one_shots) {
                    pin.jump_pressed = false;
                    pin.jump_released = false;
                    pin.attack_pressed = false;
                    pin.backdash_pressed = false;
                }
                consumed_one_shots = true;

                phys_world.step_character(player_state, pin, scene_desc.tuning, dt);
                combat_sys.update_player_combat(player_combat, player_state, pin, dt);
                combat_sys.tick_hurtbox(player_hurtbox, dt);

                // Trigger PCM SFX on new player swing or backdash
                if (player_combat.move != prev_player_move && player_combat.is_attacking()) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                        kSfxSwordSlash, player_state.pos.x, player_state.pos.y, 0.85f, 1.0f));
                }
                prev_player_move = player_combat.move;

                const bool now_backdashing = player_state.is_backdashing();
                if (now_backdashing && !prev_backdashing) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                        kSfxBackdash, player_state.pos.x, player_state.pos.y, 0.80f, 1.0f));
                }
                prev_backdashing = now_backdashing;

                if (now_backdashing && (clock.tick_count() % 5u == 0u)) {
                    const bool alt = ((clock.tick_count() / 5u) & 1u) != 0u;
                    afterimages.spawn(
                        player_state.pos,
                        static_cast<float>(player_state.facing),
                        idle_anim_time,
                        player_combat.is_attacking(),
                        alt ? umbra::math::Vec3{0.34f, 0.85f, 1.00f}
                            : umbra::math::Vec3{0.20f, 0.48f, 1.00f},
                        0.85f);
                }

                // Update enemies (AI + Physics + Combat)
                for (auto& ea : enemies) {
                    const auto ai_out = umbra::gameplay::update_enemy_ai(
                        ea.ai, ea.state, ea.hurtbox.alive(),
                        ea.hurtbox.hitstun_ticks > 0u, player_state.pos);
                    ea.telegraph_ratio = ai_out.telegraph_ratio;
                    if (ai_out.trigger_attack) {
                        const bool is_warden = (ea.archetype == umbra::gameplay::EnemyArchetype::ArmoredWarden);
                        combat_sys.start_attack(
                            ea.combat,
                            is_warden ? umbra::combat::AttackMoveId::WardenSlam
                                      : umbra::combat::AttackMoveId::StalkerLunge);
                        if (is_warden) {
                            (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                                kSfxWardenSlam, ea.state.pos.x, ea.state.pos.y, 0.90f, 1.0f));
                        }
                    }
                    umbra::physics::CharacterInput ein{};
                    ein.move_x = ai_out.move_x;
                    ea.state.facing = ai_out.desired_facing >= 0.0f ? int8_t{1} : int8_t{-1};
                    umbra::physics::SoTNTuning etuning = scene_desc.tuning;
                    etuning.max_run_speed = ea.ai.move_speed;
                    phys_world.step_character(ea.state, ein, etuning, dt);
                    combat_sys.tick_combat(ea.combat, ea.hurtbox, dt);
                    ea.anim_phase += dt * 2.2f;
                }

                // Resolve combat hits across all actors
                actor_refs.clear();
                actor_refs.push_back({e_player, &player_state, &player_combat, &player_hurtbox});
                for (auto& ea : enemies) {
                    actor_refs.push_back({ea.entity, &ea.state, &ea.combat, &ea.hurtbox});
                }
                combat_sys.resolve_hits(actor_refs, hit_events, &mixer.command_queue());

                for (const auto& ev : hit_events) {
                    if (ev.dodged_via_iframes) {
                        ++total_perfect_dodges;
                        sparks.emit_dodge_ring(ev.contact_pos, 28u, {0.45f, 1.85f, 3.60f});
                        camera.add_trauma(0.24f, {0.0f, 0.6f});
                        (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                            kSfxPerfectDodge, ev.contact_pos.x, ev.contact_pos.y, 0.90f, 1.0f));
                    } else {
                        ++total_hits;
                        const bool heavy = (ev.move == umbra::combat::AttackMoveId::HeavyFinisher ||
                                            ev.move == umbra::combat::AttackMoveId::WardenSlam);
                        const umbra::math::Vec2 bdir = umbra::math::normalize(
                            umbra::math::Vec2{ev.knockback.x, std::max(ev.knockback.y, 1.4f)});
                        sparks.emit_burst(
                            ev.contact_pos, bdir, heavy ? 56u : 32u,
                            heavy ? umbra::math::Vec3{4.2f, 1.45f, 0.35f}
                                  : umbra::math::Vec3{3.2f, 1.15f, 0.42f},
                            rng, 3.8f, 11.5f);
                        camera.add_trauma(heavy ? 0.58f : 0.32f, bdir);
                        (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                            kSfxHeavyImpact, ev.contact_pos.x, ev.contact_pos.y, heavy ? 0.95f : 0.72f, 1.0f));
                    }
                }

                // Smooth Idle <-> HeavySlash blend + real 3D weapon socket slash trail
                idle_anim_time += dt;
                if (player_combat.is_attacking()) {
                    attack_blend = std::min(1.0f, attack_blend + dt * 16.0f);
                    const float clip_dur = hero_model.clips.size() > 1u ? hero_model.clips[1].duration : 0.6f;
                    slash_anim_time = player_combat.swing_progress() * clip_dur;
                    if (clock.tick_count() % 2u == 0u) {
                        umbra::art::SkinnedAnimator::evaluate_blended(
                            hero_model, 0u, idle_anim_time, 1u, slash_anim_time, attack_blend, true, hero_pose);
                        if (hero_pose.has_weapon_sockets) {
                            umbra::rhi::SkinnedMeshDrawCmd tmp_cmd{};
                            tmp_cmd.world_pos = {player_state.pos.x, player_state.pos.y - player_state.half_extents.y};
                            tmp_cmd.world_scale = kHeroScale;
                            tmp_cmd.yaw_degrees = 20.0f;
                            tmp_cmd.pitch_degrees = -6.0f;
                            tmp_cmd.flip_x = player_state.facing < 0;
                            slash_trail.emit(
                                project_socket_to_world(hero_pose.weapon_base_world, tmp_cmd),
                                project_socket_to_world(hero_pose.weapon_tip_world, tmp_cmd),
                                0.32f);
                        }
                    }
                } else {
                    attack_blend = std::max(0.0f, attack_blend - dt * 10.0f);
                }

                slash_trail.update(dt);
                afterimages.update(dt);
                sparks.update(dt, -24.0f, floor_top_y);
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

        // Deterministic 48 kHz audio pump in headless mode (800 stereo frames @ 60 fps = 48 kHz)
        if (window->is_headless() || !using_swapchain) {
            (void)audio_device.pump_frames_deterministic(
                kSampleRate / 60u,
                out_wav_path.empty() ? nullptr : &captured_audio_lr);
        }

        const bool is_last_headless = window->is_headless() && (frames_executed + 1u == target_frames);
        if (using_swapchain) {
            auto rscene = build_render_scene();
            append_enemies_to_scene(rscene);
            (void)swapchain_renderer.render_and_present(rscene);
            last_render_stats = swapchain_renderer.stats();
        } else if (!window->is_headless() || is_last_headless) {
            auto rscene = build_render_scene();
            append_enemies_to_scene(rscene);
            offscreen_backend->render_frame(rscene);
            last_render_stats = offscreen_backend->stats();
        }

        ++frames_executed;
    }

    if (audio_device.is_running()) {
        audio_device.stop();
    }

    // Export headless PPM frame if requested
    bool frame_saved = false;
    if (!out_frame_path.empty() && offscreen_backend) {
        ensure_parent_dir(out_frame_path);
        frame_saved = offscreen_backend->save_ppm(out_frame_path);
        if (!frame_saved) {
            std::cerr << "[ERROR] Failed to write PPM frame to: " << out_frame_path << '\n';
            return 1;
        }
    }

    // Export 48 kHz stereo WAV capture if requested
    bool wav_saved = false;
    double audio_rms = 0.0;
    if (!out_wav_path.empty() && !captured_audio_lr.empty()) {
        double sq_sum = 0.0;
        for (float s : captured_audio_lr) {
            sq_sum += static_cast<double>(s) * s;
        }
        audio_rms = std::sqrt(sq_sum / static_cast<double>(captured_audio_lr.size()));
        ensure_parent_dir(out_wav_path);
        const auto res = umbra::audio::save_wav_16bit(out_wav_path, captured_audio_lr, kSampleRate, 2u);
        if (!res.has_value()) {
            std::cerr << "[ERROR] Failed to write WAV capture: " << res.error() << '\n';
            return 1;
        }
        wav_saved = true;
    }

    const std::string_view render_backend_name =
        using_swapchain ? swapchain_renderer.device_name()
                        : (offscreen_backend ? offscreen_backend->backend_name() : "None");

    std::cout << "========================================================================\n";
    std::cout << "Umbra25D Game Runtime (v0.2.0 — Zero Editor Coupling)\n";
    std::cout << "  Window Backend : " << window->backend_name()
              << " (" << window->framebuffer_width() << "x" << window->framebuffer_height() << ")\n";
    std::cout << "  Render Backend : " << render_backend_name << '\n';
    std::cout << "  Audio Backend  : " << audio_device.backend_name()
              << " (" << audio_device.frames_mixed() << " stereo frames @ " << kSampleRate << " Hz)\n";
    std::cout << "  Scene Loaded   : " << scene_desc.name
              << (loaded_from_disk ? (" (" + scene_path + ")") : " (built-in fallback)") << '\n';
    std::cout << "  Simulation     : frames=" << frames_executed
              << ", ticks=" << clock.tick_count()
              << " @ 120Hz (" << std::fixed << std::setprecision(2) << clock.sim_time() << " s)\n";
    std::cout << "  Combat Stats   : hits=" << total_hits
              << ", perfect_dodges=" << total_perfect_dodges
              << ", player_hp=" << player_hurtbox.hp << '/' << player_hurtbox.max_hp << '\n';
    std::cout << "  Render Stats   : draw_calls=" << last_render_stats.draw_calls
              << ", sprites=" << last_render_stats.sprites_drawn
              << ", render_ms=" << std::setprecision(2) << last_render_stats.render_ms << " ms\n";
    if (frame_saved) {
        std::cout << "  Frame Output   : " << out_frame_path << '\n';
    }
    if (wav_saved) {
        std::cout << "  Audio Output   : " << out_wav_path
                  << " (RMS=" << std::setprecision(4) << audio_rms << ")\n";
    }
    std::cout << "========================================================================\n";

    if (using_swapchain) {
        swapchain_renderer.shutdown();
    }
    return 0;
}
