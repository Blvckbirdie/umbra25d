#include "umbra/assets/GltfLoader.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace umbra::assets {
namespace {

constexpr uint32_t kGlbMagic = 0x46546C67U;      // "glTF"
constexpr uint32_t kGlbVersion = 2U;
constexpr uint32_t kGlbChunkJson = 0x4E4F534AU;  // "JSON"
constexpr uint32_t kGlbChunkBin = 0x004E4942U;   // "BIN\0"

constexpr uint32_t kCompByte = 5120U;
constexpr uint32_t kCompUByte = 5121U;
constexpr uint32_t kCompShort = 5122U;
constexpr uint32_t kCompUShort = 5123U;
constexpr uint32_t kCompUInt = 5125U;
constexpr uint32_t kCompFloat = 5126U;

constexpr uint32_t kTargetArrayBuffer = 34962U;
constexpr uint32_t kTargetElementArrayBuffer = 34963U;

constexpr std::size_t kMaxJsonDepth = 64U;
constexpr std::size_t kMaxExternalBufferBytes = 128U * 1024U * 1024U; // 128 MiB
constexpr std::size_t kMaxAccessorCount = 4'000'000U;

// ============================================================================
// Little-endian binary helpers (strict-aliasing safe)
// ============================================================================

template <typename T>
[[nodiscard]] T read_le(const uint8_t* ptr) noexcept {
    T value{};
    std::memcpy(&value, ptr, sizeof(T));
    return value;
}

template <typename T>
void append_le(std::vector<uint8_t>& dst, T value) {
    const std::size_t old_size = dst.size();
    dst.resize(old_size + sizeof(T));
    std::memcpy(dst.data() + old_size, &value, sizeof(T));
}

void align_buffer(std::vector<uint8_t>& buf, std::size_t alignment, uint8_t pad_byte) {
    const std::size_t rem = buf.size() % alignment;
    if (rem != 0U) {
        buf.insert(buf.end(), alignment - rem, pad_byte);
    }
}

// ============================================================================
// RFC 8259 JSON DOM & Parser (depth-bounded, zero dependencies)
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
    [[nodiscard]] bool is_number() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }

    [[nodiscard]] const JsonObject* as_object() const noexcept { return std::get_if<JsonObject>(&data); }
    [[nodiscard]] const JsonArray* as_array() const noexcept { return std::get_if<JsonArray>(&data); }
    [[nodiscard]] const std::string* as_string() const noexcept { return std::get_if<std::string>(&data); }

    [[nodiscard]] std::optional<double> as_double() const noexcept {
        if (const auto* d = std::get_if<double>(&data)) {
            return *d;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<float> as_float() const noexcept {
        if (const auto* d = std::get_if<double>(&data)) {
            const float f = static_cast<float>(*d);
            if (std::isfinite(f)) {
                return f;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<int64_t> as_i64() const noexcept {
        if (const auto* d = std::get_if<double>(&data)) {
            const double truncated = std::trunc(*d);
            if (*d == truncated && *d >= -9007199254740992.0 && *d <= 9007199254740992.0) {
                return static_cast<int64_t>(truncated);
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<uint32_t> as_u32() const noexcept {
        if (const auto v = as_i64(); v && *v >= 0 && *v <= static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
            return static_cast<uint32_t>(*v);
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
        // Skip optional UTF-8 BOM
        if (src_.size() >= 3U &&
            static_cast<uint8_t>(src_[0]) == 0xEFU &&
            static_cast<uint8_t>(src_[1]) == 0xBBU &&
            static_cast<uint8_t>(src_[2]) == 0xBFU) {
            pos_ = 3U;
        }

        skip_ws();
        auto val = parse_value(0U);
        if (!val) {
            return std::unexpected(std::move(val.error()));
        }
        skip_ws();
        if (pos_ != src_.size()) {
            return std::unexpected(make_error("unexpected trailing characters after JSON root"));
        }
        return val;
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0U;

    [[nodiscard]] std::string make_error(std::string_view msg) const {
        std::string out{"JSON error at byte "};
        std::array<char, 32> buf{};
        const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), pos_);
        if (ec == std::errc{}) {
            out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
        }
        out.append(": ");
        out.append(msg);
        return out;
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

    [[nodiscard]] std::expected<JsonValue, std::string> parse_value(std::size_t depth) {
        if (depth > kMaxJsonDepth) {
            return std::unexpected(make_error("maximum JSON nesting depth exceeded"));
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            return std::unexpected(make_error("unexpected end of input"));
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
        if (c == 't') {
            if (src_.substr(pos_, 4U) == "true") {
                pos_ += 4U;
                return JsonValue{true};
            }
            return std::unexpected(make_error("invalid literal (expected 'true')"));
        }
        if (c == 'f') {
            if (src_.substr(pos_, 5U) == "false") {
                pos_ += 5U;
                return JsonValue{false};
            }
            return std::unexpected(make_error("invalid literal (expected 'false')"));
        }
        if (c == 'n') {
            if (src_.substr(pos_, 4U) == "null") {
                pos_ += 4U;
                return JsonValue{nullptr};
            }
            return std::unexpected(make_error("invalid literal (expected 'null')"));
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number();
        }
        return std::unexpected(make_error("unexpected token"));
    }

    [[nodiscard]] std::expected<uint16_t, std::string> parse_hex4() {
        if (pos_ + 4U > src_.size()) {
            return std::unexpected(make_error("truncated \\uXXXX escape"));
        }
        uint16_t val = 0U;
        for (std::size_t i = 0U; i < 4U; ++i) {
            const char ch = src_[pos_++];
            uint16_t digit = 0U;
            if (ch >= '0' && ch <= '9') {
                digit = static_cast<uint16_t>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                digit = static_cast<uint16_t>(10 + (ch - 'a'));
            } else if (ch >= 'A' && ch <= 'F') {
                digit = static_cast<uint16_t>(10 + (ch - 'A'));
            } else {
                return std::unexpected(make_error("invalid hex digit in \\uXXXX escape"));
            }
            val = static_cast<uint16_t>((val << 4U) | digit);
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
                        if (!h1) {
                            return std::unexpected(std::move(h1.error()));
                        }
                        uint32_t cp = *h1;
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            if (pos_ + 2U > src_.size() || src_[pos_] != '\\' || src_[pos_ + 1U] != 'u') {
                                return std::unexpected(make_error("missing low surrogate in UTF-16 escape"));
                            }
                            pos_ += 2U;
                            auto h2 = parse_hex4();
                            if (!h2) {
                                return std::unexpected(std::move(h2.error()));
                            }
                            if (*h2 < 0xDC00U || *h2 > 0xDFFFU) {
                                return std::unexpected(make_error("invalid low surrogate in UTF-16 escape"));
                            }
                            cp = 0x10000U + (((cp - 0xD800U) << 10U) | (static_cast<uint32_t>(*h2) - 0xDC00U));
                        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                            return std::unexpected(make_error("unexpected lone low surrogate"));
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        return std::unexpected(make_error("invalid escape character"));
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected(make_error("unterminated JSON string"));
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_number() {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= src_.size()) {
            return std::unexpected(make_error("incomplete number"));
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            return std::unexpected(make_error("invalid number syntax"));
        }

        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                return std::unexpected(make_error("invalid fractional part in number"));
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }

        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                return std::unexpected(make_error("invalid exponent in number"));
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }

        double val = 0.0;
        const char* const begin = src_.data() + start;
        const char* const end = src_.data() + pos_;
        bool ok = false;
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
        const std::size_t len = static_cast<std::size_t>(end - begin);
        if (len > 0 && len < 128) {
            char buf[128]{};
            std::memcpy(buf, begin, len);
            buf[len] = '\0';
            errno = 0;
            char* end_ptr = nullptr;
            val = std::strtod(buf, &end_ptr);
            ok = (errno == 0 && end_ptr == buf + len);
        }
#else
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        ok = (ec == std::errc{} && ptr == end);
#endif
        if (!ok || !std::isfinite(val)) {
            return std::unexpected(make_error("number out of range or non-finite"));
        }
        return JsonValue{val};
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_array(std::size_t depth) {
        ++pos_; // '['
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
                return std::unexpected(make_error("unterminated array"));
            }
            if (src_[pos_] == ']') {
                ++pos_;
                return JsonValue{std::move(arr)};
            }
            if (src_[pos_] != ',') {
                return std::unexpected(make_error("expected ',' or ']' in array"));
            }
            ++pos_;
        }
    }

    [[nodiscard]] std::expected<JsonValue, std::string> parse_object(std::size_t depth) {
        ++pos_; // '{'
        JsonObject obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return JsonValue{std::move(obj)};
        }

        while (true) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                return std::unexpected(make_error("expected object key string"));
            }
            auto key = parse_string();
            if (!key) {
                return std::unexpected(std::move(key.error()));
            }
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                return std::unexpected(make_error("expected ':' after object key"));
            }
            ++pos_;
            auto val = parse_value(depth);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            obj.emplace_back(std::move(*key), std::move(*val));
            skip_ws();
            if (pos_ >= src_.size()) {
                return std::unexpected(make_error("unterminated object"));
            }
            if (src_[pos_] == '}') {
                ++pos_;
                return JsonValue{std::move(obj)};
            }
            if (src_[pos_] != ',') {
                return std::unexpected(make_error("expected ',' or '}' in object"));
            }
            ++pos_;
        }
    }
};

// ============================================================================
// Base64 Decoder
// ============================================================================

[[nodiscard]] std::expected<std::vector<uint8_t>, std::string> decode_base64(std::string_view input) {
    static constexpr std::array<int8_t, 256> kTable = []() {
        std::array<int8_t, 256> t{};
        t.fill(-1);
        for (int c = 'A'; c <= 'Z'; ++c) t[static_cast<std::size_t>(c)] = static_cast<int8_t>(c - 'A');
        for (int c = 'a'; c <= 'z'; ++c) t[static_cast<std::size_t>(c)] = static_cast<int8_t>(26 + (c - 'a'));
        for (int c = '0'; c <= '9'; ++c) t[static_cast<std::size_t>(c)] = static_cast<int8_t>(52 + (c - '0'));
        t[static_cast<std::size_t>('+')] = 62;
        t[static_cast<std::size_t>('/')] = 63;
        return t;
    }();

    std::vector<uint8_t> out;
    out.reserve((input.size() / 4U) * 3U);

    uint32_t accum = 0U;
    int bits = 0;
    bool seen_pad = false;

    for (const char ch : input) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            continue;
        }
        if (ch == '=') {
            seen_pad = true;
            continue;
        }
        if (seen_pad) {
            return std::unexpected("Base64 error: unexpected character after '=' padding");
        }
        const int8_t val = kTable[static_cast<uint8_t>(ch)];
        if (val < 0) {
            return std::unexpected("Base64 error: invalid character in payload");
        }
        accum = (accum << 6U) | static_cast<uint32_t>(val);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((accum >> static_cast<unsigned>(bits)) & 0xFFU));
        }
    }

    return out;
}

// ============================================================================
// glTF 2.0 Accessor / BufferView structures & decoding
// ============================================================================

struct GltfBufferView {
    uint32_t buffer = 0U;
    uint64_t byte_offset = 0ULL;
    uint64_t byte_length = 0ULL;
    uint64_t byte_stride = 0ULL;
};

struct GltfAccessor {
    std::optional<uint32_t> buffer_view{};
    uint64_t byte_offset = 0ULL;
    uint32_t component_type = 0U;
    uint64_t count = 0ULL;
    std::size_t num_components = 0U;
    bool normalized = false;
};

[[nodiscard]] std::expected<std::vector<uint8_t>, std::string> read_bounded_file(
    const std::filesystem::path& file_path,
    std::size_t max_bytes,
    std::string_view context) {
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(file_path, ec);
    if (!ec && fsize > static_cast<std::uintmax_t>(max_bytes)) {
        return std::unexpected(std::string{context} + ": file exceeds maximum allowed size");
    }

    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        return std::unexpected(std::string{context} + ": failed to open '" + file_path.string() + "'");
    }

    std::vector<uint8_t> out;
    if (!ec && fsize > 0U) {
        out.reserve(static_cast<std::size_t>(fsize));
    }

    std::array<char, 65536> chunk{};
    while (ifs) {
        ifs.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            const auto got_u = static_cast<std::size_t>(got);
            if (got_u > max_bytes || out.size() > max_bytes - got_u) {
                return std::unexpected(std::string{context} + ": file exceeds maximum allowed size");
            }
            const auto* raw = reinterpret_cast<const uint8_t*>(chunk.data());
            out.insert(out.end(), raw, raw + got_u);
        }
    }
    if (ifs.bad()) {
        return std::unexpected(std::string{context} + ": read error on '" + file_path.string() + "'");
    }
    return out;
}

[[nodiscard]] std::expected<std::filesystem::path, std::string> resolve_safe_external_uri(
    std::string_view uri,
    std::string_view base_dir) {
    if (uri.empty()) {
        return std::unexpected("glTF error: external buffer URI is empty");
    }
    for (const char ch : uri) {
        if (ch == '\0' || ch == ':' || ch == '\\') {
            return std::unexpected("glTF error: unsupported scheme or forbidden character in external buffer URI");
        }
    }
    if (uri.front() == '/') {
        return std::unexpected("glTF error: absolute path not allowed in external buffer URI");
    }

    const std::filesystem::path rel_path{uri};
    if (rel_path.is_absolute() || rel_path.has_root_name() || rel_path.has_root_directory()) {
        return std::unexpected("glTF error: absolute path not allowed in external buffer URI");
    }
    for (const auto& part : rel_path) {
        if (part == "..") {
            return std::unexpected("glTF error: path traversal ('..') not allowed in external buffer URI");
        }
    }

    const std::filesystem::path norm_rel = rel_path.lexically_normal();
    if (norm_rel.empty() || norm_rel == "." || norm_rel.is_absolute()) {
        return std::unexpected("glTF error: invalid external buffer URI");
    }
    for (const auto& part : norm_rel) {
        if (part == "..") {
            return std::unexpected("glTF error: normalized external buffer URI escapes base directory");
        }
    }

    std::error_code ec;
    const std::filesystem::path base_root = base_dir.empty()
        ? std::filesystem::current_path(ec)
        : std::filesystem::path{base_dir};
    if (ec) {
        return std::unexpected("glTF error: failed to resolve base directory");
    }

    const std::filesystem::path candidate = base_root / norm_rel;
    const std::filesystem::path canon_base = std::filesystem::weakly_canonical(base_root, ec);
    if (ec) {
        return std::unexpected("glTF error: failed to canonicalize base directory");
    }
    const std::filesystem::path canon_target = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) {
        return std::unexpected("glTF error: failed to canonicalize external buffer path");
    }

    const std::filesystem::path rel_check = canon_target.lexically_relative(canon_base);
    if (rel_check.empty() || rel_check == "." || rel_check.is_absolute()) {
        return std::unexpected("glTF error: external buffer path escapes base directory");
    }
    for (const auto& part : rel_check) {
        if (part == "..") {
            return std::unexpected("glTF error: external buffer path escapes base directory");
        }
    }

    return canon_target;
}

[[nodiscard]] std::size_t component_byte_size(uint32_t comp_type) noexcept {
    switch (comp_type) {
        case kCompByte:
        case kCompUByte:  return 1U;
        case kCompShort:
        case kCompUShort: return 2U;
        case kCompUInt:
        case kCompFloat:  return 4U;
        default:          return 0U;
    }
}

[[nodiscard]] std::size_t accessor_type_components(std::string_view type) noexcept {
    if (type == "SCALAR") return 1U;
    if (type == "VEC2")   return 2U;
    if (type == "VEC3")   return 3U;
    if (type == "VEC4")   return 4U;
    if (type == "MAT4")   return 16U;
    return 0U;
}

