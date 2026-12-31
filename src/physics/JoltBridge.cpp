#include "umbra/physics/JoltBridge.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <utility>

#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

namespace {

namespace JoltLayers {
static constexpr JPH::ObjectLayer kNonMoving = 0;
static constexpr JPH::ObjectLayer kMoving = 1;
static constexpr JPH::ObjectLayer kNumLayers = 2;
} // namespace JoltLayers

namespace JoltBpLayers {
static constexpr JPH::BroadPhaseLayer kNonMoving(0);
static constexpr JPH::BroadPhaseLayer kMoving(1);
static constexpr JPH::uint kNumLayers(2);
} // namespace JoltBpLayers

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        if (a == JoltLayers::kNonMoving) return b == JoltLayers::kMoving;
        return true;
    }
};

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        map_[JoltLayers::kNonMoving] = JoltBpLayers::kNonMoving;
        map_[JoltLayers::kMoving] = JoltBpLayers::kMoving;
    }
    JPH::uint GetNumBroadPhaseLayers() const override { return JoltBpLayers::kNumLayers; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override { return map_[layer]; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return (layer == JoltBpLayers::kNonMoving) ? "NON_MOVING" : "MOVING";
    }
#endif
private:
    JPH::BroadPhaseLayer map_[JoltLayers::kNumLayers]{};
};

class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        if (a == JoltLayers::kNonMoving) return b == JoltBpLayers::kMoving;
        return true;
    }
};

void ensure_jolt_global_init() {
    static std::once_flag s_flag;
    std::call_once(s_flag, [] {
        JPH::RegisterDefaultAllocator();
        if (JPH::Factory::sInstance == nullptr) {
            JPH::Factory::sInstance = new JPH::Factory();
        }
        JPH::RegisterTypes();
    });
}

struct JoltTrackedBody {
    uint32_t debris_id = 0u;
    JPH::BodyID body_id{};
};

} // namespace
#endif // UMBRA_HAS_JOLT

