#include "umbra/assets/PngCodec.hpp"

#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace umbra::assets {
namespace {

constexpr std::array<uint8_t, 8> kPngSignature = {137U, 80U, 78U, 71U, 13U, 10U, 26U, 10U};
constexpr uint32_t kMaxPngDimension = 8192U;
constexpr uint64_t kMaxPngPixels = 33554432ULL; // 32M pixels max
constexpr uint64_t kMaxPngRawBytes = kMaxPngPixels * 4ULL + static_cast<uint64_t>(kMaxPngDimension);
constexpr std::size_t kMaxPngFileBytes = 128U * 1024U * 1024U;

[[nodiscard]] constexpr uint32_t make_chunk_id(char a, char b, char c, char d) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24U) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16U) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8U) |
           static_cast<uint32_t>(static_cast<uint8_t>(d));
}

constexpr uint32_t kChunkIHDR = make_chunk_id('I', 'H', 'D', 'R');
constexpr uint32_t kChunkPLTE = make_chunk_id('P', 'L', 'T', 'E');
constexpr uint32_t kChunkTRNS = make_chunk_id('t', 'R', 'N', 'S');
constexpr uint32_t kChunkIDAT = make_chunk_id('I', 'D', 'A', 'T');
constexpr uint32_t kChunkIEND = make_chunk_id('I', 'E', 'N', 'D');

[[nodiscard]] uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24U) |
           (static_cast<uint32_t>(p[1]) << 16U) |
           (static_cast<uint32_t>(p[2]) << 8U) |
           static_cast<uint32_t>(p[3]);
}

void append_be32(std::vector<uint8_t>& dst, uint32_t v) {
    dst.push_back(static_cast<uint8_t>((v >> 24U) & 0xFFU));
    dst.push_back(static_cast<uint8_t>((v >> 16U) & 0xFFU));
    dst.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    dst.push_back(static_cast<uint8_t>(v & 0xFFU));
}

void append_le16(std::vector<uint8_t>& dst, uint16_t v) {
    dst.push_back(static_cast<uint8_t>(v & 0xFFU));
    dst.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
}

// ============================================================================
// CRC-32 (IEEE 802.3) & Adler-32 (RFC 1950)
// ============================================================================

[[nodiscard]] const std::array<uint32_t, 256>& crc32_table() noexcept {
    static const auto kTable = []() {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0U; i < 256U; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = ((c & 1U) != 0U) ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
            }
            t[i] = c;
        }
        return t;
    }();
    return kTable;
}

[[nodiscard]] uint32_t compute_crc32(std::span<const uint8_t> data, uint32_t seed = 0xFFFFFFFFU) noexcept {
    const auto& tbl = crc32_table();
    uint32_t crc = seed;
    for (const uint8_t b : data) {
        crc = tbl[(crc ^ static_cast<uint32_t>(b)) & 0xFFU] ^ (crc >> 8U);
    }
    return crc;
}

[[nodiscard]] uint32_t compute_adler32(std::span<const uint8_t> data) noexcept {
    constexpr uint32_t kModAdler = 65521U;
    uint32_t s1 = 1U;
    uint32_t s2 = 0U;
    for (const uint8_t b : data) {
        s1 += static_cast<uint32_t>(b);
        if (s1 >= kModAdler) {
            s1 -= kModAdler;
        }
        s2 += s1;
        if (s2 >= kModAdler) {
            s2 -= kModAdler;
        }
    }
    return (s2 << 16U) | s1;
}

// ============================================================================
// RFC 1951 DEFLATE Inflate (Stored + Fixed Huffman + Dynamic Huffman)
// ============================================================================

class BitReader {
public:
    explicit BitReader(std::span<const uint8_t> data) noexcept : data_(data) {}

    [[nodiscard]] bool read_bits(uint32_t count, uint32_t& out) noexcept {
        while (bit_count_ < count) {
            if (byte_pos_ >= data_.size()) {
                return false;
            }
            bit_buf_ |= static_cast<uint64_t>(data_[byte_pos_++]) << bit_count_;
            bit_count_ += 8U;
        }
        const uint64_t mask = (count == 32U) ? 0xFFFFFFFFULL : ((1ULL << count) - 1ULL);
        out = static_cast<uint32_t>(bit_buf_ & mask);
        bit_buf_ >>= count;
        bit_count_ -= count;
        return true;
    }

    void align_to_byte() noexcept {
        const uint32_t rem = bit_count_ & 7U;
        bit_buf_ >>= rem;
        bit_count_ -= rem;
    }

    [[nodiscard]] bool read_aligned_u16(uint16_t& out) noexcept {
        uint32_t lo = 0U;
        uint32_t hi = 0U;
        if (!read_bits(8U, lo) || !read_bits(8U, hi)) {
            return false;
        }
        out = static_cast<uint16_t>(lo | (hi << 8U));
        return true;
    }

    [[nodiscard]] bool read_aligned_bytes(std::vector<uint8_t>& dst, std::size_t count, std::size_t max_out) {
        if (dst.size() + count > max_out) {
            return false;
        }
        // Flush any buffered full bytes first
        while (count > 0U && bit_count_ >= 8U) {
            uint32_t b = 0U;
            if (!read_bits(8U, b)) {
                return false;
            }
            dst.push_back(static_cast<uint8_t>(b));
            --count;
        }
        if (count > data_.size() - byte_pos_) {
            return false;
        }
        dst.insert(dst.end(), data_.begin() + static_cast<std::ptrdiff_t>(byte_pos_),
                   data_.begin() + static_cast<std::ptrdiff_t>(byte_pos_ + count));
        byte_pos_ += count;
        return true;
    }

