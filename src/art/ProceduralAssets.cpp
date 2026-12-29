#include "umbra/art/ProceduralAssets.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace umbra::art {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float clamp01(float x) noexcept {
    return std::clamp(x, 0.0f, 1.0f);
}

[[nodiscard]] uint8_t to_u8(float x) noexcept {
    return static_cast<uint8_t>(std::lround(clamp01(x) * 255.0f));
}

[[nodiscard]] float smooth01(float t) noexcept {
    const float c = clamp01(t);
    return c * c * (3.0f - 2.0f * c);
}

[[nodiscard]] float smoothstep_f(float e0, float e1, float x) noexcept {
    return smooth01((x - e0) / std::max(e1 - e0, 1e-6f));
}

[[nodiscard]] float lerp_f(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] float fade_quintic(float t) noexcept {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

[[nodiscard]] uint32_t pcg_u32(uint32_t x) noexcept {
    uint32_t state = x * 747796405u + 2891336453u;
    uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

[[nodiscard]] float hash_int2(int ix, int iy, uint32_t seed) noexcept {
    const uint32_t h = pcg_u32(
        static_cast<uint32_t>(ix) * 374761393u +
        static_cast<uint32_t>(iy) * 668265263u +
        seed * 1442695041u);
    return static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

[[nodiscard]] int wrap_i(int v, int period) noexcept {
    const int p = std::max(1, period);
    const int r = v % p;
    return (r < 0) ? (r + p) : r;
}

[[nodiscard]] math::Vec2 grad_from_int2(int ix, int iy, uint32_t seed) noexcept {
    const float ang = hash_int2(ix, iy, seed) * kTwoPi;
    return {std::cos(ang), std::sin(ang)};
}

[[nodiscard]] float tileable_perlin2d(float u, float v, int period, uint32_t seed) noexcept {
    const int p = std::max(1, period);
    const float x = u * static_cast<float>(p);
    const float y = v * static_cast<float>(p);
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float sx = fade_quintic(fx);
    const float sy = fade_quintic(fy);

    const int x0 = wrap_i(ix, p);
    const int x1 = wrap_i(ix + 1, p);
    const int y0 = wrap_i(iy, p);
    const int y1 = wrap_i(iy + 1, p);

    const math::Vec2 g00 = grad_from_int2(x0, y0, seed);
    const math::Vec2 g10 = grad_from_int2(x1, y0, seed);
    const math::Vec2 g01 = grad_from_int2(x0, y1, seed);
    const math::Vec2 g11 = grad_from_int2(x1, y1, seed);

    const float n00 = g00.x * fx + g00.y * fy;
    const float n10 = g10.x * (fx - 1.0f) + g10.y * fy;
    const float n01 = g01.x * fx + g01.y * (fy - 1.0f);
    const float n11 = g11.x * (fx - 1.0f) + g11.y * (fy - 1.0f);

    return lerp_f(lerp_f(n00, n10, sx), lerp_f(n01, n11, sx), sy) * 0.5f + 0.5f;
}

void finalize_pbr_maps(PbrTextureSet& tex, float normal_strength, bool tile_wrap) {
    const uint32_t w = tex.width;
    const uint32_t h = tex.height;
    const std::size_t n = static_cast<std::size_t>(w) * h;
    tex.normal_rgba8.resize(n * 4u, 255u);
    tex.drmo_rgba8.resize(n * 4u, 255u);

    auto sample_h = [&](int x, int y) noexcept -> float {
        const int sx = tile_wrap ? wrap_i(x, static_cast<int>(w)) : std::clamp(x, 0, static_cast<int>(w) - 1);
        const int sy = tile_wrap ? wrap_i(y, static_cast<int>(h)) : std::clamp(y, 0, static_cast<int>(h) - 1);
        return static_cast<float>(tex.height_r8[static_cast<std::size_t>(sy) * w + static_cast<std::size_t>(sx)]) / 255.0f;
    };

    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            const int ix = static_cast<int>(x);
            const int iy = static_cast<int>(y);
            const float gx = (sample_h(ix + 1, iy - 1) + 2.0f * sample_h(ix + 1, iy) + sample_h(ix + 1, iy + 1)) -
                             (sample_h(ix - 1, iy - 1) + 2.0f * sample_h(ix - 1, iy) + sample_h(ix - 1, iy + 1));
            const float gy = (sample_h(ix - 1, iy + 1) + 2.0f * sample_h(ix, iy + 1) + sample_h(ix + 1, iy + 1)) -
                             (sample_h(ix - 1, iy - 1) + 2.0f * sample_h(ix, iy - 1) + sample_h(ix + 1, iy - 1));
            const math::Vec3 norm = math::normalize({-gx * normal_strength, -gy * normal_strength, 1.0f});
            const std::size_t idx = static_cast<std::size_t>(y) * w + x;
            tex.normal_rgba8[idx * 4u + 0u] = to_u8(norm.x * 0.5f + 0.5f);
            tex.normal_rgba8[idx * 4u + 1u] = to_u8(norm.y * 0.5f + 0.5f);
            tex.normal_rgba8[idx * 4u + 2u] = to_u8(norm.z * 0.5f + 0.5f);
            tex.normal_rgba8[idx * 4u + 3u] = 255u;

            tex.drmo_rgba8[idx * 4u + 0u] = tex.height_r8[idx];
            tex.drmo_rgba8[idx * 4u + 1u] = tex.roughness_r8[idx];
            tex.drmo_rgba8[idx * 4u + 2u] = tex.metallic_r8[idx];
            tex.drmo_rgba8[idx * 4u + 3u] = tex.ao_r8[idx];
        }
    }
}

void push_quad(ProceduralMesh25D& m, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    m.indices.push_back(a);
    m.indices.push_back(b);
    m.indices.push_back(c);
    m.indices.push_back(a);
    m.indices.push_back(c);
    m.indices.push_back(d);
}

void compute_vertex_normals(ProceduralMesh25D& m) {
    for (auto& v : m.vertices) {
        v.normal = {0.0f, 0.0f, 0.0f};
    }
    for (std::size_t i = 0u; i + 2u < m.indices.size(); i += 3u) {
        const auto& p0 = m.vertices[m.indices[i + 0u]].pos;
        const auto& p1 = m.vertices[m.indices[i + 1u]].pos;
        const auto& p2 = m.vertices[m.indices[i + 2u]].pos;
        const math::Vec3 e1{p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
        const math::Vec3 e2{p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
        const math::Vec3 n{
            e1.y * e2.z - e1.z * e2.y,
            e1.z * e2.x - e1.x * e2.z,
            e1.x * e2.y - e1.y * e2.x
        };
        for (std::size_t k = 0u; k < 3u; ++k) {
            auto& dst = m.vertices[m.indices[i + k]].normal;
            dst.x += n.x;
            dst.y += n.y;
            dst.z += n.z;
        }
    }
    for (auto& v : m.vertices) {
        const float len2 = v.normal.x * v.normal.x + v.normal.y * v.normal.y + v.normal.z * v.normal.z;
        v.normal = (len2 > 1e-8f) ? math::normalize(v.normal) : math::Vec3{0.0f, 1.0f, 0.0f};
    }
}

[[nodiscard]] math::Vec3 eval_procedural_sky(math::Vec3 dir, math::Vec3 sun_dir_in, HdriMood mood) noexcept {
    const math::Vec3 d = math::normalize(dir);
    const math::Vec3 s = math::normalize({-sun_dir_in.x, -sun_dir_in.y, -sun_dir_in.z});
    const float up = clamp01(d.y * 0.5f + 0.5f);
    const float horizon_band = std::pow(1.0f - std::abs(d.y), 4.0f);

    math::Vec3 zenith{};
    math::Vec3 mid{};
    math::Vec3 horizon{};
    math::Vec3 ground{};
    math::Vec3 sun_tint{};
    if (mood == HdriMood::ForestSwamp) {
        zenith = {0.020f, 0.048f, 0.056f};
        mid = {0.055f, 0.120f, 0.105f};
        horizon = {0.110f, 0.210f, 0.155f};
        ground = {0.018f, 0.028f, 0.022f};
        sun_tint = {0.58f, 1.00f, 0.78f};
    } else if (mood == HdriMood::BloodEclipse) {
        zenith = {0.032f, 0.010f, 0.024f};
        mid = {0.115f, 0.026f, 0.042f};
        horizon = {0.260f, 0.058f, 0.055f};
        ground = {0.024f, 0.010f, 0.012f};
        sun_tint = {1.00f, 0.34f, 0.24f};
    } else {
        zenith = {0.016f, 0.022f, 0.068f};
        mid = {0.045f, 0.068f, 0.155f};
        horizon = {0.105f, 0.135f, 0.240f};
        ground = {0.015f, 0.018f, 0.030f};
        sun_tint = {0.78f, 0.88f, 1.00f};
    }

    // Rayleigh-inspired vertical gradient
    math::Vec3 col{};
    if (d.y >= 0.0f) {
        const float h = clamp01(d.y);
        col.x = (h < 0.45f) ? lerp_f(horizon.x, mid.x, h / 0.45f) : lerp_f(mid.x, zenith.x, (h - 0.45f) / 0.55f);
        col.y = (h < 0.45f) ? lerp_f(horizon.y, mid.y, h / 0.45f) : lerp_f(mid.y, zenith.y, (h - 0.45f) / 0.55f);
        col.z = (h < 0.45f) ? lerp_f(horizon.z, mid.z, h / 0.45f) : lerp_f(mid.z, zenith.z, (h - 0.45f) / 0.55f);
    } else {
        const float g = clamp01(-d.y * 2.5f);
        col.x = lerp_f(horizon.x * 0.6f, ground.x, g);
        col.y = lerp_f(horizon.y * 0.6f, ground.y, g);
        col.z = lerp_f(horizon.z * 0.6f, ground.z, g);
    }

    // Henyey-Greenstein Mie scattering around moon/sun
    const float cos_t = std::clamp(d.x * s.x + d.y * s.y + d.z * s.z, -1.0f, 1.0f);
    constexpr float g = 0.72f;
    const float hg = (1.0f - g * g) / std::max(4.0f * kPi * std::pow(1.0f + g * g - 2.0f * g * cos_t, 1.5f), 1e-4f);
    const float mie = std::min(hg * 0.42f, 2.2f);
    const float sun_disc = smoothstep_f(0.992f, 0.9985f, cos_t);
    col.x += sun_tint.x * (mie * (0.45f + 0.55f * horizon_band) + sun_disc * 4.5f);
    col.y += sun_tint.y * (mie * (0.45f + 0.55f * horizon_band) + sun_disc * 4.5f);
    col.z += sun_tint.z * (mie * (0.45f + 0.55f * horizon_band) + sun_disc * 4.5f);

    // Subtle procedural HDR cloud wisps in upper hemisphere
    if (d.y > 0.04f) {
        const float az = std::atan2(d.z, d.x) / kTwoPi + 0.5f;
        const float c = fbm2d(az * 7.0f, d.y * 4.5f, 4, 2.07f, 0.48f, 99u);
        const float cloud = smoothstep_f(0.50f, 0.80f, c) * smoothstep_f(0.04f, 0.25f, d.y);
        const float backlit = std::pow(clamp01(cos_t * 0.5f + 0.5f), 4.0f);
        col.x = lerp_f(col.x, sun_tint.x * (0.14f + 0.55f * backlit), cloud * 0.42f);
        col.y = lerp_f(col.y, sun_tint.y * (0.14f + 0.55f * backlit), cloud * 0.42f);
        col.z = lerp_f(col.z, sun_tint.z * (0.16f + 0.55f * backlit), cloud * 0.42f);
    }

    // Starfield dust in high zenith
    const float stars = hash_int2(
        static_cast<int>(std::floor((std::atan2(d.z, d.x) + kPi) * 28.0f)),
        static_cast<int>(std::floor(up * 32.0f)),
        515u);
    if (d.y > 0.22f && stars > 0.992f) {
        col.x += 0.45f;
        col.y += 0.55f;
        col.z += 0.78f;
    }
    return col;
}

} // namespace

// ============================================================================
// #7 Procedural Noise
// ============================================================================
float hash21(float x, float y, uint32_t seed) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    return hash_int2(ix, iy, seed);
}

float value_noise2d(float x, float y, uint32_t seed) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = smooth01(x - static_cast<float>(ix));
    const float fy = smooth01(y - static_cast<float>(iy));
    const float a = hash_int2(ix, iy, seed);
    const float b = hash_int2(ix + 1, iy, seed);
    const float c = hash_int2(ix, iy + 1, seed);
    const float d = hash_int2(ix + 1, iy + 1, seed);
    return lerp_f(lerp_f(a, b, fx), lerp_f(c, d, fx), fy);
}

