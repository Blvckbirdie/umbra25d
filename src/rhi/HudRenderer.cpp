#include "umbra/rhi/HudRenderer.hpp"
#include "umbra/ui/Localization.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>

namespace umbra::rhi {
namespace {

struct ColorRgba {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;
};

constexpr ColorRgba scale_alpha(ColorRgba c, float factor) noexcept {
    const float clamped = std::clamp(factor, 0.0f, 1.0f);
    return {
        c.r,
        c.g,
        c.b,
        static_cast<uint8_t>(std::lround(static_cast<float>(c.a) * clamped))
    };
}

constexpr ColorRgba lerp_color(ColorRgba a, ColorRgba b, float t) noexcept {
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto mix_u8 = [u](uint8_t x, uint8_t y) noexcept -> uint8_t {
        const float v = static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * u;
        return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
    };
    return {mix_u8(a.r, b.r), mix_u8(a.g, b.g), mix_u8(a.b, b.b), mix_u8(a.a, b.a)};
}

[[nodiscard]] std::string_view bounded_snprintf_view(
    const char* buf,
    std::size_t buf_size,
    int written) noexcept {
    if (written <= 0 || buf_size == 0U) {
        return {};
    }
    const std::size_t max_len = buf_size - 1U;
    return std::string_view(buf, std::min(static_cast<std::size_t>(written), max_len));
}

struct Canvas {
    std::span<uint8_t> pixels;
    int32_t width = 0;
    int32_t height = 0;
    uint32_t channels = 3U;

    void blend_pixel(int32_t x, int32_t y, ColorRgba col) const noexcept {
        if (x < 0 || y < 0 || x >= width || y >= height || col.a == 0U) {
            return;
        }
        const std::size_t off =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
             static_cast<std::size_t>(x)) *
            static_cast<std::size_t>(channels);

        if (channels == 3U) {
            if (col.a == 255U) {
                pixels[off + 0U] = col.r;
                pixels[off + 1U] = col.g;
                pixels[off + 2U] = col.b;
                return;
            }
            const uint32_t alpha = col.a;
            const uint32_t inv_alpha = 255U - alpha;
            pixels[off + 0U] = static_cast<uint8_t>((pixels[off + 0U] * inv_alpha + col.r * alpha + 127U) / 255U);
            pixels[off + 1U] = static_cast<uint8_t>((pixels[off + 1U] * inv_alpha + col.g * alpha + 127U) / 255U);
            pixels[off + 2U] = static_cast<uint8_t>((pixels[off + 2U] * inv_alpha + col.b * alpha + 127U) / 255U);
            return;
        }

        // Exact Porter-Duff straight-alpha source-over for RGBA8 HUD overlay texture
        if (col.a == 255U) {
            pixels[off + 0U] = col.r;
            pixels[off + 1U] = col.g;
            pixels[off + 2U] = col.b;
            pixels[off + 3U] = 255U;
            return;
        }
        const uint32_t dst_a = pixels[off + 3U];
        if (dst_a == 0U) {
            pixels[off + 0U] = col.r;
            pixels[off + 1U] = col.g;
            pixels[off + 2U] = col.b;
            pixels[off + 3U] = col.a;
            return;
        }

        const uint32_t src_a = col.a;
        const uint32_t inv_src_a = 255U - src_a;
        const uint32_t dst_contrib = (dst_a * inv_src_a + 127U) / 255U;
        const uint32_t out_a = std::min(255U, src_a + dst_contrib);
        if (out_a == 0U) {
            pixels[off + 3U] = 0U;
            return;
        }

        pixels[off + 0U] = static_cast<uint8_t>(
            std::min(255U, (col.r * src_a + pixels[off + 0U] * dst_contrib + out_a / 2U) / out_a));
        pixels[off + 1U] = static_cast<uint8_t>(
            std::min(255U, (col.g * src_a + pixels[off + 1U] * dst_contrib + out_a / 2U) / out_a));
        pixels[off + 2U] = static_cast<uint8_t>(
            std::min(255U, (col.b * src_a + pixels[off + 2U] * dst_contrib + out_a / 2U) / out_a));
        pixels[off + 3U] = static_cast<uint8_t>(out_a);
    }

