#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::art {

inline constexpr std::uint32_t kFlipbookSidecarVersion = 1u;
inline constexpr std::uint32_t kMaxFlipbookAtlasDimension = 2048u;
inline constexpr std::uint32_t kMaxResidentFlipbookAtlases = 4u;
inline constexpr std::size_t kMaxEventsPerTick = 16u;

struct UvRect {
    float u = 0.0f; // normalized X offset [0, 1]
    float v = 0.0f; // normalized Y offset [0, 1] (top-down)
    float w = 1.0f; // normalized width (0, 1]
    float h = 1.0f; // normalized height (0, 1]
};

struct PixelRect {
    std::uint32_t x = 0u;
    std::uint32_t y = 0u;
    std::uint32_t w = 0u;
    std::uint32_t h = 0u;
};

enum class FlipbookLoopMode : std::uint8_t {
    Loop = 0u,
    Once = 1u,
    PingPong = 2u
};

// Blood/wound visual severity scale (S0-S4) compatible with docs/decisoes-2026-12-24/grau-de-sangue.md.
enum class BloodSeverity : std::uint8_t {
    S0_None = 0u,
    S1_Light = 1u,
    S2_Heavy = 2u,
    S3_Major = 3u,
    S4_Climax = 4u
};

enum class BloodAccessibility : std::uint8_t {
    Full = 0u,
    Reduced = 1u,
    Off = 2u
};

/// Direct RGBA8 atlas texture (4 bytes/px; 2048x2048 = 16 MB).
/// Never expands to MultiLayerSprite25D (56 B/px).
struct FlipbookAtlas {
    std::uint64_t atlas_id = 0u;
    std::uint64_t content_version = 1u;
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;

    std::vector<std::uint8_t> albedo_rgba8{};
    std::vector<std::uint8_t> normal_rgba8{};   // optional companion map (RGBA8)
    std::vector<std::uint8_t> drmo_rgba8{};     // optional companion map (RGBA8)
    std::vector<std::uint8_t> emissive_rgba8{}; // optional companion map (RGBA8)

    [[nodiscard]] bool valid() const noexcept {
        if (width == 0u || height == 0u ||
            width > kMaxFlipbookAtlasDimension || height > kMaxFlipbookAtlasDimension) {
            return false;
        }
        const std::size_t expected =
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
        return albedo_rgba8.size() == expected;
    }

    [[nodiscard]] std::size_t memory_bytes() const noexcept {
        return albedo_rgba8.size() + normal_rgba8.size() + drmo_rgba8.size() + emissive_rgba8.size();
    }
};

struct FlipbookEvent {
    std::string name{};
};

struct FlipbookSocket {
    std::string name{};
    math::Vec2 canvas_px{}; // pixel coordinate inside frame canvas (top-left origin)
};

struct FlipbookHurtRegion {
    std::string id{};
    PixelRect canvas_rect{}; // rectangle inside frame canvas (top-left origin)
    bool is_weak_point = false;
};

struct FlipbookFrame {
    PixelRect atlas_rect{};
    UvRect uv{};
    std::uint32_t duration_ticks = 0u; // duration in 120 Hz simulation ticks (irregular per frame)
    std::uint32_t canvas_w = 0u;
    std::uint32_t canvas_h = 0u;
    std::vector<FlipbookEvent> events{};
    std::vector<FlipbookSocket> sockets{};
    std::vector<FlipbookHurtRegion> hurt_regions{};
};

struct FlipbookClip {
    std::uint32_t version = kFlipbookSidecarVersion;
    std::string clip_name{};
    std::string subject{};
    std::string movement{};
    std::string control{}; // mandatory: every clip is paired to its triggering control
    std::string atlas_path{};
    std::uint32_t atlas_width = 0u;
    std::uint32_t atlas_height = 0u;
    std::uint32_t canvas_width = 0u;
    std::uint32_t canvas_height = 0u;
    math::Vec2 pivot{0.5f, 1.0f}; // grounded default (0.5, 1.0); flying uses (0.5, 0.5)
    FlipbookLoopMode loop = FlipbookLoopMode::Once;
    std::vector<FlipbookFrame> frames{};
};

struct LocalizedHitInput {
    math::Vec2 impact_world_pos{};
    float force = 0.0f;
    float angle_rad = 0.0f;
    BloodSeverity base_severity = BloodSeverity::S1_Light;
    BloodAccessibility accessibility = BloodAccessibility::Full;
};

struct LocalizedDamageEvent {
    std::string_view region_id{};
    float force = 0.0f;
    float angle_rad = 0.0f;
    math::Vec2 impact_world_pos{};
    math::Vec2 impact_canvas_px{};
    bool is_weak_point = false;
    BloodSeverity effective_severity = BloodSeverity::S0_None;
    std::uint32_t suggested_particle_budget = 0u;
};

/// Deterministic 120 Hz flipbook player.
/// Designed as a direct ECS component: zero heap allocations during tick().
class FlipbookPlayer {
public:
    FlipbookPlayer() noexcept = default;

    void play(const FlipbookClip& clip, bool restart = true) noexcept;
    void pause() noexcept;
    void resume() noexcept;
    void set_speed(float scale) noexcept;

    /// Advance exactly 1 simulation tick (120 Hz). Never allocates.
    void tick() noexcept;