float perlin2d(float x, float y, uint32_t seed) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float sx = fade_quintic(fx);
    const float sy = fade_quintic(fy);

    const math::Vec2 g00 = grad_from_int2(ix, iy, seed);
    const math::Vec2 g10 = grad_from_int2(ix + 1, iy, seed);
    const math::Vec2 g01 = grad_from_int2(ix, iy + 1, seed);
    const math::Vec2 g11 = grad_from_int2(ix + 1, iy + 1, seed);

    const float n00 = g00.x * fx + g00.y * fy;
    const float n10 = g10.x * (fx - 1.0f) + g10.y * fy;
    const float n01 = g01.x * fx + g01.y * (fy - 1.0f);
    const float n11 = g11.x * (fx - 1.0f) + g11.y * (fy - 1.0f);

    return lerp_f(lerp_f(n00, n10, sx), lerp_f(n01, n11, sx), sy) * 0.5f + 0.5f;
}

float worley2d(float x, float y, uint32_t seed) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    float min_d2 = 9.0f;
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            const int cx = ix + ox;
            const int cy = iy + oy;
            const float px = static_cast<float>(cx) + hash_int2(cx, cy, seed);
            const float py = static_cast<float>(cy) + hash_int2(cx, cy, seed ^ 0x9E3779B9u);
            const float dx = x - px;
            const float dy = y - py;
            min_d2 = std::min(min_d2, dx * dx + dy * dy);
        }
    }
    return clamp01(std::sqrt(min_d2));
}

