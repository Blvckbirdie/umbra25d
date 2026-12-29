#pragma once

#include "umbra/art/Art25D.hpp"
#include "umbra/art/Flipbook.hpp"
#include "umbra/assets/GltfModel.hpp"
#include "umbra/math/Math.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::rhi {

enum class BackendKind : uint8_t {
    Auto = 0,
    Vulkan = 1,
    SdlGpu = 2,
    Headless = 3
};

struct PointLight25D {
    umbra::math::Vec3 pos{0.0f, 0.0f, 1.5f};
    umbra::math::Vec3 color{1.0f, 0.85f, 0.65f};
    float intensity = 2.0f;
    float radius = 5.0f;
};

struct DirectionalLight25D {
    umbra::math::Vec3 dir{-0.42f, -0.74f, -0.52f};
    umbra::math::Vec3 color{0.62f, 0.76f, 1.0f};
    float intensity = 1.15f;
};

struct SpriteDrawCmd {
    const umbra::art::MultiLayerSprite25D* sprite = nullptr;
    umbra::art::Material25D material{};
    umbra::math::Vec2 world_pos{0.0f, 0.0f};
    umbra::math::Vec2 world_size{1.0f, 1.5f};
    float z_layer = 0.0f;
    bool flip_x = false;
    float alpha = 1.0f;
    bool is_ghost = false;
    umbra::math::Vec3 ghost_tint{0.25f, 0.45f, 1.0f};
    const umbra::art::FlipbookAtlas* atlas = nullptr; // when non-null, draws 1 textured quad (6 vertices)
    umbra::art::UvRect uv_rect{0.0f, 0.0f, 1.0f, 1.0f};
    umbra::math::Vec2 pivot{0.5f, 0.5f}; // {0.5, 0.5} center (legacy default); {0.5, 1.0} grounded feet
    umbra::math::Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    float rotation_rad = 0.0f; // optional CCW rotation around pivot for articulated 2D rig quads
};

struct PlatformDrawCmd {
    umbra::math::Aabb2D bounds{};
    bool one_way = false;
};

struct SparkDrawCmd {
    umbra::math::Vec2 world_pos{};
    umbra::math::Vec2 prev_world_pos{};
    umbra::math::Vec3 hdr_color{2.5f, 1.4f, 0.5f};
    float radius = 0.045f;
    float alpha = 1.0f;
};

struct SkinnedMeshDrawCmd {
    const assets::GltfModel* model = nullptr;
    std::span<const math::Mat4> bone_palette{};
    art::Material25D material = art::Material25D::shadow_hunter_default();
    math::Vec2 world_pos{}; // posição do pivô no chão (pés do personagem)
    float world_scale = 1.0f;
    float yaw_degrees = 20.0f;
    float pitch_degrees = -6.0f;
    float z_layer = 0.0f;
    bool flip_x = false;
};

enum class BiomeKind : uint8_t {
    GothicCastle = 0,
    ForestSwamp = 1
};

inline constexpr uint32_t kMaxGpuPointLights = 8U;

