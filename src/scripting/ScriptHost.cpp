#include "umbra/scripting/ScriptHost.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include <utility>

namespace umbra::scripting {

namespace {

inline constexpr std::size_t kStateAlign = 64u;
std::atomic<std::uint64_t> g_shadow_copy_seq{1u};

[[nodiscard]] constexpr std::size_t align_up_64(std::size_t value) noexcept {
    constexpr std::size_t mask = kStateAlign - 1u;
    return (value + mask) & ~mask;
}

[[nodiscard]] std::string make_shadow_copy_path() {
    const auto pid = static_cast<std::uint64_t>(::getpid());
    const std::uint64_t seq = g_shadow_copy_seq.fetch_add(1u, std::memory_order_relaxed);
    return "/tmp/umbra_hot_" + std::to_string(pid) + "_" + std::to_string(seq) + ".so";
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
      reload_count_(other.reload_count_) {
    other.handle_ = nullptr;
    other.api_ = nullptr;
    other.state_arena_ = nullptr;
    other.state_size_ = 0u;
    other.state_capacity_ = 0u;
    other.has_write_time_ = false;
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
        reload_count_ = other.reload_count_;

        other.handle_ = nullptr;
        other.api_ = nullptr;
        other.state_arena_ = nullptr;
        other.state_size_ = 0u;
        other.state_capacity_ = 0u;
        other.has_write_time_ = false;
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
    if (api_ != nullptr && api_->on_shutdown != nullptr && state_arena_ != nullptr) {
        api_->on_shutdown(state_arena_);
    }
    if (handle_ != nullptr) {
        (void)::dlclose(handle_);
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

    std::error_code ec;
    if (!std::filesystem::exists(so_path, ec) || ec) {
        last_error_ = "Shared library not found: " + so_path;
        return false;
    }

    const auto src_mtime = std::filesystem::last_write_time(so_path, ec);
    const bool valid_mtime = !ec;

    const std::string new_shadow = make_shadow_copy_path();
    ec.clear();
    if (!std::filesystem::copy_file(
            so_path,
            new_shadow,
            std::filesystem::copy_options::overwrite_existing,
            ec) ||
        ec) {
        last_error_ = "Failed to shadow-copy module to " + new_shadow;
        cleanup_shadow_file(new_shadow);
        return false;
    }

    (void)::dlerror();
    void* new_handle = ::dlopen(new_shadow.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (new_handle == nullptr) {
        const char* err = ::dlerror();
        last_error_ = err != nullptr ? std::string(err) : "dlopen failed";
        cleanup_shadow_file(new_shadow);
        return false;
    }

    (void)::dlerror();
    void* raw_sym = ::dlsym(new_handle, kScriptEntrySymbol);
    if (raw_sym == nullptr) {
        const char* err = ::dlerror();
        last_error_ = err != nullptr ? std::string(err) : "Missing symbol umbra_get_module_api";
        (void)::dlclose(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    UmbraGetModuleApiFn get_api = nullptr;
    static_assert(sizeof(get_api) == sizeof(raw_sym));
    std::memcpy(&get_api, &raw_sym, sizeof(get_api));

    const UmbraGameModuleAPI* new_api = get_api != nullptr ? get_api() : nullptr;
    if (new_api == nullptr) {
        last_error_ = "umbra_get_module_api() returned nullptr";
        (void)::dlclose(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    if (new_api->abi_version != kScriptAbiVersion) {
        last_error_ = "ABI version mismatch: expected " + std::to_string(kScriptAbiVersion) +
                      ", got " + std::to_string(new_api->abi_version);
        (void)::dlclose(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    if (!ensure_state_arena(new_api->state_size, is_reload)) {
        last_error_ = "Failed to allocate 64B-aligned persistent state arena";
        (void)::dlclose(new_handle);
        cleanup_shadow_file(new_shadow);
        return false;
    }

    // Commit swap: close old handle and delete previous shadow copy.
    if (handle_ != nullptr) {
        (void)::dlclose(handle_);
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

bool HotReloadModule::ensure_state_arena(std::uint32_t required_size, bool preserve_existing) noexcept {
    const std::size_t req = static_cast<std::size_t>(required_size);
    if (req == 0u) {
        if (!preserve_existing) {
            free_state_arena();
        } else {
            state_size_ = 0u;
        }
        return true;
    }

    if (preserve_existing && state_arena_ != nullptr && req <= state_capacity_) {
        if (req > state_size_) {
            std::memset(state_arena_ + state_size_, 0, req - state_size_);
        }
        state_size_ = req;
        return true;
    }

    const std::size_t new_cap = align_up_64(std::max<std::size_t>(req, kStateAlign));
    auto* new_arena = static_cast<std::byte*>(std::aligned_alloc(kStateAlign, new_cap));
    if (new_arena == nullptr) {
        return false;
    }
    std::memset(new_arena, 0, new_cap);

    if (preserve_existing && state_arena_ != nullptr && state_size_ > 0u) {
        const std::size_t copy_bytes = std::min(state_size_, req);
        std::memcpy(new_arena, state_arena_, copy_bytes);
    }

    std::free(state_arena_);
    state_arena_ = new_arena;
    state_size_ = req;
    state_capacity_ = new_cap;
    return true;
}

void HotReloadModule::free_state_arena() noexcept {
    std::free(state_arena_);
    state_arena_ = nullptr;
    state_size_ = 0u;
    state_capacity_ = 0u;
}

void HotReloadModule::cleanup_shadow_file(const std::string& path) noexcept {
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
    for (const EventCallback& listener : listeners_) {
        if (listener) {
            listener(ev, host);
        }
    }
    if (module_ != nullptr && module_->is_loaded()) {
        module_->dispatch_event(ev, host);
    }
}

} // namespace umbra::scripting
