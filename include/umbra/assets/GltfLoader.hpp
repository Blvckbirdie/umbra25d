#pragma once

#include "umbra/assets/GltfModel.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::assets {

/// Carrega um modelo glTF 2.0 a partir de um buffer em memória.
/// Auto-detecta binário GLB v2 (magic "glTF") ou documento JSON .gltf (com data URI Base64 ou .bin em base_dir).
[[nodiscard]] std::expected<GltfModel, std::string> load_gltf_from_memory(
    std::span<const uint8_t> bytes,
    std::string_view base_dir = {});

/// Carrega um arquivo .glb ou .gltf do disco.
[[nodiscard]] std::expected<GltfModel, std::string> load_gltf_file(const std::string& path);

/// Exporta um GltfModel para o formato binário GLB 2.0 compatível com a especificação Khronos.
[[nodiscard]] std::expected<std::vector<uint8_t>, std::string> export_glb(const GltfModel& model);

/// Exporta e grava um arquivo GLB 2.0 no disco de forma atômica.
[[nodiscard]] std::expected<void, std::string> save_glb_file(
    const std::string& path,
    const GltfModel& model);

/// Fábrica procedural de modelos 3D articulados prontos para o pipeline glTF 2.0 do Umbra25D.
class ProceduralGltfFactory {
public:
    /// Constrói o Shadow Hunter 3D articulado (12 joints, materiais PBR/HDR, malha 3D suave e clipes Idle/HeavySlash).
    [[nodiscard]] static GltfModel create_articulated_shadow_hunter();
};

} // namespace umbra::assets
