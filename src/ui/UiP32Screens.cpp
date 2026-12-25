#include "umbra/ui/UiSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace umbra::ui {

namespace {

std::string format_u64(std::uint64_t v) {
    return std::to_string(v);
}

std::string format_timer_mmss(float sec) {
    const int total = std::max(0, static_cast<int>(sec));
    const int mm = total / 60;
    const int ss = total % 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mm, ss);
    return std::string(buf);
}

/// Minimal region parser for ui_p32_atlas.json (zero external dependencies, locale-independent).
bool find_region_xywh(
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

math::Vec4 rarity_accent(ItemRarity r) noexcept {
    switch (r) {
        case ItemRarity::Common:   return {0.62f, 0.62f, 0.66f, 1.0f};
        case ItemRarity::Uncommon: return {0.26f, 0.78f, 0.42f, 1.0f};
        case ItemRarity::Rare:     return {0.24f, 0.56f, 0.94f, 1.0f};
        case ItemRarity::Epic:     return {0.66f, 0.28f, 0.92f, 1.0f};
        case ItemRarity::Relic:    return {0.96f, 0.72f, 0.24f, 1.0f};
    }
    return {0.62f, 0.62f, 0.66f, 1.0f};
}

} // namespace

// =============================================================================
// UiP32Atlas Loader (1024x1024 Hand-Painted Prompt 3.2 Assets)
// =============================================================================

std::expected<void, std::string> UiP32Atlas::load_from_files(
    const std::string& png_path,
    const std::string& json_path) {
    auto loaded = art::load_flipbook_atlas_png(png_path);
    if (!loaded) {
        return std::unexpected(loaded.error());
    }
    std::ifstream jf(json_path);
    if (!jf.is_open()) {
        return std::unexpected("Cannot open ui_p32_atlas.json: " + json_path);
    }
    std::ostringstream ss;
    ss << jf.rdbuf();
    const std::string jtxt = ss.str();

    const float aw = static_cast<float>(std::max(loaded->width, 1u));
    const float ah = static_cast<float>(std::max(loaded->height, 1u));

    auto load_uv = [&](const std::string& name, art::UvRect& dst) -> bool {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        if (!find_region_xywh(jtxt, name, x, y, w, h)) {
            return false;
        }
        dst = {x / aw, y / ah, w / aw, h / ah};
        return true;
    };

    atlas = std::move(*loaded);
    if (!load_uv("hero_alaric", uv_hero_alaric) ||
        !load_uv("hero_roderick", uv_hero_roderick) ||
        !load_uv("portrait_alaric", uv_portrait_alaric) ||
        !load_uv("portrait_roderick", uv_portrait_roderick) ||
        !load_uv("joy_base", uv_joy_base) ||
        !load_uv("joy_knob", uv_joy_knob) ||
        !load_uv("go_arrow", uv_go_arrow) ||
        !load_uv("bar_blood_realistic", uv_bar_blood) ||
        !load_uv("equip_helmet", uv_equip[0]) ||
        !load_uv("equip_chest", uv_equip[1]) ||
        !load_uv("equip_boots", uv_equip[2]) ||
        !load_uv("equip_ring", uv_equip[3]) ||
        !load_uv("equip_necklace", uv_equip[4]) ||
        !load_uv("equip_weapon", uv_equip[5]) ||
        !load_uv("white", uv_white)) {
        return std::unexpected("Missing required region in ui_p32_atlas.json");
    }
    return {};
}

// =============================================================================
// Private Helper: emit_p32_quad & shared 3-currency wallet bar
// =============================================================================

void UiContext::emit_p32_quad(
    const input::LogicalRect& rect,
    const art::UvRect& uv,
    const math::Vec4& tint,
    float z_layer) {
    if (scene_ == nullptr || p32_atlas_ == nullptr || !p32_atlas_->valid()) {
        return;
    }
    if (rect.w <= 0.0f || rect.h <= 0.0f || vp_.logical_w <= 0.0f || vp_.logical_h <= 0.0f) {
        return;
    }
    const float world_h = std::max(scene_->viewport_world_height, 0.5f);
    const float aspect = vp_.logical_w / vp_.logical_h;
    const float world_w = world_h * aspect;
    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;

    rhi::SpriteDrawCmd cmd{};
    cmd.atlas = &p32_atlas_->atlas;
    cmd.uv_rect = uv;
    cmd.world_pos = {
        scene_->camera_pos.x + (cx / vp_.logical_w - 0.5f) * world_w,
        scene_->camera_pos.y + (0.5f - cy / vp_.logical_h) * world_h
    };
    cmd.world_size = {
        (rect.w / vp_.logical_w) * world_w,
        (rect.h / vp_.logical_h) * world_h
    };
    cmd.pivot = {0.5f, 0.5f};
    cmd.z_layer = z_layer;
    cmd.flip_x = false;
    cmd.tint = tint;
    cmd.alpha = math::saturate(tint.w);
    scene_->sprites.push_back(cmd);
}

void UiContext::draw_wallet_bar(const WalletState& wallet, const input::LogicalRect& anchor_panel) {
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
    const float bar_y = anchor_panel.y + 42.0f;
    const float chip_w = 216.0f;
    const float chip_h = 46.0f;
    const float gap = 14.0f;
    const float start_x = anchor_panel.x + anchor_panel.w - (chip_w * 3.0f + gap * 2.0f) - 54.0f;

    const std::string gold_s = format_u64(wallet.gold_example);
    const std::string mat_s = format_u64(wallet.raw_material_example);
    const std::string mys_s = format_u64(wallet.mystic_currency_example);
    const std::array<std::string, 3> texts = {
        table.format_tr("moeda.ouro_fmt", std::array<NamedFormatArg, 1>{{{"qtd", gold_s}}}),
        table.format_tr("moeda.materia_fmt", std::array<NamedFormatArg, 1>{{{"qtd", mat_s}}}),
        table.format_tr("moeda.mistica_fmt", std::array<NamedFormatArg, 1>{{{"qtd", mys_s}}})
    };
    const std::array<math::Vec4, 3> cols = {{
        {0.96f, 0.78f, 0.28f, 1.0f}, // gold
        {0.72f, 0.76f, 0.84f, 1.0f}, // raw material
        {0.78f, 0.44f, 0.98f, 1.0f}  // mystic currency
    }};

    for (std::size_t i = 0u; i < 3u; ++i) {
        const input::LogicalRect cr{start_x + static_cast<float>(i) * (chip_w + gap), bar_y, chip_w, chip_h};
        solid_rect(cr, {0.06f, 0.05f, 0.09f, 0.94f}, 8.35f);
        solid_rect({cr.x, cr.y, cr.w, 2.0f}, cols[i], 8.40f);
        solid_rect({cr.x, cr.y + cr.h - 2.0f, cr.w, 2.0f}, cols[i], 8.40f);

        if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
            const art::UvRect icon_uv = (i == 0u)
                ? ui_atlas_->uv_coin_icon
                : (i == 1u ? ui_atlas_->uv_lock_icon : ui_atlas_->uv_rune_icon);
            emit_ui_quad({cr.x + 8.0f, cr.y + 7.0f, 32.0f, 32.0f}, icon_uv, cols[i], 8.50f);
        }

        TextStyle ts{};
        ts.font = FontId::BodyUi;
        ts.size_px = 20.0f;
        ts.outline_px = 2.0f;
        ts.color = {1.26f, 1.22f, 1.14f, 1.0f};
        label_raw({cr.x + 48.0f, cr.y + 11.0f}, texts[i], ts, TextAlign::Left, chip_w - 54.0f, 9.0f);
    }
}

