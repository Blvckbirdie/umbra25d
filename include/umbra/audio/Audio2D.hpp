#pragma once

#include "umbra/math/Math.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace umbra::audio {

inline constexpr std::size_t kCacheLineBytes = 64;
inline constexpr std::size_t kMaxVoices = 64;
inline constexpr std::size_t kMaxPcmClips = 32;

enum class AudioCmdType : uint8_t {
    PlaySfx = 0,
    StopAll = 1,
    SetListener = 2
};

enum class SynthWaveform : uint8_t {
    Sine = 0,
    Triangle = 1,
    Sawtooth = 2,
    Square = 3,
    Noise = 4,
    PcmBuffer = 5
};

struct AudioCmd {
    AudioCmdType type = AudioCmdType::PlaySfx;
    SynthWaveform waveform = SynthWaveform::Sine;
    uint16_t clip_id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float gain = 1.0f;
    float pitch_hz = 440.0f;
    float duration_sec = 0.15f;
    float ref_dist = 2.0f;
    float max_dist = 20.0f;

    [[nodiscard]] static constexpr AudioCmd play_sfx(
        float pos_x,
        float pos_y,
        float volume = 1.0f,
        float freq_hz = 440.0f,
        float duration = 0.15f,
        SynthWaveform wave = SynthWaveform::Sine,
        float ref_distance = 2.0f,
        float max_distance = 20.0f) noexcept {
        return {
            AudioCmdType::PlaySfx,
            wave,
            0u,
            pos_x,
            pos_y,
            volume,
            freq_hz,
            duration,
            ref_distance,
            max_distance
        };
    }

    [[nodiscard]] static constexpr AudioCmd play_pcm(
        uint16_t pcm_clip_id,
        float pos_x,
        float pos_y,
        float volume = 1.0f,
        float pitch_mult = 1.0f,
        float ref_distance = 2.0f,
        float max_distance = 20.0f) noexcept {
        return {
            AudioCmdType::PlaySfx,
            SynthWaveform::PcmBuffer,
            pcm_clip_id,
            pos_x,
            pos_y,
            volume,
            pitch_mult,
            0.0f,
            ref_distance,
            max_distance
        };
    }

    [[nodiscard]] static constexpr AudioCmd set_listener(
        float pos_x,
        float pos_y,
        float pan_radius = 10.0f) noexcept {
        return {
            AudioCmdType::SetListener,
            SynthWaveform::Sine,
            0u,
            pos_x,
            pos_y,
            1.0f,
            0.0f,
            0.0f,
            pan_radius,
            0.0f
        };
    }

    [[nodiscard]] static constexpr AudioCmd stop_all() noexcept {
        return {
            AudioCmdType::StopAll,
            SynthWaveform::Sine,
            0u,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f
        };
    }
};

static_assert(sizeof(AudioCmd) == 32, "AudioCmd must remain a compact 32-byte POD");
static_assert(std::is_trivially_copyable_v<AudioCmd>, "AudioCmd must be trivially copyable");
static_assert(std::is_standard_layout_v<AudioCmd>, "AudioCmd must have standard layout");

template <std::size_t Capacity = 256>
class AudioCommandQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "AudioCommandQueue Capacity must be a power of two >= 2");

