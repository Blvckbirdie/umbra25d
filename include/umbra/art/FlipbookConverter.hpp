#pragma once

#include "umbra/art/Flipbook.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace umbra::art::offline {

/// Decoded offline GIF preview timing/frame data (offline tooling ONLY; never linked into runtime).
struct DecodedGifPreview {
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    std::vector<std::uint32_t> frame_durations_ticks{}; // converted to 120 Hz ticks
    std::vector<std::vector<std::uint8_t>> frames_rgba8{};
};

struct FlipbookConvertRequest {
    std::string clip_name{};
    std::string subject{};
    std::string movement{};
    std::string control{}; // mandatory (canon: 1 GIF per movement paired to control)
    FlipbookLoopMode loop = FlipbookLoopMode::Once;
    math::Vec2 pivot{0.5f, 1.0f}; // grounded (0.5, 1.0); flying (0.5, 0.5)

    // Source transparent PNG sprite sheet (preferred canonical source)
    std::string sheet_png_path{};
    std::uint32_t columns = 12u;
    std::uint32_t rows = 1u;
    std::uint32_t frame_count = 12u; // defaults to 12-frame canonical sheet

    // Optional preview GIF (used for timing extraction or direct preview conversion)
    std::string preview_gif_path{};

    // Optional explicit per-frame duration in 120 Hz ticks (overrides default when non-empty)
    std::vector<std::uint32_t> duration_ticks{};
    std::uint32_t default_duration_ticks = 8u;

    // Optional expected locked canvas size (if non-zero, validates source matches exactly)
    std::uint32_t expected_canvas_w = 0u;
    std::uint32_t expected_canvas_h = 0u;

    // Output paths (when empty, only returns in-memory FlipbookConvertResult without disk writes)
    std::string out_atlas_png_path{};
    std::string out_sidecar_json_path{};
};

struct FlipbookConvertResult {
    FlipbookAtlas atlas{};
    FlipbookClip clip{};
    std::string sidecar_json{};
};

/// Offline GIF87a/GIF89a decoder (for preview timing extraction / offline packing ONLY).
[[nodiscard]] std::expected<DecodedGifPreview, std::string> decode_gif_preview_memory(
    std::span<const std::uint8_t> bytes);

[[nodiscard]] std::expected<DecodedGifPreview, std::string> decode_gif_preview_file(
    const std::string& path);

/// Converts a transparent PNG sheet (and/or preview GIF timing) into a validated atlas PNG (<=2048x2048) + JSON sidecar.
[[nodiscard]] std::expected<FlipbookConvertResult, std::string> convert_flipbook_offline(
    const FlipbookConvertRequest& req);

/// Validates an existing atlas PNG + sidecar JSON pair on disk against all canonical rules.
[[nodiscard]] std::expected<FlipbookClip, std::string> validate_flipbook_pair_files(
    const std::string& sidecar_json_path,
    const std::string& atlas_png_path);

} // namespace umbra::art::offline