[[nodiscard]] float read_component_as_float(const uint8_t* ptr, uint32_t comp_type, bool normalized) noexcept {
    switch (comp_type) {
        case kCompFloat: {
            const float v = read_le<float>(ptr);
            return std::isfinite(v) ? v : 0.0f;
        }
        case kCompUByte: {
            const float v = static_cast<float>(read_le<uint8_t>(ptr));
            return normalized ? (v / 255.0f) : v;
        }
        case kCompByte: {
            const float v = static_cast<float>(read_le<int8_t>(ptr));
            return normalized ? std::max(v / 127.0f, -1.0f) : v;
        }
        case kCompUShort: {
            const float v = static_cast<float>(read_le<uint16_t>(ptr));
            return normalized ? (v / 65535.0f) : v;
        }
        case kCompShort: {
            const float v = static_cast<float>(read_le<int16_t>(ptr));
            return normalized ? std::max(v / 32767.0f, -1.0f) : v;
        }
        case kCompUInt:
            return static_cast<float>(read_le<uint32_t>(ptr));
        default:
            return 0.0f;
    }
}

[[nodiscard]] uint32_t read_component_as_u32(const uint8_t* ptr, uint32_t comp_type) noexcept {
    switch (comp_type) {
        case kCompUByte:  return static_cast<uint32_t>(read_le<uint8_t>(ptr));
        case kCompUShort: return static_cast<uint32_t>(read_le<uint16_t>(ptr));
        case kCompUInt:   return read_le<uint32_t>(ptr);
        case kCompByte:   return static_cast<uint32_t>(std::max<int8_t>(0, read_le<int8_t>(ptr)));
        case kCompShort:  return static_cast<uint32_t>(std::max<int16_t>(0, read_le<int16_t>(ptr)));
        default:          return 0U;
    }
}

struct AccessorView {
    const uint8_t* base = nullptr;
    std::size_t stride = 0U;
    std::size_t comp_size = 0U;
    std::size_t count = 0U;
    std::size_t num_components = 0U;
    uint32_t comp_type = 0U;
    bool normalized = false;
};

[[nodiscard]] std::expected<AccessorView, std::string> resolve_accessor(
    uint32_t acc_idx,
    const std::vector<GltfAccessor>& accessors,
    const std::vector<GltfBufferView>& buffer_views,
    const std::vector<std::vector<uint8_t>>& buffers) {
    if (acc_idx >= accessors.size()) {
        return std::unexpected("glTF error: accessor index out of range");
    }
    const auto& acc = accessors[acc_idx];
    const std::size_t csize = component_byte_size(acc.component_type);
    if (csize == 0U || acc.num_components == 0U) {
        return std::unexpected("glTF error: unsupported accessor componentType or type");
    }
    if (acc.count > static_cast<uint64_t>(kMaxAccessorCount)) {
        return std::unexpected("glTF error: accessor count exceeds safety limit");
    }
    if (!acc.buffer_view.has_value()) {
        return std::unexpected("glTF error: accessor missing required bufferView");
    }
    const std::size_t bv_idx = static_cast<std::size_t>(*acc.buffer_view);
    if (bv_idx >= buffer_views.size()) {
        return std::unexpected("glTF error: bufferView index out of range");
    }
    const auto& bv = buffer_views[bv_idx];
    if (bv.buffer >= buffers.size()) {
        return std::unexpected("glTF error: buffer index out of range");
    }
    const auto& buf = buffers[bv.buffer];
    const uint64_t buf_size = static_cast<uint64_t>(buf.size());
    if (bv.byte_offset > buf_size || bv.byte_length > buf_size - bv.byte_offset) {
        return std::unexpected("glTF error: bufferView exceeds buffer bounds");
    }
    if (acc.byte_offset > bv.byte_length) {
        return std::unexpected("glTF error: accessor byteOffset exceeds bufferView length");
    }

    const uint64_t elem_size = static_cast<uint64_t>(csize) * static_cast<uint64_t>(acc.num_components);
    const uint64_t stride = (bv.byte_stride != 0ULL) ? bv.byte_stride : elem_size;
    if (stride < elem_size || stride > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return std::unexpected("glTF error: bufferView byteStride smaller than element size");
    }

    const uint64_t start_offset = bv.byte_offset + acc.byte_offset;
    if (acc.count > 0ULL) {
        if (acc.count - 1ULL > (std::numeric_limits<uint64_t>::max() - elem_size) / stride) {
            return std::unexpected("glTF error: accessor span overflow");
        }
        const uint64_t needed = (acc.count - 1ULL) * stride + elem_size;
        if (needed > bv.byte_length - acc.byte_offset) {
            return std::unexpected("glTF error: accessor data exceeds bufferView bounds");
        }
        if (needed > buf_size - start_offset) {
            return std::unexpected("glTF error: accessor data exceeds buffer bounds");
        }
    }

    return AccessorView{
        buf.data() + static_cast<std::size_t>(start_offset),
        static_cast<std::size_t>(stride),
        csize,
        static_cast<std::size_t>(acc.count),
        acc.num_components,
        acc.component_type,
        acc.normalized
    };
}

// ============================================================================
// Matrix decomposition for glTF nodes with raw `matrix` property
// ============================================================================

[[nodiscard]] math::Quat quat_from_rot3(
    float m00, float m01, float m02,
    float m10, float m11, float m12,
    float m20, float m21, float m22) noexcept {
    const float trace = m00 + m11 + m22;
    math::Quat q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return math::Quat::normalize(q);
}

void decompose_trs(const math::Mat4& m, math::Vec3& out_t, math::Quat& out_r, math::Vec3& out_s) noexcept {
    out_t = {m.m[12], m.m[13], m.m[14]};
    math::Vec3 c0{m.m[0], m.m[1], m.m[2]};
    math::Vec3 c1{m.m[4], m.m[5], m.m[6]};
    math::Vec3 c2{m.m[8], m.m[9], m.m[10]};

    float sx = math::length(c0);
    float sy = math::length(c1);
    float sz = math::length(c2);
    if (math::dot(math::cross(c0, c1), c2) < 0.0f) {
        sx = -sx;
    }
    out_s = {sx, sy, sz};

    const math::Vec3 r0 = (std::fabs(sx) > 1e-6f) ? (c0 * (1.0f / sx)) : math::Vec3{1.0f, 0.0f, 0.0f};
    const math::Vec3 r1 = (std::fabs(sy) > 1e-6f) ? (c1 * (1.0f / sy)) : math::Vec3{0.0f, 1.0f, 0.0f};
    const math::Vec3 r2 = (std::fabs(sz) > 1e-6f) ? (c2 * (1.0f / sz)) : math::Vec3{0.0f, 0.0f, 1.0f};
    out_r = quat_from_rot3(r0.x, r1.x, r2.x, r0.y, r1.y, r2.y, r0.z, r1.z, r2.z);
}

// ============================================================================
// JSON Serialization Helpers (for GLB Exporter)
// ============================================================================

void append_json_string(std::string& out, std::string_view sv) {
    out.push_back('"');
    for (const char ch : sv) {
        switch (ch) {
            case '"':  out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: {
                const uint8_t u = static_cast<uint8_t>(ch);
                if (u < 0x20U) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out.append("\\u00");
                    out.push_back(kHex[(u >> 4U) & 0x0FU]);
                    out.push_back(kHex[u & 0x0FU]);
                } else {
                    out.push_back(ch);
                }
                break;
            }
        }
    }
    out.push_back('"');
}

void append_json_uint(std::string& out, std::size_t val) {
    std::array<char, 32> buf{};
    const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), val);
    if (ec == std::errc{}) {
        out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
    } else {
        out.push_back('0');
    }
}

void append_json_float(std::string& out, float val) {
    if (!std::isfinite(val)) {
        out.push_back('0');
        return;
    }
    if (val == 0.0f) {
        val = 0.0f; // normalize -0.0f
    }
    std::array<char, 48> buf{};
    const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), val);
    if (ec == std::errc{}) {
        out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
    } else {
        out.push_back('0');
    }
}

void append_json_float_array(std::string& out, std::span<const float> vals) {
    out.push_back('[');
    for (std::size_t i = 0U; i < vals.size(); ++i) {
        if (i > 0U) {
            out.push_back(',');
        }
        append_json_float(out, vals[i]);
    }
    out.push_back(']');
}

struct ExportBufferView {
    std::size_t byte_offset = 0U;
    std::size_t byte_length = 0U;
    uint32_t target = 0U;
};

struct ExportAccessor {
    std::size_t buffer_view = 0U;
    uint32_t component_type = kCompFloat;
    std::size_t count = 0U;
    std::string_view type{"SCALAR"};
    std::vector<float> min_vals{};
    std::vector<float> max_vals{};
};

// ============================================================================
// Weapon joint auto-detection
// ============================================================================

void detect_weapon_joints(GltfModel& model) noexcept {
    model.weapon_base_joint = -1;
    model.weapon_tip_joint = -1;
    for (std::size_t i = 0U; i < model.joints.size(); ++i) {
        const std::string_view jn = model.joints[i].name;
        if (jn == "WeaponBase" || jn == "GreatbladeBase") {
            model.weapon_base_joint = static_cast<int32_t>(i);
        } else if (jn == "WeaponTip" || jn == "GreatbladeTip") {
            model.weapon_tip_joint = static_cast<int32_t>(i);
        }
    }
}

// ============================================================================
// Procedural 3D Geometry & Animation Helpers (Shadow Hunter Factory)
// ============================================================================

struct SkinBinding {
    std::array<uint16_t, 4> joints{0U, 0U, 0U, 0U};
    math::Vec4 weights{1.0f, 0.0f, 0.0f, 0.0f};
};

[[nodiscard]] SkinBinding make_rigid_skin(uint16_t joint) noexcept {
    return SkinBinding{{joint, 0U, 0U, 0U}, {1.0f, 0.0f, 0.0f, 0.0f}};
}

[[nodiscard]] SkinBinding make_blend2_skin(uint16_t j0, float w0, uint16_t j1, float w1) noexcept {
    const float sum = w0 + w1;
    if (sum <= 1e-6f) {
        return make_rigid_skin(j0);
    }
    return SkinBinding{{j0, j1, 0U, 0U}, {w0 / sum, w1 / sum, 0.0f, 0.0f}};
}

void recompute_smooth_normals(
    MeshPrimitive& prim,
    std::size_t vert_begin,
    std::size_t idx_begin) noexcept {
    for (std::size_t i = vert_begin; i < prim.vertices.size(); ++i) {
        prim.vertices[i].normal = {0.0f, 0.0f, 0.0f};
    }
    for (std::size_t i = idx_begin; i + 2U < prim.indices.size(); i += 3U) {
        const uint32_t i0 = prim.indices[i];
        const uint32_t i1 = prim.indices[i + 1U];
        const uint32_t i2 = prim.indices[i + 2U];
        const math::Vec3 e1 = prim.vertices[i1].position - prim.vertices[i0].position;
        const math::Vec3 e2 = prim.vertices[i2].position - prim.vertices[i0].position;
        const math::Vec3 fn = math::cross(e1, e2);
        prim.vertices[i0].normal += fn;
        prim.vertices[i1].normal += fn;
        prim.vertices[i2].normal += fn;
    }
    for (std::size_t i = vert_begin; i < prim.vertices.size(); ++i) {
        prim.vertices[i].normal = math::normalize(prim.vertices[i].normal);
    }
}

template <typename SkinFn>
void add_ellipsoid(
    MeshPrimitive& prim,
    math::Vec3 center,
    math::Vec3 radii,
    uint32_t stacks,
    uint32_t slices,
    const math::Vec4& color,
    SkinFn&& skin_fn) {
    const auto base_vertex = static_cast<uint32_t>(prim.vertices.size());

    for (uint32_t st = 0U; st <= stacks; ++st) {
        const float v = static_cast<float>(st) / static_cast<float>(stacks);
        const float phi = v * math::kPi;
        const float sin_phi = std::sin(phi);
        const float cos_phi = std::cos(phi);

        for (uint32_t sl = 0U; sl <= slices; ++sl) {
            const float u = static_cast<float>(sl) / static_cast<float>(slices);
            const float theta = u * math::kTwoPi;
            const float sin_theta = std::sin(theta);
            const float cos_theta = std::cos(theta);

            const math::Vec3 unit{sin_phi * cos_theta, cos_phi, sin_phi * sin_theta};
            const math::Vec3 pos{
                center.x + unit.x * radii.x,
                center.y + unit.y * radii.y,
                center.z + unit.z * radii.z
            };
            const math::Vec3 nrm = math::normalize({
                unit.x / std::max(radii.x, 1e-4f),
                unit.y / std::max(radii.y, 1e-4f),
                unit.z / std::max(radii.z, 1e-4f)
            });

            const SkinBinding sb = skin_fn(pos, v);
            prim.vertices.push_back(SkinnedVertex{
                pos,
                nrm,
                {u, v},
                sb.joints,
                sb.weights,
                color
            });
        }
    }

    const uint32_t ring = slices + 1U;
    for (uint32_t st = 0U; st < stacks; ++st) {
        for (uint32_t sl = 0U; sl < slices; ++sl) {
            const uint32_t a = base_vertex + st * ring + sl;
            const uint32_t b = a + ring;
            const uint32_t c = b + 1U;
            const uint32_t d = a + 1U;
            prim.indices.push_back(a);
            prim.indices.push_back(d);
            prim.indices.push_back(b);

            prim.indices.push_back(d);
            prim.indices.push_back(c);
            prim.indices.push_back(b);
        }
    }
}

struct TubeRing {
    math::Vec3 center{};
    float rx = 0.1f;
    float rz = 0.1f;
    SkinBinding skin{};
};

void add_lofted_rings(
    MeshPrimitive& prim,
    std::span<const TubeRing> rings,
    uint32_t slices,
    const math::Vec4& color,
    bool cap_bottom = true,
    bool cap_top = true) {
    if (rings.size() < 2U || slices < 3U) {
        return;
    }

    const std::size_t vert_begin = prim.vertices.size();
    const std::size_t idx_begin = prim.indices.size();
    const auto base_vertex = static_cast<uint32_t>(vert_begin);

    for (std::size_t r = 0U; r < rings.size(); ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(rings.size() - 1U);
        const auto& ring = rings[r];
        for (uint32_t sl = 0U; sl <= slices; ++sl) {
            const float u = static_cast<float>(sl) / static_cast<float>(slices);
            const float theta = u * math::kTwoPi;
            const float c = std::cos(theta);
            const float s = std::sin(theta);
            const math::Vec3 pos{
                ring.center.x + c * ring.rx,
                ring.center.y,
                ring.center.z + s * ring.rz
            };
            prim.vertices.push_back(SkinnedVertex{
                pos,
                {c, 0.0f, s},
                {u, v},
                ring.skin.joints,
                ring.skin.weights,
                color
            });
        }
    }

    const uint32_t stride = slices + 1U;
    for (std::size_t r = 0U; r + 1U < rings.size(); ++r) {
        const auto row0 = base_vertex + static_cast<uint32_t>(r) * stride;
        const auto row1 = row0 + stride;
        for (uint32_t sl = 0U; sl < slices; ++sl) {
            const uint32_t a = row0 + sl;
            const uint32_t b = row0 + sl + 1U;
            const uint32_t c = row1 + sl + 1U;
            const uint32_t d = row1 + sl;
            prim.indices.push_back(a);
            prim.indices.push_back(d);
            prim.indices.push_back(b);

            prim.indices.push_back(b);
            prim.indices.push_back(d);
            prim.indices.push_back(c);
        }
    }

    if (cap_bottom) {
        const auto center_idx = static_cast<uint32_t>(prim.vertices.size());
        prim.vertices.push_back(SkinnedVertex{
            rings.front().center,
            {0.0f, -1.0f, 0.0f},
            {0.5f, 0.0f},
            rings.front().skin.joints,
            rings.front().skin.weights,
            color
        });
        for (uint32_t sl = 0U; sl < slices; ++sl) {
            prim.indices.push_back(center_idx);
            prim.indices.push_back(base_vertex + sl);
            prim.indices.push_back(base_vertex + sl + 1U);
        }
    }

    if (cap_top) {
        const auto center_idx = static_cast<uint32_t>(prim.vertices.size());
        const auto top_row = base_vertex + static_cast<uint32_t>(rings.size() - 1U) * stride;
        prim.vertices.push_back(SkinnedVertex{
            rings.back().center,
            {0.0f, 1.0f, 0.0f},
            {0.5f, 1.0f},
            rings.back().skin.joints,
            rings.back().skin.weights,
            color
        });
        for (uint32_t sl = 0U; sl < slices; ++sl) {
            prim.indices.push_back(center_idx);
            prim.indices.push_back(top_row + sl + 1U);
            prim.indices.push_back(top_row + sl);
        }
    }

    recompute_smooth_normals(prim, vert_begin, idx_begin);
}

