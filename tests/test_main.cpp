#include "umbra/art/Art25D.hpp"
#include "umbra/art/Baker3Dto25D.hpp"
#include "umbra/art/Flipbook.hpp"
#include "umbra/art/FlipbookConverter.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/assets/GltfModel.hpp"
#include "umbra/assets/PngCodec.hpp"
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
#include "umbra/jobs/JobSystem.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/mem/Allocators.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/profiler/Profiler.hpp"
#include "umbra/rhi/HudRenderer.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/scene/SceneSerializer.hpp"
#include "umbra/scene/TiledLoader.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/scripting/ScriptHost.hpp"
#include "umbra/ui/BitmapFont.hpp"
#include "umbra/ui/Localization.hpp"
#include "umbra/ui/UiSystem.hpp"
#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
#include "umbra/editor/EditorDocument.hpp"
#include "umbra/editor/EditorOverlay.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

void report_failure(const char* file, int line, const char* expr) {
    ++g_failures;
    std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << '\n';
}

#define UMBRA_CHECK(expr)                                \
    do {                                                 \
        ++g_checks;                                      \
        if (!(expr)) {                                   \
            report_failure(__FILE__, __LINE__, #expr);   \
        }                                                \
    } while (false)

#define UMBRA_CHECK_NEAR(a, b, eps)                                               \
    do {                                                                          \
        ++g_checks;                                                               \
        const double _va = static_cast<double>(a);                                \
        const double _vb = static_cast<double>(b);                                \
        if (std::abs(_va - _vb) > static_cast<double>(eps)) {                     \
            report_failure(__FILE__, __LINE__, #a " ~= " #b);                     \
            std::cerr << "       got " << _va << " vs expected " << _vb << '\n';  \
        }                                                                         \
    } while (false)

struct TestPod {
    int32_t a = 0;
    float b = 0.0f;
    uint64_t c = 0;
};

struct LifeTracked {
    static inline int alive_instances = 0;
    int value = 0;
    explicit LifeTracked(int v = 0) noexcept : value(v) { ++alive_instances; }
    ~LifeTracked() noexcept { --alive_instances; }
};

void test_allocators() {
    using namespace umbra::mem;

    // FrameArena
    FrameArena arena(4096u);
    UMBRA_CHECK(arena.capacity_bytes() >= 4096u);
    UMBRA_CHECK(arena.used_bytes() == 0u);
    UMBRA_CHECK(arena.peak_bytes() == 0u);

    void* p0 = arena.alloc(17u, 64u);
    UMBRA_CHECK(p0 != nullptr);
    UMBRA_CHECK((reinterpret_cast<std::uintptr_t>(p0) % 64u) == 0u);

    void* p1 = arena.alloc(32u, 16u);
    UMBRA_CHECK(p1 != nullptr);
    UMBRA_CHECK((reinterpret_cast<std::uintptr_t>(p1) % 16u) == 0u);

    auto* arr = arena.alloc_array<TestPod>(16u);
    UMBRA_CHECK(arr != nullptr);
    for (std::size_t i = 0; i < 16u; ++i) {
        UMBRA_CHECK(arr[i].a == 0 && arr[i].c == 0u);
        arr[i].a = static_cast<int32_t>(i);
    }

    const std::size_t used_before = arena.used_bytes();
    UMBRA_CHECK(used_before > 0u);
    UMBRA_CHECK(arena.peak_bytes() == used_before);

    // Overflow returns nullptr without corrupting offset
    UMBRA_CHECK(arena.alloc(arena.capacity_bytes() + 64u, 64u) == nullptr);
    UMBRA_CHECK(arena.used_bytes() == used_before);

    arena.reset();
    UMBRA_CHECK(arena.used_bytes() == 0u);
    UMBRA_CHECK(arena.peak_bytes() == used_before);

    const std::size_t buf0 = arena.active_buffer_index();
    arena.swap_buffers();
    UMBRA_CHECK(arena.active_buffer_index() != buf0);
    UMBRA_CHECK(arena.used_bytes() == 0u);

    // Move semantics
    FrameArena moved(std::move(arena));
    UMBRA_CHECK(moved.capacity_bytes() >= 4096u);
    UMBRA_CHECK(moved.alloc(64u, 64u) != nullptr);

    // PoolAllocator
    LifeTracked::alive_instances = 0;
    {
        PoolAllocator<LifeTracked> pool(8u);
        UMBRA_CHECK(pool.capacity() == 8u);
        UMBRA_CHECK(pool.active_count() == 0u);

        std::array<LifeTracked*, 8u> ptrs{};
        for (std::size_t i = 0; i < 8u; ++i) {
            ptrs[i] = pool.allocate(static_cast<int>(i * 10));
            UMBRA_CHECK(ptrs[i] != nullptr);
            UMBRA_CHECK(pool.owns(ptrs[i]));
            UMBRA_CHECK(ptrs[i]->value == static_cast<int>(i * 10));
        }
        UMBRA_CHECK(pool.active_count() == 8u);
        UMBRA_CHECK(LifeTracked::alive_instances == 8);
        UMBRA_CHECK(pool.allocate(999) == nullptr);

        pool.deallocate(ptrs[3]);
        pool.deallocate(ptrs[6]);
        UMBRA_CHECK(pool.active_count() == 6u);
        UMBRA_CHECK(LifeTracked::alive_instances == 6);

        LifeTracked* reused = pool.allocate(42);
        UMBRA_CHECK(reused == ptrs[6]);
        UMBRA_CHECK(reused->value == 42);
        ptrs[6] = reused;
        ptrs[3] = pool.allocate(77);
        UMBRA_CHECK(ptrs[3] != nullptr && ptrs[3]->value == 77);

        for (LifeTracked* p : ptrs) {
            pool.deallocate(p);
        }
        UMBRA_CHECK(pool.active_count() == 0u);
        UMBRA_CHECK(LifeTracked::alive_instances == 0);
    }
}

void test_job_system() {
    using namespace umbra::jobs;

    JobSystem js(4u);
    UMBRA_CHECK(js.worker_count() == 4u);

    // dispatch + JobCounter + wait
    JobCounter counter{};
    std::atomic<int32_t> acc{0};
    for (int i = 1; i <= 100; ++i) {
        js.dispatch([&acc, i]() { acc.fetch_add(i, std::memory_order_relaxed); }, &counter);
    }
    js.wait(counter);
    UMBRA_CHECK(counter.load() == 0);
    UMBRA_CHECK(acc.load() == 5050);

    // parallel_for over 10,000 items
    constexpr std::uint32_t kCount = 10000u;
    std::vector<std::uint32_t> values(kCount, 0u);
    js.parallel_for(kCount, 256u, [&values](std::uint32_t begin, std::uint32_t end) {
        for (std::uint32_t i = begin; i < end; ++i) {
            values[i] = i * 3u + 1u;
        }
    });

    bool all_ok = true;
    for (std::uint32_t i = 0; i < kCount; ++i) {
        if (values[i] != i * 3u + 1u) {
            all_ok = false;
            break;
        }
    }
    UMBRA_CHECK(all_ok);

    // Edge cases: count = 0 and small count
    int small_hits = 0;
    js.parallel_for(0u, 64u, [&small_hits](std::uint32_t, std::uint32_t) { ++small_hits; });
    UMBRA_CHECK(small_hits == 0);
    js.parallel_for(8u, 64u, [&small_hits](std::uint32_t b, std::uint32_t e) {
        small_hits += static_cast<int>(e - b);
    });
    UMBRA_CHECK(small_hits == 8);
}

struct CompPos {
    float x = 0.0f;
    float y = 0.0f;
};

struct CompVel {
    float vx = 0.0f;
    float vy = 0.0f;
};

struct CompTag {
    uint32_t kind = 0;
};

void test_ecs() {
    using namespace umbra::ecs;

    Registry reg;
    const Entity e0 = reg.create();
    const Entity e1 = reg.create();
    const Entity e2 = reg.create();
    UMBRA_CHECK(reg.alive(e0) && reg.alive(e1) && reg.alive(e2));
    UMBRA_CHECK(reg.alive_count() == 3u);
    UMBRA_CHECK(entity_gen(e0) == 0u);

    reg.emplace<CompPos>(e0, 1.0f, 2.0f);
    reg.emplace<CompVel>(e0, 10.0f, 20.0f);
    reg.emplace<CompPos>(e1, 3.0f, 4.0f);
    reg.emplace<CompVel>(e1, 30.0f, 40.0f);
    reg.emplace<CompPos>(e2, 5.0f, 6.0f);
    reg.emplace<CompTag>(e2, 99u);

    // Swap-and-pop removal on e0 preserves e1 and e2
    reg.remove<CompPos>(e0);
    UMBRA_CHECK(!reg.has<CompPos>(e0));
    UMBRA_CHECK(reg.has<CompPos>(e1) && reg.get<CompPos>(e1).x == 3.0f);
    UMBRA_CHECK(reg.has<CompPos>(e2) && reg.get<CompPos>(e2).x == 5.0f);
    UMBRA_CHECK(reg.storage<CompPos>().size() == 2u);

    // Destroy + generation bump + ID recycle
    const uint32_t old_id = entity_id(e0);
    reg.destroy(e0);
    UMBRA_CHECK(!reg.alive(e0));
    UMBRA_CHECK(!reg.has<CompVel>(e0));
    UMBRA_CHECK(reg.alive_count() == 2u);

    const Entity e0_new = reg.create();
    UMBRA_CHECK(entity_id(e0_new) == old_id);
    UMBRA_CHECK(entity_gen(e0_new) == 1u);
    UMBRA_CHECK(e0_new != e0);
    UMBRA_CHECK(reg.alive(e0_new));
    UMBRA_CHECK(!reg.alive(e0));

    // Re-add components to e0_new and test multi-component each
    reg.emplace<CompPos>(e0_new, 7.0f, 8.0f);
    reg.emplace<CompVel>(e0_new, 1.0f, -1.0f);

    std::size_t visited_both = 0;
    reg.each<CompPos, CompVel>([&visited_both](Entity, CompPos& p, const CompVel& v) {
        p.x += v.vx;
        p.y += v.vy;
        ++visited_both;
    });
    UMBRA_CHECK(visited_both == 2u);
    UMBRA_CHECK_NEAR(reg.get<CompPos>(e1).x, 33.0f, 1e-5f);
    UMBRA_CHECK_NEAR(reg.get<CompPos>(e0_new).x, 8.0f, 1e-5f);
    UMBRA_CHECK_NEAR(reg.get<CompPos>(e2).x, 5.0f, 1e-5f); // no CompVel

    // Single-component each
    float sum_x = 0.0f;
    reg.each<CompPos>([&sum_x](Entity, const CompPos& p) { sum_x += p.x; });
    UMBRA_CHECK_NEAR(sum_x, 33.0f + 8.0f + 5.0f, 1e-5f);
}

void test_clock_and_rng() {
    using namespace umbra::core;

    FixedClock clock(kFixedDt, 4u);
    UMBRA_CHECK_NEAR(clock.fixed_dt(), 1.0 / 120.0, 1e-12);

    std::uint32_t steps = clock.advance(1.0 / 60.0, [](double dt) {
        UMBRA_CHECK_NEAR(dt, kFixedDt, 1e-12);
    });
    UMBRA_CHECK(steps == 2u);
    UMBRA_CHECK(clock.tick_count() == 2u);

    // Spiral-of-death clamping (1.0s frame clamped to max_substeps = 4)
    std::uint32_t big_steps = clock.advance(1.0, [](double) {});
    UMBRA_CHECK(big_steps == 4u);
    UMBRA_CHECK(clock.tick_count() == 6u);

    clock.reset();
    clock.accumulate(0.5 * kFixedDt);
    UMBRA_CHECK(!clock.step());
    UMBRA_CHECK_NEAR(clock.alpha(), 0.5, 1e-9);

    // Pcg32 determinism
    Pcg32 rng_a(123456789ull, 42ull);
    Pcg32 rng_b(123456789ull, 42ull);
    Pcg32 rng_c(987654321ull, 42ull);
    bool diff_seen = false;
    for (int i = 0; i < 64; ++i) {
        const uint32_t a = rng_a.next_u32();
        const uint32_t b = rng_b.next_u32();
        const uint32_t c = rng_c.next_u32();
        UMBRA_CHECK(a == b);
        if (a != c) {
            diff_seen = true;
        }
        const float f = rng_a.next_float();
        UMBRA_CHECK(f >= 0.0f && f < 1.0f);
        const float r = rng_b.range(-5.0f, 5.0f);
        UMBRA_CHECK(r >= -5.0f && r <= 5.0f);
    }
    UMBRA_CHECK(diff_seen);

    // Transform interpolation
    const Transform2D curr{{10.0f, 20.0f}, 2.0f, -1.0f};
    const PrevTransform2D prev{{0.0f, 10.0f}, 0.0f, 1.0f};
    const Transform2D mid = interpolate_transform(prev, curr, 0.25f);
    UMBRA_CHECK_NEAR(mid.pos.x, 2.5f, 1e-5f);
    UMBRA_CHECK_NEAR(mid.pos.y, 12.5f, 1e-5f);
    UMBRA_CHECK_NEAR(mid.z_layer, 0.5f, 1e-5f);
    UMBRA_CHECK_NEAR(mid.facing, -1.0f, 1e-5f);
}

void test_physics_sotn() {
    using namespace umbra::physics;
    using namespace umbra::math;

    constexpr float dt = umbra::core::kFixedDtF;

    // 1) swept_aabb_2d
    {
        const Aabb2D box = Aabb2D::from_center_extents({0.0f, 0.0f}, {0.5f, 0.5f});
        const Aabb2D wall{1.5f, -1.0f, 2.5f, 1.0f};
        const SweptHit2D hit = swept_aabb_2d(box, {2.0f, 0.0f}, wall);
        UMBRA_CHECK(hit.hit);
        UMBRA_CHECK_NEAR(hit.toi, 0.5f, 1e-4f);
        UMBRA_CHECK_NEAR(hit.normal.x, -1.0f, 1e-4f);
        UMBRA_CHECK_NEAR(hit.normal.y, 0.0f, 1e-4f);

        const SweptHit2D miss = swept_aabb_2d(box, {0.5f, 0.0f}, wall);
        UMBRA_CHECK(!miss.hit);

        const Aabb2D floor{-2.0f, -2.0f, 2.0f, -1.0f};
        const SweptHit2D fall_hit = swept_aabb_2d(box, {0.0f, -1.0f}, floor);
        UMBRA_CHECK(fall_hit.hit);
        UMBRA_CHECK_NEAR(fall_hit.toi, 0.5f, 1e-4f);
        UMBRA_CHECK_NEAR(fall_hit.normal.y, 1.0f, 1e-4f);
    }

    // 2) SpatialHashGrid zero-alloc query vs brute force
    {
        umbra::core::Pcg32 rng(0xC0FFEEull, 7ull);
        std::vector<Aabb2D> bodies;
        bodies.reserve(512u);
        for (int i = 0; i < 512; ++i) {
            const float cx = rng.range(-25.0f, 25.0f);
            const float cy = rng.range(-25.0f, 25.0f);
            const float hx = rng.range(0.3f, 2.4f); // spans multiple cells
            const float hy = rng.range(0.3f, 2.4f);
            bodies.push_back(Aabb2D::from_center_extents({cx, cy}, {hx, hy}));
        }

        SpatialHashGrid grid(2.0f, 1024u, 512u);
        grid.clear_and_build(bodies);
        UMBRA_CHECK(grid.body_count() == 512u);

        std::array<uint32_t, 512u> out_buf{};
        for (int q = 0; q < 20; ++q) {
            const Aabb2D qbox = Aabb2D::from_center_extents(
                {rng.range(-20.0f, 20.0f), rng.range(-20.0f, 20.0f)},
                {rng.range(1.0f, 4.0f), rng.range(1.0f, 4.0f)});

            const std::size_t n = grid.query_aabb(qbox, out_buf);
            std::vector<uint32_t> grid_res(out_buf.begin(), out_buf.begin() + static_cast<std::ptrdiff_t>(n));
            std::sort(grid_res.begin(), grid_res.end());

            // Check no duplicates
            UMBRA_CHECK(std::adjacent_find(grid_res.begin(), grid_res.end()) == grid_res.end());

            std::vector<uint32_t> expected;
            for (uint32_t i = 0; i < bodies.size(); ++i) {
                if (bodies[i].overlaps(qbox)) {
                    expected.push_back(i);
                }
            }
            UMBRA_CHECK(grid_res == expected);
        }
    }

    const SoTNTuning tuning{};

    // 3) Asymmetric gravity + variable jump cut
    {
        PhysicsWorld2D world;
        world.add_box({-20.0f, -2.0f, 20.0f, 0.0f}, false);
        world.rebuild_broadphase();

        auto simulate_jump = [&](bool release_early) {
            CharacterState2D st{};
            st.pos = {0.0f, st.half_extents.y + 0.02f};
            CharacterInput idle{};
            for (int i = 0; i < 10; ++i) {
                world.step_character(st, idle, tuning, dt);
            }
            UMBRA_CHECK(st.grounded);

            float max_y = st.pos.y;
            float max_up_dv = 0.0f;
            float max_down_dv = 0.0f;
            for (int tick = 0; tick < 160; ++tick) {
                CharacterInput in{};
                in.jump_pressed = (tick == 0);
                in.jump_held = release_early ? (tick < 6) : (tick < 60);
                in.jump_released = release_early && (tick == 6);
                const float prev_vy = st.vel.y;
                world.step_character(st, in, tuning, dt);
                const float dv = (st.vel.y - prev_vy) / dt;
                if (!st.grounded && tick > 1) {
                    if (prev_vy > tuning.apex_vel_threshold && st.vel.y > tuning.apex_vel_threshold && !in.jump_released) {
                        max_up_dv = std::min(max_up_dv, dv);
                    }
                    if (prev_vy < -tuning.apex_vel_threshold && st.vel.y > tuning.terminal_vel + 0.5f) {
                        max_down_dv = std::min(max_down_dv, dv);
                    }
                }
                max_y = std::max(max_y, st.pos.y);
            }
            if (!release_early) {
                // Falling gravity magnitude > rising gravity magnitude
                UMBRA_CHECK(std::abs(max_down_dv) > std::abs(max_up_dv) + 5.0f);
            }
            return max_y;
        };

        const float full_jump_h = simulate_jump(false);
        const float short_hop_h = simulate_jump(true);
        UMBRA_CHECK(full_jump_h > short_hop_h + 0.5f);
    }

    // 4) Coyote time
    {
        PhysicsWorld2D world;
        world.add_box({-5.0f, -1.0f, 0.0f, 0.0f}, false);
        world.rebuild_broadphase();

        CharacterState2D st{};
        st.pos = {-0.5f, st.half_extents.y + 0.01f};
        for (int i = 0; i < 6; ++i) {
            world.step_character(st, {}, tuning, dt);
        }
        UMBRA_CHECK(st.grounded);

        // Run off the ledge until airborne
        int airborne_ticks = 0;
        for (int i = 0; i < 60; ++i) {
            CharacterInput run{};
            run.move_x = 1.0f;
            world.step_character(st, run, tuning, dt);
            if (!st.grounded) {
                ++airborne_ticks;
                if (airborne_ticks == 3) {
                    UMBRA_CHECK(st.coyote_timer > 0u);
                    CharacterInput jump{};
                    jump.move_x = 1.0f;
                    jump.jump_pressed = true;
                    jump.jump_held = true;
                    world.step_character(st, jump, tuning, dt);
                    UMBRA_CHECK(st.vel.y > 10.0f);
                    break;
                }
            }
        }
        UMBRA_CHECK(airborne_ticks == 3);
    }

    // 5) Jump buffer
    {
        PhysicsWorld2D world;
        world.add_box({-5.0f, -1.0f, 5.0f, 0.0f}, false);
        world.rebuild_broadphase();

        CharacterState2D st{};
        st.pos = {0.0f, st.half_extents.y + 0.30f};
        st.vel = {0.0f, -5.0f};
        st.grounded = false;

        // Press jump mid-air right before touching ground
        bool buffered_jump_triggered = false;
        for (int i = 0; i < 30; ++i) {
            CharacterInput in{};
            in.jump_pressed = (i == 0);
            in.jump_held = true;
            world.step_character(st, in, tuning, dt);
            if (st.vel.y > 10.0f) {
                buffered_jump_triggered = true;
                break;
            }
        }
        UMBRA_CHECK(buffered_jump_triggered);
    }

    // 6) Backdash + i-frames + hitstop
    {
        PhysicsWorld2D world;
        world.add_box({-20.0f, -1.0f, 20.0f, 0.0f}, false);
        world.rebuild_broadphase();

        CharacterState2D st{};
        st.pos = {0.0f, st.half_extents.y + 0.01f};
        st.facing = 1;
        for (int i = 0; i < 5; ++i) {
            world.step_character(st, {}, tuning, dt);
        }

        CharacterInput dash{};
        dash.backdash_pressed = true;
        const float start_x = st.pos.x;
        world.step_character(st, dash, tuning, dt);
        UMBRA_CHECK(st.is_backdashing());
        UMBRA_CHECK(st.is_invulnerable());
        UMBRA_CHECK(st.vel.x < -5.0f); // moved opposite to facing=+1

        for (int i = 0; i < 6; ++i) {
            world.step_character(st, {}, tuning, dt);
        }
        UMBRA_CHECK(st.pos.x < start_x - 0.3f);

        // Hitstop freezes position
        world.trigger_hitstop(st, 5u);
        const Vec2 frozen_pos = st.pos;
        for (int i = 0; i < 4; ++i) {
            CharacterInput move{};
            move.move_x = 1.0f;
            world.step_character(st, move, tuning, dt);
            UMBRA_CHECK_NEAR(st.pos.x, frozen_pos.x, 1e-6f);
            UMBRA_CHECK_NEAR(st.pos.y, frozen_pos.y, 1e-6f);
        }
    }

    // 7) One-way platform + drop-through
    {
        PhysicsWorld2D world;
        world.add_box({-10.0f, -3.0f, 10.0f, -2.0f}, false);
        world.add_box({-4.0f, 0.0f, 4.0f, 0.25f}, true);
        world.rebuild_broadphase();

        CharacterState2D st{};
        st.pos = {0.0f, 0.25f + st.half_extents.y + 0.05f};
        for (int i = 0; i < 15; ++i) {
            world.step_character(st, {}, tuning, dt);
        }
        UMBRA_CHECK(st.grounded);
        UMBRA_CHECK(st.pos.y > 0.25f);

        // Drop-through with down + jump
        CharacterInput drop{};
        drop.down_held = true;
        drop.jump_pressed = true;
        world.step_character(st, drop, tuning, dt);
        for (int i = 0; i < 40; ++i) {
            world.step_character(st, {}, tuning, dt);
        }
        UMBRA_CHECK(st.pos.y < 0.0f);
    }

    // 8) Slope walking
    {
        PhysicsWorld2D world;
        world.add_box({-10.0f, -1.0f, 0.0f, 0.0f}, false);
        world.add_slope({0.0f, 0.0f}, {4.0f, 2.0f});
        world.rebuild_broadphase();

        CharacterState2D st{};
        st.pos = {0.5f, 0.25f + st.half_extents.y + 0.05f};
        for (int i = 0; i < 10; ++i) {
            world.step_character(st, {}, tuning, dt);
        }
        const float y0 = st.pos.y;
        bool saw_slope = false;
        for (int i = 0; i < 45; ++i) {
            CharacterInput run{};
            run.move_x = 1.0f;
            world.step_character(st, run, tuning, dt);
            if (st.on_slope) {
                saw_slope = true;
            }
        }
        UMBRA_CHECK(saw_slope);
        UMBRA_CHECK(st.pos.y > y0 + 0.4f);
    }
}

void test_audio_2d() {
    using namespace umbra::audio;

    // 1) SPSC queue basic + capacity + wrap-around
    AudioCommandQueue<16> q;
    UMBRA_CHECK(q.empty());
    for (int i = 0; i < 16; ++i) {
        UMBRA_CHECK(q.push(AudioCmd::play_sfx(static_cast<float>(i), 0.0f)));
    }
    UMBRA_CHECK(!q.push(AudioCmd::stop_all()));
    UMBRA_CHECK(q.size_approx() == 16u);

    for (int i = 0; i < 16; ++i) {
        AudioCmd out{};
        UMBRA_CHECK(q.pop(out));
        UMBRA_CHECK_NEAR(out.x, static_cast<float>(i), 1e-5f);
    }
    UMBRA_CHECK(q.empty());

    // Multi-thread SPSC stress (1 producer, 1 consumer)
    AudioCommandQueue<256> mt_q;
    constexpr int kMsgCount = 4096;
    std::atomic<bool> consumer_ok{true};
    std::thread producer([&]() {
        for (int i = 0; i < kMsgCount; ++i) {
            const AudioCmd cmd = AudioCmd::play_sfx(static_cast<float>(i), 1.0f);
            while (!mt_q.push(cmd)) {
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&]() {
        for (int i = 0; i < kMsgCount; ++i) {
            AudioCmd cmd{};
            while (!mt_q.pop(cmd)) {
                std::this_thread::yield();
            }
            if (static_cast<int>(std::lround(cmd.x)) != i) {
                consumer_ok.store(false, std::memory_order_relaxed);
            }
        }
    });
    producer.join();
    consumer.join();
    UMBRA_CHECK(consumer_ok.load());

    // 2) Constant-power pan + distance attenuation
    const StereoGains center = PositionalMixer2D::compute_constant_power_pan(0.0f, 0.0f, 10.0f);
    UMBRA_CHECK_NEAR(center.left, center.right, 1e-4f);
    UMBRA_CHECK_NEAR(center.left * center.left + center.right * center.right, 1.0f, 1e-4f);

    const StereoGains left = PositionalMixer2D::compute_constant_power_pan(-8.0f, 0.0f, 10.0f);
    UMBRA_CHECK(left.left > left.right);
    UMBRA_CHECK_NEAR(left.left * left.left + left.right * left.right, 1.0f, 1e-4f);

    const StereoGains right = PositionalMixer2D::compute_constant_power_pan(8.0f, 0.0f, 10.0f);
    UMBRA_CHECK(right.right > right.left);
    UMBRA_CHECK_NEAR(right.left * right.left + right.right * right.right, 1.0f, 1e-4f);

    const float att0 = PositionalMixer2D::compute_distance_attenuation(1.0f, 2.0f, 20.0f);
    const float att1 = PositionalMixer2D::compute_distance_attenuation(6.0f, 2.0f, 20.0f);
    const float att2 = PositionalMixer2D::compute_distance_attenuation(25.0f, 2.0f, 20.0f);
    UMBRA_CHECK_NEAR(att0, 1.0f, 1e-5f);
    UMBRA_CHECK(att1 > 0.0f && att1 < 1.0f);
    UMBRA_CHECK_NEAR(att2, 0.0f, 1e-5f);

    // 3) PositionalMixer2D stereo rendering
    PositionalMixer2D mixer;
    std::array<float, 256> clip{};
    for (std::size_t i = 0; i < clip.size(); ++i) {
        clip[i] = std::sin(static_cast<float>(i) * 0.25f);
    }
    UMBRA_CHECK(mixer.register_pcm_clip(1u, clip));
    UMBRA_CHECK(mixer.submit(AudioCmd::set_listener(0.0f, 0.0f, 10.0f)));
    UMBRA_CHECK(mixer.submit(AudioCmd::play_sfx(-6.0f, 0.0f, 0.8f, 320.0f, 0.1f, SynthWaveform::Sawtooth)));
    UMBRA_CHECK(mixer.submit(AudioCmd::play_pcm(1u, -4.0f, 0.0f, 0.5f, 1.0f)));

    std::vector<float> stereo(2048u * 2u, 0.0f);
    mixer.mix_stereo(stereo, 48000u);

    double energy_l = 0.0;
    double energy_r = 0.0;
    bool all_finite = true;
    for (std::size_t i = 0; i < stereo.size(); i += 2u) {
        if (!std::isfinite(stereo[i]) || !std::isfinite(stereo[i + 1u])) {
            all_finite = false;
        }
        energy_l += static_cast<double>(stereo[i]) * stereo[i];
        energy_r += static_cast<double>(stereo[i + 1u]) * stereo[i + 1u];
    }
    UMBRA_CHECK(all_finite);
    UMBRA_CHECK(energy_l > 0.01);
    UMBRA_CHECK(energy_l > energy_r);
}

void test_art_25d() {
    using namespace umbra::art;

    const MultiLayerSprite25D hunter_idle = ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.2f, false);
    const MultiLayerSprite25D hunter_atk = ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.5f, true);
    const MultiLayerSprite25D pillar = ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);

    UMBRA_CHECK(hunter_idle.valid());
    UMBRA_CHECK(hunter_atk.valid());
    UMBRA_CHECK(pillar.valid());

    std::size_t opaque_count = 0;
    float max_emissive = 0.0f;
    for (std::size_t i = 0; i < hunter_atk.albedo_rgba.size(); ++i) {
        if (hunter_atk.albedo_rgba[i].w > 0.5f) {
            ++opaque_count;
            const float nlen = umbra::math::length(hunter_atk.normal_xyz[i]);
            UMBRA_CHECK_NEAR(nlen, 1.0f, 0.05f);
        }
        max_emissive = std::max(max_emissive, hunter_atk.emissive_rgb[i].x);
    }
    UMBRA_CHECK(opaque_count > 300u);
    UMBRA_CHECK(max_emissive > 0.5f);

    // SlashRibbonTrail
    SlashRibbonTrail trail;
    UMBRA_CHECK(trail.empty());
    trail.emit({0.0f, 0.0f}, {1.0f, 1.0f}, 0.2f);
    trail.emit({0.2f, 0.1f}, {1.5f, 0.8f}, 0.2f);
    trail.emit({0.4f, 0.0f}, {1.8f, 0.2f}, 0.2f);
    trail.emit({0.5f, -0.2f}, {1.6f, -0.5f}, 0.2f);
    UMBRA_CHECK(trail.count() == 4u);
    const auto smooth = trail.sample_catmull_rom(4u);
    UMBRA_CHECK(smooth.size() > 4u);

    trail.update(0.25f);
    UMBRA_CHECK(trail.empty());

    // AfterimagePool (exponential decay: alpha *= exp(-rate * dt), cutoff < 0.01)
    AfterimagePool ghosts;
    ghosts.set_decay_rate(5.0f);
    ghosts.spawn({1.0f, 2.0f}, 1.0f, 0.3f, false, {0.2f, 0.5f, 1.0f}, 0.8f);
    ghosts.spawn({0.5f, 2.0f}, 1.0f, 0.4f, true, {0.2f, 0.5f, 1.0f}, 0.05f);
    UMBRA_CHECK(ghosts.active_count() == 2u);
    ghosts.update(0.4f);
    UMBRA_CHECK(ghosts.active_count() == 1u);
    ghosts.update(0.6f);
    UMBRA_CHECK(ghosts.active_count() == 0u);
}

void test_scene_and_hot_reload() {
    using namespace umbra::scene;

    SceneDescriptor orig{};
    orig.name = "Crypt of Shadows";
    orig.player_spawn = {-3.5f, 1.25f};
    orig.tuning.gravity_up = -34.5f;
    orig.tuning.gravity_down = -54.0f;
    orig.tuning.jump_impulse = 14.25f;
    orig.tuning.coyote_ticks = 11u;
    orig.tuning.backdash_speed = 12.2f;
    orig.platforms = {
        {-10.0f, -2.0f, 10.0f, -1.0f, false},
        {-2.5f, 0.5f, 2.5f, 0.8f, true}
    };
    orig.lights = {
        {{-4.0f, 2.0f, 1.5f}, {1.0f, 0.6f, 0.2f}, 3.5f, 7.0f},
        {{4.0f, 2.2f, 1.5f}, {0.3f, 0.7f, 1.0f}, 3.0f, 6.5f}
    };

    const std::string text = serialize_scene_text(orig);
    const auto parsed = deserialize_scene_text(text);
    UMBRA_CHECK(parsed.has_value());
    if (parsed.has_value()) {
        UMBRA_CHECK(parsed->name == orig.name);
        UMBRA_CHECK_NEAR(parsed->player_spawn.x, orig.player_spawn.x, 1e-4f);
        UMBRA_CHECK_NEAR(parsed->player_spawn.y, orig.player_spawn.y, 1e-4f);
        UMBRA_CHECK_NEAR(parsed->tuning.gravity_up, orig.tuning.gravity_up, 1e-4f);
        UMBRA_CHECK_NEAR(parsed->tuning.gravity_down, orig.tuning.gravity_down, 1e-4f);
        UMBRA_CHECK_NEAR(parsed->tuning.jump_impulse, orig.tuning.jump_impulse, 1e-4f);
        UMBRA_CHECK(parsed->tuning.coyote_ticks == orig.tuning.coyote_ticks);
        UMBRA_CHECK(parsed->platforms.size() == 2u);
        UMBRA_CHECK(parsed->platforms[1].one_way);
        UMBRA_CHECK(parsed->lights.size() == 2u);
    }

    const std::filesystem::path tmp_path =
        std::filesystem::temp_directory_path() / "umbra25d_test_scene.uscene";
    UMBRA_CHECK(save_scene_file(tmp_path.string(), orig).has_value());

    const auto loaded = load_scene_file(tmp_path.string());
    UMBRA_CHECK(loaded.has_value());

    TuningHotReloader reloader(tmp_path);
    umbra::physics::SoTNTuning live_tuning = orig.tuning;
    const auto unchanged = reloader.poll(live_tuning);
    UMBRA_CHECK(unchanged.has_value() && !*unchanged);

    // Modify file and bump mtime so filesystem timestamp change is guaranteed
    SceneDescriptor modified = orig;
    modified.tuning.jump_impulse = 16.5f;
    modified.tuning.backdash_ticks = 28u;
    UMBRA_CHECK(save_scene_file(tmp_path.string(), modified).has_value());
    const auto cur_mtime = std::filesystem::last_write_time(tmp_path);
    std::filesystem::last_write_time(tmp_path, cur_mtime + std::chrono::seconds(2));

    const auto reloaded = reloader.poll(live_tuning);
    UMBRA_CHECK(reloaded.has_value() && *reloaded);
    UMBRA_CHECK(reloader.reload_count() == 1u);
    UMBRA_CHECK_NEAR(live_tuning.jump_impulse, 16.5f, 1e-4f);
    UMBRA_CHECK(live_tuning.backdash_ticks == 28u);

    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
}

void test_rhi_software_and_ppm() {
    using namespace umbra::rhi;
    using namespace umbra::art;

    auto backend = create_backend(BackendKind::Headless, 160u, 90u);
    UMBRA_CHECK(backend != nullptr);
    UMBRA_CHECK(backend->width() == 160u && backend->height() == 90u);

    const MultiLayerSprite25D hunter = ProceduralArtFactory::create_shadow_hunter_sprite(48u, 72u, 0.3f, true);
    RenderScene25D scene{};
    scene.camera_pos = {0.0f, 0.0f};
    scene.viewport_world_height = 8.0f;
    scene.time_sec = 0.5f;
    scene.platforms.push_back({{-6.0f, -3.0f, 6.0f, -2.0f}, false});
    scene.lights.push_back({{-2.0f, 1.0f, 1.5f}, {1.0f, 0.55f, 0.2f}, 3.5f, 6.0f});
    scene.sprites.push_back({
        &hunter,
        Material25D::shadow_hunter_default(),
        {0.0f, -1.0f},
        {1.4f, 2.0f},
        0.0f,
        false,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });
    scene.slash_points.push_back({{0.3f, -1.0f}, {1.6f, -0.2f}, 0.02f, 0.2f});
    scene.slash_points.push_back({{0.5f, -0.8f}, {1.9f, -0.9f}, 0.01f, 0.2f});

    backend->render_frame(scene);
    const RenderStats st = backend->stats();
    UMBRA_CHECK(st.draw_calls > 0u);
    UMBRA_CHECK(st.sprites_drawn == 1u);
    UMBRA_CHECK(st.lights_evaluated > 0u);

    const auto fb = backend->framebuffer_rgb8();
    UMBRA_CHECK(fb.size() == 160u * 90u * 3u);
    uint64_t checksum = 0;
    for (uint8_t px : fb) {
        checksum += px;
    }
    UMBRA_CHECK(checksum > 1000u);

    const std::filesystem::path ppm_path =
        std::filesystem::temp_directory_path() / "umbra25d_test_frame.ppm";
    UMBRA_CHECK(backend->save_ppm(ppm_path.string()));

    std::ifstream in(ppm_path, std::ios::binary);
    UMBRA_CHECK(in.is_open());
    std::string magic;
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t maxv = 0;
    in >> magic >> w >> h >> maxv;
    UMBRA_CHECK(magic == "P6" && w == 160u && h == 90u && maxv == 255u);
    const auto fsize = std::filesystem::file_size(ppm_path);
    UMBRA_CHECK(fsize > 160u * 90u * 3u);

    std::error_code ec;
    std::filesystem::remove(ppm_path, ec);
}

void test_profiler_and_trace() {
    using namespace umbra::profiler;

    Profiler& prof = Profiler::instance();
    prof.reset();
    prof.set_enabled(true);
    {
        UMBRA_PROFILE_SCOPE("UnitTestOuter");
        volatile int sink = 0;
        for (int i = 0; i < 1000; ++i) {
            sink += i;
        }
        {
            UMBRA_PROFILE_SCOPE("UnitTestInner");
            sink += 1;
        }
    }
    UMBRA_CHECK(prof.event_count() >= 2u);

    const std::filesystem::path trace_path =
        std::filesystem::temp_directory_path() / "umbra25d_test_trace.json";
    UMBRA_CHECK(prof.export_chrome_trace(trace_path.string()));

    std::ifstream in(trace_path);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    UMBRA_CHECK(content.find("\"traceEvents\"") != std::string::npos);
    UMBRA_CHECK(content.find("UnitTestOuter") != std::string::npos);
    UMBRA_CHECK(content.find("UnitTestInner") != std::string::npos);

    std::error_code ec;
    std::filesystem::remove(trace_path, ec);

    FrameStats stats;
    for (int i = 1; i <= 100; ++i) {
        stats.record_ms(static_cast<double>(i));
    }
    UMBRA_CHECK(stats.sample_count() == 100u);
    UMBRA_CHECK_NEAR(stats.p50(), 50.0, 1e-6);
    UMBRA_CHECK_NEAR(stats.p95(), 95.0, 1e-6);
    UMBRA_CHECK_NEAR(stats.p99(), 99.0, 1e-6);
    UMBRA_CHECK_NEAR(stats.max_ms(), 100.0, 1e-6);
    UMBRA_CHECK_NEAR(stats.avg_ms(), 50.5, 1e-6);
}

void test_combat_system() {
    using namespace umbra::combat;
    using namespace umbra::physics;

    constexpr float dt = umbra::core::kFixedDtF;
    CombatSystem sys;

    // 1) 3-hit combo chain: Light1 -> Light2 -> HeavyFinisher
    {
        CharacterState2D st{};
        st.grounded = true;
        st.facing = 1;
        CombatComponent cc{};

        CharacterInput atk{};
        atk.attack_pressed = true;
        sys.update_player_combat(cc, st, atk, dt);
        UMBRA_CHECK(cc.move == AttackMoveId::Light1);
        UMBRA_CHECK(cc.combo_step == 1u);
        const uint32_t inst1 = cc.attack_instance_id;

        bool saw_light2 = false;
        bool saw_heavy = false;
        uint32_t inst2 = 0;
        uint32_t inst3 = 0;
        for (int t = 0; t < 60; ++t) {
            CharacterInput in{};
            if (t == 10 || t == 30) {
                in.attack_pressed = true;
            }
            sys.update_player_combat(cc, st, in, dt);
            if (cc.move == AttackMoveId::Light2 && !saw_light2) {
                saw_light2 = true;
                inst2 = cc.attack_instance_id;
                UMBRA_CHECK(cc.combo_step == 2u);
            }
            if (cc.move == AttackMoveId::HeavyFinisher && !saw_heavy) {
                saw_heavy = true;
                inst3 = cc.attack_instance_id;
                UMBRA_CHECK(cc.combo_step == 3u);
            }
        }
        UMBRA_CHECK(saw_light2);
        UMBRA_CHECK(saw_heavy);
        UMBRA_CHECK(inst1 != inst2 && inst2 != inst3 && inst1 != inst3);
    }

    // 2) AirSlash + backdash cancel
    {
        CharacterState2D st{};
        st.grounded = false;
        CombatComponent cc{};

        CharacterInput atk{};
        atk.attack_pressed = true;
        sys.update_player_combat(cc, st, atk, dt);
        UMBRA_CHECK(cc.move == AttackMoveId::AirSlash);

        // Dash cancel when grounded
        st.grounded = true;
        st.backdash_cd_timer = 0u;
        CharacterInput cancel{};
        cancel.backdash_pressed = true;
        sys.update_player_combat(cc, st, cancel, dt);
        UMBRA_CHECK(!cc.is_attacking());
        UMBRA_CHECK(cc.move == AttackMoveId::None);
    }

    // 3) Hit resolution, attack_instance_id deduplication, damage, knockback, hitstun, hitstop & audio emission
    {
        umbra::ecs::Registry reg;
        const auto e_atk = reg.create();
        const auto e_def = reg.create();

        CharacterState2D atk_st{};
        atk_st.pos = {0.0f, 0.0f};
        atk_st.facing = 1;
        CombatComponent atk_cc{};
        Hurtbox2D atk_hb{};
        atk_hb.team = 0u;

        CharacterState2D def_st{};
        def_st.pos = {1.0f, 0.0f};
        def_st.facing = -1;
        CombatComponent def_cc{};
        Hurtbox2D def_hb{};
        def_hb.team = 1u;
        def_hb.hp = 100.0f;
        def_hb.max_hp = 100.0f;

        sys.start_attack(atk_cc, AttackMoveId::HeavyFinisher);
        // Advance into active frames (startup = 14)
        for (int i = 0; i < 14; ++i) {
            sys.tick_combat(atk_cc, atk_hb, dt);
        }
        UMBRA_CHECK(atk_cc.active_hitbox());

        umbra::audio::AudioCommandQueue<256> audio_q;
        std::vector<CombatHitEvent> events;
        const std::array<CombatActorRef, 2> actors = {{
            {e_atk, &atk_st, &atk_cc, &atk_hb},
            {e_def, &def_st, &def_cc, &def_hb}
        }};

        sys.resolve_hits(actors, events, &audio_q);
        UMBRA_CHECK(events.size() == 1u);
        if (events.size() == 1u) {
            UMBRA_CHECK(!events[0].dodged_via_iframes);
            UMBRA_CHECK_NEAR(events[0].damage, 32.0f, 1e-4f);
            UMBRA_CHECK(events[0].hitstop_ticks == 8u);
        }
        UMBRA_CHECK_NEAR(def_hb.hp, 68.0f, 1e-4f);
        UMBRA_CHECK(def_st.vel.x > 5.0f && def_st.vel.y > 2.0f);
        UMBRA_CHECK(def_hb.hitstun_ticks >= 10u);
        UMBRA_CHECK_NEAR(def_hb.hit_flash, 1.0f, 1e-5f);
        UMBRA_CHECK(atk_st.hitstop_timer == 8u && def_st.hitstop_timer == 8u);
        UMBRA_CHECK(!audio_q.empty());

        // Deduplication on subsequent active frame of the same attack_instance_id
        sys.tick_combat(atk_cc, atk_hb, dt);
        UMBRA_CHECK(atk_cc.active_hitbox());
        sys.resolve_hits(actors, events, &audio_q);
        UMBRA_CHECK(events.empty());
        UMBRA_CHECK_NEAR(def_hb.hp, 68.0f, 1e-4f);
    }

    // 4) Perfect Dodge via i-frames (dodged_via_iframes == true + audio ping)
    {
        umbra::ecs::Registry reg;
        const auto e_enemy = reg.create();
        const auto e_player = reg.create();

        CharacterState2D enemy_st{};
        enemy_st.pos = {1.0f, 0.0f};
        enemy_st.facing = -1;
        CombatComponent enemy_cc{};
        Hurtbox2D enemy_hb{};
        enemy_hb.team = 1u;

        CharacterState2D player_st{};
        player_st.pos = {0.0f, 0.0f};
        player_st.facing = 1;
        player_st.iframe_timer = 10u; // Active backdash i-frames
        CombatComponent player_cc{};
        Hurtbox2D player_hb{};
        player_hb.team = 0u;
        player_hb.hp = 100.0f;

        sys.start_attack(enemy_cc, AttackMoveId::StalkerLunge);
        for (int i = 0; i < 24; ++i) {
            sys.tick_combat(enemy_cc, enemy_hb, dt);
        }
        UMBRA_CHECK(enemy_cc.active_hitbox());

        umbra::audio::AudioCommandQueue<256> audio_q;
        std::vector<CombatHitEvent> events;
        const std::array<CombatActorRef, 2> actors = {{
            {e_enemy,  &enemy_st,  &enemy_cc,  &enemy_hb},
            {e_player, &player_st, &player_cc, &player_hb}
        }};
        sys.resolve_hits(actors, events, &audio_q);
        UMBRA_CHECK(events.size() == 1u);
        if (events.size() == 1u) {
            UMBRA_CHECK(events[0].dodged_via_iframes);
            UMBRA_CHECK_NEAR(events[0].damage, 0.0f, 1e-5f);
        }
        UMBRA_CHECK_NEAR(player_hb.hp, 100.0f, 1e-5f);
        umbra::audio::AudioCmd dodge_sfx{};
        UMBRA_CHECK(audio_q.pop(dodge_sfx));
        UMBRA_CHECK_NEAR(dodge_sfx.pitch_hz, 880.0f, 1e-3f);
    }
}

void test_enemy_ai() {
    using namespace umbra::gameplay;
    using namespace umbra::physics;

    auto verify_archetype = [](EnemyAIComponent ai) {
        UMBRA_CHECK(ai.state == AIState::Patrol);

        CharacterState2D st{};
        st.pos = {ai.patrol_origin_x, 0.0f};
        st.facing = -1;

        // Far target -> stays in Patrol
        const auto out_patrol = update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - 30.0f, 0.0f});
        UMBRA_CHECK(ai.state == AIState::Patrol);
        UMBRA_CHECK(std::abs(out_patrol.move_x) > 0.1f);

        // Enter aggro range -> Chase
        const auto out_chase = update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - (ai.attack_range + 2.0f), 0.0f});
        UMBRA_CHECK(ai.state == AIState::Chase);
        UMBRA_CHECK(out_chase.move_x < 0.0f);

        // Enter attack range -> Telegraph
        (void)update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - 1.0f, 0.0f});
        UMBRA_CHECK(ai.state == AIState::Telegraph);

        // Advance through telegraph -> Attack with trigger_attack == true
        bool triggered = false;
        float max_telegraph = 0.0f;
        for (uint16_t i = 0; i < ai.telegraph_duration; ++i) {
            const auto out = update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - 1.0f, 0.0f});
            max_telegraph = std::max(max_telegraph, out.telegraph_ratio);
            if (out.trigger_attack) {
                triggered = true;
            }
        }
        UMBRA_CHECK(triggered);
        UMBRA_CHECK_NEAR(max_telegraph, 1.0f, 1e-5f);
        UMBRA_CHECK(ai.state == AIState::Attack);

        // Advance through Attack -> Recover
        for (uint16_t i = 0; i < ai.attack_duration; ++i) {
            (void)update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - 1.0f, 0.0f});
        }
        UMBRA_CHECK(ai.state == AIState::Recover);

        // Advance through Recover -> Chase with cooldown
        for (uint16_t i = 0; i < ai.recover_duration; ++i) {
            (void)update_enemy_ai(ai, st, true, false, {ai.patrol_origin_x - 1.0f, 0.0f});
        }
        UMBRA_CHECK(ai.state == AIState::Chase);
        UMBRA_CHECK(ai.cooldown_ticks > 0u);

        // Hitstun interruption
        (void)update_enemy_ai(ai, st, true, true, {ai.patrol_origin_x - 1.0f, 0.0f});
        UMBRA_CHECK(ai.state == AIState::Hitstun);

        // Death interruption
        (void)update_enemy_ai(ai, st, false, false, {ai.patrol_origin_x - 1.0f, 0.0f});
        UMBRA_CHECK(ai.state == AIState::Dead);
    };

    verify_archetype(make_shadow_stalker_ai(4.0f));
    verify_archetype(make_armored_warden_ai(6.0f));
}

