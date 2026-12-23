#include "umbra/audio/AudioDevice.hpp"
#include "umbra/math/Math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>

#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
#include <alsa/asoundlib.h>
#include <cerrno>
#endif

namespace umbra::audio {

namespace {

[[nodiscard]] constexpr uint32_t sanitize_sample_rate(uint32_t sr) noexcept {
    return (sr >= 8000u && sr <= 192000u) ? sr : 48000u;
}

[[nodiscard]] constexpr uint32_t sanitize_frames_per_buffer(uint32_t frames) noexcept {
    if (frames < 64u) {
        return 64u;
    }
    if (frames > 4096u) {
        return 4096u;
    }
    return frames;
}

struct PauseGuard {
    std::atomic<bool>& flag;
    bool active = false;

    ~PauseGuard() {
        if (active) {
            flag.store(false, std::memory_order_release);
        }
    }
};

#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
void convert_float_to_s16(
    std::span<const float> src,
    std::span<int16_t> dst) noexcept {
    const std::size_t n = std::min(src.size(), dst.size());
    for (std::size_t i = 0; i < n; ++i) {
        const float clamped = std::isfinite(src[i]) ? umbra::math::clamp(src[i], -1.0f, 1.0f) : 0.0f;
        const long quantized = std::lround(clamped * 32767.0f);
        dst[i] = static_cast<int16_t>(std::clamp(quantized, -32768L, 32767L));
    }
}
#endif

} // namespace

AudioDevice::AudioDevice(PositionalMixer2D& mixer, AudioDeviceConfig config)
    : mixer_(mixer),
      config_(config),
      sample_rate_(sanitize_sample_rate(config.sample_rate)),
      frames_per_buffer_(sanitize_frames_per_buffer(config.frames_per_buffer)) {
    const std::size_t stereo_samples = static_cast<std::size_t>(frames_per_buffer_) * 2u;
    mix_buffer_.resize(stereo_samples, 0.0f);
    pcm_s16_buffer_.resize(stereo_samples, int16_t{0});
}

AudioDevice::~AudioDevice() {
    stop();
}

std::string_view AudioDevice::backend_name() const noexcept {
    const auto kind = static_cast<BackendKind>(backend_kind_.load(std::memory_order_acquire));
    return kind == BackendKind::Alsa ? std::string_view{"ALSA"} : std::string_view{"NullCapture"};
}

bool AudioDevice::try_open_alsa() noexcept {
#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
    if (config_.prefer_null_device) {
        return false;
    }

    snd_pcm_t* pcm = nullptr;
    if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0 || pcm == nullptr) {
        return false;
    }

    snd_pcm_hw_params_t* hw_params = nullptr;
    if (snd_pcm_hw_params_malloc(&hw_params) < 0 || hw_params == nullptr) {
        snd_pcm_close(pcm);
        return false;
    }

    bool ok = true;
    ok = ok && (snd_pcm_hw_params_any(pcm, hw_params) >= 0);
    ok = ok && (snd_pcm_hw_params_set_access(pcm, hw_params, SND_PCM_ACCESS_RW_INTERLEAVED) >= 0);

    bool use_float = false;
    if (ok) {
        if (snd_pcm_hw_params_set_format(pcm, hw_params, SND_PCM_FORMAT_FLOAT_LE) >= 0) {
            use_float = true;
        } else if (snd_pcm_hw_params_set_format(pcm, hw_params, SND_PCM_FORMAT_S16_LE) >= 0) {
            use_float = false;
        } else {
            ok = false;
        }
    }

    ok = ok && (snd_pcm_hw_params_set_channels(pcm, hw_params, 2u) >= 0);

    unsigned int actual_rate = sample_rate_;
    ok = ok && (snd_pcm_hw_params_set_rate_near(pcm, hw_params, &actual_rate, nullptr) >= 0);

