#include "umbra/art/FlipbookConverter.hpp"

#include "umbra/assets/PngCodec.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace umbra::art::offline {
namespace {

constexpr std::size_t kMaxGifFileBytes = 64U * 1024U * 1024U; // 64 MiB
constexpr std::uint32_t kMaxGifDimension = 2048U;
constexpr std::size_t kMaxGifFrames = 256U;
constexpr std::uint64_t kMaxGifDecodedBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kFallbackGifDelayTicks = 10U; // 12 fps @ 120 Hz
constexpr std::size_t kMaxLzwDictSize = 4096U;
constexpr std::uint16_t kLzwNoCode = 0xFFFFU;

[[nodiscard]] std::uint16_t read_le16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8U));
}

[[nodiscard]] bool is_blank(std::string_view sv) noexcept {
    for (const char ch : sv) {
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> read_bounded_file(
    const std::string& path,
    std::size_t max_bytes,
    std::string_view context) {
    if (path.empty()) {
        return std::unexpected(std::string{context} + ": empty path");
    }

    const std::filesystem::path fpath{path};
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(fpath, ec);
    if (!ec && fsize > static_cast<std::uintmax_t>(max_bytes)) {
        return std::unexpected(std::string{context} + ": file exceeds maximum allowed size");
    }

    std::ifstream ifs(fpath, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected(std::string{context} + ": failed to open '" + path + "'");
    }

    std::vector<std::uint8_t> out;
    if (!ec && fsize > 0U) {
        out.reserve(static_cast<std::size_t>(fsize));
    }

    std::array<char, 65536> buf{};
    while (ifs) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            const auto got_u = static_cast<std::size_t>(got);
            if (got_u > max_bytes || out.size() > max_bytes - got_u) {
                return std::unexpected(std::string{context} + ": file exceeds maximum allowed size");
            }
            const auto* raw = reinterpret_cast<const std::uint8_t*>(buf.data());
            out.insert(out.end(), raw, raw + got_u);
        }
    }
    if (ifs.bad()) {
        return std::unexpected(std::string{context} + ": read error on '" + path + "'");
    }
    return out;
}

[[nodiscard]] std::expected<void, std::string> write_text_file_atomic(
    const std::string& path,
    std::string_view content) {
    if (path.empty()) {
        return std::unexpected("ERR_IO: empty output path");
    }

    const std::filesystem::path target{path};
    std::error_code ec;
    if (const auto parent = target.parent_path(); !parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return std::unexpected("ERR_IO: failed to create parent directory: " + ec.message());
        }
    }

    std::filesystem::path temp_path = target;
    temp_path += ".tmp";
    {
        std::ofstream ofs(temp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return std::unexpected("ERR_IO: failed to open '" + temp_path.string() + "'");
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(temp_path, ec);
            return std::unexpected("ERR_IO: write error on '" + temp_path.string() + "'");
        }
    }

    std::filesystem::rename(temp_path, target, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(temp_path, rm_ec);
        return std::unexpected("ERR_IO: atomic rename failed for '" + path + "': " + ec.message());
    }
    return {};
}

