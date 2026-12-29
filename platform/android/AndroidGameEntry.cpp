// Android Blood Song NativeActivity runtime: extracts bundled APK assets via AAssetManager,
// starts BloodSongAudio (real AAudio backend), initializes BloodSongRenderer + GameWorld @ 120 Hz,
// binds MobileTouchBridge -> VirtualTouchPad -> FrameInput, and manages VkAndroidSurfaceKHR lifecycle.
#include "blood_song/AudioEngine.hpp"
#include "blood_song/CanonicalData.hpp"
#include "blood_song/GameWorld.hpp"
#include "blood_song/Renderer.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/platform/MobileTouchBridge.hpp"
#include "umbra/platform/PlatformTarget.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(__ANDROID__)
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

extern "C" bool umbra_android_create_vk_surface(
    VkInstance instance,
    ANativeWindow* window,
    VkSurfaceKHR* out_surface);

namespace {

constexpr const char* kTag = "BloodSongAndroid";
constexpr const char* kExtractMarker = ".umbra_assets_v111";

struct AndroidGameRuntime {
    std::mutex mu{};
    std::string base_dir{};
    ANativeWindow* window = nullptr;
    int32_t win_w = 1920;
    int32_t win_h = 1080;
    VkInstance vk_instance = VK_NULL_HANDLE;
    VkSurfaceKHR vk_surface = VK_NULL_HANDLE;

    umbra::platform::MobileTouchBridge touch_bridge{};
    umbra::input::VirtualTouchPad touch_pad{};
    std::uint32_t prev_held_mask = 0u;

    std::unique_ptr<blood_song::GameWorld> world{};
    blood_song::BloodSongAudio audio{};
    blood_song::BloodSongRenderer renderer{};

