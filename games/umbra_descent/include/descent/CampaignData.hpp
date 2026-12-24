#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace umbra::descent {

inline constexpr std::uint32_t kTotalPhases = 151u;
inline constexpr std::uint32_t kStageCount = 5u;
inline constexpr std::uint32_t kBiomeCount = 10u;

enum class StageId : std::uint8_t {
    ForestAndSwamp = 1,
    MirageAndDesert = 2,
    DesertCastle = 3,
    Underworld = 4,
    UnderworldCore = 5
};

enum class BiomeId : std::uint8_t {
    DenseForest = 0,
    CorruptedSwamp = 1,
    MirageDesert = 2,
    DesertRuins = 3,
    CastleExterior = 4,
    CastleInterior = 5,
    LavaFields = 6,
    AshCaverns = 7,
    OuterCore = 8,
    ThroneAbyss = 9
};

enum class PhaseKind : std::uint8_t {
    LinearTraversal = 0,
    MetroidvaniaSecret = 1,
    WaveArena = 2,
    RelicSanctum = 3,
    BossSanctum = 4
};

inline constexpr std::uint32_t kBossCount = 16u;

enum class BossId : std::uint8_t {
    None = 0,
    BriarStalker = 1,     // Fase 10 — Floresta Densa
    SwampHydra = 2,       // Fase 20 — Pântano Corrompido
    ForestLord = 3,       // Fase 30 — Senhor da Floresta
    MirageWraith = 4,     // Fase 40 — Deserto de Miragem
    SandColossus = 5,     // Fase 50 — Ruínas do Deserto
    SandSultan = 6,       // Fase 60 — Sultão das Areias
    AlphaGargoyle = 7,    // Fase 70 — Muralhas do Castelo
    TorchExecutioner = 8, // Fase 80 — Interior do Castelo
    CastleLord = 9,       // Fase 90 — Senhor do Castelo
    MagmaDemon = 10,      // Fase 100 — Campos de Lava
    AshKnight = 11,       // Fase 110 — Cavernas de Cinzas
    UnderworldLord = 12,  // Fase 120 — Senhor do Submundo
    FallenAngel = 13,     // Fase 130 — Anjo Caído
    PrimordialBeast = 14, // Fase 140 — Besta Primordial
    Dracula = 15,         // Fase 150 — Drácula (2 Formas)
    Lucifer = 16          // Fase 151 — Lúcifer (2 Formas)
};

enum class RelicBit : std::uint32_t {
    None = 0u,
    DoubleJump = 1u << 0u,
    ShadowTimeDodge = 1u << 1u,
    ThousandEdgeFlurry = 1u << 2u,
    AbyssalStep = 1u << 3u,
    CrimsonResonance = 1u << 4u,
    All = (1u << 5u) - 1u
};

struct BiomeVisualProfile {
    BiomeId id = BiomeId::DenseForest;
    StageId stage = StageId::ForestAndSwamp;
    std::string_view name{};
    std::string_view motif{};

    math::Vec3 sky_top{};
    math::Vec3 sky_horizon{};
    math::Vec3 ground_tint{};
    math::Vec3 fog_color{};
    float fog_density = 0.25f;

    math::Vec3 rim_color{};
    float rim_intensity = 1.6f;

    // Dark-gothic cartoon ink outline & cel-shading tuning
    math::Vec3 ink_outline_color{0.03f, 0.02f, 0.04f};
    float ink_thickness = 2.0f;
    float cel_band_sharpness = 0.85f;

    math::Vec3 accent_light{};
    math::Vec3 ambient_particle_color{};
    std::uint8_t bgm_mood = 0u;
};

struct BossFormSpec {
    std::string_view form_name{};
    float max_hp = 1200.0f;
    float scale = 1.35f;
    float aggression = 1.0f;
    float attack_damage = 18.0f;
    math::Vec3 body_tint{};
    math::Vec3 rim_tint{};
    std::string_view signature_move{};
};

struct BossSpec {
    BossId id = BossId::None;
    std::uint32_t phase_number = 30u;
    StageId stage = StageId::ForestAndSwamp;
    BiomeId biome = BiomeId::CorruptedSwamp;
    std::string_view name{};
    std::string_view title{};
    std::uint8_t form_count = 1u;
    std::array<BossFormSpec, 2> forms{};
};

struct PhaseSpec {
    std::uint32_t phase_number = 1u; // 1..151
    StageId stage = StageId::ForestAndSwamp;
    BiomeId biome = BiomeId::DenseForest;
    PhaseKind kind = PhaseKind::LinearTraversal;

    // Monotonic descent darkness intensity (0.0 at phase 1 -> 1.0 at phase 151)
    float darkness_intensity = 0.0f;
    float corruption_glow = 0.0f;

    std::uint32_t wave_count = 1u;
    std::uint32_t enemy_budget = 4u;
    float enemy_hp_scale = 1.0f;
    bool has_secret_alcove = false;
    std::uint32_t granted_relic_mask = 0u;
    BossId boss_id = BossId::None;

    std::string_view stage_name{};
    std::string_view biome_name{};
};

[[nodiscard]] const std::array<BiomeVisualProfile, kBiomeCount>& all_biomes() noexcept;
[[nodiscard]] const BiomeVisualProfile& biome_profile(BiomeId id) noexcept;
[[nodiscard]] BiomeVisualProfile evaluate_phase_lighting(std::uint32_t phase_number) noexcept;
[[nodiscard]] PhaseSpec build_phase_spec(std::uint32_t phase_number) noexcept;

[[nodiscard]] const std::vector<BossSpec>& all_bosses() noexcept;
[[nodiscard]] const BossSpec* find_boss(BossId id) noexcept;
[[nodiscard]] const BossSpec* boss_for_phase(std::uint32_t phase_number) noexcept;

[[nodiscard]] std::string_view stage_name(StageId stage) noexcept;
[[nodiscard]] std::string_view biome_name(BiomeId biome) noexcept;
[[nodiscard]] std::string_view phase_kind_name(PhaseKind kind) noexcept;

} // namespace umbra::descent
