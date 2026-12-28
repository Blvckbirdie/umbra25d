#include "blood_song/CanonicalData.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace blood_song {

namespace {

[[nodiscard]] std::string read_text_file(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return {};
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

bool read_json_float(const std::string& obj, const char* key, float& out) {
    const std::string needle = std::string("\"") + key + "\"";
    const auto pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    const auto colon = obj.find(':', pos + needle.size());
    if (colon == std::string::npos) return false;
    const char* start = obj.c_str() + colon + 1u;
    char* end = nullptr;
    const float v = std::strtof(start, &end);
    if (end == start) return false;
    out = v;
    return true;
}

} // namespace

CanonicalCatalog CanonicalCatalog::load_from_data_dir(const std::string& data_dir) {
    CanonicalCatalog c{};

    // 1. Alaric von Kreiger (canonical defaults from Symphony-of-Blood/dados/herois.csv)
    c.alaric = HeroSpec{};
    if (const std::string hj = read_text_file(data_dir + "/herois.json"); !hj.empty()) {
        read_json_float(hj, "hp_max", c.alaric.hp_max);
        read_json_float(hj, "aura_max", c.alaric.aura_max);
        read_json_float(hj, "aura_por_golpe_basico", c.alaric.aura_on_basic_hit);
        read_json_float(hj, "aura_por_golpe_direcional", c.alaric.aura_on_dir_hit);
        read_json_float(hj, "aura_ao_receber_dano", c.alaric.aura_on_hurt);
        read_json_float(hj, "janela_combo_s", c.alaric.combo_window_s);
        read_json_float(hj, "velocidade_corrida_ms", c.alaric.run_speed_ms);
        read_json_float(hj, "altura_pulo_m", c.alaric.jump_height_m);
        read_json_float(hj, "tempo_apice_pulo_s", c.alaric.jump_apex_s);
        read_json_float(hj, "esquiva_distancia_m", c.alaric.dodge_distance_m);
        read_json_float(hj, "esquiva_duracao_s", c.alaric.dodge_duration_s);
        read_json_float(hj, "esquiva_invulneravel_s", c.alaric.dodge_invuln_s);
        read_json_float(hj, "esquiva_cooldown_s", c.alaric.dodge_cooldown_s);
        read_json_float(hj, "pocao_cura_menor_hp", c.alaric.potion_minor_hp);
        read_json_float(hj, "pocao_cura_menor_pct", c.alaric.potion_minor_pct);
        read_json_float(hj, "pocao_cura_maior_pct", c.alaric.potion_major_pct);
    }
    c.all_heroes[0] = c.alaric;

    HeroSpec roderick = c.alaric;
    roderick.kind = HeroKind::Roderick; roderick.id = "roderick";
    roderick.display_name = "Roderick Arthurion"; roderick.aura_color = "azul";
    roderick.hp_max = 115.0f; roderick.run_speed_ms = 5.0f; roderick.aura_rgba = {0.22f, 0.56f, 0.96f, 1.0f};
    c.all_heroes[1] = roderick;

    HeroSpec borin = c.alaric;
    borin.kind = HeroKind::Borin; borin.id = "borin";
    borin.display_name = "Borin Stonefist"; borin.aura_color = "amarela";
    borin.hp_max = 135.0f; borin.run_speed_ms = 4.6f; borin.aura_rgba = {0.96f, 0.78f, 0.22f, 1.0f};
    c.all_heroes[2] = borin;

    HeroSpec morgana = c.alaric;
    morgana.kind = HeroKind::Morgana; morgana.id = "morgana";
    morgana.display_name = "Morgana Salem"; morgana.aura_color = "roxa";
    morgana.no_hat = true; // Strictly NO hat per user/canon rule
    morgana.hp_max = 90.0f; morgana.run_speed_ms = 5.4f; morgana.aura_rgba = {0.68f, 0.28f, 0.96f, 1.0f};
    c.all_heroes[3] = morgana;

    HeroSpec calenor = c.alaric;
    calenor.kind = HeroKind::Calenor; calenor.id = "calenor";
    calenor.display_name = "Calenor Silvanthir"; calenor.aura_color = "verde";
    calenor.hp_max = 95.0f; calenor.run_speed_ms = 5.8f; calenor.aura_rgba = {0.22f, 0.86f, 0.42f, 1.0f};
    c.all_heroes[4] = calenor;

    // 2. Alaric 10 canonical attacks (ataques.json)
    c.alaric_attacks = {{
        {AttackKind::Neutro1,                "alaric_neutro_1",                "Neutro 1",             8.0f,  0.0f,   0.0f, 0.32f, 0.035f, 2.2f, 1u},
        {AttackKind::Neutro2,                "alaric_neutro_2",                "Neutro 2",             8.0f,  0.0f,   0.0f, 0.32f, 0.035f, 2.3f, 1u},
        {AttackKind::Neutro3,                "alaric_neutro_3",                "Neutro 3",            12.0f,  0.0f,   0.0f, 0.45f, 0.060f, 2.6f, 1u},
        {AttackKind::FrenteInvestida,        "alaric_frente_investida",        "Investida",           12.0f,  0.0f,   0.0f, 0.45f, 0.060f, 3.4f, 2u},
        {AttackKind::CimaLancador,           "alaric_cima_lancador",           "Lançador",            10.0f,  0.0f,   0.0f, 0.50f, 0.060f, 2.3f, 3u},
        {AttackKind::BaixoEsmagamento,       "alaric_baixo_esmagamento",       "Esmagamento",         18.0f,  0.0f,   0.0f, 0.65f, 0.090f, 2.8f, 4u},
        {AttackKind::Slot1CorteGiratorio,    "alaric_slot_1_corte_giratorio",  "Corte Giratório",     16.0f,  6.0f,   0.0f, 0.60f, 0.090f, 3.2f, 5u},
        {AttackKind::Slot2InvestidaAprimorada,"alaric_slot_2_investida_aprimorada","Investida Carmesim",20.0f, 8.0f,  0.0f, 0.55f, 0.090f, 4.4f, 6u},
        {AttackKind::Slot3ProjetilVermelho,  "alaric_slot_3_projetil_vermelho","Projétil Vermelho",  22.0f, 10.0f,  15.0f, 0.55f, 0.060f, 7.2f, 7u},
        {AttackKind::Slot4Ultimate,          "alaric_slot_4_ultimate",         "Cântico de Sangue",   60.0f,  0.0f, 100.0f, 1.60f, 0.140f, 8.5f, 8u},
    }};

    // 3. Stage-1 7 canonical enemies (inimigos.json)
    c.stage1_enemies = {
        {"galho_vivo",              "Galho-Vivo",              EnemyArchetype::Melee,   32.0f, 3.4f, 1.4f, 4.0f, 1u, 1u},
        {"sapo_gigante_venenoso",   "Sapo-Gigante Venenoso",   EnemyArchetype::Ranged,  24.0f, 2.0f, 2.2f, 4.0f, 2u, 1u},
        {"nevoa_espectral",         "Névoa-Espectral",         EnemyArchetype::Fast,    28.0f, 7.0f, 2.6f, 5.0f, 3u, 1u},
        {"raiz_subterranea",        "Raiz-Subterrânea",        EnemyArchetype::Grabber, 20.0f, 1.0f, 2.0f, 4.0f, 4u, 1u},
        {"inseto_carne",            "Inseto-Carne",            EnemyArchetype::Swarm,   40.0f, 1.8f, 3.5f, 6.0f, 5u, 1u},
        {"espirito_da_arvore_morta","Espírito da Árvore Morta",EnemyArchetype::Support, 56.0f, 2.2f, 4.0f, 8.0f, 6u, 1u},
        {"cascudo_apodrecido",      "Cascudo Apodrecido",      EnemyArchetype::Tank,   110.0f, 1.6f, 2.8f, 8.0f, 7u, 2u},
    };

    // 4. All 16 canonical bosses (never 8!)
    c.all_bosses = {{
        { 10u, "guardiao_da_floresta",       "Guardião da Floresta",       850.0f, 0.65f, 0.35f, "galho_vivo", 2u, 4u, 1.8f, true},
        { 20u, "corpo_apodrecido_do_pantano","Corpo Apodrecido do Pântano",0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 30u, "senhor_da_floresta",         "Senhor da Floresta",         0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 40u, "demonio_da_miragem",         "Demônio da Miragem",         0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 50u, "serpente_do_deserto",        "Serpente do Deserto",        0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 60u, "sultao_das_areias",          "Sultão das Areias",          0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 70u, "gargula_suprema",            "Gárgula Suprema",            0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 80u, "cavaleiro_amaldicoado",      "Cavaleiro Amaldiçoado",      0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        { 90u, "senhor_do_castelo",          "Senhor do Castelo",          0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {100u, "guardiao_da_lava",           "Guardião da Lava",           0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {110u, "demonio_do_abismo",          "Demônio do Abismo",          0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {120u, "senhor_do_submundo",         "Senhor do Submundo",         0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {130u, "anjo_caido",                 "Anjo Caído",                 0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {140u, "besta_primordial",           "Besta Primordial",           0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {150u, "dracula",                    "Drácula",                    0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
        {151u, "lucifer",                    "Lúcifer",                    0.0f,   0.65f, 0.35f, "", 0u, 0u, 0.0f, false},
    }};
    if (const std::string cj = read_text_file(data_dir + "/chefoes.json"); !cj.empty()) {
        read_json_float(cj, "hp_max", c.all_bosses[0].hp_max);
        read_json_float(cj, "janela_pos_invocacao_s", c.all_bosses[0].post_summon_window_s);
    }

    // 5. Vertical Slice Stages 1–10 (canonical teaching order & enemies from fases.json)
    c.slice_stages = {
        { 1u, "fase_001", "O Primeiro Corte",         "neutro", "galho_vivo",               3u, "", {
            {"clareira_tutorial", "galho_vivo", 1u, 1u, 24.0f},
            {"arena_das_raizes",  "galho_vivo", 2u, 2u, 0.0f},
            {"arena_das_raizes",  "galho_vivo", 3u, 3u, 0.0f},
        }},
        { 2u, "fase_002", "Veneno sobre o Brejo",     "frente", "sapo_gigante_venenoso",    4u, "", {
            {"margem_oposta",   "sapo_gigante_venenoso", 1u, 1u, 0.0f},
            {"passarelas",      "sapo_gigante_venenoso", 2u, 2u, 0.0f},
            {"arena_da_margem", "galho_vivo",            3u, 2u, 0.0f},
            {"arena_da_margem", "sapo_gigante_venenoso", 3u, 1u, 0.0f},
        }},
        { 3u, "fase_003", "A Névoa entre as Árvores", "cima",   "nevoa_espectral",          4u, "", {
            {"base_da_arvore", "galho_vivo",            1u, 1u, 0.0f},
            {"subida",         "sapo_gigante_venenoso", 2u, 1u, 0.0f},
            {"galho_largo",    "nevoa_espectral",       3u, 1u, 0.0f},
            {"copa",           "nevoa_espectral",       4u, 2u, 0.0f},
        }},
        { 4u, "fase_004", "Raízes da Penumbra",       "baixo",  "raiz_subterranea",         4u, "", {
            {"trilha_escura",  "raiz_subterranea", 1u, 2u, 0.0f},
            {"vale_dos_nos",   "galho_vivo",       2u, 2u, 0.0f},
            {"vale_dos_nos",   "raiz_subterranea", 2u, 1u, 0.0f},
        }},
        { 5u, "fase_005", "Enxame do Tronco",         "slot_1", "inseto_carne",             4u, "", {
            {"tronco_oco",     "inseto_carne",     1u, 2u, 0.0f},
            {"clareira_morta", "galho_vivo",       2u, 2u, 0.0f},
            {"clareira_morta", "inseto_carne",     3u, 2u, 0.0f},
        }},
        { 6u, "fase_006", "Sussurro das Cascas",      "slot_2", "espirito_da_arvore_morta", 4u, "", {
            {"altar_seco",     "espirito_da_arvore_morta", 1u, 1u, 0.0f},
            {"bosque_morto",   "galho_vivo",               2u, 2u, 0.0f},
            {"bosque_morto",   "espirito_da_arvore_morta", 2u, 1u, 0.0f},
        }},
        { 7u, "fase_007", "Casca Impenetrável",       "slot_3", "cascudo_apodrecido",       4u, "", {
            {"clareira_pesada","cascudo_apodrecido", 1u, 1u, 0.0f},
            {"senda_lamacenta","galho_vivo",         2u, 2u, 0.0f},
            {"senda_lamacenta","cascudo_apodrecido", 3u, 1u, 0.0f},
        }},
        { 8u, "fase_008", "O Despertar da Aura",      "slot_4", "",                         5u, "", {
            {"nave_das_raizes","galho_vivo",               1u, 2u, 0.0f},
            {"nave_das_raizes","sapo_gigante_venenoso",    1u, 1u, 0.0f},
            {"coro_partido",   "cascudo_apodrecido",       2u, 1u, 0.0f},
            {"coro_partido",   "espirito_da_arvore_morta", 2u, 1u, 0.0f},
        }},
        { 9u, "fase_009", "Limiar do Guardião",       "",       "",                         5u, "", {
            {"ponte_de_pedra", "nevoa_espectral",          1u, 2u, 0.0f},
            {"ponte_de_pedra", "raiz_subterranea",         1u, 1u, 0.0f},
            {"portao_antigo",  "cascudo_apodrecido",       2u, 1u, 0.0f},
            {"portao_antigo",  "inseto_carne",             2u, 2u, 0.0f},
        }},
        {10u, "fase_010", "Guardião da Floresta",     "",       "",                         3u, "guardiao_da_floresta", {}},
    };

    return c;
}

const EnemySpec* CanonicalCatalog::find_enemy(const std::string& id) const noexcept {
    for (const auto& e : stage1_enemies) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

const AttackSpec& CanonicalCatalog::attack(AttackKind kind) const noexcept {
    const auto idx = static_cast<std::size_t>(kind);
    return alaric_attacks[std::min(idx, alaric_attacks.size() - 1u)];
}

const StageSpec& CanonicalCatalog::stage(std::uint32_t number) const noexcept {
    const auto idx = (number >= 1u && number <= slice_stages.size()) ? (number - 1u) : 0u;
    return slice_stages[idx];
}

float CanonicalCatalog::aura_weakness_multiplier(
    std::uint8_t attacker_hero_id,
    std::uint8_t defender_hero_id) noexcept {
    if (attacker_hero_id >= 5u || defender_hero_id >= 5u || attacker_hero_id == defender_hero_id) {
        return 1.0f;
    }
    // Cyclic elemental advantage (Alaric -> Calenor -> Borin -> Roderick -> Morgana -> Alaric)
    static constexpr std::array<std::array<float, 5>, 5> kMatrix{{
        {{1.0f, 0.85f, 1.0f,  1.0f,  1.25f}}, // Alaric (vermelha)
        {{1.25f, 1.0f, 0.85f, 1.0f,  1.0f}},  // Roderick (azul)
        {{1.0f, 1.25f, 1.0f,  0.85f, 1.0f}},  // Borin (amarela)
        {{0.85f, 1.0f, 1.25f, 1.0f,  1.0f}},  // Morgana (roxa)
        {{1.0f, 1.0f,  1.0f,  1.25f, 0.85f}}, // Calenor (verde)
    }};
    return kMatrix[attacker_hero_id][defender_hero_id];
}

} // namespace blood_song
