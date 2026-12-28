#pragma once

#include "umbra/art/Flipbook.hpp"
#include "umbra/math/Math.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::art {

enum class InterpMode : uint8_t {
    Step = 0,
    Linear = 1,
    CubicEase = 2
};

struct Transform2D {
    math::Vec2 pos{0.0f, 0.0f};
    float rotation_rad = 0.0f;
    math::Vec2 scale{1.0f, 1.0f};
};

struct Bone2D {
    std::string name{};
    int32_t parent_index = -1;
    float length = 0.5f;
    Transform2D bind_pose{};
};

struct Skeleton2D {
    std::string name{};
    std::vector<Bone2D> bones{};

    [[nodiscard]] int32_t find_bone(std::string_view bone_name) const noexcept;
};

struct Keyframe2D {
    float time_sec = 0.0f;
    float value = 0.0f;
    InterpMode interp = InterpMode::Linear;
};

struct BoneTrack2D {
    int32_t bone_index = -1;
    std::vector<Keyframe2D> pos_x{};
    std::vector<Keyframe2D> pos_y{};
    std::vector<Keyframe2D> rotation_rad{};
    std::vector<Keyframe2D> scale_x{};
    std::vector<Keyframe2D> scale_y{};
};

struct AnimationEvent2D {
    float time_sec = 0.0f;
    std::string name{};
    std::string param{};
};

struct AnimationClip2D {
    std::string name{};
    float duration_sec = 0.5f;
    bool loop = true;
    std::vector<BoneTrack2D> tracks{};
    std::vector<AnimationEvent2D> events{};
    // Optional sprite flipbook frames (populated by Aseprite / Motion Studio importers)
    std::vector<UvRect> sprite_frames{};
    std::vector<float> frame_durations_sec{};
};

struct Pose2D {
    std::vector<Transform2D> local{};
    std::vector<Transform2D> world{};

    void resize(std::size_t bone_count);
};

/// Avalia a pose esqueletal 2D em time_sec (interpolação Step/Linear/CubicEase + hierarquia pai→filho).
void evaluate_skeleton_clip_2d(
    const Skeleton2D& skel,
    const AnimationClip2D& clip,
    float time_sec,
    Pose2D& out_pose);

/// Mistura (cross-fade) duas poses locais e recalcula transformações globais.
void blend_poses_2d(
    const Skeleton2D& skel,
    const Pose2D& pose_a,
    const Pose2D& pose_b,
    float weight_b,
    Pose2D& out_pose);

/// Coleta eventos disparados no intervalo (prev_time, curr_time] considerando loop.
void collect_clip_events_2d(
    const AnimationClip2D& clip,
    float prev_time_sec,
    float curr_time_sec,
    std::vector<AnimationEvent2D>& out_events);

/// Solver analítico de IK 2-ossos (ex.: apoio de pé em terreno ou alcance de espada).
struct TwoBoneIkResult {
    float angle_root_rad = 0.0f;
    float angle_mid_rad = 0.0f;
    bool reached = false;
};

[[nodiscard]] TwoBoneIkResult solve_two_bone_ik_2d(
    math::Vec2 root_pos,
    float len1,
    float len2,
    math::Vec2 target_pos,
    bool bend_positive = true) noexcept;

// ============================================================================
// Máquina de Estados Editável (AnimStateMachine2D)
// ============================================================================

enum class AnimCondOp : uint8_t {
    FloatGreater = 0,
    FloatLess = 1,
    BoolTrue = 2,
    BoolFalse = 3,
    Trigger = 4,
    ClipFinished = 5
};

struct AnimTransition2D {
    std::string from_state{}; // "*" = qualquer estado
    std::string to_state{};
    std::string param_name{};
    AnimCondOp op = AnimCondOp::Trigger;
    float threshold = 0.0f;
    float blend_duration_sec = 0.12f;
    int32_t priority = 0;
};

struct AnimStateNode2D {
    std::string name{};
    std::string clip_name{};
    float speed = 1.0f;
    bool loop = true;
};

class AnimStateMachine2D {
public:
    void add_state(AnimStateNode2D state);
    void add_transition(AnimTransition2D transition);

    void set_float(std::string_view name, float value);
    void set_bool(std::string_view name, bool value);
    void fire_trigger(std::string_view name);
    [[nodiscard]] float get_float(std::string_view name) const noexcept;
    [[nodiscard]] bool get_bool(std::string_view name) const noexcept;

    bool set_current_state(std::string_view name);
    void step(float dt, std::span<const AnimationClip2D> clips);

    [[nodiscard]] std::string_view current_state() const noexcept { return current_state_; }
    [[nodiscard]] std::string_view previous_state() const noexcept { return prev_state_; }
    [[nodiscard]] float current_time() const noexcept { return current_time_; }
    [[nodiscard]] float previous_time() const noexcept { return prev_time_; }
    [[nodiscard]] float blend_alpha() const noexcept { return blend_alpha_; }
    [[nodiscard]] const std::vector<AnimStateNode2D>& states() const noexcept { return states_; }
    [[nodiscard]] const std::vector<AnimTransition2D>& transitions() const noexcept { return transitions_; }

    /// Serialização JSON editável para uso pelo Editor / Motion Studio.
    [[nodiscard]] std::string to_json() const;
    [[nodiscard]] static std::expected<AnimStateMachine2D, std::string> from_json(std::string_view json);

private:
    struct FloatParam { std::string name; float value = 0.0f; };
    struct BoolParam { std::string name; bool value = false; };

    [[nodiscard]] const AnimStateNode2D* find_state(std::string_view name) const noexcept;
    [[nodiscard]] const AnimationClip2D* find_clip(std::string_view name, std::span<const AnimationClip2D> clips) const noexcept;

    std::vector<AnimStateNode2D> states_{};
    std::vector<AnimTransition2D> transitions_{};
    std::vector<FloatParam> floats_{};
    std::vector<BoolParam> bools_{};
    std::vector<std::string> triggers_{};

    std::string current_state_{};
    std::string prev_state_{};
    float current_time_ = 0.0f;
    float prev_time_ = 0.0f;
    float blend_duration_ = 0.0f;
    float blend_elapsed_ = 0.0f;
    float blend_alpha_ = 1.0f;
};

// ============================================================================
// Importadores Aseprite JSON, Spine JSON e Motion Studio JSON
// ============================================================================

struct SpineImportResult {
    Skeleton2D skeleton{};
    std::vector<AnimationClip2D> clips{};
};

/// Importa JSON exportado pelo Aseprite (`frames` + `meta.size` + `meta.frameTags`).
[[nodiscard]] std::expected<std::vector<AnimationClip2D>, std::string>
import_aseprite_json(std::string_view json_text);

/// Importa esqueleto e animações do JSON exportado pelo Spine (`bones` + `animations`).
[[nodiscard]] std::expected<SpineImportResult, std::string>
import_spine_json(std::string_view json_text);

/// Cria um rig humanoide 2D canônico (quadril→tronco→cabeça, braços e pernas) pronto para o Motion Studio.
[[nodiscard]] Skeleton2D make_humanoid_rig_2d();

} // namespace umbra::art
