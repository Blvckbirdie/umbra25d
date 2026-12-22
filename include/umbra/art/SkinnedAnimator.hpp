#pragma once

#include "umbra/assets/GltfModel.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace umbra::art {

struct EvaluatedPose {
    std::vector<math::Mat4> local_matrices{};
    std::vector<math::Mat4> world_matrices{};
    std::vector<math::Mat4> bone_palette{};
    math::Vec3 weapon_base_world{};
    math::Vec3 weapon_tip_world{};
    bool has_weapon_sockets = false;
};

class SkinnedAnimator {
public:
    static void evaluate_clip(
        const assets::GltfModel& model,
        uint32_t clip_index,
        float time_sec,
        bool loop,
        EvaluatedPose& out_pose) noexcept;

    static void evaluate_blended(
        const assets::GltfModel& model,
        uint32_t clip_a,
        float time_a,
        uint32_t clip_b,
        float time_b,
        float blend_weight,
        bool loop,
        EvaluatedPose& out_pose) noexcept;

    static void evaluate_bind_pose(
        const assets::GltfModel& model,
        EvaluatedPose& out_pose) noexcept;
};

void skin_vertices_lbs(
    const assets::MeshPrimitive& prim,
    std::span<const math::Mat4> bone_palette,
    std::span<math::Vec3> out_positions,
    std::span<math::Vec3> out_normals) noexcept;

} // namespace umbra::art