void test_camera_25d() {
    using namespace umbra::gameplay;
    using namespace umbra::math;

    CameraConfig25D cfg{};
    cfg.min_x = -6.0f;
    cfg.max_x = 6.0f;
    cfg.min_y = 0.5f;
    cfg.max_y = 4.0f;
    cfg.look_ahead_x = 1.5f;

    Camera25D cam(cfg);
    cam.reset({0.0f, 2.0f});
    UMBRA_CHECK_NEAR(cam.position().x, 0.0f, 1e-5f);
    UMBRA_CHECK_NEAR(cam.position().y, 2.0f + cfg.vertical_offset, 1e-5f);

    umbra::core::Pcg32 rng_a(42ull, 7ull);
    umbra::core::Pcg32 rng_b(42ull, 7ull);
    constexpr float dt = umbra::core::kFixedDtF;

    // Damping + look-ahead toward positive facing
    for (int i = 0; i < 60; ++i) {
        cam.update({2.0f, 1.0f}, 1.0f, {4.0f, 0.0f}, dt, rng_a);
    }
    UMBRA_CHECK(cam.base_position().x > 2.2f); // target + look_ahead
    UMBRA_CHECK(cam.base_position().x <= cfg.max_x);

    // Arena clamp
    for (int i = 0; i < 240; ++i) {
        cam.update({50.0f, 50.0f}, 1.0f, {0.0f, 0.0f}, dt, rng_a);
    }
    UMBRA_CHECK_NEAR(cam.base_position().x, cfg.max_x, 1e-3f);
    UMBRA_CHECK_NEAR(cam.base_position().y, cfg.max_y, 1e-3f);

    // Deterministic trauma / shake
    Camera25D cam1(cfg);
    Camera25D cam2(cfg);
    cam1.reset({0.0f, 2.0f});
    cam2.reset({0.0f, 2.0f});
    cam1.add_trauma(0.8f, {1.0f, 0.0f});
    cam2.add_trauma(0.8f, {1.0f, 0.0f});
    UMBRA_CHECK(cam1.trauma() > 0.7f);

    umbra::core::Pcg32 srng1(777ull, 13ull);
    umbra::core::Pcg32 srng2(777ull, 13ull);
    cam1.update({0.0f, 2.0f}, 1.0f, {0.0f, 0.0f}, dt, srng1);
    cam2.update({0.0f, 2.0f}, 1.0f, {0.0f, 0.0f}, dt, srng2);
    UMBRA_CHECK_NEAR(cam1.position().x, cam2.position().x, 1e-6f);
    UMBRA_CHECK_NEAR(cam1.position().y, cam2.position().y, 1e-6f);
    const float offset_mag = length(cam1.position() - cam1.base_position());
    UMBRA_CHECK(offset_mag > 1e-4f);

    // Trauma decays to 0 over time
    for (int i = 0; i < 120; ++i) {
        cam1.update({0.0f, 2.0f}, 1.0f, {0.0f, 0.0f}, dt, srng1);
    }
    UMBRA_CHECK_NEAR(cam1.trauma(), 0.0f, 1e-5f);
    (void)rng_b;
}

void test_spark_particles() {
    using namespace umbra::gameplay;

    umbra::core::Pcg32 rng(0x123456ull, 9ull);
    SparkParticlePool pool(128u);
    UMBRA_CHECK(pool.capacity() == 128u);
    UMBRA_CHECK(pool.active_count() == 0u);

    pool.emit_burst({0.0f, 0.35f}, {0.2f, -1.0f}, 40u, {3.0f, 1.2f, 0.3f}, rng, 4.0f, 8.0f);
    UMBRA_CHECK(pool.active_count() == 40u);

    pool.emit_dodge_ring({1.0f, 1.0f}, 24u, {0.4f, 1.5f, 3.0f});
    UMBRA_CHECK(pool.active_count() == 64u);

    // Step physics and verify floor bounce keeps particles >= floor_y
    constexpr float floor_y = 0.0f;
    bool bounced_upward = false;
    for (int tick = 0; tick < 35; ++tick) {
        pool.update(umbra::core::kFixedDtF, -24.0f, floor_y);
        const auto ys = pool.pos_y();
        const auto vys = pool.vel_y();
        for (std::size_t i = 0; i < ys.size(); ++i) {
            UMBRA_CHECK(ys[i] >= floor_y - 1e-4f);
            if (ys[i] <= floor_y + 0.05f && vys[i] > 0.1f) {
                bounced_upward = true;
            }
        }
    }
    UMBRA_CHECK(bounced_upward);

    // Advance until all expire via O(1) swap-and-pop removal
    for (int tick = 0; tick < 240; ++tick) {
        pool.update(umbra::core::kFixedDtF, -24.0f, floor_y);
    }
    UMBRA_CHECK(pool.active_count() == 0u);
}

void test_enemy_sprites_and_sparks_render() {
    using namespace umbra::art;
    using namespace umbra::rhi;

    const auto stalker_calm = ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.2f, 0.0f);
    const auto stalker_tele = ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.2f, 1.0f);
    const auto warden_calm = ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.2f, 0.0f);
    const auto warden_tele = ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.2f, 1.0f);

    UMBRA_CHECK(stalker_calm.valid() && stalker_tele.valid());
    UMBRA_CHECK(warden_calm.valid() && warden_tele.valid());

    auto sum_emissive = [](const MultiLayerSprite25D& s) {
        double total = 0.0;
        for (const auto& e : s.emissive_rgb) {
            total += static_cast<double>(e.x) + e.y + e.z;
        }
        return total;
    };
    UMBRA_CHECK(sum_emissive(stalker_tele) > sum_emissive(stalker_calm) * 1.15);
    UMBRA_CHECK(sum_emissive(warden_tele) > sum_emissive(warden_calm) * 1.15);

    // Verify RenderScene25D::sparks increases pixel brightness in SoftwareRefBackend
    auto backend = create_backend(BackendKind::Headless, 160u, 90u);
    RenderScene25D base_scene{};
    base_scene.camera_pos = {0.0f, 0.0f};
    base_scene.viewport_world_height = 6.0f;
    base_scene.sprites.push_back({
        &warden_tele,
        Material25D::shadow_hunter_default(),
        {1.0f, 0.0f},
        {2.0f, 2.6f},
        0.0f,
        true,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });
    backend->render_frame(base_scene);
    uint64_t sum_no_sparks = 0;
    for (uint8_t px : backend->framebuffer_rgb8()) {
        sum_no_sparks += px;
    }

    RenderScene25D spark_scene = base_scene;
    for (int i = 0; i < 32; ++i) {
        const float a = static_cast<float>(i) * 0.2f;
        spark_scene.sparks.push_back({
            {std::cos(a) * 0.8f, std::sin(a) * 0.8f},
            {std::cos(a) * 0.5f, std::sin(a) * 0.5f},
            {4.5f, 2.0f, 0.5f},
            0.06f,
            1.0f
        });
    }
    backend->render_frame(spark_scene);
    uint64_t sum_with_sparks = 0;
    for (uint8_t px : backend->framebuffer_rgb8()) {
        sum_with_sparks += px;
    }
    UMBRA_CHECK(sum_with_sparks > sum_no_sparks + 200u);
}

void test_gltf_loader_and_roundtrip() {
    using namespace umbra::assets;

    const GltfModel orig = ProceduralGltfFactory::create_articulated_shadow_hunter();
    UMBRA_CHECK(orig.total_vertex_count() > 500u);
    UMBRA_CHECK(orig.total_triangle_count() > 500u);
    UMBRA_CHECK(orig.joints.size() >= 10u);
    UMBRA_CHECK(orig.clips.size() >= 2u);
    UMBRA_CHECK(orig.weapon_base_joint >= 0);
    UMBRA_CHECK(orig.weapon_tip_joint >= 0);

    // 1) In-memory GLB round-trip
    const auto glb_bytes = export_glb(orig);
    UMBRA_CHECK(glb_bytes.has_value());
    if (glb_bytes.has_value()) {
        UMBRA_CHECK(glb_bytes->size() > 64u);
        const auto reloaded_mem = load_gltf_from_memory(*glb_bytes);
        UMBRA_CHECK(reloaded_mem.has_value());
        if (reloaded_mem.has_value()) {
            UMBRA_CHECK(reloaded_mem->total_vertex_count() == orig.total_vertex_count());
            UMBRA_CHECK(reloaded_mem->total_triangle_count() == orig.total_triangle_count());
            UMBRA_CHECK(reloaded_mem->joints.size() == orig.joints.size());
            UMBRA_CHECK(reloaded_mem->clips.size() == orig.clips.size());
            UMBRA_CHECK(reloaded_mem->weapon_base_joint == orig.weapon_base_joint);
            UMBRA_CHECK(reloaded_mem->weapon_tip_joint == orig.weapon_tip_joint);
        }
    }

    // 2) Disk GLB round-trip
    const std::filesystem::path tmp_glb =
        std::filesystem::temp_directory_path() / "umbra25d_test_hunter.glb";
    UMBRA_CHECK(save_glb_file(tmp_glb.string(), orig).has_value());
    const auto reloaded_disk = load_gltf_file(tmp_glb.string());
    UMBRA_CHECK(reloaded_disk.has_value());
    if (reloaded_disk.has_value()) {
        UMBRA_CHECK(reloaded_disk->total_vertex_count() == orig.total_vertex_count());
        UMBRA_CHECK(reloaded_disk->weapon_base_joint >= 0);
        UMBRA_CHECK(reloaded_disk->weapon_tip_joint >= 0);
    }
    std::error_code ec;
    std::filesystem::remove(tmp_glb, ec);

    // 3) Rejection of corrupted GLB / invalid JSON
    const std::array<uint8_t, 16> bad_glb = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0};
    UMBRA_CHECK(!load_gltf_from_memory(bad_glb).has_value());
    const std::string bad_json = "{ \"asset\": [ broken json ";
    const std::span<const uint8_t> bad_json_span(
        reinterpret_cast<const uint8_t*>(bad_json.data()), bad_json.size());
    UMBRA_CHECK(!load_gltf_from_memory(bad_json_span).has_value());
}

