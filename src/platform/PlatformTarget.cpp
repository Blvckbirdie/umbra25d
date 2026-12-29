#include "umbra/platform/PlatformTarget.hpp"

#include <algorithm>

namespace umbra::platform {

float SafeAreaInsets::usable_width(float total_px) const noexcept {
    return std::max(0.0f, total_px - left_px - right_px);
}

float SafeAreaInsets::usable_height(float total_px) const noexcept {
    return std::max(0.0f, total_px - top_px - bottom_px);
}

PlatformCapabilities PlatformRuntime::query_capabilities() noexcept {
    PlatformCapabilities caps{};
    caps.os = current_os();
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    caps.supports_vulkan = true;
#endif
#if defined(UMBRA_HAS_SDL_GPU) && UMBRA_HAS_SDL_GPU
    caps.supports_sdl_gpu = true;
#endif
    switch (caps.os) {
        case TargetOS::Linux:
            caps.primary_gfx = caps.supports_vulkan ? GraphicsApiHint::Vulkan13 : GraphicsApiHint::SoftwareRef;
            caps.primary_audio = AudioApiHint::Alsa;
            caps.supports_dynamic_reload = true;
            break;
        case TargetOS::Windows:
            caps.primary_gfx = caps.supports_vulkan ? GraphicsApiHint::Vulkan13 : GraphicsApiHint::Direct3D12;
            caps.primary_audio = AudioApiHint::WinMM;
            caps.supports_dynamic_reload = true;
            break;
        case TargetOS::MacOS:
            caps.primary_gfx = GraphicsApiHint::Metal;
            caps.primary_audio = AudioApiHint::CoreAudio;
            caps.supports_metal = true;
            caps.supports_dynamic_reload = true;
            break;
        case TargetOS::Android:
            caps.primary_gfx = GraphicsApiHint::Vulkan13;
            caps.primary_audio = AudioApiHint::AAudio;
            caps.supports_touch = true;
            caps.supports_dynamic_reload = true;
            caps.is_mobile = true;
            break;
        case TargetOS::Ios:
            caps.primary_gfx = GraphicsApiHint::Metal;
            caps.primary_audio = AudioApiHint::CoreAudio;
            caps.supports_metal = true;
            caps.supports_touch = true;
            caps.supports_dynamic_reload = false;
            caps.is_mobile = true;
            break;
        case TargetOS::WebAssembly:
            caps.primary_gfx = GraphicsApiHint::WebGpu;
            caps.primary_audio = AudioApiHint::WebAudio;
            caps.supports_touch = true;
            caps.supports_dynamic_reload = false;
            caps.supports_threads = false;
            caps.is_web = true;
            break;
        case TargetOS::Unknown:
            break;
    }
    return caps;
}

std::string_view PlatformRuntime::os_name(TargetOS os) noexcept {
    switch (os) {
        case TargetOS::Linux: return "Linux";
        case TargetOS::Windows: return "Windows";
        case TargetOS::MacOS: return "macOS";
        case TargetOS::Android: return "Android";
        case TargetOS::Ios: return "iOS";
        case TargetOS::WebAssembly: return "WebAssembly";
        case TargetOS::Unknown: return "Unknown";
    }
    return "Unknown";
}

std::string_view PlatformRuntime::gfx_name(GraphicsApiHint gfx) noexcept {
    switch (gfx) {
        case GraphicsApiHint::Vulkan13: return "Vulkan 1.3";
        case GraphicsApiHint::Metal: return "Metal";
        case GraphicsApiHint::Direct3D12: return "Direct3D 12";
        case GraphicsApiHint::WebGpu: return "WebGPU";
        case GraphicsApiHint::SdlGpu: return "SDL3 GPU";
        case GraphicsApiHint::SoftwareRef: return "SoftwareRef";
    }
    return "SoftwareRef";
}

void PlatformRuntime::add_lifecycle_listener(LifecycleCallback cb) {
    (void)listeners_.subscribe(std::move(cb));
}

PlatformRuntime::ListenerToken PlatformRuntime::subscribe_lifecycle(LifecycleCallback cb) {
    return listeners_.subscribe(std::move(cb));
}

PlatformRuntime::LifecycleChannel::ScopedSubscription PlatformRuntime::subscribe_lifecycle_scoped(LifecycleCallback cb) {
    return listeners_.subscribe_scoped(std::move(cb));
}

bool PlatformRuntime::remove_lifecycle_listener(ListenerToken token) noexcept {
    return listeners_.unsubscribe(token);
}

void PlatformRuntime::clear_lifecycle_listeners() noexcept {
    listeners_.clear();
}

void PlatformRuntime::dispatch_lifecycle(AppLifecycleEvent ev) {
    last_ev_ = ev;
    if (ev == AppLifecycleEvent::Paused || ev == AppLifecycleEvent::SurfaceLost) {
        suspended_ = true;
    } else if (ev == AppLifecycleEvent::Resumed || ev == AppLifecycleEvent::SurfaceRecreated) {
        suspended_ = false;
    }
    listeners_.emit(ev);
}

} // namespace umbra::platform