[[nodiscard]] std::expected<void, std::string> skip_gif_sub_blocks(
    std::span<const std::uint8_t> bytes,
    std::size_t& pos) {
    while (pos < bytes.size()) {
        const std::uint8_t sub_len = bytes[pos++];
        if (sub_len == 0U) {
            return {};
        }
        if (static_cast<std::size_t>(sub_len) > bytes.size() - pos) {
            return std::unexpected("ERR_INVALID_GIF: truncated extension sub-block");
        }
        pos += static_cast<std::size_t>(sub_len);
    }
    return std::unexpected("ERR_INVALID_GIF: unterminated extension sub-block sequence");
}

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> read_gif_sub_blocks(
    std::span<const std::uint8_t> bytes,
    std::size_t& pos) {
    std::vector<std::uint8_t> out;
    while (pos < bytes.size()) {
        const std::uint8_t sub_len = bytes[pos++];
        if (sub_len == 0U) {
            return out;
        }
        const std::size_t len = static_cast<std::size_t>(sub_len);
        if (len > bytes.size() - pos) {
            return std::unexpected("ERR_INVALID_GIF: truncated image data sub-block");
        }
        out.insert(
            out.end(),
            bytes.begin() + static_cast<std::ptrdiff_t>(pos),
            bytes.begin() + static_cast<std::ptrdiff_t>(pos + len));
        pos += len;
    }
    return std::unexpected("ERR_INVALID_GIF: unterminated image data sub-block sequence");
}

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> decode_gif_lzw(
    std::span<const std::uint8_t> lzw_data,
    std::uint8_t min_code_size,
    std::size_t expected_pixels) {
    if (min_code_size < 2U || min_code_size > 8U) {
        return std::unexpected("ERR_INVALID_GIF: unsupported LZW minimum code size");
    }

    const std::uint16_t clear_code = static_cast<std::uint16_t>(1U << min_code_size);
    const std::uint16_t eoi_code = static_cast<std::uint16_t>(clear_code + 1U);

    std::array<std::uint16_t, kMaxLzwDictSize> prefix{};
    std::array<std::uint8_t, kMaxLzwDictSize> suffix{};
    std::array<std::uint8_t, kMaxLzwDictSize> stack{};

    std::uint32_t code_size = static_cast<std::uint32_t>(min_code_size) + 1U;
    std::uint16_t next_code = static_cast<std::uint16_t>(eoi_code + 1U);
    std::uint16_t prev_code = kLzwNoCode;
    std::uint8_t first_char = 0U;

    std::vector<std::uint8_t> indices;
    indices.reserve(expected_pixels);

    std::size_t byte_pos = 0U;
    std::uint32_t bit_buf = 0U;
    std::uint32_t bit_count = 0U;

    auto read_code = [&](std::uint16_t& out_code) noexcept -> bool {
        while (bit_count < code_size) {
            if (byte_pos >= lzw_data.size()) {
                return false;
            }
            bit_buf |= static_cast<std::uint32_t>(lzw_data[byte_pos++]) << bit_count;
            bit_count += 8U;
        }
        const std::uint32_t mask = (1U << code_size) - 1U;
        out_code = static_cast<std::uint16_t>(bit_buf & mask);
        bit_buf >>= code_size;
        bit_count -= code_size;
        return true;
    };

    std::uint16_t code = 0U;
    while (read_code(code)) {
        if (code == clear_code) {
            code_size = static_cast<std::uint32_t>(min_code_size) + 1U;
            next_code = static_cast<std::uint16_t>(eoi_code + 1U);
            prev_code = kLzwNoCode;
            first_char = 0U;
            continue;
        }
        if (code == eoi_code) {
            break;
        }

        if (prev_code == kLzwNoCode) {
            if (code >= clear_code) {
                return std::unexpected("ERR_INVALID_GIF: invalid initial LZW code");
            }
            const auto literal = static_cast<std::uint8_t>(code);
            if (indices.size() < expected_pixels) {
                indices.push_back(literal);
            }
            prev_code = code;
            first_char = literal;
            continue;
        }

        if (code > next_code) {
            return std::unexpected("ERR_INVALID_GIF: out-of-range LZW dictionary code");
        }

        std::uint16_t cur = code;
        std::size_t sp = 0U;
        if (code == next_code) {
            if (sp >= kMaxLzwDictSize) {
                return std::unexpected("ERR_INVALID_GIF: LZW decode stack overflow");
            }
            stack[sp++] = first_char;
            cur = prev_code;
        }

        while (cur >= clear_code) {
            if (cur >= next_code || sp >= kMaxLzwDictSize) {
                return std::unexpected("ERR_INVALID_GIF: corrupted LZW dictionary chain");
            }
            stack[sp++] = suffix[cur];
            cur = prefix[cur];
        }

        first_char = static_cast<std::uint8_t>(cur);
        if (sp >= kMaxLzwDictSize) {
            return std::unexpected("ERR_INVALID_GIF: LZW decode stack overflow");
        }
        stack[sp++] = first_char;

        while (sp > 0U && indices.size() < expected_pixels) {
            indices.push_back(stack[--sp]);
        }

        if (next_code < kMaxLzwDictSize) {
            prefix[next_code] = prev_code;
            suffix[next_code] = first_char;
            ++next_code;
            if (next_code == static_cast<std::uint16_t>(1U << code_size) && code_size < 12U) {
                ++code_size;
            }
        }
        prev_code = code;
    }

    if (indices.size() < expected_pixels) {
        return std::unexpected("ERR_INVALID_GIF: truncated LZW pixel stream");
    }
    return indices;
}

struct PackedAtlasLayout {
    std::uint32_t atlas_w = 0U;
    std::uint32_t atlas_h = 0U;
    std::uint32_t cols = 0U;
    std::uint32_t rows = 0U;
};

