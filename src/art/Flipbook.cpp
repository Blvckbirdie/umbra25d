#include "umbra/art/Flipbook.hpp"

#include "umbra/assets/PngCodec.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace umbra::art {

namespace {

std::atomic<std::uint64_t> g_next_flipbook_atlas_id{1u};

// =============================================================================
// Minimal Zero-Deps JSON Parser (Locale-Independent, No float from_chars)
// =============================================================================

enum class JsonKind : std::uint8_t {
    Null = 0u,
    Bool = 1u,
    Number = 2u,
    String = 3u,
    Array = 4u,
    Object = 5u
};

struct JsonValue {
    JsonKind kind = JsonKind::Null;
    bool bool_val = false;
    double num_val = 0.0;
    bool is_int = false;
    std::int64_t int_val = 0;
    std::string str_val{};
    std::vector<JsonValue> arr_val{};
    std::vector<std::pair<std::string, JsonValue>> obj_val{};

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        if (kind != JsonKind::Object) {
            return nullptr;
        }
        for (const auto& entry : obj_val) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }
};

void append_utf8_codepoint(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

[[nodiscard]] int hex_digit_value(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return static_cast<int>(ch - '0');
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + static_cast<int>(ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + static_cast<int>(ch - 'A');
    }
    return -1;
}

class JsonParser {
public:
    static constexpr std::size_t kMaxDepth = 64u;

    explicit JsonParser(std::string_view input) noexcept : text_(input) {
        // Strip optional UTF-8 BOM
        if (text_.size() >= 3u &&
            static_cast<unsigned char>(text_[0u]) == 0xEFu &&
            static_cast<unsigned char>(text_[1u]) == 0xBBu &&
            static_cast<unsigned char>(text_[2u]) == 0xBFu) {
            pos_ = 3u;
        }
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_root() {
        skip_ws();
        auto val = parse_value(0u);
        if (!val) {
            return val;
        }
        skip_ws();
        if (pos_ != text_.size()) {
            return std::unexpected("ERR_INVALID_SCHEMA: trailing characters after JSON root");
        }
        return val;
    }

private:
    void skip_ws() noexcept {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool consume_char(char expected) noexcept {
        if (pos_ < text_.size() && text_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_value(std::size_t depth) {
        if (depth >= kMaxDepth) {
            return std::unexpected("ERR_INVALID_SCHEMA: JSON nesting depth exceeded");
        }
        skip_ws();
        if (pos_ >= text_.size()) {
            return std::unexpected("ERR_INVALID_SCHEMA: unexpected end of JSON");
        }

        const char c = text_[pos_];
        if (c == '{') {
            return parse_object(depth + 1u);
        }
        if (c == '[') {
            return parse_array(depth + 1u);
        }
        if (c == '"') {
            auto s = parse_string();
            if (!s) {
                return std::unexpected(s.error());
            }
            JsonValue v{};
            v.kind = JsonKind::String;
            v.str_val = std::move(*s);
            return v;
        }
        if (c == 't') {
            if (text_.substr(pos_).starts_with("true")) {
                pos_ += 4u;
                JsonValue v{};
                v.kind = JsonKind::Bool;
                v.bool_val = true;
                return v;
            }
            return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON literal");
        }
        if (c == 'f') {
            if (text_.substr(pos_).starts_with("false")) {
                pos_ += 5u;
                JsonValue v{};
                v.kind = JsonKind::Bool;
                v.bool_val = false;
                return v;
            }
            return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON literal");
        }
        if (c == 'n') {
            if (text_.substr(pos_).starts_with("null")) {
                pos_ += 4u;
                JsonValue v{};
                v.kind = JsonKind::Null;
                return v;
            }
            return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON literal");
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number();
        }
        return std::unexpected("ERR_INVALID_SCHEMA: unexpected token in JSON");
    }

    [[nodiscard]] std::expected<std::string, std::string> parse_string() {
        if (!consume_char('"')) {
            return std::unexpected("ERR_INVALID_SCHEMA: expected '\"'");
        }
        std::string out;
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20u) {
                return std::unexpected("ERR_INVALID_SCHEMA: unescaped control character in JSON string");
            }
            if (c == '\\') {
                if (pos_ >= text_.size()) {
                    return std::unexpected("ERR_INVALID_SCHEMA: unterminated JSON escape");
                }
                const char esc = text_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0u;
                        if (!parse_hex4(cp)) {
                            return std::unexpected("ERR_INVALID_SCHEMA: invalid \\uXXXX escape");
                        }
                        // Handle UTF-16 surrogate pair if present
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            if (pos_ + 6u <= text_.size() && text_[pos_] == '\\' && text_[pos_ + 1u] == 'u') {
                                pos_ += 2u;
                                std::uint32_t low = 0u;
                                if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                                    return std::unexpected("ERR_INVALID_SCHEMA: invalid UTF-16 surrogate pair");
                                }
                                cp = 0x10000u + (((cp - 0xD800u) << 10u) | (low - 0xDC00u));
                            } else {
                                return std::unexpected("ERR_INVALID_SCHEMA: unpaired UTF-16 high surrogate");
                            }
                        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                            return std::unexpected("ERR_INVALID_SCHEMA: unpaired UTF-16 low surrogate");
                        }
                        append_utf8_codepoint(out, cp);
                        break;
                    }
                    default:
                        return std::unexpected("ERR_INVALID_SCHEMA: unknown JSON escape sequence");
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected("ERR_INVALID_SCHEMA: unterminated JSON string");
    }

    [[nodiscard]] bool parse_hex4(std::uint32_t& out_val) noexcept {
        if (pos_ + 4u > text_.size()) {
            return false;
        }
        std::uint32_t val = 0u;
        for (std::size_t i = 0u; i < 4u; ++i) {
            const int d = hex_digit_value(text_[pos_ + i]);
            if (d < 0) {
                return false;
            }
            val = (val << 4u) | static_cast<std::uint32_t>(d);
        }
        pos_ += 4u;
        out_val = val;
        return true;
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_number() {
        const std::size_t start = pos_;
        bool neg = false;
        if (pos_ < text_.size() && text_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= text_.size()) {
            return std::unexpected("ERR_INVALID_SCHEMA: incomplete JSON number");
        }
        if (text_[pos_] == '0') {
            ++pos_;
        } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON number");
        }

        bool is_float = false;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON fractional number");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return std::unexpected("ERR_INVALID_SCHEMA: invalid JSON exponent");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }

        const std::string token(text_.substr(start, pos_ - start));
        JsonValue v{};
        v.kind = JsonKind::Number;

        if (!is_float) {
            std::uint64_t mag = 0u;
            bool overflow = false;
            const std::size_t digits_start = neg ? 1u : 0u;
            for (std::size_t i = digits_start; i < token.size(); ++i) {
                const std::uint64_t digit = static_cast<std::uint64_t>(token[i] - '0');
                if (mag > (std::numeric_limits<std::uint64_t>::max() - digit) / 10u) {
                    overflow = true;
                    break;
                }
                mag = mag * 10u + digit;
            }
            if (!overflow) {
                if (!neg && mag <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    v.is_int = true;
                    v.int_val = static_cast<std::int64_t>(mag);
                    v.num_val = static_cast<double>(v.int_val);
                    return v;
                }
                constexpr std::uint64_t kMaxNegMag =
                    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1u;
                if (neg && mag <= kMaxNegMag) {
                    v.is_int = true;
                    v.int_val = (mag == kMaxNegMag)
                                    ? std::numeric_limits<std::int64_t>::min()
                                    : -static_cast<std::int64_t>(mag);
                    v.num_val = static_cast<double>(v.int_val);
                    return v;
                }
            }
        }

        std::istringstream iss(token);
        iss.imbue(std::locale::classic());
        double parsed = 0.0;
        iss >> parsed;
        if (iss.fail() || !std::isfinite(parsed)) {
            return std::unexpected("ERR_INVALID_SCHEMA: non-finite JSON number");
        }
        v.num_val = parsed;
        return v;
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_array(std::size_t depth) {
        if (!consume_char('[')) {
            return std::unexpected("ERR_INVALID_SCHEMA: expected '['");
        }
        JsonValue arr{};
        arr.kind = JsonKind::Array;
        skip_ws();
        if (consume_char(']')) {
            return arr;
        }
        for (;;) {
            auto elem = parse_value(depth);
            if (!elem) {
                return elem;
            }
            arr.arr_val.push_back(std::move(*elem));
            skip_ws();
            if (consume_char(']')) {
                return arr;
            }
            if (!consume_char(',')) {
                return std::unexpected("ERR_INVALID_SCHEMA: expected ',' or ']' in JSON array");
            }
        }
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_object(std::size_t depth) {
        if (!consume_char('{')) {
            return std::unexpected("ERR_INVALID_SCHEMA: expected '{'");
        }
        JsonValue obj{};
        obj.kind = JsonKind::Object;
        skip_ws();
        if (consume_char('}')) {
            return obj;
        }
        for (;;) {
            skip_ws();
            auto key = parse_string();
            if (!key) {
                return std::unexpected(key.error());
            }
            skip_ws();
            if (!consume_char(':')) {
                return std::unexpected("ERR_INVALID_SCHEMA: expected ':' in JSON object");
            }
            auto val = parse_value(depth);
            if (!val) {
                return val;
            }
            obj.obj_val.emplace_back(std::move(*key), std::move(*val));
            skip_ws();
            if (consume_char('}')) {
                return obj;
            }
            if (!consume_char(',')) {
                return std::unexpected("ERR_INVALID_SCHEMA: expected ',' or '}' in JSON object");
            }
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0u;
};

[[nodiscard]] bool json_to_u32(const JsonValue& v, std::uint32_t& out) noexcept {
    if (v.kind != JsonKind::Number) {
        return false;
    }
    if (v.is_int) {
        if (v.int_val < 0 || v.int_val > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
            return false;
        }
        out = static_cast<std::uint32_t>(v.int_val);
        return true;
    }
    if (!std::isfinite(v.num_val) || v.num_val < 0.0 ||
        v.num_val > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        return false;
    }
    const double floored = std::floor(v.num_val);
    if (std::fabs(v.num_val - floored) > 1e-9) {
        return false;
    }
    out = static_cast<std::uint32_t>(floored);
    return true;
}

[[nodiscard]] bool json_to_f32(const JsonValue& v, float& out) noexcept {
    if (v.kind != JsonKind::Number || !std::isfinite(v.num_val)) {
        return false;
    }
    const float f = static_cast<float>(v.num_val);
    if (!std::isfinite(f)) {
        return false;
    }
    out = f;
    return true;
}

[[nodiscard]] bool json_to_u32_pair(const JsonValue& v, std::uint32_t& a, std::uint32_t& b) noexcept {
    if (v.kind != JsonKind::Array || v.arr_val.size() != 2u) {
        return false;
    }
    return json_to_u32(v.arr_val[0u], a) && json_to_u32(v.arr_val[1u], b);
}

[[nodiscard]] bool json_to_vec2(const JsonValue& v, math::Vec2& out) noexcept {
    if (v.kind != JsonKind::Array || v.arr_val.size() != 2u) {
        return false;
    }
    return json_to_f32(v.arr_val[0u], out.x) && json_to_f32(v.arr_val[1u], out.y);
}

[[nodiscard]] bool json_to_pixel_rect(const JsonValue& v, PixelRect& out) noexcept {
    if (v.kind != JsonKind::Array || v.arr_val.size() != 4u) {
        return false;
    }
    return json_to_u32(v.arr_val[0u], out.x) &&
           json_to_u32(v.arr_val[1u], out.y) &&
           json_to_u32(v.arr_val[2u], out.w) &&
           json_to_u32(v.arr_val[3u], out.h);
}

void write_json_string(std::ostringstream& out, std::string_view text) {
    out << '"';
    for (char ch : text) {
        const auto uch = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (uch < 0x20u) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out << "\\u00" << kHex[(uch >> 4u) & 0xFu] << kHex[uch & 0xFu];
                } else {
                    out << ch;
                }
                break;
        }
    }
    out << '"';
}

[[nodiscard]] float sanitize_float(float v) noexcept {
    return std::isfinite(v) ? v : 0.0f;
}

} // namespace

// =============================================================================
// Atlas Loading (Direct RGBA8 — <= 2048x2048)
// =============================================================================

std::uint64_t next_flipbook_atlas_id() noexcept {
    return g_next_flipbook_atlas_id.fetch_add(1u, std::memory_order_relaxed);
}

std::expected<FlipbookAtlas, std::string> create_flipbook_atlas_rgba8(
    std::uint32_t width,
    std::uint32_t height,
    std::vector<std::uint8_t> albedo_rgba8) {
    if (width == 0u || height == 0u) {
        return std::unexpected("ERR_ATLAS_INVALID: atlas dimensions must be greater than zero");
    }
    if (width > kMaxFlipbookAtlasDimension || height > kMaxFlipbookAtlasDimension) {
        return std::unexpected(
            "ERR_ATLAS_TOO_LARGE: atlas dimensions (" + std::to_string(width) + "x" +
            std::to_string(height) + ") exceed 2048x2048 limit");
    }
    const std::size_t expected =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    if (albedo_rgba8.size() != expected) {
        return std::unexpected(
            "ERR_ATLAS_INVALID: albedo RGBA8 byte size (" + std::to_string(albedo_rgba8.size()) +
            ") does not match expected " + std::to_string(expected));
    }

    FlipbookAtlas atlas{};
    atlas.atlas_id = next_flipbook_atlas_id();
    atlas.content_version = 1u;
    atlas.width = width;
    atlas.height = height;
    atlas.albedo_rgba8 = std::move(albedo_rgba8);
    return atlas;
}

std::expected<FlipbookAtlas, std::string> load_flipbook_atlas_png(
    const std::string& albedo_png,
    const std::string& normal_png,
    const std::string& drmo_png,
    const std::string& emissive_png) {
    if (albedo_png.empty()) {
        return std::unexpected("ERR_ATLAS_INVALID: albedo PNG path is empty");
    }

    auto albedo_img = assets::load_png_file(albedo_png);
    if (!albedo_img) {
        return std::unexpected("ERR_ATLAS_INVALID: failed to load albedo PNG: " + albedo_img.error());
    }

    auto atlas_res = create_flipbook_atlas_rgba8(
        albedo_img->width,
        albedo_img->height,
        std::move(albedo_img->pixels));
    if (!atlas_res) {
        return atlas_res;
    }

    FlipbookAtlas atlas = std::move(*atlas_res);
    const std::size_t expected =
        static_cast<std::size_t>(atlas.width) * static_cast<std::size_t>(atlas.height) * 4u;

    auto load_companion = [&](const std::string& path,
                              const char* label,
                              std::vector<std::uint8_t>& out_buf) -> std::expected<void, std::string> {
        if (path.empty()) {
            return {};
        }
        auto img = assets::load_png_file(path);
        if (!img) {
            return std::unexpected(
                std::string("ERR_ATLAS_INVALID: failed to load ") + label + " PNG: " + img.error());
        }
        if (img->width != atlas.width || img->height != atlas.height || img->pixels.size() != expected) {
            return std::unexpected(
                std::string("ERR_ATLAS_INVALID: ") + label + " map dimensions (" +
                std::to_string(img->width) + "x" + std::to_string(img->height) +
                ") do not match albedo atlas (" + std::to_string(atlas.width) + "x" +
                std::to_string(atlas.height) + ")");
        }
        out_buf = std::move(img->pixels);
        return {};
    };

    if (auto r = load_companion(normal_png, "normal", atlas.normal_rgba8); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = load_companion(drmo_png, "drmo", atlas.drmo_rgba8); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = load_companion(emissive_png, "emissive", atlas.emissive_rgba8); !r) {
        return std::unexpected(r.error());
    }

    return atlas;
}

// =============================================================================
// Sidecar JSON Contract & Validation
// =============================================================================

std::string_view flipbook_loop_mode_name(FlipbookLoopMode mode) noexcept {
    switch (mode) {
        case FlipbookLoopMode::Loop:
            return "loop";
        case FlipbookLoopMode::Once:
            return "once";
        case FlipbookLoopMode::PingPong:
            return "ping_pong";
    }
    return "once";
}

std::optional<FlipbookLoopMode> parse_flipbook_loop_mode(std::string_view s) noexcept {
    if (s == "loop") {
        return FlipbookLoopMode::Loop;
    }
    if (s == "once") {
        return FlipbookLoopMode::Once;
    }
    if (s == "ping_pong") {
        return FlipbookLoopMode::PingPong;
    }
    return std::nullopt;
}

std::expected<void, std::string> validate_flipbook_clip(
    const FlipbookClip& clip,
    std::uint32_t atlas_w,
    std::uint32_t atlas_h) {
    if (clip.version != kFlipbookSidecarVersion) {
        return std::unexpected(
            "ERR_INVALID_SCHEMA: unsupported flipbook sidecar version " +
            std::to_string(clip.version));
    }
    if (clip.clip_name.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: clip name is empty");
    }
    if (clip.subject.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: subject is empty");
    }
    if (clip.movement.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: movement is empty");
    }
    if (clip.control.empty()) {
        return std::unexpected("ERR_MISSING_CONTROL: clip must declare its triggering control");
    }
    if (clip.canvas_width == 0u || clip.canvas_height == 0u) {
        return std::unexpected("ERR_INVALID_SCHEMA: canvas dimensions must be non-zero");
    }
    if (!std::isfinite(clip.pivot.x) || !std::isfinite(clip.pivot.y)) {
        return std::unexpected("ERR_INVALID_SCHEMA: pivot coordinates must be finite");
    }
    if (clip.frames.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: clip must contain at least one frame");
    }

    const std::uint32_t eff_aw = atlas_w > 0u ? atlas_w : clip.atlas_width;
    const std::uint32_t eff_ah = atlas_h > 0u ? atlas_h : clip.atlas_height;
    const bool check_atlas = (eff_aw > 0u || eff_ah > 0u);
    if (check_atlas) {
        if (eff_aw == 0u || eff_ah == 0u ||
            eff_aw > kMaxFlipbookAtlasDimension || eff_ah > kMaxFlipbookAtlasDimension) {
            return std::unexpected(
                "ERR_FRAME_OUT_OF_ATLAS: atlas dimensions (" + std::to_string(eff_aw) + "x" +
                std::to_string(eff_ah) + ") exceed 2048x2048 or are invalid");
        }
    }

    for (std::size_t i = 0u; i < clip.frames.size(); ++i) {
        const FlipbookFrame& f = clip.frames[i];
        if (f.duration_ticks == 0u) {
            return std::unexpected(
                "ERR_INVALID_DURATION: frame " + std::to_string(i) + " has duration_ticks == 0");
        }
        if (f.atlas_rect.w != clip.canvas_width || f.atlas_rect.h != clip.canvas_height ||
            (f.canvas_w != 0u && f.canvas_w != clip.canvas_width) ||
            (f.canvas_h != 0u && f.canvas_h != clip.canvas_height)) {
            return std::unexpected(
                "ERR_UNLOCKED_PROPORTION: frame " + std::to_string(i) +
                " dimensions do not match clip canvas (" + std::to_string(clip.canvas_width) +
                "x" + std::to_string(clip.canvas_height) + ")");
        }
        if (check_atlas) {
            const std::uint64_t right =
                static_cast<std::uint64_t>(f.atlas_rect.x) + static_cast<std::uint64_t>(f.atlas_rect.w);
            const std::uint64_t bottom =
                static_cast<std::uint64_t>(f.atlas_rect.y) + static_cast<std::uint64_t>(f.atlas_rect.h);
            if (right > static_cast<std::uint64_t>(eff_aw) ||
                bottom > static_cast<std::uint64_t>(eff_ah)) {
                return std::unexpected(
                    "ERR_FRAME_OUT_OF_ATLAS: frame " + std::to_string(i) +
                    " rect exceeds atlas bounds (" + std::to_string(eff_aw) + "x" +
                    std::to_string(eff_ah) + ")");
            }
        }

        for (const FlipbookEvent& ev : f.events) {
            if (ev.name.empty()) {
                return std::unexpected(
                    "ERR_UNNAMED_ENTRY: unnamed event on frame " + std::to_string(i));
            }
        }
        for (const FlipbookSocket& sock : f.sockets) {
            if (sock.name.empty()) {
                return std::unexpected(
                    "ERR_UNNAMED_ENTRY: unnamed socket on frame " + std::to_string(i));
            }
            if (!std::isfinite(sock.canvas_px.x) || !std::isfinite(sock.canvas_px.y)) {
                return std::unexpected(
                    "ERR_INVALID_SCHEMA: non-finite socket coordinate on frame " + std::to_string(i));
            }
        }
        for (const FlipbookHurtRegion& reg : f.hurt_regions) {
            if (reg.id.empty()) {
                return std::unexpected(
                    "ERR_UNNAMED_ENTRY: unnamed hurt_region on frame " + std::to_string(i));
            }
            if (reg.canvas_rect.w == 0u || reg.canvas_rect.h == 0u) {
                return std::unexpected(
                    "ERR_UNNAMED_ENTRY: zero-area hurt_region '" + reg.id +
                    "' on frame " + std::to_string(i));
            }
            const std::uint64_t reg_r =
                static_cast<std::uint64_t>(reg.canvas_rect.x) + static_cast<std::uint64_t>(reg.canvas_rect.w);
            const std::uint64_t reg_b =
                static_cast<std::uint64_t>(reg.canvas_rect.y) + static_cast<std::uint64_t>(reg.canvas_rect.h);
            if (reg_r > static_cast<std::uint64_t>(clip.canvas_width) ||
                reg_b > static_cast<std::uint64_t>(clip.canvas_height)) {
                return std::unexpected(
                    "ERR_UNNAMED_ENTRY: hurt_region '" + reg.id +
                    "' out of canvas bounds on frame " + std::to_string(i));
            }
        }
    }

    return {};
}

void recompute_flipbook_uvs(FlipbookClip& clip, std::uint32_t atlas_w, std::uint32_t atlas_h) noexcept {
    if (atlas_w == 0u || atlas_h == 0u) {
        return;
    }
    clip.atlas_width = atlas_w;
    clip.atlas_height = atlas_h;
    const float inv_w = 1.0f / static_cast<float>(atlas_w);
    const float inv_h = 1.0f / static_cast<float>(atlas_h);

    for (FlipbookFrame& f : clip.frames) {
        f.uv.u = static_cast<float>(f.atlas_rect.x) * inv_w;
        f.uv.v = static_cast<float>(f.atlas_rect.y) * inv_h;
        f.uv.w = static_cast<float>(f.atlas_rect.w) * inv_w;
        f.uv.h = static_cast<float>(f.atlas_rect.h) * inv_h;
        if (f.canvas_w == 0u) {
            f.canvas_w = clip.canvas_width;
        }
        if (f.canvas_h == 0u) {
            f.canvas_h = clip.canvas_height;
        }
    }
}

std::expected<FlipbookClip, std::string> load_flipbook_sidecar_json(
    std::string_view json_text,
    std::uint32_t atlas_w,
    std::uint32_t atlas_h) {
    JsonParser parser(json_text);
    auto root_res = parser.parse_root();
    if (!root_res) {
        return std::unexpected(root_res.error());
    }
    const JsonValue& root = *root_res;
    if (root.kind != JsonKind::Object) {
        return std::unexpected("ERR_INVALID_SCHEMA: flipbook sidecar root must be a JSON object");
    }

    FlipbookClip clip{};
    clip.version = 0u;

    if (const JsonValue* v = root.find("version")) {
        if (!json_to_u32(*v, clip.version)) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'version' must be a non-negative integer");
        }
    }

    auto read_string = [&](std::string_view key, std::string& dst, bool required_type) -> std::expected<void, std::string> {
        if (const JsonValue* v = root.find(key)) {
            if (v->kind != JsonKind::String) {
                return std::unexpected("ERR_INVALID_SCHEMA: field '" + std::string(key) + "' must be a string");
            }
            dst = v->str_val;
        } else if (required_type) {
            dst.clear();
        }
        return {};
    };

    if (auto r = read_string("clip", clip.clip_name, true); !r) return std::unexpected(r.error());
    if (auto r = read_string("subject", clip.subject, true); !r) return std::unexpected(r.error());
    if (auto r = read_string("movement", clip.movement, true); !r) return std::unexpected(r.error());
    if (auto r = read_string("control", clip.control, false); !r) return std::unexpected(r.error());
    if (auto r = read_string("atlas", clip.atlas_path, false); !r) return std::unexpected(r.error());

    if (const JsonValue* as = root.find("atlas_size")) {
        if (!json_to_u32_pair(*as, clip.atlas_width, clip.atlas_height)) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'atlas_size' must be [width, height]");
        }
    }

    if (const JsonValue* cv = root.find("canvas")) {
        if (!json_to_u32_pair(*cv, clip.canvas_width, clip.canvas_height)) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'canvas' must be [width, height]");
        }
    }

    if (const JsonValue* pv = root.find("pivot")) {
        if (!json_to_vec2(*pv, clip.pivot)) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'pivot' must be [px, py]");
        }
    }

    if (const JsonValue* lp = root.find("loop")) {
        if (lp->kind != JsonKind::String) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'loop' must be a string");
        }
        const auto parsed_loop = parse_flipbook_loop_mode(lp->str_val);
        if (!parsed_loop) {
            return std::unexpected("ERR_INVALID_SCHEMA: unsupported loop mode '" + lp->str_val + "'");
        }
        clip.loop = *parsed_loop;
    }

    if (const JsonValue* frames_val = root.find("frames")) {
        if (frames_val->kind != JsonKind::Array) {
            return std::unexpected("ERR_INVALID_SCHEMA: 'frames' must be an array");
        }
        clip.frames.reserve(frames_val->arr_val.size());

        for (std::size_t i = 0u; i < frames_val->arr_val.size(); ++i) {
            const JsonValue& fv = frames_val->arr_val[i];
            if (fv.kind != JsonKind::Object) {
                return std::unexpected("ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " must be an object");
            }

            FlipbookFrame frame{};
            if (const JsonValue* rect_v = fv.find("rect")) {
                if (!json_to_pixel_rect(*rect_v, frame.atlas_rect)) {
                    return std::unexpected(
                        "ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " 'rect' must be [x, y, w, h]");
                }
            } else {
                return std::unexpected("ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " missing 'rect'");
            }

            if (const JsonValue* dur_v = fv.find("duration_ticks")) {
                if (!json_to_u32(*dur_v, frame.duration_ticks)) {
                    return std::unexpected(
                        "ERR_INVALID_DURATION: frame " + std::to_string(i) + " 'duration_ticks' must be a positive integer");
                }
            } else {
                frame.duration_ticks = 0u;
            }

            if (const JsonValue* fcv = fv.find("canvas")) {
                if (!json_to_u32_pair(*fcv, frame.canvas_w, frame.canvas_h)) {
                    return std::unexpected(
                        "ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " 'canvas' must be [w, h]");
                }
            } else {
                frame.canvas_w = frame.atlas_rect.w;
                frame.canvas_h = frame.atlas_rect.h;
            }

            if (const JsonValue* evs = fv.find("events")) {
                if (evs->kind != JsonKind::Array) {
                    return std::unexpected(
                        "ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " 'events' must be an array");
                }
                frame.events.reserve(evs->arr_val.size());
                for (const JsonValue& ev_v : evs->arr_val) {
                    FlipbookEvent ev{};
                    if (ev_v.kind == JsonKind::Object) {
                        if (const JsonValue* nv = ev_v.find("name"); nv != nullptr && nv->kind == JsonKind::String) {
                            ev.name = nv->str_val;
                        }
                    } else if (ev_v.kind == JsonKind::String) {
                        ev.name = ev_v.str_val;
                    } else {
                        return std::unexpected(
                            "ERR_INVALID_SCHEMA: invalid event entry on frame " + std::to_string(i));
                    }
                    frame.events.push_back(std::move(ev));
                }
            }

            if (const JsonValue* socks = fv.find("sockets")) {
                if (socks->kind == JsonKind::Object) {
                    frame.sockets.reserve(socks->obj_val.size());
                    for (const auto& entry : socks->obj_val) {
                        FlipbookSocket sock{};
                        sock.name = entry.first;
                        if (!json_to_vec2(entry.second, sock.canvas_px)) {
                            return std::unexpected(
                                "ERR_INVALID_SCHEMA: socket '" + entry.first + "' on frame " +
                                std::to_string(i) + " must be [x, y]");
                        }
                        frame.sockets.push_back(std::move(sock));
                    }
                } else if (socks->kind == JsonKind::Array) {
                    frame.sockets.reserve(socks->arr_val.size());
                    for (const JsonValue& sv : socks->arr_val) {
                        if (sv.kind != JsonKind::Object) {
                            return std::unexpected(
                                "ERR_INVALID_SCHEMA: socket entry on frame " + std::to_string(i) + " must be an object");
                        }
                        FlipbookSocket sock{};
                        if (const JsonValue* nv = sv.find("name"); nv != nullptr && nv->kind == JsonKind::String) {
                            sock.name = nv->str_val;
                        }
                        const JsonValue* pv2 = sv.find("pos");
                        if (pv2 == nullptr) {
                            pv2 = sv.find("canvas_px");
                        }
                        if (pv2 == nullptr || !json_to_vec2(*pv2, sock.canvas_px)) {
                            return std::unexpected(
                                "ERR_INVALID_SCHEMA: socket on frame " + std::to_string(i) + " missing [x, y] pos");
                        }
                        frame.sockets.push_back(std::move(sock));
                    }
                } else {
                    return std::unexpected(
                        "ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " 'sockets' must be an object");
                }
            }

            if (const JsonValue* regs = fv.find("hurt_regions")) {
                if (regs->kind != JsonKind::Array) {
                    return std::unexpected(
                        "ERR_INVALID_SCHEMA: frame " + std::to_string(i) + " 'hurt_regions' must be an array");
                }
                frame.hurt_regions.reserve(regs->arr_val.size());
                for (const JsonValue& rv : regs->arr_val) {
                    if (rv.kind != JsonKind::Object) {
                        return std::unexpected(
                            "ERR_INVALID_SCHEMA: hurt_region on frame " + std::to_string(i) + " must be an object");
                    }
                    FlipbookHurtRegion reg{};
                    if (const JsonValue* idv = rv.find("id"); idv != nullptr && idv->kind == JsonKind::String) {
                        reg.id = idv->str_val;
                    }
                    if (const JsonValue* rrect = rv.find("rect")) {
                        if (!json_to_pixel_rect(*rrect, reg.canvas_rect)) {
                            return std::unexpected(
                                "ERR_INVALID_SCHEMA: hurt_region 'rect' on frame " + std::to_string(i) +
                                " must be [x, y, w, h]");
                        }
                    } else {
                        return std::unexpected(
                            "ERR_INVALID_SCHEMA: hurt_region on frame " + std::to_string(i) + " missing 'rect'");
                    }
                    const JsonValue* wp = rv.find("weak_point");
                    if (wp == nullptr) {
                        wp = rv.find("is_weak_point");
                    }
                    if (wp != nullptr) {
                        if (wp->kind != JsonKind::Bool) {
                            return std::unexpected(
                                "ERR_INVALID_SCHEMA: hurt_region 'weak_point' must be boolean");
                        }
                        reg.is_weak_point = wp->bool_val;
                    }
                    frame.hurt_regions.push_back(std::move(reg));
                }
            }

            clip.frames.push_back(std::move(frame));
        }
    }

    const std::uint32_t eff_aw = atlas_w > 0u ? atlas_w : clip.atlas_width;
    const std::uint32_t eff_ah = atlas_h > 0u ? atlas_h : clip.atlas_height;

    if (auto valid = validate_flipbook_clip(clip, eff_aw, eff_ah); !valid) {
        return std::unexpected(valid.error());
    }

    if (eff_aw > 0u && eff_ah > 0u) {
        recompute_flipbook_uvs(clip, eff_aw, eff_ah);
    }

    return clip;
}

std::expected<FlipbookClip, std::string> load_flipbook_sidecar_file(
    const std::string& path,
    std::uint32_t atlas_w,
    std::uint32_t atlas_h) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        return std::unexpected("ERR_IO: failed to open flipbook sidecar file: " + path);
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    if (in.bad()) {
        return std::unexpected("ERR_IO: failed while reading flipbook sidecar file: " + path);
    }
    return load_flipbook_sidecar_json(buf.str(), atlas_w, atlas_h);
}

std::string serialize_flipbook_sidecar_json(const FlipbookClip& clip) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(6);

    out << "{\n";
    out << "  \"version\": " << clip.version << ",\n";
    out << "  \"clip\": ";
    write_json_string(out, clip.clip_name);
    out << ",\n";
    out << "  \"subject\": ";
    write_json_string(out, clip.subject);
    out << ",\n";
    out << "  \"movement\": ";
    write_json_string(out, clip.movement);
    out << ",\n";
    out << "  \"control\": ";
    write_json_string(out, clip.control);
    out << ",\n";
    out << "  \"atlas\": ";
    write_json_string(out, clip.atlas_path);
    out << ",\n";
    if (clip.atlas_width > 0u && clip.atlas_height > 0u) {
        out << "  \"atlas_size\": [" << clip.atlas_width << ", " << clip.atlas_height << "],\n";
    }
    out << "  \"canvas\": [" << clip.canvas_width << ", " << clip.canvas_height << "],\n";
    out << "  \"pivot\": [" << sanitize_float(clip.pivot.x) << ", " << sanitize_float(clip.pivot.y) << "],\n";
    out << "  \"loop\": ";
    write_json_string(out, flipbook_loop_mode_name(clip.loop));
    out << ",\n";
    out << "  \"frames\": [\n";

    for (std::size_t i = 0u; i < clip.frames.size(); ++i) {
        const FlipbookFrame& f = clip.frames[i];
        out << "    {\n";
        out << "      \"rect\": [" << f.atlas_rect.x << ", " << f.atlas_rect.y << ", "
            << f.atlas_rect.w << ", " << f.atlas_rect.h << "],\n";
        out << "      \"duration_ticks\": " << f.duration_ticks << ",\n";

        out << "      \"events\": [";
        for (std::size_t e = 0u; e < f.events.size(); ++e) {
            if (e > 0u) {
                out << ", ";
            }
            out << "{\"name\": ";
            write_json_string(out, f.events[e].name);
            out << "}";
        }
        out << "],\n";

        out << "      \"sockets\": {";
        for (std::size_t s = 0u; s < f.sockets.size(); ++s) {
            if (s > 0u) {
                out << ", ";
            }
            write_json_string(out, f.sockets[s].name);
            out << ": [" << sanitize_float(f.sockets[s].canvas_px.x) << ", "
                << sanitize_float(f.sockets[s].canvas_px.y) << "]";
        }
        out << "},\n";

        out << "      \"hurt_regions\": [";
        for (std::size_t r = 0u; r < f.hurt_regions.size(); ++r) {
            const FlipbookHurtRegion& reg = f.hurt_regions[r];
            if (r > 0u) {
                out << ", ";
            }
            out << "{\"id\": ";
            write_json_string(out, reg.id);
            out << ", \"rect\": [" << reg.canvas_rect.x << ", " << reg.canvas_rect.y << ", "
                << reg.canvas_rect.w << ", " << reg.canvas_rect.h << "]"
                << ", \"weak_point\": " << (reg.is_weak_point ? "true" : "false") << "}";
        }
        out << "]\n";

        out << "    }";
        if (i + 1u < clip.frames.size()) {
            out << ',';
        }
        out << '\n';
    }

    out << "  ]\n";
    out << "}\n";
    return out.str();
}

// =============================================================================
// FlipbookPlayer (120 Hz Deterministic, Zero-Alloc tick())
// =============================================================================

void FlipbookPlayer::play(const FlipbookClip& clip, bool restart) noexcept {
    if (!restart && clip_ == &clip && playing_) {
        return;
    }
    clip_ = &clip;
    frame_index_ = 0u;
    tick_accum_ = 0.0;
    ping_pong_dir_ = 1;
    playing_ = !clip.frames.empty();
    paused_ = false;
    finished_ = clip.frames.empty();
    entered_current_frame_ = false;
    clear_fired_events();
}

void FlipbookPlayer::pause() noexcept {
    paused_ = true;
}

void FlipbookPlayer::resume() noexcept {
    paused_ = false;
}

void FlipbookPlayer::set_speed(float scale) noexcept {
    if (!std::isfinite(scale) || scale < 0.0f) {
        speed_ = 0.0f;
    } else {
        speed_ = scale;
    }
}

void FlipbookPlayer::emit_frame_events(const FlipbookFrame& frame) noexcept {
    for (const FlipbookEvent& ev : frame.events) {
        if (fired_event_count_ >= kMaxEventsPerTick) {
            break;
        }
        fired_events_[fired_event_count_] = std::string_view(ev.name);
        ++fired_event_count_;
    }
}

void FlipbookPlayer::step_to_next_frame() noexcept {
    const auto count = static_cast<std::uint32_t>(clip_->frames.size());
    switch (clip_->loop) {
        case FlipbookLoopMode::Once: {
            if (frame_index_ + 1u >= count) {
                frame_index_ = count - 1u;
                finished_ = true;
                tick_accum_ = 0.0;
                return;
            }
            ++frame_index_;
            emit_frame_events(clip_->frames[frame_index_]);
            break;
        }
        case FlipbookLoopMode::Loop: {
            frame_index_ = (frame_index_ + 1u) % count;
            emit_frame_events(clip_->frames[frame_index_]);
            break;
        }
        case FlipbookLoopMode::PingPong: {
            if (count == 1u) {
                frame_index_ = 0u;
                emit_frame_events(clip_->frames[0u]);
                return;
            }
            if (ping_pong_dir_ >= 0) {
                if (frame_index_ + 1u < count) {
                    ++frame_index_;
                } else {
                    ping_pong_dir_ = -1;
                    --frame_index_;
                }
            } else {
                if (frame_index_ > 0u) {
                    --frame_index_;
                } else {
                    ping_pong_dir_ = 1;
                    ++frame_index_;
                }
            }
            emit_frame_events(clip_->frames[frame_index_]);
            break;
        }
    }
}

void FlipbookPlayer::tick() noexcept {
    clear_fired_events();
    if (!playing_ || paused_ || finished_ || clip_ == nullptr || clip_->frames.empty()) {
        return;
    }

    if (!entered_current_frame_) {
        entered_current_frame_ = true;
        emit_frame_events(clip_->frames[frame_index_]);
    }

    if (speed_ <= 0.0f) {
        return;
    }

    tick_accum_ += static_cast<double>(speed_);
    while (!finished_) {
        const std::uint32_t dur = std::max<std::uint32_t>(clip_->frames[frame_index_].duration_ticks, 1u);
        const auto dur_d = static_cast<double>(dur);
        if (tick_accum_ < dur_d) {
            break;
        }
        tick_accum_ -= dur_d;
        step_to_next_frame();
    }
}

const FlipbookFrame& FlipbookPlayer::current_frame() const noexcept {
    static const FlipbookFrame kEmpty{};
    if (clip_ == nullptr || clip_->frames.empty()) {
        return kEmpty;
    }
    const std::size_t idx = frame_index_ < clip_->frames.size()
                                ? static_cast<std::size_t>(frame_index_)
                                : clip_->frames.size() - 1u;
    return clip_->frames[idx];
}

// =============================================================================
// Pivot, Socket & Localized Damage Resolution (S0-S4, Zero-Alloc)
// =============================================================================

math::Vec2 flipbook_world_center(
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    math::Vec2 pivot,
    bool flip_x) noexcept {
    const float eff_px = flip_x ? (1.0f - pivot.x) : pivot.x;
    return {
        world_pivot_pos.x + (0.5f - eff_px) * world_size.x,
        world_pivot_pos.y + (pivot.y - 0.5f) * world_size.y
    };
}

math::Vec2 flipbook_canvas_px_to_world(
    const FlipbookClip& clip,
    math::Vec2 canvas_px,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept {
    if (clip.canvas_width == 0u || clip.canvas_height == 0u) {
        return world_pivot_pos;
    }
    const float cw = static_cast<float>(clip.canvas_width);
    const float ch = static_cast<float>(clip.canvas_height);
    const float eff_cx = flip_x ? (cw - canvas_px.x) : canvas_px.x;
    const float eff_nx = eff_cx / cw;
    const float ny = canvas_px.y / ch;

    const math::Vec2 center = flipbook_world_center(world_pivot_pos, world_size, clip.pivot, flip_x);
    return {
        center.x + (eff_nx - 0.5f) * world_size.x,
        center.y + (0.5f - ny) * world_size.y
    };
}

math::Vec2 flipbook_world_to_canvas_px(
    const FlipbookClip& clip,
    math::Vec2 world_pos,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept {
    if (clip.canvas_width == 0u || clip.canvas_height == 0u ||
        std::fabs(world_size.x) <= 1e-6f || std::fabs(world_size.y) <= 1e-6f) {
        return {0.0f, 0.0f};
    }
    const math::Vec2 center = flipbook_world_center(world_pivot_pos, world_size, clip.pivot, flip_x);
    const float eff_nx = 0.5f + (world_pos.x - center.x) / world_size.x;
    const float ny = 0.5f - (world_pos.y - center.y) / world_size.y;
    const float nx = flip_x ? (1.0f - eff_nx) : eff_nx;

    return {
        nx * static_cast<float>(clip.canvas_width),
        ny * static_cast<float>(clip.canvas_height)
    };
}

std::optional<math::Vec2> resolve_flipbook_socket_world(
    const FlipbookClip& clip,
    const FlipbookFrame& frame,
    std::string_view socket_name,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept {
    for (const FlipbookSocket& sock : frame.sockets) {
        if (sock.name == socket_name) {
            return flipbook_canvas_px_to_world(clip, sock.canvas_px, world_pivot_pos, world_size, flip_x);
        }
    }
    return std::nullopt;
}

BloodSeverity resolve_blood_severity(
    BloodSeverity base,
    BloodAccessibility accessibility) noexcept {
    if (accessibility == BloodAccessibility::Off) {
        return BloodSeverity::S0_None;
    }
    if (accessibility == BloodAccessibility::Full) {
        return base;
    }
    // Reduced mode: suppress S1 -> S0, cap S4 -> S2, keep S2 and S3.
    switch (base) {
        case BloodSeverity::S0_None:
        case BloodSeverity::S1_Light:
            return BloodSeverity::S0_None;
        case BloodSeverity::S2_Heavy:
            return BloodSeverity::S2_Heavy;
        case BloodSeverity::S3_Major:
            return BloodSeverity::S3_Major;
        case BloodSeverity::S4_Climax:
            return BloodSeverity::S2_Heavy;
    }
    return BloodSeverity::S0_None;
}

std::uint32_t blood_particle_budget(
    BloodSeverity effective,
    BloodAccessibility accessibility) noexcept {
    if (accessibility == BloodAccessibility::Off) {
        return 0u;
    }

    const BloodSeverity resolved = resolve_blood_severity(effective, accessibility);
    std::uint32_t full_budget = 0u;
    switch (resolved) {
        case BloodSeverity::S0_None:   full_budget = 0u;  break;
        case BloodSeverity::S1_Light:  full_budget = 6u;  break;
        case BloodSeverity::S2_Heavy:  full_budget = 11u; break;
        case BloodSeverity::S3_Major:  full_budget = 18u; break;
        case BloodSeverity::S4_Climax: full_budget = 28u; break;
    }

    if (full_budget == 0u || accessibility == BloodAccessibility::Full) {
        return full_budget;
    }

    // Reduced mode: -70% particles (30% retained), rounded, minimum 1 for S2/S3.
    const long reduced = std::lround(static_cast<double>(full_budget) * 0.30);
    return reduced > 1L ? static_cast<std::uint32_t>(reduced) : 1u;
}

std::optional<LocalizedDamageEvent> resolve_localized_hit(
    const FlipbookClip& clip,
    const FlipbookFrame& frame,
    math::Vec2 target_world_pivot,
    math::Vec2 target_world_size,
    bool target_flip_x,
    const LocalizedHitInput& hit) noexcept {
    if (frame.hurt_regions.empty() || clip.canvas_width == 0u || clip.canvas_height == 0u) {
        return std::nullopt;
    }

    const math::Vec2 impact_px = flipbook_world_to_canvas_px(
        clip,
        hit.impact_world_pos,
        target_world_pivot,
        target_world_size,
        target_flip_x);

    const FlipbookHurtRegion* matched = nullptr;
    for (const FlipbookHurtRegion& reg : frame.hurt_regions) {
        if (reg.canvas_rect.w == 0u || reg.canvas_rect.h == 0u) {
            continue;
        }
        const float rx = static_cast<float>(reg.canvas_rect.x);
        const float ry = static_cast<float>(reg.canvas_rect.y);
        const float rw = static_cast<float>(reg.canvas_rect.w);
        const float rh = static_cast<float>(reg.canvas_rect.h);

        if (impact_px.x >= rx && impact_px.x <= rx + rw &&
            impact_px.y >= ry && impact_px.y <= ry + rh) {
            if (matched == nullptr || (!matched->is_weak_point && reg.is_weak_point)) {
                matched = &reg;
                if (matched->is_weak_point) {
                    break;
                }
            }
        }
    }

    if (matched == nullptr) {
        return std::nullopt;
    }

    const BloodSeverity eff_sev = resolve_blood_severity(hit.base_severity, hit.accessibility);
    const std::uint32_t budget = blood_particle_budget(eff_sev, hit.accessibility);

    LocalizedDamageEvent ev{};
    ev.region_id = std::string_view(matched->id);
    ev.force = hit.force;
    ev.angle_rad = hit.angle_rad;
    ev.impact_world_pos = hit.impact_world_pos;
    ev.impact_canvas_px = impact_px;
    ev.is_weak_point = matched->is_weak_point;
    ev.effective_severity = eff_sev;
    ev.suggested_particle_budget = budget;
    return ev;
}

} // namespace umbra::art