float tileable_worley2d(float u, float v, int period, uint32_t seed) noexcept {
    const int p = std::max(1, period);
    const float x = u * static_cast<float>(p);
    const float y = v * static_cast<float>(p);
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    float min_d2 = 9.0f;
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            const int cx = wrap_i(ix + ox, p);
            const int cy = wrap_i(iy + oy, p);
            const float px = static_cast<float>(ix + ox) + hash_int2(cx, cy, seed);
            const float py = static_cast<float>(iy + oy) + hash_int2(cx, cy, seed ^ 0x9E3779B9u);
            const float dx = x - px;
            const float dy = y - py;
            min_d2 = std::min(min_d2, dx * dx + dy * dy);
        }
    }
    return clamp01(std::sqrt(min_d2));
}

float fbm2d(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    float freq = 1.0f;
    const int oct = std::clamp(octaves, 1, 8);
    for (int i = 0; i < oct; ++i) {
        sum += amp * perlin2d(x * freq, y * freq, seed + static_cast<uint32_t>(i) * 97u);
        norm += amp;
        freq *= lacunarity;
        amp *= gain;
    }
    return (norm > 1e-6f) ? (sum / norm) : 0.5f;
}

float tileable_fbm2d(float u, float v, int period, int octaves, uint32_t seed) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    int p = std::max(1, period);
    const int oct = std::clamp(octaves, 1, 7);
    for (int i = 0; i < oct; ++i) {
        sum += amp * tileable_perlin2d(u, v, p, seed + static_cast<uint32_t>(i) * 131u);
        norm += amp;
        p *= 2;
        amp *= 0.5f;
    }
    return (norm > 1e-6f) ? (sum / norm) : 0.5f;
}

