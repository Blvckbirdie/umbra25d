#include "blood_song/AudioEngine.hpp"
#include "blood_song/CanonicalData.hpp"
#include "blood_song/GameWorld.hpp"
#include "blood_song/Renderer.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    namespace fs = std::filesystem;

    std::string repo_root = ".";
    if (!fs::exists(repo_root + "/assets/ui/ui_p33_atlas.json")) {
        repo_root = "/home/antigravity/umbra25d";
    }
    std::string dump_dir;
    bool headless_demo = false;
    std::uint32_t start_stage = 1u;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--headless-demo") {
            headless_demo = true;
        } else if (arg == "--root" && i + 1 < argc) {
            repo_root = argv[++i];
        } else if (arg == "--dump-dir" && i + 1 < argc) {
            dump_dir = argv[++i];
        } else if (arg == "--stage" && i + 1 < argc) {
            start_stage = static_cast<std::uint32_t>(std::max(1, std::atoi(argv[++i])));
        }
    }

    const auto catalog = blood_song::CanonicalCatalog::load_from_data_dir(repo_root + "/games/blood_song/data");
    blood_song::GameWorld world(catalog);

    blood_song::BloodSongRenderer renderer{};
    if (!renderer.init(repo_root)) {
        std::cerr << "[blood_song] ERROR: failed to load UI/font assets from " << repo_root << "\n";
        return 1;
    }

    blood_song::BloodSongAudio audio{};
    (void)audio.init(headless_demo || std::getenv("DISPLAY") == nullptr);

    if (headless_demo || std::getenv("DISPLAY") == nullptr) {
        auto vk = umbra::rhi::create_vulkan_backend(1920u, 1080u);
        if (!vk) {
            std::cerr << "[blood_song] ERROR: Vulkan headless backend unavailable\n";
            return 1;
        }

        const bool do_dump = !dump_dir.empty();
        if (do_dump) fs::create_directories(dump_dir);

        // 1. Capture Title Menu
        world.set_mode(blood_song::GameMode::TitleMenu);
        if (do_dump) {
            umbra::rhi::RenderScene25D sc{};
            renderer.render_frame(world, sc, 1920u, 1080u, true);
            vk->render_frame(sc);
            (void)vk->save_ppm(dump_dir + "/bs_title.ppm");
        }

        // 2. Play Stage 1 (or requested stage) at real 120 Hz ticks with Shadow Hunter + SotN bot
        world.start_stage(start_stage);
        int saved_frame = 0;
        const int total_ticks = 600;
        for (int tick = 0; tick < total_ticks; ++tick) {
            blood_song::FrameInput in{};
            const auto& p = world.player();

            const blood_song::EnemyEntity* target = nullptr;
            float best_dx = 1e9f;
            for (const auto& e : world.enemies()) {
                if (!e.alive) continue;
                const float d = std::fabs(e.x - p.x);
                if (d < best_dx) {
                    best_dx = d;
                    target = &e;
                }
            }

            if (target != nullptr) {
                const float dx = target->x - p.x;
                if (std::fabs(dx) > 1.75f) {
                    in.move_x = (dx > 0.0f) ? 1.0f : -1.0f;
                    if (std::fabs(dx) > 5.0f && (tick % 120 == 20)) in.dodge_pressed = true;
                } else {
                    if (tick % 24 == 0) in.attack_pressed = true;
                    if (tick % 95 == 45) in.slot1_pressed = true;
                    if (tick % 140 == 70) in.slot3_pressed = true;
                    if (p.aura >= 99.0f) in.slot4_pressed = true;
                    if (tick % 110 == 15) {
                        in.dir_up = true;
                        in.attack_pressed = true;
                    }
                    if (tick % 130 == 60) in.jump_pressed = true;
                }
            } else if (world.room().go_visible) {
                in.move_x = 1.0f;
                if (tick % 90 == 0) in.dodge_pressed = true;
            }

            world.step(in, blood_song::kSimFixedDt);
            audio.dispatch(world.audio_events(), world.player().x, world.camera_x());

            if (do_dump && (tick % 25 == 0) && saved_frame < 24) {
                umbra::rhi::RenderScene25D sc{};
                renderer.render_frame(world, sc, 1920u, 1080u, true);
                vk->render_frame(sc);
                char fname[64]{};
                std::snprintf(fname, sizeof(fname), "/bs_play_%02d.ppm", saved_frame++);
                (void)vk->save_ppm(dump_dir + fname);
            }
        }
        audio.pump_deterministic(512u);

        std::cout << "[blood_song] Stage " << start_stage
                  << " (" << world.current_stage_spec().display_name << ")"
                  << " enemy_atlas=" << (renderer.has_enemy_atlas() ? "yes" : "no")
                  << " sfx_fired=" << audio.sfx_played_count()
                  << " ticks=" << total_ticks
                  << " hits=" << world.total_hits_landed()
                  << " kills=" << world.kills_total()
                  << " best_combo=" << world.player().best_combo
                  << " room=" << world.room().room_index << "/" << world.room().room_total
                  << " hp=" << world.player().hp << "/" << world.player().max_hp
                  << " aura=" << world.player().aura << "\n";

        if (do_dump) {
            // Capture Stage 2 (Sapo-Gigante Venenoso + poison spit)
            world.start_stage(2u);
            for (int tick = 0; tick < 300; ++tick) {
                blood_song::FrameInput in{};
                if (tick == 120) in.dodge_pressed = true;
                world.step(in, blood_song::kSimFixedDt);
            }
            {
                umbra::rhi::RenderScene25D sc{};
                renderer.render_frame(world, sc, 1920u, 1080u, true);
                vk->render_frame(sc);
                (void)vk->save_ppm(dump_dir + "/bs_stage2_sapo.ppm");
            }

            // Capture Stage 10 Boss (Guardião da Floresta dedicated art!)
            world.start_stage(10u);
            for (int tick = 0; tick < 320; ++tick) {
                blood_song::FrameInput in{};
                const auto* boss = world.active_boss();
                if (boss != nullptr) {
                    const float dx = boss->x - world.player().x;
                    if (std::fabs(dx) > 2.4f) in.move_x = (dx > 0.0f) ? 1.0f : -1.0f;
                    else if (tick % 28 == 0) in.attack_pressed = true;
                    if (tick == 240) in.slot3_pressed = true;
                }
                world.step(in, blood_song::kSimFixedDt);
            }
            {
                umbra::rhi::RenderScene25D sc{};
                renderer.render_frame(world, sc, 1920u, 1080u, true);
                vk->render_frame(sc);
                (void)vk->save_ppm(dump_dir + "/bs_boss_stage10.ppm");
            }
        }
        return 0;
    }

    std::cout << "[blood_song] Desktop display detected — run with --headless-demo --dump-dir <dir> for automated Vulkan verification.\n";
    return 0;
}
