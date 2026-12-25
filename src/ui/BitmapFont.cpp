#include "umbra/ui/BitmapFont.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace umbra::ui {
namespace {

[[nodiscard]] bool is_json_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

[[nodiscard]] bool parse_json_number_strict(std::string_view sv, double& out) noexcept {
    if (sv.empty()) {
        return false;
    }
    std::size_t i = 0u;
    bool neg = false;
    if (sv[i] == '-') {
        neg = true;
        ++i;
    }
    if (i >= sv.size() || sv[i] < '0' || sv[i] > '9') {
        return false;
    }
    double val = 0.0;
    while (i < sv.size() && sv[i] >= '0' && sv[i] <= '9') {
        val = val * 10.0 + static_cast<double>(sv[i] - '0');
        ++i;
    }
    if (i < sv.size() && sv[i] == '.') {
        ++i;
        if (i >= sv.size() || sv[i] < '0' || sv[i] > '9') {
            return false;
        }
        double frac = 0.1;
        while (i < sv.size() && sv[i] >= '0' && sv[i] <= '9') {
            val += static_cast<double>(sv[i] - '0') * frac;
            frac *= 0.1;
            ++i;
        }
    }
    if (i < sv.size() && (sv[i] == 'e' || sv[i] == 'E')) {
        ++i;
        bool exp_neg = false;
        if (i < sv.size() && (sv[i] == '+' || sv[i] == '-')) {
            exp_neg = (sv[i] == '-');
            ++i;
        }
        if (i >= sv.size() || sv[i] < '0' || sv[i] > '9') {
            return false;
        }
        int exp_val = 0;
        while (i < sv.size() && sv[i] >= '0' && sv[i] <= '9') {
            if (exp_val < 1000) {
                exp_val = exp_val * 10 + static_cast<int>(sv[i] - '0');
            }
            ++i;
        }
        val *= std::pow(10.0, static_cast<double>(exp_neg ? -exp_val : exp_val));
    }
    if (i != sv.size() || !std::isfinite(val)) {
        return false;
    }
    out = neg ? -val : val;
    return true;
}

void append_utf8_cp(std::string& dst, char32_t cp) {
    if (cp <= 0x7Fu) {
        dst.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        dst.push_back(static_cast<char>(0xC0u | ((cp >> 6u) & 0x1Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        dst.push_back(static_cast<char>(0xE0u | ((cp >> 12u) & 0x0Fu)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        dst.push_back(static_cast<char>(0xF0u | ((cp >> 18u) & 0x07u)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        append_utf8_cp(dst, 0xFFFDu);
    }
}

struct JsonCursor {
    std::string_view src{};
    std::size_t pos = 0u;
    std::string err{};

    void skip_ws() noexcept {
        while (pos < src.size() && is_json_ws(src[pos])) {
            ++pos;
        }
    }

    [[nodiscard]] bool consume(char expected) {
        skip_ws();
        if (pos >= src.size() || src[pos] != expected) {
            err = std::string("Expected '") + expected + "' at byte " + std::to_string(pos);
            return false;
        }
        ++pos;
        return true;
    }

    [[nodiscard]] bool peek(char expected) noexcept {
        skip_ws();
        return pos < src.size() && src[pos] == expected;
    }

    [[nodiscard]] bool parse_hex4(std::uint32_t& out) {
        if (pos + 4u > src.size()) {
            err = "Truncated \\u escape in JSON string";
            return false;
        }
        std::uint32_t val = 0u;
        for (std::size_t k = 0u; k < 4u; ++k) {
            const char c = src[pos++];
            val <<= 4u;
            if (c >= '0' && c <= '9') {
                val |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val |= static_cast<std::uint32_t>(10 + (c - 'a'));
            } else if (c >= 'A' && c <= 'F') {
                val |= static_cast<std::uint32_t>(10 + (c - 'A'));
            } else {
                err = "Invalid hex digit in \\u escape";
                return false;
            }
        }
        out = val;
        return true;
    }

    [[nodiscard]] bool parse_string(std::string& out) {
        if (!consume('"')) {
            return false;
        }
        out.clear();
        while (pos < src.size()) {
            const char c = src[pos++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos >= src.size()) {
                    err = "Unterminated escape in JSON string";
                    return false;
                }
                const char esc = src[pos++];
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
                        std::uint32_t code = 0u;
                        if (!parse_hex4(code)) {
                            return false;
                        }
                        append_utf8_cp(out, static_cast<char32_t>(code));
                        break;
                    }
                    default:
                        err = "Unknown JSON escape sequence";
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "Unterminated JSON string";
        return false;
    }

    [[nodiscard]] bool parse_number(double& out) {
        skip_ws();
        const std::size_t start = pos;
        if (pos < src.size() && src[pos] == '-') {
            ++pos;
        }
        while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
            ++pos;
        }
        if (pos < src.size() && src[pos] == '.') {
            ++pos;
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
                ++pos;
            }
        }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            ++pos;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) {
                ++pos;
            }
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
                ++pos;
            }
        }
        const std::string_view token = src.substr(start, pos - start);
        if (!parse_json_number_strict(token, out)) {
            err = "Invalid JSON number at byte " + std::to_string(start);
            return false;
        }
        return true;
    }

    [[nodiscard]] bool parse_bool(bool& out) {
        skip_ws();
        if (src.substr(pos).starts_with("true")) {
            pos += 4u;
            out = true;
            return true;
        }
        if (src.substr(pos).starts_with("false")) {
            pos += 5u;
            out = false;
            return true;
        }
        err = "Expected boolean at byte " + std::to_string(pos);
        return false;
    }

    [[nodiscard]] bool skip_value(int depth = 0) {
        if (depth > 32) {
            err = "JSON nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos >= src.size()) {
            err = "Unexpected EOF in JSON";
            return false;
        }
        const char c = src[pos];
        if (c == '"') {
            std::string dummy;
            return parse_string(dummy);
        }
        if (c == '{') {
            ++pos;
            if (peek('}')) {
                ++pos;
                return true;
            }
            while (true) {
                std::string k;
                if (!parse_string(k) || !consume(':') || !skip_value(depth + 1)) {
                    return false;
                }
                if (peek(',')) {
                    ++pos;
                    continue;
                }
                return consume('}');
            }
        }
        if (c == '[') {
            ++pos;
            if (peek(']')) {
                ++pos;
                return true;
            }
            while (true) {
                if (!skip_value(depth + 1)) {
                    return false;
                }
                if (peek(',')) {
                    ++pos;
                    continue;
                }
                return consume(']');
            }
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return parse_bool(b);
        }
        if (c == 'n') {
            if (src.substr(pos).starts_with("null")) {
                pos += 4u;
                return true;
            }
            err = "Invalid literal in JSON";
            return false;
        }
        double num = 0.0;
        return parse_number(num);
    }
};

[[nodiscard]] bool parse_glyph_object(JsonCursor& cur, GlyphMetrics& out) {
    if (!cur.consume('{')) {
        return false;
    }
    out = GlyphMetrics{};
    if (cur.peek('}')) {
        ++cur.pos;
        return true;
    }
    while (true) {
        std::string key;
        if (!cur.parse_string(key) || !cur.consume(':')) {
            return false;
        }
        double num = 0.0;
        if (key == "codepoint") {
            if (!cur.parse_number(num) || num < 0.0 || num > 0x10FFFF) {
                cur.err = "Invalid glyph codepoint";
                return false;
            }
            out.codepoint = static_cast<char32_t>(std::llround(num));
        } else if (key == "x") {
            if (!cur.parse_number(num) || num < 0.0) {
                cur.err = "Invalid glyph x";
                return false;
            }
            out.x = static_cast<std::uint32_t>(std::llround(num));
        } else if (key == "y") {
            if (!cur.parse_number(num) || num < 0.0) {
                cur.err = "Invalid glyph y";
                return false;
            }
            out.y = static_cast<std::uint32_t>(std::llround(num));
        } else if (key == "w") {
            if (!cur.parse_number(num) || num < 0.0) {
                cur.err = "Invalid glyph w";
                return false;
            }
            out.w = static_cast<std::uint32_t>(std::llround(num));
        } else if (key == "h") {
            if (!cur.parse_number(num) || num < 0.0) {
                cur.err = "Invalid glyph h";
                return false;
            }
            out.h = static_cast<std::uint32_t>(std::llround(num));
        } else if (key == "advance") {
            if (!cur.parse_number(num)) {
                cur.err = "Invalid glyph advance";
                return false;
            }
            out.advance = static_cast<float>(num);
        } else if (key == "bearing_x") {
            if (!cur.parse_number(num)) {
                cur.err = "Invalid glyph bearing_x";
                return false;
            }
            out.bearing_x = static_cast<float>(num);
        } else if (key == "bearing_y") {
            if (!cur.parse_number(num)) {
                cur.err = "Invalid glyph bearing_y";
                return false;
            }
            out.bearing_y = static_cast<float>(num);
        } else {
            if (!cur.skip_value()) {
                return false;
            }
        }

        if (cur.peek(',')) {
            ++cur.pos;
            continue;
        }
        return cur.consume('}');
    }
}

[[nodiscard]] float measure_single_line_width(
    const FontAtlas& font,
    std::string_view line,
    float scale,
    bool count_invalid,
    std::uint32_t& invalid_counter) noexcept {
    float width = 0.0f;
    std::size_t idx = 0u;
    while (idx < line.size()) {
        const Utf8DecodeResult dec = decode_utf8_next(line, idx);
        if (!dec.valid && count_invalid) {
            invalid_counter += 1u;
        }
        if (dec.codepoint == U'\r') {
            continue;
        }
        if (const GlyphMetrics* g = font.find_glyph_or_replacement(dec.codepoint)) {
            width += g->advance * scale;
        }
    }
    return width;
}

} // namespace

// =============================================================================
// Strict RFC 3629 UTF-8 Decoder
// =============================================================================

Utf8DecodeResult decode_utf8_next(std::string_view utf8, std::size_t& idx) noexcept {
    if (idx >= utf8.size()) {
        return {0xFFFDu, false};
    }

    const std::uint8_t b0 = static_cast<std::uint8_t>(utf8[idx]);

    // 1-byte ASCII (0x00..0x7F)
    if (b0 < 0x80u) {
        idx += 1u;
        return {static_cast<char32_t>(b0), true};
    }

    // 2-byte sequence (0xC2..0xDF -> U+0080..U+07FF; rejects overlong 0xC0/0xC1)
    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        if (idx + 1u < utf8.size()) {
            const std::uint8_t b1 = static_cast<std::uint8_t>(utf8[idx + 1u]);
            if ((b1 & 0xC0u) == 0x80u) {
                const char32_t cp =
                    (static_cast<char32_t>(b0 & 0x1Fu) << 6u) |
                    static_cast<char32_t>(b1 & 0x3Fu);
                idx += 2u;
                return {cp, true};
            }
        }
        idx += 1u;
        return {0xFFFDu, false};
    }

    // 3-byte sequence (0xE0..0xEF -> U+0800..U+FFFF; rejects overlongs & UTF-16 surrogates U+D800..U+DFFF)
    if (b0 >= 0xE0u && b0 <= 0xEFu) {
        if (idx + 2u < utf8.size()) {
            const std::uint8_t b1 = static_cast<std::uint8_t>(utf8[idx + 1u]);
            const std::uint8_t b2 = static_cast<std::uint8_t>(utf8[idx + 2u]);
            const bool cont_ok = ((b1 & 0xC0u) == 0x80u) && ((b2 & 0xC0u) == 0x80u);
            const bool overlong = (b0 == 0xE0u && b1 < 0xA0u);
            const bool surrogate = (b0 == 0xEDu && b1 >= 0xA0u);
            if (cont_ok && !overlong && !surrogate) {
                const char32_t cp =
                    (static_cast<char32_t>(b0 & 0x0Fu) << 12u) |
                    (static_cast<char32_t>(b1 & 0x3Fu) << 6u) |
                    static_cast<char32_t>(b2 & 0x3Fu);
                idx += 3u;
                return {cp, true};
            }
        }
        idx += 1u;
        return {0xFFFDu, false};
    }

    // 4-byte sequence (0xF0..0xF4 -> U+10000..U+10FFFF; rejects overlongs & > U+10FFFF)
    if (b0 >= 0xF0u && b0 <= 0xF4u) {
        if (idx + 3u < utf8.size()) {
            const std::uint8_t b1 = static_cast<std::uint8_t>(utf8[idx + 1u]);
            const std::uint8_t b2 = static_cast<std::uint8_t>(utf8[idx + 2u]);
            const std::uint8_t b3 = static_cast<std::uint8_t>(utf8[idx + 3u]);
            const bool cont_ok =
                ((b1 & 0xC0u) == 0x80u) &&
                ((b2 & 0xC0u) == 0x80u) &&
                ((b3 & 0xC0u) == 0x80u);
            const bool overlong = (b0 == 0xF0u && b1 < 0x90u);
            const bool above_max = (b0 == 0xF4u && b1 >= 0x90u);
            if (cont_ok && !overlong && !above_max) {
                const char32_t cp =
                    (static_cast<char32_t>(b0 & 0x07u) << 18u) |
                    (static_cast<char32_t>(b1 & 0x3Fu) << 12u) |
                    (static_cast<char32_t>(b2 & 0x3Fu) << 6u) |
                    static_cast<char32_t>(b3 & 0x3Fu);
                idx += 4u;
                return {cp, true};
            }
        }
        idx += 1u;
        return {0xFFFDu, false};
    }

    // Invalid lead byte / stray continuation byte: consume 1 byte safely
    idx += 1u;
    return {0xFFFDu, false};
}

// =============================================================================
// FontAtlas Implementation
// =============================================================================

std::expected<void, std::string> FontAtlas::load_from_files(
    const std::string& png_path,
    const std::string& json_path) {
    auto atlas_exp = art::load_flipbook_atlas_png(png_path);
    if (!atlas_exp) {
        return std::unexpected("Failed to load font atlas PNG '" + png_path + "': " + atlas_exp.error());
    }

    std::ifstream in(json_path, std::ios::binary);
    if (!in.is_open()) {
        return std::unexpected("Failed to open font metrics JSON '" + json_path + "'");
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return std::unexpected("Failed reading font metrics JSON '" + json_path + "'");
    }

    return load_from_memory(std::move(*atlas_exp), ss.str());
}

std::expected<void, std::string> FontAtlas::load_from_memory(
    art::FlipbookAtlas atlas,
    std::string_view metrics_json) {
    if (!atlas.valid()) {
        return std::unexpected("Invalid font FlipbookAtlas (empty or malformed RGBA8 buffer)");
    }

    JsonCursor cur{metrics_json, 0u, {}};
    if (!cur.consume('{')) {
        return std::unexpected("Invalid font metrics JSON: " + cur.err);
    }

    std::string parsed_font_id{};
    std::string parsed_family{};
    float parsed_pixel_size = 32.0f;
    float parsed_line_height = 38.0f;
    float parsed_ascent = 28.0f;
    float parsed_descent = 10.0f;
    bool parsed_tabular = false;
    std::vector<GlyphMetrics> parsed_glyphs{};

    if (!cur.peek('}')) {
        while (true) {
            std::string key;
            if (!cur.parse_string(key) || !cur.consume(':')) {
                return std::unexpected("Failed parsing font metrics JSON key: " + cur.err);
            }

            double num = 0.0;
            if (key == "font_id") {
                if (!cur.parse_string(parsed_font_id)) {
                    return std::unexpected("Invalid font_id: " + cur.err);
                }
            } else if (key == "family") {
                if (!cur.parse_string(parsed_family)) {
                    return std::unexpected("Invalid family: " + cur.err);
                }
            } else if (key == "pixel_size") {
                if (!cur.parse_number(num) || num <= 0.0) {
                    return std::unexpected("Invalid pixel_size in font metrics JSON");
                }
                parsed_pixel_size = static_cast<float>(num);
            } else if (key == "line_height") {
                if (!cur.parse_number(num) || num <= 0.0) {
                    return std::unexpected("Invalid line_height in font metrics JSON");
                }
                parsed_line_height = static_cast<float>(num);
            } else if (key == "ascent") {
                if (!cur.parse_number(num)) {
                    return std::unexpected("Invalid ascent in font metrics JSON");
                }
                parsed_ascent = static_cast<float>(num);
            } else if (key == "descent") {
                if (!cur.parse_number(num)) {
                    return std::unexpected("Invalid descent in font metrics JSON");
                }
                parsed_descent = static_cast<float>(num);
            } else if (key == "tabular_digits") {
                if (!cur.parse_bool(parsed_tabular)) {
                    return std::unexpected("Invalid tabular_digits: " + cur.err);
                }
            } else if (key == "glyphs") {
                if (!cur.consume('[')) {
                    return std::unexpected("Expected '[' for glyphs array: " + cur.err);
                }
                if (!cur.peek(']')) {
                    while (true) {
                        GlyphMetrics gm{};
                        if (!parse_glyph_object(cur, gm)) {
                            return std::unexpected("Invalid glyph entry: " + cur.err);
                        }
                        parsed_glyphs.push_back(gm);
                        if (cur.peek(',')) {
                            ++cur.pos;
                            continue;
                        }
                        if (!cur.consume(']')) {
                            return std::unexpected("Expected ']' closing glyphs array: " + cur.err);
                        }
                        break;
                    }
                } else {
                    ++cur.pos;
                }
            } else {
                if (!cur.skip_value()) {
                    return std::unexpected("Failed skipping field '" + key + "': " + cur.err);
                }
            }

            if (cur.peek(',')) {
                ++cur.pos;
                continue;
            }
            if (!cur.consume('}')) {
                return std::unexpected("Expected '}' closing font metrics JSON: " + cur.err);
            }
            break;
        }
    }

    if (parsed_glyphs.empty()) {
        return std::unexpected("Font metrics JSON contains zero glyphs");
    }

    const float inv_aw = 1.0f / static_cast<float>(atlas.width);
    const float inv_ah = 1.0f / static_cast<float>(atlas.height);
    for (GlyphMetrics& g : parsed_glyphs) {
        if (static_cast<std::uint64_t>(g.x) + static_cast<std::uint64_t>(g.w) > atlas.width ||
            static_cast<std::uint64_t>(g.y) + static_cast<std::uint64_t>(g.h) > atlas.height) {
            return std::unexpected(
                "Glyph codepoint " + std::to_string(static_cast<std::uint32_t>(g.codepoint)) +
                " rectangle exceeds atlas bounds");
        }
        g.uv.u = static_cast<float>(g.x) * inv_aw;
        g.uv.v = static_cast<float>(g.y) * inv_ah;
        g.uv.w = static_cast<float>(g.w) * inv_aw;
        g.uv.h = static_cast<float>(g.h) * inv_ah;
    }

    std::sort(
        parsed_glyphs.begin(),
        parsed_glyphs.end(),
        [](const GlyphMetrics& a, const GlyphMetrics& b) noexcept {
            return a.codepoint < b.codepoint;
        });
    parsed_glyphs.erase(
        std::unique(
            parsed_glyphs.begin(),
            parsed_glyphs.end(),
            [](const GlyphMetrics& a, const GlyphMetrics& b) noexcept {
                return a.codepoint == b.codepoint;
            }),
        parsed_glyphs.end());

    atlas_ = std::move(atlas);
    font_id_ = std::move(parsed_font_id);
    family_ = std::move(parsed_family);
    pixel_size_ = parsed_pixel_size;
    line_height_ = parsed_line_height;
    ascent_ = parsed_ascent;
    descent_ = parsed_descent;
    tabular_digits_ = parsed_tabular;
    glyphs_ = std::move(parsed_glyphs);
    invalid_utf8_count_ = 0u;
    return {};
}

const GlyphMetrics* FontAtlas::find_glyph(char32_t cp) const noexcept {
    const auto it = std::lower_bound(
        glyphs_.begin(),
        glyphs_.end(),
        cp,
        [](const GlyphMetrics& g, char32_t target) noexcept {
            return g.codepoint < target;
        });
    if (it != glyphs_.end() && it->codepoint == cp) {
        return &(*it);
    }
    return nullptr;
}

const GlyphMetrics* FontAtlas::find_glyph_or_replacement(char32_t cp) const noexcept {
    if (const GlyphMetrics* exact = find_glyph(cp)) {
        return exact;
    }
    if (const GlyphMetrics* repl = find_glyph(0xFFFDu)) {
        return repl;
    }
    if (const GlyphMetrics* qmark = find_glyph(U'?')) {
        return qmark;
    }
    if (const GlyphMetrics* sp = find_glyph(U' ')) {
        return sp;
    }
    return glyphs_.empty() ? nullptr : &glyphs_[0];
}

std::vector<std::string> FontAtlas::wrap_lines(
    std::string_view utf8,
    float size_px,
    float max_width_px) const {
    std::vector<std::string> out_lines;
    if (utf8.empty()) {
        return out_lines;
    }

    const float scale = (pixel_size_ > 0.0f && size_px > 0.0f) ? (size_px / pixel_size_) : 1.0f;
    const GlyphMetrics* space_glyph = find_glyph_or_replacement(U' ');
    const float space_w = (space_glyph != nullptr) ? (space_glyph->advance * scale) : (size_px * 0.25f);

    auto measure_word = [&](std::string_view word) noexcept -> float {
        std::uint32_t dummy = 0u;
        return measure_single_line_width(*this, word, scale, false, dummy);
    };

    // Process explicit paragraphs separated by '\n'
    std::size_t p_start = 0u;
    while (p_start <= utf8.size()) {
        std::size_t nl = utf8.find('\n', p_start);
        const bool has_nl = (nl != std::string_view::npos);
        if (!has_nl) {
            nl = utf8.size();
        }
        std::string_view para = utf8.substr(p_start, nl - p_start);
        if (!para.empty() && para.back() == '\r') {
            para.remove_suffix(1u);
        }

        if (max_width_px <= 0.0f || para.empty()) {
            out_lines.emplace_back(para);
        } else {
            std::string cur_line;
            float cur_w = 0.0f;
            bool emitted_for_para = false;

            std::size_t i = 0u;
            while (i < para.size()) {
                // Skip leading ASCII spaces between words
                while (i < para.size() && (para[i] == ' ' || para[i] == '\t')) {
                    ++i;
                }
                if (i >= para.size()) {
                    break;
                }
                const std::size_t word_start = i;
                while (i < para.size() && para[i] != ' ' && para[i] != '\t') {
                    ++i;
                }
                const std::string_view word = para.substr(word_start, i - word_start);
                const float word_w = measure_word(word);

                if (cur_line.empty()) {
                    if (word_w <= max_width_px) {
                        cur_line.assign(word);
                        cur_w = word_w;
                    } else {
                        // Single word exceeds max_width_px: break by codepoint
                        std::size_t wi = 0u;
                        while (wi < word.size()) {
                            const std::size_t cp_start = wi;
                            const Utf8DecodeResult dec = decode_utf8_next(word, wi);
                            const std::string_view cp_slice = word.substr(cp_start, wi - cp_start);
                            const GlyphMetrics* g = find_glyph_or_replacement(dec.codepoint);
                            const float cp_w = (g != nullptr) ? (g->advance * scale) : 0.0f;

                            if (!cur_line.empty() && (cur_w + cp_w) > max_width_px) {
                                out_lines.push_back(std::move(cur_line));
                                cur_line.clear();
                                cur_w = 0.0f;
                                emitted_for_para = true;
                            }
                            cur_line.append(cp_slice);
                            cur_w += cp_w;
                        }
                    }
                } else if (cur_w + space_w + word_w <= max_width_px) {
                    cur_line.push_back(' ');
                    cur_line.append(word);
                    cur_w += space_w + word_w;
                } else {
                    out_lines.push_back(std::move(cur_line));
                    cur_line.clear();
                    cur_w = 0.0f;
                    emitted_for_para = true;
                    if (word_w <= max_width_px) {
                        cur_line.assign(word);
                        cur_w = word_w;
                    } else {
                        std::size_t wi = 0u;
                        while (wi < word.size()) {
                            const std::size_t cp_start = wi;
                            const Utf8DecodeResult dec = decode_utf8_next(word, wi);
                            const std::string_view cp_slice = word.substr(cp_start, wi - cp_start);
                            const GlyphMetrics* g = find_glyph_or_replacement(dec.codepoint);
                            const float cp_w = (g != nullptr) ? (g->advance * scale) : 0.0f;

                            if (!cur_line.empty() && (cur_w + cp_w) > max_width_px) {
                                out_lines.push_back(std::move(cur_line));
                                cur_line.clear();
                                cur_w = 0.0f;
                                emitted_for_para = true;
                            }
                            cur_line.append(cp_slice);
                            cur_w += cp_w;
                        }
                    }
                }
            }

            if (!cur_line.empty() || !emitted_for_para) {
                out_lines.push_back(std::move(cur_line));
            }
        }

        if (!has_nl) {
            break;
        }
        p_start = nl + 1u;
    }

    return out_lines;
}

math::Vec2 FontAtlas::measure_text(
    std::string_view utf8,
    float size_px,
    float max_width_px,
    float line_spacing) const {
    if (!valid() || utf8.empty() || size_px <= 0.0f) {
        return {0.0f, 0.0f};
    }
    const float scale = (pixel_size_ > 0.0f) ? (size_px / pixel_size_) : 1.0f;
    const std::vector<std::string> lines = wrap_lines(utf8, size_px, max_width_px);
    if (lines.empty()) {
        return {0.0f, 0.0f};
    }

    float max_w = 0.0f;
    for (const std::string& line : lines) {
        const float lw = measure_single_line_width(*this, line, scale, true, invalid_utf8_count_);
        max_w = std::max(max_w, lw);
    }

    const float eff_spacing = std::max(line_spacing, 0.5f);
    const float base_line_h = line_height_ * scale;
    const float line_step = base_line_h * eff_spacing;
    const float total_h = (lines.size() <= 1u)
        ? base_line_h
        : (base_line_h + static_cast<float>(lines.size() - 1u) * line_step);
    return {max_w, total_h};
}

void FontAtlas::emit_text_quads(
    rhi::RenderScene25D& scene,
    std::string_view utf8,
    math::Vec2 logical_pos,
    float logical_w,
    float logical_h,
    TextAlign align,
    const TextStyle& style,
    float max_width_px,
    float z_layer) const {
    if (!valid() || utf8.empty() || logical_w <= 0.0f || logical_h <= 0.0f || style.size_px <= 0.0f) {
        return;
    }

    const float scale = (pixel_size_ > 0.0f) ? (style.size_px / pixel_size_) : 1.0f;
    const float world_h = std::max(scene.viewport_world_height, 0.5f);
    const float aspect = logical_w / logical_h;
    const float world_w = world_h * aspect;
    const float px_to_world_x = world_w / logical_w;
    const float px_to_world_y = world_h / logical_h;

    const std::vector<std::string> lines = wrap_lines(utf8, style.size_px, max_width_px);
    if (lines.empty()) {
        return;
    }

    const float eff_spacing = std::max(style.line_spacing, 0.5f);
    const float line_step_px = line_height_ * scale * eff_spacing;
    const bool draw_outline = (style.outline_px > 0.05f && style.outline_color.w > 0.01f);

    for (std::size_t line_idx = 0u; line_idx < lines.size(); ++line_idx) {
        const std::string& line = lines[line_idx];
        std::uint32_t dummy_invalid = 0u;
        const float line_w = measure_single_line_width(*this, line, scale, false, dummy_invalid);

        float pen_x = logical_pos.x;
        if (align == TextAlign::Center) {
            pen_x = logical_pos.x - line_w * 0.5f;
        } else if (align == TextAlign::Right) {
            pen_x = logical_pos.x - line_w;
        }

        const float baseline_y =
            logical_pos.y + ascent_ * scale + static_cast<float>(line_idx) * line_step_px;

        std::size_t idx = 0u;
        while (idx < line.size()) {
            const Utf8DecodeResult dec = decode_utf8_next(line, idx);
            if (!dec.valid) {
                invalid_utf8_count_ += 1u;
            }
            if (dec.codepoint == U'\r') {
                continue;
            }
            const GlyphMetrics* g = find_glyph_or_replacement(dec.codepoint);
            if (g == nullptr) {
                continue;
            }

            if (g->w > 0u && g->h > 0u) {
                const float lx = pen_x + g->bearing_x * scale;
                const float ly = baseline_y + g->bearing_y * scale;
                const float gw = static_cast<float>(g->w) * scale;
                const float gh = static_cast<float>(g->h) * scale;

                auto push_glyph_quad = [&](float qx, float qy, const math::Vec4& col, float z) {
                    const float cx = qx + gw * 0.5f;
                    const float cy = qy + gh * 0.5f;
                    rhi::SpriteDrawCmd cmd{};
                    cmd.atlas = &atlas_;
                    cmd.uv_rect = g->uv;
                    cmd.pivot = {0.5f, 0.5f};
                    cmd.world_pos = {
                        scene.camera_pos.x - world_w * 0.5f + cx * px_to_world_x,
                        scene.camera_pos.y + world_h * 0.5f - cy * px_to_world_y
                    };
                    cmd.world_size = {gw * px_to_world_x, gh * px_to_world_y};
                    cmd.z_layer = z;
                    cmd.flip_x = false;
                    cmd.alpha = math::saturate(col.w);
                    cmd.is_ghost = false;
                    cmd.tint = col;
                    cmd.material.albedo_tint = {1.0f, 1.0f, 1.0f, 1.0f};
                    cmd.material.rim_intensity = 0.0f;
                    cmd.material.hit_flash = 0.0f;
                    scene.sprites.push_back(cmd);
                };

                if (draw_outline) {
                    push_glyph_quad(
                        lx + style.outline_px,
                        ly + style.outline_px,
                        style.outline_color,
                        z_layer - 0.01f);
                }
                push_glyph_quad(lx, ly, style.color, z_layer);
            }

            pen_x += g->advance * scale;
        }
    }
}

} // namespace umbra::ui