    std::atomic<bool> running{false};
    std::atomic<bool> paused{false};
    std::atomic<int32_t> status_bits{0};
    std::thread sim_thread{};
};

AndroidGameRuntime g_game{};

void destroy_vk_surface_locked() noexcept {
    if (g_game.vk_surface != VK_NULL_HANDLE && g_game.vk_instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(g_game.vk_instance, g_game.vk_surface, nullptr);
        g_game.vk_surface = VK_NULL_HANDLE;
    }
    if (g_game.vk_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(g_game.vk_instance, nullptr);
        g_game.vk_instance = VK_NULL_HANDLE;
    }
}

void ensure_vk_surface_locked(ANativeWindow* window) noexcept {
    if (window == nullptr) {
        destroy_vk_surface_locked();
        return;
    }
    if (g_game.vk_instance == VK_NULL_HANDLE) {
        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Blood Song";
        app.applicationVersion = VK_MAKE_VERSION(1, 1, 1);
        app.pEngineName = "Umbra25D";
        app.engineVersion = VK_MAKE_VERSION(1, 1, 1);
        app.apiVersion = VK_API_VERSION_1_3;

        const char* exts[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
        VkInstanceCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ci.pApplicationInfo = &app;
        ci.enabledExtensionCount = 2u;
        ci.ppEnabledExtensionNames = exts;
        if (vkCreateInstance(&ci, nullptr, &g_game.vk_instance) != VK_SUCCESS) {
            g_game.vk_instance = VK_NULL_HANDLE;
            __android_log_print(ANDROID_LOG_WARN, kTag, "vkCreateInstance failed (device may lack Vulkan 1.3)");
            return;
        }
    }
    if (g_game.vk_surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(g_game.vk_instance, g_game.vk_surface, nullptr);
        g_game.vk_surface = VK_NULL_HANDLE;
    }
    if (umbra_android_create_vk_surface(g_game.vk_instance, window, &g_game.vk_surface)) {
        g_game.status_bits.fetch_or(1 << 3, std::memory_order_release);
        __android_log_print(ANDROID_LOG_INFO, kTag, "VkAndroidSurfaceKHR ready");
    }
}

void extract_asset_dir(AAssetManager* mgr, const char* rel_dir, const std::filesystem::path& dest_root) {
    if (mgr == nullptr || rel_dir == nullptr) return;
    AAssetDir* dir = AAssetManager_openDir(mgr, rel_dir);
    if (dir == nullptr) return;

    std::error_code ec;
    const std::filesystem::path out_dir = dest_root / rel_dir;
    std::filesystem::create_directories(out_dir, ec);

    const char* filename = nullptr;
    while ((filename = AAssetDir_getNextFileName(dir)) != nullptr) {
        const std::string rel_path = std::string(rel_dir) + "/" + filename;
        AAsset* asset = AAssetManager_open(mgr, rel_path.c_str(), AASSET_MODE_STREAMING);
        if (asset == nullptr) continue;

        const std::filesystem::path out_file = out_dir / filename;
        std::ofstream ofs(out_file, std::ios::binary | std::ios::trunc);
        if (ofs.is_open()) {
            std::array<char, 16384> buf{};
            int read_bytes = 0;
            while ((read_bytes = AAsset_read(asset, buf.data(), buf.size())) > 0) {
                ofs.write(buf.data(), static_cast<std::streamsize>(read_bytes));
            }
        }
        AAsset_close(asset);
    }
    AAssetDir_close(dir);
}

void extract_bundled_assets(ANativeActivity* activity, const std::string& base_dir) {
    if (activity == nullptr || activity->assetManager == nullptr || base_dir.empty()) {
        return;
    }
    const std::filesystem::path root{base_dir};
    const std::filesystem::path marker = root / kExtractMarker;
    if (std::filesystem::exists(marker)) {
        return;
    }
    static constexpr std::array<const char*, 6> kAssetDirs = {{
        "games/blood_song/data",
        "games/blood_song/assets",
        "assets/fonts",
        "assets/ui",
        "assets/localization",
        "shaders"
    }};
    for (const char* dir : kAssetDirs) {
        extract_asset_dir(activity->assetManager, dir, root);
    }
    std::ofstream m(marker, std::ios::trunc);
    if (m.is_open()) {
        m << "1.1.1\n";
    }
    __android_log_print(ANDROID_LOG_INFO, kTag, "APK assets extracted to %s", base_dir.c_str());
}

blood_song::FrameInput sample_touch_input(float win_w, float win_h) {
    blood_song::FrameInput out{};
    const auto& slots = g_game.touch_bridge.slots();
    std::vector<umbra::input::PointerSample> ptrs;
    ptrs.reserve(slots.size());
    const float safe_w = std::max(1.0f, win_w);
    const float safe_h = std::max(1.0f, win_h);
    const float logical_w = 1920.0f;
    const float logical_h = 1080.0f;
    for (const auto& t : slots) {
        if (!t.active) continue;
        umbra::input::PointerSample ps{};
        ps.pointer_id = static_cast<std::uint32_t>(t.pointer_id);
        ps.logical_x = (t.x / safe_w) * logical_w;
        ps.logical_y = (t.y / safe_h) * logical_h;
        ps.down = true;
        ptrs.push_back(ps);
    }
    const auto sem = g_game.touch_pad.evaluate_state_with_joystick(ptrs, g_game.prev_held_mask);
    g_game.prev_held_mask = sem.held_mask;
    out.move_x = sem.move_x;
    out.dir_up = sem.is_held(umbra::input::SemanticAction::MoveUp);
    out.dir_down = sem.is_held(umbra::input::SemanticAction::MoveDown);
    out.jump_pressed = sem.was_pressed(umbra::input::SemanticAction::Jump);
    out.jump_held = sem.is_held(umbra::input::SemanticAction::Jump);
    out.jump_released = sem.was_released(umbra::input::SemanticAction::Jump);
    out.dodge_pressed = sem.was_pressed(umbra::input::SemanticAction::Dodge);
    out.attack_pressed = sem.was_pressed(umbra::input::SemanticAction::Attack);
    out.slot1_pressed = sem.was_pressed(umbra::input::SemanticAction::Slot1);
    out.slot2_pressed = sem.was_pressed(umbra::input::SemanticAction::Slot2);
    out.slot3_pressed = sem.was_pressed(umbra::input::SemanticAction::Slot3);
    out.slot4_pressed = sem.was_pressed(umbra::input::SemanticAction::Slot4);
    out.potion_pressed = sem.was_pressed(umbra::input::SemanticAction::Potion);
    out.pause_pressed = sem.was_pressed(umbra::input::SemanticAction::Pause);
    return out;
}

void sim_thread_main() {
    auto next_tick = std::chrono::steady_clock::now();
    constexpr auto kTickDur = std::chrono::microseconds(8333); // 120 Hz fixed step
    while (g_game.running.load(std::memory_order_acquire)) {
        if (!g_game.paused.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(g_game.mu);
            if (g_game.world) {
                const blood_song::FrameInput in =
                    sample_touch_input(static_cast<float>(g_game.win_w), static_cast<float>(g_game.win_h));
                g_game.world->step(in, blood_song::kSimFixedDt);
                g_game.audio.dispatch(g_game.world->audio_events(), g_game.world->player().x, g_game.world->camera_x());
            }
        }
        next_tick += kTickDur;
        std::this_thread::sleep_until(next_tick);
        if (std::chrono::steady_clock::now() > next_tick + kTickDur * 4) {
            next_tick = std::chrono::steady_clock::now();
        }
    }
}

} // namespace

extern "C" __attribute__((visibility("default"))) void umbra_android_game_init(
    ANativeActivity* activity,
    const char* internal_data_path) {
    std::lock_guard<std::mutex> lock(g_game.mu);
    g_game.base_dir = (internal_data_path != nullptr) ? std::string(internal_data_path) : std::string{};
    extract_bundled_assets(activity, g_game.base_dir);
    g_game.touch_pad.rebuild_layout(1920.0f, 1080.0f);

    const std::string data_dir = g_game.base_dir + "/games/blood_song/data";
    const auto cat = blood_song::CanonicalCatalog::load_from_data_dir(data_dir);
    g_game.world = std::make_unique<blood_song::GameWorld>(cat);
    g_game.world->start_stage(1u);
    g_game.status_bits.fetch_or(1 << 0, std::memory_order_release);

    if (g_game.audio.init(false)) {
        g_game.status_bits.fetch_or(1 << 1, std::memory_order_release);
    }
    if (g_game.renderer.init(g_game.base_dir)) {
        g_game.status_bits.fetch_or(1 << 2, std::memory_order_release);
    }
    if (!g_game.running.exchange(true, std::memory_order_acq_rel)) {
        g_game.sim_thread = std::thread(&sim_thread_main);
    }
    __android_log_print(ANDROID_LOG_INFO, kTag, "Blood Song Android runtime started (status=0x%x)", g_game.status_bits.load());
}

extern "C" __attribute__((visibility("default"))) void umbra_android_game_lifecycle(int32_t event_code) {
    const auto ev = static_cast<umbra::platform::AppLifecycleEvent>(event_code);
    if (ev == umbra::platform::AppLifecycleEvent::Paused || ev == umbra::platform::AppLifecycleEvent::SurfaceLost) {
        g_game.paused.store(true, std::memory_order_release);
        g_game.audio.set_paused(true);
    } else if (ev == umbra::platform::AppLifecycleEvent::Resumed ||
               ev == umbra::platform::AppLifecycleEvent::SurfaceRecreated) {
        g_game.paused.store(false, std::memory_order_release);
        g_game.audio.set_paused(false);
    }
}

extern "C" __attribute__((visibility("default"))) void umbra_android_game_window_changed(
    ANativeWindow* window,
    int32_t width,
    int32_t height) {
    std::lock_guard<std::mutex> lock(g_game.mu);
    g_game.window = window;
    if (width > 0) g_game.win_w = width;
    if (height > 0) g_game.win_h = height;
    ensure_vk_surface_locked(window);
}

extern "C" __attribute__((visibility("default"))) void umbra_android_game_touch(
    int32_t pointer_id,
    float x,
    float y,
    int32_t phase) {
    g_game.touch_bridge.on_touch(pointer_id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
}

extern "C" __attribute__((visibility("default"))) void umbra_android_game_shutdown() {
    g_game.running.store(false, std::memory_order_release);
    if (g_game.sim_thread.joinable()) {
        g_game.sim_thread.join();
    }
    std::lock_guard<std::mutex> lock(g_game.mu);
    g_game.audio.stop();
    destroy_vk_surface_locked();
    g_game.world.reset();
}

extern "C" __attribute__((visibility("default"))) int32_t umbra_android_game_status() noexcept {
    return g_game.status_bits.load(std::memory_order_acquire);
}
#else
extern "C" int32_t umbra_android_game_status() noexcept {
    return 0;
}
#endif
