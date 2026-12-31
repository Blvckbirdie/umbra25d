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
constexpr float kGroundY = 820.0f;
constexpr float kPxPerMeter = 96.0f;

// Castlevania: SotN-inspired jump/gravity tuning (120 Hz fixed step)
constexpr float kSimDt = 1.0f / 120.0f;
constexpr float kGravityUp = -36.0f;
constexpr float kGravityDown = -54.0f;
constexpr float kJumpVel = 15.2f;
constexpr float kMoveSpeed = 6.2f;

struct StoneBlock {
    float x = 0.0f;
    float y = 0.0f; // bottom height above ground
    float z = 0.0f;
    float w = 0.9f;
    float h = 0.9f;
    int hp = 2;
    bool alive = true;
};

struct PillarObstacle {
    float x = 0.0f;
    float z = 0.0f;
    float half_w = 0.55f;
    float half_z = 0.72f;
    float height = 2.6f;
};

struct ProtoEnemy {
    float x = 0.0f;
    float z = 0.0f;
    float hp = 60.0f;
    float max_hp = 60.0f;
    float speed = 2.4f;
    float facing = -1.0f;
    int kind = 0; // 0 = galho, 1 = sapo, 2 = guardiao
    bool alive = true;
    int repath_timer = 0;
    std::vector<umbra::math::Vec2> path{};
};

struct MeshOptReport {
    size_t raw_verts = 0u;
    size_t unique_verts = 0u;
    size_t indices = 0u;
    bool used_meshopt = false;
};

float sample_terrain_noise(int seed, float x, float y) {
#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
    FastNoiseLite fn{};
    fn.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
    fn.SetFractalType(FastNoiseLite::FractalType_FBm);
    fn.SetFractalOctaves(4);
    fn.SetFrequency(0.08f);
    fn.SetSeed(seed);
    return fn.GetNoise(x * 18.0f, y * 18.0f);
#else
    const float s = static_cast<float>(seed % 997) * 0.137f;
    return 0.55f * std::sin(x * 0.45f + s) + 0.30f * std::cos(y * 0.72f - s * 1.4f);
#endif
}

// Procedural gothic stone tile texture (albedo + normal + roughness-like DRMO)
// inspired by Material Maker node graphs, driven by FastNoiseLite when available.
umbra::art::FlipbookAtlas make_procedural_stone_atlas(int seed, uint32_t dim = 128u) {
    umbra::art::FlipbookAtlas atlas{};
    atlas.atlas_id = 0x5704E001ULL + static_cast<uint64_t>(seed);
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
            // Brick/ashlar mortar lines
            const float row = std::floor(v * 4.0f);
            const float bx = std::fmod(u * 2.0f + (std::fmod(row, 2.0f) * 0.5f), 1.0f);
            const float by = std::fmod(v * 4.0f, 1.0f);
            const float edge = std::min({bx, 1.0f - bx, by, 1.0f - by});
            const float bevel = std::clamp(edge * 14.0f, 0.0f, 1.0f);
            const float n = 0.5f + 0.5f * sample_terrain_noise(seed + 19, u * 16.0f, v * 16.0f);
            const float fine = 0.5f + 0.5f * sample_terrain_noise(seed + 71, u * 48.0f, v * 48.0f);
            const float h = bevel * (0.58f + 0.30f * n + 0.12f * fine);
            hmap[static_cast<size_t>(y) * dim + x] = h;

            // Dark mossy gothic stone palette
            const float moss = std::clamp((n - 0.56f) * 2.4f, 0.0f, 1.0f) * bevel;
            const float r = std::clamp((0.20f + 0.30f * h) * (1.0f - 0.35f * moss), 0.0f, 1.0f);
            const float g = std::clamp((0.22f + 0.31f * h) + 0.12f * moss, 0.0f, 1.0f);
            const float b = std::clamp((0.27f + 0.34f * h) * (1.0f - 0.25f * moss), 0.0f, 1.0f);
            const size_t idx = (static_cast<size_t>(y) * dim + x) * 4u;
            atlas.albedo_rgba8[idx + 0u] = static_cast<uint8_t>(r * 255.0f);
            atlas.albedo_rgba8[idx + 1u] = static_cast<uint8_t>(g * 255.0f);
            atlas.albedo_rgba8[idx + 2u] = static_cast<uint8_t>(b * 255.0f);
            atlas.albedo_rgba8[idx + 3u] = 255u;

            const float rough = 0.55f + 0.35f * (1.0f - fine) + 0.10f * moss;
            atlas.drmo_rgba8[idx + 0u] = static_cast<uint8_t>(std::clamp(rough, 0.0f, 1.0f) * 255.0f);
            atlas.drmo_rgba8[idx + 1u] = 20u;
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
            const float dx = (hmap[static_cast<size_t>(y) * dim + xp] - hmap[static_cast<size_t>(y) * dim + xm]) * 3.2f;
            const float dy = (hmap[static_cast<size_t>(yp) * dim + x] - hmap[static_cast<size_t>(ym) * dim + x]) * 3.2f;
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
    a.atlas_id = 0x5011D001ULL;
    a.width = 4u;
    a.height = 4u;
    a.albedo_rgba8.assign(4u * 4u * 4u, 255u);
    return a;
}

