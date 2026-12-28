#pragma once

#include "umbra/scripting/ScriptHost.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace umbra::scripting {

/// Runtime de script determinístico e embutido (zero dependências externas) para lógica de
/// salas, chefões, diálogos e triggers sem recompilar a engine C++.
/// Suporta:
///  - `.uscript` embutido (sempre disponível)
///  - `.lua` real via **Lua 5.4** quando compilado com `UMBRA_HAS_LUA=1` (sandbox seguro:
///    base/table/string/math, sem os/io/debug/package, com hook de limite de instruções e
///    rollback atômico em erro de sintaxe durante hot-reload).
class UmbraScriptVm {
public:
    static constexpr uint32_t kDefaultStepBudget = 512u;

    UmbraScriptVm() = default;
    ~UmbraScriptVm();

    UmbraScriptVm(const UmbraScriptVm&) = delete;
    UmbraScriptVm& operator=(const UmbraScriptVm&) = delete;
    UmbraScriptVm(UmbraScriptVm&& other) noexcept;
    UmbraScriptVm& operator=(UmbraScriptVm&& other) noexcept;

    [[nodiscard]] std::expected<void, std::string> load_source(std::string_view source);
    [[nodiscard]] std::expected<void, std::string> load_lua_source(std::string_view lua_source);
    [[nodiscard]] std::expected<void, std::string> load_file(const std::string& path);
    [[nodiscard]] bool poll_hot_reload();

    void dispatch_event(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host);

    void set_var(const std::string& name, double value);
    [[nodiscard]] double get_var(const std::string& name, double fallback = 0.0) const noexcept;
    void set_step_budget(uint32_t max_steps) noexcept { step_budget_ = max_steps; }
    [[nodiscard]] uint32_t reload_count() const noexcept { return reload_count_; }
    [[nodiscard]] std::size_t handler_count() const noexcept { return is_lua_mode_ ? lua_handler_count_ : handlers_.size(); }
    [[nodiscard]] bool is_lua_mode() const noexcept { return is_lua_mode_; }
    [[nodiscard]] bool last_budget_exceeded() const noexcept { return budget_exceeded_; }
    [[nodiscard]] std::string_view last_error() const noexcept { return last_error_; }

    [[nodiscard]] static constexpr bool has_lua_backend() noexcept {
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
        return true;
#else
        return false;
#endif
    }

private:
    struct Handler {
        std::string event_name{};
        std::vector<std::string> lines{};
    };

    void close_lua_state() noexcept;
    [[nodiscard]] static std::string event_kind_to_name(UmbraScriptEventKind kind);
    void execute_lines(
        const std::vector<std::string>& lines,
        const UmbraScriptHostServices& host);

    std::vector<Handler> handlers_{};
    std::unordered_map<std::string, double> vars_{};
    std::string source_path_{};
    std::string last_error_{};
    std::filesystem::file_time_type last_mtime_{};
    bool has_mtime_ = false;
    uint32_t step_budget_ = kDefaultStepBudget;
    uint32_t reload_count_ = 0u;
    bool budget_exceeded_ = false;

    bool is_lua_mode_ = false;
    std::size_t lua_handler_count_ = 0u;
    void* lua_state_ = nullptr; // lua_State* quando UMBRA_HAS_LUA=1
};

} // namespace umbra::scripting
