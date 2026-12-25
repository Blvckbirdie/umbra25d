#include "umbra/ui/UiSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <sstream>
#include <string>

namespace umbra::ui {

namespace {

bool find_region_xywh_p33(
    const std::string& json_text,
    const std::string& key,
    float& out_x,
    float& out_y,
    float& out_w,
    float& out_h) {
    const std::string needle = "\"" + key + "\"";
    const std::size_t kpos = json_text.find(needle);
    if (kpos == std::string::npos) {
        return false;
    }
    const std::size_t brace = json_text.find('{', kpos + needle.size());
    const std::size_t close = json_text.find('}', brace == std::string::npos ? kpos : brace);
    if (brace == std::string::npos || close == std::string::npos) {
        return false;
    }
    const std::string block = json_text.substr(brace, close - brace + 1u);
    auto read_num = [&](const char* field, float& dst) -> bool {
        const std::string fn = std::string("\"") + field + "\"";
        const std::size_t fp = block.find(fn);
        if (fp == std::string::npos) return false;
        const std::size_t col = block.find(':', fp + fn.size());
        if (col == std::string::npos) return false;
        std::size_t p = col + 1u;
        while (p < block.size() && (block[p] == ' ' || block[p] == '\t' || block[p] == '\n' || block[p] == '\r')) {
            ++p;
        }
        std::uint64_t acc = 0u;
        bool any = false;
        while (p < block.size() && block[p] >= '0' && block[p] <= '9') {
            acc = acc * 10u + static_cast<std::uint64_t>(block[p] - '0');
            any = true;
            ++p;
        }
        if (!any) return false;
        dst = static_cast<float>(acc);
        return true;
    };
    return read_num("x", out_x) && read_num("y", out_y) && read_num("w", out_w) && read_num("h", out_h);
}

[[nodiscard]] math::Vec4 hero_aura_for_p33(HeroId id) noexcept {
    switch (id) {
        case HeroId::Alaric:   return {0.90f, 0.18f, 0.24f, 1.0f}; // crimson
        case HeroId::Roderick: return {0.18f, 0.49f, 0.90f, 1.0f}; // steel blue
        case HeroId::Morgana:  return {0.55f, 0.18f, 0.90f, 1.0f}; // violet
        case HeroId::Calenor:  return {0.18f, 0.90f, 0.48f, 1.0f}; // emerald
        case HeroId::Borin:    return {0.90f, 0.72f, 0.18f, 1.0f}; // amber
    }
    return {0.90f, 0.18f, 0.24f, 1.0f};
}

[[nodiscard]] std::string_view hero_name_key_p33(HeroId id) noexcept {
    switch (id) {
        case HeroId::Alaric:   return "heroi.alaric.nome";
        case HeroId::Roderick: return "heroi.roderick.nome";
        case HeroId::Morgana:  return "heroi.morgana.nome";
        case HeroId::Calenor:  return "heroi.calenor.nome";
        case HeroId::Borin:    return "heroi.borin.nome";
    }
    return "heroi.alaric.nome";
}

[[nodiscard]] std::string_view hero_role_key_p33(HeroId id) noexcept {
    switch (id) {
        case HeroId::Alaric:   return "heroi.alaric.titulo";
        case HeroId::Roderick: return "heroi.roderick.titulo";
        case HeroId::Morgana:  return "heroi.morgana.titulo";
        case HeroId::Calenor:  return "heroi.calenor.titulo";
        case HeroId::Borin:    return "heroi.borin.titulo";
    }
    return "heroi.alaric.titulo";
}

[[nodiscard]] std::string format_mmss_p33(float elapsed_sec) {
    const int total = std::max(0, static_cast<int>(elapsed_sec));
    const int mins = total / 60;
    const int secs = total % 60;
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
    return std::string(buf);
}

void emit_atlas_quad_logical(
    rhi::RenderScene25D* scene,
    const UiViewport& vp,
    const art::FlipbookAtlas* atlas,
    const input::LogicalRect& rect,
    const art::UvRect& uv,
    const math::Vec4& tint,
    float z_layer,
    bool flip_x = false) {
    if (scene == nullptr || atlas == nullptr || !atlas->valid()) {
        return;
    }
    if (rect.w <= 0.0f || rect.h <= 0.0f || vp.logical_w <= 0.0f || vp.logical_h <= 0.0f) {
        return;
    }
    const float world_h = std::max(scene->viewport_world_height, 0.5f);
    const float aspect = vp.logical_w / vp.logical_h;
    const float world_w = world_h * aspect;
    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;

    rhi::SpriteDrawCmd cmd{};
    cmd.atlas = atlas;
    cmd.uv_rect = uv;
    cmd.world_pos = {
        scene->camera_pos.x + (cx / vp.logical_w - 0.5f) * world_w,
        scene->camera_pos.y + (0.5f - cy / vp.logical_h) * world_h
    };
    cmd.world_size = {
        (rect.w / vp.logical_w) * world_w,
        (rect.h / vp.logical_h) * world_h
    };
    cmd.pivot = {0.5f, 0.5f};
    cmd.z_layer = z_layer;
    cmd.flip_x = flip_x;
    cmd.alpha = tint.w;
    cmd.tint = tint;
    scene->sprites.push_back(cmd);
}

void draw_thick_line_segment(
    rhi::RenderScene25D* scene,
    const UiViewport& vp,
    const art::FlipbookAtlas* white_atlas,
    const art::UvRect& white_uv,
    float x0,
    float y0,
    float x1,
    float y1,
    float thickness,
    const math::Vec4& color,
    float z_layer) {
    if (scene == nullptr || white_atlas == nullptr || !white_atlas->valid()) {
        return;
    }
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::hypot(dx, dy);
    if (len < 1.0f) {
        return;
    }
    const int steps = std::max(4, static_cast<int>(len / std::max(6.0f, thickness * 1.15f)));
    const float sz = thickness * 1.35f;
    for (int i = 0; i <= steps; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(steps);
        const float cx = x0 + dx * u;
        const float cy = y0 + dy * u;
        emit_atlas_quad_logical(scene, vp, white_atlas, {cx - sz * 0.5f, cy - sz * 0.5f, sz, sz}, white_uv, color, z_layer);
    }
}

} // namespace

std::expected<void, std::string> UiP33Atlas::load_from_files(
    const std::string& png_path,
    const std::string& json_path) {
    auto loaded = art::load_flipbook_atlas_png(png_path);
    if (!loaded) {
        return std::unexpected("ui_p33_atlas png decode failed: " + loaded.error());
    }
    if (loaded->width > art::kMaxFlipbookAtlasDimension || loaded->height > art::kMaxFlipbookAtlasDimension) {
        return std::unexpected("ui_p33_atlas exceeds 2048x2048 budget");
    }
    std::ifstream ifs(json_path);
    if (!ifs.is_open()) {
        return std::unexpected("ui_p33_atlas json open failed: " + json_path);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string json = oss.str();

    const float aw = static_cast<float>(std::max(loaded->width, 1u));
    const float ah = static_cast<float>(std::max(loaded->height, 1u));

    auto load_uv = [&](const std::string& name, art::UvRect& dst) -> bool {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        if (!find_region_xywh_p33(json, name, x, y, w, h)) {
            return false;
        }
        dst = {x / aw, y / ah, w / aw, h / ah};
        return true;
    };

    atlas = std::move(*loaded);
    if (!load_uv("portrait_morgana", uv_portrait_morgana) ||
        !load_uv("portrait_calenor", uv_portrait_calenor) ||
        !load_uv("portrait_borin", uv_portrait_borin) ||
        !load_uv("threshold_arch_painted", uv_threshold_arch) ||
        !load_uv("portrait_ring_hollow", uv_portrait_ring_hollow) ||
        !load_uv("aura_flame_strip", uv_aura_flame) ||
        !load_uv("slash_ribbon_arc", uv_slash_ribbon) ||
        !load_uv("ground_shadow", uv_ground_shadow) ||
        !load_uv("buff_atk", uv_buff_atk) ||
        !load_uv("buff_def", uv_buff_def) ||
        !load_uv("buff_spd", uv_buff_spd) ||
        !load_uv("threat_arrow", uv_threat_arrow) ||
        !load_uv("white", uv_white)) {
        return std::unexpected("ui_p33_atlas missing required region(s) in " + json_path);
    }
    return {};
}

bool UiP33Atlas::dedicated_portrait_for(
    std::uint8_t hero_idx,
    const UiP32Atlas* p32,
    const art::FlipbookAtlas*& out_atlas,
    art::UvRect& out_uv) const noexcept {
    switch (hero_idx) {
        case 0u:
            if (p32 == nullptr || !p32->valid()) return false;
            out_atlas = &p32->atlas;
            out_uv = p32->uv_portrait_alaric;
            return true;
        case 1u:
            if (p32 == nullptr || !p32->valid()) return false;
            out_atlas = &p32->atlas;
            out_uv = p32->uv_portrait_roderick;
            return true;
        case 2u:
            out_atlas = &atlas;
            out_uv = uv_portrait_morgana;
            return valid();
        case 3u:
            out_atlas = &atlas;
            out_uv = uv_portrait_calenor;
            return valid();
        case 4u:
            out_atlas = &atlas;
            out_uv = uv_portrait_borin;
            return valid();
        default:
            return false;
    }
}

void UiContext::emit_p33_quad(
    const input::LogicalRect& rect,
    const art::UvRect& uv,
    const math::Vec4& tint,
    float z_layer) {
    emit_atlas_quad_logical(scene_, vp_, p33_atlas_ != nullptr ? &p33_atlas_->atlas : nullptr, rect, uv, tint, z_layer);
}

void UiContext::draw_parallax_gothic_stage(
    float camera_x,
    float camera_y,
    float time_sec,
    const ParallaxRig& rig,
    const math::Vec4& key_light) {
    const float w = vp_.logical_w;
    const float h = vp_.logical_h;
    const float ground_y = h * 0.80f;

    // Plane 0: Far sky & cathedral backdrop drifting slowly (0.15x)
    const math::Vec2 off0 = rig.offset_for(0, camera_x, camera_y);
    if (menu_bg_ != nullptr && menu_bg_->valid()) {
        const float overscan_w = w * 1.32f;
        const float overscan_h = h * 1.18f;
        const float shift_x = std::fmod(off0.x, w * 0.24f) - w * 0.16f;
        const float shift_y = std::clamp(off0.y, -48.0f, 48.0f) - h * 0.08f;
        emit_atlas_quad_logical(
            scene_, vp_, menu_bg_,
            {shift_x, shift_y, overscan_w, overscan_h},
            {0.0f, 0.0f, 1.0f, 1.0f},
            rig.planes[0].tint,
            7.02f);
    } else {
        solid_rect({0.0f, 0.0f, w, h}, {0.05f, 0.04f, 0.07f, 1.0f}, 7.02f);
    }

    // Subtle atmospheric haze & moonlight key bloom behind arches
    const float pulse = 0.85f + 0.15f * std::sin(time_sec * 1.2f);
    if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
        emit_p33_quad(
            {w * 0.18f + off0.x * 0.4f, h * 0.04f, w * 0.64f, h * 0.62f},
            p33_atlas_->uv_aura_flame,
            {key_light.x * 0.55f, key_light.y * 0.55f, key_light.z * 0.65f, 0.16f * pulse},
            7.05f);

        // Plane 1: Mid-ground gothic silhouettes (0.42x)
        const math::Vec2 off1 = rig.offset_for(1, camera_x, camera_y);
        const float spacing1 = 420.0f;
        for (int i = -1; i <= 6; ++i) {
            const float px = static_cast<float>(i) * spacing1 + std::fmod(off1.x, spacing1);
            const float arch_w = 240.0f;
            const float arch_h = 460.0f;
            emit_p33_quad(
                {px, ground_y - arch_h + off1.y * 0.25f, arch_w, arch_h},
                p33_atlas_->uv_threshold_arch,
                {0.26f, 0.24f, 0.32f, 0.58f},
                7.10f);
        }
    }

    // Plane 2: Near stone pillars & mist band (0.72x) — deep obsidian silhouettes
    const math::Vec2 off2 = rig.offset_for(2, camera_x, camera_y);
    const float spacing2 = 640.0f;
    for (int i = -1; i <= 4; ++i) {
        const float px = static_cast<float>(i) * spacing2 + std::fmod(off2.x, spacing2) + 140.0f;
        emit_p33_quad({px, 0.0f, 54.0f, ground_y + 18.0f}, p33_atlas_->uv_white, {0.015f, 0.012f, 0.022f, 0.62f}, 7.18f);
        emit_p33_quad({px - 8.0f, ground_y - 22.0f, 70.0f, 24.0f}, p33_atlas_->uv_white, {0.025f, 0.020f, 0.032f, 0.72f}, 7.19f);
    }

    // Perspective stone floor strip (Plane 3 playfield anchor) — rich dark stone
    emit_p33_quad({0.0f, ground_y - 4.0f, w, 5.0f}, p33_atlas_->uv_white, {0.22f, 0.17f, 0.15f, 0.75f}, 7.22f);
    emit_p33_quad({0.0f, ground_y, w, h - ground_y}, p33_atlas_->uv_white, {0.018f, 0.014f, 0.024f, 0.88f}, 7.23f);
    const math::Vec2 off3 = rig.offset_for(3, camera_x, camera_y);
    const float tile_step = 180.0f;
    for (int i = -1; i <= 13; ++i) {
        const float tx = static_cast<float>(i) * tile_step + std::fmod(off3.x, tile_step);
        emit_p33_quad({tx, ground_y + 2.0f, 2.5f, h - ground_y}, p33_atlas_->uv_white, {0.09f, 0.07f, 0.11f, 0.45f}, 7.24f);
        emit_p33_quad({tx - 38.0f, ground_y + 42.0f, 110.0f, 2.0f}, p33_atlas_->uv_white, {0.10f, 0.08f, 0.12f, 0.34f}, 7.24f);
    }
    emit_p33_quad({0.0f, ground_y + 18.0f, w, h - ground_y}, p33_atlas_->uv_white, {0.008f, 0.006f, 0.012f, 0.42f}, 7.25f);

    // Floating embers drifting diagonally in depth
    for (int i = 0; i < 14; ++i) {
        const float fi = static_cast<float>(i);
        const float ex = std::fmod(fi * 173.0f + time_sec * (24.0f + fi * 2.1f) + off2.x * 0.5f + w * 4.0f, w);
        const float ey = std::fmod(h - (fi * 83.0f + time_sec * (38.0f + fi * 3.0f)) + h * 4.0f, h * 0.85f);
        const float sz = 4.0f + std::fmod(fi, 4.0f);
        const float a = 0.28f + 0.38f * (0.5f + 0.5f * std::sin(time_sec * 3.0f + fi));
        solid_rect({ex, ey, sz, sz}, {key_light.x, std::min(1.0f, key_light.y + 0.35f), 0.30f, a}, 7.28f);
    }
}

void UiContext::draw_hero_actor_25d(
    HeroId hero,
    float feet_x,
    float feet_y,
    float height_above_ground_m,
    float scale_px,
    float time_sec,
    bool draw_slash,
    float slash_progress,
    bool draw_dash_trail,
    float dash_intensity,
    float facing_dir,
    float z_layer) {
    if (p32_atlas_ == nullptr || !p32_atlas_->valid() || p33_atlas_ == nullptr || !p33_atlas_->valid()) {
        return;
    }
    const math::Vec4 aura = hero_aura_for_p33(hero);
    const float lift_px = height_above_ground_m * 92.0f;
    const float breath_y = std::sin(time_sec * 3.4f) * 6.0f;
    const float body_h = scale_px;
    const float body_w = scale_px * 0.74f;
    const float draw_x = feet_x - body_w * 0.5f;
    const float draw_y = feet_y - body_h - lift_px + breath_y;
    const bool flip = facing_dir < 0.0f;

    // 1. Ground shadow projected on floor (shrinks & fades as character jumps/dashes higher)
    const GroundShadowState sh = GroundShadowState::compute(height_above_ground_m, body_w * 0.78f, body_w * 0.20f, 0.82f);
    emit_p33_quad(
        {feet_x - sh.width_px * 0.5f, feet_y - sh.height_px * 0.45f, sh.width_px, sh.height_px},
        p33_atlas_->uv_ground_shadow,
        {1.0f, 1.0f, 1.0f, sh.alpha},
        z_layer - 0.14f);

    // 2. Pulsing billowing flame aura tongues behind character
    const float pulse = 0.90f + 0.18f * std::sin(time_sec * 6.2f);
    const float sway = std::sin(time_sec * 4.5f) * 10.0f;
    emit_p33_quad(
        {feet_x - body_w * 0.62f * pulse + sway, draw_y - body_h * 0.18f, body_w * 1.24f * pulse, body_h * 1.28f},
        p33_atlas_->uv_aura_flame,
        {aura.x, aura.y, aura.z, 0.68f},
        z_layer - 0.08f);
    emit_p33_quad(
        {feet_x - body_w * 0.38f - sway * 0.7f, draw_y - body_h * 0.08f, body_w * 0.76f, body_h * 1.08f},
        p33_atlas_->uv_aura_flame,
        {std::min(1.0f, aura.x + 0.28f), std::min(1.0f, aura.y + 0.24f), std::min(1.0f, aura.z + 0.22f), 0.45f},
        z_layer - 0.06f);

    const art::UvRect hero_uv = (hero == HeroId::Roderick) ? p32_atlas_->uv_hero_roderick : p32_atlas_->uv_hero_alaric;
    const math::Vec4 body_tint = (hero == HeroId::Alaric || hero == HeroId::Roderick)
        ? math::Vec4{1.0f, 1.0f, 1.0f, 1.0f}
        : math::Vec4{0.62f + aura.x * 0.38f, 0.62f + aura.y * 0.38f, 0.62f + aura.z * 0.38f, 1.0f};

    // 3. Optional dash afterimage ghosts
    if (draw_dash_trail && dash_intensity > 0.02f) {
        DashTrailState trail{};
        trail.facing_dir = facing_dir;
        const auto samples = trail.compute_samples(feet_x, feet_y, dash_intensity);
        for (const auto& s : samples) {
            const float gw = body_w * s.scale;
            const float gh = body_h * s.scale;
            emit_atlas_quad_logical(
                scene_, vp_, &p32_atlas_->atlas,
                {s.x - gw * 0.5f, s.y - gh - lift_px + breath_y, gw, gh},
                hero_uv,
                {aura.x * 0.85f + 0.15f, aura.y * 0.85f + 0.15f, aura.z * 0.85f + 0.15f, s.alpha},
                z_layer - 0.04f,
                flip);
        }
    }

    // 4. Hero silhouette
    emit_atlas_quad_logical(scene_, vp_, &p32_atlas_->atlas, {draw_x, draw_y, body_w, body_h}, hero_uv, body_tint, z_layer, flip);

    // 5. Optional sweeping crescent weapon slash ribbon (Demon Slayer energy arc)
    if (draw_slash && slash_progress > 0.0f && slash_progress < 1.0f) {
        const float sa = std::sin(slash_progress * std::numbers::pi_v<float>);
        const float sw = body_w * (1.25f + 0.30f * slash_progress);
        const float sh_arc = body_h * 0.82f;
        const float sx = feet_x + facing_dir * body_w * 0.18f - sw * 0.32f;
        const float sy = draw_y + body_h * 0.06f;
        emit_atlas_quad_logical(
            scene_, vp_, &p33_atlas_->atlas,
            {sx, sy, sw, sh_arc},
            p33_atlas_->uv_slash_ribbon,
            {std::min(1.0f, aura.x + 0.30f), std::min(1.0f, aura.y + 0.28f), std::min(1.0f, aura.z + 0.25f), sa * 0.92f},
            z_layer + 0.12f,
            flip);
    }
}

void UiContext::draw_painted_threshold_arch(
    float logical_x,
    float ground_y,
    float arch_scale,
    bool go_active,
    float time_sec,
    const math::Vec4& accent,
    float z_layer) {
    if (p33_atlas_ == nullptr || !p33_atlas_->valid()) {
        draw_room_threshold_arch(logical_x, go_active, accent);
        return;
    }
    const float arch_w = 340.0f * arch_scale;
    const float arch_h = 430.0f * arch_scale;
    const float ax = logical_x - arch_w * 0.5f;
    const float ay = ground_y - arch_h + 18.0f * arch_scale;

    const float glow = 0.72f + 0.28f * std::sin(time_sec * 3.0f);
    emit_p33_quad(
        {ax + arch_w * 0.24f, ay + arch_h * 0.28f, arch_w * 0.52f, arch_h * 0.70f},
        p33_atlas_->uv_aura_flame,
        {accent.x, accent.y, accent.z, go_active ? 0.42f * glow : 0.14f},
        z_layer - 0.10f);

    emit_p33_quad({ax, ay, arch_w, arch_h}, p33_atlas_->uv_threshold_arch, {1.0f, 1.0f, 1.0f, 1.0f}, z_layer);

    if (go_active && p32_atlas_ != nullptr && p32_atlas_->valid()) {
        const float bob = std::sin(time_sec * 6.5f) * 14.0f;
        const float pulse = 0.94f + 0.14f * std::sin(time_sec * 6.5f);
        const float gw = 172.0f * pulse;
        const float gh = 92.0f * pulse;
        emit_p32_quad(
            {std::min(vp_.logical_w - gw - 52.0f, logical_x - gw * 0.5f + bob), ground_y - arch_h * 0.55f - gh * 0.5f, gw, gh},
            p32_atlas_->uv_go_arrow,
            {1.0f, 1.0f, 1.0f, 0.96f},
            z_layer + 0.60f);
    }
}

void UiContext::draw_combat_hud_p33(
    const SliceHudData& hud,
    const input::VirtualTouchPad* touch_pad,
    bool force_show_touch,
    std::uint8_t profile_portrait_id,
    std::uint32_t player_level,
    std::uint32_t stage_number,
    float elapsed_sec,
    std::uint32_t room_idx,
    std::uint32_t room_total,
    bool go_indicator_visible,
    bool boss_cinematic_active,
    const StageBannerState* stage_banner,
    std::span<const std::array<float, 3>> enemy_bars_norm,
    std::span<const FloatingDamageEntry> floating_damages,
    std::span<const OffscreenThreatIndicator> offscreen_threats,
    std::span<const std::uint8_t> active_buffs,
    float time_sec,
    const PresentationTimelineConfig& cfg) {
    if (ui_atlas_ == nullptr || !ui_atlas_->valid()) {
        return;
    }
    const auto safe = vp_.safe_bounds();
    const math::Vec4 aura = hud.hero_aura_color;

    if (boss_cinematic_active) {
        return;
    }

    // 1. Top-left: Hollow Circular Forged-Iron Portrait Ring + Unobstructed Face + Blood Bar + Aura + Buffs
    const float ring_sz = 132.0f;
    const float port_x = safe.x;
    const float port_y = safe.y - 4.0f;

    const art::FlipbookAtlas* p_atlas = nullptr;
    art::UvRect p_uv{};
    if (p33_atlas_ != nullptr && p33_atlas_->dedicated_portrait_for(profile_portrait_id, p32_atlas_, p_atlas, p_uv)) {
        const float face_sz = ring_sz * 0.72f;
        const float fx = port_x + (ring_sz - face_sz) * 0.5f;
        const float fy = port_y + (ring_sz - face_sz) * 0.5f;
        emit_atlas_quad_logical(scene_, vp_, p_atlas, {fx, fy, face_sz, face_sz}, p_uv, {1.0f, 1.0f, 1.0f, 1.0f}, 8.34f);
    }
    if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
        emit_p33_quad({port_x, port_y, ring_sz, ring_sz}, p33_atlas_->uv_portrait_ring_hollow, {1.0f, 1.0f, 1.0f, 1.0f}, 8.52f);
    }

