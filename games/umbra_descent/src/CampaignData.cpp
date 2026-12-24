#include "descent/CampaignData.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace umbra::descent {

namespace {

[[nodiscard]] constexpr std::uint32_t clamp_phase(std::uint32_t phase_number) noexcept {
    if (phase_number < 1u) {
        return 1u;
    }
    if (phase_number > kTotalPhases) {
        return kTotalPhases;
    }
    return phase_number;
}

[[nodiscard]] constexpr StageId stage_for_phase(std::uint32_t phase) noexcept {
    if (phase <= 30u) {
        return StageId::ForestAndSwamp;
    }
    if (phase <= 60u) {
        return StageId::MirageAndDesert;
    }
    if (phase <= 90u) {
        return StageId::DesertCastle;
    }
    if (phase <= 120u) {
        return StageId::Underworld;
    }
    return StageId::UnderworldCore;
}

[[nodiscard]] constexpr BiomeId biome_for_phase(std::uint32_t phase) noexcept {
    if (phase <= 15u) {
        return BiomeId::DenseForest;
    }
    if (phase <= 30u) {
        return BiomeId::CorruptedSwamp;
    }
    if (phase <= 45u) {
        return BiomeId::MirageDesert;
    }
    if (phase <= 60u) {
        return BiomeId::DesertRuins;
    }
    if (phase <= 75u) {
        return BiomeId::CastleExterior;
    }
    if (phase <= 90u) {
        return BiomeId::CastleInterior;
    }
    if (phase <= 105u) {
        return BiomeId::LavaFields;
    }
    if (phase <= 120u) {
        return BiomeId::AshCaverns;
    }
    if (phase <= 139u) {
        return BiomeId::OuterCore;
    }
    return BiomeId::ThroneAbyss;
}

[[nodiscard]] constexpr math::Vec3 clamp_rgb(math::Vec3 c, float lo, float hi) noexcept {
    return {
        math::clamp(c.x, lo, hi),
        math::clamp(c.y, lo, hi),
        math::clamp(c.z, lo, hi)
    };
}

[[nodiscard]] constexpr std::uint32_t relic_for_phase(std::uint32_t phase) noexcept {
    switch (phase) {
        case 8u:
            return static_cast<std::uint32_t>(RelicBit::DoubleJump);
        case 38u:
            return static_cast<std::uint32_t>(RelicBit::ShadowTimeDodge);
        case 68u:
            return static_cast<std::uint32_t>(RelicBit::ThousandEdgeFlurry);
        case 98u:
            return static_cast<std::uint32_t>(RelicBit::AbyssalStep);
        case 125u:
            return static_cast<std::uint32_t>(RelicBit::CrimsonResonance);
        default:
            return static_cast<std::uint32_t>(RelicBit::None);
    }
}

[[nodiscard]] constexpr BossId boss_id_for_phase(std::uint32_t phase) noexcept {
    switch (phase) {
        case 10u:
            return BossId::BriarStalker;
        case 20u:
            return BossId::SwampHydra;
        case 30u:
            return BossId::ForestLord;
        case 40u:
            return BossId::MirageWraith;
        case 50u:
            return BossId::SandColossus;
        case 60u:
            return BossId::SandSultan;
        case 70u:
            return BossId::AlphaGargoyle;
        case 80u:
            return BossId::TorchExecutioner;
        case 90u:
            return BossId::CastleLord;
        case 100u:
            return BossId::MagmaDemon;
        case 110u:
            return BossId::AshKnight;
        case 120u:
            return BossId::UnderworldLord;
        case 130u:
            return BossId::FallenAngel;
        case 140u:
            return BossId::PrimordialBeast;
        case 150u:
            return BossId::Dracula;
        case 151u:
            return BossId::Lucifer;
        default:
            return BossId::None;
    }
}

[[nodiscard]] constexpr std::pair<std::uint32_t, std::uint32_t> biome_phase_bounds(BiomeId biome) noexcept {
    switch (biome) {
        case BiomeId::DenseForest:
            return {1u, 15u};
        case BiomeId::CorruptedSwamp:
            return {16u, 30u};
        case BiomeId::MirageDesert:
            return {31u, 45u};
        case BiomeId::DesertRuins:
            return {46u, 60u};
        case BiomeId::CastleExterior:
            return {61u, 75u};
        case BiomeId::CastleInterior:
            return {76u, 90u};
        case BiomeId::LavaFields:
            return {91u, 105u};
        case BiomeId::AshCaverns:
            return {106u, 120u};
        case BiomeId::OuterCore:
            return {121u, 139u};
        case BiomeId::ThroneAbyss:
            return {140u, 151u};
    }
    return {1u, 15u};
}

} // namespace