void test_skinned_animator_and_lbs() {
    using namespace umbra::art;
    using namespace umbra::assets;

    const GltfModel model = ProceduralGltfFactory::create_articulated_shadow_hunter();
    EvaluatedPose bind_pose{};
    SkinnedAnimator::evaluate_bind_pose(model, bind_pose);
    UMBRA_CHECK(bind_pose.bone_palette.size() == model.joints.size());
    UMBRA_CHECK(bind_pose.has_weapon_sockets);

    // Zero-reallocation reuse of EvaluatedPose across repeated evaluate_clip / evaluate_blended calls
    const auto* palette_ptr = bind_pose.bone_palette.data();
    const auto* world_ptr = bind_pose.world_matrices.data();

    EvaluatedPose clip_pose = bind_pose;
    const auto* clip_palette_ptr = clip_pose.bone_palette.data();
    SkinnedAnimator::evaluate_clip(model, 1u, 0.25f, true, clip_pose);
    UMBRA_CHECK(clip_pose.bone_palette.data() == clip_palette_ptr);
    UMBRA_CHECK(clip_pose.has_weapon_sockets);
    // Weapon tip moved noticeably during HeavySlash compared to bind pose
    UMBRA_CHECK(umbra::math::length(clip_pose.weapon_tip_world - bind_pose.weapon_tip_world) > 0.05f);

    // Cross-fade blending (blend_weight = 0.5)
    EvaluatedPose blend_pose{};
    SkinnedAnimator::evaluate_bind_pose(model, blend_pose);
    const auto* blend_ptr = blend_pose.bone_palette.data();
    SkinnedAnimator::evaluate_blended(model, 0u, 0.2f, 1u, 0.3f, 0.5f, true, blend_pose);
    UMBRA_CHECK(blend_pose.bone_palette.data() == blend_ptr);
    UMBRA_CHECK(blend_pose.has_weapon_sockets);
    (void)palette_ptr;
    (void)world_ptr;

    // LBS skinning yields unit normals and transformed vertex positions
    const auto& prim = model.primitives[0];
    std::vector<umbra::math::Vec3> out_pos(prim.vertices.size());
    std::vector<umbra::math::Vec3> out_nrm(prim.vertices.size());
    skin_vertices_lbs(prim, clip_pose.bone_palette, out_pos, out_nrm);

    bool moved_any = false;
    for (std::size_t i = 0; i < prim.vertices.size(); ++i) {
        const float nlen = umbra::math::length(out_nrm[i]);
        UMBRA_CHECK_NEAR(nlen, 1.0f, 0.02f);
        if (umbra::math::length(out_pos[i] - prim.vertices[i].position) > 0.02f) {
            moved_any = true;
        }
    }
    UMBRA_CHECK(moved_any);
}

void test_baker_3d_to_25d() {
    using namespace umbra::art;
    using namespace umbra::assets;

    const GltfModel model = ProceduralGltfFactory::create_articulated_shadow_hunter();
    EvaluatedPose pose{};
    SkinnedAnimator::evaluate_clip(model, 1u, 0.28f, true, pose);

    BakeConfig cfg{};
    cfg.frame_width = 48u;
    cfg.frame_height = 64u;
    cfg.supersample = 2u;

    // 1) Single-frame 2x2 supersampled bake
    const MultiLayerSprite25D single = Baker3Dto25D::bake_single_frame(model, pose, cfg);
    UMBRA_CHECK(single.valid());
    UMBRA_CHECK(single.width == 48u && single.height == 64u);
    std::size_t opaque = 0;
    for (const auto& px : single.albedo_rgba) {
        if (px.w > 0.5f) {
            ++opaque;
        }
    }
    UMBRA_CHECK(opaque > 200u);

    // 2) Animation strip bake + extract_frame + export_sheet_channels_ppm
    cfg.supersample = 1u;
    const BakedSpriteSheet25D sheet = Baker3Dto25D::bake_animation_strip(model, 1u, 4u, cfg);
    UMBRA_CHECK(sheet.frame_count == 4u);
    UMBRA_CHECK(sheet.frames.size() == 4u);
    UMBRA_CHECK(sheet.atlas.width == 48u * 4u && sheet.atlas.height == 64u);

    const MultiLayerSprite25D f2 = Baker3Dto25D::extract_frame(sheet, 2u);
    UMBRA_CHECK(f2.valid() && f2.width == 48u && f2.height == 64u);

    const std::filesystem::path prefix =
        std::filesystem::temp_directory_path() / "umbra25d_test_baked";
    UMBRA_CHECK(Baker3Dto25D::export_sheet_channels_ppm(sheet, prefix.string()));

    const std::array<std::string, 5> files = {
        prefix.string() + "_albedo.ppm",
        prefix.string() + "_normal.ppm",
        prefix.string() + "_drmo.ppm",
        prefix.string() + "_emissive.ppm",
        prefix.string() + "_sockets.json"
    };
    std::error_code ec;
    for (const std::string& path : files) {
        UMBRA_CHECK(std::filesystem::exists(path) && std::filesystem::file_size(path) > 32u);
        std::filesystem::remove(path, ec);
    }
}

void test_rhi_hybrid_3d_skinned_and_sprite() {
    using namespace umbra::art;
    using namespace umbra::assets;
    using namespace umbra::rhi;

    const GltfModel model = ProceduralGltfFactory::create_articulated_shadow_hunter();
    EvaluatedPose pose{};
    SkinnedAnimator::evaluate_clip(model, 1u, 0.25f, true, pose);
    const MultiLayerSprite25D sprite = ProceduralArtFactory::create_shadow_hunter_sprite(48u, 72u, 0.2f, true);

    auto backend = create_backend(BackendKind::Headless, 200u, 112u);
    RenderScene25D scene{};
    scene.camera_pos = {0.0f, 0.0f};
    scene.viewport_world_height = 7.0f;
    scene.platforms.push_back({{-6.0f, -3.0f, 6.0f, -2.0f}, false});
    scene.lights.push_back({{0.0f, 1.0f, 1.8f}, {1.0f, 0.65f, 0.35f}, 4.0f, 7.5f});

    // Live 3D Skinned (flip_x = false)
    scene.skinned_meshes.push_back({
        &model, pose.bone_palette, Material25D::shadow_hunter_default(),
        {-2.0f, -2.0f}, 1.3f, 20.0f, -6.0f, 0.0f, false
    });
    // Live 3D Skinned (flip_x = true)
    scene.skinned_meshes.push_back({
        &model, pose.bone_palette, Material25D::shadow_hunter_default(),
        {0.0f, -2.0f}, 1.3f, 20.0f, -6.0f, 0.0f, true
    });
    // 2.5D Sprite in the same scene
    scene.sprites.push_back({
        &sprite, Material25D::shadow_hunter_default(),
        {2.2f, -0.9f}, {1.5f, 2.2f}, 0.0f, true, 1.0f, false, {0.25f, 0.45f, 1.0f}
    });

    backend->render_frame(scene);
    const RenderStats st = backend->stats();
    UMBRA_CHECK(st.draw_calls >= 3u);
    UMBRA_CHECK(st.sprites_drawn >= 1u);
    UMBRA_CHECK(st.lights_evaluated > 0u);

    uint64_t sum = 0;
    for (uint8_t px : backend->framebuffer_rgb8()) {
        sum += px;
    }
    UMBRA_CHECK(sum > 5000u);
}

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
void test_vulkan_backend() {
    using namespace umbra::art;
    using namespace umbra::assets;
    using namespace umbra::rhi;

    UMBRA_CHECK(is_vulkan_backend_available());

    auto backend = create_backend(BackendKind::Vulkan, 320u, 180u);
    UMBRA_CHECK(backend != nullptr);
    if (!backend) {
        return;
    }
    UMBRA_CHECK(backend->backend_name().find("Vulkan 1.3") != std::string_view::npos);
    UMBRA_CHECK(backend->width() == 320u && backend->height() == 180u);

    const GltfModel model = ProceduralGltfFactory::create_articulated_shadow_hunter();
    EvaluatedPose pose{};
    SkinnedAnimator::evaluate_clip(model, 1u, 0.30f, true, pose);
    const MultiLayerSprite25D sprite = ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.25f, true);

    RenderScene25D scene{};
    scene.camera_pos = {0.0f, 0.0f};
    scene.viewport_world_height = 8.0f;
    scene.time_sec = 0.30f;
    scene.platforms.push_back({{-8.0f, -3.2f, 8.0f, -2.2f}, false});
    scene.platforms.push_back({{-2.5f, 0.4f, 2.5f, 0.7f}, true});

    scene.lights.push_back({{-3.5f, 1.2f, 1.6f}, {1.0f, 0.56f, 0.18f}, 4.2f, 8.0f});
    scene.lights.push_back({{3.5f, 1.2f, 1.6f}, {0.26f, 0.72f, 1.0f}, 4.0f, 8.0f});

    scene.skinned_meshes.push_back({
        &model,
        pose.bone_palette,
        Material25D::shadow_hunter_default(),
        {-1.8f, -2.2f},
        1.4f,
        20.0f,
        -6.0f,
        0.0f,
        false
    });

    scene.sprites.push_back({
        &sprite,
        Material25D::shadow_hunter_default(),
        {1.8f, -1.1f},
        {1.5f, 2.2f},
        0.0f,
        true,
        1.0f,
        false,
        {0.25f, 0.45f, 1.0f}
    });

    scene.slash_points.push_back({{-1.3f, -1.0f}, {-0.1f, -0.2f}, 0.04f, 0.25f});
    scene.slash_points.push_back({{-1.1f, -1.2f}, {0.2f, -0.9f}, 0.02f, 0.25f});
    scene.slash_points.push_back({{-1.0f, -1.5f}, {0.0f, -1.7f}, 0.01f, 0.25f});

    for (int i = 0; i < 16; ++i) {
        const float a = static_cast<float>(i) * 0.39f;
        scene.sparks.push_back({
            {std::cos(a) * 0.6f, -0.8f + std::sin(a) * 0.6f},
            {std::cos(a) * 0.3f, -0.8f + std::sin(a) * 0.3f},
            {4.0f, 1.5f, 0.35f},
            0.05f,
            0.95f
        });
    }

    backend->render_frame(scene);
    const RenderStats st = backend->stats();
    UMBRA_CHECK(st.draw_calls > 0u);

    const auto fb = backend->framebuffer_rgb8();
    UMBRA_CHECK(fb.size() == 320u * 180u * 3u);
    uint64_t sum = 0;
    uint8_t min_v = 255u;
    uint8_t max_v = 0u;
    for (uint8_t px : fb) {
        sum += px;
        min_v = std::min(min_v, px);
        max_v = std::max(max_v, px);
    }
    UMBRA_CHECK(sum > 50000u);
    UMBRA_CHECK(max_v > min_v + 20u);

    const std::filesystem::path ppm_path =
        std::filesystem::temp_directory_path() / "umbra25d_test_vulkan.ppm";
    UMBRA_CHECK(backend->save_ppm(ppm_path.string()));
    UMBRA_CHECK(std::filesystem::exists(ppm_path) &&
                std::filesystem::file_size(ppm_path) > 320u * 180u * 3u);

    std::error_code ec;
    std::filesystem::remove(ppm_path, ec);
}
#endif

#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
void test_scene_serializer_extended() {
    using namespace umbra::scene;

    // 1) Round-trip with [slope], [pillar], [enemy]
    SceneDescriptor sc{};
    sc.name = "Cathedral_Extended";
    sc.player_spawn = {-3.0f, -1.5f};
    sc.platforms.push_back({-8.0f, -3.0f, 8.0f, -2.2f, false});
    sc.slopes.push_back({{-4.0f, -2.2f}, {-1.0f, -0.7f}});
    sc.pillars.push_back({-5.0f, -0.35f});
    sc.pillars.push_back({ 5.0f, -0.40f});
    sc.lights.push_back({{0.0f, 2.0f, 1.5f}, {1.0f, 0.6f, 0.2f}, 3.5f, 7.0f});
    sc.enemies.push_back({"shadow_stalker", {1.5f, -1.4f}, 2.5f});
    sc.enemies.push_back({"armored_warden", {4.5f, -1.2f}, 1.8f});

    const std::string text = serialize_scene_text(sc);
    UMBRA_CHECK(text.find("[slope]") != std::string::npos);
    UMBRA_CHECK(text.find("[pillar]") != std::string::npos);
    UMBRA_CHECK(text.find("[enemy]") != std::string::npos);

    const auto parsed = deserialize_scene_text(text);
    UMBRA_CHECK(parsed.has_value());
    if (parsed.has_value()) {
        UMBRA_CHECK(parsed->slopes.size() == 1u);
        UMBRA_CHECK_NEAR(parsed->slopes[0].b.x, -1.0f, 1e-4f);
        UMBRA_CHECK_NEAR(parsed->slopes[0].b.y, -0.7f, 1e-4f);
        UMBRA_CHECK(parsed->pillars.size() == 2u);
        UMBRA_CHECK_NEAR(parsed->pillars[1].z_layer, -0.40f, 1e-4f);
        UMBRA_CHECK(parsed->enemies.size() == 2u);
        UMBRA_CHECK(parsed->enemies[0].archetype == "shadow_stalker");
        UMBRA_CHECK(parsed->enemies[1].archetype == "armored_warden");
        UMBRA_CHECK_NEAR(parsed->enemies[1].patrol_radius, 1.8f, 1e-4f);
    }

    // 2) Backward compatibility: legacy .uscene without slope/pillar/enemy sections
    const std::string legacy_text =
        "[scene]\nname = LegacyRoom\nplayer_spawn = -1.0, 0.5\n\n"
        "[platform]\nmin_x = -5\nmin_y = -2\nmax_x = 5\nmax_y = -1\none_way = false\n";
    const auto legacy = deserialize_scene_text(legacy_text);
    UMBRA_CHECK(legacy.has_value());
    if (legacy.has_value()) {
        UMBRA_CHECK(legacy->name == "LegacyRoom");
        UMBRA_CHECK(legacy->platforms.size() == 1u);
        UMBRA_CHECK(legacy->slopes.empty());
        UMBRA_CHECK(legacy->pillars.empty());
        UMBRA_CHECK(legacy->enemies.empty());
    }

    // 3) JSON export
    const std::string json = serialize_scene_json(sc);
    UMBRA_CHECK(json.find("\"name\"") != std::string::npos);
    UMBRA_CHECK(json.find("\"Cathedral_Extended\"") != std::string::npos);
    UMBRA_CHECK(json.find("\"slopes\"") != std::string::npos);
    UMBRA_CHECK(json.find("\"pillars\"") != std::string::npos);
    UMBRA_CHECK(json.find("\"enemies\"") != std::string::npos);
    UMBRA_CHECK(json.find("\"armored_warden\"") != std::string::npos);
}

void test_editor_document() {
    using namespace umbra::editor;
    using namespace umbra::math;

    EditorDocument doc = EditorDocument::make_gothic_cathedral_sample();
    UMBRA_CHECK(!doc.scene().platforms.empty());
    UMBRA_CHECK(!doc.scene().slopes.empty());
    UMBRA_CHECK(!doc.scene().pillars.empty());
    UMBRA_CHECK(!doc.scene().lights.empty());
    UMBRA_CHECK(doc.scene().enemies.size() >= 2u);

    // 1) Grid snap
    doc.set_grid_snap(0.25f);
    doc.set_snap_enabled(true);
    const Vec2 snapped = doc.snap_point({1.37f, -2.14f});
    UMBRA_CHECK_NEAR(snapped.x, 1.25f, 1e-5f);
    UMBRA_CHECK_NEAR(snapped.y, -2.25f, 1e-5f);
    doc.set_snap_enabled(false);
    const Vec2 raw = doc.snap_point({1.37f, -2.14f});
    UMBRA_CHECK_NEAR(raw.x, 1.37f, 1e-5f);
    doc.set_snap_enabled(true);

    // 2) Picking + PlayerSpawn delete protection
    const Vec2 spawn = doc.scene().player_spawn;
    const Selection sel_spawn = doc.pick_at(spawn, 0.5f);
    UMBRA_CHECK(sel_spawn.kind == SelectionKind::PlayerSpawn);
    doc.select(sel_spawn);
    UMBRA_CHECK(!doc.delete_selected()); // PlayerSpawn must not be deletable
    UMBRA_CHECK(!doc.pick_at({99.0f, 99.0f}, 0.45f).valid());

    // 3) Cascading Undo / Redo across add -> move -> delete
    const std::size_t base_enemies = doc.scene().enemies.size();
    const std::size_t new_enemy_idx = doc.add_enemy({"shadow_stalker", {2.0f, -1.5f}, 2.0f});
    UMBRA_CHECK(doc.scene().enemies.size() == base_enemies + 1u);
    UMBRA_CHECK(doc.undo_depth() == 1u);

    doc.select({SelectionKind::Enemy, new_enemy_idx});
    UMBRA_CHECK(doc.move_selected({3.12f, -1.38f})); // snaps to (3.00, -1.50)
    UMBRA_CHECK_NEAR(doc.scene().enemies[new_enemy_idx].pos.x, 3.0f, 1e-5f);
    UMBRA_CHECK(doc.undo_depth() == 2u);

    UMBRA_CHECK(doc.delete_selected());
    UMBRA_CHECK(doc.scene().enemies.size() == base_enemies);
    UMBRA_CHECK(doc.undo_depth() == 3u);

    // Undo x3
    UMBRA_CHECK(doc.undo());
    UMBRA_CHECK(doc.scene().enemies.size() == base_enemies + 1u);
    UMBRA_CHECK_NEAR(doc.scene().enemies[new_enemy_idx].pos.x, 3.0f, 1e-5f);
    UMBRA_CHECK(doc.undo());
    UMBRA_CHECK_NEAR(doc.scene().enemies[new_enemy_idx].pos.x, 2.0f, 1e-5f);
    UMBRA_CHECK(doc.undo());
    UMBRA_CHECK(doc.scene().enemies.size() == base_enemies);
    UMBRA_CHECK(!doc.can_undo());
    UMBRA_CHECK(doc.redo_depth() == 3u);

    // Redo x3
    UMBRA_CHECK(doc.redo());
    UMBRA_CHECK(doc.redo());
    UMBRA_CHECK_NEAR(doc.scene().enemies[new_enemy_idx].pos.x, 3.0f, 1e-5f);
    UMBRA_CHECK(doc.redo());
    UMBRA_CHECK(doc.scene().enemies.size() == base_enemies);
    UMBRA_CHECK(!doc.can_redo());

    // 4) Validation: valid sample + invalid slope > 50 deg, zero-radius light, degenerate platform
    const SceneValidationReport valid_rep = doc.validate();
    UMBRA_CHECK(valid_rep.ok);
    UMBRA_CHECK(valid_rep.errors.empty());

    EditorDocument bad_doc = EditorDocument::make_gothic_cathedral_sample();
    bad_doc.add_slope({{0.0f, 0.0f}, {1.0f, 3.0f}}); // ~71.6 deg > 50 deg
    const SceneValidationReport bad_slope_rep = bad_doc.validate();
    UMBRA_CHECK(!bad_slope_rep.ok && !bad_slope_rep.errors.empty());
    UMBRA_CHECK(bad_doc.undo());

    bad_doc.add_light({{0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 2.0f, 0.0f}); // radius == 0
    const SceneValidationReport bad_light_rep = bad_doc.validate();
    UMBRA_CHECK(!bad_light_rep.ok && !bad_light_rep.errors.empty());
    UMBRA_CHECK(bad_doc.undo());

    bad_doc.add_platform({2.0f, -1.0f, 1.0f, 0.0f, false}); // min_x > max_x degenerate
    const SceneValidationReport bad_plat_rep = bad_doc.validate();
    UMBRA_CHECK(!bad_plat_rep.ok && !bad_plat_rep.errors.empty());

    // 5) PhysicsWorld2D population
    umbra::physics::PhysicsWorld2D phys_world;
    doc.populate_physics_world(phys_world);
    UMBRA_CHECK(phys_world.boxes().size() == doc.scene().platforms.size());
    UMBRA_CHECK(phys_world.slopes().size() == doc.scene().slopes.size());

    // 6) LookDevRig + build_preview_scene rendered in Vulkan 1.3 (or fallback)
    doc.lookdev().enabled = false;
    const auto hero_model = umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    umbra::art::EvaluatedPose hero_pose{};
    umbra::art::SkinnedAnimator::evaluate_clip(hero_model, 1u, 0.25f, true, hero_pose);
    const auto pillar_sp = umbra::art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u);
    const auto stalker_sp = umbra::art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.2f, 0.1f);
    const auto warden_sp = umbra::art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.2f, 0.8f);

    const auto preview_no_rig = doc.build_preview_scene(&hero_model, hero_pose.bone_palette, pillar_sp, stalker_sp, warden_sp, 0.2f);
    doc.lookdev().enabled = true;
    const Vec3 lp0 = doc.lookdev().compute_light_pos({0.0f, 0.0f}, 0.0f);
    const Vec3 lp1 = doc.lookdev().compute_light_pos({0.0f, 0.0f}, 1.0f);
    UMBRA_CHECK(length(lp1 - lp0) > 0.2f);
    UMBRA_CHECK_NEAR(lp0.z, doc.lookdev().elevation_z, 1e-4f);

    const auto preview_rig = doc.build_preview_scene(&hero_model, hero_pose.bone_palette, pillar_sp, stalker_sp, warden_sp, 0.5f);
    UMBRA_CHECK(preview_rig.lights.size() == preview_no_rig.lights.size() + 1u);
    UMBRA_CHECK(!preview_rig.skinned_meshes.empty());
    UMBRA_CHECK(preview_rig.sprites.size() >= doc.scene().pillars.size() + doc.scene().enemies.size());

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    auto backend = umbra::rhi::create_backend(umbra::rhi::BackendKind::Vulkan, 320u, 180u);
    UMBRA_CHECK(backend != nullptr);
    if (backend) {
        backend->render_frame(preview_rig);
        UMBRA_CHECK(backend->stats().draw_calls > 0u);
        uint64_t sum = 0;
        for (uint8_t px : backend->framebuffer_rgb8()) {
            sum += px;
        }
        UMBRA_CHECK(sum > 50000u);
    }
#endif
}
#endif

void test_platform_window() {
    using namespace umbra::platform;

    WindowDesc desc{};
    desc.width = 800u;
    desc.height = 450u;
    desc.title = "Umbra25D_Test";

    HeadlessWindow win(desc);
    UMBRA_CHECK(win.is_headless());
    UMBRA_CHECK(win.backend_name() == "Headless");
    UMBRA_CHECK(win.framebuffer_width() == 800u && win.framebuffer_height() == 450u);
    UMBRA_CHECK(!win.should_close());
    UMBRA_CHECK(!win.consume_resized());

    // Resize detection & one-shot consume
    win.simulate_resize(1280u, 720u);
    UMBRA_CHECK(win.framebuffer_width() == 1280u && win.framebuffer_height() == 720u);
    UMBRA_CHECK(win.consume_resized());
    UMBRA_CHECK(!win.consume_resized());

    // Rising / falling jump edge detection and one-shot consumption
    WindowInputState in{};
    in.character.move_x = 0.75f;
    in.character.jump_held = true;
    in.character.attack_pressed = true;
    win.inject_headless_input(in);

    const WindowInputState s0 = win.sample_input();
    UMBRA_CHECK_NEAR(s0.character.move_x, 0.75f, 1e-5f);
    UMBRA_CHECK(s0.character.jump_held);
    UMBRA_CHECK(s0.character.jump_pressed);
    UMBRA_CHECK(!s0.character.jump_released);
    UMBRA_CHECK(s0.character.attack_pressed);

    // Next sample while jump stays held: no rising edge, attack one-shot consumed
    const WindowInputState s1 = win.sample_input();
    UMBRA_CHECK(s1.character.jump_held);
    UMBRA_CHECK(!s1.character.jump_pressed);
    UMBRA_CHECK(!s1.character.attack_pressed);

    // Release jump -> falling edge
    in.character.jump_held = false;
    in.character.attack_pressed = false;
    win.inject_headless_input(in);
    const WindowInputState s2 = win.sample_input();
    UMBRA_CHECK(!s2.character.jump_held);
    UMBRA_CHECK(s2.character.jump_released);

    // Stage 4 extended fields: move_up/move_down edge synthesis, one-shot pulses, and focus state
    WindowInputState ext{};
    ext.move_up_held = true;
    ext.move_down_held = true;
    ext.slot1_pressed = true;
    ext.slot2_pressed = true;
    ext.slot3_pressed = true;
    ext.slot4_pressed = true;
    ext.potion_pressed = true;
    ext.confirm_pressed = true;
    ext.cancel_pressed = true;
    ext.focused = false;
    win.inject_headless_input(ext);
    UMBRA_CHECK(!win.is_focused());

    const WindowInputState e0 = win.sample_input();
    UMBRA_CHECK(e0.move_up_held && e0.move_up_pressed);
    UMBRA_CHECK(e0.move_down_held && e0.move_down_pressed);
    UMBRA_CHECK(e0.slot1_pressed && e0.slot2_pressed && e0.slot3_pressed && e0.slot4_pressed);
    UMBRA_CHECK(e0.potion_pressed && e0.confirm_pressed && e0.cancel_pressed);
    UMBRA_CHECK(!e0.focused);

    // Next sample without re-injection: held remains, one-shot pulses are consumed
    const WindowInputState e1 = win.sample_input();
    UMBRA_CHECK(e1.move_up_held && !e1.move_up_pressed);
    UMBRA_CHECK(e1.move_down_held && !e1.move_down_pressed);
    UMBRA_CHECK(!e1.slot1_pressed && !e1.slot2_pressed && !e1.slot3_pressed && !e1.slot4_pressed);
    UMBRA_CHECK(!e1.potion_pressed && !e1.confirm_pressed && !e1.cancel_pressed);
    UMBRA_CHECK(!e1.focused);

    // Request close & create_window(..., force_headless = true)
    win.request_close();
    UMBRA_CHECK(win.should_close());

    auto factory_win = create_window(desc, true);
    UMBRA_CHECK(factory_win != nullptr);
    if (factory_win) {
        UMBRA_CHECK(factory_win->is_headless());
        UMBRA_CHECK(factory_win->framebuffer_width() == 800u);
    }
}

void test_vulkan_swapchain_helpers() {
    using namespace umbra::rhi;

    // 1) choose_present_mode
    const std::array<PresentModeKind, 3> all_modes = {
        PresentModeKind::Fifo, PresentModeKind::Mailbox, PresentModeKind::Immediate
    };
    UMBRA_CHECK(choose_present_mode(all_modes, true) == PresentModeKind::Fifo);
    UMBRA_CHECK(choose_present_mode(all_modes, false) == PresentModeKind::Mailbox);

    const std::array<PresentModeKind, 2> fifo_imm = {
        PresentModeKind::Fifo, PresentModeKind::Immediate
    };
    UMBRA_CHECK(choose_present_mode(fifo_imm, false) == PresentModeKind::Immediate);

    // 2) choose_swapchain_extent clamping
    const auto ext_clamped = choose_swapchain_extent(4000u, 100u, 320u, 240u, 1920u, 1080u);
    UMBRA_CHECK(ext_clamped.first == 1920u && ext_clamped.second == 240u);
    const auto ext_normal = choose_swapchain_extent(1280u, 720u, 320u, 240u, 1920u, 1080u);
    UMBRA_CHECK(ext_normal.first == 1280u && ext_normal.second == 720u);

    // 3) choose_swapchain_image_count
    UMBRA_CHECK(choose_swapchain_image_count(2u, 8u) == 3u);
    UMBRA_CHECK(choose_swapchain_image_count(2u, 0u) == 3u); // 0 = unlimited
    UMBRA_CHECK(choose_swapchain_image_count(3u, 3u) == 3u);

    // 4) Safe rejection on HeadlessWindow + move & shutdown safety
    umbra::platform::HeadlessWindow headless{};
    VulkanWindowRenderer renderer;
    UMBRA_CHECK(!renderer.is_initialized());
    UMBRA_CHECK(!renderer.initialize(headless, {}));
    UMBRA_CHECK(!renderer.is_initialized());
    UMBRA_CHECK(!renderer.last_error().empty());

    VulkanWindowRenderer moved = std::move(renderer);
    UMBRA_CHECK(!moved.is_initialized());
    moved.shutdown();
}