void add_curved_horn(
    MeshPrimitive& prim,
    math::Vec3 base_pos,
    float side_sign,
    uint16_t head_joint,
    const math::Vec4& color) {
    constexpr uint32_t kSegments = 8U;
    constexpr uint32_t kSides = 8U;
    const std::size_t vert_begin = prim.vertices.size();
    const std::size_t idx_begin = prim.indices.size();
    const auto base_vertex = static_cast<uint32_t>(vert_begin);
    const SkinBinding skin = make_rigid_skin(head_joint);

    std::array<math::Vec3, kSegments + 1U> spine{};
    for (uint32_t s = 0U; s <= kSegments; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(kSegments);
        const float arch_x = side_sign * (0.04f + 0.16f * std::sin(t * math::kPi * 0.72f));
        const float arch_y = 0.24f * t + 0.07f * t * t;
        const float arch_z = -0.10f * t * t + 0.03f * t;
        spine[s] = base_pos + math::Vec3{arch_x, arch_y, arch_z};
    }

    for (uint32_t s = 0U; s <= kSegments; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(kSegments);
        const float radius = 0.034f * (1.0f - 0.88f * t);
        const math::Vec3 tangent = (s == 0U)
            ? math::normalize(spine[1] - spine[0])
            : (s == kSegments)
                ? math::normalize(spine[s] - spine[s - 1U])
                : math::normalize(spine[s + 1U] - spine[s - 1U]);
        const math::Vec3 up_ref = (std::fabs(tangent.z) < 0.9f) ? math::Vec3{0.0f, 0.0f, 1.0f} : math::Vec3{1.0f, 0.0f, 0.0f};
        const math::Vec3 binorm = math::normalize(math::cross(tangent, up_ref));
        const math::Vec3 norm = math::normalize(math::cross(binorm, tangent));

        for (uint32_t k = 0U; k <= kSides; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(kSides);
            const float ang = u * math::kTwoPi;
            const math::Vec3 radial = norm * std::cos(ang) + binorm * std::sin(ang);
            prim.vertices.push_back(SkinnedVertex{
                spine[s] + radial * radius,
                radial,
                {u, t},
                skin.joints,
                skin.weights,
                color
            });
        }
    }

    const uint32_t stride = kSides + 1U;
    for (uint32_t s = 0U; s < kSegments; ++s) {
        const uint32_t r0 = base_vertex + s * stride;
        const uint32_t r1 = r0 + stride;
        for (uint32_t k = 0U; k < kSides; ++k) {
            prim.indices.push_back(r0 + k);
            prim.indices.push_back(r0 + k + 1U);
            prim.indices.push_back(r1 + k);

            prim.indices.push_back(r0 + k + 1U);
            prim.indices.push_back(r1 + k + 1U);
            prim.indices.push_back(r1 + k);
        }
    }

    recompute_smooth_normals(prim, vert_begin, idx_begin);
}

void add_oriented_capsule(
    MeshPrimitive& prim,
    math::Vec3 p0,
    math::Vec3 p1,
    float r0,
    float r1,
    uint32_t segments,
    uint32_t slices,
    uint16_t j0,
    uint16_t j1,
    const math::Vec4& color) {
    const std::size_t vert_begin = prim.vertices.size();
    const std::size_t idx_begin = prim.indices.size();
    const auto base_vertex = static_cast<uint32_t>(vert_begin);

    const math::Vec3 axis = math::normalize(p1 - p0);
    const math::Vec3 ref = (std::fabs(axis.z) < 0.9f) ? math::Vec3{0.0f, 0.0f, 1.0f} : math::Vec3{1.0f, 0.0f, 0.0f};
    const math::Vec3 side_a = math::normalize(math::cross(axis, ref));
    const math::Vec3 side_b = math::normalize(math::cross(axis, side_a));

    for (uint32_t s = 0U; s <= segments; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(segments);
        const math::Vec3 c = math::lerp(p0, p1, t);
        const float r = math::lerp(r0, r1, t);
        const float w1 = math::smoothstep(0.15f, 0.85f, t);
        const SkinBinding sb = (j0 == j1) ? make_rigid_skin(j0) : make_blend2_skin(j0, 1.0f - w1, j1, w1);

        for (uint32_t sl = 0U; sl <= slices; ++sl) {
            const float u = static_cast<float>(sl) / static_cast<float>(slices);
            const float ang = u * math::kTwoPi;
            const math::Vec3 radial = side_a * std::cos(ang) + side_b * std::sin(ang);
            prim.vertices.push_back(SkinnedVertex{
                c + radial * r,
                radial,
                {u, t},
                sb.joints,
                sb.weights,
                color
            });
        }
    }

    const uint32_t stride = slices + 1U;
    for (uint32_t s = 0U; s < segments; ++s) {
        const uint32_t row0 = base_vertex + s * stride;
        const uint32_t row1 = row0 + stride;
        for (uint32_t sl = 0U; sl < slices; ++sl) {
            prim.indices.push_back(row0 + sl);
            prim.indices.push_back(row0 + sl + 1U);
            prim.indices.push_back(row1 + sl);

            prim.indices.push_back(row0 + sl + 1U);
            prim.indices.push_back(row1 + sl + 1U);
            prim.indices.push_back(row1 + sl);
        }
    }

    // End caps
    const auto cap0 = static_cast<uint32_t>(prim.vertices.size());
    const SkinBinding sb0 = make_rigid_skin(j0);
    prim.vertices.push_back(SkinnedVertex{p0 - axis * (r0 * 0.45f), axis * -1.0f, {0.5f, 0.0f}, sb0.joints, sb0.weights, color});
    for (uint32_t sl = 0U; sl < slices; ++sl) {
        prim.indices.push_back(cap0);
        prim.indices.push_back(base_vertex + sl + 1U);
        prim.indices.push_back(base_vertex + sl);
    }

    const auto cap1 = static_cast<uint32_t>(prim.vertices.size());
    const SkinBinding sb1 = make_rigid_skin(j1);
    const uint32_t top_row = base_vertex + segments * stride;
    prim.vertices.push_back(SkinnedVertex{p1 + axis * (r1 * 0.45f), axis, {0.5f, 1.0f}, sb1.joints, sb1.weights, color});
    for (uint32_t sl = 0U; sl < slices; ++sl) {
        prim.indices.push_back(cap1);
        prim.indices.push_back(top_row + sl);
        prim.indices.push_back(top_row + sl + 1U);
    }

    recompute_smooth_normals(prim, vert_begin, idx_begin);
}

void add_beveled_box(
    MeshPrimitive& prim,
    math::Vec3 center,
    math::Vec3 half_extents,
    uint16_t joint,
    const math::Vec4& color) {
    const SkinBinding sb = make_rigid_skin(joint);
    const std::array<math::Vec3, 6> normals{{
        { 0.0f,  0.0f,  1.0f},
        { 0.0f,  0.0f, -1.0f},
        { 1.0f,  0.0f,  0.0f},
        {-1.0f,  0.0f,  0.0f},
        { 0.0f,  1.0f,  0.0f},
        { 0.0f, -1.0f,  0.0f}
    }};
    const std::array<std::array<math::Vec3, 4>, 6> faces{{
        {{{ -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 }}},
        {{{  1, -1, -1 }, { -1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 }}},
        {{{  1, -1,  1 }, {  1, -1, -1 }, {  1,  1, -1 }, {  1,  1,  1 }}},
        {{{ -1, -1, -1 }, { -1, -1,  1 }, { -1,  1,  1 }, { -1,  1, -1 }}},
        {{{ -1,  1,  1 }, {  1,  1,  1 }, {  1,  1, -1 }, { -1,  1, -1 }}},
        {{{ -1, -1, -1 }, {  1, -1, -1 }, {  1, -1,  1 }, { -1, -1,  1 }}}
    }};
    const std::array<math::Vec2, 4> uvs{{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}}};

    for (std::size_t f = 0U; f < 6U; ++f) {
        const auto base = static_cast<uint32_t>(prim.vertices.size());
        for (std::size_t v = 0U; v < 4U; ++v) {
            const math::Vec3 p{
                center.x + faces[f][v].x * half_extents.x,
                center.y + faces[f][v].y * half_extents.y,
                center.z + faces[f][v].z * half_extents.z
            };
            prim.vertices.push_back(SkinnedVertex{p, normals[f], uvs[v], sb.joints, sb.weights, color});
        }
        prim.indices.push_back(base + 0U);
        prim.indices.push_back(base + 1U);
        prim.indices.push_back(base + 2U);
        prim.indices.push_back(base + 0U);
        prim.indices.push_back(base + 2U);
        prim.indices.push_back(base + 3U);
    }
}

void add_wavy_cloak(
    MeshPrimitive& prim,
    math::Vec3 collar_pos,
    uint16_t torso_joint,
    uint16_t cloak_joint,
    const math::Vec4& color) {
    constexpr uint32_t kRows = 12U;
    constexpr uint32_t kCols = 12U;
    constexpr float kHalfThickness = 0.012f;

    auto eval_surface = [&](float u, float v, float side_offset) -> math::Vec3 {
        const float x_half_width = math::lerp(0.24f, 0.46f, v);
        const float x_norm = u * 2.0f - 1.0f;
        const float wave = std::sin(x_norm * math::kPi * 2.5f) * (0.018f + 0.055f * v);
        const float drape_z = -0.04f - 0.22f * v - 0.08f * v * v + wave;
        const float y = collar_pos.y - 1.32f * v + 0.03f * std::cos(x_norm * math::kPi * 2.0f) * v;
        const float x = collar_pos.x + x_norm * x_half_width;
        return {x, y, collar_pos.z + drape_z + side_offset};
    };

    // Front and back shells of the cloak so both faces have clean outward normals
    for (int side = 0; side < 2; ++side) {
        const float offset_z = (side == 0) ? -kHalfThickness : kHalfThickness;
        const std::size_t vert_begin = prim.vertices.size();
        const std::size_t idx_begin = prim.indices.size();
        const auto base = static_cast<uint32_t>(vert_begin);

        for (uint32_t r = 0U; r <= kRows; ++r) {
            const float v = static_cast<float>(r) / static_cast<float>(kRows);
            const float w_cloak = math::smoothstep(0.05f, 0.45f, v);
            const SkinBinding sb = make_blend2_skin(torso_joint, 1.0f - w_cloak, cloak_joint, w_cloak);

            for (uint32_t c = 0U; c <= kCols; ++c) {
                const float u = static_cast<float>(c) / static_cast<float>(kCols);
                const math::Vec3 pos = eval_surface(u, v, offset_z);
                prim.vertices.push_back(SkinnedVertex{
                    pos,
                    {0.0f, 0.0f, (side == 0) ? -1.0f : 1.0f},
                    {u, v},
                    sb.joints,
                    sb.weights,
                    color
                });
            }
        }

        const uint32_t stride = kCols + 1U;
        for (uint32_t r = 0U; r < kRows; ++r) {
            const uint32_t row0 = base + r * stride;
            const uint32_t row1 = row0 + stride;
            for (uint32_t c = 0U; c < kCols; ++c) {
                const uint32_t a = row0 + c;
                const uint32_t b = row0 + c + 1U;
                const uint32_t d = row1 + c;
                const uint32_t e = row1 + c + 1U;
                if (side == 0) {
                    prim.indices.push_back(a);
                    prim.indices.push_back(b);
                    prim.indices.push_back(d);

                    prim.indices.push_back(b);
                    prim.indices.push_back(e);
                    prim.indices.push_back(d);
                } else {
                    prim.indices.push_back(a);
                    prim.indices.push_back(d);
                    prim.indices.push_back(b);

                    prim.indices.push_back(b);
                    prim.indices.push_back(d);
                    prim.indices.push_back(e);
                }
            }
        }
        recompute_smooth_normals(prim, vert_begin, idx_begin);
    }
}

void add_beveled_greatblade(
    MeshPrimitive& prim,
    math::Vec3 base_pos,
    float blade_length,
    uint16_t blade_joint,
    const math::Vec4& color) {
    // 6-point hexagonal/diamond beveled cross-section (sharp metallic bevels!)
    constexpr uint32_t kSections = 12U;
    constexpr uint32_t kProfile = 6U;
    const SkinBinding sb = make_rigid_skin(blade_joint);

    auto profile_point = [&](float t, uint32_t idx) -> math::Vec3 {
        // Taper sharply near the tip (t > 0.78)
        float width_scale = 1.0f - 0.14f * t;
        if (t > 0.78f) {
            const float tip_t = (t - 0.78f) / 0.22f;
            width_scale *= (1.0f - tip_t * tip_t);
        }
        const float half_w = 0.088f * std::max(width_scale, 0.02f);
        const float half_ridge = 0.036f * std::max(width_scale, 0.02f);
        const float half_z = 0.022f * std::max(1.0f - 0.65f * t, 0.08f);
        const float y = base_pos.y + 0.06f + blade_length * t;

        switch (idx) {
            case 0U: return {base_pos.x - half_w,     y, base_pos.z};
            case 1U: return {base_pos.x - half_ridge, y, base_pos.z + half_z};
            case 2U: return {base_pos.x + half_ridge, y, base_pos.z + half_z};
            case 3U: return {base_pos.x + half_w,     y, base_pos.z};
            case 4U: return {base_pos.x + half_ridge, y, base_pos.z - half_z};
            default: return {base_pos.x - half_ridge, y, base_pos.z - half_z};
        }
    };

    // Generate crisp beveled quads (flat per-facet normals so specular catches the fuller/edge!)
    for (uint32_t s = 0U; s < kSections; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(kSections);
        const float t1 = static_cast<float>(s + 1U) / static_cast<float>(kSections);

        for (uint32_t p = 0U; p < kProfile; ++p) {
            const uint32_t p_next = (p + 1U) % kProfile;
            const math::Vec3 v0 = profile_point(t0, p);
            const math::Vec3 v1 = profile_point(t0, p_next);
            const math::Vec3 v2 = profile_point(t1, p_next);
            const math::Vec3 v3 = profile_point(t1, p);
            const math::Vec3 n = math::normalize(math::cross(v1 - v0, v3 - v0));

            const auto base = static_cast<uint32_t>(prim.vertices.size());
            const float u0 = static_cast<float>(p) / static_cast<float>(kProfile);
            const float u1 = static_cast<float>(p + 1U) / static_cast<float>(kProfile);
            prim.vertices.push_back(SkinnedVertex{v0, n, {u0, t0}, sb.joints, sb.weights, color});
            prim.vertices.push_back(SkinnedVertex{v1, n, {u1, t0}, sb.joints, sb.weights, color});
            prim.vertices.push_back(SkinnedVertex{v2, n, {u1, t1}, sb.joints, sb.weights, color});
            prim.vertices.push_back(SkinnedVertex{v3, n, {u0, t1}, sb.joints, sb.weights, color});

            prim.indices.push_back(base + 0U);
            prim.indices.push_back(base + 1U);
            prim.indices.push_back(base + 2U);
            prim.indices.push_back(base + 0U);
            prim.indices.push_back(base + 2U);
            prim.indices.push_back(base + 3U);
        }
    }

    // Razor tip pyramid
    const math::Vec3 apex{base_pos.x, base_pos.y + 0.06f + blade_length + 0.05f, base_pos.z};
    for (uint32_t p = 0U; p < kProfile; ++p) {
        const uint32_t p_next = (p + 1U) % kProfile;
        const math::Vec3 v0 = profile_point(1.0f, p);
        const math::Vec3 v1 = profile_point(1.0f, p_next);
        const math::Vec3 n = math::normalize(math::cross(v1 - v0, apex - v0));
        const auto base = static_cast<uint32_t>(prim.vertices.size());
        prim.vertices.push_back(SkinnedVertex{v0, n, {0.0f, 1.0f}, sb.joints, sb.weights, color});
        prim.vertices.push_back(SkinnedVertex{v1, n, {1.0f, 1.0f}, sb.joints, sb.weights, color});
        prim.vertices.push_back(SkinnedVertex{apex, n, {0.5f, 1.0f}, sb.joints, sb.weights, color});
        prim.indices.push_back(base + 0U);
        prim.indices.push_back(base + 1U);
        prim.indices.push_back(base + 2U);
    }
}

