#include "blood_song/AudioEngine.hpp"
#include "blood_song/CanonicalData.hpp"
#include "blood_song/DesktopSession.hpp"
#include "blood_song/GameWorld.hpp"
#include "blood_song/Renderer.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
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
    std::string save_path = "blood_song.usave";
    bool headless_demo = false;
    bool hero_showcase = false;
    std::uint32_t start_stage = 1u;
    std::uint8_t selected_hero = 0u;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--headless-demo") {
            headless_demo = true;
        } else if (arg == "--hero-showcase") {
            hero_showcase = true;
            headless_demo = true;
        } else if (arg == "--root" && i + 1 < argc) {
            repo_root = argv[++i];
        } else if (arg == "--dump-dir" && i + 1 < argc) {
            dump_dir = argv[++i];
        } else if (arg == "--save-path" && i + 1 < argc) {
            save_path = argv[++i];
        } else if (arg == "--stage" && i + 1 < argc) {
            start_stage = static_cast<std::uint32_t>(std::max(1, std::atoi(argv[++i])));
        } else if (arg == "--hero" && i + 1 < argc) {
            selected_hero = static_cast<std::uint8_t>(std::clamp(std::atoi(argv[++i]), 0, 4));
        }
    }

    const auto catalog = blood_song::CanonicalCatalog::load_from_data_dir(repo_root + "/games/blood_song/data");
    blood_song::GameWorld world(catalog);
    blood_song::DesktopSession session(world, save_path);
    (void)session.load_save();

    blood_song::BloodSongRenderer renderer{};
    if (!renderer.init(repo_root)) {
        std::cerr << "[blood_song] ERROR: failed to load UI/font assets from " << repo_root << "\n";
        return 1;
    }

    const bool force_headless = headless_demo || !umbra::platform::has_desktop_display();
    std::unique_ptr<umbra::platform::IWindow> window;
    if (!force_headless) {
        umbra::platform::WindowDesc wdesc{};
        wdesc.width = 1280u;
        wdesc.height = 720u;
        wdesc.title = "Blood Song";
        wdesc.vsync = true;
        wdesc.resizable = true;
        window = umbra::platform::create_window(wdesc, false);
    }

    const bool use_headless = force_headless || !window || window->is_headless();
    blood_song::BloodSongAudio audio{};
    (void)audio.init(use_headless);
    session.apply_audio_settings(&audio);

    if (use_headless) {
        auto vk = umbra::rhi::create_vulkan_backend(1920u, 1080u);
        if (!vk) {
            std::cerr << "[blood_song] ERROR: Vulkan headless backend unavailable\n";
            return 1;
        }

        const bool do_dump = !dump_dir.empty();
        if (do_dump) fs::create_directories(dump_dir);

        if (hero_showcase) {
            // Capture all 5 generated hero designs + Alaric basic steel attack + Alaric blazing Slot4 skill
            auto save_shot = [&](const std::string& filename) {
                umbra::rhi::RenderScene25D sc{};
                renderer.render_frame(world, sc, 1920u, 1080u, true);
                vk->render_frame(sc);
                if (do_dump) (void)vk->save_ppm(dump_dir + "/" + filename);
            };
            const char* names[5] = {"alaric", "roderick", "borin", "morgana_nohat", "calenor"};
            for (std::uint8_t hid = 0u; hid < 5u; ++hid) {
                world.set_selected_hero_id(hid);
                world.start_stage(start_stage);
                for (int t = 0; t < 180; ++t) {
                    blood_song::FrameInput in{};
                    if (t >= 80 && t < 130) in.move_x = 1.0f;
                    world.step(in, blood_song::kSimFixedDt);
                }
                save_shot(std::string("bs_hero_") + std::to_string(hid) + "_" + names[hid] + "_idle.ppm");
                // Also capture mid-dash / mid-basic attack for Morgana & Borin & Roderick & Calenor
                if (hid == 0u) {
                    // Alaric basic steel slash (NO flame!)
                    blood_song::FrameInput basic_in{};
                    basic_in.attack_pressed = true;
                    world.step(basic_in, blood_song::kSimFixedDt);
                    for (int t = 0; t < 6; ++t) world.step({}, blood_song::kSimFixedDt);
                    save_shot("bs_hero_0_alaric_basic_steel.ppm");

                    // Alaric blazing Skill Slot 1 & Slot 4 (fire sword ON!) after Stage 10 BossIntro ends
                    world.start_stage(10u);
                    world.set_mode(blood_song::GameMode::Playing);
                    for (int t = 0; t < 180; ++t) world.step({}, blood_song::kSimFixedDt);
                    blood_song::FrameInput sk_in{};
                    sk_in.slot1_pressed = true;
                    world.step(sk_in, blood_song::kSimFixedDt);
                    for (int t = 0; t < 6; ++t) world.step({}, blood_song::kSimFixedDt);
                    save_shot("bs_hero_0_alaric_skill_fire.ppm");

                    for (int t = 0; t < 60; ++t) world.step({}, blood_song::kSimFixedDt);
                    blood_song::FrameInput sk3_in{};
                    sk3_in.slot3_pressed = true;
                    world.step(sk3_in, blood_song::kSimFixedDt);
                    for (int t = 0; t < 6; ++t) world.step({}, blood_song::kSimFixedDt);
                    save_shot("bs_hero_0_alaric_skill3_fire.ppm");
                }
            }
            std::cout << "[blood_song] hero-showcase complete: 5 heroes + Alaric basic steel + skills\n";
            return 0;
        }

        // 1. Capture Title Menu
        world.set_selected_hero_id(selected_hero);
        world.set_mode(blood_song::GameMode::TitleMenu);
        if (do_dump) {
            umbra::rhi::RenderScene25D sc{};
            renderer.render_frame(world, sc, 1920u, 1080u, true);
            vk->render_frame(sc);
            (void)vk->save_ppm(dump_dir + "/bs_title.ppm");
        }

        // 2. Play Stage 1 (or requested stage) at real 120 Hz ticks with Blood Song automated combat bot
        world.set_selected_hero_id(selected_hero);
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

    umbra::rhi::VulkanWindowRenderer swapchain_renderer{};
    umbra::rhi::SwapchainConfig sc_cfg{};
    sc_cfg.width = std::max(window->framebuffer_width(), 1u);
    sc_cfg.height = std::max(window->framebuffer_height(), 1u);
    sc_cfg.vsync = true;
    if (!swapchain_renderer.initialize(*window, sc_cfg)) {
        std::cerr << "[blood_song] ERROR: failed to initialize VulkanWindowRenderer swapchain\n";
        audio.stop();
        window.reset();
        return 1;
    }

    world.set_mode(blood_song::GameMode::TitleMenu);
    umbra::core::FixedClock clock(umbra::core::kFixedDt, umbra::core::kMaxSubsteps);
    auto prev_time = std::chrono::steady_clock::now();

    while (!window->should_close() && !session.quit_requested()) {
        window->poll_events();

        if (window->consume_resized()) {
            const std::uint32_t fbw = window->framebuffer_width();
            const std::uint32_t fbh = window->framebuffer_height();
            if (fbw > 0u && fbh > 0u) {
                (void)swapchain_renderer.resize(fbw, fbh);
            }
        }

        const umbra::platform::WindowInputState win_in = window->sample_input();
        session.handle_window_input(win_in, &audio);
        if (session.quit_requested()) {
            break;
        }

        const blood_song::FrameInput frame_in = blood_song::map_window_input_to_frame_input(win_in);
        const umbra::input::SemanticInputState sem_in = blood_song::map_window_input_to_semantic(win_in);

        const auto now = std::chrono::steady_clock::now();
        const double real_dt = std::chrono::duration<double>(now - prev_time).count();
        prev_time = now;
        const double clamped_dt = std::clamp(real_dt, 0.0, 0.05);

        bool consumed_edges = false;
        (void)clock.advance(clamped_dt, [&](double fixed_dt) {
            blood_song::FrameInput step_in = frame_in;
            if (consumed_edges) {
                step_in.jump_pressed = false;
                step_in.jump_released = false;
                step_in.dodge_pressed = false;
                step_in.attack_pressed = false;
                step_in.slot1_pressed = false;
                step_in.slot2_pressed = false;
                step_in.slot3_pressed = false;
                step_in.slot4_pressed = false;
                step_in.potion_pressed = false;
                step_in.pause_pressed = false;
            }
            consumed_edges = true;

            world.step(step_in, static_cast<float>(fixed_dt));
            audio.dispatch(world.audio_events(), world.player().x, world.camera_x());
        });

        const std::uint32_t rw = std::max(window->framebuffer_width(), 1u);
        const std::uint32_t rh = std::max(window->framebuffer_height(), 1u);
        if (rw > 0u && rh > 0u) {
            umbra::rhi::RenderScene25D scene{};
            renderer.render_frame(world, scene, rw, rh, false, sem_in);
            (void)swapchain_renderer.render_and_present(scene);
        }
    }

    (void)session.save_now();
    (void)session.save_settings();
    audio.stop();
    swapchain_renderer.shutdown();
    window.reset();
    return 0;
}