void test_wav_and_audio_device() {
    using namespace umbra::audio;

    // 1) ProceduralSfxFactory: all 5 SFX clips valid & non-silent
    const std::array<WavClip, 5> clips = {{
        ProceduralSfxFactory::create_sword_slash(48000u),
        ProceduralSfxFactory::create_heavy_impact(48000u),
        ProceduralSfxFactory::create_perfect_dodge_chime(48000u),
        ProceduralSfxFactory::create_backdash_whoosh(48000u),
        ProceduralSfxFactory::create_warden_slam(48000u)
    }};
    for (const auto& c : clips) {
        UMBRA_CHECK(c.sample_rate == 48000u);
        UMBRA_CHECK(c.channels == 1u);
        UMBRA_CHECK(c.samples.size() > 1000u);
        float peak = 0.0f;
        for (float s : c.samples) {
            peak = std::max(peak, std::abs(s));
        }
        UMBRA_CHECK(peak > 0.05f);
    }

    // 2) Stereo 24kHz save_wav_16bit -> load_wav_file with downmix mono + resampling to 48kHz
    std::vector<float> stereo_24k(480u * 2u, 0.0f);
    for (std::size_t i = 0; i < 480u; ++i) {
        const float v = 0.5f * std::sin(static_cast<float>(i) * 0.15f);
        stereo_24k[i * 2u] = v;
        stereo_24k[i * 2u + 1u] = v * 0.5f;
    }
    const std::filesystem::path tmp_wav =
        std::filesystem::temp_directory_path() / "umbra25d_test_audio.wav";
    UMBRA_CHECK(save_wav_16bit(tmp_wav.string(), stereo_24k, 24000u, 2u).has_value());

    const auto loaded_resampled = load_wav_file(tmp_wav.string(), 48000u, true);
    UMBRA_CHECK(loaded_resampled.has_value());
    if (loaded_resampled.has_value()) {
        UMBRA_CHECK(loaded_resampled->sample_rate == 48000u);
        UMBRA_CHECK(loaded_resampled->channels == 1u);
        UMBRA_CHECK(loaded_resampled->samples.size() >= 900u && loaded_resampled->samples.size() <= 1000u);
    }

    const auto loaded_native = load_wav_file(tmp_wav.string(), 24000u, false);
    UMBRA_CHECK(loaded_native.has_value());
    if (loaded_native.has_value()) {
        UMBRA_CHECK(loaded_native->channels == 2u);
        UMBRA_CHECK(loaded_native->samples.size() == stereo_24k.size());
    }
    std::error_code ec;
    std::filesystem::remove(tmp_wav, ec);

    // 3) Rejection of invalid WAV data
    const std::array<uint8_t, 16> garbage = {'N', 'O', 'P', 'E', 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    UMBRA_CHECK(!load_wav_from_memory(garbage).has_value());

    // 4) AudioDevice deterministic capture + async start/stop
    PositionalMixer2D mixer;
    UMBRA_CHECK(mixer.register_pcm_clip(0u, clips[0].samples));
    UMBRA_CHECK(mixer.submit(AudioCmd::set_listener(0.0f, 0.0f, 10.0f)));
    UMBRA_CHECK(mixer.submit(AudioCmd::play_pcm(0u, -2.0f, 0.0f, 0.9f, 1.0f)));

    AudioDeviceConfig cfg{};
    cfg.sample_rate = 48000u;
    cfg.frames_per_buffer = 256u;
    cfg.prefer_null_device = true;
    AudioDevice dev(mixer, cfg);

    std::vector<float> cap;
    const uint32_t pumped = dev.pump_frames_deterministic(1024u, &cap);
    UMBRA_CHECK(pumped == 1024u);
    UMBRA_CHECK(cap.size() == 1024u * 2u);
    double energy = 0.0;
    for (float s : cap) {
        energy += static_cast<double>(s) * s;
    }
    UMBRA_CHECK(energy > 0.01);

    // Async thread start() -> mix -> stop()
    UMBRA_CHECK(dev.start());
    UMBRA_CHECK(dev.is_running());
    const uint64_t before = dev.frames_mixed();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    dev.stop();
    UMBRA_CHECK(!dev.is_running());
    UMBRA_CHECK(dev.frames_mixed() > before);
}

#if defined(UMBRA_SAMPLE_MODULE_PATH)
void test_scripting_hot_reload() {
    using namespace umbra::scripting;

    struct MirrorSampleState {
        std::uint32_t rooms_entered = 0u;
        std::uint32_t enemies_defeated = 0u;
        std::uint32_t perfect_dodges = 0u;
        std::uint32_t reload_generations = 0u;
        std::uint8_t boss_enraged = 0u;
    };

    struct TestHostSink {
        int logs = 0;
        int sparks_calls = 0;
        int sfx_calls = 0;
        int portals_unlocked = 0;
        std::string last_banner;
    } sink;

    UmbraScriptHostServices host{};
    host.user_data = &sink;
    host.log_msg = [](void* ud, const char*) { ++static_cast<TestHostSink*>(ud)->logs; };
    host.emit_sparks = [](void* ud, float, float, std::uint32_t) { ++static_cast<TestHostSink*>(ud)->sparks_calls; };
    host.play_sfx = [](void* ud, std::uint16_t, float, float) { ++static_cast<TestHostSink*>(ud)->sfx_calls; };
    host.show_banner = [](void* ud, const char* txt) {
        if (txt != nullptr) {
            static_cast<TestHostSink*>(ud)->last_banner = txt;
        }
    };
    host.unlock_room_portal = [](void* ud, std::uint32_t) { ++static_cast<TestHostSink*>(ud)->portals_unlocked; };

    HotReloadModule mod;
    UMBRA_CHECK(mod.load(UMBRA_SAMPLE_MODULE_PATH, host));
    UMBRA_CHECK(mod.is_loaded());
    UMBRA_CHECK(mod.module_name() == "umbra_sample_module");
    UMBRA_CHECK(mod.reload_count() == 0u);

    RoomScriptEngine engine;
    engine.attach_module(&mod);

    engine.emit({UmbraScriptEventKind::OnEnterRoom, 0u, 0u, 0.0f, 0.0f, 0.0f}, host);
    UMBRA_CHECK(sink.last_banner == "THE MOONLIT NAVE");

    engine.emit({UmbraScriptEventKind::OnEnemyDefeated, 0u, 2u, 1.0f, -1.0f, 0.0f}, host);
    UMBRA_CHECK(sink.portals_unlocked == 0);
    engine.emit({UmbraScriptEventKind::OnEnemyDefeated, 0u, 2u, 2.0f, -1.0f, 0.0f}, host);
    UMBRA_CHECK(sink.portals_unlocked == 1);

    engine.emit({UmbraScriptEventKind::OnPerfectDodge, 0u, 0u, 0.0f, 0.0f, 0.0f}, host);
    UMBRA_CHECK(sink.last_banner == "PERFECT DODGE!");

    engine.emit({UmbraScriptEventKind::OnBossPhase, 2u, 2u, 3.0f, -1.0f, 0.0f}, host);
    UMBRA_CHECK(sink.last_banner == "ASHEN SOVEREIGN - PHASE II");
    UMBRA_CHECK(sink.sparks_calls >= 4);
    UMBRA_CHECK(sink.sfx_calls >= 3);

    // Verify 64B-aligned persistent state before and after force_reload()
    const auto st_before = mod.persistent_state();
    UMBRA_CHECK(st_before.size() >= sizeof(MirrorSampleState));
    UMBRA_CHECK((reinterpret_cast<std::uintptr_t>(st_before.data()) % 64u) == 0u);

    UMBRA_CHECK(mod.force_reload(host));
    UMBRA_CHECK(mod.reload_count() == 1u);

    const auto st_after = mod.persistent_state();
    UMBRA_CHECK(st_after.size() >= sizeof(MirrorSampleState));
    MirrorSampleState snap{};
    std::memcpy(&snap, st_after.data(), sizeof(snap));
    UMBRA_CHECK(snap.rooms_entered == 1u);
    UMBRA_CHECK(snap.enemies_defeated == 2u);
    UMBRA_CHECK(snap.perfect_dodges == 1u);
    UMBRA_CHECK(snap.reload_generations == 1u);
    UMBRA_CHECK(snap.boss_enraged == 1u);

    // RoomScriptEngine::schedule_after_ticks
    int listener_hits = 0;
    engine.add_listener([&listener_hits](const UmbraScriptEvent& ev, const UmbraScriptHostServices&) {
        if (ev.kind == UmbraScriptEventKind::OnCheckpoint) {
            ++listener_hits;
        }
    });
    UMBRA_CHECK(engine.schedule_after_ticks(3u, {UmbraScriptEventKind::OnCheckpoint, 1u, 0u, 0.0f, 0.0f, 0.0f}));
    UMBRA_CHECK(engine.pending_count() == 1u);
    engine.tick(host);
    engine.tick(host);
    UMBRA_CHECK(listener_hits == 0);
    engine.tick(host);
    UMBRA_CHECK(listener_hits == 1);
    UMBRA_CHECK(engine.pending_count() == 0u);
    UMBRA_CHECK(sink.last_banner == "CHECKPOINT LIT");
}
#endif

void test_game_systems() {
    using namespace umbra::game;

    // 1) WorldMap 3-room campaign: locked/unlocked portals & checkpoint
    WorldMap map = WorldMap::create_default_castle_campaign();
    UMBRA_CHECK(map.rooms().size() == 3u);
    UMBRA_CHECK(map.current_room_id() == 0u);
    UMBRA_CHECK(map.current_room().visited);

    // Locked east portal in Room 0 stays blocked until room is cleared
    const auto& r0_portals = map.current_room().portals;
    UMBRA_CHECK(!r0_portals.empty());
    if (!r0_portals.empty()) {
        const auto p_center = r0_portals[0].trigger.center();
        if (r0_portals[0].locked_until_clear) {
            UMBRA_CHECK(!map.check_portal_transition(p_center).has_value());
            map.mark_room_cleared(0u);
        }
        const auto tr = map.check_portal_transition(p_center);
        UMBRA_CHECK(tr.has_value());
        if (tr.has_value()) {
            UMBRA_CHECK(map.enter_room(tr->target_room_id));
            UMBRA_CHECK(map.current_room_id() == 1u);
        }
    }
    if (const auto& cp = map.current_room().checkpoint; cp.has_value()) {
        UMBRA_CHECK(map.try_activate_checkpoint(cp->pos));
        UMBRA_CHECK(!map.try_activate_checkpoint(cp->pos)); // already activated
    }

    // 2) CRC32 IEEE 802.3 standard test vector ("123456789" -> 0xCBF43926)
    const std::string vec_str = "123456789";
    const std::span<const uint8_t> vec_bytes(
        reinterpret_cast<const uint8_t*>(vec_str.data()), vec_str.size());
    UMBRA_CHECK(compute_crc32(vec_bytes) == 0xCBF43926u);

    // 3) .usave round-trip + tamper rejection
    const SaveData save = capture_save(map, {1.5f, -1.7f}, 85.0f, 100.0f, 4u, 2u, false);
    const std::filesystem::path tmp_save =
        std::filesystem::temp_directory_path() / "umbra25d_test_campaign.usave";
    UMBRA_CHECK(save_game_file(tmp_save.string(), save).has_value());
    const auto loaded_save = load_game_file(tmp_save.string());
    UMBRA_CHECK(loaded_save.has_value());
    if (loaded_save.has_value()) {
        UMBRA_CHECK(loaded_save->current_room_id == save.current_room_id);
        UMBRA_CHECK(loaded_save->enemies_defeated == 4u);
        UMBRA_CHECK(loaded_save->perfect_dodges == 2u);
        UMBRA_CHECK_NEAR(loaded_save->player_hp, 85.0f, 1e-4f);

        WorldMap restored = WorldMap::create_default_castle_campaign();
        apply_save(restored, *loaded_save);
        UMBRA_CHECK(restored.current_room_id() == save.current_room_id);
    }

    std::string tampered = serialize_save_text(save);
    const std::size_t hp_pos = tampered.find("player_hp = 85");
    UMBRA_CHECK(hp_pos != std::string::npos);
    if (hp_pos != std::string::npos) {
        tampered[hp_pos + 12u] = '9'; // tamper 85 -> 95 without updating CRC32
        UMBRA_CHECK(!deserialize_save_text(tampered).has_value());
    }
    std::error_code ec;
    std::filesystem::remove(tmp_save, ec);

    // 4) Boss AI Phase 1 -> Phase 2 transition at <= 50% HP
    BossState boss{};
    umbra::physics::CharacterState2D boss_body{};
    boss_body.pos = {4.0f, -1.4f};
    boss_body.facing = -1;
    umbra::combat::Hurtbox2D boss_hb{};
    boss_hb.hp = 180.0f;
    boss_hb.max_hp = 180.0f;

    const auto step_p1 = update_boss_ai(boss, boss_body, boss_hb, {0.0f, -1.7f});
    UMBRA_CHECK(!step_p1.entered_phase_2);
    UMBRA_CHECK(boss.phase == 1u);

    boss_hb.hp = 85.0f; // <= 50%
    const auto step_p2 = update_boss_ai(boss, boss_body, boss_hb, {0.0f, -1.7f});
    UMBRA_CHECK(step_p2.entered_phase_2);
    UMBRA_CHECK(step_p2.trigger_shockwave_vfx);
    UMBRA_CHECK(boss.phase == 2u && boss.enraged());

    // 5) Validate all 3 real campaign .uscene files
    const std::array<const char*, 3> campaign_scenes = {
        "assets/scenes/01_cathedral_nave.uscene",
        "assets/scenes/02_bell_tower.uscene",
        "assets/scenes/03_throne_of_ash.uscene"
    };
    const std::filesystem::path repo_root = std::filesystem::path(__FILE__).parent_path().parent_path();
    for (const char* rel : campaign_scenes) {
        std::filesystem::path p(rel);
        if (!std::filesystem::exists(p)) {
            p = std::filesystem::path("../..") / rel;
        }
        if (!std::filesystem::exists(p)) {
            p = repo_root / rel;
        }
        UMBRA_CHECK(std::filesystem::exists(p));
        const auto sc = umbra::scene::load_scene_file(p.string());
        UMBRA_CHECK(sc.has_value());
        if (sc.has_value()) {
            UMBRA_CHECK(!sc->platforms.empty());
            UMBRA_CHECK(!sc->lights.empty());
            UMBRA_CHECK(!sc->enemies.empty());
        }
    }
}

void test_hud_renderer() {
    using namespace umbra::rhi;

    constexpr uint32_t kW = 320u;
    constexpr uint32_t kH = 180u;
    std::vector<uint8_t> rgb(kW * kH * 3u, 16u);

    HudState hud{};
    hud.player_hp = 72.0f;
    hud.player_max_hp = 100.0f;
    hud.combo_count = 7u;
    hud.perfect_dodges = 2u;
    hud.room_name = "SANCTUM OF ASH";
    hud.boss_active = true;
    hud.boss_name = "ASHEN SOVEREIGN";
    hud.boss_hp = 78.0f;
    hud.boss_max_hp = 180.0f;
    hud.boss_phase = 2u;
    hud.banner_text = "ASHEN SOVEREIGN - PHASE II";
    hud.banner_alpha = 1.0f;
    hud.minimap_rooms = {
        {0, 0, true, false, true, false, false},
        {1, 0, true, false, true, true, false},
        {2, 0, true, true, false, false, true}
    };

    HudRenderer::composite_rgb8(rgb, kW, kH, hud);
    std::size_t modified_pixels = 0u;
    for (std::size_t i = 0; i < rgb.size(); i += 3u) {
        if (rgb[i] != 16u || rgb[i + 1u] != 16u || rgb[i + 2u] != 16u) {
            ++modified_pixels;
        }
    }
    UMBRA_CHECK(modified_pixels > 2000u);

    const std::filesystem::path tmp_ppm =
        std::filesystem::temp_directory_path() / "umbra25d_test_hud.ppm";
    UMBRA_CHECK(HudRenderer::save_rgb8_ppm(tmp_ppm.string(), rgb, kW, kH));
    UMBRA_CHECK(std::filesystem::exists(tmp_ppm) && std::filesystem::file_size(tmp_ppm) > kW * kH * 3u);
    std::error_code ec;
    std::filesystem::remove(tmp_ppm, ec);
}

#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
void test_editor_overlay() {
    using namespace umbra::editor;

    EditorDocument doc = EditorDocument::make_gothic_cathedral_sample();
    const bool initial_snap = doc.snap_enabled();
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, 'g'));
    UMBRA_CHECK(doc.snap_enabled() != initial_snap);
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, 'g'));

    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, ']'));
    UMBRA_CHECK(doc.selection().valid());
    const Selection sel_after_next = doc.selection();
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, 'd')); // nudge right
    UMBRA_CHECK(doc.can_undo());
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, 'z')); // undo
    UMBRA_CHECK(doc.can_redo());
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, 'y')); // redo
    UMBRA_CHECK(EditorOverlay::handle_shortcut(doc, '['));
    (void)sel_after_next;

    constexpr uint32_t kW = 320u;
    constexpr uint32_t kH = 180u;
    std::vector<uint8_t> rgb(kW * kH * 3u, 10u);
    EditorOverlayConfig cfg{};
    cfg.viewport_world_height = 8.4f;
    EditorOverlay::composite_rgb8(rgb, kW, kH, doc, {0.0f, 0.0f}, cfg);

    std::size_t modified = 0u;
    for (std::size_t i = 0; i < rgb.size(); i += 3u) {
        if (rgb[i] != 10u || rgb[i + 1u] != 10u || rgb[i + 2u] != 10u) {
            ++modified;
        }
    }
    UMBRA_CHECK(modified > 3000u);
}
#endif

[[nodiscard]] std::filesystem::path test_repo_root() {
    return std::filesystem::path(__FILE__).parent_path().parent_path();
}

void test_png_codec() {
    using namespace umbra::assets;

    // 1) Bit-exact RGBA8 encode -> decode round-trip
    constexpr uint32_t kW = 37u;
    constexpr uint32_t kH = 29u;
    std::vector<uint8_t> rgba(kW * kH * 4u, 0u);
    for (uint32_t y = 0u; y < kH; ++y) {
        for (uint32_t x = 0u; x < kW; ++x) {
            const std::size_t idx = (static_cast<std::size_t>(y) * kW + x) * 4u;
            rgba[idx + 0u] = static_cast<uint8_t>((x * 7u + y * 3u) & 0xFFu);
            rgba[idx + 1u] = static_cast<uint8_t>((y * 11u + 23u) & 0xFFu);
            rgba[idx + 2u] = static_cast<uint8_t>(((x ^ y) * 13u) & 0xFFu);
            rgba[idx + 3u] = static_cast<uint8_t>((x + y) % 5u == 0u ? 0u : 255u);
        }
    }

    const auto encoded = encode_png_rgba8(kW, kH, rgba);
    UMBRA_CHECK(encoded.has_value());
    if (encoded.has_value()) {
        const auto decoded = load_png_from_memory(*encoded);
        UMBRA_CHECK(decoded.has_value());
        if (decoded.has_value()) {
            UMBRA_CHECK(decoded->width == kW && decoded->height == kH);
            UMBRA_CHECK(decoded->pixels == rgba);
        }

        // Corrupted CRC rejection
        std::vector<uint8_t> bad_crc = *encoded;
        if (bad_crc.size() > 30u) {
            bad_crc[29u] ^= 0x5Au;
            UMBRA_CHECK(!load_png_from_memory(bad_crc).has_value());
        }
    }

    // 2) Real PNG decoding from repo asset (docs/images/baked_hunter_channels.png -> 672x588)
    const std::filesystem::path real_png =
        test_repo_root() / "docs" / "images" / "baked_hunter_channels.png";
    UMBRA_CHECK(std::filesystem::exists(real_png));
    const auto real_img = load_png_file(real_png.string());
    UMBRA_CHECK(real_img.has_value());
    if (real_img.has_value()) {
        UMBRA_CHECK(real_img->width == 672u && real_img->height == 588u);
        UMBRA_CHECK(real_img->pixels.size() == 672u * 588u * 4u);
    }

    // 3) 4-channel MultiLayerSprite25D PNG round-trip
    const auto orig = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(48u, 72u, 0.25f, true);
    const std::filesystem::path prefix =
        std::filesystem::temp_directory_path() / "umbra25d_test_sprite_png";
    UMBRA_CHECK(save_multilayer_sprite_png(orig, prefix.string()).has_value());

    const auto reloaded = load_multilayer_sprite_png(
        prefix.string() + "_albedo.png",
        prefix.string() + "_normal.png",
        prefix.string() + "_drmo.png",
        prefix.string() + "_emissive.png");
    UMBRA_CHECK(reloaded.has_value());
    if (reloaded.has_value()) {
        UMBRA_CHECK(reloaded->valid());
        UMBRA_CHECK(reloaded->width == orig.width && reloaded->height == orig.height);
        std::size_t opaque = 0u;
        for (const auto& px : reloaded->albedo_rgba) {
            if (px.w > 0.5f) {
                ++opaque;
            }
        }
        UMBRA_CHECK(opaque > 250u);
    }

    std::error_code ec;
    std::filesystem::remove(prefix.string() + "_albedo.png", ec);
    std::filesystem::remove(prefix.string() + "_normal.png", ec);
    std::filesystem::remove(prefix.string() + "_drmo.png", ec);
    std::filesystem::remove(prefix.string() + "_emissive.png", ec);
}

void test_tiled_loader() {
    using namespace umbra::scene;

    const std::filesystem::path tmj_path =
        test_repo_root() / "assets" / "scenes" / "sample_tiled_crypt.tmj";
    UMBRA_CHECK(std::filesystem::exists(tmj_path));

    const auto loaded = load_tiled_tmj_file(tmj_path.string());
    UMBRA_CHECK(loaded.has_value());
    if (!loaded.has_value()) {
        return;
    }
    const SceneDescriptor& sc = *loaded;
    UMBRA_CHECK(!sc.platforms.empty());
    UMBRA_CHECK(!sc.slopes.empty());
    UMBRA_CHECK(!sc.pillars.empty());
    UMBRA_CHECK(!sc.lights.empty());
    UMBRA_CHECK(!sc.enemies.empty());
    UMBRA_CHECK(std::isfinite(sc.player_spawn.x) && std::isfinite(sc.player_spawn.y));

#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
    umbra::editor::EditorDocument doc(sc);
    const auto rep = doc.validate();
    UMBRA_CHECK(rep.ok);
    UMBRA_CHECK(rep.errors.empty());
#endif
}