[[nodiscard]] std::expected<PackedAtlasLayout, std::string> compute_compact_atlas_layout(
    std::uint32_t frame_w,
    std::uint32_t frame_h,
    std::uint32_t frame_count) {
    if (frame_w == 0U || frame_h == 0U || frame_count == 0U) {
        return std::unexpected("ERR_INVALID_SCHEMA: frame dimensions and frame_count must be positive");
    }
    if (frame_w > kMaxFlipbookAtlasDimension || frame_h > kMaxFlipbookAtlasDimension) {
        return std::unexpected("ERR_FRAME_OUT_OF_ATLAS: single frame exceeds 2048x2048 atlas budget");
    }

    const std::uint32_t max_cols = kMaxFlipbookAtlasDimension / frame_w;
    const std::uint32_t max_rows = kMaxFlipbookAtlasDimension / frame_h;
    if (max_cols == 0U || max_rows == 0U ||
        static_cast<std::uint64_t>(max_cols) * static_cast<std::uint64_t>(max_rows) <
            static_cast<std::uint64_t>(frame_count)) {
        return std::unexpected("ERR_FRAME_OUT_OF_ATLAS: frames do not fit inside 2048x2048 atlas budget");
    }

    const std::uint32_t search_max_cols = std::min(frame_count, max_cols);
    PackedAtlasLayout best{};
    std::uint64_t best_area = std::numeric_limits<std::uint64_t>::max();
    std::uint32_t best_max_side = std::numeric_limits<std::uint32_t>::max();

    for (std::uint32_t cols = 1U; cols <= search_max_cols; ++cols) {
        const std::uint32_t rows = (frame_count + cols - 1U) / cols;
        if (rows > max_rows) {
            continue;
        }
        const std::uint32_t aw = cols * frame_w;
        const std::uint32_t ah = rows * frame_h;
        if (aw > kMaxFlipbookAtlasDimension || ah > kMaxFlipbookAtlasDimension) {
            continue;
        }
        const std::uint64_t area = static_cast<std::uint64_t>(aw) * static_cast<std::uint64_t>(ah);
        const std::uint32_t max_side = std::max(aw, ah);
        if (area < best_area || (area == best_area && max_side < best_max_side)) {
            best_area = area;
            best_max_side = max_side;
            best = PackedAtlasLayout{aw, ah, cols, rows};
        }
    }

    if (best.atlas_w == 0U || best.atlas_h == 0U) {
        return std::unexpected("ERR_FRAME_OUT_OF_ATLAS: unable to pack frames within 2048x2048 atlas budget");
    }
    return best;
}

void blit_rgba8_rect(
    std::span<const std::uint8_t> src,
    std::uint32_t src_stride_px,
    std::uint32_t src_x,
    std::uint32_t src_y,
    std::span<std::uint8_t> dst,
    std::uint32_t dst_stride_px,
    std::uint32_t dst_x,
    std::uint32_t dst_y,
    std::uint32_t copy_w,
    std::uint32_t copy_h) noexcept {
    const std::size_t row_bytes = static_cast<std::size_t>(copy_w) * 4U;
    for (std::uint32_t y = 0U; y < copy_h; ++y) {
        const std::size_t src_off =
            (static_cast<std::size_t>(src_y + y) * static_cast<std::size_t>(src_stride_px) +
             static_cast<std::size_t>(src_x)) * 4U;
        const std::size_t dst_off =
            (static_cast<std::size_t>(dst_y + y) * static_cast<std::size_t>(dst_stride_px) +
             static_cast<std::size_t>(dst_x)) * 4U;
        std::memcpy(dst.data() + dst_off, src.data() + src_off, row_bytes);
    }
}

} // namespace

// =============================================================================
// Offline GIF87a / GIF89a Decoder
// =============================================================================