    const float bar_x = port_x + ring_sz - 12.0f;
    const float bar_w = 276.0f;
    const float hp_h = 26.0f;
    const float hp_y = port_y + 42.0f;
    const float hp_ratio = std::clamp(hud.max_hp > 0.0f ? hud.hp / hud.max_hp : 0.0f, 0.0f, 1.0f);
    const float aura_ratio = std::clamp(hud.max_aura > 0.0f ? hud.aura / hud.max_aura : 0.0f, 0.0f, 1.0f);

    TextStyle name_st{};
    name_st.font = FontId::BodyUi;
    name_st.size_px = 21.0f;
    name_st.color = {0.97f, 0.92f, 0.80f, 1.0f};
    name_st.outline_px = 2.0f;
    name_st.outline_color = {0.03f, 0.02f, 0.04f, 0.96f};
    const std::string hero_label = std::string(loc_ != nullptr ? loc_->tr(hero_name_key_p33(static_cast<HeroId>(profile_portrait_id % 5u))) : "Alaric")
                                 + "  Nv." + std::to_string(player_level);
    label_raw({bar_x + 4.0f, port_y + 14.0f}, hero_label, name_st, TextAlign::Left, 0.0f, 9.1f);

    solid_rect({bar_x - 3.0f, hp_y - 3.0f, bar_w + 6.0f, hp_h + 6.0f}, {0.06f, 0.04f, 0.05f, 0.92f}, 8.30f);
    if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
        emit_p32_quad({bar_x, hp_y, bar_w * hp_ratio, hp_h}, p32_atlas_->uv_bar_blood, {1.0f, 1.0f, 1.0f, 1.0f}, 8.38f);
    } else {
        solid_rect({bar_x, hp_y, bar_w * hp_ratio, hp_h}, {0.72f, 0.09f, 0.12f, 1.0f}, 8.38f);
    }
    emit_ui_quad({bar_x - 4.0f, hp_y - 4.0f, bar_w + 8.0f, hp_h + 8.0f}, ui_atlas_->uv_bar_frame, {0.88f, 0.78f, 0.62f, 0.95f}, 8.33f);

    TextStyle hp_st{};
    hp_st.font = FontId::BodyUi;
    hp_st.size_px = 20.0f;
    hp_st.color = {0.98f, 0.96f, 0.92f, 1.0f};
    hp_st.outline_px = 2.0f;
    hp_st.outline_color = {0.02f, 0.01f, 0.02f, 0.98f};
    char hp_buf[48]{};
    std::snprintf(hp_buf, sizeof(hp_buf), "%d / %d", static_cast<int>(hud.hp), static_cast<int>(hud.max_hp));
    label_raw({bar_x + bar_w * 0.5f, hp_y + 2.0f}, hp_buf, hp_st, TextAlign::Center, 0.0f, 9.2f);

    const float aura_y = hp_y + hp_h + 8.0f;
    solid_rect({bar_x - 2.0f, aura_y - 2.0f, bar_w * 0.86f + 4.0f, 14.0f}, {0.05f, 0.04f, 0.07f, 0.90f}, 8.30f);
    solid_rect({bar_x, aura_y, bar_w * 0.86f * aura_ratio, 10.0f}, aura, 8.40f);

    if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
        for (std::size_t i = 0; i < active_buffs.size() && i < 4u; ++i) {
            const float bx = bar_x + static_cast<float>(i) * 42.0f;
            const float by = aura_y + 20.0f;
            emit_p33_quad({bx, by, 36.0f, 36.0f}, p33_atlas_->buff_uv(active_buffs[i]), {1.0f, 1.0f, 1.0f, 1.0f}, 8.55f);
        }
    }

    // 2. Top-center: Stage / Room / Timer
    const float top_cx = vp_.logical_w * 0.5f;
    solid_rect({top_cx - 170.0f, safe.y - 2.0f, 340.0f, 44.0f}, {0.05f, 0.04f, 0.07f, 0.72f}, 8.20f);
    TextStyle stage_st{};
    stage_st.font = FontId::BodyUi;
    stage_st.size_px = 21.0f;
    stage_st.color = {0.95f, 0.88f, 0.72f, 1.0f};
    stage_st.outline_px = 2.0f;
    stage_st.outline_color = {0.02f, 0.02f, 0.03f, 0.95f};
    char stage_buf[64]{};
    std::snprintf(stage_buf, sizeof(stage_buf), "Est. %u  •  Sala %u/%u  •  %s",
                  stage_number, room_idx, room_total, format_mmss_p33(elapsed_sec).c_str());
    label_raw({top_cx, safe.y + 8.0f}, stage_buf, stage_st, TextAlign::Center, 0.0f, 9.1f);

    // 3. Top-right: Circular Pause Button
    const float pause_sz = 64.0f;
    const float px = safe.x + safe.w - pause_sz;
    const float py = safe.y - 2.0f;
    emit_ui_quad({px, py, pause_sz, pause_sz}, ui_atlas_->uv_touch_circle, {0.16f, 0.14f, 0.18f, 0.86f}, 8.40f);
    solid_rect({px + 20.0f, py + 18.0f, 8.0f, 28.0f}, {0.94f, 0.84f, 0.62f, 0.98f}, 8.60f);
    solid_rect({px + 36.0f, py + 18.0f, 8.0f, 28.0f}, {0.94f, 0.84f, 0.62f, 0.98f}, 8.60f);

    // 4. Right-mid: BOXLESS Golden Serif Combo pulsing on milestones
    if (hud.combo_count > 0u) {
        const float cp = combo_milestone_pulse(hud.combo_count, time_sec, cfg.aura_pulse_hz * 2.2f);
        TextStyle c_num{};
        c_num.font = FontId::TitleGothic;
        c_num.size_px = 78.0f * cp;
        c_num.color = {0.98f, 0.82f, 0.34f, 1.0f};
        c_num.outline_px = 2.0f;
        c_num.outline_color = {0.06f, 0.02f, 0.02f, 0.96f};
        label_raw({safe.x + safe.w - 110.0f, vp_.logical_h * 0.30f}, std::to_string(hud.combo_count), c_num, TextAlign::Center, 0.0f, 9.2f);

        TextStyle c_lbl{};
        c_lbl.font = FontId::BodyUi;
        c_lbl.size_px = 22.0f;
        c_lbl.color = {0.95f, 0.88f, 0.72f, 0.98f};
        c_lbl.outline_px = 2.0f;
        c_lbl.outline_color = {0.03f, 0.02f, 0.02f, 0.95f};
        label_raw({safe.x + safe.w - 110.0f, vp_.logical_h * 0.30f + 96.0f}, "COMBO", c_lbl, TextAlign::Center, 0.0f, 9.2f);
    }

    // 5. Thin Red Enemy Overhead HP Bars
    for (const auto& eb : enemy_bars_norm) {
        const float ex = eb[0];
        const float ey = eb[1];
        const float er = std::clamp(eb[2], 0.0f, 1.0f);
        const float ew = 88.0f;
        solid_rect({ex - ew * 0.5f - 2.0f, ey - 2.0f, ew + 4.0f, 10.0f}, {0.04f, 0.02f, 0.03f, 0.90f}, 8.20f);
        solid_rect({ex - ew * 0.5f, ey, ew * er, 6.0f}, {0.88f, 0.16f, 0.20f, 0.98f}, 8.32f);
    }

    // 6. Floating Damage Numbers (normal vs Crit)
    for (const auto& fd : floating_damages) {
        if (!fd.alive()) continue;
        const math::Vec2 pos = fd.screen_pos();
        const float a = fd.alpha();
        const float sc = fd.scale();
        TextStyle dst{};
        dst.font = fd.is_crit ? FontId::TitleGothic : FontId::BodyUi;
        dst.size_px = (fd.is_crit ? 38.0f : 26.0f) * sc;
        dst.color = fd.is_crit ? math::Vec4{1.0f, 0.86f, 0.24f, a} : math::Vec4{0.98f, 0.94f, 0.90f, a};
        dst.outline_px = 2.0f;
        dst.outline_color = {0.05f, 0.02f, 0.02f, a * 0.96f};
        const std::string txt = fd.is_crit ? ("CRIT! " + std::to_string(fd.amount)) : std::to_string(fd.amount);
        label_raw(pos, txt, dst, TextAlign::Center, 0.0f, 9.35f);
    }

    // 7. Pulsing Crimson Off-Screen Enemy Edge Threat Indicators
    if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
        for (const auto& th : offscreen_threats) {
            const float ps = th.pulse_scale(time_sec, cfg.threat_pulse_hz);
            const float pa = th.pulse_alpha(time_sec, cfg.threat_pulse_hz);
            const float sz = 68.0f * ps;
            const float tx = th.on_right_edge ? (safe.x + safe.w - sz) : safe.x;
            const float ty = th.norm_y * vp_.logical_h - sz * 0.5f;
            emit_atlas_quad_logical(
                scene_, vp_, &p33_atlas_->atlas,
                {tx, ty, sz, sz},
                p33_atlas_->uv_threat_arrow,
                {1.0f, 1.0f, 1.0f, pa},
                8.95f,
                !th.on_right_edge);
        }
    }

    // 8. Boss Bar Bottom-Center with 65% / 35% Phase Marks
    if (hud.boss_active) {
        const float bw = 720.0f;
        const float bh = 28.0f;
        const float bx = (vp_.logical_w - bw) * 0.5f;
        const float by = safe.y + safe.h - 46.0f;
        const float br = std::clamp(hud.boss_max_hp > 0.0f ? hud.boss_hp / hud.boss_max_hp : 0.0f, 0.0f, 1.0f);
        TextStyle bn_st{};
        bn_st.font = FontId::TitleGothic;
        bn_st.size_px = 26.0f;
        bn_st.color = {0.98f, 0.88f, 0.70f, 1.0f};
        bn_st.outline_px = 2.0f;
        bn_st.outline_color = {0.03f, 0.02f, 0.03f, 0.96f};
        label({vp_.logical_w * 0.5f, by - 32.0f}, hud.boss_name_key, bn_st, TextAlign::Center, 0.0f, 9.2f);
        solid_rect({bx - 4.0f, by - 4.0f, bw + 8.0f, bh + 8.0f}, {0.06f, 0.03f, 0.05f, 0.94f}, 8.30f);
        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad({bx, by, bw * br, bh}, p32_atlas_->uv_bar_blood, {1.0f, 0.92f, 0.92f, 1.0f}, 8.40f);
        } else {
            solid_rect({bx, by, bw * br, bh}, {0.72f, 0.10f, 0.14f, 1.0f}, 8.40f);
        }
        solid_rect({bx + bw * 0.65f - 2.0f, by - 6.0f, 4.0f, bh + 12.0f}, {0.96f, 0.82f, 0.38f, 0.98f}, 8.58f);
        solid_rect({bx + bw * 0.35f - 2.0f, by - 6.0f, 4.0f, bh + 12.0f}, {0.96f, 0.82f, 0.38f, 0.98f}, 8.58f);
        emit_ui_quad({bx - 5.0f, by - 5.0f, bw + 10.0f, bh + 10.0f}, ui_atlas_->uv_bar_frame, {0.92f, 0.78f, 0.56f, 0.96f}, 8.34f);
    }

    // 9. Stage Banner in center (auto-fades out, never blocks input)
    if (stage_banner != nullptr && stage_banner->visible()) {
        const float ba = stage_banner->alpha();
        const float bw = 640.0f;
        const float bh = 120.0f;
        const float bx = (vp_.logical_w - bw) * 0.5f;
        const float by = vp_.logical_h * 0.24f;
        panel({bx, by, bw, bh}, {{0.08f, 0.06f, 0.10f, 0.86f * ba}, {aura.x, aura.y, aura.z, ba}, true}, 8.80f);
        TextStyle bt{};
        bt.font = FontId::TitleGothic;
        bt.size_px = 42.0f;
        bt.color = {0.98f, 0.90f, 0.70f, ba};
        bt.outline_px = 2.0f;
        bt.outline_color = {0.03f, 0.02f, 0.02f, ba};
        label({vp_.logical_w * 0.5f, by + 34.0f}, stage_banner->stage_key, bt, TextAlign::Center, 0.0f, 9.25f);
    }

    // 10. Touch Controls: Analog Virtual Joystick (left) + Circular Action Arc (right) — CENTER FREE
    if (touch_pad != nullptr && (force_show_touch || touch_pad->should_render(input_.active_device))) {
        const auto& joy = touch_pad->joystick();
        const float jx = joy.base_center_x;
        const float jy = joy.base_center_y;
        const float jr = joy.base_radius;
        const float alpha = std::max(0.92f, touch_pad->config().opacity);
        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad({jx - jr, jy - jr, jr * 2.0f, jr * 2.0f}, p32_atlas_->uv_joy_base, {1.0f, 1.0f, 1.0f, alpha * 0.94f}, 8.42f);
            const float kr = jr * 0.44f;
            const float kx = jx + joy.knob_offset_x;
            const float ky = jy + joy.knob_offset_y;
            emit_p32_quad({kx - kr, ky - kr, kr * 2.0f, kr * 2.0f}, p32_atlas_->uv_joy_knob, {1.0f, 1.0f, 1.0f, alpha}, 8.58f);
        }

        for (const auto& btn : touch_pad->buttons()) {
            const float cx = btn.visual_rect.x + btn.visual_rect.w * 0.5f;
            const float cy = btn.visual_rect.y + btn.visual_rect.h * 0.5f;
            const float sz = btn.visual_rect.w;
            math::Vec4 tint{0.82f, 0.78f, 0.86f, alpha * 0.96f};
            if (btn.action == input::SemanticAction::Slot4) {
                if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
                    emit_p33_quad(
                        {cx - sz * 0.72f, cy - sz * 0.88f, sz * 1.44f, sz * 1.60f},
                        p33_atlas_->uv_aura_flame,
                        {aura.x, aura.y, aura.z, 0.72f * alpha},
                        8.36f);
                }
                tint = {aura.x * 0.65f + 0.35f, aura.y * 0.65f + 0.25f, aura.z * 0.65f + 0.25f, alpha};
            } else if (btn.action == input::SemanticAction::Attack) {
                tint = {1.0f, 0.62f, 0.58f, alpha};
            }
            emit_ui_quad(btn.visual_rect, ui_atlas_->uv_touch_circle, tint, 8.44f);

            art::UvRect ico = ui_atlas_->uv_slot1;
            if (btn.action == input::SemanticAction::Slot1) ico = ui_atlas_->uv_slot1;
            else if (btn.action == input::SemanticAction::Slot2) ico = ui_atlas_->uv_slot2;
            else if (btn.action == input::SemanticAction::Slot3) ico = ui_atlas_->uv_slot3;
            else if (btn.action == input::SemanticAction::Slot4) ico = ui_atlas_->uv_slot4;
            else if (btn.action == input::SemanticAction::Potion) ico = ui_atlas_->uv_potion_icon;
            else if (btn.action == input::SemanticAction::Attack && p32_atlas_ != nullptr && p32_atlas_->valid()) {
                emit_p32_quad({cx - sz * 0.34f, cy - sz * 0.34f, sz * 0.68f, sz * 0.68f}, p32_atlas_->uv_equip[5], {1.0f, 0.90f, 0.72f, alpha}, 8.62f);
                continue;
            }
            emit_ui_quad({cx - sz * 0.30f, cy - sz * 0.30f, sz * 0.60f, sz * 0.60f}, ico, {1.0f, 0.94f, 0.80f, alpha}, 8.62f);

            if (btn.action == input::SemanticAction::Potion) {
                TextStyle p_cnt{};
                p_cnt.font = FontId::BodyUi;
                p_cnt.size_px = 21.0f;
                p_cnt.color = {0.98f, 0.92f, 0.74f, 1.0f};
                p_cnt.outline_px = 2.0f;
                p_cnt.outline_color = {0.02f, 0.02f, 0.02f, 0.98f};
                label_raw({cx + sz * 0.30f, cy - sz * 0.44f}, std::to_string(hud.potions), p_cnt, TextAlign::Center, 0.0f, 9.25f);
            }
        }
    }

    // 11. Pulsing GO arrow near right edge
    if (go_indicator_visible && p32_atlas_ != nullptr && p32_atlas_->valid()) {
        const float bob = std::sin(time_sec * cfg.go_pulse_hz * 2.0f * std::numbers::pi_v<float>) * 12.0f;
        const float gw = 162.0f;
        const float gh = 86.0f;
        emit_p32_quad({safe.x + safe.w - gw - 22.0f + bob, vp_.logical_h * 0.46f, gw, gh}, p32_atlas_->uv_go_arrow, {1.0f, 1.0f, 1.0f, 0.96f}, 8.90f);
    }
}

