#pragma once

#include "umbra/rhi/Rhi.hpp"
#include "umbra/vfx/GpuParticleSimulator.hpp"

#include <cstdint>
#include <vector>

namespace umbra::vfx {

/// Shared GPU-compute (Vulkan 1.3 vk_particles.comp with curl noise) ambient particle pool
/// reused across VulkanBackend and VulkanSwapchain to avoid duplicating simulation logic.
class AmbientGpuParticles {
public:
    static constexpr uint32_t kDefaultCount = 96u;

    explicit AmbientGpuParticles(uint32_t count = kDefaultCount);

    void shutdown() noexcept;

    /// Steps particles via shared-device Vulkan compute (falls back to deterministic CPU drift if unavailable)
    /// and returns a view of ready-to-render HDR spark quads.
    void step_and_build(
        const rhi::RenderScene25D& scene,
        uint32_t fb_width,
        uint32_t fb_height,
        uint64_t frame_counter,
        void* vk_physical_device,
        void* vk_device,
        void* vk_queue,
        uint32_t queue_family_index,
        std::vector<rhi::SparkDrawCmd>& out_sparks);

    [[nodiscard]] bool using_gpu_compute() const noexcept { return sim_.is_ready(); }
    [[nodiscard]] uint64_t gpu_dispatch_count() const noexcept { return sim_.dispatch_count(); }

private:
    uint32_t count_ = kDefaultCount;
    GpuParticleSimulator sim_;
    std::vector<GpuParticleLayout> cpu_particles_{};
    bool init_attempted_ = false;
};

} // namespace umbra::vfx
