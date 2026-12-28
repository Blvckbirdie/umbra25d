#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::profiler {

// ============================================================================
// Frame Graph Recorder & GPU/CPU Pass Timing
// ============================================================================

struct FramePassDesc {
    std::string name{};
    std::vector<std::string> reads{};
    std::vector<std::string> writes{};
    double cpu_ms = 0.0;
    double gpu_ms = 0.0;
    uint32_t draw_calls = 0u;
    uint64_t bytes_allocated = 0u;
};

struct FrameGraphPlan {
    bool valid = true;
    std::vector<std::string> execution_order{};
    std::string error{};
};

class FrameGraphProfiler {
public:
    void begin_frame(uint64_t frame_index);
    void record_pass(FramePassDesc pass);
    void end_frame(double total_cpu_ms, double total_gpu_ms = 0.0);

    /// Resolve ordem topológica dos passes (detecta ciclos de dependência).
    [[nodiscard]] static FrameGraphPlan compile_order(std::span<const FramePassDesc> passes);

    [[nodiscard]] std::span<const FramePassDesc> last_passes() const noexcept { return last_passes_; }
    [[nodiscard]] std::span<const float> history_cpu_ms() const noexcept { return history_cpu_ms_; }
    [[nodiscard]] std::span<const float> history_gpu_ms() const noexcept { return history_gpu_ms_; }
    [[nodiscard]] uint64_t frame_index() const noexcept { return frame_index_; }
    [[nodiscard]] double last_total_cpu_ms() const noexcept { return last_total_cpu_ms_; }
    [[nodiscard]] double last_total_gpu_ms() const noexcept { return last_total_gpu_ms_; }

    /// Exporta relatório JSON (compatível com painéis de análise de frame/GPU).
    [[nodiscard]] std::string export_json() const;

private:
    static constexpr std::size_t kHistorySize = 240u;
    uint64_t frame_index_ = 0u;
    std::vector<FramePassDesc> current_passes_{};
    std::vector<FramePassDesc> last_passes_{};
    std::vector<float> history_cpu_ms_{};
    std::vector<float> history_gpu_ms_{};
    double last_total_cpu_ms_ = 0.0;
    double last_total_gpu_ms_ = 0.0;
};

// ============================================================================
// Collision / Hitbox / Hurtbox / Velocity & Frame Histogram Overlay
// ============================================================================

struct DebugBox2D {
    math::Aabb2D bounds{};
    uint8_t r = 255u;
    uint8_t g = 60u;
    uint8_t b = 60u;
    bool filled = false;
};

struct DebugOverlaySnapshot {
    math::Vec2 camera_pos{};
    float viewport_world_height = 10.0f;
    std::vector<physics::StaticCollider2D> colliders{};
    std::vector<physics::SlopeCollider2D> slopes{};
    std::vector<DebugBox2D> hitboxes{};
    std::vector<DebugBox2D> hurtboxes{};
    std::vector<std::pair<math::Vec2, math::Vec2>> velocity_vectors{}; // origin, vel
    std::vector<float> frame_ms_histogram{};
};

class DebugOverlay2D {
public:
    static void composite_rgb8(
        std::span<uint8_t> rgb8,
        uint32_t width,
        uint32_t height,
        const DebugOverlaySnapshot& snap);
};

// ============================================================================
// Deterministic Input Recorder & Replay (Binary + CRC32 + State Hash Check)
// ============================================================================

struct RecordedInputFrame {
    uint32_t tick = 0u;
    float move_x = 0.0f;
    uint16_t button_mask = 0u; // bit0=jump_held, bit1=jump_press, bit2=jump_rel, bit3=down, bit4=backdash, bit5=attack
    uint16_t reserved = 0u;
    uint64_t state_hash = 0u; // opcional: hash de estado para detectar dessincronização

    [[nodiscard]] static RecordedInputFrame from_character_input(
        uint32_t tick_idx,
        const physics::CharacterInput& inp,
        uint64_t hash = 0u) noexcept;
    [[nodiscard]] physics::CharacterInput to_character_input() const noexcept;
};

class InputReplayLog {
public:
    static constexpr uint32_t kMagic = 0x52504C59u; // 'RPLY'
    static constexpr uint32_t kVersion = 1u;

    void clear();
    void set_seed(uint64_t seed) noexcept { seed_ = seed; }
    [[nodiscard]] uint64_t seed() const noexcept { return seed_; }

    void record(const RecordedInputFrame& frame);
    [[nodiscard]] const RecordedInputFrame* frame_at(std::size_t idx) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return frames_.size(); }

    /// Verifica se o hash de estado no tick coincide com o gravado (0 = ignorar).
    [[nodiscard]] bool verify_state_hash(std::size_t idx, uint64_t live_hash) const noexcept;

    [[nodiscard]] std::vector<uint8_t> serialize() const;
    [[nodiscard]] static std::expected<InputReplayLog, std::string> deserialize(std::span<const uint8_t> bytes);
    [[nodiscard]] std::expected<void, std::string> save_file(const std::string& path) const;
    [[nodiscard]] static std::expected<InputReplayLog, std::string> load_file(const std::string& path);

    [[nodiscard]] static uint32_t crc32(std::span<const uint8_t> data) noexcept;

private:
    uint64_t seed_ = 0u;
    std::vector<RecordedInputFrame> frames_{};
};

} // namespace umbra::profiler
