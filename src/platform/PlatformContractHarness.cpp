#include "umbra/platform/PlatformContractHarness.hpp"

#include "umbra/input/SemanticInput.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <utility>

namespace umbra::platform {

namespace {

[[nodiscard]] std::string escape_json(std::string_view in) {
    std::string out;
    out.reserve(in.size() + 8u);
    for (char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

void record_check(ContractReport& report, std::string id, bool passed, std::string detail) {
    if (passed) {
        ++report.checks_passed;
    } else {
        ++report.checks_failed;
    }
    report.results.push_back(ContractCheckResult{std::move(id), passed, std::move(detail)});
}

[[nodiscard]] umbra::rhi::RenderScene25D make_contract_scene(uint32_t frame_idx) {
    umbra::rhi::RenderScene25D scene{};
    scene.biome = (frame_idx % 2u == 0u) ? umbra::rhi::BiomeKind::GothicCastle
                                         : umbra::rhi::BiomeKind::ForestSwamp;
    scene.camera_pos = {static_cast<float>(frame_idx) * 0.05f, 0.0f};
    scene.viewport_world_height = 10.0f;
    scene.time_sec = static_cast<float>(frame_idx) / 120.0f;
    scene.effects.atmosphere_density = 1.0f;
    scene.effects.volumetric_fog_density = 0.72f;
    scene.effects.volumetric_light_intensity = 0.85f;
    scene.effects.planar_reflection_strength = 0.40f;
    scene.effects.ambient_particles_enabled = true;
    scene.effects.gpu_particles_enabled = true;

    scene.lights.reserve(umbra::rhi::kMaxGpuPointLights);
    for (uint32_t i = 0u; i < umbra::rhi::kMaxGpuPointLights; ++i) {
        umbra::rhi::PointLight25D light{};
        light.pos = {static_cast<float>(i) * 1.5f - 5.0f, 1.8f, 1.2f};
        light.color = {1.0f, 0.65f, 0.30f};
        light.intensity = 1.5f;
        light.radius = 6.0f;
        scene.lights.push_back(light);
    }
    return scene;
}

} // namespace

ContractNullBackend::ContractNullBackend(uint32_t width, uint32_t height, std::string name)
    : name_(std::move(name)),
      width_(std::max(1u, width)),
      height_(std::max(1u, height)) {}

void ContractNullBackend::render_frame(const umbra::rhi::RenderScene25D& scene) {
    const auto t0 = std::chrono::steady_clock::now();
    if (!surface_valid_) {
        ++frames_skipped_;
        last_stats_ = {};
        return;
    }

    const uint32_t light_count = static_cast<uint32_t>(
        std::min<std::size_t>(scene.lights.size(), umbra::rhi::kMaxGpuPointLights));
    max_lights_seen_ = std::max(max_lights_seen_, light_count);

    // Deterministic FNV-1a-style checksum of scene inputs for cross-profile parity checks
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint64_t v) noexcept {
        h ^= v;
        h *= 1099511628211ull;
    };
    mix(static_cast<uint64_t>(scene.biome));
    mix(static_cast<uint64_t>(light_count));
    mix(static_cast<uint64_t>(scene.sprites.size()));
    mix(static_cast<uint64_t>(std::lround(scene.time_sec * 1000.0f)));
    mix(static_cast<uint64_t>(width_));
    mix(static_cast<uint64_t>(height_));
    scene_checksum_ = h;

    ++frames_rendered_;
    last_stats_ = {};
    last_stats_.draw_calls = 1u + static_cast<uint32_t>(scene.sprites.size()) +
                             static_cast<uint32_t>(scene.platforms.size());
    last_stats_.sprites_drawn = static_cast<uint32_t>(scene.sprites.size());
    last_stats_.lights_evaluated = light_count;
    const auto t1 = std::chrono::steady_clock::now();
    last_stats_.render_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
}

bool ContractNullBackend::save_ppm(const std::string&) const {
    return false;
}

void ContractNullBackend::notify_surface_recreated(uint32_t width, uint32_t height) noexcept {
    width_ = std::max(1u, width);
    height_ = std::max(1u, height);
    surface_valid_ = true;
    ++surface_resets_;
}

void ContractNullBackend::notify_low_memory() noexcept {
    scratch_bytes_ = 0u;
    ++low_memory_purges_;
}

void ContractNullBackend::reset_counters() noexcept {
    frames_rendered_ = 0u;
    frames_skipped_ = 0u;
    surface_resets_ = 0u;
    low_memory_purges_ = 0u;
    max_lights_seen_ = 0u;
    scene_checksum_ = 0u;
    scratch_bytes_ = 0u;
    last_stats_ = {};
}

std::string ContractReport::to_json() const {
    std::ostringstream os;
    os << "{\n";
    os << "  \"profile\": \"" << escape_json(profile_name) << "\",\n";
    os << "  \"shader_target\": \"" << escape_json(shader_target_label) << "\",\n";
    os << "  \"passed\": " << checks_passed << ",\n";
    os << "  \"failed\": " << checks_failed << ",\n";
    os << "  \"frames_simulated\": " << frames_simulated << ",\n";
    os << "  \"max_sim_frame_ms\": " << max_sim_frame_ms << ",\n";
    os << "  \"checks\": [\n";
    for (std::size_t i = 0u; i < results.size(); ++i) {
        const auto& r = results[i];
        os << "    {\"id\": \"" << escape_json(r.id) << "\", \"ok\": "
           << (r.passed ? "true" : "false") << ", \"detail\": \""
           << escape_json(r.detail) << "\"}"
           << (i + 1u < results.size() ? "," : "") << "\n";
    }
    os << "  ]\n";
    os << "}";
    return os.str();
}

PlatformProfileSpec PlatformContractHarness::make_profile(ContractProfileKind kind) noexcept {
    PlatformProfileSpec p{};
    p.kind = kind;
    switch (kind) {
        case ContractProfileKind::LinuxDesktop:
            p.name = "linux-desktop-vulkan";
            p.os = TargetOS::Linux;
            p.primary_gfx = GraphicsApiHint::Vulkan13;
            p.primary_audio = AudioApiHint::Alsa;
            p.viewport_width = 1280u;
            p.viewport_height = 720u;
            p.safe_area = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
            p.target_frame_ms = 8.333;
            p.memory_budget_bytes = 4ull * 1024ull * 1024ull * 1024ull;
            p.requires_touch = false;
            p.allows_dynamic_reload = true;
            p.requires_threads = true;
            p.requires_atomic_save = true;
            p.requires_gamepad_input = false;
            p.is_mobile = false;
            p.is_web = false;
            p.shader_target_label = "SPIR-V (Vulkan 1.3)";
            break;
        case ContractProfileKind::AndroidVulkanArm64:
            p.name = "android-arm64-vulkan-contract";
            p.os = TargetOS::Android;
            p.primary_gfx = GraphicsApiHint::Vulkan13;
            p.primary_audio = AudioApiHint::AAudio;
            p.viewport_width = 2400u;
            p.viewport_height = 1080u;
            p.safe_area = {24.0f, 48.0f, 96.0f, 24.0f, 2.75f};
            p.target_frame_ms = 16.667;
            p.memory_budget_bytes = 1536ull * 1024ull * 1024ull;
            p.requires_touch = true;
            p.allows_dynamic_reload = true;
            p.requires_threads = true;
            p.requires_atomic_save = true;
            p.requires_gamepad_input = false;
            p.is_mobile = true;
            p.is_web = false;
            p.shader_target_label = "SPIR-V (Android Vulkan)";
            break;
        case ContractProfileKind::IosMetalArm64:
            p.name = "ios-arm64-metal-contract";
            p.os = TargetOS::Ios;
            p.primary_gfx = GraphicsApiHint::Metal;
            p.primary_audio = AudioApiHint::CoreAudio;
            p.viewport_width = 2556u;
            p.viewport_height = 1179u;
            p.safe_area = {0.0f, 63.0f, 177.0f, 177.0f, 3.0f};
            p.target_frame_ms = 16.667;
            p.memory_budget_bytes = 1024ull * 1024ull * 1024ull;
            p.requires_touch = true;
            p.allows_dynamic_reload = false;
            p.requires_threads = true;
            p.requires_atomic_save = true;
            p.requires_gamepad_input = false;
            p.is_mobile = true;
            p.is_web = false;
            p.shader_target_label = "MSL 2.3 iOS (SPIRV-Cross syntax only)";
            break;
        case ContractProfileKind::WebAssembly:
            p.name = "wasm-webgpu-contract";
            p.os = TargetOS::WebAssembly;
            p.primary_gfx = GraphicsApiHint::WebGpu;
            p.primary_audio = AudioApiHint::WebAudio;
            p.viewport_width = 1280u;
            p.viewport_height = 720u;
            p.safe_area = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
            p.target_frame_ms = 16.667;
            p.memory_budget_bytes = 512ull * 1024ull * 1024ull;
            p.requires_touch = true;
            p.allows_dynamic_reload = false;
            p.requires_threads = false;
            p.requires_atomic_save = true;
            p.requires_gamepad_input = false;
            p.is_mobile = false;
            p.is_web = true;
            p.shader_target_label = "SPIR-V / WebGPU";
            break;
        case ContractProfileKind::ConsoleBaseline:
            p.name = "console-vendor-neutral-contract";
            p.os = TargetOS::Unknown;
            p.primary_gfx = GraphicsApiHint::Direct3D12;
            p.primary_audio = AudioApiHint::NullCapture;
            p.viewport_width = 1920u;
            p.viewport_height = 1080u;
            p.safe_area = {54.0f, 54.0f, 96.0f, 96.0f, 1.0f}; // 5% TV title-safe overscan
            p.target_frame_ms = 8.333;
            p.memory_budget_bytes = 2048ull * 1024ull * 1024ull;
            p.requires_touch = false;
            p.allows_dynamic_reload = false;
            p.requires_threads = true;
            p.requires_atomic_save = true;
            p.requires_gamepad_input = true;
            p.is_mobile = false;
            p.is_web = false;
            p.shader_target_label = "HLSL SM 6.0 / SPIR-V (no NDA SDK)";
            break;
    }
    return p;
}

std::vector<PlatformProfileSpec> PlatformContractHarness::default_profiles() {
    return {
        make_profile(ContractProfileKind::LinuxDesktop),
        make_profile(ContractProfileKind::AndroidVulkanArm64),
        make_profile(ContractProfileKind::IosMetalArm64),
        make_profile(ContractProfileKind::WebAssembly),
        make_profile(ContractProfileKind::ConsoleBaseline),
    };
}

ContractReport PlatformContractHarness::run_profile(
    const PlatformProfileSpec& spec,
    const ContractRunOptions& opts) {
    ContractReport report{};
    report.profile = spec.kind;
    report.profile_name = std::string(spec.name);
    report.shader_target_label = std::string(spec.shader_target_label);

    PlatformRuntime runtime{};
    runtime.set_safe_area(spec.safe_area);
    ContractNullBackend backend(spec.viewport_width, spec.viewport_height,
                                std::string("ContractNullBackend[") + report.profile_name + "]");

    uint32_t lifecycle_events_seen = 0u;
    runtime.add_lifecycle_listener([&](AppLifecycleEvent ev) {
        ++lifecycle_events_seen;
        if (ev == AppLifecycleEvent::SurfaceLost || ev == AppLifecycleEvent::Paused) {
            backend.set_surface_valid(false);
        } else if (ev == AppLifecycleEvent::SurfaceRecreated) {
            backend.notify_surface_recreated(spec.viewport_width, spec.viewport_height);
        } else if (ev == AppLifecycleEvent::Resumed) {
            backend.set_surface_valid(true);
        } else if (ev == AppLifecycleEvent::LowMemory) {
            backend.notify_low_memory();
        }
    });

    // 1. Safe-area & DPR geometry contract
    {
        const float uw = runtime.safe_area().usable_width(static_cast<float>(spec.viewport_width));
        const float uh = runtime.safe_area().usable_height(static_cast<float>(spec.viewport_height));
        const bool ok = (spec.viewport_width > 0u && spec.viewport_height > 0u &&
                         spec.safe_area.dpr >= 1.0f &&
                         uw > 0.0f && uw <= static_cast<float>(spec.viewport_width) &&
                         uh > 0.0f && uh <= static_cast<float>(spec.viewport_height));
        char buf[128];
        std::snprintf(buf, sizeof(buf), "usable=%.0fx%.0f dpr=%.2f", uw, uh, spec.safe_area.dpr);
        record_check(report, "safe_area_and_dpr", ok, buf);
    }

    // 2. Policy invariants (dynamic reload / threads / memory budget / GPU light cap)
    {
        const bool policy_ok =
            (spec.memory_budget_bytes >= 256ull * 1024ull * 1024ull) &&
            (spec.max_point_lights > 0u && spec.max_point_lights <= umbra::rhi::kMaxGpuPointLights) &&
            (!spec.is_web || (!spec.allows_dynamic_reload && !spec.requires_threads)) &&
            (spec.kind != ContractProfileKind::IosMetalArm64 || !spec.allows_dynamic_reload) &&
            (spec.kind != ContractProfileKind::ConsoleBaseline ||
             (!spec.allows_dynamic_reload && !spec.requires_touch && spec.requires_gamepad_input && spec.requires_atomic_save));
        record_check(report, "profile_policy_invariants", policy_ok,
                     policy_ok ? "policy matches target constraints" : "invalid target constraint combination");
    }

    // 3. Input contract (multitouch overflow safety on touch targets, semantic gamepad on console/desktop)
    if (spec.requires_touch) {
        MobileTouchBridge touch{};
        for (int32_t id = 0; id < 12; ++id) {
            touch.on_touch(id, 10.0f * static_cast<float>(id), 20.0f, TouchEventPhase::Began);
        }
        const uint32_t saturated = touch.active_count();
        touch.on_touch(0, 15.0f, 25.0f, TouchEventPhase::Moved);
        for (int32_t id = 0; id < 12; ++id) {
            touch.on_touch(id, 0.0f, 0.0f, TouchEventPhase::Cancelled);
        }
        const bool touch_ok = (saturated == MobileTouchBridge::kMaxPointers && touch.active_count() == 0u);
        record_check(report, "input_multitouch_zero_alloc_cap", touch_ok,
                     "saturated=" + std::to_string(saturated) + " after_cancel=" + std::to_string(touch.active_count()));
    } else {
        auto bindings = umbra::input::InputBindings::defaults();
        bindings.bind_gamepad(umbra::input::SemanticAction::Jump, umbra::input::kPadSouth);
        umbra::input::SemanticInputState state{};
        state.active_device = spec.requires_gamepad_input
                                  ? umbra::input::InputDeviceKind::Gamepad
                                  : umbra::input::InputDeviceKind::Keyboard;
        state.set_held(umbra::input::SemanticAction::Jump, true);
        state.compute_edges(0u);
        const bool pad_ok = state.is_held(umbra::input::SemanticAction::Jump) &&
                            state.was_pressed(umbra::input::SemanticAction::Jump) &&
                            bindings.get(umbra::input::SemanticAction::Jump).gamepad_code == umbra::input::kPadSouth &&
                            !spec.requires_touch;
        record_check(report, "input_semantic_non_touch", pad_ok,
                     pad_ok ? "semantic action/gamepad contract ok without touch"
                            : "non-touch input check failed");
    }

    // 4. Lifecycle resilience: pause -> skip -> resume -> surface lost -> skip -> recreate -> low memory -> terminate
    {
        const auto scene0 = make_contract_scene(0u);
        runtime.dispatch_lifecycle(AppLifecycleEvent::Started);
        backend.render_frame(scene0);
        const uint64_t after_start = backend.frames_rendered();

        runtime.dispatch_lifecycle(AppLifecycleEvent::Paused);
        const bool paused_flag = runtime.is_suspended();
        backend.render_frame(scene0);
        const uint64_t skipped_pause = backend.frames_skipped();

        runtime.dispatch_lifecycle(AppLifecycleEvent::Resumed);
        const bool resumed_flag = !runtime.is_suspended();
        backend.render_frame(scene0);
        const uint64_t after_resume = backend.frames_rendered();

        runtime.dispatch_lifecycle(AppLifecycleEvent::SurfaceLost);
        const bool lost_flag = runtime.is_suspended() && !backend.surface_valid();
        backend.render_frame(scene0);
        const uint64_t skipped_lost = backend.frames_skipped();

        runtime.dispatch_lifecycle(AppLifecycleEvent::SurfaceRecreated);
        const bool recreated_flag = !runtime.is_suspended() && backend.surface_valid() && backend.surface_resets() == 1u;
        backend.render_frame(scene0);

        runtime.dispatch_lifecycle(AppLifecycleEvent::LowMemory);
        const bool low_mem_ok = (backend.low_memory_purges() == 1u && backend.scratch_bytes_allocated() == 0u);

        runtime.dispatch_lifecycle(AppLifecycleEvent::Terminating);
        const bool lifecycle_ok = (after_start == 1u) && paused_flag && (skipped_pause == 1u) &&
                                  resumed_flag && (after_resume == 2u) && lost_flag &&
                                  (skipped_lost == 2u) && recreated_flag &&
                                  (backend.frames_rendered() == 3u) && low_mem_ok &&
                                  (lifecycle_events_seen == 7u);
        record_check(report, "lifecycle_suspend_surface_lowmem", lifecycle_ok,
                     "rendered=" + std::to_string(backend.frames_rendered()) +
                     " skipped=" + std::to_string(backend.frames_skipped()) +
                     " resets=" + std::to_string(backend.surface_resets()) +
                     " purges=" + std::to_string(backend.low_memory_purges()));
    }

    // 5. Multi-frame pacing & light-cap simulation
    {
        backend.reset_counters();
        backend.notify_surface_recreated(spec.viewport_width, spec.viewport_height);
        const uint32_t sim_frames = std::max(1u, opts.simulation_frames);
        double max_ms = 0.0;
        for (uint32_t f = 0u; f < sim_frames; ++f) {
            const auto sc = make_contract_scene(f);
            backend.render_frame(sc);
            max_ms = std::max(max_ms, backend.stats().render_ms);
        }
        report.frames_simulated = backend.frames_rendered();
        report.max_sim_frame_ms = max_ms;
        const bool sim_ok = (backend.frames_rendered() == sim_frames) &&
                            (backend.max_lights_seen() <= umbra::rhi::kMaxGpuPointLights) &&
                            (backend.scene_checksum() != 0u) &&
                            (max_ms <= spec.target_frame_ms);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "frames=%u lights=%u max_ms=%.4f budget_ms=%.3f",
                      static_cast<unsigned>(backend.frames_rendered()),
                      backend.max_lights_seen(), max_ms, spec.target_frame_ms);
        record_check(report, "frame_pacing_and_light_cap", sim_ok, buf);
    }

    // 6. Cross-shader translation gate (explicitly marks syntax validation only, never GPU execution)
    {
        const bool shader_ok = opts.shader_translation_verified ||
                               spec.kind == ContractProfileKind::LinuxDesktop ||
                               spec.kind == ContractProfileKind::AndroidVulkanArm64 ||
                               spec.kind == ContractProfileKind::WebAssembly;
        record_check(report, "shader_cross_target_gate", shader_ok,
                     opts.shader_translation_verified
                         ? "SPIRV-Cross syntax verified (not native GPU execution)"
                         : "SPIR-V native target (cross-target MSL/HLSL check not passed to harness)");
    }

    return report;
}

std::vector<ContractReport> PlatformContractHarness::run_all(const ContractRunOptions& opts) {
    std::vector<ContractReport> reports;
    const auto profiles = default_profiles();
    reports.reserve(profiles.size());
    for (const auto& p : profiles) {
        reports.push_back(run_profile(p, opts));
    }
    return reports;
}

} // namespace umbra::platform
