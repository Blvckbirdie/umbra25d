#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace umbra::assets {

inline constexpr uint32_t kMaxSkinJoints = 64;

struct SkinnedVertex {
    math::Vec3 position{};
    math::Vec3 normal{0.0f, 0.0f, 1.0f};
    math::Vec2 uv{};
    std::array<uint16_t, 4> joints{0, 0, 0, 0};
    math::Vec4 weights{1.0f, 0.0f, 0.0f, 0.0f};
    math::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct PbrMaterial {
    std::string name{};
    math::Vec4 base_color{0.20f, 0.22f, 0.30f, 1.0f};
    float metallic = 0.85f;
    float roughness = 0.25f;
    math::Vec3 emissive{0.0f, 0.0f, 0.0f};
    float rim_mask = 1.0f;
};

struct MeshPrimitive {
    std::vector<SkinnedVertex> vertices{};
    std::vector<uint32_t> indices{};
    int32_t material_index = 0;
};

struct SkeletonJoint {
    std::string name{};
    int32_t parent = -1;
    math::Vec3 bind_translation{};
    math::Quat bind_rotation = math::Quat::identity();
    math::Vec3 bind_scale{1.0f, 1.0f, 1.0f};
    math::Mat4 inverse_bind_matrix = math::Mat4::identity();
};

enum class AnimTargetPath : uint8_t {
    Translation = 0,
    Rotation = 1,
    Scale = 2
};

struct AnimChannel {
    uint32_t joint_index = 0;
    AnimTargetPath path = AnimTargetPath::Rotation;
    std::vector<float> times{};
    std::vector<math::Vec4> values{};
};

struct AnimationClip {
    std::string name{};
    float duration = 0.0f;
    std::vector<AnimChannel> channels{};
};

struct GltfModel {
    std::string name{};
    std::vector<MeshPrimitive> primitives{};
    std::vector<PbrMaterial> materials{};
    std::vector<SkeletonJoint> joints{};
    std::vector<AnimationClip> clips{};
    int32_t weapon_base_joint = -1;
    int32_t weapon_tip_joint = -1;

    [[nodiscard]] std::size_t total_vertex_count() const noexcept {
        std::size_t total = 0;
        for (const auto& p : primitives) {
            total += p.vertices.size();
        }
        return total;
    }

    [[nodiscard]] std::size_t total_triangle_count() const noexcept {
        std::size_t total = 0;
        for (const auto& p : primitives) {
            total += p.indices.size() / 3;
        }
        return total;
    }
};

} // namespace umbra::assets
