#include "umbra/scripting/ScriptVm.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}
#endif

namespace umbra::scripting {
namespace {

[[nodiscard]] std::string trim(std::string_view s) {
    std::size_t a = 0u;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1u]))) --b;
    return std::string{s.substr(a, b - a)};
}

[[nodiscard]] std::string unquote(std::string_view s) {
    const std::string t = trim(s);
    if (t.size() >= 2u && t.front() == '"' && t.back() == '"') {
        return t.substr(1u, t.size() - 2u);
    }
    return t;
}

[[nodiscard]] std::vector<std::string> split_ws(std::string_view s) {
    std::vector<std::string> out;
    std::istringstream is{std::string{s}};
    std::string tok;
    while (is >> tok) out.push_back(tok);
    return out;
}

[[nodiscard]] double eval_operand(
    const std::string& tok,
    const std::unordered_map<std::string, double>& vars) noexcept {
    char* end = nullptr;
    const double num = std::strtod(tok.c_str(), &end);
    if (end != tok.c_str()) return num;
    const auto it = vars.find(tok);
    return it != vars.end() ? it->second : 0.0;
}

[[nodiscard]] bool eval_cmp(double lhs, std::string_view op, double rhs) noexcept {
    if (op == "==") return lhs == rhs;
    if (op == "!=") return lhs != rhs;
    if (op == ">")  return lhs > rhs;
    if (op == ">=") return lhs >= rhs;
    if (op == "<")  return lhs < rhs;
    if (op == "<=") return lhs <= rhs;
    return false;
}

#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
constexpr const char* kLuaHostKey = "__umbra_host_ptr";
constexpr const char* kLuaBudgetKey = "__umbra_budget_exceeded";

[[nodiscard]] const UmbraScriptHostServices* fetch_lua_host(lua_State* L) noexcept {
    lua_getfield(L, LUA_REGISTRYINDEX, kLuaHostKey);
    const auto* host = static_cast<const UmbraScriptHostServices*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return host;
}

int lua_umbra_log(lua_State* L) {
    const char* msg = luaL_checkstring(L, 1);
    if (const auto* host = fetch_lua_host(L); host && host->log_msg) {
        host->log_msg(host->user_data, msg);
    }
    return 0;
}

int lua_umbra_banner(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    if (const auto* host = fetch_lua_host(L); host && host->show_banner) {
        host->show_banner(host->user_data, text);
    }
    return 0;
}

int lua_umbra_sparks(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const uint32_t count = static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_checkinteger(L, 3)));
    if (const auto* host = fetch_lua_host(L); host && host->emit_sparks) {
        host->emit_sparks(host->user_data, x, y, count);
    }
    return 0;
}

int lua_umbra_sfx(lua_State* L) {
    const uint16_t clip_id = static_cast<uint16_t>(std::max<lua_Integer>(0, luaL_checkinteger(L, 1)));
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    if (const auto* host = fetch_lua_host(L); host && host->play_sfx) {
        host->play_sfx(host->user_data, clip_id, x, y);
    }
    return 0;
}

int lua_umbra_unlock(lua_State* L) {
    const uint32_t room_id = static_cast<uint32_t>(std::max<lua_Integer>(0, luaL_checkinteger(L, 1)));
    if (const auto* host = fetch_lua_host(L); host && host->unlock_room_portal) {
        host->unlock_room_portal(host->user_data, room_id);
    }
    return 0;
}

void lua_budget_hook(lua_State* L, lua_Debug*) {
    lua_pushboolean(L, 1);
    lua_setfield(L, LUA_REGISTRYINDEX, kLuaBudgetKey);
    luaL_error(L, "UmbraScriptVm: Lua instruction budget exceeded");
}

void open_safe_lua_libs(lua_State* L) {
    // Sandbox: deliberately exclude os, io, debug, and package libraries.
    luaL_requiref(L, "_G", luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);

    // Strip dynamic code loading from base library
    lua_pushnil(L); lua_setglobal(L, "dofile");
    lua_pushnil(L); lua_setglobal(L, "loadfile");
    lua_pushnil(L); lua_setglobal(L, "load");

    lua_register(L, "umbra_log", lua_umbra_log);
    lua_register(L, "umbra_banner", lua_umbra_banner);
    lua_register(L, "umbra_sparks", lua_umbra_sparks);
    lua_register(L, "umbra_sfx", lua_umbra_sfx);
    lua_register(L, "umbra_unlock", lua_umbra_unlock);
}