[[nodiscard]] math::Vec4 quat_to_vec4(math::Quat q) noexcept {
    const math::Quat n = math::Quat::normalize(q);
    return {n.x, n.y, n.z, n.w};
}

[[nodiscard]] math::Quat euler_xyz(float rx_deg, float ry_deg, float rz_deg) noexcept {
    const math::Quat qx = math::Quat::from_axis_angle({1.0f, 0.0f, 0.0f}, rx_deg * math::kDegToRad);
    const math::Quat qy = math::Quat::from_axis_angle({0.0f, 1.0f, 0.0f}, ry_deg * math::kDegToRad);
    const math::Quat qz = math::Quat::from_axis_angle({0.0f, 0.0f, 1.0f}, rz_deg * math::kDegToRad);
    return math::Quat::normalize(math::Quat::multiply(math::Quat::multiply(qz, qy), qx));
}

void add_rot_channel(
    AnimationClip& clip,
    uint32_t joint_idx,
    const std::vector<float>& times,
    const std::vector<math::Quat>& rots) {
    AnimChannel ch{};
    ch.joint_index = joint_idx;
    ch.path = AnimTargetPath::Rotation;
    ch.times = times;
    ch.values.reserve(rots.size());
    for (const auto& q : rots) {
        ch.values.push_back(quat_to_vec4(q));
    }
    clip.channels.push_back(std::move(ch));
}

void add_trans_channel(
    AnimationClip& clip,
    uint32_t joint_idx,
    const std::vector<float>& times,
    const std::vector<math::Vec3>& positions) {
    AnimChannel ch{};
    ch.joint_index = joint_idx;
    ch.path = AnimTargetPath::Translation;
    ch.times = times;
    ch.values.reserve(positions.size());
    for (const auto& p : positions) {
        ch.values.push_back({p.x, p.y, p.z, 0.0f});
    }
    clip.channels.push_back(std::move(ch));
}

} // namespace

// ============================================================================
// glTF 2.0 / GLB Loader Implementation
// ============================================================================