void test_bgm_streamer() {
    using namespace umbra::audio;

    // 1) Procedural gothic cathedral BGM: continuous loop + non-zero RMS + finite samples
    BgmStreamer bgm(48000u);
    bgm.set_volume(0.65f);
    bgm.load_procedural_cathedral_bgm(48000u, 0.0f);
    UMBRA_CHECK(bgm.is_playing());
    UMBRA_CHECK(!bgm.track_name().empty());

    std::vector<float> buf(2048u * 2u, 0.0f);
    double sq_sum = 0.0;
    bool all_finite = true;
    for (int block = 0; block < 4; ++block) {
        std::fill(buf.begin(), buf.end(), 0.0f);
        bgm.mix_additive_stereo(buf, 48000u);
        for (float s : buf) {
            if (!std::isfinite(s)) {
                all_finite = false;
            }
            sq_sum += static_cast<double>(s) * s;
        }
    }
    const double rms = std::sqrt(sq_sum / static_cast<double>(buf.size() * 4u));
    UMBRA_CHECK(all_finite);
    UMBRA_CHECK(rms > 0.01);

    // 2) Cross-fade to a temporary .wav track
    std::vector<float> wav_lr(2400u * 2u, 0.0f);
    for (std::size_t i = 0; i < 2400u; ++i) {
        const float v = 0.4f * std::sin(static_cast<float>(i) * 0.08f);
        wav_lr[i * 2u] = v;
        wav_lr[i * 2u + 1u] = v;
    }
    const std::filesystem::path tmp_wav =
        std::filesystem::temp_directory_path() / "umbra25d_test_bgm.wav";
    UMBRA_CHECK(save_wav_16bit(tmp_wav.string(), wav_lr, 48000u, 2u).has_value());
    UMBRA_CHECK(bgm.crossfade_to_track(tmp_wav.string(), 0.10f).has_value());

    std::fill(buf.begin(), buf.end(), 0.0f);
    bgm.mix_additive_stereo(buf, 48000u);
    double fade_energy = 0.0;
    for (float s : buf) {
        fade_energy += static_cast<double>(s) * s;
    }
    UMBRA_CHECK(fade_energy > 0.01);
    std::error_code ec;
    std::filesystem::remove(tmp_wav, ec);

    // 3) AudioDevice::attach_bgm mixing BGM + positional SFX together
    PositionalMixer2D mixer;
    const WavClip sfx = ProceduralSfxFactory::create_sword_slash(48000u);
    UMBRA_CHECK(mixer.register_pcm_clip(0u, sfx.samples));
    UMBRA_CHECK(mixer.submit(AudioCmd::set_listener(0.0f, 0.0f, 10.0f)));
    UMBRA_CHECK(mixer.submit(AudioCmd::play_pcm(0u, 1.5f, 0.0f, 0.85f, 1.0f)));

    AudioDeviceConfig dev_cfg{};
    dev_cfg.sample_rate = 48000u;
    dev_cfg.frames_per_buffer = 256u;
    dev_cfg.prefer_null_device = true;
    AudioDevice dev(mixer, dev_cfg);
    dev.attach_bgm(&bgm);
    UMBRA_CHECK(dev.attached_bgm() == &bgm);

    std::vector<float> mixed_cap;
    const uint32_t pumped = dev.pump_frames_deterministic(1024u, &mixed_cap);
    UMBRA_CHECK(pumped == 1024u && mixed_cap.size() == 2048u);
    double combined_energy = 0.0;
    for (float s : mixed_cap) {
        combined_energy += static_cast<double>(s) * s;
    }
    UMBRA_CHECK(combined_energy > 0.05);
    dev.attach_bgm(nullptr);

    // 4) Ogg support query & clean rejection of corrupted .ogg buffer
#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG
    UMBRA_CHECK(BgmStreamer::has_ogg_support());
#endif
    const std::array<uint8_t, 16> bad_ogg = {'O', 'g', 'g', 'S', 0xFF, 0xFE, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    UMBRA_CHECK(!bgm.load_ogg_from_memory(bad_ogg, "corrupt.ogg").has_value());
}

void test_hud_and_editor_rgba8() {
    using namespace umbra::rhi;

    constexpr uint32_t kW = 320u;
    constexpr uint32_t kH = 180u;
    std::vector<uint8_t> rgba(kW * kH * 4u, 0u);

    HudState hud{};
    hud.player_hp = 80.0f;
    hud.player_max_hp = 100.0f;
    hud.combo_count = 5u;
    hud.perfect_dodges = 1u;
    hud.room_name = "THRONE OF ASH";
    hud.boss_active = true;
    hud.boss_name = "ASHEN SOVEREIGN";
    hud.boss_hp = 66.0f;
    hud.boss_max_hp = 180.0f;
    hud.boss_phase = 2u;
    hud.banner_text = "ASHEN SOVEREIGN - PHASE II";
    hud.banner_alpha = 1.0f;
    hud.minimap_rooms = {
        {0, 0, true, false, true, false, false},
        {1, 0, true, false, true, true, false},
        {2, 0, true, true, false, false, true}
    };

    HudRenderer::rasterize_rgba8(rgba, kW, kH, hud);
    std::size_t transparent_px = 0u;
    std::size_t hud_px = 0u;
    for (std::size_t i = 3u; i < rgba.size(); i += 4u) {
        if (rgba[i] == 0u) {
            ++transparent_px;
        } else {
            ++hud_px;
        }
    }
    UMBRA_CHECK(transparent_px > 10000u);
    UMBRA_CHECK(hud_px > 2000u);

#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
    std::fill(rgba.begin(), rgba.end(), uint8_t{0u});
    const auto doc = umbra::editor::EditorDocument::make_gothic_cathedral_sample();
    umbra::editor::EditorOverlayConfig cfg{};
    cfg.viewport_world_height = 8.4f;
    umbra::editor::EditorOverlay::rasterize_rgba8(rgba, kW, kH, doc, {0.0f, 0.0f}, cfg);
    std::size_t ed_transparent = 0u;
    std::size_t ed_opaque = 0u;
    for (std::size_t i = 3u; i < rgba.size(); i += 4u) {
        if (rgba[i] == 0u) {
            ++ed_transparent;
        } else {
            ++ed_opaque;
        }
    }
    UMBRA_CHECK(ed_transparent > 10000u);
    UMBRA_CHECK(ed_opaque > 2000u);
#endif
}

void test_audit_v111_hardening() {
    const float kNanF = std::numeric_limits<float>::quiet_NaN();
    const float kInfF = std::numeric_limits<float>::infinity();
    const double kNanD = std::numeric_limits<double>::quiet_NaN();
    const double kInfD = std::numeric_limits<double>::infinity();

    // 1) TiledLoader: objectgroup missing "x"/"y" (no SIGSEGV) + absurd dimensions rejected without overflow
    {
        using namespace umbra::scene;

        const char* missing_xy_tmj = R"({
            "width": 4,
            "height": 4,
            "tilewidth": 32,
            "tileheight": 32,
            "layers": [
                {
                    "type": "objectgroup",
                    "name": "entities",
                    "objects": [
                        { "name": "spawn", "type": "player_spawn" },
                        { "name": "plat", "type": "platform", "width": 64, "height": 16 },
                        { "name": "torch", "type": "light" },
                        { "name": "slope", "type": "slope", "polyline": [{}, {"x": 32}] }
                    ]
                }
            ]
        })";
        const auto ok_res = load_tiled_tmj_text(missing_xy_tmj);
        UMBRA_CHECK(ok_res.has_value());
        if (ok_res.has_value()) {
            UMBRA_CHECK(ok_res->platforms.size() == 1u);
            UMBRA_CHECK(ok_res->lights.size() == 1u);
            UMBRA_CHECK(ok_res->slopes.size() == 1u);
            UMBRA_CHECK(std::isfinite(ok_res->player_spawn.x) && std::isfinite(ok_res->player_spawn.y));
        }

        const char* absurd_dim_tmj = R"({
            "width": 1000000,
            "height": 1000000,
            "tilewidth": 1000000,
            "tileheight": 1000000,
            "layers": []
        })";
        const auto bad_dim_res = load_tiled_tmj_text(absurd_dim_tmj);
        UMBRA_CHECK(!bad_dim_res.has_value());
    }

    // 2) GltfLoader: path traversal URIs & absurd accessor.count rejected safely without OOM
    {
        using namespace umbra::assets;

        auto load_json_str = [](std::string_view json, std::string_view base_dir) {
            const std::span<const uint8_t> bytes{
                reinterpret_cast<const uint8_t*>(json.data()),
                json.size()
            };
            return load_gltf_from_memory(bytes, base_dir);
        };

        const char* traversal_rel_gltf = R"({
            "asset": { "version": "2.0" },
            "buffers": [ { "uri": "../secret.bin", "byteLength": 16 } ]
        })";
        UMBRA_CHECK(!load_json_str(traversal_rel_gltf, "/tmp").has_value());

        const char* traversal_abs_gltf = R"({
            "asset": { "version": "2.0" },
            "buffers": [ { "uri": "/etc/passwd", "byteLength": 16 } ]
        })";
        UMBRA_CHECK(!load_json_str(traversal_abs_gltf, "/tmp").has_value());

        const char* oom_accessor_gltf = R"({
            "asset": { "version": "2.0" },
            "buffers": [ { "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAA", "byteLength": 12 } ],
            "bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 12 } ],
            "accessors": [
                { "bufferView": 0, "componentType": 5126, "count": 100000000, "type": "VEC3" }
            ],
            "meshes": [
                { "primitives": [ { "attributes": { "POSITION": 0 } } ] }
            ]
        })";
        UMBRA_CHECK(!load_json_str(oom_accessor_gltf, {}).has_value());
    }

    // 3) PngCodec: synthetic 16384x16384 IHDR OOM bomb rejected cleanly with std::unexpected
    {
        using namespace umbra::assets;

        auto append_be32 = [](std::vector<uint8_t>& dst, uint32_t v) {
            dst.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>(v & 0xFFu));
        };
        auto append_chunk = [&](std::vector<uint8_t>& dst, const char type[4], std::span<const uint8_t> payload) {
            append_be32(dst, static_cast<uint32_t>(payload.size()));
            const std::size_t type_start = dst.size();
            dst.insert(dst.end(), type, type + 4);
            dst.insert(dst.end(), payload.begin(), payload.end());
            const uint32_t crc = umbra::game::compute_crc32(
                std::span<const uint8_t>(dst.data() + type_start, dst.size() - type_start));
            append_be32(dst, crc);
        };

        std::vector<uint8_t> png_bomb = {0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
        std::vector<uint8_t> ihdr;
        append_be32(ihdr, 16384u); // width
        append_be32(ihdr, 16384u); // height
        ihdr.push_back(8u);        // bit depth
        ihdr.push_back(6u);        // RGBA
        ihdr.push_back(0u);        // compression
        ihdr.push_back(0u);        // filter
        ihdr.push_back(0u);        // interlace
        append_chunk(png_bomb, "IHDR", ihdr);
        append_chunk(png_bomb, "IEND", {});

        const auto png_res = load_png_from_memory(png_bomb);
        UMBRA_CHECK(!png_res.has_value());
    }

    // 4) NaN/Inf sanitization across Core, Physics, Audio, Art, SkinnedAnimator & SceneSerializer
    {
        // 4a) FixedClock
        umbra::core::FixedClock clock(umbra::core::kFixedDt, 4u);
        clock.accumulate(0.004);
        const double acc_before = clock.accumulator();
        clock.accumulate(kNanD);
        clock.accumulate(kInfD);
        clock.accumulate(-kInfD);
        UMBRA_CHECK(std::isfinite(clock.accumulator()));
        UMBRA_CHECK_NEAR(clock.accumulator(), acc_before, 1e-12);
        UMBRA_CHECK(std::isfinite(clock.alpha()) && clock.alpha() >= 0.0 && clock.alpha() <= 1.0);

        umbra::core::FixedClock bad_clock(kNanD, 0u);
        UMBRA_CHECK(std::isfinite(bad_clock.fixed_dt()) && bad_clock.fixed_dt() > 0.0);

        // 4b) PhysicsWorld2D::step_character & SpatialHashGrid
        umbra::physics::PhysicsWorld2D world(2.0f, 32u);
        world.add_box({-10.0f, -2.0f, 10.0f, 0.0f}, false);
        world.rebuild_broadphase();

        umbra::physics::CharacterState2D ch{};
        ch.pos = {1.0f, 1.5f};
        ch.prev_pos = ch.pos;
        umbra::physics::CharacterInput nan_in{};
        nan_in.move_x = kNanF;
        umbra::physics::SoTNTuning tuning{};
        world.step_character(ch, nan_in, tuning, kNanF);
        world.step_character(ch, nan_in, tuning, kInfF);
        UMBRA_CHECK(std::isfinite(ch.pos.x) && std::isfinite(ch.pos.y));
        UMBRA_CHECK(std::isfinite(ch.vel.x) && std::isfinite(ch.vel.y));

        umbra::physics::SpatialHashGrid grid(2.0f, 64u, 16u);
        const std::array<umbra::math::Aabb2D, 3> bodies = {{
            {0.0f, 0.0f, 1.0f, 1.0f},
            {kNanF, 0.0f, 1.0f, 1.0f},
            {-kInfF, -kInfF, kInfF, kInfF}
        }};
        grid.clear_and_build(bodies);
        std::vector<uint32_t> hits;
        grid.query_aabb({kNanF, kNanF, 2.0f, 2.0f}, hits);
        UMBRA_CHECK(hits.empty());
        grid.query_aabb({-kInfF, 0.0f, kInfF, 1.0f}, hits);
        UMBRA_CHECK(hits.empty());
        grid.query_aabb({0.25f, 0.25f, 0.75f, 0.75f}, hits);
        UMBRA_CHECK(hits.size() == 1u && hits[0] == 0u);

        // 4c) Audio2D PositionalMixer2D with NaN/Inf pitch_hz & params
        umbra::audio::PositionalMixer2D mixer;
        const std::array<float, 32> pcm_clip = {
            0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.75f, 0.5f, 0.25f,
            0.0f, -0.25f, -0.5f, -0.75f, -1.0f, -0.75f, -0.5f, -0.25f,
            0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.75f, 0.5f, 0.25f,
            0.0f, -0.25f, -0.5f, -0.75f, -1.0f, -0.75f, -0.5f, -0.25f
        };
        UMBRA_CHECK(mixer.register_pcm_clip(0u, pcm_clip));
        UMBRA_CHECK(mixer.submit(umbra::audio::AudioCmd::play_sfx(kInfF, kNanF, kNanF, kNanF, kNanF)));
        UMBRA_CHECK(mixer.submit(umbra::audio::AudioCmd::play_pcm(0u, kNanF, 0.0f, 1.0f, kNanF)));
        UMBRA_CHECK(mixer.submit(umbra::audio::AudioCmd::play_pcm(0u, 0.0f, 0.0f, 1.0f, kInfF)));
        std::array<float, 512> mix_buf{};
        mixer.mix_stereo(mix_buf, 48000u);
        bool all_audio_finite = true;
        for (float s : mix_buf) {
            if (!std::isfinite(s)) {
                all_audio_finite = false;
                break;
            }
        }
        UMBRA_CHECK(all_audio_finite);

        // 4d) MultiLayerSprite25D::sample_nearest(NaN, Inf)
        const auto spr = umbra::art::ProceduralArtFactory::create_shadow_hunter_sprite(16u, 16u, 0.0f, false);
        const auto smp1 = spr.sample_nearest(kNanF, kInfF);
        const auto smp2 = spr.sample_nearest(-kInfF, kNanF);
        UMBRA_CHECK(std::isfinite(smp1.albedo_rgba.x) && std::isfinite(smp1.albedo_rgba.w));
        UMBRA_CHECK(std::isfinite(smp1.normal_xyz.x) && std::isfinite(smp1.normal_xyz.z));
        UMBRA_CHECK(std::isfinite(smp2.drmo.x) && std::isfinite(smp2.emissive_rgb.x));

        // 4e) SkinnedAnimator with NaN time_sec and parent->child->parent cycle
        auto check_pose_finite = [](const umbra::art::EvaluatedPose& pose) {
            for (const auto& mat : pose.bone_palette) {
                for (float v : mat.m) {
                    if (!std::isfinite(v)) {
                        return false;
                    }
                }
            }
            return true;
        };

        const auto valid_model = umbra::assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
        umbra::art::EvaluatedPose nan_pose{};
        umbra::art::SkinnedAnimator::evaluate_clip(valid_model, 0u, kNanF, true, nan_pose);
        UMBRA_CHECK(!nan_pose.bone_palette.empty());
        UMBRA_CHECK(check_pose_finite(nan_pose));

        umbra::assets::GltfModel cyclic_model{};
        umbra::assets::SkeletonJoint ja{};
        ja.name = "joint_a";
        ja.parent = 1;
        umbra::assets::SkeletonJoint jb{};
        jb.name = "joint_b";
        jb.parent = 0;
        cyclic_model.joints.push_back(ja);
        cyclic_model.joints.push_back(jb);
        umbra::assets::AnimationClip clip{};
        clip.name = "cycle_clip";
        clip.duration = 1.0f;
        cyclic_model.clips.push_back(clip);

        umbra::art::EvaluatedPose cyclic_pose{};
        umbra::art::SkinnedAnimator::evaluate_bind_pose(cyclic_model, cyclic_pose);
        UMBRA_CHECK(cyclic_pose.bone_palette.size() == 2u && check_pose_finite(cyclic_pose));
        umbra::art::SkinnedAnimator::evaluate_clip(cyclic_model, 0u, kNanF, true, cyclic_pose);
        UMBRA_CHECK(cyclic_pose.bone_palette.size() == 2u && check_pose_finite(cyclic_pose));

        // 4f) SceneSerializer with NaN/Inf produces valid JSON with no "nan"/"inf"
        umbra::scene::SceneDescriptor nan_scene{};
        nan_scene.name = "finite_guard_scene";
        nan_scene.player_spawn = {kNanF, kInfF};
        nan_scene.platforms.push_back({kNanF, -1.0f, 4.0f, kInfF, false});
        nan_scene.lights.push_back({{kNanF, 1.0f, 0.5f}, {1.0f, kInfF, 0.5f}, kNanF, kInfF});
        const std::string json = umbra::scene::serialize_scene_json(nan_scene);
        std::string lower_json;
        lower_json.reserve(json.size());
        for (char c : json) {
            lower_json.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        UMBRA_CHECK(!json.empty() && json.front() == '{');
        UMBRA_CHECK(lower_json.find("nan") == std::string::npos);
        UMBRA_CHECK(lower_json.find("inf") == std::string::npos);
    }

    // 5) Real Concurrency Stress under TSan
    {
        // 5a) BgmStreamer + AudioDevice (NullCapture): rapid procedural swaps + attach/detach while RT thread mixes
        umbra::audio::PositionalMixer2D mixer;
        umbra::audio::BgmStreamer bgm(48000u);
        bgm.load_procedural_cathedral_bgm(48000u, 0.0f);

        umbra::audio::AudioDeviceConfig cfg{};
        cfg.sample_rate = 48000u;
        cfg.frames_per_buffer = 128u;
        cfg.prefer_null_device = true;
        umbra::audio::AudioDevice dev(mixer, cfg);
        dev.attach_bgm(&bgm);
        UMBRA_CHECK(dev.start());

        for (int iter = 0; iter < 32; ++iter) {
            if ((iter % 4) == 0) {
                bgm.load_procedural_cathedral_bgm(48000u, 0.02f);
            } else {
                bgm.crossfade_to_procedural_cathedral(0.03f, 48000u);
            }
            bgm.set_volume(0.35f + 0.01f * static_cast<float>(iter % 10));
            bgm.set_paused((iter % 7) == 0);
            if ((iter % 5) == 0) {
                dev.attach_bgm(nullptr);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                dev.attach_bgm(&bgm);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        bgm.set_paused(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        dev.stop();
        dev.attach_bgm(nullptr);
        UMBRA_CHECK(dev.frames_mixed() > 0u);

        // 5b) Profiler: 2 concurrent record() threads + 1 concurrent export_chrome_trace()/reset() thread
        auto& prof = umbra::profiler::Profiler::instance();
        const bool prev_enabled = prof.enabled();
        prof.set_enabled(true);
        prof.reset();

        const std::filesystem::path trace_path =
            std::filesystem::temp_directory_path() / "umbra_test_v111_profiler_tsan.json";
        std::atomic<bool> stop_io{false};
        std::atomic<uint32_t> exports_ok{0u};

        auto producer_fn = [&](const char* label) {
            const uint32_t tid = umbra::profiler::Profiler::current_thread_id();
            for (int i = 0; i < 1500; ++i) {
                const uint64_t t = prof.now_us();
                prof.record(label, t, 5u, tid);
            }
        };

        std::thread t_io([&]() {
            int round = 0;
            while (!stop_io.load(std::memory_order_acquire) && round < 12) {
                if (prof.export_chrome_trace(trace_path.string())) {
                    exports_ok.fetch_add(1u, std::memory_order_relaxed);
                }
                if ((round % 3) == 1) {
                    prof.reset();
                }
                ++round;
                std::this_thread::yield();
            }
        });

        std::thread t_prod_a(producer_fn, "tsan_worker_a");
        std::thread t_prod_b(producer_fn, "tsan_worker_b");
        t_prod_a.join();
        t_prod_b.join();
        stop_io.store(true, std::memory_order_release);
        t_io.join();

        UMBRA_CHECK(exports_ok.load(std::memory_order_relaxed) >= 1u);
        prof.reset();
        prof.set_enabled(prev_enabled);
        std::error_code rm_ec;
        std::filesystem::remove(trace_path, rm_ec);
    }

    // 6) Combat multi-attacker dedup, BossState synchronized attack & RoomScriptEngine reentrancy
    {
        // 6a) 2 attackers hitting the same Hurtbox2D on the same tick -> 1 hit each, 0 multi-hits next tick
        using namespace umbra::combat;

        umbra::ecs::Registry reg;
        const umbra::ecs::Entity e_a1 = reg.create();
        const umbra::ecs::Entity e_a2 = reg.create();
        const umbra::ecs::Entity e_def = reg.create();

        CombatSystem combat;
        const AttackFrameData& light1 = get_move_data(AttackMoveId::Light1);

        umbra::physics::CharacterState2D st_a1{};
        st_a1.pos = {0.0f, 0.0f};
        st_a1.facing = 1;
        CombatComponent cc_a1{};
        Hurtbox2D hb_a1{};
        hb_a1.team = 0u;
        combat.start_attack(cc_a1, AttackMoveId::Light1, light1.startup_ticks);

        umbra::physics::CharacterState2D st_a2{};
        st_a2.pos = {0.1f, 0.0f};
        st_a2.facing = 1;
        CombatComponent cc_a2{};
        Hurtbox2D hb_a2{};
        hb_a2.team = 0u;
        combat.start_attack(cc_a2, AttackMoveId::Light1, light1.startup_ticks);

        umbra::physics::CharacterState2D st_def{};
        st_def.pos = {0.9f, 0.0f};
        CombatComponent cc_def{};
        Hurtbox2D hb_def{};
        hb_def.team = 1u;
        hb_def.hp = 200.0f;
        hb_def.max_hp = 200.0f;

        const std::array<CombatActorRef, 3> actors = {{
            {e_a1, &st_a1, &cc_a1, &hb_a1},
            {e_a2, &st_a2, &cc_a2, &hb_a2},
            {e_def, &st_def, &cc_def, &hb_def}
        }};

        std::vector<CombatHitEvent> events;
        combat.resolve_hits(actors, events);
        UMBRA_CHECK(events.size() == 2u);
        UMBRA_CHECK_NEAR(hb_def.hp, 200.0f - 2.0f * light1.damage, 1e-3f);

        // Next tick still in active frames: neither attacker may multi-hit the same swing
        events.clear();
        combat.resolve_hits(actors, events);
        UMBRA_CHECK(events.empty());
        UMBRA_CHECK_NEAR(hb_def.hp, 200.0f - 2.0f * light1.damage, 1e-3f);

        // 6b) BossState synchronized attack right after telegraph completion
        umbra::game::BossState boss{};
        boss.cooldown_ticks = 0u;
        umbra::physics::CharacterState2D boss_body{};
        boss_body.pos = {2.0f, 0.0f};
        Hurtbox2D boss_hb{};
        boss_hb.hp = 240.0f;
        boss_hb.max_hp = 240.0f;
        boss_hb.team = 1u;
        const umbra::math::Vec2 player_pos{0.5f, 0.0f};

        // Tick 0: enters Telegraph
        const auto step0 = umbra::game::update_boss_ai(boss, boss_body, boss_hb, player_pos);
        UMBRA_CHECK(!step0.trigger_attack);

        bool triggered = false;
        float last_ratio = 0.0f;
        umbra::game::BossStepOutput trigger_out{};
        for (int t = 0; t < 44; ++t) {
            const auto step = umbra::game::update_boss_ai(boss, boss_body, boss_hb, player_pos);
            UMBRA_CHECK(step.telegraph_ratio >= last_ratio);
            last_ratio = step.telegraph_ratio;
            if (step.trigger_attack) {
                triggered = true;
                trigger_out = step;
                UMBRA_CHECK(t == 43);
                break;
            }
        }
        UMBRA_CHECK(triggered);
        UMBRA_CHECK(trigger_out.desired_move == AttackMoveId::WardenSlam);
        UMBRA_CHECK(trigger_out.trigger_shockwave_vfx);

        CombatComponent boss_combat{};
        combat.start_attack(boss_combat, trigger_out.desired_move);
        UMBRA_CHECK(boss_combat.is_attacking());
        const AttackFrameData& slam_data = get_move_data(trigger_out.desired_move);
        bool saw_active_hitbox = false;
        for (uint16_t t = 0u; t < static_cast<uint16_t>(slam_data.startup_ticks + slam_data.active_ticks); ++t) {
            if (boss_combat.active_hitbox()) {
                saw_active_hitbox = true;
                break;
            }
            combat.tick_combat(boss_combat, boss_hb, umbra::core::kFixedDtF);
        }
        UMBRA_CHECK(saw_active_hitbox);

        // 6c) RoomScriptEngine::emit reentrancy: listener mutates/clears listeners mid-emit without UB
        using namespace umbra::scripting;

        RoomScriptEngine script_engine;
        int l1_calls = 0;
        int l2_calls = 0;
        int l3_calls = 0;

        script_engine.add_listener([&](const UmbraScriptEvent&, const UmbraScriptHostServices&) {
            ++l1_calls;
            script_engine.clear_listeners();
            script_engine.add_listener([&](const UmbraScriptEvent&, const UmbraScriptHostServices&) {
                ++l3_calls;
            });
        });
        script_engine.add_listener([&](const UmbraScriptEvent&, const UmbraScriptHostServices&) {
            ++l2_calls;
        });

        UmbraScriptEvent ev{};
        ev.kind = UmbraScriptEventKind::OnEnterRoom;
        ev.room_id = 1u;
        UmbraScriptHostServices host{};

        script_engine.emit(ev, host);
        UMBRA_CHECK(l1_calls == 1 && l2_calls == 1 && l3_calls == 0);

        // Second emit uses only the newly registered listener (l3)
        script_engine.emit(ev, host);
        UMBRA_CHECK(l1_calls == 1 && l2_calls == 1 && l3_calls == 1);
    }
}

void test_flipbook_2d_extension() {
    using namespace umbra::art;

    const auto make_canonical_12_frame_clip = [](FlipbookLoopMode mode) {
        FlipbookClip clip{};
        clip.version = kFlipbookSidecarVersion;
        clip.clip_name = "hero_slash_12";
        clip.subject = "hero";
        clip.movement = "light_slash";
        clip.control = "light_attack";
        clip.atlas_path = "hero_slash_12_atlas.png";
        clip.atlas_width = 512u;
        clip.atlas_height = 384u;
        clip.canvas_width = 128u;
        clip.canvas_height = 128u;
        clip.pivot = {0.5f, 1.0f};
        clip.loop = mode;

        static constexpr std::array<std::uint32_t, 12> kDurs = {
            3u, 5u, 2u, 4u, 6u, 3u, 2u, 5u, 4u, 3u, 2u, 7u
        };

        clip.frames.reserve(12u);
        for (std::uint32_t i = 0u; i < 12u; ++i) {
            FlipbookFrame fr{};
            fr.atlas_rect = {(i % 4u) * 128u, (i / 4u) * 128u, 128u, 128u};
            fr.duration_ticks = kDurs[i];
            fr.canvas_w = 128u;
            fr.canvas_h = 128u;

            if (i == 0u || i == 9u) {
                fr.events.push_back(FlipbookEvent{"footstep"});
            } else if (i == 3u) {
                fr.events.push_back(FlipbookEvent{"hit_on"});
            } else if (i == 6u) {
                fr.events.push_back(FlipbookEvent{"hit_off"});
            }

            fr.sockets.push_back(FlipbookSocket{"weapon", {108.0f, 52.0f}});
            fr.hurt_regions.push_back(FlipbookHurtRegion{"cabeca", {44u, 8u, 40u, 28u}, false});
            fr.hurt_regions.push_back(FlipbookHurtRegion{"torso", {36u, 40u, 32u, 44u}, false});
            fr.hurt_regions.push_back(FlipbookHurtRegion{"nucleo", {68u, 48u, 22u, 22u}, true});
            fr.hurt_regions.push_back(FlipbookHurtRegion{"braco_arma", {92u, 42u, 30u, 36u}, false});

            clip.frames.push_back(std::move(fr));
        }
        recompute_flipbook_uvs(clip, clip.atlas_width, clip.atlas_height);
        return clip;
    };

    const auto has_event = [](std::span<const std::string_view> evs, std::string_view name) {
        for (std::string_view e : evs) {
            if (e == name) {
                return true;
            }
        }
        return false;
    };

    // -------------------------------------------------------------------------
    // 1) 12-frame deterministic clip: Once, Loop, PingPong, pause/resume, speed, events, determinism
    // -------------------------------------------------------------------------
    {
        // Once mode + exact named event timing (durations: 3,5,2,4,6,3,2,5,4,3,2,7 -> sum=46)
        const FlipbookClip once_clip = make_canonical_12_frame_clip(FlipbookLoopMode::Once);
        UMBRA_CHECK(validate_flipbook_clip(once_clip, 512u, 384u).has_value());

        FlipbookPlayer p_once;
        p_once.play(once_clip, true);
        UMBRA_CHECK(p_once.playing() && !p_once.finished() && p_once.current_frame_index() == 0u);

        int footstep_ticks_1 = -1;
        int hit_on_tick = -1;
        int hit_off_tick = -1;
        int footstep_ticks_2 = -1;
        int finished_tick = -1;

        for (int t = 1; t <= 60; ++t) {
            p_once.tick();
            const auto evs = p_once.last_tick_events();
            if (has_event(evs, "footstep")) {
                if (footstep_ticks_1 < 0) {
                    footstep_ticks_1 = t;
                } else {
                    footstep_ticks_2 = t;
                }
            }
            if (has_event(evs, "hit_on")) {
                hit_on_tick = t;
            }
            if (has_event(evs, "hit_off")) {
                hit_off_tick = t;
            }
            if (p_once.finished() && finished_tick < 0) {
                finished_tick = t;
            }
        }
        UMBRA_CHECK(footstep_ticks_1 == 1);
        UMBRA_CHECK(hit_on_tick == 10);       // 3+5+2
        UMBRA_CHECK(hit_off_tick == 23);      // 10+4+6+3
        UMBRA_CHECK(footstep_ticks_2 == 34);  // 23+2+5+4
        UMBRA_CHECK(finished_tick == 46);     // total duration
        UMBRA_CHECK(p_once.finished() && p_once.current_frame_index() == 11u);
        UMBRA_CHECK(p_once.last_tick_events().empty());

        // Loop mode: wraps cleanly 11 -> 0 at tick 46 and re-emits frame 0 event
        const FlipbookClip loop_clip = make_canonical_12_frame_clip(FlipbookLoopMode::Loop);
        FlipbookPlayer p_loop;
        p_loop.play(loop_clip, true);
        int loop_footsteps = 0;
        for (int t = 1; t <= 92; ++t) {
            p_loop.tick();
            if (has_event(p_loop.last_tick_events(), "footstep")) {
                ++loop_footsteps;
            }
        }
        UMBRA_CHECK(!p_loop.finished());
        UMBRA_CHECK(p_loop.current_frame_index() == 0u);
        UMBRA_CHECK(loop_footsteps == 5); // tick 1 (f0), 34 (f9), 46 (wrap f0), 80 (f9), 92 (wrap f0)

        // PingPong mode: 0..11 then 10..0 then 1.. without duplicating endpoints
        const FlipbookClip pp_clip = make_canonical_12_frame_clip(FlipbookLoopMode::PingPong);
        FlipbookPlayer p_pp;
        p_pp.play(pp_clip, true);
        std::vector<std::uint32_t> visited;
        visited.push_back(p_pp.current_frame_index());
        for (int t = 0; t < 120; ++t) {
            p_pp.tick();
            const std::uint32_t fi = p_pp.current_frame_index();
            if (fi != visited.back()) {
                visited.push_back(fi);
            }
        }
        const std::array<std::uint32_t, 24> expected_pp = {
            0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u,
            10u, 9u, 8u, 7u, 6u, 5u, 4u, 3u, 2u, 1u, 0u, 1u
        };
        UMBRA_CHECK(visited.size() >= expected_pp.size());
        if (visited.size() >= expected_pp.size()) {
            bool pp_exact = true;
            for (std::size_t i = 0u; i < expected_pp.size(); ++i) {
                if (visited[i] != expected_pp[i]) {
                    pp_exact = false;
                    break;
                }
            }
            UMBRA_CHECK(pp_exact);
        }

        // pause()/resume(), set_speed(0.5f), set_speed(0.0f) hitstop without re-emitting, set_speed(NaN)
        FlipbookPlayer p_ctrl;
        p_ctrl.play(loop_clip, true);
        p_ctrl.tick(); // enters frame 0 (emits footstep), accum=1
        UMBRA_CHECK(has_event(p_ctrl.last_tick_events(), "footstep"));

        p_ctrl.pause();
        UMBRA_CHECK(p_ctrl.paused() && !p_ctrl.playing());
        for (int t = 0; t < 10; ++t) {
            p_ctrl.tick();
            UMBRA_CHECK(p_ctrl.current_frame_index() == 0u);
            UMBRA_CHECK(p_ctrl.last_tick_events().empty());
        }
        p_ctrl.resume();
        UMBRA_CHECK(!p_ctrl.paused() && p_ctrl.playing());

        // Hitstop: speed = 0.0f does not advance and does not re-emit events
        p_ctrl.set_speed(0.0f);
        UMBRA_CHECK_NEAR(p_ctrl.speed(), 0.0f, 1e-6f);
        for (int t = 0; t < 10; ++t) {
            p_ctrl.tick();
            UMBRA_CHECK(p_ctrl.current_frame_index() == 0u);
            UMBRA_CHECK(p_ctrl.last_tick_events().empty());
        }

        // Half speed: frame 0 has duration 3; 1 tick already accumulated -> needs 4 ticks at 0.5x to reach frame 1
        p_ctrl.set_speed(0.5f);
        UMBRA_CHECK_NEAR(p_ctrl.speed(), 0.5f, 1e-6f);
        p_ctrl.tick(); // accum 1.5
        p_ctrl.tick(); // accum 2.0
        p_ctrl.tick(); // accum 2.5
        UMBRA_CHECK(p_ctrl.current_frame_index() == 0u);
        p_ctrl.tick(); // accum 3.0 -> frame 1
        UMBRA_CHECK(p_ctrl.current_frame_index() == 1u);

        // NaN speed sanitized safely
        p_ctrl.set_speed(std::numeric_limits<float>::quiet_NaN());
        UMBRA_CHECK(std::isfinite(p_ctrl.speed()) && p_ctrl.speed() >= 0.0f);
        p_ctrl.tick();

        // Bit-for-bit determinism between two identical FlipbookPlayer instances
        FlipbookPlayer det_a;
        FlipbookPlayer det_b;
        det_a.play(loop_clip, true);
        det_b.play(loop_clip, true);
        bool bit_identical = true;
        for (int t = 0; t < 120; ++t) {
            det_a.tick();
            det_b.tick();
            if (det_a.current_frame_index() != det_b.current_frame_index() ||
                det_a.finished() != det_b.finished() ||
                det_a.last_tick_events().size() != det_b.last_tick_events().size()) {
                bit_identical = false;
                break;
            }
            for (std::size_t ei = 0u; ei < det_a.last_tick_events().size(); ++ei) {
                if (det_a.last_tick_events()[ei] != det_b.last_tick_events()[ei]) {
                    bit_identical = false;
                    break;
                }
            }
            if (!bit_identical) {
                break;
            }
        }
        UMBRA_CHECK(bit_identical);
    }

    // -------------------------------------------------------------------------
    // 2) Real ECS integration: 1 hero + 12 minions via Registry::each<FlipbookPlayer>
    // -------------------------------------------------------------------------
    {
        const FlipbookClip loop_clip = make_canonical_12_frame_clip(FlipbookLoopMode::Loop);
        umbra::ecs::Registry reg;
        std::array<umbra::ecs::Entity, 13> ents{};
        for (std::size_t i = 0u; i < ents.size(); ++i) {
            ents[i] = reg.create();
            auto& fp = reg.emplace<FlipbookPlayer>(ents[i]);
            fp.play(loop_clip, true);
        }

        for (int t = 0; t < 60; ++t) {
            reg.each<FlipbookPlayer>([](umbra::ecs::Entity, FlipbookPlayer& fp) {
                fp.tick();
            });
        }

        const std::uint32_t expected_frame = reg.get<FlipbookPlayer>(ents[0u]).current_frame_index();
        std::size_t visited_entities = 0u;
        bool all_synced = true;
        reg.each<FlipbookPlayer>([&](umbra::ecs::Entity, const FlipbookPlayer& fp) {
            ++visited_entities;
            if (fp.current_frame_index() != expected_frame || !fp.playing()) {
                all_synced = false;
            }
        });
        UMBRA_CHECK(visited_entities == 13u);
        UMBRA_CHECK(all_synced);
        UMBRA_CHECK(expected_frame == 4u); // 60 - 46 = 14 -> 3+5+2+4=14 -> frame 4
    }

    // -------------------------------------------------------------------------
    // 3) Sidecar JSON round-trip + Strict Validator named error codes
    // -------------------------------------------------------------------------
    {
        const FlipbookClip orig = make_canonical_12_frame_clip(FlipbookLoopMode::PingPong);
        const std::string json_text = serialize_flipbook_sidecar_json(orig);
        const auto parsed = load_flipbook_sidecar_json(json_text, 512u, 384u);
        UMBRA_CHECK(parsed.has_value());
        if (parsed.has_value()) {
            UMBRA_CHECK(parsed->clip_name == orig.clip_name);
            UMBRA_CHECK(parsed->subject == orig.subject);
            UMBRA_CHECK(parsed->movement == orig.movement);
            UMBRA_CHECK(parsed->control == orig.control);
            UMBRA_CHECK(parsed->loop == FlipbookLoopMode::PingPong);
            UMBRA_CHECK(parsed->frames.size() == 12u);
            UMBRA_CHECK_NEAR(parsed->pivot.x, 0.5f, 1e-5f);
            UMBRA_CHECK_NEAR(parsed->pivot.y, 1.0f, 1e-5f);
            UMBRA_CHECK(parsed->frames[3u].events.size() == 1u && parsed->frames[3u].events[0u].name == "hit_on");
            UMBRA_CHECK(parsed->frames[0u].sockets.size() == 1u && parsed->frames[0u].sockets[0u].name == "weapon");
            UMBRA_CHECK(parsed->frames[0u].hurt_regions.size() == 4u);
            UMBRA_CHECK(parsed->frames[0u].hurt_regions[2u].id == "nucleo" &&
                        parsed->frames[0u].hurt_regions[2u].is_weak_point);
        }

        // ERR_MISSING_CONTROL
        {
            FlipbookClip bad = orig;
            bad.control.clear();
            const auto r = validate_flipbook_clip(bad, 512u, 384u);
            UMBRA_CHECK(!r.has_value() && r.error().find("ERR_MISSING_CONTROL") != std::string::npos);
        }
        // ERR_UNLOCKED_PROPORTION
        {
            FlipbookClip bad = orig;
            bad.frames[2u].atlas_rect.w = 96u;
            const auto r = validate_flipbook_clip(bad, 512u, 384u);
            UMBRA_CHECK(!r.has_value() && r.error().find("ERR_UNLOCKED_PROPORTION") != std::string::npos);
        }
        // ERR_FRAME_OUT_OF_ATLAS
        {
            FlipbookClip bad = orig;
            bad.frames[0u].atlas_rect.x = 450u;
            const auto r = validate_flipbook_clip(bad, 512u, 384u);
            UMBRA_CHECK(!r.has_value() && r.error().find("ERR_FRAME_OUT_OF_ATLAS") != std::string::npos);
        }
        // ERR_INVALID_DURATION
        {
            FlipbookClip bad = orig;
            bad.frames[1u].duration_ticks = 0u;
            const auto r = validate_flipbook_clip(bad, 512u, 384u);
            UMBRA_CHECK(!r.has_value() && r.error().find("ERR_INVALID_DURATION") != std::string::npos);
        }
        // ERR_UNNAMED_ENTRY (event, socket, hurt_region)
        {
            FlipbookClip bad_ev = orig;
            bad_ev.frames[0u].events.push_back(FlipbookEvent{""});
            const auto r_ev = validate_flipbook_clip(bad_ev, 512u, 384u);
            UMBRA_CHECK(!r_ev.has_value() && r_ev.error().find("ERR_UNNAMED_ENTRY") != std::string::npos);

            FlipbookClip bad_sock = orig;
            bad_sock.frames[0u].sockets.push_back(FlipbookSocket{"", {10.0f, 10.0f}});
            const auto r_sock = validate_flipbook_clip(bad_sock, 512u, 384u);
            UMBRA_CHECK(!r_sock.has_value() && r_sock.error().find("ERR_UNNAMED_ENTRY") != std::string::npos);

            FlipbookClip bad_reg = orig;
            bad_reg.frames[0u].hurt_regions.push_back(FlipbookHurtRegion{"", {4u, 4u, 10u, 10u}, false});
            const auto r_reg = validate_flipbook_clip(bad_reg, 512u, 384u);
            UMBRA_CHECK(!r_reg.has_value() && r_reg.error().find("ERR_UNNAMED_ENTRY") != std::string::npos);
        }
        // ERR_ATLAS_TOO_LARGE (> 2048x2048)
        {
            std::vector<std::uint8_t> dummy(16u, 0u);
            const auto r_big = create_flipbook_atlas_rgba8(2049u, 64u, std::move(dummy));
            UMBRA_CHECK(!r_big.has_value() && r_big.error().find("ERR_ATLAS_TOO_LARGE") != std::string::npos);
        }
    }

    // -------------------------------------------------------------------------
    // 4) Offline Converter (PNG sheet -> atlas + sidecar, GIF89a timing, negative cases)
    // -------------------------------------------------------------------------
    {
        using namespace umbra::art::offline;

        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "umbra_test_flipbook_p2";
        std::error_code fs_ec;
        std::filesystem::create_directories(tmp_dir, fs_ec);

        const std::filesystem::path sheet_path = tmp_dir / "hero_sheet_4x3.png";
        const std::filesystem::path bad_sheet_path = tmp_dir / "bad_unlocked_sheet.png";
        const std::filesystem::path out_atlas_path = tmp_dir / "hero_atlas.png";
        const std::filesystem::path out_sidecar_path = tmp_dir / "hero_clip.json";

        // 4x3 sheet of 128x128 frames = 512x384 transparent RGBA8
        constexpr std::uint32_t kSheetW = 512u;
        constexpr std::uint32_t kSheetH = 384u;
        std::vector<std::uint8_t> sheet_px(
            static_cast<std::size_t>(kSheetW) * static_cast<std::size_t>(kSheetH) * 4u, 0u);
        for (std::uint32_t fi = 0u; fi < 12u; ++fi) {
            const std::uint32_t ox = (fi % 4u) * 128u;
            const std::uint32_t oy = (fi / 4u) * 128u;
            for (std::uint32_t y = 24u; y < 104u; ++y) {
                for (std::uint32_t x = 32u; x < 96u; ++x) {
                    const std::size_t idx =
                        (static_cast<std::size_t>(oy + y) * kSheetW + static_cast<std::size_t>(ox + x)) * 4u;
                    sheet_px[idx + 0u] = static_cast<std::uint8_t>(100u + fi * 12u);
                    sheet_px[idx + 1u] = 40u;
                    sheet_px[idx + 2u] = 200u;
                    sheet_px[idx + 3u] = 255u;
                }
            }
        }
        UMBRA_CHECK(umbra::assets::save_png_rgba8(sheet_path.string(), kSheetW, kSheetH, sheet_px).has_value());

        FlipbookConvertRequest req{};
        req.clip_name = "hero_idle_12";
        req.subject = "hero";
        req.movement = "idle";
        req.control = "idle_stance";
        req.loop = FlipbookLoopMode::Loop;
        req.pivot = {0.5f, 1.0f};
        req.sheet_png_path = sheet_path.string();
        req.columns = 4u;
        req.rows = 3u;
        req.frame_count = 12u;
        req.duration_ticks = {4u, 4u, 5u, 5u, 6u, 6u, 4u, 4u, 5u, 5u, 6u, 6u};
        req.expected_canvas_w = 128u;
        req.expected_canvas_h = 128u;
        req.out_atlas_png_path = out_atlas_path.string();
        req.out_sidecar_json_path = out_sidecar_path.string();

        const auto conv = convert_flipbook_offline(req);
        UMBRA_CHECK(conv.has_value());
        if (conv.has_value()) {
            UMBRA_CHECK(conv->atlas.valid());
            UMBRA_CHECK(conv->atlas.width <= kMaxFlipbookAtlasDimension &&
                        conv->atlas.height <= kMaxFlipbookAtlasDimension);
            UMBRA_CHECK(conv->clip.frames.size() == 12u);
            UMBRA_CHECK(conv->clip.canvas_width == 128u && conv->clip.canvas_height == 128u);
        }

        const auto pair_valid = validate_flipbook_pair_files(
            out_sidecar_path.string(),
            out_atlas_path.string());
        UMBRA_CHECK(pair_valid.has_value());
        if (pair_valid.has_value()) {
            UMBRA_CHECK(pair_valid->frames.size() == 12u);
            UMBRA_CHECK(pair_valid->control == "idle_stance");
        }

        // Synthetic valid 2-frame GIF89a in memory (2x1 canvas, delay_cs = 5 and 10 -> 6 and 12 ticks @ 120 Hz)
        const std::vector<std::uint8_t> synth_gif = {
            // Header "GIF89a"
            'G', 'I', 'F', '8', '9', 'a',
            // Logical Screen Descriptor: 2x1, GCT flag=1 (size=0 -> 2 colors), bg=0, aspect=0
            0x02u, 0x00u, 0x01u, 0x00u, 0x80u, 0x00u, 0x00u,
            // Global Color Table (2 RGB entries: red, blue)
            0xFFu, 0x00u, 0x00u,
            0x00u, 0x00u, 0xFFu,
            // Frame 0: Graphic Control Extension (delay_cs = 5 -> 6 ticks @ 120 Hz)
            0x21u, 0xF9u, 0x04u, 0x00u, 0x05u, 0x00u, 0x00u, 0x00u,
            // Image Descriptor (0,0, 2x1, no LCT)
            0x2Cu, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u, 0x01u, 0x00u, 0x00u,
            // LZW min_code_size=2; 3-bit codes: Clear(4), 0, 1, EOI(5) => 0x0A44 => 0x44, 0x0A
            0x02u, 0x02u, 0x44u, 0x0Au, 0x00u,
            // Frame 1: Graphic Control Extension (delay_cs = 10 -> 12 ticks @ 120 Hz)
            0x21u, 0xF9u, 0x04u, 0x00u, 0x0Au, 0x00u, 0x00u, 0x00u,
            // Image Descriptor (0,0, 2x1, no LCT)
            0x2Cu, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u, 0x01u, 0x00u, 0x00u,
            // LZW min_code_size=2; 3-bit codes: Clear(4), 1, 0, EOI(5) => 4 | (1<<3) | (0<<6) | (5<<9) = 0x0A0C
            0x02u, 0x02u, 0x0Cu, 0x0Au, 0x00u,
            // GIF Trailer
            0x3Bu
        };

        const auto gif_dec = decode_gif_preview_memory(synth_gif);
        UMBRA_CHECK(gif_dec.has_value());
        if (gif_dec.has_value()) {
            UMBRA_CHECK(gif_dec->width == 2u && gif_dec->height == 1u);
            UMBRA_CHECK(gif_dec->frames_rgba8.size() == 2u);
            UMBRA_CHECK(gif_dec->frame_durations_ticks.size() == 2u);
            if (gif_dec->frame_durations_ticks.size() == 2u) {
                UMBRA_CHECK(gif_dec->frame_durations_ticks[0u] == 6u);
                UMBRA_CHECK(gif_dec->frame_durations_ticks[1u] == 12u);
            }
        }

        // Negative offline cases: unlocked proportion, missing control, zero duration
        std::vector<std::uint8_t> bad_sheet_px(static_cast<std::size_t>(513u) * 384u * 4u, 255u);
        UMBRA_CHECK(umbra::assets::save_png_rgba8(bad_sheet_path.string(), 513u, 384u, bad_sheet_px).has_value());

        FlipbookConvertRequest bad_prop = req;
        bad_prop.sheet_png_path = bad_sheet_path.string();
        bad_prop.out_atlas_png_path.clear();
        bad_prop.out_sidecar_json_path.clear();
        const auto r_prop = convert_flipbook_offline(bad_prop);
        UMBRA_CHECK(!r_prop.has_value() && r_prop.error().find("ERR_UNLOCKED_PROPORTION") != std::string::npos);

        FlipbookConvertRequest bad_ctrl = req;
        bad_ctrl.control.clear();
        bad_ctrl.out_atlas_png_path.clear();
        bad_ctrl.out_sidecar_json_path.clear();
        const auto r_ctrl = convert_flipbook_offline(bad_ctrl);
        UMBRA_CHECK(!r_ctrl.has_value() && r_ctrl.error().find("ERR_MISSING_CONTROL") != std::string::npos);

        FlipbookConvertRequest bad_dur = req;
        bad_dur.duration_ticks[0u] = 0u;
        bad_dur.out_atlas_png_path.clear();
        bad_dur.out_sidecar_json_path.clear();
        const auto r_dur = convert_flipbook_offline(bad_dur);
        UMBRA_CHECK(!r_dur.has_value() &&
                    (r_dur.error().find("ERR_ZERO_DURATION") != std::string::npos ||
                     r_dur.error().find("ERR_INVALID_DURATION") != std::string::npos));

        std::filesystem::remove_all(tmp_dir, fs_ec);
    }

    // -------------------------------------------------------------------------
    // 5) Localized Damage S0-S4 + Sockets (normal & flip_x, pivot = {0.5, 1.0})
    // -------------------------------------------------------------------------
    {
        const FlipbookClip clip = make_canonical_12_frame_clip(FlipbookLoopMode::Once);
        const FlipbookFrame& fr = clip.frames[0u];
        const umbra::math::Vec2 world_pivot{2.0f, -1.0f};
        const umbra::math::Vec2 world_size{2.0f, 2.0f};

        // Socket "weapon" mirrors around world_pivot.x when flip_x = true
        const auto sock_norm = resolve_flipbook_socket_world(clip, fr, "weapon", world_pivot, world_size, false);
        const auto sock_flip = resolve_flipbook_socket_world(clip, fr, "weapon", world_pivot, world_size, true);
        UMBRA_CHECK(sock_norm.has_value() && sock_flip.has_value());
        if (sock_norm && sock_flip) {
            UMBRA_CHECK_NEAR(sock_norm->x - world_pivot.x, -(sock_flip->x - world_pivot.x), 1e-4f);
            UMBRA_CHECK_NEAR(sock_norm->y, sock_flip->y, 1e-4f);
            UMBRA_CHECK(sock_norm->x > world_pivot.x);
            UMBRA_CHECK(sock_flip->x < world_pivot.x);
        }

        // Hit resolution for all 4 regions in both flip_x=false and flip_x=true
        struct RegionProbe {
            std::string_view id;
            umbra::math::Vec2 px;
            bool weak;
        };
        const std::array<RegionProbe, 4> probes = {{
            {"cabeca",     {64.0f, 22.0f}, false},
            {"torso",      {52.0f, 62.0f}, false},
            {"braco_arma", {106.0f, 60.0f}, false},
            {"nucleo",     {78.0f, 58.0f}, true}
        }};

        for (bool flip : {false, true}) {
            for (const RegionProbe& pr : probes) {
                const umbra::math::Vec2 hit_world =
                    flipbook_canvas_px_to_world(clip, pr.px, world_pivot, world_size, flip);
                LocalizedHitInput inp{};
                inp.impact_world_pos = hit_world;
                inp.force = 42.5f;
                inp.angle_rad = 0.75f;
                inp.base_severity = BloodSeverity::S3_Major;
                inp.accessibility = BloodAccessibility::Full;

                const auto ev = resolve_localized_hit(clip, fr, world_pivot, world_size, flip, inp);
                UMBRA_CHECK(ev.has_value());
                if (ev) {
                    UMBRA_CHECK(ev->region_id == pr.id);
                    UMBRA_CHECK_NEAR(ev->force, 42.5f, 1e-4f);
                    UMBRA_CHECK_NEAR(ev->angle_rad, 0.75f, 1e-4f);
                    UMBRA_CHECK_NEAR(ev->impact_world_pos.x, hit_world.x, 1e-4f);
                    UMBRA_CHECK_NEAR(ev->impact_world_pos.y, hit_world.y, 1e-4f);
                    UMBRA_CHECK_NEAR(ev->impact_canvas_px.x, pr.px.x, 1e-3f);
                    UMBRA_CHECK_NEAR(ev->impact_canvas_px.y, pr.px.y, 1e-3f);
                    UMBRA_CHECK(ev->is_weak_point == pr.weak);
                    UMBRA_CHECK(ev->effective_severity == BloodSeverity::S3_Major);
                    UMBRA_CHECK(ev->suggested_particle_budget > 0u);
                }
            }
        }

        // Accessibility modes Full / Reduced / Off across S0-S4
        const std::array<BloodSeverity, 5> sevs = {
            BloodSeverity::S0_None,
            BloodSeverity::S1_Light,
            BloodSeverity::S2_Heavy,
            BloodSeverity::S3_Major,
            BloodSeverity::S4_Climax
        };
        std::uint32_t prev_full = 0u;
        for (std::size_t i = 0u; i < sevs.size(); ++i) {
            const BloodSeverity s = sevs[i];
            const BloodSeverity s_full = resolve_blood_severity(s, BloodAccessibility::Full);
            const std::uint32_t b_full = blood_particle_budget(s_full, BloodAccessibility::Full);
            UMBRA_CHECK(s_full == s);
            if (i == 0u) {
                UMBRA_CHECK(b_full == 0u);
            } else {
                UMBRA_CHECK(b_full > prev_full);
            }
            prev_full = b_full;

            const BloodSeverity s_off = resolve_blood_severity(s, BloodAccessibility::Off);
            const std::uint32_t b_off = blood_particle_budget(s_off, BloodAccessibility::Off);
            UMBRA_CHECK(s_off == BloodSeverity::S0_None && b_off == 0u);
        }
        UMBRA_CHECK(resolve_blood_severity(BloodSeverity::S1_Light, BloodAccessibility::Reduced) ==
                    BloodSeverity::S0_None);
        UMBRA_CHECK(blood_particle_budget(BloodSeverity::S1_Light, BloodAccessibility::Reduced) == 0u);
        UMBRA_CHECK(resolve_blood_severity(BloodSeverity::S4_Climax, BloodAccessibility::Reduced) ==
                    BloodSeverity::S2_Heavy);
        const std::uint32_t b_s3_full = blood_particle_budget(BloodSeverity::S3_Major, BloodAccessibility::Full);
        const std::uint32_t b_s3_red = blood_particle_budget(BloodSeverity::S3_Major, BloodAccessibility::Reduced);
        UMBRA_CHECK(b_s3_red > 0u && b_s3_red < b_s3_full);
    }

    // -------------------------------------------------------------------------
    // 6) Headless (SoftwareRefBackend) & Vulkan 1.3 Flipbook Rendering + Legacy Cap
    // -------------------------------------------------------------------------
    {
        using namespace umbra::rhi;

        const auto make_asymmetric_atlas = [](std::uint32_t dim) {
            std::vector<std::uint8_t> rgba(
                static_cast<std::size_t>(dim) * static_cast<std::size_t>(dim) * 4u, 0u);
            // Bright red opaque stripe exclusively on the LEFT quarter of the sprite
            const std::uint32_t x_end = dim / 4u;
            for (std::uint32_t y = dim / 8u; y < (dim * 7u) / 8u; ++y) {
                for (std::uint32_t x = 0u; x < x_end; ++x) {
                    const std::size_t idx =
                        (static_cast<std::size_t>(y) * dim + static_cast<std::size_t>(x)) * 4u;
                    rgba[idx + 0u] = 255u;
                    rgba[idx + 1u] = 32u;
                    rgba[idx + 2u] = 32u;
                    rgba[idx + 3u] = 255u;
                }
            }
            return create_flipbook_atlas_rgba8(dim, dim, std::move(rgba));
        };

        auto atlas_256_res = make_asymmetric_atlas(256u);
        auto atlas_1024_res = make_asymmetric_atlas(1024u);
        UMBRA_CHECK(atlas_256_res.has_value() && atlas_1024_res.has_value());
        if (!atlas_256_res || !atlas_1024_res) {
            return;
        }
        const FlipbookAtlas& atlas_256 = *atlas_256_res;
        const FlipbookAtlas& atlas_1024 = *atlas_1024_res;

        const auto verify_backend_flipbook = [&](IRenderBackend& backend) {
            const std::uint32_t w = backend.width();
            const std::uint32_t h = backend.height();

            // 6a) 256x256 -> 6 vertices
            {
                RenderScene25D sc{};
                sc.camera_pos = {0.0f, 0.0f};
                sc.viewport_world_height = 6.0f;
                SpriteDrawCmd cmd{};
                cmd.atlas = &atlas_256;
                cmd.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
                cmd.world_pos = {0.0f, 0.0f};
                cmd.world_size = {2.4f, 2.4f};
                cmd.pivot = {0.5f, 1.0f};
                cmd.flip_x = false;
                sc.sprites.push_back(cmd);
                backend.render_frame(sc);
                const RenderStats st = backend.stats();
                UMBRA_CHECK(st.flipbook_sprites_drawn == 1u);
                UMBRA_CHECK(st.flipbook_vertices == 6u);
                UMBRA_CHECK(st.atlas_binds == 1u);
            }

            // 6b) 1024x1024 -> STILL exactly 6 vertices!
            {
                RenderScene25D sc{};
                sc.camera_pos = {0.0f, 0.0f};
                sc.viewport_world_height = 6.0f;
                SpriteDrawCmd cmd{};
                cmd.atlas = &atlas_1024;
                cmd.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
                cmd.world_pos = {0.0f, 0.0f};
                cmd.world_size = {2.4f, 2.4f};
                cmd.pivot = {0.5f, 1.0f};
                sc.sprites.push_back(cmd);
                backend.render_frame(sc);
                const RenderStats st = backend.stats();
                UMBRA_CHECK(st.flipbook_sprites_drawn == 1u);
                UMBRA_CHECK(st.flipbook_vertices == 6u);
                UMBRA_CHECK(st.atlas_binds == 1u);
            }

            // 6c) Atlas batching + ghost flipbook: 1 hero + 12 minions + 2 ghosts = 15 sprites, 90 verts, 1 bind
            {
                RenderScene25D sc{};
                sc.camera_pos = {0.0f, 0.0f};
                sc.viewport_world_height = 8.0f;
                for (int i = 0; i < 15; ++i) {
                    SpriteDrawCmd cmd{};
                    cmd.atlas = &atlas_256;
                    cmd.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
                    cmd.world_pos = {-4.0f + 0.55f * static_cast<float>(i), -1.0f};
                    cmd.world_size = {1.6f, 1.6f};
                    cmd.pivot = {0.5f, 1.0f};
                    cmd.z_layer = (i >= 13) ? -0.1f : 0.0f;
                    cmd.is_ghost = (i >= 13);
                    cmd.alpha = (i >= 13) ? 0.55f : 1.0f;
                    sc.sprites.push_back(cmd);
                }
                backend.render_frame(sc);
                const RenderStats st = backend.stats();
                UMBRA_CHECK(st.flipbook_sprites_drawn == 15u);
                UMBRA_CHECK(st.flipbook_vertices == 90u);
                UMBRA_CHECK(st.atlas_binds == 1u);
            }

            // 6d) Visual pivot = {0.5, 1.0} (grounded above y=0) + flip_x asymmetry check in framebuffer
            {
                const auto count_red_quadrants = [&](bool flip_x,
                                                     std::size_t& out_top_left,
                                                     std::size_t& out_top_right,
                                                     std::size_t& out_bottom) {
                    RenderScene25D sc{};
                    sc.camera_pos = {0.0f, 0.0f};
                    sc.viewport_world_height = 6.0f;
                    sc.lights.push_back({{0.0f, 1.5f, 2.0f}, {1.0f, 1.0f, 1.0f}, 3.5f, 10.0f});
                    SpriteDrawCmd cmd{};
                    cmd.atlas = &atlas_256;
                    cmd.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
                    cmd.world_pos = {0.0f, 0.0f}; // feet on y = 0 -> sprite stands in upper half (y < h/2)
                    cmd.world_size = {2.4f, 2.4f};
                    cmd.pivot = {0.5f, 1.0f};
                    cmd.flip_x = flip_x;
                    sc.sprites.push_back(cmd);
                    backend.render_frame(sc);

                    const auto fb = backend.framebuffer_rgb8();
                    UMBRA_CHECK(fb.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3u);
                    out_top_left = 0u;
                    out_top_right = 0u;
                    out_bottom = 0u;
                    for (std::uint32_t py = 0u; py < h; ++py) {
                        for (std::uint32_t px = 0u; px < w; ++px) {
                            const std::size_t idx =
                                (static_cast<std::size_t>(py) * w + static_cast<std::size_t>(px)) * 3u;
                            const int r = fb[idx + 0u];
                            const int g = fb[idx + 1u];
                            const int b = fb[idx + 2u];
                            if (r > g + 35 && r > b + 35) {
                                if (py < h / 2u) {
                                    if (px < w / 2u) {
                                        ++out_top_left;
                                    } else {
                                        ++out_top_right;
                                    }
                                } else {
                                    ++out_bottom;
                                }
                            }
                        }
                    }
                };

                std::size_t tl_norm = 0u, tr_norm = 0u, bot_norm = 0u;
                std::size_t tl_flip = 0u, tr_flip = 0u, bot_flip = 0u;
                count_red_quadrants(false, tl_norm, tr_norm, bot_norm);
                count_red_quadrants(true, tl_flip, tr_flip, bot_flip);

                // Grounded pivot {0.5, 1.0}: sprite pixels live above y=0 (upper half), none below feet
                UMBRA_CHECK(tl_norm > 50u && tr_norm == 0u && bot_norm == 0u);
                // flip_x = true mirrors the red stripe from top-left to top-right
                UMBRA_CHECK(tr_flip > 50u && tl_flip == 0u && bot_flip == 0u);
            }
        };

        auto sw_backend = create_software_ref_backend(320u, 180u);
        UMBRA_CHECK(sw_backend != nullptr);
        if (sw_backend) {
            verify_backend_flipbook(*sw_backend);
        }

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
        if (is_vulkan_backend_available()) {
            auto vk_backend = create_vulkan_backend(320u, 180u);
            UMBRA_CHECK(vk_backend != nullptr);
            if (vk_backend) {
                verify_backend_flipbook(*vk_backend);

                // Legacy texel-by-texel cap check: 512x512 opaque MultiLayerSprite25D (atlas == nullptr)
                MultiLayerSprite25D legacy_big{};
                legacy_big.resize(512u, 512u);
                std::fill(legacy_big.albedo_rgba.begin(), legacy_big.albedo_rgba.end(),
                          umbra::math::Vec4{0.8f, 0.2f, 0.3f, 1.0f});
                std::fill(legacy_big.normal_xyz.begin(), legacy_big.normal_xyz.end(),
                          umbra::math::Vec3{0.0f, 0.0f, 1.0f});
                std::fill(legacy_big.drmo.begin(), legacy_big.drmo.end(),
                          umbra::math::Vec4{0.5f, 0.5f, 0.0f, 1.0f});

                RenderScene25D sc_legacy{};
                sc_legacy.camera_pos = {0.0f, 0.0f};
                sc_legacy.viewport_world_height = 6.0f;
                SpriteDrawCmd leg_cmd{};
                leg_cmd.sprite = &legacy_big;
                leg_cmd.atlas = nullptr;
                leg_cmd.world_pos = {0.0f, 0.0f};
                leg_cmd.world_size = {2.0f, 2.0f};
                sc_legacy.sprites.push_back(leg_cmd);

                vk_backend->render_frame(sc_legacy);
                const RenderStats st_leg = vk_backend->stats();
                UMBRA_CHECK(st_leg.legacy_texel_cap_hits >= 1u);
                UMBRA_CHECK(st_leg.legacy_texel_vertices <= 12000u);
            }
        }
#endif
    }
}

void test_text_ui_localization_p3() {
    using namespace umbra::ui;
    using namespace umbra::input;
    using namespace umbra::rhi;
    using namespace umbra::game;

    const std::filesystem::path repo_root =
        std::filesystem::path(__FILE__).parent_path().parent_path();
    const std::filesystem::path assets_dir = repo_root / "assets";

    // 1. Strict UTF-8 decoding (ASCII, pt-BR accented, 4-byte SMP, invalid/overlong/surrogate/truncated)
    {
        std::size_t idx = 0u;
        const std::string_view sample = "Ação Lúcifer —";
        const auto d0 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d0.valid && d0.codepoint == static_cast<char32_t>('A'));
        const auto d1 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d1.valid && d1.codepoint == 0x00E7u); // 'ç'
        const auto d2 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d2.valid && d2.codepoint == 0x00E3u); // 'ã'
        const auto d3 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d3.valid && d3.codepoint == static_cast<char32_t>('o'));
        const auto d4 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d4.valid && d4.codepoint == static_cast<char32_t>(' '));
        const auto d5 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d5.valid && d5.codepoint == static_cast<char32_t>('L'));
        const auto d6 = decode_utf8_next(sample, idx);
        UMBRA_CHECK(d6.valid && d6.codepoint == 0x00FAu); // 'ú'

        // 4-byte valid UTF-8 (U+1F5E1)
        idx = 0u;
        const std::string_view smp = "\xF0\x9F\x97\xA1";
        const auto ds = decode_utf8_next(smp, idx);
        UMBRA_CHECK(ds.valid && ds.codepoint == 0x1F5E1u && idx == 4u);

        // Invalid UTF-8 sequences must return U+FFFD with valid=false and advance safely by 1 byte
        const std::array<std::string_view, 5> bad_utf8 = {
            std::string_view("\x80", 1),          // lone continuation
            std::string_view("\xC0\xAF", 2),      // overlong '/'
            std::string_view("\xED\xA0\x80", 3),  // UTF-16 surrogate U+D800
            std::string_view("\xE2\x80", 2),      // truncated 3-byte
            std::string_view("\xFF", 1)           // illegal lead byte
        };
        for (std::string_view bad : bad_utf8) {
            std::size_t bidx = 0u;
            const auto res = decode_utf8_next(bad, bidx);
            UMBRA_CHECK(!res.valid);
            UMBRA_CHECK(res.codepoint == 0xFFFDu);
            UMBRA_CHECK(bidx == 1u);
        }
    }

    // 2. FontAtlas offline RGBA8 loading (Grenze Gotisch + Alegreya Sans tabular digits)
    FontAtlas title_font;
    FontAtlas body_font;
    {
        auto lt = title_font.load_from_files(
            (assets_dir / "fonts" / "title_gothic.png").string(),
            (assets_dir / "fonts" / "title_gothic.json").string());
        UMBRA_CHECK(lt.has_value());
        UMBRA_CHECK(title_font.valid());

        auto lb = body_font.load_from_files(
            (assets_dir / "fonts" / "body_ui.png").string(),
            (assets_dir / "fonts" / "body_ui.json").string());
        UMBRA_CHECK(lb.has_value());
        UMBRA_CHECK(body_font.valid());
        UMBRA_CHECK(body_font.tabular_digits());

        // Full pt-BR glyph coverage (no missing tofu/replacement fallback)
        constexpr std::string_view kPtBrAcceptance =
            "ÁÀÂÃÇÉÊÍÓÔÕÚáàâãçéêíóôõúAçãoLúciferpoçãoGuardião";
        std::size_t gidx = 0u;
        while (gidx < kPtBrAcceptance.size()) {
            const auto dec = decode_utf8_next(kPtBrAcceptance, gidx);
            UMBRA_CHECK(dec.valid);
            UMBRA_CHECK(title_font.find_glyph(dec.codepoint) != nullptr);
            UMBRA_CHECK(body_font.find_glyph(dec.codepoint) != nullptr);
        }

        // Tabular digits invariance: "1111" and "8888" must have equal measured width
        const auto w1111 = body_font.measure_text("1111", 28.0f);
        const auto w8888 = body_font.measure_text("8888", 28.0f);
        UMBRA_CHECK(w1111.x > 0.0f);
        UMBRA_CHECK(std::fabs(w1111.x - w8888.x) <= 0.1f);

        // Word-wrapping by width
        const auto wrapped = body_font.wrap_lines(
            "Ação nenhuma me trará de volta, Lúcifer.", 28.0f, 220.0f);
        UMBRA_CHECK(wrapped.size() >= 2u);

        // Invalid UTF-8 increments counter safely during measure
        body_font.reset_invalid_utf8_count();
        (void)body_font.measure_text(std::string_view("OK\xFF!", 4), 24.0f);
        UMBRA_CHECK(body_font.invalid_utf8_count() >= 1u);

        // Shared Flipbook/vk_sprite25d quad emission (no legacy MultiLayerSprite25D!)
        RenderScene25D text_scene{};
        text_scene.viewport_world_height = 10.0f;
        TextStyle ts{};
        ts.font = FontId::BodyUi;
        ts.size_px = 28.0f;
        ts.outline_px = 1.5f;
        body_font.emit_text_quads(text_scene, "Ação", {100.0f, 100.0f}, 1920.0f, 1080.0f, TextAlign::Left, ts);
        UMBRA_CHECK(!text_scene.sprites.empty());
        for (const SpriteDrawCmd& cmd : text_scene.sprites) {
            UMBRA_CHECK(cmd.atlas == &body_font.atlas());
            UMBRA_CHECK(cmd.sprite == nullptr);
        }
    }

    // 3. LocalizationTable CSV, named placeholders, pseudo-locale & strict validator
    LocalizationTable loc;
    {
        auto lres = loc.load_csv_file((assets_dir / "localization" / "strings.csv").string(), "pt-BR");
        UMBRA_CHECK(lres.has_value());
        UMBRA_CHECK(loc.entry_count() >= 40u);
        UMBRA_CHECK(loc.tr("hud.pocao") == "Poção");
        UMBRA_CHECK(loc.tr("chefe.guardiao_floresta") == "Guardião da Floresta");
        UMBRA_CHECK(loc.tr("dialogo.alaric.intro.01") == "Ação nenhuma me trará de volta, Lúcifer.");

        // Named placeholder formatting
        const std::array<NamedFormatArg, 2> hp_args = {{
            {"cur", "85"},
            {"max", "100"}
        }};
        UMBRA_CHECK(loc.format_tr("hud.hp_fmt", hp_args) == "HP 85/100");

        const std::array<NamedFormatArg, 1> combo_args = {{{"hits", "50"}}};
        UMBRA_CHECK(loc.format_tr("hud.combo_fmt", combo_args).find("50") != std::string::npos);

        // Missing key visible marker + counter
        loc.reset_missing_key_count();
        const std::string_view missing = loc.tr("chave.inexistente.xyz");
        UMBRA_CHECK(missing.find("MISSING") != std::string_view::npos);
        UMBRA_CHECK(loc.missing_key_count() == 1u);

        // Pseudo-locale (~40% expansion preserving {placeholders})
        LocalizationTable pseudo = LocalizationTable::build_pseudo_locale(loc, "qps-PLOC");
        UMBRA_CHECK(pseudo.set_locale("qps-PLOC"));
        const std::string_view p_intro = pseudo.tr("dialogo.alaric.intro.01");
        UMBRA_CHECK(p_intro.size() > loc.tr("dialogo.alaric.intro.01").size());
        const std::string_view p_hp = pseudo.tr("hud.hp_fmt");
        UMBRA_CHECK(p_hp.find("{cur}") != std::string_view::npos);
        UMBRA_CHECK(p_hp.find("{max}") != std::string_view::npos);

        // Validator failure cases with named errors
        const auto err_hdr = LocalizationTable::validate_csv("foo,bar\na,b\n");
        UMBRA_CHECK(!err_hdr.has_value() && err_hdr.error().find("ERR_INVALID_CSV_HEADER") != std::string::npos);

        const auto err_dup = LocalizationTable::validate_csv("chave,pt-BR\na,1\na,2\n");
        UMBRA_CHECK(!err_dup.has_value() && err_dup.error().find("ERR_DUPLICATE_KEY") != std::string::npos);

        const auto err_empty = LocalizationTable::validate_csv("chave,pt-BR\na,\n");
        UMBRA_CHECK(!err_empty.has_value() && err_empty.error().find("ERR_EMPTY_VALUE") != std::string::npos);

        const std::array<std::string_view, 2> req_keys = {"a", "b"};
        const auto err_missing = LocalizationTable::validate_csv("chave,pt-BR\na,ok\n", req_keys);
        UMBRA_CHECK(!err_missing.has_value() && err_missing.error().find("ERR_MISSING_KEY") != std::string::npos);

        const std::array<std::string_view, 1> only_a = {"a"};
        const auto err_orphan = LocalizationTable::validate_csv("chave,pt-BR\na,ok\nextra,ok\n", only_a, true);
        UMBRA_CHECK(!err_orphan.has_value() && err_orphan.error().find("ERR_ORPHAN_KEY") != std::string::npos);

        const std::array<std::pair<std::string_view, std::string_view>, 1> exp_ph = {{{"k", "hits"}}};
        const auto err_ph = LocalizationTable::validate_csv("chave,pt-BR\nk,sem placeholder\n", {}, false, exp_ph);
        UMBRA_CHECK(!err_ph.has_value() && err_ph.error().find("ERR_PLACEHOLDER_MISMATCH") != std::string::npos);
    }

    // 4. SemanticInput & VirtualTouchPad (>= 64px, hit > visual, 3-touch, Potion, left-handed mirror)
    VirtualTouchPad pad;
    {
        InputBindings bindings = InputBindings::defaults();
        UMBRA_CHECK(bindings.get(SemanticAction::Potion).keyboard_code == kKeyQ);
        UMBRA_CHECK(bindings.get(SemanticAction::Potion).gamepad_code == kPadNorth);
        bindings.bind_keyboard(SemanticAction::Potion, kKeyE);
        UMBRA_CHECK(bindings.get(SemanticAction::Potion).keyboard_code == kKeyE);

        TouchControlsConfig tcfg{};
        tcfg.scale = 2.5f; // clamped to 1.4
        tcfg.opacity = 0.05f; // clamped to 0.2
        tcfg.mirrored_left_handed = false;
        tcfg.show_only_on_touch = true;
        pad.set_config(tcfg);
        UMBRA_CHECK(pad.config().scale <= 1.401f && pad.config().scale >= 1.399f);
        UMBRA_CHECK(pad.config().opacity >= 0.199f && pad.config().opacity <= 0.201f);
        UMBRA_CHECK(!pad.should_render(InputDeviceKind::Keyboard));
        UMBRA_CHECK(!pad.should_render(InputDeviceKind::Gamepad));
        UMBRA_CHECK(pad.should_render(InputDeviceKind::Touch));

        tcfg.scale = 1.0f;
        tcfg.opacity = 0.78f;
        pad.set_config(tcfg);
        pad.rebuild_layout(1920.0f, 1080.0f);
        UMBRA_CHECK(!pad.buttons().empty());

        const VirtualTouchButton* btn_jump = nullptr;
        const VirtualTouchButton* btn_atk = nullptr;
        const VirtualTouchButton* btn_potion = nullptr;
        for (const VirtualTouchButton& b : pad.buttons()) {
            UMBRA_CHECK(b.visual_rect.w >= 64.0f && b.visual_rect.h >= 64.0f);
            UMBRA_CHECK(b.hit_rect.w > b.visual_rect.w && b.hit_rect.h > b.visual_rect.h);
            if (b.action == SemanticAction::Jump) btn_jump = &b;
            if (b.action == SemanticAction::Attack) btn_atk = &b;
            if (b.action == SemanticAction::Potion) btn_potion = &b;
        }
        UMBRA_CHECK(btn_jump != nullptr && btn_atk != nullptr && btn_potion != nullptr);

        // 3 simultaneous touches: Analog Joystick Right + Jump + Attack
        const std::array<PointerSample, 3> multi = {{
            {1u, pad.joystick().base_center_x + pad.joystick().base_radius * 0.9f, pad.joystick().base_center_y, true},
            {2u, btn_jump->hit_rect.x + btn_jump->hit_rect.w * 0.5f, btn_jump->hit_rect.y + btn_jump->hit_rect.h * 0.5f, true},
            {3u, btn_atk->hit_rect.x + btn_atk->hit_rect.w * 0.5f, btn_atk->hit_rect.y + btn_atk->hit_rect.h * 0.5f, true}
        }};
        const SemanticInputState st_multi = pad.evaluate_state_with_joystick(multi, 0u);
        UMBRA_CHECK(st_multi.active_device == InputDeviceKind::Touch);
        UMBRA_CHECK(st_multi.move_x > 0.5f);
        UMBRA_CHECK(st_multi.was_pressed(SemanticAction::Jump));
        UMBRA_CHECK(st_multi.was_pressed(SemanticAction::Attack));

        // Dedicated potion touch button
        const std::array<PointerSample, 1> pot = {{
            {4u, btn_potion->hit_rect.x + btn_potion->hit_rect.w * 0.5f, btn_potion->hit_rect.y + btn_potion->hit_rect.h * 0.5f, true}
        }};
        const SemanticInputState st_pot = pad.evaluate_state(pot, 0u);
        UMBRA_CHECK(st_pot.was_pressed(SemanticAction::Potion));

        // Left-handed mirroring moves attack button to the opposite horizontal side
        const float atk_x_normal = btn_atk->visual_rect.x;
        tcfg.mirrored_left_handed = true;
        pad.set_config(tcfg);
        pad.rebuild_layout(1920.0f, 1080.0f);
        for (const VirtualTouchButton& b : pad.buttons()) {
            if (b.action == SemanticAction::Attack) {
                UMBRA_CHECK(b.visual_rect.x < 960.0f && atk_x_normal > 960.0f);
            }
        }
    }

    // 5. UiViewport responsiveness, UiContext keyboard/touch navigation & GPU-quad SliceHUD
    {
        const UiViewport vp_16_9 = UiViewport::compute(1920u, 1080u);
        UMBRA_CHECK(!vp_16_9.is_portrait);
        UMBRA_CHECK(std::fabs(vp_16_9.logical_w - 1920.0f) < 0.5f);
        UMBRA_CHECK(vp_16_9.safe_bounds().x >= 48.0f && vp_16_9.safe_bounds().y >= 48.0f);

        const UiViewport vp_wide = UiViewport::compute(2340u, 1080u);
        UMBRA_CHECK(!vp_wide.is_portrait);
        UMBRA_CHECK(vp_wide.logical_w > 2200.0f);
        UMBRA_CHECK(vp_wide.safe_bounds().x >= 48.0f);

        const UiViewport vp_port = UiViewport::compute(1080u, 1920u);
        UMBRA_CHECK(vp_port.is_portrait);

        UiAtlas ui_atlas;
        auto ua = ui_atlas.load_from_files(
            (assets_dir / "ui" / "ui_atlas.png").string(),
            (assets_dir / "ui" / "ui_atlas.json").string());
        UMBRA_CHECK(ua.has_value() && ui_atlas.valid());

        UiContext ctx;
        ctx.set_fonts(&title_font, &body_font);
        ctx.set_ui_atlas(&ui_atlas);
        ctx.set_localization(&loc);

        // Keyboard-only menu navigation (no mouse)
        RenderScene25D menu_scene{};
        SemanticInputState si0{};
        ctx.begin_frame(menu_scene, vp_16_9, si0);
        UMBRA_CHECK(ctx.draw_title_menu() == -1);
        ctx.end_frame();
        UMBRA_CHECK(ctx.item_count() == 4);
        UMBRA_CHECK(ctx.focused_index() == 0);
        UMBRA_CHECK(!menu_scene.sprites.empty());
        for (const SpriteDrawCmd& cmd : menu_scene.sprites) {
            UMBRA_CHECK(cmd.atlas != nullptr && cmd.sprite == nullptr);
        }

        SemanticInputState si_down{};
        si_down.set_held(SemanticAction::MoveDown, true);
        si_down.compute_edges(0u);
        ctx.begin_frame(menu_scene, vp_16_9, si_down);
        (void)ctx.draw_title_menu();
        ctx.end_frame();
        UMBRA_CHECK(ctx.focused_index() == 1);

        SemanticInputState si_confirm{};
        si_confirm.set_held(SemanticAction::Confirm, true);
        si_confirm.compute_edges(0u);
        ctx.begin_frame(menu_scene, vp_16_9, si_confirm);
        const int clicked = ctx.draw_title_menu();
        ctx.end_frame();
        UMBRA_CHECK(clicked == 1);

        // Dialogue box & Slice HUD emit GPU quads only (0 legacy sprites)
        RenderScene25D hud_scene{};
        SliceHudData hd{};
        hd.hp = 82.0f;
        hd.max_hp = 100.0f;
        hd.aura = 65.0f;
        hd.max_aura = 100.0f;
        hd.combo_count = 50u;
        hd.potions = 3u;
        hd.boss_active = true;
        hd.boss_name_key = "chefe.guardiao_floresta";
        hd.boss_hp = 550.0f;
        hd.boss_max_hp = 850.0f;
        hd.boss_phase = 2u;

        ctx.begin_frame(hud_scene, vp_16_9, si0);
        ctx.draw_slice_hud(hd, &pad, true);
        (void)ctx.draw_dialogue_box("dialogo.alaric.nome", "dialogo.alaric.intro.01", true);
        ctx.end_frame();
        UMBRA_CHECK(hud_scene.sprites.size() > 20u);
        for (const SpriteDrawCmd& cmd : hud_scene.sprites) {
            UMBRA_CHECK(cmd.atlas != nullptr && cmd.sprite == nullptr);
        }
    }

    // 6. Save v1 -> v2 automatic migration + v2 CRC32 persistence
    {
        // Construct a valid Save v1 text payload with real IEEE 802.3 CRC32
        const std::string v1_payload =
            "# Umbra25D Save v1\n"
            "version=1\n"
            "current_room_id=1\n"
            "checkpoint_x=2.5000\n"
            "checkpoint_y=-1.7000\n"
            "player_hp=75.0000\n"
            "player_max_hp=100.0000\n"
            "rooms_visited_mask=3\n"
            "rooms_cleared_mask=1\n"
            "enemies_defeated=5\n"
            "perfect_dodges=2\n"
            "boss_defeated=0\n";
        const uint32_t v1_crc = compute_crc32(std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(v1_payload.data()), v1_payload.size()));
        std::array<char, 16> crc_hex{};
        std::snprintf(crc_hex.data(), crc_hex.size(), "%08X", v1_crc);
        const std::string v1_text = v1_payload + "crc32=" + crc_hex.data() + "\n";

        auto mig = deserialize_save_text(v1_text);
        UMBRA_CHECK(mig.has_value());
        if (mig) {
            UMBRA_CHECK(mig->version == 2u);
            UMBRA_CHECK(mig->current_room_id == 1u);
            UMBRA_CHECK(mig->locale == "pt-BR");
            UMBRA_CHECK(std::fabs(mig->touch_scale - 1.0f) < 1e-4f);
            UMBRA_CHECK(std::fabs(mig->touch_opacity - 0.78f) < 1e-4f);
            UMBRA_CHECK(!mig->touch_mirrored);
            UMBRA_CHECK(mig->blood_accessibility == 0u);
        }

        // Save v2 round-trip persisting locale, touch config & blood accessibility
        SaveData v2{};
        v2.version = 2u;
        v2.current_room_id = 2u;
        v2.locale = "qps-PLOC";
        v2.touch_scale = 1.25f;
        v2.touch_opacity = 0.55f;
        v2.touch_mirrored = true;
        v2.blood_accessibility = 1u;

        const std::string v2_text = serialize_save_text(v2);
        auto v2_loaded = deserialize_save_text(v2_text);
        UMBRA_CHECK(v2_loaded.has_value());
        if (v2_loaded) {
            UMBRA_CHECK(v2_loaded->version == 2u);
            UMBRA_CHECK(v2_loaded->locale == "qps-PLOC");
            UMBRA_CHECK(std::fabs(v2_loaded->touch_scale - 1.25f) < 1e-3f);
            UMBRA_CHECK(std::fabs(v2_loaded->touch_opacity - 0.55f) < 1e-3f);
            UMBRA_CHECK(v2_loaded->touch_mirrored);
            UMBRA_CHECK(v2_loaded->blood_accessibility == 1u);
        }
    }
}