[[nodiscard]] std::size_t count_lua_handlers(lua_State* L) {
    constexpr std::array<const char*, 6> kEvents{
        "on_enter_room", "on_enemy_defeated", "on_perfect_dodge",
        "on_boss_phase", "on_checkpoint", "on_tick"
    };
    std::size_t count = 0u;
    for (const char* name : kEvents) {
        lua_getglobal(L, name);
        if (lua_isfunction(L, -1)) {
            ++count;
        }
        lua_pop(L, 1);
    }
    return count;
}
#endif

} // namespace

UmbraScriptVm::~UmbraScriptVm() {
    close_lua_state();
}

UmbraScriptVm::UmbraScriptVm(UmbraScriptVm&& other) noexcept
    : handlers_(std::move(other.handlers_)),
      vars_(std::move(other.vars_)),
      source_path_(std::move(other.source_path_)),
      last_error_(std::move(other.last_error_)),
      last_mtime_(other.last_mtime_),
      has_mtime_(other.has_mtime_),
      step_budget_(other.step_budget_),
      reload_count_(other.reload_count_),
      budget_exceeded_(other.budget_exceeded_),
      is_lua_mode_(other.is_lua_mode_),
      lua_handler_count_(other.lua_handler_count_),
      lua_state_(std::exchange(other.lua_state_, nullptr)) {
    other.is_lua_mode_ = false;
    other.lua_handler_count_ = 0u;
}

UmbraScriptVm& UmbraScriptVm::operator=(UmbraScriptVm&& other) noexcept {
    if (this != &other) {
        close_lua_state();
        handlers_ = std::move(other.handlers_);
        vars_ = std::move(other.vars_);
        source_path_ = std::move(other.source_path_);
        last_error_ = std::move(other.last_error_);
        last_mtime_ = other.last_mtime_;
        has_mtime_ = other.has_mtime_;
        step_budget_ = other.step_budget_;
        reload_count_ = other.reload_count_;
        budget_exceeded_ = other.budget_exceeded_;
        is_lua_mode_ = other.is_lua_mode_;
        lua_handler_count_ = other.lua_handler_count_;
        lua_state_ = std::exchange(other.lua_state_, nullptr);
        other.is_lua_mode_ = false;
        other.lua_handler_count_ = 0u;
    }
    return *this;
}

void UmbraScriptVm::close_lua_state() noexcept {
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    if (lua_state_ != nullptr) {
        lua_close(static_cast<lua_State*>(lua_state_));
        lua_state_ = nullptr;
    }
#endif
    lua_handler_count_ = 0u;
}

std::string UmbraScriptVm::event_kind_to_name(UmbraScriptEventKind kind) {
    switch (kind) {
        case UmbraScriptEventKind::OnEnterRoom: return "on_enter_room";
        case UmbraScriptEventKind::OnEnemyDefeated: return "on_enemy_defeated";
        case UmbraScriptEventKind::OnPerfectDodge: return "on_perfect_dodge";
        case UmbraScriptEventKind::OnBossPhase: return "on_boss_phase";
        case UmbraScriptEventKind::OnCheckpoint: return "on_checkpoint";
        case UmbraScriptEventKind::OnTick: return "on_tick";
    }
    return "on_tick";
}

std::expected<void, std::string> UmbraScriptVm::load_source(std::string_view source) {
    std::vector<Handler> parsed;
    std::istringstream is{std::string{source}};
    std::string raw;
    bool in_handler = false;
    int depth = 0;

    while (std::getline(is, raw)) {
        const std::string line = trim(raw);
        if (line.empty() || line.starts_with('#') || line.starts_with("//")) continue;

        if (!in_handler) {
            const auto toks = split_ws(line);
            if (toks.size() == 2u && toks[0] == "on") {
                parsed.push_back({toks[1], {}});
                in_handler = true;
                depth = 1;
            } else {
                last_error_ = "unexpected top-level statement: " + line;
                return std::unexpected(last_error_);
            }
            continue;
        }

        if (line.starts_with("if ")) {
            ++depth;
            parsed.back().lines.push_back(line);
        } else if (line == "end") {
            --depth;
            if (depth == 0) {
                in_handler = false;
            } else {
                parsed.back().lines.push_back(line);
            }
        } else {
            parsed.back().lines.push_back(line);
        }
    }

    if (in_handler || depth != 0) {
        last_error_ = "unclosed block (missing 'end')";
        return std::unexpected(last_error_);
    }
    close_lua_state();
    is_lua_mode_ = false;
    handlers_ = std::move(parsed);
    last_error_.clear();
    return {};
}

