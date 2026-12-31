#include "umbra/vfx/EffekseerBridge.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
#include <Effekseer.h>
#endif

namespace umbra::vfx {

struct EffekseerVfxBridge::Impl {
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    Effekseer::ManagerRef manager{};
#endif
};

EffekseerVfxBridge::EffekseerVfxBridge() : impl_(new Impl()) {}

EffekseerVfxBridge::~EffekseerVfxBridge() {
    shutdown();
    delete impl_;
    impl_ = nullptr;
}

EffekseerVfxBridge::EffekseerVfxBridge(EffekseerVfxBridge&& other) noexcept
    : impl_(std::exchange(other.impl_, nullptr)),
      total_triggers_(other.total_triggers_),
      initialized_(other.initialized_) {
    other.total_triggers_ = 0u;
    other.initialized_ = false;
}

EffekseerVfxBridge& EffekseerVfxBridge::operator=(EffekseerVfxBridge&& other) noexcept {
    if (this != &other) {
        shutdown();
        delete impl_;
        impl_ = std::exchange(other.impl_, nullptr);
        total_triggers_ = other.total_triggers_;
        initialized_ = other.initialized_;
        other.total_triggers_ = 0u;
        other.initialized_ = false;
    }
    return *this;
}

bool EffekseerVfxBridge::init(int32_t max_sprites) {
    shutdown();
    if (!impl_) impl_ = new Impl();
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    const int32_t clamped = std::clamp(max_sprites, 64, 16384);
    impl_->manager = Effekseer::Manager::Create(clamped);
    if (impl_->manager == nullptr) {
        return false;
    }
    impl_->manager->SetCoordinateSystem(Effekseer::CoordinateSystem::RH);
    initialized_ = true;
    return true;
#else
    (void)max_sprites;
    initialized_ = false;
    return false;
#endif
}

void EffekseerVfxBridge::shutdown() {
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    if (impl_ && impl_->manager != nullptr) {
        impl_->manager->StopAllEffects();
        impl_->manager.Reset();
    }
#endif
    initialized_ = false;
}

void EffekseerVfxBridge::step(float dt_sec) {
    if (!initialized_ || !impl_) return;
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    if (impl_->manager != nullptr && std::isfinite(dt_sec) && dt_sec > 0.0f) {
        const float delta_frames = std::clamp(dt_sec * 60.0f, 0.0f, 6.0f);
        impl_->manager->Update(delta_frames);
    }
#else
    (void)dt_sec;
#endif
}

bool EffekseerVfxBridge::notify_skill_trigger(uint8_t slot_index, math::Vec2 world_pos) {
    (void)slot_index;
    (void)world_pos;
    if (!initialized_ || !impl_) return false;
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    if (impl_->manager == nullptr) return false;
    ++total_triggers_;
    return true;
#else
    return false;
#endif
}

bool EffekseerVfxBridge::is_available() const noexcept {
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    return initialized_ && impl_ && impl_->manager != nullptr;
#else
    return false;
#endif
}

int32_t EffekseerVfxBridge::instance_count() const noexcept {
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    if (initialized_ && impl_ && impl_->manager != nullptr) {
        return impl_->manager->GetTotalInstanceCount();
    }
#endif
    return 0;
}

std::string_view EffekseerVfxBridge::backend_name() const noexcept {
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
    return "Effekseer 1.80.8 (core)";
#else
    return "Unavailable (UMBRA_ENABLE_EFFEKSEER=OFF)";
#endif
}

} // namespace umbra::vfx