std::expected<GltfModel, std::string> load_gltf_from_memory(
    std::span<const uint8_t> bytes,
    std::string_view base_dir) {
    if (bytes.empty()) {
        return std::unexpected("load_gltf_from_memory: input buffer is empty");
    }

    std::string_view json_view{};
    std::span<const uint8_t> glb_bin{};
    bool is_glb = false;

    if (bytes.size() >= 12U && read_le<uint32_t>(bytes.data()) == kGlbMagic) {
        is_glb = true;
        const uint32_t version = read_le<uint32_t>(bytes.data() + 4U);
        const uint32_t total_len = read_le<uint32_t>(bytes.data() + 8U);
        if (version != kGlbVersion) {
            return std::unexpected("GLB error: unsupported glTF version (expected 2)");
        }
        if (total_len < 20U || total_len > bytes.size()) {
            return std::unexpected("GLB error: declared length exceeds input buffer");
        }

        std::size_t offset = 12U;
        bool found_json = false;
        while (offset + 8U <= total_len) {
            const uint32_t chunk_len = read_le<uint32_t>(bytes.data() + offset);
            const uint32_t chunk_type = read_le<uint32_t>(bytes.data() + offset + 4U);
            offset += 8U;
            if (chunk_len > total_len - offset) {
                return std::unexpected("GLB error: chunk length exceeds container bounds");
            }
            if (chunk_type == kGlbChunkJson) {
                if (found_json) {
                    return std::unexpected("GLB error: duplicate JSON chunk");
                }
                json_view = std::string_view{
                    reinterpret_cast<const char*>(bytes.data() + offset),
                    chunk_len
                };
                found_json = true;
            } else if (chunk_type == kGlbChunkBin) {
                if (!glb_bin.empty()) {
                    return std::unexpected("GLB error: duplicate BIN chunk");
                }
                glb_bin = bytes.subspan(offset, chunk_len);
            }
            offset += chunk_len;
        }
        if (!found_json) {
            return std::unexpected("GLB error: missing JSON chunk");
        }
    } else {
        json_view = std::string_view{
            reinterpret_cast<const char*>(bytes.data()),
            bytes.size()
        };
    }

    JsonParser parser{json_view};
    auto root_res = parser.parse();
    if (!root_res) {
        return std::unexpected(std::move(root_res.error()));
    }
    const JsonValue& root = *root_res;
    if (!root.is_object()) {
        return std::unexpected("glTF error: root JSON value must be an object");
    }

    // Validate asset.version
    if (const auto* asset = root.find("asset")) {
        if (const auto* ver = asset->find("version"); ver && ver->is_string()) {
            const std::string& v = *ver->as_string();
            if (v.empty() || v[0] != '2') {
                return std::unexpected("glTF error: unsupported asset.version '" + v + "'");
            }
        }
    }

    // 1. Load buffers
    std::vector<std::vector<uint8_t>> buffers;
    if (const auto* buffers_val = root.find("buffers")) {
        const auto* arr = buffers_val->as_array();
        if (!arr) {
            return std::unexpected("glTF error: 'buffers' must be an array");
        }
        buffers.reserve(arr->size());
        for (std::size_t i = 0U; i < arr->size(); ++i) {
            const auto& bobj = (*arr)[i];
            const auto* uri_val = bobj.find("uri");
            if (!uri_val || !uri_val->is_string()) {
                if (is_glb && i == 0U && !glb_bin.empty()) {
                    buffers.emplace_back(glb_bin.begin(), glb_bin.end());
                } else {
                    return std::unexpected("glTF error: buffer missing uri and no GLB BIN chunk available");
                }
            } else {
                const std::string_view uri = *uri_val->as_string();
                if (uri.starts_with("data:")) {
                    const std::size_t marker = uri.find(";base64,");
                    if (marker == std::string_view::npos) {
                        return std::unexpected("glTF error: data URI must be base64-encoded");
                    }
                    auto decoded = decode_base64(uri.substr(marker + 8U));
                    if (!decoded) {
                        return std::unexpected(std::move(decoded.error()));
                    }
                    buffers.push_back(std::move(*decoded));
                } else {
                    auto safe_path = resolve_safe_external_uri(uri, base_dir);
                    if (!safe_path) {
                        return std::unexpected(std::move(safe_path.error()));
                    }
                    auto data = read_bounded_file(*safe_path, kMaxExternalBufferBytes, "glTF error (external buffer)");
                    if (!data) {
                        return std::unexpected(std::move(data.error()));
                    }
                    buffers.push_back(std::move(*data));
                }
            }
        }
    }

    // 2. Parse bufferViews
    std::vector<GltfBufferView> buffer_views;
    if (const auto* bv_val = root.find("bufferViews")) {
        const auto* arr = bv_val->as_array();
        if (!arr) {
            return std::unexpected("glTF error: 'bufferViews' must be an array");
        }
        buffer_views.reserve(arr->size());
        for (const auto& item : *arr) {
            GltfBufferView bv{};
            const auto* b_idx = item.find("buffer");
            const auto* b_len = item.find("byteLength");
            if (!b_idx || !b_len || !b_idx->as_u32() || !b_len->as_u32()) {
                return std::unexpected("glTF error: bufferView missing 'buffer' or 'byteLength'");
            }
            bv.buffer = *b_idx->as_u32();
            bv.byte_length = static_cast<uint64_t>(*b_len->as_u32());
            if (const auto* bo = item.find("byteOffset")) {
                if (!bo->as_u32()) {
                    return std::unexpected("glTF error: invalid bufferView byteOffset");
                }
                bv.byte_offset = static_cast<uint64_t>(*bo->as_u32());
            }
            if (const auto* bs = item.find("byteStride")) {
                if (!bs->as_u32()) {
                    return std::unexpected("glTF error: invalid bufferView byteStride");
                }
                bv.byte_stride = static_cast<uint64_t>(*bs->as_u32());
            }
            buffer_views.push_back(bv);
        }
    }

    // 3. Parse accessors
    std::vector<GltfAccessor> accessors;
    if (const auto* acc_val = root.find("accessors")) {
        const auto* arr = acc_val->as_array();
        if (!arr) {
            return std::unexpected("glTF error: 'accessors' must be an array");
        }
        accessors.reserve(arr->size());
        for (const auto& item : *arr) {
            GltfAccessor acc{};
            const auto* ct = item.find("componentType");
            const auto* cnt = item.find("count");
            const auto* tp = item.find("type");
            if (!ct || !cnt || !tp || !ct->as_u32() || !cnt->as_u32() || !tp->is_string()) {
                return std::unexpected("glTF error: accessor missing required fields");
            }
            acc.component_type = *ct->as_u32();
            acc.count = static_cast<uint64_t>(*cnt->as_u32());
            if (acc.count > static_cast<uint64_t>(kMaxAccessorCount)) {
                return std::unexpected("glTF error: accessor count exceeds safety limit");
            }
            acc.num_components = accessor_type_components(*tp->as_string());
            if (acc.num_components == 0U) {
                return std::unexpected("glTF error: unsupported accessor type '" + *tp->as_string() + "'");
            }
            if (const auto* bv_field = item.find("bufferView")) {
                const auto bv_u32 = bv_field->as_u32();
                if (!bv_u32) {
                    return std::unexpected("glTF error: invalid accessor bufferView index");
                }
                acc.buffer_view = *bv_u32;
            }
            if (const auto* bo = item.find("byteOffset")) {
                if (!bo->as_u32()) {
                    return std::unexpected("glTF error: invalid accessor byteOffset");
                }
                acc.byte_offset = static_cast<uint64_t>(*bo->as_u32());
            }
            if (const auto* norm = item.find("normalized"); norm && norm->as_bool()) {
                acc.normalized = *norm->as_bool();
            }
            accessors.push_back(acc);
        }
    }

    GltfModel model{};

    // Extract scene name if available
    if (const auto* scenes_val = root.find("scenes"); scenes_val && scenes_val->is_array()) {
        const auto& scenes = *scenes_val->as_array();
        std::size_t scene_idx = 0U;
        if (const auto* s = root.find("scene"); s && s->as_u32() && *s->as_u32() < scenes.size()) {
            scene_idx = *s->as_u32();
        }
        if (!scenes.empty()) {
            if (const auto* n = scenes[scene_idx].find("name"); n && n->is_string()) {
                model.name = *n->as_string();
            }
        }
    }

    // 4. Parse materials
    if (const auto* mats_val = root.find("materials"); mats_val && mats_val->is_array()) {
        const auto& arr = *mats_val->as_array();
        model.materials.reserve(arr.size());
        for (const auto& item : arr) {
            PbrMaterial mat{};
            mat.base_color = {1.0f, 1.0f, 1.0f, 1.0f};
            mat.metallic = 1.0f;
            mat.roughness = 1.0f;
            mat.emissive = {0.0f, 0.0f, 0.0f};
            mat.rim_mask = 1.0f;

            if (const auto* n = item.find("name"); n && n->is_string()) {
                mat.name = *n->as_string();
            }
            if (const auto* pbr = item.find("pbrMetallicRoughness"); pbr && pbr->is_object()) {
                if (const auto* bc = pbr->find("baseColorFactor"); bc && bc->is_array()) {
                    const auto& a = *bc->as_array();
                    if (a.size() >= 4U) {
                        mat.base_color = {
                            a[0].as_float().value_or(1.0f),
                            a[1].as_float().value_or(1.0f),
                            a[2].as_float().value_or(1.0f),
                            a[3].as_float().value_or(1.0f)
                        };
                    }
                }
                if (const auto* mf = pbr->find("metallicFactor"); mf && mf->as_float()) {
                    mat.metallic = *mf->as_float();
                }
                if (const auto* rf = pbr->find("roughnessFactor"); rf && rf->as_float()) {
                    mat.roughness = *rf->as_float();
                }
            }
            if (const auto* ef = item.find("emissiveFactor"); ef && ef->is_array()) {
                const auto& a = *ef->as_array();
                if (a.size() >= 3U) {
                    mat.emissive = {
                        a[0].as_float().value_or(0.0f),
                        a[1].as_float().value_or(0.0f),
                        a[2].as_float().value_or(0.0f)
                    };
                }
            }
            if (const auto* ext = item.find("extensions"); ext && ext->is_object()) {
                if (const auto* es_ext = ext->find("KHR_materials_emissive_strength"); es_ext && es_ext->is_object()) {
                    if (const auto* strength = es_ext->find("emissiveStrength"); strength && strength->as_float()) {
                        mat.emissive *= *strength->as_float();
                    }
                }
            }
            if (const auto* extras = item.find("extras"); extras && extras->is_object()) {
                if (const auto* rm = extras->find("umbraRimMask"); rm && rm->as_float()) {
                    mat.rim_mask = *rm->as_float();
                }
            }
            model.materials.push_back(std::move(mat));
        }
    }
    if (model.materials.empty()) {
        model.materials.push_back(PbrMaterial{});
    }

    // 5. Parse meshes & primitives
    if (const auto* meshes_val = root.find("meshes"); meshes_val && meshes_val->is_array()) {
        const auto& meshes = *meshes_val->as_array();
        for (const auto& mesh_obj : meshes) {
            if (model.name.empty()) {
                if (const auto* n = mesh_obj.find("name"); n && n->is_string()) {
                    model.name = *n->as_string();
                }
            }
            const auto* prims_val = mesh_obj.find("primitives");
            if (!prims_val || !prims_val->is_array()) {
                continue;
            }
            for (const auto& pobj : *prims_val->as_array()) {
                if (const auto* mode = pobj.find("mode"); mode && mode->as_u32() && *mode->as_u32() != 4U) {
                    return std::unexpected("glTF error: only TRIANGLES primitive mode (4) is supported");
                }
                const auto* attrs = pobj.find("attributes");
                if (!attrs || !attrs->is_object()) {
                    return std::unexpected("glTF error: primitive missing 'attributes'");
                }
                const auto* pos_attr = attrs->find("POSITION");
                if (!pos_attr || !pos_attr->as_u32()) {
                    return std::unexpected("glTF error: primitive missing 'POSITION' attribute");
                }

                auto pos_view = resolve_accessor(*pos_attr->as_u32(), accessors, buffer_views, buffers);
                if (!pos_view) {
                    return std::unexpected(std::move(pos_view.error()));
                }
                if (pos_view->num_components != 3U) {
                    return std::unexpected("glTF error: POSITION accessor must be VEC3");
                }

                MeshPrimitive prim{};
                prim.vertices.resize(pos_view->count);
                if (const auto* mat_idx = pobj.find("material")) {
                    const auto mi = mat_idx->as_u32();
                    if (!mi || static_cast<std::size_t>(*mi) >= model.materials.size()) {
                        return std::unexpected("glTF error: primitive material index out of range");
                    }
                    prim.material_index = static_cast<int32_t>(*mi);
                } else {
                    prim.material_index = 0;
                }

                for (std::size_t v = 0U; v < pos_view->count; ++v) {
                    if (pos_view->base != nullptr) {
                        const uint8_t* p = pos_view->base + v * pos_view->stride;
                        prim.vertices[v].position = {
                            read_component_as_float(p + 0U * pos_view->comp_size, pos_view->comp_type, pos_view->normalized),
                            read_component_as_float(p + 1U * pos_view->comp_size, pos_view->comp_type, pos_view->normalized),
                            read_component_as_float(p + 2U * pos_view->comp_size, pos_view->comp_type, pos_view->normalized)
                        };
                    }
                }

                bool has_normals = false;
                if (const auto* nrm_attr = attrs->find("NORMAL"); nrm_attr && nrm_attr->as_u32()) {
                    auto nrm_view = resolve_accessor(*nrm_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!nrm_view) {
                        return std::unexpected(std::move(nrm_view.error()));
                    }
                    if (nrm_view->num_components != 3U || nrm_view->count != pos_view->count) {
                        return std::unexpected("glTF error: NORMAL accessor count/type mismatch");
                    }
                    has_normals = true;
                    for (std::size_t v = 0U; v < nrm_view->count; ++v) {
                        if (nrm_view->base != nullptr) {
                            const uint8_t* p = nrm_view->base + v * nrm_view->stride;
                            prim.vertices[v].normal = math::normalize({
                                read_component_as_float(p + 0U * nrm_view->comp_size, nrm_view->comp_type, nrm_view->normalized),
                                read_component_as_float(p + 1U * nrm_view->comp_size, nrm_view->comp_type, nrm_view->normalized),
                                read_component_as_float(p + 2U * nrm_view->comp_size, nrm_view->comp_type, nrm_view->normalized)
                            });
                        }
                    }
                }

                if (const auto* uv_attr = attrs->find("TEXCOORD_0"); uv_attr && uv_attr->as_u32()) {
                    auto uv_view = resolve_accessor(*uv_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!uv_view) {
                        return std::unexpected(std::move(uv_view.error()));
                    }
                    if (uv_view->num_components != 2U || uv_view->count != pos_view->count) {
                        return std::unexpected("glTF error: TEXCOORD_0 accessor count/type mismatch");
                    }
                    const bool norm_uv = uv_view->normalized || uv_view->comp_type != kCompFloat;
                    for (std::size_t v = 0U; v < uv_view->count; ++v) {
                        if (uv_view->base != nullptr) {
                            const uint8_t* p = uv_view->base + v * uv_view->stride;
                            prim.vertices[v].uv = {
                                read_component_as_float(p + 0U * uv_view->comp_size, uv_view->comp_type, norm_uv),
                                read_component_as_float(p + 1U * uv_view->comp_size, uv_view->comp_type, norm_uv)
                            };
                        }
                    }
                }

                if (const auto* j_attr = attrs->find("JOINTS_0"); j_attr && j_attr->as_u32()) {
                    auto j_view = resolve_accessor(*j_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!j_view) {
                        return std::unexpected(std::move(j_view.error()));
                    }
                    if (j_view->num_components != 4U || j_view->count != pos_view->count) {
                        return std::unexpected("glTF error: JOINTS_0 accessor count/type mismatch");
                    }
                    for (std::size_t v = 0U; v < j_view->count; ++v) {
                        if (j_view->base != nullptr) {
                            const uint8_t* p = j_view->base + v * j_view->stride;
                            for (std::size_t k = 0U; k < 4U; ++k) {
                                prim.vertices[v].joints[k] = static_cast<uint16_t>(
                                    read_component_as_u32(p + k * j_view->comp_size, j_view->comp_type));
                            }
                        }
                    }
                }

                if (const auto* w_attr = attrs->find("WEIGHTS_0"); w_attr && w_attr->as_u32()) {
                    auto w_view = resolve_accessor(*w_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!w_view) {
                        return std::unexpected(std::move(w_view.error()));
                    }
                    if (w_view->num_components != 4U || w_view->count != pos_view->count) {
                        return std::unexpected("glTF error: WEIGHTS_0 accessor count/type mismatch");
                    }
                    const bool norm_w = w_view->normalized || w_view->comp_type != kCompFloat;
                    for (std::size_t v = 0U; v < w_view->count; ++v) {
                        if (w_view->base != nullptr) {
                            const uint8_t* p = w_view->base + v * w_view->stride;
                            math::Vec4 w{
                                read_component_as_float(p + 0U * w_view->comp_size, w_view->comp_type, norm_w),
                                read_component_as_float(p + 1U * w_view->comp_size, w_view->comp_type, norm_w),
                                read_component_as_float(p + 2U * w_view->comp_size, w_view->comp_type, norm_w),
                                read_component_as_float(p + 3U * w_view->comp_size, w_view->comp_type, norm_w)
                            };
                            const float sum = w.x + w.y + w.z + w.w;
                            if (sum > 1e-6f) {
                                w = w * (1.0f / sum);
                            } else {
                                w = {1.0f, 0.0f, 0.0f, 0.0f};
                            }
                            prim.vertices[v].weights = w;
                        }
                    }
                }

                if (const auto* c_attr = attrs->find("COLOR_0"); c_attr && c_attr->as_u32()) {
                    auto c_view = resolve_accessor(*c_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!c_view) {
                        return std::unexpected(std::move(c_view.error()));
                    }
                    if ((c_view->num_components != 3U && c_view->num_components != 4U) || c_view->count != pos_view->count) {
                        return std::unexpected("glTF error: COLOR_0 accessor count/type mismatch");
                    }
                    const bool norm_c = c_view->normalized || c_view->comp_type != kCompFloat;
                    for (std::size_t v = 0U; v < c_view->count; ++v) {
                        if (c_view->base != nullptr) {
                            const uint8_t* p = c_view->base + v * c_view->stride;
                            prim.vertices[v].color = {
                                read_component_as_float(p + 0U * c_view->comp_size, c_view->comp_type, norm_c),
                                read_component_as_float(p + 1U * c_view->comp_size, c_view->comp_type, norm_c),
                                read_component_as_float(p + 2U * c_view->comp_size, c_view->comp_type, norm_c),
                                (c_view->num_components == 4U)
                                    ? read_component_as_float(p + 3U * c_view->comp_size, c_view->comp_type, norm_c)
                                    : 1.0f
                            };
                        }
                    }
                }

                if (const auto* idx_attr = pobj.find("indices"); idx_attr && idx_attr->as_u32()) {
                    auto idx_view = resolve_accessor(*idx_attr->as_u32(), accessors, buffer_views, buffers);
                    if (!idx_view) {
                        return std::unexpected(std::move(idx_view.error()));
                    }
                    if (idx_view->num_components != 1U) {
                        return std::unexpected("glTF error: indices accessor must be SCALAR");
                    }
                    prim.indices.resize(idx_view->count);
                    for (std::size_t k = 0U; k < idx_view->count; ++k) {
                        const uint32_t idx = (idx_view->base != nullptr)
                            ? read_component_as_u32(idx_view->base + k * idx_view->stride, idx_view->comp_type)
                            : 0U;
                        if (idx >= prim.vertices.size()) {
                            return std::unexpected("glTF error: primitive vertex index out of range");
                        }
                        prim.indices[k] = idx;
                    }
                } else {
                    prim.indices.resize(prim.vertices.size());
                    for (std::size_t k = 0U; k < prim.vertices.size(); ++k) {
                        prim.indices[k] = static_cast<uint32_t>(k);
                    }
                }

                if (!has_normals) {
                    recompute_smooth_normals(prim, 0U, 0U);
                }

                model.primitives.push_back(std::move(prim));
            }
        }
    }

    // 6. Parse nodes
    struct ParsedNode {
        std::string name{};
        int32_t parent = -1;
        math::Vec3 translation{};
        math::Quat rotation = math::Quat::identity();
        math::Vec3 scale{1.0f, 1.0f, 1.0f};
    };

    std::vector<ParsedNode> nodes;
    if (const auto* nodes_val = root.find("nodes"); nodes_val && nodes_val->is_array()) {
        const auto& arr = *nodes_val->as_array();
        nodes.resize(arr.size());
        for (std::size_t i = 0U; i < arr.size(); ++i) {
            const auto& nobj = arr[i];
            if (const auto* n = nobj.find("name"); n && n->is_string()) {
                nodes[i].name = *n->as_string();
            }
            if (const auto* mat_val = nobj.find("matrix"); mat_val && mat_val->is_array() && mat_val->as_array()->size() == 16U) {
                math::Mat4 m{};
                const auto& ma = *mat_val->as_array();
                for (std::size_t k = 0U; k < 16U; ++k) {
                    m.m[k] = ma[k].as_float().value_or(m.m[k]);
                }
                decompose_trs(m, nodes[i].translation, nodes[i].rotation, nodes[i].scale);
            } else {
                if (const auto* t = nobj.find("translation"); t && t->is_array() && t->as_array()->size() >= 3U) {
                    const auto& ta = *t->as_array();
                    nodes[i].translation = {
                        ta[0].as_float().value_or(0.0f),
                        ta[1].as_float().value_or(0.0f),
                        ta[2].as_float().value_or(0.0f)
                    };
                }
                if (const auto* r = nobj.find("rotation"); r && r->is_array() && r->as_array()->size() >= 4U) {
                    const auto& ra = *r->as_array();
                    nodes[i].rotation = math::Quat::normalize({
                        ra[0].as_float().value_or(0.0f),
                        ra[1].as_float().value_or(0.0f),
                        ra[2].as_float().value_or(0.0f),
                        ra[3].as_float().value_or(1.0f)
                    });
                }
                if (const auto* s = nobj.find("scale"); s && s->is_array() && s->as_array()->size() >= 3U) {
                    const auto& sa = *s->as_array();
                    nodes[i].scale = {
                        sa[0].as_float().value_or(1.0f),
                        sa[1].as_float().value_or(1.0f),
                        sa[2].as_float().value_or(1.0f)
                    };
                }
            }
            if (const auto* ch_val = nobj.find("children"); ch_val && ch_val->is_array()) {
                for (const auto& c : *ch_val->as_array()) {
                    if (const auto c_idx = c.as_u32(); c_idx && *c_idx < nodes.size()) {
                        nodes[*c_idx].parent = static_cast<int32_t>(i);
                    }
                }
            }
        }
    }

    // 7. Parse skins
    std::vector<int32_t> node_to_joint(nodes.size(), -1);
    if (const auto* skins_val = root.find("skins"); skins_val && skins_val->is_array() && !skins_val->as_array()->empty()) {
        const auto& skin_obj = (*skins_val->as_array())[0];
        const auto* joints_val = skin_obj.find("joints");
        if (!joints_val || !joints_val->is_array()) {
            return std::unexpected("glTF error: skin missing 'joints' array");
        }
        const auto& j_arr = *joints_val->as_array();
        if (j_arr.size() > kMaxSkinJoints) {
            return std::unexpected("glTF error: skin exceeds kMaxSkinJoints limit");
        }

        std::vector<uint32_t> joint_nodes;
        joint_nodes.reserve(j_arr.size());
        for (std::size_t ji = 0U; ji < j_arr.size(); ++ji) {
            const auto n_idx = j_arr[ji].as_u32();
            if (!n_idx || *n_idx >= nodes.size()) {
                return std::unexpected("glTF error: skin joint references invalid node");
            }
            joint_nodes.push_back(*n_idx);
            node_to_joint[*n_idx] = static_cast<int32_t>(ji);
        }

        model.joints.resize(joint_nodes.size());
        for (std::size_t ji = 0U; ji < joint_nodes.size(); ++ji) {
            const auto& pn = nodes[joint_nodes[ji]];
            auto& sj = model.joints[ji];
            sj.name = pn.name;
            sj.parent = (pn.parent >= 0) ? node_to_joint[static_cast<std::size_t>(pn.parent)] : -1;
            sj.bind_translation = pn.translation;
            sj.bind_rotation = pn.rotation;
            sj.bind_scale = pn.scale;
        }

        if (const auto* ibm_val = skin_obj.find("inverseBindMatrices"); ibm_val && ibm_val->as_u32()) {
            auto ibm_view = resolve_accessor(*ibm_val->as_u32(), accessors, buffer_views, buffers);
            if (!ibm_view) {
                return std::unexpected(std::move(ibm_view.error()));
            }
            if (ibm_view->num_components != 16U || ibm_view->count < model.joints.size()) {
                return std::unexpected("glTF error: inverseBindMatrices accessor type/count mismatch");
            }
            for (std::size_t ji = 0U; ji < model.joints.size(); ++ji) {
                if (ibm_view->base != nullptr) {
                    const uint8_t* p = ibm_view->base + ji * ibm_view->stride;
                    for (std::size_t k = 0U; k < 16U; ++k) {
                        model.joints[ji].inverse_bind_matrix.m[k] = read_component_as_float(
                            p + k * ibm_view->comp_size, ibm_view->comp_type, ibm_view->normalized);
                    }
                }
            }
        } else {
            // Compute inverse bind matrices from bind-pose hierarchy
            std::vector<math::Mat4> world_mats(model.joints.size(), math::Mat4::identity());
            std::vector<uint8_t> computed(model.joints.size(), 0U);
            auto compute_world = [&](auto&& self, std::size_t ji, std::size_t depth) -> math::Mat4 {
                if (computed[ji] != 0U || depth > model.joints.size()) {
                    return world_mats[ji];
                }
                const auto& j = model.joints[ji];
                const math::Mat4 local = math::Mat4::from_trs(j.bind_translation, j.bind_rotation, j.bind_scale);
                world_mats[ji] = (j.parent >= 0)
                    ? math::Mat4::multiply(self(self, static_cast<std::size_t>(j.parent), depth + 1U), local)
                    : local;
                computed[ji] = 1U;
                return world_mats[ji];
            };
            for (std::size_t ji = 0U; ji < model.joints.size(); ++ji) {
                model.joints[ji].inverse_bind_matrix = math::Mat4::inverse_affine(compute_world(compute_world, ji, 0U));
            }
        }
    }

    detect_weapon_joints(model);

    // 8. Parse animations
    if (const auto* anims_val = root.find("animations"); anims_val && anims_val->is_array()) {
        const auto& anims = *anims_val->as_array();
        model.clips.reserve(anims.size());
        for (std::size_t ai = 0U; ai < anims.size(); ++ai) {
            const auto& aobj = anims[ai];
            AnimationClip clip{};
            if (const auto* n = aobj.find("name"); n && n->is_string() && !n->as_string()->empty()) {
                clip.name = *n->as_string();
            } else {
                clip.name = "clip_" + std::to_string(ai);
            }

            const auto* samplers_val = aobj.find("samplers");
            const auto* channels_val = aobj.find("channels");
            if (!samplers_val || !samplers_val->is_array() || !channels_val || !channels_val->is_array()) {
                model.clips.push_back(std::move(clip));
                continue;
            }
            const auto& samplers = *samplers_val->as_array();
            const auto& channels = *channels_val->as_array();

            for (const auto& cobj : channels) {
                const auto* s_idx_val = cobj.find("sampler");
                const auto* target_val = cobj.find("target");
                if (!s_idx_val || !s_idx_val->as_u32() || !target_val || !target_val->is_object()) {
                    continue;
                }
                const uint32_t s_idx = *s_idx_val->as_u32();
                if (s_idx >= samplers.size()) {
                    return std::unexpected("glTF error: animation channel references invalid sampler");
                }
                const auto* node_val = target_val->find("node");
                const auto* path_val = target_val->find("path");
                if (!node_val || !node_val->as_u32() || !path_val || !path_val->is_string()) {
                    continue;
                }
                const uint32_t target_node = *node_val->as_u32();
                if (target_node >= node_to_joint.size() || node_to_joint[target_node] < 0) {
                    continue;
                }

                AnimTargetPath target_path = AnimTargetPath::Rotation;
                std::size_t expected_comps = 4U;
                const std::string_view pstr = *path_val->as_string();
                if (pstr == "translation") {
                    target_path = AnimTargetPath::Translation;
                    expected_comps = 3U;
                } else if (pstr == "rotation") {
                    target_path = AnimTargetPath::Rotation;
                    expected_comps = 4U;
                } else if (pstr == "scale") {
                    target_path = AnimTargetPath::Scale;
                    expected_comps = 3U;
                } else {
                    continue; // e.g., morph weights
                }

                const auto& sobj = samplers[s_idx];
                const auto* in_val = sobj.find("input");
                const auto* out_val = sobj.find("output");
                if (!in_val || !in_val->as_u32() || !out_val || !out_val->as_u32()) {
                    return std::unexpected("glTF error: animation sampler missing input/output");
                }

                bool is_cubic = false;
                if (const auto* interp = sobj.find("interpolation"); interp && interp->is_string()) {
                    is_cubic = (*interp->as_string() == "CUBICSPLINE");
                }

                auto in_view = resolve_accessor(*in_val->as_u32(), accessors, buffer_views, buffers);
                if (!in_view) {
                    return std::unexpected(std::move(in_view.error()));
                }
                auto out_view = resolve_accessor(*out_val->as_u32(), accessors, buffer_views, buffers);
                if (!out_view) {
                    return std::unexpected(std::move(out_view.error()));
                }
                if (in_view->num_components != 1U || out_view->num_components != expected_comps) {
                    return std::unexpected("glTF error: animation sampler accessor component mismatch");
                }
                const uint64_t required_out = is_cubic
                    ? (static_cast<uint64_t>(in_view->count) * 3ULL)
                    : static_cast<uint64_t>(in_view->count);
                if (static_cast<uint64_t>(out_view->count) < required_out) {
                    return std::unexpected("glTF error: animation output accessor too short");
                }

                AnimChannel ch{};
                ch.joint_index = static_cast<uint32_t>(node_to_joint[target_node]);
                ch.path = target_path;
                ch.times.resize(in_view->count);
                ch.values.resize(in_view->count);

                const bool norm_out = out_view->normalized ||
                    (target_path == AnimTargetPath::Rotation && out_view->comp_type != kCompFloat);

                for (std::size_t k = 0U; k < in_view->count; ++k) {
                    const float t = (in_view->base != nullptr)
                        ? read_component_as_float(in_view->base + k * in_view->stride, in_view->comp_type, in_view->normalized)
                        : 0.0f;
                    ch.times[k] = t;
                    clip.duration = std::max(clip.duration, t);

                    const std::size_t out_k = is_cubic ? (k * 3U + 1U) : k;
                    if (out_view->base != nullptr) {
                        const uint8_t* p = out_view->base + out_k * out_view->stride;
                        const float x = read_component_as_float(p + 0U * out_view->comp_size, out_view->comp_type, norm_out);
                        const float y = read_component_as_float(p + 1U * out_view->comp_size, out_view->comp_type, norm_out);
                        const float z = read_component_as_float(p + 2U * out_view->comp_size, out_view->comp_type, norm_out);
                        if (expected_comps == 4U) {
                            const float w = read_component_as_float(p + 3U * out_view->comp_size, out_view->comp_type, norm_out);
                            const math::Quat q = math::Quat::normalize({x, y, z, w});
                            ch.values[k] = {q.x, q.y, q.z, q.w};
                        } else {
                            ch.values[k] = {x, y, z, 0.0f};
                        }
                    }
                }
                clip.channels.push_back(std::move(ch));
            }
            model.clips.push_back(std::move(clip));
        }
    }

    return model;
}