// =============================================================================
// Escopo A — Refined Combat HUD (Prompt 3.2, §7.2 / §7.3 / §7.4)
// - ZERO skill icons in the center of the screen!
// - Centered gothic stage title banner that auto-fades out
// - Compact realistic blood HP bar + aura bar + selectable circular profile portrait
// - Simulated analog virtual joystick on bottom-left (never arrow buttons)
// - Translucent dark circular action arc bottom-right (bigger Attack, Slots 1-4, Potion)
// - Boxless golden serif combo counter on mid-right
// - Stage/timer top-center, Pause top-right, thin red HP bars over enemies
// =============================================================================

void UiContext::draw_combat_hud_p32(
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
    std::span<const std::array<float, 3>> enemy_bars_norm) {
    if (boss_cinematic_active) {
        // Boss intro cinematic: hide HUD completely so boss dominates the presentation.
        LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
        const input::LogicalRect safe = vp_.safe_bounds();
        // Dramatic letterbox bars for presentation (no loading screen!)
        solid_rect({0.0f, 0.0f, vp_.logical_w, 86.0f}, {0.01f, 0.01f, 0.02f, 0.92f}, 8.80f);
        solid_rect({0.0f, vp_.logical_h - 86.0f, vp_.logical_w, 86.0f}, {0.01f, 0.01f, 0.02f, 0.92f}, 8.80f);

        TextStyle bts{};
        bts.font = FontId::TitleGothic;
        bts.size_px = 58.0f;
        bts.outline_px = 3.0f;
        bts.color = {1.36f, 1.24f, 1.00f, 1.0f};
        label({safe.x + safe.w * 0.5f, vp_.logical_h - 74.0f}, "cinematica.chefe_apresentacao", bts, TextAlign::Center, safe.w - 96.0f, 9.2f);
        (void)table;
        return;
    }

    const input::LogicalRect safe = vp_.safe_bounds();
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();

    // -------------------------------------------------------------------------
    // 1. Top-Left: Circular Gothic Profile Frame + Name/Level + Compact Blood HP + Thin Aura
    // -------------------------------------------------------------------------
    const float frame_sz = 104.0f;
    const input::LogicalRect portrait_ring{safe.x, safe.y, frame_sz, frame_sz};
    if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
        emit_p32_quad(
            {portrait_ring.x + 12.0f, portrait_ring.y + 12.0f, frame_sz - 24.0f, frame_sz - 24.0f},
            p32_atlas_->portrait_for(profile_portrait_id),
            {1.0f, 1.0f, 1.0f, 1.0f},
            8.32f);
    }
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad(portrait_ring, ui_atlas_->uv_touch_circle, {0.98f, 0.92f, 0.80f, 1.0f}, 8.48f);
    }

    const float bx = portrait_ring.x + frame_sz + 10.0f;
    const std::string lvl_str = format_u64(player_level);
    const std::string hero_name{table.tr(profile_portrait_id == 1u ? "heroi.roderick.nome" : "heroi.alaric.nome")};
    const std::string lvl_label = table.format_tr("hud.nivel_fmt", std::array<NamedFormatArg, 1>{{{"nv", lvl_str}}});
    TextStyle name_ts{};
    name_ts.font = FontId::TitleGothic;
    name_ts.size_px = 24.0f;
    name_ts.outline_px = 2.0f;
    name_ts.color = {1.30f, 1.24f, 1.10f, 1.0f};
    label_raw({bx, safe.y + 6.0f}, hero_name + "  " + lvl_label, name_ts, TextAlign::Left, 300.0f, 9.0f);

    // Compact realistic blood HP bar (smaller than Prompt 3.1 per author direction)
    const float hp_w = 248.0f;
    const float hp_h = 20.0f;
    const input::LogicalRect hp_rect{bx, safe.y + 38.0f, hp_w, hp_h};
    const float hp_ratio = math::saturate(hud.hp / std::max(hud.max_hp, 1.0f));
    solid_rect({hp_rect.x - 3.0f, hp_rect.y - 3.0f, hp_rect.w + 6.0f, hp_rect.h + 6.0f}, {0.36f, 0.28f, 0.16f, 0.95f}, 8.28f);
    solid_rect(hp_rect, {0.06f, 0.02f, 0.03f, 0.96f}, 8.32f);
    if (hp_ratio > 0.001f) {
        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad(
                {hp_rect.x, hp_rect.y, hp_rect.w * hp_ratio, hp_rect.h},
                p32_atlas_->uv_bar_blood,
                {1.0f, 1.0f, 1.0f, 1.0f},
                8.42f);
        } else {
            solid_rect({hp_rect.x, hp_rect.y, hp_rect.w * hp_ratio, hp_rect.h}, {0.72f, 0.08f, 0.12f, 1.0f}, 8.42f);
        }
    }
    const std::string hp_cur_s = format_u64(static_cast<std::uint64_t>(std::max(0.0f, hud.hp)));
    const std::string hp_max_s = format_u64(static_cast<std::uint64_t>(std::max(1.0f, hud.max_hp)));
    TextStyle hp_num_ts{};
    hp_num_ts.font = FontId::BodyUi;
    hp_num_ts.size_px = 20.0f;
    hp_num_ts.outline_px = 2.0f;
    hp_num_ts.color = {1.32f, 1.28f, 1.22f, 1.0f};
    label_raw({hp_rect.x + hp_rect.w + 10.0f, hp_rect.y - 2.0f}, hp_cur_s + "/" + hp_max_s, hp_num_ts, TextAlign::Left, 120.0f, 9.0f);

    // Thin secondary Aura bar (hero aura color)
    const float aura_h = 8.0f;
    const input::LogicalRect aura_rect{bx, safe.y + 66.0f, hp_w * 0.88f, aura_h};
    const float aura_ratio = math::saturate(hud.aura / std::max(hud.max_aura, 1.0f));
    solid_rect({aura_rect.x - 1.5f, aura_rect.y - 1.5f, aura_rect.w + 3.0f, aura_rect.h + 3.0f}, {0.26f, 0.24f, 0.20f, 0.90f}, 8.28f);
    solid_rect(aura_rect, {0.04f, 0.04f, 0.08f, 0.94f}, 8.32f);
    if (aura_ratio > 0.001f) {
        solid_rect(
            {aura_rect.x, aura_rect.y, aura_rect.w * aura_ratio, aura_rect.h},
            {hud.hero_aura_color.x * 1.15f, hud.hero_aura_color.y * 1.15f, hud.hero_aura_color.z * 1.15f, 1.0f},
            8.42f);
    }

    // Potion badge next to portrait
    if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
        emit_ui_quad({bx, safe.y + 82.0f, 28.0f, 28.0f}, ui_atlas_->uv_potion_icon, {1.0f, 1.0f, 1.0f, 1.0f}, 8.55f);
    }
    const std::string pot_s = format_u64(hud.potions);
    label_raw(
        {bx + 34.0f, safe.y + 85.0f},
        table.format_tr("hud.potion_fmt", std::array<NamedFormatArg, 1>{{{"count", pot_s}}}),
        hp_num_ts,
        TextAlign::Left,
        140.0f,
        9.0f);

    // -------------------------------------------------------------------------
    // 2. Top-Center: Stage & Timer (+ Room progress counter)
    // -------------------------------------------------------------------------
    const std::string st_s = format_u64(stage_number);
    const std::string tm_s = format_timer_mmss(elapsed_sec);
    const std::string rm_c = format_u64(room_idx + 1u);
    const std::string rm_t = format_u64(std::max(room_total, 1u));
    const std::string hdr = table.format_tr("fase.hud_fmt", std::array<NamedFormatArg, 2>{{{"num", st_s}, {"tempo", tm_s}}});
    const std::string rms = table.format_tr("fase.sala_fmt", std::array<NamedFormatArg, 2>{{{"cur", rm_c}, {"total", rm_t}}});
    TextStyle top_ts{};
    top_ts.font = FontId::TitleGothic;
    top_ts.size_px = 26.0f;
    top_ts.outline_px = 2.5f;
    top_ts.color = {1.30f, 1.20f, 0.96f, 1.0f};
    label_raw({safe.x + safe.w * 0.5f, safe.y + 4.0f}, hdr, top_ts, TextAlign::Center, 420.0f, 9.0f);
    TextStyle room_ts = hp_num_ts;
    room_ts.color = {1.18f, 1.12f, 1.02f, 0.95f};
    label_raw({safe.x + safe.w * 0.5f, safe.y + 38.0f}, rms, room_ts, TextAlign::Center, 260.0f, 9.0f);

    // -------------------------------------------------------------------------
    // 3. Mid-Right: Boxless Golden Serif Combo Counter (Shadow Hunter layout)
    // -------------------------------------------------------------------------
    if (hud.combo_count > 0u) {
        const std::string c_s = format_u64(hud.combo_count);
        const bool milestone = (hud.combo_count >= 100u || hud.combo_count >= 50u || hud.combo_count >= 25u || hud.combo_count >= 10u);
        TextStyle combo_ts{};
        combo_ts.font = FontId::TitleGothic;
        combo_ts.size_px = milestone ? 64.0f : 50.0f;
        combo_ts.outline_px = 3.0f;
        combo_ts.color = (hud.combo_count >= 50u)
            ? math::Vec4{1.42f, 1.12f, 0.28f, 1.0f}
            : math::Vec4{1.34f, 1.08f, 0.44f, 1.0f};
        label_raw(
            {safe.x + safe.w - 30.0f, safe.y + safe.h * 0.28f},
            table.format_tr("hud.combo_fmt", std::array<NamedFormatArg, 1>{{{"hits", c_s}}}),
            combo_ts,
            TextAlign::Right,
            380.0f,
            9.0f);
    }

    // -------------------------------------------------------------------------
    // 4. Thin Red HP Bars over Common Enemies
    // -------------------------------------------------------------------------
    for (const auto& eb : enemy_bars_norm) {
        const float ex = eb[0];
        const float ey = eb[1];
        const float er = math::saturate(eb[2]);
        const float ew = 86.0f;
        const float eh = 8.0f;
        solid_rect({ex - ew * 0.5f - 1.5f, ey - 1.5f, ew + 3.0f, eh + 3.0f}, {0.04f, 0.03f, 0.05f, 0.90f}, 8.30f);
        solid_rect({ex - ew * 0.5f, ey, ew, eh}, {0.14f, 0.04f, 0.06f, 0.92f}, 8.34f);
        if (er > 0.001f) {
            solid_rect({ex - ew * 0.5f, ey, ew * er, eh}, {0.88f, 0.14f, 0.18f, 0.98f}, 8.40f);
        }
    }

    // -------------------------------------------------------------------------
    // 5. Center Free of Skill Icons! Only auto-fading Stage Title Banner at start.
    // -------------------------------------------------------------------------
    if (stage_banner != nullptr && stage_banner->visible()) {
        const float a = stage_banner->alpha();
        const float bw = std::min(760.0f, safe.w - 160.0f);
        const float bh = 116.0f;
        const input::LogicalRect br{
            safe.x + (safe.w - bw) * 0.5f,
            safe.y + (safe.h - bh) * 0.36f,
            bw,
            bh
        };
        solid_rect(br, {0.04f, 0.03f, 0.06f, 0.72f * a}, 8.70f);
        solid_rect({br.x + 28.0f, br.y + 8.0f, br.w - 56.0f, 2.5f}, {0.88f, 0.72f, 0.36f, 0.92f * a}, 8.75f);
        solid_rect({br.x + 28.0f, br.y + br.h - 10.0f, br.w - 56.0f, 2.5f}, {0.88f, 0.72f, 0.36f, 0.92f * a}, 8.75f);

        TextStyle banner_ts{};
        banner_ts.font = FontId::TitleGothic;
        banner_ts.size_px = 46.0f;
        banner_ts.outline_px = 3.0f;
        banner_ts.color = {1.36f, 1.24f, 0.96f, a};
        label({br.x + br.w * 0.5f, br.y + 30.0f}, stage_banner->stage_key, banner_ts, TextAlign::Center, br.w - 48.0f, 9.2f);
    }

    // -------------------------------------------------------------------------
    // 6. Bottom-Center: Boss Bar (65% and 35% phase markers)
    // -------------------------------------------------------------------------
    if (hud.boss_active) {
        const float boss_w = std::min(820.0f, std::max(280.0f, safe.w - 520.0f));
        const float boss_h = 26.0f;
        const float boss_x = safe.x + (safe.w - boss_w) * 0.5f;
        const float boss_y = safe.y + safe.h - boss_h - 10.0f;
        const input::LogicalRect boss_rect{boss_x, boss_y, boss_w, boss_h};

        const std::string boss_name{table.tr(hud.boss_name_key.empty() ? "hud.boss_default" : hud.boss_name_key)};
        const std::string_view rkey = (hud.boss_phase >= 3u) ? "hud.roman.3" : (hud.boss_phase == 2u ? "hud.roman.2" : "hud.roman.1");
        const std::string boss_phase_roman{table.tr(rkey)};
        TextStyle boss_ts{};
        boss_ts.font = FontId::TitleGothic;
        boss_ts.size_px = 28.0f;
        boss_ts.outline_px = 2.5f;
        boss_ts.color = {1.34f, 1.24f, 1.04f, 1.0f};
        label_raw(
            {boss_x + boss_w * 0.5f, boss_y - 36.0f},
            table.format_tr("hud.boss_phase_fmt", std::array<NamedFormatArg, 2>{{{"nome", boss_name}, {"fase", boss_phase_roman}}}),
            boss_ts,
            TextAlign::Center,
            boss_w,
            9.0f);

        solid_rect({boss_rect.x - 4.0f, boss_rect.y - 4.0f, boss_rect.w + 8.0f, boss_rect.h + 8.0f}, {0.42f, 0.32f, 0.18f, 0.96f}, 8.30f);
        solid_rect(boss_rect, {0.06f, 0.02f, 0.03f, 0.96f}, 8.35f);
        const float boss_ratio = math::saturate(hud.boss_hp / std::max(hud.boss_max_hp, 1.0f));
        if (boss_ratio > 0.001f && p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad({boss_rect.x, boss_rect.y, boss_rect.w * boss_ratio, boss_rect.h}, p32_atlas_->uv_bar_blood, {1.0f, 1.0f, 1.0f, 1.0f}, 8.45f);
        }
        const math::Vec4 mcol{1.30f, 1.12f, 0.64f, 1.0f};
        solid_rect({boss_rect.x + boss_rect.w * 0.65f - 1.5f, boss_rect.y - 3.0f, 3.0f, boss_rect.h + 6.0f}, mcol, 8.70f);
        solid_rect({boss_rect.x + boss_rect.w * 0.35f - 1.5f, boss_rect.y - 3.0f, 3.0f, boss_rect.h + 6.0f}, mcol, 8.70f);
    }

    // -------------------------------------------------------------------------
    // 7. GO Indicator Arrow at Right Edge (when room is cleared)
    // -------------------------------------------------------------------------
    if (go_indicator_visible) {
        const float gw = 160.0f;
        const float gh = 86.0f;
        const float gx = safe.x + safe.w - gw - 16.0f;
        const float gy = safe.y + safe.h * 0.42f;
        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad({gx, gy, gw, gh}, p32_atlas_->uv_go_arrow, {1.15f, 1.08f, 0.96f, 0.98f}, 8.85f);
        }
        TextStyle go_ts{};
        go_ts.font = FontId::TitleGothic;
        go_ts.size_px = 38.0f;
        go_ts.outline_px = 3.0f;
        go_ts.color = {1.42f, 1.24f, 0.68f, 1.0f};
        label({gx + gw * 0.48f, gy - 42.0f}, "hud.go_seta", go_ts, TextAlign::Center, gw, 9.1f);
    }

    // -------------------------------------------------------------------------
    // 8. Touch Controls: Analog Virtual Joystick (NO arrow buttons!) + Circular Action Arc
    // -------------------------------------------------------------------------
    if (touch_pad != nullptr && (force_show_touch || touch_pad->should_render(input_.active_device))) {
        const float op = math::clamp(touch_pad->config().opacity, 0.2f, 1.0f);
        const input::VirtualJoystick& joy = touch_pad->joystick();
        const float jr = joy.base_radius;
        const float kr = jr * 0.46f;

        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad(
                {joy.base_center_x - jr, joy.base_center_y - jr, jr * 2.0f, jr * 2.0f},
                p32_atlas_->uv_joy_base,
                {1.0f, 1.0f, 1.0f, op * 0.88f},
                8.40f);
            const float kx = joy.base_center_x + joy.knob_offset_x;
            const float ky = joy.base_center_y + joy.knob_offset_y;
            emit_p32_quad(
                {kx - kr, ky - kr, kr * 2.0f, kr * 2.0f},
                p32_atlas_->uv_joy_knob,
                joy.active ? math::Vec4{1.22f, 1.12f, 0.90f, std::min(1.0f, op * 1.15f)} : math::Vec4{1.0f, 1.0f, 1.0f, op * 0.92f},
                8.60f);
        }

        for (const input::VirtualTouchButton& btn : touch_pad->buttons()) {
            const bool held = input_.is_held(btn.action);
            const bool is_slot4 = (btn.action == input::SemanticAction::Slot4);
            const float ea = math::saturate(op * (held ? 1.2f : 0.90f));
            math::Vec4 ring_tint{0.92f, 0.84f, 0.66f, ea};
            if (btn.is_primary_attack || is_slot4) {
                ring_tint = {
                    hud.hero_aura_color.x * 1.2f,
                    hud.hero_aura_color.y * 1.2f,
                    hud.hero_aura_color.z * 1.2f,
                    ea
                };
            }
            if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
                emit_ui_quad(btn.visual_rect, ui_atlas_->uv_touch_circle, ring_tint, 8.42f);
                // Slot icons live INSIDE the right-hand action arc (never in the center!)
                std::size_t slot_idx = 99u;
                if (btn.action == input::SemanticAction::Slot1) slot_idx = 0u;
                else if (btn.action == input::SemanticAction::Slot2) slot_idx = 1u;
                else if (btn.action == input::SemanticAction::Slot3) slot_idx = 2u;
                else if (btn.action == input::SemanticAction::Slot4) slot_idx = 3u;
                if (slot_idx < 4u && ui_atlas_->has_slot_icons) {
                    const float is = btn.visual_rect.w * 0.60f;
                    const input::LogicalRect ir{
                        btn.visual_rect.x + (btn.visual_rect.w - is) * 0.5f,
                        btn.visual_rect.y + (btn.visual_rect.h - is) * 0.5f,
                        is,
                        is
                    };
                    emit_ui_quad(ir, ui_atlas_->slot_uv(slot_idx), {1.0f, 1.0f, 1.0f, ea}, 8.54f);
                    const float cd = math::saturate(hud.slot_cooldown_ratio[slot_idx]);
                    if (cd > 0.001f) {
                        const float vh = ir.h * cd;
                        solid_rect({ir.x, ir.y + (ir.h - vh), ir.w, vh}, {0.03f, 0.02f, 0.06f, 0.72f}, 8.62f);
                    }
                } else if (btn.is_potion) {
                    const float is = btn.visual_rect.w * 0.56f;
                    emit_ui_quad(
                        {btn.visual_rect.x + (btn.visual_rect.w - is) * 0.5f, btn.visual_rect.y + (btn.visual_rect.h - is) * 0.5f - 4.0f, is, is},
                        ui_atlas_->uv_potion_icon,
                        {1.0f, 1.0f, 1.0f, ea},
                        8.55f);
                } else if (btn.is_primary_attack && ui_atlas_->has_slot_icons) {
                    const float is = btn.visual_rect.w * 0.58f;
                    emit_ui_quad(
                        {btn.visual_rect.x + (btn.visual_rect.w - is) * 0.5f, btn.visual_rect.y + (btn.visual_rect.h - is) * 0.5f, is, is},
                        ui_atlas_->slot_uv(0u),
                        {1.20f, 1.10f, 0.90f, ea},
                        8.55f);
                }
            }
            if (btn.action == input::SemanticAction::Pause || btn.action == input::SemanticAction::Jump || btn.action == input::SemanticAction::Dodge || btn.is_potion) {
                TextStyle bts{};
                bts.font = FontId::BodyUi;
                bts.size_px = 20.0f;
                bts.outline_px = 2.0f;
                bts.color = {1.30f, 1.24f, 1.12f, ea};
                const float ly = btn.is_potion
                    ? (btn.visual_rect.y + btn.visual_rect.h - 22.0f)
                    : (btn.visual_rect.y + (btn.visual_rect.h - bts.size_px) * 0.5f);
                if (btn.is_potion) {
                    label_raw({btn.visual_rect.x + btn.visual_rect.w * 0.5f, ly}, format_u64(hud.potions), bts, TextAlign::Center, btn.visual_rect.w, 9.0f);
                } else {
                    label({btn.visual_rect.x + btn.visual_rect.w * 0.5f, ly}, btn.label_key, bts, TextAlign::Center, btn.visual_rect.w + 16.0f, 9.0f);
                }
            }
        }
    }
}

