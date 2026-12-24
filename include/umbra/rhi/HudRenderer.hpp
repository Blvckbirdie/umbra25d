#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace umbra::rhi {

struct MinimapRoomHud {
    int32_t grid_x = 0;
    int32_t grid_y = 0;
    bool visited = false;
    bool current = false;
    bool cleared = false;
    bool has_checkpoint = false;
    bool is_boss = false;
};

struct HudState {
    float player_hp = 100.0f;
    float player_max_hp = 100.0f;
    uint32_t combo_count = 0;
    uint32_t perfect_dodges = 0;

    std::string room_name{};

    bool boss_active = false;
    std::string boss_name{};
    float boss_hp = 0.0f;
    float boss_max_hp = 1.0f;
    uint8_t boss_phase = 1;

    std::vector<MinimapRoomHud> minimap_rooms{};

    std::string banner_text{};
    float banner_alpha = 0.0f;

    bool paused = false;
    bool victory = false;
    bool game_over = false;
};

class HudRenderer {
public:
    static void composite_rgb8(
        std::span<uint8_t> rgb8,
        uint32_t width,
        uint32_t height,
        const HudState& hud) noexcept;

    static void rasterize_rgba8(
        std::span<uint8_t> rgba8,
        uint32_t width,
        uint32_t height,
        const HudState& hud) noexcept;

    [[nodiscard]] static bool save_rgb8_ppm(
        const std::string& path,
        std::span<const uint8_t> rgb8,
        uint32_t width,
        uint32_t height);
};

} // namespace umbra::rhi
