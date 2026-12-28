#include "umbra/scripting/ScriptVm.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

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

} // namespace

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
                return std::unexpected("unexpected top-level statement: " + line);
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
        return std::unexpected(std::string{"unclosed block (missing 'end')"});
    }
    handlers_ = std::move(parsed);
    return {};
}

std::expected<void, std::string> UmbraScriptVm::load_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) return std::unexpected("cannot open script: " + path);
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto res = load_source(content);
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
    auto res = load_file(source_path_);
    if (!res.has_value()) {
        // Atomic rollback on syntax error during hot-reload
        handlers_ = prev_handlers;
        last_mtime_ = mtime;
        has_mtime_ = true;
        return false;
    }
    ++reload_count_;
    return true;
}

void UmbraScriptVm::set_var(const std::string& name, double value) {
    vars_[name] = value;
}

double UmbraScriptVm::get_var(const std::string& name, double fallback) const noexcept {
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
    vars_["room_id"] = static_cast<double>(ev.room_id);
    vars_["param"] = static_cast<double>(ev.param_u32);
    vars_["pos_x"] = static_cast<double>(ev.pos_x);
    vars_["pos_y"] = static_cast<double>(ev.pos_y);
    vars_["value"] = static_cast<double>(ev.value_f32);
    const std::string name = event_kind_to_name(ev.kind);
    for (const auto& h : handlers_) {
        if (h.event_name == name) {
            execute_lines(h.lines, host);
        }
    }
}

} // namespace umbra::scripting