    [[nodiscard]] std::size_t aligned_byte_position() const noexcept {
        return byte_pos_ - static_cast<std::size_t>(bit_count_ / 8U);
    }

private:
    std::span<const uint8_t> data_{};
    std::size_t byte_pos_ = 0U;
    uint64_t bit_buf_ = 0ULL;
    uint32_t bit_count_ = 0U;
};

struct HuffmanTree {
    static constexpr uint32_t kMaxBits = 15U;
    std::array<uint16_t, kMaxBits + 1U> counts{};
    std::vector<uint16_t> symbols{};

    [[nodiscard]] bool build(std::span<const uint8_t> lengths) {
        counts.fill(0U);
        std::size_t non_zero = 0U;
        for (const uint8_t len : lengths) {
            if (len > kMaxBits) {
                return false;
            }
            if (len > 0U) {
                ++counts[len];
                ++non_zero;
            }
        }
        if (non_zero == 0U) {
            symbols.clear();
            return true;
        }

        // Check for oversubscribed tree
        int32_t left = 1;
        for (uint32_t bits = 1U; bits <= kMaxBits; ++bits) {
            left <<= 1;
            left -= static_cast<int32_t>(counts[bits]);
            if (left < 0) {
                return false;
            }
        }

        std::array<uint16_t, kMaxBits + 1U> offsets{};
        uint16_t sum = 0U;
        for (uint32_t bits = 1U; bits <= kMaxBits; ++bits) {
            offsets[bits] = sum;
            sum = static_cast<uint16_t>(sum + counts[bits]);
        }

        symbols.assign(non_zero, 0U);
        for (std::size_t sym = 0U; sym < lengths.size(); ++sym) {
            const uint8_t len = lengths[sym];
            if (len != 0U) {
                symbols[offsets[len]++] = static_cast<uint16_t>(sym);
            }
        }
        return true;
    }