    void fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, ColorRgba col) const noexcept {
        if (w <= 0 || h <= 0 || col.a == 0U) {
            return;
        }
        const int32_t x0 = std::max(0, x);
        const int32_t y0 = std::max(0, y);
        const int32_t x1 = static_cast<int32_t>(
            std::min<int64_t>(width, static_cast<int64_t>(x) + static_cast<int64_t>(w)));
        const int32_t y1 = static_cast<int32_t>(
            std::min<int64_t>(height, static_cast<int64_t>(y) + static_cast<int64_t>(h)));
        for (int32_t py = y0; py < y1; ++py) {
            for (int32_t px = x0; px < x1; ++px) {
                blend_pixel(px, py, col);
            }
        }
    }

    void fill_gradient_h(
        int32_t x,
        int32_t y,
        int32_t w,
        int32_t h,
        ColorRgba left_col,
        ColorRgba right_col) const noexcept {
        if (w <= 0 || h <= 0) {
            return;
        }
        const int32_t x0 = std::max(0, x);
        const int32_t y0 = std::max(0, y);
        const int32_t x1 = static_cast<int32_t>(
            std::min<int64_t>(width, static_cast<int64_t>(x) + static_cast<int64_t>(w)));
        const int32_t y1 = static_cast<int32_t>(
            std::min<int64_t>(height, static_cast<int64_t>(y) + static_cast<int64_t>(h)));
        const float denom = static_cast<float>(std::max(w - 1, 1));
        for (int32_t px = x0; px < x1; ++px) {
            const float t = static_cast<float>(px - x) / denom;
            const ColorRgba col = lerp_color(left_col, right_col, t);
            for (int32_t py = y0; py < y1; ++py) {
                blend_pixel(px, py, col);
            }
        }
    }

    void stroke_rect(
        int32_t x,
        int32_t y,
        int32_t w,
        int32_t h,
        int32_t thickness,
        ColorRgba col) const noexcept {
        if (w <= 0 || h <= 0 || thickness <= 0) {
            return;
        }
        const int32_t t = std::min({thickness, w, h});
        fill_rect(x, y, w, t, col);
        const int32_t bot_y = std::max(y + t, y + h - t);
        const int32_t bot_h = (y + h) - bot_y;
        if (bot_h > 0) {
            fill_rect(x, bot_y, w, bot_h, col);
        }
        const int32_t mid_h = bot_y - (y + t);
        if (mid_h > 0) {
            fill_rect(x, y + t, t, mid_h, col);
            const int32_t right_x = std::max(x + t, x + w - t);
            const int32_t right_w = (x + w) - right_x;
            if (right_w > 0) {
                fill_rect(right_x, y + t, right_w, mid_h, col);
            }
        }
    }

    void draw_gothic_panel(
        int32_t x,
        int32_t y,
        int32_t w,
        int32_t h,
        int32_t scale,
        ColorRgba bg,
        ColorRgba border,
        ColorRgba accent) const noexcept {
        // Outer drop shadow
        fill_rect(x + scale, y + scale, w, h, {4, 5, 10, static_cast<uint8_t>(bg.a / 2U)});
        // Main translucent dark obsidian panel
        fill_rect(x, y, w, h, bg);
        // Subtle top inner sheen
        fill_rect(x + scale, y + scale, std::max(0, w - 2 * scale), scale, {180, 195, 235, 22});
        // Outer dark edge + inner metallic/gold filigree frame
        stroke_rect(x, y, w, h, scale, {8, 10, 18, 240});
        stroke_rect(x + scale, y + scale, w - 2 * scale, h - 2 * scale, scale, border);
        // Corner gothic rivets
        const int32_t r_sz = scale * 2;
        if (w >= r_sz * 3 && h >= r_sz * 3) {
            fill_rect(x, y, r_sz, r_sz, accent);
            fill_rect(x + w - r_sz, y, r_sz, r_sz, accent);
            fill_rect(x, y + h - r_sz, r_sz, r_sz, accent);
            fill_rect(x + w - r_sz, y + h - r_sz, r_sz, r_sz, accent);
        }
    }
};

// =============================================================================
// DEBUG/LEGACY ONLY — Embedded 5x7 Bitmap Font
// Never used by Blood Song game UI/HUD (which renders via umbra::ui::FontAtlas
// and vk_sprite25d). Retained strictly for engine debug/legacy HUD overlays.
// (bit 4 = leftmost pixel, bit 0 = rightmost)
// =============================================================================

using Glyph5x7 = std::array<uint8_t, 7>;