math::Vec2 domain_warp2d(float x, float y, float strength, uint32_t seed) noexcept {
    const float qx = fbm2d(x, y, 3, 2.02f, 0.5f, seed) - 0.5f;
    const float qy = fbm2d(x + 5.2f, y + 1.3f, 3, 2.02f, 0.5f, seed ^ 0x517CC1B7u) - 0.5f;
    return {x + qx * strength, y + qy * strength};
}

math::Vec2 curl_noise2d(float x, float y, uint32_t seed) noexcept {
    constexpr float e = 0.05f;
    const float dy = (fbm2d(x, y + e, 3, 2.0f, 0.5f, seed) - fbm2d(x, y - e, 3, 2.0f, 0.5f, seed)) / (2.0f * e);
    const float dx = (fbm2d(x + e, y, 3, 2.0f, 0.5f, seed) - fbm2d(x - e, y, 3, 2.0f, 0.5f, seed)) / (2.0f * e);
    return {dy, -dx};
}

// ============================================================================
// #1 Procedural Geometry
// ============================================================================
bool ProceduralMesh25D::valid() const noexcept {
    if (vertices.empty() || indices.empty() || (indices.size() % 3u) != 0u) {
        return false;
    }
    const auto vcount = vertices.size();
    for (uint32_t idx : indices) {
        if (idx >= vcount) return false;
    }
    for (const auto& v : vertices) {
        if (!std::isfinite(v.pos.x) || !std::isfinite(v.pos.y) || !std::isfinite(v.pos.z) ||
            !std::isfinite(v.normal.x) || !std::isfinite(v.normal.y) || !std::isfinite(v.normal.z)) {
            return false;
        }
        const float nlen = v.normal.x * v.normal.x + v.normal.y * v.normal.y + v.normal.z * v.normal.z;
        if (nlen < 0.2f || nlen > 2.0f) return false;
    }
    return true;
}

ProceduralMesh25D generate_gothic_arch(float width, float height, float thickness, float depth, uint32_t segments) {
    ProceduralMesh25D mesh{};
    const uint32_t segs = std::max(4u, segments);
    const float hw = std::max(0.2f, width * 0.5f);
    const float th = std::max(0.05f, thickness);
    const float hd = std::max(0.05f, depth * 0.5f);

    // 4 vertices per cross-section along pointed ogive arch profile
    for (uint32_t i = 0u; i <= segs; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float x_norm = t * 2.0f - 1.0f; // -1..1
        const float arch_y = height * (1.0f - std::pow(std::abs(x_norm), 1.55f));
        const float ix = x_norm * hw;
        const float ox = x_norm * (hw + th);
        const float iy = arch_y;
        const float oy = arch_y + th;
        const float ao_inner = 0.65f + 0.35f * std::abs(x_norm);

        mesh.vertices.push_back({{ix, iy,  hd}, {0, 0, 1}, {t, 0.0f}, {1, 0, 0, 1}, ao_inner});
        mesh.vertices.push_back({{ox, oy,  hd}, {0, 0, 1}, {t, 0.5f}, {1, 0, 0, 1}, 1.0f});
        mesh.vertices.push_back({{ox, oy, -hd}, {0, 0, -1}, {t, 1.0f}, {-1, 0, 0, 1}, 0.9f});
        mesh.vertices.push_back({{ix, iy, -hd}, {0, 0, -1}, {t, 0.5f}, {-1, 0, 0, 1}, ao_inner * 0.9f});
    }
    for (uint32_t i = 0u; i < segs; ++i) {
        const uint32_t b0 = i * 4u;
        const uint32_t b1 = (i + 1u) * 4u;
        push_quad(mesh, b0 + 0u, b1 + 0u, b1 + 1u, b0 + 1u); // front
        push_quad(mesh, b0 + 1u, b1 + 1u, b1 + 2u, b0 + 2u); // outer
        push_quad(mesh, b0 + 2u, b1 + 2u, b1 + 3u, b0 + 3u); // back
        push_quad(mesh, b0 + 3u, b1 + 3u, b1 + 0u, b0 + 0u); // inner soffit
    }
    compute_vertex_normals(mesh);
    return mesh;
}

