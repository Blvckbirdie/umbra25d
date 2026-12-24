#pragma once

#include "descent/CampaignData.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace umbra::descent {

enum class ComboRank : std::uint8_t {
    None = 0,
    D = 1,
    C = 2,
    B = 3,
    A = 4,
    S = 5,
    SS = 6,
    SSS = 7,
    Abyssal = 8
};

struct ComboStepSpec {
    std::uint8_t step_index = 0u; // 0..6 ground 7-hit, 7 = Air Slash, 8 = Shadow-Time Counter Flurry
    std::string_view name{};
    std::uint16_t startup_ticks = 4u;
    std::uint16_t active_ticks = 6u;
    std::uint16_t recovery_ticks = 9u;
    std::uint16_t cancel_from_tick = 7u;
    std::uint8_t hit_pulses = 1u;      // Multi-hit pulses inside active window (drives 200+ HIT combos)
    float damage_per_pulse = 16.0f;
    float lunge_vx = 3.2f;
    float lift_vy = 0.0f;
    float reach_x = 2.6f;
    float height_y = 1.6f;
    std::uint16_t hitstop_ticks = 2u;
    math::Vec3 ribbon_color{0.92f, 0.94f, 1.0f};
};

struct AfterimageGhost {
    math::Vec2 pos{};
    float facing = 1.0f;
    float alpha = 0.65f;
    float life_sec = 0.20f;
    float max_life_sec = 0.20f;
    math::Vec3 tint{0.45f, 0.72f, 1.0f};
    std::uint8_t combo_step = 0u;
};

struct SlashRibbon {
    math::Vec2 origin{};
    float facing = 1.0f;
    float arc_rad = 1.35f;
    float radius = 2.4f;
    float thickness = 0.22f;
    float life_sec = 0.16f;
    float max_life_sec = 0.16f;
    math::Vec3 color{0.95f, 0.25f, 0.35f};
    bool is_flurry = false;
};

struct HunterInput {
    float move_x = 0.0f; // -1..+1
    bool jump_pressed = false;
    bool jump_held = false;
    bool attack_pressed = false;
    bool dodge_pressed = false;
    bool flurry_special_pressed = false;
};

struct HunterState {
    math::Vec2 pos{0.0f, 0.9f};
    math::Vec2 vel{0.0f, 0.0f};
    math::Vec2 half_extents{0.38f, 0.90f};
    float facing = 1.0f;
    bool grounded = true;

    float hp = 140.0f;
    float max_hp = 140.0f;
    float focus = 60.0f;
    float max_focus = 100.0f;

    std::uint8_t jumps_remaining = 2u;
    std::uint8_t max_jumps = 2u; // Double jump native
    std::uint16_t coyote_ticks = 0u;
    std::uint16_t jump_buffer_ticks = 0u;
    std::uint16_t attack_buffer_ticks = 0u;

    // 7-hit ground combo + Air Slash + Shadow-Time Counter state
    bool attacking = false;
    std::uint8_t active_move_idx = 0u; // 0..8 into combo_table()
    std::uint8_t next_ground_step = 0u; // 0..6
    std::uint16_t combo_chain_window_ticks = 0u;
    std::uint16_t move_tick = 0u;
    std::uint8_t pulses_emitted = 0u;
    std::uint16_t hitstop_ticks = 0u;

    // Perfect Dodge & Slow-Motion (Shadow-Time)
    std::uint16_t dodge_ticks = 0u;
    std::uint16_t dodge_cooldown_ticks = 0u;
    std::uint16_t perfect_dodge_window_ticks = 0u;
    std::uint16_t invuln_ticks = 0u;
    std::uint16_t slowmo_ticks = 0u;
    float world_time_scale = 1.0f;

    // 200+ HIT counter & Rank
    std::uint32_t hit_counter = 0u;
    std::uint32_t peak_hit_counter = 0u;
    std::uint16_t combo_decay_ticks = 0u;
    ComboRank rank = ComboRank::None;

    std::uint32_t unlocked_relics = static_cast<std::uint32_t>(RelicBit::All);
    std::uint16_t afterimage_emit_cd = 0u;
    std::vector<AfterimageGhost> afterimages{};
    std::vector<SlashRibbon> ribbons{};
};

struct DescentEnemy {
    std::uint32_t id = 0u;
    bool alive = true;
    bool is_boss = false;
    BossId boss_id = BossId::None;
    std::uint8_t current_form = 1u;
    std::uint8_t max_forms = 1u;
    std::string_view name{};