[[nodiscard]] constexpr Glyph5x7 glyph_for_char(char ch) noexcept {
    if (ch >= 'a' && ch <= 'z') {
        ch = static_cast<char>(ch - 'a' + 'A');
    }
    switch (ch) {
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
        case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
        case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
        case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
        case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
        case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
        case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
        case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
        case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
        case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
        case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
        case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};

        case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
        case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
        case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
        case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
        case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
        case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
        case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
        case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
        case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};

        case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
        case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06};
        case ',': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x04};
        case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
        case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
        case '%': return {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03};
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case '\'': return {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00};
        default: return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

// Decode next ASCII character (folding Portuguese UTF-8 accents, '×', and em/en-dash)
[[nodiscard]] char next_decoded_char(std::string_view text, std::size_t& idx) noexcept {
    const unsigned char c0 = static_cast<unsigned char>(text[idx]);
    if (c0 < 0x80U) {
        idx += 1U;
        return static_cast<char>(c0);
    }
    // UTF-8 2-byte Latin-1 Supplement (0xC3 xx: PT-BR accented letters & multiplication sign '×')
    if (c0 == 0xC3U && idx + 1U < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[idx + 1U]);
        idx += 2U;
        switch (c1) {
            case 0x80U: case 0x81U: case 0x82U: case 0x83U: case 0x84U:
            case 0xA0U: case 0xA1U: case 0xA2U: case 0xA3U: case 0xA4U:
                return 'A';
            case 0x87U: case 0xA7U:
                return 'C';
            case 0x88U: case 0x89U: case 0x8AU: case 0x8BU:
            case 0xA8U: case 0xA9U: case 0xAAU: case 0xABU:
                return 'E';
            case 0x8CU: case 0x8DU: case 0x8EU: case 0x8FU:
            case 0xACU: case 0xADU: case 0xAEU: case 0xAFU:
                return 'I';
            case 0x92U: case 0x93U: case 0x94U: case 0x95U: case 0x96U:
            case 0xB2U: case 0xB3U: case 0xB4U: case 0xB5U: case 0xB6U:
                return 'O';
            case 0x97U:
                return 'X';
            case 0x99U: case 0x9AU: case 0x9BU: case 0x9CU:
            case 0xB9U: case 0xBAU: case 0xBBU: case 0xBCU:
                return 'U';
            default:
                return ' ';
        }
    }
    // UTF-8 3-byte em-dash (E2 80 94) or en-dash (E2 80 93)
    if (c0 == 0xE2U && idx + 2U < text.size() &&
        static_cast<unsigned char>(text[idx + 1U]) == 0x80U) {
        const unsigned char c2 = static_cast<unsigned char>(text[idx + 2U]);
        idx += 3U;
        if (c2 == 0x94U || c2 == 0x93U) {
            return '-';
        }
        return ' ';
    }
    // Skip any other multi-byte UTF-8 sequence safely
    idx += 1U;
    while (idx < text.size() &&
           (static_cast<unsigned char>(text[idx]) & 0xC0U) == 0x80U) {
        idx += 1U;
    }
    return ' ';
}

[[nodiscard]] int32_t measure_text_width(std::string_view text, int32_t scale) noexcept {
    int32_t count = 0;
    std::size_t idx = 0U;
    while (idx < text.size()) {
        (void)next_decoded_char(text, idx);
        count += 1;
    }
    if (count == 0) {
        return 0;
    }
    return (count * 6 - 1) * scale;
}

void draw_text(
    const Canvas& canvas,
    int32_t x,
    int32_t y,
    std::string_view text,
    int32_t scale,
    ColorRgba fg,
    ColorRgba shadow = {4, 4, 8, 225}) noexcept {
    if (text.empty() || scale <= 0 || fg.a == 0U) {
        return;
    }
    const ColorRgba eff_shadow = scale_alpha(shadow, static_cast<float>(fg.a) / 255.0f);
    int32_t cursor_x = x;
    std::size_t idx = 0U;

    while (idx < text.size()) {
        const char ch = next_decoded_char(text, idx);
        const Glyph5x7 g = glyph_for_char(ch);
        for (int32_t row = 0; row < 7; ++row) {
            const uint8_t bits = g[static_cast<std::size_t>(row)];
            if (bits == 0U) {
                continue;
            }
            for (int32_t col = 0; col < 5; ++col) {
                if ((bits & (1U << (4 - col))) == 0U) {
                    continue;
                }
                const int32_t px = cursor_x + col * scale;
                const int32_t py = y + row * scale;
                canvas.fill_rect(px + scale, py + scale, scale, scale, eff_shadow);
                canvas.fill_rect(px, py, scale, scale, fg);
            }
        }
        cursor_x += 6 * scale;
    }
}

