#include "umbra/ui/UiSystem.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace umbra::ui {
namespace {

constexpr std::size_t kMaxUiAtlasJsonBytes = 4U * 1024U * 1024U; // 4 MiB
constexpr std::size_t kMaxJsonDepth = 32U;

[[nodiscard]] std::string u32_to_string(std::uint32_t value) {
    std::array<char, 16> buf{};
    const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), value);
    if (ec == std::errc{}) {
        return std::string{buf.data(), static_cast<std::size_t>(ptr - buf.data())};
    }
    return {};
}

[[nodiscard]] std::uint32_t round_nonneg_u32(float v) noexcept {
    if (!std::isfinite(v) || v <= 0.0f) {
        return 0U;
    }
    const long long r = std::llround(v);
    if (r <= 0LL) {
        return 0U;
    }
    const long long max_u32 = static_cast<long long>(std::numeric_limits<std::uint32_t>::max());
    return static_cast<std::uint32_t>(std::min<long long>(r, max_u32));
}

[[nodiscard]] std::expected<std::string, std::string> read_bounded_text_file(
    const std::string& path,
    std::size_t max_bytes) {
    if (path.empty()) {
        return std::unexpected("UiAtlas: empty JSON path");
    }
    const std::filesystem::path fpath{path};
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(fpath, ec);
    if (!ec && fsize > static_cast<std::uintmax_t>(max_bytes)) {
        return std::unexpected("UiAtlas: JSON file exceeds safety size limit");
    }

    std::ifstream ifs(fpath, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected("UiAtlas: failed to open JSON '" + path + "'");
    }

    std::string out;
    if (!ec && fsize > 0U) {
        out.reserve(static_cast<std::size_t>(fsize));
    }

    std::array<char, 16384> chunk{};
    while (ifs) {
        ifs.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            const auto got_u = static_cast<std::size_t>(got);
            if (got_u > max_bytes || out.size() > max_bytes - got_u) {
                return std::unexpected("UiAtlas: JSON file exceeds safety size limit");
            }
            out.append(chunk.data(), got_u);
        }
    }
    if (ifs.bad()) {
        return std::unexpected("UiAtlas: read error on JSON '" + path + "'");
    }
    return out;
}

// =============================================================================
// Minimal Zero-Deps JSON Parser for UiAtlas Regions (integer-safe, no float from_chars)
// =============================================================================

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::vector<std::pair<std::string, JsonValue>>;

struct JsonValue {
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t, std::string, JsonArray, JsonObject>;
    Storage data{nullptr};

    [[nodiscard]] const JsonObject* as_object() const noexcept { return std::get_if<JsonObject>(&data); }
    [[nodiscard]] const JsonArray* as_array() const noexcept { return std::get_if<JsonArray>(&data); }

    [[nodiscard]] std::optional<std::uint32_t> as_u32() const noexcept {
        if (const auto* iv = std::get_if<std::int64_t>(&data)) {
            if (*iv >= 0 && *iv <= static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
                return static_cast<std::uint32_t>(*iv);
            }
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

class UiJsonParser {
public:
    explicit UiJsonParser(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] std::expected<JsonValue, std::string> parse() {
        if (src_.size() >= 3U &&
            static_cast<std::uint8_t>(src_[0]) == 0xEFU &&
            static_cast<std::uint8_t>(src_[1]) == 0xBBU &&
            static_cast<std::uint8_t>(src_[2]) == 0xBFU) {
            pos_ = 3U;
        }
        skip_ws();
        auto val = parse_value(0U);
        if (!val) {
            return std::unexpected(std::move(val.error()));
        }
        skip_ws();
        if (pos_ != src_.size()) {
            return std::unexpected("UiAtlas JSON error: unexpected trailing tokens");
        }
        return val;
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0U;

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

    [[nodiscard]] std::expected<std::string, std::string> parse_string() {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            return std::unexpected("UiAtlas JSON error: expected '\"'");
        }
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return out;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    return std::unexpected("UiAtlas JSON error: unterminated escape");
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
                    default:   out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected("UiAtlas JSON error: unterminated string");
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_number() {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
            return std::unexpected("UiAtlas JSON error: invalid number");
        }
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
            ++pos_;
        }
        const std::size_t int_end = pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }

        std::int64_t iv = 0;
        const char* const begin = src_.data() + start;
        const char* const end = src_.data() + int_end;
        const auto [ptr, ec] = std::from_chars(begin, end, iv);
        if (ec != std::errc{} || ptr != end) {
            return std::unexpected("UiAtlas JSON error: integer out of range");
        }
        return JsonValue{iv};
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_value(std::size_t depth) {
        if (depth > kMaxJsonDepth) {
            return std::unexpected("UiAtlas JSON error: max nesting depth exceeded");
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            return std::unexpected("UiAtlas JSON error: unexpected end of input");
        }
        const char c = src_[pos_];
        if (c == '{') {
            return parse_object(depth + 1U);
        }
        if (c == '[') {
            return parse_array(depth + 1U);
        }
        if (c == '"') {
            auto s = parse_string();
            if (!s) {
                return std::unexpected(std::move(s.error()));
            }
            return JsonValue{std::move(*s)};
        }
        if (c == 't' && src_.substr(pos_, 4U) == "true") {
            pos_ += 4U;
            return JsonValue{true};
        }
        if (c == 'f' && src_.substr(pos_, 5U) == "false") {
            pos_ += 5U;
            return JsonValue{false};
        }
        if (c == 'n' && src_.substr(pos_, 4U) == "null") {
            pos_ += 4U;
            return JsonValue{nullptr};
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number();
        }
        return std::unexpected("UiAtlas JSON error: unexpected token");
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
            if (!elem) {
                return std::unexpected(std::move(elem.error()));
            }
            arr.push_back(std::move(*elem));
            skip_ws();
            if (pos_ >= src_.size()) {
                return std::unexpected("UiAtlas JSON error: unterminated array");
            }
            if (src_[pos_] == ']') {
                ++pos_;
                return JsonValue{std::move(arr)};
            }
            if (src_[pos_] != ',') {
                return std::unexpected("UiAtlas JSON error: expected ',' or ']'");
            }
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
            auto key = parse_string();
            if (!key) {
                return std::unexpected(std::move(key.error()));
            }
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                return std::unexpected("UiAtlas JSON error: expected ':'");
            }
            ++pos_;
            auto val = parse_value(depth);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            obj.emplace_back(std::move(*key), std::move(*val));
            skip_ws();
            if (pos_ >= src_.size()) {
                return std::unexpected("UiAtlas JSON error: unterminated object");
            }
            if (src_[pos_] == '}') {
                ++pos_;
                return JsonValue{std::move(obj)};
            }
            if (src_[pos_] != ',') {
                return std::unexpected("UiAtlas JSON error: expected ',' or '}'");
            }
            ++pos_;
        }
    }
};

[[nodiscard]] std::expected<art::UvRect, std::string> parse_region_uv(
    const JsonValue& regions_obj,
    std::string_view region_name,
    std::uint32_t atlas_w,
    std::uint32_t atlas_h) {
    const JsonValue* entry = regions_obj.find(region_name);
    if (!entry) {
        return std::unexpected("UiAtlas: missing required region '" + std::string{region_name} + "'");
    }

    std::uint32_t rx = 0U;
    std::uint32_t ry = 0U;
    std::uint32_t rw = 0U;
    std::uint32_t rh = 0U;

    if (const auto* arr = entry->as_array()) {
        if (arr->size() < 4U) {
            return std::unexpected("UiAtlas: region '" + std::string{region_name} + "' array needs 4 values");
        }
        const auto ax = (*arr)[0].as_u32();
        const auto ay = (*arr)[1].as_u32();
        const auto aw = (*arr)[2].as_u32();
        const auto ah = (*arr)[3].as_u32();
        if (!ax || !ay || !aw || !ah) {
            return std::unexpected("UiAtlas: invalid integer in region '" + std::string{region_name} + "'");
        }
        rx = *ax;
        ry = *ay;
        rw = *aw;
        rh = *ah;
    } else if (entry->as_object() != nullptr) {
        const auto* fx = entry->find("x");
        const auto* fy = entry->find("y");
        const auto* fw = entry->find("w");
        const auto* fh = entry->find("h");
        if (!fx || !fy || !fw || !fh || !fx->as_u32() || !fy->as_u32() || !fw->as_u32() || !fh->as_u32()) {
            return std::unexpected("UiAtlas: invalid object rect for region '" + std::string{region_name} + "'");
        }
        rx = *fx->as_u32();
        ry = *fy->as_u32();
        rw = *fw->as_u32();
        rh = *fh->as_u32();
    } else {
        return std::unexpected("UiAtlas: region '" + std::string{region_name} + "' must be array or object");
    }

    if (rw == 0U || rh == 0U ||
        static_cast<std::uint64_t>(rx) + static_cast<std::uint64_t>(rw) > static_cast<std::uint64_t>(atlas_w) ||
        static_cast<std::uint64_t>(ry) + static_cast<std::uint64_t>(rh) > static_cast<std::uint64_t>(atlas_h)) {
        return std::unexpected("UiAtlas: region '" + std::string{region_name} + "' exceeds atlas bounds");
    }

    const float inv_w = 1.0f / static_cast<float>(atlas_w);
    const float inv_h = 1.0f / static_cast<float>(atlas_h);
    return art::UvRect{
        static_cast<float>(rx) * inv_w,
        static_cast<float>(ry) * inv_h,
        static_cast<float>(rw) * inv_w,
        static_cast<float>(rh) * inv_h
    };
}

