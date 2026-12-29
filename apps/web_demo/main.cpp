#include "umbra/platform/PlatformTarget.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

namespace {

constexpr uint32_t kDemoW = 640u;
constexpr uint32_t kDemoH = 360u;

std::unique_ptr<umbra::rhi::IRenderBackend> g_backend{};
std::vector<uint8_t> g_rgba8{};

void ensure_init() {
    if (!g_backend) {
        g_backend = umbra::rhi::create_software_ref_backend(kDemoW, kDemoH);
        g_rgba8.resize(static_cast<std::size_t>(kDemoW) * kDemoH * 4u, 255u);
    }
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE uint32_t umbra_web_width() { return kDemoW; }
EMSCRIPTEN_KEEPALIVE uint32_t umbra_web_height() { return kDemoH; }

EMSCRIPTEN_KEEPALIVE uint32_t umbra_web_render_frame(float time_sec, int biome_id) {
    ensure_init();
    umbra::rhi::RenderScene25D scene{};
    scene.biome = (biome_id == 1) ? umbra::rhi::BiomeKind::ForestSwamp
                                  : umbra::rhi::BiomeKind::GothicCastle;
    scene.camera_pos = {time_sec * 1.15f, 0.0f};
    scene.viewport_world_height = 10.0f;
    scene.time_sec = time_sec;
    scene.fog_tint = (biome_id == 1) ? umbra::math::Vec3{0.06f, 0.16f, 0.10f}
                                     : umbra::math::Vec3{0.08f, 0.10f, 0.17f};
    scene.effects.atmosphere_density = 1.0f;
    scene.effects.volumetric_fog_density = 0.72f;
    scene.effects.volumetric_light_intensity = 0.90f;
    scene.effects.planar_reflection_strength = 0.45f;
    scene.platforms.push_back({{-12.0f, -3.4f, 12.0f, -2.9f}, false});
    scene.lights.push_back({{0.0f, 1.2f, 1.8f}, {1.0f, 0.62f, 0.25f}, 3.0f, 7.5f});

    g_backend->render_frame(scene);
    const auto rgb = g_backend->framebuffer_rgb8();
    const std::size_t px = static_cast<std::size_t>(kDemoW) * kDemoH;
    uint32_t non_black = 0u;
    for (std::size_t i = 0u; i < px; ++i) {
        const uint8_t r = rgb[i * 3u + 0u];
        const uint8_t g = rgb[i * 3u + 1u];
        const uint8_t b = rgb[i * 3u + 2u];
        g_rgba8[i * 4u + 0u] = r;
        g_rgba8[i * 4u + 1u] = g;
        g_rgba8[i * 4u + 2u] = b;
        g_rgba8[i * 4u + 3u] = 255u;
        if (static_cast<uint32_t>(r) + g + b > 10u) ++non_black;
    }
    return non_black;
}

EMSCRIPTEN_KEEPALIVE const uint8_t* umbra_web_rgba_ptr() {
    ensure_init();
    return g_rgba8.data();
}

} // extern "C"

int main() {
    const auto caps = umbra::platform::PlatformRuntime::query_capabilities();
    const uint32_t non_black = umbra_web_render_frame(0.5f, 0);
    std::printf("Umbra25D WebDemo OK (os=%.*s, %ux%u, non_black=%u)\n",
                static_cast<int>(umbra::platform::PlatformRuntime::os_name(caps.os).size()),
                umbra::platform::PlatformRuntime::os_name(caps.os).data(),
                kDemoW, kDemoH, non_black);
    return non_black > 0u ? 0 : 1;
}
