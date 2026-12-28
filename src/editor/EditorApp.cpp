#include "umbra/editor/EditorApp.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace umbra::editor {
namespace {

struct Rgb8 {
    uint8_t r = 255u;
    uint8_t g = 255u;
    uint8_t b = 255u;
};

[[nodiscard]] constexpr std::array<uint8_t, 7> glyph_5x7(char raw_ch) noexcept {
    const unsigned char uch = static_cast<unsigned char>(raw_ch);
    const char ch = (uch >= 'a' && uch <= 'z') ? static_cast<char>(uch - 'a' + 'A') : raw_ch;
    switch (ch) {
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E};
        case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
        case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
        case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
        case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
        case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
        case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
        case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
        case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
        case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
        case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
        case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
        case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
        case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
        case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
        case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
        case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
        case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
        case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
        case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
        case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
        case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        case '#': return {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00};
        case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
        case '*': return {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00};
        case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
        case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
        case '>': return {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08};
        case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
        case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

void blend_px(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x, int32_t y, Rgb8 c, float a) noexcept {
    if (x < 0 || x >= w || y < 0 || y >= h) return;
    const float sa = std::clamp(a, 0.0f, 1.0f);
    const float inv = 1.0f - sa;
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3u;
    if (idx + 3u > rgb8.size()) return;
    rgb8[idx + 0u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 0u] * inv + c.r * sa + 0.5f, 0.0f, 255.0f));
    rgb8[idx + 1u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 1u] * inv + c.g * sa + 0.5f, 0.0f, 255.0f));
    rgb8[idx + 2u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 2u] * inv + c.b * sa + 0.5f, 0.0f, 255.0f));
}

void fill_rect(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 c, float a) noexcept {
    const int32_t rx0 = std::max(0, x0);
    const int32_t ry0 = std::max(0, y0);
    const int32_t rx1 = std::min(w - 1, x1);
    const int32_t ry1 = std::min(h - 1, y1);
    for (int32_t y = ry0; y <= ry1; ++y) {
        for (int32_t x = rx0; x <= rx1; ++x) {
            blend_px(rgb8, w, h, x, y, c, a);
        }
    }
}

void draw_border(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x0, int32_t y0, int32_t x1, int32_t y1, Rgb8 c, float a) noexcept {
    for (int32_t x = x0; x <= x1; ++x) {
        blend_px(rgb8, w, h, x, y0, c, a);
        blend_px(rgb8, w, h, x, y1, c, a);
    }
    for (int32_t y = y0; y <= y1; ++y) {
        blend_px(rgb8, w, h, x0, y, c, a);
        blend_px(rgb8, w, h, x1, y, c, a);
    }
}

void draw_text(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x, int32_t y, std::string_view text, Rgb8 c) noexcept {
    int32_t cx = x;
    for (char ch : text) {
        const auto rows = glyph_5x7(ch);
        for (int32_t r = 0; r < 7; ++r) {
            const uint8_t bits = rows[static_cast<std::size_t>(r)];
            for (int32_t col = 0; col < 5; ++col) {
                if ((bits & (1u << (4 - col))) != 0u) {
                    blend_px(rgb8, w, h, cx + col, y + r, c, 0.96f);
                }
            }
        }
        cx += 6;
    }
}

[[nodiscard]] math::Vec2 selection_anchor(const EditorDocument& doc) noexcept {
    const auto sel = doc.selection();
    const auto& sc = doc.scene();
    switch (sel.kind) {
        case SelectionKind::PlayerSpawn: return sc.player_spawn;
        case SelectionKind::Platform:
            if (sel.index < sc.platforms.size()) {
                const auto& p = sc.platforms[sel.index];
                return {(p.min_x + p.max_x) * 0.5f, (p.min_y + p.max_y) * 0.5f};
            }
            return {};
        case SelectionKind::Slope:
            if (sel.index < sc.slopes.size()) {
                return (sc.slopes[sel.index].a + sc.slopes[sel.index].b) * 0.5f;
            }
            return {};
        case SelectionKind::Pillar:
            if (sel.index < sc.pillars.size()) return {sc.pillars[sel.index].x, 0.45f};
            return {};
        case SelectionKind::Light:
            if (sel.index < sc.lights.size()) return {sc.lights[sel.index].pos.x, sc.lights[sel.index].pos.y};
            return {};
        case SelectionKind::Enemy:
            if (sel.index < sc.enemies.size()) return sc.enemies[sel.index].pos;
            return {};
        case SelectionKind::None:
            return {};
    }
    return {};
}