namespace umbra::physics {

struct JoltPropsWorld::Impl {
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    BPLayerInterfaceImpl bp_interface{};
    ObjectVsBroadPhaseLayerFilterImpl obj_vs_bp{};
    ObjectLayerPairFilterImpl obj_vs_obj{};
    JPH::TempAllocatorImpl* temp_alloc = nullptr;
    JPH::JobSystemThreadPool* job_system = nullptr;
    JPH::PhysicsSystem* physics = nullptr;
    JPH::BodyID floor_id{};
    JPH::BodyID left_wall_id{};
    JPH::BodyID right_wall_id{};
    std::vector<JoltTrackedBody> bodies{};
    bool active = false;
#endif
};

JoltPropsWorld::JoltPropsWorld() : impl_(new Impl()) {}

JoltPropsWorld::~JoltPropsWorld() {
    shutdown();
    delete impl_;
    impl_ = nullptr;
}

JoltPropsWorld::JoltPropsWorld(JoltPropsWorld&& other) noexcept
    : impl_(std::exchange(other.impl_, nullptr)),
      debris_(std::move(other.debris_)),
      floor_y_(other.floor_y_),
      room_min_x_(other.room_min_x_),
      room_max_x_(other.room_max_x_),
      next_id_(other.next_id_) {}

JoltPropsWorld& JoltPropsWorld::operator=(JoltPropsWorld&& other) noexcept {
    if (this != &other) {
        shutdown();
        delete impl_;
        impl_ = std::exchange(other.impl_, nullptr);
        debris_ = std::move(other.debris_);
        floor_y_ = other.floor_y_;
        room_min_x_ = other.room_min_x_;
        room_max_x_ = other.room_max_x_;
        next_id_ = other.next_id_;
    }
    return *this;
}

bool JoltPropsWorld::init(float floor_y, float room_min_x, float room_max_x) {
    shutdown();
    if (!impl_) impl_ = new Impl();
    floor_y_ = floor_y;
    room_min_x_ = room_min_x;
    room_max_x_ = std::max(room_min_x + 2.0f, room_max_x);
    debris_.clear();

#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    ensure_jolt_global_init();
    impl_->temp_alloc = new JPH::TempAllocatorImpl(1024 * 1024);
    impl_->job_system = new JPH::JobSystemThreadPool(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, 1);
    impl_->physics = new JPH::PhysicsSystem();
    impl_->physics->Init(
        256u, 0u, 256u, 256u,
        impl_->bp_interface,
        impl_->obj_vs_bp,
        impl_->obj_vs_obj);
    impl_->physics->SetGravity(JPH::Vec3(0.0f, -26.0f, 0.0f));

    JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
    const float span_x = (room_max_x_ - room_min_x_) * 0.5f + 4.0f;
    const float center_x = (room_min_x_ + room_max_x_) * 0.5f;

    JPH::BodyCreationSettings floor_cfg(
        new JPH::BoxShape(JPH::Vec3(span_x, 0.5f, 4.0f)),
        JPH::RVec3(center_x, floor_y_ - 0.5f, 0.0f),
        JPH::Quat::sIdentity(),
        JPH::EMotionType::Static,
        JoltLayers::kNonMoving);
    impl_->floor_id = bi.CreateAndAddBody(floor_cfg, JPH::EActivation::DontActivate);

    JPH::BodyCreationSettings left_cfg(
        new JPH::BoxShape(JPH::Vec3(0.5f, 8.0f, 4.0f)),
        JPH::RVec3(room_min_x_ - 0.5f, floor_y_ + 7.5f, 0.0f),
        JPH::Quat::sIdentity(),
        JPH::EMotionType::Static,
        JoltLayers::kNonMoving);
    impl_->left_wall_id = bi.CreateAndAddBody(left_cfg, JPH::EActivation::DontActivate);

    JPH::BodyCreationSettings right_cfg(
        new JPH::BoxShape(JPH::Vec3(0.5f, 8.0f, 4.0f)),
        JPH::RVec3(room_max_x_ + 0.5f, floor_y_ + 7.5f, 0.0f),
        JPH::Quat::sIdentity(),
        JPH::EMotionType::Static,
        JoltLayers::kNonMoving);
    impl_->right_wall_id = bi.CreateAndAddBody(right_cfg, JPH::EActivation::DontActivate);

    impl_->active = true;
#endif
    return true;
}

void JoltPropsWorld::shutdown() {
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    if (impl_ && impl_->physics) {
        JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
        for (const auto& tb : impl_->bodies) {
            if (!tb.body_id.IsInvalid()) {
                bi.RemoveBody(tb.body_id);
                bi.DestroyBody(tb.body_id);
            }
        }
        impl_->bodies.clear();
        for (JPH::BodyID bid : {impl_->floor_id, impl_->left_wall_id, impl_->right_wall_id}) {
            if (!bid.IsInvalid()) {
                bi.RemoveBody(bid);
                bi.DestroyBody(bid);
            }
        }
        impl_->floor_id = JPH::BodyID();
        impl_->left_wall_id = JPH::BodyID();
        impl_->right_wall_id = JPH::BodyID();
    }
    if (impl_) {
        delete impl_->physics;
        impl_->physics = nullptr;
        delete impl_->job_system;
        impl_->job_system = nullptr;
        delete impl_->temp_alloc;
        impl_->temp_alloc = nullptr;
        impl_->active = false;
    }
#endif
    debris_.clear();
}

void JoltPropsWorld::reset(float floor_y, float room_min_x, float room_max_x) {
    (void)init(floor_y, room_min_x, room_max_x);
}

void JoltPropsWorld::spawn_debris(
    math::Vec2 pos,
    math::Vec2 vel,
    float half_extent,
    float max_life_sec,
    uint8_t kind) {
    if (debris_.size() >= kMaxBodies) {
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
        if (impl_ && impl_->physics && !impl_->bodies.empty()) {
            JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
            bi.RemoveBody(impl_->bodies.front().body_id);
            bi.DestroyBody(impl_->bodies.front().body_id);
            impl_->bodies.erase(impl_->bodies.begin());
        }
#endif
        debris_.erase(debris_.begin());
    }

    const float clamped_ext = std::clamp(half_extent, 0.04f, 0.45f);
    DebrisBodyState st{};
    st.id = next_id_++;
    st.pos = {pos.x, std::max(pos.y, floor_y_ + clamped_ext + 0.02f)};
    st.vel = vel;
    st.half_extent = clamped_ext;
    st.rotation_rad = 0.0f;
    st.angular_vel = (vel.x >= 0.0f ? -1.0f : 1.0f) * (5.0f + std::fabs(vel.x) * 0.8f);
    st.life_sec = 0.0f;
    st.max_life_sec = std::max(0.25f, max_life_sec);
    st.kind = kind;

#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    if (impl_ && impl_->active && impl_->physics) {
        JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
        JPH::BodyCreationSettings bcfg(
            new JPH::BoxShape(JPH::Vec3(clamped_ext, clamped_ext, clamped_ext)),
            JPH::RVec3(st.pos.x, st.pos.y, 0.0f),
            JPH::Quat::sIdentity(),
            JPH::EMotionType::Dynamic,
            JoltLayers::kMoving);
        bcfg.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY | JPH::EAllowedDOFs::RotationZ;
        bcfg.mRestitution = 0.36f;
        bcfg.mFriction = 0.65f;
        bcfg.mLinearVelocity = JPH::Vec3(st.vel.x, st.vel.y, 0.0f);
        bcfg.mAngularVelocity = JPH::Vec3(0.0f, 0.0f, st.angular_vel);
        const JPH::BodyID bid = bi.CreateAndAddBody(bcfg, JPH::EActivation::Activate);
        if (!bid.IsInvalid()) {
            impl_->bodies.push_back({st.id, bid});
        }
    }
#endif
    debris_.push_back(st);
}

