#pragma once

#include "blood_song/AudioEngine.hpp"
#include "blood_song/CanonicalData.hpp"
#include "blood_song/RpgSystems.hpp"
#include "umbra/ui/Presentation25D.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace blood_song {

enum class GameMode : std::uint8_t {
    TitleMenu = 0u,
    StageSelect = 1u,
    Playing = 2u,
    BossIntro = 3u,
    Paused = 4u,
    Victory = 5u,
    GameOver = 6u
};

struct FrameInput {
    float move_x = 0.0f;         // -1..+1 analog movement
    bool jump_pressed = false;
    bool jump_held = false;
    bool jump_released = false;
    bool dodge_pressed = false;
    bool attack_pressed = false;
    bool dir_up = false;
    bool dir_down = false;
    bool slot1_pressed = false;
    bool slot2_pressed = false;
    bool slot3_pressed = false;
    bool slot4_pressed = false;
    bool potion_pressed = false;
    bool pause_pressed = false;
};

/// Castlevania: Symphony of the Night physics profile @ 120 Hz.
struct SotNPhysicsConfig {
    float gravity_up = -36.0f;          // Firm ascent
    float gravity_down = -54.0f;        // 1.50x heavier descent (eliminates floatiness)
    float apex_vel_threshold = 1.2f;    // Apex hang band
    float apex_gravity_mult = 0.72f;    // Short readable hang-time at apex
    float terminal_vel = -18.5f;        // Fall clamp
    float jump_impulse = 13.1f;         // ~2.39 m apex in 0.377 s (45 ticks)
    float jump_cut_mult = 0.45f;        // Variable jump height when button released early
    float double_jump_impulse = 11.8f;  // ~1.93 m crisp second jump
    std::uint16_t coyote_ticks = 10u;       // 83.3 ms after leaving ground
    std::uint16_t jump_buffer_ticks = 12u;  // 100.0 ms before landing
    float ground_accel = 72.0f;         // Snappy start
    float ground_decel = 96.0f;         // Crisp stop (no sliding)
    float air_accel = 44.0f;
    float air_decel = 24.0f;
    float enemy_gravity_up = -36.0f;
    float enemy_gravity_down = -46.0f;  // Slightly slower fall for rewarding air juggles
};

struct PlayerState {
    float x = 3.0f;
    float y = 0.0f;              // height above ground (meters)
    float vx = 0.0f;
    float vy = 0.0f;
    float facing = 1.0f;         // +1 right, -1 left
    bool on_ground = true;
    int jumps_used = 0;          // supports double-jump (SotN Leap Stone feel)
    std::uint16_t coyote_timer = 0u;
    std::uint16_t jump_buffer_timer = 0u;
    bool jump_cut_applied = false;
    bool pending_jump_release = false;

    float hp = 100.0f;
    float max_hp = 100.0f;
    float aura = 25.0f;
    float max_aura = 100.0f;
    std::uint32_t potions = 3u;
    std::uint32_t level = 1u;
    std::uint32_t xp = 0u;
    std::uint32_t xp_to_next = 100u;

    // Dodge / backdash with i-frames and attack/jump cancel
    float dodge_timer = 0.0f;
    float dodge_elapsed = 0.0f;
    float dodge_invuln_timer = 0.0f;
    float dodge_cd_timer = 0.0f;

    // Attack / multi-hit combo state (matches canonical ataques.json hits_contados)
    AttackKind active_attack = AttackKind::Neutro1;
    float attack_timer = 0.0f;
    float attack_duration = 0.0f;
    std::uint8_t attack_hits_total = 1u;
    std::uint8_t attack_hits_done = 0u;
    std::uint8_t neutral_chain_step = 0u; // 0,1,2 -> N1,N2,N3
    float combo_timer = 0.0f;             // counts down from 1.6s
    std::uint32_t combo_count = 0u;
    std::uint32_t best_combo = 0u;

    // Slot cooldowns & status
    std::array<float, 4> slot_cd{};
    float snare_timer = 0.0f; // slow/root applied by Raiz-Subterrânea / Inseto-Carne
    std::uint32_t hurt_flash_ticks = 0u;

    [[nodiscard]] bool is_dodging() const noexcept { return dodge_timer > 0.0f; }
    [[nodiscard]] bool is_invulnerable() const noexcept { return dodge_invuln_timer > 0.0f; }
    [[nodiscard]] bool is_attacking() const noexcept { return attack_timer > 0.0f; }
};

struct EnemyEntity {
    std::uint32_t uid = 0u;
    std::string spec_id;
    std::string display_name;
    EnemyArchetype archetype = EnemyArchetype::Melee;
    bool is_boss = false;

    float x = 10.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float facing = -1.0f;
    std::uint8_t juggle_hits = 0u;