void test_ui_art_pass_p31() {
    using namespace umbra::ui;
    using namespace umbra::input;
    using namespace umbra::rhi;

    const std::filesystem::path repo_root =
        std::filesystem::path(__FILE__).parent_path().parent_path();
    const std::filesystem::path assets_dir = repo_root / "assets";
    const std::string ui_png = (assets_dir / "ui/ui_atlas.png").string();
    const std::string ui_json = (assets_dir / "ui/ui_atlas.json").string();
    const std::string title_png = (assets_dir / "fonts/title_gothic.png").string();
    const std::string title_json = (assets_dir / "fonts/title_gothic.json").string();
    const std::string body_png = (assets_dir / "fonts/body_ui.png").string();
    const std::string body_json = (assets_dir / "fonts/body_ui.json").string();
    const std::string csv_path = (assets_dir / "localization/strings.csv").string();

    UiAtlas uia{};
    auto lr = uia.load_from_files(ui_png, ui_json);
    UMBRA_CHECK(lr.has_value());
    UMBRA_CHECK(uia.valid());
    UMBRA_CHECK(uia.atlas.width <= 2048u && uia.atlas.height <= 2048u);
    UMBRA_CHECK(uia.has_button_states);
    UMBRA_CHECK(uia.has_slot_icons);
    // 4 distinct button state UV rects
    UMBRA_CHECK(uia.uv_button_normal.v != uia.uv_button_focus.v);
    UMBRA_CHECK(uia.uv_button_focus.v != uia.uv_button_pressed.v);
    UMBRA_CHECK(uia.uv_button_pressed.v != uia.uv_button_disabled.v);
    // 4 distinct slot icon UV rects
    UMBRA_CHECK(uia.slot_uv(0u).u != uia.slot_uv(1u).u);
    UMBRA_CHECK(uia.slot_uv(1u).u != uia.slot_uv(2u).u);
    UMBRA_CHECK(uia.slot_uv(2u).u != uia.slot_uv(3u).u);

    FontAtlas tf{};
    FontAtlas bf{};
    UMBRA_CHECK(tf.load_from_files(title_png, title_json).has_value());
    UMBRA_CHECK(bf.load_from_files(body_png, body_json).has_value());

    LocalizationTable loc{};
    UMBRA_CHECK(loc.load_csv_file(csv_path, "pt-BR").has_value());
    UMBRA_CHECK(loc.entry_count() >= 91u);
    auto qps = LocalizationTable::build_pseudo_locale(loc, "qps-PLOC");
    UMBRA_CHECK(qps.entry_count() == loc.entry_count());

    UiContext ui{};
    ui.set_fonts(&tf, &bf);
    ui.set_ui_atlas(&uia);
    ui.set_localization(&loc);
    const UiViewport vp = UiViewport::compute(1920u, 1080u);

    // Disabled button must never activate on click or Confirm
    {
        SemanticInputState sem{};
        sem.set_held(SemanticAction::Confirm, true);
        sem.compute_edges(0u);
        RenderScene25D sc{};
        ui.begin_frame(sc, vp, sem, true, 200.0f, 200.0f, true);
        const bool activated = ui.button_ex(
            {100.0f, 160.0f, 360.0f, 72.0f},
            "habilidades.bloqueado",
            ButtonVisualState::Disabled,
            {0.90f, 0.18f, 0.24f, 1.0f},
            true);
        ui.end_frame();
        UMBRA_CHECK(!activated);
        UMBRA_CHECK(!sc.sprites.empty());
    }

    // All 5 new structural screens must emit pure GPU quads with zero missing localization keys
    const umbra::math::Vec4 accent{0.90f, 0.18f, 0.24f, 1.0f};
    loc.reset_missing_key_count();
    for (int screen = 0; screen < 5; ++screen) {
        SemanticInputState sem{};
        RenderScene25D sc{};
        ui.begin_frame(sc, vp, sem);
        if (screen == 0) (void)ui.draw_options_menu(accent);
        else if (screen == 1) (void)ui.draw_skill_prep_screen(0, accent);
        else if (screen == 2) (void)ui.draw_shop_screen(1250u, accent);
        else if (screen == 3) (void)ui.draw_death_screen(accent);
        else (void)ui.draw_victory_screen(accent);
        ui.end_frame();
        UMBRA_CHECK(!sc.sprites.empty());
        for (const SpriteDrawCmd& cmd : sc.sprites) {
            UMBRA_CHECK(cmd.atlas != nullptr);
            UMBRA_CHECK(cmd.z_layer >= 7.0f);
        }
    }
    UMBRA_CHECK(loc.missing_key_count() == 0u);
}

