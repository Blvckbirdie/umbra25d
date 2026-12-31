#pragma once

#include "umbra/math/Math.hpp"

#include <cstdint>
#include <string_view>

namespace umbra::vfx {

/// Thin bridge to Effekseer core VFX simulation runtime (third_party/Effekseer).
/// When built with -DUMBRA_ENABLE_EFFEKSEER=ON, manages a live Effekseer::Manager instance
/// for skill effect lifetimes and handles (GPU drawing via EffekseerRendererVulkan requires
/// initializing Effekseer's nested LLGI/glslang submodules). Otherwise operates as a clean
/// unavailable stub so Blood Song's native Vulkan VFX pipeline runs seamlessly.
class EffekseerVfxBridge {
public:
    EffekseerVfxBridge();
    ~EffekseerVfxBridge();

    EffekseerVfxBridge(const EffekseerVfxBridge&) = delete;
    EffekseerVfxBridge& operator=(const EffekseerVfxBridge&) = delete;
    EffekseerVfxBridge(EffekseerVfxBridge&&) noexcept;
    EffekseerVfxBridge& operator=(EffekseerVfxBridge&&) noexcept;

    [[nodiscard]] bool init(int32_t max_sprites = 2048);
    void shutdown();
    void step(float dt_sec);

    /// Tracks a skill trigger event; returns true if forwarded to a live Effekseer manager.
    [[nodiscard]] bool notify_skill_trigger(uint8_t slot_index, math::Vec2 world_pos);

    [[nodiscard]] bool is_available() const noexcept;
    [[nodiscard]] uint32_t total_triggers() const noexcept { return total_triggers_; }
    [[nodiscard]] int32_t instance_count() const noexcept;
    [[nodiscard]] std::string_view backend_name() const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    uint32_t total_triggers_ = 0u;
    bool initialized_ = false;
};

} // namespace umbra::vfx
