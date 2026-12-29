#include "umbra/input/SemanticInput.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace umbra::input {

namespace {

[[nodiscard]] constexpr std::size_t action_index(SemanticAction action) noexcept {
    return static_cast<std::size_t>(action);
}

[[nodiscard]] LogicalRect make_centered_rect(float cx, float cy, float w, float h) noexcept {
    return LogicalRect{cx - w * 0.5f, cy - h * 0.5f, w, h};
}

[[nodiscard]] LogicalRect expand_rect(const LogicalRect& r, float pad) noexcept {
    return LogicalRect{r.x - pad, r.y - pad, r.w + 2.0f * pad, r.h + 2.0f * pad};
}

[[nodiscard]] LogicalRect clamp_rect_to_safe_area(
    LogicalRect r,
    float lw,
    float lh,
    float margin) noexcept {
    const float min_x = margin;
    const float max_x = std::max(min_x, lw - margin - r.w);
    const float min_y = margin;
    const float max_y = std::max(min_y, lh - margin - r.h);
    r.x = math::clamp(r.x, min_x, max_x);
    r.y = math::clamp(r.y, min_y, max_y);
    return r;
}

} // namespace

InputBindings InputBindings::defaults() noexcept {
    InputBindings b{};
    b.actions[action_index(SemanticAction::MoveLeft)]  = {kKeyA,      kPadDpadLeft};
    b.actions[action_index(SemanticAction::MoveRight)] = {kKeyD,      kPadDpadRight};
    b.actions[action_index(SemanticAction::MoveUp)]    = {kKeyW,      kPadDpadUp};
    b.actions[action_index(SemanticAction::MoveDown)]  = {kKeyS,      kPadDpadDown};
    b.actions[action_index(SemanticAction::Jump)]      = {kKeySpace,  kPadSouth};
    b.actions[action_index(SemanticAction::Attack)]    = {kKeyJ,      kPadWest};
    b.actions[action_index(SemanticAction::Dodge)]     = {kKeyShift,  kPadEast};
    b.actions[action_index(SemanticAction::Slot1)]     = {kKey1,      kPadLB};
    b.actions[action_index(SemanticAction::Slot2)]     = {kKey2,      kPadRB};
    b.actions[action_index(SemanticAction::Slot3)]     = {kKey3,      kPadLT};
    b.actions[action_index(SemanticAction::Slot4)]     = {kKey4,      kPadRT};
    b.actions[action_index(SemanticAction::Potion)]    = {kKeyQ,      kPadNorth};
    b.actions[action_index(SemanticAction::Pause)]     = {kKeyP,      kPadStart};
    b.actions[action_index(SemanticAction::Confirm)]   = {kKeyEnter,  kPadSouth};
    b.actions[action_index(SemanticAction::Cancel)]    = {kKeyEscape, kPadEast};
    return b;
}

void InputBindings::bind_keyboard(SemanticAction action, std::uint32_t key_code) noexcept {
    const std::size_t idx = action_index(action);
    if (idx < kSemanticActionCount) {
        actions[idx].keyboard_code = key_code;
    }
}

void InputBindings::bind_gamepad(SemanticAction action, std::uint32_t pad_code) noexcept {
    const std::size_t idx = action_index(action);
    if (idx < kSemanticActionCount) {
        actions[idx].gamepad_code = pad_code;
    }
}

ActionBinding InputBindings::get(SemanticAction action) const noexcept {
    const std::size_t idx = action_index(action);
    return idx < kSemanticActionCount ? actions[idx] : ActionBinding{};
}

bool InputBindings::find_keyboard_conflict(
    SemanticAction action,
    std::uint32_t key_code,
    SemanticAction& out_conflict) const noexcept {
    if (key_code == kKeyNone) return false;
    const std::size_t self_idx = action_index(action);
    for (std::size_t i = 0u; i < kSemanticActionCount; ++i) {
        if (i != self_idx && actions[i].keyboard_code == key_code) {
            out_conflict = static_cast<SemanticAction>(i);
            return true;
        }
    }
    return false;
}