    snd_pcm_uframes_t period_frames = static_cast<snd_pcm_uframes_t>(frames_per_buffer_);
    ok = ok && (snd_pcm_hw_params_set_period_size_near(pcm, hw_params, &period_frames, nullptr) >= 0);

    snd_pcm_uframes_t buffer_frames = period_frames * 4u;
    if (ok) {
        (void)snd_pcm_hw_params_set_buffer_size_near(pcm, hw_params, &buffer_frames);
    }

    ok = ok && (snd_pcm_hw_params(pcm, hw_params) >= 0);
    snd_pcm_hw_params_free(hw_params);

    if (!ok || snd_pcm_prepare(pcm) < 0) {
        snd_pcm_close(pcm);
        return false;
    }

    sample_rate_ = sanitize_sample_rate(static_cast<uint32_t>(actual_rate));
    if (period_frames >= 64u && period_frames <= 4096u) {
        const auto negotiated = static_cast<uint32_t>(period_frames);
        if (negotiated != frames_per_buffer_) {
            try {
                frames_per_buffer_ = negotiated;
                const std::size_t stereo_samples = static_cast<std::size_t>(frames_per_buffer_) * 2u;
                mix_buffer_.assign(stereo_samples, 0.0f);
                pcm_s16_buffer_.assign(stereo_samples, int16_t{0});
            } catch (...) {
                snd_pcm_close(pcm);
                return false;
            }
        }
    }

    alsa_handle_ = static_cast<void*>(pcm);
    alsa_uses_float_ = use_float;
    return true;
#else
    return false;
#endif
}

void AudioDevice::close_alsa() noexcept {
#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
    if (alsa_handle_ != nullptr) {
        auto* pcm = static_cast<snd_pcm_t*>(alsa_handle_);
        snd_pcm_drop(pcm);
        snd_pcm_close(pcm);
        alsa_handle_ = nullptr;
    }
#else
    alsa_handle_ = nullptr;
#endif
}

bool AudioDevice::start() noexcept {
    if (running_.load(std::memory_order_acquire) || worker_thread_.joinable()) {
        return true;
    }

    stop_requested_.store(false, std::memory_order_release);
    pause_null_thread_.store(false, std::memory_order_release);
    null_in_mixer_.store(false, std::memory_order_release);

    const bool opened_alsa = try_open_alsa();
    backend_kind_.store(
        static_cast<uint8_t>(opened_alsa ? BackendKind::Alsa : BackendKind::NullCapture),
        std::memory_order_release);

    running_.store(true, std::memory_order_release);
    try {
        if (opened_alsa) {
            worker_thread_ = std::thread(&AudioDevice::alsa_thread_main, this);
        } else {
            worker_thread_ = std::thread(&AudioDevice::null_thread_main, this);
        }
    } catch (...) {
        running_.store(false, std::memory_order_release);
        close_alsa();
        backend_kind_.store(static_cast<uint8_t>(BackendKind::NullCapture), std::memory_order_release);
        return false;
    }

    return true;
}

void AudioDevice::stop() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    pause_null_thread_.store(false, std::memory_order_release);

    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }

    close_alsa();
    running_.store(false, std::memory_order_release);
    null_in_mixer_.store(false, std::memory_order_release);
}