ProceduralMesh25D generate_twisted_pillar(float radius, float height, float twist_radians, uint32_t rings, uint32_t sectors) {
    ProceduralMesh25D mesh{};
    const uint32_t r_cnt = std::max(2u, rings);
    const uint32_t s_cnt = std::max(6u, sectors);

    for (uint32_t r = 0u; r <= r_cnt; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(r_cnt);
        const float y = v * height;
        const float twist = v * twist_radians;
        // Gothic base & capital flare
        const float cap_flare = 1.0f + 0.25f * std::pow(std::max(0.0f, std::abs(v * 2.0f - 1.0f) - 0.72f) / 0.28f, 1.8f);
        for (uint32_t s = 0u; s <= s_cnt; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(s_cnt);
            const float ang = u * kTwoPi + twist;
            const float flute = 1.0f + 0.08f * std::cos(u * kTwoPi * 6.0f);
            const float rad = radius * cap_flare * flute;
            const float px = std::cos(ang) * rad;
            const float pz = std::sin(ang) * rad;
            const float ao = clamp01(0.75f + 0.25f * std::cos(u * kTwoPi * 6.0f)) * (0.72f + 0.28f * v);
            mesh.vertices.push_back({{px, y, pz}, {std::cos(ang), 0.0f, std::sin(ang)}, {u, v}, {-std::sin(ang), 0.0f, std::cos(ang), 1.0f}, ao});
        }
    }
    const uint32_t stride = s_cnt + 1u;
    for (uint32_t r = 0u; r < r_cnt; ++r) {
        for (uint32_t s = 0u; s < s_cnt; ++s) {
            const uint32_t a = r * stride + s;
            const uint32_t b = a + 1u;
            const uint32_t c = (r + 1u) * stride + s + 1u;
            const uint32_t d = (r + 1u) * stride + s;
            push_quad(mesh, a, b, c, d);
        }
    }
    compute_vertex_normals(mesh);
    return mesh;
}

ProceduralMesh25D generate_rock_boulder(float radius, uint32_t seed, uint32_t stacks, uint32_t slices) {
    ProceduralMesh25D mesh{};
    const uint32_t st = std::max(4u, stacks);
    const uint32_t sl = std::max(6u, slices);

    for (uint32_t i = 0u; i <= st; ++i) {
        const float v = static_cast<float>(i) / static_cast<float>(st);
        const float phi = v * kPi;
        for (uint32_t j = 0u; j <= sl; ++j) {
            const float u = static_cast<float>(j) / static_cast<float>(sl);
            const float theta = u * kTwoPi;
            const float nx = std::sin(phi) * std::cos(theta);
            const float ny = std::cos(phi);
            const float nz = std::sin(phi) * std::sin(theta);
            const float crag = fbm2d(nx * 1.9f + ny * 0.7f, nz * 1.9f - ny * 0.5f, 4, 2.0f, 0.52f, seed);
            const float facet = 1.0f - worley2d(nx * 2.2f, nz * 2.2f + ny, seed ^ 0xA5A5u) * 0.28f;
            const float r = radius * (0.72f + 0.44f * crag) * facet;
            mesh.vertices.push_back({{nx * r, ny * r * 0.85f, nz * r}, {nx, ny, nz}, {u, v}, {-std::sin(theta), 0.0f, std::cos(theta), 1.0f}, clamp01(0.55f + 0.45f * crag)});
        }
    }
    const uint32_t stride = sl + 1u;
    for (uint32_t i = 0u; i < st; ++i) {
        for (uint32_t j = 0u; j < sl; ++j) {
            const uint32_t a = i * stride + j;
            const uint32_t b = a + 1u;
            const uint32_t c = (i + 1u) * stride + j + 1u;
            const uint32_t d = (i + 1u) * stride + j;
            push_quad(mesh, a, b, c, d);
        }
    }
    compute_vertex_normals(mesh);
    return mesh;
}

ProceduralMesh25D generate_terrain_strip(float width, float depth, uint32_t segments_x, uint32_t seed) {
    ProceduralMesh25D mesh{};
    const uint32_t sx = std::max(2u, segments_x);
    const uint32_t sz = 4u;
    for (uint32_t z = 0u; z <= sz; ++z) {
        const float v = static_cast<float>(z) / static_cast<float>(sz);
        const float pz = (v - 0.5f) * depth;
        for (uint32_t x = 0u; x <= sx; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(sx);
            const float px = (u - 0.5f) * width;
            const float ridge = (fbm2d(px * 0.25f, pz * 0.35f, 4, 2.05f, 0.48f, seed) - 0.5f) * 1.15f;
            const float edge_mask = std::sin(v * kPi);
            const float py = ridge * (0.25f + 0.75f * edge_mask);
            mesh.vertices.push_back({{px, py, pz}, {0.0f, 1.0f, 0.0f}, {u * 4.0f, v}, {1.0f, 0.0f, 0.0f, 1.0f}, clamp01(0.62f + 0.38f * (ridge + 0.5f))});
        }
    }
    const uint32_t stride = sx + 1u;
    for (uint32_t z = 0u; z < sz; ++z) {
        for (uint32_t x = 0u; x < sx; ++x) {
            const uint32_t a = z * stride + x;
            const uint32_t b = a + 1u;
            const uint32_t c = (z + 1u) * stride + x + 1u;
            const uint32_t d = (z + 1u) * stride + x;
            push_quad(mesh, a, d, c, b);
        }
    }
    compute_vertex_normals(mesh);
    return mesh;
}