const std::array<BiomeVisualProfile, kBiomeCount>& all_biomes() noexcept {
    static const std::array<BiomeVisualProfile, kBiomeCount> kBiomes = {{
        // 0: Floresta Densa (1-15) — crepúsculo esmeralda sob luar alto
        BiomeVisualProfile{
            BiomeId::DenseForest,
            StageId::ForestAndSwamp,
            "Floresta Densa",
            "Copas retorcidas, névoa lunar e ruínas musgosas",
            {0.16f, 0.24f, 0.29f},
            {0.30f, 0.42f, 0.40f},
            {0.18f, 0.23f, 0.17f},
            {0.22f, 0.32f, 0.30f},
            0.18f,
            {0.58f, 0.90f, 0.78f},
            1.35f,
            {0.03f, 0.04f, 0.03f},
            1.65f,
            0.78f,
            {0.42f, 0.85f, 0.65f},
            {0.68f, 0.96f, 0.72f},
            0u
        },
        // 1: Pântano Corrompido (16-30) — miasma ácido e raízes negras
        BiomeVisualProfile{
            BiomeId::CorruptedSwamp,
            StageId::ForestAndSwamp,
            "Pântano Corrompido",
            "Águas turvas, esporos venenosos e galhos petrificados",
            {0.11f, 0.18f, 0.17f},
            {0.22f, 0.31f, 0.24f},
            {0.14f, 0.18f, 0.13f},
            {0.18f, 0.27f, 0.20f},
            0.26f,
            {0.52f, 0.92f, 0.46f},
            1.55f,
            {0.02f, 0.03f, 0.02f},
            1.85f,
            0.82f,
            {0.46f, 0.88f, 0.34f},
            {0.56f, 0.96f, 0.42f},
            1u
        },
        // 2: Deserto de Miragem (31-45) — dunas de âmbar em eclipse
        BiomeVisualProfile{
            BiomeId::MirageDesert,
            StageId::MirageAndDesert,
            "Deserto de Miragem",
            "Dunas alaranjadas, sol eclipsado e obeliscos distorcidos",
            {0.22f, 0.14f, 0.19f},
            {0.44f, 0.28f, 0.20f},
            {0.27f, 0.19f, 0.13f},
            {0.34f, 0.22f, 0.17f},
            0.30f,
            {0.98f, 0.72f, 0.36f},
            1.75f,
            {0.04f, 0.02f, 0.03f},
            2.00f,
            0.84f,
            {0.98f, 0.64f, 0.28f},
            {0.96f, 0.78f, 0.44f},
            2u
        },
        // 3: Ruínas do Deserto (46-60) — templos soterrados e areia violácea
        BiomeVisualProfile{
            BiomeId::DesertRuins,
            StageId::MirageAndDesert,
            "Ruínas do Deserto",
            "Colunatas quebradas, sarcófagos e ventos de areia escura",
            {0.14f, 0.10f, 0.18f},
            {0.28f, 0.18f, 0.22f},
            {0.19f, 0.14f, 0.15f},
            {0.24f, 0.16f, 0.20f},
            0.36f,
            {0.94f, 0.54f, 0.34f},
            1.92f,
            {0.03f, 0.02f, 0.04f},
            2.18f,
            0.86f,
            {0.92f, 0.48f, 0.28f},
            {0.90f, 0.62f, 0.38f},
            3u
        },
        // 4: Muralhas do Castelo (61-75) — gárgulas, tempestade índigo e tochas
        BiomeVisualProfile{
            BiomeId::CastleExterior,
            StageId::DesertCastle,
            "Muralhas do Castelo",
            "Ameias góticas, vitrais quebrados e relâmpagos distantes",
            {0.09f, 0.09f, 0.18f},
            {0.18f, 0.15f, 0.27f},
            {0.13f, 0.12f, 0.17f},
            {0.15f, 0.13f, 0.23f},
            0.42f,
            {0.58f, 0.72f, 1.00f},
            2.12f,
            {0.02f, 0.02f, 0.04f},
            2.38f,
            0.88f,
            {0.96f, 0.56f, 0.22f},
            {0.62f, 0.74f, 0.98f},
            4u
        },
        // 5: Interior do Castelo (76-90) — catedral carmesim e candelabros
        BiomeVisualProfile{
            BiomeId::CastleInterior,
            StageId::DesertCastle,
            "Interior do Castelo",
            "Salões abobadados, tapeçarias sangrentas e lustres de ferro",
            {0.08f, 0.05f, 0.11f},
            {0.16f, 0.08f, 0.14f},
            {0.11f, 0.08f, 0.11f},
            {0.14f, 0.07f, 0.13f},
            0.48f,
            {0.96f, 0.34f, 0.46f},
            2.32f,
            {0.02f, 0.01f, 0.03f},
            2.56f,
            0.90f,
            {0.98f, 0.32f, 0.34f},
            {0.96f, 0.42f, 0.48f},
            5u
        },
        // 6: Campos de Lava (91-105) — basalto negro e rios incandescentes
        BiomeVisualProfile{
            BiomeId::LavaFields,
            StageId::Underworld,
            "Campos de Lava",
            "Pontes de obsidiana, fissuras de magma e fumaça sulfurosa",
            {0.09f, 0.03f, 0.04f},
            {0.22f, 0.07f, 0.05f},
            {0.10f, 0.05f, 0.05f},
            {0.18f, 0.06f, 0.05f},
            0.55f,
            {1.00f, 0.44f, 0.18f},
            2.52f,
            {0.02f, 0.01f, 0.01f},
            2.76f,
            0.92f,
            {1.00f, 0.38f, 0.12f},
            {1.00f, 0.56f, 0.22f},
            6u
        },
        // 7: Cavernas de Cinzas (106-120) — catacumbas sufocantes e brasas pálidas
        BiomeVisualProfile{
            BiomeId::AshCaverns,
            StageId::Underworld,
            "Cavernas de Cinzas",
            "Estalactites de osso, chuva de cinzas e ecos abissais",
            {0.05f, 0.04f, 0.06f},
            {0.11f, 0.09f, 0.11f},
            {0.08f, 0.07f, 0.08f},
            {0.10f, 0.08f, 0.10f},
            0.62f,
            {0.86f, 0.78f, 0.94f},
            2.70f,
            {0.01f, 0.01f, 0.02f},
            2.96f,
            0.93f,
            {0.92f, 0.42f, 0.26f},
            {0.82f, 0.78f, 0.86f},
            7u
        },
        // 8: Núcleo Externo (121-139) — geometria profana e pulsos violetas
        BiomeVisualProfile{
            BiomeId::OuterCore,
            StageId::UnderworldCore,
            "Núcleo Externo",
            "Anéis de obsidiana flutuantes, runas arcanas e fendas no vazio",
            {0.04f, 0.02f, 0.07f},
            {0.09f, 0.03f, 0.13f},
            {0.06f, 0.03f, 0.08f},
            {0.08f, 0.03f, 0.12f},
            0.70f,
            {0.82f, 0.32f, 1.00f},
            2.92f,
            {0.01f, 0.005f, 0.02f},
            3.15f,
            0.95f,
            {0.86f, 0.24f, 0.96f},
            {0.90f, 0.46f, 1.00f},
            8u
        },
        // 9: Trono do Abismo (140-151) — escuridão absoluta, rubi e ouro caído
        BiomeVisualProfile{
            BiomeId::ThroneAbyss,
            StageId::UnderworldCore,
            "Trono do Abismo",
            "Altar do Eclipse Final, pilares de sangue cristalizado e fogo negro",
            {0.02f, 0.01f, 0.03f},
            {0.06f, 0.015f, 0.04f},
            {0.04f, 0.015f, 0.03f},
            {0.05f, 0.015f, 0.035f},
            0.78f,
            {1.00f, 0.20f, 0.30f},
            3.20f,
            {0.005f, 0.005f, 0.01f},
            3.35f,
            0.97f,
            {1.00f, 0.16f, 0.26f},
            {1.00f, 0.36f, 0.42f},
            9u
        }
    }};
    return kBiomes;
}