bool InputBindings::find_gamepad_conflict(
    SemanticAction action,
    std::uint32_t pad_code,
    SemanticAction& out_conflict) const noexcept {
    if (pad_code == 0u) return false;
    const std::size_t self_idx = action_index(action);
    for (std::size_t i = 0u; i < kSemanticActionCount; ++i) {
        if (i != self_idx && actions[i].gamepad_code == pad_code) {
            out_conflict = static_cast<SemanticAction>(i);
            return true;
        }
    }
    return false;
}

bool InputBindings::rebind_keyboard_swap(SemanticAction action, std::uint32_t new_key_code) noexcept {
    const std::size_t idx = action_index(action);
    if (idx >= kSemanticActionCount) return false;
    SemanticAction conflict = SemanticAction::Count;
    const bool swapped = find_keyboard_conflict(action, new_key_code, conflict);
    const std::uint32_t prev = actions[idx].keyboard_code;
    actions[idx].keyboard_code = new_key_code;
    if (swapped) {
        actions[action_index(conflict)].keyboard_code = prev;
    }
    return swapped;
}

bool InputBindings::rebind_gamepad_swap(SemanticAction action, std::uint32_t new_pad_code) noexcept {
    const std::size_t idx = action_index(action);
    if (idx >= kSemanticActionCount) return false;
    SemanticAction conflict = SemanticAction::Count;
    const bool swapped = find_gamepad_conflict(action, new_pad_code, conflict);
    const std::uint32_t prev = actions[idx].gamepad_code;
    actions[idx].gamepad_code = new_pad_code;
    if (swapped) {
        actions[action_index(conflict)].gamepad_code = prev;
    }
    return swapped;
}

std::string InputBindings::serialize_kv() const {
    std::string out;
    out.reserve(256u);
    for (std::size_t i = 0u; i < kSemanticActionCount; ++i) {
        if (i > 0u) out.push_back(';');
        out += std::to_string(i);
        out.push_back('=');
        out += std::to_string(actions[i].keyboard_code);
        out.push_back(',');
        out += std::to_string(actions[i].gamepad_code);
    }
    return out;
}

bool InputBindings::deserialize_kv(std::string_view encoded) noexcept {
    if (encoded.empty()) return false;
    std::size_t parsed = 0u;
    std::size_t pos = 0u;
    auto parse_u32 = [](std::string_view s, std::uint32_t& dst) noexcept -> bool {
        if (s.empty()) return false;
        std::uint64_t val = 0u;
        for (char c : s) {
            if (c < '0' || c > '9') return false;
            val = val * 10u + static_cast<std::uint64_t>(c - '0');
            if (val > 0xFFFFFFFFull) return false;
        }
        dst = static_cast<std::uint32_t>(val);
        return true;
    };

    while (pos < encoded.size()) {
        const std::size_t sep = encoded.find(';', pos);
        const std::string_view tok = (sep == std::string_view::npos)
                                         ? encoded.substr(pos)
                                         : encoded.substr(pos, sep - pos);
        const std::size_t eq = tok.find('=');
        const std::size_t comma = tok.find(',');
        if (eq != std::string_view::npos && comma != std::string_view::npos && eq < comma) {
            std::uint32_t idx = 0u, kb = 0u, pad = 0u;
            if (parse_u32(tok.substr(0u, eq), idx) &&
                parse_u32(tok.substr(eq + 1u, comma - eq - 1u), kb) &&
                parse_u32(tok.substr(comma + 1u), pad) &&
                idx < kSemanticActionCount) {
                actions[idx] = {kb, pad};
                ++parsed;
            }
        }
        if (sep == std::string_view::npos) break;
        pos = sep + 1u;
    }
    return parsed > 0u;
}