std::expected<GltfModel, std::string> load_gltf_file(const std::string& path) {
    if (path.empty()) {
        return std::unexpected("load_gltf_file: empty path");
    }

    auto bytes = read_bounded_file(std::filesystem::path{path}, kMaxExternalBufferBytes, "load_gltf_file");
    if (!bytes) {
        return std::unexpected(std::move(bytes.error()));
    }

    const std::filesystem::path p{path};
    const std::string base_dir = p.parent_path().string();
    return load_gltf_from_memory(*bytes, base_dir);
}

// ============================================================================
// GLB 2.0 Exporter Implementation (Khronos-compliant)
// ============================================================================

std::expected<std::vector<uint8_t>, std::string> export_glb(const GltfModel& model) {
    if (model.joints.size() > kMaxSkinJoints) {
        return std::unexpected("export_glb: joint count exceeds kMaxSkinJoints");
    }

    std::vector<uint8_t> bin;
    std::vector<ExportBufferView> bvs;
    std::vector<ExportAccessor> accs;

    auto push_bv = [&](std::size_t byte_offset, std::size_t byte_length, uint32_t target) -> std::size_t {
        const std::size_t idx = bvs.size();
        bvs.push_back(ExportBufferView{byte_offset, byte_length, target});
        return idx;
    };

    auto push_acc = [&](ExportAccessor acc) -> std::size_t {
        const std::size_t idx = accs.size();
        accs.push_back(std::move(acc));
        return idx;
    };

    struct PrimAccessors {
        std::size_t pos = 0U;
        std::size_t nrm = 0U;
        std::size_t uv = 0U;
        std::size_t joints = 0U;
        std::size_t weights = 0U;
        std::size_t color = 0U;
        std::size_t indices = 0U;
        int32_t material = 0;
    };

    std::vector<PrimAccessors> prim_accs;
    prim_accs.reserve(model.primitives.size());

    for (const auto& prim : model.primitives) {
        if (prim.vertices.empty() || prim.indices.empty()) {
            return std::unexpected("export_glb: primitive has empty vertices or indices");
        }
        PrimAccessors pa{};
        pa.material = prim.material_index;

        // POSITION (+ required min/max)
        align_buffer(bin, 4U, 0x00U);
        const std::size_t pos_off = bin.size();
        math::Vec3 pmin{
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()
        };
        math::Vec3 pmax{
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()
        };
        for (const auto& v : prim.vertices) {
            append_le<float>(bin, v.position.x);
            append_le<float>(bin, v.position.y);
            append_le<float>(bin, v.position.z);
            pmin.x = std::min(pmin.x, v.position.x);
            pmin.y = std::min(pmin.y, v.position.y);
            pmin.z = std::min(pmin.z, v.position.z);
            pmax.x = std::max(pmax.x, v.position.x);
            pmax.y = std::max(pmax.y, v.position.y);
            pmax.z = std::max(pmax.z, v.position.z);
        }
        const std::size_t pos_bv = push_bv(pos_off, bin.size() - pos_off, kTargetArrayBuffer);
        pa.pos = push_acc(ExportAccessor{
            pos_bv, kCompFloat, prim.vertices.size(), "VEC3",
            {pmin.x, pmin.y, pmin.z}, {pmax.x, pmax.y, pmax.z}
        });

        // NORMAL
        align_buffer(bin, 4U, 0x00U);
        const std::size_t nrm_off = bin.size();
        for (const auto& v : prim.vertices) {
            const math::Vec3 n = math::normalize(v.normal);
            append_le<float>(bin, n.x);
            append_le<float>(bin, n.y);
            append_le<float>(bin, n.z);
        }
        const std::size_t nrm_bv = push_bv(nrm_off, bin.size() - nrm_off, kTargetArrayBuffer);
        pa.nrm = push_acc(ExportAccessor{nrm_bv, kCompFloat, prim.vertices.size(), "VEC3", {}, {}});

        // TEXCOORD_0
        align_buffer(bin, 4U, 0x00U);
        const std::size_t uv_off = bin.size();
        for (const auto& v : prim.vertices) {
            append_le<float>(bin, v.uv.x);
            append_le<float>(bin, v.uv.y);
        }
        const std::size_t uv_bv = push_bv(uv_off, bin.size() - uv_off, kTargetArrayBuffer);
        pa.uv = push_acc(ExportAccessor{uv_bv, kCompFloat, prim.vertices.size(), "VEC2", {}, {}});

        // JOINTS_0 (UNSIGNED_SHORT VEC4)
        align_buffer(bin, 4U, 0x00U);
        const std::size_t j_off = bin.size();
        for (const auto& v : prim.vertices) {
            append_le<uint16_t>(bin, v.joints[0]);
            append_le<uint16_t>(bin, v.joints[1]);
            append_le<uint16_t>(bin, v.joints[2]);
            append_le<uint16_t>(bin, v.joints[3]);
        }
        const std::size_t j_bv = push_bv(j_off, bin.size() - j_off, kTargetArrayBuffer);
        pa.joints = push_acc(ExportAccessor{j_bv, kCompUShort, prim.vertices.size(), "VEC4", {}, {}});

        // WEIGHTS_0 (FLOAT VEC4)
        align_buffer(bin, 4U, 0x00U);
        const std::size_t w_off = bin.size();
        for (const auto& v : prim.vertices) {
            append_le<float>(bin, v.weights.x);
            append_le<float>(bin, v.weights.y);
            append_le<float>(bin, v.weights.z);
            append_le<float>(bin, v.weights.w);
        }
        const std::size_t w_bv = push_bv(w_off, bin.size() - w_off, kTargetArrayBuffer);
        pa.weights = push_acc(ExportAccessor{w_bv, kCompFloat, prim.vertices.size(), "VEC4", {}, {}});

        // COLOR_0 (FLOAT VEC4)
        align_buffer(bin, 4U, 0x00U);
        const std::size_t c_off = bin.size();
        for (const auto& v : prim.vertices) {
            append_le<float>(bin, v.color.x);
            append_le<float>(bin, v.color.y);
            append_le<float>(bin, v.color.z);
            append_le<float>(bin, v.color.w);
        }
        const std::size_t c_bv = push_bv(c_off, bin.size() - c_off, kTargetArrayBuffer);
        pa.color = push_acc(ExportAccessor{c_bv, kCompFloat, prim.vertices.size(), "VEC4", {}, {}});

        // INDICES (UNSIGNED_INT SCALAR)
        align_buffer(bin, 4U, 0x00U);
        const std::size_t idx_off = bin.size();
        for (const uint32_t idx : prim.indices) {
            append_le<uint32_t>(bin, idx);
        }
        const std::size_t idx_bv = push_bv(idx_off, bin.size() - idx_off, kTargetElementArrayBuffer);
        pa.indices = push_acc(ExportAccessor{idx_bv, kCompUInt, prim.indices.size(), "SCALAR", {}, {}});

        prim_accs.push_back(pa);
    }

    // Inverse bind matrices
    std::optional<std::size_t> ibm_acc;
    if (!model.joints.empty()) {
        align_buffer(bin, 4U, 0x00U);
        const std::size_t ibm_off = bin.size();
        for (const auto& j : model.joints) {
            for (const float elem : j.inverse_bind_matrix.m) {
                append_le<float>(bin, elem);
            }
        }
        const std::size_t ibm_bv = push_bv(ibm_off, bin.size() - ibm_off, 0U);
        ibm_acc = push_acc(ExportAccessor{ibm_bv, kCompFloat, model.joints.size(), "MAT4", {}, {}});
    }

    // Animation samplers/channels
    struct ExportAnimChannel {
        std::size_t input_acc = 0U;
        std::size_t output_acc = 0U;
        uint32_t joint_index = 0U;
        AnimTargetPath path = AnimTargetPath::Rotation;
    };
    struct ExportAnim {
        std::string name{};
        std::vector<ExportAnimChannel> channels{};
    };

    std::vector<ExportAnim> export_anims;
    export_anims.reserve(model.clips.size());

    for (const auto& clip : model.clips) {
        ExportAnim ea{};
        ea.name = clip.name;
        for (const auto& ch : clip.channels) {
            if (ch.times.empty() || ch.times.size() != ch.values.size()) {
                return std::unexpected("export_glb: animation channel times/values size mismatch");
            }
            if (ch.joint_index >= model.joints.size()) {
                return std::unexpected("export_glb: animation channel targets invalid joint");
            }

            // Input times (SCALAR FLOAT with required min/max)
            align_buffer(bin, 4U, 0x00U);
            const std::size_t t_off = bin.size();
            float tmin = std::numeric_limits<float>::max();
            float tmax = std::numeric_limits<float>::lowest();
            for (const float t : ch.times) {
                append_le<float>(bin, t);
                tmin = std::min(tmin, t);
                tmax = std::max(tmax, t);
            }
            const std::size_t t_bv = push_bv(t_off, bin.size() - t_off, 0U);
            const std::size_t t_acc = push_acc(ExportAccessor{t_bv, kCompFloat, ch.times.size(), "SCALAR", {tmin}, {tmax}});

            // Output values (VEC4 for rotation, VEC3 for translation/scale)
            align_buffer(bin, 4U, 0x00U);
            const std::size_t v_off = bin.size();
            const bool is_rot = (ch.path == AnimTargetPath::Rotation);
            for (const auto& v : ch.values) {
                if (is_rot) {
                    const math::Quat q = math::Quat::normalize({v.x, v.y, v.z, v.w});
                    append_le<float>(bin, q.x);
                    append_le<float>(bin, q.y);
                    append_le<float>(bin, q.z);
                    append_le<float>(bin, q.w);
                } else {
                    append_le<float>(bin, v.x);
                    append_le<float>(bin, v.y);
                    append_le<float>(bin, v.z);
                }
            }
            const std::size_t v_bv = push_bv(v_off, bin.size() - v_off, 0U);
            const std::size_t v_acc = push_acc(ExportAccessor{
                v_bv, kCompFloat, ch.values.size(), is_rot ? "VEC4" : "VEC3", {}, {}
            });

            ea.channels.push_back(ExportAnimChannel{t_acc, v_acc, ch.joint_index, ch.path});
        }
        export_anims.push_back(std::move(ea));
    }

    // Pad BIN chunk to 4 bytes with 0x00
    align_buffer(bin, 4U, 0x00U);

    // Check if any material requires KHR_materials_emissive_strength
    const std::vector<PbrMaterial> fallback_mats{PbrMaterial{}};
    const auto& mats = model.materials.empty() ? fallback_mats : model.materials;
    bool uses_emissive_strength = false;
    for (const auto& m : mats) {
        const float max_e = std::max({m.emissive.x, m.emissive.y, m.emissive.z});
        if (max_e > 1.0f) {
            uses_emissive_strength = true;
            break;
        }
    }

    // Build joint children lists & scene root nodes
    std::vector<std::vector<std::size_t>> children(model.joints.size());
    std::vector<std::size_t> root_nodes;
    for (std::size_t i = 0U; i < model.joints.size(); ++i) {
        if (model.joints[i].parent >= 0 && static_cast<std::size_t>(model.joints[i].parent) < model.joints.size()) {
            children[static_cast<std::size_t>(model.joints[i].parent)].push_back(i);
        } else {
            root_nodes.push_back(i);
        }
    }
    const bool has_mesh_node = !prim_accs.empty();
    const std::size_t mesh_node_idx = model.joints.size();
    if (has_mesh_node) {
        root_nodes.push_back(mesh_node_idx);
    }

    // Serialize JSON chunk
    std::string json;
    json.reserve(4096U + accs.size() * 96U);
    json.append("{\"asset\":{\"version\":\"2.0\",\"generator\":\"Umbra25D GltfLoader\"}");

    if (uses_emissive_strength) {
        json.append(",\"extensionsUsed\":[\"KHR_materials_emissive_strength\"]");
    }

    // Scene
    json.append(",\"scene\":0,\"scenes\":[{\"name\":");
    append_json_string(json, model.name.empty() ? "Scene" : model.name);
    json.append(",\"nodes\":[");
    for (std::size_t i = 0U; i < root_nodes.size(); ++i) {
        if (i > 0U) json.push_back(',');
        append_json_uint(json, root_nodes[i]);
    }
    json.append("]}]");

    // Nodes
    json.append(",\"nodes\":[");
    for (std::size_t i = 0U; i < model.joints.size(); ++i) {
        if (i > 0U) json.push_back(',');
        const auto& j = model.joints[i];
        json.append("{\"name\":");
        append_json_string(json, j.name);
        if (!children[i].empty()) {
            json.append(",\"children\":[");
            for (std::size_t c = 0U; c < children[i].size(); ++c) {
                if (c > 0U) json.push_back(',');
                append_json_uint(json, children[i][c]);
            }
            json.push_back(']');
        }
        const std::array<float, 3> t{j.bind_translation.x, j.bind_translation.y, j.bind_translation.z};
        const math::Quat q = math::Quat::normalize(j.bind_rotation);
        const std::array<float, 4> r{q.x, q.y, q.z, q.w};
        const std::array<float, 3> s{j.bind_scale.x, j.bind_scale.y, j.bind_scale.z};
        json.append(",\"translation\":");
        append_json_float_array(json, t);
        json.append(",\"rotation\":");
        append_json_float_array(json, r);
        json.append(",\"scale\":");
        append_json_float_array(json, s);
        json.push_back('}');
    }
    if (has_mesh_node) {
        if (!model.joints.empty()) json.push_back(',');
        json.append("{\"name\":");
        append_json_string(json, model.name.empty() ? "Mesh" : model.name);
        json.append(",\"mesh\":0");
        if (!model.joints.empty()) {
            json.append(",\"skin\":0");
        }
        json.push_back('}');
    }
    json.push_back(']');

    // Skins
    if (!model.joints.empty() && ibm_acc.has_value()) {
        json.append(",\"skins\":[{\"name\":\"Skeleton\",\"inverseBindMatrices\":");
        append_json_uint(json, *ibm_acc);
        json.append(",\"joints\":[");
        for (std::size_t i = 0U; i < model.joints.size(); ++i) {
            if (i > 0U) json.push_back(',');
            append_json_uint(json, i);
        }
        json.append("]");
        if (!root_nodes.empty() && root_nodes[0] < model.joints.size()) {
            json.append(",\"skeleton\":");
            append_json_uint(json, root_nodes[0]);
        }
        json.append("}]");
    }

    // Materials
    json.append(",\"materials\":[");
    for (std::size_t i = 0U; i < mats.size(); ++i) {
        if (i > 0U) json.push_back(',');
        const auto& m = mats[i];
        json.append("{\"name\":");
        append_json_string(json, m.name.empty() ? ("Material_" + std::to_string(i)) : m.name);
        json.append(",\"pbrMetallicRoughness\":{\"baseColorFactor\":");
        const std::array<float, 4> bc{m.base_color.x, m.base_color.y, m.base_color.z, m.base_color.w};
        append_json_float_array(json, bc);
        json.append(",\"metallicFactor\":");
        append_json_float(json, math::saturate(m.metallic));
        json.append(",\"roughnessFactor\":");
        append_json_float(json, math::saturate(m.roughness));
        json.push_back('}');

        const float max_e = std::max({m.emissive.x, m.emissive.y, m.emissive.z});
        if (max_e > 1.0f) {
            const std::array<float, 3> ef{
                math::saturate(m.emissive.x / max_e),
                math::saturate(m.emissive.y / max_e),
                math::saturate(m.emissive.z / max_e)
            };
            json.append(",\"emissiveFactor\":");
            append_json_float_array(json, ef);
            json.append(",\"extensions\":{\"KHR_materials_emissive_strength\":{\"emissiveStrength\":");
            append_json_float(json, max_e);
            json.append("}}");
        } else if (max_e > 0.0f) {
            const std::array<float, 3> ef{
                math::saturate(m.emissive.x),
                math::saturate(m.emissive.y),
                math::saturate(m.emissive.z)
            };
            json.append(",\"emissiveFactor\":");
            append_json_float_array(json, ef);
        }

        json.append(",\"extras\":{\"umbraRimMask\":");
        append_json_float(json, m.rim_mask);
        json.append("}}");
    }
    json.push_back(']');

    // Meshes
    if (has_mesh_node) {
        json.append(",\"meshes\":[{\"name\":");
        append_json_string(json, model.name.empty() ? "Mesh" : model.name);
        json.append(",\"primitives\":[");
        for (std::size_t i = 0U; i < prim_accs.size(); ++i) {
            if (i > 0U) json.push_back(',');
            const auto& pa = prim_accs[i];
            const std::size_t mat_idx = (pa.material >= 0 && static_cast<std::size_t>(pa.material) < mats.size())
                ? static_cast<std::size_t>(pa.material)
                : 0U;
            json.append("{\"attributes\":{\"POSITION\":");
            append_json_uint(json, pa.pos);
            json.append(",\"NORMAL\":");
            append_json_uint(json, pa.nrm);
            json.append(",\"TEXCOORD_0\":");
            append_json_uint(json, pa.uv);
            json.append(",\"JOINTS_0\":");
            append_json_uint(json, pa.joints);
            json.append(",\"WEIGHTS_0\":");
            append_json_uint(json, pa.weights);
            json.append(",\"COLOR_0\":");
            append_json_uint(json, pa.color);
            json.append("},\"indices\":");
            append_json_uint(json, pa.indices);
            json.append(",\"material\":");
            append_json_uint(json, mat_idx);
            json.append(",\"mode\":4}");
        }
        json.append("]}]");
    }

    // Animations
    if (!export_anims.empty()) {
        json.append(",\"animations\":[");
        for (std::size_t ai = 0U; ai < export_anims.size(); ++ai) {
            if (ai > 0U) json.push_back(',');
            const auto& ea = export_anims[ai];
            json.append("{\"name\":");
            append_json_string(json, ea.name);
            json.append(",\"samplers\":[");
            for (std::size_t ci = 0U; ci < ea.channels.size(); ++ci) {
                if (ci > 0U) json.push_back(',');
                json.append("{\"input\":");
                append_json_uint(json, ea.channels[ci].input_acc);
                json.append(",\"interpolation\":\"LINEAR\",\"output\":");
                append_json_uint(json, ea.channels[ci].output_acc);
                json.push_back('}');
            }
            json.append("],\"channels\":[");
            for (std::size_t ci = 0U; ci < ea.channels.size(); ++ci) {
                if (ci > 0U) json.push_back(',');
                const char* pstr = "rotation";
                if (ea.channels[ci].path == AnimTargetPath::Translation) pstr = "translation";
                else if (ea.channels[ci].path == AnimTargetPath::Scale) pstr = "scale";
                json.append("{\"sampler\":");
                append_json_uint(json, ci);
                json.append(",\"target\":{\"node\":");
                append_json_uint(json, ea.channels[ci].joint_index);
                json.append(",\"path\":\"");
                json.append(pstr);
                json.append("\"}}");
            }
            json.append("]}");
        }
        json.push_back(']');
    }

    // Buffers
    json.append(",\"buffers\":[{\"byteLength\":");
    append_json_uint(json, bin.size());
    json.append("}]");

    // BufferViews
    json.append(",\"bufferViews\":[");
    for (std::size_t i = 0U; i < bvs.size(); ++i) {
        if (i > 0U) json.push_back(',');
        json.append("{\"buffer\":0,\"byteOffset\":");
        append_json_uint(json, bvs[i].byte_offset);
        json.append(",\"byteLength\":");
        append_json_uint(json, bvs[i].byte_length);
        if (bvs[i].target != 0U) {
            json.append(",\"target\":");
            append_json_uint(json, bvs[i].target);
        }
        json.push_back('}');
    }
    json.push_back(']');

    // Accessors
    json.append(",\"accessors\":[");
    for (std::size_t i = 0U; i < accs.size(); ++i) {
        if (i > 0U) json.push_back(',');
        const auto& a = accs[i];
        json.append("{\"bufferView\":");
        append_json_uint(json, a.buffer_view);
        json.append(",\"componentType\":");
        append_json_uint(json, a.component_type);
        json.append(",\"count\":");
        append_json_uint(json, a.count);
        json.append(",\"type\":");
        append_json_string(json, a.type);
        if (!a.min_vals.empty()) {
            json.append(",\"min\":");
            append_json_float_array(json, a.min_vals);
        }
        if (!a.max_vals.empty()) {
            json.append(",\"max\":");
            append_json_float_array(json, a.max_vals);
        }
        json.push_back('}');
    }
    json.append("]}");

    // Pad JSON with ASCII spaces (0x20) to 4-byte boundary
    while (json.size() % 4U != 0U) {
        json.push_back(' ');
    }

    const std::size_t total_len = 12U + 8U + json.size() + (bin.empty() ? 0U : (8U + bin.size()));
    if (total_len > static_cast<std::size_t>(std::numeric_limits<uint32_t>::max())) {
        return std::unexpected("export_glb: GLB output exceeds 4GB limit");
    }

    std::vector<uint8_t> glb;
    glb.reserve(total_len);

    // GLB Header (12 bytes)
    append_le<uint32_t>(glb, kGlbMagic);
    append_le<uint32_t>(glb, kGlbVersion);
    append_le<uint32_t>(glb, static_cast<uint32_t>(total_len));

    // JSON Chunk
    append_le<uint32_t>(glb, static_cast<uint32_t>(json.size()));
    append_le<uint32_t>(glb, kGlbChunkJson);
    glb.insert(glb.end(), json.begin(), json.end());

    // BIN Chunk
    if (!bin.empty()) {
        append_le<uint32_t>(glb, static_cast<uint32_t>(bin.size()));
        append_le<uint32_t>(glb, kGlbChunkBin);
        glb.insert(glb.end(), bin.begin(), bin.end());
    }

    return glb;
}

