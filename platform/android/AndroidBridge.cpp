// Android NDK bridge: ANativeActivity_onCreate + ANativeWindow + Vulkan 1.3 + AInputQueue + MobileTouchBridge.
// Engine-only translation unit (no game headers); games plug in via weak C hooks below.
#include "umbra/platform/MobileTouchBridge.hpp"
#include "umbra/platform/PlatformTarget.hpp"

#include <atomic>
#include <thread>

#if defined(__ANDROID__)
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

extern "C" {
__attribute__((weak)) void umbra_android_game_init(ANativeActivity* activity, const char* internal_data_path);
__attribute__((weak)) void umbra_android_game_lifecycle(int32_t event_code);
__attribute__((weak)) void umbra_android_game_window_changed(ANativeWindow* window, int32_t width, int32_t height);
__attribute__((weak)) void umbra_android_game_touch(int32_t pointer_id, float x, float y, int32_t phase);
__attribute__((weak)) void umbra_android_game_shutdown();
}

namespace {

constexpr const char* kLogTag = "Umbra25D";
umbra::platform::PlatformRuntime g_android_runtime{};
std::atomic<bool> g_input_running{false};
std::atomic<AInputQueue*> g_input_queue{nullptr};
std::thread g_input_thread{};

void forward_touch_sample(int32_t pointer_id, float x, float y, int32_t phase) noexcept;

void input_thread_main() {
    ALooper* looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    AInputQueue* attached_queue = nullptr;
    while (g_input_running.load(std::memory_order_acquire)) {
        AInputQueue* desired = g_input_queue.load(std::memory_order_acquire);
        if (desired != attached_queue) {
            if (attached_queue != nullptr) {
                AInputQueue_detachLooper(attached_queue);
            }
            attached_queue = desired;
            if (attached_queue != nullptr && looper != nullptr) {
                AInputQueue_attachLooper(attached_queue, looper, 1, nullptr, nullptr);
            }
        }
        (void)ALooper_pollOnce(16, nullptr, nullptr, nullptr);
        if (attached_queue == nullptr) {
            continue;
        }
        AInputEvent* ev = nullptr;
        while (AInputQueue_getEvent(attached_queue, &ev) >= 0) {
            if (AInputQueue_preDispatchEvent(attached_queue, ev) != 0) {
                continue;
            }
            int32_t handled = 0;
            if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
                const int32_t action = AMotionEvent_getAction(ev);
                const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
                const size_t ptr_idx = static_cast<size_t>(
                    (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
                const size_t count = AMotionEvent_getPointerCount(ev);
                if (masked == AMOTION_EVENT_ACTION_MOVE) {
                    for (size_t i = 0u; i < count; ++i) {
                        forward_touch_sample(
                            AMotionEvent_getPointerId(ev, i),
                            AMotionEvent_getX(ev, i),
                            AMotionEvent_getY(ev, i),
                            static_cast<int32_t>(umbra::platform::TouchEventPhase::Moved));
                    }
                    handled = 1;
                } else if (masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                    if (ptr_idx < count) {
                        forward_touch_sample(
                            AMotionEvent_getPointerId(ev, ptr_idx),
                            AMotionEvent_getX(ev, ptr_idx),
                            AMotionEvent_getY(ev, ptr_idx),
                            static_cast<int32_t>(umbra::platform::TouchEventPhase::Began));
                        handled = 1;
                    }
                } else if (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_POINTER_UP ||
                           masked == AMOTION_EVENT_ACTION_CANCEL) {
                    const auto ph = (masked == AMOTION_EVENT_ACTION_CANCEL)
                        ? static_cast<int32_t>(umbra::platform::TouchEventPhase::Cancelled)
                        : static_cast<int32_t>(umbra::platform::TouchEventPhase::Ended);
                    if (ptr_idx < count) {
                        forward_touch_sample(
                            AMotionEvent_getPointerId(ev, ptr_idx),
                            AMotionEvent_getX(ev, ptr_idx),
                            AMotionEvent_getY(ev, ptr_idx),
                            ph);
                        handled = 1;
                    }
                }
            }
            AInputQueue_finishEvent(attached_queue, ev, handled);
        }
    }
    if (attached_queue != nullptr) {
        AInputQueue_detachLooper(attached_queue);
    }
}

void dispatch_ev(umbra::platform::AppLifecycleEvent ev) {
    g_android_runtime.dispatch_lifecycle(ev);
    if (umbra_android_game_lifecycle != nullptr) {
        umbra_android_game_lifecycle(static_cast<int32_t>(ev));
    }
}

void on_start(ANativeActivity*) {
    dispatch_ev(umbra::platform::AppLifecycleEvent::Started);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onStart");
}

void on_resume(ANativeActivity*) {
    dispatch_ev(umbra::platform::AppLifecycleEvent::Resumed);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onResume");
}

void on_pause(ANativeActivity*) {
    dispatch_ev(umbra::platform::AppLifecycleEvent::Paused);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onPause");
}

void on_low_memory(ANativeActivity*) {
    dispatch_ev(umbra::platform::AppLifecycleEvent::LowMemory);
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "onLowMemory");
}

void on_destroy(ANativeActivity*) {
    g_input_running.store(false, std::memory_order_release);
    if (g_input_thread.joinable()) {
        g_input_thread.join();
    }
    if (umbra_android_game_shutdown != nullptr) {
        umbra_android_game_shutdown();
    }
    dispatch_ev(umbra::platform::AppLifecycleEvent::Terminating);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onDestroy");
}

void on_native_window_created(ANativeActivity*, ANativeWindow* window) {
    int32_t w = 0;
    int32_t h = 0;
    if (window != nullptr) {
        w = ANativeWindow_getWidth(window);
        h = ANativeWindow_getHeight(window);
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "onNativeWindowCreated %dx%d", w, h);
    }
    dispatch_ev(umbra::platform::AppLifecycleEvent::SurfaceRecreated);
    if (umbra_android_game_window_changed != nullptr) {
        umbra_android_game_window_changed(window, w, h);
    }
}