[[nodiscard]] art::MultiLayerSprite25D make_solid_sprite(uint32_t w, uint32_t h, float r, float g, float b, float metal, float rough) {
    art::MultiLayerSprite25D s{};
    s.resize(w, h);
    for (uint32_t y = 0u; y < h; ++y) {
        const float ny_f = (static_cast<float>(y) / static_cast<float>(std::max(1u, h - 1u)) - 0.5f) * -0.5f;
        for (uint32_t x = 0u; x < w; ++x) {
            const float nx_f = (static_cast<float>(x) / static_cast<float>(std::max(1u, w - 1u)) - 0.5f) * 1.1f;
            const float nz_f = std::sqrt(std::max(0.05f, 1.0f - nx_f * nx_f - ny_f * ny_f));
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
            const bool border = (x == 0u || x + 1u == w || y == 0u || y + 1u == h);
            const float shade = border ? 0.55f : (0.85f + 0.15f * nz_f);
            s.albedo_rgba[i] = {r * shade, g * shade, b * shade, 1.0f};
            s.normal_xyz[i] = {nx_f, ny_f, nz_f};
            s.drmo[i] = {0.5f, rough, metal, 1.0f};
            s.emissive_rgb[i] = {0.0f, 0.0f, 0.0f};
        }
    }
    return s;
}

} // namespace

EditorApp::EditorApp(EditorDocument doc, std::string scene_path)
    : doc_(std::move(doc))
    , scene_path_(std::move(scene_path))
    , placeholder_pillar_(make_solid_sprite(24u, 64u, 0.29f, 0.30f, 0.35f, 0.08f, 0.78f))
    , placeholder_stalker_(make_solid_sprite(20u, 32u, 0.46f, 0.28f, 0.60f, 0.31f, 0.47f))
    , placeholder_warden_(make_solid_sprite(26u, 40u, 0.58f, 0.34f, 0.24f, 0.71f, 0.35f)) {
    doc_.populate_physics_world(play_world_);
    play_hero_.pos = doc_.scene().player_spawn;
}

void EditorApp::set_viewport_world_height(float h) noexcept {
    if (std::isfinite(h)) {
        overlay_cfg_.viewport_world_height = std::clamp(h, 3.0f, 40.0f);
    }
}

math::Vec2 EditorApp::screen_to_world(float px, float py, uint32_t width, uint32_t height) const noexcept {
    const float fw = static_cast<float>(std::max(1u, width));
    const float fh = static_cast<float>(std::max(1u, height));
    const float world_h = std::max(0.5f, overlay_cfg_.viewport_world_height);
    const float ppm = fh / world_h;
    return {
        camera_pos_.x + (px - fw * 0.5f) / ppm,
        camera_pos_.y - (py - fh * 0.5f) / ppm
    };
}

math::Vec2 EditorApp::world_to_screen(math::Vec2 wp, uint32_t width, uint32_t height) const noexcept {
    const float fw = static_cast<float>(std::max(1u, width));
    const float fh = static_cast<float>(std::max(1u, height));
    const float world_h = std::max(0.5f, overlay_cfg_.viewport_world_height);
    const float ppm = fh / world_h;
    return {
        fw * 0.5f + (wp.x - camera_pos_.x) * ppm,
        fh * 0.5f - (wp.y - camera_pos_.y) * ppm
    };
}