struct alignas(16) GpuPointLight {
    float pos_radius[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float color_intensity[4]{0.0f, 0.0f, 0.0f, 0.0f};
};
static_assert(sizeof(GpuPointLight) == 32U);

/// Canonical GPU contract matching vk_sprite25d SceneLightingUBO + normal_rgba8 binding (336 bytes).
struct alignas(16) SceneLightingUBO {
    float camera_info[4]{0.0f, 0.0f, 10.0f, 16.0f / 9.0f};
    float sun_dir_int[4]{-0.42f, -0.74f, -0.52f, 1.15f};
    float sun_color_time[4]{0.62f, 0.76f, 1.0f, 0.0f};
    float rim_color_power[4]{0.42f, 0.62f, 1.0f, 3.2f};
    float fog_color_count[4]{0.10f, 0.14f, 0.24f, 0.0f};
    GpuPointLight lights[kMaxGpuPointLights]{};
};
static_assert(sizeof(SceneLightingUBO) == 336U);

struct alignas(16) BackdropPushConstants {
    float camera_pos[2]{0.0f, 0.0f};
    float viewport_world_height = 10.0f;
    float time_sec = 0.0f;
    float aspect = 16.0f / 9.0f;
    float biome_id = 0.0f;             // 0 = GothicCastle, 1 = ForestSwamp
    float atmosphere_density = 1.0f;   // #3 Rayleigh/Mie atmospheric scattering
    float volumetric_light = 0.85f;    // #18 Volumetric god rays
    float hdri_intensity = 1.0f;       // #11 HDRI sky energy
    float volumetric_fog = 0.75f;      // #4 Volumetric fog layers
    float light_scatter = 0.80f;       // #14 In-scattering strength
    float sun_dir_x = -0.42f;
    float sun_dir_y = -0.74f;
    float fog_tint[3]{0.08f, 0.11f, 0.18f};
};
static_assert(sizeof(BackdropPushConstants) == 64U);

struct alignas(16) TonemapPushConstants {
    float texel_size[2]{0.0f, 0.0f};
    float exposure = 1.08f;
    float bloom_strength = 0.68f;
    float motion_vel[2]{0.0f, 0.0f};          // #6/#16 Motion blur screen-space velocity
    float motion_blur_strength = 0.0f;        // #6/#16 Motion blur strength [0..1]
    float planar_reflection_strength = 0.0f;  // #13 Planar reflection blend [0..1]
    float reflection_line_v = 0.80f;          // #13 Ground/water mirror horizon in UV [0..1]
    float time_sec = 0.0f;
    float contrast = 1.04f;                   // #17 Color grading contrast
    float saturation = 1.05f;                 // #17 Color grading saturation
    float temperature = 0.0f;                 // #17 Color temperature [-1 cool .. +1 warm]
    float vignette_strength = 0.36f;          // #17 Vignette strength
    float light_scatter = 0.35f;              // #14/#18 Screen-space volumetric scatter
    float chromatic_aberration = 0.0f;        // #17 Lens fringe [0..1]
};
static_assert(sizeof(TonemapPushConstants) == 64U);

struct RenderEffectsConfig {
    bool gpu_particles_enabled = false;       // #5 Real Vulkan compute particles on shared VkDevice
    bool ambient_particles_enabled = false;   // #15 Floating embers/spores/fireflies
    float atmosphere_density = 1.0f;          // #3 Atmospheric scattering
    float volumetric_fog_density = 0.75f;     // #4 Volumetric fog environments
    float volumetric_light_intensity = 0.85f; // #18 Volumetric god rays
    float light_scattering_strength = 0.80f;  // #14 Light scattering / subsurface haze
    float hdri_intensity = 1.0f;              // #11 HDRI sky intensity
    float soft_shadow_radius = 1.0f;          // #12 Soft shadows penumbra multiplier
    float planar_reflection_strength = 0.0f;  // #13 Planar reflection strength
    float reflection_line_v = 0.80f;          // #13 Mirror horizon line in UV Y
    umbra::math::Vec2 motion_velocity{0.0f, 0.0f}; // #6/#16 Motion blur velocity
    float motion_blur_strength = 0.0f;        // #6/#16 Motion blur / desfoque de movimento
    float exposure = 1.08f;                   // #17 Color correction exposure
    float bloom_strength = 0.68f;             // #14/#17 HDR bloom
    float contrast = 1.04f;                   // #17 Color grading contrast
    float saturation = 1.05f;                 // #17 Color grading saturation
    float temperature = 0.0f;                 // #17 Color grading temperature [-1..+1]
    float vignette_strength = 0.36f;          // #17 Vignette
    float screen_scatter = 0.35f;             // #14/#18 Screen-space radial scatter
    float chromatic_aberration = 0.0f;        // #17 Subtle RGB fringe
};

struct RenderScene25D {
    umbra::math::Vec2 camera_pos{0.0f, 0.0f};
    float viewport_world_height = 10.0f;
    float time_sec = 0.0f;
    BiomeKind biome = BiomeKind::GothicCastle;
    std::array<const umbra::art::FlipbookAtlas*, 6> parallax_layers{};
    umbra::math::Vec3 fog_tint{0.08f, 0.10f, 0.15f};
    RenderEffectsConfig effects{};
    DirectionalLight25D sun{};
    std::vector<PointLight25D> lights{};
    std::vector<PlatformDrawCmd> platforms{};
    std::vector<SpriteDrawCmd> sprites{};
    std::vector<umbra::art::SlashRibbonPoint> slash_points{};
    std::vector<SparkDrawCmd> sparks{};
    std::vector<SkinnedMeshDrawCmd> skinned_meshes{};
};

struct RenderStats {
    uint32_t draw_calls = 0;
    uint32_t sprites_drawn = 0;
    uint32_t lights_evaluated = 0;
    double render_ms = 0.0;
    uint32_t flipbook_sprites_drawn = 0;
    uint32_t flipbook_vertices = 0;
    uint32_t atlas_binds = 0;
    uint32_t legacy_texel_vertices = 0;
    uint32_t legacy_texel_cap_hits = 0;
};

class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;

    [[nodiscard]] virtual std::string_view backend_name() const noexcept = 0;
    virtual void render_frame(const RenderScene25D& scene) = 0;
    [[nodiscard]] virtual bool save_ppm(const std::string& path) const = 0;
    [[nodiscard]] virtual uint32_t width() const noexcept = 0;
    [[nodiscard]] virtual uint32_t height() const noexcept = 0;
    [[nodiscard]] virtual RenderStats stats() const noexcept = 0;

    [[nodiscard]] virtual std::span<const uint8_t> framebuffer_rgb8() const noexcept {
        return {};
    }
};

[[nodiscard]] bool is_vulkan_backend_available() noexcept;
[[nodiscard]] bool is_sdl_gpu_backend_available() noexcept;

[[nodiscard]] std::unique_ptr<IRenderBackend> create_software_ref_backend(uint32_t width, uint32_t height);
[[nodiscard]] std::unique_ptr<IRenderBackend> create_vulkan_backend(uint32_t width, uint32_t height);
[[nodiscard]] std::unique_ptr<IRenderBackend> create_sdl_gpu_backend(uint32_t width, uint32_t height);

[[nodiscard]] std::unique_ptr<IRenderBackend> create_backend(
    BackendKind kind,
    uint32_t width,
    uint32_t height);

} // namespace umbra::rhi