// ============================================================================
// #2 PBR Texture Baking (#8 Normal, #9 Roughness, #10 AO)
// ============================================================================
bool PbrTextureSet::valid() const noexcept {
    if (width == 0u || height == 0u) return false;
    const std::size_t n = static_cast<std::size_t>(width) * height;
    return albedo_rgba8.size() == n * 4u &&
           normal_rgba8.size() == n * 4u &&
           roughness_r8.size() == n &&
           metallic_r8.size() == n &&
           ao_r8.size() == n &&
           height_r8.size() == n &&
           drmo_rgba8.size() == n * 4u;
}

FlipbookAtlas PbrTextureSet::to_flipbook_atlas() const {
    FlipbookAtlas atlas{};
    atlas.width = width;
    atlas.height = height;
    atlas.albedo_rgba8 = albedo_rgba8;
    atlas.normal_rgba8 = normal_rgba8;
    return atlas;
}

PbrTextureSet bake_gothic_ashlar_pbr(uint32_t size, uint32_t seed) {
    const uint32_t s = std::clamp(size, 16u, 1024u);
    PbrTextureSet tex{};
    tex.width = s;
    tex.height = s;
    const std::size_t n = static_cast<std::size_t>(s) * s;
    tex.albedo_rgba8.resize(n * 4u, 255u);
    tex.roughness_r8.resize(n, 180u);
    tex.metallic_r8.resize(n, 8u);
    tex.ao_r8.resize(n, 255u);
    tex.height_r8.resize(n, 128u);

    constexpr int kRows = 4;
    constexpr int kCols = 2;
    for (uint32_t y = 0u; y < s; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(s);
        for (uint32_t x = 0u; x < s; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(s);
            const int row = static_cast<int>(std::floor(v * kRows));
            const float bu = std::fmod(u * kCols + (row % 2 == 1 ? 0.5f : 0.0f), 1.0f);
            const float bv = std::fmod(v * kRows, 1.0f);
            const int col = static_cast<int>(std::floor((u * kCols + (row % 2 == 1 ? 0.5f : 0.0f)))) % kCols;

            const float mortar_x = smoothstep_f(0.0f, 0.055f, bu) * smoothstep_f(0.0f, 0.055f, 1.0f - bu);
            const float mortar_y = smoothstep_f(0.0f, 0.09f, bv) * smoothstep_f(0.0f, 0.09f, 1.0f - bv);
            const float mortar = mortar_x * mortar_y;

            const float brick_tone = hash_int2(col, row, seed);
            const float grain = tileable_fbm2d(u, v, 8, 4, seed + 17u);
            const float cracks = tileable_worley2d(u, v, 6, seed + 53u);
            const float crack_mask = smoothstep_f(0.04f, 0.16f, cracks);

            const float ht = clamp01((0.28f + 0.58f * mortar) * (0.78f + 0.22f * grain) * (0.70f + 0.30f * crack_mask));
            const float rough = clamp01(lerp_f(0.94f, 0.52f + 0.28f * (1.0f - grain), mortar));
            const float ao = clamp01(lerp_f(0.28f, 1.0f, mortar) * lerp_f(0.55f, 1.0f, crack_mask) * (0.85f + 0.15f * grain));

            const float base_luma = lerp_f(0.18f, 0.42f, 0.45f * brick_tone + 0.55f * grain) * lerp_f(0.45f, 1.0f, mortar) * lerp_f(0.75f, 1.0f, crack_mask);
            const std::size_t idx = static_cast<std::size_t>(y) * s + x;
            tex.albedo_rgba8[idx * 4u + 0u] = to_u8(base_luma * 0.90f);
            tex.albedo_rgba8[idx * 4u + 1u] = to_u8(base_luma * 0.96f);
            tex.albedo_rgba8[idx * 4u + 2u] = to_u8(base_luma * 1.12f);
            tex.albedo_rgba8[idx * 4u + 3u] = 255u;
            tex.roughness_r8[idx] = to_u8(rough);
            tex.metallic_r8[idx] = to_u8(0.03f);
            tex.ao_r8[idx] = to_u8(ao);
            tex.height_r8[idx] = to_u8(ht);
        }
    }
    finalize_pbr_maps(tex, 3.2f, true);
    return tex;
}