void UiContext::draw_hero_select_p33(
    const HeroSwapTransition& swap,
    float time_sec,
    const ParallaxRig& rig) {
    const float w = vp_.logical_w;
    const float h = vp_.logical_h;
    const auto safe = vp_.safe_bounds();
    const HeroId active = swap.to_hero;
    const math::Vec4 aura = hero_aura_for_p33(active);

    const float cam_x = std::sin(time_sec * 0.65f) * 85.0f;
    const float cam_y = std::cos(time_sec * 0.45f) * 18.0f;
    draw_parallax_gothic_stage(cam_x, cam_y, time_sec, rig, aura);

    TextStyle title_st{};
    title_st.font = FontId::TitleGothic;
    title_st.size_px = 46.0f;
    title_st.color = {0.97f, 0.90f, 0.72f, 1.0f};
    title_st.outline_px = 2.0f;
    title_st.outline_color = {0.03f, 0.02f, 0.04f, 0.96f};
    label({w * 0.5f, safe.y + 8.0f}, "heroi.selecao.titulo", title_st, TextAlign::Center, 0.0f, 9.2f);

    const float et = swap.eased_t();
    const float bloom = swap.aura_bloom();
    const float slide_in = (1.0f - et) * 120.0f;
    if (bloom > 0.02f && p33_atlas_ != nullptr && p33_atlas_->valid()) {
        emit_p33_quad(
            {w * 0.5f - 280.0f, h * 0.14f, 560.0f, 700.0f},
            p33_atlas_->uv_aura_flame,
            {aura.x, aura.y, aura.z, 0.52f * bloom},
            8.08f);
    }

    draw_hero_actor_25d(active, w * 0.48f + slide_in, h * 0.84f, 0.0f, 640.0f, time_sec, false, 0.0f, false, 0.0f, 1.0f, 8.35f);

    const input::LogicalRect info_rect{safe.x + safe.w - 430.0f, safe.y + 110.0f, 410.0f, 540.0f};
    panel(info_rect, {{0.07f, 0.05f, 0.09f, 0.86f}, aura, true}, 8.30f);

    TextStyle hn{};
    hn.font = FontId::TitleGothic;
    hn.size_px = 40.0f;
    hn.color = {0.98f, 0.92f, 0.78f, 1.0f};
    hn.outline_px = 2.0f;
    hn.outline_color = {0.03f, 0.02f, 0.03f, 0.98f};
    label({info_rect.x + 28.0f, info_rect.y + 30.0f}, hero_name_key_p33(active), hn, TextAlign::Left, 0.0f, 9.2f);

    TextStyle role{};
    role.font = FontId::BodyUi;
    role.size_px = 23.0f;
    role.color = {0.90f, 0.84f, 0.70f, 0.96f};
    role.outline_px = 2.0f;
    role.outline_color = {0.02f, 0.02f, 0.03f, 0.96f};
    label({info_rect.x + 28.0f, info_rect.y + 84.0f}, hero_role_key_p33(active), role, TextAlign::Left, 0.0f, 9.2f);

    TextStyle det{};
    det.font = FontId::BodyUi;
    det.size_px = 21.0f;
    det.color = {0.92f, 0.90f, 0.86f, 0.95f};
    det.outline_px = 2.0f;
    det.outline_color = {0.02f, 0.02f, 0.03f, 0.95f};
    label_raw({info_rect.x + 28.0f, info_rect.y + 160.0f}, "HP  [A DETALHAR]", det, TextAlign::Left, 0.0f, 9.2f);
    label_raw({info_rect.x + 28.0f, info_rect.y + 204.0f}, "ATK [A DETALHAR]", det, TextAlign::Left, 0.0f, 9.2f);
    label_raw({info_rect.x + 28.0f, info_rect.y + 248.0f}, "DEF [A DETALHAR]", det, TextAlign::Left, 0.0f, 9.2f);

    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        for (std::size_t i = 0; i < 4u; ++i) {
            const float sx = info_rect.x + 28.0f + static_cast<float>(i) * 90.0f;
            const float sy = info_rect.y + 340.0f;
            emit_ui_quad({sx, sy, 74.0f, 74.0f}, ui_atlas_->uv_touch_circle, {0.14f, 0.12f, 0.16f, 0.94f}, 8.45f);
            emit_ui_quad({sx + 12.0f, sy + 12.0f, 50.0f, 50.0f}, ui_atlas_->slot_uv(i), {1.0f, 0.94f, 0.80f, 1.0f}, 8.60f);
        }
    }

    // Left vertical roster: ALL 5 DEDICATED PORTRAITS with hollow forged-iron rings
    for (std::uint8_t i = 0; i < 5u; ++i) {
        const HeroId hid = static_cast<HeroId>(i);
        const bool is_sel = (hid == active);
        const math::Vec4 ha = hero_aura_for_p33(hid);
        const float rx = safe.x + (is_sel ? 22.0f : 0.0f);
        const float ry = safe.y + 106.0f + static_cast<float>(i) * 144.0f;
        const float sz = is_sel ? 128.0f : 110.0f;

        if (is_sel && p33_atlas_ != nullptr && p33_atlas_->valid()) {
            emit_p33_quad({rx - 14.0f, ry - 20.0f, sz + 28.0f, sz + 34.0f}, p33_atlas_->uv_aura_flame, {ha.x, ha.y, ha.z, 0.65f}, 8.26f);
        }

        const art::FlipbookAtlas* pa = nullptr;
        art::UvRect puv{};
        if (p33_atlas_ != nullptr && p33_atlas_->dedicated_portrait_for(i, p32_atlas_, pa, puv)) {
            const float fsz = sz * 0.72f;
            const float fx = rx + (sz - fsz) * 0.5f;
            const float fy = ry + (sz - fsz) * 0.5f;
            emit_atlas_quad_logical(
                scene_, vp_, pa,
                {fx, fy, fsz, fsz}, puv,
                is_sel ? math::Vec4{1.0f, 1.0f, 1.0f, 1.0f} : math::Vec4{0.82f, 0.80f, 0.84f, 0.92f},
                8.38f);
        }
        if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
            emit_p33_quad({rx, ry, sz, sz}, p33_atlas_->uv_portrait_ring_hollow,
                          is_sel ? math::Vec4{1.0f, 0.95f, 0.85f, 1.0f} : math::Vec4{0.76f, 0.72f, 0.68f, 0.95f}, 8.55f);
        }
        TextStyle rn{};
        rn.font = FontId::BodyUi;
        rn.size_px = 22.0f;
        rn.color = is_sel ? math::Vec4{1.0f, 0.92f, 0.70f, 1.0f} : math::Vec4{0.88f, 0.86f, 0.84f, 0.94f};
        rn.outline_px = 2.0f;
        rn.outline_color = {0.02f, 0.02f, 0.03f, 0.96f};
        label({rx + sz + 14.0f, ry + sz * 0.38f}, hero_name_key_p33(hid), rn, TextAlign::Left, 0.0f, 9.2f);
    }
}

