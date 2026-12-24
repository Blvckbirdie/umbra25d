#include "umbra/scene/SceneSerializer.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace umbra::scene {
namespace {

[[nodiscard]] constexpr bool is_ascii_space(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

[[nodiscard]] std::string_view trim_view(std::string_view sv) noexcept {
    while (!sv.empty() && is_ascii_space(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && is_ascii_space(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] std::string_view strip_inline_comment(std::string_view sv) noexcept {
    bool in_quotes = false;
    bool escaped = false;
    for (std::size_t i = 0; i < sv.size(); ++i) {
        const char ch = sv[i];
        if (in_quotes) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_quotes = false;
            }
        } else {
            if (ch == '"') {
                in_quotes = true;
            } else if (ch == '#' || ch == ';') {
                return trim_view(sv.substr(0, i));
            }
        }
    }
    return trim_view(sv);
}

template <typename T>
void append_number(std::string& out, T value) {
    using Decayed = std::remove_cvref_t<T>;
    if constexpr (std::same_as<Decayed, bool>) {
        out.append(value ? "true" : "false");
    } else if constexpr (std::is_floating_point_v<Decayed>) {
        Decayed normalized = std::isfinite(value) ? value : static_cast<Decayed>(0);
        if (normalized == static_cast<Decayed>(0)) {
            normalized = static_cast<Decayed>(0); // Evita -0 em diffs determinísticos
        }
        std::array<char, 64> buf{};
        const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), normalized);
        if (ec == std::errc{}) {
            out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
        } else {
            out.append("0");
        }
    } else if constexpr (std::is_integral_v<Decayed>) {
        std::array<char, 64> buf{};
        const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), value);
        if (ec == std::errc{}) {
            out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
        } else {
            out.append("0");
        }
    }
}

void append_kv_string(std::string& out, std::string_view key, std::string_view value) {
    out.append(key);
    out.append(" = ");

    bool needs_quotes = value.empty() || is_ascii_space(value.front()) || is_ascii_space(value.back());
    if (!needs_quotes) {
        for (const char ch : value) {
            const unsigned char uch = static_cast<unsigned char>(ch);
            if (ch == '"' || ch == '\\' || ch == '#' || ch == ';' || uch < 0x20U) {
                needs_quotes = true;
                break;
            }
        }
    }

    if (!needs_quotes) {
        out.append(value);
        out.push_back('\n');
        return;
    }

    out.push_back('"');
    for (const char ch : value) {
        switch (ch) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:   out.push_back(ch); break;
        }
    }
    out.append("\"\n");
}

template <typename T>
void append_kv_number(std::string& out, std::string_view key, T value) {
    out.append(key);
    out.append(" = ");
    append_number(out, value);
    out.push_back('\n');
}

void append_kv_vec2(std::string& out, std::string_view key, const umbra::math::Vec2& v) {
    out.append(key);
    out.append(" = ");
    append_number(out, v.x);
    out.append(", ");
    append_number(out, v.y);
    out.push_back('\n');
}

void append_kv_vec3(std::string& out, std::string_view key, const umbra::math::Vec3& v) {
    out.append(key);
    out.append(" = ");
    append_number(out, v.x);
    out.append(", ");
    append_number(out, v.y);
    out.append(", ");
    append_number(out, v.z);
    out.push_back('\n');
}

[[nodiscard]] std::string make_line_error(std::size_t line_no, std::string_view message) {
    std::string out{"line "};
    append_number(out, line_no);
    out.append(": ");
    out.append(message);
    return out;
}

[[nodiscard]] std::expected<std::string, std::string> parse_string_value(std::string_view raw,
                                                                         std::size_t line_no) {
    const std::string_view sv = trim_view(raw);
    if (sv.empty()) {
        return std::string{};
    }
    if (sv.front() != '"') {
        return std::string{sv};
    }
    if (sv.size() < 2 || sv.back() != '"') {
        return std::unexpected(make_line_error(line_no, "unterminated quoted string"));
    }

    std::string result;
    result.reserve(sv.size() - 2);
    for (std::size_t i = 1; i + 1 < sv.size(); ++i) {
        const char ch = sv[i];
        if (ch == '\\') {
            if (i + 1 >= sv.size() - 1) {
                return std::unexpected(make_line_error(line_no, "dangling escape sequence in quoted string"));
            }
            ++i;
            switch (sv[i]) {
                case '\\': result.push_back('\\'); break;
                case '"':  result.push_back('"'); break;
                case 'n':  result.push_back('\n'); break;
                case 'r':  result.push_back('\r'); break;
                case 't':  result.push_back('\t'); break;
                default:
                    return std::unexpected(make_line_error(line_no, "unknown escape sequence in quoted string"));
            }
        } else {
            result.push_back(ch);
        }
    }
    return result;
}

