#pragma once

#include <array>
#include <cstdint>

namespace umbra::platform {

enum class TouchEventPhase : uint8_t {
    Began = 0,
    Moved = 1,
    Ended = 2,
    Cancelled = 3
};

struct TouchPointerSlot {
    int32_t pointer_id = -1;
    float x = 0.0f;
    float y = 0.0f;
    bool active = false;
};

/// Zero-allocation multitouch pointer bridge forwarding Android/iOS touch events
/// to VirtualTouchPad without heap allocations in the input hot path.
class MobileTouchBridge {
public:
    static constexpr std::size_t kMaxPointers = 10u;

    void on_touch(int32_t pointer_id, float x, float y, TouchEventPhase phase) noexcept {
        if (phase == TouchEventPhase::Began || phase == TouchEventPhase::Moved) {
            for (auto& s : slots_) {
                if (s.active && s.pointer_id == pointer_id) {
                    s.x = x;
                    s.y = y;
                    return;
                }
            }
            for (auto& s : slots_) {
                if (!s.active) {
                    s.pointer_id = pointer_id;
                    s.x = x;
                    s.y = y;
                    s.active = true;
                    return;
                }
            }
        } else {
            for (auto& s : slots_) {
                if (s.active && s.pointer_id == pointer_id) {
                    s.active = false;
                    s.pointer_id = -1;
                    return;
                }
            }
        }
    }

    [[nodiscard]] uint32_t active_count() const noexcept {
        uint32_t n = 0u;
        for (const auto& s : slots_) {
            if (s.active) ++n;
        }
        return n;
    }

    [[nodiscard]] const std::array<TouchPointerSlot, kMaxPointers>& slots() const noexcept {
        return slots_;
    }

    void reset() noexcept { slots_ = {}; }

private:
    std::array<TouchPointerSlot, kMaxPointers> slots_{};
};

} // namespace umbra::platform
