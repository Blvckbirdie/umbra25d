#pragma once

#include "umbra/platform/MobileTouchBridge.hpp"
#include "umbra/platform/PlatformTarget.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::platform {

/// Vendor-neutral platform contract profiles verified by PlatformContractHarness.
/// Does NOT emulate proprietary Xcode/Metal runtimes or NDA console SDKs; it tests
/// Umbra25D's own public runtime/RHI/input/lifecycle invariants under target constraints.
enum class ContractProfileKind : uint8_t {
    LinuxDesktop = 0,
    AndroidVulkanArm64 = 1,
    IosMetalArm64 = 2,
    WebAssembly = 3,
    ConsoleBaseline = 4
};

struct PlatformProfileSpec {
    ContractProfileKind kind = ContractProfileKind::LinuxDesktop;
    std::string_view name{};
    TargetOS os = TargetOS::Linux;
    GraphicsApiHint primary_gfx = GraphicsApiHint::Vulkan13;
    AudioApiHint primary_audio = AudioApiHint::Alsa;
    uint32_t viewport_width = 1280u;
    uint32_t viewport_height = 720u;
    SafeAreaInsets safe_area{};
    double target_frame_ms = 8.333; // 120 Hz baseline
    uint64_t memory_budget_bytes = 4ull * 1024ull * 1024ull * 1024ull;
    uint32_t max_point_lights = umbra::rhi::kMaxGpuPointLights;
    bool requires_touch = false;
    bool allows_dynamic_reload = true;
    bool requires_threads = true;
    bool requires_atomic_save = true;
    bool requires_gamepad_input = false;
    bool is_mobile = false;
    bool is_web = false;
    std::string_view shader_target_label{"SPIR-V"};
};

/// Deterministic null/contract render backend that tracks lifecycle gating,
/// surface resets, low-memory purges, light counts, and frame metrics without GPU calls.
class ContractNullBackend final : public umbra::rhi::IRenderBackend {
public:
    ContractNullBackend(uint32_t width, uint32_t height, std::string name = "ContractNullBackend");

    [[nodiscard]] std::string_view backend_name() const noexcept override { return name_; }
    void render_frame(const umbra::rhi::RenderScene25D& scene) override;
    [[nodiscard]] bool save_ppm(const std::string& path) const override;
    [[nodiscard]] uint32_t width() const noexcept override { return width_; }
    [[nodiscard]] uint32_t height() const noexcept override { return height_; }
    [[nodiscard]] umbra::rhi::RenderStats stats() const noexcept override { return last_stats_; }

    void set_surface_valid(bool valid) noexcept { surface_valid_ = valid; }
    void notify_surface_recreated(uint32_t width, uint32_t height) noexcept;
    void notify_low_memory() noexcept;
    void reset_counters() noexcept;

    [[nodiscard]] bool surface_valid() const noexcept { return surface_valid_; }
    [[nodiscard]] uint64_t frames_rendered() const noexcept { return frames_rendered_; }
    [[nodiscard]] uint64_t frames_skipped() const noexcept { return frames_skipped_; }
    [[nodiscard]] uint64_t surface_resets() const noexcept { return surface_resets_; }
    [[nodiscard]] uint64_t low_memory_purges() const noexcept { return low_memory_purges_; }
    [[nodiscard]] uint32_t max_lights_seen() const noexcept { return max_lights_seen_; }
    [[nodiscard]] uint64_t scene_checksum() const noexcept { return scene_checksum_; }
    [[nodiscard]] uint64_t scratch_bytes_allocated() const noexcept { return scratch_bytes_; }

private:
    std::string name_{};
    uint32_t width_ = 1u;
    uint32_t height_ = 1u;
    bool surface_valid_ = true;
    uint64_t frames_rendered_ = 0u;
    uint64_t frames_skipped_ = 0u;
    uint64_t surface_resets_ = 0u;
    uint64_t low_memory_purges_ = 0u;
    uint32_t max_lights_seen_ = 0u;
    uint64_t scene_checksum_ = 0u;
    uint64_t scratch_bytes_ = 0u;
    umbra::rhi::RenderStats last_stats_{};
};

struct ContractCheckResult {
    std::string id{};
    bool passed = false;
    std::string detail{};
};

struct ContractReport {
    ContractProfileKind profile = ContractProfileKind::LinuxDesktop;
    std::string profile_name{};
    std::string shader_target_label{};
    uint32_t checks_passed = 0u;
    uint32_t checks_failed = 0u;
    uint64_t frames_simulated = 0u;
    double max_sim_frame_ms = 0.0;
    std::vector<ContractCheckResult> results{};

    [[nodiscard]] bool ok() const noexcept { return checks_failed == 0u; }
    [[nodiscard]] std::string to_json() const;
};

struct ContractRunOptions {
    uint32_t simulation_frames = 120u;
    bool shader_translation_verified = false;
};

/// Runs Umbra25D engine contract checks against desktop, Android, iOS, WebAssembly,
/// and vendor-neutral console constraint profiles.
class PlatformContractHarness {
public:
    [[nodiscard]] static PlatformProfileSpec make_profile(ContractProfileKind kind) noexcept;
    [[nodiscard]] static std::vector<PlatformProfileSpec> default_profiles();
    [[nodiscard]] static ContractReport run_profile(
        const PlatformProfileSpec& spec,
        const ContractRunOptions& opts = {});
    [[nodiscard]] static std::vector<ContractReport> run_all(
        const ContractRunOptions& opts = {});
};

} // namespace umbra::platform