    [[nodiscard]] bool decode(BitReader& br, uint32_t& out_sym) const noexcept {
        int32_t code = 0;
        int32_t first = 0;
        int32_t index = 0;
        for (uint32_t len = 1U; len <= kMaxBits; ++len) {
            uint32_t bit = 0U;
            if (!br.read_bits(1U, bit)) {
                return false;
            }
            code |= static_cast<int32_t>(bit);
            const int32_t count = static_cast<int32_t>(counts[len]);
            if (code - count < first) {
                const std::size_t sym_idx = static_cast<std::size_t>(index + (code - first));
                if (sym_idx >= symbols.size()) {
                    return false;
                }
                out_sym = symbols[sym_idx];
                return true;
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return false;
    }
};

[[nodiscard]] std::expected<void, std::string> decode_huffman_block(
    BitReader& br,
    const HuffmanTree& lit_tree,
    const HuffmanTree& dist_tree,
    std::vector<uint8_t>& out,
    std::size_t max_out) {
    static constexpr std::array<uint16_t, 29> kLenBase = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr std::array<uint8_t, 29> kLenExtra = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr std::array<uint16_t, 30> kDistBase = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr std::array<uint8_t, 30> kDistExtra = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    while (true) {
        uint32_t sym = 0U;
        if (!lit_tree.decode(br, sym)) {
            return std::unexpected("PNG/DEFLATE error: invalid literal/length Huffman code");
        }
        if (sym < 256U) {
            if (out.size() >= max_out) {
                return std::unexpected("PNG/DEFLATE error: decompressed output exceeds expected image size");
            }
            out.push_back(static_cast<uint8_t>(sym));
        } else if (sym == 256U) {
            return {};
        } else if (sym <= 285U) {
            const std::size_t li = static_cast<std::size_t>(sym - 257U);
            uint32_t extra = 0U;
            if (kLenExtra[li] > 0U && !br.read_bits(kLenExtra[li], extra)) {
                return std::unexpected("PNG/DEFLATE error: truncated length extra bits");
            }
            const std::size_t match_len = static_cast<std::size_t>(kLenBase[li]) + extra;

            uint32_t dist_sym = 0U;
            if (!dist_tree.decode(br, dist_sym) || dist_sym >= 30U) {
                return std::unexpected("PNG/DEFLATE error: invalid distance Huffman code");
            }
            uint32_t dist_extra = 0U;
            if (kDistExtra[dist_sym] > 0U && !br.read_bits(kDistExtra[dist_sym], dist_extra)) {
                return std::unexpected("PNG/DEFLATE error: truncated distance extra bits");
            }
            const std::size_t dist = static_cast<std::size_t>(kDistBase[dist_sym]) + dist_extra;
            if (dist == 0U || dist > out.size()) {
                return std::unexpected("PNG/DEFLATE error: LZ77 back-reference out of range");
            }
            if (out.size() + match_len > max_out) {
                return std::unexpected("PNG/DEFLATE error: LZ77 match exceeds expected image size");
            }
            for (std::size_t k = 0U; k < match_len; ++k) {
                out.push_back(out[out.size() - dist]);
            }
        } else {
            return std::unexpected("PNG/DEFLATE error: invalid symbol > 285");
        }
    }
}

[[nodiscard]] std::expected<std::vector<uint8_t>, std::string> zlib_inflate(
    std::span<const uint8_t> zlib_stream,
    std::size_t expected_size) {
    if (zlib_stream.size() < 6U) {
        return std::unexpected("PNG/zlib error: stream too short");
    }

    const uint8_t cmf = zlib_stream[0];
    const uint8_t flg = zlib_stream[1];
    if ((cmf & 0x0FU) != 8U) {
        return std::unexpected("PNG/zlib error: unsupported compression method (expected DEFLATE=8)");
    }
    if ((cmf >> 4U) > 7U) {
        return std::unexpected("PNG/zlib error: invalid DEFLATE window size");
    }
    if (((static_cast<uint32_t>(cmf) * 256U + static_cast<uint32_t>(flg)) % 31U) != 0U) {
        return std::unexpected("PNG/zlib error: header checksum failed");
    }
    if ((flg & 0x20U) != 0U) {
        return std::unexpected("PNG/zlib error: preset dictionary (FDICT) is not supported");
    }

    if (static_cast<uint64_t>(expected_size) > kMaxPngRawBytes) {
        return std::unexpected("PNG/zlib error: expected decompressed size exceeds safety limit");
    }

    BitReader br{zlib_stream.subspan(2U)};
    std::vector<uint8_t> out;
    const std::size_t conservative_cap = std::min<std::size_t>(
        4U * 1024U * 1024U,
        std::max<std::size_t>(zlib_stream.size() <= (std::numeric_limits<std::size_t>::max() / 8U)
                                  ? zlib_stream.size() * 8U
                                  : expected_size,
                              4096U));
    out.reserve(std::min<std::size_t>(expected_size, conservative_cap));

    uint32_t bfinal = 0U;
    do {
        uint32_t btype = 0U;
        if (!br.read_bits(1U, bfinal) || !br.read_bits(2U, btype)) {
            return std::unexpected("PNG/DEFLATE error: truncated block header");
        }

        if (btype == 0U) {
            br.align_to_byte();
            uint16_t len = 0U;
            uint16_t nlen = 0U;
            if (!br.read_aligned_u16(len) || !br.read_aligned_u16(nlen)) {
                return std::unexpected("PNG/DEFLATE error: truncated stored block header");
            }
            if (static_cast<uint16_t>(len ^ 0xFFFFU) != nlen) {
                return std::unexpected("PNG/DEFLATE error: stored block LEN/NLEN mismatch");
            }
            if (!br.read_aligned_bytes(out, len, expected_size)) {
                return std::unexpected("PNG/DEFLATE error: stored block out of bounds");
            }
        } else if (btype == 1U) {
            std::array<uint8_t, 288> lit_lens{};
            for (std::size_t i = 0U; i <= 143U; ++i) lit_lens[i] = 8U;
            for (std::size_t i = 144U; i <= 255U; ++i) lit_lens[i] = 9U;
            for (std::size_t i = 256U; i <= 279U; ++i) lit_lens[i] = 7U;
            for (std::size_t i = 280U; i <= 287U; ++i) lit_lens[i] = 8U;

            std::array<uint8_t, 32> dist_lens{};
            dist_lens.fill(5U);

            HuffmanTree lit_tree{};
            HuffmanTree dist_tree{};
            if (!lit_tree.build(lit_lens) || !dist_tree.build(dist_lens)) {
                return std::unexpected("PNG/DEFLATE error: failed to build fixed Huffman tables");
            }
            if (auto res = decode_huffman_block(br, lit_tree, dist_tree, out, expected_size); !res) {
                return std::unexpected(std::move(res.error()));
            }
        } else if (btype == 2U) {
            uint32_t hlit_raw = 0U;
            uint32_t hdist_raw = 0U;
            uint32_t hclen_raw = 0U;
            if (!br.read_bits(5U, hlit_raw) || !br.read_bits(5U, hdist_raw) || !br.read_bits(4U, hclen_raw)) {
                return std::unexpected("PNG/DEFLATE error: truncated dynamic Huffman header");
            }
            const std::size_t hlit = static_cast<std::size_t>(hlit_raw) + 257U;
            const std::size_t hdist = static_cast<std::size_t>(hdist_raw) + 1U;
            const std::size_t hclen = static_cast<std::size_t>(hclen_raw) + 4U;
            if (hlit > 286U || hdist > 32U) {
                return std::unexpected("PNG/DEFLATE error: invalid HLIT/HDIST count");
            }

            static constexpr std::array<uint8_t, 19> kOrder = {
                16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
            };
            std::array<uint8_t, 19> cl_lens{};
            for (std::size_t i = 0U; i < hclen; ++i) {
                uint32_t v = 0U;
                if (!br.read_bits(3U, v)) {
                    return std::unexpected("PNG/DEFLATE error: truncated code-length table");
                }
                cl_lens[kOrder[i]] = static_cast<uint8_t>(v);
            }

            HuffmanTree cl_tree{};
            if (!cl_tree.build(cl_lens)) {
                return std::unexpected("PNG/DEFLATE error: invalid code-length Huffman tree");
            }

            std::vector<uint8_t> combined(hlit + hdist, 0U);
            std::size_t idx = 0U;
            while (idx < combined.size()) {
                uint32_t sym = 0U;
                if (!cl_tree.decode(br, sym)) {
                    return std::unexpected("PNG/DEFLATE error: invalid symbol in code-length stream");
                }
                if (sym <= 15U) {
                    combined[idx++] = static_cast<uint8_t>(sym);
                } else if (sym == 16U) {
                    if (idx == 0U) {
                        return std::unexpected("PNG/DEFLATE error: repeat code 16 with no previous length");
                    }
                    uint32_t extra = 0U;
                    if (!br.read_bits(2U, extra)) {
                        return std::unexpected("PNG/DEFLATE error: truncated repeat-16 bits");
                    }
                    const std::size_t rep = 3U + extra;
                    if (idx + rep > combined.size()) {
                        return std::unexpected("PNG/DEFLATE error: repeat-16 overflow");
                    }
                    const uint8_t prev = combined[idx - 1U];
                    for (std::size_t r = 0U; r < rep; ++r) {
                        combined[idx++] = prev;
                    }
                } else if (sym == 17U) {
                    uint32_t extra = 0U;
                    if (!br.read_bits(3U, extra)) {
                        return std::unexpected("PNG/DEFLATE error: truncated repeat-17 bits");
                    }
                    const std::size_t rep = 3U + extra;
                    if (idx + rep > combined.size()) {
                        return std::unexpected("PNG/DEFLATE error: repeat-17 overflow");
                    }
                    for (std::size_t r = 0U; r < rep; ++r) {
                        combined[idx++] = 0U;
                    }
                } else if (sym == 18U) {
                    uint32_t extra = 0U;
                    if (!br.read_bits(7U, extra)) {
                        return std::unexpected("PNG/DEFLATE error: truncated repeat-18 bits");
                    }
                    const std::size_t rep = 11U + extra;
                    if (idx + rep > combined.size()) {
                        return std::unexpected("PNG/DEFLATE error: repeat-18 overflow");
                    }
                    for (std::size_t r = 0U; r < rep; ++r) {
                        combined[idx++] = 0U;
                    }
                } else {
                    return std::unexpected("PNG/DEFLATE error: invalid code-length symbol > 18");
                }
            }

            HuffmanTree lit_tree{};
            HuffmanTree dist_tree{};
            if (!lit_tree.build(std::span<const uint8_t>{combined.data(), hlit}) ||
                !dist_tree.build(std::span<const uint8_t>{combined.data() + hlit, hdist})) {
                return std::unexpected("PNG/DEFLATE error: invalid dynamic Huffman trees");
            }
            if (auto res = decode_huffman_block(br, lit_tree, dist_tree, out, expected_size); !res) {
                return std::unexpected(std::move(res.error()));
            }
        } else {
            return std::unexpected("PNG/DEFLATE error: reserved block type 3");
        }
    } while (bfinal == 0U);

    // Validate Adler-32 trailer (4 bytes big-endian after byte-aligned end of DEFLATE stream)
    br.align_to_byte();
    const std::size_t trailer_off = 2U + br.aligned_byte_position();
    if (trailer_off + 4U > zlib_stream.size()) {
        return std::unexpected("PNG/zlib error: missing Adler-32 trailer");
    }
    const uint32_t expected_adler = read_be32(zlib_stream.data() + trailer_off);
    const uint32_t actual_adler = compute_adler32(out);
    if (expected_adler != actual_adler) {
        return std::unexpected("PNG/zlib error: Adler-32 checksum mismatch");
    }

    return out;
}

// ============================================================================
// PNG Scanline Unfiltering (None / Sub / Up / Average / Paeth)
// ============================================================================

[[nodiscard]] uint8_t paeth_predictor(uint8_t a, uint8_t b, uint8_t c) noexcept {
    const int32_t ia = static_cast<int32_t>(a);
    const int32_t ib = static_cast<int32_t>(b);
    const int32_t ic = static_cast<int32_t>(c);
    const int32_t p = ia + ib - ic;
    const int32_t pa = std::abs(p - ia);
    const int32_t pb = std::abs(p - ib);
    const int32_t pc = std::abs(p - ic);
    if (pa <= pb && pa <= pc) {
        return a;
    }
    if (pb <= pc) {
        return b;
    }
    return c;
}

void append_png_chunk(std::vector<uint8_t>& out, uint32_t chunk_id, std::span<const uint8_t> payload) {
    append_be32(out, static_cast<uint32_t>(payload.size()));
    const std::size_t type_offset = out.size();
    append_be32(out, chunk_id);
    out.insert(out.end(), payload.begin(), payload.end());
    const uint32_t crc = compute_crc32(std::span<const uint8_t>{out.data() + type_offset, 4U + payload.size()}) ^ 0xFFFFFFFFU;
    append_be32(out, crc);
}

[[nodiscard]] uint8_t float_to_u8(float v) noexcept {
    return static_cast<uint8_t>(std::lround(math::saturate(v) * 255.0f));
}

} // namespace

// ============================================================================
// Public PNG Decode / Encode API
// ============================================================================

std::expected<ImageRgba8, std::string> load_png_from_memory(std::span<const uint8_t> bytes) {
    if (bytes.size() < 8U || std::memcmp(bytes.data(), kPngSignature.data(), 8U) != 0) {
        return std::unexpected("PNG error: invalid 8-byte signature");
    }

    uint32_t width = 0U;
    uint32_t height = 0U;
    uint8_t bit_depth = 0U;
    uint8_t color_type = 0U;
    bool seen_ihdr = false;
    bool seen_iend = false;

    std::vector<uint8_t> idat_data;
    std::vector<uint8_t> palette_rgb;
    std::vector<uint8_t> trns_alpha;

    std::size_t offset = 8U;
    while (offset + 12U <= bytes.size()) {
        const uint32_t chunk_len = read_be32(bytes.data() + offset);
        const uint32_t chunk_type = read_be32(bytes.data() + offset + 4U);
        const std::size_t data_off = offset + 8U;
        if (chunk_len > bytes.size() - data_off || bytes.size() - data_off - chunk_len < 4U) {
            return std::unexpected("PNG error: chunk extends past end of buffer");
        }

        const uint32_t stored_crc = read_be32(bytes.data() + data_off + chunk_len);
        const uint32_t calc_crc =
            compute_crc32(bytes.subspan(offset + 4U, 4U + static_cast<std::size_t>(chunk_len))) ^ 0xFFFFFFFFU;
        if (stored_crc != calc_crc) {
            return std::unexpected("PNG error: chunk CRC-32 mismatch");
        }

        const auto chunk_data = bytes.subspan(data_off, chunk_len);
        offset = data_off + chunk_len + 4U;

        if (!seen_ihdr) {
            if (chunk_type != kChunkIHDR || chunk_len != 13U) {
                return std::unexpected("PNG error: first chunk must be a 13-byte IHDR");
            }
            width = read_be32(chunk_data.data());
            height = read_be32(chunk_data.data() + 4U);
            bit_depth = chunk_data[8];
            color_type = chunk_data[9];
            const uint8_t compression = chunk_data[10];
            const uint8_t filter_method = chunk_data[11];
            const uint8_t interlace = chunk_data[12];

            if (width == 0U || height == 0U || width > kMaxPngDimension || height > kMaxPngDimension) {
                return std::unexpected("PNG error: invalid image dimensions in IHDR");
            }
            const uint64_t ihdr_pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
            if (ihdr_pixels == 0ULL || ihdr_pixels > kMaxPngPixels) {
                return std::unexpected("PNG error: image pixel count exceeds safety limit");
            }
            if (bit_depth != 8U) {
                return std::unexpected("PNG error: only 8-bit depth is supported");
            }
            if (color_type != 0U && color_type != 2U && color_type != 3U && color_type != 4U && color_type != 6U) {
                return std::unexpected("PNG error: unsupported color type in IHDR");
            }
            if (compression != 0U || filter_method != 0U) {
                return std::unexpected("PNG error: unsupported compression or filter method");
            }
            if (interlace != 0U) {
                return std::unexpected("PNG error: interlaced (Adam7) PNG is not supported");
            }
            seen_ihdr = true;
        } else if (chunk_type == kChunkPLTE) {
            if (chunk_len % 3U != 0U) {
                return std::unexpected("PNG error: PLTE chunk length is not a multiple of 3");
            }
            palette_rgb.assign(chunk_data.begin(), chunk_data.end());
        } else if (chunk_type == kChunkTRNS) {
            trns_alpha.assign(chunk_data.begin(), chunk_data.end());
        } else if (chunk_type == kChunkIDAT) {
            idat_data.insert(idat_data.end(), chunk_data.begin(), chunk_data.end());
        } else if (chunk_type == kChunkIEND) {
            seen_iend = true;
            break;
        }
    }

    if (!seen_ihdr || !seen_iend || idat_data.empty()) {
        return std::unexpected("PNG error: missing required IHDR, IDAT, or IEND chunk");
    }

    std::size_t bpp = 0U;
    switch (color_type) {
        case 0U: bpp = 1U; break;
        case 2U: bpp = 3U; break;
        case 3U: bpp = 1U; break;
        case 4U: bpp = 2U; break;
        case 6U: bpp = 4U; break;
        default: return std::unexpected("PNG error: unsupported color type");
    }

    const uint64_t total_pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
    if (total_pixels == 0ULL || total_pixels > kMaxPngPixels) {
        return std::unexpected("PNG error: image pixel count exceeds safety limit");
    }
    const uint64_t row_bytes_u64 = static_cast<uint64_t>(width) * static_cast<uint64_t>(bpp);
    const uint64_t expected_raw_u64 = static_cast<uint64_t>(height) * (1ULL + row_bytes_u64);
    const uint64_t rgba_bytes_u64 = total_pixels * 4ULL;
    if (expected_raw_u64 > kMaxPngRawBytes ||
        expected_raw_u64 > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        rgba_bytes_u64 > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return std::unexpected("PNG error: expected decompressed buffer exceeds safety limit");
    }

    const std::size_t row_bytes = static_cast<std::size_t>(row_bytes_u64);
    const std::size_t expected_raw = static_cast<std::size_t>(expected_raw_u64);

    auto inflated = zlib_inflate(idat_data, expected_raw);
    if (!inflated) {
        return std::unexpected(std::move(inflated.error()));
    }
    if (inflated->size() != expected_raw) {
        return std::unexpected("PNG error: decompressed scanline byte count mismatch");
    }

    // Unfilter all scanlines
    std::vector<uint8_t> prev_row(row_bytes, 0U);
    std::vector<uint8_t> cur_row(row_bytes, 0U);

    ImageRgba8 img{};
    img.width = width;
    img.height = height;
    img.pixels.resize(static_cast<std::size_t>(rgba_bytes_u64));

    for (uint32_t y = 0U; y < height; ++y) {
        const std::size_t scan_off = static_cast<std::size_t>(y) * (1U + row_bytes);
        const uint8_t filter_type = (*inflated)[scan_off];
        const uint8_t* src = inflated->data() + scan_off + 1U;

        for (std::size_t x = 0U; x < row_bytes; ++x) {
            const uint8_t left = (x >= bpp) ? cur_row[x - bpp] : 0U;
            const uint8_t up = prev_row[x];
            const uint8_t up_left = (x >= bpp) ? prev_row[x - bpp] : 0U;
            uint8_t recon = 0U;

            switch (filter_type) {
                case 0U: // None
                    recon = src[x];
                    break;
                case 1U: // Sub
                    recon = static_cast<uint8_t>((static_cast<uint32_t>(src[x]) + left) & 0xFFU);
                    break;
                case 2U: // Up
                    recon = static_cast<uint8_t>((static_cast<uint32_t>(src[x]) + up) & 0xFFU);
                    break;
                case 3U: // Average
                    recon = static_cast<uint8_t>(
                        (static_cast<uint32_t>(src[x]) + ((static_cast<uint32_t>(left) + up) >> 1U)) & 0xFFU);
                    break;
                case 4U: // Paeth
                    recon = static_cast<uint8_t>(
                        (static_cast<uint32_t>(src[x]) + paeth_predictor(left, up, up_left)) & 0xFFU);
                    break;
                default:
                    return std::unexpected("PNG error: unknown scanline filter type");
            }
            cur_row[x] = recon;
        }

        // Convert unfiltered row to RGBA8
        uint8_t* dst = img.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4U;
        if (color_type == 6U) {
            std::memcpy(dst, cur_row.data(), row_bytes);
        } else if (color_type == 2U) {
            for (uint32_t x = 0U; x < width; ++x) {
                dst[x * 4U + 0U] = cur_row[x * 3U + 0U];
                dst[x * 4U + 1U] = cur_row[x * 3U + 1U];
                dst[x * 4U + 2U] = cur_row[x * 3U + 2U];
                dst[x * 4U + 3U] = 255U;
            }
        } else if (color_type == 0U) {
            for (uint32_t x = 0U; x < width; ++x) {
                const uint8_t g = cur_row[x];
                dst[x * 4U + 0U] = g;
                dst[x * 4U + 1U] = g;
                dst[x * 4U + 2U] = g;
                dst[x * 4U + 3U] = 255U;
            }
        } else if (color_type == 4U) {
            for (uint32_t x = 0U; x < width; ++x) {
                const uint8_t g = cur_row[x * 2U + 0U];
                const uint8_t a = cur_row[x * 2U + 1U];
                dst[x * 4U + 0U] = g;
                dst[x * 4U + 1U] = g;
                dst[x * 4U + 2U] = g;
                dst[x * 4U + 3U] = a;
            }
        } else if (color_type == 3U) {
            const std::size_t pal_entries = palette_rgb.size() / 3U;
            for (uint32_t x = 0U; x < width; ++x) {
                const std::size_t pi = cur_row[x];
                if (pi >= pal_entries) {
                    return std::unexpected("PNG error: palette index out of range");
                }
                dst[x * 4U + 0U] = palette_rgb[pi * 3U + 0U];
                dst[x * 4U + 1U] = palette_rgb[pi * 3U + 1U];
                dst[x * 4U + 2U] = palette_rgb[pi * 3U + 2U];
                dst[x * 4U + 3U] = (pi < trns_alpha.size()) ? trns_alpha[pi] : 255U;
            }
        }

        std::swap(prev_row, cur_row);
    }

    return img;
}

std::expected<ImageRgba8, std::string> load_png_file(const std::string& path) {
    if (path.empty()) {
        return std::unexpected("load_png_file: empty path");
    }
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(path, ec);
    if (!ec && fsize > static_cast<std::uintmax_t>(kMaxPngFileBytes)) {
        return std::unexpected("load_png_file: file exceeds maximum allowed size");
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected("load_png_file: failed to open '" + path + "'");
    }
    std::vector<uint8_t> data;
    if (!ec && fsize > 0U) {
        data.reserve(static_cast<std::size_t>(fsize));
    }
    std::array<char, 65536> chunk{};
    while (ifs) {
        ifs.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            const auto got_u = static_cast<std::size_t>(got);
            if (got_u > kMaxPngFileBytes || data.size() > kMaxPngFileBytes - got_u) {
                return std::unexpected("load_png_file: file exceeds maximum allowed size");
            }
            const auto* raw = reinterpret_cast<const uint8_t*>(chunk.data());
            data.insert(data.end(), raw, raw + got_u);
        }
    }
    if (ifs.bad()) {
        return std::unexpected("load_png_file: read error on '" + path + "'");
    }
    return load_png_from_memory(data);
}

