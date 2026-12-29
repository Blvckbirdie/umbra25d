#pragma once

#include "umbra/audio/Audio2D.hpp"

#include <atomic>
#include <cstdint>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

namespace umbra::audio {

class BgmStreamer;
class AudioMixerGraph;

struct AudioDeviceConfig {
    uint32_t sample_rate = 48000;
    uint32_t frames_per_buffer = 256;
    bool prefer_null_device = false;
};

class AudioDevice {
public:
    explicit AudioDevice(PositionalMixer2D& mixer, AudioDeviceConfig config = {});
    ~AudioDevice();

    AudioDevice(const AudioDevice&) = delete;
    AudioDevice& operator=(const AudioDevice&) = delete;
    AudioDevice(AudioDevice&&) = delete;
    AudioDevice& operator=(AudioDevice&&) = delete;

    void attach_bgm(BgmStreamer* bgm) noexcept;
    void attach_mixer_graph(AudioMixerGraph* graph) noexcept;

    [[nodiscard]] BgmStreamer* attached_bgm() const noexcept {
        return bgm_.load(std::memory_order_acquire);
    }
    [[nodiscard]] AudioMixerGraph* attached_mixer_graph() const noexcept {
        return mixer_graph_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool start() noexcept;
    void stop() noexcept;

    uint32_t pump_frames_deterministic(
        uint32_t num_frames,
        std::vector<float>* out_capture_lr = nullptr);

    [[nodiscard]] std::string_view backend_name() const noexcept;
    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] uint64_t frames_mixed() const noexcept { return frames_mixed_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint32_t sample_rate() const noexcept { return sample_rate_.load(std::memory_order_acquire); }
    [[nodiscard]] uint32_t frames_per_buffer() const noexcept { return frames_per_buffer_.load(std::memory_order_acquire); }

    void render_rt_callback(std::span<float> interleaved_lr) noexcept;
    [[nodiscard]] bool should_stop_rt() const noexcept { return stop_requested_.load(std::memory_order_acquire); }
    void record_rt_frames(uint64_t frames) noexcept { frames_mixed_.fetch_add(frames, std::memory_order_relaxed); }

private:
    enum class BackendKind : uint8_t {
        NullCapture = 0,
        Alsa = 1,
        WinMM = 2,
        AAudio = 3
    };

    void mix_block(std::span<float> interleaved_lr) noexcept;

    bool try_open_aaudio() noexcept;
    void close_aaudio() noexcept;

    bool try_open_alsa() noexcept;
    void close_alsa() noexcept;
    void alsa_thread_main() noexcept;

    bool try_open_winmm() noexcept;
    void close_winmm() noexcept;
    void winmm_thread_main() noexcept;

    void null_thread_main() noexcept;

    PositionalMixer2D& mixer_;
    std::atomic<BgmStreamer*> bgm_{nullptr};
    std::atomic<AudioMixerGraph*> mixer_graph_{nullptr};
    std::atomic<uint32_t> in_bgm_callback_{0u};
    AudioDeviceConfig config_{};
    std::atomic<uint32_t> sample_rate_{48000u};
    std::atomic<uint32_t> frames_per_buffer_{256u};

    std::vector<float> mix_buffer_{};
    std::vector<float> sfx_scratch_lr_{};
    std::vector<float> bgm_scratch_lr_{};
    std::vector<int16_t> pcm_s16_buffer_{};

    [[maybe_unused]] void* aaudio_stream_ = nullptr;

    [[maybe_unused]] void* alsa_handle_ = nullptr;
    [[maybe_unused]] bool alsa_uses_float_ = true;

    [[maybe_unused]] void* winmm_handle_ = nullptr;
    [[maybe_unused]] void* winmm_event_ = nullptr;

    std::thread worker_thread_{};
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> pause_null_thread_{false};
    std::atomic<bool> null_in_mixer_{false};
    std::atomic<uint8_t> backend_kind_{static_cast<uint8_t>(BackendKind::NullCapture)};
    std::atomic<uint64_t> frames_mixed_{0};
};

} // namespace umbra::audio