const BiomeVisualProfile& biome_profile(BiomeId id) noexcept {
    const auto idx = static_cast<std::size_t>(id);
    const auto& biomes = all_biomes();
    return idx < biomes.size() ? biomes[idx] : biomes[0u];
}

BiomeVisualProfile evaluate_phase_lighting(std::uint32_t phase_number) noexcept {
    const std::uint32_t phase = clamp_phase(phase_number);
    const BiomeId biome = biome_for_phase(phase);
    BiomeVisualProfile out = biome_profile(biome);

    const float darkness = static_cast<float>(phase - 1u) / static_cast<float>(kTotalPhases - 1u);
    const auto [b_start, b_end] = biome_phase_bounds(biome);
    const float local_span = static_cast<float>(b_end > b_start ? (b_end - b_start) : 1u);
    const float local_t = math::saturate(static_cast<float>(phase - b_start) / local_span);

    // Progressive darkening across the full 151-phase descent plus intra-biome depth.
    const float sky_darken = 1.0f - (0.38f * darkness + 0.16f * local_t);
    const float ground_darken = 1.0f - (0.34f * darkness + 0.14f * local_t);
    const float fog_darken = 1.0f - (0.28f * darkness + 0.12f * local_t);

    out.sky_top = clamp_rgb(out.sky_top * sky_darken, 0.008f, 1.0f);
    out.sky_horizon = clamp_rgb(out.sky_horizon * sky_darken, 0.012f, 1.0f);
    out.ground_tint = clamp_rgb(out.ground_tint * ground_darken, 0.015f, 1.0f);
    out.fog_color = clamp_rgb(out.fog_color * fog_darken, 0.010f, 1.0f);

    // Fog density, rim light punch, and dark-cartoon ink lineweight escalate toward the abyss.
    const bool is_boss = (boss_id_for_phase(phase) != BossId::None);
    out.fog_density = math::clamp(out.fog_density + 0.06f * local_t + 0.05f * darkness, 0.12f, 0.88f);
    out.rim_intensity = math::clamp(
        out.rim_intensity + 0.22f * local_t + 0.35f * darkness + (is_boss ? 0.28f : 0.0f),
        1.25f,
        3.80f);
    out.ink_thickness = math::clamp(
        out.ink_thickness + 0.18f * local_t + 0.28f * darkness + (is_boss ? 0.15f : 0.0f),
        1.50f,
        3.90f);
    out.cel_band_sharpness = math::clamp(out.cel_band_sharpness + 0.04f * darkness, 0.75f, 0.99f);

    if (is_boss) {
        out.accent_light = clamp_rgb(out.accent_light * 1.18f, 0.0f, 1.25f);
    }

    return out;
}

