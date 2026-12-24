#include "umbra/audio/Audio2D.hpp"

#include <algorithm>
#include <cmath>

namespace umbra::audio {

namespace {

[[nodiscard]] constexpr float xorshift_noise(uint32_t& state) noexcept {
    uint32_t x = state;
    if (x == 0u) {
        x = 0x6D2B79F5u;
    }
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    state = x;
    // Map top 24 bits to [-1.0f, 1.0f]
    const float u01 = static_cast<float>(x >> 8u) * (1.0f / 16777216.0f);
    return u01 * 2.0f - 1.0f;
}

[[nodiscard]] float sample_waveform(
    SynthWaveform waveform,
    float phase_norm,
    uint32_t& rng_state) noexcept {
    switch (waveform) {
        case SynthWaveform::Sine:
            return std::sin(phase_norm * umbra::math::kTwoPi);
        case SynthWaveform::Triangle:
            return 1.0f - 4.0f * std::abs(phase_norm - 0.5f);
        case SynthWaveform::Sawtooth:
            return 2.0f * phase_norm - 1.0f;
        case SynthWaveform::Square:
            return phase_norm < 0.5f ? 1.0f : -1.0f;
        case SynthWaveform::Noise:
            return xorshift_noise(rng_state);
        case SynthWaveform::PcmBuffer:
            return 0.0f;
    }
    return 0.0f;
}

[[nodiscard]] constexpr float compute_envelope(float elapsed, float duration) noexcept {
    if (duration <= 1e-5f) {
        return 0.0f;
    }
    const float fade_time = std::min(0.005f, duration * 0.25f);
    if (elapsed < fade_time) {
        return elapsed / fade_time;
    }
    const float remaining = duration - elapsed;
    if (remaining < fade_time) {
        return umbra::math::saturate(remaining / fade_time);
    }
    return 1.0f;
}

[[nodiscard]] inline float sanitize_finite(float v, float fallback) noexcept {
    return std::isfinite(v) ? v : fallback;
}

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

StereoGains PositionalMixer2D::compute_constant_power_pan(
    float emitter_x,
    float listener_x,
    float radius) noexcept {
    const float ex = sanitize_finite(emitter_x, 0.0f);
    const float lx = sanitize_finite(listener_x, 0.0f);
    const float safe_radius = (std::isfinite(radius) && radius > 1e-4f) ? radius : 1e-4f;
    const float pan = umbra::math::clamp((ex - lx) / safe_radius, -1.0f, 1.0f);
    const float angle = (pan + 1.0f) * (umbra::math::kPi * 0.25f);
    return {std::cos(angle), std::sin(angle)};
}

float PositionalMixer2D::compute_distance_attenuation(
    float dist,
    float ref_dist,
    float max_dist,
    float rolloff) noexcept {
    if (!std::isfinite(dist) || !std::isfinite(max_dist) || dist >= max_dist || max_dist <= 0.0f) {
        return 0.0f;
    }
    const float d_ref = (std::isfinite(ref_dist) && ref_dist > 1e-4f) ? ref_dist : 1e-4f;
    const float d_clamped = std::max(dist, 0.0f);
    const float excess = std::max(0.0f, d_clamped - d_ref);
    const float safe_rolloff = (std::isfinite(rolloff) && rolloff > 0.0f) ? rolloff : 0.0f;
    const float inv_gain = d_ref / (d_ref + safe_rolloff * excess);

    const float fade_start = umbra::math::lerp(d_ref, max_dist, 0.75f);
    const float tail_fade = 1.0f - umbra::math::smoothstep(fade_start, max_dist, d_clamped);
    return inv_gain * tail_fade;
}

bool PositionalMixer2D::register_pcm_clip(
    uint16_t clip_id,
    std::span<const float> mono_samples) noexcept {
    if (clip_id >= kMaxPcmClips) {
        return false;
    }
    AtomicPcmClip& slot = pcm_clips_[clip_id];
    slot.size.store(0u, std::memory_order_release);
    slot.data.store(mono_samples.empty() ? nullptr : mono_samples.data(), std::memory_order_release);
    slot.size.store(mono_samples.size(), std::memory_order_release);
    return true;
}

std::span<const float> PositionalMixer2D::load_pcm_clip(uint16_t clip_id) const noexcept {
    if (clip_id >= kMaxPcmClips) {
        return {};
    }
    const AtomicPcmClip& slot = pcm_clips_[clip_id];
    const std::size_t sz = slot.size.load(std::memory_order_acquire);
    const float* ptr = slot.data.load(std::memory_order_acquire);
    if (ptr == nullptr || sz == 0u) {
        return {};
    }
    return std::span<const float>{ptr, sz};
}

void PositionalMixer2D::refresh_active_voice_count() noexcept {
    uint32_t count = 0u;
    for (std::size_t i = 0; i < kMaxVoices; ++i) {
        count += static_cast<uint32_t>(voices_.active[i] != 0u);
    }
    active_voice_count_.store(count, std::memory_order_relaxed);
}

uint32_t PositionalMixer2D::active_voice_count() const noexcept {
    return active_voice_count_.load(std::memory_order_relaxed);
}

std::size_t PositionalMixer2D::allocate_voice_slot() noexcept {
    std::size_t oldest_slot = 0;
    uint64_t oldest_birth = voices_.birth_order[0];

    for (std::size_t i = 0; i < kMaxVoices; ++i) {
        if (voices_.active[i] == 0u) {
            return i;
        }
        if (voices_.birth_order[i] < oldest_birth) {
            oldest_birth = voices_.birth_order[i];
            oldest_slot = i;
        }
    }
    return oldest_slot;
}

void PositionalMixer2D::apply_command(const AudioCmd& cmd) noexcept {
    switch (cmd.type) {
        case AudioCmdType::StopAll: {
            voices_.active.fill(0u);
            active_voice_count_.store(0u, std::memory_order_relaxed);
            return;
        }
        case AudioCmdType::SetListener: {
            if (std::isfinite(cmd.x) && std::isfinite(cmd.y)) {
                listener_pos_x_.store(cmd.x, std::memory_order_relaxed);
                listener_pos_y_.store(cmd.y, std::memory_order_relaxed);
            }
            if (std::isfinite(cmd.ref_dist) && cmd.ref_dist > 1e-4f) {
                pan_radius_.store(cmd.ref_dist, std::memory_order_relaxed);
            }
            return;
        }
        case AudioCmdType::PlaySfx: {
            const bool is_pcm = (cmd.waveform == SynthWaveform::PcmBuffer);
            if (is_pcm) {
                if (load_pcm_clip(cmd.clip_id).empty()) {
                    return;
                }
            } else if (!std::isfinite(cmd.duration_sec) || cmd.duration_sec <= 0.0f) {
                return;
            }

            const float safe_x = sanitize_finite(cmd.x, 0.0f);
            const float safe_y = sanitize_finite(cmd.y, 0.0f);
            const float safe_gain = (std::isfinite(cmd.gain) && cmd.gain > 0.0f)
                ? umbra::math::clamp(cmd.gain, 0.0f, 4.0f)
                : 0.0f;
            const float safe_ref_dist = (std::isfinite(cmd.ref_dist) && cmd.ref_dist > 1e-4f)
                ? cmd.ref_dist
                : 2.0f;
            const float safe_max_dist = (std::isfinite(cmd.max_dist) && cmd.max_dist > 1e-4f)
                ? cmd.max_dist
                : 20.0f;
            const float safe_pitch = is_pcm
                ? ((std::isfinite(cmd.pitch_hz) && cmd.pitch_hz > 0.0f)
                       ? umbra::math::clamp(cmd.pitch_hz, 0.05f, 8.0f)
                       : 1.0f)
                : ((std::isfinite(cmd.pitch_hz) && cmd.pitch_hz > 0.0f)
                       ? umbra::math::clamp(cmd.pitch_hz, 20.0f, 20000.0f)
                       : 440.0f);

            const float lx = listener_pos_x_.load(std::memory_order_relaxed);
            const float ly = listener_pos_y_.load(std::memory_order_relaxed);
            const float pr = pan_radius_.load(std::memory_order_relaxed);
            const float ro = rolloff_.load(std::memory_order_relaxed);

            const std::size_t slot = allocate_voice_slot();
            const float dx = safe_x - lx;
            const float dy = safe_y - ly;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float atten = compute_distance_attenuation(dist, safe_ref_dist, safe_max_dist, ro);
            const StereoGains pan = compute_constant_power_pan(safe_x, lx, pr);

            voices_.active[slot] = 1u;
            voices_.waveform[slot] = cmd.waveform;
            voices_.clip_id[slot] = cmd.clip_id;
            voices_.pos_x[slot] = safe_x;
            voices_.pos_y[slot] = safe_y;
            voices_.base_gain[slot] = safe_gain;
            voices_.cur_gain_l[slot] = safe_gain * atten * pan.left;
            voices_.cur_gain_r[slot] = safe_gain * atten * pan.right;
            voices_.phase[slot] = 0.0f;
            voices_.pitch_hz[slot] = safe_pitch;
            voices_.elapsed_sec[slot] = 0.0f;
            voices_.duration_sec[slot] = is_pcm ? 0.0f : std::min(cmd.duration_sec, 60.0f);
            voices_.ref_dist[slot] = safe_ref_dist;
            voices_.max_dist[slot] = safe_max_dist;
            voices_.lp_state[slot] = 0.0f;
            voices_.rng_state[slot] = static_cast<uint32_t>(next_birth_order_ * 2654435761u) | 1u;
            voices_.birth_order[slot] = next_birth_order_++;
            refresh_active_voice_count();
            return;
        }
    }
}

void PositionalMixer2D::mix_stereo(std::span<float> interleaved_lr, uint32_t sample_rate) noexcept {
    drain_queue(queue_);

    std::fill(interleaved_lr.begin(), interleaved_lr.end(), 0.0f);

    const std::size_t frame_count = interleaved_lr.size() / 2u;
    if (frame_count == 0u || sample_rate == 0u) {
        return;
    }

    const float inv_sr = 1.0f / static_cast<float>(sample_rate);
    // ~4ms exponential gain smoothing constant for click-free panning/attenuation updates
    const float ramp_alpha = umbra::math::saturate(inv_sr / 0.004f);

    const float lx = listener_pos_x_.load(std::memory_order_relaxed);
    const float ly = listener_pos_y_.load(std::memory_order_relaxed);
    const float pr = pan_radius_.load(std::memory_order_relaxed);
    const float ro = rolloff_.load(std::memory_order_relaxed);

    for (std::size_t v = 0; v < kMaxVoices; ++v) {
        if (voices_.active[v] == 0u) {
            continue;
        }

        const float dx = voices_.pos_x[v] - lx;
        const float dy = voices_.pos_y[v] - ly;
        const float dist = std::sqrt(dx * dx + dy * dy);
        const float atten = compute_distance_attenuation(
            dist, voices_.ref_dist[v], voices_.max_dist[v], ro);
        const StereoGains pan = compute_constant_power_pan(
            voices_.pos_x[v], lx, pr);

        const float target_l = voices_.base_gain[v] * atten * pan.left;
        const float target_r = voices_.base_gain[v] * atten * pan.right;

        // Subtle 1-pole distance LPF: full bandwidth close up, softer highs far away
        const float dist_ratio = umbra::math::saturate(dist / std::max(voices_.max_dist[v], 1e-4f));
        const float lp_alpha = umbra::math::lerp(1.0f, 0.25f, dist_ratio);

        float cur_l = voices_.cur_gain_l[v];
        float cur_r = voices_.cur_gain_r[v];
        float phase = voices_.phase[v];
        float lp = voices_.lp_state[v];

        if (voices_.waveform[v] == SynthWaveform::PcmBuffer) {
            const std::span<const float> clip = load_pcm_clip(voices_.clip_id[v]);
            if (clip.empty()) {
                voices_.active[v] = 0u;
                continue;
            }
            const float step = (std::isfinite(voices_.pitch_hz[v]) && voices_.pitch_hz[v] > 0.0f)
                ? umbra::math::clamp(voices_.pitch_hz[v], 0.05f, 8.0f)
                : 1.0f;
            const float clip_end = static_cast<float>(clip.size());

            for (std::size_t f = 0; f < frame_count; ++f) {
                if (!std::isfinite(phase) || phase < 0.0f || phase >= clip_end) {
                    voices_.active[v] = 0u;
                    break;
                }
                const std::size_t idx0 = std::min(static_cast<std::size_t>(phase), clip.size() - 1u);
                const std::size_t idx1 = std::min(idx0 + 1u, clip.size() - 1u);
                const float frac = umbra::math::saturate(phase - static_cast<float>(idx0));
                const float raw = umbra::math::lerp(clip[idx0], clip[idx1], frac);

                lp += lp_alpha * (raw - lp);
                cur_l += (target_l - cur_l) * ramp_alpha;
                cur_r += (target_r - cur_r) * ramp_alpha;

                interleaved_lr[f * 2u] += lp * cur_l;
                interleaved_lr[f * 2u + 1u] += lp * cur_r;
                phase += step;
            }
        } else {
            const SynthWaveform wave = voices_.waveform[v];
            const float phase_inc = voices_.pitch_hz[v] * inv_sr;
            const float duration = voices_.duration_sec[v];
            float elapsed = voices_.elapsed_sec[v];
            uint32_t rng = voices_.rng_state[v];

            for (std::size_t f = 0; f < frame_count; ++f) {
                if (!std::isfinite(elapsed) || !std::isfinite(phase) || elapsed >= duration) {
                    voices_.active[v] = 0u;
                    break;
                }
                const float env = compute_envelope(elapsed, duration);
                const float raw = sample_waveform(wave, phase, rng) * env;

                lp += lp_alpha * (raw - lp);
                cur_l += (target_l - cur_l) * ramp_alpha;
                cur_r += (target_r - cur_r) * ramp_alpha;

                interleaved_lr[f * 2u] += lp * cur_l;
                interleaved_lr[f * 2u + 1u] += lp * cur_r;

                phase += phase_inc;
                if (phase >= 1.0f) {
                    phase -= std::floor(phase);
                }
                elapsed += inv_sr;
            }

            voices_.elapsed_sec[v] = elapsed;
            voices_.rng_state[v] = rng;
        }

        voices_.cur_gain_l[v] = cur_l;
        voices_.cur_gain_r[v] = cur_r;
        voices_.phase[v] = phase;
        voices_.lp_state[v] = lp;
    }

    refresh_active_voice_count();

    // Apply master gain and C1-continuous soft-clip output to prevent distortion/clicks
    const float master = master_gain_.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < frame_count * 2u; ++i) {
        interleaved_lr[i] = soft_clip_c1(interleaved_lr[i] * master);
    }
}

} // namespace umbra::audio
