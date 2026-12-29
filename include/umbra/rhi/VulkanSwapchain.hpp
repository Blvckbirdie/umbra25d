#pragma once

#include "umbra/rhi/HudRenderer.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <utility>

namespace umbra::platform {
class IWindow;
}

namespace umbra::rhi {

struct SwapchainConfig {
    uint32_t width = 1280;
    uint32_t height = 720;
    bool vsync = true;
    uint32_t max_frames_in_flight = 2;
};

enum class PresentModeKind : uint8_t {
    Fifo = 0,
    Mailbox = 1,
    Immediate = 2
};

struct SurfaceFormatChoice {
    uint32_t vk_format = 0;
    uint32_t vk_color_space = 0;
};

[[nodiscard]] PresentModeKind choose_present_mode(
    std::span<const PresentModeKind> available,
    bool vsync) noexcept;

[[nodiscard]] std::pair<uint32_t, uint32_t> choose_swapchain_extent(
    uint32_t desired_w,
    uint32_t desired_h,
    uint32_t min_w,
    uint32_t min_h,
    uint32_t max_w,
    uint32_t max_h) noexcept;

[[nodiscard]] uint32_t choose_swapchain_image_count(
    uint32_t min_images,
    uint32_t max_images) noexcept;

struct GpuFrameTimings {
    bool supported = false;
    bool valid = false;
    double total_gpu_ms = 0.0;
    double backdrop_ms = 0.0;
    double scene_ms = 0.0;
    double tonemap_hud_ms = 0.0;
    double timestamp_period_ns = 0.0;
};

class VulkanWindowRenderer {
public:
    VulkanWindowRenderer();
    ~VulkanWindowRenderer();

    VulkanWindowRenderer(const VulkanWindowRenderer&) = delete;
    VulkanWindowRenderer& operator=(const VulkanWindowRenderer&) = delete;
    VulkanWindowRenderer(VulkanWindowRenderer&&) noexcept;
    VulkanWindowRenderer& operator=(VulkanWindowRenderer&&) noexcept;

    [[nodiscard]] bool initialize(
        platform::IWindow& window,
        const SwapchainConfig& config = {});

    [[nodiscard]] bool render_and_present(
        const RenderScene25D& scene,
        const HudState* hud = nullptr,
        std::span<const uint8_t> custom_rgba8_overlay = {});
    [[nodiscard]] bool resize(uint32_t width, uint32_t height);
    void shutdown() noexcept;

    [[nodiscard]] bool is_initialized() const noexcept;
    [[nodiscard]] std::string_view device_name() const noexcept;
    [[nodiscard]] std::string_view present_mode_name() const noexcept;
    [[nodiscard]] std::string_view last_error() const noexcept;
    [[nodiscard]] const RenderStats& stats() const noexcept;
    [[nodiscard]] const GpuFrameTimings& gpu_timings() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace umbra::rhi
