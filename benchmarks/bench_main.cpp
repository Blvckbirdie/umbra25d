#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/combat/Combat2D.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/ecs/Ecs.hpp"
#include "umbra/gameplay/EnemyAI.hpp"
#include "umbra/gameplay/SparkParticles.hpp"
#include "umbra/jobs/JobSystem.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/mem/Allocators.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/profiler/Profiler.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

struct Velocity2D {
    float vx = 0.0f;
    float vy = 0.0f;
};

struct CombatState {
    float hp = 100.0f;
    float stamina = 100.0f;
    uint16_t iframe_ticks = 0;
    uint16_t attack_cd = 0;
};

struct alignas(16) TransientPacket {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint32_t flags = 0;
};

constexpr std::uint32_t kEntityCount = 100000u;
constexpr std::uint32_t kDynamicBodyCount = 10000u;
constexpr std::uint32_t kSpatialQueryCount = 1000u;
constexpr std::uint32_t kArenaStructCount = 10000u;
constexpr std::uint32_t kEnemyBenchCount = 1000u;
constexpr std::uint32_t kSparkCapacity = 512u;
constexpr std::uint32_t kSkinnedCharCount = 20u;
constexpr std::uint32_t kWarmupFrames = 30u;
constexpr std::uint32_t kMeasuredFrames = 200u;
constexpr double kP99BudgetMs = 4.0;

} // namespace