void test_prompt32_hud_and_proposals() {
    using namespace umbra::ui;
    using namespace umbra::input;
    using namespace umbra::rhi;
    using namespace umbra::game;

    const std::filesystem::path repo_root =
        std::filesystem::path(__FILE__).parent_path().parent_path();
    const std::filesystem::path assets_dir = repo_root / "assets";

    // 1. Virtual Analog Joystick (no arrow buttons, deadzone, magnitude, clamp, center return, mirror)
    {
        VirtualTouchPad pad{};
        TouchControlsConfig cfg{};
        cfg.scale = 1.0f;
        cfg.opacity = 0.85f;
        cfg.mirrored_left_handed = false;
        pad.set_config(cfg);
        pad.rebuild_layout(1920.0f, 1080.0f);

        // Zero arrow D-pad buttons must remain
        for (const VirtualTouchButton& b : pad.buttons()) {
            UMBRA_CHECK(b.action != SemanticAction::MoveLeft);
            UMBRA_CHECK(b.action != SemanticAction::MoveRight);
            UMBRA_CHECK(b.action != SemanticAction::MoveUp);
            UMBRA_CHECK(b.action != SemanticAction::MoveDown);
            UMBRA_CHECK(b.visual_rect.w >= 64.0f && b.visual_rect.h >= 64.0f);
            UMBRA_CHECK(b.hit_rect.w > b.visual_rect.w);
        }
        UMBRA_CHECK(pad.joystick().base_radius >= VirtualJoystick::kMinBaseRadiusPx);
        UMBRA_CHECK(pad.joystick().hit_radius > pad.joystick().base_radius);
        const float normal_cx = pad.joystick().base_center_x;

        // Deadzone check (tiny movement near center produces zero magnitude)
        PointerSample inside_dz{1u, pad.joystick().base_center_x + 8.0f, pad.joystick().base_center_y, true};
        auto st_dz = pad.evaluate_state_with_joystick(std::span(&inside_dz, 1u), 0u);
        UMBRA_CHECK(pad.joystick().magnitude == 0.0f);
        UMBRA_CHECK(st_dz.move_x == 0.0f && st_dz.move_y == 0.0f);

        // Full right drag (clamped to base_radius, magnitude == 1.0)
        PointerSample full_right{1u, pad.joystick().base_center_x + 250.0f, pad.joystick().base_center_y, true};
        auto st_r = pad.evaluate_state_with_joystick(std::span(&full_right, 1u), st_dz.held_mask);
        UMBRA_CHECK(pad.joystick().active);
        UMBRA_CHECK(pad.joystick().knob_offset_x <= pad.joystick().base_radius + 0.01f);
        UMBRA_CHECK(pad.joystick().magnitude > 0.99f);
        UMBRA_CHECK(st_r.move_x > 0.95f);
        UMBRA_CHECK(st_r.is_held(SemanticAction::MoveRight));

        // Release returns knob to exact center
        PointerSample release{1u, pad.joystick().base_center_x + 250.0f, pad.joystick().base_center_y, false};
        (void)pad.evaluate_state_with_joystick(std::span(&release, 1u), st_r.held_mask);
        UMBRA_CHECK(!pad.joystick().active);
        UMBRA_CHECK(pad.joystick().knob_offset_x == 0.0f && pad.joystick().knob_offset_y == 0.0f);
        UMBRA_CHECK(pad.joystick().magnitude == 0.0f);

        // Left-handed mirror moves joystick to right half
        cfg.mirrored_left_handed = true;
        pad.set_config(cfg);
        pad.rebuild_layout(1920.0f, 1080.0f);
        UMBRA_CHECK(pad.joystick().base_center_x > 960.0f);
        UMBRA_CHECK(std::abs((pad.joystick().base_center_x + normal_cx) - 1920.0f) < 1.0f);
    }

    // 2. Stage Title Banner (visible at start, auto-fades out, never blocks input)
    {
        StageBannerState banner{};
        banner.reset("fase.titulo_1");
        UMBRA_CHECK(banner.visible());
        UMBRA_CHECK(!banner.blocks_input);
        UMBRA_CHECK(banner.alpha() == 1.0f);
        banner.tick(banner.hold_sec + banner.fade_sec * 0.5f);
        UMBRA_CHECK(banner.visible());
        UMBRA_CHECK(banner.alpha() < 0.6f && banner.alpha() > 0.4f);
        banner.tick(banner.fade_sec);
        UMBRA_CHECK(!banner.visible());
        UMBRA_CHECK(banner.alpha() == 0.0f);
        UMBRA_CHECK(!banner.blocks_input);
    }

    // 3. Versioned Metadata Schemas (Equipment, Wallet, Runes, 3-4 Room Stage Graph)
    {
        EquipmentItem eq{};
        eq.id = "blade_ash_01";
        eq.name_key = "equip.arma";
        eq.slot = EquipSlot::Weapon;
        eq.rarity = ItemRarity::Relic;
        UMBRA_CHECK(eq.validate().has_value());
        EquipmentItem bad_eq = eq;
        bad_eq.schema_version = 99u;
        UMBRA_CHECK(!bad_eq.validate().has_value());

        Loadout6 loadout{};
        loadout.equip(eq);
        UMBRA_CHECK(loadout.equipped_id(EquipSlot::Weapon) == "blade_ash_01");
        loadout.unequip(EquipSlot::Weapon);
        UMBRA_CHECK(loadout.equipped_id(EquipSlot::Weapon).empty());

        WalletState wallet{};
        wallet.gold_example = 4200u;
        wallet.raw_material_example = 185u;
        wallet.mystic_currency_example = 70u;
        UMBRA_CHECK(wallet.validate().has_value());

        RuneTreeState tree = RuneTreeState::make_default();
        UMBRA_CHECK(tree.validate().has_value());
        tree.select_focus(RuneFocus::Drop, true);
        UMBRA_CHECK(tree.active_focus == RuneFocus::Drop && tree.full_focus_committed);
        tree.select_node("def_res");
        UMBRA_CHECK(tree.active_focus == RuneFocus::Defense && tree.selected_node_id == "def_res");

        StageRoomGraph graph = StageRoomGraph::make_sample_4room();
        UMBRA_CHECK(graph.validate().has_value());
        StageRoomGraph bad_graph = graph;
        bad_graph.rooms.resize(2u);
        UMBRA_CHECK(!bad_graph.validate().has_value());
    }

    // 4. Seamless Room Traversal Structural Proof (zero loading/fade, momentum/timer/HUD preserved, GO clears)
    {
        StageRoomGraph graph = StageRoomGraph::make_sample_4room();
        RoomTraversalState trav{};
        trav.stage_elapsed_sec = 42.5f;
        trav.player_vx = 7.4f;
        trav.player_vy = 2.1f;
        trav.player_x = 18.2f;
        UMBRA_CHECK(!trav.try_cross_threshold(graph)); // locked until cleared
        trav.mark_room_cleared(graph);
        UMBRA_CHECK(trav.go_indicator_visible);
        UMBRA_CHECK(trav.try_cross_threshold(graph));
        UMBRA_CHECK(trav.active_room_idx == 1u);
        UMBRA_CHECK(!trav.go_indicator_visible);
        UMBRA_CHECK(trav.hud_visible);
        UMBRA_CHECK(trav.loading_screens_triggered == 0u);
        UMBRA_CHECK(trav.fade_transitions_triggered == 0u);
        UMBRA_CHECK(std::abs(trav.stage_elapsed_sec - 42.5f) < 1e-4f);
        UMBRA_CHECK(std::abs(trav.player_vx - 7.4f) < 1e-4f);
        UMBRA_CHECK(std::abs(trav.player_vy - 2.1f) < 1e-4f);

        // Advance to boss room (room 3): HUD hides for boss intro cinematic, zero loading/fade
        trav.active_room_idx = 2u;
        trav.mark_room_cleared(graph);
        trav.player_x = 55.0f;
        UMBRA_CHECK(trav.try_cross_threshold(graph));
        UMBRA_CHECK(trav.active_room_idx == 3u);
        UMBRA_CHECK(trav.boss_cinematic_active);
        UMBRA_CHECK(!trav.hud_visible);
        UMBRA_CHECK(trav.loading_screens_triggered == 0u);
        UMBRA_CHECK(trav.fade_transitions_triggered == 0u);
    }

    // 5. Save v2 backwards-compatible persistence of profile portrait, hero, rune focus/node, loadout
    {
        SaveData s{};
        s.version = 2u;
        s.profile_portrait_id = 1u;
        s.selected_hero_id = 1u;
        s.rune_focus = 2u;
        s.selected_rune_node_id = "drp_luck";
        s.equipped_loadout = "5:blade_ash_01";
        const std::string blob = serialize_save_text(s);
        auto loaded = deserialize_save_text(blob);
        UMBRA_CHECK(loaded.has_value());
        UMBRA_CHECK(loaded->version == 2u);
        UMBRA_CHECK(loaded->profile_portrait_id == 1u);
        UMBRA_CHECK(loaded->selected_hero_id == 1u);
        UMBRA_CHECK(loaded->rune_focus == 2u);
        UMBRA_CHECK(loaded->selected_rune_node_id == "drp_luck");
        UMBRA_CHECK(loaded->equipped_loadout == "5:blade_ash_01");
    }

    // 6. UiP32Atlas + HUD v3.2 + All 6 new proposal screens emit pure GPU quads with zero missing keys
    {
        UiAtlas uia{};
        UiP32Atlas p32{};
        FontAtlas tf{};
        FontAtlas bf{};
        LocalizationTable loc{};
        UMBRA_CHECK(uia.load_from_files((assets_dir / "ui/ui_atlas.png").string(), (assets_dir / "ui/ui_atlas.json").string()).has_value());
        UMBRA_CHECK(p32.load_from_files((assets_dir / "ui/ui_p32_atlas.png").string(), (assets_dir / "ui/ui_p32_atlas.json").string()).has_value());
        UMBRA_CHECK(p32.atlas.width <= 2048u && p32.atlas.height <= 2048u);
        UMBRA_CHECK(tf.load_from_files((assets_dir / "fonts/title_gothic.png").string(), (assets_dir / "fonts/title_gothic.json").string()).has_value());
        UMBRA_CHECK(bf.load_from_files((assets_dir / "fonts/body_ui.png").string(), (assets_dir / "fonts/body_ui.json").string()).has_value());
        UMBRA_CHECK(loc.load_csv_file((assets_dir / "localization/strings.csv").string(), "pt-BR").has_value());
        UMBRA_CHECK(loc.entry_count() >= 165u);

        UiContext ui{};
        ui.set_fonts(&tf, &bf);
        ui.set_ui_atlas(&uia);
        ui.set_p32_atlas(&p32);
        ui.set_localization(&loc);
        const UiViewport vp = UiViewport::compute(1920u, 1080u);
        VirtualTouchPad pad{};
        pad.rebuild_layout(vp.logical_w, vp.logical_h);
        SliceHudData hud{};
        hud.boss_active = true;
        hud.combo_count = 50u;
        Loadout6 loadout{};
        WalletState wallet{};
        RuneTreeState tree = RuneTreeState::make_default();
        StageBannerState banner{};
        const std::array<std::array<float, 3>, 2> ebars = {{{1100.0f, 440.0f, 0.65f}, {1360.0f, 460.0f, 0.35f}}};

        loc.reset_missing_key_count();
        for (int idx = 0; idx < 7; ++idx) {
            SemanticInputState sem{};
            RenderScene25D sc{};
            ui.begin_frame(sc, vp, sem);
            if (idx == 0) ui.draw_combat_hud_p32(hud, &pad, true, 0u, 12u, 1u, 42.0f, 0u, 4u, true, false, &banner, ebars);
            else if (idx == 1) ui.draw_hero_select_screen(HeroId::Alaric);
            else if (idx == 2) ui.draw_equipment_screen(HeroId::Alaric, loadout, wallet);
            else if (idx == 3) ui.draw_mystic_shop_screen(wallet);
            else if (idx == 4) ui.draw_pvp_arena_screen(HeroId::Alaric, HeroId::Roderick);
            else if (idx == 5) ui.draw_runes_orbit_screen(tree);
            else ui.draw_combat_hud_p32(hud, &pad, false, 0u, 12u, 1u, 95.0f, 3u, 4u, false, true, nullptr, {});
            ui.end_frame();
            UMBRA_CHECK(!sc.sprites.empty());
            for (const SpriteDrawCmd& cmd : sc.sprites) {
                UMBRA_CHECK(cmd.atlas != nullptr);
                UMBRA_CHECK(cmd.z_layer >= 7.0f);
            }
        }
        UMBRA_CHECK(loc.missing_key_count() == 0u);
    }
}