    math::Vec2 pos{};
    math::Vec2 vel{};
    math::Vec2 half_extents{0.48f, 0.92f};
    float facing = -1.0f;

    float hp = 100.0f;
    float max_hp = 100.0f;
    float form2_max_hp = 0.0f;

    float attack_damage = 14.0f;
    float attack_reach = 2.0f;
    float move_speed = 4.2f;

    std::uint16_t ai_cooldown_ticks = 30u;
    std::uint16_t telegraph_ticks = 0u;
    std::uint16_t attack_active_ticks = 0u;
    std::uint16_t recovery_ticks = 0u;
    std::uint16_t hitstun_ticks = 0u;
    std::uint16_t flash_ticks = 0u;
    std::uint16_t transform_flash_ticks = 0u;
    bool attack_connected = false;
    bool boss_transformed = false;

    math::Vec3 body_tint{0.35f, 0.24f, 0.36f};
    math::Vec3 rim_tint{0.92f, 0.28f, 0.38f};
};

class DescentPhaseSession {
public:
    void load_phase(std::uint32_t phase_number,
                    std::uint32_t unlocked_relics = static_cast<std::uint32_t>(RelicBit::All),
                    bool boss_rush = false);

    void step_tick(const HunterInput& input, float dt_sec = 1.0f / 120.0f);

    [[nodiscard]] bool advance_next_phase();

    [[nodiscard]] static const std::array<ComboStepSpec, 9>& combo_table() noexcept;
    [[nodiscard]] static ComboRank rank_for_hits(std::uint32_t hits) noexcept;
    [[nodiscard]] static std::string_view rank_label(ComboRank rank) noexcept;

    [[nodiscard]] const PhaseSpec& phase() const noexcept { return phase_; }
    [[nodiscard]] const BiomeVisualProfile& lighting() const noexcept { return lighting_; }
    [[nodiscard]] const HunterState& hunter() const noexcept { return hunter_; }
    [[nodiscard]] HunterState& hunter_mut() noexcept { return hunter_; }
    [[nodiscard]] const std::vector<DescentEnemy>& enemies() const noexcept { return enemies_; }
    [[nodiscard]] std::vector<DescentEnemy>& enemies_mut() noexcept { return enemies_; }
    [[nodiscard]] const std::vector<math::Aabb2D>& platforms() const noexcept { return platforms_; }

    [[nodiscard]] std::uint32_t current_wave() const noexcept { return current_wave_; }
    [[nodiscard]] std::uint32_t total_waves() const noexcept { return total_waves_; }
    [[nodiscard]] std::uint32_t ticks_elapsed() const noexcept { return ticks_elapsed_; }
    [[nodiscard]] bool phase_cleared() const noexcept { return phase_cleared_; }
    [[nodiscard]] bool hunter_defeated() const noexcept { return hunter_defeated_; }
    [[nodiscard]] bool boss_rush_mode() const noexcept { return boss_rush_mode_; }
    [[nodiscard]] bool secret_discovered() const noexcept { return secret_discovered_; }
    [[nodiscard]] std::uint32_t total_damage_dealt() const noexcept { return total_damage_dealt_; }
    [[nodiscard]] std::uint32_t perfect_dodges_triggered() const noexcept { return perfect_dodges_triggered_; }
    [[nodiscard]] const DescentEnemy* active_boss() const noexcept;

private:
    void build_arena_geometry();
    void spawn_wave(std::uint32_t wave_index);
    void spawn_boss_for_phase();
    void start_combo_move(std::uint8_t move_idx);
    void apply_hunter_hit_pulse(const ComboStepSpec& move);
    void trigger_perfect_dodge();
    void update_enemies(float scaled_dt);

    PhaseSpec phase_{};
    BiomeVisualProfile lighting_{};
    HunterState hunter_{};
    std::vector<DescentEnemy> enemies_{};
    std::vector<math::Aabb2D> platforms_{};
    math::Vec2 secret_alcove_pos_{10.5f, 4.4f};

    std::uint32_t next_enemy_id_ = 1u;
    std::uint32_t current_wave_ = 1u;
    std::uint32_t total_waves_ = 1u;
    std::uint32_t ticks_elapsed_ = 0u;
    bool phase_cleared_ = false;
    bool hunter_defeated_ = false;
    bool boss_rush_mode_ = false;
    bool secret_discovered_ = false;
    std::uint32_t total_damage_dealt_ = 0u;
    std::uint32_t perfect_dodges_triggered_ = 0u;
};

} // namespace umbra::descent