std::expected<std::vector<uint8_t>, std::string> encode_png_rgba8(
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> rgba_pixels) {
    if (width == 0U || height == 0U || width > kMaxPngDimension || height > kMaxPngDimension) {
        return std::unexpected("encode_png_rgba8: invalid dimensions");
    }
    const uint64_t total_pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
    if (total_pixels == 0ULL || total_pixels > kMaxPngPixels) {
        return std::unexpected("encode_png_rgba8: pixel count exceeds safety limit");
    }
    const uint64_t row_bytes_u64 = static_cast<uint64_t>(width) * 4ULL;
    const uint64_t expected_pixels_u64 = static_cast<uint64_t>(height) * row_bytes_u64;
    if (static_cast<uint64_t>(rgba_pixels.size()) != expected_pixels_u64) {
        return std::unexpected("encode_png_rgba8: pixel buffer size mismatch");
    }
    const std::size_t row_bytes = static_cast<std::size_t>(row_bytes_u64);

    // Build unfiltered scanlines (filter byte 0 per row)
    const std::size_t raw_size = static_cast<std::size_t>(static_cast<uint64_t>(height) * (1ULL + row_bytes_u64));
    std::vector<uint8_t> raw;
    raw.reserve(raw_size);
    for (uint32_t y = 0U; y < height; ++y) {
        raw.push_back(0U); // Filter: None
        const std::size_t off = static_cast<std::size_t>(y) * row_bytes;
        raw.insert(raw.end(), rgba_pixels.begin() + static_cast<std::ptrdiff_t>(off),
                   rgba_pixels.begin() + static_cast<std::ptrdiff_t>(off + row_bytes));
    }

    // Wrap raw scanlines in valid RFC 1950 zlib stream using RFC 1951 stored blocks (max 65535B each)
    constexpr std::size_t kMaxBlock = 65535U;
    const std::size_t num_blocks = std::max<std::size_t>(1U, (raw.size() + kMaxBlock - 1U) / kMaxBlock);
    std::vector<uint8_t> zlib_buf;
    zlib_buf.reserve(2U + raw.size() + num_blocks * 5U + 4U);

    // zlib header: CMF=0x78 (DEFLATE, 32K window), FLG=0x01 (FCHECK valid: 0x7801 % 31 == 0)
    zlib_buf.push_back(0x78U);
    zlib_buf.push_back(0x01U);

    std::size_t pos = 0U;
    while (pos < raw.size()) {
        const std::size_t chunk = std::min(kMaxBlock, raw.size() - pos);
        const bool is_last = (pos + chunk == raw.size());
        zlib_buf.push_back(is_last ? 0x01U : 0x00U); // BFINAL | BTYPE=00 (stored)
        const uint16_t len16 = static_cast<uint16_t>(chunk);
        const uint16_t nlen16 = static_cast<uint16_t>(len16 ^ 0xFFFFU);
        append_le16(zlib_buf, len16);
        append_le16(zlib_buf, nlen16);
        zlib_buf.insert(zlib_buf.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                        raw.begin() + static_cast<std::ptrdiff_t>(pos + chunk));
        pos += chunk;
    }

    append_be32(zlib_buf, compute_adler32(raw));

    // Assemble PNG file
    std::vector<uint8_t> png;
    png.reserve(8U + 25U + 12U + zlib_buf.size() + 12U);
    png.insert(png.end(), kPngSignature.begin(), kPngSignature.end());

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13U);
    append_be32(ihdr, width);
    append_be32(ihdr, height);
    ihdr.push_back(8U); // bit depth
    ihdr.push_back(6U); // color type RGBA
    ihdr.push_back(0U); // compression
    ihdr.push_back(0U); // filter
    ihdr.push_back(0U); // interlace
    append_png_chunk(png, kChunkIHDR, ihdr);

    append_png_chunk(png, kChunkIDAT, zlib_buf);
    append_png_chunk(png, kChunkIEND, {});

    return png;
}

