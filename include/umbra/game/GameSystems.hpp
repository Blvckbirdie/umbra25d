#pragma once

#include "umbra/combat/Combat2D.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::game {

enum class GameFlowState : uint8_t {
    Title = 0,
    Playing,
    Paused,
    Victory,
    GameOver
};

struct RoomPortal {
    umbra::math::Aabb2D trigger{};
    uint32_t target_room_id = 0;
    umbra::math::Vec2 target_spawn{};
    bool locked_until_clear = false;
    bool initially_locked = false;
};

struct CheckpointAltar {
    umbra::math::Vec2 pos{};
    float interact_radius = 1.35f;
    bool activated = false;
};

struct RoomNode {
    uint32_t id = 0;
    std::string name{};
    std::string scene_path{};
    int32_t grid_x = 0;
    int32_t grid_y = 0;
    std::vector<RoomPortal> portals{};
    std::optional<CheckpointAltar> checkpoint{};
    bool visited = false;
    bool cleared = false;
    bool is_boss_room = false;
};

class WorldMap {
public:
    struct PortalTransition {
        uint32_t target_room_id = 0;
        umbra::math::Vec2 target_spawn{};
    };

    WorldMap() = default;

    [[nodiscard]] static WorldMap create_default_castle_campaign();

    [[nodiscard]] uint32_t current_room_id() const noexcept { return current_room_id_; }
    [[nodiscard]] const RoomNode& current_room() const noexcept;
    [[nodiscard]] const std::vector<RoomNode>& rooms() const noexcept { return rooms_; }

    [[nodiscard]] RoomNode* find_room(uint32_t room_id) noexcept;
    [[nodiscard]] const RoomNode* find_room(uint32_t room_id) const noexcept;

    bool enter_room(uint32_t room_id) noexcept;
    void mark_room_cleared(uint32_t room_id) noexcept;

    [[nodiscard]] std::optional<PortalTransition> check_portal_transition(
        umbra::math::Vec2 player_pos) const noexcept;

    bool try_activate_checkpoint(umbra::math::Vec2 player_pos) noexcept;

private:
    std::vector<RoomNode> rooms_{};
    uint32_t current_room_id_ = 0;
};

struct SaveData {
    uint32_t version = 2;
    uint32_t current_room_id = 0;
    umbra::math::Vec2 checkpoint_pos{-5.0f, 0.9f};
    float player_hp = 100.0f;
    float player_max_hp = 100.0f;
    uint32_t rooms_visited_mask = 1;
    uint32_t rooms_cleared_mask = 0;
    uint32_t enemies_defeated = 0;
    uint32_t perfect_dodges = 0;
    bool boss_defeated = false;

    // v2 persisted user settings (auto-defaulted when migrating from v1)
    std::string locale = "pt-BR";
    float touch_scale = 1.0f;
    float touch_opacity = 0.78f;
    bool touch_mirrored = false;
    uint8_t blood_accessibility = 0; // 0=Full, 1=Reduced, 2=Off

    // Prompt 3.2 backwards-compatible optional profile & meta choices (defaults preserve v1/v2)
    uint8_t profile_portrait_id = 0; // matches ProfilePortraitCatalog id (default = Alaric)
    uint8_t selected_hero_id = 0;    // 0=Alaric..4=Borin
    uint8_t rune_focus = 0;          // 0=Attack, 1=Defense, 2=Drop
    std::string selected_rune_node_id = "atk_boss";
    std::string equipped_loadout{};  // serialized "slot:item_id,..." (test structure only)
};

[[nodiscard]] uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;

[[nodiscard]] std::string serialize_save_text(const SaveData& data);

[[nodiscard]] std::expected<SaveData, std::string> deserialize_save_text(std::string_view text);

[[nodiscard]] std::expected<void, std::string> save_game_file(
    const std::string& path,
    const SaveData& data);

[[nodiscard]] std::expected<SaveData, std::string> load_game_file(const std::string& path);

[[nodiscard]] SaveData capture_save(
    const WorldMap& map,
    umbra::math::Vec2 spawn,
    float hp,
    float max_hp,
    uint32_t enemies_defeated,
    uint32_t perfect_dodges,
    bool boss_defeated) noexcept;

void apply_save(WorldMap& map, const SaveData& save) noexcept;

struct BossState {
    std::string name = "ASHEN SOVEREIGN";
    uint8_t phase = 1;
    bool phase_just_changed = false;
    uint16_t state_ticks = 0;
    uint16_t cooldown_ticks = 30;
    float telegraph_ratio = 0.0f;
    float locked_facing = -1.0f;
    uint8_t ai_stage = 0;
    uint8_t attack_counter = 0;
    combat::AttackMoveId pending_move = combat::AttackMoveId::WardenSlam;

    [[nodiscard]] constexpr bool enraged() const noexcept {
        return phase >= 2u;
    }
};

struct BossStepOutput {
    float move_x = 0.0f;
    float desired_facing = -1.0f;
    bool trigger_attack = false;
    combat::AttackMoveId desired_move = combat::AttackMoveId::WardenSlam;
    bool trigger_shockwave_vfx = false;
    bool entered_phase_2 = false;
    float telegraph_ratio = 0.0f;
};

[[nodiscard]] BossStepOutput update_boss_ai(
    BossState& boss,
    const physics::CharacterState2D& body,
    const combat::Hurtbox2D& hurtbox,
    umbra::math::Vec2 player_pos) noexcept;

} // namespace umbra::game