    float hp = 32.0f;
    float max_hp = 32.0f;
    float speed = 3.4f;
    float attack_cd = 1.4f;
    float attack_timer = 0.8f;
    float telegraph_timer = 0.0f; // flashes bright red before striking
    float hurt_timer = 0.0f;
    float support_heal_cd = 3.2f; // used by Espírito da Árvore Morta
    float aura_reward = 4.0f;
    bool alive = true;

    // Boss-specific state (Guardião da Floresta: 65%/35%, summons galho_vivo max 2 sim / 4 total in phase B)
    std::uint8_t boss_phase = 1u; // 1 (>=65%), 2 (35%-65%), 3 (<35%)
    std::uint8_t boss_attack_step = 0u; // cycles 4 canonical boss attacks
    std::uint32_t summons_total = 0u;
    float summon_cd = 3.5f;
    bool wound_65_visible = false; // permanent boss wound overlay <= 12% coverage
    bool wound_35_visible = false;
};

struct BloodProjectile {
    float x = 0.0f;
    float y = 0.8f;
    float vx = 14.0f;
    float damage = 22.0f;
    float life_s = 1.1f;
    bool from_player = true;
    bool alive = true;
};

struct SlashArcVfx {
    float x = 0.0f;
    float y = 0.8f;
    float facing = 1.0f;
    float age_s = 0.0f;
    float duration_s = 0.24f;
    float scale = 1.0f;
};

struct RoomState {
    std::uint32_t room_index = 1u;
    std::uint32_t room_total = 3u;
    float room_min_x = 0.0f;
    float room_max_x = 18.0f;
    bool room_cleared = false;
    bool go_visible = false;
    bool adjacent_preloaded = false; // continuous transition without fade/loading screen
};

/// Deterministic 120 Hz Blood Song combat and traversal simulation.
class GameWorld {
public:
    static constexpr float kSlowMoFinisherScale = 0.30f;

    explicit GameWorld(CanonicalCatalog catalog);

    void start_stage(std::uint32_t stage_number);
    void respawn_at_checkpoint(float checkpoint_x, float checkpoint_y, float hp = -1.0f);
    void set_mode(GameMode mode) noexcept { mode_ = mode; }
    void step(const FrameInput& input, float dt_sec = kSimFixedDt);

    [[nodiscard]] GameMode mode() const noexcept { return mode_; }
    [[nodiscard]] const CanonicalCatalog& catalog() const noexcept { return catalog_; }
    [[nodiscard]] const SotNPhysicsConfig& physics_config() const noexcept { return phys_; }
    [[nodiscard]] const PlayerState& player() const noexcept { return player_; }
    [[nodiscard]] const RoomState& room() const noexcept { return room_; }
    [[nodiscard]] const std::vector<EnemyEntity>& enemies() const noexcept { return enemies_; }
    [[nodiscard]] const std::vector<BloodProjectile>& projectiles() const noexcept { return projectiles_; }
    [[nodiscard]] const std::vector<SlashArcVfx>& slashes() const noexcept { return slashes_; }
    [[nodiscard]] const std::vector<umbra::ui::FloatingDamageEntry>& floating_damages() const noexcept { return floating_damages_; }
    [[nodiscard]] const std::vector<umbra::ui::OffscreenThreatIndicator>& offscreen_threats() const noexcept { return offscreen_threats_; }

