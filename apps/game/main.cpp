#include "umbra/art/Art25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/audio/Audio2D.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/BgmStreamer.hpp"
#include "umbra/audio/WavLoader.hpp"
#include "umbra/combat/Combat2D.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/ecs/Ecs.hpp"
#include "umbra/game/GameSystems.hpp"
#include "umbra/gameplay/Camera25D.hpp"
#include "umbra/gameplay/EnemyAI.hpp"
#include "umbra/gameplay/SparkParticles.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/HudRenderer.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/scene/SceneSerializer.hpp"
#include "umbra/scene/TiledLoader.hpp"
#include "umbra/scripting/ScriptHost.hpp"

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

std::string resolve_asset_path(const std::string& rel) {
    if (rel.empty()) {
        return {};
    }
    if (std::filesystem::exists(rel)) {
        return rel;
    }
    const std::filesystem::path up1 = std::filesystem::path("..") / rel;
    if (std::filesystem::exists(up1)) {
        return up1.string();
    }
    const std::filesystem::path up2 = std::filesystem::path("../..") / rel;
    if (std::filesystem::exists(up2)) {
        return up2.string();
    }
    return rel;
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

umbra::scene::SceneDescriptor make_fallback_gothic_scene(uint32_t room_id) {
    umbra::scene::SceneDescriptor sc{};
    sc.name = (room_id == 2u) ? "03_Throne_of_Ash" : "01_Cathedral_Nave";
    sc.player_spawn = {-5.5f, -1.70f};
    sc.tuning = umbra::physics::SoTNTuning{};
    sc.platforms = {
        {-11.0f, -3.70f, 11.0f, -2.45f, false},
        {-7.5f, -0.85f, -4.25f, -0.55f, true},
        { 4.25f, -0.85f,  7.5f, -0.55f, true}
    };
    sc.pillars = {
        {-6.4f, -0.35f},
        {-2.4f, -0.38f},
        { 2.4f, -0.38f},
        { 6.4f, -0.35f}
    };
    sc.lights = {
        {{-5.6f, 1.35f, 1.55f}, {1.00f, 0.56f, 0.18f}, 3.8f, 8.4f},
        {{ 5.6f, 1.65f, 1.55f}, {0.26f, 0.72f, 1.00f}, 3.6f, 8.2f},
        {{ 0.2f, -0.90f, 1.35f}, {1.00f, 0.18f, 0.26f}, 4.5f, 7.0f}
    };
    if (room_id == 2u) {
        sc.enemies = {{"armored_warden", {4.8f, -1.40f}, 3.5f}};
    } else {
        sc.enemies = {
            {"shadow_stalker", {1.75f, -1.67f}, 2.4f},
            {"armored_warden", {5.50f, -1.40f}, 2.0f}
        };
    }
    return sc;
}

struct EnemyActor {
    umbra::ecs::Entity entity = umbra::ecs::kNullEntity;
    umbra::gameplay::EnemyArchetype archetype = umbra::gameplay::EnemyArchetype::ShadowStalker;
    umbra::physics::CharacterState2D state{};
    umbra::combat::CombatComponent combat{};
    umbra::combat::Hurtbox2D hurtbox{};
    umbra::gameplay::EnemyAIComponent ai{};
    bool is_boss = false;
    bool defeat_reported = false;
    float anim_phase = 0.0f;
    float telegraph_ratio = 0.0f;
};

struct ScriptHostContext {
    umbra::game::WorldMap* world_map = nullptr;
    umbra::gameplay::SparkParticlePool* sparks = nullptr;
    umbra::audio::PositionalMixer2D* mixer = nullptr;
    umbra::core::Pcg32* rng = nullptr;
    std::string* banner_text = nullptr;
    float* banner_timer = nullptr;
    uint32_t script_logs = 0u;
    uint32_t portals_unlocked = 0u;
};

void host_log_msg(void* ud, const char* msg) {
    auto* ctx = static_cast<ScriptHostContext*>(ud);
    if (ctx != nullptr && msg != nullptr) {
        ++ctx->script_logs;
    }
}

void host_emit_sparks(void* ud, float x, float y, std::uint32_t count) {
    auto* ctx = static_cast<ScriptHostContext*>(ud);
    if (ctx != nullptr && ctx->sparks != nullptr && ctx->rng != nullptr) {
        ctx->sparks->emit_burst(
            {x, y}, {0.0f, 1.0f}, count, {4.2f, 1.5f, 0.4f}, *ctx->rng, 3.5f, 11.5f);
    }
}

void host_play_sfx(void* ud, std::uint16_t clip_id, float x, float y) {
    auto* ctx = static_cast<ScriptHostContext*>(ud);
    if (ctx != nullptr && ctx->mixer != nullptr) {
        (void)ctx->mixer->submit(umbra::audio::AudioCmd::play_pcm(clip_id, x, y, 0.90f, 1.0f));
    }
}

void host_show_banner(void* ud, const char* text) {
    auto* ctx = static_cast<ScriptHostContext*>(ud);
    if (ctx != nullptr && ctx->banner_text != nullptr && ctx->banner_timer != nullptr && text != nullptr) {
        *ctx->banner_text = text;
        *ctx->banner_timer = 2.6f;
    }
}

void host_unlock_room_portal(void* ud, std::uint32_t room_id) {
    auto* ctx = static_cast<ScriptHostContext*>(ud);
    if (ctx != nullptr && ctx->world_map != nullptr) {
        ctx->world_map->mark_room_cleared(room_id);
        ++ctx->portals_unlocked;
    }
}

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
    uint32_t initial_room_id = 0u;
    bool vsync = true;
    bool explicit_scene = false;
    std::string scene_path;
    std::string bgm_path;
    std::string out_frame_path;
    std::string out_wav_path;
    std::string save_out_path;
    std::string module_path;
#if defined(UMBRA_SAMPLE_MODULE_PATH)
    module_path = UMBRA_SAMPLE_MODULE_PATH;
#endif
    umbra::rhi::BackendKind backend_kind = umbra::rhi::BackendKind::Auto;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--headless") {
            force_headless = true;
        } else if (arg.starts_with("--frames=")) {
            (void)parse_u32(arg.substr(9), target_frames);
        } else if (arg.starts_with("--room=")) {
            (void)parse_u32(arg.substr(7), initial_room_id);
        } else if (arg.starts_with("--scene=")) {
            scene_path = std::string(arg.substr(8));
            explicit_scene = true;
        } else if (arg.starts_with("--bgm=")) {
            bgm_path = std::string(arg.substr(6));
        } else if (arg.starts_with("--vsync=")) {
            vsync = (arg.substr(8) != "off");
        } else if (arg.starts_with("--backend=")) {
            backend_kind = parse_backend(arg.substr(10));
        } else if (arg.starts_with("--out-frame=")) {
            out_frame_path = std::string(arg.substr(12));
        } else if (arg.starts_with("--out-wav=")) {
            out_wav_path = std::string(arg.substr(10));
        } else if (arg.starts_with("--save-out=")) {
            save_out_path = std::string(arg.substr(11));
        } else if (arg.starts_with("--module=")) {
            module_path = std::string(arg.substr(9));
        } else if (arg == "--help" || arg == "-h") {
            std::cout
                << "Usage: umbra_game [--headless] [--frames=120] [--room=0|1|2]\n"
                << "                  [--scene=path.uscene|.tmj|.json] [--bgm=path.ogg|.wav]\n"
                << "                  [--vsync=on|off] [--backend=auto|vulkan|headless]\n"
                << "                  [--module=path.so] [--out-frame=frame.ppm]\n"
                << "                  [--out-wav=audio.wav] [--save-out=campaign.usave]\n";
            return 0;
        }
    }

    target_frames = std::max(target_frames, 1u);
    initial_room_id = std::min(initial_room_id, 2u);

    // 1) Campaign WorldMap (3 interconnected rooms)
    umbra::game::WorldMap world_map = umbra::game::WorldMap::create_default_castle_campaign();
    for (uint32_t r = 0u; r < initial_room_id; ++r) {
        world_map.enter_room(r);
        world_map.mark_room_cleared(r);
    }
    world_map.enter_room(initial_room_id);

    auto load_room_scene = [&](uint32_t room_id, bool use_override) -> std::pair<umbra::scene::SceneDescriptor, bool> {
        static constexpr std::array<const char*, 3> kNumberedScenes = {
            "assets/scenes/01_cathedral_nave.uscene",
            "assets/scenes/02_bell_tower.uscene",
            "assets/scenes/03_throne_of_ash.uscene"
        };
        std::vector<std::string> candidates;
        if (use_override && !scene_path.empty()) {
            candidates.push_back(scene_path);
        }
        if (room_id < kNumberedScenes.size()) {
            candidates.emplace_back(kNumberedScenes[room_id]);
        }
        if (const auto* node = world_map.find_room(room_id); node != nullptr && !node->scene_path.empty()) {
            candidates.push_back(node->scene_path);
        }
        for (const std::string& cand : candidates) {
            const std::string resolved = resolve_asset_path(cand);
            if (!resolved.empty() && std::filesystem::exists(resolved)) {
                const bool is_tiled = resolved.ends_with(".tmj") || resolved.ends_with(".json");
                const auto res = is_tiled
                    ? umbra::scene::load_tiled_tmj_file(resolved)
                    : umbra::scene::load_scene_file(resolved);
                if (res.has_value()) {
                    return {*res, true};
                }
            }
        }
        return {make_fallback_gothic_scene(room_id), false};
    };

    auto [scene_desc, loaded_from_disk] = load_room_scene(world_map.current_room_id(), explicit_scene);

    // 2) Create window (GLFW desktop or Headless)
    umbra::platform::WindowDesc win_desc{};
    win_desc.width = force_headless ? 960u : 1280u;
    win_desc.height = force_headless ? 540u : 720u;
    win_desc.title = "Umbra25D v1.1.0 — " + world_map.current_room().name;
    win_desc.vsync = vsync;
    auto window = umbra::platform::create_window(win_desc, force_headless);
    if (!window) {
        std::cerr << "[ERROR] Failed to create platform window.\n";
        return 1;
    }

    // 3) Renderer (Vulkan 1.3 Swapchain for live window, or offscreen IRenderBackend)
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

    // 4) Audio Mixer + 5 Procedural PCM SFX + AudioDevice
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

    umbra::audio::BgmStreamer bgm(kSampleRate);
    bgm.set_volume(0.45f);
    if (!bgm_path.empty()) {
        const std::string resolved_bgm = resolve_asset_path(bgm_path);
        if (const auto bres = bgm.load_file(resolved_bgm, 0.0f); !bres.has_value()) {
            bgm.load_procedural_cathedral_bgm(kSampleRate, 0.0f);
        }
    } else {
        bgm.load_procedural_cathedral_bgm(kSampleRate, 0.0f);
    }

    umbra::audio::AudioDeviceConfig audio_cfg{};
    audio_cfg.sample_rate = kSampleRate;
    audio_cfg.frames_per_buffer = 256u;
    audio_cfg.prefer_null_device = window->is_headless() || !using_swapchain;
    umbra::audio::AudioDevice audio_device(mixer, audio_cfg);
    audio_device.attach_bgm(&bgm);
    if (!window->is_headless() && using_swapchain) {
        (void)audio_device.start();
    }

    // 5) Procedural 3D Hero + 2.5D Sprites
    const umbra::assets::GltfModel hero_model =
        umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    umbra::art::EvaluatedPose hero_pose{};
    umbra::art::SkinnedAnimator::evaluate_bind_pose(hero_model, hero_pose);

    const auto pillar_sprite = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
    const auto hero_ghost_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.35f, false);
    const auto hero_ghost_atk_sprite = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.55f, true);

    // 6) Gameplay subsystems + Hot-Reloadable Script Module
    umbra::physics::PhysicsWorld2D phys_world(2.0f, 64u);
    umbra::ecs::Registry registry;
    const umbra::ecs::Entity e_player = registry.create();
    umbra::physics::CharacterState2D player_state{};
    umbra::combat::CombatComponent player_combat{};
    umbra::combat::Hurtbox2D player_hurtbox{};
    std::vector<EnemyActor> enemies;
    umbra::game::BossState boss_state{};
    float floor_top_y = -2.45f;

    umbra::combat::CombatSystem combat_sys;
    umbra::gameplay::SparkParticlePool sparks(512u);
    umbra::art::SlashRibbonTrail slash_trail;
    umbra::art::AfterimagePool afterimages;
    afterimages.set_decay_rate(1.6f);
    umbra::core::Pcg32 rng(0xBADC0FFEull, 2026ull);

    std::string banner_text = world_map.current_room().name;
    float banner_timer = 2.0f;

    ScriptHostContext script_ctx{};
    script_ctx.world_map = &world_map;
    script_ctx.sparks = &sparks;
    script_ctx.mixer = &mixer;
    script_ctx.rng = &rng;
    script_ctx.banner_text = &banner_text;
    script_ctx.banner_timer = &banner_timer;

    umbra::scripting::UmbraScriptHostServices host_services{};
    host_services.user_data = &script_ctx;
    host_services.log_msg = &host_log_msg;
    host_services.emit_sparks = &host_emit_sparks;
    host_services.play_sfx = &host_play_sfx;
    host_services.show_banner = &host_show_banner;
    host_services.unlock_room_portal = &host_unlock_room_portal;

    umbra::scripting::HotReloadModule script_module;
    umbra::scripting::RoomScriptEngine script_engine;
    if (!module_path.empty() && std::filesystem::exists(module_path)) {
        if (script_module.load(module_path, host_services)) {
            script_engine.attach_module(&script_module);
        }
    }

    auto setup_room_world = [&](std::optional<umbra::math::Vec2> spawn_override = std::nullopt) {
        phys_world.clear();
        floor_top_y = -2.45f;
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

        player_state = {};
        player_state.pos = spawn_override.value_or(scene_desc.player_spawn);
        if (window->is_headless() && world_map.current_room().is_boss_room && !spawn_override.has_value()) {
            player_state.pos.x = 0.2f;
        }
        player_state.prev_pos = player_state.pos;
        player_state.facing = 1;
        player_combat = {};
        player_hurtbox = {};
        player_hurtbox.hp = 100.0f;
        player_hurtbox.max_hp = 100.0f;
        player_hurtbox.team = 0u;

        enemies.clear();
        boss_state = umbra::game::BossState{};
        const bool is_boss_room = world_map.current_room().is_boss_room;
        bool boss_assigned = false;

        for (const auto& ed : scene_desc.enemies) {
            EnemyActor ea{};
            ea.entity = registry.create();
            const bool is_warden = (ed.archetype == "armored_warden");
            ea.archetype = is_warden ? umbra::gameplay::EnemyArchetype::ArmoredWarden
                                     : umbra::gameplay::EnemyArchetype::ShadowStalker;
            ea.is_boss = is_boss_room && is_warden && !boss_assigned;
            if (ea.is_boss) {
                boss_assigned = true;
            }
            ea.state.pos = ed.pos;
            ea.state.prev_pos = ed.pos;
            ea.state.facing = -1;
            ea.state.half_extents = is_warden ? umbra::math::Vec2{0.62f, 1.08f}
                                              : umbra::math::Vec2{0.40f, 0.78f};
            ea.hurtbox.half_extents = is_warden ? umbra::math::Vec2{0.66f, 1.18f}
                                                : umbra::math::Vec2{0.42f, 0.85f};
            ea.hurtbox.hp = ea.is_boss ? 180.0f : (is_warden ? 220.0f : 110.0f);
            ea.hurtbox.max_hp = ea.hurtbox.hp;
            ea.hurtbox.team = 1u;
            ea.ai = is_warden ? umbra::gameplay::make_armored_warden_ai(ed.pos.x)
                              : umbra::gameplay::make_shadow_stalker_ai(ed.pos.x);
            ea.ai.patrol_radius = ed.patrol_radius;
            enemies.push_back(ea);
        }

        umbra::scripting::UmbraScriptEvent enter_ev{};
        enter_ev.kind = umbra::scripting::UmbraScriptEventKind::OnEnterRoom;
        enter_ev.room_id = world_map.current_room_id();
        enter_ev.pos_x = player_state.pos.x;
        enter_ev.pos_y = player_state.pos.y;
        script_engine.emit(enter_ev, host_services);
    };
    setup_room_world();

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

    umbra::core::FixedClock clock(umbra::core::kFixedDt, 4u);
    constexpr float dt = umbra::core::kFixedDtF;
    constexpr float kHeroScale = 1.40f;

    std::vector<umbra::combat::CombatHitEvent> hit_events;
    hit_events.reserve(16u);
    std::vector<umbra::combat::CombatActorRef> actor_refs;
    actor_refs.reserve(8u);
    std::vector<float> captured_audio_lr;
    if (!out_wav_path.empty()) {
        captured_audio_lr.reserve(static_cast<std::size_t>(target_frames) * 800u * 2u);
    }

    float idle_anim_time = 0.0f;
    float slash_anim_time = 0.0f;
    float attack_blend = 0.0f;
    bool paused = false;
    uint32_t total_hits = 0u;
    uint32_t combo_count = 0u;
    uint32_t enemies_defeated = 0u;
    uint32_t total_perfect_dodges = 0u;
    uint32_t frames_executed = 0u;
    bool boss_defeated = false;
    bool prev_backdashing = false;
    umbra::combat::AttackMoveId prev_player_move = umbra::combat::AttackMoveId::None;
    umbra::math::Vec2 last_checkpoint_pos = player_state.pos;

    std::vector<umbra::art::MultiLayerSprite25D> enemy_sprites;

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

        enemy_sprites.resize(enemies.size());
        for (std::size_t i = 0; i < enemies.size(); ++i) {
            const auto& ea = enemies[i];
            if (!ea.hurtbox.alive()) {
                continue;
            }
            const bool is_warden = (ea.archetype == umbra::gameplay::EnemyArchetype::ArmoredWarden);
            const float tele = ea.is_boss ? std::max(ea.telegraph_ratio, boss_state.enraged() ? 0.85f : 0.0f)
                                          : ea.telegraph_ratio;
            enemy_sprites[i] = is_warden
                ? umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, ea.anim_phase, tele)
                : umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, ea.anim_phase, tele);

            umbra::art::Material25D emat = umbra::art::Material25D::shadow_hunter_default();
            emat.hit_flash = ea.hurtbox.hit_flash;
            if (is_warden) {
                emat.rim_color = (ea.is_boss && boss_state.enraged())
                    ? umbra::math::Vec3{1.00f, 0.22f, 0.14f}
                    : umbra::math::Vec3{1.00f, 0.48f, 0.16f};
                emat.rim_intensity = (ea.is_boss && boss_state.enraged()) ? 2.4f : 1.85f;
                emat.emissive_intensity = 2.6f + 1.6f * tele;
            } else {
                emat.rim_color = {0.72f, 0.25f, 1.00f};
                emat.rim_intensity = 1.60f;
            }
            const umbra::math::Vec2 sz = ea.is_boss
                ? umbra::math::Vec2{2.60f, 3.25f}
                : (is_warden ? umbra::math::Vec2{2.30f, 2.90f} : umbra::math::Vec2{1.50f, 2.05f});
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

        rscene.slash_points = slash_trail.sample_catmull_rom(4u);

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

    auto build_hud_state = [&]() -> umbra::rhi::HudState {
        umbra::rhi::HudState hud{};
        hud.player_hp = player_hurtbox.hp;
        hud.player_max_hp = player_hurtbox.max_hp;
        hud.combo_count = combo_count;
        hud.perfect_dodges = total_perfect_dodges;
        hud.room_name = world_map.current_room().name;
        hud.banner_text = banner_text;
        hud.banner_alpha = umbra::math::saturate(banner_timer / 1.0f);
        hud.paused = paused;
        hud.victory = boss_defeated;
        hud.game_over = !player_hurtbox.alive();

        for (const auto& ea : enemies) {
            if (ea.is_boss && ea.hurtbox.alive()) {
                hud.boss_active = true;
                hud.boss_name = boss_state.name;
                hud.boss_hp = ea.hurtbox.hp;
                hud.boss_max_hp = ea.hurtbox.max_hp;
                hud.boss_phase = boss_state.phase;
                break;
            }
        }

        for (const auto& rn : world_map.rooms()) {
            hud.minimap_rooms.push_back({
                rn.grid_x,
                rn.grid_y,
                rn.visited,
                rn.id == world_map.current_room_id(),
                rn.cleared,
                rn.checkpoint.has_value(),
                rn.is_boss_room
            });
        }
        return hud;
    };

    // 7) Main Game Loop
    using Clock = std::chrono::steady_clock;
    auto prev_tp = Clock::now();
    umbra::rhi::RenderStats last_render_stats{};

    while (!window->should_close()) {
        if (window->is_headless() && frames_executed >= target_frames) {
            break;
        }

        // Deterministic choreography for headless showcase/CI runs
        if (window->is_headless()) {
            umbra::platform::WindowInputState h_in{};
            const uint32_t f = frames_executed;
            const bool boss_room = world_map.current_room().is_boss_room;

            if (boss_room && !enemies.empty()) {
                const auto& boss_ea = enemies[0];
                const float dx = boss_ea.state.pos.x - player_state.pos.x;
                const auto& bmove = umbra::combat::get_move_data(boss_ea.combat.move);
                const bool boss_about_to_hit =
                    boss_ea.combat.is_attacking() &&
                    boss_ea.combat.move_tick + 6u >= bmove.startup_ticks &&
                    boss_ea.combat.move_tick < static_cast<uint16_t>(bmove.startup_ticks + bmove.active_ticks) &&
                    std::abs(dx) < 2.85f;

                if (boss_about_to_hit && player_state.backdash_cd_timer == 0u && !player_state.is_backdashing()) {
                    h_in.character.backdash_pressed = true;
                } else {
                    if (dx > 1.20f) {
                        h_in.character.move_x = 1.0f;
                    } else if (dx < -1.20f) {
                        h_in.character.move_x = -1.0f;
                    }
                    if (std::abs(dx) <= 2.35f && (f % 4u == 0u)) {
                        h_in.character.attack_pressed = true;
                    }
                }
            } else {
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
            setup_room_world(last_checkpoint_pos);
        }

        double frame_dt = 1.0 / 60.0;
        if (!window->is_headless()) {
            const auto now_tp = Clock::now();
            frame_dt = std::clamp(std::chrono::duration<double>(now_tp - prev_tp).count(), 0.0, 0.05);
            prev_tp = now_tp;
            if (script_module.is_loaded() && (frames_executed % 60u == 0u)) {
                (void)script_module.poll_reload(host_services);
            }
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

                // Update Enemies / Boss AI
                for (auto& ea : enemies) {
                    if (ea.is_boss) {
                        const auto b_out = umbra::game::update_boss_ai(
                            boss_state, ea.state, ea.hurtbox, player_state.pos);
                        ea.telegraph_ratio = b_out.telegraph_ratio;
                        if (b_out.entered_phase_2) {
                            umbra::scripting::UmbraScriptEvent pev{};
                            pev.kind = umbra::scripting::UmbraScriptEventKind::OnBossPhase;
                            pev.room_id = world_map.current_room_id();
                            pev.param_u32 = boss_state.phase;
                            pev.pos_x = ea.state.pos.x;
                            pev.pos_y = ea.state.pos.y;
                            script_engine.emit(pev, host_services);
                            camera.add_trauma(0.75f, {0.0f, 1.0f});
                        }
                        if (b_out.trigger_shockwave_vfx) {
                            sparks.emit_burst(
                                {ea.state.pos.x, ea.state.pos.y + 0.4f}, {0.0f, 1.0f},
                                64u, {4.5f, 1.1f, 0.25f}, rng, 4.5f, 12.5f);
                        }
                        if (b_out.trigger_attack) {
                            combat_sys.start_attack(ea.combat, b_out.desired_move);
                            (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                                kSfxWardenSlam, ea.state.pos.x, ea.state.pos.y, 0.92f, 1.0f));
                        }
                        umbra::physics::CharacterInput bin{};
                        bin.move_x = b_out.move_x;
                        ea.state.facing = b_out.desired_facing >= 0.0f ? int8_t{1} : int8_t{-1};
                        umbra::physics::SoTNTuning btuning = scene_desc.tuning;
                        btuning.max_run_speed = boss_state.enraged() ? 3.2f : 2.3f;
                        phys_world.step_character(ea.state, bin, btuning, dt);
                    } else {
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
                    }

                    combat_sys.tick_combat(ea.combat, ea.hurtbox, dt);
                    ea.anim_phase += dt * 2.2f;

                    if (!ea.hurtbox.alive() && !ea.defeat_reported) {
                        ea.defeat_reported = true;
                        ++enemies_defeated;
                        if (ea.is_boss) {
                            boss_defeated = true;
                        }
                        umbra::scripting::UmbraScriptEvent dev{};
                        dev.kind = umbra::scripting::UmbraScriptEventKind::OnEnemyDefeated;
                        dev.room_id = world_map.current_room_id();
                        dev.param_u32 = static_cast<uint32_t>(enemies.size());
                        dev.pos_x = ea.state.pos.x;
                        dev.pos_y = ea.state.pos.y;
                        script_engine.emit(dev, host_services);
                    }
                }

                // Resolve combat hits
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
                        if (!script_module.is_loaded()) {
                            (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(
                                kSfxPerfectDodge, ev.contact_pos.x, ev.contact_pos.y, 0.90f, 1.0f));
                        }
                        umbra::scripting::UmbraScriptEvent pev{};
                        pev.kind = umbra::scripting::UmbraScriptEventKind::OnPerfectDodge;
                        pev.room_id = world_map.current_room_id();
                        pev.pos_x = ev.contact_pos.x;
                        pev.pos_y = ev.contact_pos.y;
                        script_engine.emit(pev, host_services);
                    } else {
                        ++total_hits;
                        if (ev.attacker == e_player) {
                            ++combo_count;
                        }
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

                // Checkpoint & Portal checks
                if (world_map.try_activate_checkpoint(player_state.pos)) {
                    last_checkpoint_pos = player_state.pos;
                    player_hurtbox.hp = player_hurtbox.max_hp;
                    umbra::scripting::UmbraScriptEvent cev{};
                    cev.kind = umbra::scripting::UmbraScriptEventKind::OnCheckpoint;
                    cev.room_id = world_map.current_room_id();
                    cev.pos_x = player_state.pos.x;
                    cev.pos_y = player_state.pos.y;
                    script_engine.emit(cev, host_services);
                }
                if (!window->is_headless()) {
                    if (const auto portal = world_map.check_portal_transition(player_state.pos)) {
                        if (world_map.enter_room(portal->target_room_id)) {
                            auto [next_scene, next_ok] = load_room_scene(portal->target_room_id, false);
                            scene_desc = std::move(next_scene);
                            loaded_from_disk = next_ok;
                            setup_room_world(portal->target_spawn);
                        }
                    }
                }

                script_engine.tick(host_services);

                // Smooth Idle <-> HeavySlash blend + real 3D weapon sockets slash trail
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
                                0.34f);
                        }
                    }
                } else {
                    attack_blend = std::max(0.0f, attack_blend - dt * 10.0f);
                }

                banner_timer = std::max(0.0f, banner_timer - dt);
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

        if (window->is_headless() || !using_swapchain) {
            (void)audio_device.pump_frames_deterministic(
                kSampleRate / 60u,
                out_wav_path.empty() ? nullptr : &captured_audio_lr);
        }

        const bool is_last_headless = window->is_headless() && (frames_executed + 1u == target_frames);
        if (using_swapchain) {
            auto rscene = build_render_scene();
            const umbra::rhi::HudState live_hud = build_hud_state();
            (void)swapchain_renderer.render_and_present(rscene, &live_hud);
            last_render_stats = swapchain_renderer.stats();
        } else if (!window->is_headless() || is_last_headless) {
            auto rscene = build_render_scene();
            offscreen_backend->render_frame(rscene);
            last_render_stats = offscreen_backend->stats();
        }

        ++frames_executed;
    }

    if (audio_device.is_running()) {
        audio_device.stop();
    }
    audio_device.attach_bgm(nullptr);

    // 8) Export HUD-composited PPM frame if requested
    bool frame_saved = false;
    if (!out_frame_path.empty() && offscreen_backend) {
        ensure_parent_dir(out_frame_path);
        const auto fb = offscreen_backend->framebuffer_rgb8();
        std::vector<uint8_t> rgb_with_hud(fb.begin(), fb.end());
        const umbra::rhi::HudState hud = build_hud_state();
        umbra::rhi::HudRenderer::composite_rgb8(
            rgb_with_hud, offscreen_backend->width(), offscreen_backend->height(), hud);
        frame_saved = umbra::rhi::HudRenderer::save_rgb8_ppm(
            out_frame_path, rgb_with_hud, offscreen_backend->width(), offscreen_backend->height());
        if (!frame_saved) {
            std::cerr << "[ERROR] Failed to write HUD-composited PPM to: " << out_frame_path << '\n';
            return 1;
        }
    }

    // 9) Export 48 kHz stereo WAV capture if requested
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

    // 10) Export CRC32-protected campaign .usave if requested
    bool save_written = false;
    if (!save_out_path.empty()) {
        ensure_parent_dir(save_out_path);
        const umbra::game::SaveData save_data = umbra::game::capture_save(
            world_map,
            last_checkpoint_pos,
            player_hurtbox.hp,
            player_hurtbox.max_hp,
            enemies_defeated,
            total_perfect_dodges,
            boss_defeated);
        const auto sres = umbra::game::save_game_file(save_out_path, save_data);
        if (!sres.has_value()) {
            std::cerr << "[ERROR] Failed to write campaign save: " << sres.error() << '\n';
            return 1;
        }
        save_written = true;
    }

    const std::string_view render_backend_name =
        using_swapchain ? swapchain_renderer.device_name()
                        : (offscreen_backend ? offscreen_backend->backend_name() : "None");

    std::cout << "========================================================================\n";
    std::cout << "Umbra25D Game Runtime (v1.1.0 — BGM + Tiled + Live vk_hud + Boss + Save)\n";
    std::cout << "  Window Backend : " << window->backend_name()
              << " (" << window->framebuffer_width() << "x" << window->framebuffer_height() << ")\n";
    std::cout << "  Render Backend : " << render_backend_name << '\n';
    std::cout << "  Audio Backend  : " << audio_device.backend_name()
              << " (" << audio_device.frames_mixed() << " stereo frames @ " << kSampleRate
              << " Hz, BGM=\"" << bgm.track_name() << "\")\n";
    std::cout << "  Script Module  : " << (script_module.is_loaded() ? script_module.module_name() : "none")
              << " (logs=" << script_ctx.script_logs << ", banner=\"" << banner_text << "\")\n";
    std::cout << "  Campaign Room  : [" << world_map.current_room_id() << "] "
              << world_map.current_room().name << " (scene=" << scene_desc.name
              << (loaded_from_disk ? ", disk)" : ", fallback)") << '\n';
    std::cout << "  Simulation     : frames=" << frames_executed
              << ", ticks=" << clock.tick_count()
              << " @ 120Hz (" << std::fixed << std::setprecision(2) << clock.sim_time() << " s)\n";
    std::cout << "  Combat Stats   : hits=" << total_hits
              << ", combo=" << combo_count
              << ", perfect_dodges=" << total_perfect_dodges
              << ", player_hp=" << player_hurtbox.hp << '/' << player_hurtbox.max_hp << '\n';
    if (world_map.current_room().is_boss_room && !enemies.empty()) {
        std::cout << "  Boss Encounter : " << boss_state.name
                  << " | Phase=" << static_cast<int>(boss_state.phase)
                  << " | HP=" << enemies[0].hurtbox.hp << '/' << enemies[0].hurtbox.max_hp << '\n';
    }
    std::cout << "  Render Stats   : draw_calls=" << last_render_stats.draw_calls
              << ", sprites=" << last_render_stats.sprites_drawn
              << ", render_ms=" << std::setprecision(2) << last_render_stats.render_ms << " ms\n";
    if (frame_saved) {
        std::cout << "  Frame Output   : " << out_frame_path << " (with SoTN HUD)\n";
    }
    if (wav_saved) {
        std::cout << "  Audio Output   : " << out_wav_path
                  << " (RMS=" << std::setprecision(4) << audio_rms << ")\n";
    }
    if (save_written) {
        std::cout << "  Save Output    : " << save_out_path << " (CRC32 verified)\n";
    }
    std::cout << "========================================================================\n";

    if (using_swapchain) {
        swapchain_renderer.shutdown();
    }
    return 0;
}