physics::CharacterInput SemanticInputState::to_character_input() const noexcept {
    physics::CharacterInput out{};

    float mx = std::isfinite(move_x) ? move_x : 0.0f;
    if (std::fabs(mx) <= 1e-4f) {
        const float right = is_held(SemanticAction::MoveRight) ? 1.0f : 0.0f;
        const float left = is_held(SemanticAction::MoveLeft) ? 1.0f : 0.0f;
        mx = right - left;
    }
    out.move_x = math::clamp(mx, -1.0f, 1.0f);
    out.jump_held = is_held(SemanticAction::Jump);
    out.jump_pressed = was_pressed(SemanticAction::Jump);
    out.jump_released = was_released(SemanticAction::Jump);
    out.down_held = is_held(SemanticAction::MoveDown) || (std::isfinite(move_y) && move_y > 0.55f);
    out.attack_pressed = was_pressed(SemanticAction::Attack);
    out.backdash_pressed = was_pressed(SemanticAction::Dodge);
    return out;
}

void VirtualTouchPad::set_config(const TouchControlsConfig& cfg) noexcept {
    config_ = cfg;
    config_.scale = std::isfinite(cfg.scale) ? math::clamp(cfg.scale, 0.8f, 1.4f) : 1.0f;
    config_.opacity = std::isfinite(cfg.opacity) ? math::clamp(cfg.opacity, 0.2f, 1.0f) : 0.78f;
}

void VirtualTouchPad::rebuild_layout(float logical_width, float logical_height) {
    buttons_.clear();
    buttons_.reserve(13u);

    const float lw = (std::isfinite(logical_width) && logical_width >= 320.0f) ? logical_width : 1920.0f;
    const float lh = (std::isfinite(logical_height) && logical_height >= 240.0f) ? logical_height : 1080.0f;
    const float s = std::isfinite(config_.scale) ? math::clamp(config_.scale, 0.8f, 1.4f) : 1.0f;
    const float margin = kSafeMarginPx;
    constexpr float kHitPad = 12.0f;

    const float attack_sz = std::max(kMinButtonSizePx, 116.0f * s);
    const float jump_sz   = std::max(kMinButtonSizePx, 82.0f * s);
    const float dodge_sz  = std::max(kMinButtonSizePx, 82.0f * s);
    const float slot_sz   = std::max(kMinButtonSizePx, 68.0f * s);
    const float potion_sz = std::max(kMinButtonSizePx, 72.0f * s);
    const float pause_sz  = std::max(kMinButtonSizePx, 64.0f * s);

    auto push_button = [&](SemanticAction action,
                           std::string_view label_key,
                           LogicalRect visual,
                           bool is_primary_attack,
                           bool is_potion,
                           bool mirror_individual_x) {
        visual = clamp_rect_to_safe_area(visual, lw, lh, margin);
        if (config_.mirrored_left_handed && mirror_individual_x) {
            visual.x = lw - (visual.x + visual.w);
        }
        VirtualTouchButton btn{};
        btn.action = action;
        btn.label_key = label_key;
        btn.visual_rect = visual;
        btn.hit_rect = expand_rect(visual, kHitPad);
        btn.is_primary_attack = is_primary_attack;
        btn.is_potion = is_potion;
        buttons_.push_back(btn);
    };

    // 1) Analog Virtual Joystick (left side by default; mirrors to right when left-handed).
    //    Replaces the 4-button arrow D-pad per author direction (Prompt 3.2, §7.2).
    const float joy_radius = std::max(VirtualJoystick::kMinBaseRadiusPx, 108.0f * s);
    float joy_cx = margin + joy_radius + 42.0f * s;
    if (config_.mirrored_left_handed) {
        joy_cx = lw - joy_cx;
    }
    const float joy_cy = lh - margin - joy_radius - 36.0f * s;
    joystick_.base_center_x = joy_cx;
    joystick_.base_center_y = joy_cy;
    joystick_.base_radius = joy_radius;
    joystick_.hit_radius = joy_radius * 1.35f; // strictly larger than visual radius
    joystick_.deadzone_ratio = VirtualJoystick::kDefaultDeadzone;
    joystick_.reset();

    // 2) Right-hand combat cluster (mirrored around lw when left-handed)
    const float atk_cx = lw - margin - attack_sz * 0.5f - 24.0f * s;
    const float atk_cy = lh - margin - attack_sz * 0.5f - 24.0f * s;

    push_button(
        SemanticAction::Attack,
        "toque.atacar",
        make_centered_rect(atk_cx, atk_cy, attack_sz, attack_sz),
        true,
        false,
        true);

    const float jump_cx = atk_cx - (attack_sz * 0.5f + jump_sz * 0.5f + 36.0f * s);
    const float jump_cy = atk_cy + 14.0f * s;
    push_button(
        SemanticAction::Jump,
        "toque.pular",
        make_centered_rect(jump_cx, jump_cy, jump_sz, jump_sz),
        false,
        false,
        true);

    const float dodge_cx = atk_cx + 4.0f * s;
    const float dodge_cy = atk_cy - (attack_sz * 0.5f + dodge_sz * 0.5f + 36.0f * s);
    push_button(
        SemanticAction::Dodge,
        "toque.esquivar",
        make_centered_rect(dodge_cx, dodge_cy, dodge_sz, dodge_sz),
        false,
        false,
        true);

    // 3) 4-Slot weapon/skill arc around Attack
    const float arc_r = attack_sz * 0.5f + slot_sz * 0.5f + 148.0f * s;
    constexpr std::array<float, 4u> kArcDeg = {174.0f, 148.0f, 122.0f, 96.0f};
    constexpr std::array<SemanticAction, 4u> kSlotActions = {
        SemanticAction::Slot1,
        SemanticAction::Slot2,
        SemanticAction::Slot3,
        SemanticAction::Slot4
    };
    constexpr std::array<std::string_view, 4u> kSlotLabels = {
        "hud.roman.1",
        "hud.roman.2",
        "hud.roman.3",
        "hud.roman.4"
    };
    for (std::size_t i = 0u; i < 4u; ++i) {
        const float rad = kArcDeg[i] * math::kDegToRad;
        const float sx = atk_cx + std::cos(rad) * arc_r;
        const float sy = atk_cy - std::sin(rad) * arc_r;
        push_button(
            kSlotActions[i],
            kSlotLabels[i],
            make_centered_rect(sx, sy, slot_sz, slot_sz),
            false,
            false,
            true);
    }

    // 4) Dedicated Potion button outside the 4-slot arc (fast thumb heal)
    const float potion_cx = lw - margin - potion_sz * 0.5f;
    const float potion_cy = atk_cy - (arc_r + slot_sz * 0.5f + potion_sz * 0.5f + 24.0f * s);
    push_button(
        SemanticAction::Potion,
        "toque.pocao",
        make_centered_rect(potion_cx, potion_cy, potion_sz, potion_sz),
        false,
        true,
        true);

    // 5) Pause button anchored to top-right safe corner (top-left when mirrored)
    const float pause_cx = lw - margin - pause_sz * 0.5f;
    const float pause_cy = margin + pause_sz * 0.5f;
    push_button(
        SemanticAction::Pause,
        "toque.pausa",
        make_centered_rect(pause_cx, pause_cy, pause_sz, pause_sz),
        false,
        false,
        true);
}

