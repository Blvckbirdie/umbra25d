#include "umbra/art/Flipbook.hpp"
#include "umbra/art/FlipbookConverter.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

[[nodiscard]] std::optional<std::uint32_t> parse_u32(std::string_view sv) noexcept {
    if (sv.empty()) {
        return std::nullopt;
    }
    std::uint32_t value = 0U;
    const char* const begin = sv.data();
    const char* const end = sv.data() + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<float> parse_float_portable(std::string_view sv) noexcept {
    if (sv.empty()) {
        return std::nullopt;
    }
    double val = 0.0;
    bool ok = false;
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
    if (sv.size() < 128U) {
        char buf[128]{};
        std::memcpy(buf, sv.data(), sv.size());
        buf[sv.size()] = '\0';
        errno = 0;
        char* end_ptr = nullptr;
        val = std::strtod(buf, &end_ptr);
        ok = (errno == 0 && end_ptr == buf + sv.size());
    }
#else
    const char* const begin = sv.data();
    const char* const end = sv.data() + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, val);
    ok = (ec == std::errc{} && ptr == end);
#endif
    if (!ok) {
        return std::nullopt;
    }
    const float f = static_cast<float>(val);
    if (!std::isfinite(f)) {
        return std::nullopt;
    }
    return f;
}

[[nodiscard]] std::optional<umbra::math::Vec2> parse_pivot(std::string_view sv) noexcept {
    const std::size_t comma = sv.find(',');
    if (comma == std::string_view::npos || sv.find(',', comma + 1U) != std::string_view::npos) {
        return std::nullopt;
    }
    const auto x = parse_float_portable(sv.substr(0U, comma));
    const auto y = parse_float_portable(sv.substr(comma + 1U));
    if (!x || !y) {
        return std::nullopt;
    }
    return umbra::math::Vec2{*x, *y};
}

[[nodiscard]] bool parse_dimensions(
    std::string_view sv,
    std::uint32_t& out_w,
    std::uint32_t& out_h) noexcept {
    std::size_t sep = sv.find('x');
    if (sep == std::string_view::npos) {
        sep = sv.find('X');
    }
    if (sep == std::string_view::npos) {
        return false;
    }
    const auto w = parse_u32(sv.substr(0U, sep));
    const auto h = parse_u32(sv.substr(sep + 1U));
    if (!w || !h || *w == 0U || *h == 0U) {
        return false;
    }
    out_w = *w;
    out_h = *h;
    return true;
}

[[nodiscard]] bool parse_durations(
    std::string_view sv,
    std::vector<std::uint32_t>& out) {
    out.clear();
    if (sv.empty()) {
        return false;
    }
    std::size_t start = 0U;
    while (start <= sv.size()) {
        const std::size_t comma = sv.find(',', start);
        const std::string_view token = (comma == std::string_view::npos)
            ? sv.substr(start)
            : sv.substr(start, comma - start);
        const auto val = parse_u32(token);
        if (!val) {
            return false;
        }
        out.push_back(*val);
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1U;
    }
    return !out.empty();
}

void print_usage() {
    std::cout
        << "Usage (convert):\n"
        << "  umbra_flipbook_tool [--sheet=<png>] [--gif=<gif>]\n"
        << "                      [--cols=<N>] [--rows=<N>] [--frames=<N>]\n"
        << "                      --clip=<name> --subject=<name> --movement=<name> --control=<control>\n"
        << "                      [--loop=loop|once|ping_pong] [--pivot=<x,y>]\n"
        << "                      [--durations=<t1,t2,...>] [--expected-canvas=<WxH>]\n"
        << "                      [--out-atlas=<png>] [--out-sidecar=<json>]\n\n"
        << "Usage (validate pair):\n"
        << "  umbra_flipbook_tool --validate --sidecar=<json> --atlas=<png>\n";
}

} // namespace