[[nodiscard]] std::string_view boss_roman_phase_key(std::uint8_t phase) noexcept {
    switch (phase) {
        case 0U:
        case 1U: return "hud.roman.1";
        case 2U: return "hud.roman.2";
        case 3U: return "hud.roman.3";
        default: return "hud.roman.4";
    }
}

} // namespace

// =============================================================================
// UiViewport
// =============================================================================

UiViewport UiViewport::compute(std::uint32_t fb_w, std::uint32_t fb_h) noexcept {
    UiViewport vp{};
    if (fb_w == 0U || fb_h == 0U) {
        return vp;
    }

    vp.screen_w = static_cast<float>(fb_w);
    vp.screen_h = static_cast<float>(fb_h);
    vp.is_portrait = (fb_h > fb_w);
    vp.safe_margin_x = kUiSafeMarginPx;
    vp.safe_margin_y = kUiSafeMarginPx;

    if (!vp.is_portrait) {
        vp.logical_h = kUiBaseHeight;
        vp.logical_w = kUiBaseHeight * (vp.screen_w / vp.screen_h);
    } else {
        vp.logical_w = kUiBaseHeight;
        vp.logical_h = kUiBaseHeight * (vp.screen_h / vp.screen_w);
    }
    return vp;
}

// =============================================================================
// UiAtlas
// =============================================================================

std::expected<void, std::string> UiAtlas::load_from_files(
    const std::string& png_path,
    const std::string& json_path) {
    auto loaded_atlas = art::load_flipbook_atlas_png(png_path);
    if (!loaded_atlas) {
        return std::unexpected("UiAtlas: failed loading PNG '" + png_path + "': " + loaded_atlas.error());
    }

    auto json_text = read_bounded_text_file(json_path, kMaxUiAtlasJsonBytes);
    if (!json_text) {
        return std::unexpected(std::move(json_text.error()));
    }

    UiJsonParser parser{*json_text};
    auto root_res = parser.parse();
    if (!root_res) {
        return std::unexpected(std::move(root_res.error()));
    }

    const JsonValue* regions = root_res->find("regions");
    if (!regions || regions->as_object() == nullptr) {
        return std::unexpected("UiAtlas: JSON missing 'regions' object");
    }

    const std::uint32_t aw = loaded_atlas->width;
    const std::uint32_t ah = loaded_atlas->height;

    auto r_white = parse_region_uv(*regions, "white", aw, ah);
    if (!r_white) return std::unexpected(std::move(r_white.error()));
    auto r_panel = parse_region_uv(*regions, "panel", aw, ah);
    if (!r_panel) return std::unexpected(std::move(r_panel.error()));
    auto r_button = parse_region_uv(*regions, "button", aw, ah);
    if (!r_button) return std::unexpected(std::move(r_button.error()));
    auto r_touch = parse_region_uv(*regions, "touch_circle", aw, ah);
    if (!r_touch) return std::unexpected(std::move(r_touch.error()));
    auto r_potion = parse_region_uv(*regions, "potion_icon", aw, ah);
    if (!r_potion) return std::unexpected(std::move(r_potion.error()));
    auto r_portrait = parse_region_uv(*regions, "portrait", aw, ah);
    if (!r_portrait) return std::unexpected(std::move(r_portrait.error()));

    atlas = std::move(*loaded_atlas);
    uv_white = *r_white;
    uv_panel = *r_panel;
    uv_button = *r_button;
    uv_button_normal = *r_button;
    uv_button_focus = *r_button;
    uv_button_pressed = *r_button;
    uv_button_disabled = *r_button;
    uv_bar_fill = *r_white;
    uv_bar_frame = *r_panel;
    uv_touch_circle = *r_touch;
    uv_potion_icon = *r_potion;
    uv_portrait = *r_portrait;
    uv_slot1 = *r_button;
    uv_slot2 = *r_button;
    uv_slot3 = *r_button;
    uv_slot4 = *r_button;
    uv_lock_icon = *r_potion;
    uv_coin_icon = *r_potion;
    uv_rune_icon = *r_potion;
    has_button_states = false;
    has_slot_icons = false;

    auto r_bn = parse_region_uv(*regions, "button_normal", aw, ah);
    auto r_bf = parse_region_uv(*regions, "button_focus", aw, ah);
    auto r_bp = parse_region_uv(*regions, "button_pressed", aw, ah);
    auto r_bd = parse_region_uv(*regions, "button_disabled", aw, ah);
    if (r_bn && r_bf && r_bp && r_bd) {
        uv_button_normal = *r_bn;
        uv_button_focus = *r_bf;
        uv_button_pressed = *r_bp;
        uv_button_disabled = *r_bd;
        has_button_states = true;
    }
    if (auto r_fill = parse_region_uv(*regions, "bar_fill", aw, ah)) {
        uv_bar_fill = *r_fill;
    }
    if (auto r_bfr = parse_region_uv(*regions, "bar_frame", aw, ah)) {
        uv_bar_frame = *r_bfr;
    }
    auto r_s1 = parse_region_uv(*regions, "slot1_icon", aw, ah);
    auto r_s2 = parse_region_uv(*regions, "slot2_icon", aw, ah);
    auto r_s3 = parse_region_uv(*regions, "slot3_icon", aw, ah);
    auto r_s4 = parse_region_uv(*regions, "slot4_icon", aw, ah);
    if (r_s1 && r_s2 && r_s3 && r_s4) {
        uv_slot1 = *r_s1;
        uv_slot2 = *r_s2;
        uv_slot3 = *r_s3;
        uv_slot4 = *r_s4;
        has_slot_icons = true;
    }
    if (auto r_lock = parse_region_uv(*regions, "lock_icon", aw, ah)) {
        uv_lock_icon = *r_lock;
    }
    if (auto r_coin = parse_region_uv(*regions, "coin_icon", aw, ah)) {
        uv_coin_icon = *r_coin;
    }
    if (auto r_rune = parse_region_uv(*regions, "rune_icon", aw, ah)) {
        uv_rune_icon = *r_rune;
    }
    return {};
}

// =============================================================================
// UiContext — Frame Lifecycle & GPU Quad Primitives
// =============================================================================

void UiContext::begin_frame(
    rhi::RenderScene25D& scene,
    const UiViewport& viewport,
    const input::SemanticInputState& sem_input,
    bool pointer_present,
    float pointer_logical_x,
    float pointer_logical_y,
    bool pointer_pressed) noexcept {
    scene_ = &scene;
    vp_ = viewport;
    input_ = sem_input;
    pointer_present_ = pointer_present;
    pointer_x_ = pointer_logical_x;
    pointer_y_ = pointer_logical_y;
    pointer_pressed_ = pointer_pressed;
    current_item_index_ = 0;

    if (last_frame_item_count_ > 0) {
        if (focus_index_ < 0) {
            focus_index_ = 0;
        } else if (focus_index_ >= last_frame_item_count_) {
            focus_index_ = last_frame_item_count_ - 1;
        }

        const bool nav_prev =
            input_.was_pressed(input::SemanticAction::MoveUp) ||
            input_.was_pressed(input::SemanticAction::MoveLeft);
        const bool nav_next =
            input_.was_pressed(input::SemanticAction::MoveDown) ||
            input_.was_pressed(input::SemanticAction::MoveRight);

        if (nav_prev) {
            focus_index_ = (focus_index_ + last_frame_item_count_ - 1) % last_frame_item_count_;
        } else if (nav_next) {
            focus_index_ = (focus_index_ + 1) % last_frame_item_count_;
        }
    } else {
        focus_index_ = 0;
    }
}

void UiContext::end_frame() noexcept {
    last_frame_item_count_ = current_item_index_;
    if (last_frame_item_count_ > 0) {
        if (focus_index_ < 0) {
            focus_index_ = 0;
        } else if (focus_index_ >= last_frame_item_count_) {
            focus_index_ = last_frame_item_count_ - 1;
        }
    } else {
        focus_index_ = 0;
    }
}