[[nodiscard]] std::expected<bool, std::string> parse_bool(std::string_view raw,
                                                          std::string_view key,
                                                          std::size_t line_no) {
    const std::string_view sv = trim_view(raw);
    if (sv == "true" || sv == "1") {
        return true;
    }
    if (sv == "false" || sv == "0") {
        return false;
    }
    std::string msg{"invalid boolean for '"};
    msg.append(key);
    msg.append("': '");
    msg.append(sv);
    msg.push_back('\'');
    return std::unexpected(make_line_error(line_no, msg));
}

template <typename T>
[[nodiscard]] std::expected<void, std::string> parse_scalar(std::string_view raw,
                                                            std::string_view key,
                                                            std::size_t line_no,
                                                            T& out_value) {
    using Decayed = std::remove_cvref_t<T>;
    const std::string_view sv = trim_view(raw);
    if constexpr (std::same_as<Decayed, bool>) {
        auto parsed = parse_bool(sv, key, line_no);
        if (!parsed) {
            return std::unexpected(std::move(parsed.error()));
        }
        out_value = *parsed;
        return {};
    } else {
        if (sv.empty()) {
            std::string msg{"empty numeric value for '"};
            msg.append(key);
            msg.push_back('\'');
            return std::unexpected(make_line_error(line_no, msg));
        }

        Decayed parsed_val{};
        const char* const begin = sv.data();
        const char* const end = sv.data() + sv.size();
        bool ok = false;
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
        if constexpr (std::is_floating_point_v<Decayed>) {
            const bool rejected_prefix =
                sv.front() == '+' || is_ascii_space(sv.front()) ||
                (sv.size() >= 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) ||
                (sv.size() >= 3 && sv[0] == '-' && sv[1] == '0' && (sv[2] == 'x' || sv[2] == 'X'));
            if (!rejected_prefix && sv.size() < 128) {
                char buf[128]{};
                std::memcpy(buf, begin, sv.size());
                buf[sv.size()] = '\0';
                errno = 0;
                char* end_ptr = nullptr;
                const double tmp = std::strtod(buf, &end_ptr);
                if (errno == 0 && end_ptr == buf + sv.size()) {
                    parsed_val = static_cast<Decayed>(tmp);
                    ok = true;
                }
            }
        } else {
            const auto [ptr, ec] = std::from_chars(begin, end, parsed_val);
            ok = (ec == std::errc{} && ptr == end);
        }
#else
        const auto [ptr, ec] = std::from_chars(begin, end, parsed_val);
        ok = (ec == std::errc{} && ptr == end);
#endif
        if (!ok) {
            std::string msg{"invalid numeric value for '"};
            msg.append(key);
            msg.append("': '");
            msg.append(sv);
            msg.push_back('\'');
            return std::unexpected(make_line_error(line_no, msg));
        }
        if constexpr (std::is_floating_point_v<Decayed>) {
            if (!std::isfinite(parsed_val)) {
                std::string msg{"non-finite float value for '"};
                msg.append(key);
                msg.push_back('\'');
                return std::unexpected(make_line_error(line_no, msg));
            }
        }
        out_value = parsed_val;
        return {};
    }
}