// =============================================================================
// Escopo B — 6 New Proposal Screens (Structural Visual + Data, [A DETALHAR])
// =============================================================================

void UiContext::draw_hero_select_screen(HeroId selected_hero) {
    draw_menu_backdrop(0.38f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1560.0f, safe.w);
    const float ph = std::min(880.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};
    const auto& roster = hero_roster_entries();
    const auto& sel = roster[static_cast<std::size_t>(selected_hero)];

    PanelStyle ps{};
    ps.accent_color = sel.aura_color;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 54.0f;
    title_ts.outline_px = 2.5f;
    title_ts.color = {1.34f, 1.24f, 1.08f, 1.0f};
    label({pr.x + pr.w * 0.5f, pr.y + 38.0f}, "heroi.selecao.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    // Left: 5 Hero Portrait List
    const float list_x = pr.x + 64.0f;
    const float list_y = pr.y + 132.0f;
    for (std::size_t i = 0u; i < roster.size(); ++i) {
        const auto& h = roster[i];
        const bool is_sel = (h.id == selected_hero);
        const input::LogicalRect cr{list_x, list_y + static_cast<float>(i) * 124.0f, 320.0f, 108.0f};
        PanelStyle cs{};
        cs.accent_color = is_sel ? h.aura_color : math::Vec4{0.34f, 0.32f, 0.38f, 0.85f};
        cs.draw_border = true;
        panel(cr, cs, 8.20f);

        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad(
                {cr.x + 18.0f, cr.y + 16.0f, 76.0f, 76.0f},
                p32_atlas_->portrait_for(static_cast<std::uint8_t>(i)),
                h.unlocked_default ? math::Vec4{1.0f, 1.0f, 1.0f, 1.0f} : math::Vec4{0.48f, 0.46f, 0.52f, 0.90f},
                8.48f);
        }
        if (!h.unlocked_default && ui_atlas_ != nullptr && ui_atlas_->valid()) {
            emit_ui_quad({cr.x + 56.0f, cr.y + 52.0f, 34.0f, 34.0f}, ui_atlas_->uv_lock_icon, {0.95f, 0.92f, 0.96f, 1.0f}, 8.62f);
        }

        TextStyle nts{};
        nts.font = FontId::TitleGothic;
        nts.size_px = 26.0f;
        nts.outline_px = 2.0f;
        nts.color = is_sel ? math::Vec4{1.36f, 1.28f, 1.12f, 1.0f} : math::Vec4{1.10f, 1.06f, 1.00f, 0.95f};
        label({cr.x + 108.0f, cr.y + 24.0f}, h.name_key, nts, TextAlign::Left, 196.0f, 9.0f);

        TextStyle sts{};
        sts.font = FontId::BodyUi;
        sts.size_px = 20.0f;
        sts.outline_px = 1.8f;
        sts.color = h.unlocked_default ? math::Vec4{0.92f, 1.24f, 0.96f, 0.96f} : math::Vec4{0.96f, 0.88f, 0.88f, 0.85f};
        label({cr.x + 108.0f, cr.y + 60.0f}, h.unlocked_default ? "heroi.liberado" : "heroi.bloqueado", sts, TextAlign::Left, 196.0f, 9.0f);
    }

    // Center: Large Hero Spotlight with fiery aura glow behind
    const float cx = pr.x + pw * 0.50f;
    const float cy = pr.y + 460.0f;
    solid_rect({cx - 210.0f, cy - 280.0f, 420.0f, 520.0f}, {sel.aura_color.x * 0.48f, sel.aura_color.y * 0.48f, sel.aura_color.z * 0.48f, 0.24f}, 8.15f);
    if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
        const art::UvRect huv = (selected_hero == HeroId::Roderick) ? p32_atlas_->uv_hero_roderick : p32_atlas_->uv_hero_alaric;
        emit_p32_quad({cx - 220.0f, cy - 300.0f, 440.0f, 595.0f}, huv, {1.0f, 1.0f, 1.0f, 1.0f}, 8.55f);
    }

    // Right: Attributes & Skill Icons (Proposal [A DETALHAR])
    const input::LogicalRect info_r{pr.x + pw - 424.0f, list_y, 360.0f, 520.0f};
    PanelStyle is{};
    is.accent_color = sel.aura_color;
    is.draw_border = true;
    panel(info_r, is, 8.20f);
    TextStyle hts{};
    hts.font = FontId::TitleGothic;
    hts.size_px = 38.0f;
    hts.outline_px = 2.0f;
    hts.color = {1.34f, 1.24f, 1.08f, 1.0f};
    label({info_r.x + info_r.w * 0.5f, info_r.y + 34.0f}, sel.name_key, hts, TextAlign::Center, info_r.w - 40.0f, 9.0f);
    TextStyle bts{};
    bts.font = FontId::BodyUi;
    bts.size_px = 22.0f;
    bts.outline_px = 2.0f;
    bts.color = {1.20f, 1.14f, 1.06f, 1.0f};
    label({info_r.x + info_r.w * 0.5f, info_r.y + 84.0f}, sel.title_key, bts, TextAlign::Center, info_r.w - 40.0f, 9.0f);
    label({info_r.x + 36.0f, info_r.y + 136.0f}, "heroi.atributos", bts, TextAlign::Left, info_r.w - 72.0f, 9.0f);

    const std::array<std::uint32_t, 3> bars = {sel.preview_atk_pct, sel.preview_def_pct, sel.preview_spd_pct};
    for (std::size_t k = 0u; k < 3u; ++k) {
        const float by = info_r.y + 184.0f + static_cast<float>(k) * 44.0f;
        solid_rect({info_r.x + 36.0f, by, info_r.w - 72.0f, 18.0f}, {0.06f, 0.05f, 0.09f, 0.94f}, 8.35f);
        solid_rect({info_r.x + 36.0f, by, (info_r.w - 72.0f) * (static_cast<float>(bars[k]) / 100.0f), 18.0f}, sel.aura_color, 8.45f);
    }

    if (ui_atlas_ != nullptr && ui_atlas_->valid() && ui_atlas_->has_slot_icons) {
        for (std::size_t s = 0u; s < 4u; ++s) {
            emit_ui_quad({info_r.x + 36.0f + static_cast<float>(s) * 74.0f, info_r.y + 340.0f, 64.0f, 64.0f}, ui_atlas_->slot_uv(s), {1.0f, 1.0f, 1.0f, 1.0f}, 8.55f);
        }
    }
    (void)button_ex({info_r.x + 36.0f, info_r.y + 428.0f, info_r.w - 72.0f, 64.0f}, "heroi.selecionar", ButtonVisualState::Focus, sel.aura_color, true);
}

