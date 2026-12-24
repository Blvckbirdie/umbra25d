#include "umbra/art/SkinnedAnimator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace umbra::art {

namespace {

using math::Mat4;
using math::Quat;
using math::Vec3;
using math::Vec4;
using math::clamp;
using math::lerp;
using math::normalize;
using math::saturate;

struct JointTrs {
    Vec3 t{};
    Quat r = Quat::identity();
    Vec3 s{1.0f, 1.0f, 1.0f};
};

[[nodiscard]] float wrap_or_clamp_time(float time_sec, float duration, bool loop) noexcept {
    if (!std::isfinite(time_sec) || !std::isfinite(duration) || duration <= 1e-6f) {
        return 0.0f;
    }
    if (!loop) {
        return clamp(time_sec, 0.0f, duration);
    }
    float t = std::fmod(time_sec, duration);
    if (!std::isfinite(t)) {
        return 0.0f;
    }
    if (t < 0.0f) {
        t += duration;
    }
    return t;
}

[[nodiscard]] Vec4 sample_channel_raw(
    const assets::AnimChannel& ch,
    float time_sec,
    bool is_rotation) noexcept {
    const std::size_t n = std::min(ch.times.size(), ch.values.size());
    if (n == 0u) {
        return is_rotation ? Vec4{0.0f, 0.0f, 0.0f, 1.0f} : Vec4{0.0f, 0.0f, 0.0f, 0.0f};
    }
    if (!std::isfinite(time_sec)) {
        time_sec = 0.0f;
    }
    if (n == 1u || !std::isfinite(ch.times.front()) || time_sec <= ch.times.front()) {
        return ch.values.front();
    }
    if (!std::isfinite(ch.times[n - 1u]) || time_sec >= ch.times[n - 1u]) {
        return ch.values[n - 1u];
    }

    // Safe binary search resistant to NaN or unsorted timestamps (indices guaranteed in [0, n - 1])
    std::size_t lo = 0u;
    std::size_t hi = n - 1u;
    while (lo + 1u < hi) {
        const std::size_t mid = lo + ((hi - lo) >> 1u);
        const float tm = ch.times[mid];
        if (!std::isfinite(tm) || tm <= time_sec) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const std::size_t i0 = std::min(lo, n - 1u);
    const std::size_t i1 = std::min(hi, n - 1u);

    const float t0 = ch.times[i0];
    const float t1 = ch.times[i1];
    const float span = (std::isfinite(t0) && std::isfinite(t1)) ? (t1 - t0) : 0.0f;
    const float alpha = span > 1e-6f ? saturate((time_sec - t0) / span) : 0.0f;

    const Vec4& v0 = ch.values[i0];
    const Vec4& v1 = ch.values[i1];
    if (is_rotation) {
        const Quat q0 = Quat::normalize({v0.x, v0.y, v0.z, v0.w});
        const Quat q1 = Quat::normalize({v1.x, v1.y, v1.z, v1.w});
        const Quat q = Quat::slerp(q0, q1, alpha);
        return {q.x, q.y, q.z, q.w};
    }
    return {
        lerp(v0.x, v1.x, alpha),
        lerp(v0.y, v1.y, alpha),
        lerp(v0.z, v1.z, alpha),
        lerp(v0.w, v1.w, alpha)
    };
}

void init_bind_trs(
    const assets::GltfModel& model,
    std::span<JointTrs> trs_out) noexcept {
    const std::size_t n = std::min(model.joints.size(), trs_out.size());
    for (std::size_t j = 0; j < n; ++j) {
        const assets::SkeletonJoint& joint = model.joints[j];
        trs_out[j].t = joint.bind_translation;
        trs_out[j].r = Quat::normalize(joint.bind_rotation);
        trs_out[j].s = joint.bind_scale;
    }
}

void apply_clip_to_trs(
    const assets::AnimationClip& clip,
    float time_sec,
    bool loop,
    std::span<JointTrs> trs_io) noexcept {
    const float t = wrap_or_clamp_time(time_sec, clip.duration, loop);
    for (const assets::AnimChannel& ch : clip.channels) {
        if (ch.joint_index >= trs_io.size()) {
            continue;
        }
        if (ch.times.empty() || ch.values.empty()) {
            continue;
        }
        JointTrs& dst = trs_io[ch.joint_index];
        switch (ch.path) {
            case assets::AnimTargetPath::Translation: {
                const Vec4 v = sample_channel_raw(ch, t, false);
                dst.t = {v.x, v.y, v.z};
                break;
            }
            case assets::AnimTargetPath::Rotation: {
                const Vec4 v = sample_channel_raw(ch, t, true);
                dst.r = Quat::normalize({v.x, v.y, v.z, v.w});
                break;
            }
            case assets::AnimTargetPath::Scale: {
                const Vec4 v = sample_channel_raw(ch, t, false);
                dst.s = {v.x, v.y, v.z};
                break;
            }
        }
    }
}

void ensure_pose_storage(std::size_t joint_count, EvaluatedPose& out_pose) noexcept {
    if (out_pose.local_matrices.size() != joint_count) {
        out_pose.local_matrices.resize(joint_count);
    }
    if (out_pose.world_matrices.size() != joint_count) {
        out_pose.world_matrices.resize(joint_count);
    }
    if (out_pose.bone_palette.size() != joint_count) {
        out_pose.bone_palette.resize(joint_count);
    }
}

void finalize_pose_from_trs(
    const assets::GltfModel& model,
    std::span<const JointTrs> trs,
    EvaluatedPose& out_pose) noexcept {
    const std::size_t joint_count = std::min({model.joints.size(), trs.size(), static_cast<std::size_t>(assets::kMaxSkinJoints)});
    ensure_pose_storage(joint_count, out_pose);

    if (joint_count == 0u) {
        out_pose.weapon_base_world = {};
        out_pose.weapon_tip_world = {};
        out_pose.has_weapon_sockets = false;
        return;
    }

    for (std::size_t j = 0u; j < joint_count; ++j) {
        out_pose.local_matrices[j] = Mat4::from_trs(trs[j].t, trs[j].r, trs[j].s);
    }

    // Cycle-safe parent -> child propagation supporting arbitrary joint ordering (zero heap alloc).
    // state: 0 = unvisited, 1 = visiting (active chain), 2 = resolved
    std::array<uint8_t, assets::kMaxSkinJoints> state{};
    std::array<std::size_t, assets::kMaxSkinJoints> chain{};

    for (std::size_t j = 0u; j < joint_count; ++j) {
        if (state[j] == 2u) {
            continue;
        }

        std::size_t chain_len = 0u;
        std::size_t cur = j;
        bool has_cycle = false;

        while (cur < joint_count && state[cur] == 0u && chain_len < assets::kMaxSkinJoints) {
            state[cur] = 1u;
            chain[chain_len++] = cur;
            const int32_t parent = model.joints[cur].parent;
            if (parent < 0 || static_cast<std::size_t>(parent) >= joint_count) {
                break;
            }
            const std::size_t p_idx = static_cast<std::size_t>(parent);
            if (state[p_idx] == 1u) {
                has_cycle = true;
                break;
            }
            if (state[p_idx] == 2u) {
                break;
            }
            cur = p_idx;
        }

        if (has_cycle) {
            for (std::size_t k = 0u; k < chain_len; ++k) {
                const std::size_t idx = chain[k];
                out_pose.world_matrices[idx] = Mat4::identity();
                state[idx] = 2u;
            }
        } else {
            for (std::size_t k = chain_len; k > 0u; --k) {
                const std::size_t idx = chain[k - 1u];
                const int32_t parent = model.joints[idx].parent;
                if (parent >= 0 && static_cast<std::size_t>(parent) < joint_count &&
                    state[static_cast<std::size_t>(parent)] == 2u) {
                    out_pose.world_matrices[idx] = Mat4::multiply(
                        out_pose.world_matrices[static_cast<std::size_t>(parent)],
                        out_pose.local_matrices[idx]);
                } else {
                    out_pose.world_matrices[idx] = out_pose.local_matrices[idx];
                }
                state[idx] = 2u;
            }
        }
    }

    for (std::size_t j = 0; j < joint_count; ++j) {
        out_pose.bone_palette[j] = Mat4::multiply(out_pose.world_matrices[j], model.joints[j].inverse_bind_matrix);
    }

    const int32_t base_j = model.weapon_base_joint;
    const int32_t tip_j = model.weapon_tip_joint;
    if (base_j >= 0 && tip_j >= 0 &&
        static_cast<std::size_t>(base_j) < joint_count &&
        static_cast<std::size_t>(tip_j) < joint_count) {
        out_pose.weapon_base_world =
            out_pose.world_matrices[static_cast<std::size_t>(base_j)].transform_point({0.0f, 0.0f, 0.0f});
        out_pose.weapon_tip_world =
            out_pose.world_matrices[static_cast<std::size_t>(tip_j)].transform_point({0.0f, 0.0f, 0.0f});
        out_pose.has_weapon_sockets = true;
    } else {
        out_pose.weapon_base_world = {};
        out_pose.weapon_tip_world = {};
        out_pose.has_weapon_sockets = false;
    }
}

} // namespace

void SkinnedAnimator::evaluate_bind_pose(
    const assets::GltfModel& model,
    EvaluatedPose& out_pose) noexcept {
    const std::size_t joint_count = std::min<std::size_t>(model.joints.size(), assets::kMaxSkinJoints);
    std::array<JointTrs, assets::kMaxSkinJoints> trs_buf{};
    const std::span<JointTrs> trs(trs_buf.data(), joint_count);
    init_bind_trs(model, trs);
    finalize_pose_from_trs(model, trs, out_pose);
}

void SkinnedAnimator::evaluate_clip(
    const assets::GltfModel& model,
    uint32_t clip_index,
    float time_sec,
    bool loop,
    EvaluatedPose& out_pose) noexcept {
    const std::size_t joint_count = std::min<std::size_t>(model.joints.size(), assets::kMaxSkinJoints);
    std::array<JointTrs, assets::kMaxSkinJoints> trs_buf{};
    const std::span<JointTrs> trs(trs_buf.data(), joint_count);
    init_bind_trs(model, trs);

    if (clip_index < model.clips.size()) {
        apply_clip_to_trs(model.clips[clip_index], time_sec, loop, trs);
    }

    finalize_pose_from_trs(model, trs, out_pose);
}

void SkinnedAnimator::evaluate_blended(
    const assets::GltfModel& model,
    uint32_t clip_a,
    float time_a,
    uint32_t clip_b,
    float time_b,
    float blend_weight,
    bool loop,
    EvaluatedPose& out_pose) noexcept {
    const std::size_t joint_count = std::min<std::size_t>(model.joints.size(), assets::kMaxSkinJoints);
    std::array<JointTrs, assets::kMaxSkinJoints> trs_a_buf{};
    std::array<JointTrs, assets::kMaxSkinJoints> trs_b_buf{};
    std::array<JointTrs, assets::kMaxSkinJoints> trs_out_buf{};

    const std::span<JointTrs> trs_a(trs_a_buf.data(), joint_count);
    const std::span<JointTrs> trs_b(trs_b_buf.data(), joint_count);
    const std::span<JointTrs> trs_out(trs_out_buf.data(), joint_count);

    init_bind_trs(model, trs_a);
    init_bind_trs(model, trs_b);

    if (clip_a < model.clips.size()) {
        apply_clip_to_trs(model.clips[clip_a], time_a, loop, trs_a);
    }
    if (clip_b < model.clips.size()) {
        apply_clip_to_trs(model.clips[clip_b], time_b, loop, trs_b);
    }

    const float w = saturate(blend_weight);
    for (std::size_t j = 0; j < joint_count; ++j) {
        trs_out[j].t = lerp(trs_a[j].t, trs_b[j].t, w);
        trs_out[j].r = Quat::slerp(trs_a[j].r, trs_b[j].r, w);
        trs_out[j].s = lerp(trs_a[j].s, trs_b[j].s, w);
    }

    finalize_pose_from_trs(model, trs_out, out_pose);
}

void skin_vertices_lbs(
    const assets::MeshPrimitive& prim,
    std::span<const Mat4> bone_palette,
    std::span<Vec3> out_positions,
    std::span<Vec3> out_normals) noexcept {
    const std::size_t count = std::min({prim.vertices.size(), out_positions.size(), out_normals.size()});
    if (count == 0) {
        return;
    }

    if (bone_palette.empty()) {
        for (std::size_t i = 0; i < count; ++i) {
            out_positions[i] = prim.vertices[i].position;
            out_normals[i] = normalize(prim.vertices[i].normal);
        }
        return;
    }

    const std::size_t palette_size = bone_palette.size();
    for (std::size_t i = 0; i < count; ++i) {
        const assets::SkinnedVertex& v = prim.vertices[i];
        const std::array<float, 4> raw_w{v.weights.x, v.weights.y, v.weights.z, v.weights.w};

        float weight_sum = 0.0f;
        for (std::size_t k = 0; k < 4; ++k) {
            if (raw_w[k] > 0.0f && static_cast<std::size_t>(v.joints[k]) < palette_size) {
                weight_sum += raw_w[k];
            }
        }

        if (weight_sum <= 1e-6f) {
            out_positions[i] = v.position;
            out_normals[i] = normalize(v.normal);
            continue;
        }

        const float inv_sum = 1.0f / weight_sum;
        Vec3 pos_acc{};
        Vec3 nrm_acc{};
        for (std::size_t k = 0; k < 4; ++k) {
            const float wk = raw_w[k];
            const std::size_t j = static_cast<std::size_t>(v.joints[k]);
            if (wk <= 0.0f || j >= palette_size) {
                continue;
            }
            const float w_norm = wk * inv_sum;
            const Mat4& bone = bone_palette[j];
            pos_acc += bone.transform_point(v.position) * w_norm;
            nrm_acc += bone.transform_dir(v.normal) * w_norm;
        }

        out_positions[i] = pos_acc;
        const float n_len = math::length(nrm_acc);
        out_normals[i] = n_len > 1e-6f ? (nrm_acc * (1.0f / n_len)) : normalize(v.normal);
    }
}

} // namespace umbra::art
