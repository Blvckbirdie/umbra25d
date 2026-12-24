#include "umbra/scene/TiledLoader.hpp"

#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace umbra::scene {
namespace {

constexpr std::size_t kMaxJsonDepth = 64U;
constexpr uint32_t kTiledGidMask = 0x1FFFFFFFU;
constexpr uint64_t kMaxTiledPixelExtent = 1048576ULL; // 1M px per axis
constexpr uint64_t kMaxTiledTileCount = 16777216ULL;  // 16M tiles per layer

// ============================================================================
// Portable double parser (GCC 13, Clang 18/libc++, MSVC safe)
// ============================================================================

[[nodiscard]] bool parse_double_portable(std::string_view sv, double& out) noexcept {
    if (sv.empty()) {
        return false;
    }
#if !defined(_LIBCPP_VERSION)
    const char* const begin = sv.data();
    const char* const end = sv.data() + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end && std::isfinite(out);
#else
    std::string tmp{sv};
    char* end_ptr = nullptr;
    out = std::strtod(tmp.c_str(), &end_ptr);
    return end_ptr == tmp.c_str() + tmp.size() && std::isfinite(out);
#endif
}

[[nodiscard]] std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

// ============================================================================
// Minimal RFC 8259 JSON DOM & Parser (zero external dependencies)
// ============================================================================

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::vector<std::pair<std::string, JsonValue>>;

struct JsonValue {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject>;
    Storage data{nullptr};