std::expected<void, std::string> save_png_rgba8(
    const std::string& path,
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> rgba_pixels) {
    if (path.empty()) {
        return std::unexpected("save_png_rgba8: empty path");
    }
    auto encoded = encode_png_rgba8(width, height, rgba_pixels);
    if (!encoded) {
        return std::unexpected(std::move(encoded.error()));
    }

    const std::filesystem::path target{path};
    std::error_code ec;
    if (const auto parent = target.parent_path(); !parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return std::unexpected("save_png_rgba8: failed to create parent directory: " + ec.message());
        }
    }

    std::filesystem::path temp_path = target;
    temp_path += ".tmp";
    {
        std::ofstream ofs(temp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return std::unexpected("save_png_rgba8: failed to open '" + temp_path.string() + "'");
        }
        ofs.write(reinterpret_cast<const char*>(encoded->data()), static_cast<std::streamsize>(encoded->size()));
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(temp_path, ec);
            return std::unexpected("save_png_rgba8: write error on '" + temp_path.string() + "'");
        }
    }

    std::filesystem::rename(temp_path, target, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(temp_path, rm_ec);
        return std::unexpected("save_png_rgba8: atomic rename failed for '" + path + "': " + ec.message());
    }

    return {};
}

// ============================================================================
// MultiLayerSprite25D PNG I/O
// ============================================================================

