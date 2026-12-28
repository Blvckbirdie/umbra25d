#include "umbra/physics/LevelMechanics.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <unordered_set>

namespace umbra::physics {
namespace {

[[nodiscard]] bool aabb_overlaps(const math::Aabb2D& a, const math::Aabb2D& b) noexcept {
    return a.min_x <= b.max_x && a.max_x >= b.min_x &&
           a.min_y <= b.max_y && a.max_y >= b.min_y;
}

[[nodiscard]] const char* opposite_side(std::string_view side) noexcept {
    if (side == "left") return "right";
    if (side == "right") return "left";
    if (side == "up") return "down";
    if (side == "down") return "up";
    return "left";
}

} // namespace

uint32_t TriggerWorld2D::add_zone(TriggerZone2D zone) {
    if (zone.id == 0u) zone.id = next_id_++;
    else next_id_ = std::max(next_id_, zone.id + 1u);
    zones_.push_back(std::move(zone));
    return zones_.back().id;
}

void TriggerWorld2D::clear() {
    zones_.clear();
}

void TriggerWorld2D::step(
    const math::Aabb2D& actor_bounds,
    uint32_t actor_layer,
    float dt,
    std::vector<TriggerEvent2D>& out_events) {
    const float safe_dt = std::max(0.0f, dt);
    for (auto& z : zones_) {
        if (z.cooldown_timer > 0.0f) {
            z.cooldown_timer = std::max(0.0f, z.cooldown_timer - safe_dt);
        }
        if ((z.layer_mask & actor_layer) == 0u) continue;
        if (z.one_shot && z.fired) continue;

        const bool inside = aabb_overlaps(actor_bounds, z.bounds);
        if (inside && !z.occupant_inside) {
            if (z.cooldown_timer <= 0.0f) {
                z.occupant_inside = true;
                z.fired = true;
                z.cooldown_timer = z.cooldown_sec;
                out_events.push_back({z.id, z.kind, TriggerPhase::Enter, z.tag});
            }
        } else if (inside && z.occupant_inside) {
            out_events.push_back({z.id, z.kind, TriggerPhase::Stay, z.tag});
        } else if (!inside && z.occupant_inside) {
            z.occupant_inside = false;
            out_events.push_back({z.id, z.kind, TriggerPhase::Exit, z.tag});
        }
    }
}

void MovingPlatform2D::reset_to_start() noexcept {
    current_wp = 0u;
    direction = 1;
    last_delta = {};
    center = waypoints.empty() ? math::Vec2{} : waypoints.front();
}

void MovingPlatform2D::step(float dt) noexcept {
    last_delta = {};
    if (waypoints.size() < 2u || !std::isfinite(dt) || dt <= 0.0f) return;
    int32_t next_idx = static_cast<int32_t>(current_wp) + direction;
    if (next_idx < 0 || next_idx >= static_cast<int32_t>(waypoints.size())) {
        if (ping_pong) {
            direction = -direction;
            next_idx = static_cast<int32_t>(current_wp) + direction;
        } else {
            next_idx = 0;
        }
    }
    const math::Vec2 target = waypoints[static_cast<std::size_t>(next_idx)];
    const math::Vec2 diff{target.x - center.x, target.y - center.y};
    const float dist = std::sqrt(diff.x * diff.x + diff.y * diff.y);
    const float move_dist = std::max(0.0f, speed) * dt;
    if (dist <= move_dist || dist <= 1e-5f) {
        last_delta = diff;
        center = target;
        current_wp = static_cast<uint32_t>(next_idx);
    } else {
        const float s = move_dist / dist;
        last_delta = {diff.x * s, diff.y * s};
        center = {center.x + last_delta.x, center.y + last_delta.y};
    }
}

StaticCollider2D MovingPlatform2D::as_one_way_collider() const noexcept {
    StaticCollider2D c{};
    c.bounds = {
        center.x - size.x * 0.5f,
        center.y - size.y * 0.5f,
        center.x + size.x * 0.5f,
        center.y + size.y * 0.5f
    };
    c.one_way = true;
    c.layer = 1u;
    return c;
}

bool MovingPlatform2D::carry_actor_if_riding(CharacterState2D& actor) const noexcept {
    const float top_y = center.y + size.y * 0.5f - last_delta.y;
    const float foot_y = actor.pos.y - actor.half_extents.y;
    const float min_x = center.x - size.x * 0.5f - last_delta.x - actor.half_extents.x;
    const float max_x = center.x + size.x * 0.5f - last_delta.x + actor.half_extents.x;
    if (actor.grounded && actor.pos.x >= min_x && actor.pos.x <= max_x &&
        std::fabs(foot_y - top_y) <= 0.15f) {
        actor.pos.x += last_delta.x;
        actor.pos.y += last_delta.y;
        return true;
    }
    return false;
}

uint32_t RoomGraph::add_room(RoomNode room) {
    if (room.id == 0u) room.id = next_room_id_++;
    else next_room_id_ = std::max(next_room_id_, room.id + 1u);
    rooms_.push_back(std::move(room));
    return rooms_.back().id;
}

void RoomGraph::add_link(RoomPortalLink link) {
    links_.push_back(std::move(link));
}

void RoomGraph::connect_bidirectional(uint32_t a, uint32_t b, std::string_view side_a_to_b) {
    links_.push_back({a, b, std::string{side_a_to_b}, false});
    links_.push_back({b, a, opposite_side(side_a_to_b), false});
}

RoomValidationResult RoomGraph::validate() const {
    RoomValidationResult res{};
    if (rooms_.empty()) {
        res.valid = false;
        res.errors.emplace_back("room graph is empty");
        return res;
    }
    uint32_t start_id = 0u;
    bool has_boss = false;
    for (const auto& r : rooms_) {
        if (r.is_start) start_id = r.id;
        if (r.is_boss) has_boss = true;
    }
    if (start_id == 0u) {
        res.valid = false;
        res.errors.emplace_back("no start room defined");
        start_id = rooms_.front().id;
    }
    if (!has_boss) {
        res.errors.emplace_back("warning: no boss room marked");
    }

    std::unordered_set<uint32_t> visited;
    std::queue<uint32_t> q;
    visited.insert(start_id);
    q.push(start_id);
    while (!q.empty()) {
        const uint32_t cur = q.front();
        q.pop();
        for (const auto& l : links_) {
            if (l.from_room == cur && !visited.contains(l.to_room)) {
                visited.insert(l.to_room);
                q.push(l.to_room);
            }
        }
    }

    for (const auto& r : rooms_) {
        if (!visited.contains(r.id)) {
            res.unreachable_rooms.push_back(r.id);
            res.valid = false;
        }
    }
    return res;
}

std::string RoomGraph::to_json() const {
    std::ostringstream os;
    os << "{\n  \"rooms\": [\n";
    for (std::size_t i = 0u; i < rooms_.size(); ++i) {
        const auto& r = rooms_[i];
        os << "    {\"id\":" << r.id << ",\"name\":\"" << r.name << "\",\"biome\":\"" << r.biome
           << "\",\"x\":" << r.world_x << ",\"y\":" << r.world_y
           << ",\"w\":" << r.width << ",\"h\":" << r.height
           << ",\"start\":" << (r.is_start ? "true" : "false")
           << ",\"boss\":" << (r.is_boss ? "true" : "false") << "}"
           << (i + 1u < rooms_.size() ? "," : "") << "\n";
    }
    os << "  ],\n  \"links\": [\n";
    for (std::size_t i = 0u; i < links_.size(); ++i) {
        const auto& l = links_[i];
        os << "    {\"from\":" << l.from_room << ",\"to\":" << l.to_room
           << ",\"side\":\"" << l.side << "\",\"requires_key\":" << (l.requires_key ? "true" : "false") << "}"
           << (i + 1u < links_.size() ? "," : "") << "\n";
    }
    os << "  ]\n}\n";
    return os.str();
}

} // namespace umbra::physics
