#include "descent/CampaignData.hpp"
#include "descent/DarkCartoonRenderer.hpp"
#include "descent/HunterCombat.hpp"

#include "umbra/audio/Audio2D.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/BgmStreamer.hpp"
#include "umbra/audio/WavLoader.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace umbra::descent;

struct CliOptions {
    std::uint32_t phase = 1u;
    bool boss_rush = false;
    bool headless = false;
    std::uint32_t frames = 90u;
    std::uint32_t width = 960u;
    std::uint32_t height = 540u;
    std::string backend = "vulkan";
    std::string out_frame{};
    bool dump_campaign = false;
    bool show_help = false;
};

[[nodiscard]] bool parse_u32(std::string_view text, std::uint32_t& out) noexcept {
    if (text.empty()) {
        return false;
    }
    std::uint64_t acc = 0u;
    for (char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        acc = acc * 10u + static_cast<std::uint64_t>(ch - '0');
        if (acc > 0xFFFFFFFFull) {
            return false;
        }
    }
    out = static_cast<std::uint32_t>(acc);
    return true;
}

[[nodiscard]] CliOptions parse_cli(int argc, char** argv) {
    CliOptions opts{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            opts.show_help = true;
        } else if (arg == "--boss-rush") {
            opts.boss_rush = true;
        } else if (arg == "--headless") {
            opts.headless = true;
        } else if (arg == "--dump-campaign") {
            opts.dump_campaign = true;
        } else if (arg.starts_with("--phase=")) {
            std::uint32_t v = 1u;
            if (parse_u32(arg.substr(8u), v)) {
                opts.phase = std::clamp(v, 1u, kTotalPhases);
            }
        } else if (arg.starts_with("--frames=")) {
            std::uint32_t v = 90u;
            if (parse_u32(arg.substr(9u), v)) {
                opts.frames = std::clamp(v, 1u, 100000u);
            }
        } else if (arg.starts_with("--width=")) {
            std::uint32_t v = 960u;
            if (parse_u32(arg.substr(8u), v)) {
                opts.width = std::clamp(v, 160u, 3840u);
            }
        } else if (arg.starts_with("--height=")) {
            std::uint32_t v = 540u;
            if (parse_u32(arg.substr(9u), v)) {
                opts.height = std::clamp(v, 90u, 2160u);
            }
        } else if (arg.starts_with("--backend=")) {
            const std::string_view b = arg.substr(10u);
            if (b == "vulkan" || b == "cpu") {
                opts.backend = std::string(b);
            }
        } else if (arg.starts_with("--out-frame=")) {
            opts.out_frame = std::string(arg.substr(12u));
        }
    }
    return opts;
}

void print_help() {
    std::cout
        << "Umbra: Descida ao Abismo (Umbra25D v1.1.1)\n"
        << "Uso: umbra_descent [opcoes]\n"
        << "  --phase=1..151         Fase inicial da campanha (padrao: 1)\n"
        << "  --boss-rush            Ativa modo Boss Rush (salta direto entre os 8 chefoes)\n"
        << "  --headless             Executa coreografia deterministica sem janela\n"
        << "  --frames=N             Numero de ticks no modo headless (padrao: 90)\n"
        << "  --width=W              Largura do frame (padrao: 960)\n"
        << "  --height=H             Altura do frame (padrao: 540)\n"
        << "  --backend=vulkan|cpu   Backend de renderizacao preferido (padrao: vulkan)\n"
        << "  --out-frame=path.ppm   Salva o frame final em formato PPM\n"
        << "  --dump-campaign        Imprime o mapa completo das 151 fases e 8 chefoes\n";
}

