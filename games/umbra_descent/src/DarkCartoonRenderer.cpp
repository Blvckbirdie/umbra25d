#include "descent/DarkCartoonRenderer.hpp"

#include "umbra/art/Art25D.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::descent {
namespace {

using umbra::math::Aabb2D;
using umbra::math::Vec2;
using umbra::math::Vec3;
using umbra::math::Vec4;
using umbra::math::clamp;
using umbra::math::kPi;
using umbra::math::lerp;
using umbra::math::normalize;
using umbra::math::saturate;
using umbra::math::smoothstep;

// =============================================================================
// Backend Factory Helper
// =============================================================================

[[nodiscard]] std::unique_ptr<rhi::IRenderBackend> create_preferred_rhi_backend(
    std::string_view preferred_backend,
    std::uint32_t width,
    std::uint32_t height) {
    const std::uint32_t safe_w = std::max(width, 1u);
    const std::uint32_t safe_h = std::max(height, 1u);

    if (preferred_backend == "vulkan" || preferred_backend == "auto" || preferred_backend.empty()) {
        if (rhi::is_vulkan_backend_available()) {
            if (auto vk = rhi::create_vulkan_backend(safe_w, safe_h); vk != nullptr) {
                return vk;
            }
        }
        return rhi::create_software_ref_backend(safe_w, safe_h);
    }

    if (preferred_backend == "sdl_gpu" || preferred_backend == "sdlgpu") {
        if (rhi::is_sdl_gpu_backend_available()) {
            if (auto sdl = rhi::create_sdl_gpu_backend(safe_w, safe_h); sdl != nullptr) {
                return sdl;
            }
        }
        return rhi::create_software_ref_backend(safe_w, safe_h);
    }

    return rhi::create_software_ref_backend(safe_w, safe_h);
}

// =============================================================================
// Cached Procedural 2.5D Multi-Layer Sprites (Afterimages, Enemies, Pillars)
// =============================================================================

struct ProceduralSpriteCache {
    art::MultiLayerSprite25D hunter_idle;
    art::MultiLayerSprite25D hunter_attack;
    art::MultiLayerSprite25D stalker_idle;
    art::MultiLayerSprite25D stalker_telegraph;
    art::MultiLayerSprite25D warden_idle;
    art::MultiLayerSprite25D warden_telegraph;
    art::MultiLayerSprite25D gothic_pillar;

    ProceduralSpriteCache()
        : hunter_idle(art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.2f, false)),
          hunter_attack(art::ProceduralArtFactory::create_shadow_hunter_sprite(64u, 96u, 0.7f, true)),
          stalker_idle(art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.2f, 0.0f)),
          stalker_telegraph(art::ProceduralArtFactory::create_shadow_stalker_sprite(64u, 88u, 0.8f, 1.0f)),
          warden_idle(art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.2f, 0.0f)),
          warden_telegraph(art::ProceduralArtFactory::create_armored_warden_sprite(88u, 112u, 0.8f, 1.0f)),
          gothic_pillar(art::ProceduralArtFactory::create_gothic_pillar_sprite(48u, 96u)) {}
};

[[nodiscard]] const ProceduralSpriteCache& sprite_cache() {
    static const ProceduralSpriteCache kCache{};
    return kCache;
}

// =============================================================================
// Lightweight Crisp Dark-Gothic HUD Compositor (RGB8, Zero External Deps)
// =============================================================================

struct ColorRgba {
    std::uint8_t r = 0u;
    std::uint8_t g = 0u;
    std::uint8_t b = 0u;
    std::uint8_t a = 255u;
};

[[nodiscard]] inline std::uint8_t float_to_u8(float v) noexcept {
    if (!std::isfinite(v) || v <= 0.0f) {
        return 0u;
    }
    if (v >= 1.0f) {
        return 255u;
    }
    return static_cast<std::uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

[[nodiscard]] inline ColorRgba vec3_to_rgba(Vec3 c, std::uint8_t alpha = 255u) noexcept {
    return {float_to_u8(c.x), float_to_u8(c.y), float_to_u8(c.z), alpha};
}

[[nodiscard]] inline ColorRgba scale_alpha(ColorRgba c, float factor) noexcept {
    const float clamped = clamp(factor, 0.0f, 1.0f);
    return {
        c.r,
        c.g,
        c.b,
        static_cast<std::uint8_t>(std::clamp(static_cast<float>(c.a) * clamped + 0.5f, 0.0f, 255.0f))
    };
}

[[nodiscard]] inline ColorRgba lerp_color(ColorRgba a, ColorRgba b, float t) noexcept {
    const float u = clamp(t, 0.0f, 1.0f);
    auto mix_ch = [u](std::uint8_t x, std::uint8_t y) noexcept -> std::uint8_t {
        const float val = static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * u;
        return static_cast<std::uint8_t>(std::clamp(val + 0.5f, 0.0f, 255.0f));
    };
    return {mix_ch(a.r, b.r), mix_ch(a.g, b.g), mix_ch(a.b, b.b), mix_ch(a.a, b.a)};
}

[[nodiscard]] inline std::string_view bounded_snprintf_view(
    const char* buf,
    std::size_t buf_size,
    int written) noexcept {
    if (written <= 0 || buf_size == 0u) {
        return {};
    }
    const std::size_t max_len = buf_size - 1u;
    return std::string_view(buf, std::min(static_cast<std::size_t>(written), max_len));
}

struct Rgb8Canvas {
    std::span<std::uint8_t> pixels;
    std::int32_t width = 0;
    std::int32_t height = 0;

    void blend_pixel(std::int32_t x, std::int32_t y, ColorRgba col) const noexcept {
        if (x < 0 || y < 0 || x >= width || y >= height || col.a == 0u) {
            return;
        }
        const std::size_t off =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
             static_cast<std::size_t>(x)) * 3u;
        if (col.a == 255u) {
            pixels[off + 0u] = col.r;
            pixels[off + 1u] = col.g;
            pixels[off + 2u] = col.b;
            return;
        }
        const std::uint32_t a = col.a;
        const std::uint32_t inv_a = 255u - a;
        pixels[off + 0u] = static_cast<std::uint8_t>((pixels[off + 0u] * inv_a + col.r * a + 127u) / 255u);
        pixels[off + 1u] = static_cast<std::uint8_t>((pixels[off + 1u] * inv_a + col.g * a + 127u) / 255u);
        pixels[off + 2u] = static_cast<std::uint8_t>((pixels[off + 2u] * inv_a + col.b * a + 127u) / 255u);
    }

    void fill_rect(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, ColorRgba col) const noexcept {
        if (w <= 0 || h <= 0 || col.a == 0u) {
            return;
        }
        const std::int32_t x0 = std::max(0, x);
        const std::int32_t y0 = std::max(0, y);
        const std::int32_t x1 = static_cast<std::int32_t>(
            std::min<std::int64_t>(width, static_cast<std::int64_t>(x) + static_cast<std::int64_t>(w)));
        const std::int32_t y1 = static_cast<std::int32_t>(
            std::min<std::int64_t>(height, static_cast<std::int64_t>(y) + static_cast<std::int64_t>(h)));
        for (std::int32_t py = y0; py < y1; ++py) {
            for (std::int32_t px = x0; px < x1; ++px) {
                blend_pixel(px, py, col);
            }
        }
    }

    void fill_gradient_h(
        std::int32_t x,
        std::int32_t y,
        std::int32_t w,
        std::int32_t h,
        ColorRgba left_col,
        ColorRgba right_col) const noexcept {
        if (w <= 0 || h <= 0) {
            return;
        }
        const std::int32_t x0 = std::max(0, x);
        const std::int32_t y0 = std::max(0, y);
        const std::int32_t x1 = static_cast<std::int32_t>(
            std::min<std::int64_t>(width, static_cast<std::int64_t>(x) + static_cast<std::int64_t>(w)));
        const std::int32_t y1 = static_cast<std::int32_t>(
            std::min<std::int64_t>(height, static_cast<std::int64_t>(y) + static_cast<std::int64_t>(h)));
        const float denom = static_cast<float>(std::max(w - 1, 1));
        for (std::int32_t px = x0; px < x1; ++px) {
            const float t = static_cast<float>(px - x) / denom;
            const ColorRgba col = lerp_color(left_col, right_col, t);
            for (std::int32_t py = y0; py < y1; ++py) {
                blend_pixel(px, py, col);
            }
        }
    }

    void stroke_rect(
        std::int32_t x,
        std::int32_t y,
        std::int32_t w,
        std::int32_t h,
        std::int32_t thickness,
        ColorRgba col) const noexcept {
        if (w <= 0 || h <= 0 || thickness <= 0) {
            return;
        }
        const std::int32_t t = std::min({thickness, w, h});
        fill_rect(x, y, w, t, col);
        const std::int32_t bot_y = std::max(y + t, y + h - t);
        const std::int32_t bot_h = (y + h) - bot_y;
        if (bot_h > 0) {
            fill_rect(x, bot_y, w, bot_h, col);
        }
        const std::int32_t mid_h = bot_y - (y + t);
        if (mid_h > 0) {
            fill_rect(x, y + t, t, mid_h, col);
            const std::int32_t right_x = std::max(x + t, x + w - t);
            const std::int32_t right_w = (x + w) - right_x;
            if (right_w > 0) {
                fill_rect(right_x, y + t, right_w, mid_h, col);
            }
        }
    }

    void draw_gothic_panel(
        std::int32_t x,
        std::int32_t y,
        std::int32_t w,
        std::int32_t h,
        std::int32_t scale,
        ColorRgba bg,
        ColorRgba border,
        ColorRgba accent) const noexcept {
        if (w <= 0 || h <= 0) {
            return;
        }
        // Heavy comic ink drop shadow
        fill_rect(x + scale * 2, y + scale * 2, w, h, {4, 3, 8, static_cast<std::uint8_t>(bg.a / 2u)});
        // Obsidian fill
        fill_rect(x, y, w, h, bg);
        // Subtle top highlight
        fill_rect(x + scale, y + scale, std::max(0, w - 2 * scale), scale, {210, 215, 245, 28});
        // Bold ink outer outline + metallic inner trim
        stroke_rect(x, y, w, h, scale, {6, 5, 12, 248});
        if (w > 2 * scale && h > 2 * scale) {
            stroke_rect(x + scale, y + scale, w - 2 * scale, h - 2 * scale, scale, border);
        }
        // Gothic corner studs
        const std::int32_t stud = scale * 2;
        if (w >= stud * 3 && h >= stud * 3) {
            fill_rect(x, y, stud, stud, accent);
            fill_rect(x + w - stud, y, stud, stud, accent);
            fill_rect(x, y + h - stud, stud, stud, accent);
            fill_rect(x + w - stud, y + h - stud, stud, stud, accent);
        }
    }
};

