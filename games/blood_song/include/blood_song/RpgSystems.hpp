#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace blood_song {

enum class EquipSlot : std::uint8_t {
    Weapon = 0u,
    Armor = 1u,
    Helm = 2u,
    Boots = 3u,
    Ring = 4u,
    Amulet = 5u,
    Count = 6u
};

enum class RuneFocus : std::uint8_t {
    Attack = 0u,
    Defense = 1u,
    Drop = 2u,
    Count = 3u
};

struct EquipItem {
    std::string id{};
    std::string name{};
    EquipSlot slot = EquipSlot::Weapon;
    std::uint8_t level = 0u;
    float base_attack_bonus = 0.0f;
    float base_defense_bonus = 0.0f;
    float base_hp_bonus = 0.0f;
    bool equipped = false;
};

struct RpgStatTotals {
    float attack_bonus = 0.0f;
    float defense_bonus = 0.0f;
    float hp_bonus = 0.0f;
    float attack_mult = 1.0f;
    float defense_mult = 1.0f;
    float drop_mult = 1.0f;
};

/// Real RPG progression system (Stage 9):
///  - 6 equipment slots with upgrade progression capped at +10
///  - 3-focus runes (Attack / Defense / Drop) applying real multipliers
///  - In-game gold economy & shop (strict anti-P2W invariant: zero real-money/premium currency)
class RpgLoadout {
public:
    static constexpr std::uint8_t kMaxEquipLevel = 10u;
    static constexpr std::uint64_t kMaxGold = 9'999'999u;
    static constexpr bool kAntiP2WZeroPremiumCurrency = true;

    [[nodiscard]] bool equip(const EquipItem& item);
    [[nodiscard]] bool unequip(EquipSlot slot) noexcept;
    [[nodiscard]] bool upgrade_slot(EquipSlot slot) noexcept;
    [[nodiscard]] bool set_rune_focus(std::uint8_t focus_index, std::uint8_t rank = 1u) noexcept;

    void add_gold(std::uint64_t amount) noexcept;
    [[nodiscard]] bool spend_gold(std::uint64_t cost) noexcept;
    [[nodiscard]] std::uint64_t upgrade_cost(EquipSlot slot) const noexcept;
    [[nodiscard]] bool buy_and_equip(const EquipItem& item, std::uint64_t cost);

    [[nodiscard]] RpgStatTotals compute_totals() const noexcept;
    [[nodiscard]] const EquipItem& slot_item(EquipSlot slot) const noexcept { return slots_[static_cast<std::size_t>(slot)]; }
    [[nodiscard]] std::uint64_t gold() const noexcept { return gold_; }
    [[nodiscard]] RuneFocus active_rune_focus() const noexcept { return rune_focus_; }
    [[nodiscard]] std::uint8_t rune_rank() const noexcept { return rune_rank_; }

    /// Serializes loadout/gold/runes to compact save fields.
    [[nodiscard]] std::string serialize_kv() const;
    void deserialize_kv(const std::string& text) noexcept;

private:
    std::array<EquipItem, static_cast<std::size_t>(EquipSlot::Count)> slots_{};
    RuneFocus rune_focus_ = RuneFocus::Attack;
    std::uint8_t rune_rank_ = 1u;
    std::uint64_t gold_ = 0u;
};

} // namespace blood_song
