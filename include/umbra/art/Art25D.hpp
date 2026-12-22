#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace umbra::art {

struct Material25D {
    umbra::math::Vec4 albedo_tint{1.0f, 1.0f, 1.0f, 1.0f};
    float metallic = 0.78f;
    float roughness = 0.28f;
    float normal_strength = 1.0f;
    umbra::math::Vec3 rim_color{0.42f, 0.62f, 1.0f};
    float rim_power = 3.2f;
    float rim_intensity = 1.45f;
    umbra::math::Vec3 emissive_color{1.0f, 0.22f, 0.14f};
    float emissive_intensity = 2.4f;
    umbra::math::Vec3 outline_color{0.05f, 0.04f, 0.08f};
    float outline_width = 1.25f;
    float hit_flash = 0.0f;

    [[nodiscard]] static constexpr Material25D shadow_hunter_default() noexcept {
        return Material25D{};
    }

    [[nodiscard]] static constexpr Material25D gothic_stone_default() noexcept {
        Material25D mat{};
        mat.metallic = 0.08f;
        mat.roughness = 0.78f;
        mat.normal_strength = 1.15f;
        mat.rim_color = {0.28f, 0.42f, 0.72f};
        mat.rim_power = 4.0f;
        mat.rim_intensity = 0.75f;
        mat.emissive_color = {0.35f, 0.58f, 1.0f};
        mat.emissive_intensity = 1.6f;
        mat.outline_color = {0.03f, 0.03f, 0.05f};
        mat.outline_width = 1.0f;
        return mat;
    }
};

struct SpriteSample25D {
    umbra::math::Vec4 albedo_rgba{0.0f, 0.0f, 0.0f, 0.0f};
    umbra::math::Vec3 normal_xyz{0.0f, 0.0f, 1.0f};
    umbra::math::Vec4 drmo{0.5f, 0.5f, 0.0f, 1.0f}; // R=depth, G=roughness, B=metallic, A=ao
    umbra::math::Vec3 emissive_rgb{0.0f, 0.0f, 0.0f};
};

struct MultiLayerSprite25D {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<umbra::math::Vec4> albedo_rgba;
    std::vector<umbra::math::Vec3> normal_xyz;
    std::vector<umbra::math::Vec4> drmo; // R=depth, G=roughness, B=metallic, A=ao
    std::vector<umbra::math::Vec3> emissive_rgb;

    void resize(uint32_t w, uint32_t h);
    [[nodiscard]] bool valid() const noexcept;

    [[nodiscard]] SpriteSample25D sample_nearest(float u, float v) const noexcept;
    void sample_nearest(
        float u,
        float v,
        umbra::math::Vec4& out_albedo,
        umbra::math::Vec3& out_normal,
        umbra::math::Vec4& out_drmo,
        umbra::math::Vec3& out_emissive) const noexcept;
};

class ProceduralArtFactory {
public:
    [[nodiscard]] static MultiLayerSprite25D create_shadow_hunter_sprite(
        uint32_t w = 64,
        uint32_t h = 96,
        float anim_phase = 0.0f,
        bool attacking = false);

    [[nodiscard]] static MultiLayerSprite25D create_gothic_pillar_sprite(
        uint32_t w = 48,
        uint32_t h = 96);

    [[nodiscard]] static MultiLayerSprite25D create_shadow_stalker_sprite(
        uint32_t w = 64,
        uint32_t h = 88,
        float anim_phase = 0.0f,
        float telegraph = 0.0f);

    [[nodiscard]] static MultiLayerSprite25D create_armored_warden_sprite(
        uint32_t w = 88,
        uint32_t h = 112,
        float anim_phase = 0.0f,
        float telegraph = 0.0f);
};

struct SlashRibbonPoint {
    umbra::math::Vec2 base{};
    umbra::math::Vec2 tip{};
    float age = 0.0f;
    float lifetime = 0.18f;
};

class SlashRibbonTrail {
public:
    static constexpr std::size_t kMaxPoints = 32;

    void clear() noexcept;
    void emit(umbra::math::Vec2 base, umbra::math::Vec2 tip, float lifetime = 0.18f) noexcept;
    void update(float dt) noexcept;

    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0; }
    [[nodiscard]] std::vector<SlashRibbonPoint> active_points() const;
    [[nodiscard]] std::vector<SlashRibbonPoint> sample_catmull_rom(
        uint32_t subdivisions_per_segment = 4) const;

private:
    std::array<SlashRibbonPoint, kMaxPoints> buffer_{};
    std::size_t head_ = 0;
    std::size_t count_ = 0;
};

struct AfterimageSlot {
    umbra::math::Vec2 pos{};
    float facing = 1.0f;
    float alpha = 0.0f;
    float anim_phase = 0.0f;
    umbra::math::Vec3 tint{0.25f, 0.45f, 1.0f};
    bool attacking = false;
};

class AfterimagePool {
public:
    static constexpr std::size_t kMaxSlots = 12;

    void clear() noexcept;
    void set_decay_rate(float rate) noexcept;

    void spawn(
        umbra::math::Vec2 pos,
        float facing,
        float anim_phase,
        bool attacking = false,
        umbra::math::Vec3 tint = {0.25f, 0.45f, 1.0f},
        float initial_alpha = 0.85f) noexcept;

    void update(float dt) noexcept;

    [[nodiscard]] const std::array<AfterimageSlot, kMaxSlots>& slots() const noexcept {
        return slots_;
    }
    [[nodiscard]] std::size_t active_count() const noexcept;

private:
    std::array<AfterimageSlot, kMaxSlots> slots_{};
    std::size_t next_slot_ = 0;
    float decay_rate_ = 3.8f;
};

} // namespace umbra::art