PhaseSpec build_phase_spec(std::uint32_t phase_number) noexcept {
    const std::uint32_t phase = clamp_phase(phase_number);
    const StageId stage = stage_for_phase(phase);
    const BiomeId biome = biome_for_phase(phase);
    const BossId boss = boss_id_for_phase(phase);
    const std::uint32_t relic_mask = relic_for_phase(phase);

    const float darkness = static_cast<float>(phase - 1u) / static_cast<float>(kTotalPhases - 1u);
    const std::uint32_t stage_idx = static_cast<std::uint32_t>(stage) - 1u;

    PhaseSpec spec{};
    spec.phase_number = phase;
    spec.stage = stage;
    spec.biome = biome;
    spec.darkness_intensity = darkness;
    spec.corruption_glow = math::saturate(darkness * 0.85f + (boss != BossId::None ? 0.15f : 0.0f));
    spec.boss_id = boss;
    spec.granted_relic_mask = relic_mask;
    spec.stage_name = stage_name(stage);
    spec.biome_name = biome_name(biome);

    spec.enemy_hp_scale = 1.0f + darkness * 2.65f + static_cast<float>(stage_idx) * 0.12f;

    if (boss != BossId::None) {
        spec.kind = PhaseKind::BossSanctum;
        spec.wave_count = 1u;
        spec.enemy_budget = 1u;
        spec.has_secret_alcove = false;
    } else if (relic_mask != 0u) {
        spec.kind = PhaseKind::RelicSanctum;
        spec.wave_count = 2u;
        spec.enemy_budget = 5u + stage_idx * 2u;
        spec.has_secret_alcove = true;
    } else if ((phase % 5u == 0u) || (phase % 7u == 0u)) {
        spec.kind = PhaseKind::WaveArena;
        spec.wave_count = 3u + (stage_idx % 3u); // 3..5 waves
        spec.enemy_budget = 6u + stage_idx * 2u + (phase % 3u);
        spec.has_secret_alcove = (phase % 10u == 0u);
    } else if (phase % 3u == 0u) {
        spec.kind = PhaseKind::MetroidvaniaSecret;
        spec.wave_count = 2u;
        spec.enemy_budget = 5u + stage_idx * 2u;
        spec.has_secret_alcove = true;
    } else {
        spec.kind = PhaseKind::LinearTraversal;
        spec.wave_count = (stage_idx >= 3u) ? 2u : 1u;
        spec.enemy_budget = 4u + stage_idx * 2u + (phase % 2u);
        spec.has_secret_alcove = (phase % 4u == 1u && phase > 1u);
    }

    return spec;
}

