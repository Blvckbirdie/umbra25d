#include "blood_song/RpgSystems.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace blood_song {

bool RpgLoadout::equip(const EquipItem& item) {
    const auto idx = static_cast<std::size_t>(item.slot);
    if (idx >= slots_.size()) return false;
    EquipItem copy = item;
    copy.level = std::min(copy.level, kMaxEquipLevel);
    copy.equipped = true;
    slots_[idx] = std::move(copy);
    return true;
}

bool RpgLoadout::unequip(EquipSlot slot) noexcept {
    const auto idx = static_cast<std::size_t>(slot);
    if (idx >= slots_.size() || !slots_[idx].equipped) return false;
    slots_[idx] = EquipItem{};
    slots_[idx].slot = slot;
    return true;
}

std::uint64_t RpgLoadout::upgrade_cost(EquipSlot slot) const noexcept {
    const auto idx = static_cast<std::size_t>(slot);
    if (idx >= slots_.size() || !slots_[idx].equipped) return 0u;
    if (slots_[idx].level >= kMaxEquipLevel) return 0u;
    return 100u + static_cast<std::uint64_t>(slots_[idx].level) * 75u;
}

bool RpgLoadout::upgrade_slot(EquipSlot slot) noexcept {
    const auto idx = static_cast<std::size_t>(slot);
    if (idx >= slots_.size() || !slots_[idx].equipped) return false;
    if (slots_[idx].level >= kMaxEquipLevel) return false;
    const std::uint64_t cost = upgrade_cost(slot);
    if (!spend_gold(cost)) return false;
    ++slots_[idx].level;
    return true;
}

bool RpgLoadout::set_rune_focus(std::uint8_t focus_index, std::uint8_t rank) noexcept {
    if (focus_index >= static_cast<std::uint8_t>(RuneFocus::Count)) {
        return false;
    }
    rune_focus_ = static_cast<RuneFocus>(focus_index);
    rune_rank_ = std::clamp<std::uint8_t>(rank, 1u, 5u);
    return true;
}

void RpgLoadout::add_gold(std::uint64_t amount) noexcept {
    if (amount > kMaxGold - gold_) {
        gold_ = kMaxGold;
    } else {
        gold_ += amount;
    }
}

bool RpgLoadout::spend_gold(std::uint64_t cost) noexcept {
    if (cost > gold_) {
        return false;
    }
    gold_ -= cost;
    return true;
}

bool RpgLoadout::buy_and_equip(const EquipItem& item, std::uint64_t cost) {
    if (!spend_gold(cost)) return false;
    return equip(item);
}

RpgStatTotals RpgLoadout::compute_totals() const noexcept {
    RpgStatTotals t{};
    for (const auto& s : slots_) {
        if (!s.equipped) continue;
        const float lvl_mult = 1.0f + static_cast<float>(s.level) * 0.12f;
        t.attack_bonus += s.base_attack_bonus * lvl_mult;
        t.defense_bonus += s.base_defense_bonus * lvl_mult;
        t.hp_bonus += s.base_hp_bonus * lvl_mult;
    }
    const float rank_f = static_cast<float>(rune_rank_);
    switch (rune_focus_) {
        case RuneFocus::Attack:  t.attack_mult  = 1.0f + 0.08f * rank_f; break;
        case RuneFocus::Defense: t.defense_mult = 1.0f + 0.08f * rank_f; break;
        case RuneFocus::Drop:    t.drop_mult    = 1.0f + 0.15f * rank_f; break;
        case RuneFocus::Count:   break;
    }
    return t;
}

std::string RpgLoadout::serialize_kv() const {
    auto sanitize = [](const std::string& in) {
        std::string out = in;
        for (char& ch : out) {
            if (ch == ';' || ch == ':' || ch == '\n' || ch == '\r' || ch == '=') {
                ch = '_';
            }
        }
        return out;
    };
    std::ostringstream os;
    os << "gold=" << gold_
       << ";rune=" << static_cast<unsigned>(rune_focus_) << ":" << static_cast<unsigned>(rune_rank_);
    for (std::size_t i = 0u; i < slots_.size(); ++i) {
        const auto& s = slots_[i];
        os << ";s" << i << "=" << sanitize(s.id)
           << ":" << static_cast<unsigned>(s.level)
           << ":" << (s.equipped ? 1 : 0)
           << ":" << s.base_attack_bonus
           << ":" << s.base_defense_bonus
           << ":" << s.base_hp_bonus;
    }
    return os.str();
}

void RpgLoadout::deserialize_kv(const std::string& text) noexcept {
    // Format: gold=<u64>;rune=<focus>:<rank>;s0=<id>:<lvl>:<eq>:<atk>:<def>:<hp>;...
    std::size_t start = 0u;
    while (start < text.size()) {
        std::size_t end = text.find(';', start);
        if (end == std::string::npos) end = text.size();
        const std::string token = text.substr(start, end - start);
        start = end + 1u;

        const std::size_t eq = token.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = token.substr(0u, eq);
        const std::string val = token.substr(eq + 1u);

        if (key == "gold") {
            char* p_end = nullptr;
            const unsigned long long v = std::strtoull(val.c_str(), &p_end, 10);
            if (p_end != val.c_str()) {
                gold_ = std::min(static_cast<std::uint64_t>(v), kMaxGold);
            }
        } else if (key == "rune") {
            const std::size_t c = val.find(':');
            if (c != std::string::npos) {
                const unsigned long f = std::strtoul(val.substr(0u, c).c_str(), nullptr, 10);
                const unsigned long r = std::strtoul(val.substr(c + 1u).c_str(), nullptr, 10);
                if (f < static_cast<unsigned long>(RuneFocus::Count)) {
                    rune_focus_ = static_cast<RuneFocus>(f);
                }
                rune_rank_ = static_cast<std::uint8_t>(std::clamp<unsigned long>(r, 1ul, 5ul));
            }
        } else if (key.size() == 2u && key[0] == 's' && key[1] >= '0' && key[1] <= '5') {
            const auto idx = static_cast<std::size_t>(key[1] - '0');
            if (idx >= slots_.size()) continue;
            std::array<std::string, 6> parts{};
            std::size_t pstart = 0u;
            std::size_t pidx = 0u;
            while (pidx < 6u) {
                const std::size_t c = val.find(':', pstart);
                if (c == std::string::npos) {
                    parts[pidx++] = val.substr(pstart);
                    break;
                }
                parts[pidx++] = val.substr(pstart, c - pstart);
                pstart = c + 1u;
            }
            if (pidx >= 6u) {
                EquipItem item{};
                item.slot = static_cast<EquipSlot>(idx);
                item.id = parts[0];
                item.level = static_cast<std::uint8_t>(
                    std::min<unsigned long>(std::strtoul(parts[1].c_str(), nullptr, 10), kMaxEquipLevel));
                item.equipped = (parts[2] == "1");
                item.base_attack_bonus = std::strtof(parts[3].c_str(), nullptr);
                item.base_defense_bonus = std::strtof(parts[4].c_str(), nullptr);
                item.base_hp_bonus = std::strtof(parts[5].c_str(), nullptr);
                slots_[idx] = std::move(item);
            }
        }
    }
}

} // namespace blood_song