std::expected<void, std::string> save_glb_file(const std::string& path, const GltfModel& model) {
    if (path.empty()) {
        return std::unexpected("save_glb_file: empty path");
    }
    auto glb = export_glb(model);
    if (!glb) {
        return std::unexpected(std::move(glb.error()));
    }

    const std::filesystem::path target_path{path};
    std::error_code ec;
    if (const auto parent = target_path.parent_path(); !parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return std::unexpected("save_glb_file: failed to create parent directory: " + ec.message());
        }
    }

    std::filesystem::path temp_path = target_path;
    temp_path += ".tmp";

    {
        std::ofstream ofs(temp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return std::unexpected("save_glb_file: failed to open '" + temp_path.string() + "'");
        }
        ofs.write(reinterpret_cast<const char*>(glb->data()), static_cast<std::streamsize>(glb->size()));
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(temp_path, ec);
            return std::unexpected("save_glb_file: write error on '" + temp_path.string() + "'");
        }
    }

    std::filesystem::rename(temp_path, target_path, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(temp_path, rm_ec);
        return std::unexpected("save_glb_file: atomic rename failed for '" + path + "': " + ec.message());
    }

    return {};
}

// ============================================================================
// ProceduralGltfFactory — Articulated 3D Shadow Hunter
// ============================================================================

