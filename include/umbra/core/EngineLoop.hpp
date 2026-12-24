#pragma once

#include "umbra/math/Math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace umbra::core {

inline constexpr double kFixedDt = 1.0 / 120.0;
inline constexpr float kFixedDtF = 1.0f / 120.0f;
inline constexpr std::uint32_t kMaxSubsteps = 4u;

class FixedClock {
public:
    constexpr explicit FixedClock(double fixed_dt = kFixedDt, std::uint32_t max_substeps = kMaxSubsteps) noexcept
        : fixed_dt_(fixed_dt > 0.0 && fixed_dt < std::numeric_limits<double>::infinity() ? fixed_dt : kFixedDt),
          max_substeps_(max_substeps > 0u ? max_substeps : 1u) {}

    void accumulate(double frame_dt) noexcept {
        substeps_this_frame_ = 0u;
        if (!std::isfinite(frame_dt) || frame_dt <= 0.0) {
            return;
        }
        const double max_dt = fixed_dt_ * static_cast<double>(max_substeps_);
        const double clamped_dt = frame_dt > max_dt ? max_dt : frame_dt;
        accumulator_ += clamped_dt;
        if (accumulator_ > max_dt) {
            accumulator_ = max_dt;
        }
    }

    [[nodiscard]] constexpr bool step() noexcept {
        if (accumulator_ < fixed_dt_ || substeps_this_frame_ >= max_substeps_) {
            return false;
        }
        accumulator_ -= fixed_dt_;
        total_sim_time_ += fixed_dt_;
        ++tick_count_;
        ++substeps_this_frame_;
        return true;
    }

    template <typename Fn>
    std::uint32_t advance(double frame_dt, Fn&& fixed_step_fn) {
        accumulate(frame_dt);
        std::uint32_t executed = 0u;
        while (step()) {
            fixed_step_fn(fixed_dt_);
            ++executed;
        }
        return executed;
    }

    [[nodiscard]] constexpr double alpha() const noexcept {
        const double ratio = accumulator_ / fixed_dt_;
        return std::clamp(ratio, 0.0, 1.0);
    }

    [[nodiscard]] constexpr float alpha_f() const noexcept {
        return static_cast<float>(alpha());
    }

    [[nodiscard]] constexpr double fixed_dt() const noexcept {
        return fixed_dt_;
    }

    [[nodiscard]] constexpr double accumulator() const noexcept {
        return accumulator_;
    }

    [[nodiscard]] constexpr double sim_time() const noexcept {
        return total_sim_time_;
    }

    [[nodiscard]] constexpr std::uint64_t tick_count() const noexcept {
        return tick_count_;
    }

    constexpr void reset() noexcept {
        accumulator_ = 0.0;
        total_sim_time_ = 0.0;
        tick_count_ = 0u;
        substeps_this_frame_ = 0u;
    }

private:
    double fixed_dt_ = kFixedDt;
    double accumulator_ = 0.0;
    double total_sim_time_ = 0.0;
    std::uint64_t tick_count_ = 0u;
    std::uint32_t max_substeps_ = kMaxSubsteps;
    std::uint32_t substeps_this_frame_ = 0u;
};

class Pcg32 {
public:
    constexpr explicit Pcg32(
        std::uint64_t init_state = 0x853c49e6748fea9bull,
        std::uint64_t init_seq = 0xda3e39cb94b95bdbull) noexcept {
        seed(init_state, init_seq);
    }

    constexpr void seed(std::uint64_t init_state, std::uint64_t init_seq = 1u) noexcept {
        state_ = 0u;
        inc_ = (init_seq << 1u) | 1u;
        (void)next_u32();
        state_ += init_state;
        (void)next_u32();
    }

    [[nodiscard]] constexpr std::uint32_t next_u32() noexcept {
        const std::uint64_t old_state = state_;
        state_ = old_state * 6364136223846793005ull + inc_;
        const auto xorshifted = static_cast<std::uint32_t>(((old_state >> 18u) ^ old_state) >> 27u);
        const auto rot = static_cast<std::uint32_t>(old_state >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
    }

    [[nodiscard]] constexpr float next_float() noexcept {
        return static_cast<float>(next_u32() >> 8u) * (1.0f / 16777216.0f);
    }

    [[nodiscard]] constexpr float range(float lo, float hi) noexcept {
        return lo + (hi - lo) * next_float();
    }

private:
    std::uint64_t state_ = 0u;
    std::uint64_t inc_ = 1u;
};

struct Transform2D {
    umbra::math::Vec2 pos{};
    float z_layer = 0.0f;
    float facing = 1.0f;
};

struct PrevTransform2D {
    umbra::math::Vec2 pos{};
    float z_layer = 0.0f;
    float facing = 1.0f;

    [[nodiscard]] static constexpr PrevTransform2D from(const Transform2D& current) noexcept {
        return {current.pos, current.z_layer, current.facing};
    }
};

[[nodiscard]] constexpr Transform2D interpolate_transform(
    const PrevTransform2D& prev,
    const Transform2D& curr,
    float alpha) noexcept {
    const float t = umbra::math::saturate(alpha);
    return {
        umbra::math::lerp(prev.pos, curr.pos, t),
        umbra::math::lerp(prev.z_layer, curr.z_layer, t),
        curr.facing
    };
}

} // namespace umbra::core