    [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<JsonObject>(data); }
    [[nodiscard]] bool is_array() const noexcept { return std::holds_alternative<JsonArray>(data); }
    [[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }

    [[nodiscard]] const JsonObject* as_object() const noexcept { return std::get_if<JsonObject>(&data); }
    [[nodiscard]] const JsonArray* as_array() const noexcept { return std::get_if<JsonArray>(&data); }
    [[nodiscard]] const std::string* as_string() const noexcept { return std::get_if<std::string>(&data); }

    [[nodiscard]] std::optional<float> as_float() const noexcept {
        if (const auto* d = std::get_if<double>(&data)) {
            const float f = static_cast<float>(*d);
            if (std::isfinite(f)) {
                return f;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<uint32_t> as_u32() const noexcept {
        if (const auto* d = std::get_if<double>(&data)) {
            const double tr = std::trunc(*d);
            if (*d == tr && *d >= 0.0 && *d <= static_cast<double>(std::numeric_limits<uint32_t>::max())) {
                return static_cast<uint32_t>(tr);
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<bool> as_bool() const noexcept {
        if (const auto* b = std::get_if<bool>(&data)) {
            return *b;
        }
        return std::nullopt;
    }

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        const auto* obj = as_object();
        if (!obj) {
            return nullptr;
        }
        for (const auto& [k, v] : *obj) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
};

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0x10FFFFU) {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

class JsonParser {
public:
    explicit JsonParser(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] std::expected<JsonValue, std::string> parse() {
        if (src_.size() >= 3U &&
            static_cast<uint8_t>(src_[0]) == 0xEFU &&
            static_cast<uint8_t>(src_[1]) == 0xBBU &&
            static_cast<uint8_t>(src_[2]) == 0xBFU) {
            pos_ = 3U;
        }
        skip_ws();
        auto root = parse_value(0U);
        if (!root) {
            return std::unexpected(std::move(root.error()));
        }
        skip_ws();
        if (pos_ != src_.size()) {
            return std::unexpected(make_error("unexpected trailing data after JSON root"));
        }
        return root;
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0U;

    [[nodiscard]] std::string make_error(std::string_view msg) const {
        return "Tiled JSON error at byte " + std::to_string(pos_) + ": " + std::string{msg};
    }

    void skip_ws() noexcept {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] std::expected<uint16_t, std::string> parse_hex4() {
        if (pos_ + 4U > src_.size()) {
            return std::unexpected(make_error("truncated \\uXXXX escape"));
        }
        uint16_t val = 0U;
        for (std::size_t i = 0U; i < 4U; ++i) {
            const char ch = src_[pos_++];
            uint16_t d = 0U;
            if (ch >= '0' && ch <= '9')      d = static_cast<uint16_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') d = static_cast<uint16_t>(10 + (ch - 'a'));
            else if (ch >= 'A' && ch <= 'F') d = static_cast<uint16_t>(10 + (ch - 'A'));
            else return std::unexpected(make_error("invalid hex digit in \\uXXXX escape"));
            val = static_cast<uint16_t>((val << 4U) | d);
        }
        return val;
    }

    [[nodiscard]] std::expected<std::string, std::string> parse_string() {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            return std::unexpected(make_error("expected '\"'"));
        }
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                return std::unexpected(make_error("unescaped control character in string"));
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    return std::unexpected(make_error("unterminated escape sequence"));
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        auto h1 = parse_hex4();
                        if (!h1) return std::unexpected(std::move(h1.error()));
                        uint32_t cp = *h1;
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            if (pos_ + 2U > src_.size() || src_[pos_] != '\\' || src_[pos_ + 1U] != 'u') {
                                return std::unexpected(make_error("missing low surrogate"));
                            }
                            pos_ += 2U;
                            auto h2 = parse_hex4();
                            if (!h2) return std::unexpected(std::move(h2.error()));
                            if (*h2 < 0xDC00U || *h2 > 0xDFFFU) {
                                return std::unexpected(make_error("invalid low surrogate"));
                            }
                            cp = 0x10000U + (((cp - 0xD800U) << 10U) | (static_cast<uint32_t>(*h2) - 0xDC00U));
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        return std::unexpected(make_error("invalid escape sequence"));
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected(make_error("unterminated string"));
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_number() {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return std::unexpected(make_error("incomplete number"));
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            return std::unexpected(make_error("invalid number syntax"));
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                return std::unexpected(make_error("invalid fraction in number"));
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                return std::unexpected(make_error("invalid exponent in number"));
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }

        double val = 0.0;
        if (!parse_double_portable(src_.substr(start, pos_ - start), val)) {
            return std::unexpected(make_error("number out of range or non-finite"));
        }
        return JsonValue{val};
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_value(std::size_t depth) {
        if (depth > kMaxJsonDepth) {
            return std::unexpected(make_error("maximum JSON depth exceeded"));
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            return std::unexpected(make_error("unexpected end of JSON"));
        }
        const char c = src_[pos_];
        if (c == '{') return parse_object(depth + 1U);
        if (c == '[') return parse_array(depth + 1U);
        if (c == '"') {
            auto s = parse_string();
            if (!s) return std::unexpected(std::move(s.error()));
            return JsonValue{std::move(*s)};
        }
        if (c == 't' && src_.substr(pos_, 4U) == "true")  { pos_ += 4U; return JsonValue{true}; }
        if (c == 'f' && src_.substr(pos_, 5U) == "false") { pos_ += 5U; return JsonValue{false}; }
        if (c == 'n' && src_.substr(pos_, 4U) == "null")  { pos_ += 4U; return JsonValue{nullptr}; }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        return std::unexpected(make_error("unexpected JSON token"));
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_array(std::size_t depth) {
        ++pos_;
        JsonArray arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return JsonValue{std::move(arr)};
        }
        while (true) {
            auto elem = parse_value(depth);
            if (!elem) return std::unexpected(std::move(elem.error()));
            arr.push_back(std::move(*elem));
            skip_ws();
            if (pos_ >= src_.size()) return std::unexpected(make_error("unterminated array"));
            if (src_[pos_] == ']') { ++pos_; return JsonValue{std::move(arr)}; }
            if (src_[pos_] != ',') return std::unexpected(make_error("expected ',' or ']' in array"));
            ++pos_;
        }
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_object(std::size_t depth) {
        ++pos_;
        JsonObject obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return JsonValue{std::move(obj)};
        }
        while (true) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                return std::unexpected(make_error("expected object key"));
            }
            auto key = parse_string();
            if (!key) return std::unexpected(std::move(key.error()));
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                return std::unexpected(make_error("expected ':' after key"));
            }
            ++pos_;
            auto val = parse_value(depth);
            if (!val) return std::unexpected(std::move(val.error()));
            obj.emplace_back(std::move(*key), std::move(*val));
            skip_ws();
            if (pos_ >= src_.size()) return std::unexpected(make_error("unterminated object"));
            if (src_[pos_] == '}') { ++pos_; return JsonValue{std::move(obj)}; }
            if (src_[pos_] != ',') return std::unexpected(make_error("expected ',' or '}' in object"));
            ++pos_;
        }
    }
};

// ============================================================================
// Tiled Custom Properties & Color Helpers
// ============================================================================

[[nodiscard]] const JsonValue* find_tiled_property(const JsonValue& container, std::string_view prop_name) noexcept {
    const auto* props_val = container.find("properties");
    if (!props_val || !props_val->is_array()) {
        return nullptr;
    }
    const std::string target = to_lower_ascii(prop_name);
    for (const auto& entry : *props_val->as_array()) {
        const auto* n = entry.find("name");
        if (n && n->is_string() && to_lower_ascii(*n->as_string()) == target) {
            return entry.find("value");
        }
    }
    return nullptr;
}

[[nodiscard]] std::optional<float> get_prop_float(const JsonValue& container, std::string_view name) noexcept {
    if (const auto* v = find_tiled_property(container, name)) {
        return v->as_float();
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<bool> get_prop_bool(const JsonValue& container, std::string_view name) noexcept {
    if (const auto* v = find_tiled_property(container, name)) {
        return v->as_bool();
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> get_prop_string(const JsonValue& container, std::string_view name) {
    if (const auto* v = find_tiled_property(container, name); v && v->is_string()) {
        return *v->as_string();
    }
    return std::nullopt;
}

[[nodiscard]] int hex_val(char ch) noexcept {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

[[nodiscard]] std::optional<math::Vec3> parse_tiled_color(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1U);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1U);
    if (sv.empty()) {
        return std::nullopt;
    }

    // Tiled hex format: "#RRGGBB" or "#AARRGGBB"
    if (sv.front() == '#') {
        sv.remove_prefix(1U);
        if (sv.size() == 8U) {
            sv.remove_prefix(2U); // strip AA prefix used by Tiled
        }
        if (sv.size() != 6U) {
            return std::nullopt;
        }
        std::array<int, 6> h{};
        for (std::size_t i = 0U; i < 6U; ++i) {
            h[i] = hex_val(sv[i]);
            if (h[i] < 0) return std::nullopt;
        }
        const float r = static_cast<float>((h[0] << 4) | h[1]) / 255.0f;
        const float g = static_cast<float>((h[2] << 4) | h[3]) / 255.0f;
        const float b = static_cast<float>((h[4] << 4) | h[5]) / 255.0f;
        return math::Vec3{r, g, b};
    }

    // Comma-separated RGB floats: "1.0, 0.56, 0.18"
    const std::size_t c1 = sv.find(',');
    if (c1 == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t c2 = sv.find(',', c1 + 1U);
    if (c2 == std::string_view::npos) {
        return std::nullopt;
    }
    auto trim = [](std::string_view s) noexcept {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1U);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1U);
        return s;
    };
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    if (!parse_double_portable(trim(sv.substr(0U, c1)), r) ||
        !parse_double_portable(trim(sv.substr(c1 + 1U, c2 - c1 - 1U)), g) ||
        !parse_double_portable(trim(sv.substr(c2 + 1U)), b)) {
        return std::nullopt;
    }
    return math::Vec3{static_cast<float>(r), static_cast<float>(g), static_cast<float>(b)};
}

} // namespace

// ============================================================================
// Public Tiled Importer API
// ============================================================================

std::expected<SceneDescriptor, std::string> load_tiled_tmj_text(
    std::string_view json_text,
    const TiledImportOptions& opts) {
    if (opts.pixels_per_meter <= 1e-4f || !std::isfinite(opts.pixels_per_meter)) {
        return std::unexpected("TiledLoader: pixels_per_meter must be a positive finite number");
    }

    JsonParser parser{json_text};
    auto root_res = parser.parse();
    if (!root_res) {
        return std::unexpected(std::move(root_res.error()));
    }
    const JsonValue& root = *root_res;
    if (!root.is_object()) {
        return std::unexpected("TiledLoader: root JSON value must be an object");
    }

    const auto* w_val = root.find("width");
    const auto* h_val = root.find("height");
    const auto* tw_val = root.find("tilewidth");
    const auto* th_val = root.find("tileheight");
    if (!w_val || !h_val || !tw_val || !th_val ||
        !w_val->as_u32() || !h_val->as_u32() || !tw_val->as_u32() || !th_val->as_u32()) {
        return std::unexpected("TiledLoader: map missing width/height/tilewidth/tileheight");
    }

    const uint32_t map_w = *w_val->as_u32();
    const uint32_t map_h = *h_val->as_u32();
    const uint32_t tile_w = *tw_val->as_u32();
    const uint32_t tile_h = *th_val->as_u32();
    if (map_w == 0U || map_h == 0U || tile_w == 0U || tile_h == 0U) {
        return std::unexpected("TiledLoader: map dimensions and tile sizes must be positive");
    }

    const uint64_t map_px_w_u64 = static_cast<uint64_t>(map_w) * static_cast<uint64_t>(tile_w);
    const uint64_t map_px_h_u64 = static_cast<uint64_t>(map_h) * static_cast<uint64_t>(tile_h);
    const uint64_t map_tile_count = static_cast<uint64_t>(map_w) * static_cast<uint64_t>(map_h);
    if (map_px_w_u64 == 0ULL || map_px_h_u64 == 0ULL ||
        map_px_w_u64 > kMaxTiledPixelExtent || map_px_h_u64 > kMaxTiledPixelExtent ||
        map_tile_count > kMaxTiledTileCount) {
        return std::unexpected("TiledLoader: map dimensions exceed safe limits");
    }
    const float map_px_w = static_cast<float>(map_px_w_u64);
    const float map_px_h = static_cast<float>(map_px_h_u64);
    const float inv_ppm = 1.0f / opts.pixels_per_meter;

    // Convert Tiled pixel coordinates (origin top-left, Y-down) to Umbra25D world meters (origin center, Y-up)
    const auto px_to_world = [&](float px, float py) noexcept -> math::Vec2 {
        return {
            (px - map_px_w * 0.5f) * inv_ppm,
            (map_px_h * 0.5f - py) * inv_ppm
        };
    };

    SceneDescriptor scene{};
    scene.name = "TiledMap";
    if (const auto custom_name = get_prop_string(root, "scene_name")) {
        scene.name = *custom_name;
    } else if (const auto custom_name2 = get_prop_string(root, "name")) {
        scene.name = *custom_name2;
    }

    const auto* layers_val = root.find("layers");
    if (!layers_val || !layers_val->is_array()) {
        return std::unexpected("TiledLoader: map missing 'layers' array");
    }

    for (const auto& layer : *layers_val->as_array()) {
        if (!layer.is_object()) {
            continue;
        }
        if (const auto* vis = layer.find("visible"); vis && vis->as_bool() && !(*vis->as_bool())) {
            continue;
        }

        const auto* ltype_val = layer.find("type");
        if (!ltype_val || !ltype_val->is_string()) {
            continue;
        }
        const std::string ltype = to_lower_ascii(*ltype_val->as_string());
        const std::string lname = (layer.find("name") && layer.find("name")->is_string())
            ? to_lower_ascii(*layer.find("name")->as_string())
            : std::string{};

        if (ltype == "tilelayer") {
            if (lname.find("decor") != std::string::npos || lname.find("background") != std::string::npos) {
                continue;
            }
            const auto* data_val = layer.find("data");
            if (!data_val || !data_val->is_array()) {
                return std::unexpected("TiledLoader: tilelayer '" + lname + "' must use uncompressed JSON array 'data'");
            }
            const uint32_t lw = (layer.find("width") && layer.find("width")->as_u32())
                ? *layer.find("width")->as_u32()
                : map_w;
            const uint32_t lh = (layer.find("height") && layer.find("height")->as_u32())
                ? *layer.find("height")->as_u32()
                : map_h;

            const uint64_t layer_tile_count = static_cast<uint64_t>(lw) * static_cast<uint64_t>(lh);
            const uint64_t layer_px_w = static_cast<uint64_t>(lw) * static_cast<uint64_t>(tile_w);
            const uint64_t layer_px_h = static_cast<uint64_t>(lh) * static_cast<uint64_t>(tile_h);
            if (layer_tile_count > kMaxTiledTileCount ||
                layer_px_w > kMaxTiledPixelExtent || layer_px_h > kMaxTiledPixelExtent) {
                return std::unexpected("TiledLoader: tilelayer '" + lname + "' dimensions exceed safe limits");
            }

            const auto& tiles = *data_val->as_array();
            if (static_cast<uint64_t>(tiles.size()) < layer_tile_count) {
                return std::unexpected("TiledLoader: tilelayer '" + lname + "' data array shorter than width*height");
            }

            bool is_one_way = (lname.find("one_way") != std::string::npos) ||
                              (lname.find("oneway") != std::string::npos) ||
                              (lname.find("bridge") != std::string::npos);
            if (const auto ow_prop = get_prop_bool(layer, "one_way")) {
                is_one_way = *ow_prop;
            }

            const float ox = (layer.find("offsetx") && layer.find("offsetx")->as_float())
                ? *layer.find("offsetx")->as_float()
                : 0.0f;
            const float oy = (layer.find("offsety") && layer.find("offsety")->as_float())
                ? *layer.find("offsety")->as_float()
                : 0.0f;

            for (uint32_t ty = 0U; ty < lh; ++ty) {
                uint32_t tx = 0U;
                while (tx < lw) {
                    const std::size_t tile_idx =
                        static_cast<std::size_t>(static_cast<uint64_t>(ty) * static_cast<uint64_t>(lw) +
                                                 static_cast<uint64_t>(tx));
                    const uint32_t gid = tiles[tile_idx].as_u32().value_or(0U) & kTiledGidMask;
                    if (gid == 0U) {
                        ++tx;
                        continue;
                    }
                    uint32_t run_end = tx + 1U;
                    if (opts.merge_tile_runs) {
                        while (run_end < lw) {
                            const std::size_t next_idx =
                                static_cast<std::size_t>(static_cast<uint64_t>(ty) * static_cast<uint64_t>(lw) +
                                                         static_cast<uint64_t>(run_end));
                            const uint32_t next_gid =
                                tiles[next_idx].as_u32().value_or(0U) & kTiledGidMask;
                            if (next_gid == 0U) {
                                break;
                            }
                            ++run_end;
                        }
                    }

                    const float rx0 = ox + static_cast<float>(static_cast<uint64_t>(tx) * static_cast<uint64_t>(tile_w));
                    const float rx1 = ox + static_cast<float>(static_cast<uint64_t>(run_end) * static_cast<uint64_t>(tile_w));
                    const float ry0 = oy + static_cast<float>(static_cast<uint64_t>(ty) * static_cast<uint64_t>(tile_h));
                    const float ry1 = oy + static_cast<float>((static_cast<uint64_t>(ty) + 1ULL) * static_cast<uint64_t>(tile_h));
                    const math::Vec2 top_left = px_to_world(rx0, ry0);
                    const math::Vec2 bot_right = px_to_world(rx1, ry1);

                    scene.platforms.push_back(ScenePlatformDesc{
                        top_left.x,
                        bot_right.y,
                        bot_right.x,
                        top_left.y,
                        is_one_way
                    });

                    tx = run_end;
                }
            }
        } else if (ltype == "objectgroup") {
            const auto* objs_val = layer.find("objects");
            if (!objs_val || !objs_val->is_array()) {
                continue;
            }
            const float ox = (layer.find("offsetx") && layer.find("offsetx")->as_float())
                ? *layer.find("offsetx")->as_float()
                : 0.0f;
            const float oy = (layer.find("offsety") && layer.find("offsety")->as_float())
                ? *layer.find("offsety")->as_float()
                : 0.0f;

            for (const auto& obj : *objs_val->as_array()) {
                if (!obj.is_object()) {
                    continue;
                }
                std::string kind{};
                if (const auto* t = obj.find("type"); t && t->is_string() && !t->as_string()->empty()) {
                    kind = to_lower_ascii(*t->as_string());
                } else if (const auto* c = obj.find("class"); c && c->is_string() && !c->as_string()->empty()) {
                    kind = to_lower_ascii(*c->as_string());
                } else if (const auto* n = obj.find("name"); n && n->is_string()) {
                    kind = to_lower_ascii(*n->as_string());
                }

                const auto* x_val = obj.find("x");
                const auto* y_val = obj.find("y");
                const auto* obj_w_val = obj.find("width");
                const auto* obj_h_val = obj.find("height");
                const float x = ox + ((x_val && x_val->as_float()) ? *x_val->as_float() : 0.0f);
                const float y = oy + ((y_val && y_val->as_float()) ? *y_val->as_float() : 0.0f);
                const float w = (obj_w_val && obj_w_val->as_float()) ? *obj_w_val->as_float() : 0.0f;
                const float h = (obj_h_val && obj_h_val->as_float()) ? *obj_h_val->as_float() : 0.0f;
                const math::Vec2 center = px_to_world(x + w * 0.5f, y + h * 0.5f);

                if (kind == "platform" || kind == "solid" || kind == "one_way" || kind == "oneway" || kind == "bridge") {
                    if (w > 0.0f && h > 0.0f) {
                        const math::Vec2 tl = px_to_world(x, y);
                        const math::Vec2 br = px_to_world(x + w, y + h);
                        bool one_way = (kind == "one_way" || kind == "oneway" || kind == "bridge");
                        if (const auto ow = get_prop_bool(obj, "one_way")) {
                            one_way = *ow;
                        }
                        scene.platforms.push_back(ScenePlatformDesc{tl.x, br.y, br.x, tl.y, one_way});
                    }
                } else if (kind == "slope") {
                    if (const auto* poly = obj.find("polyline"); poly && poly->is_array() && poly->as_array()->size() >= 2U) {
                        const auto& pts = *poly->as_array();
                        for (std::size_t i = 0U; i + 1U < pts.size(); ++i) {
                            if (!pts[i].is_object() || !pts[i + 1U].is_object()) {
                                continue;
                            }
                            const auto* p0x = pts[i].find("x");
                            const auto* p0y = pts[i].find("y");
                            const auto* p1x = pts[i + 1U].find("x");
                            const auto* p1y = pts[i + 1U].find("y");
                            const float px0 = x + ((p0x && p0x->as_float()) ? *p0x->as_float() : 0.0f);
                            const float py0 = y + ((p0y && p0y->as_float()) ? *p0y->as_float() : 0.0f);
                            const float px1 = x + ((p1x && p1x->as_float()) ? *p1x->as_float() : 0.0f);
                            const float py1 = y + ((p1y && p1y->as_float()) ? *p1y->as_float() : 0.0f);
                            scene.slopes.push_back(SceneSlopeDesc{px_to_world(px0, py0), px_to_world(px1, py1)});
                        }
                    } else if (w > 0.0f && h > 0.0f) {
                        scene.slopes.push_back(SceneSlopeDesc{px_to_world(x, y + h), px_to_world(x + w, y)});
                    }
                } else if (kind == "light") {
                    SceneLightDesc light{};
                    const float z = get_prop_float(obj, "z").value_or(1.55f);
                    light.pos = {center.x, center.y, z};
                    light.color = {1.0f, 0.72f, 0.35f};
                    if (const auto cstr = get_prop_string(obj, "color")) {
                        if (const auto parsed_col = parse_tiled_color(*cstr)) {
                            light.color = *parsed_col;
                        }
                    }
                    light.intensity = get_prop_float(obj, "intensity").value_or(3.5f);
                    light.radius = get_prop_float(obj, "radius").value_or(7.5f);
                    scene.lights.push_back(light);
                } else if (kind == "enemy") {
                    SceneEnemyDesc enemy{};
                    if (const auto arch = get_prop_string(obj, "archetype")) {
                        enemy.archetype = *arch;
                    } else if (const auto* n = obj.find("name"); n && n->is_string() &&
                               to_lower_ascii(*n->as_string()).find("warden") != std::string::npos) {
                        enemy.archetype = "armored_warden";
                    } else {
                        enemy.archetype = "shadow_stalker";
                    }
                    enemy.pos = center;
                    enemy.patrol_radius = get_prop_float(obj, "patrol_radius").value_or(2.2f);
                    scene.enemies.push_back(std::move(enemy));
                } else if (kind == "pillar") {
                    ScenePillarDesc pil{};
                    pil.x = center.x;
                    pil.z_layer = get_prop_float(obj, "z_layer").value_or(-0.35f);
                    scene.pillars.push_back(pil);
                } else if (kind == "player_spawn" || kind == "spawn") {
                    scene.player_spawn = center;
                }
            }
        }
    }

    return scene;
}

std::expected<SceneDescriptor, std::string> load_tiled_tmj_file(
    const std::string& path,
    const TiledImportOptions& opts) {
    if (path.empty()) {
        return std::unexpected("load_tiled_tmj_file: empty path");
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected("load_tiled_tmj_file: failed to open '" + path + "'");
    }
    const std::string content{
        std::istreambuf_iterator<char>(ifs),
        std::istreambuf_iterator<char>()
    };
    if (ifs.bad()) {
        return std::unexpected("load_tiled_tmj_file: read error on '" + path + "'");
    }

    auto res = load_tiled_tmj_text(content, opts);
    if (res && res->name == "TiledMap") {
        const std::filesystem::path p{path};
        if (const std::string stem = p.stem().string(); !stem.empty()) {
            res->name = stem;
        }
    }
    return res;
}

} // namespace umbra::scene
