#pragma once

#include "umbra/scene/SceneSerializer.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace umbra::scene {

struct TiledImportOptions {
    float pixels_per_meter = 32.0f;
    bool merge_tile_runs = true;
};

/// Importa um mapa Tiled JSON (.tmj / .json) a partir de texto em memória para SceneDescriptor.
/// Suporta camadas tilelayer (solid / one_way com mesclagem gulosa horizontal em AABBs)
/// e objectgroup (platform, one_way, slope polyline, light, enemy, pillar, player_spawn),
/// convertendo coordenadas Y-down em pixels do Tiled para Y-up em metros do Umbra25D.
[[nodiscard]] std::expected<SceneDescriptor, std::string> load_tiled_tmj_text(
    std::string_view json_text,
    const TiledImportOptions& opts = {});

/// Carrega e importa um arquivo Tiled JSON (.tmj / .json) do disco para SceneDescriptor.
[[nodiscard]] std::expected<SceneDescriptor, std::string> load_tiled_tmj_file(
    const std::string& path,
    const TiledImportOptions& opts = {});

} // namespace umbra::scene