void UiContext::draw_equipment_screen(HeroId hero, const Loadout6& loadout, const WalletState& wallet) {
    draw_menu_backdrop(0.42f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1560.0f, safe.w);
    const float ph = std::min(880.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};
    const math::Vec4 accent = hero_aura_color(hero);

    PanelStyle ps{};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 50.0f;
    title_ts.outline_px = 2.5f;
    title_ts.color = {1.34f, 1.24f, 1.08f, 1.0f};
    label({pr.x + 68.0f, pr.y + 38.0f}, "equip.titulo", title_ts, TextAlign::Left, 480.0f, 9.0f);
    draw_wallet_bar(wallet, pr);

    // Center hero flanked by 6 equipment slots (3 left, 3 right)
    const float hx = pr.x + 410.0f;
    const float hy = pr.y + 480.0f;
    if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
        emit_p32_quad({hx - 180.0f, hy - 260.0f, 360.0f, 490.0f}, p32_atlas_->uv_hero_alaric, {1.0f, 1.0f, 1.0f, 1.0f}, 8.48f);
    }

    constexpr std::array<std::string_view, 6> kSlotKeys = {
        "equip.capacete", "equip.peitoral", "equip.botas",
        "equip.anel", "equip.colar", "equip.arma"
    };
    for (std::size_t i = 0u; i < 6u; ++i) {
        const bool left_col = (i < 3u);
        const float sx = left_col ? (pr.x + 86.0f) : (hx + 206.0f);
        const float sy = pr.y + 188.0f + static_cast<float>(i % 3u) * 168.0f;
        const input::LogicalRect sr{sx, sy, 128.0f, 128.0f};
        PanelStyle ss{};
        ss.accent_color = (i == 5u) ? rarity_accent(ItemRarity::Relic) : rarity_accent(static_cast<ItemRarity>(i % 4u));
        ss.draw_border = true;
        panel(sr, ss, 8.20f);
        if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
            emit_p32_quad({sr.x + 14.0f, sr.y + 14.0f, 100.0f, 100.0f}, p32_atlas_->uv_equip[i], {1.0f, 1.0f, 1.0f, 1.0f}, 8.50f);
        }
        TextStyle sts{};
        sts.font = FontId::BodyUi;
        sts.size_px = 20.0f;
        sts.outline_px = 2.0f;
        sts.color = {1.26f, 1.20f, 1.12f, 1.0f};
        label({sr.x + sr.w * 0.5f, sr.y + sr.h + 4.0f}, kSlotKeys[i], sts, TextAlign::Center, 160.0f, 9.0f);
    }

    // Right panel: Item grid + Upgrade button ([A DETALHAR])
    const input::LogicalRect gr{pr.x + pw - 580.0f, pr.y + 150.0f, 520.0f, 640.0f};
    PanelStyle gs{};
    gs.accent_color = accent;
    gs.draw_border = true;
    panel(gr, gs, 8.18f);
    for (std::size_t r = 0u; r < 3u; ++r) {
        for (std::size_t c = 0u; c < 4u; ++c) {
            const std::size_t idx = (r * 4u + c) % 6u;
            const input::LogicalRect cell{gr.x + 42.0f + static_cast<float>(c) * 112.0f, gr.y + 52.0f + static_cast<float>(r) * 112.0f, 96.0f, 96.0f};
            solid_rect(cell, {0.07f, 0.06f, 0.11f, 0.94f}, 8.30f);
            const math::Vec4 rc = rarity_accent(static_cast<ItemRarity>((r + c) % 5u));
            solid_rect({cell.x, cell.y, cell.w, 3.0f}, rc, 8.36f);
            if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
                emit_p32_quad({cell.x + 10.0f, cell.y + 10.0f, 76.0f, 76.0f}, p32_atlas_->uv_equip[idx], {1.0f, 1.0f, 1.0f, 1.0f}, 8.48f);
            }
        }
    }
    LocalizationTable& table = (loc_ != nullptr) ? *loc_ : default_localization();
    TextStyle cts{};
    cts.font = FontId::BodyUi;
    cts.size_px = 22.0f;
    cts.outline_px = 2.0f;
    cts.color = {1.26f, 1.20f, 1.10f, 1.0f};
    const std::string cost_s = format_u64(15u);
    label_raw(
        {gr.x + gr.w * 0.5f, gr.y + 420.0f},
        table.format_tr("equip.custo_fmt", std::array<NamedFormatArg, 1>{{{"qtd", cost_s}}}),
        cts,
        TextAlign::Center,
        gr.w - 48.0f,
        9.0f);
    (void)button_ex({gr.x + 56.0f, gr.y + 468.0f, gr.w - 112.0f, 66.0f}, "equip.melhorar", ButtonVisualState::Focus, accent, true);
    (void)button_ex({gr.x + 56.0f, gr.y + 548.0f, gr.w - 112.0f, 62.0f}, "equip.equipar", ButtonVisualState::Normal, accent, true);
    (void)loadout;
}