public:
    static constexpr std::size_t kCapacity = Capacity;
    static constexpr std::size_t kMask = Capacity - 1;

    AudioCommandQueue() noexcept = default;
    AudioCommandQueue(const AudioCommandQueue&) = delete;
    AudioCommandQueue& operator=(const AudioCommandQueue&) = delete;

    [[nodiscard]] bool push(const AudioCmd& cmd) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t head = head_.load(std::memory_order_acquire);
        if ((tail - head) >= Capacity) {
            return false;
        }
        buffer_[tail & kMask] = cmd;
        tail_.store(tail + 1u, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool pop(AudioCmd& out) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        if (head == tail) {
            return false;
        }
        out = buffer_[head & kMask];
        head_.store(head + 1u, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool empty() const noexcept {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t size_approx() const noexcept {
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        const std::size_t head = head_.load(std::memory_order_acquire);
        return tail - head;
    }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    alignas(kCacheLineBytes) std::atomic<std::size_t> head_{0};
    alignas(kCacheLineBytes) std::atomic<std::size_t> tail_{0};
    alignas(kCacheLineBytes) std::array<AudioCmd, Capacity> buffer_{};
};

struct StereoGains {
    float left = 0.0f;
    float right = 0.0f;
};

class PositionalMixer2D {
public:
    PositionalMixer2D() noexcept = default;

    [[nodiscard]] bool submit(const AudioCmd& cmd) noexcept {
        return queue_.push(cmd);
    }

    void apply_command(const AudioCmd& cmd) noexcept;

    template <std::size_t Capacity>
    void drain_queue(AudioCommandQueue<Capacity>& external_queue) noexcept {
        AudioCmd cmd{};
        while (external_queue.pop(cmd)) {
            apply_command(cmd);
        }
    }

    bool register_pcm_clip(uint16_t clip_id, std::span<const float> mono_samples) noexcept;

    void mix_stereo(std::span<float> interleaved_lr, uint32_t sample_rate) noexcept;

    void set_master_gain(float gain) noexcept {
        const float safe = std::isfinite(gain) ? umbra::math::clamp(gain, 0.0f, 2.0f) : 1.0f;
        master_gain_.store(safe, std::memory_order_relaxed);
    }
    void set_rolloff(float rolloff) noexcept {
        const float safe = (std::isfinite(rolloff) && rolloff > 0.0f) ? rolloff : 0.0f;
        rolloff_.store(safe, std::memory_order_relaxed);
    }
    void set_pan_radius(float radius) noexcept {
        const float safe = (std::isfinite(radius) && radius > 1e-4f) ? radius : 10.0f;
        pan_radius_.store(safe, std::memory_order_relaxed);
    }

    [[nodiscard]] uint32_t active_voice_count() const noexcept;
    [[nodiscard]] umbra::math::Vec2 listener_position() const noexcept {
        return {
            listener_pos_x_.load(std::memory_order_relaxed),
            listener_pos_y_.load(std::memory_order_relaxed)
        };
    }
    [[nodiscard]] float pan_radius() const noexcept { return pan_radius_.load(std::memory_order_relaxed); }
    [[nodiscard]] AudioCommandQueue<256>& command_queue() noexcept { return queue_; }

    [[nodiscard]] static StereoGains compute_constant_power_pan(
        float emitter_x,
        float listener_x,
        float pan_radius) noexcept;

    [[nodiscard]] static float compute_distance_attenuation(
        float dist,
        float ref_dist,
        float max_dist,
        float rolloff = 1.0f) noexcept;

private:
    struct AtomicPcmClip {
        std::atomic<const float*> data{nullptr};
        std::atomic<std::size_t> size{0u};
    };

    struct VoicePool {
        std::array<uint8_t, kMaxVoices> active{};
        std::array<SynthWaveform, kMaxVoices> waveform{};
        std::array<uint16_t, kMaxVoices> clip_id{};
        std::array<float, kMaxVoices> pos_x{};
        std::array<float, kMaxVoices> pos_y{};
        std::array<float, kMaxVoices> base_gain{};
        std::array<float, kMaxVoices> cur_gain_l{};
        std::array<float, kMaxVoices> cur_gain_r{};
        std::array<float, kMaxVoices> phase{};
        std::array<float, kMaxVoices> pitch_hz{};
        std::array<float, kMaxVoices> elapsed_sec{};
        std::array<float, kMaxVoices> duration_sec{};
        std::array<float, kMaxVoices> ref_dist{};
        std::array<float, kMaxVoices> max_dist{};
        std::array<float, kMaxVoices> lp_state{};
        std::array<uint32_t, kMaxVoices> rng_state{};
        std::array<uint64_t, kMaxVoices> birth_order{};
    };

    [[nodiscard]] std::size_t allocate_voice_slot() noexcept;
    [[nodiscard]] std::span<const float> load_pcm_clip(uint16_t clip_id) const noexcept;
    void refresh_active_voice_count() noexcept;

    AudioCommandQueue<256> queue_{};
    VoicePool voices_{};
    std::array<AtomicPcmClip, kMaxPcmClips> pcm_clips_{};

    std::atomic<float> listener_pos_x_{0.0f};
    std::atomic<float> listener_pos_y_{0.0f};
    std::atomic<float> pan_radius_{10.0f};
    std::atomic<float> rolloff_{1.0f};
    std::atomic<float> master_gain_{1.0f};
    std::atomic<uint32_t> active_voice_count_{0u};
    uint64_t next_birth_order_ = 1;
};

} // namespace umbra::audio
