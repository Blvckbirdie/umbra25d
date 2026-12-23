#pragma once

#include "umbra/art/Art25D.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace umbra::assets {

struct ImageRgba8 {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels{};
};

/// Decodifica PNG em memória (100% zero-deps: IHDR/IDAT/IEND, zlib/DEFLATE stored + fixed/dynamic Huffman,
/// todos os 5 filtros de scanline, RGB8/RGBA8/Gray/Palette, validação CRC32 + Adler32).
[[nodiscard]] std::expected<ImageRgba8, std::string> load_png_from_memory(
    std::span<const uint8_t> bytes);

/// Carrega e decodifica um arquivo PNG do disco para RGBA8.
[[nodiscard]] std::expected<ImageRgba8, std::string> load_png_file(
    const std::string& path);

/// Codifica um buffer RGBA8 em arquivo PNG padrão (zlib + CRC32 + Adler32).
[[nodiscard]] std::expected<std::vector<uint8_t>, std::string> encode_png_rgba8(
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> rgba_pixels);

/// Codifica e salva atomicamente um arquivo PNG RGBA8 no disco.
[[nodiscard]] std::expected<void, std::string> save_png_rgba8(
    const std::string& path,
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> rgba_pixels);

/// Carrega um MultiLayerSprite25D a partir de mapas PNG (albedo obrigatório; normal/drmo/emissive opcionais).
[[nodiscard]] std::expected<art::MultiLayerSprite25D, std::string> load_multilayer_sprite_png(
    const std::string& albedo_png,
    const std::string& normal_png = {},
    const std::string& drmo_png = {},
    const std::string& emissive_png = {});

/// Exporta os 4 canais de um MultiLayerSprite25D para:
///   <out_prefix>_albedo.png, <out_prefix>_normal.png, <out_prefix>_drmo.png, <out_prefix>_emissive.png.
[[nodiscard]] std::expected<void, std::string> save_multilayer_sprite_png(
    const art::MultiLayerSprite25D& sprite,
    const std::string& out_prefix);

} // namespace umbra::assets
