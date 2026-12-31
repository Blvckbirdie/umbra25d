#include "umbra/art/Art25D.hpp"
#include "umbra/art/Flipbook.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/navigation/RecastBridge.hpp"
#include "umbra/physics/JoltBridge.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/vfx/EffekseerBridge.hpp"

#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
#include <FastNoiseLite.h>
#endif

#if defined(UMBRA_HAS_MESHOPT) && UMBRA_HAS_MESHOPT
#include <meshoptimizer.h>
#endif

#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
#include <ozz/animation/runtime/animation.h>
#include <ozz/animation/runtime/sampling_job.h>
#include <ozz/animation/runtime/skeleton.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr float kLogicalW = 1920.0f;
constexpr float kLogicalH = 1080.0f;
constexpr float kArenaMinX = 0.0f;
constexpr float kArenaMaxX = 18.0f;
constexpr float kArenaHalfZ = 2.8f;
constexpr float kGroundY = 855.0f;
constexpr float kPxPerMeter = 96.0f;

// Castlevania: SotN 120 Hz tick-stamped physics (from awesome-gamedev-agent-skills/platformer)
constexpr float kSimDt = 1.0f / 120.0f;
constexpr int64_t kCoyoteTicks = 10;       // 0.083 s
constexpr int64_t kJumpBufferTicks = 12;   // 0.100 s
constexpr int64_t kNeverTick = -1000000;
constexpr float kGravityUp = -36.0f;
constexpr float kGravityDown = -54.0f;
constexpr float kJumpVel = 15.6f;
constexpr float kDoubleJumpVel = 13.8f;
constexpr float kJumpCut = 0.50f;
constexpr float kApexThreshold = 4.5f;
constexpr float kApexHangScale = 0.50f;
constexpr float kMaxFallSpeed = -26.0f;
constexpr float kMoveSpeed = 6.9f;
constexpr float kDashSpeed = 14.8f;
constexpr float kComboWindowSec = 1.6f;

// Owned SplitMix64 PRNG (from awesome-gamedev-agent-skills/procedural-gen)
struct SplitMix64 {
    uint64_t state = 0ULL;
    explicit SplitMix64(uint64_t seed) : state(seed) {}
    uint64_t next_u64() noexcept {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31u);
    }
    float unit() noexcept {
        return static_cast<float>(next_u64() >> 40u) / static_cast<float>(1ULL << 24u);
    }
    float range(float lo, float hi) noexcept { return lo + (hi - lo) * unit(); }
};

enum class FeedbackTier : uint8_t { Small = 0, Medium = 1, Large = 2 };

enum class EnemyState : uint8_t {
    Idle = 0,
    Chase = 1,
    Telegraph = 2,
    Attack = 3,
    Recover = 4,
    Stagger = 5,
    Dead = 6
};

struct PoseRect {
    umbra::art::UvRect uv{};
    float px_w = 420.0f;
    float px_h = 488.0f;
};

struct AfterimageGhost {
    float x = 0.0f;
    float y = 0.0f;
    bool flip_x = false;
    uint8_t pose_idx = 0u;
    float life = 0.0f;
    float max_life = 0.22f;
};

struct FloatingNumber {
    float x = 0.0f;
    float y = 0.0f;
    float vy = 1.6f;
    int value = 0;
    bool crit = false;
    float life = 0.0f;
    float max_life = 0.72f;
};

struct PillarObs {
    float x = 0.0f;
    float z = 0.0f;
    float hw = 0.52f;
    float hz = 0.80f;
    float height = 2.5f;
};

struct StoneBlock {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.78f;
    float h = 0.78f;
    int hp = 2;
    bool alive = true;
};

struct Enemy {
    float x = 0.0f;
    float y = 0.0f;
    float vy = 0.0f;
    float z = 0.0f;
    float hp = 80.0f;
    float max_hp = 80.0f;
    float speed = 2.35f;
    float facing = -1.0f;
    int kind = 0; // 0=galho, 1=sapo, 2=nevoa, 3=guardiao (boss)
    bool is_boss = false;
    bool phase65_done = false;
    bool phase35_done = false;
    EnemyState state = EnemyState::Idle;
    float state_time = 0.0f;
    float flash_timer = 0.0f;
    int sensor_timer = 0;
    int repath_timer = 0;
    float last_seen_x = 0.0f;
    float last_seen_z = 0.0f;
    bool target_visible = false;
    std::vector<umbra::math::Vec2> path{};
    int state_transitions = 0;
    [[nodiscard]] bool alive_check() const noexcept { return state != EnemyState::Dead; }
};

struct MeshOptReport {
    size_t raw_verts = 0u;
    size_t unique_verts = 0u;
    bool used_meshopt = false;
};

float sample_noise(int seed, float x, float y) {
#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
    FastNoiseLite fn{};
    fn.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
    fn.SetFractalType(FastNoiseLite::FractalType_FBm);
    fn.SetFractalOctaves(4);
    fn.SetFrequency(0.085f);
    fn.SetSeed(seed);
    return fn.GetNoise(x * 16.0f, y * 16.0f);
#else
    const float s = static_cast<float>(seed % 997) * 0.137f;
    return 0.55f * std::sin(x * 0.45f + s) + 0.30f * std::cos(y * 0.72f - s * 1.3f);
#endif
}