using Glyph5x7 = std::array<std::uint8_t, 7>;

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
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case '\'': return {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00};
        default: return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

// Decode ASCII and fold Portuguese UTF-8 accented letters & dashes cleanly
[[nodiscard]] char next_decoded_char(std::string_view text, std::size_t& idx) noexcept {
    const unsigned char c0 = static_cast<unsigned char>(text[idx]);
    if (c0 < 0x80u) {
        idx += 1u;
        return static_cast<char>(c0);
    }
    if (c0 == 0xC3u && idx + 1u < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[idx + 1u]);
        idx += 2u;
        switch (c1) {
            case 0x80u: case 0x81u: case 0x82u: case 0x83u: case 0x84u:
            case 0xA0u: case 0xA1u: case 0xA2u: case 0xA3u: case 0xA4u:
                return 'A';
            case 0x87u: case 0xA7u:
                return 'C';
            case 0x88u: case 0x89u: case 0x8Au: case 0x8Bu:
            case 0xA8u: case 0xA9u: case 0xAAu: case 0xABu:
                return 'E';
            case 0x8Cu: case 0x8Du: case 0x8Eu: case 0x8Fu:
            case 0xACu: case 0xADu: case 0xAEu: case 0xAFu:
                return 'I';
            case 0x92u: case 0x93u: case 0x94u: case 0x95u: case 0x96u:
            case 0xB2u: case 0xB3u: case 0xB4u: case 0xB5u: case 0xB6u:
                return 'O';
            case 0x99u: case 0x9Au: case 0x9Bu: case 0x9Cu:
            case 0xB9u: case 0xBAu: case 0xBBu: case 0xBCu:
                return 'U';
            default:
                return ' ';
        }
    }
    if (c0 == 0xE2u && idx + 2u < text.size() &&
        static_cast<unsigned char>(text[idx + 1u]) == 0x80u) {
        const unsigned char c2 = static_cast<unsigned char>(text[idx + 2u]);
        idx += 3u;
        if (c2 == 0x94u || c2 == 0x93u) {
            return '-';
        }
        return ' ';
    }
    idx += 1u;
    while (idx < text.size() &&
           (static_cast<unsigned char>(text[idx]) & 0xC0u) == 0x80u) {
        idx += 1u;
    }
    return ' ';
}

[[nodiscard]] std::int32_t measure_text_width(std::string_view text, std::int32_t scale) noexcept {
    if (scale <= 0) {
        return 0;
    }
    std::int32_t count = 0;
    std::size_t idx = 0u;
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
    const Rgb8Canvas& canvas,
    std::int32_t x,
    std::int32_t y,
    std::string_view text,
    std::int32_t scale,
    ColorRgba fg,
    ColorRgba shadow = {5, 4, 10, 238}) noexcept {
    if (text.empty() || scale <= 0 || fg.a == 0u) {
        return;
    }
    const ColorRgba eff_shadow = scale_alpha(shadow, static_cast<float>(fg.a) / 255.0f);
    std::int32_t cursor_x = x;
    std::size_t idx = 0u;

    while (idx < text.size()) {
        const char ch = next_decoded_char(text, idx);
        const Glyph5x7 g = glyph_for_char(ch);
        for (std::int32_t row = 0; row < 7; ++row) {
            const std::uint8_t bits = g[static_cast<std::size_t>(row)];
            if (bits == 0u) {
                continue;
            }
            for (std::int32_t col = 0; col < 5; ++col) {
                if ((bits & (1u << (4 - col))) == 0u) {
                    continue;
                }
                const std::int32_t px = cursor_x + col * scale;
                const std::int32_t py = y + row * scale;
                canvas.fill_rect(px + scale, py + scale, scale, scale, eff_shadow);
                canvas.fill_rect(px, py, scale, scale, fg);
            }
        }
        cursor_x += 6 * scale;
    }
}

[[nodiscard]] ColorRgba combo_rank_color(ComboRank rank) noexcept {
    switch (rank) {
        case ComboRank::D:       return {192, 198, 214, 255};
        case ComboRank::C:       return {142, 206, 248, 255};
        case ComboRank::B:       return {112, 232, 196, 255};
        case ComboRank::A:       return {252, 224, 112, 255};
        case ComboRank::S:       return {255, 178, 68, 255};
        case ComboRank::SS:      return {255, 104, 62, 255};
        case ComboRank::SSS:     return {255, 56, 86, 255};
        case ComboRank::Abyssal: return {238, 124, 255, 255};
        case ComboRank::None:
        default:                 return {210, 216, 230, 255};
    }
}

