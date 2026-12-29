#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::audio {

class BgmStreamer {
public:
    explicit BgmStreamer(uint32_t target_sample_rate = 48000);
    ~BgmStreamer() = default;

    BgmStreamer(const BgmStreamer&) = delete;
    BgmStreamer& operator=(const BgmStreamer&) = delete;
    BgmStreamer(BgmStreamer&&) = delete;
    BgmStreamer& operator=(BgmStreamer&&) = delete;

    [[nodiscard]] std::expected<void, std::string> load_ogg_file(
        const std::string& path,
        float crossfade_sec = 0.0f);

    [[nodiscard]] std::expected<void, std::string> load_ogg_from_memory(
        std::span<const uint8_t> bytes,
        std::string_view name = "memory.ogg",
        float crossfade_sec = 0.0f);

    [[nodiscard]] std::expected<void, std::string> load_wav_file(
        const std::string& path,
        float crossfade_sec = 0.0f);

    [[nodiscard]] std::expected<void, std::string> load_file(
        const std::string& path,
        float crossfade_sec = 0.0f);

    void load_procedural_cathedral_bgm(
        uint32_t sample_rate = 48000,
        float crossfade_sec = 0.0f);

    void load_procedural_forest_bgm(
        uint32_t sample_rate = 48000,
        float crossfade_sec = 0.0f);

    void load_procedural_boss_bgm(
        uint32_t sample_rate = 48000,
        float crossfade_sec = 0.0f);

    [[nodiscard]] std::expected<void, std::string> crossfade_to_track(
        const std::string& path,
        float crossfade_sec = 1.25f);

    void crossfade_to_track(
        std::span<const float> stereo_lr,
        uint32_t sample_rate,
        std::string_view name,
        float crossfade_sec = 1.25f);

    void crossfade_to_procedural_cathedral(
        float crossfade_sec = 1.25f,
        uint32_t sample_rate = 48000);

    void crossfade_to_procedural_forest(
        float crossfade_sec = 1.25f,
        uint32_t sample_rate = 48000);

    void crossfade_to_procedural_boss(
        float crossfade_sec = 1.25f,
        uint32_t sample_rate = 48000);

    // Real-time audio thread entry point: lock-free, zero heap allocations.
    void mix_additive_stereo(std::span<float> interleaved_lr, uint32_t sample_rate) noexcept;

    void set_volume(float volume) noexcept;
    [[nodiscard]] float volume() const noexcept { return target_volume_.load(std::memory_order_relaxed); }

    void set_paused(bool paused) noexcept { paused_.store(paused, std::memory_order_release); }
    [[nodiscard]] bool is_paused() const noexcept { return paused_.load(std::memory_order_acquire); }

    void stop() noexcept;

    [[nodiscard]] bool is_playing() const noexcept;
    [[nodiscard]] std::string_view track_name() const noexcept { return current_track_name_; }
    [[nodiscard]] uint32_t target_sample_rate() const noexcept { return target_sample_rate_; }

    [[nodiscard]] static constexpr bool has_ogg_support() noexcept {
#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG
        return true;
#else
        return false;
#endif
    }

private:
    static constexpr uint8_t kSlotCount = 4u;
    static constexpr uint8_t kInvalidSlot = 0xFFu;
    static constexpr uint64_t kNoPendingCmd = 0u;

    struct TrackSlot {
        std::vector<float> stereo_lr{};
        uint32_t sample_rate = 48000;
    };

    [[nodiscard]] uint8_t acquire_free_slot() const noexcept;
    void publish_slot(
        uint8_t slot_idx,
        std::vector<float>&& stereo_lr,
        uint32_t sample_rate,
        std::string_view name,
        float crossfade_sec);

    uint32_t target_sample_rate_ = 48000;
    std::array<TrackSlot, kSlotCount> slots_{};
    std::string current_track_name_{};

    // Main-thread -> RT-thread lock-free handoff (bit 63 = valid, bits 32..39 = slot, bits 0..31 = fade float bits)
    std::atomic<uint64_t> pending_cmd_{kNoPendingCmd};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> has_loaded_track_{false};

    // RT-thread owned playback state (read by main thread via atomics for slot safety)
    std::atomic<uint8_t> rt_claimed_slot_{kInvalidSlot};
    std::atomic<uint8_t> rt_active_slot_{kInvalidSlot};
    std::atomic<uint8_t> rt_fadeout_slot_{kInvalidSlot};
    double rt_active_frame_ = 0.0;
    double rt_fadeout_frame_ = 0.0;
    float rt_fade_progress_ = 1.0f;
    float rt_fade_duration_ = 0.0f;
    float rt_smoothed_vol_ = 0.55f;

    std::atomic<float> target_volume_{0.55f};
    std::atomic<bool> paused_{false};
};

} // namespace umbra::audio