std::uint32_t VirtualTouchPad::sample_pointers(
    std::span<const PointerSample> pointers) const noexcept {
    std::uint32_t mask = 0u;
    for (const PointerSample& pt : pointers) {
        if (!pt.down) {
            continue;
        }
        for (const VirtualTouchButton& btn : buttons_) {
            if (btn.hit_rect.contains(pt.logical_x, pt.logical_y)) {
                mask |= (1u << static_cast<std::uint32_t>(btn.action));
            }
        }
    }
    return mask;
}

SemanticInputState VirtualTouchPad::evaluate_state(
    std::span<const PointerSample> pointers,
    std::uint32_t prev_held_mask) const noexcept {
    SemanticInputState state{};
    bool any_down = false;
    for (const PointerSample& pt : pointers) {
        if (pt.down) {
            any_down = true;
            break;
        }
    }

    state.held_mask = sample_pointers(pointers);
    state.active_device = any_down ? InputDeviceKind::Touch : InputDeviceKind::Keyboard;

    const float right = state.is_held(SemanticAction::MoveRight) ? 1.0f : 0.0f;
    const float left = state.is_held(SemanticAction::MoveLeft) ? 1.0f : 0.0f;
    const float down = state.is_held(SemanticAction::MoveDown) ? 1.0f : 0.0f;
    const float up = state.is_held(SemanticAction::MoveUp) ? 1.0f : 0.0f;
    state.move_x = right - left;
    state.move_y = down - up;

    state.compute_edges(prev_held_mask);
    return state;
}

