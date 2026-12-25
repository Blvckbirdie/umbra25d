#pragma once

#include "umbra/art/Flipbook.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::ui {

enum class FontId : std::uint8_t {
    TitleGothic = 0u, // Grenze Gotisch (OFL-1.1)
    BodyUi = 1u       // Alegreya Sans (OFL-1.1, tabular digits)
};

enum class TextAlign : std::uint8_t {
    Left = 0u,
    Center = 1u,
    Right = 2u
};

struct GlyphMetrics {
    char32_t codepoint = 0u;
    std::uint32_t x = 0u;
    std::uint32_t y = 0u;
    std::uint32_t w = 0u;
    std::uint32_t h = 0u;
    float advance = 0.0f;
    float bearing_x = 0.0f;
    float bearing_y = 0.0f;
    art::UvRect uv{};
};

struct TextStyle {
    FontId font = FontId::BodyUi;
    float size_px = 24.0f; // >= 20 px recommended in 1080p logical base
    math::Vec4 color{0.96f, 0.94f, 0.92f, 1.0f};
    math::Vec4 outline_color{0.03f, 0.02f, 0.04f, 0.95f};
    float outline_px = 1.5f;
    float line_spacing = 1.28f;
};

struct Utf8DecodeResult {
    char32_t codepoint = 0xFFFDu;
    bool valid = true;
};

/// Decodes one UTF-8 codepoint. Invalid sequences return U+FFFD with valid=false (never crashes/throws).
[[nodiscard]] Utf8DecodeResult decode_utf8_next(std::string_view utf8, std::size_t& idx) noexcept;

class FontAtlas {
public:
    FontAtlas() = default;

    [[nodiscard]] std::expected<void, std::string> load_from_files(
        const std::string& png_path,
        const std::string& json_path);

    [[nodiscard]] std::expected<void, std::string> load_from_memory(
        art::FlipbookAtlas atlas,
        std::string_view metrics_json);

    [[nodiscard]] bool valid() const noexcept { return atlas_.valid() && !glyphs_.empty(); }
    [[nodiscard]] const art::FlipbookAtlas& atlas() const noexcept { return atlas_; }
    [[nodiscard]] std::string_view font_id() const noexcept { return font_id_; }
    [[nodiscard]] std::string_view family() const noexcept { return family_; }
    [[nodiscard]] float pixel_size() const noexcept { return pixel_size_; }
    [[nodiscard]] float line_height() const noexcept { return line_height_; }
    [[nodiscard]] float ascent() const noexcept { return ascent_; }
    [[nodiscard]] float descent() const noexcept { return descent_; }
    [[nodiscard]] bool tabular_digits() const noexcept { return tabular_digits_; }
    [[nodiscard]] std::uint32_t invalid_utf8_count() const noexcept { return invalid_utf8_count_; }
    void reset_invalid_utf8_count() const noexcept { invalid_utf8_count_ = 0u; }

    [[nodiscard]] const GlyphMetrics* find_glyph(char32_t cp) const noexcept;
    [[nodiscard]] const GlyphMetrics* find_glyph_or_replacement(char32_t cp) const noexcept;

    [[nodiscard]] std::vector<std::string> wrap_lines(
        std::string_view utf8,
        float size_px,
        float max_width_px) const;

    [[nodiscard]] math::Vec2 measure_text(
        std::string_view utf8,
        float size_px,
        float max_width_px = 0.0f,
        float line_spacing = 1.28f) const;

    /// Emits textured 6-vertex quads directly into RenderScene25D::sprites (same Flipbook/vk_sprite25d path!).
    /// Logical coordinates use 1920x1080 top-left origin mapped to world camera coordinates.
    void emit_text_quads(
        rhi::RenderScene25D& scene,
        std::string_view utf8,
        math::Vec2 logical_pos,
        float logical_w,
        float logical_h,
        TextAlign align,
        const TextStyle& style,
        float max_width_px = 0.0f,
        float z_layer = 9.0f) const;

private:
    art::FlipbookAtlas atlas_{};
    std::string font_id_{};
    std::string family_{};
    float pixel_size_ = 32.0f;
    float line_height_ = 38.0f;
    float ascent_ = 28.0f;
    float descent_ = 10.0f;
    bool tabular_digits_ = false;
    std::vector<GlyphMetrics> glyphs_{}; // sorted by codepoint
    mutable std::uint32_t invalid_utf8_count_ = 0u;
};

} // namespace umbra::ui
