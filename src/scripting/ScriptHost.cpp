#include "umbra/scripting/ScriptHost.hpp"

#include "umbra/mem/Allocators.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace umbra::scripting {

namespace {

inline constexpr std::size_t kStateAlign = umbra::mem::kCacheLineSize;
std::atomic<std::uint64_t> g_shadow_copy_seq{1u};

[[nodiscard]] std::uint64_t current_process_id() noexcept {
#if defined(_WIN32)
    return static_cast<std::uint64_t>(::GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(::getpid());
#endif
}

[[nodiscard]] std::filesystem::path make_shadow_copy_path(const std::string& source_path) {
    std::error_code ec;
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path(ec);
    if (ec || temp_dir.empty()) {
        temp_dir = std::filesystem::path(".");
    }

    std::filesystem::path ext = std::filesystem::path(source_path).extension();
    if (ext.empty()) {
#if defined(_WIN32)
        ext = ".dll";
#else
        ext = ".so";
#endif
    }

    const std::uint64_t pid = current_process_id();
    const std::uint64_t seq = g_shadow_copy_seq.fetch_add(1u, std::memory_order_relaxed);
    std::filesystem::path filename("umbra_hot_" + std::to_string(pid) + "_" + std::to_string(seq));
    filename += ext;
    return temp_dir / filename;
}

[[nodiscard]] void* open_dynamic_library(const std::filesystem::path& path, std::string& out_error) {
#if defined(_WIN32)
    HMODULE mod = ::LoadLibraryW(path.c_str());
    if (mod == nullptr) {
        out_error = "LoadLibraryW failed (Win32 error " + std::to_string(::GetLastError()) + ")";
        return nullptr;
    }
    return static_cast<void*>(mod);
#else
    (void)::dlerror();
    void* mod = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (mod == nullptr) {
        const char* err = ::dlerror();
        out_error = err != nullptr ? std::string(err) : "dlopen failed";
    }
    return mod;
#endif
}

[[nodiscard]] UmbraGetModuleApiFn resolve_entry_symbol(void* handle, std::string& out_error) {
#if defined(_WIN32)
    FARPROC raw_sym = ::GetProcAddress(static_cast<HMODULE>(handle), kScriptEntrySymbol);
    if (raw_sym == nullptr) {
        out_error = "Missing symbol umbra_get_module_api (Win32 error " +
                    std::to_string(::GetLastError()) + ")";
        return nullptr;
    }
    UmbraGetModuleApiFn get_api = nullptr;
    static_assert(sizeof(get_api) == sizeof(raw_sym));
    std::memcpy(&get_api, &raw_sym, sizeof(get_api));
    return get_api;
#else
    (void)::dlerror();
    void* raw_sym = ::dlsym(handle, kScriptEntrySymbol);
    if (raw_sym == nullptr) {
        const char* err = ::dlerror();
        out_error = err != nullptr ? std::string(err) : "Missing symbol umbra_get_module_api";
        return nullptr;
    }
    UmbraGetModuleApiFn get_api = nullptr;
    static_assert(sizeof(get_api) == sizeof(raw_sym));
    std::memcpy(&get_api, &raw_sym, sizeof(get_api));
    return get_api;
#endif
}

void close_dynamic_library(void* handle) noexcept {
    if (handle == nullptr) {
        return;
    }
#if defined(_WIN32)
    (void)::FreeLibrary(static_cast<HMODULE>(handle));
#else
    (void)::dlclose(handle);
#endif
}

} // namespace

HotReloadModule::~HotReloadModule() {
    unload();
}

HotReloadModule::HotReloadModule(HotReloadModule&& other) noexcept
    : handle_(other.handle_),
      api_(other.api_),
      state_arena_(other.state_arena_),
      state_size_(other.state_size_),
      state_capacity_(other.state_capacity_),
      source_path_(std::move(other.source_path_)),
      shadow_path_(std::move(other.shadow_path_)),
      module_name_(std::move(other.module_name_)),
      last_error_(std::move(other.last_error_)),
      last_write_time_(other.last_write_time_),
      has_write_time_(other.has_write_time_),
      initialized_(other.initialized_),
      reload_count_(other.reload_count_) {
    other.handle_ = nullptr;
    other.api_ = nullptr;
    other.state_arena_ = nullptr;
    other.state_size_ = 0u;
    other.state_capacity_ = 0u;
    other.has_write_time_ = false;
    other.initialized_ = false;
    other.reload_count_ = 0u;
}

HotReloadModule& HotReloadModule::operator=(HotReloadModule&& other) noexcept {
    if (this != &other) {
        unload();
        handle_ = other.handle_;
        api_ = other.api_;
        state_arena_ = other.state_arena_;
        state_size_ = other.state_size_;
        state_capacity_ = other.state_capacity_;
        source_path_ = std::move(other.source_path_);
        shadow_path_ = std::move(other.shadow_path_);
        module_name_ = std::move(other.module_name_);
        last_error_ = std::move(other.last_error_);
        last_write_time_ = other.last_write_time_;
        has_write_time_ = other.has_write_time_;
        initialized_ = other.initialized_;
        reload_count_ = other.reload_count_;

        other.handle_ = nullptr;
        other.api_ = nullptr;
        other.state_arena_ = nullptr;
        other.state_size_ = 0u;
        other.state_capacity_ = 0u;
        other.has_write_time_ = false;
        other.initialized_ = false;
        other.reload_count_ = 0u;
    }
    return *this;
}

bool HotReloadModule::load(const std::string& so_path, const UmbraScriptHostServices& host) {
    if (is_loaded()) {
        if (so_path == source_path_) {
            return load_internal(so_path, host, true);
        }
        unload();
    }
    return load_internal(so_path, host, false);
}

bool HotReloadModule::poll_reload(const UmbraScriptHostServices& host) {
    if (!is_loaded() || source_path_.empty()) {
        return false;
    }

    std::error_code ec;
    const auto current_mtime = std::filesystem::last_write_time(source_path_, ec);
    if (ec) {
        return false;
    }

    if (has_write_time_ && current_mtime == last_write_time_) {
        return false;
    }

    return load_internal(source_path_, host, true);
}

bool HotReloadModule::force_reload(const UmbraScriptHostServices& host) {
    if (!is_loaded() || source_path_.empty()) {
        last_error_ = "Cannot force_reload: no module is currently loaded";
        return false;
    }
    return load_internal(source_path_, host, true);
}

void HotReloadModule::dispatch_event(
    const UmbraScriptEvent& ev,
    const UmbraScriptHostServices& host) {
    if (is_loaded() && api_->on_event != nullptr) {
        api_->on_event(state_arena_, &ev, &host);
    }
}

void HotReloadModule::unload() {
    if (initialized_ && api_ != nullptr && api_->on_shutdown != nullptr) {
        api_->on_shutdown(state_arena_);
    }
    initialized_ = false;
    if (handle_ != nullptr) {
        close_dynamic_library(handle_);
        handle_ = nullptr;
    }
    api_ = nullptr;

    cleanup_shadow_file(shadow_path_);
    shadow_path_.clear();
    source_path_.clear();
    module_name_.clear();
    has_write_time_ = false;
    reload_count_ = 0u;
    free_state_arena();
}

bool HotReloadModule::load_internal(
    const std::string& so_path,
    const UmbraScriptHostServices& host,
    bool is_reload) {
    last_error_.clear();

    const std::filesystem::path src_fs_path(so_path);
    std::error_code ec;
    if (!std::filesystem::exists(src_fs_path, ec) || ec) {
        last_error_ = "Shared library not found: " + so_path;
        return false;
    }

    const auto src_mtime = std::filesystem::last_write_time(src_fs_path, ec);
    const bool valid_mtime = !ec;

    const std::filesystem::path new_shadow = make_shadow_copy_path(so_path);
    ec.clear();
    if (!std::filesystem::copy_file(
            src_fs_path,
            new_shadow,
            std::filesystem::copy_options::overwrite_existing,
            ec) ||
        ec) {
        last_error_ = "Failed to shadow-copy module (" + ec.message() + ")";
        cleanup_shadow_file(new_shadow);
        return false;
    }

    void* new_handle = open_dynamic_library(new_shadow, last_error_);
    if (new_handle == nullptr) {
        cleanup_shadow_file(new_shadow);
        return false;
    }

    const UmbraGetModuleApiFn get_api = resolve_entry_symbol(new_handle, last_error_);
    if (get_api == nullptr) {
        close_dynamic_library(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    const UmbraGameModuleAPI* new_api = get_api();
    if (new_api == nullptr) {
        last_error_ = "umbra_get_module_api() returned nullptr";
        close_dynamic_library(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    if (new_api->abi_version != kScriptAbiVersion) {
        last_error_ = "ABI version mismatch: expected " + std::to_string(kScriptAbiVersion) +
                      ", got " + std::to_string(new_api->abi_version);
        close_dynamic_library(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    // Stage arena allocation before shutting down the previous module so failures leave it untouched.
    const std::size_t req = static_cast<std::size_t>(new_api->state_size);
    std::byte* staged_arena = nullptr;
    std::size_t staged_capacity = 0u;
    bool need_swap_arena = false;
    if (req > 0u) {
        const bool can_reuse = is_reload && state_arena_ != nullptr && req <= state_capacity_;
        if (!can_reuse) {
            staged_capacity = umbra::mem::align_up(std::max<std::size_t>(req, kStateAlign), kStateAlign);
            staged_arena = static_cast<std::byte*>(umbra::mem::aligned_alloc_bytes(kStateAlign, staged_capacity));
            if (staged_arena == nullptr) {
                last_error_ = "Failed to allocate 64B-aligned persistent state arena";
                close_dynamic_library(new_handle);
                cleanup_shadow_file(new_shadow);
                return false;
            }
            std::memset(staged_arena, 0, staged_capacity);
            need_swap_arena = true;
        }
    }

    // Commit swap: invoke old module's on_shutdown (even when state_size == 0) before closing library.
    if (initialized_ && api_ != nullptr && api_->on_shutdown != nullptr) {
        api_->on_shutdown(state_arena_);
    }
    initialized_ = false;

    if (req == 0u) {
        if (!is_reload) {
            free_state_arena();
        } else {
            state_size_ = 0u;
        }
    } else if (need_swap_arena) {
        if (is_reload && state_arena_ != nullptr && state_size_ > 0u) {
            const std::size_t copy_bytes = std::min(state_size_, req);
            std::memcpy(staged_arena, state_arena_, copy_bytes);
        }
        umbra::mem::aligned_free_bytes(state_arena_);
        state_arena_ = staged_arena;
        state_size_ = req;
        state_capacity_ = staged_capacity;
    } else {
        if (req > state_size_) {
            std::memset(state_arena_ + state_size_, 0, req - state_size_);
        }
        state_size_ = req;
    }

    // Close old handle BEFORE deleting previous shadow copy (required on Windows).
    if (handle_ != nullptr) {
        close_dynamic_library(handle_);
    }
    cleanup_shadow_file(shadow_path_);

    handle_ = new_handle;
    api_ = new_api;
    source_path_ = so_path;
    shadow_path_ = new_shadow;
    module_name_ = new_api->module_name != nullptr ? std::string(new_api->module_name) : std::string{};
    if (valid_mtime) {
        last_write_time_ = src_mtime;
        has_write_time_ = true;
    }

    initialized_ = true;
    if (is_reload) {
        ++reload_count_;
        if (api_->on_reload != nullptr) {
            api_->on_reload(state_arena_, &host);
        }
    } else {
        reload_count_ = 0u;
        if (api_->on_init != nullptr) {
            api_->on_init(state_arena_, &host);
        }
    }

    return true;
}

void HotReloadModule::free_state_arena() noexcept {
    umbra::mem::aligned_free_bytes(state_arena_);
    state_arena_ = nullptr;
    state_size_ = 0u;
    state_capacity_ = 0u;
}

void HotReloadModule::cleanup_shadow_file(const std::filesystem::path& path) noexcept {
    if (path.empty()) {
        return;
    }
    std::error_code ec;
    (void)std::filesystem::remove(path, ec);
}

void RoomScriptEngine::add_listener(EventCallback callback) {
    if (callback) {
        listeners_.push_back(std::move(callback));
    }
}

bool RoomScriptEngine::schedule_after_ticks(std::uint32_t delay_ticks, UmbraScriptEvent ev) noexcept {
    if (scheduled_count_ >= kMaxScheduledEvents) {
        return false;
    }
    scheduled_[scheduled_count_] = ScheduledTrigger{delay_ticks, ev};
    ++scheduled_count_;
    return true;
}

void RoomScriptEngine::tick(const UmbraScriptHostServices& host) {
    std::array<UmbraScriptEvent, kMaxScheduledEvents> due_events{};
    std::size_t due_count = 0u;

    std::size_t write_idx = 0u;
    for (std::size_t i = 0u; i < scheduled_count_; ++i) {
        ScheduledTrigger& trig = scheduled_[i];
        if (trig.remaining_ticks > 0u) {
            --trig.remaining_ticks;
        }
        if (trig.remaining_ticks == 0u) {
            due_events[due_count++] = trig.event;
        } else {
            if (write_idx != i) {
                scheduled_[write_idx] = trig;
            }
            ++write_idx;
        }
    }
    scheduled_count_ = write_idx;

    for (std::size_t i = 0u; i < due_count; ++i) {
        emit(due_events[i], host);
    }
}

void RoomScriptEngine::emit(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host) {
    if (!listeners_.empty()) {
        const std::vector<EventCallback> listeners_snapshot = listeners_;
        for (const EventCallback& listener : listeners_snapshot) {
            if (listener) {
                listener(ev, host);
            }
        }
    }
    if (module_ != nullptr && module_->is_loaded()) {
        module_->dispatch_event(ev, host);
    }
}

} // namespace umbra::scripting
