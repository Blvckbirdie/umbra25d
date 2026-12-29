#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/audio/BgmStreamer.hpp"
#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <span>

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#endif

#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
#include <alsa/asoundlib.h>
#include <cerrno>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#if defined(_MSC_VER)
#pragma comment(lib, "winmm.lib")
#endif
#endif

namespace umbra::audio {

namespace {

[[maybe_unused]] inline constexpr std::size_t kWinMmRingCount = 3u;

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

#if (defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA) || defined(_WIN32)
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

[[nodiscard]] inline float soft_clip_c1(float x) noexcept {
    if (!std::isfinite(x)) {
        return 0.0f;
    }
    constexpr float kKnee = 0.85f;
    constexpr float kHeadroom = 1.0f - kKnee;
    const float ax = std::abs(x);
    if (ax <= kKnee) {
        return x;
    }
    const float shaped = kKnee + kHeadroom * std::tanh((ax - kKnee) / kHeadroom);
    return x < 0.0f ? -shaped : shaped;
}

} // namespace

AudioDevice::AudioDevice(PositionalMixer2D& mixer, AudioDeviceConfig config)
    : mixer_(mixer),
      config_(config),
      sample_rate_(sanitize_sample_rate(config.sample_rate)),
      frames_per_buffer_(sanitize_frames_per_buffer(config.frames_per_buffer)) {
    const std::size_t stereo_samples =
        static_cast<std::size_t>(frames_per_buffer_.load(std::memory_order_relaxed)) * 2u;
    mix_buffer_.resize(stereo_samples, 0.0f);
    // Max sanitized frames_per_buffer is 4096 stereo frames -> 8192 floats guarantees zero RT alloc.
    sfx_scratch_lr_.resize(8192u, 0.0f);
    bgm_scratch_lr_.resize(8192u, 0.0f);
#if defined(_WIN32)
    pcm_s16_buffer_.resize(stereo_samples * kWinMmRingCount, int16_t{0});
#else
    pcm_s16_buffer_.resize(stereo_samples, int16_t{0});
#endif
}

AudioDevice::~AudioDevice() {
    stop();
}

void AudioDevice::attach_bgm(BgmStreamer* bgm) noexcept {
    bgm_.store(bgm, std::memory_order_seq_cst);
    // Ensure any in-flight RT callback using the previous BgmStreamer* exits before returning.
    if (running_.load(std::memory_order_acquire)) {
        while (in_bgm_callback_.load(std::memory_order_seq_cst) != 0u &&
               running_.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
    }
}

void AudioDevice::attach_mixer_graph(AudioMixerGraph* graph) noexcept {
    mixer_graph_.store(graph, std::memory_order_seq_cst);
    if (running_.load(std::memory_order_acquire)) {
        while (in_bgm_callback_.load(std::memory_order_seq_cst) != 0u &&
               running_.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
    }
}

std::string_view AudioDevice::backend_name() const noexcept {
    const auto kind = static_cast<BackendKind>(backend_kind_.load(std::memory_order_acquire));
    switch (kind) {
        case BackendKind::Alsa:
            return std::string_view{"ALSA"};
        case BackendKind::WinMM:
            return std::string_view{"WinMM"};
        case BackendKind::AAudio:
            return std::string_view{"AAudio"};
        case BackendKind::NullCapture:
        default:
            return std::string_view{"NullCapture"};
    }
}

void AudioDevice::render_rt_callback(std::span<float> interleaved_lr) noexcept {
    // Chunk into blocks <= 4096 stereo frames (8192 floats) so preallocated scratch buffers never resize.
    constexpr std::size_t kMaxChunkSamples = 8192u;
    std::size_t offset = 0u;
    while (offset < interleaved_lr.size()) {
        const std::size_t n = std::min(kMaxChunkSamples, interleaved_lr.size() - offset);
        mix_block(interleaved_lr.subspan(offset, n));
        offset += n;
    }
}

#if defined(__ANDROID__)
namespace {
aaudio_data_callback_result_t umbra_aaudio_data_cb(
    AAudioStream* /*stream*/,
    void* user_data,
    void* audio_data,
    int32_t num_frames) noexcept {
    auto* self = static_cast<AudioDevice*>(user_data);
    if (self == nullptr || self->should_stop_rt()) {
        return AAUDIO_CALLBACK_RESULT_STOP;
    }
    if (audio_data != nullptr && num_frames > 0) {
        const std::size_t samples = static_cast<std::size_t>(num_frames) * 2u;
        self->render_rt_callback(std::span<float>{static_cast<float*>(audio_data), samples});
        self->record_rt_frames(static_cast<uint64_t>(num_frames));
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
} // namespace
#endif

bool AudioDevice::try_open_aaudio() noexcept {
#if defined(__ANDROID__)
    if (config_.prefer_null_device) {
        return false;
    }
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || builder == nullptr) {
        return false;
    }
    const int32_t target_sr = static_cast<int32_t>(sample_rate_.load(std::memory_order_acquire));
    const int32_t target_fpb = static_cast<int32_t>(frames_per_buffer_.load(std::memory_order_acquire));
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setSampleRate(builder, target_sr);
    AAudioStreamBuilder_setFramesPerDataCallback(builder, target_fpb);
    AAudioStreamBuilder_setDataCallback(builder, &umbra_aaudio_data_cb, this);

    AAudioStream* stream = nullptr;
    const aaudio_result_t open_res = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (open_res != AAUDIO_OK || stream == nullptr) {
        return false;
    }
    const int32_t actual_sr = AAudioStream_getSampleRate(stream);
    if (actual_sr > 0) {
        sample_rate_.store(sanitize_sample_rate(static_cast<uint32_t>(actual_sr)), std::memory_order_release);
    }
    aaudio_stream_ = static_cast<void*>(stream);
    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
        AAudioStream_close(stream);
        aaudio_stream_ = nullptr;
        return false;
    }
    return true;
#else
    return false;
#endif
}

void AudioDevice::close_aaudio() noexcept {
#if defined(__ANDROID__)
    if (aaudio_stream_ != nullptr) {
        auto* stream = static_cast<AAudioStream*>(aaudio_stream_);
        (void)AAudioStream_requestStop(stream);
        (void)AAudioStream_close(stream);
        aaudio_stream_ = nullptr;
    }
#else
    aaudio_stream_ = nullptr;
#endif
}

void AudioDevice::mix_block(std::span<float> interleaved_lr) noexcept {
    const uint32_t sr = sample_rate_.load(std::memory_order_acquire);

    in_bgm_callback_.fetch_add(1u, std::memory_order_seq_cst);
    AudioMixerGraph* graph = mixer_graph_.load(std::memory_order_seq_cst);
    BgmStreamer* bgm = bgm_.load(std::memory_order_seq_cst);

    if (graph != nullptr && interleaved_lr.size() <= sfx_scratch_lr_.size()) {
        const std::size_t n = interleaved_lr.size();
        std::span<float> sfx_buf{sfx_scratch_lr_.data(), n};
        std::span<float> bgm_buf{bgm_scratch_lr_.data(), n};
        std::fill_n(sfx_buf.data(), n, 0.0f);
        std::fill_n(bgm_buf.data(), n, 0.0f);
        mixer_.mix_stereo(sfx_buf, sr);
        if (bgm != nullptr) {
            bgm->mix_additive_stereo(bgm_buf, sr);
        }
        std::array<std::span<const float>, static_cast<std::size_t>(AudioBusId::Count)> inputs{};
        inputs[static_cast<std::size_t>(AudioBusId::Sfx)] = sfx_buf;
        inputs[static_cast<std::size_t>(AudioBusId::Music)] = bgm_buf;
        graph->process_master(inputs, interleaved_lr, sr);
        for (float& s : interleaved_lr) {
            s = soft_clip_c1(s);
        }
    } else {
        // Legacy direct path when no AudioMixerGraph is attached
        mixer_.mix_stereo(interleaved_lr, sr);
        if (bgm != nullptr) {
            bgm->mix_additive_stereo(interleaved_lr, sr);
            for (float& s : interleaved_lr) {
                s = soft_clip_c1(s);
            }
        }
    }
    in_bgm_callback_.fetch_sub(1u, std::memory_order_release);
}

bool AudioDevice::try_open_alsa() noexcept {
#if defined(UMBRA_HAS_ALSA) && UMBRA_HAS_ALSA
    if (config_.prefer_null_device) {
        return false;
    }

    snd_pcm_t* pcm = nullptr;
    if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0 || pcm == nullptr) {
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

    unsigned int actual_rate = sample_rate_.load(std::memory_order_acquire);
    ok = ok && (snd_pcm_hw_params_set_rate_near(pcm, hw_params, &actual_rate, nullptr) >= 0);

    const uint32_t cur_frames = frames_per_buffer_.load(std::memory_order_acquire);
    snd_pcm_uframes_t period_frames = static_cast<snd_pcm_uframes_t>(cur_frames);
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

    sample_rate_.store(sanitize_sample_rate(static_cast<uint32_t>(actual_rate)), std::memory_order_release);
    if (period_frames >= 64u && period_frames <= 4096u) {
        const auto negotiated = static_cast<uint32_t>(period_frames);
        if (negotiated != cur_frames) {
            try {
                const std::size_t stereo_samples = static_cast<std::size_t>(negotiated) * 2u;
                mix_buffer_.assign(stereo_samples, 0.0f);
                pcm_s16_buffer_.assign(stereo_samples, int16_t{0});
                frames_per_buffer_.store(negotiated, std::memory_order_release);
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

bool AudioDevice::try_open_winmm() noexcept {
#if !defined(UMBRA_HAS_ALSA) || !UMBRA_HAS_ALSA
#if defined(_WIN32)
    if (config_.prefer_null_device) {
        return false;
    }

    HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    if (ev == nullptr) {
        return false;
    }

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 2u;
    wfx.nSamplesPerSec = static_cast<DWORD>(sample_rate_.load(std::memory_order_acquire));
    wfx.wBitsPerSample = 16u;
    wfx.nBlockAlign = static_cast<WORD>(wfx.nChannels * (wfx.wBitsPerSample / 8u));
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * static_cast<DWORD>(wfx.nBlockAlign);
    wfx.cbSize = 0u;

    HWAVEOUT hwo = nullptr;
    const MMRESULT open_res = waveOutOpen(
        &hwo,
        WAVE_MAPPER,
        &wfx,
        reinterpret_cast<DWORD_PTR>(ev),
        0u,
        CALLBACK_EVENT);
    if (open_res != MMSYSERR_NOERROR || hwo == nullptr) {
        CloseHandle(ev);
        return false;
    }

    const std::size_t required_s16 =
        static_cast<std::size_t>(frames_per_buffer_.load(std::memory_order_acquire)) * 2u * kWinMmRingCount;
    if (pcm_s16_buffer_.size() < required_s16) {
        try {
            pcm_s16_buffer_.assign(required_s16, int16_t{0});
        } catch (...) {
            waveOutClose(hwo);
            CloseHandle(ev);
            return false;
        }
    }

    winmm_handle_ = static_cast<void*>(hwo);
    winmm_event_ = static_cast<void*>(ev);
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

void AudioDevice::close_winmm() noexcept {
#if !defined(UMBRA_HAS_ALSA) || !UMBRA_HAS_ALSA
#if defined(_WIN32)
    if (winmm_handle_ != nullptr) {
        auto hwo = static_cast<HWAVEOUT>(winmm_handle_);
        waveOutReset(hwo);
        waveOutClose(hwo);
        winmm_handle_ = nullptr;
    }
    if (winmm_event_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(winmm_event_));
        winmm_event_ = nullptr;
    }
#else
    winmm_handle_ = nullptr;
    winmm_event_ = nullptr;
#endif
#else
    winmm_handle_ = nullptr;
    winmm_event_ = nullptr;
#endif
}

bool AudioDevice::start() noexcept {
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }
    if (worker_thread_.joinable()) {
        // Reclaim previously exited worker thread and backend handles cleanly
        stop();
    }

    stop_requested_.store(false, std::memory_order_release);
    pause_null_thread_.store(false, std::memory_order_release);
    null_in_mixer_.store(false, std::memory_order_release);

    BackendKind selected = BackendKind::NullCapture;
    if (try_open_aaudio()) {
        selected = BackendKind::AAudio;
    } else if (try_open_alsa()) {
        selected = BackendKind::Alsa;
    } else if (try_open_winmm()) {
        selected = BackendKind::WinMM;
    }

    backend_kind_.store(static_cast<uint8_t>(selected), std::memory_order_release);
    running_.store(true, std::memory_order_release);

    if (selected == BackendKind::AAudio) {
        // AAudio drives rendering on its own high-priority RT audio callback thread.
        return true;
    }

    try {
        if (selected == BackendKind::Alsa) {
            worker_thread_ = std::thread(&AudioDevice::alsa_thread_main, this);
        } else if (selected == BackendKind::WinMM) {
            worker_thread_ = std::thread(&AudioDevice::winmm_thread_main, this);
        } else {
            worker_thread_ = std::thread(&AudioDevice::null_thread_main, this);
        }
    } catch (...) {
        running_.store(false, std::memory_order_release);
        close_aaudio();
        close_alsa();
        close_winmm();
        backend_kind_.store(static_cast<uint8_t>(BackendKind::NullCapture), std::memory_order_release);
        return false;
    }

    return true;
}

void AudioDevice::stop() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    pause_null_thread_.store(false, std::memory_order_release);

#if !defined(UMBRA_HAS_ALSA) || !UMBRA_HAS_ALSA
#if defined(_WIN32)
    if (winmm_event_ != nullptr) {
        SetEvent(static_cast<HANDLE>(winmm_event_));
    }
#endif
#endif

    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }

    close_aaudio();
    close_alsa();
    close_winmm();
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
    const std::size_t total_frames =
        static_cast<std::size_t>(frames_per_buffer_.load(std::memory_order_acquire));

    while (!stop_requested_.load(std::memory_order_acquire)) {
        mix_block(mix_span);

        if (!alsa_uses_float_) {
            convert_float_to_s16(mix_span, s16_span);
        }

        std::size_t frame_offset = 0u;
        while (frame_offset < total_frames && !stop_requested_.load(std::memory_order_acquire)) {
            const snd_pcm_uframes_t remaining = static_cast<snd_pcm_uframes_t>(total_frames - frame_offset);
            const void* data_ptr = alsa_uses_float_
                ? static_cast<const void*>(mix_span.data() + frame_offset * 2u)
                : static_cast<const void*>(s16_span.data() + frame_offset * 2u);

            const snd_pcm_sframes_t written = snd_pcm_writei(pcm, data_ptr, remaining);
            if (written == -EAGAIN || written == 0) {
                // Bounded 20ms wait avoids 100% CPU busy-spin and guarantees stop() never deadlocks
                const int wait_res = snd_pcm_wait(pcm, 20);
                if (wait_res < 0 && wait_res != -EINTR) {
                    const int recovered = snd_pcm_recover(pcm, wait_res, 1);
                    if (recovered < 0) {
                        running_.store(false, std::memory_order_release);
                        return;
                    }
                }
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

            frame_offset += static_cast<std::size_t>(written);
            frames_mixed_.fetch_add(static_cast<uint64_t>(written), std::memory_order_relaxed);
        }
    }
#endif
    running_.store(false, std::memory_order_release);
}

void AudioDevice::winmm_thread_main() noexcept {
#if !defined(UMBRA_HAS_ALSA) || !UMBRA_HAS_ALSA
#if defined(_WIN32)
    auto hwo = static_cast<HWAVEOUT>(winmm_handle_);
    auto ev = static_cast<HANDLE>(winmm_event_);
    if (hwo == nullptr || ev == nullptr) {
        running_.store(false, std::memory_order_release);
        return;
    }

    const uint32_t fpb = frames_per_buffer_.load(std::memory_order_acquire);
    const std::size_t block_samples = static_cast<std::size_t>(fpb) * 2u;
    const DWORD block_bytes = static_cast<DWORD>(block_samples * sizeof(int16_t));
    const std::span<float> mix_span{mix_buffer_};

    std::array<WAVEHDR, kWinMmRingCount> headers{};
    std::array<bool, kWinMmRingCount> prepared{};
    std::size_t queued_buffers = 0u;

    for (std::size_t i = 0u; i < kWinMmRingCount; ++i) {
        int16_t* slot_ptr = pcm_s16_buffer_.data() + (i * block_samples);
        headers[i].lpData = reinterpret_cast<LPSTR>(slot_ptr);
        headers[i].dwBufferLength = block_bytes;
        headers[i].dwFlags = 0u;
        headers[i].dwLoops = 0u;

        if (waveOutPrepareHeader(hwo, &headers[i], static_cast<UINT>(sizeof(WAVEHDR))) == MMSYSERR_NOERROR) {
            prepared[i] = true;
            mix_block(mix_span);
            convert_float_to_s16(mix_span, std::span<int16_t>{slot_ptr, block_samples});
            if (waveOutWrite(hwo, &headers[i], static_cast<UINT>(sizeof(WAVEHDR))) == MMSYSERR_NOERROR) {
                ++queued_buffers;
                frames_mixed_.fetch_add(static_cast<uint64_t>(fpb), std::memory_order_relaxed);
            } else {
                headers[i].dwFlags |= WHDR_DONE;
            }
        }
    }

    uint32_t consecutive_errors = 0u;
    while (queued_buffers > 0u && !stop_requested_.load(std::memory_order_acquire)) {
        // Event-driven wait eliminates CPU busy-spin between WinMM buffer completions
        (void)WaitForSingleObject(ev, 50u);
        if (stop_requested_.load(std::memory_order_acquire)) {
            break;
        }

        for (std::size_t i = 0u; i < kWinMmRingCount; ++i) {
            if (stop_requested_.load(std::memory_order_acquire)) {
                break;
            }
            if (!prepared[i] || (headers[i].dwFlags & WHDR_DONE) == 0u) {
                continue;
            }

            int16_t* slot_ptr = pcm_s16_buffer_.data() + (i * block_samples);
            mix_block(mix_span);
            convert_float_to_s16(mix_span, std::span<int16_t>{slot_ptr, block_samples});
            if (waveOutWrite(hwo, &headers[i], static_cast<UINT>(sizeof(WAVEHDR))) == MMSYSERR_NOERROR) {
                consecutive_errors = 0u;
                frames_mixed_.fetch_add(static_cast<uint64_t>(fpb), std::memory_order_relaxed);
            } else {
                ++consecutive_errors;
                if (consecutive_errors >= 16u) {
                    stop_requested_.store(true, std::memory_order_release);
                    break;
                }
            }
        }
    }

    waveOutReset(hwo);
    for (std::size_t i = 0u; i < kWinMmRingCount; ++i) {
        if (prepared[i]) {
            (void)waveOutUnprepareHeader(hwo, &headers[i], static_cast<UINT>(sizeof(WAVEHDR)));
        }
    }
#endif
#endif
    running_.store(false, std::memory_order_release);
}

void AudioDevice::null_thread_main() noexcept {
    const std::span<float> mix_span{mix_buffer_};
    const uint32_t fpb = frames_per_buffer_.load(std::memory_order_acquire);
    const uint32_t sr = sample_rate_.load(std::memory_order_acquire);
    const auto block_us = static_cast<int64_t>(
        (static_cast<uint64_t>(fpb) * 1000000ull) / static_cast<uint64_t>(std::max<uint32_t>(sr, 1u)));
    const auto sleep_dur = std::chrono::microseconds(std::max<int64_t>(block_us, 500));

    while (!stop_requested_.load(std::memory_order_acquire)) {
        null_in_mixer_.store(true, std::memory_order_seq_cst);
        if (pause_null_thread_.load(std::memory_order_seq_cst)) {
            null_in_mixer_.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
            continue;
        }

        mix_block(mix_span);
        frames_mixed_.fetch_add(static_cast<uint64_t>(fpb), std::memory_order_relaxed);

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
        if (kind != BackendKind::NullCapture) {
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

    const uint32_t fpb = frames_per_buffer_.load(std::memory_order_acquire);
    uint32_t remaining = num_frames;
    while (remaining > 0u) {
        const uint32_t chunk = std::min(remaining, fpb);
        const std::span<float> block{mix_buffer_.data(), static_cast<std::size_t>(chunk) * 2u};
        mix_block(block);
        if (out_capture_lr != nullptr) {
            out_capture_lr->insert(out_capture_lr->end(), block.begin(), block.end());
        }
        frames_mixed_.fetch_add(static_cast<uint64_t>(chunk), std::memory_order_relaxed);
        remaining -= chunk;
    }

    return num_frames;
}

} // namespace umbra::audio