[[nodiscard]] std::string_view tr_safe(std::string_view key) noexcept {
    return umbra::ui::default_localization().tr(key);
}

[[nodiscard]] std::string format_tr_safe(
    std::string_view key,
    std::initializer_list<umbra::ui::NamedFormatArg> args) noexcept {
    try {
        return umbra::ui::default_localization().format_tr(
            key,
            std::span<const umbra::ui::NamedFormatArg>(args.begin(), args.size()));
    } catch (...) {
        return {};
    }
}

[[nodiscard]] std::string_view roman_phase(uint8_t phase) noexcept {
    switch (phase) {
        case 1U: return tr_safe("hud.roman.1");
        case 2U: return tr_safe("hud.roman.2");
        case 3U: return tr_safe("hud.roman.3");
        case 4U: return tr_safe("hud.roman.4");
        default: return tr_safe("hud.roman.1");
    }
}

// =============================================================================
// HUD Region Compositors
// =============================================================================

void draw_top_left_player_hud(
    const Canvas& canvas,
    const HudState& hud,
    int32_t scale) noexcept {
    const int32_t margin = 10 * scale;
    const int32_t pad = 6 * scale;
    const int32_t max_avail_w = std::max(16 * scale, canvas.width - 2 * margin - 2 * pad);
    const int32_t bar_w = std::min(std::clamp(canvas.width / 4, 112 * scale, 220 * scale), max_avail_w);
    const int32_t bar_h = 10 * scale;
    const int32_t panel_w = bar_w + pad * 2;
    const int32_t panel_h = pad * 2 + 9 * scale + bar_h + 2 * scale;

    canvas.draw_gothic_panel(
        margin,
        margin,
        panel_w,
        panel_h,
        scale,
        {10, 12, 22, 198},
        {118, 126, 158, 225},
        {198, 160, 82, 235});

    const float max_hp = std::max(hud.player_max_hp, 1.0f);
    const float cur_hp = std::clamp(hud.player_hp, 0.0f, max_hp);
    const float hp_ratio = std::clamp(cur_hp / max_hp, 0.0f, 1.0f);

    std::array<char, 24> cur_buf{};
    std::array<char, 24> max_buf{};
    const int cur_len = std::snprintf(cur_buf.data(), cur_buf.size(), "%d", static_cast<int>(std::lround(cur_hp)));
    const int max_len = std::snprintf(max_buf.data(), max_buf.size(), "%d", static_cast<int>(std::lround(max_hp)));
    const std::string hp_label = format_tr_safe(
        "hud.hp_fmt",
        {
            {"cur", bounded_snprintf_view(cur_buf.data(), cur_buf.size(), cur_len)},
            {"max", bounded_snprintf_view(max_buf.data(), max_buf.size(), max_len)}
        });

    draw_text(canvas, margin + pad, margin + pad, hp_label, scale, {236, 238, 248, 255});

    // Crimson vitality bar with dark trough, horizontal gradient & specular top strip
    const int32_t bx = margin + pad;
    const int32_t by = margin + pad + 10 * scale;
    canvas.fill_rect(bx, by, bar_w, bar_h, {22, 10, 18, 235});
    canvas.stroke_rect(bx, by, bar_w, bar_h, scale, {84, 72, 92, 235});

    const int32_t inner_w = std::max(0, bar_w - 2 * scale);
    const int32_t inner_h = std::max(0, bar_h - 2 * scale);
    const int32_t fill_w = std::clamp(
        static_cast<int32_t>(std::lround(static_cast<float>(inner_w) * hp_ratio)),
        0,
        inner_w);

    if (fill_w > 0 && inner_h > 0) {
        canvas.fill_gradient_h(
            bx + scale,
            by + scale,
            fill_w,
            inner_h,
            {148, 16, 36, 255},
            {228, 44, 62, 255});
        // Specular gloss highlight along top edge of HP fill
        const int32_t spec_h = std::max(1, inner_h / 3);
        canvas.fill_rect(bx + scale, by + scale, fill_w, spec_h, {255, 190, 200, 95});
        // Subtle bright ember edge at right end of health fill (clamped inside inner bar)
        if (fill_w < inner_w) {
            const int32_t ember_w = std::min(scale, fill_w);
            const int32_t ember_x = bx + scale + fill_w - ember_w;
            canvas.fill_rect(ember_x, by + scale, ember_w, inner_h, {255, 224, 210, 220});
        }
    }

    // Combat badges below HP panel: COMBO NX and DODGE N
    int32_t badge_x = margin;
    const int32_t badge_y = margin + panel_h + 5 * scale;
    const int32_t badge_h = 13 * scale;

    if (hud.combo_count > 0U) {
        std::array<char, 24> hits_buf{};
        const int len = std::snprintf(hits_buf.data(), hits_buf.size(), "%u", hud.combo_count);
        const std::string label = format_tr_safe(
            "hud.combo_fmt",
            {{"hits", bounded_snprintf_view(hits_buf.data(), hits_buf.size(), len)}});
        const int32_t text_w = measure_text_width(label, scale);
        const int32_t bw = text_w + 10 * scale;

        canvas.draw_gothic_panel(
            badge_x,
            badge_y,
            bw,
            badge_h,
            scale,
            {34, 16, 12, 210},
            {218, 146, 52, 240},
            {255, 210, 96, 255});
        draw_text(
            canvas,
            badge_x + 5 * scale,
            badge_y + 3 * scale,
            label,
            scale,
            {255, 222, 118, 255});
        badge_x += bw + 5 * scale;
    }

    if (hud.perfect_dodges > 0U) {
        std::array<char, 24> dodge_buf{};
        const int len = std::snprintf(dodge_buf.data(), dodge_buf.size(), "%u", hud.perfect_dodges);
        const std::string label = format_tr_safe(
            "hud.dodge_fmt",
            {{"count", bounded_snprintf_view(dodge_buf.data(), dodge_buf.size(), len)}});
        const int32_t text_w = measure_text_width(label, scale);
        const int32_t bw = text_w + 10 * scale;

        canvas.draw_gothic_panel(
            badge_x,
            badge_y,
            bw,
            badge_h,
            scale,
            {12, 22, 42, 210},
            {84, 178, 245, 240},
            {168, 238, 255, 255});
        draw_text(
            canvas,
            badge_x + 5 * scale,
            badge_y + 3 * scale,
            label,
            scale,
            {165, 234, 255, 255});
    }
}