void test_prompt33_depth_animation() {
    using namespace umbra::ui;
    using namespace umbra::art;
    using namespace umbra::rhi;
    using namespace umbra::input;

    const auto root = test_repo_root();

    // 1. Load all UI atlases (P3.1, P3.2, P3.3) within 2048x2048 budget
    UiAtlas ui_atlas{};
    UMBRA_CHECK(ui_atlas.load_from_files(
        (root / "assets/ui/ui_atlas.png").string(),
        (root / "assets/ui/ui_atlas.json").string()).has_value());

    UiP32Atlas p32{};
    UMBRA_CHECK(p32.load_from_files(
        (root / "assets/ui/ui_p32_atlas.png").string(),
        (root / "assets/ui/ui_p32_atlas.json").string()).has_value());

    UiP33Atlas p33{};
    const auto p33_ok = p33.load_from_files(
        (root / "assets/ui/ui_p33_atlas.png").string(),
        (root / "assets/ui/ui_p33_atlas.json").string());
    UMBRA_CHECK(p33_ok.has_value());
    UMBRA_CHECK(p33.valid());
    UMBRA_CHECK(p33.atlas.width <= 2048u && p33.atlas.height <= 2048u);

    // 2. Verify hollow portrait ring aperture is truly transparent (alpha == 0 at exact center)
    const int ring_cx = static_cast<int>((p33.uv_portrait_ring_hollow.u + p33.uv_portrait_ring_hollow.w * 0.5f) * static_cast<float>(p33.atlas.width));
    const int ring_cy = static_cast<int>((p33.uv_portrait_ring_hollow.v + p33.uv_portrait_ring_hollow.h * 0.5f) * static_cast<float>(p33.atlas.height));
    const std::size_t center_idx = (static_cast<std::size_t>(ring_cy) * p33.atlas.width + static_cast<std::size_t>(ring_cx)) * 4u + 3u;
    UMBRA_CHECK(center_idx < p33.atlas.albedo_rgba8.size());
    UMBRA_CHECK(p33.atlas.albedo_rgba8[center_idx] == 0u);

    // 3. Verify all 5 heroes map to distinct dedicated portraits (never Alaric fallback)
    for (std::uint8_t i = 0; i < 5u; ++i) {
        const FlipbookAtlas* pa = nullptr;
        UvRect uv{};
        UMBRA_CHECK(p33.dedicated_portrait_for(i, &p32, pa, uv));
        UMBRA_CHECK(pa != nullptr && pa->valid());
        UMBRA_CHECK(uv.w > 0.0f && uv.h > 0.0f);
    }
    // Confirm Morgana != Calenor != Borin UV regions
    UMBRA_CHECK(p33.uv_portrait_morgana.u != p33.uv_portrait_calenor.u);
    UMBRA_CHECK(p33.uv_portrait_calenor.u != p33.uv_portrait_borin.u);

    // 4. ParallaxRig strict ordering & camera scroll deltas
    ParallaxRig rig{};
    UMBRA_CHECK(rig.is_strictly_ordered());
    const auto o0 = rig.offset_for(0, 200.0f, 0.0f);
    const auto o2 = rig.offset_for(2, 200.0f, 0.0f);
    const auto o4 = rig.offset_for(4, 200.0f, 0.0f);
    UMBRA_CHECK(std::fabs(o0.x) < std::fabs(o2.x));
    UMBRA_CHECK(std::fabs(o2.x) < std::fabs(o4.x));

    // 5. Ground shadow shrinks & fades with jump height
    const auto sh_ground = GroundShadowState::compute(0.0f, 180.0f, 38.0f, 0.80f);
    const auto sh_air = GroundShadowState::compute(2.0f, 180.0f, 38.0f, 0.80f);
    UMBRA_CHECK(sh_air.width_px < sh_ground.width_px);
    UMBRA_CHECK(sh_air.alpha < sh_ground.alpha);

    // 6. FloatingDamageEntry (normal vs Crit)
    FloatingDamageEntry dmg_n{145, false, 960.0f, 540.0f, 0.25f, 0.85f};
    FloatingDamageEntry dmg_c{420, true, 960.0f, 540.0f, 0.25f, 0.85f};
    UMBRA_CHECK(dmg_n.alive() && dmg_c.alive());
    UMBRA_CHECK(dmg_c.scale() > dmg_n.scale());
    UMBRA_CHECK(dmg_c.screen_pos().y < dmg_n.screen_pos().y);

    // 7. HeroSwapTransition & Timeline canon invariants
    PresentationTimelineConfig cfg{};
    UMBRA_CHECK(std::fabs(cfg.combo_window_sec - 1.6f) < 1e-4f);
    HeroSwapTransition swap{};
    swap.trigger(HeroId::Roderick, cfg.hero_swap_sec);
    UMBRA_CHECK(swap.active());
    swap.tick(0.21f);
    UMBRA_CHECK(swap.aura_bloom() > 0.8f);
    swap.tick(0.30f);
    UMBRA_CHECK(!swap.active());
    UMBRA_CHECK(swap.to_hero == HeroId::Roderick);

    // 8. Dash trail & combo milestone pulse
    DashTrailState dt{};
    const auto samples = dt.compute_samples(800.0f, 600.0f, 1.0f);
    UMBRA_CHECK(samples[0].x < 800.0f && samples[1].x < samples[0].x);
    UMBRA_CHECK(combo_milestone_pulse(100u, 0.1f, 2.5f) >= 1.0f);

    // 9. Offscreen threat pulse bounds
    OffscreenThreatIndicator th{true, 0.52f, 1.0f};
    UMBRA_CHECK(th.pulse_scale(0.0f) >= 0.85f && th.pulse_alpha(0.0f) >= 0.50f);

    // 10. Regression check: Prompt 3.1 approved title menu & Prompt 3.3 HUD emit pure GPU quads (z >= 7.0)
    FontAtlas title_f{}, body_f{};
    UMBRA_CHECK(title_f.load_from_files(
        (root / "assets/fonts/title_gothic.png").string(),
        (root / "assets/fonts/title_gothic.json").string()).has_value());
    UMBRA_CHECK(body_f.load_from_files(
        (root / "assets/fonts/body_ui.png").string(),
        (root / "assets/fonts/body_ui.json").string()).has_value());
    LocalizationTable loc{};
    UMBRA_CHECK(loc.load_csv_file((root / "assets/localization/strings.csv").string(), "pt-BR").has_value());

    UiContext ctx{};
    ctx.set_fonts(&title_f, &body_f);
    ctx.set_ui_atlas(&ui_atlas);
    ctx.set_p32_atlas(&p32);
    ctx.set_p33_atlas(&p33);
    ctx.set_localization(&loc);
    const UiViewport vp = UiViewport::compute(1920u, 1080u);
    SemanticInputState sem{};

    RenderScene25D menu_scene{};
    ctx.begin_frame(menu_scene, vp, sem);
    (void)ctx.draw_title_menu();
    ctx.end_frame();
    UMBRA_CHECK(!menu_scene.sprites.empty());
    for (const auto& cmd : menu_scene.sprites) {
        UMBRA_CHECK(cmd.atlas != nullptr && cmd.z_layer >= 7.0f);
    }

    RenderScene25D hud_scene{};
    VirtualTouchPad pad{};
    pad.rebuild_layout(vp.logical_w, vp.logical_h);
    SliceHudData hud{};
    hud.hp = 82.0f;
    hud.max_hp = 100.0f;
    hud.combo_count = 50u;
    hud.boss_active = true;
    std::array<FloatingDamageEntry, 1> fds{{dmg_c}};
    std::array<OffscreenThreatIndicator, 1> ths{{th}};
    std::array<std::uint8_t, 3> buffs{{0u, 1u, 2u}};
    ctx.begin_frame(hud_scene, vp, sem);
    ctx.draw_parallax_gothic_stage(180.0f, 0.0f, 1.2f, rig);
    ctx.draw_hero_actor_25d(HeroId::Alaric, 680.0f, 860.0f, 0.35f, 360.0f, 1.2f, true, 0.45f, true, 0.8f, 1.0f, 7.55f);
    ctx.draw_painted_threshold_arch(1650.0f, 864.0f, 1.0f, true, 1.2f, {0.90f, 0.18f, 0.24f, 1.0f}, 7.75f);
    ctx.draw_combat_hud_p33(hud, &pad, true, 0u, 12u, 1u, 42.0f, 2u, 4u, true, false, nullptr, {}, fds, ths, buffs, 1.2f, cfg);
    ctx.end_frame();
    UMBRA_CHECK(hud_scene.sprites.size() > 60u);
    for (const auto& cmd : hud_scene.sprites) {
        UMBRA_CHECK(cmd.atlas != nullptr && cmd.z_layer >= 7.0f);
    }
}

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
void test_stage3_normal_lighting_and_contact_shadow() {
    if (!umbra::rhi::is_vulkan_backend_available()) {
        return;
    }

    auto backend = umbra::rhi::create_vulkan_backend(256u, 144u);
    UMBRA_CHECK(backend != nullptr);
    if (!backend) {
        return;
    }

    auto sample_luma = [&](int px, int py) -> float {
        const auto fb = backend->framebuffer_rgb8();
        const std::size_t idx = (static_cast<std::size_t>(py) * 256u + static_cast<std::size_t>(px)) * 3u;
        if (idx + 2u >= fb.size()) {
            return 0.0f;
        }
        return (static_cast<float>(fb[idx]) + static_cast<float>(fb[idx + 1u]) + static_cast<float>(fb[idx + 2u])) / 3.0f;
    };

    // 1. Normal-mapped FlipbookAtlas vs flat fallback (missing normal_rgba8)
    umbra::art::FlipbookAtlas flat_atlas{};
    flat_atlas.atlas_id = 9001u;
    flat_atlas.content_version = 1u;
    flat_atlas.width = 16u;
    flat_atlas.height = 16u;
    flat_atlas.albedo_rgba8.resize(16u * 16u * 4u);
    for (std::size_t i = 0u; i < 16u * 16u; ++i) {
        flat_atlas.albedo_rgba8[i * 4u + 0u] = 190u;
        flat_atlas.albedo_rgba8[i * 4u + 1u] = 190u;
        flat_atlas.albedo_rgba8[i * 4u + 2u] = 190u;
        flat_atlas.albedo_rgba8[i * 4u + 3u] = 255u;
    }

    umbra::art::FlipbookAtlas normal_atlas = flat_atlas;
    normal_atlas.atlas_id = 9002u;
    normal_atlas.normal_rgba8.resize(16u * 16u * 4u);
    for (std::size_t i = 0u; i < 16u * 16u; ++i) {
        // Strongly tilted normal pointing away from right-side light (-X, -Y, +Z)
        normal_atlas.normal_rgba8[i * 4u + 0u] = 24u;
        normal_atlas.normal_rgba8[i * 4u + 1u] = 24u;
        normal_atlas.normal_rgba8[i * 4u + 2u] = 180u;
        normal_atlas.normal_rgba8[i * 4u + 3u] = 255u;
    }

    umbra::rhi::RenderScene25D scene{};
    scene.camera_pos = {0.0f, 0.0f};
    scene.viewport_world_height = 6.0f;
    scene.sun.dir = umbra::math::normalize(umbra::math::Vec3{-0.85f, -0.45f, -0.25f});
    scene.sun.color = {1.0f, 0.95f, 0.90f};
    scene.sun.intensity = 1.6f;

    umbra::rhi::SpriteDrawCmd sp{};
    sp.atlas = &flat_atlas;
    sp.world_pos = {0.0f, 0.0f};
    sp.world_size = {3.0f, 3.0f};
    sp.pivot = {0.5f, 0.5f};
    sp.z_layer = 1.0f;
    sp.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
    sp.material.rim_intensity = 0.0f;
    scene.sprites = {sp};

    backend->render_frame(scene);
    const float flat_center_luma = sample_luma(128, 72);
    UMBRA_CHECK(flat_center_luma > 20.0f);

    sp.atlas = &normal_atlas;
    scene.sprites = {sp};
    backend->render_frame(scene);
    const float tilted_center_luma = sample_luma(128, 72);
    UMBRA_CHECK(std::fabs(flat_center_luma - tilted_center_luma) > 5.0f);

    // 2. SceneLightingUBO point light + Fresnel rim boost
    scene.lights.push_back(umbra::rhi::PointLight25D{
        {-1.5f, 0.5f, 1.8f},
        {1.0f, 0.35f, 0.25f},
        2.8f,
        6.0f
    });
    sp.material.rim_intensity = 2.0f;
    sp.material.rim_color = {0.5f, 0.7f, 1.0f};
    scene.sprites = {sp};
    backend->render_frame(scene);
    const float lit_rim_luma = sample_luma(128, 72);
    UMBRA_CHECK(lit_rim_luma > tilted_center_luma + 5.0f);

    // 3. Alpha-blended elliptical contact shadow on platform
    umbra::rhi::RenderScene25D sh_scene{};
    sh_scene.camera_pos = {0.0f, -0.5f};
    sh_scene.viewport_world_height = 4.0f;
    sh_scene.sun.dir = umbra::math::normalize(umbra::math::Vec3{0.0f, -0.8f, -0.6f});
    sh_scene.sun.color = {0.9f, 0.92f, 1.0f};
    sh_scene.sun.intensity = 1.4f;
    sh_scene.platforms.push_back(umbra::rhi::PlatformDrawCmd{
        {-5.0f, -2.5f, 5.0f, -0.5f},
        false
    });

    // Baseline platform brightness without shadow
    backend->render_frame(sh_scene);
    const float plat_unshadowed = sample_luma(128, 74);

    // Add sprite standing on platform at y = -0.5 (feet at -0.5 -> pivot bottom-center)
    umbra::rhi::SpriteDrawCmd stand{};
    stand.atlas = &flat_atlas;
    stand.world_pos = {0.0f, -0.5f};
    stand.world_size = {2.0f, 2.0f};
    stand.pivot = {0.5f, 1.0f};
    stand.z_layer = 1.0f;
    stand.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
    sh_scene.sprites.push_back(stand);

    backend->render_frame(sh_scene);
    // Just below feet center (ellipse center) vs far edge of platform
    const float shadow_center = sample_luma(128, 74);
    const float plat_far = sample_luma(220, 74);
    UMBRA_CHECK(plat_unshadowed > 5.0f);
    UMBRA_CHECK(shadow_center < plat_far);

    // 4. UI flipbook (z_layer >= 7.0f) with a normal-mapped FlipbookAtlas remains unlit
    // regardless of world directional/point lighting.
    umbra::rhi::SpriteDrawCmd ui_sp{};
    ui_sp.atlas = &normal_atlas;
    ui_sp.world_pos = {0.0f, 0.0f};
    ui_sp.world_size = {3.0f, 3.0f};
    ui_sp.pivot = {0.5f, 0.5f};
    ui_sp.z_layer = 7.0f;
    ui_sp.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
    ui_sp.material.rim_intensity = 2.0f;
    ui_sp.material.rim_color = {0.5f, 0.7f, 1.0f};

    umbra::rhi::RenderScene25D ui_dark{};
    ui_dark.camera_pos = {0.0f, 0.0f};
    ui_dark.viewport_world_height = 6.0f;
    ui_dark.sun.dir = umbra::math::normalize(umbra::math::Vec3{0.0f, 0.0f, -1.0f});
    ui_dark.sun.color = {0.0f, 0.0f, 0.0f};
    ui_dark.sun.intensity = 0.0f;
    ui_dark.sprites = {ui_sp};
    backend->render_frame(ui_dark);
    const float ui_dark_luma = sample_luma(128, 72);

    umbra::rhi::RenderScene25D ui_bright = ui_dark;
    ui_bright.sun.dir = umbra::math::normalize(umbra::math::Vec3{-0.85f, -0.45f, -0.25f});
    ui_bright.sun.color = {1.0f, 0.95f, 0.90f};
    ui_bright.sun.intensity = 3.0f;
    ui_bright.lights.push_back(umbra::rhi::PointLight25D{
        {0.0f, 0.0f, 1.5f},
        {1.0f, 0.8f, 0.4f},
        5.0f,
        8.0f
    });
    backend->render_frame(ui_bright);
    const float ui_bright_luma = sample_luma(128, 72);
    UMBRA_CHECK(ui_dark_luma > 20.0f);
    UMBRA_CHECK(std::fabs(ui_dark_luma - ui_bright_luma) < 0.5f);
}
#endif

} // namespace

int main() {
    test_allocators();
    test_job_system();
    test_ecs();
    test_clock_and_rng();
    test_physics_sotn();
    test_audio_2d();
    test_art_25d();
    test_scene_and_hot_reload();
    test_rhi_software_and_ppm();
    test_profiler_and_trace();
    test_combat_system();
    test_enemy_ai();
    test_camera_25d();
    test_spark_particles();
    test_enemy_sprites_and_sparks_render();
    test_gltf_loader_and_roundtrip();
    test_skinned_animator_and_lbs();
    test_baker_3d_to_25d();
    test_rhi_hybrid_3d_skinned_and_sprite();
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    test_vulkan_backend();
    test_stage3_normal_lighting_and_contact_shadow();
#endif
#if defined(UMBRA_HAS_EDITOR) && UMBRA_HAS_EDITOR
    test_scene_serializer_extended();
    test_editor_document();
    test_editor_overlay();
#endif
    test_platform_window();
    test_vulkan_swapchain_helpers();
    test_wav_and_audio_device();
#if defined(UMBRA_SAMPLE_MODULE_PATH)
    test_scripting_hot_reload();
#endif
    test_game_systems();
    test_hud_renderer();
    test_png_codec();
    test_tiled_loader();
    test_bgm_streamer();
    test_hud_and_editor_rgba8();
    test_audit_v111_hardening();
    test_flipbook_2d_extension();
    test_text_ui_localization_p3();
    test_ui_art_pass_p31();
    test_prompt32_hud_and_proposals();
    test_prompt33_depth_animation();

    if (g_failures == 0) {
        std::cout << "[PASS] Umbra25D test suite passed (" << g_checks << " checks, 0 failures)\n";
        return 0;
    }

    std::cerr << "[FAIL] Umbra25D test suite failed (" << g_failures << " / " << g_checks << " checks)\n";
    return 1;
}
