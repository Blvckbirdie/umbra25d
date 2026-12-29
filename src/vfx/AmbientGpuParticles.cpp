#include "umbra/vfx/AmbientGpuParticles.hpp"

#include <algorithm>
#include <cmath>

namespace umbra::vfx {
namespace {

[[nodiscard]] float hash01(uint32_t x) noexcept {
    uint32_t s = x * 747796405u + 2891336453u;
    uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return static_cast<float>(((w >> 22u) ^ w) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

} // namespace

AmbientGpuParticles::AmbientGpuParticles(uint32_t count)
    : count_(std::max(1u, count)),
      sim_(std::max(64u, count)) {}

void AmbientGpuParticles::shutdown() noexcept {
    sim_.shutdown();
    init_attempted_ = false;
    cpu_particles_.clear();
}

void AmbientGpuParticles::step_and_build(
    const rhi::RenderScene25D& scene,
    uint32_t fb_width,
    uint32_t fb_height,
    uint64_t frame_counter,
    void* vk_physical_device,
    void* vk_device,
    void* vk_queue,
    uint32_t queue_family_index,
    std::vector<rhi::SparkDrawCmd>& out_sparks) {
    out_sparks.clear();
    if (!scene.effects.gpu_particles_enabled && !scene.effects.ambient_particles_enabled) {
        return;
    }

    const float world_h = std::max(scene.viewport_world_height, 0.5f);
    const float aspect = static_cast<float>(fb_width) / static_cast<float>(std::max(fb_height, 1u));
    const float world_w = world_h * aspect;
    const bool is_forest = (scene.biome == rhi::BiomeKind::ForestSwamp);

    if (cpu_particles_.size() != count_) {
        cpu_particles_.resize(count_);
        for (uint32_t i = 0u; i < count_; ++i) {
            const float px = scene.camera_pos.x + (hash01(i * 1973u + 17u) - 0.5f) * world_w * 1.05f;
            const float py = scene.camera_pos.y + (hash01(i * 9277u + 31u) - 0.48f) * world_h * 0.92f;
            auto& p = cpu_particles_[i];
            p.pos = {px, py};
            p.prev_pos = p.pos;
            p.vel = {(hash01(i * 4099u + 7u) - 0.5f) * 0.7f, 0.25f + hash01(i * 7919u + 53u) * 0.55f};
            p.life = 1.2f + hash01(i * 3571u + 11u) * 2.8f;
            p.max_life = 4.0f;
            p.size_start = 0.065f + hash01(i * 6151u + 23u) * 0.085f;
            p.size_end = 0.025f;
            p.angular_vel = 0.8f;
        }
    }

    bool ran_gpu = false;
    if (scene.effects.gpu_particles_enabled) {
        if (!init_attempted_) {
            init_attempted_ = true;
            (void)sim_.initialize_shared(
                vk_physical_device,
                vk_device,
                vk_queue,
                queue_family_index);
        }
        if (sim_.is_ready()) {
            GpuSimPushConstants spc{};
            spc.dt = 1.0f / 60.0f;
            spc.gravity = is_forest ? 0.08f : 0.22f;
            spc.drag = 0.15f;
            spc.floor_y = scene.camera_pos.y - world_h * 0.55f;
            spc.restitution = 0.45f;
            spc.count = count_;
            spc.frame_seed = static_cast<uint32_t>(frame_counter & 0xFFFFFFFFu);
            spc.flags = 3u; // bit0=bounce jitter, bit1=curl-noise turbulence
            ran_gpu = sim_.dispatch_step(cpu_particles_, spc).has_value();
        }
    }

    out_sparks.reserve(count_);
    for (uint32_t i = 0u; i < count_; ++i) {
        auto& p = cpu_particles_[i];
        if (!ran_gpu) {
            p.prev_pos = p.pos;
            const float fi = static_cast<float>(i);
            p.pos.x += std::sin(scene.time_sec * 0.9f + fi) * 0.012f;
            p.pos.y += (0.008f + hash01(i * 1013u) * 0.010f);
            p.life -= 1.0f / 60.0f;
        }
        if (p.life <= 0.0f || p.pos.y > scene.camera_pos.y + world_h * 0.58f) {
            const uint32_t salt = static_cast<uint32_t>(frame_counter * 131u) + i;
            p.pos.x = scene.camera_pos.x + (hash01(salt * 1973u + 17u) - 0.5f) * world_w;
            p.pos.y = scene.camera_pos.y - world_h * 0.46f;
            p.prev_pos = p.pos;
            p.vel = {(hash01(salt * 4099u + 7u) - 0.5f) * 0.7f, 0.35f};
            p.life = 3.5f;
        }
        const float r = std::max(0.055f, p.size_start * 1.45f);
        const float pulse = 0.60f + 0.40f * std::sin(scene.time_sec * 3.8f + static_cast<float>(i) * 1.3f);
        const math::Vec3 pcol = is_forest
            ? ((i % 3u == 0u) ? math::Vec3{0.42f, 1.95f, 0.95f} : math::Vec3{0.92f, 1.65f, 0.58f})
            : ((i % 3u == 0u) ? math::Vec3{2.10f, 0.88f, 0.35f} : math::Vec3{0.85f, 1.28f, 2.15f});
        out_sparks.push_back({p.pos, p.prev_pos, pcol, r, 0.58f * pulse});
    }
}

} // namespace umbra::vfx