template <std::size_t N>
[[nodiscard]] std::expected<std::array<float, N>, std::string> parse_float_tuple(std::string_view raw,
                                                                                 std::string_view key,
                                                                                 std::size_t line_no) {
    std::array<float, N> values{};
    std::string_view remaining = trim_view(raw);

    for (std::size_t idx = 0; idx < N; ++idx) {
        std::string_view token{};
        if (idx + 1 < N) {
            const std::size_t comma = remaining.find(',');
            if (comma == std::string_view::npos) {
                std::string msg{"expected "};
                append_number(msg, N);
                msg.append(" comma-separated floats for '");
                msg.append(key);
                msg.push_back('\'');
                return std::unexpected(make_line_error(line_no, msg));
            }
            token = trim_view(remaining.substr(0, comma));
            remaining = trim_view(remaining.substr(comma + 1));
        } else {
            if (remaining.find(',') != std::string_view::npos) {
                std::string msg{"too many components for '"};
                msg.append(key);
                msg.push_back('\'');
                return std::unexpected(make_line_error(line_no, msg));
            }
            token = remaining;
        }

        if (auto res = parse_scalar(token, key, line_no, values[idx]); !res) {
            return std::unexpected(std::move(res.error()));
        }
    }

    return values;
}

[[nodiscard]] std::expected<void, std::string> apply_tuning_kv(umbra::physics::SoTNTuning& tuning,
                                                               std::string_view key,
                                                               std::string_view value,
                                                               std::size_t line_no) {
    if (key == "gravity_up")         return parse_scalar(value, key, line_no, tuning.gravity_up);
    if (key == "apex_vel_threshold") return parse_scalar(value, key, line_no, tuning.apex_vel_threshold);
    if (key == "apex_gravity_mult")  return parse_scalar(value, key, line_no, tuning.apex_gravity_mult);
    if (key == "gravity_down")       return parse_scalar(value, key, line_no, tuning.gravity_down);
    if (key == "terminal_vel")       return parse_scalar(value, key, line_no, tuning.terminal_vel);
    if (key == "jump_impulse")       return parse_scalar(value, key, line_no, tuning.jump_impulse);
    if (key == "jump_cut_mult")      return parse_scalar(value, key, line_no, tuning.jump_cut_mult);
    if (key == "max_run_speed")      return parse_scalar(value, key, line_no, tuning.max_run_speed);
    if (key == "ground_accel")       return parse_scalar(value, key, line_no, tuning.ground_accel);
    if (key == "ground_decel")       return parse_scalar(value, key, line_no, tuning.ground_decel);
    if (key == "air_accel")          return parse_scalar(value, key, line_no, tuning.air_accel);
    if (key == "air_decel")          return parse_scalar(value, key, line_no, tuning.air_decel);
    if (key == "coyote_ticks")       return parse_scalar(value, key, line_no, tuning.coyote_ticks);
    if (key == "jump_buffer_ticks")  return parse_scalar(value, key, line_no, tuning.jump_buffer_ticks);
    if (key == "backdash_speed")     return parse_scalar(value, key, line_no, tuning.backdash_speed);
    if (key == "backdash_ticks")     return parse_scalar(value, key, line_no, tuning.backdash_ticks);
    if (key == "backdash_iframes")   return parse_scalar(value, key, line_no, tuning.backdash_iframes);
    if (key == "backdash_cooldown")  return parse_scalar(value, key, line_no, tuning.backdash_cooldown);
    if (key == "drop_through_ticks")   return parse_scalar(value, key, line_no, tuning.drop_through_ticks);
    if (key == "hitstop_ticks")        return parse_scalar(value, key, line_no, tuning.hitstop_ticks);
    if (key == "skin_width")           return parse_scalar(value, key, line_no, tuning.skin_width);
    if (key == "backdash_decay_ticks") return parse_scalar(value, key, line_no, tuning.backdash_decay_ticks);
    if (key == "attack_ticks")         return parse_scalar(value, key, line_no, tuning.attack_ticks);
    if (key == "slope_snap_distance")  return parse_scalar(value, key, line_no, tuning.slope_snap_distance);
    if (key == "step_up_height")       return parse_scalar(value, key, line_no, tuning.step_up_height);
    if (key == "max_slope_degrees")    return parse_scalar(value, key, line_no, tuning.max_slope_degrees);

    std::string msg{"unknown key '"};
    msg.append(key);
    msg.append("' in [tuning]");
    return std::unexpected(make_line_error(line_no, msg));
}

void append_json_escaped_string(std::string& out, std::string_view sv) {
    out.push_back('"');
    for (const char ch : sv) {
        switch (ch) {
            case '"':  out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (uch < 0x20U) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out.append("\\u00");
                    out.push_back(kHex[(uch >> 4U) & 0x0FU]);
                    out.push_back(kHex[uch & 0x0FU]);
                } else {
                    out.push_back(ch);
                }
                break;
            }
        }
    }
    out.push_back('"');
}