std::vector<EditorButtonRect> EditorApp::layout_toolbar(uint32_t width) const {
    struct Spec { EditorActionId id; const char* label; int32_t w; };
    const std::array<Spec, 13> specs{{
        {EditorActionId::NewScene, "NEW", 36},
        {EditorActionId::LoadScene, "OPEN", 42},
        {EditorActionId::SaveScene, "SAVE", 42},
        {EditorActionId::Undo, "UNDO", 42},
        {EditorActionId::Redo, "REDO", 42},
        {EditorActionId::ToggleSnap, "SNAP", 42},
        {EditorActionId::AddPlatform, "+PLAT", 48},
        {EditorActionId::AddOneWay, "+1WAY", 48},
        {EditorActionId::AddLight, "+LGT", 42},
        {EditorActionId::AddEnemy, "+ENM", 42},
        {EditorActionId::Duplicate, "DUP", 36},
        {EditorActionId::Delete, "DEL", 36},
        {EditorActionId::TogglePlay, playing_ ? "STOP" : "PLAY", 46},
    }};
    std::vector<EditorButtonRect> buttons;
    buttons.reserve(specs.size());
    int32_t x = 6;
    const int32_t max_x = static_cast<int32_t>(width) - 6;
    for (const auto& s : specs) {
        if (x + s.w > max_x) break;
        buttons.push_back({s.id, x, 4, x + s.w, kToolbarHeight - 4, s.label});
        x += s.w + 4;
    }
    return buttons;
}

std::vector<HierarchyRow> EditorApp::layout_hierarchy(uint32_t height) const {
    std::vector<HierarchyRow> rows;
    const auto& sc = doc_.scene();
    int32_t y = kToolbarHeight + 22;
    const int32_t max_y = static_cast<int32_t>(height) - kStatusBarHeight - 18;
    constexpr int32_t kRowH = 15;

    auto push = [&](Selection sel, std::string label) {
        if (y + kRowH <= max_y) {
            rows.push_back({sel, y, y + kRowH - 1, std::move(label)});
            y += kRowH;
        }
    };

    push({SelectionKind::PlayerSpawn, 0u}, "HERO SPAWN");
    for (std::size_t i = 0u; i < sc.platforms.size(); ++i) {
        push({SelectionKind::Platform, i},
             std::string(sc.platforms[i].one_way ? "1WAY #" : "PLAT #") + std::to_string(i));
    }
    for (std::size_t i = 0u; i < sc.slopes.size(); ++i) {
        push({SelectionKind::Slope, i}, "SLOPE #" + std::to_string(i));
    }
    for (std::size_t i = 0u; i < sc.pillars.size(); ++i) {
        push({SelectionKind::Pillar, i}, "PILLAR #" + std::to_string(i));
    }
    for (std::size_t i = 0u; i < sc.lights.size(); ++i) {
        push({SelectionKind::Light, i}, "LIGHT #" + std::to_string(i));
    }
    for (std::size_t i = 0u; i < sc.enemies.size(); ++i) {
        const std::string tag = (sc.enemies[i].archetype == "armored_warden") ? "WARDEN" : "STALKER";
        push({SelectionKind::Enemy, i}, tag + " #" + std::to_string(i));
    }
    return rows;
}

bool EditorApp::is_in_viewport(float px, float py, uint32_t width, uint32_t height) const noexcept {
    const float left = (width >= 640u) ? static_cast<float>(kHierarchyWidth) : 0.0f;
    const float right = (overlay_cfg_.show_inspector && width >= 360u)
        ? static_cast<float>(static_cast<int32_t>(width) - kInspectorWidth)
        : static_cast<float>(width);
    const float top = static_cast<float>(kToolbarHeight);
    const float bottom = static_cast<float>(std::max(kToolbarHeight, static_cast<int32_t>(height) - kStatusBarHeight));
    return px >= left && px < right && py >= top && py < bottom;
}