void draw_progress_bar(
    const Rgb8Canvas& canvas,
    std::int32_t bx,
    std::int32_t by,
    std::int32_t bar_w,
    std::int32_t bar_h,
    std::int32_t scale,
    float ratio,
    ColorRgba trough_col,
    ColorRgba border_col,
    ColorRgba fill_left,
    ColorRgba fill_right,
    ColorRgba ember_col) noexcept {
    if (bar_w <= 0 || bar_h <= 0) {
        return;
    }
    canvas.fill_rect(bx, by, bar_w, bar_h, trough_col);
    canvas.stroke_rect(bx, by, bar_w, bar_h, scale, border_col);

    const std::int32_t inner_w = std::max(0, bar_w - 2 * scale);
    const std::int32_t inner_h = std::max(0, bar_h - 2 * scale);
    const float clamped_ratio = clamp(ratio, 0.0f, 1.0f);
    const std::int32_t fill_w = std::clamp(
        static_cast<std::int32_t>(std::lround(static_cast<float>(inner_w) * clamped_ratio)),
        0,
        inner_w);

    if (fill_w > 0 && inner_h > 0) {
        canvas.fill_gradient_h(bx + scale, by + scale, fill_w, inner_h, fill_left, fill_right);
        const std::int32_t spec_h = std::max(1, inner_h / 3);
        canvas.fill_rect(bx + scale, by + scale, fill_w, spec_h, {255, 232, 240, 88});
        if (fill_w < inner_w) {
            const std::int32_t ember_w = std::min(scale, fill_w);
            const std::int32_t ember_x = bx + scale + fill_w - ember_w;
            canvas.fill_rect(ember_x, by + scale, ember_w, inner_h, ember_col);
        }
    }
}

} // namespace

// =============================================================================
// DarkCartoonRenderer Implementation
// =============================================================================

bool DarkCartoonRenderer::initialize(std::string_view preferred_backend) {
    backend_ = create_preferred_rhi_backend(preferred_backend, 1280u, 720u);
    hunter_model_ = assets::ProceduralGltfFactory::create_articulated_shadow_hunter();
    initialized_ = (backend_ != nullptr && !hunter_model_.primitives.empty());
    return initialized_;
}

std::string_view DarkCartoonRenderer::active_backend_name() const noexcept {
    if (backend_ == nullptr) {
        return "Uninitialized";
    }
    return backend_->backend_name();
}