void append_json_vec2(std::string& out, const umbra::math::Vec2& v) {
    out.append("{\"x\": ");
    append_number(out, std::isfinite(v.x) ? v.x : 0.0f);
    out.append(", \"y\": ");
    append_number(out, std::isfinite(v.y) ? v.y : 0.0f);
    out.push_back('}');
}

void append_json_vec3(std::string& out, const umbra::math::Vec3& v) {
    out.append("{\"x\": ");
    append_number(out, std::isfinite(v.x) ? v.x : 0.0f);
    out.append(", \"y\": ");
    append_number(out, std::isfinite(v.y) ? v.y : 0.0f);
    out.append(", \"z\": ");
    append_number(out, std::isfinite(v.z) ? v.z : 0.0f);
    out.push_back('}');
}

enum class SectionKind : std::uint8_t {
    None,
    Scene,
    Tuning,
    Platform,
    Light,
    Slope,
    Pillar,
    Enemy
};

} // namespace

std::string serialize_scene_text(const SceneDescriptor& scene) {
    std::string out;
    out.reserve(
        1024 +
        scene.platforms.size() * 96 +
        scene.lights.size() * 112 +
        scene.slopes.size() * 64 +
        scene.pillars.size() * 48 +
        scene.enemies.size() * 96);

    out.append("# Umbra25D Scene v1\n");
    out.append("[scene]\n");
    append_kv_string(out, "name", scene.name);
    append_kv_vec2(out, "player_spawn", scene.player_spawn);

    out.append("\n[tuning]\n");
    const auto& t = scene.tuning;
    append_kv_number(out, "gravity_up", t.gravity_up);
    append_kv_number(out, "apex_vel_threshold", t.apex_vel_threshold);
    append_kv_number(out, "apex_gravity_mult", t.apex_gravity_mult);
    append_kv_number(out, "gravity_down", t.gravity_down);
    append_kv_number(out, "terminal_vel", t.terminal_vel);
    append_kv_number(out, "jump_impulse", t.jump_impulse);
    append_kv_number(out, "jump_cut_mult", t.jump_cut_mult);
    append_kv_number(out, "max_run_speed", t.max_run_speed);
    append_kv_number(out, "ground_accel", t.ground_accel);
    append_kv_number(out, "ground_decel", t.ground_decel);
    append_kv_number(out, "air_accel", t.air_accel);
    append_kv_number(out, "air_decel", t.air_decel);
    append_kv_number(out, "coyote_ticks", t.coyote_ticks);
    append_kv_number(out, "jump_buffer_ticks", t.jump_buffer_ticks);
    append_kv_number(out, "backdash_speed", t.backdash_speed);
    append_kv_number(out, "backdash_ticks", t.backdash_ticks);
    append_kv_number(out, "backdash_iframes", t.backdash_iframes);
    append_kv_number(out, "backdash_cooldown", t.backdash_cooldown);
    append_kv_number(out, "drop_through_ticks", t.drop_through_ticks);
    append_kv_number(out, "hitstop_ticks", t.hitstop_ticks);
    append_kv_number(out, "skin_width", t.skin_width);
    append_kv_number(out, "backdash_decay_ticks", t.backdash_decay_ticks);
    append_kv_number(out, "attack_ticks", t.attack_ticks);
    append_kv_number(out, "slope_snap_distance", t.slope_snap_distance);
    append_kv_number(out, "step_up_height", t.step_up_height);
    append_kv_number(out, "max_slope_degrees", t.max_slope_degrees);

    for (const auto& plat : scene.platforms) {
        out.append("\n[platform]\n");
        append_kv_number(out, "min_x", plat.min_x);
        append_kv_number(out, "min_y", plat.min_y);
        append_kv_number(out, "max_x", plat.max_x);
        append_kv_number(out, "max_y", plat.max_y);
        append_kv_number(out, "one_way", plat.one_way);
    }

    for (const auto& slope : scene.slopes) {
        out.append("\n[slope]\n");
        append_kv_vec2(out, "a", slope.a);
        append_kv_vec2(out, "b", slope.b);
    }

    for (const auto& pillar : scene.pillars) {
        out.append("\n[pillar]\n");
        append_kv_number(out, "x", pillar.x);
        append_kv_number(out, "z_layer", pillar.z_layer);
    }

    for (const auto& light : scene.lights) {
        out.append("\n[light]\n");
        append_kv_vec3(out, "pos", light.pos);
        append_kv_vec3(out, "color", light.color);
        append_kv_number(out, "intensity", light.intensity);
        append_kv_number(out, "radius", light.radius);
    }

    for (const auto& enemy : scene.enemies) {
        out.append("\n[enemy]\n");
        append_kv_string(out, "archetype", enemy.archetype);
        append_kv_vec2(out, "pos", enemy.pos);
        append_kv_number(out, "patrol_radius", enemy.patrol_radius);
    }

    return out;
}