void UiContext::emit_ui_quad(
    const input::LogicalRect& rect,
    const art::UvRect& uv,
    const math::Vec4& tint,
    float z_layer) {
    if (scene_ == nullptr || ui_atlas_ == nullptr || !ui_atlas_->valid()) {
        return;
    }
    if (rect.w <= 0.0f || rect.h <= 0.0f || vp_.logical_w <= 0.0f || vp_.logical_h <= 0.0f) {
        return;
    }

    const float world_h = std::max(scene_->viewport_world_height, 0.5f);
    const float aspect = vp_.logical_w / vp_.logical_h;
    const float world_w = world_h * aspect;

    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;
    const float u = cx / vp_.logical_w;
    const float v = cy / vp_.logical_h;

    const float world_cx = scene_->camera_pos.x + (u - 0.5f) * world_w;
    const float world_cy = scene_->camera_pos.y + (0.5f - v) * world_h;
    const float world_rw = (rect.w / vp_.logical_w) * world_w;
    const float world_rh = (rect.h / vp_.logical_h) * world_h;

    rhi::SpriteDrawCmd cmd{};
    cmd.atlas = &ui_atlas_->atlas;
    cmd.uv_rect = uv;
    cmd.world_pos = {world_cx, world_cy};
    cmd.world_size = {world_rw, world_rh};
    cmd.pivot = {0.5f, 0.5f};
    cmd.z_layer = z_layer;
    cmd.flip_x = false;
    cmd.tint = tint;
    cmd.alpha = math::saturate(tint.w);
    scene_->sprites.push_back(cmd);
}

void UiContext::draw_menu_backdrop(float dim_alpha) {
    if (scene_ == nullptr || vp_.logical_w <= 0.0f || vp_.logical_h <= 0.0f) {
        return;
    }
    if (menu_bg_ != nullptr && menu_bg_->valid()) {
        const float world_h = std::max(scene_->viewport_world_height, 0.5f);
        const float aspect = vp_.logical_w / vp_.logical_h;
        const float world_w = world_h * aspect;
        rhi::SpriteDrawCmd bg{};
        bg.atlas = menu_bg_;
        bg.uv_rect = {0.0f, 0.0f, 1.0f, 1.0f};
        bg.world_pos = scene_->camera_pos;
        bg.world_size = {world_w, world_h};
        bg.pivot = {0.5f, 0.5f};
        bg.z_layer = 7.10f;
        bg.flip_x = false;
        bg.tint = {1.0f, 1.0f, 1.0f, 1.0f};
        bg.alpha = 1.0f;
        scene_->sprites.push_back(bg);
    }
    if (dim_alpha > 0.001f) {
        solid_rect(
            {0.0f, 0.0f, vp_.logical_w, vp_.logical_h},
            {0.03f, 0.02f, 0.05f, math::saturate(dim_alpha)},
            7.20f);
    }
}

void UiContext::icon(
    const input::LogicalRect& rect,
    const art::UvRect& uv,
    const math::Vec4& tint,
    float z_layer) {
    if (ui_atlas_ == nullptr || !ui_atlas_->valid()) {
        return;
    }
    emit_ui_quad(rect, uv, tint, z_layer);
}

void UiContext::panel(const input::LogicalRect& rect, const PanelStyle& style, float z_layer) {
    if (ui_atlas_ == nullptr || !ui_atlas_->valid()) {
        return;
    }
    if (ui_atlas_->has_button_states) {
        // Painted gothic wrought-iron frame: never tint-crush the artwork.
        if (style.draw_border) {
            constexpr float kGlow = 3.0f;
            emit_ui_quad(
                {rect.x - kGlow, rect.y - kGlow, rect.w + kGlow * 2.0f, rect.h + kGlow * 2.0f},
                ui_atlas_->uv_white,
                {style.accent_color.x * 0.45f, style.accent_color.y * 0.45f, style.accent_color.z * 0.45f, 0.36f},
                z_layer - 0.03f);
        }
        emit_ui_quad(rect, ui_atlas_->uv_panel, {1.0f, 1.0f, 1.0f, math::saturate(style.tint.w)}, z_layer);
    } else {
        if (style.draw_border) {
            constexpr float kBorder = 2.5f;
            const input::LogicalRect outer{
                rect.x - kBorder,
                rect.y - kBorder,
                rect.w + kBorder * 2.0f,
                rect.h + kBorder * 2.0f
            };
            const math::Vec4 border_col{
                style.accent_color.x,
                style.accent_color.y,
                style.accent_color.z,
                math::saturate(style.accent_color.w * 0.65f)
            };
            emit_ui_quad(outer, ui_atlas_->uv_white, border_col, z_layer - 0.02f);
        }
        emit_ui_quad(rect, ui_atlas_->uv_panel, style.tint, z_layer);
    }
}

void UiContext::solid_rect(const input::LogicalRect& rect, const math::Vec4& color, float z_layer) {
    if (ui_atlas_ == nullptr || !ui_atlas_->valid()) {
        return;
    }
    emit_ui_quad(rect, ui_atlas_->uv_white, color, z_layer);
}

void UiContext::label_raw(
    math::Vec2 pos,
    std::string_view utf8_text,
    const TextStyle& style,
    TextAlign align,
    float max_width_px,
    float z_layer) {
    if (scene_ == nullptr || utf8_text.empty()) {
        return;
    }
    const FontAtlas* font = font_for(style.font);
    if (font == nullptr || !font->valid()) {
        font = (title_font_ != nullptr && title_font_->valid()) ? title_font_ : body_font_;
    }
    if (font == nullptr || !font->valid()) {
        return;
    }
    font->emit_text_quads(
        *scene_,
        utf8_text,
        pos,
        vp_.logical_w,
        vp_.logical_h,
        align,
        style,
        max_width_px,
        z_layer);
}

void UiContext::label(
    math::Vec2 pos,
    std::string_view key,
    const TextStyle& style,
    TextAlign align,
    float max_width_px,
    float z_layer) {
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
    const std::string_view text = table.tr(key);
    label_raw(pos, text, style, align, max_width_px, z_layer);
}