// Material Maker-inspired procedural mossy gothic stone PBR atlas
umbra::art::FlipbookAtlas make_stone_atlas(int seed, uint32_t dim = 128u) {
    umbra::art::FlipbookAtlas atlas{};
    atlas.atlas_id = 0x5A0D0001ULL + static_cast<uint64_t>(seed);
    atlas.width = dim;
    atlas.height = dim;
    atlas.albedo_rgba8.resize(static_cast<size_t>(dim) * dim * 4u, 255u);
    atlas.normal_rgba8.resize(static_cast<size_t>(dim) * dim * 4u, 255u);
    atlas.drmo_rgba8.resize(static_cast<size_t>(dim) * dim * 4u, 255u);

    std::vector<float> hmap(static_cast<size_t>(dim) * dim, 0.5f);
    for (uint32_t y = 0u; y < dim; ++y) {
        for (uint32_t x = 0u; x < dim; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(dim);
            const float v = static_cast<float>(y) / static_cast<float>(dim);
            const float row = std::floor(v * 4.0f);
            const float bx = std::fmod(u * 2.0f + (std::fmod(row, 2.0f) * 0.5f), 1.0f);
            const float by = std::fmod(v * 4.0f, 1.0f);
            const float edge = std::min({bx, 1.0f - bx, by, 1.0f - by});
            const float bevel = std::clamp(edge * 13.0f, 0.0f, 1.0f);
            const float n = 0.5f + 0.5f * sample_noise(seed + 19, u * 14.0f, v * 14.0f);
            const float fine = 0.5f + 0.5f * sample_noise(seed + 71, u * 44.0f, v * 44.0f);
            const float h = bevel * (0.55f + 0.30f * n + 0.15f * fine);
            hmap[static_cast<size_t>(y) * dim + x] = h;
            const bool crypt = (std::abs(seed) % 2 == 1);
            const float moss = crypt ? 0.0f : std::clamp((n - 0.54f) * 2.2f, 0.0f, 1.0f) * bevel;
            const float r = std::clamp((0.20f + 0.28f * h) * (1.0f - 0.32f * moss), 0.0f, 1.0f);
            const float g = std::clamp((0.21f + 0.29f * h) + 0.12f * moss, 0.0f, 1.0f);
            const float b = std::clamp((0.27f + 0.32f * h) * (1.0f - 0.24f * moss), 0.0f, 1.0f);
            const size_t idx = (static_cast<size_t>(y) * dim + x) * 4u;
            atlas.albedo_rgba8[idx + 0u] = static_cast<uint8_t>(r * 255.0f);
            atlas.albedo_rgba8[idx + 1u] = static_cast<uint8_t>(g * 255.0f);
            atlas.albedo_rgba8[idx + 2u] = static_cast<uint8_t>(b * 255.0f);
            atlas.albedo_rgba8[idx + 3u] = 255u;
            atlas.drmo_rgba8[idx + 0u] = static_cast<uint8_t>(std::clamp(0.56f + 0.34f * (1.0f - fine), 0.0f, 1.0f) * 255.0f);
            atlas.drmo_rgba8[idx + 1u] = 22u;
            atlas.drmo_rgba8[idx + 2u] = static_cast<uint8_t>(std::clamp(0.45f + 0.55f * bevel, 0.0f, 1.0f) * 255.0f);
            atlas.drmo_rgba8[idx + 3u] = 255u;
        }
    }
    for (uint32_t y = 0u; y < dim; ++y) {
        const uint32_t ym = (y + dim - 1u) % dim;
        const uint32_t yp = (y + 1u) % dim;
        for (uint32_t x = 0u; x < dim; ++x) {
            const uint32_t xm = (x + dim - 1u) % dim;
            const uint32_t xp = (x + 1u) % dim;
            const float dx = (hmap[static_cast<size_t>(y) * dim + xp] - hmap[static_cast<size_t>(y) * dim + xm]) * 3.0f;
            const float dy = (hmap[static_cast<size_t>(yp) * dim + x] - hmap[static_cast<size_t>(ym) * dim + x]) * 3.0f;
            const float len = std::sqrt(dx * dx + dy * dy + 1.0f);
            const size_t idx = (static_cast<size_t>(y) * dim + x) * 4u;
            atlas.normal_rgba8[idx + 0u] = static_cast<uint8_t>(std::clamp((-dx / len) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
            atlas.normal_rgba8[idx + 1u] = static_cast<uint8_t>(std::clamp((-dy / len) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
            atlas.normal_rgba8[idx + 2u] = static_cast<uint8_t>(std::clamp((1.0f / len) * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
            atlas.normal_rgba8[idx + 3u] = 255u;
        }
    }
    return atlas;
}

umbra::art::FlipbookAtlas make_solid_atlas() {
    umbra::art::FlipbookAtlas a{};
    a.atlas_id = 0x5011D002ULL;
    a.width = 4u;
    a.height = 4u;
    a.albedo_rgba8.assign(4u * 4u * 4u, 255u);
    return a;
}

MeshOptReport optimize_arena_mesh(int seed, const std::vector<PillarObs>& pillars) {
    struct Vert { float x, y, z; };
    std::vector<Vert> raw;
    raw.reserve(768u);
    auto push_quad = [&](Vert a, Vert b, Vert c, Vert d) {
        raw.push_back(a); raw.push_back(b); raw.push_back(c);
        raw.push_back(a); raw.push_back(c); raw.push_back(d);
    };
    constexpr int kNx = 16, kNz = 4;
    for (int iz = 0; iz < kNz; ++iz) {
        for (int ix = 0; ix < kNx; ++ix) {
            auto v_at = [&](int gx, int gz) -> Vert {
                const float x = kArenaMinX + (kArenaMaxX - kArenaMinX) * (static_cast<float>(gx) / kNx);
                const float z = -kArenaHalfZ + (2.0f * kArenaHalfZ) * (static_cast<float>(gz) / kNz);
                return {x, 0.08f * sample_noise(seed, x, z), z};
            };
            push_quad(v_at(ix, iz), v_at(ix + 1, iz), v_at(ix + 1, iz + 1), v_at(ix, iz + 1));
        }
    }
    for (const auto& p : pillars) {
        const float x0 = p.x - p.hw, x1 = p.x + p.hw;
        const float z0 = p.z - p.hz, z1 = p.z + p.hz;
        push_quad({x0, p.height, z0}, {x0, p.height, z1}, {x1, p.height, z1}, {x1, p.height, z0});
        push_quad({x0, 0, z0}, {x1, 0, z0}, {x1, p.height, z0}, {x0, p.height, z0});
        push_quad({x0, 0, z1}, {x1, 0, z1}, {x1, p.height, z1}, {x0, p.height, z1});
        push_quad({x0, 0, z0}, {x0, p.height, z0}, {x0, p.height, z1}, {x0, 0, z1});
        push_quad({x1, 0, z0}, {x1, 0, z1}, {x1, p.height, z1}, {x1, p.height, z0});
    }
    MeshOptReport rep{};
    rep.raw_verts = raw.size();
#if defined(UMBRA_HAS_MESHOPT) && UMBRA_HAS_MESHOPT
    std::vector<unsigned int> remap(raw.size());
    rep.unique_verts = meshopt_generateVertexRemap(remap.data(), nullptr, raw.size(), raw.data(), raw.size(), sizeof(Vert));
    std::vector<unsigned int> idx(raw.size());
    std::vector<Vert> uniq(rep.unique_verts);
    meshopt_remapIndexBuffer(idx.data(), nullptr, raw.size(), remap.data());
    meshopt_remapVertexBuffer(uniq.data(), raw.data(), raw.size(), sizeof(Vert), remap.data());
    meshopt_optimizeVertexCache(idx.data(), idx.data(), idx.size(), rep.unique_verts);
    meshopt_optimizeVertexFetch(uniq.data(), idx.data(), idx.size(), uniq.data(), rep.unique_verts, sizeof(Vert));
    rep.used_meshopt = true;
#else
    rep.unique_verts = raw.size();
    rep.used_meshopt = false;
#endif
    return rep;
}

void emit_px(
    umbra::rhi::RenderScene25D& scene,
    const umbra::art::FlipbookAtlas* atlas,
    float cx, float cy, float w, float h,
    umbra::art::UvRect uv,
    umbra::math::Vec4 tint,
    float z_layer,
    bool flip_x = false,
    float rot_rad = 0.0f,
    umbra::math::Vec2 pivot = {0.5f, 0.5f}) {
    if (!atlas || !atlas->valid() || w <= 0.0f || h <= 0.0f) return;
    const float world_h = std::max(scene.viewport_world_height, 0.5f);
    const float world_w = world_h * (kLogicalW / kLogicalH);
    umbra::rhi::SpriteDrawCmd cmd{};
    cmd.atlas = atlas;
    cmd.uv_rect = uv;
    cmd.world_pos = {
        scene.camera_pos.x + (cx / kLogicalW - 0.5f) * world_w,
        scene.camera_pos.y + (0.5f - cy / kLogicalH) * world_h
    };
    cmd.world_size = {(w / kLogicalW) * world_w, (h / kLogicalH) * world_h};
    cmd.pivot = pivot;
    cmd.z_layer = z_layer;
    cmd.flip_x = flip_x;
    cmd.alpha = tint.w;
    cmd.tint = tint;
    cmd.rotation_rad = rot_rad;
    scene.sprites.push_back(cmd);
}

struct FrameInput {
    float move_x = 0.0f;
    bool jump_held = false;
    bool jump_pressed = false;
    bool jump_released = false;
    bool dash_pressed = false;
    bool attack_pressed = false;
    int skill_slot = 0; // 0 = none, 1..4 = fiery skill
};

struct GameWorld {
    int seed = 2026;
    bool crypt = false;
    int64_t tick = 0;
    float time_sec = 0.0f;

    // Single-owner game-feel state (from awesome-gamedev-agent-skills/game-feel)
    float trauma = 0.0f;
    float trauma_decay = 1.6f;
    float shake_strength = 1.0f;
    float hitstop_sec = 0.0f;
    float time_scale = 1.0f;
    float shake_ox = 0.0f;
    float shake_oy = 0.0f;
    umbra::art::SlashRibbonTrail slash_ribbon{};

    // Alaric state
    float px = 3.2f, py = 0.0f, pz = 0.0f;
    float pvx = 0.0f, pvy = 0.0f;
    float facing = 1.0f;
    float hp = 100.0f, max_hp = 100.0f;
    float aura = 100.0f, max_aura = 100.0f;
    bool grounded = true;
    int jumps_left = 2;
    int64_t last_ground_tick = 0;
    int64_t last_jump_press_tick = kNeverTick;
    float dash_timer = 0.0f;
    float invuln_timer = 0.0f;
    float hurt_timer = 0.0f;
    float atk_timer = 0.0f;
    int combo_step = 0; // 1=N1 attack, 2=N2 slash_up launcher, 3=N3 slam
    float combo_chain_timer = 0.0f;
    float skill_timer = 0.0f;
    int active_skill = 0; // 1..4
    int combo_hits = 0;
    float combo_window = 0.0f;
    int best_combo = 0;
    int kills = 0;
    int blocks_carved = 0;
    int boss_wave = 0;

    std::vector<PillarObs> pillars{};
    std::vector<StoneBlock> blocks{};
    std::vector<Enemy> enemies{};
    std::vector<AfterimageGhost> ghosts{};
    std::vector<FloatingNumber> floats{};
    MeshOptReport mesh_rep{};

    umbra::physics::JoltPropsWorld jolt{};
    umbra::navigation::RecastArenaNav nav{};
    umbra::vfx::EffekseerVfxBridge effekseer{};
#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
    ozz::animation::Skeleton ozz_skel{};
    ozz::animation::Animation ozz_anim{};
    ozz::animation::SamplingJob::Context ozz_ctx{};
#endif

    void feedback(FeedbackTier tier, float wx, float wy, bool fiery) {
        if (tier == FeedbackTier::Small) {
            trauma = std::min(1.0f, trauma + 0.14f);
        } else if (tier == FeedbackTier::Medium) {
            trauma = std::min(1.0f, trauma + 0.36f);
            hitstop_sec = std::max(hitstop_sec, 0.042f);
            time_scale = 0.05f;
            spawn_debris(wx, wy, 4, fiery ? 2u : 0u, facing * 2.0f);
        } else {
            trauma = std::min(1.0f, trauma + 0.78f);
            hitstop_sec = std::max(hitstop_sec, 0.088f);
            time_scale = 0.04f;
            spawn_debris(wx, wy, 9, fiery ? 2u : 0u, facing * 4.5f);
            jolt.apply_shockwave({wx, std::max(0.2f, wy)}, 4.8f, 8.2f);
        }
    }

    void spawn_debris(float ox, float oy, int count, uint8_t kind, float bias_vx = 0.0f) {
        for (int i = 0; i < count; ++i) {
            const float spread = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * 1.4f;
            jolt.spawn_debris(
                {ox + spread * 0.06f, oy + 0.1f * static_cast<float>(i % 3)},
                {spread + bias_vx, 4.2f + static_cast<float>(i % 4) * 1.5f},
                0.08f + 0.02f * static_cast<float>(i % 3),
                2.2f,
                static_cast<uint8_t>((kind + i) % 3));
        }
    }

    void generate(int new_seed, bool boss_arena = false) {
        seed = new_seed;
        crypt = boss_arena || (std::abs(seed) % 2 == 1);
        boss_wave = boss_arena ? 1 : 0;
        tick = 0; time_sec = 0.0f;
        trauma = 0.0f; hitstop_sec = 0.0f; time_scale = 1.0f;
        slash_ribbon = umbra::art::SlashRibbonTrail{};
        px = 3.2f; py = 0.0f; pz = 0.0f; pvx = 0.0f; pvy = 0.0f; facing = 1.0f;
        hp = max_hp; aura = max_aura;
        grounded = true; jumps_left = 2; last_ground_tick = 0; last_jump_press_tick = kNeverTick;
        dash_timer = 0.0f; invuln_timer = 0.0f; hurt_timer = 0.0f;
        atk_timer = 0.0f; combo_step = 0; combo_chain_timer = 0.0f;
        skill_timer = 0.0f; active_skill = 0;
        combo_hits = 0; combo_window = 0.0f; best_combo = 0;
        kills = 0; blocks_carved = 0;
        ghosts.clear(); floats.clear();

        SplitMix64 rng{static_cast<uint64_t>(seed) * 0x9E3779B97F4A7C15ULL + 17ULL};
        pillars.clear();
        const float p0x = rng.range(6.6f, 8.2f);
        const float p1x = rng.range(10.8f, 12.6f);
        pillars.push_back({p0x, rng.range(-0.5f, 0.55f), 0.50f, 0.78f, rng.range(2.1f, 2.7f)});
        pillars.push_back({p1x, rng.range(-0.55f, 0.5f), 0.52f, 0.80f, rng.range(2.3f, 2.9f)});

        mesh_rep = optimize_arena_mesh(seed, pillars);

        std::vector<umbra::navigation::NavObstacle2D> obs;
        for (const auto& p : pillars) {
            obs.push_back({p.x - p.hw, p.x + p.hw, p.z - p.hz, p.z + p.hz, p.height});
        }
        (void)nav.bake_arena(kArenaMinX, kArenaMaxX, kArenaHalfZ, obs, 0.35f);
        (void)jolt.init(0.0f, kArenaMinX, kArenaMaxX);
        (void)effekseer.init(1024);

        blocks.clear();
        const float bx = p0x - 1.55f;
        blocks.push_back({bx, 0.0f, 0.78f, 0.78f, 1, true});
        blocks.push_back({bx + 0.82f, 0.0f, 0.78f, 0.78f, 1, true});
        blocks.push_back({bx + 0.41f, 0.78f, 0.74f, 0.74f, 2, true});

        enemies.clear();
        if (boss_arena) {
            enemies.push_back({14.2f, 0.0f, 0.0f, 0.0f, 850.0f, 850.0f, 1.85f, -1.0f, 3, true, false, false, EnemyState::Chase, 0.0f, 0.0f, 0, 0, px, pz, true, {}, 0});
            enemies.push_back({p1x + 1.8f, 0.0f, 0.0f, 0.25f, 80.0f, 80.0f, 2.4f, -1.0f, 2, false, false, false, EnemyState::Chase, 0.0f, 0.0f, 0, 0, px, pz, true, {}, 0});
        } else {
            enemies.push_back({p0x + 2.0f, 0.0f, 0.0f, pillars[0].z, 75.0f, 75.0f, 2.45f, -1.0f, 0, false, false, false, EnemyState::Chase, 0.0f, 0.0f, 0, 0, px, pz, true, {}, 0});
            enemies.push_back({p1x + 2.1f, 0.0f, 0.0f, pillars[1].z, 90.0f, 90.0f, 2.05f, -1.0f, 1, false, false, false, EnemyState::Chase, 0.0f, 0.0f, 0, 0, px, pz, true, {}, 0});
            enemies.push_back({15.8f, 0.0f, 0.0f, 0.0f, 850.0f, 850.0f, 1.65f, -1.0f, 3, true, false, false, EnemyState::Idle, 0.0f, 0.0f, 0, 0, 15.8f, 0.0f, false, {}, 0});
        }
        for (auto& e : enemies) {
            e.path = nav.find_path({e.x, e.z}, {px, pz}).waypoints_xz;
        }
    }

    uint8_t current_pose_idx() const noexcept {
        // 0=idle 1=run 2=dash 3=jump 4=attack 5=slash_up 6=slam 7=hurt 8=sk1 9=sk2 10=sk3 11=sk4
        if (skill_timer > 0.0f && active_skill >= 1 && active_skill <= 4) {
            return static_cast<uint8_t>(7 + active_skill);
        }
        if (hurt_timer > 0.0f) return 7u;
        if (atk_timer > 0.0f) {
            if (combo_step == 2) return 5u; // upward launcher (cold steel)
            if (combo_step == 3) return 6u; // downward slam (cold steel)
            return 4u;                      // horizontal lunge (cold steel)
        }
        if (dash_timer > 0.0f) return 2u;
        if (!grounded) return 3u;
        if (std::abs(pvx) > 0.35f) return 1u;
        return 0u;
    }

    void deal_hit_area(float reach_x, float radius_x, float dmg, bool launcher, bool crit, bool fiery) {
        for (auto& b : blocks) {
            if (!b.alive) continue;
            if (std::abs(b.x - reach_x) < radius_x + 0.5f && std::abs(b.y - py) < 1.8f) {
                b.hp -= fiery ? 2 : 1;
                if (b.hp <= 0) {
                    b.alive = false;
                    ++blocks_carved;
                    spawn_debris(b.x, b.y + 0.45f, 7, 0u, facing * 3.8f);
                }
            }
        }
        bool any_hit = false;
        for (auto& e : enemies) {
            if (!e.alive_check()) continue;
            if (std::abs(e.x - reach_x) < radius_x && std::abs(e.z - pz) < 1.6f) {
                any_hit = true;
                e.hp = std::max(0.0f, e.hp - dmg);
                e.flash_timer = 0.14f;
                e.x = std::clamp(e.x + facing * (e.is_boss ? 0.18f : 0.48f), kArenaMinX + 0.6f, kArenaMaxX - 0.6f);
                if (launcher && !e.is_boss) e.vy = 8.4f;
                if (!e.is_boss && e.hp > 0.0f) {
                    e.state = EnemyState::Stagger;
                    e.state_time = 0.0f;
                    ++e.state_transitions;
                }
                floats.push_back({e.x, e.y + (e.is_boss ? 2.4f : 1.5f), 2.1f, static_cast<int>(dmg), crit, 0.0f, 0.72f});
                ++combo_hits;
                combo_window = kComboWindowSec;
                best_combo = std::max(best_combo, combo_hits);

                // Guardião da Floresta phase shifts at 65% and 35% HP
                if (e.is_boss) {
                    const float ratio = e.hp / e.max_hp;
                    if (!e.phase65_done && ratio <= 0.65f) {
                        e.phase65_done = true;
                        feedback(FeedbackTier::Large, e.x, 1.1f, false);
                    }
                    if (!e.phase35_done && ratio <= 0.35f) {
                        e.phase35_done = true;
                        feedback(FeedbackTier::Large, e.x, 1.1f, true);
                    }
                }
                if (e.hp <= 0.0f) {
                    e.state = EnemyState::Dead;
                    ++kills;
                    feedback(FeedbackTier::Large, e.x, 0.9f, fiery);
                }
            }
        }
        if (any_hit) {
            feedback(fiery || crit ? FeedbackTier::Large : FeedbackTier::Medium, reach_x, py + 0.9f, fiery);
        }
    }

    // Small helper to match Enemy struct without extra fields
    void step(const FrameInput& in) {
        ++tick;
        // Real unscaled timers for trauma & hit-stop (from game-feel skill)
        if (trauma > 0.0f) {
            trauma = std::max(0.0f, trauma - trauma_decay * kSimDt);
            const float sh = trauma * trauma * shake_strength;
            shake_ox = 14.0f * sh * std::sin(time_sec * 42.0f);
            shake_oy = 10.0f * sh * std::sin(time_sec * 57.0f + 1.1f);
        } else {
            shake_ox = 0.0f;
            shake_oy = 0.0f;
        }
        if (in.jump_pressed) last_jump_press_tick = tick;

        if (hitstop_sec > 0.0f) {
            hitstop_sec = std::max(0.0f, hitstop_sec - kSimDt);
            if (hitstop_sec == 0.0f) time_scale = 1.0f;
            return; // Keep pose frozen during hit-stop, buffer jump input above!
        }

        time_sec += kSimDt;
        aura = std::min(max_aura, aura + 9.0f * kSimDt);
        if (dash_timer > 0.0f) dash_timer = std::max(0.0f, dash_timer - kSimDt);
        if (invuln_timer > 0.0f) invuln_timer = std::max(0.0f, invuln_timer - kSimDt);
        if (hurt_timer > 0.0f) hurt_timer = std::max(0.0f, hurt_timer - kSimDt);
        if (atk_timer > 0.0f) atk_timer = std::max(0.0f, atk_timer - kSimDt);
        if (combo_chain_timer > 0.0f) {
            combo_chain_timer = std::max(0.0f, combo_chain_timer - kSimDt);
            if (combo_chain_timer == 0.0f) combo_step = 0;
        }
        if (skill_timer > 0.0f) skill_timer = std::max(0.0f, skill_timer - kSimDt);
        if (combo_window > 0.0f) {
            combo_window = std::max(0.0f, combo_window - kSimDt);
            if (combo_window == 0.0f) combo_hits = 0;
        }

        // Dash with i-frames + afterimage ghosts
        if (in.dash_pressed && dash_timer <= 0.0f) {
            dash_timer = 0.20f;
            invuln_timer = 0.26f;
            feedback(FeedbackTier::Small, px, py + 0.5f, false);
        }
        if (dash_timer > 0.0f) {
            pvx = facing * kDashSpeed;
            if (tick % 3 == 0) {
                ghosts.push_back({px, py, facing < 0.0f, current_pose_idx(), 0.0f, 0.22f});
            }
        } else if (std::abs(in.move_x) > 0.05f) {
            facing = in.move_x >= 0.0f ? 1.0f : -1.0f;
            pvx = in.move_x * kMoveSpeed;
        } else {
            pvx *= 0.80f;
        }

        // Tick-stamped Castlevania: SotN jump + double jump + variable jump cut + apex hang
        if (grounded && pvy <= 0.0f) last_ground_tick = tick;
        if (tick - last_jump_press_tick <= kJumpBufferTicks) {
            if (tick - last_ground_tick <= kCoyoteTicks) {
                pvy = kJumpVel;
                grounded = false;
                jumps_left = 1;
                last_ground_tick = kNeverTick;
                last_jump_press_tick = kNeverTick;
                if (!in.jump_held) pvy *= kJumpCut;
            } else if (jumps_left > 0) {
                pvy = kDoubleJumpVel;
                --jumps_left;
                last_jump_press_tick = kNeverTick;
            }
        } else if (in.jump_released && pvy > 0.0f) {
            pvy *= kJumpCut;
        }
        float g = (pvy > 0.0f) ? kGravityUp : kGravityDown;
        if (in.jump_held && std::abs(pvy) < kApexThreshold) g *= kApexHangScale;
        pvy = std::max(kMaxFallSpeed, pvy + g * kSimDt);
        px = std::clamp(px + pvx * kSimDt, kArenaMinX + 0.7f, kArenaMaxX - 0.7f);
        py += pvy * kSimDt;
        if (py <= 0.0f) {
            if (!grounded && pvy < -10.0f) feedback(FeedbackTier::Small, px, 0.1f, false);
            py = 0.0f; pvy = 0.0f; grounded = true; jumps_left = 2;
        }

        // Shadow Hunter 3-hit cold-steel combo chain (N1 -> N2 launcher -> N3 slam)
        if (in.attack_pressed && atk_timer <= 0.04f && skill_timer <= 0.08f) {
            combo_step = (combo_chain_timer > 0.0f) ? ((combo_step % 3) + 1) : 1;
            combo_chain_timer = 0.65f;
            atk_timer = (combo_step == 3) ? 0.28f : 0.22f;
            const float reach = px + facing * 1.6f;
            const float dmg = (combo_step == 3) ? 44.0f : (combo_step == 2 ? 32.0f : 26.0f);
            deal_hit_area(reach, 1.85f, dmg, combo_step == 2, combo_step == 3, false);
            slash_ribbon.emit({px + facing * 0.4f, py + 0.6f}, {reach + facing * 0.4f, py + (combo_step == 2 ? 1.8f : 1.0f)}, 0.18f);
        }

        // Active Fiery Skills Slot 1-4 (flaming sword + Effekseer core trigger + Jolt shockwave!)
        if (in.skill_slot >= 1 && in.skill_slot <= 4 && skill_timer <= 0.12f) {
            active_skill = in.skill_slot;
            skill_timer = 0.46f;
            aura = std::max(0.0f, aura - 18.0f);
            (void)effekseer.notify_skill_trigger(static_cast<uint8_t>(active_skill), {px, py});
            const float reach = px + facing * (1.9f + 0.35f * static_cast<float>(active_skill));
            deal_hit_area(reach, 2.8f + 0.3f * static_cast<float>(active_skill),
                          48.0f + 12.0f * static_cast<float>(active_skill), active_skill == 2, true, true);
            jolt.apply_shockwave({reach, 0.25f}, 5.5f, 9.0f);
            slash_ribbon.emit({px + facing * 0.5f, py + 0.5f}, {reach + facing * 0.9f, py + 1.5f}, 0.24f);
            if (active_skill == 4) ghosts.push_back({px, py, facing < 0.0f, 11u, 0.0f, 0.28f});
        }

        slash_ribbon.update(kSimDt);

        // Layered Enemy AI (game-ai skill): Perceive (6 Hz) -> Decide (FSM w/ hysteresis) -> Path (Recast) -> Steer
        for (auto& e : enemies) {
            if (e.state == EnemyState::Dead) continue;
            e.state_time += kSimDt;
            if (e.flash_timer > 0.0f) e.flash_timer = std::max(0.0f, e.flash_timer - kSimDt);
            if (e.y > 0.0f || e.vy > 0.0f) {
                e.vy += kGravityDown * 0.72f * kSimDt;
                e.y += e.vy * kSimDt;
                if (e.y <= 0.0f) { e.y = 0.0f; e.vy = 0.0f; }
            }

            // 1. Perceive (6 Hz)
            if (--e.sensor_timer <= 0) {
                e.sensor_timer = 20;
                const float dist = std::hypot(px - e.x, pz - e.z);
                e.target_visible = dist < 14.5f;
                if (e.target_visible) { e.last_seen_x = px; e.last_seen_z = pz; }
            }
            const float dist = std::hypot(px - e.x, pz - e.z);
            auto change_state = [&](EnemyState ns) {
                if (e.state != ns) { e.state = ns; e.state_time = 0.0f; ++e.state_transitions; }
            };

            // 2. Decide (FSM with hysteresis)
            switch (e.state) {
                case EnemyState::Idle:
                    if (e.target_visible && dist < 11.5f) change_state(EnemyState::Chase);
                    break;
                case EnemyState::Chase:
                    if (!e.target_visible && dist > 15.0f && e.state_time > 0.5f) change_state(EnemyState::Idle);
                    else if (dist < (e.is_boss ? 2.4f : 1.65f) && e.state_time > 0.35f) change_state(EnemyState::Telegraph);
                    break;
                case EnemyState::Telegraph:
                    e.facing = (px >= e.x) ? 1.0f : -1.0f;
                    if (e.state_time >= (e.is_boss ? 0.52f : 0.38f)) change_state(EnemyState::Attack);
                    break;
                case EnemyState::Attack:
                    if (e.state_time < kSimDt * 1.5f && dist < (e.is_boss ? 2.7f : 1.9f) && invuln_timer <= 0.0f) {
                        hp = std::max(0.0f, hp - (e.is_boss ? 14.0f : 7.0f));
                        hurt_timer = 0.24f;
                        invuln_timer = 0.55f;
                        feedback(FeedbackTier::Medium, px, py + 0.8f, false);
                    }
                    if (e.state_time >= 0.24f) change_state(EnemyState::Recover);
                    break;
                case EnemyState::Recover:
                    if (e.state_time >= (e.is_boss ? 0.72f : 0.55f)) change_state(EnemyState::Chase);
                    break;
                case EnemyState::Stagger:
                    if (e.state_time >= 0.30f) change_state(EnemyState::Chase);
                    break;
                default: break;
            }

            // 3. Path (Recast/Detour) + 4. Steer
            if (e.state == EnemyState::Chase) {
                if (--e.repath_timer <= 0) {
                    e.path = nav.find_path({e.x, e.z}, {e.last_seen_x, e.last_seen_z}).waypoints_xz;
                    e.repath_timer = 18;
                }
                if (e.path.size() >= 2u) {
                    const auto tgt = e.path[1];
                    const float dx = tgt.x - e.x, dz = tgt.y - e.z;
                    const float wd = std::sqrt(dx * dx + dz * dz);
                    const float adv = std::max(0.28f, e.speed * kSimDt);
                    if (wd > adv * 0.5f) {
                        const float step_d = std::min(wd, e.speed * kSimDt);
                        e.x = std::clamp(e.x + (dx / wd) * step_d, kArenaMinX + 0.6f, kArenaMaxX - 0.6f);
                        e.z = std::clamp(e.z + (dz / wd) * step_d, -kArenaHalfZ + 0.35f, kArenaHalfZ - 0.35f);
                        e.facing = (dx >= 0.0f) ? 1.0f : -1.0f;
                    }
                }
            }
        }

        // Update ghosts & floating damage numbers
        for (size_t i = ghosts.size(); i-- > 0u;) {
            ghosts[i].life += kSimDt;
            if (ghosts[i].life >= ghosts[i].max_life) ghosts.erase(ghosts.begin() + static_cast<ptrdiff_t>(i));
        }
        for (size_t i = floats.size(); i-- > 0u;) {
            floats[i].life += kSimDt;
            floats[i].y += floats[i].vy * kSimDt;
            floats[i].vy *= 0.94f;
            if (floats[i].life >= floats[i].max_life) floats.erase(floats.begin() + static_cast<ptrdiff_t>(i));
        }
        jolt.step(kSimDt);
        effekseer.step(kSimDt);
    }

    static bool alive_helper(const Enemy& e) noexcept { return e.state != EnemyState::Dead; }
};

// Small convenience: avoid naming conflict inside deal_hit_area by free function or patch? Wait — add method inline above via patch!
struct Assets {
    umbra::ui::FontAtlas title_font{};
    umbra::ui::FontAtlas body_font{};
    umbra::art::FlipbookAtlas forest_bg{};
    umbra::art::FlipbookAtlas crypt_bg{};
    umbra::art::FlipbookAtlas alaric_atlas{};
    umbra::art::FlipbookAtlas enemies_atlas{};
    umbra::art::FlipbookAtlas stone_atlas{};
    umbra::art::FlipbookAtlas solid{};

    // Exact pixel-tight UVs from games/blood_song/assets/alaric_shadow_hunter_atlas.json (2048x1536)
    std::array<PoseRect, 12> poses{{
        {{  45.f / 2048.f,   12.f / 1536.f, 422.f / 2048.f, 488.f / 1536.f}, 422.f, 488.f}, // 0 idle (steel)
        {{ 553.f / 2048.f,   12.f / 1536.f, 430.f / 2048.f, 488.f / 1536.f}, 430.f, 488.f}, // 1 run (steel)
        {{1036.f / 2048.f,  110.f / 1536.f, 488.f / 2048.f, 390.f / 1536.f}, 488.f, 390.f}, // 2 dash (steel)
        {{1592.f / 2048.f,   12.f / 1536.f, 400.f / 2048.f, 488.f / 1536.f}, 400.f, 488.f}, // 3 jump (steel)
        {{  12.f / 2048.f,  628.f / 1536.f, 488.f / 2048.f, 384.f / 1536.f}, 488.f, 384.f}, // 4 attack N1 (steel)
        {{ 528.f / 2048.f,  524.f / 1536.f, 479.f / 2048.f, 488.f / 1536.f}, 479.f, 488.f}, // 5 slash_up N2 (steel)
        {{1036.f / 2048.f,  586.f / 1536.f, 488.f / 2048.f, 426.f / 1536.f}, 488.f, 426.f}, // 6 slam N3 (steel)
        {{1573.f / 2048.f,  524.f / 1536.f, 437.f / 2048.f, 488.f / 1536.f}, 437.f, 488.f}, // 7 hurt (steel)
        {{  12.f / 2048.f, 1147.f / 1536.f, 488.f / 2048.f, 377.f / 1536.f}, 488.f, 377.f}, // 8 skill1_wave (FIRE)
        {{ 525.f / 2048.f, 1036.f / 1536.f, 485.f / 2048.f, 488.f / 1536.f}, 485.f, 488.f}, // 9 skill2_up (FIRE)
        {{1036.f / 2048.f, 1132.f / 1536.f, 488.f / 2048.f, 392.f / 1536.f}, 488.f, 392.f}, // 10 skill3_slam (FIRE)
        {{1548.f / 2048.f, 1134.f / 1536.f, 488.f / 2048.f, 390.f / 1536.f}, 488.f, 390.f}, // 11 skill4_dash (FIRE)
    }};

    std::array<PoseRect, 4> enemy_poses{{
        {{  8.f / 2048.f,  24.f / 1024.f, 290.f / 2048.f, 480.f / 1024.f}, 290.f, 480.f}, // galho
        {{310.f / 2048.f, 184.f / 1024.f, 310.f / 2048.f, 320.f / 1024.f}, 310.f, 320.f}, // sapo
        {{ 35.f / 2048.f, 643.f / 1024.f, 338.f / 2048.f, 373.f / 1024.f}, 338.f, 373.f}, // nevoa
        {{626.f / 2048.f,   8.f / 1024.f, 390.f / 2048.f, 496.f / 1024.f}, 390.f, 496.f}, // guardiao boss
    }};

    bool load(const std::string& root, int seed) {
        if (!title_font.load_from_files(root + "/assets/fonts/title_gothic.png", root + "/assets/fonts/title_gothic.json") ||
            !body_font.load_from_files(root + "/assets/fonts/body_ui.png", root + "/assets/fonts/body_ui.json")) return false;
        if (auto f = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/blood_song_forest_arena.png",
                root + "/games/blood_song/assets/blood_song_forest_arena_normal.png"); f) forest_bg = std::move(*f);
        if (auto c = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/blood_song_crypt_arena.png",
                root + "/games/blood_song/assets/blood_song_crypt_arena_normal.png"); c) crypt_bg = std::move(*c);
        if (auto a = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/alaric_shadow_hunter_atlas.png",
                root + "/games/blood_song/assets/alaric_shadow_hunter_atlas_normal.png"); a) alaric_atlas = std::move(*a);
        if (auto e = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/enemies_atlas.png",
                root + "/games/blood_song/assets/enemies_atlas_normal.png"); e) enemies_atlas = std::move(*e);
        stone_atlas = make_stone_atlas(seed, 128u);
        solid = make_solid_atlas();
        return alaric_atlas.valid() && enemies_atlas.valid() && forest_bg.valid();
    }
};

void render_game(const GameWorld& w, const Assets& a, umbra::rhi::RenderScene25D& sc, bool show_nav) {
    sc = umbra::rhi::RenderScene25D{};
    sc.viewport_world_height = 10.0f;
    sc.camera_pos = {0.0f, 0.0f};
    sc.time_sec = w.time_sec;
    sc.biome = w.crypt ? umbra::rhi::BiomeKind::GothicCastle : umbra::rhi::BiomeKind::ForestSwamp;
    sc.sun = {{-0.3f, -0.82f}, {0.72f, 0.80f, 1.0f}, 1.15f};
    sc.effects.bloom_strength = 0.24f;
    sc.slash_points = w.slash_ribbon.active_points();

    auto w2x = [&](float wx) { return 96.0f + wx * kPxPerMeter + w.shake_ox; };
    const float gy = kGroundY + w.shake_oy;

    // 1. Arena backdrop (quieted slightly so hero/telegraphs pop, per game-visuals skill)
    const auto* bg = (w.crypt && a.crypt_bg.valid()) ? &a.crypt_bg : &a.forest_bg;
    emit_px(sc, bg, kLogicalW * 0.5f + w.shake_ox, kLogicalH * 0.5f + w.shake_oy, kLogicalW + 32.0f, kLogicalH + 24.0f,
            {0.f, 0.f, 1.f, 1.f}, {0.84f, 0.86f, 0.94f, 1.0f}, -5.0f);

    // 2. Gothic stone pillars (two [0,1] stacked quads + cornice, NavMesh obstacles)
    for (const auto& p : w.pillars) {
        const float sx = w2x(p.x);
        const float dy = p.z * 34.0f;
        const float pw = p.hw * 2.0f * kPxPerMeter;
        const float ph = p.height * 98.0f;
        const float sh = ph * 0.5f;
        emit_px(sc, &a.stone_atlas, sx, gy + dy - sh * 0.5f, pw, sh, {0, 0, 1, 1}, {0.72f, 0.76f, 0.84f, 0.97f}, 0.2f + p.z * 0.1f);
        emit_px(sc, &a.stone_atlas, sx, gy + dy - sh * 1.5f, pw, sh, {0, 0, 1, 1}, {0.82f, 0.86f, 0.94f, 0.97f}, 0.2f + p.z * 0.1f);
        emit_px(sc, &a.stone_atlas, sx, gy + dy - ph - 8.0f, pw * 1.18f, 18.0f, {0, 0, 1, 0.25f}, {0.88f, 0.92f, 0.98f, 1.0f}, 0.25f + p.z * 0.1f);
        emit_px(sc, &a.solid, sx, gy + dy + 6.0f, pw * 1.3f, 16.0f, {0, 0, 1, 1}, {0.02f, 0.02f, 0.05f, 0.55f}, -0.1f);
    }

    // 3. Destructible carved stone blocks (Voxel Tools + Jolt concept)
    for (const auto& b : w.blocks) {
        if (!b.alive) continue;
        const float sx = w2x(b.x), bw = b.w * kPxPerMeter, bh = b.h * kPxPerMeter;
        const float sy = gy - (b.y + b.h * 0.5f) * kPxPerMeter;
        const umbra::math::Vec4 tint = b.hp >= 2 ? umbra::math::Vec4{0.92f, 0.90f, 0.86f, 1.0f} : umbra::math::Vec4{1.05f, 0.78f, 0.58f, 1.0f};
        emit_px(sc, &a.stone_atlas, sx, sy, bw, bh, {0, 0, 1, 1}, tint, 1.1f);
    }

    // 4. Optional Recast/Detour waypoint dots
    if (show_nav) {
        for (const auto& e : w.enemies) {
            if (e.state == EnemyState::Dead || e.path.size() < 2u) continue;
            for (size_t i = 0u; i + 1u < e.path.size(); ++i) {
                const float x0 = w2x(e.path[i].x), y0 = gy + e.path[i].y * 38.0f;
                const float x1 = w2x(e.path[i + 1u].x), y1 = gy + e.path[i + 1u].y * 38.0f;
                for (int s = 0; s <= 3; ++s) {
                    const float t = static_cast<float>(s) / 3.0f;
                    emit_px(sc, &a.solid, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, 7.0f, 7.0f,
                            {0, 0, 1, 1}, {0.20f, 0.92f, 0.82f, 0.72f}, 0.9f);
                }
            }
        }
    }

    // 5. Enemies (with telegraph crimson glow + white hit-flash)
    const Enemy* boss_ptr = nullptr;
    for (const auto& e : w.enemies) {
        if (e.state == EnemyState::Dead) continue;
        if (e.is_boss) boss_ptr = &e;
        const auto& ep = a.enemy_poses[static_cast<size_t>(std::clamp(e.kind, 0, 3))];
        const float h = e.is_boss ? 340.0f : (e.kind == 1 ? 155.0f : 225.0f);
        const float wpx = h * (ep.px_w / ep.px_h);
        const float sx = w2x(e.x), sy = gy + e.z * 34.0f - e.y * kPxPerMeter;
        umbra::math::Vec4 tint{1.f, 1.f, 1.f, 1.f};
        if (e.flash_timer > 0.0f) tint = {1.8f, 1.8f, 1.8f, 1.0f};
        else if (e.state == EnemyState::Telegraph) tint = {1.55f, 0.55f, 0.48f, 1.0f};
        emit_px(sc, &a.solid, sx, gy + e.z * 34.0f + 5.0f, wpx * 0.72f, 16.0f, {0, 0, 1, 1}, {0.01f, 0.01f, 0.03f, 0.55f}, 1.0f);
        emit_px(sc, &a.enemies_atlas, sx, sy - h * 0.5f, wpx, h, ep.uv, tint, 1.5f + e.z * 0.1f, e.facing > 0.0f);
        if (!e.is_boss) {
            const float r = std::clamp(e.hp / e.max_hp, 0.0f, 1.0f);
            emit_px(sc, &a.solid, sx, sy - h - 18.0f, 92.0f, 9.0f, {0, 0, 1, 1}, {0.06f, 0.04f, 0.07f, 0.90f}, 2.8f);
            emit_px(sc, &a.solid, sx - 46.0f * (1.0f - r), sy - h - 18.0f, 90.0f * r, 6.0f, {0, 0, 1, 1}, {0.92f, 0.20f, 0.24f, 0.96f}, 2.85f);
        }
    }

    // 6. Alaric dash/skill afterimage ghosts
    for (const auto& g : w.ghosts) {
        const float alpha = 0.42f * (1.0f - g.life / g.max_life);
        const auto& pr = a.poses[g.pose_idx];
        const float hh = 305.0f, hw = hh * (pr.px_w / pr.px_h);
        const umbra::math::Vec4 gc = g.pose_idx >= 8u ? umbra::math::Vec4{1.2f, 0.45f, 0.2f, alpha} : umbra::math::Vec4{0.45f, 0.72f, 1.2f, alpha};
        emit_px(sc, &a.alaric_atlas, w2x(g.x), gy - g.y * kPxPerMeter - hh * 0.5f, hw, hh, pr.uv, gc, 1.8f, g.flip_x);
    }

    // 7. Alaric (12-pose defringed atlas: 8 cold steel + 4 blazing skills)
    const uint8_t pidx = w.current_pose_idx();
    const auto& pr = a.poses[pidx];
    const float hh = 310.0f;
    const float hw = hh * (pr.px_w / pr.px_h);
    const float hx = w2x(w.px), hy = gy - w.py * kPxPerMeter;
    emit_px(sc, &a.solid, hx, gy + 5.0f, 140.0f, 18.0f, {0, 0, 1, 1}, {0.01f, 0.01f, 0.03f, 0.58f}, 1.0f);
    emit_px(sc, &a.alaric_atlas, hx, hy - hh * 0.5f, hw, hh, pr.uv,
            w.hurt_timer > 0.0f ? umbra::math::Vec4{1.5f, 0.75f, 0.75f, 1.0f} : umbra::math::Vec4{1.f, 1.f, 1.f, 1.f},
            2.1f, w.facing < 0.0f);

    if (pidx >= 8u) {
        sc.lights.push_back({{sc.camera_pos.x + (hx / kLogicalW - 0.5f) * 17.7f, 0.0f}, {1.45f, 0.52f, 0.16f}, 6.2f, 2.1f});
    } else {
        sc.lights.push_back({{0.0f, 1.8f}, {0.58f, 0.74f, 1.0f}, 7.6f, 0.95f});
    }

    // 8. Jolt Physics 5.7 stone/wood/ember shards (procedural stone atlas, below HUD!)
    for (const auto& d : w.jolt.debris()) {
        const float fade = std::clamp(1.0f - d.life_sec / std::max(0.05f, d.max_life_sec), 0.0f, 1.0f);
        const float sz = d.half_extent * 235.0f;
        const umbra::math::Vec4 col = d.kind == 2u ? umbra::math::Vec4{1.35f, 0.58f, 0.22f, fade}
                                    : (d.kind == 1u ? umbra::math::Vec4{0.64f, 0.45f, 0.28f, fade}
                                                    : umbra::math::Vec4{0.82f, 0.86f, 0.92f, fade});
        emit_px(sc, &a.stone_atlas, w2x(d.pos.x), gy - d.pos.y * kPxPerMeter, sz, sz * 0.76f,
                {0.1f, 0.1f, 0.45f, 0.45f}, col, 2.3f, false, d.rotation_rad);
    }

    // 9. Floating damage numbers
    umbra::ui::TextStyle num_st{};
    num_st.font = umbra::ui::FontId::TitleGothic;
    num_st.outline_px = 1.8f;
    for (const auto& f : w.floats) {
        const float alpha = std::clamp(1.0f - f.life / f.max_life, 0.0f, 1.0f);
        num_st.size_px = f.crit ? 42.0f : 32.0f;
        num_st.color = f.crit ? umbra::math::Vec4{1.0f, 0.84f, 0.28f, alpha} : umbra::math::Vec4{0.96f, 0.97f, 1.0f, alpha};
        char txt[32];
        std::snprintf(txt, sizeof(txt), f.crit ? "CRIT! %d" : "%d", f.value);
        a.body_font.emit_text_quads(sc, txt, {w2x(f.x), gy - f.y * kPxPerMeter}, kLogicalW, kLogicalH,
                                    umbra::ui::TextAlign::Center, num_st, 220.0f, 7.5f);
    }

    // 10. Clean Gothic HUD (strictly ABOVE debris/sparks!)
    // Top-left hero bar
    emit_px(sc, &a.solid, 215.0f, 68.0f, 360.0f, 92.0f, {0, 0, 1, 1}, {0.03f, 0.04f, 0.07f, 0.82f}, 8.4f);
    const float hpr = std::clamp(w.hp / w.max_hp, 0.0f, 1.0f);
    const float aur = std::clamp(w.aura / w.max_aura, 0.0f, 1.0f);
    emit_px(sc, &a.solid, 215.0f, 70.0f, 316.0f, 20.0f, {0, 0, 1, 1}, {0.14f, 0.06f, 0.08f, 0.95f}, 8.5f);
    emit_px(sc, &a.solid, 57.0f + 158.0f * hpr, 70.0f, 312.0f * hpr, 16.0f, {0, 0, 1, 1}, {0.82f, 0.14f, 0.20f, 1.0f}, 8.6f);
    emit_px(sc, &a.solid, 215.0f, 96.0f, 316.0f, 10.0f, {0, 0, 1, 1}, {0.06f, 0.10f, 0.18f, 0.95f}, 8.5f);
    emit_px(sc, &a.solid, 57.0f + 158.0f * aur, 96.0f, 312.0f * aur, 7.0f, {0, 0, 1, 1}, {0.26f, 0.72f, 0.98f, 1.0f}, 8.6f);

    umbra::ui::TextStyle st{};
    st.font = umbra::ui::FontId::BodyUi;
    st.size_px = 21.0f;
    st.color = {0.96f, 0.95f, 0.92f, 1.0f};
    st.outline_px = 1.4f;
    char buf[192];
    std::snprintf(buf, sizeof(buf), "Alaric · %s #%d", w.crypt ? "Cripta" : "Floresta", w.seed);
    a.body_font.emit_text_quads(sc, buf, {58.0f, 34.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 320.0f, 9.0f);

    // Top-right combo counter
    if (w.combo_hits > 0) {
        umbra::ui::TextStyle cst = st;
        cst.size_px = 46.0f;
        cst.color = {1.0f, 0.82f, 0.28f, 1.0f};
        std::snprintf(buf, sizeof(buf), "%d", w.combo_hits);
        a.title_font.emit_text_quads(sc, buf, {1785.0f, 52.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Center, cst, 180.0f, 9.0f);
        st.size_px = 18.0f;
        a.body_font.emit_text_quads(sc, "COMBO", {1785.0f, 108.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Center, st, 180.0f, 9.0f);
    }

    // Bottom Boss HP bar (strictly above z=8.4, zero debris overlap!)
    if (boss_ptr != nullptr) {
        const float br = std::clamp(boss_ptr->hp / boss_ptr->max_hp, 0.0f, 1.0f);
        emit_px(sc, &a.solid, kLogicalW * 0.5f, 1002.0f, 760.0f, 44.0f, {0, 0, 1, 1}, {0.03f, 0.03f, 0.06f, 0.85f}, 8.4f);
        emit_px(sc, &a.solid, kLogicalW * 0.5f - 368.0f * (1.0f - br), 1008.0f, 736.0f * br, 18.0f, {0, 0, 1, 1}, {0.78f, 0.12f, 0.16f, 1.0f}, 8.6f);
        // Phase ticks at 65% and 35%
        emit_px(sc, &a.solid, kLogicalW * 0.5f - 368.0f + 736.0f * 0.65f, 1008.0f, 3.0f, 22.0f, {0, 0, 1, 1}, {0.95f, 0.90f, 0.72f, 0.95f}, 8.7f);
        emit_px(sc, &a.solid, kLogicalW * 0.5f - 368.0f + 736.0f * 0.35f, 1008.0f, 3.0f, 22.0f, {0, 0, 1, 1}, {0.95f, 0.90f, 0.72f, 0.95f}, 8.7f);
        st.size_px = 19.0f;
        a.body_font.emit_text_quads(sc, "Guardião da Floresta", {kLogicalW * 0.5f, 982.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Center, st, 400.0f, 9.0f);
    }

    // Minimal compact bottom-left 3P telemetry strip
    emit_px(sc, &a.solid, 345.0f, 1046.0f, 650.0f, 34.0f, {0, 0, 1, 1}, {0.03f, 0.04f, 0.07f, 0.78f}, 8.4f);
    st.size_px = 16.0f;
    std::snprintf(buf, sizeof(buf), "Jolt:%s(%zu)  Recast:%s  Efk:%s(%u)  meshopt:%zu->%zu  Abates:%d",
                  w.jolt.using_jolt() ? "5.7" : "FB", w.jolt.debris().size(),
                  w.nav.using_recast() ? "1.6" : "G2D",
                  w.effekseer.is_available() ? "ON" : "OFF", w.effekseer.total_triggers(),
                  w.mesh_rep.raw_verts, w.mesh_rep.unique_verts, w.kills);
    a.body_font.emit_text_quads(sc, buf, {32.0f, 1037.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 640.0f, 9.0f);
}

} // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::string repo_root = ".";
    if (!fs::exists(repo_root + "/assets/fonts/body_ui.json")) {
        repo_root = "/home/antigravity/umbra25d";
    }
    std::string dump_dir;
    int seed = 2026;
    int verify_seeds = 0;
    bool headless_demo = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--root" && i + 1 < argc) repo_root = argv[++i];
        else if (arg == "--dump-dir" && i + 1 < argc) { dump_dir = argv[++i]; headless_demo = true; }
        else if (arg == "--seed" && i + 1 < argc) seed = std::atoi(argv[++i]);
        else if (arg == "--verify-seeds" && i + 1 < argc) verify_seeds = std::max(1, std::atoi(argv[++i]));
        else if (arg == "--headless-demo") headless_demo = true;
    }

    if (verify_seeds > 0) {
        GameWorld w{};
        int reachable = 0;
        for (int s = 1; s <= verify_seeds; ++s) {
            w.generate(s, false);
            bool ok = w.nav.is_baked() && !w.enemies.empty();
            for (const auto& e : w.enemies) {
                const auto path = w.nav.find_path({e.x, e.z}, {w.px, w.pz});
                ok = ok && path.found && path.waypoints_xz.size() >= 2u;
            }
            if (ok) ++reachable;
        }
        // Check game-feel invariants (overlapping hit-stop restores time_scale=1, trauma decays to 0)
        w.generate(2026, false);
        w.feedback(FeedbackTier::Medium, 5.0f, 0.5f, false);
        w.step({});
        w.feedback(FeedbackTier::Large, 5.0f, 0.5f, true);
        for (int i = 0; i < 120; ++i) w.step({});
        const bool feel_ok = (w.time_scale == 1.0f && w.hitstop_sec == 0.0f && w.trauma == 0.0f);
        // Check platformer jump buffer: press 3 ticks before landing
        w.py = 0.08f; w.pvy = -10.0f; w.grounded = false; w.jumps_left = 0;
        FrameInput ji{}; ji.jump_pressed = true; ji.jump_held = true;
        w.step(ji);
        for (int i = 0; i < 8; ++i) { FrameInput h{}; h.jump_held = true; w.step(h); }
        const bool jump_buf_ok = (!w.grounded && w.pvy > 0.0f);

        std::printf("[verify] seeds=%d/%d reachable | game_feel=%s | jump_buffer=%s | jolt=%s recast=%s effekseer=%s meshopt=%zu->%zu\n",
                    reachable, verify_seeds, feel_ok ? "PASS" : "FAIL", jump_buf_ok ? "PASS" : "FAIL",
                    w.jolt.using_jolt() ? "ON" : "OFF", w.nav.using_recast() ? "ON" : "OFF",
                    w.effekseer.is_available() ? "ON" : "OFF", w.mesh_rep.raw_verts, w.mesh_rep.unique_verts);
        return (reachable == verify_seeds && feel_ok && jump_buf_ok) ? 0 : 1;
    }

    Assets assets{};
    if (!assets.load(repo_root, seed)) {
        std::cerr << "[shadow_hunter_remake] ERROR: failed to load assets from " << repo_root << "\n";
        return 1;
    }

    GameWorld world{};
    world.generate(seed, false);

    if (headless_demo || !umbra::platform::has_desktop_display()) {
        auto vk = umbra::rhi::create_vulkan_backend(1920u, 1080u);
        if (!vk) {
            std::cerr << "[shadow_hunter_remake] ERROR: Vulkan backend unavailable\n";
            return 1;
        }
        if (!dump_dir.empty()) fs::create_directories(dump_dir);
        auto save = [&](const std::string& name) {
            umbra::rhi::RenderScene25D sc{};
            render_game(world, assets, sc, true);
            vk->render_frame(sc);
            if (!dump_dir.empty()) (void)vk->save_ppm(dump_dir + "/" + name);
        };

        save("sh_00_arena_seed.ppm");

        // Dash forward toward enemy & shatter block stack
        for (int t = 0; t < 48; ++t) {
            FrameInput in{}; in.move_x = 1.0f; in.dash_pressed = (t == 12);
            world.step(in);
        }
        // N1 horizontal cold-steel lunge
        { FrameInput a1{}; a1.attack_pressed = true; world.step(a1); }
        for (int t = 0; t < 10; ++t) world.step({});
        save("sh_01_n1_cold_steel.ppm");

        // Advance right next to Galho & N2 upward launcher (cold steel)
        for (int t = 0; t < 28; ++t) { FrameInput in{}; in.move_x = 1.0f; world.step(in); }
        { FrameInput a2{}; a2.attack_pressed = true; world.step(a2); }
        for (int t = 0; t < 10; ++t) world.step({});
        save("sh_02_n2_launcher_steel.ppm");

        // N3 downward slam (cold steel) shattering blocks & launching debris
        for (int t = 0; t < 20; ++t) world.step({});
        { FrameInput a3{}; a3.attack_pressed = true; world.step(a3); }
        for (int t = 0; t < 16; ++t) world.step({});
        save("sh_03_n3_slam_shatter.ppm");

        // Active Fiery Skill 1 (blazing sword + Effekseer hook + Jolt shockwave!)
        { FrameInput s1{}; s1.skill_slot = 1; world.step(s1); }
        for (int t = 0; t < 14; ++t) world.step({});
        save("sh_04_skill1_fire.ppm");

        std::printf("[shadow_hunter_remake] Forest seed=%d: kills=%d blocks=%d best_combo=%d debris=%zu efk=%u meshopt=%zu->%zu\n",
                    world.seed, world.kills, world.blocks_carved, world.best_combo,
                    world.jolt.debris().size(), world.effekseer.total_triggers(),
                    world.mesh_rep.raw_verts, world.mesh_rep.unique_verts);

        // Crypt Boss Arena (Guardião da Floresta HP 850, blazing Skill 2!)
        assets.stone_atlas = make_stone_atlas(seed + 1, 128u);
        world.generate(seed + 1, true);
        for (int t = 0; t < 120; ++t) { FrameInput in{}; in.move_x = 1.0f; in.dash_pressed = (t == 20); world.step(in); }
        { FrameInput s2{}; s2.skill_slot = 2; world.step(s2); }
        for (int t = 0; t < 14; ++t) world.step({});
        save("sh_05_boss_crypt_skill2.ppm");
        return 0;
    }

    // Live interactive window (desktop with display)
    umbra::platform::WindowDesc wd{};
    wd.width = 1280u; wd.height = 720u;
    wd.title = "Blood Song: Shadow Hunter Remake (Umbra25D)";
    wd.vsync = true;
    auto window = umbra::platform::create_window(wd, false);
    if (!window) return 1;
    umbra::rhi::VulkanWindowRenderer sw{};
    umbra::rhi::SwapchainConfig cfg{};
    cfg.width = std::max(window->framebuffer_width(), 1u);
    cfg.height = std::max(window->framebuffer_height(), 1u);
    cfg.vsync = true;
    if (!sw.initialize(*window, cfg)) return 1;
    bool show_nav = true;
    bool prev_jump = false;
    while (!window->should_close()) {
        window->poll_events();
        if (window->consume_resized()) {
            const uint32_t fbw = window->framebuffer_width(), fbh = window->framebuffer_height();
            if (fbw > 0u && fbh > 0u) (void)sw.resize(fbw, fbh);
        }
        const auto wi = window->sample_input();
        if (wi.quit_requested) break;
        if (wi.toggle_debug_pressed) show_nav = !show_nav;
        if (wi.respawn_pressed) {
            seed += 1;
            assets.stone_atlas = make_stone_atlas(seed, 128u);
            world.generate(seed, (seed % 3 == 0));
        }
        int sk = 0;
        if (wi.slot1_pressed) sk = 1;
        else if (wi.slot2_pressed) sk = 2;
        else if (wi.slot3_pressed) sk = 3;
        else if (wi.slot4_pressed) sk = 4;
        for (int s = 0; s < 2; ++s) {
            FrameInput fi{};
            fi.move_x = wi.character.move_x;
            fi.jump_held = wi.character.jump_held;
            fi.jump_pressed = (s == 0 && wi.character.jump_pressed);
            fi.jump_released = (s == 0 && prev_jump && !wi.character.jump_held);
            fi.dash_pressed = (s == 0 && wi.character.backdash_pressed);
            fi.attack_pressed = (s == 0 && wi.character.attack_pressed);
            fi.skill_slot = (s == 0 ? sk : 0);
            world.step(fi);
        }
        prev_jump = wi.character.jump_held;
        umbra::rhi::RenderScene25D sc{};
        render_game(world, assets, sc, show_nav);
        (void)sw.render_and_present(sc);
    }
    sw.shutdown();
    window.reset();
    return 0;
}

