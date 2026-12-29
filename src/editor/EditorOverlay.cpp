#include "umbra/editor/EditorOverlay.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
#include <imgui.h>
#endif

namespace umbra::editor {
namespace {

struct Rgb8 {
    uint8_t r = 255U;
    uint8_t g = 255U;
    uint8_t b = 255U;
};

constexpr int32_t kTopBarHeight = 24;
constexpr int32_t kInspectorWidth = 236;
constexpr float kHeroHalfWidth = 0.42f;
constexpr float kHeroHalfHeight = 0.75f;
constexpr float kPillarCenterY = 0.45f;
constexpr float kPillarHalfWidth = 0.775f;
constexpr float kPillarHalfHeight = 2.90f;

// ============================================================================
// Embedded 5x7 Bitmap Font (zero external dependencies)
// Each glyph is 7 rows; bits 4..0 represent columns left-to-right.
// ============================================================================

[[nodiscard]] constexpr std::array<uint8_t, 7> glyph_5x7(char raw_ch) noexcept {
    const unsigned char uch = static_cast<unsigned char>(raw_ch);
    const char ch = (uch >= static_cast<unsigned char>('a') && uch <= static_cast<unsigned char>('z'))
        ? static_cast<char>(uch - static_cast<unsigned char>('a') + static_cast<unsigned char>('A'))
        : raw_ch;

    switch (ch) {
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E};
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
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        case ',': return {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
        case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        case '|': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
        case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
        case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
        case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
        case '=': return {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};
        case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
        case '#': return {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00};
        case '%': return {0x19, 0x1A, 0x02, 0x04, 0x0B, 0x13, 0x00};
        case '\'': return {0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
        case '<': return {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
        case '>': return {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08};
        case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        default:  return {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04}; // '?'
    }
}

// ============================================================================
// Software Canvas over RGB8 Framebuffer
// ============================================================================

struct CanvasRgb8 {
    std::span<uint8_t> pixels{};
    int32_t width = 0;
    int32_t height = 0;
    uint32_t channels = 3U;
    int32_t clip_min_x = 0;
    int32_t clip_min_y = 0;
    int32_t clip_max_x = 0;
    int32_t clip_max_y = 0;

    void set_clip(int32_t x0, int32_t y0, int32_t x1, int32_t y1) noexcept {
        clip_min_x = std::clamp(x0, 0, width);
        clip_min_y = std::clamp(y0, 0, height);
        clip_max_x = std::clamp(x1, clip_min_x, width);
        clip_max_y = std::clamp(y1, clip_min_y, height);
    }

    void reset_clip() noexcept {
        clip_min_x = 0;
        clip_min_y = 0;
        clip_max_x = width;
        clip_max_y = height;
    }

    void blend_pixel(int32_t x, int32_t y, Rgb8 color, float alpha) noexcept {
        if (x < clip_min_x || x >= clip_max_x || y < clip_min_y || y >= clip_max_y) {
            return;
        }
        const float src_a = math::saturate(alpha);
        if (src_a <= 0.0f) {
            return;
        }
        const std::size_t stride = static_cast<std::size_t>(channels);
        const std::size_t idx =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * stride;
        if (idx + stride > pixels.size()) {
            return;
        }

        if (channels == 4U) {
            const float dst_a = static_cast<float>(pixels[idx + 3U]) / 255.0f;
            const float out_a = src_a + dst_a * (1.0f - src_a);
            if (out_a <= 1e-5f) {
                return;
            }
            const float inv_out = 1.0f / out_a;
            const float dst_w = dst_a * (1.0f - src_a);
            pixels[idx + 0U] = static_cast<uint8_t>(std::clamp(
                (static_cast<float>(color.r) * src_a + static_cast<float>(pixels[idx + 0U]) * dst_w) * inv_out + 0.5f,
                0.0f, 255.0f));
            pixels[idx + 1U] = static_cast<uint8_t>(std::clamp(
                (static_cast<float>(color.g) * src_a + static_cast<float>(pixels[idx + 1U]) * dst_w) * inv_out + 0.5f,
                0.0f, 255.0f));
            pixels[idx + 2U] = static_cast<uint8_t>(std::clamp(
                (static_cast<float>(color.b) * src_a + static_cast<float>(pixels[idx + 2U]) * dst_w) * inv_out + 0.5f,
                0.0f, 255.0f));
            pixels[idx + 3U] = static_cast<uint8_t>(std::clamp(out_a * 255.0f + 0.5f, 0.0f, 255.0f));
            return;
        }

        const float inv = 1.0f - src_a;
        pixels[idx + 0U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(pixels[idx + 0U]) * inv + static_cast<float>(color.r) * src_a + 0.5f, 0.0f, 255.0f));
        pixels[idx + 1U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(pixels[idx + 1U]) * inv + static_cast<float>(color.g) * src_a + 0.5f, 0.0f, 255.0f));
        pixels[idx + 2U] = static_cast<uint8_t>(std::clamp(
            static_cast<float>(pixels[idx + 2U]) * inv + static_cast<float>(color.b) * src_a + 0.5f, 0.0f, 255.0f));
    }

    void fill_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 color, float alpha) noexcept {
        const int32_t rx0 = std::max(std::min(x0, x1), clip_min_x);
        const int32_t ry0 = std::max(std::min(y0, y1), clip_min_y);
        const int32_t rx1 = std::min(std::max(x0, x1), clip_max_x - 1);
        const int32_t ry1 = std::min(std::max(y0, y1), clip_max_y - 1);
        for (int32_t y = ry0; y <= ry1; ++y) {
            for (int32_t x = rx0; x <= rx1; ++x) {
                blend_pixel(x, y, color, alpha);
            }
        }
    }

    void draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 color, float alpha, bool dashed = false) noexcept {
        const int32_t dx = std::abs(x1 - x0);
        const int32_t sx = (x0 < x1) ? 1 : -1;
        const int32_t dy = -std::abs(y1 - y0);
        const int32_t sy = (y0 < y1) ? 1 : -1;
        int32_t err = dx + dy;
        int32_t step = 0;

        while (true) {
            if (!dashed || ((step / 4) % 2 == 0)) {
                blend_pixel(x0, y0, color, alpha);
            }
            if (x0 == x1 && y0 == y1) {
                break;
            }
            const int32_t e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
            ++step;
            if (step > 16384) {
                break;
            }
        }
    }