void UiContext::draw_runes_orbit_p33(
    const RuneTreeState& tree,
    float time_sec,
    const math::Vec4& accent) {
    draw_parallax_gothic_stage(std::sin(time_sec * 0.3f) * 32.0f, 0.0f, time_sec, {}, accent);
    const auto safe = vp_.safe_bounds();
    const float w = vp_.logical_w;
    const float cx = w * 0.42f;
    const float cy = vp_.logical_h * 0.50f;

    TextStyle title_st{};
    title_st.font = FontId::TitleGothic;
    title_st.size_px = 46.0f;
    title_st.color = {0.97f, 0.90f, 0.72f, 1.0f};
    title_st.outline_px = 2.0f;
    title_st.outline_color = {0.03f, 0.02f, 0.04f, 0.96f};
    label({w * 0.5f, safe.y + 8.0f}, "runa.titulo", title_st, TextAlign::Center, 0.0f, 9.2f);

    const std::array<math::Vec2, 3> hubs{{
        {cx - 290.0f, cy - 170.0f}, // ATAQUE
        {cx + 290.0f, cy - 170.0f}, // DEFESA
        {cx,          cy + 250.0f}, // DROP
    }};
    const std::array<math::Vec4, 3> cols{{
        {0.92f, 0.24f, 0.26f, 1.0f},
        {0.26f, 0.58f, 0.94f, 1.0f},
        {0.92f, 0.76f, 0.24f, 1.0f},
    }};
    const std::array<const char*, 3> labels{{"ATAQUE", "DEFESA", "DROP"}};

    const art::FlipbookAtlas* white_at = (p33_atlas_ != nullptr && p33_atlas_->valid()) ? &p33_atlas_->atlas : nullptr;
    const art::UvRect white_uv = (p33_atlas_ != nullptr) ? p33_atlas_->uv_white : art::UvRect{};
    for (std::size_t i = 0; i < 3; ++i) {
        const bool is_focus = (static_cast<std::uint8_t>(tree.active_focus) == i);
        const math::Vec4 lcol = is_focus ? cols[i] : math::Vec4{0.44f, 0.38f, 0.42f, 0.80f};
        draw_thick_line_segment(scene_, vp_, white_at, white_uv, cx, cy, hubs[i].x, hubs[i].y, is_focus ? 6.0f : 4.0f, lcol, 8.22f);

        for (int c = -1; c <= 1; c += 2) {
            const float nx = hubs[i].x + static_cast<float>(c) * 120.0f;
            const float ny = hubs[i].y + ((i == 2) ? 68.0f : -62.0f);
            draw_thick_line_segment(scene_, vp_, white_at, white_uv, hubs[i].x, hubs[i].y, nx, ny, 3.5f, lcol, 8.24f);
            emit_ui_quad({nx - 28.0f, ny - 28.0f, 56.0f, 56.0f}, ui_atlas_->uv_touch_circle, {0.14f, 0.12f, 0.16f, 0.94f}, 8.42f);
            emit_ui_quad({nx - 16.0f, ny - 16.0f, 32.0f, 32.0f}, ui_atlas_->uv_rune_icon, lcol, 8.56f);
        }

        const float pulse = is_focus ? (1.0f + 0.08f * std::sin(time_sec * 4.2f)) : 1.0f;
        const float hs = 98.0f * pulse;
        if (is_focus && p33_atlas_ != nullptr && p33_atlas_->valid()) {
            emit_p33_quad({hubs[i].x - hs * 0.7f, hubs[i].y - hs * 0.85f, hs * 1.4f, hs * 1.6f}, p33_atlas_->uv_aura_flame, {cols[i].x, cols[i].y, cols[i].z, 0.55f}, 8.32f);
        }
        emit_ui_quad({hubs[i].x - hs * 0.5f, hubs[i].y - hs * 0.5f, hs, hs}, ui_atlas_->uv_touch_circle, {0.12f, 0.10f, 0.15f, 0.96f}, 8.48f);
        emit_ui_quad({hubs[i].x - hs * 0.28f, hubs[i].y - hs * 0.28f, hs * 0.56f, hs * 0.56f}, ui_atlas_->uv_rune_icon, cols[i], 8.62f);

        TextStyle hlbl{};
        hlbl.font = FontId::BodyUi;
        hlbl.size_px = 22.0f;
        hlbl.color = is_focus ? math::Vec4{1.0f, 0.94f, 0.76f, 1.0f} : math::Vec4{0.84f, 0.80f, 0.78f, 0.92f};
        hlbl.outline_px = 2.0f;
        hlbl.outline_color = {0.02f, 0.02f, 0.03f, 0.96f};
        label_raw({hubs[i].x, hubs[i].y + hs * 0.52f}, labels[i], hlbl, TextAlign::Center, 0.0f, 9.2f);
    }

    emit_ui_quad({cx - 56.0f, cy - 56.0f, 112.0f, 112.0f}, ui_atlas_->uv_touch_circle, {0.18f, 0.14f, 0.22f, 0.98f}, 8.52f);
    if (p33_atlas_ != nullptr && p33_atlas_->valid()) {
        emit_p33_quad({cx - 62.0f, cy - 62.0f, 124.0f, 124.0f}, p33_atlas_->uv_portrait_ring_hollow, {1.0f, 0.92f, 0.72f, 1.0f}, 8.60f);
    }
    emit_ui_quad({cx - 28.0f, cy - 28.0f, 56.0f, 56.0f}, ui_atlas_->uv_rune_icon, accent, 8.66f);

    const input::LogicalRect det_r{safe.x + safe.w - 420.0f, safe.y + 120.0f, 400.0f, 460.0f};
    panel(det_r, {{0.07f, 0.05f, 0.09f, 0.88f}, accent, true}, 8.35f);
    TextStyle ds{};
    ds.font = FontId::TitleGothic;
    ds.size_px = 30.0f;
    ds.color = {0.98f, 0.90f, 0.70f, 1.0f};
    ds.outline_px = 2.0f;
    ds.outline_color = {0.03f, 0.02f, 0.03f, 0.96f};
    label_raw({det_r.x + 28.0f, det_r.y + 30.0f}, "FOCO: " + std::string(labels[static_cast<std::size_t>(tree.active_focus) % 3u]), ds, TextAlign::Left, 0.0f, 9.2f);
    TextStyle db{};
    db.font = FontId::BodyUi;
    db.size_px = 21.0f;
    db.color = {0.92f, 0.88f, 0.82f, 0.95f};
    db.outline_px = 2.0f;
    db.outline_color = {0.02f, 0.02f, 0.03f, 0.95f};
    label_raw({det_r.x + 28.0f, det_r.y + 100.0f}, "Foco total permitido em 1 ramo.\nValores e respec: [A DETALHAR].", db, TextAlign::Left, det_r.w - 56.0f, 9.2f);
}

