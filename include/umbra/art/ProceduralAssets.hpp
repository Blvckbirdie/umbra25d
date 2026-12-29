#pragma once

#include "umbra/art/Flipbook.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <vector>

namespace umbra::art {

// ============================================================================
// #7 Procedural Noise (deterministic, zero-alloc, tileable options)
// ============================================================================
[[nodiscard]] float hash21(float x, float y, uint32_t seed = 0u) noexcept;
[[nodiscard]] float value_noise2d(float x, float y, uint32_t seed = 0u) noexcept;
[[nodiscard]] float perlin2d(float x, float y, uint32_t seed = 0u) noexcept;
[[nodiscard]] float worley2d(float x, float y, uint32_t seed = 0u) noexcept;
[[nodiscard]] float fbm2d(float x, float y, int octaves = 4, float lacunarity = 2.03f, float gain = 0.5f, uint32_t seed = 0u) noexcept;
[[nodiscard]] float tileable_fbm2d(float u, float v, int period = 4, int octaves = 4, uint32_t seed = 0u) noexcept;
[[nodiscard]] float tileable_worley2d(float u, float v, int period = 4, uint32_t seed = 0u) noexcept;
[[nodiscard]] math::Vec2 domain_warp2d(float x, float y, float strength = 0.35f, uint32_t seed = 0u) noexcept;
[[nodiscard]] math::Vec2 curl_noise2d(float x, float y, uint32_t seed = 0u) noexcept;

// ============================================================================
// #1 Procedural Geometry (2.5D/3D meshes with normals, tangents, UVs, AO)
// ============================================================================
struct ProceduralVertex {
    math::Vec3 pos{};
    math::Vec3 normal{0.0f, 0.0f, 1.0f};
    math::Vec2 uv{};
    math::Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f};
    float ao = 1.0f;
};

struct ProceduralMesh25D {
    std::vector<ProceduralVertex> vertices{};
    std::vector<uint32_t> indices{};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] uint32_t triangle_count() const noexcept {
        return static_cast<uint32_t>(indices.size() / 3u);
    }
};

[[nodiscard]] ProceduralMesh25D generate_gothic_arch(
    float width = 3.2f,
    float height = 4.4f,
    float thickness = 0.45f,
    float depth = 0.6f,
    uint32_t segments = 16u);

[[nodiscard]] ProceduralMesh25D generate_twisted_pillar(
    float radius = 0.42f,
    float height = 5.0f,
    float twist_radians = 1.6f,
    uint32_t rings = 12u,
    uint32_t sectors = 16u);

[[nodiscard]] ProceduralMesh25D generate_rock_boulder(
    float radius = 1.0f,
    uint32_t seed = 42u,
    uint32_t stacks = 10u,
    uint32_t slices = 16u);

[[nodiscard]] ProceduralMesh25D generate_terrain_strip(
    float width = 16.0f,
    float depth = 3.0f,
    uint32_t segments_x = 32u,
    uint32_t seed = 7u);

// ============================================================================
// #2 PBR Textures (#8 Normal Map, #9 Roughness Map, #10 Ambient Occlusion)
// ============================================================================
struct PbrTextureSet {
    uint32_t width = 0u;
    uint32_t height = 0u;
    std::vector<uint8_t> albedo_rgba8{};    // sRGB albedo + alpha
    std::vector<uint8_t> normal_rgba8{};    // tangent-space normal (UNORM)
    std::vector<uint8_t> roughness_r8{};    // linear [0..255]
    std::vector<uint8_t> metallic_r8{};     // linear [0..255]
    std::vector<uint8_t> ao_r8{};           // ambient occlusion [0..255]
    std::vector<uint8_t> height_r8{};       // bump/height [0..255]
    std::vector<uint8_t> drmo_rgba8{};      // packed: R=height, G=roughness, B=metallic, A=ao

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] FlipbookAtlas to_flipbook_atlas() const;
};

[[nodiscard]] PbrTextureSet bake_gothic_ashlar_pbr(uint32_t size = 128u, uint32_t seed = 101u);
[[nodiscard]] PbrTextureSet bake_wet_moss_stone_pbr(uint32_t size = 128u, uint32_t seed = 202u);
[[nodiscard]] PbrTextureSet bake_forged_iron_pbr(uint32_t size = 128u, uint32_t seed = 303u);

// ============================================================================
// #11 HDRI Sky & IBL Environment (Equirectangular HDR RGB32F)
// ============================================================================
enum class HdriMood : uint8_t {
    GothicNight = 0u,
    ForestSwamp = 1u,
    BloodEclipse = 2u
};

struct HdriSkyMap {
    uint32_t width = 0u;
    uint32_t height = 0u;
    std::vector<float> rgb32f{}; // width * height * 3 linear HDR floats

    [[nodiscard]] bool valid() const noexcept {
        return width > 0u && height > 0u && rgb32f.size() == static_cast<std::size_t>(width) * height * 3u;
    }
    [[nodiscard]] math::Vec3 sample_equirect(math::Vec3 dir) const noexcept;
    [[nodiscard]] math::Vec3 sample_irradiance(math::Vec3 normal) const noexcept;
    [[nodiscard]] math::Vec3 sample_specular(math::Vec3 reflect_dir, float roughness) const noexcept;
};

[[nodiscard]] HdriSkyMap generate_hdri_sky_equirect(
    uint32_t width = 128u,
    uint32_t height = 64u,
    math::Vec3 sun_dir = {-0.42f, -0.74f, -0.52f},
    HdriMood mood = HdriMood::GothicNight);

} // namespace umbra::art