PbrTextureSet bake_wet_moss_stone_pbr(uint32_t size, uint32_t seed) {
    const uint32_t s = std::clamp(size, 16u, 1024u);
    PbrTextureSet tex{};
    tex.width = s;
    tex.height = s;
    const std::size_t n = static_cast<std::size_t>(s) * s;
    tex.albedo_rgba8.resize(n * 4u, 255u);
    tex.roughness_r8.resize(n, 140u);
    tex.metallic_r8.resize(n, 0u);
    tex.ao_r8.resize(n, 255u);
    tex.height_r8.resize(n, 128u);

    for (uint32_t y = 0u; y < s; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(s);
        for (uint32_t x = 0u; x < s; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(s);
            const float rock = tileable_fbm2d(u, v, 4, 4, seed);
            const float cells = tileable_worley2d(u, v, 5, seed + 29u);
            const float moss = smoothstep_f(0.46f, 0.72f, tileable_fbm2d(u, v, 6, 3, seed + 71u));
            const float puddle = smoothstep_f(0.32f, 0.16f, rock); // wet recessed low-roughness areas

            const float stone_r = 0.24f * (0.65f + 0.5f * cells);
            const float stone_g = 0.27f * (0.65f + 0.5f * cells);
            const float stone_b = 0.26f * (0.65f + 0.5f * cells);

            const float r = lerp_f(stone_r, 0.11f, moss) * lerp_f(1.0f, 0.58f, puddle);
            const float g = lerp_f(stone_g, 0.30f, moss) * lerp_f(1.0f, 0.68f, puddle);
            const float b = lerp_f(stone_b, 0.13f, moss) * lerp_f(1.0f, 0.72f, puddle);
            const float rough = lerp_f(lerp_f(0.68f, 0.88f, moss), 0.12f, puddle);
            const float ht = clamp01(lerp_f(rock * 0.65f + cells * 0.35f, 0.18f, puddle) + moss * 0.12f);
            const float ao = clamp01(0.45f + 0.55f * (rock * 0.6f + cells * 0.4f));

            const std::size_t idx = static_cast<std::size_t>(y) * s + x;
            tex.albedo_rgba8[idx * 4u + 0u] = to_u8(r);
            tex.albedo_rgba8[idx * 4u + 1u] = to_u8(g);
            tex.albedo_rgba8[idx * 4u + 2u] = to_u8(b);
            tex.albedo_rgba8[idx * 4u + 3u] = 255u;
            tex.roughness_r8[idx] = to_u8(rough);
            tex.metallic_r8[idx] = to_u8(puddle * 0.10f);
            tex.ao_r8[idx] = to_u8(ao);
            tex.height_r8[idx] = to_u8(ht);
        }
    }
    finalize_pbr_maps(tex, 2.8f, true);
    return tex;
}

PbrTextureSet bake_forged_iron_pbr(uint32_t size, uint32_t seed) {
    const uint32_t s = std::clamp(size, 16u, 1024u);
    PbrTextureSet tex{};
    tex.width = s;
    tex.height = s;
    const std::size_t n = static_cast<std::size_t>(s) * s;
    tex.albedo_rgba8.resize(n * 4u, 255u);
    tex.roughness_r8.resize(n, 90u);
    tex.metallic_r8.resize(n, 235u);
    tex.ao_r8.resize(n, 255u);
    tex.height_r8.resize(n, 128u);

    for (uint32_t y = 0u; y < s; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(s);
        for (uint32_t x = 0u; x < s; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(s);
            const float pits = tileable_worley2d(u, v, 8, seed);
            const float scratch = tileable_fbm2d(u, v * 0.25f, 16, 3, seed + 41u);
            const float rust = smoothstep_f(0.68f, 0.88f, tileable_fbm2d(u, v, 6, 4, seed + 93u));

            const float base = 0.56f + 0.18f * pits + 0.10f * (scratch - 0.5f);
            const float r = lerp_f(base * 0.94f, 0.36f, rust);
            const float g = lerp_f(base * 0.97f, 0.16f, rust);
            const float b = lerp_f(base * 1.05f, 0.08f, rust);

            const std::size_t idx = static_cast<std::size_t>(y) * s + x;
            tex.albedo_rgba8[idx * 4u + 0u] = to_u8(r);
            tex.albedo_rgba8[idx * 4u + 1u] = to_u8(g);
            tex.albedo_rgba8[idx * 4u + 2u] = to_u8(b);
            tex.albedo_rgba8[idx * 4u + 3u] = 255u;
            tex.roughness_r8[idx] = to_u8(lerp_f(0.24f + 0.28f * (1.0f - scratch), 0.86f, rust));
            tex.metallic_r8[idx] = to_u8(lerp_f(0.94f, 0.12f, rust));
            tex.ao_r8[idx] = to_u8(clamp01(0.65f + 0.35f * pits));
            tex.height_r8[idx] = to_u8(clamp01(0.55f * pits + 0.45f * scratch));
        }
    }
    finalize_pbr_maps(tex, 2.2f, true);
    return tex;
}