std::expected<art::MultiLayerSprite25D, std::string> load_multilayer_sprite_png(
    const std::string& albedo_png,
    const std::string& normal_png,
    const std::string& drmo_png,
    const std::string& emissive_png) {
    auto albedo_img = load_png_file(albedo_png);
    if (!albedo_img) {
        return std::unexpected("load_multilayer_sprite_png (albedo): " + albedo_img.error());
    }

    if (albedo_img->width == 0U || albedo_img->height == 0U ||
        albedo_img->width > kMaxPngDimension || albedo_img->height > kMaxPngDimension) {
        return std::unexpected("load_multilayer_sprite_png: albedo dimensions exceed safety limit");
    }
    const uint64_t count_u64 =
        static_cast<uint64_t>(albedo_img->width) * static_cast<uint64_t>(albedo_img->height);
    if (count_u64 == 0ULL || count_u64 > kMaxPngPixels ||
        static_cast<uint64_t>(albedo_img->pixels.size()) != count_u64 * 4ULL) {
        return std::unexpected("load_multilayer_sprite_png: albedo pixel count exceeds safety limit");
    }

    art::MultiLayerSprite25D sprite{};
    sprite.resize(albedo_img->width, albedo_img->height);
    const std::size_t count = static_cast<std::size_t>(count_u64);

    constexpr float kInv255 = 1.0f / 255.0f;
    for (std::size_t i = 0U; i < count; ++i) {
        const uint8_t* p = albedo_img->pixels.data() + i * 4U;
        sprite.albedo_rgba[i] = {
            static_cast<float>(p[0]) * kInv255,
            static_cast<float>(p[1]) * kInv255,
            static_cast<float>(p[2]) * kInv255,
            static_cast<float>(p[3]) * kInv255
        };
        sprite.normal_xyz[i] = {0.0f, 0.0f, 1.0f};
        sprite.drmo[i] = {0.5f, 0.5f, 0.0f, 1.0f};
        sprite.emissive_rgb[i] = {0.0f, 0.0f, 0.0f};
    }

    if (!normal_png.empty()) {
        auto img = load_png_file(normal_png);
        if (!img) {
            return std::unexpected("load_multilayer_sprite_png (normal): " + img.error());
        }
        if (img->width != sprite.width || img->height != sprite.height) {
            return std::unexpected("load_multilayer_sprite_png: normal map dimensions do not match albedo");
        }
        for (std::size_t i = 0U; i < count; ++i) {
            const uint8_t* p = img->pixels.data() + i * 4U;
            sprite.normal_xyz[i] = math::normalize({
                static_cast<float>(p[0]) * kInv255 * 2.0f - 1.0f,
                static_cast<float>(p[1]) * kInv255 * 2.0f - 1.0f,
                static_cast<float>(p[2]) * kInv255 * 2.0f - 1.0f
            });
        }
    }

    if (!drmo_png.empty()) {
        auto img = load_png_file(drmo_png);
        if (!img) {
            return std::unexpected("load_multilayer_sprite_png (drmo): " + img.error());
        }
        if (img->width != sprite.width || img->height != sprite.height) {
            return std::unexpected("load_multilayer_sprite_png: drmo map dimensions do not match albedo");
        }
        for (std::size_t i = 0U; i < count; ++i) {
            const uint8_t* p = img->pixels.data() + i * 4U;
            sprite.drmo[i] = {
                static_cast<float>(p[0]) * kInv255,
                static_cast<float>(p[1]) * kInv255,
                static_cast<float>(p[2]) * kInv255,
                static_cast<float>(p[3]) * kInv255
            };
        }
    }

    if (!emissive_png.empty()) {
        auto img = load_png_file(emissive_png);
        if (!img) {
            return std::unexpected("load_multilayer_sprite_png (emissive): " + img.error());
        }
        if (img->width != sprite.width || img->height != sprite.height) {
            return std::unexpected("load_multilayer_sprite_png: emissive map dimensions do not match albedo");
        }
        for (std::size_t i = 0U; i < count; ++i) {
            const uint8_t* p = img->pixels.data() + i * 4U;
            sprite.emissive_rgb[i] = {
                static_cast<float>(p[0]) * kInv255,
                static_cast<float>(p[1]) * kInv255,
                static_cast<float>(p[2]) * kInv255
            };
        }
    }

    return sprite;
}