int main(int argc, char** argv) {
    bool validate_mode = false;
    std::string validate_sidecar;
    std::string validate_atlas;

    umbra::art::offline::FlipbookConvertRequest req{};

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--help" || arg == "-h") {
            print_usage();
            return 0;
        }
        if (arg == "--validate") {
            validate_mode = true;
        } else if (arg.starts_with("--sidecar=")) {
            validate_sidecar = std::string{arg.substr(10U)};
        } else if (arg.starts_with("--atlas=")) {
            validate_atlas = std::string{arg.substr(8U)};
        } else if (arg.starts_with("--sheet=")) {
            req.sheet_png_path = std::string{arg.substr(8U)};
        } else if (arg.starts_with("--gif=")) {
            req.preview_gif_path = std::string{arg.substr(6U)};
        } else if (arg.starts_with("--cols=")) {
            const auto v = parse_u32(arg.substr(7U));
            if (!v) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --cols value\n";
                return 1;
            }
            req.columns = *v;
        } else if (arg.starts_with("--rows=")) {
            const auto v = parse_u32(arg.substr(7U));
            if (!v) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --rows value\n";
                return 1;
            }
            req.rows = *v;
        } else if (arg.starts_with("--frames=")) {
            const auto v = parse_u32(arg.substr(9U));
            if (!v) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --frames value\n";
                return 1;
            }
            req.frame_count = *v;
        } else if (arg.starts_with("--clip=")) {
            req.clip_name = std::string{arg.substr(7U)};
        } else if (arg.starts_with("--subject=")) {
            req.subject = std::string{arg.substr(10U)};
        } else if (arg.starts_with("--movement=")) {
            req.movement = std::string{arg.substr(11U)};
        } else if (arg.starts_with("--control=")) {
            req.control = std::string{arg.substr(10U)};
        } else if (arg.starts_with("--loop=")) {
            const auto mode = umbra::art::parse_flipbook_loop_mode(arg.substr(7U));
            if (!mode) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --loop value (expected loop|once|ping_pong)\n";
                return 1;
            }
            req.loop = *mode;
        } else if (arg.starts_with("--pivot=")) {
            const auto p = parse_pivot(arg.substr(8U));
            if (!p) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --pivot value (expected x,y)\n";
                return 1;
            }
            req.pivot = *p;
        } else if (arg.starts_with("--durations=")) {
            if (!parse_durations(arg.substr(12U), req.duration_ticks)) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --durations list (expected t1,t2,...)\n";
                return 1;
            }
        } else if (arg.starts_with("--expected-canvas=")) {
            if (!parse_dimensions(arg.substr(18U), req.expected_canvas_w, req.expected_canvas_h)) {
                std::cerr << "ERR_INVALID_SCHEMA: invalid --expected-canvas value (expected WxH)\n";
                return 1;
            }
        } else if (arg.starts_with("--out-atlas=")) {
            req.out_atlas_png_path = std::string{arg.substr(12U)};
        } else if (arg.starts_with("--out-sidecar=")) {
            req.out_sidecar_json_path = std::string{arg.substr(14U)};
        } else {
            std::cerr << "ERR_INVALID_SCHEMA: unknown argument '" << arg << "'\n";
            return 1;
        }
    }

    if (validate_mode) {
        const auto res = umbra::art::offline::validate_flipbook_pair_files(validate_sidecar, validate_atlas);
        if (!res) {
            std::cerr << res.error() << '\n';
            return 1;
        }
        std::cout << "[OK] Validated flipbook pair: clip=" << res->clip_name
                  << " control=" << res->control
                  << " frames=" << res->frames.size()
                  << " atlas=" << res->atlas_width << "x" << res->atlas_height
                  << " canvas=" << res->canvas_width << "x" << res->canvas_height << '\n';
        return 0;
    }

    const auto conv = umbra::art::offline::convert_flipbook_offline(req);
    if (!conv) {
        std::cerr << conv.error() << '\n';
        return 1;
    }

    std::cout << "[OK] Converted flipbook: clip=" << conv->clip.clip_name
              << " subject=" << conv->clip.subject
              << " movement=" << conv->clip.movement
              << " control=" << conv->clip.control
              << " frames=" << conv->clip.frames.size()
              << " canvas=" << conv->clip.canvas_width << "x" << conv->clip.canvas_height
              << " atlas=" << conv->atlas.width << "x" << conv->atlas.height;
    if (!req.out_atlas_png_path.empty()) {
        std::cout << " out_atlas=" << req.out_atlas_png_path;
    }
    if (!req.out_sidecar_json_path.empty()) {
        std::cout << " out_sidecar=" << req.out_sidecar_json_path;
    }
    std::cout << '\n';
    return 0;
}