void dump_campaign_summary() {
    std::cout << "=== UMBRA: DESCIDA AO ABISMO — CAMPANHA OFICIAL ===\n";
    std::cout << "Total de Fases: " << kTotalPhases
              << " | Estagios: " << kStageCount
              << " | Biomas: " << kBiomeCount
              << " | Chefoes: " << all_bosses().size() << "\n\n";

    std::cout << "[BIOMAS (10)]\n";
    for (const BiomeVisualProfile& b : all_biomes()) {
        std::cout << "  #" << static_cast<unsigned>(b.id)
                  << " | " << stage_name(b.stage)
                  << " | " << b.name
                  << " | fog=" << std::fixed << std::setprecision(2) << b.fog_density
                  << " | rim=" << b.rim_intensity
                  << " | ink=" << b.ink_thickness
                  << " | " << b.motif << "\n";
    }

    std::cout << "\n[CHEFOES (8)]\n";
    for (const BossSpec& boss : all_bosses()) {
        std::cout << "  Fase " << std::setw(3) << boss.phase_number
                  << " | " << boss.name << " (" << boss.title << ")"
                  << " | " << biome_name(boss.biome)
                  << " | Formas: " << static_cast<unsigned>(boss.form_count) << "\n";
        for (std::uint8_t f = 0u; f < boss.form_count; ++f) {
            const BossFormSpec& form = boss.forms[f];
            std::cout << "      Forma " << static_cast<unsigned>(f + 1u) << ": "
                      << form.form_name
                      << " | HP=" << static_cast<int>(form.max_hp)
                      << " | Escala=" << std::fixed << std::setprecision(2) << form.scale
                      << " | Golpe: " << form.signature_move << "\n";
        }
    }

    std::array<std::uint32_t, 5u> kind_counts{};
    std::uint32_t secret_count = 0u;
    std::uint32_t relic_count = 0u;

    std::cout << "\n[FASES (1..151)]\n";
    for (std::uint32_t p = 1u; p <= kTotalPhases; ++p) {
        const PhaseSpec spec = build_phase_spec(p);
        const BiomeVisualProfile light = evaluate_phase_lighting(p);
        const auto kind_idx = static_cast<std::size_t>(spec.kind);
        if (kind_idx < kind_counts.size()) {
            ++kind_counts[kind_idx];
        }
        if (spec.has_secret_alcove) {
            ++secret_count;
        }
        if (spec.granted_relic_mask != 0u) {
            ++relic_count;
        }

        std::cout << "  Fase " << std::setw(3) << spec.phase_number
                  << " | " << spec.biome_name
                  << " | " << phase_kind_name(spec.kind)
                  << " | ondas=" << spec.wave_count
                  << " | escuridao=" << std::fixed << std::setprecision(3) << spec.darkness_intensity
                  << " | fog=" << std::setprecision(2) << light.fog_density
                  << " | ink=" << light.ink_thickness;
        if (const BossSpec* b = boss_for_phase(p)) {
            std::cout << " | CHEFE: " << b->name
                      << " (" << static_cast<unsigned>(b->form_count) << " forma"
                      << (b->form_count > 1u ? "s" : "") << ")";
        }
        if (spec.granted_relic_mask != 0u) {
            std::cout << " | RELIQUIA=0x" << std::hex << spec.granted_relic_mask << std::dec;
        }
        if (spec.has_secret_alcove) {
            std::cout << " | SEGREDO";
        }
        std::cout << "\n";
    }

    std::cout << "\n[RESUMO DE CADENCIA]\n"
              << "  LinearTraversal    : " << kind_counts[0u] << "\n"
              << "  MetroidvaniaSecret : " << kind_counts[1u] << "\n"
              << "  WaveArena          : " << kind_counts[2u] << "\n"
              << "  RelicSanctum       : " << kind_counts[3u] << " (reliquias: " << relic_count << ")\n"
              << "  BossSanctum        : " << kind_counts[4u] << "\n"
              << "  Fases com segredo  : " << secret_count << "\n";
}

