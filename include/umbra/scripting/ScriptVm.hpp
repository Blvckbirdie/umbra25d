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
/// Sintaxe `.uscript`:
///   on on_enter_room
///     set kills = 0
///     banner "Nave Gótica"
///   end
///   on on_enemy_defeated
///     add kills 1
///     sparks 1.0 0.5 16
///     if kills >= 3
///       unlock 2
///       sfx 4 0.0 0.0
///       banner "Portal Aberto"
///     end
///   end
/// Quando compilado com UMBRA_HAS_LUA=1, expõe também gancho para scripts Lua 5.4.
class UmbraScriptVm {
public:
    static constexpr uint32_t kDefaultStepBudget = 512u;

    [[nodiscard]] std::expected<void, std::string> load_source(std::string_view source);
    [[nodiscard]] std::expected<void, std::string> load_file(const std::string& path);
    [[nodiscard]] bool poll_hot_reload();

    void dispatch_event(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host);

    void set_var(const std::string& name, double value);
    [[nodiscard]] double get_var(const std::string& name, double fallback = 0.0) const noexcept;
    void set_step_budget(uint32_t max_steps) noexcept { step_budget_ = max_steps; }
    [[nodiscard]] uint32_t reload_count() const noexcept { return reload_count_; }
    [[nodiscard]] std::size_t handler_count() const noexcept { return handlers_.size(); }
    [[nodiscard]] bool last_budget_exceeded() const noexcept { return budget_exceeded_; }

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

    [[nodiscard]] static std::string event_kind_to_name(UmbraScriptEventKind kind);
    void execute_lines(
        const std::vector<std::string>& lines,
        const UmbraScriptHostServices& host);

    std::vector<Handler> handlers_{};
    std::unordered_map<std::string, double> vars_{};
    std::string source_path_{};
    std::filesystem::file_time_type last_mtime_{};
    bool has_mtime_ = false;
    uint32_t step_budget_ = kDefaultStepBudget;
    uint32_t reload_count_ = 0u;
    bool budget_exceeded_ = false;
};

} // namespace umbra::scripting
