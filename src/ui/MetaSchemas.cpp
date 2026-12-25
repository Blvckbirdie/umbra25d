#include "umbra/ui/MetaSchemas.hpp"

#include <algorithm>
#include <unordered_set>

namespace umbra::ui {

namespace {

constexpr std::array<HeroRosterEntry, 5> kHeroRoster = {{
    {
        HeroId::Alaric,
        "heroi.alaric.nome",
        "heroi.alaric.titulo",
        "heroi.alaric.arma",
        {0.90f, 0.18f, 0.24f, 1.0f}, // crimson
        true,
        1250u, 85u, 60u, 78u
    },
    {
        HeroId::Roderick,
        "heroi.roderick.nome",
        "heroi.roderick.titulo",
        "heroi.roderick.arma",
        {0.18f, 0.49f, 0.90f, 1.0f}, // cobalt blue
        false,
        1180u, 90u, 72u, 66u
    },
    {
        HeroId::Morgana,
        "heroi.morgana.nome",
        "heroi.morgana.titulo",
        "heroi.morgana.arma",
        {0.55f, 0.18f, 0.90f, 1.0f}, // deep violet
        false,
        1200u, 88u, 52u, 84u
    },
    {
        HeroId::Calenor,
        "heroi.calenor.nome",
        "heroi.calenor.titulo",
        "heroi.calenor.arma",
        {0.18f, 0.90f, 0.48f, 1.0f}, // forest emerald
        false,
        1140u, 76u, 56u, 94u
    },
    {
        HeroId::Borin,
        "heroi.borin.nome",
        "heroi.borin.titulo",
        "heroi.borin.arma",
        {0.90f, 0.72f, 0.18f, 1.0f}, // forge amber
        false,
        1220u, 82u, 95u, 48u
    }
}};

constexpr std::array<ProfilePortraitOption, 5> kProfileCatalog = {{
    {0u, HeroId::Alaric, "heroi.alaric.nome"},
    {1u, HeroId::Roderick, "heroi.roderick.nome"},
    {2u, HeroId::Morgana, "heroi.morgana.nome"},
    {3u, HeroId::Calenor, "heroi.calenor.nome"},
    {4u, HeroId::Borin, "heroi.borin.nome"}
}};

} // namespace

const std::array<HeroRosterEntry, 5>& hero_roster_entries() noexcept {
    return kHeroRoster;
}

math::Vec4 hero_aura_color(HeroId id) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx < kHeroRoster.size()) {
        return kHeroRoster[idx].aura_color;
    }
    return kHeroRoster[0].aura_color;
}

const std::array<ProfilePortraitOption, 5>& profile_portrait_catalog() noexcept {
    return kProfileCatalog;
}

std::expected<void, std::string> EquipmentItem::validate() const {
    if (schema_version != kMetaSchemaVersion) {
        return std::unexpected("ERR_EQUIP_SCHEMA_VERSION");
    }
    if (id.empty()) {
        return std::unexpected("ERR_EQUIP_EMPTY_ID");
    }
    if (name_key.empty()) {
        return std::unexpected("ERR_EQUIP_EMPTY_NAME_KEY");
    }
    if (static_cast<std::uint8_t>(slot) > static_cast<std::uint8_t>(EquipSlot::Weapon)) {
        return std::unexpected("ERR_EQUIP_INVALID_SLOT");
    }
    if (static_cast<std::uint8_t>(rarity) > static_cast<std::uint8_t>(ItemRarity::Relic)) {
        return std::unexpected("ERR_EQUIP_INVALID_RARITY");
    }
    return {};
}

std::expected<void, std::string> WalletState::validate() const {
    if (schema_version != kMetaSchemaVersion) {
        return std::unexpected("ERR_WALLET_SCHEMA_VERSION");
    }
    return {};
}