    void draw_thick_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 color, float alpha) noexcept {
        draw_line(x0, y0, x1, y1, color, alpha, false);
        draw_line(x0, y0 + 1, x1, y1 + 1, color, alpha * 0.85f, false);
        draw_line(x0 + 1, y0, x1 + 1, y1, color, alpha * 0.85f, false);
    }

    void draw_rect_outline(
        int32_t x0,
        int32_t y0,
        int32_t x1,
        int32_t y1,
        Rgb8 color,
        float alpha,
        bool dashed = false,
        int32_t thickness = 1) noexcept {
        const int32_t lx0 = std::min(x0, x1);
        const int32_t ly0 = std::min(y0, y1);
        const int32_t lx1 = std::max(x0, x1);
        const int32_t ly1 = std::max(y0, y1);
        for (int32_t t = 0; t < thickness; ++t) {
            draw_line(lx0 - t, ly0 - t, lx1 + t, ly0 - t, color, alpha, dashed);
            draw_line(lx0 - t, ly1 + t, lx1 + t, ly1 + t, color, alpha, dashed);
            draw_line(lx0 - t, ly0 - t, lx0 - t, ly1 + t, color, alpha, dashed);
            draw_line(lx1 + t, ly0 - t, lx1 + t, ly1 + t, color, alpha, dashed);
        }
    }

    void draw_selection_brackets(int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 color) noexcept {
        const int32_t lx0 = std::min(x0, x1) - 3;
        const int32_t ly0 = std::min(y0, y1) - 3;
        const int32_t lx1 = std::max(x0, x1) + 3;
        const int32_t ly1 = std::max(y0, y1) + 3;
        draw_rect_outline(lx0, ly0, lx1, ly1, color, 0.95f, false, 2);

        const int32_t corner = std::clamp(std::min(lx1 - lx0, ly1 - ly0) / 4, 4, 12);
        const Rgb8 bright{210U, 252U, 255U};
        // Top-left
        draw_thick_line(lx0 - 1, ly0 - 1, lx0 + corner, ly0 - 1, bright, 1.0f);
        draw_thick_line(lx0 - 1, ly0 - 1, lx0 - 1, ly0 + corner, bright, 1.0f);
        // Top-right
        draw_thick_line(lx1 - corner, ly0 - 1, lx1 + 1, ly0 - 1, bright, 1.0f);
        draw_thick_line(lx1 + 1, ly0 - 1, lx1 + 1, ly0 + corner, bright, 1.0f);
        // Bottom-left
        draw_thick_line(lx0 - 1, ly1 + 1, lx0 + corner, ly1 + 1, bright, 1.0f);
        draw_thick_line(lx0 - 1, ly1 - corner, lx0 - 1, ly1 + 1, bright, 1.0f);
        // Bottom-right
        draw_thick_line(lx1 - corner, ly1 + 1, lx1 + 1, ly1 + 1, bright, 1.0f);
        draw_thick_line(lx1 + 1, ly1 - corner, lx1 + 1, ly1 + 1, bright, 1.0f);
    }

    void draw_diamond(int32_t cx, int32_t cy, int32_t radius, Rgb8 color, float alpha) noexcept {
        draw_line(cx, cy - radius, cx + radius, cy, color, alpha);
        draw_line(cx + radius, cy, cx, cy + radius, color, alpha);
        draw_line(cx, cy + radius, cx - radius, cy, color, alpha);
        draw_line(cx - radius, cy, cx, cy - radius, color, alpha);
    }

    void draw_circle(int32_t cx, int32_t cy, float radius_px, Rgb8 color, float alpha, bool dashed = false) noexcept {
        if (radius_px < 1.5f) {
            return;
        }
        constexpr int32_t kSegments = 48;
        int32_t prev_x = cx + static_cast<int32_t>(std::lround(radius_px));
        int32_t prev_y = cy;
        for (int32_t i = 1; i <= kSegments; ++i) {
            const float ang = (static_cast<float>(i) / static_cast<float>(kSegments)) * math::kTwoPi;
            const int32_t nx = cx + static_cast<int32_t>(std::lround(std::cos(ang) * radius_px));
            const int32_t ny = cy + static_cast<int32_t>(std::lround(std::sin(ang) * radius_px));
            if (!dashed || (i % 2 == 1)) {
                draw_line(prev_x, prev_y, nx, ny, color, alpha, false);
            }
            prev_x = nx;
            prev_y = ny;
        }
    }

    void draw_text(int32_t x, int32_t y, std::string_view text, Rgb8 color, float alpha = 1.0f, bool shadow = true) noexcept {
        int32_t cursor_x = x;
        for (const char ch : text) {
            const auto rows = glyph_5x7(ch);
            for (int32_t r = 0; r < 7; ++r) {
                const uint8_t bits = rows[static_cast<std::size_t>(r)];
                for (int32_t c = 0; c < 5; ++c) {
                    if ((bits & static_cast<uint8_t>(1U << static_cast<unsigned>(4 - c))) != 0U) {
                        if (shadow) {
                            blend_pixel(cursor_x + c + 1, y + r + 1, {0U, 0U, 0U}, alpha * 0.72f);
                        }
                        blend_pixel(cursor_x + c, y + r, color, alpha);
                    }
                }
            }
            cursor_x += 6;
        }
    }
};

struct OverlayCamera {
    math::Vec2 cam_pos{};
    float fw = 1.0f;
    float fh = 1.0f;
    float world_h = 10.0f;
    float world_w = 16.0f;
    float px_per_meter = 54.0f;

    [[nodiscard]] math::Vec2 world_to_screen(math::Vec2 wp) const noexcept {
        return {
            ((wp.x - cam_pos.x) / world_w + 0.5f) * fw,
            (0.5f - (wp.y - cam_pos.y) / world_h) * fh
        };
    }
};

[[nodiscard]] std::string fmt_f(const char* pattern, float v) {
    std::array<char, 64> buf{};
    const int n = std::snprintf(buf.data(), buf.size(), pattern, static_cast<double>(v));
    if (n <= 0) {
        return "0";
    }
    const std::size_t len = std::min(static_cast<std::size_t>(n), buf.size() - 1U);
    return std::string{buf.data(), len};
}

[[nodiscard]] std::string fmt_f2(const char* pattern, float a, float b) {
    std::array<char, 96> buf{};
    const int n = std::snprintf(buf.data(), buf.size(), pattern, static_cast<double>(a), static_cast<double>(b));
    if (n <= 0) {
        return "";
    }
    const std::size_t len = std::min(static_cast<std::size_t>(n), buf.size() - 1U);
    return std::string{buf.data(), len};
}

[[nodiscard]] std::string fmt_f3(const char* pattern, float a, float b, float c) {
    std::array<char, 112> buf{};
    const int n = std::snprintf(
        buf.data(),
        buf.size(),
        pattern,
        static_cast<double>(a),
        static_cast<double>(b),
        static_cast<double>(c));
    if (n <= 0) {
        return "";
    }
    const std::size_t len = std::min(static_cast<std::size_t>(n), buf.size() - 1U);
    return std::string{buf.data(), len};
}

[[nodiscard]] std::string truncate_str(std::string_view sv, std::size_t max_chars) {
    if (sv.size() <= max_chars) {
        return std::string{sv};
    }
    if (max_chars <= 3U) {
        return std::string{sv.substr(0U, max_chars)};
    }
    std::string out{sv.substr(0U, max_chars - 2U)};
    out.append("..");
    return out;
}