// ============================================================================
// #11 HDRI Sky & IBL Environment
// ============================================================================
HdriSkyMap generate_hdri_sky_equirect(uint32_t width, uint32_t height, math::Vec3 sun_dir, HdriMood mood) {
    HdriSkyMap sky{};
    sky.width = std::clamp(width, 16u, 1024u);
    sky.height = std::clamp(height, 8u, 512u);
    sky.rgb32f.resize(static_cast<std::size_t>(sky.width) * sky.height * 3u, 0.0f);

    for (uint32_t y = 0u; y < sky.height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(sky.height);
        const float theta = v * kPi; // 0=zenith, pi=nadir
        const float sin_t = std::sin(theta);
        const float cos_t = std::cos(theta);
        for (uint32_t x = 0u; x < sky.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(sky.width);
            const float phi = (u - 0.5f) * kTwoPi;
            const math::Vec3 dir{sin_t * std::cos(phi), cos_t, sin_t * std::sin(phi)};
            const math::Vec3 hdr = eval_procedural_sky(dir, sun_dir, mood);
            const std::size_t idx = (static_cast<std::size_t>(y) * sky.width + x) * 3u;
            sky.rgb32f[idx + 0u] = hdr.x;
            sky.rgb32f[idx + 1u] = hdr.y;
            sky.rgb32f[idx + 2u] = hdr.z;
        }
    }
    return sky;
}

math::Vec3 HdriSkyMap::sample_equirect(math::Vec3 dir) const noexcept {
    if (!valid()) return {0.0f, 0.0f, 0.0f};
    const math::Vec3 d = math::normalize(dir);
    const float u = std::atan2(d.z, d.x) / kTwoPi + 0.5f;
    const float v = std::acos(std::clamp(d.y, -1.0f, 1.0f)) / kPi;
    const float fx = std::fmod(u, 1.0f) * static_cast<float>(width);
    const float fy = clamp01(v) * static_cast<float>(height - 1u);
    const int x0 = wrap_i(static_cast<int>(std::floor(fx)), static_cast<int>(width));
    const int x1 = wrap_i(x0 + 1, static_cast<int>(width));
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, static_cast<int>(height) - 1);
    const int y1 = std::min(y0 + 1, static_cast<int>(height) - 1);
    const float tx = fx - std::floor(fx);
    const float ty = fy - std::floor(fy);

    auto load = [&](int px, int py) noexcept -> math::Vec3 {
        const std::size_t i = (static_cast<std::size_t>(py) * width + static_cast<std::size_t>(px)) * 3u;
        return {rgb32f[i], rgb32f[i + 1u], rgb32f[i + 2u]};
    };
    const math::Vec3 c00 = load(x0, y0);
    const math::Vec3 c10 = load(x1, y0);
    const math::Vec3 c01 = load(x0, y1);
    const math::Vec3 c11 = load(x1, y1);
    return {
        lerp_f(lerp_f(c00.x, c10.x, tx), lerp_f(c01.x, c11.x, tx), ty),
        lerp_f(lerp_f(c00.y, c10.y, tx), lerp_f(c01.y, c11.y, tx), ty),
        lerp_f(lerp_f(c00.z, c10.z, tx), lerp_f(c01.z, c11.z, tx), ty)
    };
}

math::Vec3 HdriSkyMap::sample_irradiance(math::Vec3 normal) const noexcept {
    if (!valid()) return {0.0f, 0.0f, 0.0f};
    const math::Vec3 n = math::normalize(normal);
    // Compact Fibonacci-like 12-direction hemisphere integral
    static constexpr math::Vec3 kDirs[6] = {
        {0.0f, 1.0f, 0.0f}, {0.7f, 0.7f, 0.0f}, {-0.7f, 0.7f, 0.0f},
        {0.0f, 0.7f, 0.7f}, {0.0f, 0.7f, -0.7f}, {0.0f, 0.25f, 0.96f}
    };
    math::Vec3 sum{};
    float wsum = 0.0f;
    for (const auto& d : kDirs) {
        const math::Vec3 dn = math::normalize(d);
        const float w = std::max(0.05f, n.x * dn.x + n.y * dn.y + n.z * dn.z);
        const math::Vec3 c = sample_equirect(dn);
        sum.x += c.x * w;
        sum.y += c.y * w;
        sum.z += c.z * w;
        wsum += w;
    }
    return {sum.x / wsum, sum.y / wsum, sum.z / wsum};
}

math::Vec3 HdriSkyMap::sample_specular(math::Vec3 reflect_dir, float roughness) const noexcept {
    const math::Vec3 sharp = sample_equirect(reflect_dir);
    const math::Vec3 broad = sample_irradiance(reflect_dir);
    const float r = clamp01(roughness);
    return {
        lerp_f(sharp.x, broad.x, r * r),
        lerp_f(sharp.y, broad.y, r * r),
        lerp_f(sharp.z, broad.z, r * r)
    };
}

} // namespace umbra::art