void on_native_window_destroyed(ANativeActivity*, ANativeWindow*) {
    if (umbra_android_game_window_changed != nullptr) {
        umbra_android_game_window_changed(nullptr, 0, 0);
    }
    dispatch_ev(umbra::platform::AppLifecycleEvent::SurfaceLost);
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "onNativeWindowDestroyed");
}

void on_input_queue_created(ANativeActivity*, AInputQueue* queue) {
    g_input_queue.store(queue, std::memory_order_release);
}

void on_input_queue_destroyed(ANativeActivity*, AInputQueue*) {
    g_input_queue.store(nullptr, std::memory_order_release);
}

} // namespace

extern "C" __attribute__((visibility("default"))) bool umbra_android_create_vk_surface(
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
    activity->callbacks->onInputQueueCreated = on_input_queue_created;
    activity->callbacks->onInputQueueDestroyed = on_input_queue_destroyed;

    if (!g_input_running.exchange(true, std::memory_order_acq_rel)) {
        g_input_thread = std::thread(&input_thread_main);
    }
    if (umbra_android_game_init != nullptr) {
        umbra_android_game_init(activity, activity->internalDataPath);
    }
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "Umbra25D NativeActivity initialized (Vulkan 1.3 + AAudio + AInputQueue)");
}
#endif

static umbra::platform::MobileTouchBridge g_android_touch_bridge{};

#if defined(__ANDROID__)
namespace {
void forward_touch_sample(int32_t pointer_id, float x, float y, int32_t phase) noexcept {
    g_android_touch_bridge.on_touch(pointer_id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
    if (umbra_android_game_touch != nullptr) {
        umbra_android_game_touch(pointer_id, x, y, phase);
    }
}
} // namespace
#endif

extern "C" __attribute__((visibility("default"))) void umbra_android_on_touch(
    int32_t id,
    float x,
    float y,
    int32_t phase) {
    g_android_touch_bridge.on_touch(id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
#if defined(__ANDROID__)
    if (umbra_android_game_touch != nullptr) {
        umbra_android_game_touch(id, x, y, phase);
    }
#endif
}