// Generates unindexed gothic pillar + terrain chunk triangles and optimizes them with meshoptimizer
MeshOptReport build_and_optimize_arena_mesh(int seed, const std::vector<PillarObstacle>& pillars) {
    struct Vert { float x, y, z; };
    std::vector<Vert> raw;
    raw.reserve(1024u);
    auto push_quad = [&](Vert a, Vert b, Vert c, Vert d) {
        raw.push_back(a); raw.push_back(b); raw.push_back(c);
        raw.push_back(a); raw.push_back(c); raw.push_back(d);
    };
    // Terrain strip (16x4 quads displaced by FastNoiseLite)
    constexpr int kNx = 16;
    constexpr int kNz = 4;
    for (int iz = 0; iz < kNz; ++iz) {
        for (int ix = 0; ix < kNx; ++ix) {
            auto v_at = [&](int gx, int gz) -> Vert {
                const float x = kArenaMinX + (kArenaMaxX - kArenaMinX) * (static_cast<float>(gx) / kNx);
                const float z = -kArenaHalfZ + (2.0f * kArenaHalfZ) * (static_cast<float>(gz) / kNz);
                const float y = 0.08f * sample_terrain_noise(seed, x, z);
                return {x, y, z};
            };
            push_quad(v_at(ix, iz), v_at(ix + 1, iz), v_at(ix + 1, iz + 1), v_at(ix, iz + 1));
        }
    }
    // 6-face boxes for each stone pillar obstacle
    for (const auto& p : pillars) {
        const float x0 = p.x - p.half_w, x1 = p.x + p.half_w;
        const float z0 = p.z - p.half_z, z1 = p.z + p.half_z;
        const float y0 = 0.0f, y1 = p.height;
        push_quad({x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0});
        push_quad({x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0});
        push_quad({x0, y0, z1}, {x0, y1, z1}, {x1, y1, z1}, {x1, y0, z1});
        push_quad({x0, y0, z0}, {x0, y1, z0}, {x0, y1, z1}, {x0, y0, z1});
        push_quad({x1, y0, z0}, {x1, y0, z1}, {x1, y1, z1}, {x1, y1, z0});
    }

    MeshOptReport rep{};
    rep.raw_verts = raw.size();
    rep.indices = raw.size();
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

void emit_sprite_px(
    umbra::rhi::RenderScene25D& scene,
    const umbra::art::FlipbookAtlas* atlas,
    float cx,
    float cy,
    float w,
    float h,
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

struct ProtoWorld {
    int seed = 2026;
    bool crypt_biome = false;
    float time_sec = 0.0f;

    // Player (Alaric, SotN 120 Hz jump/gravity + cold steel sword / blazing skill)
    float px = 4.2f;
    float py = 0.0f;
    float pz = 0.0f;
    float pvx = 0.0f;
    float pvy = 0.0f;
    float pfacing = 1.0f;
    bool on_ground = true;
    int jumps_left = 2;
    float basic_slash_timer = 0.0f;
    float skill_fire_timer = 0.0f;
    int score_blocks_carved = 0;
    int score_kills = 0;

    std::vector<float> terrain_profile{};
    std::vector<PillarObstacle> pillars{};
    std::vector<StoneBlock> blocks{};
    std::vector<ProtoEnemy> enemies{};
    MeshOptReport mesh_report{};

    umbra::physics::JoltPropsWorld jolt_world{};
    umbra::navigation::RecastArenaNav nav{};
    umbra::vfx::EffekseerVfxBridge effekseer{};

#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
    ozz::animation::Skeleton ozz_skeleton{};
    ozz::animation::Animation ozz_anim{};
    ozz::animation::SamplingJob::Context ozz_ctx{};
#endif

    void generate(int new_seed) {
        seed = new_seed;
        crypt_biome = (std::abs(seed) % 2 == 1);
        time_sec = 0.0f;
        px = 3.8f;
        py = 0.0f;
        pz = 0.0f;
        pvx = 0.0f;
        pvy = 0.0f;
        pfacing = 1.0f;
        on_ground = true;
        jumps_left = 2;
        basic_slash_timer = 0.0f;
        skill_fire_timer = 0.0f;
        score_blocks_carved = 0;
        score_kills = 0;

        // 1. FastNoiseLite-driven terrain profile (64 samples across 18m arena)
        terrain_profile.resize(64u);
        for (size_t i = 0u; i < terrain_profile.size(); ++i) {
            const float x = (static_cast<float>(i) / 63.0f) * kArenaMaxX;
            terrain_profile[i] = sample_terrain_noise(seed, x, 0.0f);
        }

        // 2. Seeded stone pillar obstacles for Recast NavMesh baking
        pillars.clear();
        const float p0x = 7.4f + 0.9f * sample_terrain_noise(seed + 3, 2.0f, 1.0f);
        const float p1x = 11.4f + 0.9f * sample_terrain_noise(seed + 7, 5.0f, 3.0f);
        const float p0z = 0.45f * sample_terrain_noise(seed + 11, 1.0f, 4.0f);
        const float p1z = -0.55f * sample_terrain_noise(seed + 17, 3.0f, 2.0f);
        pillars.push_back({p0x, p0z, 0.52f, 0.85f, 2.4f});
        pillars.push_back({p1x, p1z, 0.56f, 0.90f, 2.7f});

        // 3. Optimize generated terrain + pillar geometry via meshoptimizer
        mesh_report = build_and_optimize_arena_mesh(seed, pillars);

        // 4. Bake Recast/Detour NavMesh around the seeded stone pillars
        std::vector<umbra::navigation::NavObstacle2D> obs;
        obs.reserve(pillars.size());
        for (const auto& p : pillars) {
            obs.push_back({p.x - p.half_w, p.x + p.half_w, p.z - p.half_z, p.z + p.half_z, p.height});
        }
        (void)nav.bake_arena(kArenaMinX, kArenaMaxX, kArenaHalfZ, obs, 0.35f);

        // 5. Initialize Jolt secondary physics & destructible stone/wood block stack
        (void)jolt_world.init(0.0f, kArenaMinX, kArenaMaxX);
        blocks.clear();
        const float stack_x = p0x - 1.55f;
        blocks.push_back({stack_x, 0.0f, 0.0f, 0.78f, 0.78f, 1, true});
        blocks.push_back({stack_x + 0.82f, 0.0f, 0.0f, 0.78f, 0.78f, 1, true});
        blocks.push_back({stack_x + 0.41f, 0.78f, 0.0f, 0.74f, 0.74f, 1, true});
        blocks.push_back({p1x + 1.35f, 0.0f, 0.0f, 0.84f, 0.84f, 2, true});
        blocks.push_back({p1x + 1.35f, 0.84f, 0.0f, 0.80f, 0.80f, 1, true});

        // 6. Initialize Effekseer core manager
        (void)effekseer.init(1024);

        // 7. Spawn enemies behind pillars so Recast/Detour visibly steers them around obstacles
        enemies.clear();
        enemies.push_back({p0x + 2.4f, p0z, 60.0f, 60.0f, 2.35f, -1.0f, 0, true, 0, {}});
        enemies.push_back({p1x + 2.8f, p1z, 75.0f, 75.0f, 1.95f, -1.0f, 1, true, 0, {}});
        enemies.push_back({15.8f, 0.0f, 180.0f, 180.0f, 1.45f, -1.0f, 2, true, 0, {}});
        for (auto& e : enemies) {
            e.path = nav.find_path({e.x, e.z}, {px, pz}).waypoints_xz;
        }
    }

    void trigger_basic_attack() {
        if (basic_slash_timer > 0.05f) return;
        basic_slash_timer = 0.24f;
        const float reach_x = px + pfacing * 1.45f;
        for (auto& blk : blocks) {
            if (!blk.alive) continue;
            if (std::abs(blk.x - reach_x) < 1.35f && std::abs(blk.y - py) < 1.5f) {
                shatter_block(blk, pfacing * 3.5f);
            }
        }
        for (auto& e : enemies) {
            if (!e.alive) continue;
            if (std::abs(e.x - reach_x) < 1.6f && std::abs(e.z - pz) < 1.4f) {
                e.hp -= 24.0f;
                e.x = std::clamp(e.x + pfacing * 0.45f, kArenaMinX + 0.6f, kArenaMaxX - 0.6f);
                if (e.hp <= 0.0f) {
                    e.alive = false;
                    ++score_kills;
                    spawn_debris_burst(e.x, 0.8f, 8, 2u);
                }
            }
        }
    }

    void trigger_fire_skill() {
        skill_fire_timer = 0.55f;
        (void)effekseer.notify_skill_trigger(1u, {px, py});
        jolt_world.apply_shockwave({px + pfacing * 1.2f, 0.3f}, 5.5f, 8.5f);
        const float reach_x = px + pfacing * 2.1f;
        for (auto& blk : blocks) {
            if (!blk.alive) continue;
            if (std::abs(blk.x - reach_x) < 2.6f) {
                shatter_block(blk, pfacing * 5.8f);
            }
        }
        for (auto& e : enemies) {
            if (!e.alive) continue;
            if (std::abs(e.x - reach_x) < 2.9f) {
                e.hp -= 50.0f;
                if (e.hp <= 0.0f) {
                    e.alive = false;
                    ++score_kills;
                    spawn_debris_burst(e.x, 0.9f, 10, 2u);
                }
            }
        }
    }

    void shatter_block(StoneBlock& blk, float push_x) {
        blk.hp -= 1;
        if (blk.hp <= 0) {
            blk.alive = false;
            ++score_blocks_carved;
            spawn_debris_burst(blk.x, blk.y + blk.h * 0.5f, 7, 0u, push_x);
            jolt_world.apply_shockwave({blk.x, blk.y + 0.2f}, 3.2f, 5.2f);
        }
    }

    void spawn_debris_burst(float ox, float oy, int count, uint8_t kind, float bias_vx = 0.0f) {
        for (int i = 0; i < count; ++i) {
            const float spread = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * 1.6f;
            const float vy = 4.2f + static_cast<float>(i % 4) * 1.4f;
            jolt_world.spawn_debris(
                {ox + 0.08f * spread, oy + 0.12f * static_cast<float>(i % 3)},
                {spread + bias_vx, vy},
                0.08f + 0.02f * static_cast<float>(i % 3),
                2.4f,
                static_cast<uint8_t>((kind + i) % 3));
        }
    }

    void step(float move_x, bool jump_pressed, bool attack_pressed, bool skill_pressed) {
        time_sec += kSimDt;
        if (basic_slash_timer > 0.0f) basic_slash_timer = std::max(0.0f, basic_slash_timer - kSimDt);
        if (skill_fire_timer > 0.0f) skill_fire_timer = std::max(0.0f, skill_fire_timer - kSimDt);

        if (std::abs(move_x) > 0.05f) {
            pfacing = (move_x >= 0.0f) ? 1.0f : -1.0f;
            pvx = move_x * kMoveSpeed;
        } else {
            pvx *= 0.80f;
        }
        if (jump_pressed && jumps_left > 0) {
            pvy = kJumpVel;
            on_ground = false;
            --jumps_left;
        }
        const float g = (pvy > 0.0f) ? kGravityUp : kGravityDown;
        pvy += g * kSimDt;
        px = std::clamp(px + pvx * kSimDt, kArenaMinX + 0.7f, kArenaMaxX - 0.7f);
        py += pvy * kSimDt;
        if (py <= 0.0f) {
            py = 0.0f;
            pvy = 0.0f;
            on_ground = true;
            jumps_left = 2;
        }

        if (attack_pressed) trigger_basic_attack();
        if (skill_pressed) trigger_fire_skill();

        // Steer enemies using real Recast/Detour NavMesh waypoints around stone pillars
        for (auto& e : enemies) {
            if (!e.alive) continue;
            if (--e.repath_timer <= 0) {
                e.path = nav.find_path({e.x, e.z}, {px, pz}).waypoints_xz;
                e.repath_timer = 18;
            }
            if (e.path.size() >= 2u) {
                const umbra::math::Vec2 target = e.path[1];
                const float dx = target.x - e.x;
                const float dz = target.y - e.z;
                const float dist = std::sqrt(dx * dx + dz * dz);
                if (dist > 0.15f) {
                    const float step_d = std::min(dist, e.speed * kSimDt);
                    e.x = std::clamp(e.x + (dx / dist) * step_d, kArenaMinX + 0.6f, kArenaMaxX - 0.6f);
                    e.z = std::clamp(e.z + (dz / dist) * step_d, -kArenaHalfZ + 0.35f, kArenaHalfZ - 0.35f);
                    e.facing = (dx >= 0.0f) ? 1.0f : -1.0f;
                }
            }
        }

        jolt_world.step(kSimDt);
        effekseer.step(kSimDt);
    }
};

struct ProtoAssets {
    umbra::ui::FontAtlas font{};
    umbra::art::FlipbookAtlas forest_bg{};
    umbra::art::FlipbookAtlas crypt_bg{};
    umbra::art::FlipbookAtlas alaric_atlas{};
    umbra::art::FlipbookAtlas enemies_atlas{};
    umbra::art::FlipbookAtlas stone_atlas{};
    umbra::art::FlipbookAtlas solid{};

    umbra::art::UvRect uv_idle{  43.0f / 2048.0f,  14.0f / 1024.0f, 425.0f / 2048.0f, 492.0f / 1024.0f};
    umbra::art::UvRect uv_run{  551.0f / 2048.0f,  14.0f / 1024.0f, 433.0f / 2048.0f, 492.0f / 1024.0f};
    umbra::art::UvRect uv_dash{1036.0f / 2048.0f, 117.0f / 1024.0f, 488.0f / 2048.0f, 389.0f / 1024.0f};
    umbra::art::UvRect uv_skill{  12.0f / 2048.0f, 641.0f / 1024.0f, 488.0f / 2048.0f, 377.0f / 1024.0f};

    umbra::art::UvRect uv_galho{   8.0f / 2048.0f,  24.0f / 1024.0f, 290.0f / 2048.0f, 480.0f / 1024.0f};
    umbra::art::UvRect uv_sapo{  310.0f / 2048.0f, 184.0f / 1024.0f, 310.0f / 2048.0f, 320.0f / 1024.0f};
    umbra::art::UvRect uv_boss{  626.0f / 2048.0f,   8.0f / 1024.0f, 390.0f / 2048.0f, 496.0f / 1024.0f};

    bool load(const std::string& root, int seed) {
        if (!font.load_from_files(root + "/assets/fonts/body_ui.png", root + "/assets/fonts/body_ui.json")) {
            return false;
        }
        if (auto f = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/blood_song_forest_arena.png",
                root + "/games/blood_song/assets/blood_song_forest_arena_normal.png"); f) forest_bg = std::move(*f);
        if (auto c = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/blood_song_crypt_arena.png",
                root + "/games/blood_song/assets/blood_song_crypt_arena_normal.png"); c) crypt_bg = std::move(*c);
        if (auto a = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/alaric_painted_atlas.png",
                root + "/games/blood_song/assets/alaric_painted_atlas_normal.png"); a) alaric_atlas = std::move(*a);
        if (auto e = umbra::art::load_flipbook_atlas_png(
                root + "/games/blood_song/assets/enemies_atlas.png",
                root + "/games/blood_song/assets/enemies_atlas_normal.png"); e) enemies_atlas = std::move(*e);
        stone_atlas = make_procedural_stone_atlas(seed, 128u);
        solid = make_solid_atlas();
        return alaric_atlas.valid() && enemies_atlas.valid() && forest_bg.valid();
    }
};