bool UiContext::button_ex(
    const input::LogicalRect& rect,
    std::string_view label_key,
    ButtonVisualState state_override,
    const math::Vec4& accent,
    bool use_override) {
    const int idx = current_item_index_++;
    const bool disabled = use_override && (state_override == ButtonVisualState::Disabled);
    const bool hovered = !disabled && pointer_present_ && rect.contains(pointer_x_, pointer_y_);
    if (hovered) {
        focus_index_ = idx;
    }
    const ButtonVisualState state = use_override
        ? state_override
        : ((focus_index_ == idx)
               ? (pointer_pressed_ && hovered ? ButtonVisualState::Pressed : ButtonVisualState::Focus)
               : ButtonVisualState::Normal);

    float text_y_off = 0.0f;
    math::Vec4 text_col{1.15f, 1.10f, 1.02f, 1.0f};
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        if (ui_atlas_->has_button_states) {
            art::UvRect uv = ui_atlas_->uv_button_normal;
            math::Vec4 b_tint{1.0f, 1.0f, 1.0f, 1.0f};
            input::LogicalRect draw_r = rect;
            if (state == ButtonVisualState::Focus) {
                uv = ui_atlas_->uv_button_focus;
                draw_r = {rect.x - 18.0f, rect.y - 4.0f, rect.w + 36.0f, rect.h + 8.0f};
                emit_ui_quad(
                    {rect.x - 10.0f, rect.y - 3.0f, rect.w + 20.0f, rect.h + 6.0f},
                    ui_atlas_->uv_white,
                    {accent.x, accent.y, accent.z, 0.34f},
                    8.42f);
                b_tint = {
                    math::lerp(1.0f, accent.x * 1.15f, 0.22f),
                    math::lerp(1.0f, accent.y * 1.15f, 0.22f),
                    math::lerp(1.0f, accent.z * 1.15f, 0.22f),
                    1.0f
                };
                text_col = {1.38f, 1.32f, 1.20f, 1.0f};
            } else if (state == ButtonVisualState::Pressed) {
                uv = ui_atlas_->uv_button_pressed;
                draw_r = {rect.x + 2.0f, rect.y + 3.0f, rect.w - 4.0f, rect.h - 4.0f};
                b_tint = {0.82f, 0.78f, 0.80f, 1.0f};
                text_y_off = 2.5f;
                text_col = {1.05f, 0.98f, 0.90f, 1.0f};
            } else if (state == ButtonVisualState::Disabled) {
                uv = ui_atlas_->uv_button_disabled;
                b_tint = {0.72f, 0.72f, 0.76f, 0.94f};
                text_col = {0.92f, 0.88f, 0.84f, 0.92f};
            }
            emit_ui_quad(draw_r, uv, b_tint, 8.50f);
            if (state == ButtonVisualState::Focus) {
                // Hero aura rune bars flanking the focused plate (never color-only!)
                emit_ui_quad(
                    {draw_r.x + 14.0f, rect.y + 12.0f, 6.0f, std::max(0.0f, rect.h - 24.0f)},
                    ui_atlas_->uv_white,
                    {accent.x * 1.2f, accent.y * 1.2f, accent.z * 1.2f, 0.95f},
                    8.62f);
                emit_ui_quad(
                    {draw_r.x + draw_r.w - 20.0f, rect.y + 12.0f, 6.0f, std::max(0.0f, rect.h - 24.0f)},
                    ui_atlas_->uv_white,
                    {accent.x * 1.2f, accent.y * 1.2f, accent.z * 1.2f, 0.95f},
                    8.62f);
            }
            if (state == ButtonVisualState::Disabled && ui_atlas_->has_slot_icons) {
                const float ls = std::min(34.0f, rect.h - 20.0f);
                emit_ui_quad(
                    {rect.x + 28.0f, rect.y + (rect.h - ls) * 0.5f, ls, ls},
                    ui_atlas_->uv_lock_icon,
                    {0.92f, 0.90f, 0.94f, 0.95f},
                    8.65f);
            }
        } else {
            // Legacy v1 256x128 placeholder path preserved for side-by-side BEFORE capture.
            if (state == ButtonVisualState::Focus) {
                constexpr float kGlow = 3.0f;
                emit_ui_quad(
                    {rect.x - kGlow, rect.y - kGlow, rect.w + kGlow * 2.0f, rect.h + kGlow * 2.0f},
                    ui_atlas_->uv_white,
                    {accent.x, accent.y, accent.z, 0.92f},
                    8.45f);
                const math::Vec4 body_tint{
                    math::lerp(0.24f, accent.x, 0.35f),
                    math::lerp(0.20f, accent.y, 0.35f),
                    math::lerp(0.28f, accent.z, 0.35f),
                    0.96f
                };
                emit_ui_quad(rect, ui_atlas_->uv_button, body_tint, 8.50f);
                emit_ui_quad(
                    {rect.x + 6.0f, rect.y + 8.0f, 5.0f, std::max(0.0f, rect.h - 16.0f)},
                    ui_atlas_->uv_white,
                    accent,
                    8.60f);
                text_col = {1.0f, 0.97f, 0.92f, 1.0f};
            } else {
                emit_ui_quad(
                    {rect.x - 1.5f, rect.y - 1.5f, rect.w + 3.0f, rect.h + 3.0f},
                    ui_atlas_->uv_white,
                    {0.28f, 0.26f, 0.34f, 0.65f},
                    8.45f);
                emit_ui_quad(rect, ui_atlas_->uv_button, {0.16f, 0.14f, 0.20f, 0.92f}, 8.50f);
                text_col = {0.84f, 0.82f, 0.88f, 0.95f};
            }
        }
    }

    TextStyle ts{};
    ts.font = FontId::BodyUi;
    ts.size_px = 28.0f;
    ts.color = text_col;
    ts.outline_color = {0.02f, 0.01f, 0.03f, 1.0f};
    ts.outline_px = 2.0f;

    const math::Vec2 text_pos{
        rect.x + rect.w * 0.5f,
        rect.y + std::max(4.0f, (rect.h - ts.size_px) * 0.5f) + text_y_off
    };
    label(text_pos, label_key, ts, TextAlign::Center, std::max(0.0f, rect.w - 36.0f), 9.0f);

    if (disabled) {
        return false;
    }
    const bool clicked = hovered && pointer_pressed_;
    const bool confirmed = (focus_index_ == idx) && input_.was_pressed(input::SemanticAction::Confirm);
    return clicked || confirmed;
}

bool UiContext::button(
    const input::LogicalRect& rect,
    std::string_view label_key,
    const math::Vec4& accent) {
    return button_ex(rect, label_key, ButtonVisualState::Normal, accent, false);
}

// =============================================================================
// High-Level Slice Screens
// =============================================================================

