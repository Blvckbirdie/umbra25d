#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace blood_song {

inline constexpr std::uint32_t kTotalCampaignStages = 151u;
inline constexpr std::uint32_t kTotalCanonicalBosses = 16u;
inline constexpr std::uint32_t kSliceStageCount = 10u;
inline constexpr float kSimTickRateHz = 120.0f;
inline constexpr float kSimFixedDt = 1.0f / kSimTickRateHz;

enum class AttackKind : std::uint8_t {
    Neutro1 = 0u,
    Neutro2 = 1u,
    Neutro3 = 2u,
    FrenteInvestida = 3u,
    CimaLancador = 4u,
    BaixoEsmagamento = 5u,
    Slot1CorteGiratorio = 6u,
    Slot2InvestidaAprimorada = 7u,
    Slot3ProjetilVermelho = 8u,
    Slot4Ultimate = 9u
};

enum class EnemyArchetype : std::uint8_t {
    Melee = 0u,
    Ranged = 1u,
    Fast = 2u,
    Grabber = 3u,
    Swarm = 4u,
    Support = 5u,
    Tank = 6u
};

enum class HeroKind : std::uint8_t {
    Alaric = 0u,
    Roderick = 1u,
    Borin = 2u,
    Morgana = 3u,
    Calenor = 4u,
    Count = 5u
};

struct HeroSpec {
    HeroKind kind = HeroKind::Alaric;
    std::string id = "alaric";
    std::string display_name = "Alaric von Kreiger";
    std::string aura_color = "vermelha";
    bool no_hat = false; // Explicitly true for Morgana Salem
    float hp_max = 100.0f;
    float aura_max = 100.0f;
    float aura_on_basic_hit = 3.0f;
    float aura_on_dir_hit = 4.0f;
    float aura_on_hurt = 2.0f;
    float combo_window_s = 1.6f;
    float run_speed_ms = 5.2f;
    float jump_height_m = 2.4f;
    float jump_apex_s = 0.38f;
    float dodge_distance_m = 3.2f;
    float dodge_duration_s = 0.28f;
    float dodge_invuln_s = 0.22f;
    float dodge_cooldown_s = 0.65f;
    float potion_minor_hp = 35.0f;
    float potion_minor_pct = 0.35f;
    float potion_major_pct = 0.70f;
    std::array<float, 4> aura_rgba{0.90f, 0.18f, 0.24f, 1.0f};
};

struct AttackSpec {
    AttackKind kind = AttackKind::Neutro1;
    std::string id;
    std::string display_name;
    float damage = 8.0f;
    float cooldown_s = 0.0f;
    float aura_cost = 0.0f;
    float duration_s = 0.32f;
    float hitstop_s = 0.035f;
    float range_m = 2.2f;
    std::uint32_t unlock_stage = 1u;
};

struct EnemySpec {
    std::string id;
    std::string display_name;
    EnemyArchetype archetype = EnemyArchetype::Melee;
    float hp_max = 32.0f;
    float speed_ms = 3.4f;
    float attack_cooldown_s = 1.4f;
    float aura_reward = 4.0f;
    std::uint32_t intro_stage = 1u;
    std::uint32_t pressure_weight = 1u;
};

struct WaveSpawnSpec {
    std::string arena_name;
    std::string enemy_id;
    std::uint32_t order = 1u;
    std::uint32_t count = 1u;
    float hp_override = 0.0f; // 0 = use EnemySpec::hp_max
};

struct StageSpec {
    std::uint32_t number = 1u;
    std::string id;
    std::string display_name;
    std::string novelty_attack;
    std::string novelty_enemy_id;
    std::uint32_t max_active = 3u;
    std::string boss_id;
    std::vector<WaveSpawnSpec> waves;
};

struct BossSpec {
    std::uint32_t stage = 10u;
    std::string id;
    std::string display_name;
    float hp_max = 850.0f;
    float phase_b_threshold = 0.65f;
    float phase_c_threshold = 0.35f;
    std::string summon_enemy_id = "galho_vivo";
    std::uint32_t summon_max_simultaneous = 2u;
    std::uint32_t summon_max_total = 4u;
    float post_summon_window_s = 1.8f;
    bool implemented_in_slice = false;
};

struct CanonicalCatalog {
    HeroSpec alaric{};
    std::array<HeroSpec, 5> all_heroes{};
    std::array<AttackSpec, 10> alaric_attacks{};
    std::vector<EnemySpec> stage1_enemies;
    std::vector<StageSpec> slice_stages;
    std::array<BossSpec, kTotalCanonicalBosses> all_bosses{};

    /// Loads canonical tuning from Symphony-of-Blood exported JSON directory (with verified fallbacks).
    [[nodiscard]] static CanonicalCatalog load_from_data_dir(const std::string& data_dir);

    [[nodiscard]] const EnemySpec* find_enemy(const std::string& id) const noexcept;
    [[nodiscard]] const HeroSpec& hero(std::uint8_t hero_id) const noexcept {
        return all_heroes[(hero_id < all_heroes.size()) ? hero_id : 0u];
    }
    [[nodiscard]] static float aura_weakness_multiplier(std::uint8_t attacker_hero_id, std::uint8_t defender_hero_id) noexcept;
    [[nodiscard]] const AttackSpec& attack(AttackKind kind) const noexcept;
    [[nodiscard]] const StageSpec& stage(std::uint32_t number) const noexcept;
    [[nodiscard]] const BossSpec& boss_stage10() const noexcept { return all_bosses[0]; }
};

} // namespace blood_song
