#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::ui {

// =============================================================================
// Prompt 3.2 — Versioned Structural Data Schemas ([A DETALHAR] — Test Only)
// None of the example prices, names, or placeholder stats here affect combat,
// hits x HP curves, or economy. They provide the approved UI/data socket.
// =============================================================================

inline constexpr std::uint32_t kMetaSchemaVersion = 1u;

enum class HeroId : std::uint8_t {
    Alaric = 0u,
    Roderick = 1u,
    Morgana = 2u,
    Calenor = 3u,
    Borin = 4u
};

struct HeroRosterEntry {
    HeroId id = HeroId::Alaric;
    std::string_view name_key{};
    std::string_view title_key{};
    std::string_view weapon_key{};
    math::Vec4 aura_color{0.90f, 0.18f, 0.24f, 1.0f};
    bool unlocked_default = true;
    // Example proposal values marked [A DETALHAR] (never applied to combat)
    std::uint32_t preview_power_example = 0u;
    std::uint32_t preview_atk_pct = 0u;
    std::uint32_t preview_def_pct = 0u;
    std::uint32_t preview_spd_pct = 0u;
};

[[nodiscard]] const std::array<HeroRosterEntry, 5>& hero_roster_entries() noexcept;
[[nodiscard]] math::Vec4 hero_aura_color(HeroId id) noexcept;

// -----------------------------------------------------------------------------
// 1. Profile Portrait Choice (persisted in Save v3, no arbitrary upload)
// -----------------------------------------------------------------------------
struct ProfilePortraitOption {
    std::uint8_t id = 0u;
    HeroId hero_id = HeroId::Alaric;
    std::string_view label_key{};
};

[[nodiscard]] const std::array<ProfilePortraitOption, 5>& profile_portrait_catalog() noexcept;

// -----------------------------------------------------------------------------
// 2. 6-Piece Equipment Schema (versioned, zero combat effect)
// -----------------------------------------------------------------------------
enum class EquipSlot : std::uint8_t {
    Helmet = 0u,
    Chest = 1u,
    Boots = 2u,
    Ring = 3u,
    Necklace = 4u,
    Weapon = 5u
};

enum class ItemRarity : std::uint8_t {
    Common = 0u,
    Uncommon = 1u,
    Rare = 2u,
    Epic = 3u,
    Relic = 4u
};

struct EquipmentItem {
    std::uint32_t schema_version = kMetaSchemaVersion;
    std::string id{};
    std::string name_key{};
    EquipSlot slot = EquipSlot::Weapon;
    ItemRarity rarity = ItemRarity::Common;
    std::uint32_t upgrade_level = 0u;
    std::uint32_t raw_material_cost_example = 0u; // [A DETALHAR]
    bool is_placeholder = true;

    [[nodiscard]] std::expected<void, std::string> validate() const;
};

struct Loadout6 {
    std::array<std::string, 6> equipped_item_ids{}; // indexed by EquipSlot

    void equip(const EquipmentItem& item) noexcept {
        equipped_item_ids[static_cast<std::size_t>(item.slot)] = item.id;
    }
    void unequip(EquipSlot slot) noexcept {
        equipped_item_ids[static_cast<std::size_t>(slot)].clear();
    }
    [[nodiscard]] std::string_view equipped_id(EquipSlot slot) const noexcept {
        return equipped_item_ids[static_cast<std::size_t>(slot)];
    }
};

// -----------------------------------------------------------------------------
// 3. Three-Currency Wallet & Mystic Shop Schema ([A DETALHAR], no P2W)
// -----------------------------------------------------------------------------
enum class ShopItemState : std::uint8_t {
    Buyable = 0u,
    NoFunds = 1u,
    Locked = 2u
};

struct WalletState {
    std::uint32_t schema_version = kMetaSchemaVersion;
    std::uint64_t gold_example = 0u;
    std::uint64_t raw_material_example = 0u;
    std::uint64_t mystic_currency_example = 0u;
    bool is_test_data = true;

    [[nodiscard]] std::expected<void, std::string> validate() const;
};

struct MysticArtifactEntry {
    std::string id{};
    std::string name_key{};
    std::uint64_t price_mystic_example = 0u; // [A DETALHAR]
    ShopItemState state = ShopItemState::Buyable;
    bool is_placeholder = true;
};

// -----------------------------------------------------------------------------
// 4. PvP Arena Presentation Entry (structure only, zero network/matching)
// -----------------------------------------------------------------------------
struct PvpOpponentEntry {
    std::string rank_label{};
    std::string name_key{};
    HeroId hero = HeroId::Roderick;
    std::uint32_t level_example = 1u;
    std::uint32_t power_example = 0u;
    bool is_test_data = true;
};