    [[nodiscard]] const FlipbookFrame& current_frame() const noexcept;
    [[nodiscard]] std::uint32_t current_frame_index() const noexcept { return frame_index_; }
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] bool playing() const noexcept { return playing_ && !paused_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] float speed() const noexcept { return speed_; }
    [[nodiscard]] const FlipbookClip* clip() const noexcept { return clip_; }

    /// Events emitted on the frame(s) entered during the most recent tick() call.
    [[nodiscard]] std::span<const std::string_view> last_tick_events() const noexcept {
        return {fired_events_.data(), fired_event_count_};
    }

private:
    void clear_fired_events() noexcept { fired_event_count_ = 0u; }
    void emit_frame_events(const FlipbookFrame& frame) noexcept;
    void step_to_next_frame() noexcept;

    const FlipbookClip* clip_ = nullptr;
    std::uint32_t frame_index_ = 0u;
    double tick_accum_ = 0.0;
    float speed_ = 1.0f;
    std::int8_t ping_pong_dir_ = 1;
    bool playing_ = false;
    bool paused_ = false;
    bool finished_ = false;
    bool entered_current_frame_ = false;

    std::array<std::string_view, kMaxEventsPerTick> fired_events_{};
    std::uint8_t fired_event_count_ = 0u;
};

// =============================================================================
// Atlas Loading (Direct RGBA8 — <= 2048x2048)
// =============================================================================

[[nodiscard]] std::uint64_t next_flipbook_atlas_id() noexcept;

[[nodiscard]] std::expected<FlipbookAtlas, std::string> create_flipbook_atlas_rgba8(
    std::uint32_t width,
    std::uint32_t height,
    std::vector<std::uint8_t> albedo_rgba8);

[[nodiscard]] std::expected<FlipbookAtlas, std::string> load_flipbook_atlas_png(
    const std::string& albedo_png,
    const std::string& normal_png = {},
    const std::string& drmo_png = {},
    const std::string& emissive_png = {});

// =============================================================================
// Sidecar JSON Contract & Validation
// =============================================================================

[[nodiscard]] std::string_view flipbook_loop_mode_name(FlipbookLoopMode mode) noexcept;
[[nodiscard]] std::optional<FlipbookLoopMode> parse_flipbook_loop_mode(std::string_view s) noexcept;

/// Validates clip invariants (version, control, locked proportion, atlas bounds, duration_ticks > 0, named entries).
[[nodiscard]] std::expected<void, std::string> validate_flipbook_clip(
    const FlipbookClip& clip,
    std::uint32_t atlas_w = 0u,
    std::uint32_t atlas_h = 0u);

/// Recomputes normalized uv_rect on all frames from atlas_rect and atlas dimensions.
void recompute_flipbook_uvs(FlipbookClip& clip, std::uint32_t atlas_w, std::uint32_t atlas_h) noexcept;

[[nodiscard]] std::expected<FlipbookClip, std::string> load_flipbook_sidecar_json(
    std::string_view json_text,
    std::uint32_t atlas_w = 0u,
    std::uint32_t atlas_h = 0u);

[[nodiscard]] std::expected<FlipbookClip, std::string> load_flipbook_sidecar_file(
    const std::string& path,
    std::uint32_t atlas_w = 0u,
    std::uint32_t atlas_h = 0u);

[[nodiscard]] std::string serialize_flipbook_sidecar_json(const FlipbookClip& clip);

// =============================================================================
// Pivot, Socket & Localized Damage Resolution (S0-S4 compatible, zero-alloc)
// =============================================================================

/// Computes world-space center of a sprite quad given its anchor world_pivot_pos, size, pivot and flip_x.
[[nodiscard]] math::Vec2 flipbook_world_center(
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    math::Vec2 pivot,
    bool flip_x) noexcept;

/// Converts a canvas pixel coordinate (top-left origin) into world space respecting pivot and flip_x.
[[nodiscard]] math::Vec2 flipbook_canvas_px_to_world(
    const FlipbookClip& clip,
    math::Vec2 canvas_px,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept;

/// Converts a world-space point into frame canvas pixel coordinates (top-left origin) respecting pivot and flip_x.
[[nodiscard]] math::Vec2 flipbook_world_to_canvas_px(
    const FlipbookClip& clip,
    math::Vec2 world_pos,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept;

/// Resolves a named socket on the frame to world coordinates (respecting pivot & flip_x).
[[nodiscard]] std::optional<math::Vec2> resolve_flipbook_socket_world(
    const FlipbookClip& clip,
    const FlipbookFrame& frame,
    std::string_view socket_name,
    math::Vec2 world_pivot_pos,
    math::Vec2 world_size,
    bool flip_x) noexcept;

/// Maps base blood severity + accessibility setting to effective severity & particle budget (grau-de-sangue.md).
[[nodiscard]] BloodSeverity resolve_blood_severity(
    BloodSeverity base,
    BloodAccessibility accessibility) noexcept;

[[nodiscard]] std::uint32_t blood_particle_budget(
    BloodSeverity effective,
    BloodAccessibility accessibility) noexcept;

/// Resolves a world-space impact point against the current frame's hurt_regions (respecting flip_x & pivot).
[[nodiscard]] std::optional<LocalizedDamageEvent> resolve_localized_hit(
    const FlipbookClip& clip,
    const FlipbookFrame& frame,
    math::Vec2 target_world_pivot,
    math::Vec2 target_world_size,
    bool target_flip_x,
    const LocalizedHitInput& hit) noexcept;

} // namespace umbra::art