std::string serialize_scene_json(const SceneDescriptor& scene) {
    std::string out;
    out.reserve(
        1536 +
        scene.platforms.size() * 128 +
        scene.slopes.size() * 96 +
        scene.pillars.size() * 64 +
        scene.lights.size() * 144 +
        scene.enemies.size() * 128);

    auto append_tuning_field = [&](std::string_view key, auto val, bool trailing_comma) {
        out.append("    ");
        append_json_escaped_string(out, key);
        out.append(": ");
        append_number(out, val);
        out.append(trailing_comma ? ",\n" : "\n");
    };

    out.append("{\n");
    out.append("  \"name\": ");
    append_json_escaped_string(out, scene.name);
    out.append(",\n  \"player_spawn\": ");
    append_json_vec2(out, scene.player_spawn);

    out.append(",\n  \"tuning\": {\n");
    const auto& t = scene.tuning;
    append_tuning_field("gravity_up", t.gravity_up, true);
    append_tuning_field("apex_vel_threshold", t.apex_vel_threshold, true);
    append_tuning_field("apex_gravity_mult", t.apex_gravity_mult, true);
    append_tuning_field("gravity_down", t.gravity_down, true);
    append_tuning_field("terminal_vel", t.terminal_vel, true);
    append_tuning_field("jump_impulse", t.jump_impulse, true);
    append_tuning_field("jump_cut_mult", t.jump_cut_mult, true);
    append_tuning_field("max_run_speed", t.max_run_speed, true);
    append_tuning_field("ground_accel", t.ground_accel, true);
    append_tuning_field("ground_decel", t.ground_decel, true);
    append_tuning_field("air_accel", t.air_accel, true);
    append_tuning_field("air_decel", t.air_decel, true);
    append_tuning_field("coyote_ticks", t.coyote_ticks, true);
    append_tuning_field("jump_buffer_ticks", t.jump_buffer_ticks, true);
    append_tuning_field("backdash_speed", t.backdash_speed, true);
    append_tuning_field("backdash_ticks", t.backdash_ticks, true);
    append_tuning_field("backdash_iframes", t.backdash_iframes, true);
    append_tuning_field("backdash_cooldown", t.backdash_cooldown, true);
    append_tuning_field("drop_through_ticks", t.drop_through_ticks, true);
    append_tuning_field("hitstop_ticks", t.hitstop_ticks, true);
    append_tuning_field("skin_width", t.skin_width, true);
    append_tuning_field("backdash_decay_ticks", t.backdash_decay_ticks, true);
    append_tuning_field("attack_ticks", t.attack_ticks, true);
    append_tuning_field("slope_snap_distance", t.slope_snap_distance, true);
    append_tuning_field("step_up_height", t.step_up_height, true);
    append_tuning_field("max_slope_degrees", t.max_slope_degrees, false);
    out.append("  }");

    out.append(",\n  \"platforms\": [");
    for (std::size_t i = 0U; i < scene.platforms.size(); ++i) {
        const auto& p = scene.platforms[i];
        out.append(i == 0U ? "\n" : ",\n");
        out.append("    {\"min_x\": ");
        append_number(out, p.min_x);
        out.append(", \"min_y\": ");
        append_number(out, p.min_y);
        out.append(", \"max_x\": ");
        append_number(out, p.max_x);
        out.append(", \"max_y\": ");
        append_number(out, p.max_y);
        out.append(", \"one_way\": ");
        append_number(out, p.one_way);
        out.push_back('}');
    }
    out.append(scene.platforms.empty() ? "]" : "\n  ]");

    out.append(",\n  \"slopes\": [");
    for (std::size_t i = 0U; i < scene.slopes.size(); ++i) {
        const auto& s = scene.slopes[i];
        out.append(i == 0U ? "\n" : ",\n");
        out.append("    {\"a\": ");
        append_json_vec2(out, s.a);
        out.append(", \"b\": ");
        append_json_vec2(out, s.b);
        out.push_back('}');
    }
    out.append(scene.slopes.empty() ? "]" : "\n  ]");

    out.append(",\n  \"pillars\": [");
    for (std::size_t i = 0U; i < scene.pillars.size(); ++i) {
        const auto& pil = scene.pillars[i];
        out.append(i == 0U ? "\n" : ",\n");
        out.append("    {\"x\": ");
        append_number(out, pil.x);
        out.append(", \"z_layer\": ");
        append_number(out, pil.z_layer);
        out.push_back('}');
    }
    out.append(scene.pillars.empty() ? "]" : "\n  ]");

    out.append(",\n  \"lights\": [");
    for (std::size_t i = 0U; i < scene.lights.size(); ++i) {
        const auto& l = scene.lights[i];
        out.append(i == 0U ? "\n" : ",\n");
        out.append("    {\"pos\": ");
        append_json_vec3(out, l.pos);
        out.append(", \"color\": ");
        append_json_vec3(out, l.color);
        out.append(", \"intensity\": ");
        append_number(out, l.intensity);
        out.append(", \"radius\": ");
        append_number(out, l.radius);
        out.push_back('}');
    }
    out.append(scene.lights.empty() ? "]" : "\n  ]");

    out.append(",\n  \"enemies\": [");
    for (std::size_t i = 0U; i < scene.enemies.size(); ++i) {
        const auto& e = scene.enemies[i];
        out.append(i == 0U ? "\n" : ",\n");
        out.append("    {\"archetype\": ");
        append_json_escaped_string(out, e.archetype);
        out.append(", \"pos\": ");
        append_json_vec2(out, e.pos);
        out.append(", \"patrol_radius\": ");
        append_number(out, e.patrol_radius);
        out.push_back('}');
    }
    out.append(scene.enemies.empty() ? "]\n}\n" : "\n  ]\n}\n");

    return out;
}