[[nodiscard]] HunterInput sample_choreography_input(
    const DescentPhaseSession& session,
    std::uint32_t tick) noexcept {
    HunterInput in{};
    const HunterState& hunter = session.hunter();

    // Track nearest living target so attacks and dodges stay engaged with enemies/bosses.
    const DescentEnemy* nearest = nullptr;
    float best_dist = 1e9f;
    for (const DescentEnemy& enemy : session.enemies()) {
        if (!enemy.alive) {
            continue;
        }
        const float dist = std::abs(enemy.pos.x - hunter.pos.x);
        if (dist < best_dist) {
            best_dist = dist;
            nearest = &enemy;
        }
    }

    if (nearest != nullptr) {
        const float dx = nearest->pos.x - hunter.pos.x;
        if (std::abs(dx) > 1.1f) {
            in.move_x = dx > 0.0f ? 1.0f : -1.0f;
        } else {
            in.move_x = dx >= 0.0f ? 0.25f : -0.25f;
        }

        // Reactive Perfect Dodge when an enemy or boss is about to strike in range.
        if (best_dist < 3.4f &&
            ((nearest->telegraph_ticks > 0u && nearest->telegraph_ticks <= 8u) ||
             nearest->attack_active_ticks > 0u) &&
            hunter.dodge_cooldown_ticks == 0u &&
            hunter.dodge_ticks == 0u) {
            in.dodge_pressed = true;
            return in;
        }
    } else {
        in.move_x = ((tick / 45u) % 2u == 0u) ? 1.0f : -1.0f;
    }

    const std::uint32_t cycle = tick % 90u;

    // 0..47: Ground 7-hit combo chain with tight cancel cadence.
    if (cycle >= 4u && cycle <= 46u) {
        if ((cycle % 5u) == 4u) {
            in.attack_pressed = true;
        }
    }

    // 49: Explicit Shadow-Time Dodge showcase.
    if (cycle == 49u) {
        in.dodge_pressed = true;
    }

    // 56..74: Double Jump + Air Slash sequence.
    if (cycle == 56u || cycle == 64u) {
        in.jump_pressed = true;
    }
    if (cycle >= 56u && cycle <= 74u) {
        in.jump_held = true;
    }
    if (cycle == 66u || cycle == 72u) {
        in.attack_pressed = true;
    }

    // 78..88: Shadow-Time Flurry Special + combo continuation for dynamic finale frame.
    if (cycle == 78u || cycle == 84u) {
        in.flurry_special_pressed = true;
        in.attack_pressed = true;
    }

    return in;
}

void print_session_summary(
    const DescentPhaseSession& session,
    const DarkCartoonRenderer& renderer,
    const CliOptions& opts,
    bool saved_ppm) {
    const PhaseSpec& ph = session.phase();
    const HunterState& h = session.hunter();
    const DescentEnemy* boss = session.active_boss();

    std::cout << "=== Umbra: Descida ao Abismo ===\n"
              << "  Fase           : " << ph.phase_number << " / " << kTotalPhases
              << " (" << phase_kind_name(ph.kind) << ")\n"
              << "  Estagio        : " << ph.stage_name << "\n"
              << "  Bioma          : " << ph.biome_name
              << " (escuridao=" << std::fixed << std::setprecision(3) << ph.darkness_intensity << ")\n"
              << "  Modo           : " << (opts.boss_rush ? "Boss Rush" : "Campanha")
              << " | Ticks=" << session.ticks_elapsed() << "\n"
              << "  Combate        : Hits=" << h.hit_counter
              << " | PeakHits=" << h.peak_hit_counter
              << " | Rank=" << DescentPhaseSession::rank_label(h.rank)
              << " | DanoTotal=" << session.total_damage_dealt()
              << " | PerfectDodges=" << session.perfect_dodges_triggered() << "\n";

    if (boss != nullptr) {
        std::cout << "  Chefe          : " << boss->name
                  << " | Forma " << static_cast<unsigned>(boss->current_form)
                  << "/" << static_cast<unsigned>(boss->max_forms)
                  << " | HP=" << static_cast<int>(boss->hp)
                  << "/" << static_cast<int>(boss->max_hp) << "\n";
    } else if (const BossSpec* bspec = boss_for_phase(ph.phase_number)) {
        std::cout << "  Chefe          : " << bspec->name << " (Derrotado)\n";
    } else {
        std::cout << "  Chefe          : Nenhum (Onda " << session.current_wave()
                  << "/" << session.total_waves() << ")\n";
    }

    std::cout << "  Fase Concluida : " << (session.phase_cleared() ? "SIM" : "NAO") << "\n"
              << "  Backend        : " << renderer.active_backend_name()
              << " (" << opts.width << "x" << opts.height << ")\n";

    if (!opts.out_frame.empty()) {
        std::cout << "  Frame PPM      : " << opts.out_frame
                  << (saved_ppm ? " [OK]" : " [FALHA]") << "\n";
    }
}