void DarkCartoonRenderer::render_session_to_rgb8(
    const DescentPhaseSession& session,
    std::uint32_t width,
    std::uint32_t height,
    std::vector<std::uint8_t>& out_rgb8) {
    if (width == 0u || height == 0u) {
        out_rgb8.clear();
        return;
    }

    if (!initialized_ || backend_ == nullptr) {
        if (!initialize("vulkan")) {
            out_rgb8.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u, 0u);
            return;
        }
    }

    if (backend_->width() != width || backend_->height() != height) {
        const std::string_view current_name = backend_->backend_name();
        const std::string_view pref =
            (current_name.find("Vulkan") != std::string_view::npos) ? std::string_view("vulkan") :
            (current_name.find("SdlGpu") != std::string_view::npos) ? std::string_view("sdl_gpu") :
                                                                      std::string_view("software");
        backend_ = create_preferred_rhi_backend(pref, width, height);
        if (backend_ == nullptr) {
            out_rgb8.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u, 0u);
            return;
        }
    }

    const PhaseSpec& phase = session.phase();
    const BiomeVisualProfile& vis = session.lighting();
    const HunterState& hunter = session.hunter();
    const DescentEnemy* boss = session.active_boss();
    const ProceduralSpriteCache& cache = sprite_cache();

    const float time_sec = static_cast<float>(session.ticks_elapsed()) / 120.0f;
    const float dark_t = saturate(phase.darkness_intensity);
    const bool in_slowmo = (hunter.slowmo_ticks > 0u);

    rhi::RenderScene25D scene{};
    scene.time_sec = time_sec;
    scene.viewport_world_height = (boss != nullptr) ? 9.8f : 9.0f;

    // Frame camera dynamically on Hunter (with subtle anticipation toward Boss if active)
    Vec2 cam_target{
        hunter.pos.x + hunter.facing * 1.15f,
        std::max(hunter.pos.y + 1.35f, 2.65f)
    };
    if (boss != nullptr) {
        cam_target.x = lerp(cam_target.x, (hunter.pos.x + boss->pos.x) * 0.5f, 0.38f);
        cam_target.y = std::max(lerp(cam_target.y, std::max(hunter.pos.y, boss->pos.y) + 1.45f, 0.25f), 2.8f);
    }
    scene.camera_pos = cam_target;

    // Directional biome lighting (shifts across all 10 biomes and deepens from Phase 1 to 151)
    scene.sun.dir = normalize(Vec3{-0.46f, -0.72f, -0.52f});
    scene.sun.color = lerp(vis.sky_horizon * 1.35f + Vec3{0.18f, 0.18f, 0.22f}, vis.rim_color, 0.42f);
    scene.sun.intensity = lerp(1.30f, 0.72f, dark_t);
    if (in_slowmo) {
        scene.sun.color = lerp(scene.sun.color, Vec3{0.42f, 0.58f, 1.0f}, 0.55f);
        scene.sun.intensity *= 0.78f;
    }

    // Dynamic Point Lights (Hunter blade aura, Biome accent torches, Boss Form I/II aura, Slash flash)
    scene.lights.reserve(8u);
    {
        // 1. Hunter's agile silver blade & focus aura
        const float combo_boost = clamp(static_cast<float>(hunter.hit_counter) * 0.015f, 0.0f, 1.2f);
        rhi::PointLight25D hunter_light{};
        hunter_light.pos = {hunter.pos.x + hunter.facing * 0.65f, hunter.pos.y + 0.55f, 1.55f};
        hunter_light.color = in_slowmo
            ? Vec3{0.45f, 0.78f, 1.0f}
            : lerp(vis.rim_color, Vec3{0.82f, 0.90f, 1.0f}, hunter.attacking ? 0.55f : 0.25f);
        hunter_light.intensity = (hunter.attacking ? 2.55f : 1.75f) + combo_boost;
        hunter_light.radius = hunter.attacking ? 6.2f : 5.0f;
        scene.lights.push_back(hunter_light);
    }
    {
        // 2 & 3. Biome-colored atmospheric sconces flanking the arena
        const float flicker_a = 0.90f + 0.10f * std::sin(time_sec * 6.3f);
        const float flicker_b = 0.90f + 0.10f * std::cos(time_sec * 5.1f + 1.3f);
        const float accent_base = lerp(2.15f, 2.75f, phase.corruption_glow);

        rhi::PointLight25D left_sconce{};
        left_sconce.pos = {cam_target.x - 5.2f, 2.6f, 1.4f};
        left_sconce.color = vis.accent_light;
        left_sconce.intensity = accent_base * flicker_a;
        left_sconce.radius = 6.8f;
        scene.lights.push_back(left_sconce);

        rhi::PointLight25D right_sconce{};
        right_sconce.pos = {cam_target.x + 5.2f, 2.6f, 1.4f};
        right_sconce.color = vis.accent_light;
        right_sconce.intensity = accent_base * flicker_b;
        right_sconce.radius = 6.8f;
        scene.lights.push_back(right_sconce);
    }
    if (boss != nullptr) {
        const bool is_form2 = (boss->current_form >= 2u);
        const float pulse = 0.88f + 0.12f * std::sin(time_sec * (is_form2 ? 9.5f : 4.2f));
        rhi::PointLight25D boss_light{};
        boss_light.pos = {boss->pos.x, boss->pos.y + boss->half_extents.y * 0.45f, 1.65f};
        boss_light.color = is_form2
            ? lerp(boss->rim_tint, Vec3{1.0f, 0.12f, 0.22f}, 0.65f)
            : boss->rim_tint;
        boss_light.intensity = (is_form2 ? 4.4f : 2.8f) * pulse;
        boss_light.radius = is_form2 ? 8.2f : 6.4f;
        scene.lights.push_back(boss_light);
    }
    if (!hunter.ribbons.empty()) {
        const SlashRibbon& newest = hunter.ribbons.back();
        const float life_t = newest.max_life_sec > 1e-4f
            ? saturate(newest.life_sec / newest.max_life_sec)
            : 0.0f;
        if (life_t > 0.05f) {
            rhi::PointLight25D slash_light{};
            slash_light.pos = {
                newest.origin.x + newest.facing * (newest.radius * 0.55f),
                newest.origin.y + 0.2f,
                1.4f
            };
            slash_light.color = newest.color;
            slash_light.intensity = (newest.is_flurry ? 4.6f : 3.2f) * life_t;
            slash_light.radius = newest.is_flurry ? 6.5f : 5.2f;
            scene.lights.push_back(slash_light);
        }
    }

    // Arena Ground & 2.5D Platforms
    scene.platforms.reserve(session.platforms().size());
    for (const auto& plat : session.platforms()) {
        const float thickness = plat.max_y - plat.min_y;
        const bool is_one_way = (thickness < 0.75f && plat.min_y > 0.25f);
        rhi::PlatformDrawCmd pcmd{};
        pcmd.bounds = Aabb2D{plat.min_x, plat.min_y, plat.max_x, plat.max_y};
        pcmd.one_way = is_one_way;
        scene.platforms.push_back(pcmd);
    }

    // Background Gothic Architectural Pillars for 2.5D depth framing
    {
        art::Material25D pillar_mat = art::Material25D::gothic_stone_default();
        pillar_mat.albedo_tint = {
            clamp(vis.ground_tint.x * 2.2f + 0.35f, 0.25f, 1.15f),
            clamp(vis.ground_tint.y * 2.2f + 0.35f, 0.25f, 1.15f),
            clamp(vis.ground_tint.z * 2.2f + 0.35f, 0.25f, 1.15f),
            1.0f
        };
        pillar_mat.rim_color = vis.rim_color;
        pillar_mat.rim_intensity = vis.rim_intensity * 0.55f;
        pillar_mat.outline_color = vis.ink_outline_color;
        pillar_mat.outline_width = vis.ink_thickness * 0.75f;

        const float pillar_spacing = 7.5f;
        const float first_px = std::floor((cam_target.x - 12.0f) / pillar_spacing) * pillar_spacing;
        for (int i = 0; i < 4; ++i) {
            const float px = first_px + static_cast<float>(i) * pillar_spacing;
            rhi::SpriteDrawCmd psp{};
            psp.sprite = &cache.gothic_pillar;
            psp.material = pillar_mat;
            psp.world_pos = {px, 3.0f};
            psp.world_size = {2.1f, 6.2f};
            psp.z_layer = -0.35f;
            psp.alpha = 0.92f;
            scene.sprites.push_back(psp);
        }
    }

    // Agile Hunter — Native Articulated 3D Model (Alucard-style slim silver blade + flowing dark cape)
    art::EvaluatedPose hunter_pose{};
    if (!hunter_model_.clips.empty()) {
        if (hunter.attacking && hunter_model_.clips.size() > 1u) {
            const auto& table = DescentPhaseSession::combo_table();
            const std::size_t mv_idx = std::min<std::size_t>(hunter.active_move_idx, table.size() - 1u);
            const ComboStepSpec& step = table[mv_idx];
            const float total_ticks = static_cast<float>(
                std::max<std::uint32_t>(
                    static_cast<std::uint32_t>(step.startup_ticks) +
                    static_cast<std::uint32_t>(step.active_ticks) +
                    static_cast<std::uint32_t>(step.recovery_ticks),
                    1u));
            const float clip_dur = std::max(hunter_model_.clips[1u].duration, 0.1f);
            const float slash_t = clamp(static_cast<float>(hunter.move_tick) / total_ticks, 0.0f, 1.0f) * clip_dur;
            art::SkinnedAnimator::evaluate_clip(hunter_model_, 1u, slash_t, false, hunter_pose);
        } else {
            const float speed_factor = 1.0f + clamp(std::abs(hunter.vel.x) * 0.18f, 0.0f, 1.4f);
            art::SkinnedAnimator::evaluate_clip(hunter_model_, 0u, time_sec * speed_factor, true, hunter_pose);
        }
    } else {
        art::SkinnedAnimator::evaluate_bind_pose(hunter_model_, hunter_pose);
    }

    {
        rhi::SkinnedMeshDrawCmd hcmd{};
        hcmd.model = &hunter_model_;
        hcmd.bone_palette = hunter_pose.bone_palette;
        hcmd.material = art::Material25D::shadow_hunter_default();
        hcmd.material.albedo_tint = {0.96f, 0.97f, 1.04f, 1.0f};
        hcmd.material.metallic = 0.86f;
        hcmd.material.roughness = 0.22f;
        hcmd.material.rim_color = in_slowmo
            ? Vec3{0.48f, 0.84f, 1.0f}
            : lerp(vis.rim_color, Vec3{0.78f, 0.88f, 1.0f}, 0.45f);
        hcmd.material.rim_power = 2.6f;
        hcmd.material.rim_intensity = std::max(vis.rim_intensity, 1.65f);
        hcmd.material.emissive_color = in_slowmo ? Vec3{0.35f, 0.78f, 1.0f} : Vec3{1.0f, 0.24f, 0.22f};
        hcmd.material.emissive_intensity = hunter.attacking ? 2.8f : 1.9f;
        hcmd.material.outline_color = vis.ink_outline_color;
        hcmd.material.outline_width = vis.ink_thickness;
        hcmd.material.hit_flash = (hunter.dodge_ticks > 0u && in_slowmo) ? 0.35f : 0.0f;

        hcmd.world_pos = {hunter.pos.x, hunter.pos.y - hunter.half_extents.y};
        hcmd.world_scale = 1.12f;
        hcmd.yaw_degrees = hunter.attacking ? 28.0f : 18.0f;
        hcmd.pitch_degrees = -6.0f;
        hcmd.z_layer = 0.24f;
        hcmd.flip_x = (hunter.facing < 0.0f);
        scene.skinned_meshes.push_back(hcmd);
    }

    // Translucent Symphony-of-the-Night Afterimages
    for (const AfterimageGhost& ghost : hunter.afterimages) {
        const float life_ratio = ghost.max_life_sec > 1e-4f
            ? saturate(ghost.life_sec / ghost.max_life_sec)
            : 0.0f;
        const float eff_alpha = saturate(ghost.alpha * life_ratio);
        if (eff_alpha <= 0.02f) {
            continue;
        }
        rhi::SpriteDrawCmd gcmd{};
        gcmd.sprite = (ghost.combo_step > 0u) ? &cache.hunter_attack : &cache.hunter_idle;
        gcmd.world_pos = ghost.pos;
        gcmd.world_size = {1.65f, 2.25f};
        gcmd.z_layer = 0.19f;
        gcmd.flip_x = (ghost.facing < 0.0f);
        gcmd.alpha = eff_alpha;
        gcmd.is_ghost = true;
        gcmd.ghost_tint = in_slowmo
            ? lerp(ghost.tint, Vec3{0.42f, 0.76f, 1.0f}, 0.55f) * 1.35f
            : ghost.tint * 1.15f;
        scene.sprites.push_back(gcmd);
    }

    // Enemies & Monumental Bosses (including Form II Crimson Aura for Dracula/Lucifer)
    for (const DescentEnemy& enemy : session.enemies()) {
        if (!enemy.alive) {
            continue;
        }
        const bool is_telegraph = (enemy.telegraph_ticks > 0u);
        const bool is_heavy = enemy.is_boss || (enemy.half_extents.x >= 0.58f) || (enemy.max_hp >= 180.0f);
        const bool is_form2_boss = enemy.is_boss && (enemy.current_form >= 2u);

        art::Material25D emat = art::Material25D::shadow_hunter_default();
        emat.albedo_tint = {
            clamp(enemy.body_tint.x * 1.85f + 0.18f, 0.18f, 1.35f),
            clamp(enemy.body_tint.y * 1.85f + 0.18f, 0.18f, 1.35f),
            clamp(enemy.body_tint.z * 1.85f + 0.18f, 0.18f, 1.35f),
            1.0f
        };
        emat.metallic = is_heavy ? 0.62f : 0.35f;
        emat.roughness = is_heavy ? 0.38f : 0.52f;
        emat.rim_color = is_form2_boss
            ? lerp(enemy.rim_tint, Vec3{1.0f, 0.14f, 0.24f}, 0.65f)
            : enemy.rim_tint;
        emat.rim_power = is_form2_boss ? 2.1f : 2.8f;
        emat.rim_intensity = enemy.is_boss ? (is_form2_boss ? 2.65f : 2.0f) : 1.55f;
        emat.emissive_color = is_telegraph
            ? Vec3{1.0f, 0.28f, 0.18f}
            : (is_form2_boss ? Vec3{1.0f, 0.10f, 0.22f} : enemy.rim_tint);
        emat.emissive_intensity = is_telegraph
            ? 3.4f
            : (is_form2_boss ? 4.2f : (enemy.is_boss ? 2.5f : 1.6f));
        emat.outline_color = vis.ink_outline_color;
        emat.outline_width = enemy.is_boss ? (vis.ink_thickness * 1.25f) : vis.ink_thickness;

        const float flash_hit = enemy.flash_ticks > 0u
            ? saturate(static_cast<float>(enemy.flash_ticks) / 8.0f)
            : 0.0f;
        const float flash_xform = enemy.transform_flash_ticks > 0u
            ? saturate(static_cast<float>(enemy.transform_flash_ticks) / 24.0f)
            : 0.0f;
        emat.hit_flash = std::max(flash_hit, flash_xform);

        const float size_mult = enemy.is_boss ? (is_form2_boss ? 2.55f : 2.35f) : 2.15f;
        rhi::SpriteDrawCmd ecmd{};
        if (is_heavy) {
            ecmd.sprite = is_telegraph ? &cache.warden_telegraph : &cache.warden_idle;
        } else {
            ecmd.sprite = is_telegraph ? &cache.stalker_telegraph : &cache.stalker_idle;
        }
        ecmd.material = emat;
        ecmd.world_pos = enemy.pos;
        ecmd.world_size = {
            std::max(enemy.half_extents.x * size_mult, 1.25f),
            std::max(enemy.half_extents.y * size_mult, 1.85f)
        };
        ecmd.z_layer = enemy.is_boss ? 0.18f : 0.14f;
        ecmd.flip_x = (enemy.facing < 0.0f);
        ecmd.alpha = 1.0f;
        scene.sprites.push_back(ecmd);

        // Form II Crimson Abyssal Halo around Dracula / Lucifer
        if (is_form2_boss) {
            const float aura_pulse = 0.55f + 0.20f * std::sin(time_sec * 8.5f);
            rhi::SpriteDrawCmd halo{};
            halo.sprite = &cache.warden_telegraph;
            halo.world_pos = enemy.pos;
            halo.world_size = {ecmd.world_size.x * 1.26f, ecmd.world_size.y * 1.22f};
            halo.z_layer = 0.16f;
            halo.flip_x = ecmd.flip_x;
            halo.alpha = aura_pulse;
            halo.is_ghost = true;
            halo.ghost_tint = {2.1f, 0.18f, 0.30f};
            scene.sprites.push_back(halo);

            // Orbiting crimson embers
            for (int k = 0; k < 6; ++k) {
                const float angle = time_sec * 3.4f + static_cast<float>(k) * (kPi / 3.0f);
                const float next_angle = angle - 0.28f;
                const float rx = ecmd.world_size.x * 0.58f;
                const float ry = ecmd.world_size.y * 0.46f;
                rhi::SparkDrawCmd sp{};
                sp.world_pos = {enemy.pos.x + std::cos(angle) * rx, enemy.pos.y + std::sin(angle) * ry};
                sp.prev_world_pos = {
                    enemy.pos.x + std::cos(next_angle) * rx,
                    enemy.pos.y + std::sin(next_angle) * ry
                };
                sp.hdr_color = {3.2f, 0.32f, 0.42f};
                sp.radius = 0.065f;
                sp.alpha = 0.92f;
                scene.sparks.push_back(sp);
            }
        }
    }

    // HDR Luminous Slash Ribbons (7-hit ground combo + Thousand-Edge Flurry)
    for (const SlashRibbon& rib : hunter.ribbons) {
        const float max_life = std::max(rib.max_life_sec, 1e-4f);
        const float life_ratio = saturate(rib.life_sec / max_life);
        if (life_ratio <= 0.02f) {
            continue;
        }

        constexpr int kArcSegments = 7;
        const float half_arc = std::max(rib.arc_rad * 0.5f, 0.25f);
        const float inner_r = std::max(rib.radius - std::max(rib.thickness * 3.6f, 0.55f), 0.25f);
        const float outer_r = std::max(rib.radius, inner_r + 0.35f);
        const float base_age = (1.0f - life_ratio) * max_life;

        for (int s = 0; s <= kArcSegments; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(kArcSegments);
            const float local_ang = lerp(-half_arc, half_arc, u);
            const float dir_x = std::cos(local_ang) * rib.facing;
            const float dir_y = std::sin(local_ang);

            art::SlashRibbonPoint pt{};
            pt.base = {rib.origin.x + dir_x * inner_r, rib.origin.y + dir_y * inner_r};
            pt.tip = {rib.origin.x + dir_x * outer_r, rib.origin.y + dir_y * outer_r};
            pt.lifetime = max_life;
            // Taper tail slightly older than cutting leading edge
            pt.age = clamp(base_age + (1.0f - u) * max_life * 0.32f, 0.0f, max_life);
            scene.slash_points.push_back(pt);

            if (s > 0 && (rib.is_flurry || (s % 2 == 0))) {
                const float prev_u = static_cast<float>(s - 1) / static_cast<float>(kArcSegments);
                const float prev_ang = lerp(-half_arc, half_arc, prev_u);
                const Vec2 prev_tip{
                    rib.origin.x + std::cos(prev_ang) * rib.facing * outer_r,
                    rib.origin.y + std::sin(prev_ang) * outer_r
                };
                rhi::SparkDrawCmd sp{};
                sp.world_pos = pt.tip;
                sp.prev_world_pos = prev_tip;
                sp.hdr_color = rib.color * (rib.is_flurry ? 4.2f : 2.9f);
                sp.radius = rib.is_flurry ? 0.062f : 0.048f;
                sp.alpha = life_ratio;
                scene.sparks.push_back(sp);
            }
        }
    }

    // Subtle Biome Ambient Particles (forest fireflies, desert dust, lava embers, abyssal sparks)
    for (int i = 0; i < 10; ++i) {
        const float seed = static_cast<float>(i) * 2.17f + static_cast<float>(phase.phase_number) * 0.37f;
        const float drift_x = std::fmod(seed * 3.1f + time_sec * (0.45f + 0.08f * static_cast<float>(i % 3)), 16.0f) - 8.0f;
        const float drift_y = 0.6f + std::fmod(seed * 1.9f + time_sec * 0.35f, 6.2f);
        rhi::SparkDrawCmd mote{};
        mote.world_pos = {cam_target.x + drift_x, drift_y};
        mote.prev_world_pos = {cam_target.x + drift_x - 0.12f, drift_y - 0.08f};
        mote.hdr_color = vis.ambient_particle_color * (1.8f + 0.8f * phase.corruption_glow);
        mote.radius = 0.032f;
        mote.alpha = 0.55f;
        scene.sparks.push_back(mote);
    }

    // Execute real 2.5D Render Graph (Vulkan 1.3 or SoftwareRef)
    backend_->render_frame(scene);

    const std::span<const std::uint8_t> fb = backend_->framebuffer_rgb8();
    const std::size_t expected_bytes =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u;
    out_rgb8.resize(expected_bytes);
    if (fb.size() >= expected_bytes) {
        std::copy_n(fb.data(), expected_bytes, out_rgb8.data());
    } else {
        std::fill(out_rgb8.begin(), out_rgb8.end(), std::uint8_t{0u});
    }

    apply_dark_cartoon_ink_and_hud(session, width, height, out_rgb8);
}