void UiContext::draw_pvp_arena_p33(
    HeroId left_hero,
    HeroId right_hero,
    float time_sec,
    const ParallaxRig& rig) {
    const float w = vp_.logical_w;
    const float h = vp_.logical_h;
    const auto safe = vp_.safe_bounds();
    const math::Vec4 la = hero_aura_for_p33(left_hero);
    const math::Vec4 ra = hero_aura_for_p33(right_hero);

    draw_parallax_gothic_stage(std::sin(time_sec * 0.55f) * 65.0f, 0.0f, time_sec, rig, la);

    TextStyle title_st{};
    title_st.font = FontId::TitleGothic;
    title_st.size_px = 46.0f;
    title_st.color = {0.97f, 0.90f, 0.72f, 1.0f};
    title_st.outline_px = 2.0f;
    title_st.outline_color = {0.03f, 0.02f, 0.04f, 0.96f};
    label({w * 0.5f, safe.y + 8.0f}, "pvp.titulo", title_st, TextAlign::Center, 0.0f, 9.2f);

    draw_hero_actor_25d(left_hero, w * 0.27f, h * 0.84f, 0.0f, 610.0f, time_sec, false, 0.0f, false, 0.0f, 1.0f, 8.38f);
    draw_hero_actor_25d(right_hero, w * 0.73f, h * 0.84f, 0.0f, 610.0f, time_sec + 1.3f, false, 0.0f, false, 0.0f, -1.0f, 8.38f);

    const float vs_p = 1.0f + 0.08f * std::sin(time_sec * 4.0f);
    TextStyle vs_st{};
    vs_st.font = FontId::TitleGothic;
    vs_st.size_px = 104.0f * vs_p;
    vs_st.color = {0.98f, 0.86f, 0.42f, 1.0f};
    vs_st.outline_px = 2.0f;
    vs_st.outline_color = {0.06f, 0.02f, 0.03f, 0.98f};
    label_raw({w * 0.5f, h * 0.36f}, "VS", vs_st, TextAlign::Center, 0.0f, 9.25f);

    auto draw_card = [&](float x, HeroId hid, const math::Vec4& col, const char* tag) {
        const input::LogicalRect r{x, safe.y + 76.0f, 360.0f, 96.0f};
        panel(r, {{0.06f, 0.05f, 0.09f, 0.88f}, col, true}, 8.35f);
        TextStyle ns{};
        ns.font = FontId::TitleGothic;
        ns.size_px = 28.0f;
        ns.color = {0.98f, 0.92f, 0.78f, 1.0f};
        ns.outline_px = 2.0f;
        ns.outline_color = {0.03f, 0.02f, 0.03f, 0.96f};
        label({r.x + 24.0f, r.y + 18.0f}, hero_name_key_p33(hid), ns, TextAlign::Left, 0.0f, 9.2f);
        TextStyle ps{};
        ps.font = FontId::BodyUi;
        ps.size_px = 20.0f;
        ps.color = {0.90f, 0.86f, 0.78f, 0.94f};
        ps.outline_px = 2.0f;
        ps.outline_color = {0.02f, 0.02f, 0.03f, 0.95f};
        label_raw({r.x + 24.0f, r.y + 56.0f}, tag, ps, TextAlign::Left, 0.0f, 9.2f);
    };
    draw_card(safe.x, left_hero, la, "Nv. --  •  [A DETALHAR]");
    draw_card(safe.x + safe.w - 360.0f, right_hero, ra, "Nv. --  •  [A DETALHAR]");
}

} // namespace umbra::ui