void rgb8_to_rgba8(
    const std::vector<std::uint8_t>& rgb8,
    std::vector<std::uint8_t>& rgba8) {
    const std::size_t pixel_count = rgb8.size() / 3u;
    rgba8.resize(pixel_count * 4u);
    for (std::size_t i = 0u; i < pixel_count; ++i) {
        const std::size_t s = i * 3u;
        const std::size_t d = i * 4u;
        rgba8[d + 0u] = rgb8[s + 0u];
        rgba8[d + 1u] = rgb8[s + 1u];
        rgba8[d + 2u] = rgb8[s + 2u];
        rgba8[d + 3u] = 255u;
    }
}

int run_headless(const CliOptions& opts, DarkCartoonRenderer& renderer) {
    DescentPhaseSession session;
    session.load_phase(opts.phase, static_cast<std::uint32_t>(RelicBit::All), opts.boss_rush);

    for (std::uint32_t tick = 0u; tick < opts.frames; ++tick) {
        const HunterInput input = sample_choreography_input(session, tick);
        session.step_tick(input, umbra::core::kFixedDtF);
    }

    std::vector<std::uint8_t> rgb8;
    renderer.render_session_to_rgb8(session, opts.width, opts.height, rgb8);

    bool saved_ppm = false;
    if (!opts.out_frame.empty()) {
        saved_ppm = renderer.save_ppm(opts.out_frame, opts.width, opts.height, rgb8);
    }

    print_session_summary(session, renderer, opts, saved_ppm);
    if (!opts.out_frame.empty() && !saved_ppm) {
        std::cerr << "[ERRO] Falha ao salvar frame PPM em: " << opts.out_frame << "\n";
        return 1;
    }
    return 0;
}