bool EditorApp::execute_action(EditorActionId action) {
    switch (action) {
        case EditorActionId::None:
            return false;
        case EditorActionId::NewScene:
            set_playing(false);
            doc_ = EditorDocument::make_gothic_cathedral_sample();
            camera_pos_ = {0.0f, -0.3f};
            status_message_ = "New Gothic Cathedral scene";
            return true;
        case EditorActionId::SaveScene: {
            const auto res = doc_.save_to_file(scene_path_);
            status_message_ = res.has_value() ? ("Saved: " + scene_path_) : ("Save failed: " + res.error());
            return res.has_value();
        }
        case EditorActionId::LoadScene: {
            const auto res = doc_.load_from_file(scene_path_);
            if (res.has_value()) {
                set_playing(false);
                status_message_ = "Loaded: " + scene_path_;
                return true;
            }
            status_message_ = "Load failed: " + res.error();
            return false;
        }
        case EditorActionId::Undo: {
            const bool ok = doc_.undo();
            status_message_ = ok ? ("Undo: " + std::string(doc_.last_action_label())) : "Nothing to undo";
            return ok;
        }
        case EditorActionId::Redo: {
            const bool ok = doc_.redo();
            status_message_ = ok ? ("Redo: " + std::string(doc_.last_action_label())) : "Nothing to redo";
            return ok;
        }
        case EditorActionId::ToggleSnap:
            doc_.set_snap_enabled(!doc_.snap_enabled());
            status_message_ = doc_.snap_enabled() ? "Grid snap ON" : "Grid snap OFF";
            return true;
        case EditorActionId::ToggleGrid:
            overlay_cfg_.show_grid = !overlay_cfg_.show_grid;
            status_message_ = overlay_cfg_.show_grid ? "Grid visible" : "Grid hidden";
            return true;
        case EditorActionId::TogglePlay:
            set_playing(!playing_);
            return true;
        case EditorActionId::AddPlatform: {
            const math::Vec2 c = doc_.snap_point(camera_pos_);
            const std::size_t idx = doc_.add_platform({c.x - 1.5f, c.y - 0.15f, c.x + 1.5f, c.y + 0.15f, false});
            doc_.select({SelectionKind::Platform, idx});
            status_message_ = "Added solid platform #" + std::to_string(idx);
            return true;
        }
        case EditorActionId::AddOneWay: {
            const math::Vec2 c = doc_.snap_point(camera_pos_);
            const std::size_t idx = doc_.add_platform({c.x - 1.5f, c.y - 0.12f, c.x + 1.5f, c.y + 0.12f, true});
            doc_.select({SelectionKind::Platform, idx});
            status_message_ = "Added one-way balcony #" + std::to_string(idx);
            return true;
        }
        case EditorActionId::AddLight: {
            const math::Vec2 c = doc_.snap_point(camera_pos_);
            const std::size_t idx = doc_.add_light({{c.x, c.y, 1.5f}, {1.0f, 0.72f, 0.35f}, 3.2f, 6.5f});
            doc_.select({SelectionKind::Light, idx});
            status_message_ = "Added point light #" + std::to_string(idx);
            return true;
        }
        case EditorActionId::AddEnemy: {
            const math::Vec2 c = doc_.snap_point(camera_pos_);
            const std::size_t idx = doc_.add_enemy({"shadow_stalker", c, 2.0f});
            doc_.select({SelectionKind::Enemy, idx});
            status_message_ = "Added enemy #" + std::to_string(idx);
            return true;
        }
        case EditorActionId::Duplicate: {
            const bool ok = doc_.duplicate_selected({0.5f, 0.25f});
            status_message_ = ok ? "Duplicated selection" : "Cannot duplicate selection";
            return ok;
        }
        case EditorActionId::Delete: {
            const bool ok = doc_.delete_selected();
            status_message_ = ok ? "Deleted selection" : "Cannot delete selection";
            return ok;
        }
        case EditorActionId::ZoomIn:
            set_viewport_world_height(overlay_cfg_.viewport_world_height * 0.85f);
            status_message_ = "Zoomed in";
            return true;
        case EditorActionId::ZoomOut:
            set_viewport_world_height(overlay_cfg_.viewport_world_height * 1.18f);
            status_message_ = "Zoomed out";
            return true;
        case EditorActionId::ResetCamera:
            camera_pos_ = {0.0f, -0.3f};
            overlay_cfg_.viewport_world_height = 10.0f;
            status_message_ = "Camera reset";
            return true;
    }
    return false;
}