std::expected<void, std::string> save_multilayer_sprite_png(
    const art::MultiLayerSprite25D& sprite,
    const std::string& out_prefix) {
    if (!sprite.valid()) {
        return std::unexpected("save_multilayer_sprite_png: sprite is empty or invalid");
    }
    if (out_prefix.empty()) {
        return std::unexpected("save_multilayer_sprite_png: empty output prefix");
    }

    const std::size_t count = static_cast<std::size_t>(sprite.width) * static_cast<std::size_t>(sprite.height);
    std::vector<uint8_t> buf(count * 4U, 0U);

    // 1. Albedo
    for (std::size_t i = 0U; i < count; ++i) {
        const auto& a = sprite.albedo_rgba[i];
        buf[i * 4U + 0U] = float_to_u8(a.x);
        buf[i * 4U + 1U] = float_to_u8(a.y);
        buf[i * 4U + 2U] = float_to_u8(a.z);
        buf[i * 4U + 3U] = float_to_u8(a.w);
    }
    if (auto res = save_png_rgba8(out_prefix + "_albedo.png", sprite.width, sprite.height, buf); !res) {
        return res;
    }

    // 2. Normal
    for (std::size_t i = 0U; i < count; ++i) {
        const math::Vec3 n = math::normalize(sprite.normal_xyz[i]);
        buf[i * 4U + 0U] = float_to_u8(n.x * 0.5f + 0.5f);
        buf[i * 4U + 1U] = float_to_u8(n.y * 0.5f + 0.5f);
        buf[i * 4U + 2U] = float_to_u8(n.z * 0.5f + 0.5f);
        buf[i * 4U + 3U] = 255U;
    }
    if (auto res = save_png_rgba8(out_prefix + "_normal.png", sprite.width, sprite.height, buf); !res) {
        return res;
    }

    // 3. DRMO (Depth, Roughness, Metallic, AO)
    for (std::size_t i = 0U; i < count; ++i) {
        const auto& d = sprite.drmo[i];
        buf[i * 4U + 0U] = float_to_u8(d.x);
        buf[i * 4U + 1U] = float_to_u8(d.y);
        buf[i * 4U + 2U] = float_to_u8(d.z);
        buf[i * 4U + 3U] = float_to_u8(d.w);
    }
    if (auto res = save_png_rgba8(out_prefix + "_drmo.png", sprite.width, sprite.height, buf); !res) {
        return res;
    }

    // 4. Emissive
    for (std::size_t i = 0U; i < count; ++i) {
        const auto& e = sprite.emissive_rgb[i];
        buf[i * 4U + 0U] = float_to_u8(e.x);
        buf[i * 4U + 1U] = float_to_u8(e.y);
        buf[i * 4U + 2U] = float_to_u8(e.z);
        buf[i * 4U + 3U] = 255U;
    }
    if (auto res = save_png_rgba8(out_prefix + "_emissive.png", sprite.width, sprite.height, buf); !res) {
        return res;
    }

    return {};
}

} // namespace umbra::assets
