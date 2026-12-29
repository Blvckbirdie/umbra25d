// Android NDK bridge: ANativeActivity_onCreate + ANativeWindow + Vulkan 1.3 + AAudio + MobileTouchBridge.
#include "umbra/platform/MobileTouchBridge.hpp"
#include "umbra/platform/PlatformTarget.hpp"

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#include <android/input.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

namespace {

constexpr const char* kLogTag = "Umbra25D";
umbra::platform::PlatformRuntime g_android_runtime{};

void on_start(ANativeActivity*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Started);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onStart");
}

void on_resume(ANativeActivity*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Resumed);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onResume");
}

void on_pause(ANativeActivity*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Paused);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onPause");
}

void on_low_memory(ANativeActivity*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::LowMemory);
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "onLowMemory");
}

void on_destroy(ANativeActivity*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Terminating);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onDestroy");
}

void on_native_window_created(ANativeActivity*, ANativeWindow* window) {
    if (window != nullptr) {
        const int32_t w = ANativeWindow_getWidth(window);
        const int32_t h = ANativeWindow_getHeight(window);
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "onNativeWindowCreated %dx%d", w, h);
    }
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::SurfaceRecreated);
}

void on_native_window_destroyed(ANativeActivity*, ANativeWindow*) {
    g_android_runtime.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::SurfaceLost);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onNativeWindowDestroyed");
}

} // namespace

extern "C" bool umbra_android_create_vk_surface(
    VkInstance instance,
    ANativeWindow* window,
    VkSurfaceKHR* out_surface) {
    if (!instance || !window || !out_surface) return false;
    VkAndroidSurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    info.window = window;
    return vkCreateAndroidSurfaceKHR(instance, &info, nullptr, out_surface) == VK_SUCCESS;
}

extern "C" __attribute__((visibility("default"))) void ANativeActivity_onCreate(
    ANativeActivity* activity,
    void* /*saved_state*/,
    size_t /*saved_state_size*/) {
    if (activity == nullptr || activity->callbacks == nullptr) return;
    activity->callbacks->onStart = on_start;
    activity->callbacks->onResume = on_resume;
    activity->callbacks->onPause = on_pause;
    activity->callbacks->onLowMemory = on_low_memory;
    activity->callbacks->onDestroy = on_destroy;
    activity->callbacks->onNativeWindowCreated = on_native_window_created;
    activity->callbacks->onNativeWindowDestroyed = on_native_window_destroyed;
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "Umbra25D NativeActivity initialized (Vulkan 1.3 arm64-v8a)");
}
#endif

static umbra::platform::MobileTouchBridge g_android_touch_bridge{};
extern "C" __attribute__((visibility("default"))) void umbra_android_on_touch(
    int32_t id,
    float x,
    float y,
    int32_t phase) {
    g_android_touch_bridge.on_touch(id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
}
