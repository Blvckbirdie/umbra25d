#pragma once

#include "umbra/art/Art25D.hpp"
#include "umbra/core/EngineLoop.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::vfx {

enum class EmitterShape : uint8_t {
    Point = 0,
    Cone = 1,
    Circle = 2,
    Box = 3,
    Line = 4
};

enum class VfxBlendMode : uint8_t {
    Additive = 0,
    Alpha = 1
};

/// Layout std430 compatível byte-a-byte com shaders/vk_particles.comp (GpuParticle).
struct alignas(16) GpuParticleLayout {
    math::Vec2 pos{};
    math::Vec2 prev_pos{};
    math::Vec2 vel{};
    float life = 0.0f;
    float max_life = 1.0f;
    math::Vec4 color_start{1.0f, 1.0f, 1.0f, 1.0f};
    math::Vec4 color_end{1.0f, 0.2f, 0.1f, 0.0f};
    float size_start = 0.08f;
    float size_end = 0.01f;
    float rotation = 0.0f;
    float angular_vel = 0.0f;
};
static_assert(sizeof(GpuParticleLayout) == 80u, "GpuParticleLayout must match std430 vk_particles.comp");

struct GpuSimPushConstants {
    float dt = 1.0f / 120.0f;
    float gravity = -18.0f;
    float drag = 0.6f;
    float floor_y = -2.45f;
    float restitution = 0.35f;
    uint32_t count = 0u;
    uint32_t frame_seed = 0u;
    uint32_t flags = 0u;
};
static_assert(sizeof(GpuSimPushConstants) == 32u, "GpuSimPushConstants must match vk_particles.comp");

struct EmitterConfig {
    std::string name = "spark_burst";
    EmitterShape shape = EmitterShape::Cone;
    VfxBlendMode blend = VfxBlendMode::Additive;
    bool looping = false;
    bool bounce_on_floor = true;
    bool emit_distortion = false;

    float duration_sec = 0.6f;
    float spawn_rate_per_sec = 0.0f;
    uint32_t burst_count = 24u;

    math::Vec2 shape_extents{0.25f, 0.25f};
    float cone_angle_deg = 0.0f;
    float cone_spread_deg = 70.0f;

    float life_min = 0.22f;
    float life_max = 0.58f;
    float speed_min = 3.0f;
    float speed_max = 9.5f;
    float size_start = 0.075f;
    float size_end = 0.012f;
    float gravity = -22.0f;
    float drag = 0.8f;
    float restitution = 0.42f;
    float angular_vel_range = 6.0f;

    math::Vec4 color_start{2.8f, 1.35f, 0.45f, 1.0f};
    math::Vec4 color_end{1.4f, 0.16f, 0.06f, 0.0f};
    float trail_width = 0.0f;

    [[nodiscard]] std::string to_json() const;
    [[nodiscard]] static std::expected<EmitterConfig, std::string> from_json(std::string_view json_text);
};

struct DistortionPulse2D {
    math::Vec2 world_pos{};
    float radius = 1.2f;
    float strength = 0.35f;
    float life = 0.25f;
    float max_life = 0.25f;
};

struct VfxTrailPoint {
    math::Vec2 pos{};
    math::Vec4 color{};
    float width = 0.16f;
    float life = 0.18f;
    float max_life = 0.18f;
};

/// Sistema unificado de VFX: emissores editáveis (JSON), simulação determinística
/// compatível com o compute shader GPU `vk_particles.comp`, trails em fita (estilo
/// Demon Slayer / Shadow Hunter) e pulsos de distorção de calor/impacto.
class VfxSystem {
public:
    explicit VfxSystem(uint32_t max_particles = 2048u);

    uint32_t spawn_emitter(const EmitterConfig& cfg, math::Vec2 world_pos, float dir_deg = 0.0f);
    void stop_emitter(uint32_t emitter_id);
    void emit_burst(const EmitterConfig& cfg, math::Vec2 world_pos, core::Pcg32& rng);
    void push_trail_point(math::Vec2 pos, math::Vec4 color, float width = 0.20f, float life = 0.18f);
    void emit_distortion(math::Vec2 pos, float radius, float strength, float life = 0.22f);

    void update(float dt, float floor_y = -2.45f);
    void clear();

    /// Converte partículas ativas para comandos `SparkDrawCmd` do RHI 2.5D.
    void append_to_scene(rhi::RenderScene25D& scene) const;

    [[nodiscard]] uint32_t active_particle_count() const noexcept { return active_count_; }
    [[nodiscard]] uint32_t active_emitter_count() const noexcept { return static_cast<uint32_t>(emitters_.size()); }
    [[nodiscard]] std::span<const GpuParticleLayout> gpu_buffer() const noexcept {
        return {particles_.data(), active_count_};
    }
    [[nodiscard]] std::span<const DistortionPulse2D> distortions() const noexcept { return distortions_; }
    [[nodiscard]] std::span<const VfxTrailPoint> trail_points() const noexcept { return trails_; }

    /// Presets prontos inspirados em Demon Slayer / Shadow Hunter.
    [[nodiscard]] static EmitterConfig preset_blood_slash_arc();
    [[nodiscard]] static EmitterConfig preset_demon_slayer_ember();
    [[nodiscard]] static EmitterConfig preset_soul_aura();
    [[nodiscard]] static EmitterConfig preset_hit_spark_burst();
    [[nodiscard]] static EmitterConfig preset_dodge_afterimage_ring();

    /// Executa 1 passo exato equivalente ao shader `vk_particles.comp` no buffer fornecido.
    static void simulate_gpu_parity_step(
        std::span<GpuParticleLayout> buf,
        const GpuSimPushConstants& pc) noexcept;

private:
    struct ActiveEmitter {
        uint32_t id = 0u;
        EmitterConfig cfg{};
        math::Vec2 pos{};
        float elapsed = 0.0f;
        float spawn_accum = 0.0f;
        bool active = true;
    };

    void spawn_one(const EmitterConfig& cfg, math::Vec2 origin, core::Pcg32& rng) noexcept;

    uint32_t capacity_ = 2048u;
    uint32_t active_count_ = 0u;
    uint32_t next_id_ = 1u;
    uint32_t frame_seed_ = 1u;
    core::Pcg32 rng_{0x5EEDBEEFu};

    std::vector<GpuParticleLayout> particles_{};
    std::vector<ActiveEmitter> emitters_{};
    std::vector<DistortionPulse2D> distortions_{};
    std::vector<VfxTrailPoint> trails_{};
};

} // namespace umbra::vfx