std::expected<void, std::string> UmbraScriptVm::load_lua_source(std::string_view lua_source) {
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    lua_State* candidate = luaL_newstate();
    if (candidate == nullptr) {
        last_error_ = "failed to allocate Lua 5.4 state";
        return std::unexpected(last_error_);
    }
    open_safe_lua_libs(candidate);
    lua_sethook(candidate, lua_budget_hook, LUA_MASKCOUNT, static_cast<int>(std::max(16u, step_budget_ * 4u)));
    lua_pushboolean(candidate, 0);
    lua_setfield(candidate, LUA_REGISTRYINDEX, kLuaBudgetKey);

    if (luaL_loadbuffer(candidate, lua_source.data(), lua_source.size(), "umbra_script.lua") != LUA_OK) {
        last_error_ = lua_tostring(candidate, -1) ? lua_tostring(candidate, -1) : "Lua syntax error";
        lua_close(candidate);
        return std::unexpected(last_error_);
    }
    if (lua_pcall(candidate, 0, 0, 0) != LUA_OK) {
        last_error_ = lua_tostring(candidate, -1) ? lua_tostring(candidate, -1) : "Lua runtime error on load";
        lua_close(candidate);
        return std::unexpected(last_error_);
    }
    lua_sethook(candidate, nullptr, 0, 0);

    // Atomic swap: only replace existing state after new Lua chunk compiles & loads cleanly
    close_lua_state();
    lua_state_ = candidate;
    lua_handler_count_ = count_lua_handlers(candidate);
    is_lua_mode_ = true;
    last_error_.clear();
    return {};
#else
    (void)lua_source;
    last_error_ = "Lua 5.4 backend not compiled (UMBRA_HAS_LUA=0)";
    return std::unexpected(last_error_);
#endif
}

std::expected<void, std::string> UmbraScriptVm::load_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        last_error_ = "cannot open script: " + path;
        return std::unexpected(last_error_);
    }
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const bool wants_lua = path.ends_with(".lua");
    auto res = wants_lua ? load_lua_source(content) : load_source(content);
    if (!res.has_value()) return res;
    source_path_ = path;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        last_mtime_ = std::filesystem::last_write_time(path, ec);
        has_mtime_ = !ec;
    }
    return {};
}

bool UmbraScriptVm::poll_hot_reload() {
    if (source_path_.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(source_path_, ec)) return false;
    const auto mtime = std::filesystem::last_write_time(source_path_, ec);
    if (ec || (has_mtime_ && mtime == last_mtime_)) return false;

    const auto prev_handlers = handlers_;
    const std::string prev_err = last_error_;
    auto res = load_file(source_path_);
    if (!res.has_value()) {
        // Atomic rollback: load_lua_source leaves lua_state_ untouched on error; restore .uscript handlers too
        if (!is_lua_mode_) {
            handlers_ = prev_handlers;
        }
        last_mtime_ = mtime;
        has_mtime_ = true;
        return false;
    }
    (void)prev_err;
    ++reload_count_;
    return true;
}

void UmbraScriptVm::set_var(const std::string& name, double value) {
    vars_[name] = value;
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    if (is_lua_mode_ && lua_state_ != nullptr) {
        lua_State* L = static_cast<lua_State*>(lua_state_);
        lua_pushnumber(L, value);
        lua_setglobal(L, name.c_str());
    }
#endif
}

double UmbraScriptVm::get_var(const std::string& name, double fallback) const noexcept {
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    if (is_lua_mode_ && lua_state_ != nullptr) {
        lua_State* L = static_cast<lua_State*>(lua_state_);
        lua_getglobal(L, name.c_str());
        double val = fallback;
        if (lua_isnumber(L, -1)) {
            val = lua_tonumber(L, -1);
        }
        lua_pop(L, 1);
        return val;
    }
#endif
    const auto it = vars_.find(name);
    return it != vars_.end() ? it->second : fallback;
}