void draw_top_right_minimap_hud(
    const Canvas& canvas,
    const HudState& hud,
    int32_t scale) noexcept {
    if (hud.room_name.empty() && hud.minimap_rooms.empty()) {
        return;
    }

    const int32_t margin = 10 * scale;
    const int32_t pad = 6 * scale;
    int32_t cur_y = margin;

    // Room title right-aligned in upper right corner
    if (!hud.room_name.empty()) {
        const int32_t title_w = measure_text_width(hud.room_name, scale);
        const int32_t box_w = title_w + 10 * scale;
        const int32_t box_h = 13 * scale;
        const int32_t box_x = canvas.width - margin - box_w;
        canvas.draw_gothic_panel(
            box_x,
            cur_y,
            box_w,
            box_h,
            scale,
            {10, 12, 24, 195},
            {112, 124, 162, 225},
            {194, 162, 92, 235});
        draw_text(
            canvas,
            box_x + 5 * scale,
            cur_y + 3 * scale,
            hud.room_name,
            scale,
            {224, 232, 252, 255});
        cur_y += box_h + 4 * scale;
    }

    // Castlevania: SoTN style grid minimap
    if (hud.minimap_rooms.empty()) {
        return;
    }

    int32_t min_gx = std::numeric_limits<int32_t>::max();
    int32_t max_gx = std::numeric_limits<int32_t>::min();
    int32_t min_gy = std::numeric_limits<int32_t>::max();
    int32_t max_gy = std::numeric_limits<int32_t>::min();

    for (const MinimapRoomHud& r : hud.minimap_rooms) {
        min_gx = std::min(min_gx, r.grid_x);
        max_gx = std::max(max_gx, r.grid_x);
        min_gy = std::min(min_gy, r.grid_y);
        max_gy = std::max(max_gy, r.grid_y);
    }

    const int32_t cols = std::max(1, max_gx - min_gx + 1);
    const int32_t rows = std::max(1, max_gy - min_gy + 1);

    const int32_t cell_w = 14 * scale;
    const int32_t cell_h = 9 * scale;
    const int32_t gap = scale;
    const int32_t grid_w = cols * cell_w + (cols - 1) * gap;
    const int32_t grid_h = rows * cell_h + (rows - 1) * gap;

    const int32_t panel_w = std::max(grid_w + pad * 2, 54 * scale);
    const int32_t panel_h = std::max(grid_h + pad * 2, 28 * scale);
    const int32_t panel_x = canvas.width - margin - panel_w;

    canvas.draw_gothic_panel(
        panel_x,
        cur_y,
        panel_w,
        panel_h,
        scale,
        {8, 10, 22, 204},
        {98, 118, 174, 230},
        {178, 198, 245, 240});

    const int32_t origin_x = panel_x + (panel_w - grid_w) / 2;
    const int32_t origin_y = cur_y + (panel_h - grid_h) / 2;

    // First pass: draw unvisited & visited cells; second pass: current room highlight on top
    auto draw_room_cell = [&](const MinimapRoomHud& r) noexcept {
        const int32_t cx = origin_x + (r.grid_x - min_gx) * (cell_w + gap);
        const int32_t cy = origin_y + (max_gy - r.grid_y) * (cell_h + gap);

        if (!r.visited && !r.current) {
            // Subtle unexplored silhouette hint
            canvas.fill_rect(cx, cy, cell_w, cell_h, {18, 22, 40, 120});
            canvas.stroke_rect(cx, cy, cell_w, cell_h, scale, {48, 58, 92, 150});
            return;
        }

        // SoTN indigo-blue room fill (brighter azure when cleared)
        const ColorRgba fill = r.current
            ? ColorRgba{54, 118, 222, 245}
            : (r.cleared ? ColorRgba{44, 96, 194, 238} : ColorRgba{30, 68, 158, 232});
        canvas.fill_rect(cx, cy, cell_w, cell_h, fill);

        // Room outline: glowing cyan-white on current room, crisp silver-blue on visited rooms
        const ColorRgba border = r.current
            ? ColorRgba{185, 250, 255, 255}
            : ColorRgba{176, 206, 248, 235};
        canvas.stroke_rect(cx, cy, cell_w, cell_h, scale, border);

        if (r.current) {
            // Subtle outer glow halo around active room cell
            canvas.stroke_rect(
                cx - scale,
                cy - scale,
                cell_w + 2 * scale,
                cell_h + 2 * scale,
                scale,
                {110, 228, 255, 130});
        }

        // Markers inside cell: golden dot for checkpoint, crimson dot for boss room
        const int32_t mid_x = cx + cell_w / 2;
        const int32_t mid_y = cy + cell_h / 2;
        const int32_t dot_sz = std::max(2 * scale, 3);

        if (r.has_checkpoint) {
            const int32_t dx = r.is_boss ? (mid_x - dot_sz) : (mid_x - dot_sz / 2);
            canvas.fill_rect(dx, mid_y - dot_sz / 2, dot_sz, dot_sz, {255, 208, 62, 255});
            canvas.fill_rect(dx + scale / 2, mid_y - dot_sz / 2, std::max(1, dot_sz - scale), scale, {255, 246, 185, 255});
        }
        if (r.is_boss) {
            const int32_t dx = r.has_checkpoint ? (mid_x + scale) : (mid_x - dot_sz / 2);
            canvas.fill_rect(dx, mid_y - dot_sz / 2, dot_sz, dot_sz, {236, 36, 52, 255});
            canvas.fill_rect(dx + scale / 2, mid_y - dot_sz / 2, std::max(1, dot_sz - scale), scale, {255, 148, 128, 255});
        }
    };

    for (const MinimapRoomHud& r : hud.minimap_rooms) {
        if (!r.current) {
            draw_room_cell(r);
        }
    }
    for (const MinimapRoomHud& r : hud.minimap_rooms) {
        if (r.current) {
            draw_room_cell(r);
        }
    }
}