void EditorApp::set_playing(bool play) {
    if (play == playing_) return;
    playing_ = play;
    if (playing_) {
        cancel_active_drag();
        play_world_ = physics::PhysicsWorld2D{};
        doc_.populate_physics_world(play_world_);
        play_hero_ = physics::CharacterState2D{};
        play_hero_.pos = doc_.scene().player_spawn;
        sim_accum_ = 0.0f;
        status_message_ = "Play-in-Editor (120 Hz)";
    } else {
        status_message_ = "Returned to Edit mode";
    }
}

bool EditorApp::on_pointer_down(float px, float py, int button, uint32_t width, uint32_t height) {
    // Toolbar click
    if (button == 0 && py >= 0.0f && py < static_cast<float>(kToolbarHeight)) {
        for (const auto& b : layout_toolbar(width)) {
            if (px >= static_cast<float>(b.x0) && px <= static_cast<float>(b.x1) &&
                py >= static_cast<float>(b.y0) && py <= static_cast<float>(b.y1)) {
                return execute_action(b.action);
            }
        }
        return false;
    }

    // Hierarchy panel click
    if (button == 0 && width >= 640u && px >= 0.0f && px < static_cast<float>(kHierarchyWidth)) {
        for (const auto& row : layout_hierarchy(height)) {
            if (py >= static_cast<float>(row.y0) && py <= static_cast<float>(row.y1)) {
                doc_.select(row.selection);
                status_message_ = "Selected: " + row.label;
                return true;
            }
        }
        return false;
    }

    if (!is_in_viewport(px, py, width, height)) {
        return false;
    }

    // Middle or right mouse (or Pan tool) pans camera
    if (button == 1 || button == 2 || (button == 0 && tool_ == EditorTool::Pan)) {
        panning_ = true;
        drag_last_px_ = {px, py};
        drag_start_cam_ = camera_pos_;
        return true;
    }

    if (button != 0 || playing_) {
        return false;
    }

    const math::Vec2 world = screen_to_world(px, py, width, height);
    if (tool_ == EditorTool::AddPlatform) {
        const math::Vec2 p = doc_.snap_point(world);
        doc_.select({SelectionKind::Platform, doc_.add_platform({p.x - 1.5f, p.y - 0.15f, p.x + 1.5f, p.y + 0.15f, false})});
        status_message_ = "Placed solid platform";
        return true;
    }
    if (tool_ == EditorTool::AddOneWay) {
        const math::Vec2 p = doc_.snap_point(world);
        doc_.select({SelectionKind::Platform, doc_.add_platform({p.x - 1.5f, p.y - 0.12f, p.x + 1.5f, p.y + 0.12f, true})});
        status_message_ = "Placed one-way balcony";
        return true;
    }
    if (tool_ == EditorTool::AddLight) {
        const math::Vec2 p = doc_.snap_point(world);
        doc_.select({SelectionKind::Light, doc_.add_light({{p.x, p.y, 1.5f}, {1.0f, 0.72f, 0.35f}, 3.2f, 6.5f})});
        status_message_ = "Placed point light";
        return true;
    }
    if (tool_ == EditorTool::AddEnemy) {
        const math::Vec2 p = doc_.snap_point(world);
        doc_.select({SelectionKind::Enemy, doc_.add_enemy({"shadow_stalker", p, 2.0f})});
        status_message_ = "Placed enemy";
        return true;
    }

    const Selection hit = doc_.pick_at(world, 0.65f);
    doc_.select(hit);
    if (hit.valid()) {
        dragging_gizmo_ = true;
        drag_offset_world_ = selection_anchor(doc_) - world;
        (void)doc_.begin_transaction("Drag Gizmo");
        status_message_ = "Dragging entity";
        return true;
    }
    status_message_ = "Cleared selection";
    return false;
}

bool EditorApp::on_pointer_move(float px, float py, uint32_t width, uint32_t height) {
    if (panning_) {
        const float fh = static_cast<float>(std::max(1u, height));
        const float ppm = fh / std::max(0.5f, overlay_cfg_.viewport_world_height);
        camera_pos_.x = drag_start_cam_.x - (px - drag_last_px_.x) / ppm;
        camera_pos_.y = drag_start_cam_.y + (py - drag_last_px_.y) / ppm;
        return true;
    }
    if (dragging_gizmo_ && doc_.selection().valid()) {
        const math::Vec2 world = screen_to_world(px, py, width, height);
        return doc_.move_selected(world + drag_offset_world_);
    }
    return false;
}

