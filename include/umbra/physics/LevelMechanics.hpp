#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::physics {

enum class TriggerKind : uint8_t {
    Generic = 0,
    Checkpoint = 1,
    RoomPortal = 2,
    DamageZone = 3,
    BossGate = 4,
    Cutscene = 5
};

enum class TriggerPhase : uint8_t {
    Enter = 0,
    Stay = 1,
    Exit = 2
};

struct TriggerZone2D {
    uint32_t id = 0u;
    std::string tag{};
    TriggerKind kind = TriggerKind::Generic;
    math::Aabb2D bounds{};
    bool one_shot = false;
    bool fired = false;
    float cooldown_sec = 0.0f;
    float cooldown_timer = 0.0f;
    uint32_t layer_mask = 0xFFFFFFFFu;
    bool occupant_inside = false;
};

struct TriggerEvent2D {
    uint32_t trigger_id = 0u;
    TriggerKind kind = TriggerKind::Generic;
    TriggerPhase phase = TriggerPhase::Enter;
    std::string tag{};
};

class TriggerWorld2D {
public:
    uint32_t add_zone(TriggerZone2D zone);
    void clear();
    [[nodiscard]] std::span<const TriggerZone2D> zones() const noexcept { return zones_; }

    /// Avalia sobreposição (Enter/Stay/Exit) com respeito a one-shot, cooldown e layer_mask.
    void step(
        const math::Aabb2D& actor_bounds,
        uint32_t actor_layer,
        float dt,
        std::vector<TriggerEvent2D>& out_events);

private:
    std::vector<TriggerZone2D> zones_{};
    uint32_t next_id_ = 1u;
};

struct MovingPlatform2D {
    math::Vec2 size{2.5f, 0.35f};
    std::vector<math::Vec2> waypoints{};
    float speed = 2.0f;
    bool ping_pong = true;
    uint32_t current_wp = 0u;
    int32_t direction = 1;
    math::Vec2 center{};
    math::Vec2 last_delta{};

    void reset_to_start() noexcept;
    void step(float dt) noexcept;
    [[nodiscard]] StaticCollider2D as_one_way_collider() const noexcept;
    [[nodiscard]] bool carry_actor_if_riding(CharacterState2D& actor) const noexcept;
};

// ============================================================================
// Multi-Room Layout / Metroidvania Room Graph Editor
// ============================================================================

struct RoomPortalLink {
    uint32_t from_room = 0u;
    uint32_t to_room = 0u;
    std::string side{}; // "left", "right", "up", "down"
    bool requires_key = false;
};

struct RoomNode {
    uint32_t id = 0u;
    std::string name{};
    std::string biome{};
    float world_x = 0.0f;
    float world_y = 0.0f;
    float width = 24.0f;
    float height = 12.0f;
    bool is_start = false;
    bool is_boss = false;
    std::string scene_file{};
};

struct RoomValidationResult {
    bool valid = true;
    std::vector<uint32_t> unreachable_rooms{};
    std::vector<std::string> errors{};
};

class RoomGraph {
public:
    uint32_t add_room(RoomNode room);
    void connect_bidirectional(uint32_t a, uint32_t b, std::string_view side_a_to_b);
    void add_link(RoomPortalLink link);

    [[nodiscard]] std::span<const RoomNode> rooms() const noexcept { return rooms_; }
    [[nodiscard]] std::span<const RoomPortalLink> links() const noexcept { return links_; }

    /// Valida conectividade BFS a partir da sala inicial e existência de sala de chefe.
    [[nodiscard]] RoomValidationResult validate() const;

    /// Exporta o grafo de salas para JSON compatível com ferramentas de level design.
    [[nodiscard]] std::string to_json() const;

private:
    std::vector<RoomNode> rooms_{};
    std::vector<RoomPortalLink> links_{};
    uint32_t next_room_id_ = 1u;
};

} // namespace umbra::physics