void draw_bottom_boss_bar(
    const Canvas& canvas,
    const HudState& hud,
    int32_t scale) noexcept {
    if (!hud.boss_active) {
        return;
    }

    const int32_t margin_bottom = 12 * scale;
    const int32_t pad = 6 * scale;
    const int32_t max_avail_w = std::max(16 * scale, canvas.width - 2 * pad - 8 * scale);
    const int32_t bar_w = std::min(
        std::clamp((canvas.width * 56) / 100, 180 * scale, 560 * scale),
        max_avail_w);
    const int32_t bar_h = 11 * scale;
    const int32_t panel_w = bar_w + pad * 2;
    const int32_t panel_h = pad * 2 + 10 * scale + bar_h + 2 * scale;
    const int32_t panel_x = (canvas.width - panel_w) / 2;
    const int32_t panel_y = canvas.height - margin_bottom - panel_h;

    canvas.draw_gothic_panel(
        panel_x,
        panel_y,
        panel_w,
        panel_h,
        scale,
        {14, 9, 16, 212},
        {204, 160, 72, 240},
        {248, 210, 114, 255});

    // Format monumental localized boss label via default_localization()
    std::string title;
    try {
        const std::string bname_copy(
            hud.boss_name.empty() ? tr_safe("hud.boss_default") : std::string_view(hud.boss_name));
        const std::string phase_copy(roman_phase(hud.boss_phase));
        title = format_tr_safe(
            "hud.boss_phase_fmt",
            {{"nome", bname_copy}, {"fase", phase_copy}});
    } catch (...) {
        title.clear();
    }

    const int32_t title_w = measure_text_width(title, scale);
    const int32_t title_x = panel_x + (panel_w - title_w) / 2;
    draw_text(canvas, title_x, panel_y + pad, title, scale, {248, 224, 166, 255});

    // Monumental amber/crimson boss health bar with gold border
    const int32_t bx = panel_x + pad;
    const int32_t by = panel_y + pad + 10 * scale;
    canvas.fill_rect(bx, by, bar_w, bar_h, {26, 10, 14, 240});
    canvas.stroke_rect(bx, by, bar_w, bar_h, scale, {196, 152, 68, 245});

    const float max_hp = std::max(hud.boss_max_hp, 1.0f);
    const float ratio = std::clamp(hud.boss_hp / max_hp, 0.0f, 1.0f);
    const int32_t inner_w = std::max(0, bar_w - 2 * scale);
    const int32_t inner_h = std::max(0, bar_h - 2 * scale);
    const int32_t fill_w = std::clamp(
        static_cast<int32_t>(std::lround(static_cast<float>(inner_w) * ratio)),
        0,
        inner_w);

    if (fill_w > 0 && inner_h > 0) {
        canvas.fill_gradient_h(
            bx + scale,
            by + scale,
            fill_w,
            inner_h,
            {156, 18, 30, 255},
            {238, 128, 38, 255});
        const int32_t spec_h = std::max(1, inner_h / 3);
        canvas.fill_rect(bx + scale, by + scale, fill_w, spec_h, {255, 226, 168, 92});
        if (fill_w < inner_w) {
            const int32_t ember_w = std::min(scale, fill_w);
            const int32_t ember_x = bx + scale + fill_w - ember_w;
            canvas.fill_rect(ember_x, by + scale, ember_w, inner_h, {255, 240, 198, 235});
        }
    }

    // Subtle phase notch at 50%
    const int32_t mid_x = bx + bar_w / 2;
    canvas.fill_rect(mid_x, by + scale, scale, inner_h, {24, 14, 18, 145});
}