std::expected<DecodedGifPreview, std::string> decode_gif_preview_memory(
    std::span<const std::uint8_t> bytes) {
    if (bytes.size() > kMaxGifFileBytes) {
        return std::unexpected("ERR_INVALID_GIF: input exceeds 64 MiB limit");
    }
    if (bytes.size() < 13U) {
        return std::unexpected("ERR_INVALID_GIF: truncated GIF header or logical screen descriptor");
    }

    const bool is_87a = std::memcmp(bytes.data(), "GIF87a", 6U) == 0;
    const bool is_89a = std::memcmp(bytes.data(), "GIF89a", 6U) == 0;
    if (!is_87a && !is_89a) {
        return std::unexpected("ERR_INVALID_GIF: invalid signature (expected GIF87a or GIF89a)");
    }

    const std::uint32_t canvas_w = static_cast<std::uint32_t>(read_le16(bytes.data() + 6U));
    const std::uint32_t canvas_h = static_cast<std::uint32_t>(read_le16(bytes.data() + 8U));
    if (canvas_w == 0U || canvas_h == 0U ||
        canvas_w > kMaxGifDimension || canvas_h > kMaxGifDimension) {
        return std::unexpected("ERR_INVALID_GIF: logical canvas dimensions out of range (1..2048)");
    }

    const std::uint8_t lsd_packed = bytes[10];
    const bool has_gct = (lsd_packed & 0x80U) != 0U;
    const std::uint32_t gct_entries = has_gct ? (1U << (static_cast<std::uint32_t>(lsd_packed & 0x07U) + 1U)) : 0U;

    std::size_t pos = 13U;
    std::array<std::array<std::uint8_t, 3>, 256> gct{};
    if (has_gct) {
        const std::size_t gct_bytes = static_cast<std::size_t>(gct_entries) * 3U;
        if (gct_bytes > bytes.size() - pos) {
            return std::unexpected("ERR_INVALID_GIF: truncated Global Color Table");
        }
        for (std::uint32_t i = 0U; i < gct_entries; ++i) {
            gct[i][0] = bytes[pos + static_cast<std::size_t>(i) * 3U + 0U];
            gct[i][1] = bytes[pos + static_cast<std::size_t>(i) * 3U + 1U];
            gct[i][2] = bytes[pos + static_cast<std::size_t>(i) * 3U + 2U];
        }
        pos += gct_bytes;
    }

    const std::size_t frame_rgba_bytes =
        static_cast<std::size_t>(canvas_w) * static_cast<std::size_t>(canvas_h) * 4U;
    std::vector<std::uint8_t> canvas(frame_rgba_bytes, 0U);
    std::vector<std::uint8_t> prev_canvas{};

    // Graphic Control Extension state (applies to next Image Descriptor only)
    std::uint16_t gce_delay_cs = 0U;
    bool gce_has_transparent = false;
    std::uint8_t gce_transparent_idx = 0U;
    std::uint8_t gce_disposal = 0U;

    DecodedGifPreview out{};
    out.width = canvas_w;
    out.height = canvas_h;

    std::array<std::array<std::uint8_t, 3>, 256> lct{};

    while (pos < bytes.size()) {
        const std::uint8_t introducer = bytes[pos++];
        if (introducer == 0x3BU) {
            // GIF Trailer
            break;
        }
        if (introducer == 0x00U) {
            // Stray padding byte before trailer
            continue;
        }
        if (introducer == 0x21U) {
            // Extension block
            if (pos >= bytes.size()) {
                return std::unexpected("ERR_INVALID_GIF: truncated extension label");
            }
            const std::uint8_t label = bytes[pos++];
            if (label == 0xF9U) {
                // Graphic Control Extension
                if (pos >= bytes.size()) {
                    return std::unexpected("ERR_INVALID_GIF: truncated Graphic Control Extension");
                }
                const std::uint8_t block_size = bytes[pos++];
                if (block_size != 4U || bytes.size() - pos < 4U) {
                    return std::unexpected("ERR_INVALID_GIF: malformed Graphic Control Extension size");
                }
                const std::uint8_t gce_packed = bytes[pos];
                gce_disposal = static_cast<std::uint8_t>((gce_packed >> 2U) & 0x07U);
                gce_has_transparent = (gce_packed & 0x01U) != 0U;
                gce_delay_cs = read_le16(bytes.data() + pos + 1U);
                gce_transparent_idx = bytes[pos + 3U];
                pos += 4U;

                if (auto skip_res = skip_gif_sub_blocks(bytes, pos); !skip_res) {
                    return std::unexpected(std::move(skip_res.error()));
                }
            } else {
                if (auto skip_res = skip_gif_sub_blocks(bytes, pos); !skip_res) {
                    return std::unexpected(std::move(skip_res.error()));
                }
            }
            continue;
        }
        if (introducer == 0x2CU) {
            // Image Descriptor
            if (out.frames_rgba8.size() >= kMaxGifFrames) {
                return std::unexpected("ERR_INVALID_GIF: frame count exceeds maximum of 256 frames");
            }
            if (bytes.size() - pos < 9U) {
                return std::unexpected("ERR_INVALID_GIF: truncated Image Descriptor");
            }

            const std::uint32_t img_left = static_cast<std::uint32_t>(read_le16(bytes.data() + pos + 0U));
            const std::uint32_t img_top = static_cast<std::uint32_t>(read_le16(bytes.data() + pos + 2U));
            const std::uint32_t img_w = static_cast<std::uint32_t>(read_le16(bytes.data() + pos + 4U));
            const std::uint32_t img_h = static_cast<std::uint32_t>(read_le16(bytes.data() + pos + 6U));
            const std::uint8_t img_packed = bytes[pos + 8U];
            pos += 9U;

            if (img_w == 0U || img_h == 0U ||
                static_cast<std::uint64_t>(img_left) + static_cast<std::uint64_t>(img_w) >
                    static_cast<std::uint64_t>(canvas_w) ||
                static_cast<std::uint64_t>(img_top) + static_cast<std::uint64_t>(img_h) >
                    static_cast<std::uint64_t>(canvas_h)) {
                return std::unexpected("ERR_INVALID_GIF: image sub-rectangle exceeds logical canvas bounds");
            }

            const bool has_lct = (img_packed & 0x80U) != 0U;
            const bool interlaced = (img_packed & 0x40U) != 0U;
            const std::uint32_t lct_entries =
                has_lct ? (1U << (static_cast<std::uint32_t>(img_packed & 0x07U) + 1U)) : 0U;

            const std::array<std::array<std::uint8_t, 3>, 256>* active_pal = nullptr;
            std::uint32_t active_pal_entries = 0U;

            if (has_lct) {
                const std::size_t lct_bytes = static_cast<std::size_t>(lct_entries) * 3U;
                if (lct_bytes > bytes.size() - pos) {
                    return std::unexpected("ERR_INVALID_GIF: truncated Local Color Table");
                }
                for (std::uint32_t i = 0U; i < lct_entries; ++i) {
                    lct[i][0] = bytes[pos + static_cast<std::size_t>(i) * 3U + 0U];
                    lct[i][1] = bytes[pos + static_cast<std::size_t>(i) * 3U + 1U];
                    lct[i][2] = bytes[pos + static_cast<std::size_t>(i) * 3U + 2U];
                }
                pos += lct_bytes;
                active_pal = &lct;
                active_pal_entries = lct_entries;
            } else if (has_gct) {
                active_pal = &gct;
                active_pal_entries = gct_entries;
            } else {
                return std::unexpected("ERR_INVALID_GIF: frame has neither Local nor Global Color Table");
            }

            if (pos >= bytes.size()) {
                return std::unexpected("ERR_INVALID_GIF: missing LZW minimum code size");
            }
            const std::uint8_t min_code_size = bytes[pos++];

            auto sub_data = read_gif_sub_blocks(bytes, pos);
            if (!sub_data) {
                return std::unexpected(std::move(sub_data.error()));
            }

            const std::size_t expected_pixels =
                static_cast<std::size_t>(img_w) * static_cast<std::size_t>(img_h);
            auto decoded_indices = decode_gif_lzw(*sub_data, min_code_size, expected_pixels);
            if (!decoded_indices) {
                return std::unexpected(std::move(decoded_indices.error()));
            }

            // Save canvas snapshot if disposal method 3 ("Restore to Previous") is requested
            if (gce_disposal == 3U) {
                prev_canvas = canvas;
            }

            // Composite decoded indices onto logical RGBA8 canvas (supports non-interlaced & interlaced)
            auto composite_row = [&](std::uint32_t src_row, std::uint32_t dst_local_y) noexcept {
                const std::size_t src_base = static_cast<std::size_t>(src_row) * static_cast<std::size_t>(img_w);
                const std::size_t dst_y = static_cast<std::size_t>(img_top + dst_local_y);
                for (std::uint32_t dx = 0U; dx < img_w; ++dx) {
                    const std::uint8_t ci = (*decoded_indices)[src_base + static_cast<std::size_t>(dx)];
                    if (gce_has_transparent && ci == gce_transparent_idx) {
                        continue;
                    }
                    if (static_cast<std::uint32_t>(ci) >= active_pal_entries) {
                        continue;
                    }
                    const std::size_t dst_off =
                        (dst_y * static_cast<std::size_t>(canvas_w) +
                         static_cast<std::size_t>(img_left + dx)) * 4U;
                    canvas[dst_off + 0U] = (*active_pal)[ci][0];
                    canvas[dst_off + 1U] = (*active_pal)[ci][1];
                    canvas[dst_off + 2U] = (*active_pal)[ci][2];
                    canvas[dst_off + 3U] = 255U;
                }
            };

            if (interlaced) {
                constexpr std::array<std::uint32_t, 4> kPassStart = {0U, 4U, 2U, 1U};
                constexpr std::array<std::uint32_t, 4> kPassStep = {8U, 8U, 4U, 2U};
                std::uint32_t src_row = 0U;
                for (std::size_t pass = 0U; pass < 4U; ++pass) {
                    for (std::uint32_t dst_y = kPassStart[pass]; dst_y < img_h; dst_y += kPassStep[pass]) {
                        if (src_row < img_h) {
                            composite_row(src_row++, dst_y);
                        }
                    }
                }
            } else {
                for (std::uint32_t y = 0U; y < img_h; ++y) {
                    composite_row(y, y);
                }
            }

            const std::uint64_t next_total_bytes =
                static_cast<std::uint64_t>(out.frames_rgba8.size() + 1U) *
                static_cast<std::uint64_t>(frame_rgba_bytes);
            if (next_total_bytes > kMaxGifDecodedBytes) {
                return std::unexpected("ERR_INVALID_GIF: decoded RGBA8 frame storage exceeds safety budget");
            }

            out.frames_rgba8.push_back(canvas);

            const std::uint32_t duration_ticks = (gce_delay_cs == 0U)
                ? kFallbackGifDelayTicks
                : static_cast<std::uint32_t>(
                      std::max<long long>(1LL, std::llround(static_cast<double>(gce_delay_cs) * 1.2)));
            out.frame_durations_ticks.push_back(duration_ticks);

            // Apply post-frame disposal for the next frame
            if (gce_disposal == 2U) {
                for (std::uint32_t y = 0U; y < img_h; ++y) {
                    const std::size_t row_off =
                        (static_cast<std::size_t>(img_top + y) * static_cast<std::size_t>(canvas_w) +
                         static_cast<std::size_t>(img_left)) * 4U;
                    std::memset(canvas.data() + row_off, 0, static_cast<std::size_t>(img_w) * 4U);
                }
            } else if (gce_disposal == 3U) {
                canvas = prev_canvas;
            }

            // Reset GCE state for subsequent frame
            gce_delay_cs = 0U;
            gce_has_transparent = false;
            gce_transparent_idx = 0U;
            gce_disposal = 0U;
            continue;
        }

        return std::unexpected("ERR_INVALID_GIF: unknown GIF block introducer");
    }

    if (out.frames_rgba8.empty()) {
        return std::unexpected("ERR_INVALID_GIF: GIF contains zero image frames");
    }
    return out;
}

