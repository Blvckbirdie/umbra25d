#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::input {

enum class SemanticAction : std::uint8_t {
    MoveLeft = 0u,
    MoveRight,
    MoveUp,
    MoveDown,
    Jump,
    Attack,
    Dodge,
    Slot1,
    Slot2,
    Slot3,
    Slot4,
    Potion,
    Pause,
    Confirm,
    Cancel,
    Count
};

inline constexpr std::size_t kSemanticActionCount = static_cast<std::size_t>(SemanticAction::Count);

enum class InputDeviceKind : std::uint8_t {
    Keyboard = 0u,
    Gamepad = 1u,
    Touch = 2u
};

// Platform-neutral key/gamepad codes (decoupled from GLFW so gameplay/UI never include GLFW).
inline constexpr std::uint32_t kKeyNone = 0u;
inline constexpr std::uint32_t kKeyA = 65u;
inline constexpr std::uint32_t kKeyD = 68u;
inline constexpr std::uint32_t kKeyE = 69u;
inline constexpr std::uint32_t kKeyJ = 74u;
inline constexpr std::uint32_t kKeyK = 75u;
inline constexpr std::uint32_t kKeyP = 80u;
inline constexpr std::uint32_t kKeyQ = 81u;
inline constexpr std::uint32_t kKeyR = 82u;
inline constexpr std::uint32_t kKeyS = 83u;
inline constexpr std::uint32_t kKeyU = 85u;
inline constexpr std::uint32_t kKeyW = 87u;
inline constexpr std::uint32_t kKey1 = 49u;
inline constexpr std::uint32_t kKey2 = 50u;
inline constexpr std::uint32_t kKey3 = 51u;
inline constexpr std::uint32_t kKey4 = 52u;
inline constexpr std::uint32_t kKeySpace = 32u;
inline constexpr std::uint32_t kKeyEnter = 257u;
inline constexpr std::uint32_t kKeyEscape = 256u;
inline constexpr std::uint32_t kKeyShift = 340u;
inline constexpr std::uint32_t kKeyUp = 265u;
inline constexpr std::uint32_t kKeyDown = 264u;
inline constexpr std::uint32_t kKeyLeft = 263u;
inline constexpr std::uint32_t kKeyRight = 262u;

inline constexpr std::uint32_t kPadSouth = 1u;   // A / Cross
inline constexpr std::uint32_t kPadEast = 2u;    // B / Circle
inline constexpr std::uint32_t kPadWest = 3u;    // X / Square
inline constexpr std::uint32_t kPadNorth = 4u;   // Y / Triangle
inline constexpr std::uint32_t kPadLB = 5u;
inline constexpr std::uint32_t kPadRB = 6u;
inline constexpr std::uint32_t kPadLT = 7u;
inline constexpr std::uint32_t kPadRT = 8u;
inline constexpr std::uint32_t kPadStart = 9u;
inline constexpr std::uint32_t kPadBack = 10u;
inline constexpr std::uint32_t kPadDpadUp = 11u;
inline constexpr std::uint32_t kPadDpadDown = 12u;
inline constexpr std::uint32_t kPadDpadLeft = 13u;
inline constexpr std::uint32_t kPadDpadRight = 14u;

struct ActionBinding {
    std::uint32_t keyboard_code = kKeyNone;
    std::uint32_t gamepad_code = 0u;
};

struct InputBindings {
    std::array<ActionBinding, kSemanticActionCount> actions{};

    [[nodiscard]] static InputBindings defaults() noexcept;
    void reset_to_defaults() noexcept { *this = defaults(); }
    void bind_keyboard(SemanticAction action, std::uint32_t key_code) noexcept;
    void bind_gamepad(SemanticAction action, std::uint32_t pad_code) noexcept;
    [[nodiscard]] ActionBinding get(SemanticAction action) const noexcept;

    /// Returns true if another action already uses key_code/pad_code, writing it to out_conflict.
    [[nodiscard]] bool find_keyboard_conflict(
        SemanticAction action,
        std::uint32_t key_code,
        SemanticAction& out_conflict) const noexcept;
    [[nodiscard]] bool find_gamepad_conflict(
        SemanticAction action,
        std::uint32_t pad_code,
        SemanticAction& out_conflict) const noexcept;

    /// Rebinds key/gamepad button cleanly; if another action already owns that code, swaps them.
    /// Returns true if a swap occurred.
    bool rebind_keyboard_swap(SemanticAction action, std::uint32_t new_key_code) noexcept;
    bool rebind_gamepad_swap(SemanticAction action, std::uint32_t new_pad_code) noexcept;

    /// Deterministic single-line ';' persistence format (matches Save v2 style).
    [[nodiscard]] std::string serialize_kv() const;
    bool deserialize_kv(std::string_view encoded) noexcept;
};

struct SemanticInputState {
    float move_x = 0.0f;
    float move_y = 0.0f;
    std::uint32_t held_mask = 0u;
    std::uint32_t pressed_mask = 0u;
    std::uint32_t released_mask = 0u;
    InputDeviceKind active_device = InputDeviceKind::Keyboard;