void DarkCartoonRenderer::apply_dark_cartoon_ink_and_hud(
    const DescentPhaseSession& session,
    std::uint32_t width,
    std::uint32_t height,
    std::vector<std::uint8_t>& rgb8) const {
    if (width == 0u || height == 0u) {
        return;
    }
    const std::size_t pixel_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (rgb8.size() < pixel_count * 3u) {
        return;
    }

    const PhaseSpec& phase = session.phase();
    const BiomeVisualProfile& vis = session.lighting();
    const HunterState& hunter = session.hunter();
    const DescentEnemy* boss = session.active_boss();

    // -------------------------------------------------------------------------
    // 1. Dark-Cartoon Biome Grade + 4-Band Cel Quantization + Sobel Ink Contour
    // -------------------------------------------------------------------------
    const std::vector<std::uint8_t> src_rgb = rgb8;
    std::vector<float> luma(pixel_count, 0.0f);

    for (std::size_t i = 0u; i < pixel_count; ++i) {
        const float r = static_cast<float>(src_rgb[i * 3u + 0u]) * (1.0f / 255.0f);
        const float g = static_cast<float>(src_rgb[i * 3u + 1u]) * (1.0f / 255.0f);
        const float b = static_cast<float>(src_rgb[i * 3u + 2u]) * (1.0f / 255.0f);
        luma[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }

    const float dark_t = saturate(phase.darkness_intensity);
    const float cel_blend = clamp(vis.cel_band_sharpness * 0.55f, 0.20f, 0.72f);
    const float ink_gain = clamp(vis.ink_thickness * 0.95f, 0.9f, 3.2f);
    const float slowmo_strength = hunter.slowmo_ticks > 0u
        ? saturate(static_cast<float>(hunter.slowmo_ticks) / 36.0f)
        : 0.0f;

    const float inv_w = 1.0f / static_cast<float>(width);
    const float inv_h = 1.0f / static_cast<float>(height);
    const std::size_t w_sz = static_cast<std::size_t>(width);

    for (std::uint32_t py = 0u; py < height; ++py) {
        const float v = (static_cast<float>(py) + 0.5f) * inv_h;
        const float ny = v * 2.0f - 1.0f;
        const Vec3 sky_grad = lerp(vis.sky_top, vis.sky_horizon, saturate(v * 1.15f));
        const float ground_mist = smoothstep(0.55f, 1.0f, v) * clamp(vis.fog_density * 0.42f, 0.0f, 0.35f);
        const std::size_t row = static_cast<std::size_t>(py) * w_sz;

        for (std::uint32_t px = 0u; px < width; ++px) {
            const float u = (static_cast<float>(px) + 0.5f) * inv_w;
            const float nx = u * 2.0f - 1.0f;
            const std::size_t idx = row + static_cast<std::size_t>(px);

            Vec3 col{
                static_cast<float>(src_rgb[idx * 3u + 0u]) * (1.0f / 255.0f),
                static_cast<float>(src_rgb[idx * 3u + 1u]) * (1.0f / 255.0f),
                static_cast<float>(src_rgb[idx * 3u + 2u]) * (1.0f / 255.0f)
            };
            const float lum = luma[idx];

            // Biome atmospheric palette shift & progressive descent darkening (Phase 1 -> 151)
            const float dark_bg_mask = 1.0f - smoothstep(0.14f, 0.48f, lum);
            col = lerp(col, col * 0.55f + sky_grad * 0.95f, dark_bg_mask * 0.48f);
            col = lerp(col, vis.fog_color, ground_mist * (0.45f + 0.55f * dark_bg_mask));
            col *= lerp(1.04f, 0.80f, dark_t * (1.0f - smoothstep(0.55f, 0.92f, lum)));

            // 4-step soft cel-shading quantization (preserves HDR blade/rim luminance > 0.78)
            const float cur_lum = 0.2126f * col.x + 0.7152f * col.y + 0.0722f * col.z;
            if (cur_lum > 1e-4f && cur_lum < 0.80f) {
                constexpr float kSteps = 4.0f;
                const float scaled = cur_lum * kSteps;
                const float band = std::floor(scaled);
                const float frac = scaled - band;
                // Crisp comic step with subtle anti-aliased transition
                const float stepped = (band + smoothstep(0.35f, 0.65f, frac)) / kSteps;
                const float preserve_hdr = 1.0f - smoothstep(0.62f, 0.80f, cur_lum);
                const float target_lum = lerp(cur_lum, stepped, cel_blend * preserve_hdr);
                const float ratio = clamp(target_lum / cur_lum, 0.35f, 1.45f);
                col *= ratio;
            }

            // Sobel edge detection -> gothic black ink silhouette contour
            if (px > 0u && px + 1u < width && py > 0u && py + 1u < height) {
                const float tl = luma[idx - w_sz - 1u];
                const float tc = luma[idx - w_sz];
                const float tr = luma[idx - w_sz + 1u];
                const float ml = luma[idx - 1u];
                const float mr = luma[idx + 1u];
                const float bl = luma[idx + w_sz - 1u];
                const float bc = luma[idx + w_sz];
                const float br = luma[idx + w_sz + 1u];

                const float gx = -tl - 2.0f * ml - bl + tr + 2.0f * mr + br;
                const float gy = -tl - 2.0f * tc - tr + bl + 2.0f * bc + br;
                const float sobel = std::sqrt(gx * gx + gy * gy);

                // Chromatic discontinuity strengthens outlines on colored anime/comic edges
                const float dr = std::abs(
                    static_cast<float>(src_rgb[(idx + 1u) * 3u + 0u]) -
                    static_cast<float>(src_rgb[(idx - 1u) * 3u + 0u])) * (1.0f / 255.0f);
                const float dg = std::abs(
                    static_cast<float>(src_rgb[(idx + 1u) * 3u + 1u]) -
                    static_cast<float>(src_rgb[(idx - 1u) * 3u + 1u])) * (1.0f / 255.0f);
                const float db = std::abs(
                    static_cast<float>(src_rgb[(idx + 1u) * 3u + 2u]) -
                    static_cast<float>(src_rgb[(idx - 1u) * 3u + 2u])) * (1.0f / 255.0f);
                const float chroma_edge = std::max({dr, dg, db});

                const float edge_metric = (sobel * 0.72f + chroma_edge * 0.55f) * ink_gain;
                // Keep ultra-bright HDR slash/rim cores crisp without blackening their centers
                const float bright_guard = 1.0f - smoothstep(0.84f, 0.96f, lum);
                const float ink_mask = smoothstep(0.34f, 0.76f, edge_metric) * bright_guard;
                col = lerp(col, vis.ink_outline_color, ink_mask * 0.88f);
            }

            // Dramatic blue-crimson vignette during Shadow-Time Perfect Dodge (slowmo_ticks > 0)
            if (slowmo_strength > 0.001f) {
                const float r2 = nx * nx * 0.85f + ny * ny;
                const float edge_v = smoothstep(0.32f, 1.32f, r2) * slowmo_strength;
                const Vec3 shadow_tint = lerp(
                    Vec3{0.16f, 0.28f, 0.78f},
                    Vec3{0.76f, 0.08f, 0.24f},
                    smoothstep(0.55f, 1.25f, r2));
                col = lerp(col, col * 0.45f + shadow_tint * 0.65f, clamp(edge_v * 0.78f, 0.0f, 0.82f));
            }

            rgb8[idx * 3u + 0u] = float_to_u8(col.x);
            rgb8[idx * 3u + 1u] = float_to_u8(col.y);
            rgb8[idx * 3u + 2u] = float_to_u8(col.z);
        }
    }

    // -------------------------------------------------------------------------
    // 2. Crisp Dark-Gothic Game HUD Overlay
    // -------------------------------------------------------------------------
    const Rgb8Canvas canvas{
        std::span<std::uint8_t>(rgb8.data(), pixel_count * 3u),
        static_cast<std::int32_t>(width),
        static_cast<std::int32_t>(height)
    };
    const std::int32_t scale = (height >= 960u) ? 3 : ((height >= 520u) ? 2 : 1);
    const std::int32_t margin = 10 * scale;
    const std::int32_t pad = 6 * scale;

    // 2A. Top-Left: Hunter HP + Foco Sombrio Panel
    {
        const std::int32_t max_avail_w = std::max(16 * scale, canvas.width - 2 * margin - 2 * pad);
        const std::int32_t bar_w = std::min(std::clamp(canvas.width / 4, 120 * scale, 236 * scale), max_avail_w);
        const std::int32_t hp_bar_h = 10 * scale;
        const std::int32_t focus_bar_h = 7 * scale;
        const std::int32_t panel_w = bar_w + pad * 2;
        const std::int32_t panel_h = pad * 2 + 9 * scale + hp_bar_h + 11 * scale + focus_bar_h + 2 * scale;

        canvas.draw_gothic_panel(
            margin,
            margin,
            panel_w,
            panel_h,
            scale,
            {10, 9, 18, 206},
            {134, 138, 172, 235},
            {212, 168, 86, 245});

        const float max_hp = std::max(hunter.max_hp, 1.0f);
        const float cur_hp = clamp(hunter.hp, 0.0f, max_hp);
        const float hp_ratio = clamp(cur_hp / max_hp, 0.0f, 1.0f);

        std::array<char, 48> hp_buf{};
        const int hp_len = std::snprintf(
            hp_buf.data(),
            hp_buf.size(),
            "HP %d/%d",
            static_cast<int>(std::lround(cur_hp)),
            static_cast<int>(std::lround(max_hp)));
        draw_text(
            canvas,
            margin + pad,
            margin + pad,
            bounded_snprintf_view(hp_buf.data(), hp_buf.size(), hp_len),
            scale,
            {242, 240, 248, 255});

        const std::int32_t bx = margin + pad;
        const std::int32_t hp_by = margin + pad + 9 * scale;
        draw_progress_bar(
            canvas,
            bx,
            hp_by,
            bar_w,
            hp_bar_h,
            scale,
            hp_ratio,
            {24, 10, 16, 240},
            {96, 74, 96, 240},
            {154, 16, 36, 255},
            {238, 46, 66, 255},
            {255, 224, 212, 235});

        // Foco Sombrio bar
        const float max_focus = std::max(hunter.max_focus, 1.0f);
        const float cur_focus = clamp(hunter.focus, 0.0f, max_focus);
        const float focus_ratio = clamp(cur_focus / max_focus, 0.0f, 1.0f);

        const std::int32_t focus_label_y = hp_by + hp_bar_h + 3 * scale;
        std::array<char, 48> focus_buf{};
        const int focus_len = std::snprintf(
            focus_buf.data(),
            focus_buf.size(),
            "FOCO %d/%d",
            static_cast<int>(std::lround(cur_focus)),
            static_cast<int>(std::lround(max_focus)));
        draw_text(
            canvas,
            bx,
            focus_label_y,
            bounded_snprintf_view(focus_buf.data(), focus_buf.size(), focus_len),
            scale,
            {178, 212, 255, 255});

        const std::int32_t focus_by = focus_label_y + 8 * scale;
        draw_progress_bar(
            canvas,
            bx,
            focus_by,
            bar_w,
            focus_bar_h,
            scale,
            focus_ratio,
            {12, 14, 30, 240},
            {78, 92, 148, 240},
            {52, 42, 168, 255},
            {126, 178, 255, 255},
            {220, 244, 255, 235});

        if (hunter.slowmo_ticks > 0u) {
            const std::string_view badge = "SHADOW TIME";
            const std::int32_t bw = measure_text_width(badge, scale) + 10 * scale;
            const std::int32_t bh = 13 * scale;
            const std::int32_t by = margin + panel_h + 5 * scale;
            canvas.draw_gothic_panel(
                margin,
                by,
                bw,
                bh,
                scale,
                {16, 20, 52, 220},
                {96, 184, 255, 245},
                {248, 86, 118, 255});
            draw_text(canvas, margin + 5 * scale, by + 3 * scale, badge, scale, {186, 236, 255, 255});
        }
    }

    // 2B. Top-Center: Phase Indicator ("FASE X/151") + Biome Name
    {
        std::array<char, 64> phase_buf{};
        const int plen = std::snprintf(
            phase_buf.data(),
            phase_buf.size(),
            "FASE %u/%u",
            phase.phase_number,
            kTotalPhases);
        const std::string_view phase_label = bounded_snprintf_view(phase_buf.data(), phase_buf.size(), plen);
        const std::string_view biome_label = !phase.biome_name.empty() ? phase.biome_name : vis.name;

        const std::int32_t w_line1 = measure_text_width(phase_label, scale);
        const std::int32_t w_line2 = measure_text_width(biome_label, scale);
        const std::int32_t max_box_w = std::max(32 * scale, canvas.width - 2 * margin);
        const std::int32_t box_w = std::min(std::max(w_line1, w_line2) + 14 * scale, max_box_w);
        const std::int32_t box_h = biome_label.empty() ? (15 * scale) : (25 * scale);
        const std::int32_t box_x = (canvas.width - box_w) / 2;

        const ColorRgba rim_accent = vec3_to_rgba(
            lerp(vis.rim_color, Vec3{0.92f, 0.72f, 0.34f}, 0.35f),
            240u);
        canvas.draw_gothic_panel(
            box_x,
            margin,
            box_w,
            box_h,
            scale,
            {10, 10, 20, 202},
            rim_accent,
            {232, 188, 92, 245});

        draw_text(
            canvas,
            box_x + (box_w - w_line1) / 2,
            margin + 4 * scale,
            phase_label,
            scale,
            {248, 232, 186, 255});
        if (!biome_label.empty()) {
            draw_text(
                canvas,
                box_x + (box_w - w_line2) / 2,
                margin + 14 * scale,
                biome_label,
                scale,
                {196, 214, 244, 255});
        }
    }

    // 2C. Top-Right: Giant Combo Counter ("XXX HITS" + Rank D..ABYSSAL) when hit_counter > 0
    if (hunter.hit_counter > 0u) {
        const std::int32_t hits_scale = scale * 2;
        std::array<char, 48> hits_buf{};
        const int hlen = std::snprintf(
            hits_buf.data(),
            hits_buf.size(),
            "%u HITS",
            hunter.hit_counter);
        const std::string_view hits_label = bounded_snprintf_view(hits_buf.data(), hits_buf.size(), hlen);

        const ComboRank eff_rank = (hunter.rank != ComboRank::None)
            ? hunter.rank
            : DescentPhaseSession::rank_for_hits(hunter.hit_counter);
        const std::string_view rank_str = DescentPhaseSession::rank_label(eff_rank);

        std::array<char, 48> rank_buf{};
        const int rlen = std::snprintf(
            rank_buf.data(),
            rank_buf.size(),
            "RANK %.*s",
            static_cast<int>(std::min<std::size_t>(rank_str.size(), 24u)),
            rank_str.data());
        const std::string_view rank_label = bounded_snprintf_view(rank_buf.data(), rank_buf.size(), rlen);

        const ColorRgba rank_col = combo_rank_color(eff_rank);
        const std::int32_t hits_w = measure_text_width(hits_label, hits_scale);
        const std::int32_t rank_w = measure_text_width(rank_label, scale);
        const std::int32_t box_w = std::max(hits_w, rank_w) + 14 * scale;
        const std::int32_t box_h = 7 * hits_scale + 7 * scale + 13 * scale;
        const std::int32_t box_x = std::max(margin, canvas.width - margin - box_w);

        canvas.draw_gothic_panel(
            box_x,
            margin,
            box_w,
            box_h,
            scale,
            {20, 10, 18, 218},
            rank_col,
            {255, 224, 132, 255});

        draw_text(
            canvas,
            box_x + (box_w - hits_w) / 2,
            margin + 4 * scale,
            hits_label,
            hits_scale,
            {255, 236, 174, 255});
        draw_text(
            canvas,
            box_x + (box_w - rank_w) / 2,
            margin + 4 * scale + 7 * hits_scale + 4 * scale,
            rank_label,
            scale,
            rank_col);
    }

    // 2D. Bottom-Center: Monumental Boss Bar (with "FORMA I" / "FORMA II" for 2-form bosses)
    if (boss != nullptr) {
        const std::int32_t margin_bottom = 12 * scale;
        const std::int32_t max_avail_w = std::max(16 * scale, canvas.width - 2 * pad - 8 * scale);
        const std::int32_t bar_w = std::min(
            std::clamp((canvas.width * 58) / 100, 180 * scale, 600 * scale),
            max_avail_w);
        const std::int32_t bar_h = 11 * scale;
        const std::int32_t panel_w = bar_w + pad * 2;
        const std::int32_t panel_h = pad * 2 + 10 * scale + bar_h + 2 * scale;
        const std::int32_t panel_x = (canvas.width - panel_w) / 2;
        const std::int32_t panel_y = std::max(margin, canvas.height - margin_bottom - panel_h);

        const bool is_form2 = (boss->current_form >= 2u);
        canvas.draw_gothic_panel(
            panel_x,
            panel_y,
            panel_w,
            panel_h,
            scale,
            is_form2 ? ColorRgba{22, 6, 14, 224} : ColorRgba{14, 9, 18, 216},
            is_form2 ? ColorRgba{244, 62, 86, 250} : ColorRgba{212, 166, 76, 245},
            is_form2 ? ColorRgba{255, 134, 152, 255} : ColorRgba{252, 214, 118, 255});

        std::array<char, 96> boss_buf{};
        const std::string_view bname = boss->name.empty() ? std::string_view("CHEFAO") : boss->name;
        int blen = 0;
        if (boss->max_forms > 1u) {
            const std::string_view form_label = is_form2 ? std::string_view("FORMA II") : std::string_view("FORMA I");
            blen = std::snprintf(
                boss_buf.data(),
                boss_buf.size(),
                "%.*s - %.*s",
                static_cast<int>(std::min<std::size_t>(bname.size(), 64u)),
                bname.data(),
                static_cast<int>(form_label.size()),
                form_label.data());
        } else {
            blen = std::snprintf(
                boss_buf.data(),
                boss_buf.size(),
                "%.*s",
                static_cast<int>(std::min<std::size_t>(bname.size(), 80u)),
                bname.data());
        }
        const std::string_view title = bounded_snprintf_view(boss_buf.data(), boss_buf.size(), blen);
        const std::int32_t title_w = measure_text_width(title, scale);
        draw_text(
            canvas,
            panel_x + (panel_w - title_w) / 2,
            panel_y + pad,
            title,
            scale,
            is_form2 ? ColorRgba{255, 198, 206, 255} : ColorRgba{250, 226, 168, 255});

        const float bmax = std::max(boss->max_hp, 1.0f);
        const float bratio = clamp(boss->hp / bmax, 0.0f, 1.0f);
        const std::int32_t bx = panel_x + pad;
        const std::int32_t by = panel_y + pad + 10 * scale;
        draw_progress_bar(
            canvas,
            bx,
            by,
            bar_w,
            bar_h,
            scale,
            bratio,
            {26, 8, 14, 242},
            is_form2 ? ColorRgba{228, 56, 84, 248} : ColorRgba{198, 154, 70, 245},
            is_form2 ? ColorRgba{156, 10, 48, 255} : ColorRgba{158, 18, 30, 255},
            is_form2 ? ColorRgba{255, 58, 128, 255} : ColorRgba{242, 132, 40, 255},
            {255, 242, 208, 240});

        // Center 50% threshold notch
        const std::int32_t inner_h = std::max(0, bar_h - 2 * scale);
        canvas.fill_rect(bx + bar_w / 2, by + scale, scale, inner_h, {18, 8, 14, 165});
    }
}

bool DarkCartoonRenderer::save_ppm(
    const std::string& path,
    std::uint32_t width,
    std::uint32_t height,
    const std::vector<std::uint8_t>& rgb8) const {
    if (path.empty() || width == 0u || height == 0u) {
        return false;
    }
    const std::size_t required =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u;
    if (rgb8.size() < required) {
        return false;
    }

    const std::filesystem::path file_path(path);
    if (file_path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(file_path.parent_path(), ec);
    }

    std::ofstream out(file_path, std::ios::binary | std::ios::trunc);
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

} // namespace umbra::descent