void UmbraScriptVm::execute_lines(
    const std::vector<std::string>& lines,
    const UmbraScriptHostServices& host) {
    budget_exceeded_ = false;
    uint32_t steps = 0u;
    std::vector<bool> cond_stack;
    auto executing = [&]() noexcept {
        for (bool b : cond_stack) if (!b) return false;
        return true;
    };

    for (const auto& line : lines) {
        if (++steps > step_budget_) {
            budget_exceeded_ = true;
            return;
        }
        if (line == "end") {
            if (!cond_stack.empty()) cond_stack.pop_back();
            continue;
        }
        if (line.starts_with("if ")) {
            if (!executing()) {
                cond_stack.push_back(false);
                continue;
            }
            const auto toks = split_ws(line);
            bool res = false;
            if (toks.size() >= 4u) {
                res = eval_cmp(eval_operand(toks[1], vars_), toks[2], eval_operand(toks[3], vars_));
            }
            cond_stack.push_back(res);
            continue;
        }
        if (!executing()) continue;

        const auto toks = split_ws(line);
        if (toks.empty()) continue;

        if (toks[0] == "set" && toks.size() >= 4u && toks[2] == "=") {
            vars_[toks[1]] = eval_operand(toks[3], vars_);
        } else if (toks[0] == "add" && toks.size() >= 3u) {
            vars_[toks[1]] += eval_operand(toks[2], vars_);
        } else if (toks[0] == "sub" && toks.size() >= 3u) {
            vars_[toks[1]] -= eval_operand(toks[2], vars_);
        } else if (toks[0] == "mul" && toks.size() >= 3u) {
            vars_[toks[1]] *= eval_operand(toks[2], vars_);
        } else if (toks[0] == "log" && host.log_msg != nullptr) {
            const std::string msg = unquote(line.substr(3u));
            host.log_msg(host.user_data, msg.c_str());
        } else if (toks[0] == "banner" && host.show_banner != nullptr) {
            const std::string msg = unquote(line.substr(6u));
            host.show_banner(host.user_data, msg.c_str());
        } else if (toks[0] == "sparks" && toks.size() >= 4u && host.emit_sparks != nullptr) {
            host.emit_sparks(host.user_data,
                             static_cast<float>(eval_operand(toks[1], vars_)),
                             static_cast<float>(eval_operand(toks[2], vars_)),
                             static_cast<uint32_t>(std::max(0.0, eval_operand(toks[3], vars_))));
        } else if (toks[0] == "sfx" && toks.size() >= 4u && host.play_sfx != nullptr) {
            host.play_sfx(host.user_data,
                          static_cast<uint16_t>(std::max(0.0, eval_operand(toks[1], vars_))),
                          static_cast<float>(eval_operand(toks[2], vars_)),
                          static_cast<float>(eval_operand(toks[3], vars_)));
        } else if (toks[0] == "unlock" && toks.size() >= 2u && host.unlock_room_portal != nullptr) {
            host.unlock_room_portal(host.user_data,
                                    static_cast<uint32_t>(std::max(0.0, eval_operand(toks[1], vars_))));
        }
    }
}

void UmbraScriptVm::dispatch_event(const UmbraScriptEvent& ev, const UmbraScriptHostServices& host) {
    const std::string name = event_kind_to_name(ev.kind);
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    if (is_lua_mode_ && lua_state_ != nullptr) {
        lua_State* L = static_cast<lua_State*>(lua_state_);
        budget_exceeded_ = false;
        lua_pushlightuserdata(L, const_cast<UmbraScriptHostServices*>(&host));
        lua_setfield(L, LUA_REGISTRYINDEX, kLuaHostKey);
        lua_pushboolean(L, 0);
        lua_setfield(L, LUA_REGISTRYINDEX, kLuaBudgetKey);
        lua_sethook(L, lua_budget_hook, LUA_MASKCOUNT, static_cast<int>(std::max(16u, step_budget_ * 4u)));

        lua_getglobal(L, name.c_str());
        if (lua_isfunction(L, -1)) {
            lua_newtable(L);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.room_id));
            lua_setfield(L, -2, "room_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.param_u32));
            lua_setfield(L, -2, "param");
            lua_pushnumber(L, static_cast<lua_Number>(ev.pos_x));
            lua_setfield(L, -2, "pos_x");
            lua_pushnumber(L, static_cast<lua_Number>(ev.pos_y));
            lua_setfield(L, -2, "pos_y");
            lua_pushnumber(L, static_cast<lua_Number>(ev.value_f32));
            lua_setfield(L, -2, "value");

            if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                last_error_ = lua_tostring(L, -1) ? lua_tostring(L, -1) : "Lua event error";
                lua_pop(L, 1);
            }
        } else {
            lua_pop(L, 1);
        }

        lua_sethook(L, nullptr, 0, 0);
        lua_getfield(L, LUA_REGISTRYINDEX, kLuaBudgetKey);
        budget_exceeded_ = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_setfield(L, LUA_REGISTRYINDEX, kLuaHostKey);
        return;
    }
#endif
    vars_["room_id"] = static_cast<double>(ev.room_id);
    vars_["param"] = static_cast<double>(ev.param_u32);
    vars_["pos_x"] = static_cast<double>(ev.pos_x);
    vars_["pos_y"] = static_cast<double>(ev.pos_y);
    vars_["value"] = static_cast<double>(ev.value_f32);
    for (const auto& h : handlers_) {
        if (h.event_name == name) {
            execute_lines(h.lines, host);
        }
    }
}

} // namespace umbra::scripting