    [[nodiscard]] bool is_held(SemanticAction action) const noexcept {
        return (held_mask & (1u << static_cast<std::uint32_t>(action))) != 0u;
    }
    [[nodiscard]] bool was_pressed(SemanticAction action) const noexcept {
        return (pressed_mask & (1u << static_cast<std::uint32_t>(action))) != 0u;
    }
    [[nodiscard]] bool was_released(SemanticAction action) const noexcept {
        return (released_mask & (1u << static_cast<std::uint32_t>(action))) != 0u;
    }

    void set_held(SemanticAction action, bool down) noexcept {
        const std::uint32_t bit = 1u << static_cast<std::uint32_t>(action);
        if (down) {
            held_mask |= bit;
        } else {
            held_mask &= ~bit;
        }
    }

    void compute_edges(std::uint32_t prev_held_mask) noexcept {
        pressed_mask = held_mask & ~prev_held_mask;
        released_mask = ~held_mask & prev_held_mask;
    }

    [[nodiscard]] physics::CharacterInput to_character_input() const noexcept;
};

struct TouchControlsConfig {
    bool show_only_on_touch = true;
    float scale = 1.0f;           // clamped [0.8, 1.4]
    float opacity = 0.78f;        // clamped [0.2, 1.0]
    bool mirrored_left_handed = false;
};

struct LogicalRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] constexpr bool contains(float px, float py) const noexcept {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

struct VirtualTouchButton {
    SemanticAction action = SemanticAction::Attack;
    std::string_view label_key{};
    LogicalRect visual_rect{}; // drawn size in 1920x1080 logical space (>= 64x64)
    LogicalRect hit_rect{};    // expanded hitbox (strictly larger than visual_rect)
    bool is_primary_attack = false;
    bool is_potion = false;
};

struct PointerSample {
    std::uint32_t pointer_id = 0u;
    float logical_x = 0.0f;
    float logical_y = 0.0f;
    bool down = false;
};

struct VirtualJoystick {
    static constexpr float kMinBaseRadiusPx = 72.0f;
    static constexpr float kDefaultDeadzone = 0.18f;

    float base_center_x = 0.0f;
    float base_center_y = 0.0f;
    float base_radius = 96.0f;       // visual radius in 1920x1080 logical space
    float hit_radius = 132.0f;       // strictly larger than visual radius
    float deadzone_ratio = kDefaultDeadzone;

    bool active = false;
    std::uint32_t active_pointer_id = 0u;
    float knob_offset_x = 0.0f;      // clamped inside base_radius
    float knob_offset_y = 0.0f;
    float value_x = 0.0f;            // [-1..1] normalized analog output (post-deadzone)
    float value_y = 0.0f;            // [-1..1] normalized analog output (+down in UI coords)
    float magnitude = 0.0f;          // [0..1]

    void reset() noexcept {
        active = false;
        active_pointer_id = 0u;
        knob_offset_x = 0.0f;
        knob_offset_y = 0.0f;
        value_x = 0.0f;
        value_y = 0.0f;
        magnitude = 0.0f;
    }

    void update(std::span<const PointerSample> pointers) noexcept;
};

class VirtualTouchPad {
public:
    static constexpr float kMinButtonSizePx = 64.0f;
    static constexpr float kSafeMarginPx = 48.0f;

    void set_config(const TouchControlsConfig& cfg) noexcept;
    [[nodiscard]] const TouchControlsConfig& config() const noexcept { return config_; }

    /// Computes responsive 1920x1080-anchored layout: analog joystick left (no arrow D-pad!),
    /// circular action arc + larger Attack + Potion right; mirrored when left-handed.
    void rebuild_layout(float logical_width, float logical_height);

    [[nodiscard]] const std::vector<VirtualTouchButton>& buttons() const noexcept { return buttons_; }
    [[nodiscard]] const VirtualJoystick& joystick() const noexcept { return joystick_; }
    [[nodiscard]] VirtualJoystick& joystick_mut() noexcept { return joystick_; }
    [[nodiscard]] bool should_render(InputDeviceKind active_device) const noexcept {
        return !config_.show_only_on_touch || active_device == InputDeviceKind::Touch;
    }

    /// Evaluates active pointers (simulated fingers in desktop tests, multitouch on mobile) into a semantic mask.
    [[nodiscard]] std::uint32_t sample_pointers(
        std::span<const PointerSample> pointers) const noexcept;

    [[nodiscard]] SemanticInputState evaluate_state(
        std::span<const PointerSample> pointers,
        std::uint32_t prev_held_mask) const noexcept;

    /// Evaluates both the analog virtual joystick AND circular action buttons from active pointers.
    [[nodiscard]] SemanticInputState evaluate_state_with_joystick(
        std::span<const PointerSample> pointers,
        std::uint32_t prev_held_mask) noexcept;

private:
    TouchControlsConfig config_{};
    VirtualJoystick joystick_{};
    std::vector<VirtualTouchButton> buttons_{};
};

[[nodiscard]] std::string_view semantic_action_name(SemanticAction action) noexcept;

} // namespace umbra::input