void draw_center_top_banner(
    const Canvas& canvas,
    const HudState& hud,
    int32_t scale) noexcept {
    std::string_view text{};
    float alpha = 0.0f;
    ColorRgba fg{248, 232, 182, 255};
    ColorRgba border{206, 164, 78, 235};
    ColorRgba bg{12, 10, 20, 210};

    const bool has_custom = !hud.banner_text.empty() && hud.banner_alpha > 0.05f;

    if (hud.victory) {
        text = has_custom ? std::string_view(hud.banner_text) : tr_safe("hud.victory");
        alpha = 1.0f;
        fg = {255, 228, 126, 255};
        border = {238, 192, 82, 250};
        bg = {22, 16, 12, 220};
    } else if (hud.game_over) {
        text = has_custom ? std::string_view(hud.banner_text) : tr_safe("hud.game_over");
        alpha = 1.0f;
        fg = {248, 88, 92, 255};
        border = {196, 36, 48, 245};
        bg = {24, 8, 12, 225};
    } else if (hud.paused) {
        text = has_custom ? std::string_view(hud.banner_text) : tr_safe("hud.paused");
        alpha = 1.0f;
        fg = {216, 232, 255, 255};
        border = {130, 166, 228, 240};
        bg = {10, 14, 28, 215};
    } else if (has_custom) {
        text = std::string_view(hud.banner_text);
        alpha = std::clamp(hud.banner_alpha, 0.0f, 1.0f);
    } else {
        return;
    }

    const int32_t text_scale = std::max(scale, (canvas.height >= 480) ? 2 : 1);
    const int32_t text_w = measure_text_width(text, text_scale);
    const int32_t pad_x = 18 * scale;
    const int32_t pad_y = 7 * scale;
    const int32_t max_ribbon_w = std::max(0, canvas.width - 16 * scale);
    const int32_t ribbon_w = std::min(max_ribbon_w, text_w + pad_x * 2);
    if (ribbon_w <= 0) {
        return;
    }
    const int32_t ribbon_h = 7 * text_scale + pad_y * 2;
    const int32_t rx = (canvas.width - ribbon_w) / 2;
    const int32_t ry = std::max(14 * scale, (canvas.height * 17) / 100);

    // Tapered gothic horizontal band (softly faded ends + gilded top/bottom filigree rules)
    const int32_t fade_len = std::max(0, std::min(20 * scale, ribbon_w / 4));
    for (int32_t px = rx; px < rx + ribbon_w; ++px) {
        float edge_t = 1.0f;
        if (px - rx < fade_len) {
            edge_t = static_cast<float>(px - rx) / static_cast<float>(std::max(fade_len, 1));
        } else if (rx + ribbon_w - 1 - px < fade_len) {
            edge_t = static_cast<float>(rx + ribbon_w - 1 - px) / static_cast<float>(std::max(fade_len, 1));
        }
        const float col_alpha = alpha * edge_t;
        const ColorRgba col_bg = scale_alpha(bg, col_alpha);
        const ColorRgba col_rule = scale_alpha(border, col_alpha);
        canvas.fill_rect(px, ry, 1, ribbon_h, col_bg);
        canvas.fill_rect(px, ry, 1, std::min(scale, ribbon_h), col_rule);
        if (ribbon_h > scale) {
            canvas.fill_rect(px, ry + ribbon_h - scale, 1, scale, col_rule);
        }
    }

    const int32_t tx = rx + (ribbon_w - text_w) / 2;
    const int32_t ty = ry + (ribbon_h - 7 * text_scale) / 2;
    draw_text(canvas, tx, ty, text, text_scale, scale_alpha(fg, alpha));
}

} // namespace

