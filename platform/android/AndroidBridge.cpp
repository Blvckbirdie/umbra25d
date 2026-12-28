// Android NDK bridge: ANativeWindow + Vulkan 1.3 surface + AAudio stream + MobileTouchBridge.
#include "umbra/platform/MobileTouchBridge.hpp"

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#include <android/input.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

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
#endif

static umbra::platform::MobileTouchBridge g_android_touch_bridge{};
extern "C" void umbra_android_on_touch(int32_t id, float x, float y, int32_t phase) {
    g_android_touch_bridge.on_touch(id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
}
