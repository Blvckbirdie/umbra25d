#include "umbra/editor/EditorDocument.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace umbra::editor {
namespace {

constexpr float kMaxValidSlopeDegrees = 50.0f;
constexpr float kHeroHalfHeight = 0.75f;
constexpr float kPillarCenterY = 0.45f;
constexpr float kPillarHalfWidth = 0.775f;
constexpr float kPillarHalfHeight = 2.90f;

[[nodiscard]] float distance_point_to_segment(
    math::Vec2 p,
    math::Vec2 a,
    math::Vec2 b) noexcept {
    const math::Vec2 ab = b - a;
    const float len_sq = math::dot(ab, ab);
    if (len_sq <= 1e-8f) {
        return math::length(p - a);
    }
    const float t = math::saturate(math::dot(p - a, ab) / len_sq);
    const math::Vec2 closest = a + ab * t;
    return math::length(p - closest);
}

[[nodiscard]] bool is_known_enemy_archetype(std::string_view archetype) noexcept {
    return archetype == "shadow_stalker" || archetype == "armored_warden";
}

[[nodiscard]] bool is_finite_vec2(math::Vec2 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y);
}

[[nodiscard]] bool is_finite_vec3(math::Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

// ============================================================================
// LookDevRig
// ============================================================================

math::Vec3 LookDevRig::compute_light_pos(math::Vec2 focus, float time_sec) const noexcept {
    const float angle_rad = (azimuth_deg + orbit_speed_deg * time_sec) * math::kDegToRad;
    return {
        focus.x + std::cos(angle_rad) * orbit_radius,
        focus.y + std::sin(angle_rad) * orbit_radius,
        elevation_z
    };
}

// ============================================================================
// EditorDocument — Construction & Factory
// ============================================================================

EditorDocument::EditorDocument(scene::SceneDescriptor initial_scene, std::size_t max_history)
    : scene_(std::move(initial_scene))
    , max_history_(std::max<std::size_t>(1U, max_history)) {}

EditorDocument EditorDocument::make_gothic_cathedral_sample() {
    scene::SceneDescriptor desc{};
    desc.name = "Gothic_Cathedral_Nave";
    desc.player_spawn = {-5.00f, -1.70f};
    desc.tuning = physics::SoTNTuning{};

    // 1 solid flagstone floor + 3 one-way gothic balconies
    desc.platforms = {
        {-9.50f, -3.70f,  9.50f, -2.45f, false}, // Main cathedral floor (top y = -2.45)
        {-7.50f, -0.85f, -4.25f, -0.55f, true},  // West one-way balcony
        {-2.50f,  0.55f,  2.50f,  0.85f, true},  // Central choir one-way bridge
        { 4.25f, -0.85f,  7.50f, -0.55f, true}   // East one-way balcony
    };

    // 1 gothic stone ramp (~26.57 degrees, well within 50 deg limit)
    desc.slopes = {
        {{-4.25f, -2.45f}, {-1.25f, -0.95f}}
    };

    // 4 normal-mapped gothic pillars across parallax Z layers
    desc.pillars = {
        {-6.40f, -0.35f},
        {-2.40f, -0.38f},
        { 2.40f, -0.38f},
        { 6.40f, -0.35f}
    };

    // 3 dynamic point lights (amber torch, arcane cyan crystal, crimson altar glow)
    desc.lights = {
        {{-5.60f,  1.35f, 1.55f}, {1.00f, 0.56f, 0.18f}, 3.60f, 8.20f},
        {{ 5.60f,  1.65f, 1.55f}, {0.26f, 0.72f, 1.00f}, 3.20f, 7.80f},
        {{ 0.20f, -0.90f, 1.35f}, {1.00f, 0.18f, 0.26f}, 4.20f, 6.40f}
    };

    // 2 enemies: Shadow Stalker + Armored Warden
    desc.enemies = {
        {"shadow_stalker", {1.75f, -1.67f}, 2.40f},
        {"armored_warden", {5.50f, -1.40f}, 2.00f}
    };

    return EditorDocument{std::move(desc)};
}

// ============================================================================
// Selection, Snap & History Configuration
// ============================================================================

bool EditorDocument::is_selection_in_bounds(Selection sel) const noexcept {
    switch (sel.kind) {
        case SelectionKind::None:        return true;
        case SelectionKind::PlayerSpawn: return sel.index == 0U;
        case SelectionKind::Platform:    return sel.index < scene_.platforms.size();
        case SelectionKind::Slope:       return sel.index < scene_.slopes.size();
        case SelectionKind::Pillar:      return sel.index < scene_.pillars.size();
        case SelectionKind::Light:       return sel.index < scene_.lights.size();
        case SelectionKind::Enemy:       return sel.index < scene_.enemies.size();
    }
    return false;
}

void EditorDocument::select(Selection sel) noexcept {
    if (is_selection_in_bounds(sel)) {
        selection_ = sel;
    } else {
        selection_ = {};
    }
}

void EditorDocument::set_grid_snap(float step) noexcept {
    if (std::isfinite(step) && step > 0.0f) {
        grid_snap_ = step;
    }
}

void EditorDocument::set_max_history(std::size_t max_entries) {
    max_history_ = std::max<std::size_t>(1U, max_entries);
    if (undo_stack_.size() > max_history_) {
        const auto excess = static_cast<std::ptrdiff_t>(undo_stack_.size() - max_history_);
        undo_stack_.erase(undo_stack_.begin(), undo_stack_.begin() + excess);
    }
    if (redo_stack_.size() > max_history_) {
        const auto excess = static_cast<std::ptrdiff_t>(redo_stack_.size() - max_history_);
        redo_stack_.erase(redo_stack_.begin(), redo_stack_.begin() + excess);
    }
}

void EditorDocument::reset_scene(scene::SceneDescriptor new_scene) {
    scene_ = std::move(new_scene);
    undo_stack_.clear();
    redo_stack_.clear();
    selection_ = {};
    last_action_label_.clear();
    dirty_ = false;
}

void EditorDocument::push_undo_snapshot(std::string_view label) {
    if (txn_active_) {
        dirty_ = true;
        if (txn_snapshot_taken_) {
            return;
        }
        txn_snapshot_taken_ = true;
        label = txn_label_;
    }
    if (undo_stack_.size() >= max_history_) {
        undo_stack_.erase(undo_stack_.begin());
    }
    undo_stack_.push_back(HistoryEntry{scene_, selection_, std::string{label}});
    redo_stack_.clear();
    last_action_label_ = std::string{label};
    dirty_ = true;
}

// ============================================================================
// Tracked Scene Mutations
// ============================================================================

std::size_t EditorDocument::add_platform(const scene::ScenePlatformDesc& plat) {
    push_undo_snapshot("Add Platform");
    scene_.platforms.push_back(plat);
    const std::size_t idx = scene_.platforms.size() - 1U;
    selection_ = {SelectionKind::Platform, idx};
    return idx;
}

bool EditorDocument::update_platform(std::size_t idx, const scene::ScenePlatformDesc& plat) {
    if (idx >= scene_.platforms.size()) {
        return false;
    }
    push_undo_snapshot("Update Platform");
    scene_.platforms[idx] = plat;
    return true;
}

bool EditorDocument::delete_platform(std::size_t idx) {
    if (idx >= scene_.platforms.size()) {
        return false;
    }
    push_undo_snapshot("Delete Platform");
    scene_.platforms.erase(scene_.platforms.begin() + static_cast<std::ptrdiff_t>(idx));
    if (selection_.kind == SelectionKind::Platform) {
        if (selection_.index == idx) {
            selection_ = {};
        } else if (selection_.index > idx) {
            --selection_.index;
        }
    }
    return true;
}

std::size_t EditorDocument::add_slope(const scene::SceneSlopeDesc& slope) {
    push_undo_snapshot("Add Slope");
    scene_.slopes.push_back(slope);
    const std::size_t idx = scene_.slopes.size() - 1U;
    selection_ = {SelectionKind::Slope, idx};
    return idx;
}

bool EditorDocument::update_slope(std::size_t idx, const scene::SceneSlopeDesc& slope) {
    if (idx >= scene_.slopes.size()) {
        return false;
    }
    push_undo_snapshot("Update Slope");
    scene_.slopes[idx] = slope;
    return true;
}

bool EditorDocument::delete_slope(std::size_t idx) {
    if (idx >= scene_.slopes.size()) {
        return false;
    }
    push_undo_snapshot("Delete Slope");
    scene_.slopes.erase(scene_.slopes.begin() + static_cast<std::ptrdiff_t>(idx));
    if (selection_.kind == SelectionKind::Slope) {
        if (selection_.index == idx) {
            selection_ = {};
        } else if (selection_.index > idx) {
            --selection_.index;
        }
    }
    return true;
}

std::size_t EditorDocument::add_pillar(const scene::ScenePillarDesc& pillar) {
    push_undo_snapshot("Add Pillar");
    scene_.pillars.push_back(pillar);
    const std::size_t idx = scene_.pillars.size() - 1U;
    selection_ = {SelectionKind::Pillar, idx};
    return idx;
}

bool EditorDocument::update_pillar(std::size_t idx, const scene::ScenePillarDesc& pillar) {
    if (idx >= scene_.pillars.size()) {
        return false;
    }
    push_undo_snapshot("Update Pillar");
    scene_.pillars[idx] = pillar;
    return true;
}

bool EditorDocument::delete_pillar(std::size_t idx) {
    if (idx >= scene_.pillars.size()) {
        return false;
    }
    push_undo_snapshot("Delete Pillar");
    scene_.pillars.erase(scene_.pillars.begin() + static_cast<std::ptrdiff_t>(idx));
    if (selection_.kind == SelectionKind::Pillar) {
        if (selection_.index == idx) {
            selection_ = {};
        } else if (selection_.index > idx) {
            --selection_.index;
        }
    }
    return true;
}

std::size_t EditorDocument::add_light(const scene::SceneLightDesc& light) {
    push_undo_snapshot("Add Light");
    scene_.lights.push_back(light);
    const std::size_t idx = scene_.lights.size() - 1U;
    selection_ = {SelectionKind::Light, idx};
    return idx;
}

bool EditorDocument::update_light(std::size_t idx, const scene::SceneLightDesc& light) {
    if (idx >= scene_.lights.size()) {
        return false;
    }
    push_undo_snapshot("Update Light");
    scene_.lights[idx] = light;
    return true;
}

bool EditorDocument::delete_light(std::size_t idx) {
    if (idx >= scene_.lights.size()) {
        return false;
    }
    push_undo_snapshot("Delete Light");
    scene_.lights.erase(scene_.lights.begin() + static_cast<std::ptrdiff_t>(idx));
    if (selection_.kind == SelectionKind::Light) {
        if (selection_.index == idx) {
            selection_ = {};
        } else if (selection_.index > idx) {
            --selection_.index;
        }
    }
    return true;
}

std::size_t EditorDocument::add_enemy(const scene::SceneEnemyDesc& enemy) {
    push_undo_snapshot("Add Enemy");
    scene_.enemies.push_back(enemy);
    const std::size_t idx = scene_.enemies.size() - 1U;
    selection_ = {SelectionKind::Enemy, idx};
    return idx;
}

bool EditorDocument::update_enemy(std::size_t idx, const scene::SceneEnemyDesc& enemy) {
    if (idx >= scene_.enemies.size()) {
        return false;
    }
    push_undo_snapshot("Update Enemy");
    scene_.enemies[idx] = enemy;
    return true;
}

bool EditorDocument::delete_enemy(std::size_t idx) {
    if (idx >= scene_.enemies.size()) {
        return false;
    }
    push_undo_snapshot("Delete Enemy");
    scene_.enemies.erase(scene_.enemies.begin() + static_cast<std::ptrdiff_t>(idx));
    if (selection_.kind == SelectionKind::Enemy) {
        if (selection_.index == idx) {
            selection_ = {};
        } else if (selection_.index > idx) {
            --selection_.index;
        }
    }
    return true;
}

void EditorDocument::set_player_spawn(math::Vec2 pos) {
    push_undo_snapshot("Move Player Spawn");
    scene_.player_spawn = pos;
    selection_ = {SelectionKind::PlayerSpawn, 0U};
}

void EditorDocument::set_tuning(const physics::SoTNTuning& tuning) {
    push_undo_snapshot("Update SoTN Tuning");
    scene_.tuning = tuning;
}

void EditorDocument::set_scene_name(std::string name) {
    push_undo_snapshot("Rename Scene");
    scene_.name = std::move(name);
}

bool EditorDocument::move_selected(math::Vec2 new_world_pos) {
    if (!selection_.valid() || !is_selection_in_bounds(selection_)) {
        return false;
    }

    const math::Vec2 target = snap_point(new_world_pos);
    switch (selection_.kind) {
        case SelectionKind::None:
            return false;

        case SelectionKind::PlayerSpawn:
            push_undo_snapshot("Move Player Spawn");
            scene_.player_spawn = target;
            return true;

        case SelectionKind::Platform: {
            auto& plat = scene_.platforms[selection_.index];
            const float half_w = (plat.max_x - plat.min_x) * 0.5f;
            const float half_h = (plat.max_y - plat.min_y) * 0.5f;
            push_undo_snapshot("Move Platform");
            scene_.platforms[selection_.index].min_x = target.x - half_w;
            scene_.platforms[selection_.index].max_x = target.x + half_w;
            scene_.platforms[selection_.index].min_y = target.y - half_h;
            scene_.platforms[selection_.index].max_y = target.y + half_h;
            return true;
        }

        case SelectionKind::Slope: {
            const auto& cur = scene_.slopes[selection_.index];
            const math::Vec2 mid = (cur.a + cur.b) * 0.5f;
            const math::Vec2 delta = target - mid;
            push_undo_snapshot("Move Slope");
            scene_.slopes[selection_.index].a += delta;
            scene_.slopes[selection_.index].b += delta;
            return true;
        }

        case SelectionKind::Pillar:
            push_undo_snapshot("Move Pillar");
            scene_.pillars[selection_.index].x = target.x;
            return true;

        case SelectionKind::Light:
            push_undo_snapshot("Move Light");
            scene_.lights[selection_.index].pos.x = target.x;
            scene_.lights[selection_.index].pos.y = target.y;
            return true;

        case SelectionKind::Enemy:
            push_undo_snapshot("Move Enemy");
            scene_.enemies[selection_.index].pos = target;
            return true;
    }
    return false;
}

bool EditorDocument::delete_selected() {
    if (!selection_.valid() || !is_selection_in_bounds(selection_)) {
        return false;
    }
    switch (selection_.kind) {
        case SelectionKind::None:
        case SelectionKind::PlayerSpawn:
            return false;
        case SelectionKind::Platform:
            return delete_platform(selection_.index);
        case SelectionKind::Slope:
            return delete_slope(selection_.index);
        case SelectionKind::Pillar:
            return delete_pillar(selection_.index);
        case SelectionKind::Light:
            return delete_light(selection_.index);
        case SelectionKind::Enemy:
            return delete_enemy(selection_.index);
    }
    return false;
}

// ============================================================================
// Undo / Redo
// ============================================================================

bool EditorDocument::begin_transaction(std::string_view label) {
    if (txn_active_) {
        return false;
    }
    txn_active_ = true;
    txn_snapshot_taken_ = false;
    txn_label_ = std::string{label};
    return true;
}

void EditorDocument::end_transaction() noexcept {
    txn_active_ = false;
    txn_snapshot_taken_ = false;
}

bool EditorDocument::cancel_transaction() {
    if (!txn_active_) {
        return false;
    }
    const bool had_edits = txn_snapshot_taken_;
    end_transaction();
    if (!had_edits) {
        return true;
    }
    if (!undo()) {
        return false;
    }
    redo_stack_.pop_back(); // descarta o redo da edição cancelada
    last_action_label_ = "Cancel: " + txn_label_;
    return true;
}

bool EditorDocument::duplicate_selected(math::Vec2 offset) {
    if (!selection_.valid() || !is_selection_in_bounds(selection_)) {
        return false;
    }
    const std::size_t i = selection_.index;
    switch (selection_.kind) {
        case SelectionKind::None:
        case SelectionKind::PlayerSpawn:
            return false;
        case SelectionKind::Platform: {
            auto c = scene_.platforms[i];
            c.min_x += offset.x; c.max_x += offset.x; c.min_y += offset.y; c.max_y += offset.y;
            add_platform(c);
            return true;
        }
        case SelectionKind::Slope: {
            auto c = scene_.slopes[i];
            c.a += offset; c.b += offset;
            add_slope(c);
            return true;
        }
        case SelectionKind::Pillar: {
            auto c = scene_.pillars[i];
            c.x += offset.x;
            add_pillar(c);
            return true;
        }
        case SelectionKind::Light: {
            auto c = scene_.lights[i];
            c.pos.x += offset.x; c.pos.y += offset.y;
            add_light(c);
            return true;
        }
        case SelectionKind::Enemy: {
            auto c = scene_.enemies[i];
            c.pos += offset;
            add_enemy(c);
            return true;
        }
    }
    return false;
}

std::expected<void, std::string> EditorDocument::save_to_file(const std::string& path) {
    if (path.empty()) {
        return std::unexpected(std::string{"empty path"});
    }
    const std::filesystem::path p{path};
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    auto res = scene::save_scene_file(path, scene_);
    if (res.has_value()) {
        mark_saved();
    }
    return res;
}

std::expected<void, std::string> EditorDocument::load_from_file(const std::string& path) {
    auto loaded = scene::load_scene_file(path);
    if (!loaded.has_value()) {
        return std::unexpected(loaded.error());
    }
    end_transaction();
    reset_scene(std::move(*loaded));
    return {};
}

bool EditorDocument::undo() {
    if (undo_stack_.empty()) {
        return false;
    }
    HistoryEntry entry = std::move(undo_stack_.back());
    undo_stack_.pop_back();

    if (redo_stack_.size() >= max_history_) {
        redo_stack_.erase(redo_stack_.begin());
    }
    redo_stack_.push_back(HistoryEntry{std::move(scene_), selection_, entry.label});

    scene_ = std::move(entry.snapshot);
    selection_ = entry.selection;
    last_action_label_ = "Undo: " + entry.label;
    dirty_ = true;
    return true;
}

bool EditorDocument::redo() {
    if (redo_stack_.empty()) {
        return false;
    }
    HistoryEntry entry = std::move(redo_stack_.back());
    redo_stack_.pop_back();

    if (undo_stack_.size() >= max_history_) {
        undo_stack_.erase(undo_stack_.begin());
    }
    undo_stack_.push_back(HistoryEntry{std::move(scene_), selection_, entry.label});

    scene_ = std::move(entry.snapshot);
    selection_ = entry.selection;
    last_action_label_ = "Redo: " + entry.label;
    dirty_ = true;
    return true;
}

// ============================================================================
// Snap, Picking & Validation
// ============================================================================

math::Vec2 EditorDocument::snap_point(math::Vec2 p) const noexcept {
    if (!snap_enabled_ || grid_snap_ <= 1e-6f) {
        return p;
    }
    return {
        std::round(p.x / grid_snap_) * grid_snap_,
        std::round(p.y / grid_snap_) * grid_snap_
    };
}

Selection EditorDocument::pick_at(math::Vec2 world_pos, float pick_radius) const noexcept {
    const float r = std::max(pick_radius, 0.05f);

    // 1. Point gizmos (Lights, PlayerSpawn, Enemies) — nearest within radius wins
    Selection best_point{};
    float best_dist = std::numeric_limits<float>::max();

    for (std::size_t i = 0U; i < scene_.lights.size(); ++i) {
        const math::Vec2 lp{scene_.lights[i].pos.x, scene_.lights[i].pos.y};
        const float d = math::length(world_pos - lp);
        if (d <= r && d < best_dist) {
            best_dist = d;
            best_point = {SelectionKind::Light, i};
        }
    }

    {
        const float d = math::length(world_pos - scene_.player_spawn);
        if (d <= std::max(r, 0.65f) && d < best_dist) {
            best_dist = d;
            best_point = {SelectionKind::PlayerSpawn, 0U};
        }
    }

    for (std::size_t i = 0U; i < scene_.enemies.size(); ++i) {
        const float enemy_r = (scene_.enemies[i].archetype == "armored_warden")
            ? std::max(r, 1.05f)
            : std::max(r, 0.80f);
        const float d = math::length(world_pos - scene_.enemies[i].pos);
        if (d <= enemy_r && d < best_dist) {
            best_dist = d;
            best_point = {SelectionKind::Enemy, i};
        }
    }

    if (best_point.valid()) {
        return best_point;
    }

    // 2. Slopes (distance to segment)
    float best_slope_dist = r;
    Selection best_slope{};
    for (std::size_t i = 0U; i < scene_.slopes.size(); ++i) {
        const float d = distance_point_to_segment(world_pos, scene_.slopes[i].a, scene_.slopes[i].b);
        if (d <= best_slope_dist) {
            best_slope_dist = d;
            best_slope = {SelectionKind::Slope, i};
        }
    }
    if (best_slope.valid()) {
        return best_slope;
    }

    // 3. Platforms (smallest area containing point, with slight margin)
    const float margin = r * 0.25f;
    float best_area = std::numeric_limits<float>::max();
    Selection best_plat{};
    for (std::size_t i = 0U; i < scene_.platforms.size(); ++i) {
        const auto& p = scene_.platforms[i];
        if (world_pos.x >= p.min_x - margin && world_pos.x <= p.max_x + margin &&
            world_pos.y >= p.min_y - margin && world_pos.y <= p.max_y + margin) {
            const float area = std::max(0.0f, p.max_x - p.min_x) * std::max(0.0f, p.max_y - p.min_y);
            if (area < best_area) {
                best_area = area;
                best_plat = {SelectionKind::Platform, i};
            }
        }
    }
    if (best_plat.valid()) {
        return best_plat;
    }

    // 4. Background Pillars (vertical gothic columns)
    float best_pillar_dx = std::max(r, kPillarHalfWidth);
    Selection best_pillar{};
    for (std::size_t i = 0U; i < scene_.pillars.size(); ++i) {
        const float dx = std::fabs(world_pos.x - scene_.pillars[i].x);
        const float dy = std::fabs(world_pos.y - kPillarCenterY);
        if (dx <= best_pillar_dx && dy <= kPillarHalfHeight) {
            best_pillar_dx = dx;
            best_pillar = {SelectionKind::Pillar, i};
        }
    }
    return best_pillar;
}

SceneValidationReport EditorDocument::validate() const {
    SceneValidationReport report{};

    // Platforms
    float arena_min_x = std::numeric_limits<float>::max();
    float arena_max_x = std::numeric_limits<float>::lowest();
    float arena_min_y = std::numeric_limits<float>::max();
    float arena_max_y = std::numeric_limits<float>::lowest();
    std::size_t valid_platforms = 0U;

    for (std::size_t i = 0U; i < scene_.platforms.size(); ++i) {
        const auto& p = scene_.platforms[i];
        if (!std::isfinite(p.min_x) || !std::isfinite(p.min_y) ||
            !std::isfinite(p.max_x) || !std::isfinite(p.max_y)) {
            report.errors.push_back("Platform #" + std::to_string(i) + " contains non-finite coordinates");
            continue;
        }
        if (p.min_x >= p.max_x || p.min_y >= p.max_y) {
            report.errors.push_back(
                "Platform #" + std::to_string(i) + " has inverted or zero extents (min >= max)");
            continue;
        }
        arena_min_x = std::min(arena_min_x, p.min_x);
        arena_max_x = std::max(arena_max_x, p.max_x);
        arena_min_y = std::min(arena_min_y, p.min_y);
        arena_max_y = std::max(arena_max_y, p.max_y);
        ++valid_platforms;
    }

    if (scene_.platforms.empty()) {
        report.warnings.push_back("Scene has no platforms");
    }

    // Slopes (must be non-degenerate and <= 50 degrees)
    for (std::size_t i = 0U; i < scene_.slopes.size(); ++i) {
        const auto& s = scene_.slopes[i];
        if (!is_finite_vec2(s.a) || !is_finite_vec2(s.b)) {
            report.errors.push_back("Slope #" + std::to_string(i) + " contains non-finite endpoints");
            continue;
        }
        const float dx = std::fabs(s.b.x - s.a.x);
        const float dy = std::fabs(s.b.y - s.a.y);
        if (math::length(s.b - s.a) < 1e-4f) {
            report.errors.push_back("Slope #" + std::to_string(i) + " is degenerate (length ~ 0)");
            continue;
        }
        const float angle_deg = std::atan2(dy, dx) * (180.0f / math::kPi);
        if (angle_deg > kMaxValidSlopeDegrees) {
            report.errors.push_back(
                "Slope #" + std::to_string(i) + " exceeds maximum walkable angle of 50 deg");
        }
    }

    // Lights (radius > 0 and intensity > 0)
    for (std::size_t i = 0U; i < scene_.lights.size(); ++i) {
        const auto& l = scene_.lights[i];
        if (!is_finite_vec3(l.pos) || !is_finite_vec3(l.color) ||
            !std::isfinite(l.intensity) || !std::isfinite(l.radius)) {
            report.errors.push_back("Light #" + std::to_string(i) + " contains non-finite values");
            continue;
        }
        if (l.radius <= 0.0f) {
            report.errors.push_back("Light #" + std::to_string(i) + " has non-positive radius");
        }
        if (l.intensity <= 0.0f) {
            report.errors.push_back("Light #" + std::to_string(i) + " has non-positive intensity");
        }
    }

    // Enemies (archetype check + patrol_radius)
    for (std::size_t i = 0U; i < scene_.enemies.size(); ++i) {
        const auto& e = scene_.enemies[i];
        if (!is_known_enemy_archetype(e.archetype)) {
            report.errors.push_back(
                "Enemy #" + std::to_string(i) + " has unknown archetype '" + e.archetype + "'");
        }
        if (!is_finite_vec2(e.pos) || !std::isfinite(e.patrol_radius)) {
            report.errors.push_back("Enemy #" + std::to_string(i) + " contains non-finite coordinates");
        } else if (e.patrol_radius < 0.0f) {
            report.warnings.push_back("Enemy #" + std::to_string(i) + " has negative patrol_radius");
        }
    }

    // Player spawn arena bounds & solid overlap check
    if (!is_finite_vec2(scene_.player_spawn)) {
        report.errors.push_back("Player spawn contains non-finite coordinates");
    } else if (valid_platforms > 0U) {
        const bool out_x = scene_.player_spawn.x < arena_min_x || scene_.player_spawn.x > arena_max_x;
        const bool out_y = scene_.player_spawn.y < arena_min_y - 1.0f || scene_.player_spawn.y > arena_max_y + 10.0f;
        if (out_x || out_y) {
            report.warnings.push_back("Player spawn is outside the platform arena bounds");
        }
        for (std::size_t i = 0U; i < scene_.platforms.size(); ++i) {
            const auto& p = scene_.platforms[i];
            if (!p.one_way && p.min_x < p.max_x && p.min_y < p.max_y &&
                scene_.player_spawn.x > p.min_x && scene_.player_spawn.x < p.max_x &&
                scene_.player_spawn.y > p.min_y && scene_.player_spawn.y < p.max_y) {
                report.warnings.push_back(
                    "Player spawn overlaps solid Platform #" + std::to_string(i));
            }
        }
    }

    report.ok = report.errors.empty();
    return report;
}

// ============================================================================
// Physics & 2.5D Preview Scene Integration
// ============================================================================

void EditorDocument::populate_physics_world(physics::PhysicsWorld2D& out_world) const {
    out_world.clear();
    for (const auto& p : scene_.platforms) {
        if (p.min_x < p.max_x && p.min_y < p.max_y) {
            out_world.add_box({p.min_x, p.min_y, p.max_x, p.max_y}, p.one_way);
        }
    }
    for (const auto& s : scene_.slopes) {
        if (math::length(s.b - s.a) > 1e-4f) {
            out_world.add_slope(s.a, s.b);
        }
    }
    out_world.rebuild_broadphase();
}

rhi::RenderScene25D EditorDocument::build_preview_scene(
    const assets::GltfModel* hero_model,
    std::span<const math::Mat4> hero_bones,
    const art::MultiLayerSprite25D& pillar_sprite,
    const art::MultiLayerSprite25D& stalker_sprite,
    const art::MultiLayerSprite25D& warden_sprite,
    float time_sec) const {
    rhi::RenderScene25D rscene{};
    rscene.time_sec = time_sec;
    rscene.viewport_world_height = 10.0f;
    rscene.camera_pos = {scene_.player_spawn.x * 0.35f, scene_.player_spawn.y + 1.85f};
    rscene.sun = rhi::DirectionalLight25D{};

    // Platforms
    rscene.platforms.reserve(scene_.platforms.size());
    for (const auto& p : scene_.platforms) {
        rscene.platforms.push_back({{p.min_x, p.min_y, p.max_x, p.max_y}, p.one_way});
    }

    // Scene dynamic point lights + optional LookDev orbital rig light
    rscene.lights.reserve(scene_.lights.size() + (lookdev_.enabled ? 1U : 0U));
    for (const auto& l : scene_.lights) {
        rscene.lights.push_back({l.pos, l.color, l.intensity, l.radius});
    }
    if (lookdev_.enabled) {
        rscene.lights.push_back({
            lookdev_.compute_light_pos(scene_.player_spawn, time_sec),
            lookdev_.light_color,
            lookdev_.intensity,
            lookdev_.radius
        });
    }

    // Gothic pillars
    rscene.sprites.reserve(scene_.pillars.size() + scene_.enemies.size());
    if (pillar_sprite.valid()) {
        for (std::size_t i = 0U; i < scene_.pillars.size(); ++i) {
            art::Material25D stone_mat = art::Material25D::gothic_stone_default();
            if (selection_.kind == SelectionKind::Pillar && selection_.index == i) {
                stone_mat.rim_intensity = 1.65f;
                stone_mat.hit_flash = 0.12f;
            }
            rscene.sprites.push_back({
                &pillar_sprite,
                stone_mat,
                {scene_.pillars[i].x, kPillarCenterY},
                {kPillarHalfWidth * 2.0f, kPillarHalfHeight * 2.0f},
                scene_.pillars[i].z_layer,
                false,
                1.0f,
                false,
                {0.25f, 0.45f, 1.0f}
            });
        }
    }

    // Enemies (Shadow Stalker & Armored Warden)
    for (std::size_t i = 0U; i < scene_.enemies.size(); ++i) {
        const auto& e = scene_.enemies[i];
        const bool is_warden = (e.archetype == "armored_warden");
        const art::MultiLayerSprite25D* sprite = is_warden ? &warden_sprite : &stalker_sprite;
        if (!sprite->valid()) {
            continue;
        }

        art::Material25D mat = art::Material25D::shadow_hunter_default();
        math::Vec2 size{1.50f, 2.05f};
        float half_ext_y = 0.78f;
        float z_layer = 0.0f;

        if (is_warden) {
            mat.metallic = 0.88f;
            mat.roughness = 0.24f;
            mat.rim_color = {1.00f, 0.48f, 0.16f};
            mat.rim_intensity = 1.90f;
            mat.emissive_intensity = 2.80f;
            size = {2.35f, 2.95f};
            half_ext_y = 1.05f;
            z_layer = -0.02f;
        } else {
            mat.rim_color = {0.72f, 0.25f, 1.00f};
            mat.rim_intensity = 1.65f;
        }

        if (selection_.kind == SelectionKind::Enemy && selection_.index == i) {
            mat.hit_flash = 0.18f;
            mat.rim_intensity += 0.65f;
        }

        const float feet_off = size.y * 0.5f - half_ext_y;
        const bool face_left = (e.pos.x > scene_.player_spawn.x);

        rscene.sprites.push_back({
            sprite,
            mat,
            {e.pos.x, e.pos.y + feet_off},
            size,
            z_layer,
            face_left,
            1.0f,
            false,
            {0.25f, 0.45f, 1.0f}
        });
    }

    // Articulated 3D Hero Preview (glTF 2.0 skinned mesh)
    if (hero_model != nullptr) {
        art::Material25D hero_mat = art::Material25D::shadow_hunter_default();
        if (selection_.kind == SelectionKind::PlayerSpawn) {
            hero_mat.rim_intensity = 2.10f;
            hero_mat.hit_flash = 0.10f;
        }
        rscene.skinned_meshes.push_back({
            hero_model,
            hero_bones,
            hero_mat,
            {scene_.player_spawn.x, scene_.player_spawn.y - kHeroHalfHeight},
            1.0f,
            20.0f,
            -6.0f,
            0.02f,
            false
        });
    }

    return rscene;
}

} // namespace umbra::editor