GltfModel ProceduralGltfFactory::create_articulated_shadow_hunter() {
    GltfModel model{};
    model.name = "ShadowHunter";

    // ------------------------------------------------------------------------
    // 1. Hierarchical 12-Joint Skeleton
    // ------------------------------------------------------------------------
    constexpr uint16_t kRoot = 0U;
    constexpr uint16_t kPelvis = 1U;
    constexpr uint16_t kTorso = 2U;
    constexpr uint16_t kHead = 3U;
    constexpr uint16_t kShoulderL = 4U;
    constexpr uint16_t kShoulderR = 5U;
    constexpr uint16_t kArmR = 6U;
    constexpr uint16_t kGreatbladeBase = 7U;
    constexpr uint16_t kGreatbladeTip = 8U;
    constexpr uint16_t kLegL = 9U;
    constexpr uint16_t kLegR = 10U;
    constexpr uint16_t kCloak = 11U;

    model.joints = {
        SkeletonJoint{"Root",           -1, { 0.00f,  0.00f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"Pelvis",          0, { 0.00f,  0.88f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"Torso",           1, { 0.00f,  0.28f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"Head",            2, { 0.00f,  0.44f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"ShoulderL",       2, {-0.28f,  0.34f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"ShoulderR",       2, { 0.28f,  0.34f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"ArmR",            5, { 0.14f, -0.24f,  0.04f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"GreatbladeBase",  6, { 0.08f, -0.22f,  0.12f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"GreatbladeTip",   7, { 0.00f,  1.28f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"LegL",            1, {-0.14f, -0.06f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"LegR",            1, { 0.14f, -0.06f,  0.00f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()},
        SkeletonJoint{"Cloak",           2, { 0.00f,  0.36f, -0.15f}, math::Quat::identity(), {1.0f, 1.0f, 1.0f}, math::Mat4::identity()}
    };
    (void)kRoot;
    (void)kGreatbladeTip;

    // Compute exact bind-pose world matrices & inverseBindMatrices via Mat4::inverse_affine
    std::array<math::Mat4, 12> world_bind{};
    for (std::size_t i = 0U; i < model.joints.size(); ++i) {
        const auto& j = model.joints[i];
        const math::Mat4 local = math::Mat4::from_trs(j.bind_translation, j.bind_rotation, j.bind_scale);
        world_bind[i] = (j.parent >= 0)
            ? math::Mat4::multiply(world_bind[static_cast<std::size_t>(j.parent)], local)
            : local;
        model.joints[i].inverse_bind_matrix = math::Mat4::inverse_affine(world_bind[i]);
    }

    auto joint_world_pos = [&](uint16_t j) -> math::Vec3 {
        return {world_bind[j].m[12], world_bind[j].m[13], world_bind[j].m[14]};
    };

    model.weapon_base_joint = static_cast<int32_t>(kGreatbladeBase);
    model.weapon_tip_joint = static_cast<int32_t>(kGreatbladeTip);

    // ------------------------------------------------------------------------
    // 2. Distinct PBR / HDR Materials
    // ------------------------------------------------------------------------
    model.materials = {
        PbrMaterial{
            "DarkSteelArmor",
            {0.18f, 0.20f, 0.26f, 1.0f},
            0.92f,
            0.22f,
            {0.0f, 0.0f, 0.0f},
            1.0f
        },
        PbrMaterial{
            "ShadowCloak",
            {0.10f, 0.08f, 0.15f, 1.0f},
            0.15f,
            0.78f,
            {0.0f, 0.0f, 0.0f},
            0.85f
        },
        PbrMaterial{
            "CrimsonVisor",
            {0.95f, 0.14f, 0.22f, 1.0f},
            0.10f,
            0.15f,
            {4.5f, 0.35f, 0.55f},
            1.0f
        },
        PbrMaterial{
            "GreatbladeSteel",
            {0.78f, 0.84f, 0.94f, 1.0f},
            1.00f,
            0.12f,
            {0.6f, 1.1f, 2.8f},
            1.0f
        }
    };

    // ------------------------------------------------------------------------
    // 3. Real 3D Skinned Geometry (~2,000+ triangles across 4 PBR primitives)
    // ------------------------------------------------------------------------
    const math::Vec4 kWhite{1.0f, 1.0f, 1.0f, 1.0f};
    const math::Vec4 kDarkTrim{0.72f, 0.75f, 0.85f, 1.0f};

    MeshPrimitive armor_prim{};
    armor_prim.material_index = 0;

    // 3a. Helmet + Gothic Horns + Crest (Head joint)
    const math::Vec3 head_pos = joint_world_pos(kHead) + math::Vec3{0.0f, 0.11f, 0.0f};
    add_ellipsoid(
        armor_prim,
        head_pos,
        {0.145f, 0.175f, 0.165f},
        10U,
        16U,
        kWhite,
        [&](math::Vec3, float) { return make_rigid_skin(kHead); });
    // Jaw guard / gorget collar
    add_ellipsoid(
        armor_prim,
        head_pos + math::Vec3{0.0f, -0.14f, 0.02f},
        {0.12f, 0.06f, 0.125f},
        6U,
        12U,
        kDarkTrim,
        [&](math::Vec3, float v) {
            return make_blend2_skin(kHead, 1.0f - v * 0.45f, kTorso, v * 0.45f);
        });
    // Left & Right Curved Horns
    add_curved_horn(armor_prim, head_pos + math::Vec3{-0.08f, 0.10f, 0.02f}, -1.0f, kHead, kDarkTrim);
    add_curved_horn(armor_prim, head_pos + math::Vec3{ 0.08f, 0.10f, 0.02f},  1.0f, kHead, kDarkTrim);

    // 3b. Sculpted Cuirass + Waist Fauld (Pelvis -> Torso smooth blend)
    const math::Vec3 pelvis_pos = joint_world_pos(kPelvis);
    const std::array<TubeRing, 8> torso_rings{{
        {pelvis_pos + math::Vec3{0.0f, -0.10f, 0.00f}, 0.20f, 0.14f, make_rigid_skin(kPelvis)},
        {pelvis_pos + math::Vec3{0.0f,  0.00f, 0.00f}, 0.19f, 0.135f, make_rigid_skin(kPelvis)},
        {pelvis_pos + math::Vec3{0.0f,  0.14f, 0.00f}, 0.17f, 0.125f, make_blend2_skin(kPelvis, 0.65f, kTorso, 0.35f)},
        {pelvis_pos + math::Vec3{0.0f,  0.28f, 0.01f}, 0.21f, 0.155f, make_blend2_skin(kPelvis, 0.25f, kTorso, 0.75f)},
        {pelvis_pos + math::Vec3{0.0f,  0.42f, 0.02f}, 0.26f, 0.175f, make_rigid_skin(kTorso)},
        {pelvis_pos + math::Vec3{0.0f,  0.54f, 0.01f}, 0.27f, 0.165f, make_rigid_skin(kTorso)},
        {pelvis_pos + math::Vec3{0.0f,  0.63f, 0.00f}, 0.20f, 0.135f, make_rigid_skin(kTorso)},
        {pelvis_pos + math::Vec3{0.0f,  0.68f, 0.00f}, 0.11f, 0.105f, make_blend2_skin(kTorso, 0.75f, kHead, 0.25f)}
    }};
    add_lofted_rings(armor_prim, torso_rings, 14U, kWhite, true, true);

    // 3c. Heavy Spherical Pauldrons (ShoulderL & ShoulderR)
    const math::Vec3 sh_l = joint_world_pos(kShoulderL);
    const math::Vec3 sh_r = joint_world_pos(kShoulderR);
    add_ellipsoid(
        armor_prim,
        sh_l + math::Vec3{-0.04f, 0.03f, 0.0f},
        {0.145f, 0.135f, 0.15f},
        8U,
        12U,
        kWhite,
        [&](math::Vec3, float) { return make_blend2_skin(kShoulderL, 0.85f, kTorso, 0.15f); });
    add_ellipsoid(
        armor_prim,
        sh_r + math::Vec3{0.04f, 0.03f, 0.0f},
        {0.145f, 0.135f, 0.15f},
        8U,
        12U,
        kWhite,
        [&](math::Vec3, float) { return make_blend2_skin(kShoulderR, 0.85f, kTorso, 0.15f); });

    // 3d. Left Armored Arm & Gauntlet (ShoulderL)
    add_oriented_capsule(
        armor_prim,
        sh_l + math::Vec3{-0.04f, -0.02f, 0.0f},
        sh_l + math::Vec3{-0.14f, -0.46f, 0.06f},
        0.072f, 0.062f,
        6U, 10U,
        kShoulderL, kShoulderL,
        kDarkTrim);

    // 3e. Right Articulated Upper Arm + Forearm Gauntlet (ShoulderR -> ArmR -> GreatbladeBase)
    const math::Vec3 arm_r = joint_world_pos(kArmR);
    const math::Vec3 blade_base = joint_world_pos(kGreatbladeBase);
    add_oriented_capsule(
        armor_prim,
        sh_r + math::Vec3{0.03f, -0.02f, 0.0f},
        arm_r,
        0.078f, 0.068f,
        6U, 10U,
        kShoulderR, kArmR,
        kWhite);
    add_oriented_capsule(
        armor_prim,
        arm_r,
        blade_base,
        0.068f, 0.060f,
        6U, 10U,
        kArmR, kArmR,
        kDarkTrim);

    // 3f. Armored Legs, Knee Guards & Greaves (LegL & LegR)
    const math::Vec3 leg_l = joint_world_pos(kLegL);
    const math::Vec3 leg_r = joint_world_pos(kLegR);
    auto build_leg = [&](math::Vec3 hip, uint16_t leg_joint) {
        const math::Vec3 knee = hip + math::Vec3{0.0f, -0.38f, 0.03f};
        const math::Vec3 ankle = hip + math::Vec3{0.0f, -0.74f, 0.00f};
        add_oriented_capsule(armor_prim, hip, knee, 0.105f, 0.082f, 6U, 10U, kPelvis, leg_joint, kWhite);
        add_ellipsoid(
            armor_prim,
            knee + math::Vec3{0.0f, 0.0f, 0.04f},
            {0.088f, 0.095f, 0.088f},
            6U, 10U,
            kDarkTrim,
            [&](math::Vec3, float) { return make_rigid_skin(leg_joint); });
        add_oriented_capsule(armor_prim, knee, ankle, 0.082f, 0.066f, 6U, 10U, leg_joint, leg_joint, kWhite);
        // Armored Sabaton (boot)
        add_beveled_box(
            armor_prim,
            ankle + math::Vec3{0.0f, -0.04f, 0.055f},
            {0.072f, 0.052f, 0.135f},
            leg_joint,
            kDarkTrim);
    };
    build_leg(leg_l, kLegL);
    build_leg(leg_r, kLegR);

    // 3g. Greatblade Hilt, Pommel & Crossguard (GreatbladeBase joint)
    add_oriented_capsule(
        armor_prim,
        blade_base + math::Vec3{0.0f, -0.24f, 0.0f},
        blade_base + math::Vec3{0.0f,  0.04f, 0.0f},
        0.026f, 0.028f,
        4U, 8U,
        kGreatbladeBase, kGreatbladeBase,
        kDarkTrim);
    add_ellipsoid(
        armor_prim,
        blade_base + math::Vec3{0.0f, -0.26f, 0.0f},
        {0.048f, 0.048f, 0.048f},
        6U, 8U,
        kWhite,
        [&](math::Vec3, float) { return make_rigid_skin(kGreatbladeBase); });
    // Winged crossguard
    add_beveled_box(
        armor_prim,
        blade_base + math::Vec3{0.0f, 0.045f, 0.0f},
        {0.21f, 0.032f, 0.044f},
        kGreatbladeBase,
        kWhite);

    // 3h. Shadow Cloak (Primitiva 1 — ShadowCloak material)
    MeshPrimitive cloak_prim{};
    cloak_prim.material_index = 1;
    add_wavy_cloak(cloak_prim, joint_world_pos(kCloak), kTorso, kCloak, kWhite);

    // 3i. Crimson HDR Visor (Primitiva 2 — CrimsonVisor material)
    MeshPrimitive visor_prim{};
    visor_prim.material_index = 2;
    add_ellipsoid(
        visor_prim,
        head_pos + math::Vec3{0.0f, 0.005f, 0.115f},
        {0.105f, 0.032f, 0.068f},
        6U,
        12U,
        kWhite,
        [&](math::Vec3, float) { return make_rigid_skin(kHead); });

    // 3j. Beveled Metallic Greatblade (Primitiva 3 — GreatbladeSteel material)
    MeshPrimitive blade_prim{};
    blade_prim.material_index = 3;
    add_beveled_greatblade(blade_prim, blade_base, 1.22f, kGreatbladeBase, kWhite);

    model.primitives.push_back(std::move(armor_prim));
    model.primitives.push_back(std::move(cloak_prim));
    model.primitives.push_back(std::move(visor_prim));
    model.primitives.push_back(std::move(blade_prim));

    // ------------------------------------------------------------------------
    // 4. Keyframe Animation Clips: "Idle" (1.2 s) & "HeavySlash" (0.60 s)
    // ------------------------------------------------------------------------
    {
        AnimationClip idle{};
        idle.name = "Idle";
        idle.duration = 1.20f;
        const std::vector<float> t{0.0f, 0.30f, 0.60f, 0.90f, 1.20f};

        const math::Vec3 p_base = model.joints[kPelvis].bind_translation;
        add_trans_channel(idle, kPelvis, t, {
            p_base,
            p_base + math::Vec3{0.0f,  0.022f, 0.0f},
            p_base + math::Vec3{0.0f,  0.004f, 0.0f},
            p_base + math::Vec3{0.0f, -0.018f, 0.0f},
            p_base
        });

        add_rot_channel(idle, kTorso, t, {
            euler_xyz( 3.0f, -8.0f,  0.0f),
            euler_xyz(-1.5f, -6.0f,  1.0f),
            euler_xyz( 2.5f, -8.0f,  0.0f),
            euler_xyz( 5.0f, -10.0f, -1.0f),
            euler_xyz( 3.0f, -8.0f,  0.0f)
        });

        add_rot_channel(idle, kHead, t, {
            euler_xyz(-2.0f,  8.0f, 0.0f),
            euler_xyz( 1.0f,  6.0f, 0.0f),
            euler_xyz(-1.5f,  8.0f, 0.0f),
            euler_xyz(-3.5f, 10.0f, 0.0f),
            euler_xyz(-2.0f,  8.0f, 0.0f)
        });

        add_rot_channel(idle, kShoulderL, t, {
            euler_xyz( 8.0f, 0.0f, -6.0f),
            euler_xyz( 4.0f, 0.0f, -9.0f),
            euler_xyz( 8.0f, 0.0f, -6.0f),
            euler_xyz(11.0f, 0.0f, -4.0f),
            euler_xyz( 8.0f, 0.0f, -6.0f)
        });

        add_rot_channel(idle, kShoulderR, t, {
            euler_xyz(-12.0f, 10.0f,  8.0f),
            euler_xyz(-16.0f, 12.0f, 11.0f),
            euler_xyz(-12.0f, 10.0f,  8.0f),
            euler_xyz( -8.0f,  8.0f,  6.0f),
            euler_xyz(-12.0f, 10.0f,  8.0f)
        });

        add_rot_channel(idle, kArmR, t, {
            euler_xyz(-18.0f, 0.0f, -10.0f),
            euler_xyz(-22.0f, 0.0f, -12.0f),
            euler_xyz(-18.0f, 0.0f, -10.0f),
            euler_xyz(-15.0f, 0.0f,  -8.0f),
            euler_xyz(-18.0f, 0.0f, -10.0f)
        });

        add_rot_channel(idle, kGreatbladeBase, t, {
            euler_xyz(12.0f, 0.0f, -26.0f),
            euler_xyz(15.0f, 0.0f, -23.0f),
            euler_xyz(12.0f, 0.0f, -26.0f),
            euler_xyz( 9.0f, 0.0f, -29.0f),
            euler_xyz(12.0f, 0.0f, -26.0f)
        });

        add_rot_channel(idle, kCloak, t, {
            euler_xyz( 8.0f,  0.0f, -3.0f),
            euler_xyz(16.0f,  4.0f,  2.0f),
            euler_xyz(11.0f,  0.0f,  4.0f),
            euler_xyz( 5.0f, -4.0f, -1.0f),
            euler_xyz( 8.0f,  0.0f, -3.0f)
        });

        model.clips.push_back(std::move(idle));
    }

    {
        AnimationClip slash{};
        slash.name = "HeavySlash";
        slash.duration = 0.60f;
        const std::vector<float> t{0.00f, 0.14f, 0.24f, 0.34f, 0.46f, 0.60f};

        const math::Vec3 p_base = model.joints[kPelvis].bind_translation;
        add_trans_channel(slash, kPelvis, t, {
            p_base,
            p_base + math::Vec3{-0.06f, -0.04f, -0.04f},
            p_base + math::Vec3{-0.08f, -0.06f, -0.05f},
            p_base + math::Vec3{ 0.10f, -0.08f,  0.08f},
            p_base + math::Vec3{ 0.07f, -0.05f,  0.05f},
            p_base
        });

        add_rot_channel(slash, kTorso, t, {
            euler_xyz(  3.0f,  -8.0f,   0.0f),
            euler_xyz(-14.0f, -42.0f,  10.0f), // wind-up twist back
            euler_xyz(-18.0f, -52.0f,  14.0f), // apex tension
            euler_xyz( 22.0f,  48.0f, -14.0f), // explosive diagonal slash
            euler_xyz( 16.0f,  36.0f, -10.0f), // follow-through
            euler_xyz(  3.0f,  -8.0f,   0.0f)
        });

        add_rot_channel(slash, kHead, t, {
            euler_xyz(-2.0f,   8.0f,  0.0f),
            euler_xyz( 8.0f,  36.0f, -6.0f),
            euler_xyz(10.0f,  44.0f, -8.0f),
            euler_xyz(-8.0f, -34.0f,  6.0f),
            euler_xyz(-6.0f, -24.0f,  4.0f),
            euler_xyz(-2.0f,   8.0f,  0.0f)
        });

        add_rot_channel(slash, kShoulderL, t, {
            euler_xyz(  8.0f,   0.0f,  -6.0f),
            euler_xyz(-20.0f,  25.0f, -22.0f),
            euler_xyz(-25.0f,  30.0f, -26.0f),
            euler_xyz( 32.0f, -35.0f, -38.0f),
            euler_xyz( 22.0f, -20.0f, -22.0f),
            euler_xyz(  8.0f,   0.0f,  -6.0f)
        });

        add_rot_channel(slash, kShoulderR, t, {
            euler_xyz( -12.0f,  10.0f,   8.0f),
            euler_xyz(-122.0f, -22.0f,  36.0f), // raise sword high overhead
            euler_xyz(-138.0f, -28.0f,  44.0f), // full overhead cock
            euler_xyz(  46.0f,  32.0f, -42.0f), // fierce diagonal cleave
            euler_xyz(  62.0f,  24.0f, -52.0f), // low follow-through
            euler_xyz( -12.0f,  10.0f,   8.0f)
        });

        add_rot_channel(slash, kArmR, t, {
            euler_xyz(-18.0f, 0.0f, -10.0f),
            euler_xyz(-42.0f, 0.0f,  16.0f),
            euler_xyz(-48.0f, 0.0f,  20.0f),
            euler_xyz( -8.0f, 0.0f, -18.0f),
            euler_xyz( -4.0f, 0.0f, -22.0f),
            euler_xyz(-18.0f, 0.0f, -10.0f)
        });

        add_rot_channel(slash, kGreatbladeBase, t, {
            euler_xyz( 12.0f,  0.0f, -26.0f),
            euler_xyz(-34.0f, 14.0f,  18.0f), // blade angled back overhead
            euler_xyz(-44.0f, 18.0f,  24.0f), // apex poised strike
            euler_xyz( 68.0f, -18.0f, -64.0f), // full forward slash extension
            euler_xyz( 78.0f, -14.0f, -72.0f), // heavy momentum follow-through
            euler_xyz( 12.0f,  0.0f, -26.0f)
        });

        add_rot_channel(slash, kLegL, t, {
            euler_xyz(  0.0f, 0.0f, 0.0f),
            euler_xyz(-12.0f, 0.0f, -4.0f),
            euler_xyz(-16.0f, 0.0f, -6.0f),
            euler_xyz( 18.0f, 0.0f, -8.0f),
            euler_xyz( 12.0f, 0.0f, -5.0f),
            euler_xyz(  0.0f, 0.0f, 0.0f)
        });

        add_rot_channel(slash, kLegR, t, {
            euler_xyz(  0.0f, 0.0f, 0.0f),
            euler_xyz( 14.0f, 0.0f,  4.0f),
            euler_xyz( 18.0f, 0.0f,  6.0f),
            euler_xyz(-20.0f, 0.0f,  8.0f),
            euler_xyz(-14.0f, 0.0f,  5.0f),
            euler_xyz(  0.0f, 0.0f, 0.0f)
        });

        add_rot_channel(slash, kCloak, t, {
            euler_xyz( 8.0f,   0.0f,  -3.0f),
            euler_xyz(28.0f,  22.0f,  14.0f),
            euler_xyz(36.0f,  28.0f,  18.0f),
            euler_xyz(46.0f, -34.0f, -26.0f), // dramatic cloak whip during slash
            euler_xyz(30.0f, -22.0f, -16.0f),
            euler_xyz( 8.0f,   0.0f,  -3.0f)
        });

        model.clips.push_back(std::move(slash));
    }

    return model;
}

} // namespace umbra::assets