const std::vector<BossSpec>& all_bosses() noexcept {
    static const std::vector<BossSpec> kBosses = {
        // 1) Fase 10 — Espreitador dos Espinhos (1 forma)
        BossSpec{
            BossId::BriarStalker,
            10u,
            StageId::ForestAndSwamp,
            BiomeId::DenseForest,
            "Espreitador dos Espinhos",
            "Predador dos Galhos Retorcidos",
            1u,
            {{
                BossFormSpec{
                    "Fera de Casca Sombria",
                    620.0f,
                    1.28f,
                    0.95f,
                    11.0f,
                    {0.16f, 0.28f, 0.22f},
                    {0.58f, 0.94f, 0.72f},
                    "Investida das Garras de Cipó"
                },
                BossFormSpec{}
            }}
        },
        // 2) Fase 20 — Hidra do Pântano (1 forma)
        BossSpec{
            BossId::SwampHydra,
            20u,
            StageId::ForestAndSwamp,
            BiomeId::CorruptedSwamp,
            "Hidra do Pântano",
            "Soberana do Musgo Venenoso",
            1u,
            {{
                BossFormSpec{
                    "Serpente de Esporos Negros",
                    780.0f,
                    1.34f,
                    1.00f,
                    13.0f,
                    {0.14f, 0.26f, 0.16f},
                    {0.54f, 0.96f, 0.42f},
                    "Baforada de Miasma Corrosivo"
                },
                BossFormSpec{}
            }}
        },
        // 3) Fase 30 — Senhor da Floresta (1 forma)
        BossSpec{
            BossId::ForestLord,
            30u,
            StageId::ForestAndSwamp,
            BiomeId::CorruptedSwamp,
            "Senhor da Floresta",
            "Guardião das Raízes Sombrias",
            1u,
            {{
                BossFormSpec{
                    "Colosso de Raízes Negras",
                    950.0f,
                    1.38f,
                    1.05f,
                    14.0f,
                    {0.18f, 0.30f, 0.20f},
                    {0.48f, 0.96f, 0.44f},
                    "Erupção de Espinhos Venenosos"
                },
                BossFormSpec{}
            }}
        },
        // 4) Fase 40 — Espectro da Miragem (1 forma)
        BossSpec{
            BossId::MirageWraith,
            40u,
            StageId::MirageAndDesert,
            BiomeId::MirageDesert,
            "Espectro da Miragem",
            "Assassino do Calor Dourado",
            1u,
            {{
                BossFormSpec{
                    "Ilusão das Dunas Ardentes",
                    1080.0f,
                    1.36f,
                    1.12f,
                    15.0f,
                    {0.40f, 0.26f, 0.16f},
                    {0.98f, 0.78f, 0.34f},
                    "Corte Duplo de Miragem"
                },
                BossFormSpec{}
            }}
        },
        // 5) Fase 50 — Colosso de Areia (1 forma)
        BossSpec{
            BossId::SandColossus,
            50u,
            StageId::MirageAndDesert,
            BiomeId::DesertRuins,
            "Colosso de Areia",
            "Sentinela das Estátuas Antigas",
            1u,
            {{
                BossFormSpec{
                    "Estátua Viva das Ruínas",
                    1220.0f,
                    1.48f,
                    1.15f,
                    16.0f,
                    {0.34f, 0.22f, 0.18f},
                    {0.96f, 0.58f, 0.30f},
                    "Esmagamento do Obelisco"
                },
                BossFormSpec{}
            }}
        },
        // 6) Fase 60 — Sultão das Areias (1 forma)
        BossSpec{
            BossId::SandSultan,
            60u,
            StageId::MirageAndDesert,
            BiomeId::DesertRuins,
            "Sultão das Areias",
            "Espectro da Miragem Eterna",
            1u,
            {{
                BossFormSpec{
                    "Soberano da Tempestade Dourada",
                    1350.0f,
                    1.44f,
                    1.20f,
                    17.0f,
                    {0.42f, 0.27f, 0.16f},
                    {1.00f, 0.72f, 0.30f},
                    "Cimitarra do Vórtice de Areia"
                },
                BossFormSpec{}
            }}
        },
        // 7) Fase 70 — Gárgula Alfa (1 forma)
        BossSpec{
            BossId::AlphaGargoyle,
            70u,
            StageId::DesertCastle,
            BiomeId::CastleExterior,
            "Gárgula Alfa",
            "Vigia das Muralhas Assombradas",
            1u,
            {{
                BossFormSpec{
                    "Asas de Pedra Amaldiçoada",
                    1520.0f,
                    1.44f,
                    1.26f,
                    18.0f,
                    {0.20f, 0.20f, 0.30f},
                    {0.62f, 0.74f, 1.00f},
                    "Mergulho de Pedra Tempestuosa"
                },
                BossFormSpec{}
            }}
        },
        // 8) Fase 80 — Carrasco das Tochas (1 forma)
        BossSpec{
            BossId::TorchExecutioner,
            80u,
            StageId::DesertCastle,
            BiomeId::CastleInterior,
            "Carrasco das Tochas",
            "Inquisidor dos Corredores Sombrios",
            1u,
            {{
                BossFormSpec{
                    "Lâmina das Chamas Púrpuras",
                    1680.0f,
                    1.48f,
                    1.30f,
                    19.0f,
                    {0.24f, 0.14f, 0.30f},
                    {0.92f, 0.38f, 0.88f},
                    "Guilhotina da Chama Maldita"
                },
                BossFormSpec{}
            }}
        },
        // 9) Fase 90 — Senhor do Castelo (1 forma)
        BossSpec{
            BossId::CastleLord,
            90u,
            StageId::DesertCastle,
            BiomeId::CastleInterior,
            "Senhor do Castelo",
            "Carcereiro da Fortaleza Carmesim",
            1u,
            {{
                BossFormSpec{
                    "Cavaleiro da Noite Eterna",
                    1850.0f,
                    1.50f,
                    1.35f,
                    20.0f,
                    {0.24f, 0.16f, 0.28f},
                    {0.96f, 0.32f, 0.48f},
                    "Corte da Lança de Obsidiana"
                },
                BossFormSpec{}
            }}
        },
        // 10) Fase 100 — Demônio do Magma (1 forma)
        BossSpec{
            BossId::MagmaDemon,
            100u,
            StageId::Underworld,
            BiomeId::LavaFields,
            "Demônio do Magma",
            "Fera dos Rios Incandescentes",
            1u,
            {{
                BossFormSpec{
                    "Bruto de Basalto Ardente",
                    2040.0f,
                    1.54f,
                    1.40f,
                    21.0f,
                    {0.36f, 0.10f, 0.08f},
                    {1.00f, 0.42f, 0.14f},
                    "Erupção da Fissura de Lava"
                },
                BossFormSpec{}
            }}
        },
        // 11) Fase 110 — Cavaleiro das Cinzas (1 forma)
        BossSpec{
            BossId::AshKnight,
            110u,
            StageId::Underworld,
            BiomeId::AshCaverns,
            "Cavaleiro das Cinzas",
            "Sombra dos Ossos em Chamas",
            1u,
            {{
                BossFormSpec{
                    "Espadachim da Fumaça Tóxica",
                    2220.0f,
                    1.52f,
                    1.44f,
                    22.0f,
                    {0.26f, 0.16f, 0.18f},
                    {0.98f, 0.50f, 0.32f},
                    "Ciclone de Ossos Flamejantes"
                },
                BossFormSpec{}
            }}
        },
        // 12) Fase 120 — Senhor do Submundo (1 forma)
        BossSpec{
            BossId::UnderworldLord,
            120u,
            StageId::Underworld,
            BiomeId::AshCaverns,
            "Senhor do Submundo",
            "Tirano das Cinzas e do Magma",
            1u,
            {{
                BossFormSpec{
                    "Forjador das Almas Ardentes",
                    2400.0f,
                    1.58f,
                    1.48f,
                    23.0f,
                    {0.34f, 0.12f, 0.10f},
                    {1.00f, 0.44f, 0.16f},
                    "Martelo Vulcânico das Cinzas"
                },
                BossFormSpec{}
            }}
        },
        // 13) Fase 130 — Anjo Caído (1 forma)
        BossSpec{
            BossId::FallenAngel,
            130u,
            StageId::UnderworldCore,
            BiomeId::OuterCore,
            "Anjo Caído",
            "Arauto das Asas Quebradas",
            1u,
            {{
                BossFormSpec{
                    "Serafim da Ruína",
                    2800.0f,
                    1.56f,
                    1.65f,
                    25.0f,
                    {0.22f, 0.14f, 0.34f},
                    {0.84f, 0.38f, 1.00f},
                    "Julgamento das Penas Negras"
                },
                BossFormSpec{}
            }}
        },
        // 6) Fase 140 — Besta Primordial (1 forma)
        BossSpec{
            BossId::PrimordialBeast,
            140u,
            StageId::UnderworldCore,
            BiomeId::ThroneAbyss,
            "Besta Primordial",
            "Devorador do Vazio Antigo",
            1u,
            {{
                BossFormSpec{
                    "Leviatã Abissal",
                    3300.0f,
                    1.74f,
                    1.75f,
                    28.0f,
                    {0.20f, 0.08f, 0.18f},
                    {0.96f, 0.24f, 0.62f},
                    "Investida do Rugido Primordial"
                },
                BossFormSpec{}
            }}
        },
        // 7) Fase 150 — Drácula (2 Formas)
        BossSpec{
            BossId::Dracula,
            150u,
            StageId::UnderworldCore,
            BiomeId::ThroneAbyss,
            "Drácula",
            "Rei Imortal do Sangue",
            2u,
            {{
                BossFormSpec{
                    "Lorde das Trevas",
                    3600.0f,
                    1.58f,
                    1.85f,
                    30.0f,
                    {0.22f, 0.06f, 0.12f},
                    {0.98f, 0.20f, 0.30f},
                    "Chuva de Lanças Escarlates"
                },
                BossFormSpec{
                    "Monarca Carmesim",
                    4400.0f,
                    1.85f,
                    2.20f,
                    36.0f,
                    {0.42f, 0.05f, 0.10f},
                    {1.00f, 0.14f, 0.22f},
                    "Eclipse do Sangue Ancestral"
                }
            }}
        },
        // 8) Fase 151 — Lúcifer (2 Formas)
        BossSpec{
            BossId::Lucifer,
            151u,
            StageId::UnderworldCore,
            BiomeId::ThroneAbyss,
            "Lúcifer",
            "Soberano do Eclipse Final",
            2u,
            {{
                BossFormSpec{
                    "Estrela da Manhã Caída",
                    4200.0f,
                    1.64f,
                    2.00f,
                    34.0f,
                    {0.26f, 0.16f, 0.28f},
                    {1.00f, 0.78f, 0.28f},
                    "Alvorada Profana"
                },
                BossFormSpec{
                    "Soberano do Abismo",
                    5600.0f,
                    1.96f,
                    2.45f,
                    42.0f,
                    {0.12f, 0.03f, 0.08f},
                    {1.00f, 0.16f, 0.28f},
                    "Juízo do Abismo Eterno"
                }
            }}
        }
    };
    return kBosses;
}

