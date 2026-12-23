#pragma once

#include "umbra/audio/Audio2D.hpp"

#include <atomic>
#include <cstdint>
#include <string_view>
#include <thread>
#include <vector>

namespace umbra::audio {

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

    [[nodiscard]] bool start() noexcept;
    void stop() noexcept;

    uint32_t pump_frames_deterministic(
        uint32_t num_frames,
        std::vector<float>* out_capture_lr = nullptr);

    [[nodiscard]] std::string_view backend_name() const noexcept;
    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] uint64_t frames_mixed() const noexcept { return frames_mixed_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint32_t sample_rate() const noexcept { return sample_rate_; }
    [[nodiscard]] uint32_t frames_per_buffer() const noexcept { return frames_per_buffer_; }

private:
    enum class BackendKind : uint8_t {
        NullCapture = 0,
        Alsa = 1
    };

    bool try_open_alsa() noexcept;
    void close_alsa() noexcept;
    void alsa_thread_main() noexcept;
    void null_thread_main() noexcept;

    PositionalMixer2D& mixer_;
    AudioDeviceConfig config_{};
    uint32_t sample_rate_ = 48000;
    uint32_t frames_per_buffer_ = 256;

    std::vector<float> mix_buffer_{};
    std::vector<int16_t> pcm_s16_buffer_{};

    void* alsa_handle_ = nullptr;
    [[maybe_unused]] bool alsa_uses_float_ = true;

    std::thread worker_thread_{};
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> pause_null_thread_{false};
    std::atomic<bool> null_in_mixer_{false};
    std::atomic<uint8_t> backend_kind_{static_cast<uint8_t>(BackendKind::NullCapture)};
    std::atomic<uint64_t> frames_mixed_{0};
};

} // namespace umbra::audio