std::expected<DecodedGifPreview, std::string> decode_gif_preview_file(const std::string& path) {
    auto bytes = read_bounded_file(path, kMaxGifFileBytes, "ERR_INVALID_GIF");
    if (!bytes) {
        return std::unexpected(std::move(bytes.error()));
    }
    return decode_gif_preview_memory(*bytes);
}

// =============================================================================
// Offline Flipbook Converter (Transparent PNG Sheet and/or Preview GIF)
// =============================================================================

std::expected<FlipbookConvertResult, std::string> convert_flipbook_offline(
    const FlipbookConvertRequest& req) {
    if (is_blank(req.control)) {
        return std::unexpected("ERR_MISSING_CONTROL: flipbook conversion requires non-empty 'control' binding");
    }
    if (is_blank(req.clip_name) || is_blank(req.subject) || is_blank(req.movement)) {
        return std::unexpected("ERR_INVALID_SCHEMA: 'clip_name', 'subject', and 'movement' are required");
    }
    if (!std::isfinite(req.pivot.x) || !std::isfinite(req.pivot.y)) {
        return std::unexpected("ERR_INVALID_SCHEMA: pivot coordinates must be finite");
    }
    if (req.columns == 0U || req.rows == 0U || req.frame_count == 0U) {
        return std::unexpected("ERR_INVALID_SCHEMA: columns, rows, and frame_count must be >= 1");
    }
    if (req.sheet_png_path.empty() && req.preview_gif_path.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: either sheet_png_path or preview_gif_path is required");
    }
    for (const std::uint32_t d : req.duration_ticks) {
        if (d == 0U) {
            return std::unexpected("ERR_ZERO_DURATION: duration_ticks entries must be >= 1");
        }
    }

    std::uint32_t frame_w = 0U;
    std::uint32_t frame_h = 0U;
    std::uint32_t final_frame_count = 0U;
    std::vector<std::uint32_t> durations{};
    PackedAtlasLayout layout{};
    std::vector<std::uint8_t> atlas_rgba{};
    std::vector<PixelRect> frame_rects{};

    if (!req.sheet_png_path.empty()) {
        // Case A: Canonical transparent PNG sprite sheet
        const std::uint64_t grid_capacity =
            static_cast<std::uint64_t>(req.columns) * static_cast<std::uint64_t>(req.rows);
        if (static_cast<std::uint64_t>(req.frame_count) > grid_capacity) {
            return std::unexpected("ERR_FRAME_OUT_OF_ATLAS: frame_count exceeds sheet columns * rows");
        }

        auto sheet_res = assets::load_png_file(req.sheet_png_path);
        if (!sheet_res) {
            return std::unexpected("ERR_INVALID_PNG: " + sheet_res.error());
        }
        const assets::ImageRgba8& sheet = *sheet_res;

        if (sheet.width == 0U || sheet.height == 0U ||
            (sheet.width % req.columns) != 0U || (sheet.height % req.rows) != 0U) {
            return std::unexpected(
                "ERR_UNLOCKED_PROPORTION: sheet PNG dimensions are not evenly divisible by columns/rows");
        }

        frame_w = sheet.width / req.columns;
        frame_h = sheet.height / req.rows;
        if ((req.expected_canvas_w > 0U && frame_w != req.expected_canvas_w) ||
            (req.expected_canvas_h > 0U && frame_h != req.expected_canvas_h)) {
            return std::unexpected(
                "ERR_UNLOCKED_PROPORTION: frame canvas dimensions do not match expected_canvas_w/h");
        }

        final_frame_count = req.frame_count;

        if (!req.duration_ticks.empty()) {
            if (req.duration_ticks.size() != static_cast<std::size_t>(final_frame_count)) {
                return std::unexpected("ERR_INVALID_SCHEMA: duration_ticks length must match frame_count");
            }
            durations = req.duration_ticks;
        } else if (!req.preview_gif_path.empty()) {
            auto gif_res = decode_gif_preview_file(req.preview_gif_path);
            if (!gif_res) {
                return std::unexpected(std::move(gif_res.error()));
            }
            if (gif_res->frame_durations_ticks.size() != static_cast<std::size_t>(final_frame_count)) {
                return std::unexpected(
                    "ERR_INVALID_SCHEMA: preview GIF frame count does not match sheet frame_count");
            }
            durations = std::move(gif_res->frame_durations_ticks);
        } else {
            if (req.default_duration_ticks == 0U) {
                return std::unexpected("ERR_ZERO_DURATION: default_duration_ticks must be >= 1");
            }
            durations.assign(static_cast<std::size_t>(final_frame_count), req.default_duration_ticks);
        }

        auto layout_res = compute_compact_atlas_layout(frame_w, frame_h, final_frame_count);
        if (!layout_res) {
            return std::unexpected(std::move(layout_res.error()));
        }
        layout = *layout_res;

        atlas_rgba.assign(
            static_cast<std::size_t>(layout.atlas_w) * static_cast<std::size_t>(layout.atlas_h) * 4U,
            0U);
        frame_rects.reserve(final_frame_count);

        for (std::uint32_t i = 0U; i < final_frame_count; ++i) {
            const std::uint32_t src_col = i % req.columns;
            const std::uint32_t src_row = i / req.columns;
            const std::uint32_t dst_col = i % layout.cols;
            const std::uint32_t dst_row = i / layout.cols;

            const std::uint32_t src_x = src_col * frame_w;
            const std::uint32_t src_y = src_row * frame_h;
            const std::uint32_t dst_x = dst_col * frame_w;
            const std::uint32_t dst_y = dst_row * frame_h;

            blit_rgba8_rect(
                sheet.pixels, sheet.width, src_x, src_y,
                atlas_rgba, layout.atlas_w, dst_x, dst_y,
                frame_w, frame_h);
            frame_rects.push_back(PixelRect{dst_x, dst_y, frame_w, frame_h});
        }
    } else {
        // Case B: Preview GIF only
        auto gif_res = decode_gif_preview_file(req.preview_gif_path);
        if (!gif_res) {
            return std::unexpected(std::move(gif_res.error()));
        }
        const DecodedGifPreview& gif = *gif_res;

        frame_w = gif.width;
        frame_h = gif.height;
        if (frame_w == 0U || frame_h == 0U) {
            return std::unexpected("ERR_UNLOCKED_PROPORTION: GIF has invalid zero canvas dimensions");
        }
        if ((req.expected_canvas_w > 0U && frame_w != req.expected_canvas_w) ||
            (req.expected_canvas_h > 0U && frame_h != req.expected_canvas_h)) {
            return std::unexpected(
                "ERR_UNLOCKED_PROPORTION: GIF canvas dimensions do not match expected_canvas_w/h");
        }

        const std::size_t expected_frame_bytes =
            static_cast<std::size_t>(frame_w) * static_cast<std::size_t>(frame_h) * 4U;
        for (const auto& fbytes : gif.frames_rgba8) {
            if (fbytes.size() != expected_frame_bytes) {
                return std::unexpected(
                    "ERR_UNLOCKED_PROPORTION: GIF frames do not share a uniform locked canvas");
            }
        }

        final_frame_count = static_cast<std::uint32_t>(gif.frames_rgba8.size());
        if (final_frame_count == 0U) {
            return std::unexpected("ERR_INVALID_GIF: GIF contains zero frames");
        }

        if (!req.duration_ticks.empty()) {
            if (req.duration_ticks.size() != static_cast<std::size_t>(final_frame_count)) {
                return std::unexpected("ERR_INVALID_SCHEMA: duration_ticks length must match GIF frame count");
            }
            durations = req.duration_ticks;
        } else {
            durations = gif.frame_durations_ticks;
        }

        auto layout_res = compute_compact_atlas_layout(frame_w, frame_h, final_frame_count);
        if (!layout_res) {
            return std::unexpected(std::move(layout_res.error()));
        }
        layout = *layout_res;

        atlas_rgba.assign(
            static_cast<std::size_t>(layout.atlas_w) * static_cast<std::size_t>(layout.atlas_h) * 4U,
            0U);
        frame_rects.reserve(final_frame_count);

        for (std::uint32_t i = 0U; i < final_frame_count; ++i) {
            const std::uint32_t dst_col = i % layout.cols;
            const std::uint32_t dst_row = i / layout.cols;
            const std::uint32_t dst_x = dst_col * frame_w;
            const std::uint32_t dst_y = dst_row * frame_h;

            blit_rgba8_rect(
                gif.frames_rgba8[i], frame_w, 0U, 0U,
                atlas_rgba, layout.atlas_w, dst_x, dst_y,
                frame_w, frame_h);
            frame_rects.push_back(PixelRect{dst_x, dst_y, frame_w, frame_h});
        }
    }

    auto atlas_res = create_flipbook_atlas_rgba8(layout.atlas_w, layout.atlas_h, std::move(atlas_rgba));
    if (!atlas_res) {
        return std::unexpected(std::move(atlas_res.error()));
    }

    FlipbookClip clip{};
    clip.version = kFlipbookSidecarVersion;
    clip.clip_name = req.clip_name;
    clip.subject = req.subject;
    clip.movement = req.movement;
    clip.control = req.control;
    clip.atlas_path = !req.out_atlas_png_path.empty()
        ? req.out_atlas_png_path
        : (req.clip_name + ".png");
    clip.atlas_width = layout.atlas_w;
    clip.atlas_height = layout.atlas_h;
    clip.canvas_width = frame_w;
    clip.canvas_height = frame_h;
    clip.pivot = req.pivot;
    clip.loop = req.loop;

    clip.frames.reserve(final_frame_count);
    for (std::uint32_t i = 0U; i < final_frame_count; ++i) {
        FlipbookFrame frame{};
        frame.atlas_rect = frame_rects[i];
        frame.duration_ticks = durations[i];
        frame.canvas_w = frame_w;
        frame.canvas_h = frame_h;
        clip.frames.push_back(std::move(frame));
    }

    recompute_flipbook_uvs(clip, layout.atlas_w, layout.atlas_h);

    if (auto val = validate_flipbook_clip(clip, layout.atlas_w, layout.atlas_h); !val) {
        return std::unexpected(std::move(val.error()));
    }

    std::string sidecar_json = serialize_flipbook_sidecar_json(clip);

    if (!req.out_atlas_png_path.empty()) {
        if (auto save_png = assets::save_png_rgba8(
                req.out_atlas_png_path,
                atlas_res->width,
                atlas_res->height,
                atlas_res->albedo_rgba8);
            !save_png) {
            return std::unexpected("ERR_IO: failed saving atlas PNG: " + save_png.error());
        }
    }
    if (!req.out_sidecar_json_path.empty()) {
        if (auto save_json = write_text_file_atomic(req.out_sidecar_json_path, sidecar_json); !save_json) {
            return std::unexpected(std::move(save_json.error()));
        }
    }

    return FlipbookConvertResult{
        std::move(*atlas_res),
        std::move(clip),
        std::move(sidecar_json)
    };
}

// =============================================================================
// On-Disk Atlas + Sidecar Pair Validator
// =============================================================================

std::expected<FlipbookClip, std::string> validate_flipbook_pair_files(
    const std::string& sidecar_json_path,
    const std::string& atlas_png_path) {
    if (sidecar_json_path.empty() || atlas_png_path.empty()) {
        return std::unexpected("ERR_INVALID_SCHEMA: both sidecar_json_path and atlas_png_path are required");
    }

    auto img_res = assets::load_png_file(atlas_png_path);
    if (!img_res) {
        return std::unexpected("ERR_INVALID_PNG: " + img_res.error());
    }
    if (img_res->width == 0U || img_res->height == 0U ||
        img_res->width > kMaxFlipbookAtlasDimension || img_res->height > kMaxFlipbookAtlasDimension) {
        return std::unexpected("ERR_FRAME_OUT_OF_ATLAS: atlas PNG dimensions exceed 2048x2048 limit");
    }

    return load_flipbook_sidecar_file(sidecar_json_path, img_res->width, img_res->height);
}

} // namespace umbra::art::offline
