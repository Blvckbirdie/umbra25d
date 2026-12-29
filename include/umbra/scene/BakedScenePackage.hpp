#pragma once

#include "umbra/scene/SceneSerializer.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace umbra::scene {

/// Authoring-to-runtime binary scene baker (inspired by DOTS Baker<T> and data-driven asset pipelines).
/// Validates SceneDescriptor invariants (finite floats, valid AABBs) and serializes to a compact
/// little-endian binary blob ("UMBS" v1) protected by CRC32 for fast runtime loading without text parsing.
class SceneBaker {
public:
    static constexpr uint32_t kMagic = 0x53424D55u; // "UMBS" little-endian
    static constexpr uint32_t kFormatVersion = 1u;

    struct Header {
        uint32_t magic = kMagic;
        uint32_t version = kFormatVersion;
        uint32_t payload_bytes = 0u;
        uint32_t crc32 = 0u;
        uint32_t platform_count = 0u;
        uint32_t light_count = 0u;
        uint32_t slope_count = 0u;
        uint32_t pillar_count = 0u;
        uint32_t enemy_count = 0u;
        uint32_t reserved = 0u;
    };
    static_assert(sizeof(Header) == 40u);

    [[nodiscard]] static uint32_t crc32(std::span<const uint8_t> bytes) noexcept;

    [[nodiscard]] static std::expected<void, std::string> validate_for_bake(const SceneDescriptor& scene);

    [[nodiscard]] static std::expected<std::vector<uint8_t>, std::string> bake_to_bytes(
        const SceneDescriptor& scene);

    [[nodiscard]] static std::expected<SceneDescriptor, std::string> load_from_bytes(
        std::span<const uint8_t> bytes);

    [[nodiscard]] static std::expected<void, std::string> bake_to_file(
        const std::string& out_path,
        const SceneDescriptor& scene);

    [[nodiscard]] static std::expected<SceneDescriptor, std::string> load_from_file(
        const std::string& path);
};

} // namespace umbra::scene
