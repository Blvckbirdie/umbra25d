#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if !defined(UMBRA_MODULE_EXPORT)
#if defined(_WIN32)
#define UMBRA_MODULE_EXPORT __declspec(dllexport)
#else
#define UMBRA_MODULE_EXPORT __attribute__((visibility("default")))
#endif
#endif

namespace umbra::scripting {

inline constexpr std::uint32_t kScriptAbiVersion = 1u;
inline constexpr const char* kScriptEntrySymbol = "umbra_get_module_api";

enum class UmbraScriptEventKind : std::uint32_t {
    OnEnterRoom = 0u,
    OnEnemyDefeated = 1u,
    OnPerfectDodge = 2u,
    OnBossPhase = 3u,
    OnCheckpoint = 4u,
    OnTick = 5u
};

struct UmbraScriptEvent {
    UmbraScriptEventKind kind = UmbraScriptEventKind::OnTick;
    std::uint32_t room_id = 0u;
    std::uint32_t param_u32 = 0u;
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float value_f32 = 0.0f;
};

struct UmbraScriptHostServices {
    void* user_data = nullptr;
    void (*log_msg)(void*, const char*) = nullptr;
    void (*emit_sparks)(void*, float x, float y, std::uint32_t count) = nullptr;
    void (*play_sfx)(void*, std::uint16_t clip_id, float x, float y) = nullptr;
    void (*show_banner)(void*, const char* text) = nullptr;
    void (*unlock_room_portal)(void*, std::uint32_t room_id) = nullptr;
};

struct UmbraGameModuleAPI {
    std::uint32_t abi_version = 0u;
    const char* module_name = nullptr;
    std::uint32_t state_size = 0u;
    void (*on_init)(void* state, const UmbraScriptHostServices* host) = nullptr;
    void (*on_reload)(void* state, const UmbraScriptHostServices* host) = nullptr;
    void (*on_event)(void* state, const UmbraScriptEvent* ev, const UmbraScriptHostServices* host) = nullptr;
    void (*on_shutdown)(void* state) = nullptr;
};

using UmbraGetModuleApiFn = const UmbraGameModuleAPI* (*)();

class HotReloadModule {
public:
    HotReloadModule() noexcept = default;
    ~HotReloadModule();

    HotReloadModule(const HotReloadModule&) = delete;
    HotReloadModule& operator=(const HotReloadModule&) = delete;
    HotReloadModule(HotReloadModule&& other) noexcept;
    HotReloadModule& operator=(HotReloadModule&& other) noexcept;

    [[nodiscard]] bool load(const std::string& so_path, const UmbraScriptHostServices& host);
    [[nodiscard]] bool poll_reload(const UmbraScriptHostServices& host);
    [[nodiscard]] bool force_reload(const UmbraScriptHostServices& host);
    void dispatch_event(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host);
    void unload();

    [[nodiscard]] bool is_loaded() const noexcept { return handle_ != nullptr && api_ != nullptr; }
    [[nodiscard]] std::uint32_t reload_count() const noexcept { return reload_count_; }
    [[nodiscard]] std::string_view module_name() const noexcept { return module_name_; }
    [[nodiscard]] std::string_view last_error() const noexcept { return last_error_; }
    [[nodiscard]] std::span<const std::byte> persistent_state() const noexcept {
        if (state_arena_ == nullptr || state_size_ == 0u) {
            return {};
        }
        return {state_arena_, state_size_};
    }

private:
    [[nodiscard]] bool load_internal(
        const std::string& so_path,
        const UmbraScriptHostServices& host,
        bool is_reload);
    [[nodiscard]] bool ensure_state_arena(std::uint32_t required_size, bool preserve_existing) noexcept;
    void free_state_arena() noexcept;
    void cleanup_shadow_file(const std::string& path) noexcept;

    void* handle_ = nullptr;
    const UmbraGameModuleAPI* api_ = nullptr;
    std::byte* state_arena_ = nullptr;
    std::size_t state_size_ = 0u;
    std::size_t state_capacity_ = 0u;

    std::string source_path_;
    std::string shadow_path_;
    std::string module_name_;
    std::string last_error_;
    std::filesystem::file_time_type last_write_time_{};
    bool has_write_time_ = false;
    std::uint32_t reload_count_ = 0u;
};

class RoomScriptEngine {
public:
    static constexpr std::size_t kMaxScheduledEvents = 128u;
    using EventCallback = std::function<void(const UmbraScriptEvent&, const UmbraScriptHostServices&)>;

    void attach_module(HotReloadModule* module) noexcept { module_ = module; }
    [[nodiscard]] HotReloadModule* attached_module() const noexcept { return module_; }

    void add_listener(EventCallback callback);
    void clear_listeners() noexcept { listeners_.clear(); }

    [[nodiscard]] bool schedule_after_ticks(std::uint32_t delay_ticks, UmbraScriptEvent ev) noexcept;
    void clear_scheduled() noexcept { scheduled_count_ = 0u; }
    [[nodiscard]] std::size_t pending_count() const noexcept { return scheduled_count_; }

    void tick(const UmbraScriptHostServices& host);
    void emit(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host);

private:
    struct ScheduledTrigger {
        std::uint32_t remaining_ticks = 0u;
        UmbraScriptEvent event{};
    };

    HotReloadModule* module_ = nullptr;
    std::vector<EventCallback> listeners_;
    std::array<ScheduledTrigger, kMaxScheduledEvents> scheduled_{};
    std::size_t scheduled_count_ = 0u;
};

} // namespace umbra::scripting