bool EditorApp::on_pointer_up(int button) {
    if ((button == 1 || button == 2 || button == 0) && panning_) {
        panning_ = false;
        return true;
    }
    if (button == 0 && dragging_gizmo_) {
        dragging_gizmo_ = false;
        doc_.end_transaction();
        status_message_ = "Moved entity";
        return true;
    }
    return false;
}

void EditorApp::cancel_active_drag() {
    panning_ = false;
    if (dragging_gizmo_) {
        dragging_gizmo_ = false;
        (void)doc_.cancel_transaction();
        status_message_ = "Cancelled drag";
    }
}

void EditorApp::on_wheel(float delta_y) {
    if (!std::isfinite(delta_y) || std::fabs(delta_y) < 1e-4f) return;
    const float factor = (delta_y > 0.0f) ? 0.90f : 1.11f;
    set_viewport_world_height(overlay_cfg_.viewport_world_height * factor);
}

bool EditorApp::on_key(char key_ascii, bool ctrl_held) {
    const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(key_ascii)));
    if (ctrl_held) {
        if (lower == 's') return execute_action(EditorActionId::SaveScene);
        if (lower == 'z') return execute_action(EditorActionId::Undo);
        if (lower == 'y') return execute_action(EditorActionId::Redo);
        if (lower == 'd') return execute_action(EditorActionId::Duplicate);
        if (lower == 'o') return execute_action(EditorActionId::LoadScene);
    }
    if (key_ascii == 27) { // ESC
        if (dragging_gizmo_) {
            cancel_active_drag();
            return true;
        }
        tool_ = EditorTool::SelectMove;
        return true;
    }
    if (lower == 'x' || key_ascii == 127) {
        return execute_action(EditorActionId::Delete);
    }
    if (lower == ' ') {
        return execute_action(EditorActionId::TogglePlay);
    }
    if (lower == '+' || lower == '=') {
        return execute_action(EditorActionId::ZoomIn);
    }
    if (lower == '-') {
        return execute_action(EditorActionId::ZoomOut);
    }
    if (lower == '0') {
        return execute_action(EditorActionId::ResetCamera);
    }
    return EditorOverlay::handle_shortcut(doc_, key_ascii);
}

void EditorApp::step_simulation(float dt, const physics::CharacterInput& input) {
    if (!playing_ || !std::isfinite(dt) || dt <= 0.0f) return;
    constexpr float kFixedDt = 1.0f / 120.0f;
    sim_accum_ = std::min(sim_accum_ + dt, 0.1f);
    while (sim_accum_ >= kFixedDt) {
        play_world_.step_character(play_hero_, input, doc_.scene().tuning, kFixedDt);
        sim_accum_ -= kFixedDt;
    }
}

