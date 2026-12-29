#pragma once

#include "umbra/art/Art25D.hpp"
#include "umbra/art/ProceduralAssets.hpp"
#include "umbra/art/SkinnedAnimator.hpp"
#include "umbra/assets/GltfModel.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace umbra::art {

struct BakeConfig {
    uint32_t frame_width = 96;
    uint32_t frame_height = 128;
    uint32_t supersample = 2; // 1 or 2
    float yaw_degrees = 20.0f;
    float pitch_degrees = -6.0f;
    float ortho_half_height = 1.30f;
    float center_y = 0.95f;
    bool flip_x = false;
};

struct BakedFrameMeta {
    uint32_t frame_index = 0;
    float time_sec = 0.0f;
    math::Vec2 weapon_base_uv{};
    math::Vec2 weapon_tip_uv{};
};

struct BakedSpriteSheet25D {
    uint32_t frame_width = 0;
    uint32_t frame_height = 0;
    uint32_t frame_count = 0;
    MultiLayerSprite25D atlas{};
    std::vector<BakedFrameMeta> frames{};
};

class Baker3Dto25D {
public:
    [[nodiscard]] static MultiLayerSprite25D bake_single_frame(
        const assets::GltfModel& model,
        const EvaluatedPose& pose,
        const BakeConfig& cfg = {});

    [[nodiscard]] static BakedSpriteSheet25D bake_animation_strip(
        const assets::GltfModel& model,
        uint32_t clip_index,
        uint32_t num_frames,
        const BakeConfig& cfg = {});

    [[nodiscard]] static MultiLayerSprite25D extract_frame(
        const BakedSpriteSheet25D& sheet,
        uint32_t frame_index);

    [[nodiscard]] static bool export_sheet_channels_ppm(
        const BakedSpriteSheet25D& sheet,
        const std::string& out_prefix);

    /// Rasterizes a ProceduralMesh25D using a tileable PbrTextureSet (albedo/normal/roughness/metallic/AO)
    /// and HdriSkyMap IBL directly into a MultiLayerSprite25D.
    [[nodiscard]] static MultiLayerSprite25D bake_procedural_mesh(
        const ProceduralMesh25D& mesh,
        const PbrTextureSet& pbr,
        const HdriSkyMap& hdri,
        uint32_t out_width = 160u,
        uint32_t out_height = 160u,
        float yaw_degrees = 18.0f,
        float pitch_degrees = -8.0f);
};

} // namespace umbra::art
