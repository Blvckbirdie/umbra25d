#pragma once

#include "umbra/vfx/VfxSystem.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace umbra::vfx {

/// Executor real Vulkan 1.3 Compute Shader para `shaders/vk_particles.comp.spv`.
/// Aloca storage buffer host-visible/coherent com layout `std430` (80 B/partícula),
/// despacha workgroups de 64 threads com push constants (32 B), aguarda fence e
/// sincroniza o estado simulado na GPU de volta para o buffer CPU.
class GpuParticleSimulator {
public:
    explicit GpuParticleSimulator(uint32_t max_particles = 4096u);
    ~GpuParticleSimulator();

    GpuParticleSimulator(const GpuParticleSimulator&) = delete;
    GpuParticleSimulator& operator=(const GpuParticleSimulator&) = delete;

    [[nodiscard]] std::expected<void, std::string> initialize(const std::string& spv_path = {});
    /// Attaches compute shader pipeline to an existing Vulkan 1.3 device/queue (no duplicate VkInstance/VkDevice).
    [[nodiscard]] std::expected<void, std::string> initialize_shared(
        void* vk_physical_device,
        void* vk_device,
        void* vk_compute_queue,
        uint32_t queue_family_index,
        const std::string& spv_path = {});
    [[nodiscard]] bool is_ready() const noexcept { return ready_; }
    [[nodiscard]] uint32_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] const std::string& device_name() const noexcept { return device_name_; }
    [[nodiscard]] uint64_t dispatch_count() const noexcept { return dispatch_count_; }

    /// Executa `vk_particles.comp.spv` na GPU (Vulkan 1.3) atualizando `particles` in-place.
    [[nodiscard]] std::expected<void, std::string> dispatch_step(
        std::span<GpuParticleLayout> particles,
        const GpuSimPushConstants& pc);

    void shutdown() noexcept;

private:
    uint32_t capacity_ = 4096u;
    bool ready_ = false;
    uint64_t dispatch_count_ = 0u;
    std::string device_name_{"unavailable"};
    [[maybe_unused]] void* state_ = nullptr; // opaque Vulkan compute state
};

} // namespace umbra::vfx