int UiContext::draw_title_menu(const math::Vec4& accent) {
    draw_menu_backdrop(0.32f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float panel_w = std::min(740.0f, safe.w);
    const float panel_h = std::min(680.0f, safe.h);
    const input::LogicalRect panel_rect{
        safe.x + (safe.w - panel_w) * 0.5f,
        safe.y + (safe.h - panel_h) * 0.5f,
        panel_w,
        panel_h
    };

    PanelStyle pstyle{};
    pstyle.tint = {0.09f, 0.08f, 0.13f, 0.96f};
    pstyle.accent_color = accent;
    pstyle.draw_border = true;
    panel(panel_rect, pstyle, 8.0f);

    TextStyle title_style{};
    title_style.font = FontId::TitleGothic;
    title_style.size_px = 68.0f;
    title_style.color = {1.32f, 1.24f, 1.12f, 1.0f};
    title_style.outline_color = {0.02f, 0.01f, 0.03f, 1.0f};
    title_style.outline_px = 2.5f;
    label(
        {panel_rect.x + panel_rect.w * 0.5f, panel_rect.y + 42.0f},
        "app.titulo",
        title_style,
        TextAlign::Center,
        std::max(0.0f, panel_rect.w - 48.0f),
        9.0f);

    solid_rect(
        {panel_rect.x + 56.0f, panel_rect.y + 132.0f, std::max(0.0f, panel_rect.w - 112.0f), 3.0f},
        {accent.x, accent.y, accent.z, 0.85f},
        8.3f);

    constexpr std::array<std::string_view, 4> kMenuKeys = {
        "menu.principal.jogar",
        "menu.principal.selecionar",
        "menu.principal.opcoes",
        "menu.principal.sair"
    };

    const float btn_w = std::min(460.0f, std::max(200.0f, panel_rect.w - 96.0f));
    const float btn_h = 74.0f;
    const float btn_gap = 20.0f;
    const float btn_x = panel_rect.x + (panel_rect.w - btn_w) * 0.5f;
    const float start_y = panel_rect.y + 174.0f;

    int activated = -1;
    for (int i = 0; i < 4; ++i) {
        const input::LogicalRect brect{
            btn_x,
            start_y + static_cast<float>(i) * (btn_h + btn_gap),
            btn_w,
            btn_h
        };
        if (button(brect, kMenuKeys[static_cast<std::size_t>(i)], accent)) {
            activated = i;
        }
    }
    return activated;
}

int UiContext::draw_pause_menu(const math::Vec4& accent) {
    solid_rect({0.0f, 0.0f, vp_.logical_w, vp_.logical_h}, {0.02f, 0.01f, 0.04f, 0.74f}, 7.8f);

    const input::LogicalRect safe = vp_.safe_bounds();
    const float panel_w = std::min(620.0f, safe.w);
    const float panel_h = std::min(580.0f, safe.h);
    const input::LogicalRect panel_rect{
        safe.x + (safe.w - panel_w) * 0.5f,
        safe.y + (safe.h - panel_h) * 0.5f,
        panel_w,
        panel_h
    };

    PanelStyle pstyle{};
    pstyle.tint = {0.08f, 0.07f, 0.12f, 0.95f};
    pstyle.accent_color = accent;
    pstyle.draw_border = true;
    panel(panel_rect, pstyle, 8.0f);

    TextStyle title_style{};
    title_style.font = FontId::TitleGothic;
    title_style.size_px = 52.0f;
    title_style.color = {0.98f, 0.94f, 0.88f, 1.0f};
    label(
        {panel_rect.x + panel_rect.w * 0.5f, panel_rect.y + 36.0f},
        "menu.pausa.titulo",
        title_style,
        TextAlign::Center,
        std::max(0.0f, panel_rect.w - 48.0f),
        9.0f);

    solid_rect(
        {panel_rect.x + 56.0f, panel_rect.y + 114.0f, std::max(0.0f, panel_rect.w - 112.0f), 3.0f},
        {accent.x, accent.y, accent.z, 0.85f},
        8.3f);

    constexpr std::array<std::string_view, 4> kPauseKeys = {
        "menu.pausa.continuar",
        "menu.pausa.opcoes",
        "menu.pausa.reiniciar",
        "menu.pausa.menu"
    };

    const float btn_w = std::min(440.0f, std::max(200.0f, panel_rect.w - 96.0f));
    const float btn_h = 72.0f;
    const float btn_gap = 18.0f;
    const float btn_x = panel_rect.x + (panel_rect.w - btn_w) * 0.5f;
    const float start_y = panel_rect.y + 150.0f;

    int activated = -1;
    for (int i = 0; i < 4; ++i) {
        const input::LogicalRect brect{
            btn_x,
            start_y + static_cast<float>(i) * (btn_h + btn_gap),
            btn_w,
            btn_h
        };
        if (button(brect, kPauseKeys[static_cast<std::size_t>(i)], accent)) {
            activated = i;
        }
    }
    return activated;
}

bool UiContext::draw_dialogue_box(
    std::string_view speaker_key,
    std::string_view text_key,
    bool has_portrait,
    const math::Vec4& accent) {
    const input::LogicalRect safe = vp_.safe_bounds();
    const float box_w = std::min(1480.0f, safe.w);
    const float box_h = std::min(248.0f, std::max(180.0f, safe.h * 0.28f));
    const input::LogicalRect box_rect{
        safe.x + (safe.w - box_w) * 0.5f,
        safe.y + safe.h - box_h,
        box_w,
        box_h
    };

    PanelStyle pstyle{};
    pstyle.tint = {0.07f, 0.06f, 0.11f, 0.94f};
    pstyle.accent_color = accent;
    pstyle.draw_border = true;
    panel(box_rect, pstyle, 8.2f);

    solid_rect(
        {box_rect.x + 8.0f, box_rect.y + 4.0f, std::max(0.0f, box_rect.w - 16.0f), 3.0f},
        {accent.x, accent.y, accent.z, 0.90f},
        8.4f);

    float text_left = box_rect.x + 28.0f;
    if (has_portrait && ui_atlas_ != nullptr && ui_atlas_->valid()) {
        const float portrait_size = std::min(176.0f, std::max(96.0f, box_rect.h - 48.0f));
        const input::LogicalRect portrait_rect{
            box_rect.x + 24.0f,
            box_rect.y + (box_rect.h - portrait_size) * 0.5f,
            portrait_size,
            portrait_size
        };
        solid_rect(
            {portrait_rect.x - 3.0f, portrait_rect.y - 3.0f, portrait_rect.w + 6.0f, portrait_rect.h + 6.0f},
            {accent.x, accent.y, accent.z, 0.78f},
            8.45f);
        emit_ui_quad(portrait_rect, ui_atlas_->uv_portrait, {1.0f, 1.0f, 1.0f, 1.0f}, 8.55f);
        text_left = portrait_rect.x + portrait_rect.w + 28.0f;
    }

    const float text_w = std::max(120.0f, (box_rect.x + box_rect.w - 28.0f) - text_left);

    TextStyle speaker_style{};
    speaker_style.font = FontId::TitleGothic;
    speaker_style.size_px = 34.0f;
    speaker_style.color = {
        math::lerp(accent.x, 1.0f, 0.35f),
        math::lerp(accent.y, 0.94f, 0.35f),
        math::lerp(accent.z, 0.85f, 0.35f),
        1.0f
    };
    label({text_left, box_rect.y + 22.0f}, speaker_key, speaker_style, TextAlign::Left, text_w, 9.0f);

    TextStyle body_style{};
    body_style.font = FontId::BodyUi;
    body_style.size_px = 26.0f;
    body_style.color = {0.95f, 0.93f, 0.90f, 1.0f};
    body_style.line_spacing = 1.28f;
    label({text_left, box_rect.y + 70.0f}, text_key, body_style, TextAlign::Left, text_w, 9.0f);

    TextStyle prompt_style{};
    prompt_style.font = FontId::BodyUi;
    prompt_style.size_px = 22.0f;
    prompt_style.color = {accent.x, accent.y, accent.z, 0.96f};
    label(
        {box_rect.x + box_rect.w - 28.0f, box_rect.y + box_rect.h - 38.0f},
        "menu.comum.avancar",
        prompt_style,
        TextAlign::Right,
        0.0f,
        9.1f);

    const bool clicked_box = pointer_present_ && pointer_pressed_ && box_rect.contains(pointer_x_, pointer_y_);
    const bool confirmed = input_.was_pressed(input::SemanticAction::Confirm);
    return clicked_box || confirmed;
}

void UiContext::draw_landscape_warning() {
    solid_rect({0.0f, 0.0f, vp_.logical_w, vp_.logical_h}, {0.03f, 0.02f, 0.05f, 0.92f}, 9.2f);

    const input::LogicalRect safe = vp_.safe_bounds();
    const float panel_w = std::min(860.0f, safe.w);
    const float panel_h = std::min(240.0f, safe.h);
    const input::LogicalRect panel_rect{
        safe.x + (safe.w - panel_w) * 0.5f,
        safe.y + (safe.h - panel_h) * 0.5f,
        panel_w,
        panel_h
    };

    PanelStyle pstyle{};
    pstyle.tint = {0.10f, 0.08f, 0.15f, 0.96f};
    pstyle.accent_color = {0.90f, 0.24f, 0.28f, 1.0f};
    pstyle.draw_border = true;
    panel(panel_rect, pstyle, 9.4f);

    TextStyle warn_style{};
    warn_style.font = FontId::TitleGothic;
    warn_style.size_px = 36.0f;
    warn_style.color = {0.98f, 0.94f, 0.88f, 1.0f};
    label(
        {panel_rect.x + panel_rect.w * 0.5f, panel_rect.y + (panel_rect.h - 48.0f) * 0.5f},
        "aviso.paisagem",
        warn_style,
        TextAlign::Center,
        std::max(120.0f, panel_rect.w - 64.0f),
        9.6f);
}

void UiContext::draw_slice_hud(
    const SliceHudData& hud,
    const input::VirtualTouchPad* touch_pad,
    bool force_show_touch) {
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
    const input::LogicalRect safe = vp_.safe_bounds();

    // -------------------------------------------------------------------------
    // 1. Top-Left: Portrait + Blood-Red HP Bar + Hero Aura Bar + Potions
    // -------------------------------------------------------------------------
    const float portrait_size = 96.0f;
    const input::LogicalRect portrait_rect{safe.x, safe.y, portrait_size, portrait_size};
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        solid_rect(
            {portrait_rect.x - 3.0f, portrait_rect.y - 3.0f, portrait_rect.w + 6.0f, portrait_rect.h + 6.0f},
            {hud.hero_aura_color.x, hud.hero_aura_color.y, hud.hero_aura_color.z, 0.82f},
            8.25f);
        emit_ui_quad(portrait_rect, ui_atlas_->uv_portrait, {1.0f, 1.0f, 1.0f, 1.0f}, 8.35f);
    }

    const float bars_x = portrait_rect.x + portrait_rect.w + 16.0f;
    const float bar_w = std::min(360.0f, std::max(180.0f, safe.w * 0.30f));

    // HP Bar (blood-red)
    const float hp_max = std::max(hud.max_hp, 1.0f);
    const float hp_ratio = math::saturate(hud.hp / hp_max);
    const input::LogicalRect hp_rect{bars_x, safe.y + 4.0f, bar_w, 34.0f};
    solid_rect(
        {hp_rect.x - 2.0f, hp_rect.y - 2.0f, hp_rect.w + 4.0f, hp_rect.h + 4.0f},
        {0.35f, 0.14f, 0.18f, 0.90f},
        8.25f);
    solid_rect(hp_rect, {0.10f, 0.05f, 0.07f, 0.92f}, 8.30f);
    if (hp_ratio > 0.001f && ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad(
            {hp_rect.x, hp_rect.y, hp_rect.w * hp_ratio, hp_rect.h},
            ui_atlas_->uv_bar_fill,
            {0.88f, 0.11f, 0.16f, 0.98f},
            8.40f);
    }

    const std::string hp_cur_str = u32_to_string(round_nonneg_u32(hud.hp));
    const std::string hp_max_str = u32_to_string(round_nonneg_u32(hud.max_hp));
    const std::array<NamedFormatArg, 2> hp_args = {{
        {"cur", hp_cur_str},
        {"max", hp_max_str}
    }};
    TextStyle hp_ts{};
    hp_ts.font = FontId::BodyUi;
    hp_ts.size_px = 22.0f;
    hp_ts.color = {1.28f, 1.24f, 1.20f, 1.0f};
    hp_ts.outline_px = 2.0f;
    label_raw(
        {hp_rect.x + 12.0f, hp_rect.y + 5.0f},
        table.format_tr("hud.hp_fmt", hp_args),
        hp_ts,
        TextAlign::Left,
        hp_rect.w - 20.0f,
        9.0f);

    // Aura Bar (hero aura color)
    const float aura_max = std::max(hud.max_aura, 1.0f);
    const float aura_ratio = math::saturate(hud.aura / aura_max);
    const input::LogicalRect aura_rect{bars_x, safe.y + 46.0f, bar_w, 26.0f};
    solid_rect(
        {aura_rect.x - 2.0f, aura_rect.y - 2.0f, aura_rect.w + 4.0f, aura_rect.h + 4.0f},
        {hud.hero_aura_color.x * 0.55f, hud.hero_aura_color.y * 0.55f, hud.hero_aura_color.z * 0.55f, 0.85f},
        8.25f);
    solid_rect(aura_rect, {0.07f, 0.06f, 0.11f, 0.92f}, 8.30f);
    if (aura_ratio > 0.001f && ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad(
            {aura_rect.x, aura_rect.y, aura_rect.w * aura_ratio, aura_rect.h},
            ui_atlas_->uv_bar_fill,
            {hud.hero_aura_color.x * 1.12f, hud.hero_aura_color.y * 1.12f, hud.hero_aura_color.z * 1.12f, 0.98f},
            8.40f);
    }

    const std::string aura_cur_str = u32_to_string(round_nonneg_u32(hud.aura));
    const std::string aura_max_str = u32_to_string(round_nonneg_u32(hud.max_aura));
    const std::array<NamedFormatArg, 2> aura_args = {{
        {"cur", aura_cur_str},
        {"max", aura_max_str}
    }};
    TextStyle aura_ts{};
    aura_ts.font = FontId::BodyUi;
    aura_ts.size_px = 20.0f;
    aura_ts.color = {0.96f, 0.95f, 0.98f, 1.0f};
    label_raw(
        {aura_rect.x + 10.0f, aura_rect.y + 2.0f},
        table.format_tr("hud.aura_fmt", aura_args),
        aura_ts,
        TextAlign::Left,
        aura_rect.w - 16.0f,
        9.0f);

    // Potions Indicator
    const float potion_y = safe.y + 80.0f;
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad(
            {bars_x, potion_y, 32.0f, 32.0f},
            ui_atlas_->uv_potion_icon,
            {1.0f, 1.0f, 1.0f, 1.0f},
            8.45f);
    }
    const std::string potion_str = u32_to_string(hud.potions);
    const std::array<NamedFormatArg, 1> potion_args = {{{"count", potion_str}}};
    TextStyle potion_ts{};
    potion_ts.font = FontId::BodyUi;
    potion_ts.size_px = 22.0f;
    potion_ts.color = {0.96f, 0.88f, 0.86f, 1.0f};
    label_raw(
        {bars_x + 40.0f, potion_y + 4.0f},
        table.format_tr("hud.pocao_fmt", potion_args),
        potion_ts,
        TextAlign::Left,
        0.0f,
        9.0f);

    // -------------------------------------------------------------------------
    // 2. Top-Right: Combo Counter (Milestones 10 / 25 / 50 / 100)
    // -------------------------------------------------------------------------
    if (hud.combo_count > 0U) {
        math::Vec4 combo_col{0.94f, 0.92f, 0.88f, 0.98f};
        math::Vec4 milestone_border{0.45f, 0.42f, 0.52f, 0.75f};
        float combo_size = 26.0f;
        bool milestone_hit = false;

        if (hud.combo_count >= 100U) {
            combo_col = {1.00f, 0.34f, 0.16f, 1.0f};
            milestone_border = {1.00f, 0.28f, 0.12f, 1.0f};
            combo_size = 42.0f;
            milestone_hit = true;
        } else if (hud.combo_count >= 50U) {
            combo_col = {1.00f, 0.80f, 0.22f, 1.0f};
            milestone_border = {1.00f, 0.72f, 0.18f, 0.96f};
            combo_size = 38.0f;
            milestone_hit = true;
        } else if (hud.combo_count >= 25U) {
            combo_col = {0.95f, 0.52f, 0.96f, 1.0f};
            milestone_border = {0.86f, 0.36f, 0.94f, 0.94f};
            combo_size = 34.0f;
            milestone_hit = true;
        } else if (hud.combo_count >= 10U) {
            combo_col = {0.58f, 0.88f, 1.00f, 1.0f};
            milestone_border = {0.36f, 0.76f, 1.00f, 0.92f};
            combo_size = 30.0f;
            milestone_hit = true;
        }

        const float badge_w = milestone_hit ? 280.0f : 220.0f;
        const float badge_h = combo_size + 28.0f;
        const input::LogicalRect combo_rect{
            safe.x + safe.w - badge_w,
            safe.y,
            badge_w,
            badge_h
        };

        PanelStyle cstyle{};
        cstyle.tint = {0.08f, 0.06f, 0.12f, 0.86f};
        cstyle.accent_color = milestone_border;
        cstyle.draw_border = true;
        panel(combo_rect, cstyle, 8.25f);

        if (milestone_hit) {
            solid_rect(
                {combo_rect.x + 12.0f, combo_rect.y + combo_rect.h - 6.0f, combo_rect.w - 24.0f, 4.0f},
                milestone_border,
                8.45f);
        }

        const std::string combo_str = u32_to_string(hud.combo_count);
        const std::array<NamedFormatArg, 1> combo_args = {{{"hits", combo_str}}};
        TextStyle combo_ts{};
        combo_ts.font = milestone_hit ? FontId::TitleGothic : FontId::BodyUi;
        combo_ts.size_px = combo_size;
        combo_ts.color = combo_col;
        label_raw(
            {combo_rect.x + combo_rect.w - 16.0f, combo_rect.y + 10.0f},
            table.format_tr("hud.combo_fmt", combo_args),
            combo_ts,
            TextAlign::Right,
            combo_rect.w - 24.0f,
            9.0f);
    }

    // -------------------------------------------------------------------------
    // 3. Bottom-Center Above Boss Bar: Slots 1..4 with Cooldown Veil
    // -------------------------------------------------------------------------
    constexpr float kSlotSize = 72.0f;
    constexpr float kSlotGap = 14.0f;
    const float slots_total_w = kSlotSize * 4.0f + kSlotGap * 3.0f;
    const float slots_x = safe.x + (safe.w - slots_total_w) * 0.5f;
    const float slots_y = safe.y + safe.h - (hud.boss_active ? 168.0f : 80.0f);

    for (std::uint32_t i = 0U; i < 4U; ++i) {
        const input::LogicalRect srect{
            slots_x + static_cast<float>(i) * (kSlotSize + kSlotGap),
            slots_y,
            kSlotSize,
            kSlotSize
        };
        const bool unlocked = hud.slot_unlocked[i];
        const float cd = math::saturate(hud.slot_cooldown_ratio[i]);

        PanelStyle sstyle{};
        sstyle.tint = unlocked
            ? math::Vec4{0.12f, 0.11f, 0.17f, 0.90f}
            : math::Vec4{0.06f, 0.06f, 0.08f, 0.65f};
        sstyle.accent_color = (unlocked && cd <= 0.001f)
            ? hud.hero_aura_color
            : math::Vec4{0.32f, 0.30f, 0.38f, 0.60f};
        sstyle.draw_border = true;
        panel(srect, sstyle, 8.30f);

        if (ui_atlas_ != nullptr && ui_atlas_->valid() && ui_atlas_->has_slot_icons) {
            const float pad = 8.0f;
            const input::LogicalRect irect{
                srect.x + pad,
                srect.y + pad,
                std::max(8.0f, srect.w - pad * 2.0f),
                std::max(8.0f, srect.h - pad * 2.0f)
            };
            const art::UvRect suv = unlocked ? ui_atlas_->slot_uv(i) : ui_atlas_->uv_lock_icon;
            emit_ui_quad(
                irect,
                suv,
                unlocked ? math::Vec4{1.0f, 1.0f, 1.0f, 0.96f} : math::Vec4{0.68f, 0.66f, 0.72f, 0.85f},
                8.42f);
        }

        if (cd > 0.001f) {
            const float veil_h = srect.h * cd;
            solid_rect(
                {srect.x, srect.y + (srect.h - veil_h), srect.w, veil_h},
                {0.03f, 0.02f, 0.06f, 0.72f},
                8.55f);
        }

        const std::string slot_num = u32_to_string(i + 1U);
        const std::array<NamedFormatArg, 1> slot_args = {{{"num", slot_num}}};
        TextStyle slot_ts{};
        slot_ts.font = FontId::BodyUi;
        slot_ts.size_px = 20.0f;
        slot_ts.outline_px = 2.0f;
        slot_ts.color = unlocked
            ? math::Vec4{1.24f, 1.20f, 1.14f, 1.0f}
            : math::Vec4{0.82f, 0.78f, 0.84f, 0.90f};
        label_raw(
            {srect.x + srect.w * 0.5f, srect.y + srect.h - 24.0f},
            table.format_tr("hud.slot_label", slot_args),
            slot_ts,
            TextAlign::Center,
            srect.w - 6.0f,
            9.0f);
    }

    // -------------------------------------------------------------------------
    // 4. Bottom-Center: Monumental Boss Bar (65% and 35% Phase Markers)
    // -------------------------------------------------------------------------
    if (hud.boss_active) {
        const float boss_w = std::min(920.0f, std::max(280.0f, safe.w - 160.0f));
        const float boss_h = 30.0f;
        const float boss_x = safe.x + (safe.w - boss_w) * 0.5f;
        const float boss_y = safe.y + safe.h - boss_h - 8.0f;
        const input::LogicalRect boss_rect{boss_x, boss_y, boss_w, boss_h};

        const std::string_view boss_key = hud.boss_name_key.empty()
            ? std::string_view{"hud.boss_default"}
            : hud.boss_name_key;
        const std::string boss_name{table.tr(boss_key)};
        const std::string boss_phase_roman{table.tr(boss_roman_phase_key(hud.boss_phase))};
        const std::array<NamedFormatArg, 2> boss_args = {{
            {"nome", boss_name},
            {"fase", boss_phase_roman}
        }};

        TextStyle boss_ts{};
        boss_ts.font = FontId::TitleGothic;
        boss_ts.size_px = 28.0f;
        boss_ts.color = {0.98f, 0.92f, 0.84f, 1.0f};
        label_raw(
            {boss_x + boss_w * 0.5f, boss_y - 36.0f},
            table.format_tr("hud.boss_phase_fmt", boss_args),
            boss_ts,
            TextAlign::Center,
            boss_w,
            9.0f);

        // Outer frame + dark track + crimson HP fill
        solid_rect(
            {boss_rect.x - 4.0f, boss_rect.y - 4.0f, boss_rect.w + 8.0f, boss_rect.h + 8.0f},
            {0.48f, 0.36f, 0.24f, 0.95f},
            8.30f);
        solid_rect(boss_rect, {0.08f, 0.03f, 0.05f, 0.95f}, 8.35f);

        const float boss_max = std::max(hud.boss_max_hp, 1.0f);
        const float boss_ratio = math::saturate(hud.boss_hp / boss_max);
        if (boss_ratio > 0.001f && ui_atlas_ != nullptr && ui_atlas_->valid()) {
            emit_ui_quad(
                {boss_rect.x, boss_rect.y, boss_rect.w * boss_ratio, boss_rect.h},
                ui_atlas_->uv_bar_fill,
                {0.88f, 0.11f, 0.18f, 0.98f},
                8.45f);
        }

        // Exact phase threshold markers at 65% and 35%
        constexpr float kMarkerW = 3.0f;
        const math::Vec4 marker_col{1.24f, 1.10f, 0.74f, 0.98f};
        const float x_65 = boss_rect.x + boss_rect.w * 0.65f - kMarkerW * 0.5f;
        const float x_35 = boss_rect.x + boss_rect.w * 0.35f - kMarkerW * 0.5f;
        solid_rect({x_65, boss_rect.y - 3.0f, kMarkerW, boss_rect.h + 6.0f}, marker_col, 8.70f);
        solid_rect({x_35, boss_rect.y - 3.0f, kMarkerW, boss_rect.h + 6.0f}, marker_col, 8.70f);
    }

    // -------------------------------------------------------------------------
    // 5. Virtual Touch Controls Overlay (when active or forced)
    // -------------------------------------------------------------------------
    if (touch_pad != nullptr && (force_show_touch || touch_pad->should_render(input_.active_device))) {
        const float base_opacity = math::clamp(touch_pad->config().opacity, 0.2f, 1.0f);
        for (const input::VirtualTouchButton& btn : touch_pad->buttons()) {
            const bool held = input_.is_held(btn.action);
            const float eff_alpha = math::saturate(base_opacity * (held ? 1.25f : 1.0f));

            math::Vec4 circle_tint{0.92f, 0.92f, 0.96f, eff_alpha};
            if (btn.is_primary_attack) {
                circle_tint = {
                    math::lerp(hud.hero_aura_color.x * 1.15f, 1.0f, held ? 0.35f : 0.10f),
                    math::lerp(hud.hero_aura_color.y * 1.15f, 1.0f, held ? 0.35f : 0.10f),
                    math::lerp(hud.hero_aura_color.z * 1.15f, 1.0f, held ? 0.35f : 0.10f),
                    eff_alpha
                };
            } else if (held) {
                circle_tint = {1.12f, 1.08f, 1.00f, eff_alpha};
            }

            if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
                emit_ui_quad(btn.visual_rect, ui_atlas_->uv_touch_circle, circle_tint, 8.40f);
                if (btn.is_potion) {
                    const float icon_s = std::min(btn.visual_rect.w, btn.visual_rect.h) * 0.54f;
                    const input::LogicalRect icon_rect{
                        btn.visual_rect.x + (btn.visual_rect.w - icon_s) * 0.5f,
                        btn.visual_rect.y + (btn.visual_rect.h - icon_s) * 0.5f - 6.0f,
                        icon_s,
                        icon_s
                    };
                    emit_ui_quad(icon_rect, ui_atlas_->uv_potion_icon, {1.0f, 1.0f, 1.0f, eff_alpha}, 8.55f);
                }
            }

            if (!btn.label_key.empty()) {
                TextStyle touch_ts{};
                touch_ts.font = FontId::BodyUi;
                touch_ts.size_px = 20.0f;
                touch_ts.outline_px = 2.0f;
                touch_ts.color = {1.24f, 1.20f, 1.16f, eff_alpha};
                const float label_y = btn.is_potion
                    ? (btn.visual_rect.y + btn.visual_rect.h - 26.0f)
                    : (btn.visual_rect.y + (btn.visual_rect.h - touch_ts.size_px) * 0.5f);
                label(
                    {btn.visual_rect.x + btn.visual_rect.w * 0.5f, label_y},
                    btn.label_key,
                    touch_ts,
                    TextAlign::Center,
                    btn.visual_rect.w,
                    8.85f);
            }
        }
    }
}