[[nodiscard]] Rgb8 hdr_color_to_rgb8(math::Vec3 c) noexcept {
    const float peak = std::max({1.0f, c.x, c.y, c.z});
    const float r = math::saturate(c.x / peak);
    const float g = math::saturate(c.y / peak);
    const float b = math::saturate(c.z / peak);
    return {
        static_cast<uint8_t>(std::clamp(r * 235.0f + 20.0f, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(g * 235.0f + 20.0f, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(b * 235.0f + 20.0f, 0.0f, 255.0f))
    };
}

[[nodiscard]] std::vector<Selection> enumerate_selectables(const EditorDocument& doc) {
    const auto& sc = doc.scene();
    std::vector<Selection> list;
    list.reserve(
        1U + sc.platforms.size() + sc.slopes.size() + sc.pillars.size() +
        sc.lights.size() + sc.enemies.size());
    list.push_back({SelectionKind::PlayerSpawn, 0U});
    for (std::size_t i = 0U; i < sc.platforms.size(); ++i) list.push_back({SelectionKind::Platform, i});
    for (std::size_t i = 0U; i < sc.slopes.size(); ++i)    list.push_back({SelectionKind::Slope, i});
    for (std::size_t i = 0U; i < sc.pillars.size(); ++i)   list.push_back({SelectionKind::Pillar, i});
    for (std::size_t i = 0U; i < sc.lights.size(); ++i)    list.push_back({SelectionKind::Light, i});
    for (std::size_t i = 0U; i < sc.enemies.size(); ++i)   list.push_back({SelectionKind::Enemy, i});
    return list;
}

[[nodiscard]] math::Vec2 current_selection_pos(const EditorDocument& doc) noexcept {
    const Selection sel = doc.selection();
    const auto& sc = doc.scene();
    switch (sel.kind) {
        case SelectionKind::None:
            return {};
        case SelectionKind::PlayerSpawn:
            return sc.player_spawn;
        case SelectionKind::Platform:
            if (sel.index < sc.platforms.size()) {
                const auto& p = sc.platforms[sel.index];
                return {(p.min_x + p.max_x) * 0.5f, (p.min_y + p.max_y) * 0.5f};
            }
            return {};
        case SelectionKind::Slope:
            if (sel.index < sc.slopes.size()) {
                const auto& s = sc.slopes[sel.index];
                return (s.a + s.b) * 0.5f;
            }
            return {};
        case SelectionKind::Pillar:
            if (sel.index < sc.pillars.size()) {
                return {sc.pillars[sel.index].x, kPillarCenterY};
            }
            return {};
        case SelectionKind::Light:
            if (sel.index < sc.lights.size()) {
                return {sc.lights[sel.index].pos.x, sc.lights[sel.index].pos.y};
            }
            return {};
        case SelectionKind::Enemy:
            if (sel.index < sc.enemies.size()) {
                return sc.enemies[sel.index].pos;
            }
            return {};
    }
    return {};
}

void render_overlay_into(
    CanvasRgb8& canvas,
    uint32_t width,
    uint32_t height,
    const EditorDocument& doc,
    umbra::math::Vec2 camera_pos,
    const EditorOverlayConfig& cfg,
    float time_sec) {
    canvas.reset_clip();

    OverlayCamera cam{};
    cam.cam_pos = camera_pos;
    cam.fw = static_cast<float>(width);
    cam.fh = static_cast<float>(height);
    cam.world_h = std::max(cfg.viewport_world_height, 0.5f);
    cam.world_w = cam.world_h * (cam.fw / cam.fh);
    cam.px_per_meter = cam.fh / cam.world_h;

    const auto to_px = [&](math::Vec2 wp) noexcept -> std::pair<int32_t, int32_t> {
        const math::Vec2 sp = cam.world_to_screen(wp);
        const float sx = std::isfinite(sp.x) ? std::clamp(sp.x, -32768.0f, 32768.0f) : 0.0f;
        const float sy = std::isfinite(sp.y) ? std::clamp(sp.y, -32768.0f, 32768.0f) : 0.0f;
        return {
            static_cast<int32_t>(std::lround(sx)),
            static_cast<int32_t>(std::lround(sy))
        };
    };

    const bool draw_inspector_panel = cfg.show_inspector && canvas.width >= 360 && canvas.height >= 180;
    const int32_t viewport_right = draw_inspector_panel ? (canvas.width - kInspectorWidth) : canvas.width;
    const int32_t viewport_top = (canvas.height > kTopBarHeight * 2) ? kTopBarHeight : 0;

    // Clip world-space overlays to the viewport area (below top bar, left of inspector)
    canvas.set_clip(0, viewport_top, viewport_right, canvas.height);

    // 1. Subtle 1.0m Spatial Grid
    if (cfg.show_grid) {
        const float min_wx = cam.cam_pos.x - cam.world_w * 0.5f;
        const float max_wx = cam.cam_pos.x + cam.world_w * 0.5f;
        const float min_wy = cam.cam_pos.y - cam.world_h * 0.5f;
        const float max_wy = cam.cam_pos.y + cam.world_h * 0.5f;

        const int32_t gx_start = static_cast<int32_t>(std::floor(min_wx));
        const int32_t gx_end = static_cast<int32_t>(std::ceil(max_wx));
        const int32_t gy_start = static_cast<int32_t>(std::floor(min_wy));
        const int32_t gy_end = static_cast<int32_t>(std::ceil(max_wy));

        const Rgb8 grid_minor{140U, 175U, 215U};
        const Rgb8 grid_axis{90U, 220U, 255U};

        for (int32_t gx = gx_start; gx <= gx_end; ++gx) {
            const auto [sx, sy_unused] = to_px({static_cast<float>(gx), cam.cam_pos.y});
            (void)sy_unused;
            const bool is_axis = (gx == 0);
            canvas.draw_line(
                sx, viewport_top, sx, canvas.height - 1,
                is_axis ? grid_axis : grid_minor,
                is_axis ? 0.28f : 0.13f,
                false);
        }
        for (int32_t gy = gy_start; gy <= gy_end; ++gy) {
            const auto [sx_unused, sy] = to_px({cam.cam_pos.x, static_cast<float>(gy)});
            (void)sx_unused;
            const bool is_axis = (gy == 0);
            canvas.draw_line(
                0, sy, viewport_right - 1, sy,
                is_axis ? grid_axis : grid_minor,
                is_axis ? 0.28f : 0.13f,
                false);
        }
    }

    const auto& sc = doc.scene();
    const Selection sel = doc.selection();
    constexpr Rgb8 kSelectCyan{0U, 229U, 255U};

    // 2. World Gizmos (platforms, slopes, pillars, lights, enemies, spawn, active selection)
    if (cfg.show_gizmos) {
        // 2a. Pillars (depth/parallax column markers)
        for (std::size_t i = 0U; i < sc.pillars.size(); ++i) {
            const auto& pil = sc.pillars[i];
            const auto [px0, py0] = to_px({pil.x - kPillarHalfWidth, kPillarCenterY + kPillarHalfHeight});
            const auto [px1, py1] = to_px({pil.x + kPillarHalfWidth, kPillarCenterY - kPillarHalfHeight});
            canvas.draw_rect_outline(px0, py0, px1, py1, {116U, 136U, 184U}, 0.40f, true, 1);
            if (sel.kind == SelectionKind::Pillar && sel.index == i) {
                canvas.draw_selection_brackets(px0, py0, px1, py1, kSelectCyan);
            }
        }

        // 2b. Platforms (solid vs one-way)
        for (std::size_t i = 0U; i < sc.platforms.size(); ++i) {
            const auto& p = sc.platforms[i];
            const auto [x0, y0] = to_px({p.min_x, p.max_y});
            const auto [x1, y1] = to_px({p.max_x, p.min_y});
            if (p.one_way) {
                canvas.fill_rect(x0, y0, x1, y1, {245U, 185U, 66U}, 0.10f);
                canvas.draw_rect_outline(x0, y0, x1, y1, {230U, 168U, 55U}, 0.78f, true, 1);
                canvas.draw_thick_line(x0, y0, x1, y0, {255U, 212U, 96U}, 0.92f);
            } else {
                canvas.fill_rect(x0, y0, x1, y1, {76U, 201U, 166U}, 0.08f);
                canvas.draw_rect_outline(x0, y0, x1, y1, {76U, 201U, 166U}, 0.78f, false, 1);
            }
            if (sel.kind == SelectionKind::Platform && sel.index == i) {
                canvas.draw_selection_brackets(x0, y0, x1, y1, kSelectCyan);
            }
        }

        // 2c. Slopes
        for (std::size_t i = 0U; i < sc.slopes.size(); ++i) {
            const auto& s = sc.slopes[i];
            const auto [ax, ay] = to_px(s.a);
            const auto [bx, by] = to_px(s.b);
            canvas.draw_thick_line(ax, ay, bx, by, {91U, 227U, 176U}, 0.95f);
            canvas.draw_diamond(ax, ay, 4, {255U, 235U, 120U}, 0.95f);
            canvas.draw_diamond(bx, by, 4, {255U, 235U, 120U}, 0.95f);
            if (sel.kind == SelectionKind::Slope && sel.index == i) {
                canvas.draw_selection_brackets(ax, ay, bx, by, kSelectCyan);
            }
        }

        // 2d. Dynamic Point Lights + radius circles
        for (std::size_t i = 0U; i < sc.lights.size(); ++i) {
            const auto& l = sc.lights[i];
            const auto [lx, ly] = to_px({l.pos.x, l.pos.y});
            const Rgb8 lcol = hdr_color_to_rgb8(l.color);
            const float rad_px = std::max(0.0f, l.radius) * cam.px_per_meter;
            canvas.draw_circle(lx, ly, rad_px, lcol, 0.34f, true);
            canvas.draw_diamond(lx, ly, 6, lcol, 0.95f);
            canvas.draw_diamond(lx, ly, 3, {255U, 255U, 255U}, 0.95f);
            canvas.draw_text(lx + 9, ly - 4, "L" + std::to_string(i), lcol, 0.92f);
            if (sel.kind == SelectionKind::Light && sel.index == i) {
                canvas.draw_selection_brackets(lx - 10, ly - 10, lx + 10, ly + 10, kSelectCyan);
            }
        }

        // 2e. LookDev Orbital Light Rig indicator
        if (doc.lookdev().enabled) {
            const auto [fx, fy] = to_px(sc.player_spawn);
            const float orbit_px = std::max(0.0f, doc.lookdev().orbit_radius) * cam.px_per_meter;
            canvas.draw_circle(fx, fy, orbit_px, {105U, 210U, 255U}, 0.36f, true);
            const float safe_time = std::isfinite(time_sec) ? time_sec : 0.0f;
            const math::Vec3 rig_pos = doc.lookdev().compute_light_pos(sc.player_spawn, safe_time);
            const auto [rx, ry] = to_px({rig_pos.x, rig_pos.y});
            canvas.draw_diamond(rx, ry, 5, {130U, 230U, 255U}, 0.95f);
            canvas.draw_text(rx + 8, ry - 3, "LOOKDEV", {150U, 235U, 255U}, 0.88f);
        }

        // 2f. Enemies + Patrol Ranges
        for (std::size_t i = 0U; i < sc.enemies.size(); ++i) {
            const auto& e = sc.enemies[i];
            const bool is_warden = (e.archetype == "armored_warden");
            const float hw = is_warden ? 0.62f : 0.44f;
            const float hh = is_warden ? 1.08f : 0.80f;
            const Rgb8 ecol = is_warden ? Rgb8{255U, 130U, 64U} : Rgb8{195U, 118U, 255U};

            const auto [ex0, ey0] = to_px({e.pos.x - hw, e.pos.y + hh});
            const auto [ex1, ey1] = to_px({e.pos.x + hw, e.pos.y - hh});
            canvas.draw_rect_outline(ex0, ey0, ex1, ey1, ecol, 0.82f, false, 1);
            canvas.draw_text(ex0, ey0 - 10, is_warden ? "WARDEN" : "STALKER", ecol, 0.90f);

            if (cfg.show_patrol_ranges && e.patrol_radius > 0.01f) {
                const auto [px_l, py_base] = to_px({e.pos.x - e.patrol_radius, e.pos.y - hh});
                const auto [px_r, py_unused] = to_px({e.pos.x + e.patrol_radius, e.pos.y - hh});
                (void)py_unused;
                canvas.draw_line(px_l, py_base, px_r, py_base, ecol, 0.72f, true);
                canvas.draw_line(px_l, py_base - 5, px_l, py_base + 5, ecol, 0.88f, false);
                canvas.draw_line(px_r, py_base - 5, px_r, py_base + 5, ecol, 0.88f, false);
            }

            if (sel.kind == SelectionKind::Enemy && sel.index == i) {
                canvas.draw_selection_brackets(ex0, ey0, ex1, ey1, kSelectCyan);
            }
        }

        // 2g. Player Spawn marker
        {
            const auto [sx, sy] = to_px(sc.player_spawn);
            const auto [bx0, by0] = to_px({sc.player_spawn.x - kHeroHalfWidth, sc.player_spawn.y + kHeroHalfHeight});
            const auto [bx1, by1] = to_px({sc.player_spawn.x + kHeroHalfWidth, sc.player_spawn.y - kHeroHalfHeight});
            constexpr Rgb8 kSpawnCol{72U, 245U, 155U};
            canvas.draw_rect_outline(bx0, by0, bx1, by1, kSpawnCol, 0.75f, true, 1);
            canvas.draw_diamond(sx, sy, 7, kSpawnCol, 0.95f);
            canvas.draw_line(sx - 10, sy, sx + 10, sy, kSpawnCol, 0.85f);
            canvas.draw_line(sx, sy - 10, sx, sy + 10, kSpawnCol, 0.85f);
            canvas.draw_text(bx0, by0 - 10, "SPAWN", kSpawnCol, 0.95f);
            if (sel.kind == SelectionKind::PlayerSpawn) {
                canvas.draw_selection_brackets(bx0, by0, bx1, by1, kSelectCyan);
            }
        }
    }

    // Reset clip for chrome HUD (Top Bar + Right Inspector)
    canvas.reset_clip();
    const SceneValidationReport val = doc.validate();

    // 3. Top Header Bar
    if (canvas.height >= kTopBarHeight) {
        canvas.fill_rect(0, 0, canvas.width - 1, kTopBarHeight - 1, {12U, 16U, 26U}, 0.92f);
        canvas.draw_line(0, kTopBarHeight - 1, canvas.width - 1, kTopBarHeight - 1, {48U, 112U, 148U}, 0.95f);

        const std::string snap_str = doc.snap_enabled()
            ? fmt_f("%.2fM", doc.grid_snap())
            : std::string{"OFF"};
        std::string header = "UMBRA25D EDITOR | ";
        header.append(truncate_str(sc.name.empty() ? "UNTITLED" : sc.name, 26U));
        header.append(" | UNDO:");
        header.append(std::to_string(doc.undo_depth()));
        header.append(" REDO:");
        header.append(std::to_string(doc.redo_depth()));
        header.append(" | SNAP:");
        header.append(snap_str);
        if (doc.lookdev().enabled) {
            header.append(" | LOOKDEV:ON");
        }
        canvas.draw_text(8, 8, header, {225U, 238U, 250U}, 1.0f);

        // Status pill on top-right
        const std::string badge = val.ok
            ? "VALID"
            : ("ERR:" + std::to_string(val.errors.size()));
        const Rgb8 badge_bg = val.ok ? Rgb8{24U, 96U, 64U} : Rgb8{138U, 32U, 42U};
        const Rgb8 badge_fg = val.ok ? Rgb8{138U, 255U, 192U} : Rgb8{255U, 196U, 196U};
        const int32_t badge_w = static_cast<int32_t>(badge.size()) * 6 + 12;
        const int32_t bx0 = std::max(0, canvas.width - badge_w - 8);
        canvas.fill_rect(bx0, 4, canvas.width - 8, kTopBarHeight - 5, badge_bg, 0.92f);
        canvas.draw_text(bx0 + 6, 8, badge, badge_fg, 1.0f);
    }

    // 4. Right Inspector Panel
    if (draw_inspector_panel) {
        const int32_t px0 = canvas.width - kInspectorWidth;
        const int32_t py0 = kTopBarHeight;
        canvas.fill_rect(px0, py0, canvas.width - 1, canvas.height - 1, {13U, 17U, 27U}, 0.89f);
        canvas.draw_line(px0, py0, px0, canvas.height - 1, {48U, 112U, 148U}, 0.95f);

        const int32_t tx = px0 + 10;
        int32_t ty = py0 + 10;
        constexpr int32_t kLineH = 12;
        constexpr Rgb8 kTitleCol{88U, 224U, 255U};
        constexpr Rgb8 kLabelCol{168U, 186U, 208U};
        constexpr Rgb8 kDividerCol{42U, 58U, 82U};

        auto emit_line = [&](std::string_view line, Rgb8 col = Rgb8{236U, 244U, 252U}) {
            if (ty + 8 < canvas.height - 6) {
                canvas.draw_text(tx, ty, truncate_str(line, 36U), col, 0.98f);
                ty += kLineH;
            }
        };

        auto emit_divider = [&]() {
            if (ty + 6 < canvas.height - 6) {
                canvas.draw_line(px0 + 8, ty + 2, canvas.width - 8, ty + 2, kDividerCol, 0.90f);
                ty += 8;
            }
        };

        emit_line("INSPECTOR", kTitleCol);
        emit_divider();

        if (sel.valid()) {
            switch (sel.kind) {
                case SelectionKind::PlayerSpawn:
                    emit_line("SEL: PLAYER SPAWN", kSelectCyan);
                    emit_line(fmt_f2("POS  : %.2f, %.2f", sc.player_spawn.x, sc.player_spawn.y));
                    emit_line(std::string{"LOOKDEV: "} + (doc.lookdev().enabled ? "ENABLED" : "OFF"), kLabelCol);
                    emit_line(fmt_f2("ORBIT: AZ %.0f R %.2f", doc.lookdev().azimuth_deg, doc.lookdev().orbit_radius));
                    emit_line(fmt_f("ELEV Z: %.2f", doc.lookdev().elevation_z));
                    break;

                case SelectionKind::Platform:
                    if (sel.index < sc.platforms.size()) {
                        const auto& p = sc.platforms[sel.index];
                        emit_line("SEL: PLATFORM #" + std::to_string(sel.index), kSelectCyan);
                        emit_line(fmt_f2("MIN  : %.2f, %.2f", p.min_x, p.min_y));
                        emit_line(fmt_f2("MAX  : %.2f, %.2f", p.max_x, p.max_y));
                        emit_line(fmt_f2("SIZE : %.2f X %.2f", p.max_x - p.min_x, p.max_y - p.min_y));
                        emit_line(std::string{"TYPE : "} + (p.one_way ? "ONE-WAY" : "SOLID"));
                    }
                    break;

                case SelectionKind::Slope:
                    if (sel.index < sc.slopes.size()) {
                        const auto& s = sc.slopes[sel.index];
                        const float ang = std::atan2(std::fabs(s.b.y - s.a.y), std::fabs(s.b.x - s.a.x)) * (180.0f / math::kPi);
                        emit_line("SEL: SLOPE #" + std::to_string(sel.index), kSelectCyan);
                        emit_line(fmt_f2("A    : %.2f, %.2f", s.a.x, s.a.y));
                        emit_line(fmt_f2("B    : %.2f, %.2f", s.b.x, s.b.y));
                        emit_line(fmt_f("ANGLE: %.1f DEG", ang));
                    }
                    break;

                case SelectionKind::Pillar:
                    if (sel.index < sc.pillars.size()) {
                        const auto& pil = sc.pillars[sel.index];
                        emit_line("SEL: PILLAR #" + std::to_string(sel.index), kSelectCyan);
                        emit_line(fmt_f("POS X  : %.2f", pil.x));
                        emit_line(fmt_f("Z-LAYER: %.2f", pil.z_layer));
                    }
                    break;

                case SelectionKind::Light:
                    if (sel.index < sc.lights.size()) {
                        const auto& l = sc.lights[sel.index];
                        emit_line("SEL: LIGHT #" + std::to_string(sel.index), kSelectCyan);
                        emit_line(fmt_f3("POS : %.1f, %.1f, %.1f", l.pos.x, l.pos.y, l.pos.z));
                        emit_line(fmt_f3("RGB : %.2f %.2f %.2f", l.color.x, l.color.y, l.color.z));
                        emit_line(fmt_f2("INT : %.2f  RAD: %.2f", l.intensity, l.radius));
                    }
                    break;

                case SelectionKind::Enemy:
                    if (sel.index < sc.enemies.size()) {
                        const auto& e = sc.enemies[sel.index];
                        emit_line("SEL: ENEMY #" + std::to_string(sel.index), kSelectCyan);
                        emit_line("ARCH : " + e.archetype);
                        emit_line(fmt_f2("POS  : %.2f, %.2f", e.pos.x, e.pos.y));
                        emit_line(fmt_f("PATROL: %.2fM", e.patrol_radius));
                    }
                    break;

                case SelectionKind::None:
                    break;
            }
        } else {
            const auto& t = sc.tuning;
            emit_line("SOTN TUNING (NO SEL)", kTitleCol);
            emit_line(fmt_f2("GRAV UP/DN: %.1f / %.1f", t.gravity_up, t.gravity_down));
            emit_line(fmt_f2("APEX THR/M: %.2f / %.2f", t.apex_vel_threshold, t.apex_gravity_mult));
            emit_line(fmt_f2("JUMP IMP/C: %.1f / %.2f", t.jump_impulse, t.jump_cut_mult));
            emit_line(fmt_f2("RUN / BDK : %.1f / %.1f", t.max_run_speed, t.backdash_speed));
            emit_line(
                "COYOTE/BUF: " + std::to_string(t.coyote_ticks) + " / " + std::to_string(t.jump_buffer_ticks) + "T",
                kLabelCol);
            emit_line(
                "BDK TK/IFR: " + std::to_string(t.backdash_ticks) + " / " + std::to_string(t.backdash_iframes) + "T",
                kLabelCol);
            emit_line(
                "DROP/HITST: " + std::to_string(t.drop_through_ticks) + " / " + std::to_string(t.hitstop_ticks) + "T",
                kLabelCol);
        }

        emit_divider();
        emit_line("SCENE COUNTS", kTitleCol);
        emit_line(
            "PLAT:" + std::to_string(sc.platforms.size()) +
            " SLOPE:" + std::to_string(sc.slopes.size()) +
            " PIL:" + std::to_string(sc.pillars.size()),
            kLabelCol);
        emit_line(
            "LIGHT:" + std::to_string(sc.lights.size()) +
            " ENEMY:" + std::to_string(sc.enemies.size()),
            kLabelCol);

        emit_divider();
        emit_line("VALIDATION", kTitleCol);
        emit_line(
            val.ok ? "STATUS  : OK" : "STATUS  : FAILED",
            val.ok ? Rgb8{120U, 245U, 172U} : Rgb8{255U, 120U, 128U});
        emit_line(
            "ERRORS  : " + std::to_string(val.errors.size()) +
            "  WARN: " + std::to_string(val.warnings.size()),
            kLabelCol);

        for (std::size_t i = 0U; i < std::min<std::size_t>(val.errors.size(), 2U); ++i) {
            emit_line("! " + val.errors[i], {255U, 145U, 150U});
        }
        for (std::size_t i = 0U; i < std::min<std::size_t>(val.warnings.size(), 2U); ++i) {
            emit_line("* " + val.warnings[i], {255U, 215U, 120U});
        }

        // Action label & shortcut hints anchored near bottom of Inspector
        if (canvas.height >= py0 + 200) {
            const int32_t foot_y = canvas.height - 62;
            canvas.draw_line(px0 + 8, foot_y - 4, canvas.width - 8, foot_y - 4, kDividerCol, 0.90f);
            const std::string_view act = doc.last_action_label().empty() ? "READY" : doc.last_action_label();
            canvas.draw_text(tx, foot_y, truncate_str("ACT: " + std::string{act}, 36U), kLabelCol, 0.95f);
            canvas.draw_text(tx, foot_y + 12, "[Z/Y] UNDO [G] SNAP", {120U, 150U, 180U}, 0.90f);
            canvas.draw_text(tx, foot_y + 24, "[[/]] SEL [WASD] MOVE", {120U, 150U, 180U}, 0.90f);
        }
    }
}

} // namespace

// ============================================================================
// EditorOverlay::composite_rgb8 & rasterize_rgba8
// ============================================================================

void EditorOverlay::composite_rgb8(
    std::span<uint8_t> rgb8,
    uint32_t width,
    uint32_t height,
    const EditorDocument& doc,
    umbra::math::Vec2 camera_pos,
    const EditorOverlayConfig& cfg,
    float time_sec) {
    if (width == 0U || height == 0U) {
        return;
    }
    const std::size_t expected_bytes =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U;
    if (rgb8.size() < expected_bytes) {
        return;
    }

    CanvasRgb8 canvas{};
    canvas.pixels = rgb8;
    canvas.width = static_cast<int32_t>(width);
    canvas.height = static_cast<int32_t>(height);
    canvas.channels = 3U;
    render_overlay_into(canvas, width, height, doc, camera_pos, cfg, time_sec);
}

void EditorOverlay::rasterize_rgba8(
    std::span<uint8_t> rgba8,
    uint32_t width,
    uint32_t height,
    const EditorDocument& doc,
    umbra::math::Vec2 camera_pos,
    const EditorOverlayConfig& cfg,
    float time_sec) {
    if (width == 0U || height == 0U) {
        return;
    }
    const std::size_t expected_bytes =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
    if (rgba8.size() < expected_bytes) {
        return;
    }

    // Clear entire overlay to fully transparent (alpha = 0)
    std::fill_n(rgba8.data(), expected_bytes, uint8_t{0U});

    CanvasRgb8 canvas{};
    canvas.pixels = rgba8;
    canvas.width = static_cast<int32_t>(width);
    canvas.height = static_cast<int32_t>(height);
    canvas.channels = 4U;
    render_overlay_into(canvas, width, height, doc, camera_pos, cfg, time_sec);
}

// ============================================================================
// EditorOverlay::handle_shortcut
// ============================================================================

bool EditorOverlay::handle_shortcut(EditorDocument& doc, char key_ascii) {
    const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(key_ascii)));

    switch (key) {
        case 'z':
            return doc.undo();

        case 'y':
            return doc.redo();

        case 'g':
            doc.set_snap_enabled(!doc.snap_enabled());
            return true;

        case '[':
        case ']': {
            const auto items = enumerate_selectables(doc);
            if (items.empty()) {
                return false;
            }
            const Selection cur = doc.selection();
            if (!cur.valid()) {
                doc.select((key == ']') ? items.front() : items.back());
                return true;
            }
            std::size_t idx = 0U;
            bool found = false;
            for (std::size_t i = 0U; i < items.size(); ++i) {
                if (items[i] == cur) {
                    idx = i;
                    found = true;
                    break;
                }
            }
            if (!found) {
                doc.select(items.front());
                return true;
            }
            const std::size_t next_idx = (key == ']')
                ? ((idx + 1U) % items.size())
                : ((idx + items.size() - 1U) % items.size());
            doc.select(items[next_idx]);
            return true;
        }

        case 'a':
        case 'd':
        case 'w':
        case 's': {
            if (!doc.selection().valid()) {
                return false;
            }
            const float step = doc.snap_enabled() ? doc.grid_snap() : 0.25f;
            math::Vec2 delta{};
            if (key == 'a') delta.x = -step;
            if (key == 'd') delta.x = step;
            if (key == 'w') delta.y = step;
            if (key == 's') delta.y = -step;

            const math::Vec2 cur_pos = current_selection_pos(doc);
            return doc.move_selected(cur_pos + delta);
        }

        default:
            return false;
    }
}