std::expected<SceneDescriptor, std::string> deserialize_scene_text(std::string_view text) {
    // Remove UTF-8 BOM se presente
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEFU &&
        static_cast<unsigned char>(text[1]) == 0xBBU &&
        static_cast<unsigned char>(text[2]) == 0xBFU) {
        text.remove_prefix(3);
    }

    SceneDescriptor scene{};
    SectionKind section = SectionKind::None;

    std::size_t offset = 0;
    std::size_t line_no = 0;

    while (offset <= text.size()) {
        const std::size_t nl = text.find('\n', offset);
        const std::string_view raw_line =
            (nl == std::string_view::npos) ? text.substr(offset) : text.substr(offset, nl - offset);
        ++line_no;

        const std::string_view line = strip_inline_comment(raw_line);
        if (!line.empty()) {
            if (line.front() == '[') {
                if (line.back() != ']') {
                    return std::unexpected(make_line_error(line_no, "unclosed section header"));
                }

                std::string_view sec_name = line.substr(1, line.size() - 2);
                if (sec_name.size() >= 2 && sec_name.front() == '[' && sec_name.back() == ']') {
                    sec_name = sec_name.substr(1, sec_name.size() - 2);
                }
                sec_name = trim_view(sec_name);

                if (sec_name == "scene") {
                    section = SectionKind::Scene;
                } else if (sec_name == "tuning") {
                    section = SectionKind::Tuning;
                } else if (sec_name == "platform") {
                    section = SectionKind::Platform;
                    scene.platforms.emplace_back();
                } else if (sec_name == "light") {
                    section = SectionKind::Light;
                    scene.lights.emplace_back();
                } else if (sec_name == "slope") {
                    section = SectionKind::Slope;
                    scene.slopes.emplace_back();
                } else if (sec_name == "pillar") {
                    section = SectionKind::Pillar;
                    scene.pillars.emplace_back();
                } else if (sec_name == "enemy") {
                    section = SectionKind::Enemy;
                    scene.enemies.emplace_back();
                } else {
                    std::string msg{"unknown section '["};
                    msg.append(sec_name);
                    msg.append("]'");
                    return std::unexpected(make_line_error(line_no, msg));
                }
            } else {
                const std::size_t eq = line.find('=');
                if (eq == std::string_view::npos) {
                    return std::unexpected(make_line_error(line_no, "expected 'key = value' pair"));
                }
                const std::string_view key = trim_view(line.substr(0, eq));
                const std::string_view value = trim_view(line.substr(eq + 1));

                if (key.empty()) {
                    return std::unexpected(make_line_error(line_no, "empty key before '='"));
                }

                switch (section) {
                    case SectionKind::None:
                        return std::unexpected(make_line_error(line_no, "key-value pair outside of any section"));

                    case SectionKind::Scene: {
                        if (key == "name") {
                            auto parsed = parse_string_value(value, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            scene.name = std::move(*parsed);
                        } else if (key == "player_spawn") {
                            auto parsed = parse_float_tuple<2>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            scene.player_spawn = umbra::math::Vec2{(*parsed)[0], (*parsed)[1]};
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [scene]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }

                    case SectionKind::Tuning: {
                        if (auto res = apply_tuning_kv(scene.tuning, key, value, line_no); !res) {
                            return std::unexpected(std::move(res.error()));
                        }
                        break;
                    }

                    case SectionKind::Platform: {
                        auto& plat = scene.platforms.back();
                        if (key == "min_x") {
                            if (auto r = parse_scalar(value, key, line_no, plat.min_x); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "min_y") {
                            if (auto r = parse_scalar(value, key, line_no, plat.min_y); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "max_x") {
                            if (auto r = parse_scalar(value, key, line_no, plat.max_x); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "max_y") {
                            if (auto r = parse_scalar(value, key, line_no, plat.max_y); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "one_way") {
                            if (auto r = parse_scalar(value, key, line_no, plat.one_way); !r) return std::unexpected(std::move(r.error()));
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [platform]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }

                    case SectionKind::Light: {
                        auto& light = scene.lights.back();
                        if (key == "pos") {
                            auto parsed = parse_float_tuple<3>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            light.pos = umbra::math::Vec3{(*parsed)[0], (*parsed)[1], (*parsed)[2]};
                        } else if (key == "color") {
                            auto parsed = parse_float_tuple<3>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            light.color = umbra::math::Vec3{(*parsed)[0], (*parsed)[1], (*parsed)[2]};
                        } else if (key == "intensity") {
                            if (auto r = parse_scalar(value, key, line_no, light.intensity); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "radius") {
                            if (auto r = parse_scalar(value, key, line_no, light.radius); !r) return std::unexpected(std::move(r.error()));
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [light]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }

                    case SectionKind::Slope: {
                        auto& slope = scene.slopes.back();
                        if (key == "a") {
                            auto parsed = parse_float_tuple<2>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            slope.a = umbra::math::Vec2{(*parsed)[0], (*parsed)[1]};
                        } else if (key == "b") {
                            auto parsed = parse_float_tuple<2>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            slope.b = umbra::math::Vec2{(*parsed)[0], (*parsed)[1]};
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [slope]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }

                    case SectionKind::Pillar: {
                        auto& pillar = scene.pillars.back();
                        if (key == "x") {
                            if (auto r = parse_scalar(value, key, line_no, pillar.x); !r) return std::unexpected(std::move(r.error()));
                        } else if (key == "z_layer") {
                            if (auto r = parse_scalar(value, key, line_no, pillar.z_layer); !r) return std::unexpected(std::move(r.error()));
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [pillar]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }

                    case SectionKind::Enemy: {
                        auto& enemy = scene.enemies.back();
                        if (key == "archetype") {
                            auto parsed = parse_string_value(value, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            enemy.archetype = std::move(*parsed);
                        } else if (key == "pos") {
                            auto parsed = parse_float_tuple<2>(value, key, line_no);
                            if (!parsed) {
                                return std::unexpected(std::move(parsed.error()));
                            }
                            enemy.pos = umbra::math::Vec2{(*parsed)[0], (*parsed)[1]};
                        } else if (key == "patrol_radius") {
                            if (auto r = parse_scalar(value, key, line_no, enemy.patrol_radius); !r) return std::unexpected(std::move(r.error()));
                        } else {
                            std::string msg{"unknown key '"};
                            msg.append(key);
                            msg.append("' in [enemy]");
                            return std::unexpected(make_line_error(line_no, msg));
                        }
                        break;
                    }
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        offset = nl + 1;
    }

    return scene;
}

std::expected<void, std::string> save_scene_file(const std::string& path,
                                                 const SceneDescriptor& scene) {
    if (path.empty()) {
        return std::unexpected("save_scene_file: empty path");
    }

    const std::filesystem::path target_path{path};
    std::error_code ec;
    if (const auto parent = target_path.parent_path(); !parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return std::unexpected("save_scene_file: failed to create parent directory: " + ec.message());
        }
    }

    const std::string payload = serialize_scene_text(scene);

    // Escrita atômica via arquivo temporário no mesmo diretório para evitar leituras parciais em hot-reload.
    std::filesystem::path temp_path = target_path;
    temp_path += ".tmp";

    {
        std::ofstream ofs(temp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return std::unexpected("save_scene_file: failed to open '" + temp_path.string() + "' for writing");
        }
        ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(temp_path, ec);
            return std::unexpected("save_scene_file: write error on '" + temp_path.string() + "'");
        }
    }

    std::filesystem::rename(temp_path, target_path, ec);
    if (ec) {
        std::error_code remove_ec;
        std::filesystem::remove(temp_path, remove_ec);
        return std::unexpected("save_scene_file: atomic rename failed for '" + path + "': " + ec.message());
    }

    return {};
}

std::expected<SceneDescriptor, std::string> load_scene_file(const std::string& path) {
    if (path.empty()) {
        return std::unexpected("load_scene_file: empty path");
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected("load_scene_file: failed to open '" + path + "'");
    }

    const std::string content{std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>()};
    if (ifs.bad()) {
        return std::unexpected("load_scene_file: read error on '" + path + "'");
    }

    return deserialize_scene_text(content);
}

TuningHotReloader::TuningHotReloader(std::filesystem::path scene_path) {
    watch(std::move(scene_path));
}

void TuningHotReloader::watch(std::filesystem::path scene_path) {
    path_ = std::move(scene_path);
    last_error_.clear();
    last_write_time_.reset();

    if (path_.empty()) {
        return;
    }

    std::error_code ec;
    const auto wt = std::filesystem::last_write_time(path_, ec);
    if (!ec) {
        last_write_time_ = wt;
    }
}

std::expected<bool, std::string> TuningHotReloader::poll(umbra::physics::SoTNTuning& out_tuning) {
    if (path_.empty()) {
        return false;
    }

    std::error_code ec;
    const auto current_time = std::filesystem::last_write_time(path_, ec);
    if (ec) {
        return false;
    }

    if (last_write_time_.has_value() && *last_write_time_ == current_time) {
        return false;
    }

    auto loaded = load_scene_file(path_.string());
    if (!loaded) {
        // Se o arquivo estiver temporariamente vazio durante escrita externa não-atômica,
        // mantém o baseline anterior para tentar novamente no próximo poll.
        std::error_code size_ec;
        const auto file_size = std::filesystem::file_size(path_, size_ec);
        if (size_ec || file_size > 0) {
            last_write_time_ = current_time;
        }
        last_error_ = loaded.error();
        return std::unexpected(last_error_);
    }

    out_tuning = loaded->tuning;
    last_write_time_ = current_time;
    ++reload_count_;
    last_error_.clear();
    return true;
}

std::expected<void, std::string> TuningHotReloader::force_reload(umbra::physics::SoTNTuning& out_tuning) {
    if (path_.empty()) {
        last_error_ = "TuningHotReloader::force_reload: no path configured";
        return std::unexpected(last_error_);
    }

    auto loaded = load_scene_file(path_.string());
    if (!loaded) {
        last_error_ = loaded.error();
        return std::unexpected(last_error_);
    }

    std::error_code ec;
    const auto current_time = std::filesystem::last_write_time(path_, ec);
    if (!ec) {
        last_write_time_ = current_time;
    }

    out_tuning = loaded->tuning;
    ++reload_count_;
    last_error_.clear();
    return {};
}

} // namespace umbra::scene