void UiContext::draw_mystic_shop_screen(const WalletState& wallet) {
    draw_menu_backdrop(0.45f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1560.0f, safe.w);
    const float ph = std::min(840.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};
    const math::Vec4 mystic_accent{0.68f, 0.34f, 0.96f, 1.0f};

    PanelStyle ps{};
    ps.accent_color = mystic_accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 52.0f;
    title_ts.outline_px = 2.5f;
    title_ts.color = {1.34f, 1.24f, 1.12f, 1.0f};
    label({pr.x + 68.0f, pr.y + 38.0f}, "loja_mistica.titulo", title_ts, TextAlign::Left, 520.0f, 9.0f);
    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 22.0f;
    sub_ts.outline_px = 2.0f;
    sub_ts.color = {1.18f, 1.10f, 1.26f, 0.96f};
    label({pr.x + 68.0f, pr.y + 104.0f}, "loja_mistica.subtitulo", sub_ts, TextAlign::Left, 680.0f, 9.0f);
    draw_wallet_bar(wallet, pr);

    constexpr std::array<std::string_view, 4> kArtKeys = {
        "loja_mistica.artefato_1", "loja_mistica.artefato_2", "loja_mistica.artefato_3", "loja_mistica.artefato_4"
    };
    const float cw = 310.0f;
    const float ch = 420.0f;
    const float gap = 30.0f;
    const float sx = pr.x + (pw - (cw * 4.0f + gap * 3.0f)) * 0.5f;
    const float sy = pr.y + 186.0f;
    for (std::size_t i = 0u; i < 4u; ++i) {
        const input::LogicalRect cr{sx + static_cast<float>(i) * (cw + gap), sy, cw, ch};
        PanelStyle cs{};
        cs.accent_color = (i == 0u) ? mystic_accent : math::Vec4{0.34f, 0.30f, 0.40f, 0.85f};
        cs.draw_border = true;
        panel(cr, cs, 8.20f);
        if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
            const art::UvRect uv = (i == 0u) ? ui_atlas_->uv_potion_icon : (i == 1u ? ui_atlas_->uv_rune_icon : (i == 2u ? ui_atlas_->uv_coin_icon : ui_atlas_->uv_lock_icon));
            emit_ui_quad({cr.x + (cr.w - 132.0f) * 0.5f, cr.y + 48.0f, 132.0f, 132.0f}, uv, (i == 3u) ? math::Vec4{0.68f, 0.66f, 0.72f, 0.90f} : math::Vec4{1.0f, 1.0f, 1.0f, 1.0f}, 8.50f);
        }
        TextStyle its{};
        its.font = FontId::BodyUi;
        its.size_px = 24.0f;
        its.outline_px = 2.0f;
        its.color = {1.28f, 1.22f, 1.16f, 1.0f};
        label({cr.x + cr.w * 0.5f, cr.y + 210.0f}, kArtKeys[i], its, TextAlign::Center, cr.w - 36.0f, 9.0f);
        label({cr.x + cr.w * 0.5f, cr.y + 252.0f}, "hud.badge_teste", sub_ts, TextAlign::Center, cr.w - 36.0f, 9.0f);

        const ButtonVisualState bst = (i == 0u) ? ButtonVisualState::Focus : (i == 2u ? ButtonVisualState::Pressed : (i == 3u ? ButtonVisualState::Disabled : ButtonVisualState::Normal));
        const std::string_view bkey = (i == 3u) ? "loja_mistica.sem_saldo" : "loja.comprar";
        (void)button_ex({cr.x + 28.0f, cr.y + cr.h - 96.0f, cr.w - 56.0f, 66.0f}, bkey, bst, mystic_accent, true);
    }
    (void)button_ex({pr.x + pr.w * 0.5f - 180.0f, pr.y + ph - 122.0f, 360.0f, 68.0f}, "opcoes.voltar", ButtonVisualState::Normal, mystic_accent, true);
}