void VirtualJoystick::update(std::span<const PointerSample> pointers) noexcept {
    const PointerSample* matched = nullptr;
    if (active) {
        for (const PointerSample& pt : pointers) {
            if (pt.down && pt.pointer_id == active_pointer_id) {
                matched = &pt;
                break;
            }
        }
    }
    if (matched == nullptr) {
        for (const PointerSample& pt : pointers) {
            if (!pt.down) {
                continue;
            }
            const float dx = pt.logical_x - base_center_x;
            const float dy = pt.logical_y - base_center_y;
            if ((dx * dx + dy * dy) <= (hit_radius * hit_radius)) {
                matched = &pt;
                active = true;
                active_pointer_id = pt.pointer_id;
                break;
            }
        }
    }
    if (matched == nullptr) {
        reset();
        return;
    }

    const float dx = matched->logical_x - base_center_x;
    const float dy = matched->logical_y - base_center_y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    const float r = std::max(base_radius, 1.0f);
    if (dist > r) {
        const float inv = r / dist;
        knob_offset_x = dx * inv;
        knob_offset_y = dy * inv;
    } else {
        knob_offset_x = dx;
        knob_offset_y = dy;
    }

    const float raw_mag = std::min(1.0f, dist / r);
    if (raw_mag <= deadzone_ratio) {
        value_x = 0.0f;
        value_y = 0.0f;
        magnitude = 0.0f;
    } else {
        const float remapped = (raw_mag - deadzone_ratio) / std::max(1.0f - deadzone_ratio, 0.001f);
        const float inv_dist = (dist > 1e-5f) ? (1.0f / dist) : 0.0f;
        value_x = dx * inv_dist * remapped;
        value_y = dy * inv_dist * remapped;
        magnitude = std::min(1.0f, remapped);
    }
}

SemanticInputState VirtualTouchPad::evaluate_state_with_joystick(
    std::span<const PointerSample> pointers,
    std::uint32_t prev_held_mask) noexcept {
    joystick_.update(pointers);
    SemanticInputState state = evaluate_state(pointers, prev_held_mask);
    if (joystick_.magnitude > 0.0f) {
        state.active_device = InputDeviceKind::Touch;
        state.move_x = joystick_.value_x;
        state.move_y = joystick_.value_y;
        state.set_held(SemanticAction::MoveRight, joystick_.value_x > 0.25f);
        state.set_held(SemanticAction::MoveLeft, joystick_.value_x < -0.25f);
        state.set_held(SemanticAction::MoveDown, joystick_.value_y > 0.25f);
        state.set_held(SemanticAction::MoveUp, joystick_.value_y < -0.25f);
        state.compute_edges(prev_held_mask);
    }
    return state;
}

std::string_view semantic_action_name(SemanticAction action) noexcept {
    switch (action) {
        case SemanticAction::MoveLeft:  return "MoveLeft";
        case SemanticAction::MoveRight: return "MoveRight";
        case SemanticAction::MoveUp:    return "MoveUp";
        case SemanticAction::MoveDown:  return "MoveDown";
        case SemanticAction::Jump:      return "Jump";
        case SemanticAction::Attack:    return "Attack";
        case SemanticAction::Dodge:     return "Dodge";
        case SemanticAction::Slot1:     return "Slot1";
        case SemanticAction::Slot2:     return "Slot2";
        case SemanticAction::Slot3:     return "Slot3";
        case SemanticAction::Slot4:     return "Slot4";
        case SemanticAction::Potion:    return "Potion";
        case SemanticAction::Pause:     return "Pause";
        case SemanticAction::Confirm:   return "Confirm";
        case SemanticAction::Cancel:    return "Cancel";
        case SemanticAction::Count:     break;
    }
    return "Unknown";
}

} // namespace umbra::input