void render_proto(const ProtoWorld& w, const ProtoAssets& a, umbra::rhi::RenderScene25D& scene, bool show_debug_nav) {
    scene = umbra::rhi::RenderScene25D{};
    scene.viewport_world_height = 10.0f;
    scene.camera_pos = {0.0f, 0.0f};
    scene.time_sec = w.time_sec;
    scene.biome = w.crypt_biome ? umbra::rhi::BiomeKind::GothicCastle : umbra::rhi::BiomeKind::ForestSwamp;
    scene.sun = {{-0.3f, -0.8f}, {0.72f, 0.80f, 1.0f}, 1.25f};
    scene.effects.bloom_strength = 0.22f;

    const auto world_to_px_x = [](float wx) { return 96.0f + wx * kPxPerMeter; };

    // 1. Arena backdrop
    const auto* bg = (w.crypt_biome && a.crypt_bg.valid()) ? &a.crypt_bg : &a.forest_bg;
    emit_sprite_px(scene, bg, kLogicalW * 0.5f, kLogicalH * 0.5f, kLogicalW, kLogicalH,
                   {0.0f, 0.0f, 1.0f, 1.0f}, {0.92f, 0.94f, 1.0f, 1.0f}, -5.0f);

    // 2. FastNoiseLite-driven terrain silhouette strip (native approximation of Terrain3D heightfield)
    for (size_t i = 0u; i < w.terrain_profile.size(); ++i) {
        const float tx = static_cast<float>(i) / static_cast<float>(w.terrain_profile.size() - 1u);
        const float sx = 96.0f + tx * (kArenaMaxX * kPxPerMeter);
        const float h_px = 46.0f + (0.5f + 0.5f * w.terrain_profile[i]) * 24.0f;
        emit_sprite_px(scene, &a.stone_atlas, sx, kGroundY + 32.0f - h_px * 0.25f, 36.0f, h_px,
                       {0.0f, 0.0f, 0.5f, 0.5f}, {0.46f, 0.50f, 0.56f, 0.88f}, -1.5f);
    }

    // 3. Seeded stone pillars (NavMesh obstacles, procedural stone texture inspired by Material Maker)
    for (const auto& p : w.pillars) {
        const float sx = world_to_px_x(p.x);
        const float depth_off = p.z * 34.0f;
        const float pw = p.half_w * 2.0f * kPxPerMeter;
        const float ph = p.height * 105.0f;
        const float seg_h = ph * 0.5f;
        // Two stacked [0,1] UV quads avoid clamp-to-edge vertical smearing
        emit_sprite_px(scene, &a.stone_atlas, sx, kGroundY + depth_off - seg_h * 0.5f, pw, seg_h,
                       {0.0f, 0.0f, 1.0f, 1.0f}, {0.78f, 0.82f, 0.90f, 0.98f}, 0.2f + p.z * 0.1f);
        emit_sprite_px(scene, &a.stone_atlas, sx, kGroundY + depth_off - seg_h * 1.5f, pw, seg_h,
                       {0.0f, 0.0f, 1.0f, 1.0f}, {0.86f, 0.90f, 0.95f, 0.98f}, 0.2f + p.z * 0.1f);
        // Pillar capital cornice + ground shadow
        emit_sprite_px(scene, &a.stone_atlas, sx, kGroundY + depth_off - ph - 8.0f, pw * 1.16f, 18.0f,
                       {0.0f, 0.0f, 1.0f, 0.25f}, {0.90f, 0.93f, 0.98f, 1.0f}, 0.25f + p.z * 0.1f);
        emit_sprite_px(scene, &a.solid, sx, kGroundY + depth_off + 6.0f, pw * 1.25f, 18.0f,
                       {0.0f, 0.0f, 1.0f, 1.0f}, {0.02f, 0.02f, 0.05f, 0.55f}, -0.2f);
    }

    // 4. Destructible carved stone blocks (Voxel Tools + Jolt crate stack concept)
    for (const auto& b : w.blocks) {
        if (!b.alive) continue;
        const float sx = world_to_px_x(b.x);
        const float bw = b.w * kPxPerMeter;
        const float bh = b.h * kPxPerMeter;
        const float sy = kGroundY - (b.y + b.h * 0.5f) * kPxPerMeter;
        const umbra::math::Vec4 tint = (b.hp >= 2)
            ? umbra::math::Vec4{0.96f, 0.92f, 0.86f, 1.0f}
            : umbra::math::Vec4{1.05f, 0.78f, 0.58f, 1.0f};
        emit_sprite_px(scene, &a.stone_atlas, sx, sy, bw, bh,
                       {0.0f, 0.0f, 1.0f, 1.0f}, tint, 1.2f);
    }

    // 5. Debug NavMesh waypoints from RecastArenaNav
    if (show_debug_nav) {
        for (const auto& e : w.enemies) {
            if (!e.alive || e.path.size() < 2u) continue;
            for (size_t i = 0u; i + 1u < e.path.size(); ++i) {
                const auto p0 = e.path[i];
                const auto p1 = e.path[i + 1u];
                const float x0 = world_to_px_x(p0.x), y0 = kGroundY + p0.y * 42.0f;
                const float x1 = world_to_px_x(p1.x), y1 = kGroundY + p1.y * 42.0f;
                const int steps = 5;
                for (int s = 0; s <= steps; ++s) {
                    const float t = static_cast<float>(s) / steps;
                    emit_sprite_px(scene, &a.solid, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, 9.0f, 9.0f,
                                   {0.0f, 0.0f, 1.0f, 1.0f}, {0.20f, 0.95f, 0.85f, 0.85f}, 2.4f);
                }
            }
        }
    }

    // 6. Enemies steered by Recast/Detour
    for (const auto& e : w.enemies) {
        if (!e.alive) continue;
        const float sx = world_to_px_x(e.x);
        const float sy = kGroundY + e.z * 34.0f;
        const umbra::art::UvRect uv = (e.kind == 2) ? a.uv_boss : (e.kind == 1 ? a.uv_sapo : a.uv_galho);
        const float h = (e.kind == 2) ? 310.0f : (e.kind == 1 ? 150.0f : 210.0f);
        const float wpx = h * ((uv.w * 2048.0f) / (uv.h * 1024.0f));
        emit_sprite_px(scene, &a.enemies_atlas, sx, sy - h * 0.5f, wpx, h,
                       uv, {1.0f, 1.0f, 1.0f, 1.0f}, 1.5f + e.z * 0.1f, e.facing > 0.0f);
        // HP bar
        const float ratio = std::clamp(e.hp / e.max_hp, 0.0f, 1.0f);
        emit_sprite_px(scene, &a.solid, sx, sy - h - 18.0f, 96.0f, 10.0f,
                       {0.0f, 0.0f, 1.0f, 1.0f}, {0.08f, 0.06f, 0.08f, 0.90f}, 2.8f);
        emit_sprite_px(scene, &a.solid, sx - 48.0f * (1.0f - ratio), sy - h - 18.0f, 94.0f * ratio, 7.0f,
                       {0.0f, 0.0f, 1.0f, 1.0f}, {0.92f, 0.22f, 0.24f, 0.95f}, 2.85f);
    }

    // 7. Alaric (cold steel sword on idle/run/basic, blazing fiery sword ONLY on Slot 1 skill!)
    const bool is_skill = w.skill_fire_timer > 0.0f;
    const bool is_basic = !is_skill && w.basic_slash_timer > 0.0f;
    const bool is_moving = std::abs(w.pvx) > 0.4f;
    const umbra::art::UvRect huv = is_skill ? a.uv_skill : (is_basic ? a.uv_dash : (is_moving ? a.uv_run : a.uv_idle));
    const float hh = 290.0f;
    const float hw = hh * ((huv.w * 2048.0f) / (huv.h * 1024.0f));
    const float hx = world_to_px_x(w.px);
    const float hy = kGroundY - w.py * kPxPerMeter;
    const float lean = is_basic ? (-0.14f * w.pfacing) : 0.0f;
    emit_sprite_px(scene, &a.alaric_atlas, hx, hy - hh * 0.5f, hw, hh,
                   huv, {1.0f, 1.0f, 1.0f, 1.0f}, 2.0f, w.pfacing < 0.0f, lean);

    // Dynamic light for moonlight/skill fire
    if (is_skill) {
        scene.lights.push_back({{scene.camera_pos.x + (hx / kLogicalW - 0.5f) * 17.7f, 0.0f},
                                {1.4f, 0.55f, 0.18f}, 5.5f, 2.2f});
    } else {
        scene.lights.push_back({{0.0f, 1.6f}, {0.55f, 0.72f, 1.0f}, 7.0f, 0.9f});
    }

    // 8. Jolt Physics 5.7 secondary stone/wood/ember shards (using procedural stone atlas, NOT slash ribbon!)
    for (const auto& d : w.jolt_world.debris()) {
        const float fade = std::clamp(1.0f - d.life_sec / std::max(0.05f, d.max_life_sec), 0.0f, 1.0f);
        const float dx = world_to_px_x(d.pos.x);
        const float dy = kGroundY - d.pos.y * kPxPerMeter;
        const float sz = d.half_extent * 240.0f;
        const umbra::math::Vec4 col = (d.kind == 2u)
            ? umbra::math::Vec4{1.25f, 0.58f, 0.24f, fade}
            : ((d.kind == 1u)
                ? umbra::math::Vec4{0.62f, 0.44f, 0.28f, fade}
                : umbra::math::Vec4{0.82f, 0.85f, 0.92f, fade});
        emit_sprite_px(scene, &a.stone_atlas, dx, dy, sz, sz * 0.78f,
                       {0.1f, 0.1f, 0.4f, 0.4f}, col, 2.2f, false, d.rotation_rad);
    }

    // 9. Clean telemetry HUD panel showing real backend status of ALL 10 repositories
    emit_sprite_px(scene, &a.solid, 330.0f, 130.0f, 620.0f, 224.0f,
                   {0.0f, 0.0f, 1.0f, 1.0f}, {0.03f, 0.04f, 0.07f, 0.78f}, 8.5f);
    umbra::ui::TextStyle st{};
    st.font = umbra::ui::FontId::BodyUi;
    st.size_px = 20.0f;
    st.color = {0.95f, 0.96f, 0.98f, 1.0f};
    st.outline_px = 1.2f;

    char buf[256];
    a.font.emit_text_quads(scene, "BLOOD SONG — PROTOTIPO 3P (UMBRA25D C++23 / VULKAN 1.3)",
                           {36.0f, 28.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 600.0f, 9.0f);
    st.size_px = 18.0f;
    std::snprintf(buf, sizeof(buf), "Jolt: %s | Debris: %zu",
                  w.jolt_world.using_jolt() ? "LIVE 5.7" : "Fallback", w.jolt_world.debris().size());
    a.font.emit_text_quads(scene, buf, {36.0f, 62.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
    std::snprintf(buf, sizeof(buf), "Recast: %s | Enemies steered: %zu",
                  w.nav.using_recast() ? "LIVE 1.6" : "Grid2D", w.enemies.size());
    a.font.emit_text_quads(scene, buf, {36.0f, 90.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
    std::snprintf(buf, sizeof(buf), "Effekseer: %s | Triggers: %u",
                  w.effekseer.is_available() ? "CORE 1.80.8" : "OFF", w.effekseer.total_triggers());
    a.font.emit_text_quads(scene, buf, {36.0f, 118.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
    const char* ozz_s = "ozz 0.17.0 LIVE";
#else
    const char* ozz_s = "ozz OFF";
#endif
#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
    const char* fn_s = "FastNoiseLite LIVE";
#else
    const char* fn_s = "SinNoise";
#endif
    std::snprintf(buf, sizeof(buf), "%s | %s (seed=%d)", ozz_s, fn_s, w.seed);
    a.font.emit_text_quads(scene, buf, {36.0f, 146.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
    std::snprintf(buf, sizeof(buf), "meshopt: %s (%zu->%zu verts)",
                  w.mesh_report.used_meshopt ? "LIVE" : "OFF",
                  w.mesh_report.raw_verts, w.mesh_report.unique_verts);
    a.font.emit_text_quads(scene, buf, {36.0f, 174.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
    std::snprintf(buf, sizeof(buf), "Blocos quebrados: %d | Abates: %d | Godot4 ref: 3",
                  w.score_blocks_carved, w.score_kills);
    a.font.emit_text_quads(scene, buf, {36.0f, 202.0f}, kLogicalW, kLogicalH, umbra::ui::TextAlign::Left, st, 590.0f, 9.0f);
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
    bool headless_dump = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--root" && i + 1 < argc) repo_root = argv[++i];
        else if (arg == "--dump-dir" && i + 1 < argc) { dump_dir = argv[++i]; headless_dump = true; }
        else if (arg == "--seed" && i + 1 < argc) seed = std::atoi(argv[++i]);
        else if (arg == "--headless-dump") headless_dump = true;
    }

    ProtoAssets assets{};
    if (!assets.load(repo_root, seed)) {
        std::cerr << "[blood_song_3p_proto] ERROR: failed to load assets from " << repo_root << "\n";
        return 1;
    }

    ProtoWorld world{};
    world.generate(seed);

    std::printf("[blood_song_3p_proto] seed=%d biome=%s jolt=%s recast=%s effekseer=%s meshopt=%s(%zu->%zu)\n",
                world.seed,
                world.crypt_biome ? "crypt" : "forest",
                world.jolt_world.using_jolt() ? "ON" : "OFF",
                world.nav.using_recast() ? "ON" : "OFF",
                world.effekseer.is_available() ? "ON" : "OFF",
                world.mesh_report.used_meshopt ? "ON" : "OFF",
                world.mesh_report.raw_verts,
                world.mesh_report.unique_verts);

    if (headless_dump || !umbra::platform::has_desktop_display()) {
        auto vk = umbra::rhi::create_vulkan_backend(1920u, 1080u);
        if (!vk) {
            std::cerr << "[blood_song_3p_proto] ERROR: Vulkan backend unavailable\n";
            return 1;
        }
        if (!dump_dir.empty()) fs::create_directories(dump_dir);
        auto save = [&](const std::string& name) {
            umbra::rhi::RenderScene25D sc{};
            render_proto(world, assets, sc, true);
            vk->render_frame(sc);
            if (!dump_dir.empty()) (void)vk->save_ppm(dump_dir + "/" + name);
        };

        // Frame 0: initial seeded forest arena with stacked blocks & NavMesh paths
        save("proto_00_seed_arena.ppm");

        // Advance: run forward toward block stack + enemies follow via Recast
        for (int t = 0; t < 55; ++t) world.step(1.0f, t == 20, false, false);
        save("proto_01_nav_and_jump.ppm");

        // Advance: cold-steel basic attack shattering the first block
        world.step(0.0f, false, true, false);
        for (int t = 0; t < 18; ++t) world.step(0.0f, false, false, false);
        save("proto_02_steel_shatter.ppm");

        // Advance: fiery Slot 1 skill triggering Effekseer hook + Jolt shockwave
        world.step(0.0f, false, false, true);
        for (int t = 0; t < 24; ++t) world.step(0.0f, false, false, false);
        save("proto_03_skill_shockwave.ppm");

        std::printf("[blood_song_3p_proto] seed=%d combat stats: blocks_carved=%d kills=%d debris=%zu efk_triggers=%u\n",
                    world.seed, world.score_blocks_carved, world.score_kills,
                    world.jolt_world.debris().size(), world.effekseer.total_triggers());

        // Alternate seed (odd -> Crypt biome, new pillar & terrain layout)
        assets.stone_atlas = make_procedural_stone_atlas(seed + 1, 128u);
        world.generate(seed + 1);
        for (int t = 0; t < 30; ++t) world.step(0.6f, false, false, false);
        save("proto_04_crypt_seed.ppm");

        std::printf("[blood_song_3p_proto] Dumped 5 Vulkan 1.3 frames to %s (alt_seed=%d)\n",
                    dump_dir.c_str(), world.seed);
        return 0;
    }

    // Live interactive window (desktop with display)
    umbra::platform::WindowDesc wd{};
    wd.width = 1280u;
    wd.height = 720u;
    wd.title = "Blood Song — Prototipo 3P (Umbra25D)";
    wd.vsync = true;
    auto window = umbra::platform::create_window(wd, false);
    if (!window) return 1;
    umbra::rhi::VulkanWindowRenderer swapchain_renderer{};
    umbra::rhi::SwapchainConfig sc_cfg{};
    sc_cfg.width = std::max(window->framebuffer_width(), 1u);
    sc_cfg.height = std::max(window->framebuffer_height(), 1u);
    sc_cfg.vsync = true;
    if (!swapchain_renderer.initialize(*window, sc_cfg)) {
        return 1;
    }
    bool show_nav = true;
    while (!window->should_close()) {
        window->poll_events();
        if (window->consume_resized()) {
            const std::uint32_t fbw = window->framebuffer_width();
            const std::uint32_t fbh = window->framebuffer_height();
            if (fbw > 0u && fbh > 0u) (void)swapchain_renderer.resize(fbw, fbh);
        }
        const auto in = window->sample_input();
        if (in.quit_requested) break;
        if (in.toggle_debug_pressed) show_nav = !show_nav;
        if (in.respawn_pressed) {
            seed += 1;
            assets.stone_atlas = make_procedural_stone_atlas(seed, 128u);
            world.generate(seed);
        }
        for (int s = 0; s < 2; ++s) {
            world.step(in.character.move_x,
                       s == 0 && in.character.jump_pressed,
                       s == 0 && in.character.attack_pressed,
                       s == 0 && in.slot1_pressed);
        }
        umbra::rhi::RenderScene25D sc{};
        render_proto(world, assets, sc, show_nav);
        (void)swapchain_renderer.render_and_present(sc);
    }
    swapchain_renderer.shutdown();
    window.reset();
    return 0;
}