// -----------------------------------------------------------------------------
// 5. Runes / Orbit Three-Focus Tree Schema (local persistable selection)
// -----------------------------------------------------------------------------
enum class RuneFocus : std::uint8_t {
    Attack = 0u,   // PvP dmg / Boss dmg / Basic attack
    Defense = 1u,  // Defense / Resistance / Mitigation
    Drop = 2u      // Item drop rate / Luck
};

struct RuneNode {
    std::string id{};
    RuneFocus focus = RuneFocus::Attack;
    std::string_view label_key{};
    float norm_x = 0.5f; // [0..1] inside orbit panel
    float norm_y = 0.5f;
    bool is_core = false;
};

struct RuneTreeState {
    std::uint32_t schema_version = kMetaSchemaVersion;
    RuneFocus active_focus = RuneFocus::Attack;
    bool full_focus_committed = false;
    std::string selected_node_id{};
    std::vector<RuneNode> nodes{};

    [[nodiscard]] static RuneTreeState make_default();
    [[nodiscard]] std::expected<void, std::string> validate() const;
    void select_focus(RuneFocus focus, bool commit_full = false) noexcept {
        active_focus = focus;
        full_focus_committed = commit_full;
    }
    void select_node(std::string_view node_id) {
        for (const RuneNode& n : nodes) {
            if (n.id == node_id) {
                selected_node_id = n.id;
                active_focus = n.focus;
                break;
            }
        }
    }
};

// -----------------------------------------------------------------------------
// 6. Continuous 3-4 Room Stage Graph & Seamless Traversal Proof State
// -----------------------------------------------------------------------------
struct RoomNode {
    std::uint32_t id = 0u;
    std::string name_key{};
    bool is_boss_room = false;
    float threshold_x_right = 18.0f;
};

struct StageRoomGraph {
    std::uint32_t schema_version = kMetaSchemaVersion;
    std::string stage_id{};
    std::vector<RoomNode> rooms{}; // expected 3..4 continuous rooms

    [[nodiscard]] static StageRoomGraph make_sample_4room();
    [[nodiscard]] std::expected<void, std::string> validate() const;
};

struct RoomTraversalState {
    std::size_t active_room_idx = 0u;
    bool room_cleared = false;
    bool go_indicator_visible = false;
    bool boss_cinematic_active = false;
    bool hud_visible = true;
    float stage_elapsed_sec = 0.0f;
    float player_x = 0.0f;
    float player_vx = 0.0f;
    float player_vy = 0.0f;
    std::uint32_t loading_screens_triggered = 0u; // MUST stay 0 on seamless crossing
    std::uint32_t fade_transitions_triggered = 0u; // MUST stay 0 on seamless crossing

    void mark_room_cleared(const StageRoomGraph& graph) noexcept {
        if (active_room_idx + 1u < graph.rooms.size()) {
            room_cleared = true;
            go_indicator_visible = true;
        }
    }

    /// Seamless crossing across threshold: preserves HUD (unless boss cinematic),
    /// timer, and player momentum (vx, vy), clears GO indicator, zero loading/fade.
    [[nodiscard]] bool try_cross_threshold(const StageRoomGraph& graph) noexcept;
};

// -----------------------------------------------------------------------------
// Stage Title Banner (appears centered at stage start, auto-fades out, zero lock)
// -----------------------------------------------------------------------------
struct StageBannerState {
    std::string stage_key = "fase.titulo_1";
    float hold_sec = 1.6f;
    float fade_sec = 0.9f;
    float elapsed_sec = 0.0f;
    bool blocks_input = false; // MUST always remain false

    void reset(std::string_view key = "fase.titulo_1") noexcept {
        stage_key.assign(key);
        elapsed_sec = 0.0f;
        blocks_input = false;
    }
    void tick(float dt_sec) noexcept {
        if (dt_sec > 0.0f) {
            elapsed_sec += dt_sec;
        }
    }
    [[nodiscard]] float alpha() const noexcept {
        if (elapsed_sec < hold_sec) {
            return 1.0f;
        }
        const float t = (elapsed_sec - hold_sec) / std::max(fade_sec, 0.001f);
        if (t >= 1.0f) {
            return 0.0f;
        }
        return 1.0f - t;
    }
    [[nodiscard]] bool visible() const noexcept { return alpha() > 0.01f; }
};

} // namespace umbra::ui