void EditorToolPanelsState::sync_from_mixer(const audio::AudioMixerGraph& mixer) noexcept {
    for (std::size_t i = 0u; i < 6u; ++i) {
        const auto& b = mixer.bus_state(static_cast<audio::AudioBusId>(i));
        bus_gain[i] = b.gain;
        bus_reverb_send[i] = b.reverb_send;
        bus_mute[i] = b.mute;
        bus_solo[i] = b.solo;
        bus_peak[i] = std::max(b.last_peak_l, b.last_peak_r);
    }
    reverb_preset_idx = static_cast<int32_t>(mixer.reverb_preset());
    reverb_params = mixer.reverb_params();
}

void EditorToolPanelsState::apply_to_mixer(audio::AudioMixerGraph& mixer) const noexcept {
    for (std::size_t i = 0u; i < 6u; ++i) {
        const auto id = static_cast<audio::AudioBusId>(i);
        mixer.set_bus_gain(id, bus_gain[i]);
        mixer.set_bus_reverb_send(id, bus_reverb_send[i]);
        mixer.set_bus_mute(id, bus_mute[i]);
        mixer.set_bus_solo(id, bus_solo[i]);
    }
    mixer.set_reverb_params(reverb_params);
}

// ============================================================================
// Optional Dear ImGui Docking Hook (compiled only when UMBRA_HAS_IMGUI=1)
// ============================================================================

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
void EditorOverlay::draw_imgui_panels(
    EditorDocument& doc,
    EditorOverlayConfig& cfg,
    EditorToolPanelsState* panels) {
    // DockSpace root + Hierarchy + Inspector + LookDev Orbit + Animation Timeline + Audio Mixer.
    // Isolated inside umbra_editor so final game runtime builds stay ImGui-free.
#ifdef IMGUI_HAS_DOCK
    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
#endif

    // --- Toolbar ---
    if (ImGui::Begin("Umbra25D Toolbar")) {
        if (ImGui::Button("Undo") && doc.can_undo()) { (void)doc.undo(); }
        ImGui::SameLine();
        if (ImGui::Button("Redo") && doc.can_redo()) { (void)doc.redo(); }
        ImGui::SameLine();
        bool snap = doc.snap_enabled();
        if (ImGui::Checkbox("Snap", &snap)) { doc.set_snap_enabled(snap); }
        ImGui::SameLine();
        if (ImGui::Button("+Platform")) {
            doc.add_platform({-1.5f, -0.15f, 1.5f, 0.15f, false});
        }
        ImGui::SameLine();
        if (ImGui::Button("+OneWay")) {
            doc.add_platform({-1.5f, -0.12f, 1.5f, 0.12f, true});
        }
        ImGui::SameLine();
        if (ImGui::Button("+Light")) {
            doc.add_light({{0.0f, 1.0f, 1.5f}, {1.0f, 0.72f, 0.35f}, 3.2f, 6.5f});
        }
        ImGui::SameLine();
        if (ImGui::Button("+Enemy")) {
            doc.add_enemy({"shadow_stalker", {0.0f, -1.5f}, 2.0f});
        }
        ImGui::SameLine();
        if (ImGui::Button("Duplicate")) { (void)doc.duplicate_selected(); }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) { (void)doc.delete_selected(); }
    }
    ImGui::End();

    // --- Hierarchy ---
    if (ImGui::Begin("Hierarchy")) {
        const auto& sc = doc.scene();
        const Selection cur = doc.selection();
        if (ImGui::Selectable("Player Spawn", cur.kind == SelectionKind::PlayerSpawn)) {
            doc.select({SelectionKind::PlayerSpawn, 0u});
        }
        for (std::size_t i = 0u; i < sc.platforms.size(); ++i) {
            const std::string lbl = (sc.platforms[i].one_way ? "OneWay #" : "Platform #") + std::to_string(i);
            if (ImGui::Selectable(lbl.c_str(), cur.kind == SelectionKind::Platform && cur.index == i)) {
                doc.select({SelectionKind::Platform, i});
            }
        }
        for (std::size_t i = 0u; i < sc.slopes.size(); ++i) {
            const std::string lbl = "Slope #" + std::to_string(i);
            if (ImGui::Selectable(lbl.c_str(), cur.kind == SelectionKind::Slope && cur.index == i)) {
                doc.select({SelectionKind::Slope, i});
            }
        }
        for (std::size_t i = 0u; i < sc.pillars.size(); ++i) {
            const std::string lbl = "Pillar #" + std::to_string(i);
            if (ImGui::Selectable(lbl.c_str(), cur.kind == SelectionKind::Pillar && cur.index == i)) {
                doc.select({SelectionKind::Pillar, i});
            }
        }
        for (std::size_t i = 0u; i < sc.lights.size(); ++i) {
            const std::string lbl = "Light #" + std::to_string(i);
            if (ImGui::Selectable(lbl.c_str(), cur.kind == SelectionKind::Light && cur.index == i)) {
                doc.select({SelectionKind::Light, i});
            }
        }
        for (std::size_t i = 0u; i < sc.enemies.size(); ++i) {
            const std::string lbl = sc.enemies[i].archetype + " #" + std::to_string(i);
            if (ImGui::Selectable(lbl.c_str(), cur.kind == SelectionKind::Enemy && cur.index == i)) {
                doc.select({SelectionKind::Enemy, i});
            }
        }
    }
    ImGui::End();

    // --- Inspector & LookDev ---
    if (ImGui::Begin("Umbra25D Inspector")) {
        ImGui::Checkbox("Grid (1m)", &cfg.show_grid);
        ImGui::Checkbox("Gizmos", &cfg.show_gizmos);
        ImGui::Checkbox("Patrol Ranges", &cfg.show_patrol_ranges);
        ImGui::SliderFloat("Zoom Height (m)", &cfg.viewport_world_height, 3.0f, 30.0f);
        ImGui::Separator();

        const Selection sel = doc.selection();
        const auto& sc = doc.scene();
        if (sel.kind == SelectionKind::PlayerSpawn) {
            float p[2] = {sc.player_spawn.x, sc.player_spawn.y};
            if (ImGui::DragFloat2("Spawn Pos", p, 0.1f)) { doc.set_player_spawn({p[0], p[1]}); }
        } else if (sel.kind == SelectionKind::Platform && sel.index < sc.platforms.size()) {
            auto p = sc.platforms[sel.index];
            float rect[4] = {p.min_x, p.min_y, p.max_x, p.max_y};
            bool changed = ImGui::DragFloat4("Bounds (minX,minY,maxX,maxY)", rect, 0.1f);
            changed = ImGui::Checkbox("One-Way", &p.one_way) || changed;
            if (changed) {
                p.min_x = rect[0]; p.min_y = rect[1]; p.max_x = rect[2]; p.max_y = rect[3];
                (void)doc.update_platform(sel.index, p);
            }
        } else if (sel.kind == SelectionKind::Light && sel.index < sc.lights.size()) {
            auto l = sc.lights[sel.index];
            float pos[3] = {l.pos.x, l.pos.y, l.pos.z};
            float col[3] = {l.color.x, l.color.y, l.color.z};
            bool changed = ImGui::DragFloat3("Light Pos", pos, 0.1f);
            changed = ImGui::ColorEdit3("Color", col) || changed;
            changed = ImGui::SliderFloat("Intensity", &l.intensity, 0.0f, 12.0f) || changed;
            changed = ImGui::SliderFloat("Radius", &l.radius, 0.5f, 20.0f) || changed;
            if (changed) {
                l.pos = {pos[0], pos[1], pos[2]};
                l.color = {col[0], col[1], col[2]};
                (void)doc.update_light(sel.index, l);
            }
        } else if (sel.kind == SelectionKind::Enemy && sel.index < sc.enemies.size()) {
            auto e = sc.enemies[sel.index];
            float pos[2] = {e.pos.x, e.pos.y};
            bool changed = ImGui::DragFloat2("Enemy Pos", pos, 0.1f);
            changed = ImGui::SliderFloat("Patrol Radius", &e.patrol_radius, 0.0f, 12.0f) || changed;
            if (changed) {
                e.pos = {pos[0], pos[1]};
                (void)doc.update_enemy(sel.index, e);
            }
        } else {
            auto t = sc.tuning;
            bool changed = ImGui::DragFloat("Gravity Up", &t.gravity_up, 0.5f, -80.0f, -5.0f);
            changed = ImGui::DragFloat("Gravity Down", &t.gravity_down, 0.5f, -100.0f, -5.0f) || changed;
            changed = ImGui::DragFloat("Jump Impulse", &t.jump_impulse, 0.2f, 4.0f, 30.0f) || changed;
            changed = ImGui::DragFloat("Max Run Speed", &t.max_run_speed, 0.2f, 1.0f, 20.0f) || changed;
            if (changed) { doc.set_tuning(t); }
        }

        ImGui::Separator();
        ImGui::Checkbox("LookDev Orbit Rig", &doc.lookdev().enabled);
        if (doc.lookdev().enabled) {
            ImGui::SliderFloat("Azimuth (deg)", &doc.lookdev().azimuth_deg, 0.0f, 360.0f);
            ImGui::SliderFloat("Elevation Z", &doc.lookdev().elevation_z, 0.2f, 4.0f);
            ImGui::SliderFloat("Orbit Radius", &doc.lookdev().orbit_radius, 0.5f, 6.0f);
        }

        ImGui::Separator();
        const auto val = doc.validate();
        ImGui::Text("Validation: %s (%zu err, %zu warn)",
                    val.ok ? "OK" : "FAILED", val.errors.size(), val.warnings.size());
        for (const auto& e : val.errors) { ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "! %s", e.c_str()); }
        for (const auto& w : val.warnings) { ImGui::TextColored({1.0f, 0.85f, 0.4f, 1.0f}, "* %s", w.c_str()); }
    }
    ImGui::End();

    if (panels != nullptr) {
        // --- Animation Timeline Panel ---
        if (ImGui::Begin("Animation Timeline")) {
            ImGui::Text("Clip: %s", panels->clip_name.c_str());
            ImGui::SameLine();
            if (ImGui::Button(panels->anim_playing ? "Pause" : "Play")) {
                panels->anim_playing = !panels->anim_playing;
            }
            ImGui::SameLine();
            if (ImGui::Button("Step +1f")) {
                const float dt = 1.0f / std::max(panels->anim_fps, 1.0f);
                panels->anim_playhead_sec += dt;
                if (panels->anim_loop && panels->anim_duration_sec > 0.0f &&
                    panels->anim_playhead_sec > panels->anim_duration_sec) {
                    panels->anim_playhead_sec = 0.0f;
                }
            }
            ImGui::SameLine();
            ImGui::Checkbox("Loop", &panels->anim_loop);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90.0f);
            ImGui::SliderFloat("FPS", &panels->anim_fps, 12.0f, 120.0f, "%.0f");
            ImGui::SliderFloat("Playhead (s)", &panels->anim_playhead_sec, 0.0f,
                               std::max(panels->anim_duration_sec, 0.1f));
            if (ImGui::Button("+ Keyframe")) {
                panels->keyframe_times.push_back(panels->anim_playhead_sec);
                std::sort(panels->keyframe_times.begin(), panels->keyframe_times.end());
            }
            ImGui::SameLine();
            if (ImGui::Button("- Keyframe") && !panels->keyframe_times.empty()) {
                const std::size_t idx = static_cast<std::size_t>(
                    std::clamp(panels->selected_keyframe, 0,
                               static_cast<int32_t>(panels->keyframe_times.size()) - 1));
                panels->keyframe_times.erase(panels->keyframe_times.begin() + static_cast<std::ptrdiff_t>(idx));
                panels->selected_keyframe = std::max(0, panels->selected_keyframe - 1);
            }

            // Visual scrubber bar with keyframe diamonds
            const ImVec2 bar_pos = ImGui::GetCursorScreenPos();
            const float bar_w = std::max(120.0f, ImGui::GetContentRegionAvail().x);
            const float bar_h = 28.0f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(bar_pos, ImVec2(bar_pos.x + bar_w, bar_pos.y + bar_h), IM_COL32(28, 32, 42, 255), 3.0f);
            dl->AddRect(bar_pos, ImVec2(bar_pos.x + bar_w, bar_pos.y + bar_h), IM_COL32(90, 102, 128, 255), 3.0f);
            const float dur = std::max(panels->anim_duration_sec, 0.001f);
            for (std::size_t i = 0u; i < panels->keyframe_times.size(); ++i) {
                const float t = std::clamp(panels->keyframe_times[i] / dur, 0.0f, 1.0f);
                const float kx = bar_pos.x + t * bar_w;
                const float ky = bar_pos.y + bar_h * 0.5f;
                const ImU32 kcol = (static_cast<int32_t>(i) == panels->selected_keyframe)
                                       ? IM_COL32(255, 210, 72, 255)
                                       : IM_COL32(120, 195, 255, 255);
                dl->AddQuadFilled(ImVec2(kx, ky - 7.0f), ImVec2(kx + 6.0f, ky),
                                  ImVec2(kx, ky + 7.0f), ImVec2(kx - 6.0f, ky), kcol);
            }
            const float ph_t = std::clamp(panels->anim_playhead_sec / dur, 0.0f, 1.0f);
            const float ph_x = bar_pos.x + ph_t * bar_w;
            dl->AddLine(ImVec2(ph_x, bar_pos.y), ImVec2(ph_x, bar_pos.y + bar_h), IM_COL32(255, 92, 92, 255), 2.0f);
            ImGui::Dummy(ImVec2(bar_w, bar_h + 4.0f));
        }
        ImGui::End();

        // --- Audio Mixer & Reverb Panel ---
        if (ImGui::Begin("Audio Mixer & Reverb")) {
            static constexpr const char* kBusNames[6] = {
                "Master", "Music", "SFX", "Ambience", "UI", "Voice"
            };
            static constexpr const char* kPresetNames[5] = {
                "Dry", "Forest", "Cathedral", "Cave", "Crypt"
            };

            if (ImGui::Combo("Reverb Preset", &panels->reverb_preset_idx, kPresetNames, 5)) {
                panels->reverb_params = audio::ReverbParams::from_preset(
                    static_cast<audio::ReverbPreset>(std::clamp(panels->reverb_preset_idx, 0, 4)));
            }
            ImGui::SliderFloat("Room Size", &panels->reverb_params.room_size, 0.0f, 0.99f);
            ImGui::SliderFloat("Damping", &panels->reverb_params.damping, 0.0f, 1.0f);
            ImGui::SliderFloat("Wet", &panels->reverb_params.wet, 0.0f, 1.0f);
            ImGui::SliderFloat("Dry", &panels->reverb_params.dry, 0.0f, 1.0f);
            ImGui::Separator();

            for (std::size_t i = 0u; i < 6u; ++i) {
                ImGui::PushID(static_cast<int>(i));
                ImGui::Text("%-8s", kBusNames[i]);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(100.0f);
                ImGui::SliderFloat("##gain", &panels->bus_gain[i], 0.0f, 1.5f, "%.2f");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70.0f);
                ImGui::SliderFloat("##rev", &panels->bus_reverb_send[i], 0.0f, 1.0f, "R %.2f");
                ImGui::SameLine();
                ImGui::Checkbox("M", &panels->bus_mute[i]);
                ImGui::SameLine();
                ImGui::Checkbox("S", &panels->bus_solo[i]);
                ImGui::SameLine();
                ImGui::ProgressBar(std::clamp(panels->bus_peak[i], 0.0f, 1.0f), ImVec2(60.0f, 0.0f), "");
                ImGui::PopID();
            }
        }
        ImGui::End();
    }
}
#endif

} // namespace umbra::editor