const BossSpec* find_boss(BossId id) noexcept {
    if (id == BossId::None) {
        return nullptr;
    }
    const auto& bosses = all_bosses();
    for (const BossSpec& boss : bosses) {
        if (boss.id == id) {
            return &boss;
        }
    }
    return nullptr;
}

const BossSpec* boss_for_phase(std::uint32_t phase_number) noexcept {
    const BossId id = boss_id_for_phase(phase_number);
    return find_boss(id);
}

std::string_view stage_name(StageId stage) noexcept {
    switch (stage) {
        case StageId::ForestAndSwamp:
            return "Estágio 1 — Floresta e Pântano";
        case StageId::MirageAndDesert:
            return "Estágio 2 — Miragem e Deserto";
        case StageId::DesertCastle:
            return "Estágio 3 — Castelo no Deserto";
        case StageId::Underworld:
            return "Estágio 4 — Submundo";
        case StageId::UnderworldCore:
            return "Estágio 5 — Núcleo do Submundo";
    }
    return "Desconhecido";
}

std::string_view biome_name(BiomeId biome) noexcept {
    return biome_profile(biome).name;
}

std::string_view phase_kind_name(PhaseKind kind) noexcept {
    switch (kind) {
        case PhaseKind::LinearTraversal:
            return "Travessia Linear";
        case PhaseKind::MetroidvaniaSecret:
            return "Exploração Secreta";
        case PhaseKind::WaveArena:
            return "Arena de Ondas";
        case PhaseKind::RelicSanctum:
            return "Santuário de Relíquia";
        case PhaseKind::BossSanctum:
            return "Santuário de Chefão";
    }
    return "Desconhecido";
}

} // namespace umbra::descent