    [[nodiscard]] std::uint32_t current_stage_number() const noexcept { return stage_number_; }
    [[nodiscard]] const StageSpec& current_stage_spec() const noexcept { return catalog_.stage(stage_number_); }
    [[nodiscard]] float elapsed_time_s() const noexcept { return elapsed_s_; }
    [[nodiscard]] float camera_x() const noexcept { return camera_x_; }
    [[nodiscard]] float screen_shake() const noexcept { return screen_shake_; }
    [[nodiscard]] float hitstop_remaining() const noexcept { return hitstop_timer_; }
    [[nodiscard]] float time_scale() const noexcept { return (slow_mo_timer_ > 0.0f) ? kSlowMoFinisherScale : 1.0f; }
    [[nodiscard]] float stage_banner_timer() const noexcept { return stage_banner_timer_; }
    [[nodiscard]] std::uint32_t kills_total() const noexcept { return kills_total_; }
    [[nodiscard]] std::uint32_t total_hits_landed() const noexcept { return hits_landed_; }
    [[nodiscard]] std::uint32_t perfect_dodges() const noexcept { return perfect_dodges_; }
    [[nodiscard]] bool boss_defeated() const noexcept { return boss_defeated_; }
    void set_perfect_dodges(std::uint32_t count) noexcept { perfect_dodges_ = count; }
    void set_boss_defeated(bool defeated) noexcept { boss_defeated_ = defeated; }
    void set_stage_select_cursor(std::uint32_t stage) noexcept {
        const std::uint32_t max_stage = std::max<std::uint32_t>(1u, static_cast<std::uint32_t>(catalog_.slice_stages.size()));
        stage_select_cursor_ = std::clamp(stage, 1u, max_stage);
    }
    [[nodiscard]] std::uint32_t stage_select_cursor() const noexcept { return stage_select_cursor_; }
    void set_unlocked_stages_mask(std::uint32_t mask) noexcept { unlocked_stages_mask_ = (mask | 1u); }
    [[nodiscard]] std::uint32_t unlocked_stages_mask() const noexcept { return unlocked_stages_mask_; }
    /// Switches playable hero (Alaric/Roderick/Borin/Morgana [no hat]/Calenor), resetting attack/cooldown state cleanly.
    void set_selected_hero_id(std::uint8_t hero_id) noexcept;
    [[nodiscard]] std::uint8_t selected_hero_id() const noexcept { return selected_hero_id_; }
    [[nodiscard]] const HeroSpec& active_hero_spec() const noexcept { return catalog_.hero(selected_hero_id_); }
    [[nodiscard]] RpgLoadout& rpg() noexcept { return rpg_; }
    [[nodiscard]] const RpgLoadout& rpg() const noexcept { return rpg_; }
    void set_blood_accessibility(std::uint8_t mode) noexcept { blood_accessibility_ = (mode <= 2u) ? mode : 0u; }
    [[nodiscard]] std::uint8_t blood_accessibility() const noexcept { return blood_accessibility_; }
    [[nodiscard]] const EnemyEntity* active_boss() const noexcept;
    [[nodiscard]] const AudioEvents& audio_events() const noexcept { return audio_events_; }
    [[nodiscard]] std::array<float, 4> slot_cooldown_ratios() const noexcept;
    [[nodiscard]] std::string_view desired_alaric_clip() const noexcept;
    [[nodiscard]] std::uint64_t alaric_action_nonce() const noexcept { return alaric_action_nonce_; }
    [[nodiscard]] std::uint64_t sim_tick_count() const noexcept { return sim_tick_count_; }

    [[nodiscard]] static constexpr std::uint32_t xp_for_next_level(std::uint32_t level) noexcept {
        return 100u + ((level > 1u) ? (level - 1u) * 55u : 0u);
    }

private:
    void spawn_room_wave(std::uint32_t room_idx);
    void spawn_enemy(const std::string& enemy_id, float x, float hp_override = 0.0f);
    void spawn_boss_stage10();
    void try_start_attack(const FrameInput& input);
    void resolve_player_attack_hits();
    void grant_xp(std::uint32_t amount) noexcept;
    void update_enemies(float dt);
    void update_projectiles(float dt);
    void update_vfx(float dt);
    void advance_to_next_room();
    void emit_damage_number(float world_x, float world_y, std::int32_t dmg, bool is_crit);
    [[nodiscard]] std::uint32_t next_rng() noexcept;

    CanonicalCatalog catalog_{};
    SotNPhysicsConfig phys_{};
    AudioEvents audio_events_{};
    RpgLoadout rpg_{};
    GameMode mode_ = GameMode::TitleMenu;
    std::uint32_t stage_number_ = 1u;
    std::uint32_t next_uid_ = 1u;
    std::uint32_t rng_state_ = 0xB100D509u;

    PlayerState player_{};
    RoomState room_{};
    std::vector<EnemyEntity> enemies_;
    std::vector<BloodProjectile> projectiles_;
    std::vector<SlashArcVfx> slashes_;
    std::vector<umbra::ui::FloatingDamageEntry> floating_damages_;
    std::vector<umbra::ui::OffscreenThreatIndicator> offscreen_threats_;

    float elapsed_s_ = 0.0f;
    float camera_x_ = 5.0f;
    float hitstop_timer_ = 0.0f;
    float slow_mo_timer_ = 0.0f;
    float screen_shake_ = 0.0f;
    float stage_banner_timer_ = 0.0f;
    float boss_intro_timer_ = 0.0f;
    std::uint32_t kills_total_ = 0u;
    std::uint32_t hits_landed_ = 0u;
    std::uint32_t perfect_dodges_ = 0u;
    bool boss_defeated_ = false;
    std::uint32_t stage_select_cursor_ = 1u;
    std::uint32_t unlocked_stages_mask_ = 1u;
    std::uint8_t selected_hero_id_ = 0u;
    std::uint8_t blood_accessibility_ = 0u; // 0=Completo, 1=Reduzido, 2=Desligado
    std::uint64_t alaric_action_nonce_ = 0u;
    std::uint64_t sim_tick_count_ = 0u;
    std::uint32_t footstep_tick_accum_ = 0u;
};

} // namespace blood_song
