#pragma once

#include "umbra/core/EventChannel.hpp"

#include <cstdint>
#include <functional>
#include <string_view>

namespace umbra::platform {

enum class TargetOS : uint8_t {
    Linux = 0,
    Windows = 1,
    MacOS = 2,
    Android = 3,
    Ios = 4,
    WebAssembly = 5,
    Unknown = 6
};

enum class GraphicsApiHint : uint8_t {
    Vulkan13 = 0,
    Metal = 1,
    Direct3D12 = 2,
    WebGpu = 3,
    SdlGpu = 4,
    SoftwareRef = 5
};

enum class AudioApiHint : uint8_t {
    Alsa = 0,
    WinMM = 1,
    CoreAudio = 2,
    AAudio = 3,
    WebAudio = 4,
    NullCapture = 5
};

enum class AppLifecycleEvent : uint8_t {
    Started = 0,
    Resumed = 1,
    Paused = 2,
    LowMemory = 3,
    SurfaceLost = 4,
    SurfaceRecreated = 5,
    Terminating = 6
};

struct SafeAreaInsets {
    float top_px = 0.0f;
    float bottom_px = 0.0f;
    float left_px = 0.0f;
    float right_px = 0.0f;
    float dpr = 1.0f;

    [[nodiscard]] float usable_width(float total_px) const noexcept;
    [[nodiscard]] float usable_height(float total_px) const noexcept;
};

struct PlatformCapabilities {
    TargetOS os = TargetOS::Unknown;
    GraphicsApiHint primary_gfx = GraphicsApiHint::SoftwareRef;
    AudioApiHint primary_audio = AudioApiHint::NullCapture;
    bool supports_vulkan = false;
    bool supports_metal = false;
    bool supports_sdl_gpu = false;
    bool supports_touch = false;
    bool supports_dynamic_reload = false;
    bool supports_threads = true;
    bool is_mobile = false;
    bool is_web = false;
};

/// Abstração unificada de plataforma alvo (Desktop, Android, iOS/Metal, WebAssembly)
/// com detecção em tempo de compilação, safe-area mobile e despacho de ciclo de vida.
class PlatformRuntime {
public:
    using LifecycleCallback = std::function<void(AppLifecycleEvent)>;
    using LifecycleChannel = umbra::core::EventChannel<AppLifecycleEvent>;
    using ListenerToken = LifecycleChannel::Token;

    [[nodiscard]] static constexpr TargetOS current_os() noexcept {
#if defined(__EMSCRIPTEN__)
        return TargetOS::WebAssembly;
#elif defined(__ANDROID__)
        return TargetOS::Android;
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
        return TargetOS::Ios;
#else
        return TargetOS::MacOS;
#endif
#elif defined(_WIN32)
        return TargetOS::Windows;
#elif defined(__linux__)
        return TargetOS::Linux;
#else
        return TargetOS::Unknown;
#endif
    }

    [[nodiscard]] static PlatformCapabilities query_capabilities() noexcept;
    [[nodiscard]] static std::string_view os_name(TargetOS os) noexcept;
    [[nodiscard]] static std::string_view gfx_name(GraphicsApiHint gfx) noexcept;

    void set_safe_area(SafeAreaInsets insets) noexcept { safe_area_ = insets; }
    [[nodiscard]] SafeAreaInsets safe_area() const noexcept { return safe_area_; }

    void add_lifecycle_listener(LifecycleCallback cb);
    ListenerToken subscribe_lifecycle(LifecycleCallback cb);
    [[nodiscard]] LifecycleChannel::ScopedSubscription subscribe_lifecycle_scoped(LifecycleCallback cb);
    bool remove_lifecycle_listener(ListenerToken token) noexcept;
    void clear_lifecycle_listeners() noexcept;
    [[nodiscard]] std::size_t lifecycle_listener_count() const noexcept { return listeners_.subscriber_count(); }

    void dispatch_lifecycle(AppLifecycleEvent ev);
    [[nodiscard]] AppLifecycleEvent last_lifecycle_event() const noexcept { return last_ev_; }
    [[nodiscard]] bool is_suspended() const noexcept { return suspended_; }

private:
    SafeAreaInsets safe_area_{};
    AppLifecycleEvent last_ev_ = AppLifecycleEvent::Started;
    bool suspended_ = false;
    LifecycleChannel listeners_{};
};

} // namespace umbra::platform