RuneTreeState RuneTreeState::make_default() {
    RuneTreeState tree{};
    tree.schema_version = kMetaSchemaVersion;
    tree.active_focus = RuneFocus::Attack;
    tree.full_focus_committed = false;
    tree.selected_node_id = "atk_boss";
    tree.nodes = {
        {"atk_core",  RuneFocus::Attack,  "runa.foco.ataque",    0.26f, 0.28f, true},
        {"atk_pvp",   RuneFocus::Attack,  "runa.atk.pvp",        0.14f, 0.44f, false},
        {"atk_boss",  RuneFocus::Attack,  "runa.atk.chefe",      0.26f, 0.56f, false},
        {"atk_basic", RuneFocus::Attack,  "runa.atk.basico",     0.14f, 0.70f, false},

        {"def_core",  RuneFocus::Defense, "runa.foco.defesa",    0.50f, 0.28f, true},
        {"def_res",   RuneFocus::Defense, "runa.def.resistencia",0.44f, 0.52f, false},
        {"def_alt",   RuneFocus::Defense, "runa.def.outra",      0.56f, 0.68f, false},

        {"drp_core",  RuneFocus::Drop,    "runa.foco.drop",      0.74f, 0.28f, true},
        {"drp_rate",  RuneFocus::Drop,    "runa.drop.taxa",      0.68f, 0.52f, false},
        {"drp_luck",  RuneFocus::Drop,    "runa.drop.sorte",     0.80f, 0.68f, false}
    };
    return tree;
}

std::expected<void, std::string> RuneTreeState::validate() const {
    if (schema_version != kMetaSchemaVersion) {
        return std::unexpected("ERR_RUNE_SCHEMA_VERSION");
    }
    if (nodes.empty()) {
        return std::unexpected("ERR_RUNE_EMPTY_NODES");
    }
    std::unordered_set<std::string> seen;
    bool has_atk = false;
    bool has_def = false;
    bool has_drop = false;
    for (const RuneNode& n : nodes) {
        if (n.id.empty() || !seen.insert(n.id).second) {
            return std::unexpected("ERR_RUNE_INVALID_OR_DUPLICATE_ID");
        }
        if (n.focus == RuneFocus::Attack) has_atk = true;
        if (n.focus == RuneFocus::Defense) has_def = true;
        if (n.focus == RuneFocus::Drop) has_drop = true;
    }
    if (!has_atk || !has_def || !has_drop) {
        return std::unexpected("ERR_RUNE_MISSING_FOCUS");
    }
    return {};
}

StageRoomGraph StageRoomGraph::make_sample_4room() {
    StageRoomGraph g{};
    g.schema_version = kMetaSchemaVersion;
    g.stage_id = "stage_test_01";
    g.rooms = {
        {0u, "sala.01", false, 18.0f},
        {1u, "sala.02", false, 36.0f},
        {2u, "sala.03", false, 54.0f},
        {3u, "sala.chefe", true, 72.0f}
    };
    return g;
}

std::expected<void, std::string> StageRoomGraph::validate() const {
    if (schema_version != kMetaSchemaVersion) {
        return std::unexpected("ERR_STAGE_SCHEMA_VERSION");
    }
    if (rooms.size() < 3u || rooms.size() > 4u) {
        return std::unexpected("ERR_STAGE_ROOM_COUNT");
    }
    std::uint32_t boss_count = 0u;
    float prev_x = -1e9f;
    std::unordered_set<std::uint32_t> ids;
    for (const RoomNode& r : rooms) {
        if (!ids.insert(r.id).second) {
            return std::unexpected("ERR_STAGE_DUPLICATE_ROOM_ID");
        }
        if (r.threshold_x_right <= prev_x) {
            return std::unexpected("ERR_STAGE_NON_MONOTONIC_THRESHOLD");
        }
        prev_x = r.threshold_x_right;
        if (r.is_boss_room) {
            boss_count += 1u;
        }
    }
    if (boss_count > 1u) {
        return std::unexpected("ERR_STAGE_MULTIPLE_BOSS_ROOMS");
    }
    return {};
}

bool RoomTraversalState::try_cross_threshold(const StageRoomGraph& graph) noexcept {
    if (!room_cleared || active_room_idx + 1u >= graph.rooms.size()) {
        return false;
    }
    const RoomNode& cur = graph.rooms[active_room_idx];
    if (player_x < cur.threshold_x_right) {
        return false;
    }

    // Seamless transition: zero loading screens, zero fades, momentum & timer preserved!
    active_room_idx += 1u;
    room_cleared = false;
    go_indicator_visible = false;
    // loading_screens_triggered & fade_transitions_triggered intentionally untouched (0)
    // stage_elapsed_sec, player_vx, player_vy intentionally untouched!

    if (graph.rooms[active_room_idx].is_boss_room) {
        boss_cinematic_active = true;
        hud_visible = false; // HUD hides during boss intro cinematic
    } else {
        boss_cinematic_active = false;
        hud_visible = true;
    }
    return true;
}

} // namespace umbra::ui