int main() {
    using Clock = std::chrono::steady_clock;

    umbra::profiler::Profiler& prof = umbra::profiler::Profiler::instance();
    prof.reset();
    prof.set_enabled(true);

    umbra::jobs::JobSystem jobs{};
    umbra::core::Pcg32 rng(0x5A17BEEFull, 1337ull);

    // 1) Setup 100,000 ECS entities with Transform2D + Velocity2D + CombatState
    umbra::ecs::Registry registry;
    registry.storage<umbra::core::Transform2D>().reserve(kEntityCount);
    registry.storage<Velocity2D>().reserve(kEntityCount);
    registry.storage<CombatState>().reserve(kEntityCount);

    for (std::uint32_t i = 0; i < kEntityCount; ++i) {
        const umbra::ecs::Entity e = registry.create();
        registry.emplace<umbra::core::Transform2D>(
            e,
            umbra::math::Vec2{rng.range(-120.0f, 120.0f), rng.range(-60.0f, 60.0f)},
            rng.range(-1.0f, 1.0f),
            (i & 1u) == 0u ? 1.0f : -1.0f);
        registry.emplace<Velocity2D>(
            e,
            rng.range(-6.0f, 6.0f),
            rng.range(-4.0f, 4.0f));
        registry.emplace<CombatState>(
            e,
            100.0f,
            rng.range(40.0f, 100.0f),
            static_cast<uint16_t>(i & 15u),
            static_cast<uint16_t>(i & 31u));
    }

    // 2) Setup 10,000 dynamic bodies in CSR SpatialHashGrid + 1,000 fixed query boxes
    std::vector<umbra::math::Aabb2D> dynamic_bodies(kDynamicBodyCount);
    umbra::physics::SpatialHashGrid grid(2.0f, 16384u, kDynamicBodyCount);

    std::vector<umbra::math::Aabb2D> queries;
    queries.reserve(kSpatialQueryCount);
    for (std::uint32_t i = 0; i < kSpatialQueryCount; ++i) {
        queries.push_back(umbra::math::Aabb2D::from_center_extents(
            {rng.range(-115.0f, 115.0f), rng.range(-55.0f, 55.0f)},
            {1.5f, 1.5f}));
    }

    // 3) FrameArena for 10,000 transient structs per frame
    umbra::mem::FrameArena arena(2u * 1024u * 1024u);

    // 4) Massive Combat & Gameplay section: 1,000 enemies (AI + Combat) + 512 active sparks
    std::vector<umbra::gameplay::EnemyAIComponent> enemy_ais;
    std::vector<umbra::physics::CharacterState2D> enemy_states(kEnemyBenchCount);
    std::vector<umbra::combat::CombatComponent> enemy_combats(kEnemyBenchCount);
    std::vector<umbra::combat::Hurtbox2D> enemy_hurtboxes(kEnemyBenchCount);
    enemy_ais.reserve(kEnemyBenchCount);

    for (std::uint32_t i = 0; i < kEnemyBenchCount; ++i) {
        const float spawn_x = rng.range(-14.0f, 14.0f);
        if ((i & 1u) == 0u) {
            enemy_ais.push_back(umbra::gameplay::make_shadow_stalker_ai(spawn_x));
            enemy_hurtboxes[i].hp = 60.0f;
            enemy_hurtboxes[i].max_hp = 60.0f;
        } else {
            enemy_ais.push_back(umbra::gameplay::make_armored_warden_ai(spawn_x));
            enemy_hurtboxes[i].hp = 120.0f;
            enemy_hurtboxes[i].max_hp = 120.0f;
        }
        enemy_hurtboxes[i].team = 1u;
        enemy_states[i].pos = {spawn_x, 0.75f};
        enemy_states[i].grounded = true;
        enemy_states[i].facing = (i & 2u) == 0u ? int8_t{1} : int8_t{-1};
    }

    umbra::combat::CombatSystem combat_sys;
    umbra::gameplay::SparkParticlePool sparks(kSparkCapacity);
    sparks.emit_burst({0.0f, 1.2f}, {0.0f, 1.0f}, kSparkCapacity, {3.0f, 1.4f, 0.4f}, rng);

    // 5) 3D Skeletal Animation + LBS Skinning section: 20 articulated Shadow Hunters
    const umbra::assets::GltfModel hunter_3d =
        umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    const std::size_t verts_per_char = hunter_3d.total_vertex_count();
    const std::size_t tris_per_char = hunter_3d.total_triangle_count();
    std::size_t max_prim_verts = 0u;
    for (const auto& prim : hunter_3d.primitives) {
        max_prim_verts = std::max(max_prim_verts, prim.vertices.size());
    }

    std::vector<umbra::art::EvaluatedPose> poses(kSkinnedCharCount);
    std::vector<float> char_times(kSkinnedCharCount, 0.0f);
    for (std::uint32_t c = 0; c < kSkinnedCharCount; ++c) {
        umbra::art::SkinnedAnimator::evaluate_bind_pose(hunter_3d, poses[c]);
        char_times[c] = static_cast<float>(c) * 0.037f;
    }
    std::vector<umbra::math::Vec3> skinned_pos_buf(max_prim_verts);
    std::vector<umbra::math::Vec3> skinned_nrm_buf(max_prim_verts);

    auto transforms = registry.storage<umbra::core::Transform2D>().data();
    auto velocities = registry.storage<Velocity2D>().data();
    auto combats = registry.storage<CombatState>().data();

    umbra::profiler::FrameStats total_stats;
    umbra::profiler::FrameStats ecs_stats;
    umbra::profiler::FrameStats spatial_stats;
    umbra::profiler::FrameStats arena_stats;
    umbra::profiler::FrameStats gameplay_total_stats;
    umbra::profiler::FrameStats enemy_ai_stats;
    umbra::profiler::FrameStats combat_tick_stats;
    umbra::profiler::FrameStats sparks_stats;
    umbra::profiler::FrameStats anim3d_total_stats;
    umbra::profiler::FrameStats anim3d_pose_stats;
    umbra::profiler::FrameStats anim3d_skin_stats;

    std::array<std::uint32_t, 256u> query_scratch{};
    volatile std::uint64_t sink = 0;

    constexpr float dt = umbra::core::kFixedDtF;
    const std::uint32_t total_frames = kWarmupFrames + kMeasuredFrames;

    for (std::uint32_t frame = 0; frame < total_frames; ++frame) {
        const bool measure = frame >= kWarmupFrames;
        if (frame == kWarmupFrames) {
            prof.reset();
        }

        // ==================== CORE ENGINE MACROBENCHMARK ====================
        const auto frame_t0 = Clock::now();
        {
            UMBRA_PROFILE_SCOPE("BenchFrame_Core");

            const auto ecs_t0 = Clock::now();
            {
                UMBRA_PROFILE_SCOPE("ECS_100k_ParallelFor");
                jobs.parallel_for(kEntityCount, 4096u, [&](std::uint32_t begin, std::uint32_t end) {
                    for (std::uint32_t i = begin; i < end; ++i) {
                        auto& tf = transforms[i];
                        auto& vel = velocities[i];
                        tf.pos.x += vel.vx * dt;
                        tf.pos.y += vel.vy * dt;
                        if (tf.pos.x > 120.0f || tf.pos.x < -120.0f) {
                            vel.vx = -vel.vx;
                            tf.facing = -tf.facing;
                        }
                        if (tf.pos.y > 60.0f || tf.pos.y < -60.0f) {
                            vel.vy = -vel.vy;
                        }
                        if (i < kDynamicBodyCount) {
                            dynamic_bodies[i] = {
                                tf.pos.x - 0.35f,
                                tf.pos.y - 0.55f,
                                tf.pos.x + 0.35f,
                                tf.pos.y + 0.55f
                            };
                        }
                    }
                });
            }
            {
                UMBRA_PROFILE_SCOPE("ECS_100k_RegistryEach");
                registry.each<CombatState>([](umbra::ecs::Entity, CombatState& cs) noexcept {
                    if (cs.iframe_ticks > 0u) {
                        --cs.iframe_ticks;
                    }
                    if (cs.attack_cd > 0u) {
                        --cs.attack_cd;
                    }
                    cs.stamina = cs.stamina < 100.0f ? (cs.stamina + 0.05f) : 100.0f;
                });
            }
            const auto ecs_t1 = Clock::now();

            const auto spatial_t0 = Clock::now();
            std::uint64_t hit_accum = 0;
            {
                UMBRA_PROFILE_SCOPE("SpatialHash_10k_Build");
                grid.clear_and_build(dynamic_bodies);
            }
            {
                UMBRA_PROFILE_SCOPE("SpatialHash_1k_Queries");
                for (std::uint32_t q = 0; q < kSpatialQueryCount; ++q) {
                    hit_accum += grid.query_aabb(queries[q], query_scratch);
                }
            }
            sink = sink + hit_accum;
            const auto spatial_t1 = Clock::now();

            const auto arena_t0 = Clock::now();
            {
                UMBRA_PROFILE_SCOPE("FrameArena_10k_Allocs");
                float checksum = 0.0f;
                for (std::uint32_t i = 0; i < kArenaStructCount; ++i) {
                    auto* pkt = static_cast<TransientPacket*>(
                        arena.alloc(sizeof(TransientPacket), alignof(TransientPacket)));
                    pkt->x = transforms[i].pos.x;
                    pkt->y = transforms[i].pos.y;
                    pkt->z = transforms[i].z_layer;
                    pkt->flags = static_cast<uint32_t>(combats[i].iframe_ticks);
                    checksum += pkt->x;
                }
                sink = sink + static_cast<std::uint64_t>(checksum != 0.0f);
                arena.reset();
            }
            const auto arena_t1 = Clock::now();

            if (measure) {
                ecs_stats.record_ms(std::chrono::duration<double, std::milli>(ecs_t1 - ecs_t0).count());
                spatial_stats.record_ms(std::chrono::duration<double, std::milli>(spatial_t1 - spatial_t0).count());
                arena_stats.record_ms(std::chrono::duration<double, std::milli>(arena_t1 - arena_t0).count());
            }
        }
        const auto frame_t1 = Clock::now();

        // ================= MASSIVE COMBAT & GAMEPLAY BENCHMARK ================
        const auto gp_t0 = Clock::now();
        {
            UMBRA_PROFILE_SCOPE("BenchFrame_CombatGameplay");
            const umbra::math::Vec2 target_pos{
                std::sin(static_cast<float>(frame) * 0.05f) * 6.0f,
                0.75f
            };

            const auto ai_t0 = Clock::now();
            std::uint64_t attacks_triggered = 0;
            {
                UMBRA_PROFILE_SCOPE("Gameplay_1k_EnemyAI");
                for (std::uint32_t i = 0; i < kEnemyBenchCount; ++i) {
                    auto& ai = enemy_ais[i];
                    auto& st = enemy_states[i];
                    const auto& hb = enemy_hurtboxes[i];
                    const auto out = umbra::gameplay::update_enemy_ai(
                        ai, st, hb.alive(), hb.hitstun_ticks > 0u, target_pos);
                    st.pos.x += out.move_x * ai.move_speed * dt;
                    st.facing = out.desired_facing >= 0.0f ? int8_t{1} : int8_t{-1};
                    if (out.trigger_attack) {
                        const auto move_id = (ai.archetype == umbra::gameplay::EnemyArchetype::ArmoredWarden)
                                                 ? umbra::combat::AttackMoveId::WardenSlam
                                                 : umbra::combat::AttackMoveId::StalkerLunge;
                        combat_sys.start_attack(enemy_combats[i], move_id);
                        ++attacks_triggered;
                    }
                }
            }
            const auto ai_t1 = Clock::now();

            const auto cb_t0 = Clock::now();
            std::uint64_t active_hitboxes = 0;
            {
                UMBRA_PROFILE_SCOPE("Gameplay_1k_CombatTick");
                for (std::uint32_t i = 0; i < kEnemyBenchCount; ++i) {
                    combat_sys.tick_combat(enemy_combats[i], enemy_hurtboxes[i], dt);
                    if (enemy_combats[i].active_hitbox()) {
                        const auto box = combat_sys.compute_active_hitbox(enemy_combats[i], enemy_states[i]);
                        active_hitboxes += static_cast<std::uint64_t>(box.max_x > box.min_x);
                    }
                }
            }
            const auto cb_t1 = Clock::now();

            const auto sp_t0 = Clock::now();
            {
                UMBRA_PROFILE_SCOPE("Gameplay_512_Sparks");
                if (sparks.active_count() < kSparkCapacity) {
                    const std::uint32_t refill = kSparkCapacity - sparks.active_count();
                    sparks.emit_burst(
                        {target_pos.x, 1.15f},
                        {0.0f, 1.0f},
                        refill,
                        {3.4f, 1.3f, 0.35f},
                        rng);
                }
                sparks.update(dt, -24.0f, 0.0f);
            }
            const auto sp_t1 = Clock::now();

            sink = sink + attacks_triggered + active_hitboxes + sparks.active_count();

            if (measure) {
                enemy_ai_stats.record_ms(std::chrono::duration<double, std::milli>(ai_t1 - ai_t0).count());
                combat_tick_stats.record_ms(std::chrono::duration<double, std::milli>(cb_t1 - cb_t0).count());
                sparks_stats.record_ms(std::chrono::duration<double, std::milli>(sp_t1 - sp_t0).count());
            }
        }
        const auto gp_t1 = Clock::now();

        // ============= 3D SKELETAL ANIMATION + LBS SKINNING BENCHMARK =========
        const auto a3d_t0 = Clock::now();
        {
            UMBRA_PROFILE_SCOPE("BenchFrame_3DSkinning");

            const auto pose_t0 = Clock::now();
            {
                UMBRA_PROFILE_SCOPE("Anim3D_20Chars_EvaluateClip");
                for (std::uint32_t c = 0; c < kSkinnedCharCount; ++c) {
                    char_times[c] += dt;
                    const uint32_t clip_id = (c & 1u);
                    umbra::art::SkinnedAnimator::evaluate_clip(hunter_3d, clip_id, char_times[c], true, poses[c]);
                }
            }
            const auto pose_t1 = Clock::now();

            const auto skin_t0 = Clock::now();
            float skin_checksum = 0.0f;
            {
                UMBRA_PROFILE_SCOPE("Anim3D_20Chars_SkinLBS");
                for (std::uint32_t c = 0; c < kSkinnedCharCount; ++c) {
                    const std::span<const umbra::math::Mat4> palette = poses[c].bone_palette;
                    for (const auto& prim : hunter_3d.primitives) {
                        const std::size_t n = prim.vertices.size();
                        umbra::art::skin_vertices_lbs(
                            prim,
                            palette,
                            std::span<umbra::math::Vec3>(skinned_pos_buf.data(), n),
                            std::span<umbra::math::Vec3>(skinned_nrm_buf.data(), n));
                        skin_checksum += skinned_pos_buf[0].x + skinned_nrm_buf[n - 1u].z;
                    }
                }
            }
            const auto skin_t1 = Clock::now();
            sink = sink + static_cast<std::uint64_t>(skin_checksum != 0.0f);

            if (measure) {
                anim3d_pose_stats.record_ms(std::chrono::duration<double, std::milli>(pose_t1 - pose_t0).count());
                anim3d_skin_stats.record_ms(std::chrono::duration<double, std::milli>(skin_t1 - skin_t0).count());
            }
        }
        const auto a3d_t1 = Clock::now();

        if (measure) {
            total_stats.record_ms(std::chrono::duration<double, std::milli>(frame_t1 - frame_t0).count());
            gameplay_total_stats.record_ms(std::chrono::duration<double, std::milli>(gp_t1 - gp_t0).count());
            anim3d_total_stats.record_ms(std::chrono::duration<double, std::milli>(a3d_t1 - a3d_t0).count());
        }
    }

    const std::string trace_path = "umbra_trace.json";
    const bool trace_ok = prof.export_chrome_trace(trace_path);

    const auto print_row = [](const char* label, const umbra::profiler::FrameStats& st) {
        std::cout << std::left << std::setw(32) << label
                  << " | P50=" << std::fixed << std::setprecision(3) << std::setw(7) << st.p50() << " ms"
                  << " | P95=" << std::setw(7) << st.p95() << " ms"
                  << " | P99=" << std::setw(7) << st.p99() << " ms"
                  << " | Max=" << std::setw(7) << st.max_ms() << " ms\n";
    };

    std::cout << "========================================================================================\n";
    std::cout << "Umbra25D Macrobenchmark (Workers=" << jobs.worker_count()
              << ", Warmup=" << kWarmupFrames << ", Measured=" << kMeasuredFrames << ")\n";
    std::cout << "  Core     : " << kEntityCount << " ECS + " << kDynamicBodyCount
              << " SpatialHash (" << kSpatialQueryCount << " Q) + " << kArenaStructCount << " FrameArena\n";
    std::cout << "  Gameplay : " << kEnemyBenchCount << " Enemies (AI + CombatTick) + "
              << kSparkCapacity << " Bouncing HDR Sparks\n";
    std::cout << "  3D Anim  : " << kSkinnedCharCount << " Skinned Characters ("
              << (kSkinnedCharCount * verts_per_char) << " verts / "
              << (kSkinnedCharCount * tris_per_char) << " tris per frame)\n";
    std::cout << "----------------------------------------------------------------------------------------\n";
    print_row("Core Total Frame", total_stats);
    print_row("  ECS 100k (Jobs+Each)", ecs_stats);
    print_row("  SpatialHash (10k+1kQ)", spatial_stats);
    print_row("  FrameArena (10k+reset)", arena_stats);
    std::cout << "----------------------------------------------------------------------------------------\n";
    print_row("Combat & Gameplay Total", gameplay_total_stats);
    print_row("  EnemyAI (1,000 actors)", enemy_ai_stats);
    print_row("  CombatTick (1,000 actors)", combat_tick_stats);
    print_row("  SparkPool (512 bouncing)", sparks_stats);
    std::cout << "----------------------------------------------------------------------------------------\n";
    print_row("3D Anim + LBS Skinning Total", anim3d_total_stats);
    print_row("  EvaluateClip (20 chars)", anim3d_pose_stats);
    print_row("  SkinVerticesLBS (20 chars)", anim3d_skin_stats);
    std::cout << "----------------------------------------------------------------------------------------\n";
    std::cout << "FrameArena Peak : " << arena.peak_bytes() << " bytes\n";
    std::cout << "Chrome Trace    : " << trace_path << " (" << prof.event_count()
              << " events, ok=" << (trace_ok ? "true" : "false") << ")\n";
    const bool within_budget = total_stats.p99() <= kP99BudgetMs;
    std::cout << "Core P99 Budget : " << std::fixed << std::setprecision(3)
              << total_stats.p99() << " ms <= " << kP99BudgetMs << " ms -> "
              << (within_budget ? "PASS" : "EXCEEDED") << "\n";
    std::cout << "========================================================================================\n";

    return trace_ok ? 0 : 1;
}