void JoltPropsWorld::apply_shockwave(math::Vec2 origin, float radius, float impulse) {
    const float r = std::max(0.1f, radius);
    const float r2 = r * r;
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    if (impl_ && impl_->active && impl_->physics) {
        JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
        for (const auto& tb : impl_->bodies) {
            const JPH::RVec3 bp = bi.GetCenterOfMassPosition(tb.body_id);
            const float dx = static_cast<float>(bp.GetX()) - origin.x;
            const float dy = static_cast<float>(bp.GetY()) - origin.y;
            const float d2 = dx * dx + dy * dy;
            if (d2 > r2) continue;
            const float d = std::max(0.15f, std::sqrt(d2));
            const float falloff = 1.0f - std::clamp(d / r, 0.0f, 1.0f);
            const JPH::Vec3 imp((dx / d) * impulse * falloff, (std::fabs(dy) / d + 0.65f) * impulse * falloff, 0.0f);
            bi.AddImpulse(tb.body_id, imp);
        }
        return;
    }
#endif
    for (auto& st : debris_) {
        const float dx = st.pos.x - origin.x;
        const float dy = st.pos.y - origin.y;
        const float d2 = dx * dx + dy * dy;
        if (d2 > r2) continue;
        const float d = std::max(0.15f, std::sqrt(d2));
        const float falloff = 1.0f - std::clamp(d / r, 0.0f, 1.0f);
        st.vel.x += (dx / d) * impulse * falloff;
        st.vel.y += (std::fabs(dy) / d + 0.65f) * impulse * falloff;
    }
}

void JoltPropsWorld::step(float dt_sec) {
    if (!std::isfinite(dt_sec) || dt_sec <= 0.0f) return;
    const float dt = std::min(dt_sec, 1.0f / 30.0f);

#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    if (impl_ && impl_->active && impl_->physics && impl_->temp_alloc && impl_->job_system) {
        impl_->physics->Update(dt, 1, impl_->temp_alloc, impl_->job_system);
        JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
        for (std::size_t i = 0; i < debris_.size();) {
            auto& st = debris_[i];
            st.life_sec += dt;
            if (st.life_sec >= st.max_life_sec) {
                for (std::size_t j = 0; j < impl_->bodies.size(); ++j) {
                    if (impl_->bodies[j].debris_id == st.id) {
                        bi.RemoveBody(impl_->bodies[j].body_id);
                        bi.DestroyBody(impl_->bodies[j].body_id);
                        impl_->bodies.erase(impl_->bodies.begin() + static_cast<std::ptrdiff_t>(j));
                        break;
                    }
                }
                debris_.erase(debris_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            for (const auto& tb : impl_->bodies) {
                if (tb.debris_id == st.id) {
                    const JPH::RVec3 bp = bi.GetCenterOfMassPosition(tb.body_id);
                    const JPH::Vec3 bv = bi.GetLinearVelocity(tb.body_id);
                    const JPH::Quat bq = bi.GetRotation(tb.body_id);
                    st.pos = {static_cast<float>(bp.GetX()), static_cast<float>(bp.GetY())};
                    st.vel = {bv.GetX(), bv.GetY()};
                    // Extract Z-axis rotation angle from quaternion
                    const float siny = 2.0f * (bq.GetW() * bq.GetZ() + bq.GetX() * bq.GetY());
                    const float cosy = 1.0f - 2.0f * (bq.GetY() * bq.GetY() + bq.GetZ() * bq.GetZ());
                    st.rotation_rad = std::atan2(siny, cosy);
                    break;
                }
            }
            ++i;
        }
        return;
    }
#endif

    // Deterministic lightweight kinematic fallback when UMBRA_ENABLE_JOLT=OFF
    for (std::size_t i = 0; i < debris_.size();) {
        auto& st = debris_[i];
        st.life_sec += dt;
        if (st.life_sec >= st.max_life_sec) {
            debris_.erase(debris_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        st.vel.y -= 26.0f * dt;
        st.pos.x += st.vel.x * dt;
        st.pos.y += st.vel.y * dt;
        st.rotation_rad += st.angular_vel * dt;
        const float min_y = floor_y_ + st.half_extent;
        if (st.pos.y < min_y) {
            st.pos.y = min_y;
            if (st.vel.y < -0.6f) {
                st.vel.y = -st.vel.y * 0.36f;
                st.vel.x *= 0.72f;
                st.angular_vel *= 0.65f;
            } else {
                st.vel.y = 0.0f;
                st.vel.x *= 0.85f;
                st.angular_vel *= 0.50f;
            }
        }
        if (st.pos.x < room_min_x_ + st.half_extent) {
            st.pos.x = room_min_x_ + st.half_extent;
            st.vel.x = std::fabs(st.vel.x) * 0.45f;
        } else if (st.pos.x > room_max_x_ - st.half_extent) {
            st.pos.x = room_max_x_ - st.half_extent;
            st.vel.x = -std::fabs(st.vel.x) * 0.45f;
        }
        ++i;
    }
}

bool JoltPropsWorld::using_jolt() const noexcept {
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    return impl_ && impl_->active;
#else
    return false;
#endif
}

std::string_view JoltPropsWorld::backend_name() const noexcept {
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
    return "Jolt Physics 5.7";
#else
    return "KinematicFallback (UMBRA_ENABLE_JOLT=OFF)";
#endif
}

} // namespace umbra::physics