void EditorApp::composite_chrome_rgb8(std::span<uint8_t> rgb8, uint32_t width, uint32_t height) const {
    const int32_t w = static_cast<int32_t>(width);
    const int32_t h = static_cast<int32_t>(height);
    if (w < 320 || h < 200 || rgb8.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3u) {
        return;
    }

    // 1. Top interactive toolbar
    fill_rect(rgb8, w, h, 0, 0, w - 1, kToolbarHeight - 1, {20u, 22u, 30u}, 0.96f);
    for (int32_t x = 0; x < w; ++x) {
        blend_px(rgb8, w, h, x, kToolbarHeight - 1, {72u, 96u, 132u}, 0.95f);
    }
    for (const auto& b : layout_toolbar(width)) {
        const bool is_play_on = (b.action == EditorActionId::TogglePlay && playing_);
        const bool is_snap_on = (b.action == EditorActionId::ToggleSnap && doc_.snap_enabled());
        const Rgb8 bg = is_play_on ? Rgb8{135u, 42u, 48u}
                      : is_snap_on ? Rgb8{38u, 92u, 118u}
                                   : Rgb8{42u, 48u, 64u};
        fill_rect(rgb8, w, h, b.x0, b.y0, b.x1, b.y1, bg, 0.96f);
        draw_border(rgb8, w, h, b.x0, b.y0, b.x1, b.y1, {96u, 120u, 158u}, 0.90f);
        draw_text(rgb8, w, h, b.x0 + 5, b.y0 + 6, b.label, {236u, 240u, 248u});
    }

    // 2. Left Hierarchy Panel
    if (width >= 640u) {
        const int32_t hy0 = kToolbarHeight;
        const int32_t hy1 = h - kStatusBarHeight - 1;
        fill_rect(rgb8, w, h, 0, hy0, kHierarchyWidth - 1, hy1, {16u, 18u, 26u}, 0.92f);
        draw_border(rgb8, w, h, 0, hy0, kHierarchyWidth - 1, hy1, {70u, 88u, 122u}, 0.90f);
        draw_text(rgb8, w, h, 8, hy0 + 7, "HIERARCHY", {176u, 206u, 250u});
        for (const auto& row : layout_hierarchy(height)) {
            const bool selected = (row.selection == doc_.selection());
            if (selected) {
                fill_rect(rgb8, w, h, 4, row.y0, kHierarchyWidth - 5, row.y1, {28u, 96u, 130u}, 0.92f);
            }
            const Rgb8 fg = selected ? Rgb8{255u, 255u, 255u} : Rgb8{192u, 202u, 218u};
            draw_text(rgb8, w, h, 10, row.y0 + 3, row.label, fg);
        }
    }

    // 3. Play-in-Editor hero marker
    if (playing_) {
        const math::Vec2 hs = world_to_screen(play_hero_.pos, width, height);
        const int32_t hx = static_cast<int32_t>(std::lround(hs.x));
        const int32_t hy = static_cast<int32_t>(std::lround(hs.y));
        draw_border(rgb8, w, h, hx - 12, hy - 22, hx + 12, hy + 22, {80u, 255u, 155u}, 0.95f);
        draw_text(rgb8, w, h, hx - 14, hy - 32, "HERO", {120u, 255u, 180u});
    }

    // 4. Bottom Status Bar
    const int32_t sy0 = h - kStatusBarHeight;
    fill_rect(rgb8, w, h, 0, sy0, w - 1, h - 1, {14u, 16u, 22u}, 0.96f);
    for (int32_t x = 0; x < w; ++x) {
        blend_px(rgb8, w, h, x, sy0, {68u, 88u, 120u}, 0.95f);
    }
    std::array<char, 160> buf{};
    std::snprintf(buf.data(), buf.size(),
                  "%s | %s | UNDO:%zu REDO:%zu | ZOOM:%.1fM | %s",
                  doc_.scene().name.c_str(),
                  doc_.dirty() ? "MOD*" : "SAVED",
                  doc_.undo_depth(),
                  doc_.redo_depth(),
                  static_cast<double>(overlay_cfg_.viewport_world_height),
                  status_message_.c_str());
    draw_text(rgb8, w, h, 8, sy0 + 7, buf.data(), {212u, 224u, 240u});
}

void EditorApp::render_to_rgb8(
    rhi::IRenderBackend& backend,
    std::span<uint8_t> out_rgb8,
    uint32_t width,
    uint32_t height,
    float time_sec) {
    rhi::RenderScene25D scene = doc_.build_preview_scene(
        nullptr, {}, placeholder_pillar_, placeholder_stalker_, placeholder_warden_, time_sec);
    scene.camera_pos = camera_pos_;
    scene.viewport_world_height = overlay_cfg_.viewport_world_height;
    backend.render_frame(scene);

    const std::span<const uint8_t> src = backend.framebuffer_rgb8();
    const std::size_t expected = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u;
    if (out_rgb8.size() >= expected && src.size() >= expected) {
        std::copy_n(src.data(), expected, out_rgb8.data());
    }
    EditorOverlay::composite_rgb8(out_rgb8, width, height, doc_, camera_pos_, overlay_cfg_, time_sec);
    composite_chrome_rgb8(out_rgb8, width, height);
}

} // namespace umbra::editor