// =============================================================================
// Prompt 3.1 — Structural Art-Review Screens (Zero Gameplay / Zero Baked Text)
// =============================================================================

int UiContext::draw_options_menu(const math::Vec4& accent) {
    draw_menu_backdrop(0.42f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(880.0f, safe.w);
    const float ph = std::min(760.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.tint = {0.09f, 0.08f, 0.13f, 0.98f};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 58.0f;
    title_ts.color = {1.32f, 1.24f, 1.12f, 1.0f};
    title_ts.outline_px = 2.5f;
    label({pr.x + pr.w * 0.5f, pr.y + 42.0f}, "opcoes.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    solid_rect({pr.x + 76.0f, pr.y + 124.0f, pw - 152.0f, 3.0f}, {accent.x, accent.y, accent.z, 0.85f}, 8.3f);

    constexpr std::array<std::string_view, 6> kKeys = {
        "opcoes.idioma",
        "opcoes.controles",
        "opcoes.toque_tamanho",
        "opcoes.toque_opacidade",
        "opcoes.toque_espelho",
        "opcoes.voltar"
    };
    const float bw = std::min(620.0f, pw - 140.0f);
    const float bh = 68.0f;
    const float gap = 16.0f;
    const float bx = pr.x + (pw - bw) * 0.5f;
    const float sy = pr.y + 158.0f;

    int activated = -1;
    for (int i = 0; i < 6; ++i) {
        const ButtonVisualState st = (i == 0)
            ? ButtonVisualState::Focus
            : (i == 2 ? ButtonVisualState::Pressed : (i == 4 ? ButtonVisualState::Disabled : ButtonVisualState::Normal));
        const input::LogicalRect br{bx, sy + static_cast<float>(i) * (bh + gap), bw, bh};
        if (button_ex(br, kKeys[static_cast<std::size_t>(i)], st, accent, true)) {
            activated = i;
        }
    }
    return activated;
}

int UiContext::draw_skill_prep_screen(int selected_slot, const math::Vec4& accent) {
    draw_menu_backdrop(0.45f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1380.0f, safe.w);
    const float ph = std::min(780.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.tint = {0.09f, 0.08f, 0.13f, 0.98f};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 54.0f;
    title_ts.color = {1.32f, 1.24f, 1.12f, 1.0f};
    title_ts.outline_px = 2.5f;
    label({pr.x + pr.w * 0.5f, pr.y + 42.0f}, "habilidades.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 24.0f;
    sub_ts.color = {1.15f, 1.10f, 1.04f, 0.96f};
    sub_ts.outline_px = 2.0f;
    label({pr.x + pr.w * 0.5f, pr.y + 112.0f}, "habilidades.subtitulo", sub_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    constexpr std::array<std::string_view, 4> kDescKeys = {
        "habilidades.desc_slot1",
        "habilidades.desc_slot2",
        "habilidades.desc_slot3",
        "habilidades.desc_slot4"
    };
    const float card_w = 220.0f;
    const float card_h = 240.0f;
    const float card_gap = 24.0f;
    const float left_x = pr.x + 84.0f;
    const float row_y = pr.y + 186.0f;
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();

    for (int i = 0; i < 4; ++i) {
        const input::LogicalRect cr{left_x + static_cast<float>(i) * (card_w + card_gap), row_y, card_w, card_h};
        const bool is_sel = (i == selected_slot);
        const bool is_locked = (i == 3);
        PanelStyle cs{};
        cs.tint = {0.10f, 0.09f, 0.14f, 0.96f};
        cs.accent_color = is_sel ? accent : math::Vec4{0.34f, 0.32f, 0.38f, 0.85f};
        cs.draw_border = true;
        panel(cr, cs, 8.20f);

        if (ui_atlas_ != nullptr && ui_atlas_->valid() && ui_atlas_->has_slot_icons) {
            const float is = 116.0f;
            const input::LogicalRect ir{cr.x + (cr.w - is) * 0.5f, cr.y + 34.0f, is, is};
            emit_ui_quad(
                ir,
                is_locked ? ui_atlas_->uv_lock_icon : ui_atlas_->slot_uv(static_cast<std::size_t>(i)),
                is_locked ? math::Vec4{0.72f, 0.70f, 0.76f, 0.90f} : math::Vec4{1.0f, 1.0f, 1.0f, 1.0f},
                8.50f);
        }

        const std::string slot_num = u32_to_string(static_cast<std::uint32_t>(i + 1));
        const std::array<NamedFormatArg, 1> sargs = {{{"num", slot_num}}};
        TextStyle cts{};
        cts.font = FontId::BodyUi;
        cts.size_px = 24.0f;
        cts.outline_px = 2.0f;
        cts.color = is_sel ? math::Vec4{1.34f, 1.28f, 1.16f, 1.0f} : math::Vec4{1.12f, 1.08f, 1.02f, 0.98f};
        label_raw(
            {cr.x + cr.w * 0.5f, cr.y + cr.h - 54.0f},
            table.format_tr("hud.slot_label", sargs),
            cts,
            TextAlign::Center,
            cr.w - 20.0f,
            9.0f);
    }

    const std::size_t sel_idx = static_cast<std::size_t>(std::clamp(selected_slot, 0, 3));
    const input::LogicalRect desc_r{left_x, row_y + card_h + 28.0f, card_w * 4.0f + card_gap * 3.0f, 110.0f};
    PanelStyle ds{};
    ds.accent_color = accent;
    ds.draw_border = true;
    panel(desc_r, ds, 8.20f);
    label(
        {desc_r.x + 42.0f, desc_r.y + 38.0f},
        kDescKeys[sel_idx],
        sub_ts,
        TextAlign::Left,
        desc_r.w - 84.0f,
        9.0f);

    const float btn_w = 240.0f;
    const float btn_x = pr.x + pr.w - btn_w - 64.0f;
    (void)button_ex({btn_x, row_y + 18.0f, btn_w, 66.0f}, "habilidades.equipado", ButtonVisualState::Focus, accent, true);
    (void)button_ex({btn_x, row_y + 102.0f, btn_w, 66.0f}, "habilidades.preview", ButtonVisualState::Normal, accent, true);
    (void)button_ex({btn_x, row_y + 186.0f, btn_w, 66.0f}, "habilidades.bloqueado", ButtonVisualState::Disabled, accent, true);
    (void)button_ex({pr.x + pr.w * 0.5f - 180.0f, pr.y + ph - 122.0f, 360.0f, 68.0f}, "opcoes.voltar", ButtonVisualState::Normal, accent, true);
    return -1;
}

int UiContext::draw_shop_screen(std::uint32_t coins, const math::Vec4& accent) {
    draw_menu_backdrop(0.45f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1380.0f, safe.w);
    const float ph = std::min(780.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.tint = {0.09f, 0.08f, 0.13f, 0.98f};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 56.0f;
    title_ts.color = {1.32f, 1.24f, 1.12f, 1.0f};
    title_ts.outline_px = 2.5f;
    label({pr.x + pr.w * 0.5f, pr.y + 42.0f}, "loja.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
    const std::string coin_str = u32_to_string(coins);
    const std::array<NamedFormatArg, 1> cargs = {{{"qtd", coin_str}}};
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad({pr.x + pr.w - 310.0f, pr.y + 52.0f, 44.0f, 44.0f}, ui_atlas_->uv_coin_icon, {1.0f, 1.0f, 1.0f, 1.0f}, 8.6f);
    }
    TextStyle cts{};
    cts.font = FontId::BodyUi;
    cts.size_px = 26.0f;
    cts.outline_px = 2.0f;
    cts.color = {1.30f, 1.20f, 0.94f, 1.0f};
    label_raw({pr.x + pr.w - 254.0f, pr.y + 60.0f}, table.format_tr("loja.moedas_fmt", cargs), cts, TextAlign::Left, 200.0f, 9.0f);

    constexpr std::array<std::string_view, 4> kItemKeys = {
        "loja.item_pocao",
        "loja.item_runa",
        "loja.item_reliquia",
        "loja.item_bloqueado"
    };
    const float cw = 280.0f;
    const float ch = 360.0f;
    const float gap = 28.0f;
    const float total_w = cw * 4.0f + gap * 3.0f;
    const float sx = pr.x + (pw - total_w) * 0.5f;
    const float sy = pr.y + 168.0f;

    for (int i = 0; i < 4; ++i) {
        const input::LogicalRect cr{sx + static_cast<float>(i) * (cw + gap), sy, cw, ch};
        PanelStyle cs{};
        cs.accent_color = (i == 0) ? accent : math::Vec4{0.34f, 0.32f, 0.38f, 0.85f};
        cs.draw_border = true;
        panel(cr, cs, 8.20f);

        if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
            const art::UvRect uv = (i == 0)
                ? ui_atlas_->uv_potion_icon
                : (i == 1 ? ui_atlas_->uv_rune_icon : (i == 2 ? ui_atlas_->uv_coin_icon : ui_atlas_->uv_lock_icon));
            emit_ui_quad(
                {cr.x + (cr.w - 116.0f) * 0.5f, cr.y + 42.0f, 116.0f, 116.0f},
                uv,
                (i == 3) ? math::Vec4{0.72f, 0.70f, 0.76f, 0.90f} : math::Vec4{1.0f, 1.0f, 1.0f, 1.0f},
                8.55f);
        }

        TextStyle its{};
        its.font = FontId::BodyUi;
        its.size_px = 24.0f;
        its.outline_px = 2.0f;
        its.color = {1.26f, 1.22f, 1.14f, 1.0f};
        label({cr.x + cr.w * 0.5f, cr.y + 186.0f}, kItemKeys[static_cast<std::size_t>(i)], its, TextAlign::Center, cr.w - 32.0f, 9.0f);

        const ButtonVisualState bst = (i == 0)
            ? ButtonVisualState::Focus
            : (i == 2 ? ButtonVisualState::Pressed : (i == 3 ? ButtonVisualState::Disabled : ButtonVisualState::Normal));
        const std::string_view bkey = (i == 3) ? "loja.indisponivel" : "loja.comprar";
        (void)button_ex({cr.x + 26.0f, cr.y + cr.h - 94.0f, cr.w - 52.0f, 64.0f}, bkey, bst, accent, true);
    }

    (void)button_ex({pr.x + pr.w * 0.5f - 180.0f, pr.y + ph - 122.0f, 360.0f, 68.0f}, "opcoes.voltar", ButtonVisualState::Normal, accent, true);
    return -1;
}

int UiContext::draw_death_screen(const math::Vec4& accent) {
    draw_menu_backdrop(0.72f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(780.0f, safe.w);
    const float ph = std::min(520.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.accent_color = {0.42f, 0.14f, 0.18f, 0.85f};
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 64.0f;
    title_ts.color = {1.12f, 0.30f, 0.34f, 1.0f};
    title_ts.outline_px = 2.5f;
    label({pr.x + pr.w * 0.5f, pr.y + 72.0f}, "morte.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 26.0f;
    sub_ts.color = {1.12f, 1.06f, 1.02f, 0.96f};
    sub_ts.outline_px = 2.0f;
    label({pr.x + pr.w * 0.5f, pr.y + 162.0f}, "morte.subtitulo", sub_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    const float bw = 420.0f;
    (void)button_ex({pr.x + (pw - bw) * 0.5f, pr.y + 248.0f, bw, 72.0f}, "morte.tentar_novamente", ButtonVisualState::Focus, accent, true);
    (void)button_ex({pr.x + (pw - bw) * 0.5f, pr.y + 340.0f, bw, 72.0f}, "morte.menu", ButtonVisualState::Normal, accent, true);
    return -1;
}

int UiContext::draw_victory_screen(const math::Vec4& accent) {
    draw_menu_backdrop(0.50f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(780.0f, safe.w);
    const float ph = std::min(520.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 68.0f;
    title_ts.color = {1.38f, 1.24f, 0.90f, 1.0f};
    title_ts.outline_px = 2.5f;
    label({pr.x + pr.w * 0.5f, pr.y + 72.0f}, "vitoria.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 26.0f;
    sub_ts.color = {1.22f, 1.18f, 1.10f, 1.0f};
    sub_ts.outline_px = 2.0f;
    label({pr.x + pr.w * 0.5f, pr.y + 162.0f}, "vitoria.subtitulo", sub_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    const float bw = 420.0f;
    (void)button_ex({pr.x + (pw - bw) * 0.5f, pr.y + 248.0f, bw, 72.0f}, "vitoria.continuar", ButtonVisualState::Focus, accent, true);
    (void)button_ex({pr.x + (pw - bw) * 0.5f, pr.y + 340.0f, bw, 72.0f}, "vitoria.menu", ButtonVisualState::Normal, accent, true);
    return -1;
}

} // namespace umbra::ui