int run_interactive(const CliOptions& opts, DarkCartoonRenderer& renderer) {
    umbra::platform::WindowDesc wdesc{};
    wdesc.width = opts.width;
    wdesc.height = opts.height;
    wdesc.title = "Umbra: Descida ao Abismo";
    wdesc.vsync = true;
    wdesc.resizable = true;

    std::unique_ptr<umbra::platform::IWindow> window = umbra::platform::create_window(wdesc, false);
    if (!window || window->is_headless()) {
        return run_headless(opts, renderer);
    }

    // Optional Vulkan swapchain presentation of DarkCartoonRenderer frames.
    umbra::rhi::VulkanWindowRenderer swapchain_renderer;
    umbra::rhi::SwapchainConfig sc_cfg{};
    sc_cfg.width = window->framebuffer_width() > 0u ? window->framebuffer_width() : opts.width;
    sc_cfg.height = window->framebuffer_height() > 0u ? window->framebuffer_height() : opts.height;
    sc_cfg.vsync = true;
    const bool has_swapchain = (opts.backend == "vulkan") && swapchain_renderer.initialize(*window, sc_cfg);

    // Optional procedural audio + gothic cathedral BGM (clips outlive AudioDevice).
    constexpr std::uint32_t kSampleRate = 48000u;
    const std::array<umbra::audio::WavClip, 5u> sfx_clips = {{
        umbra::audio::ProceduralSfxFactory::create_sword_slash(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_heavy_impact(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_perfect_dodge_chime(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_backdash_whoosh(kSampleRate),
        umbra::audio::ProceduralSfxFactory::create_warden_slam(kSampleRate)
    }};

    umbra::audio::PositionalMixer2D mixer;
    for (std::uint16_t i = 0u; i < static_cast<std::uint16_t>(sfx_clips.size()); ++i) {
        (void)mixer.register_pcm_clip(i, sfx_clips[i].samples);
    }
    (void)mixer.submit(umbra::audio::AudioCmd::set_listener(0.0f, 1.0f, 12.0f));

    umbra::audio::BgmStreamer bgm(kSampleRate);
    bgm.set_volume(0.45f);
    bgm.load_procedural_cathedral_bgm(kSampleRate, 0.0f);

    umbra::audio::AudioDeviceConfig audio_cfg{};
    audio_cfg.sample_rate = kSampleRate;
    audio_cfg.frames_per_buffer = 256u;
    audio_cfg.prefer_null_device = false;
    umbra::audio::AudioDevice audio_dev(mixer, audio_cfg);
    audio_dev.attach_bgm(&bgm);
    (void)audio_dev.start();

    DescentPhaseSession session;
    session.load_phase(opts.phase, static_cast<std::uint32_t>(RelicBit::All), opts.boss_rush);

    umbra::core::FixedClock clock(umbra::core::kFixedDt, umbra::core::kMaxSubsteps);
    auto prev_time = std::chrono::steady_clock::now();

    std::vector<std::uint8_t> rgb8;
    std::vector<std::uint8_t> rgba8;
    umbra::rhi::RenderScene25D empty_scene{};

    bool paused = false;
    std::uint32_t phase_transition_ticks = 0u;
    std::uint32_t frame_counter = 0u;
    std::uint32_t last_render_w = opts.width;
    std::uint32_t last_render_h = opts.height;

    while (!window->should_close()) {
        window->poll_events();

        if (window->consume_resized() && has_swapchain) {
            const std::uint32_t fbw = window->framebuffer_width();
            const std::uint32_t fbh = window->framebuffer_height();
            if (fbw > 0u && fbh > 0u) {
                (void)swapchain_renderer.resize(fbw, fbh);
            }
        }

        const umbra::platform::WindowInputState win_in = window->sample_input();
        if (win_in.quit_requested) {
            window->request_close();
            break;
        }
        if (win_in.toggle_pause_pressed) {
            paused = !paused;
            bgm.set_paused(paused);
        }
        if (win_in.respawn_pressed) {
            session.load_phase(
                session.phase().phase_number,
                session.hunter().unlocked_relics,
                opts.boss_rush);
            phase_transition_ticks = 0u;
        }

        HunterInput input{};
        input.move_x = win_in.character.move_x;
        input.jump_pressed = win_in.character.jump_pressed;
        input.jump_held = win_in.character.jump_held;
        input.attack_pressed = win_in.character.attack_pressed || win_in.mouse_left_pressed;
        input.dodge_pressed = win_in.character.backdash_pressed;
        input.flurry_special_pressed = win_in.character.down_held && input.attack_pressed;

        const auto now = std::chrono::steady_clock::now();
        const double real_dt = std::chrono::duration<double>(now - prev_time).count();
        prev_time = now;

        if (!paused) {
            bool consumed_edges = false;
            (void)clock.advance(real_dt, [&](double fixed_dt) {
                HunterInput step_in = input;
                if (consumed_edges) {
                    step_in.jump_pressed = false;
                    step_in.attack_pressed = false;
                    step_in.dodge_pressed = false;
                    step_in.flurry_special_pressed = false;
                }
                consumed_edges = true;

                const std::uint32_t prev_hits = session.hunter().hit_counter;
                const std::uint32_t prev_dodges = session.perfect_dodges_triggered();
                const bool was_attacking = session.hunter().attacking;
                const DescentEnemy* prev_boss = session.active_boss();
                const std::uint8_t prev_boss_form = prev_boss != nullptr ? prev_boss->current_form : 0u;

                session.step_tick(step_in, static_cast<float>(fixed_dt));

                const HunterState& h = session.hunter();
                (void)mixer.submit(umbra::audio::AudioCmd::set_listener(h.pos.x, h.pos.y, 12.0f));
                if (h.attacking && !was_attacking) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(0u, h.pos.x, h.pos.y, 0.55f, 1.0f));
                }
                if (h.hit_counter > prev_hits) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(1u, h.pos.x, h.pos.y, 0.65f, 1.05f));
                }
                if (session.perfect_dodges_triggered() > prev_dodges) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(2u, h.pos.x, h.pos.y, 0.85f, 1.0f));
                } else if (step_in.dodge_pressed && h.dodge_ticks > 0u) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(3u, h.pos.x, h.pos.y, 0.50f, 1.0f));
                }
                const DescentEnemy* curr_boss = session.active_boss();
                if (curr_boss != nullptr && curr_boss->current_form > prev_boss_form) {
                    (void)mixer.submit(umbra::audio::AudioCmd::play_pcm(4u, curr_boss->pos.x, curr_boss->pos.y, 0.90f, 0.92f));
                }

                if (session.phase_cleared()) {
                    ++phase_transition_ticks;
                    if (phase_transition_ticks >= 90u) {
                        phase_transition_ticks = 0u;
                        if (!session.advance_next_phase()) {
                            window->request_close();
                        }
                    }
                } else if (session.hunter_defeated()) {
                    ++phase_transition_ticks;
                    if (phase_transition_ticks >= 90u) {
                        phase_transition_ticks = 0u;
                        session.load_phase(
                            session.phase().phase_number,
                            session.hunter().unlocked_relics,
                            opts.boss_rush);
                    }
                }
            });
        }

        const std::uint32_t render_w = window->framebuffer_width() > 0u ? window->framebuffer_width() : opts.width;
        const std::uint32_t render_h = window->framebuffer_height() > 0u ? window->framebuffer_height() : opts.height;
        renderer.render_session_to_rgb8(session, render_w, render_h, rgb8);
        last_render_w = render_w;
        last_render_h = render_h;

        if (has_swapchain && swapchain_renderer.is_initialized() && render_w > 0u && render_h > 0u) {
            rgb8_to_rgba8(rgb8, rgba8);
            (void)swapchain_renderer.render_and_present(empty_scene, nullptr, rgba8);
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }

        if ((frame_counter++ % 15u) == 0u) {
            const PhaseSpec& ph = session.phase();
            const HunterState& h = session.hunter();
            std::string title = "Umbra: Descida ao Abismo | Fase " +
                                std::to_string(ph.phase_number) + "/" + std::to_string(kTotalPhases) +
                                " | " + std::string(ph.biome_name) +
                                " | HP " + std::to_string(static_cast<int>(h.hp)) +
                                " | " + std::to_string(h.hit_counter) + " HITS [" +
                                std::string(DescentPhaseSession::rank_label(h.rank)) + "]";
            if (paused) {
                title += " [PAUSADO]";
            }
            window->set_title(title);
        }
    }

    bool saved_ppm = false;
    if (!opts.out_frame.empty() && !rgb8.empty()) {
        saved_ppm = renderer.save_ppm(opts.out_frame, last_render_w, last_render_h, rgb8);
    }

    // Strict teardown order: stop audio before BGM/clips destroy; shutdown swapchain before window destroys.
    audio_dev.stop();
    audio_dev.attach_bgm(nullptr);
    swapchain_renderer.shutdown();

    print_session_summary(session, renderer, opts, saved_ppm);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const CliOptions opts = parse_cli(argc, argv);

    if (opts.show_help) {
        print_help();
        return 0;
    }

    if (opts.dump_campaign) {
        dump_campaign_summary();
        return 0;
    }

    DarkCartoonRenderer renderer;
    if (!renderer.initialize(opts.backend)) {
        std::cerr << "[ERRO] Falha ao inicializar DarkCartoonRenderer (backend=" << opts.backend << ")\n";
        return 1;
    }

    const bool use_headless = opts.headless ||
                              !umbra::platform::is_glfw_compiled() ||
                              !umbra::platform::has_desktop_display();
    if (use_headless) {
        return run_headless(opts, renderer);
    }
    return run_interactive(opts, renderer);
}