void AudioDevice::alsa_thread_main() noexcept {
#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
    auto* pcm = static_cast<snd_pcm_t*>(alsa_handle_);
    if (pcm == nullptr) {
        running_.store(false, std::memory_order_release);
        return;
    }

    const std::span<float> mix_span{mix_buffer_};
    const std::span<int16_t> s16_span{pcm_s16_buffer_};

    while (!stop_requested_.load(std::memory_order_acquire)) {
        // Lock-free, zero-allocation mix directly from SPSC command queue + 64-voice pool
        mixer_.mix_stereo(mix_span, sample_rate_);

        if (!alsa_uses_float_) {
            convert_float_to_s16(mix_span, s16_span);
        }

        std::size_t frame_offset = 0u;
        const std::size_t total_frames = static_cast<std::size_t>(frames_per_buffer_);
        while (frame_offset < total_frames && !stop_requested_.load(std::memory_order_acquire)) {
            const snd_pcm_uframes_t remaining = static_cast<snd_pcm_uframes_t>(total_frames - frame_offset);
            const void* data_ptr = alsa_uses_float_
                ? static_cast<const void*>(mix_span.data() + frame_offset * 2u)
                : static_cast<const void*>(s16_span.data() + frame_offset * 2u);

            const snd_pcm_sframes_t written = snd_pcm_writei(pcm, data_ptr, remaining);
            if (written == -EAGAIN) {
                continue;
            }
            if (written < 0) {
                const int recovered = snd_pcm_recover(pcm, static_cast<int>(written), 1);
                if (recovered < 0) {
                    running_.store(false, std::memory_order_release);
                    return;
                }
                continue;
            }
            if (written == 0) {
                continue;
            }

            frame_offset += static_cast<std::size_t>(written);
            frames_mixed_.fetch_add(static_cast<uint64_t>(written), std::memory_order_relaxed);
        }
    }
#endif
    running_.store(false, std::memory_order_release);
}

void AudioDevice::null_thread_main() noexcept {
    const std::span<float> mix_span{mix_buffer_};
    const auto block_us = static_cast<int64_t>(
        (static_cast<uint64_t>(frames_per_buffer_) * 1000000ull) / static_cast<uint64_t>(sample_rate_));
    const auto sleep_dur = std::chrono::microseconds(std::max<int64_t>(block_us, 500));

    while (!stop_requested_.load(std::memory_order_acquire)) {
        null_in_mixer_.store(true, std::memory_order_seq_cst);
        if (pause_null_thread_.load(std::memory_order_seq_cst)) {
            null_in_mixer_.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
            continue;
        }

        // Lock-free, zero-allocation mix in fixed-size pre-allocated block
        mixer_.mix_stereo(mix_span, sample_rate_);
        frames_mixed_.fetch_add(static_cast<uint64_t>(frames_per_buffer_), std::memory_order_relaxed);

        null_in_mixer_.store(false, std::memory_order_release);
        std::this_thread::sleep_for(sleep_dur);
    }

    null_in_mixer_.store(false, std::memory_order_release);
    running_.store(false, std::memory_order_release);
}

uint32_t AudioDevice::pump_frames_deterministic(
    uint32_t num_frames,
    std::vector<float>* out_capture_lr) {
    if (num_frames == 0u) {
        return 0u;
    }

    PauseGuard pause_guard{pause_null_thread_, false};
    if (running_.load(std::memory_order_acquire)) {
        const auto kind = static_cast<BackendKind>(backend_kind_.load(std::memory_order_acquire));
        if (kind == BackendKind::Alsa) {
            stop();
        } else {
            pause_null_thread_.store(true, std::memory_order_seq_cst);
            pause_guard.active = true;
            while (null_in_mixer_.load(std::memory_order_seq_cst) &&
                   running_.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
        }
    }

    if (out_capture_lr != nullptr) {
        out_capture_lr->reserve(out_capture_lr->size() + static_cast<std::size_t>(num_frames) * 2u);
    }

    uint32_t remaining = num_frames;
    while (remaining > 0u) {
        const uint32_t chunk = std::min(remaining, frames_per_buffer_);
        const std::span<float> block{mix_buffer_.data(), static_cast<std::size_t>(chunk) * 2u};
        mixer_.mix_stereo(block, sample_rate_);
        if (out_capture_lr != nullptr) {
            out_capture_lr->insert(out_capture_lr->end(), block.begin(), block.end());
        }
        frames_mixed_.fetch_add(static_cast<uint64_t>(chunk), std::memory_order_relaxed);
        remaining -= chunk;
    }

    return num_frames;
}

} // namespace umbra::audio