void UiContext::draw_pvp_arena_screen(HeroId left_hero, HeroId right_hero) {
    draw_menu_backdrop(0.32f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const math::Vec4 left_aura = hero_aura_color(left_hero);
    const math::Vec4 right_aura = hero_aura_color(right_hero);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 58.0f;
    title_ts.outline_px = 3.0f;
    title_ts.color = {1.36f, 1.24f, 1.04f, 1.0f};
    label({safe.x + safe.w * 0.5f, safe.y + 18.0f}, "pvp.titulo", title_ts, TextAlign::Center, 720.0f, 9.0f);
    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 22.0f;
    sub_ts.outline_px = 2.0f;
    sub_ts.color = {1.20f, 1.14f, 1.06f, 1.0f};
    label({safe.x + safe.w * 0.5f, safe.y + 84.0f}, "pvp.subtitulo", sub_ts, TextAlign::Center, 820.0f, 9.0f);

    // Opposing fiery aura backdrops & full-body heroes
    const float ly = safe.y + 150.0f;
    solid_rect({safe.x + 80.0f, ly, 420.0f, 540.0f}, {left_aura.x * 0.5f, left_aura.y * 0.5f, left_aura.z * 0.5f, 0.25f}, 8.10f);
    solid_rect({safe.x + safe.w - 500.0f, ly, 420.0f, 540.0f}, {right_aura.x * 0.5f, right_aura.y * 0.5f, right_aura.z * 0.5f, 0.25f}, 8.10f);
    if (p32_atlas_ != nullptr && p32_atlas_->valid()) {
        emit_p32_quad({safe.x + 60.0f, ly - 10.0f, 460.0f, 620.0f}, p32_atlas_->uv_hero_alaric, {1.0f, 1.0f, 1.0f, 1.0f}, 8.50f);
        emit_p32_quad({safe.x + safe.w - 520.0f, ly - 10.0f, 460.0f, 620.0f}, p32_atlas_->uv_hero_roderick, {1.0f, 1.0f, 1.0f, 1.0f}, 8.50f);
    }

    // Center VS emblem & Ranking panel (test data)
    TextStyle vs_ts = title_ts;
    vs_ts.size_px = 92.0f;
    vs_ts.color = {1.42f, 1.18f, 0.42f, 1.0f};
    label({safe.x + safe.w * 0.5f, safe.y + 220.0f}, "pvp.versus", vs_ts, TextAlign::Center, 300.0f, 9.2f);

    const input::LogicalRect rpanel{safe.x + safe.w * 0.5f - 210.0f, safe.y + 370.0f, 420.0f, 290.0f};
    PanelStyle rps{};
    rps.accent_color = {0.88f, 0.72f, 0.34f, 0.90f};
    rps.draw_border = true;
    panel(rpanel, rps, 8.25f);
    label({rpanel.x + rpanel.w * 0.5f, rpanel.y + 32.0f}, "pvp.ranking", sub_ts, TextAlign::Center, rpanel.w - 48.0f, 9.0f);
    for (int i = 0; i < 3; ++i) {
        const float ry = rpanel.y + 84.0f + static_cast<float>(i) * 58.0f;
        solid_rect({rpanel.x + 34.0f, ry, rpanel.w - 68.0f, 44.0f}, {0.07f, 0.06f, 0.11f, 0.92f}, 8.38f);
        label_raw({rpanel.x + 54.0f, ry + 10.0f}, "#" + std::to_string(i + 1) + "  --- [A DETALHAR]", sub_ts, TextAlign::Left, rpanel.w - 108.0f, 9.0f);
    }
    (void)button_ex({safe.x + safe.w * 0.5f - 200.0f, safe.y + safe.h - 110.0f, 400.0f, 70.0f}, "pvp.desafiar", ButtonVisualState::Focus, left_aura, true);
}

void UiContext::draw_runes_orbit_screen(const RuneTreeState& tree, const math::Vec4& accent) {
    draw_menu_backdrop(0.45f);
    const input::LogicalRect safe = vp_.safe_bounds();
    const float pw = std::min(1560.0f, safe.w);
    const float ph = std::min(880.0f, safe.h);
    const input::LogicalRect pr{safe.x + (safe.w - pw) * 0.5f, safe.y + (safe.h - ph) * 0.5f, pw, ph};

    PanelStyle ps{};
    ps.accent_color = accent;
    ps.draw_border = true;
    panel(pr, ps, 8.0f);

    TextStyle title_ts{};
    title_ts.font = FontId::TitleGothic;
    title_ts.size_px = 52.0f;
    title_ts.outline_px = 2.5f;
    title_ts.color = {1.34f, 1.24f, 1.08f, 1.0f};
    label({pr.x + pr.w * 0.5f, pr.y + 38.0f}, "runa.titulo", title_ts, TextAlign::Center, pw - 96.0f, 9.0f);
    TextStyle sub_ts{};
    sub_ts.font = FontId::BodyUi;
    sub_ts.size_px = 22.0f;
    sub_ts.outline_px = 2.0f;
    sub_ts.color = {1.20f, 1.14f, 1.06f, 1.0f};
    label({pr.x + pr.w * 0.5f, pr.y + 102.0f}, "runa.subtitulo", sub_ts, TextAlign::Center, pw - 96.0f, 9.0f);

    const std::array<math::Vec4, 3> focus_cols = {{
        {0.92f, 0.22f, 0.26f, 1.0f}, // Attack
        {0.24f, 0.56f, 0.94f, 1.0f}, // Defense
        {0.94f, 0.74f, 0.22f, 1.0f}  // Drop
    }};

    // Draw inked vertical connectors & painted orbit nodes for the 3 focuses
    const input::LogicalRect area{pr.x + 80.0f, pr.y + 152.0f, pw - 480.0f, ph - 250.0f};
    for (const RuneNode& n : tree.nodes) {
        const float nx = area.x + n.norm_x * area.w;
        const float ny = area.y + n.norm_y * area.h;
        const float sz = n.is_core ? 104.0f : 78.0f;
        const bool is_sel = (n.id == tree.selected_node_id);
        const math::Vec4 fc = focus_cols[static_cast<std::size_t>(n.focus)];
        if (!n.is_core) {
            solid_rect({nx - 2.0f, area.y + 0.28f * area.h, 4.0f, std::max(0.0f, ny - (area.y + 0.28f * area.h))}, {fc.x * 0.65f, fc.y * 0.65f, fc.z * 0.65f, 0.85f}, 8.20f);
        }
        if (ui_atlas_ != nullptr && ui_atlas_->valid()) {
            emit_ui_quad({nx - sz * 0.5f, ny - sz * 0.5f, sz, sz}, ui_atlas_->uv_touch_circle, is_sel ? math::Vec4{fc.x * 1.3f, fc.y * 1.3f, fc.z * 1.3f, 1.0f} : fc, 8.48f);
            emit_ui_quad({nx - sz * 0.30f, ny - sz * 0.30f, sz * 0.60f, sz * 0.60f}, ui_atlas_->uv_rune_icon, is_sel ? math::Vec4{1.2f, 1.2f, 1.2f, 1.0f} : fc, 8.56f);
        }
        label({nx, ny + sz * 0.5f + 4.0f}, n.label_key, sub_ts, TextAlign::Center, 220.0f, 9.0f);
    }

    // Right detail panel
    const input::LogicalRect dp{pr.x + pw - 380.0f, pr.y + 180.0f, 320.0f, 520.0f};
    PanelStyle dps{};
    dps.accent_color = focus_cols[static_cast<std::size_t>(tree.active_focus)];
    dps.draw_border = true;
    panel(dp, dps, 8.20f);
    label({dp.x + dp.w * 0.5f, dp.y + 42.0f}, "runa.foco_total", sub_ts, TextAlign::Center, dp.w - 40.0f, 9.0f);
    (void)button_ex({dp.x + 28.0f, dp.y + 116.0f, dp.w - 56.0f, 68.0f}, "runa.foco.ataque", tree.active_focus == RuneFocus::Attack ? ButtonVisualState::Focus : ButtonVisualState::Normal, focus_cols[0], true);
    (void)button_ex({dp.x + 28.0f, dp.y + 206.0f, dp.w - 56.0f, 68.0f}, "runa.foco.defesa", tree.active_focus == RuneFocus::Defense ? ButtonVisualState::Focus : ButtonVisualState::Normal, focus_cols[1], true);
    (void)button_ex({dp.x + 28.0f, dp.y + 296.0f, dp.w - 56.0f, 68.0f}, "runa.foco.drop", tree.active_focus == RuneFocus::Drop ? ButtonVisualState::Focus : ButtonVisualState::Normal, focus_cols[2], true);
    (void)button_ex({dp.x + 28.0f, dp.y + 412.0f, dp.w - 56.0f, 64.0f}, "opcoes.voltar", ButtonVisualState::Normal, accent, true);
}

void UiContext::draw_room_threshold_arch(float logical_x, bool go_active, const math::Vec4& accent) {
    // Hand-drawn gothic stone threshold arch (no animated door leaf per §7.6)
    const float arch_w = 180.0f;
    const float arch_h = 560.0f;
    const float ax = logical_x - arch_w * 0.5f;
    const float ay = vp_.logical_h - arch_h - 48.0f;
    solid_rect({ax - 6.0f, ay, 24.0f, arch_h}, {0.14f, 0.12f, 0.18f, 0.96f}, 7.80f);
    solid_rect({ax + arch_w - 18.0f, ay, 24.0f, arch_h}, {0.14f, 0.12f, 0.18f, 0.96f}, 7.80f);
    solid_rect({ax - 12.0f, ay - 22.0f, arch_w + 24.0f, 34.0f}, {0.22f, 0.18f, 0.24f, 0.98f}, 7.85f);
    if (go_active) {
        solid_rect({ax + 18.0f, ay + 12.0f, arch_w - 36.0f, arch_h - 12.0f}, {accent.x * 0.45f, accent.y * 0.45f, accent.z * 0.45f, 0.22f}, 7.75f);
    }
}

} // namespace umbra::ui