void HudRenderer::composite_rgb8(
    std::span<uint8_t> rgb8,
    uint32_t width,
    uint32_t height,
    const HudState& hud) noexcept {
    if (width == 0U || height == 0U) {
        return;
    }
    const std::size_t required =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U;
    if (rgb8.size() < required) {
        return;
    }

    const Canvas canvas{
        rgb8,
        static_cast<int32_t>(width),
        static_cast<int32_t>(height),
        3U
    };
    const int32_t scale = (height >= 960U) ? 3 : ((height >= 520U) ? 2 : 1);

    draw_top_left_player_hud(canvas, hud, scale);
    draw_top_right_minimap_hud(canvas, hud, scale);
    draw_bottom_boss_bar(canvas, hud, scale);
    draw_center_top_banner(canvas, hud, scale);
}

void HudRenderer::rasterize_rgba8(
    std::span<uint8_t> rgba8,
    uint32_t width,
    uint32_t height,
    const HudState& hud) noexcept {
    if (width == 0U || height == 0U) {
        return;
    }
    const std::size_t required =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
    if (rgba8.size() < required) {
        return;
    }

    std::fill_n(rgba8.data(), required, uint8_t{0});

    const Canvas canvas{
        rgba8,
        static_cast<int32_t>(width),
        static_cast<int32_t>(height),
        4U
    };
    const int32_t scale = (height >= 960U) ? 3 : ((height >= 520U) ? 2 : 1);

    draw_top_left_player_hud(canvas, hud, scale);
    draw_top_right_minimap_hud(canvas, hud, scale);
    draw_bottom_boss_bar(canvas, hud, scale);
    draw_center_top_banner(canvas, hud, scale);
}

bool HudRenderer::save_rgb8_ppm(
    const std::string& path,
    std::span<const uint8_t> rgb8,
    uint32_t width,
    uint32_t height) {
    if (width == 0U || height == 0U) {
        return false;
    }
    const std::size_t required =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U;
    if (rgb8.size() < required) {
        return false;
    }

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    const std::string header =
        "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    out.write(
        reinterpret_cast<const char*>(rgb8.data()),
        static_cast<std::streamsize>(required));
    return out.good();
}

} // namespace umbra::rhi
